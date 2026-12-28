/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "reone/audio/format/flacdecoder.h"

#include <FLAC/stream_decoder.h>

#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"

#include "samples.h"

namespace reone {

namespace audio {

namespace {

constexpr std::string_view kMarker {"fLaC"};

/** A metadata block opens with its kind and its length, in this many bytes. */
constexpr size_t kBlockHeaderSize = 4;
/** The length of the block that describes the stream, which comes first. */
constexpr size_t kStreamDescriptionSize = 34;

struct DeleteDecoder {
    void operator()(FLAC__StreamDecoder *decoder) const {
        FLAC__stream_decoder_delete(decoder);
    }
};

/**
 * Decodes a FLAC with libFLAC, a block at a time.
 *
 * libFLAC is a C library that calls back for the stream's bytes and with
 * each block it decodes. No exception leaves a callback: the first one
 * thrown in one is kept, the library is told to stop, and the exception is
 * thrown again once the library has returned.
 *
 * Positions the library is given and gives are counted from where the FLAC
 * starts, which may be part of the way into the stream.
 */
class FlacDecoder : public IAudioDecoder, boost::noncopyable {
public:
    FlacDecoder(IInputStream &flac, uint32_t runSize) :
        _flac(flac),
        _start(flac.position()),
        _runSize(runSize),
        _firstFrame(findFirstFrame()) {

        // The FLAC is what the stream holds from where it stood to its end.
        const size_t length = flac.length() - _start;
        _mostGoneBack = length > std::numeric_limits<size_t>::max() / kMostFlacLengthsReadAgain ? std::numeric_limits<size_t>::max() : length * kMostFlacLengthsReadAgain;

        seekTo(_start);
        _decoder.reset(FLAC__stream_decoder_new());
        if (!_decoder) {
            throw std::bad_alloc();
        }
        auto status = FLAC__stream_decoder_init_stream(_decoder.get(), onRead, onSeek, onTell, onLength, onEnd, onBlock, onDescription, onError, this);
        if (status != FLAC__STREAM_DECODER_INIT_STATUS_OK) {
            throw std::runtime_error(std::string("FLAC: decoder not set up: ") + FLAC__StreamDecoderInitStatusString[status]);
        }
        // The library's first step takes it through the marker and the
        // first metadata block, which is the description.
        const bool described = FLAC__stream_decoder_process_single(_decoder.get()) && _described;
        throwFailure();
        if (!described) {
            throw ValidationException("FLAC: invalid stream description");
        }
        if (_channels != 1 && _channels != 2) {
            throw ValidationException("FLAC: unsupported number of channels: " + std::to_string(_channels));
        }
        if (_bits < 4 || _bits > 32) {
            throw ValidationException("FLAC: unsupported bits per sample: " + std::to_string(_bits));
        }
        if (_sampleRate == 0) {
            throw ValidationException("FLAC: invalid sample rate: 0");
        }
        _format = SampleFormat {static_cast<int>(_channels), static_cast<int>(_sampleRate), _bits <= 8 ? SampleType::Uint8 : SampleType::Int16};
        startAtFirstFrame();
    }

    std::optional<AudioClip::Frame> decode() override {
        throwFailure();
        if (_given == _decoded.size()) {
            _decoded.clear();
            _given = 0;
            if (!_ended) {
                decodeOn();
            }
            if (_decoded.empty()) {
                return std::nullopt;
            }
        }
        const size_t frameSize = _format.frameSize();
        const size_t size = std::min(_decoded.size() - _given, std::max<size_t>(_runSize / frameSize, 1) * frameSize);

        AudioClip::Frame run;
        run.format = _format;
        if (size == _decoded.size()) {
            run.samples = std::move(_decoded);
            _decoded.clear();
        } else {
            auto first = _decoded.begin() + static_cast<ptrdiff_t>(_given);
            run.samples.assign(first, first + static_cast<ptrdiff_t>(size));
            _given += size;
        }
        return run;
    }

    void rewind() override {
        startAtFirstFrame();
    }

    size_t inputBytes() const override {
        return _mostAskedFor;
    }

private:
    IInputStream &_flac;
    size_t _start;
    uint32_t _runSize;
    /** Where the stream holds the sound's first frame. */
    size_t _firstFrame;

