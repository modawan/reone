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

#include <chrono>
#include <gmock/gmock.h>

#include "reone/game/animations.h"
#include "reone/game/camerastyles.h"
#include "reone/game/combattables.h"
#include "reone/game/console.h"
#include "reone/game/creaturespeeds.h"
#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/races.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/difficultyoptions.h"
#include "reone/game/footstepsounds.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/options.h"
#include "reone/game/pazaaksession.h"
#include "reone/game/portraits.h"
#include "reone/game/projectiles.h"
#include "reone/game/reputes.h"
#include "reone/game/surfaces.h"
#include "reone/game/turret.h"
#include "reone/game/types.h"
#include "reone/game/visualeffects.h"
#include "reone/system/exception/notimplemented.h"

namespace reone {

namespace resource {

class Gff;
struct SaveSlotDescriptor;
class SaveWorkingState;

namespace generated {
struct ARE;
}

}

namespace graphics {
class Walkmesh;
}

namespace scene {
class SceneNode;
class WalkmeshSceneNode;
}

namespace gui {
class IGUI;
}

namespace game {

class Area;
class Creature;
struct Pathfinder;
class Door;
class Game;
class LoadScreenHints;
class Item;
class Placeable;
class Room;
class Module;
class SaveLoad;
class Sound;
class MainMenu;
class PartySelection;
class Conversation;
class DialogGUI;
class HUD;
class Object;
class StaticCamera;
class Trigger;
struct SerializedIdentityContext;
struct SaveOrchestrationSeams;
struct SaveResult;
struct SavedGame;

class MockCameraStyles : public ICameraStyles, boost::noncopyable {
public:
    MockCameraStyles();
    ~MockCameraStyles() override;

    MOCK_METHOD(std::shared_ptr<CameraStyle>, get, (int index), (const override));
    MOCK_METHOD(std::shared_ptr<CameraStyle>, get, (const std::string &name), (const override));
};

class MockClasses : public IClasses, boost::noncopyable {
public:
    MockClasses();
    ~MockClasses() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<CreatureClass>, get, (ClassType key), (override));
};

class StubCreatureSpeeds : public ICreatureSpeeds, boost::noncopyable {
public:
    const CreatureSpeed &get(int) const override {
        return _speed;
    }

    int find(const std::string &) const override {
        return 0;
    }

private:
    CreatureSpeed _speed {1.0f, 1.0f};
};

class StubDifficultyOptions : public IDifficultyOptions, boost::noncopyable {
public:
    const DifficultyOption &get(int difficulty) const override {
        return _options.at(difficulty);
    }

    int count() const override {
        return static_cast<int>(_options.size());
    }

    bool keepsPlayerCharacterAtOneHitPoint() const override {
        return false;
    }

private:
    std::vector<DifficultyOption> _options {
        {-1, "Easy", 0.5f},
        {-1, "Normal", 1.0f},
        {-1, "Difficult", 1.5f},
        {-1, "Default", 1.0f},
    };
};

class MockFeats : public IFeats, boost::noncopyable {
public:
    MockFeats();
    ~MockFeats() override;

    MOCK_METHOD(std::shared_ptr<Feat>, get, (FeatType type), (const override));
    MOCK_METHOD(int, getLevelUpChoiceCount, (const CreatureAttributes &attributes, const CreatureClass &clazz), (const override));
    MOCK_METHOD(std::vector<FeatType>, getChoosableFeats, (const FeatChoice &choice), (const override));
    MOCK_METHOD(bool, hasPrerequisites, (FeatType type, const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats, const std::set<FeatType> &chosen), (const override));
    MOCK_METHOD(std::vector<FeatChartRow>, getFeatChart, (const CreatureAttributes &attributes, const CreatureClass &clazz, const std::string &tag, bool bonus), (const override));
    MOCK_METHOD(std::vector<FeatChartRow>, getOwnedFeatChart, (const CreatureAttributes &attributes, const std::set<FeatType> &effectFeats), (const override));
    MOCK_METHOD(std::vector<FeatType>, addGrantedFeats, (CreatureAttributes & attributes, std::optional<RacialType> race, int experience, const std::string &tag, bool newCharacter), (const override));
};

class MockFootstepSounds : public IFootstepSounds, boost::noncopyable {
public:
    MockFootstepSounds();
    ~MockFootstepSounds() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::shared_ptr<FootstepTypeSounds>, get, (uint32_t key), (override));
};

