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

#include "reone/game/gui/chargen/iconselection.h"

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/textures.h"

#include <algorithm>
#include <cmath>

using namespace reone::graphics;
using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kIconCellSize = 40;
static constexpr int kIconSize = 32;
static constexpr int kArrowSize = 32;
static constexpr int kK1VisibleRows = 5;
/** The room kept between the scroll bar and a column that would touch it. */
static constexpr int kScrollBarGap = 4;
static constexpr int kTSLVisibleRows = 7;
static constexpr char kK1CellFill[] = "lbl_indent";
static constexpr char kK1Arrow[] = "lbl_skarr";
static constexpr char kK1CellBorderCorner[] = "border2d";
static constexpr char kK1CellBorderEdge[] = "border1d";
static constexpr int kK1CellBorderDimension = 8;
/** The frame of an owned node in KotOR's charts, a dimmed green. */
static constexpr glm::vec3 kK1OwnedBorderColor = 0.7f * kColorGreen;
/** The frame of a node out of reach in both titles' charts. */
static constexpr glm::vec3 kLockedBorderColor {0.698039f, 0.0f, 0.0f};
static constexpr char kTSLArrow[] = "uibit_abi_arrow";

static int scalePixels(int pixels, float scale) {
    return std::max(1, static_cast<int>(std::lround(pixels * scale)));
}

