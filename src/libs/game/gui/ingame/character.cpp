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

#include "reone/game/gui/ingame/character.h"

#include <array>
#include <optional>
#include <utility>

#include "reone/game/combattables.h"
#include "reone/game/d20/classes.h"
#include "reone/game/di/services.h"
#include "reone/game/forcerules.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/guis.h"
#include "reone/resource/di/services.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

// The tutorial window (tutorial.2da row) the AI script panel asks for.
static constexpr int kScriptSelectTutorial = 10;
// The question before an automatic level-up: from level <CUSTOM0> to <CUSTOM1>.
static constexpr int kAutoLevelUpConfirmStrRef = 36811;

// A mouse button going down on the 3D view's button turns the character a
// step, the left button one way and the right the other, and the button
// held goes on turning it smoothly, as far each tenth of a second.
static constexpr float kTurnStepDegrees = 10.0f;
static constexpr float kTurnStepSeconds = 0.1f;
static constexpr float kTurnDegreesPerSecond = kTurnStepDegrees / kTurnStepSeconds;

// The Force mastery lines, one per group of Jedi and Sith classes, for Pure
// Good and for Pure Evil powers.
static constexpr int kStrRefGuardianPureGood = 114161;
static constexpr int kStrRefSentinelPureGood = 114162;
static constexpr int kStrRefConsularPureGood = 114163;
static constexpr int kStrRefGuardianPureEvil = 114164;
static constexpr int kStrRefSentinelPureEvil = 114165;
static constexpr int kStrRefConsularPureEvil = 114166;

// The Force mastery line of a class: guardians, weapon masters and
// marauders share one, consulars, Jedi masters and Sith lords another, and
// sentinels, watchmen and assassins a third. Other classes have none.
static std::optional<int> forceMasteryStrRef(ClassType clazz, bool pureGood) {
    switch (clazz) {
    case ClassType::JediGuardian:
    case ClassType::JediWeaponMaster:
    case ClassType::SithMarauder:
        return pureGood ? kStrRefGuardianPureGood : kStrRefGuardianPureEvil;
    case ClassType::JediConsular:
    case ClassType::JediMaster:
    case ClassType::SithLord:
        return pureGood ? kStrRefConsularPureGood : kStrRefConsularPureEvil;
    case ClassType::JediSentinel:
    case ClassType::JediWatchman:
    case ClassType::SithAssassin:
        return pureGood ? kStrRefSentinelPureGood : kStrRefSentinelPureEvil;
    default:
        return std::nullopt;
    }
}

void CharacterMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    // KotOR's effect icon slots, those the layout has. The layout makes them
    // buttons, but they only show an icon: the pointer reaches the 3D view
    // behind them.
    for (const auto &label : {_controls.LBL_GOOD1, _controls.LBL_GOOD2, _controls.LBL_GOOD3, _controls.LBL_GOOD4,
                              _controls.LBL_GOOD5, _controls.LBL_GOOD6, _controls.LBL_GOOD7, _controls.LBL_GOOD8,
                              _controls.LBL_GOOD9, _controls.LBL_GOOD10}) {
        if (label) {
            label->setSelectable(false);
            _lblGood.push_back(label);
        }
    }

    // The alignment meter's light and dark labels are outlined in black.
    _controls.LBL_LIGHT->setTextOutlined(true);
    _controls.LBL_DARK->setTextOutlined(true);

    turnK1PartyArrowRight();
    if (_controls.BTN_3DCHAR) {
        _controls.BTN_3DCHAR->setOnSelectionChanged([this](bool selected) { _turnButtonHovered = selected; });
    }
    // The alignment slider only shows the character's alignment: it takes no
    // pointer, press or key.
    _controls.SLD_ALIGN->setSelectable(false);
    if (_game.isTSL()) {
        followKeyboard(*_gui, {"BTN_3DCHAR", "BTN_AUTO", "BTN_LEVELUP", "BTN_EXIT"});
    } else {
        followKeyboard(*_gui, {"BTN_3DCHAR", "BTN_CHARLEFT", "BTN_CHARRIGHT", "BTN_AUTO", "BTN_LEVELUP", "BTN_CHANGE1",
                               "BTN_CHANGE2", "BTN_EXIT", "BTN_SCRIPTS"});
    }

    // The level-up buttons' texts pulse until the pointer first leaves them.
    _controls.BTN_AUTO->setTextPulsing(true);
    _controls.BTN_LEVELUP->setTextPulsing(true);
    _controls.BTN_EXIT->setOnClick([this]() {
        _game.openInGame();
    });
    _controls.BTN_LEVELUP->setOnClick([this]() {
        _levelUpOpened = _game.openLevelUp();
    });
    _controls.BTN_AUTO->setOnClick([this]() {
        confirmAutoLevelUp();
    });

    if (!_game.isTSL()) {
        for (auto &control : _lblGood) {
            control->setVisible(false);
        }

        _controls.LBL_MORE->setVisible(false);
        // While the roster is browsed, the sheet's portrait buttons sound
        // whether or not they show another companion.
        bindMenuPortraits(
            _rosterBrowse, *_controls.BTN_CHANGE1, *_controls.BTN_CHANGE2, optionalControl(_controls.BTN_CHARLEFT),
            optionalControl(_controls.BTN_CHARRIGHT),
            [this](int button) {
                const bool browsed = _game.party().isRosterBrowsed();
                if (changeMenuCharacterByButton(_rosterBrowse, button)) {
                    if (browsed) {
                        playEnterSound();
                    }
                    refreshControls();
                }
            },
            [this]() { refreshControls(); });
        _controls.BTN_SCRIPTS->setOnClick([this]() {
            openScriptSelectPanel();
        });
        loadScriptSelectPanel();
    }
}

bool CharacterMenu::handle(const input::Event &event) {
    if (!modalPanelOpen()) {
        const bool press = event.type == input::EventType::MouseButtonDown;
        if ((press || event.type == input::EventType::MouseButtonUp) &&
            (event.button.button == input::MouseButton::Left || event.button.button == input::MouseButton::Right)) {
            const int way = event.button.button == input::MouseButton::Left ? -1 : 1;
            // The left button pressed ends a turn the right button holds;
            // on the view's button it turns the character its own way.
            if (press && way == -1 && _heldTurn == 1) {
                _heldTurn.reset();
            }
            if (press && _turnButtonHovered && !_heldTurn) {
                _heldTurn = way;
                turnShownCreature(way, kTurnStepDegrees);
            } else if (!press && _heldTurn == way) {
                _heldTurn.reset();
            }
        }
        if (isPartyKey(event)) {
            if (changeMenuCharacterOnKey(_rosterBrowse)) {
                refreshControls();
            }
            return true;
        }
        // Return opens the controlled character's level-up when the sheet
        // offers it, with a click, and still goes to the sheet, but for a
        // controller's South, which the sheet would take for the button's.
        if (event.type == input::EventType::KeyDown && !event.key.repeat &&
            (event.key.code == input::KeyCode::Return || event.key.code == input::KeyCode::KeypadEnter) &&
            levelUpOffered()) {
            playClickSound();
            _levelUpOpened = _game.openLevelUp();
            if (event.key.gamepadKey != input::KeyCode::Unknown) {
                return true;
            }
        }
    } else if (event.type == input::EventType::KeyDown &&
               (event.key.code == input::KeyCode::Return || event.key.code == input::KeyCode::KeypadEnter)) {
        // On the AI script panel Return takes the selected row's style, with a
        // click.
        if (!event.key.repeat) {
            playClickSound();
            const int row = _scriptSelectControls.LST_AIState->selectedItemIndex();
            if (row >= 0) {
                selectScript(row);
            }
        }
        return true;
    }
    return GameGUI::handle(event);
}

void CharacterMenu::onClick(const std::string &control) {
    if (modalPanelOpen() && control == _scriptSelectControls.LST_AIState->tag()) {
        playCheckBoxSound();
        return;
    }
    GameGUI::onClick(control);
}

