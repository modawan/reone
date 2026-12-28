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

#pragma once

#include "reone/resource/gff.h"

namespace reone {

namespace resource {

struct JRL {
    struct Entry {
        uint32_t id {0};
        bool end {false};
        Gff::LocText text;
        float xpPercentage {0.0f};
    };

    struct Category {
        std::string tag;
        Gff::LocText name;
        uint32_t priority {0};
        int planetId {-1};
        int plotIndex {-1};
        /** The experience the quest is worth, which scripts can ask for. */
        uint32_t xp {0};
        std::string comment;
        std::vector<Entry> entries;
    };

    std::vector<Category> categories;
};

JRL parseJRL(const Gff &gff);

} // namespace resource

} // namespace reone
