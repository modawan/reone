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
#include <map>
#include <optional>

#include "reone/graphics/font.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/texture.h"
#include "reone/gui/control.h"
#include "reone/input/event.h"

#include "../contextaction.h"
#include "../types.h"

#include "actionslot.h"

namespace reone {

namespace game {

struct ServicesView;

class Game;
class Object;

class SelectionOverlay {
    friend class TestGameModule;

public:
    SelectionOverlay(
        Game &game,
        ServicesView &services);

    /** The target menu's columns. */
    static constexpr int kNumActionSlots = 3;

    /** A target menu column's controls in the HUD's layout. */
    struct ColumnControls {
        /** The column's frame (BTN_TARGETn). */
        std::shared_ptr<gui::Control> frame;
        /** The arrow to the previous entry (BTN_TARGETUPn). */
        std::shared_ptr<gui::Control> previous;
        /** The arrow to the next entry (BTN_TARGETDOWNn). */
        std::shared_ptr<gui::Control> next;
        /** The entry's icon (LBL_TARGETn). */
        std::shared_ptr<gui::Control> icon;
    };

    /** The HUD's controls the target menu takes its look and bounds from. */
    struct LayoutControls {
        /** Its edges bound where the hover reticle may show (LBL_ARROW_MARGIN). */
        std::shared_ptr<gui::Control> arrowMargin;
        /** The name's width, font, scale and colour (LBL_NAME). */
        std::shared_ptr<gui::Control> name;
        /** The art behind the name (LBL_NAMEBG). */
        std::shared_ptr<gui::Control> nameBackground;
        /** The health bar's size and the gaps around it (PB_HEALTH). */
        std::shared_ptr<gui::Control> healthBar;
        /** Its fill backs the health bar (LBL_HEALTHBG). */
        std::shared_ptr<gui::Control> healthBackground;
        /** The menu stands below its bottom (LBL_MENUBG). */
        std::shared_ptr<gui::Control> menuBackground;
        /** The menu stands above its top (TB_PAUSE). */
        std::shared_ptr<gui::Control> pauseButton;
    };

    /**
     * The target menu takes its look and bounds from \p controls. Its
     * columns stand as \p columns do in the HUD's layout; without all of
     * them, as 35-unit frames 3 apart.
     */
    void init(const LayoutControls &controls, const std::array<ColumnControls, kNumActionSlots> &columns = {});

