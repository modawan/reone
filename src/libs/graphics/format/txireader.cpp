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

#include "reone/graphics/format/txireader.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <stdexcept>

#include "reone/system/logutil.h"
#include "reone/system/stream/input.h"
#include "reone/system/textreader.h"

namespace reone {

namespace graphics {

void TxiReader::load(IInputStream &in) {
    auto reader = TextReader(in);
    while (auto line = reader.readLine()) {
        if (!line) {
            break;
        }
        std::vector<std::string> tokens;
        auto trimmed = boost::trim_copy(*line);
        boost::split(tokens, trimmed, boost::is_space(), boost::token_compress_on);
        // A line whose number does not read is passed over.
        try {
            processLine(tokens);
        } catch (const std::logic_error &) {
            warn("TXI: unreadable line: " + trimmed);
        }
    }
}

static Texture::ProcedureType parseProcedureType(const std::string &str) {
    Texture::ProcedureType result = Texture::ProcedureType::Invalid;
    if (str == "cycle") {
        result = Texture::ProcedureType::Cycle;
    } else if (str == "arturo") {
        result = Texture::ProcedureType::Arturo;
    } else if (str == "water") {
        result = Texture::ProcedureType::Water;
    } else if (str == "random") {
        result = Texture::ProcedureType::Random;
    } else {
        warn("TXI: invalid procedure type: " + str);
    }
    return result;
}

void TxiReader::processLine(const std::vector<std::string> &tokens) {
    std::string key;

    switch (_state) {
    case State::None:
        key = boost::to_lower_copy(tokens[0]);
        if (key == "upperleftcoords") {
            beginCoords(State::UpperLeftCoords, tokens);
            break;
        }
        if (key == "lowerrightcoords") {
            beginCoords(State::LowerRightCoords, tokens);
            break;
        }
        if (key == "channelscale") {
            beginCoords(State::ChannelScale, tokens);
            break;
        }
        if (key == "channeltranslate") {
            beginCoords(State::ChannelTranslate, tokens);
            break;
        }
        // Every other key takes a value.
        if (tokens.size() < 2) {
            break;
        }
        if (key == "blending") {
            _features.blending = parseBlending(tokens[1]);
        } else if (key == "wateralpha") {
            _features.waterAlpha = stof(tokens[1]);
        } else if (key == "cube") {
            _features.cube = stoi(tokens[1]) != 0;
        } else if (key == "envmaptexture") {
            _features.envmapTexture = tokens[1];
        } else if (key == "bumpyshinytexture") {
            _features.bumpyShinyTexture = tokens[1];
        } else if (key == "bumpmaptexture") {
            _features.bumpmapTexture = tokens[1];
        } else if (key == "bumpmapscaling") {
            _features.bumpMapScaling = stof(tokens[1]);
        } else if (key == "numchars") {
            _features.numChars = stoi(tokens[1]);
        } else if (key == "fontheight") {
            _features.fontHeight = stof(tokens[1]);
        } else if (key == "spacingr") {
            _features.spacingR = stof(tokens[1]);
        } else if (key == "spacingb") {
            _features.spacingB = stof(tokens[1]);
        } else if (key == "proceduretype") {
            _features.procedureType = parseProcedureType(tokens[1]);
        } else if (key == "numx") {
            // A grid of frames is at least one frame across and down.
            _features.numX = std::max(1, stoi(tokens[1]));
        } else if (key == "numy") {
            _features.numY = std::max(1, stoi(tokens[1]));
        } else if (key == "fps") {
            _features.fps = stof(tokens[1]);
        } else if (key == "defaultwidth") {
            _features.defaultWidth = stoi(tokens[1]);
        } else if (key == "defaultheight") {
            _features.defaultHeight = stoi(tokens[1]);
        } else if (key == "decal") {
            _features.decal = stoi(tokens[1]) != 0;
        }
        break;

    case State::UpperLeftCoords:
    case State::LowerRightCoords:
        processCoordLine(tokens);
        break;

    case State::ChannelScale:
    case State::ChannelTranslate:
        processChannelLine(tokens);
        break;
    }
}

// A count after the key gives the number of coordinate lines that follow;
// without one, they run to a line starting with "endlist". A count of 0 or
// less takes no lines.
void TxiReader::beginCoords(State state, const std::vector<std::string> &tokens) {
    const char *countText = tokens.size() < 2 ? "" : tokens[1].c_str();
    char *end = nullptr;
    const long count = std::strtol(countText, &end, 10);
    if (end == countText) {
        _coordsToEndList = true;
        _state = state;
        return;
    }
    _coordsToEndList = false;
    if (count > 0) {
        _coordLinesLeft = static_cast<int>(std::min<long>(count, INT_MAX));
        _state = state;
    }
}

// Every line of a list is a coordinate. Its numbers are read up to the first
// that is missing or does not read, and those not read are 0.
void TxiReader::processCoordLine(const std::vector<std::string> &tokens) {
    if (_coordsToEndList && boost::starts_with(tokens[0], "endlist")) {
        _state = State::None;
        return;
    }
    glm::vec3 coord {0.0f};
    for (size_t i = 0; i < 3 && i < tokens.size(); ++i) {
        const char *text = tokens[i].c_str();
        char *end = nullptr;
        const double value = std::strtod(text, &end);
        if (end == text) {
            break;
        }
        coord[static_cast<glm::length_t>(i)] = static_cast<float>(value);
    }
    auto &coords = _state == State::UpperLeftCoords ? _features.upperLeftCoords : _features.lowerRightCoords;
    coords.push_back(coord);
    if (!_coordsToEndList && --_coordLinesLeft == 0) {
        _state = State::None;
    }
}

// Every line of a channel list is one number, for the channel of the same
// place in the list: red, green, blue, then alpha. A line that does not read
// is 0, and lines past the fourth are not kept. The list ends at a line
// starting with "endlist" even when a count was given.
void TxiReader::processChannelLine(const std::vector<std::string> &tokens) {
    if (boost::starts_with(tokens[0], "endlist")) {
        _state = State::None;
        return;
    }
    const char *text = tokens[0].c_str();
    char *end = nullptr;
    double value = std::strtod(text, &end);
    if (end == text) {
        value = 0.0;
    }
    auto &values = _state == State::ChannelScale ? _features.channelScale : _features.channelTranslate;
    if (values.size() < 4) {
        values.push_back(static_cast<float>(value));
    }
    if (!_coordsToEndList && --_coordLinesLeft == 0) {
        _state = State::None;
    }
}

Texture::Blending TxiReader::parseBlending(const std::string &s) const {
    // The blendings are named in lower case; a name in any other case is not
    // one.
    if (s == "additive") {
        return Texture::Blending::Additive;
    } else if (s == "punchthrough") {
        return Texture::Blending::PunchThrough;
    } else if (s == "default") {
        return Texture::Blending::Default;
    } else {
        warn("TXI: unsupported blending: " + s);
        return Texture::Blending::None;
    }
}

} // namespace graphics

} // namespace reone
