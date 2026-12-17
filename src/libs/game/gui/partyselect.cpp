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

#include "reone/game/gui/partyselect.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <utility>

#include <boost/format.hpp>
#include <glm/geometric.hpp>

#include "reone/game/d20/class.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/script/runner.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

static constexpr int kPartySelectionTutorial = 41;
// Back is refused while the party is forced on the player.
static constexpr int kBackRefusedStrRef = 42405;

// A forced member can be neither added nor removed, nor can any other member
// who is not selectable; TSL says so differently for a chosen one.
static constexpr int kForcedMemberStrRef = 42406;
static constexpr int kUnselectableMemberStrRef = 42376;
static constexpr int kUnselectableChosenMemberStrRef = 108425;

// TSL refuses party changes in an area that can't be left or while the
// controlled creature isn't the player's own, while the party isn't healthy,
// and while it is in combat.
static constexpr int kChangesRefusedStrRef = 108426;
static constexpr int kChangesRefusedUnhealthyStrRef = 126693;
static constexpr int kChangesRefusedInCombatStrRef = 126692;

// TSL's count of available places names what it counts.
static constexpr int kAvailableStrRef = 1564;

// Done on a screen a script opened asks to confirm the party, differently
// when more members could have been chosen.
static constexpr int kConfirmPartyStrRef = 38328;
static constexpr int kConfirmPartyNotFullStrRef = 38329;

// A member who is available but not selectable shows a faded portrait.
static constexpr float kUnselectablePortraitAlpha = 0.25f;

static constexpr int kMaxFollowerCount = 2;

static constexpr int kStrRefAdd = 38455;
static constexpr int kStrRefRemove = 38456;
// The level line: "Level", the level and the newest class.
static constexpr int kLevelStrRef = 32154;

// KotOR shows a member's dark picture at this good/evil and below.
static constexpr int kDarkPictureGoodEvil = 49;
// TSL's member view shows the member in the clothing body.
static constexpr int kClothingBodyVariation = 1;
static constexpr int kClothingTextureVariation = 1;
// The Handmaiden's disguise shows as her own appearance.
static constexpr int kHandmaidenDisguiseAppearance = 638;
static constexpr int kHandmaidenAppearance = 454;

PartySelection::PartySelection(Game &game, ServicesView &services) :
    GameGUI(game, services) {

    if (game.isTSL()) {
        _resRef = "partyselect_p";
    } else {
        _resRef = "partyselection";
    }
    // TSL's in-game menu has a party page of its own beside the screen a
    // script or the map opens; each takes its buttons for itself.
    _ownGUI = true;
}

void PartySelection::onGUILoaded() {
    loadBackground(BackgroundType::Menu);

    bindControls();
    spreadSharedSlots();

    // A member's button is a plain button: its border and hilight show
    // whether the member is chosen.
    for (int i = 0; i < npcCount(); ++i) {
        getNpcButton(i).setOn(false);
    }
    // TSL's member view is empty until a member is entered.
    if (_game.isTSL()) {
        _controls.LBL_3D->setVisible(false);
    }
    // No button takes the keyboard as the pointer comes onto it, and a member
    // button lights only while it holds the keyboard: pointing at a member
    // changes nothing (see handle).
    followKeyboard(*_gui, {"BTN_BACK", "BTN_ACCEPT", "BTN_DONE"});
    for (int i = 0; i < npcCount(); ++i) {
        getNpcButton(i).setTakesKeyboardOnHover(false);
        getNpcButton(i).setSelectedOnHover(false);
    }

    bindEventHandlers();
}

static bool overlaps(const Control::Extent &a, const Control::Extent &b) {
    const auto shared = Control::intersection(a, b);
    return shared.width > 0 && shared.height > 0;
}

static glm::vec2 middleOf(const Control::Extent &extent) {
    return {static_cast<float>(extent.left) + 0.5f * static_cast<float>(extent.width),
            static_cast<float>(extent.top) + 0.5f * static_cast<float>(extent.height)};
}

