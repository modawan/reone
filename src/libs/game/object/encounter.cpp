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

#include "reone/game/object/encounter.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <glm/gtx/norm.hpp>

#include "reone/game/combattables.h"
#include "reone/game/di/services.h"
#include "reone/game/event.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/script/runner.h"
#include "reone/game/shaperules.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"
#include "reone/system/randomutil.h"

using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

// The fields an encounter placed from its template takes from its area entry.
static const std::vector<std::string> kEntryFields {"XPosition", "YPosition", "ZPosition", "Geometry", "SpawnPointList"};

// An encounter placed from its template takes everything from the template
// but what its entry gives: its position, 0 where the entry has none, and its
// geometry and spawn points. A saved encounter takes everything from its
// record.
void Encounter::deserialize(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    std::string templateRes;
    std::shared_ptr<Gff> ute;
    if (!identityContext.isSerializedState() &&
        gff.readResRef(templateRes, "TemplateResRef")) {
        ute = _services.resource.gffs.get(templateRes, ResType::Ute);
    }
    if (ute) {
        deserializeAll(*ute, SerializedIdentityContext::templateResource(templateRes));
        captureAuthoredRecord(*ute, gff, kEntryFields);
        placeAtEntryPosition(gff);
        deserializeGeometry(gff);
        deserializeSpawnPoints(gff);
        updateTransform();
    } else {
        deserializeAll(gff, identityContext);
    }
    // The creature list is kept in descending challenge rating.
    std::stable_sort(_creatures.begin(), _creatures.end(), [](const auto &a, const auto &b) { return a._cr > b._cr; });
}

void Encounter::deserializeAll(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    deserializeRuntimeState(gff, identityContext);
    deserializeSavedRuntimeState(gff);
    if (gff.readString(_tag, "Tag")) {
        boost::to_lower(_tag);
    }

    if (gff.readLocString(_locName, "LocalizedName", _services.resource.strings)) {
        _name = _locName.str();
    }

    gff.readBool(_active, "Active");
    gff.readBool(_reset, "Reset");
    gff.readInt(_resetTime, "ResetTime");
    gff.readInt(_respawns, "Respawns");
    gff.readInt(_spawnOption, "SpawnOption");
    gff.readInt(_maxCreatures, "MaxCreatures");
    gff.readInt(_recCreatures, "RecCreatures");
    gff.readBool(_playerOnly, "PlayerOnly");
    gff.readEnum(_faction, "Faction");

    // index into encdifficulty.2da
    gff.readInt(_difficultyIndex, "DifficultyIndex");
    // The difficulty comes from the table row; a row without a value leaves
    // it as it was.
    if (const auto difficulty = _services.game.combatTables.encounterDifficulty(_difficultyIndex)) {
        _difficulty = *difficulty;
    }

    gff.readFloat(_position[0], "XPosition");
    gff.readFloat(_position[1], "YPosition");
    gff.readFloat(_position[2], "ZPosition");

    gff.readResRef(_onEntered, "OnEntered");
    gff.readResRef(_onExit, "OnExit");
    gff.readResRef(_onExhausted, "OnExhausted");
    gff.readResRef(_onHeartbeat, "OnHeartbeat");
    gff.readResRef(_onUserDefined, "OnUserDefined");

    deserializeCreatures(gff);
    deserializeGeometry(gff);
    deserializeSpawnPoints(gff);
    deserializePendingSpawns(gff);

    updateTransform();
}

