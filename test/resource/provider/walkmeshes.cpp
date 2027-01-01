/*
 * Copyright (c) 2027 The reone project contributors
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

#include "reone/graphics/walkmesh.h"
#include "reone/resource/exception/readfailed.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/resources.h"

#include "../../fixtures/archive.h"
#include "../../fixtures/resource.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

// A room without a walkmesh is one that is only looked at. One whose walkmesh
// is there and cannot be read is not taken for such a room, whatever it cannot
// be read for, and the failure says which walkmesh it was and why.
TEST(Walkmeshes, tells_a_room_without_a_walkmesh_from_one_whose_walkmesh_cannot_be_read) {
    const std::string whole = std::string("BWM V1.0\x01\x00\x00\x00", 12) + std::string(124, '\0');
    TmpDir folder("reone_test_walkmeshes");
    detail::writeFile(folder.path / "whole.wok", whole);
    detail::writeFile(folder.path / "cut.wok", whole.substr(0, 40));
    detail::writeFile(folder.path / "other.wok", std::string(136, '\0'));
    detail::writeFile(folder.path / "gone.wok", whole);
    Resources resources;
    resources.addFolder(folder.path);
    std::filesystem::remove(folder.path / "gone.wok");
    Walkmeshes walkmeshes(resources);

    EXPECT_TRUE(walkmeshes.get("whole", ResType::Wok));
    EXPECT_FALSE(walkmeshes.get("none", ResType::Wok));
    const std::vector<std::pair<std::string, std::string>> refused {
        {"cut", "unexpected end of data"}, {"other", "BWM signature"}, {"gone", "gone.wok"}};
    for (const auto &[name, reason] : refused) {
        try {
            walkmeshes.get(name, ResType::Wok);
            FAIL() << name << " was not refused";
        } catch (const ResourceReadException &e) {
            EXPECT_EQ(ResourceId(name, ResType::Wok), e.id());
            EXPECT_NE(std::string::npos, std::string(e.what()).find(reason)) << e.what();
        }
    }
}
