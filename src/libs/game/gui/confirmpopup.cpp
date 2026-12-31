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

#include "reone/game/gui/confirmpopup.h"

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/graphics/font.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/fonts.h"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace reone::gui;

namespace reone {

namespace game {

static const char kIconControlTag[] = "LBL_POPUPICON";

static constexpr int kAuthoredCanvasWidth = 640;
static constexpr int kAuthoredCanvasHeight = 480;

// Message box layout, in authored units. An icon sits kIconTop from the top,
// centred, and makes the box kIconSize taller with the message below it.
// Without Cancel the box loses the Cancel row and the gap above it,
// kButtonGap. A button starts kButtonMinWidth wide and grows by
// kButtonWidthStep until its label fits on one line inside its border, and is
// then padded on each side by its border's inner offset. OK
// sits kOkGap below the message and Cancel kButtonGap below OK, both centred.
static constexpr int kIconSize = 32;
static constexpr int kIconTop = 10;
static constexpr int kButtonGap = 2;
static constexpr int kButtonMinWidth = 100;
static constexpr int kButtonWidthStep = 10;
static constexpr int kOkGap = 4;

// Message box growth, in authored units. A message that overflows widens the
// box by kGrowWidth, while the box is at least kWidenMinHeight tall and
// narrower than kMaxWidth, and heightens it by a line while it is lower than
// kMaxHeight. The scroll bar is kScrollBarWidth wide.
static constexpr int kGrowWidth = 40;
static constexpr int kWidenMinHeight = 161;
static constexpr int kMaxWidth = 440;
static constexpr int kMaxHeight = 280;
static constexpr int kScrollBarWidth = 16;

// TSL's datapad box, in authored units: the box, the message's place in it
// and OK's, centred across the box.
static constexpr int kDatapadWidth = 400;
static constexpr int kDatapadHeight = 300;
static constexpr int kDatapadMessageLeft = 33;
static constexpr int kDatapadMessageTop = 27;
static constexpr int kDatapadMessageWidth = 334;
static constexpr int kDatapadMessageHeight = 208;
static constexpr int kDatapadOkTop = 245;
static constexpr int kDatapadOkWidth = 120;
static constexpr int kDatapadOkHeight = 28;
static const char kDatapadBackground[] = "pnl_datapad";

void ConfirmPopup::preload(IGUI &gui) {
    GameGUI::preload(gui);

    // The confirmation dialog is authored for 640x480 in both games. It
    // scales and centers with the game-wide Scaled default from the base
    // preload; an explicit Center here kept it unscaled.
    gui.setResolution(kAuthoredCanvasWidth, kAuthoredCanvasHeight);
}

void ConfirmPopup::onGUILoaded() {
    bindControls();

    _controls.BTN_CANCEL->setOnClick([this]() {
        auto callback = std::move(_onCancel);
        hide();
        if (callback) callback();
    });
    _controls.BTN_OK->setOnClick([this]() {
        // A box with pages stays open while a page follows.
        if (_nextPage && _nextPage()) {
            return;
        }
        auto callback = std::move(_onConfirm);
        hide();
        if (callback) callback();
    });
    _defaultConfirmText = _controls.BTN_OK->text().text;
    _defaultCancelText = _controls.BTN_CANCEL->text().text;
    // The datapad box's frame is drawn over the datapad's background.
    if (_datapad) {
        _gui->rootControl().setBorderFill(kDatapadBackground);
    }
    // A button the pointer comes onto takes the keys and keeps its hilight
    // after the pointer leaves it.
    _gui->setHilightFollowsKeyboard(true);
    _controls.LB_MESSAGE->setOwnSound(true);
    _controls.LB_MESSAGE->setItemsInteractive(false);

    auto icon = _gui->newControl(ControlType::Label, kIconControlTag);
    // KotOR tiles the icon's art over the icon, measured at the layout's
    // scale; TSL stretches it.
    icon->setBorderFillStyle(_game.isTSL() ? Control::Border::FillStyle::Stretch : Control::Border::FillStyle::Tile);
    icon->setSharpenBorderFillAlpha(true);
    icon->setVisible(false);
    _icon = std::shared_ptr<Control>(std::move(icon));
    _gui->addControlToFront(_icon, IGUI::ControlCoordinates::Screen);

    _messageFont = _controls.LB_MESSAGE->protoItem().text().baseFont;
    _messageAlign = _controls.LB_MESSAGE->protoItem().text().align;

    // The GUI recomputes the child offset from the scaled root on every
    // refresh. Capture the same layout before resizing the box for its text.
    _gui->rootControl().setOnLayoutRefreshed([this]() {
        _rootExtent = _gui->rootControl().extent();
        _listExtent = _controls.LB_MESSAGE->extent();
        _okExtent = _controls.BTN_OK->extent();
        _cancelExtent = _controls.BTN_CANCEL->extent();
        if (auto scrollBar = _controls.LB_MESSAGE->scrollBarOrNull()) {
            _scrollBarExtent = scrollBar->extent();
        }
        const float scale = _gui->scale();
        const int iconSize = static_cast<int>(std::lround(kIconSize * scale));
        _icon->setPresentationScale(scale);
        _icon->setExtent({0, 0, iconSize, iconSize});
        if (_visible) {
            layoutMessage();
            _placementPending = true;
        }
    });
    centerRootInCanvas(kAuthoredCanvasWidth, kAuthoredCanvasHeight);
}

void ConfirmPopup::applyColors(const PopupColors &colors) {
    _gui->rootControl().setBorderColor(colors.border);
    _controls.BTN_OK->setBorderColor(colors.border);
    _controls.BTN_OK->setTextColor(colors.text);
    _controls.BTN_CANCEL->setBorderColor(colors.border);
    _controls.BTN_CANCEL->setTextColor(colors.text);
    _controls.LB_MESSAGE->protoItem().setTextColor(colors.text);
}

void ConfirmPopup::show(const std::string &message, const std::string &iconResRef,
                        std::function<void()> onConfirm, const std::optional<PopupColors> &colors,
                        bool openSound) {
    open(message, iconResRef, false, colors, openSound);
    _onConfirm = std::move(onConfirm);
}

void ConfirmPopup::open(const std::string &message, const std::string &iconResRef, bool allowCancel,
                        const std::optional<PopupColors> &colors, bool openSound) {
    // The pointer goes to a button only as the box comes up, not when one
    // shown takes a new message.
    if (!_visible) {
        _pointPending = true;
    }
    // A box without colours of its own keeps those it has.
    if (colors) {
        applyColors(*colors);
    }
    _onConfirm = {};
    _onCancel = {};
    _nextPage = {};
    _onWithdraw = {};
    _placement = PopupPlacement::MidScreen;
    _findPlacementTarget = {};
    _controls.BTN_CANCEL->setVisible(allowCancel);
    _controls.BTN_OK->setTextMessage(_defaultConfirmText);
    _controls.BTN_CANCEL->setTextMessage(_defaultCancelText);
    _hasIcon = !iconResRef.empty();
    if (_hasIcon) {
        _icon->setBorderFill(iconResRef);
    }
    _icon->setVisible(_hasIcon);

    // A message box resolves the tokens of whatever message it is given.
    _message = _game.substituteCustomTokens(message);
    layoutMessage();

    // Opening, the box takes the keys for the menus, leaving play's HUD up,
    // unless the menus have them.
    if (!_visible && _game.inputClass() != InputClass::Menu) {
        _inputClassUnderneath = _game.inputClass();
        _game.setInputClass(InputClass::Menu, false);
    }
    // The box hovers what is under the pointer, then OK takes the keys, at
    // every opening.
    _visible = true;
    hoverOnOpening(_game.pointerForOpening());
    _gui->clearActiveControl();
    _gui->selectActiveControl(*_controls.BTN_OK);
    if (openSound) {
        _services.game.guiSounds.play(_services.game.guiSounds.getMessageBoxOpened(allowCancel));
    }
}

bool ConfirmPopup::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown && event.key.gamepadKey == input::KeyCode::GamepadEast) {
        if (!event.key.repeat && _controls.BTN_CANCEL->isVisible()) {
            clickControl("BTN_CANCEL");
        }
        return true;
    }
    return GameGUI::handle(event);
}

