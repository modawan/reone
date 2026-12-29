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

#include "reone/scene/node/mesh.h"

#include <cmath>

#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/lumautil.h"
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureregistry.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"
#include "reone/scene/render/pipeline.h"
#include "reone/system/framerate.h"
#include "reone/system/logutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

static constexpr float kUvAnimationSpeed = 250.0f;
static constexpr float kSaberTrailLife = 0.012f;
static constexpr float kSaberMinFrameTime = 0.001f;
// A mesh at this alpha or below is not drawn, so that one keyed below zero
// takes no light away.
static constexpr float kMinRenderedAlpha = 0.001f;

// A dangly mesh swings in steps of a reference frame; a long frame is taken
// as at most eight of them.
static constexpr float kDanglyStep = kReferenceFrameTime;
static constexpr int kDanglyMaxSteps = 8;

void MeshSceneNode::init() {
    _modelNode.floatValueAtTime(ControllerTypes::alpha, 0.0f, _alpha);
    _modelNode.vectorValueAtTime(ControllerTypes::selfIllumColor, 0.0f, _selfIllumColor);

    initTextures();
    initDanglyMesh();
    if (_modelNode.isSaberMesh()) {
        _saber = std::make_unique<SaberMesh>();
    }
}

void MeshSceneNode::initTextures() {
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return;
    }
    visitMeshTextures(*mesh, [this](const std::string &name, TextureUsage usage) {
        nodeTexture(usage) = resourceServices().textures.get(name, usage);
    });
    if (mesh->diffuseMap.empty() && _model.usage() == ModelUsage::Room) {
        // A room's mesh that names no texture shows in its own colour, lit as
        // any other. An object's may be waiting for its skin.
        _nodeTextures.diffuse = graphicsServices().textureRegistry.get(TextureName::white2dRgb);
    }
    refreshAdditionalTextures();
}

// The texture the mesh is drawn with in one of the uses a mesh has.
std::shared_ptr<Texture> &MeshSceneNode::nodeTexture(TextureUsage usage) {
    switch (usage) {
    case TextureUsage::MainTex:
        return _nodeTextures.diffuse;
    case TextureUsage::Lightmap:
        return _nodeTextures.lightmap;
    case TextureUsage::EnvironmentMap:
        return _nodeTextures.envmap;
    case TextureUsage::BumpMap:
        return _nodeTextures.bumpmap;
    default:
        throw std::invalid_argument("usage");
    }
}

void MeshSceneNode::refreshAdditionalTextures() {
    _nodeTextures.bumpmap = nullptr;
    if (!_nodeTextures.diffuse) {
        return;
    }
    visitCompanionTextures(_nodeTextures.diffuse->features(), [this](const std::string &name, TextureUsage usage) {
        nodeTexture(usage) = resourceServices().textures.get(name, usage);
    });
}

AnimatedKeys MeshSceneNode::animatedKeys() const {
    static constexpr ControllerType kFloats[] {ControllerTypes::alpha};
    static constexpr ControllerType kVectors[] {ControllerTypes::selfIllumColor};
    return {.floats = kFloats, .vectors = kVectors};
}

glm::vec3 MeshSceneNode::animatedValue(ControllerType type) const {
    return type == ControllerTypes::selfIllumColor ? _selfIllumColor : glm::vec3(_alpha, 0.0f, 0.0f);
}

void MeshSceneNode::setAnimatedValue(ControllerType type, const glm::vec3 &value) {
    if (type == ControllerTypes::selfIllumColor) {
        _selfIllumColor = value;
    } else {
        _alpha = value.x;
    }
}

void MeshSceneNode::update(float dt) {
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (mesh) {
        updateUVAnimation(dt, *mesh);
        if (mesh->danglymesh) {
            updateDanglyAnimation(dt, *mesh->danglymesh);
        }
        if (mesh->saber) {
            updateSaberAnimation(dt);
        }
    }
}

void MeshSceneNode::updateUVAnimation(float dt, const ModelNode::TriangleMesh &mesh) {
    if (mesh.uvAnimation.dir.x != 0.0f || mesh.uvAnimation.dir.y != 0.0f) {
        _uvOffset += kUvAnimationSpeed * mesh.uvAnimation.dir * dt;
        _uvOffset -= glm::floor(_uvOffset);
    }
}

