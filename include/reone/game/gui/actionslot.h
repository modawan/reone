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

#include <memory>
#include <optional>
#include <string>

#include "reone/game/contextaction.h"

namespace reone {

namespace audio {

class AudioSource;

}

namespace graphics {

class Texture;

}

namespace game {

class Game;
class Object;
struct ContextAction;
struct ServicesView;

/**
 * The action menus' answer to a selection: a refused power shows why on the
 * menu for five seconds, fading over the second half, with the rejection
 * sound; a form, implant mode or behaviour announces itself for four seconds.
 */
class ActionMenuFeedback {
public:
    /**
     * Sound the rejection and show the message of \p reason, none when the
     * game has no message for it. No reason only sounds.
     */
    void reject(PowerUnavailableReason reason, const Game &game, ServicesView &services);
    /** Sound the acceptance of a selection. */
    void accept(ServicesView &services);
    /** Sound a menu scrolling to another entry. */
    void scroll(ServicesView &services);
    /** Show \p message, the outcome of a selection, for a while; none shows an empty line. */
    void announce(std::optional<uint32_t> message);
    /** Take the rejection message away. */
    void clearRejection() { _remaining = 0.0f; }
    /** Take the announcement away. */
    void clearAnnouncement() { _announcementRemaining = 0.0f; }
    void update(float dt);

    /** The rejection message is shown. */
    bool active() const { return _remaining > 0.0f; }
    /** The interface string of the rejection message; none for an empty line. */
    std::optional<uint32_t> message() const { return _message; }
    bool announcing() const { return _announcementRemaining > 0.0f; }
    std::string text(const Game &game) const;
    std::string announcementText(const Game &game) const;
    /** The opacity of the menu's description line, which a rejection fades out. */
    float descriptionOpacity() const;

private:
    /** The seconds the rejection message has left. */
    float _remaining {0.0f};
    std::optional<uint32_t> _message;
    std::shared_ptr<audio::AudioSource> _sound;
    float _announcementRemaining {0.0f};
    std::optional<uint32_t> _announcement;
};

/** The tutorial window that the first scroll of an action menu brings. */
inline constexpr int kActionMenuTutorial = 5;

struct ActionSlot {
    std::vector<ContextAction> actions;
    size_t indexSelected {0};
};

/** The opacity of the frame of a personal bar or target column with no entries, hovered or not. */
inline constexpr float kEmptyActionFrameAlpha = 0.5f;
/** The opacity of the icon of an entry that can't be taken now. */
inline constexpr float kUnavailableIconOpacity = 0.25f;

/**
 * A personal bar's icon blinks as its entry is taken: it fades out over a
 * tenth of a second and back in over the next. Another icon taking its
 * place ends the blink.
 */
class ActionIconBlink {
public:
    /** Starts the blink on the icon of \p entry. */
    void start(const ContextAction &entry, ServicesView &services);
    void update(float dt);
    /** Ends the blink when the entry \p slot shows has another icon than the one it started on. */
    void follow(const ActionSlot &slot, ServicesView &services);
    /** The icon's opacity while it blinks, in place of its usual one; none once it is done. */
    std::optional<float> opacity() const;

private:
    float _remaining {0.0f};
    std::shared_ptr<graphics::Texture> _icon;
};

/**
 * What tells a menu entry from another: its kind and its power, item, feat,
 * skill, form, implant mode or behaviour.
 */
struct EntryIdentity {
    ActionType type {ActionType::Invalid};
    FeatType feat {FeatType::Invalid};
    SkillType skill {SkillType::Invalid};
    int subSkill {0};
    std::optional<SpellType> spell;
    /** The id of the entry's item, but for a worn item's power, which another item may grant next. */
    std::optional<uint32_t> item;
    bool form {false};
    std::optional<int> implantMode;
    std::optional<NPCAIStyle> behavior;

    explicit EntryIdentity(const ContextAction &entry);

    bool operator==(const EntryIdentity &other) const;
};

/** The two entries are the same power, item, feat, skill, form, implant mode or behaviour. */
bool isSameEntry(const ContextAction &left, const ContextAction &right);

/** Draw the icon of \p action at \p opacity. */
void renderContextActionIconWithOpacity(const ContextAction &action, glm::mat4 transform, float opacity, ServicesView &services);

/** Draw the icon of \p action, dimmed unless \p enabled. */
void renderContextActionIcon(const ContextAction &action, glm::mat4 transform, bool enabled, ServicesView &services);

/** The name of the power \p action casts: its feat's when a feat grants it, or else its own. */
std::string contextActionPowerName(const ContextAction &action, ServicesView &services);

/** \p name followed by \p count in brackets when more than one is left. */
std::string withItemCount(const std::string &name, int count);

/**
 * The name of \p action, an entry of \p target's menu, followed by the count
 * of the items it uses when more than one is left.
 */
std::string targetEntryName(const ContextAction &action, const Object &target, const Game &game, ServicesView &services);

} // namespace game
} // namespace reone
