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

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <unordered_set>

#include "reone/graphics/di/services.h"
#include "reone/graphics/options.h"
#include "reone/input/event.h"
#include "reone/resource/di/services.h"
#include "reone/resource/parser/gff/gui.h"

#include "buttonpictures.h"
#include "control.h"
#include "controllerlayout.h"

namespace reone {

namespace scene {

class ISceneGraphs;

} // namespace scene

namespace gui {

class ListBox;
class Tooltip;

constexpr int kDefaultResolutionX = 640;
constexpr int kDefaultResolutionY = 480;

class IGUIEventListener {
public:
    virtual ~IGUIEventListener() = default;

    virtual void onClick(const std::string &control) = 0;
    virtual void onSelectionChanged(const std::string &control, bool selected) = 0;
    /**
     * The pointer came onto \p control or, for a list, reached one of its rows
     * while the list does not hold the keyboard, or moved its selection to
     * another of its rows.
     */
    virtual void onEntered(const std::string &control) = 0;
};

/**
 * The time every GUI is drawn by: the art that cycles through frames, and
 * the opacities of the pulses. The hilight pulse, which pulsing borders,
 * images and texts are drawn with, falls from 1 to 0.4 over 0.75 s, rises
 * back over the next 0.75 s, and repeats; the scroll-arrow pulse, which every
 * list's scroll arrows are drawn with, does the same down to 0.2. Controls
 * outside a GUI's tree, as a list's rows and scroll bars, keep the same time.
 */
class GUIClock {
public:
    /** Advances the clock by dt seconds: the art's time, then both pulses, the arrows' first. */
    void update(float dt) {
        _textureTime += dt;
        _arrows.update(dt);
        _hilights.update(dt);
    }

    /**
     * The seconds the clock has run for: the frame cycling art shows
     * (graphics::getCycleFrame), and the time held presses repeat by.
     */
    double textureTime() const { return _textureTime; }

    /** The hilight pulse's opacity now, 0.4 to 1. */
    float value() const { return _hilights.value; }
    /** The scroll-arrow pulse's opacity now, 0.2 to 1. */
    float arrowValue() const { return _arrows.value; }

private:
    /** Seconds a pulse takes to fall, or to rise. */
    static constexpr float kHalfPeriod = 0.75f;

    struct Pulse {
        /** The opacity at the bottom of the pulse. */
        float low;
        /** The opacity now. */
        float value {1.0f};
        /** Seconds left before the pulse turns. */
        float timeLeft {kHalfPeriod};
        /** Whether the opacity is rising; it starts falling from 1. */
        bool rising {false};

        void update(float dt) {
            timeLeft -= dt;
            while (timeLeft <= 0.0f) {
                rising = !rising;
                timeLeft += kHalfPeriod;
            }
            const float progress = (kHalfPeriod - timeLeft) / kHalfPeriod;
            value = rising ? low + (1.0f - low) * progress : 1.0f - (1.0f - low) * progress;
        }
    };

    double _textureTime {0.0};
    Pulse _hilights {0.4f};
    Pulse _arrows {0.2f};
};

/** What the text of an active control of a type is drawn in (IGUI::setActiveTextColor). */
struct ActiveTextColor {
    /** The colour; none for the control's own text colour. */
    std::optional<glm::vec3> color;
};

class IGUI {
public:
    enum class ScalingMode {
        Center,
        CenterHorizontal,
        PositionRelativeToCenter,
        /** Uniformly scales a control around the authored and screen centres. */
        ScaledRelativeToCenter,
        /** Uniformly fits the authored layout, centred horizontally and anchored to the top. */
        ScaledTopCenter,
        /** Uniformly fits the authored layout in the screen. The game-GUI default. */
        Scaled
    };

    enum class ControlCoordinates {
        Authored,
        Screen
    };

    virtual ~IGUI() = default;

    virtual void load(const resource::Gff &gui) = 0;

    virtual bool handle(const input::Event &event) = 0;
    virtual void update(float dt) = 0;
    virtual void render() = 0;
    /** Runs \p block in normal blending with the render pass the GUI's controls draw with. */
    virtual void withRenderPass(const std::function<void(scene::IRenderPass &)> &block) = 0;

    /** The GUI stops being shown: the control under the pointer is left, and a tooltip shown goes. */
    virtual void clearSelection() = 0;

