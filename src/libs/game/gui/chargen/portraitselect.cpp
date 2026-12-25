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

#include "reone/game/gui/chargen/portraitselect.h"

#include <algorithm>

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/panel.h"
#include "reone/game/object/creature.h"
#include "reone/game/portrait.h"
#include "reone/game/portraits.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/model.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

static constexpr char kPortraitLightModel[] = "cghead_light";
static constexpr char kPortraitLightAnimation[] = "default";
static constexpr char kMaleCameraHook[] = "camerahookm";
static constexpr char kFemaleCameraHook[] = "camerahookf";

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_ACCEPT", "BTN_ARRL", "BTN_ARRR", "BTN_BACK", "LBL_BEVEL_B", "LBL_BEVEL_L",
    "LBL_BEVEL_M", "LBL_BEVEL_R", "LBL_BEVEL_T", "LBL_HEAD", "LBL_PORTRAIT", "MAIN_TITLE_LBL",
    "SUB_TITLE_LBL"};
/** The controls the panel also shows in TSL. */
static const std::unordered_set<std::string> kTSLPanelControls {
    "LBL_BAR1", "LBL_BAR2", "LBL_BAR3", "LBL_BAR4", "LBL_BAR5", "LBL_BAR6",
    "LBL_BAR7", "LBL_BAR8"};

void PortraitSelection::onGUILoaded() {
    if (!_game.isTSL()) {
        loadBackground(BackgroundType::Menu);
    }

    bindControls();
    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kNoTitleControls);

    setButtonColors(*_controls.BTN_ACCEPT);
    setButtonColors(*_controls.BTN_BACK);

    // A click on an arrow clicks, and the step sounds as an entry gaining
    // focus.
    _controls.BTN_ARRL->setOnClick([this]() {
        stepPortrait(-1);
    });
    _controls.BTN_ARRR->setOnClick([this]() {
        stepPortrait(1);
    });
    _controls.BTN_ACCEPT->setOnClick([this]() {
        if (_currentPortrait < 0) {
            return;
        }
        Character character(_charGen.character());
        character.portraitId = currentPortraitRow();
        character.appearance = getAppearanceFromCurrentPortrait();
        _charGen.setCharacter(std::move(character));
        _charGen.acceptScreen();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        _charGen.openSteps();
    });
    followKeyboard(*_gui, {"BTN_BACK", "BTN_ACCEPT", "BTN_ARRR", "BTN_ARRL"});
}

bool PortraitSelection::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right)) {
        // A held arrow steps once.
        if (!event.key.repeat) {
            stepPortrait(event.key.code == input::KeyCode::Left ? -1 : 1);
        }
        return true;
    }
    if (!_portraitRows.empty() && clickOnEnter(*this, event, "BTN_ACCEPT")) {
        return true;
    }
    return GameGUI::handle(event);
}

void PortraitSelection::stepPortrait(int step) {
    const int count = static_cast<int>(_portraitRows.size());
    if (count == 0) {
        return;
    }
    playEnterSound();
    _currentPortrait = ((_currentPortrait + step) % count + count) % count;
    loadCurrentPortrait();
    showHeadCreature();
}

void PortraitSelection::setButtonColors(Control &control) {
    if (_game.isTSL()) {
        return;
    }
    Control::Text text(control.text());
    text.color = _baseColor;
    control.setText(std::move(text));

    Control::Border hilight(control.hilight());
    hilight.color = _hilightColor;
    control.setHilight(std::move(hilight));
}

