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

#include "reone/graphics/model.h"

#include "reone/graphics/animation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/types.h"
#include "reone/system/logutil.h"

namespace reone {

namespace graphics {

Model::Model(
    std::string name,
    int classification,
    std::shared_ptr<ModelNode> rootNode,
    std::vector<std::shared_ptr<Animation>> animations,
    std::string superModelName,
    float animationScale) :
    _name(std::move(name)),
    _classification(classification),
    _rootNode(rootNode),
    _superModelName(std::move(superModelName)),
    _animationScale(animationScale) {

    if (_rootNode) {
        fillLookups(_rootNode);
    }
    computeAABB();
    for (auto &node : _nodeByNumber) {
        if (node.second->isAABBMesh()) {
            _aabbNode = node.second;
            break;
        }
    }

    for (auto &anim : animations) {
        _animations[anim->name()] = anim;
    }
}

void Model::fillLookups(const std::shared_ptr<ModelNode> &node) {
    node->setIndex(static_cast<uint32_t>(_nodes.size()));
    _nodes.push_back(node);
    _nodeByNumber[node->number()] = node;
    _nodeByName[node->name()] = node;

    for (auto &child : node->children()) {
        fillLookups(child);
    }
}

void Model::computeAABB() {
    _aabb.reset();
    _meshBox.reset();

    for (auto &node : _nodeByNumber) {
        auto mesh = node.second->mesh();
        if (mesh && mesh->mesh) {
            const AABB box {mesh->mesh->aabb() * node.second->absoluteTransform()};
            _aabb.expand(box);
            if (!mesh->saber) {
                _meshBox.expand(box);
            }
        }
    }
}

void Model::init() {
    _rootNode->init();
}

std::shared_ptr<ModelNode> Model::getNodeByNumber(uint16_t number) const {
    auto it = _nodeByNumber.find(number);
    return it != _nodeByNumber.end() ? it->second : nullptr;
}

std::shared_ptr<ModelNode> Model::getNodeByName(const std::string &name) const {
    auto it = _nodeByName.find(name);
    return it != _nodeByName.end() ? it->second : nullptr;
}

std::shared_ptr<ModelNode> Model::getNodeByNameRecursive(const std::string &name) const {
    auto it = _nodeByName.find(name);
    if (it != _nodeByName.end()) {
        return it->second;
    }
    if (_superModel) {
        return _superModel->getNodeByNameRecursive(name);
    } else {
        return nullptr;
    }
}

std::vector<std::string> Model::getAnimationNames() const {
    std::vector<std::string> result;

    if (_superModel) {
        std::vector<std::string> superAnims(_superModel->getAnimationNames());
        for (auto &anim : superAnims) {
            result.push_back(anim);
        }
    }
    for (auto &anim : _animations) {
        result.push_back(anim.first);
    }

    return result;
}

// Animation names are read in lower case and looked up without regard to case.
std::shared_ptr<Animation> Model::getAnimation(const std::string &name) const {
    auto maybeAnim = _animations.find(boost::to_lower_copy(name));
    if (maybeAnim != _animations.end())
        return maybeAnim->second;

    std::shared_ptr<Animation> anim;
    if (_superModel) {
        anim = _superModel->getAnimation(name);
    }

    return anim;
}

std::optional<float> Model::animationScaleFor(const Animation &animation) const {
    float scale = 1.0f;
    for (const Model *model = this; model; model = model->_superModel.get()) {
        auto owned = model->_animations.find(animation.name());
        if (owned != model->_animations.end() && owned->second.get() == &animation) {
            return scale;
        }
        scale *= model->_animationScale;
    }
    return std::nullopt;
}

} // namespace graphics

} // namespace reone
