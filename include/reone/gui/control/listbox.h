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

#include "../control.h"
#include "imagebutton.h"
#include "scrollbar.h"

#include <functional>
#include <optional>

namespace reone {

namespace gui {

constexpr int kDefaultSlotCount = 6;

class ListBox : public Control, private ScrollBar::IScrollable {
public:
    enum class SelectionMode {
        /** The row under the pointer is selected and stays so when the pointer leaves the rows. */
        OnHover,
        OnClick
    };

    struct Item {
        std::string tag;
        std::string text;
        std::string iconText;
        std::shared_ptr<graphics::Texture> iconTexture;
        std::shared_ptr<graphics::Texture> iconFrame;
        std::optional<glm::vec3> textColor;
        /** The row's frames take this colour, selected or not. */
        std::optional<glm::vec3> frameColor;
        /** The opacity of the row's frames while the row is not selected. */
        std::optional<float> frameAlpha;
        /** The opacity of the row's icon frame while the row is not selected, in place of its frames'. */
        std::optional<float> iconFrameAlpha;
        /** The row's border colour, and its icon frame's, in place of the prototype's. */
        std::optional<glm::vec3> borderColor;
        /**
         * The row's hilight colour, and its icon frame's while hilighted, in
         * place of the prototype's, which has a hilight.
         */
        std::optional<glm::vec3> hilightColor;
        /** The colour of the text beside the row's icon, whether or not the row is selected. */
        std::optional<glm::vec3> iconTextColor;
        /** A row drawn through a toggle-button prototype shows this state. */
        std::optional<bool> on;
        /** A line of a block of text, which the pointer does not enter. */
        bool textLine {false};
        /**
         * A box drawn through the prototype at the row's right end, as a
         * second column, the row's own text keeping the rest less a gap: its
         * text, its width and the gap, in authored pixels, its border colour
         * in place of the prototype's, and whether its border pulses. The
         * box is never hilighted.
         */
        struct SideBox {
            std::string text;
            int width {0};
            int gap {0};
            std::optional<glm::vec3> borderColor;
            bool pulsing {false};
        };
        std::optional<SideBox> sideBox;

        std::vector<std::string> _textLines;
    };

    ListBox(
        IGUI &gui,
        scene::ISceneGraphs &sceneGraphs,
        graphics::GraphicsServices &graphicsSvc,
        resource::ResourceServices &resourceSvc) :
        Control(
            gui,
            ControlType::ListBox,
            sceneGraphs,
            graphicsSvc,
            resourceSvc) {

        _selectable = true;
        _takesKeyboardOnHover = true;
    }

    void clearItems();
    void addItem(Item &&item);
    /**
     * Change a row without rebuilding the list: its colours and side box. Its
     * text is not broken into lines again.
     */
    void updateItem(int index, const std::function<void(Item &)> &change) { change(_items.at(static_cast<size_t>(index))); }
    /** Change a row's on state without rebuilding the list. */
    void setItemOn(int index, bool on) { _items.at(static_cast<size_t>(index)).on = on; }
    /**
     * The row at \p index takes \p border as its border colour and \p text as
     * its text colour; none gives it the prototype's back.
     */
    void setItemColors(int index, std::optional<glm::vec3> border, std::optional<glm::vec3> text) {
        auto &item = _items.at(static_cast<size_t>(index));
        item.borderColor = border;
        item.textColor = text;
    }
    /** The row at \p index draws its frames in \p color; none gives them the prototype's colours back. */
    void setItemFrameColor(int index, std::optional<glm::vec3> color) {
        _items.at(static_cast<size_t>(index)).frameColor = color;
    }
    /**
     * A row's text, border and hilight take the prototype's colours again, and
     * its frames the prototype's opacity; its frame and icon text colours stay.
     */
    void clearItemColors(int index) {
        auto &item = _items.at(static_cast<size_t>(index));
        item.textColor.reset();
        item.borderColor.reset();
        item.hilightColor.reset();
        item.frameAlpha.reset();
        item.iconFrameAlpha.reset();
    }
    /**
     * Adds \p text as rows, one for each line, that the list draws as one
     * block of text: a single label holding every line, as tall as the
     * lines' block height (Control::textBlockHeight).
     *
     * The block is drawn in the room inside the list's border, less an
     * enabled scroll bar, and is clipped to it, the list's padding in from
     * the room's left. When the block and the padding fit, the block starts
     * the padding below the room's top, stretched by its share of the room
     * left over, and the prototype's alignment places the lines in it. When
     * they do not fit, the room shows as many whole lines as it holds
     * (Control::textLineAdvance), the block scrolls one line at a time, and
     * at the last position its bottom is the padding above the room's
     * bottom.
     */
    void addTextLinesAsItems(const std::string &text);

