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

#include "reone/game/gui/hud.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "reone/audio/mixer.h"
#include "reone/game/action/castspellatlocation.h"
#include "reone/game/action/castspellatobject.h"
#include "reone/game/action/usefeat.h"
#include "reone/game/combat.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/spell.h"
#include "reone/game/di/services.h"
#include "reone/game/effect/visual.h"
#include "reone/game/game.h"
#include "reone/game/gui/map.h"
#include "reone/game/gui/portraitmarks.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object/area.h"
#include "reone/game/object/camera.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/module.h"
#include "reone/game/party.h"
#include "reone/game/savedruntime.h"
#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/control/label.h"
#include "reone/gui/guis.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/fonts.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/system/logutil.h"
#include "reone/system/smallvector.h"

using namespace reone::audio;

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

// Pause indicator

/** Pause indicator text for a pause reason; `press` shows the unpause prompt. */
struct PauseReasonText {
    int k1StrRef;
    int k2StrRef;
    bool press;
};

/** The indicator's text for \p reason; the reasons it leaves out show no indicator. */
static std::optional<PauseReasonText> pauseReasonText(PauseReason reason) {
    switch (reason) {
    case PauseReason::Player:
        return PauseReasonText {1508, 1508, true};
    case PauseReason::EnemySighted:
        return PauseReasonText {48212, 48732, false};
    case PauseReason::EndOfCombatRound:
        return PauseReasonText {42432, 42432, true};
    case PauseReason::ActionMenu:
        return PauseReasonText {42482, 42482, true};
    case PauseReason::NewTargetSelected:
        return PauseReasonText {42481, 42481, true};
    case PauseReason::PartyKilled:
        return PauseReasonText {42397, 42397, true};
    case PauseReason::MineSighted:
        return PauseReasonText {49118, 48735, false};
    case PauseReason::CombatOrder:
        return PauseReasonText {48423, 48734, true};
    default:
        return std::nullopt;
    }
}

/** TSL's unpause prompt under the reason. */
static constexpr int kK2PausePressStrRef = 136311;
/** TSL's unpause prompts in a swoop race and in any other minigame. */
static constexpr int kK2SwoopPausePressStrRef = 136309;
static constexpr int kK2MinigamePausePressStrRef = 136318;
/** The prompt sits this far below the reason, and the panel ends this far below its last line, before scaling. */
static constexpr int kPausePromptGap = 2;
static constexpr int kPausePanelBottomPadding = 5;
/** The panel's distance below the menu bar and from the right edge of the screen, before scaling. */
static constexpr int kK1PausePanelMargin = 3;
static constexpr int kK2PausePanelTop = 11;
static constexpr int kK2PausePanelRight = 6;

// END Pause indicator

static std::string g_attackIcon("i_attack");

/** The action queue's icons for round entries that show no command of their own. */
static const std::string kEquipIcon {"i_equip"};
static const std::string kUnequipIcon {"i_unequip"};
static const std::string kDefensiveStanceIcon {"i_stancedef"};
static const std::string kSwitchWeaponsIcon {"i_swtchwpn"};
/** The number of icons in the action queue. */
static constexpr size_t kActionQueueSize = 4;
/** The alpha of the queue's first icon while no round action is under way. */
static constexpr float kIdleActionQueueOpacity = 0.25f;

/**
 * A cast shows its spell's icon. The use of an item shows the item's icon
 * while the item is still in the game, and nothing once it is gone.
 */
static std::shared_ptr<graphics::Texture> castIcon(const Spell &spell, const std::optional<std::shared_ptr<Item>> &item) {
    if (!item) {
        return spell.icon;
    }
    return *item && (*item)->isRuntimeLive() ? (*item)->icon() : nullptr;
}

/**
 * TSL's box of the action bar's announcements and prompts: its place on the
 * authored canvas, its frame in the interface's green, its fill tinted like
 * the rest of the HUD, and its text in the highlight colour.
 */
static constexpr char kNoticeBoxTag[] = "LBL_ACTIONNOTICE";
static const gui::Control::Extent kNoticeBoxExtent {4, 398, 252, 96};
static constexpr char kNoticeBoxCorner[] = "uibit_brdr_16bct";
static constexpr char kNoticeBoxEdge[] = "uibit_brdr_16bet";
static constexpr char kNoticeBoxFill[] = "uibit_fill_2bt";
static constexpr int kNoticeBoxBorderDimension = 16;
static constexpr int kNoticeBoxInnerOffset = 10;
static constexpr int kNoticeBoxInnerOffsetY = 12;
static constexpr char kNoticeBoxFont[] = "dialogfont16x16";

/** The combat line shown while the leader is held helpless. */
static constexpr int kLeaderDebilitatedCombatMessage = 47915;
/** The visuals the player character shows on a shift to the dark or light side (TSL). */
static constexpr int kDarkSideVisual = 9014;
static constexpr int kLightSideVisual = 9015;

/** The canvas the HUD is laid out on and scaled from, whatever its layout. */
static constexpr glm::ivec2 kLayoutCanvasSize {800, 600};
/** The combat controls, centred under the screen's middle. */
static constexpr const char *kCentredCombatControls[] = {
    "BTN_CLEARALL", "BTN_CLEARONE", "BTN_CLEARONE2",
    "LBL_CMBTMODEMSG", "LBL_CMBTMSGBG", "LBL_COMBATBG1", "LBL_COMBATBG2", "LBL_COMBATBG3",
    "LBL_QUEUE0", "LBL_QUEUE1", "LBL_QUEUE2", "LBL_QUEUE3"};
/** How far inside its box's top KotOR's layouts place a portrait, clear of the box's top line. */
static constexpr int kPortraitInset = 2;

/**
 * The controls KotOR's layouts for larger screens stretch with the screen:
 * the combat line and its backing across the top, and the margin bounding
 * the hover reticle.
 */
static constexpr const char *kStretchedControls[] = {"LBL_CMBTMODEMSG", "LBL_CMBTMSGBG", "LBL_ARROW_MARGIN"};

/**
 * The HUD's plain art, which takes no clicks of its own but keeps the pointer
 * from the world behind it. The portraits' pictures and marks lie on their
 * backs, and the queue's icons on the combat backing.
 */
static constexpr const char *kPlainArt[] = {
    "LBL_MOULDING1", "LBL_MOULDING2", "LBL_MOULDING3", "LBL_MENUBG", "LBL_MAPBORDER",
    "LBL_BACK1", "LBL_BACK2", "LBL_BACK3",
    "PB_VIT1", "PB_VIT2", "PB_VIT3", "PB_FORCE1", "PB_FORCE2", "PB_FORCE3",
    "LBL_COMBATBG1", "LBL_COMBATBG2", "LBL_COMBATBG3", "LBL_CMBTMODEMSG",
    "LBL_ACTIONDESCBG", kNoticeBoxTag,
    "LBL_JOURNAL", "LBL_CASH", "LBL_PLOTXP", "LBL_STEALTHXP",
    "LBL_DARKSHIFT", "LBL_LIGHTSHIFT", "LBL_ITEMRCVD", "LBL_ITEMLOST"};

/** The art of KotOR's vitality bars on a controller's layout, bent round the portraits. */
static constexpr char kVitalityArt[] = "lbl_health";
static constexpr char kPoisonedVitalityArt[] = "lbl_healthp";

/** The art of the target's health bar and of the box behind it on KotOR's. */
static constexpr char kFriendBarArt[] = "friend_bar";
static constexpr char kEnemyBarArt[] = "enemy_bar";
static constexpr char kPoisonBarArt[] = "poison_bar";
static constexpr char kFriendBoxArt[] = "lbl_miindic01f";
static constexpr char kEnemyBoxArt[] = "lbl_miindic01e";

void HUD::init() {
    // Picked as the HUD loads rather than as it is made, so making one reads
    // no files.
    _layout = chooseLayout();
    _resRef = _layout.resRef;
    GameGUI::init();
}

HUD::Layout HUD::chooseLayout() const {
    if (isTSL()) {
        return {guiResRef("mipc28x6"), kLayoutCanvasSize};
    }
    // KotOR has a HUD for each of the screen sizes it offered, picked by the
    // screen's width and, 1280 wide, its height; any other screen takes the
    // 800x600 one. A layout missing from the game's files gives way to the
    // next one here: KotOR ships no layout for 1280x1024, whose screen takes
    // the 1280x960 one, made for the same width. Whichever it is, the HUD is
    // placed on the 800x600 canvas (placeOnCanvas) and scaled from it.
    const GraphicsOptions &options = _game.options().graphics;
    SmallVector<Layout, 3> candidates;
    if (options.width == 1024) {
        candidates.push_back({"mipc210x7", {1024, 768}});
    } else if (options.width == 1280 && options.height == 1024) {
        candidates.push_back({"mipc212x10", {1280, 1024}});
        candidates.push_back({"mipc212x9", {1280, 960}});
    } else if (options.width == 1280 && options.height == 960) {
        candidates.push_back({"mipc212x9", {1280, 960}});
    } else if (options.width == 1600) {
        candidates.push_back({"mipc216x12", {1600, 1200}});
    }
    candidates.push_back({"mipc28x6", kLayoutCanvasSize});
    for (size_t i = 0; i + 1 < candidates.size(); ++i) {
        if (_services.resource.gffs.get(candidates[i].resRef, ResType::Gui)) {
            return candidates[i];
        }
    }
    return candidates.back();
}

// Places the HUD's controls of a layout made for a larger screen on the
// 800x600 canvas, on one axis: a control in the far half of the layout's
// \p size comes \p extra nearer, a centred one half of it, and one stretched
// across the middle keeps its near edge and is \p extra shorter.
static void placeOnCanvasAxis(int &position, int &length, int size, int extra, bool stretched, bool centred) {
    if (stretched && 2 * position < size && 2 * (position + length) > size) {
        length -= extra;
    } else if (centred) {
        position -= extra / 2;
    } else if (2 * position >= size) {
        position -= extra;
    }
}

void HUD::placeOnCanvas() {
    // A controller's layout has a canvas of its own.
    if (_layout.size == kLayoutCanvasSize || _gui->controllerCanvas()) {
        return;
    }
    const auto gff = _services.resource.gffs.get(_layout.resRef, ResType::Gui);
    if (!gff) {
        return;
    }
    const glm::ivec2 extra = _layout.size - kLayoutCanvasSize;
    const auto layout = resource::generated::parseGUI(*gff);
    for (const auto &entry : layout.CONTROLS) {
        auto control = _gui->findControl(entry.TAG);
        if (!control) {
            continue;
        }
        const bool stretched = std::find(std::begin(kStretchedControls), std::end(kStretchedControls), entry.TAG) != std::end(kStretchedControls);
        const bool centred = std::find(std::begin(kCentredCombatControls), std::end(kCentredCombatControls), entry.TAG) != std::end(kCentredCombatControls);
        // From the layout's own extent, so a HUD built again on the same
        // controls places them once.
        Control::Extent extent(entry.EXTENT.LEFT, entry.EXTENT.TOP, entry.EXTENT.WIDTH, entry.EXTENT.HEIGHT);
        placeOnCanvasAxis(extent.left, extent.width, _layout.size.x, extra.x, stretched, centred);
        placeOnCanvasAxis(extent.top, extent.height, _layout.size.y, extra.y, stretched, false);
        control->setAuthoredExtent(std::move(extent));
    }
    // The layout for a screen 1600 wide has the portraits' boxes a row lower
    // than the others do, where each portrait covers its box's top line.
    for (int i = 1; i <= 3; ++i) {
        auto box = _gui->findControl("LBL_BACK" + std::to_string(i));
        auto portrait = _gui->findControl("LBL_CHAR" + std::to_string(i));
        if (box && portrait) {
            auto extent = box->authoredExtent();
            extent.top = std::min(extent.top, portrait->authoredExtent().top - kPortraitInset);
            box->setAuthoredExtent(std::move(extent));
        }
    }
    _gui->refreshLayout();
}

// Places a control in its box along an axis by where the layout has it there,
// its edges rounded inwards: the box's art is stretched to the box as drawn,
// and rounding the two apart could cover a line of it.
static void fitInBoxAxis(int authored, int authoredLength, int authoredBox, int authoredBoxLength, int box, int boxLength,
                         int &position, int &length) {
    if (authoredBoxLength <= 0) {
        return;
    }
    const int start = authored - authoredBox;
    const int end = start + authoredLength;
    const int inset = (start * boxLength + authoredBoxLength - 1) / authoredBoxLength;
    position = box + inset;
    length = std::max(end * boxLength / authoredBoxLength - inset, 0);
}