// The sheet offers the leader's level-up, not a browsed companion's.
bool CharacterMenu::levelUpOffered() const {
    auto leader = _game.party().getLeader();
    return _rosterBrowse.shown() == RosterBrowse::kPlayer && leader && leader->isLevelUpPending();
}

void CharacterMenu::update(float dt) {
    const bool levelUp = levelUpOffered();
    _controls.BTN_LEVELUP->setVisible(levelUp);
    _controls.BTN_AUTO->setVisible(levelUp);
    // Objects still run their actions under the menu, so the values are read
    // afresh every frame. A browsed companion that has gone gives way to the
    // leader, and the portrait buttons follow.
    const int browsed = _rosterBrowse.shown();
    refreshValues();
    if (_rosterBrowse.shown() != browsed) {
        refreshPortraits();
    }
    GameGUI::update(dt);
    // A message box takes the button's release, so it ends the turn held.
    if (_game.isMessageBoxUp()) {
        _heldTurn.reset();
    }
    if (_heldTurn) {
        turnShownCreature(*_heldTurn, kTurnDegreesPerSecond * dt);
    }
}

void CharacterMenu::clearSelection() {
    _heldTurn.reset();
    GameGUI::clearSelection();
}

void CharacterMenu::loadScriptSelectPanel() {
    _scriptSelectGUI = _services.gui.guis.get(guiResRef("scriptselect"), [this](IGUI &gui) { preload(gui); });
    if (!_scriptSelectGUI) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef("scriptselect"));
    }
    auto find = [this](const std::string &tag) { return _scriptSelectGUI->findControl(tag); };
    auto &controls = _scriptSelectControls;
    controls.BTN_Accept = std::static_pointer_cast<Button>(find("BTN_Accept"));
    controls.BTN_Back = std::static_pointer_cast<Button>(find("BTN_Back"));
    controls.LBL_TITLE = std::static_pointer_cast<Label>(find("LBL_TITLE"));
    controls.LB_DESC = std::static_pointer_cast<ListBox>(find("LB_DESC"));
    controls.LST_AIState = std::static_pointer_cast<ListBox>(find("LST_AIState"));

    // One row per aiscripts row, named by its string, in table order.
    _scriptRows.clear();
    auto &list = *controls.LST_AIState;
    list.clearItems();
    const auto &rows = _game.party().aiScripts();
    for (int row = 0; row < static_cast<int>(rows.size()); ++row) {
        ScriptRow script;
        script.style = static_cast<NPCAIStyle>(rows[row].state);
        script.nameStrRef = rows[row].nameStrRef;
        script.descriptionStrRef = rows[row].descriptionStrRef;
        ListBox::Item item;
        item.tag = std::to_string(row);
        item.text = _services.resource.strings.getText(script.nameStrRef);
        item.on = false;
        list.addItem(std::move(item));
        _scriptRows.push_back(script);
    }

    // A click selects a row, which describes itself; a double click or
    // Return takes that row's style at once, and Accept the selected row's.
    list.setSelectionMode(ListBox::SelectionMode::OnClick);
    list.setOnSelectedItemChanged([this](int row) {
        showScriptDescription(row);
    });
    list.setOnItemDoubleClick([this](const std::string &tag) {
        selectScript(std::stoi(tag));
    });
    controls.BTN_Accept->setOnClick([this]() {
        selectScript(_scriptSelectControls.LST_AIState->selectedItemIndex());
    });
    controls.BTN_Back->setOnClick([this]() {
        closeModalPanel();
    });
    // The list holds the keyboard; the buttons never take it.
    followKeyboard(*_scriptSelectGUI, {"BTN_Back", "BTN_Accept"});
    _scriptSelectGUI->setEventListener(*this);
    _scriptSelectGUI->setActiveControl(list);
}