void Encounter::deserializeSavedRuntimeState(const resource::Gff &gff) {
    _savedRuntimeState = SavedRuntimeState {};
    gff.readInt(_savedRuntimeState.areaListMaxSize, "AreaListMaxSize");
    gff.readInt(_savedRuntimeState.areaListSize, "AreaListSize");
    gff.readFloat(_savedRuntimeState.areaPoints, "AreaPoints");
    gff.readInt(_savedRuntimeState.currentSpawns, "CurrentSpawns");
    gff.readInt(_savedRuntimeState.customScriptId, "CustomScriptId");
    gff.readBool(_savedRuntimeState.exhausted, "Exhausted");
    gff.readDword(_savedRuntimeState.heartbeatDay, "HeartbeatDay");
    gff.readDword(_savedRuntimeState.heartbeatTime, "HeartbeatTime");
    gff.readDword(_savedRuntimeState.lastEntered, "LastEntered");
    gff.readDword(_savedRuntimeState.lastLeft, "LastLeft");
    gff.readDword(_savedRuntimeState.lastSpawnDay, "LastSpawnDay");
    gff.readDword(_savedRuntimeState.lastSpawnTime, "LastSpawnTime");
    gff.readInt(_savedRuntimeState.numberSpawned, "NumberSpawned");
    gff.readFloat(_savedRuntimeState.spawnPoolActive, "SpawnPoolActive");
    gff.readBool(_savedRuntimeState.started, "Started");
    if (_savedRuntimeState.lastEntered) {
        _savedReferenceIds.insert_or_assign(kLastEnteredReference, _savedRuntimeState.lastEntered);
    }
    if (_savedRuntimeState.lastLeft) {
        _savedReferenceIds.insert_or_assign(kLastLeftReference, _savedRuntimeState.lastLeft);
    }

    size_t index = 0;
    for (const auto &entry : gff.getList("AreaList")) {
        uint32_t id = 0;
        if (entry->readDword(id, "AreaObject")) {
            _savedRuntimeState.areaObjectIds.push_back(id);
            _savedReferenceIds.insert_or_assign(
                "EncounterArea/" + std::to_string(index), id);
        }
        ++index;
    }
}

std::shared_ptr<Object> Encounter::savedAreaObject(size_t index) const {
    return savedReference("EncounterArea/" + std::to_string(index));
}

void Encounter::deserializeCreatures(const resource::Gff &gff) {
    for (const auto &creatureGff : gff.getList("CreatureList")) {
        EncounterCreature creature;
        creatureGff->readDword(creature._appearance, "Appearance");
        creatureGff->readFloat(creature._cr, "CR");
        creatureGff->readResRef(creature._resRef, "ResRef");
        creatureGff->readBool(creature._singleSpawn, "SingleSpawn");
        creatureGff->readInt(creature._guaranteedCount, "GuaranteedCount");
        _creatures.push_back(std::move(creature));
    }
}

// A record with a geometry list, even an empty one, replaces the geometry.
void Encounter::deserializeGeometry(const resource::Gff &gff) {
    if (!gff.has("Geometry")) {
        return;
    }
    _geometry.clear();
    for (const auto &pointGff : gff.getList("Geometry")) {
        glm::vec3 point;
        pointGff->readFloat(point[0], "X");
        pointGff->readFloat(point[1], "Y");
        pointGff->readFloat(point[2], "Z");
        _geometry.push_back(point);
    }
}

// A record with a spawn point list, even an empty one, replaces the spawn
// points.
void Encounter::deserializeSpawnPoints(const resource::Gff &gff) {
    if (!gff.has("SpawnPointList")) {
        return;
    }
    _spawnPoints.clear();
    for (const auto &pointGff : gff.getList("SpawnPointList")) {
        SpawnPoint point;
        pointGff->readFloat(point.position[0], "X");
        pointGff->readFloat(point.position[1], "Y");
        pointGff->readFloat(point.position[2], "Z");
        pointGff->readFloat(point.orientation, "Orientation");
        _spawnPoints.push_back(point);
    }
}

void Encounter::deserializePendingSpawns(const resource::Gff &gff) {
    const auto list = gff.getList("SpawnList");
    if (list.empty()) {
        return;
    }
    _pendingSpawns.clear();
    for (const auto &entryGff : list) {
        PendingSpawn entry;
        entryGff->readResRef(entry.resRef, "SpawnResRef");
        entryGff->readFloat(entry.challengeRating, "SpawnCR");
        _pendingSpawns.push_back(std::move(entry));
    }
}

// Runtime

std::set<std::string> Encounter::creatureTemplates() const {
    std::set<std::string> templates;
    for (const auto &creature : _creatures) {
        templates.insert(creature._resRef);
    }
    return templates;
}

