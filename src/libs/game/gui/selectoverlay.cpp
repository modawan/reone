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

#include "reone/game/gui/selectoverlay.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/doorsaber.h"
#include "reone/game/action/unlockobject.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/useskill.h"
#include "reone/game/contextorder.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/font.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kOffsetToReticle = 8;
static constexpr int kTitleBarWidth = 250;
static constexpr int kTitleBarPadding = 6;
static constexpr int kHealthBarHeight = 6;
static constexpr float kObjectTitleScale = 2.0f / 3.0f;
static constexpr float kMenuHeight = 1.75f;
static constexpr float kTallMenuHeight = 2.0f;
static constexpr float kMenuHoverHoldSeconds = 0.5f;
static constexpr int kEmptyStrRef = 125550;
static constexpr int kNothingStrRef = 125551;
static constexpr int kActionBarMargin = 3;
static constexpr int kActionBarPadding = 3;
static constexpr int kActionWidth = 35;
static constexpr int kActionHeight = 59;
static constexpr int kActionArrowHeight = (kActionHeight - kActionWidth) / 2;
// The hover reticle shows only this many pixels inside the edges of the HUD's
// arrow margin. Nearer the edges a selected target shows an arrow this size
// instead of its reticle.
static constexpr float kReticleEdge = 32.0f;
// The hover reticle is drawn at this opacity.
static constexpr float kHoverReticleAlpha = 0.5f;

// A reticle's sizes in pixels, hover or selected: near, and far for a
// creature and for anything else.
static constexpr int kReticleNearSize = 64;
static constexpr int kReticleFarCreatureSize = 16;
static constexpr int kReticleFarSize = 32;
// The distances in metres within which a reticle shows its near size, and
// beyond which its far size: TSL shrinks it sooner for anything but a creature.
static constexpr double kReticleNearDistance = 5.0;
static constexpr double kReticleFarDistance = 30.0;
static constexpr double kReticleFarDistanceTSL = 10.0;
// The combat reticle swells by this many pixels on a new hostile target, and
// shrinks back over this many seconds.
static constexpr int kCombatReticleSwell = 64;
static constexpr float kCombatReticleSwellSeconds = 0.5f;
// A menu over a target behind the camera keeps this many pixels from where
// the target projects.
static constexpr float kMenuPointSpacing = 32.0f;

// A reticle, hover or selected, is 64 pixels across within 5 metres of the
// leader and shrinks steadily to its far size: 16 pixels at 30 metres for a
// creature, 32 pixels for anything else, reached at 10 metres in TSL and at
// 30 in KotOR.
static int reticleSize(bool creature, bool tsl, float distance2) {
    const double farDistance = !creature && tsl ? kReticleFarDistanceTSL : kReticleFarDistance;
    const int farSize = creature ? kReticleFarCreatureSize : kReticleFarSize;
    const double distance = std::sqrt(static_cast<double>(distance2));
    if (distance >= farDistance) {
        return farSize;
    }
    if (distance <= kReticleNearDistance) {
        return kReticleNearSize;
    }
    const double span = farDistance - kReticleNearDistance;
    return kReticleNearSize - static_cast<int>((distance - kReticleNearDistance) / span * (kReticleNearSize - farSize));
}

// A trap the leader knows about, flagged or found by it, that is hostile to it.
template <class TrappedObject>
static bool isKnownHostileTrap(const TrappedObject &object, const Creature &leader) {
    const TrapDetection &detection = object.trapDetection();
    return object.isTrapped() && object.isTrapHostileTo(leader) &&
           (detection.flagged || detection.isDetectedBy(leader.id()));
}

// A target, pointed at or selected, is hostile when it is a hostile creature,
// a door or placeable whose trap is hostile to the leader and known to it, a
// placeable of a hostile appearance that regards the leader at 10 or less, or
// a mine hostile to the leader.
static bool isHoverHostile(const Object &object, const Creature &leader, const Module &module, const Game &game) {
    switch (object.type()) {
    case ObjectType::Creature:
        return module.isHostileToPartyLeader(static_cast<const Creature &>(object));
    case ObjectType::Door:
        return isKnownHostileTrap(static_cast<const Door &>(object), leader);
    case ObjectType::Placeable: {
        const auto &placeable = static_cast<const Placeable &>(object);
        return isKnownHostileTrap(placeable, leader) ||
               (placeable.isHostileAppearance() && isEnemyReputation(getObjectReputation(placeable, leader, game)));
    }
    case ObjectType::Trigger:
        return static_cast<const Trigger &>(object).isTrapHostileTo(leader);
    default:
        return false;
    }
}

// A slot of two or more entries scrolls to the previous or next one,
// wrapping, sounds it, and is set to it. A slot showing its first entry
// because it does not offer the one it is set to scrolls from that first
// entry.
static void cycleActionSlot(ActionSlot &slot, std::optional<EntryIdentity> &selection, bool previous, ActionMenuFeedback &feedback, ServicesView &services) {
    if (slot.actions.size() < 2)
        return;

    feedback.scroll(services);
    if (previous) {
        if (slot.indexSelected == 0) {
            slot.indexSelected = static_cast<uint32_t>(slot.actions.size() - 1);
        } else {
            --slot.indexSelected;
        }
    } else if (++slot.indexSelected == slot.actions.size()) {
        slot.indexSelected = 0;
    }
    selection = EntryIdentity(slot.actions[slot.indexSelected]);
}

SelectionOverlay::SelectionOverlay(
    Game &game,
    ServicesView &services) :
    _game(game),
    _services(services) {
    _actionSlots.resize(kNumActionSlots);
    layOutColumns({});
}

void SelectionOverlay::init(const LayoutControls &controls, const std::array<ColumnControls, kNumActionSlots> &columns) {
    layOutColumns(columns);
    _arrowMargin = controls.arrowMargin;
    _healthBackground = controls.healthBackground;
    _nameControl = controls.name;
    _nameBackgroundControl = controls.nameBackground;
    _healthBarControl = controls.healthBar;
    _menuBackgroundControl = controls.menuBackground;
    _pauseButtonControl = controls.pauseButton;
    _friendlyReticle = _services.resource.textures.get("friendlyreticle", TextureUsage::GUI);
    _friendlyReticle2 = _services.resource.textures.get("friendlyreticle2", TextureUsage::GUI);
    _hostileReticle = _services.resource.textures.get("hostilereticle", TextureUsage::GUI);
    _hostileReticle2 = _services.resource.textures.get("hostilereticle2", TextureUsage::GUI);
    _combatReticle = _services.resource.textures.get("combatreticle", TextureUsage::GUI);
    _friendlyArrow = _services.resource.textures.get("friendlyarrow", TextureUsage::GUI);
    _hostileArrow = _services.resource.textures.get("hostilearrow", TextureUsage::GUI);
    _friendlyScroll = _services.resource.textures.get("lbl_miscroll_f", TextureUsage::GUI);
    _hostileScroll = _services.resource.textures.get("lbl_miscroll_h", TextureUsage::GUI);
    _hilightedScroll = _services.resource.textures.get("lbl_miscroll_hi", TextureUsage::GUI);
    _actionArrow = _services.resource.textures.get("lbl_miarr_1", TextureUsage::GUI);
    _hilightedActionArrow = _services.resource.textures.get("lbl_miarr_2", TextureUsage::GUI);
    _friendBar = _services.resource.textures.get("friend_bar", TextureUsage::GUI);
    _enemyBar = _services.resource.textures.get("enemy_bar", TextureUsage::GUI);
    _poisonBar = _services.resource.textures.get("poison_bar", TextureUsage::GUI);
    _reticleHeight = _friendlyReticle2->height();
}