// The slots' spacing is that of the two nearest slots of a row, and of the
// two nearest rows; their middle is the middle of the area they cover.
void PartySelection::spreadSharedSlots() {
    const int count = npcCount();
    std::vector<Control::Extent> slots;
    for (int npc = 0; npc < count; ++npc) {
        slots.push_back(_npcButtons[npc]->authoredExtent());
    }
    int stepX = 0;
    int stepY = 0;
    int left = slots.front().left;
    int top = slots.front().top;
    int right = left + slots.front().width;
    int bottom = top + slots.front().height;
    for (const auto &a : slots) {
        left = std::min(left, a.left);
        top = std::min(top, a.top);
        right = std::max(right, a.left + a.width);
        bottom = std::max(bottom, a.top + a.height);
        for (const auto &b : slots) {
            const int dx = std::abs(a.left - b.left);
            const int dy = std::abs(a.top - b.top);
            if (a.top == b.top && dx > 0 && (stepX == 0 || dx < stepX)) {
                stepX = dx;
            }
            if (dy > 0 && (stepY == 0 || dy < stepY)) {
                stepY = dy;
            }
        }
    }
    if (stepX == 0 || stepY == 0) {
        return;
    }
    const glm::vec2 middle {0.5f * static_cast<float>(left + right), 0.5f * static_cast<float>(top + bottom)};
    // The screen's other controls keep their places.
    const std::array<std::shared_ptr<Control>, 18> screenControls {
        _controls.BTN_ACCEPT, _controls.BTN_BACK, _controls.BTN_DONE, _controls.LBL_3D, _controls.LBL_BAR1,
        _controls.LBL_BAR2, _controls.LBL_BAR3, _controls.LBL_BAR4, _controls.LBL_BAR5, _controls.LBL_AVAILABLE,
        _controls.LBL_BEVEL_L, _controls.LBL_BEVEL_M, _controls.LBL_BEVEL_R, _controls.LBL_COUNT,
        _controls.LBL_NAMEBACK, _controls.LBL_NPC_LEVEL, _controls.LBL_NPC_NAME, _controls.LBL_TITLE};
    std::vector<Control::Extent> others;
    for (const auto &control : screenControls) {
        if (control) {
            others.push_back(control->authoredExtent());
        }
    }
    const Control::Extent bounds = _gui->rootControl().authoredExtent();
    bool moved = false;
    for (int npc = 1; npc < count; ++npc) {
        const bool shared = std::any_of(slots.begin(), slots.begin() + npc, [&](const auto &earlier) {
            return overlaps(earlier, slots[npc]);
        });
        if (!shared) {
            continue;
        }
        std::vector<Control::Extent> taken = others;
        for (int other = 0; other < count; ++other) {
            if (other != npc) {
                taken.push_back(slots[other]);
            }
        }
        const auto place = spreadSlot(slots[npc], stepX, stepY, middle, bounds, taken);
        if (!place) {
            continue;
        }
        // The member's button, portrait and not-available overlay move
        // together.
        const int dx = place->left - slots[npc].left;
        const int dy = place->top - slots[npc].top;
        const std::array<std::shared_ptr<Control>, 3> parts {_npcButtons[npc], _charLabels[npc], _naLabels[npc]};
        for (const auto &part : parts) {
            auto extent = part->authoredExtent();
            extent.left += dx;
            extent.top += dy;
            part->setAuthoredExtent(std::move(extent));
        }
        slots[npc] = *place;
        linkMovedSlot(npc, slots);
        moved = true;
    }
    if (moved) {
        _gui->refreshLayout();
    }
}

