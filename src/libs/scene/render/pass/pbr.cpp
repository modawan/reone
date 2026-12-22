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

#include "reone/scene/render/pass/pbr.h"

#include "reone/graphics/context.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/pbrtextures.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/statistic.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/system/logutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

void PBRRenderPass::draw(Mesh &mesh,
                         Material &material,
                         const glm::mat4 &transform,
                         const glm::mat4 &transformInv) {
    withMaterialAppliedToContext(material, [&](auto &program) {
        _uniforms.setLocals([this, &material, &transform, &transformInv](auto &locals) {
            locals.reset();
            locals.model = transform;
            locals.modelInv = transformInv;
            applyMaterialToLocals(material, locals);
        });
        mesh.draw(_statistic);
    });
}

ShaderProgram &PBRRenderPass::programFor(MaterialType type) {
    static const std::unordered_map<MaterialType, std::string> kMatTypeToProgramId {
        {MaterialType::DirLightShadow, ShaderProgramId::dirLightShadows},     //
        {MaterialType::PointLightShadow, ShaderProgramId::pointLightShadows}, //
        {MaterialType::OpaqueModel, ShaderProgramId::pbrOpaqueModel},         //
        {MaterialType::TransparentModel, ShaderProgramId::oitModel},          //
        {MaterialType::BlendedModelDepth, ShaderProgramId::blendedModelDepth}, //
        {MaterialType::Walkmesh, ShaderProgramId::pbrWalkmesh}                //
    };
    ShaderProgram *&program = _programs.at(static_cast<size_t>(type));
    if (!program) {
        if (kMatTypeToProgramId.count(type) == 0) {
            throw std::invalid_argument(str(boost::format("Material type %1% is not associated with a shader program") % static_cast<int>(type)));
        }
        program = &_shaderRegistry.get(kMatTypeToProgramId.at(type));
    }
    return *program;
}

void PBRRenderPass::withMaterialAppliedToContext(const Material &material, FunctionRef<void(ShaderProgram &)> block) {
    auto &program = programFor(material.type);
    _context.useProgram(program);
    const auto &textures = material.textures();
    for (size_t unit = 0; unit < textures.size(); ++unit) {
        if (textures[unit]) {
            _context.bindTexture(*textures[unit], static_cast<int>(unit));
        }
    }
    if (material.texture<TextureUnits::envMapCube>()) {
        auto &envMap = *material.texture<TextureUnits::envMapCube>();
        if (_options.pbr) {
            auto layer = _pbrTextures.findEnvMapDerivedLayer(envMap.name());
            if (layer) {
                program.setUniform("uEnvMapDerivedLayer", *layer);
            } else {
                program.setUniform("uEnvMapDerivedLayer", 0);
                _pbrTextures.requestEnvMapDerived({envMap});
            }
        }
    }
    auto prevBlending = _context.blendMode();
    if (material.blending && *material.blending != prevBlending) {
        _context.pushBlendMode(*material.blending);
    }
    auto prevFaceCulling = _context.faceCullMode();
    if (material.faceCulling && *material.faceCulling != prevFaceCulling) {
        _context.pushFaceCullMode(*material.faceCulling);
    }
    auto prevPolygonMode = _context.polygonMode();
    if (material.polygonMode && *material.polygonMode != prevPolygonMode) {
        _context.pushPolygonMode(*material.polygonMode);
    }
    block(program);
    if (material.blending && *material.blending != prevBlending) {
        _context.popBlendMode();
    }
    if (material.faceCulling && *material.faceCulling != prevFaceCulling) {
        _context.popFaceCullMode();
    }
    if (material.polygonMode && *material.polygonMode != prevPolygonMode) {
        _context.popPolygonMode();
    }
}

void PBRRenderPass::drawSkinned(Mesh &mesh,
                                Material &material,
                                const glm::mat4 &transform,
                                const glm::mat4 &transformInv,
                                const std::vector<glm::mat4> &bones) {
    withMaterialAppliedToContext(material, [&](auto &program) {
        _uniforms.setLocals([this, &material, &transform, &transformInv](auto &locals) {
            locals.reset();
            locals.featureMask |= UniformsFeatureFlags::skin;
            locals.model = transform;
            locals.modelInv = transformInv;
            applyMaterialToLocals(material, locals);
        });
        _uniforms.setBones([&bones](auto &b) {
            std::memcpy(b.bones, &bones[0], kMaxBones * sizeof(glm::mat4));
        });
        mesh.draw(_statistic);
    });
}

