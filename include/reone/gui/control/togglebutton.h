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

#include "button.h"

namespace reone {

namespace gui {

class ToggleButton : public Button {
public:
    ToggleButton(
        IGUI &gui,
        scene::ISceneGraphs &sceneGraphs,
        graphics::GraphicsServices &graphicsSvc,
        resource::ResourceServices &resourceSvc) :
        Button(
            gui,
            ControlType::ToggleButton,
            sceneGraphs,
            graphicsSvc,
            resourceSvc) {
    }

    /**
     * Loads the button and the frames it shows while on: the SELECTED and
     * HILIGHTSELECTED borders.
     */
    void load(const resource::generated::GUI_BASECONTROL &gui, bool protoItem = false) override;

    using Button::setPresentationScale;
    void setPresentationScale(float frameLayoutScale, float textLayoutScale) override;

    const glm::vec3 &getBorderColor() const override;
    /**
     * The part the inner extents of its border, hilight and on frames share;
     * a checkbox's text, beside its box, takes the whole area.
     */
    Extent innerExtent(const Extent &area) const override;

    void toggle();
    /** Turns the button on or off. */
    void setOn(bool on) { _on = on; }

    bool isOn() const { return _on; }

    void setOnColor(const glm::vec3 &color);

    /**
     * The button is drawn as a checkbox: its borders in a box at its left and
     * its text beside the box, both in \p color. While the button is
     * selected its borders take \p hilightColor, and its text its selected
     * colour, the hilight's unless one is set. All of it still takes clicks.
     */
    void showAsCheckBox(const glm::vec3 &color, const glm::vec3 &hilightColor);

    Extent borderExtent() const override;
    Extent textExtent() const override;

protected:
    const std::shared_ptr<Border> &shownBorder() const override;
    const std::shared_ptr<Border> &shownHilight() const override;

private:
    bool _on {false};
    bool _checkBox {false};
    /** How many screen pixels each authored pixel of the layout covers. */
    float _layoutScale {1.0f};
    std::optional<glm::vec3> _onColor;
    std::shared_ptr<Border> _onBorder;  /**< drawn while on, in place of the border */
    std::shared_ptr<Border> _onHilight; /**< drawn while on, in place of the hilight */

    /** Gives the on frames the presentation scale, and the inner offsets, of the frames they replace. */
    void scaleOwnFrames() override;
};

} // namespace gui

} // namespace reone
