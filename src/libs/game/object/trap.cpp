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

#include "reone/game/object/trap.h"

#include <algorithm>

#include <boost/algorithm/string.hpp>

#include "reone/game/event.h"
#include "reone/game/game.h"
#include "reone/game/messagelog.h"
#include "reone/game/object/area.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/door.h"
#include "reone/game/object/module.h"
#include "reone/game/object/placeable.h"
#include "reone/game/object/trigger.h"
#include "reone/game/party.h"
#include "reone/game/reputes.h"
#include "reone/game/script/runner.h"
#include "reone/game/twodautil.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include "reone/resource/provider/2das.h"

using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kTrapTriggeredStrRef = 1461;
// An armed trap goes off on an attacker that strikes it from within this range.
static constexpr float kStrikeRange = 4.0f;

// Mine blasts
static constexpr uint32_t kMineBlastDelayMilliseconds = 3000;
static constexpr int kMineBlastRoll = 20;
// The setter's Demolitions rank counts at half in a mine's blast.
static constexpr int kMineBlastRankDivisor = 2;
static constexpr int kMineBlastSuccessStrRef = 128534;
static constexpr int kMineBlastFailureStrRef = 128533;
static constexpr int kMineBlastReportStrRef = 128535;
// The report's custom tokens.
static constexpr int kMineBlastResultToken = 1;
static constexpr int kMineBlastTotalToken = 2;
static constexpr int kMineBlastRollToken = 3;
static constexpr int kMineBlastRankToken = 4;
static constexpr int kMineBlastBonusToken = 5;
static constexpr int kMineBlastDCToken = 6;

// A door's trap can be found and disarmed unless its record says otherwise; a
// trap trigger's only when it says so. A placeable's trap is neither
// detectable, disarmable nor one-shot unless its record says so.
Trap::Trap(Carrier carrier) :
    _carrier(carrier),
    _detectable(carrier == Carrier::Door),
    _disarmable(carrier == Carrier::Door),
    _oneShot(carrier != Carrier::Placeable) {
}

std::vector<TrapTypeRow> Trap::readTypes(ITwoDAs &twoDas) {
    auto traps = getRequiredTwoDA(twoDas, "traps");
    std::vector<TrapTypeRow> types;
    for (int type = 0; type < traps->getRowCount(); ++type) {
        TrapTypeRow row;
        row.script = boost::to_lower_copy(traps->getString(type, "trapscript"));
        // A blank model cell leaves the row's default model.
        if (const auto model = traps->getString(type, "model"); !model.empty()) {
            row.model = boost::to_lower_copy(model);
        }
        row.kitResRef = boost::to_lower_copy(traps->getString(type, "resref"));
        row.explosionSound = boost::to_lower_copy(traps->getString(type, "explosionsound"));
        row.nameStrRef = traps->getIntOpt(type, "trapname");
        row.setDC = traps->getIntOpt(type, "setdc");
        row.detectDCMod = traps->getIntOpt(type, "detectdcmod");
        row.disarmDCMod = traps->getIntOpt(type, "disarmdcmod");
        types.push_back(std::move(row));
    }
    return types;
}

bool Trap::isHostileTo(const Object &trapped, Faction faction, const Creature &creature) {
    return !isFriendReputation(getObjectReputation(trapped, creature, trapped.game())) &&
           faction != creature.faction();
}

void Trap::reportTriggered(Game &game) {
    game.messageLog().add(
        MessageLog::kFeedbackMessageType,
        MessageLog::Style::Normal,
        game.getFeedbackText(kTrapTriggeredStrRef));
}

void Trap::deserialize(const Gff &gff) {
    uint8_t type = 0;
    if (gff.readByte(type, "TrapType")) {
        _type = type;
    }
    gff.readBool(_detectable, "TrapDetectable");
    gff.readBool(_disarmable, "TrapDisarmable");
    gff.readBool(_oneShot, "TrapOneShot");
    gff.readInt(_ownerDemolitionsSkill, "OwnerDemolitions");
    gff.readResRef(_triggeredScript, "OnTrapTriggered");
    gff.readResRef(_disarmScript, "OnDisarm");
}

void Trap::resolveTriggeredScript(const Game &game) {
    static const std::string kDefaultTrapScript {"default"};
    if (_triggeredScript.empty() || _triggeredScript == kDefaultTrapScript) {
        _triggeredScript = game.trapType(_type).script;
    }
}

