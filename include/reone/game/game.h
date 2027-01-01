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

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "reone/audio/source.h"
#include "reone/graphics/cursor.h"
#include "reone/graphics/types.h"
#include "reone/input/event.h"
#include "reone/movie/movie.h"
#include "reone/resource/parser/gff/gvt.h"
#include "reone/resource/parser/gff/nfo.h"
#include "reone/script/routines.h"
#include "reone/system/logutil.h"

#include "action.h"
#include "areamusicplayer.h"
#include "combat.h"
#include "console.h"
#include "di/services.h"
#include "effect.h"
#include "event.h"
#include "floatingtext.h"
#include "gamepadrumble.h"
#include "gamepads.h"
#include "globalfade.h"
#include "gui/conversationautoskip.h"
#include "gui/popupcolors.h"
#include "journal.h"
#include "loadscreenhints.h"
#include "location.h"
#include "messagelog.h"
#include "object.h"
#include "object/item.h"
#include "options.h"
#include "party.h"
#include "pazaaksession.h"
#include "presentationpointer.h"
#include "resourceretirement.h"
#include "savedgame.h"
#include "savegame.h"
#include "saveprovenance.h"
#include "script/runner.h"
#include "statussummary.h"
#include "swooprace.h"
#include "talent.h"
#include "turret.h"
#include "worldtime.h"

namespace reone {

namespace gui {

class GUI;

}

namespace graphics {

class Font;
class Texture;

}

namespace resource {

class IModulePreparation;
class PreparedModuleLoad;
class SaveWorkingState;

}

namespace game {

class AnimatedCamera;
class Area;
class AreaOfEffect;
class Camera;
class Creature;
class DialogCamera;
class Door;
class Encounter;
class FirstPersonCamera;
class Module;
class Placeable;
class Sound;
class StaticCamera;
class Store;
class ThirdPersonCamera;
class Trigger;
class Waypoint;

class CharacterGeneration;
class ComputerGUI;
class ConfirmPopup;
class ContainerGUI;
class Conversation;
class CreditsGUI;
class DeathDisplay;
class DialogGUI;
class GalaxyMap;
class GameGUI;
class HUD;
class InGameMenu;
class LabStationPanel;
class LoadingScreen;
class MainMenu;
class Map;
class OptionsMenu;
class PartySelection;
class PazaakBoardGUI;
class PazaakSetupGUI;
class PazaakWagerGUI;
class SaveLoad;
class StoreGUI;
class UpgradeSelectionGUI;

enum class AbilitiesView;

struct CameraStyle;
struct TrapTypeRow;
struct UpgradeScreenRequest;

enum class InventoryFilter;

/** When downed party members recover, counted in world time, which stands still while the game is paused. */
class TemporaryDeathRecovery {
public:
    /** While a member is down, the area is scanned for hostiles this often. */
    static constexpr std::uint32_t kHostileScanMilliseconds = 1000;
    /** Members recover once no hostile has been seen for this long. */
    static constexpr std::uint32_t kSafeMilliseconds = 5000;

    /** A new session starts both counters at zero, from its first sample. */
    void reset() {
        _lastSample.reset();
        _hostileScanElapsed = 0;
        _safeElapsed = 0;
    }

    /**
     * Advance to the world time now; a clock set back has not advanced.
     * Returns whether the downed members recover.
     *
     * @param hasTemporaryDeath a party member is down
     * @param scan whether a hostile creature sees a party member
     */
    template <class HostileScan>
    bool sample(std::uint64_t now, bool hasTemporaryDeath, HostileScan scan) {
        // A step longer than a scan and the safe wait together counts as that
        // long: it is long enough for both, and the counters stay small.
        const std::uint64_t step = _lastSample && now > *_lastSample ? now - *_lastSample : 0;
        const auto elapsed = static_cast<std::uint32_t>(std::min<std::uint64_t>(step, kHostileScanMilliseconds + kSafeMilliseconds));
        _lastSample = now;
        return update(elapsed, hasTemporaryDeath, scan);
    }

    /** As sample, by the milliseconds elapsed since the last call. */
    template <class HostileScan>
    bool update(std::uint32_t elapsedMilliseconds, bool hasTemporaryDeath, HostileScan scan) {
        if (!hasTemporaryDeath) {
            // The scan accumulator survives a no-down-member gap.
            _safeElapsed = 0;
            return false;
        }
        _hostileScanElapsed += elapsedMilliseconds;
        if (_hostileScanElapsed > kHostileScanMilliseconds) {
            // The next scan is timed from when this one was due. However many
            // came due at once, one is made.
            _hostileScanElapsed %= kHostileScanMilliseconds;
            if (scan()) {
                _safeElapsed = 0;
                return false;
            }
        }
        _safeElapsed += elapsedMilliseconds;
        return _safeElapsed > kSafeMilliseconds;
    }

private:
    std::optional<std::uint64_t> _lastSample;
    std::uint32_t _hostileScanElapsed {0};
    std::uint32_t _safeElapsed {0};
};

enum class ModuleLoadContext {
    FreshModule,
    InitialTemplateRestore,
    InitialSaveRestore,
    SavedModuleTransition,
};

ModuleLoadContext resolveModuleLoadContext(
    bool initialSaveRestore,
    bool savedModuleSnapshot);

bool restoresSavedWorld(ModuleLoadContext context);
bool restoresSavedSession(ModuleLoadContext context);
bool preservesSavedPlacement(ModuleLoadContext context);

struct SavedObjectReference;
struct SerializedScriptSituation;
class SavedScriptContinuation;
class ModuleSnapshotBuilder;

class Game : boost::noncopyable {
public:
    enum class Screen {
        None,
        MainMenu,
        /** The options opened from the main menu. */
        Options,
        Loading,
        CharacterGeneration,
        InGame,
        InGameMenu,
        Conversation,
        Container,
        Store,
        PartySelection,
        SaveLoad,
        GalaxyMap,
        UpgradeSelection,
        LabStation,
        SwoopRace,
        PazaakWager,
        PazaakSetup,
        PazaakBoard,
        Turret,
        Death
    };

    Game(
        resource::GameID gameId,
        std::filesystem::path path,
        OptionsView &options,
        ServicesView &services,
        IConsole &console,
        std::shared_ptr<PresentationPointer> pointer = nullptr);

    /** Takes back the obstruction test it gave the audio mixer, which calls into the game. */
    ~Game();

    void init();

    bool handle(const input::Event &event);
    void update(float frameTime);
    void render();

    /**
     * Report, and clear, whether a break in gameplay time has occurred since
     * the last call.
     *
     * Loading a module blocks for as long as reading it takes, and writing a
     * save for as long as that takes, and that wall time is not time the game
     * world experienced. The caller owns the frame clock, so it is the caller
     * that has to open a new epoch; this only says that one is due.
     */
    bool consumeTimingDiscontinuity();

    /**
     * Shows a frame while a load is under way or a save is written: services
     * the window, has the game draw with renderLoadFrame, presents it and
     * keeps sound playing. Returns false when the application is to quit,
     * which ends a load; a save is written to its end.
     */
    using LoadFramePump = std::function<bool()>;
    void setLoadFramePump(LoadFramePump pump) { _loadFramePump = std::move(pump); }
    /** Draws what a loading frame shows: the loading screen or a movie, never the world being built. */
    void renderLoadFrame();
    /**
     * The frame last drawn with render has been presented. One drawn between
     * two steps of a load counts as a frame of the load.
     */
    void framePresented();
    /**
     * A point in a module load, or in writing a save, between two pieces of
     * work. When a frame is due one is shown; otherwise this costs a clock
     * read.
     */
    void loadYield();
    /** A yield where the loading bar moves on to the given progress. */
    void loadProgress(int progress);

    /**
     * @return where the system cursor is to be moved, in screen coordinates,
     * once; empty while it stays where it is
     */
    std::optional<glm::ivec2> consumePointerWarp();

    /**
     * @return the strength of a controller's left and right motors, 0 to 1 and
     * by the option for it; none while a movie plays, while a pause, a menu or
     * a transition holds the world, while a fade covers it, or on a screen with
     * no world behind it
     */
    glm::vec2 rumbleStrength() const;

    /**
     * Play a movie whose file is found, recording it as seen; a movie not
     * found plays nothing. The queued movies not yet played play first, the
     * movie after them unless it is one of them, and the queue is emptied;
     * a movie already playing plays to its end first.
     *
     * @param streamingMusic whether area music set to play through movies
     *        plays on while the queued movies and this one run
     * @return whether the movie is to play
     */
    bool playVideo(const std::string &name, bool streamingMusic = false);
    /**
     * QueueMovie: add a movie whose file is found to the script's movie
     * queue, unless it is there, and record it as seen. One queued as not
     * \p skippable plays to its end.
     */
    void queueMovie(const std::string &name, bool skippable);
    /**
     * Tells TSL's scripts, in GBL_GAME_COMPLETE, the completion record kept
     * from the games before: from 0 to the most a global number holds.
     */
    void tellGameCompleted();
    /**
     * PlayMovieQueue: play the script's movie queue in its order, before any
     * movies waiting for a module transition, and empty the queue; whether a
     * movie plays. In KotOR a queue holding the evil ending's movie begins the
     * evil ending: its music starts over as every list of movies starts, and
     * plays until the credits end.
     */
    bool playMovieQueue();

    /** Show a talk-table string as the loading screen's hint; 0 shows none. */
    void setLoadScreenHint(int strRef);
    /**
     * Show the next hint on the loading screen: the next story hint of the
     * module's area, or the next gameplay hint.
     */
    void showNextLoadScreenHint(const std::string &moduleName, bool story);
    /** The picture the loading screen shows. */
    const std::string &loadScreenImage() const { return _loadScreenImage; }
    /** The loading screen's progress, from 0 to 100. */
    int loadScreenProgress() const { return _loadScreenProgress; }
    /** The hint's text the loading screen shows under the picture. */
    const std::string &loadScreenHint() const { return _loadScreenHint; }
    /** Whether the loading screen covers a save. */
    bool loadScreenSaving() const { return _loadScreenSaving; }

    bool isPaused() const { return _paused; }
    /**
     * The player's pause, or a menu that pauses the world the same way: the
     * clock stands still, actions still run, and combat and conversation
     * starts wait.
     */
    bool holdsWorld() const;
    /**
     * The seconds the world's clock goes through in the current frame: none
     * while a pause or a menu holds the world, or while time is stopped.
     */
    float worldClockStep() const { return _worldClockStep; }
    /** The share of full speed the world runs at: less than one only under the sequel's gameover panel. */
    float deathTimeScale() const { return _deathTimeScale; }
    /**
     * Whether a conversation may speak its first line now. Conversations may
     * speak once a second has passed since the player arrived in a module, a
     * save was written or a load was given up, by a clock that runs at the
     * game's speed and stands still while the world is held, time is stopped
     * or a movie plays, and never while play is paused. Once passed, the wait
     * stays passed until the next of these, or until the module is left.
     */
    bool passDialogGate();
    bool isFreeLook() const { return _freeLook; }
    /** Who has the player's keys. */
    InputClass inputClass() const { return _inputClass; }
    /**
     * Hands the player's keys to \p inputClass; handing them to the class that
     * has them changes nothing. Play shows play's HUD and takes the input
     * back from the menus. The menus take the input and, when \p hidesHUD,
     * hide play's HUD. A conversation lets go of the object under the
     * pointer. A minigame needs the area's minigame: it lets go of the object
     * under the pointer, takes play's HUD down and starts the area's turret
     * unless a minigame is running or a module load is under way; without one
     * the keys stay where they are.
     * While the minigame has the keys, play's camera takes no turn or tilt
     * from them. Play, after an arrival in a minigame area took the leader
     * out of the scene, puts the leader of the moment back.
     */
    void setInputClass(InputClass inputClass, bool hidesHUD = true);
    /**
     * Whether an arrival in a minigame area took the leader out of the scene,
     * so that play has no creature it controls and every creature is drawn.
     */
    bool minigameTookLeader() const { return _minigameTookLeader; }
    /**
     * Whether a key pressed in \p inputClass reaches play: a key bound to one
     * of play's events only in the input classes whose keymap column takes
     * that event, any other key always.
     */
    bool inputClassTakesKey(input::KeyCode key, InputClass inputClass) const;
    /** The input classes whose columns of keymap.2da's row \p row take its event, one bit per class. */
    static int inputClassesOfRow(const resource::TwoDA &keymap, int row);
    /** The same for a controller's button, by the row's label; none for a row the table lacks. */
    static int buttonClassesOfRow(const resource::TwoDA &keymap, const std::string &label);
    /**
     * Free look ends other than by one of its own ways out: at the first line
     * of a conversation under which it was entered, or when its camera takes
     * the view. Its video effect goes, the camera returns behind the leader,
     * the pointer is freed and keys free look had go back to play, but the HUD
     * stays hidden until the conversation ends or the module is left.
     */
    void endFreeLook();
    /**
     * A conversation closes: play's HUD is drawn again, and keys it still has
     * go to the running minigame, if there is one, or to play. Free look goes
     * on.
     */
    void finishConversationPresentation();
    /**
     * What took the keys for the menus closes and gives them back to the class
     * it found, or, when that was a conversation, free look or a minigame that
     * has ended since, as each gives them back itself. Keys the menus no
     * longer have stay where they are.
     */
    void giveBackInputClass(InputClass inputClass);
    /**
     * The running conversation's camera has taken the view, whether or not it
     * still shows it: the conversation then listens and sees rooms from
     * whichever camera shows the scene.
     */
    bool conversationHasTakenView() const;
    /**
     * While blocked, by a conversation handed to the player character, the
     * player's presses, pointer motion and wheel are ignored, except by a
     * movie playing; releases still arrive, so nothing stays held. A pending
     * area transition holds them the same way on its own.
     */
    void setPlayerInputBlocked(bool blocked) { _playerInputBlocked = blocked; }
    /**
     * The player's input is blocked, or held by a pending area transition: keys
     * already held neither steer nor turn the camera meanwhile.
     */
    bool isPlayerInputHeld() const;
    /**
     * Whether the left button is held: every left press sets it and every
     * left release clears it, whatever screen takes them; a quick load, and
     * entering a module, clear it too.
     */
    bool isLeftButtonHeld() const { return _leftButtonHeld; }
    /** The left press being handled, or still held, is used up: its release does nothing, whatever comes on screen before it. */
    void useUpLeftPress() { _leftPressUsedUp = true; }
    /**
     * Whether the right button or a look-about key holds mouse look. The hold
     * outlasts areas and modules. In KotOR only the right button, the
     * look-about keys, the quick-load key and binding new keys change it, and
     * the right button's press and release reach it on every screen; in both
     * games a look-about key's release does. In TSL the quick-load key,
     * binding new keys, stopping play's camera, a screen opening over play and
     * starting a module end it too.
     */
    bool isMouseLookHeld() const { return _mouseLookHeld; }
    /** Starts or ends the mouse-look hold of the right button or a look-about key. */
    void setMouseLookHeld(bool held) { _mouseLookHeld = held; }
    /** Where the controllers' sticks stand. */
    const Gamepads &gamepads() const { return _gamepads; }
    /** Tells whether any controller is connected. Without one none is in use. */
    void setControllerConnected(bool connected);
    bool isControllerConnected() const { return _controllerConnected; }
    /**
     * Whether the player uses a controller: from a button pressed, or a stick
     * or a trigger moved, until the mouse or a key is used.
     */
    bool isControllerInUse() const { return _controllerInUse; }
    /**
     * Whether the screens take the layouts made for a controller, where the
     * game has them, and the texts and the tooltips name its buttons, as the
     * options have it (ControllerScreens). Those on the screen change once
     * play or the title screen is back.
     */
    bool usesControllerScreens() const;
    /** Whether the texts name a controller's buttons: with its screens, while there is one. */
    bool namesControllerButtons() const;
    /** The string to show for \p strRef: a controller's text in its place, if there is one, while its buttons are named. */
    int textForDevice(int strRef) const;
    /** The same for a line that reads \p text, unless that is not the text of \p strRef. */
    std::string lineForDevice(const std::string &text, int strRef) const;
    /**
     * Sets what the buttons of the controller in use are called, by the key
     * each makes; empty while there is none. With a controller's screens the
     * texts and tooltips that name a key name the button that does the same,
     * where there is one.
     */
    void setControllerButtonNames(std::map<input::KeyCode, std::string> names);
    /**
     * How the right stick turns play's camera: across, then up. It does while
     * the camera's turn keys would: in play and in free look, unless something
     * over play has the input.
     */
    glm::vec2 cameraStick() const;
    /**
     * How a controller's sticks steer a minigame: across, then up, each from
     * -1 to 1, as far as they are tilted. The two add up.
     */
    glm::vec2 minigameStick() const;
    /** Stops the leader's steering and the camera's turning; in TSL it ends the mouse-look hold too. */
    void stopMovement();
    /** The leader's drive comes to rest at once, as at a quick save or load, a conversation, a script's movie or a change of leader. */
    void resetDriveAcceleration();
    /**
     * For the given world milliseconds from now, a click neither starts a
     * conversation nor uses a placeable.
     */
    void markNoClickEvent(uint32_t milliseconds);
    /** Whether a click may start a conversation or use a placeable. */
    bool canClick() const;
    bool isTSL() const { return _gameId == resource::GameID::TSL; }
    /** KotOR: whether the dancedancemalak console cheat was entered, which GetCheatCode(0) answers. */
    bool isDanceDanceMalak() const { return _danceDanceMalak; }
    resource::GameID gameId() const { return _gameId; }

    Camera *getActiveCamera() const;

    OptionsView &options() { return _options; }
    const OptionsView &options() const { return _options; }
    Party &party() { return _party; }
    const Party &party() const { return _party; }
    Combat &combat() { return _combat; }
    const Combat &combat() const { return _combat; }
    Journal &journal() { return _journal; }
    /** The inventory's filter, kept from one session to the next. */
    InventoryFilter inventoryFilter() const { return _inventoryFilter; }
    void setInventoryFilter(InventoryFilter filter) { _inventoryFilter = filter; }
    MessageLog &messageLog() { return _messageLog; }
    FloatingText &floatingText() { return _floatingText; }
    GamepadRumble &rumble() { return _rumble; }
    /**
     * Plays the pattern of \p cue for something at \p position, when the party
     * leader is within its cutoff, or in a conversation the point sounds are
     * heard from. It fades over the farther half of that.
     */
    void playRumbleNear(const RumbleCue &cue, const glm::vec3 &position);
    ScriptRunner &scriptRunner() { return *_scriptRunner; }
    /** The script runner, or null until the game is initialised. */
    ScriptRunner *scriptRunnerOrNull() { return _scriptRunner.get(); }
    /** The abilities screen's view, kept from one session to the next. */
    AbilitiesView abilitiesView() const { return _abilitiesView; }
    void setAbilitiesView(AbilitiesView view) { _abilitiesView = view; }
    /** The next place in the order in which creatures join their factions. */
    uint32_t nextFactionJoinOrder() { return ++_factionJoinOrder; }
    Map &map() { return *_map; }
    script::IRoutines &routines() { return *_routines; }

    std::shared_ptr<Module> module() const { return _module; }
    /**
     * The area creatures are built for: the one loading, while it loads, and
     * else the module's. Null when there is neither.
     */
    const Area *buildingArea() const;
    CameraType cameraType() const { return _cameraType; }
    /** A script's camera mode in which the follow camera, pushed in by a wall, eases back out. */
    static constexpr int kStiffChaseCameraMode = 2;
    /**
     * The camera modes the engine sets as the camera changes: the follow
     * camera on a stick, a conversation's or a cutscene's, free look and
     * combat. A script's modes are below these.
     */
    static constexpr int kOnAStickCameraMode = 3;
    static constexpr int kDialogCameraMode = 4;
    static constexpr int kFreeLookCameraMode = 5;
    static constexpr int kCombatCameraMode = 6;

    /**
     * A script's camera mode for the player. It holds until the engine sets
     * another as the camera next changes, a module loads or the session
     * ends. Under a script's mode, 0 to 2, the follow camera turns as a
     * script's camera command tells it. TSL's dialog mode, 4, also turns off
     * the Force Sight look.
     */
    void setCameraMode(int mode);
    /** The live camera mode: the engine's for the camera that shows the scene, or a script's since. */
    int cameraMode() const { return _cameraMode; }
    /** Whether a script's camera mode, 0 to 2, holds the follow camera. */
    bool isScriptCameraMode() const { return _cameraMode >= 0 && _cameraMode < kOnAStickCameraMode; }
    const std::set<std::string> &moduleNames() const { return _moduleNames; }
    const std::set<std::string> &saveNames() const { return _saveNames; }

    void initLocalServices();
    std::shared_ptr<Spell> getSpell(SpellType type) const;
    void setSceneSurfaces();

    void setCursorType(resource::CursorType type);
    /**
     * Asks for play to be paused or unpaused at the end of the frame. The
     * frame takes the first request that would change the pause, and a
     * request back to how play stands withdraws it; a request is refused
     * while the area waits on a transition. \p autoPause marks a pause that
     * counts as an autopause; an unpause ends any autopause.
     */
    void setPaused(bool paused, PauseReason reason = PauseReason::Other, bool autoPause = false);
    /** Pauses or unpauses play at once, dropping any request. */
    void setPausedNow(bool paused);
    /** Whether play is paused, or will be once the frame takes its request at its end. */
    bool isPausedAtFrameEnd() const { return _pauseRequest ? _pauseRequest->paused : _paused; }
    /**
     * The player's pause control: toggles play and ends any autopause. While
     * a conversation is under way it only unpauses. Returns whether play will
     * be paused.
     */
    bool togglePlayerPause() {
        const bool pause = !isPausedAtFrameEnd();
        if (pause && _dialogUnderWay) {
            return false;
        }
        setPaused(pause, PauseReason::Player);
        return isPausedAtFrameEnd();
    }
    PauseReason pauseReason() const { return _pauseReason; }
    /** Gives the pause play is in another reason, which the pause indicator then shows. */
    void setPauseReason(PauseReason reason) { _pauseReason = reason; }

    // Time stop

