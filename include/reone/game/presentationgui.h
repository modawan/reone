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
#include <string>
#include <string_view>

#include "reone/audio/source.h"
#include "reone/graphics/options.h"
#include "reone/gui/control/listbox.h"
#include "reone/gui/gui.h"
#include "reone/input/event.h"
#include "reone/resource/types.h"

#include "rosterbrowse.h"
#include "types.h"

namespace reone {

namespace gui {

class Button;
class Control;
class ListBox;
class ProgressBar;

} // namespace gui

namespace audio {
class IAudioMixer;
}
namespace resource {
class ITextures;
}
namespace gui {
class IGUIs;
}

namespace game {

class IGUISounds;

/** Borrowed services. Each provider and the options must outlive its screens.
 * Use a distinct GUIs provider for each independent presentation surface:
 * GUI instances carry mutable controls and event listeners.
 */
struct PresentationServices {
    gui::IGUIs &guis;
    resource::ITextures &textures;
    audio::IAudioMixer &mixer;
    IGUISounds &sounds;
    /** Whether a key is a first press of the change-character key; without it no key is. */
    std::function<bool(const input::KeyEvent &)> changeCharacterKey;
};

/** K1's combat font is substantially smaller than TSL's at the same GUI scale. */
constexpr float kK1CombatTextScale = 2.0f;

/** A control a layout may lack: none where it has no such control. */
using OptionalControl = std::optional<std::reference_wrapper<gui::Control>>;

/** The name and icon of a list row that empties a slot. */
constexpr int kNoItemStrRef = 363;
constexpr char kNoItemIconResRef[] = "inone";

/** The label of a button that closes a screen or a box. */
constexpr int kCloseStrRef = 1582;

/**
 * How an in-game menu changes character: \p passOn passes control a number
 * of living members on, or back for a negative number (the party key and the
 * arrows), and \p takeMember gives it to the member at a party place, 1 or 2
 * (a portrait button); each answers whether control moved. While \p browsing
 * answers yes, \p showNext (the party key) and \p showButton (a portrait
 * button, by its count) take their place: the button shows a roster companion,
 * passing no control, and so does the key where the screen has it browse too.
 * \p showNext answers whether another character is shown.
 */
struct MenuCharacterChange {
    std::function<bool()> browsing;
    std::function<bool()> showNext;
    std::function<void(int)> showButton;
    std::function<bool(int)> passOn;
    std::function<bool(int)> takeMember;
};

class PresentationGUI : public gui::IGUIEventListener, boost::noncopyable {
public:
    virtual void init();

    virtual bool handle(const input::Event &event);
    virtual void update(float dt);
    virtual void render();

    virtual void clearSelection() {
        if (_gui)
            _gui->clearSelection();
    }

    /**
     * Acts as a click on the named control, whatever its state: the click
     * sound, then the control's click handler.
     */
    void clickControl(const std::string &tag);
    /** Sets the tooltip text of the named control (Control::setTooltip). */
    void setControlTooltip(const std::string &tag, std::string text);
    /** Shows or hides the named control, if the layout has it. */
    void showControl(const std::string &tag, bool shown);
    /** Has a picture of a controller's button show another, or none (see IGUI::setShownButton). */
    void setShownButton(const std::string &tag, std::optional<input::KeyCode> button);

    /** The screen comes up with the pointer at \p pointer: its GUI hovers what is under it, as IGUI::hoverOnOpening does. */
    virtual void hoverOnOpening(glm::ivec2 pointer);

    /**
     * An in-game menu page shows its character again after the menu's footer
     * portraits were clicked to change it; a page with no character does
     * nothing.
     */
    virtual void refreshCharacter() {}

    /** Where the named control is drawn on screen; none when the layout lacks it. */
    std::optional<gui::Control::Extent> screenExtentOf(const std::string &tag) const;

    /**
     * Whether a modal panel of the screen now covers the whole in-game menu,
     * whose navigation is then neither drawn nor given the keys.
     */
    virtual bool coversInGameMenu() const { return false; }

    /** Whether the screen covers the whole of what is behind it, as one over a background does. */
    virtual bool coversScreen() const;

protected:
    friend class HUDTestAccess;

    const resource::GameID _gameId;
    const graphics::GraphicsOptions &_graphicsOptions;
    const PresentationServices _presentation;
    std::string _resRef;
    /**
     * The screen loads a GUI of its own rather than the one the cache keeps,
     * as it binds the layout's controls to itself while other screens bind
     * the same layout.
     */
    bool _ownGUI {false};

    std::shared_ptr<gui::IGUI> _gui;
    std::shared_ptr<audio::AudioSource> _audioSource;

    glm::vec3 _baseColor {0.0f};
    glm::vec3 _hilightColor {0.0f};

