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

#include "reone/game/object/area.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>

#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/audio/source.h"
#include "reone/game/action/appear.h"
#include "reone/game/animations.h"
#include "reone/game/camerastyles.h"
#include "reone/game/combattables.h"
#include "reone/game/d20/class.h"
#include "reone/game/di/services.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/linkeffects.h"
#include "reone/game/effect/resurrection.h"
#include "reone/game/effect/visual.h"
#include "reone/game/game.h"
#include "reone/game/gui/map.h"
#include "reone/game/location.h"
#include "reone/game/minigame.h"
#include "reone/game/object/areaofeffect.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/room.h"
#include "reone/game/script/runner.h"
#include "reone/game/surfaces.h"
#include "reone/game/twodautil.h"
#include "reone/game/types.h"
#include "reone/game/visualeffects.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/grass.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/walkmesh.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/layouts.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/paths.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/provider/visibilities.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"
#include "reone/scene/animeventlistener.h"
#include "reone/scene/collision.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/grass.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/sound.h"
#include "reone/scene/node/trigger.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/types.h"
#include "reone/script/executioncontext.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/randomutil.h"

using namespace reone::audio;
using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

namespace game {

static constexpr float kDefaultFieldOfView = 75.0f;
// Perception passes: the controlled creature looks around five times a
// second, other creatures every four seconds.
static constexpr float kLeaderPerceptionPass = 0.2f;
static constexpr float kPerceptionPass = 4.0f;
// Squared thickness of a door or other object both sounds run into, or of
// anything only one of them runs into.
static constexpr float kSharedObstacleThickness2 = 0.16f;
// Listen penalties: for any obstacle where the area routes sound around obstacles,
// and for each whole metre of obstacle elsewhere.
static constexpr int kSoundDetourPenalty = 2;
static constexpr int kSoundWallPenaltyPerMetre = 5;
// Every surface material, for lines that any face stops.
static const std::set<uint32_t> kEverySurface = [] {
    std::set<uint32_t> materials;
    for (uint32_t material = 0; material < Walkmesh::kSurfaceMaterialCount; ++material) {
        materials.insert(material);
    }
    return materials;
}();

static constexpr float kMaxCollisionDistance = 8.0f;
static constexpr float kMaxCollisionDistance2 = kMaxCollisionDistance * kMaxCollisionDistance;
static constexpr float kCreatureCollisionEpsilon = 0.01f;

// Party members are placed within this radius of their formation spot.
static constexpr float kPartyPlacementRadius = 10.0f;
// A creature placed by the area file or created by a script whose position
// is off walkable ground, inside a door or placeable, or taken by another
// creature stands at the first safe spot this far around it that it can walk
// to.
static constexpr float kCreaturePlacementRadius = 20.0f;
// The leader enters an area on the first safe spot this near its entry point,
// or on the entry point itself when there is none.
static constexpr float kEntryPlacementRadius = 20.0f;
// A party member or puppet spawned by a script stands at the first safe spot
// this near its location.
static constexpr float kPartySpawnPlacementRadius = 20.0f;
// A follower over no room goes back to the first safe spot this near its
// follow point.
static constexpr float kFollowerRecoveryRadius = 5.0f;
// A safe spot's walkmesh check reaches this far below the feet.
static constexpr float kSafeLocationFloorBand = 0.1f;
// A safe spot's room is looked for this far from it.
static constexpr glm::vec3 kSafeLocationRoomOffset {-0.01f, -0.01f, -0.1f};
// The ground height in a room with no face under the point.
static constexpr float kNoRoomFaceHeight = -9.0f;
// Door walls are looked for round the position a safe spot is searched from
// along a diagonal reaching this far either way in x and y, and along the way
// to a spot from this far below the lower of its ends.
static constexpr float kSafeLocationDoorProbe = 0.01f;
static constexpr float kSafeLocationDoorBand = 0.1f;
// The open-spot search stops at rings this far out, and takes no ring spot
// farther than this from the centre.
static constexpr float kOpenSpotSearchExtent = 20.0f;
static constexpr float kOpenSpotMaxDistance = 30.0f;
// Creatures in the way of a corpse bag are looked for this far around its
// collision box, and each is placed within this radius of its pushed spot.
static constexpr float kBudgeMargin = 3.0f;
static constexpr float kBudgePlacementRadius = 10.0f;

static CameraStyle g_defaultCameraStyle {"", 3.2f, 83.0f, 0.45f, 55.0f};
static constexpr int kCombatCameraStyle = 8;

// ARE flags
static constexpr uint32_t kInteriorAreaFlag = 0x1;
static constexpr uint32_t kUndergroundAreaFlag = 0x2;

static const std::string kSunModel = "gidy_sun";
static const std::string kSunAmbientLight = "gidy_sun_amb";
static const std::string kSunDiffuseLight = "gidy_sun_diff";
static constexpr glm::vec3 kSunPosition {4000.0f, 4500.0f, 7000.0f};

static bool sweepCircle(
    const glm::vec2 &origin,
    const glm::vec2 &destination,
    const glm::vec2 &center,
    float radius,
    float &outTime,
    glm::vec2 &outNormal) {
    glm::vec2 movement(destination - origin);
    float movementLength2 = glm::dot(movement, movement);
    if (movementLength2 == 0.0f) {
        return false;
    }

    glm::vec2 offset(origin - center);
    float radius2 = radius * radius;
    float originDistance2 = glm::dot(offset, offset);
    if (originDistance2 <= radius2) {
        if (originDistance2 == 0.0f || glm::dot(movement, offset) >= 0.0f) {
            return false;
        }

        outTime = 0.0f;
        outNormal = glm::normalize(offset);
        return true;
    }

    float projection = glm::dot(offset, movement);
    float discriminant = projection * projection - movementLength2 * (originDistance2 - radius2);
    if (discriminant < 0.0f) {
        return false;
    }

    float time = (-projection - std::sqrt(discriminant)) / movementLength2;
    if (time < 0.0f || time > 1.0f) {
        return false;
    }

    glm::vec2 contact(origin + movement * time);
    outTime = time;
    outNormal = glm::normalize(contact - center);
    return true;
}

Area::Area(
    uint32_t id,
    std::string sceneName,
    Game &game,
    ServicesView &services) :
    Object(
        id,
        ObjectType::Area,
        "",
        game,
        services),
    _sceneName(std::move(sceneName)) {

    init();
}

void Area::init() {
    _objectsByType.insert(std::make_pair(ObjectType::Creature, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Item, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Trigger, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Door, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::AreaOfEffect, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Waypoint, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Placeable, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Store, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Encounter, ObjectList()));
    _objectsByType.insert(std::make_pair(ObjectType::Sound, ObjectList()));
}

void Area::load(
    std::string name,
    const Gff &are,
    const Gff &git,
    const SerializedIdentityContext &identityContext) {
    // The creatures the area places are built while it loads, before the
    // module takes it, and take its default reflection.
    struct LoadingArea {
        Game &game;
        const Area *previous;

        LoadingArea(Game &owner, const Area &area) :
            game(owner), previous(owner._loadingArea) {
            game._loadingArea = &area;
        }
        ~LoadingArea() { game._loadingArea = previous; }
    } loading {_game, *this};

    _name = std::move(name);
    if (identityContext.isSerializedState()) {
        _game.captureSaveResourceShadow(
            {SaveResourceKind::AreaAre, _name}, are);
        _game.captureSaveResourceShadow(
            {SaveResourceKind::AreaGit, _name}, git);
    }

    auto areParsed = resource::generated::parseARE(are);
    // The area's locals are kept in its GIT.
    deserializeRuntimeState(git, identityContext);

    _unescapable = areParsed.Unescapable;
    _transitDisabled = areParsed.DisableTransit != 0;
    // The area file's restrict mode goes through the setter, so a change ends
    // the party's stealth.
    setPlayerRestrictMode(are.getUint("RestrictMode"));
    _transitionPending = are.getBool("TransPending");
    _transitionPendingNextId = are.getUint("TransPendNextID");
    _transitionPendingCurrentId = are.getUint("TransPendCurrID");
    // An area file gives the stealth experience pool; one that leaves its
    // current amount out starts it full.
    std::optional<uint32_t> currentStealthXP;
    if (are.has("StealthXPCurrent")) {
        currentStealthXP = are.getUint("StealthXPCurrent");
    }
    loadStealthXP(areParsed.StealthXPMax, currentStealthXP, areParsed.StealthXPLoss, areParsed.StealthXPEnabled);
    loadARE(areParsed);
    loadMap(are);
    loadPartSounds(are);
    loadLYT();
    _game.loadProgress(70);
    attachPartSounds();
    loadGIT(git, identityContext);
    _game.loadProgress(90);
    loadVIS();
}

void Area::activate() {
    // The map screen draws whichever area is active, while loaded areas are
    // cached. Point it back at this area whenever a cached module becomes
    // active again; the exploration it shows stays with the area.
    _game.map().load(_name);
    applySceneProperties();
    if (_sun) {
        _services.scene.graphs.get(_sceneName).addRoot(_sun);
    }

    for (auto &pair : _rooms) {
        attachRoomToSceneGraph(*pair.second);
        // Enable room walkmeshes for initial party landing; loadParty recalculates visibility after placement.
        pair.second->setVisible(true);
    }
    _services.scene.graphs.get(_sceneName).setRoomWalkmeshes(_layoutWalkmeshes);
    for (auto &object : _objects) {
        attachObjectToSceneGraph(object);
    }
}

void Area::loadARE(const resource::generated::ARE &are) {
    // The area's name: its own text or, without one, its talk table entry.
    _localizedName = Gff::toLocString(are.Name, _services.resource.strings).str();
    // Scripts compare the area's tag, as read by GetTag(GetArea(...)).
    _tag = boost::to_lower_copy(are.Tag);
    _defaultEnvironmentMap = boost::to_lower_copy(are.DefaultEnvMap);

    loadCameraStyle(are);
    loadAmbientColor(are);
    loadScripts(are);
    loadHearing(are);
    loadGrass(are);
    loadFog(are);
    loadWind(are);
    loadSun(are);
    loadMiniGame(are);
    _roomAudio.clear();
    // A listed room without an AmbientScale reads 0, which silences its
    // ambience.
    for (const auto &room : are.Rooms) {
        _roomAudio.emplace(boost::to_lower_copy(room.RoomName), RoomAudio {room.EnvAudio, room.AmbientScale});
    }
    _roomForceRatings.clear();
    if (_game.isTSL()) {
        for (const auto &room : are.Rooms) {
            _roomForceRatings.emplace(
                boost::to_lower_copy(room.RoomName), room.ForceRating);
        }
    }
}

void Area::loadCameraStyle(const resource::generated::ARE &are) {
    // Area
    int areaStyleIdx = are.CameraStyle;
    std::shared_ptr<CameraStyle> areaStyle(_services.game.cameraStyles.get(areaStyleIdx));
    if (areaStyle) {
        _camStyleDefault = *areaStyle;
    } else {
        _camStyleDefault = g_defaultCameraStyle;
    }

    // Combat uses a fixed style row.
    auto combatStyle = _services.game.cameraStyles.get(kCombatCameraStyle);
    if (combatStyle) {
        _camStyleCombat = *combatStyle;
    } else {
        _camStyleCombat = g_defaultCameraStyle;
    }
}

void Area::loadAmbientColor(const resource::generated::ARE &are) {
    _ambientColor = Gff::colorFromUint32(are.DynAmbientColor);

    applySceneProperties();
}

void Area::loadScripts(const resource::generated::ARE &are) {
    _onEnter = are.OnEnter;
    _onExit = are.OnExit;
    _onHeartbeat = are.OnHeartbeat;
    _onUserDefined = are.OnUserDefined;
}

void Area::loadMap(const resource::Gff &are) {
    // An area carries a map only when its map image exists. Without one its
    // map settings go unread.
    const std::string image(AreaMapState::imageResRef(_name));
    if (_services.resource.textures.get(image, TextureUsage::AreaMap)) {
        _mapState.load(_game.gameId(), _name, are);
    } else if (auto map = are.findStruct("Map"); map && map->getInt("MapResX") != 0) {
        warn(str(boost::format("Area %s carries no map: its map image %s is missing") % _name % image), LogChannel::Game);
    }
    _game.map().load(_name);
}

void Area::updateMapData() {
    // The whole party reveals the map it walks through, not just its leader.
    auto &party = _game.party();
    // A place in the party can name no one for a while, and reveals nothing.
    for (int index = 0; index < party.getSize(); ++index) {
        if (auto member = party.getMember(index)) {
            _mapState.setExplored(glm::vec2(member->position()), AreaMapState::kPartyRevealRadius);
        }
    }
}

void Area::setPlayerRestrictMode(int value) {
    if (value != 0 && value != _playerRestrictMode) {
        _game.party().endStealth(true);
    }
    _playerRestrictMode = value;
}

void Area::restoreRestrictions(const Gff &git) {
    auto properties = git.findStruct("AreaProperties");
    if (!properties) {
        return;
    }
    uint8_t mode = 0;
    if (properties->readByte(mode, "RestrictMode")) {
        _playerRestrictMode = mode;
    }
    properties->readBool(_transitDisabled, "DisableTransit");
}

void Area::setTransitionPending(bool pending, int id) {
    _transitionPending = pending;
    _transitionPendingCurrentId = static_cast<uint8_t>(id);
    if (pending) {
        _game.stopMovement();
    }
}

// A transition waits this long for its second signal, while the screen fades
// out over this many seconds.
static constexpr uint32_t kTransitionDelayMilliseconds = 500;
static constexpr float kTransitionFadeLength = 0.5f;

void Area::passTransition(const std::shared_ptr<Object> &traveller, std::optional<int> transition,
                          const std::string &module, const std::string &waypoint,
                          const std::function<void(const Creature &traveller, int transition, uint32_t delayMilliseconds)> &sendAgain) {
    auto creature = traveller ? dyn_cast<Creature>(traveller) : nullptr;
    if (!creature || _game.isDialogUnderWay()) {
        // A transition given up takes its fade with it.
        if (_transitionPending) {
            _game.globalFade().stop();
        }
        setTransitionPending(false, 0);
        return;
    }
    if (module.empty()) {
        return;
    }
    if (_transitionPending) {
        if (transition != transitionPendingId()) {
            return;
        }
        if (creature->isDead() || creature->isTemporarilyDead()) {
            _game.globalFade().stop();
        } else {
            _game.scheduleModuleTransition(module, waypoint);
        }
        setTransitionPending(false, 0);
        return;
    }
    Party &party = _game.party();
    if (!party.movesBetweenModules(*creature) || !party.admitTraveller(*creature)) {
        return;
    }
    const int id = nextTransitionPendingId();
    sendAgain(*creature, id, kTransitionDelayMilliseconds);
    _game.globalFade().request(GlobalFade::Direction::Out, 0.0f, kTransitionFadeLength);
    setTransitionPending(true, id);
    // The transition unpauses play at once.
    _game.setPausedNow(false);
}

void Area::loadHearing(const resource::generated::ARE &are) {
    _interior = (are.Flags & kInteriorAreaFlag) != 0;
    _underground = (are.Flags & kUndergroundAreaFlag) != 0;
    _modListenCheck = are.ModListenCheck;
}

void Area::loadStealthXP(std::optional<uint32_t> max, std::optional<uint32_t> current,
                         std::optional<uint32_t> decrement, std::optional<uint32_t> enabled) {
    setMaxStealthXP(max.value_or(_maxStealthXP));
    setCurrentStealthXP(current.value_or(_maxStealthXP));
    _stealthXPDecrement = decrement.value_or(_stealthXPDecrement);
    if (enabled) {
        _stealthXPEnabled = static_cast<int>(*enabled);
    }
}

void Area::loadGrass(const resource::generated::ARE &are) {
    std::string texName(boost::to_lower_copy(are.Grass_TexName));
    if (!texName.empty()) {
        _grass.texture = _services.resource.textures.get(texName, TextureUsage::Sprite);
        if (_grass.texture) {
            _grass.tops = measureGrassTops(*_grass.texture);
        }
    }
    _grass.density = are.Grass_Density;
    _grass.quadSize = are.Grass_QuadSize;
    _grass.selfIllumColor = Gff::colorFromUint32(are.Grass_Emissive);
    _grass.materials = _services.game.surfaces.getGrassSurfaces();
    _grass.probabilities = glm::vec4(are.Grass_Prob_LL, are.Grass_Prob_LR, are.Grass_Prob_UL, are.Grass_Prob_UR);
}

void Area::loadFog(const resource::generated::ARE &are) {
    _fogEnabled = are.SunFogOn;
    _fogNear = are.SunFogNear;
    _fogFar = are.SunFogFar;
    _sunFogColor = are.SunFogColor;

    applySceneProperties();
}

void Area::loadWind(const resource::generated::ARE &are) {
    _windPower = are.WindPower;

    applySceneProperties();
}

void Area::loadSun(const resource::generated::ARE &are) {
    if (are.SunAmbientColor == 0 && are.SunDiffuseColor == 0) {
        return;
    }
    auto model = _services.resource.models.get(kSunModel);
    if (!model) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    // Like a room's lights, the sun's shine wherever the party stands.
    _sun = sceneGraph.newModel(model, ModelUsage::Room);
    _sun->setLocalTransform(glm::translate(kSunPosition));
    const auto setLight = [this](const std::string &name, uint32_t color) {
        auto *part = _sun->findPart(name);
        if (!part || part->type() != SceneNodeType::Light) {
            return;
        }
        static_cast<LightSceneNode &>(*part).setColor(Gff::colorFromUint32(color));
        // A black light gives nothing, and does not cast shadows either.
        part->setEnabled(color != 0);
    };
    setLight(kSunAmbientLight, are.SunAmbientColor);
    setLight(kSunDiffuseLight, are.SunDiffuseColor);
    sceneGraph.addRoot(_sun);
}

// Gusts turn a wind well to either side but barely tilt it, more the stronger
// it is.
static WindProperties windOfPower(int power) {
    WindProperties wind;
    const auto direction = glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f));
    switch (power) {
    case 1:
        wind.velocity = direction;
        wind.yawDeviation = glm::radians(100.0f);
        wind.pitchDeviation = glm::radians(3.0f);
        break;
    case 2:
        wind.velocity = 2.0f * direction;
        wind.yawDeviation = glm::radians(150.0f);
        wind.pitchDeviation = glm::radians(5.0f);
        break;
    default:
        break;
    }
    return wind;
}

void Area::loadMiniGame(const resource::generated::ARE &are) {
    _miniGameSpec = parseMinigameSpec(are);
}

void Area::applySceneProperties() {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    sceneGraph.setAmbientLightColor(_ambientColor);

    auto fogProperties = FogProperties();
    fogProperties.enabled = _fogEnabled;
    fogProperties.nearPlane = _fogNear;
    fogProperties.farPlane = _fogFar;
    fogProperties.color = fogColor();
    sceneGraph.setFog(fogProperties);

    sceneGraph.setWind(windOfPower(_windPower));
}

void Area::setFogColor(const glm::vec3 &color) {
    const auto channel = [](float value) {
        return static_cast<uint32_t>(static_cast<uint8_t>(static_cast<int>(value * 255.0f)));
    };
    _sunFogColor = channel(color.r) | channel(color.g) << 8 | channel(color.b) << 16;
    auto fogProperties = FogProperties();
    fogProperties.enabled = _fogEnabled;
    fogProperties.nearPlane = _fogNear;
    fogProperties.farPlane = _fogFar;
    fogProperties.color = color;
    _services.scene.graphs.get(_sceneName).setFog(fogProperties);
}

void Area::loadGIT(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    _game.reserveSavedObjectIds(gff, identityContext, SerializedGraphRoot::AreaGit);
    loadProperties(gff);
    // The area file sized the exploration grid; put back what was explored.
    _mapState.loadFromGit(gff);
    // The lists are read in this order, which is the order their objects
    // come in by tag.
    loadCreatures(gff, identityContext);
    loadItems(gff, identityContext);
    loadDoors(gff, identityContext);
    loadTriggers(gff, identityContext);
    loadEncounters(gff, identityContext);
    loadWaypoints(gff, identityContext);
    loadSounds(gff, identityContext);
    loadPlaceables(gff, identityContext);
    loadStores(gff, identityContext);
    loadAreaEffects(gff, identityContext);
    loadCameras(gff, identityContext);
    _instanceListEnd = _game.nextRuntimeIncarnation();
}

void Area::loadProperties(const resource::Gff &git) {
    // A field the area file leaves out keeps its current value. The restrict
    // mode and TSL's disabled transit are kept from the area file here (see
    // restoreRestrictions).
    // Where nothing says whether rain or snow falls, it is as the last roll
    // left it.
    if (git.readBool(_weatherRolled, "WeatherStarted")) {
        _weatherOn = _weatherRolled;
    }
    git.readBool(_weatherOn, "WeatherOn");
    git.readFloat(_weatherTimer, "WeatherTimer");
    auto properties = git.findStruct("AreaProperties");
    if (!properties) {
        return;
    }
    auto field = [&properties](const std::string &name) -> std::optional<uint32_t> {
        if (!properties->has(name)) {
            return std::nullopt;
        }
        return properties->getUint(name);
    };
    loadStealthXP(field("StealthXPMax"), field("StealthXPCurrent"), field("StealthXPLoss"), field("StealthXPEnabled"));
    if (properties->has("Unescapable")) {
        _unescapable = properties->getUint("Unescapable");
    }
    properties->readBool(_transitionPending, "TransPending");
    properties->readByte(_transitionPendingNextId, "TransPendNextID");
    properties->readByte(_transitionPendingCurrentId, "TransPendCurrID");
    properties->readDword(_sunFogColor, "SunFogColor");
    auto &audio = _ambientAudio;
    properties->readInt(audio.musicDelay, "MusicDelay");
    properties->readInt(audio.musicDay, "MusicDay");
    properties->readInt(audio.musicNight, "MusicNight");
    properties->readInt(audio.musicBattle, "MusicBattle");
    properties->readInt(audio.ambientSoundDay, "AmbientSndDay");
    properties->readInt(audio.ambientSoundNight, "AmbientSndNight");
    properties->readInt(audio.ambientSoundDayVolume, "AmbientSndDayVol");
    properties->readInt(audio.ambientSoundNightVolume, "AmbientSndNitVol");
}