    /**
     * While time is stopped the world clock stands still and only the objects
     * excluded from the stop act; they run on a clock of their own, which
     * rejoins world time whenever the stop starts or ends.
     */
    bool isTimeStopped() const { return _timeStopped; }
    /** Starts or ends the time stop; the excluded objects' clock rejoins world time. */
    void toggleTimeStop();
    /** \p object acts through the time stop. */
    void addTimeStopExclusion(Object &object);
    /** \p object no longer acts through the time stop. */
    void removeTimeStopExclusion(const Object &object);
    /** Whether \p object acts through the time stop. */
    bool isExcludedFromTimeStop(const Object &object) const;
    /** Whether \p object is held still by the time stop. */
    bool isFrozenByTimeStop(const Object &object) const {
        return _timeStopped && !isExcludedFromTimeStop(object);
    }
    /** The time the object lives by: its own clock while it acts in a time stop. */
    uint64_t activeTimeMilliseconds(const Object &object) const {
        return _timeStopped && isExcludedFromTimeStop(object) ? _timeStopMilliseconds : _worldTimeMilliseconds;
    }
    /** The calendar day and the time of day of the object's own time. */
    uint32_t activeTimeDay(const Object &object) const {
        return calendarDay(activeTimeMilliseconds(object));
    }
    uint32_t activeTimeOfDay(const Object &object) const {
        return calendarTimeOfDay(activeTimeMilliseconds(object));
    }
    /** The object's own milliseconds since a calendar day and time; none for a moment still ahead. */
    uint64_t activeTimeSince(const Object &object, uint32_t day, uint32_t time) const {
        return millisecondsSince(activeTimeMilliseconds(object), day, time);
    }
    /** Time stands still only while an excluded creature keeps a Time Stop effect. */
    void updateTimeStop();

    // END Time stop

    /** A pause key: toggles play, with the pause tutorial or the action sound. */
    void pressPauseKey();
    /** The HUD pause toggle: toggles play and asks for the pause tutorial. */
    void pressPauseButton();
    /**
     * The player's stealth control: the leader uses its Stealth skill, once
     * the party is in solo mode or has no one else. A leader in a fight is
     * refused at once.
     */
    void requestStealth();
    /**
     * Ask whether to switch solo mode (and, for stealth, then use the skill).
     * The query has the keys while it is up, as a message box does, and takes
     * play's HUD down.
     */
    void showSoloModeQuery(bool forStealth);
    void updateSoloModeQuery();
    /**
     * Conversation locks set by scripts, kept for the whole session: a
     * creature with its orientation locked is not turned toward the other
     * speaker, and one with head-follow locked turns its body instead of its head.
     */
    void setDialogOrientationLocked(uint32_t objectId, bool locked) {
        if (locked) {
            _dialogOrientationLocks.insert(objectId);
        } else {
            _dialogOrientationLocks.erase(objectId);
        }
    }
    bool isDialogOrientationLocked(uint32_t objectId) const { return _dialogOrientationLocks.count(objectId) > 0; }
    void setDialogHeadFollowLocked(uint32_t objectId, bool locked) {
        if (locked) {
            _dialogHeadFollowLocks.insert(objectId);
        } else {
            _dialogHeadFollowLocks.erase(objectId);
        }
    }
    bool isDialogHeadFollowLocked(uint32_t objectId) const { return _dialogHeadFollowLocks.count(objectId) > 0; }
    /**
     * The party leader, rather than the player character, answers in
     * conversations. A script starting a conversation asks for it or not; it
     * holds until a conversation ends.
     */
    void setLeaderAnswersInDialog(bool leader) { _leaderAnswersInDialog = leader; }
    /** The party leader, rather than the player character, answers in conversations. */
    bool leaderAnswersInDialog() const { return _leaderAnswersInDialog; }
    /**
     * Whether a conversation is under way: from the moment one is asked for,
     * by a click to talk or a script, through the walk to the one talked to,
     * until it ends, its start fails or its request is dropped, or a module
     * starts.
     */
    bool isDialogUnderWay() const { return _dialogUnderWay; }
    /** Once no conversation is under way, a pointer its lines hid shows again. */
    void setDialogUnderWay(bool underWay) {
        _dialogUnderWay = underWay;
        if (!underWay) {
            _conversationHidesPointer = false;
            _conversationIgnoresStartRange = false;
        }
    }
    /**
     * A conversation's line hides the pointer while it plays; replies listed
     * to choose from show it again.
     */
    void setConversationHidesPointer(bool hides) { _conversationHidesPointer = hides; }

    /**
     * Show a message box dismissed with OK, with the icon \p iconResRef names
     * if any (see ConfirmPopup::show), in the given colours or in those the
     * box has, sounding as it opens unless \p openSound is false. False when
     * the popup cannot be loaded.
     */
    bool showMessagePopup(
        const std::string &message,
        const std::string &iconResRef = "",
        std::function<void()> onConfirm = {},
        const std::optional<PopupColors> &colors = std::nullopt,
        bool openSound = true);
    /**
     * A message box that holds play: TSL's scripts show one, and so does a
     * quick save or an autosave that fails. It shows \p text with the icon
     * \p iconResRef when it names one. Play pauses while it shows, unless it is
     * paused already or a conversation is under way. \p onClosed is called when
     * the player closes it, not when something else takes it away.
     */
    void showScriptMessageBox(const std::string &text, const std::string &iconResRef = "", std::function<void()> onClosed = {});
    /**
     * Show a Yes/No message box, in the given colours or in those the box
     * has, sounding as it opens unless \p openSound is false. False when the
     * popup cannot be loaded.
     */
    bool showConfirmPopup(
        const std::string &message,
        std::function<void()> onConfirm,
        std::function<void()> onCancel = {},
        const std::optional<PopupColors> &colors = std::nullopt,
        bool openSound = true);
    /**
     * TSL: show a datapad's identified description in the datapad box, with
     * OK only, and mark the datapad shown. Play pauses while it shows, as for
     * a script's message box. A datapad shown while the box is open waits for
     * it to close, then shows in turn.
     */
    void showDatapad(Item &datapad);
    /** Close an open in-game popup as its key would. */
    void closeMessagePopup();
    /** Whether a message box is up, which takes the input before any screen. */
    bool isMessageBoxUp() const { return topShownPopup() != nullptr; }
    /**
     * Pause play for a situation the player enabled in the autopause options.
     * In the window after a door is opened, unlocked or bashed, the pause for
     * a sighted enemy is deferred instead.
     *
     * @param reason the situation
     */
    void requestAutoPause(AutoPauseReason reason);
    /**
     * Opens the window in which a sighted enemy's autopause waits a second,
     * unless a deferred autopause is already waiting. Opening, unlocking or
     * bashing a door opens it.
     */
    void delayNextEnemyAutoPause();
    const AutoPauseOptions &autoPauseOptions() const { return _options.game.autoPause; }
    bool isAutoPaused() const { return _autoPaused; }
    void setAutoPauseOptions(const AutoPauseOptions &options);
    /** Write the autopause options to the configuration. */
    void saveAutoPauseOptions() const;
    bool partyCombatMode() const { return _partyCombatMode; }
    /**
     * @return whether the dead-target hold runs: in combat mode, for a moment
     * after the leader's target goes down, every creature is offered as
     * hostile
     */
    bool isDeadTargetHoldRunning() const { return _deadTargetHold > 0.0f; }
    /** Combat mode follows the leader's, in the area it stands in. */
    void syncPartyCombatMode();
    /** The engine sets the camera mode once the camera that shows the scene changes. */
    void syncEngineCameraMode();
    /**
     * Step the target through the nearby objects in bearing order: direction 0
     * turns counter-clockwise from the leader's facing, direction 1 clockwise.
     * In combat mode only visible hostile creatures qualify while any remain.
     */
    std::shared_ptr<Object> selectNearestObject(int direction);
    /**
     * The object nearest a screen point, for a pointer that is on none: of
     * the nearby objects the leader sees, the one whose reticle point lies
     * closest on screen, within a tenth of the screen's width and of its
     * height taken together. Objects outside the camera's projected depth are
     * passed over.
     */
    std::shared_ptr<Object> nearestObjectToPointer(const Creature &leader, int x, int y);
    /**
     * How far from the leader an object can be targeted: 30 m when it is
     * \p hostile; otherwise 10 m in TSL, 30 m in KotOR.
     */
    float targetRange(bool hostile) const;
    void setKeepStealthInDialog(bool value) { _keepStealthInDialog = value; }
    /**
     * A conversation showing an entry or its replies quietly ends the stealth
     * of its \p owner and \p listener, those that are creatures, a computer
     * conversation's too. In TSL stealth kept in dialog stays.
     */
    void endConversationStealth(const std::shared_ptr<Object> &owner, const std::shared_ptr<Object> &listener);
    void setRelativeMouseMode(bool relative);

    void openMainMenu();
    /** Open the options from the main menu. */
    void openMainMenuOptions();
    /** Leave the options opened from the main menu, back to the main menu as it was. */
    void closeMainMenuOptions();
    /**
     * The screen that presents play: the minigame while one runs, otherwise
     * the world.
     */
    Screen gameplayScreen() const;
    /**
     * Returns to play: the minigame while one runs, else the world and its
     * HUD, or, when the in-game menu closes over a conversation still going
     * on, that conversation.
     */
    void openInGame();
    /** Covers the screen with \p color at opacity \p alpha, over what is drawn so far. */
    void renderScreenFill(const glm::vec3 &color, float alpha);

    bool hasPlayableRuntimeSession() const { return _runtimeSessionPlayable; }

    // Swoop race

    /**
     * Starts the swoop race the current area declares. A module whose area
     * has a swoop MiniGame struct starts it once loaded; the race's scripts
     * run it, and end it by leaving the module.
     */
    bool startSwoopRace();

    /** Tears the running swoop race down (module change, game end). */
    void endSwoopRace();

    /** The simulation of the running swoop race, or null. */
    MinigameSession *minigameSession() { return _minigameSession.get(); }
    const MinigameSession *minigameSession() const { return _minigameSession.get(); }

    /** The input of the running swoop race: the view writes it, the session reads it. */
    MinigameInput &minigameInput() { return _minigameInput; }

    SwoopRace &swoopRace() { return _swoopRace; }

    // END Swoop race

    // Turret minigame

    void openTurret();
    void closeTurret();

    Turret &turret() { return _turret; }

    /**
     * Starts the turret of the module just arrived in. A turret comes up as
     * part of the arrival, after the module's load script and before anyone
     * enters: its actors' creation scripts build on what the load script set
     * up, and the area's enter script runs with the turret already there. A
     * turret area arrived in with no turret scheduled starts its turret with
     * no origin.
     */
    void startScheduledTurret();

    // Exit the active turret: returns to the lifecycle origin if a lifecycle
    // session is in progress, otherwise just stops the dev session in place.
    void exitTurret();

    // END Turret minigame

    /**
     * Opens the in-game menu at \p tab; a page the menu does not offer leaves
     * the screen as it is. When the menu opens over the game, k_sup_guiopen
     * runs, the page shows and k_pend_screenchg runs; moving between pages
     * runs neither.
     */
    void openInGameMenu(InGameMenuTab tab);
    /**
     * Opens the in-game menu at \p tab, a page it offers, without its opening
     * script, as when a screen laid over the menu closes back to it.
     */
    void openInGameMenuPage(InGameMenuTab tab);
    /** The in-game menu has come up on a page, or moved to another: k_pend_screenchg runs. */
    void onInGameMenuPageChanged();
    /** The roster index whose inventory the menu shows, or -1 when it is closed. */
    int inventoryMenuCharacter() const;
    /** The sub-screen id of the open in-game menu tab (see game::subScreenId); 0 when the menu is closed. */
    int subScreenId() const;
    /** Control returns to this party member, who led as the conversation was handed on, when it ends. */
    void setPostDialogCharacterSwitch(const std::shared_ptr<Creature> &creature);
    void cancelPostDialogCharacterSwitch() { _postDialogCharacterSwitch.reset(); }
    /**
     * When a member was stored, give it the lead back in one change, if it is
     * still in the party. With the party selection open the lead stays.
     */
    void finishPostDialogCharacterSwitch();
    /**
     * Open the controlled creature's level-up, which has the keys while it
     * is open. A forced level-up, opened by a script, pauses play and cannot
     * be cancelled. False, opening nothing, when there is no controlled
     * creature with a level to gain, a level-up is already open or the
     * screen cannot be loaded.
     */
    bool openLevelUp(bool forced = false);
    /**
     * Leave a finished or cancelled level-up: back to the Character screen,
     * or after a forced level-up, which lifts the pause it put on, to the
     * screen it was opened over, or to play when that was a conversation that
     * has ended meanwhile, and gives the keys back to whoever had them.
     * The Character screen takes the keys as the menu.
     */
    void closeLevelUp(bool forced);
    /**
     * A party member has enough experience to level up; newly when this
     * award brought it there. The level-up chime is the main interface's.
     */
    void notifyLevelUpAvailable(const Creature &creature, bool newlyAvailable);
    /** After a level-up, the controlled creature is told when it can level up again. */
    void notifyLevelUpStillAvailable(const Creature &creature);
    /**
     * A player character has levelled up: the module hears of it through its
     * event queue, as with any other module event.
     */
    void signalPlayerLevelUp(const Creature &creature);
    void openContainer(const std::shared_ptr<Object> &container);
    void closeContainer(const Object &container);
    /**
     * Shows the store, pausing play, over whatever is shown, which comes back
     * when it closes; over the in-game menu, or while a conversation is under
     * way, nothing is shown. It deals in the shopper's items and credits, and
     * takes the menus' input class.
     */
    void openStore(const std::shared_ptr<Store> &store, const std::shared_ptr<Creature> &shopper);
    /** The store closes, the screen it was opened over comes back and play, or a running minigame, has the keys. */
    void closeStore();
    /** KotOR's examine box: a message box dismissed with Close. */
    void showExamineBox(const std::string &message);
    /**
     * Leaves the container screen: the station it was opened over comes back
     * while it is open, or the conversation while it runs, otherwise the world.
     */
    void closeContainerScreen();
    /** Opens party selection over what is shown; it takes the menus' input class. */
    void openPartySelection(const PartySelectionContext &ctx);
    /** Closes party selection: what it was opened over comes back. */
    void closePartySelection();

    /**
     * Whether the current Area already contains one coherent live runtime
     * representation for every requested logical NPC slot and no other
     * selected companion.
     */
    bool isPartySelectionRealized(
        const std::vector<int> &selectedNpcs) const;

    /**
     * Reconcile requested logical NPC slots with exact roster bindings and
     * current-Area residency. A coherent unchanged selection is a no-op.
     */
    bool reconcilePartySelection(
        const std::vector<int> &selectedNpcs);
    /**
     * TSL: brings available puppet \p puppet into the area at \p position,
     * dropping its actions; one already there leaves the area and comes back.
     * None when the puppet can't be had or there is no area.
     */
    std::shared_ptr<Creature> spawnPuppet(int puppet, const glm::vec3 &position, float facing);
    /** Whether the screen opened; with nothing to load it says so instead. */
    bool openSaveLoad(SaveLoadMode mode);
    /** Say in the message box that there is no saved game to load. */
    void showNoSavedGamesMessage();
    /**
     * The galaxy map opens over the screen it may take over, while no
     * conversation is under way and the menus do not have the input.
     */
    void openGalaxyMap(int initialPlanet);
    /** Whether a map's travel script is running: the galaxy map's, or the return to base. */
    bool isTravelScriptRunning() const;
    /** Whether a script moving the party on is running: a map's travel script, or a party selection's exit script. */
    bool isTransitionScriptRunning() const;
    /** KotOR: the map's return to base closes the menu and runs its script. */
    void returnToBase();
    /** Whether the galaxy map may take the screen over from the given one: play's, or none. */
    static bool canPanelTakeScreenFrom(Screen screen);
    /** Opens a workbench's upgrade-selection screen for a script's request over whatever is shown, unless a workbench is open. */
    void openUpgradeScreen(UpgradeScreenRequest request);
    /** TSL: opens a lab station for the creature over whatever is shown, unless a lab station is open. */
    void openLabStation(std::shared_ptr<Creature> character);
    /**
     * Closes the open crafting station shown as \p station: the screen it was
     * opened over comes back, or the world when that was a conversation that
     * has ended meanwhile.
     */
    void closeStation(Screen station);
    /**
     * Closes every open station, for play, for a conversation, which gives
     * way to play when it ends, or as the module is left. An item being
     * upgraded goes back where it was.
     */
    void closeStations();
    /** Whether a conversation's next step waits: a screen that pauses the world is shown over it. */
    bool holdsConversation() const;

    // KotOR I Pazaak lifecycle

    bool playPazaak(
        int opponentDeck,
        std::string continuationScript,
        int maximumWager,
        bool tutorialRequested,
        const std::shared_ptr<Object> &opponent);

    PazaakSession *pazaakSession() { return _pazaakSession.get(); }
    const PazaakSession *pazaakSession() const { return _pazaakSession.get(); }
    const std::optional<PazaakCompletedResult> &lastPazaakResult() const { return _lastPazaakResult; }

    void showPazaakSetup();
    void showPazaakBoard();
    /**
     * Quits before the board is reached: the match counts as lost, no
     * credits change hands and the end script runs.
     */
    void quitPazaak();
    /** Asks whether to quit before the board, and quits if the player agrees. */
    void queryPazaakQuit();
    /**
     * Asks whether to forfeit the match being played, and forfeits it if the
     * player agrees.
     * @return whether the match could be forfeited, so was asked about
     */
    bool queryPazaakForfeit();
    /**
     * Shows a set's or the match's result, after any box before it. The next
     * set, or the match's end, waits for the box to close; with the tutorial
     * on, a help box follows it first, which may end the match between sets.
     */
    void showPazaakResult(int strRef);
    /**
     * Pazaak's tutorial, on when the match's script asked for it: asks
     * \p helpStrRef before the player's action, with the action's name
     * \p actionStrRef on OK beside Cancel, and takes the action on OK. With
     * the tutorial off, or no box to ask in, the action is taken at once.
     */
    void askPazaakTutorial(int helpStrRef, int actionStrRef, std::function<void()> action);
    /**
     * Queues the tutorial help the board's latest events bring, and the help
     * for a player's turn they end, in the order they arose.
     */
    void notePazaakTutorial(const std::vector<PazaakPresentationEvent> &events);
    /** The colours of pazaak's message boxes: TSL's own, KotOR's default. */
    std::optional<PopupColors> pazaakPopupColors() const;
    /** A pazaak match is cut off, whatever its stage: back to where it was opened, and play, or a running minigame, has the keys. */
    void abortPazaak();
    void completePazaakIfReady();

    // END KotOR I Pazaak lifecycle

    void startCharacterGeneration();

    /**
     * Sets the music the next loading screens play to the one the
     * loading-screen table gives the module named \p moduleName.
     */
    void setLoadMusicForModule(const std::string &moduleName);
    /**
     * The music the loading-screen table gives the module named
     * \p moduleName, leaving the music of the next loading screens as it is.
     */
    std::string loadMusicForModule(const std::string &moduleName);
    /**
     * A script's music volume, from 0 to 1, in place of the music volume the
     * options keep, until that is next set.
     */
    void setMusicVolume(float volume);
    /** Stops the loading-screen music; the track stays set for the next loading screen. */
    void stopLoadMusic();
    /**
     * Fades the menu music to silence over a fixed wait and then stops it,
     * holding everything else meanwhile, as starting a new game or loading a
     * save from the main menu does.
     */
    void fadeOutMenuMusic();
    /**
     * Start the conversation \p resRef owned by \p owner, with \p listener as
     * the one who started it. Once it opens, after \p prepareParticipants, the
     * conversation screen takes over and refuses the menu keys and clicks in
     * the world, a container screen closes, and free look ends; play's view,
     * HUD, steering and other keys stay until the first line is spoken
     * (presentConversation). A one-liner is barked over play instead. A
     * conversation this one replaces keeps the keys it had. Whether it
     * started: false when it can't be loaded or shown.
     */
    bool startDialog(const std::shared_ptr<Object> &owner, const std::string &resRef,
                     GlobalFade::DialogTicket admission = {},
                     const std::shared_ptr<Object> &listener = nullptr,
                     const std::function<void()> &prepareParticipants = {});
    /**
     * A request to talk from \p speaker reaches \p target as a conversation
     * event naming \p resRef, whose conversation script decides whether a
     * conversation begins (beginConversation). The request keeps
     * \p admission until then.
     */
    void requestConversation(const Object &speaker, Object &target, const std::string &resRef,
                             bool privateConversation, bool ignoreStartRange,
                             GlobalFade::DialogTicket admission);
    /** A conversation event lets the next conversation begun start while one is under way. */
    void admitConversationRequest() { _conversationRequestAdmitted = true; }
    /** The admission of a request no script has answered is let go. */
    void dropConversationRequest();
    /**
     * \p self begins a conversation with \p target, or with the last one who
     * spoke to it, from \p resRef, else the dialog its last conversation event
     * named, else the owner's own: the player's partner owns it, as does the
     * one a party member speaks to, and \p self otherwise. Refused while a
     * conversation is under way, unless a conversation event came first.
     *
     * @return whether the conversation started
     */
    bool beginConversation(const std::shared_ptr<Object> &self, std::string resRef, std::shared_ptr<Object> target);
    /**
     * The conversation is about to speak its first line: free look ends, the
     * leader and the camera stop, the bark under way ends with its sound, the
     * pointer is freed (the line itself hides it until replies are listed to
     * choose from), the conversation takes the keys and its panel takes play's
     * HUD down. From that line on its panels replace play's; its camera takes
     * the view as the conversation decides.
     */
    void presentConversation();

    GlobalFade &globalFade() { return _globalFade; }
    const GlobalFade &globalFade() const { return _globalFade; }
    AreaMusicPlayer &areaMusic() { return _areaMusic; }

    void pauseConversation();
    void resumeConversation();
    /** A caller that is still standing pauses its conversation and holds its place in it until it resumes. */
    void pauseConversationBy(Object &caller);
    /** Resuming releases the caller's hold on the conversation and ends its stealth. */
    void resumeConversationBy(Object &caller);
    /** A cleared resume lets go of a pause the caller holds, keeping its stealth. */
    void releaseConversationPauseBy(Object &caller);
    /** The object stops taking part in the running conversation. */
    void stopConversationParticipation(const Object &object);
    /** A script shows placed camera \p cameraId in the running conversation; nothing happens without one. */
    void showConversationPlacedCamera(int cameraId);