    PresentationGUI(resource::GameID gameId, const graphics::GraphicsOptions &options, PresentationServices services);

    bool isTSL() const { return _gameId == resource::GameID::TSL; }

    virtual void preload(gui::IGUI &gui);
    virtual void onGUILoaded() {}

    /**
     * Shows the full-screen backdrop of \p type behind the GUI.
     *
     * @param computerType for a computer backdrop, the computer type that
     *        numbers KotOR's backdrop
     */
    void loadBackground(BackgroundType type, int computerType = 0);
    /**
     * Shows KotOR's backdrop of the name's ending \p suffix behind the GUI, in
     * the smallest of its sizes that reaches the edges of the screen; black
     * when the game has none of them.
     */
    void loadK1Backdrop(const std::string &suffix);

    /**
     * Centers the root panel in its authored canvas and reapplies layout. A
     * panel as large as the canvas or larger stays where it is.
     */
    void centerRootInCanvas(int canvasWidth, int canvasHeight);

    /**
     * Slot art for an item stack. Both games author three frames: a plain
     * slot, one carrying a two-digit count plate, and one carrying a
     * three-digit plate.
     */
    std::shared_ptr<graphics::Texture> itemFrameTexture(int stackSize) const;
    /**
     * A list row showing an item: its icon on the frame its stack needs, and
     * the stack's count in the item count colour when it holds more than one.
     */
    gui::ListBox::Item itemRow(std::shared_ptr<graphics::Texture> icon, int stackSize) const;

    /**
     * Points an item list at the slot silhouettes baked into this GUI's own
     * panel art, so the list can repaint them under its actual rows.
     *
     * K1's inventory and equipment panels share one authored slot strip and
     * the same measured slot geometry. K2 bakes no slots and needs none of
     * this; calling it there is a no-op.
     */
    void useBakedItemSlotArt(gui::ListBox &listBox);
    /**
     * KotOR draws the entries of its quest, ability and resolution lists in
     * the GUI's base colour, and in its hilight colour while selected,
     * whatever colours the list's prototype is authored in.
     */
    void useK1ListEntryColors(gui::Control &protoItem);
    /**
     * A list entry the player has not looked at yet, an item or a quest, has
     * its frames in the new colour, KotOR's purple or TSL's bonus colour,
     * selected or not, at half opacity while unselected.
     */
    void useNewEntryStyle(gui::ListBox::Item &entry) const;
    /**
     * Every row of an item list draws its border and its icon's frame in the
     * item row colour, and in the item row hilight colour while hilighted;
     * the text keeps the prototype's colour, and takes an active button's
     * colour and pulse while hilighted, whatever control the layout makes
     * the rows.
     */
    void useItemRowColors(gui::ListBox &listBox) const;
    /**
     * Sets up the inventory and equipment screens' item list: its rows are
     * item entries (useItemEntryLayout), a click selects a row, so the
     * pointer crosses the rows on its way to the buttons below them without
     * selecting any, rows draw their icons over the slot art with
     * \p padding between them, a row's hilight frame pulses and so does its
     * icon frame while hilighted, and rows take the item row colours. TSL
     * frames the list and \p description in the base colour.
     *
     * K1's panel art is a 512x512 texture stretched onto the 640x480 canvas,
     * so its baked slot strip repeats every 61 texels, 57.19 authored pixels,
     * which no integer row height plus padding can match. The rows are
     * repainted over that strip instead, which leaves the padding free.
     */
    void useItemList(gui::ListBox &items, gui::ListBox &description, int padding);
    /**
     * An item list's rows are item entries: KotOR's 56 high, TSL's 36, each
     * stack count in its font, in the variant the GUIs show, and in its box
     * at the icon's lower right. Each row draws its item's icon, even where
     * the layout makes it a button, and a selected row's text is drawn as an
     * active button's, whatever control the layout makes the rows.
     */
    void useItemEntryLayout(gui::ListBox &listBox) const;
    /**
     * The rows of the workbench's item and upgrade lists: an item list's rows
     * and count font, each stack count in a box of its own at the icon's
     * lower right, centred whatever its length.
     */
    void useUpgradeListLayout(gui::ListBox &listBox) const;
    /** An item list's hilighted row pulses its hilight frame, and its icon frame too. */
    void usePulsingItemFrames(gui::ListBox &listBox) const;
    /** The colour of an item row's stack count. */
    glm::vec3 itemCountColor() const;
    /** A list of skill entries: each row is 42 high. */
    void useSkillEntryHeight(gui::ListBox &listBox) const;

