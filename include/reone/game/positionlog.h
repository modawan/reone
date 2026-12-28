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

#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>

namespace reone {

namespace scene {

class ISceneGraph;
class SceneNode;

} // namespace scene

namespace game {

class Object;

/**
 * Writes where things stand, frame by frame, to compare two builds (see
 * doc/frame-comparison.md). The first line is "format" and its number. Each
 * object, and each model in the scene that is no object's, such as a
 * projectile or an effect, takes a line of a frame: the frame's number,
 * the object's id or "-", whether it is shown, its transform column by column
 * without the last row, a checksum of where the nodes of its model and all
 * that hangs from them are and what of it is shown, and the object's tag or
 * the model's name. Numbers are written as hexadecimal floats, which are exact.
 */
class PositionLog {
public:
    /** Opens the log at \p path, over any file there. Throws std::runtime_error when it can't. */
    explicit PositionLog(const std::filesystem::path &path);

    /**
     * Writes a frame of \p objects, none when no area is open, and of the
     * other models in \p scene. Throws std::ios_base::failure when it can't.
     */
    void writeFrame(std::span<const std::shared_ptr<Object>> objects, const scene::ISceneGraph &scene);

private:
    std::ofstream _out;
    int _frame {0};

    /** Writes the line of an object, or of a model, whose scene node is \p node, null for none. */
    void writeLine(const std::string &id, const scene::SceneNode *node, const glm::mat4 &transform, std::string name);
};

} // namespace game

} // namespace reone
