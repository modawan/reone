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
#include "../fixtures/itempresentation.h"
#include "reone/game/game.h"
#include "reone/game/gui/partyselect.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/player.h"
#include "reone/gui/di/services.h"
#include "reone/input/event.h"

using namespace reone;
using namespace reone::game;
using namespace testing;

namespace reone::game {

class PartySelectionTestAccess {
public:
    static std::string count(int count, bool tsl, const std::string &label) {
        return PartySelection::availableCountText(count, tsl, label);
    }

    static int chosen(const PartySelection &selection) { return selection._activeNpc; }

    static bool added(const PartySelection &selection, int npc) { return selection._added[npc]; }

    static void toggle(PartySelection &selection, int npc) { selection.toggleNpc(npc); }

    static void back(PartySelection &selection) { selection.back(); }

    static std::shared_ptr<Creature> memberCreature(const PartySelection &selection, scene::ISceneGraph &graph, const Creature &member) {
        return selection.memberCreature(graph, member);
    }
};

PartySelection &reone::game::TestGameModule::loadPartySelection(Game &game) {
    game._partySelect = game.tryLoadGUI<PartySelection>();
    return *game._partySelect;
}

void reone::game::TestGameModule::giveModulePlayer(Game &game, StaticCamera &camera) {
    game._module->_player = std::make_unique<Player>(*game._module, camera, game._party);
}

} // namespace reone::game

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

namespace {

// Each game's party selection, its layout made up, on a game in a module with
// the player character leading and two companions available to join. The
// module has the player that steers the leader, as a loaded module has, since
// the screen and its messages stop the leader as they open. The talk table
// gives each string as its number, so the message a refusal shows names its
// string.
class PartySelectionRules : public SharedPresentation {
protected:
    // The messages the screen gives: a refused Back, a forced member, a member
    // the party table holds back, TSL's chosen member it holds back, and TSL's
    // changes refused while the player leads as another character.
    static constexpr int kBackRefused = 42405;
    static constexpr int kForcedMember = 42406;
    static constexpr int kUnselectableMember = 42376;
    static constexpr int kUnselectableChosenMember = 108425;
    static constexpr int kChangesRefused = 108426;

    TestEngine engine;
    std::unique_ptr<ScreenResources> guis;
    std::unique_ptr<gui::GUIServices> guiServices;
    std::unique_ptr<ServicesView> view;
    GameOptions gameOptions;
    audio::AudioOptions audioOptions;
    std::unique_ptr<OptionsView> optionView;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> player;
    std::shared_ptr<StaticCamera> camera;
    PartySelection *selection {nullptr};

    void start(GameID gameId) {
        engine.init();
        guis = std::make_unique<ScreenResources>(options, scene, graphics, resources);
        guiServices = std::make_unique<gui::GUIServices>(*guis);
        auto &base = engine.services();
        view = std::make_unique<ServicesView>(base.game, base.movie, audio.services(), graphics.services(),
                                              scene.services(), *guiServices, base.script, resources.services(), base.system);
        optionView = std::make_unique<OptionsView>(gameOptions, options, audioOptions);
        game = std::make_unique<Game>(gameId, std::filesystem::path {}, *optionView, *view, console);
        area = game->newArea();
        player = game->newCreature();
        player->setPlayerCreated(true);
        TestGameModule::configureModuleSnapshot(*game, area, player, "101per", "101per");
        camera = game->newStaticCamera();
        TestGameModule::giveModulePlayer(*game, *camera);
        for (int npc : {0, 1}) {
            ASSERT_TRUE(game->party().addAvailableMember(npc, game->newCreature()));
            ASSERT_TRUE(game->party().setRosterSelectable({RosterKind::Npc, npc}, true));
        }
        selection = &TestGameModule::loadPartySelection(*game);
        EXPECT_CALL(resources.strings(), getText(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](int strRef) { return std::to_string(strRef); }));
        TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::InGame));
    }

    // The screen opens over the world, as a menu or a script opens it.
    void open(const PartySelectionContext &context) {
        game->openPartySelection(context);
        ASSERT_EQ(Game::Screen::PartySelection, game->currentScreen());
    }

    void expectMessage(int strRef) {
        EXPECT_CALL(resources.strings(), getText(strRef)).WillOnce(Return(std::to_string(strRef)));
    }

    void toggle(int npc) { PartySelectionTestAccess::toggle(*selection, npc); }

    void back() { PartySelectionTestAccess::back(*selection); }

    bool added(int npc) const { return PartySelectionTestAccess::added(*selection, npc); }

    static PartySelectionContext forcing(int npc) {
        PartySelectionContext context;
        context.forceNpc1 = npc;
        return context;
    }

    static PartySelectionContext fromScript(bool allowCancel) {
        PartySelectionContext context;
        context.openedByScript = true;
        context.allowCancel = allowCancel;
        return context;
    }
};

TEST_F(PartySelectionRules, a_forced_member_is_refused_and_stays_chosen) {
    start(GameID::KotOR);
    open(forcing(0));
    ASSERT_TRUE(added(0));

    expectMessage(kForcedMember);
    toggle(0);

    EXPECT_TRUE(added(0));
}