static std::string vectorToString(const glm::vec3 &vec) {
    return str(boost::format("[%.04f, %.04f, %.04f]") % vec.x % vec.y % vec.z);
}

// The swing, wind included, is stepped over the time that has passed in
// steps of one length, so it runs the same at any frame rate. Time short of a
// step is carried to the next update, and the mesh's move since the last step
// goes into the first. The mesh is drawn between its last two steps by the
// time carried, so it moves on every frame.
void MeshSceneNode::updateDanglyAnimation(float dt, const ModelNode::Danglymesh &mesh) {
    _dangly->pendingTime = glm::min(_dangly->pendingTime + glm::max(0.0f, dt), kDanglyMaxSteps * kDanglyStep);
    const int steps = static_cast<int>(_dangly->pendingTime / kDanglyStep);
    if (steps > 0) {
        _dangly->pendingTime = glm::max(0.0f, _dangly->pendingTime - steps * kDanglyStep);
        stepDanglyAnimation(steps, mesh);
    }
    _dangly->stepFraction = glm::clamp(_dangly->pendingTime / kDanglyStep, 0.0f, 1.0f);
}

void MeshSceneNode::stepDanglyAnimation(int steps, const ModelNode::Danglymesh &mesh) {
    const glm::mat4 transform {absoluteTransform()};
    const glm::vec3 worldPos {transform[3]};
    // The first step starts from where the mesh is.
    if (!_dangly->started) {
        _dangly->prevTransform = transform;
        _dangly->started = true;
    }
    const glm::vec3 deltaPos {worldPos - glm::vec3(_dangly->prevTransform[3])};
    // A mesh that jumped starts again at rest.
    if (glm::length(deltaPos) <= 5.0f) {
        // The mesh turns and moves away from its vertices, which stay behind.
        const glm::mat3 toLocal {absoluteTransformInverse()};
        const glm::mat3 turn {toLocal * glm::mat3(_dangly->prevTransform)};
        const glm::vec3 shift {toLocal * -deltaPos};
        const glm::vec3 objSpaceWind {toLocal * graph().windAt(worldPos)};
        for (int i = 0; i < steps; ++i) {
            swingDanglyMesh(kDanglyStep, i == 0 ? turn : glm::mat3 {1.0f}, i == 0 ? shift : glm::vec3 {0.0f}, objSpaceWind, mesh);
        }
    } else {
        for (auto &vertex : _dangly->vertices) {
            vertex.displacement = glm::vec3 {0.0f};
            vertex.prevDisplacement = glm::vec3 {0.0f};
            vertex.velocity = glm::vec3 {0.0f};
        }
    }
    _dangly->prevTransform = transform;
}

void MeshSceneNode::swingDanglyMesh(float step, const glm::mat3 &turn, const glm::vec3 &shift, const glm::vec3 &objSpaceWind, const ModelNode::Danglymesh &mesh) {
    for (size_t i = 0; i < _dangly->vertices.size(); ++i) {
        if (mesh.constraints[i] == 0.0f) {
            continue;
        }
        auto &vertex = _dangly->vertices[i];
        vertex.prevDisplacement = vertex.displacement;
        auto displacement = turn * (vertex.position + vertex.displacement) + shift - vertex.position;
        vertex.velocity = turn * vertex.velocity;

        glm::vec3 acceleration {0.0f};
        acceleration += -displacement * (0.5f * mesh.tightness * mesh.constraints[i]); // spring force
        acceleration += -vertex.velocity * (1.5f * mesh.period);                       // damp force
        vertex.velocity += acceleration * step;
        displacement += vertex.velocity * step;

        auto windScaled = 20.0f * mesh.displacement * (1.0f - mesh.constraints[i] / 255.0f) * objSpaceWind * step;
        displacement += windScaled;

        float dispmag = glm::length(displacement);
        if (dispmag > 0.0f) {
            float maxdisp = mesh.displacement * (1.0f - mesh.constraints[i] / 255.0f);
            vertex.displacement = glm::min(dispmag, maxdisp) * displacement / dispmag;
        } else {
            vertex.displacement = glm::vec3 {0.0f};
        }
    }
}