    void clearSelection();

    void load(const resource::generated::GUI_BASECONTROL &gui, bool protoItem) override;
    bool handleMouseMotion(int x, int y) override;
    bool handleMouseWheel(int x, int y) override;
    /**
     * A press on a drawn row or on the enabled scroll bar, shown whether or
     * not the rows fit, keeps the mouse with the list until the release; a
     * press elsewhere does nothing. A press on another row than the
     * selected one selects it, and in a list that selects on click chooses it.
     * On the scroll bar, an arrow scrolls a row as the wheel does, the track
     * before or after the thumb a page back or on (scrollPage), and the thumb
     * drags (ScrollBar::press).
     *
     * @return whether the list keeps the mouse
     */
    bool handleMouseDown(int x, int y) override;
    /**
     * While the list keeps the mouse it takes every move, so the pointer
     * moves onto nothing else; a dragged thumb scrolls the list to the
     * position it is dragged to.
     */
    bool handleMouseDrag(int x, int y) override;
    /**
     * The release after a press on a row, over the list, clicks the list
     * when it is on the pressed row of a list that selects on hover, or on
     * any row of a list that selects on click when it ends a double click; a
     * list with no row selected takes no click.
     */
    bool handleMouseUp(int x, int y, bool over, int clicks) override;
    /**
     * A click acts on the selected row: a list that selects on hover calls the
     * item-click handler, and a double click the item-double-click handler.
     */
    bool handleClick(int x, int y, int clicks = 1) override;
    /** While the list is shown, an arrow or the track of the scroll bar held pressed acts again (ScrollBar::hold). */
    void update(float dt) override;
    void render(const glm::ivec2 &screenSize, const glm::ivec2 &offset, scene::IRenderPass &pass) override;
    void stretch(float x, float y, int mask) override;
    /** Shows the list's own text and its rows in the variants of their fonts the GUI's font size now picks. */
    void resetFont() override;

