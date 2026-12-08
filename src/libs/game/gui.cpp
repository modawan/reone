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

#include "reone/game/gui.h"

#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/graphics/model.h"
#include "reone/gui/control.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/resource/provider/models.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"
#include "reone/scene/types.h"

using namespace reone::scene;

namespace reone::game {

// A creature view's camera hangs from a node of its light model; T3-M4 (and
// TSL's 3C-FD), HK-47 and Zaalbar have their own.
static constexpr char kViewCameraHook[] = "camerahook";
static constexpr char kT3M4CameraHook[] = "camerahookt";
static constexpr char kHK47CameraHook[] = "camerahookh";
static constexpr char kZaalbarCameraHook[] = "camerahookz";
static constexpr char kT3M4Tag[] = "t3m4";
static constexpr char kHK47Tag[] = "hk47";
static constexpr char kZaalbarTag[] = "zaalbar";
static constexpr char k3CFDTag[] = "3cfd";

// The light model's alignment steps are five apart.
static constexpr int kViewAlignmentStep = 5;

// A creature view hangs its creature from this light model.
static constexpr char kViewLightModel[] = "charrec_light";

GameGUI::GameGUI(Game &game, ServicesView &services) :
    PresentationGUI(game.gameId(), game.options().graphics,
                    {services.gui.guis, services.resource.textures,
                     services.audio.mixer, services.game.guiSounds}),
    _game(game),
    _services(services) {
}

const std::unordered_set<std::string> GameGUI::kNoTitleControls;

void GameGUI::showOnlyNamedControls(
    const std::unordered_set<std::string> &controls,
    const std::unordered_set<std::string> &titleControls) {
    for (auto &control : _gui->rootControl().children()) {
        const std::string &tag = control.get().tag();
        if (controls.count(tag) == 0 && titleControls.count(tag) == 0) {
            control.get().setVisible(false);
        }
    }
}

std::optional<glm::ivec2> GameGUI::pointAtControl(const std::string &tag) {
    const auto centre = screenCentreOf(tag);
    if (!centre) {
        return std::nullopt;
    }
    return _game.movePointerForOpening(*centre);
}

std::optional<glm::ivec2> GameGUI::screenCentreOf(const std::string &tag) const {
    const auto extent = screenExtentOf(tag);
    if (!extent) {
        return std::nullopt;
    }
    return glm::ivec2 {extent->left + extent->width / 2, extent->top + extent->height / 2};
}

std::shared_ptr<Creature> GameGUI::newShownCreature(ISceneGraph &sceneGraph, const Creature &shown) const {
    auto creature = _game.newPresentationCreature(sceneGraph.name());
    creature->setFacing(-glm::half_pi<float>());
    creature->setAppearance(shown.appearance());
    creature->setGoodEvil(shown.goodEvil());
    // A disguise shows over the texture variation the creature shows.
    creature->takeShownTextureVariation(shown);
    auto body = shown.equipment().find(InventorySlots::body);
    if (body != shown.equipment().end()) {
        auto item = _game.newPresentationItem();
        item->clone(*body->second);
        creature->equip(InventorySlots::body, item);
    }
    creature->loadAppearance();
    creature->updateModelAnimation();
    return creature;
}

// An open modal panel takes every event. Escape, not repeated, closes it with
// a click, or does with a click what the panel gives it in its place.
bool GameGUI::handle(const input::Event &event) {
    if (_modalPanels.empty()) {
        return PresentationGUI::handle(event);
    }
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        if (!event.key.repeat) {
            playClickSound();
            if (const auto escape = _modalPanels.back().escape) {
                // The panel gives up a held press first, as it does closing,
                // so what it keeps has a held slider's value.
                _modalPanels.back().gui->clearSelection();
                escape();
            } else {
                closeModalPanel();
            }
        }
        return true;
    }
    _modalPanels.back().gui->handle(event);
    return true;
}

void GameGUI::update(float dt) {
    PresentationGUI::update(dt);
    if (!_modalPanels.empty()) {
        _modalPanels.back().gui->update(dt);
    }
}

void GameGUI::render() {
    PresentationGUI::render();
    for (const auto &panel : _modalPanels) {
        panel.gui->render();
    }
}

void GameGUI::clearSelection() {
    while (!_modalPanels.empty()) {
        closeModalPanel();
    }
    PresentationGUI::clearSelection();
}

