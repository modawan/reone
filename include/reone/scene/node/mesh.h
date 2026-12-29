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

#include <cstdint>

#include "reone/graphics/mesh.h"

#include "../hook.h"

#include "modelnode.h"

namespace reone {

namespace graphics {
struct Material;
}

namespace scene {

class IRenderPass;
class ModelSceneNode;

class MeshSceneNode : public ModelNodeSceneNode {
public:
    MeshSceneNode(ModelSceneNode &model, graphics::ModelNode &modelNode) :
        ModelNodeSceneNode(model, modelNode, SceneNodeType::Mesh) {
    }

    void init();

    void update(float dt) override;

    /**
     * Has what trails behind the mesh follow it to where it is now: the swing
     * of cloth, the blur of a blade. Called when the mesh is to be drawn, once
     * every model has moved. What a mesh moved in updates it was not drawn in
     * does not count.
     */
    void prepareToDraw();
    void render(IRenderPass &pass);
    /**
     * Draws the mesh pushed out along its normals by \p offset, in \p texture,
     * over itself.
     */
    void renderBumpedOutShell(IRenderPass &pass, graphics::Texture &texture, float offset);
    void renderShadow(IRenderPass &pass);
    /** Writes the mesh's depth where it shows. */
    void renderBlendedDepth(IRenderPass &pass);

    bool shouldRender() const;
    bool shouldCastShadows() const;

    bool isTransparent() const;
    /** Whether the mesh is drawn as a hologram, as its model is; a lightsaber's blade is not. */
    bool isHologram() const;
    /**
     * A blended mesh writes its depth where it shows, as an opaque one does,
     * so what it covers stays hidden, and so does a hologram; an additive one
     * does not, and neither does a model drawn see-through or glowing under
     * Force Sight.
     */
    bool writesBlendedDepth() const;

    void setMainTexture(std::shared_ptr<graphics::Texture> texture);
    void setEnvironmentMap(std::shared_ptr<graphics::Texture> texture);
    /** The texture the mesh is drawn with, if it has one. */
    const graphics::Texture *diffuseTexture() const { return _nodeTextures.diffuse.get(); }
    /**
     * Where the mesh comes among its model's meshes, in the order the
     * model's file holds them; the meshes of a model the file refers to
     * are counted where it refers to it.
     */
    int orderInModel() const { return _orderInModel; }
    void setOrderInModel(int order) { _orderInModel = order; }
    /** Whether it is part of a room that doesn't move, which is lit apart. */
    bool isStatic() const { return _static; }
    void setStatic(bool stat) { _static = stat; }
    float alpha() const { return _alpha; }
    const glm::vec3 &selfIllumColor() const { return _selfIllumColor; }
    void setAlpha(float alpha) { _alpha = alpha; }

    AnimatedKeys animatedKeys() const override;
    glm::vec3 animatedValue(graphics::ControllerType type) const override;
    void setAnimatedValue(graphics::ControllerType type, const glm::vec3 &value) override;

    /**
     * Draws this mesh as a beam: a translucent shadow its silhouette casts
     * away from \p target, in place of the mesh itself. Without a target, or
     * once it is gone, the beam is not drawn.
     */
    void setProjectedBeamTarget(Hook target);

private:
    /** A beam's target and the geometry it is rebuilt in each frame. */
    struct ProjectedBeam {
        Hook target;
        std::unique_ptr<graphics::Mesh> mesh;
        std::vector<glm::vec3> sourceVertices;
        std::vector<float> faceSides;
        std::vector<std::pair<uint16_t, uint16_t>> edges;
        std::vector<bool> usedVertices;
        std::vector<uint16_t> nearBySource;
        std::vector<graphics::Mesh::Vertex> vertices;
        std::vector<graphics::Mesh::Face> faces;
    };

    struct NodeTextures {
        std::shared_ptr<graphics::Texture> diffuse;
        std::shared_ptr<graphics::Texture> lightmap;
        std::shared_ptr<graphics::Texture> envmap;
        std::shared_ptr<graphics::Texture> bumpmap;
    } _nodeTextures;

    struct DanglyVertex {
        glm::vec3 position {0.0f};
        glm::vec3 displacement {0.0f};
        /** The displacement before the last step. */
        glm::vec3 prevDisplacement {0.0f};
        glm::vec3 velocity {0.0f};
    };

    /** The swing of a dangly mesh. */
    struct DanglyMesh {
        std::vector<DanglyVertex> vertices;
        /** Where the mesh was when the swing last stepped, or as it came into view after that. */
        glm::mat4 prevTransform {1.0f};
        /** Seconds passed that the swing has not yet been stepped over. */
        float pendingTime {0.0f};
        /** How far into the next step the swing is drawn, from 0 to 1. */
        float stepFraction {0.0f};
    };

    /** The trail of a lightsaber's blade. */
    struct SaberMesh {
        glm::mat4 transform {1.0f};     /**< as the mesh was last made ready to draw */
        glm::mat4 prevTransform {1.0f}; /**< the one in the frame before */
        float trailSpan {0.0f};
    };

    glm::vec2 _uvOffset {0.0f};
    float _alpha {1.0f};
    bool _static {false};
    uint8_t _unseen {2}; /**< updates since it was last drawn, two for any more */
    int _orderInModel {0};
    glm::vec3 _selfIllumColor {0.0f};

    // Each only on a mesh of its kind.
    std::unique_ptr<DanglyMesh> _dangly;
    std::unique_ptr<SaberMesh> _saber;
    std::unique_ptr<ProjectedBeam> _projectedBeam;

    void initTextures();
    void initDanglyMesh();

    void refreshAdditionalTextures();
    std::shared_ptr<graphics::Texture> &nodeTexture(graphics::TextureUsage usage);

    bool isLightingEnabled() const;
    /** The skinning transforms of the bones, in this node's space. The next call reuses what it returns. */
    const std::vector<glm::mat4> &skinBoneTransforms() const;
    /** Draws the mesh, skinned or dangling as it is, with \p material. */
    void drawWithMaterial(IRenderPass &pass, graphics::Material &material);
    /** Adds \p texture to \p material as its main texture, at its current frame if it has frames. */
    void addMainTexture(graphics::Material &material, graphics::Texture &texture) const;
    /** Adds the hologram texture to \p material, at its current frame if it has frames, when drawn as one. */
    void addHologramTexture(graphics::Material &material) const;
    /** Sets the Force Sight look of the model on \p material. */
    void applyForceSight(graphics::Material &material) const;
    /** Rebuilds the beam geometry for where the target is now and draws it. */
    void renderProjectedBeam(IRenderPass &pass);
    /** Where the trail of a saber blade drawn at \p drawnAt ends, in world space. */
    glm::mat4 saberTrailEnd(const glm::mat4 &drawnAt) const;

    // Animation

    void updateUVAnimation(float dt, const graphics::ModelNode::TriangleMesh &mesh);
    /** Swings the mesh over the time that has passed, and with \p startAgain as if it had not moved in it. */
    void swingDanglyMesh(bool startAgain);
    /**
     * Moves the swing on by \p step seconds, in which the mesh moved and the
     * wind blew as given, in its own space: \p turn and \p shift take a point
     * left behind to where the mesh now has it.
     */
    void stepDanglyMesh(float step, const glm::mat3 &turn, const glm::vec3 &shift, const glm::vec3 &objSpaceWind);

    // END Animation
};

} // namespace scene

} // namespace reone