void Area::loadCreatures(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (const auto &creatureGff : gff.getList("Creature List")) {
        // An instance placed from a template has none when its template is
        // missing, and is left out.
        if (!identityContext.isSerializedState()) {
            std::string templateResRef;
            if (!creatureGff->readResRef(templateResRef, "TemplateResRef") ||
                !Creature::findTemplate(_services.resource.gffs, templateResRef)) {
                continue;
            }
        }
        auto creature = _game.newCreature(*creatureGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            creature->captureSaveRecord(*creatureGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        creature->setPosition(placedCreaturePosition(creature->position(), *creature));
        landObject(*creature);
        add(creature);
        _game.loadYield();
    }
}

// An entry of a module's area places its template: one that names no
// template, or whose template is missing, places nothing. A saved entry
// places its own record.
static bool placesObject(IGffs &gffs, const Gff &entry, const SerializedIdentityContext &identityContext,
                         const std::string &templateField, ResType templateType) {
    if (identityContext.isSerializedState()) {
        return true;
    }
    std::string templateResRef;
    return entry.readResRef(templateResRef, templateField) && gffs.get(templateResRef, templateType);
}

void Area::loadDoors(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &doorGff : gff.getList("Door List")) {
        if (!placesObject(_services.resource.gffs, *doorGff, identityContext, "TemplateResRef", ResType::Utd)) {
            continue;
        }
        auto door = _game.newDoor(*doorGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            door->captureSaveRecord(*doorGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(door);
        _game.loadYield();
    }
}

void Area::loadPlaceables(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &placeableGff : gff.getList("Placeable List")) {
        if (!placesObject(_services.resource.gffs, *placeableGff, identityContext, "TemplateResRef", ResType::Utp)) {
            continue;
        }
        auto placeable = _game.newPlaceable(*placeableGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            placeable->captureSaveRecord(*placeableGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(placeable);
        _game.loadYield();
    }
}

void Area::loadWaypoints(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &waypointGff : gff.getList("WaypointList")) {
        auto waypoint = _game.newWaypoint(*waypointGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            waypoint->captureSaveRecord(*waypointGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(waypoint);
        // A loaded waypoint stands on the ground.
        landObject(*waypoint);
    }
}

void Area::loadTriggers(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &triggerGff : gff.getList("TriggerList")) {
        if (!placesObject(_services.resource.gffs, *triggerGff, identityContext, "TemplateResRef", ResType::Utt)) {
            continue;
        }
        auto trigger = _game.newTrigger(*triggerGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            trigger->captureSaveRecord(*triggerGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(trigger);
    }
}

void Area::loadSounds(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &soundGff : gff.getList("SoundList")) {
        if (!placesObject(_services.resource.gffs, *soundGff, identityContext, "TemplateResRef", ResType::Uts)) {
            continue;
        }
        auto sound = _game.newSound(*soundGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            sound->captureSaveRecord(*soundGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(sound);
    }
}

void Area::loadCameras(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &cameraGff : gff.getList("CameraList")) {
        std::vector<std::shared_ptr<Object>> noObsolete;
        std::shared_ptr<StaticCamera> camera;
        _game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                camera = _game.newStaticCamera(_sceneName);
                camera->deserialize(*cameraGff);
            },
            []() noexcept {});
        if (identityContext.isSerializedState()) {
            camera->captureSaveRecord(*cameraGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(camera);
    }
}

// Whether a record lists geometry without points.
static bool hasEmptyGeometryList(const Gff &record) {
    return record.has("Geometry") && record.getList("Geometry").empty();
}

// An encounter whose entry has a geometry list without points is not placed.
void Area::loadEncounters(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &encounterGff : gff.getList("Encounter List")) {
        if (!placesObject(_services.resource.gffs, *encounterGff, identityContext, "TemplateResRef", ResType::Ute) ||
            hasEmptyGeometryList(*encounterGff)) {
            continue;
        }
        auto encounter = _game.newEncounter(*encounterGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            encounter->captureSaveRecord(*encounterGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(encounter);
    }
}

void Area::loadStores(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &storeGff : gff.getList("StoreList")) {
        if (!placesObject(_services.resource.gffs, *storeGff, identityContext, "ResRef", ResType::Utm)) {
            continue;
        }
        auto store = _game.newStore(*storeGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            store->captureSaveRecord(*storeGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(store);
    }
}


void Area::loadItems(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    for (auto &itemGff : gff.getList("List")) {
        // A module's area places an item's template where its entry says and
        // nothing more of the entry; an item without a template is left out.
        if (!identityContext.isSerializedState()) {
            std::string templateResRef;
            if (!itemGff->readResRef(templateResRef, "TemplateResRef") ||
                !_services.resource.gffs.get(templateResRef, ResType::Uti)) {
                continue;
            }
            auto item = _game.newItemFromBlueprint(templateResRef);
            item->deserializePlacement(*itemGff);
            add(item);
            continue;
        }
        auto item = _game.newItem(*itemGff, identityContext);
        if (identityContext.isSerializedState()) {
            item->captureSaveRecord(*itemGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(item);
    }
}

void Area::loadAreaEffects(const resource::Gff &gff, const SerializedIdentityContext &identityContext) {
    // Each placed area of effect notes the creatures around it again; a
    // restored game records them without signalling.
    for (auto &areaEffectGff : gff.getList("AreaEffectList")) {
        if (areaEffectGff->type() != AreaOfEffect::kSaveStructType) {
            continue;
        }
        auto areaOfEffect = _game.newAreaOfEffect(*areaEffectGff, identityContext, _sceneName);
        if (identityContext.isSerializedState()) {
            areaOfEffect->captureSaveRecord(*areaEffectGff, identityContext, {SaveRecordOriginKind::ActiveGitObject, _name});
        }
        add(areaOfEffect);
        areaOfEffect->fixCorners();
        areaOfEffect->scanOccupants(!identityContext.isSerializedState());
    }
}

namespace {

/** A room model's omen events start its part sounds. */
class PartSoundEventListener : public scene::IAnimationEventListener {
public:
    PartSoundEventListener(std::function<void(const std::string &)> play) :
        _play(std::move(play)) {
    }

    void onEventSignalled(const std::string &name) override { _play(name); }

private:
    std::function<void(const std::string &)> _play;
};

} // namespace

void Area::loadPartSounds(const resource::Gff &are) {
    _partSounds.clear();
    // An interior has no weather.
    static constexpr uint32_t kInteriorAreaFlag = 1;
    if ((are.getUint("Flags") & kInteriorAreaFlag) == 0) {
        _chanceRain = are.getInt("ChanceRain");
        _chanceSnow = are.getInt("ChanceSnow");
        _chanceLightning = are.getInt("ChanceLightning");
    }
    for (auto &room : are.getList("Rooms")) {
        const std::string roomName = boost::to_lower_copy(room->getString("RoomName"));
        if (room->getInt("DisableWeather") != 0) {
            _weatherlessRooms.insert(roomName);
        }
        for (auto &part : room->getList("PartSounds")) {
            PartSound partSound;
            partSound.roomName = roomName;
            partSound.part = boost::to_lower_copy(part->getString("ModelPart"));
            partSound.omenEvent = part->getString("OmenEvent");
            partSound.resRef = boost::to_lower_copy(part->getString("Sound"));
            _partSounds.push_back(std::move(partSound));
        }
    }
}

// A part sound of a room the layout has, on a part its model has, plays in
// the room sounds' group, at full volume within 20 m and heard out to 150 m.
// One without an omen event starts at once; the others wait for theirs.
void Area::attachPartSounds() {
    std::map<const scene::ModelSceneNode *, bool> listened;
    for (auto &partSound : _partSounds) {
        auto room = _rooms.find(partSound.roomName);
        if (room == _rooms.end() || !room->second->model()) {
            continue;
        }
        partSound.hook = room->second->model()->findHook(partSound.part);
        if (!partSound.hook) {
            continue;
        }
        partSound.roomModel = room->second->model();
        if (!partSound.omenEvent.empty() && !listened[partSound.roomModel.get()]) {
            listened[partSound.roomModel.get()] = true;
            const auto *roomModel = partSound.roomModel.get();
            auto listener = std::make_unique<PartSoundEventListener>([this, roomModel](const std::string &event) {
                playPartSounds(*roomModel, event);
            });
            partSound.roomModel->setAnimationEventListener(*listener);
            _partSoundListeners.push_back(std::move(listener));
        }
    }
    for (auto &partSound : _partSounds) {
        if (partSound.roomModel && partSound.omenEvent.empty()) {
            playPartSounds(*partSound.roomModel, "");
        }
    }
}

void Area::playPartSounds(const scene::ModelSceneNode &roomModel, const std::string &event) {
    static constexpr float kPartSoundFullVolumeDistance = 20.0f;
    static constexpr float kPartSoundCutoffDistance = 150.0f;
    for (auto &partSound : _partSounds) {
        if (partSound.roomModel.get() != &roomModel || !boost::iequals(partSound.omenEvent, event) ||
            (partSound.source && partSound.source->isPlaying())) {
            continue;
        }
        partSound.source = _services.audio.mixer.play(
            _services.resource.audioClips.get(partSound.resRef), audio::AudioType::Sound, kRoomSoundGroup, 1.0f, true,
            partSound.hook.origin(), audio::SoundDistances {kPartSoundFullVolumeDistance, kPartSoundCutoffDistance});
    }
}

void Area::updatePartSounds() {
    for (auto &partSound : _partSounds) {
        if (partSound.source) {
            partSound.source->setPosition(partSound.hook.origin());
        }
    }
}

// The weather follows the first chance the area has of rain, then snow, then
// lightning, which brings rain. Its timers count seconds of play, whatever the
// frame rate: the time left over when one runs out counts toward the next.
void Area::updateWeather(float dt) {
    static constexpr float kWeatherRollSeconds = 300.0f;
    if (!_game.isTSL()) {
        return;
    }
    _weatherTimer -= dt;
    if (_weatherTimer <= 0.0f) {
        const int roll = randomInt(0, 99);
        const int chance = _chanceRain != 0 ? _chanceRain : (_chanceSnow != 0 ? _chanceSnow : _chanceLightning);
        // A roll that comes out as the last one did leaves what a script
        // started or stopped since.
        if (const bool on = roll < chance; on != _weatherRolled) {
            _weatherRolled = on;
            _weatherOn = on;
        }
        // A stall longer than a whole period rolls once, not once for each.
        _weatherTimer = _weatherTimer + kWeatherRollSeconds > 0.0f ? _weatherTimer + kWeatherRollSeconds : kWeatherRollSeconds;
    }
    if (!_weatherOn || _chanceLightning == 0) {
        return;
    }
    auto leader = _game.party().getLeader();
    if (leader && leader->room() && _weatherlessRooms.count(leader->room()->name()) != 0) {
        return;
    }
    _lightningDelay -= dt;
    if (_lightningDelay > 0.0f) {
        return;
    }
    const float nextDelay = randomInt(0, 4999) / 1000.0f + 5.0f;
    _lightningDelay = _lightningDelay + nextDelay > 0.0f ? _lightningDelay + nextDelay : nextDelay;
    if (randomInt(0, 99) < _chanceLightning) {
        _game.areaMusic().thunder(randomInt(0, 1) == 0);
    }
}

void Area::loadLYT() {
    auto layout = _services.resource.layouts.get(_name);
    if (!layout) {
        throw ResourceNotFoundException("Area LYT not found: " + _name);
    }
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto walkableSurfaces = _services.game.surfaces.getWalkableSurfaces();
    for (auto &lytRoom : layout->rooms) {
        _layoutWalkmeshes.emplace_back();
        glm::vec3 position(lytRoom.position.x, lytRoom.position.y, lytRoom.position.z);
        // A room is walked on by its walkmesh, whether or not its model is
        // there to be drawn.
        auto model = _services.resource.models.get(lytRoom.name);
        std::shared_ptr<WalkmeshSceneNode> walkmeshSceneNode;
        auto walkmesh = _services.resource.walkmeshes.get(lytRoom.name, ResType::Wok);
        if (walkmesh) {
            walkmeshSceneNode = sceneGraph.newWalkmesh(walkmesh);
            sceneGraph.addRoot(walkmeshSceneNode);
            uniwalkLoadRoom(_pathfinder.uni, *walkmesh, walkableSurfaces);
        }

        if (!model && !walkmeshSceneNode) {
            continue;
        }

        // Model
        std::shared_ptr<ModelSceneNode> modelSceneNode;
        if (model) {
            modelSceneNode = sceneGraph.newModel(model, ModelUsage::Room);
            modelSceneNode->setLocalTransform(glm::translate(glm::mat4(1.0f), position));

            for (auto &anim : model->getAnimationNames()) {
                if (boost::starts_with(anim, "animloop")) {
                    modelSceneNode->playAnimation(anim, nullptr, AnimationProperties::fromFlags(AnimationFlags::loopOverlay));
                }
            }
            sceneGraph.addRoot(modelSceneNode);
        }

        auto room = std::make_unique<Room>(lytRoom.name, position, std::move(modelSceneNode), walkmeshSceneNode);
        if (walkmeshSceneNode) {
            walkmeshSceneNode->setUser(*room);
        }
        _layoutWalkmeshes.back() = walkmeshSceneNode;
        std::string roomName = room->name();
        auto entry = _rooms.emplace(roomName, std::move(room)).first;
        _roomOrder.push_back(entry->second.get());
        _game.loadYield();
    }

    uniwalkFinalize(_pathfinder.uni);
    // Room for every creature a shipped area can have walking at once, its
    // encounters at their full count included.
    _pathfinder.paths.resize(128);
    // Rooms are found under points from the moment they are loaded, and the
    // models in the scene are drawn by the rooms they stand in while the area
    // lasts.
    sceneGraph.setRoomWalkmeshes(_layoutWalkmeshes);
    sceneGraph.setRoomTest(_roomTest);
    if (_game.options().graphics.grass) {
        buildGrass();
    }
}

void Area::buildGrass() {
    _grassBuilt = true;
    if (!_grass.texture) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    for (auto *room : _roomOrder) {
        auto aabbNode = room->model() ? room->model()->model().getAABBNode() : nullptr;
        if (!aabbNode) {
            continue;
        }
        auto grass = sceneGraph.newGrass(_grass, *aabbNode, glm::translate(room->position()) * aabbNode->absoluteTransform());
        sceneGraph.addRoot(grass);
        room->setGrass(std::move(grass));
    }
}

void Area::loadVIS() {
    auto visibility = _services.resource.visibilities.get(_name);
    if (!visibility) {
        return;
    }
    _visibility = fixVisibility(*visibility);
    // With its visibility the area is first shown from its first room.
    _visibilityGraph = true;
    _shownRoom = _roomOrder.empty() ? nullptr : _roomOrder.front();
}

Visibility Area::fixVisibility(const Visibility &visibility) {
    Visibility result;
    for (auto &pair : visibility) {
        result.insert(pair);
        result.insert(std::make_pair(pair.second, pair.first));
    }
    return result;
}

void Area::initCameras(const glm::vec3 &entryPosition, float entryFacing) {
    glm::vec3 position(entryPosition);
    position.z += 1.7f;

    std::vector<std::shared_ptr<Object>> noObsolete;
    _game.replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            _firstPersonCamera = _game.newFirstPersonCamera(
                glm::radians(kDefaultFieldOfView), _sceneName);
            _firstPersonCamera->load();
            _firstPersonCamera->setPosition(position);
            _firstPersonCamera->setFacing(entryFacing);

            _thirdPersonCamera = _game.newThirdPersonCamera(
                _camStyleDefault, _sceneName);
            _thirdPersonCamera->load();
            _thirdPersonCamera->setTargetPosition(position);
            _thirdPersonCamera->setFacing(entryFacing);

            _dialogCamera = _game.newDialogCamera(_sceneName);
            _dialogCamera->load();

            _animatedCamera = _game.newAnimatedCamera(_sceneName);
            _animatedCamera->load();
        },
        []() noexcept {});
}

Area::~Area() {
    for (auto &partSound : _partSounds) {
        if (partSound.source) {
            partSound.source->stop();
        }
        if (partSound.roomModel) {
            partSound.roomModel->clearAnimationEventListener();
        }
    }
    for (Object *object : _objectsByX) {
        if (object->_spatialArea == this) {
            object->_spatialArea = nullptr;
        }
    }
    // Corpses and fading bodies go with the area.
    if (_fadingBodies.empty() && _corpses.empty() && _corpseBagBodies.empty())
        return;
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    for (auto &body : _fadingBodies) {
        sceneGraph.removeRoot(*body.model);
    }
    for (auto &body : _corpses) {
        sceneGraph.removeRoot(*body.model);
    }
    for (auto &body : _corpseBagBodies) {
        sceneGraph.removeRoot(*body.model);
    }
}

void Area::addToSpatialIndex(Object &object) {
    auto position = std::lower_bound(
        _objectsByX.begin(), _objectsByX.end(), object.position().x,
        [](const Object *entry, float x) { return entry->position().x < x; });
    // An object joins before those already at the same X.
    _objectsByX.insert(position, &object);
    object._spatialArea = this;
}

void Area::removeFromSpatialIndex(Object &object) {
    auto position = std::find(_objectsByX.begin(), _objectsByX.end(), &object);
    if (position != _objectsByX.end()) {
        _objectsByX.erase(position);
    }
    if (object._spatialArea == this) {
        object._spatialArea = nullptr;
    }
    // Removal does not compensate the last successful query index.
}

void Area::updateObjectSpatialIndex(Object &object) {
    auto position = std::find(_objectsByX.begin(), _objectsByX.end(), &object);
    if (position == _objectsByX.end()) {
        return;
    }
    // Movement swaps only across strictly smaller/larger X values;
    // equal-X entries retain their current order, unlike remove-and-reinsert.
    while (position + 1 != _objectsByX.end() &&
           object.position().x > (*(position + 1))->position().x) {
        std::iter_swap(position, position + 1);
        ++position;
    }
    while (position != _objectsByX.begin() &&
           object.position().x < (*(position - 1))->position().x) {
        std::iter_swap(position, position - 1);
        --position;
    }
}

std::optional<std::reference_wrapper<Object>> Area::getObjectInShape(
    const script::ExecutionContext &run, const ShapeQuery &query, bool first, float minX, float maxX,
    const std::function<bool(const Object &, bool lineOfSight)> &matches) {
    // The searches of a run end with it.
    _shapeSearches.erase(std::remove_if(_shapeSearches.begin(), _shapeSearches.end(),
                                        [](const auto &search) { return search.runCount.expired(); }),
                         _shapeSearches.end());
    const auto ofRun = [&run](const ShapeSearch &search) {
        return search.run == &run && search.runCount.lock() == run.instructionsRun;
    };
    // The run's search for the same thing goes on or, with the first object,
    // starts over. A search may ask for something else from its second object
    // on: the one last begun or gone on with then does.
    auto search = std::find_if(_shapeSearches.rbegin(), _shapeSearches.rend(),
                               [&](const auto &entry) { return ofRun(entry) && entry.query == query; });
    if (search == _shapeSearches.rend() && !first) {
        search = std::find_if(_shapeSearches.rbegin(), _shapeSearches.rend(), ofRun);
    }
    ShapeSearch current {&run, run.instructionsRun, query, 0};
    if (search == _shapeSearches.rend() || first) {
        const auto begin = std::lower_bound(
            _objectsByX.begin(), _objectsByX.end(), minX,
            [](const Object *entry, float x) { return entry->position().x < x; });
        current.next = static_cast<size_t>(begin - _objectsByX.begin());
    } else {
        current.next = search->next;
        current.query.lineOfSight = search->query.lineOfSight;
    }
    if (search != _shapeSearches.rend()) {
        _shapeSearches.erase(std::next(search).base());
    }
    _shapeSearches.push_back(std::move(current));

    const bool lineOfSight = _shapeSearches.back().query.lineOfSight;
    size_t &next = _shapeSearches.back().next;
    for (size_t index = next; index < _objectsByX.size(); ++index) {
        Object *object = _objectsByX[index];
        if (object->position().x > maxX) {
            break;
        }
        if (matches(*object, lineOfSight)) {
            next = index + 1;
            return *object;
        }
    }
    return std::nullopt;
}

std::optional<std::reference_wrapper<Object>> Area::getObjectInPersistentObject(
    const Object &persistent, bool first, int objectFilter, PersistentZone zone) {
    float minX = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    std::function<bool(const glm::vec3 &)> inside;
    auto extendOverOutline = [&](const glm::vec3 &origin, const std::vector<glm::vec3> &outline) {
        for (const auto &point : outline) {
            minX = std::min(minX, origin.x + point.x);
            maxX = std::max(maxX, origin.x + point.x);
        }
    };
    const auto *encounter = dyn_cast<Encounter>(&persistent);
    if (encounter) {
        extendOverOutline(encounter->position(), encounter->geometry());
        inside = [encounter](const glm::vec3 &point) { return encounter->contains(point); };
    } else if (const auto *areaOfEffect = dyn_cast<AreaOfEffect>(&persistent)) {
        const glm::vec3 center {areaOfEffect->center()};
        minX = center.x - areaOfEffect->boundingRadius();
        maxX = center.x + areaOfEffect->boundingRadius();
        inside = [areaOfEffect](const glm::vec3 &point) { return areaOfEffect->contains(point); };
    } else if (const auto *trigger = dyn_cast<Trigger>(&persistent)) {
        extendOverOutline(trigger->position(), trigger->geometry());
        inside = [trigger](const glm::vec3 &point) { return trigger->isIn(point); };
    } else {
        return std::nullopt;
    }
    if (zone != PersistentZone::Active) {
        return std::nullopt;
    }

    size_t &cursor = _persistentQueryIndex[persistent.id()];
    size_t index = encounter ? cursor + 1 : cursor;
    if (first) {
        auto begin = std::lower_bound(
            _objectsByX.begin(), _objectsByX.end(), minX,
            [](const Object *entry, float x) { return entry->position().x < x; });
        index = static_cast<size_t>(begin - _objectsByX.begin());
    }
    for (; index < _objectsByX.size(); ++index) {
        Object *object = _objectsByX[index];
        if (objectFilter != static_cast<int>(ObjectType::All) && static_cast<int>(object->type()) != objectFilter) {
            continue;
        }
        if (object->position().x > maxX) {
            if (!encounter) {
                cursor = 0;
            }
            return std::nullopt;
        }
        if (encounter) {
            if (!inside(object->position())) {
                return std::nullopt;
            }
        } else {
            const auto *creature = dyn_cast<Creature>(object);
            if (!inside(object->position()) || object->isDead() ||
                (creature && creature->isTemporarilyDead()))
                continue;
        }
        cursor = index + 1;
        return *object;
    }
    return std::nullopt;
}

// TSL: in 261tel every creature but a droid carries the permanent breath
// visual 7003; entering any other module removes it from a non-droid.
static void updateBreathVisual(Game &game, const std::shared_ptr<Object> &object) {
    auto *creature = dyn_cast<Creature>(object.get());
    auto module = game.module();
    if (!creature || !game.isTSL() || !module || creature->racialType() == RacialType::Droid) {
        return;
    }
    static constexpr int kBreathVisual = 7003;
    static const std::string kBreathModule {"261tel"};
    auto isBreath = [](const EffectInstance &effect) {
        return effect.type() == EffectType::Visual && effect.integerParameter(0) == kBreathVisual;
    };
    const auto &effects = creature->effects();
    auto found = std::find_if(effects.begin(), effects.end(), isBreath);
    if (!boost::iequals(module->name(), kBreathModule)) {
        if (found != effects.end()) {
            creature->removeEffectsById(found->id);
        }
        return;
    }
    // Saved effects not yet restored already carry the visual.
    const auto &saved = creature->savedEffects();
    if (found != effects.end() ||
        (creature->isRestoringSavedRuntime() && std::any_of(saved.begin(), saved.end(), isBreath)))
        return;
    auto visual = std::make_shared<VisualEffectMarkerEffect>(kBreathVisual);
    auto instance = visual->saveFacingInstance();
    instance.effect = visual;
    instance.creatorId = creature->id();
    game.bindEffectCreator(instance);
    instance.setDuration(DurationType::Permanent, 0.0f);
    instance.restoring = false;
    creature->applyEffect(std::move(instance));
}

void Area::add(const std::shared_ptr<Object> &object) {
    if (!object || !_game.isRuntimeObjectAttachable(*object) ||
        (object->_spatialArea && object->_spatialArea != this)) {
        throw ValidationException(
            "Area can only own a published or staged runtime object");
    }
    if (std::any_of(
            _objects.begin(), _objects.end(),
            [&object](const auto &existing) {
                return existing.get() == object.get();
            })) {
        throw ValidationException("Runtime object is already owned by this Area");
    }

    try {
        _objects.push_back(object);
        ++_objectsRevision;
        addToSpatialIndex(*object);
        _objectsByType[object->type()].push_back(object);

        determineObjectRoom(*object);
        attachObjectToSceneGraph(object);
        updateBreathVisual(_game, object);
    } catch (...) {
        auto owned = std::find_if(
            _objects.begin(), _objects.end(),
            [&object](const auto &existing) {
                return existing.get() == object.get();
            });
        if (owned != _objects.end()) {
            // Area ownership is published only by a successful return. Undo
            // any partially installed indexes/tenancy/presentation while
            // leaving semantic object lifetime with the caller.
            detachObjectRuntime(object);
        }
        throw;
    }

    // A creature brings the areas of effect it carries.
    if (auto creature = dyn_cast<Creature>(object)) {
        creature->placeCarriedAreasOfEffect(*this);
    }
}

std::shared_ptr<Trigger> Area::spawnMine(
    int trapType,
    const glm::vec3 &position,
    const std::shared_ptr<Object> &creator,
    Faction faction,
    int detectDC,
    int disarmDC,
    int ownerDemolitionsSkill) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Trigger> trigger;
    _game.replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            trigger = _game.newTrigger(_sceneName);
            trigger->initMine(*this, trapType, position, creator, faction, detectDC, disarmDC, ownerDemolitionsSkill);
        },
        []() noexcept {});
    try {
        add(trigger);
    } catch (...) {
        if (trigger->isRuntimeLive()) {
            _game.destroyRuntimeObjectGraph(trigger);
        }
        throw;
    }
    return trigger;
}

std::shared_ptr<AreaOfEffect> Area::spawnAreaOfEffect(
    const EffectInstance &effect,
    const glm::vec3 &position,
    float facing,
    const std::shared_ptr<Creature> &carrier) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<AreaOfEffect> areaOfEffect;
    _game.replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            areaOfEffect = _game.newAreaOfEffect(_sceneName);
            areaOfEffect->setCreator(effect.boundCreator());
            areaOfEffect->loadAreaEffect(effect.integerParameter(0));
            // A carried area of effect lasts as long as its effect.
            if (!carrier) {
                areaOfEffect->setDuration(effect.durationType(), effect.duration);
            }
            areaOfEffect->setFacing(facing);
            areaOfEffect->setEffectSpellId(effect.spellId);
            areaOfEffect->overrideScripts(
                effect.stringParameters[0], effect.stringParameters[1], effect.stringParameters[2]);
            if (carrier) {
                areaOfEffect->setCarrier(carrier);
            }
            areaOfEffect->setPosition(position);
        },
        []() noexcept {});
    try {
        add(areaOfEffect);
    } catch (...) {
        if (areaOfEffect->isRuntimeLive()) {
            _game.destroyRuntimeObjectGraph(areaOfEffect);
        }
        throw;
    }
    areaOfEffect->fixCorners();
    areaOfEffect->scanOccupants();
    return areaOfEffect;
}

void Area::applyEffectAtLocation(EffectInstance effect, const Location &location) {
    switch (effect.type()) {
    case EffectType::AreaOfEffect:
        spawnAreaOfEffect(effect, location.position(), objectFacingFromScript(location.facing()), nullptr);
        break;
    case EffectType::Visual:
        // A visual at a point plays once there, whatever its duration.
        presentVisualAt(effect.integerParameter(0), location.position());
        break;
    case EffectType::LinkEffects:
        // The first member, then the second, at the same point. A link
        // restored from a saved value carries no members.
        if (auto link = std::dynamic_pointer_cast<LinkEffectsEffect>(effect.effect)) {
            if (link->childEffect()) {
                applyEffectAtLocation(effect.linkedChild(link->childEffect()), location);
            }
            if (link->parentEffect()) {
                applyEffectAtLocation(effect.linkedChild(link->parentEffect()), location);
            }
        }
        break;
    default:
        break;
    }
}

int Area::playerPartyMineCount() const {
    int count = 0;
    for (const auto &object : _objectsByType.at(ObjectType::Trigger)) {
        const auto &trigger = static_cast<const Trigger &>(*object);
        if (trigger.isTrap() && trigger.isSetByPlayerParty()) {
            ++count;
        }
    }
    return count;
}

bool Area::playerCanSetMines() const {
    static constexpr int kPlayerPartyMineLimit = 15;
    return playerPartyMineCount() < kPlayerPartyMineLimit;
}

void Area::attachRoomToSceneGraph(Room &room) {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    if (room.model()) {
        sceneGraph.addRoot(room.model());
    }
    if (room.walkmesh()) {
        sceneGraph.addRoot(room.walkmesh());
    }
    if (room.grass()) {
        sceneGraph.addRoot(room.grass());
    }
}

void Area::attachObjectToSceneGraph(const std::shared_ptr<Object> &object) {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto sceneNode = object->sceneNode();
    if (sceneNode) {
        if (sceneNode->type() == SceneNodeType::Model) {
            sceneGraph.addRoot(std::static_pointer_cast<ModelSceneNode>(sceneNode));
        } else if (sceneNode->type() == SceneNodeType::Sound) {
            sceneGraph.addRoot(std::static_pointer_cast<SoundSceneNode>(sceneNode));
        } else if (sceneNode->type() == SceneNodeType::Trigger) {
            sceneGraph.addRoot(std::static_pointer_cast<TriggerSceneNode>(sceneNode));
        }
    }
    if (object->type() == ObjectType::Trigger) {
        if (auto trapModel = static_cast<Trigger &>(*object).trapModel()) {
            sceneGraph.addRoot(trapModel);
        }
    } else if (object->type() == ObjectType::Placeable) {
        auto placeable = std::static_pointer_cast<Placeable>(object);
        auto walkmesh = placeable->walkmesh();
        if (walkmesh) {
            sceneGraph.addRoot(walkmesh);
        }
    } else if (object->type() == ObjectType::Door) {
        auto door = std::static_pointer_cast<Door>(object);
        auto walkmeshClosed = door->walkmeshClosed();
        if (walkmeshClosed) {
            sceneGraph.addRoot(walkmeshClosed);
        }
        auto walkmeshOpen1 = door->walkmeshOpen1();
        if (walkmeshOpen1) {
            sceneGraph.addRoot(walkmeshOpen1);
        }
        auto walkmeshOpen2 = door->walkmeshOpen2();
        if (walkmeshOpen2) {
            sceneGraph.addRoot(walkmeshOpen2);
        }
    }
}

void Area::determineObjectRoom(Object &object) {
    auto walkmesh = _services.scene.graphs.get(_sceneName).findRoomWalkmesh(object.position());
    object.setRoom(walkmesh ? dynamic_cast<Room *>(walkmesh->user()) : nullptr);
}

// Room surfaces are looked for from this high above a point down to as far
// below it.
static constexpr float kRoomSurfaceReach = 1000.0f;
// The Trigger surface material.
static constexpr uint32_t kTriggerSurfaceMaterial = 30;

// Casts down through a room's walkmesh from a point to twice kRoomSurfaceReach
// below it, meeting only faces of the given materials seen from above.
static graphics::Raycast raycastRoomDown(const Room &room, const std::set<uint32_t> &materials, const glm::vec3 &top) {
    auto mesh = room.walkmesh();
    auto localOrigin = glm::vec3(mesh->absoluteTransformInverse() * glm::vec4(top, 1.0f));
    return mesh->walkmesh().raycast(
        materials, localOrigin, glm::vec3(0.0f, 0.0f, -1.0f), 2.0f * kRoomSurfaceReach, /*ignoreBackface=*/true);
}

bool Area::testRoomSurface(const glm::vec2 &point, Collision &outCollision) const {
    // Every surface material but Trigger counts here, walkable or not.
    static const std::set<uint32_t> surfaces = [] {
        std::set<uint32_t> all;
        for (uint32_t material = 0; material < graphics::Walkmesh::kSurfaceMaterialCount; ++material) {
            if (material != kTriggerSurfaceMaterial) {
                all.insert(material);
            }
        }
        return all;
    }();
    std::optional<float> nearest;
    for (const Room *room : _roomOrder) {
        auto mesh = room->walkmesh();
        if (!mesh) {
            continue;
        }
        auto raycast = raycastRoomDown(*room, surfaces, glm::vec3 {point, kRoomSurfaceReach});
        if (raycast.fail != graphics::RAYCAST_OK || (nearest && raycast.distance >= *nearest)) {
            continue;
        }
        nearest = raycast.distance;
        outCollision.user = mesh->user();
        outCollision.intersection = glm::vec3 {point, kRoomSurfaceReach - raycast.distance};
        outCollision.normal = mesh->absoluteTransform() * glm::vec4(mesh->walkmesh().normals[raycast.face], 0.0f);
        outCollision.material = static_cast<int>(mesh->walkmesh().materials[raycast.face]);
    }
    return nearest.has_value();
}

int Area::getRoomForceRating(const glm::vec3 &position) const {
    if (!_game.isTSL() || _roomForceRatings.empty()) {
        return 0;
    }
    // A position over no room, or over a room without an ARE entry, has no
    // rating.
    auto walkmesh = _services.scene.graphs.get(_sceneName).findRoomWalkmesh(position);
    if (!walkmesh) {
        return 0;
    }
    const auto &room = static_cast<const Room &>(*walkmesh->user());
    auto found = _roomForceRatings.find(boost::to_lower_copy(room.name()));
    return found != _roomForceRatings.end() ? found->second : 0;
}

void Area::playRoomAnimation(const std::string &roomName, int animation) {
    auto room = _rooms.find(boost::to_lower_copy(roomName));
    if (room == _rooms.end()) {
        return;
    }
    // Loops are numbered from 00; a number reads as unsigned and 16 bits wide.
    auto name = str(boost::format("scriptloop%02u") % static_cast<uint16_t>(animation));
    int flags = _game.isTSL() ? AnimationFlags::loop : AnimationFlags::loopOverlay;
    room->second->model()->playAnimation(name, nullptr, AnimationProperties::fromFlags(flags));
}

const Room *Area::roomUnder(const glm::vec3 &position) const {
    auto walkmesh = _services.scene.graphs.get(_sceneName).findRoomWalkmesh(position);
    return walkmesh ? dynamic_cast<const Room *>(walkmesh->user()) : nullptr;
}

float Area::soundObstruction(const glm::vec3 &source, const glm::vec3 &listener) const {
    return soundObstruction(_services.scene.graphs.get(_sceneName), source, listener);
}

// Each wall face the line from a sound to its listener crosses blocks 0.4 of
// it, each placeable 0.4 and each door 0.55, up to all of it. Creatures block
// nothing. An object counts once, where the line enters it, so a sound inside
// its own placeable is not muffled by it. Nor does a face the sound or the
// listener touches count, such as the floor a sound sits on.
float Area::soundObstruction(const scene::ISceneGraph &sceneGraph, const glm::vec3 &source, const glm::vec3 &listener) {
    static constexpr float kWallObstruction = 0.4f;
    static constexpr float kDoorObstruction = 0.55f;
    // How near an end of the line, in metres, a face is one that end touches,
    // and how far past a hit the line is cast again. Sounds set on a floor sit
    // within a few centimetres of it.
    static constexpr float kContactDistance = 0.1f;
    const float length = glm::distance(source, listener);
    if (length <= 2.0f * kContactDistance) {
        return 0.0f;
    }
    float obstruction = 0.0f;
    std::vector<const Object *> counted;
    glm::vec3 from {source + (kContactDistance / length) * (listener - source)};
    while (obstruction < 1.0f && glm::distance(from, listener) > kContactDistance) {
        Collision collision;
        if (!sceneGraph.testLineOfSight(from, listener, collision)) {
            break;
        }
        const glm::vec3 onward {listener - collision.intersection};
        const float left = glm::length(onward);
        if (left <= kContactDistance) {
            break;
        }
        auto *object = dynamic_cast<const Object *>(collision.user);
        if (!object) {
            obstruction += kWallObstruction;
        } else if (glm::dot(collision.normal, onward) < 0.0f &&
                   std::find(counted.begin(), counted.end(), object) == counted.end()) {
            counted.push_back(object);
            if (object->type() == ObjectType::Placeable) {
                obstruction += kWallObstruction;
            } else if (object->type() == ObjectType::Door) {
                obstruction += kDoorObstruction;
            }
        }
        from = collision.intersection + (kContactDistance / left) * onward;
    }
    return std::min(obstruction, 1.0f);
}

Area::RoomAudio Area::roomAudio(const Room &room) const {
    auto found = _roomAudio.find(boost::to_lower_copy(room.name()));
    return found != _roomAudio.end() ? found->second : RoomAudio {};
}

int Area::getSurfaceMaterial(const glm::vec3 &position) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto room = sceneGraph.findRoomWalkmesh(position);
    if (!room) {
        return 0;
    }
    const auto face = sceneGraph.findRoomFace(*room, position, scene::RoomFaceProbe::Any);
    return face ? static_cast<int>(face->material) : 0;
}

void Area::doDestroyObjects() {
    for (auto &object : _objectsToDestroy) {
        doDestroyObject(object);
    }
    _objectsToDestroy.clear();
}

void Area::detachObjectRuntime(const std::shared_ptr<Object> &object) {
    removeFromSpatialIndex(*object);
    auto room = object->room();
    if (room) {
        object->setRoom(nullptr);
    }

    // Drop the object from any trigger it was standing inside. Detachment is
    // not an authored exit, so no OnExit is fired.
    for (auto &triggerObject : _objectsByType[ObjectType::Trigger]) {
        static_cast<Trigger &>(*triggerObject).removeTenant(object.get());
    }
    for (auto &encounterObject : _objectsByType[ObjectType::Encounter]) {
        static_cast<Encounter &>(*encounterObject).forgetOccupant(object->id());
    }
    for (auto &areaEffectObject : _objectsByType[ObjectType::AreaOfEffect]) {
        static_cast<AreaOfEffect &>(*areaEffectObject).forgetOccupant(object->id());
    }
    for (auto &doorObject : _objectsByType[ObjectType::Door]) {
        static_cast<Door &>(*doorObject).forgetOutlineOccupant(object->id());
    }
    _persistentQueryIndex.erase(object->id());

    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto sceneNode = object->sceneNode();
    if (sceneNode) {
        if (sceneNode->type() == SceneNodeType::Model) {
            sceneGraph.removeRoot(*std::static_pointer_cast<ModelSceneNode>(sceneNode));
        } else if (sceneNode->type() == SceneNodeType::Sound) {
            sceneGraph.removeRoot(*std::static_pointer_cast<SoundSceneNode>(sceneNode));
        } else if (sceneNode->type() == SceneNodeType::Trigger) {
            sceneGraph.removeRoot(*std::static_pointer_cast<TriggerSceneNode>(sceneNode));
        }
    }
    if (object->type() == ObjectType::Trigger) {
        if (auto trapModel = static_cast<Trigger &>(*object).trapModel()) {
            sceneGraph.removeRoot(*trapModel);
        }
    } else if (object->type() == ObjectType::Placeable) {
        auto placeable = std::static_pointer_cast<Placeable>(object);
        auto walkmesh = placeable->walkmesh();
        if (walkmesh) {
            sceneGraph.removeRoot(*walkmesh);
        }
    } else if (object->type() == ObjectType::Door) {
        auto door = std::static_pointer_cast<Door>(object);
        auto walkmeshOpen1 = door->walkmeshOpen1();
        if (walkmeshOpen1) {
            sceneGraph.removeRoot(*walkmeshOpen1);
        }
        auto walkmeshOpen2 = door->walkmeshOpen2();
        if (walkmeshOpen2) {
            sceneGraph.removeRoot(*walkmeshOpen2);
        }
        auto walkmeshClosed = door->walkmeshClosed();
        if (walkmeshClosed) {
            sceneGraph.removeRoot(*walkmeshClosed);
        }
    }

    auto maybeObject = std::find_if(
        _objects.begin(), _objects.end(),
        [&object](auto &candidate) {
            return candidate.get() == object.get();
        });
    if (maybeObject != _objects.end()) {
        // Those after it move up, and the one due to be updated next with them.
        if (static_cast<size_t>(maybeObject - _objects.begin()) < _nextObject) {
            --_nextObject;
        }
        _objects.erase(maybeObject);
        ++_objectsRevision;
    }
    auto maybeTypeObjects = _objectsByType.find(object->type());
    if (maybeTypeObjects != _objectsByType.end()) {
        auto &typeObjects = maybeTypeObjects->second;
        auto maybeObjectByType = std::find_if(
            typeObjects.begin(), typeObjects.end(),
            [&object](auto &candidate) {
                return candidate.get() == object.get();
            });
        if (maybeObjectByType != typeObjects.end()) {
            typeObjects.erase(maybeObjectByType);
        }
    }
    if (_hilightedObject.get() == object.get()) {
        _hilightedObject.reset();
    }
    if (_selectedObject.get() == object.get()) {
        _selectedObject.reset();
    }
}

bool Area::releaseObject(const std::shared_ptr<Object> &object) {
    if (!object) {
        return false;
    }
    auto owned = std::find_if(
        _objects.begin(), _objects.end(),
        [&object](const auto &candidate) {
            return candidate.get() == object.get();
        });
    if (owned == _objects.end()) {
        return false;
    }

    if (auto *creature = dyn_cast<Creature>(object.get())) {
        _game.combat().leaveArea(*creature);
    }
    detachObjectRuntime(object);
    return true;
}

// An object is resident exactly while it is in the area's spatial index.
bool Area::isObjectResident(const Object &object) const {
    return object._spatialArea == this;
}

bool Area::isObjectPendingDestruction(const Object &object) const {
    auto live = _game.getObjectById(object.id());
    return live.get() == &object &&
           _objectsToDestroy.find(object.id()) != _objectsToDestroy.end();
}

void Area::doDestroyObject(uint32_t objectId, bool destroyRuntimeObject) {
    auto object = _game.getObjectById(objectId);
    if (!object) {
        return;
    }

    // A destroyed encounter creature no longer counts against its wave.
    if (auto creature = dyn_cast<Creature>(object)) {
        creature->leaveEncounter();
    }
    // An area of effect that goes runs OnExit at once for those still inside,
    // and ends its sounds.
    if (auto areaOfEffect = dyn_cast<AreaOfEffect>(object)) {
        areaOfEffect->releaseOccupants();
        areaOfEffect->stopSounds();
    }
    if (auto creature = dyn_cast<Creature>(object)) {
        creature->stopRollingFootstep();
        creature->stopLoopingSounds();
        // Its path goes back to this area's pathfinder, whose paths every
        // walker in the area shares.
        creature->clearPath(_pathfinder);
    }
    // Only a body standing in the area stays behind it.
    const bool resident = isObjectResident(*object);
    if (auto trigger = dyn_cast<Trigger>(object); trigger && destroyRuntimeObject && trigger->isTrap()) {
        presentMineRemoval(*trigger);
    }
    detachObjectRuntime(object);
    if (destroyRuntimeObject) {
        // A live creature destroyed where it stood leaves the area.
        if (auto creature = dyn_cast<Creature>(object); creature && resident && !creature->isDead()) {
            signalExited(*creature);
        }
        if (resident) {
            releaseDestroyedBody(object);
        }
        // A destroyed bag no longer takes its body's picks, kept or fading.
        if (auto placeable = dyn_cast<Placeable>(object); placeable && placeable->isBodyBag()) {
            const auto unlink = [objectId](auto &bodies) {
                for (auto &body : bodies) {
                    if (body.bodyBagId != objectId) {
                        continue;
                    }
                    body.bodyBagId = script::kObjectInvalid;
                    body.model->setPickable(false);
                }
            };
            unlink(_corpses);
            unlink(_fadingBodies);
        }
        _game.destroyRuntimeObjectGraph(object);
    }
}

static constexpr size_t kMaxCorpses = 3;
static constexpr float kBodyFadeSeconds = 2.0f;
static constexpr float kEvictedCorpseDelay = 1.0f;
static constexpr float kEvictedCorpseHold = 45.0f;

// Only the appearance's bag row decides whether a creature's body becomes its
// corpse bag.
static bool isCorpseBagAppearance(const ICombatTables &tables, const Creature &creature) {
    const auto row = creature.appearanceBodyBagRow();
    return row && tables.bodyBag(*row).corpse;
}

void Area::releaseDestroyedBody(const std::shared_ptr<Object> &object) {
    // The object's visual effects end while the body they hang from is there. A
    // body that goes on does so without them.
    object->endEffectPresentations();
    auto model = std::dynamic_pointer_cast<ModelSceneNode>(object->sceneNode());
    // A kept corpse is tested before the no-fade removal.
    if (!model || (!object->keepsCorpse() && object->deletesWithoutFade())) {
        return;
    }
    auto *creature = dyn_cast<Creature>(object.get());
    const uint32_t bodyBagId = creature ? creature->spawnedBodyBag() : script::kObjectInvalid;
    const bool linked = object->keepsCorpse() && bodyBagId != script::kObjectInvalid;
    model->setPickable(false);
    _services.scene.graphs.get(_sceneName).addRoot(model);
    ReleasedBody body {object, std::move(model)};
    body.bodyBagId = bodyBagId;
    if (linked && isCorpseBagAppearance(_services.game.combatTables, *creature)) {
        _corpseBagBodies.push_back(std::move(body));
        return;
    }
    if (object->keepsCorpse()) {
        body.model->setPickable(linked);
        _corpses.push_back(std::move(body));
        if (_corpses.size() > kMaxCorpses) {
            auto oldest = std::move(_corpses.front());
            _corpses.pop_front();
            // The bag of a corpse that starts to fade shows at once.
            if (auto bag = _game.getObjectById<Placeable>(oldest.bodyBagId)) {
                bag->setBodyBagVisible(true);
            }
            // As it fades it still passes picks to its bag.
            oldest.model->setPickable(oldest.bodyBagId != script::kObjectInvalid);
            oldest.delay = kEvictedCorpseDelay;
            oldest.hold = kEvictedCorpseHold;
            _fadingBodies.push_back(std::move(oldest));
        }
        return;
    }
    // A fading body that left a body bag passes picks to it, as a kept
    // corpse does; one with none stops the pointer.
    body.model->setPickable(bodyBagId != script::kObjectInvalid);
    body.delay = static_cast<float>(object->fadeOutTime()) / 1000.0f;
    _fadingBodies.push_back(std::move(body));
}

bool Area::hasCorpseWithBodyBag(uint32_t bagId) const {
    return std::any_of(_corpses.begin(), _corpses.end(), [bagId](const ReleasedBody &body) {
        return body.bodyBagId == bagId;
    });
}

std::shared_ptr<ModelSceneNode> Area::takeCorpseBagBody(uint32_t bagId) {
    auto found = std::find_if(_corpseBagBodies.begin(), _corpseBagBodies.end(), [bagId](const ReleasedBody &body) {
        return body.bodyBagId == bagId;
    });
    if (found == _corpseBagBodies.end()) {
        return nullptr;
    }
    auto model = std::move(found->model);
    _corpseBagBodies.erase(found);
    _services.scene.graphs.get(_sceneName).removeRoot(*model);
    return model;
}

void Area::releaseEffectModel(ShownModel model) {
    if (model) {
        _releasedEffectModels.push_back(std::move(model));
    }
}

void Area::presentModelAt(std::shared_ptr<Model> model, const glm::mat4 &transform) {
    ShownModel shown(std::move(model), _services.scene.graphs.get(_sceneName), transform);
    const float remaining = playImpact(*shown);
    _presentedModels.push_back({std::move(shown), remaining});
}

// The visual's model plays its impact at the point, its impact sound above
// it, and its rumble pattern when the point is near the party leader.
void Area::presentVisualAt(int visualEffectId, const glm::vec3 &position) {
    const auto found = _services.game.visualEffects.get(visualEffectId);
    if (!found) {
        return;
    }
    const VisualEffectDesc &desc = *found;
    if (desc.locationModel) {
        presentModelAt(desc.locationModel, glm::translate(position));
    }
    if (desc.soundImpact) {
        const glm::vec3 soundPosition {position + glm::vec3 {0.0f, 0.0f, kEffectSoundHeight}};
        _services.audio.mixer.play(desc.soundImpact, audio::AudioType::Sound, kSpellEffectSoundGroup, 1.0f, false, soundPosition);
    }
    if (desc.rumble) {
        _game.playRumbleNear(*desc.rumble, position);
    }
}

static constexpr size_t kMaxHitSparksPerCreature = 12;
// The spark is tipped one radian about the world's X axis.
static constexpr float kHitSparkTilt = 1.0f;
// A blow shorter than this has no direction.
static constexpr float kShortestBlow = 1e-9f;

static glm::mat4 sparkTransform(const Hook &hook, const glm::quat &orientation) {
    return glm::translate(hook.origin()) * glm::mat4_cast(orientation);
}

// The spark turns about the vertical by the angle from the target's facing to
// the blow, counter-clockwise, and keeps that turn against the world's axes
// whichever way the target faces.
void Area::presentHitSpark(const Creature &target, int visualEffectId, const glm::vec3 &direction,
                           const std::string &hook) {
    // A creature without a body model, or whose model lacks the hook node,
    // shows no spark; nor does a visual effect without an impact model.
    auto body = std::static_pointer_cast<ModelSceneNode>(target.sceneNode());
    if (!body) {
        return;
    }
    const auto shown = std::count_if(_hitSparks.begin(), _hitSparks.end(), [&body](const HitSpark &spark) {
        return isImpactPlaying(spark.remaining) && spark.body.lock() == body;
    });
    if (static_cast<size_t>(shown) >= kMaxHitSparksPerCreature) {
        return;
    }
    const VisualEffectDesc &desc = *_services.game.visualEffects.get(visualEffectId);
    const auto place = body->findHook(hook);
    if (!desc.impactModel || !place) {
        return;
    }
    const float facing = target.getFacing();
    const glm::vec3 front {-std::sin(facing), std::cos(facing), 0.0f};
    // A blow with no length counts as one along the world's X axis.
    const float length = glm::length(direction);
    const glm::vec3 blow = length < kShortestBlow ? glm::vec3 {1.0f, 0.0f, 0.0f} : direction / length;
    float angle = std::acos(std::min(glm::dot(blow, front), 1.0f));
    if (front.y * blow.x - front.x * blow.y >= 0.0f) {
        angle = -angle;
    }
    HitSpark spark;
    spark.body = body;
    spark.hook = hook;
    spark.orientation = glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f)) *
                        glm::angleAxis(kHitSparkTilt, glm::vec3(1.0f, 0.0f, 0.0f));
    spark.model = ShownModel(desc.impactModel, _services.scene.graphs.get(_sceneName), sparkTransform(place, spark.orientation));
    spark.remaining = playImpact(*spark.model);
    _hitSparks.push_back(std::move(spark));
}

