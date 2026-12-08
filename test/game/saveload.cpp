/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"

#include "reone/game/game.h"
#include "reone/game/gui/saveload.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

namespace {

SavedGame browserSave(
    uint32_t slot,
    std::optional<uint64_t> timestamp = std::nullopt) {
    SavedGame result;
    result.slot = slot;
    result.metadata.timestamp = timestamp;
    return result;
}

std::vector<uint32_t> browserSlots(const std::vector<SavedGame> &saves) {
    std::vector<uint32_t> result;
    std::transform(saves.begin(), saves.end(), std::back_inserter(result),
                   [](const auto &save) { return save.slot; });
    return result;
}

} // namespace

void TestGameModule::setSaveLoadPendingRequest(
    SaveLoad &saveLoad, uint64_t requestId) {
    saveLoad._pendingRequestId = requestId;
}

bool TestGameModule::consumeSaveLoadResult(
    SaveLoad &saveLoad, const std::optional<SaveResult> &result) {
    return saveLoad.consumeTerminalResult(result);
}

void TestGameModule::dismissSaveLoad(SaveLoad &saveLoad) {
    saveLoad._saveNameVisible = false;
}

bool TestGameModule::hasSaveLoadPendingRequest(const SaveLoad &saveLoad) {
    return saveLoad._pendingRequestId.has_value();
}

bool TestGameModule::hasSaveLoadTransientState(const SaveLoad &saveLoad) {
    return saveLoad._saveNameVisible;
}

TEST(SaveLoadFailureRecovery,
     terminal_failure_dismiss_update_reopen_does_not_reuse_stale_result) {
    auto &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    SaveLoad saveLoad(game, engine.services());

    TestGameModule::setSaveLoadPendingRequest(saveLoad, 41);
    SaveResult failure;
    failure.status = SaveStatus::SerializationFailure;
    failure.requestId = 41;
    failure.slot = 1001;
    failure.displayName = "FINAL_K2_SAVE";

    EXPECT_TRUE(TestGameModule::consumeSaveLoadResult(saveLoad, failure));
    EXPECT_FALSE(TestGameModule::hasSaveLoadPendingRequest(saveLoad));
    TestGameModule::dismissSaveLoad(saveLoad);
    EXPECT_FALSE(TestGameModule::hasSaveLoadTransientState(saveLoad));

    // A later frame and a reopened persistent controller must not consume the
    // previous terminal result as the result of the next request.
    EXPECT_FALSE(TestGameModule::consumeSaveLoadResult(saveLoad, failure));
    TestGameModule::dismissSaveLoad(saveLoad);
    TestGameModule::setSaveLoadPendingRequest(saveLoad, 42);
    EXPECT_FALSE(TestGameModule::consumeSaveLoadResult(saveLoad, failure));
    EXPECT_TRUE(TestGameModule::hasSaveLoadPendingRequest(saveLoad));

    SaveResult accepted;
    accepted.status = SaveStatus::Accepted;
    accepted.requestId = 42;
    EXPECT_FALSE(TestGameModule::consumeSaveLoadResult(saveLoad, accepted));
    EXPECT_TRUE(TestGameModule::hasSaveLoadPendingRequest(saveLoad));

    SaveResult success;
    success.status = SaveStatus::DurableSuccess;
    success.requestId = 42;
    success.durable = true;
    EXPECT_TRUE(TestGameModule::consumeSaveLoadResult(saveLoad, success));
    EXPECT_FALSE(TestGameModule::hasSaveLoadPendingRequest(saveLoad));
}

TEST(SaveBrowserOrdering, k1_load_keeps_the_folder_order) {
    auto saves = detail::prepareSaveBrowserEntries(
        {browserSave(19, 100), browserSave(1, 500), browserSave(7, 200),
         browserSave(0, 400), browserSave(3, 300)},
        false, SaveLoadMode::LoadFromMainMenu, 1000);

    EXPECT_EQ(browserSlots(saves), (std::vector<uint32_t> {19, 1, 7, 0, 3}));
}

TEST(SaveBrowserOrdering, k1_save_omits_reserved_slots_and_keeps_the_folder_order) {
    auto saves = detail::prepareSaveBrowserEntries(
        {browserSave(19), browserSave(1), browserSave(7), browserSave(0), browserSave(3)},
        false, SaveLoadMode::Save, 1000);

    EXPECT_EQ(browserSlots(saves), (std::vector<uint32_t> {19, 7, 3}));
}

