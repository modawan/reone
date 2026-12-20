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

#include "reone/scene/graphs.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"

namespace reone {

namespace scene {

void SceneGraphs::reserve(std::string name) {
    if (_scenes.count(name) > 0) {
        return;
    }
    reset(std::move(name));
}

void SceneGraphs::reset(std::string name) {
    auto scene = std::make_unique<SceneGraph>(
        name,
        _renderPipelineFactory,
        _graphicsOpt,
        _graphicsSvc,
        _audioSvc,
        _resourceSvc);
    scene->setBlendedModelOrder(_blendedModelOrder);
    if (_ownRenderPipelines.count(name) == 0) {
        scene->setRenderPipelineSource([this](RendererType type, glm::ivec2 size) {
            return sharedRenderPipeline(type, size);
        });
    }

    if (_scenes.count(name)) {
        dropFramebufferBindings();
    }
    _scenes[name] = std::move(scene);
}

void SceneGraphs::setBlendedModelOrder(BlendedModelOrder order) {
    _blendedModelOrder = order;
    for (auto &scene : _scenes) {
        scene.second->setBlendedModelOrder(order);
    }
}

void SceneGraphs::renew(std::string name) {
    // The old scene lives until its pipeline is handed over.
    auto old = _scenes.find(name);
    std::shared_ptr<SceneGraph> previous = old != _scenes.end() ? old->second : nullptr;
    reset(name);
    if (previous) {
        _scenes.at(name)->takeRenderPipeline(*previous);
    }
}

void SceneGraphs::remove(const std::string &name) {
    auto scene = _scenes.find(name);
    if (scene == _scenes.end()) {
        return;
    }
    dropFramebufferBindings();
    _scenes.erase(scene);
}

void SceneGraphs::dropFramebufferBindings() {
    // The graphics context caches references to framebuffer objects. Drop
    // those bindings before destroying a scene's render targets.
    _graphicsSvc.context.resetReadFramebuffer();
    _graphicsSvc.context.resetDrawFramebuffer();
}

std::shared_ptr<IRenderPipeline> SceneGraphs::sharedRenderPipeline(RendererType type, glm::ivec2 size) {
    auto &shared = _sharedRenderPipelines[{type, size.x, size.y}];
    auto pipeline = shared.lock();
    if (!pipeline) {
        pipeline = _renderPipelineFactory.create(type, size);
        pipeline->init();
        shared = pipeline;
    }
    // A size no scene renders at any more is forgotten.
    for (auto it = _sharedRenderPipelines.begin(); it != _sharedRenderPipelines.end();) {
        if (it->second.expired()) {
            it = _sharedRenderPipelines.erase(it);
        } else {
            ++it;
        }
    }
    return pipeline;
}

ISceneGraph &SceneGraphs::get(const std::string &name) {
    auto maybeScene = _scenes.find(name);
    if (maybeScene == _scenes.end()) {
        throw std::logic_error(str(boost::format("Scene not found by name '%s'") % name));
    }
    return *maybeScene->second;
}

} // namespace scene

} // namespace reone
