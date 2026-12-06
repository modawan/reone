/*
 * Copyright (c) 2026 The reone project contributors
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

#include "reone/game/floatingtext.h"

#include <algorithm>
#include <string>

#include "reone/game/game.h"
#include "reone/game/gui.h"
#include "reone/game/object.h"
#include "reone/game/object/camera.h"
#include "reone/game/object/creature.h"
#include "reone/graphics/camera.h"
#include "reone/graphics/context.h"
#include "reone/graphics/font.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/di/services.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/strings.h"
#include "reone/scene/node/camera.h"

using namespace reone::graphics;

namespace reone {

namespace game {

static constexpr float kFloatingTextOffsetY = 32.0f;
static constexpr float kFloatingTextDuration = 1.5f;
static constexpr float kExperienceTextDuration = 3.0f;
static constexpr int kMaxFloatingTextEntries = 5;
static constexpr int kMissStrRef = 1373;
static constexpr int kExperienceStrRef = 38551;
static constexpr int kLevelUpStrRef = 32154;

// The black edge around floating text is one screen pixel thick at every
// resolution; it does not scale with the GUI.
static constexpr float kFloatingTextEdgeSize = 1.0f;

static const glm::vec3 kDamageColor(0.74f, 0.11f, 0.0f);
static const glm::vec3 kHealColor(0.28f, 0.92f, 0.11f);
static const glm::vec3 kMissColor(1.0f);
static const glm::vec3 kExperienceColor(0.95f, 0.0f, 0.85f);
static const glm::vec3 kLevelUpColor(0.98f, 0.45f, 0.0f);

static glm::vec2 projectToScreen(
    const glm::vec3 &position,
    const glm::mat4 &view,
    const glm::mat4 &projection,
    int width,
    int height) {

    static const glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);
    glm::vec3 screen = glm::project(position, view, projection, viewport);
    return glm::vec2(
        width * screen.x,
        height * (1.0f - screen.y));
}

void FloatingText::drawWithEdge(
    const std::function<void(const glm::vec3 &, const glm::vec4 &)> &draw,
    const glm::vec2 &position,
    const glm::vec3 &color,
    float alpha) {

    static const glm::vec2 kEdgeOffsets[] = {
        {-kFloatingTextEdgeSize, kFloatingTextEdgeSize},
        {kFloatingTextEdgeSize, kFloatingTextEdgeSize},
        {kFloatingTextEdgeSize, -kFloatingTextEdgeSize},
        {-kFloatingTextEdgeSize, -kFloatingTextEdgeSize},
    };
    const glm::vec4 black(0.0f, 0.0f, 0.0f, alpha);
    for (const glm::vec2 &offset : kEdgeOffsets) {
        draw(glm::vec3(position + offset, 0.0f), black);
    }
    draw(glm::vec3(position, 0.0f), glm::vec4(color, alpha));
}

void FloatingText::addDamage(
    const Object &object, int amount, int adjustedAmount, uint32_t damager) {

    auto leader = _game.party().getLeader();
    if (!leader) {
        return;
    }

    if (damager == leader->id()) {
        add(object, std::to_string(amount), Style::Damage);
    } else if (object.id() == leader->id()) {
        add(object, std::to_string(adjustedAmount), Style::Damage);
    }
}

void FloatingText::addHeal(const Object &object, int amount) {
    if (!_game.party().isMember(object) && _game.lastTarget() != object.id()) {
        return;
    }

    add(object, std::to_string(amount), Style::Heal);
}

void FloatingText::addMiss(const Creature &attacker, const Object &target) {
    auto leader = _game.party().getLeader();
    if (!leader || attacker.id() != leader->id()) {
        return;
    }

    add(
        target,
        _game.getInterfaceText(kMissStrRef),
        Style::Miss);
}

void FloatingText::addExperience(const Object &object, int amount) {
    // The label, a space and the amount.
    add(object, _game.getInterfaceText(kExperienceStrRef) + " " + std::to_string(amount), Style::Experience);
}

void FloatingText::addLevelUp(const Object &object, int level) {
    // The label, a space and the level.
    add(object, _game.getInterfaceText(kLevelUpStrRef) + " " + std::to_string(level), Style::LevelUp);
}

// Experience and a level reached stay up twice as long as the other numbers.
float FloatingText::getDuration(Style style) {
    return style == Style::Experience || style == Style::LevelUp ? kExperienceTextDuration : kFloatingTextDuration;
}

void FloatingText::add(const Object &object, std::string text, Style style) {
    if (!_game.floatingTextEnabled()) {
        return;
    }
    for (Entry &entry : _entries) {
        if (entry.objectId == object.id()) {
            ++entry.stack;
        }
    }
    _entries.erase(
        std::remove_if(_entries.begin(), _entries.end(), [&object](const Entry &entry) {
            return entry.objectId == object.id() && entry.stack > kMaxFloatingTextEntries;
        }),
        _entries.end());

    std::optional<glm::vec2> anchorOffset;
    auto model = object.sceneNode();
    auto camera = _game.getActiveCamera();
    auto cameraNode = camera ? camera->cameraSceneNode() : nullptr;
    auto graphicsCamera = cameraNode ? cameraNode->camera() : nullptr;
    if (model && graphicsCamera) {
        const auto &options = _game.options().graphics;
        const glm::mat4 &projection = graphicsCamera->projection();
        const glm::mat4 &view = graphicsCamera->view();
        glm::vec2 originScreen = projectToScreen(
            model->origin(),
            view,
            projection,
            options.width,
            options.height);
        glm::vec2 reticleScreen = projectToScreen(
            object.getSelectablePosition(),
            view,
            projection,
            options.width,
            options.height);
        anchorOffset = reticleScreen - originScreen;
    }

    _entries.push_back({object.id(),
                        std::move(text),
                        style,
                        getDuration(style),
                        1,
                        std::move(anchorOffset)});
}

void FloatingText::update(float dt) {
    for (Entry &entry : _entries) {
        entry.remaining -= dt;
    }
    _entries.erase(
        std::remove_if(_entries.begin(), _entries.end(), [](const Entry &entry) {
            return entry.remaining <= 0.0f;
        }),
        _entries.end());
}

void FloatingText::render() {
    if (_entries.empty()) {
        return;
    }
    const auto &options = _game.options().graphics;
    const std::string fontResRef = _services.gui.guis.fontName("fnt_d16x16");
    if (!_font || _fontResRef != fontResRef) {
        _font = _services.resource.fonts.get(fontResRef);
        if (!_font) {
            _font = _services.resource.fonts.get("fnt_d16x16");
        }
        _fontResRef = fontResRef;
    }
    if (!_font) {
        throw resource::ResourceNotFoundException(
            "Floating-text font not found: " + fontResRef);
    }

    auto camera = _game.getActiveCamera();
    if (!camera) {
        return;
    }

    auto cameraNode = camera->cameraSceneNode();
    auto graphicsCamera = cameraNode ? cameraNode->camera() : nullptr;
    if (!graphicsCamera) {
        return;
    }

    const glm::mat4 &projection = graphicsCamera->projection();
    const glm::mat4 &view = graphicsCamera->view();
    const glm::vec3 cameraForward = graphicsCamera->forward();
    const glm::vec3 cameraPosition = graphicsCamera->position();
    const float layoutScale = std::min(options.width / 800.0f, options.height / 600.0f) * options.guiScale;
    const float textScale = layoutScale * options.guiTextScale * kK1CombatTextScale;
    const float lineHeight = _font->lineAdvance(textScale);

    _services.graphics.uniforms.setGlobals([&options](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(
            0.0f,
            static_cast<float>(options.width),
            static_cast<float>(options.height),
            0.0f,
            0.0f,
            100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });

    _services.graphics.context.withDepthTestMode(
        DepthTestMode::None,
        [this, &projection, &view, cameraForward, cameraPosition,
         &options, layoutScale, textScale, lineHeight]() {
            _services.graphics.context.withDepthMask(
                false,
                [this, &projection, &view, cameraForward, cameraPosition,
                 &options, layoutScale, textScale, lineHeight]() {
                    _services.graphics.context.withBlendMode(
                        BlendMode::Normal,
                        [this, &projection, &view, cameraForward, cameraPosition,
                         &options, layoutScale, textScale, lineHeight]() {
                            for (auto it = _entries.rbegin();
                                 it != _entries.rend();
                                 ++it) {
                                const Entry &entry = *it;
                                auto object = _game.getObjectById(entry.objectId);
                                if (!object) {
                                    continue;
                                }

                                auto model = object->sceneNode();
                                if (!model) {
                                    continue;
                                }

                                const glm::vec3 position = model->origin();
                                if (glm::dot(cameraForward, position) <=
                                    glm::dot(cameraForward, cameraPosition)) {
                                    continue;
                                }

                                if (!entry.anchorOffset) {
                                    continue;
                                }

                                glm::vec2 screen = projectToScreen(
                                    position,
                                    view,
                                    projection,
                                    options.width,
                                    options.height);

                                glm::vec3 color;
                                switch (entry.style) {
                                case Style::Damage:
                                    color = kDamageColor;
                                    break;
                                case Style::Heal:
                                    color = kHealColor;
                                    break;
                                case Style::Experience:
                                    color = kExperienceColor;
                                    break;
                                case Style::LevelUp:
                                    color = kLevelUpColor;
                                    break;
                                case Style::Miss:
                                    color = kMissColor;
                                    break;
                                }

                                float x = screen.x + entry.anchorOffset->x;
                                float y = screen.y + entry.anchorOffset->y -
                                          kFloatingTextOffsetY * layoutScale -
                                          (entry.stack - 0.5f) * lineHeight;
                                float alpha = entry.remaining / getDuration(entry.style);

                                drawWithEdge(
                                    [this, &entry, textScale](const glm::vec3 &position, const glm::vec4 &drawColor) {
                                        _font->render(
                                            entry.text,
                                            position,
                                            drawColor,
                                            TextGravity::CenterCenter,
                                            textScale);
                                    },
                                    glm::vec2(x, y),
                                    color,
                                    alpha);
                            }
                        });
                });
        });
}

void FloatingText::reset() {
    _entries.clear();
    _font.reset();
    _fontResRef.clear();
}

} // namespace game

} // namespace reone