    /**
     * The control holding the keyboard, if any: the one a screen gave it to,
     * or the last control the pointer came onto that takes the keyboard on
     * hover.
     */
    virtual std::optional<std::reference_wrapper<Control>> activeControl() const = 0;
    /**
     * Gives the keyboard to \p control, silently and without selecting it;
     * the control holding it before loses it, and its hilight on a GUI whose
     * hilight follows the keyboard, unless it is a list. A list taking it then selects as
     * ListBox::takeKeyboard does. Nothing changes when \p control holds the
     * keyboard already.
     */
    virtual void setActiveControl(Control &control) = 0;
    /**
     * Gives the keyboard to \p control as setActiveControl does and selects
     * it, without the sound of entering it. Nothing changes when \p control
     * holds the keyboard already.
     */
    virtual void selectActiveControl(Control &control) = 0;
    /**
     * No control holds the keyboard; the one holding it loses its hilight
     * on a GUI whose hilight follows the keyboard, unless it is a list.
     */
    virtual void clearActiveControl() = 0;
    /**
     * Makes the hilight of a control that takes the keyboard on hover, other
     * than a list, follow the keyboard: such a control takes the keyboard as
     * the pointer comes onto it, sounding unless it is hilighted; it stays
     * hilighted after the pointer leaves it, until another control takes the
     * keyboard; and coming back onto it is silent. A list keeps its hilight on the pointer and
     * takes the keyboard by its rows.
     */
    virtual void setHilightFollowsKeyboard(bool follows) = 0;
    /**
     * Whether the arrow keys walk as KotOR's do, passing over a hidden control
     * as well as a disabled one (moveTarget's visibleOnly). Off, as in TSL.
     */
    virtual void setArrowWalkVisibleOnly(bool visibleOnly) = 0;
    /**
     * Whether a held arrow key wrapped one of the GUI's lists round: the
     * key's repeats then move none of its lists until a key is pressed again
     * (ListBox::selectAdjacentItem).
     */
    virtual bool keyRepeatStopped() const = 0;
    virtual void setKeyRepeatStopped(bool stopped) = 0;
    /**
     * The control the arrow key of \p direction moves the keyboard to from
     * \p control: the one its link names, or past a disabled one the next
     * along the same direction. A link to a control the keys don't move
     * through (a label, a panel, a bar) ends the walk there, and that control
     * takes the keyboard even when disabled. None when the links lead to no
     * control or back to \p control.
     *
     * @param visibleOnly KotOR's walk: it also passes over a hidden control,
     *        and a control it ends on takes the keyboard only when enabled
     *        and shown. TSL's passes over a disabled control only.
     */
    virtual std::optional<std::reference_wrapper<Control>> moveTarget(const Control &control, Control::MoveDirection direction, bool visibleOnly = false) const = 0;
    /**
     * The GUI comes up with the pointer at \p pointer, in screen coordinates.
     * The control hovered before loses its hilight, unless it holds the
     * keyboard on a GUI whose hilight follows it. The control under the
     * pointer is hovered: it is hilighted, sounding as it is entered unless it
     * was, but takes no keyboard. One other than a list that takes the
     * keyboard on hover on such a GUI takes the hilight from the control
     * holding the keyboard, which keeps it (a list draws its selected row
     * without its hilight), and gives it back if the pointer leaves it before
     * moving on it. The tooltip is left as it is: the pointer comes onto a
     * control for it only by moving.
     */
    virtual void hoverOnOpening(glm::ivec2 pointer) = 0;
    /**
     * The control the pointer hovers, if any: the one under it, or that
     * control's selectable parent when it takes no clicks.
     */
    virtual std::optional<std::reference_wrapper<const Control>> hoveredControl() const = 0;

    virtual Control &rootControl() = 0;

    virtual const glm::ivec2 &rootOffset() const = 0;
    virtual const glm::ivec2 &controlOffset() const = 0;

    /**
     * The uniform factor the authored layout is drawn at, or 1 for a mode
     * that does not scale.
     *
     * Anything drawn into a control's rect from outside the control tree -
     * the map inside its minimap frame, its markers - is in the same pixel
     * space as the layout and has to follow it.
     */
    virtual float scale() const = 0;

