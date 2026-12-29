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

#include "reone/game/object/module.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <sstream>
#include <utility>

#include <boost/algorithm/string/case_conv.hpp>

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/opencontainer.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/action/playanimation.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/attack.h"
#include "reone/game/castspell.h"
#include "reone/game/combatfeedback.h"
#include "reone/game/combattables.h"
#include "reone/game/contextorder.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/location.h"
#include "reone/game/object/areaofeffect.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/projectiles.h"
#include "reone/game/reputes.h"
#include "reone/game/script/runner.h"
#include "reone/game/script/savedsituation.h"
#include "reone/resource/di/services.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"

#include "../action/commonactions.h"

using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

namespace detail {
// Pending events are ordered by world deadline and module-lifetime handle.
// Removing the head preserves chronological and FIFO order while cancellation
// uses stable handles. Delivered entries do not remain as tombstones. Delivery
// stops while the world is held.
template <class Events, class Clock, class Deliver, class Held>
void dispatchDueSavedEvents(Events &events, bool &dispatching, Clock now, Deliver deliver, Held held) {
    // Observe appended events after the current callback returns.
    // Do not recursively enter the same delivery pump.
    if (dispatching) {
        return;
    }
    dispatching = true;
    struct Dispatch {
        bool &active;
        ~Dispatch() { active = false; }
    } dispatch {dispatching};
    while (!events.empty() && !held()) {
        const auto next = events.begin();
        if (next->first.first > now()) {
            return;
        }
        auto node = events.extract(next);
        auto event = std::move(node.mapped());
        // Destroy the queue node before invoking any user/game callback.
        node = {};
        deliver(event);
    }
}
} // namespace detail

// A harmful spell at a door or placeable excites its caster for the spell row
// of excitedduration.
static constexpr int kSpellCasterExcitedState = 2;
// A broadcast bolt leaves from its source's impact node, which hand 2 names.
static constexpr int kSafeProjectileHand = 2;

// The droid power offered against a mine (TSL). Minor mine types allow
// Destroy, else Disable, else Stun; average types Destroy, else Disable; the
// stronger odd types from 17 to 25 Destroy only; any other type none.
std::shared_ptr<Spell> Module::mineForcePower(const Trigger &trigger, const Creature &leader) const {
    // The mine types of each kind, as bits by trap type: minor (0, 3, 6, 9
    // and 14), average (1, 4, 7, 10 and 15), and the stronger odd types.
    static constexpr uint32_t kMinorMineTypes = 0x4249;
    static constexpr uint32_t kAverageMineTypes = 0x8492;
    static constexpr uint32_t kStrongMineTypes = 0x2aa0000;
    static constexpr int kMineTypeBits = 32;
    if (!_game.isTSL()) {
        return nullptr;
    }
    const int trapType = trigger.trapBaseType();
    auto inMask = [trapType](uint32_t mask) { return trapType < kMineTypeBits && ((mask >> trapType) & 1) != 0; };
    std::vector<SpellType> powers;
    if (inMask(kMinorMineTypes)) {
        powers = {SpellType::DroidDestroy, SpellType::DroidDisable, SpellType::DroidStun};
    } else if (inMask(kAverageMineTypes)) {
        powers = {SpellType::DroidDestroy, SpellType::DroidDisable};
    } else if (inMask(kStrongMineTypes)) {
        powers = {SpellType::DroidDestroy};
    }
    for (SpellType power : powers) {
        if (leader.attributes().hasSpell(power)) {
            return _services.game.spells.get(power);
        }
    }
    return nullptr;
}

// Mine kits the leader may set on a locked door or placeable (TSL): trap kits
// that are not plot items, whose first usable property (one that activates the
// item, a security spike, a trap or a computer spike) is a mine type that can
// be set on an object (types 3 to 8, 14 to 16, 19 to 22, 25 and 26).
static void addMineKitActions(std::vector<ContextAction> &actions, Game &game, const Area &area,
                              const std::shared_ptr<Creature> &leader) {
    static constexpr uint32_t kObjectMineTypes = 0x679c1f8;
    static constexpr int kLastObjectMineType = 26;
    if (!game.isTSL() || !leader->canUseSkill(SkillType::Demolitions)) {
        return;
    }
    if (area.playerRestrictMode()) {
        return;
    }
    auto inventory = game.party().sharedInventoryReceiver(leader);
    if (!inventory) {
        return;
    }
    for (const auto &item : inventory->items()) {
        if (item->plotFlag() || item->itemType() != Item::kTrapKitItemType) {
            continue;
        }
        const auto &properties = item->properties();
        auto property = std::find_if(properties.begin(), properties.end(), [](const Item::PropertyEntry &entry) {
            const ItemProperty type = entry.type();
            return type == ItemProperty::ActivateItem || type == ItemProperty::SecuritySpike ||
                   type == ItemProperty::Trap || type == ItemProperty::ComputerSpike;
        });
        if (property == properties.end()) {
            continue;
        }
        const int mineType = property->subtype;
        if (mineType <= kLastObjectMineType && ((kObjectMineTypes >> mineType) & 1) != 0) {
            actions.push_back(ContextAction(SkillType::Demolitions, 0, item));
        }
    }
}

// Security spikes the leader may use on a lock, after the Security entry
// (TSL only), read from the items it carries as the menu is built.
static void addSecuritySpikeActions(std::vector<ContextAction> &actions, const Creature &leader) {
    for (const auto &item : leader.itemRepositoryOwner().items()) {
        if (item->itemType() == Item::kSecuritySpikeItemType && item->hasActiveProperty(ItemProperty::SecuritySpike)) {
            actions.emplace_back(SkillType::Security, 0, item);
        }
    }
}

// The item targeting spells.2da gives a power used on a container.
static constexpr uint32_t kContainerItemTargeting = 2;

// The leader's plot items with a cast-spell power in force that is used on a
// container, in the order the party holds them, read as the menu is built.
static void addContainerPlotItemActions(std::vector<ContextAction> &actions, ServicesView &services, const Creature &leader) {
    for (const auto &item : leader.itemRepositoryOwner().items()) {
        if (!item->plotFlag()) {
            continue;
        }
        const auto &properties = item->properties();
        auto power = std::find_if(properties.begin(), properties.end(), [&item](const Item::PropertyEntry &property) {
            return property.type() == ItemProperty::ActivateItem && item->isPropertyActive(property);
        });
        if (power == properties.end()) {
            continue;
        }
        // A power with no spells.2da row offers nothing.
        auto spell = services.game.spells.get(static_cast<SpellType>(power->subtype));
        if (spell && spell->itemTargeting == kContainerItemTargeting) {
            actions.emplace_back(item, std::move(spell));
            actions.back().containerUse = true;
        }
    }
}

// A locked container is offered Security even when its lock wants a key.
static bool canUseSecurityOnPlaceable(const Placeable &placeable, const Creature &actor) {
    return placeable.hasInventory() &&
           placeable.isLocked() &&
           actor.canUseSkill(SkillType::Security);
}

// A locked placeable can be bashed whether or not it holds an inventory.
// Standing toward it plays no part.
static bool canBashPlaceable(const Placeable &placeable) {
    return placeable.isLocked() &&
           placeable.isSelectable() &&
           !placeable.isDead() &&
           !placeable.plotFlag();
}

void Module::load(std::string name, const Gff &ifo, bool restoreSavedWorld) {
    auto parsed = resource::generated::parseIFO(ifo);
    if (parsed.Mod_Entry_Area.empty()) {
        throw ValidationException("Mod_Entry_Area must not be empty");
    }
    auto are = _services.resource.gffs.get(parsed.Mod_Entry_Area, ResType::Are);
    if (!are) {
        throw ResourceNotFoundException(
            "Area ARE not found: " + parsed.Mod_Entry_Area);
    }
    auto git = _services.resource.gffs.get(parsed.Mod_Entry_Area, ResType::Git);
    if (!git) {
        throw ResourceNotFoundException(
            "Area GIT not found: " + parsed.Mod_Entry_Area);
    }
    load(std::move(name), ifo, *are, *git, restoreSavedWorld);
}

void Module::load(
    std::string name,
    const Gff &ifo,
    const Gff &are,
    const Gff &git,
    bool restoreSavedWorld) {
    R_PROFILE_ZONE("Module::load");
    _name = std::move(name);
    if (restoreSavedWorld) {
        _game.captureSaveResourceShadow(
            {SaveResourceKind::ModuleIfo, _name}, ifo);
    }
    _publishedSavedEvents.clear();
    _savedEventsPublished = false;

    auto ifoParsed = resource::generated::parseIFO(ifo);
    _isSaveGame = restoreSavedWorld && ifoParsed.Mod_IsSaveGame != 0;
    _projectilesAwaitingRestore = restoreSavedWorld;
    if (restoreSavedWorld) {
        const auto identityContext =
            SerializedIdentityContext::moduleGraph(_name);
        deserializeRuntimeState(ifo, identityContext);
        deserializeSavedEventQueue(ifo, identityContext);
        _savedProjectiles.clear();
        for (const auto &record : ifo.getList("ProjectileState")) {
            _savedProjectiles.push_back(SavedProjectile::fromGff(*record, identityContext));
        }
        loadLimboCreatures(ifo);
        for (const auto &creature : _limboCreatures) {
            _game.signalEquippedOnLoad(*creature);
        }
    } else {
        _pendingSavedEvents.clear();
        _savedProjectiles.clear();
    }
    loadInfo(ifoParsed);
    loadArea(ifoParsed, are, git, restoreSavedWorld);
    // Each creature placed from the area's instance list tells the module of
    // what it was read wearing and, outside a saved game, is then announced
    // to the area.
    for (const auto &object : _area->getObjectsByType(ObjectType::Creature)) {
        auto &creature = static_cast<Creature &>(*object);
        _game.signalEquippedOnLoad(creature);
        if (!_isSaveGame) {
            _area->signalEntered(creature);
        }
    }

    _area->initCameras(_info.entryPosition, _info.entryFacing);

    loadPlayer();

}

