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

#pragma once

#include "reone/graphics/cursor.h"
#include "reone/graphics/options.h"
#include "reone/resource/provider/cursors.h"
#include "types.h"

namespace reone::game {

/** One software pointer for a local presentation surface.
 * The provider and graphics options outlive the surface. Screens do not own
 * pointers: the surface draws this once, after its screens and modal overlays.
 */
class PresentationPointer {
public:
    explicit PresentationPointer(resource::ICursors &cursors) : _cursors(cursors) {}

    /**
     * Shows the pointer of \p type, at the pointer's position and pressed
     * or not as the pointer is.
     */
    void setType(resource::CursorType type);
    resource::CursorType type() const { return _type; }
    void setPosition(glm::ivec2 position);
    /** Where the pointer last moved to, in screen coordinates. */
    glm::ivec2 position() const { return _position; }
    void setPressed(bool pressed);
    /**
     * The window units per screen unit, across and down, and the window's
     * pixels per unit, which the system cursor is made for.
     */
    void setWindowScale(glm::vec2 scale, float density);
    /**
     * While the developer overlay holds the mouse, a pointer shown as the
     * system's cursor leaves the system cursor to the overlay, and is not
     * drawn either.
     */
    void setOverlayHoldsMouse(bool holds) { _overlayHoldsMouse = holds; }
    /** The pointer shows as the system's cursor only once drawn this frame. */
    void beginFrame() { _systemCursorShown = false; }
    /**
     * Draw the pointer, unless \p hidden: as the system's own cursor, with
     * the system cursor option on and where the system can show it, else
     * drawn over the frame, at the size GraphicsOptions::cursorScale gives
     * it. A pointer of no type shows the system's own default image.
     */
    void render(const graphics::GraphicsOptions &options, bool hidden);
    /** Whether the pointer shows as the system's cursor this frame. */
    bool showsSystemCursor() const { return _systemCursorShown; }

private:
    resource::ICursors &_cursors;
    resource::CursorType _type {resource::CursorType::None};
    std::shared_ptr<graphics::Cursor> _cursor;
    glm::ivec2 _position {0};
    bool _pressed {false};
    glm::vec2 _windowScale {1.0f};
    float _density {1.0f};
    bool _systemCursorShown {false};
    bool _overlayHoldsMouse {false};
};

/** Existing cursor decision for an already selected object; performs no picking. */
resource::CursorType contextualCursor(ObjectType type, bool dead, bool hostile);

} // namespace reone::game