    std::unique_ptr<FLAC__StreamDecoder, DeleteDecoder> _decoder;

    // What the stream is described as, which every frame must be.
    bool _described {false};
    uint32_t _channels {0};
    uint32_t _bits {0};
    uint32_t _sampleRate {0};
    SampleFormat _format;

    /** What the library last decoded, as it is given out, and how much of it has been. */
    ByteBuffer _decoded;
    size_t _given {0};
    bool _ended {false};

    /** How much of the FLAC has been read since it last gave samples. */
    size_t _readWithoutSamples {0};
    /** How far back in the FLAC the library has been taken, in all, since the first frame, and the furthest it may be. */
    size_t _goneBack {0};
    size_t _mostGoneBack {0};
    /**
     * The most the library has asked for at once, which inputBytes() gives
     * for how much of the stored sound is held. It is an estimate from what
     * is seen here: the library does not say what it holds, but it reads
     * into room of its own and asks for as much as that has free, which is
     * all of it when it is empty.
     */
    size_t _mostAskedFor {0};
    /** Why decoding stopped: what a callback threw, or what it found. */
    std::exception_ptr _failure;

    /**
     * Passes over the metadata the FLAC opens with, a block at a time by
     * the length each gives, and returns where its first frame is. Only
     * the blocks' headers are read.
     */
    size_t findFirstFrame() {
        std::array<char, kBlockHeaderSize> header;
        if (read(header.data(), kMarker.size()) != kMarker.size()) {
            throw EndOfStreamException();
        }
        if (std::string_view(header.data(), kMarker.size()) != kMarker) {
            throw ValidationException("FLAC: invalid stream marker");
        }
        const size_t length = _flac.length();
        for (int i = 0; i < kMostFlacMetadataBlocks; ++i) {
            if (read(header.data(), header.size()) != header.size()) {
                throw EndOfStreamException();
            }
            auto b = reinterpret_cast<const uint8_t *>(header.data());
            const bool last = (b[0] & 0x80) != 0;
            const size_t size = (static_cast<size_t>(b[1]) << 16) | (static_cast<size_t>(b[2]) << 8) | b[3];
            // The library reads the description as of this length, whatever
            // length the block gives.
            if (i == 0 && size != kStreamDescriptionSize) {
                throw ValidationException("FLAC: invalid stream description");
            }
            const size_t position = _flac.position();
            if (position > length || size > length - position) {
                throw EndOfStreamException();
            }
            if (last) {
                return position + size;
            }
            seekTo(position + size);
        }
        throw ValidationException("FLAC: more than " + std::to_string(kMostFlacMetadataBlocks) + " metadata blocks");
    }

    /** Puts the stream at \p position, counted from its start. */
    void seekTo(size_t position) {
        if (position > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            throw ValidationException("FLAC: stream too long");
        }
        _flac.seek(static_cast<int64_t>(position));
    }

    /** Reads \p size bytes, or as many as the stream has left; returns how many. */
    size_t read(char *bytes, size_t size) {
        size_t read = 0;
        // A stream may give less than is asked of it before its end.
        while (read < size) {
            const int count = _flac.read(bytes + read, static_cast<int>(std::min<size_t>(size - read, std::numeric_limits<int>::max())));
            if (count <= 0) {
                break;
            }
            read += static_cast<size_t>(count);
        }
        return read;
    }

    /**
     * Puts the stream at the first frame and has the library start from
     * what it reads next, with nothing left of where it was.
     */
    void startAtFirstFrame() {
        _failure = nullptr;
        try {
            seekTo(_firstFrame);
            if (!FLAC__stream_decoder_flush(_decoder.get())) {
                throw std::runtime_error(std::string("FLAC: decoder not started over: ") + FLAC__stream_decoder_get_resolved_state_string(_decoder.get()));
            }
        } catch (...) {
            // It is not at the first frame, and gives nothing as though it were.
            failWithCurrent();
            throw;
        }
        _decoded.clear();
        _given = 0;
        _ended = false;
        _readWithoutSamples = 0;
        _goneBack = 0;
    }