void Module::activate() {
    _area->activate();
}

void Module::loadInfo(const resource::generated::IFO &ifo) {
    // The name is a talk-table number, the module's own text, or both; with
    // neither it is empty.
    _localizedName = resource::Gff::toLocString(ifo.Mod_Name, _services.resource.strings).str();
    setTag(boost::to_lower_copy(ifo.Mod_Tag));

    // Entry location

    _info.entryArea = ifo.Mod_Entry_Area;
    if (_info.entryArea.empty()) {
        throw ValidationException("Mod_Entry_Area must not be empty");
    }

    _info.entryPosition.x = ifo.Mod_Entry_X;
    _info.entryPosition.y = ifo.Mod_Entry_Y;
    _info.entryPosition.z = ifo.Mod_Entry_Z;

    float dirX = ifo.Mod_Entry_Dir_X;
    float dirY = ifo.Mod_Entry_Dir_Y;
    _info.entryFacing = -glm::atan(dirX, dirY);

    _info.onModLoad = boost::to_lower_copy(ifo.Mod_OnModLoad);
    _info.onModStart = boost::to_lower_copy(ifo.Mod_OnModStart);
    _info.onActivateItem = boost::to_lower_copy(ifo.Mod_OnActvtItem);
    _info.onAcquireItem = boost::to_lower_copy(ifo.Mod_OnAcquirItem);
    _info.onUnacquireItem = boost::to_lower_copy(ifo.Mod_OnUnAqreItem);
    _info.onEquipItem = boost::to_lower_copy(ifo.Mod_OnEquipItem);
    _info.onPlayerDeath = boost::to_lower_copy(ifo.Mod_OnPlrDeath);
    _info.onClientEnter = boost::to_lower_copy(ifo.Mod_OnClientEntr);
    _info.onClientLeave = boost::to_lower_copy(ifo.Mod_OnClientLeav);
    _info.onPlayerLevelUp = boost::to_lower_copy(ifo.Mod_OnPlrLvlUp);
    _onHeartbeat = boost::to_lower_copy(ifo.Mod_OnHeartbeat);
    _onUserDefined = boost::to_lower_copy(ifo.Mod_OnUsrDefined);

    _info.dawnHour = ifo.Mod_DawnHour;
    _info.duskHour = ifo.Mod_DuskHour;
}

void Module::loadArea(
    const resource::generated::IFO &ifo,
    const Gff &are,
    const Gff &git,
    bool restoreSavedWorld) {
    reone::info("Load area '" + _info.entryArea + "'", LogChannel::Loading);

    const auto identityContext = restoreSavedWorld
                                     ? SerializedIdentityContext::moduleGraph(_name)
                                     : SerializedIdentityContext::templateResource(_name);
    std::shared_ptr<Area> candidateArea;
    std::vector<std::shared_ptr<Object>> noObsolete;
    _game.replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            if (restoreSavedWorld) {
                auto area = std::find_if(
                    ifo.Mod_Area_list.begin(),
                    ifo.Mod_Area_list.end(),
                    [this](const auto &entry) {
                        return entry.Area_Name == _info.entryArea;
                    });
                uint32_t areaId = area == ifo.Mod_Area_list.end()
                                      ? 1
                                      : area->ObjectId;
                candidateArea = _game.newSavedArea(areaId, identityContext);
            } else {
                candidateArea = _game.newArea();
            }
            candidateArea->load(
                _info.entryArea, are, git, identityContext);
        },
        [&]() noexcept {
            _area = std::move(candidateArea);
        });

}

void Module::loadLimboCreatures(const resource::Gff &ifo) {
    _limboCreatures.clear();
    const auto identityContext = SerializedIdentityContext::moduleGraph(_name);
    for (const auto &creatureGff : ifo.getList("Creature List")) {
        auto creature = _game.newCreature(*creatureGff, identityContext);
        creature->captureSaveRecord(
            *creatureGff,
            identityContext,
            {SaveRecordOriginKind::ModuleLimboCreature, _name});
        _limboCreatures.push_back(std::move(creature));
    }
}

void Module::loadPlayer() {
    _player = std::make_unique<Player>(*this, *_area->getCamera(CameraType::ThirdPerson), _game.party());
}

void Module::loadParty(const std::string &entry, bool preserveSavedPlacement) {
    glm::vec3 position(0.0f);
    float facing = 0.0f;
    getEntryPoint(entry, position, facing);

    // The area's creatures keep apart from the leader's face before the
    // party joins them.
    if (auto leader = _game.party().getLeader()) {
        _area->wearBackupHeadsApartFrom(*leader);
    }
    _area->loadParty(position, facing, preserveSavedPlacement);
    _area->onPartyLeaderMoved(true);
    _area->update3rdPersonCameraFacing();
    // Placing the party ends its stealth and leaves solo mode. A saved game
    // put back as it was keeps solo mode, and the stealth that goes with it.
    Party &party = _game.party();
    if (!preserveSavedPlacement || !party.isSoloMode()) {
        party.setSoloMode(false);
    }
    // Each companion placed takes up the alignment its influence gives.
    for (const auto &member : party.members()) {
        if (!member.creature) {
            continue;
        }
        const auto identity = party.rosterIdentity(*member.creature);
        if (identity && identity->kind == RosterKind::Npc) {
            member.creature->recomputeInfluenceAlignment();
        }
    }
}

// The event carries whether a saved game was being loaded when the module
// finished loading.
void Module::signalLoaded() {
    _game.queueScriptEvent(*this, *this,
                           Event(static_cast<int>(SavedSignalEventType::ModuleLoaded), {static_cast<int32_t>(_game.isLoadingFromSaveGame())}, {}, {}, {}));
}

// The load script runs once the load is over, so it is never told the module
// came from a save, and neither is the module's client-enter script that runs
// next for the player character. The arrival of the creature the player
// controls is then announced to the area like any other entry, with the
// load-from-save answer the event carries, unless the load script has sent the
// party on to another module.
void Module::receiveLoadedSignal(bool loadFromSaveGame) {
    struct LoadFromSaveScope {
        Game &game;
        bool live;
        ~LoadFromSaveScope() { game.setLoadingFromSaveGame(live); }
    } scope {_game, _game.isLoadingFromSaveGame()};
    _game.setLoadingFromSaveGame(false);
    runOnLoadScript();
    if (_game.isModuleTransitionScheduled()) {
        return;
    }
    _game.startScheduledTurret();
    if (auto player = _game.party().player()) {
        receiveClientEntered(*player);
    }
    _game.setLoadingFromSaveGame(loadFromSaveGame);
    if (auto leader = _game.party().getLeader()) {
        _area->signalEntered(*leader);
    }
}

void Module::receiveClientEntered(const Creature &player) {
    _lastEnteredId = player.id();
    if (!_info.onClientEnter.empty()) {
        _game.scriptRunner().run(_info.onClientEnter, id());
    }
}

void Module::runOnClientLeaveScript() {
    auto player = _game.party().player();
    if (!player) {
        return;
    }
    _lastLeftId = player->id();
    if (!_info.onClientLeave.empty()) {
        _game.scriptRunner().run(_info.onClientLeave, id());
    }
}

void Module::runOnLoadScript() {
    if (_info.onModLoad.empty()) {
        return;
    }
    _game.scriptRunner().run(_info.onModLoad, id());
}

void Module::runOnStartScript() {
    if (_info.onModStart.empty()) {
        return;
    }
    _game.scriptRunner().run(_info.onModStart, id());
}

void Module::getEntryPoint(const std::string &waypoint, glm::vec3 &position, float &facing) const {
    position = _info.entryPosition;
    facing = _info.entryFacing;

    if (!waypoint.empty()) {
        // Only a waypoint of the tag is an entry.
        const std::string tag(boost::to_lower_copy(waypoint));
        const auto &waypoints = _area->getObjectsByType(ObjectType::Waypoint);
        const auto found = std::find_if(waypoints.begin(), waypoints.end(), [&tag](const auto &object) {
            return object->tag() == tag;
        });
        if (found != waypoints.end()) {
            position = (*found)->position();
            facing = (*found)->getFacing();
        } else {
            debug(LogChannel::Loading, "Module entry '%s' not found; using default entry", waypoint);
        }
    }
}

bool Module::handle(const input::Event &event) {
    if (_player && _player->handle(event))
        return true;
    if (_area->handle(event))
        return true;

    switch (event.type) {
    case input::EventType::GamepadAxisMotion:
        if (handleGamepadAxisMotion(event.gamepadAxisMotion))
            return true;
        break;
    case input::EventType::GamepadButtonDown:
        if (handleGamepadButtonDown(event.gamepadButton))
            return true;
        break;
    case input::EventType::GamepadButtonUp:
        if (handleGamepadButtonUp(event.gamepadButton))
            return true;
        break;
    case input::EventType::MouseMotion:
        if (handleMouseMotion(event.motion))
            return true;
        break;
    case input::EventType::MouseButtonDown:
        if (handleMouseButtonDown(event.button))
            return true;
        break;
    case input::EventType::KeyDown:
        if (handleKeyDown(event.key))
            return true;
        break;
    default:
        break;
    }

    return false;
}

bool Module::handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event) {
    return false;
}

bool Module::handleGamepadButtonDown(const input::GamepadButtonEvent &event) {
    return false;
}

bool Module::handleGamepadButtonUp(const input::GamepadButtonEvent &event) {
    return false;
}

std::shared_ptr<Object> Module::pickedObject(glm::ivec2 point) const {
    auto object = _area->getObjectAt(point.x, point.y);
    if (!object || !object->get().isSelectable()) {
        return nullptr;
    }
    return _game.getObjectById(object->get().id());
}

