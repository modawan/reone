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

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/progressbar.h"
#include "reone/gui/control/togglebutton.h"
#include "reone/resource/types.h"

#include "../gui.h"
#include "../transitioncandidate.h"

#include "actionbar.h"
#include "actionstrip.h"
#include "areatransition.h"
#include "barkbubble.h"
#include "selectoverlay.h"
#include "statussummary.h"

namespace reone {

namespace game {

class Creature;

class HUD : public GameGUI {
    friend class TestGameModule;

public:
    HUD(Game &game, ServicesView &services) :
        GameGUI(game, services),
        _select(game, services),
        _actionBar(game, services),
        _areaTransition(nullptr) {
        _resRef = guiResRef("mipc28x6");
        _layout.resRef = _resRef;
    }

    /** Picks the layout for the screen (chooseLayout) and loads it. */
    void init() override;
    bool handle(const input::Event &event) override;
    /**
     * Gives the menu bar, the mode buttons and the action bars their tooltips,
     * and a pause box that is up its text, naming their keys as bound now.
     */
    void loadTooltips();
    /**
     * Whether a HUD control that takes clicks, an action slot's frame around
     * its icon and arrows, or the HUD's plain art lies under the screen
     * point, so that the HUD, not the world behind it, holds the pointer
     * there; not where one of the target menu's controls, drawn over them,
     * lies (SelectionOverlay::controlAt), unless the pause indicator's
     * control does, nor on plain art in the gaps between the menu's columns.
     * Never while the mouse turns the camera, which hides the pointer.
     */
    bool holdsPointer(int x, int y) const;
    /**
     * The part of the target menu at the screen point, unless the HUD holds
     * the pointer there (holdsPointer); none while the mouse turns the
     * camera.
     */
    TargetMenuPart targetMenuPartAt(int x, int y) const;
    void update(float dt) override;
    /** The HUD comes back: the pause panel shown with it is laid out anew, then the pointer hovers as on any screen. */
    void hoverOnOpening(glm::ivec2 pointer) override;
    /**
     * Shows, or hides again, the line that tooltips show at once in place of
     * the combat line.
     */
    void showTooltipMessage(bool shown);
    void render() override;
    void renderModal();
    /** Leave whatever the pointer is on: a control, the pause panel, an action slot or a column of the target menu. */
    void clearSelection() override;

    /**
     * A minigame shows play's pause indicator, centred on the screen, and none
     * of the rest of the interface. In TSL the indicator's prompt names the
     * minigame's resume.
     */
    void updateMinigamePause(float dt) { updatePausePanel(dt); }
    void renderMinigamePause();
    /**
     * Click the pause, solo and stealth toggles and TSL's weapon swap like
     * checkboxes; an action slot sounds its own outcome.
     */
    void onClick(const std::string &control) override;

    BarkBubble &barkBubble() const { return *_barkBubble; }

    /**
     * Flash a status row's indicator on the main interface for four seconds.
     * Plot and stealth experience share a place, as do the dark and light
     * side shifts: flashing one takes the other away. Every indicator but
     * the journal's queues the new quest notice once time first passes on
     * its flash.
     */
    void flashStatus(StatusSummaryCategory category);
    /** Play's screen goes away: a pending status summary's wait starts again once it is back. */
    void restartStatusSummaryWait();
    /**
     * Present a combat-mode line. Idle and status lines stay until replaced;
     * any other line fades out, after which the idle line returns. A fading
     * line is not interrupted.
     */
    void setCombatMessage(int strref);
    void resetStatusSummaryPresentation();
    /** Whether the status summary shows. */
    bool isStatusSummaryShown() const;
    /** End the action bar's choice of a party member to use an item on. */
    void cancelPartyItemTarget() { _actionBar.cancelPartyItemTarget(); }
    bool isChoosingPartyItemTarget() const { return _actionBar.isChoosingPartyItemTarget(); }
    /**
     * Goes on with what \p other, whose place it takes, had under way: the
     * bark, the combat line, the flashing marks and the entries its menus were
     * set to. The menus are filled at once, as the press that brought this one
     * may be for them.
     */
    void continueFrom(const HUD &other);
    /**
     * A target column's key: takes the entry column \p column shows, or with
     * the alternate actions key held steps it to its next entry.
     */
    void pressTargetActionKey(int column);
    /**
     * A personal bar's key: takes the entry bar \p bar shows, or with the
     * alternate actions key held steps it to its next entry.
     */
    void pressPersonalActionKey(int bar);
    /**
     * A controller's button for the action menus, as bound. The previous and
     * next menu buttons choose a target column or a personal bar, or none, and
     * the up and down ones step the chosen one's entry. The default action's
     * takes that entry in place of all the leader was to do and the queue's
     * after it; cancel combat's drops the choice out of combat mode. With none
     * chosen, the queue's orders an attack on a hostile target.
     *
     * While the action bar waits for a party member to use an item on, up and
     * down pick the member, the default action's or the queue's uses the item
     * and cancel combat's ends the wait.
     *
     * @return whether the button was one of these and had something to do
     */
    bool pressActionMenuButton(input::KeyCode button);

