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

#include "reone/game/positionlog.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <iomanip>
#include <stdexcept>
#include <unordered_set>

#include <boost/functional/hash.hpp>

#include "reone/game/object.h"
#include "reone/graphics/model.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"

using namespace reone::scene;

namespace reone {

namespace game {

// Calls \p visit with each value of a transform but its last row, which is
// the same in all of them. A negative zero is passed as zero, since the two
// are the same place.
template <class Visitor>
static void visitTransform(const glm::mat4 &transform, Visitor visit) {
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 3; ++row) {
            visit(transform[column][row] + 0.0f);
        }
    }
}

static bool isShown(const SceneNode &node) {
    return node.isEnabled() && node.isRendered();
}

static size_t hashParts(const SceneNode &root) {
    size_t hash = 0;
    const auto hashPart = [&hash](bool shown, const glm::mat4 &transform) {
        boost::hash_combine(hash, shown);
        visitTransform(transform, [&hash](float value) {
            boost::hash_combine(hash, std::bit_cast<uint32_t>(value));
        });
    };
    root.forEachBelow([&hashPart](const SceneNode &node) {
        hashPart(isShown(node), node.absoluteTransform());
        if (node.type() == SceneNodeType::Emitter) {
            const auto &emitter = static_cast<const EmitterSceneNode &>(node);
            auto transform = emitter.absoluteTransform();
            for (const auto &particle : emitter.particles()) {
                transform[3] = glm::vec4(emitter.positionInWorld(particle), 1.0f);
                hashPart(true, transform);
            }
        }
    });
    return hash;
}

PositionLog::PositionLog(const std::filesystem::path &path) :
    _out(path) {
    if (!_out) {
        throw std::runtime_error("Could not open " + path.string());
    }
    // A log cut short by a full disk must not pass for a whole one.
    _out.exceptions(std::ios::badbit | std::ios::failbit);
}

void PositionLog::writeFrame(std::span<const std::shared_ptr<Object>> objects, const ISceneGraph &scene) {
    std::unordered_set<const SceneNode *> written;
    for (const auto &object : objects) {
        const auto node = object->sceneNode();
        written.insert(node.get());
        writeLine(std::to_string(object->id()), node.get(), node ? node->absoluteTransform() : object->transform(), object->tag());
    }
    scene.forEachModelRoot([this, &written](const ModelSceneNode &model) {
        if (!written.contains(&model)) {
            writeLine("-", &model, model.absoluteTransform(), model.model().name());
        }
    });
    _out.flush();
    ++_frame;
}

void PositionLog::writeLine(const std::string &id, const SceneNode *node, const glm::mat4 &transform, std::string name) {
    _out << std::dec << _frame << ' ' << id << ' ' << (node && isShown(*node)) << std::hexfloat;
    visitTransform(transform, [this](float value) { _out << ' ' << value; });
    const size_t parts = node ? hashParts(*node) : 0;
    // A line holds one object or model, and a tag can have a line break.
    std::ranges::replace_if(name, [](char c) { return c == '\r' || c == '\n'; }, ' ');
    _out << ' ' << std::hex << parts << ' ' << name << '\n';
}

} // namespace game

} // namespace reone