// The frame's hover picks where the pointer stands (updateHover).
bool Module::handleMouseMotion(const input::MouseMotionEvent &event) {
    return true;
}

void Module::updateHover() {
    R_PROFILE_ZONE("Module::updateHover");
    if (!_area) {
        return;
    }
    const glm::ivec2 point = _game.pointerPosition();
    CursorType cursor = CursorType::Default;

    // While the mouse turns the camera, the pointer is on a HUD control or
    // the target menu's columns, or a conversation is under way, nothing in
    // the world is under the pointer. On the target menu's name or health bar
    // the pointer is on the menu's target.
    const Camera *camera = _game.getActiveCamera();
    const TargetMenuPart menuPart = _game.targetMenuPartAt(point.x, point.y);
    const bool worldHidden = (camera && camera->isMouseLookMode()) || _game.isPointerOnHUD(point.x, point.y) ||
                             menuPart == TargetMenuPart::Actions || _game.isDialogUnderWay();
    std::shared_ptr<Object> objectPtr;
    if (!worldHidden) {
        objectPtr = menuPart == TargetMenuPart::Target ? _area->selectedObject() : pickedObject(point);
    }
    if (objectPtr) {
        Object &picked = *objectPtr;
        _area->hilightObject(objectPtr);

        bool hostile = picked.type() == ObjectType::Creature && !picked.isDead()
                           ? isHostileToPartyLeader(static_cast<Creature &>(picked))
                           : false;
        cursor = contextualCursor(picked.type(), picked.isDead(), hostile);
        // A mine shows the cursor of the order a click on it gives.
        if (picked.type() == ObjectType::Trigger) {
            const auto leader = _game.party().getLeader();
            const auto &mine = static_cast<const Trigger &>(picked);
            if (const auto action = leader ? mineClickAction(mine, *leader) : std::nullopt) {
                cursor = mine.isTrapHostileTo(*leader) ? CursorType::DisableMine : CursorType::RecoverMine;
            }
        }
    } else {
        _area->hilightObject(nullptr);
    }

    _game.setCursorType(cursor);
}

bool Module::handleMouseButtonDown(const input::MouseButtonEvent &event) {
    // While a conversation is under way a click in the world neither selects
    // nor gives an order.
    if (event.button != input::MouseButton::Left || _game.isDialogUnderWay()) {
        return false;
    }
    // A press on the target menu's columns gives no order in the world; one
    // on its name or health bar is a press on its target.
    std::shared_ptr<Object> objectPtr;
    switch (_game.targetMenuPartAt(event.x, event.y)) {
    case TargetMenuPart::Actions:
        return true;
    case TargetMenuPart::Target:
        objectPtr = _area->selectedObject();
        break;
    default:
        objectPtr = pickedObject({event.x, event.y});
        break;
    }
    if (!objectPtr) {
        return false;
    }
    // World-click handling publishes the selected target before
    // interaction. Repeat clicks must rebind it too; hover and programmatic
    // selection are not substitutes for this player-input producer.
    _game.setLastTarget(objectPtr->id());
    auto selectedObject = _area->selectedObject();
    if (objectPtr != selectedObject) {
        _area->selectObject(objectPtr);
        return true;
    }
    onObjectClick(objectPtr);

    return true;
}

// No click gives an order while a conversation is under way, the default
// action key's included.
void Module::onObjectClick(const std::shared_ptr<Object> &object, bool sound) {
    if (!_game.party().getLeader() || _game.isDialogUnderWay()) {
        return;
    }
    switch (object->type()) {
    case ObjectType::Creature:
        onCreatureClick(std::static_pointer_cast<Creature>(object), sound);
        break;
    case ObjectType::Door:
        onDoorClick(std::static_pointer_cast<Door>(object), sound);
        break;
    case ObjectType::Placeable:
        onPlaceableClick(std::static_pointer_cast<Placeable>(object), sound);
        break;
    case ObjectType::Trigger:
        onMineClick(std::static_pointer_cast<Trigger>(object), sound);
        break;
    default:
        break;
    }
}

void Module::removeWorldJournalEntry(int32_t id, bool byStrRef) {
    auto entry = std::find_if(_worldJournal.rbegin(), _worldJournal.rend(), [&](const WorldJournalEntry &e) {
        return e.byStrRef == byStrRef && e.id == id;
    });
    if (entry != _worldJournal.rend()) {
        _worldJournal.erase(std::next(entry).base());
    }
}

// With no one under control nothing is hostile to the leader.
bool Module::isHostileToPartyLeader(const Creature &creature) const {
    const auto leader = _game.party().getLeader();
    if (!leader || creature.isDead()) {
        return false;
    }
    return _services.game.reputes.getIsEnemy(creature, *leader);
}

void Module::onCreatureClick(const std::shared_ptr<Creature> &creature, bool sound) {
    debug(LogChannel::Game, "Module: click: creature '%s', faction %d", creature->tag(), static_cast<int>(creature->faction()));

    std::shared_ptr<Creature> partyLeader(_game.party().getLeader());

    // A dead creature is looted through its body bag, never directly.
    if (creature->isDead()) {
        return;
    }
    if (isHostileToPartyLeader(*creature)) {
        // The default action on a hostile creature is the menu attack,
        // which a restricted area does not offer.
        if (_area && _area->playerRestrictMode()) {
            return;
        }
        if (sound) {
            playActionAccepted();
        }
        if (_game.prepareMenuAttack(*partyLeader, creature)) {
            // A click on another foe in combat retargets: the leader's
            // orders toward the foe it was after go first. A round entry
            // alone waited behind a walk to the old foe, which went on for
            // good when that foe was boxed in.
            const uint32_t attempted = partyLeader->getAttemptedAttackTarget();
            if (partyLeader->isInCombat() && attempted != script::kObjectInvalid && attempted != creature->id()) {
                _game.combat().clearAllOrders(*partyLeader);
            }
            _game.sendAttack(*partyLeader, creature);
        }
        return;
    }
    // The default action on any other creature is to talk, so the click
    // plays its sound even when no talk follows.
    if (sound) {
        playActionAccepted();
    }
    if (!creature->conversation().empty() && !creature->isInCombat() && !creature->isConfused()) {
        // A creature in combat or confused does not answer a click to talk,
        // and nobody does while clicks are shut off.
        if (!_game.canClick()) {
            return;
        }
        // The clicked creature drops everything it was doing and, unless it
        // keeps its facing or cannot be commanded, turns to the leader. The
        // leader drops everything too and goes to talk.
        creature->clearAllActions(true);
        if (!creature->isNotReorienting() && creature->isCommandable()) {
            creature->face(*partyLeader);
        }
        partyLeader->clearAllActions(true);
        _game.setDialogUnderWay(true);
        partyLeader->addAction(_game.newAction<StartConversationAction>(creature, ""));
    }
}

// Opening or using an object is an order a creature that cannot be commanded
// does not take. A door's default action first clears the leader's orders, as
// the player's controls clear them. Only a closed door that is not static has
// a default action.
void Module::onDoorClick(const std::shared_ptr<Door> &door, bool sound) {
    if (sound && !door->isOpen() && !door->isStatic()) {
        playActionAccepted();
    }
    _game.combat().clearAllOrders(*_game.party().getLeader());
    if (!_game.party().getLeader()->isCommandable()) {
        return;
    }
    // The click opens a closed door; travel through a linked one follows as
    // the leader steps into its outline or a walk to it comes within use
    // range.
    if (!door->isOpen()) {
        std::shared_ptr<Creature> partyLeader(_game.party().getLeader());
        partyLeader->addAction(_game.newAction<OpenDoorAction>(door));
        _game.delayNextEnemyAutoPause();
    }
}

// A placeable's default action is a use, given as an order: it clears the
// leader's actions unless the leader is busy, and then follows them. A use
// starts no conversation of its own; the placeable's used script may, and in
// KotOR 129 of the 130 conversation placeables with an OnUsed script do,
// many choosing between dialogs, as the Taris sewer force field's
// k_ptar_startconv does between its computer and Mission's tar05_ff_dlg2. A
// corpse made with nothing to hold offers no use and is bashed instead.
void Module::onPlaceableClick(const std::shared_ptr<Placeable> &placeable, bool sound) {
    std::shared_ptr<Creature> partyLeader(_game.party().getLeader());
    const bool bashed = placeable->isCorpse() && !placeable->hasInventory();
    const bool restricted = _area && _area->playerRestrictMode();
    if (sound && (!bashed || (!placeable->plotFlag() && !restricted))) {
        playActionAccepted();
    }
    if (!partyLeader->isCommandable() || !_game.canClick()) {
        return;
    }
    if (bashed) {
        // A plot or destroyed corpse, or one in a restricted area, takes no bash.
        if (!placeable->plotFlag() && !placeable->isDead() && !restricted && _game.prepareMenuBash(*partyLeader, placeable)) {
            _game.sendAttack(*partyLeader, placeable);
        }
        return;
    }
    partyLeader->clearOrdersUnlessBusy();
    partyLeader->addAction(_game.newAction<OpenContainerAction>(placeable));
}

std::optional<ContextAction> Module::mineClickAction(const Trigger &mine, const Creature &leader) const {
    if (!mine.isTrap() || !leader.canUseSkill(SkillType::Demolitions)) {
        return std::nullopt;
    }
    if (mine.isTrapHostileTo(leader)) {
        return ContextAction(SkillType::Demolitions);
    }
    return ContextAction(SkillType::Demolitions, static_cast<int>(SubSkill::RecoverTrap));
}

// A click on a shown mine gives its default order, as its menu's entry would.
void Module::onMineClick(const std::shared_ptr<Trigger> &mine, bool sound) {
    std::shared_ptr<Creature> partyLeader(_game.party().getLeader());
    auto action = mineClickAction(*mine, *partyLeader);
    if (!action) {
        return;
    }
    if (sound) {
        playActionAccepted();
    }
    if (!partyLeader->isCommandable() || !_game.canClick()) {
        return;
    }
    giveContextOrder(_game, _services, partyLeader, mine, *action, mine->isTrapHostileTo(*partyLeader));
}