    /** Has the library decode the next block, with any silence it puts before it. */
    void decodeOn() {
        FLAC__stream_decoder_process_single(_decoder.get());
        throwFailure();
        if (FLAC__stream_decoder_get_state(_decoder.get()) == FLAC__STREAM_DECODER_END_OF_STREAM) {
            _ended = true;
        } else if (_decoded.empty()) {
            // The library stopped for a reason of its own, which it has
            // in what it was given to decode.
            fail(ValidationException(std::string("FLAC: not decoded: ") + FLAC__stream_decoder_get_resolved_state_string(_decoder.get())));
            throwFailure();
        }
    }

    void throwFailure() {
        if (_failure) {
            std::rethrow_exception(_failure);
        }
    }

    /** Keeps the first failure: what follows it is of its making. */
    template <class Exception>
    void fail(Exception e) {
        if (!_failure) {
            _failure = std::make_exception_ptr(std::move(e));
        }
    }

    void failWithCurrent() {
        if (!_failure) {
            _failure = std::current_exception();
        }
    }

    FLAC__StreamDecoderReadStatus read(FLAC__byte buffer[], size_t *bytes) {
        const size_t askedFor = *bytes;
        *bytes = 0;
        if (_failure) {
            return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
        }
        _mostAskedFor = std::max(_mostAskedFor, askedFor);
        // The library reads on until it comes to a frame, however far that
        // is, so it is here that it is held to how far it may go.
        const size_t allowed = kMostFlacReadWithoutSamples - _readWithoutSamples;
        if (allowed == 0) {
            fail(ValidationException("FLAC: no samples in " + std::to_string(kMostFlacReadWithoutSamples) + " bytes"));
            return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
        }
        const size_t count = read(reinterpret_cast<char *>(buffer), std::min(askedFor, allowed));
        _readWithoutSamples += count;
        *bytes = count;
        return count == 0 ? FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM : FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
    }

    FLAC__StreamDecoderSeekStatus seek(FLAC__uint64 offset) {
        const size_t length = _flac.length();
        const size_t position = _flac.position();
        if (position < _start || length < position || offset > length - _start) {
            return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
        }
        // The library goes back to look again through a frame that did not
        // decode. A FLAC can be made to send it back over the same bytes
        // time after time, with a frame that does decode between times, so
        // how far it goes back is counted in all, and held to so many
        // times the FLAC's length: all it reads from the first frame on is
        // then no more than that and the length once more.
        const size_t to = _start + static_cast<size_t>(offset);
        if (to < position) {
            if (position - to > _mostGoneBack - _goneBack) {
                fail(ValidationException("FLAC: read over again more than " + std::to_string(kMostFlacLengthsReadAgain) + " times its length"));
                return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
            }
            _goneBack += position - to;
        }
        seekTo(to);
        return FLAC__STREAM_DECODER_SEEK_STATUS_OK;
    }

    FLAC__StreamDecoderTellStatus tell(FLAC__uint64 *offset) {
        const size_t position = _flac.position();
        if (position < _start) {
            return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
        }
        *offset = position - _start;
        return FLAC__STREAM_DECODER_TELL_STATUS_OK;
    }

    FLAC__StreamDecoderLengthStatus length(FLAC__uint64 *length) {
        const size_t streamLength = _flac.length();
        if (streamLength < _start) {
            return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
        }
        *length = streamLength - _start;
        return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
    }

    void describe(const FLAC__StreamMetadata *metadata) {
        if (metadata->type != FLAC__METADATA_TYPE_STREAMINFO) {
            return;
        }
        const auto &description = metadata->data.stream_info;
        _channels = description.channels;
        _bits = description.bits_per_sample;
        _sampleRate = description.sample_rate;
        _described = true;
    }

