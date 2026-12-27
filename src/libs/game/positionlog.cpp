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

// Raise it when a line comes to hold something else, its checksum included, so
// that scripts/compare-frames.py does not compare logs that cannot be alike.
static constexpr int kFormat = 2;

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

static void hashPlace(size_t &hash, const glm::mat4 &transform) {
    visitTransform(transform, [&hash](float value) {
        boost::hash_combine(hash, std::bit_cast<uint32_t>(value));
    });
}

// Takes in where the nodes of a model, its particles and what hangs from it
// are, and what of it is shown.
static void hashModel(size_t &hash, const ModelSceneNode &model) {
    for (const auto &node : model.model().nodes()) {
        hashPlace(hash, model.nodeTransform(node->index()));
    }
    for (const auto *emitter : model.emitters()) {
        for (const auto &particle : emitter->particles()) {
            hashPlace(hash, glm::translate(emitter->positionInWorld(particle)));
        }
    }
    for (const auto &below : model.below()) {
        if (below.part) {
            // A bone shows nothing.
            if (!below.part->modelNode().isDummy()) {
                boost::hash_combine(hash, !below.hidden && below.part->isEnabled());
            }
            continue;
        }
        boost::hash_combine(hash, !below.hidden && isShown(*below.hung));
        hashPlace(hash, below.hung->absoluteTransform());
        if (const auto *hung = below.model()) {
            hashModel(hash, *hung);
        }
    }
}

PositionLog::PositionLog(const std::filesystem::path &path) :
    _out(path) {
    if (!_out) {
        throw std::runtime_error("Could not open " + path.string());
    }
    // A log cut short by a full disk must not pass for a whole one.
    _out.exceptions(std::ios::badbit | std::ios::failbit);
    _out << "format " << kFormat << '\n';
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
    size_t parts = 0;
    if (node && node->type() == SceneNodeType::Model) {
        hashModel(parts, static_cast<const ModelSceneNode &>(*node));
    }
    // A line holds one object or model, and a tag can have a line break.
    std::ranges::replace_if(name, [](char c) { return c == '\r' || c == '\n'; }, ' ');
    _out << ' ' << std::hex << parts << ' ' << name << '\n';
}

} // namespace game

} // namespace reone