    void setExtent(Extent extent) override;
    void setExtentHeight(int height) override;
    void setSelectionMode(SelectionMode mode);
    /**
     * In OnClick mode, a release over a row after a press on one clicks the
     * selected row, as button rows do; otherwise only a double click does.
     */
    void setClickOnRelease(bool click) { _clickOnRelease = click; }
    /** Selects the row, or none for an index out of range; the selected row is scrolled into view. */
    void setSelectedItemIndex(int index);
    /**
     * Moves the selection a row down or up, as the arrow keys do: with no row
     * selected either way selects the first row in view; past either end the
     * selection wraps round when the list loops, and stays otherwise. The
     * selected row is scrolled into view. A held key stops at a wrap: its
     * repeats move nothing until it is pressed again.
     *
     * @param next whether the selection moves down
     * @param repeat whether the key is held, repeating
     * @return whether a row was selected
     */
    bool selectAdjacentItem(bool next, bool repeat);
    /**
     * Moves the selection as selectAdjacentItem does, for an arrow key; in a
     * list that selects on click, the row it moves to is then chosen as a
     * click on it chooses it. A list whose rows are not interactive scrolls a
     * row instead, as the wheel does.
     *
     * @return whether a row was selected, or the rows scrolled
     */
    bool stepSelection(bool next, bool repeat);
    /**
     * Acts on the selected row as the click that activates it does: a list
     * that selects on hover calls the item-click handler, one that selects on
     * click the item-double-click handler.
     *
     * @return whether a row is selected
     */
    bool activateSelectedItem();
    /**
     * The list takes the keyboard, and its selected row is hilighted again.
     * With no row selected, its first row is selected silently and scrolled
     * into view, unless the rows are not interactive; in a list that selects
     * on click, the row is then chosen as a click on it chooses it.
     */
    void takeKeyboard();
    /**
     * The list loses the keyboard, or its hilight: its selected row is drawn
     * without its hilight until a row is selected again, the list takes the
     * keyboard or it gets the hilight back.
     */
    void loseKeyboard();
    /** The selected row, if any, is drawn with its hilight again (loseKeyboard). */
    void hilightSelection() { _selectionUnhilighted = false; }
    /**
     * Whether the list sounds at every move of an arrow key: Up with no row
     * selected sounds as Down does, and so does a scroll of rows that are
     * not interactive. Off unless set.
     */
    void setOwnSound(bool own) { _ownSound = own; }
    bool hasOwnSound() const { return _ownSound; }
    /**
     * Whether the pointer has moved the selection to another row since the
     * last call, a line of text excepted; the call clears it.
     */
    bool takeSelectionEntered();
    /** Whether a row the pointer can select, a line of text excepted, is drawn at the point. Control-space. */
    bool hasSelectableItemAt(int x, int y) const;
    /** Whether the rows take the pointer and keys; turning them on also ends scroll-only. */
    void setItemsInteractive(bool interactive);
    /**
     * Whether the rows only scroll: none takes the pointer or keys, and the
     * scroll bar steps one row at a time, its arrows showing while rows
     * remain before or after those drawn.
     */
    void setScrollOnly(bool scrollOnly);
    void setScrollBarEnabled(bool enabled);
    /** Whether each row is as high as its text. Off unless set. */
    void setProtoMatchContent(bool match);
    /**
     * Whether a row matched to its content (setProtoMatchContent) is as high
     * as its text's ideal height (Control::idealTextHeight) and its
     * prototype's hilight on both sides. Off unless set.
     */
    void setProtoMatchContentFramed(bool framed);
    /**
     * Whether a row as high as its text that is scrolled into view from below
     * the rows shown (scrollToItem), as selecting it does, is laid with its
     * bottom the padding above the room's bottom, those before it that fit
     * whole stacked above it. The rows are laid from the room's top again,
     * from the first whole row, when the list next scrolls or its selection
     * moves. Off unless set: the rows shown are laid from the room's top.
     */
    void setBottomAnchoring(bool anchoring) { _bottomAnchoring = anchoring; }
    /**
     * Whether a row the room's top or bottom edge cuts is drawn too, clipped
     * to the room; a press where it shows selects it, scrolling it into
     * view. Off unless set: only whole rows are drawn.
     */
    void setPartRowsDrawn(bool drawn) { _partRowsDrawn = drawn; }
    /**
     * Whether a selected row's text keeps the row's colour rather than
     * taking the colour a selected control's text takes. Off unless set.
     */
    void setSelectedTextKept(bool kept) { _selectedTextKept = kept; }
    /**
     * Sets the rows' height as authored, in place of the prototype's: the
     * rows are \p height tall at the list's density, now and after every
     * layout.
     */
    void setItemAuthoredHeight(int height);
    /** Sets the rows' authored height so that, as laid out now, they are \p height screen pixels tall. */
    void setItemHeight(int height);
    /**
     * Whether the enabled scroll bar is drawn; it takes the press either way.
     * Drawn unless set otherwise.
     */
    void setScrollBarDrawn(bool drawn) { _scrollBarDrawn = drawn; }
    void setRenderItemIconsForButtonProto(bool render);
    /**
     * Sets the font the text beside the rows' icons is named in, in place of
     * the prototype's; it shows the variant the GUI's font size picks.
     */
    void setIconTextFont(std::string baseFont);
    /** Sets the box the text beside the rows' icons is drawn in; without one it sits in the icon's lower right corner. */
    void setIconTextBox(IconTextBox box);
    /**
     * Sets whether the rows' icons are drawn centred in their squares, at
     * their size at the rows' density, rather than stretched over them.
     */
    void setIconsCentred(bool centred);
    /**
     * Sets whether the rows of an image-button prototype keep a square for
     * an icon at their left (ImageButton::setIconSquare). Kept unless set
     * otherwise.
     */
    void setIconSquares(bool squares);
    void scrollToBottom();
    /**
     * Scroll the least that brings row \p index into view: up to it when it
     * is above the visible rows, or down until it is the last visible row,
     * laid from the room's bottom in a list that anchors rows there
     * (setBottomAnchoring).
     */
    void scrollToItem(int index);
    /**
     * Whether a row's icon frame takes the GUI's pulsing alpha while the row
     * is hilighted, for a button prototype or an image-button one.
     */
    void setIconFrameHilightPulsing(bool pulsing);
    /**
     * Places the scroll bar against the side of the list it was authored on,
     * \p width wide, at most the list's width, and as high as the list. A
     * list without a scroll bar is left as it is.
     */
    void placeScrollBar(int width);

