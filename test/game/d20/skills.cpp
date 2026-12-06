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

#include <gtest/gtest.h>

#include "reone/game/d20/skill.h"
#include "reone/game/d20/skills.h"

using namespace reone;
using namespace reone::game;

namespace {

Skill skillOpenTo(bool npcs, bool droids) {
    Skill skill;
    skill.npcCanUse = npcs;
    skill.droidCanUse = droids;
    return skill;
}

const LevellingCreature kPlayer {true, false, "player"};
const LevellingCreature kCompanion {false, false, "carth"};
const LevellingCreature kDroid {false, true, "t3m4"};
const LevellingCreature kG0T0 {false, true, "G0T0"};

} // namespace

TEST(SkillRaiseRefusal, player_character_rules_refuse_no_skill) {
    const Skill closed = skillOpenTo(false, false);
    EXPECT_EQ(SkillRaiseRefusal::None, skillRaiseRefusal(closed, SkillType::Repair, kPlayer, false));
    EXPECT_EQ(SkillRaiseRefusal::None, skillRaiseRefusal(closed, SkillType::Repair, {true, true, "player"}, true));
}

TEST(SkillRaiseRefusal, a_skill_closed_to_non_player_characters_is_refused_before_one_closed_to_droids) {
    const Skill closed = skillOpenTo(false, false);
    EXPECT_EQ(SkillRaiseRefusal::NotPlayerCharacter, skillRaiseRefusal(closed, SkillType::Persuade, kCompanion, false));
    EXPECT_EQ(SkillRaiseRefusal::NotPlayerCharacter, skillRaiseRefusal(closed, SkillType::Persuade, kDroid, false));
}

TEST(SkillRaiseRefusal, a_skill_closed_to_droids_is_refused_to_a_droid_only) {
    const Skill droidsClosed = skillOpenTo(true, false);
    EXPECT_EQ(SkillRaiseRefusal::Droid, skillRaiseRefusal(droidsClosed, SkillType::TreatInjury, kDroid, false));
    EXPECT_EQ(SkillRaiseRefusal::None, skillRaiseRefusal(droidsClosed, SkillType::TreatInjury, kCompanion, false));
    EXPECT_EQ(SkillRaiseRefusal::None, skillRaiseRefusal(skillOpenTo(true, true), SkillType::TreatInjury, kDroid, false));
}

TEST(SkillRaiseRefusal, g0t0_may_raise_stealth_in_tsl_only) {
    const Skill droidsClosed = skillOpenTo(true, false);
    EXPECT_EQ(SkillRaiseRefusal::None, skillRaiseRefusal(droidsClosed, SkillType::Stealth, kG0T0, true));
    EXPECT_EQ(SkillRaiseRefusal::Droid, skillRaiseRefusal(droidsClosed, SkillType::Stealth, kG0T0, false));
    EXPECT_EQ(SkillRaiseRefusal::Droid, skillRaiseRefusal(droidsClosed, SkillType::Awareness, kG0T0, true));
    EXPECT_EQ(SkillRaiseRefusal::Droid, skillRaiseRefusal(droidsClosed, SkillType::Stealth, kDroid, true));
}

TEST(SkillRaiseRefusal, a_skill_may_be_raised_when_nothing_refuses_it) {
    const Skill droidsClosed = skillOpenTo(true, false);
    EXPECT_TRUE(canRaiseSkill(droidsClosed, SkillType::Repair, kCompanion, false));
    EXPECT_FALSE(canRaiseSkill(droidsClosed, SkillType::Repair, kDroid, false));
    EXPECT_FALSE(canRaiseSkill(skillOpenTo(false, true), SkillType::Repair, kCompanion, false));
}