class MockGUISounds : public IGUISounds, boost::noncopyable {
public:
    MockGUISounds();
    ~MockGUISounds() override;

    MOCK_METHOD(GUISound, getOnClick, (), (const override));
    MOCK_METHOD(GUISound, getOnEnter, (), (const override));
    MOCK_METHOD(GUISound, getActionAccepted, (), (const override));
    MOCK_METHOD(GUISound, getActionUnavailable, (), (const override));
    MOCK_METHOD(GUISound, getActionMenuScroll, (), (const override));
    MOCK_METHOD(GUISound, getOnLevelUpNotify, (), (const override));
    MOCK_METHOD(GUISound, getQuestNewNotify, (), (const override));
    MOCK_METHOD(GUISound, getQuestCompleteNotify, (), (const override));
    MOCK_METHOD(GUISound, getCheckboxCheck, (), (const override));
    MOCK_METHOD(GUISound, getInventoryAdd, (), (const override));
    MOCK_METHOD(GUISound, getInventorySelect, (), (const override));
    MOCK_METHOD(GUISound, getUpgrade, (), (const override));
    MOCK_METHOD(GUISound, getInventoryDrop, (), (const override));
    MOCK_METHOD(GUISound, getAlignmentShift, (bool light), (const override));
    MOCK_METHOD(GUISound, getPanelAdded, (), (const override));
    MOCK_METHOD(GUISound, getPanelRemoved, (), (const override));
    MOCK_METHOD(GUISound, getMessageBoxOpened, (bool withCancel), (const override));
    MOCK_METHOD(std::shared_ptr<audio::AudioSource>, play, (GUISound sound), (override));
};

class MockPortraits : public IPortraits, boost::noncopyable {
public:
    MockPortraits();
    ~MockPortraits() override;

    MOCK_METHOD(const std::vector<Portrait> &, portraits, (), (const override));

private:
    std::vector<Portrait> _portraits;
};

class MockReputes : public IReputes, boost::noncopyable {
public:
    MockReputes();
    ~MockReputes() override;

    MOCK_METHOD(State, baseState, (), (const override));
    MOCK_METHOD(State, state, (), (const override));
    MOCK_METHOD(size_t, factionCount, (), (const override));
    MOCK_METHOD(std::optional<State>, parse, (const resource::Gff &gff), (const override));
    MOCK_METHOD(void, replace, (State state), (override));
    MOCK_METHOD(int, getReputation, (Faction sourceFaction, Faction targetFaction), (const override));
    MOCK_METHOD(void, adjustReputation, (Faction sourceFaction, Faction targetFaction, int adjustment), (override));
    MOCK_METHOD(bool, getIsEnemy, (const Creature &source, const Creature &target), (const override));
    MOCK_METHOD(bool, getIsFriend, (const Creature &source, const Creature &target), (const override));
    MOCK_METHOD(bool, getIsNeutral, (const Creature &source, const Creature &target), (const override));
};

class MockSkills : public ISkills, boost::noncopyable {
public:
    MockSkills();
    ~MockSkills() override;

    MOCK_METHOD(std::shared_ptr<Skill>, get, (SkillType type), (const override));
};

class MockSpells : public ISpells, boost::noncopyable {
public:
    /** Every range reads as blank, as from an empty ranges table. */
    MockSpells();
    ~MockSpells() override;

