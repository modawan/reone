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

#include <map>
#include <optional>
#include <utility>

#include "reone/graphics/types.h"
#include "reone/input/event.h"
#include "reone/resource/format/gffreader.h"
#include "reone/resource/parser/gff/ifo.h"
#include "reone/resource/types.h"


#include "../contextaction.h"
#include "../object.h"
#include "../player.h"

#include "area.h"

namespace reone {

namespace scene {

class SceneGraph;

}

namespace game {

struct ModuleInfo {
    std::string entryArea;
    glm::vec3 entryPosition {0.0f};
    float entryFacing {0.0f};
    std::string onModLoad;
    std::string onModStart;
    std::string onActivateItem;
    std::string onAcquireItem;
    std::string onUnacquireItem;
    std::string onEquipItem;
    std::string onPlayerDeath;
    /** The script run when the player's character enters the module. */
    std::string onClientEnter;
    /** The script run when the player's character leaves the module. */
    std::string onClientLeave;
    /** The script run when a player character levels up. */
    std::string onPlayerLevelUp;
    /** The hours the day starts and ends at; the hours outside them are night. */
    int dawnHour {0};
    int duskHour {0};
};

/**
 * What the last item events told the module scripts. Each event overwrites
 * its own fields; nothing here is saved.
 */
struct ModuleItemEvents {
    uint32_t activated {script::kObjectInvalid};
    uint32_t activator {script::kObjectInvalid};
    uint32_t activatedTarget {script::kObjectInvalid};
    glm::vec3 activatedPosition {0.0f};
    uint32_t acquired {script::kObjectInvalid};
    /** The item's holder the acquisition event named, which GetModuleItemAcquiredFrom returns. */
    uint32_t acquiredBy {script::kObjectInvalid};
    uint32_t lost {script::kObjectInvalid};
    uint32_t lostBy {script::kObjectInvalid};
    uint32_t equipped {script::kObjectInvalid};
};

/**
 * An entry of the module's world journal: one keyed by its index with its own
 * entry and title, or one keyed by the string reference of its entry with the
 * string reference of its title. Nothing shows the world journal, and it is
 * not saved.
 */
struct WorldJournalEntry {
    int32_t id {0};
    bool byStrRef {false};
    std::string entry;
    std::string title;
    int32_t titleStrRef {0};
    /** The calendar day and the time of day it was added. */
    uint32_t day {0};
    uint32_t time {0};
};

class Door;
class Placeable;
class Trigger;
class SavedScriptContinuation;
class ModuleSnapshotBuilder;

class Module : public Object {
public:
    Module(
        uint32_t id,
        Game &game,
        ServicesView &services) :
        Object(
            id,
            ObjectType::Module,
            "",
            game,
            services) {
    }

    static bool classof(const Object *from) {
        return from->type() == ObjectType::Module;
    }

    void load(std::string name, const resource::Gff &ifo, bool restoreSavedWorld = false);
    /**
     * Structural load from records already validated by Game. The creatures
     * run their creation scripts on the area's first update.
     */
    void load(
        std::string name,
        const resource::Gff &ifo,
        const resource::Gff &are,
        const resource::Gff &git,
        bool restoreSavedWorld = false);
    void activate();
    void loadParty(
        const std::string &entry = "",
        bool preserveSavedPlacement = false);
    /**
     * Announces that the module has finished loading. Its load script runs
     * when the event is due, after the entries already queued, and the player
     * then enters the area.
     */
    void signalLoaded();
    void runOnStartScript();

    bool handle(const input::Event &event);
    void update(float dt);
    /**
     * Picks what is under the pointer where it stands, then highlights it
     * and sets the cursor. Runs once a frame, paused or not, however many
     * mouse moves arrived, so a model that moves under a still pointer is
     * picked as it is drawn.
     */
    void updateHover();
    /** The module's and its area's actions run with the clock stopped. */
    void runObjectActions();
    /**
     * A companion or puppet that stands outside the area runs its creation
     * script on the first frame after it comes into being, as one in the area
     * does, and also while the game is paused or a menu is open.
     */
    void runSpawnScriptsOutsideArea();

