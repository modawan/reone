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

#include "reone/game/game.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <exception>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <string_view>

#include <chrono>
#include <thread>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <imgui.h>

#include "reone/audio/context.h"
#include "reone/audio/di/services.h"
#include "reone/audio/mixer.h"
#include "reone/game/action/attackobject.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/useskill.h"
#include "reone/game/camerastyle.h"
#include "reone/game/combat.h"
#include "reone/game/controllertexts.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/races.h"
#include "reone/game/d20/spells.h"
#include "reone/game/debug.h"
#include "reone/game/di/services.h"
#include "reone/game/difficultyoptions.h"
#include "reone/game/effect/creaturestate.h"
#include "reone/game/effect/heal.h"
#include "reone/game/effect/resurrection.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/gui/chargen.h"
#include "reone/game/gui/computer.h"
#include "reone/game/gui/confirmpopup.h"
#include "reone/game/gui/container.h"
#include "reone/game/gui/controllerlayouts.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/crafting.h"
#include "reone/game/gui/credits.h"
#include "reone/game/gui/deathdisplay.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/gui/galaxymap.h"
#include "reone/game/gui/hud.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/loadscreen.h"
#include "reone/game/gui/mainmenu.h"
#include "reone/game/gui/map.h"
#include "reone/game/gui/partyselect.h"
#include "reone/game/gui/pazaak.h"
#include "reone/game/gui/saveload.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/gui/store.h"
#include "reone/game/location.h"
#include "reone/game/minigame.h"
#include "reone/game/musictrack.h"
#include "reone/game/object/area.h"
#include "reone/game/object/areaofeffect.h"
#include "reone/game/object/camera/animated.h"
#include "reone/game/object/camera/dialog.h"
#include "reone/game/object/camera/firstperson.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/object/camera/thirdperson.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/minigameobject.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/party.h"
#include "reone/game/player.h"
#include "reone/game/projectiles.h"
#include "reone/game/reputes.h"
#include "reone/game/room.h"
#include "reone/game/savedruntime.h"
#include "reone/game/savewidesnapshot.h"
#include "reone/game/script/routines.h"
#include "reone/game/surfaces.h"
#include "reone/game/twodautil.h"
#include "reone/game/worldtime.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/font.h"
#include "reone/graphics/format/tgawriter.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/renderbuffer.h"
#include "reone/graphics/shaderprogram.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/gui.h"
#include "reone/gui/guis.h"
#include "reone/movie/format/bikreader.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/director.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/format/erfreader.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/parser/gff/git.h"
#include "reone/resource/parser/gff/gvt.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/cursors.h"
#include "reone/resource/provider/dialogs.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/layouts.h"
#include "reone/resource/provider/lips.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/movies.h"
#include "reone/resource/provider/scripts.h"
#include "reone/resource/provider/soundsets.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/provider/walkmeshes.h"
#include "reone/resource/resources.h"
#include "reone/resource/saveworkingstate.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/drawdebug.h"
#include "reone/scene/graphs.h"
#include "reone/scene/render/pipeline.h"
#include "reone/script/di/services.h"
#include "reone/system/binarywriter.h"
#include "reone/system/clock.h"
#include "reone/system/di/services.h"
#include "reone/system/exception/validation.h"
#include "reone/system/fileutil.h"
#include "reone/system/logger.h"
#include "reone/system/logspec.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/randomutil.h"
#include "reone/system/smallset.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/threadutil.h"

using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::movie;
using namespace reone::resource;
using namespace reone::scene;
using namespace reone::script;

namespace reone {

namespace game {

Game::Game(
    resource::GameID gameId,
    std::filesystem::path path,
    OptionsView &options,
    ServicesView &services,
    IConsole &console,
    std::shared_ptr<PresentationPointer> pointer) :
    _gameId(gameId),
    _path(std::move(path)),
    _options(options),
    _services(services),
    _resourceRetirement(services.resource.models, services.resource.textures, options.game.resourceWindow),
    _console(console),
    _party(*this),
    _combat(*this, services),
    _swoopRace(*this, services),
    _turret(*this, services),
    _journal(services.resource.gffs, services.resource.strings, services.resource.twoDas),
    _floatingText(*this, services),
    _rumble(services.resource.twoDas),
    _areaMusic(services),
    _pointer(pointer ? std::move(pointer) : std::make_shared<PresentationPointer>(services.resource.cursors)) {
    initJournalNotifications();
    // TSL keeps combat lines in a list of their own.
    _messageLog.setCombatBufferEnabled(gameId == resource::GameID::TSL);
}

void Game::setPostDialogCharacterSwitch(const std::shared_ptr<Creature> &creature) {
    _postDialogCharacterSwitch = creature;
}

std::shared_ptr<Module> Game::newModule() {
    return newObject<Module>(*this, _services);
}

std::shared_ptr<Module> Game::newSavedModule() {
    // The module is not part of the serialized object graph, but it still
    // needs a live identity: authored OnLoad scripts run with the module
    // as OBJECT_SELF and may schedule commands back onto it.
    return newObject<Module>(*this, _services);
}

std::shared_ptr<Area> Game::newArea(std::string sceneName) {
    return newObject<Area>(std::move(sceneName), *this, _services);
}

const Area *Game::buildingArea() const {
    if (_loadingArea) {
        return _loadingArea;
    }
    return _module ? _module->area().get() : nullptr;
}

std::shared_ptr<Creature> Game::newCreature(std::string sceneName) {
    return newObject<Creature>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Creature> Game::newPresentationCreature(
    std::string sceneName) {
    auto creature = newPresentationObject<Creature>(
        std::move(sceneName), *this, _services);
    creature->setGoodEvil(kNeutralGoodEvil);
    return creature;
}

std::shared_ptr<Placeable> Game::newPlaceable(std::string sceneName) {
    return newObject<Placeable>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Door> Game::newDoor(std::string sceneName) {
    return newObject<Door>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypoint(std::string sceneName) {
    return newObject<Waypoint>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Trigger> Game::newTrigger(std::string sceneName) {
    return newObject<Trigger>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Sound> Game::newSound(std::string sceneName) {
    return newObject<Sound>(std::move(sceneName), *this, _services);
}

std::shared_ptr<AnimatedCamera> Game::newAnimatedCamera(std::string sceneName) {
    return newObject<AnimatedCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<DialogCamera> Game::newDialogCamera(std::string sceneName) {
    return newObject<DialogCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<FirstPersonCamera> Game::newFirstPersonCamera(float fovy, std::string sceneName) {
    return newObject<FirstPersonCamera>(fovy, std::move(sceneName), *this, _services);
}

std::shared_ptr<StaticCamera> Game::newStaticCamera(std::string sceneName) {
    return newObject<StaticCamera>(std::move(sceneName), *this, _services);
}

std::shared_ptr<ThirdPersonCamera> Game::newThirdPersonCamera(CameraStyle style, std::string sceneName) {
    return newObject<ThirdPersonCamera>(std::move(style), std::move(sceneName), *this, _services);
}

std::shared_ptr<AreaOfEffect> Game::newAreaOfEffect(std::string sceneName) {
    return newObject<AreaOfEffect>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Encounter> Game::newEncounter(std::string sceneName) {
    return newObject<Encounter>(std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStore(std::string sceneName) {
    return newObject<Store>(std::move(sceneName), *this, _services);
}

bool Game::conversationHasTakenView() const {
    return _dialogUnderWay && _conversation && _conversation->hasTakenView();
}

bool Game::isConversationActive() const {
    return _screen == Screen::Conversation || (_conversation && _conversation->isRunning());
}

bool Game::isContainerOverConversation() const {
    return _screen == Screen::Container && screenUnderContainer() == Screen::Conversation;
}

bool Game::isAnimatedCutsceneShowing() const {
    return isConversationActive() && _conversation && _conversation->isAnimatedCutscene();
}

bool Game::isConversationSpeakerOrListener(const Object &object) const {
    return isConversationActive() && _conversation == _dialog.get() && _dialog->isSpeakerOrListener(object);
}

ModuleLoadContext resolveModuleLoadContext(
    bool initialSaveRestore,
    bool savedModuleSnapshot) {

    if (initialSaveRestore) {
        return savedModuleSnapshot
                   ? ModuleLoadContext::InitialSaveRestore
                   : ModuleLoadContext::InitialTemplateRestore;
    }
    return savedModuleSnapshot
               ? ModuleLoadContext::SavedModuleTransition
               : ModuleLoadContext::FreshModule;
}

bool restoresSavedWorld(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialSaveRestore ||
           context == ModuleLoadContext::SavedModuleTransition;
}

bool restoresSavedSession(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialTemplateRestore ||
           context == ModuleLoadContext::InitialSaveRestore;
}

bool preservesSavedPlacement(ModuleLoadContext context) {
    return context == ModuleLoadContext::InitialSaveRestore;
}

bool Game::bindEffectCreator(EffectInstance &effect) const {
    if (effect._runtimeSession &&
        *effect._runtimeSession != _runtimeSessionGeneration) {
        effect.creator.reset();
        for (auto &object : effect.objectParameterObjects) {
            object.reset();
        }
        return false;
    }
    const auto &serializedContext = effect.serializedReferenceContext;
    if (!effect._runtimeSession) {
        effect._runtimeSession = _runtimeSessionGeneration;
    }
    auto resolve = [this, &serializedContext](uint32_t id) {
        return serializedContext
                   ? resolveSerializedObjectReference(id, *serializedContext)
                   : getObjectById(id);
    };
    bool allBound = true;
    if (effect.creatorId != kSavedEffectInvalidObjectId &&
        effect.creatorId != kSavedRuntimeInvalidObjectId) {
        allBound = effect.bindCreator(resolve(effect.creatorId));
    }
    for (size_t index = 0; index < effect.objectParameters.size(); ++index) {
        uint32_t id = effect.objectParameters[index];
        if (id == kSavedEffectInvalidObjectId ||
            id == kSavedRuntimeInvalidObjectId) {
            continue;
        }
        allBound = effect.bindObjectParameter(index, resolve(id)) &&
                   allBound;
    }
    if (serializedContext) {
        // Object identities are stable: once bound, the creator and object
        // parameters are the identities of the objects they name, and a
        // reference with no object names none.
        auto rebase = [](uint32_t &id, const std::shared_ptr<Object> &object) {
            if (id == kSavedEffectInvalidObjectId || id == kSavedRuntimeInvalidObjectId) {
                return;
            }
            id = object ? object->id() : kSavedEffectInvalidObjectId;
        };
        rebase(effect.creatorId, effect.boundCreator());
        for (size_t index = 0; index < effect.objectParameters.size(); ++index) {
            rebase(effect.objectParameters[index], effect.boundObjectParameter(index));
        }
        effect.serializedReferenceContext.reset();
    }
    return allBound;
}

bool Game::bindSavedObjectReference(SavedObjectReference &reference) const {
    if (reference._runtimeSession && *reference._runtimeSession != _runtimeSessionGeneration) {
        reference._object.reset();
        return false;
    }
    if (reference.isInvalid() || reference.isRawValue()) {
        reference._object.reset();
        return false;
    }
    if (!reference._runtimeSession) {
        reference._runtimeSession = _runtimeSessionGeneration;
    }
    const auto &serializedContext = reference.serializedIdentityContext();
    const bool moduleGraphReference =
        serializedContext &&
        serializedContext->domain == SerializedIdentityDomain::ModuleGraph;
    if (moduleGraphReference && reference._savedGraph &&
        *reference._savedGraph != _savedGraphGeneration) {
        reference._object.reset();
        return false;
    }
    if (moduleGraphReference && !reference._savedGraph) {
        reference._savedGraph = _savedGraphGeneration;
    }

    auto object = serializedContext
                      ? resolveSerializedObjectReference(
                            reference.id, *serializedContext)
                      : getObjectById(reference.id);
    if (!object) {
        reference._object.reset();
        return false;
    }
    reference._object = object;
    return true;
}

std::shared_ptr<Object> Game::resolveSerializedObjectReference(
    uint32_t id,
    const SerializedIdentityContext &identityContext) const {
    switch (identityContext.domain) {
    case SerializedIdentityDomain::ModuleGraph:
        if (!_reservedSavedIdentityNamespace ||
            *_reservedSavedIdentityNamespace != identityContext.identityNamespace) {
            return nullptr;
        }
        return getObjectBySavedId(id);
    case SerializedIdentityDomain::Template:
        // ObjectId-shaped blueprint fields are not references into a live serialized graph.
        return nullptr;
    case SerializedIdentityDomain::DetachedRecord: {
        std::shared_ptr<Object> result;
        for (const auto &[_, candidate] : _objectById) {
            auto identity = candidate->serializedObjectIdentity();
            if (!identity || !(identity->context == identityContext) ||
                identity->id != id) {
                continue;
            }
            if (result && result.get() != candidate.get()) {
                throw ValidationException(
                    "Ambiguous detached-record object reference " +
                    identityContext.identityNamespace + ":" +
                    std::to_string(id));
            }
            result = candidate;
        }
        return result;
    }
    }
    return nullptr;
}

static constexpr char kDeveloperOverlayToggleHelp[] = "Ctrl+Shift+D";
static constexpr char kDeveloperTriggerToggleHelp[] = "Ctrl+Shift+T";
static constexpr char kDeveloperActorToggleHelp[] = "Ctrl+Shift+A";
static constexpr char kDeveloperActorLongToggleHelp[] = "Ctrl+Shift+L";
static constexpr char kDeveloperWatchToggleHelp[] = "Ctrl+Shift+W";
static constexpr float kDeveloperActorLabelDistance = 32.0f;

static std::shared_ptr<Gff> decodeSaveGff(std::optional<Resource> resource) {
    if (!resource) {
        return {};
    }
    MemoryInputStream stream(resource->data);
    GffReader reader(stream);
    reader.load();
    return reader.root();
}

static const char *screenName(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::None:
        return "None";
    case Game::Screen::MainMenu:
        return "MainMenu";
    case Game::Screen::Options:
        return "Options";
    case Game::Screen::Loading:
        return "Loading";
    case Game::Screen::CharacterGeneration:
        return "CharacterGeneration";
    case Game::Screen::InGame:
        return "InGame";
    case Game::Screen::InGameMenu:
        return "InGameMenu";
    case Game::Screen::Conversation:
        return "Conversation";
    case Game::Screen::Container:
        return "Container";
    case Game::Screen::Store:
        return "Store";
    case Game::Screen::PartySelection:
        return "PartySelection";
    case Game::Screen::SaveLoad:
        return "SaveLoad";
    case Game::Screen::GalaxyMap:
        return "GalaxyMap";
    case Game::Screen::UpgradeSelection:
        return "UpgradeSelection";
    case Game::Screen::LabStation:
        return "LabStation";
    case Game::Screen::SwoopRace:
        return "SwoopRace";
    case Game::Screen::PazaakWager:
        return "PazaakWager";
    case Game::Screen::PazaakSetup:
        return "PazaakSetup";
    case Game::Screen::PazaakBoard:
        return "PazaakBoard";
    default:
        return "Unknown";
    }
}

// The menus and panels that pause the world while they are shown over a
// running module; levelling up is the only character generation with a
// module behind it. Their pause freezes the area: its scene stops animating,
// its animated camera included, and a conversation shown under them waits
// for them to close. The container screen pauses only when it opened outside
// a conversation.
static bool pausesWorld(Game::Screen screen, bool containerPausesArea) {
    switch (screen) {
    case Game::Screen::CharacterGeneration:
    case Game::Screen::InGameMenu:
    case Game::Screen::Store:
    case Game::Screen::PartySelection:
    case Game::Screen::SaveLoad:
    case Game::Screen::GalaxyMap:
    case Game::Screen::UpgradeSelection:
    case Game::Screen::LabStation:
        return true;
    case Game::Screen::Container:
        return containerPausesArea;
    default:
        return false;
    }
}

// The crafting stations, whose panels open over whatever is shown.
static bool isStationScreen(Game::Screen screen) {
    return screen == Game::Screen::UpgradeSelection || screen == Game::Screen::LabStation;
}

// The screens that leave the world running: play, a conversation, the death
// sequence, the turret, whose scripts are the module's, pazaak, and a
// container screen that does not pause it.
static bool runsWorld(Game::Screen screen, bool containerPausesArea) {
    switch (screen) {
    case Game::Screen::InGame:
    case Game::Screen::Conversation:
    case Game::Screen::Death:
    case Game::Screen::SwoopRace:
    case Game::Screen::Turret:
    case Game::Screen::PazaakWager:
    case Game::Screen::PazaakSetup:
    case Game::Screen::PazaakBoard:
        return true;
    case Game::Screen::Container:
        return !containerPausesArea;
    default:
        return false;
    }
}

bool Game::holdsWorld() const {
    return _paused || pausesWorld(_screen, _containerPausesArea);
}

// The menus over a module keep music, its stingers and the GUI's sounds
// playing; the player's pause also keeps area-wide ambients.
static const std::set<int> kMenuKeptSoundGroups {kStingerSoundGroup, kMusicSoundGroup, kGuiSoundGroup};
static const std::set<int> kPauseKeptSoundGroups {kStingerSoundGroup, kMusicSoundGroup, kGuiSoundGroup,
                                                  kAreaWideAmbientSoundGroup};

// The screens that pause the world's sounds as a menu over the module.
static bool isSoundPausingMenu(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::InGameMenu:
    case Game::Screen::Store:
    case Game::Screen::SaveLoad:
    case Game::Screen::PartySelection:
    case Game::Screen::GalaxyMap:
    case Game::Screen::CharacterGeneration:
    case Game::Screen::PazaakWager:
    case Game::Screen::PazaakSetup:
    case Game::Screen::PazaakBoard:
    case Game::Screen::UpgradeSelection:
    case Game::Screen::LabStation:
        return true;
    default:
        return false;
    }
}

// A save's own load screen pauses every sound, music included, and a sound
// started under it starts paused; the autosave written on the way into a module
// keeps the load's sound mode. A loading screen keeps music, its stingers and
// the GUI's sounds only when it has loading music, and otherwise pauses every
// sound too. Other sounds play as usual during a movie and with no module. In
// TSL a conversation plays on under the player's pause. In KotOR a container
// screen that pauses the area pauses its sounds as the player's pause does; in
// TSL they play on.
void Game::applySoundMode() {
    auto mode = SoundMode::Playing;
    if (_loadScreenSaving && !_transitionInProgress) {
        mode = SoundMode::AllPaused;
    } else if (_screen == Screen::Loading) {
        mode = _loadMusicResRef.empty() ? SoundMode::AllPaused : SoundMode::Menu;
    } else if (!_movie && _module) {
        if (isSoundPausingMenu(_screen)) {
            mode = SoundMode::Menu;
        } else if ((isPausedAtFrameEnd() && (_screen != Screen::Conversation || !isTSL())) ||
                   (!isTSL() && _screen == Screen::Container && _containerPausesArea)) {
            // Sound pauses as soon as a pause is asked for.
            mode = SoundMode::PlayerPause;
        }
    }
    if (mode == _soundMode) {
        return;
    }
    liftSoundMode();
    switch (mode) {
    case SoundMode::Menu:
        _services.audio.mixer.pauseSources(kMenuKeptSoundGroups);
        break;
    case SoundMode::PlayerPause:
        _services.audio.mixer.pauseSources(kPauseKeptSoundGroups);
        break;
    case SoundMode::AllPaused:
        _services.audio.mixer.pauseSources({});
        break;
    case SoundMode::Playing:
        break;
    }
    _soundMode = mode;
}

void Game::liftSoundMode() {
    _services.audio.mixer.resumeSources();
    _soundMode = SoundMode::Playing;
}

bool Game::isNightTime() const {
    if (!_module) {
        return false;
    }
    const auto &info = _module->info();
    const int hour = static_cast<int>(worldTimeHour());
    if (info.dawnHour == info.duskHour || hour == info.dawnHour) {
        return false;
    }
    if (hour == info.duskHour) {
        return true;
    }
    if (info.dawnHour < info.duskHour) {
        return hour < info.dawnHour || hour > info.duskHour;
    }
    return hour >= info.duskHour && hour <= info.dawnHour;
}

void Game::setMusicVolume(float volume) {
    _services.audio.mixer.setMusicVolume(volume);
}

static pazaak::HandSelection randomPazaakHandSelection(const pazaak::SideDeck &) {
    std::array<size_t, pazaak::kSideDeckSize> indices;
    std::iota(indices.begin(), indices.end(), 0);
    for (size_t i = indices.size() - 1; i > 0; --i) {
        size_t swapIndex = static_cast<size_t>(randomInt(0, static_cast<int>(i)));
        std::swap(indices[i], indices[swapIndex]);
    }
    return {indices[0], indices[1], indices[2], indices[3]};
}

// Developer-only KotOR II showcase hand selection. The showcase side deck is
// built in a fixed order, so rotating the four-card window across sets exposes
// every supported card family during a single match while still obeying the
// ordinary ten-card side deck and four-card hand rules.
static PazaakSession::HandSelector showcasePazaakHandSelector() {
    auto set = std::make_shared<size_t>(0);
    return [set](const pazaak::SideDeck &) {
        static const std::array<pazaak::HandSelection, 3> windows {
            pazaak::HandSelection {0, 1, 2, 3},
            pazaak::HandSelection {4, 5, 6, 7},
            pazaak::HandSelection {8, 9, 0, 1},
        };
        pazaak::HandSelection selection = windows[*set % windows.size()];
        ++*set;
        return selection;
    };
}

static pazaak::MainDeck randomPazaakMainDeck() {
    std::vector<int> cards(pazaak::MainDeck::standardOrdered().cards());
    for (size_t i = cards.size() - 1; i > 0; --i) {
        size_t swapIndex = static_cast<size_t>(randomInt(0, static_cast<int>(i)));
        std::swap(cards[i], cards[swapIndex]);
    }
    return pazaak::MainDeck(std::move(cards));
}

// KotOR II owns five extra card types after the numbered ones. Their order
// follows the authored side-deck screen: Tiebreaker, Double, Flip 2&4, Flip 3&6
// and Value Change.
static std::optional<pazaak::CardDefinition> getPazaakCardDefinition(int cardId, bool tsl) {
    if (cardId < 0 || cardId >= (tsl ? 23 : 18)) {
        return std::nullopt;
    }
    if (cardId >= 18) {
        switch (cardId) {
        case 18:
            return pazaak::CardDefinition::tiebreaker();
        case 19:
            return pazaak::CardDefinition::doubleCard();
        case 20:
            return pazaak::CardDefinition::flipTwoFour();
        case 21:
            return pazaak::CardDefinition::flipThreeSix();
        default:
            return pazaak::CardDefinition::valueChange();
        }
    }
    int magnitude = cardId % 6 + 1;
    if (cardId < 6) {
        return pazaak::CardDefinition::fixedPositive(magnitude);
    }
    if (cardId < 12) {
        return pazaak::CardDefinition::fixedNegative(magnitude);
    }
    return pazaak::CardDefinition::signSelectable(magnitude);
}

// The card a pazaakdecks.2da cell names. The first character picks the kind:
// '-' and '*' for the negative and sign-selectable cards and, in KotOR II, '$'
// for Double and T, F and V (in either case) for Tiebreaker, the Flip cards
// (F1 is Flip 2&4, any other Flip 3&6) and Value Change. Any other first
// character is a positive card. The second character is the card's value.
static std::optional<pazaak::CardDefinition> parsePazaakDeckCard(
    const std::string &token, bool tsl) {

    const char kind = token.empty() ? '\0' : token[0];
    const char value = token.size() > 1 ? token[1] : '\0';
    int cardId = value - '1';
    if (kind == '-') {
        cardId = value - '1' + 6;
    } else if (kind == '*') {
        cardId = value - '1' + 12;
    } else if (tsl) {
        switch (kind) {
        case '$':
            cardId = 19;
            break;
        case 'T':
        case 't':
            cardId = 18;
            break;
        case 'F':
        case 'f':
            cardId = value == '1' ? 20 : 21;
            break;
        case 'V':
        case 'v':
            cardId = 22;
            break;
        default:
            break;
        }
    }
    return getPazaakCardDefinition(cardId, tsl);
}

// The opponent's side deck is a row's first ten columns; a negative row is a
// random one.
static std::optional<pazaak::SideDeck> loadPazaakOpponentDeck(
    const resource::TwoDA &decks,
    int row, bool tsl) {

    if (row < 0 && decks.getRowCount() > 0) {
        row = randomInt(0, decks.getRowCount() - 1);
    }
    if (row < 0 || row >= decks.getRowCount()) {
        return std::nullopt;
    }
    std::vector<pazaak::CardDefinition> cards;
    cards.reserve(pazaak::kSideDeckSize);
    for (size_t i = 0; i < pazaak::kSideDeckSize; ++i) {
        auto card = parsePazaakDeckCard(decks.getString(row, static_cast<int>(i)), tsl);
        if (!card) {
            return std::nullopt;
        }
        cards.push_back(*card);
    }
    return pazaak::SideDeck {
        cards[0], cards[1], cards[2], cards[3], cards[4],
        cards[5], cards[6], cards[7], cards[8], cards[9],
    };
}

static const char *cameraTypeName(CameraType type) {
    switch (type) {
    case CameraType::FirstPerson:
        return "FirstPerson";
    case CameraType::ThirdPerson:
        return "ThirdPerson";
    case CameraType::Static:
        return "Static";
    case CameraType::Animated:
        return "Animated";
    case CameraType::Dialog:
        return "Dialog";
    default:
        return "Unknown";
    }
}

static const char *objectTypeName(ObjectType type) {
    switch (type) {
    case ObjectType::Creature:
        return "creature";
    case ObjectType::Item:
        return "item";
    case ObjectType::Trigger:
        return "trigger";
    case ObjectType::Door:
        return "door";
    case ObjectType::Waypoint:
        return "waypoint";
    case ObjectType::Placeable:
        return "placeable";
    case ObjectType::Store:
        return "store";
    case ObjectType::Encounter:
        return "encounter";
    case ObjectType::Sound:
        return "sound";
    case ObjectType::Module:
        return "module";
    case ObjectType::Area:
        return "area";
    case ObjectType::Room:
        return "room";
    case ObjectType::Camera:
        return "camera";
    default:
        return "object";
    }
}

static bool isDeveloperOverlayChord(const input::KeyEvent &event) {
    bool control = (event.mod & input::KeyModifiers::control) != 0;
    bool shift = (event.mod & input::KeyModifiers::shift) != 0;
    return control && shift;
}

static const char *triggerDebugStateName(Trigger::DebugState state) {
    switch (state) {
    case Trigger::DebugState::Entered:
        return "enter";
    case Trigger::DebugState::Inside:
        return "inside";
    case Trigger::DebugState::Tested:
        return "tested";
    default:
        return "default";
    }
}

static int getDebugFaction(const std::shared_ptr<Object> &object) {
    if (!object) {
        return -1;
    }
    if (auto creature = dyn_cast<Creature>(object)) {
        return static_cast<int>(creature->faction());
    }
    if (auto door = dyn_cast<Door>(object)) {
        return static_cast<int>(door->faction());
    }
    if (auto placeable = dyn_cast<Placeable>(object)) {
        return static_cast<int>(placeable->faction());
    }
    return -1;
}

Game::~Game() {
    // A transition that waits, or a load between two of its steps, ends by
    // writing to the game. It is let go here, while all of the game is
    // still there.
    _transition.reset();
    _load.reset();
    _services.audio.mixer.setObstructionTest({});
}

void Game::init() {
    R_PROFILE_ZONE("Game::init");
    _services.scene.graphs.setBlendedModelOrder(isTSL() ? scene::BlendedModelOrder::DoorsFirst : scene::BlendedModelOrder::CharactersFirst);
    _options.game.keymapping = KeymappingOptions::load(_options.game.configurationPath, isTSL());
    _options.game.controllerMapping = KeymappingOptions::load(_options.game.configurationPath, isTSL(), KeymappingOptions::Device::Controller);
    _options.game.autoPause = AutoPauseOptions::load(_options.game.configurationPath, isTSL());
    _options.game.feedback = FeedbackOptions::load(_options.game.configurationPath);
    // TSL stretches a border fill of the whole-extent style over its
    // control, keeps frames and fill art at their own size, stretches the
    // fills of its bar labels and mirrors its frames' side corners.
    gui::FillRules fillRules;
    fillRules.extentFills = isTSL();
    fillRules.unscaledArt = isTSL();
    fillRules.mirroredCorners = isTSL();
    if (isTSL()) {
        fillRules.stretchesFill = [](const gui::Control &control) {
            return control.type() == gui::ControlType::Label && control.tag().find("LBL_BAR") != std::string::npos;
        };
    }
    _services.gui.guis.setFillRules(std::move(fillRules));
    _services.gui.guis.setSmallFonts(_options.game.feedback.smallFonts);
    _services.gui.guis.tooltip().setEnabled(_options.game.feedback.tooltips);
    _options.game.clientDifficulty = loadDifficultyLevel(_options.game.configurationPath, _options.game.clientDifficulty);
    // The configuration names one of the levels the player can pick: any row
    // of the difficulty table but the last.
    if (_options.game.clientDifficulty < 0 || _options.game.clientDifficulty > _services.game.difficultyOptions.count() - 2) {
        throw ValidationException("Invalid difficulty level in configuration: " + std::to_string(_options.game.clientDifficulty));
    }
    _options.game.mouse = MouseOptions::load(_options.game.configurationPath);
    _options.game.gameplay = GameplayOptions::load(_options.game.configurationPath);
    _options.game.moviesShown = loadMoviesShown(_options.game.configurationPath);
    _options.game.unlockedPlanetSongs = loadUnlockedPlanetSongs(_options.game.configurationPath);
    _options.game.gameCompleted = loadGameCompleted(_options.game.configurationPath, _options.game.gameCompleted);
    initConsole();
    initTables();
    loadTooltipPanel();
    useControllerLayouts(usesControllerScreens());
    // The load screen shows between modules, while a save is written and
    // before character generation.
    _loadScreen = std::make_unique<LoadingScreen>(*this, _services);
    _loadScreen->init();
    resetGalaxyMap();
    initLocalServices();
    setSceneSurfaces();
    setCursorType(CursorType::Default);
    // The frame is drawn at the brightness's gamma, and the sound renders the
    // environmental effects asked for, as far as the device renders them.
    setBrightness(_options.game.brightness);
    setEnvironmentalEffects(_options.audio.environmentalEffects);

    _moduleNames = _services.resource.director.moduleNames();
    _saveNames = _services.resource.director.saveNames();

    // A save the game was ended in the middle of is put right before the
    // saves are first listed.
    recoverInterruptedSaves();

    // No movie plays at start-up: the main menu opens, and its music starts,
    // at once.
    openMainMenu();
}

// The number of strings a dialogue token may give, strref1 to strref4.
static constexpr int kStringTokenStrRefCount = 4;
// How much louder than its table volume TSL plays the streamed music and the
// other creatures' chat.
static constexpr float kTslStreamedGroupBoost = 1.4f;

// The sound priority groups, by row. A blank priority is the first and a
// blank volume the loudest; the two distances replace the defaults only when
// both are given, and the playback variance is kept between 0 and 1. A blank
// maximum lets 255 play at once, and a blank interrupt interrupts. The fade
// time column is not read: nothing uses it.
static std::vector<audio::PriorityGroup> readPriorityGroups(resource::ITwoDAs &twoDas, bool tsl) {
    auto groups = getRequiredTwoDA(twoDas, "prioritygroups");
    std::vector<audio::PriorityGroup> priorityGroups;
    for (int row = 0; row < groups->getRowCount(); ++row) {
        audio::PriorityGroup group;
        if (auto priority = groups->getIntOpt(row, "priority")) {
            group.priority = *priority;
        }
        if (auto volume = groups->getIntOpt(row, tsl ? "volume_pc" : "volume")) {
            const bool boosted = tsl && (row == kMusicSoundGroup || row == kNonPlayerChatSoundGroup);
            group.volume = boosted ? static_cast<int>(*volume * kTslStreamedGroupBoost) : *volume;
        }
        // The table's maximum volume distance is where full volume ends, and
        // its minimum volume distance is where the sound stops.
        auto fullVolumeDistance = groups->getFloatOpt(row, tsl ? "maxvolumedist_pc" : "maxvolumedist");
        auto cutoffDistance = groups->getFloatOpt(row, tsl ? "minvolumedist_pc" : "minvolumedist");
        if (fullVolumeDistance && cutoffDistance) {
            group.fullVolumeDistance = *fullVolumeDistance;
            group.cutoffDistance = *cutoffDistance;
        }
        group.playbackVariance = std::clamp(groups->getFloatOpt(row, "playbackvariance").value_or(0.0f), 0.0f, 1.0f);
        if (auto maxPlaying = groups->getIntOpt(row, "maxplaying")) {
            group.maxPlaying = std::clamp(*maxPlaying, 0, 255);
        }
        if (auto interrupt = groups->getIntOpt(row, "interrupt")) {
            group.interrupt = *interrupt != 0;
        }
        priorityGroups.push_back(group);
    }
    return priorityGroups;
}

void Game::initTables() {
    auto &twoDas = _services.resource.twoDas;
    const bool tsl = isTSL();

    // TSL's table suffixes its colour columns with _pc.
    auto effects = getRequiredTwoDA(twoDas, "videoeffects");
    _videoEffects.clear();
    for (int row = 0; row < effects->getRowCount(); ++row) {
        VideoEffectRow effect;
        effect.scanNoise = effects->getInt(row, "enablescannoise") != 0;
        effect.saturation = effects->getInt(row, "enablesaturation") != 0;
        effect.clairvoyance = effects->getInt(row, "enableclairvoyance") != 0 ||
                              effects->getInt(row, "enableclairvoyancefull") != 0;
        effect.forceSight = effects->getInt(row, "enableforcesight") != 0;
        effect.fury = effects->getInt(row, "enablefury");
        effect.modulation = glm::vec3(
            effects->getFloat(row, tsl ? "modulationred_pc" : "modulationred"),
            effects->getFloat(row, tsl ? "modulationgreen_pc" : "modulationgreen"),
            effects->getFloat(row, tsl ? "modulationblue_pc" : "modulationblue"));
        effect.saturationAmount = effects->getFloat(row, tsl ? "saturation_pc" : "saturation");
        _videoEffects.push_back(effect);
    }

    auto tokens = getRequiredTwoDA(twoDas, "stringtokens");
    _stringTokens.clear();
    for (int row = 0; row < tokens->getRowCount(); ++row) {
        StringTokenRow token;
        for (int i = 0; i < kStringTokenStrRefCount; ++i) {
            token.strRefs[i] = tokens->getInt(row, "strref" + std::to_string(i + 1), -1);
        }
        token.defaultStrRef = tokens->getInt(row, "default", -1);
        token.action = tokens->getInt(row, "actioncode", -1);
        _stringTokens.emplace(tokens->getString(row, "token"), token);
    }
    initInputEvents();

    // Each game reads its own message columns; the pages run while the table
    // has a column for them.
    auto tutorials = getRequiredTwoDA(twoDas, "tutorial");
    const std::string messagePrefix = tsl ? "Message_PC" : "Message";
    const std::string controllerPrefix = tsl ? "Message_Xbox" : messagePrefix;
    std::vector<std::string> messageColumns;
    std::vector<std::string> controllerColumns;
    for (int page = 0;; ++page) {
        auto column = messagePrefix + std::to_string(page);
        if (tutorials->getColumnIndex(column) == -1) {
            break;
        }
        auto controllerColumn = controllerPrefix + std::to_string(page);
        controllerColumns.push_back(tutorials->getColumnIndex(controllerColumn) != -1 ? std::move(controllerColumn) : column);
        messageColumns.push_back(std::move(column));
    }
    _tutorials.clear();
    for (int row = 0; row < tutorials->getRowCount(); ++row) {
        TutorialRow tutorial;
        for (const auto &column : messageColumns) {
            tutorial.messages.push_back(tutorials->getIntOpt(row, column));
        }
        for (const auto &column : controllerColumns) {
            tutorial.controllerMessages.push_back(tutorials->getIntOpt(row, column));
        }
        tutorial.icon = tutorials->getString(row, "Icon");
        _tutorials.push_back(std::move(tutorial));
    }

    auto feedback = getRequiredTwoDA(twoDas, "feedbacktext");
    _feedbackTexts.clear();
    for (int row = 0; row < feedback->getRowCount(); ++row) {
        _feedbackTexts.push_back(feedback->getIntOpt(row, "strref"));
    }

    // What the lab station makes, which the workbench leaves out of its
    // breakdown. A missing table, as in KotOR, has no rows.
    _chemicalCreate = tsl ? twoDas.get("chemicalcreate") : nullptr;
    if (!_chemicalCreate) {
        _chemicalCreate = TwoDA::Builder().build();
    }

    // A missing gender table has no rows.
    _genderLetters.clear();
    if (auto genders = twoDas.get("gender")) {
        for (int row = 0; row < genders->getRowCount(); ++row) {
            const auto letter = genders->getString(row, "GENDER");
            _genderLetters.push_back(letter.empty() ? std::nullopt : std::optional<char>(letter.front()));
        }
    }

    _trapTypes = Trap::readTypes(twoDas);

    _services.audio.mixer.setPriorityGroups(readPriorityGroups(twoDas, tsl));
    // Music, ambience and speech stream; the rest play on positional or 2D
    // voices.
    _services.audio.mixer.setStreamedGroups({kStingerSoundGroup,
                                             kMusicSoundGroup,
                                             kAreaWideAmbientSoundGroup,
                                             kLoopingPositionalAmbientSoundGroup,
                                             kPlayerChatSoundGroup,
                                             kNonPlayerChatSoundGroup,
                                             kLargeCreatureVocalizationSoundGroup,
                                             kCreatureVocalizationSoundGroup,
                                             kBarkSoundGroup});
    _services.audio.mixer.setDryGroups({kBarkSoundGroup});
    _services.audio.mixer.setAmbientGroups({kAreaWideAmbientSoundGroup, kSingleShotGlobalSoundGroup});
    _services.audio.mixer.setObstructionTest([this](const glm::vec3 &source, const glm::vec3 &listener) {
        auto module = _module;
        auto area = module ? module->area() : nullptr;
        return area ? area->soundObstruction(source, listener) : 0.0f;
    });
    _areaMusic.init(isTSL());
    if (isTSL()) {
        _areaMusic.setLoadMusicHandover([this](const std::string &resRef) {
            return takeLoadMusic(resRef);
        });
    }

    // TSL takes its story hints from a table of their own.
    auto screenHints = getRequiredTwoDA(twoDas, "loadscreenhints");
    if (tsl) {
        auto storyHints = getRequiredTwoDA(twoDas, "loadstoryhints");
        _loadScreenHints.load(*screenHints, std::cref(*storyHints));
    } else {
        _loadScreenHints.load(*screenHints, std::nullopt);
    }

    _party.init();
    _journal.init();
}

std::optional<int> Game::feedbackTextStrRef(int row) const {
    return row >= 0 && row < static_cast<int>(_feedbackTexts.size()) ? _feedbackTexts[row] : std::nullopt;
}

std::optional<char> Game::itemModelGenderLetter() const {
    const auto leader = _party.getLeader();
    if (!leader) {
        return 'M';
    }
    const auto row = static_cast<size_t>(leader->gender());
    return row < _genderLetters.size() ? _genderLetters[row] : std::nullopt;
}

const TrapTypeRow &Game::trapType(int type) const {
    static const TrapTypeRow kBlankType;
    return type >= 0 && type < static_cast<int>(_trapTypes.size()) ? _trapTypes[type] : kBlankType;
}

static constexpr int kQuestEntryAddedStrRef = 32296;

void Game::initJournalNotifications() {
    _journal.setOnQuestChanged([this](const Journal::EntryChange &change) {
        // The journal row comes with the notice of a new or completed quest.
        submitStatusSummary(StatusSummaryCategory::Journal);
        _statusSummary.submitQuestSound(change.end);
        // A quest's experience is rounded to the nearest point and kept within
        // int range; anything below one point, NaN included, gives nothing.
        // In KotOR a quest a script sets gives it with no status summary line.
        const float xp = _journal.plotXP(change.plotIndex) * change.xpPercentage + 0.5f;
        if (xp >= 1.0f) {
            _party.awardXP(experienceInRange(xp), !isTSL() && change.fromScript ? XPSource::Script : XPSource::Plot);
        }
        // Messages' feedback names the quest.
        _messageLog.add(MessageLog::kFeedbackMessageType, MessageLog::Style::Normal,
                        _services.resource.strings.getText(kQuestEntryAddedStrRef) + " " + change.name);
    });
    _journal.setClock([this]() { return std::pair<uint32_t, uint32_t>(worldTimeDay(), worldTimeOfDay()); });
}

void Game::registerConsoleCommand(std::string name, std::string description, ConsoleCommandHandler handler) {
    static const std::set<std::string> cheatCommands {
        "playanim", "warp", "kill", "additem", "givexp", "givegold",
        "spawncreature", "spawncompanion", "setfaction", "setposition",
        "professionaltools", "killroom", "setability", "setskill",
        "addfeat", "removefeat", "addspell", "removespell",
        "castspellatobject", "opendoor", "closedoor",
        "giveitem", "heal", "invulnerability", "whereami", "dancedancemalak"};
    bool marksCheatUsed = cheatCommands.count(name) != 0;
    _console.registerCommand(
        name, description,
        [this, handler, marksCheatUsed](const ConsoleArgs &args) {
            (this->*handler)(args);
            if (marksCheatUsed) {
                _cheatUsed = true;
            }
        });
}

void Game::initConsole() {
    registerConsoleCommand("info", "information on selected object", &Game::consoleInfo);
    registerConsoleCommand("listglobals", "list global variables", &Game::consoleListGlobals);
    registerConsoleCommand("listlocals", "list local variables", &Game::consoleListLocals);
    registerConsoleCommand("runscript", "run script", &Game::consoleRunScript);
    registerConsoleCommand("listanim", "list animations of selected object", &Game::consoleListAnim);
    registerConsoleCommand("playanim", "play animation on selected object", &Game::consolePlayAnim);
    registerConsoleCommand("warp", "warp to a module", &Game::consoleWarp);
    registerConsoleCommand("camera", "select camera (free)", &Game::consoleCamera);
    registerConsoleCommand("campos", "set free camera position", &Game::consoleCamPos);
    registerConsoleCommand("camlook", "aim free camera at a point", &Game::consoleCamLook);
    registerConsoleCommand("camstatus", "print free camera viewpoint commands", &Game::consoleCamStatus);
    registerConsoleCommand("openmenu", "open the main menu or an in-game menu tab", &Game::consoleOpenMenu);
    registerConsoleCommand("openchargen", "open a character-generation screen", &Game::consoleOpenCharacterGeneration);
    registerConsoleCommand("skipmovie", "skip the active movie", &Game::consoleSkipMovie);
    registerConsoleCommand("showbark", "show a timed HUD bark message", &Game::consoleShowBark);
    registerConsoleCommand("showpopup", "show the confirmation popup with an optional icon", &Game::consoleShowPopup);
    registerConsoleCommand("showgallerymode", "open a deterministic gameplay-mode gallery fixture", &Game::consoleShowGalleryMode);
    registerConsoleCommand("graphics", "toggle 3D scene rendering: graphics on|off", &Game::consoleGraphics);
    registerConsoleCommand("seed", "reseed the shared random generator: seed <number>", &Game::consoleSeed);
    registerConsoleCommand("showhud", "open the third-person gameplay HUD for a scripted capture", &Game::consoleShowHUD);
    registerConsoleCommand("showtransition", "show an area-transition banner for a scripted capture", &Game::consoleShowTransition);
    registerConsoleCommand("opencontainer", "open the container screen on the party leader for a scripted capture", &Game::consoleOpenContainer);
    registerConsoleCommand("selectdialogoption", "select a dialog option without activating it for a scripted capture", &Game::consoleSelectDialogOption);
    registerConsoleCommand("kill", "kill selected object", &Game::consoleKill);
    registerConsoleCommand("additem", "add item to selected object", &Game::consoleAddItem);
    registerConsoleCommand("givexp", "give experience to selected creature", &Game::consoleGiveXP);
    registerConsoleCommand("givegold", "give credits to the party", &Game::consoleGiveGold);
    registerConsoleCommand("giveitem", "give an item to the party", &Game::consoleGiveItem);
    registerConsoleCommand("heal", "fully heal and revive the party leader", &Game::consoleHeal);
    registerConsoleCommand("invulnerability", "toggle god mode for the party", &Game::consoleInvulnerability);
    registerConsoleCommand("whereami", "print the module and the party leader's position", &Game::consoleWhereAmI);
    if (!isTSL()) {
        registerConsoleCommand("dancedancemalak", "turn on the cheat that GetCheatCode(0) answers", &Game::consoleDanceDanceMalak);
    }
    registerConsoleCommand("explain", "list the sources holding a resource, the one in use first: explain <resref.ext>", &Game::consoleExplain);
    registerConsoleCommand("logsev", "print the log levels, or replace them from a spec: logsev [info,script=debug]", &Game::consoleLogSeverity);
    registerConsoleCommand("showaabb", "toggle rendering AABB", &Game::consoleShowAABB);
    registerConsoleCommand("showwalkmesh", "toggle rendering walkmesh", &Game::consoleShowWalkmesh);
    registerConsoleCommand("showtriggers", "toggle rendering triggers", &Game::consoleShowTriggers);
    registerConsoleCommand("spawncreature", "spawn a creature", &Game::consoleSpawnCreature);
    registerConsoleCommand("spawncompanion", "spawn a companion", &Game::consoleSpawnCompanion);
    registerConsoleCommand("addavailablenpc", "add an NPC to the party selection roster", &Game::consoleAddAvailableNpc);
    registerConsoleCommand("selectobjectbyid", "select an object by id", &Game::consoleSelectObjectById);
    registerConsoleCommand("selectobjectbytag", "select an object by tag", &Game::consoleSelectObjectByTag);
    registerConsoleCommand("selectleader", "select the party leader", &Game::consoleSelectLeader);
    registerConsoleCommand("setfaction", "change faction of a creature", &Game::consoleSetFaction);
    registerConsoleCommand("setposition", "change position of a creature", &Game::consoleSetPosition);
    registerConsoleCommand("professionaltools", "add various combat items to the inventory", &Game::consoleProfessionalTools);
    registerConsoleCommand("killroom", "kill all hostile creatures in a room of the selected object", &Game::consoleKillRoom);
    registerConsoleCommand("autoskipenable", "enable auto-skip for conversations", &Game::consoleAutoSkipEnable);
    registerConsoleCommand("autoskipentries", "add a sequence of entries to skip", &Game::consoleAutoSkipEntries);
    registerConsoleCommand("autoskipreplies", "add a sequence of replies to pick", &Game::consoleAutoSkipReplies);
    registerConsoleCommand("startconversation", "start a conversation with the selected object or a DLG resref", &Game::consoleStartConversation);
    registerConsoleCommand("cutsceneattack", "attack an object by id with a pre-determined animation and result", &Game::consoleCutsceneAttack);
    registerConsoleCommand("setability", "set ability value (strength, dexterity, etc.)", &Game::consoleSetAbility);
    registerConsoleCommand("setskill", "set skill value (computer use, repair, etc.)", &Game::consoleSetSkill);
    registerConsoleCommand("addfeat", "add feat by type", &Game::consoleAddOrRemoveFeat);
    registerConsoleCommand("removefeat", "remove feat by type", &Game::consoleAddOrRemoveFeat);
    registerConsoleCommand("addspell", "add spell by type", &Game::consoleAddOrRemoveSpell);
    registerConsoleCommand("removespell", "remove spell by type", &Game::consoleAddOrRemoveSpell);
    registerConsoleCommand("castspellatobject", "cast spell at object", &Game::consoleCastSpellAtObject);
    registerConsoleCommand("opendoor", "open a selected door object", &Game::consoleOpenCloseDoor);
    registerConsoleCommand("closedoor", "close a selected door object", &Game::consoleOpenCloseDoor);
    registerConsoleCommand("listgames", "list savegames", &Game::consoleListGames);
    registerConsoleCommand("loadgame", "load a savegame", &Game::consoleLoadGame);
    registerConsoleCommand("savegame", "save to a semantic slot", &Game::consoleSaveGame);
    registerConsoleCommand("startpazaak", "start a development Pazaak match", &Game::consoleStartPazaak);
    registerConsoleCommand("showpath", "show debug overlay for pathfinding", &Game::consoleShowPath);

    if (_options.game.developer) {
        registerConsoleCommand("minigameinfo", "print minigame metadata for current area", &Game::consoleMiniGameInfo);
        registerConsoleCommand("swoopstate", "print the state of the running swoop race", &Game::consoleSwoopState);
        registerConsoleCommand("startswooprace", "start the swoop race of the current module, or start it again", &Game::consoleStartSwoopRace);
        registerConsoleCommand("startturret", "enter the turret minigame for the current area", &Game::consoleStartTurret);
        registerConsoleCommand("startturretgame", "enter a turret module from the current one and auto-start the minigame", &Game::consoleStartTurretGame);
        registerConsoleCommand("stopturret", "exit the turret minigame", &Game::consoleStopTurret);
        registerConsoleCommand("turretstate", "print the current turret aim/health/enemy state", &Game::consoleTurretState);
        registerConsoleCommand("finishturret", "deal the turret's remaining enemies, or that many, a hit that takes all their hit points", &Game::consoleFinishTurret);
        registerConsoleCommand("turretaim", "aim the turret at a pitch and yaw in degrees", &Game::consoleTurretAim);
        registerConsoleCommand("turretfire", "press the turret's trigger once", &Game::consoleTurretFire);
        registerConsoleCommand("showimgui", "open imgui demo", &Game::consoleShowImGui);
    }
}

std::shared_ptr<Spell> Game::getSpell(SpellType type) const {
    return _services.game.spells.get(type);
}

void Game::initLocalServices() {
    auto routines = std::make_unique<Routines>(_gameId, this, &_services);
    routines->init();
    _routines = std::move(routines);

    _scriptRunner = std::make_unique<ScriptRunner>(*_routines, _services.resource.scripts);

    if (!_saveSeams.captureScreenshot) {
        _saveSeams.captureScreenshot = [this]() {
            return captureSaveScreenshot();
        };
    }

    _map = std::make_unique<Map>(*this, _services);
}

void Game::setSceneSurfaces() {
    const graphics::SurfaceSet walkable(_services.game.surfaces.getWalkableSurfaces());
    const graphics::SurfaceSet walkcheck(_services.game.surfaces.getWalkcheckSurfaces());
    const graphics::SurfaceSet lineOfSight(_services.game.surfaces.getLineOfSightSurfaces());
    const graphics::SurfaceSet camera(_services.game.surfaces.getCameraSurfaces());
    for (auto &name : _services.scene.graphs.sceneNames()) {
        auto &scene = _services.scene.graphs.get(name);
        scene.setWalkableSurfaces(walkable);
        scene.setWalkcheckSurfaces(walkcheck);
        scene.setLineOfSightSurfaces(lineOfSight);
        scene.setCameraSurfaces(camera);
    }
}

// Whether a wait of \p length real microseconds from \p start goes on at
// \p now; a wait that has run out is forgotten.
static bool waitGoesOn(std::optional<uint64_t> &start, uint64_t now, uint64_t length) {
    if (start && now - *start >= length) {
        start.reset();
    }
    return start.has_value();
}

// Either Shift is the alternate actions key.
static bool isAlternateActionsKey(input::KeyCode key) {
    return key == input::KeyCode::LeftShift || key == input::KeyCode::RightShift;
}

// A stick or a trigger moved less than this share of the way may only be worn.
static constexpr float kGamepadUseTilt = 0.25f;

// The screen's pixels the mouse has to move before it takes the pointer back
// from a controller. A mouse at rest can jitter, and the pointer moved for a
// screen comes back as the mouse's own move there.
static constexpr int kMouseUseDistance = 3;

// A place past every control, those a layout keeps off the screen too.
static const glm::ivec2 kPointerAway {-100000, -100000};

glm::ivec2 Game::pointerForOpening() const {
    return isPointerIdle() ? kPointerAway : pointerPosition();
}

void Game::tellPointerAt(glm::ivec2 position) {
    if (relativeMouseMode()) {
        return;
    }
    const auto motion = input::Event::newMouseMotion(input::MouseMotionEvent {position.x, position.y, 0.0f, 0.0f});
    auto &tooltip = _services.gui.guis.tooltip();
    tooltip.beginPointerMove();
    // A box keeps the pointer from the screen under it, but not from leaving.
    auto popup = topShownPopup();
    if (popup) {
        popup->handle(motion);
    }
    if (auto gui = getScreenGUI(); gui && (!popup || position == kPointerAway)) {
        gui->handle(motion);
    }
    tooltip.endPointerMove();
}

// The keys that are for the system rather than the game tell nothing of what
// the player plays with. Among them are those KeyCode does not name, as the
// volume's.
static bool isSystemKey(input::KeyCode key) {
    static constexpr int kNoCharacter = 1 << 30;
    const auto isFrom = [key](input::KeyCode first, input::KeyCode last) { return key >= first && key <= last; };
    switch (key) {
    case input::KeyCode::CapsLock:
    case input::KeyCode::PrintScreen:
    case input::KeyCode::ScrollLock:
    case input::KeyCode::LeftAlt:
    case input::KeyCode::RightAlt:
    case input::KeyCode::LeftGUI:
    case input::KeyCode::RightGUI:
        return true;
    default:
        return (static_cast<int>(key) & kNoCharacter) != 0 && key != input::KeyCode::KeypadComma &&
               !isFrom(input::KeyCode::F1, input::KeyCode::KeypadPeriod) &&
               !isFrom(input::KeyCode::F13, input::KeyCode::F15) &&
               !isFrom(input::KeyCode::LeftControl, input::KeyCode::RightShift);
    }
}

// A controller takes the pointer off whatever it was on, but not off a control
// the mouse holds. A click or a turn of the wheel finds it back there.
void Game::followDeviceUse(const input::Event &event) {
    switch (event.type) {
    case input::EventType::GamepadAxisMotion:
        if (std::abs(event.gamepadAxisMotion.value) < kGamepadUseTilt) {
            return;
        }
        [[fallthrough]];
    case input::EventType::GamepadButtonDown:
        if (!_idlePointer) {
            _idlePointer = pointerPosition();
            if (!_leftButtonHeld) {
                tellPointerAt(kPointerAway);
            }
        } else if (_creptPointer) {
            _idlePointer = _creptPointer;
        }
        _creptPointer.reset();
        setControllerInUse(true);
        return;
    case input::EventType::MouseMotion:
        if (!_idlePointer) {
            setControllerInUse(false);
        } else if (std::abs(event.motion.x - _idlePointer->x) > kMouseUseDistance ||
                   std::abs(event.motion.y - _idlePointer->y) > kMouseUseDistance) {
            _idlePointer.reset();
            setControllerInUse(false);
        } else {
            _creptPointer = glm::ivec2(event.motion.x, event.motion.y);
        }
        return;
    case input::EventType::MouseButtonDown:
    case input::EventType::MouseWheel:
        if (std::exchange(_idlePointer, std::nullopt)) {
            tellPointerAt(pointerPosition());
        }
        setControllerInUse(false);
        return;
    case input::EventType::KeyDown:
        if (!isSystemKey(event.key.code)) {
            setControllerInUse(false);
        }
        return;
    default:
        return;
    }
}

void Game::setControllerConnected(bool connected) {
    _controllerConnected = connected;
    if (!connected) {
        _idlePointer.reset();
        setControllerInUse(false);
    }
}

void Game::setControllerInUse(bool inUse) {
    if (_controllerInUse == inUse) {
        return;
    }
    _controllerInUse = inUse;
    loadTooltips();
}

bool Game::usesControllerScreens() const {
    const auto screens = _options.game.controllerScreens;
    return screens == ControllerScreens::Always || (screens == ControllerScreens::InUse && _controllerInUse);
}

// The mouse buttons act as the player has them.
bool Game::handle(const input::Event &event) {
    followDeviceUse(event);
    const bool gamepad = event.type == input::EventType::GamepadButtonDown || event.type == input::EventType::GamepadButtonUp ||
                         event.type == input::EventType::GamepadAxisMotion;
    // What takes up another device finds the screens made for it, so that a
    // menu opens in its layout. A click is for what was there as it was made,
    // and the title screen, where a controller's first press would choose what
    // had not been lit, is only changed by it.
    if (event.type != input::EventType::MouseButtonDown && updateControllerLayouts() && gamepad && _screen == Screen::MainMenu) {
        _gamepads.handle(event);
        _gamepadRepeat.reset();
        return true;
    }
    // Pressing a Shift holds the alternate actions key and releasing one lets
    // it go. A press counts only in the input classes whose keymap column
    // takes the Shift's event, the menus' while a menu, the credits or a popup
    // has the keys, and a release in all of them.
    if (event.type == input::EventType::KeyUp && isAlternateActionsKey(event.key.code)) {
        _alternateActionsHeld = false;
    } else if (event.type == input::EventType::KeyDown && isAlternateActionsKey(event.key.code) &&
               inputClassTakesKey(event.key.code, _inputClass)) {
        _alternateActionsHeld = true;
    }
    if (gamepad) {
        return handleGamepad(event);
    }
    // With the mouse buttons reversed, each acts as the other.
    const bool button = event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp;
    if (button && _options.game.mouse.reverseButtons &&
        (event.button.button == input::MouseButton::Left || event.button.button == input::MouseButton::Right)) {
        input::Event reversed = event;
        reversed.button.button = event.button.button == input::MouseButton::Left ? input::MouseButton::Right : input::MouseButton::Left;
        return handleInput(reversed);
    }
    // The pointer is on the control the screens shown find under it, or on
    // none; a move no screen follows starts the tooltip's wait again.
    if (event.type == input::EventType::MouseMotion) {
        // Nothing follows a pointer that a controller has hidden. The camera
        // still turns by the mouse.
        if (isPointerIdle() && !relativeMouseMode()) {
            return true;
        }
        auto &tooltip = _services.gui.guis.tooltip();
        tooltip.beginPointerMove();
        const bool taken {handleInput(event)};
        tooltip.endPointerMove();
        return taken;
    }
    return handleInput(event);
}

bool Game::isPlayerInputHeld() const {
    return _playerInputBlocked || (_module && _module->area() && _module->area()->transitionPending());
}

bool Game::handleInput(const input::Event &event) {
    // While the player's input is held, by a conversation handed to the player
    // character or by a pending area transition, only releases pass, except to
    // a movie, which takes the input while it plays.
    if (isPlayerInputHeld() && !_movie && event.type != input::EventType::KeyUp &&
        event.type != input::EventType::MouseButtonUp) {
        return true;
    }
    // The left button's state follows its every press and release, before any
    // screen takes them.
    if ((event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp) &&
        event.button.button == input::MouseButton::Left) {
        _leftButtonHeld = event.type == input::EventType::MouseButtonDown;
        // The release of a press used up reaches nothing, whatever has come
        // on screen meanwhile.
        if (std::exchange(_leftPressUsedUp, false) && !_leftButtonHeld) {
            _pointer->setPressed(false);
            return true;
        }
    }
    // A minigame hears of every key let go as well, whatever is open over it:
    // the key is no longer held once it closes.
    if (event.type == input::EventType::KeyUp) {
        if (_turret.isActive()) {
            _turret.handle(event);
        } else if (_swoopRace.isActive()) {
            _swoopRace.handle(event);
        }
    }
    // In KotOR the right button's every press and release starts and ends the
    // mouse-look hold, whatever screen takes them.
    if (!isTSL() &&
        (event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp) &&
        event.button.button == input::MouseButton::Right) {
        _mouseLookHeld = event.type == input::EventType::MouseButtonDown;
    }
    // So does the release of a look-about key, in both games.
    if (event.type == input::EventType::KeyUp && isLookAboutKey(event.key.code)) {
        _mouseLookHeld = false;
    }
    // Letting the tooltips key go ends its hold, whatever takes the keys.
    if (event.type == input::EventType::KeyUp && _tooltipsInstant &&
        isInputEventKey(InputEvents::tooltips, event.key.code)) {
        setTooltipInstantMode(false);
    }
    if (_movie) {
        return handleMovieInput(event);
    }
    if (_credits) {
        _credits->handle(event);
        return true;
    }
    // While a key is being bound, the keyboard's keys and a controller's
    // buttons go to the binding alone, unless a message box is up.
    if (_keyCapture && !topShownPopup() && (event.type == input::EventType::KeyDown || event.type == input::EventType::KeyUp)) {
        if (event.type == input::EventType::KeyDown && !event.key.repeat) {
            auto capture = _keyCapture;
            capture(event.key.code);
        }
        return true;
    }
    // The tooltips key shows tooltips at once while it is held, on the
    // screens of a module, in the input classes whose keymap column takes it,
    // play's while a conversation waits for its first line, and goes on to
    // whatever else it is bound to or the screen does with it. The developer's
    // chord on it is the developer's.
    const bool tooltipsKeyDown {event.type == input::EventType::KeyDown && !event.key.repeat &&
                                !(_options.game.developer && isDeveloperOverlayChord(event.key))};
    if (tooltipsKeyDown && isInputEventKey(InputEvents::tooltips, event.key.code) && _module &&
        inputClassTakesKey(event.key.code, _inputClass)) {
        setTooltipInstantMode(true);
    }
    // The message box on top takes the input first.
    if (ConfirmPopup *popup = topShownPopup()) {
        // The drawn pointer keeps following the mouse while the popup takes
        // the input.
        if (event.type == input::EventType::MouseMotion) {
            _pointer->setPosition({event.motion.x, event.motion.y});
        } else if ((event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp) &&
                   event.button.button == input::MouseButton::Left) {
            _pointer->setPressed(event.type == input::EventType::MouseButtonDown);
        }
        popup->handle(event);
        return true;
    }
    // A key bound to one of play's events reaches play only in the input
    // classes that take that event.
    if (event.type == input::EventType::KeyDown && playTakesKeys() && !inputClassTakesKey(event.key.code, _inputClass)) {
        return false;
    }

    switch (event.type) {
    case input::EventType::KeyDown:
        if (handleKeyDown(event.key)) {
            return true;
        }
        break;
    case input::EventType::MouseMotion:
        if (handleMouseMotion(event.motion)) {
            return true;
        }
        break;
    case input::EventType::MouseButtonDown:
        if (handleMouseButtonDown(event.button)) {
            return true;
        }
        break;
    case input::EventType::MouseButtonUp:
        if (handleMouseButtonUp(event.button)) {
            return true;
        }
        break;
    default:
        break;
    }

    if (!_movie) {
        auto gui = getScreenGUI();
        // While the mouse turns the camera, the screen does not follow the
        // pointer.
        const bool turning {event.type == input::EventType::MouseMotion && relativeMouseMode()};
        // A conversation that has given play its pointer back leaves a
        // button to the HUD where none of its own controls is under the
        // pointer.
        const bool button {event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseButtonUp};
        const auto hudUnderPointer = [this]() {
            return conversationGivesInputToPlay() && isHUDShown() && !isPointerOnConversation();
        };
        if (button && hudUnderPointer() && _hud->handle(event)) {
            return true;
        }
        // A key that changes the in-game menu's page is not the page's, though
        // it may be bound to one that moves in it, unless a box is over the
        // page. A controller's West and North go to the page first, whose own
        // buttons they click.
        const bool pageFirst {event.type == input::EventType::KeyDown &&
                              (event.key.gamepadKey == input::KeyCode::GamepadWest || event.key.gamepadKey == input::KeyCode::GamepadNorth)};
        if (!pageFirst && event.type == input::EventType::KeyDown && _screen == Screen::InGameMenu && isMenuPageKey(event.key.code) &&
            !_inGame->isPageCovered()) {
            handleMenuKey(event.key);
            return true;
        }
        if (gui && !turning && gui->handle(event)) {
            return true;
        }
        // The game speed keys act once the screen has declined them, so that
        // they can be typed into a text box.
        const bool keyDown = event.type == input::EventType::KeyDown;
        if (keyDown && handleGameSpeedKey(event.key)) {
            return true;
        }
        // The menu key reaches the in-game menu once its page has declined
        // it.
        switch (_screen) {
        case Screen::InGame: {
            if (keyDown && handleMenuKey(event.key)) {
                return true;
            }
            if (_party.handle(event)) {
                return true;
            }
            auto camera = getActiveCamera();
            if (camera && camera->handle(event)) {
                return true;
            }
            if (_module->handle(event)) {
                return true;
            }
            break;
        }
        case Screen::InGameMenu:
            if (keyDown && handleMenuKey(event.key)) {
                return true;
            }
            break;
        case Screen::Conversation: {
            // Until the first line is spoken, and once the conversation has
            // given them back, play keeps its interface and keys, until that
            // line its mouse look too, but not the menu keys; the world takes
            // no clicks and no hover.
            const bool givesInput {conversationGivesInputToPlay()};
            if (!conversationWaitsToSpeak() && !givesInput) {
                break;
            }
            // Once it has given play its input back, the HUD takes the
            // pointer only where none of the conversation's controls is.
            const bool hudTakes {givesInput ? hudUnderPointer() : _cameraType == CameraType::ThirdPerson && isHUDShown()};
            if (hudTakes && !turning && _hud->handle(event)) {
                return true;
            }
            if (_party.handle(event)) {
                return true;
            }
            auto camera = getActiveCamera();
            if (camera && camera->handle(event)) {
                return true;
            }
            const bool key = keyDown || event.type == input::EventType::KeyUp;
            if (key && _module->handle(event)) {
                return true;
            }
            break;
        }
        case Screen::SwoopRace:
            if (_swoopRace.handle(event)) {
                return true;
            }
            break;
        case Screen::Turret:
            if (_turret.handle(event)) {
                return true;
            }
            break;
        default:
            break;
        }
    }

    return false;
}

bool Game::consumeTimingDiscontinuity() {
    bool discontinuity = _timingDiscontinuity;
    _timingDiscontinuity = false;
    return discontinuity;
}

std::optional<glm::ivec2> Game::consumePointerWarp() {
    auto warp = _pointerWarp;
    _pointerWarp.reset();
    return warp;
}

// The patterns wait where they are while the screen fades or is black.
bool Game::fadeHoldsRumble() const {
    return _globalFade.obscuring() || _globalFade.fading();
}

glm::vec2 Game::rumbleStrength() const {
    if (_movie || isTransitionPending() || !runsWorld(_screen, _containerPausesArea) || holdsWorld() || fadeHoldsRumble()) {
        return glm::vec2 {0.0f};
    }
    return 0.01f * _options.game.rumble * _rumble.strength();
}

void Game::playRumbleNear(const RumbleCue &cue, const glm::vec3 &position) {
    const auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    // A conversation is felt from where it is heard, as its camera may be far
    // from the leader.
    const glm::vec3 from = isConversationActive() ? _services.audio.context.listenerPosition() : leader->position();
    // It is as strong as it gets to half as far, and fades from there on.
    const float distance = glm::distance(position, from);
    if (distance < cue.cutoff) {
        _rumble.play(cue.pattern, std::min(1.0f, 2.0f * (1.0f - distance / cue.cutoff)));
    }
}

// The frame runs as play stood when it began, input handled before it
// included; a pause asked for during it is taken at its end.
void Game::update(float frameTime) {
    updateFrame(frameTime);
    applyPauseRequest();
    _worldWasHeld = holdsWorld();
    R_PROFILE_PLOT("creatures", _module && _module->area() ? _module->area()->getObjectsByType(ObjectType::Creature).size() : 0);
}

void Game::updateFrame(float frameTime) {
    // A transition waiting for its destination, or loading it a step a
    // frame, holds the world as a load does: none of the frame below runs.
    // The GUIs' clock runs on. The frame the wait ends in goes on, in the
    // module the load arrived in or the one it could not leave, and gives the
    // world none of the time the wait took.
    const float guiTime = frameTime;
    // The world's clock takes no step in a frame that does not get as far as
    // the world.
    _worldClockStep = 0.0f;
    if (_transition || _load) {
        if (continueTransition()) {
            // The area's music fades go on, as in a load's own frames.
            _areaMusic.updateMusicFade();
            _services.gui.guis.updateClock(guiTime * _deathTimeScale);
            return;
        }
        frameTime = 0.0f;
    }
    updateGamepadRepeat(frameTime);
    updateControllerLayouts();
    updateMouseLookPointer();
    // What the pointer is over is picked once a frame, after the frame's
    // mouse moves, and also while paused; not while play is off the screen
    // or under a message box. While a conversation waits for its first line
    // nothing is.
    if (_module && (_screen == Screen::InGame || conversationWaitsToSpeak()) && !_movie && !topShownPopup()) {
        _module->updateHover();
    }
    // The death sequence sets how fast the world, its presentation and the
    // fade run this frame. A pending end keeps the death GUI up while its
    // delay lasts, then returns to the main menu once the game is not over.
    updateDeathSequence();
    // The GUIs' clock, their pulses and cycling art, runs through pauses,
    // whatever the screen, and slows with the world under the sequel's
    // gameover panel.
    _services.gui.guis.updateClock(guiTime * _deathTimeScale);
    if (_endGamePending) {
        if (_endGameDelay <= 0.0f) {
            if (!_gameOver) {
                openMainMenu();
                return;
            }
        } else if (_showEndGameGui && !isDeathMessageDisplayed()) {
            displayDeathMessage();
        } else if (!isTSL()) {
            _endGameDelay -= frameTime * _gameSpeed * _deathTimeScale;
        }
    }
    // A movie runs from the frame after it is started, so the code that
    // started it carries on as if it had already finished, save a script that
    // waits for it. While it runs, the fade is frozen and takes no requests.
    _globalFade.setMovieOverride(static_cast<bool>(_movie));
    // Presentation advances once, before callbacks can replace its request.
    // The driver rebases frameTime after synchronous loading; movies suspend it.
    _globalFade.update(frameTime * _deathTimeScale);
    float dt = frameTime * _gameSpeed * _deathTimeScale;
    if (_movie) {
        _areaMusic.updateMusicFade();
        // A movie runs in real time, as its sound does, whatever the game's
        // speed.
        updateMovie(frameTime);
        return;
    }
    // Scripts that wait at a movie go on once no movie is left to play, and
    // the engine steps held for them after, before anything else the frame
    // does. One that starts another movie stops the frame there, as a movie
    // playing does.
    if (_scriptRunner) {
        _scriptRunner->resumeWaitingRuns();
        if (_scriptRunner->hasWaitingRuns()) {
            return;
        }
    }
    updateMusic(frameTime);

    // Requests made by scripts, console handlers or UI code in the previous
    // update execute only after those call stacks have unwound. This precedes
    // deferred module transition handling, so a save asked for with a
    // transition captures the source module first; a script's autosave waits
    // for the destination.
    updateScriptAutoSave();
    processPendingSave();

    // Pazaak's boxes that waited behind a box over them, as the window's
    // close question, show once nothing is over them, the one put aside
    // first.
    const bool pazaakScreen =
        _screen == Screen::PazaakWager || _screen == Screen::PazaakSetup || _screen == Screen::PazaakBoard;
    if (pazaakScreen && _pazaakSession && !_pazaakBoxes.empty() && !topShownPopup()) {
        showNextPazaakBox();
    }
    // A box over the board, a question or a result, holds it until it
    // closes.
    if (_screen == Screen::PazaakBoard && _pazaakSession && !topShownPopup()) {
        static constexpr float kPazaakOpponentEventDelay = 0.45f;
        if (_pazaakSession->advanceResultPresentation(dt)) {
            if (_pazaakBoard) {
                _pazaakBoard->refresh();
            }
            completePazaakIfReady();
        } else if (_pazaakSession && _pazaakSession->opponentStepDue()) {
            // Each paced step is due a delay after the one before, however
            // long the frame, until one opens a box or starts a result. A
            // step that became due since the last frame, as after the
            // player's End Turn at this frame's start, counts no time until
            // the next, so its wait is never short.
            if (_pazaakStepWasDue) {
                _pazaakOpponentEventElapsed += dt;
            }
            _pazaakStepWasDue = true;
            while (_pazaakSession && _pazaakSession->opponentStepDue() && !topShownPopup() &&
                   _pazaakOpponentEventElapsed >= kPazaakOpponentEventDelay) {
                _pazaakOpponentEventElapsed -= kPazaakOpponentEventDelay;
                const PazaakOpponentEvent event = _pazaakSession->advanceOpponentEvent();
                if (event == PazaakOpponentEvent::None) {
                    break;
                }
                if (_pazaakBoard) {
                    _pazaakBoard->showOpponentEvent(event);
                    _pazaakBoard->refresh();
                }
                completePazaakIfReady();
            }
        }
        // While no step is due, as on the player's own turn, the wait starts
        // afresh, so the next step waits the whole delay.
        if (_pazaakSession && !_pazaakSession->opponentStepDue()) {
            _pazaakOpponentEventElapsed = 0.0f;
            _pazaakStepWasDue = false;
        }
    }

    // The frame's time is the world's unless a pause or a menu held the world
    // as the last frame ended.
    float worldTime = _worldWasHeld ? 0.0f : frameTime;
    // A transition's movies play before its module is loaded, as a list of
    // their own.
    if (!_nextModule.empty()) {
        if (!_movieQueue.empty()) {
            playQueuedMovies();
        }
        const std::weak_ptr<Module> source = _module;
        if (!_movie && beginTransition()) {
            // The module waits with this frame not yet lived through. It
            // does so once it goes on, if the transition leaves it there.
            _worldTimeOwed += worldTime;
            return;
        }
        // The frame's time passed before the module it arrives in was there.
        if (source.lock() != _module) {
            dt = 0.0f;
            worldTime = 0.0f;
        }
    }
    // A menu opened since then holds the world before it has lived through
    // that time, which it does once it goes on. The cameras and the GUIs run
    // on meanwhile, by the frame's own time.
    const bool worldHeld = holdsWorld();
    if (worldHeld) {
        _worldTimeOwed += worldTime;
        worldTime = 0.0f;
    } else {
        worldTime += std::exchange(_worldTimeOwed, 0.0f);
    }
    const float worldDt = worldTime * _gameSpeed * _deathTimeScale;
    if (!fadeHoldsRumble()) {
        _rumble.update(worldDt);
    }
    advanceDialogGate(worldTime * _gameSpeed);
    _worldClockStep = _timeStopped ? 0.0f : worldDt;
    // Those a time stop leaves out of it as the frame begins go through the
    // frame, and the rest do not, though the stop may end within it.
    const auto movingInTimeStop = _timeStopped ? std::make_optional(_timeStopExclusions) : std::nullopt;
    _partyKilledAutoPauseDelay = std::max(0.0f, _partyKilledAutoPauseDelay - _worldClockStep);
    updateDeferredAutoPause(_worldClockStep);
    // Sounds wait while a movie runs and resume once the frame's module
    // transition, if any, has been made.
    _services.audio.mixer.setSoundsHeldForMovie(static_cast<bool>(_movie), nullptr);
    applySoundMode();
    // TSL ducks music and the ambients while a conversation is on.
    static const std::set<int> kDuckedSoundGroups {kAreaWideAmbientSoundGroup, kLoopingPositionalAmbientSoundGroup};
    _services.audio.mixer.setDucked(isTSL() && isConversationActive(), kDuckedSoundGroups);
    syncPartyCombatMode();
    syncEngineCameraMode();
    // Passive selection and the members' combat modes follow play's and free
    // look's input classes, whatever screen shows, while no fade runs.
    const bool selects {_inputClass == InputClass::Play || _inputClass == InputClass::FreeLook};
    if (_module && selects && _globalFade.opacity() <= 0.0f) {
        updatePassiveSelection(_worldClockStep);
        // Each member's party combat mode follows its own targets. Leaving the
        // mode lets the next enemy sighting count at once.
        for (int i = 0; i < _party.getSize(); ++i) {
            auto member = _party.getMember(i);
            if (!member) {
                continue;
            }
            const auto stored = std::dynamic_pointer_cast<Creature>(_party.members()[i].lastTarget.resolve());
            if (member->updatePartyCombatMode(stored.get(), i == 0 && isDeadTargetHoldRunning())) {
                _enemySightingHold = -1.0f;
            }
        }
        syncPartyCombatMode();
    }
    updateCamera(dt, worldDt);
    if (_module) {
        updateLeaderVideoEffect();
    }

    // A paused minigame stands still. The race's scripts end a swoop race.
    if (!_paused) {
        tickSwoopRace(worldDt);
    }

    // The module's scripts end a turret fight.
    if (_turret.isActive() && !_paused) {
        _turret.update(worldDt);
    }

    // A minigame has moved its camera, and the sounds it places, by now.
    updateListener();

    if (_module && _module->area()) {
        _party.updateFollowPath();
        _party.updateCompanionInfluence();
    }
    updateTemporaryDeath();
    updateHostileHilites(dt);

    bool updModule = !_movie && _module && runsWorld(_screen, _containerPausesArea);
    if (updModule && !_paused) {
        _floatingText.update(worldDt);
        _attackMashTime = std::max(0.0f, _attackMashTime - worldDt);
        // While time is stopped the world clock waits and only the excluded
        // objects' clock runs.
        if (_timeStopped) {
            advanceTimeStopClock(worldDt);
        } else {
            advanceWorldTime(worldDt);
        }
        advancePlayedTime(worldDt);
        // Projectiles in flight stand still while time is stopped. One set off
        // later in the frame sets off at its end, and flies from the next.
        if (_worldClockStep > 0.0f) {
            _services.game.projectiles.update(_worldClockStep, *this, _services);
        }
        // Inventory and equipped items are not necessarily area objects.
        // Refresh their readiness before scripts can query item talents.
        for (const auto &[id, object] : _objectById) {
            if (auto *item = dyn_cast<Item>(object.get())) {
                if (item->isRuntimeLive()) {
                    item->refreshSpellReadiness();
                }
            }
        }
        auto updatedModule = _module;
        auto generation = _runtimeSessionGeneration;
        updatedModule->update(worldDt);
        // A movie started in the update holds the rest of the world, and the
        // arrival, until it ends.
        auto current = [&]() {
            return _module == updatedModule && _runtimeSessionGeneration == generation && !_movie;
        };
        if (current()) {
            _party.runFollowerScripts(worldDt);
        }
        if (current()) {
            updatedModule->dispatchDueSavedEvents();
        }
        if (current()) {
            settleFadeArrival();
        }
    }
    // Due events are delivered on every frame the module is live, also while
    // the game is paused or a menu is open over it. Only the world clock
    // waits then, so what comes due is an event posted meanwhile with no delay.
    // While the world is held, creatures new to it still run their creation
    // script and every object its actions, with the clock stopped; an event
    // an action posts is delivered in the same frame.
    const bool moduleLive = updModule || (!_movie && _module && pausesWorld(_screen, _containerPausesArea));
    if (moduleLive && !(updModule && !_paused)) {
        auto heldModule = _module;
        auto generation = _runtimeSessionGeneration;
        auto current = [&]() {
            return _module == heldModule && _runtimeSessionGeneration == generation && !_movie;
        };
        heldModule->dispatchDueSavedEvents();
        if (holdsWorld() && current()) {
            heldModule->runObjectActions();
            if (current()) {
                heldModule->dispatchDueSavedEvents();
            }
        }
    }
    // The room view is redone on every frame the area is there to show,
    // paused, under a menu or in a conversation alike.
    if (_module && _module->area() && !_movie) {
        _module->area()->updateRoomVisibility();
    }
    // The party explores the map wherever it stands on every frame the module
    // is live. An action run while the world is held can still move a member.
    if (moduleLive && !_movie) {
        _module->area()->updateMapData();
    }
    // A companion brought into being outside the area, such as one the party
    // selection screen shows, runs its creation script on the next frame,
    // whether or not the world is paused.
    if (moduleLive && _module && !_movie) {
        _module->runSpawnScriptsOutsideArea();
    }
    // A movie started in this frame stops the frame there, as a movie playing
    // does.
    if (_movie) {
        return;
    }

    if (_screen == Screen::SwoopRace) {
        settleFadeArrival();
    }

    if (isConversationActive()) {
        clearPlayerHostileActions();
    }
    syncPartyCombatMode();
    commitTutorialWindow();
    // A conversation goes on under the container screen shown over it.
    if (isContainerOverConversation()) {
        _conversation->update(dt);
    }
    // While the main interface shows, in play or over a conversation, a
    // follower that can level up does so by itself rather than showing a mark.
    if (_screen == Screen::InGame) {
        _party.levelUpFollowersByThemselves();
    }
    // A conversation that waited under a menu goes on with the world.
    auto gui = getScreenGUI();
    if (gui) {
        R_PROFILE_ZONE("GUI update");
        gui->update(_screen == Screen::Conversation && !_paused ? worldDt : dt);
    }
    // A line the conversation took up in its update is shown through its own
    // camera in this frame, not through the one its last line had.
    if (_screen == Screen::Conversation || isContainerOverConversation()) {
        takeConversationCamera();
    }
    if (((conversationWaitsToSpeak() && _cameraType == CameraType::ThirdPerson) || conversationGivesInputToPlay()) && isHUDShown()) {
        _party.levelUpFollowersByThemselves();
        _hud->update(dt);
    }
    if ((_screen == Screen::Turret || _screen == Screen::SwoopRace) && _hud) {
        _hud->updateMinigamePause(dt);
    }
    if (_confirmPopup && _confirmPopup->isVisible()) {
        _confirmPopup->update(dt);
    }
    if (_datapadBox && _datapadBox->isVisible()) {
        _datapadBox->update(dt);
    }
    if (_tutorialPopup && _tutorialPopup->isVisible()) {
        _tutorialPopup->update(dt);
    }
    // A screen of another size takes the tooltips' panel made for it.
    if (_tooltipPanelScreenSize &&
        *_tooltipPanelScreenSize != glm::ivec2(_options.graphics.width, _options.graphics.height)) {
        loadTooltipPanel();
    }
    // The tooltip waits in real time, and not at all in free-look, while the
    // mouse turns the camera or while a controller is in use.
    if (!_freeLook && !isMouseLooking() && !isPointerIdle()) {
        _services.gui.guis.tooltip().update(frameTime);
    }
    // The credits run in real time and hold still while the game is paused.
    if (_credits) {
        if (!_paused) {
            _credits->update(frameTime);
        }
        if (_credits->isFinished()) {
            _credits.reset();
            giveBackInputClass(_creditsInputClass);
            // The evil ending, and its music, end with the credits.
            _evilEndingInProgress = false;
            if (_endingMusic) {
                _endingMusic->stop();
                _endingMusic.reset();
            }
        }
    }
    if (_exitQueryPending && !_movie && !_credits) {
        queryExit();
    }
    updateSoloModeQuery();
    tellAutoSaveFailure();
    // The models go through the time the world did, also in a frame in which
    // a script or an action opened a menu over it, or time was stopped.
    updateSceneGraph(dt, worldHeld ? std::nullopt : std::make_optional(worldDt), movingInTimeStop);
    if (!_paused) {
        updateDrawDebug(dt);
    }
    if (_showImGui) {
        updateImGui(dt);
    }
}

void Game::render() {
    _renderBegun = std::chrono::steady_clock::now();
    _pointer->beginFrame();
    if (_movie) {
        _movie->render();
    } else if (_transition) {
        // The loading picture alone, as a load's own frames draw it. A
        // picture that cannot be drawn gives the transition up, as one that
        // cannot be shown gives up a load, with the module still whole.
        try {
            if (!_transition->source.expired()) {
                renderLoadingPicture();
            }
            renderGamma();
            _transition->pictureShown = true;
        } catch (const std::exception &e) {
            error("Failed showing the loading picture for module '" + _transition->module + "': " + e.what(), LogChannel::Loading);
            dropScheduledTransition();
            endTransition();
        }
        return;
    } else if (isLoadBetweenSteps()) {
        // A load between two of its steps draws what its own frames do. Its
        // source is gone: a frame that cannot be drawn ends it where a step
        // that failed would, at the main menu.
        try {
            renderLoadingPicture();
            renderGamma();
        } catch (const std::exception &e) {
            failLoadBetweenSteps(e.what());
        }
        return;
    } else {
        renderScene();
        renderGUI();
    }
    renderGamma();
}

// A load's frames draw its picture and nothing else, so that neither a
// screen opened while the load runs nor the one it started from shows
// through. A loading screen that would not load leaves them empty.
void Game::renderLoadFrame() {
    if (_movie) {
        _movie->render();
    } else if (_loadPictureUp) {
        renderLoadingPicture();
    } else {
        renderGUI();
    }
    renderGamma();
}

void Game::renderLoadingPicture() {
    if (_loadScreen) {
        setGUIProjection();
        _loadScreen->render();
    }
}

// How often a frame is shown during a load: about thirty a second, enough for
// the bar to move smoothly. Work between two yields that runs longer than
// this is shown late; it is never interrupted.
static constexpr std::chrono::milliseconds kLoadFrameInterval {33};

namespace {

// The application is quitting; the load under way is given up.
class LoadAbandonedException : public std::runtime_error {
public:
    LoadAbandonedException() :
        std::runtime_error("the application is quitting") {
    }
};

} // namespace

// A frame is shown once the step that just ran, were it to run again, would
// take the load past the interval: each step is measured against what is left
// of it, so a run of small steps does not overshoot by all but one of them.
void Game::loadYield() {
    const auto now = std::chrono::steady_clock::now();
    const auto step = now - std::max(_lastLoadYield, _lastLoadFrame);
    _lastLoadYield = now;
    if (now - _lastLoadFrame + step < kLoadFrameInterval) {
        return;
    }
    presentLoadFrame();
}

void Game::loadProgress(int progress) {
    _loadScreenProgress = progress;
    loadYield();
}

// A game run without an engine, as the tests run one, has no frames to show.
void Game::presentLoadFrame() {
    if (!_loadFramePump) {
        return;
    }
    // The fades the area left behind go on while the next one loads.
    _areaMusic.updateMusicFade();
    const auto begun = std::chrono::steady_clock::now();
    // A save is written to its end: a frame it cannot show is skipped, and a
    // quit asked for while it is written waits for the load's next step, or
    // for the end of the frame.
    if (_loadScreenSaving) {
        try {
            if (_loadFramePump()) {
                countLoadFrame(begun);
            }
        } catch (const std::exception &e) {
            warn("Unable to show a frame while saving: " + std::string(e.what()), LogChannel::Game);
        }
        return;
    }
    if (_loadFramePump()) {
        countLoadFrame(begun);
        return;
    }
    // Only a module load is given up. Character generation's screen has no
    // load to end: the engine quits once the frame that asked is over.
    if (_transitionInProgress) {
        throw LoadAbandonedException();
    }
}

void Game::framePresented() {
    if (isLoadBetweenSteps()) {
        countLoadFrame(_renderBegun);
    }
    // Between frames, and with no load to ask for what would be let go of.
    if (!isTransitionPending()) {
        _resourceRetirement.turn();
    }
}

void Game::countLoadFrame(std::chrono::steady_clock::time_point begun) {
    if (_loadFrames > 0) {
        _longestLoadGap = std::max(_longestLoadGap, begun - _lastLoadFrame);
    }
    ++_loadFrames;
    // Counted from the end of the frame, so drawing it is not part of the
    // interval and a slow frame cannot crowd out the load.
    _lastLoadFrame = std::chrono::steady_clock::now();
}

// The finished frame is drawn over itself with each colour channel raised to
// the gamma, unless that leaves it unchanged.
void Game::renderGamma() {
    const float exponent = _options.graphics.gamma;
    if (exponent == 1.0f) {
        return;
    }
    auto &graphics = _services.graphics;
    auto &context = graphics.context;
    const glm::ivec4 viewport = context.viewport();
    if (!_gammaFrame || _gammaFrame->width() != viewport[2] || _gammaFrame->height() != viewport[3]) {
        _gammaFrame = std::make_shared<Texture>("gamma_frame", TextureType::TwoDim, getTextureProperties(TextureUsage::ColorBuffer));
        _gammaFrame->clear(viewport[2], viewport[3], PixelFormat::RGB8);
        _gammaFrame->init();
    }
    context.resetDrawFramebuffer();
    context.copyBackBuffer(*_gammaFrame);
    auto &program = graphics.shaderRegistry.get(ShaderProgramId::postGamma);
    context.useProgram(program);
    program.setUniform("uGammaExponent", exponent);
    context.bindTexture(*_gammaFrame);
    context.withDepthTestMode(DepthTestMode::None, [&graphics]() {
        graphics.context.withBlendMode(BlendMode::None, [&graphics]() {
            graphics.meshRegistry.get(MeshName::quadNDC).draw(graphics.statistic);
        });
    });
}

// The seconds an arrow a controller holds waits before it repeats, and between
// its repeats.
static constexpr float kGamepadRepeatDelay = 0.5f;
static constexpr float kGamepadRepeatInterval = 0.06f;

static bool isArrowKey(input::KeyCode key) {
    return key == input::KeyCode::Up || key == input::KeyCode::Down || key == input::KeyCode::Left || key == input::KeyCode::Right;
}

static bool isRightStickKey(input::KeyCode key) {
    return key == input::KeyCode::GamepadRightStickUp || key == input::KeyCode::GamepadRightStickDown;
}

bool Game::handleGamepad(const input::Event &event) {
    bool taken = false;
    for (const auto &change : _gamepads.handle(event)) {
        if (change.pressed) {
            const auto key = gamepadKeyAs(change.key);
            if (!key) {
                continue;
            }
            _gamepadKeysPressed[change.key] = *key;
            if (gamepadKeyRepeats(*key)) {
                _gamepadRepeat = GamepadRepeat {change.key, *key, kGamepadRepeatDelay};
            }
            taken |= handleInput(input::Event::newKeyDown(input::KeyEvent {true, *key, 0, false, 0, change.key}));
            continue;
        }
        if (_gamepadRepeat && _gamepadRepeat->gamepadKey == change.key) {
            _gamepadRepeat.reset();
        }
        const auto pressed = _gamepadKeysPressed.find(change.key);
        if (pressed == _gamepadKeysPressed.end()) {
            continue;
        }
        const auto key = pressed->second;
        _gamepadKeysPressed.erase(pressed);
        taken |= handleInput(input::Event::newKeyUp(input::KeyEvent {false, key, 0, false, 0, change.key}));
    }
    return taken;
}

// The right stick scrolls a list in a menu, or in a box over play.
bool Game::gamepadKeyRepeats(input::KeyCode key) const {
    return isArrowKey(key) || (isRightStickKey(key) && !playTakesButtons());
}

// It repeats once a frame at most, and no more once the menu it was held in has
// gone.
void Game::updateGamepadRepeat(float time) {
    if (!_gamepadRepeat) {
        return;
    }
    if (gamepadKeyAs(_gamepadRepeat->gamepadKey) != _gamepadRepeat->arrow || !gamepadKeyRepeats(_gamepadRepeat->arrow)) {
        _gamepadRepeat.reset();
        return;
    }
    _gamepadRepeat->wait -= time;
    if (_gamepadRepeat->wait > 0.0f) {
        return;
    }
    _gamepadRepeat->wait = std::max(_gamepadRepeat->wait + kGamepadRepeatInterval, 0.0f);
    handleInput(input::Event::newKeyDown(input::KeyEvent {true, _gamepadRepeat->arrow, 0, true, 0, _gamepadRepeat->gamepadKey}));
}

void Game::useControllerLayouts(bool use) {
    _controllerLayouts = use;
    _services.gui.guis.setControllerLayouts([tsl = isTSL()](const std::string &resRef) { return controllerLayoutFor(resRef, tsl); }, use);
}

static constexpr uint64_t kLayoutChangeCooldownMicros = 1000000;

bool Game::updateControllerLayouts() {
    if (usesControllerScreens() == _controllerLayouts || !canReloadScreens()) {
        return false;
    }
    const uint64_t now = _services.system.clock.micros();
    if (waitGoesOn(_layoutsChangedMicros, now, kLayoutChangeCooldownMicros)) {
        return false;
    }
    _layoutsChangedMicros = now;
    useControllerLayouts(!_controllerLayouts);
    return reloadScreens();
}

bool Game::canReloadScreens() const {
    if (_movie || _credits || _tutorial || _keyCapture || _pendingSave || topShownPopup() || !_stationReturnScreens.empty()) {
        return false;
    }
    // A click under way ends where it began.
    if (_transition || _load || _leftButtonHeld) {
        return false;
    }
    // A page of the title screen has the music to give back as it closes.
    if (_screen == Screen::MainMenu) {
        return !_mainMenu->isPageOpen();
    }
    return _screen == Screen::InGame && _inputClass == InputClass::Play && playTakesKeys() && !isPlayerInputHeld() &&
           !_dialogUnderWay && !isConversationActive() && !_gameOver && !_freeLook && !_pazaakSession &&
           !(_hud && _hud->isChoosingPartyItemTarget());
}

// Each screen is loaded again as it is next opened; play's all at once, and
// the save screen and the loading screen, which are always there, and the title
// screen, unless it has no layout for a controller. None of the time it takes
// is the world's.
bool Game::reloadScreens() {
    const bool play = _screen == Screen::InGame;
    _timingDiscontinuity = true;
    // A conversation that is over may still be the last one's screen.
    _conversation = nullptr;
    const auto hud = std::move(_hud);
    _inGame.reset();
    _dialog.reset();
    _computer.reset();
    _container.reset();
    _storeGUI.reset();
    _partySelect.reset();
    if (_mainMenu) {
        const auto *layout = controllerLayoutFor(_mainMenu->layoutName(), isTSL());
        if (layout && !layout->resRef.empty()) {
            _mainMenu.reset();
        }
    }
    _mainMenuOptions.reset();
    _charGen.reset();
    _confirmPopup.reset();
    _datapadBox.reset();
    _tutorialPopup.reset();
    _deathMessage.reset();
    _deathDisplay.reset();
    _saveLoad.reset();
    _galaxyMap.reset();
    _upgradeSelection.reset();
    _labStation.reset();
    _pazaakWager.reset();
    _pazaakSetup.reset();
    _pazaakBoard.reset();
    _pazaakGUIsReady = false;
    _services.gui.guis.clear();

    _loadScreen = std::make_unique<LoadingScreen>(*this, _services);
    _loadScreen->init();
    _saveLoad = tryLoadGUI<SaveLoad>();
    if (play) {
        loadInGameMenus();
        if (hud && _hud) {
            _hud->continueFrom(*hud);
        }
        return true;
    }
    if (_mainMenu) {
        return false;
    }
    _mainMenu = std::make_unique<MainMenu>(*this, _services);
    _mainMenu->init();
    _mainMenu->hoverOnOpening(pointerForOpening());
    _mainMenu->open();
    return true;
}

static constexpr int classBit(InputClass inputClass) {
    return 1 << static_cast<int>(inputClass);
}

// In a menu the pad and the left stick are the arrow keys, South is Return and
// East is Escape. The other buttons and the right stick stay themselves, for the
// in-game menu's events, the change of character and what a layout made for a
// controller has them do.
static std::optional<input::KeyCode> menuKeyOf(input::KeyCode key) {
    switch (key) {
    case input::KeyCode::GamepadSouth:
        return input::KeyCode::Return;
    case input::KeyCode::GamepadEast:
        return input::KeyCode::Escape;
    case input::KeyCode::GamepadDPadUp:
    case input::KeyCode::GamepadLeftStickUp:
        return input::KeyCode::Up;
    case input::KeyCode::GamepadDPadDown:
    case input::KeyCode::GamepadLeftStickDown:
        return input::KeyCode::Down;
    case input::KeyCode::GamepadDPadLeft:
    case input::KeyCode::GamepadLeftStickLeft:
        return input::KeyCode::Left;
    case input::KeyCode::GamepadDPadRight:
    case input::KeyCode::GamepadLeftStickRight:
        return input::KeyCode::Right;
    case input::KeyCode::GamepadWest:
    case input::KeyCode::GamepadNorth:
    case input::KeyCode::GamepadBack:
    case input::KeyCode::GamepadLeftStick:
    case input::KeyCode::GamepadRightStick:
    case input::KeyCode::GamepadLeftShoulder:
    case input::KeyCode::GamepadRightShoulder:
    case input::KeyCode::GamepadLeftTrigger:
    case input::KeyCode::GamepadRightTrigger:
    case input::KeyCode::GamepadRightStickUp:
    case input::KeyCode::GamepadRightStickDown:
    case input::KeyCode::GamepadStart:
        return key;
    default:
        return std::nullopt;
    }
}

// South, East and Start each end a movie or the credits. While a key is being
// bound the buttons are there to be bound and the sticks do nothing, and Start,
// which is never bound, ends that. In play and in the minigames the keymap's
// events have controller keys of their own.
std::optional<input::KeyCode> Game::gamepadKeyAs(input::KeyCode key) const {
    if (_movie || _credits) {
        const bool ends = key == input::KeyCode::GamepadSouth || key == input::KeyCode::GamepadEast || key == input::KeyCode::GamepadStart;
        return ends ? std::optional<input::KeyCode>(input::KeyCode::Escape) : std::nullopt;
    }
    if (!topShownPopup()) {
        if (_keyCapture) {
            if (key == input::KeyCode::GamepadStart) {
                return input::KeyCode::Escape;
            }
            return isBindableButton(key, classBit(InputClass::Play)) ? std::optional(key) : std::nullopt;
        }
        if (playTakesButtons()) {
            return key;
        }
    }
    return menuKeyOf(key);
}

bool Game::playTakesButtons() const {
    return !topShownPopup() && (_screen == Screen::Turret || _screen == Screen::SwoopRace || playTakesKeys());
}

// A conversation waiting for its first line, or one that has given them back,
// leaves play's keys alone.
bool Game::playHasKeys() const {
    return _screen == Screen::InGame || conversationWaitsToSpeak() || conversationGivesInputToPlay();
}

bool Game::playTakesKeys() const {
    return playHasKeys() && !(_hud && _hud->isStatusSummaryShown());
}

glm::vec2 Game::cameraStick() const {
    const bool turnsCamera = _inputClass == InputClass::Play || _inputClass == InputClass::FreeLook;
    if (!turnsCamera || !playTakesKeys() || isPlayerInputHeld()) {
        return glm::vec2(0.0f);
    }
    return _gamepads.rightStick();
}

glm::vec2 Game::minigameStick() const {
    if (isPlayerInputHeld() || topShownPopup()) {
        return glm::vec2(0.0f);
    }
    return glm::clamp(_gamepads.leftStick() + _gamepads.rightStick(), -1.0f, 1.0f);
}

void Game::setInputClass(InputClass inputClass, bool hidesHUD) {
    if (inputClass == _inputClass) {
        return;
    }
    const bool hudPanelReturns {inputClass == InputClass::Play && !_hudPanelShown};
    switch (inputClass) {
    case InputClass::Play:
        // The leader a minigame area took out of the scene comes back as the
        // leader of the moment, and is drawn though its turret hid the party.
        if (_minigameTookLeader) {
            if (auto leader = _party.getLeader()) {
                leader->setInScene(true);
                leader->setVisible(true);
                _minigameTookLeader = false;
            }
        }
        _hudPanelShown = true;
        _menusHaveInput = false;
        _minigameHidesPointer = false;
        break;
    case InputClass::Minigame:
        if (!_module || !_module->area()->hasMinigame()) {
            return;
        }
        _module->area()->hilightObject(nullptr);
        _hudPanelShown = false;
        _minigameHidesPointer = true;
        break;
    case InputClass::Menu:
        if (_hudPanelShown) {
            _minigameHidesPointer = false;
        }
        if (hidesHUD) {
            _hudPanelShown = false;
        }
        _menusHaveInput = true;
        break;
    case InputClass::Dialog:
        if (_module) {
            _module->area()->hilightObject(nullptr);
        }
        break;
    default:
        break;
    }
    _inputClass = inputClass;
    // The minigame's keys start the area's turret, unless it is running or a
    // module load is under way, whose arrival starts it after the module's
    // load script (startScheduledTurret); a swoop race starts as its module
    // loads.
    if (inputClass == InputClass::Minigame && !_load && !isMiniGameActive() &&
        _module->area()->miniGame().type == MinigameType::Turret) {
        openTurret();
    }
    // The HUD hovers what is under the pointer as its panel comes back over
    // the world; under another screen it does as that screen closes.
    if (hudPanelReturns && _screen == Screen::InGame) {
        if (auto *hud = getScreenGUI()) {
            hud->hoverOnOpening(pointerForOpening());
        }
    }
}

InputClass Game::areaInputClass() const {
    return _module && _module->area()->hasMinigame() ? InputClass::Minigame : InputClass::Play;
}

InputClass Game::returningInputClass() const {
    return isMiniGameActive() ? InputClass::Minigame : InputClass::Play;
}

// Play's HUD is drawn again, and the keys a conversation still has go to the
// running minigame, if there is one, and to play otherwise.
void Game::finishConversationPresentation() {
    _hudDrawn = true;
    if (_inputClass == InputClass::Dialog) {
        setInputClass(returningInputClass());
    }
}

void Game::giveBackInputClass(InputClass inputClass) {
    if (_inputClass != InputClass::Menu) {
        return;
    }
    const bool ended = (inputClass == InputClass::Dialog && !(_conversation && _conversation->isRunning())) ||
                       (inputClass == InputClass::FreeLook && !_freeLook) ||
                       (inputClass == InputClass::Minigame && !isMiniGameActive());
    setInputClass(ended ? returningInputClass() : inputClass);
}

bool Game::inputClassTakesKey(input::KeyCode key, InputClass inputClass) const {
    const auto bound {_playKeyInputClasses.find(key)};
    return bound == _playKeyInputClasses.end() || (bound->second & (1 << static_cast<int>(inputClass))) != 0;
}

static constexpr uint64_t kQuickLoadCooldownMicros = 1'000'000;

bool Game::handleKeyDown(const input::KeyEvent &event) {
    if (event.repeat)
        return false;

    const bool inPlay {playTakesKeys()};
    if (inPlay && handleFreeLookKey(event)) {
        return true;
    }
    if (_gameOver && handleDeathSequenceKey(event)) {
        return true;
    }

    if (handleDeveloperKeyDown(event)) {
        return true;
    }

    // Quick save and quick load work in play only, not while a movie runs.
    // For a second of real time after the quick save key, and while a save
    // waits to be written, the quick load key does nothing.
    if (inPlay && isInputEventKey(InputEvents::quickSave, event.code)) {
        _quickSaveKeyMicros = _services.system.clock.micros();
        resetDriveAcceleration();
        if (const auto result = requestQuickSave(); result.status == SaveStatus::NotAllowed) {
            showScriptMessageBox(detail::saveFailureMessage(result));
        }
        return true;
    }
    if (inPlay && isInputEventKey(InputEvents::quickLoad, event.code)) {
        if (waitGoesOn(_quickSaveKeyMicros, _services.system.clock.micros(), kQuickLoadCooldownMicros) || _pendingSave) {
            return true;
        }
        _leftButtonHeld = false;
        _mouseLookHeld = false;
        resetDriveAcceleration();
        quickLoad();
        return true;
    }

    switch (event.code) {
    case input::KeyCode::V:
        if (_options.game.developer && _screen == Screen::InGame) {
            toggleInGameCameraType();
            return true;
        }
        break;

    default:
        break;
    }

    return false;
}

bool Game::handleGameSpeedKey(const input::KeyEvent &event) {
    if (!_options.game.developer || event.repeat) {
        return false;
    }
    if (event.code == input::KeyCode::Minus && _gameSpeed > 1.0f) {
        _gameSpeed = glm::max(1.0f, _gameSpeed - 1.0f);
        return true;
    }
    if (event.code == input::KeyCode::Equals && _gameSpeed < 8.0f) {
        _gameSpeed = glm::min(8.0f, _gameSpeed + 1.0f);
        return true;
    }
    return false;
}

bool Game::handleDeveloperKeyDown(const input::KeyEvent &event) {
    if (!_options.game.developer || _screen != Screen::InGame) {
        return false;
    }
    if (!isDeveloperOverlayChord(event)) {
        return false;
    }

    switch (event.code) {
    case input::KeyCode::D:
        _developerOverlay.visible = !_developerOverlay.visible;
        return true;
    case input::KeyCode::T:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.triggers = true;
        } else {
            _developerOverlay.triggers = !_developerOverlay.triggers;
        }
        return true;
    case input::KeyCode::A:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.actorLabels = true;
        } else {
            _developerOverlay.actorLabels = !_developerOverlay.actorLabels;
        }
        return true;
    case input::KeyCode::L:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.actorLabels = true;
            _developerOverlay.longActorLabels = true;
        } else if (!_developerOverlay.actorLabels) {
            _developerOverlay.actorLabels = true;
            _developerOverlay.longActorLabels = true;
        } else {
            _developerOverlay.longActorLabels = !_developerOverlay.longActorLabels;
        }
        return true;
    case input::KeyCode::W:
        if (!_developerOverlay.visible) {
            _developerOverlay.visible = true;
            _developerOverlay.watchedValues = true;
        } else {
            _developerOverlay.watchedValues = !_developerOverlay.watchedValues;
        }
        return true;
    default:
        return false;
    }
}

bool Game::handleMouseMotion(const input::MouseMotionEvent &event) {
    _pointer->setPosition({event.x, event.y});
    return false;
}

bool Game::handleMouseButtonDown(const input::MouseButtonEvent &event) {
    if (event.button != input::MouseButton::Left) {
        // Other buttons do nothing in free look while play has the keys.
        return _freeLook && playHasKeys();
    }
    _pointer->setPressed(true);
    return dropsLeftClick();
}

bool Game::handleMouseButtonUp(const input::MouseButtonEvent &event) {
    if (event.button != input::MouseButton::Left) {
        return false;
    }
    _pointer->setPressed(false);
    return dropsLeftClick();
}

// While the mouse turns the camera, or play has the keys in the free-look
// input class, which can outlast free look itself, a left press and its
// release reach neither the screen nor the world. The button still drives
// the leader ahead.
bool Game::dropsLeftClick() const {
    return isMouseLooking() || (_inputClass == InputClass::FreeLook && playHasKeys());
}

static int64_t toMillis(std::chrono::steady_clock::duration duration) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
}

// Escape pressed, not held, or the primary mouse button released, ends the
// movie playing unless it was queued as one that cannot be skipped, and the
// movies queued after it play on. Nothing else reaches the game, though the
// pointer's position follows the mouse.
bool Game::handleMovieInput(const input::Event &event) {
    switch (event.type) {
    case input::EventType::MouseMotion:
        handleMouseMotion(event.motion);
        break;
    case input::EventType::MouseButtonDown:
        handleMouseButtonDown(event.button);
        break;
    case input::EventType::MouseButtonUp:
        handleMouseButtonUp(event.button);
        if (event.button.button == input::MouseButton::Left && _movieSkippable) {
            _movie->finish();
        }
        break;
    case input::EventType::KeyDown:
        if (event.key.code == input::KeyCode::Escape && !event.key.repeat && _movieSkippable) {
            _movie->finish();
        }
        break;
    default:
        break;
    }
    return true;
}

Game::PreparedDestinationModule Game::prepareDestinationModule(
    const std::string &name,
    bool initialSaveRestore,
    std::shared_ptr<const resource::SaveWorkingState> workingState) {
    const auto start = std::chrono::steady_clock::now();
    auto prepared = validateDestination(
        name,
        _services.resource.director.prepareModuleLoad(name, std::move(workingState)),
        initialSaveRestore);
    debug(LogChannel::Loading, "Module '%s' prepared in %d ms", prepared.name, toMillis(std::chrono::steady_clock::now() - start));
    return prepared;
}

Game::PreparedDestinationModule Game::validateDestination(
    const std::string &name,
    std::unique_ptr<resource::PreparedModuleLoad> resources,
    bool initialSaveRestore) {
    PreparedDestinationModule prepared;
    prepared.resources = std::move(resources);
    if (!prepared.resources || !prepared.resources->structurallyValidated()) {
        throw ValidationException("Destination module was not structurally validated");
    }
    prepared.ifo = prepared.resources->moduleIfo();
    prepared.are = prepared.resources->areaAre();
    prepared.git = prepared.resources->areaGit();
    prepared.name = prepared.resources->moduleName();
    // Spaces around the name or an extension after it are no part of it.
    prepared.requestedName = boost::iequals(name, prepared.name) ? name : prepared.name;
    // GIT.UseTemplates is the world-representation discriminator.
    // Mod_IsSaveGame describes the surrounding IFO but cannot turn a
    // template GIT into an authoritative instance graph (or vice versa).
    const bool authoritativeSavedWorld =
        prepared.git &&
        resource::generated::parseGIT(*prepared.git).UseTemplates == 0;
    prepared.context = resolveModuleLoadContext(
        initialSaveRestore, authoritativeSavedWorld);
    validatePreparedDestination(prepared);
    return prepared;
}

void Game::validatePreparedDestination(
    const PreparedDestinationModule &prepared) const {
    if (!prepared.ifo || !prepared.are || !prepared.git) {
        throw ResourceNotFoundException(
            "Prepared destination is missing IFO/ARE/GIT state");
    }
    auto ifo = resource::generated::parseIFO(*prepared.ifo);
    if (ifo.Mod_Entry_Area.empty()) {
        throw ValidationException("Mod_Entry_Area must not be empty");
    }
    (void)resource::generated::parseARE(*prepared.are);
    (void)resource::generated::parseGIT(*prepared.git);

    // Initial disk restoration may legitimately fall back to an installed
    // module when the save has no archived current-module graph (#325). Only a
    // non-template GIT owns the authoritative ModuleGraph namespace;
    // template-local numbers are not saved identities.
    if (!restoresSavedWorld(prepared.context)) {
        return;
    }

    const auto identityContext = SerializedIdentityContext::moduleGraph(
        prepared.resources->moduleName());
    std::map<uint32_t, std::string> claims;
    auto validateClaims = [&](const resource::Gff &record,
                              SerializedGraphRoot root,
                              const std::string &prefix) {
        for (auto claim : collectSerializedObjectIdClaims(
                 record, identityContext, root)) {
            if (claim.id == kSavedRuntimeModuleObjectId ||
                claim.id == std::numeric_limits<uint32_t>::max()) {
                throw ValidationException(
                    "Invalid authoritative saved ObjectId " +
                    std::to_string(claim.id) + " at " + prefix + claim.path);
            }
            auto [found, inserted] = claims.emplace(
                claim.id, prefix + claim.path);
            if (!inserted) {
                throw ValidationException(
                    "Duplicate authoritative saved ObjectId " +
                    std::to_string(claim.id) + " at " + found->second +
                    " and " + prefix + claim.path);
            }
        }
    };
    validateClaims(
        *prepared.ifo, SerializedGraphRoot::ModuleIfo, "module/");
    validateClaims(
        *prepared.git, SerializedGraphRoot::AreaGit, "area/");

    uint32_t nextObjectId = kFirstRuntimeObjectId;
    if (prepared.ifo->readDword(nextObjectId, "Mod_NextObjId0") &&
        nextObjectId != 0 && nextObjectId < kFirstRuntimeObjectId) {
        throw ValidationException("Invalid Mod_NextObjId0");
    }
    uint64_t nextEffectId = 0;
    if (prepared.ifo->readDword64(nextEffectId, "Mod_Effect_NxtId") &&
        (nextEffectId == kUnassignedEffectId ||
         nextEffectId == std::numeric_limits<EffectId>::max())) {
        throw ValidationException("Invalid Mod_Effect_NxtId");
    }
}

namespace {

// However long a load took and however it ended, none of it was time the game
// world lived through: a load given up leaves a world that goes on. Whoever
// drives the frame clock has to start a new epoch before the next update, or
// the whole load lands on the world as one enormous step.
struct LoadEpochGuard {
    bool &timingDiscontinuity;

    ~LoadEpochGuard() { timingDiscontinuity = true; }
};

} // namespace

bool Game::loadModule(
    const std::string &name,
    std::string entry,
    bool initialSaveRestore) {
    assert(!isTransitionPending() && "a module loaded while a transition is under way");
    info("Preparing module '" + name + "'", LogChannel::Loading);
    LoadEpochGuard loadEpochGuard {_timingDiscontinuity};
    unlockModuleSongs(name);
    PreparedDestinationModule prepared;
    try {
        prepared = prepareDestinationModule(
            name,
            initialSaveRestore,
            _services.resource.director.committedSaveWorkingState());
    } catch (const std::exception &e) {
        error("Failed preparing module '" + name + "': " + e.what(), LogChannel::Loading);
        return false;
    }
    return loadPreparedModule(
        std::move(prepared),
        std::move(entry),
        initialSaveRestore,
        /*resourcesCommitted=*/false);
}

// Before anything is stored, leaving the module clears the actions of the
// creature the player controls and of every roster creature and puppet in the
// world, each that can be commanded; what an uncommandable creature was doing
// goes with it.
void Game::clearDepartingActions() {
    const size_t npcCount = isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount;
    for (size_t npc = 0; npc < npcCount; ++npc) {
        if (auto creature = _party.rosterCreature({RosterKind::Npc, static_cast<int>(npc)})) {
            creature->clearAllActions(true);
        }
    }
    if (isTSL()) {
        for (size_t puppet = 0; puppet < Party::kMaxPuppetCount; ++puppet) {
            if (auto creature = _party.rosterCreature({RosterKind::Puppet, static_cast<int>(puppet)})) {
                creature->clearAllActions(true);
            }
        }
    }
    if (auto player = _party.player()) {
        player->clearAllActions(true);
    }
}

// Resident party creatures cross the transition as the same objects, but
// their live action and timer objects still belong to the outgoing Area.
// Capture the save-facing forms of what is left in their queues now and
// reconstruct them only after the destination is authoritative.
std::vector<Game::PartyTransitionState> Game::captureResidentPartyActions() {
    std::vector<PartyTransitionState> states;
    const auto &residentCreatures = _module->area()->getObjectsByType(ObjectType::Creature);
    std::set<const Creature *> captured;
    for (const auto &object : _party.runtimeObjects()) {
        auto creature = std::dynamic_pointer_cast<Creature>(object);
        if (!creature || !captured.insert(creature.get()).second ||
            std::find(residentCreatures.begin(), residentCreatures.end(), creature) == residentCreatures.end()) {
            continue;
        }
        PartyTransitionState state;
        state.creature = creature;
        state.actions.actions = creature->saveActionSnapshot();
        for (auto &action : state.actions.actions) {
            // Bind references while their source registry is authoritative.
            // Preserve the exact runtime incarnation rather than
            // reinterpreting its numeric ID.
            state.actionReferencesBound.push_back(action.bindObjectReferences(*this));
        }
        // Pending delayed commands are events of the outgoing module. They
        // stay in its queue and are stored with it.
        states.push_back(std::move(state));
    }
    return states;
}

// Destination structure and the source snapshot are both viable. Technical
// teardown belongs on the commit side of that boundary: a rejected destination
// or failed snapshot must not abort an otherwise valid gameplay session.
void Game::endSourceSession(const std::string &destination) {
    abortPazaak();
    endSwoopRace();
    if (_turret.isActive()) {
        _turret.stop();
        setPartyVisible(true);
        _cameraType = _savedCameraType;
    }
    if (_turretLifecycle.active) {
        _turretLifecycle = MinigameLifecycle();
    }
    if (_pendingTurret.active && !boost::iequals(_pendingTurret.targetModule, destination)) {
        debug(LogChannel::Game, "turret: scheduled session for '%s' dropped, loading '%s' instead", _pendingTurret.targetModule, destination);
        _pendingTurret = PendingTurretRequest();
    }
    // The loading screen is already up here (withLoadingScreen changes the
    // screen first), so a conversation the transition cuts off is found by its
    // own state too: left running, its participants would keep their
    // in-conversation flag in the next module.
    if (_conversation && isConversationActive()) {
        _conversation->cleanupForModuleTransition();
    }
    // The HUD that conversation's camera left hidden is drawn in the module
    // arrived in.
    _hudDrawn = true;
    // Every module starts the conversation's top panel afresh.
    if (_dialog) {
        _dialog->resetTopPanel();
    }

    if (_module) {
        // The source snapshot is already frozen. Module retirement now owns
        // the full Area-departure boundary itself.
        retireActiveModuleRuntime();
    }

    // Pending status reports, and the reports still to be swallowed, carry
    // over to the destination module, whose OnLoad reports join them; a
    // displayed batch, the indicators and the GUI controls do not.
    _floatingText.reset();
    _statusSummary.acknowledge();
    if (_hud) {
        _hud->resetStatusSummaryPresentation();
    }
}

// The module itself needs a transient runtime identity even though it is not
// serialized. Keep that allocation clear of identities explicitly owned by the
// saved IFO graph (notably the Area).
void Game::publishDestinationModule(const std::string &name, const resource::Gff &ifo, bool restoringSavedWorld) {
    if (restoringSavedWorld) {
        reserveSavedObjectIds(ifo, SerializedIdentityContext::moduleGraph(name), SerializedGraphRoot::ModuleIfo);
    }
    std::shared_ptr<Module> destinationModule;
    std::vector<std::shared_ptr<Object>> noObsolete;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            destinationModule = restoringSavedWorld ? newSavedModule() : newModule();
            if (restoringSavedWorld) {
                registerSavedModuleReferenceTarget(destinationModule, SerializedIdentityContext::moduleGraph(name));
            }
        },
        [&]() noexcept {
            _module = std::move(destinationModule);
            _worldTimeOwed = 0.0f;
            _party.enterModule(name);
            // A module starts with the camera on a stick.
            _cameraMode = kOnAStickCameraMode;
            _engineCameraMode = kOnAStickCameraMode;
            _updatedCameraType.reset();
        });
}

void Game::presentPartyVisualsAgain(const std::vector<PartyTransitionState> &states) {
    for (const auto &state : states) {
        auto creature = state.creature.resolve();
        // A companion that stood in the area left without following the party
        // is in no area now, and shows nothing.
        if (!creature || !creature->spatialArea()) {
            continue;
        }
        std::vector<uint64_t> visuals;
        for (const auto &effect : creature->effects()) {
            if (effect.type() == EffectType::Visual && effect.effect) {
                visuals.push_back(effect.applicationOrder);
            }
        }
        for (const uint64_t order : visuals) {
            auto record = creature->findEffectApplication(order);
            if (!record) {
                continue;
            }
            auto &visual = record->get();
            const bool restoring = visual.restoring;
            visual.restoring = true;
            const auto executable = visual.effect;
            executable->onApply(*creature, visual);
            visual.restoring = restoring;
        }
    }
}

// Publish the exact runtime incarnations already bound in their source graph.
// Do not look up their serialized numbers again in the destination.
void Game::restorePartyTransitionState(std::vector<PartyTransitionState> &states) {
    for (auto &state : states) {
        auto creature = state.creature.resolve();
        if (!creature) {
            continue;
        }
        creature->_savedEffects.clear();
        creature->_savedActionQueue = std::move(state.actions);
        creature->_savedActionReferencesBound = std::move(state.actionReferencesBound);
        creature->_savedRuntimeParsed = true;
        creature->_savedRuntimePublished = false;
        creature->_actions.clear();
        creature->_publishedSavedActions.clear();
        creature->refillForceShieldPools();
        // A member arrives with its hand items unlit and unheld.
        creature->resetHandPower();
    }
}

// A companion following the party out of a module, and in TSL a puppet in the
// party, is saved to its roster record as it leaves, while what it refers to
// is still there. The player character and a companion under control cross as
// they are.
std::vector<Game::TravellingCompanion> Game::captureTravellingCompanions() {
    std::vector<TravellingCompanion> companions;
    const auto &residentCreatures = _module->area()->getObjectsByType(ObjectType::Creature);
    const auto travel = [&](const RosterIdentity &identity, const std::shared_ptr<Creature> &creature) {
        if (std::find(residentCreatures.begin(), residentCreatures.end(), creature) == residentCreatures.end()) {
            return;
        }
        TravellingCompanion companion;
        companion.identity = identity;
        companion.creature = creature;
        companion.record = SaveWideSnapshotBuilder::availableNpcRecord(*this, *creature);
        companions.push_back(std::move(companion));
    };
    for (const auto &member : _party.members()) {
        const auto &creature = member.creature;
        if (!creature || !_party.isCompanion(member) || creature == _party.player() ||
            creature == _party.actualPlayer()) {
            continue;
        }
        const auto identity = _party.rosterIdentity(*creature);
        if (identity && identity->kind == RosterKind::Npc && identity->slot == member.npc) {
            travel(*identity, creature);
        }
    }
    for (int puppet : _party.persistedState().puppetIds) {
        const RosterIdentity identity {RosterKind::Puppet, puppet};
        if (auto creature = _party.rosterCreature(identity)) {
            travel(identity, creature);
        }
    }
    return companions;
}

// Each companion and puppet is made again from its roster record in the
// module it arrives in: a new object that takes up its effects anew and runs
// its creation script again. A companion's place in the party stays, naming
// no one, until the vacant followers come back from their records; a puppet
// stays in the party's puppets until it is made again.
void Game::retireTravellingCompanions(std::vector<TravellingCompanion> &companions) {
    for (auto &companion : companions) {
        auto creature = companion.creature.resolve();
        if (!creature || _party.rosterCreature(companion.identity) != creature) {
            continue;
        }
        saveRosterRecord(companion.identity, std::move(companion.record));
        _party.vacateMemberEntries(*creature);
        _party.releaseRosterSlot(*creature);
        destroyRuntimeObjectGraph(creature);
    }
}

// The TSL globals that count a human, beast or droid confusion power as at work.
static constexpr std::array<const char *, 3> kConfusionActiveGlobals {"000_Human_Conf_Active", "000_Beast_Conf_Active", "000_Droid_Conf_Active"};

// The bytes a save is expected to take: the records of the game in progress,
// a record that cannot be read counting 2,500,000, with 2,500,000 more for a
// module not loaded from saved state, and a ninth more over the whole. With
// no records it is 3,750,000.
static uint64_t estimateSaveSize(
    const std::shared_ptr<const resource::SaveWorkingState> &gameInProgress,
    bool freshModule) {
    static constexpr uint64_t kNoRecordsSize = 3750000;
    static constexpr uint64_t kUnknownSize = 2500000;
    if (!gameInProgress || gameInProgress->resourceIds().empty()) {
        return kNoRecordsSize;
    }
    uint64_t size = 0;
    for (const auto &id : gameInProgress->resourceIds()) {
        const auto record = gameInProgress->find(id);
        size += record ? record->data.size() : kUnknownSize;
    }
    if (freshModule) {
        size += kUnknownSize;
    }
    return size * 10 / 9;
}

// A module load under way, from the leaving of the source module to the
// arrival in the destination: what its stages share, so that a stage can end
// in one update and the next begin in another. Its end, however it ends, lets
// go of everything that lasts only as long as the load.
struct Game::ModuleLoad {
    enum class Stage {
        /** The source module is still whole and the load can be given up. */
        Leaving,
        /** The source is gone, and the destination's rooms are being read. */
        Rooms,
        Building
    };

    Game &game;
    PreparedDestinationModule prepared;
    std::string name;
    /** The module being left, empty when there is none, as on loading a save. */
    std::string sourceName;
    std::string entry;
    bool initialSaveRestore {false};
    bool resourcesCommitted {false};
    /** Entering another module writes the autosave first, under the loading screen. */
    bool autoSave {false};
    std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState;
    std::vector<PartyTransitionState> partyTransitionState;
    std::vector<TravellingCompanion> travellingCompanions;
    std::chrono::steady_clock::time_point loadStart {std::chrono::steady_clock::now()};
    std::chrono::steady_clock::time_point phaseStart {loadStart};
    Stage stage {Stage::Leaving};
    Screen sourceScreen {Screen::None};
    // A restored save has committed before it gets here: resetGame ended the
    // session it came from, so there is no world to go back to.
    bool commitStarted {false};
    /** The loading screen is up and a failure retires the destination. */
    bool screenUp {false};
    // The party comes from the module being left, rather than from a save or
    // a new game.
    bool partyCarriedOver {false};
    bool loaded {false};
    /** The scheduled transition the load answers, if it answers one. */
    std::unique_ptr<TransitionRequest> request;
    std::optional<ProfileSection> profileSection;
    /** The session the source was left in: the load is that session's alone. */
    uint64_t session {0};
    /** A room the destination's layout names, whose model and walkmesh are still to be read. */
    struct Room {
        std::string name;
        bool walkmeshRead {false};
    };
    std::vector<Room> rooms;

    explicit ModuleLoad(Game &game) :
        game(game) {
    }

    /** What the load is doing, for a report of its failure. */
    const char *doing() const {
        switch (stage) {
        case Stage::Leaving:
            return "opening it";
        case Stage::Rooms:
            return "reading its rooms";
        default:
            return "building it";
        }
    }

    ~ModuleLoad() {
        game._transitionInProgress = false;
        // Equipment read during the load waits for its place in it; none of
        // it outlives the load.
        game._equippedOnLoad.clear();
        // Restoring a save is the only load an authored script may see as
        // such, and only while it runs: the flag falls away on completion, on
        // failure and on the way out of any exception.
        game._loadingFromSaveGame = false;
        // The loading picture goes with the load, however it ends.
        game._loadPictureUp = false;
        // None of the load was time the world lived through.
        game._timingDiscontinuity = true;
    }

    void endPhase(const char *phase) {
        const auto now = std::chrono::steady_clock::now();
        debug(LogChannel::Loading, "Module '%s' %s took %d ms", name, phase, toMillis(now - phaseStart));
        phaseStart = now;
    }
};

bool Game::isLoadBetweenSteps() const {
    return _load && _load->stage == ModuleLoad::Stage::Rooms;
}

std::shared_ptr<Game::ModuleLoad> Game::beginLoad(
    PreparedDestinationModule prepared,
    std::string entry,
    bool initialSaveRestore,
    bool resourcesCommitted,
    std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState) {
    auto load = std::make_shared<ModuleLoad>(*this);
    load->name = prepared.name;
    if (_module && !initialSaveRestore) {
        load->sourceName = _module->name();
    }
    load->profileSection.emplace("Load " + load->name);
    load->prepared = std::move(prepared);
    load->entry = std::move(entry);
    load->initialSaveRestore = initialSaveRestore;
    load->resourcesCommitted = resourcesCommitted;
    load->commitStarted = resourcesCommitted;
    load->sourceWorkingState = std::move(sourceWorkingState);
    info("Loading module '" + load->name + "'", LogChannel::Loading);
    _loadScreenHintElapsed = 0;
    _loadScreenHintTimed = _services.system.clock.micros();
    _transitionInProgress = true;
    _loadFrames = 0;
    _longestLoadGap = {};
    // An autosave taken on the way into a module is entered as the module
    // is, and is no load from a saved game.
    _loadingFromSaveGame = initialSaveRestore && !load->prepared.placesPartyAtEntry;
    // Entering another module may write the autosave first, from the state
    // the game is leaving and before the destination exists, so loading it
    // enters the module again.
    load->autoSave = _module && !initialSaveRestore && autosavesOnEntering(load->name);
    if (load->autoSave) {
        // Count from the decision even if the write fails or the load is cancelled.
        _secondsSinceSave = 0.0;
    }
    // A module entered for the first time in this game shows the next
    // gameplay hint, one visited before the next story hint of its area,
    // from the moment the load begins. A loaded game has chosen its hint
    // already.
    if (!initialSaveRestore) {
        const bool visitedBefore = load->prepared.context != ModuleLoadContext::FreshModule;
        showNextLoadScreenHint(load->name, visitedBefore);
    }
    _load = load;
    _resourceRetirement.loadBegun();
    return load;
}

bool Game::loadPreparedModule(
    PreparedDestinationModule prepared,
    std::string entry,
    bool initialSaveRestore,
    bool resourcesCommitted,
    std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState) {
    auto load = beginLoad(
        std::move(prepared), std::move(entry), initialSaveRestore, resourcesCommitted, std::move(sourceWorkingState));
    while (stepLoad(std::nullopt)) {
    }
    return load->loaded;
}

// The step's failures end the load where the stage it failed in leaves the
// game: with the source module whole, back in it; with the source gone, at
// the main menu.
bool Game::stepLoad(std::optional<std::chrono::steady_clock::time_point> until) {
    // Retiring a failed destination must not take the load from under its
    // own step.
    auto load = _load;
    const std::string &name = load->name;
    bool more = false;
    try {
        try {
            more = runLoadStage(*load, until);
        } catch (const LoadAbandonedException &) {
            if (!load->screenUp) {
                throw;
            }
            info(LogChannel::Loading, "Module '%s' was given up part-way: the application is quitting", name);
            retireToMainMenu();
        } catch (const std::exception &e) {
            if (!load->screenUp) {
                throw;
            }
            error("Failed loading module '" + name + "' while " + load->doing() + ": " + std::string(e.what()), LogChannel::Loading);
            // Source retirement is the commit boundary for an ordinary
            // transition, just as resetGame is for a disk load. Authored or
            // otherwise post-commit failure cannot resurrect the old world;
            // retire the partial destination and land somewhere deliberate.
            retireToMainMenu();
        }
        if (!more && load->screenUp) {
            endLoadingScreen();
        }
    } catch (const LoadAbandonedException &) {
        // Before the commit only the loading screen's first frame can give
        // the load up; the entry autosave's do not. A module load has
        // committed nothing yet and stays where it was; a restored save is
        // retired as after a failed load.
        info(LogChannel::Loading, "Module '%s' was given up before it started: the application is quitting", name);
        if (!load->commitStarted) {
            _screen = load->sourceScreen;
        } else {
            retireToMainMenu();
        }
        load->loaded = false;
        more = false;
    } catch (const std::exception &e) {
        error("Module load escaped its failure boundary for '" + name +
                  "': " + e.what(),
              LogChannel::Loading);
        if (!load->commitStarted) {
            // Loading-screen preparation precedes runtime/resource commit. Its
            // presentation work is reversible without a parallel scene: the
            // authoritative source world remains the current session.
            _screen = load->sourceScreen;
        } else {
            // A terminal-path dependency failed while retiring the published
            // destination. Do not expose a blank or resurrected old world.
            retireToMainMenu();
        }
        load->loaded = false;
        more = false;
    }
    // However the load was given up, conversations may speak again in the
    // module it could not leave.
    if (!more && !load->commitStarted && _module) {
        openDialogGate();
    }
    if (!more && _load == load) {
        _load.reset();
    }
    if (!more && load->loaded) {
        _resourceRetirement.loadCompleted();
    }
    return more;
}

// What the model and texture caches hold once a load has asked for all it
// needs. The bytes are counted from the data of each model and texture, the
// device's from what was handed to it: neither is the memory of the process.
void Game::logResourceResidency() const {
    if (!Logger::instance.isEnabled(LogChannel::Loading, LogSeverity::Debug)) {
        return;
    }
    auto line = [](const char *what, const resource::Residency &residency) {
        debug(LogChannel::Loading,
              "Cached %s: %d in use (%d KiB of heap, %d KiB given to the device), %d held by the cache alone (%d KiB, %d KiB), %d not found",
              what,
              residency.held.entries, residency.held.cpuBytes / 1024, residency.held.deviceBytes / 1024,
              residency.alone.entries, residency.alone.cpuBytes / 1024, residency.alone.deviceBytes / 1024,
              residency.absent.entries);
    };
    line("models", _services.resource.models.residency());
    line("textures", _services.resource.textures.residency());
}

// How long a step that gives its frames back to the main loop reads rooms
// for: a frame is then drawn at about the rate a load's own frames are.
static constexpr std::chrono::milliseconds kLoadStepBudget {25};

bool Game::runLoadStage(ModuleLoad &load, std::optional<std::chrono::steady_clock::time_point> until) {
    R_PROFILE_ZONE("Game::runLoadStage");
    if (load.stage == ModuleLoad::Stage::Leaving) {
        load.sourceScreen = _screen;
        // No conversation speaks from a transition, its leaving work
        // included, until the player arrives, or until the load is given up
        // with the module it could not leave whole (stepLoad).
        closeDialogGate();
        if (_module && !leaveSourceModule(load)) {
            return false;
        }
        // The last point the load can be given up at with nothing changed.
        // The transition it answers must still be the one the game stands
        // by: the leaving work ran authored script.
        if (load.request && (load.request->session != _runtimeSessionGeneration || !isCurrentModule(load.request->source))) {
            debug(LogChannel::Loading, "Transition to '%s' was let go after its leaving work", load.name);
            return false;
        }
        load.partyCarriedOver = _module && !load.initialSaveRestore;
        load.sourceScreen = _screen;
        beginLoadingScreen(load.name, /*music=*/true);
        load.screenUp = true;
        commitDestination(load);
        load.session = _runtimeSessionGeneration;
        load.stage = ModuleLoad::Stage::Rooms;
    }
    if (load.stage == ModuleLoad::Stage::Rooms) {
        // Each room's model and walkmesh is read here, with no module and no
        // scene yet to put it in: what a step leaves behind is held by the
        // resource caches alone, and building the area finds it there.
        //
        // A model a worker is reading now, or one it is built on, is not
        // waited for by a step that has a frame to give back: its room is
        // passed over, with its walkmesh read meanwhile, and the step comes
        // back to it. When only such rooms are left the frame is given back.
        //
        // The textures the room's meshes name are taken in here as well, as
        // the workers decode them, and given to the graphics device: one
        // still being decoded has its room come back to in the same way.
        auto &models = _services.resource.models;
        auto &textures = _services.resource.textures;
        for (auto room = load.rooms.begin(); room != load.rooms.end();) {
            if (until && std::chrono::steady_clock::now() >= *until) {
                return true;
            }
            if (!room->walkmeshRead) {
                _services.resource.walkmeshes.get(room->name, ResType::Wok);
                room->walkmeshRead = true;
            }
            if (until) {
                auto model = models.poll(room->name);
                if (!model || (*model && !textures.poll(*model, *until))) {
                    ++room;
                    continue;
                }
            } else if (auto model = models.get(room->name)) {
                textures.load(model);
            }
            room = load.rooms.erase(room);
            showLoadProgress(load.name, _loadScreenProgress);
            if (!until) {
                loadYield();
            }
        }
        if (!load.rooms.empty()) {
            return true;
        }
        models.endPreparation();
        load.endPhase("reading the rooms");
        load.stage = ModuleLoad::Stage::Building;
    }
    buildDestination(load);
    return false;
}

// Exit scripts are part of the source module's last observable state. The
// resulting working state remains a candidate until the resource/runtime
// commit; a capture failure leaves the source graph authoritative.
bool Game::leaveSourceModule(ModuleLoad &load) {
    R_PROFILE_ZONE("Game::leaveSourceModule");
    auto &prepared = load.prepared;
    const std::string &name = load.name;
    auto &entry = load.entry;
    const bool initialSaveRestore = load.initialSaveRestore;
    const bool resourcesCommitted = load.resourcesCommitted;
    auto &sourceWorkingState = load.sourceWorkingState;
    auto &partyTransitionState = load.partyTransitionState;
    auto &travellingCompanions = load.travellingCompanions;
    const auto endPhase = [&load](const char *phase) { load.endPhase(phase); };
    // The loading picture comes up before the leaving work, which would
    // otherwise hold the last frame of the module being left. Only the
    // picture: the module keeps its screen and its sounds until it has
    // been left, so its exit script finds them as it always has, and a
    // load given up here has changed nothing.
    try {
        if (!_loadPictureUp) {
            showLoadingPicture(name);
        } else {
            // The waiting frames drew the picture without a hint; this
            // frame draws the one the load chose.
            presentLoadFrame();
        }
    } catch (const LoadAbandonedException &) {
        info(LogChannel::Loading, "Module '%s' was given up before it started: the application is quitting", name);
        return false;
    } catch (const std::exception &e) {
        error("Failed showing the loading picture for module '" + name + "': " + e.what(), LogChannel::Loading);
        return false;
    }
    // In TSL leaving a module counts no confusion as still at work, so
    // each confusion power is offered again.
    if (isTSL()) {
        for (const auto &global : kConfusionActiveGlobals) {
            setGlobalNumber(global, 0);
        }
    }
    try {
        _module->area()->runOnExitScript();
    } catch (const std::exception &e) {
        error("Source module exit script failed: " + std::string(e.what()), LogChannel::Loading);
        return false;
    }
    try {
        _module->runOnClientLeaveScript();
    } catch (const std::exception &e) {
        error("Source module leave script failed: " + std::string(e.what()), LogChannel::Loading);
    }
    clearDepartingActions();
    // A station open across the change has nothing to return to. It closes
    // before the module is stored, which has an item being upgraded again.
    closeStations();
    sourceWorkingState = prepareCurrentModuleWorkingState(name);
    if (!sourceWorkingState) {
        return false;
    }

    try {
        partyTransitionState = captureResidentPartyActions();
        travellingCompanions = captureTravellingCompanions();
    } catch (const std::exception &e) {
        error(
            "Unable to snapshot Party transition state: " +
                std::string(e.what()),
            LogChannel::Loading);
        return false;
    }

    // Re-entering the same module must inspect the snapshot just captured,
    // not the previously committed visit, and a module that discards its
    // own saved state on entry is built afresh. Other destinations are
    // unaffected because the candidate changed only the source archive
    // and the discarded group. The director is asked all the same, now
    // that the state the game enters with is settled: a destination
    // prepared from anything else is prepared again here, with the exit
    // script already run and the module being left still whole.
    //
    // A candidate whose resources are already committed has nothing left
    // to inspect: restoreSaveLoad moved them into its commit, and only
    // reaches here with no module to leave. This check is also the last
    // point before the commit where the mounted sources may change. The
    // entry autosave, written as the commit begins (commitDestination),
    // publishes without adopting, which keeps it that way: if anything
    // mounted after it, the commit's own refusal would fire with the
    // source session already ended, and the catch would retire to the main
    // menu even though the director kept the module being left whole.
    if (boost::iequals(_module->name(), name) ||
        modulesDiscardedOnEntering(name).count(boost::to_lower_copy(name)) > 0 ||
        (!resourcesCommitted &&
         _services.resource.director.isPreparationStale(
             *prepared.resources, sourceWorkingState))) {
        // The candidate is let go first, and with it the reading of its
        // rooms' models: what is queued is called off and what was read is
        // given back, so the two readings never share the budget. A job
        // already reading keeps what it holds until it ends.
        const std::string requestedName = prepared.requestedName;
        prepared = {};
        try {
            prepared = prepareDestinationModule(
                requestedName, initialSaveRestore, sourceWorkingState);
        } catch (const std::exception &e) {
            error("Failed preparing snapshotted module '" + name +
                      "': " + e.what(),
                  LogChannel::Loading);
            return false;
        }
    }
    endPhase("leaving the source module");
    return true;
}

void Game::commitDestination(ModuleLoad &load) {
    R_PROFILE_ZONE("Game::commitDestination");
    auto &prepared = load.prepared;
    const std::string &name = load.name;
    const bool resourcesCommitted = load.resourcesCommitted;
    auto &sourceWorkingState = load.sourceWorkingState;
    const auto endPhase = [&load](const char *phase) { load.endPhase(phase); };
    bool &commitStarted = load.commitStarted;
    if (load.autoSave) {
        // The music of the area left ends as the loading music plays on.
        _areaMusic.unload();
        writeEntryAutosave(prepared, load.entry, sourceWorkingState);
    }
    commitStarted = true;
    _globalFade.request(GlobalFade::Direction::Out);
    endSourceSession(name);

    if (!resourcesCommitted) {
        _services.resource.director.commitModuleLoad(
            std::move(prepared.resources));
    }

    // Resource publication is the only fallible destination commit.
    // Adopt the frozen source snapshot only after it succeeds, so a
    // destination that never publishes does not alter working state.
    if (sourceWorkingState) {
        _services.resource.director.adoptSaveWorkingState(
            std::move(sourceWorkingState));
    }
    _estimatedSaveSize = estimateSaveSize(
        _services.resource.director.committedSaveWorkingState(),
        !restoresSavedWorld(prepared.context));

    loadInGameMenus();
    endPhase("loading screen, resources and menus");

    showLoadProgress(name, 50);
    render();
    presentLoadFrame();

    if (auto layout = _services.resource.layouts.get(resource::generated::parseIFO(*prepared.ifo).Mod_Entry_Area)) {
        for (const auto &room : layout->rooms) {
            load.rooms.push_back(ModuleLoad::Room {room.name});
        }
    }
}

void Game::readEncounterCreatures(Area &area) {
    std::set<std::string> templates;
    for (const auto &encounter : area.getObjectsByType(ObjectType::Encounter)) {
        templates.merge(static_cast<const Encounter &>(*encounter).creatureTemplates());
    }
    for (const auto &resRef : templates) {
        destroyRuntimeObjectGraph(newCreatureFromBlueprint(resRef));
        loadYield();
    }
}

void Game::buildDestination(ModuleLoad &load) {
    R_PROFILE_ZONE("Game::buildDestination");
    auto &prepared = load.prepared;
    const std::string &name = load.name;
    auto &entry = load.entry;
    const bool initialSaveRestore = load.initialSaveRestore;
    auto &partyTransitionState = load.partyTransitionState;
    auto &travellingCompanions = load.travellingCompanions;
    const auto endPhase = [&load](const char *phase) { load.endPhase(phase); };
    const bool partyCarriedOver = load.partyCarriedOver;
    bool &loaded = load.loaded;
    const auto loadStart = load.loadStart;
    _services.scene.graphs.get(kSceneMain).clear();
    // A module starts with no conversation under way or asked for, and in TSL
    // with no mouse-look hold.
    setDialogUnderWay(false);
    dropConversationRequest();
    _conversationRequestAdmitted = false;
    if (isTSL()) {
        _mouseLookHeld = false;
    }

    const auto &ifo = prepared.ifo;
    ModuleLoadContext context = prepared.context;
    bool restoringSavedWorld = restoresSavedWorld(context);
    const bool resumesWhereSaved = preservesSavedPlacement(context) && !prepared.placesPartyAtEntry;

    // Every module start takes its hour length from the module. A
    // restored save has already set the calendar day and time of day
    // from its own module record; any other start (a new game or a
    // transition) keeps the day and time of day the world had and
    // counts them in the destination's hours.
    if (!initialSaveRestore) {
        restoreWorldTime(*ifo, worldTimeDay(), worldTimeOfDay());
    }

    publishDestinationModule(name, *ifo, restoringSavedWorld);
    _module->setRequestedName(prepared.requestedName);
    _fadeArrival = _globalFade.beginArrival();
    _fadeArrivalModule = _module;
    auto destination = _module;
    auto arrival = _fadeArrival;
    auto stillCurrent = [&]() {
        return destination == _module && arrival == _fadeArrival;
    };
    destination->load(
        name,
        *ifo,
        *prepared.are,
        *prepared.git,
        restoringSavedWorld);
    if (!stillCurrent()) {
        return;
    }
    if (resumesWhereSaved) {
        destination->area()->restoreRestrictions(*prepared.git);
    }
    _loadedModules.insert(std::make_pair(name, destination));
    endPhase("building the area");
    showLoadProgress(name, _loadScreenProgress);
    loadYield();

    // Structural construction is complete and the destination module
    // is now the authoritative script caller. Authored gameplay begins
    // here; failures from this point are terminal rather than rolled
    // back as if arbitrary NWScript mutation were transactional. The
    // creatures run their creation scripts on the area's first update,
    // after the events the load has queued.

    // Only a session without a player character gets the default
    // party; one whose controlled companion was taken out keeps its
    // parked player character.
    if (_party.isEmpty() && !_party.actualPlayer()) {
        loadDefaultParty();
    }
    // A companion or puppet that followed the party here is
    // made again from the record it left with. A follower whose
    // creature was destroyed is still listed with the party, and
    // comes back from its roster record. The party's puppets are
    // made again here too, before the area places the party.
    retireTravellingCompanions(travellingCompanions);
    _party.respawnVacantFollowers();
    for (int puppet : _party.persistedState().puppetIds) {
        _party.getAvailablePuppet(puppet, true);
    }

    // The game makes restored effects, actions and events visible before
    // authored OnLoad/OnEnter scripts inspect or mutate them. Binding
    // remains explicit and graph-local; only publication moves ahead
    // of the entry hooks.
    //
    // A restored world names the party's representations by party
    // identity. The roster is bound on every path by now - rebuilt
    // from the save on a disk load, carried over on a revisit - so
    // each one claims its identity before saved values bind
    // through it.
    if (restoringSavedWorld) {
        registerSavedPartyIdentities(
            *ifo, SerializedIdentityContext::moduleGraph(name));
    }
    bindSavedRuntimeState();

    restorePartyTransitionState(partyTransitionState);
    publishSavedRuntimeState();

    // Whether the world came from persisted state decides what gets
    // restored, not whether the module's authored entry hook runs.
    // Content relies on that hook every time it is entered, including
    // when revisiting a module whose world state is restored. It runs
    // as an event after the area's creature entries.
    destination->signalLoaded();

    // The party is formed anew in the destination: a place that names
    // no one does not come along, the first member there leads, and
    // a party carried over is formed again from its members. The
    // creature under control takes the party's items, each
    // announced once; only then do the other members' carried
    // items join, and a companion leading the party takes the
    // shared inventory.
    _party.removeVacantMembers();
    _party.takeItemsOnModuleLoad();
    signalPartyEquipment();
    if (partyCarriedOver) {
        _party.formAgainOnModuleLoad();
    }
    if (_party.player() && _party.getLeader() != _party.player()) {
        _party.passItemsToLeader();
    }
    destination->loadParty(entry, resumesWhereSaved);
    if (!stillCurrent()) {
        return;
    }
    presentPartyVisualsAgain(partyTransitionState);
    signalKeptEquippedOnLoad();
    endPhase("party and saved state");
    readEncounterCreatures(*destination->area());
    endPhase("reading the encounters' creatures");
    showLoadProgress(name, _loadScreenProgress);
    loadYield();

    info(LogChannel::Loading, "Module '%s' loaded in %d ms", name, toMillis(std::chrono::steady_clock::now() - loadStart));
    logResourceResidency();

    showLoadProgress(name, 100);
    render();
    presentLoadFrame();
    debug(LogChannel::Loading, "Module '%s' showed %d frames while loading, the longest gap %d ms",
          name, _loadFrames, toMillis(_longestLoadGap));

    // The area's music replaces any menu music. It starts on arrival.
    playMusic("");
    _areaMusic.load(_module->area());

    _globalFade.finishLoading(arrival);
    // A conversation that opened during the load keeps its screen.
    if (_screen != Screen::Conversation || !_conversation->isRunning()) {
        openInGame();
    }
    // The arrival gives play the keys, or the area's minigame, which takes the
    // leader out of the scene, its turret starting after the module's load
    // script; every creature then exists for the player at once.
    setInputClass(areaInputClass());
    if (_inputClass == InputClass::Minigame) {
        if (auto leader = _party.getLeader()) {
            leader->setInScene(false);
            _minigameTookLeader = true;
            _module->area()->updatePresence();
        }
    }
    loaded = true;
    // A module whose area declares a swoop race starts it. Its
    // scripts run the race, and end it by leaving the module.
    startSwoopRace();
}

void Game::retireActiveModuleRuntime() {
    _globalFade.invalidateModule();
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
    _lastTarget.reset();
    _nearestObjects.clear();
    // Leaving a module forgets both sightings and both sighting holds, and the
    // autopause delay window and any deferred autopause.
    _autoPauseDelayWindow = 0.0f;
    _deferredAutoPauseDelay = 0.0f;
    _enemySighted = false;
    _mineSighted = false;
    _enemySightingHold = 0.0f;
    _mineSightingHold = 0.0f;
    _enemySightedInPause = false;
    _mineSightedInPause = false;
    _lastRenderedSceneOutput = nullptr;
    _runtimeSessionPlayable = false;

    // This is also the failed-destination cleanup boundary. If construction
    // attached only part of the retained party, Area retirement inspects
    // actual residency and safely ignores every not-yet-attached object.
    retireActiveAreaRuntime();

    std::set<uint32_t> sessionObjectIds;
    for (const auto &object : _party.runtimeObjects()) {
        if (object) sessionObjectIds.insert(object->id());
    }

    _combat.reset();
    // Leaving a module ends the player's pause, a time stop and the rumble
    // patterns playing, and the stop's exclusions go with it. A Time Stop
    // effect applied again afterwards, a restored one included, stops time
    // anew.
    setPausedNow(false);
    _timeStopped = false;
    _timeStopExclusions.clear();
    _rumble.stopAll();
    _module.reset();
    _party.enterModule(std::string());
    _loadedModules.clear();
    std::vector<std::shared_ptr<Object>> retiredObjects;
    for (const auto &[id, object] : _objectById) {
        if (sessionObjectIds.count(id) == 0) {
            retiredObjects.push_back(object);
        }
    }
    for (const auto &object : retiredObjects) {
        destroyRuntimeObjectGraph(object);
    }
    retireSavedObjectGraph();
}

void Game::retireActiveAreaRuntime() {
    _services.game.projectiles.retireAreaRuntime();
    _areaMusic.unload();
    // The area's rooms go with it. The ambient scale carries on into the next
    // area, which eases it from there.
    _soundRoom = nullptr;
    auto module = _module;
    auto area = module ? module->area() : nullptr;
    if (area) {
        area->retirePartyAreaRuntime();
    }
}

void Game::retireSavedObjectGraph() {
    ++_savedGraphGeneration;
    _reservedSavedObjectIds.clear();
    _reservedSavedIdentityNamespace.reset();
    _reservedSavedObjectIdClaims.clear();
    _objectBySavedId.clear();
    _savedIdByObject.clear();
}

void Game::retireRuntimeSession() {
    // Stable-frame save execution is synchronous and cannot ordinarily overlap
    // retirement. A re-entrant retirement from an injected/service callback is
    // an invariant violation; the local request owner in processPendingSave()
    // still remains responsible for terminalization.
    if (_saveInProgress) {
        error("Runtime session retirement re-entered synchronous save execution", LogChannel::Game);
    }
    if (_pendingSave) {
        auto request = std::move(*_pendingSave);
        _pendingSave.reset();
        SaveResult cancelled;
        cancelled.status = SaveStatus::Cancelled;
        cancelled.message = "Runtime session retired before save execution";
        finalizeSaveRequest(request, std::move(cancelled));
    }
    _autoSaveFailure.clear();
    _parsedWorkingState.reset();
    ++_runtimeSessionGeneration;
    // What was read ahead for a load the session did not finish is let go.
    _services.resource.models.endPreparation();
    // Sounds played outside a session, the credits' music among them, play
    // at full.
    _services.audio.mixer.jumpAmbientScale(1.0f);
    _globalFade.resetSession();
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
    _runtimeSessionPlayable = false;
    _screen = Screen::None;
    _containerPointerReturn.reset();
    _stationReturnScreens.clear();
    releasePopupsUnderStation();
    _lastRenderedSceneOutput = nullptr;

    abortPazaak();
    _lastPazaakResult.reset();
    _pazaakDevelopmentSelectedObjectOverride.reset();
    endSwoopRace();
    if (_turret.isActive()) {
        _turret.stop();
    }
    _pendingTurret = PendingTurretRequest();
    _turretLifecycle = MinigameLifecycle();

    if (_conversation) {
        _conversation->cleanupForModuleTransition();
        _conversation = nullptr;
    }
    // A conversation cut off here gives back the pointer its lines hid.
    _conversationHidesPointer = false;

    _services.audio.mixer.stopAll();
    _music.reset();
    _loadMusic.reset();
    _movie.reset();
    _musicResRef.clear();
    _moduleTransitionMovies.clear();
    _movieQueue.clear();
    _scriptMovies.clear();
    _unskippableScriptMovies.clear();
    _evilEndingInProgress = false;
    _endingMusic.reset();
    // A script waiting at a movie belongs to the session left, and never goes
    // on; nor does what was held for it.
    if (_scriptRunner) {
        _scriptRunner->dropWaitingRuns();
    }
    setCursorType(CursorType::Default);
    _cameraType = CameraType::ThirdPerson;
    _savedCameraType = CameraType::ThirdPerson;
    _cameraMode = kOnAStickCameraMode;
    _engineCameraMode = kOnAStickCameraMode;
    _updatedCameraType.reset();
    _followCameraZoom = 1.0f;
    _freeLook = false;
    _hudDrawn = true;
    setInputClass(InputClass::Play);
    // The next session's player is the creature play controls.
    _minigameTookLeader = false;
    disableVideoEffect();
    _scriptVideoEffectHeld = false;
    _playerInputBlocked = false;
    _postDialogCharacterSwitch.reset();
    setPausedNow(false);
    _timeStopped = false;
    _timeStopExclusions.clear();
    _rumble.stopAll();
    _timeStopMilliseconds = 0;
    _timeStopFraction = 0.0;
    _partyCombatMode = false;
    _partyCombatLeader.reset();
    _partyCombatArea.reset();
    _keepStealthInDialog = false;
    _relativeMouseMode = false;
    closeDialogGate();

    _statusSummary.reset();
    if (_hud) {
        _hud->resetStatusSummaryPresentation();
    }

    // Drop GUI-owned object selections, conversation participants and
    // container/party bindings before releasing the runtime graph.
    _hud.reset();
    _inGame.reset();
    _dialog.reset();
    _computer.reset();
    _container.reset();
    _storeGUI.reset();
    _partySelect.reset();
    // The next session's screens load their layouts afresh, without the
    // controls and handlers these screens added to them.
    _services.gui.guis.clear();

    if (_map) {
        _map->retireRuntimeSession();
    }

    // Full-session teardown can follow a partially failed destination load.
    // Retire retained Area residency before Party bindings or the owning
    // Module/Area/Pathfinder disappear. A prior failure cleanup is harmless.
    retireActiveAreaRuntime();

    _combat.reset();
    _party.retireRuntimeSession();

    _services.scene.graphs.get(kSceneMain).clear();
    _module.reset();
    _party.enterModule(std::string());
    _loadedModules.clear();

    // Storage retained by actions, effects or presentation holders remains
    // allocated, but every exact runtime incarnation becomes semantically dead
    // before the registry is emptied and numeric IDs may restart.
    while (!_objectById.empty()) {
        // A copy: unregistering erases the entry, then still uses the object.
        auto object = _objectById.begin()->second;
        unregisterRuntimeObject(object);
    }
    retireSavedObjectGraph();
    _publishedRuntimeObjectIds.clear();
    _nextObjectId = kFirstRuntimeObjectId;
    _effectIds.reset();
    _worldTimeMilliseconds = 0;
    _minutesPerHour = kDefaultMinutesPerHour;
    _worldTimeFraction = 0.0;

    dropScheduledTransition();
    _atStableSavePoint = false;
}

void Game::resetGame() {
    _temporaryDeathRecovery.reset();
    _gameOver = false;
    _endGamePending = false;
    _endGameDelay = 0.0f;
    _showEndGameGui = true;
    _lastPartyMemberTempKilled = script::kObjectInvalid;
    _deathTimeScale = 1.0f;
    // A load started from the death panel's own button comes through here, so
    // the death GUIs are taken down rather than destroyed.
    if (_deathMessage) {
        _deathMessage->hide();
    }
    if (_deathDisplay) {
        _deathDisplay->dismiss();
    }
    _lastTarget.reset();
    _lastTargetLook = false;
    _hostileHilites.clear();
    _nearestObjects.clear();
    _tutorialPending.reset();
    _tutorialsReplaced.clear();
    if (_tutorial) {
        _tutorialPopup->hide();
        finishTutorialWindow(false);
    }
    retireRuntimeSession();

    _quitRequested = false;
    _globalStrings.clear();
    _globalBooleans.clear();
    _globalNumbers.clear();
    _globalLocations.clear();
    _customTokens.clear();
    _saveResourceShadows.clear();

    _party.reset();
    _journal.reset();
    _floatingText.reset();
    _cheatUsed = false;
    _playedTimeFraction = 0.0;
    // The message lists are the session's: a load reads its own back, and a
    // new game starts with none.
    _messageLog.clear();
    // A new game and a load each start the autosave interval afresh.
    _secondsSinceSave = 0.0;
    _saveNumber = 0;
    _scriptAutoSavePending = false;
    // No module has set what a save takes.
    _estimatedSaveSize = 0;
    _services.resource.director.onNewGame();
}

/**
 * Resolve and validate a save without disturbing the running game.
 *
 * Every read goes through the unpublished candidate rather than the director,
 * because the director still answers for the committed session: consulting it
 * here would validate the save that is already loaded. Records that the loader
 * treats as mandatory are proven now, so the failures that used to strand a
 * half-torn-down session are raised while the old one is still authoritative.
 */
Game::PreparedSaveLoad Game::prepareSaveLoad(const resource::SaveSlotDescriptor &slot) {
    R_PROFILE_ZONE("Game::prepareSaveLoad");
    PreparedSaveLoad prepared;
    prepared.session = _services.resource.director.prepareGameLoad(slot);

    prepared.saveInfo = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("savenfo", ResType::Res)));
    if (!prepared.saveInfo) {
        throw ResourceNotFoundException("saveinfo.res not found");
    }
    prepared.nfo = resource::parseNFO(*prepared.saveInfo);

    prepared.globalVars = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("globalvars", ResType::Res)));
    if (!prepared.globalVars) {
        throw ResourceNotFoundException("globalvars.res not found");
    }
    (void)resource::parseGVT(*prepared.globalVars);

    // Optional save-wide records are decoded while the candidate is still private.
    prepared.partyTable = decodeSaveGff(
        prepared.session->findMetadata(ResourceId("partytable", ResType::Res)));
    prepared.inventory = decodeSaveGff(
        prepared.session->findWorking(ResourceId("inventory", ResType::Res)));
    prepared.destination = prepareDestinationModule(
        prepared.nfo.lastModule,
        /*initialSaveRestore=*/true,
        prepared.session->workingState());
    // A save with no state for its module, and an autosave taken on the way
    // into a module, rebuild the player from the save's own player list and
    // start the party where the save's parameters say. An autosave into a
    // module the game had already saved restores that module's world.
    auto params = prepared.saveInfo->findStruct("AUTOSAVEPARAMS");
    const bool templateWorld = prepared.destination.context ==
                               ModuleLoadContext::InitialTemplateRestore;
    if (templateWorld || params) {
        prepared.playerInfo = decodeSaveGff(
            prepared.session->findMetadata(ResourceId("pifo", ResType::Ifo)));
        validateSavedPlayer(*prepared.saveInfo, prepared.playerInfo.get(), templateWorld);
        // An autosave taken on the way into a module resumes as the module is
        // entered.
        prepared.destination.placesPartyAtEntry = !templateWorld || prepared.nfo.pcAutoSave;
        PreparedSaveLoad::AutosaveRestoreState autosave;
        autosave.startWaypoint = params->getString("STARTWAYPOINT");
        if (autosave.startWaypoint == "*") {
            autosave.startWaypoint.clear();
        }
        autosave.pauseDay = params->getUint("TIME_PAUSEDAY");
        autosave.pauseTime = params->getUint("TIME_PAUSETIME");
        autosave.loadMusic = params->getString("LOADMUSIC");
        for (size_t i = 1; i <= kAutosaveMovieCount; ++i) {
            autosave.movies.push_back(params->getString("MOVIE" + std::to_string(i)));
        }
        autosave.statusSummary = params->findStruct("STATUSSUMMARY");
        prepared.autosave = std::move(autosave);
    }
    validatePartyLoad(prepared.partyTable.get());

    return prepared;
}

bool Game::loadGame(const resource::SaveSlotDescriptor &slot, bool fadeMenuMusic) {
    R_PROFILE_ZONE("Game::loadGame");
    assert(!isTransitionPending() && "a save restored while a transition is under way");
    info(LogChannel::Loading, "Loading savegame '%s'", slot.directory.filename().string());
    LoadEpochGuard loadEpochGuard {_timingDiscontinuity};

    // Resolve and validate the replacement before anything is given up. A
    // throw here leaves the current session and its mounts untouched, so the
    // player keeps playing instead of being left with nothing to render, and
    // hears it still.
    auto prepared = prepareSaveLoad(slot);
    // From the main menu its music fades out once the save is checked.
    if (fadeMenuMusic) {
        fadeOutMenuMusic();
    }
    return commitSaveLoad(std::move(prepared));
}

bool Game::loadChosenGame(const resource::SaveSlotDescriptor &slot, bool fadeMenuMusic) {
    bool loaded = false;
    try {
        loaded = loadGame(slot, fadeMenuMusic);
    } catch (const std::exception &e) {
        warn("Unable to load selected save: " + std::string(e.what()), LogChannel::Loading);
    }
    if (!loaded) {
        showMessagePopup("The selected game could not be loaded.");
    }
    return loaded;
}

bool Game::commitSaveLoad(PreparedSaveLoad prepared) {
    const auto slotName = prepared.session->slotDescriptor()->directory.filename().string();
    // A game loaded over a module first lifts the sound mode and mutes every
    // sound; sound fades back in once the load is over, so a load that fails
    // ends with sound on too.
    struct Unmute {
        audio::IAudioMixer *mixer;
        ~Unmute() {
            if (mixer) {
                mixer->setMuted(false);
            }
        }
    } unmute {nullptr};
    if (_module) {
        liftSoundMode();
        _services.audio.mixer.setMuted(true);
        unmute.mixer = &_services.audio.mixer;
    }
    try {
        // Commit. The old runtime and the old mounts retire together, and only
        // then does the candidate become authoritative: no runtime ever
        // observes the other session's resources.
        // A save loads with no loading-screen music, except an autosave of the
        // world's template, which plays the one it recorded.
        _loadMusicResRef.clear();
        if (prepared.autosave) {
            _loadMusicResRef = prepared.autosave->loadMusic;
        }
        resetGame();
        // Entering a module from a save taken on entering it lets go of the
        // left button and the alternate actions key.
        if (prepared.autosave) {
            releaseInputOnModuleEntry();
        }
        _services.resource.director.commitGameLoad(std::move(prepared.session));
        return restoreSaveLoad(std::move(prepared));
    } catch (const std::exception &e) {
        // Past the commit boundary the previous session no longer exists and
        // cannot be restored. Retire whatever was half-built and land on a
        // deliberate screen rather than the blank one an abandoned session
        // leaves behind.
        error("Failed restoring savegame '" + slotName + "': " + std::string(e.what()), LogChannel::Loading);
        retireToMainMenu();
        return false;
    }
}

bool Game::restoreSaveLoad(PreparedSaveLoad prepared) {
    R_PROFILE_ZONE("Game::restoreSaveLoad");
    const NFO &nfo = prepared.nfo;
    _cheatUsed = savedWithCheat(nfo, isTSL());
    // A saved game's module opens its planet's songs, as any module TSL loads
    // does.
    unlockModuleSongs(prepared.destination.name);
    // The loading screen's hints carry on where the saved game left them:
    // TSL keeps the story turns of the first ten areas, KotOR its one. The
    // next story hint of the area is shown.
    _loadScreenHints.restoreTurns(nfo);
    showNextLoadScreenHint(prepared.destination.name, true);
    captureSaveResourceShadow({SaveResourceKind::Nfo, {}}, *prepared.saveInfo);

    // The exact plan inspected before reset now replaces the active module
    // owners. A file changing between preparation and this point is a
    // post-commit failure and follows #325's deliberate terminal policy.
    _services.resource.director.commitModuleLoad(
        std::move(prepared.destination.resources));

    // Restore the save-wide faction table before any module objects can query
    // disposition. A missing or malformed optional FAC starts from fresh base
    // data; it must never preserve relationships from the previous save.
    std::optional<IReputes::State> reputesState;
    try {
        if (auto reputesGff = decodeSaveGff(
                _services.resource.director.findSaveWorking(
                    ResourceId("repute", ResType::Fac)))) {
            captureSaveResourceShadow(
                {SaveResourceKind::FactionTable, {}}, *reputesGff);
            reputesState = _services.game.reputes.parse(*reputesGff);
        }
    } catch (const std::exception &e) {
        warn("Game: invalid repute.fac: " + std::string(e.what()), LogChannel::Resources);
    }
    if (!reputesState) {
        reputesState = _services.game.reputes.baseState();
    }
    _services.game.reputes.replace(std::move(*reputesState));

    // Deserialize global variables, proven present while the candidate was
    // still unpublished.
    deserializeGlobalVariables(*prepared.globalVars);

    // Deserialize the party from records read before retiring the previous session.
    // A save may contain save-wide state without an instantiated module graph;
    // transition autosaves build the module from templates and the player from pifo.ifo.
    const auto &ifo = prepared.destination.ifo;
    replaceCustomTokens(parseCustomTokens(*ifo));
    std::string entry;
    if (restoresSavedWorld(prepared.destination.context)) {
        captureSaveResourceShadow(
            {SaveResourceKind::ModuleIfo, prepared.destination.name}, *ifo);
        const auto moduleIdentityContext =
            SerializedIdentityContext::moduleGraph(prepared.destination.name);
        prepareSavedRuntimeNamespace(*ifo, moduleIdentityContext);

        // Detached save-wide records are deliberately not traversed here:
        // their ObjectId fields do not claim identities in the module graph.
        reserveSavedObjectIds(
            *prepared.destination.git,
            moduleIdentityContext,
            SerializedGraphRoot::AreaGit);
        if (prepared.autosave) {
            restoreWorldTime(
                *ifo, prepared.autosave->pauseDay, prepared.autosave->pauseTime);
            deserializeParty(
                *prepared.playerInfo,
                prepared.partyTable,
                SerializedIdentityContext::detachedRecord("pifo.ifo"));
            entry = prepared.autosave->startWaypoint;
        } else {
            deserializeParty(*ifo, prepared.partyTable, moduleIdentityContext);
        }
    } else {
        if (!prepared.autosave || !prepared.playerInfo) {
            throw ValidationException(
                "Template-world save restore state was not prepared");
        }
        restoreWorldTime(
            *ifo, prepared.autosave->pauseDay, prepared.autosave->pauseTime);
        deserializeParty(
            *prepared.playerInfo,
            prepared.partyTable,
            SerializedIdentityContext::detachedRecord("pifo.ifo"));
        entry = prepared.autosave->startWaypoint;
    }
    // The movies of the transition an autosave was taken on wait again for
    // the module, and so keep the loading screen silent; the load ends with
    // them unplayed.
    if (prepared.autosave) {
        for (const auto &movie : prepared.autosave->movies) {
            listMovie(movie, _moduleTransitionMovies);
        }
    }

    // Party creation clears the detached companion ActionList before binding
    // its representation into the active area.
    auto discardDetachedRosterActions = [](const std::shared_ptr<Creature> &creature) {
        if (!creature) return;
        creature->_savedActionQueue = SavedActionQueue {};
        creature->_savedActionReferencesBound.clear();
        creature->_actions.clear();
        creature->_publishedSavedActions.clear();
    };
    for (const auto &member : _party.members()) {
        if (member.creature && member.creature != _party.player() &&
            member.creature != _party.actualPlayer()) {
            discardDetachedRosterActions(member.creature);
        }
    }
    if (isTSL()) {
        for (int puppet : _party.persistedState().puppetIds) {
            discardDetachedRosterActions(
                _party.getAvailablePuppet(puppet, true));
        }
    }

    // Once the player is loaded, deserialize player's inventory.
    if (prepared.inventory) {
        captureSaveResourceShadow(
            {SaveResourceKind::Inventory, {}}, *prepared.inventory);
        deserializeInventory(*prepared.inventory);
    }

    // The status reports pending when the save was made: TSL keeps them with
    // the party, in the last entry of its cost multipliers, and an autosave
    // taken on the way into a module with the entry, which has the last word.
    if (isTSL() && prepared.partyTable) {
        if (auto tail = partyListTail(*prepared.partyTable, kPartyCostMultiplierList)) {
            _statusSummary.restore(*tail);
        }
    }
    if (prepared.autosave && prepared.autosave->statusSummary) {
        _statusSummary.restore(*prepared.autosave->statusSummary);
    }

    const bool loaded = loadPreparedModule(
        std::move(prepared.destination),
        std::move(entry),
        /*initialSaveRestore=*/true,
        /*resourcesCommitted=*/true);
    _moduleTransitionMovies.clear();
    return loaded;
}

void Game::validatePartyLoad(const resource::Gff *partyTable) const {
    if (!partyTable) {
        return;
    }

    const auto state = parsePartyTable(*partyTable).party;
    const auto validNpc = [this](int npc) {
        const int count = isTSL()
                              ? static_cast<int>(Party::kK2NpcCount)
                              : static_cast<int>(Party::kK1NpcCount);
        return npc >= 0 && npc < count;
    };
    if (state.controlledNpc != -1 && !validNpc(state.controlledNpc)) {
        throw ValidationException("PartyTable controlled NPC is out of range");
    }

    std::set<int> members;
    for (int npc : state.memberIds) {
        if (npc != kNpcPlayer && !validNpc(npc)) {
            throw ValidationException("PartyTable member is out of range");
        }
        if (!members.insert(npc).second) {
            throw ValidationException("PartyTable contains a duplicate member");
        }
    }
    if (state.leader != -1 && state.leader != kNpcPlayer &&
        members.count(state.leader) == 0) {
        throw ValidationException("PartyTable leader is not an active member");
    }

    std::set<int> puppets;
    for (int puppet : state.puppetIds) {
        if (!isTSL() || puppet < 0 ||
            puppet >= static_cast<int>(Party::kMaxPuppetCount)) {
            throw ValidationException("PartyTable puppet is out of range");
        }
        if (!puppets.insert(puppet).second) {
            throw ValidationException("PartyTable contains a duplicate puppet");
        }
    }
}

std::map<int, std::string> Game::parseCustomTokens(
    const resource::Gff &ifoGff) const {

    std::map<int, std::string> result;
    for (const auto &entry : ifoGff.getList("Mod_Tokens")) {
        uint32_t token = 0;
        if (!entry->readDword(token, "Mod_TokensNumber") ||
            token > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
            continue;
        }
        result[static_cast<int>(token)] = entry->getString("Mod_TokensValue");
    }
    return result;
}

void Game::replaceCustomTokens(std::map<int, std::string> tokens) {
    _customTokens = std::move(tokens);
}

void Game::deserializeGlobalVariables(resource::Gff &gvtGff) {
    captureSaveResourceShadow({SaveResourceKind::GlobalVars, {}}, gvtGff);
    GVT gvt = resource::parseGVT(gvtGff);
    _globalStrings.clear();
    _globalBooleans.clear();
    _globalNumbers.clear();
    _globalLocations.clear();

    for (auto &[name, value] : gvt.strings) {
        setGlobalString(name, value);
    }

    for (auto &[name, value] : gvt.booleans) {
        setGlobalBoolean(name, value);
    }

    for (auto &[name, value] : gvt.numbers) {
        setGlobalNumber(name, value);
    }

    for (auto &[name, value] : gvt.locations) {
        auto &[pos, rot] = value;
        setGlobalLocation(name, std::make_shared<Location>(pos, rot));
    }
}

void Game::deserializeParty(
    resource::Gff &ifoGff,
    const std::shared_ptr<Gff> &ptGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    resetGalaxyMap();

    std::shared_ptr<Gff> pcGff;
    const auto &players = ifoGff.getList("Mod_PlayerList");
    if (!players.empty()) {
        const int controlledNpc =
            ptGff ? parsePartyTable(*ptGff).party.controlledNpc : -1;
        // K2 may mark the controlled module creature primary even while
        // pc.utc holds a distinct canonical player. PARTYTABLE is authoritative.
        if (controlledNpc != -1) {
            try {
                pcGff = decodeSaveGff(
                    _services.resource.director.findSaveWorking(ResourceId("pc", ResType::Utc)));
            } catch (const std::exception &e) {
                warn("Game: invalid pc.utc: " + std::string(e.what()), LogChannel::Resources);
            }
        }
    }

    publishPartyRuntimeState(ifoGff, ptGff, pcGff, moduleIdentityContext);
}

void Game::publishPartyRuntimeState(
    resource::Gff &ifoGff,
    const std::shared_ptr<resource::Gff> &ptGff,
    const std::shared_ptr<resource::Gff> &pcGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    if (ptGff) {
        captureSaveResourceShadow({SaveResourceKind::PartyTable, {}}, *ptGff);
        deserializeGalaxyMap(*ptGff);
        uint32_t gold = 0;
        if (ptGff->readDword(gold, "PT_GOLD")) {
            _party.takeGold(_party.gold());
            _party.giveGold(gold);
        }

        uint32_t xp = 0;
        if (ptGff->readDword(xp, "PT_XP_POOL")) {
            // Restore the party pool before any member is added; members keep
            // their own saved experience and companions catch up with the pool.
            _party.setXP(xp);
        }

        replacePartyTable(parsePartyTable(*ptGff));
        deserializePazaakPartyTable(*ptGff);
    }

    const auto &players = ifoGff.getList("Mod_PlayerList");
    if (players.empty()) {
        return;
    }

    // The player's record is read as a party member's.
    const auto &playerRecord = *players.front();
    auto modulePlayer = newObjectFromRecord<Creature>(
        playerRecord, moduleIdentityContext,
        [&playerRecord, &moduleIdentityContext](Creature &creature) {
            creature.deserializeAsPartyMember(playerRecord, moduleIdentityContext);
        },
        std::string(kSceneMain), *this, _services);
    modulePlayer->captureSaveRecord(
        *players.front(), moduleIdentityContext, {SaveRecordOriginKind::ModulePlayer, {}});
    if (modulePlayer->tag().empty()) {
        modulePlayer->setTag(kObjectTagPlayer);
    }

    auto actualPlayer = modulePlayer;
    const auto &partyState = _party.persistedState();
    // PT_CONTROLLED_NP, not Mod_IsPrimaryPlr, defines whether pc.utc is the
    // canonical player distinct from the currently controlled module creature.
    if (partyState.controlledNpc != -1 && pcGff) {
        const auto pcIdentityContext =
            SerializedIdentityContext::detachedRecord("pc.utc");
        actualPlayer = newCreature(*pcGff, pcIdentityContext);
        actualPlayer->captureSaveRecord(
            *pcGff, pcIdentityContext, {SaveRecordOriginKind::PrimaryPlayerUtc, {}});
    }

    _party.setPlayer(modulePlayer);
    _party.setActualPlayer(actualPlayer);
    if (partyState.controlledNpc != -1 &&
        !_party.bindRosterCreature(
            {RosterKind::Npc, partyState.controlledNpc}, modulePlayer)) {
        throw ValidationException(
            "Controlled NPC could not bind its logical roster slot");
    }

    if (ptGff) {
        deserializePartyMembers(*ptGff);
        deserializeJournal(*ptGff);
    } else {
        _party.addMember(kNpcPlayer, actualPlayer);
    }
}

void Game::registerSavedPartyIdentities(
    const resource::Gff &ifoGff,
    const SerializedIdentityContext &moduleIdentityContext) {
    auto claim = [&](const resource::Gff &record) {
        uint32_t kind = 0;
        if (!record.readDword(kind, "PartyIdKind")) {
            return;
        }
        const int slot = record.getInt("PartyIdSlot");
        std::shared_ptr<Creature> creature;
        switch (kind) {
        case kSavedPartyIdentityCanonicalPlayer:
            creature = _party.actualPlayer();
            break;
        case kSavedPartyIdentityPuppet:
            creature = _party.rosterCreature({RosterKind::Puppet, slot});
            break;
        case kSavedPartyIdentityNpc:
            creature = _party.rosterCreature({RosterKind::Npc, slot});
            break;
        default:
            break;
        }
        // A slot the party no longer holds leaves its identity unclaimed, and
        // a saved value that names it reads as the invalid object.
        if (!creature) {
            return;
        }
        registerSavedObjectIdentity(
            record.getUint("ObjectId"), creature, moduleIdentityContext,
            /*assignIdentity=*/false);
    };
    for (const auto &player : ifoGff.getList("Mod_PlayerList")) {
        claim(*player);
    }
    for (const auto &record : ifoGff.getList("Mod_PartyObjIds")) {
        claim(*record);
    }
}

Game::PartyTable Game::parsePartyTable(const resource::Gff &ptGff) const {
    PartyTable table;
    Party::PersistedState &state = table.party;
    state.pcName = ptGff.getString("PT_PCNAME");
    // GFF labels are capped at sixteen bytes. KotOR II stores the
    // component count under this exact truncated label.
    state.itemComponent = ptGff.getUint("PT_ITEM_COMPONEN");
    state.itemChemical = ptGff.getUint("PT_ITEM_CHEMICAL");
    state.swoopUpgrades[0] = ptGff.getUint("PT_SWOOP1");
    state.swoopUpgrades[1] = ptGff.getUint("PT_SWOOP2");
    state.swoopUpgrades[2] = ptGff.getUint("PT_SWOOP3");
    state.playedSeconds = ptGff.getUint("PT_PLAYEDSECONDS");
    uint32_t playedMinutes = ptGff.getUint("PT_PLAYEDMINUTES");
    if (playedMinutes != 0) {
        state.playedSeconds = playedMinutes * 60;
    }
    state.controlledNpc = ptGff.getInt("PT_CONTROLLED_NP", -1);
    state.soloMode = ptGff.getBool("PT_SOLOMODE");

    const auto memberList = ptGff.getList("PT_MEMBERS");
    size_t memberCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_MEMBERS"), memberList.size()), 2);
    for (size_t index = 0; index < memberCount; ++index) {
        int npc = memberList[index]->getInt("PT_MEMBER_ID", -1);
        state.memberIds.push_back(npc);
        if (memberList[index]->getBool("PT_IS_LEADER")) {
            state.leader = npc;
        }
    }

    const auto puppetList = ptGff.getList("PT_PUPPETS");
    size_t puppetCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_PUPPETS"), puppetList.size()),
        Party::kMaxPuppetCount);
    for (size_t index = 0; index < puppetCount; ++index) {
        state.puppetIds.push_back(puppetList[index]->getInt("PT_PUPPET_ID", -1));
    }

    const auto availableNpcs = ptGff.getList("PT_AVAIL_NPCS");
    size_t npcCount = std::min(
        availableNpcs.size(), isTSL() ? Party::kK2NpcCount : Party::kK1NpcCount);
    for (size_t npc = 0; npc < npcCount; ++npc) {
        state.npcAvailable[npc] = availableNpcs[npc]->getBool("PT_NPC_AVAIL");
        state.npcSelectable[npc] = static_cast<int>(availableNpcs[npc]->getUint("PT_NPC_SELECT", 1));
    }

    const auto influences = ptGff.getList("PT_INFLUENCE");
    for (size_t npc = 0; npc < std::min(influences.size(), Party::kMaxNpcCount); ++npc) {
        state.influence[npc] = influences[npc]->getInt("PT_NPC_INFLUENCE", -1);
    }

    const auto availablePuppets = ptGff.getList("PT_AVAIL_PUPS");
    for (size_t puppet = 0;
         puppet < std::min(availablePuppets.size(), Party::kMaxPuppetCount);
         ++puppet) {
        state.puppetAvailable[puppet] =
            availablePuppets[puppet]->getBool("PT_PUP_AVAIL");
        state.puppetSelectable[puppet] =
            static_cast<int>(availablePuppets[puppet]->getUint("PT_PUP_SELECT", 1));
    }

    state.aiState = ptGff.getInt("PT_AISTATE");
    state.followState = ptGff.getInt("PT_FOLLOWSTATE");
    if (auto galaxy = ptGff.findStruct("GlxyMap")) {
        state.galaxyPointCount = galaxy->getUint("GlxyMapNumPnts");
        uint32_t mask = galaxy->getUint("GlxyMapPlntMsk");
        for (size_t planet = 0; planet < Party::kGalaxyPlanetCount; ++planet) {
            state.planetAvailable[planet] = (mask & (1u << planet)) != 0;
            state.planetSelectable[planet] = (mask & (1u << (planet + 16))) != 0;
        }
        state.selectedPlanet = galaxy->getInt("GlxyMapSelPnt", -1);
    }
    // TSL keeps whether the map and regeneration are disabled in the last
    // entry of the base items' cost multipliers.
    if (const auto tail = partyListTail(ptGff, kPartyCostMultiplierList)) {
        state.mapDisabled = tail->getBool("PT_DISABLEMAP");
        state.regenerationDisabled = tail->getBool("PT_DISABLEREGEN");
    }
    // TSL keeps the party's forfeit conditions, and the one last broken, in
    // the side deck's last entry.
    if (const auto tail = partyListTail(ptGff, kPartySideDeckList)) {
        state.forfeitViolation = tail->getInt("FORFEITVIOL");
        state.forfeitConditions = tail->getInt("FORFEITCONDS");
    }
    for (const auto &entry : ptGff.getList(kPartyCostMultiplierList)) {
        state.baseItemCostMultipliers.push_back(entry->getFloat("PT_COST_MULT_VAL", 1.0f));
    }
    for (const auto &entry : ptGff.getList("PT_ITEM_COST_LST")) {
        state.itemCostMultipliers.insert_or_assign(
            entry->getString("PT_ITEM_COST_TAG"), entry->getFloat("PT_ITEM_COST_VAL", 1.0f));
    }

    for (const auto &entry : ptGff.getList("PT_DLG_MSG_LIST")) {
        table.dialogMessages.push_back(
            {entry->getString("PT_DLG_MSG_SPKR"), entry->getString("PT_DLG_MSG_MSG")});
    }
    // The saved colour is the highlight flag.
    auto logMessage = [](const Gff &entry, const char *colorLabel, const char *typeLabel, const char *textLabel,
                         MessageLog::Buffer buffer) {
        uint8_t color = 0;
        uint32_t type = MessageLog::kDebugInfoMessageType;
        entry.readByte(color, colorLabel);
        entry.readDword(type, typeLabel);
        return MessageLog::Entry {
            type, color == 1 ? MessageLog::Style::Combat : MessageLog::Style::Normal, entry.getString(textLabel), buffer};
    };
    for (const auto &entry : ptGff.getList("PT_FB_MSG_LIST")) {
        table.logMessages.push_back(
            logMessage(*entry, "PT_FB_MSG_COLOR", "PT_FB_MSG_TYPE", "PT_FB_MSG_MSG", MessageLog::Buffer::Messages));
    }
    for (const auto &entry : ptGff.getList("PT_COM_MSG_LIST")) {
        table.logMessages.push_back(
            logMessage(*entry, "PT_COM_MSG_COOR", "PT_COM_MSG_TYPE", "PT_COM_MSG_MSG", MessageLog::Buffer::Combat));
    }
    // PT_TUT_WND_SHOWN holds one bit per tutorial window, eight windows to a
    // byte. A missing field leaves every tutorial unseen.
    const auto tutorialShown = ptGff.getData("PT_TUT_WND_SHOWN");
    const size_t tutorialBytes = std::min(
        tutorialShown.size(), isTSL() ? Party::kTutorialShownBytes : Party::kK1TutorialShownBytes);
    for (size_t byte = 0; byte < tutorialBytes; ++byte) {
        const auto bits = static_cast<uint8_t>(tutorialShown[byte]);
        for (int bit = 0; bit < 8; ++bit) {
            if ((bits & (1 << bit)) != 0) {
                state.tutorialsShown.insert(static_cast<int>(byte) * 8 + bit);
            }
        }
    }
    return table;
}

void Game::replacePartyTable(PartyTable table) {
    // The saved message lists are appended back to the log's lists.
    for (auto &message : table.dialogMessages) {
        _messageLog.addDialog(std::move(message.speaker), std::move(message.text));
    }
    for (auto &message : table.logMessages) {
        _messageLog.add(message.type, message.style, std::move(message.text), message.buffer);
    }
    _party.loadPersistedState(std::move(table.party));
}

void Game::resetGalaxyMap() {
    // K1 takes its planet count from content; K2 ignores the table and always
    // carries sixteen rows.
    auto planetary = _services.resource.twoDas.get("planetary");
    _party.galaxyMap().reset(_gameId, planetary ? planetary->getRowCount() : 0);
}

void Game::deserializeGalaxyMap(resource::Gff &ptGff) {
    _party.galaxyMap().loadFromPartyTable(ptGff);
}

void Game::deserializePazaakPartyTable(resource::Gff &ptGff) {
    const auto &pazaakCards = ptGff.getList("PT_PAZAAKCARDS");
    const auto &pazaakSide = ptGff.getList(kPartySideDeckList);
    // The saved list holds a count of each of the title's card types, then
    // one more entry that is not a card and stays out of the collection.
    const size_t cardTypes = isTSL() ? Party::kK2PazaakCardTypes : Party::kK1PazaakCardTypes;
    if (pazaakCards.size() == cardTypes + 1 &&
        pazaakSide.size() == Party::kK1PazaakSideDeckSize) {
        Party::PazaakCardCounts counts {};
        Party::PazaakSideDeck sideDeck;
        bool valid = true;
        for (size_t i = 0; i < cardTypes; ++i) {
            counts[i] = pazaakCards[i]->getInt("PT_PAZAAKCOUNT", -1);
            valid = valid && counts[i] >= 0;
        }
        bool allEmpty = true;
        bool allSelected = true;
        Party::PazaakCardCounts selectedCounts {};
        for (size_t i = 0; i < sideDeck.size(); ++i) {
            sideDeck[i] = pazaakSide[i]->getInt("PT_PAZSIDECARD", -2);
            allEmpty = allEmpty && sideDeck[i] == -1;
            bool owned = sideDeck[i] >= 0 && static_cast<size_t>(sideDeck[i]) < cardTypes;
            allSelected = allSelected && owned;
            if (owned) {
                ++selectedCounts[sideDeck[i]];
            }
        }
        valid = valid && (allEmpty || allSelected);
        if (allSelected) {
            for (size_t i = 0; i < cardTypes; ++i) {
                valid = valid && selectedCounts[i] <= counts[i];
            }
        }
        if (valid) {
            _party.setPazaakData(std::move(counts), std::move(sideDeck), cardTypes);
        } else {
            warn("Game: invalid Pazaak state in PARTYTABLE.res", LogChannel::Loading);
        }
    } else if (!pazaakCards.empty() || !pazaakSide.empty()) {
        warn("Game: invalid Pazaak list sizes in PARTYTABLE.res", LogChannel::Loading);
    }

}

void Game::saveNpcState(int npc) {
    // The game bounds the roster flat, then treats an empty slot as nothing to
    // save rather than an error.
    if (npc < 0 || npc >= static_cast<int>(Party::kMaxNpcCount)) {
        return;
    }
    auto creature = _party.getAvailableMember(npc);
    if (!creature) {
        return;
    }

    saveRosterState({RosterKind::Npc, npc}, *creature);
}

void Game::saveRosterState(
    const RosterIdentity &identity,
    const Creature &creature) {
    saveRosterRecord(identity, SaveWideSnapshotBuilder::availableNpcRecord(*this, creature));
}

void Game::saveRosterRecord(
    const RosterIdentity &identity,
    ByteBuffer record) {
    if (!_party.isRosterIdentityValid(identity)) {
        throw ValidationException("Roster slot is outside the title range");
    }
    const std::string prefix =
        identity.kind == RosterKind::Npc ? "availnpc" : "availpup";
    auto committed = _services.resource.director.committedSaveWorkingState();
    if (!committed) {
        committed = std::make_shared<const resource::SaveWorkingState>();
    }
    auto candidate =
        resource::SaveWorkingStateCandidate::fromCommitted(std::move(committed));
    candidate.put(
        ResourceId(prefix + std::to_string(identity.slot), ResType::Utc),
        std::move(record));
    _services.resource.director.adoptSaveWorkingState(candidate.freeze());
}

std::shared_ptr<Creature> Game::materializeRosterCreature(
    const RosterIdentity &identity) {
    if (!_party.isRosterAvailable(identity)) return nullptr;
    if (auto existing = _party.rosterCreature(identity)) return existing;

    const std::string prefix =
        identity.kind == RosterKind::Npc ? "availnpc" : "availpup";
    const std::string name = prefix + std::to_string(identity.slot);
    std::shared_ptr<Gff> record;
    try {
        record = decodeSaveGff(
            _services.resource.director.findSaveWorking(
                ResourceId(name, ResType::Utc)));
    } catch (const std::exception &e) {
        warn("Game: invalid " + name + ".utc: " + std::string(e.what()), LogChannel::Resources);
        return nullptr;
    }
    if (!record) {
        warn("Game: missing " + name + ".utc", LogChannel::Resources);
        return nullptr;
    }

    // A creature made from its roster record takes the record's word on
    // whether its creation script has run: a companion that has been in the
    // game does not run it, or the heartbeat that follows it, a second time.
    const auto context =
        SerializedIdentityContext::detachedRecord(name + ".utc");
    auto creature = newCreature(*record, context);
    try {
        creature->captureSaveRecord(
            *record,
            context,
            {identity.kind == RosterKind::Npc
                 ? SaveRecordOriginKind::AvailableNpc
                 : SaveRecordOriginKind::AvailablePuppet,
             std::to_string(identity.slot)});
        if (!_party.bindRosterCreature(identity, creature)) {
            throw ValidationException("Could not bind materialized roster creature");
        }
        // Initial restoration performs one graph-wide bind/publication after
        // every object exists. A lazy GetNPCObject call in an
        // already playable session must complete the same detached-record
        // publication for this one newly materialized object immediately.
        if (_runtimeSessionPlayable) {
            creature->resolveSavedReferences(
                [this, context](uint32_t id) {
                    return resolveSerializedObjectReference(id, context);
                });
            creature->bindSavedRuntimeState();
            creature->publishSavedRuntimeState();
        }
    } catch (...) {
        destroyRuntimeObjectGraph(creature);
        throw;
    }
    return creature;
}

bool Game::killRosterCreature(const RosterIdentity &identity) {
    auto creature = _party.rosterCreature(identity);
    if (!creature) {
        _party.clearRosterCreature(identity);
        return false;
    }
    // A creature that leads hands the lead to the player character, quietly,
    // as it starts to fade out, which is at once. The change of leader runs
    // its script at once, and a creature that script kills or destroys is
    // gone already. Otherwise its place in the party stays, naming nothing,
    // and the events still pending for it go with it.
    if (_party.getLeader() == creature) {
        _party.leadWithPlayerCharacter();
        if (_party.rosterCreature(identity) != creature) {
            return true;
        }
    }
    _party.vacateMemberEntries(*creature);
    if (_module) {
        _module->dropPendingEvents(*creature);
    }
    if (_module && _module->area()) {
        _module->area()->retirePartyMemberAreaRuntime(creature);
    }
    destroyRuntimeObjectGraph(creature);
    return true;
}

void Game::deserializePartyMembers(resource::Gff &ptGff) {
    auto savedMembers = ptGff.getList("PT_MEMBERS");
    size_t memberCount = std::min<size_t>(
        std::min<size_t>(ptGff.getUint("PT_NUM_MEMBERS"), savedMembers.size()), 2);
    savedMembers.resize(memberCount);
    auto leader = std::find_if(savedMembers.begin(), savedMembers.end(), [](auto &member) {
        return member->getBool("PT_IS_LEADER");
    });

    auto addMember = [&](resource::Gff &memberGff) {
        int32_t npc = -1;
        if (!memberGff.readInt(npc, "PT_MEMBER_ID")) {
            warn("Game: missing PT_MEMBER_ID", LogChannel::Loading);
            return;
        }
        if (_party.isMember(npc)) {
            return;
        }

        const bool controlled =
            npc == _party.persistedState().controlledNpc &&
            _party.player() != _party.actualPlayer();
        auto member = controlled ? _party.player() : _party.getAvailableMember(npc, true);
        if (!member) {
            warn("Game: NPC is not available: " + std::to_string(npc), LogChannel::Loading);
            return;
        }
        if (!controlled) {
            _party.spawnIntoPlayerFaction(*member);
        }

        _party.addMember(npc, member);
    };

    // Party leader is the first runtime member. A controlled companion is the
    // module player while pc.utc remains the actual player in limbo.
    if (leader != savedMembers.end()) {
        addMember(**leader);
    }

    auto actualPlayer = _party.actualPlayer();
    // While a companion is controlled in its place, the player character is
    // out of the world and no member of the party; PT_MEMBERS lists only the
    // followers.
    const bool canonicalPlayerIsActive = _party.persistedState().controlledNpc == -1;
    if (canonicalPlayerIsActive && actualPlayer && !_party.isMember(*actualPlayer)) {
        _party.addMember(kNpcPlayer, actualPlayer);
    }

    if (_party.player() != actualPlayer &&
        !_party.isMember(_party.persistedState().controlledNpc)) {
        _party.addMember(_party.persistedState().controlledNpc, _party.player());
    }

    for (auto &savedMember : savedMembers) {
        if (leader == savedMembers.end() || savedMember != *leader) {
            addMember(*savedMember);
        }
    }
    // The leader joins first, but the companions keep the order they were saved in.
    std::vector<int> joinOrder;
    for (const auto &savedMember : savedMembers) {
        joinOrder.push_back(savedMember->getInt("PT_MEMBER_ID", -1));
    }
    _party.setJoinOrder(joinOrder);
}

// A saved sort the journal's screen offers is taken; without one, the sort
// last chosen stays.
void Game::deserializeJournal(const resource::Gff &ptGff) {
    if (ptGff.has("JNL_SortOrder")) {
        const int sortOrder = ptGff.getInt("JNL_SortOrder");
        if (sortOrder >= 0 && sortOrder < Journal::kSortOrderCount) {
            _journal.setSortOrder(sortOrder);
        }
    }
    for (const auto &jnlEntry : ptGff.getList("JNL_Entries")) {
        std::string plotId(jnlEntry->getString("JNL_PlotID"));
        if (plotId.empty()) {
            warn("Game: missing JNL_PlotID", LogChannel::Loading);
            continue;
        }
        int state = jnlEntry->getInt("JNL_State");
        uint32_t date = jnlEntry->getUint("JNL_Date");
        uint32_t time = jnlEntry->getUint("JNL_Time");
        int shownEntry = state;
        jnlEntry->readInt(shownEntry, "JNL_ShownEntry");
        _journal.restoreEntry(std::move(plotId), state, date, time, shownEntry);
    }
}

void Game::deserializeInventory(resource::Gff &inventoryGff) {
    std::shared_ptr<Creature> player = _party.actualPlayer();
    if (!player) {
        return;
    }
    player->deserializeOwnedItems(
        inventoryGff,
        SerializedIdentityContext::detachedRecord("inventory.res"),
        SaveRecordOriginKind::PartyInventoryItem,
        "inventory");
}

bool Game::loadParty() {
    std::shared_ptr<Gff> ifo(_services.resource.gffs.get("module", ResType::Ifo));
    if (!ifo) {
        throw ResourceNotFoundException("module.ifo not found");
    }

    return true;
}

void Game::loadDefaultParty() {
    _party.initializeNewGameState();
    std::string member1, member2, member3;
    _party.defaultMembers(member1, member2, member3);

    // A member without a template is left out.
    std::shared_ptr<Creature> player =
        member1.empty() ? nullptr : newCreatureFromBlueprint(member1);
    if (player) {
        player->setTag(kObjectTagPlayer);
        // The stand-in is the player character, in the player faction.
        player->setPC(true);
        player->setFaction(Faction::Player);
        player->setImmortal(true);
        _party.addMember(kNpcPlayer, player);
        _party.setPlayer(player);
        _party.setActualPlayer(player);
    }
    if (auto companion = member2.empty() ? nullptr : newCreatureFromBlueprint(member2)) {
        companion->setImmortal(true);
        companion->equip("g_w_dblsbr001");
        _party.addAvailableMember(0, companion);
        _party.addMember(0, companion);
    }
    if (auto companion = member3.empty() ? nullptr : newCreatureFromBlueprint(member3)) {
        companion->setImmortal(true);
        _party.addAvailableMember(1, companion);
        _party.addMember(1, companion);
    }
}

void Game::setCursorType(CursorType type) {
    _pointer->setType(type);
}

// Movies are listed and queued by their names in lower case.
static bool listsMovie(const std::vector<std::string> &list, const std::string &movie) {
    return std::find(list.begin(), list.end(), movie) != list.end();
}

// A script's movie shares one list with the movies of scheduled transitions:
// it plays the movies still queued there first, then itself, and empties the
// list. Area music set to play through movies plays on through the whole list
// as the script's movie says.
bool Game::playVideo(const std::string &name, bool streamingMusic) {
    const std::string movie = boost::to_lower_copy(name);
    const bool listed = listsMovie(_moduleTransitionMovies, movie);
    if (!listMovie(movie, _moduleTransitionMovies)) {
        return false;
    }
    if (!listed) {
        _movieQueue.push_back({movie, streamingMusic, true});
    }
    for (auto &queued : _movieQueue) {
        if (listsMovie(_moduleTransitionMovies, queued.name)) {
            queued.streamingMusic = streamingMusic;
        }
    }
    // The transition then has no movies left for its load to come with.
    _moduleTransitionMovies.clear();
    playQueuedMovies();
    return true;
}

// TSL's end scripts keep the games finished, by side, in this global.
static constexpr char kGameCompleteGlobal[] = "GBL_GAME_COMPLETE";
// KotOR's evil ending: its movie, and the music that starts with each list of
// movies and plays once, at most until the credits end.
static constexpr char kEvilEndingMovie[] = "55";
static constexpr char kEvilEndingMusic[] = "evil_ending";

void Game::tellGameCompleted() {
    setGlobalNumber(kGameCompleteGlobal, std::clamp(_options.game.gameCompleted, 0, kMaxGlobalNumber));
}

void Game::queueMovie(const std::string &name, bool skippable) {
    const size_t listed {_scriptMovies.size()};
    if (listMovie(name, _scriptMovies) && _scriptMovies.size() > listed && !skippable) {
        _unskippableScriptMovies.insert(_scriptMovies.back());
    }
}

// The script's movies play ahead of the movies waiting for a transition's
// module, which stay queued for it.
bool Game::playMovieQueue() {
    if (!isTSL() && listsMovie(_scriptMovies, kEvilEndingMovie)) {
        _evilEndingInProgress = true;
    }
    std::deque<QueuedMovie> movies;
    for (const auto &name : _scriptMovies) {
        movies.push_back({name, false, _unskippableScriptMovies.count(name) == 0});
    }
    _movieQueue.insert(_movieQueue.begin(), movies.begin(), movies.end());
    _scriptMovies.clear();
    _unskippableScriptMovies.clear();
    playQueuedMovies();
    return static_cast<bool>(_movie);
}

void Game::playQueuedMovies() {
    if (_movie) {
        return;
    }
    if (_evilEndingInProgress) {
        playEndingMusic();
    }
    playNextMovie();
}

// The ending music starts over, cutting off a conversation's track, and plays
// once as movies do, at the movie volume, in place of the movies' own sound.
void Game::playEndingMusic() {
    if (_endingMusic) {
        _endingMusic->stop();
    }
    _areaMusic.playDialogAmbientTrack({});
    _endingMusic = playMusicTrack(_services, kEvilEndingMusic, AudioType::Movie, std::nullopt);
}

// The area's music starts, in TSL perhaps taking over the loading-screen
// music, and any loading-screen music left ends. The loading screen has
// already ended the menu music. A swoop race with music of its own plays it
// over the area's.
void Game::handAudioToArea() {
    if (_musicResRef.empty()) {
        _areaMusic.setNight(isNightTime());
        _areaMusic.start();
    }
    stopLoadMusic();
}

void Game::playMusic(const std::string &resRef) {
    if (_musicResRef == resRef) {
        return;
    }
    if (_music) {
        _music->stop();
        _music.reset();
    }
    _musicResRef = resRef;
    _musicRetrySeconds = 0.0f;
    // Menu music suspends the area music.
    if (!resRef.empty()) {
        _areaMusic.stopSounds();
    }
}

// A new game, TSL's character generation and the module picker set the
// loading-screen music from the module's row of the loading-screen table.
void Game::setLoadMusicForModule(const std::string &moduleName) {
    _loadMusicResRef = loadMusicForModule(moduleName);
}

std::string Game::loadMusicForModule(const std::string &moduleName) {
    return _loadScreen ? _loadScreen->musicResRef(moduleName) : "";
}

// The menu music's short fade, which a loading screen waits out.
static constexpr float kLoadScreenMenuMusicMilliseconds = 500.0f;

// Every loading screen shown with music starts it: the menu music stops;
// nothing starts while transition movies are listed for the load; music that
// is there but not playing is resumed; else the set track starts, looping, in
// the streamed music group, at that group's volume.
void Game::startLoadMusic() {
    // A loading screen ends the menu music, with or without music of its own,
    // and waits its fade out before the load: the load runs no frames.
    if (_music) {
        waitOutMenuMusic(kLoadScreenMenuMusicMilliseconds, kLoadScreenMenuMusicMilliseconds);
    }
    _musicResRef.clear();
    // A load while a transition's movies are listed stays silent, and leaves
    // any loading-screen music as the movies hold it.
    if (!_moduleTransitionMovies.empty()) {
        return;
    }
    if (_loadMusic) {
        if (!_loadMusic->isPlaying()) {
            _loadMusic->resume();
        }
        return;
    }
    if (_loadMusicResRef.empty()) {
        return;
    }
    _loadMusic = playMusicTrack(_services, _loadMusicResRef, AudioType::Music, kMusicSoundGroup, true);
}

// KotOR's loading screen stops the loading music when it goes; both titles
// stop it when the area's sounds start, and TSL when character generation
// ends.
void Game::stopLoadMusic() {
    if (_loadMusic) {
        _loadMusic->stop();
        _loadMusic.reset();
    }
}

// The menu music starts a fade over 2500 ms; only the sound runs until 750 ms
// of real time have passed, and then the menu music stops at once.
static constexpr float kMenuMusicFadeMilliseconds = 2500.0f;
static constexpr float kMenuMusicWaitMilliseconds = 750.0f;

void Game::fadeOutMenuMusic() {
    waitOutMenuMusic(kMenuMusicFadeMilliseconds, kMenuMusicWaitMilliseconds);
}

// The wait is real time.
void Game::waitOutMenuMusic(float fadeMilliseconds, float waitMilliseconds) {
    using namespace std::chrono;
    const auto start = steady_clock::now();
    for (float elapsed = 0.0f; elapsed < waitMilliseconds;
         elapsed = duration<float, std::milli>(steady_clock::now() - start).count()) {
        if (_music) {
            _music->setGainScale(std::max(1.0f - elapsed / fadeMilliseconds, 0.0f));
        }
        _services.audio.mixer.render();
        std::this_thread::sleep_for(milliseconds(1));
    }
    if (_music) {
        _music->stop();
        _music.reset();
    }
    _musicResRef.clear();
}

// Loading-screen music of the track asked for (ignoring case) leaves the
// loading screen and plays on once through as the background music.
std::shared_ptr<AudioSource> Game::takeLoadMusic(const std::string &resRef) {
    if (!_loadMusic || !boost::iequals(resRef, _loadMusicResRef)) {
        return nullptr;
    }
    auto music = std::move(_loadMusic);
    music->setLooping(false);
    return music;
}

void Game::renderScene() {
    if (!_module || !_options.graphics.sceneRender) {
        _lastRenderedSceneOutput = nullptr;
        return;
    }
    // A station, or a screen over a background, covers the world, which is
    // not drawn while it is up. The picture last drawn stays the one a save
    // shows.
    if (isStationScreen(_screen)) {
        return;
    }
    if (auto gui = getScreenGUI(); gui && gui->coversScreen()) {
        return;
    }
    auto &scene = _services.scene.graphs.get(kSceneMain);
    // The world is drawn at the render size and stretched to the screen's
    // pixels, which on a high-density display outnumber its units, or at the
    // pixels themselves at full resolution.
    const auto &graphics = _options.graphics;
    const glm::ivec4 &viewport = _services.graphics.context.viewport();
    const glm::ivec2 size = graphics.worldFullResolution ? glm::ivec2(viewport[2], viewport[3]) : glm::ivec2(graphics.width, graphics.height);
    auto &output = scene.render(size);
    _lastRenderedSceneOutput = &output;
    _services.graphics.uniforms.setLocals(std::bind(&LocalUniforms::reset, std::placeholders::_1));
    _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::ndcTexture));
    _services.graphics.context.bindTexture(output);
    _services.graphics.meshRegistry.get(MeshName::quadNDC).draw(_services.graphics.statistic);
}

// Temporary death

// Recovered party members are placed within this radius of where they lie,
// or of their follow point when they are further than kRegroupDistance from
// the leader and the party is not solo.
static constexpr float kRecoveryPlacementRadius = 5.0f;
static constexpr float kRegroupDistance = 40.0f;
// The death fade holds the view for twelve seconds before a one second fade to
// black; hurrying it fades at once over half a second.
static constexpr float kDeathFadeWait = 12.0f;
static constexpr float kDeathFadeLength = 1.0f;
static constexpr float kHurriedFadeLength = 0.5f;
// The sequel's gameover panel runs the world at a quarter of its speed.
static constexpr float kDeathPanelTimeScale = 0.25f;
// The first title's death message.
static constexpr int kStrRefDeathMessage = 42351;
// A script ending the game with the end-game GUI keeps it up this long: the
// sequel never counts it down, the first title counts it in world time.
static constexpr float kEndGameGuiDelayTSL = 60.0f;
static constexpr float kEndGameGuiDelayKotOR = 5.0f;

void Game::updateTemporaryDeath() {
    // Party members lie down only in a module's area: the main menu and
    // character generation have none.
    if (!_module) {
        return;
    }
    // Readiness and game over are common; the second title also waits while
    // a modal panel is up. Recovery counts world time, so whatever holds the
    // world holds it too.
    if (_gameOver || _screen == Screen::Loading || (isTSL() && hasModalPanel())) {
        return;
    }
    auto &area = *_module->area();

    std::shared_ptr<Creature> reference;
    bool anyDown = false;
    bool allDown = true;
    for (const Party::Member &member : _party.members()) {
        // The last member's creature anchors the hostile scan; a member without
        // one keeps the party from counting as fallen.
        reference = member.creature;
        if (!reference) {
            allDown = false;
            continue;
        }
        if (reference->isTemporarilyDead()) {
            anyDown = true;
        } else {
            allDown = false;
        }
    }
    if (allDown && !_party.members().empty()) {
        runDeathSequence();
    }

    const bool recover = _temporaryDeathRecovery.sample(
        _worldTimeMilliseconds, anyDown, [&]() {
            if (!reference) {
                return false;
            }
            for (const auto &object : area.getObjectsByType(ObjectType::Creature)) {
                const auto creature = dyn_cast<Creature>(object);
                // The dead keep what they last saw, and are no danger.
                if (!creature || creature->isDead() || _party.isMember(*creature)) {
                    continue;
                }
                if (!isEnemyReputation(creature->getReputationToward(*reference))) {
                    continue;
                }
                const bool seesMember = std::any_of(
                    _party.members().begin(), _party.members().end(), [&](const Party::Member &member) {
                        return member.creature && creature->perception().seen.count(member.creature->id()) != 0;
                    });
                if (seesMember) {
                    return true;
                }
            }
            return false;
        });
    if (!recover) {
        return;
    }

    // The leader's position is taken before anyone moves. Every member, fallen
    // or not, that ends up too far from it regroups at its follow point.
    const glm::vec3 leaderPosition {_party.getLeader()->position()};
    const auto &members = _party.members();
    for (size_t slot = 0; slot < members.size(); ++slot) {
        const auto &creature = members[slot].creature;
        if (!creature) {
            continue;
        }
        if (creature->isTemporarilyDead()) {
            const glm::vec3 lying {creature->position()};
            creature->setPosition(area.computeSafeLocation(lying, kRecoveryPlacementRadius, *creature, false).value_or(lying));
            area.determineObjectRoom(*creature);
            creature->applyEffect(newEffect<ResurrectionEffect>(0), DurationType::Instant);
        }
        // Only the follow slots have follow points.
        if (slot >= static_cast<size_t>(kPartyFollowSlots) || _party.isSoloMode()) {
            continue;
        }
        const glm::vec3 offset {creature->position() - leaderPosition};
        if (glm::dot(offset, offset) <= kRegroupDistance * kRegroupDistance) {
            continue;
        }
        const glm::vec3 followPoint {_party.followPoint(static_cast<int>(slot))};
        creature->setPosition(area.computeSafeLocation(followPoint, kRecoveryPlacementRadius, *creature, false).value_or(followPoint));
        area.determineObjectRoom(*creature);
    }
}

bool Game::hasModalPanel() const {
    if (_screen == Screen::InGame) {
        return (_confirmPopup && _confirmPopup->isVisible()) || (_tutorialPopup && _tutorialPopup->isVisible()) ||
               (_datapadBox && _datapadBox->isVisible());
    }
    // These exclusive screens own input instead of the world. The complete
    // modal stack of the GUI manager is not exposed to scripts.
    switch (_screen) {
    case Screen::InGameMenu:
    case Screen::Container:
    case Screen::Store:
    case Screen::PartySelection:
    case Screen::UpgradeSelection:
    case Screen::LabStation:
    case Screen::SaveLoad:
    case Screen::PazaakWager:
    case Screen::PazaakSetup:
    case Screen::PazaakBoard:
    case Screen::Death:
    case Screen::MainMenu:
    case Screen::Options:
        return true;
    default:
        return false;
    }
}

void Game::setLastPartyMemberTempKilled(const Creature &creature) {
    if (_party.isMember(creature)) {
        _lastPartyMemberTempKilled = creature.id();
    }
}

// The death sequence ends play: panels close, the title's death message comes
// up, the camera starts orbiting the last party member to fall, and the view
// holds before fading to black. Only a fallen party in a module's area starts it.
void Game::runDeathSequence() {
    _gameOver = true;
    // Every panel closes, a tutorial window about to open included.
    _tutorialPending.reset();
    _tutorialsReplaced.clear();
    stopMovement();
    const Camera *view = getActiveCamera();
    const glm::mat4 viewTransform {view ? view->sceneNode()->absoluteTransform() : glm::mat4 {1.0f}};
    exitFreeLook();
    displayDeathMessage();
    auto &camera = *_module->area()->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    const auto fallen = getObjectById(_lastPartyMemberTempKilled);
    if (fallen && fallen->type() == ObjectType::Creature) {
        camera.startDeathOrbit(fallen, viewTransform);
        _cameraType = CameraType::ThirdPerson;
    }
    _globalFade.request(GlobalFade::Direction::Out, kDeathFadeWait, kDeathFadeLength, glm::vec3 {0.0f});
}

void Game::displayDeathMessage() {
    setRelativeMouseMode(false);
    changeScreen(Screen::Death);
    setInputClass(InputClass::Menu, false);
    // The pointer shows over a minigame that ended the game.
    _minigameHidesPointer = false;
    if (isTSL()) {
        if (!_deathDisplay) {
            _deathDisplay = std::make_unique<DeathDisplay>(*this, _services);
            _deathDisplay->init();
        }
        _deathDisplay->present();
    } else {
        if (!_deathMessage) {
            _deathMessage = std::make_unique<ConfirmPopup>(*this, _services);
            _deathMessage->init();
        }
        // Queue end-game so the GUI isn't destroyed in its own callback.
        _deathMessage->show(_services.resource.strings.getText(kStrRefDeathMessage), "", [this]() { requestEndGame(); });
    }
}

bool Game::isDeathMessageDisplayed() const {
    if (isTSL()) {
        return _deathDisplay && _deathDisplay->isPresented();
    }
    return _deathMessage && _deathMessage->isVisible();
}

// Ending the game with the end-game GUI puts the first title's game over, so
// the world slows as after a party wipe and a fallen party starts no death
// sequence of its own. It plays no movie and stops nothing; the world and its
// scripts run on until the game returns to the main menu.
void Game::endGame(bool showGui) {
    _endGamePending = true;
    _showEndGameGui = showGui;
    _endGameDelay = showGui ? (isTSL() ? kEndGameGuiDelayTSL : kEndGameGuiDelayKotOR) : 0.0f;
    if (showGui && !isTSL()) {
        _gameOver = true;
    }
}

// The credits go over whatever is on screen and take every input while they
// are up; the world and its scripts run on underneath.
void Game::startCreditSequence(bool transparentBackground, const std::string &music) {
    if (_credits) {
        return;
    }
    // Credits that cannot be loaded are not shown, so nothing is left up to
    // take the input. KotOR's GUI backdrop is drawn behind them but for the
    // evil ending's.
    auto credits = std::make_unique<CreditsGUI>(*this, _services, transparentBackground, music, !isTSL() && !_evilEndingInProgress);
    try {
        credits->init();
    } catch (const std::exception &e) {
        error("Game: unable to load the credits: " + std::string(e.what()));
        return;
    }
    _credits = std::move(credits);
    _areaMusic.fadeOutSounds();
    // The credits have the keys while they are up, then whoever had them. They
    // take the release of a key held as they start.
    stopMovement();
    _creditsInputClass = _inputClass;
    setInputClass(InputClass::Menu);
}

void Game::hurryDeathSequence() {
    _globalFade.request(GlobalFade::Direction::Out, 0.0f, kHurriedFadeLength, glm::vec3 {0.0f});
}

// The first title ends the game once the fade to black has finished or an end
// was asked for, and the death message of a scripted end has had its time; its
// world keeps full speed throughout. The sequel's gameover panel slows the
// world for as long as it is up.
void Game::updateDeathSequence() {
    if (isTSL()) {
        _deathTimeScale = _deathDisplay && _deathDisplay->isPresented() ? kDeathPanelTimeScale : 1.0f;
        return;
    }
    if (!_gameOver) {
        return;
    }
    if ((_globalFade.fading() && !_endGamePending) || _endGameDelay > 0.0f) {
        return;
    }
    _gameOver = false;
    _globalFade.stop();
    requestEndGame();
    if (_deathMessage) {
        _deathMessage->hide();
    }
}

Game::LastSaveLaunch Game::launchMostRecentSave() {
    _saveLoad->setMode(SaveLoadMode::LoadAfterDeath);
    _saveLoad->refresh();
    if (_saveLoad->savedGameCount() == 0) {
        showNoSavedGamesMessage();
        return LastSaveLaunch::NoSaves;
    }
    const auto save = _saveLoad->mostRecentSave();
    if (!save) {
        return LastSaveLaunch::Unavailable;
    }
    return loadChosenGame(save->get().descriptor) ? LastSaveLaunch::Launched : LastSaveLaunch::Failed;
}

// While the game is over and the controlled character lies dead, the menu key
// and the menu page keys hurry the death sequence to black.
bool Game::handleDeathSequenceKey(const input::KeyEvent &event) {
    if (!isInputEventKey(InputEvents::menu, event.code) && !menuPageOfKey(event.code)) {
        return false;
    }
    auto leader = _party.getLeader();
    if (!leader || !leader->isTemporarilyDead()) {
        return false;
    }
    hurryDeathSequence();
    return true;
}

// END Temporary death

// Free-look toggles on its key. Neither way works while the leader is in
// combat state; it opens only with nothing queued for the leader and play
// running, from behind the leader or from a conversation's camera.
bool Game::handleFreeLookKey(const input::KeyEvent &event) {
    auto leader = _party.getLeader();
    if (isFreeLookKey(event.code)) {
        if (!leader || leader->isInCombat() || _gameOver) {
            return true;
        }
        const bool conversationView {_screen == Screen::Conversation && _conversation->showsOwnView()};
        if (_freeLook) {
            exitFreeLook();
        } else if ((_cameraType == CameraType::ThirdPerson || conversationView) && !leader->hasOrdinaryActionsPending() && !_paused) {
            enterFreeLook();
        }
        return true;
    }
    if (!_freeLook) {
        return false;
    }
    // The keys that cycle through targets only leave free-look; TSL's also end
    // the party-target mode.
    auto &keybinds = _options.game.activeKeybinds();
    if (keybinds.cycleTargetLeft.check(event.code) || keybinds.cycleTargetRight.check(event.code)) {
        if (isTSL()) {
            cancelPartyItemTarget();
        }
        exitFreeLook();
        return true;
    }
    // So does the solo query's.
    if (isInputEventKey(InputEvents::soloMode, event.code)) {
        exitFreeLook();
        return true;
    }
    if (isChangeCharacterKey(event)) {
        exitFreeLook();
        _services.game.guiSounds.play(_services.game.guiSounds.getActionAccepted());
        return true;
    }
    // The menu key, the menu pages and the second pause key leave free-look
    // and then act. The first pause key and quick load never reach free look:
    // its input class does not take them.
    if (keybinds.pause.check(event.code) || isInputEventKey(InputEvents::menu, event.code) || menuPageOfKey(event.code)) {
        exitFreeLook();
    }
    return false;
}

// What the menu key says while the controlled character lies dead.
static constexpr int kControlledCharacterDeadStrRef = 42628;
// The tutorial window (tutorial.2da row) the menu key asks for as it opens
// the in-game menu.
static constexpr int kInGameMenuTutorial = 7;

// The in-game menu's pages, in the order of the page keys. TSL's fifth page is
// party selection.
static std::array<InGameMenuTab, InputEvents::lastMenuPage - InputEvents::firstMenuPage + 1> menuPages(bool tsl) {
    return {InGameMenuTab::Equipment, InGameMenuTab::Inventory, InGameMenuTab::Character,
            InGameMenuTab::Abilities, tsl ? InGameMenuTab::Party : InGameMenuTab::Messages,
            InGameMenuTab::Journal, InGameMenuTab::Map, InGameMenuTab::Options};
}

std::optional<InGameMenuTab> Game::menuPageOfKey(input::KeyCode key) const {
    const auto pages {menuPages(isTSL())};
    for (size_t page = 0; page < pages.size(); ++page) {
        if (isInputEventKey(InputEvents::firstMenuPage + static_cast<int>(page), key)) {
            return pages[page];
        }
    }
    return std::nullopt;
}

bool Game::isMenuPageKey(input::KeyCode key) const {
    return isInputEventKey(InputEvents::previousMenuPage, key) || isInputEventKey(InputEvents::nextMenuPage, key) ||
           menuPageOfKey(key);
}

// Over the in-game menu, the previous and next page keys step through the
// pages in the page keys' order, wrapping round at either end, and the menu
// key closes the menu when the page does not take the key. Otherwise,
// while the controlled character lies dead, a page key does nothing and the
// menu key says so. Over the menu a page key shows its page, or closes the
// menu when that page is shown. In play the menu key opens the menu on its
// options page and asks for the menu's tutorial, and a page key opens the
// menu on its page.
bool Game::handleMenuKey(const input::KeyEvent &event) {
    if (event.repeat) {
        return false;
    }
    const bool previousPage {isInputEventKey(InputEvents::previousMenuPage, event.code)};
    if (_screen == Screen::InGameMenu && (previousPage || isInputEventKey(InputEvents::nextMenuPage, event.code))) {
        const auto pages {menuPages(isTSL())};
        const auto shown = std::find(pages.begin(), pages.end(), _inGame->activeTab());
        const int count {static_cast<int>(pages.size())};
        const int index {static_cast<int>(shown - pages.begin()) + (previousPage ? count - 1 : 1)};
        _inGame->navigate(pages[static_cast<size_t>(index % count)]);
        return true;
    }
    const bool menuKey = isInputEventKey(InputEvents::menu, event.code);
    const auto page = menuPageOfKey(event.code);
    if (!menuKey && !page) {
        return false;
    }
    const bool menuShown = _screen == Screen::InGameMenu;
    if (menuShown && menuKey) {
        openInGame();
        return true;
    }
    auto leader = _party.getLeader();
    if (leader && leader->isTemporarilyDead()) {
        if (menuKey) {
            showMessagePopup(_services.resource.strings.getText(kControlledCharacterDeadStrRef));
        }
        return true;
    }
    // While a conversation is under way, from the click to talk on, the menu
    // key opens nothing and the page keys neither open nor change the menu.
    if (isDialogUnderWay()) {
        return true;
    }
    if (menuShown) {
        if (*page == _inGame->activeTab()) {
            openInGame();
        } else {
            _inGame->navigate(*page);
        }
        return true;
    }
    openInGameMenu(menuKey ? InGameMenuTab::Options : *page);
    if (menuKey) {
        requestTutorialWindow(kInGameMenuTutorial);
    }
    return true;
}

// Entering from behind the leader turns the leader to where the camera
// looked; entering from a conversation's camera leaves the leader as it is
// and takes that camera's place. Free look looks from the leader's head,
// hides the HUD and has the keys. It is entered and left only in a module's
// area.
void Game::enterFreeLook() {
    auto leader = _party.getLeader();
    auto &area = *_module->area();
    stopMovement();
    auto &thirdPerson = *area.getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    auto &firstPerson = *area.getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    if (_screen == Screen::Conversation && _conversation->showsOwnView()) {
        _conversation->loseViewToFreeLook();
    } else {
        leader->setFacing(thirdPerson.facing());
    }
    firstPerson.attach(leader, area.camStyleDefault());
    enableVideoEffect(leader->freeLookVideoEffect());
    _cameraType = CameraType::FirstPerson;
    _freeLook = true;
    _hudDrawn = false;
    setInputClass(InputClass::FreeLook);
    // The leader at rest shows its pause or ready loop, never the injured one.
    leader->refreshPauseAnimation();
    setRelativeMouseMode(true);
    area.updateRoomVisibility();
}

void Game::exitFreeLook() {
    if (!_freeLook) {
        return;
    }
    endFreeLook();
    _hudDrawn = true;
}

void Game::endFreeLook() {
    if (!_freeLook) {
        return;
    }
    _freeLook = false;
    disableVideoEffect();
    auto &area = *_module->area();
    area.getCamera<FirstPersonCamera>(CameraType::FirstPerson)->detach();
    if (_cameraType == CameraType::FirstPerson) {
        _cameraType = CameraType::ThirdPerson;
    }
    // Out of free-look an injured leader standing in its pause shows the
    // injured pause again.
    if (auto leader = _party.getLeader(); leader && leader->showsPauseReadyAnimation()) {
        leader->refreshPauseAnimation();
    }
    setRelativeMouseMode(false);
    area.updateRoomVisibility();
    if (_inputClass == InputClass::FreeLook) {
        setInputClass(InputClass::Play);
    }
}

// Free-look ends when play leaves the world, another creature takes the lead,
// a party member is in combat state, or the leader has something queued. A
// conversation ends it as it opens; free look entered while it waits for its
// first line lasts until that line, and free look entered under a conversation
// that does not show its own camera until that camera takes the view.
void Game::updateFreeLookExits() {
    if (!_freeLook) {
        return;
    }
    auto leader = _party.getLeader();
    auto &firstPerson = *_module->area()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    const bool inPlay {_screen == Screen::InGame || (_screen == Screen::Conversation && !_conversation->showsOwnView())};
    bool exit = !inPlay || !leader || !firstPerson.isAttachedTo(*leader) ||
                leader->hasOrdinaryActionsPending();
    for (int i = 0; !exit && i < _party.getSize(); ++i) {
        auto member = _party.getMember(i);
        if (member && member->isInCombat()) {
            exit = true;
        }
    }
    if (exit) {
        exitFreeLook();
    }
}

void Game::toggleInGameCameraType() {
    switch (_cameraType) {
    case CameraType::FirstPerson:
        if (_party.getLeader()) {
            _cameraType = CameraType::ThirdPerson;
        }
        break;
    case CameraType::ThirdPerson: {
        _module->player().stopMovement();
        std::shared_ptr<Area> area(_module->area());
        auto thirdPerson = area->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
        auto firstPerson = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
        firstPerson->setPosition(thirdPerson->sceneNode()->origin());
        firstPerson->setFacing(thirdPerson->facing());
        _cameraType = CameraType::FirstPerson;
        break;
    }
    default:
        break;
    }

    setRelativeMouseMode(_cameraType == CameraType::FirstPerson);

    _module->area()->updateRoomVisibility();
}

Camera *Game::getActiveCamera() const {
    if (!_module) {
        return nullptr;
    }
    std::shared_ptr<Area> area(_module->area());
    if (!area) {
        return nullptr;
    }
    return area->getCamera(_cameraType);
}

std::shared_ptr<Object> Game::getObjectById(uint32_t id) const {
    switch (id) {
    case kObjectSelf:
        throw std::invalid_argument("Invalid id: " + std::to_string(id));
    case kObjectInvalid:
        return nullptr;
    default: {
        auto it = _objectById.find(id);
        return it != _objectById.end() ? it->second : nullptr;
    }
    }
}

int Game::scaleDamageForDifficulty(
    int damage,
    const Object &target) const {
    if (damage <= 0 || !_party.isMember(target)) {
        return damage;
    }

    const DifficultyOption &difficulty =
        _services.game.difficultyOptions.get(_options.game.clientDifficulty);
    const float scaled = static_cast<float>(damage) * difficulty.damageMultiplier;
    static constexpr int kMaxDamage = std::numeric_limits<int>::max();
    return scaled < static_cast<float>(kMaxDamage) ? std::max(1, static_cast<int>(scaled)) : kMaxDamage;
}

// The difficulty settings that shift TSL trap DCs.
static constexpr int kEasyDifficulty = 0;
static constexpr int kDifficultDifficulty = 2;
static constexpr int kTrapDifficultyShift = 5;

int Game::trapDifficultyModifier() const {
    if (!isTSL()) {
        return 0;
    }
    switch (_options.game.clientDifficulty) {
    case kEasyDifficulty:
        return -kTrapDifficultyShift;
    case kDifficultDifficulty:
        return kTrapDifficultyShift;
    default:
        return 0;
    }
}

bool Game::isRuntimeObjectLive(const Object &object) const {
    if (!object.isRuntimeLive()) {
        return false;
    }
    auto found = _objectById.find(object.id());
    return found != _objectById.end() && found->second.get() == &object;
}

bool Game::isRuntimeObjectAttachable(const Object &object) const {
    if (isRuntimeObjectLive(object)) {
        return true;
    }
    if (object._runtimeState != Object::RuntimeState::Constructing ||
        !_stagedRuntimeObjectGraph) {
        return false;
    }
    auto found = _stagedRuntimeObjectGraph->objectById.find(object.id());
    return found != _stagedRuntimeObjectGraph->objectById.end() &&
           found->second.get() == &object;
}

void Game::unregisterRuntimeObject(const std::shared_ptr<Object> &object) {
    if (!object) {
        return;
    }
    // Retained storage is no longer an action owner after this boundary.
    // Retire only transient dialogue admissions: arbitrary cancellation scripts
    // must not run while an outgoing or replaced graph is being retired.
    for (const auto &action : object->actions()) {
        if (auto conversation = dyn_cast<StartConversationAction>(action)) {
            conversation->cancel(action, *object);
            action->markCancelled();
        }
    }
    auto creature = std::dynamic_pointer_cast<Creature>(object);
    if (creature) {
        _combat.forget(*creature);
    }
    object->_runtimeState = Object::RuntimeState::Retired;
    if (creature) {
        // A PartyTable binding denotes a live runtime object, not storage
        // ownership. Pointer-guarded clearing cannot disturb a replacement
        // that reused the same runtime number.
        _party.clearRosterCreature(*creature);
    }
    auto registered = _objectById.find(object->id());
    if (registered != _objectById.end() &&
        registered->second.get() == object.get()) {
        _objectById.erase(registered);
    }

    // Include the structural Module alias, which deliberately has no reverse
    // serialized identity on the Module object itself.
    for (auto it = _objectBySavedId.begin(); it != _objectBySavedId.end();) {
        if (it->second.lock().get() == object.get()) {
            it = _objectBySavedId.erase(it);
        } else {
            ++it;
        }
    }
    _savedIdByObject.erase(object.get());
}

void Game::destroyRuntimeObjectGraph(const std::shared_ptr<Object> &object) {
    if (!object) {
        return;
    }
    auto graph = collectRuntimeObjectGraph({object});
    // Children cease to exist before their owner. The pointer guard makes this
    // idempotent and protects a newer object if an explicit ID was reused.
    for (auto it = graph.rbegin(); it != graph.rend(); ++it) {
        unregisterRuntimeObject(*it);
    }
}

std::vector<std::shared_ptr<Object>> Game::collectRuntimeObjectGraph(
    const std::vector<std::shared_ptr<Object>> &roots) const {
    std::vector<std::shared_ptr<Object>> pending(roots);
    std::set<const Object *> seen;
    std::vector<std::shared_ptr<Object>> graph;
    while (!pending.empty()) {
        auto current = std::move(pending.back());
        pending.pop_back();
        if (!current || !seen.insert(current.get()).second) {
            continue;
        }
        graph.push_back(current);
        for (auto &owned : current->ownedRuntimeObjects()) {
            pending.push_back(std::move(owned));
        }
    }
    return graph;
}

void Game::discardStagedRuntimeObjects(
    const std::vector<std::shared_ptr<Object>> &objects) {
    if (!_stagedRuntimeObjectGraph) {
        throw ValidationException("No staged runtime object graph is active");
    }
    auto &staged = *_stagedRuntimeObjectGraph;
    for (const auto &object : objects) {
        if (!object) {
            continue;
        }
        auto byId = staged.objectById.find(object->id());
        if (byId != staged.objectById.end() &&
            byId->second.get() == object.get()) {
            staged.objectById.erase(byId);
        }
        for (auto it = staged.objectBySavedId.begin();
             it != staged.objectBySavedId.end();) {
            if (it->second.lock().get() == object.get()) {
                it = staged.objectBySavedId.erase(it);
            } else {
                ++it;
            }
        }
        staged.savedIdByObject.erase(object.get());
        staged.publishedRuntimeObjectIds.erase(object->id());
        staged.reservedSavedObjectIdsToRelease.erase(object->id());
        object->_runtimeState = Object::RuntimeState::Retired;
    }
    staged.candidateObjects.erase(
        std::remove_if(
            staged.candidateObjects.begin(),
            staged.candidateObjects.end(),
            [&](const auto &candidate) {
                return std::find(objects.begin(), objects.end(), candidate) !=
                       objects.end();
            }),
        staged.candidateObjects.end());
    // Equipment replaced before it was ever live is never announced.
    staged.equippedOnLoad.erase(
        std::remove_if(
            staged.equippedOnLoad.begin(),
            staged.equippedOnLoad.end(),
            [&](const auto &equipped) {
                return std::find(objects.begin(), objects.end(), equipped.item) !=
                       objects.end();
            }),
        staged.equippedOnLoad.end());
}

void Game::beginRuntimeObjectGraphReplacement(
    const std::vector<std::shared_ptr<Object>> &obsoleteObjects) {
    if (_stagedRuntimeObjectGraph) {
        throw ValidationException("Nested runtime object graph replacement");
    }
    _stagedRuntimeObjectGraph.emplace(StagedRuntimeObjectGraph {});
    _stagedRuntimeObjectGraph->initialNextObjectId = _nextObjectId;

    _stagedRuntimeObjectGraph->obsoleteGraph =
        collectRuntimeObjectGraph(obsoleteObjects);
    for (const auto &object : _stagedRuntimeObjectGraph->obsoleteGraph) {
        _stagedRuntimeObjectGraph->replaceableObjectIds.insert(object->id());
    }
}

std::vector<Game::EquippedOnLoad> Game::commitRuntimeObjectGraphReplacement(
    const std::vector<std::shared_ptr<Object>> &) {
    if (!_stagedRuntimeObjectGraph) {
        throw ValidationException("No runtime object graph replacement is active");
    }

    auto staged = std::move(*_stagedRuntimeObjectGraph);
    _stagedRuntimeObjectGraph.reset();

    // The complete old graph was discovered before candidate construction and
    // before the no-throw ownership publication. Nothing below walks ownership
    // or allocates graph bookkeeping after that irreversible boundary.
    for (auto it = staged.obsoleteGraph.rbegin();
         it != staged.obsoleteGraph.rend(); ++it) {
        unregisterRuntimeObject(*it);
    }
    _objectById.merge(staged.objectById);
    _publishedRuntimeObjectIds.merge(staged.publishedRuntimeObjectIds);
    _objectBySavedId.merge(staged.objectBySavedId);
    _savedIdByObject.merge(staged.savedIdByObject);
    for (const auto &object : staged.candidateObjects) {
        auto found = _objectById.find(object->id());
        if (found != _objectById.end() &&
            found->second.get() == object.get()) {
            object->_runtimeState = Object::RuntimeState::Live;
        }
    }
    for (uint32_t id : staged.reservedSavedObjectIdsToRelease) {
        _reservedSavedObjectIds.erase(id);
    }

    // All collisions are rejected while staging. A non-empty source here
    // would mean the supposedly atomic publication silently lost a node.
    if (!staged.objectById.empty() ||
        !staged.publishedRuntimeObjectIds.empty() ||
        !staged.objectBySavedId.empty() ||
        !staged.savedIdByObject.empty()) {
        std::terminate();
    }
    return std::move(staged.equippedOnLoad);
}

void Game::abortRuntimeObjectGraphReplacement() {
    if (!_stagedRuntimeObjectGraph) {
        return;
    }
    for (const auto &object : _stagedRuntimeObjectGraph->candidateObjects) {
        object->_runtimeState = Object::RuntimeState::Retired;
    }
    _nextObjectId = _stagedRuntimeObjectGraph->initialNextObjectId;
    _stagedRuntimeObjectGraph.reset();
}

std::shared_ptr<Object> Game::getObjectBySavedId(uint32_t id) const {
    auto found = _objectBySavedId.find(id);
    if (found == _objectBySavedId.end()) {
        return nullptr;
    }
    auto object = found->second.lock();
    return object && isRuntimeObjectLive(*object) ? object : nullptr;
}

uint32_t Game::savedObjectId(const resource::Gff &gff) const {
    uint32_t id = 0;
    if (!gff.readDword(id, "ObjectId")) {
        throw ValidationException("Saved runtime object is missing ObjectId");
    }
    return id;
}

void Game::registerObject(
    const std::shared_ptr<Object> &object,
    bool allowReserved) {
    uint32_t id = object->id();
    if (id == std::numeric_limits<uint32_t>::max()) {
        throw ValidationException("Invalid saved ObjectId");
    }
    if (!allowReserved && id < kFirstRuntimeObjectId) {
        throw ValidationException("Reserved saved ObjectId: " + std::to_string(id));
    }
    if (object->_runtimeState != Object::RuntimeState::Constructing ||
        object->_runtimeIncarnation != 0) {
        throw ValidationException("Runtime object storage cannot be republished");
    }
    if (_objectById.count(id) != 0) {
        throw ValidationException("Duplicate runtime ObjectId: " + std::to_string(id));
    }
    if (_publishedRuntimeObjectIds.count(id) != 0) {
        throw ValidationException(
            "Runtime ObjectId was already published in this session: " +
            std::to_string(id));
    }
    object->_runtimeIncarnation = _nextRuntimeIncarnation++;
    if (_stagedRuntimeObjectGraph) {
        if (!_stagedRuntimeObjectGraph->publishedRuntimeObjectIds.insert(id).second) {
            throw ValidationException(
                "Runtime ObjectId was already staged in this session: " +
                std::to_string(id));
        }
        if (!_stagedRuntimeObjectGraph->objectById.emplace(id, object).second) {
            throw ValidationException(
                "Duplicate staged runtime ObjectId: " + std::to_string(id));
        }
        _stagedRuntimeObjectGraph->candidateObjects.push_back(object);
        _stagedRuntimeObjectGraph->reservedSavedObjectIdsToRelease.insert(id);
    } else {
        _publishedRuntimeObjectIds.insert(id);
        _objectById.emplace(id, object);
        object->_runtimeState = Object::RuntimeState::Live;
        _reservedSavedObjectIds.erase(id);
    }
}

void Game::registerSavedObjectIdentity(
    uint32_t id,
    const std::shared_ptr<Object> &object,
    const SerializedIdentityContext &identityContext,
    bool assignIdentity) {
    if (!identityContext.hasAuthoritativeObjectIds()) {
        throw ValidationException(
            "Cannot register a non-authoritative saved object identity");
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace !=
               identityContext.identityNamespace) {
        throw ValidationException("Saved object identity namespace is not active");
    }
    if (id == std::numeric_limits<uint32_t>::max() || !object) {
        throw ValidationException("Invalid saved ObjectId mapping");
    }
    auto existing = getObjectBySavedId(id);
    if (existing && existing.get() != object.get() &&
        (!_stagedRuntimeObjectGraph ||
         !_stagedRuntimeObjectGraph->replaceableObjectIds.count(existing->id()))) {
        throw ValidationException(
            "Duplicate authoritative saved ObjectId mapping: " +
            std::to_string(id));
    }
    if (_stagedRuntimeObjectGraph) {
        auto staged = _stagedRuntimeObjectGraph->objectBySavedId.find(id);
        if (staged != _stagedRuntimeObjectGraph->objectBySavedId.end() &&
            staged->second.lock().get() != object.get()) {
            throw ValidationException(
                "Duplicate authoritative saved ObjectId mapping: " +
                std::to_string(id));
        }
    }
    const auto &reverseMap = _stagedRuntimeObjectGraph
                                 ? _stagedRuntimeObjectGraph->savedIdByObject
                                 : _savedIdByObject;
    auto reverse = reverseMap.find(object.get());
    if (reverse != reverseMap.end() && reverse->second != id) {
        throw ValidationException("Runtime object has multiple saved ObjectIds");
    }
    auto &savedMap = _stagedRuntimeObjectGraph
                         ? _stagedRuntimeObjectGraph->objectBySavedId
                         : _objectBySavedId;
    savedMap[id] = object;
    auto &canonicalId = _stagedRuntimeObjectGraph
                            ? _stagedRuntimeObjectGraph->savedIdByObject[object.get()]
                            : _savedIdByObject[object.get()];
    canonicalId = id;
    // A roster-bound representation is owned by its own detached record and
    // keeps that record's identity: the module graph only needs to be able to
    // reach it by the identity it gave it, not to rename it.
    if (assignIdentity) {
        object->assignSerializedObjectIdentity({identityContext, id});
    }
}

void Game::registerSavedModuleReferenceTarget(
    const std::shared_ptr<Module> &module,
    const SerializedIdentityContext &identityContext) {
    if (!identityContext.hasAuthoritativeObjectIds() || !module) {
        throw ValidationException("Invalid saved structural Module target");
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace !=
               identityContext.identityNamespace) {
        throw ValidationException("Saved object identity namespace is not active");
    }
    if (_reservedSavedObjectIds.count(kSavedRuntimeModuleObjectId) != 0) {
        throw ValidationException(
            "Saved ObjectId 0 collides with the structural Module target");
    }
    auto existing = getObjectBySavedId(kSavedRuntimeModuleObjectId);
    if (existing && existing.get() != module.get()) {
        throw ValidationException("Duplicate saved structural Module target");
    }
    auto &savedMap = _stagedRuntimeObjectGraph
                         ? _stagedRuntimeObjectGraph->objectBySavedId
                         : _objectBySavedId;
    auto [found, inserted] = savedMap.emplace(
        kSavedRuntimeModuleObjectId, module);
    if (!inserted) {
        auto existing = found->second.lock();
        if (!existing || existing.get() != module.get()) {
            throw ValidationException(
                "Duplicate saved structural Module target");
        }
    }
}

std::shared_ptr<Item> Game::newItem(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    return newObjectFromGff<Item>(gff, identityContext, *this, _services);
}

std::shared_ptr<Item> Game::newItemFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Item> item;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            item = newItem();
            item->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return item;
}

std::shared_ptr<Item> Game::newItemClone(const Item &source) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Item> item;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            item = newItem();
            item->clone(source);
        },
        []() noexcept {});
    return item;
}

std::shared_ptr<Item> Game::newOwnedItem(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext) {
    return newObjectFromGff<Item>(gff, identityContext, *this, _services);
}

std::shared_ptr<Area> Game::newSavedArea(
    uint32_t id,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Area> area;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            area = newArea(std::move(sceneName));
            registerSavedObjectIdentity(id, area, identityContext);
        },
        []() noexcept {});
    return area;
}

std::shared_ptr<Creature> Game::newCreature(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Creature>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Creature> Game::newCreatureFromBlueprint(
    const std::string &resRef,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Creature> creature;
    bool loaded = false;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            creature = newCreature(std::move(sceneName));
            loaded = creature->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    // A creature without a template is not created.
    if (!loaded) {
        destroyRuntimeObjectGraph(creature);
        return nullptr;
    }
    return creature;
}

std::shared_ptr<Placeable> Game::newPlaceable(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Placeable>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Placeable> Game::newPlaceableFromBlueprint(
    const std::string &resRef,
    std::string sceneName) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Placeable> placeable;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            placeable = newPlaceable(std::move(sceneName));
            placeable->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return placeable;
}

std::shared_ptr<Door> Game::newDoor(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Door>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypoint(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Waypoint>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Waypoint> Game::newWaypointFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Waypoint> waypoint;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            waypoint = newWaypoint();
            waypoint->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return waypoint;
}

std::shared_ptr<Trigger> Game::newTrigger(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Trigger>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Sound> Game::newSound(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Sound>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<AreaOfEffect> Game::newAreaOfEffect(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<AreaOfEffect>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Encounter> Game::newEncounter(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Encounter>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStore(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    std::string sceneName) {
    return newObjectFromGff<Store>(
        gff, identityContext, std::move(sceneName), *this, _services);
}

std::shared_ptr<Store> Game::newStoreFromBlueprint(const std::string &resRef) {
    std::vector<std::shared_ptr<Object>> noObsolete;
    std::shared_ptr<Store> store;
    replaceRuntimeObjectGraph(
        noObsolete,
        [&]() {
            store = newStore();
            store->loadFromBlueprint(resRef);
        },
        []() noexcept {});
    return store;
}

void Game::prepareSavedRuntimeNamespace(
    const resource::Gff &ifo,
    const SerializedIdentityContext &identityContext) {
    reserveSavedObjectIds(ifo, identityContext, SerializedGraphRoot::ModuleIfo);

    uint32_t nextObjectId = kFirstRuntimeObjectId;
    if (ifo.readDword(nextObjectId, "Mod_NextObjId0") &&
        nextObjectId != 0 &&
        nextObjectId < kFirstRuntimeObjectId) {
        throw ValidationException("Invalid Mod_NextObjId0");
    }
    _nextObjectId = std::max(nextObjectId, kFirstRuntimeObjectId);

    uint64_t nextEffectId = 0;
    if (ifo.readDword64(nextEffectId, "Mod_Effect_NxtId")) {
        if (!setNextEffectId(nextEffectId)) {
            throw ValidationException("Invalid Mod_Effect_NxtId");
        }
    }

    const uint32_t pauseDay = ifo.getUint("Mod_PauseDay");
    const uint32_t pauseTime = ifo.getUint("Mod_PauseTime");
    restoreWorldTime(ifo, pauseDay, pauseTime);
}

void Game::restoreWorldTime(
    const resource::Gff &moduleIfo,
    uint32_t pauseDay,
    uint32_t pauseTime) {
    // Mod_MinPerHour first: it defines the day length that Mod_PauseTime is
    // measured against.
    uint32_t minutesPerHour = moduleIfo.getUint("Mod_MinPerHour");
    if (minutesPerHour > std::numeric_limits<uint8_t>::max()) {
        throw ValidationException("Invalid Mod_MinPerHour");
    }
    _minutesPerHour = minutesPerHour == 0 ? kDefaultMinutesPerHour : static_cast<uint8_t>(minutesPerHour);

    // The clock is the saved day and time; an oversized time carries into
    // later days.
    _worldTimeMilliseconds = toWorldMilliseconds(pauseDay, pauseTime);
    _worldTimeFraction = 0.0;
}

void Game::reserveSavedObjectIds(
    const resource::Gff &gff,
    const SerializedIdentityContext &identityContext,
    SerializedGraphRoot graphRoot) {
    if (!identityContext.hasAuthoritativeObjectIds()) {
        return;
    }
    if (!_reservedSavedIdentityNamespace) {
        _reservedSavedIdentityNamespace = identityContext.identityNamespace;
    } else if (*_reservedSavedIdentityNamespace != identityContext.identityNamespace) {
        throw ValidationException("Cannot mix authoritative saved object namespaces");
    }
    for (auto &claim : collectSerializedObjectIdClaims(gff, identityContext, graphRoot)) {
        if (claim.id == std::numeric_limits<uint32_t>::max()) {
            throw ValidationException("Invalid saved ObjectId");
        }
        auto [found, inserted] = _reservedSavedObjectIdClaims.emplace(claim.id, claim.path);
        if (!inserted && found->second != claim.path) {
            throw ValidationException(
                "Duplicate authoritative saved ObjectId " +
                std::to_string(claim.id) + " at " + found->second +
                " and " + claim.path);
        }
        _reservedSavedObjectIds.insert(claim.id);
    }
}

void Game::resolveSavedObjectReferences() {
    for (const auto &[_, object] : _objectById) {
        const auto identityContext = object->_savedRuntimeIdentityContext;
        object->resolveSavedReferences(
            [this, identityContext](uint32_t id) {
                return resolveSerializedObjectReference(id, identityContext);
            });
    }
}

void Game::bindSavedRuntimeState() {
    if (!_module) {
        return;
    }
    resolveSavedObjectReferences();
    for (const auto &[_, object] : _objectById) {
        object->bindSavedRuntimeState();
    }
    _module->bindSavedEventQueue();
}

void Game::publishSavedRuntimeState() {
    if (!_module) {
        return;
    }
    for (const auto &[_, object] : _objectById) {
        object->publishSavedRuntimeState();
    }
    for (const auto &[_, object] : _objectById) {
        auto actor = std::dynamic_pointer_cast<Creature>(object);
        if (!actor) {
            continue;
        }
        actor->resumeSavedScriptLoop();
        for (const auto &action : actor->actions()) {
            const auto &saved = action->originalSavedAction();
            if (saved && saved->round) {
                _combat.restoreRound(action, actor, *saved->round);
            }
        }
        // Rounds no queued command carries: one still running after its
        // command was cleared, or a side ended while its partner's runs on.
        for (const auto &saved : actor->_savedRounds) {
            _combat.restoreRound(actor, saved);
        }
        actor->_savedRounds.clear();
    }
    for (const auto &[_, object] : _objectById) {
        auto actor = std::dynamic_pointer_cast<Creature>(object);
        if (actor)
            _combat.restoreScheduled(actor, actor->_savedScheduledActions,
                                     actor->_savedScheduledReferencesBound, actor->_savedScheduledTime);
        // A creature's round has one pause: a round restored with its own
        // keeps it, and only a creature owning no round is held by the saved one.
        if (actor && actor->_savedOwnerHold > 0.0f) {
            if (!_combat.ownsRound(*actor)) {
                _combat.restoreOwnerHold(actor, actor->_savedOwnerHold, actor->_savedOwnerHoldBy.boundObject());
            }
            actor->_savedOwnerHold = 0.0f;
        }
    }
    _module->restoreProjectilePresentations();
    _module->publishSavedEventQueue();
    syncPartyCombatMode();
}

// One simulation second advances a clock by a second's milliseconds.
static void advanceClock(uint64_t &milliseconds, double &fraction, double dt) {
    if (dt <= 0.0) {
        return;
    }
    double gameMilliseconds = fraction + dt * kMillisecondsInSecond;
    uint64_t wholeMilliseconds =
        static_cast<uint64_t>(std::floor(gameMilliseconds));
    fraction = gameMilliseconds - static_cast<double>(wholeMilliseconds);
    milliseconds += wholeMilliseconds;
}

void Game::advanceWorldTime(double dt) {
    // Mod_MinPerHour changes the day boundary, not the clock rate; scaling the
    // clock rate would shorten effect durations and delayed actions.
    advanceClock(_worldTimeMilliseconds, _worldTimeFraction, dt);
}

void Game::advanceTimeStopClock(double dt) {
    advanceClock(_timeStopMilliseconds, _timeStopFraction, dt);
}

void Game::toggleTimeStop() {
    _timeStopped = !_timeStopped;
    _timeStopMilliseconds = _worldTimeMilliseconds;
    _timeStopFraction = 0.0;
}

void Game::addTimeStopExclusion(Object &object) {
    if (isExcludedFromTimeStop(object)) {
        return;
    }
    _timeStopExclusions.emplace_back(getObjectById(object.id()));
}

void Game::removeTimeStopExclusion(const Object &object) {
    auto excluded = std::find_if(_timeStopExclusions.begin(), _timeStopExclusions.end(),
                                 [&object](const auto &ref) { return ref.resolve().get() == &object; });
    if (excluded != _timeStopExclusions.end()) {
        _timeStopExclusions.erase(excluded);
    }
}

bool Game::isExcludedFromTimeStop(const Object &object) const {
    return std::any_of(_timeStopExclusions.begin(), _timeStopExclusions.end(),
                       [&object](const auto &ref) { return ref.resolve().get() == &object; });
}

void Game::updateTimeStop() {
    if (!_timeStopped) {
        return;
    }
    const bool held = std::any_of(_timeStopExclusions.begin(), _timeStopExclusions.end(), [](const auto &ref) {
        auto creature = std::dynamic_pointer_cast<Creature>(ref.resolve());
        return creature && creature->hasEffect(EffectType::TimeStop);
    });
    if (!held) {
        toggleTimeStop();
    }
}

void Game::queueScriptEvent(Object &target, std::optional<std::reference_wrapper<const Object>> caller, const Event &event,
                            uint32_t delayMilliseconds) {
    SavedEventRecord queued;
    setEventDueAfter(queued, delayMilliseconds);
    queued.object = SavedObjectReference::fromRuntimeId(target.id());
    // An absent object is carried as no reference, so it never holds the event back.
    auto reference = [](uint32_t id) {
        return id == script::kObjectInvalid ? SavedObjectReference {} : SavedObjectReference::fromRuntimeId(id);
    };
    queued.caller = reference(caller ? caller->get().id() : script::kObjectInvalid);
    queued.eventId = static_cast<uint32_t>(SavedEventType::SignalEvent);
    SavedScriptEvent payload;
    payload.type = static_cast<uint16_t>(event.number());
    payload.integers = event.integers();
    payload.floats = event.floats();
    payload.strings = event.strings();
    for (uint32_t id : event.objects()) {
        payload.objects.push_back(reference(id));
    }
    queued.payload = std::move(payload);
    _module->enqueueSaveEvent(std::move(queued));
}

void Game::queueClick(const Object &target, const Object &sender, const Object &clicker, std::optional<int> transition,
                      uint32_t delayMilliseconds) {
    static constexpr int kClickedEvent = static_cast<int>(SavedSignalEventType::Clicked);
    std::vector<int32_t> integers;
    if (transition) {
        integers.push_back(*transition);
    }
    queueScriptEvent(*getObjectById(target.id()), sender,
                     Event(kClickedEvent, std::move(integers), {}, {}, {getObjectById(clicker.id())}), delayMilliseconds);
}

void Game::queuePassage(Object &subArea, const std::shared_ptr<Creature> &creature, bool inside) {
    static constexpr int kEnteredEvent = static_cast<int>(SavedSignalEventType::Entered);
    static constexpr int kExitedEvent = static_cast<int>(SavedSignalEventType::Exited);
    for (int number : {inside ? kExitedEvent : kEnteredEvent, inside ? kEnteredEvent : kExitedEvent}) {
        queueScriptEvent(subArea, *creature, Event(number, {}, {}, {}, {creature}));
    }
}

void Game::setEventDue(SavedEventRecord &event, uint64_t milliseconds) const {
    event.day = calendarDay(milliseconds);
    event.time = calendarTimeOfDay(milliseconds);
}

void Game::queueEffectApplication(Object &target, EffectInstance effect, uint32_t delayMilliseconds) {
    SavedEventRecord event;
    setEventDueAfter(event, delayMilliseconds);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::ApplyEffect);
    event.payload = std::move(effect);
    bindSavedObjectReference(event.object);
    _module->enqueueBoundSaveEvent(std::move(event));
}

std::optional<uint64_t> Game::delayedWorldTime(float seconds) const {
    // The delay, in whole milliseconds, is added in full, however many days
    // it spans, at most to the last time a saved event's day holds. A delay a
    // millisecond or more below zero, or one that is not a number, posts
    // nothing; one less below zero is due at once.
    if (!(seconds * static_cast<float>(kMillisecondsInSecond) > -1.0f)) {
        return std::nullopt;
    }
    return getCalendarTimeAfter(_worldTimeMilliseconds, getWholeMilliseconds(seconds),
                                millisecondsPerWorldDay(), SavedEventRecord::kLastDay);
}

void Game::postDelayedCommand(Object &owner, std::optional<std::reference_wrapper<const Object>> caller, std::shared_ptr<Action> command, float seconds) {
    const auto when = delayedWorldTime(seconds);
    if (!when) {
        return;
    }
    SavedEventRecord event;
    setEventDue(event, *when);
    event.object = SavedObjectReference::fromRuntimeId(owner.id());
    if (caller) {
        event.caller = SavedObjectReference::fromRuntimeId(caller->get().id());
    }
    event.eventId = static_cast<uint32_t>(SavedEventType::Timed);
    _module->enqueueSaveEvent(std::move(event), std::move(command));
}

static constexpr float kMotionBlurRatio = 0.75f;

// While a minigame runs, its script owns the speed blur.
bool Game::isMiniGameActive() const {
    return _swoopRace.isActive() || _turret.isActive();
}

std::optional<glm::vec3> Game::miniGamePlayerPosition() const {
    if (_minigameSession) {
        return _minigameSession->player()->position;
    }
    return _turret.isActive() ? std::make_optional(_turret.position()) : std::nullopt;
}

void Game::addMotionBlurProgram(bool onPlayer) {
    ++_motionBlurPrograms;
    if (!onPlayer || _motionBlurPrograms != 1 || isMiniGameActive()) {
        return;
    }
    setSpeedBlurRatio(kMotionBlurRatio);
    setSpeedBlur(true);
}

void Game::removeMotionBlurProgram() {
    _motionBlurPrograms = std::max(0, _motionBlurPrograms - 1);
    if (_motionBlurPrograms == 0 && !isMiniGameActive()) {
        setSpeedBlur(false);
    }
}

void Game::setAutoLevelUpNPCs(bool on) {
    _options.game.gameplay.autoLevelUpNPCs = on;
    if (on) {
        _party.levelUpCompanionsByThemselves();
    }
}

void Game::setBrightness(int brightness) {
    _options.game.brightness = brightness;
    _options.graphics.gamma = gammaForBrightness(brightness, isTSL());
}

// The speed blur asked for stays asked for while Force Speed is off, so
// turning the option back on draws it again.
void Game::setForceSpeed(bool on) {
    _options.game.forceSpeed = on;
    _services.scene.graphs.get(kSceneMain).setSpeedBlur(on && _speedBlurWanted);
}

bool Game::environmentalEffectsAvailable() const {
    return _services.audio.context.reverbTier() != ReverbTier::None;
}

void Game::setEnvironmentalEffects(bool on) {
    _options.audio.environmentalEffects = on;
    _services.audio.mixer.setEffectsOn(on);
}

// TSL draws the blur only while Force Speed is on.
void Game::setSpeedBlur(bool enabled) {
    _speedBlurWanted = enabled;
    _services.scene.graphs.get(kSceneMain).setSpeedBlur(enabled && _options.game.forceSpeed);
}

void Game::setSpeedBlurRatio(float ratio) {
    _services.scene.graphs.get(kSceneMain).setSpeedBlurRatio(ratio);
}

// The fury overlays fx_fury01 to fx_fury03, by fury level.
static constexpr int kMaxFuryLevel = 3;

// A row outside the table lays nothing.
void Game::enableVideoEffect(int row) {
    disableVideoEffect();
    if (row < 0 || row >= static_cast<int>(_videoEffects.size())) {
        return;
    }
    const auto &video = _videoEffects[row];
    scene::VideoEffect effect;
    // The fury level picks its texture and 0 is no fury.
    const int furyLevel = std::clamp(video.fury, 0, kMaxFuryLevel);
    // A row enabling any of its parts is the current effect.
    if (video.scanNoise || video.saturation || video.clairvoyance || video.forceSight || video.fury != 0) {
        _videoEffectType = row;
    }
    if (video.scanNoise) {
        effect.scanNoise = _services.resource.textures.get("filmnoisetex", TextureUsage::Sprite);
    }
    effect.forceSight = video.forceSight;
    if (video.clairvoyance || furyLevel > 0) {
        effect.distortion = _services.resource.textures.get("distortiontex", TextureUsage::Sprite);
    }
    if (video.clairvoyance) {
        effect.clairvoyance = _services.resource.textures.get("fx_clair01", TextureUsage::Sprite);
    }
    if (furyLevel > 0) {
        effect.fury = _services.resource.textures.get("fx_fury0" + std::to_string(furyLevel), TextureUsage::Sprite);
    }
    if (video.saturation) {
        effect.saturation = true;
        effect.modulation = video.modulation;
        effect.saturationAmount = video.saturationAmount;
    }
    if (!effect.scanNoise && !effect.saturation && !effect.forceSight && !effect.clairvoyance && !effect.fury) {
        return;
    }
    _services.scene.graphs.get(kSceneMain).setVideoEffect(std::move(effect));
}

// A camera that changed earlier in the frame sets the engine's mode first,
// so the script's mode outlasts it. TSL's dialog mode turns off the Force
// Sight look until a video effect is next shown.
void Game::setCameraMode(int mode) {
    syncEngineCameraMode();
    _cameraMode = mode;
    if (isTSL() && mode == kDialogCameraMode) {
        _services.scene.graphs.get(kSceneMain).clearForceSight();
    }
}

// The follow camera is on a stick, or in combat; free look and the cameras of
// conversations and cutscenes are modes of their own.
void Game::syncEngineCameraMode() {
    int mode = kOnAStickCameraMode;
    switch (_cameraType) {
    case CameraType::FirstPerson:
        mode = kFreeLookCameraMode;
        break;
    case CameraType::ThirdPerson: {
        auto *camera = _module && _module->area() ? dynamic_cast<ThirdPersonCamera *>(getActiveCamera()) : nullptr;
        mode = camera && camera->isCombat() ? kCombatCameraMode : kOnAStickCameraMode;
        break;
    }
    default:
        mode = kDialogCameraMode;
        break;
    }
    if (mode != _engineCameraMode) {
        _engineCameraMode = mode;
        _cameraMode = mode;
    }
}

void Game::disableVideoEffect() {
    if (_videoEffectType == kNoVideoEffect) {
        return;
    }
    _videoEffectType = kNoVideoEffect;
    _services.scene.graphs.get(kSceneMain).setVideoEffect(std::nullopt);
}

// The videoeffects rows of the leader's Force Sight and of its three Fury levels.
static constexpr int kForceSightVideoEffect = 4;
static constexpr int kFirstFuryVideoEffect = 7;
static constexpr int kLastFuryVideoEffect = 9;

void Game::updateLeaderVideoEffect() {
    if (!isTSL()) {
        return;
    }
    const auto isLeaderEffectRow = [](int row) {
        return row == kForceSightVideoEffect || (row >= kFirstFuryVideoEffect && row <= kLastFuryVideoEffect);
    };
    if (_dialogUnderWay) {
        if (isLeaderEffectRow(_videoEffectType)) {
            disableVideoEffect();
        }
        return;
    }
    const auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    // Showing the row that is already the current effect changes nothing.
    const auto show = [this](int row) {
        if (_videoEffectType != row) {
            enableVideoEffect(row);
        }
    };
    bool fury = false;
    for (const auto &effect : leader->effects()) {
        if (effect.type() == EffectType::ForceSight) {
            show(kForceSightVideoEffect);
            return;
        }
        fury |= effect.type() == EffectType::Fury;
    }
    if (_services.scene.graphs.get(kSceneMain).isSpeedBlurEnabled()) {
        disableVideoEffect();
    } else if (fury) {
        show(leader->furySpellState());
    } else if (isLeaderEffectRow(_videoEffectType)) {
        disableVideoEffect();
    }
}

void Game::enableScriptVideoEffect(int row) {
    if (isTSL()) {
        _scriptVideoEffectHeld = true;
    }
    enableVideoEffect(row);
}

void Game::disableScriptVideoEffect() {
    if (isTSL()) {
        _scriptVideoEffectHeld = false;
    }
    disableVideoEffect();
}

void Game::postObjectDestruction(Object &target, uint32_t callerId, float seconds, bool keepsCallerFade) {
    const auto when = delayedWorldTime(seconds);
    if (!when) {
        return;
    }
    SavedEventRecord event;
    setEventDue(event, *when);
    event.eventId = static_cast<uint32_t>(SavedEventType::DestroyObject);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.caller = SavedObjectReference::fromRuntimeId(callerId);
    _module->enqueueSaveEvent(std::move(event), nullptr, keepsCallerFade);
}

void Game::queueEffectRemoval(Object &target, EffectId id) {
    SavedEventRecord event;
    setEventDueAfter(event, 0);
    event.object = SavedObjectReference::fromRuntimeId(target.id());
    event.eventId = static_cast<uint32_t>(SavedEventType::RemoveEffect);
    EffectInstance value;
    value.id = id;
    value.creatorId = kSavedEffectInvalidObjectId;
    event.payload = std::move(value);
    bindSavedObjectReference(event.object);
    _module->enqueueBoundSaveEvent(std::move(event));
}

std::optional<float> Game::remainingEffectDuration(const EffectInstance &effect, uint64_t now) const {
    if (effect.durationType() != DurationType::Temporary) {
        return std::nullopt;
    }
    if (effect.expiryOrigin == EffectExpiryOrigin::RuntimeCountdown ||
        effect.expiryOrigin == EffectExpiryOrigin::None)
        return effect.duration;
    const uint64_t expiry = toWorldMilliseconds(effect.expiryDay, effect.expiryTime);
    const auto millisecondsInSecond = static_cast<float>(kMillisecondsInSecond);
    return expiry >= now ? static_cast<float>(expiry - now) / millisecondsInSecond
                         : -static_cast<float>(now - expiry) / millisecondsInSecond;
}

void Game::setGUIProjection() {
    _services.graphics.uniforms.setGlobals([this](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(
            0.0f,
            static_cast<float>(_options.graphics.width),
            static_cast<float>(_options.graphics.height),
            0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
}

void Game::renderGUI() {
    R_PROFILE_ZONE("Game::renderGUI");
    setGUIProjection();
    bool gameplayHUD = _screen == Screen::InGame || _screen == Screen::SwoopRace || _screen == Screen::Turret;
    // A conversation shows play's HUD until its first line is spoken, and
    // under its own panels once it has given play its input back.
    if (_screen == Screen::InGame || conversationWaitsToSpeak()) {
        if (_cameraType == CameraType::ThirdPerson && isHUDShown()) {
            renderHUD();
        }
    } else if (conversationGivesInputToPlay()) {
        if (isHUDShown()) {
            renderHUD();
        }
    } else if (gameplayHUD) {
        if (auto gui = getScreenGUI()) {
            gui->render();
        }
        if (_hud) {
            _hud->renderMinigamePause();
        }
    }
    renderGlobalFade();
    if (_screen == Screen::InGame && _cameraType == CameraType::ThirdPerson && _hud) {
        _hud->renderModal();
    }
    if (!gameplayHUD) {
        // The container screen is drawn over the conversation it was opened over.
        if (isContainerOverConversation()) {
            _conversation->render();
        }
        // A station is drawn alone, over its own backdrop: the screen it
        // covers is not. Pazaak's wager is a box over the side deck.
        if (_screen == Screen::PazaakWager && _pazaakSetup) {
            _pazaakSetup->render();
        }
        auto gui = getScreenGUI();
        if (gui) {
            gui->render();
        }
    }
    // The message box opened last is drawn over the other; a box held under
    // a station is not drawn.
    const bool tutorialOver = isTutorialPopupOver();
    const auto renderPopup = [](const std::unique_ptr<ConfirmPopup> &popup, bool held) {
        if (popup && popup->isVisible() && !held) {
            popup->render();
        }
    };
    if (tutorialOver) {
        renderPopup(_confirmPopup, _messageBoxUnderStation);
        renderPopup(_tutorialPopup, _tutorialUnderStation);
    } else {
        renderPopup(_tutorialPopup, _tutorialUnderStation);
        renderPopup(_confirmPopup, _messageBoxUnderStation);
    }
    renderPopup(_datapadBox, _datapadUnderStation);
    // The tooltip shows over the screens, but not in free-look, while the
    // mouse turns the camera or while a controller is in use.
    if (!_freeLook && !isMouseLooking() && !isPointerIdle()) {
        _services.gui.guis.tooltip().render();
    }
    // The credits cover everything, the fade included, and hide the pointer.
    // The pointer also hides while a controller is in use, while the mouse
    // turns the camera, while a conversation's line hides it with the
    // conversation on top and no message box over it, and while a minigame's
    // input class does, unless a message box is up.
    if (_credits) {
        _credits->render();
    } else {
        // The loading screen has nothing to point at, and the pointer's
        // position waits with the rest of the input until the load ends.
        _pointer->render(_options.graphics,
                         isPointerIdle() || relativeMouseMode() || _screen == Screen::Loading ||
                             (_conversationHidesPointer && _screen == Screen::Conversation && !topShownPopup()) ||
                             (_minigameHidesPointer && !topShownPopup()));
    }
    renderDeveloperOverlay();
}

void Game::renderGlobalFade() {
    float alpha = _globalFade.opacity();
    if (alpha <= 0.0f) {
        return;
    }
    renderScreenFill(_globalFade.color(), alpha);
}

void Game::renderScreenFill(const glm::vec3 &color, float alpha) {
    auto &graphics = _services.graphics;
    auto &context = graphics.context;
    GlobalUniforms previousGlobals;
    LocalUniforms previousLocals;
    graphics.uniforms.setGlobals([&](auto &globals) {
        previousGlobals = globals;
        globals.reset();
        globals.projection = glm::ortho(0.0f, static_cast<float>(_options.graphics.width),
                                        static_cast<float>(_options.graphics.height), 0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    graphics.uniforms.setLocals([&](auto &locals) { previousLocals = locals; });
    context.withDepthTestMode(DepthTestMode::None, [&]() {
        context.withDepthMask(false, [&]() {
            context.withBlendMode(BlendMode::Normal, [&]() {
                context.withFaceCullMode(FaceCullMode::None, [&]() {
                    context.withPolygonMode(PolygonMode::Fill, [&]() {
                        // Inherit the GUI viewport, including window/drawable
                        // scaling. Logical GUI dimensions need not be pixels.
                        graphics.uniforms.setLocals([&](auto &locals) {
                            locals.reset();
                            locals.model = glm::scale(glm::mat4(1.0f),
                                                      glm::vec3(_options.graphics.width, _options.graphics.height, 1.0f));
                            locals.color = glm::vec4(color, alpha);
                        });
                        context.useProgram(graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
                        graphics.meshRegistry.get(MeshName::quad).draw(graphics.statistic);
                    });
                });
            });
        });
    });
    graphics.uniforms.setLocals([&](auto &locals) { locals = previousLocals; });
    graphics.uniforms.setGlobals([&](auto &globals) { globals = previousGlobals; });
}

// The pause, an autopause and one asked for in this frame included, refuses
// before anything else. The wait passes once more than a second has counted;
// once passed, it stays passed.
bool Game::passDialogGate() {
    static constexpr float kDialogGateWait = 1.0f;
    if (_paused || isPausedAtFrameEnd()) {
        return false;
    }
    if (_dialogGatePassed) {
        return true;
    }
    if (!_dialogGateOpen || _dialogGateWait <= kDialogGateWait) {
        return false;
    }
    _dialogGatePassed = true;
    return true;
}

void Game::closeDialogGate() {
    _dialogGateOpen = false;
    _dialogGatePassed = false;
    _dialogGateWait = 0.0f;
}

void Game::openDialogGate() {
    _dialogGateOpen = true;
    _dialogGatePassed = false;
    _dialogGateWait = 0.0f;
}

void Game::advanceDialogGate(float dt) {
    if (_dialogGateOpen && !_dialogGatePassed && !_timeStopped && !_movie) {
        _dialogGateWait += dt;
    }
}

void Game::settleFadeArrival() {
    if (!_fadeArrival) {
        return;
    }
    if (_fadeArrivalModule.lock() == _module && _module) {
        // The area's sounds start on arrival, after the enter script and any
        // movie it plays.
        handAudioToArea();
        // Conversations may speak a second after arrival.
        openDialogGate();
        _globalFade.settleArrival(_fadeArrival);
    }
    _fadeArrival.reset();
    _fadeArrivalModule.reset();
}

void Game::renderDeveloperOverlay() {
    if (!_options.game.developer || !_developerOverlay.visible || !_module || _screen != Screen::InGame) {
        return;
    }
    if (!_developerFont) {
        _developerFont = _services.resource.fonts.get("fnt_console");
    }
    if (!_developerFont) {
        return;
    }

    auto camera = getActiveCamera();
    bool hasCamera = camera != nullptr;
    glm::mat4 projection(1.0f);
    glm::mat4 view(1.0f);
    if (camera) {
        projection = camera->cameraSceneNode()->camera()->projection();
        view = camera->cameraSceneNode()->camera()->view();
    }

    _services.graphics.uniforms.setGlobals([this](auto &globals) {
        globals.reset();
        globals.projection = glm::ortho(
            0.0f,
            static_cast<float>(_options.graphics.width),
            static_cast<float>(_options.graphics.height),
            0.0f, 0.0f, 100.0f);
        globals.projectionInv = glm::inverse(globals.projection);
    });
    _services.graphics.context.withBlendMode(BlendMode::Normal, [this]() {
        renderDeveloperBanner();
    });
    _services.graphics.context.withBlendMode(BlendMode::Normal, [this, hasCamera, &projection, &view]() {
        if (_developerOverlay.triggers && hasCamera) {
            renderDeveloperTriggerOverlay(projection, view);
        }
        if (_developerOverlay.actorLabels && hasCamera) {
            renderDeveloperActorLabels(projection, view);
        }
        if (_developerOverlay.watchedValues) {
            renderDeveloperWatchedValues();
        }
    });
}

void Game::renderDeveloperBanner() {
    std::vector<std::string> lines;
    lines.push_back("DEV OBSERVABILITY");
    lines.push_back(str(boost::format("%s overlay | %s triggers") %
                        kDeveloperOverlayToggleHelp %
                        kDeveloperTriggerToggleHelp));
    lines.push_back(str(boost::format("%s labels (%s) | %s verbose") %
                        kDeveloperActorToggleHelp %
                        (_developerOverlay.longActorLabels ? "long" : "short") %
                        kDeveloperActorLongToggleHelp));
    lines.push_back(str(boost::format("%s watch | ` console | Ctrl+F5 profiler") %
                        kDeveloperWatchToggleHelp));
    lines.push_back("V camera | +/- speed");

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    renderDeveloperPanel(
        lines,
        glm::vec2(0.5f * (static_cast<float>(_options.graphics.width) - maxWidth - 14.0f), 12.0f),
        glm::vec3(0.58f, 1.0f, 0.58f));
}

void Game::renderDeveloperTriggerOverlay(const glm::mat4 &projection, const glm::mat4 &view) {
    static glm::vec4 viewport(0.0f, 0.0f, 1.0f, 1.0f);
    auto area = _module ? _module->area() : nullptr;
    if (!area) {
        return;
    }

    const auto &opts = _options.graphics;
    for (const auto &object : area->getObjectsByType(ObjectType::Trigger)) {
        auto trigger = dyn_cast<Trigger>(object);
        if (!trigger) {
            continue;
        }
        const auto &geometry = trigger->geometry();
        if (geometry.empty()) {
            continue;
        }

        glm::vec3 centroid(0.0f);
        for (const auto &localPoint : geometry) {
            centroid += trigger->position() + localPoint;
        }

        // Trigger geometry now renders through the main scene pipeline; the overlay only adds labels.
        auto state = trigger->debugState();
        glm::vec4 color = trigger->debugColor();
        centroid /= static_cast<float>(geometry.size());
        glm::vec3 labelScreen = glm::project(centroid, view, projection, viewport);
        if (labelScreen.z >= 0.0f && labelScreen.z < 1.0f) {
            std::string label = str(boost::format("#%u %s") %
                                    trigger->id() %
                                    trigger->tag());
            if (!trigger->blueprintResRef().empty()) {
                label += " " + trigger->blueprintResRef();
            }
            label += str(boost::format(" [%s]") % triggerDebugStateName(state));
            glm::vec3 position(opts.width * labelScreen.x, opts.height * (1.0f - labelScreen.y), 0.0f);
            renderDeveloperText(label, position, glm::vec3(color), TextGravity::CenterBottom);
        }
    }
}

void Game::renderDeveloperActorLabels(const glm::mat4 &projection, const glm::mat4 &view) {
    auto area = _module ? _module->area() : nullptr;
    auto leader = _party.getLeader();
    if (!area || !leader) {
        return;
    }

    const auto &opts = _options.graphics;
    int rendered = 0;
    for (const auto &object : area->objects()) {
        bool supported = object->type() == ObjectType::Creature ||
                         object->type() == ObjectType::Door ||
                         object->type() == ObjectType::Placeable;
        bool inspected = object == area->hilightedObject() || object == area->selectedObject();
        if (!supported && !inspected) {
            continue;
        }

        float distance = object->getDistanceTo(*leader);
        if (!inspected && distance > kDeveloperActorLabelDistance) {
            continue;
        }

        glm::vec3 screen = area->getSelectableScreenCoords(object, projection, view);
        if (screen.z >= 1.0f) {
            continue;
        }

        int faction = getDebugFaction(object);
        bool hostile = false;
        auto creature = dyn_cast<Creature>(object);
        if (creature) {
            hostile = !creature->isDead() && _services.game.reputes.getIsEnemy(*creature, *leader);
        }

        glm::vec3 color = inspected ? glm::vec3(1.0f, 1.0f, 1.0f) : (hostile ? glm::vec3(1.0f, 0.42f, 0.36f) : glm::vec3(0.68f, 0.92f, 1.0f));
        std::string label;
        if (_developerOverlay.longActorLabels) {
            label = str(boost::format("#%u %s %s f=%d H=%d sel=%d cmd=%d vis=%d plot=%d") %
                        object->id() %
                        object->tag() %
                        object->blueprintResRef() %
                        faction %
                        static_cast<int>(hostile) %
                        static_cast<int>(object->isSelectable()) %
                        static_cast<int>(object->isCommandable()) %
                        static_cast<int>(object->visible()) %
                        static_cast<int>(object->plotFlag()));
        } else {
            label = str(boost::format("#%u %s") %
                        object->id() %
                        object->tag());
            if (!object->blueprintResRef().empty()) {
                label += " " + object->blueprintResRef();
            }
            if (hostile) {
                label += " [enemy]";
            }
            if (inspected) {
                label += str(boost::format(" [%s") % objectTypeName(object->type()));
                if (faction >= 0) {
                    label += str(boost::format(" f=%d") % faction);
                }
                label += "]";
            }
        }

        glm::vec3 position(opts.width * screen.x, opts.height * (1.0f - screen.y) - 18.0f - (rendered % 2) * 10.0f, 0.0f);
        renderDeveloperText(label, position, color, TextGravity::CenterBottom);
        if (++rendered >= 16) {
            break;
        }
    }
}

void Game::renderDeveloperWatchedValues() {
    auto area = _module ? _module->area() : nullptr;
    auto leader = _party.getLeader();
    auto selected = area ? area->selectedObject() : nullptr;
    auto hover = area ? area->hilightedObject() : nullptr;
    std::string room = leader && leader->room() ? leader->room()->name() : "-";
    glm::vec3 position = leader ? leader->position() : glm::vec3(0.0f);

    std::vector<std::string> lines;
    lines.push_back(str(boost::format("Watch (%s)") % kDeveloperWatchToggleHelp));
    lines.push_back(str(boost::format("screen=%s module=%s area=%s camera=%s") %
                        screenName(_screen) %
                        (_module ? _module->name() : "-") %
                        (area ? area->localizedName() : "-") %
                        cameraTypeName(_cameraType)));
    lines.push_back(str(boost::format("speed=%.1fx paused=%d relativeMouse=%d room=%s") %
                        _gameSpeed %
                        static_cast<int>(_paused) %
                        static_cast<int>(_relativeMouseMode) %
                        room));
    lines.push_back(str(boost::format("leader=#%u %s hp=%d/%d pos=%.2f,%.2f,%.2f") %
                        (leader ? leader->id() : 0) %
                        (leader ? leader->tag() : "-") %
                        (leader ? leader->currentHitPoints() : -1) %
                        (leader ? leader->maxHitPoints() : -1) %
                        position.x %
                        position.y %
                        position.z));
    lines.push_back(str(boost::format("selected=#%u %s/%s type=%s hp=%d/%d") %
                        (selected ? selected->id() : 0) %
                        (selected ? selected->tag() : "-") %
                        (selected ? selected->blueprintResRef() : "-") %
                        (selected ? objectTypeName(selected->type()) : "-") %
                        (selected ? selected->currentHitPoints() : -1) %
                        (selected ? selected->maxHitPoints() : -1)));
    lines.push_back(str(boost::format("hover=#%u %s/%s type=%s hp=%d/%d") %
                        (hover ? hover->id() : 0) %
                        (hover ? hover->tag() : "-") %
                        (hover ? hover->blueprintResRef() : "-") %
                        (hover ? objectTypeName(hover->type()) : "-") %
                        (hover ? hover->currentHitPoints() : -1) %
                        (hover ? hover->maxHitPoints() : -1)));

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    float panelWidth = maxWidth + 14.0f;
    float panelHeight = (_developerFont->height() + 2.0f) * static_cast<float>(lines.size()) + 10.0f;
    renderDeveloperPanel(
        lines,
        glm::vec2(static_cast<float>(_options.graphics.width) - panelWidth - 4.0f, 16.0f + panelHeight),
        glm::vec3(0.92f));
}

void Game::renderDeveloperText(const std::string &text, const glm::vec3 &position, const glm::vec3 &color, TextGravity gravity) {
    if (!_developerFont) {
        return;
    }
    _developerFont->render(text, position + glm::vec3(1.0f, 1.0f, 0.0f), glm::vec3(0.0f), gravity);
    _developerFont->render(text, position, color, gravity);
}

void Game::renderDeveloperPanel(const std::vector<std::string> &lines, glm::vec2 position, glm::vec3 color) {
    if (!_developerFont || lines.empty()) {
        return;
    }

    float maxWidth = 0.0f;
    for (const auto &line : lines) {
        maxWidth = glm::max(maxWidth, _developerFont->measure(line));
    }
    float lineHeight = _developerFont->height() + 2.0f;
    glm::vec2 size(maxWidth + 14.0f, lineHeight * lines.size() + 10.0f);
    position.x = glm::clamp(position.x, 4.0f, static_cast<float>(_options.graphics.width) - size.x - 4.0f);
    position.y = glm::clamp(position.y, 4.0f, static_cast<float>(_options.graphics.height) - size.y - 4.0f);

    renderDeveloperRect(position, size, glm::vec4(0.0f, 0.0f, 0.0f, 0.58f));
    glm::vec3 textPosition(position.x + 7.0f, position.y + 5.0f, 0.0f);
    for (const auto &line : lines) {
        renderDeveloperText(line, textPosition, color, TextGravity::RightBottom);
        textPosition.y += lineHeight;
    }
}

void Game::renderDeveloperRect(glm::vec2 position, glm::vec2 size, glm::vec4 color) {
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(position.x, position.y, 0.0f));
    transform = glm::scale(transform, glm::vec3(size.x, size.y, 1.0f));

    _services.graphics.uniforms.setLocals([transform, color](auto &locals) {
        locals.reset();
        locals.model = transform;
        locals.color = color;
    });
    _services.graphics.context.useProgram(_services.graphics.shaderRegistry.get(ShaderProgramId::mvpColor));
    _services.graphics.meshRegistry.get(MeshName::quad).draw(_services.graphics.statistic);
}

// Menu music that ends starts again. A track that could not play, one that
// ended without ever sounding or could not be played at all, is tried again
// after a while, as the area music is, and not at every frame.
static constexpr float kMenuMusicRetrySeconds = 10.0f;

void Game::updateMusic(float frameTime) {
    _areaMusic.setNight(isNightTime());
    _areaMusic.update(frameTime, _soundMode != SoundMode::AllPaused);
    if (_musicResRef.empty()) {
        return;
    }
    if (_music && _music->isPlaying()) {
        return;
    }
    if (_music && !_music->hasStartedSounding()) {
        _music.reset();
        _musicRetrySeconds = kMenuMusicRetrySeconds;
    }
    if (_musicRetrySeconds > 0.0f) {
        _musicRetrySeconds -= frameTime;
        return;
    }
    _music = playMusicTrack(_services, _musicResRef, AudioType::Music, kMusicSoundGroup);
    if (!_music) {
        _musicRetrySeconds = kMenuMusicRetrySeconds;
    }
}

void Game::releaseInputOnModuleEntry() {
    _leftButtonHeld = false;
    _alternateActionsHeld = false;
}

bool Game::beginTransition() {
    auto request = std::make_unique<TransitionRequest>();
    request->asked = _transitionsAsked;
    request->session = _runtimeSessionGeneration;
    request->source = _module;
    request->module = _nextModule;
    request->entry = _nextEntry;

    // Capture the origin (current module + leader location) before the deferred
    // transition runs, so a turret module entered from a script can return here.
    if (_module) {
        request->originModule = _module->name();
        if (auto leader = _party.getLeader()) {
            request->originPosition = leader->position();
            request->originFacing = leader->getFacing();
            request->haveOrigin = true;
        }
    }
    request->wasLifecycleActive = _turretLifecycle.active;

    releaseInputOnModuleEntry();
    const std::string &name = request->module;
    info("Preparing module '" + name + "'", LogChannel::Loading);
    unlockModuleSongs(name);
    try {
        request->preparation = _services.resource.director.beginModulePreparation(
            name, _services.resource.director.committedSaveWorkingState());
        // The frames that wait for the destination show its loading picture,
        // with no hint until the load begins.
        if (_module) {
            setLoadScreenHint(0);
            readyLoadingPicture(name);
        }
    } catch (const std::exception &e) {
        error("Failed preparing module '" + name + "': " + e.what(), LogChannel::Loading);
        dropScheduledTransition();
        _timingDiscontinuity = true;
        return false;
    }
    _transition = std::move(request);
    return continueTransition();
}

bool Game::continueTransition() {
    if (_load) {
        return continueLoad();
    }
    // Only the request the game still stands by goes on: one a later
    // scheduling superseded, one whose scheduling was taken back, and one
    // asked in a session or a module that is no longer there are let go,
    // and their preparation with them.
    if (_transition->asked != _transitionsAsked || _nextModule.empty() ||
        _transition->session != _runtimeSessionGeneration || !isCurrentModule(_transition->source)) {
        debug(LogChannel::Loading, "Transition to '%s' was let go before its destination was ready", _transition->module);
        endTransition();
        return !_nextModule.empty() && beginTransition();
    }
    std::unique_ptr<resource::PreparedModuleLoad> resources;
    PreparedDestinationModule prepared;
    try {
        resources = _transition->preparation->poll();
        if (!resources) {
            return true;
        }
        prepared = validateDestination(_transition->module, std::move(resources), /*initialSaveRestore=*/false);
    } catch (const std::exception &e) {
        error("Failed preparing module '" + _transition->module + "': " + e.what(), LogChannel::Loading);
        dropScheduledTransition();
        endTransition();
        return false;
    }

    auto request = std::move(_transition);
    // A picture a frame has already shown is not readied again; the leaving
    // stage draws it once more, with the load's hint.
    _loadPictureUp = request->pictureShown;
    auto load = beginLoad(
        std::move(prepared),
        request->entry,
        /*initialSaveRestore=*/false,
        /*resourcesCommitted=*/false,
        nullptr);
    load->request = std::move(request);
    return continueLoad();
}

// Once the source module is left the load answers to nothing that was asked
// before: it is the session's own, and goes on while that session lasts and
// no other module has been made in it. A transition scheduled while it goes
// on is dropped when it ends, as one scheduled during a load always was.
bool Game::continueLoad() {
    auto load = _load;
    if (load->stage != ModuleLoad::Stage::Leaving && (load->session != _runtimeSessionGeneration || _module)) {
        debug(LogChannel::Loading, "The load of '%s' was let go: its session ended", load->name);
        _load.reset();
        return false;
    }
    if (stepLoad(std::chrono::steady_clock::now() + kLoadStepBudget)) {
        return true;
    }
    dropScheduledTransition();
    if (load->loaded) {
        enterScheduledMinigame(*load->request);
    }
    // The frame goes on in the module the load arrived in, as it does after
    // a load that never waited.
    return false;
}

// The load's source is gone, so it ends as a step that failed after the
// commit ends it: at the main menu, with its scheduling dropped.
void Game::failLoadBetweenSteps(const std::string &what) {
    auto load = _load;
    error("Failed showing the loading screen for module '" + load->name + "': " + what, LogChannel::Loading);
    retireToMainMenu();
    endLoadingScreen();
    dropScheduledTransition();
    if (_load == load) {
        _load.reset();
    }
}

// By owner, so that a module since let go is not taken for none, and a
// request made with no module still answers to none.
bool Game::isCurrentModule(const std::weak_ptr<Module> &module) const {
    return !module.owner_before(_module) && !_module.owner_before(module);
}

void Game::dropScheduledTransition() {
    _nextModule.clear();
    _nextEntry.clear();
    _moduleTransitionMovies.clear();
}

void Game::endTransition() {
    _transition.reset();
    _timingDiscontinuity = true;
}

void Game::enterScheduledMinigame(const TransitionRequest &request) {
    const std::string &target = request.module;
    std::string originModule = request.originModule;
    glm::vec3 originPosition = request.originPosition;
    float originFacing = request.originFacing;
    bool haveOrigin = request.haveOrigin;
    const bool wasLifecycleActive = request.wasLifecycleActive;

    // A transition into an area declaring a minigame enters its minigame session
    // automatically. A session scheduled by startturretgame carries the origin
    // captured before the transition was queued.
    bool pendingTurret = _pendingTurret.active && boost::iequals(_pendingTurret.targetModule, target);
    if (pendingTurret) {
        originModule = _pendingTurret.originModule;
        originPosition = _pendingTurret.originPosition;
        originFacing = _pendingTurret.originFacing;
        haveOrigin = _pendingTurret.haveOrigin;
    }

    if (wasLifecycleActive || _turretLifecycle.active) {
        return;
    }
    if (originModule.empty() || boost::iequals(originModule, target)) {
        if (pendingTurret) {
            abandonPendingTurret("no origin module");
        }
        return;
    }
    auto mod = _module;
    auto area = mod ? mod->area() : nullptr;
    bool hasMinigame = area && area->hasMinigame();
    MinigameType minigameType = hasMinigame ? area->miniGame().type : MinigameType::None;

    auto resolution = resolveTurretRequest(pendingTurret, hasMinigame, minigameType);
    if (resolution == TurretRequestResolution::AbortNoMinigame ||
        resolution == TurretRequestResolution::AbortWrongType) {
        abandonPendingTurret(turretRequestResolutionMessage(resolution));
        return;
    }

    if (!hasMinigame) {
        return;
    }
    if (minigameType == MinigameType::Turret) {
        // The turret comes up as part of the arrival, once the module's load
        // script has run (see startScheduledTurret).
        _pendingTurret.active = true;
        _pendingTurret.targetModule = target;
        _pendingTurret.originModule = originModule;
        _pendingTurret.originPosition = originPosition;
        _pendingTurret.originFacing = originFacing;
        _pendingTurret.haveOrigin = haveOrigin;
        return;
    }
}

void Game::stopMovement() {
    // Reached with no module while one is being swapped in: loadGame resets the
    // game before the destination module is up, and the menus that call this
    // outlive that reset. There is no player to halt and no in-game camera for
    // getActiveCamera to find, so there is nothing to stop.
    if (!_module) {
        return;
    }

    auto camera = getActiveCamera();
    if (camera) {
        camera->stopMovement();
    }
    _module->player().stopMovement();
}

void Game::resetDriveAcceleration() {
    if (_module) {
        _module->resetPlayerDrive();
    }
}

void Game::scheduleModuleTransition(const std::string &moduleName, const std::string &entry) {
    ++_transitionsAsked;
    _nextModule = moduleName;
    _nextEntry = entry;
}

// The transition's movies join those already queued, and play as the module
// is loaded.
void Game::scheduleModuleTransitionWithMovies(const std::string &moduleName, const std::string &entry, std::vector<std::string> movies) {
    ++_transitionsAsked;
    _nextModule = moduleName;
    _nextEntry = entry;
    for (const auto &name : movies) {
        const std::string movie = boost::to_lower_copy(name);
        const bool listed = listsMovie(_moduleTransitionMovies, movie);
        if (listMovie(movie, _moduleTransitionMovies) && !listed) {
            _movieQueue.push_back({movie, false});
        }
    }
}

bool Game::listMovie(const std::string &name, std::vector<std::string> &list) {
    const std::string movie = boost::to_lower_copy(name);
    if (movie.empty() || !_services.resource.movies.exists(movie)) {
        return false;
    }
    if (!listsMovie(list, movie)) {
        list.push_back(movie);
    }
    return true;
}

bool Game::startVideo(const std::string &name, bool streamingMusic, bool skippable) {
    _movie = _services.resource.movies.get(name);
    _timingDiscontinuity = true;
    if (!_movie) {
        return false;
    }
    markMovieShown(name);
    if (_evilEndingInProgress) {
        _movie->mute();
    }
    // A movie ends the area's music and ambient loop for good; one that
    // comes before arrival, as an enter script's, leaves the music to start
    // on arrival but no ambient loop. Every other sound waits for it, including
    // sounds started before it is first shown; a movie that lets music play
    // leaves area music set to play through movies sounding while it fades.
    _areaMusic.stopSoundsForMovie();
    _services.audio.mixer.setSoundsHeldForMovie(
        true, streamingMusic ? _areaMusic.musicPlayingThroughMovies() : nullptr);
    _movieSkippable = skippable;
    return true;
}

bool Game::playNextMovie() {
    while (!_movieQueue.empty()) {
        const auto next = std::move(_movieQueue.front());
        _movieQueue.pop_front();
        if (startVideo(next.name, next.streamingMusic, next.skippable)) {
            return true;
        }
    }
    return false;
}

void Game::updateMovie(float frameTime) {
    _movie->update(frameTime);

    if (_movie->isFinished()) {
        _movie.reset();
        _timingDiscontinuity = true;
        playNextMovie();
    }
}

static constexpr float kThirdPersonListenerShare = 0.75f;

void Game::updateCamera(float dt, float worldDt) {
    R_PROFILE_ZONE("Game::updateCamera");
    // The world cameras belong to a module's area: the main menu and character
    // generation have none.
    if (!_module) {
        return;
    }
    auto &area = *_module->area();
    updateFreeLookExits();
    // Party combat mode holds the third-person camera in its combat behavior.
    area.setThirdPersonCombat(_partyCombatMode);
    // The combat camera follows the leader's posed head every frame.
    if (_partyCombatMode) {
        area.update3rdPersonCameraTarget();
    }
    auto &thirdPerson = *area.getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
    switch (_screen) {
    case Screen::Container:
        // Under the container screen a conversation keeps its camera.
        if (!isContainerOverConversation()) {
            break;
        }
        [[fallthrough]];
    case Screen::Conversation:
        takeConversationCamera();
        break;
    case Screen::InGame:
        if (_cameraType != CameraType::FirstPerson && _cameraType != CameraType::ThirdPerson) {
            _cameraType = CameraType::ThirdPerson;
            // Returning to play during combat aims the camera from the leader
            // toward the last target.
            auto leader = _party.getLeader();
            auto target = _lastTarget.resolve();
            // The combat camera starts turning from rest again.
            if (_partyCombatMode) {
                thirdPerson.resetCombatTurn();
            }
            if (_partyCombatMode && leader && target) {
                thirdPerson.faceAlong(leader->position(), target->position());
            }
        }
        break;
    // A minigame looks through the first-person camera it drives, including
    // after a conversation over it has taken a camera of its own.
    case Screen::Turret:
    case Screen::SwoopRace:
        _cameraType = CameraType::FirstPerson;
        break;
    default:
        break;
    }
    Camera *camera = getActiveCamera();
    if (camera) {
        // While the minigame has the keys, or the player's input is held,
        // play's camera takes no turn or tilt from them.
        thirdPerson.setTakesInput(_inputClass != InputClass::Minigame && !isPlayerInputHeld());
        // Play moves the view's tilt limits each frame it has the keys, while
        // the leader is not down for the moment.
        if (playHasKeys() && _inputClass == InputClass::Play) {
            auto leader = _party.getLeader();
            if (leader && !leader->isTemporarilyDead()) {
                thirdPerson.updateTiltLimits(_leftButtonHeld, _module->player().steersBack(), dt);
            }
        }
        // The follow camera is placed at its first update since another
        // camera showed the scene, whatever was placed while it was away.
        if (_cameraType == CameraType::ThirdPerson && _updatedCameraType != CameraType::ThirdPerson) {
            thirdPerson.placeAtNextUpdate();
        }
        _updatedCameraType = _cameraType;
        // An animated camera's shot goes by the world's time, and so stands
        // still while the world is held, the player's pause included.
        camera->update(_cameraType == CameraType::Animated ? worldDt : dt);
        updateEnvironment(camera->sceneNode()->origin());
        // A walkmesh that came, went or moved may now stand between a sound
        // and the listener, or no longer stand there.
        if (auto area = _module ? _module->area() : nullptr) {
            auto &graph = area->graph();
            const std::pair<const scene::ISceneGraph *, uint32_t> revision {&graph, graph.walkmeshRevision()};
            if (revision != _obstructionRevision) {
                _obstructionRevision = revision;
                _services.audio.mixer.invalidateObstruction();
            }
        }
    }
}

void Game::updateListener() {
    Camera *camera = getActiveCamera();
    if (!camera) {
        return;
    }
    // Behind the leader the listener sits three quarters of the way from
    // the camera to the point it follows, the leader's camera hook; any
    // other view, the death orbit included, listens from the camera. While
    // the shot of a conversation's line or listed replies is its own placed
    // camera's, the listener sits that camera's mic range ahead of the camera
    // showing the scene, free look included.
    glm::vec3 listenerPosition {camera->sceneNode()->origin()};
    if (_cameraType == CameraType::ThirdPerson && _party.getLeader()) {
        auto &thirdPerson = *_module->area()->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson);
        if (!thirdPerson.isDeathOrbit()) {
            listenerPosition += kThirdPersonListenerShare * (thirdPerson.targetPosition() - listenerPosition);
        }
    }
    const bool conversationView {_cameraType != CameraType::ThirdPerson && conversationHasTakenView()};
    if (auto micRange = conversationView ? _conversation->placedCameraMicRange() : std::nullopt) {
        const glm::vec3 back {camera->sceneNode()->absoluteTransform()[2]};
        listenerPosition -= *micRange * glm::normalize(back);
    }
    _services.audio.context.setListenerPosition(std::move(listenerPosition));
    // The listener faces where the camera looks: down its local -Z, with
    // its local +Y up.
    const glm::mat4 &cameraTransform = camera->sceneNode()->absoluteTransform();
    _services.audio.context.setListenerOrientation(-glm::normalize(glm::vec3(cameraTransform[2])),
                                                   glm::normalize(glm::vec3(cameraTransform[1])));
}

void Game::updateEnvironment(const glm::vec3 &cameraPosition) {
    auto module = _module;
    auto area = module ? module->area() : nullptr;
    if (!area) {
        return;
    }
    // A conversation whose camera has taken the view hears from whichever
    // camera shows the scene, as Area::roomViewPosition sees from it.
    const Room *room = nullptr;
    if (conversationHasTakenView()) {
        room = area->roomUnder(cameraPosition);
    } else if (auto leader = _party.getLeader()) {
        room = leader->room();
    }
    if (!room || room == _soundRoom) {
        return;
    }
    // Every change of room eases the ambient scale, an area's first room
    // included.
    _soundRoom = room;
    const auto [envAudio, ambientScale] = area->roomAudio(*room);
    _services.audio.mixer.setAmbientScale(ambientScale);
    if (envAudio == _envAudio) {
        return;
    }
    _envAudio = envAudio;
    debug(LogChannel::Audio, "Room EnvAudio %d in %s", envAudio, room->name());
    if (auto environment = environmentOfEnvAudio(envAudio)) {
        _services.audio.context.setEnvironment(*environment);
    }
    _services.audio.mixer.setRoomReverb(envAudioReverberates(envAudio));
}

void Game::updateSceneGraph(float dt, std::optional<float> worldDt,
                            const std::optional<std::vector<RuntimeObjectRef<Object>>> &movingInTimeStop) {
    auto camera = getActiveCamera();
    if (!camera) {
        return;
    }
    auto &sceneGraph = _services.scene.graphs.get(kSceneMain);
    sceneGraph.setActiveCamera(camera->cameraSceneNode());
    // A creature picks its animation in its own update, after its spawn script.
    // One made later in the frame, or while the world is held, gets its first
    // here.
    for (const auto &object : _module->area()->getObjectsByType(ObjectType::Creature)) {
        const auto creature = std::static_pointer_cast<Creature>(object);
        const auto model = std::static_pointer_cast<ModelSceneNode>(creature->sceneNode());
        if (model && model->animationChannels().empty()) {
            creature->updateModelAnimation();
            // An animation shows once it has been moved on, which nothing else
            // does while the world is held.
            model->update(0.0f);
        }
    }
    // While time is stopped only the excluded objects' models animate; a held
    // world stops them too.
    if (worldDt && movingInTimeStop) {
        for (const auto &excluded : *movingInTimeStop) {
            auto object = excluded.resolve();
            auto model = object ? std::dynamic_pointer_cast<ModelSceneNode>(object->sceneNode()) : nullptr;
            if (model) {
                model->update(*worldDt);
            }
        }
    }
    sceneGraph.setRenderAABB(isShowAABBEnabled());
    sceneGraph.setRenderWalkmeshes(isShowWalkmeshEnabled());
    bool renderDeveloperTriggers = _options.game.developer &&
                                   _screen == Screen::InGame &&
                                   _developerOverlay.visible &&
                                   _developerOverlay.triggers;
    sceneGraph.setRenderTriggers(isShowTriggersEnabled() || renderDeveloperTriggers);
    sceneGraph.update(dt, movingInTimeStop ? std::nullopt : worldDt);
}

bool Game::getGlobalBoolean(const std::string &name) const {
    auto it = _globalBooleans.find(name);
    return it != _globalBooleans.end() ? it->second : false;
}

int Game::getGlobalNumber(const std::string &name) const {
    auto it = _globalNumbers.find(name);
    return it != _globalNumbers.end() ? it->second : 0;
}

std::string Game::getGlobalString(const std::string &name) const {
    auto it = _globalStrings.find(name);
    return it != _globalStrings.end() ? it->second : "";
}

std::shared_ptr<Location> Game::getGlobalLocation(const std::string &name) const {
    auto it = _globalLocations.find(name);
    return it != _globalLocations.end() ? it->second : nullptr;
}

void Game::setCustomToken(int token, std::string value) {
    _customTokens[token] = std::move(value);
}

static constexpr char kUnrecognizedToken[] = "<UNRECOGNIZED TOKEN>";

// The date and time tokens read the game's calendar. A year beyond the last
// one the calendar counts reads 1340.
static constexpr uint32_t kCalendarLastYear = 32767;
static constexpr uint32_t kCalendarYearPastLast = 1340;
// SetTime moves the calendar no further than this year.
static constexpr uint32_t kCalendarLastAdvanceYear = 32000;

void Game::advanceToTime(int hours, int minutes, int seconds, int milliseconds) {
    if ((hours | minutes | seconds | milliseconds) < 0) {
        return;
    }
    // The fields carry up from the milliseconds, in 64 bits so that no sum of
    // them wraps; the minutes carry by sixty, as the seconds do, whatever an
    // hour's length, and the hours carry whole days.
    static constexpr uint64_t kClockMinutesInHour = 60;
    const uint64_t totalSeconds =
        static_cast<uint64_t>(milliseconds) / kMillisecondsInSecond + static_cast<uint64_t>(seconds);
    const uint64_t totalMinutes = totalSeconds / kSecondsInMinute + static_cast<uint64_t>(minutes);
    const uint64_t totalHours = totalMinutes / kClockMinutesInHour + static_cast<uint64_t>(hours);
    const auto millisecond = static_cast<uint32_t>(milliseconds) % kMillisecondsInSecond;
    const auto second = static_cast<uint32_t>(totalSeconds % kSecondsInMinute);
    const auto minute = static_cast<uint32_t>(totalMinutes % kClockMinutesInHour);
    const auto hour = static_cast<uint32_t>(totalHours % kHoursInDay);
    uint64_t daysCarried = totalHours / kHoursInDay;

    const uint32_t timeOfDay =
        hour * millisecondsPerWorldHour() + minute * kMillisecondsInMinute + second * kMillisecondsInSecond + millisecond;

    // A time of day already past today is tomorrow's.
    if (daysCarried == 0 && timeOfDay < millisecondsPerWorldDay() && worldTimeOfDay() > timeOfDay) {
        daysCarried = 1;
    }
    // The days carried are counted on from today, within the years the
    // calendar moves to.
    const uint64_t day = static_cast<uint64_t>(worldTimeDay()) + daysCarried;
    if (day / kCalendarDaysInYear > kCalendarLastAdvanceYear) {
        return;
    }
    _worldTimeMilliseconds = toWorldMilliseconds(static_cast<uint32_t>(day), timeOfDay);
}

// What a token of stringtokens.2da stands for, by its actioncode.
enum class StringTokenAction {
    Deity = 0,
    GenderForm = 1,
    FullName = 2,
    FirstName = 3,
    LastName = 4,
    Race = 5,
    RaceLower = 6,
    Subrace = 7,
    Class = 8,
    ClassLower = 9,
    Level = 10,
    Alignment = 11,
    AlignmentLower = 12,
    LawChaos = 13,
    GoodEvil = 14,
    GameYear = 15,
    GameTime = 16,
    GameMonth = 17,
    PartOfDay = 18,
    StartAction = 19,
    StartCheck = 20,
    StartHighlight = 21,
    EndStart = 22,
    PlayerName = 23,
    Button = 24,
    KeyName = 25,
    MouseButton = 26,
    Bounty = 27
};

// The mouse-button texts a MouseButton token picks by its default value,
// with the buttons as they are and with them reversed.
static constexpr std::array<int, 4> kMouseButtonStrRefsK1 {48483, 48482, 48485, 48484};
static constexpr std::array<int, 4> kMouseButtonStrRefsTSL {48726, 48725, 48728, 48727};
static constexpr std::array<int, 4> kReversedMouseButtonStrRefsK1 {48482, 48483, 48484, 48485};
static constexpr std::array<int, 4> kReversedMouseButtonStrRefsTSL {48725, 48726, 48727, 48728};
// The bounty token reads this global number and names that many times this
// amount of credits.
static constexpr char kBountyGlobal[] = "300NAR_Bounty";
static constexpr int kBountyCreditsPerPoint = 500;

// Keys are numbered from the mouse's, then the keyboard's from Return, in
// bindablekeys.2da order, then the controller's. Key 0 names nothing.
static constexpr int kFirstKeyboardKey = 6;
static constexpr int kFirstControllerKey = 110;
// What a key outside the keyboard reads, and a keyboard key without a name.
static constexpr int kNonKeyboardKeyStrRefK1 = 48144;
static constexpr int kNonKeyboardKeyStrRefTSL = 48724;
static constexpr char kUnnamedKey[] = "N/A";
// The part of a bound key's number that names the key.
static constexpr int kKeyNumberMask = 0xff;

/** An input event the engine defines itself, and the key it takes. */
struct EngineInputEvent {
    int event {0};
    int key {0};
};

static constexpr std::array<EngineInputEvent, 24> kEngineInputEventsK1 {{
    {0x03, 110},
    {0x04, 111},
    {0x07, 111},
    {0x08, 110},
    {0x0b, 124},
    {0x0c, 113},
    {0x0d, 114},
    {0x17, 3},
    {0x18, 4},
    {0x19, 0},
    {0x41, 3},
    {0x42, 4},
    {0x43, 0},
    {0x44, 1},
    {0x45, 2},
    {0x46, 5},
    {0x50, 38},
    {0xb5, 6},
    {0xb6, 9},
    {0xb7, 10},
    {0xb8, 7},
    {0xb9, 8},
    {0xbb, 88},
    {0xbc, 89},
}};
static constexpr std::array<EngineInputEvent, 29> kEngineInputEventsTSL {{
    {0x01, 125},
    {0x03, 110},
    {0x04, 111},
    {0x07, 111},
    {0x08, 110},
    {0x0b, 122},
    {0x0c, 113},
    {0x0d, 114},
    {0x17, 3},
    {0x18, 4},
    {0x19, 0},
    {0x1a, 1},
    {0x33, 111},
    {0x34, 110},
    {0x37, 117},
    {0x38, 116},
    {0x41, 3},
    {0x42, 4},
    {0x43, 0},
    {0x44, 1},
    {0x45, 2},
    {0x46, 5},
    {0x50, 38},
    {0xb5, 6},
    {0xb6, 9},
    {0xb7, 10},
    {0xb8, 7},
    {0xb9, 8},
    {0xbb, 88},
}};

// The keymap.2da column of each input class, in the classes' order.
static constexpr std::array<const char *, 6> kInputClassColumns {"icpc", "icminigame", "icpcgui", "icdialog", "icfreelook", "icmovie"};

// The key a bindablekeys.2da key name stands for, among the keys the
// keyboard input reports.
static std::optional<input::KeyCode> keyOfName(const std::string &name) {
    static constexpr char kKeyboardPrefix[] = "KEYBOARD_";
    static const std::unordered_map<std::string, input::KeyCode> kNamedKeys {
        {"RETURN", input::KeyCode::Return},
        {"LEFT_ARROW", input::KeyCode::Left},
        {"RIGHT_ARROW", input::KeyCode::Right},
        {"UP_ARROW", input::KeyCode::Up},
        {"DOWN_ARROW", input::KeyCode::Down},
        {"LEFTSHIFT", input::KeyCode::LeftShift},
        {"RIGHTSHIFT", input::KeyCode::RightShift},
        {"LEFTALT", input::KeyCode::LeftAlt},
        {"RIGHTALT", input::KeyCode::RightAlt},
        {"LEFTCTRL", input::KeyCode::LeftControl},
        {"RIGHTCTRL", input::KeyCode::RightControl},
        {"TAB", input::KeyCode::Tab},
        {"ESC", input::KeyCode::Escape},
        {"HOME", input::KeyCode::Home},
        {"END", input::KeyCode::End},
        {"PAGEUP", input::KeyCode::PageUp},
        {"PAGEDOWN", input::KeyCode::PageDown},
        {"INSERT", input::KeyCode::Insert},
        {"DELETE", input::KeyCode::Delete},
        {"PRINTSCREEN", input::KeyCode::PrintScreen},
        {"SPACE", input::KeyCode::Space},
        {"NUMPADENTER", input::KeyCode::KeypadEnter},
        {"NUMPAD0", input::KeyCode::Keypad0},
        {"NUMPAD1", input::KeyCode::Keypad1},
        {"NUMPAD2", input::KeyCode::Keypad2},
        {"NUMPAD3", input::KeyCode::Keypad3},
        {"NUMPAD4", input::KeyCode::Keypad4},
        {"NUMPAD5", input::KeyCode::Keypad5},
        {"NUMPAD6", input::KeyCode::Keypad6},
        {"NUMPAD7", input::KeyCode::Keypad7},
        {"NUMPAD8", input::KeyCode::Keypad8},
        {"NUMPAD9", input::KeyCode::Keypad9},
        {"NUMPADDECIMAL", input::KeyCode::KeypadPeriod},
        {"NUMPADMINUS", input::KeyCode::KeypadMinus},
        {"NUMPADPLUS", input::KeyCode::KeypadPlus},
        {"NUMPADCOMMA", input::KeyCode::KeypadComma},
        {"MULTIPLY", input::KeyCode::KeypadMultiply},
        {"DIVIDE", input::KeyCode::KeypadDivide},
        {"CAPSLOCK", input::KeyCode::CapsLock},
        {"F13", input::KeyCode::F13},
        {"F14", input::KeyCode::F14},
        {"F15", input::KeyCode::F15},
        {"PAUSE", input::KeyCode::Pause},
        {"MINUS", input::KeyCode::Minus},
        {"EQUALS", input::KeyCode::Equals},
        {"BACK", input::KeyCode::Backspace},
        {"LBRACKET", input::KeyCode::LeftBracket},
        {"RBRACKET", input::KeyCode::RightBracket},
        {"SEMICOLON", input::KeyCode::Semicolon},
        {"APOSTROPHE", input::KeyCode::Quote},
        {"GRAVE", input::KeyCode::Backquote},
        {"BACKSLASH", input::KeyCode::Backslash},
        {"COMMA", input::KeyCode::Comma},
        {"PERIOD", input::KeyCode::Period},
        {"SLASH", input::KeyCode::Slash}};
    if (!boost::starts_with(name, kKeyboardPrefix)) {
        return std::nullopt;
    }
    const std::string key {name.substr(sizeof(kKeyboardPrefix) - 1)};
    // Letters and digits are their characters, and function keys run in order.
    if (key.size() == 1 && std::isalnum(static_cast<unsigned char>(key[0]))) {
        return static_cast<input::KeyCode>(std::tolower(static_cast<unsigned char>(key[0])));
    }
    if (key.size() > 1 && key[0] == 'F' && std::all_of(key.begin() + 1, key.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
        const int number {std::stoi(key.substr(1))};
        if (number >= 1 && number <= 12) {
            return static_cast<input::KeyCode>(static_cast<int>(input::KeyCode::F1) + number - 1);
        }
    }
    const auto named {kNamedKeys.find(key)};
    return named != kNamedKeys.end() ? std::optional<input::KeyCode>(named->second) : std::nullopt;
}

/** A keymap.2da row and the controller's button it has until the player binds another. */
struct RowButton {
    std::string_view label;
    input::KeyCode button;
};

// The controller's layout. A button may make several events, as those of play,
// of the minigames and of the in-game menu are taken in different places, and
// flourishing and clearing an action are told apart by what the leader is
// doing. The sticks move, turn the camera and steer as far as they are tilted.
static constexpr std::array<RowButton, 25> kRowButtons {{
    {"action239", input::KeyCode::GamepadSouth},
    {"action240", input::KeyCode::GamepadEast},
    {"action250", input::KeyCode::GamepadWest},
    {"action242", input::KeyCode::GamepadNorth},
    {"action245", input::KeyCode::GamepadNorth},
    {"action207", input::KeyCode::GamepadBack},
    {"action223", input::KeyCode::GamepadStart},
    {"action264", input::KeyCode::GamepadLeftStick},
    {"action208", input::KeyCode::GamepadRightStick},
    {"action241", input::KeyCode::GamepadLeftShoulder},
    {"action206", input::KeyCode::GamepadRightShoulder},
    {"action204", input::KeyCode::GamepadLeftTrigger},
    {"action205", input::KeyCode::GamepadRightTrigger},
    {"action243", input::KeyCode::GamepadLeftTrigger},
    {"action244", input::KeyCode::GamepadRightTrigger},
    {"action246", input::KeyCode::GamepadDPadLeft},
    {"action247", input::KeyCode::GamepadDPadRight},
    {"action248", input::KeyCode::GamepadDPadUp},
    {"action249", input::KeyCode::GamepadDPadDown},
    {"action217", input::KeyCode::GamepadSouth},
    {"action253", input::KeyCode::GamepadLeftShoulder},
    {"action282a", input::KeyCode::GamepadDPadUp},
    {"action282b", input::KeyCode::GamepadDPadDown},
    {"action283a", input::KeyCode::GamepadDPadLeft},
    {"action283b", input::KeyCode::GamepadDPadRight},
}};

// The further buttons that do what a row's does, but for those the player has
// bound to something else there: any button fires in the minigames, and Start
// pauses them as well.
static constexpr std::array<RowButton, 7> kFurtherButtons {{
    {"action217", input::KeyCode::GamepadSouth},
    {"action217", input::KeyCode::GamepadEast},
    {"action217", input::KeyCode::GamepadWest},
    {"action217", input::KeyCode::GamepadNorth},
    {"action217", input::KeyCode::GamepadLeftTrigger},
    {"action217", input::KeyCode::GamepadRightTrigger},
    {"action253", input::KeyCode::GamepadStart},
}};

/** An action of play, the keymap.2da event whose key it takes, and which of a two-key event's keys. */
struct PlayerBoundEvent {
    Keybind KeybindOptions::*binding;
    int event;
    bool alternate;
    /** The event's key is the action's second key. */
    bool secondKey;
};

static constexpr std::array<PlayerBoundEvent, 23> kPlayerBoundEvents {{
    {&KeybindOptions::moveForward, InputEvents::move, true, false},
    {&KeybindOptions::moveBackward, InputEvents::move, false, false},
    {&KeybindOptions::moveLeft, InputEvents::moveSideways, true, false},
    {&KeybindOptions::moveRight, InputEvents::moveSideways, false, false},
    {&KeybindOptions::cameraRotateLeft, InputEvents::cameraRotate, true, false},
    {&KeybindOptions::cameraRotateRight, InputEvents::cameraRotate, false, false},
    {&KeybindOptions::cycleTargetLeft, InputEvents::selectPrevious, false, false},
    {&KeybindOptions::cycleTargetRight, InputEvents::selectNext, false, false},
    {&KeybindOptions::defaultAction, InputEvents::defaultAction, false, false},
    {&KeybindOptions::cancelCombat, InputEvents::cancelCombat, false, false},
    {&KeybindOptions::pause, InputEvents::pause, false, false},
    {&KeybindOptions::pause, InputEvents::pauseAlternate, false, true},
    {&KeybindOptions::flourish, InputEvents::flourish, false, false},
    {&KeybindOptions::clearOneAction, InputEvents::clearOneAction, false, false},
    {&KeybindOptions::toggleStealth, InputEvents::stealth, false, false},
    {&KeybindOptions::walk, InputEvents::walk, false, false},
    {&KeybindOptions::targetLeftAction, InputEvents::targetLeftAction, false, false},
    {&KeybindOptions::targetMiddleAction, InputEvents::targetMiddleAction, false, false},
    {&KeybindOptions::targetRightAction, InputEvents::targetRightAction, false, false},
    {&KeybindOptions::personalPowerAction, InputEvents::personalPowerAction, false, false},
    {&KeybindOptions::personalMedicalAction, InputEvents::personalMedicalAction, false, false},
    {&KeybindOptions::personalOtherAction, InputEvents::personalOtherAction, false, false},
    {&KeybindOptions::personalMinesAction, InputEvents::personalMinesAction, false, false},
}};

// A controller's buttons are numbered from South, by their keys' order, which
// the triggers end.
static constexpr int kNumButtons = static_cast<int>(input::KeyCode::GamepadRightTrigger) - static_cast<int>(input::KeyCode::GamepadSouth) + 1;

/** The input event of a keymap.2da row, by its label: 209 for "action209", 280 for "action280a". */
static int eventOfRow(const std::string &label) {
    return std::atoi(label.c_str() + sizeof("action") - 1);
}

int Game::inputClassesOfRow(const TwoDA &keymap, int row) {
    int classes {0};
    for (size_t inputClass = 0; inputClass < kInputClassColumns.size(); ++inputClass) {
        if (keymap.getInt(row, kInputClassColumns[inputClass], 0) == 1) {
            classes |= 1 << inputClass;
        }
    }
    return classes;
}

// Giving up a race is Back's and not the button's that cancels combat, which
// the minigames then leave free.
int Game::buttonClassesOfRow(const TwoDA &keymap, const std::string &label) {
    const int row = keymap.indexByLabel(label);
    if (row == -1) {
        return 0;
    }
    const int classes {inputClassesOfRow(keymap, row)};
    return eventOfRow(label) == InputEvents::cancelCombat ? classes & ~classBit(InputClass::Minigame) : classes;
}

bool Game::isBindableButton(input::KeyCode button, int inputClasses) {
    const bool inPlay = (inputClasses & classBit(InputClass::Play)) != 0;
    const bool inMinigames = (inputClasses & classBit(InputClass::Minigame)) != 0;
    switch (button) {
    case input::KeyCode::GamepadLeftStick:
    case input::KeyCode::GamepadRightStick:
    case input::KeyCode::GamepadLeftShoulder:
    case input::KeyCode::GamepadRightShoulder:
    case input::KeyCode::GamepadLeftTrigger:
    case input::KeyCode::GamepadRightTrigger:
        return true;
    case input::KeyCode::GamepadBack:
        return inPlay || !inMinigames;
    case input::KeyCode::GamepadSouth:
    case input::KeyCode::GamepadEast:
    case input::KeyCode::GamepadWest:
    case input::KeyCode::GamepadNorth:
    case input::KeyCode::GamepadDPadUp:
    case input::KeyCode::GamepadDPadDown:
    case input::KeyCode::GamepadDPadLeft:
    case input::KeyCode::GamepadDPadRight:
        return inPlay || inMinigames;
    default:
        return false;
    }
}

// Every row has at most one button, the player's in place of its own. A row
// that must be shown is not the player's to change.
void Game::initGamepadInputEvents(const TwoDA &keymap) {
    _keymapRowButtons.clear();
    for (const RowButton &row : kRowButtons) {
        _keymapRowButtons.emplace(row.label, row.button);
    }
    for (const auto &[label, number] : _options.game.controllerMapping.keys) {
        const int row = keymap.indexByLabel(label);
        if (row == -1 || keymap.getInt(row, "forcedisplay", 0) != 0) {
            continue;
        }
        if (number == 0) {
            _keymapRowButtons.erase(label);
        }
        if (number < 1 || number > kNumButtons) {
            continue;
        }
        const auto button = static_cast<input::KeyCode>(static_cast<int>(input::KeyCode::GamepadSouth) + number - 1);
        if (isBindableButton(button, buttonClassesOfRow(keymap, label))) {
            _keymapRowButtons[label] = button;
        }
    }

    _gamepadInputEvents.clear();
    const auto add = [this](const std::string &label, input::KeyCode button) {
        _gamepadInputEvents.push_back({eventOfRow(label), label.back() == 'a', button});
    };
    for (const auto &[label, button] : _keymapRowButtons) {
        add(label, button);
    }
    for (const RowButton &further : kFurtherButtons) {
        const std::string label {further.label};
        const int classes {buttonClassesOfRow(keymap, label)};
        const bool taken = std::any_of(_keymapRowButtons.begin(), _keymapRowButtons.end(), [&](const auto &row) {
            return row.second == further.button && (buttonClassesOfRow(keymap, row.first) & classes) != 0;
        });
        if (!taken) {
            add(label, further.button);
        }
    }
}

bool Game::isGamepadKeyOf(int inputEvent, input::KeyCode key, std::optional<bool> alternate) const {
    return std::any_of(_gamepadInputEvents.begin(), _gamepadInputEvents.end(), [&](const GamepadInputEvent &entry) {
        return entry.event == inputEvent && entry.key == key && (!alternate || entry.alternate == *alternate);
    });
}

void Game::initInputEvents() {
    const bool tsl = isTSL();
    _inputEvents.clear();
    const auto addEngineEvents = [this](const auto &events) {
        for (const EngineInputEvent &engineEvent : events) {
            _inputEvents[engineEvent.event] = InputEventKeys {engineEvent.key, std::nullopt};
        }
    };
    if (tsl) {
        addEngineEvents(kEngineInputEventsTSL);
    } else {
        addEngineEvents(kEngineInputEventsK1);
    }

    auto keys = getRequiredTwoDA(_services.resource.twoDas, "bindablekeys");
    auto keymap = getRequiredTwoDA(_services.resource.twoDas, "keymap");
    _keyNameStrRefs.clear();
    _keyNames.clear();
    _keyCodes.clear();
    _bindableKeys.clear();
    for (int row = 0; row < keys->getRowCount(); ++row) {
        const std::string name {keys->getString(row, "keyname")};
        _keyNameStrRefs.push_back(keys->getInt(row, "keynamestrref", -1));
        _keyNames.push_back(name.substr(name.find('_') + 1));
        _keyCodes.push_back(keyOfName(name));
        _bindableKeys.push_back(keys->getInt(row, "bindable", 0) != 0);
    }

    const int lastMappedEvent = tsl ? InputEvents::lastMappedTSL : InputEvents::lastMappedK1;
    const auto rowOf = [&keymap](int event, const std::string &suffix) {
        return keymap->indexByLabel("action" + std::to_string(event) + suffix);
    };
    // A disabled row makes no event.
    const auto enabled = [&keymap](int row) {
        return row != -1 && keymap->getInt(row, "disabled", 0) != 1;
    };
    const auto makesEvent = [&](int event, int row) {
        return enabled(row) && (tsl || event != InputEvents::freeLook);
    };
    // Keys are read from the column of the talk table's language when an
    // enabled single-key row gives a key there, else from the first
    // language's.
    std::string column = "language" + std::to_string(static_cast<int>(_services.resource.strings.language()));
    bool languageHasKeys = false;
    for (int event = InputEvents::firstMapped; event <= lastMappedEvent && !languageHasKeys; ++event) {
        const int row = rowOf(event, "");
        languageHasKeys = makesEvent(event, row) && keymap->getInt(row, column, -1) >= 0;
    }
    if (!languageHasKeys) {
        column = "language0";
    }
    // A row the player bound takes the bound key, in its lowest byte, in
    // place of the keymap's. Each row's key and its keymap key are kept for
    // the keyboard configuration page, 0 for none.
    const auto &bound = _options.game.keymapping.keys;
    _keymapRowKeys.clear();
    _keymapDefaultKeys.clear();
    const auto keyOfRow = [&](int row, const std::string &label) {
        const int keymapKey = keymap->getInt(row, column, -1);
        _keymapDefaultKeys[label] = std::max(0, keymapKey);
        const auto boundKey = bound.find(label);
        const int key = boundKey != bound.end() ? (boundKey->second & kKeyNumberMask) : keymapKey;
        _keymapRowKeys[label] = std::max(0, key);
        return key;
    };
    // The rows the events' keys come from: each key is bound to the input
    // classes of its row.
    struct MappedKey {
        int event;
        bool alternate;
        int row;
    };
    std::vector<MappedKey> mappedKeys;
    // A single-key row makes an event only when it gives a key that is not
    // negative. KotOR's free-look row makes no event, but names the key.
    _freeLookKey.reset();
    _freeLookOffered = false;
    for (int event = InputEvents::firstMapped; event <= lastMappedEvent; ++event) {
        const int row = rowOf(event, "");
        const std::string label {"action" + std::to_string(event)};
        if (!tsl && event == InputEvents::freeLook && enabled(row)) {
            _freeLookOffered = true;
            _freeLookKey = keyCodeOf(keyOfRow(row, label));
        }
        const int key = makesEvent(event, row) ? keyOfRow(row, label) : -1;
        if (key < 0) {
            continue;
        }
        _inputEvents[event] = InputEventKeys {key, std::nullopt};
        mappedKeys.push_back({event, false, row});
    }
    // A two-key event is made from its A and B rows when both give a key that
    // is not negative and the two differ, or are both 0: the B key is its key
    // and the A key its alternate. Only the A row can disable it.
    for (int event = InputEvents::firstTwoKey; event <= InputEvents::lastTwoKey; ++event) {
        const int rowA = rowOf(event, "a");
        const int rowB = rowOf(event, "b");
        if (!enabled(rowA) || rowB == -1) {
            continue;
        }
        const int keyA = keyOfRow(rowA, "action" + std::to_string(event) + "a");
        const int keyB = keyOfRow(rowB, "action" + std::to_string(event) + "b");
        if (keyA < 0 || keyB < 0 || (keyA == keyB && keyA != 0)) {
            continue;
        }
        _inputEvents[event] = InputEventKeys {keyB, keyA};
        mappedKeys.push_back({event, true, rowA});
        mappedKeys.push_back({event, false, rowB});
    }
    if (tsl) {
        if (const auto freeLook = _inputEvents.find(InputEvents::freeLook); freeLook != _inputEvents.end()) {
            _freeLookOffered = true;
            _freeLookKey = keyCodeOf(freeLook->second.key);
        }
    }

    initGamepadInputEvents(*keymap);

    static constexpr int kPlayClasses {classBit(InputClass::Play) | classBit(InputClass::FreeLook)};

    // Play's events are those that play or free look takes. A keyboard key
    // that makes one reaches play in the input classes whose column takes
    // that event. Either Shift, and the tooltips key, are kept in the classes
    // their rows take, play's or not. A look-about key bound to another of
    // play's events too keeps to that event's classes, so that the event does
    // not act where only looking about does.
    _playKeyInputClasses.clear();
    const auto isLookAbout = [](const MappedKey &mapped) {
        return mapped.event == InputEvents::leftLookAbout || mapped.event == InputEvents::rightLookAbout;
    };
    std::stable_partition(mappedKeys.begin(), mappedKeys.end(), [&isLookAbout](const MappedKey &mapped) { return !isLookAbout(mapped); });
    for (const MappedKey &mapped : mappedKeys) {
        const int classes {inputClassesOfRow(*keymap, mapped.row)};
        const auto addKey = [&](input::KeyCode code) {
            if ((classes & kPlayClasses) != 0 || isAlternateActionsKey(code) || mapped.event == InputEvents::tooltips) {
                const auto [bound, added] = _playKeyInputClasses.try_emplace(code, classes);
                if (!added && !isLookAbout(mapped)) {
                    bound->second |= classes;
                }
            }
        };
        const auto &eventKeys = _inputEvents.at(mapped.event);
        if (const auto code {keyCodeOf(mapped.alternate ? eventKeys.alternateKey.value_or(-1) : eventKeys.key)}) {
            addKey(*code);
        }
        for (const GamepadInputEvent &entry : _gamepadInputEvents) {
            if (entry.event == mapped.event && entry.alternate == mapped.alternate) {
                addKey(entry.key);
            }
        }
    }
    bindPlayerKeys();
}

bool Game::isLookAboutKey(input::KeyCode key) const {
    return isInputEventKey(InputEvents::leftLookAbout, key) || isInputEventKey(InputEvents::rightLookAbout, key);
}

// Each action takes the key its event has, or none when the event's key is
// not a keyboard key, and the controller's key for that event. An action whose
// event the keymap does not make keeps its key unless one of play's events has
// taken it.
void Game::bindPlayerKeys() {
    static const KeybindOptions kDefaults {};
    auto &binds = _options.game.activeKeybinds();
    for (const PlayerBoundEvent &bound : kPlayerBoundEvents) {
        Keybind &binding = binds.*bound.binding;
        auto &keyCode = bound.secondKey ? binding.keyCodeAlt : binding.keyCode;
        if (!bound.secondKey) {
            binding.gamepadKey = input::KeyCode::Unknown;
        }
        const auto eventKeys = _inputEvents.find(bound.event);
        if (eventKeys == _inputEvents.end()) {
            const Keybind &kept = kDefaults.*bound.binding;
            keyCode = bound.secondKey ? kept.keyCodeAlt : kept.keyCode;
            if (_playKeyInputClasses.count(keyCode) != 0 || keyCode == _freeLookKey) {
                keyCode = input::KeyCode::Unknown;
            }
            continue;
        }
        const int key = bound.alternate ? eventKeys->second.alternateKey.value_or(0) : eventKeys->second.key;
        keyCode = keyCodeOf(key).value_or(input::KeyCode::Unknown);
        for (const GamepadInputEvent &entry : _gamepadInputEvents) {
            if (entry.event == bound.event && entry.alternate == bound.alternate) {
                binding.gamepadKey = entry.key;
            }
        }
    }
}

std::optional<input::KeyCode> Game::keyCodeOf(int key) const {
    const int row {key - kFirstKeyboardKey};
    if (row < 0 || row >= static_cast<int>(_keyCodes.size())) {
        return std::nullopt;
    }
    return _keyCodes[row];
}

std::optional<int> Game::keyOf(input::KeyCode code) const {
    for (size_t row = 0; row < _keyCodes.size(); ++row) {
        if (_keyCodes[row] == code) {
            return static_cast<int>(row) + kFirstKeyboardKey;
        }
    }
    return std::nullopt;
}

bool Game::isInputEventKey(int inputEvent, input::KeyCode key) const {
    const auto eventKeys = _inputEvents.find(inputEvent);
    if (eventKeys == _inputEvents.end()) {
        return false;
    }
    const auto makes = [this, key](int eventKey) { return keyCodeOf(eventKey) == key; };
    return isGamepadKeyOf(inputEvent, key) || makes(eventKeys->second.key) || (eventKeys->second.alternateKey && makes(*eventKeys->second.alternateKey));
}

bool Game::isFreeLookKey(input::KeyCode key) const {
    return _freeLookOffered && (key == _freeLookKey || isGamepadKeyOf(InputEvents::freeLook, key));
}

bool Game::isTwoKeyEventKey(int inputEvent, bool alternate, input::KeyCode key) const {
    const auto eventKeys = _inputEvents.find(inputEvent);
    if (eventKeys == _inputEvents.end()) {
        return false;
    }
    if (isGamepadKeyOf(inputEvent, key, alternate)) {
        return true;
    }
    const auto eventKey = alternate ? eventKeys->second.alternateKey : std::optional<int>(eventKeys->second.key);
    return eventKey && keyCodeOf(*eventKey) == key;
}

// Each direction takes its minigame key and its arrow; a minigame key comes
// before an arrow.
std::optional<MinigameDirection> Game::minigameDirectionOf(input::KeyCode key) const {
    static constexpr struct {
        int upDown;
        int leftRight;
    } kEvents[] {{InputEvents::minigameMove, InputEvents::minigameMoveSideways},
                 {InputEvents::arrowsUpDown, InputEvents::arrowsLeftRight}};
    for (const auto &events : kEvents) {
        if (isTwoKeyEventKey(events.upDown, true, key)) {
            return MinigameDirection::Up;
        }
        if (isTwoKeyEventKey(events.upDown, false, key)) {
            return MinigameDirection::Down;
        }
        if (isTwoKeyEventKey(events.leftRight, true, key)) {
            return MinigameDirection::Left;
        }
        if (isTwoKeyEventKey(events.leftRight, false, key)) {
            return MinigameDirection::Right;
        }
    }
    return std::nullopt;
}

int Game::keymapRowKey(const std::string &label) const {
    const auto key = _keymapRowKeys.find(label);
    return key != _keymapRowKeys.end() ? key->second : 0;
}

int Game::keymapDefaultKey(const std::string &label) const {
    const auto key = _keymapDefaultKeys.find(label);
    return key != _keymapDefaultKeys.end() ? key->second : 0;
}

std::optional<input::KeyCode> Game::keymapRowButton(const std::string &label) const {
    const auto button = _keymapRowButtons.find(label);
    return button != _keymapRowButtons.end() ? std::optional(button->second) : std::nullopt;
}

std::optional<input::KeyCode> Game::keymapDefaultButton(const std::string &label) {
    const auto row = std::find_if(kRowButtons.begin(), kRowButtons.end(), [&label](const RowButton &each) { return each.label == label; });
    return row != kRowButtons.end() ? std::optional(row->button) : std::nullopt;
}

std::optional<std::string> Game::buttonName(input::KeyCode button) const {
    const auto name = _controllerButtonNames.find(button);
    return name != _controllerButtonNames.end() ? std::optional(name->second) : std::nullopt;
}

// The key that opens the developer console is never bound.
std::optional<int> Game::bindableKeyOf(input::KeyCode code) const {
    if (code == input::KeyCode::Backquote) {
        return std::nullopt;
    }
    const auto key = keyOf(code);
    if (!key) {
        return std::nullopt;
    }
    const size_t row = static_cast<size_t>(*key - kFirstKeyboardKey);
    return row < _bindableKeys.size() && _bindableKeys[row] ? key : std::nullopt;
}

std::string Game::keyName(int key) const {
    auto &strings = _services.resource.strings;
    if (key < kFirstKeyboardKey || key >= kFirstControllerKey) {
        return strings.getText(isTSL() ? kNonKeyboardKeyStrRefTSL : kNonKeyboardKeyStrRefK1);
    }
    return nameOfKeyRow(static_cast<size_t>(key - kFirstKeyboardKey));
}

// A key the table gives no name is called by the character it types, or by
// the table's own name for it.
std::string Game::nameOfKeyRow(size_t row) const {
    if (row >= _keyNameStrRefs.size()) {
        return kUnnamedKey;
    }
    if (_keyNameStrRefs[row] > 0) {
        // TSL's Page Down has a stray number for a name.
        const std::string text {_services.resource.strings.getText(_keyNameStrRefs[row])};
        const bool number {text.size() > 1 && std::all_of(text.begin(), text.end(), [](unsigned char ch) { return std::isdigit(ch) != 0; })};
        if (!number) {
            return text;
        }
    }
    const int code {static_cast<int>(_keyCodes[row].value_or(input::KeyCode::Unknown))};
    return code > ' ' && code < 0x7f ? std::string(1, static_cast<char>(code)) : _keyNames[row];
}

void Game::bindKeymapKeys(const std::map<std::string, int> &keys, const std::map<std::string, std::optional<input::KeyCode>> &buttons) {
    for (const auto &[label, key] : keys) {
        _options.game.keymapping.keys[label] = key;
    }
    for (const auto &[label, button] : buttons) {
        _options.game.controllerMapping.keys[label] = button ? static_cast<int>(*button) - static_cast<int>(input::KeyCode::GamepadSouth) + 1 : 0;
    }
    if (!keys.empty()) {
        _options.game.keymapping.save(_options.game.configurationPath, isTSL());
    }
    if (!buttons.empty()) {
        _options.game.controllerMapping.save(_options.game.configurationPath, isTSL(), KeymappingOptions::Device::Controller);
    }
    // The tooltips and look-about keys held now may be others once the keys
    // are bound.
    if (_tooltipsInstant) {
        setTooltipInstantMode(false);
    }
    _mouseLookHeld = false;
    initInputEvents();
    loadTooltips();
}

void Game::loadTooltips() {
    if (_hud) {
        _hud->loadTooltips();
    }
    if (_inGame) {
        _inGame->loadTooltips();
    }
}

void Game::setControllerButtonNames(std::map<input::KeyCode, std::string> names) {
    _controllerButtonNames = std::move(names);
    loadTooltips();
}

// A paused TSL race is given up with Back (SwoopRace::handle), not with the
// button that cancels combat.
std::optional<std::string> Game::controllerButtonName(int inputEvent, bool alternate) const {
    if (!usesControllerScreens()) {
        return std::nullopt;
    }
    if (inputEvent == InputEvents::cancelCombat && _screen == Screen::SwoopRace) {
        return buttonName(input::KeyCode::GamepadBack);
    }
    const auto button = controllerButtonOf(inputEvent, alternate);
    return button ? buttonName(*button) : std::nullopt;
}

bool Game::namesControllerButtons() const {
    return usesControllerScreens() && !_controllerButtonNames.empty();
}

// A language's text file may leave a controller's text out.
int Game::textForDevice(int strRef) const {
    const auto text = namesControllerButtons() ? controllerTextOf(strRef, isTSL()) : std::nullopt;
    return text && !_services.resource.strings.getText(*text).empty() ? *text : strRef;
}

std::string Game::lineForDevice(const std::string &text, int strRef) const {
    const int shown = textForDevice(strRef);
    auto &strings = _services.resource.strings;
    return shown != strRef && text == strings.getText(strRef) ? strings.getText(shown) : text;
}

/** A button the texts name by a number, and the input event they name it for, which the player may bind to another. */
struct TextButton {
    int number;
    input::KeyCode button;
    int event;
};

// The fifth and the sixth are buttons that today's controllers lack, and the
// shoulders take their place.
static constexpr std::array<TextButton, 7> kTextButtons {{
    {16, input::KeyCode::GamepadSouth, InputEvents::defaultAction},
    {17, input::KeyCode::GamepadEast, InputEvents::cancelCombat},
    {18, input::KeyCode::GamepadWest, InputEvents::actionMenuQueue},
    {19, input::KeyCode::GamepadNorth, InputEvents::clearOneAction},
    {20, input::KeyCode::GamepadRightShoulder, InputEvents::changeCharacter},
    {21, input::KeyCode::GamepadLeftShoulder, InputEvents::pause},
    {22, input::KeyCode::GamepadBack, InputEvents::soloMode},
}};

// The first is for the default action in play and for the throttle in a race.
// Elsewhere it chooses, as South does whatever it is bound to.
std::optional<std::string> Game::textButtonName(int number) const {
    if (!namesControllerButtons()) {
        return std::nullopt;
    }
    const auto named = std::find_if(kTextButtons.begin(), kTextButtons.end(), [number](const TextButton &each) { return each.number == number; });
    if (named == kTextButtons.end()) {
        return std::nullopt;
    }
    const bool racing = _screen == Screen::SwoopRace;
    if (named->event == InputEvents::defaultAction && _screen != Screen::InGame && !racing) {
        return buttonName(named->button);
    }
    const int event = named->event == InputEvents::defaultAction && racing ? InputEvents::minigameFire : named->event;
    return buttonName(controllerButtonOf(event).value_or(named->button));
}

std::optional<input::KeyCode> Game::controllerButtonOf(int inputEvent, bool alternate) const {
    // Either pause event does the same.
    const int event = inputEvent == InputEvents::pauseAlternate ? InputEvents::pause : inputEvent;
    const auto entry = std::find_if(_gamepadInputEvents.begin(), _gamepadInputEvents.end(), [&](const GamepadInputEvent &each) {
        return each.event == event && each.alternate == alternate;
    });
    return entry != _gamepadInputEvents.end() ? std::optional(entry->key) : std::nullopt;
}

std::optional<input::KeyCode> Game::menuButtonOf(int inputEvent) const {
    const auto button = controllerButtonOf(inputEvent);
    return button && menuKeyOf(*button) == button ? button : std::nullopt;
}

void Game::captureKeys(std::function<void(input::KeyCode)> capture) {
    _keyCapture = std::move(capture);
}

void Game::stopCapturingKeys() {
    _keyCapture = {};
}

bool Game::isChangeCharacterKey(const input::KeyEvent &key) const {
    return !key.repeat && isInputEventKey(InputEvents::changeCharacter, key.code);
}

std::string Game::tooltipText(int strRef, int inputEvent) const {
    auto &strings = _services.resource.strings;
    std::string text {strings.getText(strRef)};
    const auto event = _inputEvents.find(inputEvent);
    if (event == _inputEvents.end()) {
        return text;
    }
    if (const auto button = controllerButtonName(inputEvent, false)) {
        return text + " : " + *button;
    }
    const int keyRow {event->second.key - kFirstKeyboardKey};
    if (keyRow < 0 || keyRow >= static_cast<int>(_keyNameStrRefs.size())) {
        return text;
    }
    return text + " : " + nameOfKeyRow(static_cast<size_t>(keyRow));
}

// Text between "<" and ">" names a token; "<<" and "{{" stand for "<" and
// "{". Text between "{" and "}" is dropped, as is text that a StartAction or
// StartCheck token hides; token values are kept either way. A string with no
// token or note is returned as it is.
std::string Game::parseTokens(const std::string &text, const std::map<int, std::string> &customTokens,
                              std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                              bool &hidden) const {
    hidden = false;
    if (text.find_first_of("<{") == std::string::npos) {
        return text;
    }
    std::string result;
    size_t start = 0;
    size_t i = 0;
    const auto appendLiteral = [&](size_t end) {
        if (!hidden) {
            result.append(text, start, end - start);
        }
    };
    while (i < text.size()) {
        const char c = text[i];
        if (c != '<' && c != '{') {
            ++i;
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == c) {
            appendLiteral(i + 1);
            i += 2;
            start = i;
            continue;
        }
        appendLiteral(i);
        const size_t close = text.find(c == '<' ? '>' : '}', i + 1);
        if (c == '<') {
            if (close == std::string::npos) {
                result += kUnrecognizedToken;
            } else {
                result += getTokenValue(text.substr(i + 1, close - i - 1), customTokens, subject, hideActions,
                                        hidden);
            }
        }
        i = close == std::string::npos ? text.size() : close + 1;
        start = i;
    }
    appendLiteral(text.size());
    return result;
}

std::string Game::getTokenValue(const std::string &name, const std::map<int, std::string> &customTokens,
                                std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                                bool &hidden) const {
    static constexpr char kCustomTokenPrefix[] = "CUSTOM";
    static constexpr size_t kCustomTokenPrefixLength = 6;
    if (name.size() > kCustomTokenPrefixLength && name.compare(0, kCustomTokenPrefixLength, kCustomTokenPrefix) == 0) {
        uint32_t token = 0;
        for (size_t i = kCustomTokenPrefixLength; i < name.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(name[i]))) {
                return kUnrecognizedToken;
            }
            token = token * 10 + static_cast<uint32_t>(name[i] - '0');
        }
        auto it = customTokens.find(static_cast<int>(token));
        return it != customTokens.end() ? it->second : kUnrecognizedToken;
    }

    const auto found = _stringTokens.find(name);
    if (found == _stringTokens.end()) {
        return kUnrecognizedToken;
    }
    const auto &token = found->second;
    auto &strings = _services.resource.strings;
    const auto strRef = [&](int index) { return token.strRefs[index]; };
    const int defaultValue = token.defaultStrRef;
    // Interface text is itself parsed, on the same hiding state.
    const auto guiText = [&](int textStrRef) {
        return parseTokens(strings.getText(textStrRef), customTokens, subject, hideActions, hidden);
    };
    const auto action = static_cast<StringTokenAction>(token.action);
    // TSL also asks for a subject before naming the player.
    const bool needsSubject = (action >= StringTokenAction::FullName && action <= StringTokenAction::AlignmentLower) ||
                              action == StringTokenAction::GoodEvil ||
                              (isTSL() && action == StringTokenAction::PlayerName);
    std::string value;
    if (needsSubject && !subject) {
        value = guiText(defaultValue);
    } else {
        const std::string pcName = _party.playerCharacterName();
        const size_t space = pcName.find(' ');
        switch (action) {
        case StringTokenAction::Deity:
            value = guiText(strRef(0));
            break;
        case StringTokenAction::GenderForm:
            // Only a female creature takes the second form.
            value = guiText(strRef(subject && subject->get().gender() == Gender::Female ? 1 : 0));
            break;
        case StringTokenAction::FullName:
            // TSL names the player character; K1 names the subject.
            value = isTSL() ? pcName : subject->get().name();
            break;
        case StringTokenAction::PlayerName:
            value = pcName;
            break;
        case StringTokenAction::FirstName:
            value = !isTSL() ? subject->get().firstName() : space == std::string::npos ? pcName
                                                                                       : pcName.substr(0, space);
            break;
        case StringTokenAction::LastName:
            if (!isTSL()) {
                value = subject->get().lastName();
            } else {
                // A name without a second word is its own last name.
                const std::string last = space == std::string::npos ? std::string() : pcName.substr(space + 1);
                value = last.empty() ? pcName : last;
            }
            break;
        case StringTokenAction::Race:
        case StringTokenAction::RaceLower: {
            const Race &race = subject->get().race();
            value = strings.getText(action == StringTokenAction::Race ? race.converName : race.converNameLower);
            break;
        }
        case StringTokenAction::Subrace:
            // A creature without subrace text reads its race's name.
            value = strings.getText(subject->get().race().name);
            break;
        case StringTokenAction::Class:
        case StringTokenAction::ClassLower:
        case StringTokenAction::Level: {
            // The first class is the one named; a creature without one has none to name.
            const auto &classLevels = subject->get().attributes().classLevels();
            if (classLevels.empty()) {
                break;
            }
            const auto &[firstClass, firstClassLevel] = classLevels.front();
            if (action == StringTokenAction::Level) {
                value = std::to_string(firstClassLevel);
            } else if (action == StringTokenAction::Class) {
                value = firstClass->name();
            } else {
                value = strings.getText(firstClass->lowerNameStrRef());
            }
            break;
        }
        case StringTokenAction::Alignment:
        case StringTokenAction::AlignmentLower:
            value = strings.getText(0);
            break;
        case StringTokenAction::GoodEvil: {
            // The good-evil forms: the evil one, the neutral one and the good one.
            const Alignment alignment = subject->get().alignment();
            value = guiText(strRef(alignment == Alignment::DarkSide  ? 2
                                   : alignment == Alignment::Neutral ? 1
                                                                     : 0));
            break;
        }
        case StringTokenAction::GameYear: {
            const uint32_t year = worldTimeYear();
            value = std::to_string(year > kCalendarLastYear ? kCalendarYearPastLast : year);
            break;
        }
        case StringTokenAction::GameTime:
            // A 12-hour clock: midnight and noon read 12.
            value = std::to_string((worldTimeHour() + kHoursInDay / 2 - 1) % (kHoursInDay / 2) + 1);
            break;
        case StringTokenAction::GameMonth:
            value = std::to_string(worldTimeMonth());
            break;
        case StringTokenAction::PartOfDay: {
            // The hours before dawn and after dusk take the first form; the
            // hours from dawn to dusk split evenly into the other three.
            const auto &info = _module->info();
            const int hour = static_cast<int>(worldTimeHour());
            int part = 0;
            if (hour >= info.dawnHour && hour <= info.duskHour) {
                part = 3 * (hour - info.dawnHour) / (info.duskHour - info.dawnHour + 1) + 1;
            }
            value = guiText(strRef(part));
            break;
        }
        case StringTokenAction::StartAction:
        case StringTokenAction::StartCheck:
            hidden = hideActions;
            break;
        case StringTokenAction::StartHighlight:
            break;
        case StringTokenAction::EndStart:
            hidden = false;
            break;
        case StringTokenAction::Button:
            value = textButtonName(defaultValue).value_or(std::string(1, static_cast<char>(defaultValue)));
            break;
        case StringTokenAction::KeyName: {
            // The name of the key bound to the input event the default names;
            // a two-key event names its alternate key when strref1 is 2 or
            // more. Without an event or a key it reads string 0. A keyboard
            // key is named as keyName has it, and while a controller is in use
            // its button for the event comes first.
            value = strings.getText(0);
            const auto event = _inputEvents.find(defaultValue);
            if (event == _inputEvents.end()) {
                break;
            }
            const auto &eventKeys = event->second;
            const bool alternate = eventKeys.alternateKey && strRef(0) >= 2;
            if (const auto button = controllerButtonName(defaultValue, alternate)) {
                value = *button;
                break;
            }
            const int key = alternate ? *eventKeys.alternateKey : eventKeys.key;
            if (key == 0) {
                break;
            }
            value = keyName(key);
            break;
        }
        case StringTokenAction::MouseButton: {
            // A default outside the four texts reads string 0.
            const bool reversed = _options.game.mouse.reverseButtons;
            const auto &mouseButtons = isTSL() ? (reversed ? kReversedMouseButtonStrRefsTSL : kMouseButtonStrRefsTSL)
                                               : (reversed ? kReversedMouseButtonStrRefsK1 : kMouseButtonStrRefsK1);
            const bool known = defaultValue >= 0 && defaultValue < static_cast<int>(mouseButtons.size());
            value = strings.getText(known ? mouseButtons[defaultValue] : 0);
            break;
        }
        case StringTokenAction::Bounty:
            // Only TSL has the bounty token.
            value = isTSL() ? std::to_string(getGlobalNumber(kBountyGlobal) * kBountyCreditsPerPoint)
                            : kUnrecognizedToken;
            break;
        default:
            value = kUnrecognizedToken;
            break;
        }
    }
    // TSL trims the spaces from both ends of a token's value; KotOR keeps it
    // as it is.
    if (isTSL()) {
        value.erase(0, value.find_first_not_of(' '));
        value.erase(value.find_last_not_of(' ') + 1);
    }
    return value;
}

std::string Game::substituteCustomTokens(std::string str) const {
    bool hidden = false;
    const auto leader = _party.getLeader();
    return parseTokens(str, _customTokens, Creature::asCreature(leader), false, hidden);
}

std::string Game::substituteDialogTokens(std::string str) const {
    bool hidden = false;
    const auto player = _party.player();
    return parseTokens(str, _customTokens, Creature::asCreature(player), false, hidden);
}

std::string Game::getInterfaceText(int strRef) const {
    return substituteCustomTokens(_services.resource.strings.getText(strRef));
}

std::string Game::getInterfaceText(int strRef, const std::map<int, std::string> &tokens) {
    for (const auto &[token, value] : tokens) {
        setCustomToken(token, value);
    }
    return getInterfaceText(strRef);
}

std::string Game::getFeedbackText(int strRef) const {
    bool hidden = false;
    return parseTokens(_services.resource.strings.getText(strRef), _customTokens, std::nullopt, false, hidden);
}

std::string Game::getFeedbackText(int strRef, const std::map<int, std::string> &tokens) {
    for (const auto &[token, value] : tokens) {
        setCustomToken(token, value);
    }
    return getFeedbackText(strRef);
}

std::string Game::substituteLogTokens(std::string str) const {
    bool hidden = false;
    const auto leader = _party.getLeader();
    return parseTokens(str, _customTokens, Creature::asCreature(leader), true, hidden);
}

std::string Game::substituteLogTokens(std::string str, const Creature &subject) const {
    bool hidden = false;
    return parseTokens(str, _customTokens, subject, true, hidden);
}

void Game::setGlobalBoolean(const std::string &name, bool value) {
    _globalBooleans[name] = value;
}

void Game::setGlobalNumber(const std::string &name, int value) {
    // SetGlobalNumber stores the low byte in its signed-char table.
    _globalNumbers[name] = resource::GVT::numberFromByte(static_cast<uint8_t>(value));
}

std::vector<SavedGame> Game::savedGames() const {
    return discoverSavedGames(_path);
}

void Game::setGlobalString(const std::string &name, const std::string &value) {
    _globalStrings[name] = value;
}

void Game::setGlobalLocation(const std::string &name, const std::shared_ptr<Location> &location) {
    _globalLocations[name] = location;
}

// Combat mode is the leader's, in the area it stands in. Outside a module (the
// main menu, character generation) nobody is in combat mode.
void Game::syncPartyCombatMode() {
    auto leader = _party.getLeader();
    std::shared_ptr<Area> area;
    if (_module) {
        area = _module->area();
    }
    _partyCombatLeader = RuntimeObjectRef<Creature>(leader);
    _partyCombatArea = RuntimeObjectRef<Area>(area);
    _partyCombatMode = leader && area && area->isObjectResident(*leader) && leader->partyCombatMode();
    if (!_partyCombatMode) {
        _attackMashTime = 0.0f;
    }
}

void Game::setRelativeMouseMode(bool relative) {
    _relativeMouseMode = relative;
}

// In play, and while a conversation waits for its first line, the cursor is
// also held while the mouse turns the camera, unless a popup takes the input. A
// turret holds it for aiming, and a TSL swoop race for steering, whenever it is
// on screen, a conversation over it having freed it or not; a popup over it
// frees it until the popup closes.
bool Game::relativeMouseMode() const {
    const bool popup = topShownPopup() != nullptr;
    if (_screen == Screen::Turret || (_screen == Screen::SwoopRace && isTSL())) {
        return !popup;
    }
    return (_relativeMouseMode && !popup) || isMouseLooking();
}

// The status summary, as a modal panel, ends a mouse look while it shows.
bool Game::isMouseLooking() const {
    const bool inPlay {_screen == Screen::InGame || conversationWaitsToSpeak()};
    if (!inPlay || _cameraType != CameraType::ThirdPerson || topShownPopup() ||
        (_hud && _hud->isStatusSummaryShown())) {
        return false;
    }
    // Without a module there is no world camera to turn.
    const auto *camera = getActiveCamera();
    return camera && camera->isMouseLookMode();
}

bool Game::isPointerOnHUD(int x, int y) const {
    return _hud && getScreenGUI() == _hud.get() && _hud->holdsPointer(x, y);
}

TargetMenuPart Game::targetMenuPartAt(int x, int y) const {
    return _hud && getScreenGUI() == _hud.get() ? _hud->targetMenuPartAt(x, y) : TargetMenuPart::None;
}

void Game::updateMouseLookPointer() {
    const bool looking = isMouseLooking();
    if (looking && !_mouseLookPointer) {
        _mouseLookPointer = _pointer->position();
    } else if (!looking && _mouseLookPointer) {
        const glm::ivec2 position = *_mouseLookPointer;
        _mouseLookPointer.reset();
        movePointerTo(position);
        // A pointer that a controller has hidden goes back unseen, and is on
        // nothing that it was on before the look.
        if (isPointerIdle()) {
            if (!_leftButtonHeld) {
                tellPointerAt(kPointerAway);
            }
            return;
        }
        handle(input::Event::newMouseMotion(input::MouseMotionEvent {position.x, position.y, 0.0f, 0.0f}));
    }
}

void Game::movePointerTo(glm::ivec2 position) {
    if (_idlePointer) {
        _idlePointer = position;
        _creptPointer.reset();
    }
    _pointer->setPosition(position);
    _pointerWarp = position;
}

// A mouse look the opening ends gives its own return spot to the screen or
// panel, so its return does not take the pointer off where it was put.
glm::ivec2 Game::movePointerForOpening(glm::ivec2 position) {
    const glm::ivec2 back = _mouseLookPointer.value_or(pointerPosition());
    _mouseLookPointer.reset();
    movePointerTo(position);
    return back;
}

void Game::readyLoadingPicture(const std::string &moduleName) {
    _loadScreenImage = _loadScreen ? _loadScreen->moduleImage(moduleName) : "";
    _loadScreenProgress = 0;
    _loadScreenSaving = false;
    _loadScreenHintTimed = _services.system.clock.micros();
}

void Game::showLoadingPicture(const std::string &moduleName) {
    readyLoadingPicture(moduleName);
    _loadPictureUp = true;
    presentLoadFrame();
}

void Game::setLoadScreenHint(int strRef) {
    _loadScreenHint = strRef != 0 ? getInterfaceText(strRef) : std::string();
}

void Game::showNextLoadScreenHint(const std::string &moduleName, bool story) {
    setLoadScreenHint(textForDevice(story ? _loadScreenHints.nextStoryHint(moduleName) : _loadScreenHints.nextGameplayHint(namesControllerButtons())));
}

// The hint changes at the load's steps below these: KotOR's and TSL's.
static constexpr int kK1HintChangeProgressLimit = 80;
static constexpr int kTSLHintChangeProgressLimit = 95;
static constexpr uint64_t kHintChangeMicroseconds = 10'000'000;

void Game::showLoadProgress(const std::string &moduleName, int progress) {
    // Only a hint shown is timed. TSL takes the next story hint of the module
    // still loaded, which on a transition is the one being left; KotOR's one
    // story turn takes no module.
    const int limit = isTSL() ? kTSLHintChangeProgressLimit : kK1HintChangeProgressLimit;
    if (progress < limit && !_loadScreenHint.empty()) {
        const uint64_t now = _services.system.clock.micros();
        _loadScreenHintElapsed += now - _loadScreenHintTimed;
        _loadScreenHintTimed = now;
        if (_loadScreenHintElapsed >= kHintChangeMicroseconds) {
            _loadScreenHintElapsed = 0;
            const bool leaving = isTSL() && _load && !_load->sourceName.empty();
            showNextLoadScreenHint(leaving ? _load->sourceName : moduleName, true);
        }
    }
    _loadScreenProgress = progress;
}

void Game::beginLoadingScreen(const std::string &moduleName, bool music) {
    // The picture is up before the work starts, and before the loading music
    // is decoded.
    if (!_loadPictureUp) {
        showLoadingPicture(moduleName);
    }
    changeScreen(Screen::Loading);
    applySoundMode();
    render();
    if (music) {
        startLoadMusic();
    }
}

// As the screen closes its hint goes into the dialog messages, and its
// picture goes, so a later load without one of its own shows none.
void Game::clearLoadingScreen() {
    if (!_loadScreenHint.empty()) {
        _messageLog.addDialog(std::string(), _loadScreenHint);
    }
    if (_loadScreen) {
        _loadScreen->clearImage();
    }
}

// KotOR's loading screen takes its music with it; TSL's plays on until the
// area's sounds start. The transition list is cleared at the load's end.
void Game::endLoadingScreen() {
    clearLoadingScreen();
    if (!isTSL()) {
        stopLoadMusic();
    }
    // Player input returns once a load is done.
    _playerInputBlocked = false;
}

void Game::withLoadingScreen(const std::string &moduleName, bool music, const std::function<void()> &block) {
    struct LoadPictureGuard {
        bool &value;
        ~LoadPictureGuard() { value = false; }
    } loadPictureGuard {_loadPictureUp};
    beginLoadingScreen(moduleName, music);
    block();
    endLoadingScreen();
}

/**
 * Terminal destination for a load that failed after the commit boundary.
 *
 * openMainMenu retires whatever was half-built and drops the candidate mounts
 * with it, so nothing of either session survives.
 */
void Game::retireToMainMenu() {
    openMainMenu();
}

// Above this completed-game mark, the main menu shows the party leader whoever it is.
static constexpr int kMenuLeaderGameCompleted = 2;

MenuPresentation Game::sessionMenuPresentation() const {
    MenuPresentation result;
    result.selector = MenuPresentation::validateSelector(getGlobalNumber("GBL_MAIN_SITH_LORD"));
    auto leader = _party.getLeader();
    if (leader && (leader->isPlayerCreated() || _options.game.gameCompleted > kMenuLeaderGameCompleted)) {
        result.leader = leader->presentation();
    } else {
        result.leader = _options.game.menuPresentation.leader;
    }
    return result;
}

void Game::openMainMenu() {
    // Only a committed playable session may replace the durable menu snapshot.
    // Cold startup and recovery from a partial load must not erase it.
    if (isTSL() && _runtimeSessionPlayable) {
        // Leaving a game keeps the completion record its scripts left, for
        // the games after it; an older game's lower record does not replace it.
        const int completed = getGlobalNumber(kGameCompleteGlobal);
        if (completed > _options.game.gameCompleted) {
            _options.game.gameCompleted = completed;
            saveGameCompleted(_options.game.configurationPath, completed);
        }
        _options.game.menuPresentation = sessionMenuPresentation();
        _options.game.menuPresentation.save(_options.game.configurationPath);
    }
    resetGame();
    // The main menu is the game's home screen: failing to load it is an error
    // of its own, not a screen left blank.
    if (!_mainMenu) {
        auto mainMenu = std::make_unique<MainMenu>(*this, _services);
        mainMenu->init();
        _mainMenu = std::move(mainMenu);
    }
    if (!_saveLoad) {
        _saveLoad = tryLoadGUI<SaveLoad>();
    }
    playMusic(_mainMenu->musicResRef());
    changeScreen(Screen::MainMenu);
    _mainMenu->open();
}

void Game::openMainMenuOptions() {
    if (!_mainMenuOptions) {
        _mainMenuOptions = std::make_unique<OptionsMenu>(*this, _services, false);
        _mainMenuOptions->init();
    }
    // The page takes its focus before the screen shows it, as the in-game
    // menu's does, so the option under the pointer is entered once.
    _mainMenuOptions->focusFrontPage();
    changeScreen(Screen::Options);
}

// The main menu's music plays on under its options.
void Game::closeMainMenuOptions() {
    changeScreen(Screen::MainMenu);
}

static constexpr int kPauseTutorial = 6;

void Game::pressPauseKey() {
    // Pausing asks for the pause tutorial; the sound plays unless it opens.
    const bool paused = togglePlayerPause();
    if (paused && requestTutorialWindow(kPauseTutorial)) {
        return;
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getActionAccepted());
}

void Game::pressPauseButton() {
    // The HUD toggle asks for the pause tutorial whichever way it turns play.
    togglePlayerPause();
    requestTutorialWindow(kPauseTutorial);
}

static constexpr int kSoloModeOnStrRef = 37889;
static constexpr int kSoloModeForStealthStrRef = 37890;
static constexpr int kSoloModeOffStrRef = 37891;
static constexpr int kSoloModeOffStealthedStrRef = 37892;
static constexpr char kSoloModeScript[] = "k_sup_solo";

void Game::requestStealth() {
    auto leader = _party.getLeader();
    if (!leader || !leader->isStealthCapable()) {
        return;
    }
    // A leader in a fight is refused stealth, so the companions are not sent
    // away for it.
    if (_party.isSoloMode() || _party.getSize() == 1 || leader->isInCombat()) {
        leader->useSkill(SkillType::Stealth, leader);
    } else {
        showSoloModeQuery(true);
    }
}

// The open query closes by itself, without restoring the pause, once a
// conversation or a transition starts or the leader goes down.
void Game::updateSoloModeQuery() {
    if (!_soloModeQueryOpen) {
        return;
    }
    if (!_confirmPopup || !_confirmPopup->isVisible()) {
        _soloModeQueryOpen = false;
        return;
    }
    // The query is up only in play.
    auto leader = _party.getLeader();
    if (_dialogUnderWay || _module->area()->transitionPending() ||
        (leader && (leader->isDead() || (_party.isMember(*leader) && leader->currentHitPoints() <= 0)))) {
        _soloModeQueryOpen = false;
        _confirmPopup->hide();
    }
}

// The query pauses play while it is up, unless play was already paused.
void Game::showSoloModeQuery(bool forStealth) {
    auto leader = _party.getLeader();
    if (_dialogUnderWay || _module->area()->transitionPending() || !leader || leader->isDead() ||
        leader->currentHitPoints() <= 0 || _party.getSize() <= 1) {
        _services.game.guiSounds.play(_services.game.guiSounds.getActionUnavailable());
        return;
    }
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return;
    }
    int strRef = kSoloModeOnStrRef;
    if (forStealth) {
        strRef = kSoloModeForStealthStrRef;
    } else if (_party.isSoloMode()) {
        strRef = leader->isStealthed() ? kSoloModeOffStealthedStrRef : kSoloModeOffStrRef;
    }
    // The query takes the release of a key held as it opens.
    stopMovement();
    const bool pausedBefore = isPausedAtFrameEnd();
    if (!pausedBefore) {
        setPaused(true);
    }
    auto restorePause = [this, pausedBefore]() {
        _soloModeQueryOpen = false;
        if (!pausedBefore) {
            setPaused(false);
        }
    };
    putMessagePopupOnTop();
    _confirmPopup->showConfirm(
        _services.resource.strings.getText(strRef),
        [this, forStealth, restorePause]() {
            _soloModeQueryOpen = false;
            _party.setSoloMode(!_party.isSoloMode());
            _scriptRunner->run(kSoloModeScript, script::kObjectInvalid);
            if (forStealth) {
                if (auto leader = _party.getLeader()) {
                    leader->useSkill(SkillType::Stealth, leader);
                }
            }
            restorePause();
        },
        restorePause);
    // The query has the keys, as a message box does, and gives them back
    // when it closes; it also takes play's HUD down while it is up.
    _hudPanelShown = false;
    _soloModeQueryOpen = true;
}

// The party-killed autopause comes at most once in this many seconds.
static constexpr float kPartyKilledAutoPauseInterval = 2.0f;
// After a door is opened, unlocked or bashed, the pause for an enemy sighted
// within this many seconds is deferred by the second constant.
static constexpr float kAutoPauseDelayWindow = 5.0f;
static constexpr float kDeferredAutoPauseDelay = 1.0f;

void Game::requestAutoPause(AutoPauseReason reason) {
    const auto &options = _options.game.autoPause;
    bool enabled = false;
    switch (reason) {
    case AutoPauseReason::EnemySighted:
        enabled = options.enemySighted;
        break;
    case AutoPauseReason::EndOfCombatRound:
        enabled = options.endOfCombatRound;
        break;
    case AutoPauseReason::ActionMenu:
        enabled = options.actionMenu;
        break;
    case AutoPauseReason::PartyKilled:
        enabled = options.partyKilled;
        break;
    case AutoPauseReason::MineSighted:
        enabled = options.mineSighted;
        break;
    case AutoPauseReason::NewTargetSelected:
        enabled = options.newTargetSelected;
        break;
    }
    if (!enabled) {
        return;
    }
    autoPause(reason);
}

void Game::autoPause(AutoPauseReason reason) {
    // Autopause never stacks on an existing pause.
    if (_autoPaused || isPausedAtFrameEnd()) {
        return;
    }
    // Within the delay window a sighted enemy's pause is deferred, even one
    // asked for during a conversation.
    if (reason == AutoPauseReason::EnemySighted && _autoPauseDelayWindow > 0.0f) {
        _deferredAutoPauseDelay = kDeferredAutoPauseDelay;
        _autoPauseDelayWindow = 0.0f;
        return;
    }
    // Autopause applies only over live play, and never while a conversation
    // is under way.
    if (_screen != Screen::InGame || _dialogUnderWay) {
        return;
    }
    if (reason == AutoPauseReason::PartyKilled) {
        if (_partyKilledAutoPauseDelay > 0.0f) {
            return;
        }
        _partyKilledAutoPauseDelay = kPartyKilledAutoPauseInterval;
    }
    static const std::map<AutoPauseReason, PauseReason> kPauseReasons {
        {AutoPauseReason::EnemySighted, PauseReason::EnemySighted},
        {AutoPauseReason::EndOfCombatRound, PauseReason::EndOfCombatRound},
        {AutoPauseReason::ActionMenu, PauseReason::ActionMenu},
        {AutoPauseReason::PartyKilled, PauseReason::PartyKilled},
        {AutoPauseReason::MineSighted, PauseReason::MineSighted},
        {AutoPauseReason::NewTargetSelected, PauseReason::NewTargetSelected}};
    setPaused(true, kPauseReasons.at(reason), true);
}

void Game::setPaused(bool paused, PauseReason reason, bool autoPause) {
    // A transition under way has unpaused play and keeps it so.
    if (_module && _module->area() && _module->area()->transitionPending()) {
        return;
    }
    if (_pauseRequest) {
        if (paused == _paused) {
            _pauseRequest.reset();
        }
        return;
    }
    if (paused != _paused) {
        _pauseRequest = PauseRequest {paused, reason, autoPause};
    }
}

void Game::setPausedNow(bool paused) {
    _pauseRequest.reset();
    _paused = paused;
    if (!paused) {
        _autoPaused = false;
    }
}

void Game::applyPauseRequest() {
    if (!_pauseRequest) {
        return;
    }
    const PauseRequest request {*_pauseRequest};
    _pauseRequest.reset();
    _paused = request.paused;
    if (request.paused) {
        _pauseReason = request.reason;
        _autoPaused = request.autoPause;
    } else {
        _autoPaused = false;
    }
}

void Game::delayNextEnemyAutoPause() {
    if (_deferredAutoPauseDelay <= 0.0f) {
        _autoPauseDelayWindow = kAutoPauseDelayWindow;
    }
}

// A deferred autopause is dropped when the leader is in combat mode once it
// is due.
void Game::updateDeferredAutoPause(float dt) {
    if (_deferredAutoPauseDelay > 0.0f) {
        _deferredAutoPauseDelay -= dt;
        if (_deferredAutoPauseDelay <= 0.0f && !_partyCombatMode) {
            autoPause(AutoPauseReason::EnemySighted);
        }
    } else if (_autoPauseDelayWindow > 0.0f) {
        _autoPauseDelayWindow -= dt;
    }
}

void Game::setAutoPauseOptions(const AutoPauseOptions &options) {
    _options.game.autoPause = options;
}

void Game::setFeedbackOptions(const FeedbackOptions &options) {
    const bool smallFontsTurned = options.smallFonts != _options.game.feedback.smallFonts;
    _options.game.feedback = options;
    if (smallFontsTurned) {
        _services.gui.guis.setSmallFonts(options.smallFonts);
    }
    _services.gui.guis.tooltip().setEnabled(options.tooltips);
}

// The tooltips' panel. KotOR has one for each screen height, scaled by the
// screen's height over three quarters of the width the panel was made for.
// TSL has one for all, scaled from 800x600 keeping its shape.
void Game::loadTooltipPanel() {
    const int width = _options.graphics.width;
    const int height = _options.graphics.height;
    _tooltipPanelScreenSize = glm::ivec2(width, height);
    const auto load = [this](const std::string &resRef) {
        return _services.gui.guis.get(resRef, [](gui::IGUI &gui) {
            gui.setScaling(gui::IGUI::ScalingMode::PositionRelativeToCenter);
        });
    };
    std::string resRef {"tooltip8X6_p"};
    std::shared_ptr<gui::IGUI> panel;
    int layoutWidth {800};
    int layoutHeight {600};
    if (isTSL()) {
        panel = load(resRef);
    } else {
        struct Panel {
            int minHeight;
            const char *resRef;
            int madeWidth;
        };
        static constexpr std::array<Panel, 5> kPanels {{{1200, "tooltip16X12", 1600},
                                                        {1024, "tooltip12x10", 1280},
                                                        {960, "tooltip12X9", 1280},
                                                        {768, "tooltip10X8", 1024},
                                                        {0, "tooltip8X6", 800}}};
        auto candidate = std::find_if(kPanels.begin(), kPanels.end(), [height](const Panel &entry) {
            return height >= entry.minHeight;
        });
        if (candidate == kPanels.end()) {
            candidate = std::prev(kPanels.end());
        }
        // A panel the install lacks gives way to the next smaller one:
        // tooltip12x10 comes in the PC patch's patch.erf, and without it
        // those heights take tooltip12X9, made for the same width.
        for (; candidate != kPanels.end() && !panel; ++candidate) {
            resRef = candidate->resRef;
            panel = load(resRef);
            // The width keeps the screen's shape, so the height alone sets
            // the scale.
            layoutHeight = candidate->madeWidth * 3 / 4;
            layoutWidth = height > 0
                              ? static_cast<int>(std::lround(static_cast<float>(width) * static_cast<float>(layoutHeight) / static_cast<float>(height)))
                              : candidate->madeWidth;
        }
    }
    // Without its panel the game runs without tooltips.
    if (!panel) {
        warn("Game: tooltip panel not found: " + resRef);
        return;
    }
    panel->setResolution(layoutWidth, layoutHeight);
    panel->refreshLayout();
    _services.gui.guis.tooltip().setPanel(std::move(panel));
}

void Game::setTooltipInstantMode(bool instant) {
    _tooltipsInstant = instant;
    _services.gui.guis.tooltip().setDelay(instant ? 0.0f : gui::Tooltip::kDefaultDelay);
    if (_hud) {
        _hud->showTooltipMessage(instant);
    }
}

void Game::saveAutoPauseOptions() const {
    _options.game.autoPause.save(_options.game.configurationPath);
}

void Game::saveFeedbackOptions() const {
    _options.game.feedback.save(_options.game.configurationPath);
}

void Game::saveDifficultyLevel() const {
    reone::game::saveDifficultyLevel(_options.game.configurationPath, _options.game.clientDifficulty);
}

void Game::saveMouseOptions() const {
    _options.game.mouse.save(_options.game.configurationPath);
}

void Game::saveGameplayOptions() const {
    _options.game.gameplay.save(_options.game.configurationPath);
}

void Game::saveSoundOptions() const {
    reone::game::saveSoundOptions(_options.game.configurationPath, _options.audio);
}

void Game::saveGraphicsOptions() const {
    reone::game::saveGraphicsOptions(_options.game.configurationPath, _options.graphics);
    saveDisplayOptions(_options.game.configurationPath, _options.game.brightness,
                       isTSL() ? std::optional<bool>(_options.game.forceSpeed) : std::nullopt);
}

// The module whose planet songs stay locked when it loads.
static constexpr char kLockedSongsModule[] = "950cor";

// Every module the sequel loads but 950COR opens the music list's songs of
// its planet, the leading digit of its name.
void Game::unlockModuleSongs(const std::string &moduleName) {
    if (!isTSL() || moduleName.empty() || boost::iequals(moduleName, kLockedSongsModule) ||
        !std::isdigit(static_cast<unsigned char>(moduleName.front()))) {
        return;
    }
    unlockPlanetSongs(1 << (moduleName.front() - '0'));
}

void Game::unlockPlanetSongs(int songs) {
    if ((_options.game.unlockedPlanetSongs | songs) == _options.game.unlockedPlanetSongs) {
        return;
    }
    _options.game.unlockedPlanetSongs |= songs;
    saveUnlockedPlanetSongs(_options.game.configurationPath, _options.game.unlockedPlanetSongs);
}

// The configuration is written the first time a movie is seen.
void Game::markMovieShown(const std::string &name) {
    if (_options.game.moviesShown.insert(boost::to_lower_copy(name)).second) {
        saveMoviesShown(_options.game.configurationPath, _options.game.moviesShown);
    }
}

// Tutorial windows

static constexpr int kTutorialNextStrRef = 38623;
static constexpr int kTutorialCloseStrRef = 1580;
static constexpr int kK1LastTutorial = 42;
// Tutorial windows are numbered from 0 to 255.
static constexpr int kLastTutorial = 255;
static constexpr int kCombatFeatTutorial = 0;
static constexpr int kGrenadeTutorial = 1;
static constexpr int kSetMineTutorial = 2;
static constexpr int kFriendlyPowerTutorial = 3;
static constexpr int kHostilePowerTutorial = 4;
static constexpr int kClearOneActionTutorial = 32;
static constexpr int kBashTutorial = 33;
static constexpr int kAttackTutorial = 34;
static constexpr int kAttackMashTutorial = 35;
static constexpr int kMenuCastRefusedStrRef = 1434;

std::optional<int> Game::tutorialMessage(int id, int page) const {
    const auto &tutorial = _tutorials[id];
    const auto &messages = namesControllerButtons() ? tutorial.controllerMessages : tutorial.messages;
    if (page < 0 || page >= static_cast<int>(messages.size()) || !messages[page]) {
        return std::nullopt;
    }
    return textForDevice(*messages[page]);
}

// A tutorial window exists when its row has a first page.
bool Game::isTutorialWindowValid(int id) const {
    if (id < 0 || id > kLastTutorial || id >= static_cast<int>(_tutorials.size())) {
        return false;
    }
    return tutorialMessage(id, 0).has_value();
}

bool Game::requestTutorialWindow(int id, uint32_t actor, uint32_t subject, uint32_t param) {
    if (!tutorialWindowsEnabled() || id < 0 || id > kLastTutorial) {
        return false;
    }
    if (!isTSL() && id > kK1LastTutorial) {
        return false;
    }
    if (_party.isTutorialShown(id) || _dialogUnderWay || !isTutorialWindowValid(id)) {
        return false;
    }
    // One slot: a later request before the next frame replaces this one,
    // and what the one replaced held back goes ahead without it.
    if (_tutorialPending && _tutorialPending->onClosed) {
        _tutorialsReplaced.push_back(std::move(_tutorialPending->onClosed));
    }
    _tutorialPending = TutorialRequest {id, actor, subject, param};
    return true;
}

void Game::cancelTutorialRequest(int id) {
    if (_tutorialPending && _tutorialPending->id == id) {
        _tutorialPending.reset();
    }
}

bool Game::requestTutorialWindow(int id, std::function<void()> onClosed) {
    if (!requestTutorialWindow(id)) {
        return false;
    }
    _tutorialPending->onClosed = std::move(onClosed);
    return true;
}

void Game::commitTutorialWindow() {
    auto replaced = std::move(_tutorialsReplaced);
    _tutorialsReplaced.clear();
    for (const auto &onClosed : replaced) {
        onClosed();
    }
    if (!_tutorialPending) {
        return;
    }
    const auto request = *_tutorialPending;
    _tutorialPending.reset();
    if (!tutorialWindowsEnabled() || _party.isTutorialShown(request.id)) {
        // What the window held back goes ahead without it.
        if (request.onClosed) {
            request.onClosed();
        }
        return;
    }
    _party.setTutorialShown(request.id);
    // A window already open takes the new text; the game stays as it was paused.
    if (!_tutorial) {
        _tutorialPausedGame = !isPausedAtFrameEnd();
        if (_tutorialPausedGame) {
            setPaused(true);
        }
    }
    _tutorial = request;
    _tutorialPage = 0;
    // A window that cannot be shown gives its action back at once.
    if (!showTutorialPage()) {
        finishTutorialWindow(true);
    }
}

bool Game::showTutorialPage() {
    const auto &tutorial = _tutorials[_tutorial->id];
    auto message = tutorialMessage(_tutorial->id, _tutorialPage);
    if (!message) {
        return false;
    }
    const bool hasNext = tutorialMessage(_tutorial->id, _tutorialPage + 1).has_value();

    std::string icon;
    const auto &iconResRef = tutorial.icon;
    if (!iconResRef.empty()) {
        // TSL leaves out controller button glyphs.
        static const std::array<const char *, 14> controllerGlyphs {
            "WHITEBUTTON", "STARTBUTTON", "XBUTTON", "YBUTTON", "Abutton", "Backbutton", "Bbutton",
            "Blbutton", "Whbutton", "Xbutton", "Ybutton", "uibut_Start", "uibut_X", "uibut_Y"};
        const bool glyph = isTSL() && std::any_of(controllerGlyphs.begin(), controllerGlyphs.end(), [&](const char *name) {
                               return boost::iequals(iconResRef, name);
                           });
        if (!glyph) {
            icon = boost::to_lower_copy(iconResRef);
        }
    }

    if (!_tutorialPopup) {
        _tutorialPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_tutorialPopup) {
        return false;
    }
    if (_tutorialPopup->isVisible()) {
        // A window open takes the new tutorial in place: its first page, and
        // its icon only when it has one, the old icon staying otherwise.
        if (!icon.empty()) {
            _tutorialPopup->setIcon(icon);
        }
        _tutorialPopup->setMessage(getInterfaceText(*message));
    } else {
        // The popup takes all input, so the steering and mouse-look held when
        // it opens stop now. It opens over the other message box.
        stopMovement();
        _tutorialPopupOnTop = true;
        // The window's pages turn in place; it closes after the last.
        _tutorialPopup->setMessageFont("fnt_d16x16");
        _tutorialPopup->showPages(
            getInterfaceText(*message), icon,
            [this]() { return showNextTutorialPage(); },
            [this]() { finishTutorialWindow(true); });
    }
    _tutorialPopup->setConfirmText(_services.resource.strings.getText(hasNext ? kTutorialNextStrRef : kTutorialCloseStrRef));
    _tutorialUnderStation = false;
    return true;
}

bool Game::showNextTutorialPage() {
    auto message = tutorialMessage(_tutorial->id, _tutorialPage + 1);
    if (!message) {
        return false;
    }
    ++_tutorialPage;
    const bool hasNext = tutorialMessage(_tutorial->id, _tutorialPage + 1).has_value();
    _tutorialPopup->setMessage(getInterfaceText(*message));
    _tutorialPopup->setConfirmText(_services.resource.strings.getText(hasNext ? kTutorialNextStrRef : kTutorialCloseStrRef));
    return true;
}

void Game::finishTutorialWindow(bool takeAction) {
    const auto tutorial = *_tutorial;
    _tutorial.reset();
    if (_tutorialPausedGame) {
        setPaused(false);
    }
    _tutorialPausedGame = false;
    if (!takeAction) {
        return;
    }
    // The window finishes the action it interrupted.
    if (tutorial.onClosed) {
        tutorial.onClosed();
        return;
    }
    auto actor = getObjectById<Creature>(tutorial.actor);
    if (!actor) {
        return;
    }
    auto subject = getObjectById(tutorial.subject);
    std::shared_ptr<Action> action;
    switch (tutorial.id) {
    case kCombatFeatTutorial:
        if (subject) {
            sendAttack(*actor, subject, static_cast<FeatType>(tutorial.param));
        }
        break;
    case kGrenadeTutorial: {
        // The grenade may be the party's, carried by the player for whoever leads.
        auto item = getObjectById<Item>(tutorial.param);
        const auto spell = item ? item->activateSpell() : std::nullopt;
        if (subject && spell) {
            useMenuItem(*actor, item, item->spellProperty(*spell), subject, menuItemLocation(*actor, *subject));
        }
        break;
    }
    case kSetMineTutorial:
        // The kit is set on the door or placeable it was chosen for.
        if (auto item = std::dynamic_pointer_cast<Item>(subject)) {
            if (auto target = getObjectById(tutorial.param)) {
                action = newAction<UseSkillAction>(SkillType::Demolitions, target, 0, item);
            }
        }
        break;
    case kFriendlyPowerTutorial:
    case kHostilePowerTutorial:
        if (auto spell = _services.game.spells.get(static_cast<SpellType>(tutorial.param)); spell && subject) {
            sendMenuCast(*actor, spell, subject);
        }
        break;
    case kClearOneActionTutorial:
        clearOneCombatAction(*actor);
        break;
    // The bash and the attack come back through their menu entries, whose
    // windows have now been shown.
    case kBashTutorial:
        if (prepareMenuBash(*actor, subject)) {
            sendAttack(*actor, subject);
        }
        break;
    case kAttackTutorial:
        if (prepareMenuAttack(*actor, subject)) {
            sendAttack(*actor, subject);
        }
        break;
    default:
        break;
    }
    // A creature that cannot be commanded sets no mine. Using the kit clears
    // the setter's actions out of combat, and so does setting the mine
    // whenever the area takes another, unless the setter is busy.
    if (action && actor->isCommandable()) {
        if (!actor->isInCombat() || _module->area()->playerCanSetMines()) {
            actor->clearOrdersUnlessBusy();
        }
        action->setUserAction(true);
        actor->addAction(std::move(action));
    }
}

void Game::beginMenuAttack(Creature &attacker) {
    attacker.setPartyCombatMode(true);
    if (isTSL() && _party.isMember(attacker)) {
        for (const auto &member : _party.members()) {
            if (member.creature && member.creature.get() != &attacker) {
                member.creature->setPartyCombatMode(true);
            }
        }
    }
    _attackMashTime = kAttackMashWindow;
}

// TSL takes up forms and casts the powers its feats grant straight away,
// whatever the caster's class.
static bool isImmediateMenuCast(bool tsl, SpellType spell) {
    static const std::array<SpellType, 5> kFeatPowers {
        SpellType::DroidTrick, SpellType::DroidConfusion, SpellType::WookieeRageI, SpellType::WookieeRageII,
        SpellType::WookieeRageIII};
    const bool form = spell >= SpellType::FormSaberIShiiCho && spell <= SpellType::FormForceIVMastery;
    return tsl && (form || std::find(kFeatPowers.begin(), kFeatPowers.end(), spell) != kFeatPowers.end());
}

bool Game::canMenuCast(const Creature &caster, const Spell &spell) const {
    if (isImmediateMenuCast(isTSL(), spell.type)) {
        return true;
    }
    // The Jedi classes, and in TSL the prestige classes.
    auto isJedi = [this](ClassType clazz) {
        return (clazz >= ClassType::JediGuardian && clazz <= ClassType::JediSentinel) ||
               (isTSL() && clazz >= ClassType::JediWeaponMaster && clazz <= ClassType::SithAssassin);
    };
    const auto &attributes = caster.attributes();
    return isJedi(attributes.getClassByPosition(1)) || isJedi(attributes.getClassByPosition(2));
}

void Game::refuseMenuCast(Creature &caster) {
    if (caster.racialType() == RacialType::Droid) {
        useMenuItem(caster, nullptr, std::nullopt, nullptr, glm::vec3(0.0f));
    }
}

void Game::useMenuItem(Creature &user, const std::shared_ptr<Item> &item, std::optional<size_t> property,
                       const std::shared_ptr<Object> &target, const glm::vec3 &location) {
    // Out of combat the order clears the user's actions unless the user is busy.
    if (!user.isInCombat()) {
        user.clearOrdersUnlessBusy();
    }
    const auto *entry = item && property && *property < item->properties().size() ? &item->properties()[*property] : nullptr;
    const auto spell = entry && entry->propertyName == static_cast<uint16_t>(ItemProperty::ActivateItem)
                           ? _services.game.spells.get(static_cast<SpellType>(entry->subtype))
                           : nullptr;
    if (!spell) {
        addFeedbackMessage(kMenuCastRefusedStrRef);
        return;
    }
    // A creature that cannot be commanded uses no item.
    if (!user.isCommandable()) {
        return;
    }
    auto action = newAction<CastSpellAtObjectAction>(spell, target, std::optional(item), false,
                                                     ProjectilePathType::Default, false, property);
    action->setCommandLocation(location);
    action->setUserAction(true);
    if (!useItem(user, *item, *property, action)) {
        addFeedbackMessage(kMenuCastRefusedStrRef);
    }
}

bool Game::useItem(Creature &user, const Item &item, size_t property, const std::shared_ptr<Action> &use) {
    if (!canUseItem(user, item, false) || property >= item.properties().size()) {
        return false;
    }
    const auto &entry = item.properties()[property];
    const bool usable = entry.propertyName == static_cast<uint16_t>(ItemProperty::ActivateItem) &&
                        item.isPropertyActive(entry) && entry.usable;
    if (usable) {
        _combat.scheduleCast(user, use);
    }
    breakItemForfeit(user, item);
    return usable;
}

void Game::sendMenuCast(Creature &caster, const std::shared_ptr<Spell> &spell, const std::shared_ptr<Object> &target) {
    if (!caster.isCommandable()) {
        return;
    }
    // Out of combat the order clears the caster's actions unless the caster is busy.
    if (!caster.isInCombat()) {
        caster.clearOrdersUnlessBusy();
    }
    auto action = newAction<CastSpellAtObjectAction>(spell, target, std::nullopt);
    action->setUserAction(true);
    _combat.scheduleCast(caster, action);
    breakForfeitCondition(caster, Party::kForfeitNoForcePowers);
}

// The user-defined event a broken forfeit condition signals to the area.
static constexpr int kForfeitViolationEvent = 4001;

bool Game::breakForfeitCondition(const Creature &member, int condition) {
    if (!_party.isMember(member) || (_party.forfeitConditions() & condition) == 0) {
        return false;
    }
    _party.setLastForfeitViolation(condition);
    if (auto area = member.spatialArea()) {
        queueScriptEvent(area->get(), area->get(), *newEvent(static_cast<int>(SavedSignalEventType::UserDefined), std::vector<int32_t> {kForfeitViolationEvent}, std::vector<float> {}, std::vector<std::string> {}, std::vector<std::shared_ptr<Object>> {}));
    }
    return true;
}

void Game::breakItemForfeit(const Creature &member, const Item &item) {
    // Using anything but forearm bands breaks the condition that allows only a shield.
    if (!breakForfeitCondition(member, Party::kForfeitNoItems) && item.itemType() != Item::kForearmBandsItemType) {
        breakForfeitCondition(member, Party::kForfeitNoItemButShield);
    }
}

// The only tag the Dxun battle circle allows in a hand.
static constexpr char kDxunSwordTag[] = "pl_sword";

void Game::breakEquipForfeit(const Creature &member, int slot, const Item &item) {
    if (!_party.isMember(member)) {
        return;
    }
    const int conditions = _party.forfeitConditions();
    std::optional<int> condition;
    if (slot == InventorySlots::body) {
        if (conditions & Forfeit::noArmor) {
            condition = Forfeit::noArmor;
        }
    } else if (slot == InventorySlots::rightWeapon || slot == InventorySlots::leftWeapon) {
        // The first condition the item breaks is the one recorded.
        if (conditions & Forfeit::noWeapons) {
            condition = Forfeit::noWeapons;
        } else if ((conditions & Forfeit::dxunSwordOnly) && !boost::iequals(item.tag(), kDxunSwordTag)) {
            condition = Forfeit::dxunSwordOnly;
        } else if ((conditions & Forfeit::noRanged) && item.isRanged()) {
            condition = Forfeit::noRanged;
        } else if ((conditions & Forfeit::noLightsaber) && item.isLightsaber()) {
            condition = Forfeit::noLightsaber;
        }
    }
    if (condition) {
        breakForfeitCondition(member, *condition);
    }
}

void Game::finishEquip(Creature &wearer, int slot, const std::shared_ptr<Item> &item, bool instant) {
    // A weapon in a hand readies its wearer for combat outside a conversation.
    if (!instant && !_dialogUnderWay && (slot == InventorySlots::rightWeapon || slot == InventorySlots::leftWeapon)) {
        wearer.setCombatState(true, CombatActivation::Indirect);
    }
    signalItemEquipped(wearer, slot, item);
    breakEquipForfeit(wearer, slot, *item);
    if (slot == InventorySlots::body) {
        wearer.updateArmourAppearance(item);
    }
}

static constexpr int kItemEquippedEvent = 38;

void Game::signalItemEquipped(Creature &wearer, int slot, const std::shared_ptr<Item> &item) {
    // Character generation equips its creatures with no module to tell.
    if (!_module || slot == InventorySlots::rightWeapon2 || slot == InventorySlots::leftWeapon2) {
        return;
    }
    queueScriptEvent(*_module, wearer, *newEvent(kItemEquippedEvent, std::vector<int32_t> {}, std::vector<float> {}, std::vector<std::string> {}, std::vector<std::shared_ptr<Object>> {item}));
}

void Game::recordEquippedOnLoad(int slot, const std::shared_ptr<Item> &item, bool acquired) {
    assert(_stagedRuntimeObjectGraph && "equipment is read inside a runtime object graph");
    _stagedRuntimeObjectGraph->equippedOnLoad.push_back({slot, item, acquired});
}

void Game::recordCarriedOnLoad(const std::shared_ptr<Item> &item) {
    assert(_stagedRuntimeObjectGraph && "items are read inside a runtime object graph");
    _stagedRuntimeObjectGraph->equippedOnLoad.push_back({kCarriedOnLoad, item, true});
}

void Game::signalReadOnLoad(Creature &wearer, const EquippedOnLoad &read) {
    if (read.acquired) {
        read.item->announceKept();
    }
    if (read.slot != kCarriedOnLoad) {
        signalItemEquipped(wearer, read.slot, read.item);
    }
}

std::shared_ptr<Creature> Game::equippedOnLoadWearer(const EquippedOnLoad &equipped) const {
    return std::dynamic_pointer_cast<Creature>(getObjectById(equipped.item->owner()));
}

void Game::releaseEquippedOnLoad(const std::vector<EquippedOnLoad> &equipped) {
    // What a creature was read wearing counts from here.
    std::set<Creature *> wearers;
    for (const auto &read : equipped) {
        if (read.slot == kCarriedOnLoad) {
            continue;
        }
        auto wearer = equippedOnLoadWearer(read);
        if (wearers.insert(wearer.get()).second) {
            wearer->followLiveMaxima();
        }
    }
    if (_transitionInProgress) {
        _equippedOnLoad.insert(_equippedOnLoad.end(), equipped.begin(), equipped.end());
        return;
    }
    for (const auto &read : equipped) {
        auto wearer = equippedOnLoadWearer(read);
        assert(wearer && "equipment read on load is worn by a live creature");
        signalReadOnLoad(*wearer, read);
    }
}

// An item destroyed during the load tells the module nothing.
void Game::signalEquippedOnLoad(const Creature &wearer) {
    for (auto it = _equippedOnLoad.begin(); it != _equippedOnLoad.end();) {
        auto creature = equippedOnLoadWearer(*it);
        if (creature.get() != &wearer) {
            ++it;
            continue;
        }
        if (isRuntimeObjectLive(*it->item)) {
            signalReadOnLoad(*creature, *it);
        }
        it = _equippedOnLoad.erase(it);
    }
}

// The party arrives in every module as if read anew: each member other than
// the creature under control, then each puppet, tells the module of every item
// it wears, in slot order; the creature under control has told it as it took
// the party's items. What any of them was read wearing during the load is not
// told twice.
void Game::signalPartyEquipment() {
    std::vector<std::shared_ptr<Creature>> arriving;
    auto player = _party.player();
    if (player) {
        arriving.push_back(player);
    }
    for (const auto &member : _party.members()) {
        if (member.creature && member.creature != player) {
            arriving.push_back(member.creature);
        }
    }
    for (int puppet : _party.persistedState().puppetIds) {
        if (auto creature = _party.getAvailablePuppet(puppet, true)) {
            arriving.push_back(creature);
        }
    }
    for (const auto &creature : arriving) {
        // What a member other than the creature under control was read
        // acquiring is told first; the creature under control has told it as
        // it took the party's items.
        if (creature != player) {
            for (const auto &read : _equippedOnLoad) {
                if (read.acquired && equippedOnLoadWearer(read) == creature && isRuntimeObjectLive(*read.item)) {
                    read.item->announceKept();
                }
            }
        }
        _equippedOnLoad.erase(
            std::remove_if(
                _equippedOnLoad.begin(),
                _equippedOnLoad.end(),
                [&](const EquippedOnLoad &kept) { return equippedOnLoadWearer(kept) == creature; }),
            _equippedOnLoad.end());
        if (creature == player) {
            continue;
        }
        for (const auto &[slot, item] : creature->equipment()) {
            signalItemEquipped(*creature, slot, item);
        }
    }
}

// Creatures made by scripts during the load tell the module last. A wearer or
// item destroyed during the load tells it nothing.
void Game::signalKeptEquippedOnLoad() {
    auto kept = std::move(_equippedOnLoad);
    _equippedOnLoad.clear();
    for (const auto &equipped : kept) {
        auto wearer = equippedOnLoadWearer(equipped);
        if (wearer && isRuntimeObjectLive(*equipped.item)) {
            signalReadOnLoad(*wearer, equipped);
        }
    }
}

std::optional<int> Game::forcePowerTutorial(const Spell &spell) const {
    if (isImmediateMenuCast(isTSL(), spell.type)) {
        return std::nullopt;
    }
    return spell.hostileSlot ? kHostilePowerTutorial : kFriendlyPowerTutorial;
}

void Game::clearOneAction() {
    auto leader = _party.getLeader();
    if (!leader || !_partyCombatMode) {
        return;
    }
    if (requestTutorialWindow(kClearOneActionTutorial, leader->id())) {
        return;
    }
    clearOneCombatAction(*leader);
}

// The last pending round entry goes; without one, a forced clear takes the
// leader's actions, the one its round has taken up included.
void Game::clearOneCombatAction(Creature &leader) {
    if (_combat.removeLastScheduled(leader)) {
        return;
    }
    leader.clearAllActions(true);
}

void Game::replaceOrders(Creature &leader) {
    if (!leader.isCommandable()) {
        return;
    }
    _combat.removeAllScheduled(leader);
    _combat.clearActions(leader);
    if (_autoPaused) {
        setPaused(false);
    }
}

void Game::cancelCombat() {
    auto leader = _party.getLeader();
    if (!leader || !_partyCombatMode) {
        return;
    }
    leader->setPartyCombatMode(false);
    _combat.clearAllOrders(*leader);
}

void Game::markNoClickEvent(uint32_t milliseconds) {
    _noClickDay = worldTimeDay();
    _noClickTime = worldTimeOfDay();
    _noClickMilliseconds = milliseconds;
}

// A whole day on, or the marked time past, a click works again; so does one
// made from a world time earlier than the mark.
bool Game::canClick() const {
    const uint64_t mark = toWorldMilliseconds(_noClickDay, _noClickTime);
    if (_worldTimeMilliseconds < mark) {
        return true;
    }
    const uint64_t since = worldTimeSince(mark);
    return since >= millisecondsPerWorldDay() || since >= _noClickMilliseconds;
}

void Game::clearPlayerHostileActions() {
    auto player = _party.getLeader();
    if (!player) {
        return;
    }
    const ObjectList creatures = _module->area()->getObjectsByType(ObjectType::Creature);
    for (const auto &object : creatures) {
        auto &creature = static_cast<Creature &>(*object);
        if (_party.isMember(creature) || !isEnemyReputation(creature.getReputationToward(*player))) {
            continue;
        }
        creature.clearAllActions(true);
        _combat.clearAllOrders(creature);
    }
}

bool Game::prepareMenuBash(Creature &basher, const std::shared_ptr<Object> &target) {
    if (!target) {
        return false;
    }
    const bool door = target->type() == ObjectType::Door;
    if (requestTutorialWindow(kBashTutorial, basher.id(), target->id(), door ? 1 : 0)) {
        return false;
    }
    // A door is bashed after everything else the basher was doing is dropped,
    // as the player's controls clear it.
    if (door) {
        _combat.clearAllOrders(basher);
        delayNextEnemyAutoPause();
    }
    return true;
}

bool Game::prepareMenuAttack(Creature &attacker, const std::shared_ptr<Object> &target) {
    if (!target) {
        return false;
    }
    // A repeated attack soon after the last one asks not to mash, and is dropped.
    if (attackMashActive() && requestTutorialWindow(kAttackMashTutorial, attacker.id(), target->id())) {
        return false;
    }
    if (requestTutorialWindow(kAttackTutorial, attacker.id(), target->id())) {
        return false;
    }
    beginMenuAttack(attacker);
    return true;
}

static constexpr char kNihilusTag[] = "darthnihilus";
static constexpr int kNihilusUnassailableBoolean = 52;

void Game::sendAttack(Creature &attacker, const std::shared_ptr<Object> &target, FeatType feat) {
    if (!target) {
        return;
    }
    // TSL ignores attacks on Nihilus while his local boolean 52 is set.
    if (isTSL()) {
        auto nihilus = _module->area()->getTaggedObject(kNihilusTag);
        if (nihilus && nihilus == target && nihilus->getLocalBoolean(kNihilusUnassailableBoolean)) {
            return;
        }
    }
    if (auto action = _combat.scheduleAttack(attacker, target, feat)) {
        action->setUserAction(true);
    }
    // TSL party members with no attack target of their own join an attack on a
    // creature, at once and in front of anything else. Each of them remembers
    // it as the player's order, whether or not it can join.
    auto targetCreature = std::dynamic_pointer_cast<Creature>(target);
    if (isTSL() && targetCreature && _party.isMember(attacker) && !_party.isSoloMode() && _party.getSize() >= 2) {
        for (const auto &member : _party.members()) {
            auto creature = member.creature;
            if (!creature || creature.get() == &attacker || creature->getAttemptedAttackTarget() != script::kObjectInvalid) {
                continue;
            }
            creature->setOrderedAttackTarget(target->id());
            // A member who is down does not join.
            if (creature->isDead() || creature->isTemporarilyDead()) {
                continue;
            }
            // A confused member joins whether or not it can be commanded, and
            // whatever it thinks of the target.
            const auto state = static_cast<CreatureState>(creature->effectState());
            const bool stateExempt = state == CreatureState::Confusion || state == CreatureState::DroidConfused;
            if (!creature->isCommandable() && !stateExempt) {
                continue;
            }
            if (_services.game.reputes.getIsFriend(*targetCreature, *creature) && !stateExempt) {
                continue;
            }
            creature->clearAllActions(true);
            creature->addActionOnTop(newAction<AttackObjectAction>(target));
        }
    }
    // An order on a target other than the one the attacker is attempting is
    // remembered as the player's order.
    if (attacker.getAttemptedAttackTarget() != target->id()) {
        attacker.setOrderedAttackTarget(target->id());
    }
}

// END Tutorial windows

static constexpr float kSightingHold = 10.0f;
static constexpr int kTargetCyclingTutorial = 8;
static constexpr int kHostileCreatureTutorial = 21;
static constexpr float kNearestHostileRange = 30.0f;
static constexpr float kNearestOtherRangeTSL = 10.0f;
static constexpr float kNearestOtherRange = 30.0f;
static constexpr float kNearestConeApexOffset = 4.0f;
static constexpr float kNearestConeCosine = 0.866f;
static constexpr float kDegreesPerRadian = 57.2958f;
static constexpr float kTargetUnseenGrace = 1.0f;
static constexpr float kDeadTargetHold = 1.5f;
static constexpr float kTargetMoveSpeedTime = 0.5f;

// A creature that is dead, or (TSL) a party member at zero vitality, or
// (KotOR) temporarily dead, cannot hold the target.
bool Game::isDownForSelection(const Creature &creature) const {
    if (creature.isDead()) {
        return true;
    }
    if (isTSL()) {
        return _party.isMember(creature) && creature.currentHitPoints() <= 0;
    }
    return creature.isTemporarilyDead();
}

// Whether the leader sees an object is asked once per pass.
bool Game::isNearestObjectSeen(NearestObject &entry, const Creature &leader, const Area &area) {
    if (!entry.seen) {
        auto object = entry.object.resolve();
        entry.seen = object && area.isObjectSeen(leader, *object);
    }
    return *entry.seen;
}

float Game::targetRange(bool hostile) const {
    if (hostile) {
        return kNearestHostileRange;
    }
    return isTSL() ? kNearestOtherRangeTSL : kNearestOtherRange;
}

// Rebuilds the objects that can hold the leader's target, sorted by bearing
// from the leader's facing, and returns the ones in the forward cone sorted by
// distance, each within its target range (targetRange): a hostile creature
// and a hostile placeable of an enemy faction count as hostile.
std::vector<size_t> Game::collectNearestObjects(const Creature &leader, const Area &area) {
    struct Candidate {
        NearestObject entry;
        float bearing;
    };
    const glm::vec3 facing {-std::sin(leader.getFacing()), std::cos(leader.getFacing()), 0.0f};
    const float facingYaw = std::atan2(-facing.x, facing.y) * kDegreesPerRadian;
    auto &reputes = _services.game.reputes;
    std::vector<Candidate> candidates;
    for (const auto &object : area.objects()) {
        // Only what exists for the player can be listed.
        if (object.get() == &leader || !object->isPresent()) {
            continue;
        }
        bool rangeHostile = false;
        bool hostile = false;
        if (auto *creature = dyn_cast<Creature>(object.get())) {
            // The dead are never listed: a body bag is listed in their place,
            // and a lootable corpse is searched by clicking it.
            if (isDownForSelection(*creature)) {
                continue;
            }
            // Listed once seen, or when spotted now while heard.
            const auto &perception = leader.perception();
            if (!perception.sees(creature->id()) &&
                !(perception.hears(creature->id()) &&
                  leader.detectsBySight(*creature, creature->isInvisibleTo(leader), /*report=*/false)))
                continue;
            rangeHostile = hostile = _module->isHostileToPartyLeader(*creature);
        } else if (auto *trigger = dyn_cast<Trigger>(object.get())) {
            // Hostile mines are listed once the leader has found them, and at the shorter range.
            if (!trigger->isTrap() ||
                (!trigger->trapDetection().isDetectedBy(leader.id()) && trigger->isTrapHostileTo(leader)))
                continue;
            hostile = trigger->isTrapHostileTo(leader);
        } else if (auto *placeable = dyn_cast<Placeable>(object.get())) {
            if (!placeable->isUsable()) {
                continue;
            }
            hostile = placeable->isHostileAppearance();
            rangeHostile = hostile && isEnemyReputation(reputes.getReputation(placeable->faction(), leader.faction()));
        } else if (auto *door = dyn_cast<Door>(object.get())) {
            if (door->state() != DoorState::Closed || door->isStatic()) {
                continue;
            }
        } else {
            continue;
        }
        const glm::vec3 offset {object->position() - leader.position()};
        const float distance2 = glm::dot(offset, offset);
        const float range = targetRange(rangeHostile);
        if (distance2 >= range * range) {
            continue;
        }
        float bearing = std::atan2(-offset.x, offset.y) * kDegreesPerRadian - facingYaw;
        while (bearing < 0.0f) {
            bearing += 360.0f;
        }
        while (bearing > 359.0f) {
            bearing -= 360.0f;
        }
        const glm::vec3 fromApex {object->position() - (leader.position() - kNearestConeApexOffset * facing)};
        const bool inCone = glm::dot(facing, offset) >= 0.0f &&
                            glm::dot(facing, glm::normalize(fromApex)) > kNearestConeCosine;
        Candidate candidate {NearestObject {RuntimeObjectRef<Object>(object), inCone, hostile, std::nullopt, distance2}, bearing};
        candidates.push_back(std::move(candidate));
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        return left.bearing < right.bearing;
    });
    _nearestObjects.clear();
    std::vector<size_t> cone;
    for (size_t i = 0; i < candidates.size(); ++i) {
        _nearestObjects.push_back(candidates[i].entry);
        if (candidates[i].entry.inCone) {
            cone.push_back(i);
        }
    }
    std::stable_sort(cone.begin(), cone.end(), [&candidates](size_t left, size_t right) {
        return candidates[left].entry.distance2 < candidates[right].entry.distance2;
    });
    return cone;
}

// Driving out of combat mode lets go of the target after half a second of
// world time.
void Game::releaseTargetOnMove(float dt) {
    // Outside play's input class, free look's included, or while the leader is
    // down for the moment, the count stands as it is.
    auto leader = _party.getLeader();
    if (_inputClass != InputClass::Play || (leader && leader->isTemporarilyDead())) {
        return;
    }
    // A deferred autopause holds the target too.
    if (!_partyCombatMode && _deferredAutoPauseDelay <= 0.0f && _lastTarget.resolve() &&
        _module->player().driveSpeed() >= Player::kMovingDriveSpeed) {
        _targetMoveTime += dt;
        if (_targetMoveTime >= kTargetMoveSpeedTime) {
            _targetMoveTime = 0.0f;
            _lastTarget.reset();
        }
    } else {
        _targetMoveTime = 0.0f;
    }
}

// In combat mode a dead target stays for a moment before another is picked.
bool Game::holdsDeadTarget(const std::shared_ptr<Object> &target, float dt) {
    auto targetCreature = std::dynamic_pointer_cast<Creature>(target);
    const bool down = targetCreature && isDownForSelection(*targetCreature);
    if (_deadTargetHold <= 0.0f) {
        if (down) {
            _deadTargetHold = kDeadTargetHold;
            return true;
        }
        return false;
    }
    _deadTargetHold -= dt;
    if (_deadTargetHold <= 0.0f) {
        return false;
    }
    if (!down) {
        _deadTargetHold = 0.0f;
        return false;
    }
    return true;
}

// The first enemy or mine to come into view takes the target, the nearest when
// several do at once, unless the target held is itself one of them. A sighting
// holds while anything of its kind stays in view and for ten seconds after the
// last one leaves, so only a fresh one counts. One that comes into view while
// play is paused counts when play goes on, without pausing play again.
void Game::takeSightedTarget(TargetPass &pass, bool hostileCreature, bool hostileTrigger,
                             const Creature &leader, const Area &area, float dt) {
    bool enemyInView = false;
    bool mineInView = false;
    // A kind that waits its turn this frame, as below.
    bool enemyWaits = false;
    bool mineWaits = false;
    if (hostileCreature || hostileTrigger) {
        std::vector<std::reference_wrapper<NearestObject>> byDistance(_nearestObjects.begin(), _nearestObjects.end());
        std::stable_sort(byDistance.begin(), byDistance.end(), [](const NearestObject &left, const NearestObject &right) {
            return left.distance2 < right.distance2;
        });
        for (NearestObject &entry : byDistance) {
            auto object = entry.object.resolve();
            if (!object || !entry.hostile) {
                continue;
            }
            const bool mine = isa<Trigger>(object.get());
            bool &inView = mine ? mineInView : enemyInView;
            const bool sighted = mine ? _mineSighted : _enemySighted;
            if (inView) {
                continue;
            }
            // After a sighting this frame, one of the other kind has its turn
            // in the next, unless play is about to pause with it in view.
            if (pass.sighted && !sighted && !isPausedAtFrameEnd()) {
                (mine ? mineWaits : enemyWaits) = true;
                continue;
            }
            if (!isNearestObjectSeen(entry, leader, area)) {
                continue;
            }
            inView = true;
            bool &inPause = mine ? _mineSightedInPause : _enemySightedInPause;
            if (_paused && !sighted) {
                inPause = true;
            }
            if (_paused || pass.sighted || sighted) {
                continue;
            }
            if (!mine) {
                requestTutorialWindow(kHostileCreatureTutorial);
            }
            // One that came into view during a pause was in view while play
            // was paused, so it does not pause play again.
            if (!_partyCombatMode && !inPause) {
                requestAutoPause(mine ? AutoPauseReason::MineSighted : AutoPauseReason::EnemySighted);
            }
            inPause = false;
            const auto isHeld = [&](NearestObject &other) {
                return other.hostile && other.object.resolve() == pass.target &&
                       isa<Trigger>(pass.target.get()) == mine && isNearestObjectSeen(other, leader, area);
            };
            const bool held = pass.keep && std::any_of(_nearestObjects.begin(), _nearestObjects.end(), isHeld);
            if (!held) {
                pass.target = object;
            }
            pass.keep = true;
            pass.sighted = true;
        }
    }
    auto updateSighting = [this, dt](bool inView, bool &sighted, float &hold) {
        if (sighted && !inView) {
            if (hold < 0.0f) {
                sighted = false;
            } else {
                hold -= dt;
            }
        } else {
            sighted = inView && (sighted || !_paused);
            hold = kSightingHold;
        }
    };
    updateSighting(enemyInView, _enemySighted, _enemySightingHold);
    updateSighting(mineInView, _mineSighted, _mineSightingHold);
    // A note lasts while its kind is in view, or waits its turn.
    _enemySightedInPause = _enemySightedInPause && (enemyInView || enemyWaits);
    _mineSightedInPause = _mineSightedInPause && (mineInView || mineWaits);
}

// A kept target must stay in view, or return to it within a second.
bool Game::isTargetLost(TargetPass &pass, const Creature &leader, const Area &area, float dt) {
    auto listed = std::find_if(_nearestObjects.begin(), _nearestObjects.end(), [&pass](const auto &entry) {
        return entry.object.resolve() == pass.target;
    });
    const bool seen = listed != _nearestObjects.end()
                          ? isNearestObjectSeen(*listed, leader, area)
                          : area.isObjectSeen(leader, *pass.target);
    if (seen) {
        _targetUnseenTime = 0.0f;
        return false;
    }
    _targetUnseenTime += dt;
    if (_targetUnseenTime >= kTargetUnseenGrace) {
        _targetUnseenTime = 0.0f;
        return true;
    }
    pass.unseenGrace = true;
    return false;
}

// In combat mode with a hostile creature about: the nearest visible hostile
// ahead, then the nearest anywhere, then the nearest other visible object ahead.
// Otherwise the nearest visible object ahead.
std::shared_ptr<Object> Game::pickTarget(const std::vector<size_t> &cone, bool hostileCreature,
                                         const Creature &leader, const Area &area) {
    if (!_partyCombatMode || !hostileCreature) {
        for (size_t index : cone) {
            auto &entry = _nearestObjects[index];
            auto object = entry.object.resolve();
            if (object && isNearestObjectSeen(entry, leader, area)) {
                return object;
            }
        }
        return nullptr;
    }
    std::shared_ptr<Object> ahead;
    for (size_t index : cone) {
        auto &entry = _nearestObjects[index];
        auto object = entry.object.resolve();
        if (!object || !isNearestObjectSeen(entry, leader, area)) {
            continue;
        }
        if (entry.hostile) {
            return object;
        }
        if (!ahead) {
            ahead = object;
        }
    }
    std::shared_ptr<Object> nearest;
    float nearest2 = std::numeric_limits<float>::max();
    for (auto &entry : _nearestObjects) {
        auto object = entry.object.resolve();
        if (object && entry.hostile && entry.distance2 < nearest2 && isNearestObjectSeen(entry, leader, area)) {
            nearest = std::move(object);
            nearest2 = entry.distance2;
        }
    }
    return nearest ? nearest : ahead;
}

// Holds the target among the objects around the leader, or picks another. With
// none around, the holds still run out.
void Game::selectPassTarget(TargetPass &pass, const Creature &leader, const Area &area, float dt) {
    const auto cone = collectNearestObjects(leader, area);
    // Whether a hostile creature or mine is around, and whether the target is listed.
    bool hostileCreature = false;
    bool hostileTrigger = false;
    for (const auto &entry : _nearestObjects) {
        auto object = entry.object.resolve();
        if (!hostileCreature && object && entry.hostile) {
            if (isa<Creature>(object.get())) {
                hostileCreature = true;
            } else if (isa<Trigger>(object.get())) {
                hostileTrigger = true;
            }
        }
        if (object && object == pass.target) {
            pass.keep = true;
        }
    }
    if (hostileCreature && _partyCombatMode && !pass.keep) {
        pass.keep = holdsDeadTarget(pass.target, dt);
    } else {
        _deadTargetHold = 0.0f;
    }
    takeSightedTarget(pass, hostileCreature, hostileTrigger, leader, area, dt);
    const bool repick = !pass.keep || !pass.target || isTargetLost(pass, leader, area, dt);
    if (!repick) {
        return;
    }
    pass.keep = false;
    if (auto picked = pickTarget(cone, hostileCreature, leader, area)) {
        pass.target = std::move(picked);
        pass.keep = true;
        pass.repicked = true;
    }
}

// The target held is the leader's and the HUD's, and a new one is looked at;
// a sighting also swings the camera to it.
void Game::presentPassTarget(const TargetPass &pass) {
    _lastTarget = pass.keep ? RuntimeObjectRef<Object>(pass.target) : RuntimeObjectRef<Object>();
    _party.setLeaderLastTarget(_lastTarget);
    // The HUD shows the target unless the console pinned a selection.
    auto &area = *_module->area();
    if (!area.isSelectionForced()) {
        area.selectObject(pass.keep ? pass.target : nullptr);
    }
    if (pass.keep && pass.target) {
        const bool look = pass.repicked || (!pass.unseenGrace && (pass.sighted || _lastTargetLook));
        showTarget(pass.target, look, !pass.repicked && !pass.unseenGrace && pass.sighted);
    } else {
        showTarget(nullptr, false, false);
    }
    _lastTargetLook = false;
}

// Keeps the leader's target on a valid nearby object, every in-game frame and
// also while paused, when the holds below, which go by the world's clock,
// stand still. A first enemy or mine sighting takes the target and may
// pause play. A target that stays listed and in view, or out of view for less
// than a second, is kept; otherwise one is picked from what lies ahead.
void Game::updatePassiveSelection(float dt) {
    R_PROFILE_ZONE("Game::updatePassiveSelection");
    releaseTargetOnMove(dt);
    TargetPass pass;
    pass.target = _lastTarget.resolve();
    if (auto leader = _party.getLeader()) {
        selectPassTarget(pass, *leader, *_module->area(), dt);
    }
    presentPassTarget(pass);
}

std::shared_ptr<Object> Game::selectNearestObject(int direction) {
    requestTutorialWindow(kTargetCyclingTutorial);
    auto leader = _party.getLeader();
    if (!leader || _nearestObjects.empty()) {
        return nullptr;
    }
    // Targets are cycled only in play.
    const auto area = _module->area();
    auto hostileCreature = [](const NearestObject &entry, const Object &object) {
        return entry.hostile && isa<Creature>(&object);
    };
    // In combat mode only hostile creatures qualify, if any visible one remains.
    // Entries that are gone or out of view are dropped on the way.
    bool hostilesOnly = _partyCombatMode;
    if (hostilesOnly) {
        bool found = false;
        for (size_t i = _nearestObjects.size(); i-- > 0;) {
            auto object = _nearestObjects[i].object.resolve();
            if (!object || !isNearestObjectSeen(_nearestObjects[i], *leader, *area)) {
                _nearestObjects.erase(_nearestObjects.begin() + i);
                continue;
            }
            if (hostileCreature(_nearestObjects[i], *object)) {
                found = true;
                break;
            }
        }
        hostilesOnly = found;
    }
    if (_nearestObjects.empty()) {
        _lastTarget.reset();
        if (!area->isSelectionForced()) {
            area->selectObject(nullptr);
        }
        showTarget(nullptr, true, false);
        return nullptr;
    }

    const auto target = _lastTarget.resolve();
    int count = static_cast<int>(_nearestObjects.size());
    int current = -1;
    for (int i = 0; target && i < count; ++i) {
        if (_nearestObjects[i].object.resolve() == target) {
            current = i;
            break;
        }
    }
    int index;
    if (current >= 0) {
        index = direction == 0 ? (current < count - 1 ? current + 1 : 0) : (current == 0 ? count - 1 : current - 1);
    } else {
        index = direction == 0 ? 0 : count - 1;
    }
    std::shared_ptr<Object> found;
    for (int steps = count; steps > 0 && count > 0; --steps) {
        auto &entry = _nearestObjects[index];
        auto object = entry.object.resolve();
        bool removed = false;
        if (!object) {
            removed = true;
        } else if (!hostilesOnly || hostileCreature(entry, *object)) {
            if (isNearestObjectSeen(entry, *leader, *area)) {
                found = object;
                break;
            }
            removed = true;
        }
        if (removed) {
            _nearestObjects.erase(_nearestObjects.begin() + index);
            --count;
            if (count == 0) {
                break;
            }
        } else if (direction == 0) {
            ++index;
        }
        if (direction == 0) {
            if (index >= count) {
                index = 0;
            }
        } else {
            index = (index <= 0 || index > count) ? count - 1 : index - 1;
        }
    }
    if (found) {
        _lastTarget = RuntimeObjectRef<Object>(found);
        if (!area->isSelectionForced()) {
            area->selectObject(found);
        }
        showTarget(found, true, true);
    } else if (_nearestObjects.empty()) {
        _lastTarget.reset();
        if (!area->isSelectionForced()) {
            area->selectObject(nullptr);
        }
        showTarget(nullptr, true, false);
    }
    return found;
}

// A pointer on no object picks the nearby object whose reticle point it is
// closest to on screen. Its reach is a tenth of the screen's width and of its
// height, taken together. Objects the leader does not see, and those outside
// the camera's projected depth, are passed over.
std::shared_ptr<Object> Game::nearestObjectToPointer(const Creature &leader, int x, int y) {
    // Without a camera nothing is near the pointer.
    const Camera *activeCamera = getActiveCamera();
    if (!activeCamera) {
        return nullptr;
    }
    const auto area = _module->area();
    const auto camera = activeCamera->cameraSceneNode();
    const glm::mat4 projection(camera->camera()->projection());
    const glm::mat4 view(camera->camera()->view());
    const GraphicsOptions &opts = _options.graphics;
    const float reachX = opts.width / 10.0f;
    const float reachY = opts.height / 10.0f;
    const float reach2 = reachX * reachX + reachY * reachY;

    std::shared_ptr<Object> found;
    float nearest2 = std::numeric_limits<float>::max();
    for (auto &entry : _nearestObjects) {
        auto object = entry.object.resolve();
        if (!object || !isNearestObjectSeen(entry, leader, *area)) {
            continue;
        }
        const glm::vec3 coords(area->getSelectableScreenCoords(object, projection, view));
        if (coords.z < 0.0f || coords.z > 1.0f) {
            continue;
        }
        const glm::vec2 offset(opts.width * coords.x - x, opts.height * (1.0f - coords.y) - y);
        const float distance2 = glm::dot(offset, offset);
        if (distance2 <= reach2 && distance2 < nearest2) {
            nearest2 = distance2;
            found = std::move(object);
        }
    }
    return found;
}

// Target presentation

static constexpr float kTargetLookDistance = 10.0f;
static constexpr float kHostileHiliteTime = 0.25f;

// The leader's head turns to a newly presented target; the camera swings to
// it when asked or in combat mode (the combat camera itself never swings);
// and in combat mode a hostile creature flashes red for a quarter second.
void Game::showTarget(const std::shared_ptr<Object> &object, bool look, bool camera) {
    auto leader = _party.getLeader();
    if (!object) {
        if (leader) {
            leader->lookAt(nullptr, kTargetLookDistance);
        }
        return;
    }
    if (!look) {
        return;
    }
    if (leader) {
        leader->lookAt(object, kTargetLookDistance);
    }
    if ((camera || _partyCombatMode) && _cameraType == CameraType::ThirdPerson) {
        _module->area()->getCamera<ThirdPersonCamera>(CameraType::ThirdPerson)->setLookAtTarget(object);
    }
    auto creature = std::dynamic_pointer_cast<Creature>(object);
    if (_partyCombatMode && creature && _module->isHostileToPartyLeader(*creature)) {
        auto model = creature->sceneNode();
        if (model && model->type() == SceneNodeType::Model) {
            static_cast<ModelSceneNode &>(*model).setHiliteColor(kColorRed);
        }
        auto hilite = std::find_if(_hostileHilites.begin(), _hostileHilites.end(), [&creature](const auto &entry) {
            return entry.creature.resolve() == creature;
        });
        if (hilite != _hostileHilites.end()) {
            hilite->timer = kHostileHiliteTime;
        } else {
            _hostileHilites.push_back(HostileHilite {RuntimeObjectRef<Creature>(creature), kHostileHiliteTime});
        }
    }
}

// The red flash fades by the frame's time, also while play is paused or a
// menu is open.
void Game::updateHostileHilites(float dt) {
    for (size_t i = _hostileHilites.size(); i-- > 0;) {
        auto &entry = _hostileHilites[i];
        entry.timer -= dt;
        if (entry.timer > 0.0f) {
            continue;
        }
        if (auto creature = entry.creature.resolve()) {
            auto model = creature->sceneNode();
            if (model && model->type() == SceneNodeType::Model) {
                static_cast<ModelSceneNode &>(*model).setHiliteColor(std::nullopt);
            }
        }
        _hostileHilites.erase(_hostileHilites.begin() + i);
    }
}

// END Target presentation

// A minigame outlives the menus and conversations that come up over it, so
// closing one returns to the minigame rather than to the world behind it.
Game::Screen Game::gameplayScreen() const {
    if (_turret.isActive()) {
        return Screen::Turret;
    }
    if (_swoopRace.isActive()) {
        return Screen::SwoopRace;
    }
    return Screen::InGame;
}

// The in-game menu closes with the sound of a panel removed.
void Game::openInGame() {
    _runtimeSessionPlayable = static_cast<bool>(_module);
    // Closing the in-game menu or the galaxy map gives play the keys, or a
    // running minigame its own.
    const bool inGameMenuCloses {_screen == Screen::InGameMenu};
    const bool menuCloses {inGameMenuCloses || _screen == Screen::GalaxyMap};
    // The in-game menu closes back to a conversation still going on under it.
    const bool conversationUnderneath = inGameMenuCloses && _conversation && _conversation->isRunning();
    const Screen screen {gameplayScreen()};
    changeScreen(conversationUnderneath ? Screen::Conversation : screen);
    if (menuCloses) {
        setInputClass(returningInputClass());
    }
    if (inGameMenuCloses) {
        _services.game.guiSounds.play(_services.game.guiSounds.getPanelRemoved());
    }
}

namespace {

// Runs the swoop race's scripts through the game's script runner and passes
// everything else on to the view.
class GameMinigameHost : public IMinigameHost {
public:
    GameMinigameHost(ScriptRunner &scriptRunner, IMinigameView &view) :
        _scriptRunner(scriptRunner),
        _view(view) {
    }

    void runScript(const std::string &resRef, uint32_t callerId) override {
        _scriptRunner.run(resRef, callerId);
    }

    void playMinigameAnimation(const MinigameActor &actor, const std::string &name, bool looping, bool queue, bool overlay) override {
        _view.playMinigameAnimation(actor, name, looping, queue, overlay);
    }

    void removeMinigameAnimation(const MinigameActor &actor, const std::string &name) override {
        _view.removeMinigameAnimation(actor, name);
    }

    void playMinigameSound(const MinigameActor &actor, const std::string &resRef, float gain) override {
        _view.playMinigameSound(actor, resRef, gain);
    }

    float onMinigameActorDied(const MinigameActor &actor) override {
        return _view.onMinigameActorDied(actor);
    }

    void setMinigameCameraClip(float nearClip, float farClip) override {
        _view.setMinigameCameraClip(nearClip, farClip);
    }

private:
    ScriptRunner &_scriptRunner;
    IMinigameView &_view;
};

// Adds the faces of the mesh at a model's node and of those under it, with the
// model placed at \p position.
void addMinigameFaces(const graphics::ModelNode &node, const glm::vec3 &position, std::vector<MinigameFace> &faces) {
    auto mesh = node.mesh();
    if (mesh && mesh->mesh && !mesh->skin && !mesh->saber) {
        const glm::mat4 transform = glm::translate(position) * node.absoluteTransform();
        const auto &vertices = mesh->mesh->vertices();
        for (const auto &face : mesh->mesh->faces()) {
            MinigameFace corners;
            std::transform(face.vertices.begin(), face.vertices.end(), corners.begin(), [&](uint16_t vertex) {
                return glm::vec3(transform * glm::vec4(vertices[vertex].position, 1.0f));
            });
            faces.push_back(corners);
        }
    }
    for (const auto &child : node.children()) {
        addMinigameFaces(*child, position, faces);
    }
}

} // namespace

bool Game::startSwoopRace() {
    if (_minigameSession || !_module || !_module->area()) {
        return false;
    }
    auto area = _module->area();
    if (!area->hasMinigame() || area->miniGame().type != MinigameType::SwoopRace) {
        return false;
    }
    const MinigameSpec &spec = area->miniGame();

    auto host = std::make_unique<GameMinigameHost>(*_scriptRunner, _swoopRace);
    auto session = std::make_unique<MinigameSession>(*host);
    session->setTSL(isTSL());

    // Tracks and obstacles are placed by the area layout.
    auto layout = _services.resource.layouts.get(area->name());
    auto trackFor = [&](const std::string &resRef) {
        glm::vec3 placement(0.0f);
        if (layout) {
            if (auto track = layout->findTrackByName(resRef)) {
                placement = track->get().position;
            }
        }
        auto model = resRef.empty() ? nullptr : _services.resource.models.get(resRef);
        std::optional<MinigameTrack> track;
        if (model) {
            track = buildMinigameTrack(*model, placement);
        }
        return track ? std::move(*track) : MinigameTrack::fixed(placement);
    };
    MinigameTrack playerTrack = trackFor(spec.player.trackResRef);
    std::vector<MinigameTrack> enemyTracks;
    for (const auto &enemy : spec.enemies) {
        enemyTracks.push_back(trackFor(enemy.trackResRef));
    }
    std::vector<MinigameSession::ObstaclePlacement> obstacles;
    if (layout) {
        for (const auto &obstacle : layout->obstacles) {
            auto model = _services.resource.models.get(obstacle.name);
            if (!model) {
                continue;
            }
            MinigameSession::ObstaclePlacement placement;
            placement.name = model->name();
            placement.modelResRef = obstacle.name;
            placement.position = obstacle.position;
            if (auto hitbump = model->getNodeByNameRecursive("hitbump")) {
                addMinigameFaces(*hitbump, placement.position, placement.hitbump);
            }
            obstacles.push_back(std::move(placement));
        }
    }
    session->load(spec, std::move(playerTrack), std::move(enemyTracks), std::move(obstacles));

    // Every actor is a registered object: the scripts see it as OBJECT_SELF
    // and DelayCommand queues on it.
    std::vector<std::shared_ptr<Object>> objects;
    for (size_t i = 0; i < session->actors().size(); ++i) {
        auto object = newObject<MinigameObject>(kSceneMain, *this, _services);
        object->setTag(session->actors()[i].name);
        session->setObjectId(i, object->id());
        objects.push_back(std::move(object));
    }

    auto camera = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    if (camera) {
        camera->stopMovement();
    }
    _minigameInput = MinigameInput();
    if (!_swoopRace.start(*session, spec, camera)) {
        for (auto &object : objects) {
            unregisterRuntimeObject(object);
        }
        error("swoop: the race view failed to start", LogChannel::Game);
        return false;
    }

    _minigameHost = std::move(host);
    _minigameSession = std::move(session);
    _minigameObjects = std::move(objects);

    _savedCameraType = _cameraType;
    _cameraType = CameraType::FirstPerson;
    setRelativeMouseMode(false);
    changeScreen(Screen::SwoopRace);

    // The race owns the party now: drop what it had queued, and hide it. The
    // swoop entry dialogue queues a walk-off on the player; left in place it
    // would sit in front of the actions the post-race scripts queue.
    for (auto &member : _party.members()) {
        if (member.creature) {
            member.creature->teardownActions();
        }
    }
    setPartyVisible(false);

    debug(LogChannel::Game, "swoop: started module=%s actors=%zu enemies=%d obstacles=%d models=%zu",
          _module->name(), _minigameSession->actors().size(),
          _minigameSession->enemyCount(), _minigameSession->obstacleCount(), _swoopRace.modelCount());

    // The creation scripts last: they may already use the view.
    _minigameSession->start();
    return true;
}

void Game::endSwoopRace() {
    if (!_minigameSession) {
        return;
    }
    debug(LogChannel::Game, "swoop: ended updates=%llu scripts=%zu",
          static_cast<unsigned long long>(_minigameSession->tickCount()), _minigameSession->scriptsRun());
    _swoopRace.stop();
    for (auto &object : _minigameObjects) {
        unregisterRuntimeObject(object);
    }
    _minigameObjects.clear();
    _minigameSession.reset();
    _minigameHost.reset();
    _minigameInput = MinigameInput();
    if (_motionBlurPrograms == 0) {
        setSpeedBlur(false);
    }
    _cameraType = _savedCameraType;
    setRelativeMouseMode(_cameraType == CameraType::FirstPerson);
    setPartyVisible(true);
}

void Game::tickSwoopRace(float dt) {
    if (!_minigameSession) {
        return;
    }
    auto session = _minigameSession.get();
    _swoopRace.publishSteering(dt);
    session->update(dt, _minigameInput);
    // The update has acted on one press of each, unless no time passed in it.
    if (dt > 0.0f) {
        for (int *presses : {&_minigameInput.fire, &_minigameInput.accelerate, &_minigameInput.brake}) {
            *presses = std::max(0, *presses - 1);
        }
    }
    // A script may have ended the race.
    if (_minigameSession.get() != session) {
        return;
    }
    // The minigame objects' own action queues: the delayed commands the slot
    // scripts schedule run here.
    auto objects = _minigameObjects;
    for (auto &object : objects) {
        object->update(dt);
        if (_minigameSession.get() != session) {
            return;
        }
    }
    _swoopRace.update(dt);
}

void Game::setPartyVisible(bool visible) {
    for (auto &member : _party.members()) {
        if (member.creature) {
            member.creature->setVisible(visible);
        }
    }
}

void Game::openTurret() {
    if (_turret.isActive()) {
        _console.printLine("turret: already running");
        return;
    }
    if (!_module || !_module->area()) {
        _console.printLine("turret: no module loaded");
        return;
    }
    auto area = _module->area();
    if (!area->hasMinigame() || area->miniGame().type != MinigameType::Turret) {
        _console.printLine("turret: current area has no turret minigame");
        return;
    }

    const auto &mg = area->miniGame();
    auto camera = area->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    if (camera) {
        camera->stopMovement();
    }

    _savedCameraType = _cameraType;
    if (!_turret.start(mg, camera, area->name())) {
        _console.printLine("turret: failed to start (see log)");
        return;
    }

    _cameraType = CameraType::FirstPerson;
    changeScreen(Screen::Turret);

    // Every started session is a lifecycle session. A session started in
    // place, or on arrival with none scheduled, captures no origin, and
    // leaving it leaves the player where they are. A scheduled one overwrites
    // this with the origin the transition captured.
    _turretLifecycle = MinigameLifecycle();
    _turretLifecycle.active = true;

    // The minigame owns the party now; drop any actions queued before entry so
    // they do not survive the module transitions (mirrors the swoop entry).
    for (auto &member : _party.members()) {
        if (member.creature) {
            member.creature->teardownActions();
        }
    }

    // The turret actor represents the player while the minigame runs. Restore normal party
    // visibility on exit.
    setPartyVisible(false);

    auto player = _turret.player();
    debug(LogChannel::Game, "turret: started track=%s anchor=%s models=%zu banks=%zu enemies=%zu obstacles=%zu hp=%d camfov=%.0f clip=[%.2f,%.0f]",
          mg.player.trackResRef,
          _turret.anchorSource(),
          mg.player.models.size(),
          (player ? player->gunBanks.size() : 0),
          _turret.listedEnemies().size(),
          _turret.listedObstacles().size(),
          (player ? player->hitPoints : 0),
          mg.cameraViewAngle,
          _turret.nearClip(),
          _turret.farClip());
    debug(LogChannel::Game, "turret: camera mount=%s hook=%s eyeOffset=[%.3f,%.3f,%.3f] rotate=%d",
          (mg.player.cameraResRef.empty() ? "<none>" : mg.player.cameraResRef),
          (_turret.haveCameraHook() ? "camerahook" : "<missing>"),
          _turret.cameraHookOffset().x,
          _turret.cameraHookOffset().y,
          _turret.cameraHookOffset().z,
          static_cast<int>(mg.player.cameraRotate));
    const auto &motion = _turret.motion();
    debug(LogChannel::Game, "turret: aim offset=[%.1f,%.1f,%.1f] origin=[%.1f,%.1f,%.1f] tunnel=[%.1f,%.1f,%.1f]..[%.1f,%.1f,%.1f] infinite=[%.0f,%.0f,%.0f]",
          motion.offset().x, motion.offset().y, motion.offset().z,
          motion.origin().x, motion.origin().y, motion.origin().z,
          motion.tunnelNegative().x, motion.tunnelNegative().y, motion.tunnelNegative().z,
          motion.tunnelPositive().x, motion.tunnelPositive().y, motion.tunnelPositive().z,
          motion.tunnelInfinite().x, motion.tunnelInfinite().y, motion.tunnelInfinite().z);
}

// A turret area entered with no turret scheduled, and no turret session
// under way, starts its turret with no origin to go back to.
void Game::startScheduledTurret() {
    if (!_pendingTurret.active) {
        auto area = _module ? _module->area() : nullptr;
        if (area && area->hasMinigame() && area->miniGame().type == MinigameType::Turret && !_turret.isActive() &&
            !_turretLifecycle.active) {
            openTurret();
        }
        return;
    }
    PendingTurretRequest request = _pendingTurret;
    openTurret();
    if (!_turret.isActive()) {
        abandonPendingTurret("turret failed to start");
        return;
    }
    _pendingTurret = PendingTurretRequest();
    _turretLifecycle.haveOrigin = request.haveOrigin;
    _turretLifecycle.originModule = request.originModule;
    _turretLifecycle.originPosition = request.originPosition;
    _turretLifecycle.originFacing = request.originFacing;
    debug(LogChannel::Game, "turret: lifecycle start origin=%s target=%s", request.originModule, request.targetModule);
}

void Game::closeTurret() {
    if (!_turret.isActive()) {
        debug("turret: closeTurret called but turret not active", LogChannel::Game);
        return;
    }
    _turret.stop();
    setPartyVisible(true);
    _cameraType = _savedCameraType;
    setRelativeMouseMode(_cameraType == CameraType::FirstPerson);
    openInGame();
    // A turret that ends where it stands leaves play the keys; one that goes
    // back to its origin takes the origin's at the arrival.
    setInputClass(InputClass::Play);
    debug("turret: stopped (party restored, camera reset)", LogChannel::Game);
}

void Game::exitTurret() {
    // Escape / stopturret entry point. If a lifecycle session is in progress,
    // return to the origin module; otherwise just stop the dev session in place.
    if (_turretLifecycle.active) {
        finishTurretLifecycle();
    } else if (_pendingTurret.active) {
        // Scheduled but never started: drop the request rather than leaving it
        // to fire on a later transition into the same module.
        abandonPendingTurret("cancelled");
    } else {
        closeTurret();
    }
}

void Game::returnToLifecycleOrigin(const std::string &module,
                                   bool haveOrigin,
                                   const glm::vec3 &position,
                                   float facing) {
    if (module.empty()) {
        return;
    }
    releaseInputOnModuleEntry();
    loadModule(module);
    if (!haveOrigin) {
        return;
    }
    auto mod = _module;
    if (!mod || !mod->area()) {
        return;
    }
    auto leader = _party.getLeader();
    if (!leader) {
        return;
    }
    leader->setPosition(position);
    leader->setFacing(facing);
    mod->area()->determineObjectRoom(*leader);
    mod->area()->onPartyLeaderMoved(/*roomChanged=*/true);
}

void Game::abandonPendingTurret(const std::string &reason) {
    if (!_pendingTurret.active) {
        return;
    }
    PendingTurretRequest request = _pendingTurret;
    _pendingTurret = PendingTurretRequest();
    _console.printLine(str(boost::format("turret: lifecycle aborted (%s), returning to origin=%s")
                           % reason % request.originModule));
    returnToLifecycleOrigin(request.originModule,
                            request.haveOrigin,
                            request.originPosition,
                            request.originFacing);
}

void Game::finishTurretLifecycle() {
    // Repeated calls are no-ops: the session is cleared below before anything
    // else runs, so the return cannot be scheduled twice for one session.
    if (!_turretLifecycle.active) {
        return;
    }
    // Capture and clear the session first so the upcoming module load does not
    // re-enter this path.
    MinigameLifecycle session = _turretLifecycle;
    _turretLifecycle = MinigameLifecycle();

    closeTurret();

    // Without a captured origin there is nowhere to go back to.
    if (session.originModule.empty()) {
        debug("turret: no origin module, staying put", LogChannel::Game);
        return;
    }
    returnToLifecycleOrigin(session.originModule,
                            session.haveOrigin,
                            session.originPosition,
                            session.originFacing);
    debug(LogChannel::Game, "turret: finished returning=%s", session.originModule);
}

/**
 * The script the in-game menu runs as it opens. It decides what the map's
 * return button offers: whether it is shown, its label and its question.
 */
static constexpr char kInGameMenuOpenScript[] = "k_sup_guiopen";
/** The script the in-game menu runs as it shows a new page. */
static constexpr char kInGameMenuPageScript[] = "k_pend_screenchg";

void Game::openInGameMenu(InGameMenuTab tab) {
    // A page the menu does not offer leaves the screen as it is.
    if (!_inGame->offers(tab)) {
        return;
    }
    // The menu runs its opening script with no caller when it opens over the
    // game, not when it moves between pages, and before any page reads what
    // the script sets.
    const bool opening = _screen != Screen::InGameMenu;
    if (opening) {
        _scriptRunner->run(kInGameMenuOpenScript);
    }
    openInGameMenuPage(tab);
    // The page it comes up on runs the page script, and it comes up with the
    // sound of a panel added.
    if (opening) {
        onInGameMenuPageChanged();
        _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
    }
}

void Game::openInGameMenuPage(InGameMenuTab tab) {
    // The menu takes the release of a key held as it opens.
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    // The menus end the choice of a party member to use an item on.
    cancelPartyItemTarget();
    _inGame->open(tab);
    changeScreen(Screen::InGameMenu);
    setInputClass(InputClass::Menu);
}

void Game::onInGameMenuPageChanged() {
    _scriptRunner->run(kInGameMenuPageScript);
}

void Game::openContainer(const std::shared_ptr<Object> &container) {
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _container->open(container);
    // The pointer goes to the middle of the OK button as the screen opens,
    // and back where it was as the screen closes.
    if (_screen != Screen::Container) {
        _containerPointerReturn = _container->pointAtControl("BTN_OK");
    }
    // The screen pauses the area unless a conversation is under way.
    _containerPausesArea = !_dialogUnderWay;
    if (_screen != Screen::Container) {
        // The screen shows one container at a time: one waiting under a
        // station goes, and the station closes to what was under it.
        for (auto &[station, underneath] : _stationReturnScreens) {
            if (underneath == Screen::Container) {
                underneath = screenUnderContainer();
            }
        }
        _containerUnderneath = _screen;
    }
    changeScreen(Screen::Container);
    setInputClass(InputClass::Menu);
}

Game::Screen Game::screenUnderContainer() const {
    if (_stationReturnScreens.count(_containerUnderneath) > 0) {
        return _containerUnderneath;
    }
    const bool conversation = _containerUnderneath == Screen::Conversation && _conversation && _conversation->isRunning();
    return conversation ? Screen::Conversation : gameplayScreen();
}

// Closing gives play the keys, over a conversation too for the rest of it;
// outside one, a running minigame takes them. A station keeps the menus'.
void Game::closeContainerScreen() {
    const Screen underneath = screenUnderContainer();
    if (isStationScreen(underneath)) {
        _container->clearSelection();
        returnContainerPointer();
        changeScreen(underneath);
        return;
    }
    if (isContainerOverConversation()) {
        changeScreen(Screen::Conversation);
        setInputClass(InputClass::Play);
        return;
    }
    // A station under another screen the container covered, such as a store,
    // goes with that screen.
    closeStations();
    openInGame();
    setInputClass(returningInputClass());
}

// A container closed from outside its screen leaves everything in it to the
// controlled creature.
void Game::closeContainer(const Object &container) {
    if (_screen == Screen::Container && _container->displays(container)) {
        _container->closeTakingAll();
    }
}

void Game::openStore(const std::shared_ptr<Store> &store, const std::shared_ptr<Creature> &shopper) {
    if (!_module || _screen == Screen::InGameMenu || _dialogUnderWay || !_storeGUI) {
        return;
    }
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _storeGUI->open(store, shopper);
    if (_screen != Screen::Store) {
        _storeUnderneath = _screen;
    }
    changeScreen(Screen::Store);
    setInputClass(InputClass::Menu);
    _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
    endBark();
}

void Game::closeStore() {
    if (_storeUnderneath == Screen::InGame) {
        openInGame();
    } else {
        changeScreen(_storeUnderneath);
    }
    setInputClass(returningInputClass());
}

// Party selection opens over what is shown, a conversation included, which
// waits under it. None opens while the player controls a companion, or over
// one already open, nor, unless a script opens it, in an area that cannot be
// left. It needs an area, as the games need the player to be in one: the
// checks of whether the party may change read it. One a script opens comes up
// with the sound of a panel coming up.
void Game::openPartySelection(const PartySelectionContext &ctx) {
    if (_screen == Screen::PartySelection || _party.controlledNpc() != kNpcPlayer || !_module || !_module->area()) {
        return;
    }
    if (!ctx.openedByScript && _module->area()->isUnescapable()) {
        return;
    }
    if (ctx.openedByScript) {
        _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
    }
    stopMovement();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _partySelect->prepare(ctx);
    _partySelectionUnderneath = _screen;
    changeScreen(Screen::PartySelection);
    setInputClass(InputClass::Menu);
}

// The screen party selection was opened over comes back, or the world when
// that was a conversation that has ended meanwhile. Play, or a running
// minigame, has the keys back, over a conversation that comes back too for the
// rest of it. The in-game menu's party page closes the menu.
void Game::closePartySelection() {
    if (_screen != Screen::PartySelection) {
        openInGame();
        return;
    }
    const Screen underneath = _partySelectionUnderneath;
    returnToScreen(underneath);
    // Play, or a running minigame, takes the input back, also under a
    // conversation the selection covered. A menu it was opened over keeps it.
    if (underneath == Screen::InGame || underneath == Screen::Conversation || underneath == Screen::Turret ||
        underneath == Screen::SwoopRace) {
        setInputClass(returningInputClass());
    }
}

bool Game::isPartySelectionRealized(
    const std::vector<int> &selectedNpcs) const {
    if (!_module || !_module->area()) {
        return false;
    }
    const auto &area = *_module->area();
    std::array<bool, Party::kMaxNpcCount> requested {};
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        if (!_party.isRosterIdentityValid(identity) || requested[npc]) {
            return false;
        }
        requested[npc] = true;
    }

    std::array<bool, Party::kMaxNpcCount> realized {};
    for (const auto &member : _party.members()) {
        if (member.npc == kNpcPlayer) {
            continue;
        }
        const RosterIdentity identity {RosterKind::Npc, member.npc};
        if (!_party.isRosterIdentityValid(identity) ||
            !requested[member.npc] || realized[member.npc] ||
            !member.creature) {
            return false;
        }
        auto bound = _party.rosterCreature(identity);
        if (bound != member.creature ||
            !isRuntimeObjectLive(*bound) ||
            area.isObjectPendingDestruction(*bound) ||
            !area.isObjectResident(*bound)) {
            return false;
        }
        realized[member.npc] = true;
    }

    return realized == requested;
}

bool Game::reconcilePartySelection(
    const std::vector<int> &selectedNpcs) {
    if (!_module || !_module->area()) {
        warn("Party selection: no active Area", LogChannel::Game);
        return false;
    }

    std::array<bool, Party::kMaxNpcCount> requested {};
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        if (!_party.isRosterIdentityValid(identity) || requested[npc] ||
            !_party.isRosterAvailable(identity)) {
            warn("Party selection: NPC is not available: " +
                     std::to_string(npc),
                 LogChannel::Game);
            return false;
        }
        requested[npc] = true;
    }
    if (isPartySelectionRealized(selectedNpcs)) {
        return true;
    }

    auto area = _module->area();

    // A queued representation remains live and Area-resident until the next
    // update, but it cannot satisfy a selection which must survive that
    // update. Drop only its exact roster binding so detached Party state can
    // materialize a new incarnation. The queued destruction remains aimed at
    // the obsolete object and cannot clear the replacement binding.
    for (int npc : selectedNpcs) {
        const RosterIdentity identity {RosterKind::Npc, npc};
        auto bound = _party.rosterCreature(identity);
        if (bound &&
            (!isRuntimeObjectLive(*bound) ||
             area->isObjectPendingDestruction(*bound))) {
            _party.clearRosterCreature(identity, bound.get());
        }
    }

    // The creature under control when the selection is accepted perceives
    // each companion the selection brings in: in KotOR the player character,
    // who took the lead when the selection opened.
    const auto viewer = _party.getLeader();
    const auto currentMembers = _party.members();
    bool leadHandedBack = false;
    for (const auto &member : currentMembers) {
        // The actor standing in for the player character is not a follower,
        // and a follower whose creature was destroyed is not on the screen to
        // be deselected: it keeps its place.
        if (member.creature && member.npc != kNpcPlayer && member.npc != _party.controlledNpc() &&
            (member.npc < 0 ||
             member.npc >= static_cast<int>(requested.size()) ||
             !requested[member.npc])) {
            // In TSL the player character takes the lead back before the
            // first deselected companion leaves.
            if (isTSL() && !leadHandedBack) {
                _party.leadWithPlayerCharacter();
                leadHandedBack = true;
            }
            // A deselected companion leaves the party as any removed member
            // does: its effects are cleared, its puppet dismissed and its
            // record saved. Its creature goes with the screen.
            _party.removeMember(member.npc, true);
        }
    }

    // The party keeps its controlled character, or the place of one no longer
    // there, and its remaining companions where they stand; a selected
    // companion not travelling with it joins at the end.
    for (int npc : selectedNpcs) {
        // A follower whose creature was destroyed cannot join again.
        if (_party.isMember(npc) || _party.isFollower(npc)) {
            continue;
        }
        auto member = _party.getAvailableMember(npc, true);
        if (member) {
            _party.spawnIntoPlayerFaction(*member);
            // A companion newly brought in drops its actions, commandable or not.
            const bool kept = std::any_of(currentMembers.begin(), currentMembers.end(),
                                          [npc](const Party::Member &current) { return current.npc == npc; });
            if (!kept) {
                member->clearAllActions(true, true);
            }
            // A companion brought in catches up with the party's experience.
            _party.catchUpExperience(npc, *member);
        }
        if (!member || !_party.addMember(npc, member)) {
            warn("Party selection: could not realize NPC: " +
                     std::to_string(npc),
                 LogChannel::Game);
            return false;
        }
        // A companion joining takes up the alignment its influence gives.
        member->recomputeInfluenceAlignment();
        viewer->perceiveAtOnce(member);
    }

    area->repositionParty();
    return isPartySelectionRealized(selectedNpcs);
}

std::shared_ptr<Creature> Game::spawnPuppet(int puppet, const glm::vec3 &position, float facing) {
    const bool loaded = !_party.getAvailablePuppet(puppet);
    auto creature = _party.getAvailablePuppet(puppet, true);
    auto area = _module ? _module->area() : nullptr;
    if (!creature || !area) {
        return nullptr;
    }
    // A spawned puppet drops its actions, commandable or not. It counts as a
    // puppet only once it joins the party.
    creature->clearAllActions(true, true);
    creature->setPosition(area->partySpawnPosition(position, *creature));
    creature->setFacing(facing);
    // A puppet made from its record with no hit points left stands up, and
    // can be raised.
    if (loaded && creature->currentHitPoints() <= 0) {
        creature->setRaiseable(true);
        creature->applyEffect(newEffect<ResurrectionEffect>(0), DurationType::Instant);
    }
    area->landObject(*creature);
    const bool alreadyResident = std::find(
        area->objects().begin(), area->objects().end(), creature) !=
        area->objects().end();
    if (!alreadyResident) {
        area->add(creature);
    } else if (!creature->isDead()) {
        // One already standing here leaves the area and comes back, which
        // the area hears as an exit.
        area->signalExited(*creature);
    }
    return creature;
}

bool Game::openSaveLoad(SaveLoadMode mode) {
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _saveLoad->setMode(mode);
    _saveLoad->refresh();
    // With no saves to load the screen closes as it opens, and says so.
    if (detail::closesEmptyList(mode, _saveLoad->savedGameCount())) {
        showNoSavedGamesMessage();
        return false;
    }
    changeScreen(Screen::SaveLoad);
    return true;
}

void Game::showNoSavedGamesMessage() {
    showMessagePopup(_services.resource.strings.getText(kStrRefNoSavedGames));
}

bool Game::canPanelTakeScreenFrom(Screen screen) {
    switch (screen) {
    case Screen::None:
    case Screen::InGame:
        return true;
    default:
        // Every other screen owns the whole display and has somewhere of its
        // own to return to. Taking it over would strand it.
        return false;
    }
}

bool Game::isTravelScriptRunning() const {
    return _runningReturnScript || (_galaxyMap && _galaxyMap->isRunningTravelScript());
}

bool Game::isTransitionScriptRunning() const {
    return isTravelScriptRunning() || (_partySelect && _partySelect->isRunningExitScript());
}

static constexpr char kReturnToBaseScript[] = "k_sup_gohawk";

void Game::returnToBase() {
    openInGame();
    // KotOR runs the script with no caller.
    _runningReturnScript = true;
    _scriptRunner->run(kReturnToBaseScript, 0);
    _runningReturnScript = false;
}

// The galaxy map takes the menus' input class.
void Game::openGalaxyMap(int initialPlanet) {
    if (!canPanelTakeScreenFrom(_screen) || _dialogUnderWay || _menusHaveInput) {
        return;
    }
    if (isTravelScriptRunning()) {
        // The travel script this panel dispatched must not reopen it.
        return;
    }
    const bool opened = openPanelScreen(_galaxyMap, Screen::GalaxyMap, [initialPlanet](GalaxyMap &map) {
        // The panel decides what the routine's planet means: K2 has to record
        // where the party already is before anything can move the selection.
        map.prepare(initialPlanet);
    });
    // The map opens with the sound of a panel coming up, and takes the menus'
    // input class.
    if (opened) {
        _services.game.guiSounds.play(_services.game.guiSounds.getPanelAdded());
        endBark();
        setInputClass(InputClass::Menu);
    }
}

// A workbench is also opened from a conversation, which waits under it.
void Game::openUpgradeScreen(UpgradeScreenRequest request) {
    // Each opening makes the workbench afresh; one already open is left as it is.
    if (_stationReturnScreens.count(Screen::UpgradeSelection) == 0) {
        _upgradeSelection.reset();
    }
    openStationScreen(_upgradeSelection, Screen::UpgradeSelection, [&request](UpgradeSelectionGUI &workbench) {
        workbench.open(std::move(request));
    });
}

void Game::openLabStation(std::shared_ptr<Creature> character) {
    openStationScreen(_labStation, Screen::LabStation, [&character](LabStationPanel &station) {
        station.open(character);
    });
}

// Play, or a running minigame, takes the input back as a station closes.
void Game::closeStation(Screen station) {
    auto found = _stationReturnScreens.find(station);
    // A station closed already has nothing to return to.
    if (found == _stationReturnScreens.end()) {
        return;
    }
    const Screen underneath = found->second;
    _stationReturnScreens.erase(found);
    // The message boxes held under it come back with the screen.
    if (!isStationScreen(underneath)) {
        releasePopupsUnderStation();
    }
    if (auto gui = getScreenGUI()) {
        gui->clearSelection();
    }
    // The covered screen comes back as it was left. A conversation that a
    // reply's script ended under the station is gone, and play takes its
    // place.
    const bool conversationGone = underneath == Screen::Conversation && !_conversation->isRunning();
    if (underneath == Screen::InGame || conversationGone) {
        _runtimeSessionPlayable = static_cast<bool>(_module);
        _screen = Screen::InGame;
    } else {
        _screen = underneath;
    }
    setInputClass(returningInputClass());
}

void Game::closeStations() {
    const bool workbenchOpen = _stationReturnScreens.count(Screen::UpgradeSelection) > 0;
    while (_stationReturnScreens.count(_screen) > 0) {
        closeStation(_screen);
    }
    _stationReturnScreens.clear();
    releasePopupsUnderStation();
    // An item left on the workbench would be lost with it.
    if (workbenchOpen) {
        _upgradeSelection->cancelUpgrade();
    }
}

bool Game::holdsConversation() const {
    return pausesWorld(_screen, _containerPausesArea);
}

bool Game::playPazaak(
    int opponentDeck,
    std::string continuationScript,
    int maximumWager,
    bool tutorialRequested,
    const std::shared_ptr<Object> &opponent) {

    if (!opponent) {
        return false;
    }

    PazaakSessionParams params;
    params.opponentDeck = opponentDeck;
    params.continuationScript = std::move(continuationScript);
    params.maximumWager = maximumWager;
    params.tutorialRequested = tutorialRequested;
    params.opponentId = opponent->id();
    params.opponentName = opponent->name().empty() ? opponent->tag() : opponent->name();
    // TSL shows a creature opponent's name with its actions hidden, resolved
    // for the opponent.
    if (auto creature = std::dynamic_pointer_cast<Creature>(opponent); creature && isTSL()) {
        params.opponentName = substituteLogTokens(std::move(params.opponentName), *creature);
    }

    // A match always plays with the cards the player actually owns, read
    // from PARTYTABLE.res. Only the developer command uses temporary cards.
    if (!_party.hasValidPazaakData()) {
        error("Unable to start Pazaak: PARTYTABLE.res has no valid Pazaak data", LogChannel::Game);
        return false;
    }
    const int cardTypes = static_cast<int>(isTSL() ? Party::kK2PazaakCardTypes : Party::kK1PazaakCardTypes);
    std::array<std::optional<size_t>, Party::kMaxPazaakCardTypes> collectionIndex;
    const auto &counts = _party.pazaakCardCounts();
    size_t ownedCards = 0;
    for (int cardId = 0; cardId < cardTypes; ++cardId) {
        if (counts[cardId] == 0) {
            continue;
        }
        auto definition = getPazaakCardDefinition(cardId, isTSL());
        if (!definition) {
            error("Unable to start Pazaak: invalid player collection card ID", LogChannel::Game);
            return false;
        }
        collectionIndex[cardId] = params.collection.size();
        params.collection.push_back(
            {*definition, static_cast<size_t>(counts[cardId]), cardId});
        ownedCards += static_cast<size_t>(counts[cardId]);
    }
    if (ownedCards < pazaak::kSideDeckSize) {
        error("Unable to start Pazaak: player owns fewer than ten side-deck cards", LogChannel::Game);
        return false;
    }

    const auto &savedSideDeck = _party.pazaakSideDeck();
    if (std::all_of(savedSideDeck.begin(), savedSideDeck.end(), [](int id) {
            return id >= 0;
        })) {
        for (int cardId : savedSideDeck) {
            if (cardId >= cardTypes || !collectionIndex[cardId]) {
                error("Unable to start Pazaak: saved side deck is not owned", LogChannel::Game);
                return false;
            }
            params.initialChosenCards.push_back(*collectionIndex[cardId]);
        }
    }

    if (_pazaakOpponentDeckOverride) {
        params.opponentSideDeck = _pazaakOpponentDeckOverride;
    } else {
        try {
            auto decks = _services.resource.twoDas.get("pazaakdecks");
            if (!decks) {
                error("Unable to start Pazaak: pazaakdecks.2da is missing", LogChannel::Resources);
                return false;
            }
            params.opponentSideDeck = loadPazaakOpponentDeck(*decks, opponentDeck, isTSL());
        } catch (const std::exception &e) {
            error("Unable to read pazaakdecks.2da: " + std::string(e.what()), LogChannel::Resources);
            return false;
        }
        if (!params.opponentSideDeck) {
            error("Unable to start Pazaak: invalid opponent deck row in pazaakdecks.2da", LogChannel::Resources);
            return false;
        }
    }
    return startPazaakFlow(std::move(params), false);
}

bool Game::startDevelopmentPazaak(std::string opponentName, int maximumWager) {
    PazaakSessionParams params;
    params.opponentDeck = 0;
    params.maximumWager = maximumWager;
    params.opponentName = opponentName.empty() ? "Pazaak Opponent" : std::move(opponentName);
    // The developer route never touches save-owned cards or credits: it uses a
    // temporary, title-appropriate collection and opponent deck only.
    if (isTSL()) {
        params.collection = PazaakSession::makeDebugCollection(true);
        params.opponentSideDeck = PazaakSession::makeDebugOpponentSideDeck(true);
        // Deterministic showcase deck covering every KotOR II family. The first
        // four entries become the opening hand: a Value Change card, a
        // sign-selectable card, a fixed card and a non-switchable special.
        params.initialChosenCards = PazaakSession::specialCardShowcaseSelection();
        _pazaakShowcaseHands = true;
    } else {
        params.collection = PazaakSession::makeDebugCollection(false);
        params.opponentSideDeck = PazaakSession::makeDebugOpponentSideDeck(false);
    }
    return startPazaakFlow(std::move(params), true);
}

bool Game::startPazaakFlow(
    PazaakSessionParams params,
    bool developmentLaunch) {

    if (_pazaakSession) {
        return false;
    }

    _pazaakOriginScreen = _screen;
    _pazaakDevelopmentLaunch = developmentLaunch;
    _pazaakSelectionPersisted = false;
    _pazaakSettlementApplied = false;
    _pazaakOpponentEventElapsed = 0.0f;
    _pazaakStepWasDue = false;
    _pazaakBoxes.clear();
    _pazaakBoxShown = false;
    _pazaakBoxesHeld = false;
    _pazaakTutorial = {};
    params.availableCredits = _party.gold();
    params.paceAutomaticDraws = _pazaakPaceAutomaticDraws;
    params.standWhenAhead = isTSL();
    if (auto player = _party.player()) {
        params.playerName = player->name();
    }

    auto playerSelector = _pazaakPlayerHandSelector
                              ? _pazaakPlayerHandSelector
                              : (_pazaakShowcaseHands
                                     ? showcasePazaakHandSelector()
                                     : PazaakSession::HandSelector(randomPazaakHandSelection));
    auto opponentSelector = _pazaakOpponentHandSelector
                                ? _pazaakOpponentHandSelector
                                : PazaakSession::HandSelector(randomPazaakHandSelection);
    auto mainDeckFactory = _pazaakMainDeckFactory
                               ? _pazaakMainDeckFactory
                               : PazaakSession::MainDeckFactory(randomPazaakMainDeck);
    pazaak::Participant firstParticipant =
        randomInt(0, 1) == 0 ? pazaak::Participant::One : pazaak::Participant::Two;
    auto firstParticipantSelector = _pazaakFirstParticipantSelector
                                        ? _pazaakFirstParticipantSelector
                                        : PazaakSession::FirstParticipantSelector(
                                              [firstParticipant](size_t setIndex) {
                                                  bool useInitial = setIndex % 2 == 0;
                                                  if (useInitial) {
                                                      return firstParticipant;
                                                  }
                                                  return firstParticipant == pazaak::Participant::One
                                                             ? pazaak::Participant::Two
                                                             : pazaak::Participant::One;
                                              });

    try {
        _pazaakSession = std::make_unique<PazaakSession>(
            std::move(params),
            std::move(playerSelector),
            std::move(opponentSelector),
            std::move(mainDeckFactory),
            std::move(firstParticipantSelector));
    } catch (const std::exception &e) {
        error("Unable to create Pazaak session: " + std::string(e.what()), LogChannel::Game);
        releasePazaakFlow(true);
        return false;
    }

    if (!loadPazaakGUIs()) {
        releasePazaakFlow(true);
        return false;
    }

    if (_module && _module->area()) {
        stopMovement();
    }
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    if (_pazaakSession->screen() == PazaakFlowScreen::Wager) {
        // The wager is asked over the side deck, which shows beneath it.
        if (_pazaakSetup) {
            _pazaakSetup->refresh();
        }
        if (_pazaakWager) {
            _pazaakWager->refresh();
        }
        changeScreen(Screen::PazaakWager);
        beginPazaakInput();
    } else {
        showPazaakSetup();
    }
    return true;
}

bool Game::loadPazaakGUIs() {
    if (_pazaakGuiLoadOverride) {
        _pazaakGUIsReady = _pazaakGuiLoadOverride();
        return _pazaakGUIsReady;
    }

    _pazaakWager = tryLoadGUI<PazaakWagerGUI>();
    _pazaakSetup = tryLoadGUI<PazaakSetupGUI>();
    _pazaakBoard = tryLoadGUI<PazaakBoardGUI>();
    _pazaakGUIsReady = _pazaakWager && _pazaakSetup && _pazaakBoard;
    if (!_pazaakGUIsReady) {
        _pazaakWager.reset();
        _pazaakSetup.reset();
        _pazaakBoard.reset();
    }
    return _pazaakGUIsReady;
}

// The tutorial's buttons and pages, the same in both games.
static constexpr int kPazaakContinueStrRef = 38623;
static constexpr int kPazaakBackStrRef = 38624;
static constexpr int kPazaakQuitTutorialStrRef = 38625;
static constexpr int kPazaakCancelStrRef = 38626;
static const std::vector<int> kPazaakSideDeckHelp {38627, 38628, 38629};
static const std::vector<int> kPazaakStartHelp {38631, 38632};
static constexpr int kPazaakFirstDrawHelp = 38633;
static const std::vector<int> kPazaakHandHelp {38634, 38635, 38636, 38643, 38644};
static const std::vector<int> kPazaakTurnHelp {38637, 38638, 38639};
static constexpr int kPazaakOpponentTurnHelp = 38645;
static constexpr int kPazaakTwentyHelp = 38646;
static constexpr int kPazaakBustHelp = 38647;
static constexpr int kPazaakNextSetHelp = 38648;
static constexpr int kPazaakMatchOverHelp = 38649;

void Game::showPazaakSetup() {
    if (!_pazaakSession ||
        !_pazaakGUIsReady ||
        _pazaakSession->screen() != PazaakFlowScreen::Setup) {
        return;
    }
    if (_pazaakSetup) {
        _pazaakSetup->refresh();
        _pazaakSetup->placeKeyboard();
    }
    changeScreen(Screen::PazaakSetup);
    beginPazaakInput();
}

// A pazaak match has the keys until it ends, when play, or a running
// minigame, has them (abortPazaak, finishPazaak, which quitPazaak ends in). The
// tutorial introduces the side deck as it first opens, over the wager when one
// is asked; its box finds the match with the keys.
void Game::beginPazaakInput() {
    setInputClass(InputClass::Menu);
    if (!_pazaakTutorial.sideDeck) {
        _pazaakTutorial.sideDeck = true;
        queuePazaakHelp({kPazaakSideDeckHelp});
    }
}

void Game::showPazaakBoard() {
    if (!_pazaakSession ||
        !_pazaakGUIsReady ||
        _pazaakSession->screen() != PazaakFlowScreen::Board ||
        !_pazaakSession->match()) {
        return;
    }
    if (!_pazaakDevelopmentLaunch && !_pazaakSelectionPersisted) {
        Party::PazaakSideDeck selected;
        const auto &collection = _pazaakSession->collection();
        const auto &chosen = _pazaakSession->chosenCards();
        if (chosen.size() != selected.size()) {
            error("Unable to persist Pazaak side deck: selection is incomplete", LogChannel::Game);
            return;
        }
        for (size_t i = 0; i < chosen.size(); ++i) {
            if (chosen[i] >= collection.size() ||
                collection[chosen[i]].persistentId < 0) {
                error("Unable to persist Pazaak side deck: invalid collection mapping", LogChannel::Game);
                return;
            }
            selected[i] = collection[chosen[i]].persistentId;
        }
        _party.setPazaakSideDeck(std::move(selected));
        _pazaakSelectionPersisted = true;
    }
    // The boxes the board's opening brings wait for its screen, which puts
    // away a box shown before it. The tutorial gives the game's object and
    // its sets before the match's first draw.
    _pazaakBoxesHeld = true;
    if (!_pazaakTutorial.start) {
        _pazaakTutorial.start = true;
        queuePazaakHelp({kPazaakStartHelp});
    }
    if (_pazaakBoard) {
        _pazaakBoard->refresh();
    }
    changeScreen(Screen::PazaakBoard);
    _pazaakBoxesHeld = false;
    if (!_pazaakBoxShown || !_confirmPopup || !_confirmPopup->isVisible()) {
        showNextPazaakBox();
    }
    completePazaakIfReady();
}

// Both games end a match quit before the board as lost, for no credits, and
// run its end script.
void Game::quitPazaak() {
    if (!_pazaakSession || _pazaakSession->screen() == PazaakFlowScreen::Board) {
        return;
    }
    _pazaakSettlementApplied = true;
    finishPazaak(PazaakCompletedResult::PlayerForfeited);
}

// The questions and results of pazaak, in TSL's dark gold.
static constexpr int kPazaakQuitStrRef = 42424;
static constexpr int kPazaakForfeitStrRef = 42425;
static const PopupColors kTSLPazaakPopupColors {kTSLColorDarkGold, kTSLColorNewHighlight};

std::optional<PopupColors> Game::pazaakPopupColors() const {
    return isTSL() ? std::optional<PopupColors>(kTSLPazaakPopupColors) : std::nullopt;
}

// Quitting forfeits; a box that cannot be shown leaves no way to ask, so the
// match is quit at once.
void Game::queryPazaakQuit() {
    if (!_pazaakSession || _pazaakSession->screen() == PazaakFlowScreen::Board) {
        return;
    }
    const bool asked = showConfirmPopup(
        _services.resource.strings.getText(kPazaakQuitStrRef),
        [this]() { quitPazaak(); },
        {},
        pazaakPopupColors());
    if (!asked) {
        quitPazaak();
    }
}

// The match can be given up on either participant's turn while a set is
// played; it ends lost at once, with no result box.
bool Game::queryPazaakForfeit() {
    if (!_pazaakSession || _pazaakSession->screen() != PazaakFlowScreen::Board || _pazaakSession->terminal() ||
        _pazaakSession->presentationPending()) {
        return false;
    }
    auto forfeit = [this]() {
        if (_pazaakSession && _pazaakSession->forfeit()) {
            completePazaakIfReady();
        }
    };
    const bool asked = showConfirmPopup(
        _services.resource.strings.getText(kPazaakForfeitStrRef),
        forfeit,
        {},
        pazaakPopupColors());
    if (!asked) {
        forfeit();
    }
    return true;
}

// A box put away without closing, as a change of screen does, no longer
// holds the others back.
void Game::queuePazaakBox(std::function<bool(std::function<void()>)> box) {
    _pazaakBoxes.push_back(std::move(box));
    if (!_pazaakBoxesHeld && (!_pazaakBoxShown || !_confirmPopup || !_confirmPopup->isVisible())) {
        showNextPazaakBox();
    }
}

// Until it shows, no other pazaak box is let out over the box that put it
// aside.
void Game::requeuePazaakBox(std::function<bool(std::function<void()>)> box) {
    _pazaakBoxes.push_front(std::move(box));
    _pazaakBoxShown = true;
}

// A box that cannot be shown is passed over.
void Game::showNextPazaakBox() {
    while (!_pazaakBoxes.empty()) {
        auto box = std::move(_pazaakBoxes.front());
        _pazaakBoxes.pop_front();
        _pazaakBoxShown = true;
        if (box([this]() {
                _pazaakBoxShown = false;
                showNextPazaakBox();
            })) {
            return;
        }
        _pazaakBoxShown = false;
    }
}

void Game::queuePazaakHelp(std::vector<std::vector<int>> groups, std::vector<PazaakHelpPlace> places) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        return;
    }
    queuePazaakBox([this, groups = std::move(groups), places = std::move(places)](std::function<void()> closed) {
        auto help = std::make_shared<PazaakHelp>();
        help->groups = groups;
        help->places = places;
        help->onDone = std::move(closed);
        return showPazaakHelpPage(help, 0);
    });
}

// A run's page that cannot be shown ends it. A page turned to within its
// group turns in the box shown, so the box does not sound again; a group
// is a box of its own.
bool Game::showPazaakHelpPage(const std::shared_ptr<PazaakHelp> &help, size_t page, bool turned) {
    const auto &pages = help->groups[help->group];
    const bool first = help->group == 0 && page == 0;
    auto &strings = _services.resource.strings;
    auto turn = [this, help](size_t to, bool withinGroup) {
        if (!showPazaakHelpPage(help, to, withinGroup) && help->onDone) {
            help->onDone();
        }
    };
    auto next = [this, help, page, turn]() {
        if (page + 1 < help->groups[help->group].size()) {
            turn(page + 1, true);
        } else if (help->group + 1 < help->groups.size()) {
            ++help->group;
            turn(0, false);
        } else if (help->onDone) {
            help->onDone();
        }
    };
    const std::string text(strings.getText(textForDevice(pages[page])));
    bool shown;
    if (page > 0 || (first && help->cancelStrRef >= 0)) {
        auto back = [help, page, turn]() {
            if (page > 0) {
                turn(page - 1, true);
            } else if (help->onCancel) {
                help->onCancel();
            }
        };
        shown = showConfirmPopup(text, next, back, std::nullopt, !turned);
        if (shown) {
            _confirmPopup->setCancelText(strings.getText(page > 0 ? kPazaakBackStrRef : help->cancelStrRef));
        }
    } else {
        shown = showMessagePopup(text, "", next, std::nullopt, !turned);
    }
    if (shown) {
        _confirmPopup->setConfirmText(strings.getText(kPazaakContinueStrRef));
        // A group placed beside a board control keeps that place on each of
        // its pages.
        if (help->group < help->places.size() && _pazaakBoard) {
            const auto &place = help->places[help->group];
            _confirmPopup->placeBeside(place.placement, [this, control = place.control]() -> std::optional<gui::Control::Extent> {
                if (!_pazaakBoard) {
                    return std::nullopt;
                }
                return _pazaakBoard->screenExtentOf(control);
            });
        }
        // Put aside by another box, the page is neither turned nor quit: it
        // shows again once that box has closed.
        _confirmPopup->setOnWithdraw([this, help, page]() {
            requeuePazaakBox([this, help, page](std::function<void()>) { return showPazaakHelpPage(help, page); });
        });
    }
    return shown;
}

void Game::showPazaakResult(int strRef) {
    queuePazaakBox([this, strRef](std::function<void()> closed) { return showPazaakResultBox(strRef, std::move(closed)); });
}

// A result whose set has passed while it waited is not shown. Put aside by
// another box, it shows again once that box has closed.
bool Game::showPazaakResultBox(int strRef, std::function<void()> closed) {
    if (!_pazaakSession || !_pazaakSession->presentationPending()) {
        return false;
    }
    const bool shown = showMessagePopup(
        _services.resource.strings.getText(strRef), "",
        [this, closed]() { followPazaakResult(closed); },
        pazaakPopupColors());
    if (shown) {
        _confirmPopup->setOnWithdraw([this, strRef]() {
            requeuePazaakBox([this, strRef](std::function<void()> closed) {
                return showPazaakResultBox(strRef, std::move(closed));
            });
        });
    }
    return shown;
}

// With the tutorial on, the match's end says so before it comes; between
// sets the player may go on or quit, which ends the match on the sets won.
// The box counts as closed once the board has moved on, so the boxes the
// next set brings wait for it, and before the match ends, whose end script
// may start another match.
void Game::followPazaakResult(std::function<void()> closed) {
    auto finish = [this, closed]() {
        _pazaakBoxesHeld = true;
        if (_pazaakSession && _pazaakSession->finishResultPresentation() && _pazaakBoard) {
            _pazaakBoard->refresh();
        }
        _pazaakBoxesHeld = false;
        closed();
        completePazaakIfReady();
    };
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        finish();
        return;
    }
    auto help = std::make_shared<PazaakHelp>();
    help->onDone = finish;
    if (_pazaakSession->completedResult()) {
        help->groups = {{kPazaakMatchOverHelp}};
    } else {
        help->groups = {{kPazaakNextSetHelp}};
        help->cancelStrRef = kPazaakQuitTutorialStrRef;
        help->onCancel = [this, closed]() {
            const bool quit = _pazaakSession && _pazaakSession->quitBetweenSets();
            closed();
            if (quit) {
                completePazaakIfReady();
            }
        };
    }
    if (!showPazaakHelpPage(help, 0)) {
        finish();
    }
}

void Game::askPazaakTutorial(int helpStrRef, int actionStrRef, std::function<void()> action) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested() ||
        !showConfirmPopup(_services.resource.strings.getText(helpStrRef), action)) {
        action();
        return;
    }
    _confirmPopup->setConfirmText(_services.resource.strings.getText(actionStrRef));
    _confirmPopup->setCancelText(_services.resource.strings.getText(kPazaakCancelStrRef));
}

// The player's turn ending says so for a bust, and once a set for twenty;
// the player's first draw of the match and the opponent's first turn bring
// their help, and the opponent reaching twenty brings twenty's.
void Game::notePazaakTutorial(const std::vector<PazaakPresentationEvent> &events) {
    if (!_pazaakSession || !_pazaakSession->tutorialRequested()) {
        return;
    }
    const auto projection = _pazaakSession->boardProjection();
    const bool playerTurn = projection.playerActive && projection.setResult == pazaak::SetResult::InProgress;
    if (_pazaakTutorial.playerTurn && !playerTurn) {
        if (projection.playerTotal > pazaak::kTargetTotal) {
            queuePazaakHelp({{kPazaakBustHelp}});
        } else if (projection.playerTotal == pazaak::kTargetTotal && !_pazaakTutorial.twenty) {
            _pazaakTutorial.twenty = true;
            queuePazaakHelp({{kPazaakTwentyHelp}});
        }
    }
    _pazaakTutorial.playerTurn = playerTurn;
    for (const auto &event : events) {
        const bool opponent = event.participant == pazaak::Participant::Two;
        switch (event.type) {
        case PazaakPresentationEventType::TurnStarted:
            if (opponent && !_pazaakTutorial.opponentTurn) {
                _pazaakTutorial.opponentTurn = true;
                queuePazaakHelp({{kPazaakOpponentTurnHelp}});
            }
            break;
        case PazaakPresentationEventType::MainDeckDrawn:
            if (!opponent && !_pazaakTutorial.firstDraw) {
                _pazaakTutorial.firstDraw = true;
                // The first draw's box sits right of the board's first card,
                // the hand's above the first hand card and the turn's above
                // End Turn.
                queuePazaakHelp({{kPazaakFirstDrawHelp}, kPazaakHandHelp, kPazaakTurnHelp},
                                {{PopupPlacement::RightOf, "BTN_PLR0"},
                                 {PopupPlacement::Above, "BTN_PLRSIDE0"},
                                 {PopupPlacement::Above, "BTN_XTEXT"}});
            }
            [[fallthrough]];
        case PazaakPresentationEventType::HandCardPlayed:
            if (opponent && projection.opponentTotal == pazaak::kTargetTotal && !_pazaakTutorial.twenty) {
                _pazaakTutorial.twenty = true;
                queuePazaakHelp({{kPazaakTwentyHelp}});
            }
            break;
        default:
            break;
        }
    }
    // Twenty's help is given once a set.
    if (projection.setResult != pazaak::SetResult::InProgress) {
        _pazaakTutorial.twenty = false;
    }
}

void Game::abortPazaak() {
    if (!_pazaakSession) {
        return;
    }
    releasePazaakFlow(true);
    setInputClass(returningInputClass());
}

void Game::completePazaakIfReady() {
    if (!_pazaakSession ||
        !_pazaakSession->completedResult() ||
        _pazaakSession->presentationPending()) {
        return;
    }
    finishPazaak(*_pazaakSession->completedResult());
}

void Game::finishPazaak(PazaakCompletedResult result) {
    if (!_pazaakSession) {
        return;
    }

    std::string continuation(_pazaakSession->continuationScript());
    bool developmentLaunch = _pazaakDevelopmentLaunch;
    int wager = _pazaakSession->wager();
    _lastPazaakResult = result;

    if (!developmentLaunch && !_pazaakSettlementApplied) {
        // A wager is won onto the party's credits or lost from them, down to
        // none; the change the wager makes, if any, is reported in the status
        // summary.
        if (wager > 0) {
            const int before = _party.gold();
            const int after = result == PazaakCompletedResult::PlayerWon ? before + wager : std::max(before - wager, 0);
            if (after != before) {
                if (after > before) {
                    _party.giveGold(after - before);
                } else {
                    _party.takeGold(before - after);
                }
                submitStatusSummary(StatusSummaryCategory::Credits, after - before);
            }
        }
        _pazaakSettlementApplied = true;
    }

    // Release ownership before external script execution so re-entrant or
    // repeated completion cannot invoke the continuation twice.
    releasePazaakFlow(true);
    setInputClass(returningInputClass());

    if (developmentLaunch) {
        switch (result) {
        case PazaakCompletedResult::PlayerWon:
            _console.printLine("pazaak: development match completed - player won");
            break;
        case PazaakCompletedResult::OpponentWon:
            _console.printLine("pazaak: development match completed - opponent won");
            break;
        case PazaakCompletedResult::PlayerForfeited:
            _console.printLine("pazaak: development match completed - player forfeited");
            break;
        }
    }

    // The end script runs without a caller, whatever became of the opponent.
    if (continuation.empty()) {
        return;
    }
    if (_pazaakContinuationOverride) {
        _pazaakContinuationOverride(continuation, script::kObjectInvalid);
    } else if (_scriptRunner) {
        _scriptRunner->run(continuation, script::kObjectInvalid);
    }
}

Game::Screen Game::safePazaakOriginScreen() const {
    switch (_pazaakOriginScreen) {
    case Screen::PazaakWager:
    case Screen::PazaakSetup:
    case Screen::PazaakBoard:
        return _module ? Screen::InGame : Screen::None;
    case Screen::Conversation:
        // The dialogue may finish after its action script opens Pazaak; one
        // still running comes back.
        if (_conversation && _conversation->isRunning()) {
            return Screen::Conversation;
        }
        return _module ? Screen::InGame : Screen::None;
    default:
        return _pazaakOriginScreen;
    }
}

void Game::releasePazaakFlow(bool restoreOrigin) {
    Screen restore = safePazaakOriginScreen();
    _pazaakSession.reset();
    _pazaakWager.reset();
    _pazaakSetup.reset();
    _pazaakBoard.reset();
    _pazaakGUIsReady = false;
    _pazaakDevelopmentLaunch = false;
    _pazaakSelectionPersisted = false;
    _pazaakSettlementApplied = false;
    _pazaakBoxes.clear();
    _pazaakBoxShown = false;
    _pazaakBoxesHeld = false;
    _pazaakTutorial = {};
    _pazaakShowcaseHands = false;
    _pazaakOpponentEventElapsed = 0.0f;
    _pazaakStepWasDue = false;
    if (restoreOrigin) {
        changeScreen(restore);
    }
    _pazaakOriginScreen = Screen::None;
}

bool Game::openLevelUp(bool forced) {
    auto leader = _party.getLeader();
    // A level-up already open is not opened again.
    if (!leader || !leader->isLevelUpPending() || _screen == Screen::CharacterGeneration) {
        return false;
    }
    return openLevelUpScreen(forced);
}

bool Game::openLevelUpScreen(bool forced) {
    if (!_charGen) {
        _charGen = tryLoadGUI<CharacterGeneration>();
    }
    if (!_charGen) {
        return false;
    }
    // The level-up takes the release of a key held as it opens.
    stopMovement();

    if (forced) {
        _levelUpReturnScreen = _screen;
        _levelUpPaused = !isPausedAtFrameEnd();
        if (_levelUpPaused) {
            setPaused(true);
        }
    }
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    _charGen->startLevelUp(forced);
    changeScreen(Screen::CharacterGeneration);
    // The level-up has the keys while it is open.
    if (forced) {
        _levelUpInputClass = _inputClass;
    }
    setInputClass(InputClass::Menu);
    return true;
}

// Finishing a forced level-up gives the keys back to whoever had them, and
// resumes play if the level-up paused it; a pause the player had put on
// stays. A level-up the character page opened lies over the menu, which does
// not open again as it closes.
void Game::closeLevelUp(bool forced) {
    if (!forced) {
        openInGameMenuPage(InGameMenuTab::Character);
        return;
    }
    if (_levelUpPaused) {
        _levelUpPaused = false;
        setPaused(false);
    }
    returnToScreen(_levelUpReturnScreen);
    giveBackInputClass(_levelUpInputClass);
}

// A conversation that a script ended under the closing screen, or that went
// with the session, is gone.
void Game::returnToScreen(Screen underneath) {
    const bool conversationGone = underneath == Screen::Conversation && (!_conversation || !_conversation->isRunning());
    if (underneath == Screen::InGame || conversationGone) {
        openInGame();
        return;
    }
    changeScreen(underneath);
}

static constexpr int kLevelUpAvailableStrRef = 1438;
static constexpr char kLevelUpDialogFiredGlobal[] = "000_Level_Dlg_Fired";
static constexpr char kLevelUpDialogScript[] = "k_level_dlg";

void Game::notifyLevelUpAvailable(const Creature &creature, bool newlyAvailable) {
    if (!_party.isMember(creature)) {
        return;
    }
    // Only the controlled creature is told.
    if (&creature != _party.getLeader().get()) {
        return;
    }
    if (newlyAvailable) {
        addFeedbackMessage(kLevelUpAvailableStrRef);
    }
    // TSL introduces levelling up the first time the player character can,
    // while no conversation is under way.
    if (isTSL() && creature.isPlayerCreated() && !_dialogUnderWay) {
        runLevelUpDialogOnce();
    }
}

void Game::notifyLevelUpStillAvailable(const Creature &creature) {
    if (creature.isLevelUpPending()) {
        addFeedbackMessage(kLevelUpAvailableStrRef);
    }
}

void Game::signalPlayerLevelUp(const Creature &creature) {
    if (!_module || !creature.isPC()) {
        return;
    }
    queueScriptEvent(*_module, creature, Event(static_cast<int>(SavedSignalEventType::PlayerLevelUp)));
}

void Game::runLevelUpDialogOnce() {
    if (getGlobalNumber(kLevelUpDialogFiredGlobal) != 0) {
        return;
    }
    setGlobalNumber(kLevelUpDialogFiredGlobal, 1);
    _scriptRunner->run(kLevelUpDialogScript);
}

/** The name character generation loads under. */
static constexpr char kClassSelectionLoadScreen[] = "classsel";

void Game::startCharacterGeneration() {
    resetGame();
    if (!_charGen) {
        _charGen = tryLoadGUI<CharacterGeneration>();
    }
    if (!_charGen) {
        return;
    }
    // Character generation loads as the class selection does, with no hint,
    // and every new character starts from a new class selection.
    // TSL's character generation plays its loading screen's music throughout;
    // KotOR's loading screen leaves the menu music alone, and character
    // generation plays its own once the panel is up.
    setLoadScreenHint(0);
    if (isTSL()) {
        setLoadMusicForModule(kClassSelectionLoadScreen);
    }
    withLoadingScreen(kClassSelectionLoadScreen, /*music=*/isTSL(), [this]() {
        _charGen->startCreation();
        _loadScreenProgress = 100;
        render();
        if (!isTSL()) {
            playMusic(_charGen->musicResRef());
        }
        changeScreen(Screen::CharacterGeneration);
    });
}

bool Game::startDialog(const std::shared_ptr<Object> &owner, const std::string &resRef,
                       GlobalFade::DialogTicket admission, const std::shared_ptr<Object> &listener,
                       const std::function<void()> &prepareParticipants) {
    if (_captureHUDPresentation) {
        return false;
    }
    if (admission && !_globalFade.isCurrentDialog(admission)) {
        return false;
    }
    std::shared_ptr<resource::Dialog> dialog;
    try {
        if (_services.resource.gffs.get(resRef, ResType::Dlg)) {
            dialog = _services.resource.dialogs.get(resRef);
        }
    } catch (const std::exception &e) {
        warn("Game: conversation load failed: " + resRef + ": " + e.what(), LogChannel::Resources);
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }
    if (!dialog) {
        warn("Game: conversation not found or invalid: " + resRef, LogChannel::Resources);
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }

    bool computerConversation = dialog->conversationType == ConversationType::Computer;
    auto conversation = computerConversation ? _computer.get() : static_cast<Conversation *>(_dialog.get());
    if (!conversation) {
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        return false;
    }

    _dialogUnderWay = true;

    // Starting a conversation other than a computer's also quietly ends the
    // stealth of the controlled creature and the party members, a one-liner's
    // as well.
    if (!computerConversation && (!isTSL() || !_keepStealthInDialog)) {
        if (auto leader = _party.getLeader()) {
            leader->setStealthMode(false, true);
        }
        for (int i = 0; i < _party.getSize(); ++i)
            if (auto member = _party.getMember(i)) {
                member->setStealthMode(false, true);
            }
    }
    _conversation = conversation;
    _conversation->setAutoSkip(&_conversationAutoSkip);
    // Play turns to the conversation only once it opens. A one-liner is
    // barked over play, which goes on: the player keeps moving and the screen
    // stays as it is.
    _conversation->start(dialog, owner, std::move(admission), listener, [this, &prepareParticipants]() {
        if (prepareParticipants) {
            prepareParticipants();
        }
        // A conversation that opens ends free look; held steering goes on
        // until its first line. A conversation this one replaces keeps the
        // keys it had.
        exitFreeLook();
        // It closes the container screen, as closing it does, without closing
        // the container.
        if (_screen == Screen::Container) {
            closeContainerScreen();
        }
        closeStations();
        changeScreen(Screen::Conversation);
    });
    return true;
}

static constexpr int kConversationEventNumber = static_cast<int>(SavedSignalEventType::Conversation);

// The request carries -1 for its count and pattern number, its privacy and
// start range, and the dialog it names.
void Game::requestConversation(const Object &speaker, Object &target, const std::string &resRef,
                               bool privateConversation, bool ignoreStartRange,
                               GlobalFade::DialogTicket admission) {
    dropConversationRequest();
    _conversationRequest = std::move(admission);
    queueScriptEvent(target, speaker,
                     Event(kConversationEventNumber, {-1, -1, privateConversation ? 1 : 0, ignoreStartRange ? 1 : 0},
                           {}, {resRef}, {}));
}

void Game::dropConversationRequest() {
    _globalFade.finishDialog(_conversationRequest);
    _conversationRequest.reset();
}

bool Game::beginConversation(const std::shared_ptr<Object> &self, std::string resRef, std::shared_ptr<Object> target) {
    const bool requested = _conversationRequestAdmitted;
    _conversationRequestAdmitted = false;
    auto admission = std::move(_conversationRequest);
    _conversationRequest.reset();
    if (self && (!_dialogUnderWay || requested)) {
        if (!target) {
            target = getObjectById(self->lastSpeaker());
        }
    } else {
        target.reset();
    }
    bool started = false;
    if (target) {
        // Once the conversation opens, each of the two stops what it was
        // doing, unless it is the player's, and shows its pause; a one-liner
        // leaves both as they were. Each faces as it did should nothing start.
        // The player is the player character, or the companion put in its
        // place, whoever leads the party.
        const auto player = _party.player();
        std::vector<std::pair<std::shared_ptr<Creature>, float>> facings;
        for (const auto &object : {target, self}) {
            if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
                facings.emplace_back(creature, creature->getFacing());
            }
        }
        auto prepareParticipants = [&facings, &player]() {
            for (const auto &[creature, facing] : facings) {
                if (creature != player) {
                    creature->clearAllActions(true);
                }
                creature->showDialogPause();
            }
        };
        if (resRef.empty()) {
            resRef = self->lastConversation();
        }
        // The player's partner owns the conversation, and so does the one a
        // party member speaks to.
        auto selfCreature = std::dynamic_pointer_cast<Creature>(self);
        const bool selfListens = target != player &&
                                 (self == player || (selfCreature && _party.isMember(*selfCreature)));
        const auto &owner = selfListens ? target : self;
        const auto &listener = selfListens ? self : target;
        const std::string dialog = resRef.empty() ? owner->conversation() : resRef;
        started = !dialog.empty() && startDialog(owner, dialog, admission, listener, prepareParticipants);
        if (!started) {
            for (auto &[creature, facing] : facings) {
                creature->dropOrientationLock();
                creature->setFacing(facing);
            }
        }
    }
    if (!started) {
        _globalFade.finishDialog(admission);
        setDialogUnderWay(false);
        // A conversation handed to the player character that does not start
        // gives the lead back, as its end would.
        if (requested && !isConversationActive()) {
            finishPostDialogCharacterSwitch();
        }
    }
    return started;
}

void Game::endConversationStealth(const std::shared_ptr<Object> &owner, const std::shared_ptr<Object> &listener) {
    if (isTSL() && _keepStealthInDialog) {
        return;
    }
    for (const auto &object : {listener, owner}) {
        if (auto creature = std::dynamic_pointer_cast<Creature>(object)) {
            creature->setStealthMode(false, true);
        }
    }
}

bool Game::isPointerOnConversation() const {
    return conversationGivesInputToPlay() && _conversation->pointsAtControl();
}

void Game::presentConversation() {
    endFreeLook();
    stopMovement();
    // The first line ends the bark under way, its sound with it.
    endBark();
    resetDriveAcceleration();
    setRelativeMouseMode(false);
    setCursorType(CursorType::Default);
    // The conversation takes the keys, and its panel takes play's HUD down,
    // until the conversation ends or hands them on.
    setInputClass(InputClass::Dialog);
    if (_hud) {
        _hud->clearSelection();
    }
    _hudPanelShown = false;
}

bool Game::isHUDShown() const {
    return _hudPanelShown && _hudDrawn;
}

bool Game::conversationWaitsToSpeak() const {
    return _screen == Screen::Conversation && _conversation && _conversation->isWaitingToSpeak();
}

bool Game::conversationGivesInputToPlay() const {
    return _screen == Screen::Conversation && _conversation && !_conversation->isWaitingToSpeak() && _inputClass != InputClass::Dialog;
}

void Game::resumeConversation() {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->resume();
}

// Conversations are paused and resumed by callers that are still standing.
static bool canHoldConversation(Party &party, Object &caller) {
    if (caller.isDead()) {
        return false;
    }
    auto *creature = dyn_cast<Creature>(&caller);
    return !creature || !party.isMember(*creature) || creature->currentHitPoints() > 0;
}

void Game::pauseConversationBy(Object &caller) {
    if (!canHoldConversation(_party, caller)) {
        return;
    }
    pauseConversation();
    if (auto *creature = dyn_cast<Creature>(&caller)) {
        creature->setConversationPaused(true);
    }
}

void Game::resumeConversationBy(Object &caller) {
    if (!canHoldConversation(_party, caller)) {
        return;
    }
    resumeConversation();
    if (auto *creature = dyn_cast<Creature>(&caller)) {
        creature->setConversationPaused(false);
        creature->setStealthMode(false);
    }
}

void Game::releaseConversationPauseBy(Object &caller) {
    auto *creature = dyn_cast<Creature>(&caller);
    if (creature && !creature->isConversationPaused()) {
        return;
    }
    resumeConversation();
    if (creature) {
        creature->setConversationPaused(false);
    }
}

void Game::stopConversationParticipation(const Object &object) {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->stopParticipant(object);
}

void Game::showConversationPlacedCamera(int cameraId) {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->showPlacedCamera(cameraId);
}

void Game::pauseConversation() {
    if (!_conversation || !isConversationActive()) {
        return;
    }
    _conversation->pause();
}

void Game::loadInGameMenus() {
    if (!_hud) {
        _hud = tryLoadGUI<HUD>();
    }
    if (!_inGame) {
        _inGame = tryLoadGUI<InGameMenu>();
    }
    if (!_dialog) {
        _dialog = tryLoadGUI<DialogGUI>();
    }
    if (!_computer) {
        _computer = tryLoadGUI<ComputerGUI>();
    }
    if (!_container) {
        _container = tryLoadGUI<ContainerGUI>();
    }
    if (!_storeGUI) {
        _storeGUI = tryLoadGUI<StoreGUI>();
    }
    if (!_partySelect) {
        _partySelect = tryLoadGUI<PartySelection>();
    }
}

int Game::inventoryMenuCharacter() const {
    return _screen == Screen::InGameMenu && _inGame ? _inGame->inventoryCharacter() : -1;
}

int Game::subScreenId() const {
    return _screen == Screen::InGameMenu && _inGame ? game::subScreenId(_inGame->activeTab()) : 0;
}

void Game::finishPostDialogCharacterSwitch() {
    if (_postDialogCharacterSwitch.empty()) {
        return;
    }
    auto leader = _postDialogCharacterSwitch.resolve();
    _postDialogCharacterSwitch.reset();
    // While the party selection is open, the lead stays where it is and the
    // hand-back is dropped.
    if (_screen == Screen::PartySelection) {
        return;
    }
    // The lead goes back to the member stored, unless it is gone or already
    // leads.
    for (int index = 1; leader && index < _party.getSize(); ++index) {
        if (_party.getMember(index) == leader) {
            _party.changeLeader(index, false);
            break;
        }
    }
}

// A station opening over a screen leaves that screen as it was, as a panel
// added over it does: the in-game menu keeps its tab and sub-screen, and an
// open message box or tutorial window stays up. Its close returns to the
// screen the same way (closeStation).
void Game::changeScreen(Screen screen) {
    // A pending status summary waits again in full once play is back.
    if (_screen == Screen::InGame && screen != Screen::InGame && _hud) {
        _hud->restartStatusSummaryWait();
    }
    // A key being bound is left unbound as the screen changes.
    if (screen != _screen) {
        stopCapturingKeys();
    }
    // In TSL a screen opening over play ends a mouse look the right button
    // toggled on, a conversation's only with its first line
    // (presentConversation); the Mouse Look option holds.
    if (isTSL() && screen != _screen && screen != Screen::InGame && screen != Screen::Conversation) {
        _mouseLookHeld = false;
    }
    if (isStationScreen(screen)) {
        _screen = screen;
        return;
    }
    if (_screen == Screen::InGameMenu && screen != Screen::InGameMenu && _inGame) {
        _inGame->leaveTab(InGameMenuTab::None);
    }
    auto gui = getScreenGUI();
    if (gui) {
        gui->clearSelection();
    }
    if (_confirmPopup) {
        _confirmPopup->hide();
    }
    if (_datapadBox) {
        _datapadBox->hide();
    }
    _pendingDatapads.clear();
    releaseMessageBoxPause();
    if (_tutorial) {
        _tutorialPopup->hide();
        finishTutorialWindow(false);
    }
    if (_screen == Screen::Container && screen != Screen::Container) {
        returnContainerPointer();
    }
    _screen = screen;
    if (auto opened = getScreenGUI()) {
        opened->hoverOnOpening(pointerForOpening());
    }
}

void Game::returnContainerPointer() {
    if (_containerPointerReturn) {
        movePointerTo(*_containerPointerReturn);
        _containerPointerReturn.reset();
    }
}

GameGUI *Game::getScreenGUI() const {
    return guiForScreen(_screen);
}

bool Game::wantsTextInput() const {
    auto gui = getScreenGUI();
    return gui && gui->wantsTextInput();
}

GameGUI *Game::guiForScreen(Screen screen) const {
    switch (screen) {
    case Screen::Death:
        return isTSL() ? static_cast<GameGUI *>(_deathDisplay.get()) : static_cast<GameGUI *>(_deathMessage.get());
    case Screen::MainMenu:
        return _mainMenu.get();
    case Screen::Options:
        return _mainMenuOptions.get();
    case Screen::Loading:
        return _loadScreen.get();
    case Screen::CharacterGeneration:
        return _charGen.get();
    case Screen::InGame:
        return _cameraType == game::CameraType::ThirdPerson && isHUDShown() ? _hud.get() : nullptr;
    case Screen::InGameMenu:
        return _inGame.get();
    case Screen::Conversation:
        return _conversation;
    case Screen::Container:
        return _container.get();
    case Screen::Store:
        return _storeGUI.get();
    case Screen::PartySelection:
        return _partySelect.get();
    case Screen::SaveLoad:
        return _saveLoad.get();
    case Screen::GalaxyMap:
        return _galaxyMap.get();
    case Screen::UpgradeSelection:
        return _upgradeSelection.get();
    case Screen::LabStation:
        return _labStation.get();
    case Screen::SwoopRace:
        return nullptr; // race skeleton has no HUD yet
    case Screen::PazaakWager:
        return _pazaakWager.get();
    case Screen::PazaakSetup:
        return _pazaakSetup.get();
    case Screen::PazaakBoard:
        return _pazaakBoard.get();
    case Screen::Turret:
        return nullptr; // the turret HUD is part of the player model set
    default:
        return nullptr;
    }
}

// The store and the galaxy map end a bark under way, its sound with it, as
// they open, and a conversation does with its first line.
void Game::endBark() {
    setBarkBubbleText("", 0.0f);
    if (_barkVoice) {
        _barkVoice->stop();
        _barkVoice.reset();
    }
}

void Game::setBarkBubbleText(std::string text, float duration, uint32_t speaker, bool ignoresDistance) {
    if (_hud) {
        _hud->barkBubble().setBarkText(text, duration, speaker, ignoresDistance);
    }
}

void Game::setBarkBubblePlace(int x, int y) {
    if (_hud) {
        _hud->barkBubble().setPlace(x, y);
    }
}

void Game::setBarkBubbleVoice(std::shared_ptr<audio::AudioSource> voice) {
    if (_hud) {
        _hud->barkBubble().setVoice(std::move(voice));
    }
}

void Game::bark(Object &speaker, int strRef) {
    const std::string text = substituteDialogTokens(_services.resource.strings.getText(strRef));
    setBarkBubbleText(text, Conversation::spokenLineSeconds(text), speaker.id());
    setBarkBubbleVoice(playBarkSound(speaker, _services.resource.strings.getSound(strRef)));
}

void Game::bark(int strRef) {
    const std::string text = substituteDialogTokens(_services.resource.strings.getText(strRef));
    setBarkBubbleText(text, Conversation::spokenLineSeconds(text));
    setBarkBubbleVoice(startBarkVoice(_services.resource.strings.getSound(strRef), std::nullopt));
}

std::shared_ptr<audio::AudioSource> Game::startBarkVoice(const std::string &sound, std::optional<glm::vec3> position) {
    if (_barkVoice) {
        _barkVoice->stop();
    }
    auto clip = _services.resource.audioClips.get(sound);
    _barkVoice = clip ? _services.audio.mixer.play(std::move(clip), AudioType::Voice, kBarkSoundGroup, 1.0f, false, position)
                      : nullptr;
    return _barkVoice;
}

std::shared_ptr<audio::AudioSource> Game::playBarkSound(Object &speaker, const std::string &sound) {
    auto voice = startBarkVoice(sound, speaker.position());
    if (auto *creature = dyn_cast<Creature>(&speaker)) {
        if (auto lip = _services.resource.lips.get(sound)) {
            creature->talkOnce(lip);
        }
    }
    return voice;
}

void Game::addFeedbackMessage(int strRef, const std::map<int, std::string> &tokens) {
    auto text = getFeedbackText(strRef, tokens);
    // An empty line is not written.
    if (text.empty()) {
        return;
    }
    _messageLog.add(MessageLog::kFeedbackMessageType, MessageLog::Style::Normal, std::move(text));
}

void Game::presentCombatMessage(int strref) {
    if (_hud) {
        _hud->setCombatMessage(strref);
    }
}

void Game::cancelPartyItemTarget() {
    if (_hud) {
        _hud->cancelPartyItemTarget();
    }
}

bool Game::actionKeysLive() const {
    return _hud && _screen == Screen::InGame && !_dialogUnderWay && !_gameOver;
}

void Game::pressTargetActionKey(int column) {
    if (actionKeysLive()) {
        _hud->pressTargetActionKey(column);
    }
}

void Game::pressPersonalActionKey(int bar) {
    if (actionKeysLive()) {
        _hud->pressPersonalActionKey(bar);
    }
}

bool Game::pressActionMenuButton(input::KeyCode button) {
    return actionKeysLive() && _inputClass == InputClass::Play && _hud->pressActionMenuButton(button);
}

void Game::submitStatusSummary(
    StatusSummaryCategory category,
    int amount,
    std::vector<std::string> items) {

    // A suppressed report leaves no trace; the summary option decides at
    // presentation.
    _statusSummary.submit(category, amount, std::move(items));
}

bool Game::statusSummaryMayCome() const {
    return !_dialogUnderWay && !hasModalPanel() && !_globalFade.fading() && !_globalFade.heldForDialog() &&
           !_globalFade.obscuring();
}

void Game::pauseForStatusSummary() {
    _statusSummaryPausedGame = !isPausedAtFrameEnd() && !_dialogUnderWay;
    if (_statusSummaryPausedGame) {
        setPaused(true);
    }
}

void Game::endStatusSummaryPause() {
    if (_statusSummaryPausedGame) {
        setPaused(false);
    }
    _statusSummaryPausedGame = false;
}

void Game::finishStatusSummaryCycle() {
    static constexpr char kAlignmentMovieScript[] = "k_align_movie";
    if (!isTSL()) {
        return;
    }
    _scriptRunner->run(kAlignmentMovieScript);
    const auto &player = *_party.player();
    if (player.isPlayerCreated() && player.isLevelUpPending()) {
        runLevelUpDialogOnce();
    }
}

/** The largest percentage a plot's experience is taken at, which keeps the product in range. */
static constexpr int64_t kMaxPlotXPPercentage = 1'000'000'000;
/**
 * How far above a whole percentage a conversation's fraction may stand and
 * still count as it: 0.15 held as a float is a hair above fifteen percent.
 */
static constexpr float kPlotXPPercentageTolerance = 1e-4f;

// A whole percentage of a plot's experience, rounded up.
static int plotXPShare(int plotXP, int64_t percentage) {
    const int64_t scaled = static_cast<int64_t>(plotXP) * std::clamp(percentage, -kMaxPlotXPPercentage, kMaxPlotXPPercentage);
    const int64_t share = scaled > 0 ? (scaled + 99) / 100 : scaled / 100;
    return static_cast<int>(std::clamp<int64_t>(share, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
}

void Game::awardPlotXP(const std::string &plotName, int percentage) {
    if (plotName.empty() || percentage == 0) {
        return;
    }
    int baseXP = _journal.plotXP(plotName);
    if (baseXP == 0) {
        return;
    }
    _party.awardXP(plotXPShare(baseXP, percentage), XPSource::Plot);
}

void Game::awardPlotXPByIndex(int plotIndex, float fraction) {
    if (plotIndex < 0 || !(fraction > 0.0f)) {
        return;
    }
    int baseXP = _journal.plotXP(plotIndex);
    if (baseXP == 0) {
        return;
    }
    const float percentage = std::min(std::ceil(fraction * 100.0f - kPlotXPPercentageTolerance), static_cast<float>(kMaxPlotXPPercentage));
    _party.awardXP(plotXPShare(baseXP, static_cast<int64_t>(percentage)), XPSource::Plot);
}

void Game::onModuleSelected(const std::string &module) {
    _mainMenu->onModuleSelected(module);
}

void Game::renderHUD() {
    _hud->render();
}

CameraType Game::getConversationCamera(int &cameraId) const {
    return _conversation->getCamera(cameraId);
}

// A conversation shows the scene through the camera of its shot. Play's
// camera stays until the conversation's takes the view, under a container
// opened meanwhile too, and again once free look has taken the view from it.
void Game::takeConversationCamera() {
    if (!_conversation || !_conversation->showsOwnView()) {
        return;
    }
    int cameraId;
    CameraType cameraType = getConversationCamera(cameraId);
    if (cameraType == CameraType::Static && _module) {
        _module->area()->setStaticCamera(cameraId);
    }
    _cameraType = cameraType;
}

void Game::updateImGui(float dt) {
    ImGui::ShowDemoWindow(&_showImGui);
}

std::shared_ptr<Object> Game::getConsoleTargetObject() {
    auto object = getConsoleArea()->selectedObject();
    if (!object) {
        object = party().getLeader();
    }
    if (object) {
        return object;
    }
    throw std::runtime_error("No object is selected");
}

std::shared_ptr<Creature> Game::getConsoleTargetCreature() {
    if (auto object = getConsoleArea()->selectedObject()) {
        if (auto creature = dyn_cast<Creature>(object)) {
            return creature;
        }
        throw std::runtime_error("Selected object must be a creature");
    }

    return getConsoleLeader();
}

std::shared_ptr<Creature> Game::getConsoleLeader() {
    if (std::shared_ptr<Creature> leader = _party.getLeader()) {
        return leader;
    }
    throw std::runtime_error("No party leader");
}

// An unknown code is rejected, since an item without a template arrives blank.
// So is a size the base item does not stack to, since an item stores its size
// unchecked.
void Game::addConsoleItem(const std::shared_ptr<Object> &receiver, const std::string &resRef, int stackSize) {
    if (!_services.resource.gffs.get(resRef, ResType::Uti)) {
        throw std::runtime_error("Unknown item: " + resRef);
    }
    auto item = newItemFromBlueprint(resRef);
    const int maxStackSize = item->maxStackSize();
    if (stackSize < 1 || stackSize > maxStackSize) {
        destroyRuntimeObjectGraph(item);
        throw std::runtime_error(str(boost::format("Stack size must be from 1 to %d") % maxStackSize));
    }
    item->setStackSize(stackSize);
    item->setDropable(true);
    _party.sharedInventoryReceiver(receiver)->addItem(item);
}

std::shared_ptr<Area> Game::getConsoleArea() {
    std::shared_ptr<Module> mod = module();
    if (!mod) {
        throw std::runtime_error("Module is not loaded");
    }

    if (std::shared_ptr<Area> area = mod->area()) {
        return area;
    }
    throw std::runtime_error("Area is not loaded");
}

static void consoleCheckUsage(const ConsoleArgs &args,
                              size_t minArgs, size_t maxArgs,
                              std::string_view usage) {
    size_t numArgs = args.size() - 1;
    if (numArgs < minArgs || numArgs > maxArgs) {
        throw std::runtime_error(str(boost::format("Usage: %s %s") % args[0].value() % usage));
    }
}

void Game::consoleInfo(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    glm::vec3 position(object->position());

    std::stringstream ss;
    ss << std::setprecision(2) << std::fixed
       << "id=" << object->id()
       << " "
       << "tag=\"" << object->tag() << "\""
       << " "
       << "tpl=\"" << object->blueprintResRef() << "\""
       << " "
       << "pos=[" << position.x << ", " << position.y << ", " << position.z << "]";

    if (auto creature = dyn_cast<Creature>(object)) {
        ss << " "
           << "app=" << creature->appearance()
           << " "
           << "fac=" << static_cast<int>(creature->faction());
    } else if (auto placeable = dyn_cast<Placeable>(object)) {
        ss << " "
           << "app=" << placeable->appearance();
    }

    _console.printLine(ss.str());
}

void Game::consoleListGlobals(const ConsoleArgs &args) {
    auto &strings = globalStrings();
    for (auto &var : strings) {
        _console.printLine(var.first + " = " + var.second);
    }

    auto &booleans = globalBooleans();
    for (auto &var : booleans) {
        _console.printLine(var.first + " = " + (var.second ? "true" : "false"));
    }

    auto &numbers = globalNumbers();
    for (auto &var : numbers) {
        _console.printLine(var.first + " = " + std::to_string(var.second));
    }

    auto &locations = globalLocations();
    for (auto &var : locations) {
        _console.printLine(str(boost::format("%s = (%.04f, %.04f, %.04f, %.04f") %
                               var.first %
                               var.second->position().x %
                               var.second->position().y %
                               var.second->position().z %
                               var.second->facing()));
    }
}

void Game::consoleListLocals(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();

    auto &booleans = object->localBooleans();
    for (auto &var : booleans) {
        _console.printLine(std::to_string(var.first) + " -> " + (var.second ? "true" : "false"));
    }

    auto &numbers = object->localNumbers();
    for (auto &var : numbers) {
        _console.printLine(std::to_string(var.first) + " -> " + std::to_string(var.second));
    }
}

void Game::consoleListAnim(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    auto substr = args[1];

    auto model = std::static_pointer_cast<ModelSceneNode>(object->sceneNode());
    std::vector<std::string> anims(model->model().getAnimationNames());
    sort(anims.begin(), anims.end());

    for (auto &anim : anims) {
        if (!substr || boost::contains(anim, substr.value())) {
            _console.printLine(anim);
        }
    }
}

void Game::consolePlayAnim(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "anim_name");
    std::string anim(args[1].value());

    auto object = getConsoleTargetObject();
    auto model = std::static_pointer_cast<ModelSceneNode>(object->sceneNode());
    model->playAnimation(anim, nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
}

void Game::consoleKill(const ConsoleArgs &args) {
    auto object = getConsoleTargetObject();
    auto effect = newEffect<DamageEffect>(
        100000,
        DamageType::Universal,
        DamagePower::Normal);
    object->applyEffect(std::move(effect), DurationType::Instant);
}

void Game::consoleAddItem(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "item_tpl [size]");
    addConsoleItem(getConsoleTargetObject(), std::string(args[1].value()), args.get<int>(2).value_or(1));
}

void Game::consoleGiveXP(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "amount");
    auto creature = getConsoleTargetCreature();
    int amount = args.get<int>(1).value();
    if (_party.isMember(*creature)) {
        _party.awardXP(amount, XPSource::Console);
    } else {
        creature->giveXP(amount);
    }
}

void Game::consoleGiveGold(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "amount");
    _party.giveGold(args.get<int>(1).value());
    _console.printLine(str(boost::format("party gold: %d") % _party.gold()));
}

// The item always goes to the party, whatever is selected.
void Game::consoleGiveItem(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "item_tpl");
    addConsoleItem(getConsoleLeader(), std::string(args[1].value()), 1);
}

// Only the leader is healed. The resurrection effect stands a downed one up.
void Game::consoleHeal(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    leader->applyEffect(newEffect<ResurrectionEffect>(0), DurationType::Permanent);
    leader->applyEffect(newEffect<HealEffect>(leader->maxHitPoints()), DurationType::Permanent);
    leader->setCurrentForcePoints(leader->maxForcePoints());
}

// God mode is the plot flag. The whole party takes the opposite of the
// leader's flag, so members whose flags differ end up matching.
void Game::consoleInvulnerability(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    bool invulnerable = !leader->plotFlag();
    for (const auto &member : _party.members()) {
        if (member.creature) {
            member.creature->setPlotFlag(invulnerable);
        }
    }
    _console.printLine(invulnerable ? "invulnerability on" : "invulnerability off");
}

void Game::consoleDanceDanceMalak(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    _danceDanceMalak = true;
    _console.printLine("dancedancemalak on");
}

void Game::consoleWhereAmI(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    if (_module) {
        _console.printLine("module: " + _module->name());
    }
    const glm::vec3 &position = leader->position();
    _console.printLine(str(boost::format("position: (%3.2f, %3.2f, %3.2f)") % position.x % position.y % position.z));
}

// Every line goes to the log as well as the console, so the answer can be
// passed on.
void Game::consoleExplain(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "resref.ext");
    std::string name(*args[1]);
    auto dot = name.find_last_of('.');
    auto type = dot == std::string::npos ? ResType::Invalid : getResTypeByExt(boost::to_lower_copy(name.substr(dot + 1)), false);
    if (type == ResType::Invalid) {
        throw std::invalid_argument("usage: explain resref.ext, with the extension of a resource type");
    }
    ResourceId id(name.substr(0, dot), type);
    auto print = [this](const std::string &line) {
        _console.printLine(line);
        info(line, LogChannel::Resources);
    };
    auto sources = _services.resource.resources.explain(id);
    if (sources.empty()) {
        print(id.string() + ": no source holds it");
        return;
    }
    print(id.string() + ": read from the first of " + std::to_string(sources.size()));
    for (size_t i = 0; i < sources.size(); ++i) {
        print("  " + std::to_string(i + 1) + ". " + describe(sources[i]));
    }
}

// A spec replaces every level, as the logsev option does at startup, until
// the game closes.
void Game::consoleLogSeverity(const ConsoleArgs &args) {
    if (args.size() == 1) {
        _console.printLine(formatLogSpec(Logger::instance.spec()));
        return;
    }
    std::string text;
    for (size_t i = 1; i < args.size(); ++i) {
        text += std::string(*args[i]) + " ";
    }
    auto parsed = parseLogSpec(text);
    if (!parsed.warnings.empty()) {
        for (const auto &warning : parsed.warnings) {
            _console.printLine("logsev: " + warning);
        }
        _console.printLine("logsev: levels unchanged");
        return;
    }
    auto applied = formatLogSpec(parsed.spec);
    auto line = "Log levels changed from the console: " + formatLogSpec(Logger::instance.spec()) + " -> " + applied;
    bool shownBefore = Logger::instance.isEnabled(LogChannel::Global, LogSeverity::Info);
    if (shownBefore) {
        info(line);
    }
    Logger::instance.setSpec(parsed.spec);
    if (!shownBefore) {
        info(line);
    }
    _console.printLine("Log levels changed to " + applied);
}

// The free camera is the first-person camera flown off the player: WASD/QZ
// move it, the mouse aims it. These commands exist so a viewpoint found by
// hand can be replayed exactly from a commands file - camstatus prints the
// line to paste - and the same commands drive other builds, which keeps
// captures comparable between them.
void Game::consoleCamera(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "free");
    if (args[1].value() != "free") {
        throw std::runtime_error("Unknown camera: " + std::string(args[1].value()));
    }
    if (_screen != Screen::InGame) {
        throw std::runtime_error("The free camera needs the in-game screen");
    }
    if (_cameraType != CameraType::FirstPerson) {
        toggleInGameCameraType();
    }
}

void Game::consoleCamPos(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    camera->setPosition({args.get<float>(1).value(), args.get<float>(2).value(), args.get<float>(3).value()});
}

void Game::consoleCamLook(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    camera->setLookAt({args.get<float>(1).value(), args.get<float>(2).value(), args.get<float>(3).value()});
}

void Game::consoleCamStatus(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto camera = getConsoleArea()->getCamera<FirstPersonCamera>(CameraType::FirstPerson);
    glm::vec3 pos = camera->position();
    glm::vec3 forward(-glm::sin(camera->facing()) * glm::cos(camera->pitch()),
                      glm::cos(camera->facing()) * glm::cos(camera->pitch()),
                      glm::sin(camera->pitch()));
    glm::vec3 target = pos + forward;
    std::string result = str(boost::format("camera free; campos %.6f %.6f %.6f; camlook %.6f %.6f %.6f") %
                             pos.x % pos.y % pos.z % target.x % target.y % target.z);
    _console.printLine(result);
    info(result);
}

void Game::consoleWarp(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "module");
    // Gallery states share an engine process for speed. A warp is their scene
    // boundary, so fixture-only HUD state must not bleed into the next image.
    _captureHUDPresentation = false;
    if (_hud) {
        _hud->clearCapturePresentation();
    }
    loadModule(std::string(args[1].value()));
}

void Game::consoleOpenMenu(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "main|equipment|equipment-items|inventory|character|abilities|party|messages|journal|map|options");

    std::string_view name(args[1].value());
    if (boost::iequals(name, "main")) {
        openMainMenu();
        return;
    }
    if (boost::iequals(name, "equipment-items")) {
        setCursorType(CursorType::Default);
        _inGame->openEquipmentItems();
        changeScreen(Screen::InGameMenu);
        return;
    }

    static const std::array<std::pair<std::string_view, InGameMenuTab>, 9> kTabs {{
        {"equipment", InGameMenuTab::Equipment},
        {"inventory", InGameMenuTab::Inventory},
        {"character", InGameMenuTab::Character},
        {"abilities", InGameMenuTab::Abilities},
        {"party", InGameMenuTab::Party},
        {"messages", InGameMenuTab::Messages},
        {"journal", InGameMenuTab::Journal},
        {"map", InGameMenuTab::Map},
        {"options", InGameMenuTab::Options},
    }};
    for (const auto &[tabName, tab] : kTabs) {
        if (boost::iequals(name, tabName)) {
            openInGameMenu(tab);
            return;
        }
    }
    throw std::runtime_error("Unknown in-game menu tab: " + std::string(name));
}

static std::string joinConsoleArgs(const ConsoleArgs &args, size_t first) {
    std::string result;
    for (size_t i = first; i < args.size(); ++i) {
        if (!result.empty()) {
            result += ' ';
        }
        result += args[i].value();
    }
    return result;
}

void Game::consoleOpenCharacterGeneration(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "class|quick-or-custom|quick|portrait|name|custom|abilities|skills|feats|powers|level-up [select]");

    std::string_view screen(args[1].value());
    bool selectFirst = args.size() > 2 && boost::iequals(std::string(args[2].value()), "select");
    if (boost::iequals(screen, "class")) {
        startCharacterGeneration();
        if (_charGen) {
            _charGen->openClassSelection();
        }
        return;
    }

    if (!_module || !_party.getLeader()) {
        throw std::runtime_error("Character-generation capture screens require a loaded party");
    }
    // A capture opens the level-up whether or not a level is waiting.
    openLevelUpScreen(false);
    if (!_charGen) {
        throw std::runtime_error("Character generation GUI is unavailable");
    }
    if (boost::iequals(screen, "level-up")) {
        _charGen->openLevelUp();
        return;
    }

    Character character(_charGen->character());
    ClassType captureClass = boost::iequals(screen, "powers")
                                 ? ClassType::JediConsular
                                 : (isTSL() ? ClassType::JediGuardian : ClassType::Soldier);
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(captureClass));
    if (!clazz) {
        throw std::runtime_error("Starting class is unavailable");
    }
    character.attributes = clazz->defaultAttributes();
    // The character is made as a new one, with a new character's voice.
    character.soundSet = playerSoundSet(character.gender, _services.resource.twoDas);
    _charGen->setCharacter(std::move(character));

    if (boost::iequals(screen, "quick")) {
        _charGen->startQuick();
        return;
    }
    _charGen->startCustom();
    if (boost::iequals(screen, "quick-or-custom")) {
        _charGen->openQuickOrCustom();
        return;
    }
    if (boost::iequals(screen, "portrait")) {
        _charGen->openPortraitSelection();
        return;
    }
    if (boost::iequals(screen, "name")) {
        _charGen->openNameEntry();
        return;
    }
    if (boost::iequals(screen, "custom")) {
        _charGen->openCustom();
        return;
    }
    if (boost::iequals(screen, "abilities")) {
        _charGen->openAbilities();
        return;
    }
    if (boost::iequals(screen, "skills")) {
        _charGen->openSkills();
        if (selectFirst) {
            _charGen->skills().selectFirstEntryForCapture();
        }
        return;
    }
    if (boost::iequals(screen, "feats")) {
        _charGen->openFeats();
        if (selectFirst) {
            _charGen->feats().selectFirstEntryForCapture();
        }
        return;
    }
    if (boost::iequals(screen, "powers")) {
        _charGen->openPowers();
        if (selectFirst) {
            _charGen->powers().selectFirstEntryForCapture();
        }
        return;
    }
    throw std::runtime_error("Unknown character-generation screen: " + std::string(screen));
}

void Game::consoleShowBark(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 1024, "seconds message ...");
    auto duration = args.get<float>(1);
    if (!duration || *duration <= 0.0f) {
        throw std::invalid_argument("showbark duration must be positive");
    }
    if (!_hud) {
        throw std::runtime_error("HUD is unavailable; load a module first");
    }
    setBarkBubbleText(joinConsoleArgs(args, 2), *duration);
}

void Game::consoleSkipMovie(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    // The movie playing ends, and the movies queued after it with it.
    _movieQueue.clear();
    if (_movie) {
        _movie->finish();
    }
}

void Game::consoleShowPopup(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 1024, "icon|none message ...");
    std::string iconResRef(args[1].value());
    if (boost::iequals(iconResRef, "none")) {
        iconResRef.clear();
    }
    if (!showMessagePopup(joinConsoleArgs(args, 2), iconResRef)) {
        throw std::runtime_error("Confirmation popup GUI is unavailable");
    }
}

bool Game::isTutorialPopupOver() const {
    return _tutorialPopup && _tutorialPopup->isVisible() &&
           (_tutorialPopupOnTop || !_confirmPopup || !_confirmPopup->isVisible());
}

// A message box shown again while it is open keeps its place. The box it was
// showing gives way: a question it asked goes unanswered, and a pause a
// script's box held is let go. A box held under a station is the station's
// now.
void Game::putMessagePopupOnTop() {
    _messageBoxUnderStation = false;
    if (!_confirmPopup->isVisible()) {
        _tutorialPopupOnTop = false;
        return;
    }
    // A box that the one giving way opens, as its question goes unanswered,
    // gives way in turn, a few deep; the new box then takes the place of any
    // still shown.
    static constexpr int kMaxWithdrawals = 8;
    for (int i = 0; i < kMaxWithdrawals && _confirmPopup->isVisible(); ++i) {
        _confirmPopup->withdraw();
        releaseBoxPause(_scriptBoxHoldsPause);
    }
}

void Game::holdPopupsUnderStation() {
    _messageBoxUnderStation = _messageBoxUnderStation || (_confirmPopup && _confirmPopup->isVisible());
    _tutorialUnderStation = _tutorialUnderStation || (_tutorialPopup && _tutorialPopup->isVisible());
    _datapadUnderStation = _datapadUnderStation || (_datapadBox && _datapadBox->isVisible());
}

void Game::releasePopupsUnderStation() {
    _messageBoxUnderStation = false;
    _tutorialUnderStation = false;
    _datapadUnderStation = false;
}

// The datapad box is over the message boxes, and the message box opened last
// is over the other.
ConfirmPopup *Game::topShownPopup() const {
    const auto shown = [](const std::unique_ptr<ConfirmPopup> &popup, bool held) {
        return popup && popup->isVisible() && !held;
    };
    if (shown(_datapadBox, _datapadUnderStation)) {
        return _datapadBox.get();
    }
    const bool tutorial = shown(_tutorialPopup, _tutorialUnderStation);
    const bool messageBox = shown(_confirmPopup, _messageBoxUnderStation);
    if (tutorial && (!messageBox || isTutorialPopupOver())) {
        return _tutorialPopup.get();
    }
    return messageBox ? _confirmPopup.get() : nullptr;
}

void Game::closeMessagePopup() {
    _pendingDatapads.clear();
    if (_datapadBox && _datapadBox->isVisible()) {
        _datapadBox->close();
    }
    if (_confirmPopup && _confirmPopup->isVisible()) {
        _confirmPopup->close();
    }
    // A tutorial window closes whatever pages it has left, and the action it
    // interrupted is not taken.
    if (_tutorialPopup && _tutorialPopup->isVisible()) {
        _tutorialPopup->hide();
        if (_tutorial) {
            finishTutorialWindow(false);
        }
    }
}

void Game::showExamineBox(const std::string &message) {
    if (showMessagePopup(message)) {
        _confirmPopup->setConfirmText(_services.resource.strings.getText(kCloseStrRef));
    }
}

bool Game::showMessagePopup(
    const std::string &message,
    const std::string &iconResRef,
    std::function<void()> onConfirm,
    const std::optional<PopupColors> &colors,
    bool openSound) {
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return false;
    }
    // The popup takes all input, key and button releases included, so the
    // steering and mouse-look held when it opens stop now.
    stopMovement();
    putMessagePopupOnTop();
    _confirmPopup->show(message, iconResRef, std::move(onConfirm), colors, openSound);
    return true;
}

// TSL adds a script's message box without its opening sound.
void Game::showScriptMessageBox(const std::string &text, const std::string &iconResRef, std::function<void()> onClosed) {
    auto onConfirm = [this, onClosed = std::move(onClosed)]() {
        releaseBoxPause(_scriptBoxHoldsPause);
        if (onClosed) {
            onClosed();
        }
    };
    if (!showMessagePopup(text, boost::to_lower_copy(iconResRef), std::move(onConfirm), std::nullopt, false)) {
        return;
    }
    holdBoxPause(_scriptBoxHoldsPause);
}

// A box opening while play runs pauses it; one opening while the boxes hold a
// pause holds it too, so play resumes only once the last of them closes.
void Game::holdBoxPause(bool &holder) {
    if (!isPausedAtFrameEnd() && !_dialogUnderWay) {
        setPaused(true);
        _messageBoxPausedGame = true;
    }
    if (_messageBoxPausedGame) {
        holder = true;
    }
}

void Game::releaseBoxPause(bool &holder) {
    holder = false;
    if (!_scriptBoxHoldsPause && !_datapadHoldsPause) {
        releaseMessageBoxPause();
    }
}

void Game::releaseMessageBoxPause() {
    _scriptBoxHoldsPause = false;
    _datapadHoldsPause = false;
    if (_messageBoxPausedGame) {
        _messageBoxPausedGame = false;
        setPaused(false);
    }
}

bool Game::showConfirmPopup(
    const std::string &message,
    std::function<void()> onConfirm,
    std::function<void()> onCancel,
    const std::optional<PopupColors> &colors,
    bool openSound) {
    if (!_confirmPopup) {
        _confirmPopup = tryLoadGUI<ConfirmPopup>();
    }
    if (!_confirmPopup) {
        return false;
    }
    stopMovement();
    putMessagePopupOnTop();
    _confirmPopup->showConfirm(message, std::move(onConfirm), std::move(onCancel), colors, openSound);
    return true;
}

// Only an animated cutscene ignores the close. During another conversation
// the question is asked, but play is not paused: a conversation refuses the
// pause. Nothing is drawn over a movie or the credits, and the credits take
// the input first, so there the question waits for their end.
void Game::queryExit() {
    _exitQueryPending = false;
    if (isAnimatedCutsceneShowing()) {
        return;
    }
    if (_movie || _credits) {
        _exitQueryPending = true;
        return;
    }
    // A message box or solo mode question up gives way, unanswered, before
    // the pause is settled: a box that held play paused lets it go, and the
    // pause below takes it again.
    if (_confirmPopup) {
        putMessagePopupOnTop();
    }
    // Free look ends unless the leader is in combat or the game is over.
    if (auto leader = _party.getLeader(); _module && leader && !leader->isInCombat() && !_gameOver) {
        exitFreeLook();
    }
    // With no module there is no play to pause, and nothing would end the
    // pause on Cancel.
    if (_module && !isPausedAtFrameEnd() && !_dialogUnderWay) {
        // The pause also counts as an autopause.
        setPaused(true, PauseReason::Player, true);
    }
    showConfirmPopup(_services.resource.strings.getText(kExitGameQuestionStrRef), [this]() { quit(); });
}

void Game::showDatapad(Item &datapad) {
    datapad.setLocalBoolean(Item::kDatapadShownBoolean, true);
    if (!_datapadBox) {
        _datapadBox = tryLoadGUI<DatapadBox>();
    }
    if (!_datapadBox) {
        return;
    }
    if (_datapadBox->isVisible()) {
        _pendingDatapads.push_back(datapad.descIdentified());
        return;
    }
    openDatapadBox(datapad.descIdentified());
}

void Game::openDatapadBox(const std::string &text) {
    stopMovement();
    _datapadUnderStation = false;
    _datapadBox->showDatapad(text, [this]() { onDatapadBoxClosed(); });
    holdBoxPause(_datapadHoldsPause);
}

void Game::onDatapadBoxClosed() {
    if (_pendingDatapads.empty()) {
        releaseBoxPause(_datapadHoldsPause);
        return;
    }
    const std::string text = std::move(_pendingDatapads.front());
    _pendingDatapads.pop_front();
    openDatapadBox(text);
}

void Game::consoleSeed(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "number");
    setRandomSeed(static_cast<uint32_t>(args.get<int>(1).value()));
}

void Game::consoleGraphics(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "on|off");
    auto mode = std::string(args[1].value());
    if (boost::iequals(mode, "on")) {
        _options.graphics.sceneRender = true;
    } else if (boost::iequals(mode, "off")) {
        _options.graphics.sceneRender = false;
    } else {
        throw std::runtime_error("Expected on or off");
    }
}

void Game::consoleOpenContainer(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto leader = getConsoleLeader();
    if (!leader || !_container) {
        throw std::runtime_error("Container fixture requires a loaded module");
    }
    openContainer(leader);
}

void Game::consoleShowHUD(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[combat]");
    if (!_module || !_hud) {
        throw std::runtime_error("HUD capture fixture requires a loaded module");
    }
    bool combat = args.size() > 1 && boost::iequals(std::string(args[1].value()), "combat");
    if (args.size() > 1 && !combat) {
        throw std::runtime_error("Unknown HUD capture presentation: " + std::string(args[1].value()));
    }
    _captureHUDPresentation = true;
    _cameraType = CameraType::ThirdPerson;
    openInGame();
    _hud->showCapturePresentation(combat);
}

void Game::consoleShowTransition(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1024, "destination ...");
    if (!_module || !_hud) {
        throw std::runtime_error("Area-transition capture fixture requires a loaded module");
    }
    _captureHUDPresentation = true;
    _cameraType = CameraType::ThirdPerson;
    openInGame();
    _hud->showCapturePresentation(false);
    _hud->showTransitionCapturePresentation(joinConsoleArgs(args, 1));
}

void Game::consoleSelectDialogOption(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "index");
    if (_screen != Screen::Conversation || _conversation != _dialog.get()) {
        throw std::runtime_error("Dialog selection fixture requires an active character conversation");
    }
    _dialog->selectReplyForCapture(args.get<int>(1).value());
}

void Game::consoleShowGalleryMode(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "swoop|pazaak wager|setup|board");

    std::string_view mode(args[1].value());
    if (boost::iequals(mode, "swoop")) {
        if (!_swoopRace.isActive()) {
            startSwoopRace();
        }
        if (!_swoopRace.isActive()) {
            throw std::runtime_error("Swoop gallery fixture requires a loaded swoop minigame module");
        }
        return;
    }

    if (!boost::iequals(mode, "pazaak") || args.size() != 3) {
        throw std::runtime_error("Unknown gallery mode; expected swoop or pazaak wager|setup|board");
    }
    if (!_module) {
        throw std::runtime_error("Pazaak gallery fixture requires a loaded module");
    }

    std::string_view screen(args[2].value());
    bool showWager = boost::iequals(screen, "wager");
    bool showSetup = boost::iequals(screen, "setup");
    bool showBoard = boost::iequals(screen, "board");
    if (!showWager && !showSetup && !showBoard) {
        throw std::runtime_error("Unknown Pazaak gallery screen: " + std::string(screen));
    }

    abortPazaak();
    if (!startDevelopmentPazaak("Gallery Opponent", showWager ? 100 : 0)) {
        throw std::runtime_error("Unable to start Pazaak gallery fixture");
    }
    if (showWager || showSetup) {
        return;
    }

    for (size_t collectionIndex = 0;
         collectionIndex < _pazaakSession->collection().size() &&
         _pazaakSession->chosenCards().size() < pazaak::kSideDeckSize;
         ++collectionIndex) {
        while (_pazaakSession->remainingCopies(collectionIndex) > 0 &&
               _pazaakSession->chosenCards().size() < pazaak::kSideDeckSize) {
            _pazaakSession->selectCard(collectionIndex);
        }
    }
    if (!_pazaakSession->confirmSetup()) {
        throw std::runtime_error("Unable to prepare Pazaak board gallery fixture");
    }
    showPazaakBoard();
}

void Game::consoleRunScript(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1024, "resref [scriptvar] [kind:value ...]");

    std::string resRef(args[1].value());
    // A number after the script's name is the script variable every script
    // reads from then on, as GetRunScriptVar returns it.
    size_t first = 2;
    if (auto scriptVar = args.get<int>(2)) {
        scriptRunner().setRunScriptVar(*scriptVar);
        first = 3;
    }
    std::vector<script::Argument> vars;
    for (size_t i = first; i < args.size(); ++i) {
        vars.push_back(script::Argument::fromString(std::string(args[i].value())));
    }

    int result = scriptRunner().run(resRef, vars);
    _console.printLine(str(boost::format("%s -> %d") % resRef % result));
}

void Game::consoleShowAABB(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowAABB(show);
}

void Game::consoleShowWalkmesh(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowWalkmesh(show);
}

void Game::consoleShowTriggers(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowTriggers(show);
}

void Game::consoleSpawnCreature(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 2, "res [id]");

    std::string res(args[1].value());
    std::optional<uint32_t> id = args.get<uint32_t>(2);

    auto area = getConsoleArea();
    auto leader = getConsoleLeader();

    std::shared_ptr<Creature> creature;
    if (auto explicitId = args.get<uint32_t>(2)) {
        if (getObjectById(*explicitId)) {
            throw std::runtime_error("Object already exists");
        }
        std::vector<std::shared_ptr<Object>> noObsolete;
        replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                creature = newObjectAtId<Creature>(
                    *explicitId, false, kSceneMain, *this, _services);
                if (!creature->loadFromBlueprint(res)) {
                    throw std::runtime_error("Creature template not found");
                }
            },
            []() noexcept {});
    } else {
        creature = newCreatureFromBlueprint(res);
        if (!creature) {
            throw std::runtime_error("Creature template not found");
        }
    }
    creature->setPosition(leader->position());
    creature->setFacing(leader->getFacing());
    creature->setFaction(Faction::Neutral);

    area->landObject(*creature);
    area->add(creature);
}

void Game::consoleSpawnCompanion(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 3, "res npcindex [id]");

    std::string res(args[1].value());
    int npc = args.get<int>(2).value();
    std::optional<uint32_t> id = args.get<uint32_t>(3);

    auto leader = getConsoleLeader();
    auto area = getConsoleArea();

    std::shared_ptr<Creature> companion;
    if (id) {
        if (getObjectById(id.value())) {
            throw std::runtime_error("Object already exists");
        }
        std::vector<std::shared_ptr<Object>> noObsolete;
        replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                companion = newObjectAtId<Creature>(
                    id.value(), false, kSceneMain, *this, _services);
                if (!companion->loadFromBlueprint(res)) {
                    throw std::runtime_error("Creature template not found");
                }
            },
            []() noexcept {});
    } else {
        companion = newCreatureFromBlueprint(res);
        if (!companion) {
            throw std::runtime_error("Creature template not found");
        }
    }
    companion->setPosition(leader->position());
    companion->setFacing(leader->getFacing());
    companion->setFaction(leader->faction());

    area->landObject(*companion);
    area->add(companion);
    _party.addAvailableMember(npc, companion);
    _party.catchUpExperience(npc, *companion);
    _party.addMember(npc, companion);
}

void Game::consoleAddAvailableNpc(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "npcindex blueprint");

    int npc = args.get<int>(1).value();
    std::string blueprint(args[2].value());

    if (!_party.addAvailableMember(npc, blueprint)) {
        throw std::runtime_error("NPC is already available: " + std::to_string(npc));
    }
}

void Game::consoleSelectObjectById(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "id");
    int id = args.get<int>(1).value();

    std::shared_ptr<Object> object = getObjectById(id);
    if (!object) {
        throw std::runtime_error("Object not found");
    }

    getConsoleArea()->selectObject(object, /*force=*/true);
}

void Game::consoleSelectObjectByTag(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "tag");
    std::string_view tag = args[1].value();

    auto area = getConsoleArea();
    for (auto &object : area->objects()) {
        if (object->tag() == tag) {
            area->selectObject(object, /*force=*/true);
            return;
        }
    }

    throw std::runtime_error("Object not found");
}

void Game::consoleSelectLeader(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    getConsoleArea()->selectObject(getConsoleLeader(), /*force=*/true);
}

void Game::consoleSetFaction(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "number");
    Faction faction = args.getEnum<Faction>(1).value();
    getConsoleTargetCreature()->setFaction(faction);
}

void Game::consoleSetPosition(const ConsoleArgs &args) {
    consoleCheckUsage(args, 3, 3, "x y z");

    glm::vec3 pos(args.get<float>(1).value(),
                  args.get<float>(2).value(),
                  args.get<float>(3).value());

    std::shared_ptr<Creature> creature = getConsoleTargetCreature();
    std::shared_ptr<Area> area = getConsoleArea();

    creature->setPosition(pos);
    area->determineObjectRoom(*creature);

    auto leader = party().getLeader();
    if (creature == leader) {
        area->onPartyLeaderMoved(/*roomChanged=*/true);
    }
}

void Game::consoleProfessionalTools(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    std::vector<std::pair<std::string, int>> items = {
        // Ranged weapons
        {"g_w_blstrcrbn001", 1},
        {"g_w_blstrpstl001", 2},
        {"g_w_blstrrfl001", 1},
        {"g_w_bowcstr001", 1},
        {"g_w_dsrptpstl001", 2},
        {"g_w_dsrptrfl001", 1},
        {"g_w_ionblstr02", 2},
        {"g_w_ionrfl01", 1},
        {"g_w_rptnblstr01", 1},
        {"g_w_sonicpstl01", 2},
        {"g_w_sonicrfl01", 1},

        // Melee weapons
        {"g_w_dblsbr001", 1},
        {"g_w_dblswrd001", 1},
        {"g_w_gaffi001", 1},
        {"g_w_lghtsbr01", 2},
        {"g_w_lngswrd01", 2},
        {"g_w_stunbaton01", 1},
        {"g_w_waraxe001", 1},

        // Grenades
        {"g_w_adhsvgren001", 10},
        {"g_w_cryobgren001", 10},
        {"g_w_firegren001", 10},
        {"g_w_flashgren001", 10},
        {"g_w_fraggren01", 10},
        {"g_w_iongren01", 10},
        {"g_w_poisngren01", 10},
        {"g_w_sonicgren01", 10},
        {"g_w_stungren01", 10},
        {"g_w_thermldet01", 10},

        // Mines
        {"g_i_trapkit001", 10},
        {"g_i_trapkit004", 10},
        {"g_i_trapkit007", 10},
        {"g_i_trapkit010", 10},

        // Consumables
        {"g_i_frarmbnds01", 10},
        {"g_i_medeqpmnt01", 10},
        {"g_i_medeqpmnt04", 10},
        {"g_i_adrnaline001", 10},
        {"g_i_adrnaline002", 10},
        {"g_i_adrnaline003", 10},
    };

    std::shared_ptr<Creature> creature = getConsoleTargetCreature();
    if (!creature) {
        return;
    }
    for (auto &kv : items) {
        creature->addItem(kv.first, kv.second);
    }
}

void Game::consoleKillRoom(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    std::shared_ptr<Creature> target = getConsoleTargetCreature();
    Room *room = target->room();
    if (!room) {
        throw std::runtime_error("No room found for the selected creature");
    }

    auto leader = party().getLeader();
    bool killEnemies = target == leader;

    SmallSet<Creature *, 16> targets;
    for (Object *object : room->tenants()) {
        Creature *creature = dyn_cast<Creature>(object);
        if (!creature || creature->isDead()) {
            continue;
        }

        if (killEnemies) {
            // Kill the creatures hostile to the leader
            if (_services.game.reputes.getIsEnemy(*creature, *target)) {
                targets.insert(creature);
            }
        } else {
            // Kill all creatures with the same faction as the selected target
            if (target->faction() == creature->faction()) {
                targets.insert(creature);
            }
        }
    }

    for (Creature *creature : targets) {
        creature->damage(std::numeric_limits<int>::max(), nullptr);
    }
}

void Game::consoleAutoSkipEnable(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    _conversationAutoSkip.enabled = args.get<int>(1).value();
}

void Game::consoleAutoSkipEntries(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1024, "1|0 ...");

    auto &entries = _conversationAutoSkip.entries;
    entries = std::queue<bool>();

    if (args.size() <= 1) {
        return;
    }

    for (size_t i = 1; i < args.size(); ++i) {
        entries.push(args.get<int>(i).value());
    }
}

void Game::consoleAutoSkipReplies(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1024, "number|? ...");

    auto &replies = _conversationAutoSkip.replies;
    replies = std::queue<std::optional<int>>();

    if (args.size() <= 1) {
        return;
    }

    for (size_t i = 1; i < args.size(); ++i) {
        int val = args.get<int>(i).value();
        if (!val) {
            replies.push(std::optional<int>());
            continue;
        }
        replies.push(val - 1);
    }
}

void Game::consoleStartConversation(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[dlg_resref]");

    auto leader = getConsoleLeader();
    _captureHUDPresentation = false;
    auto resRef = args[1];
    if (resRef) {
        // No conversation replaces one under way, as none started otherwise does.
        if (_dialogUnderWay) {
            _console.printLine("startconversation: a conversation is under way");
            return;
        }
        startDialog(leader, std::string(resRef.value()), {}, _party.player());
        return;
    }

    auto target = getConsoleTargetObject();

    auto action = newAction<StartConversationAction>(target, "");
    leader->addAction(std::move(action));
}

void Game::consoleCutsceneAttack(const ConsoleArgs &args) {
    consoleCheckUsage(args, 4, 4, "target_id animation_id result damage");

    std::shared_ptr<Creature> actor = getConsoleTargetCreature();

    std::shared_ptr<Object> target = getObjectById(args.get<uint32_t>(1).value());
    if (!target) {
        throw std::runtime_error("Target not found");
    }

    const CutsceneAttack cutscene {args.get<int>(2).value(), args.get<int>(3).value(), args.get<int>(4).value()};
    _combat.scheduleAttack(*actor, target, FeatType::Invalid, cutscene);
}

void Game::consoleSetAbility(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "ability value");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<Ability> ability = args.getEnum<Ability>(1);
    if (!ability) {
        throw std::runtime_error("Invalid ability: must be a number");
    }
    std::optional<int> value = args.get<int>(2);
    if (!value) {
        throw std::runtime_error("Invalid value");
    }
    actor->attributes().setAbilityScore(ability.value(), value.value());
    if (ability.value() == Ability::Constitution) {
        actor->recalculatePermanentVitality();
    }
}

void Game::consoleSetSkill(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "skill value");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<SkillType> skill = args.getEnum<SkillType>(1);
    if (!skill) {
        throw std::runtime_error("Invalid skill: must be a number");
    }

    std::optional<int> value = args.get<int>(2);
    if (!value) {
        throw std::runtime_error("Invalid value");
    }
    actor->attributes().setSkillRank(skill.value(), value.value());
}

void Game::consoleAddOrRemoveFeat(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "feat");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<FeatType> feat = args.getEnum<FeatType>(1);
    if (!feat) {
        throw std::runtime_error("Invalid feat: must be a number");
    }

    CreatureAttributes &attrs = actor->attributes();
    if (args[0].value() == "addfeat") {
        attrs.addFeat(feat.value());
    } else {
        attrs.removeFeat(feat.value());
    }
    actor->recalculatePermanentVitality();
}

void Game::consoleAddOrRemoveSpell(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "spell");
    std::shared_ptr<Creature> actor = getConsoleTargetCreature();
    std::optional<SpellType> spell = args.getEnum<SpellType>(1);
    if (!spell) {
        throw std::runtime_error("Invalid spell: must be a number");
    }

    CreatureAttributes &attrs = actor->attributes();
    if (args[0].value() == "addspell") {
        attrs.addSpell(spell.value());
    } else {
        attrs.removeSpell(spell.value());
    }
}

void Game::consoleCastSpellAtObject(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 3, "spell ischeat item");

    auto leader = getConsoleLeader();

    std::optional<SpellType> spellType = args.getEnum<SpellType>(1);
    if (!spellType) {
        throw std::runtime_error("Invalid spell: must be a number");
    }

    std::shared_ptr<Spell> spell = _services.game.spells.get(spellType.value());
    if (!spell) {
        throw std::runtime_error("Unknown spell");
    }
    // A power of personal range goes on the leader whatever is selected, as
    // the personal action bar casts it.
    std::shared_ptr<Object> target = spell->personalRange() ? leader : getConsoleTargetObject();

    bool cheat = args.get<int>(2).value_or(false);
    std::optional<std::string_view> spellItem = args[3];
    std::optional<std::shared_ptr<Item>> item;
    if (spellItem) {
        for (const std::shared_ptr<Item> &inventoryItem : leader->items()) {
            if (inventoryItem->tag() == spellItem.value()) {
                item = inventoryItem;
                break;
            }
        }
        if (!cheat && !item) {
            throw std::runtime_error("Item is not in the inventory");
        }
    }

    auto action = newAction<CastSpellAtObjectAction>(
        spell, target, std::move(item), cheat);
    // The command carries where its target stands now.
    action->setCommandLocation(target->position());

    _combat.scheduleCast(*leader, action);
}

void Game::consoleOpenCloseDoor(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[triggerer_id]");

    auto target = dyn_cast<Door>(getConsoleTargetObject());
    if (!target) {
        throw std::runtime_error("Selected object must be a door");
    }

    auto triggerer_id = args.get<uint32_t>(1);
    std::shared_ptr<Object> triggerer;
    if (triggerer_id) {
        if (uint32_t id = triggerer_id.value()) {
            triggerer = getObjectById(id);
        }
    } else {
        triggerer = getConsoleLeader();
    }

    if (args[0].value() == "opendoor") {
        if (triggerer) {
            target->open(*triggerer);
            target->onOpen(triggerer->id());
        } else {
            target->open();
        }
    } else {
        target->close();
        if (triggerer) {
            target->onClosed(triggerer->id());
        }
    }
}

void Game::consoleListGames(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");

    // Indices must address the same list consoleLoadGame indexes.
    std::stringstream ss;
    unsigned index = 0;
    const char *newline = "";
    for (const auto &save : savedGames()) {
        ss << newline << "[" << index++ << "] "
           << save.descriptor.directory.filename().string();
        newline = "\n";
    }
    _console.printLine(ss.str());
}

void Game::consoleLoadGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "save_id");
    size_t id = *args.get<size_t>(1);
    auto saves = savedGames();
    if (id >= saves.size()) {
        throw std::runtime_error("Invalid savegame id");
    }
    loadGame(saves[id].descriptor);
}

void Game::consoleSaveGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, std::numeric_limits<size_t>::max(), "slot [name]");
    auto slot = args.get<uint32_t>(1);
    if (!slot) {
        throw std::runtime_error("Invalid save slot");
    }
    std::string name;
    for (size_t i = 2; i < args.size(); ++i) {
        if (!name.empty()) {
            name += " ";
        }
        name += std::string(*args[i]);
    }
    auto result = requestSave(
        {SaveKind::Developer, *slot, std::move(name), true});
    _console.printLine(result.message);
}

void Game::consoleStartPazaak(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    if (!_options.game.developer) {
        _console.printLine("pazaak: developer mode required");
        return;
    }
    if (_pazaakSession) {
        _console.printLine("pazaak: already active");
        return;
    }
    if (!_module || _screen != Screen::InGame) {
        _console.printLine("pazaak: no active in-game module");
        return;
    }

    std::shared_ptr<Object> selected(
        _pazaakDevelopmentSelectedObjectOverride.resolve());
    if (!selected) {
        if (auto area = _module->area()) {
            selected = area->selectedObject();
        }
    }

    std::string opponentName("Pazaak Opponent");
    if (selected && selected->type() == ObjectType::Creature) {
        if (!selected->name().empty()) {
            opponentName = selected->name();
        } else if (!selected->tag().empty()) {
            opponentName = selected->tag();
        }
    }

    if (!startDevelopmentPazaak(opponentName)) {
        _console.printLine("pazaak: development launch failed");
        return;
    }
    _console.printLine("pazaak: development match started against " + opponentName);
}

void Game::consoleMiniGameInfo(const ConsoleArgs &args) {
    auto area = getConsoleArea();
    if (!area->hasMinigame()) {
        _console.printLine("minigame: none");
        return;
    }
    const auto &mg = area->miniGame();
    auto slot = [](std::string &out, const char *name, const std::string &resRef) {
        if (!resRef.empty()) {
            out += str(boost::format(" %s=%s") % name % resRef);
        }
    };
    auto followerScripts = [&slot](const MinigameFollowerScriptSpec &sc) {
        std::string out;
        slot(out, "create", sc.onCreate);
        slot(out, "hitbullet", sc.onHitBullet);
        slot(out, "hitfollower", sc.onHitFollower);
        slot(out, "animevent", sc.onAnimEvent);
        slot(out, "heartbeat", sc.onHeartbeat);
        slot(out, "damage", sc.onDamage);
        slot(out, "death", sc.onDeath);
        slot(out, "fire", sc.onFire);
        slot(out, "hitobstacle", sc.onHitObstacle);
        slot(out, "loop", sc.onTrackLoop);
        slot(out, "accelerate", sc.onAccelerate);
        slot(out, "brake", sc.onBrake);
        slot(out, "hitworld", sc.onHitWorld);
        return out;
    };
    _console.printLine(str(boost::format("minigame: type=%s camfov=%.1f lataccel=%.3f movePerSec=%.3f inertia=%d bumpPlane=%u doBumping=%d")
                           % minigameTypeName(mg.type)
                           % mg.cameraViewAngle
                           % mg.lateralAccel
                           % mg.movementPerSec
                           % static_cast<int>(mg.useInertia)
                           % mg.bumpPlane
                           % static_cast<int>(mg.doBumping)));
    _console.printLine(str(boost::format("  player: cam=%s track=%s spd=[%.1f,%.1f] accel=%.3f (%.3f/s) hp=%u models=%zu music=%s")
                           % mg.player.cameraResRef
                           % mg.player.trackResRef
                           % mg.player.minimumSpeed
                           % mg.player.maximumSpeed
                           % mg.player.accelSecs
                           % mg.player.accelPerSecond
                           % mg.player.hitPoints
                           % mg.player.models.size()
                           % mg.music));
    _console.printLine(str(boost::format("  tunnel (deg): X=[%.1f,%.1f] Y=[%.1f,%.1f] Z=[%.1f,%.1f]")
                           % mg.player.tunnelXNeg % mg.player.tunnelXPos
                           % mg.player.tunnelYNeg % mg.player.tunnelYPos
                           % mg.player.tunnelZNeg % mg.player.tunnelZPos));
    _console.printLine(str(boost::format("  tracks=%zu enemies=%zu obstacles=%zu")
                           % mg.trackResRefs.size()
                           % mg.enemies.size()
                           % mg.obstacles.size()));
    for (size_t i = 0; i < mg.trackResRefs.size(); ++i) {
        _console.printLine(str(boost::format("    track[%zu] %s") % i % mg.trackResRefs[i]));
    }
    for (size_t i = 0; i < mg.enemies.size(); ++i) {
        const auto &e = mg.enemies[i];
        _console.printLine(str(boost::format("    enemy[%zu] track=%s hp=%u models=%zu scripts:%s")
                               % i % e.trackResRef % e.hitPoints % e.models.size() % followerScripts(e.scripts)));
    }
    for (size_t i = 0; i < mg.obstacles.size(); ++i) {
        const auto &o = mg.obstacles[i];
        std::string scripts;
        slot(scripts, "create", o.scripts.onCreate);
        slot(scripts, "hitbullet", o.scripts.onHitBullet);
        slot(scripts, "hitfollower", o.scripts.onHitFollower);
        slot(scripts, "animevent", o.scripts.onAnimEvent);
        slot(scripts, "heartbeat", o.scripts.onHeartbeat);
        _console.printLine(str(boost::format("    obstacle[%zu] name=%s scripts:%s") % i % o.name % scripts));
    }
    if (auto layout = _services.resource.layouts.get(area->name())) {
        auto placement = layout->findTrackByName(mg.player.trackResRef);
        if (placement) {
            const auto &p = placement->get().position;
            _console.printLine(str(boost::format("  lyt tracks=%zu playerTrack=%s pos=[%.1f,%.1f,%.1f]")
                                   % layout->tracks.size() % mg.player.trackResRef % p.x % p.y % p.z));
        } else {
            _console.printLine(str(boost::format("  lyt tracks=%zu playerTrack=%s pos=<not found>")
                                   % layout->tracks.size() % mg.player.trackResRef));
        }
        size_t obstaclesMatched = 0;
        for (const auto &obs : mg.obstacles) {
            if (layout->findObstacleByName(obs.name)) {
                ++obstaclesMatched;
            }
        }
        _console.printLine(str(boost::format("  lyt obstacles=%zu (matched %zu of %zu .are obstacles)")
                               % layout->obstacles.size() % obstaclesMatched % mg.obstacles.size()));
    }
    _console.printLine("  player scripts:" + followerScripts(mg.player.scripts));
}

void Game::consoleStartSwoopRace(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    auto area = _module ? _module->area() : nullptr;
    if (!area) {
        _console.printLine("swoop: no module loaded");
        return;
    }
    if (!area->hasMinigame() || area->miniGame().type != MinigameType::SwoopRace) {
        _console.printLine("swoop: current area has no swoop minigame");
        return;
    }
    // A race already running starts again from its creation scripts.
    endSwoopRace();
    _console.printLine(startSwoopRace() ? "swoop: race started" : "swoop: the race did not start");
}

void Game::consoleSwoopState(const ConsoleArgs &args) {
    auto session = _minigameSession.get();
    auto player = session ? session->player() : nullptr;
    if (!player) {
        _console.printLine("swoop: not active");
        return;
    }
    const glm::vec3 &pos = player->position;
    _console.printLine(str(boost::format("swoop: elapsed=%.2f speed=%.1f max=%.1f offset=%.2f trackTime=%.2f/%.2f pos=[%.1f,%.1f,%.1f] hp=%d enemies=%d obstacles=%d scripts=%zu")
                           % session->elapsed()
                           % session->motion().speed()
                           % session->motion().maxSpeed()
                           % session->motion().offset().x
                           % player->trackTime
                           % player->track.length()
                           % pos.x % pos.y % pos.z
                           % player->hitPoints
                           % session->enemyCount()
                           % session->obstacleCount()
                           % session->scriptsRun()));
}

void Game::consoleStartTurret(const ConsoleArgs &args) {
    openTurret();
}

void Game::consoleStartTurretGame(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "module");

    std::string target(boost::to_lower_copy(std::string(args[1].value())));
    std::string originModule(_module ? _module->name() : "");
    bool alreadyActive = _turretLifecycle.active || _pendingTurret.active || _turret.isActive();

    auto error = validateTurretRequest(target,
                                       originModule,
                                       _moduleNames.count(target) > 0,
                                       alreadyActive);
    if (error != TurretRequestError::None) {
        _console.printLine(str(boost::format("turret: %s") % turretRequestErrorMessage(error)));
        return;
    }

    // Capture the origin now: the transition is deferred, and by the time it
    // runs the current module is already gone.
    _pendingTurret = PendingTurretRequest();
    _pendingTurret.active = true;
    _pendingTurret.targetModule = target;
    _pendingTurret.originModule = originModule;
    if (auto leader = _party.getLeader()) {
        _pendingTurret.originPosition = leader->position();
        _pendingTurret.originFacing = leader->getFacing();
        _pendingTurret.haveOrigin = true;
    }

    // Go through the normal deferred transition, which starts the minigame
    // exactly as a script entry would.
    scheduleModuleTransition(target, "");

    _console.printLine(str(boost::format("turret: lifecycle scheduled origin=%s target=%s")
                           % originModule % target));
}

void Game::consoleFinishTurret(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 1, "[count]");
    if (!_turret.isActive()) {
        _console.printLine("turret: not active");
        return;
    }
    // Each is hit as a bolt would hit it, through its own damage and death
    // scripts.
    auto enemies = _turret.listedEnemies();
    size_t count = static_cast<size_t>(args.get<int>(1).value_or(static_cast<int>(enemies.size())));
    size_t struck = 0;
    for (auto enemy : enemies) {
        if (struck == count) {
            break;
        }
        _turret.adjustHitPoints(*enemy, -enemy->hitPoints);
        ++struck;
    }
    _console.printLine(str(boost::format("turret: struck %zu of %zu enemies") % struck % enemies.size()));
}

void Game::consoleTurretAim(const ConsoleArgs &args) {
    consoleCheckUsage(args, 2, 2, "pitch yaw");
    if (!_turret.isActive()) {
        _console.printLine("turret: not active");
        return;
    }
    auto &motion = _turret.motion();
    motion.setOffset(glm::vec3(args.get<float>(1).value(), motion.offset().y, args.get<float>(2).value()));
    _console.printLine(str(boost::format("turret: aim pitch=%.1f yaw=%.1f") % motion.offset().x % motion.offset().z));
}

void Game::consoleTurretFire(const ConsoleArgs &args) {
    consoleCheckUsage(args, 0, 0, "");
    if (!_turret.isActive()) {
        _console.printLine("turret: not active");
        return;
    }
    _turret.pullTrigger();
}

void Game::consoleStopTurret(const ConsoleArgs &args) {
    // If a lifecycle session is active, return to origin safely; otherwise stop
    // in place.
    exitTurret();
}

void Game::consoleTurretState(const ConsoleArgs &args) {
    if (!_turret.isActive()) {
        _console.printLine("turret: not active");
        return;
    }
    glm::vec3 pos = _turret.position();
    auto player = _turret.player();
    _console.printLine(str(boost::format("turret: offset=[%.1f,%.1f,%.1f] hp=%d/%d enemies=%zu obstacles=%zu bullets=%zu elapsed=%.1f pos=[%.1f,%.1f,%.1f] speed=%.0f track=%s")
                           % _turret.motion().offset().x
                           % _turret.motion().offset().y
                           % _turret.motion().offset().z
                           % (player ? player->hitPoints : 0)
                           % (player ? player->maxHitPoints : 0)
                           % _turret.listedEnemies().size()
                           % _turret.listedObstacles().size()
                           % _turret.bulletCount()
                           % _turret.elapsed()
                           % pos.x % pos.y % pos.z
                           % _turret.motion().speed()
                           % (_turret.motion().isTrackPlaying() ? "playing" : "stopped")));
}

void Game::consoleShowImGui(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    _showImGui = show;
}

void Game::consoleShowPath(const ConsoleArgs &args) {
    consoleCheckUsage(args, 1, 1, "1|0");
    bool show = args.get<int>(1).value();
    setShowPath(show);
}

} // namespace game

} // namespace reone
