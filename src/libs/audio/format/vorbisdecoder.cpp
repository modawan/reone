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

#include "reone/audio/format/vorbisdecoder.h"

#include <ogg/ogg.h>
#include <vorbis/codec.h>

#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"

#include "samples.h"

namespace reone {

namespace audio {

namespace {

/** How much of the stream is read at a time. The size is a choice. */
constexpr int kReadSize = 8 * 1024;

/** Comments that say nothing, which the library is given in place of the sound's own. */
constexpr std::string_view kNoComments {"\x03vorbis\x00\x00\x00\x00\x00\x00\x00\x00\x01", 16};

// What the libraries keep between calls, each cleared as it was set up. They
// point into one another and are never moved.

struct Pages : boost::noncopyable {
    Pages() { ogg_sync_init(&state); }
    ~Pages() { ogg_sync_clear(&state); }

    ogg_sync_state state;
};

struct Packets : boost::noncopyable {
    Packets() {
        if (ogg_stream_init(&state, 0) != 0) {
            throw std::bad_alloc();
        }
    }
    ~Packets() { ogg_stream_clear(&state); }

    ogg_stream_state state;
};

struct Headers : boost::noncopyable {
    Headers() {
        vorbis_info_init(&info);
        vorbis_comment_init(&comments);
    }
    ~Headers() {
        vorbis_comment_clear(&comments);
        vorbis_info_clear(&info);
    }

    vorbis_info info;
    vorbis_comment comments;
};

/** @param headers all three read, and outliving this */
struct Synthesis : boost::noncopyable {
    explicit Synthesis(Headers &headers) {
        if (vorbis_synthesis_init(&state, &headers.info) != 0) {
            throw ValidationException("Vorbis: invalid codebooks");
        }
        vorbis_block_init(&state, &block);
    }
    ~Synthesis() {
        vorbis_block_clear(&block);
        vorbis_dsp_clear(&state);
    }

    vorbis_dsp_state state;
    vorbis_block block;
};

/** How many bits it takes to write \p number. */
int bitsOf(long number) {
    int bits = 0;
    for (; number > 0; number >>= 1) {
        ++bits;
    }
    return bits;
}

/** The highest number that taken \p power times over comes to no more than \p most. */
int highestRoot(long most, long power) {
    if (power == 0 || most == 0) {
        return 0;
    }
    if (power == 1) {
        return static_cast<int>(most);
    }
    for (int root = 1;; ++root) {
        long product = 1;
        for (long i = 0; i < power && product <= most; ++i) {
            product *= root + 1;
        }
        if (product > most) {
            return root;
        }
    }
}

/**
 * Refuses a setup header with codebooks past what they may be, or that ends
 * among them. The codebooks come first in the header, each by its sizes, its
 * codewords' lengths and what the codewords stand for.
 */
void checkCodebooks(const ogg_packet &setup) {
    // The header's kind and "vorbis", which the library checks.
    constexpr int kOpeningBits = 7 * 8;

    oggpack_buffer bits;
    oggpack_readinit(&bits, setup.packet, static_cast<int>(setup.bytes));
    auto read = [&bits](int count) {
        const long number = oggpack_read(&bits, count);
        if (number < 0) {
            throw ValidationException("Vorbis: setup header cut short");
        }
        return number;
    };

    oggpack_adv(&bits, kOpeningBits);
    const long count = read(8) + 1;
    long values = 0;
    for (long i = 0; i < count; ++i) {
        constexpr long kSync = 0x564342;
        if (read(24) != kSync) {
            throw ValidationException("Vorbis: invalid codebook");
        }
        const long dimensions = read(16);
        const long codewords = read(24);
        // The codewords are held to their limit first, so what the two come to
        // is within 32 bits.
        if (codewords > kMostVorbisCodewords || dimensions * codewords > kMostVorbisCodebookValues - values) {
            throw ValidationException(str(boost::format("Vorbis: codebook too large: %d codewords of %d values") % codewords % dimensions));
        }
        values += dimensions * codewords;

        if (read(1)) {
            // By length: how many there are of each, from the shortest on.
            read(5);
            for (long at = 0; at < codewords;) {
                at += read(bitsOf(codewords - at));
            }
        } else {
            const bool sparse = read(1) != 0;
            for (long at = 0; at < codewords; ++at) {
                if (!sparse || read(1)) {
                    read(5);
                }
            }
        }

        const long mapping = read(4);
        if (mapping == 1 || mapping == 2) {
            // The lowest value and the step, as floating point numbers.
            oggpack_adv(&bits, 64);
            const int valueBits = static_cast<int>(read(4)) + 1;
            read(1);
            const long stored = mapping == 1 ? highestRoot(codewords, dimensions) : dimensions * codewords;
            oggpack_adv(&bits, static_cast<int>(stored * valueBits));
        }
    }
}

/**
 * Decodes with libogg, which finds a stream's pages and the packets in them,
 * and libvorbis, which decodes a packet. Neither calls back.
 */
class VorbisDecoder : public IAudioDecoder, boost::noncopyable {
public:
    VorbisDecoder(IInputStream &ogg, uint32_t runSize) :
        _ogg(ogg),
        _start(ogg.position()),
        _runSize(runSize) {
        readFirstHeader();
    }