std::optional<Control::Extent> PartySelection::spreadSlot(const Control::Extent &slot, int stepX, int stepY,
                                                          const glm::vec2 &middle, const Control::Extent &bounds,
                                                          const std::vector<Control::Extent> &taken) {
    const int half = stepX / 2;
    const std::array<std::pair<int, int>, 6> steps {{{stepX, 0}, {-stepX, 0}, {half, stepY}, {-half, stepY}, {half, -stepY}, {-half, -stepY}}};
    std::optional<Control::Extent> best;
    float bestDistance = 0.0f;
    for (const auto &[dx, dy] : steps) {
        Control::Extent place = slot;
        place.left += dx;
        place.top += dy;
        const bool inside = place.left >= bounds.left && place.top >= bounds.top &&
                            place.left + place.width <= bounds.left + bounds.width &&
                            place.top + place.height <= bounds.top + bounds.height;
        if (!inside || std::any_of(taken.begin(), taken.end(), [&place](const auto &other) { return overlaps(other, place); })) {
            continue;
        }
        const float distance = glm::distance(middleOf(place), middle);
        if (!best || distance < bestDistance) {
            best = place;
            bestDistance = distance;
        }
    }
    return best;
}

void PartySelection::linkMovedSlot(int npc, const std::vector<Control::Extent> &slots) {
    using Direction = Control::MoveDirection;
    const int count = static_cast<int>(slots.size());
    const auto &place = slots[npc];
    auto &button = *_npcButtons[npc];
    // Along the row: the nearest slot before and after, or round its ends.
    std::optional<int> before;
    std::optional<int> after;
    std::optional<int> first;
    std::optional<int> last;
    for (int other = 0; other < count; ++other) {
        const auto &slot = slots[other];
        if (other == npc || slot.top != place.top) {
            continue;
        }
        if (slot.left < place.left && (!before || slot.left > slots[*before].left)) {
            before = other;
        }
        if (slot.left > place.left && (!after || slot.left < slots[*after].left)) {
            after = other;
        }
        if (!first || slot.left < slots[*first].left) {
            first = other;
        }
        if (!last || slot.left > slots[*last].left) {
            last = other;
        }
    }
    if (!before) {
        before = last;
    }
    if (!after) {
        after = first;
    }
    if (before && after) {
        button.setMoveTo(Direction::Left, _npcButtons[*before]->id());
        button.setMoveTo(Direction::Right, _npcButtons[*after]->id());
        _npcButtons[*before]->setMoveTo(Direction::Right, button.id());
        _npcButtons[*after]->setMoveTo(Direction::Left, button.id());
    }
    // Up and down: the nearest slot of the nearest row there, or round the
    // bottom and top rows.
    const float middleX = middleOf(place).x;
    const auto nearestInRow = [&](int top) {
        std::optional<int> nearest;
        for (int other = 0; other < count; ++other) {
            if (other == npc || slots[other].top != top) {
                continue;
            }
            if (!nearest || std::abs(middleOf(slots[other]).x - middleX) < std::abs(middleOf(slots[*nearest]).x - middleX)) {
                nearest = other;
            }
        }
        return nearest;
    };
    std::optional<int> above;
    std::optional<int> below;
    std::optional<int> topRow;
    std::optional<int> bottomRow;
    for (int other = 0; other < count; ++other) {
        if (other == npc || slots[other].top == place.top) {
            continue;
        }
        const int top = slots[other].top;
        if (top < place.top && (!above || top > *above)) {
            above = top;
        }
        if (top > place.top && (!below || top < *below)) {
            below = top;
        }
        if (!topRow || top < *topRow) {
            topRow = top;
        }
        if (!bottomRow || top > *bottomRow) {
            bottomRow = top;
        }
    }
    if (const auto up = nearestInRow(above.value_or(bottomRow.value_or(place.top)))) {
        button.setMoveTo(Direction::Up, _npcButtons[*up]->id());
    }
    if (const auto down = nearestInRow(below.value_or(topRow.value_or(place.top)))) {
        button.setMoveTo(Direction::Down, _npcButtons[*down]->id());
    }
}

