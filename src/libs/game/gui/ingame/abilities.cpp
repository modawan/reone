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

#include "reone/game/gui/ingame/abilities.h"

#include "reone/game/d20/class.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/skill.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spell.h"
#include "reone/game/d20/spells.h"
#include "reone/game/gui/chargen/iconselection.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/imagebutton.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kStrRefSkillRank = 1579;
static constexpr int kStrRefBonus = 32129;
static constexpr int kStrRefTotalRank = 41904;
static constexpr int kStrRefBaseCost = 37655;
static constexpr int kStrRefCostPerUse = 41905;
static constexpr int kStrRefAdjustment = 47888;
static constexpr int kStrRefDarkSide = 41890;
static constexpr int kStrRefLightSide = 41891;
/** TSL's name and description of a secret power the character has yet to learn. */
static constexpr int kStrRefUnknownPower = 125555;
static constexpr int kStrRefUnknownPowerDescription = 125556;
/** The text of a value a secret power keeps hidden. */
static constexpr char kHiddenValue[] = "--";

// A skill row is 42 high, its icon square 42 across; the list's room left
// only spaces the rows. TSL draws the icon 27 across, 7 in from the
// square's left and top.
static constexpr int kSkillRowHeight = 42;
static constexpr gui::IconInset kTSLSkillIconInset {42.0f, 7.0f, 27.0f};

// The tutorials each view asks for as it opens.
static constexpr int kSkillsViewTutorial = 36;
static constexpr int kFeatsViewTutorial = 37;
static constexpr int kPowersViewTutorial = 38;

/** TSL's icon of a power a player-made character has yet to learn. */
static constexpr char kSecretPowerIcon[] = "ip_secret";

void AbilitiesMenu::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();
    turnK1PartyArrowRight();

    _controls.LBL_RANKVAL->setTextMessage("");
    _controls.LBL_BONUSVAL->setTextMessage("");
    _controls.LBL_TOTALVAL->setTextMessage("");
    _controls.LBL_NAME->setTextMessage("");

    // Every row is a skill's icon row.
    auto &protoItem = static_cast<ImageButton &>(_controls.LB_ABILITY->protoItem());
    _controls.LB_DESC->setProtoMatchContent(true);
    if (_game.isTSL()) {
        fillK2SectionStrip(_controls.LBL_BAR1, _controls.LBL_BAR2);
        _controls.LB_DESC_FEATS->setProtoMatchContent(true);
    }
    useK1ListEntryColors(protoItem);
    // The active row's frames pulse; TSL's icon frame is white.
    protoItem.setHilightPulsing(true, false);
    if (_game.isTSL()) {
        protoItem.setIconFrameHilight(glm::vec3 {1.0f}, true);
    } else {
        protoItem.setIconFrameHilight(std::nullopt, true);
    }
    // A press selects a skill row, as the keys do; the pointer passing over
    // the rows selects none.
    _controls.LB_ABILITY->setSelectionMode(ListBox::SelectionMode::OnClick);

    // The powers and feats views share one chain of icons over the list.
    IconSelectionCallbacks callbacks;
    callbacks.onItemFocus = [this](const std::string &item) {
        if (_view == View::Feats) {
            _featFocus = item;
            showFeat(static_cast<FeatType>(stoi(item)));
        } else if (_view == View::Powers) {
            _powerFocus = item;
            showPower(static_cast<SpellType>(stoi(item)));
        }
    };
    auto &scrollBar = *_controls.LB_ABILITY->scrollBarOrNull();
    _listScrollBarExtent = scrollBar.extent();
    // The chart shows what the character owns.
    _chain = addIconSelectionChain(
        *_gui, _game, _services, "ICONCHAIN_ABILITIES", *_controls.LB_ABILITY, _hilightColor, std::move(callbacks),
        IconChainLook::Owned);
    _chainScrollBarExtent = scrollBar.extent();
    _chain->setVisible(false);
    // The chart takes its cells from the layout's rows before the skill rows
    // take their own height.
    _controls.LB_ABILITY->setItemAuthoredHeight(kSkillRowHeight);
    if (_game.isTSL()) {
        protoItem.setIconInset(kTSLSkillIconInset);
    }

    _controls.BTN_SKILLS->setOnClick([this]() {
        setView(View::Skills);
    });
    _controls.BTN_POWERS->setOnClick([this]() {
        setView(View::Powers);
    });
    _controls.BTN_FEATS->setOnClick([this]() {
        setView(View::Feats);
    });
    _controls.BTN_EXIT->setOnClick([this]() {
        _game.openInGame();
    });
    if (!_game.isTSL()) {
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
    }

    loadSkills();
    // The view last chosen, in this session or an earlier one.
    _view = _game.abilitiesView();
}