    MOCK_METHOD(std::shared_ptr<Spell>, get, (SpellType type), (const override));
    MOCK_METHOD(const RangeRow &, range, (int row), (const override));
    MOCK_METHOD((std::optional<std::reference_wrapper<const RangeRow>>), findRange, (int row), (const override));
    MOCK_METHOD(std::vector<PowerChartRow>, getPowerChart, (const CreatureClass &clazz), (const override));
    MOCK_METHOD(std::vector<PowerChartRow>, getKnownPowerChart, ((const std::function<bool(const Spell &)> &known), bool secretPowers), (const override));
    MOCK_METHOD(bool, isLevelUpCandidate, (SpellType type, const CreatureAttributes &attributes, const CreatureClass &clazz, const std::set<SpellType> &chosen), (const override));
    MOCK_METHOD(std::vector<SpellType>, getLevelUpCandidates, (const CreatureAttributes &attributes, const CreatureClass &clazz, const std::set<SpellType> &chosen), (const override));
    MOCK_METHOD(std::vector<SpellType>, addGrantedPowers, (CreatureAttributes & attributes), (const override));

private:
    RangeRow _blankRange;
};

class MockSurfaces : public ISurfaces, boost::noncopyable {
public:
    MockSurfaces();
    ~MockSurfaces() override;

    MOCK_METHOD(bool, isWalkable, (int index), (const override));
    MOCK_METHOD(const Surface &, getSurface, (int index), (const override));

    MOCK_METHOD(std::set<uint32_t>, getGrassSurfaces, (), (const override));
    MOCK_METHOD(std::set<uint32_t>, getWalkableSurfaces, (), (const override));
    MOCK_METHOD(std::set<uint32_t>, getWalkcheckSurfaces, (), (const override));
    /** Worked out from the two above as the game does, unless a test says otherwise. */
    MOCK_METHOD(graphics::SurfaceSet, getBlockingSurfaces, (), (const override));
    MOCK_METHOD(std::set<uint32_t>, getLineOfSightSurfaces, (), (const override));
    MOCK_METHOD(std::set<uint32_t>, getCameraSurfaces, (), (const override));
};

class MockProjectiles : public IProjectiles, boost::noncopyable {
public:
    MockProjectiles();
    ~MockProjectiles() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(void, launchLightsaberThrow,
                (Creature &, const EffectInstance &, Game &, ServicesView &),
                (override));
    MOCK_METHOD(void, update, (float, Game &, ServicesView &), (override));
    MOCK_METHOD(void, retireAreaRuntime, (), (override));
    MOCK_METHOD(uint64_t, beginSpell,
                (Object &, std::optional<std::reference_wrapper<const Object>>, const glm::vec3 &, const Spell &, ProjectilePathType, Game &, ServicesView &),
                (override));
    MOCK_METHOD(void, releaseSpell, (uint64_t, float, Game &, ServicesView &), (override));
    MOCK_METHOD(void, cancelSpell, (uint64_t), (override));
    MOCK_METHOD(void, dropThrownLightsaber, (const Creature &), (override));
    MOCK_METHOD(void, launchSafeProjectile,
                (Creature &, Object &, const Item &, const SafeProjectileShot &, Game &, ServicesView &),
                (override));
    MOCK_METHOD(std::vector<SavedProjectile>, savePresentations, (), (const override));
    MOCK_METHOD(void, restorePresentations, (std::vector<SavedProjectile>, Game &, ServicesView &), (override));
    MOCK_METHOD(std::optional<ProjectileSpec>, discharge, (int animation, const Creature &attacker), (const override));
};

