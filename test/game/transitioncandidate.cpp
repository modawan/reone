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

#include "reone/game/transitioncandidate.h"

using namespace reone;
using namespace reone::game;

TEST(TransitionDestinationDisplayName, should_remove_authored_k1_location_prefix) {
    EXPECT_EQ(transitionDestinationDisplayName("Dantooine - Courtyard"), "Courtyard");
    EXPECT_EQ(transitionDestinationDisplayName("Taris - Lower City"), "Lower City");
}

TEST(TransitionDestinationDisplayName, should_preserve_bare_destination) {
    EXPECT_EQ(transitionDestinationDisplayName("Lower City"), "Lower City");
    EXPECT_TRUE(transitionDestinationDisplayName("").empty());
}

TEST(TransitionDestinationDisplayName, should_preserve_ordinary_internal_hyphens) {
    EXPECT_EQ(transitionDestinationDisplayName("Landing-Platform"), "Landing-Platform");
    EXPECT_EQ(transitionDestinationDisplayName("Taris - Lower-City Annex"), "Lower-City Annex");
    EXPECT_EQ(transitionDestinationDisplayName("World - District - Annex"), "District - Annex");
}