    bool handle(const input::Event &event);
    /** Drop the pointer's hover of a target menu column, as when it moves off the menu. */
    void clearHover();
    /** The combat reticle swells again on the selected target the next time it shows. */
    void restartCombatSwell() { _combatSwell.reset(); }
    /** Sets each column to the entry that of \p other is set to, and goes on with its combat reticle's swell. */
    void continueFrom(const SelectionOverlay &other) {
        _selections = other._selections;
        _combatSwell = other._combatSwell;
        _swellTargetId = other._swellTargetId;
    }
    /** What clears all the leader's actions, which an entry clicked with the alternate actions key held does first. */
    void setOnClearAll(std::function<void()> clearAll) { _clearAll = std::move(clearAll); }
    /** What tells whether one of the HUD's own controls takes the pointer at a screen point, before the menu. */
    void setHudHoldsPointer(std::function<bool(int, int)> holds) { _hudHoldsPointer = std::move(holds); }
    /**
     * Take the entry column \p index shows, as a click on its icon does, or
     * in place of all the leader was to do (Game::replaceOrders).
     *
     * @return whether the entry was taken, rather than missing or refused
     */
    bool useColumn(int index, bool replacesOrders = false);
    /** Order an attack on the target, as its entry in the menu does, when the target is a hostile creature. */
    void queueAttack();
    /**
     * An arrow on column \p index: steps it to its previous or next entry,
     * then autopauses if the options ask and brings the action menu's
     * tutorial, whether or not it stepped.
     */
    void turnColumn(int index, bool previous);
    /** Column \p index shows and has an entry to take. */
    bool offersEntry(int index) const;
    /** The menu shows for a hostile creature. */
    bool isForHostileCreature() const;
    /**
     * The column chosen with a controller, which shows as one pointed at
     * does. It is dropped once it has no entries, or the target is of a kind
     * whose columns are set apart (SelectionGroup).
     */
    std::optional<int> chosenColumn() const { return _chosenColumn; }
    void setChosenColumn(std::optional<int> index) { _chosenColumn = index; }
    /**
     * Whether the menu is drawn by its target, and takes the pointer there.
     * Without it the reticles alone are, and another part of the interface
     * shows the target and what the columns offer.
     */
    void setMenuShown(bool shown) { _menuShown = shown; }
    /** The target the menu is for; none while none shows. */
    const std::shared_ptr<Object> &target() const { return _selectedObject; }
    bool isTargetHostile() const { return _selectedHostile; }
    /** What the menu's title says of the target; empty without one. */
    const std::string &title() const { return _title; }
    /** Whether the target menu's columns are offered, and shown where the menu is. */
    bool columnsShown() const;
    /** What column \p index offers, while the columns are. */
    const ActionSlot &column(int index) const { return _actionSlots[index]; }
    /** Sets column \p index to its entry at \p entry, silently. */
    void selectEntry(int index, size_t entry);
    /** The name of an entry of a column. */
    std::string entryName(const ContextAction &entry) const;
    /**
     * Step column \p index to its next entry, as its down arrow does but for
     * the autopause, the tutorial and the end of the choice of a party
     * member to use an item on.
     */
    void stepColumn(int index);
    void update(float dt);
    /** Draw the reticles and the target menu, whose icons all grey while \p leaderDown. */
    void render(bool leaderDown);
    /**
     * The part of the target menu at the screen point: the action columns,
     * the target's name or health bar, or none. The columns count as one
     * block, the gaps between them and the strip up to the health bar
     * included; so do the name and health bar, with the gap between them.
     */
    TargetMenuPart partAt(float x, float y) const;
    /**
     * Whether one of the target menu's controls lies at the screen point: a
     * column, or the target's name or health bar. The gaps of the columns'
     * block are none.
     */
    bool controlAt(float x, float y) const;

private:
    enum class ActionBand {
        None,
        Previous,
        Icon,
        Next
    };

    /** Targets that share a column memory. */
    enum class SelectionGroup {
        HostileCreature,
        OtherCreatureOrFixture,
        DoorOrContainer,
        Mine,
        None
    };

    /** A column's parts in layout units, from the columns' top left: left, top, width, height. */
    struct ColumnLayout {
        glm::ivec4 frame {0};
        glm::ivec4 previous {0};
        glm::ivec4 next {0};
        glm::ivec4 icon {0};
    };

    Game &_game;
    ServicesView &_services;