// An encounter creature's points in the first title's wave budget grow by
// half with each challenge rating; fractional ratings take the fractionalcr
// thresholds.
static constexpr float kCreaturePointBase = 1.5f;
static constexpr int kCreaturePointTableSize = 50;
// A spawn point hands its creature to the safe-location search within this radius.
static constexpr float kSpawnPointPlacementRadius = 20.0f;
// The first title's hostile tally counts creatures within this box around whoever set the encounter off.
static constexpr float kHostileTallyExtent = 30.0f;
// How long a wave that found no room waits before it tries again.
static constexpr float kNoRoomWaitSeconds = 0.5f;
// The spawn option of an encounter that spawns again; its respawn limit when it has none.
static constexpr int kContinuousSpawnOption = 1;
static constexpr int kUnlimitedRespawns = -1;
// The hostiles' points count at a quarter toward the level a wave is chosen for.
static constexpr double kHostilePointsShare = 0.25;
// A wave may overspend what is left of the budget by a tenth of it.
static constexpr float kBudgetToleranceDivisor = 10.0f;
// A cheaper creature costs at least this much less than the one it replaces.
static constexpr float kCheaperMargin = 0.001f;
static constexpr int kHeartbeatEvent = static_cast<int>(SavedSignalEventType::Heartbeat);
static constexpr int kEnteredEvent = static_cast<int>(SavedSignalEventType::Entered);
static constexpr int kExitedEvent = static_cast<int>(SavedSignalEventType::Exited);
static constexpr int kExhaustedEvent = static_cast<int>(SavedSignalEventType::EncounterExhausted);

void Encounter::update(float dt) {
    _noRoomWait = std::max(0.0f, _noRoomWait - dt);
    if (_noRoomWait == 0.0f) {
        spawnWave();
    }
    updateRespawn();
    if (_active) {
        updateHeartbeat();
    }
    Object::update(dt);
}

bool Encounter::contains(const glm::vec3 &point) const {
    return isInPolygon2D(glm::vec2(point - _position), _geometry) && isAtLevel(point);
}

bool Encounter::crosses(const glm::vec3 &from, const glm::vec3 &to) const {
    return shape::crossesOutline(glm::vec2(from - _position), glm::vec2(to - _position), _geometry) &&
           (isAtLevel(from) || isAtLevel(to));
}

bool Encounter::isAtLevel(const glm::vec3 &point) const {
    const auto area = spatialArea();
    return !area || area->get().isAtLevelOf(point, _position.z);
}

void Encounter::setActive(bool active) {
    _active = active;
    if (active) {
        spawnIfAppropriate(script::kObjectInvalid);
    }
}

// A difficulty outside the table leaves the encounter's as it was; a blank one
// sets 0.
void Encounter::setDifficulty(int difficultyIndex) {
    const auto &tables = _services.game.combatTables;
    if (difficultyIndex < 0 || difficultyIndex >= tables.encounterDifficultyCount()) {
        return;
    }
    _difficulty = tables.encounterDifficulty(difficultyIndex).value_or(0);
}

// The creature signals the encounter when it enters or leaves; the signal is
// handled with the other queued events rather than in the middle of its move.
// A step that passes through the outline signals both, in the order it
// crossed.
void Encounter::updateOccupancy(const std::shared_ptr<Creature> &creature, bool announce, std::optional<glm::vec3> from) {
    const bool inside = contains(creature->position());
    const bool known = _occupants.count(creature->id()) != 0;
    if (inside == known) {
        if (announce && from && crosses(*from, creature->position())) {
            _game.queuePassage(*this, creature, inside);
        }
        return;
    }
    if (inside) {
        _occupants.insert(creature->id());
    } else {
        _occupants.erase(creature->id());
    }
    if (announce) {
        _game.queueScriptEvent(*this, *creature,
                               Event(inside ? kEnteredEvent : kExitedEvent, {}, {}, {}, {creature}));
    }
}