void Module::playActionAccepted() {
    _services.game.guiSounds.play(_services.game.guiSounds.getActionAccepted());
}

static constexpr uint32_t kBodyBagDelayMilliseconds = 500;
static constexpr int kDefaultBodyBagAppearance = 3;

// A dead creature or a destroyed placeable leaves its items in a body bag,
// added to the area half a second later. A creature whose bag row is a
// corpse leaves one even with nothing to hold.
uint32_t Module::spawnBodyBag(Object &source) {
    auto *creature = dyn_cast<Creature>(&source);
    if (creature) {
        creature->stripHandWeapons();
    }
    auto area = source.spatialArea();
    if (!area) {
        return script::kObjectInvalid;
    }
    // A placeable with nothing to hold leaves no bag.
    if (!creature && source.items().empty()) {
        return script::kObjectInvalid;
    }
    const auto &tables = _services.game.combatTables;
    std::optional<int> appearance;
    std::optional<int> nameStrRef;
    bool corpse = false;
    if (creature) {
        // A bag row of 0 takes the appearance's row.
        const int appearanceRow = creature->appearanceBodyBagRow().value_or(0);
        const int row = creature->bodyBagRow() != 0 ? creature->bodyBagRow() : appearanceRow;
        corpse = tables.bodyBag(row).corpse;
        if (!corpse && !creature->leavesLoot()) {
            return script::kObjectInvalid;
        }
        const auto own = tables.bodyBag(creature->bodyBagRow());
        appearance = own.appearance ? own.appearance : tables.bodyBag(appearanceRow).appearance;
        nameStrRef = own.nameStrRef;
    } else {
        const auto bagRow = tables.bodyBag(cast<Placeable>(source).bodyBagRow());
        appearance = bagRow.appearance;
        nameStrRef = bagRow.nameStrRef;
    }
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Placeable> bag;
    _game.replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            bag = _game.newPlaceable();
            bag->loadBodyBag(appearance.value_or(kDefaultBodyBagAppearance));
        },
        []() noexcept {});
    bag->fillBodyBag(source, corpse, nameStrRef);

    SavedEventRecord event;
    _game.setEventDueAfter(event, kBodyBagDelayMilliseconds);
    event.object = SavedObjectReference::fromRuntimeId(area->get().id());
    event.caller = SavedObjectReference::fromRuntimeId(source.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::SpawnBodyBag);
    event.payload = SavedBodyBag {SavedObjectReference::fromRuntimeId(bag->id()), source.position()};
    enqueueSaveEvent(std::move(event));
    return bag->id();
}

size_t Module::pendingSavedEventCount() const {
    return _pendingSavedEvents.size();
}

void Module::deserializeSavedEventQueue(
    const resource::Gff &ifo,
    const SerializedIdentityContext &identityContext) {
    auto queue = SavedEventQueue::fromGff(ifo, identityContext);
    _pendingSavedEvents.clear();
    _publishedSavedEvents.clear();
    _savedEventsPublished = false;
    // Every event but a discarded one is kept. One that cannot run stays
    // pending, is never published, and is saved again as it was loaded.
    for (auto &event : queue.events) {
        const auto index = _nextSavedEventIndex++;
        if (event.shouldRestore()) {
            _pendingSavedEvents.emplace(index, PendingSavedEvent {std::move(event)});
        }
    }
}

std::vector<SavedEventRecord> Module::saveEventSnapshot() const {
    std::vector<SavedEventRecord> result;
    result.reserve(_pendingSavedEvents.size());
    for (const auto &[index, pending] : _pendingSavedEvents) {
        result.push_back(pending.record);
        if (!pending.command) {
            continue;
        }
        // A delayed command is saved as a timed event:
        // the script situation of its DoCommand continuation.
        auto savedAction = pending.command->saveFacingState();
        const auto *situation =
            savedAction && savedAction->type() == SavedActionType::DoCommand && savedAction->parameters.size() == 1
                ? std::get_if<SerializedScriptSituation>(&savedAction->parameters.front().payload)
                : nullptr;
        if (!situation) {
            std::ostringstream message;
            message << "live delayed action has no serializable timed-event representation"
                    << ": ownerId=" << pending.record.object.id
                    << " eventIndex=" << index
                    << " actionType=" << static_cast<int>(pending.command->type());
            throw ValidationException(message.str());
        }
        result.back().payload = *situation;
    }
    return result;
}

size_t Module::enqueueSaveEvent(SavedEventRecord event, std::shared_ptr<Action> command, bool keepsCallerFade) {
    // Bind before snapshot/publication, while this registry owns the domain.
    event.bindObjectReferences(_game);
    return enqueueBoundSaveEvent(std::move(event), std::move(command), keepsCallerFade);
}

// Only the target decides whether a bound event can be delivered.
static bool isTargetBound(const SavedEventRecord &event) {
    return event.object.isInvalid() || event.object.boundObject() != nullptr;
}

size_t Module::enqueueBoundSaveEvent(
    SavedEventRecord event, std::shared_ptr<Action> command, bool keepsCallerFade) {
    // The caller has bound the target already.
    const auto index = _nextSavedEventIndex++;
    PendingSavedEvent pending {std::move(event)};
    pending.targetBound = isTargetBound(pending.record);
    pending.command = std::move(command);
    pending.keepsCallerFade = keepsCallerFade;
    _pendingSavedEvents.emplace(index, std::move(pending));
    if (_savedEventsPublished) {
        publishSavedEvent(index);
    }
    return index;
}

bool Module::cancelSaveEvent(size_t index) {
    const auto pending = _pendingSavedEvents.find(index);
    if (pending == _pendingSavedEvents.end()) {
        return false;
    }
    if (const auto due = pending->second.publishedDueMilliseconds) {
        _publishedSavedEvents.erase(SavedEventDeadline {*due, index});
    }
    _pendingSavedEvents.erase(pending);
    return true;
}

void Module::bindSavedEventQueue() {
    for (auto &[index, pending] : _pendingSavedEvents) {
        pending.record.bindObjectReferences(_game);
        pending.targetBound = isTargetBound(pending.record);
    }
}

void Module::restoreProjectilePresentations() {
    if (!_projectilesAwaitingRestore) {
        return;
    }
    _projectilesAwaitingRestore = false;
    _services.game.projectiles.restorePresentations(std::move(_savedProjectiles), _game, _services);
    _savedProjectiles.clear();
}
void Module::publishSavedEventQueue() {
    if (_savedEventsPublished) {
        return;
    }
    _publishedSavedEvents.clear();
    for (const auto &[index, pending] : _pendingSavedEvents) {
        publishSavedEvent(index);
    }
    _savedEventsPublished = true;
}

void Module::publishSavedEvent(size_t index) {
    auto &pending = _pendingSavedEvents.find(index)->second;
    const auto &savedEvent = pending.record;
    if (!pending.targetBound) {
        return;
    }
    if (!pending.command && savedEvent.executionSupport() != SavedExecutionSupport::Executable) {
        return;
    }
    PublishedSavedEvent event;
    event.savedIndex = index;
    event.dueMilliseconds = _game.toWorldMilliseconds(savedEvent.day, savedEvent.time);
    event.command = pending.command;
    event.keepsCallerFade = pending.keepsCallerFade;
    if (!pending.command && savedEvent.eventId == static_cast<uint32_t>(SavedEventType::Timed)) {
        SavedScriptSituationImporter importer(_game, _services.resource.scripts);
        auto imported = importer.import(std::get<SerializedScriptSituation>(savedEvent.payload));
        if (!imported) {
            warn("Module: keeping a timed event that cannot be resumed: " + imported.message, LogChannel::Loading);
            return;
        }
        event.continuation = std::move(imported.continuation);
    }
    const SavedEventDeadline deadline {event.dueMilliseconds, index};
    _publishedSavedEvents.emplace(deadline, std::move(event));
    pending.publishedDueMilliseconds = deadline.first;
}

void Module::dispatchDueSavedEvents() {
    R_PROFILE_ZONE("Module::dispatchDueSavedEvents");
    publishSavedEventQueue();
    detail::dispatchDueSavedEvents(_publishedSavedEvents, _dispatchingSavedEvents, [&]() { return _game.worldTimeMilliseconds(); }, [&](PublishedSavedEvent &event) { deliverSavedEvent(event); }, [&]() { return static_cast<bool>(_game.movie()); });
}

void Module::dropPendingEvents(const Object &target) {
    for (auto it = _pendingSavedEvents.begin(); it != _pendingSavedEvents.end();) {
        const auto index = it->first;
        const bool matches = it->second.record.object.boundObject().get() == &target;
        ++it;
        if (matches) {
            cancelSaveEvent(index);
        }
    }
}

