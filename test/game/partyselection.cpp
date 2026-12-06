/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/itempresentation.h"
#include "reone/game/game.h"
#include "reone/game/gui/partyselect.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/gui/di/services.h"
#include "reone/input/event.h"

using namespace reone;
using namespace reone::game;

namespace reone::game {

class PartySelectionTestAccess {
public:
    static glm::vec3 frameColor(
        const glm::vec3 &baseColor,
        const glm::vec3 &inPartyColor,
        bool inParty,
        bool chosen) {
        return PartySelection::tslFrameColor(baseColor, inPartyColor, inParty, chosen);
    }

    static std::pair<bool, bool> sharedSlot(bool firstAvailable, bool secondAvailable) {
        return PartySelection::sharedSlotVisibility(firstAvailable, secondAvailable);
    }

    static std::string count(int count, bool tsl, const std::string &label) {
        return PartySelection::availableCountText(count, tsl, label);
    }

    static int chosen(const PartySelection &selection) { return selection._selectedNpc; }

    static bool added(const PartySelection &selection, int npc) { return selection._added[npc]; }
};

} // namespace reone::game

namespace {

void expectColor(const glm::vec3 &expected, const glm::vec3 &actual) {
    EXPECT_FLOAT_EQ(expected.r, actual.r);
    EXPECT_FLOAT_EQ(expected.g, actual.g);
    EXPECT_FLOAT_EQ(expected.b, actual.b);
}

} // namespace

TEST(PartySelectionPresentation, tsl_frames_use_membership_color_and_dim_unselected_slots) {
    const glm::vec3 base {0.2f, 0.4f, 0.6f};
    const glm::vec3 inParty {0.9f, 0.8f, 0.7f};

    expectColor(base, PartySelectionTestAccess::frameColor(base, inParty, false, true));
    expectColor(inParty, PartySelectionTestAccess::frameColor(base, inParty, true, true));
    expectColor(base * 0.67f, PartySelectionTestAccess::frameColor(base, inParty, false, false));
    expectColor(inParty * 0.67f, PartySelectionTestAccess::frameColor(base, inParty, true, false));
}

TEST(PartySelectionPresentation, shared_tsl_slots_show_one_empty_frame_or_each_available_companion) {
    EXPECT_EQ((std::pair<bool, bool> {true, false}), PartySelectionTestAccess::sharedSlot(false, false));
    EXPECT_EQ((std::pair<bool, bool> {true, false}), PartySelectionTestAccess::sharedSlot(true, false));
    EXPECT_EQ((std::pair<bool, bool> {false, true}), PartySelectionTestAccess::sharedSlot(false, true));
    EXPECT_EQ((std::pair<bool, bool> {true, true}), PartySelectionTestAccess::sharedSlot(true, true));
}

TEST(PartySelectionPresentation, tsl_count_includes_the_available_slots_label) {
    EXPECT_EQ("2", PartySelectionTestAccess::count(2, false, "Available Slots"));
    EXPECT_EQ("2 Available Slots", PartySelectionTestAccess::count(2, true, "Available Slots"));
}

namespace {

// KotOR's party selection, its layout made up, with two companions available
// to join and the portraits of the first two slots and Add apart from the rest.
class PartySelectionClicks : public SharedPresentation {
protected:
    TestEngine engine;
    std::unique_ptr<ScreenResources> guis;
    std::unique_ptr<gui::GUIServices> guiServices;
    std::unique_ptr<ServicesView> view;
    GameOptions gameOptions;
    audio::AudioOptions audioOptions;
    std::unique_ptr<OptionsView> optionView;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<PartySelection> selection;

    void SetUp() override {
        SharedPresentation::SetUp();
        engine.init();
        guis = std::make_unique<ScreenResources>(options, scene, graphics, resources);
        guiServices = std::make_unique<gui::GUIServices>(*guis);
        auto &base = engine.services();
        view = std::make_unique<ServicesView>(base.game, base.movie, audio.services(), graphics.services(),
                                              scene.services(), *guiServices, base.script, resources.services(), base.system);
        optionView = std::make_unique<OptionsView>(gameOptions, options, audioOptions);
        game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, *optionView, *view, console);
        for (int npc : {0, 1}) {
            ASSERT_TRUE(game->party().addAvailableMember(npc, game->newCreature()));
            ASSERT_TRUE(game->party().setRosterSelectable({RosterKind::Npc, npc}, true));
        }
        selection = std::make_shared<PartySelection>(*game, *view);
        selection->init();
        selection->prepare(PartySelectionContext());
        // Below the controls the layout leaves where they were made.
        place("BTN_NPC0", {20, 300});
        place("BTN_NPC1", {220, 300});
        place("BTN_ACCEPT", {420, 300});
    }

    void place(const std::string &tag, glm::ivec2 corner) {
        guis->screens.at("partyselection")->findControl(tag)->setExtent({corner.x, corner.y, 80, 80});
    }

    glm::ivec2 centreOf(const std::string &tag) const {
        const auto extent = selection->screenExtentOf(tag);
        return {extent->left + extent->width / 2, extent->top + extent->height / 2};
    }

    void pointAt(const std::string &tag) {
        const auto point = centreOf(tag);
        selection->handle(input::Event::newMouseMotion({point.x, point.y, 0.0f, 0.0f}));
    }

    // The pointer goes to the control, and the primary button is pressed and
    // released there; \p clicks 2 is the second click of a double click.
    void click(const std::string &tag, uint8_t clicks) {
        pointAt(tag);
        const auto point = centreOf(tag);
        selection->handle(input::Event::newMouseButtonDown({input::MouseButton::Left, true, clicks, point.x, point.y}));
        selection->handle(input::Event::newMouseButtonUp({input::MouseButton::Left, false, clicks, point.x, point.y}));
    }

    int chosen() const { return PartySelectionTestAccess::chosen(*selection); }

    bool added(int npc) const { return PartySelectionTestAccess::added(*selection, npc); }
};

TEST_F(PartySelectionClicks, a_single_click_chooses_a_portrait_and_a_double_click_adds_its_companion) {
    ASSERT_EQ(-1, chosen());

    click("BTN_NPC0", 1);
    EXPECT_EQ(0, chosen());
    EXPECT_FALSE(added(0));

    click("BTN_NPC0", 2);
    EXPECT_EQ(0, chosen());
    EXPECT_TRUE(added(0));

    click("BTN_NPC1", 1);
    EXPECT_EQ(1, chosen());
    EXPECT_FALSE(added(1));
    EXPECT_TRUE(added(0));
}

TEST_F(PartySelectionClicks, pointing_at_another_portrait_on_the_way_to_add_keeps_the_one_chosen) {
    click("BTN_NPC0", 1);
    ASSERT_EQ(0, chosen());

    pointAt("BTN_NPC1");
    EXPECT_EQ(0, chosen());

    click("BTN_ACCEPT", 1);
    EXPECT_TRUE(added(0));
    EXPECT_FALSE(added(1));
    EXPECT_EQ(0, chosen());
}

} // namespace