void AbilitiesMenu::loadSkills() {
    for (SkillType skill : kSkills) {
        const auto &rules = *_services.game.skills.get(skill);

        SkillInfo skillInfo;
        skillInfo.skill = skill;
        skillInfo.name = rules.name;
        skillInfo.description = rules.description;
        skillInfo.icon = rules.icon;

        _skills.insert(std::make_pair(skill, std::move(skillInfo)));
    }

    // The skills are listed in their table's order.
    _controls.LB_ABILITY->clearItems();
    for (SkillType skill : kSkills) {
        const SkillInfo &info = _skills.at(skill);
        ListBox::Item item;
        item.tag = std::to_string(static_cast<int>(info.skill));
        item.text = info.name;
        item.iconFrame = itemFrameTexture(1);
        item.iconTexture = info.icon;
        _controls.LB_ABILITY->addItem(std::move(item));
    }
}

// KotOR shows the leader's portrait above the readout. Each view starts
// again from its first entry.
void AbilitiesMenu::refreshControls() {
    _controls.LB_ABILITY->clearSelection();
    _skillRow = -1;
    _featFocus.clear();
    _powerFocus.clear();
    refreshPortraits();
    if (!_game.isTSL()) {
        _controls.LBL_PORTRAIT->setBorderFill(_game.party().getLeader()->portraitResRefForGoodEvil());
    }
    setView(_view);
}

// A character without a Jedi class has no powers view; the skills view takes
// its place. The chosen view's button is lit, and the feats view has no value
// readout.
void AbilitiesMenu::setView(View view) {
    auto leader = _game.party().getLeader();
    const bool jedi = leader->attributes().getJediLevel() > 0;
    _controls.BTN_POWERS->setVisible(jedi);
    if (view == View::Powers && !jedi) {
        view = View::Skills;
    }
    if (_view == View::Skills) {
        _skillRow = _controls.LB_ABILITY->selectedItemIndex();
    }
    _view = view;
    _game.setAbilitiesView(view);

    const bool tsl = _game.isTSL();
    const std::pair<std::shared_ptr<Button>, View> buttons[] {
        {_controls.BTN_SKILLS, View::Skills},
        {_controls.BTN_POWERS, View::Powers},
        {_controls.BTN_FEATS, View::Feats}};
    for (const auto &[button, buttonView] : buttons) {
        if (tsl) {
            updateK2FilterButton(button, buttonView == view);
        } else {
            button->setTextColor(buttonView == view ? kK1ColorYellow : kK1ColorBlue);
        }
    }

    const bool readout = view != View::Feats;
    for (auto &label : {_controls.LBL_INFOBG, _controls.LBL_SKILLRANK, _controls.LBL_RANKVAL, _controls.LBL_BONUS,
                        _controls.LBL_BONUSVAL, _controls.LBL_TOTAL, _controls.LBL_TOTALVAL}) {
        label->setVisible(readout);
    }
    // TSL describes feats in a box of their own.
    if (tsl) {
        _controls.LB_DESC->setVisible(view != View::Feats);
        _controls.LB_DESC_FEATS->setVisible(view == View::Feats);
    }
    _controls.LB_ABILITY->setVisible(view == View::Skills);
    _controls.LB_ABILITY->scrollBarOrNull()->setExtent(view == View::Skills ? _listScrollBarExtent : _chainScrollBarExtent);
    _chain->setVisible(view != View::Skills);
    // The view's list or chart takes the keyboard.
    _gui->clearActiveControl();
    describe("", "");

    switch (view) {
    case View::Skills:
        showSkillsView();
        break;
    case View::Powers:
        showPowersView(*leader);
        _gui->setActiveControl(*_chain);
        break;
    case View::Feats:
        showFeatsView(*leader);
        _gui->setActiveControl(*_chain);
        break;
    }
    _game.requestTutorialWindow(view == View::Skills  ? kSkillsViewTutorial
                                : view == View::Feats ? kFeatsViewTutorial
                                                      : kPowersViewTutorial);
}