TEST(SaveBrowserOrdering, k2_load_orders_all_rows_by_persisted_timestamp_newest_first) {
    auto saves = detail::prepareSaveBrowserEntries(
        {browserSave(19, 500), browserSave(1, 450), browserSave(7, 300),
         browserSave(0, 350), browserSave(3, 100)},
        true, SaveLoadMode::LoadFromInGame, 1000);

    EXPECT_EQ(browserSlots(saves), (std::vector<uint32_t> {19, 1, 0, 7, 3}));
}

TEST(SaveBrowserOrdering, k2_save_omits_reserved_slots_and_places_newest_manual_first) {
    auto saves = detail::prepareSaveBrowserEntries(
        {browserSave(19, 500), browserSave(1, 450), browserSave(7, 300),
         browserSave(0, 350), browserSave(3, 100)},
        true, SaveLoadMode::Save, 1000);

    EXPECT_EQ(browserSlots(saves), (std::vector<uint32_t> {19, 7, 3}));
}

TEST(SaveBrowserOrdering, presentation_order_does_not_change_the_slots) {
    auto older = browserSave(164, 100);
    auto newer = browserSave(998, 200);
    auto saves = detail::prepareSaveBrowserEntries(
        {older, newer}, true, SaveLoadMode::LoadFromMainMenu, 1000);

    ASSERT_EQ(saves.size(), 2);
    EXPECT_EQ(saves[0].slot, 998u);
    EXPECT_EQ(saves[1].slot, 164u);
}

TEST(SaveBrowserActivation, single_selection_has_no_controller_action_until_activated) {
    auto save = browserSave(1);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::LoadFromMainMenu, false, std::nullopt),
              detail::SaveBrowserActivation::None);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::LoadFromMainMenu, false, save),
              detail::SaveBrowserActivation::Load);
}

TEST(SaveBrowserActivation, save_activation_uses_name_and_overwrite_paths) {
    auto save = browserSave(1);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::Save, false, std::nullopt),
              detail::SaveBrowserActivation::SaveNew);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::Save, false, save),
              detail::SaveBrowserActivation::SaveExisting);
}

TEST(SaveBrowserActivation, pending_request_suppresses_repeated_double_click_activation) {
    auto save = browserSave(1);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::Save, true, std::nullopt),
              detail::SaveBrowserActivation::None);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::Save, true, save),
              detail::SaveBrowserActivation::None);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::LoadFromInGame, true, save),
              detail::SaveBrowserActivation::None);
}

TEST(SaveBrowserActivation, load_activation_matches_in_k1_and_k2_controller_modes) {
    auto save = browserSave(1);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::LoadFromMainMenu, false, save),
              detail::SaveBrowserActivation::Load);
    EXPECT_EQ(detail::evaluateSaveBrowserActivation(
                  SaveLoadMode::LoadFromInGame, false, save),
              detail::SaveBrowserActivation::ConfirmLoad);
}

void TestGameModule::addSaveLoadCharacterArrows(SaveLoad &saveLoad, std::shared_ptr<gui::IGUI> gui) {
    saveLoad._gui = std::move(gui);
    saveLoad.addCharacterArrows();
}

std::vector<uint32_t> TestGameModule::listedSaveLoadSlots(SaveLoad &saveLoad, std::vector<SavedGame> saves) {
    saveLoad._saves = std::move(saves);
    // Names the characters afresh, as the screen's opening does.
    saveLoad._charactersNamed = false;
    saveLoad.refreshCharacters();
    std::vector<uint32_t> slots;
    for (const auto &save : saveLoad._saves) {
        if (saveLoad.isListed(save))
            slots.push_back(save.slot);
    }
    return slots;
}

