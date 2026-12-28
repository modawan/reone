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

#include <memory>
#include <optional>

#include "reone/graphics/aabb.h"

#include "types.h"

namespace reone {

namespace graphics {

struct GraphicsServices;

} // namespace graphics

namespace audio {

struct AudioServices;

}

namespace resource {

struct ResourceServices;

}

namespace scene {

class IRenderPass;
class ISceneGraph;
class IUser;
class ModelSceneNode;

/**
 * What has a place of its own, in the world or at a node of a model it hangs
 * from: a model, a camera, a sound. A part of a model is not one (see
 * ModelNodeSceneNode).
 */
class SceneNode : boost::noncopyable {
public:
    virtual ~SceneNode() = default;

    virtual void update(float dt) {}

    bool isEnabled() const { return _enabled; }
    bool isRendered() const { return _rendered; }
    bool isCulled() const { return _culled; }
    bool isCullingEnabled() const { return _cullingEnabled; }
    bool isPoint() const { return _point; }

    glm::vec3 origin() const;

    float getDistanceTo(const glm::vec3 &point) const;
    float getDistanceTo(const SceneNode &other) const;
    float getSquareDistanceTo(const glm::vec3 &point) const;
    float getSquareDistanceTo(const SceneNode &other) const;

    glm::vec3 getWorldCenterOfAABB() const;

    SceneNodeType type() const { return _type; }
    /** The model it hangs from (ModelSceneNode::attach and ModelSceneNode::hang), or null. */
    ModelSceneNode *holder() { return _holder; }
    /** Whether it hangs from a model, as part of a body or not. */
    bool isHanging() const { return _holder != nullptr; }
    /** Whether this node is \p node, or hangs from it, or from what hangs from it. */
    bool isAtOrBelow(const SceneNode &node) const;
    const graphics::AABB &aabb() const { return _aabb; }
    IUser *user() { return _user; }
    const IUser *user() const { return _user; }
    ISceneGraph &graph() { return _sceneGraph; }

    void setUser(IUser &user) {
        _user = &user;
    }
    void clearUser() { _user = nullptr; }

    // Flags

    void setEnabled(bool enabled) { _enabled = enabled; }
    void setRendered(bool rendered) { _rendered = rendered; }
    void setCulled(bool culled) { _culled = culled; }
    void setCullingEnabled(bool enabled) { _cullingEnabled = enabled; }

    // END Flags

    // Transformations

    /** Where it stands on what it hangs from, or in the world. */
    const glm::mat4 &localTransform() const { return _localTransform; }
    /** Where it stands in the world, by where what it hangs from is now. */
    glm::mat4 absoluteTransform() const;
    glm::mat4 absoluteTransformInverse() const;

    void setLocalTransform(glm::mat4 transform);

    /**
     * Sets a translation along the world axes that the absolute transform
     * takes last: the node keeps its orientation and is moved by \p offset in
     * world space.
     */
    void setWorldOffset(glm::vec3 offset);

    // END Transformations

protected:
    friend class ModelSceneNode;

    SceneNodeType _type;
    ISceneGraph &_sceneGraph;
    graphics::GraphicsServices &_graphicsSvc;
    audio::AudioServices &_audioSvc;
    resource::ResourceServices &_resourceSvc;

    graphics::AABB _aabb;

    IUser *_user {nullptr};

    // Flags

    bool _enabled {true};
    bool _rendered {true}; /**< is this node drawn while enabled? */
    bool _culled {false}; /**< has this node been frustum- or distance-culled? */
    bool _point {true};   /**< is this node represented by a single point?  */

    /**
     * Can this node be culled?
     *
     * For some nodes we disable culling because their position is changed
     * significantly by animations. For example, a node may be at zero position,
     * which is out of frame, but an animation moves in frame.
     */
    bool _cullingEnabled {true};

    // END Flags

    SceneNode(
        SceneNodeType type,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        _type(type),
        _sceneGraph(sceneGraph),
        _graphicsSvc(graphicsSvc),
        _audioSvc(audioSvc),
        _resourceSvc(resourceSvc) {
    }

private:
    ModelSceneNode *_holder {nullptr};
    /** The node of the model it hangs from, by its index (ModelNode::index); none at the model itself. */
    std::optional<uint32_t> _heldAt;

    // Transformations

    glm::mat4 _localTransform {1.0f};
    glm::vec3 _worldOffset {0.0f};
    /** Where it was when what it hung from went, until it is given a place or hung anew. */
    std::unique_ptr<glm::mat4> _leftAt;
    /**
     * The inverse of its transform, kept once something has read it, for one
     * that hangs from nothing. Room walkmeshes never move, and every line test
     * reads theirs.
     */
    mutable std::optional<glm::mat4> _standingInverse;

    // END Transformations

    /** Has it hang from \p holder, at a node of it or at the model itself, or from nothing. */
    void hangFrom(ModelSceneNode *holder, std::optional<uint32_t> at = std::nullopt) {
        _holder = holder;
        _heldAt = at;
        placeChanged();
    }

    void placeChanged() {
        _leftAt.reset();
        _standingInverse.reset();
    }
};

} // namespace scene

} // namespace reone