void Module::deliverSavedEvent(PublishedSavedEvent &published) {
    // Remove the pending node before callbacks. The local value owns its payload
    // through delivery, including exception unwinding.
    auto node = _pendingSavedEvents.extract(published.savedIndex);
    const auto savedEvent = std::move(node.mapped().record);
    node = {};
    // An event whose target has gone since it was queued is consumed.
    auto target = savedEvent.object.boundObject();
    if (!target) {
        return;
    }
    // A creature that has not yet run its creation script runs it before it
    // takes any event.
    if (auto creature = dyn_cast<Creature>(target)) {
        creature->runSpawnScript();
    }
    if (!published.command && savedEvent.executionSupport() != SavedExecutionSupport::Executable) {
        return;
    }

    switch (static_cast<SavedEventType>(savedEvent.eventId)) {
    case SavedEventType::SpellImpact:
    case SavedEventType::ItemOnHitSpellImpact:
        deliverSpellImpact(savedEvent, *target);
        break;
    case SavedEventType::SignalEvent:
        deliverSignalEvent(savedEvent, target);
        break;
    case SavedEventType::OnMeleeAttacked:
        deliverAttackedEvent(savedEvent, *target);
        break;
    case SavedEventType::SafeProjectile:
        deliverSafeProjectile(savedEvent);
        break;
    case SavedEventType::DestroyObject:
        deliverDestruction(target, published.keepsCallerFade);
        break;
    case SavedEventType::OpenObject: {
        // The caller opens the placeable's inventory.
        auto placeable = std::dynamic_pointer_cast<Placeable>(target);
        auto opener = std::dynamic_pointer_cast<Creature>(savedEvent.caller.boundObject());
        if (placeable && opener) {
            placeable->openInventory(*opener);
        }
        break;
    }
    case SavedEventType::SpawnBodyBag:
        deliverBodyBag(std::get<SavedBodyBag>(savedEvent.payload), cast<Area>(*target));
        break;
    case SavedEventType::RemoveFromArea:
        deliverRemovalFromArea(savedEvent, target);
        break;
    case SavedEventType::CloseObject:
        // A door swings shut, with the door linked to it, and runs its closed
        // script with the caller as the last to close it.
        if (auto door = dyn_cast<Door>(target)) {
            door->close();
            const auto closer = savedEvent.caller.boundObject();
            door->onClosed(closer ? closer->id() : script::kObjectInvalid);
        }
        break;
    case SavedEventType::PlayAnimation:
        deliverAnimation(savedEvent, *target);
        break;
    case SavedEventType::DecrementStackSize:
        // An item's stack loses one; the last one goes with the item.
        if (auto item = dyn_cast<Item>(target)) {
            if (item->stackSize() > 1) {
                item->setStackSize(item->stackSize() - 1);
            } else {
                deliverDestruction(item, false);
            }
        }
        break;
    case SavedEventType::AcquireItem:
        // A placeable takes the caller, an item no one possesses, into its
        // inventory and announces it acquired from no one, as the event
        // names no giver. An item something possesses stays there.
        if (auto item = std::dynamic_pointer_cast<Item>(savedEvent.caller.boundObject());
            item && item->possessorId() == script::kObjectInvalid) {
            if (auto placeable = dyn_cast<Placeable>(target)) {
                placeable->receiveItem(item);
            }
        }
        break;
    case SavedEventType::Timed:
        // The situation runs as the target whatever its state:
        // dead, stunned or in a combat round, and without its action queue.
        if (published.command) {
            published.command->execute(published.command, *target, 0.0f);
        } else if (published.continuation) {
            _game.scriptRunner().run(
                *published.continuation, _game, target->id());
        }
        break;
    case SavedEventType::ApplyEffect:
        deliverAppliedEffect(std::get<EffectInstance>(savedEvent.payload), *target);
        break;
    case SavedEventType::RemoveEffect:
        target->removeEffectsById(std::get<EffectInstance>(savedEvent.payload).id);
        break;
    case SavedEventType::FeedbackMessage:
        showCombatFeedbackMessage(_game, savedEvent.caller.boundObject(), *target,
                                  std::get<CombatFeedbackMessage>(savedEvent.payload));
        break;
    default:
        break;
    }
}

void Module::deliverSpellImpact(const SavedEventRecord &savedEvent, Object &target) {
    if (const auto *hit = std::get_if<SavedWeaponImpact>(&savedEvent.payload)) {
        auto source = hit->source.boundObject();
        auto applications = hit->applications;
        for (auto &application : applications) {
            application.creator = source;
        }
        if (!std::dynamic_pointer_cast<Creature>(source)) {
            return;
        }
        applyItemOnHitApplications(std::move(applications), target, _game, _services);
        return;
    }
    const auto *impact = std::get_if<SavedSpellImpact>(&savedEvent.payload);
    if (!impact) {
        return;
    }
    auto caster = impact->caster.boundObject();
    if (!caster) {
        return;
    }
    // The impact runs the script it carries, even for a spell spells.2da has
    // no row for.
    const auto type = static_cast<SpellType>(impact->spellId);
    auto known = _services.game.spells.get(type);
    Spell spell = known ? *known : Spell();
    spell.type = type;
    spell.impactScript = impact->script;
    auto spellTarget = impact->target.boundObject();
    // The event updates the spell and its cost; the impact otherwise reads
    // the caster as it is now: its caster level, metamagic, casting class,
    // level override and facing.
    SpellCastContext context = caster->spellCastContext();
    context.spellId = impact->spellId;
    context.forcePointCost = impact->finalForceCost;
    const float targetFacing = scriptFacingFromObject(caster->getFacing());
    auto position = impact->targetPosition;
    if (spellTarget && spellTarget->type() < ObjectType::Module &&
        caster->spatialArea() && caster->sharesSpatialArea(*spellTarget)) {
        position = spellTarget->position();
    }
    const auto item = impact->item.boundObject();
    // An item's on-hit impact casts at the event's item level, which a spell
    // impact event does not carry: zero.
    const std::optional<int> overrideLevel =
        savedEvent.eventId == static_cast<uint32_t>(SavedEventType::ItemOnHitSpellImpact)
            ? std::optional<int>(0)
            : std::nullopt;
    runSpellImpact(_game, spell, *caster, spellTarget,
                   std::make_shared<Location>(position, targetFacing), context, item, overrideLevel);
}

// A conversation event carries in its integers the number of pieces of the
// match, the whole string included, the pattern number, whether the
// conversation is private and whether it ignores its start range, and in its
// strings the dialog, then the pieces after the whole string. A shout names no
// dialog, is not private and doesn't ignore its range. The hearer takes the
// pattern number, the pieces, the dialog, the privacy and the start range. A
// request to talk carries -1 for the count and the pattern number: it matched
// no pattern.
static Object::ConversationEvent conversationEventOf(const SavedScriptEvent &event, uint32_t speaker) {
    Object::ConversationEvent result;
    result.speaker = speaker;
    if (event.integers.size() > 1) {
        result.patternNumber = event.integers[1];
    }
    const int32_t count = event.integers.empty() ? 0 : event.integers[0];
    for (int32_t i = 1; i < count; ++i) {
        result.matchedPieces.push_back(static_cast<size_t>(i) < event.strings.size() ? event.strings[i] : "");
    }
    if (!event.strings.empty()) {
        result.conversation = event.strings[0];
    }
    result.privateConversation = event.integers.size() > 2 && event.integers[2] != 0;
    result.ignoreStartRange = event.integers.size() > 3 && event.integers[3] != 0;
    return result;
}

