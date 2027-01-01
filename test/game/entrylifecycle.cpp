/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/scene.h"

#include "reone/game/action/attackobject.h"
#include "reone/game/action/docommand.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/action/wait.h"
#include "reone/game/game.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/room.h"
#include "reone/game/script/routines.h"
#include "reone/game/types.h"
#include "reone/gui/gui.h"
#include "reone/resource/dialog.h"
#include "reone/resource/gff.h"
#include "reone/resource/layout.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/camera.h"
#include "reone/script/executioncontext.h"
#include "reone/script/executionstate.h"
#include "reone/script/program.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace reone::script;
using namespace testing;

namespace {

constexpr char kEntryArea[] = "area_x";
constexpr char kOnLoadScript[] = "hook_onload";
constexpr char kOnEnterScript[] = "hook_onenter";
constexpr int kDelayedMutationLocal = 42;

std::shared_ptr<ScriptProgram> delayedSelfMutation(
    Routines &routines, float delaySeconds = 0.0f) {
    auto program = std::make_shared<ScriptProgram>(kOnLoadScript);

    // This is the compiled shape of:
    //
    // DelayCommand(0.0, SetLocalBoolean(OBJECT_SELF, 42, TRUE));
    //
    // STORE_STATE captures the continuation beginning after the following
    // jump. The live execution skips that body and passes the captured action
    // to DelayCommand.
    program->add(Instruction::newSTORE_STATE(0, 0));
    program->add(Instruction::newJMP(31));
    program->add(Instruction::newCONSTI(1));
    program->add(Instruction::newCONSTI(kDelayedMutationLocal));
    program->add(Instruction::newCONSTO(kObjectSelf));
    program->add(Instruction::newACTION(
        routines.getIndexByName("SetLocalBoolean"), 3));
    program->add(Instruction(InstructionType::RETN));
    program->add(Instruction::newCONSTF(delaySeconds));
    program->add(Instruction::newACTION(
        routines.getIndexByName("DelayCommand"), 2));
    program->add(Instruction(InstructionType::RETN));
    return program;
}

std::shared_ptr<Gff> savedPermanentEffect() {
    return Gff::Builder()
        .type(0x1111)
        .field(Gff::Field::newDword64("Id", 10))
        .field(Gff::Field::newWord("Type", 68))
        .field(Gff::Field::newWord(
            "SubType", static_cast<uint16_t>(DurationType::Permanent)))
        .field(Gff::Field::newDword(
            "CreatorId", kSavedEffectInvalidObjectId))
        .build();
}

std::shared_ptr<Gff> savedWaitAction() {
    auto seconds = Gff::Builder()
                       .type(1)
                       .field(Gff::Field::newDword("Type", 2))
                       .field(Gff::Field::newFloat("Value", 1.0f))
                       .build();
    return Gff::Builder()
        .type(0)
        .field(Gff::Field::newDword("ActionId", 30))
        .field(Gff::Field::newWord("GroupActionId", 7))
        .field(Gff::Field::newWord("NumParams", 1))
        .field(Gff::Field::newList("Paramaters", {seconds}))
        .build();
}

/**
 * What a module's authored entry hooks observe when the world is built.
 *
 * Mod_OnModLoad and the area's OnEnter are what content uses to set a module
 * up for the party arriving. Reone used to skip both whenever the module came
 * from persisted state, so revisiting a module left that authored work undone.
 * They run on every entry, and each reports whether the world it is being
 * built into came off disk.
 */
struct EntryLifecycleFixture : TestWithParam<GameID> {
    void SetUp() override {
        // These tests are about which scripts a load dispatches, not about
        // what it draws. The engine fixture is shared, so the render setting
        // is put back the way it was found.
        sceneRenderWas = engine.options().graphics.sceneRender;
        engine.options().graphics.sceneRender = false;

        // testEngine() is shared by the whole binary: teach it defaults rather
        // than re-initializing mocks other suites already depend on.
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sharedSceneGraph()));
        candidateRoomNode = std::make_shared<scene::WalkmeshSceneNode>(
            candidateRoomWalkmesh, sharedSceneGraph(), engine.services().graphics, engine.services().audio, engine.services().resource);
        candidateRoomNode->setUser(candidateRoom);
        // Another suite may have had the shared engine serve a graph of its own.
        ON_CALL(servedSceneGraph(), findRoomWalkmesh(_))
            .WillByDefault(Return(candidateRoomNode));
        ON_CALL(servedSceneGraph(), findRoomFace(_, _, _))
            .WillByDefault(Invoke([](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
                return std::optional<scene::RoomFace>(scene::RoomFace {0, position.z, glm::vec3(0.0f, 0.0f, 1.0f)});
            }));
        EXPECT_CALL(engine.resourceModule().strings(), getText(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::string {}));

        game = std::make_unique<Game>(
            GetParam(), "", engine.options(), engine.services(), console);
        // A failed load lands on the main menu.
        TestGameModule::installMainMenu(*game);
        routines = std::make_unique<Routines>(
            GetParam(), game.get(), &engine.services());
        routines->init();

        // The load reaches presentation state the game owns, such as the
        // area map, so the game needs its local services standing up.
        TestGameModule::initSnapshotLocalServices(*game);

        // Start with no module loaded, which is what entering the first
        // module of a session actually is. That keeps the source-module
        // snapshot the transition path performs out of these tests, which are
        // about the destination's authored hooks.
        player = game->newCreature();
        game->party().addMember(kNpcPlayer, player);
        game->party().setPlayer(player);
        game->party().setActualPlayer(player);
        TestGameModule::setRuntimeSessionPlayable(*game, true);

