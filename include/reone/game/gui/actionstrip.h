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

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "actionslot.h"

namespace reone {

namespace graphics {

class Texture;

}

namespace gui {

class Control;
class IGUI;

} // namespace gui

namespace game {

class ActionBar;
class Game;
class SelectionOverlay;

struct ServicesView;

/**
 * The strip of slots that the play interface made for a controller shows in
 * place of the target menu's columns and the personal bars, holding the
 * entries of both by their kind: the target's default action, the leader's
 * feats and skills, its powers against the target, grenades and mines, its
 * powers on itself, the items it uses, and in TSL its forms and behaviours.
 * TSL puts the default action, the feats and the skills in one slot, and its
 * weapon swap after them. Stealth is the last of the skills.
 *
 * One slot is always chosen, the first unless the pad chose another, and stands
 * out. An entry is taken as the column or the bar it comes from takes it.
 */
class ActionStrip {
public:
    ActionStrip(Game &game, ServicesView &services, SelectionOverlay &select, ActionBar &bar, gui::IGUI &gui);

    /** Fills the slots from the columns and the bars as they stand this frame. */
    void update();
    /** Draws the slots' icons, over the interface. */
    void render(bool leaderDown);

    /** Chooses the slot with entries before or after the chosen one, going round. */
    void step(bool previous);
    /** Moves the chosen slot to its previous or next entry, going round. */
    void turn(bool previous);
    /**
     * Takes the chosen slot's entry; see SelectionOverlay::useColumn. Once it
     * is taken in place of all else the first slot is chosen again.
     *
     * @return whether it holds an order, which the default action is not
     */
    bool take(bool replacesOrders);
    /** What the player chose on a strip: its slot, and the entry each slot was turned to. */
    struct Choices {
        uint32_t leaderId {0};
        size_t chosen {0};
        std::vector<std::optional<EntryIdentity>> turnedTo;
    };
    Choices choices() const;
    /**
     * Goes on with the choices made on a strip before, if there was one. Where
     * the column or the bar has been set to another entry since, its entry is
     * taken. A slot turned to none takes that of the first of its menus set to
     * one past their first, but for the first slot, which keeps to its own.
     */
    void continueFrom(const std::optional<Choices> &choices);
    bool isFirstChosen() const { return _chosen == 0; }
    void chooseFirst() { _chosen = 0; }

private:
    /** Where an entry comes from: stealth, the weapon swap, the default action, a column of the target menu, or a personal bar after them. */
    struct Entry {
        int menu;
        size_t index;
    };

    /** The controls a slot shows with, large while it is chosen and small otherwise. */
    struct Look {
        std::shared_ptr<gui::Control> border;
        std::shared_ptr<gui::Control> arrows;
        std::shared_ptr<gui::Control> icon;
    };

    struct Slot {
        Look large;
        Look small;
        std::vector<Entry> entries;
        size_t shown {0};
        /** The entry it was turned to, which it stays on while it offers it. */
        std::optional<EntryIdentity> turnedTo;
    };

    Game &_game;
    ServicesView &_services;
    SelectionOverlay &_select;
    ActionBar &_bar;

    std::vector<Slot> _slots;
    size_t _chosen {0};
    uint32_t _leaderId {0};
    /** The target last frame, by its id; none without one. */
    std::optional<uint32_t> _targetId;
    /** The weapon swap, which only the strip offers as an entry. */
    ContextAction _swapWeapons {ActionType::SwitchWeapons};
    std::shared_ptr<graphics::Texture> _swapWeaponsIcon;
    /** Going into stealth and out of it, which only the strip has an entry for. */
    ContextAction _stealth {SkillType::Stealth};

    /** The entry's action; none for the default action, or one that is gone. */
    const ContextAction *actionOf(const Entry &entry) const;
    void gather();
    /** The entry of \p slot that the column or the bar of \p entry is set to; none when another slot holds it. */
    const Entry *setEntryOf(const Slot &slot, const Entry &entry) const;
    /** Whether the leader may swap its two sets of weapons: in TSL, with a weapon in either. */
    bool offersWeaponSwap() const;
    /** What the swap does with the weapons the leader has: switches, equips or unequips one or two. */
    std::string weaponSwapName() const;
    void swapWeapons(bool replacesOrders);
    /** Whether the leader can go into stealth, and is in no fight, which ends it. */
    bool offersStealth() const;
    std::string stealthName() const;
    void toggleStealth();
    /** Whether an entry is the weapon swap or stealth, which no column or bar has. */
    static bool isOwnEntry(const EntryIdentity &entry);
    /** Points the bar at the chosen entry, if it is the bar's, and has it describe any other. */
    void describeChosen();
    void present();
    /** What South does to the target: its icon and its name's string. */
    struct DefaultAction {
        const char *icon;
        int name;
    };
    DefaultAction defaultAction() const;
};

} // namespace game

} // namespace reone