// The columns stand as the HUD's layout places the target menu's frames,
// arrows and icons, from the top left of them all.
void SelectionOverlay::layOutColumns(const std::array<ColumnControls, kNumActionSlots> &columns) {
    const bool laidOut = std::all_of(columns.begin(), columns.end(), [](const ColumnControls &column) {
        return column.frame && column.previous && column.next && column.icon;
    });
    if (!laidOut) {
        for (int i = 0; i < kNumActionSlots; ++i) {
            const int left = i * (kActionWidth + kActionBarMargin);
            _columns[i] = ColumnLayout {
                {left, 0, kActionWidth, kActionHeight},
                {left, 0, kActionWidth, kActionArrowHeight},
                {left, kActionHeight - kActionArrowHeight, kActionWidth, kActionArrowHeight},
                {left, kActionArrowHeight, kActionWidth, kActionWidth}};
        }
        _columnsSize = {kNumActionSlots * kActionWidth + (kNumActionSlots - 1) * kActionBarMargin, kActionHeight};
        _columnsTop.reset();
        return;
    }
    const auto authored = [](const gui::Control &control) {
        const auto &extent = control.authoredExtent();
        return glm::ivec4(extent.left, extent.top, extent.width, extent.height);
    };
    glm::ivec2 origin {std::numeric_limits<int>::max()};
    glm::ivec2 end {std::numeric_limits<int>::min()};
    for (const auto &column : columns) {
        for (const auto *part : {column.frame.get(), column.previous.get(), column.next.get(), column.icon.get()}) {
            const glm::ivec4 rect = authored(*part);
            origin = glm::min(origin, glm::ivec2(rect.x, rect.y));
            end = glm::max(end, glm::ivec2(rect.x + rect.z, rect.y + rect.w));
        }
    }
    const auto fromOrigin = [&](const gui::Control &control) {
        const glm::ivec4 rect = authored(control);
        return glm::ivec4(rect.x - origin.x, rect.y - origin.y, rect.z, rect.w);
    };
    for (int i = 0; i < kNumActionSlots; ++i) {
        const auto &column = columns[i];
        _columns[i] = ColumnLayout {fromOrigin(*column.frame), fromOrigin(*column.previous), fromOrigin(*column.next), fromOrigin(*column.icon)};
    }
    _columnsSize = end - origin;
    _columnsTop = origin.y;
}

// The columns stand centred on the menu's point, a margin above the reticle.
glm::vec4 SelectionOverlay::getColumnScreenRect(const glm::ivec4 &part) const {
    const GraphicsOptions &opts = _game.options().graphics;
    const float scale = layoutScale();
    const float left = opts.width * _menuScreenCoords.x - _columnsSize.x * scale / 2.0f + _menuOffset.x;
    const float top = opts.height * (1.0f - _menuScreenCoords.y) - (_reticleHeight / 2.0f + _columnsSize.y + kOffsetToReticle + kActionBarMargin) * scale + _menuOffset.y;
    return {left + part.x * scale, top + part.y * scale, part.z * scale, part.w * scale};
}

// A point on the screen, as glm::project gives it, moved to the nearest
// whole pixel. The menu and the reticles stand on one, as the game places
// them, so a menu's parts and its reticle move together.
static glm::vec3 onWholePixels(const glm::vec3 &coords, const GraphicsOptions &opts) {
    const float width = static_cast<float>(opts.width);
    const float height = static_cast<float>(opts.height);
    return {std::round(coords.x * width) / width, 1.0f - std::round((1.0f - coords.y) * height) / height, coords.z};
}

// Each part's edges are rounded from the menu's origin, rounded once, so the
// parts keep their places on one another on whole pixels.
glm::ivec4 SelectionOverlay::getColumnPixelRect(const glm::ivec4 &part) const {
    const glm::vec4 origin = getColumnScreenRect(glm::ivec4(0));
    const float left = std::round(origin.x);
    const float top = std::round(origin.y);
    const float scale = layoutScale();
    const int partLeft = static_cast<int>(std::lround(left + part.x * scale));
    const int partTop = static_cast<int>(std::lround(top + part.y * scale));
    const int partRight = static_cast<int>(std::lround(left + (part.x + part.z) * scale));
    const int partBottom = static_cast<int>(std::lround(top + (part.y + part.w) * scale));
    return {partLeft, partTop, partRight - partLeft, partBottom - partTop};
}

static bool rectContains(const glm::vec4 &rect, float x, float y) {
    return x >= rect.x && y >= rect.y && x < rect.x + rect.z && y < rect.y + rect.w;
}

// The smallest rectangle holding both.
static glm::vec4 rectUnion(const glm::vec4 &a, const glm::vec4 &b) {
    const float left = std::min(a.x, b.x);
    const float top = std::min(a.y, b.y);
    return {left, top, std::max(a.x + a.z, b.x + b.z) - left, std::max(a.y + a.w, b.y + b.w) - top};
}

// A column takes the pointer over its frame and over its arrows and icon,
// which may stand a little past the frame, as KotOR's lower arrows do by one
// unit.
glm::vec4 SelectionOverlay::getColumnScreenBounds(int index) const {
    const ColumnLayout &column = _columns[index];
    glm::vec4 bounds = getColumnScreenRect(column.frame);
    for (const auto &part : {column.previous, column.next, column.icon}) {
        bounds = rectUnion(bounds, getColumnScreenRect(part));
    }
    return bounds;
}

SelectionOverlay::ActionBand SelectionOverlay::getColumnBand(int index, float x, float y) const {
    const ColumnLayout &column = _columns[index];
    if (rectContains(getColumnScreenRect(column.previous), x, y)) {
        return ActionBand::Previous;
    }
    if (rectContains(getColumnScreenRect(column.next), x, y)) {
        return ActionBand::Next;
    }
    if (rectContains(getColumnScreenRect(column.icon), x, y)) {
        return ActionBand::Icon;
    }
    return ActionBand::None;
}