class MockAnimations : public IAnimations, boost::noncopyable {
public:
    MockAnimations();
    ~MockAnimations() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(std::string, getNameById, (uint32_t id), (const override));
    MOCK_METHOD(std::string, getReactionAnimation, (const std::string &attackAnim, CreatureWieldType targetWield, AttackReaction reaction), (const override));
    MOCK_METHOD(int, getMeleeImpactTime, (const std::string &attackAnim, size_t attackIndex), (const override));
    MOCK_METHOD(bool, isOverlay, (const std::string &), (const override));
    MOCK_METHOD(bool, isLoopingById, (uint32_t), (const override));
    MOCK_METHOD(bool, isFireForgetById, (uint32_t), (const override));
    MOCK_METHOD(bool, isParry, (const std::string &), (const override));
    MOCK_METHOD(bool, hidesEquippedItems, (const std::string &), (const override));
    MOCK_METHOD(bool, isDialogAnimation, (int id), (const override));
    MOCK_METHOD(std::optional<std::reference_wrapper<const DialogAnimation>>, findDialogAnimation, (int row), (const override));
};

class MockVisualEffects : public IVisualEffects, boost::noncopyable {
public:
    MockVisualEffects();
    ~MockVisualEffects();

    MOCK_METHOD(std::optional<std::reference_wrapper<const VisualEffectDesc>>, get, (uint32_t id), (const override));
    MOCK_METHOD(int, hitVisual, (int damageSlot, bool ranged), (const override));
};

