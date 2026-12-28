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

#include "reone/game/equipmentoperation.h"
#include "../fixtures/engine.h"
#include "reone/game/action.h"
#include "reone/game/d20/class.h"
#include "reone/game/d20/classes.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"
#include <gmock/gmock.h>
#include <gtest/gtest.h>

using namespace reone;
using namespace reone::game;
using namespace reone::resource;
using namespace testing;

namespace {
std::shared_ptr<TwoDA> makeLightsaberBaseItemsTable() {
    TwoDA::Builder builder;
    builder.columns({"maxattackrange", "crithitmult", "critthreat", "damageflags", "dietoroll",
                     "equipableslots", "itemclass", "numdice", "weapontype", "weaponwield",
                     "ammunitiontype", "bodyvar", "rangedweapon", "weaponsize"});
    for (int i = 0; i <= 13; ++i) {
        if (i == 1) {
            builder.row({"1.5", "2", "2", "2", "4", "48", "w_stunbaton", "1", "1", "1", "-1", "", "", "2"});
        } else if (i == 3) {
            builder.row({"1.5", "2", "2", "2", "6", "48", "w_vbroswrd", "1", "1", "2", "-1", "", "", "2"});
        } else if (i == 6) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_dblsbr", "1", "1", "3", "-1", "", "", "2"});
        } else if (i == 8) {
            builder.row({"1.5", "2", "2", "2", "8", "48", "w_lghtsbr", "1", "1", "2", "-1", "", "", "2"});
        } else if (i == 12) {
            builder.row({"23", "2", "2", "2", "6", "48", "w_blstrpstl", "1", "4", "4", "-1", "", "1", "2"});
        } else if (i == 13) {
            builder.row({"23", "2", "2", "2", "8", "48", "w_hvyblstr", "1", "4", "4", "-1", "", "1", "2"});
        } else {
            builder.row({"", "", "", "", "", "", "", "", "", "", "", "", "", ""});
        }
    }
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<Item> makeItem(Game &game, std::string tag, int baseItem, int stackSize) {
    auto gff = Gff::Builder()
                   .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                   .field(Gff::Field::newInt("BaseItem", baseItem))
                   .field(Gff::Field::newWord("StackSize", stackSize))
                   .build();
    auto item = game.newItem();
    item->deserialize(*gff, SerializedIdentityContext::templateResource());
    item->setDropable(true);
    return item;
}

class EquipmentEngine : public TestEngine {
public:
    EquipmentEngine() { init(); }
};

class EquipmentOperation : public Test {
protected:
    EquipmentEngine engine;
    StubConsole console;
    Game game {GameID::KotOR, "", engine.options(), engine.services(), console};
    void SetUp() override {
        EXPECT_CALL(engine.resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(makeLightsaberBaseItemsTable()));
    }
};
// A creature chooses among the weapons it carries: by their base items, from
// the strongest, a lightsaber (8, 1d8), a vibrosword (3, 1d6) and a stun baton
// (1, 1d4), and a heavy blaster (13, 1d8) and a blaster pistol (12, 1d6).
class BestWeapon : public EquipmentOperation {
protected:
    std::shared_ptr<Creature> fighter;

    void SetUp() override {
        EquipmentOperation::SetUp();
        fighter = game.newCreature();
        // Not a player character: no minimum equip level applies.
        fighter->setPC(false);
        fighter->attributes().setAbilityScore(Ability::Strength, 10);
        // Each weapon is small, and so fits either hand.
        TestGameModule::setSizeCategory(*fighter, CreatureSize::Medium);
    }

    std::shared_ptr<Item> hold(int slot, std::string tag, int baseItem) {
        auto item = makeItem(game, std::move(tag), baseItem, 1);
        EXPECT_TRUE(fighter->equip(slot, item));
        return item;
    }

    std::shared_ptr<Item> carry(std::string tag, int baseItem, int cost = 0, std::vector<std::shared_ptr<Gff>> properties = {}) {
        auto item = game.newItem();
        item->deserialize(*Gff::Builder()
                               .field(Gff::Field::newCExoString("Tag", std::move(tag)))
                               .field(Gff::Field::newInt("BaseItem", baseItem))
                               .field(Gff::Field::newDword("AddCost", cost))
                               .field(Gff::Field::newList("PropertiesList", std::move(properties)))
                               .build(),
                          SerializedIdentityContext::templateResource());
        fighter->addItem(item);
        return item;
    }