// A panel coming up hovers what is under the pointer.
void GameGUI::openModalPanel(std::shared_ptr<gui::IGUI> panel, std::function<void()> leave,
                             std::function<void()> escape) {
    auto &gui = *panel;
    _modalPanels.push_back({std::move(panel), std::move(leave), std::move(escape)});
    gui.hoverOnOpening(_game.pointerPosition());
}

void GameGUI::closeModalPanel() {
    if (_modalPanels.empty()) {
        return;
    }
    auto panel = std::move(_modalPanels.back());
    _modalPanels.pop_back();
    // The panel gives up a held press first: a slider reports its value as
    // it is released.
    panel.gui->clearSelection();
    if (panel.leave) {
        panel.leave();
    }
}

bool GameGUI::isTopModalPanel(const gui::IGUI &panel) const {
    return !_modalPanels.empty() && _modalPanels.back().gui.get() == &panel;
}

bool GameGUI::changeMenuCharacterByPortrait(int place) {
    return changeCharacterByPortrait(place, [this](int at) { return takeMenuMember(at); });
}

bool GameGUI::changeMenuCharacterOnKey(RosterBrowse &browse) {
    return changeCharacterOnKey(menuCharacterChange(browse));
}

MenuCharacterChange GameGUI::menuCharacterChange(RosterBrowse &browse) {
    return MenuCharacterChange {
        [this]() { return _game.party().isRosterBrowsed(); },
        [this, &browse]() { return browse.showNext(rosterBrowseShowable(_game.party())); },
        [this, &browse](int button) { browse.choose(button - 1, rosterBrowseShowable(_game.party())); },
        [this](int count) { return _game.party().changeToNextLivingMember(count, false); },
        [this](int place) { return takeMenuMember(place); }};
}

void GameGUI::bindMenuPortraits(RosterBrowse &browse, gui::Control &first, gui::Control &second, OptionalControl left,
                                OptionalControl right, std::function<void(int)> change, std::function<void()> changed) {
    first.setOnClick([change]() {
        change(1);
    });
    second.setOnClick([change]() {
        change(2);
    });
    // The arrows page the roster while it is browsed; otherwise they pass
    // control on to the next member, or back to the previous.
    auto arrow = [this, &browse, &first, &second, left, right, changed](bool toRight) {
        if (!_game.party().isRosterBrowsed()) {
            if (changeCharacterOnArrow(toRight, menuCharacterChange(browse))) {
                changed();
            }
            return;
        }
        browse.page(toRight, rosterBrowseShowable(_game.party()));
        showPortraitButtons(rosterButtons(_game.party(), browse), first, second, left, right);
    };
    if (left) {
        left->get().setOnClick([arrow]() { arrow(false); });
    }
    if (right) {
        right->get().setOnClick([arrow]() { arrow(true); });
    }
}

bool GameGUI::changeMenuCharacterByButton(RosterBrowse &browse, int button) {
    return changeCharacterOnButton(button, menuCharacterChange(browse));
}

std::shared_ptr<Creature> GameGUI::menuCharacter(RosterBrowse &browse) {
    if (auto character = rosterBrowseCreature(_game.party(), browse.shown())) {
        return character;
    }
    browse.reset();
    return _game.party().getLeader();
}

void GameGUI::showMenuPortraits(RosterBrowse &browse, gui::Control &first, gui::Control &second, OptionalControl left,
                                OptionalControl right) {
    const auto &party = _game.party();
    if (party.isRosterBrowsed()) {
        fillRosterButtons(party, browse);
    }
    showPortraitButtons(party.isRosterBrowsed() ? rosterButtons(party, browse) : memberButtons(party), first, second,
                        left, right);
}

bool GameGUI::stepMenuCharacter(int count) {
    return changeCharacterByPortrait(count, [this](int by) { return _game.party().changeToNextLivingMember(by, false); });
}

bool GameGUI::changeMenuCharacterOnPartyKey() {
    return changeCharacterOnPartyKey([this](int by) { return _game.party().changeToNextLivingMember(by, false); });
}

bool GameGUI::takeMenuMember(int place) {
    return _game.party().changeToMember(place, false);
}

std::string GameGUI::viewCameraHook(const graphics::Model &light, const std::string &tag) const {
    std::string hook {kViewCameraHook};
    if (tag == kT3M4Tag || (isTSL() && tag == k3CFDTag)) {
        hook = kT3M4CameraHook;
    } else if (tag == kHK47Tag) {
        hook = kHK47CameraHook;
    } else if (tag == kZaalbarTag) {
        hook = kZaalbarCameraHook;
    }
    return light.getNodeByName(hook) ? hook : kViewCameraHook;
}

