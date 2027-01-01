/* Copyright (c) 2026 The reone project contributors */

#include <chrono>
#include <thread>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/archive.h"
#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/itempresentation.h"
#include "../fixtures/modelfiles.h"
#include "../fixtures/scene.h"
#include "../fixtures/system.h"

#include "reone/game/action/wait.h"
#include "reone/game/game.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/graphics/format/tgareader.h"
#include "reone/graphics/model.h"
#include "reone/graphics/options.h"
#include "reone/resource/2da.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/gffwriter.h"
#include "reone/resource/layout.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/replacements.h"
#include "reone/resource/saveworkingstate.h"
#include "reone/scene/node/camera.h"
#include "reone/system/jobs.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

TEST(SaveScreenshot, center_crops_resamples_and_preserves_orientation_and_channels) {
    ByteBuffer rgba(4u * 2u * 4u, 0);
    auto pixel = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        size_t offset = static_cast<size_t>(y * 4 + x) * 4;
        rgba[offset] = static_cast<char>(r);
        rgba[offset + 1] = static_cast<char>(g);
        rgba[offset + 2] = static_cast<char>(b);
        rgba[offset + 3] = static_cast<char>(0x7f);
    };
    // The one-pixel side columns are cropped. Rows use OpenGL bottom-left order.
    pixel(1, 0, 255, 0, 0);   // bottom-left red
    pixel(2, 0, 0, 255, 0);   // bottom-right green
    pixel(1, 1, 0, 0, 255);   // top-left blue
    pixel(2, 1, 255, 255, 0); // top-right yellow

    auto encoded = encodeSaveScreenshot(4, 2, graphics::PixelFormat::RGBA8, rgba);

    ASSERT_EQ(encoded.size(), 18u + 256u * 256u * 3u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[12]), 0u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[13]), 1u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[14]), 0u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[15]), 1u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[16]), 24u);
    EXPECT_EQ(static_cast<uint8_t>(encoded[17]) & 0x20u, 0u);

    MemoryInputStream input(encoded);
    graphics::TgaReader reader(input, "save_preview", graphics::TextureUsage::Default);
    reader.load();
    auto texture = reader.texture();
    ASSERT_TRUE(texture);
    ASSERT_EQ(texture->width(), 256);
    ASSERT_EQ(texture->height(), 256);
    const auto &bgr = *texture->layers().front().pixels;
    auto expectBgr = [&](int x, int y, uint8_t b, uint8_t g, uint8_t r) {
        size_t offset = static_cast<size_t>(y * 256 + x) * 3;
        EXPECT_EQ(static_cast<uint8_t>(bgr[offset]), b);
        EXPECT_EQ(static_cast<uint8_t>(bgr[offset + 1]), g);
        EXPECT_EQ(static_cast<uint8_t>(bgr[offset + 2]), r);
    };
    expectBgr(0, 0, 0, 0, 255);
    expectBgr(255, 0, 0, 255, 0);
    expectBgr(0, 255, 255, 0, 0);
    expectBgr(255, 255, 0, 255, 255);
}

TEST(SaveScreenshot, rejects_missing_malformed_and_unsupported_sources) {
    EXPECT_THROW(
        encodeSaveScreenshot(0, 2, graphics::PixelFormat::RGBA8, {}),
        ValidationException);
    EXPECT_THROW(
        encodeSaveScreenshot(2, 2, graphics::PixelFormat::RGBA8, ByteBuffer(15)),
        ValidationException);
    EXPECT_THROW(
        encodeSaveScreenshot(2, 2, graphics::PixelFormat::R8, ByteBuffer(4)),
        ValidationException);
}

void reone::game::TestGameModule::configureSaveOrchestration(
    Game &game, SaveOrchestrationSeams seams) {
    game._saveSeams = std::move(seams);
}

void reone::game::TestGameModule::setPortraitRow(Creature &creature, const Portrait &row) {
    creature._portraitRow = row;
}

void reone::game::TestGameModule::processPendingSave(Game &game) {
    game.processPendingSave();
}

LoadScreenHints &reone::game::TestGameModule::loadScreenHints(Game &game) {
    return game._loadScreenHints;
}

std::shared_ptr<const SaveWorkingState>
reone::game::TestGameModule::prepareCurrentModuleWorkingState(
    Game &game, const std::string &destination) {
    return game.prepareCurrentModuleWorkingState(destination);
}

void reone::game::TestGameModule::setSnapshotModuleName(
    Game &game, std::string name) {
    game._module->_name = std::move(name);
}

void reone::game::TestGameModule::setEstimatedSaveSize(Game &game, uint64_t size) {
    game._estimatedSaveSize = size;
}

bool reone::game::TestGameModule::hasPendingSave(const Game &game) {
    return game._pendingSave.has_value();
}

void reone::game::TestGameModule::setRuntimeSessionPlayable(
    Game &game, bool playable) {
    game._runtimeSessionPlayable = playable;
}

void reone::game::TestGameModule::clearSnapshotModule(Game &game) {
    game._module.reset();
}

void reone::game::TestGameModule::clearSnapshotArea(Game &game) {
    game._module->_area.reset();
}

void reone::game::TestGameModule::clearSnapshotPlayers(Game &game) {
    game._party.setPlayer(nullptr);
    game._party.setActualPlayer(nullptr);
}

void reone::game::TestGameModule::setTransitionInProgress(
    Game &game, bool inProgress) {
    game._transitionInProgress = inProgress;
}

int reone::game::TestGameModule::loadFrames(const Game &game) {
    return game._loadFrames;
}

std::chrono::steady_clock::duration reone::game::TestGameModule::longestLoadGap(const Game &game) {
    return game._longestLoadGap;
}

void reone::game::TestGameModule::retireActiveModule(Game &game) {
    game.retireActiveModuleRuntime();
}

void reone::game::TestGameModule::setSaveInProgress(
    Game &game, bool inProgress) {
    game._saveInProgress = inProgress;
}

void reone::game::TestGameModule::inspectPreparedSaveLoad(
    Game &game,
    const SaveSlotDescriptor &slot,
    int &context,
    std::string &playerTag,
    bool &playerHasObjectId,
    std::string &startWaypoint,
    uint32_t &pauseDay,
    uint32_t &pauseTime) {
    auto prepared = game.prepareSaveLoad(slot);
    context = static_cast<int>(prepared.destination.context);
    const auto &players = prepared.playerInfo->getList("Mod_PlayerList");
    playerTag = players.front()->getString("Tag");
    playerHasObjectId = players.front()->has("ObjectId");
    startWaypoint = prepared.autosave->startWaypoint;
    pauseDay = prepared.autosave->pauseDay;
    pauseTime = prepared.autosave->pauseTime;
}

namespace {

ModuleSnapshotResult moduleSnapshot(
    const std::string &group, uint8_t payload = 1) {
    SavedModuleSnapshot snapshot;
    snapshot.target = {group, ResType::Sav};
    snapshot.archiveBytes = {static_cast<char>(payload)};
    ModuleSnapshotResult result;
    result.snapshot = std::move(snapshot);
    return result;
}

SaveWideSnapshotResult saveWideSnapshot(
    const std::string &module = "module_a") {
    SaveWideSnapshot snapshot;
    snapshot.moduleName = module;
    snapshot.areaName = module;
    SaveWideSnapshotResult result;
    result.snapshot = std::move(snapshot);
    return result;
}

struct SaveFixture : Test {
    void SetUp() override {
        engine.init();
        // A save shows the module's load screen; these tests are about what a
        // save and a load do, not what they draw: the fixture has no scene to
        // render.
        engine.options().graphics.sceneRender = false;
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        portraitRows.push_back({"po_live_player", 0, -1, -1, true, 0});
        EXPECT_CALL(engine.gameModule().portraits(), portraits())
            .Times(AnyNumber())
            .WillRepeatedly(ReturnRef(portraitRows));
        game = std::make_unique<Game>(
            GameID::KotOR, root.path, engine.options(), engine.services(), console);
        // A failed load lands on the main menu.
        TestGameModule::installMainMenu(*game);
        area = game->newArea();
        // A game update frames the area's third-person camera, so the area has
        // its cameras, each with a scene node.
        ON_CALL(sceneGraph, newCamera()).WillByDefault(Invoke([this]() {
            return std::make_shared<scene::CameraSceneNode>(
                sceneGraph, engine.services().graphics, engine.services().audio, engine.services().resource);
        }));
        area->initCameras(glm::vec3(0.0f), 0.0f);
        player = game->newCreature();
        TestGameModule::setPortraitRow(*player, portraitRows.front());
        TestGameModule::configureModuleSnapshot(
            *game, area, player, "module_a", "module_a");

        committed = std::make_shared<const SaveWorkingState>();
        auto &director = engine.resourceModule().director();
        EXPECT_CALL(director, committedSaveWorkingState())
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this]() { return committed; }));
        EXPECT_CALL(director, saveSlotDescriptor())
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this]() { return sourceSlot; }));
        EXPECT_CALL(director, adoptSaveWorkingState(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](auto state) {
                ++workingAdoptions;
                committed = std::move(state);
            }));
        EXPECT_CALL(director, adoptPublishedSave(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](auto descriptor, auto state) {
                ++publishedAdoptions;
                sourceSlot = std::move(descriptor);
                committed = std::move(state);
            }));
        EXPECT_CALL(director, saveNames())
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::set<std::string> {}));

        destinationIfo = Gff::Builder()
                             .field(Gff::Field::newResRef(
                                 "Mod_Entry_Area", "area_b"))
                             .build();
        destinationAre = Gff::Builder().build();
        destinationGit = Gff::Builder().build();
        EXPECT_CALL(director, prepareModuleLoad(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](
                                       const std::string &name,
                                       std::shared_ptr<const SaveWorkingState>) {
                return PreparedModuleLoadTestFactory::validated(
                    name, destinationIfo, destinationAre, destinationGit);
            }));

        SaveOrchestrationSeams seams;
        seams.captureModule = [this](const Game &, const std::string &group) {
            capturedGroups.push_back(group);
            return moduleSnapshot(group, ++snapshotSequence);
        };
        seams.captureSaveWide = [this](const Game &, SaveMetadataInput metadata) {
            capturedMetadata.push_back(std::move(metadata));
            return saveWideSnapshot(game->module()->name());
        };
        seams.captureScreenshot = [this]() -> std::optional<ByteBuffer> {
            ++screenshotCaptures;
            return ByteBuffer {9, 8, 7};
        };
        seams.timestamp = []() { return 130950622286030000ULL; };
        seams.terminalResult = [this](const SaveRequest &request,
                                      const SaveResult &result) {
            terminalRequests.push_back(request);
            terminalResults.push_back(result);
        };
        seams.publish = [this](SaveSlotPackageInput input) {
            packageCommitted.push_back(input.committedWorkingState);
            packageParsed.push_back(input.parsedWorkingState);
            packageTargets.push_back(input.target);
            packageScreenshots.push_back(std::move(input.screenshot));
            packageLoosePassthrough.push_back(std::move(input.loosePassthrough));
            SaveSlotPublishResult result;
            if (publicationFailure) {
                result.error = SaveSlotPublishError::TransactionFailure;
                result.message = "injected publication failure";
                return result;
            }
            result.publishedSlot = input.target;
            result.committedWorkingState =
                std::make_shared<const SaveWorkingState>();
            result.durable = true;
            result.cleanupPending = cleanupPending;
            result.error = cleanupPending ? SaveSlotPublishError::CleanupFailure
                                          : SaveSlotPublishError::None;
            result.message = cleanupPending ? "cleanup pending" : "published";
            return result;
        };
        TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    }

    test::TmpDir root {"reone_save_coordinator_save_orchestration"};
    TestEngine engine;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> player;
    std::shared_ptr<const SaveWorkingState> committed;
    std::optional<SaveSlotDescriptor> sourceSlot;
    std::vector<std::string> capturedGroups;
    std::vector<SaveMetadataInput> capturedMetadata;
    std::vector<std::shared_ptr<const SaveWorkingState>> packageCommitted;
    std::vector<std::shared_ptr<const SaveWorkingState>> packageParsed;
    std::vector<SaveSlotDescriptor> packageTargets;
    std::vector<std::optional<ByteBuffer>> packageScreenshots;
    std::vector<std::map<std::string, ByteBuffer>> packageLoosePassthrough;
    std::vector<Portrait> portraitRows;
    std::vector<SaveRequest> terminalRequests;
    std::vector<SaveResult> terminalResults;
    int workingAdoptions {0};
    int publishedAdoptions {0};
    int screenshotCaptures {0};
    uint8_t snapshotSequence {0};
    bool publicationFailure {false};
    bool cleanupPending {false};
    std::shared_ptr<Gff> destinationIfo;
    std::shared_ptr<Gff> destinationAre;
    std::shared_ptr<Gff> destinationGit;
};

TEST_F(SaveFixture, first_unsaved_manual_save_is_deferred_and_adopted_without_reload) {
    auto module = game->module();
    auto playerBefore = game->party().actualPlayer();

    auto accepted = game->requestManualSave(42, "First Save");

    EXPECT_EQ(SaveStatus::Accepted, accepted.status);
    EXPECT_TRUE(TestGameModule::hasPendingSave(*game));
    EXPECT_EQ(0, publishedAdoptions);

    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::DurableSuccess, game->lastSaveResult()->status);
    EXPECT_EQ(1, publishedAdoptions);
    ASSERT_EQ(1, packageTargets.size());
    EXPECT_EQ(root.path / "saves" / "000042 - Game41",
              packageTargets[0].directory);
    ASSERT_EQ(1, capturedMetadata.size());
    EXPECT_EQ("First Save", capturedMetadata[0].displayName);
    EXPECT_EQ(42u, capturedMetadata[0].saveNumber);
    EXPECT_EQ(130950622286030000ULL, capturedMetadata[0].timestamp);
    EXPECT_EQ("po_live_player", capturedMetadata[0].portraits[0]);
    ASSERT_EQ(1, packageScreenshots.size());
    EXPECT_EQ((ByteBuffer {9, 8, 7}), *packageScreenshots[0]);
    EXPECT_EQ(module, game->module());
    EXPECT_EQ(playerBefore, game->party().actualPlayer());
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(accepted.requestId, terminalResults[0].requestId);
    EXPECT_EQ(42u, terminalResults[0].slot);
}

TEST_F(SaveFixture, a_save_shows_only_the_party_it_has_now) {
    // The game was loaded from a save that showed two companions, who have
    // since left the party.
    auto nfo = Gff::Builder()
                   .field(Gff::Field::newResRef("PORTRAIT0", "po_old_player"))
                   .field(Gff::Field::newResRef("PORTRAIT1", "po_old_companion1"))
                   .field(Gff::Field::newResRef("PORTRAIT2", "po_old_companion2"))
                   .field(Gff::Field::newByte("LIVECONTENT", 2))
                   .build();
    game->captureSaveResourceShadow({SaveResourceKind::Nfo, {}}, *nfo);

    game->requestManualSave(42, "Alone");
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(1, capturedMetadata.size());
    EXPECT_EQ("po_live_player", capturedMetadata[0].portraits[0]);
    EXPECT_EQ("", capturedMetadata[0].portraits[1]);
    EXPECT_EQ("", capturedMetadata[0].portraits[2]);
    // The loaded game's content is still carried over.
    EXPECT_EQ(2, capturedMetadata[0].liveContent);
}

// A save takes a hint, a gameplay hint until the game in progress holds the
// module's state, and keeps the turns past it.
TEST_F(SaveFixture, a_save_takes_a_hint_before_it_keeps_the_turns) {
    auto table = TwoDA::Builder()
                     .columns({"gameplayhint", "storyhint"})
                     .row({"10", "20"})
                     .row({"11", "21"})
                     .row({"12", "22"})
                     .build();
    auto &hints = TestGameModule::loadScreenHints(*game);
    hints.load(*table, std::nullopt);
    ASSERT_EQ(10, hints.nextGameplayHint());

    ASSERT_EQ(SaveStatus::Accepted, game->requestQuickSave().status);
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(1, capturedMetadata.size());
    EXPECT_EQ(2, capturedMetadata[0].gameplayHint);
    EXPECT_EQ(0, capturedMetadata[0].storyHint);
    EXPECT_EQ(12, hints.nextGameplayHint());
}