int ConfirmPopup::buttonWidth(const Button &button) const {
    const float scale = _gui->scale();
    const auto &text = button.text();
    const int border = button.border().dimension;
    const float textWidth = text.font->measure(text.text, button.scale());
    int width = static_cast<int>(std::lround(kButtonMinWidth * scale));
    // As many steps, of at least a pixel, as the label needs to fit.
    const int step = std::max(1, static_cast<int>(std::lround(kButtonWidthStep * scale)));
    const float needed = textWidth - static_cast<float>(width - 2 * border);
    if (needed > 0.0f) {
        width += step * static_cast<int>(std::ceil(needed / static_cast<float>(step)));
    }
    // The border's inner offset is already at the layout's scale.
    return width + 2 * button.border().innerOffset;
}

void ConfirmPopup::layoutMessage() {
    if (_datapad) {
        layoutDatapadMessage();
        return;
    }
    auto &root = _gui->rootControl();
    auto &list = *_controls.LB_MESSAGE;
    auto &ok = *_controls.BTN_OK;
    auto &cancel = *_controls.BTN_CANCEL;
    auto scrollBar = list.scrollBarOrNull();
    const bool allowCancel = cancel.isVisible();
    const float scale = _gui->scale();
    const auto scaled = [scale](int value) { return static_cast<int>(std::lround(value * scale)); };

    // The box and its controls are laid out from the box's top-left corner,
    // where its controls were authored, and the box is centred where the
    // authored box was centred, or placed beside a control on screen.
    int centreX = 0;
    int centreY = 0;
    _rootExtent.getCenter(centreX, centreY);
    Control::Extent panel {0, 0, _rootExtent.width, _rootExtent.height};
    // The box's coordinates are counted from where it is drawn on screen.
    const glm::ivec2 origin = _gui->controlOffset() - glm::ivec2(_rootExtent.left, _rootExtent.top);
    const auto corner = [&]() -> glm::ivec2 {
        const auto &target = _placementTarget;
        switch (_placement) {
        case PopupPlacement::RightOf:
            return {target.left + target.width - origin.x,
                    target.top + target.height / 2 - panel.height / 2 - origin.y};
        case PopupPlacement::Above:
            return {target.left - origin.x, target.top - panel.height - origin.y};
        default:
            return {centreX - panel.width / 2, centreY - panel.height / 2};
        }
    };
    auto listExtent = _listExtent;
    auto okExtent = _okExtent;
    auto cancelExtent = _cancelExtent;

    // An icon makes the box taller and moves the message below it. Without
    // Cancel its row goes.
    if (_hasIcon) {
        panel.height += scaled(kIconSize);
        listExtent.top += scaled(kIconSize);
    }
    if (!allowCancel) {
        panel.height -= _cancelExtent.height + scaled(kButtonGap);
    }

    // Each shown button is as wide as its label needs, and the box is at
    // least as wide; the message widens with the box. TSL gives both buttons
    // the wider width.
    okExtent.width = buttonWidth(ok);
    panel.width = std::max(panel.width, okExtent.width - scaled(kButtonGap));
    if (allowCancel) {
        cancelExtent.width = buttonWidth(cancel);
        panel.width = std::max(panel.width, cancelExtent.width - scaled(kButtonGap));
        if (_game.isTSL()) {
            // The narrower takes the wider width; a wider OK gives Cancel its
            // height too.
            if (okExtent.width > cancelExtent.width) {
                cancelExtent.width = okExtent.width;
                cancelExtent.height = okExtent.height;
            } else {
                okExtent.width = cancelExtent.width;
            }
        }
    }
    listExtent.width += panel.width - _rootExtent.width;

    // The scroll bar keeps its place at the message's right edge, at its own
    // width.
    const int barWidth = scaled(kScrollBarWidth);
    const int barRightInset = (_listExtent.left + _listExtent.width) - (_scrollBarExtent.left + _scrollBarExtent.width);
    const int barTopOffset = _scrollBarExtent.top - _listExtent.top;
    const int barHeightOffset = _scrollBarExtent.height - _listExtent.height;
    const auto &proto = list.protoItem();
    // The box grows by the message's line unit.
    const int lineHeight = proto.textLineUnit();

    // Place the box and its message on screen and lay the message out across
    // the list's inner width, less the scroll bar while it is enabled, a line
    // to a row; the message overflows when its lines and the list's padding
    // are taller than the list inside its border. The box's controls are
    // drawn from the corner the box had when it was loaded, so they move by
    // as much as the box does.
    const auto onScreen = [&](Control::Extent extent) {
        const auto at = corner();
        extent.left += at.x;
        extent.top += at.y;
        return extent;
    };
    const auto inBox = [&](Control::Extent extent) {
        const auto at = corner();
        extent.left += at.x - _rootExtent.left;
        extent.top += at.y - _rootExtent.top;
        return extent;
    };
    const auto wrap = [&]() {
        root.setExtent(onScreen(panel));
        const auto listInBox = inBox(listExtent);
        list.setExtent(listInBox);
        if (scrollBar) {
            Control::Extent bar;
            bar.left = listInBox.left + listInBox.width - barRightInset - barWidth;
            bar.top = listInBox.top + barTopOffset;
            bar.width = barWidth;
            bar.height = listInBox.height + barHeightOffset;
            scrollBar->setExtent(std::move(bar));
        }
        list.clearItems();
        list.addTextLinesAsItems(_message);
    };
    const auto overflows = [&list]() { return list.isOverflowing(); };

    // The text is first wrapped clear of the scroll bar, which is then hidden
    // without wrapping the text again.
    list.setScrollBarEnabled(true);
    wrap();
    list.setScrollBarEnabled(false);
    if (overflows()) {
        const int widen = scaled(kGrowWidth);
        const int maxWidth = scaled(kMaxWidth);
        const int maxHeight = scaled(kMaxHeight);
        while (overflows() && (panel.width < maxWidth || panel.height < maxHeight)) {
            if (panel.height >= scaled(kWidenMinHeight) && panel.width < maxWidth) {
                // The box widens about its centre.
                panel.width += widen;
                listExtent.width += widen;
                wrap();
                if (!overflows()) {
                    break;
                }
            }
            if (panel.height < maxHeight) {
                // The box grows a line about its centre.
                panel.height += lineHeight;
                listExtent.height += lineHeight;
                wrap();
            }
        }
        // A message the largest box cannot hold scrolls, wrapped clear of the bar.
        if (overflows()) {
            list.setScrollBarEnabled(true);
            wrap();
        }
    }

    // The icon is centred at the top; OK sits under the message and Cancel
    // under OK, both centred.
    Control::Extent iconExtent = _icon->extent();
    iconExtent.left = panel.width / 2 - iconExtent.width / 2;
    iconExtent.top = scaled(kIconTop);
    _icon->setExtent(inBox(iconExtent));
    okExtent.top = listExtent.top + listExtent.height + scaled(kOkGap);
    okExtent.left = panel.width / 2 - okExtent.width / 2;
    ok.setExtent(inBox(okExtent));
    cancelExtent.top = okExtent.top + okExtent.height + scaled(kButtonGap);
    cancelExtent.left = panel.width / 2 - cancelExtent.width / 2;
    cancel.setExtent(inBox(cancelExtent));
}