void Encounter::receiveEnteredSignal(const std::shared_ptr<Object> &entering) {
    _savedReferences[kLastEnteredReference] = entering;
    const uint32_t enteringId = entering ? entering->id() : script::kObjectInvalid;
    spawnIfAppropriate(enteringId);
    _game.scriptRunner().run(_onEntered, _id);
}

void Encounter::receiveExitedSignal(const std::shared_ptr<Object> &exiting) {
    _savedReferences[kLastLeftReference] = exiting;
    _game.scriptRunner().run(_onExit, _id);
}

// A wave is chosen once per activation, when a creature hostile to the
// encounter stands inside it. The first title gives each wave a budget of its
// own.
void Encounter::spawnIfAppropriate(uint32_t triggeringId) {
    if (!_active || _savedRuntimeState.started) {
        return;
    }
    const auto activator = findActivator(triggeringId);
    if (!activator) {
        return;
    }
    _activator = activator;
    if (_game.isTSL()) {
        chooseWaveByCount();
    } else {
        chooseWaveByPoints(waveBudget(*activator));
    }
    _savedRuntimeState.started = true;
}

bool Encounter::isHostileTo(const Creature &creature) const {
    // A creature is hostile to the encounter when it is the faction's enemy.
    return isEnemyReputation(creature.getReputationFrom(_faction));
}

// A living creature hostile to the encounter inside it: the creature that just
// entered, or else the leader, or else any other. The creature that just
// entered counts wherever it stands within the area's width. A player-only
// encounter needs a player character or party member.
std::shared_ptr<Creature> Encounter::findActivator(uint32_t triggeringId) const {
    if (_geometry.empty()) {
        return nullptr;
    }
    auto area = _game.module()->area();
    float minX = _geometry.front().x;
    float maxX = minX;
    float minY = _geometry.front().y;
    float maxY = minY;
    for (const auto &point : _geometry) {
        minX = std::min(minX, point.x);
        maxX = std::max(maxX, point.x);
        minY = std::min(minY, point.y);
        maxY = std::max(maxY, point.y);
    }
    const auto leader = _game.party().getLeader();
    std::shared_ptr<Creature> activator;
    for (const auto &object : area->getObjectsByType(ObjectType::Creature)) {
        const auto &creature = static_cast<const Creature &>(*object);
        const glm::vec3 offset {creature.position() - _position};
        if (offset.x < minX || offset.x > maxX) {
            continue;
        }
        if (!isHostileTo(creature) || creature.isDead()) {
            continue;
        }
        if (creature.id() != triggeringId && (offset.y < minY || offset.y > maxY || !contains(creature.position()))) {
            continue;
        }
        if (_playerOnly && !creature.isPC() && !_game.party().isMember(creature)) {
            continue;
        }
        if (creature.id() == triggeringId) {
            return std::static_pointer_cast<Creature>(object);
        }
        if (!activator || object == leader) {
            activator = std::static_pointer_cast<Creature>(object);
        }
    }
    return activator;
}

void Encounter::chooseWaveByCount() {
    std::vector<PendingSpawn> wave;
    int wanted = _recCreatures + randomInt(0, std::max(0, _maxCreatures - _recCreatures));
    if (wanted > 0 && !_creatures.empty()) {
        // Single-spawn creatures come first, one each.
        bool allSingle = true;
        for (const auto &creature : _creatures) {
            if (wanted == 0) {
                break;
            }
            if (!creature._singleSpawn) {
                allSingle = false;
                continue;
            }
            wave.push_back(creature.pendingSpawn());
            --wanted;
        }
        if (wanted != 0 && !allSingle) {
            // Then each creature's guaranteed count.
            bool filled = false;
            for (const auto &creature : _creatures) {
                if (wanted == 0) {
                    break;
                }
                if (creature._singleSpawn) {
                    continue;
                }
                for (int copy = 0; copy < creature._guaranteedCount; ++copy) {
                    wave.push_back(creature.pendingSpawn());
                    if (copy == wanted - 1) {
                        filled = true;
                        break;
                    }
                }
                if (filled) {
                    break;
                }
                wanted -= creature._guaranteedCount;
            }
            // The rest are drawn at random among the others.
            if (!filled) {
                std::vector<PendingSpawn> pool;
                for (const auto &creature : _creatures) {
                    if (!creature._singleSpawn) {
                        pool.push_back(creature.pendingSpawn());
                    }
                }
                for (; wanted > 0; --wanted) {
                    wave.push_back(pool[randomInt(0, static_cast<int>(pool.size()) - 1)]);
                }
            }
        }
    }
    if (wave.empty()) {
        return;
    }
    _pendingSpawns.insert(_pendingSpawns.end(), wave.begin(), wave.end());
    _spawnPointIndex = 0;
    _spawnsAtPoint = 0;
    _spawnsPerPoint = 0;
}