    /** Ends the bark under way, if any, and stops its sound. */
    void endBark();
    /**
     * Shows \p text in the bark bubble for \p duration seconds, barked by
     * \p speaker, or with no speaker. A bark with a speaker shows only while
     * the party leader is within range of it, unless \p ignoresDistance.
     */
    void setBarkBubbleText(std::string text, float duration, uint32_t speaker = script::kObjectInvalid,
                           bool ignoresDistance = false);
    /** The bark the bubble shows lasts as long as \p voice, its sound, plays, in place of its time; none keeps its time. */
    void setBarkBubbleVoice(std::shared_ptr<audio::AudioSource> voice);
    /**
     * TSL: the bark bubble's left and top edges, in the interface's authored
     * canvas units, each unless -1, for every bark until they are set again.
     */
    void setBarkBubblePlace(int x, int y);
    /**
     * Whether the conversation last asked for ignores its start range, as a
     * script's conversation does. Its one-liner then barks whatever the
     * leader's distance. It no longer does once no conversation is under way.
     */
    bool conversationIgnoresStartRange() const { return _conversationIgnoresStartRange; }
    void setConversationIgnoresStartRange(bool ignores) { _conversationIgnoresStartRange = ignores; }
    /**
     * \p speaker barks the talk-table line \p strRef: the bark bubble shows
     * its text for the time it takes to speak, and its sound plays as a bark.
     */
    void bark(Object &speaker, int strRef);
    /** As bark(), with no speaker: the sound plays where the listener is. */
    void bark(int strRef);
    /**
     * Plays \p sound, a barked line's sound, from where \p speaker stands,
     * cutting off the bark sound before it. A creature's head speaks the line
     * once when the sound has lip data.
     *
     * @return the sound playing; none when it could not be played
     */
    std::shared_ptr<audio::AudioSource> playBarkSound(Object &speaker, const std::string &sound);
    /** Show a combat-mode line for the controlled character. */
    void presentCombatMessage(int strref);
    /** End the choice of a party member to use an item on, if the main interface is making one. */
    void cancelPartyItemTarget();
    /**
     * A target column's key, \p column from the left, for the main interface,
     * while play is on the screen with no conversation under way and the game
     * not over.
     */
    void pressTargetActionKey(int column);
    /** A personal bar's key, \p bar from the left, for the main interface, under the same rule. */
    void pressPersonalActionKey(int bar);
    /**
     * A controller's button for the main interface's action menus, under the
     * same rule but not in free look (see HUD::pressActionMenuButton).
     *
     * @return whether the main interface took it
     */
    bool pressActionMenuButton(input::KeyCode button);
    /** Append a feedback line from a string reference, filling the given custom tokens. */
    void addFeedbackMessage(int strRef, const std::map<int, std::string> &tokens = {});

    /** Submit one of the fixed status-summary categories. */
    void submitStatusSummary(StatusSummaryCategory category, int amount = 0, std::vector<std::string> items = {});
    StatusSummaryAccumulator &statusSummary() { return _statusSummary; }
    /**
     * Whether play is ready for a pending status summary: no conversation
     * under way, no message or tutorial box up, and no fade running, darkening
     * the screen or held for a conversation.
     */
    bool statusSummaryMayCome() const;
    /**
     * A status summary was taken down or passed by unseen. TSL then looks for
     * the story's reaction to the player character's alignment, and, the first
     * time the player's own character can level up, runs the level-up dialog.
     */
    void finishStatusSummaryCycle();
    /**
     * The status summary shows: unless the game is paused already or a
     * conversation is under way, the game pauses until the summary closes.
     */
    void pauseForStatusSummary();
    /** The status summary closes: the pause it made ends. */
    void endStatusSummaryPause();

    /** Award the whole-number percentage of a plot's experience the GivePlotXP script routine names, rounded up. */
    void awardPlotXP(const std::string &plotName, int percentage);

    /**
     * Award a conversation's fraction of a plot's experience, where 0.2 means
     * twenty percent: the percentage is rounded up, then the experience.
     */
    void awardPlotXPByIndex(int plotIndex, float fraction);

    Screen currentScreen() const {
        return _screen;
    }

    ServicesView &services() const { return _services; }

    /**
     * True while a dialogue is running: the conversation owns the screen, or
     * it is still open under whatever screen is shown over it.
     */
    bool isConversationActive() const;

    /** The container screen is shown over a conversation that is still running. */
    bool isContainerOverConversation() const;
    /** What closing the container screen returns to. */
    Screen screenUnderContainer() const;

    /** The conversation running is an animated cutscene, whatever screen is open over it. */
    bool isAnimatedCutsceneShowing() const;

    /**
     * The conversation on the screen has spoken and the keys are no longer
     * the conversation's: a screen closed over it after its first line gave
     * them to play, or a script handed them on. Its reply keys
     * then pick nothing, play's HUD shows under it while its panel is up and
     * takes the pointer where no control of the conversation is under it,
     * and the other keys go to play as the input class allows.
     */
    bool conversationGivesInputToPlay() const;
    /** Such a conversation has one of its controls under the pointer. */
    bool isPointerOnConversation() const;

    /** The object is the running dialogue's current speaker or listener. */
    bool isConversationSpeakerOrListener(const Object &object) const;

    std::shared_ptr<movie::IMovie> movie() const {
        return _movie;
    }

    void quit() {
        _quitRequested = true;
    }

    /**
     * Asks whether to quit, as closing the window does. OK quits to the
     * desktop. Play, when there is any, pauses while the question is up,
     * unless a conversation is under way, and stays paused on Cancel. An
     * animated cutscene ignores the request, and over a movie or the credits
     * the question waits until they end.
     */
    void queryExit();

    bool isQuitRequested() {
        return _quitRequested;
    }

    /** Whether the screen shown has a text box that takes typing now (GameGUI::wantsTextInput). */
    bool wantsTextInput() const;

    resource::CursorType cursorType() const {
        return _pointer->type();
    }

    /** Where the pointer last moved to, in screen coordinates. */
    glm::ivec2 pointerPosition() const {
        return _pointer->position();
    }
    /**
     * Whether the player last used a controller rather than the mouse. The
     * pointer then does not show and is on nothing in play, until the mouse is
     * moved or pressed.
     */
    bool isPointerIdle() const { return _idlePointer.has_value(); }
    /** Where a screen or panel that comes up finds the pointer: past every control while a controller is in use. */
    glm::ivec2 pointerForOpening() const;
    /** Moves the pointer, and the system cursor with it, to \p position. */
    void movePointerTo(glm::ivec2 position);
    /** Puts the pointer back where it was before the container screen, if it is still to go there. */
    void returnContainerPointer();
    /**
     * Moves the pointer to \p position for a screen or panel that opens with
     * it there, and returns where it is to go back to as that closes: where
     * it stood, or where a mouse look the opening ends began.
     */
    glm::ivec2 movePointerForOpening(glm::ivec2 position);

    bool relativeMouseMode() const;

    // Module loading

    /**
     * Loads a module before returning. Not while a transition is pending
     * (isTransitionPending()): the engine holds input and command files back
     * until it ends. A transition only scheduled stays scheduled.
     *
     * @param entry waypoint tag to spawn at, or empty string to spawn at default location
     */
    bool loadModule(
        const std::string &name,
        std::string entry = "",
        bool initialSaveRestore = false);

    /** The module keeps its name as it is given here for scripts. */
    void scheduleModuleTransition(const std::string &moduleName, const std::string &entry);
    /** As scheduleModuleTransition; each movie not yet named for the change joins its list. */
    void scheduleModuleTransitionWithMovies(const std::string &moduleName, const std::string &entry, std::vector<std::string> movies);
    bool isModuleTransitionScheduled() const { return !_nextModule.empty(); }
    /**
     * Whether a scheduled transition has been taken up and waits for its
     * destination, or a load is under way: one reading its rooms over several
     * frames, or one that runs in one go. A transition only scheduled does not
     * count. The world and its clock are held meanwhile and the frames show
     * the loading picture; input and command files wait for the load's end.
     */
    bool isTransitionPending() const { return _transition || _load; }

    /**
     * Load a savegame. The slot is the durable identity discovered by
     * discoverSavedGames(); it is mounted verbatim rather than re-resolved, so
     * the slot the player picked is the slot that gets loaded. Not while a
     * transition is pending, as with loadModule. The save is checked at once,
     * and a save that cannot be loaded throws with the game untouched. Once
     * the save is accepted every sound stops. A transition only scheduled ends
     * with the session, unless the save cannot be prepared.
     *
     * @param fadeMenuMusic the main menu's music fades out once the save is
     *        checked, before it is loaded
     * @return whether the game was loaded
     */
    bool loadGame(const resource::SaveSlotDescriptor &slot, bool fadeMenuMusic = false);
    /**
     * Load the saved game the player chose, as loadGame does. A save that
     * cannot be loaded is logged, and a message box says so: the game goes on
     * as it was, or returns to the main menu when the load fails partway.
     *
     * @return whether the game was loaded
     */
    bool loadChosenGame(const resource::SaveSlotDescriptor &slot, bool fadeMenuMusic = false);

    struct PreparedDestinationModule {
        std::string name;
        /** The name in the letter case the module was asked for in. */
        std::string requestedName;
        std::unique_ptr<resource::PreparedModuleLoad> resources;
        std::shared_ptr<resource::Gff> ifo;
        std::shared_ptr<resource::Gff> are;
        std::shared_ptr<resource::Gff> git;
        ModuleLoadContext context {ModuleLoadContext::FreshModule};
        /**
         * The load enters the module as the transition an autosave was
         * taken on would have: the party starts at the entry waypoint even
         * where the world is restored, and scripts see no load from a save.
         */
        bool placesPartyAtEntry {false};
    };

    /**
     * Candidate save load, resolved and validated but not yet committed.
     *
     * Everything here is read from the unpublished session, so preparing it
     * cannot disturb the running game. The decoded records are carried into
     * restoration rather than parsed a second time once the candidate has been
     * published.
     */
    struct PreparedSaveLoad {
        struct AutosaveRestoreState {
            std::string startWaypoint;
            uint32_t pauseDay {0};
            uint32_t pauseTime {0};
            /** The loading-screen music the save asks for. */
            std::string loadMusic;
            /** The movies of the transition the save was taken on. */
            std::vector<std::string> movies;
            /** The status reports pending at the save (StatusSummaryAccumulator::restore); none when absent. */
            std::shared_ptr<resource::Gff> statusSummary;
        };

        std::unique_ptr<resource::SaveSessionState> session;
        resource::NFO nfo;
        std::shared_ptr<resource::Gff> saveInfo;
        std::shared_ptr<resource::Gff> globalVars;
        std::shared_ptr<resource::Gff> partyTable;
        std::shared_ptr<resource::Gff> inventory;
        std::shared_ptr<resource::Gff> playerInfo;
        std::optional<AutosaveRestoreState> autosave;
        PreparedDestinationModule destination;
    };

    std::vector<SavedGame> savedGames() const;
    const std::filesystem::path &gamePath() const { return _path; }

    SaveResult requestSave(SaveRequest request);
    /**
     * Asks for a save in \p slot. One written over a save chosen in the list
     * goes into that save's \p directory; a new save, without one, goes into
     * the slot's own folder and never into another folder of that number.
     */
    SaveResult requestManualSave(uint32_t slot, std::string displayName,
                                 std::optional<std::filesystem::path> directory = std::nullopt);
    SaveResult requestQuickSave();
    SaveResult requestAutoSave();
    /** The folder the autosave is written to. */
    std::filesystem::path autoSaveDirectory() const;
    /**
     * DoSinglePlayerAutoSave: the autosave is written once play can be
     * saved; in TSL only while one of the first three party members has more
     * than 1 hit point. Without room for it, it is dropped, and the player told.
     */
    void requestScriptAutoSave() { _scriptAutoSavePending = true; }
    /** Load the quick save at once; nothing happens without one. */
    void quickLoad();
    const std::optional<SaveResult> &lastSaveResult() const {
        return _lastSaveResult;
    }
    /**
     * Whether play can be saved now.
     *
     * @param requireStablePoint the save is carried out, at a stable point
     * @param enteringModule the save is the one taken on entering a module,
     *        which the transition itself writes
     */
    SaveEligibilityReason saveEligibility(bool requireStablePoint = false, bool enteringModule = false) const;

    // Clear state of the current game before loading a new game.
    void resetGame();

    // Retire only active-module runtime objects. Party/session objects and
    // committed save-wide state survive so an ordinary transition can build
    // and publish its destination without becoming a full-session load.
    void retireActiveModuleRuntime();

    // Retire instantiated gameplay state without changing committed resource or
    // save-wide logical state. Runtime reconstruction must explicitly publish a
    // new playable session afterwards.
    void retireRuntimeSession();

    // END Module loading

    // Objects

    std::shared_ptr<Object> getObjectById(uint32_t id) const;
    uint32_t lastTarget() const {
        auto target = _lastTarget.resolve();
        return target ? target->id() : script::kObjectInvalid;
    }
    /** A look asks the next selection pass to present the target anew, when it changes. */
    void setLastTarget(uint32_t objectId, bool look = false) {
        auto object = getObjectById(objectId);
        if (look && object != _lastTarget.resolve()) {
            _lastTargetLook = true;
        }
        _lastTarget = RuntimeObjectRef<Object>(object);
    }
    bool floatingTextEnabled() const {
        return _options.game.feedback.floatingNumbers;
    }
    bool tutorialWindowsEnabled() const {
        return _options.game.feedback.tutorialPopups;
    }
    void setTutorialWindowsEnabled(bool enabled) {
        _options.game.feedback.tutorialPopups = enabled;
    }
    const FeedbackOptions &feedbackOptions() const { return _options.game.feedback; }
    /**
     * Turning the small fonts switch shows every GUI text in the fonts it
     * picks; the tooltips follow their switch.
     */
    void setFeedbackOptions(const FeedbackOptions &options);
    /** Write the feedback options to the configuration. */
    void saveFeedbackOptions() const;
    /**
     * A control's tooltip text: the talk-table string of \p strRef, then,
     * when \p inputEvent has a keyboard key with a name, " : " and that name.
     */
    std::string tooltipText(int strRef, int inputEvent) const;
    /** Whether \p key is one of the keys that make \p inputEvent (see InputEvents), a controller's among them. */
    bool isInputEventKey(int inputEvent, input::KeyCode key) const;
    /** The controller's button for an input event, or for a two-key one's alternate key; none for none. */
    std::optional<input::KeyCode> controllerButtonOf(int inputEvent, bool alternate = false) const;
    /** The same over a menu, where a button the menu walks and clicks with makes no event. */
    std::optional<input::KeyCode> menuButtonOf(int inputEvent) const;
    /** Whether \p key is a controller's button that makes \p inputEvent, or with \p alternate given, that key of a two-key one. */
    bool isGamepadKeyOf(int inputEvent, input::KeyCode key, std::optional<bool> alternate = std::nullopt) const;
    /** Whether \p key turns the camera with the mouse while held, as bound. */
    bool isLookAboutKey(input::KeyCode key) const;
    /**
     * Whether \p key is a two-key event's alternate key, its A row's, when
     * \p alternate, or else its key, its B row's.
     */
    bool isTwoKeyEventKey(int inputEvent, bool alternate, input::KeyCode key) const;
    /** Where \p key moves a minigame's player, as bound; none for a key that does not. */
    std::optional<MinigameDirection> minigameDirectionOf(input::KeyCode key) const;
    /**
     * The key number a keymap.2da row (by label, "action209" or "action280a")
     * takes now, bound or not; 0 for none.
     */
    int keymapRowKey(const std::string &label) const;
    /** The key number a keymap.2da row gives before the player binds it; 0 for none. */
    int keymapDefaultKey(const std::string &label) const;
    /** The key number of a keyboard key the player may bind (bindablekeys.2da), the console's left out; none for another key. */
    std::optional<int> bindableKeyOf(input::KeyCode code) const;
    /** The controller's button a keymap.2da row takes now; none for none. */
    std::optional<input::KeyCode> keymapRowButton(const std::string &label) const;
    /** The controller's button a keymap.2da row has before the player binds it; none for none. */
    static std::optional<input::KeyCode> keymapDefaultButton(const std::string &label);
    /**
     * Whether the player may bind a controller's button to a row of these
     * input classes. Start always opens the menu. The buttons a menu walks and
     * clicks with make no event that menus alone take, nor Back one that the
     * minigames alone take, as it gives up a race.
     */
    static bool isBindableButton(input::KeyCode button, int inputClasses);
    /** What a button of the controller in use is called; none without one. */
    std::optional<std::string> buttonName(input::KeyCode button) const;
    /** What a key number reads as: its bindablekeys.2da name, or the title's "None Set" for none or a key off the keyboard. */
    std::string keyName(int key) const;
    /**
     * Bind keys, and a controller's buttons or none, to keymap.2da rows by
     * label, as the keyboard configuration page accepts them: they are written
     * to the configuration, every input event takes its keys again, and the
     * tooltips name the new keys.
     */
    void bindKeymapKeys(const std::map<std::string, int> &keys, const std::map<std::string, std::optional<input::KeyCode>> &buttons);
    /**
     * While set, every press of a keyboard key or a controller's button goes to
     * \p capture alone, and its release nowhere, until stopCapturingKeys.
     * Start is the Escape key to it.
     */
    void captureKeys(std::function<void(input::KeyCode)> capture);
    void stopCapturingKeys();
    /** Whether \p key is a first press of the change-character key, not a repeat. */
    bool isChangeCharacterKey(const input::KeyEvent &key) const;
    /**
     * While the tooltips key is held, a tooltip shows as soon as the pointer
     * comes onto its control, and the HUD says so in place of its combat line.
     */
    void setTooltipInstantMode(bool instant);
    /** Loads the tooltips' panel for the screen's size. */
    void loadTooltipPanel();
    /** The difficulty level the player chose: a difficultyopt.2da row. */
    int difficultyLevel() const { return _options.game.clientDifficulty; }
    void setDifficultyLevel(int level) { _options.game.clientDifficulty = level; }
    /** Write the difficulty level to the configuration. */
    void saveDifficultyLevel() const;
    /** Whether the mouse turns the camera unless the right button or a look-about key is held. */
    bool mouseLook() const { return _options.game.mouse.mouseLook; }
    void setMouseLook(bool on) { _options.game.mouse.mouseLook = on; }
    /** The left and right mouse buttons trade places, or not. */
    void setReverseMouseButtons(bool on) { _options.game.mouse.reverseButtons = on; }
    /** Write the mouse options to the configuration. */
    void saveMouseOptions() const;
    /** Whether a busy leader in combat mode may be steered. */
    bool combatMovement() const { return _options.game.gameplay.combatMovement; }
    void setCombatMovement(bool on) { _options.game.gameplay.combatMovement = on; }
    /** Whether party companions level up by themselves whenever they can. */
    bool autoLevelUpNPCs() const { return _options.game.gameplay.autoLevelUpNPCs; }
    /** Turning the option on levels up at once every companion who can. */
    void setAutoLevelUpNPCs(bool on);
    /** Whether entering a module may save the game automatically. */
    bool autoSave() const { return _options.game.gameplay.autoSave; }
    void setAutoSave(bool on) { _options.game.gameplay.autoSave = on; }
    /** Up and down are swapped for aiming in the minigames. */
    bool reverseMinigameYAxis() const { return _options.game.gameplay.reverseMinigameYAxis; }
    void setReverseMinigameYAxis(bool on) { _options.game.gameplay.reverseMinigameYAxis = on; }
    /** Up and down are swapped for tilting the camera (TSL). */
    bool reverseInGameYAxis() const { return _options.game.gameplay.reverseInGameYAxis; }
    void setReverseInGameYAxis(bool on) { _options.game.gameplay.reverseInGameYAxis = on; }
    /** The brightness, from 0 to kMaxBrightness. */
    int brightness() const { return _options.game.brightness; }
    /** Set the brightness, from 0 to kMaxBrightness; the frame's gamma follows at once. */
    void setBrightness(int brightness);
    /** TSL's Force Speed option: whether an asked-for speed blur is drawn. */
    bool forceSpeed() const { return _options.game.forceSpeed; }
    /** Off takes the speed blur away at once; on draws one already asked for. */
    void setForceSpeed(bool on);
    /** Whether the sound device renders environmental effects, which needs a reverb. */
    bool environmentalEffectsAvailable() const;
    /**
     * Keeps \p on as the player's choice of environmental effects. On renders
     * the rooms' environments, obstruction and air absorption, as far as the
     * device renders them, and off renders none of them.
     */
    void setEnvironmentalEffects(bool on);
    /** Write the gameplay options to the configuration. */
    void saveGameplayOptions() const;
    /**
     * How far the mouse wheel has moved the follow camera in or out: its
     * distance is scaled by this. It holds from area to area, and goes back
     * to 1 when the session ends.
     */
    float followCameraZoom() const { return _followCameraZoom; }
    void setFollowCameraZoom(float zoom) { _followCameraZoom = zoom; }
    /** Write the sound options to the configuration. */
    void saveSoundOptions() const;
    /** Write the graphics options, the brightness and TSL's Force Speed to the configuration. */
    void saveGraphicsOptions() const;
    /** Open these planet groups of the main menu's music list, and record them in the configuration. */
    void unlockPlanetSongs(int songs);
    /** In TSL, open the main menu music list's songs of the planet a module loaded is on. */
    void unlockModuleSongs(const std::string &moduleName);
    /**
     * Play \p resRef as the menu music, looping, in place of any; empty stops
     * it. Menu music keeps the area's music suspended.
     */
    void playMusic(const std::string &resRef);
    /**
     * Whether the alternate actions key, either Shift, was last pressed rather
     * than released; entering a module lets go of it.
     */
    bool alternateActionsHeld() const { return _alternateActionsHeld; }
    /**
     * Ask for tutorial window id (a tutorial.2da row). It shows on the next
     * frame, at most once per game, while tutorials are on and no conversation
     * is under way. True when it will show: the caller then drops the action it was
     * taking, and the window takes it once dismissed.
     */
    bool requestTutorialWindow(
        int id,
        uint32_t actor = script::kObjectInvalid,
        uint32_t subject = script::kObjectInvalid,
        uint32_t param = 0);
    /**
     * Asks for tutorial window id ahead of what it holds back: onClosed runs
     * once the window is dismissed, or on the next frame should the window
     * not show after all (tutorial windows turned off, the window shown
     * meanwhile, or another window asked for in the same frame). False,
     * keeping nothing, when the window will not show.
     */
    bool requestTutorialWindow(int id, std::function<void()> onClosed);
    /** Drops tutorial window id, asked for but not yet open, with what it holds back. */
    void cancelTutorialRequest(int id);
    /** The string of a feedbacktext.2da row; none for a blank cell or a row outside the table. */
    std::optional<int> feedbackTextStrRef(int row) const;
    /** ChemicalCreate: what the lab station makes. It has no rows when the table is missing, as in KotOR. */
    std::shared_ptr<resource::TwoDA> chemicalCreate() const { return _chemicalCreate; }
    /**
     * The gender letter worn and held item models are named with: the first
     * letter of the gender.2da GENDER cell of the leader's gender, or M with
     * no leader. A blank cell, or a row outside the table, names none.
     */
    std::optional<char> itemModelGenderLetter() const;
    /**
     * The traps.2da row of a trap type. A type outside the table reads as a
     * blank row, as every 2DA row outside its table does.
     */
    const TrapTypeRow &trapType(int type) const;
    /**
     * Whether the caster can cast a Force power from the action menu: it needs
     * a Jedi class in its first two positions, except (TSL) for forms and the
     * powers granted by feats.
     */
    bool canMenuCast(const Creature &caster, const Spell &spell) const;
    /**
     * A menu cast by a caster that cannot cast it: nothing is cast. A droid's
     * cast goes out as the use of an item that does not exist.
     */
    void refuseMenuCast(Creature &caster);
    /**
     * The use of an item's property at \p target that a menu sends, carrying
     * \p location. Out of combat the user's actions clear first. A use that
     * useItem refuses, or one with no cast-spell property, reports string
     * 1434; a user that cannot be commanded uses nothing.
     */
    void useMenuItem(Creature &user, const std::shared_ptr<Item> &item, std::optional<size_t> property,
                     const std::shared_ptr<Object> &target, const glm::vec3 &location);
    /**
     * A creature's use of an item's property, from a menu or a talent: the
     * use goes on the creature's round when the creature may use the item and
     * the property is a usable cast spell whose upgrade, if it waits for one,
     * is installed. Once the creature may use the item and the property
     * exists, the use counts against a party member's forfeit conditions
     * (breakItemForfeit). Returns whether the use went on the round.
     */
    bool useItem(Creature &user, const Item &item, size_t property, const std::shared_ptr<Action> &use);
    /**
     * A Force power cast from a menu: out of combat the caster's actions
     * clear first, the cast goes on the caster's round, and a party member
     * breaks the forfeit condition that forbids Force powers. A caster that
     * cannot be commanded casts nothing.
     */
    void sendMenuCast(Creature &caster, const std::shared_ptr<Spell> &spell, const std::shared_ptr<Object> &target);
    /**
     * A party member breaks a forfeit condition: when scripts have set it, it
     * becomes the last violation and the member's area is signalled user
     * event 4001. Returns whether the condition was set.
     */
    bool breakForfeitCondition(const Creature &member, int condition);
    /**
     * A party member's use of an item breaks the forfeit condition that
     * forbids items or, with anything but forearm bands, the one that forbids
     * all but a shield.
     */
    void breakItemForfeit(const Creature &member, const Item &item);
    /**
     * A party member's item newly in its body slot or a primary hand breaks
     * the first forfeit condition it offends: armour in the body; in a hand,
     * any weapon, then anything but the Dxun sword, then a ranged weapon,
     * then a lightsaber. The second weapon set never counts.
     */
    void breakEquipForfeit(const Creature &member, int slot, const Item &item);
    /**
     * What follows every item going on, in this order: a weapon in a hand
     * readies the wearer for combat, unless the equip is \p instant or a
     * conversation is under way; the module is told (event 38); a forfeit
     * condition may break; and in TSL body armour may change the wearer's
     * appearance.
     */
    void finishEquip(Creature &wearer, int slot, const std::shared_ptr<Item> &item, bool instant);
    /**
     * Signals the module that the wearer put the item on, unless into the
     * second weapon set. The module's equip script runs on it.
     */
    void signalItemEquipped(Creature &wearer, int slot, const std::shared_ptr<Item> &item);
    /**
     * An item put on while its wearer is read. The module is told once the
     * wearer and the item are live: first that the wearer acquired it, when
     * \p acquired, then that it put it on.
     */
    void recordEquippedOnLoad(int slot, const std::shared_ptr<Item> &item, bool acquired = false);
    /**
     * An item a creature read from a template carries. The module is told
     * the creature acquired it once both are live, in the order read.
     */
    void recordCarriedOnLoad(const std::shared_ptr<Item> &item);
    /**
     * During a module load, tells the module of the items the wearer was read
     * with: each creature's come just before it is announced to its area.
     */
    void signalEquippedOnLoad(const Creature &wearer);
    /**
     * The tutorial window a Force power from the action menu asks for: 4 for
     * powers with a hostile slot, else 3; none for the (TSL) forms and powers
     * granted by feats.
     */
    std::optional<int> forcePowerTutorial(const Spell &spell) const;
    /**
     * The Clear One button and key: only in combat mode, and the first time
     * through its tutorial window, which then clears.
     */
    void clearOneAction();
    /**
     * Drop the leader's most recently scheduled round entry; with none
     * pending, force-clear its actions: only a cast not yet committed stays.
     */
    void clearOneCombatAction(Creature &leader);
    /**
     * Make way for an order that comes in place of all \p leader was to do:
     * its pending round entries go, then its actions as clearAllActions clears
     * them, and an autopause ends. One that cannot be commanded takes no order
     * and keeps what it has.
     */
    void replaceOrders(Creature &leader);
    /**
     * The Cancel Combat key: in combat mode, the leader leaves it and its
     * orders are cleared as the Clear All button clears them.
     */
    void cancelCombat();
    /**
     * While a conversation runs: every creature of the area outside the party
     * that regards the controlled creature as an enemy drops its actions,
     * forced, and its orders.
     */
    void clearPlayerHostileActions();
    /** A menu attack opens a three-second window of game time in which another shows the repeated-attack tutorial. */
    bool attackMashActive() const { return _attackMashTime > 0.0f; }
    /**
     * The attack menu entry and default action, before the attack is sent:
     * the repeated-attack and attack tutorial windows may take it (a repeated
     * attack is then dropped); otherwise the attacker enters combat mode.
     * Returns whether the attack goes out.
     */
    bool prepareMenuAttack(Creature &attacker, const std::shared_ptr<Object> &target);
    /**
     * The bash menu entry, before the attack is sent: the first time through
     * its tutorial window. A door is bashed after the basher's actions and
     * pending round entries are dropped, and opens the autopause delay
     * window. Returns whether the attack goes out.
     */
    bool prepareMenuBash(Creature &basher, const std::shared_ptr<Object> &target);
    /**
     * A menu attack puts the attacker, and in TSL the whole party when the
     * attacker is a member, into combat mode, then opens the repeated-attack window.
     */
    void beginMenuAttack(Creature &attacker);
    /**
     * The player's attack order: an attack on the attacker's round. In TSL,
     * party members with no attack target join an attack on a creature. Each
     * such member, and the attacker when it is attempting another target,
     * remembers the order.
     */
    void sendAttack(Creature &attacker, const std::shared_ptr<Object> &target, FeatType feat = FeatType::Invalid);
    /** The damage \p target takes of \p damage: a party member's is weighed by the difficulty, and is at least 1. */
    int scaleDamageForDifficulty(int damage, const Object &target) const;
    /** TSL shifts trap detect and disarm DCs by -5 on easy and +5 on difficult. */
    int trapDifficultyModifier() const;
    bool isRuntimeObjectLive(const Object &object) const;