void ConfirmPopup::layoutDatapadMessage() {
    auto &list = *_controls.LB_MESSAGE;
    auto scrollBar = list.scrollBarOrNull();
    const float scale = _gui->scale();
    const auto scaled = [scale](int value) { return static_cast<int>(std::lround(value * scale)); };

    Control::Extent panel;
    panel.width = scaled(kDatapadWidth);
    panel.height = scaled(kDatapadHeight);
    panel.left = _rootExtent.left + _rootExtent.width / 2 - panel.width / 2;
    panel.top = _rootExtent.top;
    _gui->rootControl().setExtent(panel);

    Control::Extent listExtent;
    listExtent.left = panel.left + scaled(kDatapadMessageLeft);
    listExtent.top = panel.top + scaled(kDatapadMessageTop);
    listExtent.width = scaled(kDatapadMessageWidth);
    listExtent.height = scaled(kDatapadMessageHeight);
    list.setExtent(listExtent);

    // The scroll bar keeps its place at the message's right edge, at its own
    // width, and the message is laid out a line to a row across the room.
    const int barWidth = scaled(kScrollBarWidth);
    const int barRightInset = (_listExtent.left + _listExtent.width) - (_scrollBarExtent.left + _scrollBarExtent.width);
    const int barTopOffset = _scrollBarExtent.top - _listExtent.top;
    const int barHeightOffset = _scrollBarExtent.height - _listExtent.height;
    const auto wrap = [&]() {
        if (scrollBar) {
            Control::Extent bar;
            bar.left = listExtent.left + listExtent.width - barRightInset - barWidth;
            bar.top = listExtent.top + barTopOffset;
            bar.width = barWidth;
            bar.height = listExtent.height + barHeightOffset;
            scrollBar->setExtent(std::move(bar));
        }
        list.clearItems();
        list.addTextLinesAsItems(_message);
    };
    list.setScrollBarEnabled(true);
    wrap();
    list.setScrollBarEnabled(false);
    if (list.isOverflowing()) {
        list.setScrollBarEnabled(true);
        wrap();
    }

    Control::Extent okExtent;
    okExtent.width = scaled(kDatapadOkWidth);
    okExtent.height = scaled(kDatapadOkHeight);
    okExtent.left = panel.left + panel.width / 2 - okExtent.width / 2;
    okExtent.top = panel.top + scaled(kDatapadOkTop);
    _controls.BTN_OK->setExtent(okExtent);
}