// A frame's trail starts where the blade was last drawn. Its pose for the frame
// is final only once it is drawn: by now the body has moved, but the arm has
// not yet swung.
void MeshSceneNode::updateSaberAnimation(float dt) {
    _saber->prevTransform = _saber->drawnTransform;
    _saber->trailSpan = kSaberTrailLife / glm::max(dt, kSaberMinFrameTime);
}

// The blur sweeps the blade over its last 12 ms of movement, behind it and as
// far ahead, at any frame rate. A frame counts as at least 1 ms, as the first
// after a load takes none. A jump of more than a unit leaves no trail.
glm::mat4 MeshSceneNode::saberTrailEnd(const glm::mat4 &drawnAt) const {
    glm::vec3 jump = drawnAt[3] - _saber->prevTransform[3];
    if (glm::length(jump) > 1.0f) {
        return drawnAt;
    }
    return drawnAt + _saber->trailSpan * (_saber->prevTransform - drawnAt);
}

bool MeshSceneNode::shouldRender() const {
    auto mesh = _modelNode.mesh();
    if (_projectedBeam) {
        return mesh && mesh->beaming && _projectedBeam->target;
    }
    if (!mesh || !mesh->render || _alpha * _model.fadeAlpha() <= kMinRenderedAlpha) {
        return false;
    }
    if (mesh->hiddenInHolograms && isHologram()) {
        return false;
    }
    // Renderability depends on the diffuse texture effectively bound to this node,
    // not on whether the model itself authored one. Creature bodies routinely defer
    // their skin to a runtime override applied through setMainTexture.
    return !_modelNode.isAABBMesh() && _nodeTextures.diffuse != nullptr;
}

bool MeshSceneNode::shouldCastShadows() const {
    // A hologram is light, and casts no shadow.
    if (_projectedBeam || isHologram()) {
        return false;
    }
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return false;
    }
    // A model faded out completely casts no shadow.
    if (_model.fadeAlpha() == 0.0f) {
        return false;
    }
    if (_model.usage() == ModelUsage::Creature) {
        return mesh->shadow && !_modelNode.isSkinMesh();
    } else if (_model.usage() == ModelUsage::Placeable) {
        return mesh->render;
    } else if (_model.usage() == ModelUsage::Minigame) {
        // Only what is marked to: a bike's body is, the cockpit that rides on
        // the camera and the blob shadow under the bike are not.
        return mesh->render && mesh->shadow;
    } else {
        return false;
    }
}

bool MeshSceneNode::isHologram() const {
    return _model.hologramTexture() && !_modelNode.isSaberMesh();
}

bool MeshSceneNode::isTransparent() const {
    if (_projectedBeam || isHologram()) {
        return true;
    }
    // Under Force Sight, glowing and see-through models are blended over the
    // scene.
    if (graph().isForceSightEnabled() && _model.forceSightStyle() != ModelSceneNode::ForceSightStyle::Grey) {
        return true;
    }
    if (!_nodeTextures.diffuse) {
        return false;
    }
    auto blending = _nodeTextures.diffuse->features().blending;
    switch (blending) {
    case Texture::Blending::Additive:
        return true;
    case Texture::Blending::PunchThrough:
        return false;
    default:
        break;
    }
    if (_alpha * _model.fadeAlpha() < 1.0f) {
        return true;
    }
    if (_nodeTextures.envmap || _nodeTextures.bumpmap || _model.textureAlphaMasksReflection()) {
        return false;
    }
    if ((1.0f - rgbToLuma(_selfIllumColor)) < 0.01f) {
        return false;
    }
    return hasAlphaChannel(_nodeTextures.diffuse->pixelFormat());
}

bool MeshSceneNode::writesBlendedDepth() const {
    if (_projectedBeam) {
        return false;
    }
    if (isHologram()) {
        return true;
    }
    if (graph().isForceSightEnabled() && _model.forceSightStyle() != ModelSceneNode::ForceSightStyle::Grey) {
        return false;
    }
    return isTransparent() && _nodeTextures.diffuse->features().blending != Texture::Blending::Additive;
}

static bool isLightingEnabledByUsage(ModelUsage usage) {
    return usage != ModelUsage::Projectile;
}

static bool isReceivingShadows(const ModelSceneNode &model, const MeshSceneNode &modelNode) {
    return model.usage() == ModelUsage::Room;
}