// Quitting while a save is checked, or a frame that can't be shown then, is no
// reason to leave the save half in its place.
TEST_F(SaveFixture, quitting_or_a_failed_frame_while_a_save_is_checked_waits_for_its_end) {
    int frames = 0;
    bool quit = true;
    game->setLoadFramePump([&]() -> bool {
        ++frames;
        if (!quit) {
            throw std::runtime_error("injected frame failure");
        }
        return false;
    });
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &moduleName) {
        return moduleSnapshot(moduleName);
    };
    seams.captureSaveWide = [](const Game &, SaveMetadataInput) {
        return saveWideSnapshot();
    };
    int framesBefore = 0;
    int framesAfter = 0;
    seams.publish = [&](SaveSlotPackageInput input) {
        framesBefore = frames;
        input.onStep();
        framesAfter = frames;
        SaveSlotPublishResult result;
        result.publishedSlot = input.target;
        result.committedWorkingState = std::make_shared<const SaveWorkingState>();
        result.durable = true;
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    for (int saves = 1; saves <= 2; ++saves) {
        ASSERT_EQ(SaveStatus::Accepted, game->requestQuickSave().status);
        TestGameModule::processPendingSave(*game);

        EXPECT_GT(framesAfter, framesBefore);
        ASSERT_TRUE(game->lastSaveResult());
        EXPECT_EQ(SaveStatus::DurableSuccess, game->lastSaveResult()->status);
        EXPECT_EQ(saves, publishedAdoptions);
        quit = false;
    }
}

TEST_F(SaveFixture, developer_request_reports_one_deferred_completion) {
    TestGameModule::initConsole(*game);

    console.execute("savegame", {"44", "Developer", "Result"});
    ASSERT_EQ(1, console.lines.size());
    EXPECT_THAT(console.lines[0], HasSubstr("accepted"));
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(2, console.lines.size());
    EXPECT_THAT(console.lines[1], HasSubstr("completed"));
    EXPECT_THAT(console.lines[1], HasSubstr("slot 44 \"Developer Result\""));
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(SaveStatus::DurableSuccess, terminalResults[0].status);
}

TEST_F(SaveFixture, non_console_request_keeps_structured_result_without_console_output) {
    auto accepted = game->requestManualSave(45, "No Console");
    TestGameModule::processPendingSave(*game);

    EXPECT_EQ(SaveStatus::Accepted, accepted.status);
    EXPECT_TRUE(console.lines.empty());
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(accepted.requestId, terminalResults[0].requestId);
}

TEST_F(SaveFixture, successful_cheat_command_is_reflected_in_live_metadata) {
    TestGameModule::initConsole(*game);
    console.execute("givegold", {"10"});
    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(43, "Cheat Metadata").status);

    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(1, capturedMetadata.size());
    EXPECT_EQ(1, capturedMetadata[0].cheatUsed);
}

TEST_F(SaveFixture, one_pending_request_is_enforced_and_console_only_enqueues) {
    TestGameModule::initConsole(*game);
    ASSERT_TRUE(console.hasCommand("savegame"));

    console.execute("savegame", {"77", "Console", "Name"});
    auto busy = game->requestQuickSave();

    EXPECT_EQ(SaveStatus::Busy, busy.status);
    EXPECT_EQ(0, publishedAdoptions);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(1, packageTargets.size());
    EXPECT_EQ(root.path / "saves" / "000077 - Game76",
              packageTargets[0].directory);
}

TEST_F(SaveFixture, quick_auto_same_slot_overwrite_and_save_as_keep_source_coherent) {
    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(10, "Manual").status);
    TestGameModule::processPendingSave(*game);
    auto firstState = committed;

    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(10, "Manual").status);
    TestGameModule::processPendingSave(*game);
    EXPECT_EQ(firstState, packageCommitted[1]);

    ASSERT_EQ(SaveStatus::Accepted, game->requestQuickSave().status);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(SaveStatus::Accepted, game->requestAutoSave().status);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(10, "Renamed").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(5, packageTargets.size());
    EXPECT_EQ("000010 - Game9", packageTargets[0].directory.filename());
    EXPECT_EQ(packageTargets[0].directory, packageTargets[1].directory);
    EXPECT_EQ("000000 - QUICKSAVE", packageTargets[2].directory.filename());
    EXPECT_EQ("000001 - AUTOSAVE", packageTargets[3].directory.filename());
    EXPECT_EQ("000010 - Game9", packageTargets[4].directory.filename());
    EXPECT_EQ(packageTargets[0].directory, packageTargets[4].directory);
    EXPECT_EQ(5, publishedAdoptions);
    EXPECT_EQ(5, terminalResults.size());
    EXPECT_LT(terminalResults[0].requestId, terminalResults[1].requestId);
    EXPECT_LT(terminalResults[1].requestId, terminalResults[2].requestId);
    EXPECT_LT(terminalResults[2].requestId, terminalResults[3].requestId);
    EXPECT_LT(terminalResults[3].requestId, terminalResults[4].requestId);
}

TEST_F(SaveFixture, save_goes_to_the_directory_its_slot_has_whatever_the_suffix) {
    auto addSave = [this](const std::string &directoryName) {
        auto directory = root.path / "saves" / directoryName;
        std::filesystem::create_directories(directory);
        test::detail::writeFile(directory / "SAVEGAME.sav", "x");
        auto nfo = Gff::Builder().field(Gff::Field::newCExoString("SAVEGAMENAME", "Named")).build();
        const auto bytes = GffWriter(GffFileFormat::v32("NFO "), *nfo).toBytes();
        test::detail::writeFile(directory / "savenfo.res", std::string(bytes.begin(), bytes.end()));
    };
    addSave("000000 - Renamed quicksave");
    addSave("000001 Renamed autosave");
    addSave("000010 - Renamed by hand");
    addSave("000011");

    ASSERT_EQ(SaveStatus::Accepted, game->requestQuickSave().status);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(SaveStatus::Accepted, game->requestAutoSave().status);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(SaveStatus::Accepted, game->requestSave({SaveKind::Developer, 10, "Console", true}).status);
    TestGameModule::processPendingSave(*game);
    // A new save goes into its own folder, beside another of its number.
    ASSERT_EQ(SaveStatus::Accepted, game->requestManualSave(11, "Manual").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(4u, packageTargets.size());
    EXPECT_EQ("000000 - Renamed quicksave", packageTargets[0].directory.filename());
    EXPECT_EQ("000001 Renamed autosave", packageTargets[1].directory.filename());
    EXPECT_EQ("000010 - Renamed by hand", packageTargets[2].directory.filename());
    EXPECT_EQ("000011 - Game10", packageTargets[3].directory.filename());
}

TEST_F(SaveFixture, loose_passthrough_comes_only_from_the_current_source_slot) {
    auto source = root.path / "source-slot";
    std::filesystem::create_directories(source / "nested");
    test::detail::writeFile(source / "retail-extra.bin", "source-extra");
    test::detail::writeFile(source / "Screen.tga", "managed-screen");
    test::detail::writeFile(source / ".save-staging", "transaction-junk");
    test::detail::writeFile(source / "nested" / "ignored.bin", "nested");
    sourceSlot = SaveSlotDescriptor {source, source / "SAVEGAME.sav"};

    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(13, "Passthrough").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(1, packageLoosePassthrough.size());
    EXPECT_THAT(packageLoosePassthrough[0],
                UnorderedElementsAre(Pair(
                    "retail-extra.bin", test::toBytes("source-extra"))));
}

TEST_F(SaveFixture, publication_failure_does_not_adopt_or_disturb_runtime) {
    auto before = committed;
    auto module = game->module();
    publicationFailure = true;

    ASSERT_EQ(SaveStatus::Accepted, game->requestManualSave(5, "Fail").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::PublicationFailure, game->lastSaveResult()->status);
    EXPECT_EQ(SaveSlotPublishError::TransactionFailure,
              game->lastSaveResult()->publicationError);
    EXPECT_EQ(0, publishedAdoptions);
    EXPECT_EQ(before, committed);
    EXPECT_EQ(module, game->module());
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(SaveStatus::PublicationFailure, terminalResults[0].status);
}

TEST_F(SaveFixture, snapshot_failure_clears_request_without_adoption) {
    auto before = committed;
    auto module = game->module();
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &) {
        ModuleSnapshotResult result;
        result.error = ModuleSnapshotError::EncodingFailure;
        result.message = "injected E3d failure";
        return result;
    };
    seams.terminalResult = [this](const SaveRequest &request,
                                  const SaveResult &result) {
        terminalRequests.push_back(request);
        terminalResults.push_back(result);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    ASSERT_EQ(SaveStatus::Accepted,
              game->requestSave(
                  {SaveKind::Developer, 11, "Snapshot Failure", true}).status);
    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::SnapshotFailure, game->lastSaveResult()->status);
    EXPECT_FALSE(TestGameModule::hasPendingSave(*game));
    EXPECT_EQ(0, publishedAdoptions);
    EXPECT_EQ(before, committed);
    EXPECT_EQ(module, game->module());
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(SaveStatus::SnapshotFailure, terminalResults[0].status);
    ASSERT_EQ(1, console.lines.size());
    EXPECT_THAT(console.lines[0], HasSubstr("failed (SnapshotFailure)"));
}

TEST_F(SaveFixture, save_wide_failure_clears_request_without_adoption) {
    auto before = committed;
    auto module = game->module();
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &group) {
        return moduleSnapshot(group);
    };
    seams.captureSaveWide = [](const Game &, SaveMetadataInput) {
        SaveWideSnapshotResult result;
        result.error = SaveWideSnapshotError::EncodingFailure;
        result.message = "injected E3e failure";
        return result;
    };
    seams.terminalResult = [this](const SaveRequest &request,
                                  const SaveResult &result) {
        terminalRequests.push_back(request);
        terminalResults.push_back(result);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(12, "Wide Failure").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::SerializationFailure, game->lastSaveResult()->status);
    EXPECT_FALSE(TestGameModule::hasPendingSave(*game));
    EXPECT_EQ(0, publishedAdoptions);
    EXPECT_EQ(before, committed);
    EXPECT_EQ(module, game->module());
    ASSERT_EQ(1, terminalResults.size());
}

TEST_F(SaveFixture, durable_cleanup_pending_is_successfully_adopted) {
    cleanupPending = true;
    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(6, "Cleanup").status);

    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::DurableSuccessCleanupPending,
              game->lastSaveResult()->status);
    EXPECT_TRUE(game->lastSaveResult()->durable);
    EXPECT_TRUE(game->lastSaveResult()->cleanupPending);
    EXPECT_EQ(1, publishedAdoptions);
    ASSERT_EQ(1, terminalResults.size());
}

// Each save is told of the state the last one left the game on: the one read
// back or, for an autosave on the way into a module, the one it was made of. A
// save that fails changes nothing of that, and a session's end drops it.
TEST_F(SaveFixture, a_save_is_told_of_the_state_the_last_one_left_the_game_on) {
    auto save = [this](std::optional<TemplateWorldSave> world = std::nullopt) {
        SaveRequest request {SaveKind::Developer, 46, "Parsed", false};
        request.templateWorld = std::move(world);
        ASSERT_EQ(SaveStatus::Accepted, game->requestSave(std::move(request)).status);
        TestGameModule::processPendingSave(*game);
    };

    save();
    EXPECT_FALSE(packageParsed.back());
    const auto readBack = committed;

    publicationFailure = true;
    save();
    EXPECT_EQ(readBack, packageParsed.back());

    publicationFailure = false;
    cleanupPending = true;
    TestGameModule::setSnapshotModuleName(*game, "module_a");
    committed = TestGameModule::prepareCurrentModuleWorkingState(*game);
    const auto leaving = committed;
    TemplateWorldSave world;
    world.enteringModule = true;
    save(world);
    EXPECT_EQ(readBack, packageParsed.back());

    save();
    EXPECT_EQ(leaving, packageParsed.back());

    std::weak_ptr<const SaveWorkingState> last = committed;
    committed.reset();
    game->retireRuntimeSession();
    EXPECT_TRUE(last.expired());
}

TEST_F(SaveFixture, retirement_terminalizes_pending_request_without_snapshot) {
    auto accepted = game->requestSave(
        {SaveKind::Developer, 46, "Retired", true});

    game->retireRuntimeSession();

    EXPECT_EQ(SaveStatus::Accepted, accepted.status);
    EXPECT_FALSE(TestGameModule::hasPendingSave(*game));
    ASSERT_TRUE(game->lastSaveResult());
    EXPECT_EQ(SaveStatus::Cancelled, game->lastSaveResult()->status);
    EXPECT_EQ(accepted.requestId, game->lastSaveResult()->requestId);
    EXPECT_TRUE(capturedGroups.empty());
    ASSERT_EQ(1, terminalResults.size());
    ASSERT_EQ(1, console.lines.size());
    EXPECT_THAT(console.lines[0], HasSubstr("cancelled"));
}