void PBRRenderPass::drawDangly(Mesh &mesh,
                               Material &material,
                               const glm::mat4 &transform,
                               const glm::mat4 &transformInv,
                               const std::vector<glm::vec4> &positions) {
    withMaterialAppliedToContext(material, [&](auto &program) {
        _uniforms.setLocals([this, &material, &transform, &transformInv](auto &locals) {
            locals.reset();
            locals.featureMask |= UniformsFeatureFlags::dangly;
            locals.model = transform;
            locals.modelInv = transformInv;
            applyMaterialToLocals(material, locals);
        });
        _uniforms.setDangly(positions);
        mesh.draw(_statistic);
    });
}

void PBRRenderPass::drawSaber(Mesh &mesh,
                              Material &material,
                              const glm::mat4 &transform,
                              const glm::mat4 &transformInv,
                              const glm::mat4 &trailEnd) {
    withMaterialAppliedToContext(material, [&](auto &program) {
        _uniforms.setLocals([this, &material, &transform, &transformInv](auto &locals) {
            locals.reset();
            locals.featureMask |= UniformsFeatureFlags::saber;
            locals.model = transform;
            locals.modelInv = transformInv;
            applyMaterialToLocals(material, locals);
        });
        program.setUniform("uSaberTrailEnd", trailEnd);
        mesh.draw(_statistic);
    });
}

void PBRRenderPass::drawBillboard(Texture &texture,
                                  const glm::vec4 &color,
                                  const glm::mat4 &transform,
                                  const glm::mat4 &transformInv,
                                  std::optional<float> size) {
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::billboard));
    _context.bindTexture(texture, TextureUnits::mainTex);
    _uniforms.setLocals([&transform, &transformInv, &size, &color](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.modelInv = transformInv;
        locals.color = color;
        if (size) {
            locals.featureMask |= UniformsFeatureFlags::fixedsize;
            locals.billboardSize = *size;
        }
    });
    _context.pushBlendMode(BlendMode::Additive);
    _meshRegistry.get(MeshName::billboard).draw(_statistic);
    _context.popBlendMode();
}

void PBRRenderPass::drawParticles(Texture &texture,
                                  FaceCullMode faceCulling,
                                  bool additive,
                                  const glm::ivec2 &gridSize,
                                  const std::vector<ParticleInstance> &particles) {
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::oitParticles));
    _context.bindTexture(texture, TextureUnits::mainTex);
    _uniforms.setLocals([&additive](auto &locals) {
        locals.reset();
        if (additive) {
            locals.featureMask |= UniformsFeatureFlags::additive;
        }
    });
    _uniforms.setParticles([&gridSize, &particles](auto &p) {
        p.gridSize = gridSize;
        for (size_t i = 0; i < particles.size(); ++i) {
            const auto &particle = particles[i];
            p.particles[i].positionFrame = glm::vec4(particle.position, static_cast<float>(particle.frame));
            p.particles[i].size = particle.size;
            p.particles[i].color = particle.color;
            p.particles[i].right = glm::vec4(particle.right, 0.0f);
            p.particles[i].up = glm::vec4(particle.up, 0.0f);
        }
    });
    auto prevFaceCulling = _context.faceCullMode();
    if (faceCulling != prevFaceCulling) {
        _context.pushFaceCullMode(faceCulling);
    }
    _meshRegistry.get(MeshName::billboard).drawInstanced(particles.size(), _statistic);
    _statistic.addParticles(static_cast<int>(particles.size()));
    if (faceCulling != prevFaceCulling) {
        _context.popFaceCullMode();
    }
}

void PBRRenderPass::drawProjectedBeam(Mesh &mesh,
                                      const glm::mat4 &transform,
                                      const glm::mat4 &transformInv,
                                      const glm::vec4 &color) {
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::oitProjectedBeam));
    _uniforms.setLocals([&transform, &transformInv, &color](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.modelInv = transformInv;
        locals.color = color;
    });
    mesh.draw(_statistic);
}

