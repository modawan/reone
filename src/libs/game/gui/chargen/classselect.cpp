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

#include "reone/game/gui/chargen/classselect.h"

#include "reone/game/d20/classes.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/chargen/portraitselect.h"
#include "reone/game/object/creature.h"
#include "reone/game/portraits.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/resource/2da.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/system/randomutil.h"

using namespace reone::audio;
using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

static constexpr char kClassLightModel[] = "cgbody_light";
static constexpr char kClassCameraHook[] = "camerahook";
// A button grows or shrinks all the way in this many seconds.
static constexpr float kClassButtonResizeTime = 0.25f;

/** The soundset.2da rows of the player character's voices. */
static constexpr int kFemalePlayerSoundSet = 83;
static constexpr int kMalePlayerSoundSet = 85;

static const std::map<Gender, int> g_genderStrRefs {
    {Gender::Male, 646},
    {Gender::Female, 647}};

static const std::map<ClassType, int> g_classDescStrRefs {
    {ClassType::Scoundrel, 32109},
    {ClassType::Scout, 32110},
    {ClassType::Soldier, 32111},
    {ClassType::JediConsular, 48031},
    {ClassType::JediSentinel, 48032},
    {ClassType::JediGuardian, 48033}};

std::optional<int> playerSoundSet(Gender gender, ITwoDAs &twoDas) {
    const int row = gender == Gender::Female ? kFemalePlayerSoundSet : kMalePlayerSoundSet;
    // A table without the row, as TSL's is, leaves the character silent.
    std::shared_ptr<TwoDA> soundSets(twoDas.get("soundset"));
    if (!soundSets || row >= soundSets->getRowCount()) {
        return std::nullopt;
    }
    return row;
}

/** The controls the panel shows in both titles. */
static const std::unordered_set<std::string> kPanelControls {
    "BTN_SEL1", "BTN_SEL2", "BTN_SEL3", "BTN_SEL4", "BTN_SEL5", "BTN_SEL6",
    "3D_MODEL1", "3D_MODEL2", "3D_MODEL3", "3D_MODEL4", "3D_MODEL5", "3D_MODEL6",
    "BTN_BACK", "LBL_CHAR_GEN", "LBL_CLASS", "LBL_DESC", "LBL_INSTRUCTION"};

void ClassSelection::onGUILoaded() {
    // The selection is shown alone, on the menu backdrop.
    loadBackground(BackgroundType::Menu);

    bindControls();
    showOnlyNamedControls(kPanelControls);

    std::vector<Button *> selButtons {
        _controls.BTN_SEL1.get(),
        _controls.BTN_SEL2.get(),
        _controls.BTN_SEL3.get(),
        _controls.BTN_SEL4.get(),
        _controls.BTN_SEL5.get(),
        _controls.BTN_SEL6.get(),
    };
    std::vector<Label *> views {
        _controls.THREE_D_MODEL1.get(),
        _controls.THREE_D_MODEL2.get(),
        _controls.THREE_D_MODEL3.get(),
        _controls.THREE_D_MODEL4.get(),
        _controls.THREE_D_MODEL5.get(),
        _controls.THREE_D_MODEL6.get(),
    };
    for (int index = 0; index < kClassButtonCount; ++index) {
        setupClassButton(index, *selButtons[index], *views[index]);
    }
    placeClassButtons();
    _controls.BTN_SEL1->setOnLayoutRefreshed([this]() { placeClassButtons(); });

    setButtonColors(*_controls.BTN_BACK);

    _controls.BTN_BACK->setOnClick([this]() {
        _charGen.cancel();
    });
    followKeyboard(*_gui, {"BTN_BACK"});
}

void ClassSelection::setupClassButton(int index, Button &selButton, Control &view) {
    setButtonColors(selButton);
    // A class's button pulses its hilight frame.
    selButton.setHilightPulsing(true, false);

    selButton.setOnClick([this, index]() {
        _selectedButton = index;
        _charGen.setCharacter(_classButtons[index].character);
        _charGen.openQuickOrCustom();
    });
    selButton.setOnSelectionChanged([this, index](bool selected) {
        onClassButtonSelectionChanged(index, selected);
    });

    _classButtons[index].control = &selButton;
    _classButtons[index].view = &view;
}