    std::shared_ptr<graphics::Texture> _friendlyReticle;
    std::shared_ptr<graphics::Texture> _friendlyReticle2;
    std::shared_ptr<graphics::Texture> _hostileReticle;
    std::shared_ptr<graphics::Texture> _hostileReticle2;
    std::shared_ptr<graphics::Texture> _friendlyScroll;
    std::shared_ptr<graphics::Texture> _hostileScroll;
    std::shared_ptr<graphics::Texture> _hilightedScroll;
    std::shared_ptr<graphics::Texture> _actionArrow;
    std::shared_ptr<graphics::Texture> _hilightedActionArrow;
    std::shared_ptr<graphics::Texture> _friendBar;
    std::shared_ptr<graphics::Texture> _enemyBar;
    std::shared_ptr<graphics::Texture> _poisonBar;
    /** The HUD control whose edges bound where the hover reticle shows. */
    std::shared_ptr<gui::Control> _arrowMargin;
    /** The HUD control whose fill backs the health bar. */
    std::shared_ptr<gui::Control> _healthBackground;
    std::array<ColumnLayout, kNumActionSlots> _columns;
    /** The columns' width and height in layout units. */
    glm::ivec2 _columnsSize {0};
    std::shared_ptr<Object> _hilightedObject;
    std::shared_ptr<Object> _selectedObject;
    std::vector<ActionSlot> _actionSlots;
    glm::vec3 _hilightedScreenCoords {0.0f};
    glm::vec3 _selectedScreenCoords {0.0f};
    /** Where the action menu of the selected object stands on screen. */
    glm::vec3 _menuScreenCoords {0.0f};
    /** Where the pointer was when it was last judged on the menu or off it. */
    glm::ivec2 _menuPointer {-1};
    /**
     * Whether the pointer is on the menu, judged when the pointer moves,
     * presses or turns the wheel; a menu moving under a still pointer is not
     * taken to be pointed at.
     */
    bool _pointerOnMenu {false};
    /** The object the action menu last stood over. */
    uint32_t _menuObjectId {0};
    /**
     * How much longer the action menu stays where it is after the pointer
     * left it; it runs out every frame, whatever is selected.
     */
    float _menuHoldSeconds {0.0f};
    int _reticleHeight {0};
    /** The hover reticle's size in pixels, by the object's distance from the leader. */
    int _hilightedReticleSize {0};
    int _selectedActionSlot {-1};
    std::optional<int> _chosenColumn;
    bool _menuShown {true};
    ActionBand _hilightedActionBand {ActionBand::None};
    bool _hilightedHostile {false};
    /**
     * Whether the selected target is a creature shown and offered as hostile:
     * one hostile to the leader, or any while the dead-target hold runs.
     */
    bool _selectedHostile {false};
    bool _hasActions {false};
    /** The group of the selected target, whose entries the columns show. */
    SelectionGroup _selectionGroup {SelectionGroup::None};
    /**
     * For each group of targets, the entry each column is set to. While a
     * column does not offer its entry, it shows its first.
     */
    std::map<SelectionGroup, std::array<std::optional<EntryIdentity>, kNumActionSlots>> _selections;
    ActionMenuFeedback _feedback;
    std::function<void()> _clearAll;
    std::function<bool(int, int)> _hudHoldsPointer;
    /** The wheel's turns over a slot, gathered into whole steps. */
    input::WheelSteps _wheelSteps;
    /** The slot the wheel's turns were gathered over. */
    int _wheelSlot {-1};
    /** The HUD's controls the menu takes its look and bounds from (LayoutControls). */
    std::shared_ptr<gui::Control> _nameControl;
    std::shared_ptr<gui::Control> _nameBackgroundControl;
    std::shared_ptr<gui::Control> _healthBarControl;
    std::shared_ptr<gui::Control> _menuBackgroundControl;
    std::shared_ptr<gui::Control> _pauseButtonControl;
    std::shared_ptr<graphics::Texture> _combatReticle;
    std::shared_ptr<graphics::Texture> _friendlyArrow;
    std::shared_ptr<graphics::Texture> _hostileArrow;
    /** The columns' top in the layout, in layout units; none without the layout's columns. */
    std::optional<int> _columnsTop;
    /** Whether the selected target is behind the camera. */
    bool _selectedBehind {false};
    /** The selected reticle's size in pixels, by the target's distance from the leader. */
    int _selectedReticleSize {0};
    /**
     * The seconds left of the combat reticle's swell on a new hostile target
     * in combat; none until it starts for the target.
     */
    std::optional<float> _combatSwell;
    /** The target the combat reticle last swelled for. */
    uint32_t _swellTargetId {0};
    /** How far the menu is moved to stand inside its bounds. */
    glm::vec2 _menuOffset {0.0f};
    /** Whether the menu holds its place this frame, the pointer on it or just off it. */
    bool _menuHeld {false};
    /** The title bar's text this frame; empty for no bar (refreshTitle). */
    std::string _title;
    /** The title bar's text broken into the lines it is drawn in (refreshTitle). */
    std::vector<std::string> _titleLines;