    std::optional<AudioClip::Frame> decode() override {
        size_t read = 0;
        while (!_ended) {
            if (auto run = takeSamples()) {
                return run;
            }
            if (takePacket() || takePage()) {
                continue;
            }
            if (read >= kMostVorbisReadAtOnce) {
                return AudioClip::Frame();
            }
            const size_t count = readOn();
            if (count == 0) {
                _ended = true;
                if (!_sounded && _stage != Stage::Audio) {
                    throw EndOfStreamException();
                }
            }
            read += count;
        }
        return std::nullopt;
    }

    void rewind() override {
        // It gives nothing if it does not get to the start.
        _ended = true;
        _ogg.seek(static_cast<int64_t>(_start));
        ogg_sync_reset(&_pages.state);
        _sounded = false;
        startStream();
        readFirstHeader();
        _ended = false;
    }

    size_t inputBytes() const override {
        return static_cast<size_t>(_pages.state.storage) + static_cast<size_t>(_packets.state.body_storage);
    }

private:
    /** Which packet of the Vorbis stream comes next. */
    enum class Stage {
        FirstHeader,
        Comments,
        Setup,
        Audio
    };

    IInputStream &_ogg;
    size_t _start;
    uint32_t _runSize;

    Pages _pages;
    Packets _packets;
    std::optional<Headers> _headers;
    std::optional<Synthesis> _synthesis;
    SampleFormat _format;

    Stage _stage {Stage::FirstHeader};
    /** The pages that open the streams are being read, which come before every other. */
    bool _opening {true};
    /** A page was passed over that holds nothing but a part of the comments. */
    bool _inComments {false};
    /** It has given samples. */
    bool _sounded {false};
    bool _ended {false};

    void readFirstHeader() {
        size_t read = 0;
        while (_stage == Stage::FirstHeader) {
            if (takePage()) {
                continue;
            }
            if (read >= kMostVorbisReadAtOnce) {
                refuse("no Vorbis stream");
            }
            const size_t count = readOn();
            if (count == 0) {
                throw EndOfStreamException();
            }
            read += count;
        }
    }

    [[noreturn]] void refuse(const std::string &why) {
        _ended = true;
        throw ValidationException("Vorbis: " + why);
    }

    /** What is next in the stream opens one stream or more. */
    void startStream() {
        _synthesis.reset();
        _headers.reset();
        _stage = Stage::FirstHeader;
        _opening = true;
        _inComments = false;
    }

    /** Reads a little more of the stream; returns how much, nothing at its end. */
    size_t readOn() {
        char *room = ogg_sync_buffer(&_pages.state, kReadSize);
        if (!room) {
            throw std::bad_alloc();
        }
        const int count = std::max(_ogg.read(room, kReadSize), 0);
        ogg_sync_wrote(&_pages.state, count);
        return static_cast<size_t>(count);
    }

    /** Goes on by a page, of what has been read; false when it holds no whole one. */
    bool takePage() {
        ogg_page page;
        long size;
        // It is less than nothing for bytes passed over that are no page.
        do {
            size = ogg_sync_pageseek(&_pages.state, &page);
        } while (size < 0);
        if (size == 0) {
            return false;
        }
        auto &packets = _packets.state;
        const auto stream = ogg_page_serialno(&page);
        if (ogg_page_bos(&page)) {
            if (!_opening) {
                startStream();
            }
            if (_stage == Stage::FirstHeader) {
                ogg_stream_reset_serialno(&packets, stream);
                ogg_stream_pagein(&packets, &page);
                ogg_packet packet;
                if (ogg_stream_packetout(&packets, &packet) == 1 && vorbis_synthesis_idheader(&packet)) {
                    takeFirstHeader(packet);
                }
            }
            return true;
        }
        _opening = false;
        if (_stage == Stage::FirstHeader) {
            refuse("no Vorbis stream");
        }
        if (stream != packets.serialno) {
            return true;
        }
        if (_stage == Stage::Comments) {
            if (ogg_page_packets(&page) == 0) {
                _inComments = true;
                return true;
            }
            if (_inComments) {
                // The comments end on this page. A stream that is started
                // over passes over the end of a packet it has not the start of.
                ogg_stream_reset_serialno(&packets, stream);
                _stage = Stage::Setup;
            }
        }
        ogg_stream_pagein(&packets, &page);
        if (static_cast<size_t>(packets.body_fill - packets.body_returned) > kMostVorbisPacketSize) {
            refuse("packet too large");
        }
        return true;
    }