    /** Exposes representative HUD state for the scripted gallery fixture. */
    void showCapturePresentation(bool combat);
    /** Exposes the area-transition banner for the scripted gallery fixture. */
    void showTransitionCapturePresentation(const std::string &destination);
    /** Clears capture-only HUD and bark state before the next gallery scene. */
    void clearCapturePresentation();

private:
    friend class HUDTestAccess;

    struct Controls {
        std::shared_ptr<gui::Button> BTN_ABI;
        std::shared_ptr<gui::Button> BTN_CHAR;
        std::shared_ptr<gui::Button> BTN_CHAR1;
        std::shared_ptr<gui::Button> BTN_CHAR2;
        std::shared_ptr<gui::Button> BTN_CHAR3;
        std::shared_ptr<gui::Button> BTN_CLEARALL;
        std::shared_ptr<gui::Button> BTN_CLEARONE;
        std::shared_ptr<gui::Button> BTN_CLEARONE2;
        std::shared_ptr<gui::Button> BTN_EQU;
        std::shared_ptr<gui::Button> BTN_INV;
        std::shared_ptr<gui::Button> BTN_JOU;
        std::shared_ptr<gui::Button> BTN_MAP;
        std::shared_ptr<gui::Button> BTN_MINIMAP;
        std::shared_ptr<gui::Button> BTN_MSG;
        std::shared_ptr<gui::Button> BTN_OPT;
        std::shared_ptr<gui::ToggleButton> BTN_SWAPWEAPONS;
        std::shared_ptr<gui::Button> BTN_TARGET0;
        std::shared_ptr<gui::Button> BTN_TARGET1;
        std::shared_ptr<gui::Button> BTN_TARGET2;
        std::shared_ptr<gui::Button> BTN_TARGETDOWN0;
        std::shared_ptr<gui::Button> BTN_TARGETDOWN1;
        std::shared_ptr<gui::Button> BTN_TARGETDOWN2;
        std::shared_ptr<gui::Button> BTN_TARGETUP0;
        std::shared_ptr<gui::Button> BTN_TARGETUP1;
        std::shared_ptr<gui::Button> BTN_TARGETUP2;
        std::shared_ptr<gui::Label> LBL_ARROW;
        std::shared_ptr<gui::Label> LBL_ARROW_MARGIN;
        std::shared_ptr<gui::Label> LBL_BACK1;
        std::shared_ptr<gui::Label> LBL_BACK2;
        std::shared_ptr<gui::Label> LBL_BACK3;
        std::shared_ptr<gui::Label> LBL_CASH;
        std::shared_ptr<gui::Label> LBL_CHAR1;
        std::shared_ptr<gui::Label> LBL_CHAR2;
        std::shared_ptr<gui::Label> LBL_CHAR3;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC1;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC2;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTINC3;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED1;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED2;
        std::shared_ptr<gui::Label> LBL_CMBTEFCTRED3;
        std::shared_ptr<gui::Label> LBL_CMBTMODEMSG;
        std::shared_ptr<gui::Label> LBL_CMBTMSGBG;
        std::shared_ptr<gui::Label> LBL_COMBATBG1;
        std::shared_ptr<gui::Label> LBL_COMBATBG2;
        std::shared_ptr<gui::Label> LBL_COMBATBG3;
        std::shared_ptr<gui::Label> LBL_DARKSHIFT;
        std::shared_ptr<gui::Label> LBL_DEBILATATED1;
        std::shared_ptr<gui::Label> LBL_DEBILATATED2;
        std::shared_ptr<gui::Label> LBL_DEBILATATED3;
        std::shared_ptr<gui::Label> LBL_DISABLED1;
        std::shared_ptr<gui::Label> LBL_DISABLED2;
        std::shared_ptr<gui::Label> LBL_DISABLED3;
        std::shared_ptr<gui::Label> LBL_DISABLE1;
        std::shared_ptr<gui::Label> LBL_DISABLE2;
        std::shared_ptr<gui::Label> LBL_DISABLE3;
        std::shared_ptr<gui::Label> LBL_HEALTHBG;
        std::shared_ptr<gui::Label> LBL_ITEMLOST;
        std::shared_ptr<gui::Label> LBL_ITEMRCVD;
        std::shared_ptr<gui::Label> LBL_JOURNAL;
        std::shared_ptr<gui::Label> LBL_LEVELUP1;
        std::shared_ptr<gui::Label> LBL_LEVELUP2;
        std::shared_ptr<gui::Label> LBL_LEVELUP3;
        std::shared_ptr<gui::Label> LBL_LIGHTSHIFT;
        std::shared_ptr<gui::Label> LBL_LVLUPBG1;
        std::shared_ptr<gui::Label> LBL_LVLUPBG2;
        std::shared_ptr<gui::Label> LBL_LVLUPBG3;
        std::shared_ptr<gui::Label> LBL_MAP;
        std::shared_ptr<gui::Label> LBL_MAPBORDER;
        std::shared_ptr<gui::Label> LBL_MAPVIEW;
        std::shared_ptr<gui::Label> LBL_MENUBG;
        std::shared_ptr<gui::Label> LBL_MOULDING1;
        std::shared_ptr<gui::Label> LBL_MOULDING2;
        std::shared_ptr<gui::Label> LBL_MOULDING3;
        std::shared_ptr<gui::Label> LBL_NAME;
        std::shared_ptr<gui::Label> LBL_NAMEBG;
        std::shared_ptr<gui::Label> LBL_PLOTXP;
        std::shared_ptr<gui::Label> LBL_QUEUE0;
        std::shared_ptr<gui::Label> LBL_QUEUE1;
        std::shared_ptr<gui::Label> LBL_QUEUE2;
        std::shared_ptr<gui::Label> LBL_QUEUE3;
        std::shared_ptr<gui::Label> LBL_STEALTHXP;
        std::shared_ptr<gui::Button> LBL_TARGET0;
        std::shared_ptr<gui::Button> LBL_TARGET1;
        std::shared_ptr<gui::Button> LBL_TARGET2;
        std::shared_ptr<gui::ProgressBar> PB_FORCE1;
        std::shared_ptr<gui::ProgressBar> PB_FORCE2;
        std::shared_ptr<gui::ProgressBar> PB_FORCE3;
        std::shared_ptr<gui::ProgressBar> PB_HEALTH;
        std::shared_ptr<gui::ProgressBar> PB_VIT1;
        std::shared_ptr<gui::ProgressBar> PB_VIT2;
        std::shared_ptr<gui::ProgressBar> PB_VIT3;
        std::shared_ptr<gui::ToggleButton> TB_PAUSE;
        std::shared_ptr<gui::ToggleButton> TB_SOLO;
        std::shared_ptr<gui::ToggleButton> TB_STEALTH;
    };