        auto &director = engine.resourceModule().director();
        EXPECT_CALL(director, committedSaveWorkingState())
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this]() { return committed; }));
        EXPECT_CALL(director, saveSlotDescriptor())
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this]() { return sourceSlot; }));
        EXPECT_CALL(director, adoptSaveWorkingState(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](auto state) { committed = std::move(state); }));
        // A companion following the party is made again from the roster
        // record it was saved to, which reads its appearance.
        EXPECT_CALL(director, findSaveWorking(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const ResourceId &id) { return committed->find(id); }));
        TwoDA::Builder appearances;
        appearances.columns({"modeltype"});
        appearances.row({"S"});
        EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(appearances.build())));
        EXPECT_CALL(director, saveNames())
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::set<std::string> {}));

        // The area builds its cameras while loading, and each needs a real
        // scene node behind it.
        ON_CALL(sharedSceneGraph(), newCamera())
            .WillByDefault(Invoke([this]() {
                auto node = std::make_shared<scene::CameraSceneNode>(
                    sharedSceneGraph(),
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                cameraNodes.push_back(node);
                return node;
            }));

        // The area needs a layout to load at all. An empty one is enough:
        // these tests are about scripts, not rooms.
        EXPECT_CALL(engine.resourceModule().layouts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &)
                                       -> std::shared_ptr<Layout> { return emptyLayout; }));

        // Every script the load reaches is recorded with the answer routine 251
        // would have given at that moment. Returning nothing keeps the run a
        // dispatch observation: ScriptRunner treats a missing program as a
        // script that did nothing.
        EXPECT_CALL(engine.resourceModule().scripts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &resRef)
                                       -> std::shared_ptr<ScriptProgram> {
                dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
                return nullptr;
            }));
    }

    /** Serve the destination module's IFO, ARE and GIT. */
    void serveModule(bool savedModuleSnapshot) {
        auto ifo = Gff::Builder()
                       .field(Gff::Field::newResRef("Mod_Entry_Area", kEntryArea))
                       .field(Gff::Field::newCExoString("Mod_OnModLoad", kOnLoadScript))
                       .field(Gff::Field::newByte("Mod_IsSaveGame", savedModuleSnapshot ? 1 : 0));
        if (savedModuleSnapshot) {
            auto area = Gff::Builder()
                            .field(Gff::Field::newResRef("Area_Name", kEntryArea))
                            .field(Gff::Field::newDword("ObjectId", 1000))
                            .build();
            ifo.field(Gff::Field::newList("Mod_Area_list", {area}));
        }
        moduleIfo = ifo.build();
        areaAre = Gff::Builder()
                      .field(Gff::Field::newCExoString("OnEnter", kOnEnterScript))
                      .build();
        areaGit = Gff::Builder().build();

        auto &director = engine.resourceModule().director();
        EXPECT_CALL(director, prepareModuleLoad("module_b", _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](
                                       const std::string &name,
                                       std::shared_ptr<const SaveWorkingState>) {
                return PreparedModuleLoadTestFactory::validated(
                    name, moduleIfo, areaAre, areaGit);
            }));
        EXPECT_CALL(director, commitModuleLoad(_))
            .Times(AnyNumber());

        auto &gffs = engine.resourceModule().gffs();
        EXPECT_CALL(gffs, get(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &key, ResType type)
                                       -> std::shared_ptr<Gff> {
                if (type == ResType::Ifo) {
                    return moduleIfo;
                }
                if (type == ResType::Are) {
                    return areaAre;
                }
                if (type == ResType::Git) {
                    return areaGit;
                }
                return nullptr;
            }));
    }

    /** Serve a module whose area was saved with its restrict mode on and transit disabled. */
    void serveRestrictedModule() {
        serveModule(/*savedModuleSnapshot=*/true);
        auto properties = Gff::Builder()
                              .field(Gff::Field::newByte("RestrictMode", 1))
                              .field(Gff::Field::newByte("DisableTransit", 1))
                              .build();
        areaGit = Gff::Builder()
                      .field(Gff::Field::newStruct("AreaProperties", properties))
                      .build();
    }

    /** How many times the load asked for a given authored hook. */
    int dispatchCount(const std::string &resRef) const {
        return static_cast<int>(std::count_if(
            dispatched.begin(), dispatched.end(),
            [&resRef](const auto &entry) { return entry.first == resRef; }));
    }

    /** What routine 251 would have answered inside that hook. */
    std::optional<bool> observedDuring(const std::string &resRef) const {
        for (const auto &entry : dispatched) {
            if (entry.first == resRef) {
                return entry.second;
            }
        }
        return std::nullopt;
    }

    static NiceMock<scene::MockSceneGraph> &sharedSceneGraph() {
        static NiceMock<scene::MockSceneGraph> graph;
        return graph;
    }

    scene::MockSceneGraph &servedSceneGraph() {
        return static_cast<scene::MockSceneGraph &>(engine.sceneModule().graphs().get(kSceneMain));
    }

    void TearDown() override {
        // The room goes with the fixture, the graph stays.
        ON_CALL(servedSceneGraph(), findRoomWalkmesh(_)).WillByDefault(Return(nullptr));
        ON_CALL(servedSceneGraph(), findRoomFace(_, _, _)).WillByDefault(Return(std::nullopt));
        engine.options().graphics.sceneRender = sceneRenderWas;
    }

    TestEngine &engine {testEngine()};
    bool sceneRenderWas {true};
    StubConsole console;
    std::unique_ptr<Game> game;
    std::unique_ptr<Routines> routines;
    std::shared_ptr<Creature> player;
    Room candidateRoom {"candidate", glm::vec3(0.0f), nullptr, nullptr};
    std::shared_ptr<graphics::Walkmesh> candidateRoomWalkmesh {std::make_shared<graphics::Walkmesh>()};
    std::shared_ptr<scene::WalkmeshSceneNode> candidateRoomNode;
    std::vector<std::shared_ptr<scene::CameraSceneNode>> cameraNodes;
    std::shared_ptr<Layout> emptyLayout {std::make_shared<Layout>()};
    std::shared_ptr<Gff> moduleIfo;
    std::shared_ptr<Gff> areaAre;
    std::shared_ptr<Gff> areaGit;
    std::shared_ptr<const SaveWorkingState> committed {
        std::make_shared<const SaveWorkingState>()};
    SaveSlotDescriptor sourceSlot;
    std::vector<std::pair<std::string, bool>> dispatched;
};

} // namespace

size_t reone::game::TestGameModule::delayedActionCount(const Object &object) {
    // Delayed commands are pending module events that run as their owner.
    auto module = object._game.module();
    if (!module) {
        return 0;
    }
    size_t count = 0;
    for (const auto &[index, pending] : module->_pendingSavedEvents) {
        if (pending.command && pending.record.object.boundObject().get() == &object) {
            ++count;
        }
    }
    return count;
}

bool reone::game::TestGameModule::loadEntryAutosave(Game &game, const std::string &module) {
    auto prepared = game.prepareDestinationModule(
        module,
        /*initialSaveRestore=*/true,
        game._services.resource.director.committedSaveWorkingState());
    prepared.placesPartyAtEntry = true;
    return game.loadPreparedModule(
        std::move(prepared),
        "",
        /*initialSaveRestore=*/true,
        /*resourcesCommitted=*/false);
}

// Entering a module for the first time runs both authored hooks, and neither
// is looking at a restored world.
TEST_P(EntryLifecycleFixture, a_fresh_entry_runs_both_hooks_outside_a_restore) {
    serveModule(/*savedModuleSnapshot=*/false);

    game->loadModule("module_b");
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    EXPECT_EQ(1, dispatchCount(kOnLoadScript));
    EXPECT_EQ(1, dispatchCount(kOnEnterScript));
    EXPECT_THAT(observedDuring(kOnLoadScript), Optional(false));
    EXPECT_THAT(observedDuring(kOnEnterScript), Optional(false));
}