void PartySelection::bindEventHandlers() {
    _controls.BTN_ACCEPT->setOnClick([this]() {
        onAcceptButtonClick();
    });
    _controls.BTN_DONE->setOnClick([this]() {
        done();
    });
    _controls.BTN_BACK->setOnClick([this]() {
        back();
    });
    // A double click on a member's button, or Return on it, adds or removes
    // the member, entering it first; a single click only enters it (see
    // handle). Each button pulses its hilight frame.
    for (int npc = 0; npc < npcCount(); ++npc) {
        getNpcButton(npc).setHilightPulsing(true, false);
        getNpcButton(npc).setOnClick([this, npc]() {
            if (isSingleClick()) {
                return;
            }
            if (_activeNpc != npc) {
                enterNpc(npc);
            }
            toggleNpc(npc);
        });
    }
}

void PartySelection::prepare(const PartySelectionContext &ctx) {
    // In KotOR the screen opens with the player character leading.
    if (!_game.isTSL()) {
        _game.party().leadWithPlayerCharacter();
    }
    _game.requestTutorialWindow(kPartySelectionTutorial);

    _context = ctx;
    _availableCount = kMaxFollowerCount;

    _added = {};
    _selectable = {};
    for (int i = 0; i < npcCount(); ++i) {
        refreshNpcButton(i);
    }

    // An available member starts chosen when in the party; with forced
    // members, only they start chosen, and they can't be unchosen.
    Party &party = _game.party();
    const bool forcedMode = hasForcedMembers();
    for (int npc = 0; npc < npcCount(); ++npc) {
        if (!party.isMemberAvailable(npc)) {
            continue;
        }
        _selectable[npc] = party.isRosterSelectable({RosterKind::Npc, npc});
        if (forcedMode ? isForced(npc) : party.isMember(npc)) {
            addNpc(npc);
        }
        if (forcedMode && isForced(npc)) {
            _selectable[npc] = false;
        }
    }
    refreshChangesAllowed();
    refreshBackButton();

    // TSL saves the record of each puppet in the world as it stands, before
    // the companions'.
    if (_game.isTSL()) {
        for (int puppet = 0; puppet < static_cast<int>(Party::kMaxPuppetCount); ++puppet) {
            const RosterIdentity identity {RosterKind::Puppet, puppet};
            if (const auto creature = party.rosterCreature(identity)) {
                _game.saveRosterState(identity, *creature);
            }
        }
    }

    for (int i = 0; i < npcCount(); ++i) {
        ToggleButton &BTN_NPC = getNpcButton(i);
        Label &LBL_CHAR = *_charLabels[i];
        Label &LBL_NA = *_naLabels[i];

        // A companion in the world has its record saved as it stands; one
        // with no creature yet is brought into being for its portrait,
        // outside the area.
        const bool existed = static_cast<bool>(party.getAvailableMember(i));
        if (existed) {
            _game.saveNpcState(i);
        }
        auto member = party.getAvailableMember(i, true);
        _materialized[i] = !existed && member;
        // A member not available keeps a button the pointer can enter and
        // click; only its portrait gives way to the not-available overlay.
        BTN_NPC.setDisabled(false);
        BTN_NPC.setVisible(true);
        if (member) {
            // TSL shows the portrait for the companion's good/evil.
            auto portrait = _game.isTSL() ? member->portraitResRefForGoodEvil() : member->basePortraitResRef();
            LBL_CHAR.setBorderFill(std::move(portrait));
            LBL_CHAR.setBorderAlpha(party.isRosterSelectable({RosterKind::Npc, i}) ? 1.0f : kUnselectablePortraitAlpha);
            LBL_NA.setVisible(false);
        } else {
            LBL_CHAR.setBorderFill(std::string());
            LBL_NA.setVisible(true);
        }
    }
    refreshAvailableCount();
    // The screen opens with no member entered; TSL then enters its first
    // available member.
    enterNoOne();
    if (_game.isTSL()) {
        for (int npc = 0; npc < npcCount(); ++npc) {
            if (party.isMemberAvailable(npc)) {
                enterNpc(npc);
                break;
            }
        }
    }
    // KotOR's Accept holds the keyboard as the screen opens, before it
    // hovers what is under the pointer.
    if (!_game.isTSL()) {
        _gui->clearActiveControl();
        _gui->selectActiveControl(*_controls.BTN_ACCEPT);
    }
}