    // End the semantic lifetime of this exact object and every runtime object
    // it owns. Registry and saved-identity cleanup are pointer guarded, so a
    // stale owner can never invalidate a newer object using the same number.
    void destroyRuntimeObjectGraph(const std::shared_ptr<Object> &object);

    // Build replacement children outside the live registry, publish ownership
    // with a no-throw swap, then atomically publish the candidates and retire
    // obsolete children. A failed build leaves the old graph and all saved-ID
    // bindings untouched.
    template <class Build, class Publish>
    void replaceRuntimeObjectGraph(
        std::vector<std::shared_ptr<Object>> &obsoleteObjects,
        Build &&build,
        Publish &&publish) {
        static_assert(
            noexcept(std::declval<Publish &>()()),
            "runtime object graph publication must not throw");
        if (_stagedRuntimeObjectGraph) {
            auto obsoleteGraph = collectRuntimeObjectGraph(obsoleteObjects);
            build();
            publish();
            discardStagedRuntimeObjects(obsoleteGraph);
            return;
        }
        beginRuntimeObjectGraphReplacement(obsoleteObjects);
        std::vector<EquippedOnLoad> equipped;
        try {
            build();
            publish();
            equipped = commitRuntimeObjectGraphReplacement(obsoleteObjects);
        } catch (...) {
            abortRuntimeObjectGraphReplacement();
            throw;
        }
        releaseEquippedOnLoad(equipped);
    }

    std::shared_ptr<Module> newModule();
    std::shared_ptr<Module> newSavedModule();
    inline std::shared_ptr<Item> newItem() {
        return newObject<Item>(*this, _services);
    }
    inline std::shared_ptr<Item> newPresentationItem() {
        return newPresentationObject<Item>(*this, _services);
    }
    // Items serialized inside an owning inventory/equipment record use an
    // owner-local identity scope. Their saved ObjectId can legitimately match
    // another owned item or an independently registered world object, so the
    // runtime registry must assign them a fresh unambiguous identity.
    inline std::shared_ptr<Item> newOwnedItem() {
        return newItem();
    }
    std::shared_ptr<Item> newOwnedItem(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);
    std::shared_ptr<Item> newItem(const resource::Gff &gff, const SerializedIdentityContext &identityContext);
    std::shared_ptr<Item> newItemFromBlueprint(const std::string &resRef);
    std::shared_ptr<Item> newItemClone(const Item &source);

    std::shared_ptr<Area> newArea(std::string sceneName = kSceneMain);
    std::shared_ptr<Area> newSavedArea(
        uint32_t id,
        const SerializedIdentityContext &identityContext,
        std::string sceneName = kSceneMain);

    std::shared_ptr<Creature> newCreature(std::string sceneName = kSceneMain);
    /**
     * A creature only shown, as in a menu's 3D view. It is neither good nor
     * evil, so it shows its own portrait, head and body until given a
     * good/evil.
     */
    std::shared_ptr<Creature> newPresentationCreature(
        std::string sceneName);
    std::shared_ptr<Creature> newCreature(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);
    std::shared_ptr<Creature> newCreatureFromBlueprint(
        const std::string &resRef,
        std::string sceneName = kSceneMain);

    std::shared_ptr<Placeable> newPlaceable(std::string sceneName = kSceneMain);
    std::shared_ptr<Placeable> newPlaceable(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);
    std::shared_ptr<Placeable> newPlaceableFromBlueprint(
        const std::string &resRef,
        std::string sceneName = kSceneMain);

    std::shared_ptr<Door> newDoor(std::string sceneName = kSceneMain);
    std::shared_ptr<Door> newDoor(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);

    std::shared_ptr<Waypoint> newWaypoint(std::string sceneName = kSceneMain);
    std::shared_ptr<Waypoint> newWaypoint(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);
    /** A waypoint made from its blueprint; one whose blueprint is missing is made all the same. */
    std::shared_ptr<Waypoint> newWaypointFromBlueprint(const std::string &resRef);

    std::shared_ptr<Trigger> newTrigger(std::string sceneName = kSceneMain);
    std::shared_ptr<Trigger> newTrigger(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);

    std::shared_ptr<Sound> newSound(std::string sceneName = kSceneMain);
    std::shared_ptr<Sound> newSound(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);

    std::shared_ptr<AnimatedCamera> newAnimatedCamera(std::string sceneName = kSceneMain);

    std::shared_ptr<DialogCamera> newDialogCamera(std::string sceneName = kSceneMain);

    std::shared_ptr<FirstPersonCamera> newFirstPersonCamera(float fovy, std::string sceneName = kSceneMain);

    std::shared_ptr<StaticCamera> newStaticCamera(std::string sceneName = kSceneMain);

    std::shared_ptr<ThirdPersonCamera> newThirdPersonCamera(CameraStyle style, std::string sceneName = kSceneMain);

    std::shared_ptr<AreaOfEffect> newAreaOfEffect(std::string sceneName = kSceneMain);
    std::shared_ptr<AreaOfEffect> newAreaOfEffect(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);

    std::shared_ptr<Encounter> newEncounter(std::string sceneName = kSceneMain);
    std::shared_ptr<Encounter> newEncounter(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);

    std::shared_ptr<Store> newStore(std::string sceneName = kSceneMain);
    std::shared_ptr<Store> newStore(const resource::Gff &gff, const SerializedIdentityContext &identityContext, std::string sceneName = kSceneMain);
    /** A store made from its blueprint; one whose blueprint is missing is made all the same. */
    std::shared_ptr<Store> newStoreFromBlueprint(const std::string &resRef);

    void prepareSavedRuntimeNamespace(const resource::Gff &ifo, const SerializedIdentityContext &identityContext);
    void restoreWorldTime(
        const resource::Gff &moduleIfo,
        uint32_t pauseDay,
        uint32_t pauseTime);
    void reserveSavedObjectIds(const resource::Gff &gff, const SerializedIdentityContext &identityContext, SerializedGraphRoot graphRoot);
    void resolveSavedObjectReferences();
    void bindSavedRuntimeState();
    void publishSavedRuntimeState();

    /**
     * World time as absolute elapsed world/simulation milliseconds.
     *
     * This is the canonical runtime clock. It advances with simulation dt and
     * is never rescaled; Mod_MinPerHour only changes how the calendar divides
     * it. The game saves store a day and a time of day instead, so that split
     * happens at the save and load boundaries and at a module start, which
     * keeps the day and time of day and counts them in the new module's hours.
     */
    uint64_t worldTimeMilliseconds() const { return _worldTimeMilliseconds; }
    /** Apply an effect to the target through the module's event queue, after the delay. */
    void queueEffectApplication(Object &target, EffectInstance effect, uint32_t delayMilliseconds = 0);
    /** SignalEvent: the event runs on the target through the module's event queue, after the delay. */
    void queueScriptEvent(Object &target, std::optional<std::reference_wrapper<const Object>> caller, const Event &event,
                          uint32_t delayMilliseconds = 0);
    /**
     * A click on \p target by \p clicker, sent by \p sender through the
     * module's event queue after the delay; a transition's click carries its
     * number.
     */
    void queueClick(const Object &target, const Object &sender, const Object &clicker,
                    std::optional<int> transition = std::nullopt, uint32_t delayMilliseconds = 0);
    /**
     * \p creature passing through \p subArea in one step, signalled to it
     * through the module's event queue in the order it crossed: it leaves and
     * enters again when it ends \p inside, and enters and leaves otherwise.
     */
    void queuePassage(Object &subArea, const std::shared_ptr<Creature> &creature, bool inside);
    /** Remove an effect from the target through the module's event queue. */
    void queueEffectRemoval(Object &target, EffectId id);
    /**
     * The world time \p seconds from now, in whole milliseconds, however many
     * days that spans; none for a delay a millisecond or more below zero, or
     * one that is not a number.
     */
    std::optional<uint64_t> delayedWorldTime(float seconds) const;
    /**
     * DelayCommand and AssignCommand: a timed event from caller that runs
     * command as owner when due.
     */
    void postDelayedCommand(Object &owner, std::optional<std::reference_wrapper<const Object>> caller, std::shared_ptr<Action> command, float seconds);
    /**
     * Visual programs 1601 and 1602 count their holders across all objects.
     * The speed blur turns on when the first holder is the player and turns
     * off when the last one goes; a minigame owns the blur while it runs.
     */
    void addMotionBlurProgram(bool onPlayer);
    void removeMotionBlurProgram();
    /**
     * Asks for the speed blur or takes it away. An asked-for blur is drawn
     * only while the Force Speed option is on; only TSL's options page
     * offers that option.
     */
    void setSpeedBlur(bool enabled);
    void setSpeedBlurRatio(float ratio);
    /**
     * Shows a videoeffects row over the world in place of the one showing:
     * its scan noise, its desaturation with channel modulation, Force Sight,
     * and the clairvoyance and fury overlays, each when the row enables it.
     * A negative row only takes the current one away. A row that enables any
     * of its parts becomes the current video effect.
     */
    void enableVideoEffect(int row);
    void disableVideoEffect();
    /**
     * In TSL the leader's Force Sight and Fury choose the video effect each
     * frame while no conversation is under way; their rows go away with the
     * effects and while one is under way.
     */
    void updateLeaderVideoEffect();
    /**
     * The same, asked for by a script. In TSL a script's effect is held: a
     * conversation shot without an effect of its own leaves it showing until
     * a script takes it away.
     */
    void enableScriptVideoEffect(int row);
    void disableScriptVideoEffect();
    bool isVideoEffectHeldByScript() const { return _scriptVideoEffectHeld; }
    /** A swoop race or turret session is running. */
    bool isMiniGameActive() const;
    /** Where the bike or the turret of the minigame that runs is; none without one. */
    std::optional<glm::vec3> miniGamePlayerPosition() const;
    /**
     * Destroy the target after the delay, through a destroy event whose
     * caller is \p callerId, kept whether or not that object still exists. A
     * destruction already pending for the target stays pending; whichever
     * falls due first destroys it.
     */
    void postObjectDestruction(Object &target, uint32_t callerId, float seconds, bool keepsCallerFade = false);
    /**
     * Every frame: the party falls when every member is down, and downed
     * members recover once no hostile has seen a member for a while.
     */
    void updateTemporaryDeath();
    /** Every frame: how fast the world runs while the game is over, and its end. */
    void updateDeathSequence();
    /** The fallen party's game is over. */
    void runDeathSequence();
    /** The title's death GUI: the sequel's gameover panel, or the first title's message. */
    void displayDeathMessage();
    bool isDeathMessageDisplayed() const;
    /** Menu keys pressed while the fallen party's game is over bring the fade to black forward. */
    void hurryDeathSequence();
    /** Menu keys while the controlled character lies dead hurry the death sequence. */
    bool handleDeathSequenceKey(const input::KeyEvent &event);
    /** The camera of a following death sequence orbits the last party member to fall. */
    void setLastPartyMemberTempKilled(const Creature &creature);
    /** Leave the game-over state, ending the game or cancelling a pending end. */
    void leaveGameOver(bool endGame) {
        _gameOver = false;
        _endGamePending = endGame;
        _endGameDelay = 0.0f;
        _showEndGameGui = true;
    }
    /**
     * EndGame: a script ends the game. With the end-game GUI the title's death
     * message comes up first; without it the game returns to the main menu on
     * the next frame.
     */
    void endGame(bool showGui);
    /**
     * StartCreditSequence: put up the closing credits, unless they are already
     * up. The area's music and ambient stop. The credits have the keys while
     * they are up, then whoever had them before.
     */
    void startCreditSequence(bool transparentBackground, const std::string &music);
    bool isCreditSequenceInProgress() const { return static_cast<bool>(_credits); }
    /** How loading the most recent save after death went. */
    enum class LastSaveLaunch {
        /** There are no saves, and a message box has said so. */
        NoSaves,
        Launched,
        /** No save of the current character can be loaded. */
        Unavailable,
        /** The save did not load, and a message box has said so. */
        Failed
    };
    /**
     * Load the current character's most recent save instead of ending the
     * game; with no saves it says so.
     */
    LastSaveLaunch launchMostRecentSave();
    /** Whether a panel holds the input instead of the world: a popup in play, or an exclusive screen. */
    bool hasModalPanel() const;
    /**
     * The mouse turns the third-person camera in play, or while a
     * conversation waits for its first line, with no popup taking the input.
     */
    bool isMouseLooking() const;
    /** In play, the HUD holds the pointer at the screen point, over the world behind it. */
    bool isPointerOnHUD(int x, int y) const;
    /** In play, the part of the HUD's target menu at the screen point (HUD::targetMenuPartAt). */
    TargetMenuPart targetMenuPartAt(int x, int y) const;
    /** End the game on the next frame, returning to the main menu. */
    void requestEndGame() {
        _endGamePending = true;
        _endGameDelay = 0.0f;
        _showEndGameGui = true;
    }

    uint8_t minutesPerHour() const { return _minutesPerHour; }

    /**
     * Whether the world currently being built came from loading a save from
     * disk, as opposed to a new game or an ordinary module transition.
     *
     * Authored scripts read this to skip entry work - spawns, cutscenes,
     * destruction - whose results the save already holds. It is true only
     * while the initial module of a save load is being restored, so an
     * ordinary transition or a revisit to a module the save already knows
     * reports false, as does the autosave of entering a module, which enters
     * it as the transition would have. An area's entered event runs its
     * script with the answer captured when the event was made.
     */
    bool isLoadingFromSaveGame() const { return _loadingFromSaveGame; }
    void setLoadingFromSaveGame(bool loading) { _loadingFromSaveGame = loading; }

    /** The dialog the last request to talk named; empty for one that named none, or a shout. */
    const std::string &lastConversation() const { return _lastConversation; }
    void setLastConversation(std::string conversation) { _lastConversation = std::move(conversation); }

    /** The number scripts keep for a button-mash check; nothing else reads it, and it is not saved. */
    int buttonMashCheck() const { return _buttonMashCheck; }
    void setButtonMashCheck(int check) { _buttonMashCheck = check; }

    /**
     * Persist the current state of one roster NPC over its availnpc record.
     *
     * Scripts call this when a companion's state has to survive independently
     * of the party it is or is not currently in - the roster record is what a
     * later spawn reads back. Purely a write: membership, availability,
     * control and placement are all left alone, and a slot holding no creature
     * is silently nothing to save.
     */
    void saveNpcState(int npc);

    /** Persist one live creature as a detached PartyTable roster record. */
    void saveRosterState(
        const RosterIdentity &identity,
        const Creature &creature);

    /** Materialize an available, unbound slot from AVAILNPC/AVAILPUP. */
    std::shared_ptr<Creature> materializeRosterCreature(
        const RosterIdentity &identity);

    /** End a bound roster representation without changing availability. */
    bool killRosterCreature(const RosterIdentity &identity);