void ConfirmPopup::showConfirm(
    const std::string &message,
    std::function<void()> onConfirm,
    std::function<void()> onCancel,
    const std::optional<PopupColors> &colors,
    bool openSound) {
    open(message, "", true, colors, openSound);
    _onConfirm = std::move(onConfirm);
    _onCancel = std::move(onCancel);
}

void ConfirmPopup::showDatapad(const std::string &message, std::function<void()> onConfirm) {
    auto &proto = _controls.LB_MESSAGE->protoItem();
    proto.setTextFont("fnt_d16x16");
    proto.setTextAlignment(Control::TextAlign::LeftTop);
    show(message, "", std::move(onConfirm));
}

void ConfirmPopup::showPages(const std::string &message, const std::string &iconResRef,
                             std::function<bool()> nextPage, std::function<void()> onConfirm) {
    open(message, iconResRef, false, std::nullopt);
    _nextPage = std::move(nextPage);
    _onConfirm = std::move(onConfirm);
}

void ConfirmPopup::setMessage(const std::string &message) {
    _message = _game.substituteCustomTokens(message);
    layoutMessage();
}

void ConfirmPopup::setIcon(const std::string &iconResRef) {
    _hasIcon = true;
    _icon->setBorderFill(iconResRef);
    _icon->setVisible(true);
    layoutMessage();
}

