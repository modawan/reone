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

#include "reone/game/surfaces.h"
#include "reone/resource/container/memory.h"
#include "reone/resource/format/2dawriter.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryoutput.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

TEST(Surfaces, walls_are_the_surfaces_checked_when_walking_that_are_not_walkable) {
    TwoDA::Builder rows;
    rows.columns({"walk", "walkcheck"});
    rows.row({"0", "0"});
    rows.row({"1", "1"});
    rows.row({"0", "1"});
    rows.row({"1", "0"});
    rows.row({"2", "1"}); // only a walk cell of 1 puts a surface among the walkable
    while (rows.build()->getRowCount() < static_cast<int>(graphics::SurfaceSet::kCount)) {
        rows.row({"0", "0"});
    }
    rows.row({"0", "1"}); // past what a set holds, where it would stand for the first row
    const auto table = rows.build();
    ByteBuffer bytes;
    MemoryOutputStream stream(bytes);
    TwoDAWriter(*table).save(stream);
    auto container = std::make_unique<MemoryResourceContainer>();
    container->add(ResourceId("surfacemat", ResType::TwoDA), std::move(bytes));
    Resources resources;
    resources.add(std::move(container));
    TwoDAs twoDas(resources);
    Surfaces surfaces(twoDas);

    surfaces.init();

    EXPECT_EQ(graphics::SurfaceSet({2, 4}), surfaces.getBlockingSurfaces());
}
