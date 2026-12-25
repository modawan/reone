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

#include "reone/graphics/aabb.h"
#include "reone/system/functionref.h"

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

class SceneNode : boost::noncopyable {
public:
    virtual ~SceneNode() = default;

    virtual void update(float dt);

    bool isEnabled() const { return _enabled; }
    bool isRendered() const { return _rendered; }
    bool isCulled() const { return _culled; }
    bool isCullingEnabled() const { return _cullingEnabled; }
    bool isPoint() const { return _point; }

    glm::vec3 origin() const;
    glm::vec2 origin2D() const;

    float getDistanceTo(const glm::vec3 &point) const;
    float getDistanceTo(const SceneNode &other) const;
    float getSquareDistanceTo(const glm::vec3 &point) const;
    float getSquareDistanceTo(const SceneNode &other) const;
    float getSquareDistanceTo2D(const glm::vec2 &point) const;

    glm::vec3 getWorldCenterOfAABB() const;

    SceneNodeType type() const { return _type; }
    /** The model it hangs from (ModelSceneNode::attach and ModelSceneNode::hang), or null. */
    ModelSceneNode *holder() { return _holder; }
    /** Whether it hangs from a model, as part of a body or not. */
    bool isHanging() const { return _holder != nullptr; }
    /** Visits every node below this one in the order they are drawn: a node, then those below it. */
    void forEachBelow(FunctionRef<void(SceneNode &)> visit);
    void forEachBelow(FunctionRef<void(const SceneNode &)> visit) const;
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

    const glm::mat4 &localTransform() const { return _localTransform; }
    const glm::mat4 &absoluteTransform() const { return _absTransform; }
    /**
     * The inverse of absoluteTransform, worked out on the first read after the
     * transform changes. The reference is to a cache that a move leaves alone
     * and the next read refreshes, so read it again after the node moves.
     */
    const glm::mat4 &absoluteTransformInverse() const {
        if (_absTransformInvStale) {
            _absTransformInv = glm::inverse(_absTransform);
            _absTransformInvStale = false;
        }
        return _absTransformInv;
    }

    void setLocalTransform(glm::mat4 transform);

    /**
     * Sets the local transform and leaves the absolute transforms of this
     * node and its subtree stale. The caller must recompute them from an
     * ancestor before anything reads them, which lets an animated model pose
     * every node and then recompute once.
     */
    void setLocalTransformDeferred(glm::mat4 transform) { _localTransform = std::move(transform); }

    /**
     * Sets a translation along the world axes that the absolute transform
     * takes after the parent's and the local transform: the node keeps the
     * orientation they give it and is moved by \p offset in world space.
     */
    void setWorldOffset(glm::vec3 offset);

    // END Transformations

protected:
    // The scene library's own: the tree that places and draws nodes.
    friend class ModelSceneNode;
    friend class SceneGraph;

    SceneNodeType _type;
    ISceneGraph &_sceneGraph;
    graphics::GraphicsServices &_graphicsSvc;
    audio::AudioServices &_audioSvc;
    resource::ResourceServices &_resourceSvc;

    SceneNode *_parent {nullptr};
    ModelSceneNode *_holder {nullptr};
    /**
     * In insertion order, so children update and draw in the same order on
     * every run. Transparent geometry is composited in this order.
     */
    std::vector<SceneNode *> _children;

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

    // Transformations

    glm::mat4 _localTransform {1.0f};
    glm::mat4 _absTransform {1.0f};
    glm::vec3 _worldOffset {0.0f};

    // END Transformations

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

    void addChild(SceneNode &node);
    void removeChild(SceneNode &node);

    /** Whether this node is \p node, or is below it. */
    bool isAtOrBelow(const SceneNode &node) const;

    void computeAbsoluteTransforms();

    virtual void onAbsoluteTransformChanged() {}

private:
    // Most nodes are bones and hooks whose inverse is rarely read, so it waits until something reads it.
    mutable glm::mat4 _absTransformInv {1.0f};
    mutable bool _absTransformInvStale {false};
};

} // namespace scene

} // namespace reone