static void fitInBox(Control &control, const Control &box) {
    const auto &authored = control.authoredExtent();
    const auto &authoredBox = box.authoredExtent();
    const auto &boxExtent = box.extent();
    auto extent = control.extent();
    fitInBoxAxis(authored.left, authored.width, authoredBox.left, authoredBox.width, boxExtent.left, boxExtent.width,
                 extent.left, extent.width);
    fitInBoxAxis(authored.top, authored.height, authoredBox.top, authoredBox.height, boxExtent.top, boxExtent.height,
                 extent.top, extent.height);
    control.setExtent(std::move(extent));
}

void HUD::preload(IGUI &gui) {
    gui.setResolution(kHUDCanvasWidth, kHUDCanvasHeight);
    gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
    setActiveTextColors(gui);

    for (auto tag : kCentredCombatControls) {
        gui.setControlScaling(tag, GUI::ScalingMode::ScaledRelativeToCenter);
    }
}

void HUD::onGUILoaded() {
    placeOnCanvas();
    bindControls();
    bindPortraits();
    fitPortraits();

    if (!_game.isTSL()) {
        // The GUI control tree outlives this wrapper in the GUI cache. Derive
        // from the live layout inputs so rebuilding a HUD cannot feed the
        // previous presentation scale back into itself.
        const float combatTextScale = _gui->scale() * _gui->textScale() * kK1CombatTextScale;
        // A controller's layout has a font of its own for the combat line, the
        // name and the description.
        const bool ownFonts = _gui->controllerCanvas().has_value();
        for (Control *control : {
                 ownFonts ? nullptr : static_cast<Control *>(_controls.LBL_CMBTMODEMSG.get()),
                 ownFonts ? nullptr : static_cast<Control *>(_controls.LBL_NAME.get()),
                 static_cast<Control *>(_controls.BTN_CLEARALL.get()),
                 static_cast<Control *>(_controls.BTN_CLEARONE.get()),
                 static_cast<Control *>(_controls.BTN_CLEARONE2.get())}) {
            if (control) {
                control->setScale(combatTextScale);
            }
        }
        if (auto actionDescription = ownFonts ? nullptr : findControl<gui::Label>("LBL_ACTIONDESC")) {
            actionDescription->setScale(combatTextScale);
        }
    }

    // TSL's party bars, and those of a controller's layout, show their art at
    // the bar's size, cut to the value.
    if (_game.isTSL() || _gui->controllerCanvas()) {
        for (auto &bar : {_controls.PB_VIT1, _controls.PB_VIT2, _controls.PB_VIT3,
                          _controls.PB_FORCE1, _controls.PB_FORCE2, _controls.PB_FORCE3}) {
            bar->setRevealsArt(true);
        }
    }

    // The menu strip and the action queue are icon artwork, magnified on any
    // modern screen, so they get their alpha edge reconstructed.
    for (auto &icon : {_controls.BTN_EQU, _controls.BTN_INV, _controls.BTN_CHAR,
                       _controls.BTN_ABI, _controls.BTN_MSG, _controls.BTN_JOU,
                       _controls.BTN_MAP, _controls.BTN_OPT}) {
        icon->setSharpenBorderFillAlpha(true);
    }
    for (auto &icon : {_controls.LBL_QUEUE0, _controls.LBL_QUEUE1,
                       _controls.LBL_QUEUE2, _controls.LBL_QUEUE3}) {
        icon->setSharpenBorderFillAlpha(true);
    }

    _actionBar.addDescription(
        findControl<gui::Label>("LBL_ACTIONDESC"),
        findControl<gui::Label>("LBL_ACTIONDESCBG"));
    if (_game.isTSL()) {
        loadNoticeBox();
    }
    loadTooltips();
    loadTooltipMessage();

    // KotOR lays out and fills four action bars; TSL six, its fifth with the
    // behaviours and its sixth with the forms. The bars stop at the first one
    // missing a control, so each bar that is added keeps its place.
    const int actionSlots = _game.isTSL() ? 6 : 4;
    for (int i = 0; i < actionSlots; ++i) {
        auto button = findControl<gui::Button>(str(boost::format("BTN_ACTION%d") % i));
        auto icon = findControl<gui::Button>(str(boost::format("LBL_ACTION%d") % i));
        auto up = findControl<gui::Button>(str(boost::format("BTN_ACTIONUP%d") % i));
        auto down = findControl<gui::Button>(str(boost::format("BTN_ACTIONDOWN%d") % i));
        if (!button || !icon || !up || !down) {
            break;
        }
        _actionBar.addSlot(button, icon, up, down);
    }

    _controls.BTN_CLEARALL->setVisible(false);
    _controls.BTN_TARGET0->setVisible(false);
    _controls.BTN_TARGET1->setVisible(false);
    _controls.BTN_TARGET2->setVisible(false);
    _controls.BTN_TARGETDOWN0->setVisible(false);
    _controls.BTN_TARGETDOWN1->setVisible(false);
    _controls.BTN_TARGETDOWN2->setVisible(false);
    _controls.BTN_TARGETUP0->setVisible(false);
    _controls.BTN_TARGETUP1->setVisible(false);
    _controls.BTN_TARGETUP2->setVisible(false);
    // The layout leaves the icons on top of the minimap, where they would take
    // its clicks.
    _controls.LBL_TARGET0->setVisible(false);
    _controls.LBL_TARGET1->setVisible(false);
    _controls.LBL_TARGET2->setVisible(false);
    _controls.LBL_ARROW_MARGIN->setVisible(false);
    _controls.LBL_CASH->setVisible(false);
    _controls.LBL_CMBTEFCTINC1->setVisible(false);
    _controls.LBL_CMBTEFCTINC2->setVisible(false);
    _controls.LBL_CMBTEFCTINC3->setVisible(false);
    _controls.LBL_CMBTEFCTRED1->setVisible(false);
    _controls.LBL_CMBTEFCTRED2->setVisible(false);
    _controls.LBL_CMBTEFCTRED3->setVisible(false);
    // The layout's own text is a placeholder, and the interface can be loaded
    // in the middle of a fight.
    setCombatMessage(_game.party().idleCombatMessage());
    _controls.LBL_CMBTMODEMSG->setVisible(false);
    _controls.LBL_CMBTMSGBG->setVisible(false);
    _controls.LBL_COMBATBG3->setVisible(false);
    _controls.LBL_DARKSHIFT->setVisible(false);
    _controls.LBL_DEBILATATED1->setVisible(false);
    _controls.LBL_DEBILATATED2->setVisible(false);
    _controls.LBL_DEBILATATED3->setVisible(false);
    // Layouts name the disabled marks either way, or lack them.
    for (auto &disabled : {_controls.LBL_DISABLED1, _controls.LBL_DISABLED2, _controls.LBL_DISABLED3,
                           _controls.LBL_DISABLE1, _controls.LBL_DISABLE2, _controls.LBL_DISABLE3}) {
        if (disabled) {
            disabled->setVisible(false);
        }
    }
    _controls.LBL_JOURNAL->setVisible(false);
    _controls.LBL_HEALTHBG->setVisible(false);
    _controls.PB_HEALTH->setVisible(false);
    _controls.LBL_ITEMRCVD->setVisible(false);
    _controls.LBL_ITEMLOST->setVisible(false);
    _controls.LBL_LIGHTSHIFT->setVisible(false);
    // Every status mark and the level-up marks pulse their fill whenever they
    // show.
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        if (auto mark = statusFlashLabel(static_cast<StatusSummaryCategory>(i))) {
            mark->get().setBorderPulsing(false, true);
        }
    }
    for (const auto &mark : {_controls.LBL_LEVELUP1, _controls.LBL_LEVELUP2, _controls.LBL_LEVELUP3}) {
        mark->setBorderPulsing(false, true);
    }
    _controls.LBL_MAP->setVisible(false);
    _controls.LBL_MAPVIEW->setVisible(false);
    _controls.LBL_NAME->setVisible(false);
    _controls.LBL_NAMEBG->setVisible(false);
    _controls.LBL_PLOTXP->setVisible(false);
    _controls.LBL_STEALTHXP->setVisible(false);
    _controls.LBL_ARROW->setVisible(false);
    _controls.BTN_TARGET0->setVisible(false);

    // Every moulding the layout holds shows: KotOR's three, TSL's first and
    // third, the third the box behind its action bars.
    if (_game.isTSL()) {
        // The weapon swap queues through the leader's combat round.
        _controls.BTN_SWAPWEAPONS->setOnClick([this]() {
            // Its picture flips with every click, whichever weapons are in hand.
            _controls.BTN_SWAPWEAPONS->toggle();
            if (auto leader = _game.party().getLeader()) {
                leader->requestSwitchWeapons(false);
            }
        });
    } else {
        _controls.LBL_COMBATBG1->setVisible(false);
        _controls.LBL_COMBATBG2->setVisible(false);
    }

    _controls.BTN_EQU->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Equipment);
    });
    _controls.BTN_INV->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Inventory);
    });
    _controls.BTN_CHAR->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Character);
    });
    _controls.BTN_ABI->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Abilities);
    });
    _controls.BTN_MSG->setOnClick([this]() {
        if (_game.isTSL()) {
            _game.openInGameMenu(InGameMenuTab::Party);
        } else {
            _game.openInGameMenu(InGameMenuTab::Messages);
        }
    });
    _controls.BTN_JOU->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Journal);
    });
    _controls.BTN_MAP->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Map);
    });
    _controls.BTN_MINIMAP->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Map);
    });
    _controls.BTN_OPT->setOnClick([this]() {
        _game.openInGameMenu(InGameMenuTab::Options);
    });
    // The pause toggle stays as authored; its state follows play every frame.
    _controls.TB_PAUSE->setOnClick([this]() {
        _game.pressPauseButton();
    });
    _controls.TB_SOLO->setOnClick([this]() {
        _game.showSoloModeQuery(false);
    });
    _controls.TB_STEALTH->setOnClick([this]() {
        _game.requestStealth();
    });
    // Clear All leaves combat mode and clears the leader's actions, which one
    // that cannot be commanded keeps, its pending round entries and its targets.
    // The button shows only while the leader is in combat mode.
    // It also takes the rejection message off the action bar.
    _controls.BTN_CLEARALL->setOnClick([this]() { clearAllActions(); });
    // An entry clicked with the alternate actions key held clears all first,
    // with the click sound.
    auto clearAllWithClick = [this]() {
        _audioSource = _services.game.guiSounds.play(_services.game.guiSounds.getOnClick());
        clearAllActions();
    };
    _actionBar.setOnClearAll(clearAllWithClick);
    _select.setOnClearAll(clearAllWithClick);
    // The HUD's own controls take the pointer before the target menu's gaps.
    _select.setHudHoldsPointer([this](int x, int y) { return holdsPointer(x, y); });
    // Both clear-one buttons clear one action.
    _controls.BTN_CLEARONE->setOnClick([this]() { _game.clearOneAction(); });
    _controls.BTN_CLEARONE2->setOnClick([this]() { _game.clearOneAction(); });
    // While the action bar waits for the party member to use an item on, a
    // portrait picks its member, and pointing at one names it.
    for (int portrait = 0; portrait < static_cast<int>(_portraits.size()); ++portrait) {
        _portraits[portrait].button->setOnSelectionChanged([this, portrait](bool selected) {
            _actionBar.pointAtPartyItemTarget(portraitMemberIndex(portrait), selected);
        });
    }
    _controls.BTN_CHAR1->setOnClick([this]() {
        if (_actionBar.isChoosingPartyItemTarget()) {
            _actionBar.usePartyItemOn(0);
            return;
        }
        // The leader's portrait opens the character sheet when the leader can
        // level up, the equipment otherwise, as their menu buttons do.
        auto leader = _game.party().getLeader();
        if (!leader) {
            return;
        }
        _game.openInGameMenu(leader->isLevelUpPending() ? InGameMenuTab::Character : InGameMenuTab::Equipment);
    });
    // Otherwise a member who is down cannot take control.
    auto selectMember = [this](int portrait) {
        auto index = portraitMemberIndex(portrait);
        if (!index) {
            return;
        }
        if (_actionBar.isChoosingPartyItemTarget()) {
            _actionBar.usePartyItemOn(*index);
            return;
        }
        _game.party().changeToMember(*index, true);
    };
    _controls.BTN_CHAR2->setOnClick([selectMember]() { selectMember(1); });
    _controls.BTN_CHAR3->setOnClick([selectMember]() { selectMember(2); });

    // The target menu takes its name, health bar and bounds from the layout,
    // and its columns stand as the layout places them.
    _select.init({_controls.LBL_ARROW_MARGIN, _controls.LBL_NAME, _controls.LBL_NAMEBG, _controls.PB_HEALTH,
                  _controls.LBL_HEALTHBG, _controls.LBL_MENUBG, _controls.TB_PAUSE},
                 {SelectionOverlay::ColumnControls {_controls.BTN_TARGET0, _controls.BTN_TARGETUP0, _controls.BTN_TARGETDOWN0, _controls.LBL_TARGET0},
                  SelectionOverlay::ColumnControls {_controls.BTN_TARGET1, _controls.BTN_TARGETUP1, _controls.BTN_TARGETDOWN1, _controls.LBL_TARGET1},
                  SelectionOverlay::ColumnControls {_controls.BTN_TARGET2, _controls.BTN_TARGETUP2, _controls.BTN_TARGETDOWN2, _controls.LBL_TARGET2}});

    _barkBubble = std::make_unique<BarkBubble>(_game, _services);
    _barkBubble->init();

    _statusSummary = std::make_unique<StatusSummary>(_game, _services, _game.statusSummary());
    _statusSummary->init();
    _statusSummary->setOnStatusFlash([this](StatusSummaryCategory category) { flashStatus(category); });

    _areaTransition = std::make_unique<AreaTransition>(_game, _services);
    _areaTransition->init();

    // The menu buttons, the minimap, the combat queue's clear buttons, the
    // mode toggles and TSL's weapon swap and notice box never take the
    // keyboard as the pointer comes onto them; KotOR's layouts have no weapon
    // swap or notice box.
    followKeyboard(*_gui, {"BTN_EQU", "BTN_INV", "BTN_CHAR", "BTN_ABI", "BTN_MSG", "BTN_JOU", "BTN_MAP", "BTN_OPT",
                           "BTN_MINIMAP", "BTN_CLEARONE", "BTN_CLEARONE2", "BTN_CLEARALL",
                           "TB_PAUSE", "TB_SOLO", "TB_STEALTH", "BTN_SWAPWEAPONS", kNoticeBoxTag});
    // Nor do the action slots' buttons and the party portraits: no control of
    // the HUD takes the keyboard. The target menu draws its own.
    for (int i = 0; i < actionSlots; ++i) {
        for (const char *format : {"BTN_ACTION%d", "LBL_ACTION%d", "BTN_ACTIONUP%d", "BTN_ACTIONDOWN%d"}) {
            if (auto control = findControl<Control>(str(boost::format(format) % i))) {
                control->setTakesKeyboardOnHover(false);
            }
        }
    }
    for (const auto &portrait : _portraits) {
        portrait.button->setTakesKeyboardOnHover(false);
    }

    loadControllerControls();
    gatherPlainArt();
    loadPausePanel();
}

