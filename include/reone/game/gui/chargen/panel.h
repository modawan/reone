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

#include <vector>

#include "reone/gui/control/button.h"
#include "reone/gui/control/label.h"
#include "reone/gui/control/listbox.h"

#include "../../gui.h"

namespace reone {

namespace game {

class CharacterGeneration;

/** A step's image, number and name on a step panel: the custom, quick or level-up panel. */
struct CharGenStepControls {
    gui::Control &image;
    gui::Control &number;
    gui::Control &name;

    /**
     * Lights the step as the current one, or not: the current step's image
     * and name are enabled and selected, its number selected, and its number
     * and name pulse in the current step's colour, TSL's highlight colour or
     * KotOR's yellow. Another step's are not, and its number and name take a
     * disabled control's text colour.
     */
    void light(bool current, bool tsl) const;
};

/**
 * Enables or disables a step panel's Back, in its text colours: KotOR's blue,
 * or dimmed when disabled; TSL's new-text colour, or when disabled the
 * disabled text colour, which TSL's custom panel draws green with a dimmed
 * hilight. A disabled Back is no longer lit, under the pointer too.
 *
 * @param custom whether Back is the custom panel's
 */
void showCharGenBackButton(gui::Control &back, bool tsl, bool enabled, bool custom);

/**
 * Return, or the keypad's Enter, clicks the screen's \p control; its repeats
 * do nothing.
 *
 * @return whether \p event presses Return or the keypad's Enter
 */
bool clickOnEnter(GameGUI &screen, const input::Event &event, const std::string &control);

/** The custom or quick panel: the steps a new character is made through, taken in order. */
class CharGenStepPanel : public GameGUI {
public:
    int step() const { return _step; }

    /** Makes \p step the current step, unless it already is. */
    void setStep(int step);

    /**
     * Shows the current step as current again, its number and name pulsing,
     * as when the panel returns from one of the steps' screens.
     */
    void refreshStep() { doSetStep(_step); }

protected:
    CharacterGeneration &_charGen;

    CharGenStepPanel(CharacterGeneration &charGen, Game &game, ServicesView &services, bool custom) :
        GameGUI(game, services),
        _charGen(charGen),
        _custom(custom) {
    }

    /**
     * Sets the panel up from its steps' art, numbers and names in step order,
     * and from its Back and Cancel, and shows the first step. The steps' art
     * pulses its hilight's fill, and the current step's name holds the
     * keyboard, which Back and Cancel never take. Cancel takes back the
     * character's choices and returns to the quick or custom choice, asking
     * first past the first step. Back goes to the previous step; at the
     * first, where it is disabled, it cancels without asking.
     */
    void initSteps(
        const std::vector<gui::Control *> &images,
        const std::vector<gui::Control *> &numbers,
        const std::vector<gui::Control *> &names,
        gui::Button &back,
        gui::Button &cancelButton);

    /** Runs once Back has made the previous step current. */
    virtual void onSteppedBack() {}

private:
    bool _custom;
    int _step {0};
    /** The steps, in step order. */
    std::vector<CharGenStepControls> _steps;
    gui::Button *_back {nullptr};

    /**
     * Makes \p step current and lights it (CharGenStepControls::light); Back
     * is enabled past the first step (showCharGenBackButton). In TSL an
     * earlier step's name keeps a green hilight and a later one's a dimmed
     * one. The current step's name takes the keyboard.
     */
    void doSetStep(int step);
    /** Takes back the choices made for the character and returns to the quick or custom choice. */
    void cancel();
};

/** The ability and skill points screens: rows of values, each with a minus and a plus button. */
class CharGenPointsScreen : public GameGUI {
public:
    /**
     * Left and Right lower and raise the selected row as its minus and plus
     * do (lowerSelected, raiseSelected), once however long they are held,
     * and Return clicks Accept.
     */
    bool handle(const input::Event &event) override;

protected:
    /** The controls of one row: its name, and its value with the minus and plus buttons that belong to it. */
    struct PointsRow {
        gui::Label &name;
        gui::Button &value;
        gui::Button &minus;
        gui::Button &plus;
    };

    CharGenPointsScreen(Game &game, ServicesView &services) :
        GameGUI(game, services) {
    }

    /** The rows, in the order the screen lists them. */
    const std::vector<PointsRow> &rows() const { return _rows; }

    /**
     * Sets the screen's rows up. Selecting a row's value, as pointing at it
     * or the keyboard does, selects the row (onRowSelected), and the row's
     * name and value pulse while the value is selected. Pointing at the row's
     * name, minus or plus selects its value, as they belong to it; they never
     * take the keyboard themselves, and the name is not lit. Every minus and
     * plus lowers or raises the selected row (lowerSelected, raiseSelected).
     * A value keeps the keyboard, and its hilight, until another takes it.
     */
    void initRows(std::vector<PointsRow> rows);

    /** A row's value or name makes no sound; other controls click as usual. */
    void onClick(const std::string &control) override;
    /** A row's name sounds as its value does when pointing at it selects the value. */
    void onEntered(const std::string &control) override;

    /**
     * Lowers or raises the selected row's value, sounding as an entry gaining
     * focus: what every minus or plus button does after its click, and Left
     * or Right does.
     */
    void lowerSelected();
    void raiseSelected();

    /** Runs as the row at \p index in rows() is selected. */
    virtual void onRowSelected(size_t index) = 0;
    /** Lowers the selected row's value. */
    virtual void onMinusButtonClick() = 0;
    /** Raises the selected row's value. */
    virtual void onPlusButtonClick() = 0;

private:
    std::vector<PointsRow> _rows;

    /** Gives the keyboard and the hilight to the row's value, sounding when \p sound and the value had neither. */
    void selectValue(PointsRow &row, bool sound);
    bool isRowName(const std::string &control) const;
};

/**
 * Sets up the description box of the ability, skill, feat and power screens:
 * its rows fit their text and it plays its own sound. TSL also aligns its
 * right edge with the remaining-selections bar's, now and whenever the GUI is
 * laid out again; KotOR authors these panels in separate columns and keeps
 * its original description width.
 *
 * In TSL the alignment owns the description box's layout hook
 * (gui::Control::setOnLayoutRefreshed), so nothing else may set it.
 */
void setUpChargenDescription(
    Game &game,
    gui::Label &remainingLabel,
    gui::ListBox &descriptionBox);

} // namespace game

} // namespace reone