TEST_F(SaveFixture, execution_exception_terminalizes_and_next_request_succeeds) {
    int attempts = 0;
    SaveOrchestrationSeams seams;
    seams.captureModule = [&attempts](const Game &, const std::string &group) {
        if (++attempts == 1) {
            throw std::runtime_error("injected execution exception");
        }
        return moduleSnapshot(group);
    };
    seams.captureSaveWide = [](const Game &, SaveMetadataInput) {
        return saveWideSnapshot();
    };
    seams.publish = [](SaveSlotPackageInput input) {
        SaveSlotPublishResult result;
        result.publishedSlot = input.target;
        result.committedWorkingState =
            std::make_shared<const SaveWorkingState>();
        result.durable = true;
        result.message = "published";
        return result;
    };
    seams.terminalResult = [this](const SaveRequest &request,
                                  const SaveResult &result) {
        terminalRequests.push_back(request);
        terminalResults.push_back(result);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    auto first = game->requestManualSave(47, "Throws");
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(SaveStatus::InternalExecutionFailure, terminalResults[0].status);
    EXPECT_THAT(
        terminalResults[0].message,
        HasSubstr("injected execution exception"));
    EXPECT_FALSE(TestGameModule::hasPendingSave(*game));
    EXPECT_EQ(SaveEligibilityReason::None, game->saveEligibility());

    auto second = game->requestManualSave(48, "Retry");
    EXPECT_EQ(SaveStatus::Accepted, second.status);
    EXPECT_GT(second.requestId, first.requestId);
    TestGameModule::processPendingSave(*game);
    ASSERT_EQ(2, terminalResults.size());
    EXPECT_EQ(SaveStatus::DurableSuccess, terminalResults[1].status);
}

TEST_F(SaveFixture, deferred_eligibility_failure_is_one_terminal_result) {
    auto accepted = game->requestManualSave(49, "Eligibility");
    TestGameModule::setTransitionInProgress(*game, true);

    TestGameModule::processPendingSave(*game);

    ASSERT_EQ(1, terminalResults.size());
    EXPECT_EQ(accepted.requestId, terminalResults[0].requestId);
    EXPECT_EQ(SaveStatus::NotAllowed, terminalResults[0].status);
    EXPECT_EQ(SaveEligibilityReason::TransitionInProgress,
              terminalResults[0].reason);
}

TEST_F(SaveFixture, screenshot_capture_failure_is_nonfatal_and_never_reuses_stale_bytes) {
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &group) {
        return moduleSnapshot(group);
    };
    seams.captureSaveWide = [this](const Game &, SaveMetadataInput) {
        return saveWideSnapshot(game->module()->name());
    };
    seams.captureScreenshot = []() -> std::optional<ByteBuffer> {
        throw std::runtime_error("capture unavailable");
    };
    seams.publish = [this](SaveSlotPackageInput input) {
        packageScreenshots.push_back(input.screenshot);
        SaveSlotPublishResult result;
        result.publishedSlot = input.target;
        result.committedWorkingState =
            std::make_shared<const SaveWorkingState>();
        result.durable = true;
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    ASSERT_EQ(SaveStatus::Accepted,
              game->requestManualSave(7, "No Screen").status);
    TestGameModule::processPendingSave(*game);

    ASSERT_TRUE(game->lastSaveResult()->durable);
    ASSERT_EQ(1, packageScreenshots.size());
    EXPECT_FALSE(packageScreenshots[0]);
}

TEST_F(SaveFixture, transition_working_state_is_normalized_across_a_b_a_without_disk) {
    TestGameModule::setSnapshotModuleName(*game, "module_a");
    committed = TestGameModule::prepareCurrentModuleWorkingState(*game);
    ASSERT_TRUE(committed);
    engine.resourceModule().director().adoptSaveWorkingState(committed);
    TestGameModule::setSnapshotModuleName(*game, "module_b");
    committed = TestGameModule::prepareCurrentModuleWorkingState(*game);
    ASSERT_TRUE(committed);
    engine.resourceModule().director().adoptSaveWorkingState(committed);
    TestGameModule::setSnapshotModuleName(*game, "module_a");
    committed = TestGameModule::prepareCurrentModuleWorkingState(*game);
    ASSERT_TRUE(committed);
    engine.resourceModule().director().adoptSaveWorkingState(committed);

    EXPECT_EQ(3, workingAdoptions);
    EXPECT_TRUE(committed->contains({"module_a", ResType::Sav}));
    EXPECT_TRUE(committed->contains({"module_b", ResType::Sav}));
    EXPECT_FALSE(committed->contains({"module_a", ResType::Rsv}));
    EXPECT_FALSE(committed->contains({"module_b", ResType::Rsv}));
    EXPECT_EQ(2, committed->resourceIds().size());
}

TEST_F(SaveFixture, module_save_table_decides_what_a_transition_stores_and_discards) {
    auto &director = engine.resourceModule().director();
    resource::ModuleSaveRules excluded;
    excluded.includeInSave = false;
    resource::ModuleSaveRules discardsGroup;
    discardsGroup.deleteSaveGroupOnEnter = 4;
    EXPECT_CALL(director, moduleSaveRules(_))
        .WillRepeatedly(Return(resource::ModuleSaveRules {}));
    EXPECT_CALL(director, moduleSaveRules("module_x"))
        .WillRepeatedly(Return(excluded));
    EXPECT_CALL(director, moduleSaveRules("module_d"))
        .WillRepeatedly(Return(discardsGroup));
    EXPECT_CALL(director, saveGroupModules(4))
        .WillRepeatedly(Return(std::vector<std::string> {"module_b", "module_c"}));
    auto leave = [&](const std::string &module, const std::string &destination) {
        TestGameModule::setSnapshotModuleName(*game, module);
        committed = TestGameModule::prepareCurrentModuleWorkingState(*game, destination);
        ASSERT_TRUE(committed);
        director.adoptSaveWorkingState(committed);
    };

    // Each module is stored as it is left.
    leave("module_b", "module_a");
    leave("module_c", "module_a");
    EXPECT_TRUE(committed->contains({"module_b", ResType::Sav}));
    EXPECT_TRUE(committed->contains({"module_c", ResType::Sav}));

    // A module left out of saved games is not, so it is built afresh next time.
    leave("module_x", "module_a");
    EXPECT_FALSE(committed->contains({"module_x", ResType::Sav}));
    EXPECT_TRUE(committed->contains({"module_b", ResType::Sav}));

    // Entering a module that discards a save group drops every module in the
    // group, and the module being left is stored as usual.
    leave("module_a", "module_d");
    EXPECT_TRUE(committed->contains({"module_a", ResType::Sav}));
    EXPECT_FALSE(committed->contains({"module_b", ResType::Sav}));
    EXPECT_FALSE(committed->contains({"module_c", ResType::Sav}));

    // A module in the group it discards is not stored as it is left either.
    leave("module_b", "module_a");
    ASSERT_TRUE(committed->contains({"module_b", ResType::Sav}));
    EXPECT_CALL(director, moduleSaveRules("module_b"))
        .WillRepeatedly(Return(discardsGroup));
    leave("module_b", "module_b");
    EXPECT_FALSE(committed->contains({"module_b", ResType::Sav}));
}

TEST_F(SaveFixture, transition_snapshot_failure_aborts_before_source_teardown) {
    auto sourceModule = game->module();
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &) {
        ModuleSnapshotResult result;
        result.error = ModuleSnapshotError::EncodingFailure;
        result.message = "injected snapshot failure";
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(sourceModule, game->module());
    EXPECT_TRUE(game->hasPlayableRuntimeSession());
    EXPECT_EQ(0, workingAdoptions);
}

// The loading picture is shown before the work of leaving a module starts,
// and that work finds the module's screen as it was: a load it gives up has
// nothing to put back.
TEST_F(SaveFixture, loading_picture_is_up_through_the_leaving_work_with_the_screen_as_it_was) {
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
    int frames = 0;
    game->setLoadFramePump([&frames]() {
        ++frames;
        return true;
    });
    int framesBeforeSnapshot = 0;
    auto screenAtSnapshot = Game::Screen::None;
    SaveOrchestrationSeams seams;
    seams.captureModule = [&](const Game &game, const std::string &) {
        framesBeforeSnapshot = frames;
        screenAtSnapshot = game.currentScreen();
        ModuleSnapshotResult result;
        result.error = ModuleSnapshotError::EncodingFailure;
        result.message = "injected snapshot failure";
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(1, framesBeforeSnapshot);
    EXPECT_EQ(Game::Screen::InGame, screenAtSnapshot);
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

// Leaving a module brings the loading picture up once: no second first frame
// is shown before the load commits, by when the screen is the loading screen
// whatever the leaving work opened.
TEST_F(SaveFixture, loading_picture_comes_up_once_and_the_loading_screen_replaces_what_the_leaving_work_opened) {
    int frames = 0;
    game->setLoadFramePump([&frames]() {
        ++frames;
        return true;
    });
    SaveOrchestrationSeams seams;
    seams.captureModule = [this](const Game &, const std::string &moduleName) {
        // As an exit script that opens the party selection does.
        TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::PartySelection));
        return moduleSnapshot(moduleName);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    int framesBeforeCommit = 0;
    auto screenAtCommit = Game::Screen::None;
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, commitModuleLoad(_))
        .WillOnce(Invoke([&](std::unique_ptr<PreparedModuleLoad>) {
            framesBeforeCommit = frames;
            screenAtCommit = game->currentScreen();
            throw ResourceNotFoundException("stop at the commit");
        }));

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(1, framesBeforeCommit);
    EXPECT_EQ(Game::Screen::Loading, screenAtCommit);
}

// Quitting as the loading screen comes up gives the load up before any of the
// leaving work has run.
TEST_F(SaveFixture, quitting_as_the_loading_screen_comes_up_leaves_the_module_untouched) {
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
    auto sourceModule = game->module();
    int frames = 0;
    game->setLoadFramePump([&frames]() {
        ++frames;
        return false;
    });

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(1, frames);
    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_EQ(sourceModule, game->module());
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

// A loading screen that fails to come up gives the load up as the leaving
// work does: the game stays in the module it was leaving.
TEST_F(SaveFixture, loading_screen_that_fails_to_come_up_leaves_the_module_untouched) {
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
    auto sourceModule = game->module();
    int frames = 0;
    game->setLoadFramePump([&frames]() -> bool {
        ++frames;
        throw std::runtime_error("injected frame failure");
    });

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(1, frames);
    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_EQ(sourceModule, game->module());
    EXPECT_TRUE(game->hasPlayableRuntimeSession());
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

// A loading screen that will not load leaves the load's frames empty: the
// screen being left is not drawn in its place, and is drawn again once the
// load is over.
TEST_F(SaveFixture, load_frames_stay_empty_without_a_loading_screen_and_the_screen_draws_again_after) {
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::MainMenu));
    int screenDraws = 0;
    EXPECT_CALL(engine.graphicsModule().uniforms(), setGlobals(_))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&screenDraws](const auto &) { ++screenDraws; }));
    int frames = 0;
    game->setLoadFramePump([&]() {
        ++frames;
        game->renderLoadFrame();
        return true;
    });
    int drawsAtSnapshot = -1;
    SaveOrchestrationSeams seams;
    seams.captureModule = [&](const Game &, const std::string &) {
        drawsAtSnapshot = screenDraws;
        game->renderLoadFrame();
        ModuleSnapshotResult result;
        result.error = ModuleSnapshotError::EncodingFailure;
        result.message = "injected snapshot failure";
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(1, frames);
    EXPECT_EQ(0, drawsAtSnapshot);
    EXPECT_EQ(0, screenDraws);
    game->renderLoadFrame();
    EXPECT_EQ(1, screenDraws);
}

// A preparation the test finishes when it chooses.
struct HeldPreparation : IModulePreparation {
    struct State {
        std::string module;
        std::unique_ptr<PreparedModuleLoad> candidate;
        std::exception_ptr failure;
        int polls {0};
        bool letGo {false};
    };

    explicit HeldPreparation(std::shared_ptr<State> state) :
        state(std::move(state)) {
    }
    ~HeldPreparation() override { state->letGo = true; }

    std::unique_ptr<PreparedModuleLoad> poll() override {
        ++state->polls;
        if (state->failure) {
            std::rethrow_exception(state->failure);
        }
        return std::move(state->candidate);
    }
    std::unique_ptr<PreparedModuleLoad> wait() override { return poll(); }

    std::shared_ptr<State> state;
};

struct TransitionFixture : SaveFixture {
    void SetUp() override {
        SaveFixture::SetUp();
        EXPECT_CALL(engine.resourceModule().director(), beginModulePreparation(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &name, std::shared_ptr<const SaveWorkingState>) {
                begun.push_back(std::make_shared<HeldPreparation::State>());
                begun.back()->module = name;
                return std::make_unique<HeldPreparation>(begun.back());
            }));
        EXPECT_CALL(engine.guiModule().guis(), updateClock(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](float dt) { guiClock += dt; }));
    }

    // The fixture has no area to build: a load is followed as far as its
    // commit, which says what was published and ends it there.
    void stopAtCommit() {
        EXPECT_CALL(engine.resourceModule().director(), commitModuleLoad(_))
            .WillOnce(Invoke([this](std::unique_ptr<PreparedModuleLoad> candidate) {
                committedModules.push_back(candidate->moduleName());
                throw ResourceNotFoundException("stop at the commit");
            }));
    }

    void finish(HeldPreparation::State &state) {
        state.candidate = PreparedModuleLoadTestFactory::validated(
            state.module, destinationIfo, destinationAre, destinationGit);
    }

    // The destination's layout names three rooms, each read slower than a
    // step is given, so that every frame reads one. The fixture still has no
    // area to build: reading the last room ends the load there, at the main
    // menu, which asks for the model of its view. A second module committed
    // after it is stopped at its commit.
    void stopAtLastRoom() {
        for (const char *name : {"room_a", "room_b", "room_c"}) {
            layout->rooms.push_back({name, glm::vec3(0.0f)});
        }
        EXPECT_CALL(engine.resourceModule().layouts(), get("area_b"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(layout));
        EXPECT_CALL(engine.resourceModule().models(), get("mainmenu")).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().models(), get(StartsWith("room_")))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &name) -> std::shared_ptr<graphics::Model> {
                roomsRead.push_back(name);
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                if (name == "room_c") {
                    throw ResourceNotFoundException("stop at the last room");
                }
                return nullptr;
            }));
        EXPECT_CALL(engine.resourceModule().director(), commitModuleLoad(_))
            .Times(AtMost(2))
            .WillOnce(Invoke([this](std::unique_ptr<PreparedModuleLoad> candidate) {
                committedModules.push_back(candidate->moduleName());
            }))
            .WillOnce(Invoke([this](std::unique_ptr<PreparedModuleLoad> candidate) {
                committedModules.push_back(candidate->moduleName());
                throw ResourceNotFoundException("stop at the commit");
            }));
    }

    // Takes a scheduled transition to module_b past the leaving of its
    // source, into the frames that read its rooms.
    void leaveForModuleB() {
        game->scheduleModuleTransition("module_b", "");
        game->update(0.25f);
        finish(*begun[0]);
        game->update(0.25f);
    }

    // Ends the game and says whether the transition's preparation had been
    // let go by the time the game let go of the mixer, which its destructor
    // does while every part of the game is still there.
    bool letGoBeforeTheServicesWhenTheGameEnds() {
        bool letGo = false;
        EXPECT_CALL(engine.audioModule().mixer(), setObstructionTest(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([&](auto) { letGo = begun[0]->letGo; }));
        area.reset();
        player.reset();
        game.reset();
        return letGo;
    }

    std::vector<std::shared_ptr<HeldPreparation::State>> begun;
    std::vector<std::string> committedModules;
    std::shared_ptr<Layout> layout {std::make_shared<Layout>()};
    std::vector<std::string> roomsRead;
    float guiClock {0.0f};
};

// A scheduled transition is taken up and its destination prepared while the
// frames go on: the module being left is held as it is, with none of the
// leaving work done, until the destination is there.
TEST_F(TransitionFixture, scheduled_transition_waits_for_its_destination_with_the_world_held_and_the_frames_going_on) {
    auto sourceModule = game->module();
    const auto worldTime = game->worldTimeMilliseconds();
    stopAtCommit();

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    const float clockAtTakeUp = guiClock;
    game->update(0.25f);
    game->update(0.25f);

    ASSERT_EQ(1u, begun.size());
    EXPECT_TRUE(game->isTransitionPending());
    EXPECT_EQ(sourceModule, game->module());
    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_EQ(worldTime, game->worldTimeMilliseconds());
    EXPECT_FLOAT_EQ(clockAtTakeUp + 0.5f, guiClock);
    EXPECT_EQ(3, begun[0]->polls);

    finish(*begun[0]);
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
    EXPECT_EQ(1u, capturedGroups.size());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
    EXPECT_FALSE(game->isModuleTransitionScheduled());
}

// Only the request the game still stands by publishes: asked for a module,
// then another, then the first again, the earlier requests are let go, and
// the first one's destination turning up last changes nothing.
TEST_F(TransitionFixture, superseded_transition_is_let_go_and_its_destination_never_published) {
    stopAtCommit();

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    game->scheduleModuleTransition("module_c", "");
    game->update(0.25f);
    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);

    ASSERT_EQ(3u, begun.size());
    EXPECT_TRUE(begun[0]->letGo);
    EXPECT_TRUE(begun[1]->letGo);
    EXPECT_FALSE(begun[2]->letGo);
    EXPECT_TRUE(game->isTransitionPending());

    finish(*begun[2]);
    game->update(0.25f);
    finish(*begun[0]);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
    EXPECT_EQ(1, begun[0]->polls);
    EXPECT_EQ(1u, capturedGroups.size());
}

// A transition taken up in a session does not outlive it: a game restored or
// ended meanwhile lets the request go, with none of the leaving work done.
TEST_F(TransitionFixture, transition_taken_up_is_let_go_when_its_session_ends) {
    EXPECT_CALL(engine.resourceModule().director(), commitModuleLoad(_)).Times(0);
    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    ASSERT_TRUE(game->isTransitionPending());

    game->resetGame();
    finish(*begun[0]);
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    ASSERT_EQ(1u, begun.size());
    EXPECT_TRUE(begun[0]->letGo);
    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
}

// A transition whose source module is retired while it waits, in the same
// session, is let go: the destination prepared for it is never published.
// Its scheduling still stands, so it is taken up again, with no module to
// leave, and that request may publish.
TEST_F(TransitionFixture, transition_whose_source_is_retired_while_it_waits_is_let_go) {
    stopAtCommit();
    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    ASSERT_EQ(1u, begun.size());
    const std::weak_ptr<Module> source = game->module();
    const auto session = TestGameModule::runtimeSessionGeneration(*game);

    TestGameModule::retireActiveModule(*game);
    ASSERT_TRUE(source.expired());
    ASSERT_EQ(session, TestGameModule::runtimeSessionGeneration(*game));
    finish(*begun[0]);
    game->update(0.25f);

    EXPECT_TRUE(begun[0]->letGo);
    EXPECT_EQ(1, begun[0]->polls);
    EXPECT_TRUE(committedModules.empty());
    ASSERT_EQ(2u, begun.size());
    ASSERT_TRUE(game->isTransitionPending());

    finish(*begun[1]);
    game->update(0.25f);
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
}