    /** The controls of the paused-play indicator. */
    struct PauseControls {
        std::shared_ptr<gui::Button> BTN_UNPAUSE;
        std::shared_ptr<gui::Label> LBL_PAUSEREASON;
        std::shared_ptr<gui::Label> LBL_PRESS;
    };

    Controls _controls;

    /** The paused-play indicator, a non-modal panel under the menu bar. */
    std::shared_ptr<gui::IGUI> _pauseGUI;
    PauseControls _pauseControls;
    /** The layout's text for how to go on, before its tokens are resolved. */
    std::string _pausePrompt;
    /** The pause reason the indicator is laid out for; none while it is hidden. */
    std::optional<PauseReason> _pauseLayoutReason;
    /** What the indicator was laid out for: play (0), a swoop race (1) or another minigame (2). */
    int _pauseLayoutPlace {0};
    /** Where the menu bar's top, which the indicator hangs under, was as it was laid out. */
    int _pauseLayoutMenuTop {0};
    int pausePlace() const;

    /** A layout of the HUD and the screen size it is made for. */
    struct Layout {
        std::string resRef;
        glm::ivec2 size {800, 600};
    };

    /** The layout loaded, picked for the screen as the game picks it as the HUD loads (init). */
    Layout _layout;

    SelectionOverlay _select;
    ActionBar _actionBar;
    /** With a controller's layout: the slots it has in place of the target menu and the bars, and what else it alone has. */
    std::unique_ptr<ActionStrip> _strip;
    /** What was chosen on the strip of an interface before this one, for that of one after it. */
    std::optional<ActionStrip::Choices> _stripChoices;
    struct ControllerControls {
        /** Behind the target's name and health bar, and its colour in the layout. */
        std::shared_ptr<gui::Control> LBL_INDICATE;
        glm::vec3 indicateColor {1.0f};
        /** The pictures KotOR's bar and box last showed for the target. */
        std::string targetBarArt;
        std::string targetBoxArt;
        std::shared_ptr<gui::Control> LBL_ACTIONDESCBG;
        /** Below the description's box, round the strip. */
        std::shared_ptr<gui::Control> LBL_ACTIONDESCBG2;
        std::shared_ptr<gui::Control> LBL_SOLOMODE;
        /** What tells that the character can be changed: KotOR's curve, or in TSL the button for it. */
        std::shared_ptr<gui::Control> LBL_BG2;
        /** The picture of the button that calls off the choice of a party member, and what points at the member. */
        std::shared_ptr<gui::Control> LBL_B;
        std::array<std::shared_ptr<gui::Control>, 3> LBL_PICKNPC;
        /** What stands at the top of the screen, with its top in the layout and as last placed. */
        struct Lowered {
            std::shared_ptr<gui::Control> control;
            int laidOutTop {0};
            int top {0};
        };
        std::vector<Lowered> lowered;
    };
    ControllerControls _controllerControls;
    std::unique_ptr<BarkBubble> _barkBubble;
    std::unique_ptr<StatusSummary> _statusSummary;
    std::unique_ptr<AreaTransition> _areaTransition;
    /** The flash of each status row's indicator on the main interface. */
    std::array<StatusSummaryIndicator, kStatusSummaryCategoryCount> _statusFlashes;
    /** The time left before a pending status summary comes; zero while it is not counting. */
    float _statusSummaryWait {0.0f};
    /** The last frame took a quarter second or more. */
    bool _statusSummaryLongFrame {false};
    /** The time the shown combat-mode line lasts and the time it has left; zero for a line that stays. */
    float _combatMessageDuration {0.0f};
    float _combatMessageRemaining {0.0f};
    /** The line last shown on the combat line. */
    int _combatMessageStrref {0};
    /** The line that tooltips show at once. */
    std::shared_ptr<gui::Control> _tooltipMessage;
    /** The line that tooltips show at once is shown. */
    bool _tooltipMessageShown {false};
    /** A party portrait's controls; only KotOR's layout has the level-up mark's background. */
    struct PortraitControls {
        gui::Button *button {nullptr};
        gui::Label *portrait {nullptr};
        gui::Label *back {nullptr};
        gui::Label *levelUp {nullptr};
        gui::Label *levelUpBackground {nullptr};
        gui::Label *debilitated {nullptr};
        gui::ProgressBar *vitality {nullptr};
        gui::ProgressBar *force {nullptr};
    };
    /** The leader's portrait and the two after it. */
    std::array<PortraitControls, 3> _portraits;
    /** The controls that move with a portrait, in one order for each; null for one the layout lacks. */
    using PortraitParts = std::array<gui::Control *, 10>;
    PortraitParts portraitParts(int portrait) const;
    /** The portraits on their way to new places. */
    struct PortraitSlide {
        float time {0.0f};
        /** The portrait whose place each comes from. */
        std::array<int, 3> from {};
        /** Where each portrait's parts belong. */
        std::array<std::array<gui::Control::Extent, std::tuple_size<PortraitParts>::value>, 3> places {};
        /** Where the leader's box was last put. */
        gui::Control::Extent shown;
    };
    std::optional<PortraitSlide> _portraitSlide;
    /** The members the portraits last showed; invalid for none. */
    std::array<uint32_t, 3> _portraitMembers {script::kObjectInvalid, script::kObjectInvalid, script::kObjectInvalid};
    /** On a controller's layout, slides the portraits to their places when the lead changes. */
    void slidePortraits(float dt);
    /** Puts the sliding portraits \p share of the way to their places. */
    void showPortraitSlide(float share);
    /** The HUD's art that takes no clicks but keeps the pointer from the world. */
    std::vector<std::shared_ptr<gui::Control>> _plainArt;
    /** What a portrait's tooltip was last made from, so it is made again only when that changes. */
    struct PortraitTooltipSource {
        const Creature *member {nullptr};
        std::string firstName;
        std::string lastName;
        int currentHitPoints {0};
        int maxHitPoints {0};
        int currentForce {0};
        int maxForce {0};
        int level {0};
        int xp {0};