std::shared_ptr<IconChain> addIconSelectionChain(
    IGUI &gui,
    Game &game,
    ServicesView &services,
    std::string tag,
    ListBox &sourceList,
    const glm::vec3 &hilightColor,
    IconSelectionCallbacks callbacks,
    IconChainLook look) {

    auto chainControl = std::shared_ptr<Control>(gui.newControl(ControlType::IconChain, std::move(tag)));
    auto chain = std::static_pointer_cast<IconChain>(chainControl);
    chain->setExtent(sourceList.extent());
    chain->setPadding(sourceList.padding());
    chain->setBorder(sourceList.border());
    if (!game.isTSL()) {
        chain->setHilight(sourceList.border());
        chain->setHilightColor(hilightColor);
    }
    float layoutScale = gui.scale();
    auto scrollBar = sourceList.scrollBarOrNull();
    if (scrollBar) {
        // Restretch the bar to the grid panel's plain GUI scale, then slim
        // its width to the shared density unit: the grid cells stay at full
        // scale, but a full-width bar reads heavier than every other bar
        // once lists and prose draw at their reduced scales. Its frame and
        // arrows slim with it, leaving the thumb its room.
        scrollBar->stretch(layoutScale, layoutScale);
        scrollBar->setPresentationScale(layoutScale * gui.listScale(), layoutScale);
        auto scrollBarExtent = scrollBar->extent();
        scrollBarExtent.width = scalePixels(
            scrollBar->authoredExtent().width, layoutScale * gui.listScale());
        scrollBar->setExtent(std::move(scrollBarExtent));
        ListBox::insetScrollBar(
            *scrollBar,
            chain->extent(),
            chain->border().dimension,
            sourceList.hasLeftScrollBar(),
            layoutScale);
    }
    int cellSize = scalePixels(kIconCellSize, layoutScale);
    chain->setCellSize(cellSize);
    auto &listExtent = sourceList.extent();
    // The cells keep to the place the layout gives the prototype, which the
    // list's own rows no longer take.
    const auto &authoredList = sourceList.authoredExtent();
    const auto &authoredProto = sourceList.protoItem().authoredExtent();
    int protoLeft = static_cast<int>(authoredProto.left * layoutScale) - static_cast<int>(authoredList.left * layoutScale);
    int protoWidth = static_cast<int>(authoredProto.width * layoutScale);
    int contentInsetY = static_cast<int>(authoredProto.top * layoutScale) - static_cast<int>(authoredList.top * layoutScale);
    int originY = contentInsetY;
    int rowStep = sourceList.protoItem().extent().height;
    if (!game.isTSL()) {
        // As many of the rows as fit, at most five, spread with equal gaps;
        // the rows never overlap.
        int contentHeight = listExtent.height - 2 * contentInsetY;
        int visibleRows = std::clamp(contentHeight / cellSize, 1, kK1VisibleRows);
        int remainingHeight = std::max(0, contentHeight - visibleRows * cellSize);
        int gapCount = visibleRows + 1;
        int rowGap = (remainingHeight + gapCount / 2) / gapCount;
        originY += rowGap;
        rowStep = cellSize + rowGap;
    } else {
        int fillInsetY = sourceList.border().dimension;
        int fillHeight = listExtent.height - 2 * fillInsetY;
        int rowRange = fillHeight - cellSize;
        int gapCount = kTSLVisibleRows - 1;
        std::vector<int> rowOffsets;
        rowOffsets.reserve(kTSLVisibleRows);
        for (int row = 0; row < kTSLVisibleRows; ++row) {
            rowOffsets.push_back(
                fillInsetY + (row * rowRange + gapCount / 2) / gapCount);
        }
        chain->setRowOffsets(std::move(rowOffsets));
    }
    int cellOriginX = protoLeft;
    int cellRangeX = protoWidth - cellSize;
    if (scrollBar) {
        // The square cells keep clear of the scroll bar on whichever side
        // it stands, the columns spread over the room left beside it.
        int scrollBarLeft = scrollBar->extent().left - listExtent.left;
        int scrollBarRight = scrollBarLeft + scrollBar->extent().width;
        int gap = scalePixels(kScrollBarGap, layoutScale);
        if (sourceList.hasLeftScrollBar()) {
            int contentRight = cellOriginX + cellRangeX + cellSize;
            cellOriginX = std::max(cellOriginX, scrollBarRight + gap);
            cellRangeX = std::max(0, contentRight - cellOriginX - cellSize);
        } else {
            cellRangeX = std::max(0, std::min(cellRangeX, scrollBarLeft - gap - cellOriginX - cellSize));
        }
    }
    chain->setCellOrigin(cellOriginX, originY);
    chain->setCellStep(
        cellRangeX / (kIconSelectionColumnCount - 1),
        rowStep);

    IconChain::CellStyle cellStyle;
    if (!game.isTSL()) {
        cellStyle.backgroundTexture = services.resource.textures.get(kK1CellFill, TextureUsage::GUI);
        cellStyle.linkTexture = services.resource.textures.get(kK1Arrow, TextureUsage::GUI);
        int arrowSize = scalePixels(kArrowSize, layoutScale);
        cellStyle.linkSize = {arrowSize, arrowSize};
        cellStyle.itemBorder = std::make_shared<Control::Border>();
        // The frame's pieces are named, so missing art still draws.
        cellStyle.itemBorder->corner = services.resource.textures.get(kK1CellBorderCorner, TextureUsage::GUI);
        cellStyle.itemBorder->cornerMissing = !cellStyle.itemBorder->corner;
        cellStyle.itemBorder->edge = services.resource.textures.get(kK1CellBorderEdge, TextureUsage::GUI);
        cellStyle.itemBorder->edgeMissing = !cellStyle.itemBorder->edge;
        cellStyle.itemBorder->dimension = scalePixels(kK1CellBorderDimension, layoutScale);
        cellStyle.borderColors = std::make_shared<IconChain::CellStyle::BorderColors>();
        cellStyle.borderColors->owned = kK1OwnedBorderColor;
        cellStyle.borderColors->selected = kColorGreen;
        cellStyle.focusedBorderColors = std::make_shared<IconChain::CellStyle::FocusedBorderColors>();
        cellStyle.focusedBorderColors->locked = kLockedBorderColor;
        cellStyle.focusedBorderColors->selectable = kColorYellow;
        cellStyle.focusedBorderColors->owned = kColorGreen;
        cellStyle.focusedBorderColors->selected = kColorGreen;
        cellStyle.onlyDrawItemBorderWhenBright = true;
    } else {
        cellStyle.linkTexture = services.resource.textures.get(kTSLArrow, TextureUsage::GUI);
        int arrowSize = scalePixels(kArrowSize, layoutScale);
        cellStyle.linkSize = {arrowSize, arrowSize};
        cellStyle.borderColors = std::make_shared<IconChain::CellStyle::BorderColors>();
        cellStyle.borderColors->locked = kLockedBorderColor;
        cellStyle.borderColors->selectable = kTSLColorNewGreen;
        cellStyle.borderColors->owned = kTSLColorNewText;
        cellStyle.borderColors->selected = kColorWhite;
        cellStyle.focusedBorderColors = std::make_shared<IconChain::CellStyle::FocusedBorderColors>();
        cellStyle.focusedBorderColors->locked = kLockedBorderColor;
        cellStyle.focusedBorderColors->selectable = kTSLColorNewGreen;
        cellStyle.focusedBorderColors->owned = kTSLColorNewText;
        cellStyle.focusedBorderColors->selected = kColorWhite;
    }
    if (look == IconChainLook::Owned) {
        // KotOR frames only the chosen node, TSL every node in green.
        if (!game.isTSL()) {
            cellStyle.drawItemBorder = false;
            cellStyle.focusedBorderColors->owned = kColorYellow;
        } else {
            cellStyle.borderColors->owned = kTSLColorNewGreen;
            cellStyle.focusedBorderColors->owned = kTSLColorNewHighlight;
        }
    }
    cellStyle.iconSize = scalePixels(kIconSize, layoutScale);
    cellStyle.dimLockedBackground = !game.isTSL();
    cellStyle.drawItemBorderFill = true;
    cellStyle.drawItemBorderBeforeIcon = game.isTSL();
    chain->setCellStyle(std::move(cellStyle));
    chain->setScrollBar(std::move(scrollBar));
    chain->setOnItemFocus(std::move(callbacks.onItemFocus));
    chain->setOnItemFocusCleared(std::move(callbacks.onItemFocusCleared));
    chain->setOnItemDoubleClick(std::move(callbacks.onItemDoubleClick));
    gui.addControlToBack(chain, IGUI::ControlCoordinates::Screen);
    return chain;
}