    /** Gives the leader the order \p entry stands for; see useColumn. */
    bool takeEntry(ContextAction &entry, bool replacesOrders);
    bool handleMouseMotion(const input::MouseMotionEvent &event);
    /** The part of the menu the pointer reaches at the screen point: none where a HUD control takes it. */
    TargetMenuPart pointedPartAt(int x, int y) const;
    /** Judges whether the pointer, at \p pointer, is on the menu. */
    void pointMenuAt(const glm::ivec2 &pointer);
    /** Hovers the column at the screen point, if any; whether there is one. */
    bool hoverAt(float x, float y);
    bool handleMouseButtonDown(const input::MouseButtonEvent &event);
    bool handleMouseWheel(const input::MouseWheelEvent &event);

    void renderReticle(graphics::Texture &texture, const glm::vec3 &screenCoords, float width, float height, float alpha);
    /**
     * Places the selected object's action menu. While the pointer is on the
     * menu, and for half a second after it leaves (_menuHoldSeconds), the
     * menu stays where it is; for another object only while the pointer is
     * on it.
     */
    void updateMenuScreenCoords(const Object &object, const glm::mat4 &projection, const glm::mat4 &view);
    void renderTitleBar();
    /**
     * What the title bar says: the object's feedback, the menu's error, the
     * entry of the column under the pointer or else of the chosen one, or its
     * name; empty for no bar.
     */
    std::string titleText() const;
    /** The name of the entry the column under the pointer shows, or else the chosen one; empty for none. */
    std::string hoveredEntryName() const;
    /** The font of the layout's name, in the variant the GUI shows; none without one. */
    graphics::Font *titleFont() const;
    /** The scale of the title bar's text, the layout name's. */
    float titleFontScale() const;
    /** Where the title bar stands on screen: left, top, width and height. */
    glm::vec4 titleBarRect() const;
    /** Where the health bar stands on screen, at its full width: left, top, width and height. */
    glm::vec4 healthBarRect() const;
    /** The name the title bar gives \p object. */
    std::string nameLabel(const Object &object) const;
    void renderHealthBar();
    void renderActionBar(bool leaderDown);

    void renderActionFrame(int index);
    /** Draws every column's arrows, those of one art together. */
    void renderActionArrows();
    /**
     * Where column \p index's arrow to its previous or next entry goes, on
     * whole pixels, and how its art is mapped.
     */
    graphics::ImageQuad actionArrowQuad(int index, bool previous) const;
    void renderActionIcon(int index, bool leaderDown);

    void layOutColumns(const std::array<ColumnControls, kNumActionSlots> &columns);
    /** Where a part of a column stands on screen: left, top, width, height. */
    glm::vec4 getColumnScreenRect(const glm::ivec4 &part) const;
    /**
     * Where a part of a column is drawn: its screen rectangle on whole
     * pixels, the menu's origin rounded once and the part's edges from it.
     */
    glm::ivec4 getColumnPixelRect(const glm::ivec4 &part) const;
    /** Where column \p index stands on screen: its frame, arrows and icon together. */
    glm::vec4 getColumnScreenBounds(int index) const;
    /** The part of column \p index under the point, None between its parts. */
    ActionBand getColumnBand(int index, float x, float y) const;
    /** The width of the target's name on screen: the layout's name. */
    float titleWidth() const;
    /** The title's lines, broken to the name's width. */
    std::vector<std::string> titleLines(const std::string &title) const;
    /** Works out the title bar's text and its lines for the frame (_title, _titleLines). */
    void refreshTitle();
    /** Where the menu may stand on screen: left, top, width and height. */
    glm::vec4 menuBounds() const;
    /** The menu's name, health bar and columns together, where they stand before _menuOffset moves them. */
    glm::vec4 menuBlockRect() const;
    /** Moves the menu inside its bounds, or for a target behind the camera to the side of them it lies on. */
    void placeMenu();
    /** Draws the selected target's reticle, or an arrow at the margin's edge pointing toward the target. */
    void renderSelectedReticle();

    bool getActionScreenCoords(int index, float &x, float &y) const;
    float layoutScale() const;
    glm::vec3 getColorFromSelectedObject() const;
};

} // namespace game

} // namespace reone
