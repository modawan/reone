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

#include "../texture.h"

namespace reone {

class IInputStream;

namespace graphics {

class TxiReader {
public:
    void load(IInputStream &in);

    const Texture::Features &features() const { return _features; }

private:
    enum class State {
        None,
        UpperLeftCoords,
        LowerRightCoords,
        ChannelScale,
        ChannelTranslate
    };

    Texture::Features _features;
    State _state {State::None};
    /** The lines a counted coordinate list still takes. */
    int _coordLinesLeft {0};
    /** The coordinate list runs to a line starting with "endlist" rather than a count. */
    bool _coordsToEndList {false};

    void processLine(const std::vector<std::string> &tokens);
    void beginCoords(State state, const std::vector<std::string> &tokens);
    void processCoordLine(const std::vector<std::string> &tokens);
    void processChannelLine(const std::vector<std::string> &tokens);
    Texture::Blending parseBlending(const std::string &s) const;
};

} // namespace graphics

} // namespace reone