/** TSL's notice box on a controller's layout, above its solo mode's. */
static const gui::Control::Extent kControllerNoticeBoxExtent {48, 164, 244, 96};

/** How far the top of a controller's play interface moves down for the combat line, in layout pixels. */
static constexpr int kCombatLineRoom = 25;
/** How far below a controller's target box and status marks the bark bubble and the transition's banner stay, in layout pixels. */
static constexpr int kMessageGap = 6;

void HUD::loadControllerControls() {
    if (!_gui->controllerCanvas()) {
        return;
    }
    _strip = std::make_unique<ActionStrip>(_game, _services, _select, _actionBar, *_gui);
    _select.setMenuShown(false);
    auto &controls = _controllerControls;
    controls.LBL_INDICATE = _gui->findControl("LBL_INDICATE");
    if (controls.LBL_INDICATE) {
        controls.indicateColor = controls.LBL_INDICATE->border().color;
    }
    controls.LBL_ACTIONDESCBG = _gui->findControl("LBL_ACTIONDESCBG");
    controls.LBL_ACTIONDESCBG2 = _gui->findControl("LBL_ACTIONDESCBG2");
    _actionBar.setDescriptionBox(controls.LBL_ACTIONDESCBG2);
    controls.LBL_SOLOMODE = _gui->findControl("LBL_SOLOMODE");
    controls.LBL_BG2 = _gui->findControl("LBL_BG2");
    controls.LBL_B = _gui->findControl("LBL_B");
    for (size_t i = 0; i < controls.LBL_PICKNPC.size(); ++i) {
        controls.LBL_PICKNPC[i] = _gui->findControl("LBL_PICKNPC" + std::to_string(i + 1));
    }
    if (auto notice = _gui->findControl(kNoticeBoxTag)) {
        notice->setAuthoredExtent(kControllerNoticeBoxExtent);
    }
    // A HUD made before this one may have left controls away from their places.
    _gui->refreshLayout();
    for (std::shared_ptr<Control> control : std::initializer_list<std::shared_ptr<Control>> {
             controls.LBL_INDICATE, _controls.LBL_NAME, _controls.PB_HEALTH,
             _controls.LBL_MAPBORDER, _controls.LBL_MAPVIEW, _controls.BTN_MINIMAP,
             _controls.LBL_JOURNAL, _controls.LBL_CASH, _controls.LBL_PLOTXP, _controls.LBL_STEALTHXP,
             _controls.LBL_DARKSHIFT, _controls.LBL_LIGHTSHIFT, _controls.LBL_ITEMRCVD, _controls.LBL_ITEMLOST,
             _controls.BTN_EQU}) {
        if (control) {
            const int top = control->extent().top;
            controls.lowered.push_back({std::move(control), top, top});
        }
    }
}

static bool isAt(const Control &control, const Control::Extent &place) {
    const auto &extent = control.extent();
    return extent.left == place.left && extent.top == place.top && extent.width == place.width && extent.height == place.height;
}

// A control already there is left as it is, its text laid out.
static void placeAt(Control &control, const Control::Extent &place) {
    if (!isAt(control, place)) {
        control.setExtent(place);
    }
}

static void placeAcross(Control &control, float scale, int screenWidth) {
    const auto &authored = control.authoredExtent();
    const int left = static_cast<int>(std::lround(authored.left * scale));
    placeAt(control, {left,
                      static_cast<int>(std::lround(authored.top * scale)),
                      screenWidth - 2 * left,
                      static_cast<int>(std::lround(authored.height * scale))});
}

// The band reaches from side to side whatever the screen's shape. What the
// interface has at the top stands below it while it shows, and in its place in
// the layout otherwise.
void HUD::makeRoomForCombatLine() {
    const float scale = _gui->scale();
    const int screenWidth = _game.options().graphics.width;
    for (Control *control : {static_cast<Control *>(_controls.LBL_CMBTMSGBG.get()),
                             static_cast<Control *>(_controls.LBL_CMBTMODEMSG.get())}) {
        placeAcross(*control, scale, screenWidth);
    }
    placeAt(*_tooltipMessage, _controls.LBL_CMBTMODEMSG->extent());

    const int room = _controls.LBL_CMBTMSGBG->isVisible() ? static_cast<int>(std::lround(kCombatLineRoom * scale)) : 0;
    for (auto &lowered : _controllerControls.lowered) {
        auto extent = lowered.control->extent();
        // The layout was placed again since.
        if (extent.top != lowered.top) {
            lowered.laidOutTop = extent.top;
        }
        lowered.top = lowered.laidOutTop + room;
        if (extent.top != lowered.top) {
            extent.top = lowered.top;
            lowered.control->setExtent(std::move(extent));
        }
    }
}

// Below the target's box and the status marks, wherever those now stand.
std::optional<int> HUD::highestMessageTop() const {
    const auto &indicate = _controllerControls.LBL_INDICATE;
    if (!_strip || !indicate) {
        return std::nullopt;
    }
    const auto bottom = [](const Control &control) { return control.extent().top + control.extent().height; };
    return std::max(bottom(*indicate), bottom(*_controls.LBL_JOURNAL)) + static_cast<int>(std::lround(kMessageGap * _gui->scale()));
}

void HUD::updateControllerControls() {
    if (!_strip) {
        return;
    }
    const auto show = [](const std::shared_ptr<Control> &control, bool shown) {
        if (control) {
            control->setVisible(shown);
        }
    };
    auto &controls = _controllerControls;
    const auto &target = _select.target();
    show(controls.LBL_INDICATE, target != nullptr);
    _controls.LBL_NAME->setVisible(target != nullptr);
    _controls.PB_HEALTH->setVisible(target != nullptr);
    if (target) {
        showText(*_controls.LBL_NAME, _select.title());
        _controls.PB_HEALTH->setMaxValue(std::max(1, target->maxHitPoints()));
        _controls.PB_HEALTH->setCurValue(std::max(0, target->currentHitPoints()));
        showTargetArt(*target);
    }
    show(controls.LBL_ACTIONDESCBG2, controls.LBL_ACTIONDESCBG && controls.LBL_ACTIONDESCBG->isVisible());
    show(controls.LBL_SOLOMODE, _game.party().isSoloMode());
    // The solo mode's box stands on the description's, as high as that is.
    if (controls.LBL_SOLOMODE && controls.LBL_ACTIONDESCBG) {
        auto extent = controls.LBL_SOLOMODE->extent();
        const int top = controls.LBL_ACTIONDESCBG->extent().top - extent.height;
        if (extent.top != top) {
            extent.top = top;
            controls.LBL_SOLOMODE->setExtent(std::move(extent));
        }
    }
    // What tells that the character can be changed goes with the companions.
    show(controls.LBL_BG2, _game.party().getSize() > 1);
    const bool choosing = _actionBar.isChoosingPartyItemTarget();
    show(controls.LBL_B, choosing);
    const auto pointed = choosing ? _actionBar.pointedPartyMember() : std::nullopt;
    for (int i = 0; i < static_cast<int>(controls.LBL_PICKNPC.size()); ++i) {
        show(controls.LBL_PICKNPC[i], pointed && portraitMemberIndex(i) == pointed);
    }
    makeRoomForCombatLine();
}

/** How long the portraits take to change places, in seconds. */
static constexpr float kPortraitSlideDuration = 0.25f;

HUD::PortraitParts HUD::portraitParts(int portrait) const {
    const PortraitControls &p = _portraits[portrait];
    const auto &c = _controls;
    const std::array<Control *, 3> gains {c.LBL_CMBTEFCTINC1.get(), c.LBL_CMBTEFCTINC2.get(), c.LBL_CMBTEFCTINC3.get()};
    const std::array<Control *, 3> losses {c.LBL_CMBTEFCTRED1.get(), c.LBL_CMBTEFCTRED2.get(), c.LBL_CMBTEFCTRED3.get()};
    return {p.button, p.portrait, p.back, p.levelUp, p.levelUpBackground, p.debilitated, p.vitality, p.force, gains[portrait], losses[portrait]};
}

static Control::Extent between(const Control::Extent &from, const Control::Extent &to, float share) {
    const auto mix = [share](int a, int b) { return static_cast<int>(std::lround(glm::mix(static_cast<float>(a), static_cast<float>(b), share))); };
    return {mix(from.left, to.left), mix(from.top, to.top), mix(from.width, to.width), mix(from.height, to.height)};
}

// When another of the same party takes the lead, each portrait goes from the
// place its member had to the one it has now.
void HUD::slidePortraits(float dt) {
    if (!_strip) {
        return;
    }
    std::array<uint32_t, 3> members;
    members.fill(script::kObjectInvalid);
    for (int i = 0; i < static_cast<int>(members.size()); ++i) {
        if (const auto index = portraitMemberIndex(i)) {
            members[i] = _game.party().getMember(*index)->id();
        }
    }
    // The layout was placed again, and has every portrait in its own place.
    if (_portraitSlide && !isAt(*_portraits[0].back, _portraitSlide->shown)) {
        _portraitSlide.reset();
    }
    if (members != _portraitMembers) {
        if (_portraitSlide) {
            showPortraitSlide(1.0f);
            _portraitSlide.reset();
        }
        if (members[0] != _portraitMembers[0] && std::is_permutation(members.begin(), members.end(), _portraitMembers.begin())) {
            PortraitSlide slide;
            for (int i = 0; i < static_cast<int>(members.size()); ++i) {
                slide.from[i] = static_cast<int>(std::find(_portraitMembers.begin(), _portraitMembers.end(), members[i]) - _portraitMembers.begin());
                const auto parts = portraitParts(i);
                for (size_t j = 0; j < parts.size(); ++j) {
                    if (parts[j]) {
                        slide.places[i][j] = parts[j]->extent();
                    }
                }
            }
            _portraitSlide = std::move(slide);
        }
        _portraitMembers = members;
    }
    if (!_portraitSlide) {
        return;
    }
    _portraitSlide->time += dt;
    const float share = std::min(_portraitSlide->time / kPortraitSlideDuration, 1.0f);
    showPortraitSlide(glm::smoothstep(0.0f, 1.0f, share));
    if (share >= 1.0f) {
        _portraitSlide.reset();
    }
}