void GameGUI::poseView(ModelSceneNode &light, ModelSceneNode &creature, int goodEvil,
                       const std::string &tag, bool play) const {
    // A view poses evil on the dark side, good on the light side and neutral
    // between.
    const std::string sidePose = goodEvil <= kDarkSideMaxGoodEvil    ? "evil"
                                 : goodEvil >= kLightSideMinGoodEvil ? "good"
                                                                     : "neutral";
    const bool droid = tag == kT3M4Tag || tag == kHK47Tag || (isTSL() && tag == k3CFDTag);
    const std::string creatureAnimation = droid ? "pause1" : sidePose;
    if (play) {
        creature.playAnimation(creatureAnimation, nullptr,
                               AnimationProperties::fromFlags(AnimationFlags::loop | AnimationFlags::propagate));
    }
    std::string lightAnimation;
    if (goodEvil == kMaxGoodEvil) {
        lightAnimation = "good";
    } else if (goodEvil == kMinGoodEvil) {
        lightAnimation = "evil";
    } else {
        lightAnimation = "align" + std::to_string(goodEvil / kViewAlignmentStep + 1);
    }
    // Without that step the light plays the pose of the creature's side; a
    // droid's own pose is not one the light model has.
    if (!light.model().getAnimation(lightAnimation)) {
        lightAnimation = sidePose;
    }
    light.playAnimation(lightAnimation, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

std::shared_ptr<graphics::Model> GameGUI::creatureViewLight() const {
    return _services.resource.models.get(kViewLightModel);
}

void GameGUI::showCreatureView(gui::Control &view, ISceneGraph &sceneGraph, Creature &creature,
                               int goodEvil, const std::string &tag, bool play) const {
    // Without its light model the view is not set up.
    auto light = creatureViewLight();
    if (!light) {
        return;
    }
    showLightView(
        view, sceneGraph, light,
        [this, &creature, goodEvil, &tag, play](ModelSceneNode &model) {
            auto &creatureModel = static_cast<ModelSceneNode &>(*creature.sceneNode());
            model.attach(kViewLightModel, creatureModel);
            poseView(model, creatureModel, goodEvil, tag, play);
        },
        viewCameraHook(*light, tag), glm::mat4 {1.0f}, glm::vec3 {0.0f, 0.0f, creature.cameraHookHeight()});
}

void GameGUI::showLightView(gui::Control &view, ISceneGraph &sceneGraph, std::shared_ptr<graphics::Model> light,
                            const std::function<void(ModelSceneNode &)> &hang, const std::string &cameraHook,
                            const glm::mat4 &cameraTransform, const glm::vec3 &cameraWorldOffset) const {
    // Every 3D view of a character stands in the GUI views' room and sees as
    // they do.
    const auto &extent = view.extent();
    gui::SceneInitializer(sceneGraph)
        .aspect(extent.width / static_cast<float>(extent.height))
        .depth(gui::kGUIViewClipNear, gui::kGUIViewClipFar)
        .perspective(glm::radians(gui::kGUIViewAngle))
        .room(gui::newGUIRoom(sceneGraph, _services.resource.models))
        .modelSupplier([&light, &hang](ISceneGraph &graph) {
            auto model = graph.newModel(light, ModelUsage::GUI);
            hang(*model);
            return model;
        })
        .cameraFromModelNode(cameraHook)
        .cameraTransform(cameraTransform)
        .cameraWorldOffset(cameraWorldOffset)
        .invoke();
    view.setSceneName(sceneGraph.name());
}

// A scene graph keeps every node it has made until it is made anew, so a view
// built again starts from a new graph, which keeps the old one's render
// pipeline.
ISceneGraph &GameGUI::newViewGraph(const std::string &name) const {
    _services.scene.graphs.renew(name);
    return _services.scene.graphs.get(name);
}

void GameGUI::releaseView(gui::Control &view, const std::string &sceneName) const {
    view.setSceneName(std::string());
    _services.scene.graphs.remove(sceneName);
}

void GameGUI::fitViewCamera(const gui::Control &view, float angle) const {
    const auto &extent = view.extent();
    if (view.sceneName().empty() || extent.height <= 0) {
        return;
    }
    auto camera = _services.scene.graphs.get(view.sceneName()).camera();
    if (!camera) {
        return;
    }
    camera->get().setPerspectiveProjection(glm::radians(angle), extent.width / static_cast<float>(extent.height),
                                           gui::kGUIViewClipNear, gui::kGUIViewClipFar);
}

} // namespace reone::game