// A destination that cannot be prepared ends the transition where it was
// taken up, and the wait for it reaches neither clock, however many frames it
// took: the module lives through the frame it was taken up in and no more.
TEST_F(TransitionFixture, transition_whose_destination_fails_leaves_the_module_untouched) {
    auto sourceModule = game->module();
    const auto worldTime = game->worldTimeMilliseconds();
    EXPECT_CALL(engine.resourceModule().director(), commitModuleLoad(_)).Times(0);
    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    ASSERT_TRUE(game->isTransitionPending());
    (void)game->consumeTimingDiscontinuity();
    game->update(0.5f);
    game->update(0.125f);

    begun[0]->failure = std::make_exception_ptr(ResourceNotFoundException("destination missing"));
    // The frame goes on in the module once the request has ended. The
    // fixture's party cannot stand a frame of the world, so it is held as a
    // loading screen holds it.
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::Loading));
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_FALSE(game->isModuleTransitionScheduled());
    EXPECT_EQ(sourceModule, game->module());
    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_TRUE(game->hasPlayableRuntimeSession());
    EXPECT_EQ(worldTime, game->worldTimeMilliseconds());
    EXPECT_FLOAT_EQ(0.25f, game->worldClockStep());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
}

// The world's clock takes no step in a frame a transition holds, whether it
// waits or reads its rooms, however long the frame is and whatever the last
// frame played gave. The module it could not leave then goes through the time
// of the frame it was first taken up in, a newer scheduling having taken its
// place or not.
TEST_F(TransitionFixture, frames_a_transition_holds_give_the_world_no_step) {
    stopAtLastRoom();
    // The fixture's party cannot stand a frame of the world, so it is held as
    // a loading screen holds it.
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::Loading));
    game->update(0.5f);
    ASSERT_FLOAT_EQ(0.5f, game->worldClockStep());

    game->scheduleModuleTransition("module_b", "");
    for (const float frameTime : {0.25f, 0.125f, 1.0f}) {
        game->update(frameTime);
        ASSERT_TRUE(game->isTransitionPending());
        EXPECT_FLOAT_EQ(0.0f, game->worldClockStep());
    }
    game->scheduleModuleTransition("module_c", "");
    game->update(0.5f);
    ASSERT_EQ(2u, begun.size());
    EXPECT_FLOAT_EQ(0.0f, game->worldClockStep());
    begun[1]->failure = std::make_exception_ptr(ResourceNotFoundException("destination missing"));
    game->update(0.125f);
    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_FLOAT_EQ(0.25f, game->worldClockStep());

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    finish(*begun[2]);
    for (const float frameTime : {0.125f, 0.5f}) {
        game->update(frameTime);
        ASSERT_TRUE(game->isTransitionPending());
        EXPECT_FALSE(game->module());
        EXPECT_FLOAT_EQ(0.0f, game->worldClockStep());
    }
}

// A fade the area's music left under way goes on in the frames a transition
// holds, as in a load's own: by the clock, however many frames there are, and
// to its end and no sooner.
TEST_F(TransitionFixture, fades_go_on_in_the_frames_a_transition_holds) {
    std::vector<std::shared_ptr<audio::AudioSource>> tracks;
    EXPECT_CALL(engine.audioModule().mixer(), play(_, _, _, _, _, _, _, _))
        .Times(AnyNumber())
        .WillRepeatedly(InvokeWithoutArgs([&tracks]() {
            tracks.push_back(std::make_shared<audio::AudioSource>(audio::silentClip()));
            tracks.back()->startPaused();
            return tracks.back();
        }));
    const auto advanceClock = [this](uint32_t milliseconds) {
        static_cast<MockClock &>(engine.services().system.clock).now += uint64_t {milliseconds} * 1000;
    };
    stopAtLastRoom();

    // While it waits: a fade begun before, over frames of uneven lengths, two
    // of them with no time between.
    game->areaMusic().playDialogAmbientTrack("dlg_one");
    game->areaMusic().fadeDialogAmbientTrack();
    const auto waiting = tracks.back();
    game->scheduleModuleTransition("module_b", "");
    game->update(0.016f);
    for (const uint32_t step : {16u, 0u, 300u, 183u}) {
        advanceClock(step);
        game->update(step / 1000.0f);
        ASSERT_TRUE(game->isTransitionPending());
        EXPECT_TRUE(waiting->isPlaying());
    }
    advanceClock(1);
    game->update(0.001f);
    ASSERT_TRUE(game->isTransitionPending());
    EXPECT_FALSE(waiting->isPlaying());

    // While it reads its rooms: the fade that leaving the module begins.
    game->areaMusic().playDialogAmbientTrack("dlg_two");
    const auto leaving = tracks.back();
    finish(*begun[0]);
    game->update(0.016f);
    ASSERT_TRUE(game->isTransitionPending());
    ASSERT_FALSE(game->module());
    EXPECT_TRUE(leaving->isPlaying());
    advanceClock(500);
    game->update(0.5f);
    ASSERT_TRUE(game->isTransitionPending());
    EXPECT_FALSE(leaving->isPlaying());
}

// The sources may change while a destination waits. It is prepared again
// after the leaving work, as a destination prepared before it always is.
TEST_F(TransitionFixture, destination_gone_stale_while_it_waited_is_prepared_again_after_the_leaving_work) {
    auto &director = engine.resourceModule().director();
    std::vector<std::string> order;
    EXPECT_CALL(director, isPreparationStale(_, _)).WillOnce(Return(true));
    EXPECT_CALL(director, prepareModuleLoad("module_b", _))
        .WillOnce(Invoke([&](const std::string &name, std::shared_ptr<const SaveWorkingState>) {
            order.push_back(capturedGroups.empty() ? "prepared before leaving" : "prepared after leaving");
            return PreparedModuleLoadTestFactory::validated(name, destinationIfo, destinationAre, destinationGit);
        }));
    stopAtCommit();

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    finish(*begun[0]);
    game->update(0.25f);

    EXPECT_EQ(std::vector<std::string> {"prepared after leaving"}, order);
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
}

// A destination prepared again lets go of the candidate it replaces first,
// with the reading of that candidate's room models, so the two readings never
// hold the budget at once.
TEST_F(TransitionFixture, destination_prepared_again_lets_go_of_the_candidate_it_replaces_first) {
    auto &director = engine.resourceModule().director();
    JobService jobs;
    auto roomModels = std::make_shared<ModelPreparation>(
        jobs, std::make_shared<MemoryBudget>(1024), std::make_shared<NiceMock<MockResources>>(), std::vector<std::string> {}, 1);
    std::weak_ptr<ModelPreparation> replaced = roomModels;
    std::vector<bool> replacedGone;
    EXPECT_CALL(director, isPreparationStale(_, _)).WillOnce(Return(true));
    EXPECT_CALL(director, prepareModuleLoad("module_b", _))
        .WillOnce(Invoke([&](const std::string &name, std::shared_ptr<const SaveWorkingState>) {
            replacedGone.push_back(replaced.expired());
            return PreparedModuleLoadTestFactory::validated(name, destinationIfo, destinationAre, destinationGit);
        }));
    stopAtCommit();

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    finish(*begun[0]);
    begun[0]->candidate = PreparedModuleLoadTestFactory::withRoomModels(std::move(begun[0]->candidate), std::move(roomModels));
    game->update(0.25f);

    EXPECT_EQ(std::vector<bool> {true}, replacedGone);
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
}

// The leaving work runs authored script. A session that ends in it takes the
// transition with it at the last point it can be given up: nothing of the
// destination is published.
TEST_F(TransitionFixture, transition_whose_session_ends_in_its_leaving_work_publishes_nothing) {
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, isPreparationStale(_, _))
        .WillOnce(Invoke([this](const PreparedModuleLoad &, const std::shared_ptr<const SaveWorkingState> &) {
            game->resetGame();
            return false;
        }));
    EXPECT_CALL(director, commitModuleLoad(_)).Times(0);

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    finish(*begun[0]);
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(1u, capturedGroups.size());
    EXPECT_FALSE(game->isModuleTransitionScheduled());
}

// Once the source module is left, the destination's rooms are read a step a
// frame: the frames go on, with no module for them to reach, the world's
// clock held and nothing saved, and the leaving work is not done again. The
// source is whole while its destination is prepared, and gone once left.
TEST_F(TransitionFixture, load_reads_its_rooms_a_frame_at_a_time_with_no_world_to_reach) {
    const auto worldTime = game->worldTimeMilliseconds();
    const float clock = guiClock;
    const std::weak_ptr<Module> source = game->module();
    stopAtLastRoom();

    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    EXPECT_FALSE(source.expired());
    finish(*begun[0]);
    game->update(0.25f);
    ASSERT_TRUE(game->isTransitionPending());
    EXPECT_TRUE(source.expired());
    int frames = 2;
    while (game->isTransitionPending()) {
        ASSERT_LT(frames, 50);
        EXPECT_FALSE(game->module());
        EXPECT_EQ(worldTime, game->worldTimeMilliseconds());
        EXPECT_NE(SaveStatus::Accepted, game->requestAutoSave().status);
        game->update(0.25f);
        ++frames;
    }

    EXPECT_THAT(roomsRead, ElementsAre("room_a", "room_b", "room_c"));
    EXPECT_GE(frames, 4);
    EXPECT_FLOAT_EQ(clock + 0.25f * frames, guiClock);
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
    EXPECT_EQ(1u, capturedGroups.size());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
}

// The frames the main loop presents between a load's steps are the load's, as
// the ones it presents itself are. Each adds one and ends the gap before it,
// which runs from the end of one presentation to the start of the next draw.
// An update alone adds none.
TEST_F(TransitionFixture, frames_presented_between_two_steps_count_as_the_loads) {
    int presented = 0;
    game->setLoadFramePump([&presented]() {
        ++presented;
        return true;
    });
    stopAtLastRoom();
    leaveForModuleB();
    ASSERT_TRUE(game->isTransitionPending());
    ASSERT_GT(presented, 0);
    EXPECT_EQ(presented, TestGameModule::loadFrames(*game));
    // The leaving can use up the step before any room is read.
    if (roomsRead.empty()) {
        game->update(0.25f);
    }
    ASSERT_EQ(1u, roomsRead.size());
    EXPECT_EQ(presented, TestGameModule::loadFrames(*game));

    game->render();
    const auto firstEnding = std::chrono::steady_clock::now();
    game->framePresented();
    const auto firstEnded = std::chrono::steady_clock::now();
    EXPECT_EQ(presented + 1, TestGameModule::loadFrames(*game));

    game->update(0.25f);
    ASSERT_EQ(2u, roomsRead.size());
    EXPECT_EQ(presented + 1, TestGameModule::loadFrames(*game));
    const auto before = TestGameModule::longestLoadGap(*game);
    const auto secondBeginning = std::chrono::steady_clock::now();
    game->render();
    const auto secondBegun = std::chrono::steady_clock::now();
    game->framePresented();

    EXPECT_EQ(presented + 2, TestGameModule::loadFrames(*game));
    // The gap before the second frame is the time between the two, the room
    // read included, as far as it can be seen from here.
    const auto gap = TestGameModule::longestLoadGap(*game);
    EXPECT_GE(gap, secondBeginning - firstEnded);
    EXPECT_LE(gap, std::max(before, secondBegun - firstEnding));
}

// The frames the main loop presents between a load's steps are the load's, as
// the ones it presents itself are, and end the gap before them. A step whose
// frame is never presented adds none.
// A load between two of its steps is its session's alone: a session ended
// meanwhile lets it go, and no more of it is read.
TEST_F(TransitionFixture, load_between_two_steps_is_let_go_when_its_session_ends) {
    stopAtLastRoom();
    leaveForModuleB();
    ASSERT_TRUE(game->isTransitionPending());
    const auto read = roomsRead.size();
    ASSERT_LT(read, 3u);

    game->resetGame();
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(read, roomsRead.size());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
}

// The source is gone once its rooms are being read, so a transition scheduled
// then cannot take the load's place: it is dropped when the load ends, as one
// scheduled during a load always was.
TEST_F(TransitionFixture, transition_scheduled_while_a_load_reads_its_rooms_is_dropped_when_the_load_ends) {
    stopAtLastRoom();
    leaveForModuleB();
    ASSERT_TRUE(game->isTransitionPending());

    game->scheduleModuleTransition("module_c", "");
    for (int frames = 0; game->isTransitionPending(); ++frames) {
        ASSERT_LT(frames, 50);
        game->update(0.25f);
    }

    EXPECT_THAT(roomsRead, ElementsAre("room_a", "room_b", "room_c"));
    EXPECT_FALSE(game->isModuleTransitionScheduled());
    EXPECT_EQ(1u, begun.size());
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
}

// A transition scheduled from the leaving work, as the exit script of the
// module being left may schedule one, does not take the place of the load
// that work belongs to. It is dropped when that load ends, and the module is
// left once.
TEST_F(TransitionFixture, transition_scheduled_from_the_leaving_work_is_dropped_and_the_module_is_left_once) {
    stopAtLastRoom();
    SaveOrchestrationSeams seams;
    seams.captureModule = [this](const Game &, const std::string &group) {
        capturedGroups.push_back(group);
        game->scheduleModuleTransition("module_c", "");
        return moduleSnapshot(group);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));

    leaveForModuleB();
    for (int frames = 0; game->isTransitionPending(); ++frames) {
        ASSERT_LT(frames, 50);
        game->update(0.25f);
    }

    EXPECT_EQ(1u, begun.size());
    EXPECT_EQ(1u, capturedGroups.size());
    EXPECT_EQ(std::vector<std::string> {"module_b"}, committedModules);
    EXPECT_FALSE(game->isModuleTransitionScheduled());
}

// A frame that cannot be drawn between two steps of a load ends the load as
// any failure after its source is left does: at the main menu, once, with the
// clocks started afresh and the next load free to run.
TEST_F(TransitionFixture, frame_that_cannot_be_drawn_between_two_steps_retires_the_load_to_the_main_menu) {
    stopAtLastRoom();
    leaveForModuleB();
    ASSERT_TRUE(game->isTransitionPending());
    const auto read = roomsRead.size();
    const int shown = TestGameModule::loadFrames(*game);
    engine.options().graphics.gamma = 2.0f;
    EXPECT_CALL(engine.graphicsModule().context(), viewport())
        .WillOnce(Throw(std::runtime_error("injected draw failure")));

    EXPECT_NO_THROW(game->render());
    game->framePresented();
    EXPECT_EQ(shown, TestGameModule::loadFrames(*game));
    engine.options().graphics.gamma = 1.0f;
    EXPECT_NO_THROW(game->render());
    game->update(0.25f);

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_EQ(read, roomsRead.size());
    EXPECT_FALSE(game->isModuleTransitionScheduled());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
    EXPECT_FALSE(game->loadModule("module_c"));
    EXPECT_EQ((std::vector<std::string> {"module_b", "module_c"}), committedModules);
}

// A game ended while a transition waits for its destination lets it go while
// the game is still whole: before it lets go of the services it was given.
TEST_F(TransitionFixture, game_ended_while_a_transition_waits_lets_it_go_first) {
    game->scheduleModuleTransition("module_b", "");
    game->update(0.25f);
    ASSERT_TRUE(game->isTransitionPending());

    EXPECT_TRUE(letGoBeforeTheServicesWhenTheGameEnds());
}

// The same of a game ended between two steps of a load.
TEST_F(TransitionFixture, game_ended_between_two_steps_of_a_load_lets_it_go_first) {
    stopAtLastRoom();
    leaveForModuleB();
    ASSERT_TRUE(game->isTransitionPending());
    ASSERT_FALSE(begun[0]->letGo);

    EXPECT_TRUE(letGoBeforeTheServicesWhenTheGameEnds());
}

TEST_F(SaveFixture, invalid_destination_is_rejected_before_source_exit_or_snapshot) {
    auto sourceModule = game->module();
    auto sourcePlayer = game->party().player();
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareModuleLoad("module_b", _))
        .WillOnce(Throw(ResourceNotFoundException("destination missing")));
    EXPECT_CALL(director, commitModuleLoad(_)).Times(0);

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_TRUE(capturedGroups.empty());
    EXPECT_EQ(0, workingAdoptions);
    EXPECT_EQ(sourceModule, game->module());
    EXPECT_EQ(sourcePlayer, game->party().player());
    EXPECT_EQ(sourcePlayer, game->getObjectById(sourcePlayer->id()));
    EXPECT_TRUE(game->hasPlayableRuntimeSession());
}