// A creature and what it wears or holds take each light at its colour and
// fade alone, without its multiplier.
static bool isLitUnscaled(ModelUsage usage) {
    return usage == ModelUsage::Creature || usage == ModelUsage::Equipment;
}

static constexpr float kProjectedBeamDepth = 20.0f;
static constexpr glm::vec4 kProjectedBeamColor {0.0f, 0.0f, 0.0f, 0.2f};
static constexpr uint16_t kNoAdjacentFace = 0xffff;

void MeshSceneNode::setProjectedBeamTarget(Hook target) {
    if (!_projectedBeam) {
        _projectedBeam = std::make_unique<ProjectedBeam>();
    }
    _projectedBeam->target = std::move(target);
}

// The beam is the shadow volume of the mesh's silhouette as seen from the
// target: each silhouette edge is extruded away from the target, closed by a
// fan from the node's origin at the near end and a point beyond the target at
// the far end.
void MeshSceneNode::renderProjectedBeam(IRenderPass &pass) {
    auto &beam = *_projectedBeam;
    // The target may have gone since the meshes to draw were collected.
    if (!beam.target) {
        return;
    }
    const auto &sourceMesh = *_modelNode.mesh()->mesh;
    const auto &sourceFaces = sourceMesh.faces();
    bool deformed = _modelNode.isSkinMesh();
    glm::vec3 targetLocal {absoluteTransformInverse() * glm::vec4 {beam.target.origin(), 1.0f}};

    beam.sourceVertices.clear();
    if (deformed) {
        const auto &bones = skinBoneTransforms();
        for (const auto &vertex : sourceMesh.vertices()) {
            glm::vec3 position {0.0f};
            for (int i = 0; i < 4; ++i) {
                int boneIndex = std::max(0, (*vertex.boneIndices)[i]);
                position += glm::vec3 {bones[boneIndex] * glm::vec4 {vertex.position, 1.0f}} * (*vertex.boneWeights)[i];
            }
            beam.sourceVertices.push_back(position);
        }
    } else {
        for (const auto &vertex : sourceMesh.vertices()) {
            beam.sourceVertices.push_back(vertex.position);
        }
    }
    const auto &sourceVertices = beam.sourceVertices;

    beam.faceSides.clear();
    for (const auto &face : sourceFaces) {
        glm::vec3 normal = face.normal;
        glm::vec3 centroid = face.centroid;
        if (deformed) {
            const glm::vec3 &a = sourceVertices[face.vertices[0]];
            const glm::vec3 &b = sourceVertices[face.vertices[1]];
            const glm::vec3 &c = sourceVertices[face.vertices[2]];
            normal = glm::normalize(glm::cross(b - a, c - a));
            centroid = (a + b + c) / 3.0f;
        }
        beam.faceSides.push_back(glm::dot(normal, targetLocal - centroid));
    }

    beam.edges.clear();
    beam.usedVertices.assign(sourceVertices.size(), false);
    for (size_t faceIndex = 0; faceIndex < sourceFaces.size(); ++faceIndex) {
        if (beam.faceSides[faceIndex] < 0.0f) {
            continue;
        }
        const auto &face = sourceFaces[faceIndex];
        for (size_t edgeIndex = 0; edgeIndex < face.vertices.size(); ++edgeIndex) {
            uint16_t adjacent = face.adjacentFaces[edgeIndex];
            if (adjacent != kNoAdjacentFace && beam.faceSides[faceIndex] * beam.faceSides[adjacent] > 0.0f) {
                continue;
            }
            uint16_t from = face.vertices[edgeIndex];
            uint16_t to = face.vertices[(edgeIndex + 1) % face.vertices.size()];
            beam.edges.emplace_back(from, to);
            beam.usedVertices[from] = true;
            beam.usedVertices[to] = true;
        }
    }

    beam.vertices.clear();
    beam.nearBySource.assign(sourceVertices.size(), 0);
    for (size_t i = 0; i < sourceVertices.size(); ++i) {
        if (!beam.usedVertices[i]) {
            continue;
        }
        glm::vec3 direction {glm::normalize(sourceVertices[i] - targetLocal)};
        beam.nearBySource[i] = static_cast<uint16_t>(beam.vertices.size());
        beam.vertices.push_back(Mesh::VertexBuilder().position(sourceVertices[i]).build());
        beam.vertices.push_back(Mesh::VertexBuilder().position(targetLocal + kProjectedBeamDepth * direction).build());
    }
    auto cap = static_cast<uint16_t>(beam.vertices.size());
    beam.vertices.push_back(Mesh::VertexBuilder().position(glm::vec3 {0.0f}).build());
    auto sink = static_cast<uint16_t>(beam.vertices.size());
    beam.vertices.push_back(Mesh::VertexBuilder().position(targetLocal - kProjectedBeamDepth * glm::normalize(targetLocal)).build());

    // Each edge is a strip of four triangles, consecutive edges wound in turn.
    beam.faces.clear();
    for (size_t edgeIndex = 0; edgeIndex < beam.edges.size(); ++edgeIndex) {
        const auto &[from, to] = beam.edges[edgeIndex];
        uint16_t nearFrom = beam.nearBySource[from];
        uint16_t nearTo = beam.nearBySource[to];
        auto farFrom = static_cast<uint16_t>(nearFrom + 1);
        auto farTo = static_cast<uint16_t>(nearTo + 1);
        std::array<uint16_t, 6> strip;
        if (edgeIndex % 2 == 0) {
            strip = {cap, nearFrom, nearTo, farFrom, farTo, sink};
        } else {
            strip = {sink, farTo, farFrom, nearTo, nearFrom, cap};
        }
        for (size_t i = 0; i < 4; ++i) {
            if (i % 2 == 0) {
                beam.faces.emplace_back(std::array<uint16_t, 3> {strip[i], strip[i + 1], strip[i + 2]});
            } else {
                beam.faces.emplace_back(std::array<uint16_t, 3> {strip[i + 1], strip[i], strip[i + 2]});
            }
        }
    }

    if (!beam.mesh) {
        Mesh::VertexLayout layout;
        layout.stride = 3 * sizeof(float);
        layout.offPosition = 0;
        beam.mesh = std::make_unique<Mesh>(beam.vertices, std::move(layout), beam.faces);
        beam.mesh->init();
    } else {
        beam.mesh->update(beam.vertices, beam.faces);
    }

    pass.drawProjectedBeam(*beam.mesh, absoluteTransform(), absoluteTransformInverse(), kProjectedBeamColor);
}