    /** Independent presentation dials owned by the live graphics options. */
    virtual float textScale() const = 0;
    virtual float textLayoutScale(float horizontalScale, float verticalScale) const = 0;
    virtual float borderScale() const = 0;
    virtual float listScale() const = 0;
    /** Whether an image button's text pulses while the button is selected, as a button's does. */
    virtual bool imageButtonTextPulses() const = 0;
    /** The opacity pulsing borders and texts are drawn with now. */
    virtual float pulsingAlpha() const = 0;
    /** The opacity a list's scroll arrows are drawn with now. */
    virtual float arrowPulsingAlpha() const = 0;
    /**
     * The seconds the GUIs' clock has run for, the same for every control:
     * the frame cycling art shows, and the time held presses repeat by. It
     * runs through pauses and at any game speed, and slows only with the
     * world under TSL's gameover panel.
     */
    virtual double textureTime() const = 0;
    /** How the GUI's controls draw their border fills. */
    virtual const FillRules &fillRules() const = 0;

    /** Whether scene-backed controls may render their 3D content. */
    virtual bool sceneRenderEnabled() const = 0;

    virtual void setEventListener(IGUIEventListener &listener) = 0;
    /**
     * The size of the screen the layout is made for. Loading a layout in the
     * Scaled mode with a panel wider than this takes the layout's own size.
     */
    virtual void setResolution(int x, int y) = 0;
    /** The size of the screen a controller's layout, loaded in the place of the screen's own, is made for. */
    virtual std::optional<glm::ivec2> controllerCanvas() const { return std::nullopt; }
    /** Tells that \p control is the one chosen of those a controller's button goes through, which its next press goes on from. */
    virtual void setChosenControl(const Control &control) {}
    /** Has a control that is a picture of a button show another, or none; one that is no such picture stays as it is. */
    virtual void setShownButton(const std::string &tag, std::optional<input::KeyCode> button) {}
    /** Whether a controller's button would click a control now. */
    virtual bool takesButton(input::KeyCode button) const { return false; }
    /** Whether the screen shows and minds a controller's buttons: with a layout made for one, or with its own. */
    virtual bool isForController() const { return false; }
    /** Whether the tag's control is only in the controller's layout loaded, so the screen knows nothing of it. */
    virtual bool isOnlyForController(const std::string &tag) const { return false; }
    virtual void setScaling(ScalingMode scaling) = 0;
    virtual void setTextScale(float scale) = 0;
    /** Sets whether the image buttons loaded afterwards pulse their text while selected. */
    virtual void setImageButtonTextPulses(bool pulses) = 0;
    /** Sets how the GUI's controls draw their border fills; set before the GUI loads. */
    virtual void setFillRules(FillRules rules) = 0;
    virtual void setControlScaling(const std::string &tag, ScalingMode scaling) = 0;
    /**
     * Every control loaded afterwards draws its text in \p color while
     * selected, but one of a type with an active text colour
     * (setActiveTextColor).
     */
    virtual void setSelectedTextColor(glm::vec3 color) = 0;
    /**
     * Sets the colour the text of an active control of \p type is drawn in:
     * \p color, or with none the control's own text colour. An active control
     * of a type without one draws its text in its selected colour: the GUI's
     * (setSelectedTextColor), or else its hilight's. Set before the GUI loads.
     */
    virtual void setActiveTextColor(ControlType type, std::optional<glm::vec3> color) = 0;
    /** The setting for the text of an active control of \p type (setActiveTextColor); none for a type without one. */
    virtual std::optional<ActiveTextColor> activeTextColor(ControlType type) const = 0;
    /** Sets the picture drawn behind the controls, over the whole screen in the layout's shape. */
    virtual void setBackground(std::shared_ptr<graphics::Texture> texture) = 0;
    /**
     * Sets how many times the layout's width and height the background is.
     * It is then drawn round the layout at the layout's own scale, so that a
     * picture that carries the panels' art on past their edges meets it, and
     * larger only where it would fall short of the screen. With none, as
     * setBackground leaves it, the background just covers the screen.
     */
    virtual void setBackgroundSpan(std::optional<glm::vec2> span) = 0;
    /** Whether a background is drawn behind the controls, covering the whole screen. */
    virtual bool hasBackground() const = 0;
    /**
     * Sets whether the controls are drawn clipped to the root control's
     * extent, as a panel is drawn inside its own extent. Off unless set.
     * The clip holds while a control draws its 3D view off screen too, so
     * a panel clipped this way must not hold a 3D view.
     */
    virtual void setClipToRoot(bool clip) = 0;