bool SelectionOverlay::handle(const input::Event &event) {
    switch (event.type) {
    case input::EventType::MouseMotion:
        return handleMouseMotion(event.motion);
    case input::EventType::MouseButtonDown:
        return handleMouseButtonDown(event.button);
    case input::EventType::MouseWheel:
        return handleMouseWheel(event.wheel);
    default:
        return false;
    }
}

void SelectionOverlay::clearHover() {
    _selectedActionSlot = -1;
    _hilightedActionBand = ActionBand::None;
}

// A target with no actions shows no columns.
bool SelectionOverlay::columnsShown() const {
    return _selectedObject && _hasActions;
}

bool SelectionOverlay::handleMouseMotion(const input::MouseMotionEvent &event) {
    pointMenuAt(glm::ivec2(event.x, event.y));
    return hoverAt(event.x, event.y);
}

// The pointer reaches the menu where the HUD gives it to the menu, not where
// a HUD control under the gaps of its columns takes it, in play and in a
// conversation that leaves the HUD the pointer alike.
TargetMenuPart SelectionOverlay::pointedPartAt(int x, int y) const {
    if (_hudHoldsPointer && _hudHoldsPointer(x, y)) {
        return TargetMenuPart::None;
    }
    return partAt(x, y);
}

void SelectionOverlay::pointMenuAt(const glm::ivec2 &pointer) {
    _menuPointer = pointer;
    _pointerOnMenu = pointedPartAt(pointer.x, pointer.y) != TargetMenuPart::None;
}

bool SelectionOverlay::hoverAt(float x, float y) {
    clearHover();

    // Columns not shown take no pointer.
    if (!columnsShown() || !_menuShown)
        return false;

    // The pointer anywhere on a column, its frame, arrows or icon, is on it.
    for (int i = 0; i < kNumActionSlots; ++i) {
        if (rectContains(getColumnScreenBounds(i), x, y)) {
            _selectedActionSlot = i;
            _hilightedActionBand = getColumnBand(i, x, y);
            return true;
        }
    }

    return false;
}

bool SelectionOverlay::handleMouseButtonDown(const input::MouseButtonEvent &event) {
    if (event.button != input::MouseButton::Left)
        return false;
    // The press is on the column under the pointer as it is made, whether or
    // not the pointer moved since the menu last moved or appeared.
    hoverAt(event.x, event.y);
    pointMenuAt(glm::ivec2(event.x, event.y));
    if (!columnsShown() || _selectedActionSlot == -1 || _selectedActionSlot >= _actionSlots.size())
        return false;

    ActionSlot &slot = _actionSlots[_selectedActionSlot];

    if (!rectContains(getColumnScreenBounds(_selectedActionSlot), event.x, event.y))
        return false;

    // A press on the frame between the arrows and the icon does nothing, and
    // so does one on the arrows of a column of fewer than two entries, which
    // shows none.
    ActionBand band = getColumnBand(_selectedActionSlot, event.x, event.y);
    if ((band == ActionBand::Previous || band == ActionBand::Next) && slot.actions.size() < 2) {
        band = ActionBand::None;
    }
    if (band == ActionBand::None) {
        return true;
    }
    if (band == ActionBand::Icon) {
        useColumn(_selectedActionSlot);
        return true;
    }
    turnColumn(_selectedActionSlot, band == ActionBand::Previous);
    return true;
}

void SelectionOverlay::turnColumn(int index, bool previous) {
    if (!columnsShown() || index < 0 || index >= kNumActionSlots) {
        return;
    }
    // The arrows end the choice of a party member to use an item on.
    _game.cancelPartyItemTarget();
    cycleActionSlot(_actionSlots[index], _selections[_selectionGroup][index], previous, _feedback, _services);
    _game.requestAutoPause(AutoPauseReason::ActionMenu);
    _game.requestTutorialWindow(kActionMenuTutorial);
}

bool SelectionOverlay::offersEntry(int index) const {
    return columnsShown() && index >= 0 && index < kNumActionSlots && !_actionSlots[index].actions.empty();
}

bool SelectionOverlay::isForHostileCreature() const {
    return columnsShown() && _selectionGroup == SelectionGroup::HostileCreature;
}

void SelectionOverlay::selectEntry(int index, size_t entry) {
    if (!offersEntry(index) || entry >= _actionSlots[index].actions.size()) {
        return;
    }
    _actionSlots[index].indexSelected = entry;
    _selections[_selectionGroup][index] = EntryIdentity(_actionSlots[index].actions[entry]);
}

std::string SelectionOverlay::entryName(const ContextAction &entry) const {
    return _selectedObject ? targetEntryName(entry, *_selectedObject, _game, _services) : std::string();
}

bool SelectionOverlay::useColumn(int index, bool replacesOrders) {
    if (index < 0 || index >= kNumActionSlots) {
        return false;
    }
    // A column's key ends the choice of a party member to use an item on,
    // whether or not the menu shows, and so does the entry.
    _game.cancelPartyItemTarget();
    if (!columnsShown()) {
        return false;
    }
    // With the alternate actions key held, all the leader's actions are
    // cleared first.
    if (_game.alternateActionsHeld() && _clearAll) {
        _clearAll();
    }

    ActionSlot &slot = _actionSlots[index];
    return slot.indexSelected < slot.actions.size() && takeEntry(slot.actions[slot.indexSelected], replacesOrders);
}

void SelectionOverlay::queueAttack() {
    if (!isForHostileCreature()) {
        return;
    }
    // The attack stands in the first column.
    auto &entries = _actionSlots[0].actions;
    const auto attack = std::find_if(entries.begin(), entries.end(), [](const ContextAction &entry) {
        return entry.type == ActionType::AttackObject;
    });
    if (attack != entries.end()) {
        takeEntry(*attack, false);
    }
}

bool SelectionOverlay::takeEntry(ContextAction &entry, bool replacesOrders) {
    std::shared_ptr<Creature> leader(_game.party().getLeader());
    if (!leader)
        return false;

    std::shared_ptr<Area> area(_game.module()->area());
    auto selectedObject = area->selectedObject();
    if (!selectedObject)
        return false;

    const auto outcome = giveContextOrder(_game, _services, leader, selectedObject, entry, _selectedHostile, [&]() {
        _feedback.accept(_services);
        if (replacesOrders) {
            _game.replaceOrders(*leader);
        }
    });
    if (!outcome.available) {
        _feedback.reject(outcome.reason, _game, _services);
    }
    return outcome.available;
}

void SelectionOverlay::stepColumn(int index) {
    if (!columnsShown() || index < 0 || index >= kNumActionSlots) {
        return;
    }
    cycleActionSlot(_actionSlots[index], _selections[_selectionGroup][index], false, _feedback, _services);
}

