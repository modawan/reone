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

#include "reone/gui/control/iconchain.h"

#include "reone/gui/control/scrollbar.h"

#include "reone/input/event.h"
#include "reone/scene/render/pass.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace gui {

static constexpr glm::vec3 kDarkItemColor {0.45f};
static constexpr glm::vec3 kSelectedItemColor {1.0f};

void IconChain::clearItems() {
    _items.clear();
    _itemIndexByTag.clear();
    _links.clear();
    _rowOffset = 0;
    clearFocusedItem();
}

void IconChain::addItem(Item item) {
    _itemIndexByTag.insert({item.tag, _items.size()});
    _items.push_back(std::move(item));
}

void IconChain::clearLinks() {
    _links.clear();
}

void IconChain::addLink(Link link) {
    _links.push_back(std::move(link));
}

void IconChain::setItemSelected(const std::string &tag, bool selected) {
    const int index = findItemIndex(tag);
    if (index != -1) {
        _items[index].selected = selected;
    }
}

void IconChain::setItemState(const std::string &tag, State state) {
    const int index = findItemIndex(tag);
    if (index != -1) {
        _items[index].state = state;
    }
}

void IconChain::focusItem(const std::string &tag) {
    const int index = findItemIndex(tag);
    if (index != -1) {
        stepFocus(index);
    }
}

const IconChain::Item *IconChain::focusedItem() const {
    if (_focusedItemIndex < 0 || _focusedItemIndex >= static_cast<int>(_items.size())) {
        return nullptr;
    }
    return &_items[_focusedItemIndex];
}

bool IconChain::handleMouseMotion(int x, int y) {
    return false;
}

bool IconChain::handleKeyDown(input::KeyCode key) {
    const Item *focused = focusedItem();
    if (!focused) {
        return false;
    }
    switch (key) {
    case input::KeyCode::Up:
    case input::KeyCode::Down: {
        const int rows = getMaxRow() + 1;
        const int row = (focused->row + (key == input::KeyCode::Down ? 1 : rows - 1)) % rows;
        for (int column = focused->column; column >= 0; --column) {
            const int index = getItemIndexAt(row, column);
            if (index != -1) {
                stepFocus(index);
                break;
            }
        }
        return true;
    }
    case input::KeyCode::Left:
    case input::KeyCode::Right: {
        const int index = getItemIndexAt(focused->row, focused->column + (key == input::KeyCode::Right ? 1 : -1));
        if (index != -1) {
            stepFocus(index);
        }
        return true;
    }
    case input::KeyCode::Return:
    case input::KeyCode::KeypadEnter:
        // Return chooses the focused icon, as a double click does.
        if (_onItemDoubleClick) {
            _onItemDoubleClick(focused->tag);
        }
        return true;
    default:
        return false;
    }
}

void IconChain::stepFocus(int index) {
    const int row = _items[index].row;
    const int visibleRows = getVisibleRowCount();
    if (row < _rowOffset) {
        _rowOffset = row;
    } else if (row >= _rowOffset + visibleRows) {
        _rowOffset = row - visibleRows + 1;
    }
    _focusedItemIndex = index;
    if (_onItemFocus) {
        _onItemFocus(_items[index].tag);
    }
}

// The wheel scrolls a row a step, as the scroll bar's arrows do; a chart
// takes it at either end too, as a list does.
bool IconChain::handleMouseWheel(int x, int y) {
    if (y == 0) {
        return false;
    }
    scrollBy(-y);
    return true;
}

bool IconChain::handleMouseDown(int x, int y) {
    auto scrollBar = ScrollBar::of(_scrollBar);
    if (scrollBar && scrollBar->pressIfOn(x, y, *this)) {
        _pressedItemIndex = -1;
        return true;
    }
    _focusBeforePress = _focusedItemIndex;
    _pressedItemIndex = getItemIndex(x, y);
    if (_pressedItemIndex != -1) {
        _focusEntered = _pressedItemIndex != _focusedItemIndex;
        _focusedItemIndex = _pressedItemIndex;
        if (_onItemFocus) {
            _onItemFocus(_items[_pressedItemIndex].tag);
        }
    }
    return false;
}

bool IconChain::takeFocusEntered() {
    const bool entered = _focusEntered;
    _focusEntered = false;
    return entered;
}

bool IconChain::handleMouseDrag(int x, int y) {
    auto scrollBar = ScrollBar::of(_scrollBar);
    return scrollBar && scrollBar->dragIfHeld(x, y, *this);
}