    // What the hands hold, the main hand first.
    std::vector<std::shared_ptr<Item>> hands() const {
        return {fighter->getEquippedItem(InventorySlots::rightWeapon),
                fighter->getEquippedItem(InventorySlots::leftWeapon)};
    }

    // Whether the creature is about to equip the item in the hand.
    bool isAboutToWield(const Item &item, int hand = InventorySlots::rightWeapon) const {
        const auto action = fighter->getCurrentAction();
        const auto command = action ? action->saveFacingState() : std::nullopt;
        return command && command->type() == SavedActionType::EquipItem &&
               command->objectParameter(0).id == item.id() &&
               equipmentSlotFromMask(static_cast<uint32_t>(command->integerParameter(1))) == hand;
    }
};

class HealingItem : public EquipmentOperation {
protected:
    // The items' base item rows.
    static constexpr int kMedpac = 0;
    static constexpr int kRepairKit = 1;
    static constexpr int kSquadKit = 2;
    static constexpr int kStim = 3;

    void SetUp() override {
        constexpr auto human = Item::DroidOrHuman::HumanOnly;
        constexpr auto droid = Item::DroidOrHuman::DroidOnly;
        TwoDA::Builder table;
        table.columns({"itemclass", "itemtype", "droidorhuman"});
        for (const auto &[itemType, race] : {std::make_pair(Item::kMedicalItemType, human),
                                             std::make_pair(Item::kDroidRepairItemType, droid),
                                             std::make_pair(Item::kSquadRecoveryItemType, human),
                                             std::make_pair(Item::kStimItemType, human)}) {
            table.row({"I_Medpac", std::to_string(itemType), std::to_string(static_cast<int>(race))});
        }
        ON_CALL(engine.resourceModule().twoDas(), get(std::string("baseitems")))
            .WillByDefault(Return(std::shared_ptr<TwoDA>(table.build())));
    }

    // A creature with 10 vitality points, of which it has some left.
    static std::shared_ptr<Creature> makePatient(Game &game, RacialType race, int vitality) {
        auto patient = game.newCreature();
        // Not a player character: no minimum equip level applies.
        patient->setPC(false);
        patient->setRacialType(race);
        patient->setMaxHitPoints(10);
        patient->setCurrentHitPoints(vitality);
        return patient;
    }

    // The kit that removes poison.
    std::shared_ptr<Item> makeAntidote() {
        constexpr int kRemovePoison = 67;
        auto cure = Gff::Builder()
                        .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::ActivateItem)))
                        .field(Gff::Field::newWord("Subtype", kRemovePoison))
                        .build();
        auto antidote = game.newItem();
        antidote->deserialize(*Gff::Builder()
                                   .field(Gff::Field::newInt("BaseItem", kMedpac))
                                   .field(Gff::Field::newList("PropertiesList", {std::move(cure)}))
                                   .build(),
                              SerializedIdentityContext::templateResource());
        return antidote;
    }
};

} // namespace

TEST_F(EquipmentOperation, equips_replaces_and_returns_items_to_explicit_inventory) {
    auto owner = game.newCreature();
    auto subject = game.newCreature();
    // Not a player character: no minimum equip level applies.
    subject->setPC(false);
    auto first = makeItem(game, "first", 8, 1);
    auto second = makeItem(game, "second", 3, 1);
    owner->addItem(first);
    owner->addItem(second);
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, first, InventorySlots::rightWeapon));
    EXPECT_EQ(subject->id(), first->owner());
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, second, InventorySlots::rightWeapon));
    EXPECT_EQ(owner->id(), first->owner());
    EXPECT_EQ(subject->id(), second->owner());
    EXPECT_EQ(second, subject->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, nullptr, InventorySlots::rightWeapon));
    EXPECT_EQ(2u, owner->items().size());
    EXPECT_TRUE(subject->equipment().empty());
    EXPECT_TRUE(subject->items().empty());
    EXPECT_EQ(EquipmentOperationOutcome::Unchanged,
              applyEquipmentOperation(game, *subject, *owner, nullptr, InventorySlots::rightWeapon));
}