bool SelectionOverlay::handleMouseWheel(const input::MouseWheelEvent &event) {
    // The wheel turns the column under the pointer as it turns, whether or
    // not the pointer moved since the menu last moved or appeared; in the
    // gaps of the columns' block it turns nothing, and the camera stays as it
    // is.
    const glm::ivec2 pointer = _game.pointerPosition();
    pointMenuAt(pointer);
    if (!hoverAt(pointer.x, pointer.y)) {
        return pointedPartAt(pointer.x, pointer.y) == TargetMenuPart::Actions;
    }
    if (!columnsShown() || _selectedActionSlot == -1 || _selectedActionSlot >= _actionSlots.size())
        return false;

    ActionSlot &slot = _actionSlots[_selectedActionSlot];

    // Each step of the wheel over a slot scrolls it like its arrows, up to
    // the previous entry; a fraction of a step waits for the next turn over
    // the same slot. A slot of fewer than two entries, an empty one beside
    // others included, steps nothing but takes the turn as the others do.
    if (_wheelSlot != _selectedActionSlot) {
        _wheelSteps = input::WheelSteps();
        _wheelSlot = _selectedActionSlot;
    }
    const auto steps = _wheelSteps.take(event);
    if (steps.y == 0) {
        return event.y != 0.0f;
    }
    _game.cancelPartyItemTarget();
    for (int i = 0; i < std::abs(steps.y); ++i) {
        cycleActionSlot(slot, _selections[_selectionGroup][_selectedActionSlot], steps.y > 0, _feedback, _services);
    }
    _game.requestAutoPause(AutoPauseReason::ActionMenu);
    _game.requestTutorialWindow(kActionMenuTutorial);
    return true;
}

void SelectionOverlay::update(float dt) {
    _feedback.update(dt);
    // Whether the pointer is on the menu is judged where the menu last stood,
    // once the pointer has moved; while the mouse turns the camera it is off.
    const glm::ivec2 pointer = _game.pointerPosition();
    if (_game.isMouseLooking()) {
        _pointerOnMenu = false;
    } else if (pointer != _menuPointer) {
        pointMenuAt(pointer);
    }
    // The menu's hold runs out every frame, whatever is selected, and is
    // full again while the pointer is on the menu.
    _menuHoldSeconds = _pointerOnMenu ? kMenuHoverHoldSeconds : std::max(0.0f, _menuHoldSeconds - dt);
    // TODO: update on selection change only

    _hilightedObject.reset();
    _hilightedHostile = false;

    _selectedObject.reset();
    _selectedHostile = false;

    std::shared_ptr<Module> module(_game.module());
    std::shared_ptr<Area> area(module->area());

    auto camera = _game.getActiveCamera();
    glm::mat4 projection(camera->cameraSceneNode()->camera()->projection());
    glm::mat4 view(camera->cameraSceneNode()->camera()->view());

    // The hover reticle is sized by the distance from the leader, and hides
    // near the edges of the arrow margin.
    auto hilightedObject = area->hilightedObject();
    if (hilightedObject) {
        const auto leader = _game.party().getLeader();
        _hilightedScreenCoords = area->getSelectableScreenCoords(hilightedObject, projection, view);
        const GraphicsOptions &opts = _game.options().graphics;
        const float x = opts.width * _hilightedScreenCoords.x;
        const float y = opts.height * (1.0f - _hilightedScreenCoords.y);
        const float edge = kReticleEdge * layoutScale();
        const auto &margin = _arrowMargin->extent();
        const bool inside = x >= margin.left + edge && x <= margin.left + margin.width - edge &&
                            y >= margin.top + edge && y <= margin.top + margin.height - edge;

        if (_hilightedScreenCoords.z < 1.0f && inside) {
            _hilightedObject = hilightedObject;
            _hilightedReticleSize = reticleSize(
                hilightedObject->type() == ObjectType::Creature, _game.isTSL(),
                glm::distance2(leader->position(), hilightedObject->position()));
            _hilightedHostile = isHoverHostile(*hilightedObject, *leader, *module, _game);
        }
    }

    auto selectedObject = area->selectedObject();
    if (selectedObject) {
        _selectedScreenCoords = area->getSelectableScreenCoords(selectedObject, projection, view);
        // A target behind the camera stays selected, its menu at the side of
        // its bounds; only a point the camera cannot place drops it.
        _selectedBehind = _selectedScreenCoords.z >= 1.0f;

        if (std::isfinite(_selectedScreenCoords.x) && std::isfinite(_selectedScreenCoords.y)) {
            _selectedObject = selectedObject;
            updateMenuScreenCoords(*selectedObject, projection, view);

            for (int i = 0; i < kNumActionSlots; ++i) {
                _actionSlots[i].actions.clear();
            }
            std::vector<ContextAction> actions(module->getContextActions(selectedObject));
            _hasActions = !actions.empty();
            if (_hasActions) {
                for (auto &action : actions) {
                    switch (action.type) {
                    case ActionType::AttackObject:
                    case ActionType::UseFeat:
                    case ActionType::DoorSaber:
                        _actionSlots[0].actions.push_back(action);
                        break;
                    case ActionType::UseSkill:
                        // Mine kits take the third column; spikes follow Security.
                        if (action.item && action.skill == SkillType::Demolitions) {
                            _actionSlots[2].actions.push_back(action);
                        } else if (action.skill == SkillType::Demolitions && action.subSkill == 0) {
                            _actionSlots[0].actions.push_back(action);
                        } else {
                            _actionSlots[1].actions.push_back(action);
                        }
                        break;
                    case ActionType::CastSpellAtObject: {
                        // Items other than a droid's item powers, and powers
                        // against a mine, take the third column.
                        if ((action.item && !action.equipmentPower && !action.containerUse) ||
                            selectedObject->type() == ObjectType::Trigger) {
                            _actionSlots[2].actions.push_back(action);
                        } else {
                            _actionSlots[1].actions.push_back(action);
                        }
                    }
                    default:
                        break;
                    }
                }
            }

            auto selectedCreature = std::dynamic_pointer_cast<Creature>(selectedObject);
            // While the dead-target hold runs, every creature is shown and
            // offered as hostile.
            if (selectedCreature) {
                _selectedHostile = module->isHostileToPartyLeader(*selectedCreature) || _game.isDeadTargetHoldRunning();
            } else if (const auto leader = _game.party().getLeader()) {
                // A door, placeable or mine selected is hostile as it is when
                // pointed at.
                _selectedHostile = isHoverHostile(*selectedObject, *leader, *module, _game);
            }

            // Hostile creatures share their column entries; so do the other
            // creatures and the placeables without an inventory, the doors and
            // the containers, and the mines.
            const SelectionGroup lastGroup = _selectionGroup;
            if (selectedCreature) {
                _selectionGroup = _selectedHostile ? SelectionGroup::HostileCreature : SelectionGroup::OtherCreatureOrFixture;
            } else if (auto placeable = std::dynamic_pointer_cast<Placeable>(selectedObject)) {
                _selectionGroup = placeable->hasInventory() ? SelectionGroup::DoorOrContainer : SelectionGroup::OtherCreatureOrFixture;
            } else if (selectedObject->type() == ObjectType::Door) {
                _selectionGroup = SelectionGroup::DoorOrContainer;
            } else if (selectedObject->type() == ObjectType::Trigger) {
                _selectionGroup = SelectionGroup::Mine;
            } else {
                _selectionGroup = SelectionGroup::None;
            }
            if (_selectionGroup != lastGroup) {
                _chosenColumn.reset();
            }
            // Each column stays on the entry it was set to for the group,
            // across its targets; while it does not offer that entry, it
            // shows its first.
            const auto &selections = _selections[_selectionGroup];
            for (int i = 0; i < kNumActionSlots; ++i) {
                ActionSlot &slot = _actionSlots[i];
                slot.indexSelected = 0;
                if (!selections[i]) {
                    continue;
                }
                auto selected = std::find_if(slot.actions.begin(), slot.actions.end(), [&](const ContextAction &action) {
                    return EntryIdentity(action) == *selections[i];
                });
                if (selected != slot.actions.end()) {
                    slot.indexSelected = static_cast<size_t>(selected - slot.actions.begin());
                }
            }
        }
    }

    if (_chosenColumn && !offersEntry(*_chosenColumn)) {
        _chosenColumn.reset();
    }
    refreshTitle();

    // The selected reticle is sized as the hover one. The combat reticle
    // swells on each new hostile creature selected in combat, then shrinks
    // back.
    if (_selectedObject) {
        const auto leader = _game.party().getLeader();
        const bool creature = _selectedObject->type() == ObjectType::Creature;
        _selectedReticleSize = leader ? reticleSize(creature, _game.isTSL(), glm::distance2(leader->position(), _selectedObject->position()))
                                      : kReticleNearSize;
        if (_selectedObject->id() != _swellTargetId) {
            _swellTargetId = _selectedObject->id();
            _combatSwell.reset();
        }
        if (creature && _selectedHostile && leader && leader->partyCombatMode()) {
            _combatSwell = _combatSwell ? std::max(0.0f, *_combatSwell - dt) : kCombatReticleSwellSeconds;
            _selectedReticleSize += static_cast<int>(*_combatSwell / kCombatReticleSwellSeconds * kCombatReticleSwell);
        }
        if (!_menuHeld) {
            placeMenu();
        }
    }

    // Columns no longer shown drop the pointer's hover, so that no column
    // shows as hovered.
    if (!columnsShown()) {
        clearHover();
    }
    // With no menu shown the pointer is on none, and the next menu is placed
    // over its own target.
    if (!_selectedObject) {
        _pointerOnMenu = false;
        _menuHoldSeconds = 0.0f;
    }
}