// The first button and its 3D view are laid out at the enlarged size and the
// second at the default one. Each keeps its laid-out centre at the default
// size, the selected button and its view growing to the enlarged one. Every
// view draws its scene at the enlarged size, whatever its size, and its
// camera fits the view's shape.
void ClassSelection::placeClassButtons() {
    _enlargedButtonSize = {_controls.BTN_SEL1->extent().width, _controls.BTN_SEL1->extent().height};
    _defaultButtonSize = {_controls.BTN_SEL2->extent().width, _controls.BTN_SEL2->extent().height};
    _enlargedViewSize = {_controls.THREE_D_MODEL1->extent().width, _controls.THREE_D_MODEL1->extent().height};
    _defaultViewSize = {_controls.THREE_D_MODEL2->extent().width, _controls.THREE_D_MODEL2->extent().height};
    for (int index = 0; index < kClassButtonCount; ++index) {
        ClassButton &classButton = _classButtons[index];
        classButton.control->extent().getCenter(classButton.center.x, classButton.center.y);
        classButton.view->extent().getCenter(classButton.viewCenter.x, classButton.viewCenter.y);
        classButton.view->setSceneRenderSize(_enlargedViewSize);
        sizeClassButton(index);
    }
}

void ClassSelection::setupClassButtons() {
    static constexpr std::array<Gender, kClassButtonCount> genders {
        Gender::Male, Gender::Male, Gender::Male, Gender::Female, Gender::Female, Gender::Female};
    std::array<ClassType, kClassButtonCount> classes;
    if (_game.isTSL()) {
        classes = {ClassType::JediConsular, ClassType::JediSentinel, ClassType::JediGuardian,
                   ClassType::JediGuardian, ClassType::JediSentinel, ClassType::JediConsular};
    } else {
        classes = {ClassType::Scoundrel, ClassType::Scout, ClassType::Soldier,
                   ClassType::Soldier, ClassType::Scout, ClassType::Scoundrel};
    }

    // Each button draws its portrait from what is left of its gender's
    // portraits, so the three buttons of a gender never share one. With fewer
    // portraits than buttons the draw starts again from all of them, and a
    // gender without portraits gives its buttons none.
    const std::vector<Portrait> &portraits = _services.game.portraits.portraits();
    const std::map<Gender, std::vector<int>> genderRows {
        {Gender::Male, playerPortraitRows(portraits, Gender::Male, false)},
        {Gender::Female, playerPortraitRows(portraits, Gender::Female, false)}};
    std::map<Gender, std::vector<int>> unusedRows(genderRows);

    for (int index = 0; index < kClassButtonCount; ++index) {
        std::vector<int> &rows = unusedRows[genders[index]];
        if (rows.empty()) {
            rows = genderRows.at(genders[index]);
        }

        Character character;
        character.gender = genders[index];
        if (!rows.empty()) {
            auto pick = rows.begin() + randomInt(0, static_cast<int>(rows.size()) - 1);
            character.portraitId = *pick;
            rows.erase(pick);
            character.appearance = portraitAppearance(portraits[*character.portraitId], classes[index]);
        }
        character.soundSet = playerSoundSet(genders[index], _services.resource.twoDas);
        // A new character starts at its class's first level with its scores;
        // its feats are granted as it is made.
        character.attributes = _services.game.classes.get(classes[index])->defaultAttributes();
        _classButtons[index].character = std::move(character);

        _classButtons[index].idle.restartWait(false);
        loadClassButtonModel(index);
    }
    _selectedButton.reset();
    // The first class button holds the keyboard as the selection starts.
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.BTN_SEL1);
    // The selection opens with the selected button already enlarged.
    for (int index = 0; index < kClassButtonCount; ++index) {
        _classButtons[index].enlargement = _classButtons[index].control->isSelected() ? 1.0f : 0.0f;
        sizeClassButton(index);
    }
}

void ClassSelection::relightChosenClass() {
    if (!_selectedButton) {
        return;
    }
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_classButtons[*_selectedButton].control);
}

void ClassSelection::update(float dt) {
    GameGUI::update(dt);
    for (int index = 0; index < kClassButtonCount; ++index) {
        ClassButton &button = _classButtons[index];
        const float target = button.control && button.control->isSelected() ? 1.0f : 0.0f;
        if (button.enlargement != target) {
            const float step = dt / kClassButtonResizeTime;
            button.enlargement = target > button.enlargement ? glm::min(target, button.enlargement + step)
                                                             : glm::max(target, button.enlargement - step);
            sizeClassButton(index);
        }
        button.idle.update(dt);
    }
}