void AbilitiesMenu::showSkillsView() {
    auto &strings = _services.resource.strings;
    _controls.LBL_SKILLRANK->setTextMessage(strings.getText(kStrRefSkillRank));
    _controls.LBL_BONUS->setTextMessage(strings.getText(kStrRefBonus));
    _controls.LBL_TOTAL->setTextMessage(strings.getText(kStrRefTotalRank));
    // The list takes the keyboard afresh, which selects its first skill,
    // then goes back to the skill shown last; an empty list shows none.
    _controls.LB_ABILITY->clearSelection();
    _gui->clearActiveControl();
    _gui->setActiveControl(*_controls.LB_ABILITY);
    if (_skillRow >= 0) {
        _controls.LB_ABILITY->setSelectedItemIndex(_skillRow);
    }
    const int row = _controls.LB_ABILITY->selectedItemIndex();
    if (row >= 0) {
        showSkill(static_cast<SkillType>(stoi(_controls.LB_ABILITY->getItemAt(row).tag)));
    }
}

// A skill's bonus is what its effects and ability modifier add to its trained
// rank.
void AbilitiesMenu::showSkill(SkillType skill) {
    auto maybeSkillInfo = _skills.find(skill);
    if (maybeSkillInfo == _skills.end()) {
        return;
    }
    auto leader = _game.party().getLeader();
    const int rank = leader->getUnopposedSkillRank(skill, true);
    const int total = leader->getUnopposedSkillRank(skill);
    const int bonus = total - rank;
    _controls.LBL_RANKVAL->setTextMessage(std::to_string(rank));
    showChange(bonus > 0 ? "+" + std::to_string(bonus) : std::to_string(bonus), bonus);
    _controls.LBL_TOTALVAL->setTextMessage(std::to_string(total));
    describe(maybeSkillInfo->second.name, maybeSkillInfo->second.description);
}

// The feats view charts the feats the character holds, each chain from its
// first feat; TSL leaves out the feats no character chooses. A feat leads to
// the next of its chain beside it.
void AbilitiesMenu::showFeatsView(const Creature &character) {
    auto chart = _services.game.feats.getOwnedFeatChart(character.attributes(), character.effectFeats());
    addFeatChartItems(*_chain, chart, _services.game.feats);
    addFeatChartLinks(*_chain, chart, [](FeatType) { return true; });
    if (!chart.empty()) {
        focusChart(_featFocus, chartTag(static_cast<int>(chart.front()[0])));
    }
}

// The powers view chains the powers the character knows, with the Force point
// cost of the one in focus.
void AbilitiesMenu::showPowersView(const Creature &character) {
    auto &strings = _services.resource.strings;
    _controls.LBL_SKILLRANK->setTextMessage(strings.getText(kStrRefBaseCost));
    _controls.LBL_TOTAL->setTextMessage(strings.getText(kStrRefCostPerUse));
    _controls.LBL_RANKVAL->setTextMessage("");
    _controls.LBL_BONUSVAL->setTextMessage("");
    _controls.LBL_TOTALVAL->setTextMessage("");

    // In TSL a player-made character sees each power it has yet to learn
    // of those kept secret as a row of its own, under the secret icon, as an
    // unknown power.
    const auto &attributes = character.attributes();
    const bool secretPowers = _game.isTSL() && character.isPlayerCreated();
    auto chart = _services.game.spells.getKnownPowerChart(
        [&attributes](const Spell &power) { return attributes.hasSpell(power.type); }, secretPowers);
    std::shared_ptr<Texture> secretIcon;
    if (secretPowers) {
        secretIcon = _services.resource.textures.get(kSecretPowerIcon, TextureUsage::GUI);
    }
    addPowerChartItems(*_chain, chart, _services.game.spells, secretIcon);
    // A power leads to the one beside it that it opens.
    addPowerChartLinks(*_chain, chart, [](SpellType) { return true; });
    if (!chart.empty()) {
        focusChart(_powerFocus, chartTag(static_cast<int>(*chart.front().slots[0])));
    }
}

// The chart goes back to the entry focused last, or else to its top-left.
void AbilitiesMenu::focusChart(const std::string &last, const std::string &topLeft) {
    if (!last.empty()) {
        _chain->focusItem(last);
    }
    if (!_chain->focusedItem()) {
        _chain->focusItem(topLeft);
    }
}

void AbilitiesMenu::showFeat(FeatType type) {
    auto feat = _services.game.feats.get(type);
    describe(feat->name, feat->description);
}