    /** Whether the texts show the small variants of their fonts rather than the large ones. */
    virtual bool smallFonts() const = 0;
    /** Picks the small or large variants of the fonts, and shows every text in them. */
    virtual void setSmallFonts(bool useSmall) = 0;

    /**
     * Reapplies the layout after authored geometry or the resolution changed.
     * Controls added in screen coordinates keep the place their owner gave
     * them; then every control's owner places it again (see
     * Control::setOnLayoutRefreshed).
     */
    virtual void refreshLayout() = 0;

    virtual std::unique_ptr<Control> newControl(ControlType type, std::string tag) = 0;
    virtual void addControlToFront(std::shared_ptr<Control> control, ControlCoordinates coordinates) = 0;
    virtual void addControlToBack(std::shared_ptr<Control> control, ControlCoordinates coordinates) = 0;

    virtual std::shared_ptr<Control> findControl(const std::string &tag) const = 0;

    /**
     * Whether a visible, enabled control that takes clicks lies under the
     * screen point, or a control that hands its presses to one.
     */
    virtual bool hasSelectableControlAt(int x, int y) const = 0;
    /** Whether the pointer lies on the control, shown, whether it takes clicks or not. */
    virtual bool isPointerOver(const Control &control) const = 0;
    /** An ID no control of the GUI has, for a control the GUI's layout lacks: one above the highest. */
    virtual int unusedControlId() const = 0;
    /** The control of the layout ID, none for a negative ID or one no control has; of two with one ID, the first loaded. */
    virtual std::optional<std::reference_wrapper<Control>> findControlById(int id) const = 0;
};

class GUI : public IGUI, boost::noncopyable {
public:
    /** @param tooltip the interface's tooltip, which the pointer and the mouse buttons on this GUI drive */
    GUI(
        graphics::GraphicsOptions &options,
        scene::ISceneGraphs &sceneGraphs,
        graphics::GraphicsServices &graphicsSvc,
        resource::ResourceServices &resourceSvc,
        const GUIClock &clock,
        Tooltip &tooltip) :
        _options(options),
        _sceneGraphs(sceneGraphs),
        _graphicsSvc(graphicsSvc),
        _resourceSvc(resourceSvc),
        _clock(clock),
        _tooltip(tooltip) {
    }

    /** The tooltip forgets the GUI's controls. */
    ~GUI() override;

    /** Derived from the current resolution, which can change at runtime. */
    glm::ivec2 screenCenter() const {
        return {_options.width / 2, _options.height / 2};
    }

    void load(const resource::Gff &gui) override;
    /**
     * Loads the layout \p layout makes of \p controller for a screen whose
     * own is \p keyboard, and minds the controller's buttons it shows.
     */
    void loadForController(const resource::Gff &controller, const resource::Gff &keyboard, const ControllerLayout &layout);
    /**
     * Minds the controller's buttons that \p layout names for the controls
     * loaded. With \p shown they are for a controller, and show the buttons.
     * Without, they look and take the keyboard as they do without one, but
     * that the columns of a layout without a name are linked either way.
     */
    void mindController(const ControllerLayout &layout, bool shown);
    /** Sets where a controller's layout takes its pictures of buttons from; with none it shows its own. */
    void setButtonPictures(IButtonPictures *pictures) { _buttonPictures = pictures; }

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void render() override;
    void withRenderPass(const std::function<void(scene::IRenderPass &)> &block) override;

    void clearSelection() override;

    std::optional<std::reference_wrapper<Control>> activeControl() const override {
        return _activeControl;
    }

    void setActiveControl(Control &control) override;

    void selectActiveControl(Control &control) override;

    void clearActiveControl() override {
        releaseKeyboard();
    }

    void setHilightFollowsKeyboard(bool follows) override {
        _hilightFollowsKeyboard = follows;
    }
    void setArrowWalkVisibleOnly(bool visibleOnly) override { _arrowWalkVisibleOnly = visibleOnly; }

    bool keyRepeatStopped() const override { return _keyRepeatStopped; }
    void setKeyRepeatStopped(bool stopped) override { _keyRepeatStopped = stopped; }

    std::optional<std::reference_wrapper<Control>> moveTarget(const Control &control, Control::MoveDirection direction, bool visibleOnly = false) const override;

    void hoverOnOpening(glm::ivec2 pointer) override;

    std::optional<std::reference_wrapper<const Control>> hoveredControl() const override {
        return _selection;
    }

    Control &rootControl() override {
        return *_rootControl;
    }