TEST_F(EquipmentOperation, preserves_stacked_candidates_and_clears_both_hands) {
    auto owner = game.newCreature();
    auto subject = game.newCreature();
    // Not a player character: no minimum equip level applies.
    subject->setPC(false);
    auto stack = makeItem(game, "saber", 8, 3);
    owner->addItem(stack);
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, stack, InventorySlots::leftWeapon));
    EXPECT_TRUE(subject->getEquippedItem(InventorySlots::rightWeapon));
    EXPECT_FALSE(subject->getEquippedItem(InventorySlots::leftWeapon));
    EXPECT_EQ(2, stack->stackSize());
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, stack, InventorySlots::leftWeapon));
    auto off = subject->getEquippedItem(InventorySlots::leftWeapon);
    ASSERT_TRUE(off);
    EXPECT_NE(stack, off);
    EXPECT_EQ(1, stack->stackSize());
    EXPECT_EQ(EquipmentOperationOutcome::Applied,
              applyEquipmentOperation(game, *subject, *owner, nullptr, InventorySlots::rightWeapon));
    EXPECT_TRUE(subject->equipment().empty());
    EXPECT_EQ(1u, owner->items().size());
    EXPECT_EQ(3, stack->stackSize());
    EXPECT_EQ(owner->id(), stack->owner());
    EXPECT_FALSE(off->isRuntimeLive()); // merge consumes the exact split incarnation
}

TEST_F(EquipmentOperation, clears_paired_hand_for_restricted_weapons_and_supports_alternate_slots) {
    for (auto slots : {std::pair {InventorySlots::rightWeapon, InventorySlots::leftWeapon},
                       std::pair {InventorySlots::rightWeapon2, InventorySlots::leftWeapon2}}) {
        Game alternate(GameID::TSL, "", engine.options(), engine.services(), console);
        Game &operationGame = slots.first == InventorySlots::rightWeapon2 ? alternate : game;
        auto subject = operationGame.newCreature();
        // Not a player character: no minimum equip level applies.
        subject->setPC(false);
        auto owner = operationGame.newCreature();
        auto main = makeItem(operationGame, "main", 8, 1);
        auto off = makeItem(operationGame, "off", 3, 1);
        auto doubleBlade = makeItem(operationGame, "restricted", 6, 1);
        ASSERT_TRUE(subject->equip(slots.first, main));
        ASSERT_TRUE(subject->equip(slots.second, off));
        owner->addItem(doubleBlade);
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, doubleBlade, slots.first));
        EXPECT_FALSE(subject->getEquippedItem(slots.second));
        EXPECT_EQ(doubleBlade, subject->getEquippedItem(slots.first));
        EXPECT_EQ(2u, owner->items().size());
        EXPECT_EQ(owner->id(), main->owner());
        EXPECT_EQ(owner->id(), off->owner());
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, nullptr, slots.first));
        EXPECT_EQ(3u, owner->items().size());
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, main, slots.first));
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, off, slots.second));
        EXPECT_EQ(1u, owner->items().size());
        EXPECT_EQ(owner->id(), doubleBlade->owner());
    }
}

TEST_F(EquipmentOperation, stun_baton_keeps_the_other_hand_in_either_hand) {
    for (auto slots : {std::pair {InventorySlots::rightWeapon, InventorySlots::leftWeapon},
                       std::pair {InventorySlots::rightWeapon2, InventorySlots::leftWeapon2}}) {
        Game alternate(GameID::TSL, "", engine.options(), engine.services(), console);
        Game &operationGame = slots.first == InventorySlots::rightWeapon2 ? alternate : game;
        auto subject = operationGame.newCreature();
        // Not a player character: no minimum equip level applies.
        subject->setPC(false);
        auto owner = operationGame.newCreature();
        auto main = makeItem(operationGame, "main", 8, 1);
        auto off = makeItem(operationGame, "off", 3, 1);
        auto baton = makeItem(operationGame, "baton", 1, 1);
        ASSERT_TRUE(subject->equip(slots.first, main));
        ASSERT_TRUE(subject->equip(slots.second, off));
        owner->addItem(baton);

        // In the main hand, beside an off-hand weapon.
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, baton, slots.first));
        EXPECT_EQ(baton, subject->getEquippedItem(slots.first));
        EXPECT_EQ(off, subject->getEquippedItem(slots.second));
        EXPECT_EQ(owner->id(), main->owner());

        // In the off hand, beside a main-hand weapon.
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, main, slots.first));
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, nullptr, slots.second));
        EXPECT_EQ(EquipmentOperationOutcome::Applied,
                  applyEquipmentOperation(operationGame, *subject, *owner, baton, slots.second));
        EXPECT_EQ(main, subject->getEquippedItem(slots.first));
        EXPECT_EQ(baton, subject->getEquippedItem(slots.second));
        EXPECT_EQ(1u, owner->items().size());
        EXPECT_EQ(owner->id(), off->owner());
    }
}