class TestGameModule : boost::noncopyable {
public:
    static std::pair<std::string, std::string> scheduledTransition(const Game &game);
    static std::optional<Turret::BulletHit> bulletHits(const Turret &turret, const Turret::Bullet &bullet, const Turret::Actor &target, float dt) {
        return turret.bulletHits(bullet, target, dt);
    }
    static std::shared_ptr<scene::ModelSceneNode> acquireBulletNode(Turret &turret, const std::string &resRef) { return turret.acquireBulletNode(resRef); }
    static void detachFromTrack(Turret &turret, Turret::Follower &follower) { turret.detachFromTrack(follower); }
    static void releaseFollowerNodes(Turret &turret, Turret::Follower &follower) { turret.releaseFollowerNodes(follower); }
    static void configurePazaak(
        Game &game,
        bool guiLoadSucceeds,
        PazaakSession::HandSelector playerSelector,
        PazaakSession::HandSelector opponentSelector,
        PazaakSession::MainDeckFactory mainDeckFactory,
        std::function<void(const std::string &, uint32_t)> continuation);
    static void setCurrentScreen(Game &game, int screen);
    static void updateDeferredAutoPause(Game &game, float dt);
    static void updateMusic(Game &game, float frameTime);
    static void setPartyCombatMode(Game &game, bool combatMode);
    static std::shared_ptr<Object> takeSightedTarget(
        Game &game,
        const std::vector<std::shared_ptr<Object>> &enemiesInView,
        const Creature &leader,
        const Area &area);
    static void setConversation(Game &game, Conversation *conversation);
    /** Let conversations speak at once, as a second after arriving in a module. */
    static void letConversationsSpeak(Game &game);
    static void holdConversations(Game &game);
    static void takeConversationCamera(Game &game);
    static void setDialogGUI(Game &game, std::unique_ptr<DialogGUI> dialog);
    static void raiseTimingDiscontinuity(Game &game);
    static int loadFrames(const Game &game);
    /** Retires the active module alone, as a load does once its source is left. */
    static void retireActiveModule(Game &game);
    static std::chrono::steady_clock::duration longestLoadGap(const Game &game);
    static void initConsole(Game &game);
    static void initInputEvents(Game &game);
    static void followDeviceUse(Game &game, const input::Event &event);
    static void setActiveModule(Game &game, bool active);
    static void setActiveModuleArea(Game &game, std::shared_ptr<Area> area);
    static void configurePointerSelection(
        Game &game,
        Area &area,
        StaticCamera &camera,
        const std::vector<std::shared_ptr<Object>> &objects);
    static void prepareFadeArrival(Game &game);
    static void renderGlobalFade(Game &game);
    static void cacheActiveModule(Game &game, std::string name);
    static std::pair<glm::vec3, float> resolveModuleEntry(
        Module &module,
        std::string entry,
        const glm::vec3 &defaultPosition,
        float defaultFacing);
    static size_t objectRegistrySize(const Game &game);
    static size_t loadedModuleCount(const Game &game);
    static uint32_t nextObjectId(const Game &game);
    // The autosave timer is private and only advances in a running module.
    static void advancePlayedTime(Game &game, float dt);
    static bool autosavesOnEntering(Game &game, const std::string &module);
    static std::shared_ptr<Item> newItemAtRuntimeId(Game &game, uint32_t id);
    static uint64_t runtimeSessionGeneration(const Game &game);
    static uint64_t savedGraphGeneration(const Game &game);
    static void registerSavedModuleReferenceTarget(
        Game &game,
        const std::shared_ptr<Module> &module,
        const SerializedIdentityContext &identityContext);
    static void bindConversation(Game &game, Conversation &conversation);
    static bool hasConversation(const Game &game);
    static void bindHUDSelection(Game &game, std::shared_ptr<Object> object);
    static bool hasHUDSelection(const Game &game);
    /** Installs a HUD drawn by \p gui as the game's, unloaded otherwise. */
    static HUD &installHUD(Game &game, std::shared_ptr<gui::IGUI> gui);
    /** Loads a HUD from the GUIs \p game was given. */
    static std::shared_ptr<HUD> loadHUD(Game &game);
    /** Shows the target menu over \p target, in the middle of the screen, one entry in each column. */
    static void showHUDTargetMenu(HUD &hud, std::shared_ptr<Object> target);
    /** The screen point at the top left of a target menu column. */
    static glm::ivec2 hudTargetMenuColumn(const HUD &hud, int column);
    /** The target menu column under the pointer, or -1. */
    static int hudTargetMenuHover(const HUD &hud);
    /** Gives target menu column \p column one more entry. */
    static void addHUDTargetMenuEntry(HUD &hud, int column);
    /** The entry target menu column \p column shows. */
    static int hudTargetMenuEntry(const HUD &hud, int column);
    /** The screen point at the middle of a target menu column's icon. */
    static glm::ivec2 hudTargetMenuIcon(const HUD &hud, int column);
    /** Lets the HUD clear all the leader's actions, as its layout's Clear All does. */
    static void wireHUDClearAll(HUD &hud);
    // Game::stopMovement is private and its public callers need in-game
    // menus that only exist once a module has been loaded.
    static void stopMovement(Game &game);
    static void loadModulePlayer(Module &module);
    static void setPazaakDevelopmentSelectedObject(
        Game &game,
        std::shared_ptr<Object> object);
    static void removeObject(Game &game, uint32_t objectId);
    static void useRuntimePazaakGUIs(Game &game);
    static void useAuthoredPazaakDecks(Game &game);
    static void finishPazaak(Game &game, PazaakCompletedResult result);
    static void deserializePartyTable(Game &game, resource::Gff &gff);
    // Drive the two steps of Module::load that module identity depends on,
    // without the area/scene machinery a full load would need.
    static void loadModuleInfo(Module &module, std::string name, const resource::Gff &ifo);
    static void clickCreature(Module &module, const std::shared_ptr<Creature> &creature);
    static void clickPlaceable(Module &module, const std::shared_ptr<Placeable> &placeable);
    static void addLevelStats(Creature &creature, int hitDie, int forcePoints);
    static void setPerceptionRanges(
        Creature &creature,
        float sight,
        float hearing);
    static void setOnNotice(Creature &creature, std::string script);
    static void updatePerception(Area &area);
    static void publishPartyRuntimeState(
        Game &game,
        resource::Gff &ifoGff,
        const std::shared_ptr<resource::Gff> &ptGff,
        const std::shared_ptr<resource::Gff> &pcGff);
    static void publishPartyRuntimeState(
        Game &game,
        resource::Gff &ifoGff,
        const std::shared_ptr<resource::Gff> &ptGff,
        const std::shared_ptr<resource::Gff> &pcGff,
        const SerializedIdentityContext &identityContext);
    static void deserializeInventory(Game &game, resource::Gff &gff);
    static void deserializeCustomTokens(Game &game, const resource::Gff &gff);
    static void deserializeGlobalVariables(Game &game, resource::Gff &gff);
    static void inspectPreparedSaveLoad(
        Game &game,
        const resource::SaveSlotDescriptor &slot,
        int &context,
        std::string &playerTag,
        bool &playerHasObjectId,
        std::string &startWaypoint,
        uint32_t &pauseDay,
        uint32_t &pauseTime);
    static void replaceJournal(Game &game, const resource::Gff &gff);
    static void replaceInventory(Game &game, resource::Gff &gff);
    static void configureModuleSnapshot(
        Game &game,
        std::shared_ptr<Area> area,
        std::shared_ptr<Creature> player,
        std::string moduleName,
        std::string areaName);
    static void addSnapshotObject(
        Area &area, std::shared_ptr<Object> object);
    static void markSnapshotObjectDeleted(Area &area, uint32_t objectId);
    static void addSnapshotLimboCreature(
        Module &module, std::shared_ptr<Creature> creature);
    static void dispatchSnapshotEvents(Module &module);
    static void clearSnapshotDelayed(Object &object);
    static size_t delayedActionCount(const Object &object);
    /** Loads the save made on the way into a module that was already saved. */
    static bool loadEntryAutosave(Game &game, const std::string &module);
    static void setAreaRuntimePath(Creature &creature, Pathfinder &pathfinder);
    static bool hasAreaRuntimePath(const Creature &creature);
    static void setAreaRuntimeStraightPath(Creature &creature, Pathfinder &pathfinder, const glm::vec3 &to);
    static size_t seenObjectCount(const Creature &creature);
    static size_t heardObjectCount(const Creature &creature);
    static void setAreaRuntimeSceneNode(
        Object &object, std::shared_ptr<scene::SceneNode> sceneNode);
    static void initSnapshotLocalServices(Game &game);
    static void setSnapshotWorldTime(
        Game &game, uint32_t day, uint32_t time, uint8_t minutesPerHour);
    /** Change the calendar scale without disturbing the canonical clock. */
    static void setSnapshotMinutesPerHour(Game &game, uint8_t minutesPerHour);
    static void advanceWorldTime(Game &game, float dt);
    /** Runs the scene's part of a frame, which comes after everything else in it. */
    static void updateSceneGraph(Game &game, float dt, bool worldHeld = false);
    static void prepareWorldTimeFromIfo(Game &game, const resource::Gff &ifo);
    static void restoreAutosaveWorldTime(
        Game &game,
        const resource::Gff &moduleIfo,
        uint32_t pauseDay,
        uint32_t pauseTime);
    static void deserializeSnapshotRuntimeState(
        Object &object, const resource::Gff &gff,
        const SerializedIdentityContext &identityContext);
    static void setSnapshotObjectId(Object &object, uint32_t objectId);
    static void setSnapshotEquipment(
        Creature &creature, int slot, std::shared_ptr<Item> item);
    /** Record the hit die each of the creature's levels granted. */
    static void setLevelHitDice(Creature &creature, const std::vector<int> &hitDice);
    /** Give the creature the size its appearance would name. */
    static void setSizeCategory(Creature &creature, CreatureSize size);
    // Stand in for a save record that reports the creature as already spawned.
    static void markSpawnScriptFired(Creature &creature);
    /** Stand in for the portrait row the creature's appearance load picks. */
    static void setPortraitRow(Creature &creature, const Portrait &row);
    static void setSnapshotDoorState(Door &door, DoorState state);
    // A one-shot the door is playing holds back any swing it is given.
    static void setSnapshotDoorOneShot(Door &door, std::string clip);
    static void registerSavedPartyIdentities(
        Game &game, const resource::Gff &ifo,
        const SerializedIdentityContext &identityContext);
    static std::optional<int> savedScriptLoop(const Creature &creature);
    static void setDoorClosedWalkmesh(Door &door, std::shared_ptr<scene::WalkmeshSceneNode> walkmesh);
    static void loadAreaARE(Area &area, const resource::generated::ARE &are);
    static void loadAreaLayout(Area &area);
    static void loadAreaVisibility(Area &area);
    /**
     * The surfaces of a floor given to layFloor: what is walked on, which many
     * mocks of the surfaces take 0 for, and what stops a walk.
     */
    static constexpr uint32_t kFloorSurface = 0;
    static constexpr uint32_t kWallSurface = 1;
    static void serveFloorSurfaces(MockSurfaces &surfaces);
    /** The walkmesh of a level floor at height 0 that reaches past everything a test places. */
    static std::shared_ptr<graphics::Walkmesh> makeFloor();
    /**
     * Gives an area that has no room yet one to stand in, as loading its
     * layout would, and has the surfaces and the scene answer for it. The area
     * owns the room, which has no model. Where areas share a mocked scene, the
     * last floor laid answers for all of them. A wall given with the floor
     * stops a straight walk there (Area::testDirectLine), but neither a step
     * nor sight, which the mock answers for itself.
     */
    static Room &layFloor(Area &area, std::shared_ptr<graphics::Walkmesh> walkmesh = makeFloor());
    static bool isSafeLocationPoint(const Area &area, const glm::vec3 &point, const Creature &creature);
    static void updateReleasedPresentation(Area &area, float dt);
    static glm::vec3 placedCreaturePosition(const Area &area, const glm::vec3 &position, const Creature &creature);
    static void configureSnapshotLinkedDoor(
        Door &door, std::string module, std::string entry);
    static void configureSnapshotCamera(
        StaticCamera &camera, int cameraId, glm::vec3 position,
        glm::quat orientation, float pitch, float height,
        float fieldOfView, float micRange);
    static void configureSaveOrchestration(
        Game &game, SaveOrchestrationSeams seams);
    static void processPendingSave(Game &game);
    static LoadScreenHints &loadScreenHints(Game &game);
    static std::shared_ptr<const resource::SaveWorkingState>
    prepareCurrentModuleWorkingState(Game &game, const std::string &destination = {});
    static void setSnapshotModuleName(Game &game, std::string name);
    static void setSoundPitchVariation(Sound &sound, float pitchVariation);
    static void setEstimatedSaveSize(Game &game, uint64_t size);
    static bool hasPendingSave(const Game &game);
    static void setRuntimeSessionPlayable(Game &game, bool playable);
    static MainMenu &installMainMenu(Game &game);
    static PartySelection &loadPartySelection(Game &game);
    static void giveModulePlayer(Game &game, StaticCamera &camera);
    static void clearSnapshotModule(Game &game);
    static void clearSnapshotArea(Game &game);
    static void clearSnapshotPlayers(Game &game);
    static void setTransitionInProgress(Game &game, bool inProgress);
    static void setSaveInProgress(Game &game, bool inProgress);
    static void addSaveLoadCharacterArrows(SaveLoad &saveLoad, std::shared_ptr<gui::IGUI> gui);
    static std::vector<uint32_t> listedSaveLoadSlots(SaveLoad &saveLoad, std::vector<SavedGame> saves);
    static void setSaveLoadPendingRequest(SaveLoad &saveLoad, uint64_t requestId);
    static bool consumeSaveLoadResult(
        SaveLoad &saveLoad, const std::optional<SaveResult> &result);
    static void dismissSaveLoad(SaveLoad &saveLoad);
    static bool hasSaveLoadPendingRequest(const SaveLoad &saveLoad);
    static bool hasSaveLoadTransientState(const SaveLoad &saveLoad);