    const glm::ivec2 &rootOffset() const override {
        return _rootOffset;
    }

    const glm::ivec2 &controlOffset() const override {
        return _controlOffset;
    }

    float scale() const override {
        switch (_scaling) {
        case ScalingMode::Scaled:
        case ScalingMode::ScaledTopCenter:
        case ScalingMode::PositionRelativeToCenter:
        case ScalingMode::ScaledRelativeToCenter:
            return scaledFactor();
        default:
            return 1.0f;
        }
    }

    void setEventListener(IGUIEventListener &listener) override {
        _eventListener = &listener;
    }

    void setResolution(int x, int y) override {
        _resolutionX = x;
        _resolutionY = y;
    }

    std::optional<glm::ivec2> controllerCanvas() const override { return _controllerCanvas; }
    void setChosenControl(const Control &control) override;
    void setShownButton(const std::string &tag, std::optional<input::KeyCode> button) override;
    bool takesButton(input::KeyCode button) const override;
    bool isForController() const override { return _forController; }
    bool isOnlyForController(const std::string &tag) const override { return _controllerTags.count(tag) > 0; }

    void setScaling(ScalingMode scaling) override {
        _scaling = scaling;
    }

    void setTextScale(float scale) override {
        _textScale = scale;
    }

    void setImageButtonTextPulses(bool pulses) override {
        _imageButtonTextPulses = pulses;
    }

    void setFillRules(FillRules rules) override {
        _fillRules = rules;
    }

    float textScale() const override {
        return _textScale.value_or(_options.guiTextScale);
    }

    float textLayoutScale(float horizontalScale, float verticalScale) const override {
        // Glyphs always follow the limiting resolution axis. Text may move
        // with viewport-relative controls, but it must never inherit their
        // non-uniform geometry or fall back to its authored pixel size.
        return std::min(horizontalScale, verticalScale);
    }

    float borderScale() const override {
        return _options.guiBorderScale;
    }

    float listScale() const override {
        return _options.guiListScale;
    }

    bool imageButtonTextPulses() const override {
        return _imageButtonTextPulses;
    }

    float pulsingAlpha() const override {
        return _clock.value();
    }

    float arrowPulsingAlpha() const override {
        return _clock.arrowValue();
    }

    double textureTime() const override {
        return _clock.textureTime();
    }

    const FillRules &fillRules() const override {
        return _fillRules;
    }

    bool sceneRenderEnabled() const override {
        return _options.sceneRender;
    }

    void setControlScaling(const std::string &tag, ScalingMode scaling) override {
        _scalingByControlTag[tag] = scaling;
    }

    void setSelectedTextColor(glm::vec3 color) override {
        _selectedTextColor = color;
    }

    void setActiveTextColor(ControlType type, std::optional<glm::vec3> color) override {
        _activeTextColors[type] = ActiveTextColor {std::move(color)};
    }

    std::optional<ActiveTextColor> activeTextColor(ControlType type) const override {
        auto setting = _activeTextColors.find(type);
        if (setting == _activeTextColors.end()) {
            return std::nullopt;
        }
        return setting->second;
    }

    void setBackground(std::shared_ptr<graphics::Texture> texture) override;
    void setBackgroundSpan(std::optional<glm::vec2> span) override { _backgroundSpan = std::move(span); }
    bool hasBackground() const override { return static_cast<bool>(_background); }

    void setClipToRoot(bool clip) override {
        _clipToRoot = clip;
    }

    bool smallFonts() const override {
        return _smallFonts;
    }

    void setSmallFonts(bool useSmall) override;

    void refreshLayout() override;

    std::unique_ptr<Control> newControl(ControlType type, std::string tag) override;

    void addControlToFront(std::shared_ptr<Control> control, ControlCoordinates coordinates) override;
    void addControlToBack(std::shared_ptr<Control> control, ControlCoordinates coordinates) override;

    std::shared_ptr<Control> findControl(const std::string &tag) const override;
    int unusedControlId() const override;
    std::optional<std::reference_wrapper<Control>> findControlById(int id) const override;

    bool hasSelectableControlAt(int x, int y) const override;
    bool isPointerOver(const Control &control) const override;

private:
    graphics::GraphicsOptions &_options;

    IGUIEventListener *_eventListener {nullptr};

