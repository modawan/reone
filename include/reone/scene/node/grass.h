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

#include <array>

#include "reone/graphics/grass.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/types.h"

#include "../grassproperties.h"
#include "../node.h"
#include "../windproperties.h"

namespace reone {

namespace graphics {

class Camera;

struct GraphicsServices;

} // namespace graphics

namespace scene {

/**
 * The grass of a room's ground, which grows round the camera. Clusters keep the
 * place they grew at, so the node must not move after that.
 */
class GrassSceneNode : public SceneNode {
public:
    GrassSceneNode(
        GrassProperties properties,
        graphics::ModelNode &aabbNode,
        ISceneGraph &sceneGraph,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        SceneNode(
            SceneNodeType::Grass,
            sceneGraph,
            graphicsSvc,
            audioSvc,
            resourceSvc),
        _properties(std::move(properties)),
        _aabbNode(aabbNode) {
    }

    void init();

    void update(float dt) override;

    /** Picks the clusters that \p camera sees, which render draws until the next call. */
    void cullClusters(const graphics::Camera &camera);

    void render(IRenderPass &pass);

    int getNumClustersInFace(float area) const;
    int getRandomGrassVariant() const;

private:
    GrassProperties _properties;
    graphics::ModelNode &_aabbNode;

    /** A face of the ground that grass grows on. */
    struct Patch {
        size_t face;
        float distance2 {0.0f}; /**< from the camera, squared */
        bool grown {false};
    };

    struct Cluster {
        size_t patch;
        graphics::GrassInstance instance;
    };

    std::vector<Patch> _patches;
    std::vector<Cluster> _clusters; /**< those of the grown patches, in the order they grew */
    std::vector<graphics::GrassInstance> _visible;
    bool _hasLightmapUV {true};
    /** How far the tops of the clusters in each square of the wind lean. */
    std::array<std::array<glm::vec2, kNumWindCells>, kNumWindCells> _sway {};

    void updateSway(float dt);
};

} // namespace scene

} // namespace reone