void PortraitSelection::buildHeadView() {
    // The portrait view shows the character on its own at the scene's
    // origin, pausing, beside the view's light model, which loops its
    // default animation. The camera hangs from the light's hook for the
    // gender. Without the light model the view is not set up.
    auto light = _services.resource.models.get(kPortraitLightModel);
    if (!light) {
        return;
    }
    _characterIdle.stop();
    _headCreatures.clear();
    _headCreature.reset();
    auto &sceneGraph = emptyViewGraph(kScenePortraitSelect);
    showLightView(
        *_controls.LBL_HEAD, sceneGraph, light,
        [](ModelSceneNode &model) {
            model.playAnimation(kPortraitLightAnimation, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        },
        _charGen.character().gender == Gender::Male ? kMaleCameraHook : kFemaleCameraHook,
        glm::mat4 {1.0f}, glm::vec3 {0.0f});
    showHeadCreature();
}

void PortraitSelection::showHeadCreature() {
    if (_controls.LBL_HEAD->sceneName().empty()) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(kScenePortraitSelect);
    if (_headCreature) {
        if (auto shownModel = std::static_pointer_cast<ModelSceneNode>(_headCreature->sceneNode())) {
            sceneGraph.removeRoot(*shownModel);
        }
    }
    // A body is built the first time the list shows it, and kept while the
    // list is open.
    const int appearance = getAppearanceFromCurrentPortrait();
    auto &creature = _headCreatures[appearance];
    if (!creature) {
        creature = newPreviewCreature(_game, sceneGraph, appearance, _charGen.character().attributes.getEffectiveClass());
    }
    _headCreature = creature;
    // The camera rises along the hook's own up axis by the character's camera
    // hook height.
    if (auto camera = sceneGraph.camera(); camera && camera->get().isHanging()) {
        camera->get().setLocalTransform(glm::translate(glm::vec3 {0.0f, creature->cameraHookHeight(), 0.0f}));
    }
    if (auto creatureModel = std::static_pointer_cast<ModelSceneNode>(creature->sceneNode())) {
        _characterIdle.start(creatureModel);
        sceneGraph.addRoot(std::move(creatureModel));
    } else {
        _characterIdle.stop();
    }
}

void PortraitSelection::releaseHeadView() {
    _characterIdle.stop();
    _headCreatures.clear();
    _headCreature.reset();
    releaseView(*_controls.LBL_HEAD, kScenePortraitSelect);
}

// The character fidgets again after one second and up to 2.99 seconds more,
// a whole number of hundredths: one of 300 waits, each as likely.
IdleCycle::Settings PortraitSelection::portraitIdle() {
    IdleCycle::Settings settings;
    settings.pauses = {"pause1"};
    settings.gestures = {"pause2", "listen"};
    settings.minWait = 1.0f;
    settings.waitSteps = 299;
    settings.waitStep = 0.01f;
    return settings;
}

void PortraitSelection::update(float dt) {
    GameGUI::update(dt);
    _characterIdle.update(dt);
}

int PortraitSelection::getAppearanceFromCurrentPortrait() const {
    const Portrait &portrait = _services.game.portraits.portraits()[currentPortraitRow()];
    return portraitAppearance(portrait, _charGen.character().attributes.getEffectiveClass());
}

void PortraitSelection::updatePortraits() {
    // A fidget falls due as the screen opens.
    _characterIdle.restartWait(true);
    _portraitRows = playerPortraitRows(_services.game.portraits.portraits(), _charGen.character().gender, true);
    // Without a portrait to list, the screen shows none and offers neither
    // the arrows nor Accept.
    const bool listed = !_portraitRows.empty();
    _controls.BTN_ARRL->setVisible(listed);
    _controls.BTN_ARRR->setVisible(listed);
    _controls.BTN_ACCEPT->setVisible(listed);
    _controls.LBL_HEAD->setVisible(listed);
    if (!listed) {
        _currentPortrait = -1;
        _characterIdle.stop();
        _controls.LBL_PORTRAIT->setBorderFill(std::string());
        return;
    }
    // The list opens at the character's own portrait, or at its first
    // portrait when the character's is not listed.
    if (!resetCurrentPortrait()) {
        _currentPortrait = 0;
        loadCurrentPortrait();
        buildHeadView();
    }
}

bool PortraitSelection::resetCurrentPortrait() {
    // The list returns to the character's own portrait; with the character's
    // portrait not listed, the list is left at no portrait.
    const auto &portraitId = _charGen.character().portraitId;
    auto maybeRow = portraitId ? std::find(_portraitRows.begin(), _portraitRows.end(), *portraitId) : _portraitRows.end();
    if (maybeRow == _portraitRows.end()) {
        _currentPortrait = -1;
        return false;
    }
    _currentPortrait = static_cast<int>(std::distance(_portraitRows.begin(), maybeRow));
    loadCurrentPortrait();
    buildHeadView();
    return true;
}

void PortraitSelection::loadCurrentPortrait() {
    _controls.LBL_PORTRAIT->setBorderFill(_services.game.portraits.portraits()[currentPortraitRow()].resRef);
}

} // namespace game

} // namespace reone