// TSL's first member button takes the keyboard last, which enters the first
// member, available or not, unless the button already held it or that member
// is the one shown.
void PartySelection::hoverOnOpening(glm::ivec2 pointer) {
    GameGUI::hoverOnOpening(pointer);
    if (_game.isTSL()) {
        auto active = _gui->activeControl();
        const bool held = active && &active->get() == &getNpcButton(0);
        _gui->clearActiveControl();
        _gui->selectActiveControl(getNpcButton(0));
        if (!held && _activeNpc != 0) {
            enterNpc(0);
        }
    }
}

void PartySelection::addNpc(int npc) {
    if (!isSupportedNpc(npc) || _added[npc]) {
        return;
    }

    --_availableCount;
    _added[npc] = true;
    refreshNpcButton(npc);
    refreshAvailableCount();
}

bool PartySelection::isSupportedNpc(int npc) const {
    return npc >= 0 && npc < npcCount();
}

int PartySelection::npcCount() const {
    return static_cast<int>(_game.isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount);
}

// Accept adds or removes the active member.
void PartySelection::onAcceptButtonClick() {
    if (refuseChanges()) {
        return;
    }
    if (_activeNpc == -1) {
        return;
    }
    toggleNpc(_activeNpc);
}

bool PartySelection::isForced(int npc) const {
    return npc == _context.forceNpc1 || npc == _context.forceNpc2;
}

bool PartySelection::hasForcedMembers() const {
    return isSupportedNpc(_context.forceNpc1) || isSupportedNpc(_context.forceNpc2);
}

bool PartySelection::backRefused() const {
    return (hasForcedMembers() || _context.openedByScript) && !(_game.isTSL() && _context.allowCancel);
}

bool PartySelection::refuseChanges() {
    if (_changesAllowed) {
        return false;
    }
    _game.showMessagePopup(_services.resource.strings.getText(_changesRefusedStrRef));
    return true;
}

void PartySelection::refreshChangesAllowed() {
    _changesAllowed = true;
    if (!_game.isTSL() || _context.openedByScript) {
        return;
    }
    const Party &party = _game.party();
    auto player = party.player();
    if (_game.module()->area()->isUnescapable() || (player && !player->isPlayerCreated())) {
        _changesAllowed = false;
        _changesRefusedStrRef = kChangesRefusedStrRef;
    } else if (!party.isReadyToTravel()) {
        _changesAllowed = false;
        _changesRefusedStrRef = kChangesRefusedUnhealthyStrRef;
    } else if (party.isInCombat()) {
        _changesAllowed = false;
        _changesRefusedStrRef = kChangesRefusedInCombatStrRef;
    }
}

void PartySelection::toggleNpc(int npc) {
    if (refuseChanges()) {
        return;
    }
    if (!isSupportedNpc(npc)) {
        return;
    }
    if (!_selectable[npc]) {
        int strRef = kUnselectableMemberStrRef;
        if (isForced(npc)) {
            strRef = kForcedMemberStrRef;
        } else if (_game.isTSL() && _added[npc]) {
            strRef = kUnselectableChosenMemberStrRef;
        }
        _game.showMessagePopup(_services.resource.strings.getText(strRef));
        return;
    }
    if (_added[npc]) {
        removeNpc(npc);
    } else if (_availableCount > 0) {
        addNpc(npc);
    }
    refreshAcceptButton(!_added[npc]);
}

