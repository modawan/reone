/*
 * Copyright (c) 2026 The reone project contributors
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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/itempresentation.h"
#include "../fixtures/scene.h"

#include "reone/game/action/wait.h"
#include "reone/game/game.h"
#include "reone/game/gui/hud.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/gui/control/button.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/input/event.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

HUD &reone::game::TestGameModule::installHUD(Game &game, std::shared_ptr<gui::IGUI> gui) {
    game._hud = std::make_unique<HUD>(game, game._services);
    game._hud->_gui = std::move(gui);
    return *game._hud;
}

std::shared_ptr<HUD> reone::game::TestGameModule::loadHUD(Game &game) {
    auto hud = std::make_shared<HUD>(game, game._services);
    hud->init();
    return hud;
}

void reone::game::TestGameModule::showHUDTargetMenu(HUD &hud, std::shared_ptr<Object> target) {
    auto &select = hud._select;
    select._selectedObject = std::move(target);
    select._selectedScreenCoords = glm::vec3(0.5f, 0.5f, 0.5f);
    select._menuScreenCoords = glm::vec3(0.5f, 0.5f, 0.5f);
    select._actionSlots.clear();
    for (int i = 0; i < SelectionOverlay::kNumActionSlots; ++i) {
        ActionSlot slot;
        slot.actions.emplace_back(ActionType::AttackObject);
        select._actionSlots.push_back(std::move(slot));
    }
    select._hasActions = true;
}

glm::ivec2 reone::game::TestGameModule::hudTargetMenuColumn(const HUD &hud, int column) {
    float x = 0.0f;
    float y = 0.0f;
    hud._select.getActionScreenCoords(column, x, y);
    return {static_cast<int>(std::ceil(x)), static_cast<int>(std::ceil(y))};
}

int reone::game::TestGameModule::hudTargetMenuHover(const HUD &hud) {
    return hud._select._selectedActionSlot;
}

void reone::game::TestGameModule::addHUDTargetMenuEntry(HUD &hud, int column) {
    hud._select._actionSlots[column].actions.emplace_back(ActionType::AttackObject);
}

glm::ivec2 reone::game::TestGameModule::hudTargetMenuIcon(const HUD &hud, int column) {
    const glm::vec4 icon = hud._select.getColumnScreenRect(hud._select._columns[column].icon);
    return {static_cast<int>(icon.x + 0.5f * icon.z), static_cast<int>(icon.y + 0.5f * icon.w)};
}

void reone::game::TestGameModule::wireHUDClearAll(HUD &hud) {
    hud._select.setOnClearAll([&hud]() { hud.clearAllActions(); });
}

int reone::game::TestGameModule::hudTargetMenuEntry(const HUD &hud, int column) {
    return static_cast<int>(hud._select._actionSlots[column].indexSelected);
}

namespace {

// modawan/reone#263: party members walk behind the leader, often low on the
// screen under the HUD, and the HUD's buttons sit over the world. Pointing at
// or clicking a HUD button must neither hilight nor click what lies behind it.
class HUDInputTest : public Test {
protected:
    void SetUp() override {
        _engine.init();
        EXPECT_CALL(_engine.sceneModule().graphs(), get(_)).Times(AnyNumber()).WillRepeatedly(ReturnRef(_sceneGraph));
        _game = std::make_unique<Game>(GameID::KotOR, std::filesystem::path {}, _engine.options(), _engine.services(), _console);
        _area = _game->newArea();
        TestGameModule::setActiveModuleArea(*_game, _area);

        _leader = _game->newCreature();
        _game->party().addMember(kNpcPlayer, _leader);
        _game->party().setPlayer(_leader);
        _game->party().setActualPlayer(_leader);
        _companion = _game->newCreature();
        _area->add(_companion);

        auto &options = _engine.options().graphics;
        _gui = std::make_shared<gui::GUI>(
            options, _engine.services().scene.graphs, _engine.services().graphics, _engine.services().resource, _clock, _tooltip);
        _gui->setResolution(options.width, options.height);
        auto extent = Gff::Builder()
                          .field(Gff::Field::newInt("WIDTH", options.width))
                          .field(Gff::Field::newInt("HEIGHT", options.height))
                          .build();
        auto root = Gff::Builder()
                        .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                        .field(Gff::Field::newCExoString("TAG", "TGuiPanel"))
                        .field(Gff::Field::newStruct("EXTENT", std::move(extent)))
                        .field(Gff::Field::newList("CONTROLS", {}))
                        .build();
        _gui->load(*root);
        _button = std::make_shared<gui::Button>(
            *_gui, _engine.services().scene.graphs, _engine.services().graphics, _engine.services().resource);
        _button->setTag("BTN_EQU");
        placeButton({10, 10});
        _button->setOnClick([this]() { ++_clicks; });
        _gui->addControlToFront(_button, gui::IGUI::ControlCoordinates::Screen);

        _hud = &TestGameModule::installHUD(*_game, _gui);
        TestGameModule::setCurrentScreen(*_game, static_cast<int>(Game::Screen::InGame));
    }

    // The button spans 40 by 40 pixels from 20 above and left of the point.
    void placeButton(glm::ivec2 point) {
        _button->setExtent({point.x - 20, point.y - 20, 40, 40});
    }

    static input::Event motion(glm::ivec2 point) {
        return input::Event::newMouseMotion({point.x, point.y, 0.0f, 0.0f});
    }

    static input::Event press(glm::ivec2 point) {
        return input::Event::newMouseButtonDown({input::MouseButton::Left, true, 1, point.x, point.y});
    }

    static input::Event release(glm::ivec2 point) {
        return input::Event::newMouseButtonUp({input::MouseButton::Left, false, 1, point.x, point.y});
    }

    static input::Event keyDown(input::KeyCode code, bool repeat = false) {
        return input::Event::newKeyDown(input::KeyEvent {true, code, 0, repeat});
    }

    static input::Event keyUp(input::KeyCode code) {
        return input::Event::newKeyUp(input::KeyEvent {false, code, 0, false});
    }

    TestEngine _engine;
    StubConsole _console;
    NiceMock<scene::MockSceneGraph> _sceneGraph;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Area> _area;
    std::shared_ptr<Creature> _leader;
    std::shared_ptr<Creature> _companion;
    gui::GUIClock _clock;
    gui::Tooltip _tooltip {_engine.options().graphics};
    std::shared_ptr<gui::GUI> _gui;
    std::shared_ptr<gui::Button> _button;
    HUD *_hud {nullptr};
    int _clicks {0};
};

} // namespace

TEST_F(HUDInputTest, a_press_on_a_hud_control_does_not_reach_the_world) {
    const glm::ivec2 onButton {10, 10};
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);

    EXPECT_TRUE(_game->handle(press(onButton)));
    _game->handle(release(onButton));
    EXPECT_EQ(1, _clicks);
    Mock::VerifyAndClearExpectations(&_sceneGraph);

    // Away from the HUD the world still takes the press.
    const glm::ivec2 offButton {200, 200};
    EXPECT_CALL(_sceneGraph, pickModelAt(offButton.x, offButton.y, _leader.get())).WillOnce(Return(nullptr));
    _game->handle(press(offButton));
}

TEST_F(HUDInputTest, pointing_at_a_hud_control_hilights_nothing_in_the_world) {
    const glm::ivec2 onButton {10, 10};
    _area->hilightObject(_companion);
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);

    _game->handle(motion(onButton));
    _game->module()->updateHover();

    EXPECT_TRUE(_button->isSelected());
    EXPECT_EQ(nullptr, _area->hilightedObject());
    EXPECT_TRUE(_game->isPointerOnHUD(onButton.x, onButton.y));
    Mock::VerifyAndClearExpectations(&_sceneGraph);

    const glm::ivec2 offButton {200, 200};
    EXPECT_CALL(_sceneGraph, pickModelAt(offButton.x, offButton.y, _leader.get())).WillOnce(Return(nullptr));
    _game->handle(motion(offButton));
    _game->module()->updateHover();
    EXPECT_FALSE(_button->isSelected());
    EXPECT_FALSE(_game->isPointerOnHUD(offButton.x, offButton.y));
}

// Picking tests room geometry, and a high-polling mouse sends many moves a
// frame: the moves pick nothing, and the frame's hover update picks once,
// where the last of them left the pointer.
TEST_F(HUDInputTest, several_moves_in_a_frame_pick_once_where_the_last_one_ends) {
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);
    for (int x : {200, 210, 220}) {
        _game->handle(motion({x, 200}));
    }
    Mock::VerifyAndClearExpectations(&_sceneGraph);

    EXPECT_CALL(_sceneGraph, pickModelAt(220, 200, _leader.get())).WillOnce(Return(nullptr));
    _game->module()->updateHover();
    Mock::VerifyAndClearExpectations(&_sceneGraph);

    // With the pointer still, the next frame picks again where it stands,
    // for what has moved under it.
    EXPECT_CALL(_sceneGraph, pickModelAt(220, 200, _leader.get())).WillOnce(Return(nullptr));
    _game->module()->updateHover();
}

TEST_F(HUDInputTest, the_target_menu_takes_the_pointer_and_the_click_over_a_hud_control) {
    TestGameModule::showHUDTargetMenu(*_hud, _companion);
    // Two pixels into the middle column's top arrow, hidden while the column
    // has one entry, so a press there does nothing.
    const glm::ivec2 column = TestGameModule::hudTargetMenuColumn(*_hud, 1);
    const glm::ivec2 point = column + glm::ivec2(2, 2);
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);

    _game->handle(motion(point));
    EXPECT_EQ(1, TestGameModule::hudTargetMenuHover(*_hud));
    EXPECT_FALSE(_button->isSelected());

    // The menu is drawn over the HUD's controls and comes before them.
    placeButton(point);
    _game->handle(motion(point));
    EXPECT_FALSE(_button->isSelected());
    EXPECT_EQ(1, TestGameModule::hudTargetMenuHover(*_hud));

    EXPECT_TRUE(_game->handle(press(point)));
    _game->handle(release(point));
    EXPECT_EQ(0, _clicks);
}

TEST_F(HUDInputTest, a_target_column_key_with_shift_held_steps_its_column) {
    TestGameModule::showHUDTargetMenu(*_hud, _companion);
    TestGameModule::addHUDTargetMenuEntry(*_hud, 1);

    // The middle column's key with Shift held steps that column alone.
    _game->handle(keyDown(input::KeyCode::LeftShift));
    EXPECT_TRUE(_game->handle(keyDown(input::KeyCode::Key2)));
    EXPECT_EQ(1, TestGameModule::hudTargetMenuEntry(*_hud, 1));
    EXPECT_EQ(0, TestGameModule::hudTargetMenuEntry(*_hud, 0));

    // A held key does not repeat.
    EXPECT_TRUE(_game->handle(keyDown(input::KeyCode::Key2, true)));
    EXPECT_EQ(1, TestGameModule::hudTargetMenuEntry(*_hud, 1));

    // Again, it steps round to the first entry.
    _game->handle(keyUp(input::KeyCode::Key2));
    _game->handle(keyDown(input::KeyCode::Key2));
    EXPECT_EQ(0, TestGameModule::hudTargetMenuEntry(*_hud, 1));
}

TEST_F(HUDInputTest, the_action_keys_do_nothing_while_a_conversation_is_under_way) {
    TestGameModule::showHUDTargetMenu(*_hud, _companion);
    TestGameModule::addHUDTargetMenuEntry(*_hud, 0);
    _game->handle(keyDown(input::KeyCode::LeftShift));

    _game->setDialogUnderWay(true);
    _game->pressTargetActionKey(0);
    EXPECT_EQ(0, TestGameModule::hudTargetMenuEntry(*_hud, 0));

    _game->setDialogUnderWay(false);
    _game->pressTargetActionKey(0);
    EXPECT_EQ(1, TestGameModule::hudTargetMenuEntry(*_hud, 0));
}

TEST_F(HUDInputTest, a_target_entry_clicked_with_shift_held_first_clears_the_queue) {
    TestGameModule::showHUDTargetMenu(*_hud, _companion);
    TestGameModule::wireHUDClearAll(*_hud);
    const glm::ivec2 icon = TestGameModule::hudTargetMenuIcon(*_hud, 0);
    _leader->setPartyCombatMode(true);
    _leader->addAction(_game->newAction<WaitAction>(10.0f));

    // A plain click leaves the queue as it is.
    _game->handle(motion(icon));
    _game->handle(press(icon));
    _game->handle(release(icon));
    EXPECT_TRUE(_leader->partyCombatMode());
    EXPECT_TRUE(_leader->hasOrdinaryActionsPending());

    // With Shift held the click clears it first, leaving combat mode.
    _game->handle(keyDown(input::KeyCode::LeftShift));
    _game->handle(press(icon));
    _game->handle(release(icon));
    EXPECT_FALSE(_leader->partyCombatMode());
    EXPECT_FALSE(_leader->hasOrdinaryActionsPending());
}

TEST_F(HUDInputTest, a_taken_icon_blinks_out_and_back_in_over_two_tenths_of_a_second) {
    ActionIconBlink blink;
    EXPECT_FALSE(blink.opacity());

    blink.start(ContextAction(ActionType::AttackObject), _game->services());
    EXPECT_NEAR(1.0f, *blink.opacity(), 1e-4f);
    blink.update(0.05f);
    EXPECT_NEAR(0.5f, *blink.opacity(), 1e-4f);
    blink.update(0.05f);
    EXPECT_NEAR(0.0f, *blink.opacity(), 1e-4f);
    blink.update(0.05f);
    EXPECT_NEAR(0.5f, *blink.opacity(), 1e-4f);
    blink.update(0.06f);
    EXPECT_FALSE(blink.opacity());

    // One long frame ends it however long it is.
    blink.start(ContextAction(ActionType::AttackObject), _game->services());
    blink.update(2.0f);
    EXPECT_FALSE(blink.opacity());
}

TEST_F(HUDInputTest, a_click_in_the_world_does_nothing_while_a_conversation_is_under_way) {
    _game->setDialogUnderWay(true);
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);

    _game->handle(press({200, 200}));
}

TEST_F(HUDInputTest, nothing_in_the_world_hilights_while_a_conversation_is_under_way) {
    _area->hilightObject(_companion);
    _game->handle(motion({200, 200}));
    _game->setDialogUnderWay(true);
    EXPECT_CALL(_sceneGraph, pickModelAt(_, _, _)).Times(0);

    _game->module()->updateHover();

    EXPECT_EQ(nullptr, _area->hilightedObject());
    Mock::VerifyAndClearExpectations(&_sceneGraph);

    // Once it ends, the pointer picks where it stands without another move.
    _game->setDialogUnderWay(false);
    EXPECT_CALL(_sceneGraph, pickModelAt(200, 200, _leader.get())).WillOnce(Return(nullptr));
    _game->module()->updateHover();
}

TEST_F(HUDInputTest, the_pause_control_only_unpauses_while_a_conversation_is_under_way) {
    _game->setDialogUnderWay(true);
    EXPECT_FALSE(_game->togglePlayerPause());
    EXPECT_FALSE(_game->isPausedAtFrameEnd());

    _game->setDialogUnderWay(false);
    EXPECT_TRUE(_game->togglePlayerPause());
    _game->setDialogUnderWay(true);
    EXPECT_FALSE(_game->togglePlayerPause());
    EXPECT_FALSE(_game->isPausedAtFrameEnd());
}

TEST_F(HUDInputTest, no_autopause_while_a_conversation_is_under_way) {
    _game->setDialogUnderWay(true);
    _game->requestAutoPause(AutoPauseReason::EnemySighted);
    EXPECT_FALSE(_game->isPausedAtFrameEnd());

    _game->setDialogUnderWay(false);
    _game->requestAutoPause(AutoPauseReason::EnemySighted);
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

TEST_F(HUDInputTest, asking_to_quit_pauses_play_unless_a_conversation_is_under_way) {
    _game->setDialogUnderWay(true);
    _game->queryExit();
    EXPECT_FALSE(_game->isPausedAtFrameEnd());

    _game->setDialogUnderWay(false);
    _game->queryExit();
    EXPECT_TRUE(_game->isPausedAtFrameEnd());
}

namespace {

// Gives the HUD's layout the controls that are buttons under a label's tag,
// and lays the first target icon over the minimap, as the shipped layouts do.
std::shared_ptr<RecordingGUI> addHUDControls(std::shared_ptr<RecordingGUI> gui) {
    auto add = [&gui](ControlType type, const std::string &tag, Control::Extent extent) {
        generated::GUI_CONTROLS definition;
        definition.CONTROLTYPE = static_cast<int>(type);
        definition.TAG = tag;
        definition.EXTENT = {extent.height, extent.left, extent.top, extent.width};
        definition.HILIGHT.emplace();
        definition.TEXT.emplace();
        definition.TEXT->FONT = "fixture";
        definition.TEXT->STRREF = -1;
        auto control = std::shared_ptr<Control>(gui->newControl(type, tag));
        control->load(definition);
        gui->addControlToBack(control, IGUI::ControlCoordinates::Authored);
    };
    for (const char *toggle : {"TB_PAUSE", "TB_SOLO", "TB_STEALTH"}) {
        add(ControlType::ToggleButton, toggle, {700, 500, 10, 10});
    }
    for (int i = 0; i < 5; ++i) {
        add(ControlType::Button, "LBL_ACTION" + std::to_string(i), {600, 500, 10, 10});
    }
    add(ControlType::Button, "BTN_MINIMAP", {8, 8, 118, 118});
    add(ControlType::Button, "LBL_TARGET0", {45, 49, 32, 32});
    add(ControlType::Button, "LBL_TARGET1", {85, 49, 32, 32});
    add(ControlType::Button, "LBL_TARGET2", {124, 49, 32, 32});
    return gui;
}

class HUDMinimapTest : public SharedPresentation {};

} // namespace

TEST_F(HUDMinimapTest, the_target_icons_leave_the_minimap_its_clicks) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    ScreenResources guis(options, scene, graphics, resources);
    auto &mockGuis = static_cast<MockGUIs &>(engine.services().gui.guis);
    EXPECT_CALL(mockGuis, get(_, _))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([&](const std::string &name, std::function<void(IGUI &)> preload) -> std::shared_ptr<IGUI> {
            guis.get(name, std::move(preload));
            auto gui = guis.screens.at(name);
            return name.rfind("mipc2", 0) == 0 ? addHUDControls(gui) : gui;
        }));
    auto texture = std::make_shared<Texture>("texture", TextureType::TwoDim, Texture::Properties {});
    texture->setPixels(1, 1, PixelFormat::RGBA8, Texture::Layer {std::make_shared<ByteBuffer>(4, 0)});
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber()).WillRepeatedly(Return(texture));
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto hud = TestGameModule::loadHUD(game);

    auto &gui = *std::find_if(guis.screens.begin(), guis.screens.end(), [](const auto &screen) {
                     return screen.first.rfind("mipc2", 0) == 0;
                 })->second;
    auto minimap = gui.findControl("BTN_MINIMAP");
    for (const char *tag : {"LBL_TARGET0", "LBL_TARGET1"}) {
        auto icon = gui.findControl(tag);
        gui.clearSelection();
        const auto point = hud->screenCentreOf(tag);
        ASSERT_TRUE(point) << tag;
        gui.handle(input::Event::newMouseMotion({point->x, point->y, 0.0f, 0.0f}));
        EXPECT_FALSE(icon->isSelected()) << tag;
        EXPECT_TRUE(minimap->isSelected()) << tag;
    }
}