void Trap::deserializeArming(const Gff &gff, const SerializedIdentityContext &identityContext) {
    gff.readByte(_trapFlag, "TrapFlag");
    uint8_t dc = 0;
    if (gff.readByte(dc, "DisarmDC")) {
        _disarmDC = dc;
    }
    if (gff.readByte(dc, "TrapDetectDC")) {
        _detectDC = dc;
    }
    uint32_t linkedMineId = 0;
    if (gff.readDword(linkedMineId, "LinkedMine")) {
        _linkedMine = SavedObjectReference::fromSerializedId(linkedMineId, identityContext);
    }
}

void Trap::bindSavedReferences(const Game &game) {
    if (!_linkedMine.isInvalid()) {
        game.bindSavedObjectReference(_linkedMine);
    }
}

void Trap::loadTypeDCs(const Game &game) {
    const auto &row = game.trapType(_type);
    _disarmDC = row.disarmDCMod.value_or(_disarmDC);
    _detectDC = row.detectDCMod.value_or(_detectDC);
}

void Trap::deserializeMineDCs(const Gff &gff) {
    gff.readInt(_detectDC, "MineDetectDC");
    gff.readInt(_disarmDC, "MineDisarmDC");
}

static int shiftedDC(int dc, const Game &game) {
    return game.isTSL() ? std::max(dc + game.trapDifficultyModifier(), 1) : dc;
}

int Trap::detectDC(const Game &game) const {
    return shiftedDC(_detectDC, game);
}

int Trap::disarmDC(const Game &game) const {
    return shiftedDC(_disarmDC, game);
}

void Trap::spring(Object &owner, Faction faction, const Creature &caller, bool force) {
    if (caller.hasEffectImmunity(ImmunityType::Trap)) {
        return;
    }
    if (!force && !isHostileTo(owner, faction, caller)) {
        return;
    }
    auto &game = owner.game();
    if (isArmed()) {
        auto leader = game.party().getLeader();
        if (leader.get() == &caller) {
            reportTriggered(game);
        }
        // The door or placeable keeps the creature that set its trap off.
        if (auto *door = dyn_cast<Door>(&owner)) {
            door->setLastEnteredId(caller.id());
        } else if (auto *placeable = dyn_cast<Placeable>(&owner)) {
            placeable->setLastEnteredId(caller.id());
        }
        game.scriptRunner().run(_triggeredScript, owner.id());
        _detection.detectedBy.clear();
        // A door's armed trap takes its mine with it; a placeable's only when it goes off once.
        if (_oneShot) {
            _trapFlag = 0;
        }
        if (_carrier == Carrier::Door || _oneShot) {
            removeLinkedMine(game);
        }
    }
}

// A strike springs only a trap whose flag is exactly 1.
void Trap::springOnStrike(Object &owner, Faction faction, uint32_t attackerId) {
    if (_trapFlag != 1) {
        return;
    }
    auto attacker = owner.game().getObjectById<Creature>(attackerId);
    if (attacker && owner.getSquareDistanceTo(*attacker) <= kStrikeRange * kStrikeRange) {
        spring(owner, faction, *attacker, false);
    }
}

// A trap trigger always records the disarm. A door's or placeable's trap does
// so only while armed, and then is disarmed but stays among the area's traps;
// either way, no one has found it any more.
void Trap::receiveDisarmSignal(Object &owner, uint32_t disarmerId) {
    if (_carrier == Carrier::Trigger) {
        recordDisarm(owner, disarmerId);
        return;
    }
    if (isArmed()) {
        _trapFlag = 0;
        _disarmedOnSignal = true;
        recordDisarm(owner, disarmerId);
    }
    _detection.detectedBy.clear();
}

void Trap::recordDisarm(Object &owner, uint32_t disarmerId) {
    _disarmer = disarmerId;
    owner.game().scriptRunner().run(_disarmScript, owner.id());
}

