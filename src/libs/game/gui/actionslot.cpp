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

#include "reone/game/gui/actionslot.h"

#include <algorithm>
#include <tuple>

#include "reone/audio/mixer.h"
#include "reone/game/contextaction.h"
#include "reone/game/d20/feat.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/skill.h"
#include "reone/game/d20/skills.h"
#include "reone/game/d20/spell.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/gui/sounds.h"
#include "reone/game/object.h"
#include "reone/game/object/item.h"
#include "reone/game/types.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"

namespace reone {
namespace game {

static std::string g_attackIcon("i_attack");
static constexpr char kDoorSaberIcon[] = "i_doorsaber";

static constexpr int kAttackStrRef = 375;
static constexpr int kBashStrRef = 368;
static constexpr int kDisableMineStrRef = 370;
// TSL's own: only TSL offers these entries, and KotOR's talk table has other
// text at these strings.
static constexpr int kDoorSaberStrRef = 48208;
static constexpr int kMineOnDoorStrRef = 48089;
static constexpr int kMineOnLockStrRef = 48180;

/** The menu messages of a refused power. */
static constexpr uint32_t kInsufficientForceMessage = 38613;
static constexpr uint32_t kForbiddenEquipmentMessage = 38614;
static constexpr uint32_t kRequiredEquipmentMessage = 38615;
static constexpr uint32_t kMinimumRangeMessage = 42422;
static constexpr uint32_t kNoOneToHealMessage = 42498;
static constexpr uint32_t kPlayerCharacterDownMessage = 47936;
/** TSL's own. */
static constexpr uint32_t kInsufficientVitalityMessage = 48437;
/** The seconds a rejection message is shown. */
static constexpr float kRejectionDuration = 5.0f;
/** The seconds a form, implant-mode or behaviour selection announces itself. */
static constexpr float kAnnouncementDuration = 4.0f;
/** The opacity of an icon that cannot be used. */
static constexpr float kUnavailableIconOpacity = 0.25f;
/** The seconds a blinking icon takes to fade out, and again to fade back in. */
static constexpr float kIconBlinkStepSeconds = 0.1f;

void ActionMenuFeedback::reject(PowerUnavailableReason reason, const Game &game, ServicesView &services) {
    switch (reason) {
    case PowerUnavailableReason::InsufficientForce:
        _message = kInsufficientForceMessage;
        break;
    case PowerUnavailableReason::ForbiddenEquipment:
        _message = kForbiddenEquipmentMessage;
        break;
    case PowerUnavailableReason::RequiredEquipment:
        _message = kRequiredEquipmentMessage;
        break;
    case PowerUnavailableReason::MinimumRange:
        _message = kMinimumRangeMessage;
        break;
    case PowerUnavailableReason::NoOneToHeal:
        _message = kNoOneToHealMessage;
        break;
    case PowerUnavailableReason::PlayerCharacterDown:
        _message = kPlayerCharacterDownMessage;
        break;
    case PowerUnavailableReason::InsufficientVitality:
        if (game.isTSL()) {
            _message = kInsufficientVitalityMessage;
        } else {
            _message.reset();
        }
        break;
    case PowerUnavailableReason::None:
        break;
    }
    if (reason != PowerUnavailableReason::None) {
        _remaining = kRejectionDuration;
    }
    _sound = services.game.guiSounds.play(services.game.guiSounds.getActionUnavailable());
}

void ActionMenuFeedback::accept(ServicesView &services) {
    _sound = services.game.guiSounds.play(services.game.guiSounds.getActionAccepted());
}

void ActionMenuFeedback::scroll(ServicesView &services) {
    _sound = services.game.guiSounds.play(services.game.guiSounds.getActionMenuScroll());
}

void ActionMenuFeedback::announce(std::optional<uint32_t> message) {
    _announcement = message;
    _announcementRemaining = kAnnouncementDuration;
}

void ActionMenuFeedback::update(float dt) {
    if (_remaining > 0.0f) {
        _remaining -= dt;
    }
    if (_announcementRemaining > 0.0f) {
        _announcementRemaining -= dt;
    }
}

std::string ActionMenuFeedback::text(const Game &game) const {
    return _message ? game.getInterfaceText(*_message) : std::string();
}

std::string ActionMenuFeedback::announcementText(const Game &game) const {
    return _announcement ? game.getInterfaceText(*_announcement) : std::string();
}

float ActionMenuFeedback::descriptionOpacity() const {
    // The line holds for the first half of the rejection, then fades.
    return active() ? std::min(1.0f, 2.0f * _remaining / kRejectionDuration) : 1.0f;
}

EntryIdentity::EntryIdentity(const ContextAction &entry) :
    type(entry.type),
    feat(entry.feat),
    skill(entry.skill),
    subSkill(entry.subSkill),
    form(entry.form) {
    if (entry.spell) {
        spell = entry.spell->type;
    }
    if (entry.item && !entry.equipmentPower) {
        item = entry.item->id();
    }
    if (entry.implant) {
        implantMode = entry.implant->mode;
    }
    if (entry.behavior) {
        behavior = entry.behavior->style;
    }
}

bool EntryIdentity::operator==(const EntryIdentity &other) const {
    return std::tie(type, feat, skill, subSkill, spell, item, form, implantMode, behavior) ==
           std::tie(other.type, other.feat, other.skill, other.subSkill, other.spell, other.item, other.form, other.implantMode, other.behavior);
}

bool isSameEntry(const ContextAction &left, const ContextAction &right) {
    return EntryIdentity(left) == EntryIdentity(right);
}

static std::shared_ptr<graphics::Texture> contextActionIcon(const ContextAction &action, ServicesView &services);

void renderContextActionIcon(const ContextAction &action, glm::mat4 transform, bool enabled, ServicesView &services) {
    renderContextActionIconWithOpacity(action, transform, enabled ? 1.0f : kUnavailableIconOpacity, services);
}

void ActionIconBlink::start(const ContextAction &entry, ServicesView &services) {
    _remaining = 2.0f * kIconBlinkStepSeconds;
    _icon = contextActionIcon(entry, services);
}

void ActionIconBlink::update(float dt) {
    _remaining = std::max(0.0f, _remaining - dt);
    if (_remaining <= 0.0f) {
        _icon.reset();
    }
}

void ActionIconBlink::follow(const ActionSlot &slot, ServicesView &services) {
    if (_remaining <= 0.0f) {
        return;
    }
    std::shared_ptr<graphics::Texture> shown;
    if (slot.indexSelected < slot.actions.size()) {
        shown = contextActionIcon(slot.actions[slot.indexSelected], services);
    }
    if (shown != _icon) {
        _remaining = 0.0f;
        _icon.reset();
    }
}

std::optional<float> ActionIconBlink::opacity() const {
    if (_remaining <= 0.0f) {
        return std::nullopt;
    }
    if (_remaining > kIconBlinkStepSeconds) {
        return (_remaining - kIconBlinkStepSeconds) / kIconBlinkStepSeconds;
    }
    return 1.0f - _remaining / kIconBlinkStepSeconds;
}

/** The icon an action menu shows for \p action; none when it has none. */
static std::shared_ptr<graphics::Texture> contextActionIcon(const ContextAction &action, ServicesView &services) {
    std::shared_ptr<graphics::Texture> texture;

    if (action.implant) {
        texture = services.resource.textures.get(action.implant->icon, graphics::TextureUsage::GUI);
    }
    if (action.behavior) {
        texture = services.resource.textures.get(action.behavior->icon, graphics::TextureUsage::GUI);
    }
    switch (action.type) {
    case ActionType::AttackObject:
        texture = services.resource.textures.get(g_attackIcon, graphics::TextureUsage::GUI);
        break;
    case ActionType::DoorSaber:
        texture = services.resource.textures.get(kDoorSaberIcon, graphics::TextureUsage::GUI);
        break;
    case ActionType::UseFeat: {
        std::shared_ptr<Feat> feat(services.game.feats.get(action.feat));
        if (feat) {
            texture = feat->icon;
        }
        break;
    }
    case ActionType::UseSkill: {
        if (action.item) {
            texture = action.item->icon();
        } else if (action.skill == SkillType::Demolitions) {
            const bool recover = action.subSkill == static_cast<int>(SubSkill::RecoverTrap);
            texture = services.resource.textures.get(recover ? "i_recovermine" : "i_disablemine", graphics::TextureUsage::GUI);
        } else if (std::shared_ptr<Skill> skill = services.game.skills.get(action.skill)) {
            texture = skill->icon;
        }
        break;
    }
    case ActionType::CastSpellAtObject: {
        // A power a feat grants shows its feat's icon, and an item's use the
        // item's. A droid's item power shows its spell's icon, or without one
        // the item's.
        if (action.feat != FeatType::Invalid) {
            if (std::shared_ptr<Feat> feat = services.game.feats.get(action.feat)) {
                texture = feat->icon;
            }
        } else if (action.item && !action.equipmentPower) {
            texture = action.item->icon();
        } else if (const auto &spellIcon = action.spell->icon) {
            texture = spellIcon;
        } else if (action.item) {
            texture = action.item->icon();
        }
        break;
    }
    default:
        break;
    }
    return texture;
}

void renderContextActionIconWithOpacity(const ContextAction &action, glm::mat4 transform, float opacity, ServicesView &services) {
    auto texture = contextActionIcon(action, services);
    if (!texture)
        return;

    // An icon whose TXI blends it additively is added onto what lies behind
    // it, as a control's fill is, so its dark ground does not show.
    graphics::drawImageQuad(services.graphics, *texture, transform,
                            glm::vec4(1.0f, 1.0f, 1.0f, opacity),
                            graphics::ShaderProgramId::mvpIcon);
}

/** The name of the feat \p type; empty when there is no such feat. */
static std::string featName(FeatType type, ServicesView &services) {
    std::shared_ptr<Feat> feat(services.game.feats.get(type));
    return feat ? feat->name : std::string();
}

std::string contextActionPowerName(const ContextAction &action, ServicesView &services) {
    return action.feat != FeatType::Invalid ? featName(action.feat, services) : action.spell->name;
}

std::string withItemCount(const std::string &name, int count) {
    return count > 1 ? name + " (" + std::to_string(count) + ")" : name;
}

std::string targetEntryName(const ContextAction &action, const Object &target, const Game &game, ServicesView &services) {
    std::string name;
    int count = 0;
    switch (action.type) {
    case ActionType::AttackObject:
        return game.getInterfaceText(target.type() == ObjectType::Creature ? kAttackStrRef : kBashStrRef);
    case ActionType::DoorSaber:
        return game.getInterfaceText(kDoorSaberStrRef);
    case ActionType::UseFeat:
        return featName(action.feat, services);
    case ActionType::UseSkill:
        if (!action.item) {
            if (action.skill == SkillType::Security) {
                return game.getInterfaceText(kSecurityStrRef);
            }
            const bool recover = action.subSkill == static_cast<int>(SubSkill::RecoverTrap);
            return game.getInterfaceText(recover ? kRecoverActionStrRef : kDisableMineStrRef);
        }
        name = action.item->localizedName();
        if (action.skill == SkillType::Demolitions) {
            // A mine kit says whether it is set on a door or a lock.
            const bool door = target.type() == ObjectType::Door;
            name += " (" + game.getInterfaceText(door ? kMineOnDoorStrRef : kMineOnLockStrRef) + ")";
            count = action.item->stackSize();
        } else {
            count = std::max(action.item->stackSize(), action.item->charges());
        }
        break;
    case ActionType::CastSpellAtObject:
        if (!action.item || action.equipmentPower) {
            return contextActionPowerName(action, services);
        }
        name = action.item->localizedName();
        count = action.containerUse ? std::max(action.item->stackSize(), action.item->charges()) : action.item->stackSize();
        break;
    default:
        return "";
    }
    return withItemCount(name, count);
}

} // namespace game
} // namespace reone
