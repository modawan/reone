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

#include "reone/game/gui/actionbar.h"

#include <algorithm>
#include <cstdlib>
#include <functional>

#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/useskill.h"
#include "reone/game/combat.h"
#include "reone/game/contextorder.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spell.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/forcerules.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/input/event.h"
#include "reone/resource/strings.h"

namespace reone {
namespace game {

/** Each form announces its selection with its own message, in form order. */
static constexpr uint32_t kFirstFormMessage = 124098;
/** The words an item entry adds to its name: KotOR's for every item, TSL's for a worn one. */
static constexpr int kItemEntryLabel = 38005;
/**
 * The prompt for the party member to use a healing item on: with no one
 * pointed at; leading the name of one who can, or of one who cannot, use
 * the item; and the line under either.
 */
static constexpr int kPartyItemTargetPrompt = 124446;
static constexpr int kPartyItemTargetCanUse = 124447;
static constexpr int kPartyItemTargetCannotUse = 124448;
static constexpr int kPartyItemTargetHint = 124449;
/** With a controller the line under it names the button that calls the choice off. */
static constexpr int kPartyItemTargetCancel = 38626;

/** The tutorial window and message a behaviour selection brings. */
struct BehaviorSelection {
    int tutorial;
    uint32_t message;
};

/**
 * The selection of behaviour \p style. Support has a Jedi form and a
 * grenadier form, chosen by the leader's last class. Other styles bring none.
 */
static std::optional<BehaviorSelection> behaviorSelection(NPCAIStyle style, const Creature &leader) {
    switch (style) {
    case NPCAIStyle::PartyAggro:
        return BehaviorSelection {61, 123708};
    case NPCAIStyle::PartyRanged:
        return BehaviorSelection {63, 123710};
    case NPCAIStyle::PartyStationary:
        return BehaviorSelection {64, 123711};
    case NPCAIStyle::PartySupport:
        if (isForceUsingClass(leader.attributes().getEffectiveClass(), true)) {
            return BehaviorSelection {65, 126014};
        }
        return BehaviorSelection {66, 126054};
    default:
        return std::nullopt;
    }
}

static void rotateActionBarArrow(std::shared_ptr<gui::Button> button) {
    if (!button) {
        return;
    }
    button->setBorderFillTransform(gui::Control::Border::FillTransform::Rotate180);
    button->setHilightFillTransform(gui::Control::Border::FillTransform::Rotate180);
}

/**
 * Whether \p item would do some good used from the bar; one that is no kit
 * would. KotOR's leader uses a kit on itself, and a squad recovery kit treats
 * the party; TSL asks whom any other kit is for, so there one member it would
 * treat is enough.
 */
static bool wouldTreat(Game &game, const Creature &leader, const Item &item) {
    const bool asksWhom = game.isTSL() && (item.itemType() == Item::kMedicalItemType ||
                                           item.itemType() == Item::kDroidRepairItemType);
    if (!asksWhom) {
        return needsTreatment(leader, item);
    }
    const auto &members = game.party().members();
    return std::any_of(members.begin(), members.end(), [&item](const auto &member) {
        return member.creature && canTreatMember(*member.creature, item);
    });
}

/**
 * Whether the entry for \p item can be used. A kit is refused while it would
 * do no good. A worn item, but for a TSL wrist launcher, needs a use left.
 */
static PowerMenuStatus itemEntryStatus(Game &game, const Creature &leader, const Item &item, const Spell &spell, bool worn) {
    PowerMenuStatus status;
    const bool tsl = game.isTSL();
    const int type = item.itemType();
    if (!wouldTreat(game, leader, item)) {
        status.disallow(isAntidote(item) ? PowerUnavailableReason::None : PowerUnavailableReason::NoOneToHeal);
        return status;
    }
    if (worn && !(tsl && type == Item::kWristLauncherItemType) && !item.spellProperty(spell.type)) {
        status.disallow(PowerUnavailableReason::None);
    }
    return status;
}

void ActionBar::addDescription(std::shared_ptr<gui::Label> desc,
                               std::shared_ptr<gui::Label> background) {
    _desc = desc;
    _descBg = background;

    _desc->setVisible(false);
    _descBg->setVisible(false);
    // The place is taken again whenever the GUI is laid out again; the
    // description is fitted to it at the next update.
    auto takePlace = [this]() {
        _descExtent = _desc->extent();
        _descBgExtent = _descBg->extent();
    };
    takePlace();
    _desc->setOnLayoutRefreshed(std::move(takePlace));
}

// The description and its background share one extent: the description's
// width, as tall as its lines want, ending where the layout ends the
// description. A long name wraps and the band grows upward to show all of it.
// An unchanged band is left as it is.
void ActionBar::fitDescription() {
    if (!_desc->text().font) {
        return;
    }
    const int height = _desc->idealTextHeight(static_cast<int>(_desc->textLines().size()));
    gui::Control::Extent extent = _descExtent;
    extent.top = _descExtent.top + _descExtent.height - height;
    extent.height = height;
    gui::Control::Extent background = extent;
    if (_boxBelowDescription) {
        background = _descBgExtent;
        background.top += extent.top - _descExtent.top;
        background.height = _boxBelowDescription->extent().top - background.top;
    }
    auto same = [](const gui::Control::Extent &shown, const gui::Control::Extent &wanted) {
        return shown.left == wanted.left && shown.top == wanted.top && shown.width == wanted.width && shown.height == wanted.height;
    };
    if (same(_desc->extent(), extent) && same(_descBg->extent(), background)) {
        return;
    }
    _desc->setExtent(extent);
    _descBg->setExtent(background);
}

void ActionBar::addNotice(std::shared_ptr<gui::Button> notice) {
    _notice = std::move(notice);
    _notice->setVisible(false);
    _notice->setOnClick([this]() { cancelPartyItemTarget(); });
}

void ActionBar::addSlot(std::shared_ptr<gui::Button> button,
                        std::shared_ptr<gui::Button> action,
                        std::shared_ptr<gui::Button> up,
                        std::shared_ptr<gui::Button> down) {
    rotateActionBarArrow(down);
    button->setSelectable(false);
    up->setSharpenBorderFillAlpha(true);
    down->setSharpenBorderFillAlpha(true);

    size_t slotIndex = _slots.size();
    Slot slot;
    slot.button = button;
    slot.action = action;
    slot.up = up;
    slot.down = down;
    slot.upBorder = up->border();
    slot.upHilight = up->hilight();
    slot.downBorder = down->border();
    slot.downHilight = down->hilight();
    _slots.push_back(std::move(slot));
    up->setBorderFill(std::shared_ptr<graphics::Texture>());
    up->setHilightFill(std::shared_ptr<graphics::Texture>());
    down->setBorderFill(std::shared_ptr<graphics::Texture>());
    down->setHilightFill(std::shared_ptr<graphics::Texture>());

    // Each step of the wheel over a slot scrolls it like its arrows; a turn to
    // the side scrolls nothing.
    auto cycleOnMouseWheel = [slotIndex, this](int x, int y) {
        scrollSlot(slotIndex, y);
    };
    action->setOnMouseWheel(cycleOnMouseWheel);
    up->setOnMouseWheel(cycleOnMouseWheel);
    down->setOnMouseWheel(cycleOnMouseWheel);

    action->setOnClick([slotIndex, this]() {
        takeEntry(slotIndex, false);
    });
    // The arrows of a slot of fewer than two entries show nothing and take
    // no click.
    up->setOnClick([slotIndex, this]() {
        if (_slots[slotIndex].slot.actions.size() < 2) {
            return;
        }
        scrollSlot(slotIndex, 1);
    });
    down->setOnClick([slotIndex, this]() {
        if (_slots[slotIndex].slot.actions.size() < 2) {
            return;
        }
        scrollSlot(slotIndex, -1);
    });
}

void ActionBar::scrollSlot(size_t index, int steps) {
    if (steps == 0) {
        return;
    }
    // Scrolling ends the choice of a party member to use an item on.
    cancelPartyItemTarget();
    for (int i = 0; i < std::abs(steps); ++i) {
        stepEntry(_slots[index], steps > 0);
    }
    _game.requestAutoPause(AutoPauseReason::ActionMenu);
    _game.requestTutorialWindow(kActionMenuTutorial);
}

std::optional<size_t> ActionBar::slotAt(int x, int y) const {
    for (size_t i = 0; i < _slots.size(); ++i) {
        const auto &frame = *_slots[i].button;
        if (frame.isVisible() && frame.extent().contains(x, y)) {
            return i;
        }
    }
    return std::nullopt;
}

bool ActionBar::handleFrameWheel(const input::MouseWheelEvent &event) {
    const auto index = _pointedSlot;
    if (!index) {
        return false;
    }
    if (_frameWheelSlot != index) {
        _frameWheelSteps = input::WheelSteps();
        _frameWheelSlot = index;
    }
    scrollSlot(*index, _frameWheelSteps.take(event).y);
    return true;
}

// A slot of two or more entries moves to the previous or next one, wrapping,
// and sounds it.
void ActionBar::stepEntry(Slot &guiSlot, bool previous) {
    ActionSlot &slot = guiSlot.slot;
    if (slot.actions.size() < 2) {
        return;
    }

    if (previous) {
        slot.indexSelected = slot.indexSelected == 0
                                 ? slot.actions.size() - 1
                                 : slot.indexSelected - 1;
    } else {
        slot.indexSelected = (slot.indexSelected + 1) % slot.actions.size();
    }
    guiSlot.selection = slot.actions[slot.indexSelected];
    _feedback.scroll(_services);
}

void ActionBar::selectEntry(size_t index, size_t entry) {
    if (index >= _slots.size() || entry >= _slots[index].slot.actions.size()) {
        return;
    }
    _slots[index].slot.indexSelected = entry;
    _slots[index].selection = _slots[index].slot.actions[entry];
}

void ActionBar::continueFrom(const ActionBar &other) {
    for (size_t i = 0; i < std::min(_slots.size(), other._slots.size()); ++i) {
        _slots[i].selection = other._slots[i].selection;
    }
}

bool ActionBar::useSlot(size_t index, bool replacesOrders) {
    return index < _slots.size() && takeEntry(index, replacesOrders);
}

void ActionBar::stepSlot(size_t index) {
    if (index < _slots.size()) {
        stepEntry(_slots[index], false);
    }
}

bool ActionBar::takeEntry(size_t slotIndex, bool replacesOrders) {
    // With the alternate actions key held, all the leader's actions are
    // cleared first, whatever the slot holds.
    if (_game.alternateActionsHeld() && _clearAll) {
        _clearAll();
    }
    // Any entry ends the choice of a party member to use an item on.
    cancelPartyItemTarget();
    ActionSlot &slot = _slots[slotIndex].slot;
    if (slot.actions.empty()) {
        return false;
    }

    std::shared_ptr<Creature> leader = _game.party().getLeader();
    if (!leader) {
        return false;
    }

    ContextAction &ctxAction = slot.actions[slot.indexSelected];
    // A power the leader cannot use, or an item entry the bar offers but
    // refuses, is refused with its reason.
    if (!ctxAction.form && !ctxAction.implant && ctxAction.type == ActionType::CastSpellAtObject && !ctxAction.item) {
        ctxAction.availability = leader->powerMenuStatus(*ctxAction.spell);
    }
    if (!ctxAction.availability.available()) {
        _feedback.reject(ctxAction.availability.reason, _game, _services);
        return false;
    }
    // The mines slot sets none while the area holds as many as the party may
    // set, and says so.
    if (ctxAction.type == ActionType::UseSkill && !_game.module()->area()->playerCanSetMines()) {
        showMineLimit(_game, _services);
        return false;
    }
    _slots[slotIndex].blink.start(ctxAction, _services);
    // Every entry runs inside the bar's wrapper. Out of combat mode it first
    // drops the leader's pending round entries; when the entry is done and
    // combat mode is still off, it clears the leader's actions, before the
    // entry's order arrives.
    if (!leader->partyCombatMode()) {
        _game.combat().removeAllScheduled(*leader);
        _feedback.accept(_services);
    } else if (_game.isAutoPaused()) {
        // In combat mode an entry taken during an autopause shows its own
        // pause reason.
        _game.setPauseReason(PauseReason::CombatOrder);
    }
    // A form, an implant mode or a behaviour leaves the orders as they are,
    // and an item for a party member waits until one is picked.
    const bool ordersNothing = ctxAction.form || ctxAction.implant || ctxAction.behavior;
    const bool forPartyMember = ctxAction.item && slotIndex == kHealingSlot && _game.isTSL();
    if (replacesOrders && !ordersNothing && !forPartyMember) {
        _game.replaceOrders(*leader);
    }
    std::function<void()> order;
    // A leader that cannot be commanded takes no power or mine; a form, an
    // implant mode or a behaviour takes effect whatever its state.
    auto queue = [&](std::shared_ptr<Action> action) {
        order = [leader, action]() {
            if (!leader->isCommandable()) {
                return;
            }
            action->setUserAction(true);
            leader->addAction(action);
        };
    };
    if (ctxAction.form) {
        // A form takes effect at once and announces itself.
        leader->setCurrentForm(static_cast<CombatForm>(ctxAction.spell->type));
        _feedback.announce(kFirstFormMessage + static_cast<uint32_t>(ctxAction.spell->type) -
                           static_cast<uint32_t>(SpellType::FormSaberIShiiCho));
    } else if (ctxAction.implant) {
        // So does an implant mode.
        leader->switchImplantMode(ctxAction.implant->mode);
        _feedback.announce(ctxAction.implant->messageStrRef);
    } else if (ctxAction.behavior) {
        // So does a behaviour: the leader fights in its style from now on. The
        // selection asks for its tutorial window and announces itself.
        // An entry of any other style changes nothing and announces an empty
        // line.
        if (auto selection = behaviorSelection(ctxAction.behavior->style, *leader)) {
            leader->setAIStyle(ctxAction.behavior->style);
            _game.requestTutorialWindow(selection->tutorial);
            _feedback.announce(selection->message);
        } else {
            _feedback.announce(std::nullopt);
        }
    } else if (ctxAction.type == ActionType::UseSkill) {
        // A mine from the mines slot is set where the leader stands. Using the
        // kit clears the leader's actions, unless the leader is busy.
        queue(_game.newAction<UseSkillAction>(ctxAction.skill, leader, 0, ctxAction.item));
        order = [leader, queued = std::move(order)]() {
            leader->clearOrdersUnlessBusy();
            queued();
        };
    } else {
        assert((ctxAction.type == ActionType::CastSpellAtObject) && "unexpected action");
        // A leader without a Jedi class casts nothing. A power on the leader
        // asks for its tutorial window the first time, which then casts it.
        bool cast = true;
        if (!ctxAction.item) {
            if (!_game.canMenuCast(*leader, *ctxAction.spell)) {
                order = [this, leader]() { _game.refuseMenuCast(*leader); };
                cast = false;
            } else if (auto tutorial = _game.forcePowerTutorial(*ctxAction.spell);
                       tutorial && _game.requestTutorialWindow(*tutorial, leader->id(), leader->id(),
                                                               static_cast<uint32_t>(ctxAction.spell->type))) {
                cast = false;
            }
        }
        if (cast) {
            if (auto item = ctxAction.item; forPartyMember) {
                // TSL asks whom a healing item is for.
                order = [this, leader, item, spell = ctxAction.spell, replacesOrders]() {
                    selectPartyItemTarget(leader, item, spell, replacesOrders);
                };
            } else if (item) {
                // An item goes out as its use on the leader, a power as its cast.
                order = [this, leader, item, spell = ctxAction.spell]() {
                    _game.useMenuItem(*leader, item, item->spellProperty(spell->type), leader,
                                      menuItemLocation(*leader, *leader));
                };
            } else {
                order = [this, leader, spell = ctxAction.spell]() { _game.sendMenuCast(*leader, spell, leader); };
            }
            debug(LogChannel::GameCombat, "Spell selected: actor=%u spell=%d target=%u", leader->id(), static_cast<int>(ctxAction.spell->type), leader->id());
        }
    }
    if (!leader->partyCombatMode()) {
        _game.combat().clearActions(*leader);
    }
    if (order) {
        order();
    }
    return true;
}

void ActionBar::selectPartyItemTarget(const std::shared_ptr<Creature> &leader, const std::shared_ptr<Item> &item,
                                      const std::shared_ptr<Spell> &spell, bool replacesOrders) {
    Party &party = _game.party();
    // A squad kit treats the party, so there is no one to pick.
    if (party.getSize() == 1 || item->itemType() == Item::kSquadRecoveryItemType) {
        if (canTreatMember(*leader, *item)) {
            if (replacesOrders) {
                _game.replaceOrders(*leader);
            }
            _game.useMenuItem(*leader, item, item->spellProperty(spell->type), leader,
                              menuItemLocation(*leader, *leader));
        }
        return;
    }
    PartyItemTarget target;
    target.item = item;
    target.spell = spell;
    target.replacesOrders = replacesOrders;
    // A place in the party that names no one is not offered.
    for (int i = 0; i < party.getSize(); ++i) {
        if (auto member = party.getMember(i)) {
            target.members.push_back(member->id());
        }
    }
    _partyItemTarget = std::move(target);
}

void ActionBar::usePartyItemOn(int memberIndex) {
    PartyItemTarget target = std::move(*_partyItemTarget);
    cancelPartyItemTarget();
    std::shared_ptr<Creature> leader = _game.party().getLeader();
    std::shared_ptr<Creature> member = _game.party().getMember(memberIndex);
    // An item used up meanwhile is no longer there to use.
    if (!target.item->isRuntimeLive() || !canTreatMember(*member, *target.item)) {
        return;
    }
    // An antidote cures the one who uses it, and a stim does nothing while one
    // of its kind works in the one who uses it, so the member takes either.
    const bool takesItself = target.item->itemType() == Item::kStimItemType || isAntidote(*target.item);
    Creature &user = takesItself ? *member : *leader;
    if (target.replacesOrders) {
        _game.replaceOrders(user);
    }
    _game.useMenuItem(user, target.item, target.item->spellProperty(target.spell->type), member,
                      menuItemLocation(user, *member));
}

void ActionBar::pointAtPartyItemTarget(std::optional<int> memberIndex, bool pointed) {
    if (!_partyItemTarget) {
        return;
    }
    if (pointed) {
        _pointedMember = memberIndex;
    } else if (_pointedMember == memberIndex) {
        _pointedMember.reset();
    }
}

void ActionBar::stepPartyItemTarget(bool previous) {
    if (!_partyItemTarget) {
        return;
    }
    // A place in the party that names no one is stepped over.
    const Party &party = _game.party();
    const int size = party.getSize();
    int index = _pointedMember.value_or(previous ? size : -1);
    for (int i = 0; i < size; ++i) {
        index = previous ? (index > 0 ? index - 1 : size - 1) : (index + 1) % size;
        if (party.getMember(index)) {
            _pointedMember = index;
            return;
        }
    }
}

void ActionBar::usePointedPartyItemTarget() {
    if (!_partyItemTarget) {
        return;
    }
    if (_pointedMember) {
        usePartyItemOn(*_pointedMember);
    } else {
        stepPartyItemTarget(false);
    }
}

void ActionBar::cancelPartyItemTarget() {
    _partyItemTarget.reset();
    _pointedMember.reset();
}

std::string ActionBar::partyItemTargetPrompt() const {
    const bool controller = _game.namesControllerButtons();
    const std::string hint = controller ? _game.tooltipText(kPartyItemTargetCancel, InputEvents::cancelCombat) : _game.getInterfaceText(kPartyItemTargetHint);
    if (!_pointedMember) {
        return _game.getInterfaceText(controller ? kPartyItemTargetCanUse : kPartyItemTargetPrompt) + "\n" + hint;
    }
    std::shared_ptr<Creature> member = _game.party().getMember(*_pointedMember);
    const Item &item = *_partyItemTarget->item;
    const bool usable = item.isRuntimeLive() && canTreatMember(*member, item);
    return _game.getInterfaceText(usable ? kPartyItemTargetCanUse : kPartyItemTargetCannotUse) + " " +
           member->name() + "\n" + hint;
}

void ActionBar::updateNotice() {
    // The prompt takes the box from any announcement, and only the prompt
    // can be clicked.
    if (_partyItemTarget) {
        _feedback.clearAnnouncement();
        _notice->setTextMessage(partyItemTargetPrompt());
        _notice->setDisabled(false);
        _notice->setVisible(true);
    } else if (_feedback.announcing()) {
        _notice->setTextMessage(_feedback.announcementText(_game));
        _notice->setDisabled(true);
        _notice->setVisible(true);
    } else {
        _notice->setVisible(false);
    }
}

static std::string getDescription(const ContextAction &action, const Creature &creature, const Game &game,
                                  ServicesView &services) {
    if (action.implant) {
        return game.getInterfaceText(action.implant->nameStrRef);
    }
    if (action.behavior) {
        return game.getInterfaceText(action.behavior->nameStrRef);
    }
    if (action.type != ActionType::CastSpellAtObject && !(action.type == ActionType::UseSkill && action.item)) {
        return "";
    }

    if (action.item) {
        const std::string &name = action.item->localizedName();
        const int stackSize = action.item->stackSize();
        if (!game.isTSL()) {
            // KotOR labels every item, then counts a stack.
            return withItemCount(str(boost::format("%s (%s)") % name % game.getInterfaceText(kItemEntryLabel)), stackSize);
        }
        // TSL labels a worn item, counts a stack, and shows the entry with its
        // actions hidden.
        std::string text;
        if (action.worn) {
            text = withItemCount(str(boost::format("%s (%s)") % name % game.getInterfaceText(kItemEntryLabel)), stackSize);
        } else {
            text = stackSize >= 2 ? withItemCount(name, stackSize) : name + " ";
        }
        return game.substituteLogTokens(std::move(text));
    }

    return contextActionPowerName(action, services);
}

bool ActionBar::ownsActionControl(const std::string &tag) const {
    return std::any_of(_slots.begin(), _slots.end(), [&](const auto &slot) {
        return slot.action->tag() == tag || slot.up->tag() == tag || slot.down->tag() == tag;
    });
}

std::optional<size_t> ActionBar::currentEntry(const ActionSlot &slot, const Creature &leader) {
    const auto current = std::find_if(slot.actions.begin(), slot.actions.end(), [&leader](const ContextAction &action) {
        return (action.form && static_cast<CombatForm>(action.spell->type) == leader.currentForm()) ||
               (action.implant && action.implant->mode == leader.implantMode()) ||
               (action.behavior && action.behavior->style == leader.aiStyle());
    });
    if (current == slot.actions.end()) {
        return std::nullopt;
    }
    return static_cast<size_t>(current - slot.actions.begin());
}

void ActionBar::update(float dt) {
    _feedback.update(dt);
    std::shared_ptr<Creature> leader = _game.party().getLeader();
    // With no one leading the menus are not filled.
    if (!leader) {
        return;
    }
    Party &party = _game.party();
    // The choice of a party member to use an item on ends when the leader is
    // down or helpless, or anyone leaves the party.
    if (_partyItemTarget) {
        const bool memberLeft = std::any_of(_partyItemTarget->members.begin(), _partyItemTarget->members.end(), [&party](uint32_t id) {
            return std::none_of(party.members().begin(), party.members().end(), [id](const auto &member) {
                return member.creature && member.creature->id() == id;
            });
        });
        if (memberLeft || leader->isDebilitated() || leader->isDead() || leader->isTemporarilyDead()) {
            cancelPartyItemTarget();
        }
    }
    _leaderDown = leader->isDead() || leader->isTemporarilyDead();
    // The item slots offer what the leader can use from what it wears on its
    // arms and belt, unless the area restricts the player, then from the
    // party's inventory: healing kits (and TSL stims) in one, KotOR stims
    // and self-targeted item spells in the other, mine kits in a third.
    _carried.clear();
    if (!_game.module()->area()->playerRestrictMode()) {
        for (int slot : {InventorySlots::leftArm, InventorySlots::rightArm, InventorySlots::belt}) {
            if (auto item = leader->getEquippedItem(slot)) {
                _carried.push_back({item, true});
            }
        }
    }
    for (const auto &item : party.sharedInventoryReceiver(leader)->items()) {
        _carried.push_back({item, false});
    }
    auto addUsableItems = [&](int flags, std::vector<ContextAction> &actions) {
        for (const auto &[item, worn] : _carried) {
            const auto spellType = item->activateSpell();
            if (!spellType || !isLeaderUsableItem(*leader, *item, flags)) {
                continue;
            }
            if (auto spell = _services.game.spells.get(*spellType)) {
                ContextAction entry(item, spell);
                entry.worn = worn;
                entry.availability = itemEntryStatus(_game, *leader, *item, *spell, worn);
                actions.push_back(std::move(entry));
            }
        }
    };
    const bool leaderChanged = leader->id() != _leaderId;
    _leaderId = leader->id();
    if (leaderChanged) {
        _chosenSlot.reset();
    }
    // The slot whose entry the description names: the one the pointer is on,
    // else the one chosen with a controller.
    std::optional<size_t> described;

    for (size_t i = 0; i < _slots.size(); ++i) {
        Slot &guiSlot = _slots[i];
        ActionSlot &slot = guiSlot.slot;
        // The pointer on the slot's frame, its icon or its arrows is on the
        // slot, which hilights its frame and shows its description.
        const bool pointed = _pointedSlot == i || guiSlot.action->isSelected() || guiSlot.up->isSelected() ||
                             guiSlot.down->isSelected();
        if (pointed) {
            described = i;
        }
        guiSlot.button->setSelected(pointed || _chosenSlot == i);
        slot.actions.clear();
        switch (i) {
        case 0: {
            slot.actions = leader->powerMenuActions(std::nullopt, false);
            break;
        }
        case kHealingSlot:
            addUsableItems(LeaderUsableFlags::healing, slot.actions);
            break;
        case kSelfItemSlot:
            addUsableItems(LeaderUsableFlags::self, slot.actions);
            break;
        case kMinesSlot: {
            // Mines: kits the leader can set.
            for (const auto &[item, worn] : _carried) {
                if (isLeaderUsableItem(*leader, *item, LeaderUsableFlags::mines)) {
                    ContextAction entry(SkillType::Demolitions, 0, item);
                    entry.worn = worn;
                    slot.actions.push_back(std::move(entry));
                }
            }
            break;
        }
        case 4: {
            // Behaviours.
            slot.actions = leader->behaviorMenuActions();
            break;
        }
        case 5: {
            // Forms.
            slot.actions = leader->formMenuActions();
            break;
        }
        default:
            break;
        }

        // A slot stays on the entry it was set to; while it no longer offers
        // that entry, it shows its first.
        slot.indexSelected = 0;
        if (guiSlot.selection) {
            auto selected = std::find_if(slot.actions.begin(), slot.actions.end(), [&](const ContextAction &action) {
                return isSameEntry(action, *guiSlot.selection);
            });
            if (selected != slot.actions.end()) {
                slot.indexSelected = static_cast<size_t>(selected - slot.actions.begin());
            }
        }
        if (!slot.actions.empty()) {
            // A slot shows the current form, implant mode or behaviour again
            // when the leader or the current one changes, and whenever it shows
            // another while the pointer is off it, but not while something else
            // has the pointer.
            const auto current = currentEntry(slot, *leader);
            const ContextAction &shown = slot.actions[slot.indexSelected];
            const bool showsMode = shown.form || shown.implant || shown.behavior;
            const bool currentChanged = current && (!guiSlot.current || !isSameEntry(slot.actions[*current], *guiSlot.current));
            if (current && !guiSlot.button->isSelected() &&
                (leaderChanged || (showsMode && (!_pointerLost || currentChanged)))) {
                slot.indexSelected = *current;
                guiSlot.selection = slot.actions[*current];
            }
            guiSlot.current = current ? std::make_optional(slot.actions[*current]) : std::nullopt;
        }
        bool showArrows = slot.actions.size() > 1;
        const gui::Control::Border noFill {};
        guiSlot.up->copyBorderFill(showArrows ? guiSlot.upBorder : noFill);
        guiSlot.up->copyHilightFill(showArrows ? guiSlot.upHilight : noFill);
        guiSlot.down->copyBorderFill(showArrows ? guiSlot.downBorder : noFill);
        guiSlot.down->copyHilightFill(showArrows ? guiSlot.downHilight : noFill);
        guiSlot.blink.update(dt);
        guiSlot.blink.follow(slot, _services);
        // A slot with no entries shows its frame at half strength.
        const float frameAlpha = slot.actions.empty() ? kEmptyActionFrameAlpha : 1.0f;
        guiSlot.button->setBorderAlpha(frameAlpha);
        guiSlot.button->setHilightAlpha(frameAlpha);
    }

    if (_chosenSlot && !offersEntry(*_chosenSlot)) {
        _chosenSlot.reset();
    }
    if (!described) {
        described = _chosenSlot;
    }

    // The description is set only when its text changes, as setting it wraps
    // the text again.
    std::optional<std::string> description;
    if (described && offersEntry(*described)) {
        const ActionSlot &slot = _slots[*described].slot;
        description = getDescription(slot.actions[slot.indexSelected], *leader, _game, _services);
    } else if (!described) {
        description = _givenDescription;
    }

    if (_feedback.active()) {
        description = _feedback.text(_game);
    }
    // An empty description shows nothing, not even its background.
    const bool showDesc = description && !description->empty();
    if (description && *description != _desc->text().text) {
        _desc->setTextMessage(std::move(*description));
    }
    fitDescription();
    _desc->setTextOpacity(_feedback.descriptionOpacity());
    _desc->setVisible(showDesc);
    _descBg->setVisible(showDesc || _boxBelowDescription);
    if (_game.isTSL()) {
        updateNotice();
    }
}

void ActionBar::render() {
    for (const Slot &slot : _slots) {
        const std::vector<ContextAction> &actions = slot.slot.actions;
        if (actions.empty()) {
            continue;
        }

        // The icon fills the slot's icon control, where and as large as the
        // layout has it.
        const gui::Control::Extent &icon = slot.action->extent();
        glm::mat4 transform(1.0f);
        transform = glm::translate(transform, glm::vec3(icon.left, icon.top, 0.0f));
        transform = glm::scale(transform, glm::vec3(icon.width, icon.height, 1.0f));
        // Every slot is greyed while the leader is down; a blinking icon
        // takes the blink's opacity instead.
        const ContextAction &action = actions[slot.slot.indexSelected];
        if (const auto opacity = slot.blink.opacity()) {
            renderContextActionIconWithOpacity(action, transform, *opacity, _services);
        } else {
            renderContextActionIcon(action, transform, action.availability.available() && !_leaderDown, _services);
        }
    }
}

} // namespace game
} // namespace reone