void HUD::showPortraitSlide(float share) {
    auto &slide = *_portraitSlide;
    for (int i = 0; i < static_cast<int>(slide.places.size()); ++i) {
        const auto parts = portraitParts(i);
        for (size_t j = 0; j < parts.size(); ++j) {
            if (parts[j]) {
                parts[j]->setExtent(between(slide.places[slide.from[i]][j], slide.places[i][j], share));
            }
        }
    }
    slide.shown = _portraits[0].back->extent();
}

// KotOR has pictures for a friend, an enemy and a poisoned target. TSL's box is
// one picture, coloured.
void HUD::showTargetArt(const Object &target) {
    auto &controls = _controllerControls;
    const bool hostile = _select.isTargetHostile();
    if (_game.isTSL()) {
        if (controls.LBL_INDICATE) {
            controls.LBL_INDICATE->setBorderColor(hostile ? kColorRed : controls.indicateColor);
        }
        return;
    }
    const auto *creature = dyn_cast<Creature>(&target);
    const std::string bar = creature && creature->isPoisoned() ? kPoisonBarArt : (hostile ? kEnemyBarArt : kFriendBarArt);
    if (controls.targetBarArt != bar) {
        controls.targetBarArt = bar;
        _controls.PB_HEALTH->setProgressFill(bar);
    }
    const std::string box = hostile ? kEnemyBoxArt : kFriendBoxArt;
    if (controls.LBL_INDICATE && controls.targetBoxArt != box) {
        controls.targetBoxArt = box;
        controls.LBL_INDICATE->setBorderFill(box);
    }
}

void HUD::gatherPlainArt() {
    // Art that a layout leaves without a picture draws nothing, and so takes
    // no pointer.
    for (const char *tag : kPlainArt) {
        auto art = findControl<Control>(tag);
        if (art && art->hasBorder() && (art->border().hasCorner() || art->border().hasEdge() || art->border().hasFill())) {
            _plainArt.push_back(std::move(art));
        }
    }
}

void HUD::loadNoticeBox() {
    auto notice = std::static_pointer_cast<gui::Button>(std::shared_ptr<Control>(_gui->newControl(ControlType::Button, kNoticeBoxTag)));
    notice->setAuthoredExtent(kNoticeBoxExtent);
    gui::Control::Border border;
    // The box's pieces are named, so missing art still draws.
    border.corner = _services.resource.textures.get(kNoticeBoxCorner, TextureUsage::GUI);
    border.cornerMissing = !border.corner;
    border.edge = _services.resource.textures.get(kNoticeBoxEdge, TextureUsage::GUI);
    border.edgeMissing = !border.edge;
    border.fill = _services.resource.textures.get(kNoticeBoxFill, TextureUsage::GUI);
    border.fillMissing = !border.fill;
    border.color = kTSLColorNewGreen;
    border.dimension = kNoticeBoxBorderDimension;
    border.innerOffset = kNoticeBoxInnerOffset;
    border.innerOffsetY = kNoticeBoxInnerOffsetY;
    notice->setBorder(border);
    notice->setHilight(border);
    notice->setTextFont(kNoticeBoxFont);
    notice->setTextAlignment(Control::TextAlign::LeftTop);
    notice->setTextColor(kTSLColorNewHighlight);
    _actionBar.addNotice(notice);
    _gui->addControlToFront(notice, IGUI::ControlCoordinates::Authored);
}

std::optional<int> HUD::portraitMemberIndex(int portrait) const {
    const Party &party = _game.party();
    int index = portrait;
    if (party.getSize() == 2 && portrait > 0) {
        if (portrait == 1) {
            return std::nullopt;
        }
        index = 1;
    }
    if (!party.getMember(index)) {
        return std::nullopt;
    }
    return index;
}

void HUD::loadPausePanel() {
    _pauseGUI = _services.gui.guis.get(guiResRef("pause"), [this](IGUI &gui) {
        GameGUI::preload(gui);
        // Laid out on the HUD's canvas, so the panel keeps its size against
        // the HUD.
        gui.setResolution(kHUDCanvasWidth, kHUDCanvasHeight);
        gui.setScaling(GUI::ScalingMode::PositionRelativeToCenter);
    });
    if (!_pauseGUI) {
        throw ResourceNotFoundException("GUI not found: " + guiResRef("pause"));
    }
    _pauseGUI->setEventListener(*this);
    // The indicator never takes the keyboard.
    followKeyboard(*_pauseGUI, {"BTN_UNPAUSE"});
    auto find = [this](const std::string &tag) { return _pauseGUI->findControl(tag); };
    _pauseControls.BTN_UNPAUSE = std::static_pointer_cast<Button>(find("BTN_UNPAUSE"));
    _pauseControls.LBL_PAUSEREASON = std::static_pointer_cast<Label>(find("LBL_PAUSEREASON"));
    _pauseControls.LBL_PRESS = std::static_pointer_cast<Label>(find("LBL_PRESS"));
    _pausePrompt = _pauseControls.LBL_PRESS->text().text;
    // The reason and the prompt pulse.
    _pauseControls.LBL_PAUSEREASON->setTextPulsing(true);
    _pauseControls.LBL_PRESS->setTextPulsing(true);
    // A click anywhere on the indicator resumes play.
    _pauseControls.BTN_UNPAUSE->setOnClick([this]() {
        _game.togglePlayerPause();
    });
    _pauseLayoutReason.reset();
}

void HUD::hoverOnOpening(glm::ivec2 pointer) {
    _pauseLayoutReason.reset();
    GameGUI::hoverOnOpening(pointer);
}

bool HUD::isPausePanelShown() const {
    return _game.isPaused() && pauseReasonText(_game.pauseReason()).has_value();
}

void HUD::updatePausePanel(float dt) {
    if (!isPausePanelShown()) {
        if (_pauseLayoutReason) {
            _pauseGUI->clearSelection();
            _pauseLayoutReason.reset();
        }
        return;
    }
    const PauseReason reason = _game.pauseReason();
    if (_pauseLayoutReason != reason || _pauseLayoutPlace != pausePlace() || _pauseLayoutMenuTop != _controls.BTN_EQU->extent().top) {
        layoutPausePanel(reason);
    }
    _pauseGUI->update(dt);
}

int HUD::pausePlace() const {
    switch (_game.currentScreen()) {
    case Game::Screen::SwoopRace:
        return 1;
    case Game::Screen::Turret:
        return 2;
    default:
        return 0;
    }
}

void HUD::renderMinigamePause() {
    if (isPausePanelShown() && _pauseLayoutReason) {
        _pauseGUI->render();
    }
}

void HUD::layoutPausePanel(PauseReason reason) {
    _pauseLayoutReason = reason;
    _pauseLayoutPlace = pausePlace();
    _pauseLayoutMenuTop = _controls.BTN_EQU->extent().top;
    const bool swoop = _pauseLayoutPlace == 1;
    const bool minigame = _pauseLayoutPlace != 0;
    const auto text = *pauseReasonText(reason);
    const bool tsl = _game.isTSL();
    auto &root = _pauseGUI->rootControl();
    auto &reasonLabel = *_pauseControls.LBL_PAUSEREASON;
    auto &pressLabel = *_pauseControls.LBL_PRESS;
    auto &unpause = *_pauseControls.BTN_UNPAUSE;

    const float scale = _pauseGUI->scale();
    auto scaled = [scale](const Control::Extent &authored) {
        return Control::Extent {
            static_cast<int>(std::lround(authored.left * scale)),
            static_cast<int>(std::lround(authored.top * scale)),
            static_cast<int>(std::lround(authored.width * scale)),
            static_cast<int>(std::lround(authored.height * scale))};
    };
    auto textHeight = [](const Label &label) {
        return label.textBlockHeight(static_cast<int>(label.textLines().size()));
    };
    for (Control *control : {static_cast<Control *>(&root), static_cast<Control *>(&reasonLabel),
                             static_cast<Control *>(&pressLabel), static_cast<Control *>(&unpause)}) {
        control->setPresentationScale(scale);
    }

    // Panel-relative layout.
    Control::Extent reasonExtent = scaled(reasonLabel.authoredExtent());
    reasonLabel.setExtent(reasonExtent);
    // TSL resolves the reason's tokens a second time.
    std::string reasonText = _game.getInterfaceText(tsl ? text.k2StrRef : text.k1StrRef);
    if (tsl) {
        reasonText = _game.substituteCustomTokens(std::move(reasonText));
    }
    reasonLabel.setTextMessage(reasonText);
    reasonExtent.height = textHeight(reasonLabel);
    Control::Extent last = reasonExtent;
    Control::Extent pressExtent = scaled(pressLabel.authoredExtent());
    pressLabel.setVisible(text.press);
    if (text.press) {
        pressLabel.setExtent(pressExtent);
        // The prompt names a key, which may have changed since the last pause.
        // KotOR's is the layout's own.
        if (tsl) {
            const int press = !minigame ? kK2PausePressStrRef : (swoop ? kK2SwoopPausePressStrRef : kK2MinigamePausePressStrRef);
            pressLabel.setTextMessage(_game.getInterfaceText(press));
        } else {
            pressLabel.setTextMessage(_game.substituteCustomTokens(_pausePrompt));
        }
        pressExtent.top = reasonExtent.top + reasonExtent.height + static_cast<int>(std::lround(kPausePromptGap * scale));
        pressExtent.height = textHeight(pressLabel);
        last = pressExtent;
    }
    Control::Extent panelExtent = scaled(root.authoredExtent());
    panelExtent.height = last.top + last.height + static_cast<int>(std::lround(kPausePanelBottomPadding * scale));
    Control::Extent unpauseExtent {reasonExtent.left, reasonExtent.top, reasonExtent.width, panelExtent.height};

    // Top-right, just under the menu bar unless the in-game GUI is hidden; in
    // a minigame, centred.
    const int screenWidth = _game.options().graphics.width;
    panelExtent.top = 0;
    if (!_game.feedbackOptions().hideInGameGui) {
        const auto &menuButton = _controls.BTN_EQU->extent();
        panelExtent.top = menuButton.top + menuButton.height - 1;
    }
    if (minigame) {
        panelExtent.left = (screenWidth - panelExtent.width) / 2;
        panelExtent.top = (_game.options().graphics.height - panelExtent.height) / 2;
    } else {
        const int top = tsl ? kK2PausePanelTop : kK1PausePanelMargin;
        const int right = tsl ? kK2PausePanelRight : kK1PausePanelMargin;
        panelExtent.top += static_cast<int>(std::lround(top * scale));
        panelExtent.left = screenWidth - panelExtent.width - static_cast<int>(std::lround(right * scale));
    }

    auto place = [&panelExtent](Control::Extent extent) {
        extent.left += panelExtent.left;
        extent.top += panelExtent.top;
        return extent;
    };
    root.setExtent(panelExtent);
    reasonLabel.setExtent(place(reasonExtent));
    if (text.press) {
        pressLabel.setExtent(place(pressExtent));
    }
    unpause.setExtent(place(unpauseExtent));
}

std::optional<std::reference_wrapper<gui::Label>> HUD::statusFlashLabel(StatusSummaryCategory category) const {
    // A category flashes the indicator the HUD's layout has for it, if any.
    auto present = [](const std::shared_ptr<gui::Label> &label) -> std::optional<std::reference_wrapper<gui::Label>> {
        if (!label) {
            return std::nullopt;
        }
        return *label;
    };
    switch (category) {
    case StatusSummaryCategory::Journal:
        return present(_controls.LBL_JOURNAL);
    case StatusSummaryCategory::Credits:
        return present(_controls.LBL_CASH);
    case StatusSummaryCategory::PlotXP:
        return present(_controls.LBL_PLOTXP);
    case StatusSummaryCategory::StealthXP:
        return present(_controls.LBL_STEALTHXP);
    case StatusSummaryCategory::DarkSideShift:
        return present(_controls.LBL_DARKSHIFT);
    case StatusSummaryCategory::LightSideShift:
        return present(_controls.LBL_LIGHTSHIFT);
    case StatusSummaryCategory::ItemsReceived:
        return present(_controls.LBL_ITEMRCVD);
    case StatusSummaryCategory::ItemsLost:
        return present(_controls.LBL_ITEMLOST);
    default:
        return std::nullopt;
    }
}

void HUD::presentAlignmentShift(const StatusSummaryBatch &batch) {
    if (!_game.isTSL()) {
        return;
    }
    const int dark = batch.entry(StatusSummaryCategory::DarkSideShift).amount;
    const int light = batch.entry(StatusSummaryCategory::LightSideShift).amount;
    if (dark == light) {
        return;
    }
    _services.game.guiSounds.play(_services.game.guiSounds.getAlignmentShift(light > dark));
    auto leader = _game.party().getLeader();
    if (!leader || !leader->isPlayerCreated()) {
        return;
    }
    auto visual = std::make_shared<VisualEffect>(light > dark ? kLightSideVisual : kDarkSideVisual, false, _services);
    auto instance = visual->saveFacingInstance();
    instance.effect = visual;
    instance.creatorId = leader->id();
    _game.bindEffectCreator(instance);
    instance.setDuration(DurationType::Instant, 0.0f);
    leader->applyEffect(std::move(instance));
}