// The press has focused the item, so a release clicks nothing. The first
// click of a double click focuses the item and the second chooses it, so two
// quick clicks on neighbouring items choose neither.
bool IconChain::handleMouseUp(int x, int y, bool over, int clicks) {
    const int pressedItemIdx = _pressedItemIndex;
    _pressedItemIndex = -1;
    auto scrollBar = ScrollBar::of(_scrollBar);
    if (scrollBar && scrollBar->release()) {
        return false;
    }
    if (over && clicks > 1 && pressedItemIdx != -1 && pressedItemIdx == _focusBeforePress &&
        pressedItemIdx == _focusedItemIndex && getItemIndex(x, y) != -1 && _onItemDoubleClick) {
        _onItemDoubleClick(_items[pressedItemIdx].tag);
    }
    return false;
}

void IconChain::update(float dt) {
    Control::update(dt);
    if (!_visible) {
        return;
    }
    if (auto scrollBar = ScrollBar::of(_scrollBar)) {
        scrollBar->hold(*this);
    }
}

// A page is the rows shown; paging on stops at the last position.
void IconChain::scrollPage(bool next) {
    const int last = getScrollPositions() - 1;
    const int page = getScrollState().visibleValue;
    if (!next) {
        scrollToPosition(std::max(_rowOffset - page, 0));
    } else if (_rowOffset < last) {
        scrollToPosition(std::min(_rowOffset + page, last));
    }
}

void IconChain::scrollToPosition(int rowOffset) {
    if (rowOffset == _rowOffset) {
        return;
    }
    _rowOffset = rowOffset;
}

int IconChain::getScrollPositions() const {
    return std::max(getMaxRow() + 1 - getVisibleRowCount(), 0) + 1;
}

ScrollBar::ScrollState IconChain::getScrollState() const {
    ScrollBar::ScrollState state;
    state.maxValue = getScrollPositions();
    state.curValue = _rowOffset;
    state.visibleValue = std::min(getVisibleRowCount(), getMaxRow() + 1);
    return state;
}

void IconChain::render(const glm::ivec2 &screenSize,
                       const glm::ivec2 &offset,
                       IRenderPass &pass) {
    if (!_visible) {
        return;
    }

    // As a list's, the scroll bar is drawn first, whether or not every row
    // shows, then the chart's border, then its cells.
    if (_scrollBar) {
        if (auto scrollBar = ScrollBar::of(_scrollBar)) {
            scrollBar->setScrollState(getScrollState());
        }
        _scrollBar->render(screenSize, offset, pass);
    }
    Control::render(screenSize, offset, pass);

    // The cell backgrounds are drawn in their order, each run of one colour
    // together.
    if (_cellStyle.backgroundTexture) {
        std::vector<ImageQuad> run;
        glm::vec4 runColor {1.0f};
        for (auto &item : _items) {
            if (!hasValidPosition(item)) {
                continue;
            }
            Extent itemExtent(getItemExtent(item));
            if (!isItemVisible(itemExtent)) {
                continue;
            }
            glm::vec4 color = getCellBackgroundColor(item);
            if (!run.empty() && color != runColor) {
                pass.drawImages(_cellStyle.backgroundTexture.get(), run, runColor);
                run.clear();
            }
            runColor = color;
            run.push_back({{offset.x + itemExtent.left, offset.y + itemExtent.top},
                           {itemExtent.width, itemExtent.height}});
        }
        if (!run.empty()) {
            pass.drawImages(_cellStyle.backgroundTexture.get(), run, runColor);
        }
    }

    // The links' arrows are drawn together.
    if (_cellStyle.linkTexture) {
        std::vector<ImageQuad> arrows;
        for (auto &link : _links) {
            if (auto arrow = getLinkQuad(link, offset)) {
                arrows.push_back(*arrow);
            }
        }
        if (!arrows.empty()) {
            pass.drawImages(_cellStyle.linkTexture.get(), arrows, glm::vec4(1.0f));
        }
    }

    std::vector<std::pair<size_t, Extent>> cells;
    for (size_t i = 0; i < _items.size(); ++i) {
        const Item &item = _items[i];
        if (!hasValidPosition(item)) {
            continue;
        }
        Extent itemExtent(getItemExtent(item));
        if (isItemVisible(itemExtent)) {
            cells.emplace_back(i, itemExtent);
        }
    }
    auto renderIcon = [this, &offset, &pass](const Item &item, const Extent &itemExtent) {
        if (item.iconTexture) {
            Extent iconExtent(getItemIconExtent(itemExtent));
            pass.drawIcon(
                *item.iconTexture,
                {offset.x + iconExtent.left, offset.y + iconExtent.top},
                {iconExtent.width, iconExtent.height},
                getItemIconColor(item));
        }
    };
    const bool frameFirst = _cellStyle.drawItemBorderBeforeIcon;

    // Cells that may overlap draw their frame and icon a cell at a time.
    if (!cellsApart()) {
        for (const auto &[index, itemExtent] : cells) {
            const Item &item = _items[index];
            const BorderBatches frame {getCellFrame(item, static_cast<int>(index) == _focusedItemIndex, itemExtent, offset)};
            if (frameFirst) {
                drawBorderBatches(frame, pass);
            }
            renderIcon(item, itemExtent);
            if (!frameFirst) {
                drawBorderBatches(frame, pass);
            }
        }
        return;
    }

    // Otherwise every frame is drawn before or after every icon, the frames'
    // pieces of one art, colour and pulse together, corners, then edges,
    // then fills.
    if (!frameFirst) {
        for (const auto &[index, itemExtent] : cells) {
            renderIcon(_items[index], itemExtent);
        }
    }
    std::vector<ImageBatch> corners;
    std::vector<ImageBatch> edges;
    std::vector<ImageBatch> fills;
    for (const auto &[index, itemExtent] : cells) {
        BorderBatches frame {getCellFrame(_items[index], static_cast<int>(index) == _focusedItemIndex, itemExtent, offset)};
        addToBatches(corners, std::move(frame.corners));
        addToBatches(edges, std::move(frame.edges));
        addToBatches(fills, std::move(frame.fill));
    }
    for (const auto *batches : {&corners, &edges, &fills}) {
        for (const auto &batch : *batches) {
            drawImageBatch(batch, pass);
        }
    }
    if (frameFirst) {
        for (const auto &[index, itemExtent] : cells) {
            renderIcon(_items[index], itemExtent);
        }
    }
}

