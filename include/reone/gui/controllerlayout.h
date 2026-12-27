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

#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "reone/input/event.h"
#include "reone/resource/parser/gff/gui.h"

namespace reone {

namespace gui {

/**
 * How a layout made for a controller takes the place of the one a screen is
 * written for. It has labels, each beside the picture of a controller's
 * button, where the screen's own has buttons, and rows of buttons where it has
 * lists.
 */
struct ControllerLayout {
    /** A control of the screen's layout, and the one of the controller's whose place and look it takes. */
    struct Stand {
        std::string tag;
        std::string source;
        /** It keeps the text it has in the screen's layout. */
        bool ownText {false};
    };
    /** Where a control of either layout, or the panel, goes. */
    struct Place {
        std::string tag;
        glm::ivec4 rect; /**< left, top, width and height */
        /** The control lies behind the others. */
        bool behind {false};
        /** The control whose box, and font, it takes; empty for its own. */
        std::string look;
    };
    /** A list, which takes the place of the rows from one to another. */
    struct Rows {
        std::string list;
        std::string first;
        std::string last;
    };
    /**
     * A picture that shows while a control it goes with does, and keeps its
     * place beside the first of them, and the controller's button that clicks
     * the control. Of several, each press clicks the next that can be clicked
     * after the one chosen (IGUI::setChosenControl); with none, the control
     * holding the keyboard.
     */
    struct Hint {
        /** The picture's tag; empty for none. */
        std::string picture;
        std::vector<std::string> controls;
        /** The button; none for a picture that only follows the control. */
        input::KeyCode button {input::KeyCode::Unknown};
        /** With any, a press clicks the control in the place here of the one that holds the keyboard. */
        std::vector<std::string> focused;
        /** The button is drawn on the control it clicks, as the layout has no picture of it. */
        bool drawn {false};
    };

    /** The name of the controller's layout; empty where the screen keeps its own, and only the hints, the columns and the lists to scroll count. */
    std::string resRef;
    /** The size of the screen it is made for; none when it goes on the screen the other is made for. */
    std::optional<glm::ivec2> canvas;
    std::vector<Stand> stands;
    std::vector<Place> places;
    std::vector<Rows> rows;
    /** The controls that stay as the screen's layout has them, and in its place on the panel. */
    std::vector<std::string> kept;
    /** Controls one above another, which the arrow keys go up and down through and round. */
    std::vector<std::vector<std::string>> columns;
    std::vector<Hint> hints;
    /**
     * Buttons below a list, or below lists of which one shows at a time,
     * which no arrow of the layout leads to: Down goes from the end of the
     * list, or an empty one, to the first and on to the next, and Up back;
     * Right and Left go from one to another. South clicks the one that holds
     * the keyboard.
     */
    struct Below {
        std::vector<std::string> lists;
        std::vector<std::string> buttons;
    };
    std::optional<Below> below;
    /** The controls of the controller's layout that show nothing. */
    std::vector<std::string> hidden;
    /** The lists the right stick scrolls: the first of them that shows. */
    std::vector<std::string> scrolled;
};

/**
 * The layout a screen loads with a controller: the controller's, with every
 * control of the screen's own that it lacks.
 *
 * One that \p rules places or gives another control's place goes there. One
 * named as a label of the controller's layout but for its kind, as BTN_BACK
 * and LBL_BACK, takes the label's place and text. Any other is kept off the
 * screen, where nothing shows or reaches it. A control both layouts have
 * keeps the kind the screen expects.
 */
resource::generated::GUI adaptControllerLayout(
    resource::generated::GUI controller,
    const resource::generated::GUI &keyboard,
    const ControllerLayout &rules);

} // namespace gui

} // namespace reone