// The menu stands from the arrow margin's left to as far from the right,
// between the menu strip's bottom and the pause button's top.
glm::vec4 SelectionOverlay::menuBounds() const {
    const GraphicsOptions &opts = _game.options().graphics;
    const float left = _arrowMargin ? static_cast<float>(_arrowMargin->extent().left) : 0.0f;
    float top = 0.0f;
    if (_menuBackgroundControl) {
        const auto &strip = _menuBackgroundControl->extent();
        top = static_cast<float>(strip.top + strip.height);
    }
    const float bottom = _pauseButtonControl ? static_cast<float>(_pauseButtonControl->extent().top) : static_cast<float>(opts.height);
    return {left, top, opts.width - 2.0f * left, bottom - top};
}

glm::vec4 SelectionOverlay::menuBlockRect() const {
    glm::vec4 block = healthBarRect();
    if (titleFont() && !_title.empty()) {
        block = rectUnion(block, titleBarRect());
    }
    if (columnsShown()) {
        for (int i = 0; i < kNumActionSlots; ++i) {
            block = rectUnion(block, getColumnScreenBounds(i));
        }
    }
    return block;
}

// A target before the camera keeps its menu where it stands, moved inside
// the bounds. One behind it has its menu at the side of the bounds across
// from where it projects, above or below that point, and inside the bounds.
void SelectionOverlay::placeMenu() {
    _menuOffset = glm::vec2(0.0f);
    const glm::vec4 bounds = menuBounds();
    const glm::vec4 block = menuBlockRect();
    glm::vec2 position {block.x, block.y};
    if (_selectedBehind) {
        const GraphicsOptions &opts = _game.options().graphics;
        const float x = opts.width * _menuScreenCoords.x;
        const float y = opts.height * (1.0f - _menuScreenCoords.y);
        const float spacing = kMenuPointSpacing * layoutScale();
        position.x = x < opts.width / 2.0f ? bounds.x + bounds.z - block.z : bounds.x;
        if (y < bounds.y + spacing) {
            position.y = bounds.y + bounds.w - block.w - spacing;
        } else if (y > bounds.y + bounds.w - spacing) {
            position.y = bounds.y;
        } else if (y < opts.height / 2.0f) {
            position.y = opts.height - (block.w + y + spacing);
        } else {
            position.y = y - spacing - block.w;
        }
    }
    position.x = std::max(bounds.x, std::min(bounds.x + bounds.z - block.z, position.x));
    position.y = std::max(bounds.y, std::min(bounds.y + bounds.w - block.w, position.y));
    _menuOffset = position - glm::vec2(block.x, block.y);
}

void SelectionOverlay::render(bool leaderDown) {
    _services.graphics.context.withBlendMode(BlendMode::Normal, [this, leaderDown]() {
        // The hover reticle lies over the selected one, and the menu over both.
        if (_selectedObject) {
            renderSelectedReticle();
        }
        if (_hilightedObject) {
            const float size = _hilightedReticleSize * layoutScale();
            renderReticle(_hilightedHostile ? *_hostileReticle : *_friendlyReticle, _hilightedScreenCoords,
                          size, size, kHoverReticleAlpha);
        }
        if (_selectedObject && _menuShown) {
            renderActionBar(leaderDown);
            renderTitleBar();
            renderHealthBar();
        }
    });
}