// The chosen creatures appear at once, in order, as far as there is room; the
// rest are tried again a little later, or once one of the others is gone. One
// whose template is missing is left out. When none of the others is left and
// the next still finds no room, the rest never appear. The encounter is
// exhausted once none is left to appear and none to destroy.
void Encounter::spawnWave() {
    if (_pendingSpawns.empty()) {
        return;
    }
    while (!_pendingSpawns.empty()) {
        const auto result = spawnNext();
        if (result == SpawnResult::NoRoom) {
            _noRoomWait = kNoRoomWaitSeconds;
            break;
        }
        _pendingSpawns.erase(_pendingSpawns.begin());
    }
    const bool lastTry = std::exchange(_lastTry, false);
    if (_savedRuntimeState.numberSpawned != 0 || (!_pendingSpawns.empty() && !lastTry)) {
        return;
    }
    if (!_pendingSpawns.empty()) {
        warn(str(boost::format("Encounter %s has no room for the last %d of its creatures") % _tag % _pendingSpawns.size()));
        _pendingSpawns.clear();
    }
    exhaust();
}

// The spawn point the next creature appears round. In the first title it is
// the one furthest from whoever set the encounter off, or from the encounter
// when that creature is gone; in the sequel each takes an equal share of the
// wave in turn, at least one.
const Encounter::SpawnPoint &Encounter::nextSpawnPoint() {
    if (_game.isTSL()) {
        if (_spawnsPerPoint == 0) {
            _spawnsPerPoint = std::max(1, static_cast<int>(_pendingSpawns.size() / _spawnPoints.size()));
        }
        if (_spawnsAtPoint == _spawnsPerPoint) {
            _spawnPointIndex = (_spawnPointIndex + 1) % static_cast<int>(_spawnPoints.size());
            _spawnsAtPoint = 0;
        }
        return _spawnPoints[_spawnPointIndex];
    }
    const auto activator = _activator.resolve();
    const glm::vec3 from {activator ? activator->position() : _position};
    return *std::max_element(_spawnPoints.begin(), _spawnPoints.end(), [&from](const auto &a, const auto &b) {
        return glm::distance2(a.position, from) < glm::distance2(b.position, from);
    });
}

// A creature appears round its spawn point, facing as the point does; failing
// that, or without spawn points, at the first open spot in sight of the
// encounter's position.
Encounter::SpawnResult Encounter::spawnNext() {
    auto area = _game.module()->area();
    const auto &next = _pendingSpawns.front();
    auto creature = _game.newCreatureFromBlueprint(next.resRef);
    if (!creature) {
        warn(str(boost::format("Encounter %s names a missing creature: %s") % _tag % next.resRef));
        return SpawnResult::Missing;
    }
    const SpawnPoint *point = _spawnPoints.empty() ? nullptr : &nextSpawnPoint();
    std::optional<glm::vec3> placed;
    if (point) {
        placed = area->computeSafeLocation(point->position, kSpawnPointPlacementRadius, *creature, false);
    }
    if (!placed) {
        placed = area->findOpenSpotInSight(_position, *creature);
    }
    if (!placed) {
        _game.destroyRuntimeObjectGraph(creature);
        return SpawnResult::NoRoom;
    }
    creature->joinEncounter(*this);
    creature->setPosition(*placed);
    area->landObject(*creature);
    if (point) {
        // A spawn point's orientation is its clockwise bearing from north.
        creature->setFacing(-point->orientation);
        ++_spawnsAtPoint;
    }
    ++_savedRuntimeState.numberSpawned;
    area->add(creature);
    area->signalEntered(*creature);
    return SpawnResult::Spawned;
}

