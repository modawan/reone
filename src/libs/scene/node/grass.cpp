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

#include "reone/scene/node/grass.h"

#include "reone/graphics/barycentricutil.h"
#include "reone/graphics/camera.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/triangleutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

// The most clusters a room has at once. Arbitrary, and big fields reach it.
static constexpr size_t kMaxClustersInRoom = 2048;
static constexpr float kGrassDensityFactor = 0.25f;

static constexpr float kMaxClusterDistance = 32.0f;
static constexpr float kMaxClusterDistance2 = kMaxClusterDistance * kMaxClusterDistance;

void GrassSceneNode::init() {
    // Compute grass faces
    const auto &faces = _aabbNode.mesh()->mesh->faces();
    for (size_t faceIdx = 0; faceIdx < faces.size(); ++faceIdx) {
        auto &face = faces[faceIdx];
        if (_properties.materials.count(face.material) == 0) {
            continue;
        }
        _patches.push_back({.face = faceIdx});
        if (!_aabbNode.mesh()->mesh->tryFaceUV2(face, glm::vec3(1.0f, 0.0f, 0.0f))) {
            _hasLightmapUV = false;
        }
    }
}

// The tops settle where the wind holds them, as far from upright as its speed,
// and bigger grass gets there sooner.
void GrassSceneNode::updateSway(float dt) {
    const float kept = glm::exp(-_properties.quadSize * dt);
    for (int x = 0; x < kNumWindCells; ++x) {
        for (int y = 0; y < kNumWindCells; ++y) {
            const auto wind = glm::vec2(_sceneGraph.windAt(glm::vec3(x, y, 0.0f)));
            _sway[x][y] = glm::mix(wind, _sway[x][y], kept);
        }
    }
}

void GrassSceneNode::update(float dt) {
    if (!_enabled) {
        return;
    }
    updateSway(dt);
    auto camera = _sceneGraph.camera();
    if (!camera) {
        return;
    }
    const auto &mesh = *_aabbNode.mesh()->mesh;
    const auto &faces = mesh.faces();
    const glm::vec3 meshSpaceCameraPos(absoluteTransformInverse() * glm::vec4(camera->get().origin(), 1.0f));

    // Faces out of reach lose their grass
    for (auto &patch : _patches) {
        patch.distance2 = glm::distance2(faces[patch.face].centroid, meshSpaceCameraPos);
        if (patch.distance2 > kMaxClusterDistance2) {
            patch.grown = false;
        }
    }
    std::erase_if(_clusters, [this](const auto &cluster) { return !_patches[cluster.patch].grown; });

    if (_clusters.size() == kMaxClustersInRoom) {
        return;
    }

    // Bare faces within reach grow theirs, the closest first
    std::vector<size_t> bare;
    for (size_t i = 0; i < _patches.size(); ++i) {
        if (!_patches[i].grown && _patches[i].distance2 <= kMaxClusterDistance2) {
            bare.push_back(i);
        }
    }
    std::ranges::stable_sort(bare, {}, [this](size_t i) { return _patches[i].distance2; });
    for (auto i : bare) {
        const int numFree = static_cast<int>(kMaxClustersInRoom - _clusters.size());
        if (numFree == 0) {
            return;
        }
        _patches[i].grown = true;
        const auto &face = faces[_patches[i].face];
        const auto verts = mesh.faceVertexCoords(face);
        const int numClusters = std::min(getNumClustersInFace(face.area), numFree);
        for (int j = 0; j < numClusters; ++j) {
            const auto baryPosition = getRandomBarycentric();
            GrassInstance instance;
            instance.position = absoluteTransform() * glm::vec4(barycentricToCartesian(verts[0], verts[1], verts[2], baryPosition), 1.0f);
            instance.variant = getRandomGrassVariant();
            if (_hasLightmapUV) {
                instance.lightmapUV = *mesh.tryFaceUV2(face, baryPosition);
            }
            _clusters.push_back({.patch = i, .instance = instance});
        }
    }
}

void GrassSceneNode::cullClusters(const Camera &camera) {
    _visible.clear();
    for (const auto &cluster : _clusters) {
        if (!camera.isInFrustum(cluster.instance.position)) {
            continue;
        }
        auto &instance = _visible.emplace_back(cluster.instance);
        instance.sway = _sway[windCell(instance.position.x)][windCell(instance.position.y)];
    }
}

void GrassSceneNode::render(IRenderPass &pass) {
    if (_visible.empty()) {
        return;
    }
    std::optional<std::reference_wrapper<Texture>> lightmap;
    if (_hasLightmapUV && !_aabbNode.mesh()->lightmap.empty()) {
        lightmap = *_resourceSvc.textures.get(_aabbNode.mesh()->lightmap, TextureUsage::Lightmap);
    }
    for (size_t first = 0; first < _visible.size(); first += kMaxGrassClusters) {
        const auto count = std::min<size_t>(kMaxGrassClusters, _visible.size() - first);
        pass.drawGrass(kMaxClusterDistance,
                       _properties.quadSize,
                       _properties.selfIllumColor,
                       _sceneGraph.isFogEnabled(),
                       *_properties.texture,
                       lightmap,
                       std::vector<GrassInstance>(_visible.begin() + first, _visible.begin() + first + count));
    }
}

int GrassSceneNode::getNumClustersInFace(float area) const {
    return static_cast<int>(glm::round(kGrassDensityFactor * _properties.density * area));
}

int GrassSceneNode::getRandomGrassVariant() const {
    float sum = _properties.probabilities[0] + _properties.probabilities[1] + _properties.probabilities[2] + _properties.probabilities[3];
    float val = randomFloat(0.0f, 1.0f) * sum;
    float upper = 0.0f;
    for (int i = 0; i < 3; ++i) {
        upper += _properties.probabilities[i];
        if (val < upper) {
            return i;
        }
    }
    return 3;
}

} // namespace scene

} // namespace reone