void PBRRenderPass::drawGrass(float radius,
                              float quadSize,
                              const glm::vec3 &selfIllumColor,
                              bool affectedByFog,
                              Texture &texture,
                              std::optional<std::reference_wrapper<Texture>> &lightmap,
                              const std::vector<GrassInstance> &instances) {
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::pbrGrass));
    _context.bindTexture(texture, TextureUnits::mainTex);
    if (lightmap) {
        _context.bindTexture(lightmap->get(), TextureUnits::lightmap);
    }
    _uniforms.setLocals([&lightmap, &affectedByFog](auto &locals) {
        locals.reset();
        locals.featureMask |= UniformsFeatureFlags::hashedalphatest;
        if (lightmap) {
            locals.featureMask |= UniformsFeatureFlags::lightmap;
        }
        if (affectedByFog) {
            locals.featureMask |= UniformsFeatureFlags::fog;
        }
    });
    _uniforms.setGrass([&radius, &quadSize, &selfIllumColor, &instances](auto &grass) {
        grass.radius = radius;
        grass.quadSize = glm::vec2(quadSize);
        grass.selfIllumColor = glm::vec4(selfIllumColor, 1.0f);
        for (size_t i = 0; i < instances.size(); ++i) {
            const auto &instance = instances[i];
            grass.clusters[i].positionVariant = glm::vec4(instance.position, static_cast<float>(instance.variant));
            grass.clusters[i].lightmapUV = instance.lightmapUV;
            grass.clusters[i].sway = instance.sway;
        }
    });
    _meshRegistry.get(MeshName::grass).drawInstanced(instances.size(), _statistic);
}

void PBRRenderPass::applyMaterialToLocals(const Material &material,
                                          LocalUniforms &locals) {
    locals.featureMask |= material.featureMask();
    if (_compositing && material.type == MaterialType::TransparentModel) {
        locals.featureMask |= UniformsFeatureFlags::composite;
    }
    locals.uv = material.uv;
    locals.color = material.color;
    locals.ambientColor = glm::vec4 {material.ambientColor, 0.0f};
    locals.diffuseColor = glm::vec4 {material.diffuseColor, 0.0f};
    locals.selfIllumColor = glm::vec4(material.selfIllumColor, 1.0f);
    locals.forceSightColor = material.forceSightColor;
    locals.illumination = material.illumination;
    locals.shellOffset = material.shellOffset;
    if (const Texture *mainTexture = material.mainTexture()) {
        const auto &mainTex = *mainTexture;
        if (mainTex.features().waterAlpha != -1.0f) {
            locals.waterAlpha = mainTex.features().waterAlpha;
        }
    }
    locals.mainTexFrame = material.mainTexFrame;
    locals.hologramFrame = material.hologramFrame;
    if (const Texture *bumpmapTexture = material.texture<TextureUnits::bumpMapArray>()) {
        const auto &bumpmap = *bumpmapTexture;
        locals.bumpMapFrame = material.bumpMapFrame;
        locals.bumpMapScale = bumpmap.features().bumpMapScaling;
    }
}

void PBRRenderPass::drawAABB(const std::vector<glm::vec4> &corners) {
    auto &program = _shaderRegistry.get(ShaderProgramId::pbrAABB);
    _context.useProgram(program);
    program.setUniform("uCorners", corners);
    _context.withDepthMask(false, [this]() {
        _context.withPolygonMode(PolygonMode::Line, [this]() {
            _meshRegistry.get(MeshName::aabb).draw(_statistic);
        });
    });
}

void PBRRenderPass::drawImage(Texture &texture,
                              const glm::ivec2 &position,
                              const glm::ivec2 &scale,
                              glm::vec4 color,
                              glm::mat3x4 uv,
                              ImageAlphaMode alphaMode,
                              int frame) {
    const glm::mat4 transform = glm::translate(glm::vec3(position.x, position.y, 0.0f)) * glm::scale(glm::vec3(scale.x, scale.y, 1.0f));
    const char *program = alphaMode == ImageAlphaMode::Sharpen ? ShaderProgramId::mvpIcon : ShaderProgramId::mvpTexture;
    drawImageQuad(_context, _uniforms, _shaderRegistry, _meshRegistry, _statistic, texture, transform, color, program, uv, frame,
                  alphaMode == ImageAlphaMode::Premultiplied);
}

void PBRRenderPass::drawImages(Texture *texture,
                               const std::vector<ImageQuad> &quads,
                               glm::vec4 color,
                               ImageAlphaMode alphaMode,
                               int frame) {
    graphics::drawImages(_context, _uniforms, _shaderRegistry, _meshRegistry, _statistic,
                         texture, quads, color, alphaMode == ImageAlphaMode::Sharpen, frame);
}

void PBRRenderPass::drawQuad(const glm::ivec2 &position, const glm::ivec2 &scale, glm::vec4 color) {
    _uniforms.setLocals([&position, &scale, &color](auto &locals) {
        locals.reset();
        locals.model = glm::translate(glm::vec3(position.x, position.y, 0.0f));
        locals.model *= glm::scale(glm::vec3(scale.x, scale.y, 1.0f));
        locals.color = std::move(color);
    });
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::mvpColor));
    _context.withBlendMode(BlendMode::Normal, [this]() {
        _meshRegistry.get(MeshName::quad).draw(_statistic);
    });
}

} // namespace scene

} // namespace reone