void HUD::playSummarySounds(const StatusSummaryBatch &batch) {
    auto &sounds = _services.game.guiSounds;
    if (batch.levelUpSound) {
        sounds.play(sounds.getOnLevelUpNotify());
    }
    if (batch.questNewSound) {
        sounds.play(sounds.getQuestNewNotify());
    }
    if (batch.questCompleteSound) {
        sounds.play(sounds.getQuestCompleteNotify());
    }
}

void HUD::flashStatus(StatusSummaryCategory category) {
    auto shared = [](StatusSummaryCategory flashed) -> std::optional<StatusSummaryCategory> {
        switch (flashed) {
        case StatusSummaryCategory::PlotXP:
            return StatusSummaryCategory::StealthXP;
        case StatusSummaryCategory::StealthXP:
            return StatusSummaryCategory::PlotXP;
        case StatusSummaryCategory::DarkSideShift:
            return StatusSummaryCategory::LightSideShift;
        case StatusSummaryCategory::LightSideShift:
            return StatusSummaryCategory::DarkSideShift;
        default:
            return std::nullopt;
        }
    };
    if (auto other = shared(category)) {
        _statusFlashes[static_cast<size_t>(*other)].reset();
        if (auto label = statusFlashLabel(*other)) {
            label->get().setVisible(false);
        }
    }
    // The net shift and the influence and Force rows have no indicator to flash.
    auto label = statusFlashLabel(category);
    if (!label) {
        return;
    }
    _statusFlashes[static_cast<size_t>(category)].activate();
    label->get().setVisible(true);
}

void HUD::restartStatusSummaryWait() {
    _statusSummaryWait = 0.0f;
    _statusSummaryLongFrame = false;
}

bool HUD::isStatusSummaryShown() const {
    return _statusSummary && _statusSummary->isVisible();
}

void HUD::resetStatusSummaryPresentation() {
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        _statusFlashes[i].reset();
        if (auto label = statusFlashLabel(static_cast<StatusSummaryCategory>(i))) {
            label->get().setVisible(false);
        }
    }
    if (_statusSummary) {
        _statusSummary->reset();
    }
}

void HUD::onClick(const std::string &control) {
    // The pause, solo and stealth toggles and TSL's weapon swap click like
    // checkboxes.
    if (control == "TB_PAUSE" || control == "TB_SOLO" || control == "TB_STEALTH" || control == "BTN_SWAPWEAPONS") {
        playCheckBoxSound();
        return;
    }
    // An action slot sounds its own acceptance or rejection, with no click before it.
    if (!_actionBar.ownsActionControl(control)) {
        GameGUI::onClick(control);
    }
}

bool HUD::handle(const input::Event &event) {
    if (_statusSummary && _statusSummary->isVisible()) {
        return _statusSummary->handle(event);
    }
    // In play the keys go to the game, not to the interface's controls.
    if (event.type == input::EventType::KeyDown) {
        return false;
    }
    // While the mouse turns the camera the pointer is hidden and on nothing:
    // the HUD leaves what it was on, and the presses and turns of the wheel go
    // to the camera and the leader, as the moves do.
    if (_game.isMouseLooking() &&
        (event.type == input::EventType::MouseButtonDown || event.type == input::EventType::MouseWheel)) {
        clearSelection();
        return false;
    }
    // The pause indicator is not modal: it takes only what lands on it. It is
    // laid out by the first update after play pauses.
    if (isPausePanelShown() && _pauseLayoutReason) {
        if (_pauseGUI->handle(event)) {
            return true;
        }
        if (event.type == input::EventType::MouseButtonDown &&
            _pauseControls.BTN_UNPAUSE->extent().contains(event.button.x, event.button.y)) {
            return true;
        }
    }
    // The HUD's controls come before the world, and the target menu's
    // controls, drawn over them, before both (holdsPointer).
    switch (event.type) {
    case input::EventType::MouseMotion: {
        // The pointer on an action slot's frame is on that slot, unless a
        // target menu control, drawn over it, takes it.
        std::optional<size_t> slot;
        if (!_select.controlAt(event.motion.x, event.motion.y)) {
            slot = _actionBar.slotAt(event.motion.x, event.motion.y);
        }
        _actionBar.setPointedSlot(slot);
        if (holdsPointer(event.motion.x, event.motion.y)) {
            _select.clearHover();
            return _gui->handle(event);
        }
        // Off the HUD's controls, or on a target menu control over them, the
        // HUD leaves the control it hovered, then the target menu takes the
        // move.
        bool taken {false};
        if (_select.controlAt(event.motion.x, event.motion.y)) {
            _gui->clearSelection();
        } else {
            taken = _gui->handle(event);
        }
        return _select.handle(event) || taken;
    }
    case input::EventType::MouseButtonDown:
        // The mouse takes over from a controller.
        dropActionMenuChoice();
        if (holdsPointer(event.button.x, event.button.y)) {
            // A left press off the HUD's buttons, on an action slot's frame
            // or on plain art, is taken and does nothing.
            return _gui->handle(event) || event.button.button == input::MouseButton::Left;
        }
        // A press on a target menu control goes to the menu alone; one on
        // the target's name or health bar is left to the world, as a press
        // on the target.
        if (_select.controlAt(event.button.x, event.button.y)) {
            return _select.handle(event);
        }
        break;
    default:
        break;
    }
    if (_select.handle(event)) {
        return true;
    }
    if (_gui->handle(event)) {
        return true;
    }
    // The GUI leaves the wheel on an action slot's frame around its icon and
    // arrows to the action bar.
    return event.type == input::EventType::MouseWheel && _actionBar.handleFrameWheel(event.wheel);
}

bool HUD::holdsPointer(int x, int y) const {
    if (_game.isMouseLooking()) {
        return false;
    }
    if (isPausePanelShown() && _pauseLayoutReason && _pauseGUI && _pauseGUI->hasSelectableControlAt(x, y)) {
        return true;
    }
    // The target menu's controls are drawn over the HUD's and take the
    // pointer before them; the gaps between its columns do not.
    if (_select.controlAt(x, y)) {
        return false;
    }
    if ((_gui && _gui->hasSelectableControlAt(x, y)) || _actionBar.slotAt(x, y)) {
        return true;
    }
    // Plain art leaves the gaps between the menu's columns to the menu, so
    // the pointer crossing it stays on it.
    return _select.partAt(x, y) == TargetMenuPart::None && isPlainArtAt(x, y);
}

bool HUD::isPlainArtAt(int x, int y) const {
    return std::any_of(_plainArt.begin(), _plainArt.end(), [x, y](const auto &art) {
        return art->isVisible() && art->extent().contains(x, y);
    });
}

void HUD::clearSelection() {
    GameGUI::clearSelection();
    if (_pauseGUI) {
        _pauseGUI->clearSelection();
    }
    _actionBar.losePointer();
    _select.clearHover();
}

TargetMenuPart HUD::targetMenuPartAt(int x, int y) const {
    if (_game.isMouseLooking() || holdsPointer(x, y)) {
        return TargetMenuPart::None;
    }
    return _select.partAt(x, y);
}

// A pending summary waits a quarter second after play is ready, and the wait
// starts again whenever play is not ready, so a summary never comes between
// two conversations, under a fade or while play does not have the keys. The
// wait holds while the world is paused. A frame of a quarter second or more
// does not count, so a hitch such as a load's leaves the wait as it was; a
// run of them counts a quarter second each after the first, so the summary
// still comes when every frame is that slow.
bool HUD::statusSummaryDue(float dt) {
    static constexpr float kStatusSummaryWait = 0.25f;
    const bool longFrame = dt >= kStatusSummaryWait;
    const bool slowFrames = longFrame && _statusSummaryLongFrame;
    _statusSummaryLongFrame = longFrame;
    const auto &pending = _game.statusSummary().pending();
    const bool waiting = !pending.empty() || pending.levelUpSound || pending.questNewSound || pending.questCompleteSound;
    const bool summaryShown = _statusSummary && _statusSummary->isVisible();
    if (!waiting || summaryShown || !_game.statusSummaryMayCome() || _game.inputClass() != InputClass::Play) {
        _statusSummaryWait = 0.0f;
        return false;
    }
    if (_statusSummaryWait == 0.0f) {
        _statusSummaryWait = kStatusSummaryWait;
        return false;
    }
    if (_game.holdsWorld()) {
        return false;
    }
    if (!longFrame) {
        _statusSummaryWait -= dt;
    } else if (slowFrames) {
        _statusSummaryWait -= kStatusSummaryWait;
    }
    if (_statusSummaryWait > 0.0f) {
        return false;
    }
    _statusSummaryWait = 0.0f;
    return true;
}

void HUD::updateStatusSummary(float dt) {
    auto &summary = _game.statusSummary();
    if (!statusSummaryDue(dt)) {
        // What is pending waits for play to settle.
    } else if (_statusSummary && !_game.feedbackOptions().statusSummary) {
        // With the summary option off, the pending rows only flash their
        // indicators, the pending sounds play, and the batch is dropped.
        // Credits that came back to where they were do not flash.
        const auto &pending = summary.pending();
        for (auto category : pending.activeCategories()) {
            const bool creditsUnchanged =
                category == StatusSummaryCategory::Credits && pending.entry(category).amount == 0;
            if (pending.flashes(category) && !creditsUnchanged) {
                flashStatus(category);
            }
        }
        playSummarySounds(pending);
        presentAlignmentShift(pending);
        summary.discardPending();
        _game.finishStatusSummaryCycle();
    } else if (_statusSummary && _statusSummary->presentPending()) {
        // The summary takes all input, releases included; steering stops. The
        // menus have the keys while it shows, over play's HUD.
        _game.stopMovement();
        _game.pauseForStatusSummary();
        _game.setInputClass(InputClass::Menu, false);
        playSummarySounds(*summary.displayed());
        presentAlignmentShift(*summary.displayed());
    } else if (const auto sounds = summary.takeSoundBatch()) {
        playSummarySounds(*sounds);
        _game.finishStatusSummaryCycle();
    }
}