    int _resolutionX {kDefaultResolutionX};
    int _resolutionY {kDefaultResolutionY};
    ScalingMode _scaling {ScalingMode::Center};
    std::optional<float> _textScale;
    bool _imageButtonTextPulses {false};
    /** How the controls draw their borders and fills. */
    FillRules _fillRules {};
    /** The texts show the small variants of their fonts. */
    bool _smallFonts {false};
    glm::ivec2 _rootOffset {0};
    glm::ivec2 _controlOffset {0};
    std::shared_ptr<graphics::Texture> _background;
    /** The background's size in layouts (setBackgroundSpan). */
    std::optional<glm::vec2> _backgroundSpan;
    /** The controls are drawn clipped to the root control's extent. */
    bool _clipToRoot {false};
    std::unordered_map<std::string, ScalingMode> _scalingByControlTag;
    /** Where the pointer last moved to, in screen coordinates. */
    glm::ivec2 _pointerPosition {0};

    // Controls

    std::vector<std::shared_ptr<Control>> _controls;
    /** The controls added in screen coordinates, which their owners place. */
    std::unordered_set<std::shared_ptr<Control>> _screenControls;
    /** The controls by tag; of two with one tag, the first loaded. */
    std::unordered_map<std::string, std::shared_ptr<Control>> _tagToControl;
    std::unordered_map<std::string, std::vector<std::reference_wrapper<Control>>> _controlTagToChildren;
    /** The control each control of the layout is placed in (its Obj_Parent), but the root's. */
    std::unordered_map<const Control *, Control *> _layoutParents;
    /** A controller's button the layout shows (ControllerLayout::Hint). */
    struct ButtonHint {
        /** The picture of the button; none when the layout has none. */
        std::shared_ptr<Control> picture;
        /** The controls it goes with; with none, the one holding the keyboard. */
        std::vector<std::shared_ptr<Control>> controls;
        input::KeyCode button;
        /** With any, the controls whose hold of the keyboard picks one of the others. */
        std::vector<std::shared_ptr<Control>> focused;
        /** The button is drawn on the control a press would click. */
        bool drawn {false};
        /** Where the picture stands from the first control, in the layout. */
        glm::ivec2 offset;
        /** Of several controls, the one chosen (setChosenControl). */
        size_t chosen {0};
    };
    std::vector<ButtonHint> _buttonHints;
    bool _forController {false};
    /** A control of a controller's layout that is a picture of a button. */
    struct ButtonPicture {
        std::shared_ptr<Control> control;
        /** None when what it stands for has no button, which draws no picture. */
        std::optional<input::KeyCode> button;
        /** The layout's picture, for a controller there is no other of, and the button it is of. */
        std::shared_ptr<graphics::Texture> art;
        input::KeyCode artButton;
    };
    std::vector<ButtonPicture> _shownButtons;
    IButtonPictures *_buttonPictures {nullptr};
    /** The lists the right stick scrolls. */
    std::vector<std::shared_ptr<Control>> _stickScrolled;
    /** The picture of the right stick, which shows while there is more of the list than fits. */
    std::shared_ptr<Control> _stickPicture;
    /** The lists, one of which shows, and the buttons below them, which the arrows go on to from a list's end. */
    std::vector<std::shared_ptr<ListBox>> _listsAbove;
    std::vector<std::shared_ptr<Control>> _buttonsBelow;
    std::optional<glm::ivec2> _controllerCanvas;
    /** The controls of a controller's layout that the screen's own lacks. */
    std::set<std::string> _controllerTags;

    std::optional<std::reference_wrapper<Control>> _rootControl;
    std::optional<std::reference_wrapper<Control>> _selection;
    /** The control holding the keyboard. */
    std::optional<std::reference_wrapper<Control>> _activeControl;
    /** The list the pointer is on has been entered since the pointer came onto it. */
    bool _listEntered {false};
    /** Whether the hilight of a control that takes the keyboard on hover, other than a list, follows the keyboard. */
    bool _hilightFollowsKeyboard {false};
    /** The wheel's turns gathered into whole steps for the control under the pointer. */
    input::WheelSteps _wheelSteps;
    /** Whether a held arrow key wrapped one of the lists round (keyRepeatStopped). */
    bool _keyRepeatStopped {false};
    /** Whether the arrow keys pass over a hidden control too (setArrowWalkVisibleOnly). */
    bool _arrowWalkVisibleOnly {false};
    /** The control the left button was pressed on, which keeps the mouse until the release. */
    std::optional<std::reference_wrapper<Control>> _mouseCapture;
    /** Where the left button was pressed. */
    glm::ivec2 _pressPosition {0};
    /** Whether the pressed control is being dragged (Control::isDraggable). */
    bool _dragging {false};
    /** The control the right button was pressed on, clicked by a release over it. */
    std::optional<std::reference_wrapper<Control>> _rightCapture;