    /** The minutes an hour lasts in a module whose Mod_MinPerHour is 0. */
    static constexpr uint8_t kDefaultMinutesPerHour = 5;

    /**
     * Length of a game day in world-time milliseconds.
     *
     * Mod_MinPerHour shortens the day - an in-game hour lasts that many
     * minutes of world time - it does not change the rate at which the clock
     * advances. The day length is
     * MinutesPerHour * 60 * 1000 * HOURS_IN_DAY and the raw timer accumulates
     * elapsed time.
     */
    uint32_t millisecondsPerWorldDay() const { return millisecondsPerWorldHour() * kHoursInDay; }

    /** Length of a game hour in world-time milliseconds: Mod_MinPerHour minutes. */
    uint32_t millisecondsPerWorldHour() const { return static_cast<uint32_t>(_minutesPerHour) * kMillisecondsInMinute; }

    /**
     * Calendar day, derived from the canonical clock. Calendar time is a real
     * engine concept - day/night cycles, NPC schedules, waiting - and not just
     * a detail of the save format.
     */
    uint32_t worldTimeDay() const {
        return calendarDay(_worldTimeMilliseconds);
    }

    /** The calendar year of the current day. */
    uint32_t worldTimeYear() const { return worldTimeDay() / kCalendarDaysInYear; }
    /** The calendar month of the current day, from 1 to 12. */
    uint32_t worldTimeMonth() const { return worldTimeDay() / kCalendarDaysInMonth % kCalendarMonthsInYear + 1; }
    /** The day of the month of the current day, from 1 to 28. */
    uint32_t worldTimeDayOfMonth() const { return worldTimeDay() % kCalendarDaysInMonth + 1; }

    /** World milliseconds elapsed within the current calendar day. */
    uint32_t worldTimeOfDay() const {
        return calendarTimeOfDay(_worldTimeMilliseconds);
    }

    /** The calendar day of a world time in milliseconds. */
    uint32_t calendarDay(uint64_t milliseconds) const {
        return static_cast<uint32_t>(milliseconds / millisecondsPerWorldDay());
    }

    /** The time of day of a world time in milliseconds. */
    uint32_t calendarTimeOfDay(uint64_t milliseconds) const {
        return static_cast<uint32_t>(milliseconds % millisecondsPerWorldDay());
    }

    /**
     * The world time in milliseconds of a calendar day and time; a time
     * beyond the day length is taken as it stands.
     */
    uint64_t toWorldMilliseconds(uint32_t day, uint32_t time) const {
        return static_cast<uint64_t>(day) * millisecondsPerWorldDay() + time;
    }

    /** Sets \p event due at the world time \p milliseconds, as a day and a time of day. */
    void setEventDue(SavedEventRecord &event, uint64_t milliseconds) const;
    /** Sets \p event due \p delayMilliseconds from now on the world clock. */
    void setEventDueAfter(SavedEventRecord &event, uint64_t delayMilliseconds) const {
        setEventDue(event, _worldTimeMilliseconds + delayMilliseconds);
    }

    /** The hour of the current calendar day, from 0 to 23. */
    uint32_t worldTimeHour() const {
        return worldTimeOfDay() / millisecondsPerWorldHour();
    }
    /** The minute of the current hour, which lasts Mod_MinPerHour minutes: from 0 to Mod_MinPerHour - 1. */
    uint32_t worldTimeMinute() const { return worldTimeOfDay() % millisecondsPerWorldHour() / kMillisecondsInMinute; }
    /** The second of the current minute, from 0 to 59. */
    uint32_t worldTimeSecond() const { return worldTimeOfDay() % kMillisecondsInMinute / kMillisecondsInSecond; }
    /** The millisecond of the current second, from 0 to 999. */
    uint32_t worldTimeMillisecondOfSecond() const { return worldTimeOfDay() % kMillisecondsInSecond; }
    /**
     * Whether it is dusk or night in the module, from the hour of the world
     * clock against the module's dawn and dusk hours. Equal hours are day all
     * day; the dawn hour is dawn and the dusk hour dusk.
     */
    bool isNightTime() const;
    /**
     * SetTime: the world clock moves on to the time of day, into the next day
     * when that time is already past; hours past a day carry whole days,
     * counted on from today. Any negative field leaves it alone.
     */
    void advanceToTime(int hours, int minutes, int seconds, int milliseconds);
    /** World milliseconds since a calendar day and time; none for a moment still ahead. */
    uint64_t worldTimeSince(uint32_t day, uint32_t time) const {
        return millisecondsSince(_worldTimeMilliseconds, toWorldMilliseconds(day, time));
    }
    /** World milliseconds since the world time \p then; none for a moment still ahead. */
    uint64_t worldTimeSince(uint64_t then) const {
        return millisecondsSince(_worldTimeMilliseconds, then);
    }
    /** The milliseconds from a calendar day and time to \p now; none for a moment after it. */
    uint64_t millisecondsSince(uint64_t now, uint32_t day, uint32_t time) const {
        return millisecondsSince(now, toWorldMilliseconds(day, time));
    }
    /** The milliseconds from \p then to \p now; none for a moment after it. */
    static uint64_t millisecondsSince(uint64_t now, uint64_t then) {
        return now > then ? now - then : 0;
    }
    /**
     * Moves the stamp \p day, \p time of a timer that runs every \p interval
     * milliseconds on as getNextStamp has it; a stamp that is not set takes
     * \p now.
     */
    void advanceStamp(uint32_t &day, uint32_t &time, uint64_t interval, uint64_t now) const {
        const uint64_t stamp =
            isWorldTimeStamped(day, time) ? getNextStamp(toWorldMilliseconds(day, time), interval, now) : now;
        day = calendarDay(stamp);
        time = calendarTimeOfDay(stamp);
    }
    /**
     * Moves the stamp \p day, \p time back to \p now when it is ahead of it,
     * as getStampNotAfter has it; whether it moved.
     */
    bool clampStamp(uint32_t &day, uint32_t &time, uint64_t now) const {
        if (!isWorldTimeStamped(day, time)) {
            return false;
        }
        const uint64_t stamp = toWorldMilliseconds(day, time);
        const uint64_t kept = getStampNotAfter(stamp, now);
        if (kept == stamp) {
            return false;
        }
        day = calendarDay(kept);
        time = calendarTimeOfDay(kept);
        return true;
    }
    /**
     * The seconds left at the time \p now, on the clock the effect is timed
     * by, of a temporary effect, below zero once past; none for an effect that
     * is not temporary.
     */
    std::optional<float> remainingEffectDuration(const EffectInstance &effect, uint64_t now) const;

    template <class T>
    inline std::shared_ptr<T> getObjectById(uint32_t id) const {
        return std::dynamic_pointer_cast<T>(getObjectById(id));
    }

    /** The incarnation the next object made takes: objects take them in the order they are made. */
    uint64_t nextRuntimeIncarnation() const { return _nextRuntimeIncarnation; }

    template <class T, class... Args>
    inline std::shared_ptr<T> newObject(Args &&...args) {
        while (_objectById.count(_nextObjectId) ||
               _publishedRuntimeObjectIds.count(_nextObjectId) ||
               (_stagedRuntimeObjectGraph &&
                _stagedRuntimeObjectGraph->objectById.count(_nextObjectId)) ||
               _reservedSavedObjectIds.count(_nextObjectId)) {
            ++_nextObjectId;
        }
        return newObjectAtId<T>(_nextObjectId++, false, std::forward<Args>(args)...);
    }

    /** Construct a presentation-only object outside the gameplay registry. */
    template <class T, class... Args>
    inline std::shared_ptr<T> newPresentationObject(Args &&...args) {
        auto object = std::make_shared<T>(
            _nextPresentationObjectId--, std::forward<Args>(args)...);
        object->_runtimeState = Object::RuntimeState::Presentation;
        object->_runtimeIncarnation = _nextRuntimeIncarnation++;
        return object;
    }

    template <class T, class... Args>
    inline std::shared_ptr<T> newAction(Args &&...args) {
        return std::make_shared<T>(*this, _services, std::forward<Args>(args)...);
    }

    template <class T, class... Args>
    inline std::shared_ptr<T> newEffect(Args &&...args) {
        return std::make_shared<T>(std::forward<Args>(args)...);
    }

    EffectId allocateEffectId() { return _effectIds.allocate(); }
    EffectIdImportResult importEffectId(EffectId id) { return _effectIds.importId(id); }
    bool setNextEffectId(EffectId id) { return _effectIds.setNextId(id); }
    EffectId nextEffectId() const { return _effectIds.nextId(); }
    bool hasEffectId(EffectId id) const { return _effectIds.contains(id); }
    size_t effectIdCount() const { return _effectIds.size(); }
    bool bindEffectCreator(EffectInstance &effect) const;
    bool bindSavedObjectReference(SavedObjectReference &reference) const;
    std::shared_ptr<Object> resolveSerializedObjectReference(
        uint32_t id,
        const SerializedIdentityContext &identityContext) const;
    std::shared_ptr<Object> getObjectBySavedId(uint32_t id) const;
    /**
     * Registers the saved identity id for object. assignIdentity false claims
     * the mapping without renaming the object, for a representation that is
     * owned by a record in another identity domain.
     */
    void registerSavedObjectIdentity(
        uint32_t id,
        const std::shared_ptr<Object> &object,
        const SerializedIdentityContext &identityContext,
        bool assignIdentity = true);

    const SaveResourceShadows &saveResourceShadows() const {
        return _saveResourceShadows;
    }
    void captureSaveResourceShadow(
        SaveResourceKey key,
        const resource::Gff &source) {
        _saveResourceShadows.capture(std::move(key), source);
    }

    template <class... Args>
    inline std::shared_ptr<Event> newEvent(Args &&...args) {
        return std::make_shared<Event>(std::forward<Args>(args)...);
    }

    template <class... Args>
    inline std::shared_ptr<Location> newLocation(Args &&...args) {
        return std::make_shared<Location>(std::forward<Args>(args)...);
    }

    template <class... Args>
    inline std::shared_ptr<Talent> newTalent(Args &&...args) {
        return std::make_shared<Talent>(std::forward<Args>(args)...);
    }

    // END Objects

    // Global variables

    /** A global number is kept in a signed byte, as saves store it. */
    static constexpr int kMinGlobalNumber = resource::GVT::kMinNumber;
    static constexpr int kMaxGlobalNumber = resource::GVT::kMaxNumber;

    bool getGlobalBoolean(const std::string &name) const;
    int getGlobalNumber(const std::string &name) const;
    /** None for a location never set, which scripts read as the origin, facing 0. */
    std::shared_ptr<Location> getGlobalLocation(const std::string &name) const;
    std::string getGlobalString(const std::string &name) const;

    struct GVCompare {
        bool operator()(const std::string &lhs, const std::string &rhs) const {
            return boost::algorithm::ilexicographical_compare(lhs, rhs);
        }
    };

    const std::map<std::string, std::string, GVCompare> &globalStrings() const { return _globalStrings; }
    const std::map<std::string, bool, GVCompare> &globalBooleans() const { return _globalBooleans; }
    const std::map<std::string, int, GVCompare> &globalNumbers() const { return _globalNumbers; }
    const std::map<std::string, std::shared_ptr<Location>, GVCompare> &globalLocations() const { return _globalLocations; }

    void setCustomToken(int token, std::string value);
    /**
     * Custom tokens up to this number carry the values of feedback lines and
     * the like: scripts cannot set them, and saves leave them out.
     */
    static constexpr int kLastReservedCustomToken = 9;
    /**
     * Resolves the tokens of a talk-table string for the party leader: custom
     * tokens, the tokens of stringtokens.2da (names, gender forms, race,
     * class and the like), "<<" and "{{" escapes, and {...} notes, which are
     * dropped. A token that resolves to nothing reads "<UNRECOGNIZED TOKEN>".
     */
    std::string substituteCustomTokens(std::string str) const;
    /**
     * As substituteCustomTokens, for conversation and bark text, whose tokens
     * are those of the player character, or of the companion put in its place,
     * whoever leads the party.
     */
    std::string substituteDialogTokens(std::string str) const;
    /**
     * An interface string: the talk-table string of strRef resolved as
     * substituteCustomTokens does. Talk-table strings read any other way keep
     * their tokens and {...} notes as written.
     */
    std::string getInterfaceText(int strRef) const;
    /**
     * As getInterfaceText, after setting the given custom tokens to the given
     * values. The tokens keep those values afterwards, as the tokens set for a
     * feedback line do.
     */
    std::string getInterfaceText(int strRef, const std::map<int, std::string> &tokens);
    /**
     * A feedback line's text: the talk-table string of strRef resolved with
     * no subject, so a token that names a creature (its name, race, class,
     * alignment or gender form) reads its default, and with actions shown.
     */
    std::string getFeedbackText(int strRef) const;
    /**
     * As getFeedbackText, after setting the given custom tokens to the given
     * values, which they keep afterwards.
     */
    std::string getFeedbackText(int strRef, const std::map<int, std::string> &tokens);
    /**
     * As substituteCustomTokens, for text shown with its actions hidden: the
     * text of <StartAction> and <StartCheck> sections, up to </Start>, is
     * hidden. Used for message-screen and journal lines, item names and
     * descriptions, and the names shown over a target and in the menus.
     */
    std::string substituteLogTokens(std::string str) const;
    /** As substituteLogTokens, with the tokens resolved for the given creature. */
    std::string substituteLogTokens(std::string str, const Creature &subject) const;

    void setGlobalBoolean(const std::string &name, bool value);
    void setGlobalLocation(const std::string &name, const std::shared_ptr<Location> &location);
    void setGlobalNumber(const std::string &name, int value);
    void setGlobalString(const std::string &name, const std::string &value);

    // END Global variables

    std::map<int, std::string> parseCustomTokens(
        const resource::Gff &ifoGff) const;
    void replaceCustomTokens(std::map<int, std::string> tokens);
    PreparedSaveLoad prepareSaveLoad(const resource::SaveSlotDescriptor &slot);
    PreparedDestinationModule prepareDestinationModule(
        const std::string &name,
        bool initialSaveRestore,
        std::shared_ptr<const resource::SaveWorkingState> workingState);
    /** Checks what the director prepared and makes it a destination to load. */
    PreparedDestinationModule validateDestination(
        const std::string &name,
        std::unique_ptr<resource::PreparedModuleLoad> resources,
        bool initialSaveRestore);
    bool restoreSaveLoad(PreparedSaveLoad prepared);
    /** Give up the current session for a checked save and restore the save. */
    bool commitSaveLoad(PreparedSaveLoad prepared);
    bool loadPreparedModule(
        PreparedDestinationModule prepared,
        std::string entry,
        bool initialSaveRestore,
        bool resourcesCommitted,
        std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState = nullptr);
    struct ModuleLoad;
    /** The load under way, from the leaving of its source to its arrival. */
    std::shared_ptr<ModuleLoad> _load;
    std::shared_ptr<ModuleLoad> beginLoad(
        PreparedDestinationModule prepared,
        std::string entry,
        bool initialSaveRestore,
        bool resourcesCommitted,
        std::shared_ptr<const resource::SaveWorkingState> sourceWorkingState);
    /**
     * Takes the load under way a step further, and ends it when it is done
     * or has failed.
     *
     * @param until when a step that reads rooms stops, to give the frame
     *        back; none for a load that runs to its end, showing its own
     *        frames
     * @return whether the load has more to do
     */
    bool stepLoad(std::optional<std::chrono::steady_clock::time_point> until);
    bool runLoadStage(ModuleLoad &load, std::optional<std::chrono::steady_clock::time_point> until);
    /** Whether the load under way has given its frame back between two steps. */
    bool isLoadBetweenSteps() const;
    void logResourceResidency() const;
    /** @return whether the source module was left; it is whole if not */
    bool leaveSourceModule(ModuleLoad &load);
    void commitDestination(ModuleLoad &load);
    void buildDestination(ModuleLoad &load);
    /**
     * Makes each creature an area's encounters may spawn once, and lets it go
     * again: what it is made of stays in the resource caches, and a wave that
     * appears later has nothing to read.
     */
    void readEncounterCreatures(Area &area);
    void validatePreparedDestination(
        const PreparedDestinationModule &prepared) const;
    void validatePartyLoad(const resource::Gff *partyTable) const;
    void retireToMainMenu();

    void deserializeGlobalVariables(resource::Gff &gvtGff);
    void deserializeParty(
        resource::Gff &ifoGff,
        const std::shared_ptr<resource::Gff> &ptGff,
        const SerializedIdentityContext &moduleIdentityContext);
    /**
     * Lets the party's current representations claim the saved identities a
     * restored module graph gave the party identities they stand for.
     */
    void registerSavedPartyIdentities(
        const resource::Gff &ifoGff,
        const SerializedIdentityContext &moduleIdentityContext);
    void publishPartyRuntimeState(
        resource::Gff &ifoGff,
        const std::shared_ptr<resource::Gff> &ptGff,
        const std::shared_ptr<resource::Gff> &pcGff,
        const SerializedIdentityContext &moduleIdentityContext);
    /** The party table's contents: the party's state and the message lists saved with it. */
    struct PartyTable {
        Party::PersistedState party;
        std::vector<MessageLog::DialogEntry> dialogMessages;
        std::vector<MessageLog::Entry> logMessages;
    };
    PartyTable parsePartyTable(const resource::Gff &ptGff) const;
    void replacePartyTable(PartyTable table);
    void deserializePazaakPartyTable(resource::Gff &ptGff);
    void deserializeGalaxyMap(resource::Gff &ptGff);
    void resetGalaxyMap();
    void deserializePartyMembers(resource::Gff &ptGff);
    void deserializeJournal(const resource::Gff &ptGff);
    void deserializeInventory(resource::Gff &inventoryGff);

private:
    friend class Area;
    friend class Object;
    friend class Store;
    friend class TestGameModule;
    friend class ModuleSnapshotBuilder;
    friend class SaveWideSnapshotBuilder;
    friend struct SerializedScriptSituation;
    friend class SavedScriptContinuation;

    /** No videoeffects row is the current effect. */
    static constexpr int kNoVideoEffect = -2;
    /** A menu attack within this many seconds of the last one is a repeated attack. */
    static constexpr float kAttackMashWindow = 3.0f;

    /**
     * A video effect (videoeffects.2da) in this game's colours: the overlays it
     * lays, its fury level and its desaturation. A blank cell is zero.
     */
    struct VideoEffectRow {
        /** Whether the effect lays scan noise. */
        bool scanNoise {false};
        /** Whether the effect desaturates the screen. */
        bool saturation {false};
        /** Either clairvoyance column lays the same overlay. */
        bool clairvoyance {false};
        /** Whether the effect lays the Force Sight overlay. */
        bool forceSight {false};
        /** The effect's fury level. */
        int fury {0};
        /** The colour the screen is modulated by. */
        glm::vec3 modulation {0.0f};
        /** How much colour is kept while desaturated. */
        float saturationAmount {0.0f};
    };

    /** A dialogue text token (stringtokens.2da). A blank cell is -1. */
    struct StringTokenRow {
        /** The strings the token may give, strref1 to strref4. */
        std::array<int, 4> strRefs {-1, -1, -1, -1};
        /** The string the token gives when none of the others applies. */
        int defaultStrRef {-1};
        /** The action the token's strings depend on. */
        int action {-1};
    };

    /** The keys an input event takes. */
    struct InputEventKeys {
        /** The key. */
        int key {0};
        /** The alternate key of a two-key event; none for a single-key one. */
        std::optional<int> alternateKey;
    };

    /** A tutorial window (tutorial.2da): this game's message of each page, none where blank, and its icon. */
    struct TutorialRow {
        /** The message of each page, none where blank. */
        std::vector<std::optional<int>> messages;
        /** The same for a player with a controller. */
        std::vector<std::optional<int>> controllerMessages;
        /** The window's icon. */
        std::string icon;
    };

    /**
     * How the world's sounds play: as usual, under a menu over the module or
     * a loading screen with music, under the player's pause, or all paused
     * while a save's own load screen or a loading screen without music is up.
     */
    enum class SoundMode {
        Playing,
        Menu,
        PlayerPause,
        AllPaused
    };

    resource::GameID _gameId;
    std::filesystem::path _path;
    OptionsView &_options;
    ServicesView &_services;
    ResourceRetirement _resourceRetirement;
    IConsole &_console;

    // Tables

    std::vector<VideoEffectRow> _videoEffects;
    /** By token; the first row of a token is the one used. */
    std::unordered_map<std::string, StringTokenRow> _stringTokens;
    /** The input events, by number: the built-in ones and keymap.2da's. */
    std::unordered_map<int, InputEventKeys> _inputEvents;
    /** A controller's button that makes an input event, or one key of a two-key one. */
    struct GamepadInputEvent {
        int event {0};
        bool alternate {false};
        input::KeyCode key {input::KeyCode::Unknown};
    };
    /** The controller's buttons as bound: each row's own, then the further ones that the minigames take. */
    std::vector<GamepadInputEvent> _gamepadInputEvents;
    /** The controller's button each keymap.2da row takes now, by label. */
    std::map<std::string, input::KeyCode> _keymapRowButtons;
    /** The key-name strings of bindablekeys.2da, by keyboard key from the first. */
    std::vector<int> _keyNameStrRefs;
    /** The keyboard keys of bindablekeys.2da, by keyboard key from the first; none for one the game does not know. */
    std::vector<std::optional<input::KeyCode>> _keyCodes;
    /** The bindablekeys.2da name of each keyboard key, past its prefix, from the first. */
    std::vector<std::string> _keyNames;
    /** The free-look key, which KotOR takes outside its input events. */
    std::optional<input::KeyCode> _freeLookKey;
    /** The keymap has free look's event, whether or not a keyboard key makes it. */
    bool _freeLookOffered {false};
    /** Whether each keyboard key of bindablekeys.2da may be bound, from the first. */
    std::vector<bool> _bindableKeys;
    /** The key number each keymap.2da row takes now, and the one the keymap gives it, by label. */
    std::unordered_map<std::string, int> _keymapRowKeys;
    std::unordered_map<std::string, int> _keymapDefaultKeys;
    /** Where the keyboard's keys go while a key is being bound. */
    std::function<void(input::KeyCode)> _keyCapture;
    std::vector<TutorialRow> _tutorials;
    /** The feedbacktext.2da strings; none where blank. */
    std::vector<std::optional<int>> _feedbackTexts;
    /** The trap types of traps.2da, by row. */
    std::vector<TrapTypeRow> _trapTypes;
    /** ChemicalCreate, read at start-up. */
    std::shared_ptr<resource::TwoDA> _chemicalCreate;
    /** The first letter of each gender.2da row's GENDER cell; none where blank. */
    std::vector<std::optional<char>> _genderLetters;

