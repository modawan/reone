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

#include "reone/game/gui/actionstrip.h"

#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/actionbar.h"
#include "reone/game/gui/selectoverlay.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/gui/control.h"
#include "reone/gui/gui.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"

using namespace reone::graphics;
using namespace reone::gui;

namespace reone {

namespace game {

static constexpr int kDefaultAction = -1;
static constexpr int kWeaponSwap = -2;
static constexpr int kStealth = -3;

/** The personal bars, after the target menu's columns. */
static constexpr int kPowersBar = SelectionOverlay::kNumActionSlots;
static constexpr int kHealingBar = kPowersBar + 1;
static constexpr int kItemsBar = kPowersBar + 2;
static constexpr int kMinesBar = kPowersBar + 3;
static constexpr int kBehaviorsBar = kPowersBar + 4;
static constexpr int kFormsBar = kPowersBar + 5;

static constexpr char kAttackIcon[] = "i_attack";
static constexpr char kTalkIcon[] = "i_dialog";
static constexpr char kOpenDoorIcon[] = "i_opendoor";
static constexpr char kOpenPlaceableIcon[] = "i_openplace";
static constexpr char kUsePlaceableIcon[] = "i_useplace";
static constexpr char kDisableMineIcon[] = "i_disablemine";
static constexpr char kRecoverMineIcon[] = "i_recovermine";
static constexpr char kNoActionIcon[] = "i_noaction";

/** The default actions' names. */
static constexpr int kAttackStrRef = 375;
static constexpr int kTalkStrRef = 371;
static constexpr int kOpenStrRef = 365;
static constexpr int kUseStrRef = 366;
static constexpr int kDisableMineStrRef = 370;
static constexpr int kRecoverMineStrRef = 1531;
static constexpr int kNoActionStrRef = 32236;

/** The weapon swap's icon, and the picture of the usual interface's button for it, should the icon be missing. */
static constexpr char kWeaponSwapIcon[] = "i_swtchwpn";
static constexpr char kWeaponSwapButtonIcon[] = "i_swtchwpn1_p";

/** The weapon swap's names for one weapon; those for two come after the three. */
static constexpr int kSwitchWeaponStrRef = 48533;
static constexpr int kUnequipWeaponStrRef = 48534;
static constexpr int kEquipWeaponStrRef = 48535;
static constexpr int kTwoWeaponsStrRefOffset = 3;

/** Stealth's name, and TSL's while the leader is in it. */
static constexpr int kStealthStrRef = 247;
static constexpr int kEndStealthStrRefTSL = 48058;

/** How much of its frame a slot without entries shows. */
static constexpr float kEmptySlotAlpha = kEmptyActionFrameAlpha;

ActionStrip::ActionStrip(Game &game, ServicesView &services, SelectionOverlay &select, ActionBar &bar, IGUI &gui) :
    _game(game), _services(services), _select(select), _bar(bar) {
    const auto look = [&gui](int number, const std::string &ending) {
        const std::string name = std::to_string(number) + ending;
        return Look {gui.findControl("LBH_BORDER" + name), gui.findControl("LBH_ARROW" + name), gui.findControl("LBL_ICON" + name)};
    };
    const int slots = game.isTSL() ? 7 : 6;
    for (int number = 1; number <= slots; ++number) {
        Slot slot;
        slot.large = look(number, "");
        slot.small = look(number, "B");
        // A slot the layout lacks ends the strip.
        if (!slot.large.border || !slot.large.arrows || !slot.large.icon || !slot.small.border || !slot.small.arrows || !slot.small.icon) {
            break;
        }
        _slots.push_back(std::move(slot));
    }
    if (game.isTSL()) {
        auto &textures = services.resource.textures;
        _swapWeaponsIcon = textures.get(kWeaponSwapIcon, TextureUsage::GUI);
        if (!_swapWeaponsIcon) {
            _swapWeaponsIcon = textures.get(kWeaponSwapButtonIcon, TextureUsage::GUI);
        }
    }
}

const ContextAction *ActionStrip::actionOf(const Entry &entry) const {
    if (entry.menu == kDefaultAction) {
        return nullptr;
    }
    if (entry.menu == kWeaponSwap) {
        return &_swapWeapons;
    }
    if (entry.menu == kStealth) {
        return &_stealth;
    }
    const auto &actions = entry.menu < kPowersBar ? _select.column(entry.menu).actions : _bar.slotActions(entry.menu - kPowersBar).actions;
    return entry.index < actions.size() ? &actions[entry.index] : nullptr;
}

void ActionStrip::gather() {
    for (auto &slot : _slots) {
        slot.entries.clear();
    }
    const bool tsl = _game.isTSL();
    // The slots by kind; TSL has the feats and skills with the default action.
    const size_t skills = tsl ? 0 : 1;
    const size_t hostilePowers = skills + 1;
    const size_t mines = skills + 2;
    const size_t powers = skills + 3;
    const size_t items = skills + 4;
    const auto add = [this](size_t slot, int menu, size_t index) {
        if (slot < _slots.size()) {
            _slots[slot].entries.push_back({menu, index});
        }
    };
    const auto addBar = [&](size_t slot, int menu) {
        if (static_cast<size_t>(menu - kPowersBar) >= _bar.slotCount()) {
            return;
        }
        for (size_t i = 0; i < _bar.slotActions(menu - kPowersBar).actions.size(); ++i) {
            add(slot, menu, i);
        }
    };

    // The default action on a hostile creature is the menu's attack.
    if (_select.target() && !_select.isForHostileCreature()) {
        add(0, kDefaultAction, 0);
    }
    const bool columns = _select.columnsShown();
    for (int menu = 0; columns && menu < kPowersBar; ++menu) {
        const auto &actions = _select.column(menu).actions;
        for (size_t i = 0; i < actions.size(); ++i) {
            const auto &action = actions[i];
            const bool attack = action.type == ActionType::AttackObject;
            const bool power = action.type == ActionType::CastSpellAtObject && !action.containerUse;
            if (attack && _select.isForHostileCreature()) {
                _slots.front().entries.insert(_slots.front().entries.begin(), Entry {menu, i});
            } else if (menu == kPowersBar - 1) {
                add(mines, menu, i);
            } else {
                add(power ? hostilePowers : skills, menu, i);
            }
        }
    }
    // The swap and stealth never stand first in the first slot, so that they are
    // taken only once they are turned to: with nothing before them a default
    // action that does nothing does.
    const bool swap = offersWeaponSwap();
    const bool stealth = offersStealth();
    if ((swap || (stealth && skills == 0)) && _slots.front().entries.empty()) {
        add(0, kDefaultAction, 0);
    }
    if (swap) {
        add(0, kWeaponSwap, 0);
    }
    if (stealth) {
        add(skills, kStealth, 0);
    }
    addBar(mines, kMinesBar);
    addBar(powers, kPowersBar);
    addBar(items, kHealingBar);
    addBar(items, kItemsBar);
    if (tsl) {
        addBar(items + 1, kFormsBar);
        addBar(items + 2, kBehaviorsBar);
    }
}

bool ActionStrip::offersWeaponSwap() const {
    const auto leader = _game.party().getLeader();
    if (!_game.isTSL() || !leader || !_game.module() || _game.module()->area()->playerRestrictMode()) {
        return false;
    }
    return leader->getEquippedItem(InventorySlots::rightWeapon) || leader->getEquippedItem(InventorySlots::rightWeapon2);
}

bool ActionStrip::offersStealth() const {
    const auto leader = _game.party().getLeader();
    return leader && _game.module() && leader->isStealthCapable() && !leader->isInCombat();
}

std::string ActionStrip::stealthName() const {
    const auto leader = _game.party().getLeader();
    const bool ends = _game.isTSL() && leader && leader->isStealthed();
    return _services.resource.strings.getText(ends ? kEndStealthStrRefTSL : kStealthStrRef);
}

bool ActionStrip::isOwnEntry(const EntryIdentity &entry) {
    return entry.type == ActionType::SwitchWeapons || entry.skill == SkillType::Stealth;
}

std::string ActionStrip::weaponSwapName() const {
    const auto leader = _game.party().getLeader();
    if (!leader) {
        return "";
    }
    const auto holds = [&leader](int slot) { return leader->getEquippedItem(slot) != nullptr; };
    const bool inHand = holds(InventorySlots::rightWeapon);
    const bool put = holds(InventorySlots::rightWeapon2);
    const bool twoInHand = inHand && holds(InventorySlots::leftWeapon);
    const bool twoPut = put && holds(InventorySlots::leftWeapon2);
    const int strRef = !put ? kUnequipWeaponStrRef : (inHand ? kSwitchWeaponStrRef : kEquipWeaponStrRef);
    return _services.resource.strings.getText(strRef + (twoInHand || twoPut ? kTwoWeaponsStrRefOffset : 0));
}

// It queues through the leader's combat round, as the usual interface's button
// does. Taken, it gives its slot back to the default action, so that the next
// press does not swap the weapons back.
void ActionStrip::swapWeapons(bool replacesOrders) {
    auto leader = _game.party().getLeader();
    if (!leader || !leader->isCommandable() || leader->isSwitchWeaponsCoolingDown()) {
        return;
    }
    if (replacesOrders) {
        _game.replaceOrders(*leader);
    }
    if (!leader->requestSwitchWeapons(false)) {
        return;
    }
    auto &sounds = _services.game.guiSounds;
    sounds.play(sounds.getActionAccepted());
    _slots.front().turnedTo.reset();
}

// As the usual interface's button does, it leaves the leader's orders be. Taken,
// it gives its slot back as the swap does.
void ActionStrip::toggleStealth() {
    auto &sounds = _services.game.guiSounds;
    sounds.play(sounds.getActionAccepted());
    _slots[_chosen].turnedTo.reset();
    _game.requestStealth();
}

void ActionStrip::update() {
    if (_slots.empty()) {
        return;
    }
    gather();
    if (auto leader = _game.party().getLeader(); leader && leader->id() != _leaderId) {
        _leaderId = leader->id();
        _chosen = 0;
    }
    // A new target puts its own entries in the place of the weapon swap and of
    // stealth.
    const auto target = _select.target();
    const auto targetId = target ? std::optional<uint32_t>(target->id()) : std::nullopt;
    if (targetId != _targetId) {
        _targetId = targetId;
        for (auto &slot : _slots) {
            if (slot.turnedTo && isOwnEntry(*slot.turnedTo)) {
                slot.turnedTo.reset();
            }
        }
    }
    for (auto &slot : _slots) {
        slot.shown = 0;
        const auto turned = std::find_if(slot.entries.begin(), slot.entries.end(), [&](const Entry &entry) {
            const auto *action = actionOf(entry);
            return action && slot.turnedTo && EntryIdentity(*action) == *slot.turnedTo;
        });
        if (turned != slot.entries.end()) {
            slot.shown = turned - slot.entries.begin();
        } else if (!slot.entries.empty() && slot.entries.front().menu >= kBehaviorsBar) {
            // The forms and the behaviours show the one in use.
            slot.shown = std::min(_bar.slotActions(slot.entries.front().menu - kPowersBar).indexSelected, slot.entries.size() - 1);
        }
    }
    if (_slots[_chosen].entries.empty()) {
        _chosen = 0;
    }
    describeChosen();
    present();
}

// A form, an implant mode or a behaviour turned to but not taken up gives way
// to the one in use, and the strip's own entries to the slot's first.
ActionStrip::Choices ActionStrip::choices() const {
    Choices result;
    result.leaderId = _leaderId;
    result.chosen = _chosen;
    for (const auto &slot : _slots) {
        const auto &to = slot.turnedTo;
        const bool stays = to && !to->form && !to->implantMode && !to->behavior && !isOwnEntry(*to);
        result.turnedTo.push_back(stays ? to : std::nullopt);
    }
    return result;
}

const ActionStrip::Entry *ActionStrip::setEntryOf(const Slot &slot, const Entry &entry) const {
    if (entry.menu < 0) {
        return nullptr;
    }
    const auto &menu = entry.menu < kPowersBar ? _select.column(entry.menu) : _bar.slotActions(entry.menu - kPowersBar);
    const auto set = std::find_if(slot.entries.begin(), slot.entries.end(), [&](const Entry &each) {
        return each.menu == entry.menu && each.index == menu.indexSelected;
    });
    return set != slot.entries.end() ? &*set : nullptr;
}

void ActionStrip::continueFrom(const std::optional<Choices> &choices) {
    for (size_t i = 0; i < _slots.size(); ++i) {
        auto &slot = _slots[i];
        if (choices && i < choices->turnedTo.size()) {
            slot.turnedTo = choices->turnedTo[i];
        }
        if (slot.entries.empty() || slot.entries.front().menu >= kBehaviorsBar) {
            continue;
        }
        const Entry *set = nullptr;
        if (slot.turnedTo) {
            // One it was turned to that is not offered now may be again.
            const auto turned = std::find_if(slot.entries.begin(), slot.entries.end(), [&](const Entry &entry) {
                const auto *action = actionOf(entry);
                return action && EntryIdentity(*action) == *slot.turnedTo;
            });
            set = turned != slot.entries.end() ? setEntryOf(slot, *turned) : nullptr;
        } else if (i > 0) {
            // Each menu's entries stand together.
            for (size_t j = 0; j < slot.entries.size() && !set; ++j) {
                const Entry &entry = slot.entries[j];
                if (j > 0 && slot.entries[j - 1].menu == entry.menu) {
                    continue;
                }
                const Entry *shown = setEntryOf(slot, entry);
                set = shown != &entry ? shown : nullptr;
            }
        }
        if (set) {
            slot.turnedTo.emplace(*actionOf(*set));
        }
    }
    if (choices && choices->leaderId == _leaderId && choices->chosen < _slots.size()) {
        _chosen = choices->chosen;
    }
    update();
}

void ActionStrip::describeChosen() {
    std::optional<size_t> bar;
    std::optional<std::string> description;
    const auto &slot = _slots[_chosen];
    if (slot.entries.empty() || slot.entries[slot.shown].menu == kDefaultAction) {
        description = _services.resource.strings.getText(defaultAction().name);
    } else {
        const Entry &entry = slot.entries[slot.shown];
        if (entry.menu >= kPowersBar) {
            bar = static_cast<size_t>(entry.menu - kPowersBar);
            _bar.selectEntry(*bar, entry.index);
        } else if (entry.menu == kWeaponSwap) {
            description = weaponSwapName();
        } else if (entry.menu == kStealth) {
            description = stealthName();
        } else if (const auto *action = actionOf(entry)) {
            description = _select.entryName(*action);
        }
    }
    _bar.setChosenSlot(bar);
    _bar.setGivenDescription(std::move(description));
}

void ActionStrip::present() {
    for (size_t i = 0; i < _slots.size(); ++i) {
        const Slot &slot = _slots[i];
        const bool chosen = i == _chosen;
        const bool several = slot.entries.size() > 1;
        for (const bool large : {true, false}) {
            const Look &look = large ? slot.large : slot.small;
            const bool shown = large == chosen;
            look.border->setVisible(shown);
            look.border->setSelected(chosen);
            const float alpha = chosen || !slot.entries.empty() ? 1.0f : kEmptySlotAlpha;
            look.border->setBorderAlpha(alpha);
            look.border->setHilightAlpha(alpha);
            look.arrows->setVisible(shown && several);
            look.arrows->setSelected(chosen);
        }
    }
}

ActionStrip::DefaultAction ActionStrip::defaultAction() const {
    static constexpr DefaultAction kNone {kNoActionIcon, kNoActionStrRef};
    const auto target = _select.target();
    if (!target) {
        return kNone;
    }
    switch (target->type()) {
    case ObjectType::Creature:
        return _select.isTargetHostile() ? DefaultAction {kAttackIcon, kAttackStrRef} : DefaultAction {kTalkIcon, kTalkStrRef};
    case ObjectType::Door:
        return {kOpenDoorIcon, kOpenStrRef};
    case ObjectType::Placeable: {
        const auto *placeable = dyn_cast<Placeable>(target.get());
        return placeable && placeable->hasInventory() ? DefaultAction {kOpenPlaceableIcon, kOpenStrRef} : DefaultAction {kUsePlaceableIcon, kUseStrRef};
    }
    case ObjectType::Trigger: {
        const auto *mine = dyn_cast<Trigger>(target.get());
        const auto leader = _game.party().getLeader();
        if (!mine || !leader || !_game.module() || !_game.module()->mineClickAction(*mine, *leader)) {
            return kNone;
        }
        return mine->isTrapHostileTo(*leader) ? DefaultAction {kDisableMineIcon, kDisableMineStrRef} : DefaultAction {kRecoverMineIcon, kRecoverMineStrRef};
    }
    default:
        return kNone;
    }
}

void ActionStrip::render(bool leaderDown) {
    for (size_t i = 0; i < _slots.size(); ++i) {
        const Slot &slot = _slots[i];
        if (slot.entries.empty() && i != 0) {
            continue;
        }
        const Control::Extent &icon = (i == _chosen ? slot.large : slot.small).icon->extent();
        glm::mat4 transform(1.0f);
        transform = glm::translate(transform, glm::vec3(icon.left, icon.top, 0.0f));
        transform = glm::scale(transform, glm::vec3(icon.width, icon.height, 1.0f));
        const auto *action = slot.entries.empty() ? nullptr : actionOf(slot.entries[slot.shown]);
        if (action == &_swapWeapons) {
            const auto leader = _game.party().getLeader();
            const bool ready = leader && !leaderDown && !leader->isSwitchWeaponsCoolingDown();
            if (_swapWeaponsIcon) {
                drawImageQuad(_services.graphics, *_swapWeaponsIcon, transform, glm::vec4(1.0f, 1.0f, 1.0f, ready ? 1.0f : kUnavailableIconOpacity), ShaderProgramId::mvpTexture);
            }
        } else if (action) {
            renderContextActionIcon(*action, transform, action->availability.available() && !leaderDown, _services);
        } else if (auto texture = _services.resource.textures.get(defaultAction().icon, TextureUsage::GUI)) {
            drawImageQuad(_services.graphics, *texture, transform, glm::vec4(1.0f), ShaderProgramId::mvpTexture);
        }
    }
}

void ActionStrip::step(bool previous) {
    if (_slots.empty()) {
        return;
    }
    // A form, an implant mode or a behaviour turned to but not taken up gives
    // way to the one in use.
    auto &left = _slots[_chosen];
    if (!left.entries.empty()) {
        const auto *action = actionOf(left.entries[std::min(left.shown, left.entries.size() - 1)]);
        if (action && (action->form || action->implant || action->behavior)) {
            left.turnedTo.reset();
        }
    }
    const size_t count = _slots.size();
    size_t chosen = _chosen;
    do {
        chosen = (chosen + (previous ? count - 1 : 1)) % count;
    } while (chosen != _chosen && chosen != 0 && _slots[chosen].entries.empty());
    if (chosen == _chosen) {
        return;
    }
    _chosen = chosen;
    auto &sounds = _services.game.guiSounds;
    sounds.play(sounds.getOnEnter());
    if (_select.isForHostileCreature()) {
        _game.requestAutoPause(AutoPauseReason::ActionMenu);
    }
}

void ActionStrip::turn(bool previous) {
    if (_slots.empty() || _slots[_chosen].entries.size() < 2) {
        return;
    }
    auto &slot = _slots[_chosen];
    const size_t count = slot.entries.size();
    slot.shown = (slot.shown + (previous ? count - 1 : 1)) % count;
    slot.turnedTo.reset();
    const Entry &entry = slot.entries[slot.shown];
    if (const auto *action = actionOf(entry)) {
        slot.turnedTo.emplace(*action);
    }
    // A column is set to the entry as well, as a bar is once it is described.
    if (entry.menu >= 0 && entry.menu < kPowersBar) {
        _select.selectEntry(entry.menu, entry.index);
    }
    auto &sounds = _services.game.guiSounds;
    sounds.play(sounds.getActionMenuScroll());
    _game.requestAutoPause(AutoPauseReason::ActionMenu);
    _game.requestTutorialWindow(kActionMenuTutorial);
}

bool ActionStrip::take(bool replacesOrders) {
    if (_slots.empty() || _slots[_chosen].entries.empty()) {
        return false;
    }
    const Slot &slot = _slots[_chosen];
    const Entry entry = slot.entries[slot.shown];
    if (entry.menu == kDefaultAction) {
        return false;
    }
    if (entry.menu == kWeaponSwap) {
        swapWeapons(replacesOrders);
        return true;
    }
    if (entry.menu == kStealth) {
        toggleStealth();
        if (replacesOrders) {
            _chosen = 0;
        }
        return true;
    }
    bool taken = false;
    if (entry.menu < kPowersBar) {
        _select.selectEntry(entry.menu, entry.index);
        taken = _select.useColumn(entry.menu, replacesOrders);
    } else {
        const size_t bar = entry.menu - kPowersBar;
        _bar.selectEntry(bar, entry.index);
        taken = _bar.useSlot(bar, replacesOrders);
    }
    if (taken && replacesOrders) {
        _chosen = 0;
    }
    return true;
}

} // namespace game

} // namespace reone
