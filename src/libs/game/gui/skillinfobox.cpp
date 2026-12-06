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

#include "reone/game/gui/skillinfobox.h"

#include "reone/game/d20/feats.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"

using namespace reone::gui;
using namespace reone::resource;

namespace reone {

namespace game {

/** The name and icon of a feat or power its table has no row for. */
static constexpr int kNoRowNameStrRef = 0;
static constexpr char kNoRowIconResRef[] = "inone";

static constexpr int kAuthoredCanvasWidth = 640;
static constexpr int kAuthoredCanvasHeight = 480;

void SkillInfoBox::preload(IGUI &gui) {
    GameGUI::preload(gui);

    // A small box laid out like the message boxes, centred on the screen.
    gui.setResolution(kAuthoredCanvasWidth, kAuthoredCanvasHeight);
}

void SkillInfoBox::onGUILoaded() {
    bindControls();
    centerRootInCanvas(kAuthoredCanvasWidth, kAuthoredCanvasHeight);

    _controls.BTN_OK->setOnClick([this]() {
        close();
    });
    _controls.LB_SKILLS->setOwnSound(true);
    // The rows are never selected: the keys and the bar scroll them a row at
    // a time.
    _controls.LB_SKILLS->setScrollOnly(true);
    _controls.LB_SKILLS->setRenderItemIconsForButtonProto(true);
    // An entry's icon smaller than its square is drawn at its size in the
    // middle, and a side larger than the square shrinks to it.
    _controls.LB_SKILLS->setIconsCentred(true);
    followKeyboard(*_gui, {"BTN_OK"});
}

bool SkillInfoBox::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown) {
        // Return closes the box as OK does, and in KotOR so does Escape.
        const auto key = event.key.code;
        const bool enter = key == input::KeyCode::Return || key == input::KeyCode::KeypadEnter;
        if (enter && event.key.repeat) {
            return true;
        }
        if (enter || (!_game.isTSL() && key == input::KeyCode::Escape)) {
            onClick(_controls.BTN_OK->tag());
            close();
            return true;
        }
    }
    return GameGUI::handle(event);
}

template <class Type, class Lookup>
std::vector<ListBox::Item> SkillInfoBox::listItems(const std::vector<Type> &types, Lookup lookup) const {
    // Each row is a skill entry: the icon on the plain slot frame, the frame
    // and the name's border in KotOR's blue or TSL's green.
    const auto frame = itemFrameTexture(1);
    const glm::vec3 frameColor = _game.isTSL() ? kTSLColorNewGreen : kK1ColorBlue;
    std::vector<ListBox::Item> items;
    for (auto type : types) {
        ListBox::Item item;
        item.tag = std::to_string(static_cast<int>(type));
        item.iconFrame = frame;
        item.borderColor = frameColor;
        // An entry without a row in its table is named by string 0, with the
        // blank icon.
        if (auto row = lookup(type)) {
            item.text = row->name;
            item.iconTexture = row->icon;
        } else {
            item.text = _services.resource.strings.getText(kNoRowNameStrRef);
            item.iconTexture = _services.resource.textures.get(kNoRowIconResRef, graphics::TextureUsage::GUI);
        }
        items.push_back(std::move(item));
    }
    return items;
}

void SkillInfoBox::showFeats(int titleStrRef, const std::vector<FeatType> &feats, std::function<void()> onClosed) {
    show(titleStrRef, listItems(feats, [this](FeatType type) { return _services.game.feats.get(type); }), std::move(onClosed));
}

void SkillInfoBox::showPowers(int titleStrRef, const std::vector<SpellType> &powers, std::function<void()> onClosed) {
    show(titleStrRef, listItems(powers, [this](SpellType type) { return _services.game.spells.get(type); }), std::move(onClosed));
}

void SkillInfoBox::show(int titleStrRef, std::vector<ListBox::Item> items, std::function<void()> onClosed) {
    _controls.LBL_MESSAGE->setTextMessage(_services.resource.strings.getText(titleStrRef));
    // The box is made for the display mode it shows in.
    useSkillEntryHeight(*_controls.LB_SKILLS);
    _controls.LB_SKILLS->clearItems();
    for (auto &item : items) {
        _controls.LB_SKILLS->addItem(std::move(item));
    }
    // The list takes the keyboard, and its keys scroll the rows.
    _gui->clearActiveControl();
    _gui->setActiveControl(*_controls.LB_SKILLS);
    _onClosed = std::move(onClosed);
    _visible = true;
    hoverOnOpening(_game.pointerPosition());
}

void SkillInfoBox::hide() {
    _visible = false;
    _onClosed = {};
}

// The box leaving takes the hilight from the control under the pointer.
void SkillInfoBox::close() {
    auto onClosed = std::move(_onClosed);
    _gui->clearSelection();
    hide();
    if (onClosed) {
        onClosed();
    }
}

} // namespace game

} // namespace reone
