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

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <boost/noncopyable.hpp>
#include <glm/vec2.hpp>

namespace reone {

namespace resource {

class ITwoDAs;
class TwoDA;

} // namespace resource

namespace game {

/** What a row of another table rumbles with. */
struct RumbleCue {
    /** The pattern's row in rumble.2da. */
    int pattern {0};
    /** How near the party leader, in metres, it has to be to rumble. */
    float cutoff {0.0f};
};

/** @return the pattern a row names and its cutoff, 10 metres when it gives none; nothing for a row without a pattern */
std::optional<RumbleCue> readRumbleCue(const resource::TwoDA &table, int row);

/**
 * The patterns of rumble.2da, played on a controller's left and right
 * motors. A pattern gives each motor a strength, 0 to 1, at points in time,
 * and goes in a straight line from one point to the next. A motor is still
 * before its first point and stops at its last one, where that of a looping
 * pattern starts over. A pattern lasts until the last point of either motor.
 */
class GamepadRumble : boost::noncopyable {
public:
    GamepadRumble(resource::ITwoDAs &twoDas) :
        _twoDas(twoDas) {
    }

    /**
     * Starts a pattern. A looping pattern already playing is not started
     * twice.
     *
     * @param pattern the pattern's row
     * @param share how much of its strength it plays with, from 0 to 1
     * @return whether the pattern was started: not one the table lacks
     */
    bool play(int pattern, float share = 1.0f);

    /**
     * Stops every playing instance of a pattern.
     *
     * @return whether one was playing
     */
    bool stop(int pattern);

    void stopAll() {
        _playing.clear();
    }

    /** Moves the playing patterns on by \p dt seconds; those that end stop. */
    void update(float dt);

    /**
     * The strength of the left and right motors, 0 to 1: the strongest that
     * a playing pattern gives each.
     */
    glm::vec2 strength() const;

private:
    struct Point {
        float time {0.0f};
        float strength {0.0f};
    };

    struct Pattern {
        bool looping {false};
        std::vector<Point> left;
        std::vector<Point> right;
        /** Seconds until the last point of either motor. */
        float length {0.0f};
    };

    struct Playing {
        int pattern {0};
        float time {0.0f};
        float share {1.0f};
    };

    resource::ITwoDAs &_twoDas;

    /** The table's patterns by row, read when the first is played. */
    std::optional<std::vector<Pattern>> _patterns;
    std::vector<Playing> _playing;

    const std::vector<Pattern> &patterns();

    static std::vector<Point> motorPoints(const resource::TwoDA &table, int row, const std::string &prefix);
    static float strengthAt(const std::vector<Point> &points, float time);
};

} // namespace game

} // namespace reone