// A continuous encounter that resets re-arms once its reset time has passed
// since its wave was destroyed, up to its respawn limit (-1: without limit).
// It waits for a destruction stamp. A whole day passed re-arms it whatever
// its reset time.
void Encounter::updateRespawn() {
    auto &state = _savedRuntimeState;
    if (_spawnOption != kContinuousSpawnOption || !_reset || !isWorldTimeStamped(state.lastSpawnDay, state.lastSpawnTime)) {
        return;
    }
    const uint64_t since = _game.worldTimeSince(state.lastSpawnDay, state.lastSpawnTime);
    if (since < static_cast<uint64_t>(std::max<int32_t>(_resetTime, 0)) * kMillisecondsInSecond &&
        since < _game.millisecondsPerWorldDay()) {
        return;
    }
    if (state.currentSpawns >= _respawns && _respawns != kUnlimitedRespawns) {
        return;
    }
    ++state.currentSpawns;
    state.lastSpawnDay = 0;
    state.lastSpawnTime = 0;
    _active = true;
    spawnIfAppropriate(script::kObjectInvalid);
}

// A due heartbeat is signalled as an event; the first check, with no stamp,
// only starts the clock.
void Encounter::updateHeartbeat() {
    auto &state = _savedRuntimeState;
    if (!isHeartbeatDueSince(state.heartbeatDay, state.heartbeatTime)) {
        return;
    }
    const bool running = isWorldTimeStamped(state.heartbeatDay, state.heartbeatTime);
    stampHeartbeat(state.heartbeatDay, state.heartbeatTime);
    if (running) {
        _game.queueScriptEvent(*this, *this, Event(kHeartbeatEvent));
    }
}

void Encounter::receiveHeartbeatSignal() {
    if (!_onHeartbeat.empty()) {
        _game.scriptRunner().run(_onHeartbeat, _id);
    }
}

// The rest of the wave still waiting to appear gets one more try before the
// encounter is exhausted.
void Encounter::removeSpawnedCreature() {
    auto &state = _savedRuntimeState;
    if (state.numberSpawned == 0) {
        return;
    }
    --state.numberSpawned;
    _noRoomWait = 0.0f;
    if (state.numberSpawned != 0) {
        return;
    }
    if (_pendingSpawns.empty()) {
        exhaust();
    } else {
        _lastTry = true;
    }
}

void Encounter::exhaust() {
    auto &state = _savedRuntimeState;
    _game.queueScriptEvent(*this, *this, Event(kExhaustedEvent));
    if (_reset) {
        state.lastSpawnDay = _game.worldTimeDay();
        state.lastSpawnTime = _game.worldTimeOfDay();
    }
    for (auto &creature : _creatures) {
        creature._used = false;
        creature._tried = false;
    }
    _active = false;
    state.started = false;
}

void Encounter::receiveExhaustedSignal() {
    _game.scriptRunner().run(_onExhausted, _id);
}

// The first title's wave budget

float Encounter::creaturePoints(float challengeRating) const {
    if (challengeRating > 0.0f && challengeRating < 1.0f) {
        const auto &tables = _services.game.combatTables;
        if (challengeRating >= tables.fractionalChallengeMinimum(0)) {
            return 1.0f;
        }
        if (challengeRating >= tables.fractionalChallengeMinimum(1)) {
            return 1.0f / kCreaturePointBase;
        }
        if (challengeRating >= tables.fractionalChallengeMinimum(2)) {
            return std::pow(kCreaturePointBase, -2.0f);
        }
        if (challengeRating >= tables.fractionalChallengeMinimum(3)) {
            return std::pow(kCreaturePointBase, -3.0f);
        }
        return std::pow(kCreaturePointBase, -4.0f);
    }
    if (challengeRating >= 0.0f && challengeRating <= kCreaturePointTableSize) {
        return std::pow(kCreaturePointBase, std::trunc(challengeRating));
    }
    return std::pow(kCreaturePointBase, challengeRating);
}