TEST_F(BestWeapon, keeps_the_pistols_in_both_hands_when_none_carried_deals_more) {
    auto right = hold(InventorySlots::rightWeapon, "right", 13);
    auto left = hold(InventorySlots::leftWeapon, "left", 13);
    carry("weaker", 12);
    carry("saber", 8);

    // They are ranged weapons, so no melee weapon is wanted instead.
    EXPECT_TRUE(equipMostDamagingRangedWeapon(game, *fighter, nullptr));

    EXPECT_FALSE(fighter->getCurrentAction());
    EXPECT_EQ((std::vector<std::shared_ptr<Item>> {right, left}), hands());
    EXPECT_EQ(2u, fighter->items().size());
}

TEST_F(BestWeapon, takes_the_carried_pistol_that_deals_the_most) {
    auto right = hold(InventorySlots::rightWeapon, "right", 12);
    auto left = hold(InventorySlots::leftWeapon, "left", 12);
    carry("equal", 12);
    auto stronger = carry("stronger", 13);

    EXPECT_TRUE(equipMostDamagingRangedWeapon(game, *fighter, nullptr));

    // The hands are cleared by the equip, not by the choice.
    EXPECT_TRUE(isAboutToWield(*stronger));
    EXPECT_EQ((std::vector<std::shared_ptr<Item>> {right, left}), hands());
}

TEST_F(BestWeapon, finds_no_ranged_weapon_among_melee_weapons) {
    auto vibrosword = hold(InventorySlots::rightWeapon, "vibrosword", 3);
    carry("saber", 8);

    EXPECT_FALSE(equipMostDamagingRangedWeapon(game, *fighter, nullptr));

    EXPECT_FALSE(fighter->getCurrentAction());
    EXPECT_EQ(vibrosword, fighter->getEquippedItem(InventorySlots::rightWeapon));
}

TEST_F(BestWeapon, takes_the_melee_weapon_that_deals_the_most_into_empty_hands) {
    carry("baton", 1);
    auto saber = carry("saber", 8);
    carry("vibrosword", 3);
    carry("blaster", 13);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, false);

    EXPECT_TRUE(isAboutToWield(*saber));
}

TEST_F(BestWeapon, keeps_the_pistol_when_no_melee_weapon_is_carried) {
    auto pistol = hold(InventorySlots::rightWeapon, "pistol", 12);
    carry("blaster", 13);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, false);

    EXPECT_FALSE(fighter->getCurrentAction());
    EXPECT_EQ(pistol, fighter->getEquippedItem(InventorySlots::rightWeapon));
}

TEST_F(BestWeapon, finds_a_main_hand_weapon_with_one_in_each_hand) {
    auto right = hold(InventorySlots::rightWeapon, "right", 1);
    auto left = hold(InventorySlots::leftWeapon, "left", 1);
    carry("vibrosword", 3);
    auto saber = carry("saber", 8);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, false);

    EXPECT_TRUE(isAboutToWield(*saber));
    EXPECT_EQ((std::vector<std::shared_ptr<Item>> {right, left}), hands());
}

TEST_F(BestWeapon, counts_the_damage_bonuses_of_a_weapon) {
    // The kinds of damage a bonus can be of.
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("iprp_damagetype")))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"label"}).row({"Bludgeoning"}).row({"Piercing"}).row({"Slashing"}).build())));
    engine.initCombatTables();
    auto bonus = Gff::Builder()
                     .field(Gff::Field::newWord("PropertyName", static_cast<int>(ItemProperty::DamageBonus)))
                     .field(Gff::Field::newWord("Subtype", 2))
                     .field(Gff::Field::newWord("CostValue", 5))
                     .build();
    // Up to 4 and its bonus of 5, against up to 8.
    auto baton = carry("baton", 1, 0, {std::move(bonus)});
    carry("saber", 8);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, false);

    EXPECT_TRUE(isAboutToWield(*baton));
}