    // END Controls

    // Services

    scene::ISceneGraphs &_sceneGraphs;
    graphics::GraphicsServices &_graphicsSvc;
    resource::ResourceServices &_resourceSvc;
    const GUIClock &_clock;
    Tooltip &_tooltip;

    // END Services

    // GUI Colors

    std::optional<glm::vec3> _selectedTextColor;
    /** By control type, what an active control's text is drawn in. */
    std::unordered_map<ControlType, ActiveTextColor> _activeTextColors;

    // END GUI Colors

    void loadParsed(const resource::generated::GUI &gui);
    void loadControl(const resource::generated::GUI_CONTROLS &gui);
    /** Shows each hint's picture while a control it goes with shows, in its place beside the first. */
    void updateButtonHints();
    /** Whether \p key, an arrow, goes between the list that shows and the buttons below it, or from one of those to the next. */
    bool walkBelowList(const input::KeyEvent &key);
    /** The list the right stick scrolls: the first of those the layout names that shows; none without one. */
    std::shared_ptr<Control> stickScrolledList() const;
    /** Shows the buttons of the controller in use in the place of the layout's pictures. */
    void updateButtonPictures();
    /** Draws the buttons that the layout has no pictures of, each beside the words of the control a press of it would click. */
    void renderHintedButtons(scene::IRenderPass &pass);
    /**
     * Clicks what \p button is the hint of, if that shows and is enabled, or
     * for the right stick scrolls its list; whether it did either.
     */
    bool pressHintedButton(input::KeyCode button);
    /** The control a press of the hint's button clicks; none while there is nothing to click. */
    std::shared_ptr<Control> hintedControl(const ButtonHint &hint) const;

    void onClick(const std::string &control) {
        if (_eventListener) {
            _eventListener->onClick(control);
        }
    }

    void onSelectionChanged(const std::string &control, bool selected) {
        if (_eventListener) {
            _eventListener->onSelectionChanged(control, selected);
        }
    }

    void onEntered(const std::string &control) {
        if (_eventListener) {
            _eventListener->onEntered(control);
        }
    }

    void positionRelativeToCenter(Control &control);
    void scaleRelativeToCenter(Control &control);
    void applyControlLayout(Control &control);
    void applyLayout();
    ScalingMode controlScaling(const Control &control) const;
    glm::ivec2 renderOffset(const Control &control) const;
    glm::ivec2 controlCoordinates(const Control &control, int screenX, int screenY) const;
    float scaledFactor() const;
    void updateSelection(int screenX, int screenY);
    /**
     * The pointer is on \p control, or on none, when the hilight follows the
     * keyboard: a control that takes no clicks stands for its selectable
     * parent; a control that takes the keyboard on hover, other than a list,
     * takes the keyboard, on every move, and for one that takes no keyboard
     * so does its selectable parent, sounding as it is entered unless it is
     * hilighted; the control the pointer comes onto is hilighted; the
     * control it leaves keeps its hilight only while that follows the
     * keyboard and the control holds it, and one that had it without the
     * keyboard, as the GUI opened, gives it back to the control that does.
     */
    void followPointer(const std::optional<std::reference_wrapper<Control>> &control);
    /**
     * Whether the pointer stays on the control it was on: \p control is that
     * same control, compared by address since layout IDs repeat, or both
     * are none.
     */
    bool isHovered(const std::optional<std::reference_wrapper<Control>> &control) const;
    /** The pointer is on \p control, or on none: no list row is entered yet and the wheel's turns gather afresh. */
    void setHovered(const std::optional<std::reference_wrapper<Control>> &control);
    /**
     * The pointer comes onto \p control: unless it is already hilighted, it
     * is hilighted and entered, a list only by its rows.
     */
    void enterHovered(Control &control);
    /**
     * Whether the hilight of \p control follows the keyboard: on such a GUI,
     * a control other than a list that takes clicks and the keyboard on hover.
     */
    bool hilightFollowsKeyboard(const Control &control) const;
    /** \p control is hilighted, which it is told of. */
    void hilight(Control &control);
    /** \p control loses its hilight, which it is told of, if it has it. */
    void unhilight(Control &control);
    /** The control holding the keyboard is hilighted, a list by its selected row. */
    void hilightKeyboardHolder();
    /**
     * No control holds the keyboard; the one holding it loses its hilight
     * on a GUI whose hilight follows the keyboard, unless it is a list, which
     * draws its selected row without its hilight.
     */
    void releaseKeyboard();
    /**
     * The keyboard moves along \p control's link of \p direction: the
     * control reached sounds as it is entered, takes the keyboard and is
     * selected. Nothing changes where the links lead to no control.
     */
    void moveKeyboard(const Control &control, Control::MoveDirection direction);
    /** A list or chart the pointer acted on is entered when the pointer moved its selection or focus to another row or item. */
    void enterListSelection(Control &control);
    /**
     * A list the pointer moves on at \p coords, control-space, is entered when
     * the pointer moved its selection to another row, or once when it reaches
     * a row while the list does not hold the keyboard, which a list taking
     * the keyboard on hover then takes.
     */
    void enterList(Control &control, const glm::ivec2 &coords);
    /** Whether \p control holds the keyboard. */
    bool holdsKeyboard(const Control &control) const;