    /**
     * Draws underneath the list's own frame and rows. Lets a GUI repaint
     * artwork that its panel bakes in at the authored row pitch, which no
     * longer registers with the rows once they are laid out at a different
     * density.
     */
    using BackgroundRenderer = std::function<void(const ListBox &, const glm::ivec2 &offset, scene::IRenderPass &)>;
    void setBackgroundRenderer(BackgroundRenderer renderer) { _backgroundRenderer = std::move(renderer); }

    /**
     * Places a scroll bar inside a framed panel, against the edge it was
     * authored on. The frame art draws its line inside the extent rather than
     * on its boundary, so the bar is inset past the line by
     * kScrollBarEdgeInset authored pixels and held clear of the corner slices
     * vertically.
     */
    static void insetScrollBar(Control &scrollBar,
                               const Extent &panel,
                               int borderDimension,
                               bool leftSide,
                               float layoutScale);

    /**
     * Measured at 1024x768 against the 16-pixel TSL panel art: the frame line
     * occupies the outermost authored pixels of the extent, and this inset
     * leaves roughly two authored pixels of background between it and the bar.
     */
    static constexpr int kScrollBarEdgeInset = 5;

    /** The area the rows occupy, inside the frame. Control-space. */
    Extent itemsViewport() const;
    /**
     * The rows' room: the area inside the border of the list less an
     * enabled scroll bar on its side, as wide as the bar or, while the bar
     * keeps the width the list narrowed it to, as wide as it was at the
     * list's layout scale.
     */
    Extent getRowsArea() const;
    int visibleItemCount() const;
    /** Control-space rectangles of the rows shown, in order. */
    std::vector<Extent> visibleItemExtents() const;
    /** Row density relative to the authored layout. */
    float layoutScale() const { return _layoutScale; }

    /**
     * The width of a row: the list's width inside its frame and padding, less
     * the scroll bar while it is enabled.
     */
    int getItemWidth() const;
    int getItemCount() const;
    /** Whether the rows need more room than the list has, so that it scrolls. */
    bool isOverflowing() const { return _overflowing; }
    /** Whether Down leads no further: the last row is selected or, where the rows only scroll, in view; always so of an empty list. */
    bool isAtEnd() const;
    const Item &getItemAt(int index) const;
    int getItemOffset() const { return _itemOffset; }
    /**
     * Scrolls a list filled again back to \p offset, its offset before, but
     * no further than keeps the list full.
     */
    void restoreItemOffset(int offset);

    Control &protoItem() const { return *_protoItem; }
    /**
     * Takes \p list's prototype as this list's too. Each of the two places it
     * in its own room as it draws.
     */
    void shareProtoItem(ListBox &list);
    Control &scrollBar() const { return *_scrollBar; }
    std::shared_ptr<Control> scrollBarOrNull() const { return _scrollBar; }
    /** Whether the layout puts the scroll bar on the list's left. */
    bool hasLeftScrollBar() const { return _leftScrollBar; }
    int selectedItemIndex() const { return _selectedItemIndex; }

    // Event listeners

    void setOnItemClick(std::function<void(const std::string &)> fn) { _onItemClick = std::move(fn); }
    /**
     * Called with the row's index as another row is selected, by the pointer,
     * the keys or the code, or -1 as the selection is dropped by index.
     * Clearing the rows or the selection does not call it.
     */
    void setOnSelectedItemChanged(std::function<void(int)> fn) { _onSelectedItemChanged = std::move(fn); }
    /** Called as the pointer moves onto another drawn row of the list, or off the rows (-1). */
    void setOnPointedItemChanged(std::function<void(int)> fn) { _onPointedItemChanged = std::move(fn); }
    void setOnItemDoubleClick(std::function<void(const std::string &)> fn) { _onItemDoubleClick = std::move(fn); }

    // END Event listeners

private:
    class RowLook;

    /** The prototype as an image button; null when it is another type. */
    ImageButton *imageButtonProto() const;