void HUD::update(float dt) {
    // The pointer is on nothing here while the mouse turns the camera or a
    // controller is in use, or while a box or a conversation's control over the
    // HUD has it.
    if (_game.isMouseLooking() || _game.isPointerIdle() || _game.hasModalPanel() || isStatusSummaryShown() || _game.isPointerOnConversation()) {
        clearSelection();
    }
    _gui->update(dt);
    // The toggle shows any pause, not only the player's.
    _controls.TB_PAUSE->setOn(_game.isPaused());
    // Solo mode shows with companions; stealth when the leader can use it.
    _controls.TB_SOLO->setVisible(_game.party().companionCount() > 0);
    _controls.TB_SOLO->setOn(_game.party().isSoloMode());
    auto stealthLeader = _game.party().getLeader();
    _controls.TB_STEALTH->setVisible(stealthLeader && stealthLeader->isStealthCapable());
    _controls.TB_STEALTH->setOn(stealthLeader && stealthLeader->isStealthed());
    updatePausePanel(dt);

    // Module/script work is updated before the HUD. Snapshotting here gives
    // all status events in that batch one deterministic coalescing boundary,
    // without a synchronous popup from the mutation; what comes in during the
    // wait joins the batch. A pending level-up chime plays when its batch is
    // presented, or after the wait when the batch has nothing to show.
    updateStatusSummary(dt);

    auto &summary = _game.statusSummary();
    Party &party = _game.party();
    for (int i = 0; i < static_cast<int>(_portraits.size()); ++i) {
        const PortraitControls &portrait = _portraits[i];
        auto memberIndex = portraitMemberIndex(i);
        std::shared_ptr<Creature> member(memberIndex ? party.getMember(*memberIndex) : nullptr);
        if (member) {
            portrait.button->setVisible(true);
            portrait.portrait->setVisible(true);
            portrait.portrait->setBorderFill(member->portraitResRefForGoodEvil());
            // A tooltip shown keeps up with the member.
            updatePortraitTooltip(i, *member);
            portrait.back->setVisible(true);
            const PortraitState state = portraitState(*member);
            const bool levelUp = state == PortraitState::LevelUp;
            const bool debilitated = state == PortraitState::Debilitated;
            // A member standing able to level up raises the level-up chime
            // once, until it levels up again.
            if (levelUp && member->isLevelUpChimeArmed()) {
                summary.submitLevelUpSound();
                member->setLevelUpChimeArmed(false);
            }
            portrait.levelUp->setVisible(levelUp);
            if (portrait.levelUpBackground) {
                portrait.levelUpBackground->setVisible(levelUp);
            }
            portrait.debilitated->setVisible(debilitated);
            // A helpless leader says so on the combat line until it can act
            // again, whatever its companions can do.
            if (*memberIndex == 0) {
                const bool helpless = member->isDebilitated();
                if (helpless && state != PortraitState::Down) {
                    setCombatMessage(kLeaderDebilitatedCombatMessage);
                } else if (!helpless && _combatMessageStrref == kLeaderDebilitatedCombatMessage) {
                    setCombatMessage(party.idleCombatMessage());
                }
            }
            portrait.vitality->setVisible(true);
            portrait.vitality->setMaxValue(member->maxHitPoints());
            portrait.vitality->setCurValue(member->currentHitPoints());
            const bool poisoned {member->isPoisoned()};
            if (_portraitPoisoned[i] != poisoned) {
                _portraitPoisoned[i] = poisoned;
                if (_strip && !_game.isTSL()) {
                    portrait.vitality->setProgressFill(poisoned ? kPoisonedVitalityArt : kVitalityArt);
                } else {
                    showVitalityPoisoned(*portrait.vitality, poisoned);
                }
            }

            portrait.force->setVisible(true);
            showForcePoints(*portrait.force, member->currentForce(), member->maxForcePoints());
        } else {
            // A portrait without a member is gone, its button and tooltip
            // with it.
            portrait.button->setVisible(false);
            portrait.button->setTooltip(std::string());
            _portraitTooltipSources[i] = {};
            portrait.portrait->setVisible(false);
            portrait.back->setVisible(false);
            portrait.levelUp->setVisible(false);
            if (portrait.levelUpBackground) {
                portrait.levelUpBackground->setVisible(false);
            }
            portrait.debilitated->setVisible(false);
            portrait.vitality->setVisible(false);
            portrait.force->setVisible(false);
        }
    }

    slidePortraits(dt);

    // With no one under control there is no combat mode to show.
    if (auto leader = party.getLeader(); leader && leader->partyCombatMode()) {
        toggleCombat(true);
        refreshActionQueueItems();
    } else {
        toggleCombat(false);
        // A timed line does not outlast the fight it came in.
        endTimedCombatMessage();
    }

    // The combat line, the status flashes and a bark go by the world's clock,
    // and so wait while play is paused.
    const float worldStep = _game.worldClockStep();
    updateCombatMessage(worldStep);
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        const auto category = static_cast<StatusSummaryCategory>(i);
        auto label = statusFlashLabel(category);
        if (!label) {
            continue;
        }
        // An indicator other than the journal's sounds the new quest notice
        // as its flash gets under way; it plays with the next summary.
        if (_statusFlashes[i].update(worldStep) && category != StatusSummaryCategory::Journal) {
            summary.submitQuestSound(false);
        }
        label->get().setVisible(_statusFlashes[i].visible());
    }

    _select.update(dt);
    _actionBar.update(dt);
    // The strip is filled from the menus as they now stand, so that the entry
    // taken is the one shown; the bar describes the chosen one from the next
    // frame on.
    if (_strip) {
        _strip->update();
    }
    updateControllerControls();
    // The minimap's frame and button show with the minimap, and the bark
    // bubble takes its width from whether it shows this frame.
    const bool minimap {minimapShown()};
    _controls.LBL_MAPBORDER->setVisible(minimap);
    _controls.BTN_MINIMAP->setVisible(minimap);
    _barkBubble->setMinimapVisible(minimap);
    _barkBubble->setHighestTop(highestMessageTop());
    _barkBubble->update(worldStep);
    // The banner goes under the bubble as it stands this frame.
    updateTransitionPresentation();
    if (_statusSummary && _statusSummary->isVisible()) {
        _statusSummary->update(dt);
    }
    // The menu bar shows unless the feedback options hide the in-game GUI.
    const bool menuBar = !_game.feedbackOptions().hideInGameGui;
    for (const auto &control : std::initializer_list<std::shared_ptr<Control>> {
             _controls.BTN_EQU, _controls.BTN_INV, _controls.BTN_CHAR, _controls.BTN_ABI, _controls.BTN_MSG,
             _controls.BTN_JOU, _controls.BTN_MAP, _controls.BTN_OPT, _controls.LBL_MENUBG}) {
        control->setVisible(menuBar);
    }
    // TSL's inventory and journal buttons pulse their fill while there is
    // something new.
    if (_game.isTSL()) {
        _controls.BTN_INV->setBorderPulsing(false, _game.party().hasNewItems());
        _controls.BTN_JOU->setBorderPulsing(false, _game.journal().hasNewEntries());
    }

    if (_capturePresentation) {
        _controls.LBL_CHAR1->setVisible(true);
        _controls.LBL_BACK1->setVisible(true);
        _controls.PB_VIT1->setVisible(true);
        _controls.PB_VIT1->setMaxValue(100);
        _controls.PB_VIT1->setCurValue(65);
        _controls.PB_FORCE1->setVisible(true);
        _controls.PB_FORCE1->setMaxValue(100);
        _controls.PB_FORCE1->setCurValue(45);
        if (_captureCombatPresentation) {
            toggleCombat(true);
            for (auto &queue : {_controls.LBL_QUEUE0, _controls.LBL_QUEUE1,
                                _controls.LBL_QUEUE2, _controls.LBL_QUEUE3}) {
                queue->setBorderFill(g_attackIcon);
            }
        }
    }
}

void HUD::showCapturePresentation(bool combat) {
    _capturePresentation = true;
    _captureCombatPresentation = combat;
    _gui->rootControl().setVisible(true);
}

void HUD::showTransitionCapturePresentation(const std::string &destination) {
    if (!_areaTransition) {
        throw std::runtime_error("Area-transition GUI is unavailable");
    }
    _captureTransitionPresentation = true;
    _areaTransition->show(destination, _game.party().isReadyToTravel());
}

void HUD::clearCapturePresentation() {
    _capturePresentation = false;
    _captureCombatPresentation = false;
    _captureTransitionPresentation = false;
    if (_barkBubble) {
        _barkBubble->setBarkText("", 0.0f);
    }
    if (_areaTransition) {
        _areaTransition->hide();
    }
}

void HUD::updateTransitionPresentation() {
    if (!_areaTransition) {
        return;
    }
    if (_captureTransitionPresentation) {
        return;
    }
    auto candidate = currentTransitionCandidate();
    if (candidate) {
        _areaTransition->show(candidate->destination, _game.party().isReadyToTravel());
    } else {
        _areaTransition->hide();
    }
    // While a bark shows, the banner stands under its bubble.
    const auto barkBottom = _barkBubble->shownBottom();
    _areaTransition->setTop(barkBottom ? barkBottom : highestMessageTop());
}

std::optional<TransitionPortal> HUD::currentTransitionCandidate() const {
    auto module = _game.module();
    if (!module || !module->area()) {
        return std::nullopt;
    }
    auto leader = _game.party().getLeader();
    if (!leader) {
        return std::nullopt;
    }
    auto camera = _game.getActiveCamera();
    if (!camera) {
        return std::nullopt;
    }
    auto cameraSceneNode = camera->cameraSceneNode();
    if (!cameraSceneNode || !cameraSceneNode->camera()) {
        return std::nullopt;
    }
    auto &graphicsCamera = *cameraSceneNode->camera();

    // The sight runs from the leader along the camera's view across the
    // ground.
    const glm::mat4 &view = graphicsCamera.view();
    const glm::vec2 forward(-view[0][2], -view[1][2]);
    if (glm::dot(forward, forward) == 0.0f) {
        return std::nullopt;
    }
    TransitionSight sight;
    sight.leaderPosition = leader->position();
    sight.direction = glm::normalize(forward);

    // The point found must be in the leader's sight from its head, past
    // nothing in the scene and no closed door, see-through or not. The ground
    // between them does not count.
    const Area &area = *module->area();
    auto visible = [&](const TransitionPortal &portal, const glm::vec3 &point) {
        const glm::vec3 &position = leader->position();
        const float eyeHeight = position.z + leader->headHeight();
        const glm::vec3 eye(position.x, position.y, eyeHeight);
        const glm::vec3 to(point.x, point.y, eyeHeight);
        std::optional<std::reference_wrapper<const Object>> target;
        const auto object = _game.getObjectById(portal.objectId);
        if (object) {
            target = *object;
        }
        return area.isEyeLineClear(eye, to, *leader, target) &&
               !area.isClosedDoorBetween(eye, to);
    };
    return pickTransitionPortal(area.transitionPresentationPortals(), sight, visible);
}

void HUD::render() {
    // The minimap lies under its frame.
    if (minimapShown()) {
        renderMinimap();
    }
    _gui->render();

    _barkBubble->render();
    if (_areaTransition && _areaTransition->isVisible()) {
        _areaTransition->render();
    }
    // The target menu is drawn over the action bar, as it takes the pointer
    // before it, and the floating text and the portraits' effects over the
    // menu.
    if (_strip) {
        _strip->render(_actionBar.isLeaderDown());
    } else {
        _actionBar.render();
    }
    _select.render(_actionBar.isLeaderDown());
    _game.floatingText().render();
    renderEffectStacks();
    // The pause indicator is drawn over the rest, the target menu included,
    // as it takes the pointer before them.
    if (isPausePanelShown() && _pauseLayoutReason) {
        _pauseGUI->render();
    }
}

void HUD::renderModal() {
    if (_statusSummary && _statusSummary->isVisible()) {
        _statusSummary->render();
    }
}

bool HUD::minimapShown() const {
    auto module = _game.module();
    return _game.feedbackOptions().miniMap && module && module->area() && !module->area()->hasMinigame() &&
           _game.map().isLoaded() && !_game.map().isDisabled();
}

// The map is drawn inside the frame's view.
void HUD::renderMinimap() {
    const Control::Extent &extent = _controls.LBL_MAPVIEW->extent();

    glm::vec4 bounds;
    bounds[0] = static_cast<float>(_gui->controlOffset().x + extent.left);
    bounds[1] = static_cast<float>(_gui->controlOffset().y + extent.top);
    bounds[2] = static_cast<float>(extent.width);
    bounds[3] = static_cast<float>(extent.height);

    // The frame is a control and scales with the layout; the map drawn inside
    // it is not, so it has to be told.
    _game.map().render(Map::Mode::Minimap, bounds, _gui->scale(), _gui->pulsingAlpha());
}

// Tooltips

/**
 * The tooltips of the HUD's other buttons, set after the page buttons'. On
 * TSL the HUD's messages button has a string of its own.
 */
static constexpr std::array<ControlTooltip, 7> kHUDTooltipsK1 {{
    {"BTN_MINIMAP", 48221, InputEvents::mapPage},
    {"TB_PAUSE", 48019, InputEvents::pause},
    {"TB_SOLO", 48035, InputEvents::soloMode},
    {"TB_STEALTH", 247, InputEvents::stealth},
    {"BTN_CLEARONE", 48456, InputEvents::clearOneAction},
    {"BTN_CLEARONE2", 48456, InputEvents::clearOneAction},
    {"BTN_CLEARALL", 48518, InputEvents::cancelCombat},
}};
static constexpr std::array<ControlTooltip, 9> kHUDTooltipsTSL {{
    {"BTN_MINIMAP", 32181, InputEvents::mapPage},
    {"BTN_MSG", 124289, InputEvents::messagesPage},
    {"TB_PAUSE", 48798, InputEvents::pause},
    {"TB_SOLO", 48799, InputEvents::soloMode},
    {"TB_STEALTH", 247, InputEvents::stealth},
    {"BTN_CLEARONE", 48800, InputEvents::clearOneAction},
    {"BTN_CLEARONE2", 48800, InputEvents::clearOneAction},
    {"BTN_CLEARALL", 109864, InputEvents::cancelCombat},
    {"BTN_SWAPWEAPONS", 49127, InputEvents::switchWeapons},
}};

/** A bar's tooltip by its place in the row: its string and the input event whose key it names. */
struct BarTooltip {
    int strRef;
    int inputEvent;
};