    void init() {
        _cameraStyles = std::make_unique<MockCameraStyles>();
        _classes = std::make_unique<MockClasses>();
        _creatureSpeeds = std::make_unique<StubCreatureSpeeds>();
        _difficultyOptions = std::make_unique<StubDifficultyOptions>();
        _feats = std::make_unique<MockFeats>();
        _footstepSounds = std::make_unique<MockFootstepSounds>();
        _guiSounds = std::make_unique<MockGUISounds>();
        _portraits = std::make_unique<MockPortraits>();
        _reputes = std::make_unique<MockReputes>();
        _skills = std::make_unique<MockSkills>();
        _spells = std::make_unique<MockSpells>();
        _surfaces = std::make_unique<MockSurfaces>();
        _projectiles = std::make_unique<MockProjectiles>();
        _animations = std::make_unique<MockAnimations>();
        _visualEffects = std::make_unique<MockVisualEffects>();
        _combatTables = std::make_unique<CombatTables>();
        _races = std::make_unique<Races>();

        _services = std::make_unique<GameServices>(
            *_cameraStyles,
            *_classes,
            *_creatureSpeeds,
            *_difficultyOptions,
            *_feats,
            *_footstepSounds,
            *_guiSounds,
            *_portraits,
            *_reputes,
            *_skills,
            *_spells,
            *_surfaces,
            *_projectiles,
            *_animations,
            *_visualEffects,
            *_combatTables,
            *_races);
    }