    // END Tables

    Screen _screen {Screen::None};
    /** The screen a forced level-up was opened over, which it returns to. */
    Screen _levelUpReturnScreen {Screen::InGame};
    /** The input class a forced level-up found, which has the keys again once it closes. */
    InputClass _levelUpInputClass {InputClass::Play};
    /** Whether a forced level-up paused play, which it unpauses when done. */
    bool _levelUpPaused {false};
    /** The screen party selection was last opened over. */
    Screen _partySelectionUnderneath {Screen::InGame};
    bool _soloModeQueryOpen {false};
    bool _freeLook {false};
    /** See inputClass. */
    InputClass _inputClass {InputClass::Play};
    /** The menus took the input last, rather than play: the galaxy map cannot open. */
    bool _menusHaveInput {false};
    /** Play's HUD panel is up: the menus and a conversation's first line take it down, play puts it back. */
    bool _hudPanelShown {true};
    /**
     * A minigame's input class hides the pointer. It stays hidden through a
     * conversation or a menu over the minigame; play, or the menus taken
     * while the HUD panel is up, show it again.
     */
    bool _minigameHidesPointer {false};
    /**
     * The HUD is drawn: free look hides it, and free look's own ways out, a
     * conversation's opening and end, and leaving the module show it again,
     * but not a conversation's first line, nor its camera taking the view.
     */
    bool _hudDrawn {true};
    /**
     * The keys bound to play's events, and either Shift and the tooltips key
     * bound to any event, each with the input classes, one bit per class,
     * whose keymap column takes its event.
     */
    std::unordered_map<input::KeyCode, int> _playKeyInputClasses;
    bool _playerInputBlocked {false};
    /** The size of the screen the tooltips' panel was loaded for; none before the first load. */
    std::optional<glm::ivec2> _tooltipPanelScreenSize;
    /** The tooltips key holds tooltips at once. */
    bool _tooltipsInstant {false};
    /** When the quick save key was last pressed in play, in real microseconds. */
    std::optional<uint64_t> _quickSaveKeyMicros;
    /** See isLeftButtonHeld. */
    bool _leftButtonHeld {false};
    /** See useUpLeftPress. */
    bool _leftPressUsedUp {false};
    /** See isMouseLookHeld. */
    bool _mouseLookHeld {false};
    Gamepads _gamepads;
    bool _controllerConnected {false};
    /** Where the mouse left the pointer as a controller took over; none while the mouse has it. */
    std::optional<glm::ivec2> _idlePointer;
    /** Where a mouse at rest has crept to since. */
    std::optional<glm::ivec2> _creptPointer;
    bool _controllerInUse {false};
    void setControllerInUse(bool inUse);
    /** Follows whether the mouse, the keyboard or a controller is in use; see isPointerIdle and isControllerInUse. */
    void followDeviceUse(const input::Event &event);
    /** Has the screen and the box over it follow the pointer to \p position, where the mouse did not take it. */
    void tellPointerAt(glm::ivec2 position);
    std::map<input::KeyCode, std::string> _controllerButtonNames;
    /** The screens load the layouts made for a controller. */
    bool _controllerLayouts {false};
    /** When the layouts last changed, in real microseconds; none once they may again. */
    std::optional<uint64_t> _layoutsChangedMicros;
    /** The key each controller's key held was pressed as, which it is let go as. */
    std::map<input::KeyCode, input::KeyCode> _gamepadKeysPressed;
    /** An arrow key that a controller's key holds in a menu, and the seconds until it repeats. */
    struct GamepadRepeat {
        input::KeyCode gamepadKey;
        input::KeyCode arrow;
        float wait;
    };
    std::optional<GamepadRepeat> _gamepadRepeat;
    float _followCameraZoom {1.0f};
    /**
     * An arrival in a minigame area took the leader out of the scene, which
     * leaves play without a creature it controls until play has the keys
     * again. Not saved: a load into such an area is an arrival too.
     */
    bool _minigameTookLeader {false};
    /** See alternateActionsHeld. */
    bool _alternateActionsHeld {false};
    /**
     * The world time a click was last shut off at, as a calendar day and time
     * of day, which a module change keeps, and for how long.
     */
    uint32_t _noClickDay {0};
    uint32_t _noClickTime {0};
    uint32_t _noClickMilliseconds {0};
    /** The videoeffects row that is the current effect, whether or not any of its parts is drawn. */
    int _videoEffectType {kNoVideoEffect};
    bool _scriptVideoEffectHeld {false};
    RuntimeObjectRef<Creature> _postDialogCharacterSwitch;

    struct DeveloperOverlay {
        bool visible {false};
        bool triggers {true};
        bool actorLabels {true};
        bool longActorLabels {false};
        bool watchedValues {true};
    };

    DeveloperOverlay _developerOverlay;
    std::shared_ptr<graphics::Font> _developerFont;

    // Non-blocking minigame lifecycle session: origin module/state -> minigame
    // module -> auto-start -> forced-success finish -> return to origin. Passive
    // bookkeeping only; it does not touch party membership, inventory, or story.
    struct MinigameLifecycle {
        bool active {false};        // a lifecycle session is in progress (return pending)
        bool haveOrigin {false};    // origin position/facing captured
        std::string originModule;   // module resref to return to
        glm::vec3 originPosition {0.0f};
        float originFacing {0.0f};
        bool forcedSuccess {true}; /**< Finish is always non-blocking success */
    };

    MinigameLifecycle _turretLifecycle;

    // A turret session scheduled by the startturretgame console command. The
    // transition goes through the normal deferred module load, so whether the
    // target really is a turret area is only known once it has loaded; this
    // carries the return origin across that gap.
    struct PendingTurretRequest {
        bool active {false};
        std::string targetModule;
        std::string originModule;
        glm::vec3 originPosition {0.0f};
        float originFacing {0.0f};
        bool haveOrigin {false};
    };

    PendingTurretRequest _pendingTurret;

    /**
     * A movie waiting to play, whether area music set to play through movies
     * plays on while it runs, and whether Escape or a click ends it.
     */
    struct QueuedMovie {
        std::string name;
        bool streamingMusic {false};
        bool skippable {true};
    };

    std::shared_ptr<movie::IMovie> _movie;
    /** Whether Escape or a click ends the movie playing. */
    bool _movieSkippable {true};
    /**
     * The movies queued by scheduled transitions, each found and once, until
     * a script's movie plays them, the next module is loaded or the
     * transition's scheduling is taken back.
     */
    std::vector<std::string> _moduleTransitionMovies;
    /** The movies to play, in turn, once the one playing ends. */
    std::deque<QueuedMovie> _movieQueue;
    /** The movies a script queued to play together, each found and once. */
    std::vector<std::string> _scriptMovies;
    /** Those of the script's movies queued as ones that cannot be skipped. */
    std::set<std::string> _unskippableScriptMovies;
    /** KotOR's evil ending is under way: from the queue holding its movie to the end of the credits, or of the session. Its movies play without their sound. */
    bool _evilEndingInProgress {false};
    /** KotOR's evil ending music, started as each list of movies starts while the evil ending is under way. */
    std::shared_ptr<audio::AudioSource> _endingMusic;
    LoadScreenHints _loadScreenHints;
    /** The picture, progress and hint the loading screen shows. */
    std::string _loadScreenImage;
    int _loadScreenProgress {0};
    std::string _loadScreenHint;
    /** Whether the loading screen covers a save. */
    bool _loadScreenSaving {false};
    /** When the loading screen was last shown or its hint last timed, in microseconds of real time. */
    uint64_t _loadScreenHintTimed {0};
    /** The time the hint has been timed since a load began or it last changed, in microseconds. */
    uint64_t _loadScreenHintElapsed {0};
    std::shared_ptr<PresentationPointer> _pointer;
    float _gameSpeed {1.0f};
    CameraType _cameraType {CameraType::ThirdPerson};
    /** The live camera mode (see cameraMode). */
    int _cameraMode {kOnAStickCameraMode};
    /** The mode the engine last set for the camera that shows the scene. */
    int _engineCameraMode {kOnAStickCameraMode};
    /** The type of the camera last updated; none since the module started. */
    std::optional<CameraType> _updatedCameraType;
    CameraType _savedCameraType {CameraType::ThirdPerson};
    bool _paused {false};
    /** Whether a pause or a menu held the world as the last frame ended. */
    bool _worldWasHeld {false};
    /** The seconds that passed before a menu held the world, which it has yet to live through. */
    float _worldTimeOwed {0.0f};
    /** The seconds the world's clock goes through in the current frame; see worldClockStep(). */
    float _worldClockStep {0.0f};
    /** The sound mode the world's sounds were last paused or resumed for. */
    SoundMode _soundMode {SoundMode::Playing};
    int _motionBlurPrograms {0};
    /** The speed blur is asked for, whether or not it is drawn. */
    bool _speedBlurWanted {false};
    bool _autoPaused {false};
    PauseReason _pauseReason {PauseReason::Other};

    /** A request to pause or unpause play, taken at the end of the frame (see setPaused). */
    struct PauseRequest {
        bool paused {false};
        PauseReason reason {PauseReason::Other};
        bool autoPause {false};
    };
    std::optional<PauseRequest> _pauseRequest;

    /** Takes the pause request made during the frame. */
    void applyPauseRequest();
    /** Everything a frame updates before it takes the pause request. */
    void updateFrame(float frameTime);

    // Target presentation

    struct HostileHilite {
        RuntimeObjectRef<Creature> creature;
        float timer {0.0f};
    };

    bool _lastTargetLook {false};
    float _attackMashTime {0.0f};
    std::set<uint32_t> _dialogOrientationLocks;
    std::set<uint32_t> _dialogHeadFollowLocks;
    bool _leaderAnswersInDialog {false};
    /** See isDialogUnderWay. */
    bool _dialogUnderWay {false};
    /** See setConversationHidesPointer. */
    bool _conversationHidesPointer {false};
    /** The EnvAudio last rendered: an environment is loaded only when it changes. */
    std::optional<int> _envAudio;
    /** The room last rendered, so a room's sound is looked up only when the room changes. */
    const Room *_soundRoom {nullptr};
    /** See conversationIgnoresStartRange. */
    bool _conversationIgnoresStartRange {false};
    /** The area's scene graph and its walkmesh revision as the mixer last heard of them. */
    std::pair<const scene::ISceneGraph *, uint32_t> _obstructionRevision {nullptr, 0};
    /** The admission of the request to talk a conversation script has still to answer. */
    GlobalFade::DialogTicket _conversationRequest;
    /** See admitConversationRequest. */
    bool _conversationRequestAdmitted {false};
    /** The conversation screen is up and its conversation has not yet spoken its first line. */
    bool conversationWaitsToSpeak() const;
    /** Play's HUD is up and drawn, where the camera and the screen show it; it takes the pointer only then. */
    bool isHUDShown() const;

    /** Whether the container screen pauses the area: it does unless it opened during a conversation. */
    bool _containerPausesArea {true};
    /** The screen the container screen was last opened over. */
    Screen _containerUnderneath {Screen::InGame};
    std::vector<HostileHilite> _hostileHilites;

    void showTarget(const std::shared_ptr<Object> &object, bool look, bool camera);
    void updateHostileHilites(float dt);

    // END Target presentation

    // Tutorial windows

    /** A tutorial window and the action it interrupted, to be taken once it is dismissed. */
    struct TutorialRequest {
        int id {0};
        uint32_t actor {script::kObjectInvalid};
        uint32_t subject {script::kObjectInvalid};
        uint32_t param {0};
        /** Runs once the window is dismissed. */
        std::function<void()> onClosed;
    };

    /** The window asked for this frame; it opens on the next. */
    std::optional<TutorialRequest> _tutorialPending;
    /** What windows a later request in the same frame replaced held back; it goes ahead on the next frame. */
    std::vector<std::function<void()>> _tutorialsReplaced;
    /** The window open, if any. */
    std::optional<TutorialRequest> _tutorial;
    int _tutorialPage {0};
    /** The open window paused play, and resumes it when dismissed. */
    bool _tutorialPausedGame {false};
    /** The shown status summary paused the game. */
    bool _statusSummaryPausedGame {false};
    /**
     * A script's message box or the datapad box paused play, which resumes
     * once no box holds the pause.
     */
    bool _messageBoxPausedGame {false};
    /** A script's message box holds the pause a box took. */
    bool _scriptBoxHoldsPause {false};
    /** The datapad box holds the pause a box took. */
    bool _datapadHoldsPause {false};
    /**
     * A box opens: play pauses unless it is paused already or a conversation
     * is under way, and \p holder, the box, holds the pause a box took.
     */
    void holdBoxPause(bool &holder);
    /** \p holder, a box, lets go of the pause; play resumes when no box holds it. */
    void releaseBoxPause(bool &holder);
    /** Every box lets go of the pause, and play resumes when a box took it. */
    void releaseMessageBoxPause();
    /** The texts of datapads waiting for the datapad box to close, first first. */
    std::deque<std::string> _pendingDatapads;
    /** Shows a datapad's text in the datapad box, pausing play. */
    void openDatapadBox(const std::string &text);
    /** The datapad box closed: the next waiting datapad shows, or play resumes. */
    void onDatapadBoxClosed();
    /**
     * Whether the tutorial window opened after the other message box, which
     * it is then drawn over and takes the input before.
     */
    bool _tutorialPopupOnTop {true};

    /** Whether the tutorial window is open and over the other message box, or that box is closed. */
    bool isTutorialPopupOver() const;
    /** Play is on the screen, with no conversation under way and the game not over. */
    bool actionKeysLive() const;
    /**
     * The other message box, about to be shown, goes over the tutorial window
     * unless it is shown already. A box it is showing gives way to it (see
     * ConfirmPopup::withdraw), and a pause a script's box held is let go.
     * Shown over a station, it takes over the box held under the station.
     */
    void putMessagePopupOnTop();

    /**
     * The message boxes open as a station opens stay under it, neither drawn
     * nor taking input, until the station closes; one shown again meanwhile
     * is the station's.
     */
    bool _messageBoxUnderStation {false};
    bool _tutorialUnderStation {false};
    bool _datapadUnderStation {false};

    /** Holds the open message boxes under a station opening. */
    void holdPopupsUnderStation();
    /** Gives back the message boxes held under the stations. */
    void releasePopupsUnderStation();
    /** The message box drawn on top and taking the input, if any is shown. */
    ConfirmPopup *topShownPopup() const;

    bool isTutorialWindowValid(int id) const;
    /** The message of a tutorial window's page, for what the player uses; none when the cell is blank or it has no such page. */
    std::optional<int> tutorialMessage(int id, int page) const;
    void commitTutorialWindow();
    /** Opens the tutorial window on its first page; false when it cannot be shown. */
    bool showTutorialPage();
    /** Turns the open tutorial window to its next page; false when none follows. */
    bool showNextTutorialPage();
    void finishTutorialWindow(bool takeAction);

    // END Tutorial windows
    float _partyKilledAutoPauseDelay {0.0f};
    /** Seconds left in which a sighted enemy's autopause is deferred. */
    float _autoPauseDelayWindow {0.0f};
    /** Seconds until the deferred autopause pauses; none is waiting at 0 or less. */
    float _deferredAutoPauseDelay {0.0f};

    /**
     * Pauses for \p reason over live play that is not paused already, or
     * defers a sighted enemy's pause while the delay window is open.
     *
     * @param reason the situation, already allowed by the autopause options
     */
    void autoPause(AutoPauseReason reason);
    /** Counts the deferred autopause down and pauses when it is due, or else counts the delay window down. */
    void updateDeferredAutoPause(float dt);

    bool _enemySighted {false};
    float _enemySightingHold {0.0f};
    bool _mineSighted {false};
    float _mineSightingHold {0.0f};
    /** An enemy, or a mine, came into view while play was paused, and is not yet sighted. */
    bool _enemySightedInPause {false};
    bool _mineSightedInPause {false};

    /** An object around the leader that can hold the target. */
    struct NearestObject {
        RuntimeObjectRef<Object> object;
        bool inCone {false};
        bool hostile {false};
        /** Whether the leader sees it, once asked. */
        std::optional<bool> seen;
        /** The square of its distance from the leader. */
        float distance2 {0.0f};
    };

    /** How the leader's target came to be held this pass, which decides how it is presented. */
    struct TargetPass {
        std::shared_ptr<Object> target;
        bool keep {false};
        bool sighted {false};
        bool repicked {false};
        bool unseenGrace {false};
    };

    /** The objects around the leader that can hold the target, in bearing order. */
    std::vector<NearestObject> _nearestObjects;
    float _targetUnseenTime {0.0f};
    float _deadTargetHold {0.0f};
    float _targetMoveTime {0.0f};
    bool _partyCombatMode {false};
    RuntimeObjectRef<Creature> _partyCombatLeader;
    RuntimeObjectRef<Area> _partyCombatArea;
    bool _keepStealthInDialog {false};
    bool _timingDiscontinuity {false};
    GlobalFade _globalFade;
    GlobalFade::ArrivalTicket _fadeArrival;
    std::weak_ptr<Module> _fadeArrivalModule;
    std::set<std::string> _moduleNames;
    std::set<std::string> _saveNames;
    bool _quitRequested {false};
    /** Closing was asked for over a movie or the credits, and waits for their end. */
    bool _exitQueryPending {false};
    bool _relativeMouseMode {false};
    /** Where the pointer stood when the mouse began turning the camera; set while it turns. */
    std::optional<glm::ivec2> _mouseLookPointer;
    /** Where the system cursor is to be moved, until the driver takes it. */
    std::optional<glm::ivec2> _pointerWarp;
    /**
     * Where the pointer stood when the container screen opened, or before the
     * mouse look the screen ended; it goes back there as the screen closes.
     */
    std::optional<glm::ivec2> _containerPointerReturn;
    bool _showImGui {false};

    static constexpr uint32_t kFirstRuntimeObjectId = 2; // ids 0 and 1 are reserved
    uint32_t _nextObjectId {kFirstRuntimeObjectId};
    uint32_t _factionJoinOrder {0};
    std::map<uint32_t, std::shared_ptr<Object>> _objectById;
    // A numeric runtime ID names at most one incarnation during a runtime
    // session. Saved cursors and developer-specified IDs may move allocation
    // backwards, but cannot revive stale numeric gameplay references.
    std::set<uint32_t> _publishedRuntimeObjectIds;
    std::map<uint32_t, std::weak_ptr<Object>> _objectBySavedId;
    // One authoritative graph object has one canonical saved identity. Roster
    // doubles live in detached graphs and never create cross-graph aliases.
    std::map<const Object *, uint32_t> _savedIdByObject;
    /** The slot of an item read on load that its creature carries rather than wears. */
    static constexpr int kCarriedOnLoad = -1;
    /**
     * An item a creature was read with: worn in a slot, or carried. The
     * creature is the item's owner; the module is told once both are live.
     */
    struct EquippedOnLoad {
        int slot {0};
        std::shared_ptr<Item> item;
        /** The module is told the creature acquired the item first. */
        bool acquired {false};
    };
    struct StagedRuntimeObjectGraph {
        uint32_t initialNextObjectId {kFirstRuntimeObjectId};
        std::map<uint32_t, std::shared_ptr<Object>> objectById;
        std::set<uint32_t> publishedRuntimeObjectIds;
        std::map<uint32_t, std::weak_ptr<Object>> objectBySavedId;
        std::map<const Object *, uint32_t> savedIdByObject;
        std::set<uint32_t> replaceableObjectIds;
        std::set<uint32_t> reservedSavedObjectIdsToRelease;
        std::vector<std::shared_ptr<Object>> obsoleteGraph;
        std::vector<std::shared_ptr<Object>> candidateObjects;
        std::vector<EquippedOnLoad> equippedOnLoad;
    };
    std::optional<StagedRuntimeObjectGraph> _stagedRuntimeObjectGraph;
    /** Equipment read while a module loads, waiting for its place in the load. */
    std::vector<EquippedOnLoad> _equippedOnLoad;
    /** The area whose load is under way, set by the area itself. */
    const Area *_loadingArea {nullptr};
    uint64_t _nextRuntimeIncarnation {1};
    uint32_t _nextPresentationObjectId {
        std::numeric_limits<uint32_t>::max() - 1};
    std::set<uint32_t> _reservedSavedObjectIds;
    std::optional<std::string> _reservedSavedIdentityNamespace;
    std::map<uint32_t, std::string> _reservedSavedObjectIdClaims;
    EffectIdNamespace _effectIds;
    bool _runtimeSessionPlayable {false};
    bool _cheatUsed {false};
    bool _danceDanceMalak {false};
    uint64_t _runtimeSessionGeneration {1};
    uint64_t _savedGraphGeneration {1};
    bool _loadingFromSaveGame {false};
    std::string _lastConversation;
    int _buttonMashCheck {0};
    uint64_t _worldTimeMilliseconds {0};
    /** Never 0: a module without an hour length takes kDefaultMinutesPerHour. */
    uint8_t _minutesPerHour {kDefaultMinutesPerHour};
    double _worldTimeFraction {0.0};
    bool _timeStopped {false};
    std::vector<RuntimeObjectRef<Object>> _timeStopExclusions;
    uint64_t _timeStopMilliseconds {0};
    double _timeStopFraction {0.0};
    double _playedTimeFraction {0.0};
    /** Played time since the last save, load or new game, which decides when an autosave is due. */
    double _secondsSinceSave {0.0};

    // Conversations' first lines

    /** See passDialogGate: open from the player's arrival until a load starts to leave the module. */
    bool _dialogGateOpen {false};
    /** See passDialogGate: the wait has passed since the gate opened. */
    bool _dialogGatePassed {false};
    /** The time the wait has counted since the gate opened, in seconds at the game's speed. */
    float _dialogGateWait {0.0f};

