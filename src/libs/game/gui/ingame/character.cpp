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
#include "reone/game/gui/ingame.h"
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

/** The experience table's amount for a level no experience reaches. */
static constexpr uint32_t kUnreachableExperience = 0xFFFFFFFF;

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

    if (_controls.LBL_GOOD1)
        _lblGood.push_back(_controls.LBL_GOOD1);
    if (_controls.LBL_GOOD2)
        _lblGood.push_back(_controls.LBL_GOOD2);
    if (_controls.LBL_GOOD3)
        _lblGood.push_back(_controls.LBL_GOOD3);
    if (_controls.LBL_GOOD4)
        _lblGood.push_back(_controls.LBL_GOOD4);
    if (_controls.LBL_GOOD5)
        _lblGood.push_back(_controls.LBL_GOOD5);
    if (_controls.LBL_GOOD6)
        _lblGood.push_back(_controls.LBL_GOOD6);
    if (_controls.LBL_GOOD7)
        _lblGood.push_back(_controls.LBL_GOOD7);
    if (_controls.LBL_GOOD8)
        _lblGood.push_back(_controls.LBL_GOOD8);
    if (_controls.LBL_GOOD9)
        _lblGood.push_back(_controls.LBL_GOOD9);
    if (_controls.LBL_GOOD10)
        _lblGood.push_back(_controls.LBL_GOOD10);

    if (_controls.LBL_BAR1)
        _lblBar.push_back(_controls.LBL_BAR1);
    if (_controls.LBL_BAR2)
        _lblBar.push_back(_controls.LBL_BAR2);
    if (_controls.LBL_BAR3)
        _lblBar.push_back(_controls.LBL_BAR3);
    if (_controls.LBL_BAR4)
        _lblBar.push_back(_controls.LBL_BAR4);
    if (_controls.LBL_BAR5)
        _lblBar.push_back(_controls.LBL_BAR5);
    if (_controls.LBL_BAR6)
        _lblBar.push_back(_controls.LBL_BAR6);

    // The alignment meter's light and dark labels are outlined in black.
    _controls.LBL_LIGHT->setTextOutlined(true);
    _controls.LBL_DARK->setTextOutlined(true);

    if (_game.isTSL()) {
        _controls.BTN_CHANGE1 = _inGameMenu.getBtnChange2();
        _controls.BTN_CHANGE2 = _inGameMenu.getBtnChange3();
    }

    turnK1PartyArrowRight();
    if (_controls.BTN_3DCHAR) {
        _controls.BTN_3DCHAR->setOnSelectionChanged([this](bool selected) { _turnButtonHovered = selected; });
    }
    // The alignment meter shows the character's alignment; it is not moved.
    _controls.SLD_ALIGN->setDisabled(true);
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
        // _controls.btnCharLeft->setVisible(false);
        // _controls.btnCharRight->setVisible(false);

        for (auto &control : _lblGood) {
            control->setVisible(false);
        }

        _controls.LBL_MORE->setVisible(false);
        // A portrait hands control to its party member.
        _controls.BTN_CHANGE1->setOnClick([this]() { changeCharacter(1); });
        _controls.BTN_CHANGE2->setOnClick([this]() { changeCharacter(2); });
        // The arrows step through the party: left to the member before the
        // leader, right to the next.
        if (auto left = findControl<Button>("BTN_CHARLEFT")) {
            left->setOnClick([this]() {
                if (stepMenuCharacter(-1)) {
                    refreshControls();
                }
            });
        }
        if (auto right = findControl<Button>("BTN_CHARRIGHT")) {
            right->setOnClick([this]() {
                if (stepMenuCharacter(1)) {
                    refreshControls();
                }
            });
        }
        _controls.BTN_SCRIPTS->setOnClick([this]() {
            openScriptSelectPanel();
        });
        loadScriptSelectPanel();
    }
}

