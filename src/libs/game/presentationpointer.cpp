/*
 * Copyright (c) 2020-2026 The reone project contributors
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

#include "reone/game/presentationpointer.h"

namespace reone::game {

void PresentationPointer::setType(resource::CursorType type) {
    if (_type == type)
        return;
    // The type left gives up the system cursor; the new type takes it once
    // it is drawn.
    if (_cursor) {
        _cursor->leaveSystemCursor();
    }
    _cursor = type == resource::CursorType::None ? nullptr : _cursors.get(type);
    _type = type;
    // Each type keeps a cursor of its own, which takes up where the pointer
    // is and whether it is pressed.
    if (_cursor) {
        _cursor->setPosition(_position);
        _cursor->setPressed(_pressed);
    }
}

void PresentationPointer::setPosition(glm::ivec2 position) {
    _position = position;
    if (_cursor)
        _cursor->setPosition(position);
}

void PresentationPointer::setPressed(bool pressed) {
    _pressed = pressed;
    if (_cursor)
        _cursor->setPressed(pressed);
}

void PresentationPointer::setWindowScale(glm::vec2 scale, float density) {
    _windowScale = scale;
    _density = density;
}

void PresentationPointer::render(const graphics::GraphicsOptions &options, bool hidden) {
    if (options.systemCursor && _overlayHoldsMouse) {
        if (_cursor) {
            _cursor->leaveSystemCursor();
        }
        return;
    }
    if (!_cursor) {
        if (options.systemCursor) {
            graphics::showDefaultSystemCursor();
        }
        return;
    }
    if (hidden)
        return;
    // The pointer grows with the screen and the GUI scale as the HUD does,
    // times its own scale.
    float scale = std::min(options.width / 800.0f, options.height / 600.0f) * options.guiScale * options.cursorScale;
    if (options.systemCursor && _cursor->showAsSystemCursor(_windowScale * scale, _density)) {
        _systemCursorShown = true;
        return;
    }
    _cursor->render(scale);
}

resource::CursorType contextualCursor(ObjectType type, bool dead, bool hostile) {
    using resource::CursorType;
    switch (type) {
    case ObjectType::Creature:
        return dead ? CursorType::Pickup : (hostile ? CursorType::Attack : CursorType::Talk);
    case ObjectType::Door:
        return CursorType::Door;
    case ObjectType::Placeable:
        return CursorType::Pickup;
    default:
        return CursorType::Default;
    }
}

} // namespace reone::game