// A main texture of frames is drawn one frame at a time, on the scene's
// texture clock.
void MeshSceneNode::addMainTexture(Material &material, Texture &texture) const {
    if (texture.is2DArray()) {
        material.setTexture<TextureUnits::mainTexArray>(&texture);
        material.mainTexFrame = getCycleFrame(texture, graph().textureTime());
    } else {
        material.setTexture<TextureUnits::mainTex>(&texture);
    }
}

// A hologram texture of frames runs on the scene's texture clock too.
void MeshSceneNode::addHologramTexture(Material &material) const {
    if (!isHologram()) {
        return;
    }
    auto &texture = *_model.hologramTexture();
    if (texture.is2DArray()) {
        material.setTexture<TextureUnits::hologramArray>(&texture);
        material.hologramFrame = getCycleFrame(texture, graph().textureTime());
    } else {
        material.setTexture<TextureUnits::hologram>(&texture);
    }
}

void MeshSceneNode::render(IRenderPass &pass) {
    if (_projectedBeam) {
        renderProjectedBeam(pass);
        return;
    }

    auto mesh = _modelNode.mesh();
    if (!mesh || !_nodeTextures.diffuse) {
        return;
    }
    Material material;
    material.type = isTransparent()
                        ? MaterialType::TransparentModel
                        : MaterialType::OpaqueModel;
    addMainTexture(material, *_nodeTextures.diffuse);
    if (_nodeTextures.lightmap) {
        material.setTexture<TextureUnits::lightmap>(_nodeTextures.lightmap.get());
    }
    if (_nodeTextures.envmap) {
        if (_nodeTextures.envmap->isCubeMap()) {
            // A cube map that cycles through frames shows the one the scene's
            // texture clock is at.
            auto &envmap = _nodeTextures.envmap->cubeFrame(getCycleFrame(*_nodeTextures.envmap, graph().textureTime()));
            material.setTexture<TextureUnits::envMapCube>(&envmap);
        } else {
            material.setTexture<TextureUnits::envMap>(_nodeTextures.envmap.get());
        }
    }
    if (_nodeTextures.bumpmap) {
        if (_nodeTextures.bumpmap->isGrayscale()) {
            material.setTexture<TextureUnits::bumpMapArray>(_nodeTextures.bumpmap.get());
            // A cycling bump map runs on the scene's texture clock, which a
            // pause doesn't stop.
            material.bumpMapFrame = getCycleFrame(*_nodeTextures.bumpmap, graph().textureTime());
        } else {
            material.setTexture<TextureUnits::normalMap>(_nodeTextures.bumpmap.get());
        }
    }
    material.uv = glm::mat3x4(
        glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, 1.0f, 0.0f, 0.0f),
        glm::vec4(_uvOffset.x, _uvOffset.y, 0.0f, 0.0f));
    material.color = glm::vec4(1.0f, 1.0f, 1.0f, _alpha * _model.fadeAlpha());
    material.ambientColor = mesh->ambient;
    material.diffuseColor = mesh->diffuse;
    // Decal textures are fully self-illuminated.
    material.selfIllumColor = _nodeTextures.diffuse->features().decal ? glm::vec3(1.0f) : _selfIllumColor;
    if (const auto &hilite = _model.hiliteColor()) {
        material.diffuseColor *= *hilite;
        material.selfIllumColor += *hilite;
    }
    if (const auto &illumination = _model.illumination()) {
        material.illumination = glm::vec4(*illumination, 1.0f);
    }
    material.staticObject = isStatic();
    if (graph().hasShadowLight() && isReceivingShadows(_model, *this)) {
        material.affectedByShadows = true;
    }
    if (graph().isFogEnabled() && _model.model().isAffectedByFog()) {
        material.affectedByFog = true;
    }
    material.unscaledLights = isLitUnscaled(_model.usage());
    material.faceCulling = _nodeTextures.diffuse->features().decal ? FaceCullMode::None : FaceCullMode::Back;
    applyForceSight(material);
    addHologramTexture(material);
    drawWithMaterial(pass, material);
}