void ConfirmPopup::setMessageFont(std::string baseFont) {
    _controls.LB_MESSAGE->protoItem().setTextFont(std::move(baseFont));
}

// OK is sized to its label, so the box is laid out again.
void ConfirmPopup::setConfirmText(const std::string &text) {
    _controls.BTN_OK->setTextMessage(text);
    layoutMessage();
}

// Cancel is sized to its label, so the box is laid out again.
void ConfirmPopup::setCancelText(const std::string &text) {
    _controls.BTN_CANCEL->setTextMessage(text);
    layoutMessage();
}

void ConfirmPopup::setOnWithdraw(std::function<void()> onWithdraw) {
    _onWithdraw = std::move(onWithdraw);
}

void ConfirmPopup::placeBeside(PopupPlacement placement, std::function<std::optional<Control::Extent>()> target) {
    const auto extent = target();
    if (!extent) {
        return;
    }
    _placement = placement;
    _placementTarget = *extent;
    _findPlacementTarget = std::move(target);
    layoutMessage();
}

// As a box opens, both games move the pointer to its Cancel, or to OK when
// it has none, and back where it was as the box closes. The move waits for
// the box's first update, once whoever opened it has placed it and named its
// buttons.
void ConfirmPopup::update(float dt) {
    // The control the box stands beside may be laid out again after the box,
    // so where it is now is asked for here.
    if (std::exchange(_placementPending, false) && _visible && _findPlacementTarget) {
        if (const auto target = _findPlacementTarget()) {
            _placementTarget = *target;
            layoutMessage();
        }
    }
    if (_pointPending && _visible) {
        _pointPending = false;
        pointAtButton();
    }
    GameGUI::update(dt);
}