float Encounter::minimumCreaturePoints() const {
    return _creatures.empty() ? 0.0f : creaturePoints(_creatures.back()._cr);
}

// The points of a creature two levels below the hostiles present (by their
// points' weight), raised by the encounter's difficulty.
float Encounter::waveBudget(const Creature &activator) {
    auto &state = _savedRuntimeState;
    state.areaPoints = tallyHostilePoints(activator);
    const double hostileLevel = std::log(static_cast<double>(state.areaPoints) * kHostilePointsShare) / std::log(static_cast<double>(kCreaturePointBase));
    const int level = static_cast<int>(hostileLevel + 0.5) + _difficulty;
    return creaturePoints(static_cast<float>(level - 1));
}

// Hostile living creatures around whoever set the encounter off, at their
// level's points; creatures other than player characters count at half their
// level.
float Encounter::tallyHostilePoints(const Creature &activator) const {
    auto area = _game.module()->area();
    float points = 0.0f;
    for (const auto &object : area->getObjectsByType(ObjectType::Creature)) {
        const auto &creature = static_cast<const Creature &>(*object);
        const glm::vec3 offset {creature.position() - activator.position()};
        if (std::abs(offset.x) > kHostileTallyExtent || std::abs(offset.y) > kHostileTallyExtent) {
            continue;
        }
        if (!isHostileTo(creature) || creature.isDead()) {
            continue;
        }
        int level = creature.attributes().getAggregateLevel();
        if (!creature.actsAsPC()) {
            level >>= 1;
        }
        points += creaturePoints(static_cast<float>(level));
    }
    return points;
}

void Encounter::chooseWaveByPoints(float budget) {
    const int recommended = _recCreatures - _savedRuntimeState.numberSpawned;
    std::vector<PendingSpawn> wave;
    chooseInitialWave(wave, budget);
    if (recommended > static_cast<int>(wave.size())) {
        if (budget > minimumCreaturePoints()) {
            int index = static_cast<int>(wave.size()) - 1;
            for (; index >= 0 && recommended > static_cast<int>(wave.size()); --index) {
                replaceWithCheaper(wave, static_cast<size_t>(index));
            }
            if (index < 0 && recommended > static_cast<int>(wave.size())) {
                padWave(wave);
            }
        } else {
            padWave(wave);
        }
    }
    _pendingSpawns.insert(_pendingSpawns.end(), wave.begin(), wave.end());
}

// Spend the budget from the highest challenge rating down: single-spawn
// creatures cost nothing, a creature alone at its rating is repeated while
// the budget lasts, and creatures sharing a rating are drawn among at random.
void Encounter::chooseInitialWave(std::vector<PendingSpawn> &wave, float budget) {
    const int limit = _maxCreatures - _savedRuntimeState.numberSpawned;
    float remaining = budget;
    const float tolerance = remaining / kBudgetToleranceDivisor;
    size_t index = 0;
    while (index < _creatures.size() && static_cast<int>(wave.size()) < limit && remaining > 0.0f) {
        auto &creature = _creatures[index];
        const float points = creaturePoints(creature._cr);
        if (creature._singleSpawn && !creature._used) {
            wave.push_back(creature.pendingSpawn());
            creature._used = true;
            ++index;
            continue;
        }
        if (creature._cr == 0.0f || points > remaining + tolerance) {
            ++index;
            continue;
        }
        if (index + 1 >= _creatures.size() || _creatures[index + 1]._cr != creature._cr) {
            while (!creature._singleSpawn && remaining + tolerance >= points && static_cast<int>(wave.size()) < limit) {
                wave.push_back(creature.pendingSpawn());
                remaining -= points;
            }
            ++index;
            continue;
        }
        size_t last = index;
        int singles = creature._singleSpawn ? 1 : 0;
        creature._tried = false;
        while (last + 1 < _creatures.size() && _creatures[last + 1]._cr == creature._cr) {
            ++last;
            _creatures[last]._tried = false;
            if (_creatures[last]._singleSpawn) {
                ++singles;
            }
        }
        const int groupSize = static_cast<int>(last - index + 1);
        int tried = 0;
        size_t pick;
        do {
            pick = index + randomInt(0, groupSize - 1);
            auto &candidate = _creatures[pick];
            if (!candidate._singleSpawn || !candidate._used) {
                wave.push_back(candidate.pendingSpawn());
                candidate._used = true;
                remaining -= creaturePoints(candidate._cr);
            }
            if (!candidate._tried) {
                candidate._tried = true;
                ++tried;
            }
            if (singles == groupSize && tried == groupSize) {
                break;
            }
        } while (remaining + tolerance >= creaturePoints(_creatures[pick]._cr) && static_cast<int>(wave.size()) < limit);
        index = last + 1;
    }
}