TEST_F(PartySelectionRules, a_member_the_party_table_holds_back_is_refused) {
    start(GameID::KotOR);
    ASSERT_TRUE(game->party().setRosterSelectable({RosterKind::Npc, 1}, false));
    open(PartySelectionContext());

    expectMessage(kUnselectableMember);
    toggle(1);

    EXPECT_FALSE(added(1));
}

TEST_F(PartySelectionRules, tsl_refuses_a_chosen_member_the_party_table_holds_back_with_its_own_message) {
    start(GameID::TSL);
    ASSERT_TRUE(game->party().addMember(1, game->party().getAvailableMember(1)));
    ASSERT_TRUE(game->party().setRosterSelectable({RosterKind::Npc, 1}, false));
    open(fromScript(false));
    ASSERT_TRUE(added(1));

    expectMessage(kUnselectableChosenMember);
    toggle(1);

    EXPECT_TRUE(added(1));
}

TEST_F(PartySelectionRules, tsl_refuses_every_change_while_the_player_leads_as_another_character) {
    start(GameID::TSL);
    player->setPlayerCreated(false);
    open(PartySelectionContext());

    expectMessage(kChangesRefused);
    toggle(0);
    EXPECT_FALSE(added(0));
}

TEST_F(PartySelectionRules, a_screen_a_script_opens_lets_tsl_change_the_party_anyway) {
    start(GameID::TSL);
    player->setPlayerCreated(false);
    open(fromScript(false));

    EXPECT_CALL(resources.strings(), getText(kChangesRefused)).Times(0);
    toggle(0);
    EXPECT_TRUE(added(0));
}

TEST_F(PartySelectionRules, back_with_a_forced_member_is_refused_and_the_screen_stays) {
    start(GameID::KotOR);
    open(forcing(0));

    expectMessage(kBackRefused);
    back();

    EXPECT_EQ(Game::Screen::PartySelection, game->currentScreen());
}

TEST_F(PartySelectionRules, kotor_refuses_back_on_a_screen_a_script_opened_whatever_allow_cancel_says) {
    start(GameID::KotOR);
    open(fromScript(true));

    expectMessage(kBackRefused);
    back();

    EXPECT_EQ(Game::Screen::PartySelection, game->currentScreen());
}

TEST_F(PartySelectionRules, tsl_refuses_back_on_a_screen_a_script_opened_without_allow_cancel) {
    start(GameID::TSL);
    open(fromScript(false));

    expectMessage(kBackRefused);
    back();

    EXPECT_EQ(Game::Screen::PartySelection, game->currentScreen());
}

TEST_F(PartySelectionRules, tsl_allow_cancel_lets_back_leave_the_party_as_it_was_even_with_a_forced_member) {
    start(GameID::TSL);
    PartySelectionContext context = fromScript(true);
    context.forceNpc1 = 0;
    open(context);
    toggle(1);
    ASSERT_TRUE(added(1));

    EXPECT_CALL(resources.strings(), getText(kBackRefused)).Times(0);
    back();

    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
    EXPECT_FALSE(game->party().isMember(0));
    EXPECT_FALSE(game->party().isMember(1));
}

// TSL's view plays a companion one of three poses, and G0-T0 has none of them.
TEST_F(PartySelectionRules, tsl_shows_a_companion_without_the_poses_of_the_view_in_its_pause) {
    start(GameID::TSL);
    scene::TestScene shown;
    EXPECT_CALL(scene.graphs(), get(_)).WillRepeatedly(ReturnRef(*shown.scene));
    EXPECT_CALL(resources.twoDas(), get(_)).WillRepeatedly(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder().build())));
    EXPECT_CALL(resources.twoDas(), get("appearance"))
        .WillRepeatedly(Return(std::shared_ptr<resource::TwoDA>(
            resource::TwoDA::Builder().columns({"modeltype", "race"}).row({"F", "droid"}).build())));
    EXPECT_CALL(resources.models(), get("droid"))
        .WillRepeatedly(Return(scene::makeHookedModel(
            "droid", {}, {graphics::newClip("pause1", 1.0f, 0.0f, "root", graphics::makeNode(0, "root", false, nullptr), {})})));

    const auto droid = PartySelectionTestAccess::memberCreature(*selection, *shown.scene, *game->newCreature());

    EXPECT_EQ("pause1", std::static_pointer_cast<scene::ModelSceneNode>(droid->sceneNode())->activeAnimationName());
}

TEST_F(PartySelectionRules, back_gives_the_world_back) {
    start(GameID::KotOR);
    open(PartySelectionContext());

    back();

    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

TEST_F(PartySelectionRules, a_conversation_that_ended_under_the_screen_gives_way_to_the_world) {
    start(GameID::KotOR);
    TestGameModule::setCurrentScreen(*game, static_cast<int>(Game::Screen::Conversation));
    open(PartySelectionContext());

    back();

    EXPECT_EQ(Game::Screen::InGame, game->currentScreen());
}

} // namespace