bool IconChain::cellsApart() const {
    if (getCellStepX() < _cellSize) {
        return false;
    }
    if (_rowOffsets.empty()) {
        return getCellStepY() >= _cellSize;
    }
    for (size_t row = 1; row < _rowOffsets.size(); ++row) {
        if (_rowOffsets[row] - _rowOffsets[row - 1] < _cellSize) {
            return false;
        }
    }
    return true;
}

void IconChain::addToBatches(std::vector<ImageBatch> &batches, ImageBatch batch) {
    if (batch.quads.empty()) {
        return;
    }
    for (auto &existing : batches) {
        if (existing.texture == batch.texture && existing.color == batch.color &&
            existing.sharpen == batch.sharpen && existing.frame == batch.frame) {
            existing.quads.insert(existing.quads.end(), batch.quads.begin(), batch.quads.end());
            return;
        }
    }
    batches.push_back(std::move(batch));
}

void IconChain::drawBorderBatches(const BorderBatches &batches, IRenderPass &pass) {
    drawImageBatch(batches.corners, pass);
    drawImageBatch(batches.edges, pass);
    drawImageBatch(batches.fill, pass);
}

// The chart's scroll arrows pulse, as a list's do.
void IconChain::setScrollBar(std::shared_ptr<Control> scrollBar) {
    _scrollBar = std::move(scrollBar);
    if (auto typed = ScrollBar::of(_scrollBar)) {
        typed->setArrowsPulsing(true);
    }
}

void IconChain::setColumnCount(int count) {
    _columnCount = count > 0 ? count : 0;
}

void IconChain::setCellSize(int size) {
    if (size > 0) {
        _cellSize = size;
    }
}

void IconChain::setCellSpacing(int x, int y) {
    _cellSpacing.x = x;
    _cellSpacing.y = y;
}

void IconChain::setCellOrigin(int x, int y) {
    _cellOrigin.x = x;
    _cellOrigin.y = y;
}

void IconChain::setCellStep(int x, int y) {
    _cellStep.x = x;
    _cellStep.y = y;
}

void IconChain::setRowOffsets(std::vector<int> offsets) {
    _rowOffsets = std::move(offsets);
}

void IconChain::setCellStyle(CellStyle style) {
    _cellStyle = std::move(style);
}

bool IconChain::hasValidPosition(const Item &item) const {
    if (_cellSize <= 0 || item.row < _rowOffset || item.column < 0) {
        return false;
    }
    if (!_rowOffsets.empty() &&
        item.row - _rowOffset >= static_cast<int>(_rowOffsets.size())) {
        return false;
    }
    return _columnCount == 0 || item.column < _columnCount;
}

