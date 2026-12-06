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

TEST(TxiReader, should_load_random_noise_texture_as_shipped) {
    // given
    auto txiBytes = StringBuilder()
                        .append("proceduretype random\n")
                        .append("defaultwidth 32\n")
                        .append("defaultheight 32\n")
                        .append("channelscale 4\n")
                        .append("0.02\n0.02\n0.02\n0\n")
                        .append("channeltranslate 4\n")
                        .append("0\n0\n0\n1\n")
                        .string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    auto features = reader.features();
    EXPECT_EQ(static_cast<int>(Texture::ProcedureType::Random), static_cast<int>(features.procedureType));
    EXPECT_EQ(32, features.defaultWidth);
    EXPECT_EQ(32, features.defaultHeight);
    EXPECT_EQ(std::vector<float>({0.02f, 0.02f, 0.02f, 0.0f}), features.channelScale);
    EXPECT_EQ(std::vector<float>({0.0f, 0.0f, 0.0f, 1.0f}), features.channelTranslate);
}

TEST(TxiReader, should_not_take_random_procedure_type_in_other_case) {
    // given
    auto txiBytes = StringBuilder().append("proceduretype Random").string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    EXPECT_EQ(static_cast<int>(Texture::ProcedureType::Invalid), static_cast<int>(reader.features().procedureType));
}

TEST(TxiReader, should_read_channel_lists_to_endlist_without_count_and_keep_four_entries) {
    // given
    auto txiBytes = StringBuilder()
                        .append("channelscale\n")
                        .append("0.5\n0.25\n1\n2\n3\n")
                        .append("endlist\n")
                        .append("ChannelTranslate 0\n")
                        .append("defaultwidth 8\n")
                        .string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    auto features = reader.features();
    EXPECT_EQ(std::vector<float>({0.5f, 0.25f, 1.0f, 2.0f}), features.channelScale);
    EXPECT_TRUE(features.channelTranslate.empty());
    EXPECT_EQ(8, features.defaultWidth);
}

TEST(TxiReader, should_end_channel_list_with_too_large_count_at_endlist) {
    // given
    auto txiBytes = StringBuilder()
                        .append("channeltranslate 9\n")
                        .append("0.5\n")
                        .append("endlist\n")
                        .append("defaultheight 16\n")
                        .string();
    auto txi = MemoryInputStream(txiBytes);
    auto reader = TxiReader();

    // when
    reader.load(txi);

    // then
    auto features = reader.features();
    EXPECT_EQ(std::vector<float>({0.5f}), features.channelTranslate);
    EXPECT_EQ(16, features.defaultHeight);
}