// The clips a mine's model plays as it goes with its explosion or disarmed.
static constexpr int kMineActivateAnimation = 348;
static constexpr int kMineDeactivateAnimation = 349;
// A removed mine's model stays this long after its clip.
static constexpr float kRemovedMineHold = 0.5f;

void Area::presentMineRemoval(Trigger &mine) {
    const MineRemoval removal = mine.mineRemoval();
    if (removal == MineRemoval::Plain) {
        return;
    }
    // Only a mine whose model is present, one within the player's view, is
    // shown going.
    if (!mine.trapModel()) {
        return;
    }
    const bool explosion = removal == MineRemoval::Explosion;
    // A trap type with a blank explosion sound goes off silently.
    if (explosion && !mine.trapExplosionSound().empty()) {
        _services.audio.mixer.play(_services.resource.audioClips.get(mine.trapExplosionSound()),
                                   audio::AudioType::Sound, kSingleShotPositionalSoundGroup, 1.0f, false, mine.trapModelPosition());
    }
    auto model = mine.releaseTrapModel();
    model->setPickable(false);
    const std::string name =
        _services.game.animations.getNameById(explosion ? kMineActivateAnimation : kMineDeactivateAnimation);
    // A model without the clip holds still for the time it stays.
    float clipLength = 0.0f;
    if (auto animation = model->model().getAnimation(name)) {
        model->playAnimation(name);
        clipLength = animation->length();
    }
    _presentedModels.push_back({ShownModel(std::move(model)), clipLength + kRemovedMineHold});
}