    /** The entries the action menus offer the party leader for an object. */
    std::vector<ContextAction> getContextActions(const std::shared_ptr<Object> &object) const;
    /** The entries the action menus offer \p actor for an object. */
    std::vector<ContextAction> getContextActions(const std::shared_ptr<Creature> &actor, const std::shared_ptr<Object> &object) const;
    /** The droid power the leader can use against a mine (TSL), by the mine's type; none in KotOR. */
    std::shared_ptr<Spell> mineForcePower(const Trigger &trigger, const Creature &leader) const;

    // Reputation is directed, so how the player may interact with a creature
    // follows that creature's own view of the party leader, not the reverse
    // relationship: an effect that lowers only the creature's hostility still
    // has to open up conversation. A dead creature is never hostile.
    bool isHostileToPartyLeader(const Creature &creature) const;

    const std::string &name() const { return _name; }
    /** The module's name in the letter case it was asked for in. */
    const std::string &requestedName() const { return _requestedName.empty() ? _name : _requestedName; }
    void setRequestedName(std::string name) { _requestedName = std::move(name); }
    const ModuleItemEvents &itemEvents() const { return _itemEvents; }
    void addWorldJournalEntry(WorldJournalEntry entry) { _worldJournal.push_back(std::move(entry)); }
    /**
     * Removes the last entry with the id, of the entries keyed by a string
     * reference or of the others.
     */
    void removeWorldJournalEntry(int32_t id, bool byStrRef);
    void clearWorldJournal() { _worldJournal.clear(); }
    /** The party member whose death last reached the module's player-death script. */
    uint32_t lastPlayerDied() const { return _lastPlayerDied; }
    /** The player's character as it last entered the module. */
    uint32_t lastEnteredId() const { return _lastEnteredId; }
    /** The player's character as it last left the module. */
    uint32_t lastLeftId() const { return _lastLeftId; }
    /** The player's character leaves for another module: it is kept as the one that left and the client-leave script runs. */
    void runOnClientLeaveScript();
    /** The player character whose level-up last reached the module's level-up script. */
    uint32_t pcLevellingUp() const { return _pcLevellingUp; }

    /**
     * The module's localized name, as authored in the module IFO's Mod_Name.
     * Distinct from name(), which is the module's resource name and is
     * normalized to lower case. Empty when the field resolves to nothing.
     */
    const std::string &localizedName() const { return _localizedName; }

    const ModuleInfo &info() const { return _info; }
    std::shared_ptr<Area> area() const { return _area; }
    Player &player() { return *_player; }
    bool isPlayerMoving() const { return _player && _player->isMoving(); }
    /** The player's drive starts again from rest; a module without player controls has none. */
    void resetPlayerDrive() {
        if (_player) {
            _player->resetDriveAcceleration();
        }
    }
    bool isSaveGame() const { return _isSaveGame; }
    const std::vector<std::shared_ptr<Creature>> &limboCreatures() const { return _limboCreatures; }
    /**
     * Diagnostic snapshot of pending records; runtime handles are not offsets
     * into this compact, serialized-order view.
     */
    SavedEventQueue savedEventQueue() const { return SavedEventQueue {saveEventSnapshot()}; }
    size_t pendingSavedEventCount() const;
    std::vector<SavedEventRecord> saveEventSnapshot() const;
    /**
     * Queues a timed module event. A command is the live continuation of a
     * DelayCommand: it runs as the event's target when the event is due, and
     * its script situation is exported only when the queue is saved.
     */
    size_t enqueueSaveEvent(
        SavedEventRecord event, std::shared_ptr<Action> command = nullptr,
        bool keepsCallerFade = false);
    size_t enqueueBoundSaveEvent(
        SavedEventRecord event,
        std::shared_ptr<Action> command = nullptr,
        bool keepsCallerFade = false);
    bool cancelSaveEvent(size_t index);