    FLAC__StreamDecoderWriteStatus take(const FLAC__Frame *frame, const FLAC__int32 *const buffer[]) {
        const auto &header = frame->header;
        // Samples of another layout are not this sound's, and are not
        // given as though they were.
        if (header.channels != _channels || header.bits_per_sample != _bits || header.sample_rate != _sampleRate) {
            fail(ValidationException(str(boost::format("FLAC: frame of %d channels, %d bits and %d Hz in a stream of %d channels, %d bits and %d Hz") %
                                         header.channels % header.bits_per_sample % header.sample_rate % _channels % _bits % _sampleRate)));
            return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
        }
        const size_t sampleSize = _bits <= 8 ? 1 : sizeof(int16_t);
        const size_t size = _decoded.size();
        _decoded.resize(size + static_cast<size_t>(header.blocksize) * _channels * sampleSize);
        auto given = reinterpret_cast<unsigned char *>(_decoded.data()) + size;

        // A sample comes as a signed number of the stream's bits. One of 16
        // bits and fewer is given whole, in the highest bits of what it is
        // given as, as a WAV stores it.
        const uint32_t stored = _bits == 32 ? 0xffffffffu : (1u << _bits) - 1;
        for (uint32_t i = 0; i < header.blocksize; ++i) {
            for (uint32_t channel = 0; channel < _channels; ++channel) {
                const auto sample = static_cast<uint32_t>(buffer[channel][i]);
                if (_bits <= 8) {
                    *given++ = static_cast<unsigned char>((sample << (8 - _bits)) + 0x80);
                    continue;
                }
                const auto sample16 = _bits <= 16 ? static_cast<int16_t>(static_cast<uint16_t>(sample << (16 - _bits))) : toInt16(sample & stored, static_cast<int>(_bits));
                boost::endian::store_little_s16(given, sample16);
                given += sizeof(int16_t);
            }
        }
        _readWithoutSamples = 0;
        return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
    }

    // What libFLAC calls. Each is given the decoder as its last argument.

    static FLAC__StreamDecoderReadStatus onRead(const FLAC__StreamDecoder *, FLAC__byte buffer[], size_t *bytes, void *self) {
        try {
            return static_cast<FlacDecoder *>(self)->read(buffer, bytes);
        } catch (...) {
            static_cast<FlacDecoder *>(self)->failWithCurrent();
            *bytes = 0;
            return FLAC__STREAM_DECODER_READ_STATUS_ABORT;
        }
    }

    static FLAC__StreamDecoderSeekStatus onSeek(const FLAC__StreamDecoder *, FLAC__uint64 offset, void *self) {
        try {
            return static_cast<FlacDecoder *>(self)->seek(offset);
        } catch (...) {
            static_cast<FlacDecoder *>(self)->failWithCurrent();
            return FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
        }
    }

    static FLAC__StreamDecoderTellStatus onTell(const FLAC__StreamDecoder *, FLAC__uint64 *offset, void *self) {
        try {
            return static_cast<FlacDecoder *>(self)->tell(offset);
        } catch (...) {
            static_cast<FlacDecoder *>(self)->failWithCurrent();
            return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
        }
    }

    static FLAC__StreamDecoderLengthStatus onLength(const FLAC__StreamDecoder *, FLAC__uint64 *length, void *self) {
        try {
            return static_cast<FlacDecoder *>(self)->length(length);
        } catch (...) {
            static_cast<FlacDecoder *>(self)->failWithCurrent();
            return FLAC__STREAM_DECODER_LENGTH_STATUS_ERROR;
        }
    }

    static FLAC__bool onEnd(const FLAC__StreamDecoder *, void *self) {
        auto decoder = static_cast<FlacDecoder *>(self);
        try {
            return decoder->_flac.position() >= decoder->_flac.length();
        } catch (...) {
            // The library reads next, and is told to stop there.
            decoder->failWithCurrent();
            return false;
        }
    }

    static FLAC__StreamDecoderWriteStatus onBlock(const FLAC__StreamDecoder *, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *self) {
        try {
            return static_cast<FlacDecoder *>(self)->take(frame, buffer);
        } catch (...) {
            static_cast<FlacDecoder *>(self)->failWithCurrent();
            return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
        }
    }

    static void onDescription(const FLAC__StreamDecoder *, const FLAC__StreamMetadata *metadata, void *self) {
        static_cast<FlacDecoder *>(self)->describe(metadata);
    }

    // A stretch the library cannot decode it says so of and passes over.
    // The sound goes on with what does decode, so nothing is made of it.
    static void onError(const FLAC__StreamDecoder *, FLAC__StreamDecoderErrorStatus, void *) {
    }
};

} // namespace

std::unique_ptr<IAudioDecoder> openFlac(IInputStream &flac, uint32_t runSize) {
    return std::make_unique<FlacDecoder>(flac, runSize);
}

} // namespace audio

} // namespace reone