void Area::updateReleasedPresentation(float dt) {
    if (_fadingBodies.empty() && _corpses.empty() && _corpseBagBodies.empty() && _releasedEffectModels.empty() &&
        _hitSparks.empty() && _presentedModels.empty())
        return;
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    for (auto it = _fadingBodies.begin(); it != _fadingBodies.end();) {
        it->elapsed += dt;
        const float alpha = std::clamp(1.0f - (it->elapsed - it->delay) / kBodyFadeSeconds, 0.0f, 1.0f);
        it->model->setFadeAlpha(alpha);
        if (alpha == 0.0f && it->elapsed >= it->delay + it->hold) {
            sceneGraph.removeRoot(*it->model);
            it = _fadingBodies.erase(it);
        } else {
            ++it;
        }
    }
    // A released effect model goes once its emitter has no live particles.
    std::erase_if(_releasedEffectModels, [](const ShownModel &model) {
        const auto *emitter = model->findPart("OmenEmitter01");
        return !emitter || emitter->type() != SceneNodeType::Emitter || static_cast<const EmitterSceneNode *>(emitter)->particles().empty();
    });
    // Models shown for a time stand still with the world while time is
    // stopped, and so does the time they have left.
    const float worldDt = _game.isTimeStopped() ? 0.0f : dt;
    for (auto it = _presentedModels.begin(); it != _presentedModels.end();) {
        it->remaining -= worldDt;
        if (it->remaining <= 0.0f) {
            it = _presentedModels.erase(it);
        } else {
            ++it;
        }
    }
    // A spark keeps to its node while it plays and the body shows it. What is
    // left in the air afterwards stays there.
    for (auto it = _hitSparks.begin(); it != _hitSparks.end();) {
        it->remaining -= worldDt;
        if (it->remaining <= 0.0f) {
            it = _hitSparks.erase(it);
            continue;
        }
        // A spark whose body has gone, or whose rebuilt body lacks the node,
        // stays where it is.
        auto body = isImpactPlaying(it->remaining) ? it->body.lock() : nullptr;
        if (const auto hook = body ? body->findHook(it->hook) : Hook()) {
            it->model->setLocalTransform(sparkTransform(hook, it->orientation));
        }
        ++it;
    }
}

ObjectList &Area::getObjectsByType(ObjectType type) {
    return _objectsByType.find(type)->second;
}

std::shared_ptr<Creature> Area::getFirstFactionMember(Faction faction, int pc) {
    return findFactionMember(faction, pc, 0);
}

std::shared_ptr<Creature> Area::getNextFactionMember(Faction faction, int pc) {
    auto cursor = _factionMemberCursors.find(faction);
    return findFactionMember(faction, pc, cursor != _factionMemberCursors.end() ? cursor->second : 0);
}

std::vector<std::shared_ptr<Creature>> Area::getFactionMembers(Faction faction) {
    std::vector<std::shared_ptr<Creature>> members;
    for (const auto &object : getObjectsByType(ObjectType::Creature)) {
        auto creature = std::static_pointer_cast<Creature>(object);
        if (creature->faction() == faction) {
            members.push_back(std::move(creature));
        }
    }
    std::stable_sort(members.begin(), members.end(), [](const auto &left, const auto &right) {
        return left->factionJoinOrder() < right->factionJoinOrder();
    });
    return members;
}

std::shared_ptr<Creature> Area::findFactionMember(Faction faction, int pc, size_t from) {
    const auto members = getFactionMembers(faction);
    for (size_t index = from; index < members.size(); ++index) {
        if (static_cast<int>(members[index]->isPC()) != pc) {
            continue;
        }
        _factionMemberCursors[faction] = index + 1;
        return members[index];
    }
    return nullptr;
}

// Visits each item an object holds: a creature's equipment, the items the
// object keeps, and the items each of those keeps.
template <class Visit>
static void visitHeldItems(const Object &holder, Visit &visit) {
    auto visitItem = [&visit](const std::shared_ptr<Item> &item) {
        if (item) {
            visit(item);
            visitHeldItems(*item, visit);
        }
    };
    if (const auto *creature = dyn_cast<Creature>(&holder)) {
        for (const auto &[_, item] : creature->equipment()) {
            visitItem(item);
        }
    }
    for (const auto &item : holder.items()) {
        visitItem(item);
    }
}

// Objects are gathered by tag again only once objects have been made, or the
// area has taken in or let go of one, since the last time. An item that
// changes hands within the area keeps its place.
void Area::gatherTaggedObjects() const {
    const std::pair<uint64_t, uint64_t> stamp {_game.nextRuntimeIncarnation(), _objectsRevision};
    if (_taggedObjectsStamp == stamp) {
        return;
    }
    _taggedObjectsStamp = stamp;
    _taggedObjects.clear();
    // The instance list's objects, the area, those from before the area,
    // then those made since; each in the order it was made.
    auto order = [this](const Object &object) -> std::pair<int, uint64_t> {
        const uint64_t made = object.runtimeIncarnation();
        if (made < runtimeIncarnation()) {
            return {2, made};
        }
        return {made < _instanceListEnd ? 0 : 3, made};
    };
    auto take = [this, &order](const std::shared_ptr<Object> &object) {
        _taggedObjects[object->tag()].push_back({order(*object), object});
    };
    for (const auto &object : _objects) {
        // A camera is a view of the area, not an object known by tag.
        if (object->type() == ObjectType::Camera) {
            continue;
        }
        take(object);
        // Scripts look the player character up by the empty tag.
        if (object == _game.party().actualPlayer() && !object->tag().empty()) {
            _taggedObjects[""].push_back({order(*object), object});
        }
        visitHeldItems(*object, take);
    }
    // The player character waits outside the area while a companion takes its
    // place, and still holds the party's items.
    if (const auto holder = _game.party().actualPlayer(); holder && !isObjectResident(*holder)) {
        for (const auto &item : holder->items()) {
            take(item);
            visitHeldItems(*item, take);
        }
    }
    if (auto self = _game.getObjectById(_id)) {
        _taggedObjects[_tag].push_back({{1, 0}, self});
    }
    for (auto &[_, objects] : _taggedObjects) {
        std::sort(objects.begin(), objects.end(), [](const auto &a, const auto &b) { return a.order < b.order; });
    }
}

std::shared_ptr<Object> Area::getTaggedObject(const std::string &tag, int nth) const {
    if (nth < 0) {
        return nullptr;
    }
    gatherTaggedObjects();
    auto objects = _taggedObjects.find(tag);
    if (objects == _taggedObjects.end()) {
        return nullptr;
    }
    // An object destroyed since it was gathered is passed over.
    for (const auto &entry : objects->second) {
        auto object = entry.object.resolve();
        if (object && nth-- == 0) {
            return object;
        }
    }
    return nullptr;
}

void Area::landObject(Object &object) {
    const glm::vec3 position {object.position()};
    object.setPosition(glm::vec3(position.x, position.y, groundHeight(position, GroundFace::Locating)));
}

void Area::groundCreature(Creature &creature) {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    const glm::vec3 position {creature.position()};
    std::shared_ptr<scene::WalkmeshSceneNode> walkmesh;
    const int hint = creature.groundRoomHint();
    // In TSL the room the creature was last found in is kept while the
    // vertical through the creature meets it; where floors lie over others,
    // not while the creature stands at the level of another room's floor and
    // not of that room's.
    const auto atLevel = [&](const scene::WalkmeshSceneNode &room) {
        const auto face = sceneGraph.findRoomFace(room, position, scene::RoomFaceProbe::Locating);
        return face && std::abs(face->height - position.z) <= graphics::Walkmesh::kFloorHeadroom;
    };
    std::shared_ptr<scene::WalkmeshSceneNode> hinted;
    if (_game.isTSL() && hint >= 0 && hint < static_cast<int>(_layoutWalkmeshes.size()) && _layoutWalkmeshes[hint] &&
        sceneGraph.findRoomFace(*_layoutWalkmeshes[hint], position, scene::RoomFaceProbe::Locating)) {
        hinted = _layoutWalkmeshes[hint];
    }
    if (hinted && sceneGraph.hasStackedFloors() && !atLevel(*hinted)) {
        const auto found = sceneGraph.findRoomWalkmesh(position);
        if (found && found != hinted && atLevel(*found)) {
            hinted = nullptr;
        }
    }
    if (hinted) {
        walkmesh = hinted;
    } else {
        walkmesh = sceneGraph.findRoomWalkmesh(position);
        const auto found = std::find(_layoutWalkmeshes.begin(), _layoutWalkmeshes.end(), walkmesh);
        if (walkmesh && found != _layoutWalkmeshes.end()) {
            creature.setGroundRoomHint(static_cast<int>(found - _layoutWalkmeshes.begin()));
        }
    }
    glm::vec3 grounded {position.x, position.y, 0.0f};
    if (walkmesh) {
        const auto face = sceneGraph.findRoomFace(*walkmesh, position, scene::RoomFaceProbe::Locating);
        grounded.z = face ? face->height : kNoRoomFaceHeight;
    } else {
        // A follower off the rooms goes back to its follow point.
        const auto &party = _game.party();
        const auto &members = party.members();
        const auto leader = party.getLeader();
        if (leader.get() != &creature && !_game.isDialogUnderWay()) {
            for (size_t slot = 0; slot < members.size() && slot < static_cast<size_t>(kPartyFollowSlots); ++slot) {
                if (members[slot].creature.get() != &creature) {
                    continue;
                }
                const glm::vec3 point {party.followPoint(static_cast<int>(slot))};
                if (auto spot = computeSafeLocation(point, kFollowerRecoveryRadius, creature, true)) {
                    grounded = glm::vec3(spot->x, spot->y, groundHeight(position, GroundFace::Locating));
                } else {
                    grounded = point;
                }
                break;
            }
        }
    }
    if (grounded == position) {
        return;
    }
    creature.setPosition(grounded);
    if (glm::vec2(grounded) != glm::vec2(position)) {
        determineObjectRoom(creature);
    }
}

glm::vec3 Area::partySpawnPosition(const glm::vec3 &location, const Creature &creature) const {
    if (!hasRoomAt(location)) {
        return glm::vec3(0.0f);
    }
    return computeSafeLocation(location, kPartySpawnPlacementRadius, creature, true).value_or(location);
}

bool Area::isPositionWalkable(const glm::vec3 &position) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto room = sceneGraph.findRoomWalkmesh(position);
    if (!room) {
        return false;
    }
    const auto face = sceneGraph.findRoomFace(*room, position, scene::RoomFaceProbe::WalkCheck);
    return _services.game.surfaces.isWalkable(face ? static_cast<int>(face->material) : 0);
}

float Area::groundHeight(const glm::vec3 &position, GroundFace face) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto room = sceneGraph.findRoomWalkmesh(position);
    if (!room) {
        return 0.0f;
    }
    const auto probe = face == GroundFace::Locating ? scene::RoomFaceProbe::Locating : scene::RoomFaceProbe::Any;
    const auto found = sceneGraph.findRoomFace(*room, position, probe);
    return found ? found->height : kNoRoomFaceHeight;
}

glm::vec3 Area::groundNormal(const glm::vec3 &position) const {
    static constexpr glm::vec3 kUp {0.0f, 0.0f, 1.0f};
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    auto room = sceneGraph.findRoomWalkmesh(position);
    if (!room) {
        return kUp;
    }
    const auto found = sceneGraph.findRoomFace(*room, position, scene::RoomFaceProbe::Locating);
    return found ? found->normal : kUp;
}

bool Area::hasRoomAt(const glm::vec3 &position) const {
    return _services.scene.graphs.get(_sceneName).findRoomWalkmesh(position) != nullptr;
}

bool Area::hasStackedFloors() const {
    return _services.scene.graphs.get(_sceneName).hasStackedFloors();
}

bool Area::isAtLevelOf(const glm::vec3 &point, float height) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    if (!sceneGraph.hasStackedFloors()) {
        return true;
    }
    const glm::vec3 probe {point.x, point.y, height};
    float floor = height;
    if (const auto room = sceneGraph.findRoomWalkmesh(probe)) {
        const auto face = sceneGraph.findRoomFace(*room, probe, scene::RoomFaceProbe::Locating);
        if (!face) {
            return false;
        }
        floor = face->height;
    }
    return std::abs(floor - point.z) <= graphics::Walkmesh::kFloorHeadroom;
}

float Area::roomLookupHeight(float height) const {
    return hasStackedFloors() ? height : 0.0f;
}

graphics::Walkmesh::HeightBand Area::staticWallBand(const Creature &walker, float low, float high) const {
    static constexpr float kStaticWallReach = 1000.0f;
    static constexpr float kOverhead = 0.1f;
    if (!hasStackedFloors()) {
        return {low - kStaticWallReach, high + kStaticWallReach};
    }
    return {low - graphics::Walkmesh::kFloorHeadroom, high + walker.collisionHeight() + kOverhead};
}

// How far up from its feet a creature stands in the way of others where
// floors lie over others: its collision height, but no less than a floor's
// headroom, so that one of no height still meets those beside it.
static float standingHeight(const Creature &creature) {
    return std::max(creature.collisionHeight(), graphics::Walkmesh::kFloorHeadroom);
}

// Whether a creature, from its feet up through its standing height, keeps
// clear of the heights from low to high: where floors lie over others, it
// stands on another floor.
static bool clearsHeights(const Creature &creature, float low, float high) {
    const float feet = creature.position().z;
    return feet > high || feet + standingHeight(creature) < low;
}

// Blocking faces are the non-walkable ones that walking is checked against,
// in the rooms and in doors and placeables alike.
static std::set<uint32_t> blockingSurfaces(const ISurfaces &surfaces) {
    const auto walkable = surfaces.getWalkableSurfaces();
    std::set<uint32_t> blocking;
    for (uint32_t material : surfaces.getWalkcheckSurfaces()) {
        if (walkable.count(material) == 0) {
            blocking.insert(material);
        }
    }
    return blocking;
}

// Whether an enabled walkmesh has a blocking face within radius of the level
// segment between two points, between two heights.
static bool hasBlockingFaceWithin(const std::shared_ptr<scene::WalkmeshSceneNode> &node, const std::set<uint32_t> &blocking,
                                  const glm::vec3 &from, const glm::vec3 &to, float radius, float minZ, float maxZ) {
    if (!node || !node->isEnabled()) {
        return false;
    }
    const glm::vec3 localFrom {node->absoluteTransformInverse() * glm::vec4(from, 1.0f)};
    const glm::vec3 localTo {node->absoluteTransformInverse() * glm::vec4(to, 1.0f)};
    const float shift = localFrom.z - from.z;
    return node->walkmesh().hasFaceWithin(blocking, localFrom, localTo, radius, minZ + shift, maxZ + shift);
}

// Where a walker of the given radius, swept along the level segment between
// two points, first meets a blocking face of an enabled walkmesh between two
// heights; the contact's normal in world coordinates.
static std::optional<graphics::Walkmesh::Contact> sweepWalkmesh(const std::shared_ptr<scene::WalkmeshSceneNode> &node, const std::set<uint32_t> &blocking,
                                                                const glm::vec3 &from, const glm::vec3 &to, float radius, float minZ, float maxZ) {
    if (!node || !node->isEnabled()) {
        return std::nullopt;
    }
    const glm::vec3 localFrom {node->absoluteTransformInverse() * glm::vec4(from, 1.0f)};
    const glm::vec3 localTo {node->absoluteTransformInverse() * glm::vec4(to, 1.0f)};
    const float shift = localFrom.z - from.z;
    auto contact = node->walkmesh().sweep(blocking, localFrom, localTo, radius, minZ + shift, maxZ + shift);
    if (contact) {
        contact->normal = glm::vec3(node->absoluteTransform() * glm::vec4(contact->normal, 0.0f));
    }
    return contact;
}

// Whether a wall of a door as it stands lies within radius of the level
// segment between two points, between two heights.
static bool hasDoorWallWithin(const Door &door, const std::set<uint32_t> &blocking,
                              const glm::vec3 &from, const glm::vec3 &to, float radius, float minZ, float maxZ) {
    for (const auto &node : {door.walkmeshOpen1(), door.walkmeshOpen2(), door.walkmeshClosed()}) {
        if (hasBlockingFaceWithin(node, blocking, from, to, radius, minZ, maxZ)) {
            return true;
        }
    }
    return false;
}

std::vector<const scene::IUser *> Area::walkExcluded(const Creature &creature) const {
    std::vector<const scene::IUser *> excluded {&creature};
    if (auto ignored = _game.getObjectById(creature.ignoredObject())) {
        excluded.push_back(ignored.get());
    }
    return excluded;
}

