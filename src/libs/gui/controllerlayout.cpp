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

#include "reone/gui/controllerlayout.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <set>
#include <string_view>

#include "reone/gui/types.h"

using namespace reone::resource::generated;

namespace reone {

namespace gui {

/** Far enough to the left of any layout that nothing there shows. */
static constexpr int kOffScreen = -10000;

/** What an unset string reference reads as. */
static constexpr uint32_t kNoStrRef = 0xffffffff;

// The name a tag gives its control, without what tells its kind.
static std::string nameOf(const std::string &tag) {
    static constexpr std::string_view kKinds[] {"BTN", "LBL", "LBH", "LBLH"};
    std::string name;
    std::transform(tag.begin(), tag.end(), std::back_inserter(name), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    for (std::string_view kind : kKinds) {
        const size_t length = kind.size();
        if (name.size() <= length + 1) {
            continue;
        }
        if (name.compare(0, length, kind) == 0 && name[length] == '_') {
            return name.substr(length + 1);
        }
        if (name.compare(name.size() - length, length, kind) == 0 && name[name.size() - length - 1] == '_') {
            return name.substr(0, name.size() - length - 1);
        }
    }
    return name;
}

static GUI_CONTROLS *findControl(std::vector<GUI_CONTROLS> &controls, const std::string &tag) {
    auto found = std::find_if(controls.begin(), controls.end(), [&tag](const auto &control) { return control.TAG == tag; });
    return found != controls.end() ? &*found : nullptr;
}

// A list takes its rows and its scroll bar along: the bar keeps its distance
// from the list's right edge, and it and the rows grow with the list.
static void placeAt(GUI_CONTROLS &list, const GUI_EXTENT &place) {
    const GUI_EXTENT from = list.EXTENT;
    const int wider = place.WIDTH - from.WIDTH;
    const int higher = place.HEIGHT - from.HEIGHT;
    if (list.PROTOITEM) {
        auto &row = list.PROTOITEM->EXTENT;
        row.LEFT += place.LEFT - from.LEFT;
        row.TOP += place.TOP - from.TOP;
        row.WIDTH = std::max(row.WIDTH + wider, 1);
    }
    if (list.SCROLLBAR) {
        auto &bar = list.SCROLLBAR->EXTENT;
        bar.LEFT += place.LEFT - from.LEFT + (list.LEFTSCROLLBAR != 0 ? 0 : wider);
        bar.TOP += place.TOP - from.TOP;
        bar.HEIGHT = std::max(bar.HEIGHT + higher, 1);
    }
    list.EXTENT = place;
}

// The control takes a label's place, frame, text and links, and keeps its own
// kind and hilight.
static GUI_CONTROLS standFor(GUI_CONTROLS control, const GUI_CONTROLS &source, bool ownText = false) {
    placeAt(control, source.EXTENT);
    control.BORDER = source.BORDER;
    if (source.TEXT) {
        const auto own = control.TEXT;
        control.TEXT = source.TEXT;
        // A label left without a text gets it from the screen.
        if (own && (ownText || (source.TEXT->STRREF == kNoStrRef && source.TEXT->TEXT.empty()))) {
            control.TEXT->STRREF = own->STRREF;
            control.TEXT->TEXT = own->TEXT;
        }
    }
    control.ID = source.ID;
    control.MOVETO = source.MOVETO;
    control.Obj_Parent = source.Obj_Parent;
    control.Obj_ParentID = source.Obj_ParentID;
    return control;
}

// The controls the rules give another's place. The sources are the layout's as
// it was, so two controls can trade places; one that is a source twice is
// there twice.
static void standIn(std::vector<GUI_CONTROLS> &controls, const resource::generated::GUI &keyboard, const ControllerLayout &rules, int &nextId) {
    const std::vector<GUI_CONTROLS> original = controls;
    std::set<size_t> taken;
    for (const auto &rule : rules.stands) {
        const auto wanted = std::find_if(keyboard.CONTROLS.begin(), keyboard.CONTROLS.end(), [&rule](const auto &control) { return control.TAG == rule.tag; });
        const auto source = std::find_if(original.begin(), original.end(), [&rule](const auto &control) { return control.TAG == rule.source; });
        if (wanted == keyboard.CONTROLS.end() || source == original.end()) {
            continue;
        }
        const size_t index = source - original.begin();
        if (taken.insert(index).second) {
            controls[index] = standFor(*wanted, *source, rule.ownText);
        } else {
            controls.push_back(standFor(*wanted, *source, rule.ownText));
            controls.back().ID = nextId++;
        }
    }
    // One whose tag has gone to another keeps none the screen knows.
    for (size_t i = 0; i < original.size(); ++i) {
        if (taken.count(i) == 0 && std::any_of(rules.stands.begin(), rules.stands.end(), [&](const auto &rule) { return rule.tag == controls[i].TAG; })) {
            controls[i].TAG += "_OWN";
        }
    }
}

// The list takes the rows' place, and the first row's: its ID, and the links
// of the first and the last that lead away from the rows.
static void replaceRows(std::vector<GUI_CONTROLS> &controls, GUI_CONTROLS list, const std::string &firstTag, const std::string &lastTag) {
    // The rows are named alike but for their numbers.
    const auto stem = [](const std::string &tag) { return tag.substr(0, tag.find_last_not_of("0123456789") + 1); };
    const auto number = [&stem](const std::string &tag) { return std::stoi(tag.substr(stem(tag).size())); };
    const std::string rowStem = stem(firstTag);
    const int firstNumber = number(firstTag);
    const int lastNumber = number(lastTag);
    const auto isRow = [&](const GUI_CONTROLS &control) {
        if (control.TAG.size() == stem(control.TAG).size() || stem(control.TAG) != rowStem) {
            return false;
        }
        const int row = number(control.TAG);
        return row >= firstNumber && row <= lastNumber;
    };
    std::set<int> rowIds;
    for (const auto &control : controls) {
        if (isRow(control)) {
            rowIds.insert(control.ID);
        }
    }
    const GUI_CONTROLS *first = findControl(controls, firstTag);
    const GUI_CONTROLS *last = findControl(controls, lastTag);
    if (!first || !last) {
        return;
    }
    const auto leadingAway = [&rowIds](int id) { return rowIds.count(id) > 0 ? -1 : id; };
    GUI_EXTENT area = first->EXTENT;
    area.HEIGHT = last->EXTENT.TOP + last->EXTENT.HEIGHT - area.TOP;
    placeAt(list, area);
    if (list.PROTOITEM) {
        // A row leaves room for the scroll bar.
        const int bar = list.SCROLLBAR ? list.SCROLLBAR->EXTENT.WIDTH : 0;
        list.PROTOITEM->EXTENT = {first->EXTENT.HEIGHT, area.LEFT, area.TOP, area.WIDTH - bar};
    }
    const int listId = first->ID;
    list.ID = listId;
    list.MOVETO.UP = leadingAway(first->MOVETO.UP);
    list.MOVETO.LEFT = leadingAway(first->MOVETO.LEFT);
    list.MOVETO.RIGHT = leadingAway(first->MOVETO.RIGHT);
    list.MOVETO.DOWN = leadingAway(last->MOVETO.DOWN);
    list.Obj_Parent = first->Obj_Parent;
    list.Obj_ParentID = first->Obj_ParentID;

    const size_t index = first - controls.data();
    controls[index] = std::move(list);
    controls.erase(std::remove_if(controls.begin(), controls.end(), isRow), controls.end());
    for (auto &control : controls) {
        if (control.ID == listId) {
            continue;
        }
        for (int *link : {&control.MOVETO.UP, &control.MOVETO.DOWN, &control.MOVETO.LEFT, &control.MOVETO.RIGHT}) {
            if (rowIds.count(*link) > 0) {
                *link = listId;
            }
        }
    }
}

resource::generated::GUI adaptControllerLayout(
    resource::generated::GUI controller,
    const resource::generated::GUI &keyboard,
    const ControllerLayout &rules) {
    // A control with a higher ID is drawn over one with a lower, and some of
    // these layouts list them in another order.
    auto &controls = controller.CONTROLS;
    std::stable_sort(controls.begin(), controls.end(), [](const auto &left, const auto &right) { return left.ID < right.ID; });
    int nextId = 0;
    for (const auto &control : controls) {
        nextId = std::max(nextId, control.ID + 1);
    }
    standIn(controls, keyboard, rules, nextId);
    for (const auto &wanted : keyboard.CONTROLS) {
        const auto rows = std::find_if(rules.rows.begin(), rules.rows.end(), [&wanted](const auto &rule) { return rule.list == wanted.TAG; });
        if (std::find(rules.kept.begin(), rules.kept.end(), wanted.TAG) != rules.kept.end()) {
            GUI_CONTROLS kept = wanted;
            kept.Obj_Parent = controller.TAG;
            kept.Obj_ParentID = -1;
            kept.MOVETO = GUI_CONTROLS_MOVETO();
            if (GUI_CONTROLS *own = findControl(controls, wanted.TAG)) {
                kept.ID = own->ID;
                *own = std::move(kept);
            } else {
                kept.ID = nextId++;
                controls.push_back(std::move(kept));
            }
            continue;
        }
        if (GUI_CONTROLS *own = findControl(controls, wanted.TAG)) {
            own->CONTROLTYPE = wanted.CONTROLTYPE;
            continue;
        }
        if (rows != rules.rows.end() && findControl(controls, rows->first)) {
            replaceRows(controls, wanted, rows->first, rows->last);
            continue;
        }
        if (rows != rules.rows.end()) {
            // Another list has taken the rows: the two lie in one place.
            const auto other = std::find_if(rules.rows.begin(), rules.rows.end(), [&](const auto &rule) { return rule.first == rows->first && rule.list != wanted.TAG; });
            const GUI_CONTROLS *placed = other != rules.rows.end() ? findControl(controls, other->list) : nullptr;
            if (placed) {
                GUI_CONTROLS list = wanted;
                placeAt(list, placed->EXTENT);
                if (list.PROTOITEM && placed->PROTOITEM) {
                    list.PROTOITEM->EXTENT = placed->PROTOITEM->EXTENT;
                }
                list.ID = nextId++;
                list.MOVETO = placed->MOVETO;
                list.Obj_Parent = placed->Obj_Parent;
                list.Obj_ParentID = placed->Obj_ParentID;
                controls.push_back(std::move(list));
                continue;
            }
        }
        const bool button = wanted.CONTROLTYPE == static_cast<int>(ControlType::Button);
        const auto label = button ? std::find_if(controls.begin(), controls.end(), [&](const auto &control) {
            const bool stands = std::any_of(keyboard.CONTROLS.begin(), keyboard.CONTROLS.end(), [&control](const auto &other) { return other.TAG == control.TAG; });
            return !stands && nameOf(control.TAG) == nameOf(wanted.TAG);
        })
                                  : controls.end();
        if (label != controls.end()) {
            *label = standFor(wanted, *label);
            continue;
        }
        GUI_CONTROLS added = wanted;
        added.ID = nextId++;
        added.MOVETO = GUI_CONTROLS_MOVETO();
        added.Obj_Parent = controller.TAG;
        added.Obj_ParentID = -1;
        GUI_EXTENT away = wanted.EXTENT;
        away.LEFT = kOffScreen;
        placeAt(added, away);
        controls.push_back(std::move(added));
    }
    for (const auto &rule : rules.places) {
        const GUI_EXTENT extent {rule.rect.w, rule.rect.x, rule.rect.y, rule.rect.z};
        if (rule.tag == controller.TAG) {
            controller.EXTENT = extent;
        } else if (GUI_CONTROLS *control = findControl(controls, rule.tag)) {
            placeAt(*control, extent);
            if (const GUI_CONTROLS *look = findControl(controls, rule.look)) {
                control->BORDER = look->BORDER;
                if (control->TEXT && look->TEXT) {
                    control->TEXT->FONT = look->TEXT->FONT;
                }
            }
            if (rule.behind) {
                // The first of the controls is drawn first.
                const auto at = controls.begin() + (control - controls.data());
                std::rotate(controls.begin(), at, at + 1);
            }
        }
    }
    for (const auto &tag : rules.hidden) {
        if (GUI_CONTROLS *control = findControl(controls, tag)) {
            GUI_EXTENT away = control->EXTENT;
            away.LEFT = kOffScreen;
            placeAt(*control, away);
        }
    }
    // One in a control that is gone is in the panel.
    std::set<std::string> tags {controller.TAG};
    for (const auto &control : controls) {
        tags.insert(control.TAG);
    }
    for (auto &control : controls) {
        if (tags.count(control.Obj_Parent) == 0) {
            control.Obj_Parent = controller.TAG;
        }
    }
    return controller;
}

} // namespace gui

} // namespace reone