TEST_F(SaveFixture, failed_destination_commit_does_not_adopt_source_working_state) {
    engine.options().graphics.sceneRender = false;
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, commitModuleLoad(_))
        .WillOnce(Throw(ResourceNotFoundException(
            "prepared module changed before commit")));

    EXPECT_FALSE(game->loadModule("module_b"));

    EXPECT_EQ(0, workingAdoptions);
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_FALSE(game->module());
    EXPECT_FALSE(game->hasPlayableRuntimeSession());
}

TEST_F(SaveFixture, reconstruction_is_distinct_from_an_absent_playable_session) {
    TestGameModule::setRuntimeSessionPlayable(*game, false);

    auto result = game->requestManualSave(8, "Reconstructing");

    EXPECT_EQ(SaveStatus::NotAllowed, result.status);
    EXPECT_EQ(SaveEligibilityReason::ReconstructionIncomplete, result.reason);
    EXPECT_FALSE(TestGameModule::hasPendingSave(*game));
}

TEST_F(SaveFixture, hard_eligibility_gates_report_structured_reasons) {
    EXPECT_EQ(SaveEligibilityReason::NotStableExecutionPoint,
              game->saveEligibility(true));

    TestGameModule::setTransitionInProgress(*game, true);
    EXPECT_EQ(SaveEligibilityReason::TransitionInProgress,
              game->saveEligibility());
    TestGameModule::setTransitionInProgress(*game, false);

    TestGameModule::setSaveInProgress(*game, true);
    EXPECT_EQ(SaveEligibilityReason::SaveInProgress,
              game->saveEligibility());
    TestGameModule::setSaveInProgress(*game, false);

    TestGameModule::clearSnapshotPlayers(*game);
    EXPECT_EQ(SaveEligibilityReason::NoPlayer, game->saveEligibility());
}

TEST_F(SaveFixture, module_and_area_are_independent_hard_eligibility_gates) {
    TestGameModule::clearSnapshotArea(*game);
    EXPECT_EQ(SaveEligibilityReason::NoArea, game->saveEligibility());

    TestGameModule::clearSnapshotModule(*game);
    EXPECT_EQ(SaveEligibilityReason::NoModule, game->saveEligibility());
}

TEST_F(SaveFixture, deferred_save_precedes_transition_snapshot_in_the_same_update) {
    std::vector<std::string> events;
    int captures = 0;
    SaveOrchestrationSeams seams;
    seams.captureScreenshot = [&events]() -> std::optional<ByteBuffer> {
        events.push_back("screenshot");
        return std::nullopt;
    };
    seams.captureModule = [&events, &captures](const Game &, const std::string &group) {
        events.push_back(++captures == 1 ? "save-snapshot" : "transition-snapshot");
        if (captures == 2) {
            ModuleSnapshotResult failed;
            failed.error = ModuleSnapshotError::EncodingFailure;
            failed.message = "stop before destination teardown";
            return failed;
        }
        return moduleSnapshot(group);
    };
    seams.captureSaveWide = [this](const Game &, SaveMetadataInput) {
        return saveWideSnapshot(game->module()->name());
    };
    seams.publish = [&events](SaveSlotPackageInput input) {
        events.push_back("publish");
        SaveSlotPublishResult result;
        result.publishedSlot = input.target;
        result.committedWorkingState =
            std::make_shared<const SaveWorkingState>();
        result.durable = true;
        return result;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    // A standing party: a fallen one would start the death sequence.
    player->setMaxHitPoints(10);
    player->setCurrentHitPoints(10);
    ASSERT_EQ(SaveStatus::Accepted, game->requestAutoSave().status);
    game->scheduleModuleTransition("module_b", "");

    game->update(0.016f);

    EXPECT_THAT(events, ElementsAre(
        "screenshot", "save-snapshot", "publish", "transition-snapshot"));
    EXPECT_EQ("module_a", game->module()->name());
}

// A load given up leaves the world it came from going on, and none of the
// time the load took is time that world lived through: the frame after it
// starts a new epoch, whether the load stopped at the snapshot of the module
// being left or before that, at preparing the destination.
TEST_F(SaveFixture, load_given_up_starts_the_clocks_afresh_as_a_finished_one_does) {
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &) {
        ModuleSnapshotResult failed;
        failed.error = ModuleSnapshotError::EncodingFailure;
        failed.message = "injected snapshot failure";
        return failed;
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    // A standing party: a fallen one would start the death sequence.
    player->setMaxHitPoints(10);
    player->setCurrentHitPoints(10);
    game->update(0.016f);
    ASSERT_FALSE(game->consumeTimingDiscontinuity());

    game->scheduleModuleTransition("module_b", "");
    game->update(0.016f);

    EXPECT_EQ("module_a", game->module()->name());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareModuleLoad("module_c", _))
        .WillOnce(Throw(ResourceNotFoundException("injected preparation failure")));
    game->scheduleModuleTransition("module_c", "");
    game->update(0.016f);

    EXPECT_EQ("module_a", game->module()->name());
    EXPECT_TRUE(game->consumeTimingDiscontinuity());
}

TEST(SaveEligibility, rejects_non_playable_and_invalid_semantic_slots) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto noSession = game.requestManualSave(3, "No session");
    EXPECT_EQ(SaveStatus::NotAllowed, noSession.status);
    EXPECT_EQ(SaveEligibilityReason::NoPlayableSession, noSession.reason);

    auto invalid = game.requestManualSave(1000000, "Invalid");
    EXPECT_EQ(SaveEligibilityReason::InvalidSlot, invalid.reason);
}

TEST(SaveSessionState, unsaved_session_has_real_empty_committed_state_and_no_slot) {
    SaveSessionState session;

    EXPECT_FALSE(session.slotDescriptor());
    ASSERT_TRUE(session.workingState());
    EXPECT_TRUE(session.workingState()->resourceIds().empty());
    EXPECT_FALSE(session.findMetadata({"savenfo", ResType::Res}));
}

} // namespace

namespace {

/// Installation holding one structurally complete save slot on disk.
// The load transaction is part of the shared Game lifecycle, so both games
// must observe the same commit boundary.
struct LoadTransactionFixture : TestWithParam<GameID> {
    test::TmpDir root {"reone_save_coordinator_load_transaction"};
    TestEngine engine;
    NiceMock<scene::MockSceneGraph> sceneGraph;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> player;
    std::vector<Portrait> portraitRows;
    SaveSlotDescriptor slot;
    std::shared_ptr<Gff> destinationIfo;
    std::shared_ptr<Gff> destinationAre;
    std::shared_ptr<Gff> destinationGit;
    std::shared_ptr<Layout> emptyLayout {std::make_shared<Layout>()};
    std::vector<std::shared_ptr<scene::CameraSceneNode>> cameraNodes;
    int spawnScriptLookups {0};
    ByteBuffer activeNpcBytes;
    std::vector<std::shared_ptr<HeldPreparation::State>> begun;
    bool saveMissing {false};

    static std::shared_ptr<TwoDA> appearanceTable() {
        TwoDA::Builder builder;
        builder.columns({
            "modeltype", "walkdist", "rundist", "footsteptype",
            "envmap", "race", "racetex"});
        builder.row({"S", "1", "1", "-1", "", "", ""});
        return std::shared_ptr<TwoDA>(builder.build());
    }

    std::unique_ptr<PreparedModuleLoad> preparedDestination(
        const std::string &name = "module_b") {
        return PreparedModuleLoadTestFactory::validated(
            name, destinationIfo, destinationAre, destinationGit);
    }

    void writeRequiredMetadata() {
        auto nfo = Gff::Builder()
                       .field(Gff::Field::newCExoString(
                           "LASTMODULE", "module_b"))
                       .field(Gff::Field::newCExoString(
                           "AREANAME", "module_b"))
                       .build();
        auto nfoBytes = GffWriter(
                            GffFileFormat::v32("NFO "), *nfo)
                            .toBytes();
        std::ofstream nfoFile(
            slot.directory / "savenfo.res", std::ios::binary);
        nfoFile.write(
            nfoBytes.data(), static_cast<std::streamsize>(nfoBytes.size()));

        auto globals = Gff::Builder().build();
        auto globalBytes = GffWriter(
                               GffFileFormat::v32("GVT "), *globals)
                               .toBytes();
        std::ofstream globalFile(
            slot.directory / "globalvars.res", std::ios::binary);
        globalFile.write(
            globalBytes.data(),
            static_cast<std::streamsize>(globalBytes.size()));
    }

    void writeTemplateAutosaveMetadata(
        std::string playerTag = "jolee",
        std::string startWaypoint = "autosave_start",
        uint32_t pauseDay = 7,
        uint32_t pauseTime = 4321) {
        auto params = Gff::Builder()
                          .field(Gff::Field::newCExoString(
                              "STARTWAYPOINT", std::move(startWaypoint)))
                          .field(Gff::Field::newDword(
                              "TIME_PAUSEDAY", pauseDay))
                          .field(Gff::Field::newDword(
                              "TIME_PAUSETIME", pauseTime))
                          .build();
        auto nfo = Gff::Builder()
                       .field(Gff::Field::newCExoString(
                           "LASTMODULE", "module_b"))
                       .field(Gff::Field::newCExoString(
                           "AREANAME", "module_b"))
                       .field(Gff::Field::newByte("PCAUTOSAVE", 1))
                       .field(Gff::Field::newStruct(
                           "AUTOSAVEPARAMS", params))
                       .build();
        auto nfoBytes = GffWriter(
                            GffFileFormat::v32("NFO "), *nfo)
                            .toBytes();
        std::ofstream nfoFile(
            slot.directory / "savenfo.res", std::ios::binary);
        nfoFile.write(
            nfoBytes.data(), static_cast<std::streamsize>(nfoBytes.size()));

        auto globals = Gff::Builder().build();
        auto globalBytes = GffWriter(
                               GffFileFormat::v32("GVT "), *globals)
                               .toBytes();
        std::ofstream globalFile(
            slot.directory / "globalvars.res", std::ios::binary);
        globalFile.write(
            globalBytes.data(),
            static_cast<std::streamsize>(globalBytes.size()));

        auto savedPlayer = Gff::Builder()
                               .field(Gff::Field::newCExoString(
                                   "Tag", std::move(playerTag)))
                               .field(Gff::Field::newDword(
                                   "Appearance_Type", 0))
                               .field(Gff::Field::newWord(
                                   "SoundSetFile", 0xffff))
                               .field(Gff::Field::newByte(
                                   "BodyBag", 0xff))
                               .field(Gff::Field::newByte(
                                   "PerceptionRange", 0xff))
                               .build();
        auto pifo = Gff::Builder()
                        .field(Gff::Field::newList(
                            "Mod_PlayerList", {savedPlayer}))
                        .build();
        auto pifoBytes = GffWriter(
                             GffFileFormat::v32("IFO "), *pifo)
                             .toBytes();
        std::ofstream pifoFile(
            slot.directory / "pifo.ifo", std::ios::binary);
        pifoFile.write(
            pifoBytes.data(), static_cast<std::streamsize>(pifoBytes.size()));

        auto member = Gff::Builder()
                          .field(Gff::Field::newInt(
                              "PT_MEMBER_ID", kNpcPlayer))
                          .field(Gff::Field::newByte(
                              "PT_IS_LEADER", 1))
                          .build();
        auto party = Gff::Builder()
                         .field(Gff::Field::newInt(
                             "PT_CONTROLLED_NP", -1))
                         .field(Gff::Field::newByte(
                             "PT_NUM_MEMBERS", 1))
                         .field(Gff::Field::newList(
                             "PT_MEMBERS", {member}))
                         .build();
        auto partyBytes = GffWriter(
                              GffFileFormat::v32("PT  "), *party)
                              .toBytes();
        std::ofstream partyFile(
            slot.directory / "partytable.res", std::ios::binary);
        partyFile.write(
            partyBytes.data(), static_cast<std::streamsize>(partyBytes.size()));
    }

    void writeActiveNpcWithSavedAction() {
        auto playerMember = Gff::Builder()
                                .field(Gff::Field::newInt(
                                    "PT_MEMBER_ID", kNpcPlayer))
                                .field(Gff::Field::newByte(
                                    "PT_IS_LEADER", 1))
                                .build();
        auto npcMember = Gff::Builder()
                             .field(Gff::Field::newInt("PT_MEMBER_ID", 0))
                             .field(Gff::Field::newByte("PT_IS_LEADER", 0))
                             .build();
        auto available = Gff::Builder()
                             .field(Gff::Field::newByte("PT_NPC_AVAIL", 1))
                             .field(Gff::Field::newByte("PT_NPC_SELECT", 1))
                             .build();
        auto party = Gff::Builder()
                         .field(Gff::Field::newInt("PT_CONTROLLED_NP", -1))
                         .field(Gff::Field::newByte("PT_NUM_MEMBERS", 2))
                         .field(Gff::Field::newList(
                             "PT_MEMBERS", {playerMember, npcMember}))
                         .field(Gff::Field::newList(
                             "PT_AVAIL_NPCS", {available}))
                         .build();
        auto partyBytes = GffWriter(
                              GffFileFormat::v32("PT  "), *party)
                              .toBytes();
        std::ofstream partyFile(
            slot.directory / "partytable.res", std::ios::binary);
        partyFile.write(
            partyBytes.data(), static_cast<std::streamsize>(partyBytes.size()));
        partyFile.close();

        auto seconds = Gff::Builder()
                           .type(1)
                           .field(Gff::Field::newDword("Type", 2))
                           .field(Gff::Field::newFloat("Value", 5.0f))
                           .build();
        auto wait = Gff::Builder()
                        .type(0)
                        .field(Gff::Field::newDword("ActionId", 30))
                        .field(Gff::Field::newWord("GroupActionId", 1))
                        .field(Gff::Field::newWord("NumParams", 1))
                        .field(Gff::Field::newList("Paramaters", {seconds}))
                        .build();
        auto npc = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", "disk_npc"))
                       .field(Gff::Field::newDword("Appearance_Type", 0))
                       .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                       .field(Gff::Field::newByte("BodyBag", 0xff))
                       .field(Gff::Field::newByte("PerceptionRange", 0xff))
                       .field(Gff::Field::newList("ActionList", {wait}))
                       .build();
        activeNpcBytes = GffWriter(
                             GffFileFormat::v32("UTC "), *npc)
                             .toBytes();
        test::writeErf(
            slot.archive,
            ErfWriter::FileType::ERF,
            {{"availnpc0", ResType::Utc,
              std::string(activeNpcBytes.begin(), activeNpcBytes.end())}});
    }