// A load shows frames as it goes, and showing them runs no authored hook a
// second time.
TEST_P(EntryLifecycleFixture, a_load_shows_frames_and_still_runs_each_hook_once) {
    serveModule(/*savedModuleSnapshot=*/false);
    int frames = 0;
    game->setLoadFramePump([&frames]() {
        ++frames;
        return true;
    });

    ASSERT_TRUE(game->loadModule("module_b"));
    game->module()->update(0.0f);

    // At least the first, the middle and the last; a slow run shows more.
    EXPECT_GE(frames, 3);
    EXPECT_EQ(1, dispatchCount(kOnLoadScript));
    EXPECT_EQ(1, dispatchCount(kOnEnterScript));
}

// Quitting as the loading screen comes up gives the load up before anything is
// committed, and the game stays where it was.
TEST_P(EntryLifecycleFixture, quitting_as_a_load_starts_gives_it_up_uncommitted) {
    serveModule(/*savedModuleSnapshot=*/false);
    EXPECT_CALL(engine.resourceModule().director(), commitModuleLoad(_)).Times(0);
    const auto screenBefore = game->currentScreen();
    game->setLoadFramePump([]() { return false; });

    EXPECT_FALSE(game->loadModule("module_b"));
    EXPECT_FALSE(game->module());
    EXPECT_EQ(screenBefore, game->currentScreen());
}

// Quitting part-way through a load gives it up at that frame: what was
// committed is retired as after a failed load, and no authored hook runs.
TEST_P(EntryLifecycleFixture, quitting_part_way_through_a_load_retires_it) {
    serveModule(/*savedModuleSnapshot=*/false);
    int frames = 0;
    game->setLoadFramePump([&frames]() { return ++frames < 2; });

    EXPECT_FALSE(game->loadModule("module_b"));
    EXPECT_FALSE(game->module());
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_EQ(0, dispatchCount(kOnLoadScript));
    EXPECT_EQ(0, dispatchCount(kOnEnterScript));
}

// Coming back to a module reone has persisted state for is still an entry, and
// the authored hooks are what make the module fit for the party arriving again.
TEST_P(EntryLifecycleFixture, revisiting_a_module_with_persisted_state_still_runs_both_hooks) {
    serveModule(/*savedModuleSnapshot=*/true);

    game->loadModule("module_b");
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    EXPECT_EQ(1, dispatchCount(kOnLoadScript))
        << "a revisit must still run the module's authored entry hook";
    EXPECT_EQ(1, dispatchCount(kOnEnterScript));
    EXPECT_THAT(observedDuring(kOnLoadScript), Optional(false))
        << "a revisit is not a save being restored";
    EXPECT_THAT(observedDuring(kOnEnterScript), Optional(false));
}

// Restoring from disk runs the same hooks. Only the area's OnEnter is told the
// module came from a save; the module's load script runs after that has cleared.
TEST_P(EntryLifecycleFixture, a_disk_restore_runs_both_hooks_and_tells_only_the_area_entry) {
    serveModule(/*savedModuleSnapshot=*/true);

    game->loadModule("module_b", "", /*initialSaveRestore=*/true);
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    EXPECT_EQ(1, dispatchCount(kOnLoadScript));
    EXPECT_EQ(1, dispatchCount(kOnEnterScript));
    EXPECT_THAT(observedDuring(kOnLoadScript), Optional(false));
    EXPECT_THAT(observedDuring(kOnEnterScript), Optional(true))
        << "the queued OnEnter reads the answer captured during the load";
}

// The answer belongs to the load. Once it is over, nothing still claims to be
// restoring.
TEST_P(EntryLifecycleFixture, the_restore_answer_does_not_outlive_the_load) {
    serveModule(/*savedModuleSnapshot=*/true);

    game->loadModule("module_b", "", /*initialSaveRestore=*/true);
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    ASSERT_THAT(observedDuring(kOnEnterScript), Optional(true));
    EXPECT_FALSE(game->isLoadingFromSaveGame());
}

TEST_P(EntryLifecycleFixture, a_save_loaded_where_it_was_made_brings_back_its_restrictions) {
    serveRestrictedModule();

    ASSERT_TRUE(game->loadModule("module_b", "", /*initialSaveRestore=*/true));

    EXPECT_EQ(1, game->module()->area()->playerRestrictMode());
    EXPECT_TRUE(game->module()->area()->isTransitDisabled());
}

// A script can restrict the area just before it sends the party elsewhere, and
// nothing lifts that when they come back.
TEST_P(EntryLifecycleFixture, an_area_entered_again_starts_without_its_saved_restrictions) {
    serveRestrictedModule();

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_EQ(0, game->module()->area()->playerRestrictMode());
    EXPECT_FALSE(game->module()->area()->isTransitDisabled());
}

TEST_P(EntryLifecycleFixture, an_entry_autosave_does_not_bring_back_saved_restrictions) {
    serveRestrictedModule();

    ASSERT_TRUE(TestGameModule::loadEntryAutosave(*game, "module_b"));

    EXPECT_EQ(0, game->module()->area()->playerRestrictMode());
    EXPECT_FALSE(game->module()->area()->isTransitDisabled());
}

// Rebuilding the party and the area's creatures must not make the module look
// entered more than once.
TEST_P(EntryLifecycleFixture, neither_hook_is_dispatched_twice) {
    serveModule(/*savedModuleSnapshot=*/true);

    game->loadModule("module_b", "", /*initialSaveRestore=*/true);
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    EXPECT_EQ(1, dispatchCount(kOnLoadScript));
    EXPECT_EQ(1, dispatchCount(kOnEnterScript));
}

// Authored entry work a revisit performs is actually observable afterwards.
// The module's OnLoad collapses the field party, and the party must really be
// collapsed.
TEST_P(EntryLifecycleFixture, authored_entry_work_on_a_revisit_takes_effect) {
    serveModule(/*savedModuleSnapshot=*/true);
    auto companion = game->newCreature();
    game->party().addAvailableMember(0, companion);
    game->party().addMember(0, companion);
    ASSERT_EQ(2, game->party().getSize());

    // Stand in for what the compiled hook does: the point is that the engine
    // dispatches it at all on a revisit, and that what it does survives the
    // rest of the load.
    EXPECT_CALL(engine.resourceModule().scripts(), get(std::string(kOnLoadScript)))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([this](const std::string &resRef)
                                   -> std::shared_ptr<ScriptProgram> {
            dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
            game->party().removeMember(0);
            return nullptr;
        }));

    game->loadModule("module_b");
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);

    ASSERT_EQ(1, dispatchCount(kOnLoadScript));
    EXPECT_EQ(1, game->party().getSize())
        << "the revisit's authored entry work must not be discarded";
}

