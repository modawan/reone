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

#include "reone/game/gamepadrumble.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <glm/common.hpp>

#include "reone/resource/2da.h"
#include "reone/resource/provider/2das.h"

namespace reone::game {

static constexpr float kDefaultRumbleCutoff = 10.0f;

std::optional<RumbleCue> readRumbleCue(const resource::TwoDA &table, int row) {
    // A "****" cell is blank too, but would read as the number 0.
    if (!table.getStringOpt(row, "rumblepattern")) {
        return std::nullopt;
    }
    return RumbleCue {
        table.getInt(row, "rumblepattern"),
        table.getStringOpt(row, "rumblecutoff") ? table.getFloat(row, "rumblecutoff") : kDefaultRumbleCutoff};
}

// A motor's points, as many as its count column gives: its strength and
// time columns, numbered from 1, with the motor's prefix.
std::vector<GamepadRumble::Point> GamepadRumble::motorPoints(const resource::TwoDA &table, int row, const std::string &prefix) {
    std::vector<Point> points;
    const int count = table.getInt(row, prefix + "samples");
    for (int i = 1; i <= count; ++i) {
        const auto number = std::to_string(i);
        points.push_back({table.getFloat(row, prefix + "time" + number),
                          table.getFloat(row, prefix + "magnitude" + number)});
    }
    return points;
}

const std::vector<GamepadRumble::Pattern> &GamepadRumble::patterns() {
    if (_patterns) {
        return *_patterns;
    }
    _patterns.emplace();
    auto table = _twoDas.get("rumble");
    if (!table) {
        return *_patterns;
    }
    for (int row = 0; row < table->getRowCount(); ++row) {
        Pattern pattern;
        pattern.looping = table->getBool(row, "looping");
        pattern.left = motorPoints(*table, row, "l");
        pattern.right = motorPoints(*table, row, "r");
        for (const auto *points : {&pattern.left, &pattern.right}) {
            if (!points->empty()) {
                pattern.length = std::max(pattern.length, points->back().time);
            }
        }
        _patterns->push_back(std::move(pattern));
    }
    return *_patterns;
}

bool GamepadRumble::play(int pattern, float share) {
    const auto &all = patterns();
    if (pattern < 0 || pattern >= static_cast<int>(all.size())) {
        return false;
    }
    const bool playing = std::any_of(_playing.begin(), _playing.end(), [&](const Playing &each) {
        return each.pattern == pattern;
    });
    if (all[pattern].looping && playing) {
        return false;
    }
    _playing.push_back({pattern, 0.0f, share});
    return true;
}

bool GamepadRumble::stop(int pattern) {
    const auto size = _playing.size();
    _playing.erase(std::remove_if(_playing.begin(), _playing.end(), [&](const Playing &each) {
                       return each.pattern == pattern;
                   }),
                   _playing.end());
    return _playing.size() != size;
}

void GamepadRumble::update(float dt) {
    for (auto it = _playing.begin(); it != _playing.end();) {
        const Pattern &pattern = (*_patterns)[it->pattern];
        it->time += dt;
        if (!pattern.looping && it->time >= pattern.length) {
            it = _playing.erase(it);
            continue;
        }
        ++it;
    }
}

float GamepadRumble::strengthAt(const std::vector<Point> &points, float time) {
    if (points.empty() || time < points.front().time) {
        return 0.0f;
    }
    for (size_t i = 1; i < points.size(); ++i) {
        const Point &from = points[i - 1];
        const Point &to = points[i];
        if (time < to.time) {
            const float along = (time - from.time) / (to.time - from.time);
            return from.strength + (to.strength - from.strength) * along;
        }
    }
    return points.back().strength;
}

glm::vec2 GamepadRumble::strength() const {
    // Each motor ends at its own last point, or starts over there.
    const auto motorStrength = [](const std::vector<Point> &points, bool looping, float time) {
        const float end = points.empty() ? 0.0f : points.back().time;
        if (time >= end && !looping) {
            return 0.0f;
        }
        return strengthAt(points, looping && end > 0.0f ? std::fmod(time, end) : time);
    };
    glm::vec2 result {0.0f};
    for (const auto &playing : _playing) {
        const Pattern &pattern = (*_patterns)[playing.pattern];
        result.x = std::max(result.x, playing.share * motorStrength(pattern.left, pattern.looping, playing.time));
        result.y = std::max(result.y, playing.share * motorStrength(pattern.right, pattern.looping, playing.time));
    }
    return glm::clamp(result, 0.0f, 1.0f);
}

} // namespace reone::game