    /** No conversation speaks until the gate opens again: on arrival, or as a save is written or a load given up. */
    void closeDialogGate();
    /** Conversations may speak once the wait has passed from now. */
    void openDialogGate();
    /** Counts the world's \p dt toward the wait unless time is stopped or a movie plays. */
    void advanceDialogGate(float dt);
    /**
     * The number a TSL save's description carries: the slot of the last save
     * made from the save screen, kept by later saves of any kind; none once a
     * game is loaded or a new game is started.
     */
    uint32_t _saveNumber {0};

    std::optional<SaveRequest> _pendingSave;
    bool _scriptAutoSavePending {false};
    /**
     * The bytes a save is expected to take, set as each module loads: the
     * game in progress's records, or 3,750,000 with none; with records,
     * 2,500,000 more for a module not loaded from saved state, and a ninth
     * more over the whole. 0 before any module loads.
     */
    uint64_t _estimatedSaveSize {0};
    std::optional<SaveResult> _lastSaveResult;
    /**
     * What a failed autosave tells the player, until the player has closed its
     * message, a later autosave is made or the session ends; empty with none.
     */
    std::string _autoSaveFailure;
    /**
     * The state the session was left on by its last save, whose saved modules
     * have all been parsed; none before the first.
     */
    std::shared_ptr<const resource::SaveWorkingState> _parsedWorkingState;
    uint64_t _nextSaveRequestId {1};
    bool _saveInProgress {false};
    bool _transitionInProgress {false};
    /** The frames of a load, or of a save, draw the loading picture alone. */
    bool _loadPictureUp {false};

    LoadFramePump _loadFramePump;
    /** When the last frame of a load had been presented. */
    std::chrono::steady_clock::time_point _lastLoadFrame;
    std::chrono::steady_clock::time_point _lastLoadYield;
    /** When render last began to draw. */
    std::chrono::steady_clock::time_point _renderBegun;
    /**
     * The frames presented since the load began, the ones it presents itself
     * and the main loop's between its steps, and the longest time from the
     * end of one to the drawing of the next. Those that waited for the
     * destination came before it began.
     */
    int _loadFrames {0};
    std::chrono::steady_clock::duration _longestLoadGap {};
    /** Counts a frame of the load, presented just now and begun at \p begun. */
    void countLoadFrame(std::chrono::steady_clock::time_point begun);
    /** Draws the loading screen, if it loaded. */
    void renderLoadingPicture();
    /** Shows a loading frame now, whether or not one is due. */
    void presentLoadFrame();
    bool _atStableSavePoint {false};
    SaveOrchestrationSeams _saveSeams;
    graphics::Texture *_lastRenderedSceneOutput {nullptr};
    /** The finished frame, copied to be drawn again at the chosen gamma. */
    std::shared_ptr<graphics::Texture> _gammaFrame;

    // Services

    RuntimeObjectRef<Object> _lastTarget;
    Party _party;
    Combat _combat;
    SwoopRace _swoopRace;
    Turret _turret;

    // The running swoop race. The session is the simulation; _minigameHost
    // runs its scripts and passes the presentation calls on to _swoopRace.
    std::unique_ptr<IMinigameHost> _minigameHost;
    std::unique_ptr<MinigameSession> _minigameSession;
    std::vector<std::shared_ptr<Object>> _minigameObjects;
    MinigameInput _minigameInput;
    Journal _journal;
    /** All, the first filter, until another is chosen. */
    InventoryFilter _inventoryFilter {};
    MessageLog _messageLog;
    FloatingText _floatingText;
    GamepadRumble _rumble;
    bool fadeHoldsRumble() const;
    /** Skills, the first view, until another is chosen. */
    AbilitiesView _abilitiesView {};
    StatusSummaryAccumulator _statusSummary;

    std::unique_ptr<script::IRoutines> _routines;
    std::unique_ptr<ScriptRunner> _scriptRunner;

    // END Services

    // GUI

    std::unique_ptr<MainMenu> _mainMenu;
    std::unique_ptr<OptionsMenu> _mainMenuOptions;
    std::unique_ptr<CharacterGeneration> _charGen;
    std::unique_ptr<HUD> _hud;
    bool _captureHUDPresentation {false};
    std::unique_ptr<InGameMenu> _inGame;
    std::unique_ptr<DialogGUI> _dialog;
    std::unique_ptr<ComputerGUI> _computer;
    std::unique_ptr<ConfirmPopup> _confirmPopup;
    /** TSL's datapad box, drawn over the message boxes. */
    std::unique_ptr<ConfirmPopup> _datapadBox;
    /** The tutorial window's own message box, drawn over the other message box when it opened after it. */
    std::unique_ptr<ConfirmPopup> _tutorialPopup;
    std::unique_ptr<ConfirmPopup> _deathMessage;
    std::unique_ptr<DeathDisplay> _deathDisplay;
    /** The closing credits, while they are up. */
    std::unique_ptr<CreditsGUI> _credits;
    /** The input class the credits found, which has the keys again once they end. */
    InputClass _creditsInputClass {InputClass::Play};
    TemporaryDeathRecovery _temporaryDeathRecovery;
    bool _gameOver {false};
    bool _endGamePending {false};
    /**
     * While an end is pending and this delay is positive, the death GUI stays
     * up when the end asked for it. The first title counts the delay down in
     * world time; the sequel waits for a gameover panel button.
     */
    float _endGameDelay {0.0f};
    bool _showEndGameGui {true};
    uint32_t _lastPartyMemberTempKilled {script::kObjectInvalid};
    /**
     * How fast the world, its presentation and the fade run: a quarter while
     * the second title's gameover panel is up, else full speed. The first
     * title's death sequence keeps full speed.
     */
    float _deathTimeScale {1.0f};
    std::unique_ptr<ContainerGUI> _container;
    std::unique_ptr<StoreGUI> _storeGUI;
    /** The screen the store was opened over. */
    Screen _storeUnderneath {Screen::InGame};
    std::unique_ptr<PartySelection> _partySelect;
    std::unique_ptr<SaveLoad> _saveLoad;
    std::unique_ptr<GalaxyMap> _galaxyMap;
    bool _runningReturnScript {false};
    std::unique_ptr<UpgradeSelectionGUI> _upgradeSelection;
    std::unique_ptr<LabStationPanel> _labStation;
    /** The screen each open crafting station was opened over, by the station's screen. */
    std::map<Screen, Screen> _stationReturnScreens;
    std::unique_ptr<PazaakWagerGUI> _pazaakWager;
    std::unique_ptr<PazaakSetupGUI> _pazaakSetup;
    std::unique_ptr<PazaakBoardGUI> _pazaakBoard;

    std::unique_ptr<PazaakSession> _pazaakSession;
    std::optional<PazaakCompletedResult> _lastPazaakResult;
    Screen _pazaakOriginScreen {Screen::None};
    bool _pazaakGUIsReady {false};
    bool _pazaakDevelopmentLaunch {false};
    bool _pazaakSelectionPersisted {false};
    bool _pazaakSettlementApplied {false};
    // Pazaak's boxes waiting their turn, and whether one is up or waits
    // behind a box that put it aside (queuePazaakBox). A box is shown by a
    // function given the call to make as it closes, which returns false when
    // the box cannot be shown.
    std::deque<std::function<bool(std::function<void()>)>> _pazaakBoxes;
    bool _pazaakBoxShown {false};
    // While the board opens, its boxes wait.
    bool _pazaakBoxesHeld {false};
    // What the pazaak tutorial has shown this match.
    struct PazaakTutorialProgress {
        bool sideDeck {false};
        bool start {false};
        bool firstDraw {false};
        bool opponentTurn {false};
        // Twenty's help, once a set.
        bool twenty {false};
        // Whether it was the player's turn at the board's last refresh.
        bool playerTurn {false};
    };
    PazaakTutorialProgress _pazaakTutorial;
    // Where a group's box sits: beside the board control named, or
    // mid-screen.
    struct PazaakHelpPlace {
        PopupPlacement placement {PopupPlacement::MidScreen};
        std::string control;
    };
    // A run of tutorial pages, in groups: Continue turns to the next page,
    // Back from a group's second page on turns back, and the last page's
    // Continue goes on to the next group, or ends the run.
    struct PazaakHelp {
        std::vector<std::vector<int>> groups;
        // Each group's place, mid-screen for a group past the list's end.
        std::vector<PazaakHelpPlace> places;
        size_t group {0};
        // Offered on the run's first page instead of nothing, with its label.
        int cancelStrRef {-1};
        std::function<void()> onCancel;
        std::function<void()> onDone;
    };
    bool _pazaakShowcaseHands {false};
    float _pazaakOpponentEventElapsed {0.0f};
    // A paced step was due at the last board frame.
    bool _pazaakStepWasDue {false};

    // Narrow injectable seams used by focused lifecycle tests.
    PazaakSession::HandSelector _pazaakPlayerHandSelector;
    PazaakSession::HandSelector _pazaakOpponentHandSelector;
    PazaakSession::MainDeckFactory _pazaakMainDeckFactory;
    PazaakSession::FirstParticipantSelector _pazaakFirstParticipantSelector;
    bool _pazaakPaceAutomaticDraws {true};
    std::function<bool()> _pazaakGuiLoadOverride;
    std::function<void(const std::string &, uint32_t)> _pazaakContinuationOverride;
    RuntimeObjectRef<Object> _pazaakDevelopmentSelectedObjectOverride;
    std::optional<pazaak::SideDeck> _pazaakOpponentDeckOverride;

    std::unique_ptr<Map> _map;
    std::unique_ptr<LoadingScreen> _loadScreen;

    Conversation *_conversation {nullptr}; /**< pointer to either DialogGUI or ComputerGUI  */
    ConversationAutoSkip _conversationAutoSkip;

    // END GUI

    // Modules

    std::string _nextModule;
    std::string _nextEntry;
    std::shared_ptr<Module> _module;
    std::map<std::string, std::shared_ptr<Module>> _loadedModules;

    // END Modules

    // Audio

    std::string _musicResRef;
    std::shared_ptr<audio::AudioSource> _music;
    /** How long until menu music that could not play is tried again, in seconds. */
    float _musicRetrySeconds {0.0f};
    AreaMusicPlayer _areaMusic;
    /**
     * The music loading screens play. It is set by a new game, a save load
     * and the module picker, and kept from one load, and one session, to the
     * next.
     */
    std::string _loadMusicResRef;
    /** The loading-screen music that is playing, or paused under a movie. */
    std::shared_ptr<audio::AudioSource> _loadMusic;
    /** The sound of the last line barked, while it plays; every bark plays here. */
    std::shared_ptr<audio::AudioSource> _barkVoice;

    /**
     * Plays a barked line's sound in place of the one before, at \p position
     * or where the listener is; returns it, or none when it could not be played.
     */
    std::shared_ptr<audio::AudioSource> startBarkVoice(const std::string &sound, std::optional<glm::vec3> position);

    // END Audio

    // Global variables

    std::map<std::string, std::string, GVCompare> _globalStrings;
    std::map<std::string, bool, GVCompare> _globalBooleans;
    std::map<std::string, int, GVCompare> _globalNumbers;
    std::map<std::string, std::shared_ptr<Location>, GVCompare> _globalLocations;
    std::map<int, std::string> _customTokens;
    SaveResourceShadows _saveResourceShadows;

    // END Global variables

    /**
     * Resolve the tokens and notes of a talk-table string for the subject, if
     * any. The hiding state is shared by nested parses of interface text.
     */
    std::string parseTokens(const std::string &text, const std::map<int, std::string> &customTokens,
                            std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                            bool &hidden) const;
    /** The value of one token, by its name: a custom token or a row of stringtokens.2da. */
    std::string getTokenValue(const std::string &name, const std::map<int, std::string> &customTokens,
                              std::optional<std::reference_wrapper<const Creature>> subject, bool hideActions,
                              bool &hidden) const;

    /** TSL: runs the level-up dialog script the first time only. */
    void runLevelUpDialogOnce();
    /** Opens the controlled creature's level-up screen, whether or not a level is waiting (see openLevelUp). */
    bool openLevelUpScreen(bool forced);
    /** Return to \p underneath; a conversation that ended under the closing screen, or went with the session, is gone. */
    void returnToScreen(Screen underneath);

    /**
     * TSL: the main menu's character as the game in progress leaves it. The
     * Sith Lord is the one the story has reached. The leader's looks are taken
     * when the leader is the player's own character, or while the
     * completed-game mark is above 2; otherwise the remembered looks stay.
     */
    MenuPresentation sessionMenuPresentation() const;

    void advanceWorldTime(double dt);
    void advanceTimeStopClock(double dt);
    void advancePlayedTime(float dt);
    /** The modules whose saved state entering \p destination discards. */
    std::set<std::string> modulesDiscardedOnEntering(const std::string &destination);
    /**
     * The working state as the current module is left for \p destination: the
     * module stored when saves include it, the bound roster records
     * refreshed, and the destination's delete group discarded.
     */
    std::shared_ptr<const resource::SaveWorkingState>
    prepareCurrentModuleWorkingState(const std::string &destination);
    /** Whether entering \p module writes the autosave first. */
    bool autosavesOnEntering(const std::string &module);
    /**
     * Writes the autosave taken on the way into a module, from the working
     * state the game is leaving and before the destination exists.
     */
    void writeEntryAutosave(
        const PreparedDestinationModule &destination,
        const std::string &entry,
        std::shared_ptr<const resource::SaveWorkingState> workingState);
    void processPendingSave();
    /**
     * Puts right the saves the game was ended in the middle of writing, once,
     * as the game starts and before saves are listed, and logs what was done.
     */
    void recoverInterruptedSaves();
    /** Shows a message box when the last save, a quick save, failed or found no room. */
    void tellQuickSaveFailure();
    /** Keeps what a failed autosave tells the player until tellAutoSaveFailure() can show it. */
    void keepAutoSaveFailure(SaveResult result);
    /** Shows a kept autosave failure in a message box, once play has the screen to itself. */
    void tellAutoSaveFailure();
    /**
     * Carry out a save request at a stable point, from the committed working
     * state given, and record its result.
     */
    void runSave(const SaveRequest &request, std::shared_ptr<const resource::SaveWorkingState> committed);
    /** Whether there is room to write a save. */
    bool hasRoomForSave() const;
    /** Shows the module's load screen, with its next hint, while a save is written. */
    void showSaveLoadingScreen();
    /** Takes the save's load screen away. */
    void closeSaveLoadingScreen();
    /**
     * After a save is written: the area fades in from black, unless a
     * conversation or another fade has the fade, conversations may speak again
     * a second later, and the area's sounds start again. Before the party has
     * arrived all three are left to its arrival.
     *
     * @param menuUp an in-game menu is up once the save is done: there is no
     *        fade
     */
    void resumeAfterSave(bool menuUp);
    /** Asks for the autosave a script asked for, once a save can be made, unless it is dropped. */
    void updateScriptAutoSave();
    void finalizeSaveRequest(const SaveRequest &request, SaveResult result);
    /**
     * Carry out a save request from \p committed: a save of a module left out
     * of saved games stores no state for it.
     */
    SaveResult executeSave(const SaveRequest &request, std::shared_ptr<const resource::SaveWorkingState> committed);
    /**
     * Serializes and publishes a save over \p workingState. A template-world
     * save stores no state for the module it names; the session adopts the
     * save published unless it was written on the way into a module.
     */
    SaveResult publishSave(
        const SaveRequest &request,
        std::shared_ptr<const resource::SaveWorkingState> workingState,
        std::optional<TemplateWorldSave> templateWorld);
    SaveMetadataInput buildSaveMetadata(const SaveRequest &request) const;
    resource::SaveSlotDescriptor saveTarget(const SaveRequest &request) const;
    std::map<std::string, ByteBuffer> currentLooseSavePassthrough() const;
    std::optional<ByteBuffer> captureSaveScreenshot();

    uint32_t savedObjectId(const resource::Gff &gff) const;
    void retireSavedObjectGraph();
    void registerSavedModuleReferenceTarget(
        const std::shared_ptr<Module> &module,
        const SerializedIdentityContext &identityContext);
    void registerObject(
        const std::shared_ptr<Object> &object,
        bool allowReserved);
    void beginRuntimeObjectGraphReplacement(
        const std::vector<std::shared_ptr<Object>> &obsoleteObjects);
    /** Publishes the staged graph; returns the equipment its creatures were read wearing. */
    std::vector<EquippedOnLoad> commitRuntimeObjectGraphReplacement(
        const std::vector<std::shared_ptr<Object>> &obsoleteObjects);
    /**
     * The items creatures were read with are live. Each wearer's pools
     * follow what it wears, and each item tells the module, in the order
     * read. While a module loads, the telling waits for its place in the load.
     */
    void releaseEquippedOnLoad(const std::vector<EquippedOnLoad> &equipped);
    /** The live creature wearing equipment read on load, if any. */
    std::shared_ptr<Creature> equippedOnLoadWearer(const EquippedOnLoad &equipped) const;
    /**
     * Tells the module of an item read on load: that its creature acquired
     * it, when it did, and that it put it on, when it wears it.
     */
    void signalReadOnLoad(Creature &wearer, const EquippedOnLoad &read);
    /**
     * The arriving party's members other than the creature under control, and
     * its puppets, tell the module of everything they wear, after what they
     * were read acquiring.
     */
    void signalPartyEquipment();
    /** The equipment read during a load that no announcement has told yet tells the module. */
    void signalKeptEquippedOnLoad();
    void abortRuntimeObjectGraphReplacement();
    void unregisterRuntimeObject(const std::shared_ptr<Object> &object);
    bool isRuntimeObjectAttachable(const Object &object) const;
    std::vector<std::shared_ptr<Object>> collectRuntimeObjectGraph(
        const std::vector<std::shared_ptr<Object>> &roots) const;
    void discardStagedRuntimeObjects(
        const std::vector<std::shared_ptr<Object>> &objects);
    void retireActiveAreaRuntime();

    template <class T, class... Args>
    inline std::shared_ptr<T> newObjectAtId(
        uint32_t id,
        bool allowReserved,
        Args &&...args) {
        auto object = std::make_shared<T>(id, std::forward<Args>(args)...);
        registerObject(object, allowReserved);
        return object;
    }

    template <class T, class... Args>
    inline std::shared_ptr<T> newObjectFromGff(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext,
        Args &&...args) {
        return newObjectFromRecord<T>(
            gff, identityContext,
            [&gff, &identityContext](T &object) { object.deserialize(gff, identityContext); },
            std::forward<Args>(args)...);
    }
    /**
     * An object made from a record: \p read reads the record into it once
     * the record's saved identity is registered.
     */
    template <class T, class Read, class... Args>
    inline std::shared_ptr<T> newObjectFromRecord(
        const resource::Gff &gff,
        const SerializedIdentityContext &identityContext,
        Read &&read,
        Args &&...args) {
        std::vector<std::shared_ptr<Object>> noObsolete;
        std::shared_ptr<T> object;
        replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                object = newObject<T>(std::forward<Args>(args)...);
                if (identityContext.hasAuthoritativeObjectIds()) {
                    registerSavedObjectIdentity(
                        savedObjectId(gff), object, identityContext);
                }
                read(*object);
            },
            []() noexcept {});
        return object;
    }
    /**
     * What a resident party creature still had queued when it left the
     * source module, in save-facing form, to be published in the destination.
     */
    struct PartyTransitionState {
        RuntimeObjectRef<Creature> creature;
        SavedActionQueue actions;
        std::vector<bool> actionReferencesBound;
    };
    /**
     * A companion, or in TSL a puppet, following the party out of the source
     * module, with its roster record as it left.
     */
    struct TravellingCompanion {
        RosterIdentity identity;
        RuntimeObjectRef<Creature> creature;
        ByteBuffer record;
    };

    void clearDepartingActions();
    std::vector<PartyTransitionState> captureResidentPartyActions();
    /** End the source module's session: minigames, the conversation and the module's runtime. */
    void endSourceSession(const std::string &destination);
    /** Create the destination module and make it the current one. */
    void publishDestinationModule(const std::string &name, const resource::Gff &ifo, bool restoringSavedWorld);
    /** The lasting visuals of the party that crossed show again where it now stands, with no impact. */
    void presentPartyVisualsAgain(const std::vector<PartyTransitionState> &states);
    void restorePartyTransitionState(std::vector<PartyTransitionState> &states);
    std::vector<TravellingCompanion> captureTravellingCompanions();
    /**
     * Each travelling companion's record replaces its roster record and its
     * creature is destroyed, so that it is made again from the record.
     */
    void retireTravellingCompanions(std::vector<TravellingCompanion> &companions);
    /** Persist an encoded roster record as AVAILNPC/AVAILPUP. */
    void saveRosterRecord(
        const RosterIdentity &identity,
        ByteBuffer record);

    void loadDefaultParty();
    bool loadParty();
    /** Entering a module lets go of the left button and the alternate actions key. */
    void releaseInputOnModuleEntry();