// Swap a chosen creature for cheaper ones worth less than it in total.
void Encounter::replaceWithCheaper(std::vector<PendingSpawn> &wave, size_t index) {
    const float budgetPoints = creaturePoints(wave[index].challengeRating);
    if (budgetPoints == minimumCreaturePoints()) {
        return;
    }
    // A creature swapped out may be chosen again.
    const auto swapped = std::find_if(_creatures.begin(), _creatures.end(), [&](const auto &creature) {
        return creature._used && creature._cr == wave[index].challengeRating && creature._resRef == wave[index].resRef;
    });
    if (swapped != _creatures.end()) {
        swapped->_used = false;
    }
    wave.erase(wave.begin() + static_cast<std::ptrdiff_t>(index));
    float budget = budgetPoints;
    const float ceiling = budgetPoints - kCheaperMargin;
    const int recommended = _recCreatures - _savedRuntimeState.numberSpawned;
    for (size_t i = 0; i < _creatures.size() && static_cast<int>(wave.size()) <= recommended; ++i) {
        auto &creature = _creatures[i];
        const float points = creaturePoints(creature._cr);
        while (budget >= points && ceiling >= points && static_cast<int>(wave.size()) < _maxCreatures) {
            if (creature._singleSpawn && creature._used) {
                break;
            }
            wave.push_back(creature.pendingSpawn());
            creature._used = true;
            budget -= points;
        }
    }
}

// Fill up to the recommended count from the cheapest creatures up, drawing
// at random among those of equal points.
void Encounter::padWave(std::vector<PendingSpawn> &wave) {
    int needed = _recCreatures - _savedRuntimeState.numberSpawned - static_cast<int>(wave.size());
    float previous = 0.0f;
    while (needed > 0) {
        int found = -1;
        for (int i = static_cast<int>(_creatures.size()) - 1; i >= 0; --i) {
            const auto &creature = _creatures[i];
            if (creaturePoints(creature._cr) > previous && (!creature._singleSpawn || !creature._used)) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            return;
        }
        const float points = creaturePoints(_creatures[found]._cr);
        previous = points;
        int first = -1;
        int last = -1;
        int singles = 0;
        for (int i = 0; i < static_cast<int>(_creatures.size()); ++i) {
            if (creaturePoints(_creatures[i]._cr) != points) {
                continue;
            }
            if (first < 0) {
                first = i;
            }
            last = i;
            _creatures[i]._tried = false;
            if (_creatures[i]._singleSpawn) {
                ++singles;
            }
        }
        const int groupSize = last - first + 1;
        int tried = 0;
        bool exhaustedGroup = false;
        do {
            auto &candidate = _creatures[first + randomInt(0, groupSize - 1)];
            if (!candidate._singleSpawn || !candidate._used) {
                wave.push_back(candidate.pendingSpawn());
                candidate._used = true;
                --needed;
            }
            if (!candidate._tried) {
                candidate._tried = true;
                ++tried;
            }
            if (groupSize == singles && tried == singles) {
                exhaustedGroup = true;
            }
        } while (!exhaustedGroup && needed > 0);
    }
}

} // namespace game

} // namespace reone