bool Area::hasDoorWallAlong(const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const {
    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const float radius = creature.personalSpace();
    for (const auto &object : _objectsByType.at(ObjectType::Door)) {
        if (object->id() == creature.ignoredObject()) {
            continue;
        }
        if (hasDoorWallWithin(static_cast<const Door &>(*object), blocking, from, to, radius, minZ, maxZ)) {
            return true;
        }
    }
    return false;
}

bool Area::isClosedDoorBetween(const glm::vec3 &from, const glm::vec3 &to) const {
    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const auto &doors = _objectsByType.at(ObjectType::Door);
    // Only a door that stands closed has its closed walls enabled.
    return std::any_of(doors.begin(), doors.end(), [&](const auto &object) {
        return hasBlockingFaceWithin(static_cast<const Door &>(*object).walkmeshClosed(), blocking, from, to, 0.0f, from.z, from.z);
    });
}

std::optional<std::reference_wrapper<const Object>> Area::findStaticWallAlong(
    const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const {
    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const float radius = creature.personalSpace();
    for (const auto &object : _objectsByType.at(ObjectType::Door)) {
        if (object->id() != creature.ignoredObject() &&
            hasDoorWallWithin(static_cast<const Door &>(*object), blocking, from, to, radius, minZ, maxZ)) {
            return std::cref(*object);
        }
    }
    for (const auto &object : _objectsByType.at(ObjectType::Placeable)) {
        if (object->id() != creature.ignoredObject() &&
            hasBlockingFaceWithin(static_cast<const Placeable &>(*object).walkmesh(), blocking, from, to, radius, minZ, maxZ)) {
            return std::cref(*object);
        }
    }
    return std::nullopt;
}

std::optional<Area::StaticWallContact> Area::findStaticWallContact(
    const glm::vec3 &from, const glm::vec3 &to, const Creature &creature, float minZ, float maxZ) const {
    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const float radius = creature.personalSpace();
    std::optional<StaticWallContact> nearest;
    const auto consider = [&](const Object &object, const std::shared_ptr<scene::WalkmeshSceneNode> &node) {
        auto contact = sweepWalkmesh(node, blocking, from, to, radius, minZ, maxZ);
        if (contact && (!nearest || contact->distance < nearest->contact.distance)) {
            nearest = StaticWallContact {std::cref(object), *contact};
        }
    };
    for (const auto &object : _objectsByType.at(ObjectType::Door)) {
        if (object->id() == creature.ignoredObject()) {
            continue;
        }
        const auto &door = static_cast<const Door &>(*object);
        for (const auto &node : {door.walkmeshOpen1(), door.walkmeshOpen2(), door.walkmeshClosed()}) {
            consider(door, node);
        }
    }
    for (const auto &object : _objectsByType.at(ObjectType::Placeable)) {
        if (object->id() != creature.ignoredObject()) {
            consider(*object, static_cast<const Placeable &>(*object).walkmesh());
        }
    }
    return nearest;
}

bool Area::isSafeLocationPoint(const glm::vec3 &point, const Creature &creature) const {
    if (!hasRoomAt(point + kSafeLocationRoomOffset)) {
        return false;
    }

    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const float radius = creature.personalSpace();
    const float minZ = point.z - kSafeLocationFloorBand;
    const float maxZ = point.z + creature.collisionHeight();
    auto blocked = [&](const std::shared_ptr<scene::WalkmeshSceneNode> &node) {
        return hasBlockingFaceWithin(node, blocking, point, point, radius, minZ, maxZ);
    };
    for (const auto &[name, room] : _rooms) {
        if (blocked(room->walkmesh())) {
            return false;
        }
    }
    if (hasObjectWallWithin(blocking, point, radius, minZ, maxZ)) {
        return false;
    }

    return !hasCreatureWithin(point, creature);
}

bool Area::hasObjectWallWithin(
    const std::set<uint32_t> &blocking, const glm::vec3 &point, float radius, float minZ, float maxZ) const {
    for (const auto &object : _objectsByType.at(ObjectType::Door)) {
        if (hasDoorWallWithin(static_cast<const Door &>(*object), blocking, point, point, radius, minZ, maxZ)) {
            return true;
        }
    }
    for (const auto &object : _objectsByType.at(ObjectType::Placeable)) {
        if (hasBlockingFaceWithin(static_cast<const Placeable &>(*object).walkmesh(), blocking, point, point, radius, minZ, maxZ)) {
            return true;
        }
    }
    return false;
}

bool Area::hasCreatureWithin(const glm::vec3 &point, const Creature &creature) const {
    if (creature.isPassable()) {
        return false;
    }
    const float ownRadius = creature.creaturePersonalSpace() + kCreatureCollisionEpsilon;
    const bool stacked = hasStackedFloors();
    for (const auto &object : _objectsByType.at(ObjectType::Creature)) {
        const auto &other = static_cast<const Creature &>(*object);
        if (&other == &creature || other.isPassable() || other.isDead() || other.isTemporarilyDead() ||
            (stacked && clearsHeights(other, point.z, point.z + standingHeight(creature)))) {
            continue;
        }
        const float reach = ownRadius + other.creaturePersonalSpace();
        const glm::vec2 offset {glm::vec2(other.position()) - glm::vec2(point)};
        if (glm::dot(offset, offset) < reach * reach) {
            return true;
        }
    }
    return false;
}

// The safe spot's clearance from walls applies only to spots the search
// picks, so a creature placed near a wall stays there.
glm::vec3 Area::placedCreaturePosition(const glm::vec3 &position, const Creature &creature) const {
    const glm::vec3 grounded {position.x, position.y, groundHeight(position, GroundFace::Locating)};
    const float minZ = grounded.z - kSafeLocationFloorBand;
    const float maxZ = grounded.z + creature.collisionHeight();
    if (isPositionWalkable(grounded) &&
        !hasObjectWallWithin(blockingSurfaces(_services.game.surfaces), grounded, 0.0f, minZ, maxZ) &&
        !hasCreatureWithin(grounded, creature)) {
        return grounded;
    }
    return computeSafeLocation(position, kCreaturePlacementRadius, creature, true).value_or(position);
}

std::optional<glm::vec3> Area::searchSquareRings(
    const glm::vec3 &center,
    float height,
    float halfWidth,
    float step,
    const std::function<bool(float)> &continues,
    const std::function<std::optional<glm::vec3>(const glm::vec3 &, bool)> &accept) const {
    auto spotAt = [&](float x, float y, bool row) -> std::optional<glm::vec3> {
        height = groundHeight(glm::vec3(x, y, height), GroundFace::Top);
        return accept(glm::vec3(x, y, height), row);
    };
    do {
        const float minX = center.x - halfWidth;
        const float maxX = center.x + halfWidth;
        const float minY = center.y - halfWidth;
        const float maxY = center.y + halfWidth;
        for (float x = minX; x <= maxX; x += step) {
            for (float y : {minY, maxY}) {
                if (auto spot = spotAt(x, y, true)) {
                    return spot;
                }
            }
        }
        for (float x : {minX, maxX}) {
            for (float y = minY + step; y <= maxY - step; y += step) {
                if (auto spot = spotAt(x, y, false)) {
                    return spot;
                }
            }
        }
        halfWidth += step;
    } while (continues(halfWidth));
    return std::nullopt;
}

std::optional<glm::vec3> Area::computeSafeLocation(
    const glm::vec3 &position, float radius, const Creature &creature, bool clearLine) const {
    const glm::vec3 grounded {position.x, position.y, groundHeight(position, GroundFace::Locating)};
    if (isSafeLocationPoint(grounded, creature)) {
        return grounded;
    }
    if (!testsWaysFrom(grounded, creature)) {
        clearLine = false;
    }

    const float step = creature.personalSpace();
    float halfWidth;
    if (radius > 0.0f) {
        if (!(radius > 1.0f)) {
            return std::nullopt;
        }
        halfWidth = 1.0f;
    } else {
        halfWidth = step;
    }
    const float limit = std::max(step, -radius);
    // Row spots must be reachable unless only a creature is in the way;
    // column spots need only a way that stays within the rooms. Neither way
    // may pass a door wall.
    return searchSquareRings(position, grounded.z, halfWidth, step, [&](float width) { return radius > 0.0f ? radius > width : limit >= width; }, [&](const glm::vec3 &spot, bool row) -> std::optional<glm::vec3> {
            if (!isSafeLocationPoint(spot, creature)) {
                return std::nullopt;
            }
            if (!clearLine) {
                return spot;
            }
            const DirectLine line = testDirectLine(creature, spot, position).result;
            if (row ? line != DirectLine::Clear && line != DirectLine::CreatureBlocked : line == DirectLine::LeavesRooms) {
                return std::nullopt;
            }
            const float minZ = std::min(spot.z, position.z) - kSafeLocationDoorBand;
            const float maxZ = std::max(spot.z, position.z) + creature.collisionHeight();
            if (hasDoorWallAlong(spot, position, creature, minZ, maxZ)) {
                return std::nullopt;
            }
            return spot; });
}

bool Area::testsWaysFrom(const glm::vec3 &spot, const Creature &creature) const {
    const glm::vec3 probe {kSafeLocationDoorProbe, kSafeLocationDoorProbe, 0.0f};
    return isPositionWalkable(spot) && !hasDoorWallAlong(spot - probe, spot + probe, creature, spot.z, spot.z + creature.collisionHeight());
}

std::optional<glm::vec3> Area::computeSafeLocationInDirection(
    const glm::vec3 &base, const glm::vec3 &direction, float radius, const Creature &creature, bool clearLine) const {
    static constexpr double kRowRounding = 0.01;
    // Spots stand at the top ground height, their rooms looked for around the
    // height of the first spot for it, and around base's height for the rows.
    const auto spotAt = [this](const glm::vec3 &point) {
        return glm::vec3(point.x, point.y, groundHeight(point, GroundFace::Top));
    };
    const glm::vec3 first {spotAt(base + direction)};
    if (isSafeLocationPoint(first, creature)) {
        return first;
    }
    if (!testsWaysFrom(first, creature)) {
        clearLine = false;
    }

    const float step = creature.personalSpace();
    const glm::vec2 along {glm::normalize(glm::vec2(direction))};
    const glm::vec2 across {along.y, -along.x};
    for (float width = step; radius > width; width += step) {
        const int row = static_cast<int>((static_cast<double>(width) + kRowRounding) / static_cast<double>(step));
        for (int i = -row; i <= row; ++i) {
            const glm::vec3 spot {spotAt(glm::vec3(glm::vec2(base) + static_cast<float>(row) * along + static_cast<float>(i) * across, base.z))};
            if (!isSafeLocationPoint(spot, creature)) {
                continue;
            }
            const float low = std::min(spot.z, base.z);
            if (clearLine && hasDoorWallAlong(base, spot, creature, low - kSafeLocationDoorBand, low + creature.collisionHeight())) {
                continue;
            }
            return spot;
        }
    }
    return computeSafeLocation(base, radius, creature, clearLine);
}

std::optional<glm::vec3> Area::findOpenSpotInSight(const glm::vec3 &center, const Creature &creature) const {
    const glm::vec3 grounded {center.x, center.y, groundHeight(center, GroundFace::Top)};
    if (isSafeLocationPoint(grounded, creature)) {
        return grounded;
    }
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    return searchSquareRings(center, grounded.z, 1.0f, creature.personalSpace(), [](float width) { return width < kOpenSpotSearchExtent; }, [&](const glm::vec3 &spot, bool) -> std::optional<glm::vec3> {
            if (!isSafeLocationPoint(spot, creature)) {
                return std::nullopt;
            }
            if (glm::distance(center, spot) > kOpenSpotMaxDistance) {
                return std::nullopt;
            }
            Collision collision;
            if (sceneGraph.testLineOfSight(center, spot, collision)) {
                return std::nullopt;
            }
            return spot; });
}

// Candidates lie strictly within three metres of the box across y and short
// of three metres past its far x edge; along x they start at the centre's
// offset into the box, less three metres. They are taken in order of x and
// moved one at a time, so each placement sees the creatures moved before it.
// A creature at the very centre is pushed along +x.
void Area::budgeCreatures(const glm::vec3 &center, const graphics::AABB &bounds,
                          std::optional<std::reference_wrapper<const Door>> shutDoor) {
    static constexpr float kDirectionEpsilon = 1e-9f;
    const glm::vec3 &min = bounds.min();
    const glm::vec3 &max = bounds.max();
    const float firstX = center.x - min.x - kBudgeMargin;
    std::vector<std::shared_ptr<Creature>> candidates;
    for (const auto &object : _objectsByType.at(ObjectType::Creature)) {
        const glm::vec3 &position = object->position();
        if (position.x < firstX || position.x >= max.x + kBudgeMargin) {
            continue;
        }
        if (position.y <= min.y - kBudgeMargin || position.y >= max.y + kBudgeMargin) {
            continue;
        }
        candidates.push_back(std::static_pointer_cast<Creature>(object));
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return a->position().x < b->position().x;
    });
    for (const auto &creature : candidates) {
        const glm::vec3 position {creature->position()};
        if (isSafeLocationPoint(position, *creature)) {
            continue;
        }
        const glm::vec3 offset {position - center};
        const float length = glm::length(offset);
        const glm::vec3 away {length < kDirectionEpsilon ? glm::vec3(1.0f, 0.0f, 0.0f) : offset / length};
        const glm::vec3 start {shutDoor ? shutDoor->get().nearestActionPoint(position, false) : position + away};
        if (auto spot = computeSafeLocation(start, kBudgePlacementRadius, *creature, false)) {
            creature->setPosition(*spot);
            determineObjectRoom(*creature);
        }
    }
}

void Area::updateSubAreaOccupancy(const std::shared_ptr<Creature> &creature, bool announce, std::optional<glm::vec3> from) {
    for (const auto &object : _objectsByType[ObjectType::Encounter]) {
        static_cast<Encounter &>(*object).updateOccupancy(creature, announce, from);
    }
    for (const auto &object : _objectsByType[ObjectType::AreaOfEffect]) {
        static_cast<AreaOfEffect &>(*object).updateOccupancy(creature, announce, from);
    }
    for (const auto &object : _objectsByType[ObjectType::Door]) {
        static_cast<Door &>(*object).updateOutlineOccupancy(*creature, announce);
    }
}

void Area::noteArrival(const std::shared_ptr<Creature> &creature) {
    updateSubAreaOccupancy(creature);
    for (const auto &object : _objectsByType[ObjectType::Trigger]) {
        static_cast<Trigger &>(*object).admitArrival(creature);
    }
}

void Area::jumpCarriedAreaEffects(const Creature &carrier) {
    for (const auto &object : _objectsByType[ObjectType::AreaOfEffect]) {
        auto &areaOfEffect = static_cast<AreaOfEffect &>(*object);
        if (areaOfEffect.carrier().get() == &carrier) {
            areaOfEffect.jumpToCarrier();
        }
    }
}

std::optional<std::reference_wrapper<const Creature>> Area::findBlockingCreature(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to) const {
    CreatureCollision collision;
    findCreatureCollision(mover, from, to, collision);
    return collision.creature;
}

Area::DirectLineTest Area::testWalkStep(
    const Creature &mover,
    const glm::vec3 &from,
    const glm::vec3 &to,
    std::optional<std::reference_wrapper<const Creature>> ignored) const {
    // In TSL a walk is followed through no more than this many rooms.
    static constexpr int kMaxRoomsOnWalk = 100;
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    DirectLineTest test;
    std::vector<float> crossings;
    Collision roomExit;
    const bool leavesRooms = sceneGraph.testRoomWalk(from, to, mover.personalSpace(), mover.collisionHeight(),
                                                     _game.isTSL() ? std::make_optional(kMaxRoomsOnWalk) : std::nullopt,
                                                     crossings, roomExit);
    if (leavesRooms && !roomExit.user) {
        test.result = DirectLine::LeavesRooms;
        test.stopPoint = from;
        test.normal = roomExit.normal;
        return test;
    }
    // The walk is settled room by room: what stops it in an earlier room
    // counts before anything in a later one, and in each room walls count
    // before creatures. Only what stands before the walk runs out of the
    // rooms counts.
    const glm::vec3 line {to - from};
    const auto fractionOf = [&](const glm::vec3 &point) {
        return glm::dot(point - from, line) / glm::dot(line, line);
    };
    const auto roomStart = [&](float fraction) {
        float start = 0.0f;
        for (float crossing : crossings) {
            if (crossing < fraction) {
                start = crossing;
            }
        }
        return start;
    };
    const auto creatureBefore = [&](const glm::vec3 &end) {
        CreatureCollision creatureCollision;
        if (!findCreatureCollision(mover, from, end, creatureCollision, ignored)) {
            return false;
        }
        test.result = DirectLine::CreatureBlocked;
        test.blocker = creatureCollision.creature;
        test.stopPoint = from + (end - from) * creatureCollision.time;
        test.normal = glm::vec3 {creatureCollision.normal, 0.0f};
        return true;
    };
    const auto creatureInEarlierRoom = [&](float fraction) {
        const float start = roomStart(fraction);
        return start > 0.0f && creatureBefore(from + line * start);
    };
    const glm::vec3 reach {leavesRooms ? roomExit.intersection : to};
    Collision collision;
    if (findWalkLineWall(mover, from, reach, collision)) {
        if (creatureInEarlierRoom(fractionOf(collision.intersection))) {
            return test;
        }
        test.result = DirectLine::Blocked;
        test.stopPoint = collision.intersection;
        if (auto door = dynamic_cast<const Door *>(collision.user)) {
            test.door = *door;
        }
        test.normal = collision.normal;
        return test;
    }
    if (leavesRooms) {
        // Where the walk runs out of the rooms, a door or placeable wall
        // there stops it first, across the heights the walk spans in the
        // room it leaves the rooms from (see staticWallBand).
        const float exit = fractionOf(reach);
        const glm::vec3 entry {from + line * roomStart(exit)};
        const auto wallBand = staticWallBand(mover, std::min(entry.z, reach.z), std::max(entry.z, reach.z));
        if (auto object = findStaticWallAlong(reach, reach, mover, wallBand.low, wallBand.high)) {
            if (creatureInEarlierRoom(exit)) {
                return test;
            }
            test.result = DirectLine::Blocked;
            test.stopPoint = reach;
            if (object->get().type() == ObjectType::Door) {
                test.door = static_cast<const Door &>(object->get());
            }
            test.normal = roomExit.normal;
            return test;
        }
    }
    if (creatureBefore(reach)) {
        return test;
    }
    if (leavesRooms) {
        test.result = DirectLine::LeavesRooms;
        test.stopPoint = reach;
        test.normal = roomExit.normal;
    }
    return test;
}

Area::DirectLineTest Area::testDirectLine(
    const Creature &mover,
    const glm::vec3 &from,
    const glm::vec3 &to,
    std::optional<std::reference_wrapper<const Creature>> ignored) const {
    // In TSL a walk is followed through no more than this many rooms.
    static constexpr int kMaxRoomsOnWalk = 100;
    // Room walls are looked for this far below the heights the walk spans in
    // a room, and this far above those plus the walker's height; door and
    // placeable walls across the band staticWallBand gives.
    static constexpr float kRoomWallMargin = 0.1f;

    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    DirectLineTest test;
    std::vector<scene::RoomStretch> stretches;
    Collision roomEnd;
    const scene::RoomWalkEnd walkEnd = sceneGraph.walkRooms(from, to, _game.isTSL() ? std::make_optional(kMaxRoomsOnWalk) : std::nullopt,
                                                            /*withBands=*/true, stretches, roomEnd);
    if (walkEnd == scene::RoomWalkEnd::OffRooms) {
        test.result = DirectLine::LeavesRooms;
        test.stopPoint = from;
        test.normal = roomEnd.normal;
        return test;
    }
    const glm::vec3 line {to - from};
    const glm::vec2 level {line};
    const float length2 = glm::dot(level, level);
    const glm::vec3 back {length2 > 0.0f ? glm::vec3(-level / std::sqrt(length2), 0.0f) : glm::vec3(0.0f)};
    // Where the walk runs out of the rooms, as a fraction of it.
    const float last = walkEnd == scene::RoomWalkEnd::Dest || length2 == 0.0f
                           ? 1.0f
                           : glm::dot(glm::vec2(roomEnd.intersection - from), level) / length2;
    // A scene graph that records no stretch, as a test's may, has the walk
    // settled as one stretch with no room walls.
    if (stretches.empty()) {
        stretches.push_back(scene::RoomStretch {});
    }
    const auto blocking = blockingSurfaces(_services.game.surfaces);
    const float radius = mover.personalSpace();
    for (size_t i = 0; i < stretches.size(); ++i) {
        const scene::RoomStretch &stretch = stretches[i];
        const glm::vec3 start {from + line * stretch.from};
        const glm::vec3 end {from + line * (i + 1 < stretches.size() ? stretches[i + 1].from : last)};
        const float span = glm::length(glm::vec2(end - start));
        const auto pointAt = [&](float distance) {
            return span > 0.0f ? start + (end - start) * (distance / span) : start;
        };
        float low = std::min(start.z, end.z);
        float high = std::max(start.z, end.z);
        std::optional<graphics::Walkmesh::Contact> roomContact;
        if (stretch.room) {
            if (!stretch.band) {
                test.result = DirectLine::Blocked;
                test.stopPoint = start;
                test.normal = back;
                return test;
            }
            low = stretch.band->low;
            high = stretch.band->high;
            const float minZ = low - kRoomWallMargin;
            const float maxZ = high + mover.collisionHeight() + kRoomWallMargin;
            roomContact = sweepWalkmesh(stretch.room, blocking, start, end, radius, minZ, maxZ);
        }
        // The nearer of the room's wall and a door's or placeable's stops the
        // walk; on a tie the door or placeable does, so that a door in the
        // way is known.
        const auto wallBand = staticWallBand(mover, low, high);
        const auto wall = findStaticWallContact(start, end, mover, wallBand.low, wallBand.high);
        if (wall && (!roomContact || wall->contact.distance <= roomContact->distance)) {
            test.result = DirectLine::Blocked;
            test.stopPoint = pointAt(wall->contact.distance);
            if (wall->object.get().type() == ObjectType::Door) {
                test.door = static_cast<const Door &>(wall->object.get());
            }
            test.normal = wall->contact.normal;
            test.contact = wall->contact.kind;
            return test;
        }
        if (roomContact) {
            test.result = DirectLine::Blocked;
            test.stopPoint = pointAt(roomContact->distance);
            test.normal = roomContact->normal;
            test.contact = roomContact->kind;
            return test;
        }
        CreatureCollision creatureCollision;
        if (findCreatureCollision(mover, start, end, creatureCollision, ignored)) {
            test.result = DirectLine::CreatureBlocked;
            test.blocker = creatureCollision.creature;
            test.stopPoint = start + (end - start) * creatureCollision.time;
            test.normal = glm::vec3 {creatureCollision.normal, 0.0f};
            return test;
        }
    }
    if (walkEnd != scene::RoomWalkEnd::Dest) {
        test.result = DirectLine::LeavesRooms;
        test.stopPoint = roomEnd.intersection;
        test.normal = roomEnd.normal;
    }
    return test;
}

bool Area::isWalkLineBlocked(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to) const {
    Collision collision;
    return findWalkLineWall(mover, from, to, collision);
}

bool Area::findWalkLineWall(const Creature &mover, const glm::vec3 &from, const glm::vec3 &to, Collision &outCollision) const {
    // Walls are tested just above the ground, as walking tests them.
    const glm::vec3 lift {0.0f, 0.0f, 0.1f};
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    if (!sceneGraph.testWalkExcluding(from + lift, to + lift, walkExcluded(mover), outCollision)) {
        return false;
    }
    outCollision.intersection -= lift;
    return true;
}

// A blocked bearing turns a quarter either way, keeping only its level part, or
// straight back.
static glm::vec3 turnedAside(const glm::vec3 &direction) {
    switch (randomInt(0, 2)) {
    case 1:
        return glm::vec3(-direction.y, direction.x, 0.0f);
    case 2:
        return glm::vec3(direction.y, -direction.x, 0.0f);
    default:
        return -direction;
    }
}

glm::vec3 Area::randomDestination(const Creature &mover, int range) const {
    static constexpr int kTries = 22;
    static constexpr float kShrink = 0.75f;
    static constexpr float kShortestShrunk = 2.5f;
    static constexpr float kShortest = 1.0f;
    static constexpr int kRandMax = 0x7fff;

    const glm::vec3 &origin = mover.position();
    const int span = 2 * range;
    const int dx = randomInt(0, kRandMax) % span - range;
    const int dy = randomInt(0, kRandMax) % span - range;
    glm::vec3 target {origin.x + static_cast<float>(dx), origin.y + static_cast<float>(dy), roomLookupHeight(origin.z)};
    target.z = groundHeight(target, GroundFace::Locating);

    glm::vec3 direction {target - origin};
    const float fullDistance = glm::length(direction);
    if (fullDistance > 0.0f) {
        direction /= fullDistance;
    }
    float distance = fullDistance;
    for (int attempt = 0; attempt < kTries; ++attempt) {
        if (testDirectLine(mover, origin, target).result == DirectLine::Clear) {
            return target;
        }
        if (kShrink * distance >= kShortestShrunk) {
            distance *= kShrink;
        } else {
            // The distance starts over in the new direction.
            direction = turnedAside(direction);
            distance = fullDistance;
        }
        target = origin + direction * distance;
        if (distance < kShortest) {
            return origin;
        }
    }
    return origin;
}

std::optional<glm::vec3> Area::randomWalkPoint(const Creature &walker, const glm::vec3 &home) const {
    static constexpr int kTries = 22;
    static constexpr int kSpan = 15;
    static constexpr int kReach = 7;
    static constexpr float kShrink = 0.75f;
    static constexpr float kShortestShare = 0.3f;
    static constexpr float kShortest = 1.0f;
    static constexpr int kRandMax = 0x7fff;

    const int dx = randomInt(0, kRandMax) % kSpan - kReach;
    const int dy = randomInt(0, kRandMax) % kSpan - kReach;
    glm::vec3 target {home.x + static_cast<float>(dx), home.y + static_cast<float>(dy), roomLookupHeight(home.z)};
    target.z = groundHeight(target, GroundFace::Locating);

    const glm::vec3 &origin = walker.position();
    glm::vec3 direction {target - origin};
    const float fullDistance = glm::length(direction);
    if (fullDistance > 0.0f) {
        direction /= fullDistance;
    }
    const float shortestShrunk = kShortestShare * fullDistance;
    float distance = fullDistance;
    for (int attempt = 0; attempt < kTries; ++attempt) {
        if (testDirectLine(walker, origin, target).result == DirectLine::Clear) {
            return target;
        }
        if (kShrink * distance >= shortestShrunk) {
            distance *= kShrink;
        } else {
            // The distance starts over in the new direction.
            direction = turnedAside(direction);
            distance = fullDistance;
        }
        target = origin + direction * distance;
        if (distance < kShortest) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

glm::vec3 Area::computeAwayPoint(const Creature &mover, const glm::vec3 &threat, float distance) const {
    // Direction weights, from toward the threat round to straight away.
    static constexpr std::array<float, 8> kWeights {1.0f, 4.0f, 16.0f, 64.0f, 256.0f, 64.0f, 16.0f, 4.0f};
    // A blocked way is halved while the half is still at least this fraction.
    static constexpr float kSmallestHalf = 0.005f;

    const glm::vec3 &from = mover.position();
    const float standing2 = glm::distance2(from, threat);
    glm::vec2 towards {threat.x - from.x, threat.y - from.y};
    towards = glm::length(towards) < 1e-9f ? glm::vec2(1.0f, 0.0f) : glm::normalize(towards);

    glm::vec3 best {from};
    float bestScore = 0.0f;
    for (int direction = 0; direction < 8; ++direction) {
        const float angle = static_cast<float>(direction) * glm::quarter_pi<float>();
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);
        const glm::vec3 offset(glm::vec2(towards.x * cosine + towards.y * sine,
                                         towards.y * cosine - towards.x * sine) *
                                   distance,
                               0.0f);
        glm::vec3 point {from + offset};
        // A point still within reach of the threat is pushed out twice as far.
        if (glm::distance2(threat, point) < distance * distance) {
            point += offset;
        }

        if (testDirectLine(mover, from, point).result != DirectLine::Clear) {
            float fraction = 1.0f;
            bool clear = false;
            do {
                point = from + offset * fraction;
                clear = testDirectLine(mover, from, point).result == DirectLine::Clear;
                fraction *= 0.5f;
            } while (!clear && fraction >= kSmallestHalf);
            if (!clear || glm::distance2(threat, point) < standing2) {
                continue;
            }
        }

        const float score = glm::distance(point, threat) * kWeights[direction];
        if (score >= bestScore) {
            best = point;
            bestScore = score;
        }
    }
    return best;
}

void Area::loadPartyMember(const std::shared_ptr<Creature> &member, int index, bool preserveSavedPlacement) {
    bool loaded = std::find(_objects.begin(), _objects.end(), member) != _objects.end();

    // A live party member can cross this boundary while a dialogue still owns
    // its model as a stunt participant. Destination placement is a new
    // presentation lifetime: release the old assignment before applying the
    // entry transform so an authored destination stunt can acquire the same PC.
    if (!preserveSavedPlacement) {
        member->stopStuntMode();
    }

    if (!preserveSavedPlacement && index > 0) {
        auto leader = _game.party().getLeader();
        glm::vec3 position(leader->position());

        if (index < kPartyFollowSlots) {
            glm::quat rotation(glm::angleAxis(leader->getFacing(), glm::vec3(0.0f, 0.0f, 1.0f)));
            position += rotation * _game.party().formationOffset(index);
        }

        member->setPosition(computeSafeLocation(position, kPartyPlacementRadius, *member, false).value_or(position));
        member->setFacing(leader->getFacing());
    }

    landObject(*member);

    if (loaded) {
        determineObjectRoom(*member);
        return;
    }

    add(member);
}

void Area::retireCreatureAreaRuntime(const std::shared_ptr<Creature> &creature) {
    if (!creature ||
        std::find(_objects.begin(), _objects.end(), creature) == _objects.end()) {
        return;
    }

    auto runtimeObjects = _game.party().runtimeObjects();
    std::set<uint32_t> retainedObjectIds;
    for (const auto &object : runtimeObjects) {
        if (object)
            retainedObjectIds.insert(object->id());
    }

    // Creature-side handles must retire while Pathfinder and every referenced
    // outgoing object are alive. Area-owned structural attachments follow,
    // then the raw Room pointer is invalidated before Room destruction.
    creature->retireAreaRuntime(_pathfinder, retainedObjectIds);
    _game.combat().leaveArea(*creature);
    doDestroyObject(creature->id(), false);
    creature->setRoom(nullptr);
}

void Area::retirePartyMemberAreaRuntime(const std::shared_ptr<Creature> &member) {
    const bool exits = isObjectResident(*member) && !member->isDead();
    retireCreatureAreaRuntime(member);
    if (exits) {
        signalExited(*member);
    }
}

void Area::wearBackupHeadsApartFrom(const Creature &leader) {
    auto appearances = _services.resource.twoDas.get("appearance");
    if (!appearances) {
        return;
    }
    const int head = appearances->getInt(leader.appearance(), "normalhead", 0);
    const Party &party = _game.party();
    for (const auto &object : getObjectsByType(ObjectType::Creature)) {
        auto &creature = static_cast<Creature &>(*object);
        if (!party.isMember(creature) && appearances->getInt(creature.appearance(), "normalhead", 0) == head) {
            creature.wearBackupHead();
        }
    }
}

void Area::loadParty(const glm::vec3 &position, float facing, bool preserveSavedPlacement) {
    Party &party = _game.party();
    auto leader = party.getLeader();
    // A party left with no one under control and no follower places no one.
    if (!leader) {
        return;
    }

    // A party brought into the world anew, not restored from a saved game,
    // spawns each companion the player does not control: one that lay dying
    // gets up, and each joins the player's faction. A puppet only gets up.
    const bool spawnsAnew = !_game.isLoadingFromSaveGame();
    const auto spawnsCompanion = [&](const Party::Member &member) {
        return spawnsAnew && member.creature && party.isCompanion(member);
    };
    const auto revive = [this](Creature &creature) {
        if (creature.currentHitPoints() > 0) {
            return;
        }
        creature.applyEffect(_game.newEffect<ResurrectionEffect>(0), DurationType::Instant);
    };
    for (const auto &member : party.members()) {
        if (!spawnsCompanion(member)) {
            continue;
        }
        revive(*member.creature);
        party.spawnIntoPlayerFaction(*member.creature);
    }

    if (!preserveSavedPlacement) {
        leader->setPosition(computeSafeLocation(position, kEntryPlacementRadius, *leader, true).value_or(position));
        leader->setFacing(facing);
    }
    loadPartyMember(leader, 0, preserveSavedPlacement);
    // The player arrives in the encounter areas, areas of effect and door
    // outlines it stands in; a restored game records them without signalling.
    updateSubAreaOccupancy(leader, !preserveSavedPlacement);
    // A restored game also counts the leader inside the area transitions it
    // stands in, so it has to step out and in again to set one off.
    if (preserveSavedPlacement) {
        for (const auto &object : _objectsByType[ObjectType::Trigger]) {
            auto &trigger = static_cast<Trigger &>(*object);
            if (trigger.isAreaTransition() && trigger.isIn(leader->position())) {
                trigger.recordTenant(leader);
            }
        }
    }
    // Entering the area starts the trail over at the leader.
    party.resetFollowPath(*this, leader->position(), leader->getFacing(), false);

    // A place in the party that names nothing holds no one to place. Each
    // following companion and each puppet the party brings into the area
    // drops its actions, commandable or not; the leader, the player
    // character and a companion taken under control keep theirs.
    for (int i = 1; i < party.getSize(); ++i) {
        const auto &member = party.members()[i];
        if (!member.creature) {
            continue;
        }
        if (member.npc != kNpcPlayer && member.npc != party.controlledNpc()) {
            member.creature->clearAllActions(true, true);
        }
        loadPartyMember(member.creature, i, preserveSavedPlacement);
    }
    // Once placed, each of these companions catches up with the party's
    // experience, one restored from a saved game too.
    for (const auto &member : party.members()) {
        if (member.creature && party.isCompanion(member)) {
            party.catchUpExperience(member.npc, *member.creature);
        }
    }
    int formationIndex = party.getSize();
    for (int puppet : party.persistedState().puppetIds) {
        if (auto creature = party.getAvailablePuppet(puppet, true)) {
            if (spawnsAnew) {
                revive(*creature);
            }
            creature->clearAllActions(true, true);
            loadPartyMember(creature, formationIndex++, preserveSavedPlacement);
        }
    }
}

void Area::retirePartyAreaRuntime() {
    auto runtimeObjects = _game.party().runtimeObjects();
    for (const auto &object : runtimeObjects) {
        if (object && object->type() == ObjectType::Creature) {
            retireCreatureAreaRuntime(std::static_pointer_cast<Creature>(object));
        }
    }
}

void Area::repositionPartyMember(
    const std::shared_ptr<Creature> &member,
    int index) {

    bool loaded = std::find(_objects.begin(), _objects.end(), member) != _objects.end();
    if (index > 0) {
        auto leader = _game.party().getLeader();
        glm::vec3 position(leader->position());

        if (index < kPartyFollowSlots) {
            glm::quat rotation(glm::angleAxis(
                leader->getFacing(), glm::vec3(0.0f, 0.0f, 1.0f)));
            position += rotation * _game.party().formationOffset(index);
        }

        member->setPosition(computeSafeLocation(position, kPartyPlacementRadius, *member, false).value_or(position));
        member->setFacing(leader->getFacing());
    }

    landObject(*member);

    if (loaded) {
        determineObjectRoom(*member);
        return;
    }

    add(member);
}

void Area::placeControlledCreature(
    const std::shared_ptr<Creature> &creature,
    const glm::vec3 &position,
    float facing) {

    // An actor taking control from outside the area arrives where the one
    // giving up control stood, facing its way, and is announced to the area.
    creature->setPosition(position);
    creature->setFacing(facing);
    repositionPartyMember(creature, 0);
    signalEntered(*creature);
}

void Area::repositionParty(const glm::vec3 &position, float facing) {
    // This is a same-Area operation. It deliberately does not call
    // retireCreatureAreaRuntime: action/delay/effect and Area-lifetime state
    // remain authoritative while control or party composition changes.
    Party &party = _game.party();
    auto leader = party.getLeader();
    if (!leader) return;

    leader->setPosition(position);
    leader->setFacing(facing);
    repositionPartyMember(leader, 0);
    for (int i = 1; i < party.getSize(); ++i) {
        if (auto member = party.getMember(i)) {
            repositionPartyMember(member, i);
        }
    }
    int formationIndex = party.getSize();
    for (int puppet : party.persistedState().puppetIds) {
        if (auto creature = party.getAvailablePuppet(puppet, true)) {
            repositionPartyMember(creature, formationIndex++);
        }
    }
}

void Area::repositionParty() {
    auto leader = _game.party().getLeader();
    if (!leader) return;
    repositionParty(leader->position(), leader->getFacing());
}

bool Area::handle(const input::Event &event) {
    switch (event.type) {
    case input::EventType::KeyDown:
        return handleKeyDown(event.key);
    default:
        return false;
    }
}

bool Area::handleGamepadButtonDown(const input::GamepadButtonEvent &event) {
    return false;
}

bool Area::handleGamepadButtonUp(const input::GamepadButtonEvent &event) {
    return false;
}

bool Area::handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event) {
    return false;
}

bool Area::handleKeyDown(const input::KeyEvent &event) {
    return false;
}

void Area::update(float dt) {
    R_PROFILE_ZONE("Area::update");
    // Grass turned on for the first time in the area grows from here on.
    if (!_grassBuilt && _game.options().graphics.grass) {
        buildGrass();
    }
    doDestroyObjects();
    updatePartSounds();
    updateReleasedPresentation(dt);
    updateObjectSelection();

    if (_game.isPaused()) {
        return;
    }
    // A movie started by an object holds the objects after it until the
    // movie ends.
    auto held = [this]() { return static_cast<bool>(_game.movie()); };
    Object::update(dt);
    if (held()) {
        return;
    }
    updateWeather(dt);

    // A creature placed since the last update runs its creation script first,
    // even when a time stop holds it.
    runSpawnScripts();
    if (held()) {
        return;
    }
    // Creatures look around before they act.
    updatePerception(dt);
    // Updates can create objects and take them out, so each is found by its
    // place in the list, and held while it is updated. Objects held by a time
    // stop stand still.
    for (_nextObject = 0; _nextObject < _objects.size() && !held();) {
        const auto object = _objects[_nextObject++];
        if (!_game.isFrozenByTimeStop(*object)) {
            object->update(dt);
        }
    }
    if (held()) {
        return;
    }
    updateLeaderTriggerOccupancy();
}

void Area::updateHeartbeat() {
    updateStampedHeartbeat(_onHeartbeat);
}

void Area::runObjectActions() {
    // A movie started by an object holds the objects after it.
    auto held = [this]() { return static_cast<bool>(_game.movie()); };
    runActions();
    if (held()) {
        return;
    }
    runSpawnScripts();
    if (held()) {
        return;
    }
    // Perception goes on under a pause: creatures outside the party
    // still check the party, and new ones see what is around them.
    updatePerception(0.0f);
    // As in an update, actions can create objects and take them out. Objects
    // held by a time stop stand still.
    for (_nextObject = 0; _nextObject < _objects.size() && !held();) {
        const auto object = _objects[_nextObject++];
        if (!_game.isFrozenByTimeStop(*object)) {
            object->runActions();
        }
    }
}

bool Area::moveCreature(const std::shared_ptr<Creature> &creature, const glm::vec2 &dir, bool run, float dt,
                        float maxDistance, MoveFacing facing) {
    if (!creature || creature->isMovementRestricted()) {
        return false;
    }
    float speed = run ? creature->runSpeed() : creature->walkSpeed();
    return moveCreatureByDistance(creature, dir, std::min(speed * dt, maxDistance), facing);
}

bool Area::moveCreatureByDistance(const std::shared_ptr<Creature> &creature,
                                  const glm::vec2 &dir, float speedDt, MoveFacing facing) {
    R_PROFILE_ZONE("Area::moveCreatureByDistance");
    static glm::vec3 up {0.0f, 0.0f, 1.0f};
    static glm::vec3 zOffset {0.0f, 0.0f, 0.1f};

    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    Collision collision;

    // Test obstacle between origin and destination

    glm::vec3 origin(creature->position());
    origin.z += 0.1f;

    glm::vec3 dest(origin);
    dest.x += dir.x * speedDt;
    dest.y += dir.y * speedDt;

    bool obstructed = sceneGraph.testWalkExcluding(origin, dest, walkExcluded(*creature), collision);

    if (obstructed) {
        // Try moving along the surface
        glm::vec2 right(glm::normalize(glm::vec2(glm::cross(up, collision.normal))));
        glm::vec2 newDir(glm::normalize(right * glm::dot(dir, right)));

        dest = origin;
        dest.x += newDir.x * speedDt;
        dest.y += newDir.y * speedDt;

        if (sceneGraph.testWalkExcluding(origin, dest, walkExcluded(*creature), collision)) {
            return false;
        }
    }

    CreatureCollision creatureCollision;
    if (findCreatureCollision(*creature, origin, dest, creatureCollision)) {
        glm::vec2 movement(glm::vec2(dest) - glm::vec2(origin));
        glm::vec2 contact(glm::vec2(origin) + movement * creatureCollision.time);
        glm::vec2 remaining(movement * (1.0f - creatureCollision.time));

        float inward = glm::dot(remaining, creatureCollision.normal);
        if (inward < 0.0f) {
            remaining -= creatureCollision.normal * inward;
        }

        glm::vec3 slideOrigin(contact.x, contact.y, origin.z);
        dest = slideOrigin;

        if (glm::dot(remaining, remaining) > 0.0f) {
            glm::vec3 slideDest(slideOrigin.x + remaining.x, slideOrigin.y + remaining.y, slideOrigin.z);
            CreatureCollision slideCollision;
            if (!sceneGraph.testWalkExcluding(slideOrigin, slideDest, walkExcluded(*creature), collision) &&
                !findCreatureCollision(*creature, slideOrigin, slideDest, slideCollision, creatureCollision.creature)) {
                dest = slideDest;
            }
        }

        if (glm::distance2(glm::vec2(origin), glm::vec2(dest)) == 0.0f) {
            return false;
        }
    }

    return stepCreatureTo(creature, glm::vec3(glm::vec2(dest), creature->position().z), facing);
}

bool Area::stepCreatureTo(const std::shared_ptr<Creature> &creature, const glm::vec3 &point, MoveFacing facing) {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    const auto walkmesh = sceneGraph.findRoomWalkmesh(point);
    if (!walkmesh) {
        return false;
    }
    const auto face = sceneGraph.findRoomFace(*walkmesh, point, scene::RoomFaceProbe::Locating);
    // A creature never steps onto ground it cannot walk on.
    if (!_services.game.surfaces.isWalkable(face ? static_cast<int>(face->material) : 0)) {
        return false;
    }

    const glm::vec3 origin {creature->position()};
    const glm::vec3 dest {point.x, point.y, face ? face->height : kNoRoomFaceHeight};
    auto userRoom = dynamic_cast<Room *>(walkmesh->user());
    auto prevRoom = creature->room();

    creature->setRoom(userRoom);
    creature->setPosition(dest);
    // A step turns the creature along the way it actually went, unless
    // asked to keep its facing.
    const glm::vec2 step {glm::vec2(dest) - glm::vec2(origin)};
    if (facing == MoveFacing::Turn && step != glm::vec2(0.0f)) {
        creature->turnAlongStep(step);
    }

    if (creature == _game.party().getLeader()) {
        _game.party().recordLeaderStep(*this, creature->position(), creature->getFacing());
        onPartyLeaderMoved(userRoom != prevRoom);
    }

    checkTriggersIntersection(creature, true, origin);
    updateSubAreaOccupancy(creature, true, origin);

    return true;
}

bool Area::findCreatureCollision(
    const Creature &creature,
    const glm::vec3 &origin,
    const glm::vec3 &destination,
    CreatureCollision &outCollision,
    std::optional<std::reference_wrapper<const Creature>> ignoredCreature) const {
    bool found = false;
    outCollision.time = 1.0f;
    if (creature.isPassable()) {
        return false;
    }
    // Where floors lie over others, a creature counts only across the heights
    // the mover spans along the step.
    const bool stacked = hasStackedFloors();
    const float low = std::min(origin.z, destination.z);
    const float high = std::max(origin.z, destination.z) + standingHeight(creature);

    for (const auto &object : _objectsByType.at(ObjectType::Creature)) {
        const auto &other = static_cast<const Creature &>(*object);
        if (&other == &creature || (ignoredCreature && &other == &ignoredCreature->get()) ||
            other.isPassable() || other.isDead() || other.isTemporarilyDead() ||
            (stacked && clearsHeights(other, low, high))) {
            continue;
        }

        float radius = creature.creaturePersonalSpace() + other.creaturePersonalSpace() + kCreatureCollisionEpsilon;
        float time;
        glm::vec2 normal;
        if (sweepCircle(glm::vec2(origin), glm::vec2(destination), glm::vec2(other.position()), radius, time, normal) &&
            (!found || time < outCollision.time)) {
            found = true;
            outCollision.creature = other;
            outCollision.time = time;
            outCollision.normal = normal;
        }
    }

    return found;
}

// The line of sight runs from the subject's eye to the height the object is
// looked at. The walls and floors of every room stop it, whatever their
// material, and so does the posed model of every closed door but the one
// looked at. Open doors, placeables and creatures do not.
bool Area::isObjectSeen(const Creature &subject, const Object &object) const {
    const auto *creature = dyn_cast<Creature>(&object);
    if (creature && creature->isInvisibleTo(subject)) {
        return false;
    }

    glm::vec3 origin(subject.position());
    origin.z += Object::kEyeHeight;

    glm::vec3 dest(object.position());
    dest.z += object.canSeeHeight();

    const float length = glm::distance(origin, dest);
    const glm::vec3 dir {(dest - origin) / length};

    for (const auto &room : _rooms) {
        const auto &walkmesh = room.second->walkmesh();
        if (walkmesh && !walkmesh->walkmesh().raycast(kEverySurface, origin, dir, length, /*ignoreBackface=*/false).fail) {
            return false;
        }
    }
    for (const auto &candidate : _objectsByType.at(ObjectType::Door)) {
        const auto &door = static_cast<const Door &>(*candidate);
        auto model = std::dynamic_pointer_cast<ModelSceneNode>(door.sceneNode());
        if (candidate.get() == &object || door.state() != DoorState::Closed || !model) {
            continue;
        }
        if (model->intersectSegment(origin, dest)) {
            return false;
        }
    }

    return true;
}

void Area::runSpawnScripts() {
    R_PROFILE_ZONE("Area::runSpawnScripts");
    // Creation scripts can create creatures, so iterate with indices. A movie
    // started by one holds the rest until it ends.
    auto &creatures = _objectsByType[ObjectType::Creature];
    for (size_t i = 0; i < creatures.size() && !_game.movie(); ++i) {
        auto creature = std::static_pointer_cast<Creature>(creatures[i]);
        creature->runSpawnScript();
    }
}

// The event carries whether a saved game was being loaded when it was made.
void Area::signalEntered(Creature &creature) {
    static constexpr int kEnteredEvent = static_cast<int>(SavedSignalEventType::Entered);
    _game.queueScriptEvent(*this, creature,
                           Event(kEnteredEvent, {static_cast<int32_t>(_game.isLoadingFromSaveGame())}, {}, {}, {}));
}

void Area::receiveEnteredSignal(const std::shared_ptr<Object> &entering, bool loadFromSaveGame) {
    _lastEnteredId = entering ? entering->id() : script::kObjectInvalid;
    if (_onEnter.empty()) {
        return;
    }

    struct LoadFromSaveScope {
        Game &game;
        bool live;
        ~LoadFromSaveScope() { game.setLoadingFromSaveGame(live); }
    } scope {_game, _game.isLoadingFromSaveGame()};
    _game.setLoadingFromSaveGame(loadFromSaveGame);
    _game.scriptRunner().run(_onEnter, _id);
}

void Area::signalExited(Creature &creature) {
    static constexpr int kExitedEvent = static_cast<int>(SavedSignalEventType::Exited);
    _game.queueScriptEvent(*this, creature, Event(kExitedEvent, {}, {}, {}, {}));
}

void Area::receiveExitedSignal(const std::shared_ptr<Object> &exiting) {
    _lastLeftId = exiting ? exiting->id() : script::kObjectInvalid;
    if (_onExit.empty()) {
        return;
    }
    _game.scriptRunner().run(_onExit, _id);
}

void Area::runOnExitScript() {
    auto player = _game.party().player();
    if (!player)
        return;

    _lastLeftId = player->id();
    if (_onExit.empty())
        return;

    _game.scriptRunner().run(_onExit, _id);
}

void Area::destroyObject(const Object &object) {
    _objectsToDestroy.insert(object.id());
}

glm::vec3 Area::getSelectableScreenCoords(const std::shared_ptr<Object> &object, const glm::mat4 &projection, const glm::mat4 &view) const {
    static glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);

    glm::vec3 position(object->getSelectablePosition());

    return glm::project(position, view, projection, viewport);
}

