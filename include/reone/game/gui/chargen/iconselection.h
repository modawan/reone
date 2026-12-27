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

#include <functional>
#include <optional>
#include <vector>

#include "reone/game/d20/feats.h"
#include "reone/game/d20/spells.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"

namespace reone {

namespace gui {

class Button;

} // namespace gui

namespace game {

class Game;
struct ServicesView;

/** Columns in the feat and power selection grids. */
constexpr int kIconSelectionColumnCount = 3;

/** How a chart is drawn: for choosing at level-up, or showing what is owned on the abilities screen. */
enum class IconChainLook {
    Selection,
    Owned
};

struct IconSelectionCallbacks {
    std::function<void(const std::string &)> onItemFocus;
    std::function<void()> onItemFocusCleared;
    std::function<void(const std::string &)> onItemDoubleClick;
    /** The grid was laid out, as it was built or as the GUI was laid out again, and has placed the list's scroll bar for itself. */
    std::function<void()> onLaidOut;
};

/**
 * Builds the icon grid shared by the feat and power selection screens on top
 * of the authored list box: same geometry, cell art and palette in both. The
 * grid is laid out again with the GUI, whose layout hook for the grid
 * (gui::Control::setOnLayoutRefreshed) it takes.
 */
std::shared_ptr<gui::IconChain> addIconSelectionChain(
    gui::IGUI &gui,
    Game &game,
    ServicesView &services,
    std::string tag,
    gui::ListBox &sourceList,
    const glm::vec3 &hilightColor,
    IconSelectionCallbacks callbacks,
    IconChainLook look = IconChainLook::Selection);

/**
 * Colours the Select button of the feat and power screens for the focused
 * entry. For an entry that can be picked or taken back, TSL draws the text
 * in the new-text colour and the border green, KotOR the text blue and the
 * border white, and the highlighted text takes \p selectedTextColor. Any
 * other entry's text is TSL's green or KotOR's disabled text, highlighted
 * or not, and its border is dimmed. The button's highlight keeps the
 * layout's colours.
 *
 * @param pickable whether the entry can be picked or taken back: offered or chosen
 * @param selectedTextColor the button's own highlighted text colour
 */
void styleSelectButton(gui::Button &button, bool tsl, bool pickable, std::optional<glm::vec3> selectedTextColor);

/** A chart node's tag: its feat's or power's number. */
std::string chartTag(int id);

/** Fills a chart with feat rows; a row's missing follower leaves a gap. */
void addFeatChartItems(gui::IconChain &chain, const std::vector<FeatChartRow> &chart, const IFeats &feats);

/** Fills a chart with power rows; a secret row's node shows secretIcon. */
void addPowerChartItems(
    gui::IconChain &chain,
    const std::vector<PowerChartRow> &chart,
    const ISpells &spells,
    const std::shared_ptr<graphics::Texture> &secretIcon);

/**
 * Replaces a chart's links: each feat of a row leads to the one beside it,
 * when \p linked holds for that one.
 */
void addFeatChartLinks(
    gui::IconChain &chain,
    const std::vector<FeatChartRow> &chart,
    const std::function<bool(FeatType)> &linked);

/**
 * Replaces a chart's links: each power of a row leads to the one beside it,
 * when \p linked holds for that one.
 */
void addPowerChartLinks(
    gui::IconChain &chain,
    const std::vector<PowerChartRow> &chart,
    const std::function<bool(SpellType)> &linked);

} // namespace game

} // namespace reone