        bool operator==(const PortraitTooltipSource &other) const;
    };
    std::array<PortraitTooltipSource, 3> _portraitTooltipSources;
    /** Whether each portrait's vitality bar was last shown poisoned. */
    std::array<std::optional<bool>, 3> _portraitPoisoned;
    bool _capturePresentation {false};
    bool _captureCombatPresentation {false};
    bool _captureTransitionPresentation {false};

    /**
     * KotOR's HUD made for the screen's size, as the game picks it, or the
     * 800x600 one; TSL's one HUD.
     */
    Layout chooseLayout() const;
    /**
     * Moves the controls of a layout made for a larger screen onto the
     * 800x600 canvas the HUD is scaled from, each where the 800x600 layout
     * places its own, and lays the HUD out again.
     */
    void placeOnCanvas();
    void preload(gui::IGUI &gui) override;
    void gatherPlainArt();
    /** Whether some of the HUD's plain art shows at the screen point. */
    bool isPlainArtAt(int x, int y) const;
    /** Gather each party portrait's controls. */
    void bindPortraits();
    /** Keep each portrait and what lies on it inside its box's frame, now and whenever the layout is placed again. */
    void fitPortraits();
    void onGUILoaded() override;
    /** The main-interface indicator of a status row; the net shift and the influence and Force rows have none. */
    std::optional<std::reference_wrapper<gui::Label>> statusFlashLabel(StatusSummaryCategory category) const;
    /**
     * TSL: a summary whose light and dark side shifts differ plays the
     * winning side's sting, and the player character, when leading, shows
     * that side's visual.
     */
    void presentAlignmentShift(const StatusSummaryBatch &batch);
    /** A summary plays the level-up chime and the new and completed quest notices it holds. */
    void playSummarySounds(const StatusSummaryBatch &batch);
    /**
     * Whether a pending status summary, or with the summary off its flashes
     * and sounds, comes this frame: once play has been ready for it a
     * quarter second (Game::statusSummaryMayCome), the wait starting again
     * whenever it is not and holding while the world is paused.
     */
    bool statusSummaryDue(float dt);