// A power's cost is its base cost adjusted by the character's alignment and,
// in TSL, its Charisma, the room's Force rating and its form. KotOR rounds the
// adjusted cost to the nearest point and names the side of the Force that
// adjusts it. In TSL a secret power the character has
// yet to learn is shown as an unknown power, its costs hidden.
void AbilitiesMenu::showPower(SpellType type) {
    auto spell = _services.game.spells.get(type);
    auto leader = _game.party().getLeader();
    const int base = spell->forcePointCost;
    const int cost = leader->shownSpellForcePointCost(*spell);
    const int adjustment = cost - base;

    auto &strings = _services.resource.strings;
    std::string label(strings.getText(kStrRefAdjustment));
    if (!_game.isTSL() && adjustment != 0) {
        const int band = leader->goodEvil() / 10;
        if (band >= 6) {
            label = strings.getText(kStrRefLightSide) + " " + label;
        } else if (band != 5) {
            label = strings.getText(kStrRefDarkSide) + " " + label;
        }
    }
    _controls.LBL_BONUS->setTextMessage(label);
    _controls.LBL_RANKVAL->setTextMessage(std::to_string(base));
    showChange(adjustment > 0 ? "+" + std::to_string(adjustment) : std::to_string(adjustment), -adjustment);
    _controls.LBL_TOTALVAL->setTextMessage(std::to_string(cost));
    if (_game.isTSL() && ISpells::isSecretPower(type) && !leader->attributes().hasSpell(type)) {
        _controls.LBL_RANKVAL->setTextMessage(kHiddenValue);
        showChange(kHiddenValue, 0);
        _controls.LBL_TOTALVAL->setTextMessage(kHiddenValue);
        describe(strings.getText(kStrRefUnknownPower), strings.getText(kStrRefUnknownPowerDescription));
        return;
    }
    describe(spell->name, spell->description);
}

void AbilitiesMenu::describe(const std::string &name, const std::string &description) {
    _controls.LBL_NAME->setTextMessage(name);
    auto &box = _game.isTSL() && _view == View::Feats ? *_controls.LB_DESC_FEATS : *_controls.LB_DESC;
    box.clearItems();
    if (!description.empty()) {
        box.addTextLinesAsItems(description);
    }
}

// A change for the better shows in green (orange in TSL), one for the worse
// in red, and none in the plain value colour.
void AbilitiesMenu::showChange(const std::string &text, int better) {
    _controls.LBL_BONUSVAL->setTextMessage(text);
    _controls.LBL_BONUSVAL->setTextColor(bonusPenaltyColor(_game.isTSL(), better));
}

// A press or a double click on the skill list makes no sound of its own;
// the selection sounds as it moves.
void AbilitiesMenu::onClick(const std::string &control) {
    if (control == _controls.LB_ABILITY->tag()) {
        return;
    }
    GameGUI::onClick(control);
}

// The skill a row of the list comes to, by the keys or a press, is shown.
void AbilitiesMenu::onEntered(const std::string &control) {
    GameGUI::onEntered(control);
    if (_view != View::Skills || control != _controls.LB_ABILITY->tag()) {
        return;
    }
    const int row = _controls.LB_ABILITY->selectedItemIndex();
    if (row >= 0) {
        showSkill(static_cast<SkillType>(stoi(_controls.LB_ABILITY->getItemAt(row).tag)));
    }
}

bool AbilitiesMenu::handle(const input::Event &event) {
    if (isPartyKey(event)) {
        if (changeMenuCharacterOnPartyKey()) {
            refreshControls();
        }
        return true;
    }
    return GameGUI::handle(event);
}

void AbilitiesMenu::changeCharacter(int member) {
    if (changeMenuCharacterByPortrait(member)) {
        refreshControls();
    }
}

void AbilitiesMenu::refreshPortraits() {
    if (_game.isTSL())
        return;

    Party &party = _game.party();
    std::shared_ptr<Creature> partyLeader(party.getLeader());
    std::shared_ptr<Creature> partyMember1(party.getMember(1));
    std::shared_ptr<Creature> partyMember2(party.getMember(2));

    _controls.BTN_CHANGE1->setBorderFill(partyMember1 ? partyMember1->portraitResRefForGoodEvil() : std::string());
    _controls.BTN_CHANGE1->setHilightFill(partyMember1 ? partyMember1->portraitResRefForGoodEvil() : std::string());

    _controls.BTN_CHANGE2->setBorderFill(partyMember2 ? partyMember2->portraitResRefForGoodEvil() : std::string());
    _controls.BTN_CHANGE2->setHilightFill(partyMember2 ? partyMember2->portraitResRefForGoodEvil() : std::string());
}

} // namespace game

} // namespace reone
