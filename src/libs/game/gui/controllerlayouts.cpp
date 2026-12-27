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

#include "reone/game/gui/controllerlayouts.h"

#include <map>
#include <set>

using namespace reone::gui;

namespace reone {

namespace game {

using Layouts = std::map<std::string, ControllerLayout>;
using Tags = std::vector<std::string>;

static constexpr auto kSouth = input::KeyCode::GamepadSouth;
static constexpr auto kEast = input::KeyCode::GamepadEast;
static constexpr auto kWest = input::KeyCode::GamepadWest;
static constexpr auto kNorth = input::KeyCode::GamepadNorth;
static constexpr auto kStart = input::KeyCode::GamepadStart;
static constexpr auto kLeftShoulder = input::KeyCode::GamepadLeftShoulder;
static constexpr auto kRightShoulder = input::KeyCode::GamepadRightShoulder;

/** A picture that only shows while its control does: the screen has the button do what the control does. */
static constexpr auto kFollows = input::KeyCode::Unknown;

/** TSL's layouts for a controller, by the names of the ones they take the place of, without their endings. */
static Layouts layoutsOfTSL() {
    Layouts layouts;
    const auto add = [&layouts](const std::string &name) -> ControllerLayout & {
        auto &layout = layouts[name];
        layout.resRef = name + "_x";
        layout.canvas = glm::ivec2 {640, 480};
        return layout;
    };

    // The title screen

    auto &mainMenu = add("mainmenu8x6");
    mainMenu.resRef = "mainmenu_x";
    // It has no button to exit by, which goes below the last.
    mainMenu.stands = {{"BTN_OPTIONS", "BTN_OPTIONS"}, {"BTN_EXIT", "BTN_OPTIONS", true}};
    mainMenu.places = {{"BTN_EXIT", {300, 422, 200, 30}}, {"BTN_WARP", {60, 417, 120, 30}}, {"LBL_Y", {36, 421, 22, 22}}};
    mainMenu.hints = {{"LBL_Y", {"BTN_WARP"}, kNorth}};
    mainMenu.columns = {{"BTN_NEWGAME", "BTN_LOADGAME", "BTN_MOVIES", "BTN_MUSIC", "BTN_OPTIONS", "BTN_EXIT"}};

    add("titlemovie").hints = {{"LBL_B", {"BTN_BACK"}, kFollows}};

    auto &music = add("titlemusic");
    music.rows = {{"LB_MUSIC", "BTN_SONG1", "BTN_SONG8"}};
    music.places = {{"SLI_VOLUME", {478, 414, 106, 22}}};
    // The arrows stay in the songs, and South plays the chosen one.
    music.hints = {{"LBL_B", {"BTN_BACK"}, kFollows}, {"", {"BTN_STOP"}, kWest, {}, true}, {"", {"BTN_NEXT"}, kNorth, {}, true}, {"", {"BTN_LOOP"}, kLeftShoulder, {}, true}};
    music.hidden = {"LBL_UPARROW", "LBL_DOWNARROW"};

    // Making a character

    add("maincg");
    add("qorcpnl").places = {{"BTN_BACK", {324, 436, 262, 22}}};
    layouts["qorcpnl"].scrolled = {"LB_DESC"};
    for (const char *name : {"custpnl", "quickpnl"}) {
        auto &steps = add(name);
        steps.places = {{"BTN_CANCEL", {324, 428, 128, 22}}, {"BTN_BACK", {458, 428, 128, 22}}};
        steps.hints = {{"", {"BTN_CANCEL"}, kWest, {}, true}};
    }
    add("leveluppnl").places = {{"BTN_BACK", {458, 428, 128, 22}}};
    add("classsel").hints = {{"LBL_B", {"BTN_BACK"}, kFollows}};
    add("portcust").hints = {{"LBL_A", {"BTN_ACCEPT"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}};

    auto &abilities = add("abchrgen");
    abilities.hints = {{"LBL_Y", {"BTN_RECOMMENDED"}, kNorth}, {"LBL_A", {"BTN_ACCEPT"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}};
    abilities.scrolled = {"LB_DESC"};

    auto &skills = add("skchrgen");
    for (const auto &[shortName, name] : std::initializer_list<std::pair<const char *, const char *>> {
             {"COM", "COMPUTER_USE"}, {"DEM", "DEMOLITIONS"}, {"STE", "STEALTH"}, {"AWA", "AWARENESS"}, {"PER", "PERSUADE"}, {"REP", "REPAIR"}, {"SEC", "SECURITY"}, {"TRE", "TREAT_INJURY"}}) {
        for (const char *step : {"_MINUS_", "_PLUS_"}) {
            skills.stands.push_back({std::string(shortName) + step + "BTN", std::string(name) + step + "LBL"});
        }
    }
    skills.hints = layouts["abchrgen"].hints;
    skills.scrolled = {"LB_DESC"};

    auto &feats = add("ftchrgen");
    feats.hints = layouts["abchrgen"].hints;
    feats.hints.push_back({"LBL_X", {"BTN_SELECT"}, kWest});
    feats.scrolled = {"LB_DESC"};

    auto &powers = add("pwrlvlup");
    powers.hints = {{"LBL_Y", {"RECOMMENDED_BTN"}, kNorth}, {"LBL_X", {"SELECT_BTN"}, kWest}, {"LBL_A", {"ACCEPT_BTN"}, kSouth}, {"LBL_B", {"BACK_BTN"}, kFollows}};
    powers.scrolled = {"LB_DESC"};

    auto &name = add("name");
    name.stands = {{"NAME_BOX_EDIT", "NAME_BOX_LBL"}};
    name.hints = {{"LBL_Y", {"BTN_RANDOM"}, kNorth}, {"LBL_B", {"BTN_BACK"}, kFollows}};
    // The keys of a second alphabet, in the place of the first's.
    name.hidden = {"LBL_X", "LBL_INTL"};
    for (int key = 1; key <= 65; ++key) {
        name.hidden.push_back("BTN_INT" + std::to_string(key));
    }

    // The in-game menu

    auto &top = add("top");
    // The map's and the journal's tabs have each other's names here.
    top.stands = {{"LBLH_JOU", "LBLH_MAP"}, {"LBLH_MAP", "LBLH_JOU"}};
    top.places = {{"BTN_EQU", {298, 40, 30, 30}}, {"BTN_INV", {331, 40, 30, 30}}, {"BTN_CHAR", {364, 40, 30, 30}}, {"BTN_ABI", {397, 40, 30, 30}}, {"BTN_MSG", {430, 40, 30, 30}}, {"BTN_JOU", {463, 40, 30, 30}}, {"BTN_MAP", {496, 40, 30, 30}}, {"BTN_OPT", {529, 40, 30, 30}}};

    auto &equip = add("equip");
    equip.stands = {{"LBL_BACK1", "LBL_CONFIGBACK"}, {"LBL_ATTACKMOD", "LBL_ATK"}, {"LBL_DAMTEXT", "LBL_DAM"}, {"LBL_TOHIT", "LBL_CONFIG1"}, {"LBL_DAMAGE", "LBL_CONFIG2"}, {"BTN_SWAPWEAPONS", "LBL_X_TEXT"}};
    equip.rows = {{"LB_ITEMS", "BTN_ITEM1", "BTN_ITEM8"}};
    equip.places = {{"LBL_CANTEQUIP", {90, 187, 190, 121}}};
    equip.hints = {{"LBL_A", {"BTN_EQUIP"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}, {"LBL_X", {"BTN_SWAPWEAPONS"}, kWest}};
    equip.hidden = {"LBL_START"};
    equip.scrolled = {"LB_DESC"};

    auto &inventory = add("inventory");
    inventory.stands = {{"BTN_ALL", "BTN_FILTER_ALL"}, {"BTN_DATAPADS", "BTN_FILTER_DATAPADS"}, {"BTN_WEAPONS", "BTN_FILTER_WEAPONS"}, {"BTN_ARMOR", "BTN_FILTER_ARMOR"}, {"BTN_USEABLE", "BTN_FILTER_USEABLE"}, {"BTN_MISC", "BTN_FILTER_MISC"}, {"LBL_FILTER", "BTN_FILTER"}, {"LBL_INV", "LBL_TITLE"}};
    inventory.rows = {{"LB_ITEMS", "BTN_ITEM1", "BTN_ITEM8"}};
    inventory.hints = {{"LBL_A", {"BTN_USEITEM"}, kSouth}, {"", {"BTN_ALL", "BTN_DATAPADS", "BTN_WEAPONS", "BTN_ARMOR", "BTN_USEABLE", "BTN_MISC", "BTN_QUESTS"}, kNorth}};
    inventory.scrolled = {"LB_DESCRIPTION"};

    auto &character = add("character");
    character.stands = {{"BTN_LEVELUP", "LBL_A_LEVEL_UP"}};
    // Its model turns under the pointer, behind the buttons over it.
    character.places = {{"BTN_3DCHAR", {54, 101, 262, 290}, true}};
    character.hints = {{"LBL_A", {"BTN_LEVELUP"}, kSouth}, {"LBL_Y", {"BTN_AUTO"}, kNorth}, {"LBL_BAR7", {"BTN_LEVELUP", "BTN_AUTO"}, kFollows}};
    character.hidden = {"LBL_X", "LBL_X_SCRIPTS"};

    auto &abilitiesPage = add("abilities");
    abilitiesPage.stands = {{"LBL_ABILITIES", "LBL_TITLE"}};
    abilitiesPage.places = {{"LB_DESC_FEATS", {322, 139, 262, 236}}};
    abilitiesPage.hints = {{"", {"BTN_SKILLS", "BTN_POWERS", "BTN_FEATS"}, kNorth}};
    abilitiesPage.scrolled = {"LB_DESC", "LB_DESC_FEATS"};

    auto &party = add("partyselect");
    party.stands = {{"BTN_DONE", "LBL_Exit"}};
    party.hints = {{"LBL_A", {"BTN_ACCEPT"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}, {"LBL_Start", {"BTN_DONE"}, kStart}};

    auto &journal = add("journal");
    // The orders take the place of the view's name, and the view's button goes
    // below.
    journal.places = {{"BTN_FILTER_TIME", {150, 73, 100, 23}}, {"BTN_FILTER_NAME", {258, 73, 100, 23}}, {"BTN_FILTER_PRIORITY", {366, 73, 100, 23}}, {"BTN_FILTER_PLANET", {474, 73, 100, 23}}, {"BTN_SWAPTEXT", {310, 398, 240, 22}}, {"LBL_SWAPBUTTON", {284, 399, 22, 22}}};
    journal.hints = {{"LBL_XBUTTON", {"BTN_MESSAGES"}, kWest}, {"LBL_SWAPBUTTON", {"BTN_SWAPTEXT"}, kNorth}, {"", {"BTN_FILTER_TIME", "BTN_FILTER_NAME", "BTN_FILTER_PLANET"}, kLeftShoulder, {}, true}};
    journal.hidden = {"LBL_CURRENTVIEW"};
    journal.scrolled = {"LBL_ITEM_DESCRIPTION"};

    auto &messages = add("messages");
    // West leaves for the journal, as closing the page does.
    messages.hints = {{"", {"BTN_EXIT"}, kWest}, {"", {"BTN_DIALOG", "BTN_FEEDBACK", "BTN_COMBAT", "BTN_EFFECTS"}, kNorth}};
    messages.scrolled = {"LB_DIALOG", "LB_MESSAGES", "LB_COMBAT", "LB_EFFECTS_GOOD"};

    auto &questItems = add("questitem");
    questItems.hints = {{"LBL_B", {"BTN_BACK"}, kFollows}};
    // A panel over the whole of it.
    questItems.hidden = {"TGuiLabel"};
    questItems.scrolled = {"LB_ITEM_DESCRIPTION"};

    add("map").hints = {{"LBL_X", {"BTN_RETURN"}, kWest}};

    // The settings. The pages of the graphics and the gameplay lack most of
    // what there is to set, so those keep their own layouts.

    auto &options = add("optionsingame");
    options.stands = {{"BTN_GRAPHICS", "BTN_GRAPHICSSOUND", true}, {"BTN_SOUND", "BTN_GRAPHICSSOUND", true}};
    options.places = {{"BTN_SOUND", {54, 328, 262, 36}}, {"BTN_QUIT", {54, 366, 262, 30}}};
    options.columns = {{"BTN_SAVEGAME", "BTN_LOADGAME", "BTN_GAMEPLAY", "BTN_FEEDBACK", "BTN_AUTOPAUSE", "BTN_GRAPHICS", "BTN_SOUND", "BTN_QUIT"}};
    options.scrolled = {"LB_DESC"};

    auto &mainOptions = add("optionsmain");
    mainOptions.stands = {{"BTN_GRAPHICS", "BTN_GRAPHICSSOUND", true}, {"BTN_SOUND", "BTN_DOWNLOAD", true}};
    mainOptions.hints = {{"LBL_B", {"BTN_BACK"}, kFollows}};
    mainOptions.columns = {{"BTN_GAMEPLAY", "BTN_FEEDBACK", "BTN_AUTOPAUSE", "BTN_GRAPHICS", "BTN_SOUND"}};
    mainOptions.scrolled = {"LB_DESC"};

    auto &autoPause = add("optautopause");
    autoPause.stands = {{"CB_ACTIONMENU", "CB_HORIZMENU", true}};
    autoPause.places = {{"CB_TRIGGERS", {66, 310, 240, 40}}, {"BTN_DEFAULT", {480, 414, 104, 22}}};
    autoPause.hints = {{"LBL_B", {"BTN_BACK"}, kFollows}, {"", {"BTN_DEFAULT"}, kNorth, {}, true}};
    autoPause.hidden = {"CB_VERTMENU"};
    autoPause.columns = {{"CB_ENDROUND", "CB_ENEMYSIGHTED", "CB_MINESIGHTED", "CB_PARTYKILLED", "CB_ACTIONMENU", "CB_TRIGGERS"}};
    autoPause.scrolled = {"LB_DETAILS"};

    auto &feedback = add("optfeedback");
    feedback.places = {{"LB_OPTIONS", {66, 100, 250, 292}}, {"BTN_DEFAULT", {480, 414, 104, 22}}};
    feedback.hints = layouts["optautopause"].hints;
    feedback.hidden = {"CB_TUTORIAL", "CB_HIDE", "CB_SUBTITLES", "CB_MINIMAP", "CB_RUMBLE", "CB_FLOATY", "CB_SUMMARY"};
    feedback.scrolled = {"LB_DESC"};

    auto &saveLoad = add("saveload");
    saveLoad.hints = {{"LBL_A", {"BTN_SAVELOAD"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}, {"LBL_Y", {"BTN_DELETE"}, kNorth}, {"LBL_X", {"BTN_FILTER"}, kWest}};
    saveLoad.hidden = {"LBL_FREEBLOCKS", "LBL_FREEBLOCKS_AMT"};

    // Panels of play

    auto &container = add("container");
    container.rows = {{"LB_ITEMS", "BTN_ITEM1", "BTN_ITEM5"}};
    container.hints = {{"LBL_BUTTON", {"BTN_OK"}, kSouth}, {"LBL_X", {"BTN_GIVEITEMS"}, kWest}, {"LBL_B", {"BTN_CANCEL"}, kFollows}};

    auto &store = add("store");
    store.rows = {{"LB_INVITEMS", "BTN_ITEM1", "BTN_ITEM8"}, {"LB_SHOPITEMS", "BTN_ITEM1", "BTN_ITEM8"}};
    store.hints = {{"LBL_A", {"BTN_Accept"}, kSouth}, {"LBL_X", {"BTN_Examine"}, kWest}, {"LBL_B", {"BTN_Cancel"}, kFollows}, {"", {"BTN_ALL", "BTN_WEAPONS", "BTN_ARMOR", "BTN_MISC"}, kNorth}};
    store.scrolled = {"LB_DESCRIPTION"};

    // The box of the skill an entry asks for goes with the skill's line, which
    // breaking items down has none of.
    auto &lab = add("chemical");
    lab.hints = {{"LBL_A", {"BTN_Accept"}, kSouth}, {"LBL_X", {"BTN_Examine"}, kWest}, {"LBL_B", {"BTN_Cancel"}, kFollows}, {"LBL_Y", {"BTN_CREATE_HEALTH", "BTN_CREATE_STIMS", "BTN_CREATE_MINES", "BTN_CREATE_GRENADES"}, kNorth}, {"LBL_BAR5", {"LBL_RELATEDSKILL"}, kFollows}, {"LBL_BAR6", {"LBL_RELATEDSKILL"}, kFollows}};
    lab.scrolled = {"LB_DESCRIPTION", "LB_DESCRIPTIONINV"};

    auto &workbench = add("component");
    workbench.rows = {{"LB_INVITEMS", "BTN_ITEM1", "BTN_ITEM8"}};
    // The kinds to make and the kinds to break take turns to show.
    workbench.hints = {{"LBL_A", {"BTN_Accept"}, kSouth}, {"LBL_X", {"BTN_Examine"}, kWest}, {"LBL_B", {"BTN_Cancel"}, kFollows}, {"", {"BTN_CREATE_ARMOR", "BTN_CREATE_RANGED", "BTN_CREATE_MELEE", "BTN_CREATE_LIGHTSABER", "BTN_CREATE_MISC", "BTN_BREAK_ALL", "BTN_BREAK_WEAPONS", "BTN_BREAK_ARMOR", "BTN_BREAK_USEABLE", "BTN_BREAK_MISC"}, kNorth}, {"LBL_BAR5", {"LBL_RELATEDSKILL"}, kFollows}, {"LBL_BAR6", {"LBL_RELATEDSKILL"}, kFollows}};
    workbench.scrolled = {"LB_DESCRIPTION", "LB_DESCRIPTIONINV"};

    auto &upgrade = add("upgrade");
    upgrade.stands = {{"BTN_OK", "LBL_A_ACTION"}, {"BTN_ASSEMBLE", "LBL_X_ASSEMBLE"}};
    upgrade.hints = {{"LBL_A", {"BTN_OK"}, kSouth}, {"LBL_X", {"BTN_ASSEMBLE"}, kWest}, {"LBL_B", {"BTN_BACK"}, kFollows}};
    upgrade.scrolled = {"LB_DESC"};

    auto &upgradeItems = add("upgradeitems");
    upgradeItems.hints = {{"LBL_A", {"BTN_UPGRADEITEM"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}};
    upgradeItems.hidden = {"LBL_X", "LBL_CREATE_ITEM"};
    upgradeItems.scrolled = {"LB_DESCRIPTION"};

    // Create Item goes in the row between the other two, which make room.
    auto &upgradeKinds = add("upgradesel");
    upgradeKinds.places = {{"LBL_A", {100, 406, 22, 22}}, {"BTN_UPGRADEITEMS", {127, 399, 126, 34}}, {"BTN_CREATEITEMS", {249, 399, 190, 34}}, {"LBL_B", {443, 406, 22, 22}}, {"BTN_BACK", {470, 399, 70, 34}}};
    upgradeKinds.hints = {{"LBL_A", {"BTN_UPGRADEITEMS"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}, {"", {"BTN_ALL", "BTN_LIGHTSABER", "BTN_RANGED", "BTN_MELEE", "BTN_ARMOR"}, kNorth}, {"", {"BTN_CREATEITEMS"}, kWest, {}, true}};
    upgradeKinds.hidden = {"LBL_X", "LBL_CREATE_ITEM"};
    upgradeKinds.scrolled = {"LB_DESCRIPTION"};

    auto &swoop = add("swoopup");
    swoop.hints = {{"LBL_B", {"BTN_BACK"}, kFollows}};
    swoop.hidden = {"LBL_RANALOG_LS"};
    swoop.scrolled = {"LB_DESC"};

    auto &scripts = add("scriptselect");
    scripts.hints = {{"LBL_AImg", {"BTN_Accept"}, kSouth}, {"LBL_BImg", {"BTN_Back"}, kFollows}};
    scripts.scrolled = {"LB_DESC"};

    add("computer").scrolled = {"LB_MESSAGE"};
    add("computercam");
    add("galaxymap").hints = {{"LBL_A", {"BTN_ACCEPT"}, kSouth}, {"LBL_B", {"BTN_BACK"}, kFollows}};
    add("loadscreen");

    // Pazaak

    add("pazaakwager").hints = {{"LBL_A", {"BTN_WAGER"}, kSouth}, {"LBL_B", {"BTN_QUIT"}, kFollows}};

    auto &deck = add("pazaaksetup");
    deck.stands = {{"BTN_CLEARCARDS", "LBL_XTEXT"}};
    deck.hints = {{"LBL_ABUTTON", {"BTN_ATEXT"}, kSouth}, {"LBL_XBUTTON", {"BTN_CLEARCARDS"}, kWest}, {"LBL_YBUTTON", {}, kNorth}};

    auto &board = add("pazaakgame");
    board.stands = {{"LBL_FLIPLEGEND", "LBL_BTEXT"}, {"LBL_FLIPICON", "LBL_BBUTTON"}, {"LBL_CHANGELEGEND", "LBL_WTEXT"}, {"LBL_CHANGEICON", "LBL_WBUTTON"}};
    board.places = {{"BTN_FORFEITGAME", {104, 426, 200, 20}}};
    const Tags hand {"BTN_PLRSIDE0", "BTN_PLRSIDE1", "BTN_PLRSIDE2", "BTN_PLRSIDE3"};
    board.hints = {{"LBL_XBUTTON", {"BTN_XTEXT"}, kSouth},
                   {"LBL_YBUTTON", {"BTN_YTEXT"}, kNorth},
                   {"LBL_ABUTTON", {}, kWest},
                   {"", {"BTN_FLIP0", "BTN_FLIP1", "BTN_FLIP2", "BTN_FLIP3"}, kRightShoulder, hand},
                   {"", {"BTN_CHANGE0", "BTN_CHANGE1", "BTN_CHANGE2", "BTN_CHANGE3"}, kLeftShoulder, hand}};

    // Boxes. The message boxes size themselves round their text and their two
    // buttons, one above the other, so those stay as they are. South presses
    // the one that is lit, which the pad moves between.

    auto &confirm = add("confirm");
    confirm.places = {{"TGuiPanel", {175, 190, 290, 100}}, {"LBL_A", {58, 42, 22, 22}}, {"LBL_B", {58, 69, 22, 22}}};
    confirm.kept = {"BTN_OK", "BTN_CANCEL", "LB_MESSAGE"};
    confirm.hints = {{"LBL_A", {"BTN_OK"}, kFollows}, {"LBL_B", {"BTN_CANCEL"}, kFollows}};
    confirm.hidden = {"LBL_OK", "LBL_CANCEL", "LBL_RANALOG"};
    confirm.columns = {{"BTN_OK", "BTN_CANCEL"}};
    confirm.scrolled = {"LB_MESSAGE"};

    auto &datapad = add("datapad");
    datapad.places = {{"LBL_A", {178, 248, 22, 22}}, {"LBL_B", {45, 248, 22, 22}}};
    datapad.kept = {"BTN_OK", "BTN_CANCEL", "LB_MESSAGE"};
    datapad.hints = layouts["confirm"].hints;
    datapad.hidden = {"LBL_OK", "LBL_CANCEL"};
    datapad.scrolled = {"LB_MESSAGE"};

    add("gameover").hints = {{"LBL_A", {"BTN_LASTSAVE"}, kSouth}, {"LBL_X", {"BTN_LOADGAME"}, kWest}, {"LBL_B", {"BTN_QUIT"}, kEast}};
    add("skillinfo").hints = {{"LBL_A", {"BTN_OK"}, kSouth}};
    add("statussummary").hints = {{"LBL_A", {"BTN_OK"}, kSouth}};
    return layouts;
}

/**
 * What a controller's buttons do on the screens that keep their own layouts,
 * by the layouts' names, without TSL's ending: KotOR's, which has layouts for
 * a controller for play alone, and the settings pages of either title. They
 * click the buttons the pad cannot step to, or link the ones it should. South's
 * are named even where the screen takes its press as Return.
 */
static Layouts pressesOnOwn(bool tsl) {
    Layouts layouts;
    for (const char *page : {"optgameplay", "optgraphics", "optgraphicsadv", "optgraphicadv", "optsound", "optsoundadv", "optmouse"}) {
        layouts[page].hints = {{"", {"BTN_DEFAULT"}, kNorth}};
        layouts[page].scrolled = {"LB_DESC"};
    }
    // East keeps what these pages set.
    for (const char *page : {"optgraphicsadv", "optgraphicadv", "optsoundadv"}) {
        layouts[page].hints.push_back({"", {"BTN_CANCEL"}, kWest});
    }
    layouts["optkeymapping"].hints = {{"", {"BTN_Filter_Move", "BTN_Filter_Game", "BTN_Filter_Mini"}, kWest}, {"", {"BTN_Default"}, kNorth}, {"", {"BTN_Accept"}, kStart}};
    if (tsl) {
        return layouts;
    }
    layouts["optautopause"].hints = {{"", {"BTN_DEFAULT"}, kNorth}};
    layouts["optautopause"].scrolled = {"LB_DETAILS"};
    // The layouts' own links pass over one of these each.
    layouts["optautopause"].columns = {{"CB_ENDROUND", "CB_ENEMYSIGHTED", "CB_MINESIGHTED", "CB_PARTYKILLED", "CB_ACTIONMENU", "CB_TRIGGERS"}};
    layouts["optgraphicsadv"].columns = {{"BTN_TEXQUAL", "BTN_ANTIALIAS", "BTN_ANISOTROPY", "CB_FRAMEBUFF", "CB_SOFTSHADOWS", "CB_VSYNC"}};
    layouts["optfeedback"].hints = {{"", {"BTN_DEFAULT"}, kNorth}};
    layouts["optfeedback"].scrolled = {"LB_DESC"};

    // Making a character

    for (const char *name : {"custpnl", "quickpnl"}) {
        layouts[name].hints = {{"", {"BTN_CANCEL"}, kWest}};
    }
    for (const char *name : {"abchrgen", "skchrgen"}) {
        layouts[name].hints = {{"", {"BTN_ACCEPT"}, kSouth}, {"", {"BTN_RECOMMENDED"}, kNorth}};
        layouts[name].scrolled = {"LB_DESC"};
    }
    layouts["ftchrgen"].hints = {{"", {"BTN_ACCEPT"}, kSouth}, {"", {"BTN_SELECT"}, kWest}, {"", {"BTN_RECOMMENDED"}, kNorth}};
    layouts["ftchrgen"].scrolled = {"LB_DESC"};
    layouts["pwrlvlup"].hints = {{"", {"ACCEPT_BTN"}, kSouth}, {"", {"SELECT_BTN"}, kWest}, {"", {"RECOMMENDED_BTN"}, kNorth}};
    layouts["pwrlvlup"].scrolled = {"LB_DESC"};
    layouts["portcust"].hints = {{"", {"BTN_ACCEPT"}, kSouth}};
    layouts["name"].hints = {{"", {"END_BTN"}, kSouth}, {"", {"BTN_RANDOM"}, kNorth}};

    // The in-game menu

    layouts["equip"].hints = {{"", {"BTN_EQUIP"}, kSouth}};
    layouts["equip"].scrolled = {"LB_DESC"};
    layouts["inventory"].hints = {{"", {"BTN_USEITEM"}, kSouth}, {"", {"BTN_QUESTITEMS"}, kWest}};
    layouts["inventory"].scrolled = {"LB_DESCRIPTION"};
    layouts["character"].hints = {{"", {"BTN_LEVELUP"}, kSouth}, {"", {"BTN_SCRIPTS"}, kWest}, {"", {"BTN_AUTO"}, kNorth}};
    layouts["scriptselect"].hints = {{"", {"BTN_Accept"}, kSouth}};
    layouts["scriptselect"].scrolled = {"LB_DESC"};
    layouts["abilities"].hints = {{"", {"BTN_SKILLS", "BTN_POWERS", "BTN_FEATS"}, kNorth}};
    layouts["abilities"].scrolled = {"LB_DESC"};
    layouts["messages"].hints = {{"", {"BTN_SHOW"}, kNorth}};
    layouts["messages"].scrolled = {"LB_DIALOG", "LB_MESSAGES"};
    layouts["journal"].hints = {{"", {"BTN_QUESTITEMS"}, kWest}, {"", {"BTN_SWAPTEXT"}, kNorth}, {"", {"BTN_SORT"}, kLeftShoulder}};
    layouts["journal"].scrolled = {"LBL_ITEM_DESCRIPTION"};
    layouts["questitem"].scrolled = {"LB_ITEM_DESCRIPTION"};
    layouts["map"].hints = {{"", {"BTN_PRTYSLCT"}, kSouth}, {"", {"BTN_RETURN"}, kWest}};
    layouts["partyselection"].hints = {{"", {"BTN_ACCEPT"}, kSouth}, {"", {"BTN_DONE"}, kStart}};
    layouts["saveload"].hints = {{"", {"BTN_SAVELOAD"}, kSouth}, {"", {"BTN_DELETE"}, kNorth}};

    // Panels of play

    layouts["container"].hints = {{"", {"BTN_OK"}, kSouth}, {"", {"BTN_GIVEITEMS"}, kWest}};
    layouts["container"].below = ControllerLayout::Below {{"LB_ITEMS"}, {"BTN_OK", "BTN_GIVEITEMS", "BTN_CANCEL"}};
    layouts["store"].below = ControllerLayout::Below {{"LB_SHOPITEMS", "LB_INVITEMS"}, {"BTN_Accept", "BTN_Examine", "BTN_Cancel"}};
    layouts["store"].hints = {{"", {"BTN_Accept"}, kSouth}, {"", {"BTN_Examine"}, kWest}};
    layouts["store"].scrolled = {"LB_DESCRIPTION"};
    layouts["upgrade"].hints = {{"", {"BTN_ASSEMBLE"}, kWest}};
    layouts["upgrade"].scrolled = {"LB_DESC", "LB_DESC_LS"};
    layouts["upgradeitems"].hints = {{"", {"BTN_UPGRADEITEM"}, kSouth}};
    layouts["upgradeitems"].scrolled = {"LB_DESCRIPTION"};
    layouts["galaxymap"].hints = {{"", {"BTN_ACCEPT"}, kSouth}};
    layouts["computer"].scrolled = {"LB_MESSAGE"};
    layouts["confirm"].scrolled = {"LB_MESSAGE"};

    // Pazaak

    layouts["pazaakwager"].hints = {{"", {"BTN_WAGER"}, kSouth}};
    layouts["pazaaksetup"].hints = {{"", {"BTN_ATEXT"}, kStart}};
    const Tags hand {"BTN_PLRSIDE0", "BTN_PLRSIDE1", "BTN_PLRSIDE2", "BTN_PLRSIDE3"};
    layouts["pazaakgame"].hints = {{"", {"BTN_XTEXT"}, kSouth}, {"", {"BTN_YTEXT"}, kNorth}, {"", hand, kWest, hand}, {"", {"BTN_FLIP0", "BTN_FLIP1", "BTN_FLIP2", "BTN_FLIP3"}, kRightShoulder, hand}};
    return layouts;
}

// Those layouts have no pictures of buttons, so each is drawn on its control.
static Layouts layoutsOfOwn(bool tsl) {
    Layouts layouts = pressesOnOwn(tsl);
    for (auto &[name, layout] : layouts) {
        for (auto &hint : layout.hints) {
            hint.drawn = true;
        }
    }
    return layouts;
}

// Play's interface with a controller, the same in both titles but for its name.
static ControllerLayout layoutOfPlay(bool tsl) {
    ControllerLayout play;
    play.resRef = tsl ? "maininterface_x" : "maininterface";
    play.canvas = glm::ivec2 {640, 480};
    play.stands = {{"LBL_COMBATBG3", "LBL_BG1"}};
    // The combat line is on a band across the top of the screen, whose edges
    // lie past the screen's. The portraits and the map take the pointer, and
    // the reticles keep inside its edges. The place of the menu's buttons is
    // where the pause's box hangs from, below the map.
    play.places = {{"BTN_CHAR1", {483, 378, 58, 58}},
                   {"BTN_CHAR2", {534, 341, 32, 32}},
                   {"BTN_CHAR3", {545, 305, 32, 32}},
                   {"BTN_MINIMAP", {518, 39, 68, 68}},
                   {"LBL_ARROW_MARGIN", {32, 24, 576, 432}},
                   {"LBL_CMBTMSGBG", {-10, -10, 660, tsl ? 72 : 69}, true, "LBL_SOLOMODE"},
                   {"LBL_CMBTMODEMSG", {48, 34, 544, 21}, false, "LBL_NAME"},
                   {"LBL_JOURNAL", {343, 74, 32, 32}},
                   {"BTN_EQU", {-200, tsl ? 138 : 112, 1, 1}}};
    play.hidden = {"LBL_HIGHLIGHT"};
    return play;
}

static ControllerLayout layoutOfPause() {
    ControllerLayout pause;
    pause.resRef = "pause_x";
    pause.places = {{"BTN_UNPAUSE", {0, 0, 231, 66}}};
    return pause;
}

// The bark bubble and the transition's banner keep their layouts, which fit
// beside the map on the play interface's screen.
static ControllerLayout layoutOverPlay(const std::string &resRef) {
    ControllerLayout over;
    over.resRef = resRef;
    over.canvas = glm::ivec2 {640, 480};
    return over;
}

const ControllerLayout *controllerLayoutFor(const std::string &resRef, bool tsl) {
    static const Layouts kTSL {layoutsOfTSL()};
    static const Layouts kOwnK1 {layoutsOfOwn(false)};
    static const Layouts kOwnTSL {layoutsOfOwn(true)};
    static const std::string kEnding {"_p"};
    static const ControllerLayout kPlayK1 {layoutOfPlay(false)};
    static const ControllerLayout kPlayTSL {layoutOfPlay(true)};
    static const ControllerLayout kPauseTSL {layoutOfPause()};
    // KotOR's play interface has a layout for each screen size it offered.
    static const std::set<std::string> kPlayNamesK1 {"mipc28x6", "mipc210x7", "mipc212x9", "mipc212x10", "mipc216x12"};
    if (!tsl && kPlayNamesK1.count(resRef) > 0) {
        return &kPlayK1;
    }
    if (tsl && resRef == "mipc28x6_p") {
        return &kPlayTSL;
    }
    static const std::string kBark {tsl ? "barkbubble_p" : "barkbubble"};
    static const std::string kTransition {tsl ? "areatrans_p" : "areatransition"};
    static const ControllerLayout kBarkLayout {layoutOverPlay(kBark)};
    static const ControllerLayout kTransitionLayout {layoutOverPlay(kTransition)};
    if (resRef == kBark) {
        return &kBarkLayout;
    }
    if (resRef == kTransition) {
        return &kTransitionLayout;
    }
    if (tsl && resRef == "pause_p") {
        return &kPauseTSL;
    }
    std::string name = resRef;
    if (tsl) {
        if (resRef.size() <= kEnding.size() || resRef.compare(resRef.size() - kEnding.size(), kEnding.size(), kEnding) != 0) {
            return nullptr;
        }
        name.resize(resRef.size() - kEnding.size());
        const auto made = kTSL.find(name);
        if (made != kTSL.end()) {
            return &made->second;
        }
    }
    const auto &own = tsl ? kOwnTSL : kOwnK1;
    const auto found = own.find(name);
    return found != own.end() ? &found->second : nullptr;
}

} // namespace game

} // namespace reone