    void bindControls() {
        _controls.BTN_ABI = findControl<gui::Button>("BTN_ABI");
        _controls.BTN_CHAR = findControl<gui::Button>("BTN_CHAR");
        _controls.BTN_CHAR1 = findControl<gui::Button>("BTN_CHAR1");
        _controls.BTN_CHAR2 = findControl<gui::Button>("BTN_CHAR2");
        _controls.BTN_CHAR3 = findControl<gui::Button>("BTN_CHAR3");
        _controls.BTN_CLEARALL = findControl<gui::Button>("BTN_CLEARALL");
        _controls.BTN_CLEARONE = findControl<gui::Button>("BTN_CLEARONE");
        _controls.BTN_CLEARONE2 = findControl<gui::Button>("BTN_CLEARONE2");
        _controls.BTN_EQU = findControl<gui::Button>("BTN_EQU");
        _controls.BTN_INV = findControl<gui::Button>("BTN_INV");
        _controls.BTN_JOU = findControl<gui::Button>("BTN_JOU");
        _controls.BTN_MAP = findControl<gui::Button>("BTN_MAP");
        _controls.BTN_MINIMAP = findControl<gui::Button>("BTN_MINIMAP");
        _controls.BTN_MSG = findControl<gui::Button>("BTN_MSG");
        _controls.BTN_OPT = findControl<gui::Button>("BTN_OPT");
        _controls.BTN_SWAPWEAPONS = findControl<gui::ToggleButton>("BTN_SWAPWEAPONS");
        _controls.BTN_TARGET0 = findControl<gui::Button>("BTN_TARGET0");
        _controls.BTN_TARGET1 = findControl<gui::Button>("BTN_TARGET1");
        _controls.BTN_TARGET2 = findControl<gui::Button>("BTN_TARGET2");
        _controls.BTN_TARGETDOWN0 = findControl<gui::Button>("BTN_TARGETDOWN0");
        _controls.BTN_TARGETDOWN1 = findControl<gui::Button>("BTN_TARGETDOWN1");
        _controls.BTN_TARGETDOWN2 = findControl<gui::Button>("BTN_TARGETDOWN2");
        _controls.BTN_TARGETUP0 = findControl<gui::Button>("BTN_TARGETUP0");
        _controls.BTN_TARGETUP1 = findControl<gui::Button>("BTN_TARGETUP1");
        _controls.BTN_TARGETUP2 = findControl<gui::Button>("BTN_TARGETUP2");
        _controls.LBL_ARROW = findControl<gui::Label>("LBL_ARROW");
        _controls.LBL_ARROW_MARGIN = findControl<gui::Label>("LBL_ARROW_MARGIN");
        _controls.LBL_BACK1 = findControl<gui::Label>("LBL_BACK1");
        _controls.LBL_BACK2 = findControl<gui::Label>("LBL_BACK2");
        _controls.LBL_BACK3 = findControl<gui::Label>("LBL_BACK3");
        _controls.LBL_CASH = findControl<gui::Label>("LBL_CASH");
        _controls.LBL_CHAR1 = findControl<gui::Label>("LBL_CHAR1");
        _controls.LBL_CHAR2 = findControl<gui::Label>("LBL_CHAR2");
        _controls.LBL_CHAR3 = findControl<gui::Label>("LBL_CHAR3");
        _controls.LBL_CMBTEFCTINC1 = findControl<gui::Label>("LBL_CMBTEFCTINC1");
        _controls.LBL_CMBTEFCTINC2 = findControl<gui::Label>("LBL_CMBTEFCTINC2");
        _controls.LBL_CMBTEFCTINC3 = findControl<gui::Label>("LBL_CMBTEFCTINC3");
        _controls.LBL_CMBTEFCTRED1 = findControl<gui::Label>("LBL_CMBTEFCTRED1");
        _controls.LBL_CMBTEFCTRED2 = findControl<gui::Label>("LBL_CMBTEFCTRED2");
        _controls.LBL_CMBTEFCTRED3 = findControl<gui::Label>("LBL_CMBTEFCTRED3");
        _controls.LBL_CMBTMODEMSG = findControl<gui::Label>("LBL_CMBTMODEMSG");
        _controls.LBL_CMBTMSGBG = findControl<gui::Label>("LBL_CMBTMSGBG");
        _controls.LBL_COMBATBG1 = findControl<gui::Label>("LBL_COMBATBG1");
        _controls.LBL_COMBATBG2 = findControl<gui::Label>("LBL_COMBATBG2");
        _controls.LBL_COMBATBG3 = findControl<gui::Label>("LBL_COMBATBG3");
        _controls.LBL_DARKSHIFT = findControl<gui::Label>("LBL_DARKSHIFT");
        _controls.LBL_DEBILATATED1 = findControl<gui::Label>("LBL_DEBILATATED1");
        _controls.LBL_DEBILATATED2 = findControl<gui::Label>("LBL_DEBILATATED2");
        _controls.LBL_DEBILATATED3 = findControl<gui::Label>("LBL_DEBILATATED3");
        _controls.LBL_DISABLED1 = findControl<gui::Label>("LBL_DISABLED1");
        _controls.LBL_DISABLED2 = findControl<gui::Label>("LBL_DISABLED2");
        _controls.LBL_DISABLED3 = findControl<gui::Label>("LBL_DISABLED3");
        _controls.LBL_DISABLE1 = findControl<gui::Label>("LBL_DISABLE1");
        _controls.LBL_DISABLE2 = findControl<gui::Label>("LBL_DISABLE2");
        _controls.LBL_DISABLE3 = findControl<gui::Label>("LBL_DISABLE3");
        _controls.LBL_HEALTHBG = findControl<gui::Label>("LBL_HEALTHBG");
        _controls.LBL_ITEMLOST = findControl<gui::Label>("LBL_ITEMLOST");
        _controls.LBL_ITEMRCVD = findControl<gui::Label>("LBL_ITEMRCVD");
        _controls.LBL_JOURNAL = findControl<gui::Label>("LBL_JOURNAL");
        _controls.LBL_LEVELUP1 = findControl<gui::Label>("LBL_LEVELUP1");
        _controls.LBL_LEVELUP2 = findControl<gui::Label>("LBL_LEVELUP2");
        _controls.LBL_LEVELUP3 = findControl<gui::Label>("LBL_LEVELUP3");
        _controls.LBL_LIGHTSHIFT = findControl<gui::Label>("LBL_LIGHTSHIFT");
        _controls.LBL_LVLUPBG1 = findControl<gui::Label>("LBL_LVLUPBG1");
        _controls.LBL_LVLUPBG2 = findControl<gui::Label>("LBL_LVLUPBG2");
        _controls.LBL_LVLUPBG3 = findControl<gui::Label>("LBL_LVLUPBG3");
        _controls.LBL_MAP = findControl<gui::Label>("LBL_MAP");
        _controls.LBL_MAPBORDER = findControl<gui::Label>("LBL_MAPBORDER");
        _controls.LBL_MAPVIEW = findControl<gui::Label>("LBL_MAPVIEW");
        _controls.LBL_MENUBG = findControl<gui::Label>("LBL_MENUBG");
        _controls.LBL_MOULDING1 = findControl<gui::Label>("LBL_MOULDING1");
        _controls.LBL_MOULDING2 = findControl<gui::Label>("LBL_MOULDING2");
        _controls.LBL_MOULDING3 = findControl<gui::Label>("LBL_MOULDING3");
        _controls.LBL_NAME = findControl<gui::Label>("LBL_NAME");
        _controls.LBL_NAMEBG = findControl<gui::Label>("LBL_NAMEBG");
        _controls.LBL_PLOTXP = findControl<gui::Label>("LBL_PLOTXP");
        _controls.LBL_QUEUE0 = findControl<gui::Label>("LBL_QUEUE0");
        _controls.LBL_QUEUE1 = findControl<gui::Label>("LBL_QUEUE1");
        _controls.LBL_QUEUE2 = findControl<gui::Label>("LBL_QUEUE2");
        _controls.LBL_QUEUE3 = findControl<gui::Label>("LBL_QUEUE3");
        _controls.LBL_STEALTHXP = findControl<gui::Label>("LBL_STEALTHXP");
        _controls.LBL_TARGET0 = findControl<gui::Button>("LBL_TARGET0");
        _controls.LBL_TARGET1 = findControl<gui::Button>("LBL_TARGET1");
        _controls.LBL_TARGET2 = findControl<gui::Button>("LBL_TARGET2");
        _controls.PB_FORCE1 = findControl<gui::ProgressBar>("PB_FORCE1");
        _controls.PB_FORCE2 = findControl<gui::ProgressBar>("PB_FORCE2");
        _controls.PB_FORCE3 = findControl<gui::ProgressBar>("PB_FORCE3");
        _controls.PB_HEALTH = findControl<gui::ProgressBar>("PB_HEALTH");
        _controls.PB_VIT1 = findControl<gui::ProgressBar>("PB_VIT1");
        _controls.PB_VIT2 = findControl<gui::ProgressBar>("PB_VIT2");
        _controls.PB_VIT3 = findControl<gui::ProgressBar>("PB_VIT3");
        _controls.TB_PAUSE = findControl<gui::ToggleButton>("TB_PAUSE");
        _controls.TB_SOLO = findControl<gui::ToggleButton>("TB_SOLO");
        _controls.TB_STEALTH = findControl<gui::ToggleButton>("TB_STEALTH");
    }