static constexpr std::array<BarTooltip, 7> kBarTooltipsK1 {{
    {48486, InputEvents::personalPowerAction},
    {48291, InputEvents::personalMedicalAction},
    {48299, InputEvents::personalOtherAction},
    {48295, InputEvents::personalMinesAction},
    {48303, InputEvents::targetLeftAction},
    {48307, InputEvents::targetMiddleAction},
    {48311, InputEvents::targetRightAction},
}};
static constexpr std::array<BarTooltip, 9> kBarTooltipsTSL {{
    {48803, InputEvents::personalPowerAction},
    {48804, InputEvents::personalMedicalAction},
    {48805, InputEvents::personalOtherAction},
    {48806, InputEvents::personalMinesAction},
    {125001, kNoInputEvent},
    {125002, kNoInputEvent},
    {48792, InputEvents::targetLeftAction},
    {48807, InputEvents::targetMiddleAction},
    {48808, InputEvents::targetRightAction},
}};
/** The bars of the target row, which take the last places' tooltips. */
static constexpr int kTargetBarCount = 3;
/** The tooltips of a bar's arrows, which scroll it up and down. */
static constexpr BarTooltip kBarUpTooltipK1 {48465, InputEvents::actionMenuUp};
static constexpr BarTooltip kBarDownTooltipK1 {48466, InputEvents::actionMenuDown};
static constexpr BarTooltip kBarUpTooltipTSL {48784, InputEvents::actionMenuUp};
static constexpr BarTooltip kBarDownTooltipTSL {48802, InputEvents::actionMenuDown};

/** What the line that tooltips show at once says. */
static constexpr int kTooltipMessageStrRefK1 = 48458;
static constexpr int kTooltipMessageStrRefTSL = 48972;
static constexpr char kTooltipMessageTag[] = "LBL_TOOLTIPMSG";

/** The names of a party portrait's tooltip lines. */
static constexpr int kVitalityStrRef = 1061;
static constexpr int kForceStrRef = 1060;
static constexpr int kLevelStrRef = 32154;
static constexpr int kNextLevelStrRefK1 = 48459;
static constexpr int kNextLevelStrRefTSL = 109865;

// The page buttons have the in-game menu's tooltips, the other buttons the
// HUD's. The bars of the action row, KotOR's four and TSL's six, have the
// tooltips of their places from the first, the target row's three those of
// the last three places; every bar's arrows have theirs.
void HUD::loadTooltips() {
    const bool tsl = _game.isTSL();
    // A controller's layout shows the buttons that change the character and end
    // the choice of a party member.
    setShownButton("LBL_BG2", _game.controllerButtonOf(InputEvents::changeCharacter));
    setShownButton("LBL_B", _game.controllerButtonOf(InputEvents::cancelCombat));
    auto setTooltip = [this](const std::string &tag, int strRef, int inputEvent) {
        setControlTooltip(tag, _game.tooltipText(strRef, inputEvent));
    };
    auto setControlTooltips = [&setTooltip](const auto &tooltips) {
        for (const ControlTooltip &tooltip : tooltips) {
            setTooltip(tooltip.tag, tooltip.strRef, tooltip.inputEvent);
        }
    };
    auto setBarTooltips = [&setTooltip](const auto &bars, const BarTooltip &up, const BarTooltip &down) {
        auto setRow = [&](const char *row, int count, int first) {
            for (int i = 0; i < count; ++i) {
                const BarTooltip &bar = bars[first + i];
                setTooltip(str(boost::format("LBL_%s%d") % row % i), bar.strRef, bar.inputEvent);
                setTooltip(str(boost::format("BTN_%sUP%d") % row % i), up.strRef, up.inputEvent);
                setTooltip(str(boost::format("BTN_%sDOWN%d") % row % i), down.strRef, down.inputEvent);
            }
        };
        setRow("ACTION", static_cast<int>(bars.size()) - kTargetBarCount, 0);
        setRow("TARGET", kTargetBarCount, static_cast<int>(bars.size()) - kTargetBarCount);
    };
    if (tsl) {
        setControlTooltips(kPageButtonTooltipsTSL);
        setControlTooltips(kHUDTooltipsTSL);
        setBarTooltips(kBarTooltipsTSL, kBarUpTooltipTSL, kBarDownTooltipTSL);
    } else {
        setControlTooltips(kPageButtonTooltipsK1);
        setControlTooltips(kHUDTooltipsK1);
        setBarTooltips(kBarTooltipsK1, kBarUpTooltipK1, kBarDownTooltipK1);
    }
    // The pause box's prompt names a key too.
    if (_pauseLayoutReason) {
        layoutPausePanel(*_pauseLayoutReason);
    }
}

// The line has the combat line's place and look; the HUD places it again
// whenever it lays its controls out.
void HUD::loadTooltipMessage() {
    auto &combatLine = *_controls.LBL_CMBTMODEMSG;
    _tooltipMessage = std::shared_ptr<Control>(_gui->newControl(ControlType::Label, kTooltipMessageTag));
    _tooltipMessage->setText(combatLine.text());
    _tooltipMessage->setTextMessage(_services.resource.strings.getText(
        _game.isTSL() ? kTooltipMessageStrRefTSL : kTooltipMessageStrRefK1));
    _tooltipMessage->setVisible(false);
    auto place = [this]() {
        auto &combatLine = *_controls.LBL_CMBTMODEMSG;
        _tooltipMessage->setExtent(combatLine.extent());
        // The frame is copied as drawn, so its scale is set before it.
        _tooltipMessage->setPresentationScale(combatLine.frameScale() / _gui->borderScale());
        if (combatLine.hasBorder()) {
            _tooltipMessage->setBorder(combatLine.border());
        }
        _tooltipMessage->setScale(combatLine.scale());
    };
    place();
    _tooltipMessage->setOnLayoutRefreshed(place);
    _gui->addControlToBack(_tooltipMessage, IGUI::ControlCoordinates::Screen);
}

void HUD::continueFrom(const HUD &other) {
    _barkBubble->continueFrom(*other._barkBubble);
    for (size_t i = 0; i < _statusFlashes.size(); ++i) {
        _statusFlashes[i].continueFrom(other._statusFlashes[i]);
    }
    _statusSummaryWait = other._statusSummaryWait;
    _statusSummaryLongFrame = other._statusSummaryLongFrame;
    if (other._combatMessageStrref != 0) {
        setCombatMessage(other._combatMessageStrref);
        if (_combatMessageStrref == other._combatMessageStrref) {
            _combatMessageRemaining = other._combatMessageRemaining;
        }
    }
    showTooltipMessage(other._tooltipMessageShown);
    _actionBar.continueFrom(other._actionBar);
    _select.continueFrom(other._select);
    _select.update(0.0f);
    _actionBar.update(0.0f);
    _stripChoices = other._strip ? std::make_optional(other._strip->choices()) : other._stripChoices;
    if (_strip) {
        _strip->update();
        _strip->continueFrom(_stripChoices);
    }
}

void HUD::showTooltipMessage(bool shown) {
    _tooltipMessageShown = shown;
    _tooltipMessage->setVisible(shown);
}

bool HUD::PortraitTooltipSource::operator==(const PortraitTooltipSource &other) const {
    return std::tie(member, firstName, lastName, currentHitPoints, maxHitPoints, currentForce, maxForce, level, xp) ==
           std::tie(other.member, other.firstName, other.lastName, other.currentHitPoints, other.maxHitPoints,
                    other.currentForce, other.maxForce, other.level, other.xp);
}

void HUD::updatePortraitTooltip(int index, const Creature &member) {
    PortraitTooltipSource source {&member, member.firstName(), member.lastName(), member.currentHitPoints(),
                                  member.maxHitPoints(), member.currentForce(), member.maxForcePoints(),
                                  member.attributes().getAggregateLevel(), member.xp()};
    if (_portraitTooltipSources[index] == source) {
        return;
    }
    _portraitTooltipSources[index] = std::move(source);
    _portraits[index].button->setTooltip(portraitTooltip(member));
}

void HUD::fitPortraits() {
    for (const auto &portrait : _portraits) {
        // The box is told of the controls alone, which outlive the HUD in the
        // GUI cache as it does.
        auto fit = [box = portrait.back, fitted = std::array<Control *, 5> {
                                             portrait.button, portrait.portrait, portrait.levelUp,
                                             portrait.levelUpBackground, portrait.debilitated}]() {
            for (auto *control : fitted) {
                if (control) {
                    fitInBox(*control, *box);
                }
            }
        };
        fit();
        portrait.back->setOnLayoutRefreshed(std::move(fit));
    }
}

void HUD::bindPortraits() {
    const auto &c = _controls;
    _portraits = {{
        {c.BTN_CHAR1.get(), c.LBL_CHAR1.get(), c.LBL_BACK1.get(), c.LBL_LEVELUP1.get(), c.LBL_LVLUPBG1.get(),
         c.LBL_DEBILATATED1.get(), c.PB_VIT1.get(), c.PB_FORCE1.get()},
        {c.BTN_CHAR2.get(), c.LBL_CHAR2.get(), c.LBL_BACK2.get(), c.LBL_LEVELUP2.get(), c.LBL_LVLUPBG2.get(),
         c.LBL_DEBILATATED2.get(), c.PB_VIT2.get(), c.PB_FORCE2.get()},
        {c.BTN_CHAR3.get(), c.LBL_CHAR3.get(), c.LBL_BACK3.get(), c.LBL_LEVELUP3.get(), c.LBL_LVLUPBG3.get(),
         c.LBL_DEBILATATED3.get(), c.PB_VIT3.get(), c.PB_FORCE3.get()},
    }};
}

std::string HUD::portraitTooltip(const Creature &member) const {
    auto &strings = _services.resource.strings;
    const bool tsl = _game.isTSL();
    const auto needed = member.getNeededXP();
    // The experience still needed; none at the level cap, whose amount no
    // experience reaches.
    const bool reachable = needed && *needed != Creature::kUnreachableExperience;
    const int64_t nextLevel = reachable ? std::max<int64_t>(0, static_cast<int64_t>(*needed) - member.xp()) : 0;
    std::string text = str(boost::format("%s %s\n%s: %d/%d") % member.firstName() % member.lastName() %
                           strings.getText(kVitalityStrRef) % member.currentHitPoints() % member.maxHitPoints());
    // A member without Force has no Force line.
    if (member.maxForcePoints() != 0) {
        text += str(boost::format("\n%s: %d/%d") % strings.getText(kForceStrRef) % member.currentForce() % member.maxForcePoints());
    }
    text += str(boost::format("\n%s: %d\n%s: %d") % strings.getText(kLevelStrRef) % member.attributes().getAggregateLevel() %
                strings.getText(tsl ? kNextLevelStrRefTSL : kNextLevelStrRefK1) % nextLevel);
    return text;
}

// END Tooltips

// Combat-mode lines

/** The seconds a timed combat-mode line is shown. */
static constexpr float kCombatMessageDuration = 2.5f;

/** Another line KotOR draws in the moving line's green. */
static constexpr int kGreenCombatMessage = 42478;
/** The leader cannot get around a creature in its way. */
static constexpr int kCannotGetAroundCombatMessage = 47859;
/** TSL draws every combat-mode line in one colour; KotOR colours it by line. */
static glm::vec3 combatMessageColor(bool tsl, int strref, int idle) {
    if (tsl) {
        return kTSLColorNewHighlight;
    }
    if (strref == idle) {
        return kColorRed;
    }
    switch (strref) {
    case kLeaderDebilitatedCombatMessage:
        return kColorOrange;
    case Party::kMovingCombatMessage:
    case kGreenCombatMessage:
        return kColorGreen;
    case kCannotGetAroundCombatMessage:
        return kColorPurple;
    default:
        return kK1ColorBlue;
    }
}

void HUD::setCombatMessage(int strref) {
    if (_combatMessageRemaining > 0.0f) {
        return;
    }
    const int idle = _game.party().idleCombatMessage();
    // Lines about the leader's movement give way to an autopause.
    const bool movement = strref == Party::kMovingCombatMessage ||
                          strref == Party::kMovingToAttackCombatMessage ||
                          strref == kCannotGetAroundCombatMessage;
    if (movement && _game.isAutoPaused()) {
        return;
    }
    const bool persistent = strref == idle ||
                            strref == kLeaderDebilitatedCombatMessage ||
                            strref == Party::kMovingCombatMessage ||
                            strref == Party::kMovingToAttackCombatMessage;
    auto &label = *_controls.LBL_CMBTMODEMSG;
    label.setTextColor(combatMessageColor(_game.isTSL(), strref, idle));
    label.setTextMessage(_game.getInterfaceText(strref));
    label.setTextOpacity(1.0f);
    _combatMessageStrref = strref;
    _combatMessageDuration = persistent ? 0.0f : kCombatMessageDuration;
    _combatMessageRemaining = _combatMessageDuration;
}

// A timed line holds for half its time, fades over the rest, then yields to
// the controlled character's idle line.
void HUD::updateCombatMessage(float dt) {
    if (_combatMessageRemaining <= 0.0f) {
        return;
    }
    _combatMessageRemaining -= dt;
    if (_combatMessageRemaining > 0.0f) {
        _controls.LBL_CMBTMODEMSG->setTextOpacity(
            std::min(1.0f, 2.0f * _combatMessageRemaining / _combatMessageDuration));
        return;
    }
    endTimedCombatMessage();
}