    SelectionMode _selectionMode {SelectionMode::OnHover};
    bool _clickOnRelease {false};
    std::shared_ptr<Control> _protoItem;
    bool _iconFrameHilightPulsing {false};
    std::shared_ptr<Control> _scrollBar;
    std::vector<Item> _items;
    int _slotCount {0};
    int _itemOffset {0};
    int _selectedItemIndex {-1};
    /** The lines of a block of text, all its rows' in turn (see addTextLinesAsItems). */
    std::vector<std::string> _textBlockLines;
    /** The row the left button was pressed on, until the release; -1 for none. */
    int _pressedItemIndex {-1};
    /** The left button was pressed on a drawn row, and is not yet released. */
    bool _holdsRow {false};
    /** The selected row is drawn without its hilight, the list having lost the keyboard. */
    bool _selectionUnhilighted {false};
    /** The list sounds at every move of an arrow key (setOwnSound). */
    bool _ownSound {false};
    bool _itemsInteractive {true};
    bool _scrollOnly {false}; /**< the rows only scroll (see setScrollOnly) */
    bool _scrollBarEnabled {true};
    bool _leftScrollBar {false};     /**< authored side for the scroll bar */
    bool _looping {false};           /**< the selection wraps round past either end */
    bool _selectionEntered {false};  /**< the pointer moved the selection to another row */
    bool _protoMatchContent {false}; /**< proto item height must match its content */
    bool _scrollBarDrawn {true};     /**< see setScrollBarDrawn */
    bool _overflowing {false};       /**< the rows need more room than the list has */
    bool _renderItemIconsForButtonProto {false};
    bool _protoMatchContentFramed {false}; /**< see setProtoMatchContentFramed */
    bool _bottomAnchoring {false};         /**< see setBottomAnchoring */
    bool _partRowsDrawn {false};           /**< see setPartRowsDrawn */
    bool _selectedTextKept {false};        /**< see setSelectedTextKept */
    /** The row laid from the room's bottom (setBottomAnchoring); -1 while the rows are laid from its top. */
    int _anchoredItemIndex {-1};
    /** The font of the text beside the rows' icons drawn through a button prototype, as named; none for the prototype's. */
    std::string _iconTextBaseFont;
    /** That font in the variant the GUI's font size picks. */
    std::shared_ptr<graphics::Font> _iconTextFont;
    /** The box of the text beside the rows' icons drawn through a button prototype. */
    std::optional<IconTextBox> _iconTextBox;
    /** The rows' icons are drawn centred in their squares (setIconsCentred). */
    bool _iconsCentred {false};
    float _layoutScale {1.0f};
    /** What each row shown takes of the room left below the rows (getRowSpread). */
    float _rowSpread {0.0f};
    /** The rows grow by their share of the room left (rowsGrow). */
    bool _rowsGrow {true};
    /** The prototype is another list's too (shareProtoItem). */
    bool _protoShared {false};
    /** The width the list narrowed its scroll bar to the row density (stretch); -1 while it has not. */
    int _narrowedScrollBarWidth {-1};
    /** The scroll bar's width at the list's layout scale, which the rows leave it while it is narrowed; 0 before a stretch. */
    int _scrollBarRoom {0};
    /** The scale the scroll bar's frame and arrows are drawn at at that width. */
    float _scrollBarRoomScale {1.0f};
    /** The width the scroll bar's frame and arrows were last fitted to (fitScrollBarFrame); -1 for none. */
    int _fittedScrollBarWidth {-1};
    BackgroundRenderer _backgroundRenderer;

    // Event listeners

    std::function<void(const std::string &)> _onItemClick;
    std::function<void(const std::string &)> _onItemDoubleClick;
    std::function<void(int)> _onSelectedItemChanged;
    std::function<void(int)> _onPointedItemChanged;
    /** The drawn row the pointer was last on, or -1. */
    int _pointedItemIndex {-1};

    // END Event listeners