    /** Makes what a controller's layout has in the place of the target menu and the bars, if it is one. */
    void loadControllerControls();
    void updateControllerControls();
    /** With a controller's layout: puts the combat line and its band across the screen, and what stands at the top below them while they show. */
    void makeRoomForCombatLine();
    /** How high on screen a bark or the transition's banner may stand with a controller's layout; none otherwise. */
    std::optional<int> highestMessageTop() const;
    /** Gives the target's health bar and the box behind it the look of a friend or an enemy. */
    void showTargetArt(const Object &target);
    void loadPausePanel();
    /** Lay the indicator out again whenever the pause reason changes, and hide it when play resumes. */
    void updatePausePanel(float dt);
    /** Size the indicator to the text of \p reason and place it under the menu bar's right end. */
    void layoutPausePanel(PauseReason reason);
    /** Play is paused for a reason the indicator shows. */
    bool isPausePanelShown() const;

    /**
     * The index of the party member portrait \p portrait shows: a party of
     * two shows its companion in the third portrait and leaves the second
     * empty. None for an empty portrait.
     */
    std::optional<int> portraitMemberIndex(int portrait) const;
    /** TSL: build the box the action bar's announcements and prompts show in. */
    void loadNoticeBox();
    /** Makes the line that tooltips show at once, over the combat line. */
    void loadTooltipMessage();
    /** A party portrait's tooltip: its member's name, vitality, Force, level and the experience its next level needs. */
    std::string portraitTooltip(const Creature &member) const;
    /** Gives portrait \p index the tooltip of \p member, when what it is made from has changed. */
    void updatePortraitTooltip(int index, const Creature &member);
    /** Shows, flashes or drops the pending status reports, once they are due (statusSummaryDue). */
    void updateStatusSummary(float dt);
    /**
     * Whether the minimap shows: with the Mini Map option on, outside the
     * minigames, while there is a map to show and the party's map isn't
     * disabled.
     */
    bool minimapShown() const;