void ConfirmPopup::pointAtButton() {
    // With a controller OK keeps the keys.
    if (_game.isPointerIdle()) {
        return;
    }
    const auto centre = screenCentreOf(_controls.BTN_CANCEL->isVisible() ? "BTN_CANCEL" : "BTN_OK");
    if (!centre) {
        return;
    }
    _pointerReturn = _game.movePointerForOpening(*centre);
    hoverOnOpening(*centre);
}

// The box leaving takes the hilight from the control under the pointer, and
// gives the keys back to whoever had them.
void ConfirmPopup::hide() {
    _pointPending = false;
    if (_pointerReturn) {
        _game.movePointerTo(*_pointerReturn);
        _pointerReturn.reset();
    }
    // TSL leaves a box that was shown in the interface green and the
    // highlight colour, which the next box without colours of its own keeps;
    // the datapad box keeps its own.
    if (_visible && _game.isTSL() && !_datapad) {
        applyColors(PopupColors {kTSLColorNewGreen, kTSLColorNewHighlight});
    }
    // The message takes the box's own font and alignment again.
    auto &proto = _controls.LB_MESSAGE->protoItem();
    proto.setTextFont(_messageFont);
    proto.setTextAlignment(_messageAlign);
    _visible = false;
    _findPlacementTarget = {};
    if (_inputClassUnderneath) {
        _game.giveBackInputClass(*_inputClassUnderneath);
        _inputClassUnderneath.reset();
    }
    _gui->clearSelection();
    _onConfirm = {};
    _onCancel = {};
    _nextPage = {};
    _onWithdraw = {};
}

void ConfirmPopup::close() {
    if (_nextPage && _nextPage()) {
        return;
    }
    auto callback = _controls.BTN_CANCEL->isVisible() ? std::move(_onCancel) : std::move(_onConfirm);
    hide();
    if (callback) {
        callback();
    }
}

void ConfirmPopup::withdraw() {
    if (_onWithdraw) {
        auto callback = std::move(_onWithdraw);
        hide();
        callback();
        return;
    }
    auto callback = _controls.BTN_CANCEL->isVisible() ? std::move(_onCancel) : std::function<void()>();
    hide();
    if (callback) {
        callback();
    }
}

} // namespace game

} // namespace reone