void Area::update3rdPersonCameraFacing() {
    auto partyLeader = _game.party().getLeader();
    if (!partyLeader || !_thirdPersonCamera) {
        return;
    }
    _thirdPersonCamera->setFacing(partyLeader->getFacing());
}

void Area::startDialog(const std::shared_ptr<Object> &object, const std::string &resRef) {
    std::string finalResRef(resRef);
    if (resRef.empty()) {
        finalResRef = object->conversation();
    }
    if (finalResRef.empty()) {
        return;
    }
    _game.startDialog(object, finalResRef, {}, _game.party().player());
}

void Area::onPartyLeaderMoved(bool roomChanged) {
    auto partyLeader = _game.party().getLeader();
    if (!partyLeader) {
        return;
    }
    if (roomChanged) {
        updateRoomVisibility();
    }
    update3rdPersonCameraTarget();
}

void Area::updateRoomVisibility() {
    R_PROFILE_ZONE("Area::updateRoomVisibility");
    if (_visibilityGraph) {
        if (auto position = roomViewPosition()) {
            auto walkmesh = _services.scene.graphs.get(_sceneName).findRoomWalkmesh(*position);
            if (auto room = walkmesh ? dynamic_cast<Room *>(walkmesh->user()) : nullptr) {
                _shownRoom = room;
            }
        }
    }
    _cullingRooms = _visibilityGraph && _shownRoom;
    for (auto &room : _rooms) {
        bool visible = !_cullingRooms || room.second.get() == _shownRoom;
        if (!visible) {
            auto seen = _visibility.equal_range(_shownRoom->name());
            visible = std::any_of(seen.first, seen.second, [&room](const auto &pair) { return pair.second == room.first; });
        }
        room.second->setVisible(visible);
    }
}