    /**
     * Colours a TSL filter button's text: the chosen one in the active
     * entry's colour, the others in \p otherColor. The controller's button
     * that goes through the filters goes on from the chosen one.
     */
    void updateK2FilterButton(const std::shared_ptr<gui::Control> &button, bool selected, const glm::vec3 &otherColor = kTSLColorNewText);
    /**
     * Turns KotOR's right party arrow to point right: the layouts give both
     * arrows beside the party portraits the left-pointing art. Does nothing
     * for a layout without BTN_CHARRIGHT, which modded menus can leave out.
     */
    void turnK1PartyArrowRight();

    virtual void configureControls() {}
    /**
     * Sets the text colour of an active control by its type, and whether an
     * active image button's text pulses, as every GUI of the title draws them.
     */
    void setActiveTextColors(gui::IGUI &gui) const;
    /** The colour an active button draws its text in: KotOR's yellow, TSL's highlight colour. */
    glm::vec3 activeButtonTextColor() const;
    /**
     * Shows \p button usable or not: TSL in its text and border colours,
     * KotOR in its text colour alone.
     */
    void showButtonUsable(gui::Button &button, bool usable) const;
    /**
     * The hilight of a control of \p gui that takes the keyboard on hover follows the keyboard, and
     * the controls of the tags never take the keyboard as the pointer comes
     * onto them: they are hilighted only while the pointer is on them.
     */
    static void followKeyboard(gui::IGUI &gui, std::initializer_list<std::string_view> noKeyboardOnHover);
    /** Plays the sound of an entry gaining focus. */
    void playEnterSound();
    /** Plays the sound of a click. */
    void playClickSound();
    /** Plays the sound of a check box. */
    void playCheckBoxSound();
    /**
     * Whether \p event presses the party key, which changes character on the
     * in-game menus: once a press, as in the world, not again while held.
     */
    bool isPartyKey(const input::Event &event) const;

    /** The control \p control names, or none where the layout has no such control. */
    static OptionalControl optionalControl(const std::shared_ptr<gui::Control> &control) {
        if (!control) {
            return std::nullopt;
        }
        return *control;
    }
    /** Shows \p text in \p label, whose text is laid out again only when it changes. */
    static void showText(gui::Control &label, std::string text);
    /**
     * Shows a vitality in \p label as "current/maximum", or as
     * "current/ maximum", which can wrap, when the first is higher than the
     * label's line unit.
     */
    static void showVitality(gui::Control &label, int current, int maximum);
    /**
     * A party member's vitality bar is green while the member is poisoned,
     * red otherwise: KotOR's by its fill image, TSL's by its fill colour.
     */
    void showVitalityPoisoned(gui::ProgressBar &bar, bool poisoned) const;
    /** A party member's Force bar; one without Force points shows an empty bar out of one. */
    static void showForcePoints(gui::ProgressBar &bar, int forcePoints, int maxForcePoints);
    /**
     * Shows KotOR's portrait buttons and the arrows beside them as \p buttons
     * has them: each button with its portrait, hidden without one, and the
     * arrows, where the screen has them (\p left and \p right).
     */
    static void showPortraitButtons(const MenuPortraitButtons &buttons, gui::Control &first, gui::Control &second,
                                    OptionalControl left, OptionalControl right);
    /**
     * The party key on an in-game menu: the entry sound plays, whatever
     * follows, then \p change shows its next character while the roster is
     * browsed, or passes control one living member on.
     * @return whether the menu has another character to show
     */
    bool changeCharacterOnKey(const MenuCharacterChange &change);
    /**
     * Portrait button \p button, 1 or 2, on an in-game menu: while the roster
     * is browsed, \p change shows the button's companion, silently; otherwise
     * control goes to the member the button shows, at party place \p button,
     * as changeCharacterByPortrait does.
     * @return whether the menu shows its character again: always while the
     *         roster is browsed, else when control moved
     */
    bool changeCharacterOnButton(int button, const MenuCharacterChange &change);
    /**
     * A portrait arrow on an in-game menu outside a roster browse: control
     * passes on to the next living member, or back to the previous, as
     * changeCharacterByPortrait does.
     * @return whether control moved
     */
    bool changeCharacterOnArrow(bool right, const MenuCharacterChange &change);
    /**
     * Changes character by a portrait button or an arrow on an in-game menu:
     * \p change gives control by \p target, a party place or a count of
     * members, without the new leader's select sound, and the entry sound
     * plays when control moved.
     * @return whether control moved
     */
    bool changeCharacterByPortrait(int target, const std::function<bool(int)> &change);

    void onClick(const std::string &control) override;
    void onSelectionChanged(const std::string &control, bool selected) override;
    /** Entering a control, or a list's row, plays the enter sound. */
    void onEntered(const std::string &control) override;

    std::string guiResRef(const std::string &base) const;

    template <class T>
    std::shared_ptr<T> findControl(const std::string &tag) const {
        auto ctrl = _gui->findControl(tag);
        return std::static_pointer_cast<T>(ctrl);
    }
};

} // namespace game

} // namespace reone