    void renderBackground(scene::IRenderPass &pass);
    /** Draws the dragged control, and what it carries, centred on the pointer. */
    void renderDragged(const glm::ivec2 &screenSize, scene::IRenderPass &pass);

    std::optional<std::reference_wrapper<Control>> findControlAt(int x, int y,
                                                                 const std::function<bool(const Control &)> &test) const;

    /**
     * The nearest control the layout places \p control in, at any depth,
     * that takes clicks, while it is visible and enabled; none when that
     * control is hidden or disabled, or when none takes clicks.
     */
    std::optional<std::reference_wrapper<Control>> selectableParent(const Control &control) const;
    /**
     * Whether a press stops at \p control: a control that takes clicks, or
     * one that takes none but hands its presses to its selectable parent.
     */
    bool takesPress(const Control &control) const;
    /**
     * Whether a release at the screen point is over the pressed control, or
     * over a control whose selectable parent it is, and so clicks it.
     */
    bool releasedOver(const Control &pressed, int x, int y) const;
    /**
     * Whether the pointer stops at \p control: a control that takes clicks
     * and is hovered by the pointer, or one that takes none but hands the
     * pointer to its selectable parent, as a row's name hands it to the row,
     * when that parent lights under the pointer.
     */
    bool takesPointer(const Control &control) const;
    /**
     * The control that takes the keyboard for the pointer on \p hovered: \p hovered
     * when it follows the keyboard, otherwise its selectable parent when that
     * does; none when neither does.
     */
    std::optional<std::reference_wrapper<Control>> keyboardOwner(Control &hovered) const;
    /** The control the pointer acts on for \p hit: \p hit when it takes clicks, otherwise its selectable parent. */
    std::optional<std::reference_wrapper<Control>> pointerTarget(const std::optional<std::reference_wrapper<Control>> &hit) const;
    /** The control whose tooltip shows for \p hit: the nearest of \p hit and the controls it is placed in that has one. */
    std::optional<std::reference_wrapper<Control>> tooltipSource(const std::optional<std::reference_wrapper<Control>> &hit) const;

    // User input

    virtual bool handleGamepadButtonDown(const input::GamepadButtonEvent &event);
    virtual bool handleGamepadButtonUp(const input::GamepadButtonEvent &event);
    virtual bool handleGamepadAxisMotion(const input::GamepadAxisMotionEvent &event);
    /**
     * A key goes to the control holding the keyboard. A list moves its
     * selection a row on Up and Down, sounding as it moves unless Up selects
     * its first row in view from none, and acts on its selected row on Return or
     * keypad Enter as the click that activates the row does, with its sound.
     * A button takes Return or keypad Enter as a click, with the click's
     * sound, and a chart as the choice of its focused icon; a slider steps
     * on the arrows along it; a chart moves its focus on the arrows,
     * sounding as it steps to the side; and an arrow the control does not
     * take moves the keyboard along the control's link of its direction.
     *
     * @return whether the key was one of these and a control holds the keyboard
     */
    virtual bool handleKeyDown(const input::KeyEvent &key);
    virtual bool handleKeyUp(input::KeyCode key);

    // END User input
};

} // namespace gui

} // namespace reone
