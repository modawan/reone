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

#include "vorbis.h"

#include <cmath>

#include <vorbis/vorbisenc.h>

namespace reone {

namespace audio {

namespace {

std::string bytesOf(const ogg_page &page) {
    return std::string(reinterpret_cast<const char *>(page.header), static_cast<size_t>(page.header_len)) +
           std::string(reinterpret_cast<const char *>(page.body), static_cast<size_t>(page.body_len));
}

/** Has \p stream make pages of all the packets it was given. */
void takePages(ogg_stream_state &stream, std::vector<std::string> &pages) {
    ogg_page page;
    while (ogg_stream_flush(&stream, &page) != 0) {
        pages.push_back(bytesOf(page));
    }
}

/** Writes with \p write into a packet of bits and gives its bytes. */
template <class Write>
std::string packetOf(Write write) {
    oggpack_buffer bits;
    oggpack_writeinit(&bits);
    write(bits);
    std::string packet(reinterpret_cast<const char *>(oggpack_get_buffer(&bits)), static_cast<size_t>(oggpack_bytes(&bits)));
    oggpack_writeclear(&bits);
    return packet;
}

void writeOpening(oggpack_buffer &bits, int kind) {
    oggpack_write(&bits, static_cast<unsigned long>(kind), 8);
    for (char c : std::string("vorbis")) {
        oggpack_write(&bits, static_cast<unsigned long>(c), 8);
    }
}

} // namespace

VorbisSamples vorbisTestSamples(int channels, size_t count) {
    VorbisSamples samples(static_cast<size_t>(channels), std::vector<float>(count));
    for (size_t channel = 0; channel < samples.size(); ++channel) {
        for (size_t i = 0; i < count; ++i) {
            samples[channel][i] = 0.5f * std::sin(0.05f * static_cast<float>(channel + 1) * static_cast<float>(i % 100000));
        }
    }
    return samples;
}

std::vector<std::string> vorbisPages(const VorbisLayout &layout, const VorbisSamples &samples, int serial, size_t commentsSize) {
    vorbis_info info;
    vorbis_info_init(&info);
    if (vorbis_encode_init_vbr(&info, layout.channels, layout.sampleRate, 0.9f) != 0) {
        vorbis_info_clear(&info);
        throw std::invalid_argument("No Vorbis is made of this layout");
    }
    vorbis_comment comments;
    vorbis_comment_init(&comments);
    if (commentsSize > 0) {
        vorbis_comment_add_tag(&comments, "METADATA_BLOCK_PICTURE", std::string(commentsSize, 'A').c_str());
    }
    vorbis_dsp_state state;
    vorbis_analysis_init(&state, &info);
    vorbis_block block;
    vorbis_block_init(&state, &block);
    ogg_stream_state stream;
    ogg_stream_init(&stream, serial);

    std::vector<std::string> pages;
    ogg_packet headers[3];
    vorbis_analysis_headerout(&state, &comments, &headers[0], &headers[1], &headers[2]);
    ogg_stream_packetin(&stream, &headers[0]);
    takePages(stream, pages);
    ogg_stream_packetin(&stream, &headers[1]);
    ogg_stream_packetin(&stream, &headers[2]);
    takePages(stream, pages);

    const size_t count = samples.front().size();
    for (size_t at = 0; at <= count;) {
        const size_t size = std::min<size_t>(count - at, 1024);
        if (size > 0) {
            float **room = vorbis_analysis_buffer(&state, static_cast<int>(size));
            for (size_t channel = 0; channel < samples.size(); ++channel) {
                std::copy_n(samples[channel].begin() + static_cast<ptrdiff_t>(at), size, room[channel]);
            }
        }
        // Nothing written says the sound has ended.
        vorbis_analysis_wrote(&state, static_cast<int>(size));
        while (vorbis_analysis_blockout(&state, &block) == 1) {
            vorbis_analysis(&block, nullptr);
            vorbis_bitrate_addblock(&block);
            ogg_packet packet;
            while (vorbis_bitrate_flushpacket(&state, &packet) != 0) {
                ogg_stream_packetin(&stream, &packet);
                takePages(stream, pages);
            }
        }
        if (size == 0) {
            break;
        }
        at += size;
    }

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&state);
    vorbis_comment_clear(&comments);
    vorbis_info_clear(&info);
    return pages;
}

std::string joined(const std::vector<std::string> &pages, size_t first) {
    std::string bytes;
    for (size_t i = first; i < pages.size(); ++i) {
        bytes += pages[i];
    }
    return bytes;
}

std::vector<std::string> oggPages(const std::vector<std::string> &packets, int serial) {
    ogg_stream_state stream;
    ogg_stream_init(&stream, serial);
    std::vector<std::string> pages;
    for (size_t i = 0; i < packets.size(); ++i) {
        std::string bytes = packets[i];
        ogg_packet packet {};
        packet.packet = reinterpret_cast<unsigned char *>(bytes.data());
        packet.bytes = static_cast<long>(bytes.size());
        packet.b_o_s = i == 0;
        packet.e_o_s = i + 1 == packets.size();
        packet.packetno = static_cast<ogg_int64_t>(i);
        ogg_stream_packetin(&stream, &packet);
        takePages(stream, pages);
    }
    ogg_stream_clear(&stream);
    return pages;
}

std::string vorbisFirstHeader(const VorbisLayout &layout) {
    return packetOf([&layout](oggpack_buffer &bits) {
        writeOpening(bits, 1);
        oggpack_write(&bits, 0, 32);
        oggpack_write(&bits, static_cast<unsigned long>(layout.channels), 8);
        oggpack_write(&bits, static_cast<unsigned long>(layout.sampleRate), 32);
        for (int i = 0; i < 3; ++i) {
            oggpack_write(&bits, 0, 32); // bit rates
        }
        oggpack_write(&bits, 8, 4); // block sizes, by power of two
        oggpack_write(&bits, 11, 4);
        oggpack_write(&bits, 1, 1);
    });
}

std::string vorbisNoComments() {
    return packetOf([](oggpack_buffer &bits) {
        writeOpening(bits, 3);
        oggpack_write(&bits, 0, 32);
        oggpack_write(&bits, 0, 32);
        oggpack_write(&bits, 1, 1);
    });
}

std::string vorbisSetupOfCodebooks(int codebooks, int codewords, int dimensions) {
    return packetOf([=](oggpack_buffer &bits) {
        auto bitsOf = [](int number) {
            int count = 0;
            for (; number > 0; number >>= 1) {
                ++count;
            }
            return count;
        };
        writeOpening(bits, 5);
        oggpack_write(&bits, static_cast<unsigned long>(codebooks - 1), 8);
        for (int i = 0; i < codebooks; ++i) {
            oggpack_write(&bits, 0x564342, 24);
            oggpack_write(&bits, static_cast<unsigned long>(dimensions), 16);
            oggpack_write(&bits, static_cast<unsigned long>(codewords), 24);
            // By length: all of them are as long as they have to be.
            oggpack_write(&bits, 1, 1);
            oggpack_write(&bits, static_cast<unsigned long>(bitsOf(codewords) - 2), 5);
            oggpack_write(&bits, static_cast<unsigned long>(codewords), bitsOf(codewords));
            // They stand for nothing but themselves.
            oggpack_write(&bits, 0, 4);
        }
    });
}

} // namespace audio

} // namespace reone