// A selected target near the arrow margin's edges, or behind the camera,
// shows an arrow at the edge turned toward it: from the left or right edge
// level with it, or from the top or bottom edge above or below it; one behind
// the camera shows on the side across from where it projects. Elsewhere it
// shows its reticle: the combat reticle for a hostile creature in combat.
void SelectionOverlay::renderSelectedReticle() {
    const GraphicsOptions &opts = _game.options().graphics;
    const float scale = layoutScale();
    const float x = opts.width * _selectedScreenCoords.x;
    const float y = opts.height * (1.0f - _selectedScreenCoords.y);
    const auto &margin = _arrowMargin->extent();
    const float left = static_cast<float>(margin.left);
    const float top = static_cast<float>(margin.top);
    const float right = left + margin.width;
    const float bottom = top + margin.height;
    const float edge = kReticleEdge * scale;
    // Beside an edge, the arrow stands level with the target, kept inside
    // the margin.
    const auto beside = [&]() {
        if (y < top + edge) {
            return top;
        }
        if (y > bottom - edge) {
            return bottom - edge;
        }
        return y - edge / 2.0f;
    };
    std::optional<glm::vec2> arrow;
    float rotation = 0.0f;
    if (_selectedBehind) {
        arrow = glm::vec2(left, 0.0f);
        if (x < opts.width / 2.0f) {
            rotation = 180.0f;
            arrow->x = right - edge;
        }
        if (y < top + edge) {
            arrow->y = bottom - edge;
        } else if (y > bottom - edge) {
            arrow->y = top;
        } else if (y < opts.height / 2.0f) {
            arrow->y = opts.height - (y + edge / 2.0f);
        } else {
            arrow->y = y - edge / 2.0f;
        }
    } else if (x < left + edge) {
        arrow = glm::vec2(left, beside());
    } else if (x > right - edge) {
        arrow = glm::vec2(right - edge, beside());
        rotation = 180.0f;
    } else if (y < top + edge) {
        arrow = glm::vec2(x - edge / 2.0f, top);
        rotation = 270.0f;
    } else if (y > bottom - edge) {
        arrow = glm::vec2(x - edge / 2.0f, bottom - edge);
        rotation = 90.0f;
    }
    if (arrow) {
        const auto &texture = _selectedHostile ? _hostileArrow : _friendlyArrow;
        if (!texture) {
            return;
        }
        // The art points left; the turn is counted the other way round from
        // the screen's.
        glm::mat4 transform(1.0f);
        transform = glm::translate(transform, glm::vec3(arrow->x + edge / 2.0f, arrow->y + edge / 2.0f, 0.0f));
        transform = glm::rotate(transform, glm::radians(-rotation), glm::vec3(0.0f, 0.0f, 1.0f));
        transform = glm::translate(transform, glm::vec3(-edge / 2.0f, -edge / 2.0f, 0.0f));
        transform = glm::scale(transform, glm::vec3(edge, edge, 1.0f));
        drawImageQuad(_services.graphics, *texture, transform, glm::vec4(1.0f), ShaderProgramId::mvpIcon);
        return;
    }
    const auto leader = _game.party().getLeader();
    const bool combat = _selectedObject->type() == ObjectType::Creature && _selectedHostile && leader && leader->partyCombatMode();
    Texture *texture = _selectedHostile ? _hostileReticle2.get() : _friendlyReticle2.get();
    if (combat && _combatReticle) {
        texture = _combatReticle.get();
    }
    const float size = _selectedReticleSize * scale;
    renderReticle(*texture, _selectedScreenCoords, size, size, 1.0f);
}

void SelectionOverlay::renderReticle(Texture &texture, const glm::vec3 &screenCoords, float width, float height, float alpha) {
    const GraphicsOptions &opts = _game.options().graphics;

    // The reticle stands around its point moved to whole pixels, as the menu
    // above it does, so the two keep their places on one another.
    const glm::vec3 point = onWholePixels(screenCoords, opts);
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3((opts.width * point.x) - width / 2, (opts.height * (1.0f - point.y)) - height / 2, 0.0f));
    transform = glm::scale(transform, glm::vec3(width, height, 1.0f));

    // The reticle is drawn in the blending its texture's TXI asks for, as
    // the action menu's frames and arrows are.
    drawImageQuad(_services.graphics, texture, transform, glm::vec4(1.0f, 1.0f, 1.0f, alpha), ShaderProgramId::mvpIcon);
}

// A creature's action menu stands on a point above its feet, which its
// animations do not move: 1.75 m up, or 2 m for the tall Zaalbar and HK-47.
// Any other object's menu stands where its reticle does. While the pointer is
// on any part of the menu, its name and health bar as well as its columns,
// and for half a second after it leaves, the menu stays put. A new target
// takes the held place only while the pointer is on the menu, as when the
// game picks another target under it; a target chosen elsewhere, as by a
// click on it, gets its own place.
void SelectionOverlay::updateMenuScreenCoords(const Object &object, const glm::mat4 &projection, const glm::mat4 &view) {
    _menuHeld = _menuHoldSeconds > 0.0f && (object.id() == _menuObjectId || _pointerOnMenu);
    _menuObjectId = object.id();
    if (_menuHeld) {
        return;
    }
    if (object.type() != ObjectType::Creature) {
        _menuScreenCoords = onWholePixels(_selectedScreenCoords, _game.options().graphics);
        return;
    }
    const bool tall = boost::iequals(object.tag(), "zaalbar") || boost::iequals(object.tag(), "hk47");
    const glm::vec3 anchor {object.position() + glm::vec3(0.0f, 0.0f, tall ? kTallMenuHeight : kMenuHeight)};
    // A point in the camera's plane has no place on the screen; the menu then
    // stands where the reticle does.
    if ((projection * view * glm::vec4(anchor, 1.0f)).w == 0.0f) {
        _menuScreenCoords = _selectedScreenCoords;
        return;
    }

    static const glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);
    _menuScreenCoords = onWholePixels(glm::project(anchor, view, projection, viewport), _game.options().graphics);
}

// A placeable with an inventory that holds nothing says so after its name:
// "(Empty)", or in TSL "(Nothing)" for one searched rather than opened. KotOR
// has no words of its own for it, so its English names read "(Empty)" and
// other languages mark the name with an asterisk.
std::string SelectionOverlay::nameLabel(const Object &object) const {
    std::string name = object.name();
    const auto *placeable = dyn_cast<Placeable>(&object);
    if (!placeable || !placeable->hasInventory() || !placeable->items().empty()) {
        return name;
    }
    auto &strings = _services.resource.strings;
    if (_game.isTSL()) {
        return name + " (" + strings.getText(placeable->useSearch() ? kNothingStrRef : kEmptyStrRef) + ")";
    }
    return name + (strings.language() == resource::Language::English ? " (Empty)" : " *");
}

std::string SelectionOverlay::hoveredEntryName() const {
    if (!_menuShown) {
        return "";
    }
    const int column = _selectedActionSlot != -1 ? _selectedActionSlot : _chosenColumn.value_or(-1);
    if (!columnsShown() || column == -1 || column >= _actionSlots.size()) {
        return "";
    }
    const ActionSlot &slot = _actionSlots[column];
    if (slot.indexSelected >= slot.actions.size()) {
        return "";
    }
    return targetEntryName(slot.actions[slot.indexSelected], *_selectedObject, _game, _services);
}