std::optional<glm::vec3> Area::roomViewPosition() const {
    auto leader = _game.party().getLeader();
    if (!leader) {
        return std::nullopt;
    }
    // A conversation whose camera has taken the view looks from whichever
    // camera shows the scene.
    if (_game.conversationHasTakenView()) {
        if (auto camera = _game.getActiveCamera()) {
            return glm::vec3(camera->sceneNode()->absoluteTransform()[3]);
        }
    }
    // The leader waits where it was while a minigame runs.
    if (auto player = _game.miniGamePlayerPosition()) {
        return player;
    }
    return leader->position();
}

bool Area::isModelInShownRoom(const ModelSceneNode &model) const {
    if (!_cullingRooms || (model.model().subclassification() & MdlSubclassification::inEveryRoom) != 0) {
        return true;
    }
    // A model placed at the world origin for a clip authored there is drawn
    // whatever the room.
    if (auto object = dynamic_cast<const Object *>(model.user()); object && object->isStuntMode()) {
        return true;
    }
    const glm::mat4 &transform = model.absoluteTransform();
    const glm::vec3 centre {(model.model().classification() & MdlClassification::character) != 0
                                ? glm::vec3(transform[3])
                                : glm::vec3(transform * glm::vec4(model.model().meshBox().centre(), 1.0f))};
    return isPointInShownRoom(centre);
}

bool Area::isPointInShownRoom(const glm::vec3 &point) const {
    if (!_cullingRooms) {
        return true;
    }
    bool held = false;
    for (const auto &room : _rooms) {
        if (!room.second->boxHolds(glm::vec2(point))) {
            continue;
        }
        if (room.second->isVisible()) {
            return true;
        }
        held = true;
    }
    return !held;
}

void Area::update3rdPersonCameraTarget() {
    auto partyLeader = _game.party().getLeader();
    if (!partyLeader || !_thirdPersonCamera) {
        return;
    }
    // The combat camera hangs over the leader at the camera hook's height and
    // checks its view from the leader's head height.
    if (_thirdPersonCamera->isCombat()) {
        const glm::vec3 position {partyLeader->position()};
        _thirdPersonCamera->setCombatAnchor(
            position + glm::vec3(0.0f, 0.0f, partyLeader->cameraHookHeight()),
            position + glm::vec3(0.0f, 0.0f, partyLeader->headHeight()));
        return;
    }
    auto model = std::static_pointer_cast<ModelSceneNode>(partyLeader->sceneNode());
    if (!model) {
        return;
    }
    if (auto cameraHook = model->findHook("camerahook")) {
        _thirdPersonCamera->setTargetPosition(cameraHook.origin());
    } else {
        _thirdPersonCamera->setTargetPosition(model->getWorldCenterOfAABB());
    }
}

void Area::checkTriggersIntersection(const std::shared_ptr<Object> &triggerrer, bool fireTransitions, std::optional<glm::vec3> from) {
    R_PROFILE_ZONE("Area::checkTriggersIntersection");
    // An area transition is entered only by a creature moving into it. Every
    // creature that does is announced to it; only one that moves the party
    // between modules sets it off.
    const auto enter = [&](Trigger &trigger) {
        const bool transition = trigger.isAreaTransition();
        if (transition && !fireTransitions) {
            // Leave module-transition triggers to movement-based firing so a
            // creature placed inside one is not immediately warped out.
            return false;
        }
        debug(LogChannel::Game, "trigger: onenter tag=%s script=%s entering=%s",
              trigger.tag(),
              (trigger.getOnEnter().empty() ? std::string("<none>") : trigger.getOnEnter()),
              triggerrer->tag());
        trigger.addTenant(triggerrer);
        trigger.markDebugEntered();
        if (transition) {
            trigger.receiveEntered(triggerrer);
        }
        return true;
    };
    // Entering scripts may add triggers (a spawned mine), which are left out;
    // triggers are destroyed only between updates.
    const ObjectList &triggers = _objectsByType[ObjectType::Trigger];
    const size_t count = triggers.size();
    for (size_t i = 0; i < count; ++i) {
        auto trigger = std::static_pointer_cast<Trigger>(triggers[i]);
        const bool inside = trigger->isIn(triggerrer->position());
        trigger->markDebugTested(inside);
        const bool tenant = trigger->isTenant(triggerrer);
        if (inside && !tenant) {
            enter(*trigger);
            continue;
        }
        // A tenant that has stepped out leaves as the trigger updates. A step
        // that crosses the edge and ends on the side it began on passes
        // through: one inside leaves and enters again, one outside enters and
        // leaves.
        if (inside != tenant || !from || !trigger->crosses(*from, triggerrer->position())) {
            continue;
        }
        if (inside) {
            trigger->removeTenant(triggerrer.get(), true);
            enter(*trigger);
        } else if (enter(*trigger)) {
            trigger->removeTenant(triggerrer.get(), true);
        }
    }
}

void Area::updateLeaderTriggerOccupancy() {
    auto leader = _game.party().getLeader();
    if (!leader) {
        return;
    }
    // Fire occupancy-based OnEnter for script triggers (transitions excluded),
    // so authored module-entry/cutscene triggers run even when the leader is
    // placed inside them rather than walking across the boundary.
    checkTriggersIntersection(leader, /*fireTransitions=*/false);
}

Camera *Area::getCamera(CameraType type) {
    switch (type) {
    case CameraType::FirstPerson:
        return _firstPersonCamera.get();
    case CameraType::ThirdPerson:
        return _thirdPersonCamera.get();
    case CameraType::Static:
        return _staticCamera;
    case CameraType::Animated:
        return _animatedCamera.get();
    case CameraType::Dialog:
        return _dialogCamera.get();
    default:
        throw std::invalid_argument("Invalid camera type: " + std::to_string(static_cast<int>(type)));
    }
}

void Area::setStaticCamera(int cameraId) {
    for (auto &object : _objectsByType[ObjectType::Camera]) {
        auto camera = static_cast<Camera *>(object.get());
        if (camera->cameraId() == cameraId) {
            _staticCamera = static_cast<StaticCamera *>(camera);
            break;
        }
    }
}

void Area::setThirdPersonCombat(bool combat) {
    if (!_thirdPersonCamera || _thirdPersonCamera->isCombat() == combat) {
        return;
    }
    _thirdPersonCamera->setStyle(combat ? _camStyleCombat : _camStyleDefault);
    _thirdPersonCamera->setCombat(combat);
    update3rdPersonCameraTarget();
}

void Area::setStealthXPEnabled(int value) {
    _stealthXPEnabled = value;
}

void Area::setMaxStealthXP(uint32_t value) {
    _currentStealthXP = std::min(_currentStealthXP, value);
    _maxStealthXP = value;
}

void Area::setCurrentStealthXP(uint32_t value) {
    _currentStealthXP = std::min(value, _maxStealthXP);
}

void Area::setStealthXPDecrement(uint32_t value) {
    _stealthXPDecrement = value;
}

void Area::loseStealthXP() {
    setCurrentStealthXP(_currentStealthXP < _stealthXPDecrement ? 0 : _currentStealthXP - _stealthXPDecrement);
}

void Area::awardStealthXP() {
    if (!isStealthXPEnabled() || _currentStealthXP == 0) {
        return;
    }
    const int paid = _game.party().awardXP(static_cast<int>(_currentStealthXP), XPSource::Stealth);
    _game.submitStatusSummary(StatusSummaryCategory::StealthXP, paid);
    setCurrentStealthXP(0);
    setStealthXPEnabled(0);
}

void Area::setUnescapable(int value) {
    _unescapable = value;
}

// The area owns its music and ambient sound settings. The player is told of
// each change and follows it while it plays this area.

void Area::playMusic(bool play) {
    _ambientAudio.musicPlaying = play;
    _game.areaMusic().playMusic(*this, play);
}

// Any delay is kept and saved, zero or less included; the player ignores a
// delay of zero or less.
void Area::setMusicDelay(int delay) {
    if (_ambientAudio.musicDelay == delay) {
        return;
    }
    _ambientAudio.musicDelay = delay;
    _game.areaMusic().musicDelayChanged(*this);
}

// Setting the day track restarts it even when it is unchanged.
void Area::setMusicDayTrack(int track, bool playsThroughMovies) {
    const int previous = _ambientAudio.musicDay;
    _ambientAudio.musicDay = track;
    _game.areaMusic().musicDayTrackChanged(*this, previous, playsThroughMovies);
}

void Area::setMusicNightTrack(int track, bool playsThroughMovies) {
    const int previous = _ambientAudio.musicNight;
    if (previous == track) {
        return;
    }
    _ambientAudio.musicNight = track;
    _game.areaMusic().musicNightTrackChanged(*this, previous, playsThroughMovies);
}

void Area::playBattleMusic(bool play) {
    if (_ambientAudio.battleMusicPlaying == play) {
        return;
    }
    _ambientAudio.battleMusicPlaying = play;
    _game.areaMusic().playBattleMusic(*this, play);
}

void Area::setBattleMusicTrack(int track) {
    const int previous = _ambientAudio.musicBattle;
    if (previous == track) {
        return;
    }
    _ambientAudio.musicBattle = track;
    _game.areaMusic().battleMusicTrackChanged(*this, previous);
}

void Area::playAmbientSound(bool play) {
    _ambientAudio.ambientSoundPlaying = play;
    _game.areaMusic().playAmbientSound(*this, play);
}

void Area::setAmbientSoundDayTrack(int track) {
    if (_ambientAudio.ambientSoundDay == track) {
        return;
    }
    _ambientAudio.ambientSoundDay = track;
    _game.areaMusic().ambientDayTrackChanged(*this);
}

void Area::setAmbientSoundNightTrack(int track) {
    if (_ambientAudio.ambientSoundNight == track) {
        return;
    }
    _ambientAudio.ambientSoundNight = track;
    _game.areaMusic().ambientNightTrackChanged(*this);
}

// Volumes outside 0..100 are ignored.
static bool isAmbientVolume(int volume) {
    static constexpr int kMaxAmbientVolume = 100;
    return volume >= 0 && volume <= kMaxAmbientVolume;
}

void Area::setAmbientSoundDayVolume(int volume) {
    if (!isAmbientVolume(volume) || _ambientAudio.ambientSoundDayVolume == volume) {
        return;
    }
    _ambientAudio.ambientSoundDayVolume = volume;
    _game.areaMusic().ambientDayVolumeChanged(*this);
}

void Area::setAmbientSoundNightVolume(int volume) {
    if (!isAmbientVolume(volume)) {
        return;
    }
    _ambientAudio.ambientSoundNightVolume = volume;
    _game.areaMusic().ambientNightVolumeChanged(*this);
}

std::shared_ptr<Object> Area::createObject(ObjectType type, const std::string &blueprintResRef, const std::shared_ptr<Location> &location, bool appear) {
    std::shared_ptr<Object> object;
    switch (type) {
    case ObjectType::Item: {
        std::shared_ptr<Item> item =
            _game.newItemFromBlueprint(blueprintResRef);
        object = std::move(item);
        break;
    }
    case ObjectType::Creature:
        // A creature without a template is not created.
        object = _game.newCreatureFromBlueprint(blueprintResRef);
        break;
    case ObjectType::Placeable: {
        std::shared_ptr<Placeable> placeable =
            _game.newPlaceableFromBlueprint(blueprintResRef);
        object = std::move(placeable);
        break;
    }
    case ObjectType::Waypoint:
        object = _game.newWaypointFromBlueprint(blueprintResRef);
        break;
    case ObjectType::Store:
        object = _game.newStoreFromBlueprint(blueprintResRef);
        break;
    default:
        warn("Unsupported object type: " + std::to_string(static_cast<int>(type)), LogChannel::ScriptActions);
        break;
    }
    if (!object) {
        return nullptr;
    }

    if (location) {
        object->setPosition(location->position());
        object->setFacing(objectFacingFromScript(location->facing()));
        if (auto *creature = dyn_cast<Creature>(object.get())) {
            creature->setPosition(placedCreaturePosition(location->position(), *creature));
            landObject(*creature);
        }
    }

    add(object);

    auto creature = std::dynamic_pointer_cast<Creature>(object);
    if (creature) {
        noteArrival(creature);
    }
    // An appearing creature starts with the appear action, which the actions
    // of its creation script, run later, wait behind.
    if (creature && appear) {
        creature->clearAllActions(true);
        if (creature->isCommandable()) {
            creature->addAction(_game.newAction<AppearAction>());
        }
    }

    return object;
}

bool Area::isHostileUnderPointer(const Object &object, const Creature &leader) const {
    switch (object.type()) {
    case ObjectType::Creature:
        return _game.module()->isHostileToPartyLeader(static_cast<const Creature &>(object));
    case ObjectType::Placeable:
        return static_cast<const Placeable &>(object).isHostileAppearance();
    case ObjectType::Trigger:
        return static_cast<const Trigger &>(object).isTrapHostileTo(leader);
    default:
        return false;
    }
}

void Area::updateObjectSelection() {
    auto camera = _game.getActiveCamera();
    if (!camera) {
        return;
    }
    if (_hilightedObject) {
        // Turning the camera with the mouse drops the object under the
        // pointer. Otherwise it stays lit while it stands, on the ground
        // plane, on the leader's side of the camera and within its target
        // range of the leader (Game::targetRange), hostile meaning a hostile
        // creature, a placeable of a hostile appearance or a mine hostile to
        // the leader; past that the pointer still picks it, unlit.
        const auto leader = _game.party().getLeader();
        if (camera->isMouseLookMode() || !_hilightedObject->isSelectable() || !leader) {
            _hilightedObject.reset();
        } else {
            const glm::vec3 cameraPos {camera->sceneNode()->origin()};
            const glm::vec2 toLeader {leader->position() - cameraPos};
            const glm::vec2 toObject {_hilightedObject->position() - cameraPos};
            const glm::vec2 fromLeader {_hilightedObject->position() - leader->position()};
            const float range = _game.targetRange(isHostileUnderPointer(*_hilightedObject, *leader));
            if (glm::dot(toObject, toLeader) < 0.0f || glm::dot(fromLeader, fromLeader) > range * range) {
                _hilightedObject.reset();
            }
        }
    }
    // The selected object mirrors the leader's target, which the game keeps valid.
}

void Area::hilightObject(std::shared_ptr<Object> object) {
    _hilightedObject = std::move(object);
}

void Area::selectObject(std::shared_ptr<Object> object, bool force) {
    _selectedObject = std::move(object);
    _forceSelection = force;
}

std::optional<std::reference_wrapper<const Object>> Area::getNearestObject(const Object &target, int nth, const std::function<bool(const Object &)> &matches) const {
    if (!isObjectResident(target)) {
        return std::nullopt;
    }
    return findNearestObject(target.position(), target, nth, matches);
}

std::optional<std::reference_wrapper<const Object>> Area::getNearestObjectToLocation(const glm::vec3 &position, int nth, const std::function<bool(const Object &)> &matches) const {
    return findNearestObject(position, std::nullopt, nth, matches);
}

// Matches rank by distance. Those equally near rank in the order of a walk
// outwards through the x-ordered list: one step east, one west, two west, two
// east, three east, three west, and so on.
std::optional<std::reference_wrapper<const Object>> Area::findNearestObject(const glm::vec3 &origin,
                                                                            std::optional<std::reference_wrapper<const Object>> searching, int nth,
                                                                            const std::function<bool(const Object &)> &matches) const {
    // The walk starts from the searching object, or else from the first object
    // at or beyond the origin.
    const auto base = searching
                          ? std::find(_objectsByX.begin(), _objectsByX.end(), &searching->get())
                          : std::lower_bound(_objectsByX.begin(), _objectsByX.end(), origin.x,
                                             [](const Object *entry, float x) { return entry->position().x < x; });
    std::vector<std::pair<std::reference_wrapper<const Object>, float>> candidates;
    const auto count = static_cast<std::ptrdiff_t>(_objectsByX.size());
    const auto start = static_cast<std::ptrdiff_t>(base - _objectsByX.begin());
    auto visit = [&](std::ptrdiff_t index) {
        if (index < 0 || index >= count) {
            return;
        }
        const Object &object = *_objectsByX[index];
        if (!matches(object)) {
            return;
        }
        candidates.emplace_back(object, object.getSquareDistanceTo(origin));
    };
    if (!searching) {
        visit(start);
    }
    for (std::ptrdiff_t step = 1; step <= count; ++step) {
        const std::ptrdiff_t first = step % 2 ? step : -step;
        visit(start + first);
        visit(start - first);
    }

    std::stable_sort(candidates.begin(), candidates.end(), [](auto &left, auto &right) {
        return left.second < right.second;
    });

    // A script asking for an nth object past the matches gets none.
    if (nth < 0 || nth >= static_cast<int>(candidates.size())) {
        return std::nullopt;
    }
    return candidates[nth].first;
}

std::shared_ptr<Creature> Area::getNearestCreature(const std::shared_ptr<Object> &target, const SearchCriteriaList &criterias, int nth) {
    // The search runs around an object standing in the area, which is never
    // one of its results.
    if (!isObjectResident(*target)) {
        return nullptr;
    }
    return findNearestCreature(target->position(), *target, criterias, nth);
}

std::shared_ptr<Creature> Area::getNearestCreatureToLocation(const Location &location, const SearchCriteriaList &criterias, int nth) {
    return findNearestCreature(location.position(), std::nullopt, criterias, nth);
}

std::shared_ptr<Creature> Area::findNearestCreature(const glm::vec3 &origin,
                                                    std::optional<std::reference_wrapper<const Object>> searching,
                                                    const SearchCriteriaList &criterias, int nth) {
    std::vector<std::pair<std::shared_ptr<Creature>, float>> candidates;

    for (auto &object : getObjectsByType(ObjectType::Creature)) {
        if (searching && object.get() == &searching->get()) {
            continue;
        }
        auto creature = std::static_pointer_cast<Creature>(object);
        // The dead, and party members down at no vitality, are never found.
        if (creature->isDead() || creature->isTemporarilyDead()) {
            continue;
        }
        if (!matchesCriterias(*creature, criterias, searching)) {
            continue;
        }
        float distance2 = creature->getSquareDistanceTo(origin);
        candidates.push_back(std::make_pair(std::move(creature), distance2));
    }

    std::stable_sort(candidates.begin(), candidates.end(), [](auto &left, auto &right) {
        return left.second < right.second;
    });

    return nth >= 0 && nth < static_cast<int>(candidates.size()) ? candidates[nth].first : nullptr;
}

// The reputation criterion asks how the candidate regards the object the
// search is centred on. A reputation type outside the three leaves the
// running result as it is.
static bool matchesReputation(const Creature &candidate, const Object &searching,
                              int reputation, bool matched, const Game &game) {
    // A friend stands at 90 or more, an enemy at 10 or less.
    static constexpr int kFriendStanding = 90;
    static constexpr int kEnemyStanding = 10;
    switch (static_cast<ReputationType>(reputation)) {
    case ReputationType::Friend:
        return getObjectReputation(candidate, searching, game) >= kFriendStanding;
    case ReputationType::Enemy:
        return getObjectReputation(candidate, searching, game) <= kEnemyStanding;
    case ReputationType::Neutral: {
        const int standing = getObjectReputation(candidate, searching, game);
        return standing > kEnemyStanding && standing < kFriendStanding;
    }
    }
    return matched;
}

// A perception type outside the eight asks for nothing.
static bool matchesPerception(const Creature &candidate, const Creature &searching, int perception) {
    bool seen = searching.perception().sees(candidate.id());
    bool heard = searching.perception().hears(candidate.id());

    switch (static_cast<PerceptionType>(perception)) {
    case PerceptionType::SeenAndHeard:
        return seen && heard;
    case PerceptionType::NotSeenAndNotHeard:
        return !seen && !heard;
    case PerceptionType::HeardAndNotSeen:
        return heard && !seen;
    case PerceptionType::SeenAndNotHeard:
        return seen && !heard;
    case PerceptionType::NotHeard:
        return !heard;
    case PerceptionType::Heard:
        return heard;
    case PerceptionType::NotSeen:
        return !seen;
    case PerceptionType::Seen:
        return seen;
    }
    return true;
}

// Racial type "all" matches every creature and "invalid" matches none.
static bool matchesRace(const Creature &candidate, int race) {
    if (race == static_cast<int>(RacialType::All)) {
        return true;
    }
    if (race == static_cast<int>(RacialType::Invalid)) {
        return false;
    }
    return static_cast<int>(candidate.racialType()) == race;
}

// A creature without a class answers to the invalid class.
static bool matchesClass(const Creature &candidate, int clazz) {
    const auto &classLevels = candidate.attributes().classLevels();
    if (classLevels.empty()) {
        return clazz == static_cast<int>(ClassType::Invalid);
    }
    return std::any_of(classLevels.begin(), classLevels.end(), [clazz](const auto &classLevel) {
        return static_cast<int>(classLevel.first->type()) == clazz;
    });
}

// Criteria are tested in order against a running result that starts false,
// and the first that fails rejects the creature. A criterion whose type or
// value is -1 is skipped. Every creature asked about is alive, as the dead are
// never found; asking for the dead leaves the running result as it is.
// Reputation needs an object the search is centred on; perception without a
// searching creature leaves the running result as it is.
bool Area::matchesCriterias(const Creature &creature, const SearchCriteriaList &criterias,
                            std::optional<std::reference_wrapper<const Object>> searching) const {
    std::optional<std::reference_wrapper<const Creature>> searchingCreature;
    if (searching) {
        searchingCreature = Creature::asCreature(searching->get());
    }
    bool matched = false;

    for (const auto &[type, value] : criterias) {
        if (type == CreatureType::Invalid || value == -1) {
            continue;
        }
        switch (type) {
        case CreatureType::RacialType:
            matched = matchesRace(creature, value);
            break;
        case CreatureType::PlayerChar:
            matched = static_cast<int>(creature.isPC()) == value;
            break;
        case CreatureType::Class:
            matched = matchesClass(creature, value);
            break;
        case CreatureType::Reputation:
            matched = searching && matchesReputation(creature, searching->get(), value, matched, _game);
            break;
        case CreatureType::IsAlive:
            matched = matched || value != 0;
            break;
        case CreatureType::HasSpellEffect:
            matched = creature.hasSpellEffect(value);
            break;
        case CreatureType::DoesNotHaveSpellEffect:
            matched = !creature.hasSpellEffect(value);
            break;
        case CreatureType::Perception:
            if (searchingCreature) {
                matched = matchesPerception(creature, searchingCreature->get(), value);
            }
            break;
        default:
            matched = false;
            break;
        }
        if (!matched) {
            return false;
        }
    }

    return matched;
}