std::map<FeatType, glm::ivec2> getFeatIconPositions(
    const std::vector<FeatDisplayEntry> &entries) {

    std::map<FeatType, int> chainRowCounts;
    std::vector<FeatType> chainRoots;
    for (auto &entry : entries) {
        FeatType chainRoot = entry.chainRoot != FeatType::Invalid ? entry.chainRoot : entry.type;
        int wrappedRowCount = entry.visualIndex / kIconSelectionColumnCount + 1;

        auto maybeChainRows = chainRowCounts.insert({chainRoot, wrappedRowCount});
        if (maybeChainRows.second) {
            chainRoots.push_back(chainRoot);
        } else {
            maybeChainRows.first->second = std::max(maybeChainRows.first->second, wrappedRowCount);
        }
    }

    std::map<FeatType, int> chainRowBases;
    int nextRow = 0;
    for (auto chainRoot : chainRoots) {
        chainRowBases.insert({chainRoot, nextRow});
        nextRow += chainRowCounts.at(chainRoot);
    }

    std::map<FeatType, glm::ivec2> result;
    for (auto &entry : entries) {
        FeatType chainRoot = entry.chainRoot != FeatType::Invalid ? entry.chainRoot : entry.type;
        result.insert({
            entry.type,
            {
                entry.visualIndex % kIconSelectionColumnCount,
                chainRowBases.at(chainRoot) + entry.visualIndex / kIconSelectionColumnCount
            }});
    }
    return result;
}

