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
#include "reone/graphics/di/services.h"
#include "reone/graphics/texture.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/render/pass.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

// Metres from the camera.
static constexpr float kFullRadius = 15.0f;
static constexpr float kMaxRadius = 30.0f;

// Clusters on a square metre. Arbitrary, but far beyond the thickest grass an
// area has, so that a broken one cannot ask for more than fits in memory.
static constexpr float kMaxDensity = 100.0f;

// Of a quad, in quad sizes.
static constexpr float kMinHeight = 0.8f;
static constexpr float kMaxHeight = 1.2f;

namespace {

/** The numbers grass is scattered by, which are the same on every machine and leave the game's dice alone. */
class ScatterRandom {
public:
    explicit ScatterRandom(uint32_t seed) :
        _state(seed) {
    }

    /** From 0 up to 1, in steps of a ten thousandth. */
    float next() {
        // The generator of Microsoft's C library, which gives bits 16 to 30.
        _state = 214013u * _state + 2531011u;
        return static_cast<float>(((_state >> 16) & 0x7fff) % 10000) / 10000.0f;
    }

private:
    uint32_t _state;
};

} // namespace

void GrassSceneNode::init() {
    const auto &mesh = *_aabbNode.mesh()->mesh;
    for (size_t i = 0; i < mesh.faces().size(); ++i) {
        const auto &face = mesh.faces()[i];
        if (!_properties.materials.contains(face.material) || numClustersOn(face) == 0) {
            continue;
        }
        _patches.push_back({.face = i});
        if (!mesh.tryFaceUV2(face, glm::vec3(1.0f, 0.0f, 0.0f))) {
            _hasLightmapUV = false;
        }
    }
    onAbsoluteTransformChanged();
}

size_t GrassSceneNode::numClustersOn(const Mesh::Face &face) const {
    const float count = std::min(_properties.density, kMaxDensity) * face.area;
    // Neither a negative density nor the area of a broken face, which can be
    // no number, grows any.
    return count > 0.0f ? static_cast<size_t>(std::lrint(count)) : 0;
}

std::array<glm::vec3, 3> GrassSceneNode::cornersOf(const Patch &patch) const {
    const auto &mesh = *_aabbNode.mesh()->mesh;
    std::array<glm::vec3, 3> corners;
    std::ranges::transform(mesh.faces()[patch.face].vertices, corners.begin(), [&](auto vertex) {
        return glm::vec3(absoluteTransform() * glm::vec4(mesh.vertices()[vertex].position, 1.0f));
    });
    return corners;
}

void GrassSceneNode::onAbsoluteTransformChanged() {
    for (auto &patch : _patches) {
        const auto [a, b, c] = cornersOf(patch);
        const auto min = glm::min(glm::min(a, b), c);
        const auto max = glm::max(glm::max(a, b), c);
        patch.centre = 0.5f * (min + max);
        // The farthest an upright quad goes from its root is to a top corner.
        patch.radius = 0.5f * glm::distance(min, max) + _properties.quadSize * glm::length(glm::vec2(0.5f * kMaxHeight, kMaxHeight));
        patch.clusters.clear();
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
    if (_enabled) {
        updateSway(dt);
    }
    auto camera = _sceneGraph.camera();
    if (!camera) {
        return;
    }
    const auto eye = camera->get().origin();
    for (auto &patch : _patches) {
        const bool inReach = glm::distance(eye, patch.centre) - patch.radius < kMaxRadius;
        // A hidden room grows nothing, but keeps what it has while it is in
        // reach, since the party often goes back and forth.
        if (inReach && _enabled && patch.clusters.empty()) {
            patch.clusters = grow(patch);
        } else if (!inReach && !patch.clusters.empty()) {
            // A new vector, since an emptied one keeps its memory.
            patch.clusters = std::vector<GrassInstance>();
        }
    }
}

std::vector<GrassInstance> GrassSceneNode::grow(const Patch &patch) const {
    const auto &mesh = *_aabbNode.mesh()->mesh;
    const auto &face = mesh.faces()[patch.face];
    const auto corners = cornersOf(patch);
    std::array<glm::vec2, 3> lightmapUVs {};
    if (_hasLightmapUV) {
        std::ranges::transform(face.vertices, lightmapUVs.begin(), [&mesh](auto vertex) { return *mesh.vertices()[vertex].uv2; });
    }
    // Seeded by the face, so that its grass comes back as it was and does not
    // depend on what grew before it.
    ScatterRandom random(static_cast<uint32_t>(std::lrint(corners[0].x + corners[1].y + corners[2].z)));
    std::vector<GrassInstance> clusters(numClustersOn(face));
    for (auto &cluster : clusters) {
        // In braces, which take the numbers in order.
        const glm::vec3 weights {random.next(), random.next(), random.next()};
        const float sum = weights.x + weights.y + weights.z;
        const auto baryPosition = sum > 0.0f ? weights / sum : glm::vec3(1.0f / 3.0f);
        cluster.position = barycentricToCartesian(corners[0], corners[1], corners[2], baryPosition);
        cluster.turn = glm::two_pi<float>() * random.next();
        cluster.variant = variantAt(random.next());
        cluster.height = glm::mix(kMinHeight, kMaxHeight, random.next());
        cluster.lightmapUV = barycentricToCartesian(lightmapUVs[0], lightmapUVs[1], lightmapUVs[2], baryPosition);
    }
    return clusters;
}

int GrassSceneNode::variantAt(float random) const {
    const auto &probabilities = _properties.probabilities;
    const float sum = probabilities[0] + probabilities[1] + probabilities[2] + probabilities[3];
    if (sum == 0.0f) {
        return 0;
    }
    float left = random * sum;
    for (int i = 0; i < 3; ++i) {
        if (left < probabilities[i]) {
            return i;
        }
        left -= probabilities[i];
    }
    return 3;
}

void GrassSceneNode::cullClusters(const CameraSceneNode &camera) {
    _visible.clear();
    float maxSway = 0.0f;
    for (const auto &column : _sway) {
        for (const auto &sway : column) {
            maxSway = std::max(maxSway, glm::length(sway));
        }
    }
    const auto eye = camera.origin();
    const auto view = camera.camera();
    for (const auto &patch : _patches) {
        if (patch.clusters.empty() || !view->isInFrustum(patch.centre, patch.radius + maxSway)) {
            continue;
        }
        for (const auto &cluster : patch.clusters) {
            // A big face is in reach before all of its grass is.
            if (glm::distance2(eye, cluster.position) >= kMaxRadius * kMaxRadius) {
                continue;
            }
            auto &instance = _visible.emplace_back(cluster);
            instance.sway = _sway[windCell(instance.position.x)][windCell(instance.position.y)];
        }
    }
}

void GrassSceneNode::render(IRenderPass &pass) {
    if (_visible.empty()) {
        return;
    }
    std::shared_ptr<Texture> lightmap;
    if (_hasLightmapUV && !_aabbNode.mesh()->lightmap.empty()) {
        lightmap = _resourceSvc.textures.get(_aabbNode.mesh()->lightmap, TextureUsage::Lightmap);
    }
    const GrassLook look {
        .radius = kMaxRadius,
        .fullRadius = kFullRadius,
        .quadSize = _properties.quadSize,
        .tops = _properties.tops,
        .selfIllumColor = _properties.selfIllumColor,
        .affectedByShadows = _sceneGraph.hasShadowLight(),
        .affectedByFog = _sceneGraph.isFogEnabled(),
        .texture = *_properties.texture,
        .lightmap = lightmap.get()};
    pass.drawGrass(look, _visible);
}

} // namespace scene

} // namespace reone