// A restored module is still the object running its authored script. Commands
// delayed from that script belong to the module and resume with OBJECT_SELF
// resolving back to the same module object.
TEST_P(EntryLifecycleFixture, a_restored_module_owns_and_executes_its_delayed_onload_command) {
    serveModule(/*savedModuleSnapshot=*/true);
    auto program = delayedSelfMutation(*routines);
    EXPECT_CALL(engine.resourceModule().scripts(), get(std::string(kOnLoadScript)))
        .WillOnce(Invoke([this, program](const std::string &resRef) {
            dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
            return program;
        }));

    ASSERT_TRUE(game->loadModule("module_b"));

    auto restored = game->module();
    ASSERT_TRUE(restored);
    EXPECT_NE(kObjectSelf, restored->id());
    EXPECT_EQ(restored, game->getObjectById(restored->id()));
    // The load script has not run yet: it runs at the next update, together
    // with the command it delays by no time at all.
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*restored));
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*restored->area()));
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*player));
    EXPECT_FALSE(restored->getLocalBoolean(kDelayedMutationLocal));

    restored->update(0.0f);

    EXPECT_TRUE(restored->getLocalBoolean(kDelayedMutationLocal));
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*restored));
}

TEST_P(EntryLifecycleFixture, restored_runtime_state_is_visible_to_onload_and_stays_cleared) {
    serveModule(/*savedModuleSnapshot=*/true);
    auto savedRuntime = Gff::Builder()
                            .field(Gff::Field::newList(
                                "EffectList", {savedPermanentEffect()}))
                            .field(Gff::Field::newList(
                                "ActionList", {savedWaitAction()}))
                            .build();
    player->deserializeRuntimeState(
        *savedRuntime,
        SerializedIdentityContext::moduleGraph("module_b"));
    ASSERT_TRUE(player->effects().empty());
    ASSERT_TRUE(player->actions().empty());

    EXPECT_CALL(engine.resourceModule().scripts(), get(std::string(kOnLoadScript)))
        .WillOnce(Invoke([this](const std::string &resRef)
                             -> std::shared_ptr<ScriptProgram> {
            dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
            EXPECT_EQ(1u, player->effects().size());
            EXPECT_EQ(1u, player->actions().size());
            player->clearAllEffects();
            player->clearAllActions();
            return nullptr;
        }));

    ASSERT_TRUE(game->loadModule("module_b", "", /*initialSaveRestore=*/true));
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);
    EXPECT_TRUE(player->effects().empty());
    EXPECT_TRUE(player->actions().empty());
}

TEST_P(EntryLifecycleFixture, restored_runtime_state_is_visible_to_onenter) {
    serveModule(/*savedModuleSnapshot=*/true);
    auto savedRuntime = Gff::Builder()
                            .field(Gff::Field::newList(
                                "EffectList", {savedPermanentEffect()}))
                            .field(Gff::Field::newList(
                                "ActionList", {savedWaitAction()}))
                            .build();
    player->deserializeRuntimeState(
        *savedRuntime,
        SerializedIdentityContext::moduleGraph("module_b"));

    EXPECT_CALL(engine.resourceModule().scripts(), get(std::string(kOnEnterScript)))
        .WillOnce(Invoke([this](const std::string &resRef)
                             -> std::shared_ptr<ScriptProgram> {
            dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
            EXPECT_EQ(1u, player->effects().size());
            EXPECT_EQ(1u, player->actions().size());
            return nullptr;
        }));

    ASSERT_TRUE(game->loadModule("module_b", "", /*initialSaveRestore=*/true));
    // The module's load script and the player's area OnEnter are queued
    // events; both run at the next update.
    game->module()->update(0.0f);
}

// Fresh and restored entry scripts use the same caller contract. This guards
// the already-working side while the restored-world discriminator above pins
// down the regression.
TEST_P(EntryLifecycleFixture, a_fresh_module_owns_and_executes_its_delayed_onload_command) {
    serveModule(/*savedModuleSnapshot=*/false);
    auto program = delayedSelfMutation(*routines);
    EXPECT_CALL(engine.resourceModule().scripts(), get(std::string(kOnLoadScript)))
        .WillOnce(Invoke([this, program](const std::string &resRef) {
            dispatched.push_back({resRef, game->isLoadingFromSaveGame()});
            return program;
        }));

    ASSERT_TRUE(game->loadModule("module_b"));

    auto fresh = game->module();
    ASSERT_TRUE(fresh);
    EXPECT_NE(kObjectSelf, fresh->id());
    EXPECT_EQ(fresh, game->getObjectById(fresh->id()));
    // The load script has not run yet: it runs at the next update, together
    // with the command it delays by no time at all.
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*fresh));
    EXPECT_FALSE(fresh->getLocalBoolean(kDelayedMutationLocal));

    fresh->update(0.0f);

    EXPECT_TRUE(fresh->getLocalBoolean(kDelayedMutationLocal));
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*fresh));
}

TEST_P(EntryLifecycleFixture, ordinary_transition_reconstructs_party_action_queue_once) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));

    auto outgoing = game->newAction<WaitAction>(5.0f);
    player->addAction(outgoing);
    ASSERT_EQ(1u, player->actions().size());
    // Leaving a module clears the actions of every party creature that can be
    // commanded; an uncommandable one carries what it was doing.
    player->setCommandable(false);

    ASSERT_TRUE(game->loadModule("module_b"));

    ASSERT_EQ(1u, player->actions().size());
    EXPECT_TRUE(outgoing->isCancelled());
    EXPECT_NE(outgoing, player->actions().front());
    ASSERT_TRUE(player->actions().front()->originalSavedAction());
    EXPECT_EQ(30u, player->actions().front()->originalSavedAction()->actionId);

    // A second transition snapshots the reconstructed queue rather than
    // appending another copy of the first transition's record.
    ASSERT_TRUE(game->loadModule("module_b"));
    ASSERT_EQ(1u, player->actions().size());
    ASSERT_TRUE(player->actions().front()->originalSavedAction());
    EXPECT_EQ(30u, player->actions().front()->originalSavedAction()->actionId);
}