// A release keeps its count of clicks while it is handled, for the click it
// gives. The primary button pressed on a member's button enters that member
// and gives the button the keyboard, and the keyboard coming onto one enters
// it; the pointer passing over members on its way to Accept enters none of
// them, and Return then still acts on the member entered.
bool PartySelection::handle(const input::Event &event) {
    switch (event.type) {
    case input::EventType::MouseButtonUp: {
        _releaseClicks = event.button.clicks;
        const bool handled = GameGUI::handle(event);
        _releaseClicks = 0;
        return handled;
    }
    case input::EventType::MouseButtonDown: {
        const auto pointed = event.button.button == input::MouseButton::Left ? pointedNpc() : std::nullopt;
        const bool handled = GameGUI::handle(event);
        if (pointed) {
            _gui->selectActiveControl(getNpcButton(*pointed));
            enterNpc(*pointed);
        }
        return handled;
    }
    case input::EventType::KeyDown: {
        if (event.key.code == input::KeyCode::Escape) {
            playClickSound();
            back();
            return true;
        }
        const auto before = keyboardNpc();
        const bool handled = GameGUI::handle(event);
        if (const auto after = keyboardNpc(); after && after != before) {
            enterNpc(*after);
        }
        return handled;
    }
    default:
        return GameGUI::handle(event);
    }
}

// A screen a script opened asks first whether this is the party wanted,
// unless no member could be chosen or both places are forced; it asks
// differently when more members could have been chosen.
void PartySelection::done() {
    if (_context.openedByScript) {
        int selectable = 0;
        int forced = 0;
        int chosen = 0;
        for (int npc = 0; npc < npcCount(); ++npc) {
            selectable += _selectable[npc] ? 1 : 0;
            forced += isForced(npc) ? 1 : 0;
            chosen += _added[npc] ? 1 : 0;
        }
        if (selectable > 0 && forced != kMaxFollowerCount) {
            const int strRef = selectable >= kMaxFollowerCount && chosen < kMaxFollowerCount ? kConfirmPartyNotFullStrRef : kConfirmPartyStrRef;
            _game.showConfirmPopup(_services.resource.strings.getText(strRef), [this]() {
                acceptParty();
            });
            return;
        }
    }
    acceptParty();
}

// With changes refused, the party stays as it is.
void PartySelection::acceptParty() {
    std::vector<int> selectedNpcs;
    for (int npc = 0; npc < npcCount(); ++npc) {
        if (_changesAllowed ? _added[npc] : _game.party().isMember(npc)) {
            selectedNpcs.push_back(npc);
        }
    }
    PerNpc<bool> wasMember {};
    for (int npc = 0; npc < npcCount(); ++npc) {
        wasMember[npc] = _game.party().isMember(npc);
    }
    _game.reconcilePartySelection(selectedNpcs);
    // A companion that left the party goes with the screen.
    for (int npc = 0; npc < npcCount(); ++npc) {
        if (wasMember[npc] && !_game.party().isMember(npc)) {
            _materialized[npc] = true;
        }
    }
    releaseMaterialized();
    _game.closePartySelection();
    runExitScript(_context.openedByScript);
    endScriptOpened();
}

void PartySelection::back() {
    if (backRefused()) {
        _game.showMessagePopup(_services.resource.strings.getText(kBackRefusedStrRef));
        return;
    }
    releaseMaterialized();
    _game.closePartySelection();
    runExitScript(false);
    endScriptOpened();
}

// TSL's selection sets the script variable as it runs its exit script: 1
// when a screen a script opened was accepted and 0 for any other close.
// KotOR's leaves it.
void PartySelection::runExitScript(bool scriptOpenedAccepted) {
    if (_context.exitScript.empty()) {
        return;
    }
    if (_game.isTSL()) {
        _game.scriptRunner().setRunScriptVar(scriptOpenedAccepted ? 1 : 0);
    }
    _runningExitScript = true;
    _game.scriptRunner().run(_context.exitScript);
    _runningExitScript = false;
}