    void updateItemSlots();
    void updateItemsLayout();
    /** The prototype's authored height at the rows' density, as every layout gives it. */
    int scaledItemHeight() const;
    /** Picks the variant of the icon text's named font the GUI's font size picks (setIconTextFont). */
    void resolveIconTextFont();
    int getInnerHeight() const;
    /** How far below the prototype's place the first row shown is drawn: 0 unless the rows are laid from the room's bottom. */
    float getFirstRowY() const;
    /** A row's height and the padding, at the rows' density, before the rows share the room left. */
    float getItemPitch(const Item &item) const;
    /** The prototype's authored height and the padding, at the rows' density. */
    float getProtoPitch() const;
    /** How many rows of the prototype's height fit in the room, each its pitch (getProtoPitch). */
    int getEqualRowsShown() const;
    /** A row's pitch as the rows are laid out, its share of the room left included. */
    float getRowPitch(const Item &item) const;
    /**
     * The share of the room left below the rows the list holds that each
     * row takes, for rows of one height; none for rows as high as their text.
     */
    float getRowSpread() const;
    /**
     * Whether the rows grow by their share of the room left, rather than
     * only being spaced by it, as rows with icons are.
     */
    bool rowsGrow() const;
    /**
     * A row of height \p height and its share of the room left
     * (getRowSpread), for a row whose top is \p top: the part of the list
     * the row takes.
     */
    int getRowShare(int height, float top) const;
    /**
     * A row's drawn height, for a row whose top is \p top: its share, or for
     * a row with an icon (rowsGrow) only its own height.
     */
    int getRowHeight(const Item &item, float top) const;
    /** The height of the block of text the rows hold (see addTextLinesAsItems). */
    int getTextBlockHeight() const;
    /** The lines the rows of a block of text hold. */
    int getTextBlockLineCount() const;
    /** The room's height in the prototype's lines, unrounded; 0 for a prototype without a font. */
    float getTextBlockLinesShown() const;
    /**
     * How many positions a block of text taller than the room scrolls
     * through: one more than the number of its lines that do not fit in the
     * room as whole lines. It can be less than one when only the padding
     * makes the block overflow.
     */
    int getTextBlockPositions() const;
    /** Draws the rows' block of text as one label, clipped inside the border. */
    void renderTextBlock(const glm::ivec2 &screenSize, const glm::ivec2 &offset, scene::IRenderPass &pass);
    /** Draws the scroll bar, when the list has one it shows; before the list's border and rows. */
    void renderScrollBar(const glm::ivec2 &screenSize, const glm::ivec2 &offset, scene::IRenderPass &pass);
    /**
     * Draws the scroll bar's frame and arrows at the scale of its width: the
     * row density while the list keeps it narrowed, and for a width set
     * since, that width's share of the width the layout gives it.
     */
    void fitScrollBarFrame();
    int getItemHeight(const Item &item) const;
    int getItemTextWidth() const;
    /**
     * The prototype takes the first row's place: the padding in from the
     * room's left and top, a row wide (getItemWidth).
     */
    void matchProtoToRows();
    /**
     * The prototype's place for the list's first row: where it is, or for a
     * prototype two lists share, the place matchProtoToRows gives it here.
     */
    Extent getFirstRowPlace() const;
    /** The first row's place in the room, the prototype's height kept (matchProtoToRows). */
    Extent getFirstRowPlaceInRoom() const;
    /** The drawn row whose share of the list holds the point, or -1. Control-space. */
    int getDrawnItemIndex(int x, int y) const;
    /** The drawn row a press at the point acts on, a line of text excepted, or -1. Control-space. */
    int getPressableItemIndex(int x, int y) const;
    /** The pointer selects the row at \p index, which isn't a line of text. */
    void selectByPointer(int index);
    /** The row at \p index, or none for -1, becomes the selected one, hilighted. */
    void selectItem(int index);
    /** Whether the rows are the lines of one block of text. */
    bool isTextBlock() const;
    /**
     * The positions the list scrolls through: the rows beyond those shown,
     * and one; for a block of text, its positions, at least one.
     */
    int getScrollPositions() const override;
    /**
     * The values the scroll bar shows. Rows: the positions, the first row
     * shown and the rows shown. A block of text taller than the list: in
     * pixels, the height it overruns the room by and one, the share of that
     * it is scrolled by (all of it at the last position), and the room's
     * height.
     */
    ScrollBar::ScrollState getScrollState() const override;
    /** The position the list is scrolled to: the first row shown, or the line units a block of text is scrolled by. */
    int getScrollPosition() const override { return _itemOffset; }
    /** Shows the rows, or the block of text, from the position on. */
    void scrollToPosition(int position) override;
    /** The scroll bar shows the list as it is scrolled now. */
    void updateScrollBarState();
    /**
     * Scrolls a page back or on. A block of text pages by the lines shown,
     * other lists by the scroll bar's visible value, not past the last
     * position.
     */
    void scrollPage(bool next) override;
    bool shouldRenderItemIconsForButtonProto() const;
    void renderItemWithButtonProtoIcon(
        const glm::ivec2 &screenSize,
        const glm::ivec2 &offset,
        const Item &item,
        scene::IRenderPass &pass);
    /** The width a row's side box and its gap take from the row's text; 0 without one. */
    int sideBoxRoom(const Item &item) const;
    /** A width in the prototype's authored pixels, at the width the prototype is drawn at. */
    int scaledProtoWidth(int authoredWidth) const;
    /** Draws a row's side box through the prototype, at the right end of the row's extent \p row. */
    void renderSideBox(
        const glm::ivec2 &screenSize,
        const glm::ivec2 &offset,
        const Control::Extent &row,
        const Item::SideBox &box,
        scene::IRenderPass &pass);
};

} // namespace gui

} // namespace reone