void Trap::armMine(
    Object &owner,
    int trapType,
    int detectDC,
    int disarmDC,
    int ownerDemolitionsSkill,
    const std::shared_ptr<Trigger> &linkedMine,
    const std::shared_ptr<Creature> &setter,
    int blastBonus,
    bool blast) {
    auto &game = owner.game();
    _trapFlag = 1;
    _leftAreaTraps = false;
    _type = trapType;
    _triggeredScript = game.trapType(trapType).script;
    _detectDC = detectDC;
    _disarmDC = disarmDC;
    _detectable = true;
    _oneShot = true;
    _ownerDemolitionsSkill = ownerDemolitionsSkill;
    _disarmable = !game.isTSL();
    _linkedMine = SavedObjectReference::fromRuntimeId(linkedMine ? linkedMine->id() : script::kObjectInvalid);
    bindSavedReferences(game);
    if (blast) {
        MineSignal signal;
        signal.force = true;
        signal.blast = true;
        signal.blastBonus = blastBonus;
        signal.queue(owner, *setter, kMineBlastDelayMilliseconds);
    }
}

// A mine signal's integers, by place: whether the trap goes off on anyone,
// whether it goes off even so, whether it blows the lock, the blast's bonus,
// and whether the door swings open.
MineSignal::MineSignal(const std::vector<int32_t> &integers) {
    const auto integer = [&integers](size_t place) { return place < integers.size() ? integers[place] : 0; };
    force = integer(0) != 0;
    blast = integer(2) != 0 && integer(1) == 0;
    blastBonus = integer(3);
    opensDoor = integer(4) != 0;
}

void MineSignal::queue(Object &target, const Object &caller, uint32_t delayMilliseconds) const {
    target.game().queueScriptEvent(
        target, caller,
        Event(static_cast<int>(SavedSignalEventType::MineTriggered), {force, 0, blast, blastBonus, opensDoor}, {}, {}, {}),
        delayMilliseconds);
}

void Trap::setUpMine(const Game &game, int trapType, int detectDC, int disarmDC, int ownerDemolitionsSkill) {
    _type = trapType;
    _detectable = true;
    _disarmable = true;
    _detectDC = detectDC;
    _disarmDC = disarmDC;
    _ownerDemolitionsSkill = ownerDemolitionsSkill;
    _triggeredScript = game.trapType(trapType).script;
}

void Trap::hide() {
    _detectable = false;
    _disarmable = false;
}

std::optional<MineBlast> Trap::mineBlast(const std::shared_ptr<Creature> &setter, int bonus, int lockDC) const {
    if (!isArmed()) {
        return std::nullopt;
    }
    MineBlast blast;
    blast.setter = setter;
    blast.rank = setter ? setter->getUnopposedSkillRank(SkillType::Demolitions) : 0;
    blast.bonus = bonus;
    blast.total = blast.rank / kMineBlastRankDivisor + bonus + kMineBlastRoll;
    blast.lockDC = lockDC;
    blast.opens = blast.total >= lockDC;
    return blast;
}

void Trap::reportMineBlast(Game &game, const MineBlast &blast) {
    game.setCustomToken(kMineBlastResultToken,
                        game.getFeedbackText(blast.opens ? kMineBlastSuccessStrRef : kMineBlastFailureStrRef));
    game.setCustomToken(kMineBlastTotalToken, std::to_string(blast.total));
    game.setCustomToken(kMineBlastRollToken, std::to_string(kMineBlastRoll));
    game.setCustomToken(kMineBlastRankToken, std::to_string(blast.rank));
    game.setCustomToken(kMineBlastBonusToken, std::to_string(blast.bonus));
    game.setCustomToken(kMineBlastDCToken, std::to_string(blast.lockDC));
    game.messageLog().add(
        MessageLog::kFeedbackMessageType,
        MessageLog::Style::Normal,
        game.getFeedbackText(kMineBlastReportStrRef));
    spendMine(game);
}

void Trap::reportPlaceableMineBlast(Game &game, const MineBlast &blast) {
    if (blast.setter && game.party().getLeader() == blast.setter) {
        reportTriggered(game);
    }
    spendMine(game);
}

void Trap::spendMine(Game &game) {
    _trapFlag = 0;
    _detection.detectedBy.clear();
    removeLinkedMine(game);
}

std::shared_ptr<Trigger> Trap::linkedMine() const {
    return std::dynamic_pointer_cast<Trigger>(_linkedMine.boundObject());
}

// A linked mine still standing goes with its explosion, destroyed with the
// area's other objects.
void Trap::removeLinkedMine(Game &game) {
    if (auto mine = linkedMine()) {
        mine->setMineRemoval(MineRemoval::Explosion);
        game.module()->area()->destroyObject(*mine);
    }
    _linkedMine = SavedObjectReference {};
}

} // namespace game

} // namespace reone
