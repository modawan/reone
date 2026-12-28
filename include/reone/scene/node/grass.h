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
#include "reone/graphics/mesh.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/types.h"

#include "../grassproperties.h"
#include "../node.h"
#include "../windproperties.h"

namespace reone {

namespace graphics {

struct GraphicsServices;

} // namespace graphics

namespace scene {

class CameraSceneNode;

/** The grass of a room's ground. It grows round the camera, in the same places each time, and stays where it is made. */
class GrassSceneNode : public SceneNode {
public:
    GrassSceneNode(
        GrassProperties properties,
        graphics::ModelNode &aabbNode,
        const glm::mat4 &place,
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
        setLocalTransform(place);
    }

    void init();

    void update(float dt) override;

    /** Picks the clusters that \p camera sees, which render draws until the next call. */
    void cullClusters(const CameraSceneNode &camera);

    void render(IRenderPass &pass);

private:
    GrassProperties _properties;
    graphics::ModelNode &_aabbNode;

    /** A face of the ground that grass grows on, in a sphere that holds it and its grass while that stands upright. */
    struct Patch {
        size_t face;
        glm::vec3 centre {0.0f};
        float radius {0.0f};
        std::vector<graphics::GrassInstance> clusters; /**< none once it is out of reach */
    };

    std::vector<Patch> _patches;
    std::vector<graphics::GrassInstance> _visible;
    bool _hasLightmapUV {true};
    /** How far the tops of the clusters in each square of the wind lean. */
    std::array<std::array<glm::vec2, kNumWindCells>, kNumWindCells> _sway {};

    void updateSway(float dt);

    size_t numClustersOn(const graphics::Mesh::Face &face) const;
    std::array<glm::vec3, 3> cornersOf(const Patch &patch) const;
    std::vector<graphics::GrassInstance> grow(const Patch &patch) const;
    int variantAt(float random) const;
};

} // namespace scene

} // namespace reone