std::map<SpellType, glm::ivec2> getPowerIconPositions(
    const std::vector<SpellDisplayEntry> &entries) {

    std::map<SpellType, int> nextIndexByRoot;
    std::vector<SpellType> chainRoots;
    std::map<SpellType, glm::ivec2> result;
    for (const auto &entry : entries) {
        if (!entry.visible) {
            continue;
        }

        SpellType root = entry.chainRoot != SpellType::All ? entry.chainRoot : entry.type;
        auto maybeIndex = nextIndexByRoot.insert({root, 0});
        if (maybeIndex.second) {
            chainRoots.push_back(root);
        }
        int index = maybeIndex.first->second++;
        result.emplace(entry.type, glm::ivec2(index % kIconSelectionColumnCount, index / kIconSelectionColumnCount));
    }

    std::map<SpellType, int> rowBases;
    int nextRow = 0;
    for (auto root : chainRoots) {
        int count = nextIndexByRoot.at(root);
        rowBases.emplace(root, nextRow);
        nextRow += (count + kIconSelectionColumnCount - 1) / kIconSelectionColumnCount;
    }

    for (const auto &entry : entries) {
        if (!entry.visible) {
            continue;
        }
        SpellType root = entry.chainRoot != SpellType::All ? entry.chainRoot : entry.type;
        result.at(entry.type).y += rowBases.at(root);
    }
    return result;
}

std::string chartTag(int id) {
    return std::to_string(id);
}

void addFeatChartItems(IconChain &chain, const std::vector<FeatChartRow> &chart, const IFeats &feats) {
    chain.clearItems();
    chain.setColumnCount(kIconSelectionColumnCount);
    for (size_t row = 0; row < chart.size(); ++row) {
        for (size_t column = 0; column < chart[row].size(); ++column) {
            const FeatType feat = chart[row][column];
            if (feat == FeatType::Invalid) {
                continue;
            }
            IconChain::Item item;
            item.tag = chartTag(static_cast<int>(feat));
            item.row = static_cast<int>(row);
            item.column = static_cast<int>(column);
            item.iconTexture = feats.get(feat)->icon;
            chain.addItem(std::move(item));
        }
    }
}

void addPowerChartItems(
    IconChain &chain,
    const std::vector<PowerChartRow> &chart,
    const ISpells &spells,
    const std::shared_ptr<Texture> &secretIcon) {
    chain.clearItems();
    chain.setColumnCount(kIconSelectionColumnCount);
    for (size_t row = 0; row < chart.size(); ++row) {
        for (size_t column = 0; column < chart[row].slots.size(); ++column) {
            const auto &power = chart[row].slots[column];
            if (!power) {
                continue;
            }
            IconChain::Item item;
            item.tag = chartTag(static_cast<int>(*power));
            item.column = static_cast<int>(column);
            item.row = static_cast<int>(row);
            item.iconTexture = chart[row].secret ? secretIcon : spells.get(*power)->icon;
            chain.addItem(std::move(item));
        }
    }
}

void addFeatChartLinks(
    IconChain &chain,
    const std::vector<FeatChartRow> &chart,
    const std::function<bool(FeatType)> &linked) {
    chain.clearLinks();
    for (const auto &row : chart) {
        for (size_t column = 1; column < row.size(); ++column) {
            if (row[column - 1] == FeatType::Invalid || row[column] == FeatType::Invalid || !linked(row[column])) {
                continue;
            }
            chain.addLink({chartTag(static_cast<int>(row[column - 1])), chartTag(static_cast<int>(row[column]))});
        }
    }
}

void addPowerChartLinks(
    IconChain &chain,
    const std::vector<PowerChartRow> &chart,
    const std::function<bool(SpellType)> &linked) {
    chain.clearLinks();
    for (const auto &row : chart) {
        for (size_t column = 1; column < row.slots.size(); ++column) {
            if (!row.slots[column - 1] || !row.slots[column] || !linked(*row.slots[column])) {
                continue;
            }
            chain.addLink({chartTag(static_cast<int>(*row.slots[column - 1])), chartTag(static_cast<int>(*row.slots[column]))});
        }
    }
}

} // namespace game

} // namespace reone
