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

#include "reone/game/gui/chargen/panel.h"

#include <algorithm>
#include <initializer_list>

#include "reone/game/game.h"
#include "reone/game/gui/chargen.h"

using namespace reone::gui;

namespace reone {

namespace game {

void CharGenStepControls::light(bool current, bool tsl) const {
    image.setDisabled(!current);
    image.setSelected(current);
    number.setSelected(current);
    name.setDisabled(!current);
    name.setSelected(current);
    number.setTextPulsing(current);
    name.setTextPulsing(current);
    const glm::vec3 text = current ? (tsl ? kTSLColorNewHighlight : kGUIColorHilight)
                                   : (tsl ? kTSLColorDisabledControlText : kK1ColorDisabledText);
    number.setTextColor(text);
    name.setTextColor(text);
    if (tsl) {
        name.setSelectedTextColor(text);
    }
}

bool clickOnEnter(GameGUI &screen, const input::Event &event, const std::string &control) {
    if (event.type != input::EventType::KeyDown ||
        (event.key.code != input::KeyCode::Return && event.key.code != input::KeyCode::KeypadEnter)) {
        return false;
    }
    if (!event.key.repeat) {
        screen.clickControl(control);
    }
    return true;
}

void showCharGenBackButton(Control &back, bool tsl, bool enabled, bool custom) {
    back.setDisabled(!enabled);
    if (!enabled) {
        back.setSelected(false);
    }
    if (tsl) {
        back.setTextColor(enabled ? kTSLColorNewText : (custom ? kTSLColorNewGreen : kTSLColorDisabledText));
        if (custom) {
            back.setBorderColor(enabled ? kTSLColorNewGreen : kTSLColorDisabledText);
        }
    } else {
        back.setTextColor(enabled ? kK1ColorBlue : kK1ColorDisabledText);
    }
}

void CharGenStepPanel::initSteps(
    const std::vector<Control *> &images,
    const std::vector<Control *> &numbers,
    const std::vector<Control *> &names,
    Button &back,
    Button &cancelButton) {

    for (auto image : images) {
        image->setHilightPulsing(false, true);
    }
    _steps.clear();
    for (size_t index = 0; index < names.size(); ++index) {
        _steps.push_back({*images[index], *numbers[index], *names[index]});
    }
    _back = &back;
    doSetStep(0);

    cancelButton.setOnClick([this]() {
        if (_step == 0) {
            cancel();
        } else {
            _charGen.confirmCancel([this]() { cancel(); });
        }
    });
    back.setOnClick([this]() {
        if (_step == 0) {
            cancel();
            return;
        }
        setStep(_step - 1);
        onSteppedBack();
    });
    followKeyboard(*_gui, {back.tag(), cancelButton.tag()});
}

void CharGenStepPanel::setStep(int step) {
    if (_step != step) {
        doSetStep(step);
    }
}

void CharGenStepPanel::doSetStep(int step) {
    _step = step;
    const bool tsl = _game.isTSL();
    showCharGenBackButton(*_back, tsl, _step != 0, _custom);
    for (int index = 0; index < static_cast<int>(_steps.size()); ++index) {
        const auto &controls = _steps[index];
        const bool current = index == _step;
        controls.light(current, tsl);
        // In TSL an earlier step's name keeps a green frame and a later
        // one's a dimmed one.
        if (tsl) {
            const glm::vec3 border = current         ? kTSLColorNewHighlight
                                     : index < _step ? kTSLColorNewGreen
                                                     : kTSLColorDisabledText;
            controls.name.setBorderColor(border);
        }
    }
    _gui->setActiveControl(_steps.at(_step).name);
}

void CharGenStepPanel::cancel() {
    _charGen.clearPackage();
    setStep(0);
    _charGen.openQuickOrCustom();
}

bool CharGenPointsScreen::handle(const input::Event &event) {
    if (event.type == input::EventType::KeyDown &&
        (event.key.code == input::KeyCode::Left || event.key.code == input::KeyCode::Right)) {
        // A held arrow steps once.
        if (!event.key.repeat) {
            if (event.key.code == input::KeyCode::Left) {
                lowerSelected();
            } else {
                raiseSelected();
            }
        }
        return true;
    }
    if (clickOnEnter(*this, event, "BTN_ACCEPT")) {
        return true;
    }
    return GameGUI::handle(event);
}

void CharGenPointsScreen::initRows(std::vector<PointsRow> rows) {
    _rows = std::move(rows);
    _gui->setHilightFollowsKeyboard(true);
    for (size_t index = 0; index < _rows.size(); ++index) {
        auto &row = _rows[index];
        row.value.setOnSelectionChanged([this, index](bool selected) {
            _rows[index].name.setTextPulsing(selected);
            _rows[index].value.setTextPulsing(selected);
            if (selected) {
                onRowSelected(index);
            }
        });
        // The name is pointed at but not lit: it hands its selection on to
        // the value at once.
        row.name.setSelectable(true);
        row.name.setOnSelectionChanged([this, index](bool selected) {
            if (selected) {
                _rows[index].name.setSelected(false);
                selectValue(_rows[index], true);
            }
        });
        // A minus or plus sounds as the pointer comes onto it, so its value
        // takes the selection silently.
        for (gui::Button *button : {&row.minus, &row.plus}) {
            button->setOnSelectionChanged([this, index](bool selected) {
                if (selected) {
                    selectValue(_rows[index], false);
                }
            });
        }
        row.minus.setOnClick([this]() {
            lowerSelected();
        });
        row.plus.setOnClick([this]() {
            raiseSelected();
        });
        for (gui::Control *part : std::initializer_list<gui::Control *> {&row.name, &row.minus, &row.plus}) {
            part->setTakesKeyboardOnHover(false);
        }
    }
}

void CharGenPointsScreen::selectValue(PointsRow &row, bool sound) {
    auto active = _gui->activeControl();
    if (active && &active->get() == &row.value) {
        return;
    }
    if (sound) {
        playEnterSound();
    }
    _gui->selectActiveControl(row.value);
}

bool CharGenPointsScreen::isRowName(const std::string &control) const {
    return std::any_of(_rows.begin(), _rows.end(), [&control](const PointsRow &row) {
        return row.name.tag() == control;
    });
}

// The points screens tell their rows' values by tag, and their names by
// the rows.
void CharGenPointsScreen::onClick(const std::string &control) {
    if (!boost::ends_with(control, "_POINTS_BTN") && !isRowName(control)) {
        GameGUI::onClick(control);
    }
}

void CharGenPointsScreen::onEntered(const std::string &control) {
    if (!isRowName(control)) {
        GameGUI::onEntered(control);
    }
}

void CharGenPointsScreen::lowerSelected() {
    playEnterSound();
    onMinusButtonClick();
}

void CharGenPointsScreen::raiseSelected() {
    playEnterSound();
    onPlusButtonClick();
}

void setUpChargenDescription(
    Game &game,
    Label &remainingLabel,
    ListBox &descriptionBox) {

    descriptionBox.setProtoMatchContent(true);
    descriptionBox.setOwnSound(true);

    // KotOR places the remaining-points panel to the left of the description.
    // Treating its right edge as the description's boundary collapses the
    // description width to zero. Only TSL authors these controls as aligned
    // right-column panels.
    if (!game.isTSL()) {
        return;
    }

    // Align the description box's right edge with the remaining-selections
    // bar's, keeping the left edge, now and whenever the GUI is laid out
    // again. The alignment takes the box's layout hook.
    auto align = [&remainingLabel, &descriptionBox]() {
        auto descExtent = descriptionBox.extent();
        const auto &remainingExtent = remainingLabel.extent();
        descExtent.width = std::max(0, remainingExtent.left + remainingExtent.width - descExtent.left);
        descriptionBox.setExtent(descExtent);
    };
    align();
    descriptionBox.setOnLayoutRefreshed(align);
}

} // namespace game

} // namespace reone