    GameServices &services() {
        return *_services;
    }

    MockClasses &classes() { return *_classes; }
    MockSpells &spells() { return *_spells; }
    MockVisualEffects &visualEffects() { return *_visualEffects; }
    MockPortraits &portraits() { return *_portraits; }
    CombatTables &combatTables() { return *_combatTables; }
    Races &races() { return *_races; }

private:
    std::unique_ptr<MockCameraStyles> _cameraStyles;
    std::unique_ptr<MockClasses> _classes;
    std::unique_ptr<StubCreatureSpeeds> _creatureSpeeds;
    std::unique_ptr<StubDifficultyOptions> _difficultyOptions;
    std::unique_ptr<MockFeats> _feats;
    std::unique_ptr<MockFootstepSounds> _footstepSounds;
    std::unique_ptr<MockGUISounds> _guiSounds;
    std::unique_ptr<MockPortraits> _portraits;
    std::unique_ptr<MockReputes> _reputes;
    std::unique_ptr<MockSkills> _skills;
    std::unique_ptr<MockSpells> _spells;
    std::unique_ptr<MockSurfaces> _surfaces;
    std::unique_ptr<MockProjectiles> _projectiles;
    std::unique_ptr<MockAnimations> _animations;
    std::unique_ptr<MockVisualEffects> _visualEffects;
    std::unique_ptr<CombatTables> _combatTables;
    std::unique_ptr<Races> _races;

    std::unique_ptr<GameServices> _services;
};

class StubConsole : public IConsole, boost::noncopyable {
public:
    struct RegisteredCommand {
        std::string description;
        CommandHandler handler;
    };

    void registerCommand(
        std::string name,
        std::string description,
        CommandHandler handler) override {

        commands.emplace(
            std::move(name),
            RegisteredCommand {std::move(description), std::move(handler)});
    }

    void printLine(const std::string &text) override {
        lines.push_back(text);
    }

    bool hasCommand(const std::string &name) const {
        return commands.find(name) != commands.end();
    }

    void execute(
        const std::string &name,
        std::vector<std::string> arguments = {}) {

        auto found = commands.find(name);
        if (found == commands.end()) {
            throw std::runtime_error("Command is not registered: " + name);
        }
        ConsoleArgs::TokenList tokens {name};
        tokens.insert(
            tokens.end(),
            arguments.begin(),
            arguments.end());
        found->second.handler(ConsoleArgs(std::move(tokens)));
    }

    std::map<std::string, RegisteredCommand> commands;
    std::vector<std::string> lines;
};

} // namespace game

} // namespace reone