// A selection a script opened lifts the player's pause as it closes, and
// closes with the sound of the party accepted.
void PartySelection::endScriptOpened() {
    if (!_context.openedByScript) {
        return;
    }
    if (_game.isPausedAtFrameEnd()) {
        _game.setPaused(false, PauseReason::Player);
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getPanelRemoved());
}

void PartySelection::clearSelection() {
    releaseMaterialized();
    releaseMemberModel();
    GameGUI::clearSelection();
}

// Leaving the screen destroys each companion it brought into being that did
// not join the party, and each that left the party.
void PartySelection::releaseMaterialized() {
    for (int npc = 0; npc < npcCount(); ++npc) {
        if (_materialized[npc] && !_game.party().isMember(npc)) {
            _game.killRosterCreature({RosterKind::Npc, npc});
        }
        _materialized[npc] = false;
    }
}

// KotOR names the count in a label beside it; TSL's one label holds both.
void PartySelection::refreshAvailableCount() {
    const bool tsl = _game.isTSL();
    const std::string label = tsl ? _services.resource.strings.getText(kAvailableStrRef) : "";
    _controls.LBL_COUNT->setTextMessage(availableCountText(_availableCount, tsl, label));
}

void PartySelection::refreshAcceptButton(bool add) {
    auto &accept = *_controls.BTN_ACCEPT;
    accept.setTextMessage(_services.resource.strings.getText(add ? kStrRefAdd : kStrRefRemove));
    const bool disabled = (add && _availableCount == 0) || !_changesAllowed;
    refreshButtonLook(accept, disabled);
}

void PartySelection::refreshBackButton() {
    refreshButtonLook(*_controls.BTN_BACK, backRefused());
}

void PartySelection::refreshButtonLook(Button &button, bool disabled) {
    if (_game.isTSL()) {
        button.setTextColor(disabled ? kTSLColorNewGreen : kTSLColorNewText);
        button.setBorderColor(disabled ? kTSLColorDisabledText : kTSLColorNewGreen);
    } else {
        button.setTextColor(disabled ? kK1ColorDisabledText : kK1ColorBlue);
        button.setBorderColor(disabled ? kColorDisabledIcon : kColorWhite);
    }
}

void PartySelection::removeNpc(int npc) {
    ++_availableCount;
    _added[npc] = false;
    refreshNpcButton(npc);
    refreshAvailableCount();
}

// KotOR frames a chosen member in green and shows no border for the others,
// whose hilight is yellow; TSL keeps its green border for the others, with
// the plain text colour as hilight, and gives a chosen one the disabled
// colour with the highlight colour.
void PartySelection::refreshNpcButton(int npc) {
    ToggleButton &button = getNpcButton(npc);
    const bool chosen = _added[npc];
    if (_game.isTSL()) {
        button.setBorderAlpha(1.0f);
        button.setBorderColor(chosen ? kTSLColorDisabledText : kTSLColorNewGreen);
        button.setHilightColor(chosen ? kTSLColorNewHighlight : kTSLColorNewText);
    } else {
        button.setBorderAlpha(chosen ? 1.0f : 0.0f);
        if (chosen) {
            button.setBorderColor(kColorGreen);
        }
        button.setHilightColor(chosen ? kColorGreen : kGUIColorHilight);
    }
}

std::string PartySelection::availableCountText(int count, bool tsl, const std::string &label) {
    std::string result = std::to_string(count);
    if (tsl) {
        result += " " + label;
    }
    return result;
}

std::optional<int> PartySelection::npcOfButton(const std::string &tag) const {
    for (int npc = 0; npc < npcCount(); ++npc) {
        if (tag == "BTN_NPC" + std::to_string(npc)) {
            return npc;
        }
    }
    return std::nullopt;
}

std::optional<int> PartySelection::pointedNpc() const {
    for (int npc = npcCount() - 1; npc >= 0; --npc) {
        if (_npcButtons[npc] && _gui->isPointerOver(*_npcButtons[npc])) {
            return npc;
        }
    }
    return std::nullopt;
}