TEST_P(EntryLifecycleFixture, fade_hold_transfers_to_reconstructed_party_conversation) {
    // The update below would end the game if the party's only member were
    // down, so it stands with some vitality of its own. A creature update
    // searches for mines and regenerates.
    player->setPC(false);
    player->setMaxHitPoints(10);
    player->setCurrentHitPoints(10);
    ON_CALL(static_cast<MockSkills &>(engine.services().game.skills), get(_))
        .WillByDefault(Return(nullptr));
    ON_CALL(engine.resourceModule().twoDas(), get("regeneration"))
        .WillByDefault(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                   .columns({"label", "healthregen", "forceregen"})
                                                                   .row({"InCombat", "0.0", "0.0"})
                                                                   .row({"OutOfCombat", "0.0", "1.0"})
                                                                   .build())));
    engine.initCombatTables();
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    game->globalFade().holdForDialog();
    if (game->isTSL()) game->globalFade().lockUntilScript();
    auto wait = game->newAction<WaitAction>(5.0f);
    auto outgoing = game->newAction<StartConversationAction>(player, "fade_transfer");
    player->addAction(wait);
    player->addAction(outgoing);
    ASSERT_TRUE(game->globalFade().dialogPending());
    // Leaving a module clears the actions of every party creature that can be
    // commanded; an uncommandable one carries what it was doing.
    player->setCommandable(false);

    ASSERT_TRUE(game->loadModule("module_b"));
    ASSERT_EQ(2u, player->actions().size());
    EXPECT_TRUE(wait->isCancelled());
    EXPECT_TRUE(outgoing->isCancelled());
    auto incoming = std::dynamic_pointer_cast<StartConversationAction>(player->actions().back());
    ASSERT_TRUE(incoming);
    EXPECT_NE(outgoing, incoming);
    EXPECT_EQ(player, incoming->target());
    EXPECT_TRUE(game->globalFade().heldForDialog());
    EXPECT_TRUE(game->globalFade().dialogPending());
    EXPECT_EQ(game->isTSL(), game->globalFade().locked());

    outgoing->cancel(outgoing, *player); // source storage outlives its transfer
    game->update(.1f); // first occupancy must retain the destination's hold
    EXPECT_TRUE(game->globalFade().heldForDialog());
    EXPECT_TRUE(game->globalFade().dialogPending());
    EXPECT_FLOAT_EQ(1, game->globalFade().opacity());
    EXPECT_FALSE(incoming->isCancelled());
    EXPECT_FALSE(incoming->isCompleted());

    // Reentry reconstructs once more, without carrying a stale admission.
    ASSERT_TRUE(game->loadModule("module_b"));
    ASSERT_EQ(2u, player->actions().size());
    EXPECT_TRUE(incoming->isCancelled());
    incoming->cancel(incoming, *player);
    EXPECT_TRUE(game->globalFade().heldForDialog());
    EXPECT_TRUE(game->globalFade().dialogPending());
}

namespace {

// The real Game -> Conversation path, with GUI controls and camera
// presentation replaced.
class TransitionDialogGUI : public DialogGUI {
public:
    TransitionDialogGUI(Game &game, ServicesView &services) : DialogGUI(game, services) {
        _gui = std::make_shared<NiceMock<gui::MockGUI>>();
    }

    void update(float dt) override { Conversation::update(dt); }

private:
    void onStart() override {}
    void onFinish() override {}
    void onLoadEntry() override {}
    void onEntryEnded() override {}
    void setMessage(std::string) override {}
    void setReplyLines(std::vector<std::string>) override {}
};

} // namespace

// A module change during a conversation cuts it off: none of its participants
// is left in conversation in the next module (K1 end_m01aa, whose conversation
// a transition can leave on screen).
TEST_P(EntryLifecycleFixture, transition_during_a_conversation_releases_its_participants) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    game->openInGame();
    auto gui = std::make_unique<TransitionDialogGUI>(*game, engine.services());
    TestGameModule::setDialogGUI(*game, std::move(gui));
    auto dialog = std::make_shared<Dialog>();
    dialog->resRef = "transition_talk";
    Dialog::EntryReplyLink link;
    link.index = 0;
    dialog->startEntries.push_back(link);
    dialog->entries.resize(1);
    dialog->entries[0].text = "A valid conversation";
    dialog->entries[0].delay = 100;
    // Two replies, so the conversation opens instead of barking a one-liner.
    dialog->entries[0].replies.push_back(link);
    dialog->entries[0].replies.push_back(link);
    dialog->replies.resize(1);
    dialog->replies[0].text = "Finish";
    EXPECT_CALL(engine.resourceModule().gffs(), get("transition_talk", ResType::Dlg))
        .Times(AnyNumber())
        .WillRepeatedly(Return(Gff::Builder().build()));
    EXPECT_CALL(static_cast<resource::MockDialogs &>(engine.services().resource.dialogs), get("transition_talk"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(dialog));
    auto owner = game->newPlaceable();
    game->module()->area()->add(owner);
    game->startDialog(owner, "transition_talk", {}, player);
    ASSERT_EQ(Game::Screen::Conversation, game->currentScreen());
    ASSERT_TRUE(player->isInConversation());

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_FALSE(player->isInConversation());
    EXPECT_FALSE(game->globalFade().dialogPending());
}

TEST_P(EntryLifecycleFixture, destination_whose_preparation_went_stale_is_prepared_again_before_entry) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));

    // The engine is shared by the whole binary, so what is taught here holds
    // nothing of this test once it is over.
    auto &director = engine.resourceModule().director();
    auto preparations = std::make_shared<int>(0);
    EXPECT_CALL(director, prepareModuleLoad(testing::AnyOf("module_c", "module_d"), _))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([preparations, ifo = moduleIfo, are = areaAre, git = areaGit](
                                   const std::string &name,
                                   std::shared_ptr<const SaveWorkingState>) {
            ++*preparations;
            return PreparedModuleLoadTestFactory::validated(name, ifo, are, git);
        }));

    ASSERT_TRUE(game->loadModule("module_c"));
    EXPECT_EQ(1, *preparations);

    // Stale once, and not stale to whoever asks after that.
    *preparations = 0;
    EXPECT_CALL(director, isPreparationStale(_, _))
        .Times(AnyNumber())
        .WillRepeatedly(Return(false));
    EXPECT_CALL(director, isPreparationStale(_, _))
        .WillOnce(Return(true))
        .RetiresOnSaturation();
    ASSERT_TRUE(game->loadModule("module_d"));
    EXPECT_EQ(2, *preparations);
}

TEST_P(EntryLifecycleFixture, rejected_destination_preserves_source_fade_and_admission) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    auto outgoing = game->newAction<StartConversationAction>(player, "fade_transfer");
    player->addAction(outgoing);
    game->globalFade().holdForDialog();
    game->globalFade().request(GlobalFade::Direction::In, 3, 1);
    auto source = game->module();
    EXPECT_CALL(engine.resourceModule().director(), prepareModuleLoad("missing", _))
        .WillOnce(Throw(std::runtime_error("injected preparation failure")));

    EXPECT_FALSE(game->loadModule("missing"));
    EXPECT_EQ(source, game->module());
    EXPECT_FALSE(outgoing->isCancelled());
    EXPECT_TRUE(game->globalFade().heldForDialog());
    EXPECT_TRUE(game->globalFade().dialogPending());
    game->globalFade().update(3.5f);
    EXPECT_NEAR(.4f, game->globalFade().opacity(), .001f);
}