std::string SelectionOverlay::titleText() const {
    // Object-local feedback has priority over the menu error. The error is
    // UI-owned: changing it must not alter the object's script feedback text.
    auto title = !_selectedObject->feedbackText().empty()
                     ? _selectedObject->feedbackText()
                 : _feedback.active() ? _feedback.text(_game)
                                      : hoveredEntryName();
    if (title.empty()) {
        title = nameLabel(*_selectedObject);
    }
    // TSL shows the title with its actions hidden.
    if (_game.isTSL()) {
        title = _game.substituteLogTokens(std::move(title));
    }
    return title;
}

Font *SelectionOverlay::titleFont() const {
    return _nameControl ? _nameControl->text().font.get() : nullptr;
}

float SelectionOverlay::titleFontScale() const {
    return _nameControl->scale();
}

float SelectionOverlay::titleWidth() const {
    return _nameControl->authoredExtent().width * layoutScale();
}

std::vector<std::string> SelectionOverlay::titleLines(const std::string &title) const {
    return breakText(title, *titleFont(), static_cast<int>(titleWidth()), titleFontScale());
}

void SelectionOverlay::refreshTitle() {
    _title = _selectedObject ? titleText() : std::string();
    _titleLines = titleFont() && !_title.empty() ? titleLines(_title) : std::vector<std::string>();
}

// The title stands above the health bar, the layout's gap between them, as
// wide as the layout's name and as tall as its lines; with actions both
// stand above the columns.
glm::vec4 SelectionOverlay::titleBarRect() const {
    const float scale = layoutScale();
    const float titleScale = scale * kObjectTitleScale;
    const float width = titleWidth();
    float gap = scale;
    if (_healthBarControl) {
        const auto &name = _nameControl->authoredExtent();
        gap = (_healthBarControl->authoredExtent().top - (name.top + name.height)) * scale;
    }
    const int lines = std::max(1, static_cast<int>(_titleLines.size()));
    const auto &font = *titleFont();
    const float fontScale = titleFontScale();
    const float height = font.height() * fontScale + (lines - 1) * font.lineAdvance(fontScale) + kTitleBarPadding * titleScale;
    const glm::vec4 health = healthBarRect();
    return {health.x + (health.z - width) / 2.0f, health.y - gap - height, width, height};
}

// The health bar is as wide and as tall as the layout's. It stands a margin
// above the reticle, or with actions the layout's gap above the columns.
glm::vec4 SelectionOverlay::healthBarRect() const {
    const GraphicsOptions &opts = _game.options().graphics;
    const float scale = layoutScale();
    glm::vec2 size {kTitleBarWidth * kObjectTitleScale, kHealthBarHeight * kObjectTitleScale};
    float columnsGap = 2.0f * kActionBarMargin;
    if (_healthBarControl) {
        const auto &bar = _healthBarControl->authoredExtent();
        size = {bar.width, bar.height};
        if (_columnsTop) {
            columnsGap = static_cast<float>(*_columnsTop - (bar.top + bar.height));
        }
    }
    size *= scale;
    float y = opts.height * (1.0f - _menuScreenCoords.y) - _reticleHeight * scale / 2.0f - size.y - kOffsetToReticle * scale + _menuOffset.y;
    if (_hasActions) {
        y = getColumnScreenRect(glm::ivec4(0)).y - columnsGap * scale - size.y;
    }
    return {opts.width * _menuScreenCoords.x - size.x / 2.0f + _menuOffset.x, y, size.x, size.y};
}

TargetMenuPart SelectionOverlay::partAt(float x, float y) const {
    if (!_selectedObject || !_menuShown) {
        return TargetMenuPart::None;
    }
    const glm::vec4 health = healthBarRect();
    // The columns are one block, the gaps between them and the strip up to
    // the health bar included, so the pointer crossing the menu stays on it.
    if (columnsShown()) {
        glm::vec4 columns = getColumnScreenBounds(0);
        for (int i = 1; i < kNumActionSlots; ++i) {
            columns = rectUnion(columns, getColumnScreenBounds(i));
        }
        const float healthBottom = health.y + health.w;
        if (columns.y > healthBottom) {
            columns.w += columns.y - healthBottom;
            columns.y = healthBottom;
        }
        if (rectContains(columns, x, y)) {
            return TargetMenuPart::Actions;
        }
    }
    glm::vec4 target = health;
    if (titleFont() && !_title.empty()) {
        const glm::vec4 title = titleBarRect();
        target = {title.x, title.y, title.z, target.y + target.w - title.y};
    }
    return rectContains(target, x, y) ? TargetMenuPart::Target : TargetMenuPart::None;
}

bool SelectionOverlay::controlAt(float x, float y) const {
    if (columnsShown() && _menuShown) {
        for (int i = 0; i < kNumActionSlots; ++i) {
            if (rectContains(getColumnScreenBounds(i), x, y)) {
                return true;
            }
        }
    }
    return partAt(x, y) == TargetMenuPart::Target;
}

void SelectionOverlay::renderTitleBar() {
    auto *font = titleFont();
    if (!font || _title.empty()) {
        return;
    }

    // The name stands on the art of the layout's name background, stretched
    // over it in its colour, or without that art on a dark band, and is
    // written in the layout name's colour, one centred line under another.
    const glm::vec4 rect = titleBarRect();
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect.x, rect.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(rect.z, rect.w, 1.0f));
    if (_nameBackgroundControl && _nameBackgroundControl->hasBorder() && _nameBackgroundControl->border().fill) {
        const auto &background = _nameBackgroundControl->border();
        drawImageQuad(_services.graphics, *background.fill, transform, glm::vec4(background.color, background.alpha), ShaderProgramId::mvpTexture);
    } else {
        _services.graphics.uniforms.setLocals([this, transform](auto &locals) {
            locals.reset();
            locals.model = std::move(transform);
            locals.color = glm::vec4(0.0f, 0.0f, 0.0f, 0.5f);
        });
        _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
        _services.graphics.meshRegistry.get(MeshName::quad).draw(_services.graphics.statistic);
    }
    const glm::vec3 &color = _nameControl->text().color;
    const float fontScale = titleFontScale();
    const float padding = kTitleBarPadding * layoutScale() * kObjectTitleScale;
    glm::vec3 position(rect.x + rect.z / 2.0f, rect.y + padding / 2.0f + font->height() * fontScale / 2.0f, 0.0f);
    for (const auto &line : _titleLines) {
        font->render(line, position, color, TextGravity::CenterCenter, fontScale);
        position.y += font->lineAdvance(fontScale);
    }
}