void ClassSelection::keepCharacter(const Character &character) {
    if (!_selectedButton) {
        return;
    }
    // The button keeps only the portrait, body and voice chosen: the
    // character's scores, skills, feats and name start afresh with the class.
    Character &kept = _classButtons[*_selectedButton].character;
    bool appearanceChanged = character.appearance != kept.appearance;
    kept.portraitId = character.portraitId;
    kept.appearance = character.appearance;
    kept.soundSet = character.soundSet;
    if (appearanceChanged) {
        loadClassButtonModel(*_selectedButton);
    }
}

void ClassSelection::releaseViews() {
    for (int index = 0; index < kClassButtonCount; ++index) {
        _classButtons[index].idle.stop();
        _classButtons[index].creature.reset();
        releaseView(*_classButtons[index].view, classViewSceneName(index));
    }
}

std::string ClassSelection::classViewSceneName(int index) {
    return std::string(kSceneClassSelect) + "." + std::to_string(index);
}

void ClassSelection::loadClassButtonModel(int index) {
    const std::string sceneName(classViewSceneName(index));

    // The class views hang the body from their own light model, the camera
    // from its plain hook. Without the light model the view is not set up.
    auto light = _services.resource.models.get(kClassLightModel);
    if (!light) {
        return;
    }
    _classButtons[index].creature.reset();
    auto &sceneGraph = emptyViewGraph(sceneName);
    const Character &shown = _classButtons[index].character;
    auto character = newPreviewCreature(_game, sceneGraph, shown.appearance, shown.attributes.getEffectiveClass());
    _classButtons[index].creature = character;
    showLightView(
        *_classButtons[index].view, sceneGraph, light,
        [&character](ModelSceneNode &model) { model.attach(kClassLightModel, std::static_pointer_cast<ModelSceneNode>(character->sceneNode())); },
        kClassCameraHook, glm::mat4 {1.0f}, glm::vec3 {0.0f});
    // A full character idles.
    auto &idle = _classButtons[index].idle;
    if (character->modelType() == Creature::ModelType::Character) {
        idle.start(std::static_pointer_cast<ModelSceneNode>(character->sceneNode()));
    } else {
        idle.stop();
    }
}

void ClassSelection::setButtonColors(Control &control) {
    if (_game.isTSL()) {
        return;
    }
    control.setBorderColor(_baseColor);
    control.setHilightColor(_hilightColor);
}

void ClassSelection::sizeClassButton(int index) {
    ClassButton &button = _classButtons[index];

    auto between = [&button](const glm::ivec2 &from, const glm::ivec2 &to) {
        return glm::ivec2(glm::round(glm::mix(glm::vec2(from), glm::vec2(to), button.enlargement)));
    };
    auto sizeAbout = [](Control &control, const glm::ivec2 &center, const glm::ivec2 &size) {
        Control::Extent extent;
        extent.width = size.x;
        extent.height = size.y;
        extent.left = center.x - size.x / 2;
        extent.top = center.y - size.y / 2;
        control.setExtent(extent);
    };
    sizeAbout(*button.control, button.center, between(_defaultButtonSize, _enlargedButtonSize));
    sizeAbout(*button.view, button.viewCenter, between(_defaultViewSize, _enlargedViewSize));
    fitViewCamera(*button.view);
}

void ClassSelection::onClassButtonSelectionChanged(int index, bool selected) {
    // The button that becomes selected names and describes its class.
    if (!selected) {
        return;
    }
    ClassButton &button = _classButtons[index];
    ClassType clazz = button.character.attributes.getEffectiveClass();

    // A gender or class without a string of its own names nothing.
    auto text = [this](const auto &strRefs, const auto &key) {
        auto strRef = strRefs.find(key);
        return strRef != strRefs.end() ? _services.resource.strings.getText(strRef->second) : std::string();
    };
    std::string classText(text(g_genderStrRefs, button.character.gender));
    classText += " " + _services.game.classes.get(clazz)->name();
    _controls.LBL_CLASS->setTextMessage(classText);
    _controls.LBL_DESC->setTextMessage(text(g_classDescStrRefs, clazz));
}

} // namespace game

} // namespace reone