// A companion following the party is made again from its roster record in the
// module it arrives in, so an action aimed at the one that left has no target.
TEST_P(EntryLifecycleFixture, ordinary_transition_makes_a_following_companion_again) {
    serveModule(/*savedModuleSnapshot=*/false);
    auto companion = game->newCreature();
    ASSERT_TRUE(game->party().addAvailableMember(0, companion));
    ASSERT_TRUE(game->party().addMember(0, companion));
    ASSERT_TRUE(game->loadModule("module_b"));

    auto outgoing = game->newAction<AttackObjectAction>(companion);
    player->addAction(outgoing);
    // Leaving a module clears the actions of every party creature that can be
    // commanded; an uncommandable one carries what it was doing.
    player->setCommandable(false);

    ASSERT_TRUE(game->loadModule("module_b"));

    auto arrived = game->party().getMemberByNPC(0);
    ASSERT_TRUE(arrived);
    EXPECT_NE(companion, arrived);
    EXPECT_FALSE(game->isRuntimeObjectLive(*companion));
    EXPECT_FALSE(arrived->spawnScriptFired());
    EXPECT_TRUE(outgoing->isCancelled());
    EXPECT_TRUE(player->actions().empty());
}

TEST_P(EntryLifecycleFixture, ordinary_transition_drops_physical_feat_aimed_at_a_following_companion) {
    serveModule(/*savedModuleSnapshot=*/false);
    auto companion = game->newCreature();
    ASSERT_TRUE(game->party().addAvailableMember(0, companion));
    ASSERT_TRUE(game->party().addMember(0, companion));
    ASSERT_TRUE(game->loadModule("module_b"));

    auto outgoing = game->newAction<UseFeatAction>(
        FeatType::ImprovedPowerAttack, companion);
    player->addAction(outgoing);
    game->combat().addAction(outgoing, *player);
    ASSERT_EQ(1u, game->combat().roundCount());
    // Leaving a module clears the actions of every party creature that can be
    // commanded; an uncommandable one carries what it was doing.
    player->setCommandable(false);

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_TRUE(outgoing->isCancelled());
    EXPECT_TRUE(player->actions().empty());
    EXPECT_EQ(0u, game->combat().roundCount());
}

TEST_P(EntryLifecycleFixture, ordinary_transition_drops_outgoing_area_action_target) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    auto outgoingTarget = game->newCreature();
    game->module()->area()->add(outgoingTarget);
    auto outgoing = game->newAction<AttackObjectAction>(outgoingTarget);
    player->addAction(outgoing);
    game->combat().addAction(outgoing, *player);
    ASSERT_EQ(1u, game->combat().roundCount());

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_TRUE(outgoing->isCancelled());
    EXPECT_FALSE(game->isRuntimeObjectLive(*outgoingTarget));
    EXPECT_TRUE(player->actions().empty());
    EXPECT_EQ(0u, game->combat().roundCount());
}

TEST_P(EntryLifecycleFixture, ordinary_transition_drops_physical_feat_with_area_only_target) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    auto outgoingTarget = game->newCreature();
    game->module()->area()->add(outgoingTarget);
    auto outgoing = game->newAction<UseFeatAction>(
        FeatType::PowerAttack, outgoingTarget);
    player->addAction(outgoing);
    game->combat().addAction(outgoing, *player);
    ASSERT_EQ(1u, game->combat().roundCount());

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_TRUE(outgoing->isCancelled());
    EXPECT_FALSE(game->isRuntimeObjectLive(*outgoingTarget));
    EXPECT_TRUE(player->actions().empty());
    EXPECT_EQ(0u, game->combat().roundCount());
}

TEST_P(EntryLifecycleFixture, controlled_companion_uses_same_transition_continuity) {
    serveModule(/*savedModuleSnapshot=*/false);
    auto controlled = game->newCreature();
    ASSERT_TRUE(game->party().addAvailableMember(0, controlled));
    game->party().setControlledMember(0, controlled);
    ASSERT_EQ(controlled, game->party().player());
    ASSERT_EQ(player, game->party().actualPlayer());
    ASSERT_TRUE(game->loadModule("module_b"));

    auto outgoing = game->newAction<WaitAction>(5.0f);
    controlled->addAction(outgoing);
    // Leaving a module clears the actions of every party creature that can be
    // commanded; an uncommandable one carries what it was doing.
    controlled->setCommandable(false);

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_EQ(controlled, game->party().player());
    EXPECT_EQ(player, game->party().actualPlayer());
    ASSERT_EQ(1u, controlled->actions().size());
    EXPECT_TRUE(outgoing->isCancelled());
    ASSERT_TRUE(controlled->actions().front()->originalSavedAction());
    EXPECT_EQ(
        30u,
        controlled->actions().front()->originalSavedAction()->actionId);
}

TEST_P(EntryLifecycleFixture, k2_puppet_drops_its_actions_across_a_transition) {
    if (GetParam() != GameID::TSL) GTEST_SKIP();
    serveModule(/*savedModuleSnapshot=*/false);
    auto puppet = game->newCreature();
    ASSERT_TRUE(game->party().addAvailablePuppet(0, puppet));
    ASSERT_TRUE(game->party().addPuppet(0, puppet));
    ASSERT_TRUE(game->loadModule("module_b"));

    auto outgoing = game->newAction<WaitAction>(5.0f);
    puppet->addAction(outgoing);

    ASSERT_TRUE(game->loadModule("module_b"));

    // Leaving the module clears the puppet's actions, and a puppet the party
    // brings into an area drops its actions again.
    EXPECT_TRUE(puppet->actions().empty());
    EXPECT_TRUE(outgoing->isCancelled());
}

TEST_P(EntryLifecycleFixture, ordinary_transition_leaves_party_delay_in_the_outgoing_module) {
    serveModule(/*savedModuleSnapshot=*/false);
    ASSERT_TRUE(game->loadModule("module_b"));
    TestGameModule::setSnapshotWorldTime(*game, 3, 1200, 2);

    auto program = std::make_shared<ScriptProgram>("party_delay");
    program->add(Instruction(InstructionType::RETN));
    auto state = std::make_shared<ExecutionState>();
    state->program = std::move(program);
    state->insOffset = 13;
    state->globals = {Variable::ofInt(7)};
    auto context = std::make_shared<ExecutionContext>();
    context->savedState = std::move(state);
    player->delayAction(
        game->newAction<DoCommandAction>(std::move(context)), 2.0f);
    ASSERT_EQ(1u, TestGameModule::delayedActionCount(*player));

    ASSERT_TRUE(game->loadModule("module_b"));

    // The pending event belongs to the outgoing module's queue; nothing is
    // moved to the destination, whose only pending event is its own
    // module-loaded signal.
    EXPECT_EQ(0u, TestGameModule::delayedActionCount(*player));
    ASSERT_TRUE(game->module());
    EXPECT_EQ(1u, game->module()->pendingSavedEventCount());
}