void Module::deliverSignalEvent(const SavedEventRecord &savedEvent, const std::shared_ptr<Object> &target) {
    using Signal = SavedSignalEventType;
    const auto &event = std::get<SavedScriptEvent>(savedEvent.payload);
    const auto type = static_cast<Signal>(event.type);
    const auto callerId = [&savedEvent]() {
        const auto caller = savedEvent.caller.boundObject();
        return caller ? caller->id() : script::kObjectInvalid;
    };
    const auto subject = [&event]() { return event.objects.empty() ? nullptr : event.objects[0].boundObject(); };
    const bool doorOrPlaceable = isa<Door>(target.get()) || isa<Placeable>(target.get());
    auto placeable = dyn_cast<Placeable>(target);
    auto encounter = dyn_cast<Encounter>(target);
    auto areaOfEffect = dyn_cast<AreaOfEffect>(target);
    if (type == Signal::Damaged) {
        const auto damager = savedEvent.caller.boundObject();
        if (auto door = dyn_cast<Door>(target)) {
            door->receiveDamagedSignal(damager);
        } else if (placeable) {
            placeable->receiveDamagedSignal(damager);
        }
    } else if (type == Signal::Death) {
        if (target.get() == this) {
            receivePlayerDeathEvent(savedEvent.caller);
        } else if (auto door = dyn_cast<Door>(target)) {
            door->receiveDeathSignal(callerId());
        } else if (placeable) {
            placeable->receiveDeathSignal(callerId());
        }
    } else if (placeable && (type == Signal::InventoryOpened || type == Signal::InventoryClosed || type == Signal::Used)) {
        // An inventory opened or closed runs the matching script with the
        // one who opened or closed it; a usable placeable that was used
        // runs its used script.
        if (type == Signal::InventoryOpened) {
            placeable->onOpen(callerId());
        } else if (type == Signal::InventoryClosed) {
            placeable->onClosed(callerId());
        } else if (placeable->isUsable()) {
            placeable->runOnUsed(savedEvent.caller.boundObject());
        }
    } else if (placeable && type == Signal::InventoryDisturbed) {
        // A disturbed inventory runs its script with the one who disturbed
        // it, the item and whether it was added or removed.
        const auto item = subject();
        placeable->runOnInvDisturbed(callerId(), static_cast<InventoryDisturbType>(event.integers.empty() ? 0 : event.integers[0]),
                                     item ? item->id() : script::kObjectInvalid);
    } else if (auto lock = target->findLock(); lock && (type == Signal::Locked || type == Signal::Unlocked)) {
        // A door or placeable that was locked or unlocked remembers who did
        // it and runs its script for that.
        if (type == Signal::Locked) {
            lock->get().onLocked(*target, callerId());
        } else {
            lock->get().onUnlocked(*target, callerId());
        }
    } else if (auto trap = target->findTrap(); trap && type == Signal::Disarmed) {
        // A trap told it was disarmed remembers who did it and runs its disarm script.
        trap->get().receiveDisarmSignal(*target, callerId());
    } else if (type == Signal::MineTriggered && doorOrPlaceable) {
        const auto creature = std::dynamic_pointer_cast<Creature>(savedEvent.caller.boundObject());
        const MineSignal signal(event.integers);
        if (auto door = dyn_cast<Door>(target)) {
            door->receiveMineSignal(creature, signal);
        } else {
            placeable->receiveMineSignal(creature, signal);
        }
    } else if (type == Signal::FailToOpen && doorOrPlaceable) {
        // A door, or in TSL a placeable, that failed to open for its caller
        // runs its script for that; the first integer quiets a door's locked
        // line. A KotOR placeable takes no notice.
        if (auto door = dyn_cast<Door>(target)) {
            door->onFailToOpen(callerId(), !event.integers.empty() && event.integers[0] != 0);
        } else if (_game.isTSL()) {
            placeable->onFailToOpen(callerId());
        }
    } else if (target.get() == this && (type == Signal::ItemActivated || type == Signal::ItemAcquired ||
                                        type == Signal::ItemLost || type == Signal::ItemEquipped)) {
        receiveItemEvent(event, savedEvent.caller);
    } else if (target.get() == this && type == Signal::PlayerLevelUp) {
        receivePlayerLevelUpEvent(savedEvent.caller);
    } else if (target.get() == this && type == Signal::ModuleLoaded) {
        receiveLoadedSignal(!event.integers.empty() && event.integers[0] != 0);
    } else if (auto store = dyn_cast<Store>(target); store && type == Signal::InventoryOpened) {
        store->onOpened();
    } else if (encounter && (type == Signal::Heartbeat || type == Signal::Entered || type == Signal::Exited ||
                             type == Signal::EncounterExhausted)) {
        if (type == Signal::Heartbeat) {
            encounter->receiveHeartbeatSignal();
        } else if (type == Signal::EncounterExhausted) {
            encounter->receiveExhaustedSignal();
        } else if (type == Signal::Entered) {
            encounter->receiveEnteredSignal(subject());
        } else {
            encounter->receiveExitedSignal(subject());
        }
    } else if (areaOfEffect && (type == Signal::Entered || type == Signal::Exited)) {
        if (type == Signal::Entered) {
            areaOfEffect->receiveEnteredSignal(subject());
        } else {
            areaOfEffect->receiveExitedSignal(subject());
        }
    } else if (auto area = dyn_cast<Area>(target); area && type == Signal::Entered) {
        area->receiveEnteredSignal(savedEvent.caller.boundObject(), !event.integers.empty() && event.integers[0] != 0);
    } else if (auto area = dyn_cast<Area>(target); area && type == Signal::Exited) {
        area->receiveExitedSignal(savedEvent.caller.boundObject());
    } else if (type == Signal::Clicked && (isa<Trigger>(target.get()) || isa<Door>(target.get()))) {
        // A click reaches triggers and doors only; its first object is the
        // one who clicked, and its first integer, on a door, the number of the
        // transition it carries.
        if (auto trigger = dyn_cast<Trigger>(target)) {
            trigger->receiveClick(subject());
        } else {
            dyn_cast<Door>(target)->receiveClick(subject(), event.integers.empty() ? std::nullopt : std::optional<int>(event.integers[0]));
        }
    } else if (auto trigger = dyn_cast<Trigger>(target); trigger && (type == Signal::Entered || type == Signal::Exited)) {
        // A trigger hears an entry or a departure of its first object. An
        // entry's first integer lets a mine fire on anyone, and its second is
        // the number of the transition it carries; an integer the event lacks
        // is 0.
        const auto integer = [&event](size_t index) {
            return index < event.integers.size() ? event.integers[index] : 0;
        };
        if (type == Signal::Entered) {
            trigger->receiveEntered(subject(), integer(1), integer(0) != 0);
        } else {
            trigger->receiveExited(subject());
        }
    } else if (type == Signal::Conversation && (isa<Creature>(target.get()) || doorOrPlaceable)) {
        // A conversation event reaches creatures, placeables and doors only;
        // the caller is the one who spoke.
        target->receiveConversationEvent(conversationEventOf(event, callerId()));
    } else if (type == Signal::UserDefined && !event.integers.empty()) {
        target->setUserDefinedEventNumber(event.integers[0]);
        _game.scriptRunner().run(target->getOnUserDefined(), target->id());
    } else if (type == Signal::SpellCastAt && event.integers.size() >= 2) {
        deliverSpellCastAtSignal(event, *target);
    }
}

// The spell-cast-at signal carries the spell and whether it is harmful in its
// integers, and its caster as its first object.
void Module::deliverSpellCastAtSignal(const SavedScriptEvent &event, Object &target) {
    auto caster = event.objects.empty() ? nullptr : event.objects[0].boundObject();
    const uint32_t casterId = caster ? caster->id() : script::kObjectInvalid;
    const int spell = event.integers[0];
    const int harmful = event.integers[1];
    if (auto *creature = dyn_cast<Creature>(&target)) {
        creature->receiveSpellCastAt(casterId, spell, harmful);
        return;
    }
    // A door or placeable records the spell cast at it with the caster the
    // signal names, even one that no longer exists; a harmful one also
    // records that caster as the last hostile actor and excites the caster's
    // spell row before the spell-cast-at script runs. A caster restored from
    // a save that no longer exists names no object.
    const bool doorOrPlaceable = isa<Door>(&target) || isa<Placeable>(&target);
    uint32_t namedCasterId = casterId;
    if (!caster && !event.objects.empty() && !event.objects[0].isInvalid() &&
        !event.objects[0].isSerializedIdentity()) {
        namedCasterId = event.objects[0].id;
    }
    if (doorOrPlaceable) {
        target.setLastSpellCast(namedCasterId, spell, harmful);
    }
    if (doorOrPlaceable && harmful != 0) {
        target.setLastHostileActor(namedCasterId);
        if (auto casterCreature = caster ? dyn_cast<Creature>(caster) : nullptr) {
            casterCreature->setExcitedState(kSpellCasterExcitedState);
            casterCreature->removeCombatInvisibilityEffects();
        }
    }
    _game.scriptRunner().run(target.getOnSpellCastAt(), {{script::ArgKind::Caller, script::Variable::ofObject(target.id())}});
}

void Module::deliverAttackedEvent(const SavedEventRecord &savedEvent, Object &target) {
    const auto *attack = std::get_if<SavedCombatAttack>(&savedEvent.payload);
    auto caller = savedEvent.caller.boundObject();
    const uint32_t attackerId = caller ? caller->id() : script::kObjectInvalid;
    std::optional<std::reference_wrapper<const AttackHistory>> history;
    std::optional<std::reference_wrapper<const AttackEventFields>> fields;
    if (attack) {
        history = *attack->history;
        fields = *attack->fields;
    }
    if (auto *creature = dyn_cast<Creature>(&target)) {
        creature->receiveAttackEvent(history, attackerId, fields);
    } else if (auto *door = dyn_cast<Door>(&target)) {
        door->receiveAttackEvent(attackerId, fields);
    } else if (auto *placeable = dyn_cast<Placeable>(&target)) {
        placeable->receiveAttackEvent(attackerId, fields);
    }
}

// Only a loaded save carries this event. It shows one bolt from the source's
// impact node to the receiver's current position.
void Module::deliverSafeProjectile(const SavedEventRecord &savedEvent) {
    const auto &attack = std::get<SavedCombatAttack>(savedEvent.payload);
    auto source = std::dynamic_pointer_cast<Creature>(savedEvent.caller.boundObject());
    auto receiver = std::dynamic_pointer_cast<Creature>(attack.reactionObject.boundObject());
    auto weapon = std::dynamic_pointer_cast<Item>(attack.ammoItem.boundObject());
    if (!source || !receiver || !weapon || !_area->isObjectResident(*source) || !_area->isObjectResident(*receiver)) {
        return;
    }
    SafeProjectileShot shot;
    shot.result = attack.fields->result;
    shot.endpoint = receiver->position();
    shot.delayMilliseconds = attack.fields->reactionDelay;
    shot.hand = kSafeProjectileHand;
    _services.game.projectiles.launchSafeProjectile(*source, *receiver, *weapon, shot, _game, _services);
}

void Module::deliverDestruction(const std::shared_ptr<Object> &target, bool keepsCallerFade) {
    if ((isa<Door>(target) || isa<Placeable>(target)) && !target->isDestroyable()) {
        return;
    }
    // A linked door stays as an open, destroyed doorway, so the way it leads
    // is still there.
    if (auto door = dyn_cast<Door>(target); door && door->isLinked()) {
        door->enterDestroyedState();
        return;
    }
    if (auto creature = dyn_cast<Creature>(target)) {
        // A creature that cannot be destroyed, a party member and the
        // player character stay.
        auto &party = _game.party();
        if (!creature->isDestroyable() || party.isMember(*creature) ||
            party.actualPlayer().get() == creature.get())
            return;
        // A dead creature leaves a body bag, whatever fade it takes.
        if (creature->isDead()) {
            creature->setSpawnedBodyBag(spawnBodyBag(*creature));
        }
        // Any destruction but a script's takes the death fade: the
        // appearance's fade delay, or a kept corpse when it has none.
        if (!keepsCallerFade) {
            if (const auto delay = creature->fadeDelayOnDeath()) {
                creature->setFadeOutTime(static_cast<uint32_t>(*delay));
                creature->setKeepCorpse(false);
            } else {
                creature->setKeepCorpse(true);
            }
        }
    }
    if (auto placeable = dyn_cast<Placeable>(target)) {
        _game.closeContainer(*placeable);
        spawnBodyBag(*placeable);
    }
    // A held item leaves its holder, announced lost, told.
    if (auto item = std::dynamic_pointer_cast<Item>(target)) {
        if (auto owner = _game.getObjectById(item->owner())) {
            if (item->isEquipped()) {
                // An equipped item comes off as an unequip that is not
                // instant does, then leaves the wearer's inventory.
                releaseHeldItem(_game, item);
            } else {
                owner->removeItemStack(item);
            }
            item->announceLoss(true);
        }
    }
    // Nothing of the module has shown before the party has arrived, so what
    // goes by then leaves no body: there is nothing to fade and no corpse to
    // keep.
    if (_game.isArrivalPending()) {
        target->setKeepCorpse(false);
        target->setDeleteNoFade(true);
    }
    _area->destroyObject(*target);
}