void HUD::endTimedCombatMessage() {
    if (_combatMessageDuration <= 0.0f) {
        return;
    }
    _combatMessageRemaining = 0.0f;
    setCombatMessage(_game.party().idleCombatMessage());
}

// END Combat-mode lines

void HUD::clearAllActions() {
    const auto leader = _game.party().getLeader();
    if (!leader) {
        return;
    }
    leader->setPartyCombatMode(false);
    _game.combat().clearAllOrders(*leader);
    _actionBar.clearRejection();
    _select.restartCombatSwell();
}

void HUD::pressTargetActionKey(int column) {
    if (_game.alternateActionsHeld()) {
        _select.stepColumn(column);
    } else {
        _select.useColumn(column);
    }
}

void HUD::pressPersonalActionKey(int bar) {
    if (_game.alternateActionsHeld()) {
        _actionBar.stepSlot(bar);
    } else {
        _actionBar.useSlot(bar);
    }
}

bool HUD::pressActionMenuButton(input::KeyCode button) {
    const auto makes = [this, button](int inputEvent) { return _game.isGamepadKeyOf(inputEvent, button); };
    const bool up = makes(InputEvents::actionMenuUp);
    const bool down = makes(InputEvents::actionMenuDown);
    const bool left = makes(InputEvents::actionMenuPrevious);
    const bool right = makes(InputEvents::actionMenuNext);
    const bool act = makes(InputEvents::defaultAction);
    const bool queue = makes(InputEvents::actionMenuQueue);
    const bool cancel = makes(InputEvents::cancelCombat);
    if (!up && !down && !left && !right && !act && !queue && !cancel) {
        return false;
    }
    if (_actionBar.isChoosingPartyItemTarget()) {
        if (up || down) {
            _actionBar.stepPartyItemTarget(up);
        } else if (act || queue) {
            _actionBar.usePointedPartyItemTarget();
        } else if (cancel) {
            _actionBar.cancelPartyItemTarget();
        }
        return true;
    }
    if (cancel) {
        if (_game.partyCombatMode() || !isActionMenuChosen()) {
            return false;
        }
        dropActionMenuChoice();
        return true;
    }
    if (_actionBar.isLeaderDown()) {
        return false;
    }
    if (left || right) {
        stepActionMenuChoice(left);
    } else if (up || down) {
        if (_strip) {
            _strip->turn(up);
        } else if (const auto column = _select.chosenColumn()) {
            _select.turnColumn(*column, up);
        } else if (const auto bar = _actionBar.chosenSlot()) {
            _actionBar.scrollSlot(*bar, up ? 1 : -1);
        }
    } else if (!useChosenActionMenu(act)) {
        // With nothing chosen the default action is the world's.
        if (act) {
            return false;
        }
        _select.queueAttack();
    }
    return true;
}

void HUD::dropActionMenuChoice() {
    if (_strip) {
        _strip->chooseFirst();
    }
    if (_stripChoices) {
        _stripChoices->chosen = 0;
    }
    _select.setChosenColumn(std::nullopt);
    _actionBar.setChosenSlot(std::nullopt);
}

void HUD::stepActionMenuChoice(bool previous) {
    if (_strip) {
        _strip->step(previous);
        return;
    }
    // The places run from none through the target columns to the bars.
    constexpr int kColumns = SelectionOverlay::kNumActionSlots;
    const int places = 1 + kColumns + static_cast<int>(_actionBar.slotCount());
    int from = 0;
    if (const auto column = _select.chosenColumn()) {
        from = 1 + *column;
    } else if (const auto bar = _actionBar.chosenSlot()) {
        from = 1 + kColumns + static_cast<int>(*bar);
    }
    const auto offersEntry = [this](int place) {
        return place <= kColumns ? _select.offersEntry(place - 1) : _actionBar.offersEntry(place - 1 - kColumns);
    };
    int place = from;
    do {
        place = (place + (previous ? places - 1 : 1)) % places;
    } while (place != 0 && !offersEntry(place));
    if (place == from) {
        return;
    }
    dropActionMenuChoice();
    if (place > kColumns) {
        _actionBar.setChosenSlot(place - 1 - kColumns);
    } else if (place > 0) {
        _select.setChosenColumn(place - 1);
    }
    auto &sounds = _services.game.guiSounds;
    sounds.play(sounds.getOnEnter());
    if (_select.isForHostileCreature()) {
        _game.requestAutoPause(AutoPauseReason::ActionMenu);
    }
}

bool HUD::useChosenActionMenu(bool replacesOrders) {
    bool taken = false;
    if (_strip) {
        if (!_strip->take(replacesOrders)) {
            return false;
        }
    } else if (const auto column = _select.chosenColumn()) {
        taken = _select.useColumn(*column, replacesOrders);
    } else if (const auto bar = _actionBar.chosenSlot()) {
        taken = _actionBar.useSlot(*bar, replacesOrders);
    } else {
        return false;
    }
    // Once its entry is taken at once, South is the default action again.
    if (taken && replacesOrders) {
        dropActionMenuChoice();
    }
    // A choice of a party member starts at the first.
    if (_actionBar.isChoosingPartyItemTarget()) {
        _actionBar.stepPartyItemTarget(false);
    }
    return true;
}

void HUD::toggleCombat(bool enabled) {
    _controls.BTN_CLEARALL->setVisible(enabled);
    _controls.BTN_CLEARONE->setVisible(enabled);
    _controls.BTN_CLEARONE2->setVisible(enabled);
    // The line that tooltips show at once takes the combat line's place.
    _controls.LBL_CMBTMODEMSG->setVisible(enabled && !_tooltipMessageShown);
    _controls.LBL_CMBTMSGBG->setVisible(enabled || _tooltipMessageShown);
    _controls.LBL_QUEUE0->setVisible(enabled);
    _controls.LBL_QUEUE1->setVisible(enabled);
    _controls.LBL_QUEUE2->setVisible(enabled);
    _controls.LBL_QUEUE3->setVisible(enabled);

    // TSL's layout has the third backing alone.
    _controls.LBL_COMBATBG3->setVisible(enabled);
    if (!_game.isTSL()) {
        _controls.LBL_COMBATBG1->setVisible(enabled);
        _controls.LBL_COMBATBG2->setVisible(enabled);
    }
}

void HUD::refreshActionQueueItems() const {
    const auto leader = _game.party().getLeader();
    const std::array<std::reference_wrapper<Label>, kActionQueueSize> queueLabels {
        *_controls.LBL_QUEUE0,
        *_controls.LBL_QUEUE1,
        *_controls.LBL_QUEUE2,
        *_controls.LBL_QUEUE3};
    // The entry the leader's dispatcher last handed on, if any, and whether
    // the leader's round action is under way.
    const auto current = _game.combat().currentRoundAction(*leader);
    const bool running = _game.combat().isRoundActionUnderWay(*leader);
    // An icon takes the next slot and no icon takes none. The first slot is
    // dimmed while no round action is under way.
    size_t shown = 0;
    auto show = [&](const std::shared_ptr<graphics::Texture> &icon) {
        if (!icon || shown == queueLabels.size()) {
            return;
        }
        Label &label = queueLabels[shown].get();
        label.setBorderFill(icon);
        label.setBorderAlpha(shown == 0 && !running ? kIdleActionQueueOpacity : 1.0f);
        label.setVisible(true);
        ++shown;
    };
    auto namedIcon = [this](const std::string &resRef) {
        return _services.resource.textures.get(resRef, graphics::TextureUsage::GUI);
    };
    // A cast shows its spell's icon or its item's, a feat its own.
    auto commandIcon = [this](Action &action) -> std::shared_ptr<graphics::Texture> {
        if (auto *cast = dyn_cast<CastSpellAction>(&action)) {
            return castIcon(*cast->spell(), cast->item());
        }
        if (auto *feat = dyn_cast<UseFeatAction>(&action)) {
            std::shared_ptr<Feat> row(_services.game.feats.get(feat->feat()));
            return row ? row->icon : nullptr;
        }
        return nullptr;
    };
    // The icon of a round entry. A stance or a weapon swap shows only on the
    // round dispatcher; a pause or a move shows nothing.
    auto roundActionIcon = [&](const Combat::PendingEntry &entry, bool dispatcher) -> std::shared_ptr<graphics::Texture> {
        switch (entry.type) {
        case SavedScheduledAction::kAttackType:
            return namedIcon(g_attackIcon);
        case SavedScheduledAction::kEquipType:
            return namedIcon(kEquipIcon);
        case SavedScheduledAction::kUnequipType:
            return namedIcon(kUnequipIcon);
        case SavedScheduledAction::kCastSpellType:
        case SavedScheduledAction::kItemCastSpellType:
        case SavedScheduledAction::kFeatAttackType:
            return entry.command ? commandIcon(entry.command->get().combatAction()) : nullptr;
        case SavedScheduledAction::kCombatStanceType:
            return dispatcher ? namedIcon(kDefensiveStanceIcon) : nullptr;
        case SavedScheduledAction::kSwitchWeaponsType:
            return dispatcher ? namedIcon(kSwitchWeaponsIcon) : nullptr;
        default:
            return nullptr;
        }
    };

    // Only attacks, casts, item uses and the round dispatcher show. The first
    // attack, cast or item use, or the dispatcher while a round action is
    // under way, shows the entry last handed on: an attack as that entry, a cast
    // or item use as itself. Without one an attack shows nothing. The
    // dispatcher then shows each entry still pending, or with none pending
    // and nothing shown yet, the entry last handed on, if it is still held, or
    // the attack its round serves.
    SmallVector<Combat::PendingEntry, kActionQueueSize> pending;
    _game.combat().pendingScheduled(*leader, pending);
    bool currentShown = false;
    for (const auto &node : leader->actions().nodes) {
        if (shown == queueLabels.size()) {
            break;
        }
        if (!node->action || node->action->isCompleted() || node->action->isCancelled()) {
            continue;
        }
        const SavedActionType type = node->type();
        const bool dispatcher = type == SavedActionType::CombatDispatch;
        const bool cast = type == SavedActionType::CastSpell || type == SavedActionType::ItemCastSpell;
        if (((dispatcher && running && current) || cast || type == SavedActionType::AttackObject) && !currentShown) {
            currentShown = true;
            if (cast) {
                show(commandIcon(node->action->combatAction()));
            } else if (current) {
                show(roundActionIcon(*current, dispatcher));
            }
        }
        if (!dispatcher) {
            continue;
        }
        if (pending.empty()) {
            if (!currentShown) {
                show(current ? roundActionIcon(*current, dispatcher) : namedIcon(g_attackIcon));
            }
            continue;
        }
        for (const auto &entry : pending) {
            if (shown == queueLabels.size()) {
                break;
            }
            show(roundActionIcon(entry, true));
        }
    }
    for (size_t i = shown; i < queueLabels.size(); ++i) {
        queueLabels[i].get().setVisible(false);
    }
}

void HUD::renderEffectStacks() {
    Party &party = _game.party();
    const std::array<Label *, 3> beneficialIcons {
        _controls.LBL_CMBTEFCTINC1.get(),
        _controls.LBL_CMBTEFCTINC2.get(),
        _controls.LBL_CMBTEFCTINC3.get()};
    const std::array<Label *, 3> harmfulIcons {
        _controls.LBL_CMBTEFCTRED1.get(),
        _controls.LBL_CMBTEFCTRED2.get(),
        _controls.LBL_CMBTEFCTRED3.get()};

    auto &options = _game.options().graphics;
    glm::ivec2 screenSize {options.width, options.height};
    const glm::ivec2 &controlOffset = _gui->controlOffset();
    const float scale = _gui->scale();
    auto &context = _services.graphics.context;

    _gui->withRenderPass([&](scene::IRenderPass &pass) {
        for (int portraitIndex = 0; portraitIndex < 3; ++portraitIndex) {
            auto memberIndex = portraitMemberIndex(portraitIndex);
            if (!memberIndex) {
                continue;
            }
            auto member = party.getMember(*memberIndex);
            if (portraitState(*member) != PortraitState::Normal) {
                continue;
            }
            const bool leader = *memberIndex == 0;
            const auto &portrait = _portraits[portraitIndex].portrait->extent();
            auto counts = member->effectStackCounts();
            renderEffectStack(*beneficialIcons[portraitIndex], portrait, counts.positive, leader, true,
                              scale, screenSize, controlOffset, pass, context);
            renderEffectStack(*harmfulIcons[portraitIndex], portrait, counts.negative, leader, false,
                              scale, screenSize, controlOffset, pass, context);
        }
    });
}

} // namespace game

} // namespace reone
