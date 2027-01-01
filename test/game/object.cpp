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

#include <limits>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/game/action/attackobject.h"
#include "reone/game/action/closedoor.h"
#include "reone/game/action/docommand.h"
#include "reone/game/action/movetolocation.h"
#include "reone/game/action/movetoobject.h"
#include "reone/game/action/movetopoint.h"
#include "reone/game/action/opencontainer.h"
#include "reone/game/action/opendoor.h"
#include "reone/game/action/startconversation.h"
#include "reone/game/action/unlockobject.h"
#include "reone/game/action/wait.h"
#include "reone/game/attack.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/effect/abilityincrease.h"
#include "reone/game/effect/beam.h"
#include "reone/game/effect/bonusfeat.h"
#include "reone/game/effect/forceshield.h"
#include "reone/game/effect/invisibility.h"
#include "reone/game/effect/trueseeing.h"
#include "reone/game/effect/visual.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/gui/actionbar.h"
#include "reone/game/gui/areatransition.h"
#include "reone/game/gui/chargen/panel.h"
#include "reone/game/gui/conversation.h"
#include "reone/game/gui/dialog.h"
#include "reone/game/gui/hud.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/loadscreen.h"
#include "reone/game/gui/mainmenu.h"
#include "reone/game/gui/statussummary.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera/animated.h"
#include "reone/game/object/camera/dialog.h"
#include "reone/game/object/camera/firstperson.h"
#include "reone/game/object/camera/static.h"
#include "reone/game/object/camera/thirdperson.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/encounter.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/sound.h"
#include "reone/game/object/store.h"
#include "reone/game/object/trigger.h"
#include "reone/game/object/waypoint.h"
#include "reone/game/pathfinder.h"
#include "reone/game/player.h"
#include "reone/game/projectiles.h"
#include "reone/game/reputes.h"
#include "reone/game/room.h"
#include "reone/game/saveprovenance.h"
#include "reone/game/script/routines.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/camera/perspective.h"
#include "reone/graphics/font.h"
#include "reone/graphics/material.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/walkmesh.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/2da.h"
#include "reone/resource/exception/readfailed.h"
#include "reone/resource/gff.h"
#include "reone/resource/layout.h"
#include "reone/resource/parser/gff/are.h"
#include "reone/resource/provider/2das.h"
#include "reone/scene/clipplayer.h"
#include "reone/scene/collision.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/sound.h"
#include "reone/scene/node/trigger.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/script/executioncontext.h"
#include "reone/script/program.h"
#include "reone/system/exception/validation.h"
#include "reone/system/framerate.h"

#include "../fixtures/engine.h"
#include "../fixtures/scene.h"
#include "../fixtures/walkmesh.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

static SerializedIdentityContext testModuleIdentity() {
    return SerializedIdentityContext::moduleGraph("test-module");
}

static SerializedIdentityContext testDetachedIdentity() {
    return SerializedIdentityContext::detachedRecord("test-record");
}

namespace reone::game {

class TestStatusSummary : public StatusSummary {
public:
    using StatusSummary::StatusSummary;

    const std::string &resRef() const { return _resRef; }
    void injectGUI(std::shared_ptr<gui::IGUI> gui) { _gui = std::move(gui); }
    void setVisible(bool visible) { _visible = visible; }
    std::string formatDescription(
        StatusSummaryCategory category,
        const StatusSummaryEntry &entry,
        const std::string &authoredText) const {
        return descriptionText(category, entry, authoredText);
    }

    void captureDescription(
        StatusSummaryCategory category,
        std::shared_ptr<gui::Label> description) {
        auto &row = _rows[static_cast<size_t>(category)];
        row.description = std::move(description);
        row.descriptionExtent = row.description->extent();
        row.authoredText = row.description->text().text;
    }

    std::string formatCapturedDescription(
        StatusSummaryCategory category,
        const StatusSummaryEntry &entry) const {
        return descriptionText(
            category,
            entry,
            _rows[static_cast<size_t>(category)].authoredText);
    }
};

class TestConversation : public Conversation {
public:
    using Conversation::Conversation;

    void applyStatusSummaryEntriesForTest(const resource::Dialog::EntryReply &node) {
        applyStatusSummaryEntries(node);
    }

private:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
};

class TestScaledControl : public gui::Control {
public:
    TestScaledControl(gui::IGUI &gui, TestEngine &engine) :
        Control(
            gui,
            gui::ControlType::Panel,
            engine.services().scene.graphs,
            engine.services().graphics,
            engine.services().resource) {
    }

    void setAuthoredGeometry(Extent extent, int borderDimension, int hilightDimension) {
        _authoredExtent = extent;
        _extent = extent;
        _authoredBorderDimension = borderDimension;
        _authoredHilightDimension = hilightDimension;
        _border = std::make_shared<Border>();
        _border->dimension = borderDimension;
        _hilight = std::make_shared<Border>();
        _hilight->dimension = hilightDimension;
    }
};

class MixedStuntTestAccess {
public:
    static void loadParticipants(DialogGUI &gui, const std::shared_ptr<resource::Dialog> &dialog) {
        gui._dialog = dialog;
        gui.loadStuntParticipants();
    }

    static size_t participantCount(const DialogGUI &gui) {
        return gui._participantByTag.size();
    }

    static std::shared_ptr<Creature> participantCreature(DialogGUI &gui, const std::string &tag) {
        return std::dynamic_pointer_cast<Creature>(gui._participantByTag.at(tag).object.resolve());
    }

    static std::shared_ptr<graphics::Model> participantModel(DialogGUI &gui, const std::string &tag) {
        return gui._participantByTag.at(tag).model;
    }

    static bool applyAnimation(DialogGUI &gui, const std::string &tag, int ordinal) {
        auto cut = DialogGUI::decodeCutAnimation(ordinal);
        return cut && gui.applyCutAnimation(tag, *cut);
    }

    static std::optional<DialogGUI::CutAnimation> decodeCut(int ordinal) {
        return DialogGUI::decodeCutAnimation(ordinal);
    }

    static void setOwner(DialogGUI &gui, std::shared_ptr<Object> owner) {
        gui._owner = std::move(owner);
    }

    static void updateAnimationsForEntry(DialogGUI &gui, const resource::Dialog::EntryReply &entry) {
        gui._currentEntry = &entry;
        gui.updateParticipantAnimations(entry);
    }

    static void finish(DialogGUI &gui) {
        gui.onFinish();
    }
};

} // namespace reone::game

namespace reone::game {

class ActionBarTestAccess {
public:
    static void addAttackAction(ActionBar &bar, const std::shared_ptr<gui::Button> &button, const std::shared_ptr<gui::Button> &icon) {
        ActionBar::Slot slot;
        slot.slot.actions.emplace_back(ActionType::AttackObject);
        slot.button = button;
        slot.action = icon;
        bar._slots.push_back(std::move(slot));
    }
};

class HUDTestAccess {
public:
    static void setHealthControl(HUD &hud,
                                 std::shared_ptr<gui::IGUI> gui,
                                 std::shared_ptr<gui::Label> control) {
        hud._gui = std::move(gui);
        hud._controls.LBL_BACK1 = std::move(control);
    }

    static void setCapturePresentation(HUD &hud, bool presentation, bool combat, bool transition) {
        hud._capturePresentation = presentation;
        hud._captureCombatPresentation = combat;
        hud._captureTransitionPresentation = transition;
    }

    static std::tuple<bool, bool, bool> capturePresentation(const HUD &hud) {
        return {hud._capturePresentation, hud._captureCombatPresentation, hud._captureTransitionPresentation};
    }

};

} // namespace reone::game

void reone::game::TestGameModule::updateSceneGraph(Game &game, float dt, bool worldHeld) {
    game.updateSceneGraph(dt, worldHeld ? std::nullopt : std::make_optional(dt), std::nullopt);
}

std::pair<std::string, std::string> reone::game::TestGameModule::scheduledTransition(const Game &game) {
    return {game._nextModule, game._nextEntry};
}

void reone::game::TestGameModule::setActiveModuleArea(Game &game, std::shared_ptr<Area> area) {
    game._module = game.newModule();
    game._module->_area = std::move(area);
}

void reone::game::TestGameModule::configurePointerSelection(
    Game &game,
    Area &area,
    StaticCamera &camera,
    const std::vector<std::shared_ptr<Object>> &objects) {

    game._cameraType = CameraType::Static;
    area._staticCamera = &camera;
    game._nearestObjects.clear();
    for (const auto &object : objects) {
        game._nearestObjects.push_back({RuntimeObjectRef<Object>(object), true, false, true});
    }
}

void reone::game::TestGameModule::setPerceptionRanges(
    Creature &creature,
    float sight,
    float hearing) {

    creature._perception.sightRange = sight;
    creature._perception.hearingRange = hearing;
}

void reone::game::TestGameModule::setOnNotice(
    Creature &creature,
    std::string script) {

    creature._onNotice = std::move(script);
}

void reone::game::TestGameModule::updatePerception(Area &area) {
    area.updatePerceptionPasses(0.0f, true);
}

void reone::game::TestGameModule::prepareFadeArrival(Game &game) {
    game._fadeArrival = game._globalFade.beginArrival();
    game._fadeArrivalModule = game._module;
    game._globalFade.finishLoading(game._fadeArrival);
}

void reone::game::TestGameModule::setDialogGUI(Game &game, std::unique_ptr<DialogGUI> dialog) {
    game._dialog = std::move(dialog);
}

std::pair<glm::vec3, float> reone::game::TestGameModule::resolveModuleEntry(
    Module &module,
    std::string entry,
    const glm::vec3 &defaultPosition,
    float defaultFacing) {

    module._info.entryPosition = defaultPosition;
    module._info.entryFacing = defaultFacing;
    glm::vec3 position;
    float facing = 0.0f;
    module.getEntryPoint(entry, position, facing);
    return {position, facing};
}

void reone::game::TestGameModule::deserializeInventory(Game &game, Gff &gff) {
    game.deserializeInventory(gff);
}

namespace {

class TestAreaTransition : public AreaTransition {
public:
    using AreaTransition::AreaTransition;
    using AreaTransition::preload;
};

class TestInGameMenu : public InGameMenu {
public:
    using InGameMenu::InGameMenu;
    using InGameMenu::preload;
};

class TestLoadingScreen : public LoadingScreen {
public:
    using LoadingScreen::LoadingScreen;
    using LoadingScreen::preload;
};

class TestMainMenu : public MainMenu {
public:
    using MainMenu::MainMenu;
    using MainMenu::preload;
};

class PresentationLifecycleConversation : public Conversation {
public:
    using Conversation::Conversation;

    int startCount {0};
    int finishCount {0};
    int entryCount {0};

private:
    void loadEntry(int, bool) override { ++entryCount; }
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string) override {}
    void onStart() override { ++startCount; }
    void onFinish() override { ++finishCount; }
};

class RoutingConversation : public Conversation {
public:
    using Conversation::Conversation;

    int presentedEntryCount {0};
    std::vector<std::string> messages;

private:
    void setReplyLines(std::vector<std::string>) override {}
    void setMessage(std::string message) override { messages.push_back(std::move(message)); }
    void onLoadEntry() override { ++presentedEntryCount; }
};

class TestCreature : public Creature {
public:
    using Creature::Creature;

    void setSceneNode(std::shared_ptr<scene::SceneNode> node) {
        _sceneNode = std::move(node);
    }

    void setHitPointsForTest(int hitPoints) {
        _hitPoints = hitPoints;
        _maxHitPoints = hitPoints;
        _currentHitPoints = hitPoints;
    }
};

class TestPlaceable : public Placeable {
public:
    using Placeable::Placeable;

    void setSceneNode(std::shared_ptr<scene::SceneNode> node) {
        _sceneNode = std::move(node);
    }
};

std::pair<std::string, std::string> scheduledTransition(TestEngine &engine, const Game &game) {
    return engine.gameModule().scheduledTransition(game);
}

std::shared_ptr<TwoDA> makeBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar", "itemtype"});
    builder.row({"", "", "", "", "", "", "I_Credits", "", "", "", "", "", "23"});
    builder.row({"", "", "", "", "", "", "I_Datapad", "", "", "", "", "", ""});
    builder.row({"", "", "", "", "", "2", "I_Disguise", "", "", "", "-1", "", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeLightsaberBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar", "rangedweapon"});
    for (int i = 0; i <= 12; ++i) {
        if (i == 1) {
            builder.row({"1.5", "2", "2", "2", "4", "48", "w_stunbaton", "1", "1", "1", "-1", "", ""});
        } else if (i == 3) {
            builder.row({"1.5", "2", "2", "2", "6", "48", "w_vbroswrd", "1", "1", "2", "-1", "", ""});
        } else if (i == 8) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", "", ""});
        } else if (i == 12) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", "", "1"});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeAppearanceTable() {
    TwoDA::Builder builder;
    builder.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "creperspace"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    builder.row({"S", "1", "1", "-1", "", "", "", "0.6"});
    // Row 3 is a body model rather than a creature model, so tests can cover
    // the humanoid side of the animation naming split.
    builder.row({"B", "1", "1", "-1", "", "", "", "0.6"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeReputeTable() {
    TwoDA::Builder builder;
    builder.columns({"label", "hostile_1", "friendly_1", "hostile_2", "friendly_2", "neutral"});
    builder.row({"Player", "0", "100", "0", "100", "50"});
    builder.row({"Hostile_1", "100", "0", "0", "0", "50"});
    builder.row({"Friendly_1", "0", "100", "0", "0", "50"});
    builder.row({"Hostile_2", "0", "0", "100", "0", "50"});
    builder.row({"Friendly_2", "0", "0", "0", "100", "50"});
    builder.row({"Neutral", "50", "50", "50", "50", "100"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makeGenericDoorsTable() {
    TwoDA::Builder builder;
    builder.columns({"modelname"});
    builder.row({""});
    builder.row({"testdoor"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> makePlotTable() {
    TwoDA::Builder builder;
    builder.columns({"label", "xp"});
    builder.row({"journal_plot", "1000"});
    builder.row({"dialog_plot", "1000"});
    builder.row({"explicit_plot", "500"});
    return std::shared_ptr<TwoDA>(builder.build());
}

struct VitalityTestClass {
    NiceMock<MockStrings> strings;
    NiceMock<MockTwoDAs> twoDas;
    Classes classes {strings, twoDas};
    std::shared_ptr<CreatureClass> clazz;

    explicit VitalityTestClass(int hitDie, ClassType type = ClassType::Soldier) {
        TwoDA::Builder skills;
        auto skillsTable = std::shared_ptr<TwoDA>(skills.build());
        TwoDA::Builder saves;
        saves.columns({"level", "fortsave", "refsave", "willsave"})
            .row({"1", "0", "0", "0"});
        auto savesTable = std::shared_ptr<TwoDA>(saves.build());
        TwoDA::Builder attacks;
        attacks.columns({"bab"}).row({"0"});
        auto attacksTable = std::shared_ptr<TwoDA>(attacks.build());
        TwoDA::Builder defenses;
        defenses.columns({"def"}).row({"2"}).row({"2"});
        auto defensesTable = std::shared_ptr<TwoDA>(defenses.build());

        ON_CALL(twoDas, get("skills")).WillByDefault(Return(skillsTable));
        ON_CALL(twoDas, get("save")).WillByDefault(Return(savesTable));
        ON_CALL(twoDas, get("attack")).WillByDefault(Return(attacksTable));
        ON_CALL(twoDas, get("acbonus")).WillByDefault(Return(defensesTable));

        TwoDA::Builder classesTable;
        classesTable.columns({
            "name", "description", "hitdie", "skillpointbase",
            "str", "dex", "con", "int", "wis", "cha",
            "skillstable", "savingthrowtable", "attackbonustable",
            "armorclasscolumn", "featstable", "featgain", "spellgaintable"})
            .row({
                "0", "0", std::to_string(hitDie), "0",
                "10", "10", "10", "10", "10", "10",
                "unused", "save", "attack", "def", "", "", ""});

        clazz = std::make_shared<CreatureClass>(
            type, classes, strings, twoDas);
        clazz->load(*classesTable.build(), 0);
    }
};

std::shared_ptr<Gff> vitalityCreatureRecord(
    int baseHitPoints,
    int serializedCurrentHitPoints,
    int cachedMaxHitPoints,
    int constitution,
    int level,
    std::vector<FeatType> feats = {},
    bool isPC = false,
    std::vector<int> levelHitDice = {}) {
    auto classRecord = Gff::Builder()
                           .field(Gff::Field::newInt(
                               "Class", static_cast<int>(ClassType::Soldier)))
                           .field(Gff::Field::newShort("ClassLevel", level))
                           .build();
    std::vector<std::shared_ptr<Gff>> featRecords;
    for (auto feat : feats) {
        featRecords.push_back(
            Gff::Builder()
                .field(Gff::Field::newWord(
                    "Feat", static_cast<uint16_t>(feat)))
                .build());
    }
    Gff::Builder record;
    record.field(Gff::Field::newDword("ObjectId", 82))
        .field(Gff::Field::newShort("HitPoints", baseHitPoints))
        .field(Gff::Field::newShort(
            "CurrentHitPoints", serializedCurrentHitPoints))
        .field(Gff::Field::newShort("MaxHitPoints", cachedMaxHitPoints))
        .field(Gff::Field::newByte("IsPC", isPC))
        // Not balanced to the player's level, which TSL does by default.
        .field(Gff::Field::newByte("MultiplierSet", 0))
        .field(Gff::Field::newByte("Con", constitution))
        .field(Gff::Field::newList("ClassList", {classRecord}))
        .field(Gff::Field::newList("FeatList", std::move(featRecords)))
        .field(Gff::Field::newDword("Appearance_Type", 0))
        .field(Gff::Field::newWord("SoundSetFile", 0xffff))
        .field(Gff::Field::newByte("BodyBag", 0xff))
        .field(Gff::Field::newByte("PerceptionRange", 0xff));
    // The player character's per-level hit dice.
    if (!levelHitDice.empty()) {
        std::vector<std::shared_ptr<Gff>> levels;
        for (int hitDie : levelHitDice) {
            levels.push_back(
                Gff::Builder()
                    .field(Gff::Field::newByte("LvlStatHitDie", hitDie))
                    .build());
        }
        record.field(Gff::Field::newList("LvlStatList", std::move(levels)));
    }
    return record.build();
}

std::shared_ptr<Gff> makeJournalWithPlotXP() {
    auto entry = std::make_shared<Gff>(
        0,
        std::vector<Gff::Field> {
            Gff::Field::newDword("ID", 70),
            Gff::Field::newFloat("XP_Percentage", 0.2f)});
    auto category = std::make_shared<Gff>(
        0,
        std::vector<Gff::Field> {
            Gff::Field::newCExoString("Tag", "journal_plot"),
            Gff::Field::newInt("PlotIndex", 0),
            Gff::Field::newList("EntryList", {entry})});
    return std::make_shared<Gff>(
        0xffffffff,
        std::vector<Gff::Field> {
            Gff::Field::newList("Categories", {category})});
}

// Obstruction reported by the shared testWalk stub. Null by default, so walking
// is unobstructed unless a test opts in through ScopedWalkObstruction.
scene::IUser *&walkObstruction() {
    static scene::IUser *obstruction = nullptr;
    return obstruction;
}

class ScopedWalkObstruction {
public:
    explicit ScopedWalkObstruction(scene::IUser &obstruction) {
        walkObstruction() = &obstruction;
    }

    ~ScopedWalkObstruction() {
        walkObstruction() = nullptr;
    }
};

scene::MockSceneGraph &testSceneGraph(TestEngine &engine) {
    static NiceMock<scene::MockSceneGraph> graph;
    static bool initialized = false;
    if (!initialized) {
        EXPECT_CALL(engine.sceneModule().graphs(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(ReturnRef(graph));
        ON_CALL(graph, newCamera())
            .WillByDefault(Invoke([&engine]() {
                return std::make_shared<scene::CameraSceneNode>(
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
            }));
        ON_CALL(graph, newTrigger(_))
            .WillByDefault(Invoke([&engine](std::vector<glm::vec3> geometry) {
                return std::make_shared<scene::TriggerSceneNode>(
                    std::move(geometry),
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
            }));
        ON_CALL(graph, newModel(_, _))
            .WillByDefault(Invoke([&engine](std::shared_ptr<graphics::Model> model, scene::ModelUsage usage) {
                auto node = std::make_shared<scene::ModelSceneNode>(
                    model,
                    usage,
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
                node->init();
                return node;
            }));
        ON_CALL(graph, newWalkmesh(_))
            .WillByDefault(Invoke([&engine](std::shared_ptr<graphics::Walkmesh> walkmesh) {
                // init() is skipped on purpose: it uploads a debug-render mesh,
                // which needs the render thread. Collision only consults the
                // node's enabled flag and transform.
                return std::make_shared<scene::WalkmeshSceneNode>(
                    walkmesh,
                    graph,
                    engine.services().graphics,
                    engine.services().audio,
                    engine.services().resource);
            }));
        ON_CALL(graph, testWalkExcluding(_, _, _, _))
            .WillByDefault(Invoke([](const glm::vec3 &origin,
                                     const glm::vec3 &dest,
                                     const std::vector<const scene::IUser *> &excluded,
                                     scene::Collision &collision) {
                auto *obstruction = walkObstruction();
                if (!obstruction || std::find(excluded.begin(), excluded.end(), obstruction) != excluded.end()) {
                    return false;
                }
                collision.user = obstruction;
                collision.intersection = dest;
                collision.normal = glm::vec3(0.0f, -1.0f, 0.0f);
                collision.material = 0;
                return true;
            }));
        ON_CALL(graph, testWalk(_, _, _, _))
            .WillByDefault(Invoke([](const glm::vec3 &origin,
                                     const glm::vec3 &dest,
                                     const scene::IUser *excludeUser,
                                     scene::Collision &collision) {
                return graph.testWalkExcluding(origin, dest, {excludeUser}, collision);
            }));
        // The ground is one room's walkable surface, material 0, at height 0.
        static std::shared_ptr<graphics::Walkmesh> roomWalkmesh {std::make_shared<graphics::Walkmesh>()};
        static auto room = std::make_shared<scene::WalkmeshSceneNode>(
            roomWalkmesh,
            graph,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource);
        ON_CALL(graph, findRoomWalkmesh(_))
            .WillByDefault(Return(room));
        ON_CALL(graph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
        initialized = true;
    }
    ON_CALL(static_cast<MockSurfaces &>(engine.services().game.surfaces), isWalkable(0))
        .WillByDefault(Return(true));
    return graph;
}

std::shared_ptr<graphics::Walkmesh> makeDoorWalkmesh() {
    auto walkmesh = std::make_shared<graphics::Walkmesh>();
    walkmesh->vertices = {
        glm::vec3(-2.0f, -0.5f, 0.0f),
        glm::vec3(2.0f, -0.5f, 3.0f),
        glm::vec3(2.0f, 0.5f, 0.0f)};
    walkmesh->normals = {
        glm::vec3(0.0f, 0.0f, 1.0f),
    };
    walkmesh->faces = {{0, 1, 2}};
    walkmesh->materials = {0};
    return walkmesh;
}

std::shared_ptr<Door> makeTransitionDoor(
    Game &game,
    TestEngine &engine,
    uint8_t linkedToFlags = 1,
    std::string linkedToModule = "destination_module",
    std::string linkedTo = "destination_waypoint",
    glm::vec3 position = glm::vec3(0.0f),
    float bearing = 0.0f) {

    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .field(Gff::Field::newFloat("Bearing", bearing))
                   .field(Gff::Field::newByte("LinkedToFlags", linkedToFlags))
                   .field(Gff::Field::newResRef("LinkedToModule", std::move(linkedToModule)))
                   .field(Gff::Field::newCExoString("LinkedTo", std::move(linkedTo)))
                   .field(Gff::Field::newCExoLocString("TransitionDestin", -1, "Destination Area"))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::shared_ptr<Waypoint> addEntryWaypoint(
    Game &game,
    const std::shared_ptr<Area> &area,
    std::string tag,
    const glm::vec3 &position,
    float facing = 0.0f) {

    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newFloat("XPosition", position.x))
                   .field(Gff::Field::newFloat("YPosition", position.y))
                   .field(Gff::Field::newFloat("ZPosition", position.z))
                   .field(Gff::Field::newFloat("XOrientation", -glm::sin(facing)))
                   .field(Gff::Field::newFloat("YOrientation", glm::cos(facing)))
                   .build();
    auto waypoint = game.newWaypoint();
    waypoint->deserialize(*gff, SerializedIdentityContext::templateResource());
    area->add(waypoint);
    return waypoint;
}

// Door without linked-module metadata, so it blocks and opens without also
// generating a transition trigger.
std::shared_ptr<Door> makePlainDoor(
    Game &game,
    TestEngine &engine,
    bool locked = false,
    std::string onOpen = "",
    glm::vec3 position = glm::vec3(0.0f),
    bool notBlastable = false) {

    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor1", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorWalkmesh()));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newByte("Locked", locked ? 1 : 0))
                   .field(Gff::Field::newShort("HP", 20))
                   .field(Gff::Field::newResRef("OnOpen", std::move(onOpen)))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .field(Gff::Field::newByte("NotBlastable", notBlastable ? 1 : 0))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::shared_ptr<Creature> makeMovingCreature(
    Game &game,
    TestEngine &engine,
    std::string onBlocked = "",
    bool passable = false) {

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    // Perception ranges come from the test; battle excitement is outside it.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("ranges"))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("excitedduration"))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());

    auto gff = Gff::Builder()
                   .field(Gff::Field::newDword("Appearance_Type", 0))
                   .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                   .field(Gff::Field::newByte("BodyBag", 0xff))
                   .field(Gff::Field::newByte("PerceptionRange", 0xff))
                   .field(Gff::Field::newResRef("ScriptOnBlocked", std::move(onBlocked)))
                   .field(Gff::Field::newByte("IgnoreCrePath", passable ? 1 : 0))
                   .build();
    auto creature = game.newCreature();
    creature->deserialize(*gff, SerializedIdentityContext::templateResource());
    // Moving takes a creature that is standing: a party member at 0 hit points
    // is down and anyone else at 0 is dead. An ordinary creature's maximum is
    // its base hit points, which regeneration then keeps.
    creature->setPC(false);
    creature->setMaxHitPoints(10);
    creature->setCurrentHitPoints(10);
    return creature;
}

// One frame of a walk toward dest, as move actions take it: the step is
// tested for walls and creatures before the creature moves. A walk that has
// ended sets out afresh, straight at dest. True when the walk ended.
bool walkerStep(Area &area, Creature &creature, const glm::vec3 &dest, float dt = 1.0f) {
    if (!TestGameModule::hasAreaRuntimePath(creature)) {
        TestGameModule::setAreaRuntimeStraightPath(creature, area.pathfinder(), dest);
    }
    return creature.navigateTo(dest, false, 0.1f, dt);
}

// A trigger's two-metre square outline about its position.
std::vector<std::shared_ptr<Gff>> makeSquareTriggerGeometry() {
    std::vector<std::shared_ptr<Gff>> geometry;
    for (const auto &point : std::vector<glm::vec2> {
             {-1.0f, -1.0f},
             {-1.0f, 1.0f},
             {1.0f, 1.0f},
             {1.0f, -1.0f}}) {
        geometry.push_back(
            Gff::Builder()
                .field(Gff::Field::newFloat("PointX", point.x))
                .field(Gff::Field::newFloat("PointY", point.y))
                .field(Gff::Field::newFloat("PointZ", 0.0f))
                .build());
    }
    return geometry;
}

std::shared_ptr<Gff> makeTransitionTriggerGff(
    std::string linkedToModule,
    std::string linkedTo,
    std::string onEnter = "",
    std::optional<std::string> transitionDestin = std::nullopt) {

    Gff::Builder builder;
    builder.field(Gff::Field::newInt("Type", 1))
        .field(Gff::Field::newByte("LinkedToFlags", 2))
        .field(Gff::Field::newResRef("LinkedToModule", std::move(linkedToModule)))
        .field(Gff::Field::newCExoString("LinkedTo", std::move(linkedTo)))
        .field(Gff::Field::newList("Geometry", makeSquareTriggerGeometry()));
    if (!onEnter.empty()) {
        builder.field(Gff::Field::newResRef("ScriptOnEnter", std::move(onEnter)));
    }
    if (transitionDestin) {
        builder.field(Gff::Field::newCExoLocString("TransitionDestin", -1, std::move(*transitionDestin)));
    }
    return builder.build();
}

// A generic trigger, which runs its enter script; an area transition does not.
std::shared_ptr<Gff> makeEnterTriggerGff(std::string onEnter) {
    return Gff::Builder()
        .field(Gff::Field::newInt("Type", 0))
        .field(Gff::Field::newList("Geometry", makeSquareTriggerGeometry()))
        .field(Gff::Field::newResRef("ScriptOnEnter", std::move(onEnter)))
        .build();
}

std::shared_ptr<script::ScriptProgram> makeStartNewModuleScript(
    std::string module,
    std::string waypoint) {

    auto program = std::make_shared<script::ScriptProgram>("override_transition");
    for (int i = 0; i < 6; ++i) {
        program->add(script::Instruction::newCONSTS(""));
    }
    program->add(script::Instruction::newCONSTS(std::move(waypoint)));
    program->add(script::Instruction::newCONSTS(std::move(module)));
    program->add(script::Instruction::newACTION(509, 8)); // StartNewModule
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

std::shared_ptr<Gff> makeDisguiseItemGff(int appearance) {
    auto property = Gff::Builder()
                        .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::Disguise)))
                        .field(Gff::Field::newWord("Subtype", appearance))
                        .build();
    // An equipped entry names its slot by its struct type.
    return Gff::Builder()
        .type(1u << InventorySlots::body)
        .field(Gff::Field::newInt("BaseItem", 2))
        .field(Gff::Field::newList("PropertiesList", {std::move(property)}))
        .build();
}

std::shared_ptr<Item> makeItem(Game &game, std::string tag, int baseItem, int stackSize) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", stackSize))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    item->setDropable(true);
    return item;
}

std::shared_ptr<graphics::Animation> makeAnimation(
    std::string name,
    std::vector<graphics::Animation::Event> events = {},
    float transitionTime = 0.0f) {
    auto root = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        false,
        nullptr);
    root->vectorTracks()[graphics::ControllerTypes::position].add(0.0f, glm::vec3(0.0f));
    root->vectorTracks()[graphics::ControllerTypes::position].add(1.0f, glm::vec3(1.0f));
    return graphics::newClip(
        std::move(name),
        1.0f,
        transitionTime,
        "root_node",
        std::move(root),
        std::move(events));
}

std::shared_ptr<graphics::Model> makeModel(
    std::string name,
    std::vector<std::shared_ptr<graphics::Animation>> animations,
    int classification = graphics::MdlClassification::other) {
    auto root = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    return std::make_shared<graphics::Model>(
        std::move(name),
        classification,
        std::move(root),
        std::move(animations),
        "",
        1.0f);
}

// Records the main texture of each mesh drawn.
class MainTextureRecorder : public scene::NullRenderPass {
public:
    std::vector<std::string> names;

    void draw(graphics::Mesh &, graphics::Material &material, const glm::mat4 &, const glm::mat4 &) override {
        names.push_back(material.mainTexture()->name());
    }
};

// Records the reflection of each mesh drawn, as a cube map or a 2D one, and
// empty for one without.
class ReflectionRecorder : public scene::NullRenderPass {
public:
    std::vector<std::string> names;

    void draw(graphics::Mesh &, graphics::Material &material, const glm::mat4 &, const glm::mat4 &) override {
        const auto *cube = material.texture<graphics::TextureUnits::envMapCube>();
        const auto *envmap = cube ? cube : material.texture<graphics::TextureUnits::envMap>();
        names.push_back(envmap ? envmap->name() : std::string());
    }
};

// A model of a mesh for each of \p textures, named mesh0 and on, with a hook.
std::shared_ptr<graphics::Model> makeTexturedModel(std::string name, const std::string &hook, const std::vector<std::string> &textures) {
    const glm::quat unrotated(1.0f, 0.0f, 0.0f, 0.0f);
    auto root = std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), unrotated, true, nullptr);
    root->addChild(std::make_shared<graphics::ModelNode>(1, hook, glm::vec3(0.0f), unrotated, true, root.get()));
    for (size_t i = 0; i < textures.size(); ++i) {
        graphics::Mesh::VertexLayout layout;
        layout.stride = 3 * sizeof(float);
        layout.offPosition = 0;
        auto mesh = std::make_shared<graphics::ModelNode::TriangleMesh>();
        mesh->mesh = std::make_shared<graphics::Mesh>(std::vector<float> {0.0f, 0.0f, 0.0f}, layout, std::vector<graphics::Mesh::Face>());
        mesh->render = true;
        mesh->diffuseMap = textures[i];
        auto node = std::make_shared<graphics::ModelNode>(static_cast<uint16_t>(2 + i), "mesh" + std::to_string(i), glm::vec3(0.0f), unrotated, true, root.get());
        node->setMesh(std::move(mesh));
        root->addChild(std::move(node));
    }
    return std::make_shared<graphics::Model>(
        std::move(name), graphics::MdlClassification::character, std::move(root),
        std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f);
}

// The main textures a model's meshes are drawn in, in the order of their names.
std::vector<std::string> drawnTextures(scene::ModelSceneNode &model, int meshCount) {
    MainTextureRecorder pass;
    for (int i = 0; i < meshCount; ++i) {
        static_cast<scene::MeshSceneNode *>(model.findPart("mesh" + std::to_string(i)))->render(pass);
    }
    return pass.names;
}

// A game whose creatures have a body of two meshes, in the skin and cloth
// textures, and whose appearance row gives an envmap. A character (model type
// B) also has a head of one mesh, with a mask hook. Textures are made by the
// name asked for, except an area's map image and cm_missing. The skin names
// cm_own as its reflection, and the cloth has alpha and names none.
struct ReflectionHarness {
    TestEngine engine;
    StubConsole console;
    graphics::GraphicsOptions graphicsOptions;
    std::unique_ptr<scene::SceneGraph> graph;
    std::unique_ptr<Game> game;

    explicit ReflectionHarness(const std::string &envmap, const std::string &modelType = "F") {
        engine.init();
        game = std::make_unique<Game>(GameID::KotOR, "", engine.options(), engine.services(), console);
        graph = std::make_unique<scene::SceneGraph>(
            "test",
            engine.sceneModule().renderPipelineFactory(),
            graphicsOptions,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource);
        EXPECT_CALL(engine.sceneModule().graphs(), get(_)).WillRepeatedly(ReturnRef(*graph));
        EXPECT_CALL(engine.resourceModule().twoDas(), get(_)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
                TwoDA::Builder()
                    .columns({"modeltype", "race", "modela", "normalhead", "envmap"})
                    .row({modelType, "body", "body", "0", envmap})
                    .build())));
        EXPECT_CALL(engine.resourceModule().twoDas(), get("heads"))
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
                TwoDA::Builder()
                    .columns({"head"})
                    .row({"head"})
                    .build())));
        EXPECT_CALL(engine.resourceModule().models(), get("body"))
            .WillRepeatedly(Return(makeTexturedModel("body", Creature::kHeadHookNode, {"skin", "cloth"})));
        EXPECT_CALL(engine.resourceModule().models(), get("head"))
            .WillRepeatedly(Return(makeTexturedModel("head", "gogglehook", {"skin"})));
        EXPECT_CALL(engine.resourceModule().textures(), get(_, _))
            .WillRepeatedly(Invoke([](const std::string &name, graphics::TextureUsage usage) -> std::shared_ptr<graphics::Texture> {
                if (usage == graphics::TextureUsage::AreaMap || name == "cm_missing") {
                    return nullptr;
                }
                auto texture = std::make_shared<graphics::Texture>(name, graphics::TextureType::TwoDim, graphics::Texture::Properties());
                if (name == "skin") {
                    graphics::Texture::Features features;
                    features.envmapTexture = "cm_own";
                    texture->setFeatures(features);
                } else if (name == "cloth") {
                    texture->setPixelFormat(graphics::PixelFormat::DXT5);
                    // Arbitrary, but below one.
                    texture->setAlphaMean(0.5f);
                }
                return texture;
            }));
    }

    /** Has a creature live through a frame of \p dt seconds. */
    void passFrame(Creature &creature, float dt) {
        TestGameModule::advanceWorldTime(*game, dt);
        creature.update(dt);
    }

    std::shared_ptr<Area> newArea(const std::string &defaultEnvMap) {
        auto area = game->newArea();
        resource::generated::ARE are;
        are.DefaultEnvMap = defaultEnvMap;
        TestGameModule::loadAreaARE(*area, are);
        return area;
    }

    std::shared_ptr<Creature> newCreature() {
        auto creature = game->newCreature();
        creature->setAppearance(0);
        creature->loadAppearance();
        return creature;
    }

    // The reflection the creature's body is drawn with, empty for none.
    static std::string bodyReflection(Creature &creature) {
        return reflection(*std::static_pointer_cast<scene::ModelSceneNode>(creature.sceneNode()));
    }

    // The reflection the creature's head is drawn with, empty for none.
    static std::string headReflection(Creature &creature) {
        auto body = std::static_pointer_cast<scene::ModelSceneNode>(creature.sceneNode());
        auto head = body->getAttachment(Creature::kHeadHookNode);
        return head ? reflection(*head) : "no head";
    }

    static std::string reflection(scene::ModelSceneNode &model) {
        ReflectionRecorder pass;
        static_cast<scene::MeshSceneNode *>(model.findPart("mesh0"))->render(pass);
        return pass.names.empty() ? "not drawn" : pass.names.front();
    }
};

std::shared_ptr<Dialog> makeRoutingDialog() {
    auto dialog = std::make_shared<Dialog>();
    dialog->startEntries.push_back(Dialog::EntryReplyLink {0});

    Dialog::EntryReply routing;
    routing.delay = -1;
    routing.cameraId = 0;
    routing.replies.push_back(Dialog::EntryReplyLink {0});
    dialog->entries.push_back(std::move(routing));

    Dialog::EntryReply visible;
    visible.text = "visible";
    visible.delay = 30;
    dialog->entries.push_back(std::move(visible));

    Dialog::EntryReply continuation;
    continuation.entries.push_back(Dialog::EntryReplyLink {1});
    dialog->replies.push_back(std::move(continuation));
    return dialog;
}

} // namespace

// Surface materials: 1 dirt, 3 grass, 5 wood, 6 water, 10 metal, 11 puddles,
// 12 swamp, 13 mud. Footstep types 6 and 7 have wings.
TEST(Creature, raises_dust_on_dirt_and_a_splash_in_water_from_a_step_but_nothing_with_wings) {
    EXPECT_EQ(FootstepDisturbance::Dust, getFootstepDisturbance(1, 0));
    for (int material : {6, 11, 12, 13}) {
        EXPECT_EQ(FootstepDisturbance::Splash, getFootstepDisturbance(material, 0)) << material;
    }
    for (int material : {3, 5, 10}) {
        EXPECT_EQ(FootstepDisturbance::None, getFootstepDisturbance(material, 0)) << material;
    }
    for (int footstepType : {6, 7}) {
        EXPECT_EQ(FootstepDisturbance::None, getFootstepDisturbance(1, footstepType)) << footstepType;
        EXPECT_EQ(FootstepDisturbance::None, getFootstepDisturbance(6, footstepType)) << footstepType;
    }
}

TEST(Creature, turns_a_bolt_aside_with_its_weapon_class_clip_and_in_tsl_by_hand_without_lightsabers) {
    // KotOR: the melee classes' clips, and none for other weapons or a creature model.
    EXPECT_EQ("c2n1", getBoltDeflectionAnimation(false, false, CreatureWieldType::SingleSword, false, 1));
    EXPECT_EQ("c4n2", getBoltDeflectionAnimation(false, false, CreatureWieldType::DualSwords, false, 2));
    EXPECT_EQ("", getBoltDeflectionAnimation(false, false, CreatureWieldType::BlasterPistol, false, 1));
    EXPECT_EQ("", getBoltDeflectionAnimation(false, false, CreatureWieldType::HandToHandComplex, false, 1));
    EXPECT_EQ("", getBoltDeflectionAnimation(false, true, CreatureWieldType::SingleSword, true, 1));
    // TSL: the melee classes' clips with lightsabers, the complex unarmed
    // class's own, and the hand otherwise.
    EXPECT_EQ("c3n2", getBoltDeflectionAnimation(true, false, CreatureWieldType::DoubleBladedSword, true, 2));
    EXPECT_EQ("deflect", getBoltDeflectionAnimation(true, false, CreatureWieldType::SingleSword, false, 1));
    EXPECT_EQ("c10n1", getBoltDeflectionAnimation(true, false, CreatureWieldType::HandToHandComplex, false, 1));
    EXPECT_EQ("deflect", getBoltDeflectionAnimation(true, false, CreatureWieldType::BlasterRifle, false, 1));
    EXPECT_EQ("", getBoltDeflectionAnimation(true, true, CreatureWieldType::SingleSword, true, 1));
}

TEST(Creature, restores_the_creation_script_flag_only_from_a_saved_record) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto record = [](std::optional<uint8_t> creationScriptFired) {
        Gff::Builder builder;
        builder.field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff));
        if (creationScriptFired) {
            builder.field(Gff::Field::newByte(
                "CreatnScrptFird", *creationScriptFired));
        }
        return builder.build();
    };

    // A blueprint says nothing about creation, so the creature still owes its
    // OnSpawn. A save record is authoritative either way.
    auto blueprint = game.newCreature();
    blueprint->deserialize(
        *record(std::nullopt), SerializedIdentityContext::templateResource());
    EXPECT_FALSE(blueprint->spawnScriptFired());

    auto restoredSpawned = game.newCreature();
    restoredSpawned->deserialize(*record(1), testModuleIdentity());
    EXPECT_TRUE(restoredSpawned->spawnScriptFired());

    auto restoredUnspawned = game.newCreature();
    restoredUnspawned->deserialize(*record(0), testModuleIdentity());
    EXPECT_FALSE(restoredUnspawned->spawnScriptFired());
}

TEST(Creature, stands_ready_by_the_weapons_in_its_hands) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));
    // The row of a character. A creature model has one ready pose for all.
    static constexpr int kCharacterAppearance = 3;
    auto actor = game.newCreature();
    actor->changeAppearance(kCharacterAppearance);
    const Object &shown = *actor;

    EXPECT_EQ("g8r1", shown.getAnimationName(AnimationType::LoopingReady)) << "with empty hands";

    auto pistol = makeItem(game, "g_w_blstrpstl01", 12, 1);
    ASSERT_TRUE(actor->equip(InventorySlots::rightWeapon, pistol));
    EXPECT_EQ("g5r1", shown.getAnimationName(AnimationType::LoopingReady)) << "with a pistol";

    ASSERT_TRUE(actor->moveEquippedItemTo(pistol, *actor));
    ASSERT_TRUE(actor->equip(InventorySlots::rightWeapon, makeItem(game, "g_w_lghtsbr01", 8, 1)));
    EXPECT_EQ("g2r1", shown.getAnimationName(AnimationType::LoopingReady)) << "with a sword";

    ASSERT_TRUE(actor->equip(InventorySlots::leftWeapon, makeItem(game, "g_w_vbroswrd01", 3, 1)));
    EXPECT_EQ("g4r1", shown.getAnimationName(AnimationType::LoopingReady)) << "with two swords";

    Game tsl(GameID::TSL, "", engine.options(), engine.services(), console);
    auto brawler = tsl.newCreature();
    brawler->changeAppearance(kCharacterAppearance);
    brawler->attributes().addFeat(FeatType::ComplexUnarmedAnims);
    const Object &trained = *brawler;
    EXPECT_EQ("g10r1", trained.getAnimationName(AnimationType::LoopingReady)) << "trained to fight with empty hands";
}

TEST(Creature, takes_the_record_portrait_resref_when_its_portrait_id_names_no_row) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto record = Gff::Builder()
                      .field(Gff::Field::newDword("Appearance_Type", 0))
                      .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                      .field(Gff::Field::newByte("BodyBag", 0xff))
                      .field(Gff::Field::newByte("PerceptionRange", 0xff))
                      .field(Gff::Field::newWord("PortraitId", static_cast<uint16_t>(Creature::kNoPortraitId)))
                      .field(Gff::Field::newResRef("Portrait", "po_custom"))
                      .build();
    auto creature = game.newCreature();
    creature->deserialize(*record, SerializedIdentityContext::templateResource());

    EXPECT_FALSE(creature->portraitId());
    EXPECT_EQ("po_custom", creature->portraitResRef());
    EXPECT_EQ("po_custom", creature->portraitResRefForGoodEvil());
}

TEST(Creature, shows_the_portrait_row_its_portrait_id_names_and_not_the_record_resref) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    std::vector<Portrait> rows(2);
    rows[1].resRef = "po_row";
    auto &portraits = static_cast<MockPortraits &>(engine.services().game.portraits);
    EXPECT_CALL(portraits, portraits()).WillRepeatedly(ReturnRef(rows));

    auto record = Gff::Builder()
                      .field(Gff::Field::newDword("Appearance_Type", 0))
                      .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                      .field(Gff::Field::newByte("BodyBag", 0xff))
                      .field(Gff::Field::newByte("PerceptionRange", 0xff))
                      .field(Gff::Field::newWord("PortraitId", 1))
                      .field(Gff::Field::newResRef("Portrait", "po_custom"))
                      .build();
    auto creature = game.newCreature();
    creature->deserialize(*record, SerializedIdentityContext::templateResource());

    EXPECT_EQ(std::optional<int>(1), creature->portraitId());
    EXPECT_TRUE(creature->portraitResRef().empty());
    EXPECT_EQ("po_row", creature->portraitResRefForGoodEvil());
    Mock::VerifyAndClearExpectations(&portraits);
}

// A script that activates a sound object starts its first sound at once. The
// node was found inaudible while the object was inactive, so it has to wait
// for the scene to tell again rather than skip that sound.
TEST(SoundObject, activating_forgets_the_audibility_found_while_inactive) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // The mock keeps the graph past the test, and the graph keeps its options.
    static graphics::GraphicsOptions graphicsOptions;
    auto graph = std::make_shared<scene::SceneGraph>(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    // A scene of its own, so other tests' expectations on the graphs still hold.
    const std::string sceneName {"sound_activation"};
    EXPECT_CALL(engine.sceneModule().graphs(), get(sceneName))
        .Times(AnyNumber())
        .WillRepeatedly([graph](const std::string &) -> scene::ISceneGraph & {
            return *graph;
        });
    auto record = Gff::Builder()
                      .field(Gff::Field::newByte("Active", 0))
                      .field(Gff::Field::newByte("Positional", 0))
                      .build();
    auto sound = game.newSound(sceneName);
    sound->deserialize(*record, SerializedIdentityContext::templateResource());
    auto node = std::static_pointer_cast<scene::SoundSceneNode>(sound->sceneNode());
    ASSERT_TRUE(node);
    node->setAudible(false);

    sound->setActive(true);

    EXPECT_TRUE(node->isEnabled());
    EXPECT_FALSE(node->isAudibilityKnown());
}

TEST(SoundObject, plays_from_its_elevation_above_its_position) {
    ReflectionHarness harness("");
    auto record = Gff::Builder()
                      .field(Gff::Field::newByte("Positional", 0))
                      .field(Gff::Field::newFloat("Elevation", 2.0f))
                      .build();
    auto sound = harness.game->newSound();
    sound->deserialize(*record, SerializedIdentityContext::templateResource());

    sound->setPosition(glm::vec3(1.0f, 2.0f, 3.0f));

    ASSERT_TRUE(sound->sceneNode());
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 5.0f), sound->sceneNode()->origin());
}

TEST(Conversation, should_finish_active_presentation_before_starting_replacement) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);
    PresentationLifecycleConversation conversation(game, engine.services());
    auto first = std::make_shared<Dialog>();
    auto second = std::make_shared<Dialog>();
    auto firstOwner = game.newCreature();
    auto secondOwner = game.newCreature();
    first->startEntries.push_back(Dialog::EntryReplyLink {});
    first->entries.emplace_back();
    second->startEntries.push_back(Dialog::EntryReplyLink {});
    second->entries.emplace_back();

    conversation.start(first, firstOwner);
    EXPECT_TRUE(firstOwner->isInConversation());
    conversation.start(second, secondOwner);

    EXPECT_EQ(conversation.startCount, 2);
    EXPECT_EQ(conversation.entryCount, 2);
    EXPECT_EQ(conversation.finishCount, 1);
    EXPECT_FALSE(firstOwner->isInConversation());
    EXPECT_TRUE(secondOwner->isInConversation());

    conversation.cleanupForModuleTransition();
    EXPECT_FALSE(secondOwner->isInConversation());
}

TEST(EquipmentStack, reequips_a_restored_offhand_lightsaber_after_inventory_merge) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto actor = game.newCreature();
    auto mainHand = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offHand = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto inventorySaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(mainHand->blueprintResRef().empty());
    ASSERT_TRUE(offHand->blueprintResRef().empty());
    ASSERT_TRUE(inventorySaber->blueprintResRef().empty());

    ASSERT_TRUE(actor->equip(InventorySlots::rightWeapon, mainHand));
    ASSERT_TRUE(actor->equip(InventorySlots::leftWeapon, offHand));
    actor->addItem(inventorySaber);

    ASSERT_TRUE(actor->moveEquippedItemTo(offHand, *actor));

    ASSERT_EQ(1u, actor->items().size());
    ASSERT_EQ(inventorySaber, actor->items().front());
    ASSERT_EQ(2, inventorySaber->stackSize());
    ASSERT_EQ(actor->id(), inventorySaber->owner());
    ASSERT_EQ(mainHand, actor->getEquippedItem(InventorySlots::rightWeapon));
    ASSERT_FALSE(actor->getEquippedItem(InventorySlots::leftWeapon));

    auto decision = evaluateEquipmentCandidate(
        *actor, InventorySlots::leftWeapon, inventorySaber.get());
    ASSERT_TRUE(decision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, decision.action);

    auto candidate = takeEquipmentCandidate(game, *actor, inventorySaber);
    ASSERT_TRUE(candidate);
    EXPECT_NE(inventorySaber, candidate);
    EXPECT_EQ(1, inventorySaber->stackSize());
    EXPECT_EQ(8, candidate->baseItemType());
    EXPECT_EQ(1, candidate->stackSize());

    ASSERT_TRUE(actor->equip(InventorySlots::leftWeapon, candidate));
    EXPECT_EQ(mainHand, actor->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ(candidate, actor->getEquippedItem(InventorySlots::leftWeapon));
    EXPECT_EQ(actor->id(), candidate->owner());
    EXPECT_EQ(1u, actor->items().size());
    EXPECT_EQ(1, actor->items().front()->stackSize());
}

TEST(EquipmentCompatibility, accepts_lightsaber_and_vibroblade_in_either_hand_order) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto saberMainActor = game.newCreature();
    auto mainSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offVibroblade = makeItem(game, "g_w_vbroswrd01", 3, 1);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::rightWeapon, mainSaber));
    auto vibrobladeDecision = evaluateEquipmentCandidate(
        *saberMainActor, InventorySlots::leftWeapon, offVibroblade.get());
    ASSERT_TRUE(vibrobladeDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, vibrobladeDecision.action);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::leftWeapon, offVibroblade));

    auto vibrobladeMainActor = game.newCreature();
    auto mainVibroblade = makeItem(game, "g_w_vbroswrd01", 3, 1);
    auto offSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(vibrobladeMainActor->equip(InventorySlots::rightWeapon, mainVibroblade));
    auto saberDecision = evaluateEquipmentCandidate(
        *vibrobladeMainActor, InventorySlots::leftWeapon, offSaber.get());
    ASSERT_TRUE(saberDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, saberDecision.action);
    ASSERT_TRUE(vibrobladeMainActor->equip(InventorySlots::leftWeapon, offSaber));
}

TEST(EquipmentCompatibility, ranged_kind_change_replaces_the_main_hand) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto saberMainActor = game.newCreature();
    auto mainSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    auto offBlaster = makeItem(game, "g_w_blstrpstl001", 12, 1);
    ASSERT_TRUE(saberMainActor->equip(InventorySlots::rightWeapon, mainSaber));
    auto blasterDecision = evaluateEquipmentCandidate(
        *saberMainActor, InventorySlots::leftWeapon, offBlaster.get());
    ASSERT_TRUE(blasterDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Replace, blasterDecision.action);
    ASSERT_EQ(InventorySlots::rightWeapon, blasterDecision.actualSlot);

    auto blasterMainActor = game.newCreature();
    auto mainBlaster = makeItem(game, "g_w_blstrpstl001", 12, 1);
    auto offSaber = makeItem(game, "g_w_lghtsbr01", 8, 1);
    ASSERT_TRUE(blasterMainActor->equip(InventorySlots::rightWeapon, mainBlaster));
    auto saberDecision = evaluateEquipmentCandidate(
        *blasterMainActor, InventorySlots::leftWeapon, offSaber.get());
    ASSERT_TRUE(saberDecision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Replace, saberDecision.action);
    ASSERT_EQ(InventorySlots::rightWeapon, saberDecision.actualSlot);
}

TEST(EquipmentStack, equips_a_restored_stun_baton_stack_on_an_empty_party_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));

    auto sharedInventory = game.newCreature();
    auto bastila = game.newCreature();
    auto batonStack = makeItem(game, "ptar_shockstick", 1, 3);
    ASSERT_TRUE(batonStack->blueprintResRef().empty());
    sharedInventory->addItem(batonStack);

    auto decision = evaluateEquipmentCandidate(
        *bastila, InventorySlots::rightWeapon, batonStack.get());
    ASSERT_TRUE(decision.valid);
    ASSERT_EQ(EquipmentCandidateAction::Equip, decision.action);
    ASSERT_FALSE(bastila->getEquippedItem(InventorySlots::leftWeapon));

    auto candidate = takeEquipmentCandidate(game, *sharedInventory, batonStack);
    ASSERT_TRUE(candidate);
    EXPECT_EQ(1, candidate->baseItemType());
    EXPECT_EQ(2, batonStack->stackSize());
    ASSERT_TRUE(bastila->equip(InventorySlots::rightWeapon, candidate));
    EXPECT_EQ(candidate, bastila->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_FALSE(bastila->getEquippedItem(InventorySlots::leftWeapon));
    EXPECT_EQ(bastila->id(), candidate->owner());
    EXPECT_EQ(sharedInventory->id(), batonStack->owner());
}

TEST(Creature, should_reflect_its_areas_default_where_its_appearance_asks_for_the_default) {
    ReflectionHarness harness("DEFAULT");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea("CM_UnwSand"));

    EXPECT_EQ("cm_unwsand", ReflectionHarness::bodyReflection(*harness.newCreature()));
}

TEST(Creature, should_keep_its_textures_own_reflection_where_its_appearance_asks_for_the_default_of_an_area_without_one) {
    ReflectionHarness harness("DEFAULT");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea(""));

    EXPECT_EQ("cm_own", ReflectionHarness::bodyReflection(*harness.newCreature()));
}

TEST(Creature, should_keep_its_textures_own_reflection_and_take_none_from_its_area_where_its_appearance_leaves_the_envmap_blank) {
    ReflectionHarness harness("");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea("CM_UnwSand"));

    EXPECT_EQ("cm_own", ReflectionHarness::bodyReflection(*harness.newCreature()));
}

TEST(Creature, should_reflect_the_texture_its_appearance_names_whatever_its_areas_default) {
    ReflectionHarness harness("CM_BareMetal");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea("CM_UnwSand"));

    EXPECT_EQ("cm_baremetal", ReflectionHarness::bodyReflection(*harness.newCreature()));
}

TEST(Creature, should_keep_its_textures_own_reflection_where_its_appearance_names_a_missing_one) {
    ReflectionHarness harness("CM_Missing");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea("CM_UnwSand"));

    EXPECT_EQ("cm_own", ReflectionHarness::bodyReflection(*harness.newCreature()));
}

TEST(Creature, should_blend_its_body_by_alpha_only_where_its_appearance_asks_for_no_reflection) {
    const auto blendsCloth = [](const std::string &envmap) {
        ReflectionHarness harness(envmap);
        TestGameModule::setActiveModuleArea(*harness.game, harness.newArea(""));
        auto creature = harness.newCreature();
        auto body = std::static_pointer_cast<scene::ModelSceneNode>(creature->sceneNode());
        return static_cast<scene::MeshSceneNode *>(body->findPart("mesh1"))->isTransparent();
    };

    EXPECT_TRUE(blendsCloth(""));
    EXPECT_FALSE(blendsCloth("CM_BareMetal"));
    EXPECT_FALSE(blendsCloth("DEFAULT")) << "with no reflection to give";
    EXPECT_FALSE(blendsCloth("CM_Missing"));
}

TEST(Creature, should_reflect_the_default_of_the_area_placing_it_while_that_area_loads) {
    // given a module whose area has another default, and an area to load
    // that places a creature
    ReflectionHarness harness("DEFAULT");
    // An area's load opens its map.
    harness.game->initLocalServices();
    auto moduleArea = harness.newArea("CM_Other");
    TestGameModule::setActiveModuleArea(*harness.game, moduleArea);
    auto are = Gff::Builder().field(Gff::Field::newResRef("DefaultEnvMap", "CM_UnwSand")).build();
    auto placed = Gff::Builder().field(Gff::Field::newResRef("TemplateResRef", "commoner")).build();
    auto git = Gff::Builder().field(Gff::Field::newList("Creature List", {placed})).build();
    EXPECT_CALL(harness.engine.resourceModule().gffs(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(harness.engine.resourceModule().gffs(), get("commoner", ResType::Utc))
        .WillRepeatedly(Return(Gff::Builder().field(Gff::Field::newWord("Appearance_Type", 0)).build()));
    EXPECT_CALL(harness.engine.resourceModule().layouts(), get(_))
        .WillRepeatedly(Return(std::make_shared<Layout>()));

    // when
    auto area = harness.game->newArea();
    area->load("loading", *are, *git, SerializedIdentityContext::templateResource());

    // then
    const auto creatures = area->getObjectsByType(ObjectType::Creature);
    ASSERT_EQ(1u, creatures.size());
    EXPECT_EQ("cm_unwsand", ReflectionHarness::bodyReflection(static_cast<Creature &>(*creatures.front())));
    EXPECT_EQ(moduleArea.get(), harness.game->buildingArea()) << "the module's area once the load is over";
}

TEST(Creature, should_give_its_head_the_reflection_its_appearance_gives_its_body) {
    ReflectionHarness harness("DEFAULT", "B");
    TestGameModule::setActiveModuleArea(*harness.game, harness.newArea("CM_UnwSand"));
    auto creature = harness.newCreature();

    EXPECT_EQ("cm_unwsand", ReflectionHarness::bodyReflection(*creature));
    EXPECT_EQ("cm_unwsand", ReflectionHarness::headReflection(*creature));
}

namespace {

// A creature whose appearance tilts with the ground, on a ramp that climbs
// along x. A living creature follows a slope this steep.
struct RampHarness {
    static constexpr float kSlopeDegrees = 30.0f;

    ReflectionHarness harness {""};
    glm::vec3 normal {0.0f};
    std::shared_ptr<Creature> creature;

    RampHarness() {
        EXPECT_CALL(harness.engine.resourceModule().twoDas(), get("appearance"))
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
                TwoDA::Builder()
                    .columns({"modeltype", "race", "modela", "groundtilt"})
                    .row({"F", "body", "body", "1"})
                    .build())));
        const float rise = std::tan(glm::radians(kSlopeDegrees));
        normal = glm::normalize(glm::vec3(-rise, 0.0f, 1.0f));
        auto ramp = std::make_shared<graphics::Walkmesh>();
        graphics::addRamp(*ramp, {-10.0f, -10.0f}, {10.0f, 10.0f}, -10.0f * rise, 10.0f * rise, /*material=*/0);
        auto &services = harness.engine.services();
        auto &graph = *harness.graph;
        graph.setWalkcheckSurfaces({0});
        graph.setWalkableSurfaces({0});
        graph.setRoomWalkmeshes({std::make_shared<scene::WalkmeshSceneNode>(
            ramp, graph, services.graphics, services.audio, services.resource)});

        auto area = harness.newArea("");
        TestGameModule::setActiveModuleArea(*harness.game, area);
        creature = harness.newCreature();
        area->add(creature);
    }

    void passFrame(float dt) { harness.passFrame(*creature, dt); }

    /** How many degrees to the left of north the model faces. */
    float modelTurn() const { return scene::degreesFaced(creature->transform()); }

    glm::vec3 modelUp() const { return glm::vec3(creature->sceneNode()->absoluteTransform()[2]); }
};

} // namespace

// The model tilts, and comes back so from a cutscene that places it at the
// origin. The creature itself stays upright.
TEST(Creature, tilts_its_model_to_its_ground) {
    RampHarness ramp;
    auto &creature = *ramp.creature;
    // Long enough for the model to come to the slope.
    for (int i = 0; i < 10; ++i) {
        TestGameModule::advanceWorldTime(*ramp.harness.game, 0.1f);
        creature.update(0.1f);
    }
    EXPECT_NEAR(0.0f, glm::distance(ramp.normal, ramp.modelUp()), 1e-5f);
    EXPECT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(creature.transform()[2]));

    creature.setPlacedAtOrigin(true);
    ASSERT_EQ(glm::vec3(0.0f, 0.0f, 1.0f), ramp.modelUp());
    creature.setPlacedAtOrigin(false);
    EXPECT_NEAR(0.0f, glm::distance(ramp.normal, ramp.modelUp()), 1e-5f);
}

// A creature that takes on an enemy faces it at once, and its model comes round
// at 900 degrees a second, however often it is told to.
TEST(Creature, turns_its_model_to_an_enemy_in_combat_at_a_set_speed) {
    RampHarness ramp;
    auto &game = *ramp.harness.game;
    auto &creature = *ramp.creature;
    const auto enemy = game.newCreature();
    // The neutral don't fight, and one with nothing to do forgets its enemy.
    creature.setFaction(Faction::Friendly1);
    enemy->setFaction(Faction::Hostile1);
    creature.addAction(game.newAction<WaitAction>(10.0f));
    creature.setFacing(0.0f);
    creature.setCombatState(true);
    creature.setAttemptedAttackTarget(enemy->id());
    creature.update(0.0f);

    creature.turnTo(glm::half_pi<float>());
    creature.turnTo(glm::half_pi<float>());

    EXPECT_NEAR(glm::half_pi<float>(), creature.getFacing(), 1e-4f);
    EXPECT_NEAR(0.0f, ramp.modelTurn(), 0.01f);
    ramp.passFrame(0.05f);
    EXPECT_NEAR(45.0f, ramp.modelTurn(), 1.0f);
    ramp.passFrame(0.1f);
    EXPECT_NEAR(90.0f, ramp.modelTurn(), 0.01f);
}

// A turn takes a moment to get going, and ends where it is to without going past.
TEST(Creature, gathers_speed_as_it_turns_and_settles) {
    RampHarness ramp;
    auto &creature = *ramp.creature;
    creature.setFacing(0.0f);
    creature.update(0.0f);
    const auto turnOn = [&ramp]() {
        ramp.passFrame(0.02f);
        return ramp.modelTurn();
    };

    creature.setDesiredFacing(glm::half_pi<float>());
    float turned = turnOn();
    const float first = turned;
    float fastest = 0.0f;
    for (int i = 0; i < 100; ++i) {
        const float next = turnOn();
        EXPECT_GE(next, turned - 0.01f);
        EXPECT_LE(next, 90.01f);
        fastest = std::max(fastest, next - turned);
        turned = next;
    }

    EXPECT_GT(first, 0.0f);
    EXPECT_LT(first, 0.25f * fastest);
    EXPECT_NEAR(90.0f, turned, 0.01f);
}

// The leader is told to turn only once, as by a script, and turns all the way.
TEST(Creature, turns_all_the_way_as_the_leader_when_told_once) {
    RampHarness ramp;
    auto &game = *ramp.harness.game;
    auto &creature = *ramp.creature;
    // A leader without hit points, as one without a level is, is down and doesn't turn.
    VitalityTestClass soldier(10);
    creature.attributes().addClassLevels(soldier.clazz.get(), 1);
    creature.setMaxHitPoints(10);
    creature.setCurrentHitPoints(10);
    game.party().addMember(kNpcPlayer, ramp.creature);
    ASSERT_EQ(ramp.creature, game.party().getLeader());
    creature.setFacing(0.0f);
    creature.update(0.0f);

    creature.turnTo(glm::half_pi<float>());
    for (int i = 0; i < 100; ++i) {
        ramp.passFrame(0.02f);
    }

    EXPECT_NEAR(90.0f, ramp.modelTurn(), 0.01f);
}

// One who keeps facing something that goes round him turns as evenly as it goes.
TEST(Creature, turns_evenly_after_what_goes_round) {
    static constexpr float kStep = 0.5f; // degrees
    RampHarness ramp;
    auto &creature = *ramp.creature;
    creature.setFacing(0.0f);
    creature.update(0.0f);
    float turned = 0.0f;
    for (int i = 1; i <= 100; ++i) {
        creature.setDesiredFacing(glm::radians(i * kStep));
        ramp.passFrame(0.016f);
        const float next = ramp.modelTurn();
        if (i > 50) {
            EXPECT_NEAR(kStep, next - turned, 0.05f * kStep);
        }
        turned = next;
    }
}

namespace {

// A model that stands in its pause and can fall and lie, with a node of the
// given name on its root.
std::shared_ptr<graphics::Model> makeStandingModel(std::string name, const std::string &node) {
    std::vector<std::shared_ptr<graphics::Animation>> clips;
    for (const char *clip : {"pause1", "fall", "prone"}) {
        clips.push_back(graphics::newClip(clip, 1.0f, 0.0f, "root", graphics::makeNode(0, "root", false, nullptr), {}));
    }
    return scene::makeHookedModel(std::move(name), {{node, glm::vec3(0.0f)}}, std::move(clips));
}

// A creature that stands and faces north, and turns its head to what it looks at.
// The head of a character (model type B) is a model of its own.
struct StandingHarness {
    ReflectionHarness harness {""};
    std::shared_ptr<Creature> creature;

    explicit StandingHarness(const std::string &modelType = "F") {
        const bool character = modelType == "B";
        EXPECT_CALL(harness.engine.resourceModule().models(), get("body"))
            .WillRepeatedly(Return(makeStandingModel("body", character ? Creature::kHeadHookNode : "hturn_g")));
        EXPECT_CALL(harness.engine.resourceModule().models(), get("head"))
            .WillRepeatedly(Return(makeStandingModel("head", "hturn_g")));
        EXPECT_CALL(harness.engine.resourceModule().twoDas(), get("appearance"))
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
                TwoDA::Builder()
                    .columns({"modeltype", "race", "modela", "normalhead", "headtrack", "head_arc_h", "head_arc_v"})
                    .row({modelType, "body", "body", "0", "1", "60", "30"})
                    .build())));
        auto area = harness.newArea("");
        TestGameModule::setActiveModuleArea(*harness.game, area);
        creature = harness.newCreature();
        area->add(creature);
        creature->setFacing(0.0f);
        goOn(0.1f);
    }

    scene::ModelSceneNode &body() { return *std::static_pointer_cast<scene::ModelSceneNode>(creature->sceneNode()); }
    /** The head of a character. */
    scene::ModelSceneNode &head() { return *body().getAttachment(Creature::kHeadHookNode); }

    void goOn(float seconds) {
        static constexpr float kFrame = 0.02f;
        for (int frames = static_cast<int>(std::lround(seconds / kFrame)); frames > 0; --frames) {
            harness.passFrame(*creature, kFrame);
            body().update(kFrame);
        }
    }

    // How many degrees to the left of north a node of the body faces.
    float facingOf(const std::string &node) { return scene::degreesFaced(body().findHook(node).transform()); }
};

} // namespace

// The head goes ahead of the body, and is let go once that is there.
TEST(Creature, looks_where_it_turns_to_before_it_is_there) {
    StandingHarness standing;

    standing.creature->turnTo(glm::half_pi<float>());
    standing.goOn(0.2f);

    EXPECT_GT(standing.facingOf("hturn_g"), standing.facingOf("root") + 20.0f);
    EXPECT_TRUE(standing.body().isLookingAt());
    standing.goOn(2.0f);
    EXPECT_FALSE(standing.body().isLookingAt());
    EXPECT_NEAR(90.0f, standing.facingOf("root"), 0.1f);
    EXPECT_NEAR(90.0f, standing.facingOf("hturn_g"), 0.1f);
}

// A change of clothes on the way gives the creature a new head, which goes ahead
// of the body from there on.
TEST(Creature, looks_where_it_turns_to_with_a_head_it_gets_on_the_way) {
    StandingHarness standing("B");

    standing.creature->turnTo(glm::half_pi<float>());
    standing.goOn(0.06f);
    ASSERT_TRUE(standing.head().isLookingAt());
    standing.creature->changeAppearance(0);
    ASSERT_FALSE(standing.head().isLookingAt());
    standing.goOn(0.14f);

    EXPECT_GT(scene::degreesFaced(standing.head().findHook("hturn_g").transform()), standing.facingOf("root") + 20.0f);
}

// One made after everybody was updated has not picked an animation, but it isn't
// drawn without one.
TEST(Creature, takes_up_its_pose_by_the_end_of_the_frame_it_is_made_in) {
    StandingHarness standing;
    auto &game = *standing.harness.game;
    auto &area = *game.module()->area();
    area.initCameras(glm::vec3(0.0f), 0.0f);
    const auto made = standing.harness.newCreature();
    area.add(made);

    TestGameModule::updateSceneGraph(game, kReferenceFrameTime);

    EXPECT_EQ("pause1", std::static_pointer_cast<scene::ModelSceneNode>(made->sceneNode())->activeAnimationName());
}

// No animation moves on while the game is paused, and one that has not moved
// does not show.
TEST(Creature, takes_up_its_pose_when_it_is_made_while_the_game_is_paused) {
    StandingHarness standing;
    auto &game = *standing.harness.game;
    auto &area = *game.module()->area();
    area.initCameras(glm::vec3(0.0f), 0.0f);
    const auto made = standing.harness.newCreature();
    area.add(made);

    TestGameModule::updateSceneGraph(game, kReferenceFrameTime, /*worldHeld=*/true);

    const auto &channels = std::static_pointer_cast<scene::ModelSceneNode>(made->sceneNode())->animationChannels();
    ASSERT_EQ(1u, channels.size());
    EXPECT_EQ("pause1", channels.front().anim->name());
    EXPECT_TRUE(channels.front().shows());
}

// One whose spawn script has it lie lies there, and doesn't fall over first.
TEST(Creature, is_in_the_pose_its_spawn_script_asks_for_at_once) {
    static constexpr int kProneId = 10139;
    static constexpr int kFallRow = 85;
    StandingHarness standing;
    auto &game = *standing.harness.game;
    auto &area = *game.module()->area();
    area.initCameras(glm::vec3(0.0f), 0.0f);
    ON_CALL(static_cast<MockAnimations &>(standing.harness.engine.services().game.animations), getNameById(kFallRow))
        .WillByDefault(Return("fall"));
    const auto made = standing.harness.newCreature();
    area.add(made);

    made->playAnimation("prone", scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop), AnimationSource {kProneId});
    made->update(0.0f);
    TestGameModule::updateSceneGraph(game, kReferenceFrameTime);

    EXPECT_EQ("prone", std::static_pointer_cast<scene::ModelSceneNode>(made->sceneNode())->activeAnimationName());
}

// One who is given something to look at on the way looks at that, and goes on so
// after the turn.
TEST(Creature, goes_on_looking_at_something_after_a_turn) {
    StandingHarness standing;
    const auto target = standing.harness.newCreature();
    target->setPosition(glm::vec3(-5.0f, 5.0f, 0.0f));

    standing.creature->turnTo(glm::half_pi<float>());
    standing.goOn(0.1f);
    ASSERT_TRUE(standing.creature->lookAt(target, 20.0f));
    standing.goOn(3.0f);

    EXPECT_TRUE(standing.body().isLookingAt());
    EXPECT_NEAR(90.0f, standing.facingOf("root"), 0.1f);
    EXPECT_NEAR(45.0f, standing.facingOf("hturn_g"), 1.0f);
}

TEST(Creature, moved_in_a_cutscene_that_holds_it_at_the_origin_stands_there_once_that_ends) {
    ReflectionHarness harness("");
    auto creature = harness.newCreature();
    creature->setPosition(glm::vec3(1.0f, 2.0f, 3.0f));
    ASSERT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), creature->sceneNode()->origin());

    creature->setPlacedAtOrigin(true);
    creature->setPosition(glm::vec3(4.0f, 5.0f, 6.0f));
    EXPECT_EQ(glm::vec3(0.0f), creature->sceneNode()->origin());
    creature->setPlacedAtOrigin(false);

    EXPECT_EQ(glm::vec3(4.0f, 5.0f, 6.0f), creature->sceneNode()->origin());
}

// A TSL head wears the alternate texture its row names wherever none of its
// good/evil textures applies. A good/evil texture that doesn't exist leaves a
// head already shown as it is, and a new one in its alternate texture.
TEST(Creature, should_show_a_tsl_heads_alternate_texture_where_no_good_evil_texture_applies) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    // Creatures update in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    EXPECT_CALL(engine.sceneModule().graphs(), get(_)).WillRepeatedly(ReturnRef(graph));
    EXPECT_CALL(engine.resourceModule().twoDas(), get(_)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"modeltype", "modela", "normalhead"})
                .row({"B", "body", "0"})
                .build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("heads"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"head", "alttexture", "headtexvvve", "headtexvve", "headtexve", "headtexe"})
                .row({"head", "Alternate", "dark", "", "absent", "darker"})
                .row({"head", "", "dark", "", "", ""})
                .build())));
    EXPECT_CALL(engine.resourceModule().models(), get("body"))
        .WillRepeatedly(Return(makeTexturedModel("body", Creature::kHeadHookNode, {})));
    EXPECT_CALL(engine.resourceModule().models(), get("head"))
        .WillRepeatedly(Return(makeTexturedModel("head", "gogglehook", {"skin", "teeth"})));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _))
        .WillRepeatedly(Invoke([](const std::string &name, graphics::TextureUsage) {
            return name == "absent" ? nullptr : std::make_shared<graphics::Texture>(name, graphics::TextureType::TwoDim, graphics::Texture::Properties());
        }));

    auto creature = game.newCreature();
    creature->setAppearance(0);
    creature->setGoodEvil(50);
    creature->loadAppearance();
    const auto head = [&creature]() {
        auto body = std::static_pointer_cast<scene::ModelSceneNode>(creature->sceneNode());
        return body->getAttachment(Creature::kHeadHookNode);
    };
    const auto turnTo = [&creature](int goodEvil) {
        creature->setGoodEvil(goodEvil);
        creature->update(0.0f);
    };
    const std::vector<std::string> own {"skin", "teeth"};
    const std::vector<std::string> alternate {"alternate", "alternate"};
    const std::vector<std::string> dark {"dark", "dark"};
    ASSERT_TRUE(head());

    EXPECT_EQ(alternate, drawnTextures(*head(), 2)) << "new, neutral";
    const auto *shown = head();
    turnTo(10);
    EXPECT_EQ(dark, drawnTextures(*head(), 2)) << "in a band with a texture";
    turnTo(20);
    EXPECT_EQ(alternate, drawnTextures(*head(), 2)) << "in a band without one";
    turnTo(10);
    turnTo(30);
    EXPECT_EQ(dark, drawnTextures(*head(), 2)) << "moved to a band whose texture doesn't exist";
    EXPECT_EQ(shown, head()) << "the same head throughout";
    creature->changeAppearance(0);
    EXPECT_EQ(alternate, drawnTextures(*head(), 2)) << "new, in a band whose texture doesn't exist";

    creature->duplicateHead(1);
    EXPECT_EQ(own, drawnTextures(*head(), 2)) << "a head without an alternate texture";
    turnTo(10);
    EXPECT_EQ(dark, drawnTextures(*head(), 2));
    turnTo(50);
    EXPECT_EQ(own, drawnTextures(*head(), 2)) << "back to the model's own";
}

TEST(Creature, should_activate_and_deactivate_lightsabers_in_both_hands_with_combat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Creatures update in the active module.
    TestGameModule::setActiveModuleArea(game, game.newArea());

    auto bodyRoot = std::make_shared<graphics::ModelNode>(
        0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    bodyRoot->addChild(std::make_shared<graphics::ModelNode>(
        1, "rhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRoot.get()));
    bodyRoot->addChild(std::make_shared<graphics::ModelNode>(
        2, "lhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, bodyRoot.get()));
    auto body = std::make_shared<graphics::Model>(
        "body",
        graphics::MdlClassification::character,
        bodyRoot,
        std::vector<std::shared_ptr<graphics::Animation>> {makeAnimation("pause1")},
        "",
        1.0f);

    auto saberAnimations = std::vector<std::shared_ptr<graphics::Animation>> {
        makeAnimation("off"),
        makeAnimation("powerup"),
        makeAnimation("powered"),
        makeAnimation("powerdown")};
    auto rightSaber = makeModel("right_saber", saberAnimations, graphics::MdlClassification::lightsaber);
    auto leftSaber = makeModel("left_saber", saberAnimations, graphics::MdlClassification::lightsaber);

    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto bodyNode = graph.newModel(body, scene::ModelUsage::Creature);
    auto rightSaberNode = graph.newModel(rightSaber, scene::ModelUsage::Equipment);
    auto leftSaberNode = graph.newModel(leftSaber, scene::ModelUsage::Equipment);
    bodyNode->attach("rhand", rightSaberNode);
    bodyNode->attach("lhand", leftSaberNode);
    ASSERT_EQ(bodyNode->getAttachment("rhand"), rightSaberNode.get());
    ASSERT_EQ(bodyNode->getAttachment("lhand"), leftSaberNode.get());

    rightSaberNode->playAnimation("off");
    leftSaberNode->playAnimation("off");

    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(bodyNode);

    // Out of combat and of a conversation, one put in a hand waits for the
    // combat hold its equip raises.
    creature.lightItemPutInHand(InventorySlots::rightWeapon, true);
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "off");

    // During a conversation it lights as it is put there, and stays lit.
    game.setDialogUnderWay(true);
    creature.lightItemPutInHand(InventorySlots::rightWeapon, true);
    creature.update(8.1f);
    game.setDialogUnderWay(false);
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerup");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "off");

    creature.setCombatState(true);

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerup");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerup");

    creature.update(8.1f);
    creature.update(0.0f);

    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerdown");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerdown");

    creature.setCombatState(true);
    creature.setCombatState(false);

    EXPECT_FALSE(creature.isInCombat());
    EXPECT_EQ(rightSaberNode->activeAnimationName(), "powerdown");
    EXPECT_EQ(leftSaberNode->activeAnimationName(), "powerdown");
}

TEST(Conversation, should_show_script_only_auto_routing_entry_and_advance_at_the_next_update) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);
    RoutingConversation conversation(game, engine.services());

    conversation.start(makeRoutingDialog(), nullptr);
    conversation.update(0.0f);

    // The entry's message, the taken reply's own empty text, then the next entry's.
    ASSERT_EQ(conversation.messages.size(), 3);
    EXPECT_EQ(conversation.messages[0], "");
    EXPECT_EQ(conversation.messages[1], "");
    EXPECT_EQ(conversation.messages[2], "visible");
    EXPECT_EQ(conversation.presentedEntryCount, 2);
}

TEST(Conversation, should_present_auto_routing_entry_with_authored_presentation_data) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestGameModule::letConversationsSpeak(game);

    std::vector<std::function<void(Dialog::EntryReply &)>> addPresentation {
        [](auto &entry) { entry.text = "text"; },
        [](auto &entry) { entry.sound = "sound"; },
        [](auto &entry) { entry.voResRef = "voice"; },
        [](auto &entry) { entry.cameraAnimation = 1200; },
        [](auto &entry) { entry.cameraId = 1; },
        [](auto &entry) { entry.cameraAngle = 1; },
        [](auto &entry) { entry.animations.push_back({"participant", 1200}); },
        [](auto &entry) { entry.delay = 0; },
    };

    for (auto &mutate : addPresentation) {
        auto dialog = makeRoutingDialog();
        mutate(dialog->entries[0]);
        RoutingConversation conversation(game, engine.services());

        conversation.start(dialog, nullptr);

        EXPECT_EQ(conversation.presentedEntryCount, 1);
        ASSERT_EQ(conversation.messages.size(), 1);
    }
}

TEST(Creature, should_return_a_finished_external_animation_to_the_pause) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto modelRoot = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    auto idle = makeAnimation("cpause1");
    auto first = makeAnimation("first");
    auto second = makeAnimation("second");
    std::vector<std::shared_ptr<graphics::Animation>> animations {idle, first, second};
    auto model = std::make_shared<graphics::Model>("creature", 0, modelRoot, std::move(animations), "", 1.0f);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);
    creature.resumeStateDrivenAnimation();

    scene::AnimationProperties properties;
    properties.flags = scene::AnimationFlags::propagate;
    properties.scale = 1.0f;

    // The clip blends in over its transition time, here none, so it shows in
    // full at once.
    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    modelNode->update(0.4f);
    ASSERT_FALSE(modelNode->animationChannels().empty());
    EXPECT_EQ(modelNode->activeAnimationName(), "first");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().weight, 1.0f);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.4f);

    // Playing the one-shot again makes the pause the loop and restarts the
    // clip.
    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    modelNode->update(0.7f);
    creature.update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "first");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    ASSERT_FALSE(modelNode->animationChannels().empty());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().weight, 1.0f);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.7f);

    const scene::NamedNode rootSceneNode(*modelNode, "root_node");
    ASSERT_TRUE(rootSceneNode);
    EXPECT_NEAR(rootSceneNode.localTransform()[3].x, 0.7f, 1e-5);

    // A finished one-shot returns to the pause.
    modelNode->update(0.5f);
    creature.update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_NEAR(rootSceneNode.localTransform()[3].x, 1.0f, 1e-5);

    ASSERT_TRUE(creature.playExternalAnimation(first, properties));
    EXPECT_EQ(modelNode->activeAnimationName(), "first");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    ASSERT_TRUE(creature.playExternalAnimation(second, properties));
    EXPECT_EQ(modelNode->activeAnimationName(), "second");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_FALSE(modelNode->isAnimationFinished());

    creature.update(0.0f);
    modelNode->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "second");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    creature.resumeStateDrivenAnimation();
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
}

TEST(Creature, should_publish_external_animation_before_pending_state_refresh) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto modelRoot = std::make_shared<graphics::ModelNode>(
        0,
        "root_node",
        glm::vec3(0.0f),
        glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
        true,
        nullptr);
    auto idle = makeAnimation("cpause1");
    auto cut = makeAnimation("cut003w");
    auto model = std::make_shared<graphics::Model>(
        "creature", 0, modelRoot,
        std::vector<std::shared_ptr<graphics::Animation>> {idle}, "", 1.0f);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(model, scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(modelNode);

    // New/reconstructed models still owe their ordinary state refresh here.
    // The real Game 5 path assigns the external stunt clip before that refresh
    // receives a creature update on current upstream.
    scene::AnimationProperties properties;
    properties.flags = scene::AnimationFlags::propagate;
    properties.scale = 1.0f;
    ASSERT_TRUE(creature.playExternalAnimation(cut, properties));

    creature.update(0.0f);
    modelNode->update(0.25f);

    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_EQ(modelNode->activeAnimationName(), "cut003w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.25f);
}

TEST(DialogGUI, should_prepare_the_real_player_from_a_stunt_model_without_creating_a_duplicate) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto originalSceneNode = player->sceneNode();
    auto stuntModel = makeModel("player_stunt", {});
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    dialog->cameraModel.clear();
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());

    MixedStuntTestAccess::loadParticipants(gui, dialog);

    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);
    EXPECT_EQ(MixedStuntTestAccess::participantCreature(gui, "PLAYER"), player);
    EXPECT_EQ(MixedStuntTestAccess::participantModel(gui, "PLAYER"), stuntModel);
    EXPECT_EQ(player->sceneNode(), originalSceneNode);
    EXPECT_FALSE(player->isStuntMode());
}

TEST(DialogGUI, should_place_a_stunt_clip_by_its_id_and_put_the_participant_back_after_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto idle = makeAnimation("cpause1");
    auto first = makeAnimation("cut001w");
    auto second = makeAnimation("cut002w");
    auto stuntModel = makeModel("player_stunt", {idle, first, second});
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    auto modelNode = graph.newModel(stuntModel, scene::ModelUsage::Creature);
    auto player = game.newObject<TestCreature>(
        "player", game, engine.services());
    player->setSceneNode(modelNode);
    player->setPosition(glm::vec3(1.0f, 2.0f, 3.0f));
    player->setFacing(0.75f);
    modelNode->setCullingEnabled(false);
    player->resumeStateDrivenAnimation();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_TRUE(player->isStuntMode());
    EXPECT_TRUE(modelNode->isEnabled());
    EXPECT_FALSE(modelNode->isCulled());
    EXPECT_FALSE(modelNode->isCullingEnabled());
    EXPECT_NEAR(modelNode->localTransform()[3].x, 0.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].y, 0.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].z, 0.0f, 1e-5);

    modelNode->update(0.4f);
    ASSERT_EQ(modelNode->animationChannels().size(), 1);
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.4f);

    // A one-shot cut clip played again restarts over the pause.
    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    modelNode->update(0.7f);
    player->update(0.0f);
    EXPECT_TRUE(player->isStuntMode());
    EXPECT_TRUE(modelNode->isEnabled());
    EXPECT_FALSE(modelNode->isCulled());
    EXPECT_FALSE(modelNode->isCullingEnabled());
    EXPECT_EQ(modelNode->activeAnimationName(), "cut001w");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.7f);

    const scene::NamedNode rootSceneNode(*modelNode, "root_node");
    ASSERT_TRUE(rootSceneNode);
    EXPECT_NEAR(rootSceneNode.localTransform()[3].x, 0.7f, 1e-5);

    // A finished one-shot returns to the pause.
    modelNode->update(0.5f);
    player->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_NEAR(rootSceneNode.localTransform()[3].x, 1.0f, 1e-5);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut001w");
    EXPECT_FALSE(modelNode->isAnimationFinished());
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut002w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);
    EXPECT_FALSE(modelNode->isAnimationFinished());

    modelNode->update(0.25f);
    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_EQ(modelNode->activeAnimationName(), "cut002w");
    EXPECT_FLOAT_EQ(modelNode->animationChannels().front().time, 0.0f);

    // The pause it returns to puts the participant back where it stands.
    modelNode->update(1.2f);
    player->update(0.0f);
    EXPECT_EQ(modelNode->activeAnimationName(), "cpause1");
    EXPECT_FALSE(player->isStuntMode());
    EXPECT_EQ(player->position(), glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_FLOAT_EQ(player->getFacing(), 0.75f);
    EXPECT_NEAR(modelNode->localTransform()[3].x, 1.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].y, 2.0f, 1e-5);
    EXPECT_NEAR(modelNode->localTransform()[3].z, 3.0f, 1e-5);

    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    MixedStuntTestAccess::finish(gui);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);
}

TEST(DialogGUI, should_leave_no_partial_mixed_stunt_state_when_inputs_are_missing) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto dialog = std::make_shared<Dialog>();
    dialog->stunts.push_back({"PLAYER", "missing_stunt"});
    DialogGUI gui(game, engine.services());

    MixedStuntTestAccess::loadParticipants(gui, dialog);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    EXPECT_CALL(engine.resourceModule().models(), get("missing_stunt"))
        .WillOnce(Return(nullptr));
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    EXPECT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    auto sourceModel = makeModel("player_stunt", {makeAnimation("cut001w")});
    dialog->stunts.front().stuntModel = "player_stunt";
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(sourceModel));
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    EXPECT_FALSE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1201));
    EXPECT_FALSE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    EXPECT_FALSE(player->isStuntMode());
}

// Owns the graphics options the scene graph keeps a reference to.
struct DialogAnimScene {
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph;

    explicit DialogAnimScene(TestEngine &engine) :
        graph(
            "test",
            engine.sceneModule().renderPipelineFactory(),
            graphicsOptions,
            engine.services().graphics,
            engine.services().audio,
            engine.services().resource) {
    }

    std::shared_ptr<TestCreature> newCreature(
        Game &game,
        TestEngine &engine,
        uint32_t id,
        std::string tag,
        const std::shared_ptr<graphics::Model> &model) {
        (void)id;
        auto creature = game.newObject<TestCreature>(
            std::move(tag), game, engine.services());
        creature->setSceneNode(graph.newModel(model, scene::ModelUsage::Creature));
        return creature;
    }
};

std::shared_ptr<scene::ModelSceneNode> modelNodeOf(const std::shared_ptr<Creature> &creature) {
    return std::static_pointer_cast<scene::ModelSceneNode>(creature->sceneNode());
}

/** Shows a conversation on the game's screen while the guard lives. */
struct ShownConversation {
    Game &game;

    ShownConversation(Game &game, Conversation &conversation) :
        game(game) {
        TestGameModule::setConversation(game, &conversation);
        TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::Conversation));
    }

    ~ShownConversation() {
        TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::InGame));
        TestGameModule::setConversation(game, nullptr);
    }
};

// Appearance 1 gives a creature model "body_b", the replacement given here.
void serveBodySwap(TestEngine &engine, const std::shared_ptr<graphics::Model> &replacement) {
    TwoDA::Builder appearances;
    appearances.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"});
    appearances.row({"S", "1", "1", "-1", "", "body_a", ""});
    appearances.row({"S", "1", "1", "-1", "", "body_b", ""});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(appearances.build())));
    EXPECT_CALL(engine.resourceModule().models(), get("body_b"))
        .WillRepeatedly(Return(replacement));
}

void expectBodySwap(TestEngine &engine, const std::shared_ptr<graphics::Model> &replacement) {
    testSceneGraph(engine);
    serveBodySwap(engine, replacement);
}

// The dialoganimations.2da rows as the animations owner gives them: 227 rows,
// none a dialog animation.
std::function<std::optional<std::reference_wrapper<const DialogAnimation>>(int)> makeDialogAnimations() {
    auto rows = std::make_shared<std::vector<DialogAnimation>>(227);
    (*rows)[30].looping = true;
    return [rows](int row) -> std::optional<std::reference_wrapper<const DialogAnimation>> {
        if (row < 0 || row >= static_cast<int>(rows->size())) {
            return std::nullopt;
        }
        return (*rows)[row];
    };
}

TEST(DialogGUI, should_decode_participant_animation_ordinals_by_cut_band) {
    struct Expectation {
        int ordinal;
        const char *name;
        bool looping;
    };
    const Expectation expectations[] {
        {1000, "cut001", false},
        {1011, "cut012", false},
        {1013, "cut014", false},
        // Bands are 128 wide: an ordinal in a played range that names no clip
        // decodes with an empty name (the pause).
        {1199, "", false},
        {1200, "cut001w", false},
        {1201, "cut002w", false},
        {1400, "cut001l", true},
        {1409, "cut010l", true},
        {1412, "cut013l", true},
        {1599, "", true},
        {1600, "cut001wl", true},
        {1601, "cut002wl", true}};

    for (auto &expected : expectations) {
        auto cut = MixedStuntTestAccess::decodeCut(expected.ordinal);
        ASSERT_TRUE(cut.has_value()) << "ordinal " << expected.ordinal;
        EXPECT_EQ(cut->name, expected.name) << "ordinal " << expected.ordinal;
        EXPECT_EQ(cut->looping, expected.looping) << "ordinal " << expected.ordinal;
    }

    // Ordinals outside the known cut bands keep their own meaning and must not
    // be reinterpreted as clip names.
    for (int ordinal : {0, 35, 40, 70, 999, 1399, 1799, 1800, 2000, 9999, 10000, 10038, 10511}) {
        EXPECT_FALSE(MixedStuntTestAccess::decodeCut(ordinal).has_value()) << "ordinal " << ordinal;
    }
}

TEST(DialogGUI, should_preserve_cut_band_precedence_for_k1_direct_rows) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogGUI gui(game, engine.services());
    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1000});

    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), findDialogAnimation(_)).Times(0);

    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);
}

TEST(DialogGUI, should_animate_the_real_player_when_an_animated_cut_authors_no_stunt_participants) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto held = makeAnimation("cut010l");
    auto oneShot = makeAnimation("cut012");
    auto superModel = makeModel("supermodel", {held, oneShot});
    auto bodyModel = makeModel("player_body", {makeAnimation("cpause1")});
    bodyModel->setSuperModel(superModel);
    auto player = scene.newCreature(game, engine, 1, "player", bodyModel);
    // A party member at 0 hit points plays no dialog animation.
    player->setMaxHitPoints(1);
    player->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto node = modelNodeOf(player);

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 0);

    // A held clip resolves through the supermodel and stays on the creature.
    Dialog::EntryReply inTank;
    inTank.animations.push_back({"PLAYER", 1409});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, inTank);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->activeAnimationName(), "cut010l");
    EXPECT_EQ(node->animationChannels().front().anim, held);
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    node->update(0.6f);
    node->update(0.6f);
    EXPECT_FALSE(node->isAnimationFinished());

    // A one-shot clip from the same band group plays once.
    Dialog::EntryReply draining;
    draining.animations.push_back({"PLAYER", 1011});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, draining);

    EXPECT_EQ(node->activeAnimationName(), "cut012");
    EXPECT_EQ(node->animationChannels().front().anim, oneShot);
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    node->update(0.6f);
    node->update(0.6f);
    EXPECT_TRUE(node->isAnimationFinished());
}

TEST(DialogGUI, should_animate_an_ordinary_participant_from_a_cut_band_ordinal) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto prone = makeAnimation("cut013l");
    auto rise = makeAnimation("cut014");
    auto ownerModel = makeModel("owner_body", {prone, rise});
    auto owner = scene.newCreature(game, engine, 2, "owner", ownerModel);
    auto node = modelNodeOf(owner);

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    MixedStuntTestAccess::setOwner(gui, owner);

    Dialog::EntryReply lying;
    lying.animations.push_back({"OWNER", 1412});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, lying);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
    EXPECT_EQ(node->animationChannels().front().anim, prone);
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);

    Dialog::EntryReply standing;
    standing.animations.push_back({"OWNER", 1013});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, standing);
    EXPECT_EQ(node->activeAnimationName(), "cut014");
    EXPECT_EQ(node->animationChannels().front().anim, rise);
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
}

TEST(DialogGUI, should_return_a_finished_cut_clip_to_the_pause_until_the_next_authored_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto idle = makeAnimation("cpause1");
    auto drain = makeAnimation("cut012");
    auto prone = makeAnimation("cut013l");
    auto ownerModel = makeModel("owner_body", {idle, drain, prone}, graphics::MdlClassification::character);
    auto owner = scene.newCreature(game, engine, 7, "owner", ownerModel);
    owner->resumeStateDrivenAnimation();
    auto node = modelNodeOf(owner);
    ASSERT_EQ(node->activeAnimationName(), "cpause1");

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    MixedStuntTestAccess::setOwner(gui, owner);

    // A one-shot cut clip runs to its end.
    Dialog::EntryReply draining;
    draining.animations.push_back({"OWNER", 1011});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, draining);
    EXPECT_EQ(node->activeAnimationName(), "cut012");

    node->update(0.6f);
    owner->update(0.0f);
    node->update(0.6f);
    owner->update(0.0f);

    // Having finished, it returns to the state-driven pause, which blends in.
    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_TRUE(node->animationChannels().front().transition);
    EXPECT_FALSE(node->isAnimationFinished());
    EXPECT_EQ(node->activeAnimationName(), "cpause1");
    EXPECT_EQ(node->animationChannels().front().anim, idle);

    // The authored sequence puts a script-only entry between the two clips. It
    // leaves the pause in place.
    Dialog::EntryReply scriptOnly;
    MixedStuntTestAccess::updateAnimationsForEntry(gui, scriptOnly);
    owner->update(0.0f);
    EXPECT_EQ(node->activeAnimationName(), "cpause1");
    EXPECT_EQ(node->animationChannels().front().anim, idle);

    // The next authored animation replaces it.
    Dialog::EntryReply lying;
    lying.animations.push_back({"OWNER", 1412});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, lying);
    owner->update(0.0f);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);

    // A looping clip is not dropped when it passes its end either.
    node->update(0.6f);
    owner->update(0.0f);
    node->update(0.6f);
    owner->update(0.0f);
    EXPECT_FALSE(node->isAnimationFinished());
    EXPECT_EQ(node->activeAnimationName(), "cut013l");

    // Finishing the dialogue leaves the last list's participants as they are.
    MixedStuntTestAccess::finish(gui);
    EXPECT_EQ(node->activeAnimationName(), "cut013l");
}

TEST(DialogGUI, should_drive_stunt_and_ordinary_participants_from_one_animated_cut_entry) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // Both models carry a clip of the same name, so the assertions below
    // distinguish the model each participant was driven from.
    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("principal_stunt", {stuntClip});
    auto principalModel = makeModel("principal_body", {makeAnimation("cut001w")});
    auto principal = scene.newCreature(game, engine, 3, "owner", principalModel);
    auto extraClip = makeAnimation("cut001w");
    auto extraModel = makeModel("extra_body", {extraClip});
    auto extra = scene.newCreature(game, engine, 4, "player", extraModel);
    // A party member at 0 hit points plays no dialog animation.
    extra->setMaxHitPoints(1);
    extra->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, extra);
    game.party().setPlayer(extra);

    EXPECT_CALL(engine.resourceModule().models(), get("principal_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"OWNER", "principal_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, principal);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1200});
    entry.animations.push_back({"PLAYER", 1200});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    // The stunt-bound principal is driven from the stunt model.
    auto principalNode = modelNodeOf(principal);
    ASSERT_EQ(principalNode->animationChannels().size(), 1);
    EXPECT_EQ(principalNode->animationChannels().front().anim, stuntClip);

    // The ordinary extra is driven from its own model in the same entry.
    auto extraNode = modelNodeOf(extra);
    ASSERT_EQ(extraNode->animationChannels().size(), 1);
    EXPECT_EQ(extraNode->animationChannels().front().anim, extraClip);
}

TEST(DialogGUI, should_keep_driving_fully_stunted_animated_cuts_from_the_stunt_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto first = makeAnimation("cut001w");
    auto second = makeAnimation("cut002w");
    auto stuntModel = makeModel("player_stunt", {first, second});
    auto bodyModel = makeModel("player_body", {makeAnimation("cut001w"), makeAnimation("cpause1")});
    auto player = scene.newCreature(game, engine, 5, "player", bodyModel);
    // A party member at 0 hit points plays no dialog animation.
    player->setMaxHitPoints(1);
    player->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto node = modelNodeOf(player);

    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"PLAYER", 1201});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->activeAnimationName(), "cut002w");
    EXPECT_EQ(node->animationChannels().front().anim, second);
    EXPECT_FALSE(node->animationChannels().front().properties.flags & scene::AnimationFlags::loop);
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::propagate);
}

TEST(DialogGUI, should_not_animate_a_stunt_participant_from_its_own_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // The stunt model is the authored source, and it lacks the requested clip.
    // The creature's own model carries a clip of that name, which must not be
    // substituted for it.
    auto stuntModel = makeModel("owner_stunt", {makeAnimation("cut001w")});
    auto ownModel = makeModel("owner_body", {makeAnimation("cpause1"), makeAnimation("cut002w")},
                              graphics::MdlClassification::character);
    auto owner = scene.newCreature(game, engine, 8, "owner", ownModel);
    owner->resumeStateDrivenAnimation();
    auto node = modelNodeOf(owner);
    ASSERT_EQ(node->activeAnimationName(), "cpause1");

    EXPECT_CALL(engine.resourceModule().models(), get("owner_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"OWNER", "owner_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, owner);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1201});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    EXPECT_EQ(node->activeAnimationName(), "cpause1");
}

TEST(DialogGUI, should_not_resolve_dialoganimations_ordinals_against_a_stunt_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    // Shape of 650DAN/650kreia: a stunt-bound participant that also receives a
    // dialoganimations ordinal.
    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("owner_stunt", {stuntClip});
    auto talk = makeAnimation("tlknorm");
    auto ownerModel = makeModel("owner_body", {talk, makeAnimation("cpause1")});
    auto owner = scene.newCreature(game, engine, 6, "owner", ownerModel);
    auto node = modelNodeOf(owner);

    EXPECT_CALL(engine.resourceModule().models(), get("owner_stunt"))
        .WillOnce(Return(stuntModel));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    // The ordinal is resolved once.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), findDialogAnimation(_))
        .Times(1)
        .WillRepeatedly(makeDialogAnimations());
    // The pause the pose goes over asks about its own ID.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), isDialogAnimation(_))
        .Times(AnyNumber());
    // Only a dialog animation is played.
    EXPECT_CALL(static_cast<MockAnimations &>(engine.services().game.animations), isDialogAnimation(10030))
        .WillRepeatedly(Return(true));
    // The ID names its animations.2da row for the creature's model.
    ON_CALL(static_cast<MockAnimations &>(engine.services().game.animations), getNameById(18))
        .WillByDefault(Return("tlknorm"));
    engine.initCombatTables();

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = false;
    dialog->stunts.push_back({"OWNER", "owner_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, owner);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);

    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 10030});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    // Resolved through dialoganimations.2da on the creature's own model, and
    // the stunt model was never asked for a semantic animation name. The talk
    // loop goes on as a layer.
    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->animationChannels().front().anim, talk);
    EXPECT_TRUE(node->animationChannels().front().properties.flags & scene::AnimationFlags::layer);
    EXPECT_NE(node->animationChannels().front().anim, stuntClip);
    EXPECT_FALSE(owner->isStuntMode());
}

// An equip, a new head or a new appearance rebuilds the creature's model in
// the middle of the shot.
TEST(DialogGUI, should_keep_a_held_stunt_clip_going_across_a_model_swap) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("player_stunt", {stuntClip});
    auto player = scene.newCreature(game, engine, 1, "player", makeModel("body_a", {makeAnimation("cpause1")}));
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto replacement = makeModel("body_b", {makeAnimation("cpause1")});
    expectBodySwap(engine, replacement);
    EXPECT_CALL(engine.resourceModule().models(), get("player_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"PLAYER", "player_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ShownConversation shown(game, gui);
    ASSERT_TRUE(MixedStuntTestAccess::applyAnimation(gui, "PLAYER", 1200));
    auto node = modelNodeOf(player);
    node->update(0.4f);

    player->changeAppearance(1);

    EXPECT_EQ(&node->model(), replacement.get());
    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->animationChannels().front().anim, stuntClip);
    EXPECT_FLOAT_EQ(node->animationChannels().front().time, 0.4f);
    EXPECT_TRUE(player->isStuntMode());
    EXPECT_NEAR(node->localTransform()[3].x, 0.0f, 1e-5);
}

TEST(DialogGUI, should_take_a_held_clip_of_the_creatures_own_chain_from_its_new_chain) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto player = scene.newCreature(game, engine, 1, "player", makeModel("body_a", {makeAnimation("cut001w"), makeAnimation("cpause1")}));
    player->setMaxHitPoints(1);
    player->setCurrentHitPoints(1);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    // The new body's clip is its supermodel's, which the body scales by 2.
    auto newClip = makeAnimation("cut001w");
    auto replacement = std::make_shared<graphics::Model>(
        "body_b",
        graphics::MdlClassification::other,
        std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr),
        std::vector<std::shared_ptr<graphics::Animation>> {},
        "body_b_super",
        2.0f);
    replacement->setSuperModel(makeModel("body_b_super", {newClip}));
    expectBodySwap(engine, replacement);

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ShownConversation shown(game, gui);
    Dialog::EntryReply entry;
    entry.animations.push_back({"PLAYER", 1200});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);
    auto node = modelNodeOf(player);
    ASSERT_TRUE(player->isStuntMode());
    node->update(0.4f);

    player->changeAppearance(1);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->animationChannels().front().anim, newClip);
    EXPECT_EQ(node->animationChannels().front().properties.scale, 2.0f);
    EXPECT_FLOAT_EQ(node->animationChannels().front().time, 0.4f);
    EXPECT_TRUE(player->isStuntMode());
}

// A loop the conversation gives of the creature's own clip is the creature's
// by name: on a body shown since, it is that body's clip of the name, at that
// body's scale. The creature's own change of body poses it anew before it
// can return to the loop, so the body is changed under it here.
TEST(Creature, should_return_to_a_conversation_loop_of_its_own_chain_on_the_body_it_has_by_then) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto oldLoop = makeAnimation("cut001w");
    auto creature = scene.newCreature(game, engine, 1, "npc", makeModel("body_a", {oldLoop, makeAnimation("cpause1")}));
    auto node = modelNodeOf(creature);
    ASSERT_TRUE(creature->playExternalAnimation(oldLoop, scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop)));
    ASSERT_EQ(node->animationChannels().front().anim, oldLoop);

    // The new body's clips are its supermodel's, which the body scales by 2.
    auto newLoop = makeAnimation("cut001w");
    auto bow = makeAnimation("bow");
    auto replacement = std::make_shared<graphics::Model>(
        "body_b",
        graphics::MdlClassification::other,
        std::make_shared<graphics::ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr),
        std::vector<std::shared_ptr<graphics::Animation>> {},
        "body_b_super",
        2.0f);
    replacement->setSuperModel(makeModel("body_b_super", {newLoop, bow, makeAnimation("cpause1")}));
    node->setModel(replacement);

    // A one-shot ends in the loop.
    ASSERT_TRUE(creature->playAnimation(bow, scene::AnimationProperties()));
    node->update(1.5f);
    creature->update(0.0f);

    ASSERT_FALSE(node->animationChannels().empty());
    EXPECT_EQ(node->animationChannels().front().anim, newLoop);
    EXPECT_EQ(node->animationChannels().front().properties.scale, 2.0f);
}

// A loop of another model's clip is that clip, at the scale it came with,
// whatever body the creature returns to it on.
TEST(Creature, should_return_to_a_conversation_loop_of_another_model_as_it_came) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto bow = makeAnimation("bow");
    auto creature = scene.newCreature(game, engine, 1, "npc", makeModel("body_a", {makeAnimation("cut001w"), bow, makeAnimation("cpause1")}));
    auto node = modelNodeOf(creature);
    auto stuntLoop = makeAnimation("cut001w");
    auto properties = scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop);
    properties.scale = 3.0f;
    ASSERT_TRUE(creature->playExternalAnimation(stuntLoop, properties));

    ASSERT_TRUE(creature->playAnimation(bow, scene::AnimationProperties()));
    node->update(1.5f);
    creature->update(0.0f);

    ASSERT_FALSE(node->animationChannels().empty());
    EXPECT_EQ(node->animationChannels().front().anim, stuntLoop);
    EXPECT_EQ(node->animationChannels().front().properties.scale, 3.0f);
}

TEST(Creature, should_keep_lip_sync_going_across_a_model_swap) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto speaker = scene.newCreature(game, engine, 1, "speaker", makeModel("body_a", {makeAnimation("talk")}));
    auto newTalk = makeAnimation("talk");
    expectBodySwap(engine, makeModel("body_b", {newTalk}));
    auto line = std::make_shared<graphics::LipAnimation>(
        "line", 2.0f, std::vector<graphics::LipAnimation::Keyframe> {{0.0f, 0}, {2.0f, 1}});
    speaker->startTalking(line);
    auto node = modelNodeOf(speaker);
    node->update(0.4f);

    speaker->changeAppearance(1);

    const auto &channels = node->animationChannels();
    auto talk = std::find_if(channels.begin(), channels.end(), [&newTalk](const auto &channel) {
        return channel.anim == newTalk;
    });
    ASSERT_NE(talk, channels.end());
    EXPECT_EQ(talk->lipAnim, line);
    EXPECT_FLOAT_EQ(talk->time, 0.4f);
}

TEST(Creature, should_not_restart_a_stopped_line_across_a_model_swap) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto oldTalk = makeAnimation("talk");
    auto speaker = scene.newCreature(game, engine, 1, "speaker", makeModel("body_a", {oldTalk}));
    auto newTalk = makeAnimation("talk");
    expectBodySwap(engine, makeModel("body_b", {newTalk}));
    auto line = std::make_shared<graphics::LipAnimation>(
        "line", 2.0f, std::vector<graphics::LipAnimation::Keyframe> {{0.0f, 0}, {2.0f, 1}});
    speaker->startTalking(line);
    auto node = modelNodeOf(speaker);
    node->update(0.4f);
    speaker->stopTalking();
    const auto &channels = node->animationChannels();
    auto fading = std::find_if(channels.begin(), channels.end(), [&oldTalk](const auto &channel) {
        return channel.anim == oldTalk;
    });
    ASSERT_NE(fading, channels.end());
    ASSERT_TRUE(fading->finished);

    speaker->changeAppearance(1);

    const auto restarted = std::ranges::count_if(node->animationChannels(), [&newTalk](const auto &channel) {
        return channel.anim == newTalk;
    });
    EXPECT_EQ(restarted, 0);
}

// A duelist whose body has a right hand, and a lightsaber for it. Equipping
// and changing appearance rebuild the body.
struct SaberDuel {
    std::shared_ptr<TestCreature> duelist;
    std::shared_ptr<Item> saber;

    scene::ModelSceneNode *heldSaber() const {
        return modelNodeOf(duelist)->getAttachment("rhand");
    }

    // An indirect start leaves out the battle cry, which looks for the leader
    // in an area these tests lack.
    void enterCombat() const {
        duelist->setCombatState(true, CombatActivation::Indirect);
    }
};

SaberDuel makeSaberDuel(Game &game, TestEngine &engine, DialogAnimScene &scene) {
    // Base item 8 is a lightsaber for either hand (slot mask 48) that powers
    // up, with model w_lghtsbr_001.
    TwoDA::Builder baseItems;
    baseItems.columns({"equipableslots", "itemclass", "powereditem"});
    for (int i = 0; i < 8; ++i) {
        baseItems.row({"", "", ""});
    }
    baseItems.row({"48", "w_lghtsbr", "1"});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(baseItems.build())));
    auto saberModel = makeModel(
        "w_lghtsbr_001",
        {makeAnimation("off"), makeAnimation("powerup"), makeAnimation("powered"), makeAnimation("powerdown")},
        graphics::MdlClassification::lightsaber);
    EXPECT_CALL(engine.resourceModule().models(), get("w_lghtsbr_001"))
        .WillRepeatedly(Return(saberModel));
    auto makeBody = [](std::string name) {
        auto root = std::make_shared<graphics::ModelNode>(
            0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        root->addChild(std::make_shared<graphics::ModelNode>(
            1, "rhand", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get()));
        return std::make_shared<graphics::Model>(
            std::move(name),
            graphics::MdlClassification::character,
            root,
            std::vector<std::shared_ptr<graphics::Animation>> {},
            "",
            1.0f);
    };

    auto body = makeBody("body_a");
    auto duelist = scene.newCreature(game, engine, 1, "duelist", body);
    expectBodySwap(engine, makeBody("body_b"));
    // Equipping rebuilds the body it has.
    EXPECT_CALL(engine.resourceModule().models(), get("body_a"))
        .WillRepeatedly(Return(body));
    return {duelist, makeItem(game, "g_w_lghtsbr01", 8, 1)};
}

// A body that looks different shows the hand items lit in combat and out
// otherwise.
TEST(Creature, should_put_out_a_lit_lightsaber_on_a_new_body_outside_combat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto duel = makeSaberDuel(game, engine, scene);
    ASSERT_TRUE(duel.duelist->equip(InventorySlots::rightWeapon, duel.saber));
    ASSERT_NE(duel.heldSaber(), nullptr);
    const auto held = duel.heldSaber()->weak_from_this();
    duel.duelist->setLightsabersPowered(true, false);
    ASSERT_TRUE(duel.saber->isPowered());

    duel.duelist->changeAppearance(1);

    EXPECT_FALSE(duel.saber->isPowered());
    EXPECT_TRUE(held.expired());
    ASSERT_NE(duel.heldSaber(), nullptr);
    EXPECT_EQ(duel.heldSaber()->activeAnimationName(), "off");
}

// A script's override of exactly TRUE holds the sabers out through combat.
TEST(Creature, should_keep_a_held_lightsaber_out_across_a_model_swap_in_combat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto duel = makeSaberDuel(game, engine, scene);
    ASSERT_TRUE(duel.duelist->equip(InventorySlots::rightWeapon, duel.saber));
    duel.duelist->overrideLightsabers(1, false, false);
    duel.enterCombat();
    ASSERT_FALSE(duel.saber->isPowered());

    duel.duelist->changeAppearance(1);

    ASSERT_NE(duel.heldSaber(), nullptr);
    EXPECT_EQ(duel.heldSaber()->activeAnimationName(), "off");
}

// The new blade is built out, and the equip powers it up with its clip and hum.
TEST(Creature, should_power_up_a_lightsaber_equipped_in_combat) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);
    auto duel = makeSaberDuel(game, engine, scene);
    // The body is shown before the fight, so the equip does not give it a new
    // look.
    duel.duelist->changeAppearance(1);
    duel.enterCombat();

    // The equipment operation lights what it puts in a hand.
    ASSERT_TRUE(duel.duelist->equip(InventorySlots::rightWeapon, duel.saber));
    duel.duelist->lightItemPutInHand(InventorySlots::rightWeapon, true);

    EXPECT_TRUE(duel.saber->isPowered());
    ASSERT_NE(duel.heldSaber(), nullptr);
    EXPECT_EQ(duel.heldSaber()->activeAnimationName(), "powerup");
}

// A prop's own model lacks its stunt clips, and here its default loop too.
TEST(DialogGUI, should_play_a_stunt_placeable_from_its_stunt_model_and_put_it_back_after) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    DialogAnimScene scene(engine);

    auto stuntClip = makeAnimation("cut001w");
    auto stuntModel = makeModel("prop_stunt", {stuntClip});
    auto prop = game.newObject<TestPlaceable>("prop", game, engine.services());
    auto node = scene.graph.newModel(makeModel("plc_prop", {}), scene::ModelUsage::Placeable);
    prop->setSceneNode(node);
    prop->setPosition(glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_CALL(engine.resourceModule().models(), get("prop_stunt"))
        .WillOnce(Return(stuntModel));

    auto dialog = std::make_shared<Dialog>();
    dialog->animatedCutscene = true;
    dialog->stunts.push_back({"OWNER", "prop_stunt"});
    DialogGUI gui(game, engine.services());
    MixedStuntTestAccess::setOwner(gui, prop);
    MixedStuntTestAccess::loadParticipants(gui, dialog);
    ASSERT_EQ(MixedStuntTestAccess::participantCount(gui), 1);
    ShownConversation shown(game, gui);
    Dialog::EntryReply entry;
    entry.animations.push_back({"OWNER", 1200});
    MixedStuntTestAccess::updateAnimationsForEntry(gui, entry);

    ASSERT_EQ(node->animationChannels().size(), 1);
    EXPECT_EQ(node->animationChannels().front().anim, stuntClip);
    EXPECT_TRUE(prop->isStuntMode());
    EXPECT_NEAR(node->localTransform()[3].x, 0.0f, 1e-5);
    node->update(0.4f);

    MixedStuntTestAccess::finish(gui);

    EXPECT_TRUE(node->animationChannels().empty());
    EXPECT_FALSE(prop->isStuntMode());
    EXPECT_NEAR(node->localTransform()[3].x, 1.0f, 1e-5);
    EXPECT_NEAR(node->localTransform()[3].y, 2.0f, 1e-5);
    EXPECT_NEAR(node->localTransform()[3].z, 3.0f, 1e-5);
}

TEST(Object, should_convert_credits_to_party_gold_when_looted_by_party_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // Item deserialization incidentally looks up inventory icons; no texture
    // is needed.
    EXPECT_CALL(engine.resourceModule().textures(), get(AnyOf("ii_credits_001", "ii_datapad_001"), _))
        .Times(AnyNumber());

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto footlocker = game.newPlaceable();
    footlocker->addItem(makeItem(game, "g_i_credits001", 0, 5));
    footlocker->addItem(makeItem(game, "g_i_credits002", 0, 10));
    footlocker->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    footlocker->moveAllItemsTo(*player);

    EXPECT_EQ(game.party().gold(), 15);
    ASSERT_EQ(player->items().size(), 1);
    EXPECT_EQ(player->items().front()->tag(), "g_i_datapad001");
    EXPECT_EQ(player->items().front()->stackSize(), 1);
    EXPECT_TRUE(footlocker->items().empty());
}

TEST(Object, should_convert_credits_to_gold_for_any_creature) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // Item deserialization incidentally looks up inventory icons; no texture
    // is needed.
    EXPECT_CALL(engine.resourceModule().textures(), get("ii_credits_001", _))
        .Times(AnyNumber());

    auto thug = game.newCreature();

    auto footlocker = game.newPlaceable();
    footlocker->addItem(makeItem(game, "g_i_credits001", 0, 5));

    footlocker->moveAllItemsTo(*thug);

    EXPECT_EQ(game.party().gold(), 0);
    ASSERT_EQ(thug->items().size(), 0);
    EXPECT_EQ(thug->heldCount(HeldCount::Credits), 5);
    EXPECT_TRUE(footlocker->items().empty());
}

// Loot given to an enemy that carries the same item for its own use.
TEST(Object, should_keep_dropped_items_apart_outside_the_party) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder()
                                                          .columns({"itemclass", "stacking"})
                                                          .row({"I_Medpac", "99"})
                                                          .build())));
    EXPECT_CALL(engine.resourceModule().textures(), get("ii_medpac_001", _))
        .Times(AnyNumber());

    auto thug = game.newCreature();
    thug->setPC(false);
    auto own = makeItem(game, "g_i_medeqpmnt01", 0, 1);
    own->setDropable(false);
    thug->addItem(own);
    auto loot = makeItem(game, "g_i_medeqpmnt01", 0, 1);
    thug->addItem(loot);

    EXPECT_EQ(thug->items().size(), 2);
    EXPECT_EQ(thug->dropableItems(), std::vector<std::shared_ptr<Item>> {loot});
}

// A TSL enemy's components and chemicals are counts, not items, and go into its
// body bag as stacks beside its credits.
TEST(Object, should_leave_an_enemys_components_and_chemicals_in_its_body_bag) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    const std::vector<std::pair<HeldCount, int>> itemTypes {
        {HeldCount::Credits, Item::kCreditsItemType},
        {HeldCount::Components, Item::kComponentsItemType},
        {HeldCount::Chemicals, Item::kChemicalsItemType}};
    TwoDA::Builder baseItems;
    baseItems.columns({"itemclass", "itemtype"});
    for (const auto &[count, itemType] : itemTypes) {
        baseItems.row({"I_Stack", std::to_string(itemType)});
    }
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("baseitems")))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(baseItems.build())));
    const std::vector<std::string> templates {Item::kCreditsResRef, Item::kComponentsResRef, Item::kChemicalsResRef};
    for (int row = 0; row < static_cast<int>(templates.size()); ++row) {
        auto stack = Gff::Builder().field(Gff::Field::newInt("BaseItem", row)).build();
        ON_CALL(engine.resourceModule().gffs(), get(templates[row], ResType::Uti))
            .WillByDefault(Return(stack));
    }

    // Any one count is loot enough for a bag.
    for (const auto &[count, itemType] : itemTypes) {
        auto thug = game.newCreature();
        thug->setPC(false);
        ASSERT_FALSE(thug->leavesLoot());
        thug->setHeldCount(count, 1);
        EXPECT_TRUE(thug->leavesLoot()) << "item type " << itemType;
    }

    auto thug = game.newCreature();
    thug->setPC(false);
    thug->setHeldCount(HeldCount::Credits, 5);
    thug->setHeldCount(HeldCount::Components, 4);
    thug->setHeldCount(HeldCount::Chemicals, 7);
    auto bag = game.newPlaceable();
    bag->fillBodyBag(*thug, false, std::nullopt);

    std::map<int, int> stacks;
    for (const auto &item : bag->items()) {
        stacks[item->itemType()] += item->stackSize();
    }
    EXPECT_EQ((std::map<int, int> {{Item::kCreditsItemType, 5}, {Item::kComponentsItemType, 4}, {Item::kChemicalsItemType, 7}}), stacks);
    EXPECT_FALSE(thug->leavesLoot());
}

TEST(Store, should_stock_and_price_what_it_takes_in) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder()
                                                          .columns({"itemclass", "stacking"})
                                                          .row({"I_Blaster", "1"})
                                                          .build())));
    EXPECT_CALL(engine.resourceModule().textures(), get("ii_blaster_001", _))
        .Times(AnyNumber());
    const auto makeStock = [&game](std::string tag, uint32_t cost, uint8_t charges) {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                       .field(Gff::Field::newInt("BaseItem", 0))
                       .field(Gff::Field::newWord("StackSize", 1))
                       .field(Gff::Field::newDword("AddCost", cost))
                       .field(Gff::Field::newByte("Charges", charges))
                       .build();
        auto item = game.newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };
    auto store = game.newStore();
    auto dear = makeStock("rifle", 200, 1);
    auto plain = makeStock("blaster", 100, 1);
    auto changed = makeStock("blaster", 100, 2);
    auto cheap = makeStock("scrap", 1, 1);
    for (const auto &item : {dear, plain, changed, cheap}) {
        EXPECT_EQ(store->acquireItem(item), item);
    }

    // It joins the one like it, behind another with the same tag.
    EXPECT_FALSE(store->acquireItem(makeStock("blaster", 100, 1)));
    EXPECT_EQ(store->items(), (std::vector<std::shared_ptr<Item>> {dear, changed, plain, cheap}));
    EXPECT_EQ(plain->stackSize(), 2);
    EXPECT_EQ(changed->stackSize(), 1);

    store->setBonusMarks(-50, 0);
    EXPECT_EQ(store->buyPrice(*dear), 100);
    EXPECT_EQ(store->buyPrice(*cheap), 1);

    game.party().setItemCostMultiplier("blaster", 3.0f);
    EXPECT_EQ(store->sellPrice(*plain), 300);
    EXPECT_EQ(store->sellPrice(*dear), 200);
}

// A door record holding more current hit points than its maximum, as the
// Peragus door templates do.
static std::shared_ptr<Gff> makeOverfullDoorRecord() {
    return Gff::Builder()
        .field(Gff::Field::newByte("GenericType", 1))
        .field(Gff::Field::newShort("HP", 15))
        .field(Gff::Field::newShort("CurrentHP", 45))
        .build();
}

static void expectDoorResources(TestEngine &engine) {
    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get(_, ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorWalkmesh()));
}

TEST(DoorHitPoints, should_cap_current_hit_points_at_the_maximum_for_a_door_made_from_its_template) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    expectDoorResources(engine);
    EXPECT_CALL(engine.resourceModule().gffs(), get("overfull", ResType::Utd))
        .WillRepeatedly(Return(makeOverfullDoorRecord()));
    auto entry = Gff::Builder()
                     .field(Gff::Field::newResRef("TemplateResRef", "overfull"))
                     .build();

    auto door = game.newDoor();
    door->deserialize(*entry, SerializedIdentityContext::templateResource());

    EXPECT_EQ(door->hitPoints(), 15);
    EXPECT_EQ(door->currentHitPoints(), 15);
}

TEST(DoorHitPoints, should_keep_the_current_hit_points_a_saved_door_records) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    expectDoorResources(engine);

    auto door = game.newDoor();
    door->deserialize(*makeOverfullDoorRecord(), SerializedIdentityContext::moduleGraph("save"));

    EXPECT_EQ(door->hitPoints(), 15);
    EXPECT_EQ(door->currentHitPoints(), 45);
}

TEST(UnlockObjectAction, should_unlock_and_open_plot_nonlockable_door_unlocking_itself) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    // The door is told it was unlocked through the module.
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto door = game.newDoor();
    door->setLocked(true);
    door->setPlotFlag(true);
    auto action = game.newAction<UnlockObjectAction>(door);

    action->execute(action, *door, 0.0f);

    EXPECT_FALSE(door->isLocked());
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(action->isCompleted());
}

TEST(UnlockObjectAction, should_unlock_plot_nonlockable_placeable_without_opening_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto placeable = game.newPlaceable();
    placeable->setLocked(true);
    placeable->setPlotFlag(true);
    auto action = game.newAction<UnlockObjectAction>(placeable);

    action->execute(action, *placeable, 0.0f);

    EXPECT_FALSE(placeable->isLocked());
    EXPECT_FALSE(placeable->isOpen());
    EXPECT_TRUE(action->isCompleted());
}

TEST(Door, mine_set_on_its_lock_blows_it_open) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    TestGameModule::setActiveModuleArea(game, game.newArea());
    auto setter = game.newCreature();
    auto door = game.newDoor();
    door->setLocked(true);

    // The bonus takes the blast's check past the standard lock on any difficulty.
    door->armMine(0, 0, 0, 0, nullptr, setter, 10, true);
    TestGameModule::advanceWorldTime(game, 3.0f);
    game.module()->dispatchDueSavedEvents();

    EXPECT_FALSE(door->isTrapped());
    EXPECT_FALSE(door->isOpen());

    TestGameModule::advanceWorldTime(game, 1.0f);
    game.module()->dispatchDueSavedEvents();

    EXPECT_FALSE(door->isLocked());
    EXPECT_TRUE(door->isOpen());
}

TEST(UnlockObjectAction, should_be_idempotent_for_unlocked_supported_targets) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = game.newDoor();
    auto placeable = game.newPlaceable();
    auto doorAction = game.newAction<UnlockObjectAction>(door);
    auto placeableAction = game.newAction<UnlockObjectAction>(placeable);

    doorAction->execute(doorAction, *door, 0.0f);
    placeableAction->execute(placeableAction, *placeable, 0.0f);

    EXPECT_FALSE(door->isLocked());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(doorAction->isCompleted());
    EXPECT_FALSE(placeable->isLocked());
    EXPECT_FALSE(placeable->isOpen());
    EXPECT_TRUE(placeableAction->isCompleted());
}

TEST(UnlockObjectAction, should_complete_safely_for_missing_destroyed_or_unsupported_target) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto actor = game.newCreature();
    auto destroyed = game.newPlaceable();
    destroyed->damage(std::numeric_limits<int>::max(), actor);
    destroyed->setLocked(true);

    auto missingAction = game.newAction<UnlockObjectAction>(std::shared_ptr<Object>());
    auto destroyedAction = game.newAction<UnlockObjectAction>(destroyed);
    auto unsupportedTarget = game.newCreature();
    auto unsupportedAction = game.newAction<UnlockObjectAction>(unsupportedTarget);
    // A placeable works at a lock at once, so the destroyed and unsupported
    // targets are reached on the first tick.
    auto worker = game.newPlaceable();

    EXPECT_NO_THROW(missingAction->execute(missingAction, *actor, 0.0f));
    EXPECT_NO_THROW(destroyedAction->execute(destroyedAction, *worker, 0.0f));
    EXPECT_NO_THROW(unsupportedAction->execute(unsupportedAction, *worker, 0.0f));

    EXPECT_TRUE(missingAction->isCompleted());
    EXPECT_TRUE(destroyedAction->isCompleted());
    EXPECT_TRUE(destroyed->isLocked());
    EXPECT_TRUE(unsupportedAction->isCompleted());
}

TEST(TransitionPresentationLifecycle, should_construct_and_destroy_hud_before_gameplay_module_exists) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    ASSERT_EQ(game.module(), nullptr);
    EXPECT_NO_THROW({
        auto hud = std::make_unique<HUD>(game, engine.services());
    });
}

TEST(TransitionPresentationLifecycle, should_hide_empty_destination_before_gui_controls_are_loaded) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    AreaTransition transition(game, engine.services());

    EXPECT_NO_THROW(transition.show("Destination Area", true));
    ASSERT_TRUE(transition.isVisible());

    EXPECT_NO_THROW(transition.show("", true));
    EXPECT_FALSE(transition.isVisible());
}

TEST(StatusSummaryPresentation, should_tolerate_controls_not_yet_loaded_and_defer_snapshot) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    accumulator.submit(StatusSummaryCategory::Journal);
    TestStatusSummary summary(game, engine.services(), accumulator);

    EXPECT_FALSE(summary.presentPending());
    EXPECT_FALSE(summary.isVisible());
    EXPECT_TRUE(accumulator.pending().entry(StatusSummaryCategory::Journal).active);
    EXPECT_FALSE(accumulator.displayed());
}

TEST(StatusSummaryPresentation, should_select_authored_resource_for_each_game) {
    TestEngine &engine = testEngine();
    StubConsole console;
    StatusSummaryAccumulator k1Accumulator;
    StatusSummaryAccumulator k2Accumulator;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);

    TestStatusSummary k1Summary(k1, engine.services(), k1Accumulator);
    TestStatusSummary k2Summary(k2, engine.services(), k2Accumulator);

    EXPECT_EQ(k1Summary.resRef(), "statussummary");
    EXPECT_EQ(k2Summary.resRef(), "statussummary_p");
}

TEST(JournalStatusSummary, should_submit_journal_through_game_accumulator) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    game.submitStatusSummary(StatusSummaryCategory::Journal);
    game.submitStatusSummary(StatusSummaryCategory::Journal);

    auto active = game.statusSummary().pending().activeCategories();
    ASSERT_EQ(active.size(), 1u);
    EXPECT_EQ(active.front(), StatusSummaryCategory::Journal);
}

TEST(StatusSummaryInput, visible_summary_consumes_mouse_down_and_mouse_up) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    summary.injectGUI(gui);
    summary.setVisible(true);

    auto down = input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 10, 10});
    auto up = input::Event::newMouseButtonUp(
        {input::MouseButton::Left, false, 1, 10, 10});
    EXPECT_CALL(*gui, handle(_)).Times(2).WillRepeatedly(Return(false));

    EXPECT_TRUE(summary.handle(down));
    EXPECT_TRUE(summary.handle(up));
}

TEST(StatusSummaryInput, hidden_summary_does_not_consume_world_input) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    summary.injectGUI(gui);
    summary.setVisible(false);

    EXPECT_CALL(*gui, handle(_)).Times(0);
    EXPECT_FALSE(summary.handle(input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 10, 10})));
}

TEST(TransitionPresentationLayout, should_top_anchor_and_horizontally_center_authored_gui) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestAreaTransition presentation(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    // The game-GUI base applies the scaled-mode default first; the
    // transition presentation then overrides it with its own anchoring.
    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));
    EXPECT_CALL(gui, setResolution(800, 600));
    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::ScaledTopCenter));

    presentation.preload(gui);
}

TEST(TransitionPresentationLayout, should_uniformly_scale_and_top_anchor_the_authored_canvas) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 3440;
    options.height = 1440;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    guiInstance.setScaling(gui::GUI::ScalingMode::ScaledTopCenter);

    auto rootExtent = Gff::Builder()
                          .field(Gff::Field::newInt("LEFT", 0))
                          .field(Gff::Field::newInt("TOP", 0))
                          .field(Gff::Field::newInt("WIDTH", 640))
                          .field(Gff::Field::newInt("HEIGHT", 480))
                          .build();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "ROOT"))
                    .field(Gff::Field::newStruct("EXTENT", std::move(rootExtent)))
                    .field(Gff::Field::newList("CONTROLS", {}))
                    .build();

    guiInstance.load(*root);

    EXPECT_FLOAT_EQ(guiInstance.scale(), 3.0f);
    EXPECT_EQ(guiInstance.rootOffset(), glm::ivec2(760, 0));
    EXPECT_EQ(guiInstance.rootControl().extent().width, 1920);
    EXPECT_EQ(guiInstance.rootControl().extent().height, 1440);
}

// Every game GUI must receive the scaling default from the base preload. The
// in-game menu forgot to chain it, which left its top navigation icon strip
// unscaled and floating over the correctly scaled subscreens - the regression
// these lock out. They assert the chaining, not which mode the default is.

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_in_game_menu) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestInGameMenu menu(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));

    menu.preload(gui);
}

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_loading_screen) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestLoadingScreen screen(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));

    screen.preload(gui);
}

TEST(GameGUIScalingDefault, should_apply_default_scaling_to_main_menu) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TestMainMenu menu(game, engine.services());
    NiceMock<gui::MockGUI> gui;

    EXPECT_CALL(gui, setScaling(gui::GUI::ScalingMode::Scaled));

    menu.preload(gui);
}

TEST(GUIControlLayout, should_scale_text_uniformly_when_geometry_uses_different_axis_factors) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    options.guiTextScale = 1.25f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    TestScaledControl control(guiInstance, engine);
    control.setAuthoredGeometry({20, 30, 200, 80}, 8, 8);

    control.stretch(3.0f, 2.25f);

    EXPECT_EQ(control.extent().left, 60);
    EXPECT_EQ(control.extent().top, 67);
    EXPECT_EQ(control.extent().width, 600);
    EXPECT_EQ(control.extent().height, 180);
    EXPECT_FLOAT_EQ(control.scale(), 2.8125f);
}

TEST(GalleryHUDPresentation, should_clear_capture_flags_without_a_loaded_gui) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    HUD hud(game, engine.services());
    HUDTestAccess::setCapturePresentation(hud, true, true, true);

    hud.clearCapturePresentation();

    EXPECT_EQ(HUDTestAccess::capturePresentation(hud), std::make_tuple(false, false, false));
}

TEST(GUIInputCoordinates, should_hit_screen_positioned_controls_without_authored_root_offset) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(640, 480);
    guiInstance.setScaling(gui::GUI::ScalingMode::PositionRelativeToCenter);

    auto rootExtent = Gff::Builder()
                          .field(Gff::Field::newInt("LEFT", -320))
                          .field(Gff::Field::newInt("TOP", -240))
                          .field(Gff::Field::newInt("WIDTH", 640))
                          .field(Gff::Field::newInt("HEIGHT", 480))
                          .build();
    auto root = Gff::Builder()
                    .field(Gff::Field::newInt("CONTROLTYPE", static_cast<int>(gui::ControlType::Panel)))
                    .field(Gff::Field::newCExoString("TAG", "ROOT"))
                    .field(Gff::Field::newStruct("EXTENT", std::move(rootExtent)))
                    .field(Gff::Field::newList("CONTROLS", {}))
                    .build();
    guiInstance.load(*root);

    bool clicked = false;
    auto button = std::make_shared<gui::Button>(
        guiInstance,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    button->setTag("REPLY");
    button->setExtent({400, 800, 400, 100});
    button->setOnClick([&clicked]() { clicked = true; });
    guiInstance.addControlToFront(button, gui::IGUI::ControlCoordinates::Screen);

    guiInstance.handle(input::Event::newMouseMotion({500, 850, 0.0f, 0.0f}));
    EXPECT_TRUE(button->isSelected());
    guiInstance.handle(input::Event::newMouseButtonDown(
        {input::MouseButton::Left, true, 1, 500, 850}));
    EXPECT_TRUE(guiInstance.handle(input::Event::newMouseButtonUp(
        {input::MouseButton::Left, false, 1, 500, 850})));
    EXPECT_TRUE(clicked);
}

TEST(CharGenDescriptionLayout, should_preserve_k1_authored_description_width) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    gui::Label remaining(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    gui::ListBox description(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    remaining.setExtent({20, 20, 200, 40});
    description.setExtent({300, 80, 260, 300});

    setUpChargenDescription(game, remaining, description);

    EXPECT_EQ(description.extent().left, 300);
    EXPECT_EQ(description.extent().width, 260);
}

TEST(CharGenDescriptionLayout, should_align_tsl_description_with_remaining_panel) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    gui::Label remaining(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    gui::ListBox description(gui, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    remaining.setExtent({300, 20, 320, 40});
    description.setExtent({340, 80, 240, 300});

    setUpChargenDescription(game, remaining, description);

    EXPECT_EQ(description.extent().left, 340);
    EXPECT_EQ(description.extent().width, 280);
}

TEST(GUIScaledBorders, should_scale_border_and_hilight_dimensions_equally) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.width = 1920;
    options.height = 1080;
    options.guiBorderScale = 1.25f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);
    guiInstance.setResolution(800, 600);
    guiInstance.setScaling(gui::GUI::ScalingMode::Scaled);
    TestScaledControl protoRow(guiInstance, engine);
    protoRow.setAuthoredGeometry({100, 100, 200, 40}, 8, 8);

    protoRow.stretch(guiInstance.scale(), guiInstance.scale());

    EXPECT_EQ(protoRow.extent().width, 360);
    EXPECT_EQ(protoRow.extent().height, 72);
    EXPECT_EQ(protoRow.border().dimension, 18);
    EXPECT_EQ(protoRow.hilight().dimension, 18);
}

TEST(GUIListScale, should_change_row_density_without_changing_the_list_viewport) {
    TestEngine &engine = testEngine();
    graphics::GraphicsOptions options;
    options.guiListScale = 0.5f;
    options.guiTextScale = 0.75f;
    gui::GUIClock clock;
    gui::Tooltip tooltip {options};
    gui::GUI guiInstance(options, engine.services().scene.graphs, engine.services().graphics, engine.services().resource, clock, tooltip);

    resource::generated::GUI_CONTROLS definition;
    definition.CONTROLTYPE = static_cast<int>(gui::ControlType::ListBox);
    definition.EXTENT = {120, 20, 30, 100};
    definition.PADDING = 4;
    resource::generated::GUI_CONTROLS_PROTOITEM proto;
    proto.CONTROLTYPE = static_cast<int>(gui::ControlType::Button);
    proto.EXTENT = {20, 0, 0, 80};
    proto.BORDER.DIMENSION = 2;
    proto.HILIGHT = resource::generated::GUI_BORDER {};
    proto.HILIGHT->DIMENSION = 2;
    definition.PROTOITEM = std::move(proto);

    gui::ListBox listBox(guiInstance, engine.services().scene.graphs, engine.services().graphics, engine.services().resource);
    listBox.load(definition, false);
    for (int i = 0; i < 10; ++i) {
        gui::ListBox::Item item;
        item.tag = std::to_string(i);
        listBox.addItem(std::move(item));
    }

    listBox.stretch(2.0f, 2.0f, gui::Control::kStretchAll);

    EXPECT_EQ(listBox.extent().width, 200);
    EXPECT_EQ(listBox.extent().height, 240);
    // The rows are laid out inside the list, the padding in from its left
    // and top, whatever place the prototype is authored at.
    EXPECT_EQ(listBox.protoItem().extent().left, 44);
    EXPECT_EQ(listBox.protoItem().extent().top, 64);
    EXPECT_EQ(listBox.protoItem().extent().width, 192);
    EXPECT_EQ(listBox.protoItem().extent().height, 20);
    // The 50% row density changes row art and pitch, but text follows the
    // regular GUI layout scale and its own text setting.
    EXPECT_FLOAT_EQ(listBox.protoItem().scale(), 1.5f);
    EXPECT_EQ(listBox.protoItem().border().dimension, 2);
    listBox.handleMouseMotion(listBox.protoItem().extent().left, 170);
    EXPECT_EQ(listBox.selectedItemIndex(), 4);
}

TEST(GUIExternalRendererGeometry, should_fit_action_icons_to_their_icon_control) {
    // The throwing uniform callback captures this test's stack. Do not leave it
    // on the shared engine for later loading/fade presentation to invoke.
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto gui = std::make_shared<NiceMock<gui::MockGUI>>();
    auto button = std::make_shared<gui::Button>(
        *gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    button->setExtent({900, 360, 72, 120});
    auto iconControl = std::make_shared<gui::Button>(
        *gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    iconControl->setExtent({906, 390, 60, 60});
    ActionBar actionBar(game, engine.services());
    ActionBarTestAccess::addAttackAction(actionBar, button, iconControl);
    auto icon = std::make_shared<graphics::Texture>("action", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
    ON_CALL(engine.resourceModule().textures(), get(_, _)).WillByDefault(Return(icon));

    glm::mat4 model;
    ON_CALL(engine.graphicsModule().uniforms(), setLocals(_))
        .WillByDefault(Invoke([&](FunctionRef<void(graphics::LocalUniforms &)> setter) {
            graphics::LocalUniforms locals;
            setter(locals);
            model = locals.model;
            throw std::runtime_error("captured action icon geometry");
        }));

    EXPECT_THROW(actionBar.render(), std::runtime_error);
    EXPECT_FLOAT_EQ(model[0][0], 60.0f);
    EXPECT_FLOAT_EQ(model[1][1], 60.0f);
    EXPECT_FLOAT_EQ(model[3][0], 906.0f);
    EXPECT_FLOAT_EQ(model[3][1], 390.0f);
}

TEST(CameraProjection, should_follow_a_resolution_change_after_all_camera_types_load) {
    TestEngine &engine = testEngine();
    auto originalGraphicsOptions = engine.options().graphics;
    engine.options().graphics.width = 800;
    engine.options().graphics.height = 600;
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto &graph = testSceneGraph(engine);
    ON_CALL(graph, newCamera())
        .WillByDefault(Invoke([&]() {
            return std::make_shared<scene::CameraSceneNode>(
                graph,
                engine.services().graphics,
                engine.services().audio,
                engine.services().resource);
        }));

    auto firstPerson = game.newFirstPersonCamera(glm::radians(75.0f));
    auto thirdPerson = game.newThirdPersonCamera({"", 3.2f, 83.0f, 0.45f, 55.0f});
    auto dialog = game.newDialogCamera();
    auto animated = game.newAnimatedCamera();
    auto stationary = game.newStaticCamera();

    firstPerson->load();
    thirdPerson->load();
    dialog->load();
    animated->load();
    auto staticCameraGff = Gff::Builder()
                               .field(Gff::Field::newInt("CameraID", 1))
                               .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                               .field(Gff::Field::newFloat("Height", 0.0f))
                               .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                               .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                               .field(Gff::Field::newFloat("Pitch", 0.0f))
                               .build();
    stationary->deserialize(*staticCameraGff);

    engine.options().graphics.width = 1920;
    engine.options().graphics.height = 1080;

    std::array<Camera *, 5> cameras {firstPerson.get(), thirdPerson.get(), dialog.get(), animated.get(), stationary.get()};
    for (Camera *camera : cameras) {
        camera->update(0.0f);
        auto projection = std::dynamic_pointer_cast<graphics::PerspectiveCamera>(camera->cameraSceneNode()->camera());
        ASSERT_TRUE(projection);
        EXPECT_FLOAT_EQ(projection->aspect(), 16.0f / 9.0f);
    }

    engine.options().graphics = originalGraphicsOptions;
}

TEST(ThirdPersonCamera, the_view_turns_the_short_way_round_to_circle_the_fallen) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    auto camera = game.newThirdPersonCamera({"", 3.2f, 83.0f, 0.45f, 55.0f});
    camera->load();
    // The view and the body are 20 degrees apart, on either side of the
    // heading where the count of degrees wraps.
    const auto heading = [](float degrees) {
        return glm::rotate(glm::mat4(1.0f), glm::radians(degrees), glm::vec3(0.0f, 0.0f, 1.0f));
    };
    const glm::mat4 view {heading(-170.0f) * glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f))};
    auto fallen = game.newCreature();
    fallen->setPosition(glm::vec3(heading(170.0f) * glm::vec4(0.0f, 5.0f, 0.0f, 1.0f)));

    camera->startDeathOrbit(fallen, view);
    camera->update(kReferenceFrameTime);

    // In one reference frame it turns half of the way.
    const glm::vec3 right {camera->cameraSceneNode()->localTransform()[0]};
    const float turned = glm::degrees(std::acos(glm::clamp(glm::dot(right, glm::vec3(view[0])), -1.0f, 1.0f)));
    EXPECT_GT(turned, 5.0f);
    EXPECT_LT(turned, 15.0f);
}

TEST(PointerSelection, should_ignore_an_object_behind_the_camera) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);

    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto camera = game.newStaticCamera();
    auto cameraGff = Gff::Builder()
                         .field(Gff::Field::newInt("CameraID", 1))
                         .field(Gff::Field::newFloat("FieldOfView", 55.0f))
                         .field(Gff::Field::newFloat("Height", 0.0f))
                         .field(Gff::Field::newVector("Position", glm::vec3(0.0f)))
                         .field(Gff::Field::newOrientation("Orientation", glm::quat(1.0f, 0.0f, 0.0f, 0.0f)))
                         .field(Gff::Field::newFloat("Pitch", 0.0f))
                         .build();
    camera->deserialize(*cameraGff);

    auto leader = game.newCreature();
    leader->setPosition({0.0f, 0.0f, -2.0f});
    auto behind = game.newPlaceable();
    behind->setPosition({0.0f, 0.0f, 10.0f});
    auto inFront = game.newPlaceable();
    inFront->setPosition({0.0f, 0.0f, -10.0f});
    TestGameModule::configurePointerSelection(game, *area, *camera, {behind, inFront});

    EXPECT_EQ(
        inFront,
        game.nearestObjectToPointer(
            *leader,
            engine.options().graphics.width / 2,
            engine.options().graphics.height / 2));
}

TEST(TransitionPresentationPortals, should_expose_authored_transitions_without_touching_state) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    // Triggers load their trap data where present; the leader regenerates.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("regeneration"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<resource::TwoDA>(resource::TwoDA::Builder()
                                                                    .columns({"label", "healthregen", "forceregen"})
                                                                    .row({"InCombat", "0.0", "0.0"})
                                                                    .row({"OutOfCombat", "0.0", "1.0"})
                                                                    .build())));
    engine.initCombatTables();
    auto area = game.newArea();
    auto leader = makeMovingCreature(game, engine);
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);

    auto trigger = game.newTrigger();
    trigger->deserialize(*makeTransitionTriggerGff(
        "authored_module",
        "authored_waypoint",
        "",
        "Authored Destination"),
        SerializedIdentityContext::templateResource());
    trigger->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    area->add(trigger);
    area->add(leader);

    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 1u);
    EXPECT_EQ(portals[0].objectId, trigger->id());
    EXPECT_EQ(portals[0].destination, "Authored Destination");
    ASSERT_EQ(portals[0].points.size(), 4u);
    EXPECT_NEAR(portals[0].points[0].x, 3.0f, 1e-4f);
    EXPECT_NEAR(portals[0].points[0].y, -1.0f, 1e-4f);

    // The presentation query is read-only.
    EXPECT_FALSE(trigger->isTenant(leader));
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));

    area->destroyObject(*trigger);
    area->update(0.0f);
    EXPECT_TRUE(area->transitionPresentationPortals().empty());
}

TEST(TransitionPresentationPortals, should_follow_linked_door_state_without_teleporting) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto door = makeTransitionDoor(game, engine);
    auto leader = makeMovingCreature(game, engine);
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
    area->add(door);
    area->add(leader);

    EXPECT_TRUE(area->transitionPresentationPortals().empty()) << "closed door must not present";

    door->open();
    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 1u);
    EXPECT_EQ(portals[0].destination, "Destination Area");
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()))
        << "opening the door alone must not schedule travel";

    door->close();
    EXPECT_TRUE(area->transitionPresentationPortals().empty());
}

TEST(TransitionPresentationPortals, should_ignore_non_transitions_and_expose_empty_destinations) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    auto area = game.newArea();

    auto nonTransition = game.newTrigger();
    nonTransition->deserialize(
        *makeEnterTriggerGff("some_script"),
        SerializedIdentityContext::templateResource());
    auto unlinkedTransition = game.newTrigger();
    unlinkedTransition->deserialize(
        *makeTransitionTriggerGff("", "", "", "Exit Ebon Hawk"),
        SerializedIdentityContext::templateResource());
    auto emptyDestination = game.newTrigger();
    emptyDestination->deserialize(
        *makeTransitionTriggerGff("empty_module", "empty_waypoint", "", ""),
        SerializedIdentityContext::templateResource());
    auto missingDestination = game.newTrigger();
    missingDestination->deserialize(
        *makeTransitionTriggerGff("missing_module", "missing_waypoint"),
        SerializedIdentityContext::templateResource());
    area->add(nonTransition);
    area->add(unlinkedTransition);
    area->add(emptyDestination);
    area->add(missingDestination);

    auto portals = area->transitionPresentationPortals();

    ASSERT_EQ(portals.size(), 3u);
    EXPECT_EQ(portals[0].destination, "Exit Ebon Hawk");
    EXPECT_TRUE(portals[1].destination.empty());
    EXPECT_TRUE(portals[2].destination.empty());
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
}

TEST(LinkedDoorTransition, should_derive_outline_from_closed_dwk) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto door = makeTransitionDoor(
        game,
        engine,
        1,
        "destination_module",
        "destination_waypoint",
        glm::vec3(10.0f, 20.0f, 0.0f),
        -glm::half_pi<float>());

    area->add(door);

    EXPECT_TRUE(area->getObjectsByType(ObjectType::Trigger).empty());
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
    EXPECT_TRUE(door->isSelectable());
    ASSERT_EQ(door->outline().size(), 4);
    EXPECT_EQ(door->outline()[0], glm::vec3(-2.0f, -0.5f, 0.0f));
    EXPECT_EQ(door->outline()[2], glm::vec3(2.0f, 0.5f, 0.0f));
    EXPECT_TRUE(door->isInOutline(door->position()));

    door->open();

    EXPECT_FALSE(door->isSelectable());
    EXPECT_TRUE(door->isInOutline(door->position()));
    EXPECT_EQ(scheduledTransition(engine, game), std::make_pair(std::string(), std::string()));
}

// Only the player or controlled party leader can activate a LinkedToModule
// transition. A follower crossing a reciprocal trigger on arrival must not
// immediately send the party back.
struct ModuleTransitionActivatorFixture : TestWithParam<GameID> {
    ModuleTransitionActivatorFixture() :
        game(GetParam(), "", engine.options(), engine.services(), console) {
    }

    void SetUp() override {
        testSceneGraph(engine);
        // Triggers load their trap data where present.
        EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        area = game.newArea();
        trigger = game.newTrigger();
        trigger->deserialize(
            *makeTransitionTriggerGff("ebo_m12aa", "K_EBN_RAMP_ENTRANCE"),
            SerializedIdentityContext::templateResource());
        trigger->setPosition(glm::vec3(0.0f, 0.0f, 0.0f));
        area->add(trigger);
        // Setting off a transition halts the player, so the module has one.
        area->initCameras(glm::vec3(0.0f), 0.0f);
        TestGameModule::setActiveModuleArea(game, area);
        TestGameModule::loadModulePlayer(*game.module());
    }

    /** A creature standing just short of the trigger's southern edge. */
    std::shared_ptr<Creature> creatureBelowTrigger() {
        auto creature = makeMovingCreature(game, engine);
        creature->setPosition(glm::vec3(0.0f, -1.5f, 0.0f));
        area->add(creature);
        return creature;
    }

    /** Walk north, crossing into the trigger polygon. */
    bool stepIn(const std::shared_ptr<Creature> &creature) {
        return area->moveCreature(creature, glm::vec2(0.0f, 1.0f), false, 0.75f);
    }

    TestEngine &engine {testEngine()};
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;
    std::shared_ptr<Trigger> trigger;
};

TEST_P(ModuleTransitionActivatorFixture, player_character_may_transition) {
    auto player = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);

    ASSERT_TRUE(stepIn(player));

    EXPECT_TRUE(area->transitionPending());
}

// Controlling a companion makes it the leader. It must keep the ability to
// transition, and nothing here may narrow that to the canonical PC.
TEST_P(ModuleTransitionActivatorFixture, controlled_companion_may_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    auto companion = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().setControlledMember(0, companion);

    ASSERT_EQ(game.party().getLeader(), companion);
    ASSERT_TRUE(stepIn(companion));

    EXPECT_TRUE(area->transitionPending());
}

// The canonical PC keeps its own right to transition even while a companion
// is the one being controlled.
TEST_P(ModuleTransitionActivatorFixture, player_character_may_transition_while_a_companion_leads) {
    auto player = creatureBelowTrigger();
    auto companion = makeMovingCreature(game, engine);
    companion->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(companion);
    game.party().addMember(kNpcPlayer, player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().setControlledMember(0, companion);

    ASSERT_NE(game.party().getLeader(), player);
    ASSERT_TRUE(stepIn(player));

    EXPECT_TRUE(area->transitionPending());
}

TEST_P(ModuleTransitionActivatorFixture, following_companion_may_not_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    auto follower = creatureBelowTrigger();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, follower);
    game.party().addMember(0, follower);

    ASSERT_TRUE(stepIn(follower));

    EXPECT_FALSE(area->transitionPending())
        << "a following companion must not move the whole party between modules";
}

TEST_P(ModuleTransitionActivatorFixture, non_party_creature_may_not_transition) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(5.0f, -5.0f, 0.0f));
    area->add(player);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    auto ambient = creatureBelowTrigger();

    ASSERT_TRUE(stepIn(ambient));

    EXPECT_FALSE(area->transitionPending());
}

// The reproduction shape: arriving on Dantooine, a follower crosses the
// reciprocal Hawk transition while the player stands clear.
TEST_P(ModuleTransitionActivatorFixture, follower_does_not_bounce_the_party_back_on_arrival) {
    auto player = makeMovingCreature(game, engine);
    player->setPosition(glm::vec3(-4.0f, -4.0f, 0.0f));
    area->add(player);
    auto follower = makeMovingCreature(game, engine);
    follower->setPosition(glm::vec3(0.5f, -1.5f, 0.0f));
    area->add(follower);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setActualPlayer(player);
    game.party().addAvailableMember(0, follower);
    game.party().addMember(0, follower);

    ASSERT_TRUE(stepIn(follower));
    EXPECT_FALSE(area->transitionPending());

    // Deliberately walking the player in later still works normally: the
    // restriction is on who may activate, not on the trigger itself.
    player->setPosition(glm::vec3(-0.5f, -1.5f, 0.0f));
    ASSERT_TRUE(stepIn(player));
    EXPECT_TRUE(area->transitionPending());
}

// A creature a script puts inside triggers is in them at once, but sets off
// no transition until it steps into one.
TEST_P(ModuleTransitionActivatorFixture, creature_put_inside_enters_all_but_the_transition) {
    auto generic = game.newTrigger();
    generic->deserialize(*makeEnterTriggerGff(""), SerializedIdentityContext::templateResource());
    area->add(generic);
    auto creature = creatureBelowTrigger();
    creature->setPosition(glm::vec3(0.0f));

    area->noteArrival(creature);

    EXPECT_TRUE(generic->isTenant(creature));
    EXPECT_FALSE(trigger->isTenant(creature));
}

// Destroying a door to another module leaves its doorway.
TEST_P(ModuleTransitionActivatorFixture, destroyed_transition_door_stays_open) {
    auto door = makeTransitionDoor(game, engine);
    area->add(door);

    game.postObjectDestruction(*door, script::kObjectInvalid, 0.0f);
    TestGameModule::dispatchSnapshotEvents(*game.module());

    EXPECT_EQ(door->state(), DoorState::Destroyed);
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(area->isObjectResident(*door));
    EXPECT_FALSE(area->isObjectPendingDestruction(*door));
}

INSTANTIATE_TEST_SUITE_P(
    BothGames,
    ModuleTransitionActivatorFixture,
    ::testing::Values(GameID::KotOR, GameID::TSL),
    [](const ::testing::TestParamInfo<GameID> &info) {
        return info.param == GameID::TSL ? "TSL" : "KotOR";
    });

TEST(TransitionEntryResolution, matches_odyssey_entry_tags_case_insensitively) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    auto area = game.newArea();
    TestGameModule::setActiveModuleArea(game, area);
    auto module = game.module();
    ASSERT_TRUE(module);

    const glm::vec3 defaultPosition(101.0f, 102.0f, 103.0f);
    const float defaultFacing = 1.25f;
    addEntryWaypoint(game, area, "from_106per2", {-20.45f, 62.86f, 11.89f}, 0.25f);
    addEntryWaypoint(game, area, "from_103per2", {-33.20f, 73.82f, 0.85f}, 0.5f);
    addEntryWaypoint(game, area, "same_case", {4.0f, 5.0f, 6.0f}, 0.75f);
    addEntryWaypoint(game, area, "My_Entry", {7.0f, 8.0f, 9.0f}, 1.0f);
    addEntryWaypoint(game, area, "FROM15", {10.0f, 11.0f, 12.0f}, 1.125f);

    auto into103 = TestGameModule::resolveModuleEntry(
        *module, "From_106PER2", defaultPosition, defaultFacing);
    EXPECT_EQ(into103.first, glm::vec3(-20.45f, 62.86f, 11.89f));
    EXPECT_FLOAT_EQ(into103.second, 0.25f);

    auto into106 = TestGameModule::resolveModuleEntry(
        *module, "FROM_103PER2", defaultPosition, defaultFacing);
    EXPECT_EQ(into106.first, glm::vec3(-33.20f, 73.82f, 0.85f));
    EXPECT_FLOAT_EQ(into106.second, 0.5f);

    auto sameCase = TestGameModule::resolveModuleEntry(
        *module, "same_case", defaultPosition, defaultFacing);
    EXPECT_EQ(sameCase.first, glm::vec3(4.0f, 5.0f, 6.0f));

    auto modCase = TestGameModule::resolveModuleEntry(
        *module, "my_entry", defaultPosition, defaultFacing);
    EXPECT_EQ(modCase.first, glm::vec3(7.0f, 8.0f, 9.0f));

    auto k1Case = TestGameModule::resolveModuleEntry(
        *module, "from15", defaultPosition, defaultFacing);
    EXPECT_EQ(k1Case.first, glm::vec3(10.0f, 11.0f, 12.0f));

    auto absent = TestGameModule::resolveModuleEntry(
        *module, "genuinely_absent", defaultPosition, defaultFacing);
    EXPECT_EQ(absent.first, defaultPosition);
    EXPECT_FLOAT_EQ(absent.second, defaultFacing);

    // Another kind of object with the tag, though first, is no entry.
    auto namesake = game.newPlaceable();
    namesake->setTag("entryfoo");
    namesake->setPosition(glm::vec3(7.0f, 8.0f, 9.0f));
    area->add(namesake);
    addEntryWaypoint(game, area, "EntryFoo", {1.0f, 2.0f, 3.0f});
    addEntryWaypoint(game, area, "entryfoo", {4.0f, 5.0f, 6.0f});

    auto resolved = TestGameModule::resolveModuleEntry(
        *module, "ENTRYFOO", defaultPosition, defaultFacing);
    EXPECT_EQ(resolved.first, glm::vec3(1.0f, 2.0f, 3.0f));

    // An object of the tag with no waypoint of it is no entry either.
    auto lone = game.newPlaceable();
    lone->setTag("loneplaceable");
    lone->setPosition(glm::vec3(7.0f, 8.0f, 9.0f));
    area->add(lone);
    EXPECT_EQ(TestGameModule::resolveModuleEntry(*module, "loneplaceable", defaultPosition, defaultFacing).first,
              defaultPosition);
}

TEST(LinkedDoorTransition, should_reject_unlinked_unsupported_or_incomplete_metadata) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto area = game.newArea();
    auto unlinkedDoor = makeTransitionDoor(game, engine, 0);
    auto unsupportedDoor = makeTransitionDoor(game, engine, 3);
    auto missingModuleDoor = makeTransitionDoor(game, engine, 1, "", "destination_waypoint");
    auto missingTargetDoor = makeTransitionDoor(game, engine, 2, "destination_module", "");

    area->add(unlinkedDoor);
    area->add(unsupportedDoor);
    area->add(missingModuleDoor);
    area->add(missingTargetDoor);
    unlinkedDoor->open();

    EXPECT_TRUE(area->getObjectsByType(ObjectType::Trigger).empty());
}

// The Dune Sea's border triggers wrap two edges of the map in one outline, and
// the ground between the arms is no part of them.
TEST(TriggerOutline, the_ground_between_the_arms_of_a_bent_trigger_is_outside_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    std::vector<std::shared_ptr<Gff>> geometry;
    for (const auto &point : std::vector<glm::vec2> {
             {0.0f, 0.0f}, {10.0f, 0.0f}, {10.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 10.0f}, {0.0f, 10.0f}}) {
        geometry.push_back(Gff::Builder()
                               .field(Gff::Field::newFloat("PointX", point.x))
                               .field(Gff::Field::newFloat("PointY", point.y))
                               .field(Gff::Field::newFloat("PointZ", 0.0f))
                               .build());
    }
    auto trigger = game.newTrigger();
    trigger->deserialize(*Gff::Builder()
                              .field(Gff::Field::newInt("Type", 0))
                              .field(Gff::Field::newList("Geometry", std::move(geometry)))
                              .build(),
                         SerializedIdentityContext::templateResource());
    const glm::vec3 origin {100.0f, 50.0f, 0.0f};
    trigger->setPosition(origin);

    EXPECT_TRUE(trigger->isIn(origin + glm::vec3(8.0f, 0.5f, 0.0f)));
    EXPECT_TRUE(trigger->isIn(origin + glm::vec3(0.5f, 8.0f, 0.0f)));
    EXPECT_TRUE(trigger->isIn(origin + glm::vec3(0.5f, 0.5f, 0.0f)));
    EXPECT_FALSE(trigger->isIn(origin + glm::vec3(2.0f, 2.0f, 0.0f)));
    EXPECT_FALSE(trigger->isIn(origin + glm::vec3(3.0f, 3.0f, 0.0f)));
    EXPECT_FALSE(trigger->isIn(origin + glm::vec3(-0.5f, 0.5f, 0.0f)));
}

TEST(LinkedDoorTransition, should_preserve_reusable_authored_type1_trigger_lifecycle) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    game.initLocalServices();
    testSceneGraph(engine);
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    auto onEnter = makeStartNewModuleScript("script_module", "script_waypoint");
    EXPECT_CALL(engine.resourceModule().scripts(), get("override_transition"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(onEnter));
    auto gff = makeTransitionTriggerGff(
        "authored_module",
        "authored_waypoint",
        "override_transition");
    auto trigger = game.newTrigger();
    trigger->deserialize(*gff, SerializedIdentityContext::templateResource());
    auto area = game.newArea();
    // Setting off a transition halts the player, so the module has one.
    area->initCameras(glm::vec3(0.0f), 0.0f);
    // The subject here is the trigger's own enter/exit/re-enter lifecycle, so
    // the mover is the party leader, who may activate a module transition.
    auto leader = makeMovingCreature(game, engine);
    leader->setPosition(glm::vec3(0.0f, -2.0f, 0.0f));
    game.party().addMember(kNpcPlayer, leader);
    game.party().setPlayer(leader);
    game.party().setActualPlayer(leader);
    area->add(trigger);
    area->add(leader);
    TestGameModule::setActiveModuleArea(game, area);
    TestGameModule::loadModulePlayer(*game.module());

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, 1.0f), false, 1.25f));
    EXPECT_TRUE(trigger->isTenant(leader));
    TestGameModule::advanceWorldTime(game, 0.5f);
    game.module()->dispatchDueSavedEvents();
    EXPECT_EQ(
        scheduledTransition(engine, game),
        std::make_pair(std::string("authored_module"), std::string("authored_waypoint")));

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, 1.0f), false, 2.0f));
    trigger->update(0.0f);
    EXPECT_FALSE(trigger->isTenant(leader));

    ASSERT_TRUE(area->moveCreature(leader, glm::vec2(0.0f, -1.0f), false, 0.5f));
    EXPECT_TRUE(trigger->isTenant(leader));
}

namespace {

// A door model has the three resting poses and an opening and a closing for
// each side. The resting poses are zero length in the shipped models;
// makeAnimation gives each a length of one second, which is what lets the
// transitions be stepped.
struct DoorAnimations {
    bool opening {true};
    bool closing {true};
};

std::shared_ptr<graphics::Model> makeDoorModel(DoorAnimations present) {
    std::vector<std::shared_ptr<graphics::Animation>> animations {
        makeAnimation("closed"),
        makeAnimation("opened1"),
        makeAnimation("opened2")};
    if (present.opening) {
        animations.push_back(makeAnimation("opening1"));
        animations.push_back(makeAnimation("opening2"));
    }
    if (present.closing) {
        animations.push_back(makeAnimation("closing1"));
        animations.push_back(makeAnimation("closing2"));
    }
    return makeModel("testdoor", std::move(animations));
}

// A door with a live model and all three walkmeshes, authored into the given
// resting state.
std::shared_ptr<Door> makeLifecycleDoor(
    Game &game,
    TestEngine &engine,
    int openState,
    DoorAnimations present = DoorAnimations()) {

    testSceneGraph(engine);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get("testdoor"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorModel(present)));
    for (auto suffix : {"testdoor0", "testdoor1", "testdoor2"}) {
        EXPECT_CALL(engine.resourceModule().walkmeshes(), get(suffix, ResType::Dwk))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeDoorWalkmesh()));
    }

    // The swings are animations.2da rows 334-337.
    auto &animations = static_cast<MockAnimations &>(engine.services().game.animations);
    ON_CALL(animations, getNameById(334)).WillByDefault(Return("opening1"));
    ON_CALL(animations, getNameById(335)).WillByDefault(Return("opening2"));
    ON_CALL(animations, getNameById(336)).WillByDefault(Return("closing1"));
    ON_CALL(animations, getNameById(337)).WillByDefault(Return("closing2"));

    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newByte("OpenState", static_cast<uint8_t>(openState)))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

std::string doorPose(const Door &door) {
    auto model = std::static_pointer_cast<scene::ModelSceneNode>(door.sceneNode());
    return model ? model->activeAnimationName() : std::string();
}

// One frame, in the order Game::update runs them: objects first, then the scene
// graph advances model animations. A door therefore notices that a transition
// animation finished on the frame after it actually did.
void stepDoor(Door &door, float dt) {
    door.update(dt);
    auto model = std::static_pointer_cast<scene::ModelSceneNode>(door.sceneNode());
    if (model) {
        model->update(dt);
    }
}

// The doorway is obstructed exactly when the closed walkmesh is live.
bool doorwayBlocks(const Door &door) {
    return door.walkmeshClosed() && door.walkmeshClosed()->isEnabled();
}

} // namespace

// A. A door authored closed keeps loading closed and blocking.
TEST(DoorLifecycle, should_load_an_authored_closed_door_closed_and_blocking) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("closed", doorPose(*door));
}

// A static door of a type the table marks as busted stands broken, and blocks
// the way as the closed door it is.
TEST(DoorLifecycle, should_show_a_static_door_of_a_busted_type_as_broken) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    makeLifecycleDoor(game, engine, /*openState=*/0); // serves what a door reads
    TwoDA::Builder types;
    types.columns({"modelname", "staticanim"});
    types.row({"", ""});
    types.row({"testdoor", "busted"});
    types.row({"testdoor", ""});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(types.build())));
    EXPECT_CALL(engine.resourceModule().models(), get("testdoor"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeModel("testdoor", {makeAnimation("closed"), makeAnimation("busted")})));
    auto &animations = static_cast<MockAnimations &>(engine.services().game.animations);
    ON_CALL(animations, getNameById(366)).WillByDefault(Return("busted"));
    const auto loadDoor = [&game](int type, bool isStatic) {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newByte("GenericType", type))
                       .field(Gff::Field::newByte("Static", isStatic ? 1 : 0))
                       .build();
        auto door = game.newDoor();
        door->deserialize(*gff, SerializedIdentityContext::templateResource());
        return door;
    };

    const auto busted = loadDoor(1, true);
    EXPECT_EQ("busted", doorPose(*busted));
    EXPECT_TRUE(doorwayBlocks(*busted));
    EXPECT_EQ("closed", doorPose(*loadDoor(1, false))) << "one that opens";
    EXPECT_EQ("closed", doorPose(*loadDoor(2, true))) << "one of another type";
}

// B. A door authored open loads open, non-blocking, and already in its opened
// pose - not sitting shut, and not replaying an opening it finished offscreen.
TEST(DoorLifecycle, should_load_an_authored_open1_door_open_and_passable) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    EXPECT_EQ(DoorState::Opened1, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened1", doorPose(*door));
}

// The second open side is a distinct pose and a distinct walkmesh, so it must
// not be folded into the first. K2 101PER PERDoor105 is authored this way.
TEST(DoorLifecycle, should_load_an_authored_open2_door_on_its_second_side) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/2);

    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

TEST(DoorLifecycle, should_treat_an_unsupported_authored_open_state_as_closed) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto door = makeLifecycleDoor(game, engine, /*openState=*/7);

    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_TRUE(doorwayBlocks(*door));
}

TEST(DoorLifecycle, an_opening_door_stops_blocking_at_the_event_of_its_swing) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);
    door->open();
    ASSERT_TRUE(doorwayBlocks(*door));

    door->onEventSignalled("door");

    EXPECT_FALSE(doorwayBlocks(*door));
}

// B. Keep the closed walkmesh active until the opening animation completes.
TEST(DoorLifecycle, should_keep_blocking_the_doorway_until_the_open_completes) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);
    ASSERT_TRUE(doorwayBlocks(*door));

    door->open();

    // The opening has begun. The door is on its way, but it has not arrived,
    // so it is still standing where it was and still obstructs the doorway.
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(door->isOpening());
    EXPECT_EQ("opening2", doorPose(*door));
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->walkmeshOpen2()->isEnabled());

    // Part way through the opening animation: still blocking. The animation is
    // one second long, so these steps stay well inside it.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isOpening());
    EXPECT_FALSE(door->isOpen());
    EXPECT_TRUE(doorwayBlocks(*door));

    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isOpening());
    EXPECT_TRUE(doorwayBlocks(*door));

    // The step that carries the animation to its end. The door is still
    // blocking on this frame, because it polls before the model advances.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(doorwayBlocks(*door));

    // Now the door observes the finished animation and the doorway opens up.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isOpening());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_EQ("opened2", doorPose(*door));
}

// C. The mirror image. A door that is swinging shut has not sealed the doorway
// yet, which is what lets K2 103PER close TO102PER behind a walking player.
TEST(DoorLifecycle, should_not_block_the_doorway_until_the_close_completes) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    door->close();

    // The close has begun, but somebody in the doorway is not sealed in: the
    // door is still standing open until the animation says otherwise.
    EXPECT_EQ(DoorState::Opened1, door->state());
    EXPECT_TRUE(door->isOpen());
    EXPECT_TRUE(door->isClosing());
    EXPECT_EQ("closing1", doorPose(*door));
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->walkmeshOpen1()->isEnabled());

    // Part way through the closing animation: still passable.
    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isClosing());
    EXPECT_FALSE(doorwayBlocks(*door));

    stepDoor(*door, 0.4f);
    EXPECT_TRUE(door->isClosing());
    EXPECT_FALSE(doorwayBlocks(*door));

    // The step that carries the animation to its end.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(doorwayBlocks(*door));

    // Now the door observes the finished animation and the doorway goes solid.
    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->walkmeshOpen1()->isEnabled());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

// D. Closing part way through an opening. The close waits for the opening to
// play out and then swings shut with closing2; the superseded opening never
// hands the doorway over.
TEST(DoorLifecycle, should_discard_a_pending_open_when_the_door_closes_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    door->open();
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isOpening());

    door->close();
    EXPECT_FALSE(door->isOpening());
    EXPECT_TRUE(door->isClosing());
    EXPECT_EQ("opening2", doorPose(*door));
    EXPECT_TRUE(doorwayBlocks(*door));

    // Through the end of the opening and the whole close. The doorway is
    // never handed over at any point.
    for (int i = 0; i < 6; ++i) {
        stepDoor(*door, 0.4f);
        EXPECT_TRUE(doorwayBlocks(*door)) << "step " << i;
        EXPECT_FALSE(door->isOpen()) << "step " << i;
        if (i == 2) {
            EXPECT_EQ("closing2", doorPose(*door));
        }
    }

    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

// E. Reopening part way through a close. The opening waits for the close to
// play out, and the door then stands open to the new side; the superseded
// close never seals the doorway.
TEST(DoorLifecycle, should_discard_a_pending_close_when_the_door_reopens) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);

    door->close();
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isClosing());

    door->open();
    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(door->isOpening());
    EXPECT_EQ("closing1", doorPose(*door));
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());

    // Through the end of the close and the whole opening. The doorway is
    // never sealed at any point.
    for (int i = 0; i < 6; ++i) {
        stepDoor(*door, 0.4f);
        EXPECT_FALSE(doorwayBlocks(*door)) << "step " << i;
        EXPECT_TRUE(door->isOpen()) << "step " << i;
        if (i == 2) {
            EXPECT_EQ("opening2", doorPose(*door));
            EXPECT_EQ(DoorState::Opened2, door->state());
        }
    }

    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

// F. A door with nothing to animate has to arrive anyway, in both directions.
TEST(DoorLifecycle, should_open_immediately_when_there_is_no_opening_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0, DoorAnimations {false, true});
    ASSERT_TRUE(doorwayBlocks(*door));

    door->open();

    EXPECT_FALSE(door->isOpening());
    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_EQ("opened2", doorPose(*door));
}

TEST(DoorLifecycle, should_block_immediately_when_there_is_no_closing_animation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1, DoorAnimations {true, false});
    ASSERT_FALSE(doorwayBlocks(*door));

    door->close();

    EXPECT_FALSE(door->isClosing());
    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ("closed", doorPose(*door));
}

// G. Repeated commands are stable, and in particular never invert collision for
// a frame on their way to the state the door is already in.
TEST(DoorLifecycle, should_keep_a_closed_door_blocking_when_closed_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/1);
    door->close();
    stepDoor(*door, 1.5f);
    stepDoor(*door, 0.1f);
    ASSERT_TRUE(doorwayBlocks(*door));

    door->close();
    EXPECT_TRUE(doorwayBlocks(*door));
    stepDoor(*door, 0.1f);

    EXPECT_TRUE(doorwayBlocks(*door));
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Closed, door->state());
    EXPECT_EQ("closed", doorPose(*door));
}

TEST(DoorLifecycle, should_keep_an_open_door_passable_when_opened_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/2);
    ASSERT_FALSE(doorwayBlocks(*door));

    // With no opener the door opens to its second side, where it already is.
    door->open();
    EXPECT_FALSE(doorwayBlocks(*door));
    stepDoor(*door, 0.1f);

    EXPECT_FALSE(doorwayBlocks(*door));
    EXPECT_TRUE(door->isOpen());
    EXPECT_EQ(DoorTransition::None, door->transition());
    EXPECT_EQ(DoorState::Opened2, door->state());
    EXPECT_TRUE(door->walkmeshOpen2()->isEnabled());
    EXPECT_EQ("opened2", doorPose(*door));
}

// Opening an already opening door must not rewind the leaf, which would push
// the moment the doorway frees up further and further out under a click spam.
TEST(DoorLifecycle, should_not_restart_an_opening_that_is_already_running) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);

    door->open();
    stepDoor(*door, 0.4f);
    door->open();
    ASSERT_TRUE(door->isOpening());

    // Three more steps carry the original animation past its one second and let
    // the door observe it. A restart would need a fourth.
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);

    EXPECT_FALSE(door->isOpening());
    EXPECT_TRUE(door->isOpen());
    EXPECT_FALSE(doorwayBlocks(*door));
}

// A door that is opening is on its way out of reach, so it must not be offered
// for interaction again while it swings.
TEST(DoorLifecycle, should_not_offer_an_opening_door_for_interaction) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto door = makeLifecycleDoor(game, engine, /*openState=*/0);
    ASSERT_TRUE(door->isSelectable());

    door->open();
    EXPECT_FALSE(door->isSelectable());

    stepDoor(*door, 0.4f);
    EXPECT_FALSE(door->isSelectable());

    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    stepDoor(*door, 0.4f);
    ASSERT_TRUE(door->isOpen());
    EXPECT_FALSE(door->isSelectable());
}

TEST(Party, should_award_xp_to_pool_and_sync_current_members) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().awardXP(100, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(companion->xp(), 100);
    EXPECT_EQ(
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount,
        100);
}
TEST(Party, should_set_xp_pool_and_sync_current_members) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().setXP(250);

    EXPECT_EQ(game.party().xp(), 250);
    EXPECT_EQ(player->xp(), 250);
    EXPECT_EQ(companion->xp(), 250);
}
TEST(Party, should_reset_xp_pool_to_fresh_game_baseline) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto previousPlayer = game.newCreature();
    game.party().addMember(kNpcPlayer, previousPlayer);
    game.party().setPlayer(previousPlayer);
    game.party().setXP(5000);

    game.party().reset();

    EXPECT_EQ(game.party().xp(), 0);
    EXPECT_TRUE(game.party().isEmpty());

    auto newPlayer = game.newCreature();
    game.party().addMember(kNpcPlayer, newPlayer);
    game.party().setPlayer(newPlayer);

    EXPECT_EQ(newPlayer->xp(), 0);
}
TEST(Party, should_restore_saved_pool_after_reset_and_sync_late_member) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.party().setXP(5000);
    game.party().reset();

    // deserializeParty adds the player before applying PT_XP_POOL through setXP.
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setXP(750);

    // A companion brought into the world catches up before it joins.
    auto lateCompanion = game.newCreature();
    game.party().addAvailableMember(0, lateCompanion);
    game.party().catchUpExperience(0, *lateCompanion);
    game.party().addMember(0, lateCompanion);

    EXPECT_EQ(game.party().xp(), 750);
    EXPECT_EQ(player->xp(), 750);
    EXPECT_EQ(lateCompanion->xp(), 750);
}
TEST(Party, should_sync_member_added_after_xp_gain) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(100, XPSource::Combat);

    auto latecomer = game.newCreature();
    game.party().addAvailableMember(0, latecomer);
    game.party().addMember(0, latecomer);
    // Joining alone gives no experience; being brought into the world does.
    EXPECT_EQ(latecomer->xp(), 0);
    game.party().catchUpExperience(0, *latecomer);

    EXPECT_EQ(latecomer->xp(), 100);
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}
TEST(Party, should_keep_non_party_creature_xp_local) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto thug = game.newCreature();
    thug->giveXP(50);
    game.party().awardXP(100, XPSource::Combat);

    EXPECT_EQ(thug->xp(), 50);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

// A KotOR save does not mark the player character as player-created.
TEST(Party, player_character_following_a_companion_does_not_level_up_by_itself) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.setAutoLevelUpNPCs(true);
    VitalityTestClass soldier(10);
    auto player = game.newCreature();
    player->attributes().addClassLevels(soldier.clazz.get(), 1);
    auto companion = game.newCreature();
    game.party().setPlayer(player);
    // The first to join leads.
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    game.party().addMember(kNpcPlayer, player);
    player->setCurrentHitPoints(10);
    player->setXP(1000);
    ASSERT_EQ(companion, game.party().getLeader());
    ASSERT_FALSE(player->isPlayerCreated());
    ASSERT_TRUE(player->isLevelUpPending());

    game.party().levelUpFollowersByThemselves();

    EXPECT_EQ(1, player->attributes().getAggregateLevel());
}

TEST(Party, tsl_companion_starts_at_its_levels_experience_and_gets_the_mentors_bonus) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    VitalityTestClass soldier(10);
    auto player = game.newCreature();
    auto companion = game.newCreature();
    companion->attributes().addClassLevels(soldier.clazz.get(), 6);
    companion->attributes().addFeat(FeatType::Mentor);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setXP(10000);

    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    EXPECT_EQ(15000, companion->xp());

    // A mentor of level 6 adds 3%.
    EXPECT_EQ(103, game.party().awardXP(100, XPSource::Plot));
    // The pool takes the award with the bonus.
    EXPECT_EQ(10103, game.party().xp());
    EXPECT_EQ(10103, player->xp());
    EXPECT_EQ(15103, companion->xp());
    EXPECT_EQ(103, game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

// The companion's own alignment is balanced and its influence starts at 50.
TEST(Party, tsl_companion_follows_the_player_characters_lasting_charisma) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("influence")))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(TwoDA::Builder()
                                                         .columns({"tag", "baseinfluence"})
                                                         .row({"atton", "50"})
                                                         .build())));
    game.party().init();
    auto player = game.newCreature();
    player->setPlayerCreated(true);
    player->setGoodEvil(50);
    player->attributes().setAbilityScore(Ability::Charisma, 10);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    auto companion = game.newCreature();
    companion->setTag("atton");
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    companion->moveAlignmentTo(50);
    player->modifyAlignment(25, false);
    EXPECT_EQ(50, game.party().influence(0));
    EXPECT_EQ(50, companion->goodEvil());

    // Four of Charisma modifier count as 12 of influence.
    player->attributes().setAbilityScore(Ability::Charisma, 18);
    game.party().updateCompanionInfluence();
    EXPECT_EQ(56, companion->goodEvil());

    // The effect is refused by a character that is down.
    player->setCurrentHitPoints(10);
    ASSERT_TRUE(player->applyEffect(game.newEffect<AbilityIncreaseEffect>(Ability::Charisma, 4), DurationType::Temporary, 30.0f));
    game.party().updateCompanionInfluence();
    companion->recomputeInfluenceAlignment();
    EXPECT_EQ(56, companion->goodEvil());
}

TEST(XPStatusSummary, should_accumulate_each_positive_party_award_once) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    game.party().awardXP(100, XPSource::Plot);
    game.party().awardXP(250, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 350);
    EXPECT_EQ(player->xp(), 350);
    EXPECT_EQ(companion->xp(), 350);
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(plotXP.amount, 350);
    EXPECT_EQ(game.statusSummary().pending().activeCategories().size(), 1u);
}

TEST(XPStatusSummary, should_preserve_zero_award_synchronization_without_notifying) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().setXP(100);

    game.party().awardXP(0, XPSource::Plot);

    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, should_ignore_negative_awards_without_notification) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    game.party().setXP(100);

    game.party().awardXP(-25, XPSource::Plot);

    // Awards of 0 or less are ignored.
    EXPECT_EQ(game.party().xp(), 100);
    EXPECT_EQ(player->xp(), 100);
    EXPECT_EQ(companion->xp(), 100);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, should_not_notify_when_party_pool_is_set_directly) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().setXP(350);

    EXPECT_EQ(game.party().xp(), 350);
    EXPECT_EQ(player->xp(), 350);
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, combat_source_updates_pool_without_plot_notification) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(200, XPSource::Combat);

    EXPECT_EQ(200, game.party().xp());
    EXPECT_EQ(200, player->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(XPStatusSummary, console_source_intentionally_uses_plot_presentation) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.party().awardXP(100, XPSource::Console);

    EXPECT_EQ(100, game.party().xp());
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(100, plotXP.amount);
}

TEST(ScriptedPlotXP, give_plot_xp_is_registered_for_k1_and_k2) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1Routines(GameID::KotOR, &game, &engine.services());
    Routines k2Routines(GameID::TSL, &game, &engine.services());

    k1Routines.init();
    k2Routines.init();

    EXPECT_EQ(714, k1Routines.getIndexByName("GivePlotXP"));
    EXPECT_EQ(714, k2Routines.getIndexByName("GivePlotXP"));
    EXPECT_EQ("GivePlotXP", k1Routines.get(714).name());
    EXPECT_EQ("GivePlotXP", k2Routines.get(714).name());
}

TEST(ScriptedPlotXP, give_plot_xp_resolves_label_case_insensitively_and_awards_percentage) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(714).invoke(
        {script::Variable::ofString("EXPLICIT_PLOT"), script::Variable::ofInt(20)},
        execution);

    EXPECT_EQ(100, game.party().xp());
    EXPECT_EQ(100, player->xp());
    const auto &plotXP = game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP);
    EXPECT_TRUE(plotXP.active);
    EXPECT_EQ(100, plotXP.amount);
}

TEST(ScriptedPlotXP, give_xp_to_active_party_creature_is_a_plot_award) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(393).invoke(
        {script::Variable::ofObject(player->id()), script::Variable::ofInt(75)},
        execution);

    EXPECT_EQ(75, game.party().xp());
    EXPECT_EQ(
        75,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(ScriptedPlotXP, missing_plot_and_zero_percentage_do_not_notify) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    game.awardPlotXP("missing_plot", 100);
    game.awardPlotXP("explicit_plot", 0);
    game.awardPlotXPByIndex(-1, 0.5f);

    EXPECT_EQ(0, game.party().xp());
    EXPECT_EQ(0, player->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(ScriptedPlotXP, journal_dialogue_and_explicit_contributions_accumulate_in_one_pending_row) {
    TestEngine &engine = testEngine();
    StubConsole console;
    EXPECT_CALL(engine.resourceModule().gffs(), get("global", ResType::Jrl))
        .WillOnce(Return(makeJournalWithPlotXP()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    TestConversation conversation(game, engine.services());
    Dialog::EntryReply node;
    node.quest = "journal_plot";
    node.questEntry = 70;
    node.plotIndex = 1;
    node.plotXPPercentage = 0.15f;

    conversation.applyStatusSummaryEntriesForTest(node);
    game.awardPlotXP("explicit_plot", 20);

    EXPECT_EQ(450, game.party().xp());
    EXPECT_EQ(450, player->xp());
    const auto active = game.statusSummary().pending().activeCategories();
    EXPECT_EQ(
        active,
        (std::vector<StatusSummaryCategory> {
            StatusSummaryCategory::Journal,
            StatusSummaryCategory::PlotXP}));
    EXPECT_EQ(
        450,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(ScriptedPlotXP, rejected_duplicate_journal_entry_does_not_award_again) {
    TestEngine &engine = testEngine();
    StubConsole console;
    EXPECT_CALL(engine.resourceModule().gffs(), get("global", ResType::Jrl))
        .WillOnce(Return(makeJournalWithPlotXP()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("plot"))
        .WillOnce(Return(makePlotTable()));
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    game.journal().init();
    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    EXPECT_TRUE(game.journal().addEntry("journal_plot", 70));
    EXPECT_FALSE(game.journal().addEntry("journal_plot", 70));

    EXPECT_EQ(200, game.party().xp());
    EXPECT_EQ(
        200,
        game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP).amount);
}

TEST(AddMultiClass, k1_class_starts_at_level_zero_and_the_party_shares_the_experience_to_the_next_level) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    // Game::init reads npc.2da's experience shares; these tests skip it.
    game.party().init();
    VitalityTestClass soldier(10);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediGuardian))
        .WillOnce(Return(guardian.clazz));
    auto player = game.newCreature();
    // Neutral creatures: no Pure Good or Evil powers are applied.
    player->setGoodEvil(50);
    player->attributes().addClassLevels(soldier.clazz.get(), 3);
    // Level 3 with enough experience for level 4: the next level counted is 5.
    player->setXP(7000);
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);
    Routines routines(GameID::KotOR, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediGuardian)),
         script::Variable::ofObject(player->id())},
        execution);

    const auto &classes = player->attributes().classLevels();
    ASSERT_EQ(2u, classes.size());
    EXPECT_EQ(ClassType::Soldier, classes[0].first->type());
    EXPECT_EQ(3, classes[0].second);
    EXPECT_EQ(ClassType::JediGuardian, classes[1].first->type());
    EXPECT_EQ(0, classes[1].second);
    EXPECT_EQ(3000, game.party().xp());
    EXPECT_EQ(10000, player->xp());
    EXPECT_EQ(3000, companion->xp());
    EXPECT_TRUE(game.statusSummary().pending().empty());
}

TEST(AddMultiClass, tsl_companion_takes_the_experience_alone_and_the_player_counts_from_its_levels) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass scoundrel(6, ClassType::Scoundrel);
    VitalityTestClass sentinel(8, ClassType::JediSentinel);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    VitalityTestClass weaponMaster(10, ClassType::JediWeaponMaster);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediSentinel))
        .WillOnce(Return(sentinel.clazz));
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::JediWeaponMaster))
        .WillOnce(Return(weaponMaster.clazz));
    auto player = game.newCreature();
    // Neutral creatures: no Pure Good or Evil powers are applied.
    player->setGoodEvil(50);
    player->setPlayerCreated(true);
    player->attributes().addClassLevels(guardian.clazz.get(), 3);
    // Past the experience level 4 needs: nothing is awarded.
    player->setXP(7000);
    auto companion = game.newCreature();
    companion->setGoodEvil(50);
    companion->attributes().addClassLevels(scoundrel.clazz.get(), 2);
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(1, companion);
    game.party().addMember(1, companion);
    companion->setXP(1500);
    companion->setJoiningXP(200);
    Routines routines(GameID::TSL, &game, &engine.services());
    routines.init();
    script::ExecutionContext execution;

    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediSentinel)),
         script::Variable::ofObject(companion->id())},
        execution);
    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediWeaponMaster)),
         script::Variable::ofObject(player->id())},
        execution);
    // A third class is not taken.
    routines.get(389).invoke(
        {script::Variable::ofInt(static_cast<int>(ClassType::JediMaster)),
         script::Variable::ofObject(player->id())},
        execution);

    ASSERT_EQ(2u, companion->attributes().classLevels().size());
    EXPECT_EQ(ClassType::JediSentinel, companion->attributes().classLevels()[1].first->type());
    EXPECT_EQ(0, companion->attributes().classLevels()[1].second);
    EXPECT_EQ(3000, companion->xp());
    EXPECT_EQ(1700, companion->joiningXP());
    const auto &playerClasses = player->attributes().classLevels();
    ASSERT_EQ(2u, playerClasses.size());
    EXPECT_EQ(ClassType::JediGuardian, playerClasses[0].first->type());
    EXPECT_EQ(3, playerClasses[0].second);
    EXPECT_EQ(ClassType::JediWeaponMaster, playerClasses[1].first->type());
    EXPECT_EQ(0, playerClasses[1].second);
    EXPECT_EQ(7000, player->xp());
    EXPECT_EQ(0, game.party().xp());
}

TEST(AddMultiClass, classes_without_levels_add_no_bonus) {
    VitalityTestClass soldier(10);
    VitalityTestClass scout(8, ClassType::Scout);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    CreatureAttributes attributes;

    attributes.addClassLevels(soldier.clazz.get(), 0);
    attributes.addClassLevels(scout.clazz.get(), 0);
    attributes.addClassLevels(guardian.clazz.get(), 0);

    EXPECT_EQ(3u, attributes.classLevels().size());
    EXPECT_EQ(0, attributes.getAggregateLevel());
    EXPECT_EQ(0, attributes.getAggregateAttackBonus());
    EXPECT_EQ(0, attributes.getAggregateDefenseBonus(false));
    EXPECT_EQ(0, attributes.getAggregateDefenseBonus(true));
    const SavingThrows saves = attributes.getAggregateSavingThrows();
    EXPECT_EQ(0, saves.fortitude);
    EXPECT_EQ(0, saves.reflex);
    EXPECT_EQ(0, saves.will);
}

TEST(AddMultiClass, a_third_class_casts_a_power_for_a_script) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    VitalityTestClass scout(8, ClassType::Scout);
    VitalityTestClass guardian(10, ClassType::JediGuardian);
    auto creature = game.newCreature();
    creature->attributes().addClassLevels(soldier.clazz.get(), 1);
    creature->attributes().addClassLevels(scout.clazz.get(), 1);
    creature->attributes().addClassLevels(guardian.clazz.get(), 1);
    Spell spell;
    spell.type = static_cast<SpellType>(9);
    spell.classLevelRequirements[ClassType::JediGuardian] = 1;

    const auto selection = scriptCastingSource(*creature, spell);

    ASSERT_TRUE(selection.has_value());
    EXPECT_EQ(2, selection->classIndex);
}

TEST(SpellProjectileTime, close_projectiles_never_hang_in_the_air) {
    Spell spell;
    spell.projectile = true;
    const auto timeTo = [&spell](float distance) {
        return spellProjectileTimeMilliseconds(spell, glm::vec3(0.0f), glm::vec3(distance, 0.0f, 0.0f), ProjectilePathType::Default);
    };

    EXPECT_EQ(1u, timeTo(0.0f));
    EXPECT_EQ(250u, timeTo(0.5f));
    EXPECT_EQ(375u, timeTo(0.75f));
    EXPECT_EQ(500u, timeTo(1.0f));
}

TEST(XPStatusSummary, should_format_plot_xp_text_and_leave_token_zero_set) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);
    StatusSummaryEntry entry;
    entry.active = true;
    entry.amount = 350;
    game.setCustomToken(0, "existing");
    EXPECT_CALL(engine.resourceModule().strings(), getText(42438))
        .Times(AnyNumber())
        .WillRepeatedly(Return("Experience: <CUSTOM0>"));

    EXPECT_EQ(
        summary.formatDescription(
            StatusSummaryCategory::PlotXP,
            entry,
            "Experience: <CUSTOM0>"),
        "Experience: 350");
    EXPECT_EQ(game.substituteCustomTokens("<CUSTOM0>"), "350");
}

TEST(XPStatusSummary, cached_gui_preserves_text_across_retirement_and_load_publication) {
    TestEngine engine;
    engine.init();
    EXPECT_CALL(engine.resourceModule().strings(), getText(42438))
        .Times(AnyNumber())
        .WillRepeatedly(Return("Experience: <CUSTOM0>"));
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<gui::MockGUI> gui;
    auto description = std::make_shared<gui::Label>(
        gui,
        engine.services().scene.graphs,
        engine.services().graphics,
        engine.services().resource);
    description->setTextMessage("Experience: <CUSTOM0>");

    game.submitStatusSummary(StatusSummaryCategory::PlotXP, 350);
    TestStatusSummary newGameSummary(game, engine.services(), game.statusSummary());
    newGameSummary.captureDescription(StatusSummaryCategory::PlotXP, description);
    EXPECT_EQ(
        "Experience: 350",
        newGameSummary.formatCapturedDescription(
            StatusSummaryCategory::PlotXP,
            game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP)));

    newGameSummary.reset();
    EXPECT_EQ("Experience: <CUSTOM0>", description->text().text);

    game.statusSummary().reset();
    game.submitStatusSummary(StatusSummaryCategory::PlotXP, 350);
    TestStatusSummary loadedGameSummary(game, engine.services(), game.statusSummary());
    loadedGameSummary.captureDescription(StatusSummaryCategory::PlotXP, description);
    EXPECT_EQ(
        "Experience: 350",
        loadedGameSummary.formatCapturedDescription(
            StatusSummaryCategory::PlotXP,
            game.statusSummary().pending().entry(StatusSummaryCategory::PlotXP)));
}

TEST(XPStatusSummary, should_leave_authored_journal_text_unchanged) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    StatusSummaryAccumulator accumulator;
    TestStatusSummary summary(game, engine.services(), accumulator);

    EXPECT_EQ(
        summary.formatDescription(
            StatusSummaryCategory::Journal,
            StatusSummaryEntry(),
            "Authored Journal Text"),
        "Authored Journal Text");
}

TEST(Party, should_route_item_acquired_by_companion_to_shared_player_inventory) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());

    auto player = game.newCreature();
    auto companion = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);
    game.party().addAvailableMember(0, companion);
    game.party().addMember(0, companion);

    auto receiver = game.party().sharedInventoryReceiver(companion);
    ASSERT_EQ(receiver.get(), player.get());
    receiver->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    ASSERT_EQ(player->items().size(), 1);
    EXPECT_EQ(player->items().front()->tag(), "g_i_datapad001");
    EXPECT_TRUE(companion->items().empty());
}

TEST(Party, should_keep_item_acquired_by_player_in_shared_inventory) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    EXPECT_EQ(game.party().sharedInventoryReceiver(player).get(), player.get());
}

TEST(Party, should_keep_item_acquired_by_non_party_creature_local) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto thug = game.newCreature();
    auto receiver = game.party().sharedInventoryReceiver(thug);
    ASSERT_EQ(receiver.get(), thug.get());
    receiver->addItem(makeItem(game, "g_i_datapad001", 1, 1));

    ASSERT_EQ(thug->items().size(), 1);
    EXPECT_TRUE(player->items().empty());
}

TEST(Party, should_not_share_inventory_of_non_party_placeable) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto player = game.newCreature();
    game.party().addMember(kNpcPlayer, player);
    game.party().setPlayer(player);

    auto footlocker = game.newPlaceable();
    EXPECT_EQ(game.party().sharedInventoryReceiver(footlocker).get(), footlocker.get());
}

TEST(Object, should_restore_saved_appearance_after_unequipping_loaded_disguise) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_))
        .Times(AnyNumber());

    auto creatureGff = Gff::Builder()
                           .field(Gff::Field::newWord("Appearance_Type", 2))
                           .field(Gff::Field::newByte("IsPC", 0))
                           .field(Gff::Field::newShort("HitPoints", 10))
                           .field(Gff::Field::newShort("CurrentHitPoints", 10))
                           .field(Gff::Field::newByte("PM_IsDisguised", 1))
                           .field(Gff::Field::newWord("PM_Appearance", 1))
                           .field(Gff::Field::newList("Equip_ItemList", {makeDisguiseItemGff(2)}))
                           .build();
    auto creature = game.newCreature();
    creature->deserialize(
        *creatureGff, SerializedIdentityContext::templateResource());

    ASSERT_EQ(creature->appearance(), 2);
    auto disguise = creature->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(disguise);

    ASSERT_TRUE(creature->takeEquippedItem(disguise));

    EXPECT_EQ(creature->appearance(), 1);
}

TEST(Reputes, should_use_authored_creature_faction_dispositions) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<MockTwoDAs> twoDas;
    ON_CALL(twoDas, get("repute")).WillByDefault(Return(makeReputeTable()));

    Reputes reputes(twoDas);
    reputes.init();
    // The creature overloads read the service's reputation table; let the
    // service answer from the authored one.
    auto &servicesReputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(servicesReputes, getReputation(_, _))
        .WillByDefault([&reputes](Faction source, Faction target) {
            return reputes.getReputation(source, target);
        });
    ON_CALL(servicesReputes, factionCount()).WillByDefault(Return(reputes.factionCount()));

    auto friendly1 = game.newCreature();
    friendly1->setFaction(Faction::Friendly1);
    auto friendly2 = game.newCreature();
    friendly2->setFaction(Faction::Friendly2);
    auto hostile1 = game.newCreature();
    hostile1->setFaction(Faction::Hostile1);
    auto neutral = game.newCreature();
    neutral->setFaction(Faction::Neutral);

    EXPECT_TRUE(reputes.getIsEnemy(*friendly1, *friendly2));
    EXPECT_TRUE(reputes.getIsEnemy(*friendly2, *friendly1));
    EXPECT_TRUE(reputes.getIsEnemy(*friendly1, *hostile1));
    EXPECT_TRUE(reputes.getIsEnemy(*hostile1, *friendly1));
    EXPECT_FALSE(reputes.getIsEnemy(*friendly1, *neutral));
    EXPECT_FALSE(reputes.getIsEnemy(*neutral, *friendly1));
    EXPECT_TRUE(reputes.getIsNeutral(*friendly1, *neutral));
    EXPECT_TRUE(reputes.getIsNeutral(*neutral, *friendly1));
    // testEngine() is process-global and the default actions above capture
    // this test's table: put the service's default answers back.
    ON_CALL(servicesReputes, getReputation(_, _)).WillByDefault(Return(0));
    ON_CALL(servicesReputes, factionCount()).WillByDefault(Return(0));
}

TEST(AreaReputationSearch, judges_hostility_by_how_the_candidate_regards_the_creature_searched_around) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    testSceneGraph(engine);
    auto area = game.newArea();
    auto searching = game.newCreature();
    searching->setFaction(Faction::Hostile1);
    auto candidate = game.newCreature();
    candidate->setFaction(Faction::Friendly1);
    Area::SearchCriteriaList criterias {
        {CreatureType::Reputation, static_cast<int>(ReputationType::Enemy)}};

    // A search centred on a creature that is not in the area finds nothing.
    area->add(candidate);
    EXPECT_EQ(nullptr, area->getNearestCreature(searching, criterias));

    // The two factions regard each other differently: the candidate's is
    // hostile to the searcher's, the searcher's friendly to the candidate's.
    area->add(searching);
    auto &reputes = static_cast<MockReputes &>(engine.services().game.reputes);
    ON_CALL(reputes, getReputation(Faction::Friendly1, Faction::Hostile1)).WillByDefault(Return(0));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Friendly1)).WillByDefault(Return(100));
    EXPECT_EQ(candidate, area->getNearestCreature(searching, criterias));

    // With the views swapped, the candidate is no enemy.
    ON_CALL(reputes, getReputation(Faction::Friendly1, Faction::Hostile1)).WillByDefault(Return(100));
    ON_CALL(reputes, getReputation(Faction::Hostile1, Faction::Friendly1)).WillByDefault(Return(0));
    EXPECT_EQ(nullptr, area->getNearestCreature(searching, criterias));

    // testEngine() is process-global: put the service's default answer back.
    ON_CALL(reputes, getReputation(_, _)).WillByDefault(Return(0));
}

namespace {

// Script execution counts, keyed by resref. Static so the stub registered on the
// shared scripts mock stays valid past the test that installed it.
std::map<std::string, int> &scriptRunCounts() {
    static std::map<std::string, int> counts;
    return counts;
}

struct BlockedDoorFixtureBase {
    TestEngine &engine;
    StubConsole console;
    Game game;
    std::shared_ptr<Area> area;

    explicit BlockedDoorFixtureBase(GameID gameId = GameID::KotOR) :
        engine(testEngine()),
        game(gameId, "", engine.options(), engine.services(), console) {

        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Creature> addCreature(std::string onBlocked, bool passable = false) {
        auto creature = makeMovingCreature(game, engine, std::move(onBlocked), passable);
        creature->setPosition(glm::vec3(0.0f));
        area->add(creature);
        return creature;
    }

    // Start counting executions of a script. The script itself resolves to
    // nothing, which is enough to observe dispatch.
    void countScriptRuns(const std::string &resRef) {
        scriptRunCounts()[resRef] = 0;
        EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                ++scriptRunCounts()[key];
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }

    int scriptRuns(const std::string &resRef) const {
        return scriptRunCounts()[resRef];
    }
};

struct VisibilityFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    std::shared_ptr<Area> area;
    std::shared_ptr<Creature> observer;
    std::shared_ptr<Creature> target;

    VisibilityFixture() {
        game.initLocalServices();
        testSceneGraph(engine);
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
        observer = makeMovingCreature(game, engine);
        target = makeMovingCreature(game, engine);
        observer->setMaxHitPoints(10);
        observer->setCurrentHitPoints(10);
        target->setMaxHitPoints(10);
        target->setCurrentHitPoints(10);
        observer->setPosition(glm::vec3(0.0f));
        target->setPosition(glm::vec3(1.0f, 0.0f, 0.0f));
        TestGameModule::setPerceptionRanges(*observer, 10.0f, 10.0f);
        TestGameModule::setPerceptionRanges(*target, 10.0f, 10.0f);
        TestGameModule::setOnNotice(*observer, "c5_notice");
        area->add(observer);
        area->add(target);

        scriptRunCounts()["c5_notice"] = 0;
        EXPECT_CALL(engine.resourceModule().scripts(), get("c5_notice"))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([](const std::string &key) {
                ++scriptRunCounts()[key];
                return std::shared_ptr<script::ScriptProgram>();
            }));
    }

    int noticeRuns() const {
        return scriptRunCounts()["c5_notice"];
    }
};

// A door that swaps its collision the instant it is told to open: makePlainDoor
// gives it no model, so there is no opening animation to wait on.
struct BlockedDoorFixture : BlockedDoorFixtureBase {
    std::shared_ptr<Door> door;

    explicit BlockedDoorFixture(bool locked = false, std::string onOpen = "") {
        door = makePlainDoor(game, engine, locked, std::move(onOpen));
        area->add(door);
    }
};

// A door that actually swings. makeLifecycleDoor gives it a real opening1
// animation, so it spends several frames in the doorway on its way open, which
// is the case the blocked event has to sit through without repeating.
struct SwingingDoorFixture : BlockedDoorFixtureBase {
    std::shared_ptr<Door> door;

    SwingingDoorFixture() {
        door = makeLifecycleDoor(game, engine, /*openState=*/0);
        area->add(door);
    }

    // Keep the walk obstruction in step with what the door's own collision is
    // doing, so navigation meets exactly the doorway the door presents.
    void syncObstruction() {
        if (doorwayBlocks(*door)) {
            if (!_obstruction) {
                _obstruction.emplace(*door);
            }
        } else {
            _obstruction.reset();
        }
    }

private:
    std::optional<ScopedWalkObstruction> _obstruction;
};

const glm::vec3 kFarDestination {0.0f, 10.0f, 0.0f};

} // namespace

TEST(CombatVisibility, invisibility_refreshes_sight_and_notices_only_transitions) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    // A first perception notices hearing and sight separately.
    EXPECT_EQ(2, fixture.noticeRuns());

    auto first = std::make_shared<InvisibilityEffect>(InvisibilityType::Normal);
    fixture.target->applyEffect(first, DurationType::Permanent);
    EXPECT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_TRUE(fixture.observer->perception().hears(fixture.target->id()));
    EXPECT_EQ(3, fixture.noticeRuns());

    auto second = std::make_shared<InvisibilityEffect>(InvisibilityType::Normal);
    fixture.target->applyEffect(second, DurationType::Permanent);
    EXPECT_EQ(3, fixture.noticeRuns());
    fixture.target->removeEffectApplication(fixture.target->findEffectInstance(*first)->applicationOrder);
    EXPECT_EQ(3, fixture.noticeRuns());

    fixture.target->removeEffectApplication(fixture.target->findEffectInstance(*second)->applicationOrder);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(4, fixture.noticeRuns());
}

TEST(CombatVisibility, true_seeing_gain_and_loss_refresh_effective_sight) {
    VisibilityFixture fixture;
    auto invisibility = std::make_shared<InvisibilityEffect>(
        InvisibilityType::Improved);
    fixture.target->applyEffect(invisibility, DurationType::Permanent);
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    int before = fixture.noticeRuns();

    auto trueSeeing = std::make_shared<TrueSeeingEffect>();
    fixture.observer->applyEffect(trueSeeing, DurationType::Permanent);
    EXPECT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(before + 1, fixture.noticeRuns());

    fixture.observer->removeEffectApplication(fixture.observer->findEffectInstance(*trueSeeing)->applicationOrder);
    EXPECT_FALSE(fixture.observer->perception().sees(fixture.target->id()));
    EXPECT_EQ(before + 2, fixture.noticeRuns());
}

// The invisibility edge drops a queued physical attack on the target.
TEST(CombatVisibility, becoming_invisible_drops_queued_physical_attacks) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    auto action = fixture.game.newAction<AttackObjectAction>(fixture.target);
    fixture.observer->addAction(action);
    ASSERT_EQ(1u, fixture.observer->actions().size());

    fixture.target->applyEffect(
        std::make_shared<InvisibilityEffect>(InvisibilityType::Normal),
        DurationType::Permanent);

    EXPECT_TRUE(action->isCancelled());
    EXPECT_EQ(0u, fixture.observer->actions().size());
}

TEST(CombatVisibility, retired_subject_does_not_remain_perceived) {
    VisibilityFixture fixture;
    TestGameModule::updatePerception(*fixture.area);
    ASSERT_TRUE(fixture.observer->perception().sees(fixture.target->id()));
    auto strongStorage = fixture.target;

    fixture.game.destroyRuntimeObjectGraph(fixture.target);

    ASSERT_TRUE(strongStorage);
    EXPECT_FALSE(strongStorage->isRuntimeLive());
    EXPECT_FALSE(fixture.observer->perception().sees(strongStorage->id()));
}

// A scripted move to a spot another creature stands on, checking its range as
// ActionMoveToObject does, ends against that creature. Setting out again would
// meet the same creature every frame and never let the rest of the queue run.
// Tatooine's Dune Sea gate: Tanis's wife's exit walk to tat_exit, with the
// player standing on it, held ActionResumeConversation behind it for good.
TEST(CreatureBlockedByCreature, a_checked_move_to_an_occupied_spot_ends_against_the_creature) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, false, -1.0f, false, 1.0f);
    for (int frame = 0; frame < 40 && !move->isCompleted(); ++frame) {
        // Each walk sets out on a straight path, as a planned one would here.
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
        }
        move->execute(move, *walker, 0.5f);
    }

    EXPECT_TRUE(move->isCompleted());
    EXPECT_TRUE(walker->walkEndedAtCreature());
    EXPECT_LT(walker->position().x, 4.0f);
}

// Walks on to a point past the other creature. True when the walker gets there.
static bool walksPast(BlockedDoorFixtureBase &fixture, Creature &walker, Creature &other) {
    walker.setPosition(glm::vec3(0.0f));
    other.setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    const glm::vec3 destination {8.0f, 0.0f, 0.0f};
    for (int frame = 0; frame < 40 && !walkerStep(*fixture.area, walker, destination, 0.5f); ++frame) {
    }
    return walker.position().x > 7.5f;
}

TEST(CreatureBlockedByCreature, a_creature_marked_for_it_and_others_walk_through_each_other) {
    BlockedDoorFixtureBase fixture(GameID::TSL);
    testSceneGraph(fixture.engine);
    // With no way round one another, a walker runs its path-failure script.
    fixture.countScriptRuns("k_def_pathfail01");
    auto walker = fixture.addCreature("");
    auto other = fixture.addCreature("");
    ASSERT_FALSE(walksPast(fixture, *walker, *other));

    other->setPosition(glm::vec3(0.0f, 50.0f, 0.0f));
    auto marked = fixture.addCreature("", /*passable=*/true);
    EXPECT_TRUE(walksPast(fixture, *walker, *marked));
    EXPECT_TRUE(walksPast(fixture, *marked, *walker));
}

// A forced move (ActionForceMoveToObject) that a creature ends short of its
// target does not end there: it carries on to its deadline and then jumps to
// the target.
TEST(CreatureBlockedByCreature, a_forced_move_to_an_occupied_spot_runs_to_its_deadline_and_jumps) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, true, 30.0f, false, 1.0f);
    auto frame = [&]() {
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
        }
        move->execute(move, *walker, 0.5f);
        TestGameModule::advanceWorldTime(fixture.game, 0.5f);
    };
    // 20 seconds against the blocker, well inside the 30 second deadline.
    for (int i = 0; i < 40; ++i) {
        frame();
    }
    ASSERT_TRUE(walker->walkEndedAtCreature());
    EXPECT_FALSE(move->isCompleted());
    EXPECT_LT(walker->position().x, 4.0f);

    for (int i = 0; i < 30 && !move->isCompleted(); ++i) {
        frame();
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_GT(walker->position().x, 4.0f);
}

// A forced move to a point a creature stands in front of, as
// ActionForceMoveToLocation queues, also carries on to its deadline and jumps.
TEST(CreatureBlockedByCreature, a_forced_move_to_a_point_past_a_creature_runs_to_its_deadline_and_jumps) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    const glm::vec3 destination {6.0f, 0.0f, 0.0f};
    // With no way round the blocker, the walker runs its path-failure script.
    fixture.countScriptRuns("k_def_pathfail01");

    auto move = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(destination, 0.0f), false, true, 30.0f);
    auto frame = [&]() {
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), destination);
        }
        move->execute(move, *walker, 0.5f);
        TestGameModule::advanceWorldTime(fixture.game, 0.5f);
    };
    // 20 seconds against the blocker, well inside the 30 second deadline.
    for (int i = 0; i < 40; ++i) {
        frame();
    }
    EXPECT_FALSE(move->isCompleted());
    EXPECT_LT(walker->position().x, 4.0f);

    for (int i = 0; i < 30 && !move->isCompleted(); ++i) {
        frame();
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_NEAR(walker->position().x, destination.x, 0.1f);
}

// A forced move that was under way when its area was left, or the game saved,
// ends as any other once it is out of time: the walker is put down where the
// move was to take it.
TEST(CreatureBlockedByCreature, a_restored_forced_move_out_of_time_puts_the_walker_down_at_its_end) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    const glm::vec3 destination {6.0f, 0.0f, 0.0f};
    auto move = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(destination, 0.0f), false, true, 30.0f);
    TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), destination);
    move->execute(move, *walker, 0.0f);
    auto record = move->saveFacingState();
    ASSERT_TRUE(record);
    const auto graph = SerializedIdentityContext::moduleGraph("test-module");
    const uint32_t savedAreaId = fixture.area->id() + 1000;
    fixture.game.registerSavedObjectIdentity(savedAreaId, fixture.area, graph);
    record->parameters[3].payload = SavedObjectReference::fromSerializedId(savedAreaId, graph);
    ASSERT_TRUE(record->bindObjectReferences(fixture.game));
    auto restored = record->toRuntimeAction(fixture.game);
    ASSERT_TRUE(restored);
    TestGameModule::advanceWorldTime(fixture.game, 31.0f);

    restored->execute(restored, *walker, 0.0f);

    EXPECT_TRUE(restored->isCompleted());
    EXPECT_NEAR(walker->position().x, destination.x, 0.1f);
}

// A forced move to the point the walker already stands on ends at once, even
// right after an earlier walk was ended by a creature in the way.
TEST(CreatureBlockedByCreature, a_forced_move_to_where_the_walker_stands_ends_after_a_walk_a_creature_ended) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto blocker = fixture.addCreature("");
    blocker->setPosition(glm::vec3(4.0f, 0.0f, 0.0f));
    fixture.countScriptRuns("k_def_pathfail01");
    const glm::vec3 spot {4.5f, 0.0f, 0.0f};
    auto walk = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(spot, 0.0f), false);
    for (int i = 0; i < 40 && !walk->isCompleted(); ++i) {
        if (!TestGameModule::hasAreaRuntimePath(*walker)) {
            TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot);
        }
        walk->execute(walk, *walker, 0.5f);
    }
    ASSERT_TRUE(walker->walkEndedAtCreature());

    auto stay = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(walker->position(), 0.0f), false, true, 30.0f);
    stay->execute(stay, *walker, 0.5f);

    EXPECT_TRUE(stay->isCompleted());
}

// A checked move that is merely short of its target, with nothing in the way,
// still sets out again rather than ending.
TEST(CreatureBlockedByCreature, a_checked_move_short_of_its_target_without_a_blocker_carries_on) {
    BlockedDoorFixtureBase fixture;
    testSceneGraph(fixture.engine);
    auto walker = fixture.addCreature("");
    auto spot = fixture.game.newWaypoint();
    spot->setPosition(glm::vec3(4.5f, 0.0f, 0.0f));
    fixture.area->add(spot);

    auto move = fixture.game.newAction<MoveToObjectAction>(spot, false, 1.0f, false, -1.0f, false, 1.0f);
    TestGameModule::setAreaRuntimeStraightPath(*walker, fixture.area->pathfinder(), spot->position());
    move->execute(move, *walker, 0.5f);

    EXPECT_FALSE(move->isCompleted());
    EXPECT_FALSE(walker->walkEndedAtCreature());
}

TEST(CreatureBlockedByDoor, should_run_the_blocked_script_when_a_closed_door_stops_a_walk) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination));

    // The walk ends where the creature stands.
    EXPECT_EQ(glm::vec3(0.0f), npc->position());
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_run_the_blocked_script_on_every_step_a_closed_door_stops) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");

    fixture.countScriptRuns("k_def_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    for (int i = 0; i < 10; ++i) {
        walkerStep(*fixture.area, *npc, kFarDestination);
    }

    // Each step ends the walk, and the next walk meets the door again.
    EXPECT_EQ(10, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_walk_on_once_the_door_no_longer_stops_it) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));

    EXPECT_FALSE(walkerStep(*fixture.area, *npc, kFarDestination));
    EXPECT_GT(npc->position().y, 0.0f);
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));

    ScopedWalkObstruction obstruction(*fixture.door);
    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_EQ(3, fixture.scriptRuns("k_def_blocked01"));
}

// A forced move to a point past a closed door, as ActionForceMoveToLocation
// queues, is held at the door, not ended there. A cutscene can open the door
// after the walk sets out and rely on the walker carrying on through it.
TEST(CreatureBlockedByDoor, a_forced_move_past_a_closed_door_walks_through_once_it_opens) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");
    const glm::vec3 destination {0.0f, 3.0f, 0.0f};
    auto move = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(destination, 0.0f), false, true, 30.0f);
    auto frame = [&]() {
        if (!TestGameModule::hasAreaRuntimePath(*npc)) {
            TestGameModule::setAreaRuntimeStraightPath(*npc, fixture.area->pathfinder(), destination);
        }
        move->execute(move, *npc, 0.1f);
        TestGameModule::advanceWorldTime(fixture.game, 0.1f);
    };

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        for (int i = 0; i < 10; ++i) {
            frame();
        }
    }
    EXPECT_FALSE(move->isCompleted()) << "the move ended against the door";
    EXPECT_EQ(glm::vec3(0.0f), npc->position());
    EXPECT_EQ(10, fixture.scriptRuns("k_def_blocked01"));

    for (int i = 0; i < 100 && !move->isCompleted(); ++i) {
        frame();
    }
    EXPECT_TRUE(move->isCompleted());
    EXPECT_NEAR(npc->position().y, destination.y, 0.1f);
}

// A door keeps filling the doorway for the whole of its opening animation. It
// still stops a walk then, but only a closed door runs the blocked script.
TEST(CreatureBlockedByDoor, should_not_run_the_blocked_script_while_the_door_is_opening) {
    SwingingDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    fixture.syncObstruction();
    ASSERT_TRUE(doorwayBlocks(*fixture.door));

    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    // What the authored AI does in response to that one report.
    fixture.door->open();
    ASSERT_TRUE(fixture.door->isOpening());
    ASSERT_TRUE(doorwayBlocks(*fixture.door));

    // Frames inside the one-second opening animation. The door is on its way
    // but has not arrived, so it is still standing in the doorway.
    for (int frame = 0; frame < 3; ++frame) {
        stepDoor(*fixture.door, 0.4f);
        fixture.syncObstruction();
        ASSERT_TRUE(doorwayBlocks(*fixture.door)) << "frame " << frame;
        EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination)) << "frame " << frame;
        EXPECT_TRUE(fixture.door->isOpening()) << "frame " << frame;
    }
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    // The transition arrives and the doorway opens up.
    stepDoor(*fixture.door, 0.4f);
    fixture.syncObstruction();
    ASSERT_FALSE(fixture.door->isOpening());
    ASSERT_FALSE(doorwayBlocks(*fixture.door));
    ASSERT_TRUE(fixture.door->isOpen());

    // The walk that was stopped all along now makes progress.
    float before = npc->position().y;
    walkerStep(*fixture.area, *npc, kFarDestination);
    EXPECT_GT(npc->position().y, before);
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
}

// A different door taking over the doorway is a new obstruction, and reports in
// its own right even though the creature never got an unobstructed step.
TEST(CreatureBlockedByDoor, should_report_another_door_that_takes_over_the_obstruction) {
    BlockedDoorFixture fixture;
    auto other = makePlainDoor(fixture.game, fixture.engine, false, "", glm::vec3(0.0f, 2.0f, 0.0f));
    fixture.area->add(other);
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));

    {
        ScopedWalkObstruction obstruction(*other);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    EXPECT_EQ(2, fixture.scriptRuns("k_def_blocked01"));
}

TEST(CreatureBlockedByDoor, should_run_the_script_authored_on_each_creature) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto leader = fixture.addCreature("");
    fixture.game.party().addMember(kNpcPlayer, leader);
    auto companion = fixture.addCreature("k_hen_blocked01");
    fixture.game.party().addAvailableMember(0, companion);
    fixture.game.party().addMember(0, companion);

    // Each creature runs what its own template names. The engine picks neither
    // the script nor the 1009/2009 event number those scripts pass on.
    fixture.countScriptRuns("k_def_blocked01");
    fixture.countScriptRuns("k_hen_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    walkerStep(*fixture.area, *npc, kFarDestination);
    walkerStep(*fixture.area, *companion, kFarDestination);

    EXPECT_EQ(1, fixture.scriptRuns("k_def_blocked01"));
    EXPECT_EQ(1, fixture.scriptRuns("k_hen_blocked01"));
}

TEST(CreatureBlockedByDoor, should_not_dispatch_for_directly_controlled_player_locomotion) {
    BlockedDoorFixture fixture;
    auto leader = fixture.addCreature("k_hen_blocked01");
    fixture.game.party().addMember(kNpcPlayer, leader);
    fixture.game.party().setPlayer(leader);
    ASSERT_EQ(leader, fixture.game.party().getLeader());

    // The leader is the creature the player controls. A walk of its own still
    // stops at the closed door, but raises no blocked event.
    fixture.countScriptRuns("k_hen_blocked01");

    ScopedWalkObstruction obstruction(*fixture.door);
    EXPECT_TRUE(walkerStep(*fixture.area, *leader, kFarDestination));

    EXPECT_EQ(glm::vec3(0.0f), leader->position());
    EXPECT_EQ(0, fixture.scriptRuns("k_hen_blocked01"));
}

TEST(CreatureBlockedByDoor, should_ignore_obstructions_that_are_not_doors) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("k_def_blocked01");

    // A wall that is not a door ends the walk all the same, with no report.
    Room room("testroom", glm::vec3(0.0f), nullptr, nullptr);
    ScopedWalkObstruction obstruction(room);
    EXPECT_TRUE(walkerStep(*fixture.area, *npc, kFarDestination));

    EXPECT_EQ(glm::vec3(0.0f), npc->position());
    EXPECT_EQ(0, fixture.scriptRuns("k_def_blocked01"));
}

// An area with no walkmesh has no path to anywhere. Walks toward objects give
// up on it, rather than planning again every frame and holding the creature's
// queue for good.
TEST(CreatureNavigationFailure, a_move_to_an_object_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(kFarDestination);

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

TEST(CreatureNavigationFailure, an_open_door_order_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.door->setPosition(kFarDestination);

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

// Give the area a walkmesh of two rooms, each a square of two faces: one
// around the origin, and one apart from it that no path reaches.
void loadTwoRoomWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    for (float x : {0.0f, 20.0f}) {
        graphics::Walkmesh walkmesh;
        walkmesh.vertices = {
            {x - 5.0f, -5.0f, 0.0f},
            {x - 5.0f, 5.0f, 0.0f},
            {x + 5.0f, 5.0f, 0.0f},
            {x + 5.0f, -5.0f, 0.0f}};
        walkmesh.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
        walkmesh.materials = {0, 0};
        uniwalkLoadRoom(area.pathfinder().uni, walkmesh, walkable);
    }
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// Every path slot taken is no reason to give up a walk the walkmesh allows:
// it plans again once a slot is free.
TEST(CreatureNavigationFailure, a_move_to_an_object_waits_for_a_free_path_slot) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(glm::vec3(0.0f, 4.0f, 0.0f));
    for (auto &path : fixture.area->pathfinder().paths) {
        path.active = true;
    }

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());

    fixture.area->pathfinder().paths.back().active = false;
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(TestGameModule::hasAreaRuntimePath(*npc));
    EXPECT_GT(npc->position().y, 0.0f);
}

TEST(CreatureNavigationFailure, a_move_to_an_object_in_another_room_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto target = fixture.addCreature("k_def_blocked01");
    target->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<MoveToObjectAction>(target, true, 1.0f);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
}

// An exit waypoint often lies past the edge of the ground. The walk goes as
// far as the ground does and ends there.
TEST(CreatureNavigationFailure, a_move_to_a_point_off_the_walkmesh_ends_as_near_it_as_the_ground_goes) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");

    auto action = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(6.5f, 0.0f, 0.0f), 0.0f), false);
    npc->addAction(action);
    for (int i = 0; i < 200 && !action->isCompleted(); ++i) {
        action->execute(action, *npc, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_GT(npc->position().x, 3.0f);
    EXPECT_LE(npc->position().x, 5.0f);
}

// A point a script picks may lie well above or below the ground. The walk goes
// to the ground at that spot.
TEST(CreatureNavigationFailure, a_move_to_a_point_under_the_ground_walks_to_the_ground_over_it) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");

    auto action = fixture.game.newAction<MoveToLocationAction>(std::make_shared<Location>(glm::vec3(3.0f, 0.0f, -5.0f), 0.0f), false);
    npc->addAction(action);
    for (int i = 0; i < 200 && !action->isCompleted(); ++i) {
        action->execute(action, *npc, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_NEAR(3.0f, npc->position().x, 0.1f);
}

namespace {

// A door whose two action points stand a metre either side of it, south
// (first) and north (second), at position.
std::shared_ptr<Door> makeUsePointDoor(Game &game, TestEngine &engine, const glm::vec3 &position) {
    testSceneGraph(engine);
    auto walkmesh = makeDoorWalkmesh();
    walkmesh->relativeUsePositions = {glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)};
    EXPECT_CALL(engine.resourceModule().twoDas(), get("genericdoors"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeGenericDoorsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get("testdoor"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeDoorModel(DoorAnimations())));
    // The newest expectation is matched first: the closed walkmesh last.
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get(_, ResType::Dwk))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().walkmeshes(), get("testdoor0", ResType::Dwk))
        .Times(AnyNumber())
        .WillRepeatedly(Return(walkmesh));
    auto gff = Gff::Builder()
                   .field(Gff::Field::newByte("GenericType", 1))
                   .field(Gff::Field::newByte("Static", 0))
                   .field(Gff::Field::newFloat("X", position.x))
                   .field(Gff::Field::newFloat("Y", position.y))
                   .field(Gff::Field::newFloat("Z", position.z))
                   .build();
    auto door = game.newDoor();
    door->deserialize(*gff, SerializedIdentityContext::templateResource());
    return door;
}

// While this lives, the ground north of y = 0 is not walkable (material 1);
// the shared test scene graph gets its walkable ground back after.
class ScopedUnwalkableNorth {
public:
    explicit ScopedUnwalkableNorth(TestEngine &engine) :
        _graph(testSceneGraph(engine)) {
        ON_CALL(_graph, findRoomFace(_, _, _))
            .WillByDefault(Invoke([](const scene::WalkmeshSceneNode &, const glm::vec3 &position, scene::RoomFaceProbe) {
                return std::optional<scene::RoomFace>(
                    scene::RoomFace {position.y > 0.0f ? 1u : 0u, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)});
            }));
    }

    ~ScopedUnwalkableNorth() {
        ON_CALL(_graph, findRoomFace(_, _, _))
            .WillByDefault(Return(std::optional<scene::RoomFace>(scene::RoomFace {0, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f)})));
    }

private:
    scene::MockSceneGraph &_graph;
};

} // namespace

// A creature nearer a door's second action point, which is off the
// walkmesh, uses the door from its first point. The other point was tried
// only when the first was the nearer, so the use point was the world origin
// (Kashyyyk's Holder of the Laws door, kas_m23aa, clicked from the walkway).
TEST(DoorUsePoint, the_farther_point_stands_in_for_a_nearer_one_off_the_walkmesh_either_way) {
    BlockedDoorFixtureBase fixture;
    auto door = makeUsePointDoor(fixture.game, fixture.engine, glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(door);
    ScopedUnwalkableNorth north(fixture.engine);

    // From the north the second point (y = 1) is nearer, off the walkmesh.
    const glm::vec3 fromNorth = door->nearestActionPoint(glm::vec3(20.0f, 3.0f, 0.0f), false);
    EXPECT_NEAR(20.0f, fromNorth.x, 1e-4f);
    EXPECT_NEAR(-1.0f, fromNorth.y, 1e-4f);
    // From the south the first point is nearer and walkable, as before.
    const glm::vec3 fromSouth = door->nearestActionPoint(glm::vec3(20.0f, -3.0f, 0.0f), false);
    EXPECT_NEAR(20.0f, fromSouth.x, 1e-4f);
    EXPECT_NEAR(-1.0f, fromSouth.y, 1e-4f);
}

// The open walks to that point instead of giving up at once: no path reached
// the world origin, in another room.
TEST(DoorUsePoint, an_open_door_order_from_the_side_off_the_walkmesh_walks_to_the_other_point) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto door = makeUsePointDoor(fixture.game, fixture.engine, glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(door);
    ScopedUnwalkableNorth north(fixture.engine);
    auto npc = fixture.addCreature("k_def_blocked01");
    npc->setPosition(glm::vec3(23.0f, 3.0f, 0.0f));

    const glm::vec3 use = npc->useRange(*door).point;
    EXPECT_NEAR(20.0f, use.x, 1e-4f);
    EXPECT_NEAR(-1.0f, use.y, 1e-4f);

    auto action = fixture.game.newAction<OpenDoorAction>(door);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(TestGameModule::hasAreaRuntimePath(*npc));
}

// Give the area a walkmesh of two rooms that a ramp joins: an upper floor at
// height 0 from x = -12 to 2, and a lower one at height -1 from x = 4 to 12.
void loadTwoLevelWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    graphics::Walkmesh upper;
    upper.vertices = {
        {-12.0f, -5.0f, 0.0f},
        {-12.0f, 5.0f, 0.0f},
        {2.0f, 5.0f, 0.0f},
        {2.0f, -5.0f, 0.0f}};
    upper.faces = {{{0, 1, 2}}, {{0, 2, 3}}};
    upper.materials = {0, 0};
    uniwalkLoadRoom(area.pathfinder().uni, upper, walkable);
    graphics::Walkmesh lower;
    lower.vertices = {
        {2.0f, -5.0f, 0.0f},
        {2.0f, 5.0f, 0.0f},
        {4.0f, 5.0f, -1.0f},
        {4.0f, -5.0f, -1.0f},
        {12.0f, 5.0f, -1.0f},
        {12.0f, -5.0f, -1.0f}};
    lower.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{3, 2, 4}}, {{3, 4, 5}}};
    lower.materials = {0, 0, 0, 0};
    uniwalkLoadRoom(area.pathfinder().uni, lower, walkable);
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// A speaker on the upper floor and its partner on the lower one, more than ten
// metres apart. The point halfway between them, at the height halfway between
// theirs, lies half a metre under the upper floor, where the pathfinder finds
// no face. The speaker walks to the ground there and sets out.
TEST(CreatureNavigationFailure, a_conversation_approach_between_two_heights_sets_out_on_the_ground) {
    BlockedDoorFixture fixture;
    loadTwoLevelWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    speaker->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(10.0f, 0.0f, -1.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "two_heights");
    speaker->addAction(action);
    for (int i = 0; i < 30; ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(speaker->navigationFailed());
    EXPECT_GT(speaker->position().x, -9.0f);
}

// Give the area a walkmesh of one room at height 0 in the shape of an arch:
// two legs, x from -12 to -8 and from 8 to 12, that a bar from y = 8 to 12
// joins over a hole between them.
void loadArchWalkmesh(Area &area) {
    std::set<uint32_t> walkable {0};
    const float xs[] {-12.0f, -8.0f, 8.0f, 12.0f};
    const float ys[] {-2.0f, 8.0f, 12.0f};
    graphics::Walkmesh walkmesh;
    for (float x : xs) {
        for (float y : ys) {
            walkmesh.vertices.push_back({x, y, 0.0f});
        }
    }
    // Each cell, by its lower-left corner, joins its four corners in two faces.
    auto vertex = [](uint32_t xi, uint32_t yi) { return xi * 3 + yi; };
    const std::pair<uint32_t, uint32_t> cells[] {{0, 0}, {0, 1}, {1, 1}, {2, 1}, {2, 0}};
    for (auto [xi, yi] : cells) {
        walkmesh.faces.push_back({{vertex(xi, yi), vertex(xi, yi + 1), vertex(xi + 1, yi + 1)}});
        walkmesh.faces.push_back({{vertex(xi, yi), vertex(xi + 1, yi + 1), vertex(xi + 1, yi)}});
        walkmesh.materials.push_back(0);
        walkmesh.materials.push_back(0);
    }
    uniwalkLoadRoom(area.pathfinder().uni, walkmesh, walkable);
    uniwalkFinalize(area.pathfinder().uni);
    area.pathfinder().paths.resize(64);
}

// A speaker and its partner at the feet of an arch, more than ten metres
// apart: the point halfway between them lies in the hole under the arch, off
// the walkmesh. The speaker heads for the partner instead, up the arch.
TEST(CreatureNavigationFailure, a_conversation_approach_with_no_way_halfway_heads_for_the_partner) {
    BlockedDoorFixture fixture;
    loadArchWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    speaker->setPosition(glm::vec3(-10.0f, 0.0f, 0.0f));
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(10.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "arch");
    speaker->addAction(action);
    for (int i = 0; i < 30; ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_FALSE(action->isCompleted());
    EXPECT_FALSE(speaker->navigationFailed());
    EXPECT_GT(speaker->position().y, 0.5f);
}

// A partner in a room no path reaches, more than ten metres away: no way leads
// halfway, nor to the partner, and the request ends.
TEST(CreatureNavigationFailure, a_conversation_approach_to_a_partner_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto speaker = fixture.addCreature("k_def_blocked01");
    auto partner = fixture.addCreature("k_def_blocked01");
    partner->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));

    auto action = fixture.game.newAction<StartConversationAction>(partner, "unreachable");
    speaker->addAction(action);
    for (int i = 0; i < 5 && !action->isCompleted(); ++i) {
        action->execute(action, *speaker, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(glm::vec3(0.0f), speaker->position());
}

// Steers a creature toward a point far along +x for the given time, moving it
// at the given speed each frame. Counts the frames its steering turned away
// from that point, which is what a creature judged stuck does.
int framesSteeredAway(Area &area, Creature &creature, float speed, float dt, float duration) {
    const glm::vec3 start {-4.0f, 0.0f, 0.0f};
    const glm::vec3 next {4.5f, 0.0f, 0.0f};
    const glm::vec3 towardNext {1.0f, 0.0f, 0.0f};
    creature.setPosition(start);
    int steeredAway = 0;
    const int frames = static_cast<int>(duration / dt);
    for (int frame = 0; frame < frames; ++frame) {
        const glm::vec3 force = creature.computeSteeringForce(area.pathfinder().uni, next, dt);
        // Arbitrary, but wider than the nudge away from the walkmesh's edges
        // and narrower than losing the direction altogether.
        if (glm::distance(force, towardNext) > 0.5f) {
            ++steeredAway;
        }
        creature.setPosition(start + towardNext * (speed * dt * static_cast<float>(frame + 1)));
    }
    return steeredAway;
}

// One-millisecond and two-millisecond frames are what a fast machine with
// v-sync off reaches; the rest bracket ordinary play.
const std::vector<float> kFrameLengths {0.001f, 0.002f, 0.008f, 1.0f / 60.0f, 1.0f / 30.0f};

TEST(CreatureSteering, a_creature_making_way_is_not_stuck_at_any_frame_rate) {
    for (float dt : kFrameLengths) {
        SCOPED_TRACE(dt);
        BlockedDoorFixture fixture;
        loadTwoRoomWalkmesh(*fixture.area);
        auto npc = fixture.addCreature("k_def_blocked01");

        // Two metres a second is a walking creature, and two seconds of it
        // stays within the room.
        EXPECT_EQ(0, framesSteeredAway(*fixture.area, *npc, 2.0f, dt, 2.0f));
    }
}

TEST(CreatureSteering, a_creature_that_cannot_move_is_stuck_at_any_frame_rate) {
    for (float dt : kFrameLengths) {
        SCOPED_TRACE(dt);
        BlockedDoorFixture fixture;
        loadTwoRoomWalkmesh(*fixture.area);
        auto npc = fixture.addCreature("k_def_blocked01");

        EXPECT_GT(framesSteeredAway(*fixture.area, *npc, 0.0f, dt, 3.0f), 0);
    }
}

// A placeable with no use point on the ground is used from its own origin,
// which lies inside its footprint, off the walkmesh. The use walks to the
// ground beside it rather than giving up where the creature stands.
TEST(CreatureNavigationFailure, using_a_placeable_off_the_walkmesh_walks_to_the_ground_beside_it) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto desk = fixture.game.newPlaceable();
    desk->setPosition(glm::vec3(6.5f, 0.0f, 0.0f));
    fixture.area->add(desk);

    auto action = fixture.game.newAction<OpenContainerAction>(desk);
    npc->addAction(action);
    for (int i = 0; i < 200 && !action->isCompleted(); ++i) {
        action->execute(action, *npc, 0.1f);
    }

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(npc->navigationFailed());
    EXPECT_GT(npc->position().x, 4.0f);
    EXPECT_LE(glm::distance(glm::vec2(npc->position()), glm::vec2(desk->position())), 2.5f);
}

// A placeable in a room no path reaches has no ground beside it within reach,
// and its use still gives up.
TEST(CreatureNavigationFailure, using_a_placeable_in_another_room_no_path_reaches_gives_up) {
    BlockedDoorFixture fixture;
    loadTwoRoomWalkmesh(*fixture.area);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto desk = fixture.game.newPlaceable();
    desk->setPosition(glm::vec3(20.0f, 0.0f, 0.0f));
    fixture.area->add(desk);

    auto action = fixture.game.newAction<OpenContainerAction>(desk);
    npc->addAction(action);
    action->execute(action, *npc, 0.1f);

    EXPECT_TRUE(npc->navigationFailed());
    EXPECT_TRUE(action->isCompleted());
    EXPECT_EQ(glm::vec3(0.0f), npc->position());
}

// Invoke GetBlockingDoor as the given caller.
uint32_t callGetBlockingDoor(Routines &routines, const script::ExecutionContext &execution) {
    script::ExecutionContext copy(execution);
    return routines.get(336).invoke({}, copy).objectId;
}

script::ExecutionContext blockedEventContext(uint32_t callerId) {
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(callerId));
    return execution;
}

TEST(BlockingDoorRoutines, get_blocking_door_reports_the_door_captured_by_the_event) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    auto execution = blockedEventContext(npc->id());

    EXPECT_EQ(fixture.door->id(), callGetBlockingDoor(routines, execution));
}

TEST(BlockingDoorRoutines, get_blocking_door_reports_invalid_without_a_captured_door) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    // A run that is not a blocked event carries no such argument, whoever the
    // caller is.
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    EXPECT_EQ(script::kObjectInvalid, callGetBlockingDoor(routines, execution));
}

TEST(BlockingDoorRoutines, get_blocking_door_follows_the_latest_blocked_event) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    auto other = makePlainDoor(fixture.game, fixture.engine);
    fixture.area->add(other);
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    // An OnBlocked script that queues a continuation of itself on the creature:
    // the compiled shape of ActionDoCommand(<empty body>).
    auto program = std::make_shared<script::ScriptProgram>("k_def_blocked01");
    program->add(script::Instruction::newSTORE_STATE(0, 0));
    program->add(script::Instruction::newJMP(8));
    program->add(script::Instruction(script::InstructionType::RETN));
    program->add(script::Instruction::newACTION(routines.getIndexByName("ActionDoCommand"), 1));
    program->add(script::Instruction(script::InstructionType::RETN));
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("k_def_blocked01"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(program));

    // Blocked by the first door, and a continuation of that run is queued.
    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    ASSERT_EQ(1u, npc->actions().size());
    auto first = dyn_cast<DoCommandAction>(npc->actions().front().get());
    ASSERT_NE(nullptr, first);
    auto firstContinuation = first->actionToDo();

    // The creature then runs into a different door entirely.
    {
        ScopedWalkObstruction obstruction(*other);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    ASSERT_EQ(2u, npc->actions().size());
    auto second = dyn_cast<DoCommandAction>(npc->actions().back().get());
    ASSERT_NE(nullptr, second);

    // Every continuation sees the door of the latest blocked event.
    EXPECT_EQ(other->id(), callGetBlockingDoor(routines, *second->actionToDo()));
    EXPECT_EQ(other->id(), callGetBlockingDoor(routines, *firstContinuation));
}

TEST(BlockingDoorRoutines, a_captured_door_that_is_destroyed_is_reported_but_not_valid) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }
    auto execution = blockedEventContext(npc->id());
    TestGameModule::removeObject(fixture.game, fixture.door->id());

    // GetBlockingDoor keeps no validity policy of its own: the captured id comes
    // back, and it is GetIsObjectValid that reports the object has gone.
    EXPECT_EQ(fixture.door->id(), callGetBlockingDoor(routines, execution));

    script::ExecutionContext validityCtx(execution);
    std::vector<script::Variable> validityArgs {script::Variable::ofObject(fixture.door->id())};
    EXPECT_EQ(0, routines.get(42).invoke(validityArgs, validityCtx).intValue);
}

TEST(BlockingDoorRoutines, the_authored_blocked_script_can_act_on_the_door_that_blocked_it) {
    BlockedDoorFixture fixture;
    auto npc = fixture.addCreature("k_def_blocked01");
    ASSERT_FALSE(fixture.door->isLocked());

    // An OnBlocked script that locks whatever door GetBlockingDoor hands it.
    // SetLocked takes the object on top of the flag, matching how the shipped
    // scripts push it.
    auto program = std::make_shared<script::ScriptProgram>("k_def_blocked01");
    program->add(script::Instruction::newCONSTI(1));
    program->add(script::Instruction::newACTION(336, 0));
    program->add(script::Instruction::newACTION(324, 2));
    program->add(script::Instruction(script::InstructionType::RETN));
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("k_def_blocked01"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(program));

    {
        ScopedWalkObstruction obstruction(*fixture.door);
        walkerStep(*fixture.area, *npc, kFarDestination);
    }

    // The door reached the script, so the argument survived dispatch.
    EXPECT_TRUE(fixture.door->isLocked());
}

TEST(BlockingDoorRoutines, unlocked_door_is_openable_and_door_action_open_opens_it) {
    BlockedDoorFixture fixture(false, "door_on_open");
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("door_on_open");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto possible = routines.get(337).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    EXPECT_EQ(1, possible.intValue);

    ASSERT_FALSE(fixture.door->isOpen());

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    ASSERT_EQ(ActionType::OpenDoor, npc->actions().front()->type());
    npc->setPosition(fixture.door->position());
    auto open = npc->actions().front();
    open->execute(open, *npc, 0.0f);

    // Opened, and the OnOpen event fired, exactly as for any other open.
    EXPECT_TRUE(fixture.door->isOpen());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_open"));
}

TEST(BlockingDoorRoutines, door_action_open_leaves_the_same_state_as_open_door_action) {
    BlockedDoorFixture routineFixture;
    auto routineNpc = routineFixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &routineFixture.game, &routineFixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(routineNpc->id()));

    routines.get(338).invoke(
        {script::Variable::ofObject(routineFixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    routineNpc->setPosition(routineFixture.door->position());
    auto routineOpen = routineNpc->actions().front();
    routineOpen->execute(routineOpen, *routineNpc, 0.0f);

    BlockedDoorFixture actionFixture;
    auto actionNpc = actionFixture.addCreature("k_def_blocked01");
    actionNpc->setPosition(actionFixture.door->position());
    auto action = actionFixture.game.newAction<OpenDoorAction>(actionFixture.door);
    action->execute(action, *actionNpc, 0.0f);

    // The routine and the action leave a door in the same state, because both
    // go through Door::open.
    EXPECT_EQ(actionFixture.door->isOpen(), routineFixture.door->isOpen());
    EXPECT_EQ(actionFixture.door->isLocked(), routineFixture.door->isLocked());
    EXPECT_EQ(actionFixture.door->isSelectable(), routineFixture.door->isSelectable());
    EXPECT_TRUE(routineFixture.door->isOpen());
}

TEST(BlockingDoorRoutines, locked_door_is_not_openable_and_door_action_open_leaves_it_shut) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto possible = routines.get(337).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);
    EXPECT_EQ(0, possible.intValue);

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Open))},
        execution);

    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
}

TEST(BlockingDoorRoutines, bash_follows_shared_eligibility_and_keeps_the_blocked_action) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.door->setCurrentHitPoints(20);
    auto &reputes = static_cast<MockReputes &>(fixture.engine.services().game.reputes);
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    auto bashPossible = [&]() {
        return routines.get(337)
            .invoke(
                {script::Variable::ofObject(fixture.door->id()),
                 script::Variable::ofInt(static_cast<int>(DoorAction::Bash))},
                execution)
            .intValue;
    };

    // Bash eligibility does not use reputation.
    EXPECT_EQ(1, bashPossible());

    Mock::VerifyAndClearExpectations(&reputes);
    EXPECT_EQ(1, bashPossible());

    // A plot door is never bashable, so the AI cannot get through it at all.
    fixture.door->setPlotFlag(true);
    EXPECT_EQ(0, bashPossible());
    fixture.door->setPlotFlag(false);

    // The bash is an attack on the creature's round; in KotOR its dispatcher
    // goes behind the movement the creature was blocked on, which stays.
    auto movement = fixture.game.newAction<MoveToPointAction>(kFarDestination);
    npc->addAction(movement);

    routines.get(338).invoke(
        {script::Variable::ofObject(fixture.door->id()),
         script::Variable::ofInt(static_cast<int>(DoorAction::Bash))},
        execution);

    EXPECT_TRUE(fixture.game.combat().hasScheduled(*npc));
    ASSERT_EQ(2, npc->actions().size());
    EXPECT_EQ(movement, npc->actions().front());
    EXPECT_EQ(ActionType::CombatDispatch, npc->actions().back()->type());
}

// A NotBlastable door can still be bashed and still takes damage.
TEST(DoorNotBlastable, a_not_blastable_door_is_bashed_and_damaged) {
    BlockedDoorFixtureBase fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine, /*locked=*/true, "", glm::vec3(0.0f), /*notBlastable=*/true);
    fixture.area->add(door);
    door->setCurrentHitPoints(20);
    ASSERT_TRUE(door->isNotBlastable());

    EXPECT_TRUE(canBashDoor(*door));
    door->damage(3, nullptr);
    EXPECT_EQ(17, door->currentHitPoints());
}

TEST(BlockingDoorRoutines, door_actions_without_their_requirements_report_impossible) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    Routines routines(GameID::KotOR, &fixture.game, &fixture.engine.services());
    routines.init();
    script::ExecutionContext execution;
    execution.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(npc->id()));

    for (auto action : {DoorAction::Unlock, DoorAction::Ignore, DoorAction::Knock}) {
        auto possible = routines.get(337).invoke(
            {script::Variable::ofObject(fixture.door->id()),
             script::Variable::ofInt(static_cast<int>(action))},
            execution);
        EXPECT_EQ(action == DoorAction::Ignore ? 1 : 0, possible.intValue);

        routines.get(338).invoke(
            {script::Variable::ofObject(fixture.door->id()),
             script::Variable::ofInt(static_cast<int>(action))},
            execution);
    }

    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
    ASSERT_EQ(2u, npc->actions().size());
    EXPECT_EQ(ActionType::OpenLock, npc->actions().front()->type());
}

TEST(BlockingDoorRoutines, are_registered_for_both_kotor_and_tsl) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1Routines(GameID::KotOR, &game, &engine.services());
    Routines k2Routines(GameID::TSL, &game, &engine.services());
    k1Routines.init();
    k2Routines.init();

    for (auto *routines : {&k1Routines, &k2Routines}) {
        EXPECT_EQ("GetBlockingDoor", routines->get(336).name());
        EXPECT_EQ("GetIsDoorActionPossible", routines->get(337).name());
        EXPECT_EQ("DoDoorAction", routines->get(338).name());
        EXPECT_EQ(336, routines->getIndexByName("GetBlockingDoor"));
        EXPECT_EQ(337, routines->getIndexByName("GetIsDoorActionPossible"));
        EXPECT_EQ(338, routines->getIndexByName("DoDoorAction"));
    }
}

TEST(OpenDoorAction, still_opens_an_unlocked_door_and_fires_on_open) {
    BlockedDoorFixture fixture(false, "door_on_open");
    auto npc = fixture.addCreature("k_def_blocked01");
    fixture.countScriptRuns("door_on_open");
    npc->setPosition(fixture.door->position());

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    action->execute(action, *npc, 0.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_TRUE(fixture.door->isOpen());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_open"));
}

TEST(OpenDoorAction, still_refuses_a_locked_door_and_fires_on_fail_to_open) {
    BlockedDoorFixture fixture(true);
    auto npc = fixture.addCreature("k_def_blocked01");
    auto gff = Gff::Builder()
                   .field(Gff::Field::newResRef("OnFailToOpen", "door_on_fail"))
                   .build();
    fixture.door->deserialize(
        *gff, SerializedIdentityContext::templateResource());
    fixture.countScriptRuns("door_on_fail");
    npc->setPosition(fixture.door->position());

    auto action = fixture.game.newAction<OpenDoorAction>(fixture.door);
    action->execute(action, *npc, 0.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(fixture.door->isOpen());
    EXPECT_TRUE(fixture.door->isLocked());
    // The failure reaches the door as an event, which runs its script when
    // the module delivers it.
    EXPECT_EQ(0, fixture.scriptRuns("door_on_fail"));
    TestGameModule::dispatchSnapshotEvents(*fixture.game.module());
    EXPECT_EQ(1, fixture.scriptRuns("door_on_fail"));
}

namespace {

// Locomotion is what an overlay has to survive, and Creature drives it with
// loopBlend, so the base channel below the overlay is a blended looping one.
constexpr int kLocomotionFlags = scene::AnimationFlags::loopBlend | scene::AnimationFlags::propagate;

struct OverlayFixture {
    graphics::GraphicsOptions graphicsOptions;
    std::shared_ptr<graphics::Model> model;
    std::unique_ptr<scene::SceneGraph> graph;
    std::shared_ptr<scene::ModelSceneNode> node;

    std::vector<std::string> channelNames() const {
        std::vector<std::string> names;
        for (auto &channel : node->animationChannels()) {
            names.push_back(channel.anim->name());
        }
        return names;
    }
};

// A creature with a live model carrying both spellings of the dive roll plus a
// run clip to act as locomotion underneath it.
void setUpOverlay(OverlayFixture &fixture, TestEngine &engine) {
    fixture.model = makeModel(
        "body",
        {makeAnimation("run"),
         makeAnimation("pause1"),
         makeAnimation("diveroll"),
         makeAnimation("cdiveroll")});
    fixture.graph = std::make_unique<scene::SceneGraph>(
        "test",
        engine.sceneModule().renderPipelineFactory(),
        fixture.graphicsOptions,
        engine.services().graphics,
        engine.services().audio,
        engine.services().resource);
    fixture.node = fixture.graph->newModel(fixture.model, scene::ModelUsage::Creature);
}

// A creature whose appearance row makes it a body model, i.e. the humanoid
// naming branch the player character takes.
void makeHumanoid(TestCreature &creature, TestEngine &engine) {
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .Times(AnyNumber())
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto gff = Gff::Builder()
                   .field(Gff::Field::newDword("Appearance_Type", 3))
                   .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                   .field(Gff::Field::newByte("BodyBag", 0xff))
                   .field(Gff::Field::newByte("PerceptionRange", 0xff))
                   .build();
    creature.deserialize(*gff, SerializedIdentityContext::templateResource());
    ASSERT_EQ(Creature::ModelType::Character, creature.modelType());
}

} // namespace

// A. The dive roll resolves through the ordinary animation naming path, on both
// sides of the creature/body model split.
TEST(OverlayAnimation, should_resolve_the_dive_roll_for_a_body_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    makeHumanoid(creature, engine);
    creature.setSceneNode(fixture.node);

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ("diveroll", fixture.node->activeAnimationName());
}

TEST(OverlayAnimation, should_resolve_the_dive_roll_for_a_creature_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    ASSERT_EQ(Creature::ModelType::Creature, creature.modelType());
    creature.setSceneNode(fixture.node);

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
}

// C and D. The overlay plays while the creature is running, and the locomotion
// channel underneath survives it. The other playAnimation overloads refuse
// outright while a creature is moving, which is exactly what an overlay must
// not do.
TEST(OverlayAnimation, should_layer_over_locomotion_without_displacing_it) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    ASSERT_EQ("run", fixture.node->activeAnimationName());

    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    // The overlay is on top, and the run it was layered over is still there.
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("cdiveroll", "run"));
}

// A normal animation request is still refused while moving, so the overlay path
// is doing something the ordinary one cannot.
TEST(OverlayAnimation, should_still_refuse_a_plain_animation_while_moving) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));

    creature.playAnimation("cdiveroll");

    EXPECT_EQ("run", fixture.node->activeAnimationName());
}

// C. Queued actions are untouched: the routine places nothing on the queue and
// completes nothing already on it.
TEST(OverlayAnimation, should_leave_the_action_queue_alone) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    auto creature = game.newObject<TestCreature>(
        "test", game, engine.services());
    creature->setSceneNode(fixture.node);
    creature->setMovementType(Creature::MovementType::Run);
    auto pending = game.newAction<PlayAnimationAction>(10000, 1.0f, 0.0f);
    creature->addAction(pending);
    ASSERT_EQ(1u, creature->actions().size());

    creature->playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_EQ(1u, creature->actions().size());
    EXPECT_EQ(pending, creature->getCurrentAction());
    EXPECT_FALSE(pending->isCompleted());
}

// F. Fire and forget: the layer expires on its own and the locomotion beneath
// it becomes current again.
TEST(OverlayAnimation, should_expire_and_hand_back_to_locomotion) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    creature.setMovementType(Creature::MovementType::Run);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);
    ASSERT_EQ("cdiveroll", fixture.node->activeAnimationName());

    // Part way through, the layer is still on top.
    fixture.node->update(0.5f);
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());

    // The clip is one second long; once past it the layer is dropped.
    fixture.node->update(0.6f);
    fixture.node->update(0.1f);

    EXPECT_EQ("run", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("run"));
}

// E. An animation with no mapping is a no-op rather than a corruption.
TEST(OverlayAnimation, should_ignore_an_animation_it_cannot_name) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    TestCreature creature(1, "test", game, engine.services());
    creature.setSceneNode(fixture.node);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));

    creature.playOverlayAnimation(AnimationType::FireForgetScream);

    EXPECT_EQ("run", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("run"));
}

TEST(OverlayAnimation, should_ignore_an_overlay_on_a_creature_with_no_model) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    TestCreature creature(1, "test", game, engine.services());
    ASSERT_FALSE(creature.sceneNode());

    // Nothing to animate, so this must simply do nothing.
    creature.playOverlayAnimation(AnimationType::FireForgetDiveRoll);

    EXPECT_FALSE(creature.sceneNode());
}

// B and E. Routine 854 resolves its target and drives the overlay, and a
// non-creature target is reported rather than crashing.
TEST(OverlayAnimation, routine_854_plays_the_overlay_on_its_target) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    Routines routines(GameID::TSL, &game, &engine.services());
    routines.init();
    auto &routine = routines.get(854);
    ASSERT_EQ("PlayOverlayAnimation", routine.name());

    // Registered with the game so the routine can resolve it by id, and given a
    // model so the overlay it plays is observable.
    OverlayFixture fixture;
    setUpOverlay(fixture, engine);
    auto creature = game.newObject<TestCreature>("test", game, engine.services());
    creature->setSceneNode(fixture.node);
    fixture.node->playAnimation(
        "run", nullptr, scene::AnimationProperties::fromFlags(kLocomotionFlags));
    auto placeable = game.newPlaceable();
    script::ExecutionContext ctx;

    routine.invoke(
        {script::Variable::ofObject(creature->id()), script::Variable::ofInt(123)}, ctx);

    // The requested animation reached the creature and was layered on.
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
    EXPECT_THAT(fixture.channelNames(), ElementsAre("cdiveroll", "run"));

    // A non-creature target is rejected by argument checking, which the routine
    // framework turns into a logged failure and a default return value, leaving
    // the animation state alone.
    auto result = routine.invoke(
        {script::Variable::ofObject(placeable->id()), script::Variable::ofInt(123)}, ctx);
    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_EQ("cdiveroll", fixture.node->activeAnimationName());
}

// A script's one-shot of a world-space cut clip shows the clip's own pose from
// its first frame, though the clip has a transition time.
TEST(Creature, should_play_a_world_space_cut_one_shot_at_full_weight) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph("test",
                            engine.sceneModule().renderPipelineFactory(),
                            graphicsOptions,
                            engine.services().graphics,
                            engine.services().audio,
                            engine.services().resource);
    // Each clip moves the root from the origin to (1, 1, 1) over a second. ID
    // 1200 is cut001w, the first world-space cut clip, and the quarter second
    // is arbitrary, but longer than a frame so a blend would show.
    auto node = graph.newModel(makeModel("body", {makeAnimation("pause1"), makeAnimation("cut001w", {}, 0.25f)}),
                               scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    makeHumanoid(creature, engine);
    creature.setSceneNode(node);
    creature.update(0.0f);
    node->update(0.5f);

    creature.playFireForgetAnimation("cut001w", AnimationSource {1200});
    creature.update(0.0f);
    node->update(kReferenceFrameTime);

    ASSERT_EQ("cut001w", node->activeAnimationName());
    EXPECT_NEAR(kReferenceFrameTime, scene::NamedNode(*node, "root_node").localTransform()[3].x, 1e-5);
}

// A creature back from a world-space cut clip shows its pause's own pose from
// the pause's first frame, since the pose the clip left was shown at the world
// origin.
TEST(Creature, should_show_its_pause_at_full_weight_back_from_a_world_space_cut) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph("test",
                            engine.sceneModule().renderPipelineFactory(),
                            graphicsOptions,
                            engine.services().graphics,
                            engine.services().audio,
                            engine.services().resource);
    // Each clip moves the root from the origin to (1, 1, 1) over a second and
    // blends in over a quarter second. ID 1200 is cut001w, the first
    // world-space cut clip. The transition time is arbitrary, but longer than
    // a frame so a blend would show.
    auto node = graph.newModel(makeModel("body", {makeAnimation("pause1", {}, 0.25f), makeAnimation("cut001w", {}, 0.25f)}),
                               scene::ModelUsage::Creature);
    TestCreature creature(1, "test", game, engine.services());
    makeHumanoid(creature, engine);
    creature.setSceneNode(node);
    creature.update(0.0f);
    creature.playFireForgetAnimation("cut001w", AnimationSource {1200});
    creature.update(0.0f);
    node->update(1.0f);
    node->update(kReferenceFrameTime);

    // Any time past the cut ends the one-shot.
    creature.cutOneShot();
    creature.update(0.001f);
    node->update(kReferenceFrameTime);

    ASSERT_EQ("pause1", node->activeAnimationName());
    // The cut left the root at (1, 1, 1), and the pause's own pose has it by
    // the origin. Halfway is arbitrary: a blend from the cut's pose would
    // leave the root near (1, 1, 1).
    EXPECT_LT(scene::NamedNode(*node, "root_node").localTransform()[3].x, 0.5f);
}

namespace {

// A creature with a body model standing in its pause, which can walk and turn
// in place. Each clip moves the root from the origin to (1, 1, 1) over a
// second and blends in over a quarter second. The transition time is
// arbitrary, but longer than a frame so a blend shows.
struct TurnScene {
    graphics::GraphicsOptions graphicsOptions;
    scene::SceneGraph graph;
    std::shared_ptr<scene::ModelSceneNode> node;
    TestCreature creature;

    TurnScene(TestEngine &engine, Game &game) :
        graph("test",
              engine.sceneModule().renderPipelineFactory(),
              graphicsOptions,
              engine.services().graphics,
              engine.services().audio,
              engine.services().resource),
        node(graph.newModel(makeModel("body",
                                      {makeAnimation("pause1", {}, 0.25f),
                                       makeAnimation("walk", {}, 0.25f),
                                       makeAnimation("turnleft", {}, 0.25f),
                                       makeAnimation("turnright", {}, 0.25f)}),
                            scene::ModelUsage::Creature)),
        creature(1, "test", game, engine.services()) {
        makeHumanoid(creature, engine);
        creature.setSceneNode(node);
        creature.update(0.0f);
    }
};

} // namespace

// A turn ordered while standing is stepped again by the same frame's update,
// and still plays a single turn in place.
TEST(Creature, should_turn_in_place_once_for_a_turn_ordered_while_standing) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TurnScene scene(engine, game);

    scene.creature.turnTo(-glm::half_pi<float>());
    scene.creature.update(0.0f);
    ASSERT_EQ("turnright", scene.node->activeAnimationName());
    // Any time past the cut ends the turn's clip.
    scene.creature.cutOneShot();
    scene.creature.update(0.001f);

    EXPECT_EQ("pause1", scene.node->activeAnimationName());
}

// Facings jump from half a turn left to half a turn right as they pass south.
TEST(Creature, should_not_turn_in_place_for_a_small_turn_past_south) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TurnScene scene(engine, game);
    scene.creature.setFacing(glm::radians(179.0f));

    scene.creature.turnTo(glm::radians(-179.0f));
    scene.creature.update(0.0f);

    EXPECT_EQ("pause1", scene.node->activeAnimationName());
}

// The turn a creature takes as it sets off is part of its walk, and leaves no
// turn in place to play once it stops.
TEST(Creature, should_not_turn_in_place_after_setting_off_on_a_new_heading) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TurnScene scene(engine, game);
    ASSERT_EQ("pause1", scene.node->activeAnimationName());

    scene.creature.setMovementType(Creature::MovementType::Walk);
    scene.creature.turnAlongStep(glm::vec2(1.0f, 0.0f));
    scene.creature.update(0.0f);
    ASSERT_EQ("walk", scene.node->activeAnimationName());

    scene.creature.setMovementType(Creature::MovementType::None);
    scene.creature.update(0.0f);

    EXPECT_EQ("pause1", scene.node->activeAnimationName());
}

// The turn's clip runs out before the creature's time for it does, and the
// pause comes back blending in from where the turn left the body.
TEST(Creature, should_blend_into_its_pause_from_the_end_of_a_turn) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TurnScene scene(engine, game);
    scene.creature.turnTo(-glm::half_pi<float>());
    scene.creature.update(0.0f);
    ASSERT_EQ("turnright", scene.node->activeAnimationName());
    scene.node->update(1.0f);
    scene.node->update(kReferenceFrameTime);

    // Any time past the cut ends the turn's clip.
    scene.creature.cutOneShot();
    scene.creature.update(0.001f);
    scene.node->update(kReferenceFrameTime);

    ASSERT_EQ("pause1", scene.node->activeAnimationName());
    // The turn left the root at (1, 1, 1), and the pause has only just begun
    // to pull it back toward the origin. Halfway is arbitrary: a snap to the
    // pause would leave the root by the origin.
    EXPECT_GT(scene::NamedNode(*scene.node, "root_node").localTransform()[3].x, 0.5f);
}

// A one-shot of the pause's own clip, as some scripted one-shots are, hands
// back to the looping pause.
TEST(Creature, should_loop_its_pause_again_after_a_one_shot_of_the_same_clip) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    TurnScene scene(engine, game);
    ASSERT_TRUE(scene.creature.addFireForgetAnimation("pause1"));
    scene.creature.update(0.0f);
    scene.node->update(1.0f);

    // Any time past the cut ends the one-shot.
    scene.creature.cutOneShot();
    scene.creature.update(0.001f);
    scene.node->update(kReferenceFrameTime);

    auto base = scene.node->baseAnimationChannel();
    ASSERT_TRUE(base);
    EXPECT_EQ("pause1", base->get().anim->name());
    EXPECT_TRUE(base->get().properties.flags & scene::AnimationFlags::loop);
}

TEST(SavedRuntimeState, restores_explicit_object_identity_and_allocator_cursors) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto ifo = Gff::Builder()
                   .field(Gff::Field::newDword("Mod_NextObjId0", 700))
                   .field(Gff::Field::newDword64("Mod_Effect_NxtId", 900))
                   .build();
    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 650))
                     .build();
    auto item = game.newItem(*saved, testModuleIdentity());
    item->deserializeRuntimeState(
        *saved,
        SerializedIdentityContext::moduleGraph("test-module"));

    EXPECT_EQ(700u, item->id());
    EXPECT_EQ(item, game.getObjectBySavedId(650));
    EXPECT_FALSE(game.getObjectById(650));
    EXPECT_EQ(701u, game.newItem()->id());
    EXPECT_EQ(900u, game.nextEffectId());
}

TEST(SavedRuntimeState, accepts_retail_zero_object_cursor_but_rejects_reserved_nonzero_cursor) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto unavailableCursor = Gff::Builder()
                                 .field(Gff::Field::newDword("Mod_NextObjId0", 0))
                                 .build();
    EXPECT_NO_THROW(game.prepareSavedRuntimeNamespace(*unavailableCursor, testModuleIdentity()));
    EXPECT_EQ(2u, game.newItem()->id());

    auto reservedCursor = Gff::Builder()
                              .field(Gff::Field::newDword("Mod_NextObjId0", 1))
                              .build();
    EXPECT_THROW(game.prepareSavedRuntimeNamespace(*reservedCursor, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, accepts_retail_low_ids_but_rejects_invalid_and_duplicate_object_ids) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto reserved = Gff::Builder()
                        .field(Gff::Field::newDword("ObjectId", 1))
                        .build();
    auto invalid = Gff::Builder()
                       .field(Gff::Field::newDword("ObjectId", std::numeric_limits<uint32_t>::max()))
                       .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 42))
                     .build();

    EXPECT_NO_THROW(game.newItem(*reserved, testModuleIdentity()));
    EXPECT_THROW(game.newItem(*reserved, testModuleIdentity()), ValidationException);
    EXPECT_THROW(game.newItem(*invalid, testModuleIdentity()), ValidationException);
    EXPECT_NO_THROW(game.newItem(*saved, testModuleIdentity()));
    EXPECT_THROW(game.newItem(*saved, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, maps_structural_module_through_contextual_retail_slot_zero) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto module = game.newSavedModule();
    TestGameModule::registerSavedModuleReferenceTarget(
        game, module, testModuleIdentity());

    EXPECT_EQ(2u, module->id());
    EXPECT_EQ(module, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
    EXPECT_EQ(module, game.getObjectById(module->id()));
    EXPECT_FALSE(module->serializedObjectIdentity());
    EXPECT_EQ(1u, engine.gameModule().objectRegistrySize(game));

    const size_t registrySize = engine.gameModule().objectRegistrySize(game);
    const uint32_t nextObjectId = TestGameModule::nextObjectId(game);

    EXPECT_THROW(
        game.newSavedArea(kSavedRuntimeModuleObjectId, testModuleIdentity()),
        ValidationException);
    EXPECT_EQ(registrySize, engine.gameModule().objectRegistrySize(game));
    EXPECT_EQ(nextObjectId, TestGameModule::nextObjectId(game));
    EXPECT_EQ(module, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, rejects_an_owned_record_in_the_structural_module_slot) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto area = Gff::Builder()
                    .field(Gff::Field::newDword(
                        "ObjectId", kSavedRuntimeModuleObjectId))
                    .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_Area_list", {area}))
                   .build();
    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());
    auto module = game.newSavedModule();

    EXPECT_THROW(
        TestGameModule::registerSavedModuleReferenceTarget(
            game, module, testModuleIdentity()),
        ValidationException);
    EXPECT_FALSE(game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, stages_structural_module_identity_with_runtime_publication) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto occupied = game.newSavedModule();
    TestGameModule::registerSavedModuleReferenceTarget(
        game, occupied, testModuleIdentity());
    const size_t registrySize = engine.gameModule().objectRegistrySize(game);
    const uint32_t nextObjectId = TestGameModule::nextObjectId(game);
    std::shared_ptr<Module> candidate;
    std::vector<std::shared_ptr<Object>> noObsolete;

    EXPECT_THROW(
        game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                candidate = game.newSavedModule();
                TestGameModule::registerSavedModuleReferenceTarget(
                    game, candidate, testModuleIdentity());
            },
            []() noexcept {}),
        ValidationException);

    ASSERT_TRUE(candidate);
    EXPECT_FALSE(candidate->isRuntimeLive());
    EXPECT_EQ(registrySize, engine.gameModule().objectRegistrySize(game));
    EXPECT_EQ(nextObjectId, TestGameModule::nextObjectId(game));
    EXPECT_EQ(occupied, game.getObjectBySavedId(kSavedRuntimeModuleObjectId));
}

TEST(SavedRuntimeState, reserves_the_actual_retail_graph_before_owner_local_allocations) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    NiceMock<scene::MockSceneGraph> sceneGraph;
    ON_CALL(engine.sceneModule().graphs(), get(_))
        .WillByDefault(ReturnRef(sceneGraph));
    TwoDA::Builder placeables;
    placeables.columns({"modelname"});
    placeables.row({""});
    EXPECT_CALL(engine.resourceModule().twoDas(), get("placeables"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(placeables.build())));
    // Triggers load their trap data where present.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("traps")).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto area = Gff::Builder()
                    .field(Gff::Field::newDword("ObjectId", 1))
                    .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newDword("Mod_NextObjId0", 0))
                   .field(Gff::Field::newList("Mod_Area_list", {area}))
                   .build();
    auto trigger = Gff::Builder()
                       .field(Gff::Field::newDword("ObjectId", 2))
                       .build();
    auto placeable = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 50))
                         .build();
    auto git = Gff::Builder()
                   .field(Gff::Field::newList("Trigger List", {trigger}))
                   .field(Gff::Field::newList("Placeable List", {placeable}))
                   .build();

    game.prepareSavedRuntimeNamespace(*ifo, testModuleIdentity());
    game.reserveSavedObjectIds(*git, testModuleIdentity(), SerializedGraphRoot::AreaGit);

    for (uint32_t expected = 3; expected < 50; ++expected) {
        EXPECT_EQ(expected, game.newItem()->id());
    }
    EXPECT_EQ(51u, game.newItem()->id());

    auto module = game.newSavedModule();
    auto savedArea = game.newSavedArea(1, testModuleIdentity());
    auto savedTrigger = game.newTrigger(*trigger, testModuleIdentity());
    auto savedPlaceable = game.newPlaceable(*placeable, testModuleIdentity());

    EXPECT_EQ(52u, module->id());
    EXPECT_EQ(53u, savedArea->id());
    EXPECT_EQ(54u, savedTrigger->id());
    EXPECT_EQ(55u, savedPlaceable->id());
    EXPECT_EQ(savedArea, game.getObjectBySavedId(1));
    EXPECT_EQ(savedTrigger, game.getObjectBySavedId(2));
    EXPECT_EQ(savedPlaceable, game.getObjectBySavedId(50));
    EXPECT_EQ(module, game.getObjectById(module->id()));
    EXPECT_EQ(52u, engine.gameModule().objectRegistrySize(game));
    EXPECT_THROW(game.newPlaceable(*placeable, testModuleIdentity()), ValidationException);
}

TEST(SavedRuntimeState, restores_swvar_boolean_and_numeric_locals) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);

    auto bit0 = Gff::Builder()
                    .field(Gff::Field::newDword("Variable", 1u << 31))
                    .build();
    auto bit1 = Gff::Builder()
                    .field(Gff::Field::newDword("Variable", 1u << 2))
                    .build();
    auto byte0 = Gff::Builder()
                     .field(Gff::Field::newByte("Variable", 0))
                     .build();
    auto byte1 = Gff::Builder()
                     .field(Gff::Field::newByte("Variable", 173))
                     .build();
    auto variables = Gff::Builder()
                         .field(Gff::Field::newList("BitArray", {bit0, bit1}))
                         .field(Gff::Field::newList("ByteArray", {byte0, byte1}))
                         .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newStruct("SWVarTable", variables))
                     .build();

    auto item = game.newItem();
    item->deserializeRuntimeState(
        *saved,
        SerializedIdentityContext::moduleGraph("test-module"));

    EXPECT_TRUE(item->getLocalBoolean(31));
    EXPECT_TRUE(item->getLocalBoolean(34));
    EXPECT_FALSE(item->getLocalBoolean(30));
    EXPECT_EQ(-83, item->getLocalNumber(1));
    EXPECT_EQ(0, item->getLocalNumber(0));
}

TEST(SavedRuntimeState, resolves_references_only_after_saved_graph_construction) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));

    auto sourceGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 80))
                         .field(Gff::Field::newDword("CreatorId", 81))
                         .field(Gff::Field::newDword("TargetId", 999))
                         .build();
    auto targetGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 81))
                         .build();
    auto source = game.newItem(*sourceGff, testModuleIdentity());
    source->deserializeRuntimeState(
        *sourceGff,
        SerializedIdentityContext::moduleGraph("test-module"));
    EXPECT_FALSE(source->savedReference("CreatorId"));

    auto target = game.newItem(*targetGff, testModuleIdentity());
    target->deserializeRuntimeState(
        *targetGff,
        SerializedIdentityContext::moduleGraph("test-module"));
    game.resolveSavedObjectReferences();

    EXPECT_EQ(target, source->savedReference("CreatorId"));
    EXPECT_FALSE(source->savedReference("TargetId"));
}

TEST(SavedRuntimeState, preserves_and_binds_saved_encounter_runtime_state) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    // The encounter difficulty is read from encdifficulty on load.
    EXPECT_CALL(engine.resourceModule().twoDas(), get("encdifficulty"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));

    auto areaObject = Gff::Builder()
                          .field(Gff::Field::newDword("AreaObject", 90))
                          .build();
    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 89))
                     .field(Gff::Field::newInt("AreaListMaxSize", 8))
                     .field(Gff::Field::newInt("AreaListSize", 1))
                     .field(Gff::Field::newList("AreaList", {areaObject}))
                     .field(Gff::Field::newFloat("AreaPoints", 3.5f))
                     .field(Gff::Field::newInt("CurrentSpawns", 2))
                     .field(Gff::Field::newInt("CustomScriptId", 17))
                     .field(Gff::Field::newByte("Exhausted", 1))
                     .field(Gff::Field::newDword("HeartbeatDay", 4))
                     .field(Gff::Field::newDword("HeartbeatTime", 5))
                     .field(Gff::Field::newDword("LastEntered", 6))
                     .field(Gff::Field::newDword("LastLeft", 7))
                     .field(Gff::Field::newDword("LastSpawnDay", 8))
                     .field(Gff::Field::newDword("LastSpawnTime", 9))
                     .field(Gff::Field::newInt("NumberSpawned", 10))
                     .field(Gff::Field::newFloat("SpawnPoolActive", 11.5f))
                     .field(Gff::Field::newByte("Started", 1))
                     .build();

    auto encounter = game.newEncounter(*saved, testModuleIdentity());
    auto targetGff = Gff::Builder()
                         .field(Gff::Field::newDword("ObjectId", 90))
                         .build();
    auto target = game.newItem(*targetGff, testModuleIdentity());
    game.resolveSavedObjectReferences();

    const auto &state = encounter->savedRuntimeState();
    EXPECT_EQ(8, state.areaListMaxSize);
    EXPECT_EQ(1, state.areaListSize);
    EXPECT_EQ(std::vector<uint32_t>({90}), state.areaObjectIds);
    EXPECT_FLOAT_EQ(3.5f, state.areaPoints);
    EXPECT_EQ(2, state.currentSpawns);
    EXPECT_EQ(17, encounter->userDefinedEventNumber());
    EXPECT_TRUE(state.exhausted);
    EXPECT_EQ(4u, state.heartbeatDay);
    EXPECT_EQ(5u, state.heartbeatTime);
    EXPECT_EQ(6u, state.lastEntered);
    EXPECT_EQ(7u, state.lastLeft);
    EXPECT_EQ(8u, state.lastSpawnDay);
    EXPECT_EQ(9u, state.lastSpawnTime);
    EXPECT_EQ(10, state.numberSpawned);
    EXPECT_FLOAT_EQ(11.5f, state.spawnPoolActive);
    EXPECT_TRUE(state.started);
    EXPECT_EQ(target, encounter->savedAreaObject(0));
}

TEST(CreatureVitality, restores_full_health_from_base_axis_with_permanent_bonuses) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 30, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(
        *record, SerializedIdentityContext::templateResource("end_trask"));

    EXPECT_EQ(30, creature->hitPoints());
    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(36, creature->currentHitPoints());
    EXPECT_EQ(30, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, restores_and_serializes_genuine_damage_on_base_axis) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());

    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(32, creature->currentHitPoints());
    EXPECT_EQ(26, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, restores_k1_and_k2_companion_witnesses_at_full_health) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto carth = k1.newCreature(
        *vitalityCreatureRecord(40, 40, 44, 12, 4),
        SerializedIdentityContext::templateResource("p_carth"));
    auto mission = k1.newCreature(
        *vitalityCreatureRecord(18, 18, 21, 12, 3),
        SerializedIdentityContext::templateResource("p_mission"));
    auto atton = k2.newCreature(
        *vitalityCreatureRecord(18, 18, 24, 14, 3),
        SerializedIdentityContext::templateResource("p_atton"));

    EXPECT_EQ(44, carth->currentHitPoints());
    EXPECT_EQ(44, carth->maxHitPoints());
    EXPECT_EQ(21, mission->currentHitPoints());
    EXPECT_EQ(21, mission->maxHitPoints());
    EXPECT_EQ(24, atton->currentHitPoints());
    EXPECT_EQ(24, atton->maxHitPoints());
}

TEST(CreatureVitality, temporary_combat_stats_do_not_change_permanent_vitality) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game k1(GameID::KotOR, "", engine.options(), engine.services(), console);
    Game k2(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto trask = k1.newCreature(
        *vitalityCreatureRecord(
            30, 30, 36, 12, 3, {FeatType::Toughness}),
        SerializedIdentityContext::templateResource("end_trask"));
    auto carth = k1.newCreature(
        *vitalityCreatureRecord(40, 40, 44, 12, 4),
        SerializedIdentityContext::templateResource("p_carth"));
    auto atton = k2.newCreature(
        *vitalityCreatureRecord(18, 18, 24, 14, 3),
        SerializedIdentityContext::templateResource("p_atton"));

    auto traskCon = std::make_shared<AbilityIncreaseEffect>(
        Ability::Constitution, 4);
    auto carthToughness = std::make_shared<BonusFeatEffect>(
        FeatType::MasterToughness);
    auto attonCon = std::make_shared<AbilityIncreaseEffect>(
        Ability::Constitution, 4);
    trask->applyEffect(traskCon, DurationType::Temporary, 30.0f);
    carth->applyEffect(carthToughness, DurationType::Temporary, 30.0f);
    atton->applyEffect(attonCon, DurationType::Temporary, 30.0f);

    EXPECT_EQ(12, trask->attributes().getAbilityScore(Ability::Constitution));
    EXPECT_EQ(16, trask->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(42, trask->maxHitPoints());
    EXPECT_EQ(30, trask->serializedCurrentHitPoints());
    EXPECT_FALSE(carth->attributes().hasFeat(FeatType::MasterToughness));
    EXPECT_TRUE(carth->hasEffectiveFeat(FeatType::MasterToughness));
    EXPECT_EQ(52, carth->maxHitPoints());
    EXPECT_EQ(32, carth->serializedCurrentHitPoints());
    EXPECT_EQ(14, atton->attributes().getAbilityScore(Ability::Constitution));
    EXPECT_EQ(18, atton->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(30, atton->maxHitPoints());
    EXPECT_EQ(18, atton->serializedCurrentHitPoints());

    trask->removeEffectApplication(trask->findEffectInstance(*traskCon)->applicationOrder);
    carth->removeEffectApplication(carth->findEffectInstance(*carthToughness)->applicationOrder);
    atton->removeEffectApplication(atton->findEffectInstance(*attonCon)->applicationOrder);
    EXPECT_EQ(12, trask->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_FALSE(carth->hasEffectiveFeat(FeatType::MasterToughness));
    EXPECT_EQ(14, atton->getEffectiveAbilityScore(Ability::Constitution));
    EXPECT_EQ(36, trask->maxHitPoints());
    EXPECT_EQ(44, carth->maxHitPoints());
    EXPECT_EQ(24, atton->maxHitPoints());
}

TEST(CreatureVitality, permanent_bonus_changes_preserve_damage) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());
    ASSERT_EQ(32, creature->currentHitPoints());

    creature->attributes().setAbilityScore(Ability::Constitution, 14);
    creature->recalculatePermanentVitality();
    EXPECT_EQ(39, creature->maxHitPoints());
    EXPECT_EQ(35, creature->currentHitPoints());
    EXPECT_EQ(26, creature->serializedCurrentHitPoints());

    creature->attributes().addFeat(FeatType::MasterToughness);
    creature->recalculatePermanentVitality();
    EXPECT_EQ(42, creature->maxHitPoints());
    EXPECT_EQ(35, creature->currentHitPoints());
    EXPECT_EQ(23, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, generated_character_starts_at_full_derived_vitality) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    auto creature = game.newCreature();
    creature->attributes().addClassLevels(soldier.clazz.get(), 1);
    creature->attributes().setAbilityScore(Ability::Constitution, 12);

    creature->initializeGeneratedVitality();

    EXPECT_EQ(10, creature->hitPoints());
    EXPECT_EQ(11, creature->maxHitPoints());
    EXPECT_EQ(11, creature->currentHitPoints());
    EXPECT_EQ(10, creature->serializedCurrentHitPoints());
}

TEST(CreatureVitality, creature_saved_at_zero_hit_points_loads_alive_with_the_rebuilt_pool) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    auto record = vitalityCreatureRecord(
        30, 0, 36, 12, 3, {FeatType::Toughness});
    auto creature = game.newCreature(*record, testModuleIdentity());

    EXPECT_EQ(36, creature->maxHitPoints());
    EXPECT_EQ(6, creature->currentHitPoints());
    EXPECT_EQ(0, creature->serializedCurrentHitPoints());
    EXPECT_FALSE(creature->isDead());
}

TEST(SavedRuntimeState, restores_saved_creature_death_from_current_hit_points) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 82))
                     .field(Gff::Field::newByte("IsPC", 0))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto creature = game.newCreature(*saved, testModuleIdentity());

    EXPECT_EQ(0, creature->currentHitPoints());
    EXPECT_TRUE(creature->isDead());
}

TEST(SavedRuntimeState, restores_retail_player_death_threshold_without_clamping_saved_hp) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto makeSavedPlayer = [](int16_t hitPoints, uint32_t objectId) {
        return Gff::Builder()
            .field(Gff::Field::newDword("ObjectId", objectId))
            .field(Gff::Field::newByte("IsPC", 1))
            .field(Gff::Field::newShort("CurrentHitPoints", hitPoints))
            .field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff))
            .build();
    };

    auto incapacitatedState = makeSavedPlayer(0, 0x7fffffff);
    auto incapacitated = game.newCreature(*incapacitatedState, testModuleIdentity());
    EXPECT_EQ(0, incapacitated->currentHitPoints());
    EXPECT_TRUE(incapacitated->isPC());
    EXPECT_FALSE(incapacitated->isDead());

    auto deadState = makeSavedPlayer(-10, 0x7ffffffe);
    auto dead = game.newCreature(*deadState, testModuleIdentity());
    EXPECT_EQ(-10, dead->currentHitPoints());
    EXPECT_TRUE(dead->isDead());
}


TEST(SavedRuntimeState, k1_zero_hp_pc_remains_dead_during_primary_player_publication) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 0x7ffffffe))
                     .field(Gff::Field::newByte("IsPC", 1))
                     .field(Gff::Field::newShort("MaxHitPoints", 12))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto player = game.newCreature(*saved, testModuleIdentity());

    // A player character dies at -10 in K1 as in K2. Publication must
    // preserve the saved state rather than healing the primary player.
    EXPECT_EQ(0, player->currentHitPoints());
    EXPECT_FALSE(player->isDead());
}
TEST(SavedRuntimeState, keeps_min_one_hp_creature_alive_when_saved_at_zero) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto saved = Gff::Builder()
                     .field(Gff::Field::newDword("ObjectId", 83))
                     .field(Gff::Field::newShort("CurrentHitPoints", 0))
                     .field(Gff::Field::newByte("Min1HP", 1))
                     .field(Gff::Field::newDword("Appearance_Type", 0))
                     .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                     .field(Gff::Field::newByte("BodyBag", 0xff))
                     .field(Gff::Field::newByte("PerceptionRange", 0xff))
                     .build();
    auto creature = game.newCreature(*saved, testModuleIdentity());

    EXPECT_EQ(1, creature->currentHitPoints());
    EXPECT_FALSE(creature->isDead());
}

TEST(SavedRuntimeState, detached_creatures_keep_nested_item_ids_owner_scoped) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto savedItem = Gff::Builder()
                         .type(1u << InventorySlots::body)
                         .field(Gff::Field::newDword("ObjectId", 218))
                         .field(Gff::Field::newInt("BaseItem", 2))
                         .field(Gff::Field::newList("PropertiesList", {}))
                         .build();
    auto detachedCreature = Gff::Builder()
                                .field(Gff::Field::newDword("Appearance_Type", 0))
                                .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                                .field(Gff::Field::newByte("BodyBag", 0xff))
                                .field(Gff::Field::newByte("PerceptionRange", 0xff))
                                .field(Gff::Field::newList("Equip_ItemList", {savedItem}))
                                .build();

    auto first = game.newCreature();
    first->deserialize(*detachedCreature, testDetachedIdentity());
    auto second = game.newCreature();
    EXPECT_NO_THROW(second->deserialize(*detachedCreature, testDetachedIdentity()));

    auto firstItem = first->getEquippedItem(InventorySlots::body);
    auto secondItem = second->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(firstItem);
    ASSERT_TRUE(secondItem);
    EXPECT_NE(218u, firstItem->id());
    EXPECT_NE(218u, secondItem->id());
    EXPECT_NE(firstItem->id(), secondItem->id());
    EXPECT_FALSE(game.getObjectById(218));
}


TEST(SavedRuntimeState, primary_health_publication_does_not_recover_unrelated_pc) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto makePlayer = [](uint32_t id, int16_t maxHitPoints, bool primary) {
        return Gff::Builder()
            .field(Gff::Field::newDword("ObjectId", id))
            .field(Gff::Field::newByte("IsPC", 1))
            .field(Gff::Field::newByte("Mod_IsPrimaryPlr", primary))
            .field(Gff::Field::newShort("MaxHitPoints", maxHitPoints))
            .field(Gff::Field::newShort("CurrentHitPoints", 0))
            .field(Gff::Field::newDword("Appearance_Type", 0))
            .field(Gff::Field::newWord("SoundSetFile", 0xffff))
            .field(Gff::Field::newByte("BodyBag", 0xff))
            .field(Gff::Field::newByte("PerceptionRange", 0xff))
            .build();
    };

    auto modulePlayer = makePlayer(0x7ffffffe, 20, false);
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_PlayerList", {modulePlayer}))
                   .build();
    auto pc = makePlayer(0x7fffffff, 36, true);
    auto availableNpc = Gff::Builder()
                            .field(Gff::Field::newByte("PT_NPC_AVAIL", 1))
                            .field(Gff::Field::newByte("PT_NPC_SELECT", 1))
                            .build();
    auto partyTable = Gff::Builder()
                          .field(Gff::Field::newInt("PT_CONTROLLED_NP", 0))
                          .field(Gff::Field::newByte("PT_NUM_MEMBERS", 0))
                          .field(Gff::Field::newList("PT_MEMBERS", {}))
                          .field(Gff::Field::newList(
                              "PT_AVAIL_NPCS", {availableNpc}))
                          .build();

    TestGameModule::publishPartyRuntimeState(game, *ifo, partyTable, pc);

    auto moduleRuntime = game.party().player();
    auto actual = game.party().actualPlayer();
    ASSERT_TRUE(moduleRuntime);
    ASSERT_TRUE(actual);
    EXPECT_NE(moduleRuntime, actual);
    EXPECT_EQ(0, moduleRuntime->currentHitPoints());
    EXPECT_EQ(0, actual->currentHitPoints());
    EXPECT_FALSE(actual->isDead());
}

TEST(CreatureVitality, primary_player_publication_preserves_saved_damage) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    // The tables are read at start-up; the others are missing.
    EXPECT_CALL(engine.resourceModule().twoDas(),
                get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                          "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                          "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                          "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                          "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                          "aiscripts", "dialoganimations", "animations", "encdifficulty")))
        .Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    // Creature loading keeps only feats defined in the feat table.
    ON_CALL(static_cast<MockFeats &>(engine.services().game.feats), get(FeatType::Toughness))
        .WillByDefault(Return(std::make_shared<Feat>()));

    // The player character's maximum comes from its per-level hit dice.
    auto savedPlayer = vitalityCreatureRecord(
        30, 26, 36, 12, 3, {FeatType::Toughness}, true, {10, 10, 10});
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList(
                       "Mod_PlayerList", {savedPlayer}))
                   .build();

    TestGameModule::publishPartyRuntimeState(
        game, *ifo, nullptr, nullptr);

    auto player = game.party().actualPlayer();
    ASSERT_TRUE(player);
    EXPECT_EQ(36, player->maxHitPoints());
    EXPECT_EQ(32, player->currentHitPoints());
    EXPECT_EQ(26, player->serializedCurrentHitPoints());
}

// The tables a worn item's Constitution of four points is read from.
static void expectWornConstitutionTables(TestEngine &engine) {
    // The other tables are empty.
    EXPECT_CALL(engine.resourceModule().twoDas(), get(_))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("racialtypes"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"stradjust", "dexadjust", "conadjust", "intadjust", "wisadjust", "chaadjust"})
                .row({"0", "0", "0", "0", "0", "0"})
                .build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("iprp_costtable"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder().columns({"name"}).row({"iprp_bonuscost"}).build())));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("iprp_bonuscost"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder().columns({"value"}).row({"4"}).build())));
}

static std::shared_ptr<Gff> wornConstitutionItem() {
    auto constitution = Gff::Builder()
                            .field(Gff::Field::newWord("PropertyName", static_cast<uint16_t>(ItemProperty::AbilityBonus)))
                            .field(Gff::Field::newWord("Subtype", static_cast<uint16_t>(Ability::Constitution)))
                            .field(Gff::Field::newByte("CostTable", 0))
                            .field(Gff::Field::newWord("CostValue", 0))
                            .field(Gff::Field::newByte("ChanceAppear", 100))
                            .build();
    return Gff::Builder()
        .type(1u << InventorySlots::body)
        .field(Gff::Field::newDword("ObjectId", 218))
        .field(Gff::Field::newInt("BaseItem", 2))
        .field(Gff::Field::newList("PropertiesList", {constitution}))
        .build();
}

TEST(CreatureVitality, saved_player_wearing_constitution_loads_as_saved) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    expectWornConstitutionTables(engine);
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    // Ten levels of ten, Constitution 12: 110, and 130 with the item's four
    // points of Constitution. The record leaves the maximum out: 5 of 130,
    // which without the item is past death. A script held the player in a loop.
    auto savedPlayer = vitalityCreatureRecord(
        100, -25, 130, 12, 10, {}, true, std::vector<int>(10, 10));
    savedPlayer->fields().push_back(Gff::Field::newList("Equip_ItemList", {wornConstitutionItem()}));
    savedPlayer->fields().push_back(Gff::Field::newList("EffectList", {}));
    savedPlayer->fields().push_back(Gff::Field::newInt("Animation", 10156));
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_PlayerList", {savedPlayer}))
                   .build();

    TestGameModule::publishPartyRuntimeState(game, *ifo, nullptr, nullptr);
    auto player = game.party().actualPlayer();
    ASSERT_TRUE(player);
    player->bindSavedRuntimeState();
    player->publishSavedRuntimeState();

    EXPECT_EQ(130, player->maxHitPoints());
    EXPECT_EQ(5, player->currentHitPoints());
    EXPECT_EQ(-25, player->serializedCurrentHitPoints());
    EXPECT_FALSE(player->isDead());
    EXPECT_FALSE(player->liesDead());
    EXPECT_EQ(std::optional<int>(10156), TestGameModule::savedScriptLoop(*player));
}

TEST(CreatureVitality, creature_kept_at_one_hit_point_wearing_constitution_is_read_as_recorded) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::TSL, "", engine.options(), engine.services(), console);
    VitalityTestClass soldier(10);
    EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
        .WillRepeatedly(Return(soldier.clazz));
    expectWornConstitutionTables(engine);
    engine.initCombatTables();
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    // As the saved player's: 5 of 130, and of 110 without the item, where the
    // creature shows the 1 it is kept at. It has no saved state to wait for.
    auto record = vitalityCreatureRecord(100, -25, 130, 12, 10);
    record->fields().push_back(Gff::Field::newByte("Min1HP", 1));
    record->fields().push_back(Gff::Field::newList("Equip_ItemList", {wornConstitutionItem()}));

    auto creature = game.newCreature(*record, SerializedIdentityContext::templateResource("worn"));

    EXPECT_EQ(130, creature->maxHitPoints());
    EXPECT_EQ(5, creature->currentHitPoints());
}

// A saved temporary effect of four points on Constitution.
static std::shared_ptr<Gff> savedConstitutionEffect(uint16_t type) {
    auto integer = [](int value) {
        return Gff::Builder().type(3).field(Gff::Field::newInt("Value", value)).build();
    };
    return Gff::Builder()
        .type(2)
        .field(Gff::Field::newDword64("Id", 10))
        .field(Gff::Field::newWord("Type", type))
        .field(Gff::Field::newWord("SubType", static_cast<uint16_t>(DurationType::Temporary)))
        .field(Gff::Field::newFloat("Duration", 60.0f))
        .field(Gff::Field::newDword("CreatorId", kSavedEffectInvalidObjectId))
        .field(Gff::Field::newInt("NumIntegers", 2))
        .field(Gff::Field::newList("IntList", {integer(static_cast<int>(Ability::Constitution)), integer(4)}))
        .build();
}

// A TSL game whose soldiers gain ten hit points a level, with the tables a
// worn item's Constitution is read from. Its creatures have ten levels and
// Constitution 12: 110 hit points, 130 with four points of Constitution more
// and 90 with four fewer.
struct LoadedVitalityFixture {
    TestEngine engine;
    StubConsole console;
    std::unique_ptr<Game> game;
    std::optional<VitalityTestClass> soldier;

    LoadedVitalityFixture() {
        engine.init();
        game = std::make_unique<Game>(GameID::TSL, "", engine.options(), engine.services(), console);
        soldier.emplace(10);
        EXPECT_CALL(engine.gameModule().classes(), get(ClassType::Soldier))
            .WillRepeatedly(Return(soldier->clazz));
        expectWornConstitutionTables(engine);
        engine.initCombatTables();
        EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
        EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    }

    // A record whose saved hit points leave out the \p maximum it was saved with.
    static std::shared_ptr<Gff> record(int hitPoints, int maximum, bool player, int animation,
                                       std::vector<std::shared_ptr<Gff>> effects = {}) {
        auto result = vitalityCreatureRecord(100, hitPoints - maximum + 100, maximum, 12, 10, {}, player,
                                             player ? std::vector<int>(10, 10) : std::vector<int>());
        result->fields().push_back(Gff::Field::newList("EffectList", std::move(effects)));
        result->fields().push_back(Gff::Field::newInt("Animation", animation));
        return result;
    }

    // The module's saved player, in the party, once its saved state is published.
    std::shared_ptr<Creature> loadPlayer(const std::shared_ptr<Gff> &saved) {
        auto ifo = Gff::Builder()
                       .field(Gff::Field::newList("Mod_PlayerList", {saved}))
                       .build();
        TestGameModule::publishPartyRuntimeState(*game, *ifo, nullptr, nullptr);
        auto player = game->party().actualPlayer();
        player->bindSavedRuntimeState();
        player->publishSavedRuntimeState();
        return player;
    }

    // A saved creature outside the party, once its saved state is published.
    std::shared_ptr<Creature> loadCreature(const Gff &saved) {
        auto creature = game->newCreature(saved, testModuleIdentity());
        creature->bindSavedRuntimeState();
        creature->publishSavedRuntimeState();
        return creature;
    }
};

// The animation IDs of the pause and of the first two dead poses.
static constexpr int kSavedPause = 10000;
static constexpr int kSavedDead = 10006;
static constexpr int kSavedDead1 = 10008;

TEST(CreatureVitality, downed_party_member_loads_downed) {
    LoadedVitalityFixture fixture;

    auto player = fixture.loadPlayer(LoadedVitalityFixture::record(-11, 110, true, kSavedDead1));

    EXPECT_EQ(-11, player->currentHitPoints());
    EXPECT_FALSE(player->isDead());
    EXPECT_TRUE(player->isTemporarilyDead());
    EXPECT_TRUE(player->liesDead());
}

TEST(CreatureVitality, dead_creature_outside_the_party_loads_dead) {
    LoadedVitalityFixture fixture;

    auto creature = fixture.loadCreature(*LoadedVitalityFixture::record(-11, 110, false, kSavedDead));

    EXPECT_EQ(-11, creature->currentHitPoints());
    EXPECT_TRUE(creature->isDead());
    EXPECT_TRUE(creature->liesDead());
}

TEST(CreatureVitality, saved_constitution_bonus_counts_once_the_effects_are_back) {
    LoadedVitalityFixture fixture;

    // 5 of 130: of the 110 without the bonus, past death.
    auto player = fixture.loadPlayer(LoadedVitalityFixture::record(
        5, 130, true, kSavedPause, {savedConstitutionEffect(SavedEffectTypes::abilityIncrease)}));

    EXPECT_EQ(130, player->maxHitPoints());
    EXPECT_EQ(5, player->currentHitPoints());
    EXPECT_EQ(-25, player->serializedCurrentHitPoints());
    EXPECT_FALSE(player->isDead());
    EXPECT_FALSE(player->liesDead());
}

TEST(CreatureVitality, saved_poison_stays_on_one_whom_a_saved_constitution_bonus_keeps_alive) {
    LoadedVitalityFixture fixture;
    auto poison = Gff::Builder()
                      .type(2)
                      .field(Gff::Field::newDword64("Id", 9))
                      .field(Gff::Field::newWord("Type", SavedEffectTypes::poison))
                      .field(Gff::Field::newWord("SubType", static_cast<uint16_t>(DurationType::Temporary)))
                      .field(Gff::Field::newFloat("Duration", 60.0f))
                      .field(Gff::Field::newDword("CreatorId", kSavedEffectInvalidObjectId))
                      .build();

    // The poison comes back first, while 5 of 130 is still 15 below nothing.
    auto player = fixture.loadPlayer(LoadedVitalityFixture::record(
        5, 130, true, kSavedPause, {poison, savedConstitutionEffect(SavedEffectTypes::abilityIncrease)}));

    EXPECT_TRUE(player->isPoisoned());
    EXPECT_EQ(5, player->currentHitPoints());
    EXPECT_FALSE(player->liesDead());
}

TEST(CreatureVitality, saved_constitution_penalty_leaves_the_dead_dead_without_dying_again) {
    LoadedVitalityFixture fixture;
    TestGameModule::setActiveModule(*fixture.game, true);

    // A corpse at -11 of 90: of the 110 without the penalty, it stands at 9.
    auto creature = fixture.loadCreature(*LoadedVitalityFixture::record(
        -11, 90, false, kSavedDead, {savedConstitutionEffect(SavedEffectTypes::abilityDecrease)}));

    EXPECT_EQ(90, creature->maxHitPoints());
    EXPECT_EQ(-11, creature->currentHitPoints());
    EXPECT_TRUE(creature->isDead());
    EXPECT_TRUE(creature->liesDead());
    // No death is queued for it.
    EXPECT_EQ(0u, fixture.game->module()->pendingSavedEventCount());
}

TEST(CreatureVitality, saved_constitution_penalty_leaves_a_downed_party_member_downed_without_dying_again) {
    LoadedVitalityFixture fixture;
    TestGameModule::setActiveModule(*fixture.game, true);

    auto player = fixture.loadPlayer(LoadedVitalityFixture::record(
        -11, 90, true, kSavedDead1, {savedConstitutionEffect(SavedEffectTypes::abilityDecrease)}));

    EXPECT_EQ(90, player->maxHitPoints());
    EXPECT_EQ(-11, player->currentHitPoints());
    EXPECT_FALSE(player->isDead());
    EXPECT_TRUE(player->isTemporarilyDead());
    EXPECT_TRUE(player->liesDead());
    EXPECT_EQ(0u, fixture.game->module()->pendingSavedEventCount());
}

TEST(CreatureVitality, saved_creature_kept_at_one_hit_point_wearing_constitution_loads_the_same_each_time) {
    // 5 of 130: of the 110 without the item, where it shows the 1 it is kept at.
    int hitPoints = 5;
    int maximum = 130;
    for (int load = 0; load < 3; ++load) {
        LoadedVitalityFixture fixture;
        auto saved = LoadedVitalityFixture::record(hitPoints, maximum, false, kSavedPause);
        saved->fields().push_back(Gff::Field::newByte("Min1HP", 1));
        saved->fields().push_back(Gff::Field::newList("Equip_ItemList", {wornConstitutionItem()}));

        auto creature = fixture.loadCreature(*saved);

        hitPoints = creature->currentHitPoints();
        maximum = creature->maxHitPoints();
        EXPECT_EQ(5, hitPoints);
        EXPECT_EQ(130, maximum);
        EXPECT_EQ(-25, creature->serializedCurrentHitPoints());
    }
}

TEST(SavedRuntimeState, keeps_module_owned_items_authoritative_and_detached_inventory_local) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get("appearance"))
        .WillRepeatedly(Return(makeAppearanceTable()));
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(makeBaseItemsTable()));
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());

    auto savedLongsword = Gff::Builder()
                              .type(1u << InventorySlots::body)
                              .field(Gff::Field::newDword("ObjectId", 15))
                              .field(Gff::Field::newCExoString("Tag", "g_w_lngswrd01"))
                              .field(Gff::Field::newInt("BaseItem", 2))
                              .field(Gff::Field::newWord("StackSize", 2))
                              .field(Gff::Field::newList("PropertiesList", {}))
                              .build();
    auto savedPlayer = Gff::Builder()
                           .field(Gff::Field::newDword("ObjectId", 2147483646u))
                           .field(Gff::Field::newDword("Appearance_Type", 0))
                           .field(Gff::Field::newWord("SoundSetFile", 0xffff))
                           .field(Gff::Field::newByte("BodyBag", 0xff))
                           .field(Gff::Field::newByte("PerceptionRange", 0xff))
                           .field(Gff::Field::newList("Equip_ItemList", {savedLongsword}))
                           .build();
    auto ifo = Gff::Builder()
                   .field(Gff::Field::newList("Mod_PlayerList", {savedPlayer}))
                   .build();

    TestGameModule::publishPartyRuntimeState(game, *ifo, nullptr, nullptr);

    auto player = game.party().actualPlayer();
    ASSERT_TRUE(player);
    auto equipped = player->getEquippedItem(InventorySlots::body);
    ASSERT_TRUE(equipped);
    EXPECT_NE(15u, equipped->id());
    EXPECT_FALSE(game.getObjectById(15));
    EXPECT_EQ(equipped, game.getObjectBySavedId(15));

    auto inventory = Gff::Builder()
                         .field(Gff::Field::newList("ItemList", {savedLongsword}))
                         .build();
    TestGameModule::deserializeInventory(game, *inventory);

    ASSERT_EQ(1, player->items().size());
    auto carried = player->items().front();
    EXPECT_NE(15u, carried->id());
    EXPECT_NE(equipped->id(), carried->id());
    EXPECT_FALSE(game.getObjectById(15));
    EXPECT_EQ(equipped, game.getObjectBySavedId(15));

    auto savedWorldItem = Gff::Builder()
                              .field(Gff::Field::newDword("ObjectId", 15))
                              .build();
    EXPECT_THROW(game.newItem(*savedWorldItem, testModuleIdentity()), ValidationException);
}

namespace {

// KotOR II routine numbers, as the shipped scripts encode them.
constexpr int kRemoveHeartbeatRoutine = 866;
constexpr int kSetLocalBooleanRoutine = 680;

// An arbitrary local slot the heartbeat script writes to so the test can see
// how far the script got.
constexpr int kReachedEndFlag = 7;

std::map<std::string, int> &heartbeatDispatches() {
    static std::map<std::string, int> counts;
    return counts;
}

std::shared_ptr<TwoDA> makePlaceablesTable() {
    TwoDA::Builder builder;
    builder.columns({"modelname"});
    // No model is resolvable for this row, so appearance loading stops before
    // it needs a scene node.
    builder.row({"plc_footlker"});
    return std::shared_ptr<TwoDA>(builder.build());
}

// A placeable in the shape the game loads one: a UTP names its heartbeat in
// OnHeartbeat, not in the base object's ScriptHeartbeat field.
std::shared_ptr<Gff> makeHeartbeatPlaceableGff(
    std::string tag,
    std::string onHeartbeat,
    std::string onUsed = "") {

    auto builder = Gff::Builder();
    builder.field(Gff::Field::newCExoString("Tag", std::move(tag)));
    builder.field(Gff::Field::newDword("Appearance", 0));
    // A placeable with no hit points left is dead and runs no heartbeat.
    builder.field(Gff::Field::newShort("CurrentHP", 1));
    if (!onHeartbeat.empty()) {
        builder.field(Gff::Field::newResRef("OnHeartbeat", std::move(onHeartbeat)));
    }
    if (!onUsed.empty()) {
        builder.field(Gff::Field::newResRef("OnUsed", std::move(onUsed)));
    }
    return builder.build();
}

// The shape the shipped k_plc_tres* heartbeats use: do the one-off work, then
// hand OBJECT_SELF to RemoveHeartbeat. Arguments are pushed so that argument 0
// ends up on top of the stack.
std::shared_ptr<script::ScriptProgram> makeSelfRemovingHeartbeat(const std::string &resRef) {
    auto program = std::make_shared<script::ScriptProgram>(resRef);
    program->add(script::Instruction::newCONSTO(script::kObjectSelf));
    program->add(script::Instruction::newACTION(kRemoveHeartbeatRoutine, 1));
    // Executed after the removal, so a heartbeat that removes itself is still
    // seen through to the end.
    program->add(script::Instruction::newCONSTI(1));
    program->add(script::Instruction::newCONSTI(kReachedEndFlag));
    program->add(script::Instruction::newCONSTO(script::kObjectSelf));
    program->add(script::Instruction::newACTION(kSetLocalBooleanRoutine, 3));
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

// A heartbeat that does nothing, for the objects a test only needs to keep
// ticking.
std::shared_ptr<script::ScriptProgram> makeInertScript(const std::string &resRef) {
    auto program = std::make_shared<script::ScriptProgram>(resRef);
    program->add(script::Instruction(script::InstructionType::RETN));
    return program;
}

// Serve a program for resRef and count how many times it is dispatched. Area
// heartbeat dispatch fetches the program once per run, which is what makes the
// fetch count the dispatch count.
void serveScript(
    TestEngine &engine,
    const std::string &resRef,
    std::shared_ptr<script::ScriptProgram> program) {

    heartbeatDispatches()[resRef] = 0;
    EXPECT_CALL(engine.resourceModule().scripts(), get(resRef))
        .Times(AnyNumber())
        .WillRepeatedly(Invoke([program](const std::string &key) {
            ++heartbeatDispatches()[key];
            return program;
        }));
}

int dispatchesOf(const std::string &resRef) {
    return heartbeatDispatches()[resRef];
}

struct HeartbeatFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::TSL, "", engine.options(), engine.services(), console};
    std::shared_ptr<Area> area;

    HeartbeatFixture() {
        testSceneGraph(engine);
        EXPECT_CALL(engine.resourceModule().twoDas(), get("placeables"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makePlaceablesTable()));
        // Appearance loading looks the model up and stops when there is none;
        // these tests never need a scene node.
        EXPECT_CALL(engine.resourceModule().models(), get("plc_footlker"))
            .Times(AnyNumber());
        // Heartbeat dispatch runs scripts through the game's own script runner.
        game.initLocalServices();
        area = game.newArea();
        TestGameModule::setActiveModuleArea(game, area);
    }

    std::shared_ptr<Placeable> addPlaceable(
        std::string tag,
        std::string onHeartbeat,
        std::string onUsed = "") {

        auto placeable = game.newPlaceable();
        placeable->deserialize(*makeHeartbeatPlaceableGff(
            std::move(tag), std::move(onHeartbeat), std::move(onUsed)),
            SerializedIdentityContext::templateResource());
        area->add(placeable);
        return placeable;
    }

    // Advance the area far enough to cross one heartbeat interval.
    void tickHeartbeat(int times = 1) {
        for (int i = 0; i < times; ++i) {
            area->update(kHeartbeatInterval);
        }
    }
};

} // namespace

// A. The shipped pattern: a placeable's heartbeat removes its own heartbeat
// script. It runs once, and the area's heartbeat cadence never runs it again,
// however long the object stays around.
TEST(RemoveHeartbeat, should_stop_further_heartbeats_on_the_object_that_removed_its_own) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_treasure", makeSelfRemovingHeartbeat("k_plc_treasure"));
    auto placeable = fixture.addPlaceable("treasure", "k_plc_treasure");
    ASSERT_EQ("k_plc_treasure", placeable->getOnHeartbeat());

    fixture.tickHeartbeat();

    // It ran, and it ran all the way through: the routine after RemoveHeartbeat
    // still took effect, so removal does not abort the heartbeat in progress.
    EXPECT_EQ(1, dispatchesOf("k_plc_treasure"));
    EXPECT_TRUE(placeable->getLocalBoolean(kReachedEndFlag));

    // The slot is empty, which is what takes the object out of dispatch.
    EXPECT_TRUE(placeable->getOnHeartbeat().empty());

    // Removal holds for the rest of the object's life, not just one interval.
    fixture.tickHeartbeat(5);

    EXPECT_EQ(1, dispatchesOf("k_plc_treasure"));
}

// B. Only the heartbeat slot is cleared. The same object's other event scripts
// are untouched and still dispatch - shipped treasure placeables carry OnUsed,
// OnOpen and OnMeleeAttacked scripts alongside the heartbeat they remove.
TEST(RemoveHeartbeat, should_leave_the_other_event_scripts_on_the_object_alone) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_hb", makeSelfRemovingHeartbeat("k_plc_hb"));
    serveScript(fixture.engine, "k_plc_used", makeInertScript("k_plc_used"));
    auto placeable = fixture.addPlaceable("treasure", "k_plc_hb", "k_plc_used");

    fixture.tickHeartbeat();
    ASSERT_TRUE(placeable->getOnHeartbeat().empty());

    placeable->runOnUsed(nullptr);

    EXPECT_EQ(1, dispatchesOf("k_plc_used"));
}

// C. Removal is per object. A second placeable running the very same heartbeat
// script keeps being dispatched after the first one removes its own.
TEST(RemoveHeartbeat, should_not_disturb_the_heartbeat_of_another_object) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_selfrem", makeSelfRemovingHeartbeat("k_plc_selfrem"));
    serveScript(fixture.engine, "k_plc_keeps", makeInertScript("k_plc_keeps"));
    auto remover = fixture.addPlaceable("remover", "k_plc_selfrem");
    auto bystander = fixture.addPlaceable("bystander", "k_plc_keeps");

    fixture.tickHeartbeat(3);

    EXPECT_EQ(1, dispatchesOf("k_plc_selfrem"));
    EXPECT_TRUE(remover->getOnHeartbeat().empty());

    // The bystander ran its heartbeat and still has its script. World time
    // stands still here, so only the first, unstamped run happens.
    EXPECT_EQ(1, dispatchesOf("k_plc_keeps"));
    EXPECT_EQ("k_plc_keeps", bystander->getOnHeartbeat());
}

// D. Routine 866 is registered for KotOR II and tolerates an object that has no
// heartbeat script to begin with.
TEST(RemoveHeartbeat, routine_866_is_a_no_op_on_an_object_without_a_heartbeat) {
    HeartbeatFixture fixture;
    Routines routines(GameID::TSL, &fixture.game, &fixture.engine.services());
    routines.init();
    script::Routine &routine = routines.get(kRemoveHeartbeatRoutine);
    ASSERT_EQ("RemoveHeartbeat", routine.name());

    auto placeable = fixture.addPlaceable("plain", "");
    ASSERT_TRUE(placeable->getOnHeartbeat().empty());

    script::ExecutionContext ctx;
    auto result = routine.invoke({script::Variable::ofObject(placeable->id())}, ctx);

    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_TRUE(placeable->getOnHeartbeat().empty());
}

// E. The routine belongs to KotOR II only - it is absent from the KotOR I
// nwscript, and its table stops short of 866 entirely.
TEST(RemoveHeartbeat, is_not_registered_for_kotor_one) {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    Routines k1(GameID::KotOR, &game, &engine.services());
    k1.init();
    EXPECT_THROW(k1.get(kRemoveHeartbeatRoutine), std::out_of_range);

    Routines k2(GameID::TSL, &game, &engine.services());
    k2.init();
    EXPECT_EQ("RemoveHeartbeat", k2.get(kRemoveHeartbeatRoutine).name());
}

// A placeable keeps its last user, and GetLastUsedBy reports it in a script
// the placeable runs after its OnUsed. A conversation the use starts tests the
// user in its conditions: K1's Kashyyyk swoop (k_pkas_check2,
// GetItemPossessedBy(GetLastUsedBy(), "kas25_datapad")).
TEST(PlaceableLastUsedBy, get_last_used_by_reports_the_last_user_after_the_use_script) {
    HeartbeatFixture fixture;
    serveScript(fixture.engine, "k_plc_used", makeInertScript("k_plc_used"));
    auto swoop = fixture.addPlaceable("swoop", "", "k_plc_used");
    auto user = fixture.game.newCreature();
    fixture.area->add(user);
    Routines routines(GameID::TSL, &fixture.game, &fixture.engine.services());
    routines.init();
    script::Routine &routine = routines.get(routines.getIndexByName("GetLastUsedBy"));
    auto lastUsedBy = [&]() {
        script::ExecutionContext ctx;
        ctx.routines = &routines;
        ctx.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(swoop->id()));
        return routine.invoke({}, ctx).objectId;
    };
    EXPECT_EQ(script::kObjectInvalid, swoop->lastUsedBy());
    EXPECT_EQ(script::kObjectInvalid, lastUsedBy());

    swoop->runOnUsed(user);

    EXPECT_EQ(1, dispatchesOf("k_plc_used"));
    EXPECT_EQ(user->id(), swoop->lastUsedBy());
    EXPECT_EQ(user->id(), lastUsedBy());
}


namespace {

// Door action routine numbers, registered for both games.
constexpr int kActionOpenDoor = 43;
constexpr int kActionCloseDoor = 44;

// Invoke a door action routine the way a script does: by number, with the
// caller the engine would have supplied.
script::Variable invokeDoorRoutine(
    Routines &routines,
    int routine,
    const std::shared_ptr<Object> &caller,
    const std::shared_ptr<Object> &target) {

    script::ExecutionContext ctx;
    ctx.args.emplace_back(script::ArgKind::Caller, script::Variable::ofObject(caller->id()));
    return routines.get(routine).invoke({script::Variable::ofObject(target->id())}, ctx);
}

struct DoorTargetFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    Routines routines {GameID::KotOR, &game, &engine.services()};

    DoorTargetFixture() {
        testSceneGraph(engine);
        routines.init();
    }
};

} // namespace

// A non-door target is rejected by argument validation, so nothing is queued on
// the caller. ActionCloseDoor takes a generic object in nwscript, so a script
// can name anything at all here.
TEST(CloseDoorTarget, should_reject_a_non_door_target) {
    DoorTargetFixture fixture;
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    auto notADoor = fixture.game.newPlaceable();

    auto result = invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);

    EXPECT_EQ(script::VariableType::Void, result.type);
    EXPECT_TRUE(caller->actions().empty());
}

// The same rejection for a caller that is not a creature. Without validation
// this is the path that skipped the approach and went straight to closing the
// target, so it has to be covered separately from the creature case.
TEST(CloseDoorTarget, should_reject_a_non_door_target_for_a_non_creature_caller) {
    DoorTargetFixture fixture;
    auto caller = fixture.game.newPlaceable();
    auto notADoor = fixture.game.newPlaceable();

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);

    EXPECT_TRUE(caller->actions().empty());
}

// A real door is queued and closed as before.
TEST(CloseDoorTarget, should_close_a_door_the_actor_has_reached) {
    DoorTargetFixture fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine);
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    // Use range is measured only between objects in the same area.
    auto area = fixture.game.newArea();
    area->add(door);
    area->add(caller);
    door->open();
    ASSERT_TRUE(door->isOpen());

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, door);
    ASSERT_EQ(1u, caller->actions().size());
    auto action = caller->actions().front();

    action->execute(action, *caller, 1.0f);

    EXPECT_TRUE(action->isCompleted());
    EXPECT_FALSE(door->isOpen());
    EXPECT_EQ(DoorState::Closed, door->state());
}

// Out of range the action stays in progress and the door is left alone, which
// is what separates an honored action from a dropped one.
TEST(CloseDoorTarget, should_keep_approaching_a_door_that_is_out_of_reach) {
    DoorTargetFixture fixture;
    auto door = makePlainDoor(fixture.game, fixture.engine, /*locked=*/false, /*onOpen=*/"",
                              glm::vec3(50.0f, 0.0f, 0.0f));
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    // Use range is measured only between objects in the same area.
    auto area = fixture.game.newArea();
    area->add(door);
    area->add(caller);
    caller->setMovementRestricted(true);
    door->open();

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, door);
    ASSERT_EQ(1u, caller->actions().size());
    auto action = caller->actions().front();

    action->execute(action, *caller, 1.0f);

    EXPECT_FALSE(action->isCompleted());
    EXPECT_TRUE(door->isOpen());
}

// Both door routines apply the same validation to the same bad target.
TEST(CloseDoorTarget, opens_and_closes_reject_a_non_door_target_alike) {
    DoorTargetFixture fixture;
    auto caller = makeMovingCreature(fixture.game, fixture.engine);
    auto notADoor = fixture.game.newPlaceable();

    invokeDoorRoutine(fixture.routines, kActionOpenDoor, caller, notADoor);
    EXPECT_TRUE(caller->actions().empty());

    invokeDoorRoutine(fixture.routines, kActionCloseDoor, caller, notADoor);
    EXPECT_TRUE(caller->actions().empty());
}


void reone::game::TestGameModule::stopMovement(Game &game) {
    game.stopMovement();
}

void reone::game::TestGameModule::loadModulePlayer(Module &module) {
    module.loadPlayer();
}

namespace {

// A module with the area, cameras and player a loaded one has, which is what
// the movement stop actually reaches.
struct StopMovementFixture {
    TestEngine &engine = testEngine();
    StubConsole console;
    Game game;

    explicit StopMovementFixture(GameID gameId = GameID::KotOR) :
        game(gameId, "", engine.options(), engine.services(), console) {
        testSceneGraph(engine);
        // The tables are read at start-up; the others are missing.
        EXPECT_CALL(engine.resourceModule().twoDas(),
                    get(AnyOf(StartsWith("iprp_"), "gameeffects", "forceshields", "forceadjust",
                              "excitedduration", "poison", "statescripts", "removefxondeath", "exptable",
                              "xptable", "npc", "appearancesndset", "weaponsounds", "placeableobjsnds",
                              "bodybag", "traps", "fractionalcr", "regeneration", "racialtypes", "ranges",
                              "effecticon", "itemvalue", "videoeffects", "stringtokens", "tutorial", "feedbacktext",
                              "aiscripts", "dialoganimations", "animations", "encdifficulty")))
            .Times(AnyNumber());
        // Every creature update searches for mines with its Awareness rank and
        // regenerates; trigger trap data is read where present.
        ON_CALL(static_cast<MockSkills &>(engine.services().game.skills), get(_))
            .WillByDefault(Return(nullptr));
        EXPECT_CALL(engine.resourceModule().twoDas(), get("regeneration"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().build())));
        engine.initCombatTables();
        EXPECT_CALL(engine.resourceModule().twoDas(), get("traps")).Times(AnyNumber());
        // Finishing a conversation runs each area creature's end-dialogue
        // script, which these creatures leave empty.
        EXPECT_CALL(engine.resourceModule().scripts(), get("")).Times(AnyNumber());
    }

    std::shared_ptr<Creature> bringUpModule() {
        auto area = game.newArea();
        area->initCameras(glm::vec3(0.0f), 0.0f);
        TestGameModule::setActiveModuleArea(game, area);
        TestGameModule::loadModulePlayer(*game.module());

        auto leader = makeMovingCreature(game, engine);
        // This navigation-only template omits vitality. Keep this fixture alive
        // when exercising the real Object::update/action path.
        leader->setMaxHitPoints(10);
        leader->setCurrentHitPoints(10);
        game.party().addMember(kNpcPlayer, leader);
        game.party().setPlayer(leader);
        area->add(leader);
        return leader;
    }
};

} // namespace

// A pause is taken, and let go, as its frame ends; a menu holds the world from
// the input before its frame, and lets it go there too. Either way the world
// lives through the time it was not held, and no other.
TEST(WorldClock, the_world_lives_through_the_time_no_pause_or_menu_held_it) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    auto &game = fixture.game;
    game.openInGame();
    const auto start = game.worldTimeMilliseconds();
    const auto lived = [&]() { return game.worldTimeMilliseconds() - start; };

    game.setPaused(true);
    game.update(.125f);
    EXPECT_EQ(125u, lived());
    game.update(.5f);
    game.setPaused(false);
    game.update(.5f);
    EXPECT_EQ(125u, lived());
    game.update(.125f);
    EXPECT_EQ(250u, lived());

    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::Container));
    game.update(.125f);
    game.update(.5f);
    EXPECT_EQ(250u, lived());
    TestGameModule::setCurrentScreen(game, static_cast<int>(Game::Screen::InGame));
    game.update(.5f);
    EXPECT_EQ(375u, lived());
    game.update(.125f);
    EXPECT_EQ(500u, lived());
}

TEST(GlobalFadeArrival, module_update_settles_readiness_once_after_initial_occupancy) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    auto &game = fixture.game;
    TestGameModule::prepareFadeArrival(game);
    game.globalFade().request(GlobalFade::Direction::In, 3, 1.5f, {}, GlobalFade::Source::Script);
    game.openInGame();
    game.update(.1f);
    EXPECT_FALSE(game.globalFade().arrivalPending());
    game.update(.9f);
    EXPECT_NEAR(.5f, game.globalFade().opacity(), 1e-6f);
    game.globalFade().request(GlobalFade::Direction::Out);
    game.update(1);
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
}

TEST(GlobalFadeArrival, first_occupancy_admits_dialogue_before_default_reveal) {
    StopMovementFixture fixture;
    auto leader = fixture.bringUpModule();
    auto &game = fixture.game;
    game.initLocalServices();
    auto trigger = game.newTrigger();
    trigger->deserialize(*makeEnterTriggerGff("fade_occupancy"), SerializedIdentityContext::templateResource());
    game.module()->area()->add(trigger);
    auto action = game.newAction<StartConversationAction>(nullptr, "missing");
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("fade_occupancy"))
        .WillOnce(Invoke([&](const std::string &) {
            leader->addAction(action);
            return makeInertScript("fade_occupancy");
        }));
    TestGameModule::prepareFadeArrival(game);
    game.openInGame();
    game.update(.1f);
    EXPECT_TRUE(trigger->isTenant(leader));
    EXPECT_FALSE(game.globalFade().arrivalPending());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    game.update(.1f); // current failed action consumes H on the next object tick
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_FLOAT_EQ(.9f, game.globalFade().opacity());
    game.update(1);
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
}

TEST(GlobalFadeArrival, replacement_during_occupancy_cannot_settle_the_new_module) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    auto &game = fixture.game;
    game.initLocalServices();
    auto trigger = game.newTrigger();
    trigger->deserialize(*makeEnterTriggerGff("fade_replace"), SerializedIdentityContext::templateResource());
    game.module()->area()->add(trigger);
    EXPECT_CALL(fixture.engine.resourceModule().scripts(), get("fade_replace"))
        .WillOnce(Invoke([&](const std::string &) {
            fixture.bringUpModule();
            TestGameModule::prepareFadeArrival(game);
            return makeInertScript("fade_replace");
        }));
    TestGameModule::prepareFadeArrival(game);
    game.openInGame();
    game.update(.1f);
    EXPECT_TRUE(game.globalFade().arrivalPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    game.update(.1f);
    EXPECT_FALSE(game.globalFade().arrivalPending());
    game.update(1.5f);
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
}

namespace {

// Keep the real Game -> action -> Conversation entry/reply path. Only GUI
// controls and camera presentation are replaced, as in the conversation tests.
class AdmissionDialogGUI : public DialogGUI {
public:
    AdmissionDialogGUI(Game &game, ServicesView &services) : DialogGUI(game, services) {
        _gui = std::make_shared<NiceMock<gui::MockGUI>>();
    }

    void update(float dt) override { Conversation::update(dt); }
    // The replies are listed when the entry ends.
    void chooseReply() {
        endCurrentEntry();
        pickReply(0);
    }
    int entries {0};

private:
    void onStart() override {}
    void onFinish() override {}
    void onLoadEntry() override { ++entries; }
    void onEntryEnded() override {}
    void setMessage(std::string) override {}
    void setReplyLines(std::vector<std::string>) override {}
};

class GlobalFadeAdmission : public TestWithParam<GameID> {
protected:
    void SetUp() override {
        fixture = std::make_unique<StopMovementFixture>(GetParam());
        leader = fixture->bringUpModule();
        auto &game = fixture->game;
        game.initLocalServices();
        TestGameModule::letConversationsSpeak(game);
        auto gui = std::make_unique<AdmissionDialogGUI>(game, fixture->engine.services());
        conversation = gui.get();
        TestGameModule::setDialogGUI(game, std::move(gui));
        dialog = std::make_shared<resource::Dialog>();
        dialog->resRef = "fade_admission";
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
        EXPECT_CALL(fixture->engine.resourceModule().gffs(), get("fade_admission", ResType::Dlg))
            .Times(AnyNumber()).WillRepeatedly(Return(Gff::Builder().build()));
        EXPECT_CALL(static_cast<resource::MockDialogs &>(fixture->engine.services().resource.dialogs), get("fade_admission"))
            .Times(AnyNumber()).WillRepeatedly(Return(dialog));
        // The one asked to talk answers through its conversation script,
        // which begins the conversation: BeginConversation("", OBJECT_INVALID).
        auto answer = std::make_shared<script::ScriptProgram>("k_hen_dialogue01");
        answer->add(script::Instruction::newCONSTO(script::kObjectInvalid));
        answer->add(script::Instruction::newCONSTS(""));
        answer->add(script::Instruction::newACTION(255, 2));
        answer->add(script::Instruction(script::InstructionType::RETN));
        EXPECT_CALL(fixture->engine.resourceModule().scripts(), get("k_hen_dialogue01"))
            .Times(AnyNumber()).WillRepeatedly(Return(answer));
        // Each of the two shows its pause as the conversation begins.
        EXPECT_CALL(static_cast<MockAnimations &>(fixture->engine.services().game.animations), isDialogAnimation(_))
            .Times(AnyNumber());
        game.openInGame();
        game.globalFade().request(GlobalFade::Direction::Out);
        game.globalFade().holdForDialog();
        if (game.isTSL()) {
            game.globalFade().lockUntilScript();
        }
    }

    std::shared_ptr<StartConversationAction> queue(const std::shared_ptr<Creature> &actor) {
        auto action = fixture->game.newAction<StartConversationAction>(
            leader, "fade_admission", false, ConversationType::Cinematic, true);
        actor->addAction(action);
        return action;
    }

    std::unique_ptr<StopMovementFixture> fixture;
    std::shared_ptr<Creature> leader;
    std::shared_ptr<resource::Dialog> dialog;
    AdmissionDialogGUI *conversation {nullptr};
};

INSTANTIATE_TEST_SUITE_P(BothGames, GlobalFadeAdmission,
                        Values(GameID::KotOR, GameID::TSL));

} // namespace

TEST_P(GlobalFadeAdmission, destruction_retires_admission_while_storage_is_retained) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto actor = makeMovingCreature(game, fixture->engine);
    area->add(actor);
    auto action = queue(actor);
    ASSERT_TRUE(game.globalFade().dialogPending());
    ASSERT_TRUE(game.globalFade().heldForDialog());
    ASSERT_FLOAT_EQ(1, game.globalFade().opacity());

    area->destroyObject(*actor);
    game.update(.1f); // destruction drains before any actor action executes
    ASSERT_FALSE(game.getObjectById(actor->id()));
    EXPECT_FALSE(actor->isRuntimeLive());
    EXPECT_EQ(area->objects().end(), std::find(area->objects().begin(), area->objects().end(), actor));
    EXPECT_TRUE(action->isCancelled());
    // Storage can still retain the cancelled action; lifetime is logical.
    EXPECT_EQ(action, actor->getCurrentAction());
    EXPECT_EQ(0, conversation->entries);
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
    game.update(1);
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : 0, game.globalFade().opacity());

    auto replacement = queue(leader);
    game.update(.1f);
    EXPECT_FALSE(replacement->isCancelled());
    ASSERT_EQ(1, conversation->entries);
    EXPECT_TRUE(game.isConversationActive());
    EXPECT_TRUE(leader->isInConversation());
    // A rejected locked reveal is not replayed by the subsequent conversation.
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : 0, game.globalFade().opacity());
    game.globalFade().request(GlobalFade::Direction::In, 0, 1, {}, GlobalFade::Source::Script);
    game.update(1);
    EXPECT_FALSE(game.globalFade().locked());
    EXPECT_FLOAT_EQ(0, game.globalFade().opacity());
    conversation->chooseReply();
    EXPECT_FALSE(game.isConversationActive());
    EXPECT_FALSE(game.globalFade().dialogPending());
}

TEST_P(GlobalFadeAdmission, stale_destruction_and_cancellation_preserve_replacement_hold) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto actor = makeMovingCreature(game, fixture->engine);
    area->add(actor);
    auto stale = queue(actor);
    dialog->entries[0].script = "fade_new_hold";
    EXPECT_CALL(fixture->engine.resourceModule().scripts(), get("fade_new_hold"))
        .WillOnce(Invoke([&](const std::string &) {
            game.globalFade().holdForDialog();
            game.globalFade().request(GlobalFade::Direction::Out);
            return makeInertScript("fade_new_hold");
        }));
    // Same DLG resource, new accepted session; its entry establishes a new H.
    game.startDialog(leader, "fade_admission");
    ASSERT_EQ(1, conversation->entries);
    area->destroyObject(*actor);
    game.update(.1f);
    EXPECT_TRUE(stale->isCancelled());
    stale->cancel(stale, *actor); // a late duplicate callback also cannot consume H
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    conversation->chooseReply();
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
}

TEST_P(GlobalFadeAdmission, same_area_party_reposition_preserves_queued_conversation) {
    auto &game = fixture->game;
    auto area = game.module()->area();
    auto action = queue(leader);
    area->repositionParty(leader->position(), leader->getFacing());
    ASSERT_EQ(leader, game.getObjectById(leader->id()));
    ASSERT_EQ(action, leader->getCurrentAction());
    EXPECT_FALSE(action->isCancelled());
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FLOAT_EQ(1, game.globalFade().opacity());
    EXPECT_EQ(0, conversation->entries);

    game.update(.1f);
    EXPECT_FALSE(action->isCancelled());
    EXPECT_TRUE(action->isCompleted());
    ASSERT_EQ(1, conversation->entries);
    EXPECT_TRUE(game.isConversationActive());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
    EXPECT_FLOAT_EQ(game.isTSL() ? 1 : .9f, game.globalFade().opacity());
    conversation->chooseReply();
    EXPECT_FALSE(game.globalFade().dialogPending());
}

TEST_P(GlobalFadeAdmission, direct_runtime_retirement_releases_only_the_old_admission) {
    auto &game = fixture->game;
    auto actor = makeMovingCreature(game, fixture->engine);
    auto action = queue(actor);
    game.destroyRuntimeObjectGraph(actor);
    ASSERT_FALSE(actor->isRuntimeLive());
    EXPECT_TRUE(action->isCancelled());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());

    game.globalFade().holdForDialog();
    auto replacement = queue(leader);
    game.destroyRuntimeObjectGraph(actor); // repeated stale retirement
    action->cancel(action, *actor);
    EXPECT_TRUE(game.globalFade().heldForDialog());
    EXPECT_TRUE(game.globalFade().dialogPending());
    EXPECT_FALSE(replacement->isCancelled());
    game.update(.1f);
    EXPECT_EQ(1, conversation->entries);
    EXPECT_FALSE(game.globalFade().heldForDialog());
}

TEST_P(GlobalFadeAdmission, area_retirement_discards_admission_without_waiting_for_storage) {
    auto &game = fixture->game;
    auto action = queue(leader);
    game.module()->area()->retirePartyMemberAreaRuntime(leader);
    EXPECT_TRUE(leader->isRuntimeLive());
    EXPECT_TRUE(action->isCancelled());
    EXPECT_TRUE(leader->actions().empty());
    EXPECT_FALSE(game.globalFade().dialogPending());
    EXPECT_FALSE(game.globalFade().heldForDialog());
    EXPECT_EQ(game.isTSL(), game.globalFade().locked());
}

// Between resetting the game and the destination module coming up there is no
// module to stop anything on. Nothing is halted because nothing is moving, and
// no state is conjured to stand in for the absent module.
TEST(StopMovement, should_do_nothing_without_a_module) {
    StopMovementFixture fixture;
    ASSERT_FALSE(fixture.game.module());

    TestGameModule::stopMovement(fixture.game);

    EXPECT_FALSE(fixture.game.module());
    EXPECT_TRUE(fixture.game.party().isEmpty());
}

// With a module the player is still halted, which is the whole point of the
// call: a player holding a movement key is left standing.
TEST(StopMovement, should_halt_the_player_with_a_module) {
    StopMovementFixture fixture;
    fixture.bringUpModule();
    Player &player = fixture.game.module()->player();

    ASSERT_TRUE(player.handle(input::Event::newKeyDown(
        input::KeyEvent(true, input::KeyCode::W, 0, false))));
    ASSERT_TRUE(player.isMovementRequested());

    TestGameModule::stopMovement(fixture.game);

    EXPECT_FALSE(player.isMovementRequested());
}

// An item whose variation has no model or icon of its own shows the base
// item's default ones; one whose variation has them shows its own.
TEST(Item, should_fall_back_to_the_base_items_default_model_and_icon) {
    TestEngine engine;
    engine.init();
    StubConsole console;
    Game game(GameID::KotOR, "", engine.options(), engine.services(), console);
    EXPECT_CALL(engine.resourceModule().twoDas(), get(_)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
        .WillRepeatedly(Return(std::shared_ptr<TwoDA>(
            TwoDA::Builder()
                .columns({"itemclass", "defaultmodel", "defaulticon"})
                .row({"w_blaster", "W_Blaster_Def", "iw_blaster_def"})
                .build())));
    // Only the second variation has a model and an icon of its own.
    EXPECT_CALL(engine.resourceModule().models(), get(_)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().models(), get("w_blaster_002"))
        .WillRepeatedly(Return(makeModel("w_blaster_002", {})));
    auto ownIcon = std::make_shared<graphics::Texture>("iw_blaster_002", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
    auto defaultIcon = std::make_shared<graphics::Texture>("iw_blaster_def", graphics::TextureType::TwoDim, graphics::Texture::Properties {});
    EXPECT_CALL(engine.resourceModule().textures(), get(_, _)).Times(AnyNumber());
    EXPECT_CALL(engine.resourceModule().textures(), get("iw_blaster_002", graphics::TextureUsage::GUI))
        .WillRepeatedly(Return(ownIcon));
    EXPECT_CALL(engine.resourceModule().textures(), get("iw_blaster_def", graphics::TextureUsage::GUI))
        .WillRepeatedly(Return(defaultIcon));
    auto makeBlaster = [&game](int variation) {
        auto gff = Gff::Builder()
                       .field(Gff::Field::newInt("BaseItem", 0))
                       .field(Gff::Field::newByte("ModelVariation", variation))
                       .build();
        auto item = game.newItem();
        item->deserialize(*gff, SerializedIdentityContext::templateResource());
        return item;
    };

    auto withoutItsOwn = makeBlaster(1);
    auto withItsOwn = makeBlaster(2);

    EXPECT_EQ("w_blaster_def", withoutItsOwn->modelResRef());
    EXPECT_EQ(defaultIcon, withoutItsOwn->icon());
    EXPECT_EQ("w_blaster_002", withItsOwn->modelResRef());
    EXPECT_EQ(ownIcon, withItsOwn->icon());
}

static constexpr int kTestVisual = 7; // arbitrary, not a row that code treats apart
// Visual programs that hang a model on a body.
static constexpr int kResistProgram = 1202;
static constexpr int kMedalProgram = 1700;

// What the game shows on a body for a while, in a scene of its own: the models
// of visual effects, sparks, and the visuals of casts and special attacks.
class ShownOnBody : public testing::Test {
public:
    explicit ShownOnBody(GameID gameId = GameID::KotOR) {
        engine.init();
        game = std::make_unique<Game>(gameId, "", engine.options(), engine.services(), console);
        scene = std::make_unique<DialogAnimScene>(engine);
        EXPECT_CALL(engine.sceneModule().graphs(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(ReturnRef(scene->graph));
        EXPECT_CALL(engine.gameModule().visualEffects(), get(_))
            .Times(AnyNumber())
            .WillRepeatedly(Invoke([this](uint32_t id) -> std::optional<std::reference_wrapper<const VisualEffectDesc>> {
                const auto row = rows.find(id);
                return row != rows.end() ? std::make_optional(std::cref(row->second)) : std::nullopt;
            }));
        area = game->newArea();
        TestGameModule::setActiveModuleArea(*game, area);
        creature = scene->newCreature(*game, engine, 1, "target", makeBody("body_a", hooks));
        scene->graph.addRoot(modelNodeOf(creature));
        creature->setPosition(glm::vec3(0.0f));
    }

    // A body with these hooks, each at its own place.
    static std::shared_ptr<graphics::Model> makeBody(std::string name, const std::vector<std::string> &hooks) {
        std::vector<std::pair<std::string, glm::vec3>> places;
        for (const auto &hook : hooks) {
            places.emplace_back(hook, hookPlace(hook));
        }
        return scene::makeHookedModel(std::move(name), places);
    }

    // The heights are arbitrary, and differ so that no hook passes for another.
    static glm::vec3 hookPlace(const std::string &hook) {
        static const std::map<std::string, float> heights {{"impact", 1.0f}, {"talkdummy", 1.75f}, {"headconjure", 2.0f}, {"handconjure", 1.25f}, {"rhand", 0.75f}, {"bullethook", 0.25f}, {"medalhook", 1.5f}, {"maskhook", 1.875f}, {"head_g", 1.625f}, {"freelookhook", 1.6875f}, {"camerahook", 1.5625f}};
        return glm::vec3(0.0f, 0.5f, heights.at(hook));
    }

    // The nodes of the scene that show the model of that name.
    std::vector<const scene::ModelSceneNode *> shown(const std::string &name) const {
        std::vector<const scene::ModelSceneNode *> found;
        for (const auto *root : scene::standingModels(scene->graph)) {
            root->forEachModel([&found, &name](const scene::ModelSceneNode &model) {
                if (model.model().name() == name) {
                    found.push_back(&model);
                }
            });
        }
        return found;
    }

    // Where the one model of that name stands, or none when it isn't in the scene.
    std::optional<glm::vec3> placeOf(const std::string &name) const {
        const auto found = shown(name);
        EXPECT_LE(found.size(), 1u) << name;
        return found.empty() ? std::nullopt : std::make_optional(found.front()->origin());
    }

    // The way it faces, along its Y axis.
    glm::vec3 facingOf(const std::string &name) const {
        const auto found = shown(name);
        return found.empty() ? glm::vec3(0.0f) : glm::vec3(found.front()->absoluteTransform()[1]);
    }

    // A clip that moves nothing, so that where a model stands is its hook's doing.
    static std::shared_ptr<graphics::Animation> makeStillClip(std::string name, float length) {
        return graphics::newClip(std::move(name), length, 0.0f, "", nullptr, std::vector<graphics::Animation::Event>());
    }

    // Builds the creature's body anew, as when it takes up a weapon, from the
    // model last swapped in.
    void rebuildBody() {
        creature->changeAppearance(1);
    }

    void swapBody(const std::vector<std::string> &newHooks) {
        serveBodySwap(engine, makeBody("body_b", newHooks));
        rebuildBody();
    }

    void serveTable(const std::string &name, TwoDA::Builder &table) { engine.serveTable(name, table); }

    // Serves a model under its own name.
    void serveModel(const std::shared_ptr<graphics::Model> &model) {
        EXPECT_CALL(engine.resourceModule().models(), get(model->name())).WillRepeatedly(Return(model));
    }

    // Puts a weapon with a bullet hook, which fires bolts with a muzzle flash,
    // in the creature's right hand.
    std::shared_ptr<Item> armRightHand() {
        TwoDA::Builder baseItems;
        baseItems.columns({"equipableslots", "itemclass", "ammunitiontype"});
        baseItems.row({"48", "w_blaster", "1"}); // either hand
        serveTable("baseitems", baseItems);
        TwoDA::Builder ammunition;
        ammunition.columns({"model", "muzzleflash"});
        ammunition.row({"", ""});
        ammunition.row({"fx_bolt", "fx_flash"});
        serveTable("ammunitiontypes", ammunition);
        serveModel(makeModel("fx_bolt", {}));
        serveModel(makeModel("fx_flash", {makeStillClip("impact", 1.0f)}));
        serveModel(makeBody("w_blaster_001", {"bullethook"}));
        auto weapon = makeItem(*game, "g_w_blaster", 0, 1);
        EXPECT_TRUE(creature->equip(InventorySlots::rightWeapon, weapon));
        return weapon;
    }

    // How long the screen of a bag, which has no opening animation, waits to
    // open on a sound of two seconds.
    float waitToOpenBag() {
        TwoDA::Builder placeables;
        placeables.columns({"modelname", "soundapptype"});
        placeables.row({"plc_bag", "0"});
        serveTable("placeables", placeables);
        TwoDA::Builder sounds;
        sounds.columns({"armortype", "opened"});
        sounds.row({"", "bag_open"});
        serveTable("placeableobjsnds", sounds);
        serveModel(makeBody("plc_bag", {}));
        ON_CALL(engine.resourceModule().audioClips(), get("bag_open"))
            .WillByDefault(Return(audio::silentClip(2 * audio::kSilentClipRate)));
        auto bag = game->newPlaceable();
        bag->deserialize(*Gff::Builder().field(Gff::Field::newDword("Appearance", 0)).build(), SerializedIdentityContext::templateResource());
        return bag->beginOpeningInventory();
    }

    // Makes the test visual a beam, of one mesh.
    void serveBeam() {
        static constexpr int kLightningProgram = 608;
        rows[kTestVisual].progFXDuration = kLightningProgram;
        auto beam = makeTexturedModel("v_lightns_dur", "hook", {""});
        beam->getNodeByName("mesh0")->mesh()->beaming = true;
        serveModel(beam);
    }

    bool isBeamDrawn() const {
        return shown("v_lightns_dur").front()->meshes().front()->shouldRender();
    }

    void applyVisual(int id, DurationType type, const std::shared_ptr<Object> &source = nullptr) {
        auto visual = std::make_shared<VisualEffect>(id, false, engine.services());
        if (source) {
            visual->setSaveFacingCreator(source);
        }
        creature->applyEffect(visual, type);
    }

    TestEngine engine;
    StubConsole console;
    std::unique_ptr<DialogAnimScene> scene; // outlives the game, whose objects stand in it
    std::unique_ptr<Game> game;
    std::map<uint32_t, VisualEffectDesc> rows;
    const std::vector<std::string> hooks {"impact", "talkdummy", "headconjure", "handconjure", "rhand", "medalhook", "maskhook"};
    std::shared_ptr<Area> area;
    std::shared_ptr<TestCreature> creature;
};

TEST_F(ShownOnBody, a_placeables_light_takes_its_colour_from_the_table_and_shows_while_it_is_on) {
    TwoDA::Builder placeables;
    placeables.columns({"modelname", "lightcolor"});
    placeables.row({"plc_lamp", "1"});
    serveTable("placeables", placeables);
    TwoDA::Builder sounds;
    sounds.columns({"armortype"});
    sounds.row({""});
    serveTable("placeableobjsnds", sounds);
    TwoDA::Builder colours;
    colours.columns({"red", "green", "blue"});
    colours.row({"1.0", "1.0", "1.0"});
    colours.row({"0.25", "0.5", "0.75"});
    serveTable("lightcolor", colours);
    serveModel(makeBody("plc_lamp", {}));
    auto lightModel = scene::makeHookedModel("fx_placeable01", {{"bulb", glm::vec3(0.0f)}});
    lightModel->getNodeByName("bulb")->setLight(std::make_shared<graphics::ModelNode::Light>());
    serveModel(lightModel);

    auto lamp = game->newPlaceable();
    lamp->deserialize(*Gff::Builder().field(Gff::Field::newDword("Appearance", 0)).build(), SerializedIdentityContext::templateResource());

    auto *light = static_cast<scene::ModelSceneNode &>(*lamp->sceneNode()).getAttachment("root");
    ASSERT_NE(nullptr, light);
    const auto &bulb = static_cast<const scene::LightSceneNode &>(*light->findPart("bulb"));
    EXPECT_EQ(glm::vec3(0.25f, 0.5f, 0.75f), bulb.color());
    EXPECT_TRUE(bulb.isEnabled());
    lamp->setLightState(0);
    EXPECT_FALSE(bulb.isEnabled());
    lamp->setLightState(1);
    EXPECT_TRUE(bulb.isEnabled());
    lamp->enterDestroyedState();
    EXPECT_FALSE(bulb.isEnabled());
}

// The container screen pauses the sounds of the world, so the bag is heard first.
TEST_F(ShownOnBody, a_bag_opens_once_it_has_been_heard) {
    EXPECT_FLOAT_EQ(2.0f, waitToOpenBag());
}

TEST_F(ShownOnBody, the_models_of_a_visual_go_and_turn_with_the_hooks_they_hang_from) {
    rows[kTestVisual].rootMediumModel = {.named = true, .model = makeModel("fx_root", {})};
    rows[kTestVisual].impactModel = makeModel("fx_impact", {});
    rows[kTestVisual].headModel = makeModel("fx_head", {});

    applyVisual(kTestVisual, DurationType::Permanent);

    EXPECT_EQ(glm::vec3(0.0f), placeOf("fx_root"));
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_impact"));
    EXPECT_EQ(hookPlace("talkdummy"), placeOf("fx_head"));

    // Turned to face along -X, a hook ahead of the body is on that side of it.
    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    creature->setFacing(glm::half_pi<float>());
    const auto moved = placeOf("fx_impact");
    ASSERT_TRUE(moved);
    EXPECT_LT(glm::distance(glm::vec3(9.5f, 20.0f, 1.0f), *moved), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(-1.0f, 0.0f, 0.0f), facingOf("fx_impact")), 1e-4f);
}

TEST_F(ShownOnBody, a_visual_without_orientation_follows_the_place_of_its_hook_alone) {
    rows[kTestVisual].impactModel = makeModel("fx_impact", {});
    rows[kTestVisual].orientationOff = true;
    applyVisual(kTestVisual, DurationType::Permanent);

    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    creature->setFacing(glm::half_pi<float>());
    creature->update(0.0f);

    const auto moved = placeOf("fx_impact");
    ASSERT_TRUE(moved);
    EXPECT_LT(glm::distance(glm::vec3(9.5f, 20.0f, 1.0f), *moved), 1e-4f);
    EXPECT_LT(glm::distance(glm::vec3(0.0f, 1.0f, 0.0f), facingOf("fx_impact")), 1e-4f);
}

TEST_F(ShownOnBody, a_rebuilt_body_takes_a_visual_back_on_the_hooks_it_has) {
    rows[kTestVisual].impactModel = makeModel("fx_impact", {});
    rows[kTestVisual].headModel = makeModel("fx_head", {});
    applyVisual(kTestVisual, DurationType::Permanent);
    const auto before = shown("fx_impact");
    ASSERT_EQ(1u, before.size());

    swapBody({"impact"});

    EXPECT_EQ(before, shown("fx_impact")) << "the same one, carrying on where it was";
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_impact"));
    EXPECT_FALSE(placeOf("fx_head")) << "the new body has no such hook";

    swapBody(hooks);
    EXPECT_EQ(hookPlace("talkdummy"), placeOf("fx_head")) << "a later body has it again";
}

// A creature with two bodies to change between, as when it takes off what it
// wears or puts something on. Each has a hand to hold something.
struct ShownOnTwoBodies : ShownOnBody {
    struct Body {
        std::string modelType;
        std::vector<std::string> clips;
    };

    // Serves the bodies for appearances 0 and 1, and stands the creature in the first.
    void serveBodies(const Body &first, const Body &second) {
        TwoDA::Builder appearances;
        appearances.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex"});
        for (const auto &[body, name] : {std::pair(first, "body_a"), std::pair(second, "body_b")}) {
            appearances.row({body.modelType, "1", "1", "-1", "", name, ""});
            std::vector<std::shared_ptr<graphics::Animation>> clips;
            for (const auto &clip : body.clips) {
                clips.push_back(makeStillClip(clip, 1.0f));
            }
            serveModel(scene::makeHookedModel(name, {{"rhand", hookPlace("rhand")}}, std::move(clips)));
        }
        serveTable("appearance", appearances);
        creature->setHitPointsForTest(10);
        creature->changeAppearance(0);
        creature->update(0.0f);
    }
};

// A weapon or armour is taken off before another is put on, and the body in
// between can stand another way. A creature model and a droid's do here.
TEST_F(ShownOnTwoBodies, a_clip_waiting_its_turn_outlasts_a_body_shown_only_in_between) {
    serveBodies({"S", {"cpause1", "wave"}}, {"F", {"pause1", "wave"}});
    ASSERT_EQ("cpause1", modelNodeOf(creature)->activeAnimationName());
    creature->addFireForgetAnimation("wave", 1000, 0.0f, false);

    creature->changeAppearance(1);
    EXPECT_EQ("pause1", modelNodeOf(creature)->activeAnimationName());
    creature->changeAppearance(0);
    creature->update(0.0f);

    EXPECT_EQ("wave", modelNodeOf(creature)->activeAnimationName());
}

TEST_F(ShownOnTwoBodies, a_talk_loop_goes_on_over_the_pause_of_a_new_body) {
    static constexpr int kTalkId = 10038; // plays as an overlay, as all talk loops do
    serveBodies({"F", {"pause1", "tlknorm"}}, {"F", {"pause1", "tlknorm"}});
    creature->playAnimation("tlknorm", scene::AnimationProperties::fromFlags(scene::AnimationFlags::loop), AnimationSource {kTalkId});
    ASSERT_TRUE(modelNodeOf(creature)->isAnimationPlaying("tlknorm"));

    creature->changeAppearance(1);
    creature->update(0.0f);

    EXPECT_TRUE(modelNodeOf(creature)->isAnimationPlaying("tlknorm"));
}

// The swap ends the clip that put the weapon away, as using a medpac does.
TEST_F(ShownOnTwoBodies, a_weapon_put_away_for_a_clip_shows_again_on_a_new_body) {
    ON_CALL(static_cast<MockAnimations &>(engine.services().game.animations), hidesEquippedItems("inject")).WillByDefault(Return(true));
    serveBodies({"F", {"pause1", "inject"}}, {"F", {"pause1", "inject"}});
    armRightHand();
    const auto inHand = [this]() { return modelNodeOf(creature)->getAttachment("rhand"); };
    creature->addFireForgetAnimation("inject", 1000, 0.0f, false);
    creature->update(0.0f);
    ASSERT_TRUE(inHand());
    ASSERT_FALSE(inHand()->isEnabled());

    creature->changeAppearance(1);

    ASSERT_TRUE(inHand());
    EXPECT_TRUE(inHand()->isEnabled());
}

// Armour that gives vitality leaves its wearer injured while it is off.
TEST_F(ShownOnTwoBodies, an_injury_only_in_between_leaves_no_injured_pause) {
    VitalityTestClass soldier(10);
    creature->attributes().addClassLevels(soldier.clazz.get(), 10);
    serveBodies({"F", {"pause1", "pauseinj"}}, {"F", {"pause1", "pauseinj"}});
    creature->setCurrentHitPoints(1);
    ASSERT_TRUE(creature->isInjured());

    creature->changeAppearance(1);
    ASSERT_EQ("pauseinj", modelNodeOf(creature)->activeAnimationName());
    creature->setCurrentHitPoints(creature->maxHitPoints());
    creature->changeAppearance(0);
    creature->update(0.0f);

    EXPECT_EQ("pause1", modelNodeOf(creature)->activeAnimationName());
}

TEST_F(ShownOnBody, a_visual_without_orientation_comes_back_on_a_rebuilt_body_too) {
    rows[kTestVisual].impactModel = makeModel("fx_impact", {});
    rows[kTestVisual].orientationOff = true;
    applyVisual(kTestVisual, DurationType::Permanent);

    swapBody({"talkdummy"});
    EXPECT_FALSE(placeOf("fx_impact"));
    creature->update(0.0f);
    EXPECT_FALSE(placeOf("fx_impact"));

    swapBody(hooks);
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_impact"));
    const glm::vec3 away(10.0f, 20.0f, 0.0f);
    creature->setPosition(away);
    creature->update(0.0f);
    EXPECT_EQ(away + hookPlace("impact"), placeOf("fx_impact"));
}

TEST_F(ShownOnBody, a_visual_shown_once_without_orientation_follows_a_body_built_anew) {
    swapBody(hooks);
    rows[kTestVisual].impactModel = makeModel("fx_impact", {makeStillClip("impact", 5.0f)});
    rows[kTestVisual].orientationOff = true;
    applyVisual(kTestVisual, DurationType::Instant);
    ASSERT_TRUE(placeOf("fx_impact"));

    rebuildBody();
    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    creature->update(0.1f);

    EXPECT_EQ(creature->position() + hookPlace("impact"), placeOf("fx_impact"));
}

TEST_F(ShownOnBody, a_visual_without_orientation_comes_back_where_the_pose_of_a_rebuilt_body_has_its_hook) {
    const glm::vec3 raised(0.0f, 0.0f, 0.25f); // arbitrary, but not at rest
    auto clipRoot = graphics::makeNode(0, "root", false, nullptr);
    clipRoot->vectorTracks()[graphics::ControllerTypes::position].add(0.0f, raised);
    const std::vector<std::shared_ptr<graphics::Animation>> clips {graphics::newClip("cpause1", 1.0f, 0.0f, "root", clipRoot, std::vector<graphics::Animation::Event>())};
    const auto body = makeBody("body_b", hooks);
    serveBodySwap(engine, std::make_shared<graphics::Model>(body->name(), body->classification(), body->rootNode(), clips, "", 1.0f));
    rows[kTestVisual].impactModel = makeModel("fx_impact", {makeStillClip("impact", 5.0f)});
    rows[kTestVisual].orientationOff = true;
    applyVisual(kTestVisual, DurationType::Instant);

    rebuildBody();

    EXPECT_EQ(raised + hookPlace("impact"), placeOf("fx_impact"));
}

TEST_F(ShownOnBody, a_rebuilt_body_takes_back_the_visuals_of_a_cast_where_they_were) {
    swapBody(hooks);
    Spell spell;
    spell.conjureVisuals = {"", "fx_hand", ""};
    spell.castVisuals = {"fx_cast", "", ""};
    serveModel(makeModel("fx_hand", {makeStillClip("fade", 1.0f)}));
    serveModel(makeModel("fx_cast", {}));
    auto &visuals = creature->spellCastVisuals();
    visuals.showConjure(*creature, spell);
    visuals.showCast(*creature, spell);
    const auto cast = shown("fx_cast");
    modelNodeOf(creature)->update(0.6f);
    visuals.update(0.6f);

    rebuildBody();

    EXPECT_EQ(cast, shown("fx_cast"));
    EXPECT_EQ(hookPlace("headconjure"), placeOf("fx_cast"));
    EXPECT_EQ(hookPlace("handconjure"), placeOf("fx_hand"));
    modelNodeOf(creature)->update(0.6f);
    visuals.update(0.6f);
    EXPECT_FALSE(placeOf("fx_hand")) << "its fade was past half way before";

    swapBody({"talkdummy"});
    EXPECT_FALSE(placeOf("fx_cast"));
    swapBody(hooks);
    EXPECT_EQ(hookPlace("headconjure"), placeOf("fx_cast"));
}

TEST_F(ShownOnBody, a_rebuilt_body_takes_back_what_is_shown_once) {
    static constexpr int kGlue = 8;   // arbitrary, as the test visual is
    static constexpr int kResist = 9; // the same
    rows[kTestVisual].impactModel = makeModel("fx_impact", {makeStillClip("impact", 5.0f)});
    rows[kGlue].impactModel = makeModel("fx_glue", {makeStillClip("impact", 5.0f)});
    rows[kGlue].orientationOff = true;
    rows[kResist].progFXImpact = kResistProgram;
    serveModel(makeModel("v_fresist_imp", {}));
    for (int visual : {kTestVisual, kGlue, kResist}) {
        applyVisual(visual, DurationType::Instant);
    }
    const std::vector<std::string> names {"fx_impact", "fx_glue", "v_fresist_imp"};
    const glm::vec3 away(10.0f, 20.0f, 0.0f);

    // Another body, as a disguise gives.
    swapBody(hooks);
    creature->setPosition(away);
    creature->update(0.1f);
    for (const auto &name : names) {
        EXPECT_EQ(away + hookPlace("impact"), placeOf(name)) << name;
    }

    swapBody({"talkdummy"});
    for (const auto &name : names) {
        EXPECT_FALSE(placeOf(name)) << name << " has no hook";
    }
    swapBody(hooks);
    for (const auto &name : names) {
        EXPECT_EQ(away + hookPlace("impact"), placeOf(name)) << name;
    }
}

TEST_F(ShownOnBody, a_rebuilt_body_takes_back_a_visual_that_is_playing_its_end) {
    rows[kTestVisual].impactModel = makeModel("fx_impact", {makeStillClip("cessation", 5.0f)});
    applyVisual(kTestVisual, DurationType::Permanent);
    creature->clearAllEffects();
    const auto before = shown("fx_impact");
    ASSERT_EQ(1u, before.size());

    swapBody(hooks);

    EXPECT_EQ(before, shown("fx_impact"));
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_impact"));
}

TEST_F(ShownOnBody, a_visual_leaves_the_scene_when_its_effect_goes) {
    rows[kTestVisual].impactModel = makeModel("fx_impact", {});
    rows[kTestVisual].headModel = makeModel("fx_head", {});
    applyVisual(kTestVisual, DurationType::Permanent);
    ASSERT_TRUE(placeOf("fx_impact"));

    creature->clearAllEffects();
    // Without a cessation clip its models go at once or after a hold of a few
    // seconds.
    for (int i = 0; i < 10; ++i) {
        creature->update(1.0f);
    }

    EXPECT_FALSE(placeOf("fx_impact"));
    EXPECT_FALSE(placeOf("fx_head"));
}

TEST_F(ShownOnBody, a_spark_keeps_its_turn_and_follows_its_hook_while_it_plays) {
    rows[kTestVisual].impactModel = makeModel("fx_spark", {makeStillClip("impact", 1.0f)});
    area->presentHitSpark(*creature, kTestVisual, glm::vec3(1.0f, 0.0f, 0.0f), "impact");
    const auto facing = facingOf("fx_spark");
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_spark"));

    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    creature->setFacing(glm::half_pi<float>());
    TestGameModule::updateReleasedPresentation(*area, 0.5f);
    const auto followed = placeOf("fx_spark");
    ASSERT_TRUE(followed);
    EXPECT_LT(glm::distance(glm::vec3(9.5f, 20.0f, 1.0f), *followed), 1e-4f);
    EXPECT_LT(glm::distance(facing, facingOf("fx_spark")), 1e-4f);

    // Its clip over, what is left in the air stays there, for a while.
    TestGameModule::updateReleasedPresentation(*area, 0.75f);
    creature->setPosition(glm::vec3(0.0f));
    TestGameModule::updateReleasedPresentation(*area, 0.25f);
    EXPECT_EQ(followed, placeOf("fx_spark"));
    TestGameModule::updateReleasedPresentation(*area, kImpactModelHold);
    EXPECT_FALSE(placeOf("fx_spark"));
}

TEST_F(ShownOnBody, a_spark_stays_where_it_is_when_a_rebuilt_body_lacks_its_hook) {
    rows[kTestVisual].impactModel = makeModel("fx_spark", {makeStillClip("impact", 1.0f)});
    area->presentHitSpark(*creature, kTestVisual, glm::vec3(1.0f, 0.0f, 0.0f), "impact");

    swapBody({"talkdummy"});
    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    TestGameModule::updateReleasedPresentation(*area, 0.25f);
    EXPECT_EQ(hookPlace("impact"), placeOf("fx_spark"));

    swapBody(hooks);
    TestGameModule::updateReleasedPresentation(*area, 0.25f);
    EXPECT_EQ(glm::vec3(10.0f, 20.0f, 0.0f) + hookPlace("impact"), placeOf("fx_spark")) << "a later body has it again";
}

TEST_F(ShownOnBody, what_an_area_shows_leaves_the_scene_with_it) {
    rows[kTestVisual].impactModel = makeModel("fx_spark", {});
    rows[kTestVisual].locationModel = makeModel("fx_point", {});
    auto leaving = std::make_shared<Area>(game->newArea()->id(), "", *game, engine.services());
    leaving->presentHitSpark(*creature, kTestVisual, glm::vec3(1.0f, 0.0f, 0.0f), "impact");
    leaving->presentVisualAt(kTestVisual, glm::vec3(1.0f, 2.0f, 3.0f));
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), placeOf("fx_point"));
    ASSERT_TRUE(placeOf("fx_spark"));

    leaving.reset();

    EXPECT_FALSE(placeOf("fx_point"));
    EXPECT_FALSE(placeOf("fx_spark"));
}

// A bag is made as something dies, with nothing to give the failure to, and is
// in the saves made while it lies there.
TEST_F(ShownOnBody, a_body_bag_does_without_a_walkmesh_that_cannot_be_read_and_another_placeable_does_not) {
    TwoDA::Builder placeables;
    placeables.columns({"modelname"});
    placeables.row({"plc_bag"});
    serveTable("placeables", placeables);
    TwoDA::Builder sounds;
    sounds.columns({"armortype"});
    sounds.row({""});
    serveTable("placeableobjsnds", sounds);
    serveModel(makeBody("plc_bag", {}));
    ON_CALL(engine.resourceModule().walkmeshes(), get("plc_bag", ResType::Pwk))
        .WillByDefault(Throw(ResourceReadException(ResourceId("plc_bag", ResType::Pwk), {}, "cut short")));

    auto made = game->newPlaceable();
    made->loadBodyBag(0);
    EXPECT_TRUE(made->sceneNode());

    auto record = [](bool bag) {
        return Gff::Builder().field(Gff::Field::newDword("Appearance", 0)).field(Gff::Field::newByte("IsBodyBag", bag)).build();
    };
    auto saved = game->newPlaceable();
    saved->deserialize(*record(true), SerializedIdentityContext::templateResource());
    EXPECT_TRUE(saved->sceneNode());
    EXPECT_THROW(game->newPlaceable()->deserialize(*record(false), SerializedIdentityContext::templateResource()),
                 ResourceReadException);
}

TEST_F(ShownOnBody, the_visuals_of_a_cast_hang_from_head_hand_and_root_in_turn) {
    Spell spell;
    spell.conjureVisuals = {"fx_head", "fx_hand", ""};
    spell.castVisuals = {"", "", "fx_cast"};
    serveModel(makeModel("fx_head", {}));
    serveModel(makeModel("fx_hand", {makeStillClip("fade", 1.0f)}));
    serveModel(makeModel("fx_cast", {}));
    auto &visuals = creature->spellCastVisuals();

    visuals.showConjure(*creature, spell);
    EXPECT_EQ(hookPlace("headconjure"), placeOf("fx_head"));
    EXPECT_EQ(hookPlace("handconjure"), placeOf("fx_hand"));

    // The one with a fade goes once it has played, the other after a while.
    visuals.showCast(*creature, spell);
    EXPECT_EQ(glm::vec3(0.0f), placeOf("fx_cast"));
    modelNodeOf(creature)->update(1.5f);
    visuals.update(0.1f);
    EXPECT_FALSE(placeOf("fx_hand"));
    EXPECT_TRUE(placeOf("fx_head"));

    visuals.clear();
    EXPECT_FALSE(placeOf("fx_head"));
    EXPECT_FALSE(placeOf("fx_cast"));
}

TEST_F(ShownOnBody, the_visual_of_a_special_attack_hangs_from_the_weapon_and_goes_with_it) {
    static constexpr int kImprovedPowerBlastVisual = 4013;
    rows[kImprovedPowerBlastVisual].impactModel = makeModel("fx_attack", {makeStillClip("impact", 1.0f)});
    swapBody(hooks);
    const auto weapon = armRightHand();
    auto &visuals = creature->specialAttackVisuals();
    const glm::vec3 grip = hookPlace("rhand");

    visuals.show(*creature, FeatType::ImprovedPowerBlast, false);
    EXPECT_EQ(grip, placeOf("fx_attack")) << "the weapon's root";
    visuals.show(*creature, FeatType::ImprovedPowerBlast, true);
    EXPECT_EQ(grip + hookPlace("bullethook"), placeOf("fx_attack")) << "one a weapon, now at its muzzle";

    const auto before = shown("fx_attack");
    rebuildBody();
    EXPECT_EQ(before, shown("fx_attack")) << "carried over a rebuilt body";
    EXPECT_EQ(grip + hookPlace("bullethook"), placeOf("fx_attack"));

    modelNodeOf(creature)->update(1.5f);
    visuals.update();
    EXPECT_FALSE(placeOf("fx_attack")) << "its clip has played";

    visuals.show(*creature, FeatType::ImprovedPowerBlast, true);
    ASSERT_TRUE(placeOf("fx_attack"));
    serveModel(makeBody("w_blaster_001", {}));
    rebuildBody();
    EXPECT_FALSE(placeOf("fx_attack")) << "the weapon has no muzzle now";
    serveModel(makeBody("w_blaster_001", {"bullethook"}));
    rebuildBody();
    EXPECT_FALSE(placeOf("fx_attack")) << "one that went does not come back";

    visuals.show(*creature, FeatType::ImprovedPowerBlast, true);
    ASSERT_TRUE(placeOf("fx_attack"));
    creature->takeEquippedItem(weapon);
    EXPECT_FALSE(placeOf("fx_attack")) << "the weapon has left the hand";
}

TEST_F(ShownOnBody, a_weapon_takes_the_size_the_appearance_of_who_holds_it_gives) {
    swapBody(hooks);
    armRightHand();
    TwoDA::Builder appearances;
    appearances.columns({"modeltype", "walkdist", "rundist", "footsteptype", "envmap", "race", "racetex", "weaponscale"});
    appearances.row({"S", "1", "1", "-1", "", "body_b", "", ""});
    appearances.row({"S", "1", "1", "-1", "", "body_b", "", "2.0"});
    appearances.row({"S", "1", "1", "-1", "", "body_b", "", "0"});
    serveTable("appearance", appearances);
    const auto sizeHeldBy = [this](int appearance) {
        creature->changeAppearance(appearance);
        const auto weapon = shown("w_blaster_001");
        return weapon.size() == 1 ? glm::length(glm::vec3(weapon.front()->absoluteTransform()[0])) : 0.0f;
    };

    EXPECT_FLOAT_EQ(2.0f, sizeHeldBy(1));
    EXPECT_FLOAT_EQ(1.0f, sizeHeldBy(0)) << "its own size for a blank cell";
    EXPECT_FLOAT_EQ(1.0f, sizeHeldBy(2)) << "and for none at all";
}

TEST_F(ShownOnBody, a_bolt_leaves_the_muzzle_and_its_flash_keeps_to_it_while_it_plays) {
    swapBody(hooks);
    const auto weapon = armRightHand();
    const auto target = scene->newCreature(*game, engine, 2, "other", makeBody("body_c", hooks));
    const glm::vec3 muzzle = hookPlace("rhand") + hookPlace("bullethook");
    SafeProjectileShot shot;
    shot.endpoint = muzzle + glm::vec3(0.0f, 16.0f, 0.0f);
    shot.delayMilliseconds = 2000;
    TwoDAs twoDas(engine.services().resource.resources); // never read: only discharges look anything up
    Projectiles projectiles(twoDas);

    projectiles.launchSafeProjectile(*creature, *target, *weapon, shot, *game, engine.services());
    EXPECT_EQ(muzzle, placeOf("fx_bolt"));
    EXPECT_EQ(muzzle, placeOf("fx_flash"));

    const glm::vec3 away(10.0f, 20.0f, 0.0f);
    creature->setPosition(away);
    projectiles.update(0.5f, *game, engine.services());
    EXPECT_EQ(muzzle + glm::vec3(0.0f, 4.0f, 0.0f), placeOf("fx_bolt")) << "a quarter of the way";
    EXPECT_EQ(away + muzzle, placeOf("fx_flash"));

    // Its clip over, what is left in the air stays there, for a while.
    projectiles.update(0.75f, *game, engine.services());
    creature->setPosition(glm::vec3(0.0f));
    projectiles.update(0.25f, *game, engine.services());
    EXPECT_EQ(away + muzzle, placeOf("fx_flash"));
    projectiles.update(kImpactModelHold, *game, engine.services());
    EXPECT_FALSE(placeOf("fx_flash"));
    EXPECT_FALSE(placeOf("fx_bolt"));

    projectiles.launchSafeProjectile(*creature, *target, *weapon, shot, *game, engine.services());
    ASSERT_TRUE(placeOf("fx_bolt"));
    projectiles.clear();
    EXPECT_FALSE(placeOf("fx_flash"));
    EXPECT_FALSE(placeOf("fx_bolt"));
}

TEST_F(ShownOnBody, a_beam_runs_from_its_sources_hand_while_both_have_a_body) {
    serveBeam();
    rows[kTestVisual].progFXCessation = kMedalProgram;
    serveModel(makeModel("v_medal_dur", {}));
    const auto source = scene->newCreature(*game, engine, 2, "source", makeBody("body_c", hooks));
    source->setPosition(glm::vec3(0.0f, -10.0f, 0.0f));

    creature->applyEffect(std::make_shared<BeamEffect>(kTestVisual, source, BodyNode::Hand, false), DurationType::Permanent);
    EXPECT_EQ(source->position() + hookPlace("handconjure"), placeOf("v_lightns_dur"));
    EXPECT_TRUE(isBeamDrawn());

    source->setPosition(glm::vec3(5.0f, -10.0f, 0.0f));
    creature->update(0.0f);
    EXPECT_EQ(source->position() + hookPlace("handconjure"), placeOf("v_lightns_dur"));

    // With no body at an end, it has nowhere to run from or to.
    for (const auto &end : {creature, source}) {
        const auto body = modelNodeOf(end);
        end->setSceneNode(nullptr);
        creature->update(0.0f);
        EXPECT_FALSE(isBeamDrawn());
        swapBody(hooks);
        EXPECT_FALSE(isBeamDrawn()) << "a rebuild does not give it the end it lacks";
        end->setSceneNode(body);
        creature->update(0.0f);
        EXPECT_TRUE(isBeamDrawn());
    }
    // A body built anew takes it at once, as the game may be paused.
    swapBody(hooks);
    EXPECT_TRUE(isBeamDrawn());
    swapBody({"medalhook"});
    EXPECT_TRUE(isBeamDrawn()) << "a body without the hook still has a root to run to";

    creature->clearAllEffects();
    EXPECT_TRUE(placeOf("v_medal_dur")) << "the effect shows its end";
    EXPECT_FALSE(placeOf("v_lightns_dur"));
}

TEST_F(ShownOnBody, a_missed_beam_runs_to_a_stand_in_and_both_go) {
    serveBeam();
    serveModel(makeBody("c_dummy", {"impact"}));
    const auto source = scene->newCreature(*game, engine, 2, "source", makeBody("body_c", hooks));
    source->setPosition(glm::vec3(0.0f, -20.0f, 0.0f));

    creature->applyEffect(std::make_shared<BeamEffect>(kTestVisual, source, BodyNode::Hand, true), DurationType::Temporary, 2.0f);
    const auto end = placeOf("c_dummy");
    ASSERT_TRUE(end);
    EXPECT_NE(creature->position(), *end);
    EXPECT_LE(glm::distance(creature->position(), *end), 2.0f);
    EXPECT_TRUE(isBeamDrawn());

    // A body with no node for a beam to run to.
    serveBodySwap(engine, makeTexturedModel("body_b", "hook", {}));
    rebuildBody();
    EXPECT_TRUE(isBeamDrawn()) << "it still runs to the stand-in";
    creature->setSceneNode(nullptr);
    creature->update(1.0f);
    EXPECT_TRUE(isBeamDrawn()) << "the body it missed does not matter";

    creature->update(1.5f);
    EXPECT_FALSE(placeOf("c_dummy"));
    EXPECT_FALSE(placeOf("v_lightns_dur"));
}

TEST_F(ShownOnBody, what_a_program_attaches_hangs_from_its_hook_over_a_rebuilt_body) {
    rows[kTestVisual].progFXDuration = kMedalProgram;
    serveModel(makeModel("v_medal_dur", {}));
    applyVisual(kTestVisual, DurationType::Permanent);
    const auto before = shown("v_medal_dur");
    EXPECT_EQ(hookPlace("medalhook"), placeOf("v_medal_dur"));

    swapBody({"impact"});
    EXPECT_FALSE(placeOf("v_medal_dur"));
    swapBody(hooks);
    EXPECT_EQ(before, shown("v_medal_dur"));
    EXPECT_EQ(hookPlace("medalhook"), placeOf("v_medal_dur"));

    creature->clearAllEffects();
    EXPECT_FALSE(placeOf("v_medal_dur"));
}

TEST_F(ShownOnBody, the_visual_of_a_resisted_power_faces_its_source_and_turns_with_the_body) {
    rows[kTestVisual].progFXImpact = kResistProgram;
    serveModel(makeModel("v_fresist_imp", {}));
    const auto source = scene->newCreature(*game, engine, 2, "source", makeBody("body_c", hooks));
    source->setPosition(hookPlace("impact") + glm::vec3(10.0f, 0.0f, 0.0f));
    applyVisual(kTestVisual, DurationType::Instant, source);

    const auto facing = facingOf("v_fresist_imp");
    EXPECT_EQ(hookPlace("impact"), placeOf("v_fresist_imp"));
    creature->setFacing(glm::half_pi<float>());
    EXPECT_LT(glm::distance(glm::vec3(-facing.y, facing.x, 0.0f), facingOf("v_fresist_imp")), 1e-4f) << "a quarter turn on";
    EXPECT_NEAR(1.0f, std::abs(facing.y), 1e-4f) << "its X axis runs along the line to the source";

    creature->update(1.5f); // the program lasts a second
    EXPECT_FALSE(placeOf("v_fresist_imp"));
}

struct ShownOnBodyInTSL : ShownOnBody {
    ShownOnBodyInTSL() :
        ShownOnBody(GameID::TSL) {}
};

// The container screen lets the sounds of the world play on.
TEST_F(ShownOnBodyInTSL, a_bag_opens_at_once) {
    EXPECT_FLOAT_EQ(0.0f, waitToOpenBag());
}

TEST_F(ShownOnBodyInTSL, breath_let_go_stays_where_its_hook_was_until_the_area_drops_it) {
    static constexpr int kBreathProgram = 1703;
    rows[kTestVisual].progFXDuration = kBreathProgram;
    const auto breath = makeModel("v_MthMst", {});
    serveModel(breath);
    applyVisual(kTestVisual, DurationType::Permanent);
    creature->setPosition(glm::vec3(10.0f, 20.0f, 0.0f));
    const auto place = placeOf("v_MthMst");
    EXPECT_EQ(creature->position() + hookPlace("maskhook"), place);

    creature->clearAllEffects();
    creature->setPosition(glm::vec3(0.0f));
    EXPECT_EQ(place, placeOf("v_MthMst"));

    TestGameModule::updateReleasedPresentation(*area, 0.1f);
    EXPECT_FALSE(placeOf("v_MthMst")) << "it has no emitter that still has particles";

    applyVisual(kTestVisual, DurationType::Permanent);
    swapBody({"impact"});
    creature->clearAllEffects();
    EXPECT_FALSE(placeOf("v_MthMst")) << "one that its body has no hook for is nowhere to stay";
}

// The body dies with a creature that is destroyed without a fade.
TEST_F(ShownOnBodyInTSL, breath_stays_where_it_was_when_its_creature_is_destroyed_at_once) {
    static constexpr int kBreathProgram = 1703;
    rows[kTestVisual].progFXDuration = kBreathProgram;
    auto root = std::make_shared<graphics::ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    scene::addEmitterNode(*root, 1, "OmenEmitter01", graphics::ModelNode::Emitter::UpdateMode::Single, 10.0f);
    serveModel(std::make_shared<graphics::Model>("v_MthMst", 0, root, std::vector<std::shared_ptr<graphics::Animation>>(), "", 1.0f));
    applyVisual(kTestVisual, DurationType::Permanent);
    const auto place = placeOf("v_MthMst");
    ASSERT_TRUE(place);
    modelNodeOf(creature)->update(0.1f); // a puff in the air, for which the area keeps the breath
    area->add(creature);

    creature->setDeleteNoFade(true);
    area->destroyObject(*creature);
    creature.reset();
    area->update(0.0f);

    EXPECT_FALSE(placeOf("body_a"));
    EXPECT_EQ(place, placeOf("v_MthMst"));
}

// A shield stops only some kinds of bolt. The Force turns the others aside.
TEST_F(ShownOnBodyInTSL, a_missed_bolt_strikes_only_a_shield_that_stops_its_kind) {
    TwoDA::Builder baseItems;
    baseItems.columns({"equipableslots", "itemclass", "ammunitiontype"});
    baseItems.row({"48", "w_blaster", "1"});
    baseItems.row({"48", "w_ion", "2"});
    serveTable("baseitems", baseItems);
    TwoDA::Builder ammunition;
    ammunition.columns({"shieldhit"});
    ammunition.row({""});
    ammunition.row({"1"});
    ammunition.row({"0"});
    serveTable("ammunitiontypes", ammunition);
    const auto blaster = makeItem(*game, "blaster", 0, 1);
    const auto ion = makeItem(*game, "ion", 1, 1);
    const auto shooter = game->newCreature();
    shooter->setFacing(glm::pi<float>()); // towards the creature, which faces it
    creature->setHitPointsForTest(10);
    creature->attributes().addSpell(SpellType::ForceRedirection);
    ASSERT_TRUE(creature->applyEffect(std::make_shared<ForceShieldEffect>(1), DurationType::Permanent));

    EXPECT_EQ(AttackResultType::ShieldHit, creature->resolveRangedMiss(*shooter, blaster));
    EXPECT_EQ(AttackResultType::Parried, creature->resolveRangedMiss(*shooter, ion));
}

TEST_F(ShownOnBody, a_cast_goes_on_when_a_rebuilt_body_lacks_its_hooks) {
    Spell spell;
    spell.conjureVisuals = {"fx_head", "", ""};
    serveModel(makeModel("fx_head", {}));
    creature->spellCastVisuals().showConjure(*creature, spell);
    ASSERT_TRUE(placeOf("fx_head"));

    swapBody({"impact"});
    EXPECT_FALSE(placeOf("fx_head"));
    creature->spellCastVisuals().clear();
}

// The animation table names one clip for a heavy weapon's Sniper Shot, and a
// body can have it under the other name alone.
TEST_F(ShownOnBody, a_heavy_weapons_sniper_shot_shows_by_whichever_name_the_body_has) {
    const auto shoot = [this](const std::string &body, const std::string &named, const std::vector<std::string> &present) {
        std::vector<std::shared_ptr<graphics::Animation>> clips {makeAnimation("cpause1"), makeAnimation("pause1")};
        for (const auto &clip : present) {
            clips.push_back(makeAnimation(clip));
        }
        const auto shooter = scene->newCreature(*game, engine, 2, body, makeModel(body, std::move(clips)));
        shooter->setHitPointsForTest(10);
        shooter->update(0.0f); // stands in its pause
        PhysicalAttackSwing swing;
        swing.animations = {named};
        swing.clip = named;
        swing.ranged = true;
        AttackBuffer attacks;
        presentPhysicalAttack(*shooter, *creature, engine.services().game.animations, attacks, swing);
        shooter->update(0.0f);
        return modelNodeOf(shooter)->activeAnimationName();
    };

    EXPECT_EQ("b9a3", shoot("droid", "g9a3", {"b9a3"}));
    EXPECT_EQ("g9a3", shoot("man", "b9a3", {"g9a3"}));
    EXPECT_EQ("b9a3", shoot("woman", "b9a3", {"g9a3", "b9a3"})) << "the one its table names";
}

TEST_F(ShownOnBody, a_projectile_runs_between_hooks_or_heights_above_the_feet) {
    TwoDAs twoDas(engine.services().resource.resources); // never read: only discharges look anything up
    const auto hooked = scene->newCreature(*game, engine, 2, "hooked", makeBody("body_c", hooks));
    const auto bare = scene->newCreature(*game, engine, 3, "bare", makeBody("body_d", {}));
    hooked->setPosition(glm::vec3(0.0f, 10.0f, 0.0f));
    bare->setPosition(glm::vec3(0.0f, 20.0f, 0.0f));
    const glm::vec3 impact(0.0f, 0.0f, 1.25f); // the height it aims at without a hook
    const auto referenceTo = [this](const Object &object) {
        auto reference = SavedObjectReference::fromRuntimeId(object.id());
        game->bindSavedObjectReference(reference);
        return reference;
    };
    // The way between two objects, as the projectile sets out.
    const auto way = [&](ProjectileKind kind, const Object &caster, const Object &source, const Object &target) {
        SavedProjectile saved;
        saved.kind = kind;
        saved.caster = referenceTo(caster);
        saved.released = kind != ProjectileKind::LightsaberRoute;
        saved.legs.push_back({.source = referenceTo(source), .target = referenceTo(target), .duration = 1.0f, .targetHook = "impact", .ownsTargetHook = true});
        Projectiles projectiles(twoDas);
        projectiles.restorePresentations({saved}, *game, engine.services());
        projectiles.update(0.0f, *game, engine.services());
        const auto leg = projectiles.savePresentations().front().legs.front();
        return std::make_pair(leg.origin, leg.destination);
    };

    // A thrown lightsaber leaves the hand and comes back to it, and strikes
    // at the same height whatever the body.
    const auto thrown = ProjectileKind::LightsaberRoute;
    EXPECT_EQ(std::make_pair(hookPlace("rhand"), hooked->position() + impact), way(thrown, *creature, *creature, *hooked));
    EXPECT_EQ(std::make_pair(hooked->position() + hookPlace("impact"), hookPlace("rhand")), way(thrown, *creature, *hooked, *creature));
    EXPECT_EQ(std::make_pair(bare->position(), creature->position() + impact), way(thrown, *bare, *bare, *creature));
    EXPECT_EQ(std::make_pair(creature->position() + hookPlace("impact"), bare->position() + impact), way(thrown, *bare, *creature, *bare));
    EXPECT_EQ(bare->position() + impact, way(thrown, *creature, *bare, *creature).first);

    for (auto kind : {ProjectileKind::AttackBolt, ProjectileKind::Spell}) {
        EXPECT_EQ(hooked->position() + hookPlace("impact"), way(kind, *creature, *creature, *hooked).second);
        EXPECT_EQ(bare->position() + impact, way(kind, *creature, *creature, *bare).second);
    }

    Spell spell;
    spell.projectile = true;
    spell.projModel = makeModel("fx_ball", {});
    spell.projectileSpawn = "hand";
    Projectiles projectiles(twoDas);
    for (const auto &caster : {creature, bare}) {
        projectiles.beginSpell(*caster, *hooked, hooked->position(), spell, ProjectilePathType::Homing, *game, engine.services());
    }
    const auto readied = projectiles.savePresentations();
    EXPECT_EQ(hookPlace("handconjure"), readied[0].position);
    EXPECT_EQ(bare->position() + glm::vec3(0.0f, 0.0f, 1.0f), readied[1].position);
}

TEST_F(ShownOnBody, a_creature_is_marked_and_looked_at_by_the_hooks_of_its_body) {
    const glm::vec3 away(10.0f, 20.0f, 0.0f);
    creature->setPosition(away);
    EXPECT_EQ(away + hookPlace("talkdummy"), creature->getSelectablePosition());
    EXPECT_EQ(away + glm::vec3(0.0f, 0.0f, 2.0f), creature->freeLookPoint()) << "without either hook";

    swapBody({"head_g", "camerahook"});
    EXPECT_FLOAT_EQ(hookPlace("head_g").z, creature->headHeight());
    EXPECT_EQ(away + hookPlace("camerahook"), creature->freeLookPoint());

    swapBody({"freelookhook", "camerahook"});
    EXPECT_EQ(away + hookPlace("freelookhook"), creature->freeLookPoint());
}