    void SetUp() override {
        engine.init();
        engine.options().graphics.sceneRender = false;
        ON_CALL(engine.sceneModule().graphs(), get(_))
            .WillByDefault(ReturnRef(sceneGraph));
        ON_CALL(sceneGraph, newCamera())
            .WillByDefault(Invoke([this]() {
                auto node = std::make_shared<scene::CameraSceneNode>(
                    sceneGraph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                cameraNodes.push_back(node);
                return node;
            }));
        EXPECT_CALL(engine.resourceModule().layouts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(emptyLayout));
        EXPECT_CALL(engine.resourceModule().strings(), getText(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::string {}));
        EXPECT_CALL(engine.resourceModule().twoDas(), get(_))
            .Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(appearanceTable()));
        EXPECT_CALL(engine.resourceModule().models(), get(_))
            .Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().scripts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &resRef)
                                       -> std::shared_ptr<script::ScriptProgram> {
                if (resRef == "spawn_probe") {
                    ++spawnScriptLookups;
                }
                return nullptr;
            }));
        portraitRows.push_back({"po_live_player", 0, -1, -1, true, 0});
        EXPECT_CALL(engine.gameModule().portraits(), portraits())
            .Times(AnyNumber())
            .WillRepeatedly(ReturnRef(portraitRows));

        game = std::make_unique<Game>(
            GetParam(), root.path, engine.options(), engine.services(), console);
        // A failed load lands on the main menu.
        TestGameModule::installMainMenu(*game);
        TestGameModule::initSnapshotLocalServices(*game);
        area = game->newArea();
        player = game->newCreature();
        TestGameModule::setPortraitRow(*player, portraitRows.front());
        TestGameModule::configureModuleSnapshot(
            *game, area, player, "module_a", "module_a");

        // The engine has to be somewhere recognisable for "the screen did not
        // change" to mean anything.
        TestGameModule::setCurrentScreen(
            *game, static_cast<int>(Game::Screen::InGame));

        auto directory = root.path / "saves" / "000002 - Game1";
        std::filesystem::create_directories(directory);
        test::writeErf(directory / "SAVEGAME.sav", ErfWriter::FileType::ERF, {});
        slot = SaveSlotDescriptor {directory, directory / "SAVEGAME.sav"};

        auto playerRecord = Gff::Builder()
                                .field(Gff::Field::newDword("ObjectId", 100))
                                .build();
        auto areaRecord = Gff::Builder()
                              .field(Gff::Field::newResRef(
                                  "Area_Name", "module_b"))
                              .field(Gff::Field::newDword("ObjectId", 101))
                              .build();
        destinationIfo = Gff::Builder()
                             .field(Gff::Field::newResRef(
                                 "Mod_Entry_Area", "module_b"))
                             .field(Gff::Field::newByte("Mod_IsSaveGame", 1))
                             .field(Gff::Field::newDword(
                                 "Mod_NextObjId0", 2))
                             .field(Gff::Field::newDword64(
                                 "Mod_Effect_NxtId", 1))
                             .field(Gff::Field::newList(
                                 "Mod_PlayerList", {playerRecord}))
                             .field(Gff::Field::newList(
                                 "Mod_Area_list", {areaRecord}))
                             .build();
        destinationAre = Gff::Builder().build();
        destinationGit = Gff::Builder().build();

        auto &director = engine.resourceModule().director();
        EXPECT_CALL(director, prepareModuleLoad(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](
                                       const std::string &name,
                                       std::shared_ptr<const SaveWorkingState>) {
                return preparedDestination(name);
            }));
        EXPECT_CALL(director, commitModuleLoad(_))
            .Times(AnyNumber());
    }

    // Scheduled transitions wait until the test gives them their destination,
    // and each room is read slower than a step is given, so that a
    // transition's load is still reading its rooms a frame after it left its
    // source.
    void holdTransitions() {
        EXPECT_CALL(engine.resourceModule().director(), beginModulePreparation(_, _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &name, std::shared_ptr<const SaveWorkingState>) {
                begun.push_back(std::make_shared<HeldPreparation::State>());
                begun.back()->module = name;
                return std::make_unique<HeldPreparation>(begun.back());
            }));
        auto layout = std::make_shared<Layout>();
        for (const char *name : {"room_a", "room_b", "room_c"}) {
            layout->rooms.push_back({name, glm::vec3(0.0f)});
        }
        EXPECT_CALL(engine.resourceModule().layouts(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(layout));
        EXPECT_CALL(engine.resourceModule().models(), get(StartsWith("room_")))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &) -> std::shared_ptr<graphics::Model> {
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
                return nullptr;
            }));
    }

    // A save whose world is made from its templates, so that it can be
    // restored whole, as often as it is asked for, unless it is missing. The
    // modules played can be left.
    void writeRestorableSave() {
        writeTemplateAutosaveMetadata();
        destinationIfo = Gff::Builder()
                             .field(Gff::Field::newResRef("Mod_Entry_Area", "module_b"))
                             .build();
        auto startWaypoint = Gff::Builder()
                                 .field(Gff::Field::newCExoString("Tag", "autosave_start"))
                                 .build();
        destinationGit = Gff::Builder()
                             .field(Gff::Field::newByte("UseTemplates", 1))
                             .field(Gff::Field::newList("WaypointList", {startWaypoint}))
                             .build();
        auto &director = engine.resourceModule().director();
        EXPECT_CALL(director, prepareGameLoad(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const SaveSlotDescriptor &descriptor) {
                if (saveMissing) {
                    throw ResourceNotFoundException("Save directory not found");
                }
                return std::make_unique<SaveSessionState>(descriptor);
            }));
        EXPECT_CALL(director, committedSaveWorkingState())
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::make_shared<const SaveWorkingState>()));
        SaveOrchestrationSeams seams;
        seams.captureModule = [](const Game &, const std::string &group) {
            return moduleSnapshot(group);
        };
        TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    }

    // A standing party: a fallen one would start the death sequence.
    void standUp() {
        for (const auto &member : game->party().members()) {
            member.creature->setMinOneHP(true);
            member.creature->setCurrentHitPoints(10);
        }
    }
};

} // namespace

// A scheduled transition, its rooms read over several frames, carries the
// party over as a load from one module straight to the next does. Each module
// is left once and entered once.
TEST_P(LoadTransactionFixture, aScheduledTransitionCarriesThePartyOverAsALoadStraightToTheNextDoes) {
    writeTemplateAutosaveMetadata("jolee", "autosave_start", 7, 4321);
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef("Mod_Entry_Area", "module_b"))
                         .build();
    destinationAre = Gff::Builder()
                         .field(Gff::Field::newResRef("OnExit", "exit_probe"))
                         .field(Gff::Field::newResRef("OnEnter", "enter_probe"))
                         .build();
    auto startWaypoint = Gff::Builder()
                             .field(Gff::Field::newCExoString("Tag", "autosave_start"))
                             .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .field(Gff::Field::newList("WaypointList", {startWaypoint}))
                         .build();
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);
    // The working state is kept as the director keeps it: a follower is made
    // again from the roster record its leaving wrote there.
    std::shared_ptr<const SaveWorkingState> working {std::make_shared<const SaveWorkingState>()};
    EXPECT_CALL(director, committedSaveWorkingState())
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&working]() { return working; }));
    EXPECT_CALL(director, adoptSaveWorkingState(_))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&working](auto state) { working = std::move(state); }));
    EXPECT_CALL(director, findSaveWorking(_))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&working](const ResourceId &id) { return working->find(id); }));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"modeltype"}).row({"S"}).build())));
    SaveOrchestrationSeams seams;
    seams.captureModule = [](const Game &, const std::string &group) {
        return moduleSnapshot(group);
    };
    TestGameModule::configureSaveOrchestration(*game, std::move(seams));
    holdTransitions();
    int exits = 0;
    int entries = 0;
    EXPECT_CALL(engine.resourceModule().scripts(), get(AnyOf("exit_probe", "enter_probe")))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&](const std::string &resRef) -> std::shared_ptr<script::ScriptProgram> {
            ++(resRef == "exit_probe" ? exits : entries);
            return nullptr;
        }));
    ASSERT_TRUE(game->loadGame(slot));
    ASSERT_EQ(Game::Screen::InGame, game->currentScreen());
    standUp();

    // The party has an ordinary follower, and in the second game a puppet.
    auto follower = game->newCreature();
    follower->setMinOneHP(true);
    follower->setCurrentHitPoints(10);
    ASSERT_TRUE(game->party().addAvailableMember(0, follower));
    ASSERT_TRUE(game->party().addMember(0, follower));
    if (GetParam() == GameID::TSL) {
        auto puppet = game->newCreature();
        ASSERT_TRUE(game->party().addAvailablePuppet(0, puppet));
        ASSERT_TRUE(game->party().addPuppet(0, puppet));
    }
    // What the party keeps and loses across the leaving of a module: the
    // follower is made again and the one left behind retired, a member that
    // cannot be commanded takes up again what it was doing, and a puppet
    // drops its actions.
    struct Leaving {
        std::shared_ptr<Creature> follower;
        std::shared_ptr<Creature> puppet;
        std::shared_ptr<game::Action> kept;
        std::shared_ptr<game::Action> dropped;
    };
    const auto aboutToLeave = [&]() {
        Leaving leaving;
        leaving.follower = game->party().getMemberByNPC(0);
        EXPECT_TRUE(leaving.follower);
        EXPECT_NE(game->party().player(), leaving.follower);
        const auto &residents = game->module()->area()->getObjectsByType(ObjectType::Creature);
        EXPECT_NE(residents.end(), std::find(residents.begin(), residents.end(), leaving.follower));
        auto leader = game->party().player();
        leader->clearAllActions(true, true);
        leaving.kept = game->newAction<WaitAction>(5.0f);
        leader->addAction(leaving.kept);
        leader->setCommandable(false);
        if (GetParam() == GameID::TSL) {
            leaving.puppet = game->party().getAvailablePuppet(0);
            EXPECT_TRUE(leaving.puppet);
            leaving.dropped = game->newAction<WaitAction>(5.0f);
            leaving.puppet->addAction(leaving.dropped);
        }
        return leaving;
    };
    const auto expectCarriedOver = [&](const Leaving &leaving) {
        auto arrived = game->party().getMemberByNPC(0);
        ASSERT_TRUE(arrived);
        EXPECT_NE(leaving.follower, arrived);
        EXPECT_FALSE(game->isRuntimeObjectLive(*leaving.follower));
        const auto &residents = game->module()->area()->getObjectsByType(ObjectType::Creature);
        EXPECT_EQ(1, std::count(residents.begin(), residents.end(), arrived));
        auto leader = game->party().player();
        EXPECT_TRUE(leaving.kept->isCancelled());
        ASSERT_EQ(1u, leader->actions().size());
        EXPECT_NE(leaving.kept, leader->actions().front());
        EXPECT_TRUE(leader->actions().front()->originalSavedAction());
        if (leaving.puppet) {
            EXPECT_TRUE(leaving.dropped->isCancelled());
            EXPECT_TRUE(leaving.puppet->actions().empty());
            auto arrivedPuppet = game->party().getAvailablePuppet(0);
            ASSERT_TRUE(arrivedPuppet);
            EXPECT_NE(leaving.puppet, arrivedPuppet);
            EXPECT_TRUE(arrivedPuppet->actions().empty());
        }
    };

    // A load puts the party in the world, and one from that module straight
    // to the next carries it over.
    exits = 0;
    entries = 0;
    ASSERT_TRUE(game->loadModule("module_c"));
    standUp();
    game->update(0.016f);
    EXPECT_EQ(1, exits);
    EXPECT_EQ(1, entries);
    auto leaving = aboutToLeave();
    ASSERT_TRUE(game->loadModule("module_e"));
    {
        SCOPED_TRACE("from one module straight to the next");
        expectCarriedOver(leaving);
    }
    standUp();
    game->update(0.016f);
    EXPECT_EQ(2, exits);
    EXPECT_EQ(2, entries);

    // A scheduled transition. The party is looked at in the frame it arrives
    // in, before any of the world's time has passed there.
    leaving = aboutToLeave();
    game->scheduleModuleTransition("module_d", "");
    game->update(0.016f);
    ASSERT_EQ(1u, begun.size());
    begun[0]->candidate = preparedDestination("module_d");
    game->update(0.016f);
    ASSERT_TRUE(game->isTransitionPending());
    ASSERT_FALSE(game->module());
    int frames = 0;
    while (game->isTransitionPending()) {
        ASSERT_LT(++frames, 50);
        game->update(0.016f);
    }
    EXPECT_GE(frames, 2);
    ASSERT_TRUE(game->module());
    EXPECT_EQ("module_d", game->module()->name());
    {
        SCOPED_TRACE("by a scheduled transition");
        expectCarriedOver(leaving);
    }
    standUp();
    game->update(0.016f);

    EXPECT_FALSE(game->isModuleTransitionScheduled());
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
    EXPECT_EQ(3, exits);
    EXPECT_EQ(3, entries);
}

// A room whose model a worker is still reading does not hold a scheduled
// transition's step: the other rooms are read past it, the frame is given
// back while it is all that is left, and it is taken once the worker is done.
TEST_P(LoadTransactionFixture, aScheduledTransitionReadsPastARoomAWorkerIsStillReading) {
    writeRestorableSave();
    holdTransitions();
    auto &models = engine.resourceModule().models();
    std::vector<std::string> taken;
    EXPECT_CALL(models, get(StartsWith("room_")))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&](const std::string &name) -> std::shared_ptr<graphics::Model> {
            taken.push_back(name);
            return nullptr;
        }));
    auto workerReading = std::make_shared<bool>(true);
    models.polled = [&models, workerReading](const std::string &name) -> std::optional<std::shared_ptr<graphics::Model>> {
        if (*workerReading && name == "room_a") {
            return std::nullopt;
        }
        return models.get(name);
    };
    ASSERT_TRUE(game->loadGame(slot));
    standUp();
    // The restore reads its rooms at once, waiting for any being read.
    taken.clear();

    game->scheduleModuleTransition("module_d", "");
    game->update(0.016f);
    ASSERT_EQ(1u, begun.size());
    begun[0]->candidate = preparedDestination("module_d");
    for (int frame = 0; frame < 5; ++frame) {
        game->update(0.016f);
    }

    EXPECT_TRUE(game->isTransitionPending());
    EXPECT_EQ((std::vector<std::string> {"room_b", "room_c"}), taken);

    *workerReading = false;
    game->update(0.016f);

    EXPECT_FALSE(game->isTransitionPending());
    // Then the area is built of the rooms read.
    ASSERT_GE(taken.size(), 3u);
    EXPECT_EQ((std::vector<std::string> {"room_b", "room_c", "room_a"}), std::vector<std::string>(taken.begin(), taken.begin() + 3));
    ASSERT_TRUE(game->module());
    EXPECT_EQ("module_d", game->module()->name());
}

// The rooms of a scheduled transition read through the model provider itself,
// with what it reads ahead on a worker. Two rooms are built on one model the
// worker is still reading: one the worker made, and one still queued behind
// it, as is a third. None holds up the step, which comes back for them once
// the worker is done.
TEST_P(LoadTransactionFixture, aScheduledTransitionDoesNotWaitOnAWorkerReadingAModelItsRoomsAreBuiltOn) {
    writeRestorableSave();
    holdTransitions();
    ASSERT_TRUE(game->loadGame(slot));
    standUp();

    ErfWriter erf;
    for (const auto &[name, builtOn] : std::vector<std::pair<std::string, std::string>> {
             {"base", "NULL"}, {"room_a", "base"}, {"room_b", "base"}, {"room_c", "NULL"}}) {
        auto files = test::modelFiles(name, builtOn);
        erf.add(ErfWriter::Resource {name, ResType::Mdl, files.mdl});
        erf.add(ErfWriter::Resource {name, ResType::Mdx, files.mdx});
    }
    ByteBuffer archive;
    MemoryOutputStream archiveStream(archive);
    erf.save(ErfWriter::FileType::ERF, archiveStream);
    ResourceReplacements replacements;
    ReplacementResources sources(std::make_unique<Resources>(), replacements);
    sources.addMemERF(archive, ResourceOwner::Global);
    graphics::GraphicsOptions options;
    resource::Textures textures(options, sources);
    JobService jobs([]() {
        JobServiceOptions jobOptions;
        jobOptions.workers = 1;
        return jobOptions;
    }());
    Models provider(textures, sources, &jobs);

    // The worker reads room_a, then is held reading base.
    std::shared_ptr<IResources> detached = sources.detached({});
    auto through = std::make_shared<NiceMock<MockResources>>();
    test::Gate baseStarted;
    test::Gate releaseBase;
    ON_CALL(*through, size(_)).WillByDefault([detached](const ResourceId &id) { return detached->size(id); });
    ON_CALL(*through, find(_)).WillByDefault([&, detached](const ResourceId &id) {
        if (id == ResourceId("base", ResType::Mdl)) {
            baseStarted.open();
            releaseBase.wait();
        }
        return detached->find(id);
    });
    // The game asks the provider, and is told a room is ready when the
    // provider has its model; it is given none, as the fixture's scene
    // cannot build rooms of models.
    auto &models = engine.resourceModule().models();
    EXPECT_CALL(models, get(StartsWith("room_")))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&provider](const std::string &name) -> std::shared_ptr<graphics::Model> {
            provider.get(name);
            return nullptr;
        }));
    models.polled = [&provider](const std::string &name) -> std::optional<std::shared_ptr<graphics::Model>> {
        if (!provider.poll(name)) {
            return std::nullopt;
        }
        return std::shared_ptr<graphics::Model>();
    };
    auto reading = provider.readAhead(through, {"room_a", "room_b", "room_c"}, 1);
    provider.adopt(reading);
    baseStarted.wait();
    // Should a step wait on the worker, the worker is let go so that the test
    // fails rather than hang.
    std::atomic_bool done {false};
    std::thread opener([&]() {
        while (!done && reading->stats().waitedFor == 0) {
            std::this_thread::yield();
        }
        releaseBase.open();
    });

    game->scheduleModuleTransition("module_d", "");
    game->update(0.016f);
    ASSERT_EQ(1u, begun.size());
    begun[0]->candidate = preparedDestination("module_d");
    for (int frame = 0; frame < 5; ++frame) {
        game->update(0.016f);
    }
    auto whileHeld = reading->stats();
    EXPECT_TRUE(game->isTransitionPending());
    EXPECT_EQ(0, whileHeld.waitedFor) << "a step waited on the worker";
    EXPECT_GT(whileHeld.cameBack, 0);

    done = true;
    opener.join();
    jobs.wait(submitJob(jobs, {}, [](const JobContext &) {}));
    for (int frame = 0; frame < 5 && game->isTransitionPending(); ++frame) {
        game->update(0.016f);
    }

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_EQ(0, reading->stats().waitedFor);
    for (const char *name : {"room_a", "room_b"}) {
        auto room = provider.get(name);
        ASSERT_TRUE(room) << name;
        ASSERT_TRUE(room->superModel()) << name;
        EXPECT_EQ("base", room->superModel()->name()) << name;
    }
    provider.endPreparation();
    EXPECT_EQ(0u, provider.preparationMemory().reserved());
    models.polled = nullptr;
    Mock::VerifyAndClearExpectations(&models);
}