    void deserializeSavedEventQueue(
        const resource::Gff &ifo,
        const SerializedIdentityContext &identityContext);
    void bindSavedEventQueue();
    void publishSavedEventQueue();
    /** Shows again the projectiles the loaded save had in flight. */
    void restoreProjectilePresentations();
    void dispatchDueSavedEvents();
    /**
     * Drops every event still pending for target, whatever its kind: an
     * object that ceases to exist receives none of them, and none is saved.
     */
    void dropPendingEvents(const Object &target);

private:
    friend class ModuleSnapshotBuilder;
    friend class TestGameModule;

    std::string _name;
    std::string _requestedName;
    std::string _localizedName;
    ModuleInfo _info;
    ModuleItemEvents _itemEvents;
    std::vector<WorldJournalEntry> _worldJournal;
    uint32_t _lastPlayerDied {script::kObjectInvalid};
    uint32_t _lastEnteredId {script::kObjectInvalid};
    uint32_t _lastLeftId {script::kObjectInvalid};
    uint32_t _pcLevellingUp {script::kObjectInvalid};
    std::shared_ptr<Area> _area;
    std::unique_ptr<Player> _player;
    bool _isSaveGame {false};
    std::vector<std::shared_ptr<Creature>> _limboCreatures;
    struct PendingSavedEvent {
        /**
         * Delivery looks up only the target. References in the caller or the
         * payload that do not resolve are delivered as invalid objects.
         */
        SavedEventRecord record;
        /** The target was found, or the event has none, when the event was queued or loaded. */
        bool targetBound {false};
        std::optional<uint64_t> publishedDueMilliseconds;
        std::shared_ptr<Action> command;
        /**
         * A script's destruction keeps the fade its call set. Any other
         * destruction, and every one loaded from a save, takes the death fade.
         */
        bool keepsCallerFade {false};
    };
    /**
     * Monotonic module-lifetime handles stay valid when other records retire.
     * Only pending records own storage.
     */
    std::map<size_t, PendingSavedEvent> _pendingSavedEvents;
    size_t _nextSavedEventIndex {0};
    std::vector<SavedProjectile> _savedProjectiles;
    bool _projectilesAwaitingRestore {false};

    struct PublishedSavedEvent {
        size_t savedIndex {0};
        /**
         * Absolute due time in world milliseconds, composed once from the
         * record's day/time pair when the queue is published. Dispatch then
         * compares clocks without rebuilding a calendar every frame.
         */
        uint64_t dueMilliseconds {0};
        std::shared_ptr<SavedScriptContinuation> continuation;
        std::shared_ptr<Action> command;
        bool keepsCallerFade {false};
    };

    using SavedEventDeadline = std::pair<uint64_t, size_t>;
    std::map<SavedEventDeadline, PublishedSavedEvent> _publishedSavedEvents;
    bool _savedEventsPublished {false};
    bool _dispatchingSavedEvents {false};
    /**
     * The module's own update and its area's take turns, one per frame; the
     * module's comes first.
     */
    bool _moduleTurn {true};

    void onCreatureClick(const std::shared_ptr<Creature> &creature, bool sound = true);
    void onDoorClick(const std::shared_ptr<Door> &door, bool sound = true);
    /**
     * A click on an object with a default action plays the accepted sound,
     * whether or not the order is then taken; the default action key does
     * not.
     */
    void onObjectClick(const std::shared_ptr<Object> &object, bool sound = true);
    void onPlaceableClick(const std::shared_ptr<Placeable> &placeable, bool sound = true);
    void onMineClick(const std::shared_ptr<Trigger> &mine, bool sound = true);
    void playActionAccepted();
    /**
     * The order a click on a shown mine gives \p leader: disabling it while
     * it is hostile to the leader, otherwise recovering it; none without the
     * Demolitions skill.
     */
    std::optional<ContextAction> mineClickAction(const Trigger &mine, const Creature &leader) const;