// Force Sight: a glowing model shows its glow colour, its alpha pulsing; a
// see-through model is drawn grey at three quarters.
static constexpr float kForceSightTranslucentAlpha = 0.75f;

void MeshSceneNode::applyForceSight(Material &material) const {
    if (!graph().isForceSightEnabled()) {
        return;
    }
    switch (_model.forceSightStyle()) {
    case ModelSceneNode::ForceSightStyle::Glow: {
        const glm::vec4 &glow = _model.forceGlowColor();
        material.forceGlow = true;
        material.forceSightColor = glm::vec4(glm::vec3(glow), glow.a * graph().forceSightPulse());
        break;
    }
    case ModelSceneNode::ForceSightStyle::Translucent:
        material.forceSightColor = glm::vec4(0.0f, 0.0f, 0.0f, kForceSightTranslucentAlpha);
        break;
    default:
        break;
    }
}

void MeshSceneNode::renderBumpedOutShell(IRenderPass &pass, Texture &texture, float offset) {
    Material material;
    material.type = MaterialType::TransparentModel;
    addMainTexture(material, texture);
    material.color = glm::vec4(1.0f);
    material.ambientColor = glm::vec3(1.0f);
    material.diffuseColor = glm::vec3(1.0f);
    material.selfIllumColor = glm::vec3(1.0f);
    material.shellOffset = offset;
    material.faceCulling = texture.features().decal ? FaceCullMode::None : FaceCullMode::Back;
    applyForceSight(material);
    drawWithMaterial(pass, material);
}

void MeshSceneNode::drawWithMaterial(IRenderPass &pass, Material &material) {
    auto mesh = _modelNode.mesh();
    const glm::mat4 transform {absoluteTransform()};
    const glm::mat4 transformInv {absoluteTransformInverse()};
    if (_modelNode.isSkinMesh()) {
        pass.drawSkinned(*mesh->mesh, material, transform, transformInv, skinBoneTransforms());
    } else if (_modelNode.isDanglymesh()) {
        // One for all meshes, as a thread draws one at a time.
        static thread_local std::vector<glm::vec4> positions;
        positions.clear();
        for (const auto &vertex : _dangly->vertices) {
            positions.emplace_back(vertex.position + glm::mix(vertex.prevDisplacement, vertex.displacement, _dangly->stepFraction), 1.0f);
        }
        pass.drawDangly(*mesh->mesh,
                        material,
                        transform,
                        transformInv,
                        positions);
    } else if (_modelNode.isSaberMesh()) {
        _saber->drawnTransform = transform;
        pass.drawSaber(*mesh->mesh,
                       material,
                       transform,
                       transformInv,
                       saberTrailEnd(transform));
    } else {
        pass.draw(*mesh->mesh, material, transform, transformInv);
    }
}