    /**
     * A scheduled transition taken up: the one request that may leave the
     * module it was asked in and publish its destination. It holds the
     * world's clocks from the frame it is taken up to the frame it ends,
     * however it ends.
     */
    struct TransitionRequest {
        /** The scheduling it answers; a later one supersedes it. */
        uint64_t asked {0};
        /**
         * The session and the module it was asked in. The game owns the
         * module: leaving it frees it, though the load it answers goes on.
         */
        uint64_t session {0};
        std::weak_ptr<Module> source;
        std::string module;
        std::string entry;
        std::unique_ptr<resource::IModulePreparation> preparation;
        /** A frame has shown the loading picture while it waited. */
        bool pictureShown {false};
        /** Where a turret module entered by it returns to. */
        std::string originModule;
        glm::vec3 originPosition {0.0f};
        float originFacing {0.0f};
        bool haveOrigin {false};
        bool wasLifecycleActive {false};
    };
    std::unique_ptr<TransitionRequest> _transition;
    uint64_t _transitionsAsked {0};
    /**
     * Takes up the scheduled transition and starts preparing its destination.
     * @return whether the frame is given to waiting for it
     */
    bool beginTransition();
    /**
     * Asks the transition taken up for its destination and starts loading it
     * once it is there, if the request is still the one the game stands by.
     * @return whether the frame is given to waiting for it or to loading it
     */
    bool continueTransition();
    /**
     * Whether \p module is the current module, or neither is any. A module
     * since let go is neither.
     */
    bool isCurrentModule(const std::weak_ptr<Module> &module) const;
    /**
     * Takes back the scheduling of a transition and empties the list of the
     * movies it was scheduled with. Movies already queued play on, and a
     * transition taken up is not touched.
     */
    void dropScheduledTransition();
    /** Ends the transition taken up and starts the world's clocks afresh. */
    void endTransition();
    /** Ends a load between two of its steps whose frame could not be drawn. */
    void failLoadBetweenSteps(const std::string &what);
    /**
     * Steps the load a scheduled transition began, in the frames the main
     * loop gives it.
     * @return whether the frame is given to it
     */
    bool continueLoad();
    void enterScheduledMinigame(const TransitionRequest &request);
    /**
     * Sets the sound mode for the current state: all paused while a save's
     * own load screen is up, outside a transition; on a loading screen,
     * music, stingers and GUI sounds play only with loading music; a menu
     * over the module keeps those three groups; the player's pause also keeps
     * area-wide ambients. A sound started under a mode is paused as the mode
     * pauses it.
     */
    void applySoundMode();
    /** Every sound the mode paused plays again, and the mode is back to playing. */
    void liftSoundMode();
    /**
     * A loading screen is shown: menu music stops, and unless a transition's
     * movies are listed, the loading-screen music plays, carrying on if it
     * already does.
     */
    void startLoadMusic();
    /**
     * Gives up the loading-screen music to the background music when both
     * are the track \p resRef.
     *
     * @return the loading-screen music, no longer looping, or none
     */
    std::shared_ptr<audio::AudioSource> takeLoadMusic(const std::string &resRef);
    /**
     * Holds everything but the sound for \p waitMilliseconds of real time,
     * while the menu music fades over \p fadeMilliseconds; then stops it and
     * forgets the track.
     */
    void waitOutMenuMusic(float fadeMilliseconds, float waitMilliseconds);
    void toggleInGameCameraType();
    void enterFreeLook();
    /**
     * Free look ends by one of its own ways out: as endFreeLook, and the HUD
     * is drawn again.
     */
    void exitFreeLook();
    /** Play has the keys: in the world, or under a conversation that leaves them to it. */
    bool playHasKeys() const;
    /** Play has the keys, and the status summary, which takes every key, is not over it. */
    bool playTakesKeys() const;
    /** The input class play's keys go to in the current area: its minigame's, if it has one. */
    InputClass areaInputClass() const;
    /** The input class a screen or conversation closing gives the keys to: a running minigame's, else play's. */
    InputClass returningInputClass() const;
    bool handleFreeLookKey(const input::KeyEvent &event);
    /**
     * The menu key and the menu page keys, in play and over the in-game menu:
     * they open, change or close the menu. Over the menu the previous and next
     * page keys step through its pages.
     * @return whether the key was taken
     */
    bool handleMenuKey(const input::KeyEvent &event);
    /** The in-game menu page whose key \p key is, if any: TSL's fifth page is party selection. */
    std::optional<InGameMenuTab> menuPageOfKey(input::KeyCode key) const;
    /** Whether \p key opens a page of the in-game menu or steps through them. */
    bool isMenuPageKey(input::KeyCode key) const;
    void updateFreeLookExits();

    // Stop the active turret lifecycle session and return to the stored origin
    // module (restoring the leader's position/facing).
    void finishTurretLifecycle();

    // Give up on a scheduled turret session and go back where it started.
    void abandonPendingTurret(const std::string &reason);

    // Send the party back to a lifecycle session's origin, restoring the
    // leader's recorded position and facing.
    void returnToLifecycleOrigin(const std::string &module,
                                 bool haveOrigin,
                                 const glm::vec3 &position,
                                 float facing);

    /** Show or hide active party creatures while a minigame represents the player. */
    void setPartyVisible(bool visible);

    /**
     * One step of the running swoop race: the session, then the minigame
     * objects' own actions (DelayCommand), then the view.
     */
    void tickSwoopRace(float dt);

    /**
     * A controller's buttons, its triggers and its left stick press keys, which
     * the game takes as it takes the keyboard's (see gamepadKeyAs).
     */
    bool handleGamepad(const input::Event &event);
    /** The key that a controller's key presses, as things stand; none when it presses none. */
    std::optional<input::KeyCode> gamepadKeyAs(input::KeyCode key) const;
    /** The name of the controller's button for an input event, or for a two-key one's alternate key; none without a controller in use or a button for it. */
    std::optional<std::string> controllerButtonName(int inputEvent, bool alternate) const;
    /** The name of the button that the texts give \p number; none without a controller whose buttons are named. */
    std::optional<std::string> textButtonName(int number) const;
    /** Writes the tooltips again, as the keys they name have changed. */
    void loadTooltips();
    /** Has the screens loaded from now on take a controller's layouts, or their own, where its buttons work all the same. */
    void useControllerLayouts(bool use);
    /**
     * Changes the layouts to those the screens now take, once they can be
     * loaded again and a second after the last change, so that a mouse and a
     * controller that move at once do not change them over and over.
     *
     * @return whether what is on the screen was loaded again
     */
    bool updateControllerLayouts();
    /** Play, or the title screen, is up with nothing over it that loading the screens again would lose. */
    bool canReloadScreens() const;
    /** Loads the screens again, in the layouts they now take; whether the one that is up was. */
    bool reloadScreens();
    /** Whether play or a minigame takes a controller's buttons as they are, with no menu or box over it. */
    bool playTakesButtons() const;
    /** Whether \p key, one that a controller's key presses, repeats while it is held. */
    bool gamepadKeyRepeats(input::KeyCode key) const;
    /** An arrow that a controller holds in a menu repeats, as a keyboard's does, and so does the right stick. */
    void updateGamepadRepeat(float time);
    /** Whether \p key toggles free look: its key or the controller's button for it, while the keymap has the event. */
    bool isFreeLookKey(input::KeyCode key) const;
    bool handleKeyDown(const input::KeyEvent &event);
    bool handleMouseMotion(const input::MouseMotionEvent &event);
    bool handleMouseButtonDown(const input::MouseButtonEvent &event);
    bool handleMouseButtonUp(const input::MouseButtonEvent &event);
    bool dropsLeftClick() const;
    bool handleDeveloperKeyDown(const input::KeyEvent &event);
    /** The minus and equals keys slow and speed up the game in developer mode. */
    bool handleGameSpeedKey(const input::KeyEvent &event);

    void onModuleSelected(const std::string &name);
    void renderHUD();

    GameGUI *getScreenGUI() const;
    /** The GUI \p screen shows; none for a screen without one. */
    GameGUI *guiForScreen(Screen screen) const;
    CameraType getConversationCamera(int &cameraId) const;
    void takeConversationCamera();

    // Updates

    /**
     * Add a movie whose file is found to the list, by its name in lower case,
     * unless it is there.
     * @return whether the movie's file is found
     */
    bool listMovie(const std::string &name, std::vector<std::string> &list);
    /**
     * Start a movie; \p streamingMusic lets area music set to play through
     * movies play on, and \p skippable lets Escape or a click end it.
     */
    bool startVideo(const std::string &name, bool streamingMusic, bool skippable);
    /** Record a movie as seen, which opens it in the main menu's movie list when the movie table names it. */
    void markMovieShown(const std::string &name);
    /** Start the next queued movie that can play; whether one started. */
    bool playNextMovie();
    /**
     * Unless a movie is playing, play the queued movies. During KotOR's evil
     * ending its music starts over first, even when none of them can start.
     */
    void playQueuedMovies();
    /** Run the movie playing for \p frameTime seconds of real time, and start the next once it ends. */
    void updateMovie(float frameTime);
    /** Take an event while a movie plays: Escape, not held, or a click ends a movie that may be skipped. */
    bool handleMovieInput(const input::Event &event);
    /** KotOR's evil ending music starts over. */
    void playEndingMusic();
    /**
     * Hands the sound to the area on arrival: the area's music and ambient
     * loop play as the player last had them, and the loading-screen music
     * ends, unless TSL's background music carries it on.
     * A swoop race with music of its own plays it over the area's.
     */
    void handAudioToArea();
    void updateMusic(float frameTime);
    void updatePassiveSelection(float dt);
    void releaseTargetOnMove(float dt);
    void selectPassTarget(TargetPass &pass, const Creature &leader, const Area &area, float dt);
    bool holdsDeadTarget(const std::shared_ptr<Object> &target, float dt);
    void takeSightedTarget(TargetPass &pass, bool hostileCreature, bool hostileTrigger,
                           const Creature &leader, const Area &area, float dt);
    bool isTargetLost(TargetPass &pass, const Creature &leader, const Area &area, float dt);
    std::shared_ptr<Object> pickTarget(const std::vector<size_t> &cone, bool hostileCreature,
                                       const Creature &leader, const Area &area);
    void presentPassTarget(const TargetPass &pass);
    std::vector<size_t> collectNearestObjects(const Creature &leader, const Area &area);
    bool isNearestObjectSeen(NearestObject &entry, const Creature &leader, const Area &area);
    bool isDownForSelection(const Creature &creature) const;
    /** An animated camera goes by \p worldDt, the world's time, and any other by the frame's \p dt. */
    void updateCamera(float dt, float worldDt);
    /** Places the listener of positional sounds by the camera in use. */
    void updateListener();
    /**
     * Renders the environment and ambient scale of the room the leader stands
     * in, or of the room under the camera once a conversation's camera has
     * taken the view (see conversationHasTakenView). Outside every room both
     * stay as they were.
     */
    void updateEnvironment(const glm::vec3 &cameraPosition);
    /**
     * When the mouse begins turning the camera, remember where the pointer
     * stands; when it stops, put the pointer and the system cursor back there
     * and move the mouse there once, unless the container screen took that
     * spot as it opened.
     */
    void updateMouseLookPointer();
    /**
     * Models go by \p worldDt, the world's time, or stand still for none; the
     * rest of the scene goes by \p dt. In a frame of a time stop only the
     * models of \p movingInTimeStop go on.
     */
    void updateSceneGraph(float dt, std::optional<float> worldDt,
                          const std::optional<std::vector<RuntimeObjectRef<Object>>> &movingInTimeStop);
    void updateImGui(float dt);

    // END Updates

    // Rendering

    void renderScene();
    void setGUIProjection();
    void renderGUI();
    /** Apply the brightness's gamma to the finished frame; nothing at an exponent of 1. */
    void renderGamma();
    /** Handle an event with the mouse buttons as the player has them; true when it was taken. */
    bool handleInput(const input::Event &event);
    void renderGlobalFade();
    void settleFadeArrival();
    void renderDeveloperOverlay();
    void renderDeveloperBanner();
    void renderDeveloperTriggerOverlay(const glm::mat4 &projection, const glm::mat4 &view);
    void renderDeveloperActorLabels(const glm::mat4 &projection, const glm::mat4 &view);
    void renderDeveloperWatchedValues();
    void renderDeveloperText(const std::string &text, const glm::vec3 &position, const glm::vec3 &color, graphics::TextGravity gravity = graphics::TextGravity::LeftTop);
    void renderDeveloperPanel(const std::vector<std::string> &lines, glm::vec2 position, glm::vec3 color);
    void renderDeveloperRect(glm::vec2 position, glm::vec2 size, glm::vec4 color);

    // END Rendering

    // GUI

    void loadInGameMenus();
    bool loadPazaakGUIs();
    bool startPazaakFlow(
        PazaakSessionParams params,
        bool developmentLaunch);
    bool startDevelopmentPazaak(std::string opponentName, int maximumWager = 0);
    void finishPazaak(PazaakCompletedResult result);
    void queuePazaakBox(std::function<bool(std::function<void()>)> box);
    /** A box another box put aside goes first in the queue, to show again once nothing is over it. */
    void requeuePazaakBox(std::function<bool(std::function<void()>)> box);
    void showNextPazaakBox();
    /**
     * Queues a run of tutorial pages, the groups in turn, when the tutorial
     * is on; each group's box sits at its place in \p places, mid-screen past
     * its end.
     */
    void queuePazaakHelp(std::vector<std::vector<int>> groups, std::vector<PazaakHelpPlace> places = {});
    /** A pazaak match takes the keys, and the tutorial introduces the side deck once a match, as it first opens. */
    void beginPazaakInput();
    /**
     * Shows page \p page of the run's current group, without the box's open
     * sound when \p turned, a page of the same group turned to; false when
     * the box cannot be shown.
     */
    bool showPazaakHelpPage(const std::shared_ptr<PazaakHelp> &help, size_t page, bool turned = false);
    /** Shows a set's or the match's result; false when it cannot be shown or its set has passed. */
    bool showPazaakResultBox(int strRef, std::function<void()> closed);
    /** A result box closed: the tutorial's help for the next set or the match's end, then either. */
    void followPazaakResult(std::function<void()> closed);
    void releasePazaakFlow(bool restoreOrigin);
    Screen safePazaakOriginScreen() const;

    void changeScreen(Screen screen);

    /**
     * Shows the loading picture of the module named \p moduleName, which the
     * frames of the load then draw whatever the screen is. The screen and its
     * sounds are left as they are.
     */
    void showLoadingPicture(const std::string &moduleName);
    /** Readies the loading picture of the module named \p moduleName without showing a frame. */
    void readyLoadingPicture(const std::string &moduleName);
    /**
     * Runs \p block behind the loading screen, showing the loading picture of
     * the module named \p moduleName unless it is up already. With \p music
     * the loading music replaces the menu music while it shows; without, the
     * music is left as it is.
     */
    void withLoadingScreen(const std::string &moduleName, bool music, const std::function<void()> &block);
    /** Puts the loading screen up, as withLoadingScreen does before its block. */
    void beginLoadingScreen(const std::string &moduleName, bool music);
    /** Ends what the loading screen began, as withLoadingScreen does after its block. */
    void endLoadingScreen();
    /** Takes the loading screen's hint and picture away, as a load's or a save's screen closes. */
    void clearLoadingScreen();
    /**
     * Sets the load bar at a step of loading the module named \p moduleName.
     * Short of KotOR's 80 or TSL's 95, a hint shown changes once ten seconds
     * have passed since the picture came up or the hint last changed: the
     * next story hint, in TSL of the module being left if there is one.
     */
    void showLoadProgress(const std::string &moduleName, int progress);

    template <class T>
    std::unique_ptr<T> tryLoadGUI() {
        auto gui = std::make_unique<T>(*this, _services);
        try {
            gui->init();
            return gui;
        } catch (const std::exception &e) {
            error(str(boost::format("Error loading GUI: %s") % std::string(e.what())));
            return nullptr;
        }
    }

    /**
     * Gives the screen to a panel a script opens, loading the panel on first
     * use; prepare readies it first. The screen stays as it is when the panel
     * won't load.
     * @return whether the panel took the screen
     */
    template <class T, class Prepare>
    bool openPanelScreen(std::unique_ptr<T> &panel, Screen screen, Prepare prepare) {
        if (!panel) {
            panel = tryLoadGUI<T>();
        }
        if (!panel) {
            // A panel that will not load must not take the screen away from
            // whatever is on it.
            return false;
        }
        stopMovement();
        setRelativeMouseMode(false);
        setCursorType(resource::CursorType::Default);
        prepare(*panel);
        changeScreen(screen);
        return true;
    }

    /**
     * Opens a crafting station's panel as \p screen over whatever is shown,
     * remembering that screen for its close, unless the station is open. The
     * station takes the menus' input class.
     */
    template <class T, class Prepare>
    void openStationScreen(std::unique_ptr<T> &panel, Screen screen, Prepare prepare) {
        // The loader would replace a station opened under it with play.
        if (_stationReturnScreens.count(screen) > 0 || _screen == Screen::Loading) {
            return;
        }
        const Screen underneath = _screen;
        if (openPanelScreen(panel, screen, prepare)) {
            _stationReturnScreens[screen] = underneath;
            holdPopupsUnderStation();
            setInputClass(InputClass::Menu);
        }
    }

    // END GUI

    // Console commands

    void initConsole();
    void initJournalNotifications();
    /**
     * Read the video effects, dialogue tokens, tutorial windows, feedback
     * texts, movies, texture packs, load screens and their hints, the modules'
     * autosave rules, and the party's tables.
     */
    void initTables();
    /**
     * Builds the input events with their keys, the player's bindings in the
     * keymap's place, and the input classes that take them, and reads the key
     * names.
     */
    void initInputEvents();
    /** Gives the input events the controller's buttons bound to their rows. */
    void initGamepadInputEvents(const resource::TwoDA &keymap);
    /** Play's actions take the keys of their input events. */
    void bindPlayerKeys();
    /** What the keyboard key of a bindablekeys.2da row, from the first, is called. */
    std::string nameOfKeyRow(size_t row) const;
    /** The keyboard key a bindablekeys.2da key number names, if the game knows it. */
    std::optional<input::KeyCode> keyCodeOf(int key) const;
    /** The bindablekeys.2da key number of a keyboard key, if it has one. */
    std::optional<int> keyOf(input::KeyCode code) const;

    using ConsoleCommandHandler = void (Game::*)(const ConsoleArgs &);
    void registerConsoleCommand(std::string name, std::string description, ConsoleCommandHandler handler);

    /**
     * Returns the currently selected object, or the party leader.
     */
    std::shared_ptr<Object> getConsoleTargetObject();

    /**
     * Returns the currently selected Creature object, or the party leader.
     */
    std::shared_ptr<Creature> getConsoleTargetCreature();

    /**
     * Returns the leader creature.
     */
    std::shared_ptr<Creature> getConsoleLeader();
    void addConsoleItem(const std::shared_ptr<Object> &receiver, const std::string &resRef, int stackSize);

    /**
     * Returns the current Area.
     */
    std::shared_ptr<Area> getConsoleArea();

    void consoleInfo(const ConsoleArgs &tokens);
    void consoleListGlobals(const ConsoleArgs &tokens);
    void consoleListLocals(const ConsoleArgs &tokens);
    void consoleListAnim(const ConsoleArgs &tokens);
    void consolePlayAnim(const ConsoleArgs &tokens);
    void consoleKill(const ConsoleArgs &tokens);
    void consoleAddItem(const ConsoleArgs &tokens);
    void consoleGiveXP(const ConsoleArgs &tokens);
    void consoleGiveGold(const ConsoleArgs &tokens);
    void consoleGiveItem(const ConsoleArgs &tokens);
    void consoleHeal(const ConsoleArgs &tokens);
    void consoleInvulnerability(const ConsoleArgs &tokens);
    void consoleWhereAmI(const ConsoleArgs &tokens);
    void consoleDanceDanceMalak(const ConsoleArgs &tokens);
    void consoleExplain(const ConsoleArgs &tokens);
    void consoleLogSeverity(const ConsoleArgs &tokens);
    void consoleWarp(const ConsoleArgs &tokens);
    void consoleCamera(const ConsoleArgs &tokens);
    void consoleCamPos(const ConsoleArgs &tokens);
    void consoleCamLook(const ConsoleArgs &tokens);
    void consoleCamStatus(const ConsoleArgs &tokens);
    void consoleOpenMenu(const ConsoleArgs &tokens);
    void consoleOpenCharacterGeneration(const ConsoleArgs &tokens);
    void consoleSkipMovie(const ConsoleArgs &tokens);
    void consoleShowBark(const ConsoleArgs &tokens);
    void consoleShowPopup(const ConsoleArgs &tokens);
    void consoleShowGalleryMode(const ConsoleArgs &tokens);
    void consoleSeed(const ConsoleArgs &tokens);
    void consoleGraphics(const ConsoleArgs &tokens);
    void consoleShowHUD(const ConsoleArgs &tokens);
    void consoleShowTransition(const ConsoleArgs &tokens);
    void consoleOpenContainer(const ConsoleArgs &tokens);
    void consoleSelectDialogOption(const ConsoleArgs &tokens);
    void consoleRunScript(const ConsoleArgs &tokens);
    void consoleShowAABB(const ConsoleArgs &tokens);
    void consoleShowWalkmesh(const ConsoleArgs &tokens);
    void consoleShowTriggers(const ConsoleArgs &tokens);
    void consoleSpawnCreature(const ConsoleArgs &tokens);
    void consoleSpawnCompanion(const ConsoleArgs &tokens);
    void consoleAddAvailableNpc(const ConsoleArgs &tokens);
    void consoleSelectObjectById(const ConsoleArgs &tokens);
    void consoleSelectObjectByTag(const ConsoleArgs &tokens);
    void consoleSelectLeader(const ConsoleArgs &tokens);
    void consoleSetFaction(const ConsoleArgs &tokens);
    void consoleSetPosition(const ConsoleArgs &tokens);
    void consoleProfessionalTools(const ConsoleArgs &tokens);
    void consoleKillRoom(const ConsoleArgs &tokens);
    void consoleAutoSkipEnable(const ConsoleArgs &tokens);
    void consoleAutoSkipEntries(const ConsoleArgs &tokens);
    void consoleAutoSkipReplies(const ConsoleArgs &tokens);
    void consoleStartConversation(const ConsoleArgs &tokens);
    void consoleCutsceneAttack(const ConsoleArgs &tokens);
    void consoleSetAbility(const ConsoleArgs &tokens);
    void consoleSetSkill(const ConsoleArgs &tokens);
    void consoleAddOrRemoveFeat(const ConsoleArgs &tokens);
    void consoleAddOrRemoveSpell(const ConsoleArgs &tokens);
    void consoleCastSpellAtObject(const ConsoleArgs &tokens);
    void consoleOpenCloseDoor(const ConsoleArgs &tokens);
    void consoleListGames(const ConsoleArgs &tokens);
    void consoleLoadGame(const ConsoleArgs &tokens);
    void consoleSaveGame(const ConsoleArgs &tokens);
    void consoleStartPazaak(const ConsoleArgs &tokens);
    void consoleMiniGameInfo(const ConsoleArgs &tokens);
    void consoleSwoopState(const ConsoleArgs &tokens);
    void consoleStartSwoopRace(const ConsoleArgs &tokens);
    void consoleStartTurret(const ConsoleArgs &tokens);
    void consoleStopTurret(const ConsoleArgs &tokens);
    void consoleTurretState(const ConsoleArgs &tokens);
    void consoleStartTurretGame(const ConsoleArgs &tokens);
    void consoleFinishTurret(const ConsoleArgs &tokens);
    void consoleTurretAim(const ConsoleArgs &tokens);
    void consoleTurretFire(const ConsoleArgs &tokens);
    void consoleShowImGui(const ConsoleArgs &tokens);
    void consoleShowPath(const ConsoleArgs &tokens);

    // END Console commands
};

} // namespace game

} // namespace reone