void SelectionOverlay::renderHealthBar() {
    const glm::vec4 rect = healthBarRect();
    // A target without hit points shows an empty bar.
    const int maxHitPoints = _selectedObject->maxHitPoints();
    const float fraction = maxHitPoints > 0 ? glm::clamp(_selectedObject->currentHitPoints() / static_cast<float>(maxHitPoints), 0.0f, 1.0f) : 0.0f;
    const float w = fraction * rect.z;

    // The whole bar stands on the backing the layout gives it, its fill
    // stretched over the bar in the layout's colour, so the share without
    // hit points left reads as an empty bar.
    if (_healthBackground && _healthBackground->hasBorder() && _healthBackground->border().fill) {
        const auto &backing = _healthBackground->border();
        glm::mat4 backingTransform(1.0f);
        backingTransform = glm::translate(backingTransform, glm::vec3(rect.x, rect.y, 0.0f));
        backingTransform = glm::scale(backingTransform, glm::vec3(rect.z, rect.w, 1.0f));
        drawImageQuad(_services.graphics, *backing.fill, backingTransform, glm::vec4(backing.color, backing.alpha), ShaderProgramId::mvpTexture);
    }

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect.x, rect.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(w, rect.w, 1.0f));

    // The share is filled with the art of a poisoned target, or else of a
    // hostile or a friendly one, stretched over it; without the art, in the
    // target's colour, red for a hostile one.
    const auto creature = std::dynamic_pointer_cast<Creature>(_selectedObject);
    const bool poisoned = creature && creature->isPoisoned();
    const auto &art = poisoned ? _poisonBar : _selectedHostile ? _enemyBar
                                                               : _friendBar;
    if (art) {
        drawImageQuad(_services.graphics, *art, transform, glm::vec4(1.0f), ShaderProgramId::mvpTexture);
        return;
    }
    _services.graphics.uniforms.setLocals([this, transform](auto &locals) {
        locals.reset();
        locals.model = std::move(transform);
        locals.color = glm::vec4(getColorFromSelectedObject(), 1.0f);
    });
    _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
    _services.graphics.meshRegistry.get(MeshName::quad).draw(_services.graphics.statistic);
}

void SelectionOverlay::renderActionBar(bool leaderDown) {
    if (!_hasActions)
        return;

    // The columns never overlap, so each layer is drawn across all of them
    // before the next goes over it: the frames, the arrows, then the icons.
    // A column comes out as when it is drawn whole, and the arrows of one art
    // share a draw.
    for (int i = 0; i < kNumActionSlots; ++i) {
        renderActionFrame(i);
    }
    renderActionArrows();
    for (int i = 0; i < kNumActionSlots; ++i) {
        renderActionIcon(i, leaderDown);
    }
}

void SelectionOverlay::renderActionFrame(int index) {
    std::shared_ptr<Texture> frameTexture;
    if (index == _selectedActionSlot || index == _chosenColumn) {
        frameTexture = _hilightedScroll;
    } else if (_selectedHostile) {
        frameTexture = _hostileScroll;
    } else {
        frameTexture = _friendlyScroll;
    }
    const glm::vec4 rect(getColumnPixelRect(_columns[index].frame));
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect.x, rect.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(rect.z, rect.w, 1.0f));

    // A column with no entries, beside one with some, shows its frame at half
    // strength.
    const float alpha = _actionSlots[index].actions.empty() ? kEmptyActionFrameAlpha : 1.0f;
    drawImageQuad(_services.graphics, *frameTexture, transform, glm::vec4(1.0f, 1.0f, 1.0f, alpha), ShaderProgramId::mvpTexture);
}

void SelectionOverlay::renderActionArrows() {
    // Only a column with entries to step through shows its arrows; the one
    // the pointer is on is lit.
    std::vector<ImageQuad> arrows;
    std::vector<ImageQuad> hilightedArrows;
    for (int i = 0; i < kNumActionSlots; ++i) {
        if (_actionSlots[i].actions.size() < 2) {
            continue;
        }
        for (const bool previous : {true, false}) {
            const bool hilighted = i == _selectedActionSlot &&
                                   _hilightedActionBand == (previous ? ActionBand::Previous : ActionBand::Next);
            (hilighted ? hilightedArrows : arrows).push_back(actionArrowQuad(i, previous));
        }
    }
    auto &graphics = _services.graphics;
    if (!arrows.empty() && _actionArrow) {
        drawImages(graphics.context, graphics.uniforms, graphics.shaderRegistry, graphics.meshRegistry, graphics.statistic,
                   _actionArrow.get(), arrows, glm::vec4(1.0f), true, 0);
    }
    if (!hilightedArrows.empty() && _hilightedActionArrow) {
        drawImages(graphics.context, graphics.uniforms, graphics.shaderRegistry, graphics.meshRegistry, graphics.statistic,
                   _hilightedActionArrow.get(), hilightedArrows, glm::vec4(1.0f), true, 0);
    }
}

ImageQuad SelectionOverlay::actionArrowQuad(int index, bool previous) const {
    const glm::ivec4 rect = getColumnPixelRect(previous ? _columns[index].previous : _columns[index].next);

    // The arrow to the next entry is the previous one's art turned over.
    const glm::mat3x4 uv = previous ? glm::mat3x4(1.0f)
                                    : glm::mat3x4(
                                          glm::vec4(-1.0f, 0.0f, 0.0f, 0.0f),
                                          glm::vec4(0.0f, -1.0f, 0.0f, 0.0f),
                                          glm::vec4(1.0f, 1.0f, 0.0f, 0.0f));
    return ImageQuad {{rect.x, rect.y}, {rect.z, rect.w}, uv};
}

bool SelectionOverlay::getActionScreenCoords(int index, float &x, float &y) const {
    if (!_selectedObject)
        return false;

    const glm::vec4 rect = getColumnScreenRect(_columns[index].frame);
    x = rect.x;
    y = rect.y;
    return true;
}

void SelectionOverlay::renderActionIcon(int index, bool leaderDown) {
    const ActionSlot &slot = _actionSlots[index];
    if (slot.indexSelected >= slot.actions.size())
        return;

    const ContextAction &action = slot.actions[slot.indexSelected];

    // The icon fills the column's icon control, where and as large as the
    // layout has it.
    const glm::vec4 rect(getColumnPixelRect(_columns[index].icon));
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect.x, rect.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(rect.z, rect.w, 1.0f));

    // While the leader is down every entry greys, as on the action bar.
    renderContextActionIcon(action, transform, action.availability.available() && !leaderDown, _services);
}

float SelectionOverlay::layoutScale() const {
    const auto &opts = _game.options().graphics;
    return std::min(opts.width / 800.0f, opts.height / 600.0f) * opts.guiScale;
}

glm::vec3 SelectionOverlay::getColorFromSelectedObject() const {
    static glm::vec3 red(1.0f, 0.0f, 0.0f);

    auto guiColorBase = _game.isTSL() ? kTSLGUIColorBase : kGUIColorBase;

    return (_selectedObject && _selectedHostile) ? red : guiColorBase;
}

} // namespace game

} // namespace reone