// A save restored ends a transition scheduled but not yet taken up, with the
// session it was asked in. A save that cannot be prepared leaves it
// scheduled.
TEST_P(LoadTransactionFixture, aRestoredSaveEndsAScheduledTransitionNotYetTakenUp) {
    writeRestorableSave();
    holdTransitions();
    EXPECT_CALL(engine.resourceModule().director(), commitGameLoad(_)).Times(2);
    ASSERT_TRUE(game->loadGame(slot));
    standUp();
    game->scheduleModuleTransition("module_c", "");

    saveMissing = true;
    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);
    EXPECT_TRUE(game->isModuleTransitionScheduled());
    EXPECT_FALSE(game->isTransitionPending());

    saveMissing = false;
    ASSERT_TRUE(game->loadGame(slot));
    standUp();
    EXPECT_FALSE(game->isModuleTransitionScheduled());
    game->update(0.25f);

    EXPECT_TRUE(begun.empty());
    EXPECT_FALSE(game->isTransitionPending());
    ASSERT_TRUE(game->module());
    EXPECT_EQ("module_b", game->module()->name());
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

// A restore whose loading picture fails to come up ends at the main menu.
TEST_P(LoadTransactionFixture, aRestoreWhosePictureFailsRetiresToTheMainMenu) {
    writeRestorableSave();
    EXPECT_CALL(engine.resourceModule().director(), commitGameLoad(_)).Times(2).WillRepeatedly(Return());
    ASSERT_TRUE(game->loadGame(slot));
    standUp();
    engine.options().graphics.gamma = 2.0f;
    EXPECT_CALL(engine.graphicsModule().context(), viewport())
        .WillOnce(Throw(std::runtime_error("injected draw failure")));

    EXPECT_FALSE(game->loadGame(slot));
    engine.options().graphics.gamma = 1.0f;

    EXPECT_FALSE(game->isTransitionPending());
    EXPECT_FALSE(game->module());
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
}

TEST_P(LoadTransactionFixture, aPreCommitFailureLeavesTheRunningSessionAuthoritative) {
    // given a load whose candidate cannot even be opened
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Throw(ResourceNotFoundException("Save directory not found")));

    // nothing may be committed or retired on the way out
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    EXPECT_CALL(director, onNewGame()).Times(0);
    EXPECT_CALL(director, commitModuleLoad(_)).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto *modulePtr = game->module().get();
    auto *playerPtr = game->party().player().get();
    auto screen = game->currentScreen();

    // when
    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);

    // then the session the player was in is still the one that is running
    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(modulePtr, game->module().get());
    EXPECT_EQ(playerPtr, game->party().player().get());
    EXPECT_EQ(screen, game->currentScreen());
    EXPECT_NE(Game::Screen::None, game->currentScreen());
}

TEST_P(LoadTransactionFixture, aMissingRequiredSaveRecordFailsBeforeTheCommitBoundary) {
    // given a slot whose archive opens but which carries no savenfo.res.
    // Validating it only after the reset is what used to strand the engine.
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([this](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    EXPECT_CALL(director, onNewGame()).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto *modulePtr = game->module().get();

    // when
    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);

    // then
    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(modulePtr, game->module().get());
}

TEST_P(LoadTransactionFixture, anAutosaveWithoutItsPlayerFailsBeforeTheCommitBoundary) {
    // The player of an autosave is in its pifo.ifo, whether or not the game
    // had saved the module it was taken on entering.
    writeTemplateAutosaveMetadata();
    ASSERT_TRUE(std::filesystem::remove(slot.directory / "pifo.ifo"));

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillRepeatedly(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto *modulePtr = game->module().get();
    for (int useTemplates : {0, 1}) {
        SCOPED_TRACE(useTemplates);
        destinationGit = Gff::Builder()
                             .field(Gff::Field::newByte("UseTemplates", useTemplates))
                             .build();

        EXPECT_THROW(game->loadGame(slot), ValidationException);

        EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
        EXPECT_EQ(modulePtr, game->module().get());
    }
}

TEST_P(LoadTransactionFixture, invalidDestinationStructureLeavesTheRunningWorldUntouched) {
    writeRequiredMetadata();
    destinationGit.reset();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    EXPECT_CALL(director, onNewGame()).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto moduleBefore = game->module();
    auto playerBefore = game->party().player();
    auto screenBefore = game->currentScreen();

    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);

    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(moduleBefore, game->module());
    EXPECT_EQ(playerBefore, game->party().player());
    EXPECT_EQ(playerBefore, game->getObjectById(playerBefore->id()));
    EXPECT_EQ(screenBefore, game->currentScreen());
}

TEST_P(LoadTransactionFixture, duplicateSavedIdentityFailsBeforeSessionPublication) {
    writeRequiredMetadata();
    auto duplicatePlayer = Gff::Builder()
                               .field(Gff::Field::newDword("ObjectId", 101))
                               .build();
    auto duplicateArea = Gff::Builder()
                             .field(Gff::Field::newResRef(
                                 "Area_Name", "module_b"))
                             .field(Gff::Field::newDword("ObjectId", 101))
                             .build();
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .field(Gff::Field::newByte("Mod_IsSaveGame", 1))
                         .field(Gff::Field::newList(
                             "Mod_PlayerList", {duplicatePlayer}))
                         .field(Gff::Field::newList(
                             "Mod_Area_list", {duplicateArea}))
                         .build();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    EXPECT_CALL(director, onNewGame()).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto moduleBefore = game->module();
    auto playerBefore = game->party().player();

    EXPECT_THROW(game->loadGame(slot), ValidationException);

    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(moduleBefore, game->module());
    EXPECT_EQ(playerBefore, game->party().player());
}

TEST_P(LoadTransactionFixture, invalidPartyCandidateDoesNotMutatePublishedParty) {
    writeRequiredMetadata();
    auto partyTable = Gff::Builder()
                          .field(Gff::Field::newInt(
                              "PT_CONTROLLED_NP", 999))
                          .build();
    auto partyBytes = GffWriter(
                          GffFileFormat::v32("PT  "), *partyTable)
                          .toBytes();
    std::ofstream partyFile(
        slot.directory / "partytable.res", std::ios::binary);
    partyFile.write(
        partyBytes.data(),
        static_cast<std::streamsize>(partyBytes.size()));
    partyFile.close();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    EXPECT_CALL(director, onNewGame()).Times(0);

    auto generation = TestGameModule::runtimeSessionGeneration(*game);
    auto playerBefore = game->party().player();

    EXPECT_THROW(game->loadGame(slot), ValidationException);

    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(playerBefore, game->party().player());
    EXPECT_EQ(playerBefore, game->getObjectById(playerBefore->id()));
}

TEST_P(LoadTransactionFixture, preparationConsumesTheDiscoveredDescriptorVerbatim) {
    // given the slot discovered by indexing. Reducing it to a name here would
    // let the loader resolve a different directory than the list offered.
    auto &director = engine.resourceModule().director();
    std::filesystem::path seen;
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([&](const SaveSlotDescriptor &descriptor) {
            seen = descriptor.directory;
            throw ResourceNotFoundException("stop after capturing identity");
            return std::unique_ptr<SaveSessionState>();
        }));
    EXPECT_CALL(director, onGameLoad(An<std::string_view>())).Times(0);

    // when
    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);

    // then
    EXPECT_EQ(slot.directory, seen);
}

TEST_P(LoadTransactionFixture, aFailedLoadDoesNotPreventALaterOne) {
    // given one rejected candidate followed by another attempt
    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Throw(ResourceNotFoundException("Save directory not found")))
        .WillOnce(Throw(ResourceNotFoundException("Save directory not found")));

    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);

    // when the player tries again
    // then the second attempt still reaches preparation rather than finding a
    // half-dismantled engine
    EXPECT_THROW(game->loadGame(slot), ResourceNotFoundException);
    EXPECT_EQ("module_a", game->module()->name());
}

TEST_P(LoadTransactionFixture, aPostCommitFailureLandsOnADeliberateScreen) {
    // given a candidate good enough to commit, which then fails while the
    // destination module is being mounted. The previous session is already
    // gone at that point and cannot be brought back, so the only question is
    // whether the engine ends up somewhere intentional.
    auto nfo = Gff::Builder()
                   .field(Gff::Field::newCExoString("LASTMODULE", "module_b"))
                   .field(Gff::Field::newCExoString("AREANAME", "module_b"))
                   .build();
    auto nfoBytes = GffWriter(GffFileFormat::v32("NFO "), *nfo).toBytes();
    std::ofstream nfoFile(slot.directory / "savenfo.res", std::ios::binary);
    nfoFile.write(nfoBytes.data(), static_cast<std::streamsize>(nfoBytes.size()));
    nfoFile.close();

    auto globals = Gff::Builder().build();
    auto globalBytes = GffWriter(GffFileFormat::v32("GVT "), *globals).toBytes();
    std::ofstream globalFile(slot.directory / "globalvars.res", std::ios::binary);
    globalFile.write(globalBytes.data(), static_cast<std::streamsize>(globalBytes.size()));
    globalFile.close();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);
    EXPECT_CALL(director, commitModuleLoad(_))
        .WillOnce(Throw(ResourceNotFoundException("module changed before commit")));

    // when the failure lands after the commit boundary
    EXPECT_FALSE(game->loadGame(slot));

    // then nothing of either session is left half-built, and the engine is not
    // sitting on the blank screen an abandoned session renders as
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_NE(Game::Screen::None, game->currentScreen());
    EXPECT_FALSE(game->module());
    EXPECT_FALSE(game->hasPlayableRuntimeSession());
}

TEST_P(LoadTransactionFixture, saveResourceCommitFailureAlsoLandsOnADeliberateScreen) {
    writeRequiredMetadata();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_))
        .WillOnce(Throw(ResourceNotFoundException(
            "candidate save changed before commit")));
    EXPECT_CALL(director, commitModuleLoad(_)).Times(0);

    EXPECT_FALSE(game->loadGame(slot));

    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_FALSE(game->module());
    EXPECT_FALSE(game->hasPlayableRuntimeSession());
}

TEST_P(LoadTransactionFixture, installedModuleFallbackRemainsValidAtPreflight) {
    writeTemplateAutosaveMetadata();
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .build();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);
    EXPECT_CALL(director, commitModuleLoad(_))
        .WillOnce(Throw(ResourceNotFoundException(
            "stop after proving optional module snapshot acceptance")));

    auto generation = TestGameModule::runtimeSessionGeneration(*game);

    EXPECT_FALSE(game->loadGame(slot));

    EXPECT_NE(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
}

TEST_P(LoadTransactionFixture, templateAutosavePreparationSeparatesSessionAndWorldIdentity) {
    writeTemplateAutosaveMetadata("jolee", "autosave_start", 7, 4321);
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .field(Gff::Field::newByte("Mod_IsSaveGame", 1))
                         .field(Gff::Field::newDword(
                             "Mod_MinPerHour", 5))
                         .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .build();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(0);
    const auto generation = TestGameModule::runtimeSessionGeneration(*game);
    const auto registrySize = TestGameModule::objectRegistrySize(*game);

    int context = -1;
    std::string playerTag;
    bool playerHasObjectId = true;
    std::string startWaypoint;
    uint32_t pauseDay = 0;
    uint32_t pauseTime = 0;
    TestGameModule::inspectPreparedSaveLoad(
        *game,
        slot,
        context,
        playerTag,
        playerHasObjectId,
        startWaypoint,
        pauseDay,
        pauseTime);

    EXPECT_EQ(static_cast<int>(ModuleLoadContext::InitialTemplateRestore),
              context);
    EXPECT_EQ("jolee", playerTag);
    EXPECT_FALSE(playerHasObjectId);
    EXPECT_EQ("autosave_start", startWaypoint);
    EXPECT_EQ(7u, pauseDay);
    EXPECT_EQ(4321u, pauseTime);
    EXPECT_EQ(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_EQ(registrySize, TestGameModule::objectRegistrySize(*game));
}

TEST_P(LoadTransactionFixture, retailShapedTemplateAutosaveRestoresAPlayableFreshWorld) {
    writeTemplateAutosaveMetadata("jolee", "autosave_start", 7, 4321);
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .field(Gff::Field::newFloat("Mod_Entry_X", 11.0f))
                         .field(Gff::Field::newFloat("Mod_Entry_Y", 22.0f))
                         .field(Gff::Field::newDword(
                             "Mod_MinPerHour", 2))
                         .build();
    auto spawned = Gff::Builder()
                       .field(Gff::Field::newResRef(
                           "TemplateResRef", "fresh_spawn"))
                       .build();
    auto spawnedTemplate = Gff::Builder()
                               .field(Gff::Field::newCExoString("Tag", "fresh_spawn"))
                               .field(Gff::Field::newResRef(
                                   "ScriptSpawn", "spawn_probe"))
                               .field(Gff::Field::newDword(
                                   "Appearance_Type", 0))
                               .field(Gff::Field::newWord(
                                   "SoundSetFile", 0xffff))
                               .field(Gff::Field::newByte("BodyBag", 0xff))
                               .field(Gff::Field::newByte(
                                   "PerceptionRange", 0xff))
                               .build();
    auto startWaypoint = Gff::Builder()
                             .field(Gff::Field::newCExoString(
                                 "Tag", "autosave_start"))
                             .field(Gff::Field::newFloat(
                                 "XPosition", 33.0f))
                             .field(Gff::Field::newFloat(
                                 "YPosition", 44.0f))
                             .field(Gff::Field::newFloat(
                                 "XOrientation", 0.0f))
                             .field(Gff::Field::newFloat(
                                 "YOrientation", 1.0f))
                             .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .field(Gff::Field::newList(
                             "Creature List", {spawned}))
                         .field(Gff::Field::newList(
                             "WaypointList", {startWaypoint}))
                         .build();
    // An instance placed from a template takes everything but where it
    // stands from its template.
    ON_CALL(engine.resourceModule().gffs(), get("fresh_spawn", ResType::Utc))
        .WillByDefault(Return(spawnedTemplate));

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);

    ASSERT_TRUE(game->loadGame(slot));

    EXPECT_TRUE(game->hasPlayableRuntimeSession());
    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
    ASSERT_TRUE(game->module());
    EXPECT_EQ("module_b", game->module()->name());
    ASSERT_TRUE(game->party().player());
    EXPECT_EQ("jolee", game->party().player()->tag());
    EXPECT_FALSE(game->party().player()->serializedObjectIdentity());
    EXPECT_EQ(game->party().player(),
              game->module()->area()->getTaggedObject("jolee"));
    EXPECT_EQ(7u, game->worldTimeDay());
    EXPECT_EQ(4321u, game->worldTimeOfDay());
    EXPECT_FLOAT_EQ(33.0f, game->party().player()->position().x);
    EXPECT_FLOAT_EQ(44.0f, game->party().player()->position().y);
    EXPECT_EQ(0, spawnScriptLookups);
    game->module()->area()->runSpawnScripts();
    EXPECT_EQ(1, spawnScriptLookups);
    auto fresh = game->module()->area()->getTaggedObject("fresh_spawn");
    ASSERT_TRUE(fresh);
    EXPECT_FALSE(fresh->serializedObjectIdentity());
}