const std::vector<glm::mat4> &MeshSceneNode::skinBoneTransforms() const {
    const auto &skin = *_modelNode.mesh()->skin;
    // One for all meshes, as a thread draws one at a time.
    static thread_local std::vector<glm::mat4> bones;
    bones.assign(kMaxBones, glm::mat4(1.0f));
    const auto numNodes = _model.model().nodes().size();
    const glm::mat4 toSkin {_model.nodeTransformOnModelInverse(_modelNode.index())};
    for (size_t i = 0; i < kMaxBones; ++i) {
        if (i >= skin.boneSerial.size()) {
            break;
        }
        if (skin.boneSerial[i] >= numNodes) {
            continue;
        }
        // Skinned vertices follow their bones alone, so an animation of the skin node itself does not move them.
        bones[i] = toSkin * _model.nodeTransformOnModel(skin.boneSerial[i]);
        bones[i] *= skin.boneMatrices[skin.boneSerial[i]]; // extract changes to the bone transform in this model node space
    }
    return bones;
}

void MeshSceneNode::renderBlendedDepth(IRenderPass &pass) {
    Material material;
    material.type = MaterialType::BlendedModelDepth;
    addMainTexture(material, *_nodeTextures.diffuse);
    addHologramTexture(material);
    material.uv = glm::mat3x4(
        glm::vec4(1.0f, 0.0f, 0.0f, 0.0f),
        glm::vec4(0.0f, 1.0f, 0.0f, 0.0f),
        glm::vec4(_uvOffset.x, _uvOffset.y, 0.0f, 0.0f));
    material.color = glm::vec4(1.0f, 1.0f, 1.0f, _alpha * _model.fadeAlpha());
    material.faceCulling = _nodeTextures.diffuse->features().decal ? FaceCullMode::None : FaceCullMode::Back;
    drawWithMaterial(pass, material);
}

void MeshSceneNode::renderShadow(IRenderPass &pass) {
    std::shared_ptr<ModelNode::TriangleMesh> mesh(_modelNode.mesh());
    if (!mesh) {
        return;
    }
    Material material;
    material.type = graph().isShadowLightDirectional()
                        ? MaterialType::DirLightShadow
                        : MaterialType::PointLightShadow;
    material.color = glm::vec4(1.0f, 1.0f, 1.0f, _alpha * _model.fadeAlpha());
    // The inverse turns normals, and a shadow has none.
    pass.draw(*mesh->mesh, material, absoluteTransform(), glm::mat4(1.0f));
}

bool MeshSceneNode::isLightingEnabled() const {
    if (!isLightingEnabledByUsage(_model.usage())) {
        return false;
    }
    // Lighting is disabled when diffuse texture is additive
    if (_nodeTextures.diffuse && _nodeTextures.diffuse->features().blending == Texture::Blending::Additive) {
        return false;
    }
    return true;
}

void MeshSceneNode::setMainTexture(std::shared_ptr<Texture> texture) {
    _nodeTextures.diffuse = std::move(texture);
    refreshAdditionalTextures();
}

void MeshSceneNode::setEnvironmentMap(std::shared_ptr<Texture> texture) {
    _nodeTextures.envmap = std::move(texture);
}

void MeshSceneNode::initDanglyMesh() {
    auto mesh = _modelNode.mesh();
    if (!mesh || !mesh->danglymesh) {
        return;
    }
    _dangly = std::make_unique<DanglyMesh>();
    _dangly->vertices.reserve(mesh->danglymesh->positions.size());
    for (const auto &position : mesh->danglymesh->positions) {
        DanglyVertex vertex;
        vertex.position = position;
        _dangly->vertices.push_back(vertex);
    }
}

} // namespace scene

} // namespace reone