void Area::updatePerception(float dt) {
    R_PROFILE_ZONE("Area::updatePerception");
    updatePerceptionPasses(dt, false);
}

// Each creature perceives on its own schedule. A creature outside the party
// checks the party every update; the controlled creature looks around every
// 0.2 s and everyone else every 4 s. A creature's first update does both,
// unless the creature waits a full interval for its first look around.
//
// No script runs during a pass, as notices wait for its end, and creatures are
// destroyed only between updates, so the creature list holds still.
void Area::updatePerceptionPasses(float dt, bool all) {
    auto leader = _game.party().getLeader();
    const ObjectList &creatures = getObjectsByType(ObjectType::Creature);
    _perceptionPassActive = true;
    for (size_t i = 0; i < creatures.size(); ++i) {
        const auto observer = std::static_pointer_cast<Creature>(creatures[i]);
        if (!observer->isRuntimeLive() || !isObjectResident(*observer)) {
            continue;
        }
        const bool controlled = observer == leader;
        if (!controlled && observer->isDead()) {
            continue;
        }
        // A creature held by a time stop does not look around.
        if (!all && _game.isFrozenByTimeStop(*observer)) {
            continue;
        }
        const bool inParty = _game.party().isMember(*observer);
        const bool started = observer->perceptionStarted();
        observer->setPerceptionPassTime(observer->perceptionPassTime() + dt);
        // A priority-0 creature waits longer for a timed pass.
        const float interval = (controlled ? kLeaderPerceptionPass : kPerceptionPass) + observer->perceptionDelay();
        const bool due = observer->perceptionPassTime() >= interval;
        const bool fullPass = all || (!started && !observer->firstLookWaits()) || due;
        if (fullPass) {
            // The time past a due pass counts towards the next.
            observer->setPerceptionPassTime(due ? std::fmod(observer->perceptionPassTime(), interval) : 0.0f);
            if (started && !all) {
                observer->drawPerceptionDelay();
            }
        }
        observer->setPerceptionStarted();
        updatePerceptionPass(observer, !started || !inParty, fullPass);
    }
    _perceptionPassActive = false;
    dispatchPerceptionNotices();
    updatePresence();
}

void Area::updatePerceptionPass(const std::shared_ptr<Creature> &observer, bool partyTargets, bool fullPass) {
    auto &party = _game.party();
    observer->resolvePerceptionRanges();
    const bool inParty = party.isMember(*observer);
    const float range = std::max(observer->spotRange(), observer->listenRange());
    // In TSL a creature that is always updated counts as in range: anywhere
    // for the party check, and within the range across for the full pass.
    auto inRange = [&](const Creature &target, bool anywhere) {
        const glm::vec3 offset {target.position() - observer->position()};
        if (glm::dot(offset, offset) <= range * range) {
            return true;
        }
        if (!_game.isTSL() || !target.forceAlwaysUpdate()) {
            return false;
        }
        return anywhere || std::abs(offset.x) <= range;
    };
    if (partyTargets) {
        for (const auto &member : party.members()) {
            const auto &target = member.creature;
            if (!target || target == observer) {
                continue;
            }
            if (observer->perception().has(target->id()) || inRange(*target, true)) {
                updatePerceptionPair(observer, target);
            }
        }
    }
    if (!fullPass) {
        return;
    }

    // Those already perceived, the most recently perceived first, then any
    // others in range, in X order. Outside the party, party members are left
    // to the party check.
    const auto &order = observer->perception().order;
    std::vector<uint32_t> known = std::move(_perceivedIds);
    known.assign(order.rbegin(), order.rend());
    for (uint32_t id : known) {
        auto target = _game.getObjectById<Creature>(id);
        if (!target || !target->isRuntimeLive()) {
            observer->forgetPerceived(id);
            continue;
        }
        if (!inParty && party.isMember(*target)) {
            continue;
        }
        updatePerceptionPair(observer, target);
    }
    _perceivedIds = std::move(known);
    const float x = observer->position().x;
    forEachObjectInXRange(x - range, x + range, [&](const Object &object) {
        if (object.type() != ObjectType::Creature || &object == observer.get() || observer->perception().has(object.id())) {
            return;
        }
        auto target = _game.getObjectById<Creature>(object.id());
        if (!inParty && party.isMember(*target)) {
            return;
        }
        if (inRange(*target, false)) {
            updatePerceptionPair(observer, target);
        }
    });
}

// The notices wait for the next perception update.
void Area::perceiveNow(const std::shared_ptr<Creature> &observer) {
    if (!observer || !isObjectResident(*observer)) {
        return;
    }
    const bool active = _perceptionPassActive;
    _perceptionPassActive = true;
    updatePerceptionPass(observer, false, true);
    _perceptionPassActive = active;
    updatePresence();
}

void Area::refreshPerceptionFor(Creature &changed) {
    ObjectList &creatures = getObjectsByType(ObjectType::Creature);
    auto changedIt = std::find_if(
        creatures.begin(),
        creatures.end(),
        [&changed](const std::shared_ptr<Object> &object) {
            return object.get() == &changed;
        });
    if (changedIt == creatures.end()) {
        return;
    }

    auto changedCreature = std::static_pointer_cast<Creature>(*changedIt);
    std::vector<std::shared_ptr<Creature>> others;
    for (const auto &object : creatures) {
        if (object.get() != &changed) {
            others.push_back(std::static_pointer_cast<Creature>(object));
        }
    }
    const bool active = _perceptionPassActive;
    _perceptionPassActive = true;
    for (const auto &other : others) {
        updatePerceptionPair(other, changedCreature);
        updatePerceptionPair(changedCreature, other);
    }
    _perceptionPassActive = active;
    // Inside a perception pass the notices wait for its end.
    if (!active) {
        dispatchPerceptionNotices();
    }
    updatePresence();
}

bool Area::isEyeLineClear(const glm::vec3 &from, const glm::vec3 &to,
                          std::optional<std::reference_wrapper<const Object>> observer,
                          std::optional<std::reference_wrapper<const Object>> target,
                          bool pastSeeThroughDoor) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    // Whether the line met the observer or the target.
    auto isObserverOrTarget = [&](const scene::IUser *user) {
        return (target && user == &target->get()) || (observer && user == &observer->get());
    };
    Collision collision;
    if (!sceneGraph.testLineOfSight(from, to, collision)) {
        return true;
    }
    if (isObserverOrTarget(collision.user) || glm::distance2(from, to) < glm::distance2(from, collision.intersection)) {
        return true;
    }
    const auto *door = dynamic_cast<const Door *>(collision.user);
    if (!pastSeeThroughDoor || !door || door->blocksSight()) {
        return false;
    }
    // The line goes on from beyond the door, which it passes over; anything
    // else it then meets but the observer or the target blocks it.
    static constexpr float kPastStep = 0.01f;
    const glm::vec3 direction {glm::normalize(to - from)};
    glm::vec3 origin {collision.intersection};
    while (true) {
        origin += direction * kPastStep;
        if (glm::dot(to - origin, direction) <= 0.0f || !sceneGraph.testLineOfSight(origin, to, collision)) {
            return true;
        }
        if (collision.user == door) {
            origin = collision.intersection;
            continue;
        }
        return isObserverOrTarget(collision.user);
    }
}

// Sound is cast both ways between the eyes. A door or other object hit both
// ways is thin, and so is anything met only one way. Otherwise the thickness
// of what lies between runs between where the two ways met something: the
// object's position when a way met an object, else the point it met. Where
// the area routes sound around obstacles, any obstacle costs 2; elsewhere
// each whole metre costs 5.
int Area::soundOcclusion(const Creature &listener, const Creature &source, const glm::vec3 &listenerEye,
                         const glm::vec3 &sourceEye) const {
    auto &sceneGraph = _services.scene.graphs.get(_sceneName);
    Collision forward, backward;
    const bool forwardHit = sceneGraph.testLineOfSight(listenerEye, sourceEye, forward);
    const bool backwardHit = sceneGraph.testLineOfSight(sourceEye, listenerEye, backward);
    auto hitObject = [&](const Collision &collision) -> const Object * {
        auto *object = dynamic_cast<const Object *>(collision.user);
        return object == &listener || object == &source ? nullptr : object;
    };
    const Object *forwardObject = forwardHit ? hitObject(forward) : nullptr;
    const Object *backwardObject = backwardHit ? hitObject(backward) : nullptr;
    float thickness2 = 0.0f;
    if (forwardHit && backwardHit && !(forwardObject && forwardObject == backwardObject)) {
        const glm::vec3 forwardPoint = forwardObject ? forwardObject->position() : forward.intersection;
        const glm::vec3 backwardPoint = backwardObject ? backwardObject->position() : backward.intersection;
        thickness2 = glm::distance2(forwardPoint, backwardPoint);
    } else if (forwardHit || backwardHit) {
        thickness2 = kSharedObstacleThickness2;
    }
    if (thickness2 <= 0.0f) {
        return 0;
    }
    if (_interior || _underground) {
        return -kSoundDetourPenalty;
    }
    return -kSoundWallPenaltyPerMetre * static_cast<int>(std::sqrt(static_cast<double>(thickness2)));
}

void Area::notifyPerception(const std::shared_ptr<Creature> &observer, const std::shared_ptr<Object> &target,
                            PerceptionEvent event) {
    static const char *const kNames[] = {"heard by", "inaudible to", "seen by", "vanished from"};
    debug(LogChannel::GamePerception, "%s %s %s", target->tag(), kNames[static_cast<int>(event)], observer->tag());
    _perceptionNotices.push_back({observer, target, event});
}

// Notices are posted, not run inside the pass that found them.
void Area::dispatchPerceptionNotices() {
    auto notices = std::move(_perceptionNotices);
    _perceptionNotices.clear();
    for (const auto &notice : notices) {
        if (!notice.observer->isRuntimeLive() || !notice.target->isRuntimeLive()) {
            continue;
        }
        notice.observer->runOnNotice(notice.target, notice.event);
    }
}

// Other creatures exist for the player only while the controlled creature
// sees or hears them, or, in TSL, while they are always updated. A door, a
// placeable that is not static, an item, an area of effect or a trigger exists
// for the player only while it lies within the farther of the controlled
// creature's sight and hearing ranges across the ground, or, in TSL, while it
// is always updated. Within that range a generic trigger never exists for the
// player (a trigger's cursor, which would show one, is not read), and a trap
// only once the controlled creature has found it or it is flagged, or while it
// is no enemy of the controlled creature. A static placeable always exists for
// the player, and any other object never needs to. With no controlled
// creature, while a minigame has taken the leader, every creature exists for
// the player.
void Area::updatePresence() {
    if (_game.minigameTookLeader()) {
        for (const auto &object : getObjectsByType(ObjectType::Creature)) {
            object->setPresent(true);
        }
        return;
    }
    auto leader = _game.party().getLeader();
    if (!leader || !isObjectResident(*leader)) {
        return;
    }
    const auto &perception = leader->perception();
    for (const auto &object : getObjectsByType(ObjectType::Creature)) {
        const bool present = object == leader || _game.party().isMember(*object) ||
                             perception.sees(object->id()) || perception.hears(object->id()) ||
                             (_game.isTSL() && object->forceAlwaysUpdate());
        object->setPresent(present);
    }
    const float range = std::max(leader->spotRange(), leader->listenRange());
    const glm::vec2 viewer {leader->position()};
    for (ObjectType type : {ObjectType::Door, ObjectType::Placeable, ObjectType::Item, ObjectType::AreaOfEffect, ObjectType::Trigger}) {
        for (const auto &object : getObjectsByType(type)) {
            if (type == ObjectType::Placeable && static_cast<const Placeable &>(*object).isStatic()) {
                continue;
            }
            const glm::vec2 offset {glm::vec2(object->position()) - viewer};
            bool present = glm::dot(offset, offset) <= range * range;
            if (present && type == ObjectType::Trigger) {
                const auto &trigger = static_cast<const Trigger &>(*object);
                present = trigger.isTrap()
                              ? trigger.trapDetection().flagged || trigger.trapDetection().isDetectedBy(leader->id()) ||
                                    !trigger.isTrapHostileTo(*leader)
                              : !trigger.isGeneric();
            }
            object->setPresent(present || (_game.isTSL() && object->forceAlwaysUpdate()));
        }
    }
}

// One creature's look at another. Sight is the controlled creature's always,
// and for others a clear line within range. Hearing is rolled while out of
// sight; sight only until seen, after which the creature stays seen while in
// sight. Party members always perceive each other.
void Area::updatePerceptionPair(
    const std::shared_ptr<Creature> &observer,
    const std::shared_ptr<Creature> &target) {

    if (!observer || !target || observer == target) {
        return;
    }
    auto leader = _game.party().getLeader();
    const bool controlled = observer == leader;
    if (!controlled && observer->isDead()) {
        return;
    }
    if (!observer->isRuntimeLive() || !target->isRuntimeLive() || !isObjectResident(*observer)) {
        return;
    }
    observer->resolvePerceptionRanges();
    observer->refreshPerceptionRolls();

    const bool sameArea = isObjectResident(*target);
    bool sight = false;
    bool invisible = false;
    if (sameArea) {
        if (controlled) {
            sight = true;
        } else {
            const glm::vec3 lift {0.0f, 0.0f, Object::kEyeHeight};
            const glm::vec3 eye {observer->position() + lift};
            const glm::vec3 targetEye {target->position() + lift};
            const float range = std::max(observer->spotRange(), observer->listenRange());
            if (glm::distance2(eye, targetEye) < range * range || (_game.isTSL() && target->forceAlwaysUpdate())) {
                sight = isEyeLineClear(eye, targetEye, *observer, *target, true);
            }
        }
        invisible = observer->isBlind() || target->isInvisibleTo(*observer);
    }

    const uint32_t id = target->id();
    const auto &perception = observer->perception();
    const bool present = perception.has(id);
    const bool wasSeen = perception.sees(id);
    const bool wasHeard = perception.hears(id);
    bool seen = false;
    bool heard = false;
    bool newly = false;
    bool lost = false;
    auto detect = [&](bool spot) {
        if (!sameArea) {
            return;
        }
        heard = observer->detectsBySound(*target, invisible);
        seen = spot && observer->detectsBySight(*target, invisible, /*report=*/true);
    };
    if (present) {
        if (perception.isInvisible(id) != invisible) {
            observer->setObjectInvisible(target, invisible);
            if (invisible) {
                observer->clearHostileActionsAgainst(*target);
            }
        }
        if (sight) {
            if (wasSeen) {
                seen = true;
                heard = wasHeard;
            } else {
                detect(true);
                newly = (seen && !wasSeen) || (heard && !wasHeard);
            }
            if (wasSeen && invisible) {
                seen = false;
                lost = true;
            }
            // A silenced creature is heard no longer.
            if (wasHeard && target->isSilenced()) {
                heard = false;
                lost = true;
            }
            if (invisible && (wasSeen || wasHeard)) {
                lost = true;
            }
        } else {
            detect(false);
            newly = heard;
            lost = heard ? wasSeen : true;
        }
    } else {
        detect(sight);
        newly = seen || heard;
    }

    const bool partyPair = _game.party().isMember(*observer) && _game.party().isMember(*target);
    if (partyPair) {
        seen = true;
        heard = true;
        invisible = false;
        lost = false;
        newly = true;
    }
    observer->updateMindTrickPerception(*target, heard, seen);

    if (present && lost) {
        if (wasHeard && !heard) {
            notifyPerception(observer, target, PerceptionEvent::Inaudible);
        }
        if (wasSeen && !seen) {
            notifyPerception(observer, target, PerceptionEvent::Vanished);
        }
        observer->setObjectSeen(target, seen);
        observer->setObjectHeard(target, heard);
        if (!seen && !heard && !invisible) {
            observer->forgetPerceived(id);
        }
    }
    if (!newly) {
        return;
    }
    // A new sighting starts an enemy's stealth experience timer.
    if (present) {
        if (seen && !observer->perception().sees(id)) {
            observer->setObjectSeen(target, true);
            notifyPerception(observer, target, PerceptionEvent::Seen);
            observer->startStealthXPTimer(*target);
        }
        if (heard && !observer->perception().hears(id)) {
            observer->setObjectHeard(target, true);
            notifyPerception(observer, target, PerceptionEvent::Heard);
        }
    } else if (seen || heard) {
        observer->setObjectSeen(target, seen);
        observer->setObjectHeard(target, heard);
        observer->setObjectInvisible(target, invisible);
        if (heard) {
            notifyPerception(observer, target, PerceptionEvent::Heard);
        }
        if (seen) {
            notifyPerception(observer, target, PerceptionEvent::Seen);
            observer->startStealthXPTimer(*target);
        }
    }
}

// How far each other talk volume carries. Talk and silent shout carry
// kTalkRange, the farthest.
static constexpr float kWhisperRange = 3.0f;
static constexpr float kShoutRange = 250.0f;
static constexpr float kSilentTalkRange = 35.0f;
// Silent talk reaches a creature that does not see the speaker only within this distance.
static constexpr float kSilentTalkUnseenRange = 10.0f;
// The script event a listener hearing a matching pattern is sent.
static constexpr int kConversationEvent = 7;

void Area::broadcastDialog(Object &speaker, const std::string &message, int talkVolume) {
    // Any volume other than these is talk.
    float range = kTalkRange;
    bool silent = false;
    switch (static_cast<TalkVolume>(talkVolume)) {
    case TalkVolume::Whisper:
        // Only a creature can whisper; anything else reaches nobody.
        if (!isa<Creature>(&speaker)) {
            return;
        }
        range = kWhisperRange;
        break;
    case TalkVolume::Shout:
        range = kShoutRange;
        break;
    case TalkVolume::SilentTalk:
        range = kSilentTalkRange;
        silent = true;
        break;
    default:
        break;
    }
    const bool creatureSpeaker = isa<Creature>(&speaker);
    std::vector<std::string> pieces;
    for (const auto &object : _objects) {
        if (object.get() == &speaker) {
            continue;
        }
        const float squareDistance = speaker.getSquareDistanceTo(*object);
        if (squareDistance > range * range || !object->isListening()) {
            continue;
        }
        if (auto listener = dyn_cast<Creature>(object.get())) {
            if (creatureSpeaker) {
                // A creature hears another creature only as it perceives it;
                // silent talk also needs it seen or near.
                const auto &perception = listener->perception();
                if (!perception.hears(speaker.id())) {
                    continue;
                }
                if (silent && !perception.sees(speaker.id()) && squareDistance >= kSilentTalkUnseenRange * kSilentTalkUnseenRange) {
                    continue;
                }
            } else {
                // Anything else it hears within its hearing range.
                const float listenRange = listener->listenRange();
                if (squareDistance > listenRange * listenRange) {
                    continue;
                }
            }
        }
        const auto number = object->testListenExpressions(message, pieces);
        if (!number) {
            continue;
        }
        // The event carries the piece count, the pattern number and the
        // pieces after the whole string, whose place stays empty.
        std::vector<std::string> strings = pieces;
        strings[0].clear();
        _game.queueScriptEvent(*object, speaker,
                               Event(kConversationEvent, {static_cast<int32_t>(pieces.size()), *number}, {}, std::move(strings), {}));
    }
}

std::optional<std::reference_wrapper<Object>> Area::getObjectAt(int x, int y) const {
    auto partyLeader = _game.party().getLeader();
    if (!partyLeader) {
        return std::nullopt;
    }
    auto &scene = _services.scene.graphs.get(kSceneMain);
    auto model = scene.pickModelAt(x, y, partyLeader.get());
    if (!model) {
        // A pointer on no object's model picks the object it is nearest.
        if (auto nearest = _game.nearestObjectToPointer(*partyLeader, x, y)) {
            return std::ref(*nearest);
        }
        return std::nullopt;
    }
    // A body that left a body bag, kept or fading, is picked as its bag.
    const auto bodyBagOf = [model](const auto &bodies) -> std::optional<uint32_t> {
        auto body = std::find_if(bodies.begin(), bodies.end(), [model](const ReleasedBody &released) {
            return released.model.get() == model;
        });
        return body != bodies.end() ? std::optional<uint32_t>(body->bodyBagId) : std::nullopt;
    };
    auto bodyBagId = bodyBagOf(_corpses);
    if (!bodyBagId) {
        bodyBagId = bodyBagOf(_fadingBodies);
    }
    if (bodyBagId) {
        auto bodyBag = _game.getObjectById(*bodyBagId);
        if (!bodyBag) {
            return std::nullopt;
        }
        return std::ref(*bodyBag);
    }
    auto object = dynamic_cast<Object *>(model->user());
    if (!object) {
        return std::nullopt;
    }
    return std::ref(*object);
}

std::vector<TransitionPortal> Area::transitionPresentationPortals() const {
    std::vector<TransitionPortal> portals;
    auto addPortal = [&portals](const Object &object, const std::string &destination, const std::vector<glm::vec3> &outline) {
        if (outline.size() < 3) {
            return;
        }
        TransitionPortal portal;
        portal.objectId = object.id();
        portal.destination = destination;
        portal.points.reserve(outline.size());
        for (const auto &vertex : outline) {
            portal.points.push_back(glm::vec3(object.transform() * glm::vec4(vertex, 1.0f)));
        }
        portals.push_back(std::move(portal));
    };
    // A transition trigger, by its outline.
    if (auto triggers = _objectsByType.find(ObjectType::Trigger); triggers != _objectsByType.end()) {
        for (auto &object : triggers->second) {
            const auto &trigger = static_cast<const Trigger &>(*object);
            if (trigger.isAreaTransition()) {
                addPortal(trigger, trigger.transitionDestin(), trigger.geometry());
            }
        }
    }
    // A linked door leading to another module while it is open, by the line
    // across its model, from one side of the model's box to the other where
    // the door stands; without a model, by where it stands.
    for (auto &object : _objectsByType.at(ObjectType::Door)) {
        const auto &door = static_cast<const Door &>(*object);
        if (!door.isLinked() || door.linkedToModule().empty() || !door.isOpen()) {
            continue;
        }
        TransitionPortal portal;
        portal.objectId = door.id();
        portal.destination = door.transitionDestin();
        portal.doorPosition = door.position();
        const auto model = door.sceneNode();
        if (model && !model->aabb().isDegenerate()) {
            const auto &box = model->aabb();
            portal.doorSpan = std::make_pair(
                glm::vec3(door.transform() * glm::vec4(box.min().x, 0.0f, 0.0f, 1.0f)),
                glm::vec3(door.transform() * glm::vec4(box.max().x, 0.0f, 0.0f, 1.0f)));
        }
        portals.push_back(std::move(portal));
    }
    return portals;
}

scene::ISceneGraph &Area::graph() {
    return _services.scene.graphs.get(_sceneName);
}

} // namespace game

} // namespace reone
