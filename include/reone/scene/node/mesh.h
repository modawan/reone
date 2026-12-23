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

#include "reone/graphics/mesh.h"

#include "modelnode.h"

namespace reone {

namespace graphics {
struct Material;
}

namespace scene {

class ModelSceneNode;

class MeshSceneNode : public ModelNodeSceneNode {
public:
    MeshSceneNode(
        ModelSceneNode &model,
        graphics::ModelNode &modelNode,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        ModelNodeSceneNode(
            modelNode,
            SceneNodeType::Mesh,
            sceneGraph,
            graphicsSvc,
            audioSvc,
            resourceSvc),
        _model(model) {
    }

    void init();

    void update(float dt) override;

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

    ModelSceneNode &model() { return _model; }
    const ModelSceneNode &model() const { return _model; }

    void setMainTexture(std::shared_ptr<graphics::Texture> texture) override;
    void setEnvironmentMap(std::shared_ptr<graphics::Texture> texture) override;
    /** The texture the mesh is drawn with, if it has one. */
    const graphics::Texture *diffuseTexture() const { return _nodeTextures.diffuse.get(); }
    /**
     * Where the mesh comes among its model's meshes, in the order the
     * model's file holds them; the meshes of a model the file refers to
     * are counted where it refers to it.
     */
    int orderInModel() const { return _orderInModel; }
    void setOrderInModel(int order) { _orderInModel = order; }
    float alpha() const { return _alpha; }
    const glm::vec3 &selfIllumColor() const { return _selfIllumColor; }
    void setAlpha(float alpha) { _alpha = alpha; }
    void setSelfIllumColor(glm::vec3 color) { _selfIllumColor = std::move(color); }
    /**
     * Draws this mesh as a beam: a translucent shadow its silhouette casts
     * away from \p target, in place of the mesh itself.
     */
    void setProjectedBeamTarget(const SceneNode &target);
    /** Leaves the beam without a target; it is not drawn until it has one. */
    void clearProjectedBeamTarget();
    /** The node this mesh's beam is cast from, if it has one. */
    const SceneNode *projectedBeamTarget() const {
        return _projectedBeam && _projectedBeam->target ? &_projectedBeam->target->get() : nullptr;
    }

private:
    /** A beam's target and the geometry it is rebuilt in each frame. */
    struct ProjectedBeam {
        std::optional<std::reference_wrapper<const SceneNode>> target;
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

    struct DanglyMesh {
        std::vector<DanglyVertex> vertices;
        glm::vec3 prevWorldPos {0.0f};
        /** Whether the swing has stepped from a world position yet. */
        bool started {false};
        /** Seconds passed that the swing has not yet been stepped over. */
        float pendingTime {0.0f};
        /** How far into the next step the swing is drawn, from 0 to 1. */
        float stepFraction {0.0f};
    } _dangly;

    struct SaberVertex {
        glm::vec3 position {0.0f};
        glm::vec3 displacement {0.0f};
    };

    struct SaberMesh {
        glm::mat4 drawnTransform {1.0f};
        glm::mat4 prevTransform {1.0f};
        float trailSpan {0.0f};
    } _saber;

    ModelSceneNode &_model;

    glm::vec2 _uvOffset {0.0f};
    float _alpha {1.0f};
    int _orderInModel {0};
    glm::vec3 _selfIllumColor {0.0f};

    std::unique_ptr<ProjectedBeam> _projectedBeam;

    // Kept between draws, so drawing a skinned or dangly mesh does not allocate.
    std::vector<glm::mat4> _skinBones;
    std::vector<glm::vec4> _danglyPositions;

    void initTextures();
    void initDanglyMesh();

    void refreshAdditionalTextures();
    std::shared_ptr<graphics::Texture> &nodeTexture(graphics::TextureUsage usage);

    bool isLightingEnabled() const;
    /** Fills _skinBones with the skinning transforms of the bones, in this node's space. */
    void buildSkinBoneTransforms();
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
    /** Where the saber blade's trail ends, in world space. */
    glm::mat4 saberTrailEnd() const;

    // Animation

    void updateUVAnimation(float dt, const graphics::ModelNode::TriangleMesh &mesh);
    void updateDanglyAnimation(float dt, const graphics::ModelNode::Danglymesh &mesh);
    /** Steps the swing \p steps times, the mesh's move since the last step going into the first. */
    void stepDanglyAnimation(int steps, const graphics::ModelNode::Danglymesh &mesh);
    /** One step of the swing, \p step seconds long. */
    void swingDanglyMesh(float step, const glm::vec3 &objSpaceDeltaPos, const glm::vec3 &objSpaceWind, const graphics::ModelNode::Danglymesh &mesh);
    void updateSaberAnimation(float dt);

    // END Animation
};

} // namespace scene

} // namespace reone