TEST_F(BestWeapon, takes_an_off_hand_weapon_beside_a_melee_weapon) {
    auto right = hold(InventorySlots::rightWeapon, "right", 8);
    carry("baton", 1);
    auto vibrosword = carry("vibrosword", 3);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, true);

    EXPECT_TRUE(isAboutToWield(*vibrosword, InventorySlots::leftWeapon));
    EXPECT_EQ(right, fighter->getEquippedItem(InventorySlots::rightWeapon));
}

TEST_F(BestWeapon, takes_no_off_hand_weapon_beside_a_pistol) {
    auto pistol = hold(InventorySlots::rightWeapon, "pistol", 12);
    carry("vibrosword", 3);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, true);

    EXPECT_FALSE(fighter->getCurrentAction());
    EXPECT_EQ(pistol, fighter->getEquippedItem(InventorySlots::rightWeapon));
}

TEST_F(BestWeapon, leaves_what_a_player_character_has_no_level_for) {
    // The first level reaches what costs up to 100, the second up to 1000.
    ON_CALL(engine.resourceModule().twoDas(), get(std::string("itemvalue")))
        .WillByDefault(Return(std::shared_ptr<TwoDA>(TwoDA::Builder().columns({"maxsingleitemvalue"}).row({"100"}).row({"1000"}).build())));
    engine.initCombatTables();
    Classes classes(engine.resourceModule().strings(), engine.resourceModule().twoDas());
    CreatureClass soldier(ClassType::Soldier, classes, engine.resourceModule().strings(), engine.resourceModule().twoDas());
    fighter->setPC(true);
    fighter->attributes().addClassLevels(&soldier, 1);
    auto vibrosword = carry("vibrosword", 3, 50);
    carry("saber", 8, 500);

    equipMostDamagingMeleeWeapon(game, *fighter, nullptr, false);

    EXPECT_TRUE(isAboutToWield(*vibrosword));
}

TEST_F(HealingItem, treats_the_wounded_of_its_own_race) {
    auto medpac = makeItem(game, "medpac", kMedpac, 1);
    auto repairKit = makeItem(game, "repair", kRepairKit, 1);
    auto human = makePatient(game, RacialType::Human, 10);
    auto droid = makePatient(game, RacialType::Droid, 10);

    EXPECT_FALSE(canTreatMember(*human, *medpac));
    EXPECT_FALSE(canTreatMember(*droid, *repairKit));

    human->setCurrentHitPoints(4);
    droid->setCurrentHitPoints(4);
    EXPECT_TRUE(canTreatMember(*human, *medpac));
    EXPECT_FALSE(canTreatMember(*human, *repairKit));
    EXPECT_TRUE(canTreatMember(*droid, *repairKit));
    EXPECT_FALSE(canTreatMember(*droid, *medpac));

    // Temporary vitality doesn't make up for a wound.
    human->addTemporaryHitPoints(6);
    EXPECT_TRUE(canTreatMember(*human, *medpac));
}

TEST_F(HealingItem, leaves_the_dead_and_the_down_to_a_squad_kit) {
    auto medpac = makeItem(game, "medpac", kMedpac, 1);
    auto stim = makeItem(game, "stim", kStim, 1);
    auto squadKit = makeItem(game, "squad", kSquadKit, 1);
    auto leader = makePatient(game, RacialType::Human, 10);
    game.party().addMember(kNpcPlayer, leader);

    // A stim is of use to anyone standing.
    EXPECT_TRUE(canTreatMember(*leader, *stim));

    leader->setCurrentHitPoints(0);
    ASSERT_TRUE(leader->isTemporarilyDead());
    EXPECT_FALSE(canTreatMember(*leader, *medpac));
    EXPECT_FALSE(canTreatMember(*leader, *stim));
    EXPECT_TRUE(canTreatMember(*leader, *squadKit));

    auto dead = makePatient(game, RacialType::Human, 0);
    ASSERT_TRUE(dead->isDead());
    EXPECT_FALSE(canTreatMember(*dead, *medpac));
    EXPECT_FALSE(canTreatMember(*dead, *stim));
}