    void takeFirstHeader(ogg_packet &packet) {
        _headers.emplace();
        auto &info = _headers->info;
        if (vorbis_synthesis_headerin(&info, &_headers->comments, &packet) != 0) {
            refuse("invalid identification header");
        }
        if (info.channels != 1 && info.channels != 2) {
            refuse("unsupported number of channels: " + std::to_string(info.channels));
        }
        if (info.rate > std::numeric_limits<int>::max()) {
            refuse("invalid sample rate: " + std::to_string(info.rate));
        }
        _format = SampleFormat {info.channels, static_cast<int>(info.rate), SampleType::Int16};
        _stage = Stage::Comments;
    }

    /** Goes on by a packet, of the pages taken; false when they hold no whole one. */
    bool takePacket() {
        if (_stage == Stage::FirstHeader) {
            return false;
        }
        ogg_packet packet;
        const int found = ogg_stream_packetout(&_packets.state, &packet);
        if (found == 0) {
            return false;
        }
        if (found < 0) {
            // Pages are missing. The library starts anew with the next packet.
            if (_stage != Stage::Audio) {
                refuse("header missing");
            }
            return true;
        }
        switch (_stage) {
        case Stage::Comments:
            _stage = Stage::Setup;
            break;
        case Stage::Setup:
            takeSetup(packet);
            break;
        default:
            // What is not audio, or does not decode, is passed over.
            if (vorbis_synthesis(&_synthesis->block, &packet) == 0) {
                vorbis_synthesis_blockin(&_synthesis->state, &_synthesis->block);
            }
            break;
        }
        return true;
    }

    void takeSetup(ogg_packet &setup) {
        ogg_packet noComments {};
        noComments.packet = reinterpret_cast<unsigned char *>(const_cast<char *>(kNoComments.data()));
        noComments.bytes = static_cast<long>(kNoComments.size());
        try {
            checkCodebooks(setup);
            if (vorbis_synthesis_headerin(&_headers->info, &_headers->comments, &noComments) != 0 ||
                vorbis_synthesis_headerin(&_headers->info, &_headers->comments, &setup) != 0) {
                throw ValidationException("Vorbis: invalid setup header");
            }
            _synthesis.emplace(*_headers);
        } catch (...) {
            _ended = true;
            throw;
        }
        _stage = Stage::Audio;
    }

    /** The next run of the samples decoded, if any are left. */
    std::optional<AudioClip::Frame> takeSamples() {
        if (!_synthesis) {
            return std::nullopt;
        }
        float **decoded;
        const int left = vorbis_synthesis_pcmout(&_synthesis->state, &decoded);
        if (left <= 0) {
            return std::nullopt;
        }
        const auto frameSize = static_cast<uint32_t>(_format.frameSize());
        const auto count = static_cast<int>(std::min<uint32_t>(left, std::max(_runSize / frameSize, 1u)));

        AudioClip::Frame run;
        run.format = _format;
        run.samples.resize(static_cast<size_t>(count) * frameSize);
        auto given = reinterpret_cast<unsigned char *>(run.samples.data());
        for (int i = 0; i < count; ++i) {
            for (int channel = 0; channel < _format.channels; ++channel) {
                boost::endian::store_little_s16(given, toInt16(decoded[channel][i]));
                given += sizeof(int16_t);
            }
        }
        vorbis_synthesis_read(&_synthesis->state, count);
        _sounded = true;
        return run;
    }
};

} // namespace

std::unique_ptr<IAudioDecoder> openVorbis(IInputStream &ogg, uint32_t runSize) {
    return std::make_unique<VorbisDecoder>(ogg, runSize);
}

} // namespace audio

} // namespace reone
