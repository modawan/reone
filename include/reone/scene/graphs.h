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

#include "graph.h"

namespace reone {

namespace graphics {

struct GraphicsOptions;
struct GraphicsServices;

} // namespace graphics

namespace audio {

struct AudioServices;

}

namespace resource {

struct ResourceServices;

}

namespace scene {

class IRenderPipelineFactory;

class ISceneGraphs {
public:
    virtual ~ISceneGraphs() = default;

    virtual void reserve(std::string name) = 0;
    // Replace one scene, releasing its node arena as well as its roots.
    virtual void reset(std::string name) = 0;
    /**
     * Replaces one scene as reset does, the new scene keeping the old one's
     * render pipeline, so a scene built again at the same size does not make
     * its render targets again.
     */
    virtual void renew(std::string name) = 0;
    /**
     * Drops one scene, with its render pipeline unless another scene renders
     * through it; a scene of that name is made again by reserve, reset or
     * renew.
     */
    virtual void remove(const std::string &name) = 0;

    virtual ISceneGraph &get(const std::string &name) = 0;

    virtual std::set<std::string> sceneNames() const = 0;

    /** Sets the order blended models are drawn in, in every scene there is and every one made after. */
    virtual void setBlendedModelOrder(BlendedModelOrder order) = 0;
};

/**
 * The scenes by name. A scene renders through the pipeline every scene of
 * its renderer and size shares, unless it is given one of its own
 * (keepOwnRenderPipeline): scenes render one after another, and each output
 * is drawn before the next scene renders.
 */
class SceneGraphs : public ISceneGraphs, boost::noncopyable {
public:
    SceneGraphs(
        IRenderPipelineFactory &renderPipelineFactory,
        graphics::GraphicsOptions &graphicsOpt,
        graphics::GraphicsServices &graphicsSvc,
        audio::AudioServices &audioSvc,
        resource::ResourceServices &resourceSvc) :
        _renderPipelineFactory(renderPipelineFactory),
        _graphicsOpt(graphicsOpt),
        _graphicsSvc(graphicsSvc),
        _audioSvc(audioSvc),
        _resourceSvc(resourceSvc) {
    }

    void reserve(std::string name) override;
    void reset(std::string name) override;
    void renew(std::string name) override;
    void remove(const std::string &name) override;
    void setBlendedModelOrder(BlendedModelOrder order) override;

    ISceneGraph &get(const std::string &name) override;

    /**
     * Makes scene \p name render through a pipeline of its own, kept from one
     * frame to the next for what it carries over, such as the speed blur.
     */
    void keepOwnRenderPipeline(std::string name) { _ownRenderPipelines.insert(std::move(name)); }

    std::set<std::string> sceneNames() const override {
        auto names = std::set<std::string>();
        for (auto &scene : _scenes) {
            names.insert(scene.first);
        }
        return names;
    }

private:
    IRenderPipelineFactory &_renderPipelineFactory;
    graphics::GraphicsOptions &_graphicsOpt;
    graphics::GraphicsServices &_graphicsSvc;
    audio::AudioServices &_audioSvc;
    resource::ResourceServices &_resourceSvc;

    std::unordered_map<std::string, std::shared_ptr<SceneGraph>> _scenes;
    std::set<std::string> _ownRenderPipelines;
    BlendedModelOrder _blendedModelOrder {BlendedModelOrder::CharactersFirst};
    /** The pipelines the scenes share, by renderer and size, while a scene renders through one. */
    std::map<std::tuple<RendererType, int, int>, std::weak_ptr<IRenderPipeline>> _sharedRenderPipelines;

    std::shared_ptr<IRenderPipeline> sharedRenderPipeline(RendererType type, glm::ivec2 size);
    void dropFramebufferBindings();
};

} // namespace scene

} // namespace reone