std::optional<int> PartySelection::keyboardNpc() const {
    const auto active = _gui->activeControl();
    return active ? npcOfButton(active->get().tag()) : std::nullopt;
}

void PartySelection::onClick(const std::string &control) {
    if (isSingleClick() && npcOfButton(control)) {
        return;
    }
    GameGUI::onClick(control);
}

void PartySelection::enterNpc(int npc) {
    auto &name = *_controls.LBL_NPC_NAME;
    auto &level = *_controls.LBL_NPC_LEVEL;
    auto &view = *_controls.LBL_3D;
    Party &party = _game.party();
    if (!party.isMemberAvailable(npc)) {
        enterNoOne();
        return;
    }
    _activeNpc = npc;
    name.setVisible(true);
    level.setVisible(true);
    auto member = party.getAvailableMember(npc);
    if (!member) {
        name.setTextMessage("");
        level.setTextMessage("");
        view.setVisible(false);
        refreshAcceptButton(true);
        releaseMemberModel();
        return;
    }
    name.setTextMessage(member->name());
    const auto &classLevels = member->attributes().classLevels();
    const std::string className = classLevels.empty() ? std::string() : classLevels.back().first->name();
    level.setTextMessage(str(boost::format("%s %d %s") %
                             _services.resource.strings.getText(kLevelStrRef) %
                             member->attributes().getAggregateLevel() %
                             className));
    view.setVisible(true);
    if (_game.isTSL()) {
        showMemberModel(*member);
    } else {
        view.setBorderFill(memberPicture(*member));
    }
    refreshAcceptButton(!_added[npc]);
}

void PartySelection::enterNoOne() {
    _activeNpc = -1;
    _controls.LBL_NPC_NAME->setVisible(false);
    _controls.LBL_NPC_LEVEL->setVisible(false);
    _controls.LBL_3D->setVisible(false);
    releaseMemberModel();
    refreshAcceptButton(true);
}

std::string PartySelection::memberPicture(const Creature &member) const {
    const std::string picture = member.basePortraitResRef() + "3";
    if (member.goodEvil() <= kDarkPictureGoodEvil && _services.resource.textures.get(picture + "e", TextureUsage::GUI)) {
        return picture + "e";
    }
    return picture;
}

void PartySelection::showMemberModel(const Creature &member) {
    // Without the views' light there is no view to show the member in, so
    // none is made, and the one shown before goes.
    if (!creatureViewLight()) {
        releaseMemberModel();
        return;
    }
    auto &sceneGraph = emptyViewGraph(kScenePartySelect);
    auto creature = memberCreature(sceneGraph, member);
    showCreatureView(*_controls.LBL_3D, sceneGraph, *creature, member.goodEvil(), member.tag(), true);
}

std::shared_ptr<Creature> PartySelection::memberCreature(ISceneGraph &sceneGraph, const Creature &member) const {
    auto creature = _game.newPresentationCreature(sceneGraph.name());
    creature->setFacing(-glm::half_pi<float>());
    CreaturePresentation presentation;
    presentation.gender = static_cast<int>(member.gender());
    presentation.appearance = member.appearance() == kHandmaidenDisguiseAppearance ? kHandmaidenAppearance : member.appearance();
    presentation.bodyVariation = kClothingBodyVariation;
    presentation.textureVariation = kClothingTextureVariation;
    creature->setPresentation(presentation);
    creature->setGoodEvil(member.goodEvil());
    creature->loadAppearance();
    // The view's poses are not in every model. One without them stands idle.
    creature->updateModelAnimation();
    return creature;
}

void PartySelection::releaseMemberModel() {
    if (!_game.isTSL()) {
        return;
    }
    releaseView(*_controls.LBL_3D, kScenePartySelect);
}

} // namespace game

} // namespace reone