TEST_P(LoadTransactionFixture, diskRestoreClearsSpawnedDetachedNpcActions) {
    writeTemplateAutosaveMetadata("player", "autosave_start", 7, 4321);
    writeActiveNpcWithSavedAction();
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .build();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);
    EXPECT_CALL(director, findSaveWorking(_))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([this](const ResourceId &id)
                                   -> std::optional<Resource> {
            if (id != ResourceId("availnpc0", ResType::Utc)) {
                return std::nullopt;
            }
            return Resource {activeNpcBytes};
        }));

    ASSERT_TRUE(game->loadGame(slot));

    auto npc = game->party().getMemberByNPC(0);
    ASSERT_TRUE(npc);
    EXPECT_EQ("disk_npc", npc->tag());
    EXPECT_TRUE(npc->actions().empty());
}

// Quitting as a save's loading screen comes up finds the session it came from
// already ended, so the half-restored one is retired rather than shown under
// the screen the load started from.
TEST_P(LoadTransactionFixture, quittingAsADiskRestoreStartsRetiresIt) {
    writeTemplateAutosaveMetadata();
    destinationIfo = Gff::Builder()
                         .field(Gff::Field::newResRef(
                             "Mod_Entry_Area", "module_b"))
                         .build();
    destinationGit = Gff::Builder()
                         .field(Gff::Field::newByte("UseTemplates", 1))
                         .build();

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([](const SaveSlotDescriptor &descriptor) {
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, commitGameLoad(_)).Times(1);
    game->setLoadFramePump([]() { return false; });

    EXPECT_FALSE(game->loadGame(slot));

    EXPECT_EQ(Game::Screen::MainMenu, game->currentScreen());
    EXPECT_FALSE(game->module());
}

TEST_P(LoadTransactionFixture, aCommittedLoadReplacesTheRunningSessionInOrder) {
    // given a candidate that gets past validation
    auto nfo = Gff::Builder()
                   .field(Gff::Field::newCExoString("LASTMODULE", "module_b"))
                   .field(Gff::Field::newCExoString("AREANAME", "module_b"))
                   .build();
    auto nfoBytes = GffWriter(GffFileFormat::v32("NFO "), *nfo).toBytes();
    std::ofstream nfoFile(slot.directory / "savenfo.res", std::ios::binary);
    nfoFile.write(nfoBytes.data(), static_cast<std::streamsize>(nfoBytes.size()));
    nfoFile.close();

    auto globals = Gff::Builder().build();
    auto globalBytes = GffWriter(GffFileFormat::v32("GVT "), *globals).toBytes();
    std::ofstream globalFile(slot.directory / "globalvars.res", std::ios::binary);
    globalFile.write(globalBytes.data(), static_cast<std::streamsize>(globalBytes.size()));
    globalFile.close();

    auto *modulePtr = game->module().get();
    auto generation = TestGameModule::runtimeSessionGeneration(*game);

    // The candidate is built while the old session is still authoritative, the
    // old session is retired next, and only then is the candidate published.
    // Recorded as call order rather than a strict sequence: retiring to the
    // safe terminal state resets the game a second time, which a saturating
    // InSequence expectation would reject.
    int step = 0;
    int prepared = 0;
    int modulePrepared = 0;
    int retired = 0;
    int committed = 0;

    auto &director = engine.resourceModule().director();
    EXPECT_CALL(director, prepareGameLoad(_))
        .WillOnce(Invoke([&](const SaveSlotDescriptor &descriptor) {
            prepared = ++step;
            return std::make_unique<SaveSessionState>(descriptor);
        }));
    EXPECT_CALL(director, prepareModuleLoad("module_b", _))
        .WillOnce(Invoke([&](
                               const std::string &name,
                               std::shared_ptr<const SaveWorkingState>) {
            modulePrepared = ++step;
            return preparedDestination(name);
        }));
    EXPECT_CALL(director, onNewGame())
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&]() {
            if (retired == 0) {
                retired = ++step;
            }
        }));
    EXPECT_CALL(director, commitGameLoad(_))
        .WillOnce(Invoke([&](std::unique_ptr<SaveSessionState>) {
            committed = ++step;
        }));
    EXPECT_CALL(director, commitModuleLoad(_))
        .WillOnce(Throw(ResourceNotFoundException(
            "stop after observing session publication")));
    // when the load reaches the commit boundary
    EXPECT_FALSE(game->loadGame(slot));

    // then the session that was running has genuinely been replaced rather
    // than merely disturbed
    EXPECT_NE(generation, TestGameModule::runtimeSessionGeneration(*game));
    EXPECT_NE(modulePtr, game->module().get());

    // validation precedes retirement, retirement precedes publication
    ASSERT_GT(prepared, 0);
    ASSERT_GT(modulePrepared, 0);
    ASSERT_GT(retired, 0);
    ASSERT_GT(committed, 0);
    EXPECT_LT(prepared, retired);
    EXPECT_LT(modulePrepared, retired);
    EXPECT_LT(retired, committed);
}

namespace {

// A game in play whose autosaves end as the test says, with a message box that
// can be read.
struct AutosaveFailureFixture : LoadTransactionFixture {
    void SetUp() override {
        LoadTransactionFixture::SetUp();
        auto &options = engine.options().graphics;
        screens = std::make_unique<ScreenResources>(options, engine.sceneModule(), engine.graphicsModule(), engine.resourceModule());
        fontContext = std::make_unique<graphics::Context>(options);
        uniforms = std::make_unique<graphics::Uniforms>(*fontContext);
        auto font = std::make_shared<graphics::Font>(*fontContext, meshes, shaders, statistic, *uniforms);
        font->load(blankTexture());
        EXPECT_CALL(static_cast<MockFonts &>(engine.services().resource.fonts), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(font));
        EXPECT_CALL(engine.guiModule().guis(), load(_, _)).Times(AnyNumber());
        EXPECT_CALL(engine.guiModule().guis(), load(StartsWith("confirm"), _))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](const std::string &name, std::function<void(gui::IGUI &)> preload) {
                return screens->get(name, std::move(preload));
            }));
        EXPECT_CALL(engine.resourceModule().strings(), getText(1472))
            .Times(AnyNumber())
            .WillRepeatedly(Return("Autosave"));
        EXPECT_CALL(engine.resourceModule().director(), moduleSaveRules(_))
            .Times(AnyNumber())
            .WillRepeatedly(Return(ModuleSaveRules {}));
        writeRestorableSave();
        SaveOrchestrationSeams seams;
        seams.captureModule = [](const Game &, const std::string &group) {
            return moduleSnapshot(group);
        };
        seams.captureSaveWide = [](const Game &, SaveMetadataInput) {
            return saveWideSnapshot();
        };
        seams.publish = [this](SaveSlotPackageInput input) {
            ++attempts;
            SaveSlotPublishResult result;
            if (writeFails) {
                result.error = SaveSlotPublishError::TransactionFailure;
                result.message = "Short write to /a/private/path";
                return result;
            }
            result.publishedSlot = input.target;
            result.committedWorkingState = std::make_shared<const SaveWorkingState>();
            result.durable = true;
            result.cleanupPending = cleanupPending;
            return result;
        };
        TestGameModule::configureSaveOrchestration(*game, std::move(seams));
        ASSERT_TRUE(game->loadGame(slot));
        play();
    }

    // The box's screen goes with the game, and before what it is drawn with.
    void TearDown() override {
        game.reset();
        LoadTransactionFixture::TearDown();
    }

    static std::shared_ptr<graphics::Texture> blankTexture() {
        auto texture = std::make_shared<graphics::Texture>("font", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
        texture->setPixels(1, 1, graphics::PixelFormat::RGBA8, graphics::Texture::Layer {std::make_shared<ByteBuffer>(4, '\0')});
        graphics::Texture::Features features;
        features.fontHeight = 0.12f;
        texture->setFeatures(std::move(features));
        return texture;
    }

    void play() {
        standUp();
        game->update(0.016f);
    }

    void enterWithAutosave(const std::string &module, ModuleAutosave rule = ModuleAutosave::Always) {
        ModuleSaveRules rules;
        rules.autosaveOnEnter = rule;
        EXPECT_CALL(engine.resourceModule().director(), moduleSaveRules(module))
            .Times(AnyNumber())
            .WillRepeatedly(Return(rules));
        ASSERT_TRUE(game->loadModule(module));
        ASSERT_EQ(module, game->module()->name());
    }

    void autosaveFromScript() {
        game->requestScriptAutoSave();
        play();
        play();
        ASSERT_EQ(SaveKind::Auto, game->lastSaveResult()->kind);
    }

    /** What the message box says, its lines one after another; nothing while none is up. */
    std::string shownMessage() {
        if (!game->isMessageBoxUp()) {
            return "";
        }
        auto box = screens->screens.at(GetParam() == GameID::TSL ? "confirm_p" : "confirm");
        auto message = std::static_pointer_cast<gui::ListBox>(box->findControl("LB_MESSAGE"));
        std::string text;
        for (int i = 0; i < message->getItemCount(); ++i) {
            text += message->getItemAt(i).text + "|";
        }
        return text;
    }

    std::unique_ptr<ScreenResources> screens;
    std::unique_ptr<graphics::Context> fontContext;
    graphics::Statistic statistic;
    graphics::MeshRegistry meshes {statistic};
    graphics::ShaderRegistry shaders;
    std::unique_ptr<graphics::Uniforms> uniforms;
    int attempts {0};
    bool writeFails {true};
    bool cleanupPending {false};
};

} // namespace

// The failed autosave of entering a module lets the party arrive, and is told
// of there, once: with what failed, and not where on the disk it did.
TEST_P(AutosaveFailureFixture, aFailedAutosaveOfEnteringAModuleIsToldOnArrival) {
    enterWithAutosave("module_c");
    EXPECT_FALSE(game->isMessageBoxUp());

    play();

    EXPECT_THAT(shownMessage(), AllOf(HasSubstr("Autosave"), HasSubstr("could not be written"), Not(HasSubstr("private"))));
    EXPECT_TRUE(game->isPausedAtFrameEnd());

    game->closeMessagePopup();
    play();
    play();

    EXPECT_FALSE(game->isMessageBoxUp());
    EXPECT_FALSE(game->isPausedAtFrameEnd());
}

TEST_P(AutosaveFailureFixture, aFailedEntryAutosaveRestartsTheInterval) {
    TestGameModule::advancePlayedTime(*game, 15.0f * 60.0f);
    enterWithAutosave("module_c", ModuleAutosave::WhenDue);
    ASSERT_EQ(1, attempts);
    play();
    EXPECT_THAT(shownMessage(), HasSubstr("could not be written"));
    game->closeMessagePopup();
    play();

    enterWithAutosave("module_d", ModuleAutosave::WhenDue);
    EXPECT_EQ(1, attempts);
    play();
    EXPECT_FALSE(game->isMessageBoxUp());

    TestGameModule::advancePlayedTime(*game, 15.0f * 60.0f);
    enterWithAutosave("module_c", ModuleAutosave::WhenDue);
    EXPECT_EQ(2, attempts);
    enterWithAutosave("module_d");
    EXPECT_EQ(3, attempts);
}

// It is tried whatever the room, so a full disk shows as a write that failed.
TEST_P(AutosaveFailureFixture, anAutosaveThatFailedForWantOfRoomSaysSo) {
    TestGameModule::setEstimatedSaveSize(*game, std::numeric_limits<uint64_t>::max());

    enterWithAutosave("module_c");
    play();

    EXPECT_THAT(shownMessage(), HasSubstr("not enough free space"));
}

// A script's autosave is told of in play, one that fails as one that is
// dropped before it is asked for: here the room cannot be measured.
TEST_P(AutosaveFailureFixture, aScriptsAutosaveThatFailsOrIsDroppedIsTold) {
    autosaveFromScript();
    EXPECT_THAT(shownMessage(), HasSubstr("could not be written"));
    game->closeMessagePopup();
    play();
    ASSERT_FALSE(game->isMessageBoxUp());

    std::filesystem::remove_all(root.path);
    game->requestScriptAutoSave();
    play();

    EXPECT_THAT(shownMessage(), HasSubstr("cannot be saved"));
}

// It waits for a conversation the arrival asked for, before that has the screen
// too, for the credits, which have the keys, and for a box that is up. It is
// told again when a screen takes its own box away before the player has closed
// it.
TEST_P(AutosaveFailureFixture, aFailedAutosaveIsToldUntilThePlayerClosesIt) {
    enterWithAutosave("module_c");
    game->setDialogUnderWay(true);
    play();
    EXPECT_FALSE(game->isMessageBoxUp());
    game->setDialogUnderWay(false);
    EXPECT_CALL(engine.guiModule().guis(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.guiModule().guis(), get(StartsWith("credits"), _))
        .WillOnce(Invoke([this](const std::string &name, std::function<void(gui::IGUI &)> preload) {
            return screens->get(name, std::move(preload));
        }));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("credits"))
        .WillOnce(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"name"}).row({"1"}).build())));
    game->startCreditSequence(false, "");
    ASSERT_EQ(InputClass::Menu, game->inputClass());
    play();
    EXPECT_FALSE(game->isMessageBoxUp());
    game->handle(input::Event::newKeyDown(input::KeyEvent(true, input::KeyCode::Return, 0, false)));
    game->showMessagePopup("Another message");
    play();
    EXPECT_THAT(shownMessage(), HasSubstr("Another message"));
    game->closeMessagePopup();
    play();
    ASSERT_THAT(shownMessage(), HasSubstr("Autosave"));

    // Another module takes the screen, box and all; its own autosave is not due.
    ASSERT_TRUE(game->loadModule("module_d"));
    ASSERT_FALSE(game->isMessageBoxUp());
    play();
    EXPECT_THAT(shownMessage(), HasSubstr("Autosave"));
}

// Another save leaves the autosave as old as it was, so its failure is still
// told, and told again when a screen takes the box away. A later autosave makes
// it good, also while the box is up.
TEST_P(AutosaveFailureFixture, onlyALaterAutosaveMakesAFailedOneGood) {
    enterWithAutosave("module_c");
    game->setDialogUnderWay(true);
    writeFails = false;
    const auto save = [this](SaveKind kind) {
        game->requestSave({kind, 5, "Another save"});
        play();
        ASSERT_EQ(kind, game->lastSaveResult()->kind);
        ASSERT_TRUE(game->lastSaveResult()->durable);
    };
    save(SaveKind::Manual);
    save(SaveKind::Quick);
    save(SaveKind::Developer);
    game->setDialogUnderWay(false);
    play();
    ASSERT_THAT(shownMessage(), HasSubstr("Autosave"));

    save(SaveKind::Developer);
    ASSERT_TRUE(game->loadModule("module_d"));
    play();
    ASSERT_THAT(shownMessage(), HasSubstr("Autosave"));

    save(SaveKind::Auto);
    ASSERT_TRUE(game->loadModule("module_c"));
    play();
    EXPECT_FALSE(game->isMessageBoxUp());
}

// Nothing is told of an autosave that was made, its cleanup done or not, of one
// that a later autosave made good, or of one that failed in a game since left.
TEST_P(AutosaveFailureFixture, nothingIsToldOfAnAutosaveMadeOrMadeGoodOrOfAGameLeft) {
    writeFails = false;
    enterWithAutosave("module_c");
    play();
    EXPECT_FALSE(game->isMessageBoxUp());
    cleanupPending = true;
    autosaveFromScript();
    EXPECT_EQ(SaveStatus::DurableSuccessCleanupPending, game->lastSaveResult()->status);
    EXPECT_FALSE(game->isMessageBoxUp());

    writeFails = true;
    enterWithAutosave("module_d");
    writeFails = false;
    autosaveFromScript();
    EXPECT_FALSE(game->isMessageBoxUp());

    writeFails = true;
    enterWithAutosave("module_c");
    ASSERT_TRUE(game->loadGame(slot));
    play();
    EXPECT_FALSE(game->isMessageBoxUp());
}

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    AutosaveFailureFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    LoadTransactionFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });
