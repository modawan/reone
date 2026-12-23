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

#include <gmock/gmock.h>

#include "reone/gui/di/services.h"
#include "reone/gui/guis.h"

namespace reone {

namespace gui {

class MockGUI : public IGUI, boost::noncopyable {
public:
    MockGUI();
    ~MockGUI() override;

    MOCK_METHOD(void, load, (const resource::Gff &), (override));

    MOCK_METHOD(bool, handle, (const input::Event &), (override));
    MOCK_METHOD(void, update, (float), (override));
    MOCK_METHOD(void, render, (), (override));
    MOCK_METHOD(void, withRenderPass, (const std::function<void(scene::IRenderPass &)> &), (override));

    MOCK_METHOD(void, clearSelection, (), (override));
    MOCK_METHOD(std::optional<std::reference_wrapper<Control>>, activeControl, (), (const override));
    MOCK_METHOD(void, setActiveControl, (Control &), (override));
    MOCK_METHOD(void, selectActiveControl, (Control &), (override));
    MOCK_METHOD(void, clearActiveControl, (), (override));
    MOCK_METHOD(void, setHilightFollowsKeyboard, (bool), (override));
    MOCK_METHOD(void, setArrowWalkVisibleOnly, (bool), (override));
    MOCK_METHOD(bool, keyRepeatStopped, (), (const override));
    MOCK_METHOD(void, setKeyRepeatStopped, (bool), (override));
    MOCK_METHOD(std::optional<std::reference_wrapper<Control>>, moveTarget, (const Control &, Control::MoveDirection, bool), (const override));
    MOCK_METHOD(void, hoverOnOpening, (glm::ivec2), (override));
    MOCK_METHOD(std::optional<std::reference_wrapper<const Control>>, hoveredControl, (), (const override));

    MOCK_METHOD(Control &, rootControl, (), (override));

    MOCK_METHOD(const glm::ivec2 &, rootOffset, (), (const override));
    MOCK_METHOD(const glm::ivec2 &, controlOffset, (), (const override));
    MOCK_METHOD(float, scale, (), (const override));
    MOCK_METHOD(float, textScale, (), (const override));
    float textLayoutScale(float horizontalScale, float verticalScale) const override {
        return std::min(horizontalScale, verticalScale);
    }
    MOCK_METHOD(float, borderScale, (), (const override));
    float listScale() const override { return 1.0f; }
    MOCK_METHOD(bool, imageButtonTextPulses, (), (const override));
    MOCK_METHOD(float, pulsingAlpha, (), (const override));
    float arrowPulsingAlpha() const override { return 1.0f; }
    double textureTime() const override { return 0.0; }
    const FillRules &fillRules() const override {
        static const FillRules rules;
        return rules;
    }
    bool sceneRenderEnabled() const override { return true; }

    MOCK_METHOD(void, setEventListener, (IGUIEventListener & listener), (override));
    MOCK_METHOD(void, setResolution, (int, int), (override));
    MOCK_METHOD(void, setScaling, (ScalingMode), (override));
    MOCK_METHOD(void, setTextScale, (float), (override));
    MOCK_METHOD(void, setImageButtonTextPulses, (bool), (override));
    MOCK_METHOD(void, setFillRules, (FillRules), (override));
    MOCK_METHOD(void, setControlScaling, (const std::string &, ScalingMode), (override));
    MOCK_METHOD(void, setSelectedTextColor, (glm::vec3), (override));
    MOCK_METHOD(void, setActiveTextColor, (ControlType, std::optional<glm::vec3>), (override));
    MOCK_METHOD(std::optional<ActiveTextColor>, activeTextColor, (ControlType), (const override));
    MOCK_METHOD(void, setBackground, (std::shared_ptr<graphics::Texture>), (override));
    MOCK_METHOD(void, setBackgroundSpan, (std::optional<glm::vec2>), (override));
    MOCK_METHOD(bool, hasBackground, (), (const override));
    MOCK_METHOD(void, setClipToRoot, (bool), (override));
    MOCK_METHOD(bool, smallFonts, (), (const override));
    MOCK_METHOD(void, setSmallFonts, (bool), (override));
    MOCK_METHOD(void, refreshLayout, (), (override));

    MOCK_METHOD(std::unique_ptr<Control>, newControl, (ControlType, std::string), (override));
    MOCK_METHOD(void, addControlToFront, (std::shared_ptr<Control>, ControlCoordinates), (override));
    MOCK_METHOD(void, addControlToBack, (std::shared_ptr<Control>, ControlCoordinates), (override));

    MOCK_METHOD(std::shared_ptr<Control>, findControl, (const std::string &), (const override));
    MOCK_METHOD(bool, hasSelectableControlAt, (int, int), (const override));
    MOCK_METHOD(bool, isPointerOver, (const Control &), (const override));
    MOCK_METHOD(int, unusedControlId, (), (const override));
    MOCK_METHOD((std::optional<std::reference_wrapper<Control>>), findControlById, (int), (const override));
};

class MockGUIs : public IGUIs, boost::noncopyable {
public:
    MockGUIs();
    ~MockGUIs() override;

    MOCK_METHOD(void, clear, (), (override));
    MOCK_METHOD(void, setFillRules, (FillRules), (override));
    MOCK_METHOD(void, setSmallFonts, (bool), (override));
    MOCK_METHOD(std::string, fontName, (const std::string &), (const override));
    MOCK_METHOD(std::shared_ptr<IGUI>, get, (const std::string &, std::function<void(IGUI &)>), (override));
    MOCK_METHOD(std::shared_ptr<IGUI>, load, (const std::string &, std::function<void(IGUI &)>), (override));
    MOCK_METHOD(void, updateClock, (float), (override));

    Tooltip &tooltip() override { return _tooltip; }

private:
    graphics::GraphicsOptions _graphicsOptions;
    Tooltip _tooltip {_graphicsOptions};
};

class TestGUIModule : boost::noncopyable {
public:
    void init() {
        _guis = std::make_unique<MockGUIs>();
        _services = std::make_unique<GUIServices>(*_guis);
    }

    MockGUIs &guis() {
        return *_guis;
    }

    GUIServices &services() {
        return *_services;
    }

private:
    std::unique_ptr<MockGUIs> _guis;

    std::unique_ptr<GUIServices> _services;
};

} // namespace gui

} // namespace reone
