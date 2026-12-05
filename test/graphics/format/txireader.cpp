/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "reone/graphics/format/txireader.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stringbuilder.h"

using namespace reone;
using namespace reone::graphics;

TEST(TxiReader, should_load_txi) {
    // given
    auto txiBytes = StringBuilder()
                        .append("blending additive\n")
                        .append("spacingr 0.015625")
                        .string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    auto features = reader.features();
    EXPECT_EQ(static_cast<int>(Texture::Blending::Additive), static_cast<int>(features.blending));
    EXPECT_FLOAT_EQ(features.spacingR, 0.015625f);
}

TEST(TxiReader, preserves_fractional_and_zero_frame_rates) {
    for (const auto &[text, expected] : {std::pair<const char *, float> {".5", 0.5f}, {"12.5", 12.5f}, {"0", 0.0f}}) {
        auto bytes = std::string("proceduretype cycle\nfps ") + text + "\n";
        auto txi = MemoryInputStream(bytes);
        TxiReader reader;
        reader.load(txi);
        EXPECT_FLOAT_EQ(expected, reader.features().fps) << text;
    }
}

TEST(TxiReader, skips_malformed_frame_rates_and_keeps_reading) {
    for (const char *text : {"12.5junk", "nan", "inf", "-0.5", "1e1000"}) {
        auto bytes = std::string("fps .5\nfps ") + text + "\nnumx 4\n";
        auto txi = MemoryInputStream(bytes);
        TxiReader reader;
        reader.load(txi);
        EXPECT_FLOAT_EQ(0.5f, reader.features().fps) << text;
        EXPECT_EQ(4, reader.features().numX) << text;
    }
}
