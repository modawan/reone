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

#include "aabb.h"

namespace reone {

namespace graphics {

class Animation;
class ModelNode;

class Model : boost::noncopyable {
public:
    Model(
        std::string name,
        int classification,
        std::shared_ptr<ModelNode> rootNode,
        std::vector<std::shared_ptr<Animation>> animations,
        std::string superModelName,
        float animationScale);

    void init();

    bool isAffectedByFog() const { return _affectedByFog; }

    const std::string &name() const { return _name; }
    int classification() const { return _classification; }
    /** The model header's subclassification flags. */
    int subclassification() const { return _subclassification; }
    std::shared_ptr<ModelNode> rootNode() const { return _rootNode; }
    std::shared_ptr<Model> superModel() const { return _superModel; }
    const std::string &superModelName() const { return _superModelName; }
    float animationScale() const { return _animationScale; }
    const AABB &aabb() const { return _aabb; }
    /** The box of the meshes except saber blades, by which an object is placed in a room. */
    const AABB &meshBox() const { return _meshBox; }

    void setAffectedByFog(bool affected) { _affectedByFog = affected; }
    void setSubclassification(int subclassification) { _subclassification = subclassification; }

    void setSuperModel(std::shared_ptr<Model> superModel) {
        _superModel = std::move(superModel);
    }

    // Nodes

    /** Every node by its index (ModelNode::index), so one comes after its parent. */
    const std::vector<std::shared_ptr<ModelNode>> &nodes() const { return _nodes; }

    std::shared_ptr<ModelNode> getNodeByNumber(uint16_t number) const;
    std::shared_ptr<ModelNode> getNodeByName(const std::string &name) const;
    std::shared_ptr<ModelNode> getNodeByNameRecursive(const std::string &name) const;
    /** The model's AABB mesh node, found once when the model is made; none without one. */
    std::shared_ptr<ModelNode> getAABBNode() const { return _aabbNode; }

    // END Nodes

    // Animations

    std::vector<std::string> getAnimationNames() const;
    std::shared_ptr<Animation> getAnimation(const std::string &name) const;

    /**
     * The scale of the positions of \p animation, played by this model: the
     * product of the animation scales of each model of the supermodel chain
     * that comes before the model that owns it. An animation of this model
     * plays unscaled. None for an animation no model of the chain owns: the
     * scale is the chain's to give, so whoever keeps such an animation to
     * play it later keeps the scale of the chain it took it from with it.
     */
    std::optional<float> animationScaleFor(const Animation &animation) const;

    const std::unordered_map<std::string, std::shared_ptr<Animation>> &animations() const {
        return _animations;
    }

    // END Animations

private:
    std::string _name;
    int _classification;
    int _subclassification {0};
    std::shared_ptr<ModelNode> _rootNode;
    std::unordered_map<std::string, std::shared_ptr<Animation>> _animations;
    std::string _superModelName;
    float _animationScale;

    AABB _aabb;
    AABB _meshBox;
    bool _affectedByFog;
    std::shared_ptr<Model> _superModel;

    std::vector<std::shared_ptr<ModelNode>> _nodes;
    std::unordered_map<uint16_t, std::shared_ptr<ModelNode>> _nodeByNumber;
    std::unordered_map<std::string, std::shared_ptr<ModelNode>> _nodeByName;
    std::shared_ptr<ModelNode> _aabbNode;

    void fillLookups(const std::shared_ptr<ModelNode> &node);
    void computeAABB();
};

} // namespace graphics

} // namespace reone