// The panel opens for the character the sheet shows, a browsed companion
// included, with its current style marked and focused, and asks for its
// tutorial window. With no row for the style, the row focused before stays
// focused.
void CharacterMenu::openScriptSelectPanel() {
    auto character = menuCharacter(_rosterBrowse);
    _scriptSubject = character->id();
    auto &list = *_scriptSelectControls.LST_AIState;
    for (size_t row = 0; row < _scriptRows.size(); ++row) {
        const bool current = _scriptRows[row].style == character->aiStyle();
        list.setItemOn(static_cast<int>(row), current);
        if (current) {
            list.setSelectedItemIndex(static_cast<int>(row));
        }
    }
    // The row selected describes itself, though the selection did not change.
    showScriptDescription(list.selectedItemIndex());
    // The modal panel takes the mouse, so no turn is left held behind it.
    _heldTurn.reset();
    openModalPanel(_scriptSelectGUI);
    _game.requestTutorialWindow(kScriptSelectTutorial);
}

// The chosen row's style becomes the creature's own AI style, and the panel
// closes.
void CharacterMenu::selectScript(int row) {
    auto subject = _game.getObjectById<Creature>(_scriptSubject);
    if (subject && row >= 0 && row < static_cast<int>(_scriptRows.size())) {
        subject->setAIStyle(_scriptRows[static_cast<size_t>(row)].style);
    }
    closeModalPanel();
}

void CharacterMenu::showScriptDescription(int row) {
    _scriptSelectControls.LB_DESC->clearItems();
    if (row < 0 || row >= static_cast<int>(_scriptRows.size())) {
        return;
    }
    _scriptSelectControls.LB_DESC->addTextLinesAsItems(
        _services.resource.strings.getText(_scriptRows[static_cast<size_t>(row)].descriptionStrRef));
}

static std::string describeAbilityModifier(int value) {
    return value > 0 ? "+" + std::to_string(value) : std::to_string(value);
}

void CharacterMenu::confirmAutoLevelUp() {
    std::shared_ptr<Creature> leader(_game.party().getLeader());
    if (!leader || !leader->isLevelUpPending()) {
        return;
    }
    const std::string text(_game.getInterfaceText(
        kAutoLevelUpConfirmStrRef,
        {{0, std::to_string(leader->attributes().getAggregateLevel())},
         {1, std::to_string(leader->levelReachedByExperience())}}));
    _game.showConfirmPopup(text, [this]() {
        // The new level is not shown over the leader.
        _game.party().getLeader()->autoLevelUp(false);
        refreshControls();
    });
}

void CharacterMenu::refreshControls() {
    refreshValues();
    refreshPortraits();
}

// Each value is coloured as raised, plain or lowered.
void CharacterMenu::refreshValues() {
    std::shared_ptr<Creature> shown(menuCharacter(_rosterBrowse));
    const Creature &character = *shown;
    const CreatureAttributes &attributes = character.attributes();
    // The meter's value grows downwards, so the light side sits at the top.
    _controls.SLD_ALIGN->setValue(kMaxGoodEvil - character.goodEvil());

    // KotOR names the character, and with two classes puts the newer first.
    // Each class shows its level.
    if (!_game.isTSL()) {
        showText(*_controls.LBL_NAME, character.name());
        const int first = attributes.getClassByPosition(2) == ClassType::Invalid ? 1 : 2;
        const int second = first == 1 ? 2 : 1;
        auto describeLevel = [&attributes](int position) {
            return attributes.getClassByPosition(position) != ClassType::Invalid
                       ? std::to_string(attributes.getLevelByPosition(position))
                       : std::string();
        };
        showText(*_controls.LBL_CLASS1, describeClass(attributes.getClassByPosition(first)));
        showText(*_controls.LBL_CLASS2, describeClass(attributes.getClassByPosition(second)));
        showText(*_controls.LBL_LEVEL1, describeLevel(first));
        showText(*_controls.LBL_LEVEL2, describeLevel(second));
    }

    refreshPools(character);
    refreshAbilities(character);
    refreshSavingThrows(character);
    refreshExperience(character);

    if (_game.isTSL()) {
        refreshForceMastery(character);
    } else {
        refreshEffectIcons(character);
    }
    refresh3D();
}