TEST_P(EntryLifecycleFixture, failed_destination_retires_attached_session_creatures_before_teardown) {
    serveModule(/*savedModuleSnapshot=*/false);

    std::shared_ptr<Creature> controlled;
    std::shared_ptr<Creature> puppet;
    if (GetParam() == GameID::TSL) {
        controlled = game->newCreature();
        ASSERT_TRUE(game->party().addAvailableMember(0, controlled));
        game->party().setControlledMember(0, controlled);
        ASSERT_EQ(controlled, game->party().player());

        puppet = game->newCreature();
        ASSERT_TRUE(game->party().addAvailablePuppet(0, puppet));
        ASSERT_TRUE(game->party().addPuppet(0, puppet));
    }

    // The module's load script and the player's area OnEnter are queued
    // events, and creation scripts run at the first update, so no authored
    // script runs inside the load once the party is placed. Fail the load
    // after placement where the third-person camera turns to the leader:
    // the first wall test the camera makes once the destination module is
    // published with the leader in its area, however many lines a placement
    // tests. The failure goes to whichever scene graph the shared engine
    // serves, which outlives this test: it is armed only until it fires or
    // the test ends, and the graph then answers as it did before.
    auto expectedLeader = game->party().player();
    std::shared_ptr<Area> failedArea;
    std::shared_ptr<Trigger> failedTrigger;
    auto armed = std::make_shared<bool>(true);
    struct Disarm {
        std::shared_ptr<bool> armed;
        ~Disarm() { *armed = false; }
    } disarm {armed};
    auto &graph = servedSceneGraph();
    EXPECT_CALL(graph, testCameraLine(_, _, _))
        .Times(AtLeast(1))
        .WillRepeatedly(Invoke([this, armed, &failedArea, &failedTrigger,
                                leaderRef = std::weak_ptr<Creature>(expectedLeader),
                                puppetRef = std::weak_ptr<Creature>(puppet)](
                                   const glm::vec3 &, const glm::vec3 &, scene::Collision &)
                                   -> bool {
            if (!*armed) {
                return false;
            }
            auto leader = leaderRef.lock();
            auto module = game->module();
            if (!leader || !module || !module->area()) {
                return false;
            }
            const auto &placed = module->area()->getObjectsByType(ObjectType::Creature);
            if (std::find(placed.begin(), placed.end(), leader) == placed.end()) {
                return false;
            }
            *armed = false;
            failedArea = module->area();
            TestGameModule::setAreaRuntimePath(
                *leader, failedArea->pathfinder());
            failedTrigger = game->newTrigger();
            failedArea->add(failedTrigger);
            failedTrigger->addTenant(leader);
            if (auto placedPuppet = puppetRef.lock()) {
                TestGameModule::setAreaRuntimePath(
                    *placedPuppet, failedArea->pathfinder());
                failedTrigger->addTenant(placedPuppet);
            }
            throw std::runtime_error("injected post-placement failure");
        }));

    ASSERT_FALSE(game->loadModule("module_b"));
    ASSERT_TRUE(failedArea);
    ASSERT_TRUE(failedTrigger);
    EXPECT_FALSE(game->module());
    EXPECT_EQ(nullptr, expectedLeader->room());
    EXPECT_FALSE(candidateRoom.tenants().count(expectedLeader.get()));
    EXPECT_FALSE(TestGameModule::hasAreaRuntimePath(*expectedLeader));
    EXPECT_FALSE(failedTrigger->isTenant(expectedLeader));
    const auto &creatures = failedArea->getObjectsByType(ObjectType::Creature);
    EXPECT_EQ(creatures.end(), std::find(creatures.begin(), creatures.end(), expectedLeader));
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_FALSE(game->party().player());
    EXPECT_FALSE(game->isRuntimeObjectLive(*expectedLeader));
    EXPECT_FALSE(game->getObjectById(expectedLeader->id()));

    if (controlled) {
        EXPECT_FALSE(game->party().rosterCreature({RosterKind::Npc, 0}));
        EXPECT_EQ(nullptr, player->room())
            << "the parked canonical PC was never attached to the candidate";
    }
    if (puppet) {
        EXPECT_EQ(nullptr, puppet->room());
        EXPECT_FALSE(candidateRoom.tenants().count(puppet.get()));
        EXPECT_FALSE(TestGameModule::hasAreaRuntimePath(*puppet));
        EXPECT_FALSE(failedTrigger->isTenant(puppet));
        EXPECT_FALSE(game->party().rosterCreature({RosterKind::Puppet, 0}));
        EXPECT_FALSE(game->isRuntimeObjectLive(*puppet));
        EXPECT_EQ(creatures.end(), std::find(creatures.begin(), creatures.end(), puppet));
    }

    // A later whole-session retirement sees already-detached objects and is
    // intentionally harmless.
    game->retireRuntimeSession();
}

TEST_P(EntryLifecycleFixture, failed_destination_before_party_placement_is_harmless) {
    serveModule(/*savedModuleSnapshot=*/false);

    // The module's load script is a queued event and no longer runs inside
    // the load. Fail the load where the leader is first landed in the
    // destination area, before any party member is attached to it: with an
    // empty instance list that is the load's first room lookup.
    std::shared_ptr<Area> failedArea;
    // The failure goes to whichever scene graph the shared engine serves;
    // afterwards the graph answers as it did before.
    auto &graph = servedSceneGraph();
    EXPECT_CALL(graph, findRoomWalkmesh(_))
        .WillOnce(Invoke([this, &failedArea](const glm::vec3 &) -> std::shared_ptr<scene::WalkmeshSceneNode> {
            failedArea = game->module()->area();
            throw std::runtime_error("injected pre-placement failure");
        }))
        .WillRepeatedly(DoDefault());

    ASSERT_FALSE(game->loadModule("module_b"));
    ASSERT_TRUE(failedArea);
    EXPECT_FALSE(game->module());
    EXPECT_EQ(nullptr, player->room());
    EXPECT_FALSE(candidateRoom.tenants().count(player.get()));
    EXPECT_TRUE(failedArea->getObjectsByType(ObjectType::Creature).empty());
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_FALSE(game->party().player());
    EXPECT_FALSE(game->isRuntimeObjectLive(*player));
    EXPECT_FALSE(game->getObjectById(player->id()));
}

