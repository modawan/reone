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

#include "reone/resource/residency.h"

namespace reone {

namespace resource {

class IModels;
class ITextures;

} // namespace resource

namespace game {

/**
 * When the game lets go of the models and textures it keeps and nothing
 * uses: once they have gone unasked for through a number of loads.
 *
 * Time is the number of loads that have completed. What a load asks for is
 * asked for at the time the load will complete at, and what play asks for at
 * the time of the load that led to it. With a window of N, what was last
 * asked for N completed loads ago or longer is let go of: the last N places
 * loaded are kept as they were. A load that ends without completing counts
 * for nothing.
 *
 * A load that completes makes one sweep due. The sweep is taken a turn at a
 * time, between frames while no load is pending, each turn for about as long
 * as the constructor was told; it goes through the models, then through the
 * textures, once, and is over. A turn's time is one for both: the textures
 * are begun in the turn the models are through in only if some of it is
 * left, and otherwise in the next. Until the next load completes nothing
 * more is looked at. The frame the load completed in is left alone: the sweep begins
 * after the frame that follows it, the first the place is played in.
 */
class ResourceRetirement {
public:
    /** How long a turn may let go of resources for; one resource may take longer. */
    static constexpr std::chrono::microseconds kTurn {2000};

    /** The time, as a turn reads it. */
    using Now = std::function<std::chrono::steady_clock::time_point()>;

    /**
     * @param window how many completed loads a resource is kept through unasked for; 0 keeps everything
     * @param now what a turn reads the time by. The deadline a turn gives the models and textures is a time of the
     *            steady clock, which is what they hold it against: another clock is for stand-ins that keep their own
     */
    ResourceRetirement(resource::IModels &models,
                       resource::ITextures &textures,
                       int window,
                       std::chrono::microseconds turn = kTurn,
                       Now now = std::chrono::steady_clock::now);

    /** A load begins: what is asked for from here on is asked for by it. */
    void loadBegun();

    /** The load that began has completed: time moves on by one, and a sweep is due. */
    void loadCompleted();

    /**
     * One turn of the sweep, if one is due: for after each frame presented
     * while no load is pending. The first call after a load completes lets
     * go of nothing. A load that began and is no longer pending, without
     * having completed, is taken to have ended.
     */
    void turn();

    /** The loads that have completed. */
    resource::DemandTime time() const { return _completed; }
    bool isSweepDue() const { return _due; }

private:
    enum class Stage {
        Models,
        Textures
    };

    resource::IModels &_models;
    resource::ITextures &_textures;
    resource::DemandTime _window;
    std::chrono::microseconds _turn;
    Now _now;

    resource::DemandTime _completed {0};
    bool _loading {false};
    bool _due {false};
    /** No frame has been presented since the load that made the sweep due completed. */
    bool _loadFrame {false};
    Stage _stage {Stage::Models};

    // Of the sweep in hand, for the log.
    resource::ResidencyShare _releasedModels;
    resource::ResidencyShare _releasedTextures;
    int _turns {0};
    std::chrono::steady_clock::duration _longestTurn {};

    void demandAt(resource::DemandTime time);
};

} // namespace game

} // namespace reone
