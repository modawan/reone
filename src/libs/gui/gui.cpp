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

#include "reone/gui/gui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>
#include <map>

#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/gui/control/button.h"
#include "reone/gui/control/iconchain.h"
#include "reone/gui/control/imagebutton.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/control/panel.h"
#include "reone/gui/control/progressbar.h"
#include "reone/gui/control/scrollbar.h"
#include "reone/gui/control/slider.h"
#include "reone/gui/control/togglebutton.h"
#include "reone/gui/tooltip.h"
#include "reone/resource/exception/notfound.h"
#include "reone/resource/gff.h"
#include "reone/resource/parser/gff/gui.h"
#include "reone/resource/provider/gffs.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/scene/render/pass/pbr.h"
#include "reone/scene/render/pass/retro.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"

using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace gui {

/** How far, in pixels along either axis, a pressed control moves before it is dragged. */
static constexpr int kDragThreshold = 12;

// The button that \p art, a layout's picture, is of. White and black are the
// shoulders, which do what those two would.
static std::optional<input::KeyCode> buttonOfArt(const std::string &art) {
    static const std::map<std::string, input::KeyCode> kButtons {
        {"uibut_a", input::KeyCode::GamepadSouth},
        {"abutton", input::KeyCode::GamepadSouth},
        {"uibut_b", input::KeyCode::GamepadEast},
        {"bbutton", input::KeyCode::GamepadEast},
        {"uibut_x", input::KeyCode::GamepadWest},
        {"xbutton", input::KeyCode::GamepadWest},
        {"uibut_y", input::KeyCode::GamepadNorth},
        {"ybutton", input::KeyCode::GamepadNorth},
        {"uibut_start", input::KeyCode::GamepadStart},
        {"uibut_white", input::KeyCode::GamepadLeftShoulder},
        {"uibut_black", input::KeyCode::GamepadRightShoulder},
        {"uibut_ltrig", input::KeyCode::GamepadLeftTrigger},
        {"uibut_rtrig", input::KeyCode::GamepadRightTrigger},
        {"uibut_4way", input::KeyCode::GamepadLeftStickUp},
        {"uibut_rstick_ud", input::KeyCode::GamepadRightStickUp},
        {"lbl_ralog", input::KeyCode::GamepadRightStickUp},
    };
    std::string name;
    std::transform(art.begin(), art.end(), std::back_inserter(name), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const auto button = kButtons.find(name);
    return button != kButtons.end() ? std::optional(button->second) : std::nullopt;
}

void GUI::load(const Gff &gui) {
    loadParsed(resource::generated::parseGUI(gui));
}

void GUI::loadForController(const Gff &controller, const Gff &keyboard, const ControllerLayout &layout) {
    if (layout.canvas) {
        setResolution(layout.canvas->x, layout.canvas->y);
        _controllerCanvas = layout.canvas;
    }
    // The pad passes over what does not show, as a message box's Cancel when it
    // offers OK alone.
    _arrowWalkVisibleOnly = true;
    const auto own = resource::generated::parseGUI(keyboard);
    const auto adapted = adaptControllerLayout(resource::generated::parseGUI(controller), own, layout);
    for (const auto &control : adapted.CONTROLS) {
        _controllerTags.insert(control.TAG);
    }
    for (const auto &control : own.CONTROLS) {
        _controllerTags.erase(control.TAG);
    }
    loadParsed(adapted);
    for (const auto &control : adapted.CONTROLS) {
        const auto button = buttonOfArt(control.BORDER.FILL);
        auto shown = button ? findControl(control.TAG) : nullptr;
        if (shown && shown->hasBorder()) {
            auto art = shown->border().fill;
            _shownButtons.push_back(ButtonPicture {std::move(shown), *button, std::move(art), *button});
        }
    }
    mindController(layout, true);
    _stickPicture = findControl("LBL_RANALOG");
}

void GUI::mindController(const ControllerLayout &layout, bool shown) {
    _forController = shown;
    for (const auto &rule : layout.hints) {
        // One without a button is a picture alone.
        if (!shown && rule.button == input::KeyCode::Unknown) {
            continue;
        }
        ButtonHint hint;
        hint.button = rule.button;
        hint.drawn = shown && rule.drawn;
        hint.picture = shown ? findControl(rule.picture) : nullptr;
        for (size_t i = 0; i < rule.controls.size(); ++i) {
            auto control = findControl(rule.controls[i]);
            auto focused = i < rule.focused.size() ? findControl(rule.focused[i]) : nullptr;
            if (!control || (!rule.focused.empty() && !focused)) {
                continue;
            }
            hint.controls.push_back(std::move(control));
            if (focused) {
                hint.focused.push_back(std::move(focused));
            }
        }
        if (hint.controls.empty() && !rule.controls.empty()) {
            continue;
        }
        if (hint.picture && !hint.controls.empty()) {
            const auto &picture = hint.picture->authoredExtent();
            const auto &control = hint.controls.front()->authoredExtent();
            hint.offset = {picture.left - control.left, picture.top - control.top};
        }
        _buttonHints.push_back(std::move(hint));
    }
    // The links of a controller's layout are for its own controls.
    static const std::vector<std::vector<std::string>> kNoColumns;
    for (const auto &column : shown || layout.resRef.empty() ? layout.columns : kNoColumns) {
        for (size_t i = 0; i < column.size(); ++i) {
            const auto control = findControl(column[i]);
            const auto below = findControl(column[(i + 1) % column.size()]);
            const auto above = findControl(column[(i + column.size() - 1) % column.size()]);
            if (control && below && above) {
                control->setMoveTo(Control::MoveDirection::Down, below->id());
                control->setMoveTo(Control::MoveDirection::Up, above->id());
            }
        }
    }
    if (layout.below) {
        for (const auto &tag : layout.below->lists) {
            if (auto list = std::dynamic_pointer_cast<ListBox>(findControl(tag))) {
                _listsAbove.push_back(std::move(list));
            }
        }
        for (const auto &tag : layout.below->buttons) {
            if (auto button = findControl(tag)) {
                _buttonsBelow.push_back(std::move(button));
            }
        }
    }
    for (const auto &tag : layout.scrolled) {
        if (auto control = findControl(tag)) {
            _stickScrolled.push_back(std::move(control));
        }
    }
}

std::shared_ptr<Control> GUI::stickScrolledList() const {
    const auto list = std::find_if(_stickScrolled.begin(), _stickScrolled.end(), [](const auto &control) { return control->isVisible(); });
    return list != _stickScrolled.end() ? *list : nullptr;
}

void GUI::updateButtonHints() {
    if (_stickPicture) {
        const auto list = std::dynamic_pointer_cast<ListBox>(stickScrolledList());
        _stickPicture->setVisible(list && list->isOverflowing());
    }
    for (auto &hint : _buttonHints) {
        if (!hint.picture || hint.controls.empty()) {
            continue;
        }
        hint.picture->setVisible(std::any_of(hint.controls.begin(), hint.controls.end(), [](const auto &control) { return control->isVisible(); }));
        const auto &beside = hint.controls.front()->extent();
        auto extent = hint.picture->extent();
        const int left = beside.left + static_cast<int>(hint.offset.x * scale());
        const int top = beside.top + static_cast<int>(hint.offset.y * scale());
        if (extent.left != left || extent.top != top) {
            extent.left = left;
            extent.top = top;
            hint.picture->setExtent(std::move(extent));
        }
    }
}

void GUI::setShownButton(const std::string &tag, std::optional<input::KeyCode> button) {
    for (auto &shown : _shownButtons) {
        if (shown.control->tag() == tag) {
            shown.button = button;
        }
    }
}

void GUI::updateButtonPictures() {
    if (!_buttonPictures) {
        return;
    }
    for (const auto &shown : _shownButtons) {
        if (!shown.control->isVisible()) {
            continue;
        }
        const auto &extent = shown.control->extent();
        auto picture = shown.button ? _buttonPictures->get(*shown.button, {extent.width, extent.height}) : nullptr;
        if (!picture && shown.button == shown.artButton) {
            picture = shown.art;
        }
        if (shown.control->border().fill != picture) {
            shown.control->setBorderFill(std::move(picture));
        }
    }
}

void GUI::loadParsed(const resource::generated::GUI &guiParsed) {
    auto type = Control::getType(guiParsed);
    auto tag = Control::getTag(guiParsed);
    auto rootControl = newControl(type, tag);
    rootControl->load(guiParsed);

    // A layout made for a larger screen than the resolution set is laid out at
    // its own size: its panel's, or, for a strip as wide as a screen but not
    // as high, that of a screen of its width.
    const auto &panel = rootControl->authoredExtent();
    if (_scaling == ScalingMode::Scaled && panel.left == 0 && panel.top == 0 && panel.width > _resolutionX) {
        _resolutionY = panel.height > _resolutionY ? panel.height : panel.width * _resolutionY / _resolutionX;
        _resolutionX = panel.width;
    }

    _rootControl = *rootControl;
    _controls.push_back(std::move(rootControl));
    _tagToControl.insert({tag, _controls.back()});

    for (auto &controlStruct : guiParsed.CONTROLS) {
        loadControl(controlStruct);
    }
    for (auto &[tag, children] : _controlTagToChildren) {
        auto maybeParent = _tagToControl.find(tag);
        if (maybeParent == _tagToControl.end()) {
            throw ValidationException("Parent control not found: " + tag);
        }
        auto &parent = *maybeParent->second;
        for (auto &child : children) {
            parent.addChildToBack(child);
            _layoutParents[&child.get()] = &parent;
        }
    }

    applyLayout();
}

float GUI::scaledFactor() const {
    // The interface scales by the limiting axis: content is as large as
    // possible without cropping or changing its authored aspect.
    //
    // Background artwork is a separate layer drawn by renderBackground,
    // so it does not enter this factor: composite GUIs such as the in-game tab
    // strip and its active tab must share one coordinate space regardless of
    // whether either of them carries a backdrop.
    return std::min(
               _options.width / static_cast<float>(_resolutionX),
               _options.height / static_cast<float>(_resolutionY)) *
           _options.guiScale;
}

void GUI::loadControl(const resource::generated::GUI_CONTROLS &gui) {
    auto type = Control::getType(gui);
    auto tag = Control::getTag(gui);
    auto parentTag = Control::getParent(gui);
    debug(LogChannel::GUI, "Loading control: type=%s, tag='%s', parent='%s'", static_cast<int>(type), tag, parentTag);

    auto control = newControl(type, tag);
    if (!control) {
        return;
    }
    control->load(gui);
    if (_fillRules.stretchesFill && _fillRules.stretchesFill(*control)) {
        control->setBorderFillStyle(Control::Border::FillStyle::Stretch);
    }
    if (_selectedTextColor && !activeTextColor(control->type())) {
        control->setSelectedTextColor(*_selectedTextColor);
    }

    _controlTagToChildren[parentTag].push_back(*control);
    _controls.push_back(std::move(control));
    _tagToControl.insert({tag, _controls.back()});
}

void GUI::positionRelativeToCenter(Control &control) {
    // Anchored controls - HUD icons, portraits, the minimap - scale like
    // everything else, uniformly and aspect-preserved, while keeping their
    // authored screen-edge attachment: the inset from the anchored edge
    // scales with the same factor as the control itself. Before this they
    // kept their native 800x600-era pixel sizes on any screen.
    float s = scaledFactor();
    Control::Extent extent(control.authoredExtent());
    bool anchorRight = extent.left >= 0.5f * _resolutionX;
    bool anchorBottom = extent.top >= 0.5f * _resolutionY;
    int left = static_cast<int>(extent.left * s);
    int top = static_cast<int>(extent.top * s);
    if (anchorRight) {
        left = _options.width - static_cast<int>((_resolutionX - extent.left) * s);
    }
    if (anchorBottom) {
        top = _options.height - static_cast<int>((_resolutionY - extent.top) * s);
    }
    extent.left = left;
    extent.top = top;
    extent.width = static_cast<int>(extent.width * s);
    extent.height = static_cast<int>(extent.height * s);
    control.setPresentationScale(s);
    control.setExtent(std::move(extent));
}

void GUI::scaleRelativeToCenter(Control &control) {
    float s = scaledFactor();
    Control::Extent extent(control.authoredExtent());
    extent.left = screenCenter().x + static_cast<int>((extent.left - _resolutionX / 2) * s);
    extent.top = screenCenter().y + static_cast<int>((extent.top - _resolutionY / 2) * s);
    extent.width = static_cast<int>(extent.width * s);
    extent.height = static_cast<int>(extent.height * s);
    control.setPresentationScale(s);
    control.setExtent(std::move(extent));
}

void GUI::applyControlLayout(Control &control) {
    switch (controlScaling(control)) {
    case ScalingMode::PositionRelativeToCenter:
        if (&control != &_rootControl->get()) {
            positionRelativeToCenter(control);
        }
        break;
    case ScalingMode::ScaledRelativeToCenter:
        if (&control != &_rootControl->get()) {
            scaleRelativeToCenter(control);
        }
        break;
    case ScalingMode::Scaled:
    case ScalingMode::ScaledTopCenter: {
        float factor = scaledFactor();
        control.stretch(factor, factor);
        break;
    }
    default:
        break;
    }
}

void GUI::applyLayout() {
    if (!_rootControl) {
        return;
    }

    _rootOffset = {0, 0};

    if (_scaling == ScalingMode::Center) {
        _rootOffset = {
            screenCenter().x - _resolutionX / 2,
            screenCenter().y - _resolutionY / 2};
    } else if (_scaling == ScalingMode::CenterHorizontal) {
        _rootOffset.x = screenCenter().x - _resolutionX / 2;
    } else if (_scaling == ScalingMode::Scaled || _scaling == ScalingMode::ScaledTopCenter) {
        float factor = scaledFactor();
        int scaledWidth = static_cast<int>(_resolutionX * factor);
        int scaledHeight = static_cast<int>(_resolutionY * factor);
        _rootOffset.x = (_options.width - scaledWidth) / 2;
        if (_scaling == ScalingMode::Scaled) {
            _rootOffset.y = (_options.height - scaledHeight) / 2;
        }
    }

    for (auto &control : _controls) {
        if (_screenControls.count(control) == 0) {
            applyControlLayout(*control);
        }
    }

    const Control::Extent &rootExtent = _rootControl->get().extent();
    _controlOffset = _rootOffset + glm::ivec2(rootExtent.left, rootExtent.top);
}

void GUI::setSmallFonts(bool useSmall) {
    _smallFonts = useSmall;
    for (auto &control : _controls) {
        control->resetFont();
    }
}

void GUI::refreshLayout() {
    applyLayout();
    // A hook may add or remove controls, so the controls are walked as they
    // stood when the layout was applied.
    const auto controls = _controls;
    for (auto &control : controls) {
        control->handleLayoutRefreshed();
    }
}

GUI::ScalingMode GUI::controlScaling(const Control &control) const {
    auto maybeScaling = _scalingByControlTag.find(control.tag());
    return maybeScaling != _scalingByControlTag.end() ? maybeScaling->second : _scaling;
}

glm::ivec2 GUI::renderOffset(const Control &control) const {
    switch (controlScaling(control)) {
    case ScalingMode::PositionRelativeToCenter:
    case ScalingMode::ScaledRelativeToCenter:
        return {0, 0};
    default:
        return &control == &_rootControl->get() ? _rootOffset : _controlOffset;
    }
}

glm::ivec2 GUI::controlCoordinates(const Control &control, int screenX, int screenY) const {
    auto offset = renderOffset(control);
    return {screenX - offset.x, screenY - offset.y};
}

void GUI::setBackground(std::shared_ptr<graphics::Texture> texture) {
    _background = std::move(texture);
    _backgroundSpan.reset();
}

GUI::~GUI() {
    _tooltip.forget(*this);
}

bool GUI::handle(const input::Event &event) {
    switch (event.type) {
    case input::EventType::KeyDown:
        return handleKeyDown(event.key);

    case input::EventType::KeyUp:
        return handleKeyUp(event.key.code);

    case input::EventType::MouseMotion: {
        _pointerPosition = {event.motion.x, event.motion.y};
        _tooltip.setPointer(_pointerPosition);
        if (_mouseCapture) {
            if (!_dragging && _mouseCapture->get().isDraggable() &&
                (std::abs(event.motion.x - _pressPosition.x) > kDragThreshold ||
                 std::abs(event.motion.y - _pressPosition.y) > kDragThreshold)) {
                _dragging = true;
            }
            auto ctrlCoords = controlCoordinates(_mouseCapture->get(), event.motion.x, event.motion.y);
            if (_mouseCapture->get().handleMouseDrag(ctrlCoords.x, ctrlCoords.y)) {
                return true;
            }
        }
        updateSelection(event.motion.x, event.motion.y);
        if (_selection) {
            auto ctrlCoords = controlCoordinates(_selection->get(), event.motion.x, event.motion.y);
            _selection->get().handleMouseMotion(ctrlCoords.x, ctrlCoords.y);
            enterList(_selection->get(), ctrlCoords);
        }
        break;
    }
    case input::EventType::MouseButtonDown:
        _tooltip.press();
        if (event.button.button == input::MouseButton::Left) {
            // A press on a control that takes no clicks is its selectable
            // parent's.
            auto control = pointerTarget(findControlAt(
                event.button.x, event.button.y,
                [this](const auto &control) { return takesPress(control); }));
            _mouseCapture = control;
            _pressPosition = {event.button.x, event.button.y};
            _dragging = false;
            if (control) {
                auto ctrlCoords = controlCoordinates(control->get(), event.button.x, event.button.y);
                control->get().handleMouseDown(ctrlCoords.x, ctrlCoords.y);
                enterListSelection(control->get());
                // A press on a control is the GUI's: whatever lies behind it,
                // such as an object in the world, takes no click.
                return true;
            }
        }
        if (event.button.button == input::MouseButton::Right && !_mouseCapture) {
            // A control with a right click, or one that hands it the
            // pointer, takes the right press until the release.
            auto control = pointerTarget(findControlAt(
                event.button.x, event.button.y,
                [this](const auto &control) { return takesPress(control); }));
            if (control && control->get().takesRightClick()) {
                _rightCapture = control;
                return true;
            }
        }
        break;
    case input::EventType::MouseButtonUp:
        if (_mouseCapture && event.button.button == input::MouseButton::Left) {
            // The release goes to the pressed control alone, which it clicks
            // when the pointer is still over it, or over a control placed in
            // it.
            auto &pressed = _mouseCapture->get();
            _mouseCapture.reset();
            auto ctrlCoords = controlCoordinates(pressed, event.button.x, event.button.y);
            if (_dragging) {
                // A dragged control is dropped where it is released, and
                // clicks nothing.
                _dragging = false;
                _pointerPosition = {event.button.x, event.button.y};
                pressed.handleMouseUp(ctrlCoords.x, ctrlCoords.y, false, event.button.clicks);
                pressed.handleDrop();
                return true;
            }
            const bool over = releasedOver(pressed, event.button.x, event.button.y);
            if (!pressed.handleMouseUp(ctrlCoords.x, ctrlCoords.y, over, event.button.clicks)) {
                break;
            }
            debug(LogChannel::GUI, "Control clicked: %s", pressed.tag());
            onClick(pressed.tag());
            return pressed.handleClick(ctrlCoords.x, ctrlCoords.y, event.button.clicks);
        }
        if (_rightCapture && event.button.button == input::MouseButton::Right) {
            auto &pressed = _rightCapture->get();
            _rightCapture.reset();
            if (releasedOver(pressed, event.button.x, event.button.y)) {
                pressed.handleRightClick();
            }
            return true;
        }
        break;

    case input::EventType::MouseWheel:
        _tooltip.turnWheel(_selection && _selection->get().type() == ControlType::ListBox);
        if (_selection) {
            // The control under the pointer takes the wheel, a whole step at
            // a time; a fraction of one waits for the next turn.
            auto &control = _selection->get();
            const auto steps = _wheelSteps.take(event.wheel);
            if ((steps.x != 0 || steps.y != 0) && control.handleMouseWheel(steps.x, steps.y) &&
                control.type() == ControlType::ListBox) {
                // A list scrolled under the pointer selects as the pointer
                // moving onto it would.
                auto ctrlCoords = controlCoordinates(control, _pointerPosition.x, _pointerPosition.y);
                control.handleMouseMotion(ctrlCoords.x, ctrlCoords.y);
                enterList(control, ctrlCoords);
            }
            return true;
        }
        break;

    case input::EventType::TextInput:
        break;
    }

    return false;
}

bool GUI::handleGamepadButtonDown(const input::GamepadButtonEvent &event) {
    return false;
}

bool GUI::handleGamepadButtonUp(const input::GamepadButtonEvent &event) {
    return false;
}

bool GUI::handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event) {
    return false;
}

// The direction an arrow key moves the keyboard in; none for another key.
static std::optional<Control::MoveDirection> moveDirectionOf(input::KeyCode code) {
    switch (code) {
    case input::KeyCode::Up:
        return Control::MoveDirection::Up;
    case input::KeyCode::Left:
        return Control::MoveDirection::Left;
    case input::KeyCode::Down:
        return Control::MoveDirection::Down;
    case input::KeyCode::Right:
        return Control::MoveDirection::Right;
    default:
        return std::nullopt;
    }
}

static bool isButton(const Control &control) {
    switch (control.type()) {
    case ControlType::Button:
    case ControlType::ToggleButton:
    case ControlType::ImageButton:
        return true;
    default:
        return false;
    }
}

bool GUI::pressHintedButton(input::KeyCode button) {
    if (button == input::KeyCode::GamepadRightStickUp || button == input::KeyCode::GamepadRightStickDown) {
        const auto list = stickScrolledList();
        return list && list->handleMouseWheel(0, button == input::KeyCode::GamepadRightStickUp ? 1 : -1);
    }
    for (const auto &hint : _buttonHints) {
        const auto control = hint.button == button ? hintedControl(hint) : nullptr;
        if (control) {
            debug(LogChannel::GUI, "Control clicked by controller: %s", control->tag());
            onClick(control->tag());
            control->handleClick(0, 0);
            return true;
        }
    }
    return false;
}

static std::shared_ptr<Control> clickable(const std::shared_ptr<Control> &control) {
    return control->isVisible() && !control->isDisabled() && isButton(*control) ? control : nullptr;
}

void GUI::setChosenControl(const Control &control) {
    for (auto &hint : _buttonHints) {
        const auto chosen = std::find_if(hint.controls.begin(), hint.controls.end(), [&control](const auto &hinted) { return hinted.get() == &control; });
        if (chosen != hint.controls.end()) {
            hint.chosen = static_cast<size_t>(chosen - hint.controls.begin());
        }
    }
}

bool GUI::takesButton(input::KeyCode button) const {
    return std::any_of(_buttonHints.begin(), _buttonHints.end(), [this, button](const ButtonHint &hint) {
        return hint.button == button && hintedControl(hint);
    });
}

std::shared_ptr<Control> GUI::hintedControl(const ButtonHint &hint) const {
    // South clicks the button below a list that holds the keyboard.
    if (hint.button == input::KeyCode::GamepadSouth && _activeControl) {
        const Control *active = &_activeControl->get();
        const auto held = std::find_if(_buttonsBelow.begin(), _buttonsBelow.end(), [active](const auto &button) { return button.get() == active; });
        if (held != _buttonsBelow.end()) {
            return clickable(*held);
        }
    }
    if (hint.controls.empty() || !hint.focused.empty()) {
        if (!_activeControl) {
            return nullptr;
        }
        const Control *active = &_activeControl->get();
        const auto &among = hint.focused.empty() ? _controls : hint.focused;
        const auto held = std::find_if(among.begin(), among.end(), [active](const auto &control) { return control.get() == active; });
        if (held == among.end()) {
            return nullptr;
        }
        return clickable(hint.focused.empty() ? *held : hint.controls[held - among.begin()]);
    }
    // Of several controls the next after the one chosen, round to that one.
    for (size_t step = 1; step <= hint.controls.size(); ++step) {
        if (auto control = clickable(hint.controls[(hint.chosen + step) % hint.controls.size()])) {
            return control;
        }
    }
    return nullptr;
}

// A held arrow stops at the end of the list, and at the last button.
bool GUI::walkBelowList(const input::KeyEvent &key) {
    const auto direction = moveDirectionOf(key.code);
    if (_buttonsBelow.empty() || !_activeControl || !direction) {
        return false;
    }
    // On a screen that is not a controller's, its arrows alone do.
    if (!_forController && key.gamepadKey == input::KeyCode::Unknown) {
        return false;
    }
    const auto list = std::find_if(_listsAbove.begin(), _listsAbove.end(), [](const auto &control) { return control->isVisible(); });
    if (list == _listsAbove.end()) {
        return false;
    }
    Control &active = _activeControl->get();
    auto held = std::find_if(_buttonsBelow.begin(), _buttonsBelow.end(), [&active](const auto &button) { return button.get() == &active; });
    if (held == _buttonsBelow.end() && (&active != list->get() || *direction != Control::MoveDirection::Down || !(*list)->isAtEnd())) {
        return false;
    }
    if (key.repeat) {
        return true;
    }
    std::shared_ptr<Control> next;
    if (*direction == Control::MoveDirection::Down || *direction == Control::MoveDirection::Right) {
        const auto from = held != _buttonsBelow.end() ? held + 1 : _buttonsBelow.begin();
        const auto found = std::find_if(from, _buttonsBelow.end(), [](const auto &button) { return clickable(button) != nullptr; });
        next = found != _buttonsBelow.end() ? *found : nullptr;
    } else {
        const auto found = std::find_if(std::make_reverse_iterator(held), _buttonsBelow.rend(), [](const auto &button) { return clickable(button) != nullptr; });
        if (found != _buttonsBelow.rend()) {
            next = *found;
        } else if (*direction == Control::MoveDirection::Up && (*list)->getItemCount() > 0) {
            next = *list;
        }
    }
    if (next) {
        onEntered(next->tag());
        selectActiveControl(*next);
    }
    return true;
}

bool GUI::handleKeyDown(const input::KeyEvent &key) {
    const bool scrolls = key.gamepadKey == input::KeyCode::GamepadRightStickUp || key.gamepadKey == input::KeyCode::GamepadRightStickDown;
    if (key.gamepadKey != input::KeyCode::Unknown && (scrolls || !key.repeat) && pressHintedButton(key.gamepadKey)) {
        return true;
    }
    if (!_activeControl) {
        return false;
    }
    if (walkBelowList(key)) {
        return true;
    }
    auto &control = _activeControl->get();
    const bool enter = key.code == input::KeyCode::Return || key.code == input::KeyCode::KeypadEnter;
    if (control.type() == ControlType::ListBox) {
        auto &list = static_cast<ListBox &>(control);
        if (key.code == input::KeyCode::Up || key.code == input::KeyCode::Down) {
            const bool down = key.code == input::KeyCode::Down;
            const bool fromRow = list.selectedItemIndex() >= 0;
            if (list.stepSelection(down, key.repeat)) {
                // A list with its own sound sounds at every move. Another
                // sounds as its selection moves, but not as Up selects its
                // first row in view from none, nor as its rows scroll.
                const bool rowMoved = list.selectedItemIndex() >= 0 && (down || fromRow);
                if (list.hasOwnSound() || rowMoved) {
                    onEntered(list.tag());
                }
            }
            return true;
        }
        if (enter) {
            if (!key.repeat && list.selectedItemIndex() >= 0) {
                onClick(list.tag());
                list.activateSelectedItem();
            }
            return true;
        }
        // The other keys go to the selected row, whose links lead nowhere.
        return false;
    }
    if (enter) {
        // A control that takes Return itself, as an icon chain choosing its
        // focused icon, is not clicked; of the others only a button is.
        if (!key.repeat && !control.handleKeyDown(key.code) && isButton(control)) {
            onClick(control.tag());
            control.handleClick(0, 0);
        }
        return true;
    }
    const auto direction = moveDirectionOf(key.code);
    if (!direction) {
        return false;
    }
    // An arrow the control takes, as a slider's along it, moves the
    // keyboard nowhere. A chart's focus sounds as it lands on another item.
    const IconChain *chart {control.type() == ControlType::IconChain ? static_cast<const IconChain *>(&control) : nullptr};
    const IconChain::Item *chartFocus {chart ? chart->focusedItem() : nullptr};
    if (!control.handleKeyDown(key.code)) {
        moveKeyboard(control, *direction);
    } else if (chart && chart->focusedItem() != chartFocus) {
        onEntered(chart->tag());
    }
    return true;
}

void GUI::moveKeyboard(const Control &control, Control::MoveDirection direction) {
    if (const auto target = moveTarget(control, direction, _arrowWalkVisibleOnly)) {
        onEntered(target->get().tag());
        selectActiveControl(target->get());
    }
}

bool GUI::handleKeyUp(input::KeyCode key) {
    return false;
}

void GUI::updateSelection(int screenX, int screenY) {
    auto hit = findControlAt(
        screenX, screenY,
        [this](const auto &control) { return takesPointer(control); });
    _tooltip.hover(*this, tooltipSource(hit));
    if (_hilightFollowsKeyboard) {
        followPointer(hit);
        return;
    }
    // A control that takes no clicks stands for its selectable parent.
    auto control = pointerTarget(hit);
    if (isHovered(control)) {
        return;
    }
    if (_selection) {
        unhilight(_selection->get());
    }
    setHovered(control);
    if (control) {
        enterHovered(control->get());
        // A control other than a list, which takes it by its rows, takes the
        // keyboard as the pointer comes onto it when it takes it on hover.
        if (control->get().type() != ControlType::ListBox && control->get().takesKeyboardOnHover()) {
            setActiveControl(control->get());
        }
    }
}

void GUI::followPointer(const std::optional<std::reference_wrapper<Control>> &control) {
    // A control that takes no clicks stands for its selectable parent.
    auto hovered = pointerTarget(control);
    auto owner = hovered ? keyboardOwner(hovered->get()) : std::nullopt;
    if (owner && !holdsKeyboard(owner->get())) {
        auto &target = owner->get();
        if (!target.isSelected()) {
            onEntered(target.tag());
        }
        setActiveControl(target);
        hilight(target);
    }
    if (isHovered(hovered)) {
        return;
    }
    if (hovered) {
        enterHovered(hovered->get());
    }
    if (_selection) {
        auto &left = _selection->get();
        const bool follows = hilightFollowsKeyboard(left);
        if (!follows || !holdsKeyboard(left)) {
            unhilight(left);
        }
        // One that had the hilight without the keyboard, as the GUI opened
        // under the pointer, gives it back.
        if (follows && !holdsKeyboard(left)) {
            hilightKeyboardHolder();
        }
    }
    setHovered(hovered);
}

bool GUI::isHovered(const std::optional<std::reference_wrapper<Control>> &control) const {
    if (!_selection || !control) {
        return !_selection && !control;
    }
    return &_selection->get() == &control->get();
}

void GUI::setHovered(const std::optional<std::reference_wrapper<Control>> &control) {
    _selection = control;
    _listEntered = false;
    // The wheel's turns gather for one control at a time.
    _wheelSteps = input::WheelSteps();
}

void GUI::enterHovered(Control &control) {
    if (control.isSelected()) {
        return;
    }
    hilight(control);
    // A list is entered by its rows.
    if (control.type() != ControlType::ListBox) {
        onEntered(control.tag());
    }
}

bool GUI::hilightFollowsKeyboard(const Control &control) const {
    return _hilightFollowsKeyboard && control.isSelectable() && control.takesKeyboardOnHover() &&
           control.type() != ControlType::ListBox;
}

void GUI::hoverOnOpening(glm::ivec2 pointer) {
    _pointerPosition = pointer;
    // A control that takes no clicks stands for its selectable parent.
    auto control = pointerTarget(findControlAt(
        pointer.x, pointer.y,
        [this](const auto &control) { return takesPointer(control); }));
    if (_selection && !isHovered(control)) {
        auto &left = _selection->get();
        if (!holdsKeyboard(left) || !hilightFollowsKeyboard(left)) {
            unhilight(left);
        }
    }
    setHovered(control);
    if (!control) {
        return;
    }
    auto &target = control->get();
    enterHovered(target);
    if (hilightFollowsKeyboard(target) && _activeControl && !holdsKeyboard(target)) {
        auto &active = _activeControl->get();
        if (active.type() == ControlType::ListBox) {
            static_cast<ListBox &>(active).loseKeyboard();
        } else {
            unhilight(active);
        }
    }
}

void GUI::hilight(Control &control) {
    control.setSelected(true);
    onSelectionChanged(control.tag(), true);
}

void GUI::unhilight(Control &control) {
    if (control.isSelected()) {
        control.setSelected(false);
        onSelectionChanged(control.tag(), false);
    }
}

void GUI::hilightKeyboardHolder() {
    if (!_activeControl) {
        return;
    }
    auto &control = _activeControl->get();
    if (control.type() == ControlType::ListBox) {
        static_cast<ListBox &>(control).hilightSelection();
    } else if (!control.isSelected()) {
        hilight(control);
    }
}

void GUI::releaseKeyboard() {
    if (_activeControl) {
        auto &control = _activeControl->get();
        if (control.type() == ControlType::ListBox) {
            static_cast<ListBox &>(control).loseKeyboard();
        } else if (_hilightFollowsKeyboard) {
            unhilight(control);
        }
    }
    _activeControl.reset();
}

void GUI::setActiveControl(Control &control) {
    if (holdsKeyboard(control)) {
        return;
    }
    releaseKeyboard();
    _activeControl = control;
    // The list holds the keyboard before it selects, so a row handler giving
    // it the keyboard again changes nothing.
    if (control.type() == ControlType::ListBox) {
        static_cast<ListBox &>(control).takeKeyboard();
    }
}

void GUI::selectActiveControl(Control &control) {
    if (holdsKeyboard(control)) {
        return;
    }
    setActiveControl(control);
    hilight(control);
}

void GUI::enterListSelection(Control &control) {
    if (control.type() == ControlType::ListBox && static_cast<ListBox &>(control).takeSelectionEntered()) {
        onEntered(control.tag());
    }
    if (control.type() == ControlType::IconChain && static_cast<IconChain &>(control).takeFocusEntered()) {
        onEntered(control.tag());
    }
}

void GUI::enterList(Control &control, const glm::ivec2 &coords) {
    if (control.type() != ControlType::ListBox) {
        return;
    }
    auto &list = static_cast<ListBox &>(control);
    bool entered = list.takeSelectionEntered();
    if (!_listEntered && !holdsKeyboard(list) && list.hasSelectableItemAt(coords.x, coords.y)) {
        _listEntered = true;
        entered = true;
        if (list.takesKeyboardOnHover()) {
            setActiveControl(list);
        }
    }
    // Reaching a row and moving the selection onto it at once sound once.
    if (entered) {
        onEntered(list.tag());
    }
}

bool GUI::holdsKeyboard(const Control &control) const {
    return _activeControl && &_activeControl->get() == &control;
}

int GUI::unusedControlId() const {
    int id {0};
    for (const auto &control : _controls) {
        id = std::max(id, control->id() + 1);
    }
    return id;
}

std::optional<std::reference_wrapper<Control>> GUI::findControlById(int id) const {
    if (id < 0) {
        return std::nullopt;
    }
    for (auto &control : _controls) {
        if (control->id() == id) {
            return *control;
        }
    }
    return std::nullopt;
}

// A disabled control is passed over along the same direction; links that only
// lead round disabled controls lead nowhere.
// The arrow keys stop on buttons of every kind, lists, charts and sliders.
static bool isArrowStop(const Control &control) {
    switch (control.type()) {
    case ControlType::Button:
    case ControlType::ToggleButton:
    case ControlType::ImageButton:
    case ControlType::Slider:
    case ControlType::ListBox:
    case ControlType::IconChain:
        return true;
    default:
        return false;
    }
}

std::optional<std::reference_wrapper<Control>> GUI::moveTarget(const Control &control, Control::MoveDirection direction, bool visibleOnly) const {
    const auto takes = [visibleOnly](const Control &target) {
        return !target.isDisabled() && (!visibleOnly || target.isVisible());
    };
    std::reference_wrapper<const Control> from = control;
    for (size_t step = 0; step < _controls.size(); ++step) {
        auto next = findControlById(from.get().moveTo(direction));
        if (!next || &next->get() == &control) {
            return std::nullopt;
        }
        if (!isArrowStop(next->get())) {
            if (visibleOnly && !takes(next->get())) {
                return std::nullopt;
            }
            return next;
        }
        if (takes(next->get())) {
            return next;
        }
        from = next->get();
    }
    return std::nullopt;
}

bool GUI::isPointerOver(const Control &control) const {
    auto ctrlCoords = controlCoordinates(control, _pointerPosition.x, _pointerPosition.y);
    return control.isVisible() && control.extent().contains(ctrlCoords.x, ctrlCoords.y);
}

bool GUI::hasSelectableControlAt(int x, int y) const {
    return findControlAt(x, y, [this](const auto &control) { return takesPress(control); }).has_value();
}

std::optional<std::reference_wrapper<Control>> GUI::selectableParent(const Control &control) const {
    for (auto parent = _layoutParents.find(&control); parent != _layoutParents.end(); parent = _layoutParents.find(parent->second)) {
        auto &candidate = *parent->second;
        if (candidate.isSelectable()) {
            if (!candidate.isVisible() || candidate.isDisabled()) {
                return std::nullopt;
            }
            return candidate;
        }
    }
    return std::nullopt;
}

bool GUI::releasedOver(const Control &pressed, int x, int y) const {
    auto control = findControlAt(x, y, [this](const auto &control) { return takesPress(control); });
    auto owner = control ? selectableParent(control->get()) : std::nullopt;
    return control && (&control->get() == &pressed || (owner && &owner->get() == &pressed));
}

bool GUI::takesPress(const Control &control) const {
    return control.isSelectable() || selectableParent(control).has_value();
}

bool GUI::takesPointer(const Control &control) const {
    if (control.isSelectable()) {
        return control.isSelectedOnHover();
    }
    auto parent = selectableParent(control);
    return parent && parent->get().isSelectedOnHover();
}

std::optional<std::reference_wrapper<Control>> GUI::keyboardOwner(Control &hovered) const {
    if (hilightFollowsKeyboard(hovered)) {
        return hovered;
    }
    if (auto parent = selectableParent(hovered); parent && hilightFollowsKeyboard(parent->get())) {
        return parent;
    }
    return std::nullopt;
}

std::optional<std::reference_wrapper<Control>> GUI::pointerTarget(const std::optional<std::reference_wrapper<Control>> &hit) const {
    if (!hit || hit->get().isSelectable()) {
        return hit;
    }
    return selectableParent(hit->get());
}

std::optional<std::reference_wrapper<Control>> GUI::tooltipSource(const std::optional<std::reference_wrapper<Control>> &hit) const {
    if (!hit || !hit->get().tooltip().empty()) {
        return hit;
    }
    for (auto parent = _layoutParents.find(&hit->get()); parent != _layoutParents.end(); parent = _layoutParents.find(parent->second)) {
        if (!parent->second->tooltip().empty()) {
            return *parent->second;
        }
    }
    return hit;
}

std::optional<std::reference_wrapper<Control>> GUI::findControlAt(int x, int y,
                                                                  const std::function<bool(const Control &)> &test) const {
    if (!_rootControl) {
        return std::nullopt;
    }
    // A control is drawn over its parent, so where both are under the point
    // the child is found: an arrow lying on the row it steps takes the
    // pointer there. Among siblings the one drawn last is found first.
    auto find = [&](auto &self, Control &control) -> Control * {
        auto &children = control.children();
        for (auto child = children.rbegin(); child != children.rend(); ++child) {
            if (auto found = self(self, child->get())) {
                return found;
            }
        }
        auto ctrlCoords = controlCoordinates(control, x, y);
        if (control.isVisible() && !control.isDisabled() &&
            control.extent().contains(ctrlCoords.x, ctrlCoords.y) &&
            test(control)) {
            return &control;
        }
        return nullptr;
    };
    if (auto found = find(find, _rootControl->get())) {
        return *found;
    }
    return std::nullopt;
}

void GUI::update(float dt) {
    if (!_rootControl) {
        return;
    }
    _rootControl->get().update(dt);
}

void GUI::render() {
    updateButtonHints();
    updateButtonPictures();
    withRenderPass([this](IRenderPass &pass) {
        if (_background) {
            renderBackground(pass);
        }
        if (!_rootControl) {
            return;
        }
        const glm::ivec2 screenSize {_options.width, _options.height};
        auto renderControls = [this, &screenSize, &pass]() {
            std::queue<std::pair<std::reference_wrapper<Control>, glm::ivec2>> controls;
            controls.push({*_rootControl, renderOffset(_rootControl->get())});
            while (!controls.empty()) {
                auto &[controlWrapper, offset] = controls.front();
                auto &control = controlWrapper.get();
                control.render(screenSize, offset, pass);
                for (auto &child : control.children()) {
                    controls.push({child, renderOffset(child)});
                }
                controls.pop();
            }
        };
        if (_clipToRoot) {
            const Control &root = _rootControl->get();
            const glm::ivec2 offset = renderOffset(root);
            const auto &extent = root.extent();
            withScissorRect(_graphicsSvc.context, screenSize,
                            {extent.left + offset.x, extent.top + offset.y, extent.width, extent.height},
                            renderControls);
        } else {
            renderControls();
        }
        renderHintedButtons(pass);
        renderDragged(screenSize, pass);
    });
}

// A picture is a little lower than its control, up to a set size. It stands just
// before the control's words. On a control without any it lies at the left, near
// the top of a high one, or beside one too narrow for it.
void GUI::renderHintedButtons(IRenderPass &pass) {
    static constexpr float kLargestSide = 22.0f;
    static constexpr float kShareOfHeight = 0.8f;
    if (!_buttonPictures) {
        return;
    }
    // A control more than one button would click shows the first's.
    std::set<const Control *> shown;
    for (const auto &hint : _buttonHints) {
        const auto control = hint.drawn ? hintedControl(hint) : nullptr;
        if (!control || !shown.insert(control.get()).second) {
            continue;
        }
        const auto &extent = control->extent();
        const int side = static_cast<int>(std::min(kShareOfHeight * extent.height, kLargestSide * scale()));
        const auto picture = _buttonPictures->get(hint.button, {side, side});
        if (!picture) {
            continue;
        }
        glm::ivec2 place;
        if (const auto words = control->textLeft()) {
            place = {*words - side - side / 4, extent.top + (extent.height - side) / 2};
        } else {
            const int margin = (std::min(extent.height, 2 * side) - side) / 2;
            const bool fits = extent.width >= 5 * side / 2;
            place = {extent.left + (fits ? margin : -side - margin), extent.top + margin};
        }
        pass.drawImage(*picture, renderOffset(*control) + place, {side, side});
    }
}

void GUI::renderDragged(const glm::ivec2 &screenSize, IRenderPass &pass) {
    if (!_dragging || !_mouseCapture) {
        return;
    }
    // The control stays drawn where it lies, and is drawn again with its
    // centre on the pointer; what it carries keeps its place on it.
    auto &dragged = _mouseCapture->get();
    const auto &extent = dragged.extent();
    const glm::ivec2 offset = renderOffset(dragged);
    const glm::ivec2 centre = offset + glm::ivec2(extent.left + extent.width / 2, extent.top + extent.height / 2);
    const glm::ivec2 shift = _pointerPosition - centre;
    dragged.render(screenSize, offset + shift, pass);
    for (auto &carried : dragged.dragCarried()) {
        carried.get().render(screenSize, renderOffset(carried.get()) + shift, pass);
    }
}

void GUI::withRenderPass(const std::function<void(IRenderPass &)> &block) {
    _graphicsSvc.context.withBlendMode(BlendMode::Normal, [this, &block]() {
        auto retroPass = RetroRenderPass(
            _options,
            _graphicsSvc.context,
            _graphicsSvc.shaderRegistry,
            _graphicsSvc.statistic,
            _graphicsSvc.meshRegistry,
            _graphicsSvc.textureRegistry,
            _graphicsSvc.uniforms);
        auto pbrPass = PBRRenderPass(
            _options,
            _graphicsSvc.context,
            _graphicsSvc.shaderRegistry,
            _graphicsSvc.statistic,
            _graphicsSvc.meshRegistry,
            _graphicsSvc.pbrTextures,
            _graphicsSvc.textureRegistry,
            _graphicsSvc.uniforms);
        auto &pass = _options.pbr ? static_cast<IRenderPass &>(pbrPass)
                                  : static_cast<IRenderPass &>(retroPass);
        block(pass);
    });
}

void GUI::renderBackground(IRenderPass &pass) {
    // The background is a surround, not part of the control layout. It covers
    // the screen without changing its shape: as large as that takes, or, with
    // a span, at the layout's scale where that is enough.
    const glm::vec2 span = _backgroundSpan.value_or(glm::vec2(1.0f));
    float factor = std::max(_options.width / (_resolutionX * span.x),
                            _options.height / (_resolutionY * span.y));
    if (_backgroundSpan) {
        factor = std::max(factor, scaledFactor());
    }
    const glm::ivec2 size {
        static_cast<int>(std::ceil(_resolutionX * span.x * factor)),
        static_cast<int>(std::ceil(_resolutionY * span.y * factor))};
    pass.drawImage(
        *_background,
        {(_options.width - size.x) / 2, (_options.height - size.y) / 2},
        size);
}

void GUI::clearSelection() {
    // A GUI put away mid-press gives the press up with its selection: the
    // pressed control is released away from itself, so it clicks nothing and
    // a scroll bar held on it lets go.
    _dragging = false;
    _rightCapture.reset();
    if (_mouseCapture) {
        auto &pressed = _mouseCapture->get();
        _mouseCapture.reset();
        auto ctrlCoords = controlCoordinates(pressed, _pointerPosition.x, _pointerPosition.y);
        pressed.handleMouseUp(ctrlCoords.x, ctrlCoords.y, false, 1);
    }
    if (_selection) {
        unhilight(_selection->get());
    }
    setHovered(std::nullopt);
    _tooltip.closePanel(*this);
}

std::shared_ptr<Control> GUI::findControl(const std::string &tag) const {
    auto found = _tagToControl.find(tag);
    return found != _tagToControl.end() ? found->second : nullptr;
}

std::unique_ptr<Control> GUI::newControl(
    ControlType type,
    std::string tag) {
    std::unique_ptr<Control> control;
    switch (type) {
    case ControlType::Panel:
        control = std::make_unique<Panel>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::Label:
        control = std::make_unique<Label>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::ImageButton:
        control = std::make_unique<ImageButton>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::Button:
        control = std::make_unique<Button>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::ToggleButton:
        control = std::make_unique<ToggleButton>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::Slider: {
        // A slider's step sounds as entering a control does.
        auto slider = std::make_unique<Slider>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        Slider &stepped = *slider;
        slider->setOnStep([this, &stepped]() { onEntered(stepped.tag()); });
        control = std::move(slider);
        break;
    }
    case ControlType::ScrollBar:
        control = std::make_unique<ScrollBar>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::ProgressBar:
        control = std::make_unique<ProgressBar>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::ListBox:
        control = std::make_unique<ListBox>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    case ControlType::IconChain:
        control = std::make_unique<IconChain>(*this, _sceneGraphs, _graphicsSvc, _resourceSvc);
        break;
    default:
        debug(LogChannel::GUI, "Unsupported control type: %d", static_cast<int>(type));
        return nullptr;
    }

    control->setTag(tag);

    return control;
}

void GUI::addControlToFront(std::shared_ptr<Control> control, ControlCoordinates coordinates) {
    if (coordinates == ControlCoordinates::Authored) {
        applyControlLayout(*control);
    } else {
        _screenControls.insert(control);
    }
    _rootControl->get().addChildToFront(*control);
    _tagToControl.insert({control->tag(), control});
    _controls.push_back(std::move(control));
}

void GUI::addControlToBack(std::shared_ptr<Control> control, ControlCoordinates coordinates) {
    if (coordinates == ControlCoordinates::Authored) {
        applyControlLayout(*control);
    } else {
        _screenControls.insert(control);
    }
    _rootControl->get().addChildToBack(*control);
    _tagToControl.insert({control->tag(), control});
    _controls.push_back(std::move(control));
}

} // namespace gui

} // namespace reone