// Session restoration, saved-world identity and placement are independent.
TEST(EntryLifecycleContexts, restoration_predicates_are_orthogonal) {
    EXPECT_FALSE(restoresSavedWorld(ModuleLoadContext::FreshModule));
    EXPECT_FALSE(restoresSavedWorld(ModuleLoadContext::InitialTemplateRestore));
    EXPECT_TRUE(restoresSavedWorld(ModuleLoadContext::SavedModuleTransition));
    EXPECT_TRUE(restoresSavedWorld(ModuleLoadContext::InitialSaveRestore));

    EXPECT_FALSE(restoresSavedSession(ModuleLoadContext::FreshModule));
    EXPECT_FALSE(restoresSavedSession(ModuleLoadContext::SavedModuleTransition));
    EXPECT_TRUE(restoresSavedSession(ModuleLoadContext::InitialTemplateRestore));
    EXPECT_TRUE(restoresSavedSession(ModuleLoadContext::InitialSaveRestore));

    EXPECT_FALSE(preservesSavedPlacement(ModuleLoadContext::FreshModule));
    EXPECT_FALSE(preservesSavedPlacement(ModuleLoadContext::InitialTemplateRestore));
    EXPECT_FALSE(preservesSavedPlacement(ModuleLoadContext::SavedModuleTransition));
    EXPECT_TRUE(preservesSavedPlacement(ModuleLoadContext::InitialSaveRestore));
}

// A game made to keep its resources through one load. The engine is every
// test's: what its providers were asked before is forgotten, and the window
// put back.
struct RetiringEntryLifecycleFixture : EntryLifecycleFixture {
    void SetUp() override {
        _window = engine.options().game.resourceWindow;
        engine.options().game.resourceWindow = 1;
        EntryLifecycleFixture::SetUp();
        forgetWhatWasAsked(engine);
    }

    void TearDown() override {
        EntryLifecycleFixture::TearDown();
        engine.options().game.resourceWindow = _window;
    }

    int _window {0};

    static void forgetWhatWasAsked(TestEngine &engine) {
        auto &models = engine.resourceModule().models();
        auto &textures = engine.resourceModule().textures();
        models.demandTimes.clear();
        models.retiredBefore.clear();
        textures.demandTimes.clear();
        textures.retiredBefore.clear();
    }
};

// A load asks for its models and textures at the time it will complete at.
// The frames after it take turns at letting go of what is kept, until the
// sweep it made due is over; nothing is looked at again before another load
// completes.
TEST_P(RetiringEntryLifecycleFixture, a_completed_load_moves_the_time_resources_are_asked_at_and_the_frames_after_it_retire) {
    using Times = std::vector<resource::DemandTime>;
    auto &models = engine.resourceModule().models();
    auto &textures = engine.resourceModule().textures();
    serveModule(/*savedModuleSnapshot=*/false);
    game->framePresented();
    EXPECT_TRUE(models.retiredBefore.empty()) << "no load has completed";
    // The frames a load presents itself come while it is pending.
    int loadFrames = 0;
    resource::DemandTime loadTime = 1;
    size_t turnsBefore = 0;
    game->setLoadFramePump([&]() {
        ++loadFrames;
        EXPECT_EQ(loadTime, models.demandTimes.back());
        EXPECT_TRUE(game->isTransitionPending());
        game->framePresented();
        EXPECT_EQ(turnsBefore, models.retiredBefore.size()) << "no turn is taken while a load is pending";
        return true;
    });

    ASSERT_TRUE(game->loadModule("module_b"));

    EXPECT_GT(loadFrames, 0);
    EXPECT_EQ((Times {1, 1}), models.demandTimes) << "play asks at the time of the load that led to it";
    EXPECT_EQ((Times {1, 1}), textures.demandTimes);
    EXPECT_TRUE(models.retiredBefore.empty()) << "not while the load is pending, nor as it completes";

    game->framePresented();
    EXPECT_TRUE(models.retiredBefore.empty()) << "nor after the frame it completed in";
    game->framePresented();
    EXPECT_EQ(Times {1}, models.retiredBefore) << "with a window of one, what was last asked for before the load";
    // The textures have their turn in that frame, or in the next if the
    // models' took the time there was.
    game->framePresented();
    game->framePresented();
    EXPECT_EQ(Times {1}, textures.retiredBefore);
    EXPECT_EQ(1u, models.retiredBefore.size()) << "the sweep is over until the next load completes";

    loadTime = 2;
    turnsBefore = 1;
    ASSERT_TRUE(game->loadModule("module_b"));
    game->framePresented();
    game->framePresented();
    game->framePresented();
    EXPECT_EQ((Times {1, 1, 2, 2}), models.demandTimes);
    EXPECT_EQ((Times {1, 2}), models.retiredBefore);
    EXPECT_EQ((Times {1, 2}), textures.retiredBefore);
}

// A load given up counts for nothing: play goes on asking at the time of the
// last load to complete, and nothing is let go of for it.
TEST_P(RetiringEntryLifecycleFixture, a_load_given_up_moves_no_time_and_retires_nothing) {
    using Times = std::vector<resource::DemandTime>;
    auto &models = engine.resourceModule().models();
    serveModule(/*savedModuleSnapshot=*/false);
    int frames = 0;
    game->setLoadFramePump([&frames]() { return ++frames < 2; });

    ASSERT_FALSE(game->loadModule("module_b"));
    ASSERT_FALSE(game->isTransitionPending());
    EXPECT_EQ(Times {1}, models.demandTimes);
    game->framePresented();
    game->framePresented();

    EXPECT_EQ((Times {1, 0}), models.demandTimes);
    EXPECT_TRUE(models.retiredBefore.empty());
}

// A game told to keep everything lets go of nothing, however many loads
// complete.
struct KeepingEntryLifecycleFixture : RetiringEntryLifecycleFixture {
    void SetUp() override {
        _window = engine.options().game.resourceWindow;
        engine.options().game.resourceWindow = 0;
        EntryLifecycleFixture::SetUp();
        forgetWhatWasAsked(engine);
    }
};

TEST_P(KeepingEntryLifecycleFixture, a_game_given_a_window_of_none_keeps_every_resource) {
    serveModule(/*savedModuleSnapshot=*/false);

    // Frames enough after each load for a game with a window to take its
    // turns in.
    for (int i = 0; i < 6; ++i) {
        ASSERT_TRUE(game->loadModule("module_b"));
        game->framePresented();
        game->framePresented();
        game->framePresented();
    }

    EXPECT_TRUE(engine.resourceModule().models().retiredBefore.empty());
    EXPECT_TRUE(engine.resourceModule().textures().retiredBefore.empty());
}

// Unless it is told another, a game keeps what nothing uses through four
// loads.
TEST(GameOptions, should_keep_unused_resources_through_four_loads_unless_told_otherwise) {
    EXPECT_EQ(4, GameOptions().resourceWindow);
}

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    RetiringEntryLifecycleFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    KeepingEntryLifecycleFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    EntryLifecycleFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });
