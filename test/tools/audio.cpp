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

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/tools/legacy/audio.h"

#include "../fixtures/flac.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::resource;

TEST(AudioTool, should_decode_a_sound_by_its_bytes_whatever_its_name) {
    const FlacLayout layout {2, 24, 48000};
    auto samples = flacTestSamples(layout, 1000);
    auto flac = flacOf(layout, samples, 400);

    for (auto type : {ResType::Wav, ResType::Mp3}) {
        MemoryInputStream sound(flac);
        auto clip = AudioTool::decode(sound, type);

        ASSERT_TRUE(static_cast<bool>(clip));
        ByteBuffer given;
        for (int i = 0; i < clip->getFrameCount(); ++i) {
            const auto &frame = clip->getFrame(i);
            EXPECT_EQ((SampleFormat {2, 48000, SampleType::Int16}), frame.format);
            given.insert(given.end(), frame.samples.begin(), frame.samples.end());
        }
        EXPECT_EQ(flacDecoded(layout, samples), given);
    }
}