    /** Whether a target column or a personal bar is chosen with a controller. */
    bool isActionMenuChosen() const {
        return _strip ? !_strip->isFirstChosen() : _select.chosenColumn() || _actionBar.chosenSlot();
    }
    void dropActionMenuChoice();
    /** Choose the target column or personal bar with entries before or after the chosen one; none is a place too. */
    void stepActionMenuChoice(bool previous);
    /** Take the chosen menu's entry; see useColumn and useSlot of the two. Whether one is chosen. */
    bool useChosenActionMenu(bool replacesOrders);
    void toggleCombat(bool enabled);
    /**
     * Clear All: the leader leaves combat mode and drops its actions, the
     * action bar its rejection, and the combat reticle swells anew.
     */
    void clearAllActions();
    /** Fade the shown timed combat-mode line, then bring back the idle line. */
    void updateCombatMessage(float dt);
    /** Bring back the idle line at once if a timed line shows. */
    void endTimedCombatMessage();
    /** Show the leader's queued orders and pending round entries in the action queue. */
    void refreshActionQueueItems() const;
    void updateTransitionPresentation();
    std::optional<TransitionPortal> currentTransitionCandidate() const;

    /** Draw each member's beneficial and harmful effect stacks over its portrait. */
    void renderEffectStacks();
    void renderMinimap();
};

} // namespace game

} // namespace reone