void CharacterMenu::refreshPools(const Creature &character) {
    const bool tsl = _game.isTSL();
    showText(*_controls.LBL_VITALITY_STAT, str(boost::format("%d/%d") % character.currentHitPoints() % character.maxHitPoints()));
    _controls.LBL_VITALITY_STAT->setTextColor(
        bonusPenaltyColor(tsl, character.currentHitPoints() - character.currentHitPointsWithoutTemporary()));

    // KotOR colours Defense by its effects; TSL keeps the plain colour.
    showText(*_controls.LBL_DEFENSE_STAT, std::to_string(character.getDefense()));
    _controls.LBL_DEFENSE_STAT->setTextColor(
        tsl ? kTSLColorNewText : bonusPenaltyColor(tsl, character.getArmorClassEffectTotal()));

    // Force points show for a Force-using last class, temporary points
    // included and coloured; TSL shows none without a maximum.
    const bool forceUser = isForceUsingClass(character.attributes().getEffectiveClass(), tsl);
    _controls.LBL_FORCE->setVisible(forceUser);
    _controls.LBL_FORCE_STAT->setVisible(forceUser);
    if (forceUser) {
        const int temporary = character.currentForce() - character.currentForceWithoutTemporary();
        const int maximum = character.maxForcePoints();
        const int shown = tsl && maximum <= 0 ? 0 : character.currentForce();
        showText(*_controls.LBL_FORCE_STAT, str(boost::format("%d/%d") % shown % maximum));
        _controls.LBL_FORCE_STAT->setTextColor(bonusPenaltyColor(tsl, temporary));
    }
}

// A score and its modifier are coloured by what effects add to the score;
// the Dexterity modifier is the one armour caps, and with nothing added it
// is coloured by what armour takes away.
void CharacterMenu::refreshAbilities(const Creature &character) {
    struct AbilityLabels {
        Ability ability;
        std::shared_ptr<Label> score;
        std::shared_ptr<Label> modifier;
    };
    const std::array<AbilityLabels, 6> abilities {{
        {Ability::Strength, _controls.LBL_STR, _controls.LBL_STR_MOD},
        {Ability::Dexterity, _controls.LBL_DEX, _controls.LBL_DEX_MOD},
        {Ability::Constitution, _controls.LBL_CON, _controls.LBL_CON_MOD},
        {Ability::Intelligence, _controls.LBL_INT, _controls.LBL_INT_MOD},
        {Ability::Wisdom, _controls.LBL_WIS, _controls.LBL_WIS_MOD},
        {Ability::Charisma, _controls.LBL_CHA, _controls.LBL_CHA_MOD},
    }};
    const bool tsl = _game.isTSL();
    for (const auto &labels : abilities) {
        const int effective = character.getEffectiveAbilityScore(labels.ability);
        const int change = effective - character.attributes().getAbilityScore(labels.ability);
        const bool dexterity = labels.ability == Ability::Dexterity;
        const int modifier = dexterity ? character.getDexterityModifier(true) : character.getEffectiveAbilityModifier(labels.ability);
        showText(*labels.score, std::to_string(effective));
        labels.score->setTextColor(bonusPenaltyColor(tsl, change));
        showText(*labels.modifier, describeAbilityModifier(modifier));
        const int modifierChange = dexterity && change == 0
                                       ? modifier - character.getDexterityModifier(false)
                                       : change;
        labels.modifier->setTextColor(bonusPenaltyColor(tsl, modifierChange));
    }
}

void CharacterMenu::refreshSavingThrows(const Creature &character) {
    const std::array<std::pair<SavingThrow, std::shared_ptr<Label>>, 3> saves {{
        {SavingThrow::Fortitude, _controls.LBL_FORTITUDE_STAT},
        {SavingThrow::Reflex, _controls.LBL_REFLEX_STAT},
        {SavingThrow::Will, _controls.LBL_WILL_STAT},
    }};
    for (const auto &[save, label] : saves) {
        const auto breakdown = character.getSavingThrowBreakdown(save);
        showText(*label, std::to_string(breakdown.total()));
        label->setTextColor(bonusPenaltyColor(_game.isTSL(), breakdown.modifier));
    }
}