// The tests set expectations on the engine's mocks, so each has an engine of
// its own.
TEST(SaveLoadCharacterArrows, a_map_without_the_up_button_adds_no_arrows_and_lists_every_save) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    SaveLoad saveLoad(game, engine.services());
    auto gui = std::make_shared<testing::NiceMock<gui::MockGUI>>();
    auto map = Gff::Builder().field(Gff::Field::newList("CONTROLS", {})).build();
    EXPECT_CALL(engine.resourceModule().gffs(), get("map", ResType::Gui)).WillOnce(testing::Return(map));
    EXPECT_CALL(*gui, newControl(testing::_, testing::_)).Times(0);
    EXPECT_CALL(*gui, addControlToFront(testing::_, testing::_)).Times(0);
    saveLoad.setMode(SaveLoadMode::LoadFromMainMenu);
    auto first = browserSave(2);
    first.metadata.pcName = "Revan";
    auto second = browserSave(3);
    second.metadata.pcName = "Trask";
    // Start with an existing character selection, as on a refreshed browser.
    EXPECT_EQ((std::vector<uint32_t> {2}), TestGameModule::listedSaveLoadSlots(saveLoad, {first, second}));
    TestGameModule::addSaveLoadCharacterArrows(saveLoad, gui);
    EXPECT_EQ((std::vector<uint32_t> {2, 3}), TestGameModule::listedSaveLoadSlots(saveLoad, {first, second}));
}

TEST(SaveLoadCharacterArrows, a_map_with_the_up_button_creates_the_vanilla_pair) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    SaveLoad saveLoad(game, engine.services());
    auto gui = std::make_shared<testing::NiceMock<gui::MockGUI>>();
    auto extent = Gff::Builder().field(Gff::Field::newInt("WIDTH", 24)).field(Gff::Field::newInt("HEIGHT", 24)).build();
    auto up = Gff::Builder()
                  .field(Gff::Field::newCExoString("TAG", "BTN_UP"))
                  .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Button)))
                  .field(Gff::Field::newStruct("EXTENT", std::move(extent)))
                  .field(Gff::Field::newStruct("BORDER", Gff::Builder().build()))
                  .field(Gff::Field::newStruct("HILIGHT", Gff::Builder().build()))
                  .build();
    auto map = Gff::Builder().field(Gff::Field::newList("CONTROLS", {up})).build();
    EXPECT_CALL(engine.resourceModule().gffs(), get("map", ResType::Gui)).WillOnce(testing::Return(map));
    for (const auto *tag : {"BTN_CHARLEFT", "BTN_CHARRIGHT"}) {
        EXPECT_CALL(*gui, newControl(gui::ControlType::Button, tag))
            .WillOnce(testing::Invoke([&](gui::ControlType, const std::string &tag) -> std::unique_ptr<gui::Control> {
                auto button = std::make_unique<gui::Button>(*gui, engine.sceneModule().graphs(),
                                                            engine.graphicsModule().services(), engine.resourceModule().services());
                button->setTag(tag);
                return button;
            }));
    }
    std::vector<std::shared_ptr<gui::Control>> arrows;
    EXPECT_CALL(*gui, addControlToFront(testing::_, gui::IGUI::ControlCoordinates::Authored))
        .Times(2)
        .WillRepeatedly(testing::Invoke(
            [&](std::shared_ptr<gui::Control> arrow, gui::IGUI::ControlCoordinates) {
                arrows.push_back(std::move(arrow));
            }));
    TestGameModule::addSaveLoadCharacterArrows(saveLoad, gui);
    ASSERT_EQ(2u, arrows.size());
    EXPECT_EQ("BTN_CHARLEFT", arrows[0]->tag());
    EXPECT_EQ("BTN_CHARRIGHT", arrows[1]->tag());
    EXPECT_LT(arrows[0]->extent().left, arrows[1]->extent().left);
    EXPECT_EQ(gui::Control::Border::FillTransform::Rotate270, arrows[0]->border().fillTransform);
    EXPECT_EQ(gui::Control::Border::FillTransform::Rotate90, arrows[1]->border().fillTransform);
    EXPECT_EQ(gui::Control::Border::FillTransform::Rotate270, arrows[0]->hilight().fillTransform);
    EXPECT_EQ(gui::Control::Border::FillTransform::Rotate90, arrows[1]->hilight().fillTransform);
    saveLoad.setMode(SaveLoadMode::LoadFromMainMenu);
    auto first = browserSave(2);
    first.metadata.pcName = "Revan";
    auto second = browserSave(3);
    second.metadata.pcName = "Trask";
    EXPECT_EQ((std::vector<uint32_t> {2}), TestGameModule::listedSaveLoadSlots(saveLoad, {first, second}));
}