// A creature or placeable leaves its area and stays in the game, in no area,
// at the origin. A creature leaves only for a nonzero value, and the areas of
// effect it carries leave with it.
void Module::deliverRemovalFromArea(const SavedEventRecord &savedEvent, const std::shared_ptr<Object> &target) {
    std::vector<std::shared_ptr<Object>> leaving;
    if (isa<Creature>(target)) {
        const auto *value = std::get_if<SavedBytePayload>(&savedEvent.payload);
        if (!value || value->value == 0) {
            return;
        }
        for (const auto &object : _area->getObjectsByType(ObjectType::AreaOfEffect)) {
            if (static_cast<const AreaOfEffect &>(*object).carrier() == target) {
                leaving.push_back(object);
            }
        }
    } else if (!isa<Placeable>(target)) {
        return;
    }
    leaving.push_back(target);
    for (const auto &object : leaving) {
        _area->releaseObject(object);
        object->setPosition(glm::vec3(0.0f));
    }
}

// The animation shows on a creature, door or placeable that is not dead; a
// party member down at no vitality shows none, nor does animation 0.
void Module::deliverAnimation(const SavedEventRecord &savedEvent, Object &target) {
    const auto *animation = std::get_if<SavedIntPayload>(&savedEvent.payload);
    if (!animation || animation->value == 0 || target.isDead()) {
        return;
    }
    if (const auto *creature = dyn_cast<Creature>(&target); creature && creature->isTemporarilyDead()) {
        return;
    }
    showAnimation(target, animation->value);
}

// The bag appears where its source stood. A corpse bag takes over its
// creature's body and moves the creatures it lands on out of its way.
void Module::deliverBodyBag(const SavedBodyBag &spawn, Area &area) {
    auto bag = std::dynamic_pointer_cast<Placeable>(spawn.object.boundObject());
    if (!bag) {
        return;
    }
    if (bag->isCorpse()) {
        if (auto body = area.takeCorpseBagBody(bag->id())) {
            bag->adoptCorpseModel(std::move(body));
        }
    }
    bag->setPosition(spawn.position);
    area.add(bag);
    if (bag->isCorpse()) {
        area.budgeCreatures(spawn.position, bag->collisionBounds());
    }
}

void Module::deliverAppliedEffect(const EffectInstance &savedEffect, Object &target) {
    EffectInstance effect(savedEffect);
    // An area keeps no effects: it takes only a visual, played once at the
    // point floats 0-2 name.
    if (auto *area = dyn_cast<Area>(&target)) {
        if (effect.type() == EffectType::Visual) {
            area->presentVisualAt(static_cast<uint16_t>(effect.integerParameter(0)),
                                  glm::vec3(effect.floatParameters[0], effect.floatParameters[1], effect.floatParameters[2]));
        }
        return;
    }
    effect.restoring = false;
    if (effect.hasStableId()) {
        _game.importEffectId(effect.id);
    } else {
        effect.id = _game.allocateEffectId();
    }
    target.applyEffect(std::move(effect));
}

void Module::update(float dt) {
    _game.combat().beginFrame(dt);
    // A script that plays a movie waits for it to end, and the world with it:
    // once a movie starts, the rest of the update waits for the next one
    // after the movie.
    auto held = [this]() { return static_cast<bool>(_game.movie()); };
    // Due events are delivered before the world moves and again once it has
    // moved. The module's own actions and heartbeat come last.
    dispatchDueSavedEvents();
    if (held()) {
        return;
    }

    // The drive runs whatever camera shows the scene; outside play's input
    // class it runs unsteered.
    _player->update(dt);
    _area->update(dt);
    if (held()) {
        return;
    }
    dispatchDueSavedEvents();
    if (held()) {
        return;
    }
    // Process the module object's own action queue so commands assigned to
    // the module by its scripts execute. Delayed commands are module events.
    Object::update(dt);
    if (held()) {
        return;
    }
    // The module and its area take turns. On the module's turn a due
    // heartbeat runs; without one, a time stop no creature holds any more
    // ends. On the area's turn the area's heartbeat runs when due.
    if (!_moduleTurn) {
        _area->updateHeartbeat();
        _moduleTurn = true;
        return;
    }
    _moduleTurn = false;
    if (isHeartbeatDueSince(_heartbeatDay, _heartbeatTime)) {
        updateStampedHeartbeat(_onHeartbeat);
    } else {
        _game.updateTimeStop();
    }
}

void Module::runObjectActions() {
    runActions();
    if (_game.movie()) {
        return;
    }
    _area->runObjectActions();
}

void Module::runSpawnScriptsOutsideArea() {
    // A creation script can bring a companion into being or take one away,
    // so each place is read again as it comes. A movie started by one holds
    // the rest until it ends.
    const Party &party = _game.party();
    auto run = [&](RosterKind kind, int slot) {
        auto creature = party.rosterCreature({kind, slot});
        if (creature && !_area->isObjectResident(*creature)) {
            creature->runSpawnScript();
        }
    };
    const int npcCount = static_cast<int>(_game.isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount);
    for (int npc = 0; npc < npcCount && !_game.movie(); ++npc) {
        run(RosterKind::Npc, npc);
    }
    if (!_game.isTSL()) {
        return;
    }
    for (int puppet = 0; puppet < static_cast<int>(Party::kMaxPuppetCount) && !_game.movie(); ++puppet) {
        run(RosterKind::Puppet, puppet);
    }
}

// Item events (activated, acquired, lost and equipped) record their objects
// for the module's getters, then run the matching module script.
void Module::receiveItemEvent(const SavedScriptEvent &event, const SavedObjectReference &caller) {
    auto objectId = [&event](size_t index) {
        if (index >= event.objects.size()) {
            return script::kObjectInvalid;
        }
        auto object = event.objects[index].boundObject();
        return object ? object->id() : script::kObjectInvalid;
    };
    std::string script;
    switch (static_cast<SavedSignalEventType>(event.type)) {
    case SavedSignalEventType::ItemActivated:
        // The item, its user and its target are the event's first, second and
        // fourth objects; its floats give the point it was used at.
        _itemEvents.activated = objectId(0);
        _itemEvents.activator = objectId(1);
        _itemEvents.activatedTarget = objectId(3);
        _itemEvents.activatedPosition = glm::vec3(0.0f);
        for (size_t i = 0; i < 3 && i < event.floats.size(); ++i) {
            _itemEvents.activatedPosition[i] = event.floats[i];
        }
        script = _info.onActivateItem;
        break;
    case SavedSignalEventType::ItemAcquired:
        _itemEvents.acquired = objectId(0);
        _itemEvents.acquiredBy = objectId(1);
        script = _info.onAcquireItem;
        break;
    case SavedSignalEventType::ItemEquipped:
        _itemEvents.equipped = objectId(0);
        script = _info.onEquipItem;
        break;
    default: {
        _itemEvents.lost = objectId(0);
        auto lostBy = caller.boundObject();
        _itemEvents.lostBy = lostBy ? lostBy->id() : script::kObjectInvalid;
        script = _info.onUnacquireItem;
        break;
    }
    }
    _game.scriptRunner().run(script, {{script::ArgKind::Caller, script::Variable::ofObject(_id)}});
}

// A fallen party member's death event records it for GetLastPlayerDied, then
// runs the module's player-death script.
void Module::receivePlayerDeathEvent(const SavedObjectReference &caller) {
    auto fallen = caller.boundObject();
    _lastPlayerDied = fallen ? fallen->id() : script::kObjectInvalid;
    _game.scriptRunner().run(_info.onPlayerDeath, {{script::ArgKind::Caller, script::Variable::ofObject(_id)}});
}

void Module::receivePlayerLevelUpEvent(const SavedObjectReference &caller) {
    auto levelling = caller.boundObject();
    _pcLevellingUp = levelling ? levelling->id() : script::kObjectInvalid;
    _game.scriptRunner().run(_info.onPlayerLevelUp, {{script::ArgKind::Caller, script::Variable::ofObject(_id)}});
}

// The usable items of the party's shared inventory, which the player carries
// for whoever leads.
static const ItemAttributes &partyItemAttributes(Game &game, const std::shared_ptr<Creature> &leader) {
    auto receiver = std::dynamic_pointer_cast<Creature>(game.party().sharedInventoryReceiver(leader));
    return (receiver ? *receiver : *leader).itemAttributes();
}

// The hostile item list offers the party's grenades and, in TSL, its rockets
// while the leader wears a wrist launcher; nothing while the area restricts
// the player.
static bool offersHostileItem(const Game &game, bool restricted, const Creature &leader, const Item &item) {
    if (restricted) {
        return false;
    }
    const int itemType = item.itemType();
    return itemType == Item::kGrenadeItemType ||
           (game.isTSL() && itemType == Item::kRocketItemType && wearsWristLauncher(leader));
}

// The lightsaber, double-bladed lightsaber and short lightsaber item types.
static constexpr int kFirstLightsaberItemType = 39;
static constexpr int kLastLightsaberItemType = 41;

std::vector<ContextAction> Module::getContextActions(const std::shared_ptr<Object> &object) const {
    // With no one under control there is no one to act.
    const auto leader = _game.party().getLeader();
    if (!leader) {
        return {};
    }
    return getContextActions(leader, object);
}

std::vector<ContextAction> Module::getContextActions(const std::shared_ptr<Creature> &leader, const std::shared_ptr<Object> &object) const {
    std::vector<ContextAction> actions;
    // A locked door or placeable offers no bash while the area restricts the
    // player.
    const bool playerRestricted = _area && _area->playerRestrictMode();

    switch (object->type()) {
    case ObjectType::Creature: {
        auto creature = std::static_pointer_cast<Creature>(object);
        // While the dead-target hold runs, every creature is offered the
        // hostile entries.
        if ((!creature->isDead() && _services.game.reputes.getIsEnemy(*creature, *leader)) || _game.isDeadTargetHoldRunning()) {
            // In a restricted area neither the attack, the combat feats nor the
            // hostile items are offered.
            const bool restricted = _area->playerRestrictMode();
            auto weapon = leader->getEquippedItem(InventorySlots::rightWeapon);
            // Each attack feat chain offers the highest rank the leader holds.
            auto offerChain = [&](FeatType master, FeatType improved, FeatType basic) {
                if (restricted) {
                    return;
                }
                for (FeatType feat : {master, improved, basic}) {
                    if (leader->hasEffectiveFeat(feat)) {
                        actions.push_back(ContextAction(feat));
                        return;
                    }
                }
            };
            if (weapon && weapon->isRanged()) {
                offerChain(FeatType::MasterPowerBlast, FeatType::ImprovedPowerBlast, FeatType::PowerBlast);
                offerChain(FeatType::MultiShot, FeatType::ImprovedRapidShot, FeatType::RapidShot);
                offerChain(FeatType::MasterSniperShot, FeatType::ImprovedSniperShot, FeatType::SniperShot);
            } else {
                offerChain(FeatType::MasterCriticalStrike, FeatType::ImprovedCriticalStrike, FeatType::CriticalStrike);
                offerChain(FeatType::WhirlwindAttack, FeatType::ImprovedFlurry, FeatType::Flurry);
                offerChain(FeatType::MasterPowerAttack, FeatType::ImprovedPowerAttack, FeatType::PowerAttack);
                if (!restricted && _game.isTSL() && leader->hasEffectiveFeat(FeatType::ShieldBreaker)) {
                    actions.push_back(ContextAction(FeatType::ShieldBreaker));
                }
            }
            // The plain attack follows the feats, so a menu that shows its
            // first entry starts on a feat the leader holds.
            if (!restricted) {
                actions.push_back(ContextAction(ActionType::AttackObject));
            }

            for (auto &power : leader->powerMenuActions(*object, true)) {
                actions.push_back(std::move(power));
            }

            // Hostile items come from the party's inventory.
            for (const auto &[item, spell] : partyItemAttributes(_game, leader).attackingSpells()) {
                if (offersHostileItem(_game, restricted, *leader, *item)) {
                    actions.emplace_back(item, spell);
                }
            }
        }
        break;
    }
    case ObjectType::Door: {
        auto door = std::static_pointer_cast<Door>(object);
        // In TSL a leader with a lightsaber, or a weapon that burns doors, in
        // the right hand is offered the door saber on a locked door that is
        // not plot and not standing open, in place of the bash.
        const bool standingOpen =
            door->isOpen() && door->state() != DoorState::Destroyed && door->transition() == DoorTransition::None;
        auto weapon = leader->getEquippedItem(InventorySlots::rightWeapon);
        const bool saber = weapon && ((weapon->itemType() >= kFirstLightsaberItemType &&
                                       weapon->itemType() <= kLastLightsaberItemType) ||
                                      weapon->sabersDoors());
        if (_game.isTSL() && door->isLocked() && !door->plotFlag() && !standingOpen && saber) {
            actions.push_back(ContextAction(ActionType::DoorSaber));
        } else if (!playerRestricted && canBashDoor(*door)) {
            actions.push_back(ContextAction(ActionType::AttackObject));
        }
        if (door->isLocked() && !door->lock().isKeyRequired() && leader->canUseSkill(SkillType::Security)) {
            actions.push_back(ContextAction(SkillType::Security));
            if (_game.isTSL()) {
                addSecuritySpikeActions(actions, *leader);
            }
        }
        // NotBlastable withholds the mine kits and nothing else.
        if (door->isLocked() && !door->isNotBlastable()) {
            addMineKitActions(actions, _game, *_area, leader);
        }
        break;
    }
    case ObjectType::Placeable: {
        auto placeable = cast<Placeable>(object);
        if (!playerRestricted && canBashPlaceable(*placeable)) {
            actions.push_back(ContextAction(ActionType::AttackObject));
            // While the player character is down, a companion in control may
            // not bash a container unless the container allows the party.
            const auto player = _game.party().player();
            if (placeable->hasInventory() && !placeable->isPartyInteract() && player && leader != player &&
                player->isTemporarilyDead()) {
                actions.back().availability.disallow(PowerUnavailableReason::PlayerCharacterDown);
            }
        }
        if (canUseSecurityOnPlaceable(*placeable, *leader)) {
            // In TSL plot items used on a container take the place of
            // Security and the spikes.
            const size_t offered = actions.size();
            if (_game.isTSL()) {
                addContainerPlotItemActions(actions, _services, *leader);
            }
            if (actions.size() == offered) {
                actions.push_back(ContextAction(SkillType::Security));
                if (_game.isTSL()) {
                    addSecuritySpikeActions(actions, *leader);
                }
            }
        }
        // A hostile placeable without an inventory that regards the leader as
        // an enemy takes the hostile power menu and, in TSL, the hostile item
        // list in place of its own mine kits (which only TSL has). Hostility
        // never adds the attack.
        const bool hostileTarget = placeable->isHostileAppearance() && !placeable->hasInventory() &&
                                   isEnemyReputation(leader->getReputationFrom(placeable->faction()));
        if (hostileTarget) {
            for (auto &power : leader->powerMenuActions(*object, true)) {
                actions.push_back(std::move(power));
            }
            if (_game.isTSL()) {
                for (const auto &[item, spell] : partyItemAttributes(_game, leader).attackingSpells()) {
                    if (offersHostileItem(_game, playerRestricted, *leader, *item)) {
                        actions.emplace_back(item, spell);
                    }
                }
            }
        }
        // NotBlastable withholds the mine kits and nothing else.
        if (placeable->isLocked() && !placeable->isNotBlastable() && !hostileTarget) {
            addMineKitActions(actions, _game, *_area, leader);
        }
        break;
    }
    case ObjectType::Trigger: {
        // A mine: disable it when hostile, recover it either way.
        auto trigger = std::static_pointer_cast<Trigger>(object);
        if (!trigger->isTrap()) {
            break;
        }
        if (leader->canUseSkill(SkillType::Demolitions)) {
            if (trigger->isTrapHostileTo(*leader)) {
                actions.push_back(ContextAction(SkillType::Demolitions));
            }
            actions.push_back(ContextAction(SkillType::Demolitions, static_cast<int>(SubSkill::RecoverTrap)));
        }
        // TSL: one droid power the leader knows, chosen by the mine's type.
        if (auto spell = mineForcePower(*trigger, *leader)) {
            actions.emplace_back(spell);
            actions.back().availability = leader->powerMenuStatus(*spell, *trigger);
        }
        break;
    }
    default:
        break;
    }

    return actions;
}

bool Module::handleKeyDown(const input::KeyEvent &event) {
    auto &keybinds = game().options().game.activeKeybinds();

    if (keybinds.pause.check(event.code)) {
        // Pause keys do not repeat: holding one toggles once.
        if (!event.repeat) {
            _game.pressPauseKey();
        }
        return true;
    } else if (keybinds.toggleStealth.check(event.code)) {
        if (!event.repeat) {
            _game.requestStealth();
        }
        return true;
    } else if (keybinds.clearOneAction.check(event.code)) {
        if (!event.repeat) {
            _game.clearOneAction();
        }
        return true;
    } else if (keybinds.cancelCombat.check(event.code)) {
        if (!event.repeat) {
            _game.cancelCombat();
        }
        return true;
    } else if (keybinds.defaultAction.check(event.code)) {
        if (event.repeat) {
            return true;
        }
        if (auto selected = _area->selectedObject()) {
            onObjectClick(selected, false);
        }
        return true;
    } else if (_game.isInputEventKey(InputEvents::soloMode, event.code)) {
        if (!event.repeat) {
            _game.showSoloModeQuery(false);
        }
        return true;
    } else if (_game.isTSL() && _game.isInputEventKey(InputEvents::switchWeapons, event.code)) {
        // TSL's weapon swap queues through the leader's combat round, as the
        // HUD's button does.
        if (!event.repeat) {
            if (auto leader = _game.party().getLeader()) {
                leader->requestSwitchWeapons(false);
            }
        }
        return true;
    }
    // The action menus' keys take the entry a target column or a personal
    // bar shows; they do not repeat.
    const std::array<Keybind *, 3> targetKeys {
        &keybinds.targetLeftAction, &keybinds.targetMiddleAction, &keybinds.targetRightAction};
    for (int column = 0; column < static_cast<int>(targetKeys.size()); ++column) {
        if (targetKeys[column]->check(event.code)) {
            if (!event.repeat) {
                _game.pressTargetActionKey(column);
            }
            return true;
        }
    }
    const std::array<Keybind *, 4> personalKeys {
        &keybinds.personalPowerAction, &keybinds.personalMedicalAction, &keybinds.personalOtherAction,
        &keybinds.personalMinesAction};
    for (int bar = 0; bar < static_cast<int>(personalKeys.size()); ++bar) {
        if (personalKeys[bar]->check(event.code)) {
            if (!event.repeat) {
                _game.pressPersonalActionKey(bar);
            }
            return true;
        }
    }
    if (keybinds.cycleTargetLeft.check(event.code) || keybinds.cycleTargetRight.check(event.code)) {
        // Either key ends the choice of a party member to use an item on.
        _game.cancelPartyItemTarget();
        if (_game.cameraType() != CameraType::ThirdPerson) {
            return false;
        }
        _game.selectNearestObject(keybinds.cycleTargetLeft.check(event.code) ? 0 : 1);
        // In combat mode a new target may pause play, whether or not one was found.
        if (_game.partyCombatMode()) {
            _game.requestAutoPause(AutoPauseReason::NewTargetSelected);
        }
        return true;
    }

    return false;
}

} // namespace game

} // namespace reone