TEST_F(HealingItem, is_an_antidote_for_the_poisoned_alone) {
    auto antidote = makeAntidote();
    ASSERT_TRUE(isAntidote(*antidote));
    ASSERT_FALSE(isAntidote(*makeItem(game, "medpac", kMedpac, 1)));

    // It heals no wounds.
    auto wounded = makePatient(game, RacialType::Human, 4);
    EXPECT_FALSE(canTreatMember(*wounded, *antidote));

    auto poisoned = makePatient(game, RacialType::Human, 10);
    poisoned->setActivePoisonEffectId(1);
    EXPECT_TRUE(canTreatMember(*poisoned, *antidote));
}

TEST_F(HealingItem, treats_the_whole_party_when_a_squad_kit) {
    for (GameID gameId : {GameID::KotOR, GameID::TSL}) {
        SCOPED_TRACE(gameId == GameID::TSL ? "TSL" : "KotOR");
        Game partyGame(gameId, "", engine.options(), engine.services(), console);
        auto squadKit = makeItem(partyGame, "squad", kSquadKit, 1);
        auto droid = makePatient(partyGame, RacialType::Droid, 10);
        auto human = makePatient(partyGame, RacialType::Human, 10);
        partyGame.party().addMember(kNpcPlayer, droid);
        ASSERT_TRUE(partyGame.party().addAvailableMember(0, human));
        ASSERT_TRUE(partyGame.party().addMember(0, human));

        EXPECT_FALSE(canTreatMember(*droid, *squadKit));
        EXPECT_FALSE(canTreatMember(*human, *squadKit));

        droid->setCurrentHitPoints(4);
        EXPECT_TRUE(canTreatMember(*human, *squadKit));

        // The kit is for humans, but TSL lets a droid use it for the party.
        EXPECT_EQ(gameId == GameID::TSL, canUseItem(*droid, *squadKit, false));
        EXPECT_EQ(gameId == GameID::TSL, canTreatMember(*droid, *squadKit));
    }
}

TEST_F(EquipmentOperation, rejects_invalid_foreign_and_retired_requests_without_mutation) {
    auto subject = game.newCreature();
    // Not a player character: no minimum equip level applies.
    subject->setPC(false);
    auto owner = game.newCreature();
    auto foreign = game.newCreature();
    auto main = makeItem(game, "main", 8, 1);
    auto incompatible = makeItem(game, "blaster", 12, 2);
    auto off = makeItem(game, "off", 3, 1);
    ASSERT_TRUE(subject->equip(InventorySlots::rightWeapon, main));
    ASSERT_TRUE(subject->equip(InventorySlots::leftWeapon, off));
    ASSERT_TRUE(subject->takeEquippedItem(main));
    owner->addItem(incompatible);
    EXPECT_EQ(EquipmentOperationOutcome::Rejected,
              applyEquipmentOperation(game, *subject, *owner, incompatible, InventorySlots::leftWeapon));
    ASSERT_TRUE(subject->takeEquippedItem(off));
    ASSERT_TRUE(subject->equip(InventorySlots::rightWeapon, main));
    EXPECT_EQ(EquipmentOperationOutcome::Rejected,
              applyEquipmentOperation(game, *subject, *foreign, incompatible, InventorySlots::rightWeapon));
    EXPECT_EQ(EquipmentOperationOutcome::Rejected,
              applyEquipmentOperation(game, *subject, *owner, nullptr, -1));
    EXPECT_EQ(2, incompatible->stackSize());
    EXPECT_EQ(owner->id(), incompatible->owner());
    EXPECT_EQ(main, subject->getEquippedItem(InventorySlots::rightWeapon));
    game.destroyRuntimeObjectGraph(incompatible);
    EXPECT_EQ(EquipmentOperationOutcome::Rejected,
              applyEquipmentOperation(game, *subject, *owner, incompatible, InventorySlots::rightWeapon));
    game.destroyRuntimeObjectGraph(subject);
    EXPECT_EQ(EquipmentOperationOutcome::Rejected,
              applyEquipmentOperation(game, *subject, *owner, nullptr, InventorySlots::rightWeapon));
}