bool IconChain::isItemVisible(const Extent &extent) const {
    int right = extent.left + extent.width;
    int bottom = extent.top + extent.height;
    int controlRight = _extent.left + _extent.width;
    int controlBottom = _extent.top + _extent.height;
    return extent.left >= _extent.left &&
           extent.top >= _extent.top &&
           right <= controlRight &&
           bottom <= controlBottom;
}

int IconChain::getVisibleRowCount() const {
    if (!_rowOffsets.empty()) {
        return static_cast<int>(_rowOffsets.size());
    }

    int rowStep = getCellStepY();
    if (_cellSize <= 0 || rowStep <= 0) {
        return 0;
    }
    int availableHeight = _extent.height - getCellOriginY();
    if (availableHeight < _cellSize) {
        return 0;
    }
    return 1 + (availableHeight - _cellSize) / rowStep;
}

int IconChain::getMaxRow() const {
    int maxRow = -1;
    for (auto &item : _items) {
        if (item.column >= 0 && (_columnCount == 0 || item.column < _columnCount)) {
            maxRow = std::max(maxRow, item.row);
        }
    }
    return maxRow;
}

int IconChain::getItemIndex(int x, int y) const {
    for (size_t i = 0; i < _items.size(); ++i) {
        const Item &item = _items[i];
        if (!hasValidPosition(item)) {
            continue;
        }

        Extent itemExtent(getItemExtent(item));
        if (isItemVisible(itemExtent) && itemExtent.contains(x, y)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int IconChain::getItemIndexAt(int row, int column) const {
    for (size_t i = 0; i < _items.size(); ++i) {
        if (_items[i].row == row && _items[i].column == column) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int IconChain::findItemIndex(const std::string &tag) const {
    auto found = _itemIndexByTag.find(tag);
    return found != _itemIndexByTag.end() ? static_cast<int>(found->second) : -1;
}

const IconChain::Item *IconChain::findItem(const std::string &tag) const {
    const int index = findItemIndex(tag);
    return index != -1 ? &_items[index] : nullptr;
}

void IconChain::clearFocusedItem() {
    if (_focusedItemIndex == -1) {
        return;
    }

    _focusedItemIndex = -1;
    if (_onItemFocusCleared) {
        _onItemFocusCleared();
    }
}

Control::Extent IconChain::getItemExtent(const Item &item) const {
    Extent extent;
    extent.left = _extent.left + getCellOriginX() + item.column * getCellStepX();
    int visibleRow = item.row - _rowOffset;
    extent.top = _extent.top + (_rowOffsets.empty()
                                     ? getCellOriginY() + visibleRow * getCellStepY()
                                     : _rowOffsets[visibleRow]);
    extent.width = _cellSize;
    extent.height = _cellSize;
    return extent;
}

Control::Extent IconChain::getItemIconExtent(const Extent &itemExtent) const {
    if (_cellStyle.iconSize <= 0 || _cellStyle.iconSize >= _cellSize) {
        return itemExtent;
    }

    Extent extent(itemExtent);
    extent.width = _cellStyle.iconSize;
    extent.height = _cellStyle.iconSize;
    extent.left += (_cellSize - extent.width) / 2;
    extent.top += (_cellSize - extent.height) / 2;
    return extent;
}

glm::vec3 IconChain::getItemBorderColor(const Item &item, bool focused) const {
    if (_cellStyle.borderColors) {
        if (item.selected) {
            return _cellStyle.borderColors->selected;
        }
        switch (item.state) {
        case State::Owned:
            return _cellStyle.borderColors->owned;
        case State::Selectable:
            return _cellStyle.borderColors->selectable;
        case State::Locked:
            return _cellStyle.borderColors->locked;
        }
    }
    if (item.selected) {
        return kSelectedItemColor;
    }
    if (focused && _hilight) {
        return _hilight->color;
    }
    if (item.state == State::Locked) {
        return kDarkItemColor;
    }
    if (item.state == State::Selectable && _hilight) {
        return _hilight->color;
    }
    return _border ? _border->color : glm::vec3(1.0f);
}

glm::vec4 IconChain::getItemIconColor(const Item &item) const {
    if (!isItemBright(item)) {
        return glm::vec4(kDarkItemColor, 1.0f);
    }
    return glm::vec4(1.0f);
}

std::optional<ImageQuad> IconChain::getLinkQuad(const Link &link, const glm::ivec2 &offset) const {
    auto source = findItem(link.sourceTag);
    auto target = findItem(link.targetTag);
    if (!source || !target ||
        source->row != target->row ||
        target->column != source->column + 1 ||
        !hasValidPosition(*source) ||
        !hasValidPosition(*target)) {
        return std::nullopt;
    }

    Extent sourceExtent(getItemExtent(*source));
    Extent targetExtent(getItemExtent(*target));
    if (!isItemVisible(sourceExtent) || !isItemVisible(targetExtent)) {
        return std::nullopt;
    }

    // Without a size of its own, the link's art is drawn at the chart's
    // frame scale, as the cells are laid out.
    glm::ivec2 linkSize = _cellStyle.linkSize;
    const glm::ivec2 artSize = frameArtSize(_cellStyle.linkTexture);
    if (linkSize.x <= 0) {
        linkSize.x = artSize.x;
    }
    if (linkSize.y <= 0) {
        linkSize.y = artSize.y;
    }

    int sourceRight = sourceExtent.left + sourceExtent.width;
    int gapWidth = targetExtent.left - sourceRight;
    int linkLeft = sourceRight + (gapWidth - linkSize.x) / 2;
    int linkTop = sourceExtent.top + (sourceExtent.height - linkSize.y) / 2;
    return ImageQuad {{offset.x + linkLeft, offset.y + linkTop}, linkSize};
}

std::optional<glm::vec3> IconChain::getFocusedBorderColor(const Item &item, bool focused) const {
    if (!focused || !_cellStyle.focusedBorderColors) {
        return std::nullopt;
    }

    if (item.selected) {
        return _cellStyle.focusedBorderColors->selected;
    }

    switch (item.state) {
    case State::Owned:
        return _cellStyle.focusedBorderColors->owned;
    case State::Selectable:
        return _cellStyle.focusedBorderColors->selectable;
    case State::Locked:
        return _cellStyle.focusedBorderColors->locked;
    }

    return std::nullopt;
}

bool IconChain::isItemBright(const Item &item) const {
    return item.state == State::Owned || item.selected;
}

glm::vec4 IconChain::getCellBackgroundColor(const Item &item) const {
    if (_cellStyle.dimLockedBackground && item.state == State::Locked && !isItemBright(item)) {
        return glm::vec4(kDarkItemColor, 1.0f);
    }
    return glm::vec4(1.0f);
}

int IconChain::getCellStepX() const {
    return _cellStep.x > 0 ? _cellStep.x : _cellSize + _cellSpacing.x;
}

int IconChain::getCellStepY() const {
    return _cellStep.y > 0 ? _cellStep.y : _cellSize + _cellSpacing.y;
}

int IconChain::getCellOriginX() const {
    return _cellOrigin.x >= 0 ? _cellOrigin.x : _padding;
}

int IconChain::getCellOriginY() const {
    return _cellOrigin.y >= 0 ? _cellOrigin.y : _padding;
}

Control::BorderBatches IconChain::getCellFrame(
    const Item &item,
    bool focused,
    const Extent &extent,
    const glm::ivec2 &offset) {

    // A node with a focused frame has that one frame only, which pulses.
    const auto focusedColor = getFocusedBorderColor(item, focused);
    std::shared_ptr<Border> border;
    if (focusedColor) {
        border = _cellStyle.itemBorder ? _cellStyle.itemBorder : _border;
    } else if (_cellStyle.drawItemBorder && (!_cellStyle.onlyDrawItemBorderWhenBright || isItemBright(item))) {
        border = _cellStyle.itemBorder   ? _cellStyle.itemBorder
                 : (focused && _hilight) ? _hilight
                                         : _border;
    }
    if (!border) {
        return {};
    }

    Extent originalExtent(_extent);
    _extent = extent;
    BorderBatches batches;
    if (focusedColor) {
        batches = borderBatches(
            *border,
            offset,
            {extent.width, extent.height},
            _cellStyle.drawItemBorderFill ? BorderRenderPart::All : BorderRenderPart::Frame,
            true,
            *focusedColor);
    } else {
        batches = borderBatches(
            *border,
            offset,
            {extent.width, extent.height},
            _cellStyle.drawItemBorderFill || !border->hasFill() ? BorderRenderPart::All : BorderRenderPart::Frame,
            false,
            getItemBorderColor(item, focused));
    }
    _extent = originalExtent;
    return batches;
}

} // namespace gui

} // namespace reone