bool CharacterMenu::handle(const input::Event &event) {
    // KotOR's sheet takes the party key: control goes to the next member
    // standing, whom the sheet then shows. TSL's takes none.
    if (!modalPanelOpen() && !_game.isTSL() && isPartyKey(event)) {
        if (changeMenuCharacterOnPartyKey()) {
            refreshControls();
        }
        return true;
    }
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

void CharacterMenu::update(float dt) {
    std::shared_ptr<Creature> leader(_game.party().getLeader());
    _controls.BTN_LEVELUP->setVisible(leader->isLevelUpPending());
    _controls.BTN_AUTO->setVisible(leader->isLevelUpPending());
    GameGUI::update(dt);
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

// The panel opens for the leader with its current style marked and focused,
// and asks for its tutorial window. With no row for the style, the row
// focused before stays focused.
void CharacterMenu::openScriptSelectPanel() {
    auto leader = _game.party().getLeader();
    _scriptSubject = leader->id();
    auto &list = *_scriptSelectControls.LST_AIState;
    for (size_t row = 0; row < _scriptRows.size(); ++row) {
        const bool current = _scriptRows[row].style == leader->aiStyle();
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

// Each value is coloured as raised, plain or lowered.
void CharacterMenu::refreshControls() {
    std::shared_ptr<Creature> partyLeader(_game.party().getLeader());
    const Creature &leader = *partyLeader;
    const CreatureAttributes &attributes = leader.attributes();
    // The meter's value grows downwards, so the light side sits at the top.
    _controls.SLD_ALIGN->setValue(kMaxGoodEvil - leader.goodEvil());

    // KotOR names the character, and with two classes puts the newer first.
    // Each class shows its level.
    if (!_game.isTSL()) {
        _controls.LBL_NAME->setTextMessage(leader.name());
        const int first = attributes.getClassByPosition(2) == ClassType::Invalid ? 1 : 2;
        const int second = first == 1 ? 2 : 1;
        auto describeLevel = [&attributes](int position) {
            return attributes.getClassByPosition(position) != ClassType::Invalid
                       ? std::to_string(attributes.getLevelByPosition(position))
                       : std::string();
        };
        _controls.LBL_CLASS1->setTextMessage(describeClass(attributes.getClassByPosition(first)));
        _controls.LBL_CLASS2->setTextMessage(describeClass(attributes.getClassByPosition(second)));
        _controls.LBL_LEVEL1->setTextMessage(describeLevel(first));
        _controls.LBL_LEVEL2->setTextMessage(describeLevel(second));
    }

    refreshPools(leader);
    refreshAbilities(leader);
    refreshSavingThrows(leader);
    refreshExperience(leader);

    if (_game.isTSL()) {
        refreshForceMastery(leader);
    } else {
        refreshEffectIcons(leader);
    }
    refreshPortraits();
    refresh3D();
}

void CharacterMenu::refreshPools(const Creature &leader) {
    const bool tsl = _game.isTSL();
    _controls.LBL_VITALITY_STAT->setTextMessage(str(boost::format("%d/%d") % leader.currentHitPoints() % leader.maxHitPoints()));
    _controls.LBL_VITALITY_STAT->setTextColor(
        bonusPenaltyColor(tsl, leader.currentHitPoints() - leader.currentHitPointsWithoutTemporary()));

    // KotOR colours Defense by its effects; TSL keeps the plain colour.
    _controls.LBL_DEFENSE_STAT->setTextMessage(std::to_string(leader.getDefense()));
    _controls.LBL_DEFENSE_STAT->setTextColor(
        tsl ? kTSLColorNewText : bonusPenaltyColor(tsl, leader.getArmorClassEffectTotal()));

    // Force points show for a Force-using last class, temporary points
    // included and coloured; TSL shows none without a maximum.
    const bool forceUser = isForceUsingClass(leader.attributes().getEffectiveClass(), tsl);
    _controls.LBL_FORCE->setVisible(forceUser);
    _controls.LBL_FORCE_STAT->setVisible(forceUser);
    if (forceUser) {
        const int temporary = leader.currentForce() - leader.currentForceWithoutTemporary();
        const int maximum = leader.maxForcePoints();
        const int shown = tsl && maximum <= 0 ? 0 : leader.currentForce();
        _controls.LBL_FORCE_STAT->setTextMessage(str(boost::format("%d/%d") % shown % maximum));
        _controls.LBL_FORCE_STAT->setTextColor(bonusPenaltyColor(tsl, temporary));
    }
}

// A score and its modifier are coloured by what effects add to the score;
// the Dexterity modifier is the one armour caps, and with nothing added it
// is coloured by what armour takes away.
void CharacterMenu::refreshAbilities(const Creature &leader) {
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
        const int effective = leader.getEffectiveAbilityScore(labels.ability);
        const int change = effective - leader.attributes().getAbilityScore(labels.ability);
        const bool dexterity = labels.ability == Ability::Dexterity;
        const int modifier = dexterity ? leader.getDexterityModifier(true) : leader.getEffectiveAbilityModifier(labels.ability);
        labels.score->setTextMessage(std::to_string(effective));
        labels.score->setTextColor(bonusPenaltyColor(tsl, change));
        labels.modifier->setTextMessage(describeAbilityModifier(modifier));
        const int modifierChange = dexterity && change == 0
                                       ? modifier - leader.getDexterityModifier(false)
                                       : change;
        labels.modifier->setTextColor(bonusPenaltyColor(tsl, modifierChange));
    }
}

void CharacterMenu::refreshSavingThrows(const Creature &leader) {
    const std::array<std::pair<SavingThrow, std::shared_ptr<Label>>, 3> saves {{
        {SavingThrow::Fortitude, _controls.LBL_FORTITUDE_STAT},
        {SavingThrow::Reflex, _controls.LBL_REFLEX_STAT},
        {SavingThrow::Will, _controls.LBL_WILL_STAT},
    }};
    for (const auto &[save, label] : saves) {
        const auto breakdown = leader.getSavingThrowBreakdown(save);
        label->setTextMessage(std::to_string(breakdown.total()));
        label->setTextColor(bonusPenaltyColor(_game.isTSL(), breakdown.modifier));
    }
}

// The experience table's amount at the leader's level prints signed; it is
// hidden when the table holds the unreachable amount there.
void CharacterMenu::refreshExperience(const Creature &leader) {
    _controls.LBL_EXPERIENCE_STAT->setTextMessage(std::to_string(leader.xp()));
    const auto needed = leader.getNeededXP();
    if (needed) {
        _controls.LBL_NEEDED_XP->setTextMessage(std::to_string(static_cast<int>(*needed)));
    }
    const bool neededShown = needed && *needed != kUnreachableExperience;
    _controls.LBL_NEEDED_XP->setVisible(neededShown);
    _controls.LBL_NEXT_LEVEL->setVisible(neededShown);
}

// KotOR shows the first effect icons the slots hold, and marks more.
void CharacterMenu::refreshEffectIcons(const Creature &leader) {
    const auto icons = leader.effectIcons();
    for (size_t i = 0; i < _lblGood.size(); ++i) {
        _lblGood[i]->setVisible(i < icons.size());
        if (i < icons.size()) {
            _lblGood[i]->setBorderFill(icons[i].iconResRef);
        }
    }
    _controls.LBL_MORE->setVisible(icons.size() > _lblGood.size());
}

// The Force mastery line describes the leader's Pure Good or Pure Evil powers
// for its last class.
void CharacterMenu::refreshForceMastery(const Creature &leader) {
    const auto &classLevels = leader.attributes().classLevels();
    const bool pureGood = leader.hasEffect(EffectType::PureGoodPowers);
    const bool pureEvil = !pureGood && leader.hasEffect(EffectType::PureEvilPowers);
    std::optional<int> strRef;
    if ((pureGood || pureEvil) && !classLevels.empty()) {
        strRef = forceMasteryStrRef(classLevels.back().first->type(), pureGood);
    }
    _controls.LBL_FORCEMASTERY->setVisible(strRef.has_value());
    if (strRef) {
        _controls.LBL_FORCEMASTERY->setTextMessage(_services.resource.strings.getText(*strRef));
    }
}

std::string CharacterMenu::describeClass(ClassType clazz) const {
    if (clazz == ClassType::Invalid)
        return "";

    return _services.game.classes.get(clazz)->name();
}

void CharacterMenu::changeCharacter(int member) {
    if (changeMenuCharacterByPortrait(member)) {
        refreshControls();
    }
}

void CharacterMenu::refreshPortraits() {
    if (_game.isTSL())
        return;

    Party &party = _game.party();
    std::shared_ptr<Creature> partyMember1(party.getMember(1));
    std::shared_ptr<Creature> partyMember2(party.getMember(2));

    _controls.BTN_CHANGE1->setBorderFill(partyMember1 ? partyMember1->portraitResRefForGoodEvil() : std::string());
    _controls.BTN_CHANGE1->setHilightFill(partyMember1 ? partyMember1->portraitResRefForGoodEvil() : std::string());

    _controls.BTN_CHANGE2->setBorderFill(partyMember2 ? partyMember2->portraitResRefForGoodEvil() : std::string());
    _controls.BTN_CHANGE2->setHilightFill(partyMember2 ? partyMember2->portraitResRefForGoodEvil() : std::string());
}

void CharacterMenu::open() {
    if (!std::exchange(_levelUpOpened, false)) {
        _shownCreature.reset();
    }
    _heldTurn.reset();
    refreshControls();
}

void CharacterMenu::refresh3D() {
    std::shared_ptr<Creature> leader(_game.party().getLeader());
    if (!leader || (_shownCreature && _shownLeader.lock() == leader && _shownGoodEvil == leader->goodEvil())) {
        return;
    }
    auto &sceneGraph = newViewGraph(kSceneCharacter);
    _shownCreature = newShownCreature(sceneGraph, *leader);
    _shownLeader = leader;
    _shownGoodEvil = leader->goodEvil();
    showCreatureView(*_controls.LBL_3DCHAR, sceneGraph, *_shownCreature, leader->goodEvil(), leader->tag(), true);
}

void CharacterMenu::turnShownCreature(int way, float degrees) {
    if (_shownCreature) {
        _shownCreature->setFacing(_shownCreature->getFacing() + way * glm::radians(degrees));
    }
}

} // namespace game

} // namespace reone