    void getEntryPoint(const std::string &waypoint, glm::vec3 &position, float &facing) const;

    // Loading

    void loadInfo(const resource::generated::IFO &ifo);
    void loadArea(
        const resource::generated::IFO &ifo,
        const resource::Gff &are,
        const resource::Gff &git,
        bool restoreSavedWorld = false);
    void loadPlayer();
    void loadLimboCreatures(const resource::Gff &ifo);
    /**
     * Schedules a pending event for its due time. One that cannot run -
     * its target not found, its kind not run, or a timed event whose script
     * situation cannot be resumed - stays pending without being scheduled,
     * to be saved again as it was loaded.
     */
    void publishSavedEvent(size_t index);
    void deliverSavedEvent(PublishedSavedEvent &event);
    /** Delivers a spell impact, or the weapon on-hit work an item on-hit impact carries. */
    void deliverSpellImpact(const SavedEventRecord &event, Object &target);
    /** Delivers a script event to the door, placeable, encounter, area or object it signals. */
    void deliverSignalEvent(const SavedEventRecord &event, const std::shared_ptr<Object> &target);
    void deliverSpellCastAtSignal(const SavedScriptEvent &event, Object &target);
    /** Tells a creature, door or placeable that it was attacked. */
    void deliverAttackedEvent(const SavedEventRecord &event, Object &target);
    /** Shows a loaded broadcast bolt. */
    void deliverSafeProjectile(const SavedEventRecord &event);
    /**
     * Destroys the target. A destruction a script did not order takes the
     * death fade; \p keepsCallerFade keeps the fade the script set. While the
     * party's arrival is still to come, the target leaves no body whatever
     * its fade.
     */
    void deliverDestruction(const std::shared_ptr<Object> &target, bool keepsCallerFade);
    void deliverBodyBag(const SavedBodyBag &spawn, Area &area);
    void deliverAppliedEffect(const EffectInstance &effect, Object &target);
    /** Takes a creature or placeable out of its area, into no area. */
    void deliverRemovalFromArea(const SavedEventRecord &event, const std::shared_ptr<Object> &target);
    /** Shows the animation the event names on its creature, door or placeable. */
    void deliverAnimation(const SavedEventRecord &event, Object &target);
    /**
     * Makes the body bag a dead creature or a destroyed placeable leaves and
     * queues its appearance. Returns the bag, or the invalid object when none
     * is left.
     */
    uint32_t spawnBodyBag(Object &source);
    void receiveItemEvent(const SavedScriptEvent &event, const SavedObjectReference &caller);
    void receivePlayerDeathEvent(const SavedObjectReference &caller);
    /**
     * Records the player character that levelled up for GetPCLevellingUp,
     * then runs the module's player level-up script.
     */
    void receivePlayerLevelUpEvent(const SavedObjectReference &caller);
    /**
     * Runs the module's load script, which is never told the module came from
     * a save, then announces the arrival of the controlled creature with the
     * load-from-save answer the loaded signal carries.
     */
    void receiveLoadedSignal(bool loadFromSaveGame);
    void runOnLoadScript();
    /** The player's character enters the module: it is kept as the entrant and the client-enter script runs. */
    void receiveClientEntered(const Creature &player);

    // END Loading

    // User input

    bool handleGamepadButtonDown(const input::GamepadButtonEvent &event);
    bool handleGamepadButtonUp(const input::GamepadButtonEvent &event);
    bool handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event);
    /** The selectable object the area shows at the screen point, if any. */
    std::shared_ptr<Object> pickedObject(glm::ivec2 point) const;
    bool handleMouseMotion(const input::MouseMotionEvent &event);
    bool handleMouseButtonDown(const input::MouseButtonEvent &event);
    bool handleKeyDown(const input::KeyEvent &event);

    // END User input

    friend class TestGameModule;
};

} // namespace game

} // namespace reone