// The experience table's amount at the character's level prints signed; it is
// hidden when the table holds the unreachable amount there.
void CharacterMenu::refreshExperience(const Creature &character) {
    showText(*_controls.LBL_EXPERIENCE_STAT, std::to_string(character.xp()));
    const auto needed = character.getNeededXP();
    if (needed) {
        showText(*_controls.LBL_NEEDED_XP, std::to_string(static_cast<int>(*needed)));
    }
    const bool neededShown = needed && *needed != Creature::kUnreachableExperience;
    _controls.LBL_NEEDED_XP->setVisible(neededShown);
    _controls.LBL_NEXT_LEVEL->setVisible(neededShown);
}

// KotOR shows the first effect icons the slots hold, and marks more.
void CharacterMenu::refreshEffectIcons(const Creature &character) {
    const auto icons = character.effectIcons();
    for (size_t i = 0; i < _lblGood.size(); ++i) {
        _lblGood[i]->setVisible(i < icons.size());
        if (i < icons.size()) {
            _lblGood[i]->setBorderFill(icons[i].iconResRef);
        }
    }
    _controls.LBL_MORE->setVisible(icons.size() > _lblGood.size());
}

// The Force mastery line describes the Pure Good or Pure Evil powers of the
// player character, who alone gains by them, for its last class.
void CharacterMenu::refreshForceMastery(const Creature &leader) {
    const auto &classLevels = leader.attributes().classLevels();
    const bool pureGood = leader.hasEffect(EffectType::PureGoodPowers);
    const bool pureEvil = !pureGood && leader.hasEffect(EffectType::PureEvilPowers);
    std::optional<int> strRef;
    if (leader.isPC() && (pureGood || pureEvil) && !classLevels.empty()) {
        strRef = forceMasteryStrRef(classLevels.back().first->type(), pureGood);
    }
    _controls.LBL_FORCEMASTERY->setVisible(strRef.has_value());
    if (strRef) {
        showText(*_controls.LBL_FORCEMASTERY, _services.resource.strings.getText(*strRef));
    }
}

std::string CharacterMenu::describeClass(ClassType clazz) const {
    if (clazz == ClassType::Invalid)
        return "";

    return _services.game.classes.get(clazz)->name();
}

void CharacterMenu::refreshPortraits() {
    if (!_game.isTSL()) {
        showMenuPortraits(_rosterBrowse, *_controls.BTN_CHANGE1, *_controls.BTN_CHANGE2,
                          optionalControl(_controls.BTN_CHARLEFT), optionalControl(_controls.BTN_CHARRIGHT));
    }
}

void CharacterMenu::open() {
    _rosterBrowse.reset();
    if (!std::exchange(_levelUpOpened, false)) {
        _shownCreature.reset();
    }
    _heldTurn.reset();
    refreshControls();
}

void CharacterMenu::refresh3D() {
    std::shared_ptr<Creature> character(menuCharacter(_rosterBrowse));
    if (!character || (_shownCreature && _shownCharacter.lock() == character && _shownGoodEvil == character->goodEvil())) {
        return;
    }
    auto &sceneGraph = emptyViewGraph(kSceneCharacter);
    _shownCreature = newShownCreature(sceneGraph, *character);
    _shownCharacter = character;
    _shownGoodEvil = character->goodEvil();
    showCreatureView(*_controls.LBL_3DCHAR, sceneGraph, *_shownCreature, character->goodEvil(), character->tag(), true);
}

void CharacterMenu::turnShownCreature(int way, float degrees) {
    if (_shownCreature) {
        _shownCreature->setFacing(_shownCreature->getFacing() + way * glm::radians(degrees));
    }
}

} // namespace game

} // namespace reone
