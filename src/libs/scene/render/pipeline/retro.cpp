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

#include "reone/scene/render/pipeline/retro.h"

#include "reone/graphics/context.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/pbrtextures.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/textureregistry.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/scene/render/pass/retro.h"
#include "reone/system/checkutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/threadutil.h"

using namespace reone::graphics;

namespace reone {

namespace scene {

static constexpr float kSharpenAmount = 0.25f;

void RetroRenderPipeline::init() {
    R_PROFILE_ZONE("RetroRenderPipeline::init");
    checkThat(!_inited, "Pipeline already initialized");
    checkMainThread();

    initRenderTargets();

    _inited = true;
}

void RetroRenderPipeline::initRenderTargets() {
    // Shadows framebuffer

    _targets.dirLightShadowsDepth = std::make_shared<Texture>(
        "retro_dir_light_shadows_depth",
        TextureType::TwoDimArray,
        getTextureProperties(TextureUsage::DepthBuffer));
    // The shadow maps take their full size on the first shadow pass.
    _targets.dirLightShadowsDepth->clear(1, 1, PixelFormat::Depth32F, kNumShadowCascades);
    _targets.dirLightShadowsDepth->init();

    _targets.pointLightShadowsDepth = std::make_shared<Texture>(
        "retro_point_light_shadows_depth",
        TextureType::CubeMap,
        getTextureProperties(TextureUsage::DepthBuffer));
    _targets.pointLightShadowsDepth->clear(1, 1, PixelFormat::Depth32F, kNumCubeFaces);
    _targets.pointLightShadowsDepth->init();

    _targets.shadows = std::make_shared<Framebuffer>();
    // A depth buffer is attached from the start: some drivers trip over a
    // framebuffer with nothing attached, and never recover.
    _targets.shadows->attachDepth(_targets.pointLightShadowsDepth);
    _targets.shadows->init();

    // Opaque framebuffer

    _targets.opaqueColor = std::make_unique<Texture>(
        "retro_opaque_color",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.opaqueColor->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA8);
    _targets.opaqueColor->init();

    _targets.opaqueHilights = std::make_unique<Texture>(
        "retro_opaque_hilights",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.opaqueHilights->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA8);
    _targets.opaqueHilights->init();

    _targets.opaqueDepth = std::make_unique<Renderbuffer>();
    _targets.opaqueDepth->configure(_targetSize.x, _targetSize.y, PixelFormat::Depth24);
    _targets.opaqueDepth->init();

    _targets.opaque = std::make_unique<Framebuffer>();
    _targets.opaque->attachColorsDepth({_targets.opaqueColor, _targets.opaqueHilights}, _targets.opaqueDepth);
    _targets.opaque->init();

    // Transparent framebuffer

    _targets.transparentAccum = std::make_unique<Texture>(
        "retro_transparent_accum",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.transparentAccum->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA16F);
    _targets.transparentAccum->init();

    _targets.transparentRevealage = std::make_unique<Texture>(
        "retro_transparent_revealage",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.transparentRevealage->clear(_targetSize.x, _targetSize.y, PixelFormat::R16F);
    _targets.transparentRevealage->init();

    _targets.transparentAdditive = std::make_unique<Texture>(
        "retro_transparent_additive",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.transparentAdditive->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA16F);
    _targets.transparentAdditive->init();

    _targets.transparentDepth = std::make_unique<Renderbuffer>();
    _targets.transparentDepth->configure(_targetSize.x, _targetSize.y, PixelFormat::Depth24);
    _targets.transparentDepth->init();

    _targets.transparent = std::make_unique<Framebuffer>();
    _targets.transparent->attachColorsDepth({_targets.transparentAccum,
                                             _targets.transparentRevealage,
                                             _targets.transparentAdditive},
                                            _targets.transparentDepth);
    _targets.transparent->init();

    // Ping-pong framebuffers

    _targets.pingColor = std::make_unique<Texture>(
        "retro_ping_color",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.pingColor->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA8);
    _targets.pingColor->init();

    _targets.pongColor = std::make_unique<Texture>(
        "retro_pong_color",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.pongColor->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA8);
    _targets.pongColor->init();

    _targets.pingPongDepth = std::make_unique<Renderbuffer>();
    _targets.pingPongDepth->configure(_targetSize.x, _targetSize.y, PixelFormat::Depth24);
    _targets.pingPongDepth->init();

    _targets.ping = std::make_unique<Framebuffer>();
    _targets.ping->attachColorDepth(_targets.pingColor, _targets.pingPongDepth);
    _targets.ping->init();

    _targets.pong = std::make_unique<Framebuffer>();
    _targets.pong->attachColorDepth(_targets.pongColor, _targets.pingPongDepth);
    _targets.pong->init();

    // Output framebuffer

    _targets.outputColor = std::make_unique<Texture>(
        "retro_output_color",
        TextureType::TwoDim,
        getTextureProperties(TextureUsage::ColorBuffer));
    _targets.outputColor->clear(_targetSize.x, _targetSize.y, PixelFormat::RGBA8);
    _targets.outputColor->init();

    _targets.outputDepth = std::make_unique<Renderbuffer>();
    _targets.outputDepth->configure(_targetSize.x, _targetSize.y, PixelFormat::Depth24);
    _targets.outputDepth->init();

    _targets.output = std::make_unique<Framebuffer>();
    _targets.output->attachColorDepth(_targets.outputColor, _targets.outputDepth);
    _targets.output->init();
}

Texture &RetroRenderPipeline::render(const FrameEffects &effects) {
    auto pass = RetroRenderPass {_options,
                                 _context,
                                 _shaderRegistry,
                                 _statistic,
                                 _meshRegistry,
                                 _textureRegistry,
                                 _uniforms};

    bool dirLightShadows = _passCallbacks.count(RenderPassName::DirLightShadowsPass) > 0;
    bool pointLightShadows = _passCallbacks.count(RenderPassName::PointLightShadows) > 0;
    if (dirLightShadows || pointLightShadows) {
        _context.bindDrawFramebuffer(*_targets.shadows, {});
        _context.withViewport(glm::ivec4 {0, 0, _options.shadowResolution, _options.shadowResolution}, [this, &pass, &dirLightShadows]() {
            // The map the pass draws into is sized and attached before it is
            // cleared.
            if (dirLightShadows) {
                fitShadowMap(*_targets.dirLightShadowsDepth, TextureUnits::shadowMapArray);
                _targets.shadows->attachTexture(*_targets.dirLightShadowsDepth, Framebuffer::Attachment::Depth);
                _context.clearDepth();
                _passCallbacks.at(RenderPassName::DirLightShadowsPass)(pass);
            } else {
                fitShadowMap(*_targets.pointLightShadowsDepth, TextureUnits::shadowMapCube);
                _targets.shadows->attachTexture(*_targets.pointLightShadowsDepth, Framebuffer::Attachment::Depth);
                _context.clearDepth();
                _passCallbacks.at(RenderPassName::PointLightShadows)(pass);
            }
        });
    }

    glm::ivec4 screenRect {0, 0, _targetSize};
    _context.withViewport(screenRect, [this, &pass, &dirLightShadows, &pointLightShadows, &screenRect, &effects]() {
        // Render opaque geometry. Where nothing is drawn the frame shows the
        // clear colour, and no hilight.
        _context.bindDrawFramebuffer(*_targets.opaque, {0, 1});
        _context.clearColorDepth();
        _context.bindDrawFramebuffer(*_targets.opaque, {0});
        _context.clearColor(glm::vec4(effects.clearColor, 0.0f));
        _context.bindDrawFramebuffer(*_targets.opaque, {0, 1});
        if (_passCallbacks.count(RenderPassName::OpaqueGeometry) > 0) {
            if (dirLightShadows) {
                _context.bindTexture(*_targets.dirLightShadowsDepth, TextureUnits::shadowMapArray);
            } else if (pointLightShadows) {
                _context.bindTexture(*_targets.pointLightShadowsDepth, TextureUnits::shadowMapCube);
            }
            _passCallbacks.at(RenderPassName::OpaqueGeometry)(pass);
        }

        // Blur hilights
        GaussianBlurParams blurParams;
        blurParams.vertical = false;
        blurParams.strong = true;
        applyGaussianBlur(
            *_targets.opaqueHilights,
            *_targets.ping,
            _targetSize,
            blurParams);
        blurParams.vertical = true;
        applyGaussianBlur(
            *_targets.pingColor,
            *_targets.pong,
            _targetSize,
            blurParams);
        _context.blitFramebuffer(
            *_targets.pong,
            *_targets.opaque,
            screenRect, screenRect,
            0, 1);

        // Blended model meshes are drawn over the opaque picture one after
        // another, each writing its depth where it shows, so each hides
        // what is drawn after it and blends over what was drawn before.
        if (_passCallbacks.count(RenderPassName::OrderedBlendedGeometry) > 0) {
            _context.bindDrawFramebuffer(*_targets.opaque, {0, 1});
            pass.setCompositing(true);
            _context.withBlendMode(BlendMode::Premultiplied, [this, &pass]() {
                _passCallbacks.at(RenderPassName::OrderedBlendedGeometry)(pass);
            });
            pass.setCompositing(false);
        }

        // Render transparent geometry
        if (_passCallbacks.count(RenderPassName::TransparentGeometry) > 0) {
            _context.blitFramebuffer(
                *_targets.opaque,
                *_targets.transparent,
                screenRect, screenRect,
                0, 0,
                FramebufferBlitFlags::depth);
            // Blended model meshes write their depth first, so that what
            // they cover stays hidden when they are blended
            if (_passCallbacks.count(RenderPassName::BlendedGeometryDepth) > 0) {
                _context.bindDrawFramebuffer(*_targets.transparent, {});
                _passCallbacks.at(RenderPassName::BlendedGeometryDepth)(pass);
            }
            _context.bindDrawFramebuffer(*_targets.transparent, {0, 1, 2});
            _context.clearColor({0.0f, 0.0f, 0.0f, 1.0f});
            _context.withBlendMode(BlendMode::OIT_Transparent, [this, &pass]() {
                _context.withDepthMask(false, [this, &pass]() {
                    _passCallbacks.at(RenderPassName::TransparentGeometry)(pass);
                });
            });
        }

        // Blend opaque and transparent geometry
        _context.bindDrawFramebuffer(*_targets.output, {0});
        _context.useProgram(_shaderRegistry.get(ShaderProgramId::oitBlend));
        _context.bindTexture(*_targets.opaqueColor, TextureUnits::mainTex);
        _context.bindTexture(*_targets.opaqueHilights, TextureUnits::hilights);
        _context.bindTexture(*_targets.transparentAccum, TextureUnits::oitAccum);
        _context.bindTexture(*_targets.transparentRevealage, TextureUnits::oitRevealage);
        _context.bindTexture(*_targets.transparentAdditive, TextureUnits::oitAdditive);
        _context.clearColorDepth();
        _meshRegistry.get(MeshName::quadNDC).draw(_statistic);

        if (_options.fxaa && _options.sharpen) {
            applyFXAA(*_targets.outputColor, *_targets.ping, _targetSize);
            applySharpen(*_targets.pingColor, *_targets.pong, _targetSize, kSharpenAmount);
            _context.blitFramebuffer(
                *_targets.pong,
                *_targets.output,
                screenRect, screenRect,
                0, 0);
        } else if (_options.fxaa || _options.sharpen) {
            if (_options.fxaa) {
                applyFXAA(*_targets.outputColor, *_targets.ping, _targetSize);
            } else if (_options.sharpen) {
                applySharpen(*_targets.outputColor, *_targets.ping, _targetSize, kSharpenAmount);
            }
            _context.blitFramebuffer(
                *_targets.ping,
                *_targets.output,
                screenRect, screenRect,
                0, 0);
        }

        // Post-processing effects
        if (_passCallbacks.count(RenderPassName::PostProcessing) > 0) {
            _passCallbacks.at(RenderPassName::PostProcessing)(pass);
        }
        applySpeedBlur(effects, *_targets.output, *_targets.outputColor, *_targets.ping);
        applyDistortionOverlays(effects, *_targets.output, *_targets.outputColor, *_targets.ping);
        applyVideoEffect(effects, *_targets.output, *_targets.outputColor, *_targets.ping);

        // Draw debug elements (lines, points, etc.)
        _context.bindDrawFramebuffer(*_targets.output, {0});
        _context.clearDepth();
        if (_passCallbacks.count(RenderPassName::Debug) > 0) {
            _passCallbacks.at(RenderPassName::Debug)(pass);
        }

        _context.resetDrawFramebuffer();
    });

    return *_targets.outputColor;
}

} // namespace scene

} // namespace reone
