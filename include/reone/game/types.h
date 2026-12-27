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

#include <array>

#include "reone/audio/clip.h"

namespace reone {

namespace game {

constexpr int kNpcPlayer = -1;
constexpr int kEngineTypeInvalid = -1;
constexpr float kDefaultFollowDistance = 5.0f;
constexpr char kObjectTagPlayer[] = "player";
/** The tag and blueprint of the clothing a creature without a body item is dressed in. */
constexpr char kDefaultClothingTag[] = "g_a_clothes01";
/** The good/evil value of pure evil, the dark side's end. */
constexpr int kMinGoodEvil = 0;
/** The good/evil value of pure good, the light side's end. */
constexpr int kMaxGoodEvil = 100;
/** The good/evil value halfway between the two, neither side's. */
constexpr int kNeutralGoodEvil = 50;
/** The highest good/evil value on the dark side. */
constexpr int kDarkSideMaxGoodEvil = 40;
/** The lowest good/evil value on the light side. */
constexpr int kLightSideMinGoodEvil = 60;
/**
 * The tops of the dark side's good/evil bands, from the most evil up: a
 * portrait or head has a variant for each, and the TSL body's evil texture
 * shows through all of them, KotOR's below the top one.
 */
constexpr int kVeryVeryVeryEvilMaxGoodEvil = 10;
constexpr int kVeryVeryEvilMaxGoodEvil = 20;
constexpr int kVeryEvilMaxGoodEvil = 30;
constexpr int kEvilMaxGoodEvil = kDarkSideMaxGoodEvil;
/**
 * The bottoms of the light side's good/evil bands, from the least good up: a
 * TSL head has a variant for each.
 */
constexpr int kGoodMinGoodEvil = 70;
constexpr int kVeryGoodMinGoodEvil = 90;

/** The name of the Security skill, which also names its use on a lock in the log and the target menu. */
constexpr int kSecurityStrRef = 329;
/** The name of recovering a mine, in the log and the target menu. */
constexpr int kRecoverActionStrRef = 1531;
/** The question asked before the game ends or quits. */
constexpr int kExitGameQuestionStrRef = 42348;

constexpr char kSceneMain[] = "main";
constexpr char kSceneMainMenu[] = "mainmenu";
constexpr char kSceneCharGen[] = "chargen";
constexpr char kSceneClassSelect[] = "classselect";
constexpr char kScenePortraitSelect[] = "portraitselect";
constexpr char kSceneCharacter[] = "character";
constexpr char kSceneUpgrade[] = "upgrade";
constexpr char kSceneUpgradeLightsaber[] = "upgradelightsaber";
constexpr char kScenePartySelect[] = "partyselect";

constexpr glm::vec3 kGUIColorBase = glm::vec3(0.0f, 0.639216f, 0.952941f);
/**
 * The GUI's hilight: the yellow KotOR's in-game screens light the active
 * entry in, and both titles show a save made with cheats in.
 */
constexpr glm::vec3 kGUIColorHilight = glm::vec3(0.98f, 1.0f, 0.0f);

constexpr glm::vec3 kTSLGUIColorBase = glm::vec3(0.192157f, 0.768627f, 0.647059f);
constexpr glm::vec3 kTSLGUIColorHilight = glm::vec3(0.768627f, 0.768627f, 0.686275f);

/**
 * KotOR's in-game screens show plain values in blue, as they do the text of a
 * control that leads to travel or a party change while it is open.
 */
constexpr glm::vec3 kK1ColorBlue = glm::vec3(0.0f, 0.66f, 0.98f);
/**
 * KotOR's in-game screens show disabled text in dark blue, the colour a
 * disabled label's or button's text takes too, a workbench button's with
 * nothing to act on, and a travel or party change control's while it is
 * refused.
 */
constexpr glm::vec3 kK1ColorDisabledText = glm::vec3(0.0f, 0.33f, 0.49f);
/**
 * The grey both titles give a disabled icon or button's highlight and border,
 * as KotOR's workbench button's frame with nothing to act on and a travel or
 * party change control's border while it is refused.
 */
constexpr glm::vec3 kColorDisabledIcon = glm::vec3(0.35f, 0.35f, 0.35f);
/**
 * The white both titles' screens give a highlight or border that stands out,
 * as KotOR's workbench button's frame with something to act on and a travel
 * or party change control's border while it is open.
 */
constexpr glm::vec3 kColorWhite = glm::vec3(1.0f, 1.0f, 1.0f);
/**
 * The green KotOR's in-game screens show raised values and lowered costs in,
 * and both titles healing.
 */
constexpr glm::vec3 kColorGreen = glm::vec3(0.28f, 0.92f, 0.11f);
/** The red both titles show lowered values, damage, highlighted messages, a hostile target's flash and the pazaak opponent's moves in. */
constexpr glm::vec3 kColorRed = glm::vec3(0.74f, 0.11f, 0.0f);
/**
 * The purple both games show experience in, and KotOR what the player has not
 * looked at yet, the frame of a new item or quest, and the HUD's line for a
 * walk that cannot get round.
 */
constexpr glm::vec3 kColorPurple = glm::vec3(0.95f, 0.0f, 0.85f);
/** The orange both games show a level gained and the maps' companions in, and KotOR the HUD's line for a debilitated leader. */
constexpr glm::vec3 kColorOrange = glm::vec3(0.98f, 0.45f, 0.0f);

/** KotOR's standard blue: a key mapping row's frame and an unchosen filter's text. */
constexpr glm::vec3 kK1ColorStandardBlue = glm::vec3(0.0f, 0.64f, 0.96f);

/** The colour of plain values on TSL's in-game screens. */
constexpr glm::vec3 kTSLColorNewText = glm::vec3(0.1f, 0.7f, 0.55f);
/** The colour of raised values, and lowered costs, on TSL's in-game screens. */
constexpr glm::vec3 kTSLColorNewBonus = glm::vec3(0.95f, 0.66f, 0.3f);
/** The colour of the active entry's text on TSL's in-game screens. */
constexpr glm::vec3 kTSLColorNewHighlight = glm::vec3(0.7f, 0.7f, 0.6f);
/** The text colour of the entries on TSL's crafting screens: KotOR's blue. */
constexpr glm::vec3 kTSLColorUpgradeText = kK1ColorBlue;
/** The border colour of the entries on TSL's crafting screens. */
constexpr glm::vec3 kTSLColorUpgradeBorder = glm::vec3(0.0f, 0.33f, 0.5f);
/**
 * The colour of disabled text on TSL's in-game screens, as a crafting entry's
 * that can't be chosen and a travel banner's while travel is refused.
 */
constexpr glm::vec3 kTSLColorDisabledText = glm::vec3(0.4f, 0.4f, 0.3f);
/** TSL's interface green: frames, and the colour a message box takes when it closes. */
constexpr glm::vec3 kTSLColorNewGreen = glm::vec3(0.05f, 0.35f, 0.27f);
/** The text of the filters on TSL's store but the chosen one. */
constexpr glm::vec3 kTSLColorLightGold = glm::vec3(0.64f, 0.53f, 0.18f);
/** The frame of TSL's store message boxes. */
constexpr glm::vec3 kTSLColorDarkGold = glm::vec3(0.31f, 0.25f, 0.09f);
/** The colour TSL gives the text of a disabled label or button. */
constexpr glm::vec3 kTSLColorDisabledControlText = glm::vec3(0.13f, 0.9f, 0.7f);
/** The colour of a value raised (change > 0), lowered (< 0) or plain (0) on an in-game screen. */
inline glm::vec3 bonusPenaltyColor(bool tsl, int change) {
    if (change > 0) {
        return tsl ? kTSLColorNewBonus : kColorGreen;
    }
    if (change < 0) {
        return kColorRed;
    }
    return tsl ? kTSLColorNewText : kK1ColorBlue;
}

/** Whether an item joins a matching stack where it lands, or keeps a stack of its own. */
enum class ItemStacking {
    Join,
    Own
};

/** The part of the HUD's target menu under the pointer. */
enum class TargetMenuPart {
    None,
    /** The target's name or health bar, which stand for the target itself. */
    Target,
    /** The action columns, and the gaps between and above them. */
    Actions
};

enum class BackgroundType {
    None,
    Menu,
    Computer,
    Store,
    /** The upgrade bench's panels: the menu backdrop, which TSL looks for too. */
    Upgrade,
    GalaxyMap,
    Pazaak,
    Load
};

enum class WeaponType {
    None = 0,
    Melee = 1,
    Ranged = 4
};

enum class WeaponWield {
    None = 0,
    StunBaton = 1,
    SingleSword = 2,
    DoubleBladedSword = 3,
    BlasterPistol = 4,
    BlasterRifle = 5,
    HeavyWeapon = 6,
    /** A weapon its user may wield whatever its size. */
    AnySize = 8
};

enum class CreatureWieldType {
    None = 0,
    StunBaton = 1,
    SingleSword = 2,
    DoubleBladedSword = 3,
    DualSwords = 4,
    BlasterPistol = 5,
    DualPistols = 6,
    BlasterRifle = 7,
    HandToHand = 8,
    HeavyWeapon = 9,
    HandToHandComplex = 10,
};

/** The weapon or hand a physical attack is made with. */
enum class PhysicalAttackKind {
    /** Also creature weapons with an empty left creature slot, which attack with no weapon. */
    None = 0,
    MainHand = 1,
    Offhand = 2,
    CreatureWeapon = 3,
    Unarmed = 7,
};

enum class DamageType {
    Bludgeoning = 1,
    Piercing = 2,
    Slashing = 4,
    Physical = 7,
    Universal = 8,
    Acid = 16,
    Cold = 32,
    LightSide = 64,
    Electrical = 128,
    Fire = 256,
    DarkSide = 512,
    Sonic = 1024,
    Ion = 2048,
    Blaster = 4096,
    Poison = 8192
};

/** How the dice of a damage amount are taken: rolled, or every die at its highest or lowest face. */
enum class DamageDiceRoll {
    Rolled,
    Highest,
    Lowest
};

enum class AttackResultType {
    Invalid = 0,
    HitSuccessful = 1,
    CriticalHit = 2,
    AutomaticHit = 3,
    Miss = 4,
    AttackResisted = 5,
    AttackFailed = 6,
    Parried = 8,
    Deflected = 9,
    ShieldHit = 10
};

/** The reaction of an attack's target, by its animation id. */
enum class AttackReaction {
    Dodge = 10011,
    Parry = 10012,
    Damage = 10014,
};

enum class DurationType {
    Instant = 0,
    Temporary = 1,
    Permanent = 2,
    Equipped = 3,
    Innate = 4,
    Invalid = 0xff
};

enum class CameraType {
    FirstPerson,
    ThirdPerson,
    Static,
    Animated,
    Dialog
};

/**
 * Who has the player's keys: play's events take only the keys pressed in the
 * classes whose keymap columns take them, and only play steers the leader. A
 * script names a class by its number.
 */
enum class InputClass {
    Play = 0,
    Minigame = 1,
    Menu = 2,
    Dialog = 3,
    FreeLook = 4,
    Movie = 5
};

enum class EffectType {
    Invalid = 0,
    DamageResistance = 1,
    Regenerate = 3,
    DamageReduction = 7,
    TemporaryHitpoints = 9,
    Entangle = 11,
    Invulnerable = 12,
    Deaf = 13,
    Resurrection = 14,
    Immunity = 15,
    EnemyAttackBonus = 17,
    ArcaneSpellFailure = 18,
    AreaOfEffect = 20,
    Beam = 21,
    Charmed = 23,
    Confused = 24,
    Frightened = 25,
    Dominated = 26,
    Paralyze = 27,
    Dazed = 28,
    Stunned = 29,
    Sleep = 30,
    Poison = 31,
    Disease = 32,
    Curse = 33,
    Silence = 34,
    Turned = 35,
    Haste = 36,
    Slow = 37,
    AbilityIncrease = 38,
    AbilityDecrease = 39,
    AttackIncrease = 40,
    AttackDecrease = 41,
    DamageIncrease = 42,
    DamageDecrease = 43,
    DamageImmunityIncrease = 44,
    DamageImmunityDecrease = 45,
    ACIncrease = 46,
    ACDecrease = 47,
    MovementSpeedIncrease = 48,
    MovementSpeedDecrease = 49,
    SavingThrowIncrease = 50,
    SavingThrowDecrease = 51,
    ForceResistanceIncrease = 52,
    ForceResistanceDecrease = 53,
    SkillIncrease = 54,
    SkillDecrease = 55,
    Invisibility = 56,
    ImprovedInvisibility = 57,
    Darkness = 58,
    DispelMagicAll = 59,
    ElementalShield = 60,
    NegativeLevel = 61,
    Disguise = 62,
    TrueSeeing = 64,
    SeeInvisible = 65,
    TimeStop = 66,
    Blindness = 67,
    SpellLevelAbsorption = 68,
    DispelMagicBest = 69,
    Ultravision = 70,
    MissChance = 71,
    Concealment = 72,
    SpellImmunity = 73,
    AssuredHit = 74,
    Visual = 75,
    LightsaberThrow = 76,
    ForceJump = 77,
    AssuredDeflection = 78,
    DroidConfused = 79,
    MindTrick = 80,
    DroidScramble = 81,

    BonusFeat = 0x123,

    Damage = 0x100,
    Heal = 0x101,
    Death = 0x102,
    Knockdown = 0x103,
    TemporaryForcePoints = 0x104,
    Choke = 0x105,
    LinkEffects = 0x106,
    BodyFuel = 0x107,
    ForcePushTargeted = 0x108,
    DamageForcePoints = 0x109,
    HealForcePoints = 0x10a,
    HitPointChangeWhenDying = 0x10b,
    DroidStun = 0x10c,
    ForcePushed = 0x10d,
    ForceResisted = 0x10e,
    ForceFizzle = 0x10f,
    ForceShield = 0x110,
    BlasterDeflectionIncrease = 0x111,
    BlasterDeflectionDecrease = 0x112,
    Horrified = 0x113,
    ModifyAttacks = 0x114,
    DamageShield = 0x115,
    ForceDrain = 0x116,
    PsychicStatic = 0x117,
    WhirlWind = 0x118,
    CutSceneHorrified = 0x119,
    CutSceneParalyze = 0x11a,
    CutSceneStunned = 0x11b,
    ForceBody = 0x11c,
    Fury = 0x11d,
    FPRegenModifier = 0x11e,
    VPRegenModifier = 0x11f,
    Crush = 0x120,
    ForceSight = 0x121,
    FactionModifier = 0x122,

    // TSL

    PureGoodPowers = 0x124,
    PureEvilPowers = 0x125,
    DestroyShields = 0x126,
    Assassinate = 0x127

    // END TSL
};

enum class ObjectType {
    Creature = 1,
    Item = 2,
    Trigger = 4,
    Door = 8,
    AreaOfEffect = 16,
    Waypoint = 32,
    Placeable = 64,
    Store = 128,
    Encounter = 256,
    Sound = 512,

    Module = 0x1000,
    Area = 0x1001,
    Room = 0x1002,
    Camera = 0x1003,
    /** A minigame's player, enemy or obstacle, as its scripts see it. */
    MinigameObject = 0x1004,

    All = 0x7fff,
    Invalid = 0x7fff
};

enum class AnimationType {
    // Looping

    LoopingPause = 0,
    LoopingPause2 = 1,
    LoopingListen = 2,
    LoopingMeditate = 3,
    LoopingWorship = 4,
    LoopingTalkNormal = 5,
    LoopingTalkPleading = 6,
    LoopingTalkForceful = 7,
    LoopingTalkLaughing = 8,
    LoopingTalkSad = 9,
    LoopingGetLow = 10,
    LoopingGetMid = 11,
    LoopingPauseTired = 12,
    LoopingPauseDrunk = 13,
    LoopingFlirt = 14,
    LoopingUseComputer = 15,
    LoopingDance = 16,
    LoopingDance1 = 17,
    LoopingHorror = 18,
    LoopingReady = 19,
    LoopingDeactivate = 20,
    LoopingSpasm = 21,
    LoopingSleep = 22,
    LoopingProne = 23,
    LoopingPause3 = 24,
    LoopingWeld = 25,
    LoopingDead = 26,
    LoopingTalkInjured = 27,
    LoopingListenInjured = 28,
    LoopingTreatInjured = 29,
    LoopingDeadProne = 30,
    LoopingKneelTalkAngry = 31,
    LoopingKneelTalkSad = 32,
    LoopingCheckBody = 33,
    LoopingUnlockDoor = 34,
    LoopingSitAndMeditate = 35,
    LoopingSitChair = 36,
    LoopingSitChairDrink = 37,
    LoopingSitChairPazak = 38,
    LoopingSitChairComp1 = 39,
    LoopingSitChairComp2 = 40,
    LoopingRage = 41,
    LoopingClosed = 43,
    LoopingStealth = 44,
    LoopingChokeWorking = 45,
    LoopingMeditateStand = 46,
    LoopingChoke = 116,

    // END Looping

    // Fire and forget

    FireForgetHeadTurnLeft = 100,
    FireForgetHeadTurnRight = 101,
    FireForgetPauseScratchHead = 102,
    FireForgetPauseBored = 103,
    FireForgetSalute = 104,
    FireForgetBow = 105,
    FireForgetGreeting = 106,
    FireForgetTaunt = 107,
    FireForgetVictory1 = 108,
    FireForgetVictory2 = 109,
    FireForgetVictory3 = 110,
    FireForgetInject = 112,
    FireForgetUseComputer = 113,
    FireForgetPersuade = 114,
    FireForgetActivate = 115,
    FireForgetThrowHigh = 117,
    FireForgetThrowLow = 118,
    FireForgetCustom01 = 119,
    FireForgetTreatInjured = 120,
    FireForgetForceCast = 121,
    FireForgetOpen = 122,
    FireForgetDiveRoll = 123,
    FireForgetScream = 124,

    // END Fire and forget

    // Placeable

    PlaceableActivate = 200,
    PlaceableDeactivate = 201,
    PlaceableOpen = 202,
    PlaceableClose = 203,
    PlaceableAnimloop01 = 204,
    PlaceableAnimloop02 = 205,
    PlaceableAnimloop03 = 206,
    PlaceableAnimloop04 = 207,
    PlaceableAnimloop05 = 208,
    PlaceableAnimloop06 = 209,
    PlaceableAnimloop07 = 210,
    PlaceableAnimloop08 = 211,
    PlaceableAnimloop09 = 212,
    PlaceableAnimloop10 = 213,

    // END Placeable

    Invalid = 32767
};

enum class CombatAnimation {
    None,
    Draw,
    Ready,
    Attack,
    Damage,
    Dodge,

    MeleeAttack,
    MeleeDamage,
    MeleeDodge,

    CinematicMeleeAttack,
    CinematicMeleeDamage,
    CinematicMeleeParry,

    BlasterAttack
};

enum class Gender {
    Male = 0,
    Female = 1,
    Both = 2,
    Other = 3,
    None = 4
};

enum class ClassType {
    Soldier = 0,
    Scout = 1,
    Scoundrel = 2,
    JediGuardian = 3,
    JediConsular = 4,
    JediSentinel = 5,
    CombatDroid = 6,
    ExpertDroid = 7,
    Minion = 8,
    TechSpecialist = 9,
    BountyHunter = 10,
    JediWeaponMaster = 11,
    JediMaster = 12,
    JediWatchman = 13,
    SithMarauder = 14,
    SithLord = 15,
    SithAssassin = 16,

    Invalid = 255
};

enum class Faction {
    Invalid = -1,
    Player = 0,
    Hostile1 = 1,
    Friendly1 = 2,
    Hostile2 = 3,
    Friendly2 = 4,
    Neutral = 5,
    Insane = 6,
    Tuskan = 7,
    GlobalXor = 8,
    Surrender1 = 9,
    Surrender2 = 10,
    Predator = 11,
    Prey = 12,
    Trap = 13,
    EndarSpire = 14,
    Rancor = 15,
    Gizka1 = 16,
    Gizka2 = 17,
    SelfLoathing = 21,
    OneOnOne = 22,
    PartyPuppet = 23,
    Last = 24
};

enum class Ability {
    Strength = 0,
    Dexterity = 1,
    Constitution = 2,
    Intelligence = 3,
    Wisdom = 4,
    Charisma = 5
};

/** Every ability, in Ability order. */
constexpr std::array<Ability, 6> kAbilities {
    Ability::Strength, Ability::Dexterity, Ability::Constitution,
    Ability::Intelligence, Ability::Wisdom, Ability::Charisma};

/** The most credits, components or chemicals a creature or the party holds. */
constexpr int kMaxHeldCount = 999999999;

/**
 * The counts a creature holds itself, and the party holds for its members:
 * credits, and TSL's components and chemicals, which the crafting stations
 * make items from and break items down into.
 */
enum class HeldCount {
    Credits,
    Components,
    Chemicals
};

// Sound priority groups

/** The sound priority group of sounds no other sound masks, such as a creature hitting the ground. */
constexpr int kUnmaskableSoundGroup = 0;
/** The sound priority group of music stingers, which every pause but a full one keeps playing. */
constexpr int kStingerSoundGroup = 1;
/** The sound priority group of music, which every pause but a full one keeps playing. */
constexpr int kMusicSoundGroup = 2;
/** The sound priority group of area-wide ambients, which the player's pause keeps playing. */
constexpr int kAreaWideAmbientSoundGroup = 4;
/** The sound priority group of looping positional ambients. */
constexpr int kLoopingPositionalAmbientSoundGroup = 5;
/** The sound priority group of the controlled creature's own loops: its creature loop and a lit light source. */
constexpr int kLoopingPlayerSoundGroup = 6;
/** The sound priority group of other creatures' loops. */
constexpr int kLoopingNonPlayerSoundGroup = 7;
/** The sound priority group of the controlled creature's sound set. */
constexpr int kPlayerChatSoundGroup = 8;
/** The sound priority group of conversation voices and other players' creatures' chat. */
constexpr int kNonPlayerChatSoundGroup = 9;
/** The sound priority group of the sounds scripts play. */
constexpr int kScriptedPlaySoundGroup = 10;
/** The sound priority group of the GUI's sounds, which every pause but a full one keeps playing. */
constexpr int kGuiSoundGroup = 11;
/** The sound priority group of an area of effect's sounds. */
constexpr int kAreaOfEffectSoundGroup = 12;
/** The sound priority group of visual effects', spell casts' and conjuring sounds. */
constexpr int kSpellEffectSoundGroup = 13;
/** The sound priority group of a projectile's flight and impact. */
constexpr int kProjectileSoundGroup = 14;
/** The sound priority group of combat: swings, hits, shots and bouncing grenades. */
constexpr int kCombatSoundGroup = 15;
/** The sound priority group of a large creature's sound set. */
constexpr int kLargeCreatureVocalizationSoundGroup = 16;
/** The sound priority group of a medium or small creature's sound set. */
constexpr int kCreatureVocalizationSoundGroup = 17;
/** The sound priority group of a large creature's footsteps. */
constexpr int kLargeCreatureFootstepSoundGroup = 18;
/** The sound priority group of the controlled creature's footsteps. */
constexpr int kPlayerFootstepSoundGroup = 19;
/** The sound priority group of a medium or small creature's footsteps. */
constexpr int kCreatureFootstepSoundGroup = 20;
/** The sound priority group of one-shot sounds heard everywhere. */
constexpr int kSingleShotGlobalSoundGroup = 21;
/** The sound priority group of one-shot positional sounds. */
constexpr int kSingleShotPositionalSoundGroup = 22;
/**
 * The default sound priority group: the group a sound has until one is set.
 * The player's minigame sounds stay in it.
 */
constexpr int kDefaultSoundGroup = 23;
/** The sound priority group of the minigame enemies' sounds. */
constexpr int kMinigameEnemySoundGroup = 24;
/** The sound priority group of the sounds rooms loop where parts of their models are. */
constexpr int kRoomSoundGroup = 25;
/** The sound priority group of barked lines, which every sound mode pauses. */
constexpr int kBarkSoundGroup = 26;

// END Sound priority groups

/**
 * How far above its place a spell cast's sound, a conjure's sounds, an area
 * of effect's sounds, and a visual effect's impact and cessation sounds,
 * play; a visual at a point also loops its duration sound this high, and a
 * projectile its flight sound.
 */
constexpr float kEffectSoundHeight = 1.5f;

enum class SkillType {
    Invalid = -1,
    ComputerUse = 0,
    Demolitions = 1,
    Stealth = 2,
    Awareness = 3,
    Persuade = 4,
    Repair = 5,
    Security = 6,
    TreatInjury = 7
};

/** Every skill, in SkillType order. */
constexpr std::array<SkillType, 8> kSkills {
    SkillType::ComputerUse, SkillType::Demolitions, SkillType::Stealth, SkillType::Awareness,
    SkillType::Persuade, SkillType::Repair, SkillType::Security, SkillType::TreatInjury};

/** A skill effect on this skill applies to every skill. */
constexpr int kAllSkills = 255;

enum class FeatType {
    Invalid = 0,
    AdvancedJediDefense = 1,
    AdvancedGuardStance = 2,
    Ambidexterity = 3,
    ArmourProfHeavy = 4,
    ArmourProfLight = 5,
    ArmourProfMedium = 6,
    Cautious = 7,
    CriticalStrike = 8,
    DoubleWeaponFighting = 9,
    Empathy = 10,
    Flurry = 11,
    GearHead = 12,
    GreatFortitude = 13,
    ImplantLevel1 = 14,
    ImplantLevel2 = 15,
    ImplantLevel3 = 16,
    ImprovedPowerAttack = 17,
    ImprovedPowerBlast = 18,
    ImprovedCriticalStrike = 19,
    ImprovedSniperShot = 20,
    IronWill = 21,
    LightningReflexes = 22,
    MasterJediDefense = 24,
    MasterGuardStance = 25,
    MultiShot = 26,
    Perceptive = 27,
    PowerAttack = 28,
    PowerBlast = 29,
    RapidShot = 30,
    SniperShot = 31,
    WeaponFocusBlaster = 32,
    WeaponFocusBlasterRifle = 33,
    WeaponFocusGrenade = 34,
    WeaponFocusHeavyWeapons = 35,
    WeaponFocusLightsaber = 36,
    WeaponFocusMeleeWeapons = 37,
    WeaponFocusSimpleWeapons = 38,
    WeaponProficiencyBlaster = 39,
    WeaponProficiencyBlasterRifle = 40,
    WeaponProficiencyGrenade = 41,
    WeaponProficiencyHeavyWeapons = 42,
    WeaponProficiencyLightsaber = 43,
    WeaponProficiencyMeleeWeapons = 44,
    WeaponProficiencySimpleWeapons = 45,
    WeaponSpecializationBlaster = 46,
    WeaponSpecializationBlasterRifle = 47,
    WeaponSpecializationGrenade = 48,
    WeaponSpecializationHeavyWeapons = 49,
    WeaponSpecializationLightsaber = 50,
    WeaponSpecializationMeleeWeapons = 51,
    WeaponSpecializationSimpleWeapons = 52,
    /** Feat 53 is Master Flurry in TSL and Whirlwind Attack in KotOR. */
    MasterFlurry = 53,
    WhirlwindAttack = MasterFlurry,
    GuardStance = 54,
    JediDefense = 55,
    UncannyDodge1 = 56,
    UncannyDodge2 = 57,
    SkillFocusComputerUse = 58,
    SneakAttack1d6 = 60,
    SneakAttack2d6 = 61,
    SneakAttack3d6 = 62,
    SneakAttack4d6 = 63,
    SneakAttack5d6 = 64,
    SneakAttack6d6 = 65,
    SneakAttack7d6 = 66,
    SneakAttack8d6 = 67,
    SneakAttack9d6 = 68,
    SneakAttack10d6 = 69,
    SkillFocusDemolitions = 70,
    SkillFocusStealth = 71,
    SkillFocusAwareness = 72,
    SkillFocusPersuade = 73,
    SkillFocusRepair = 74,
    SkillFocusSecurity = 75,
    SkillFocusTreatInjuury = 76,
    MasterSniperShot = 77,
    DroidUpgrade1 = 78,
    DroidUpgrade2 = 79,
    DroidUpgrade3 = 80,
    MasterCriticalStrike = 81,
    MasterPowerBlast = 82,
    MasterPowerAttack = 83,
    Toughness = 84,
    AdvancedDoubleWeaponFighting = 85,
    ForceFocusAlter = 86,
    ForceFocusControl = 87,
    ForceFocusSense = 88,
    ForceFocusAdvanced = 89,
    ForceFocusMastery = 90,
    ImprovedFlurry = 91,
    ImprovedRapidShot = 92,
    ProficiencyAll = 93,
    BattleMeditation = 94,
    WookieEndurance = 95,
    ForceImmunityFear = 98,
    ForceImmunityStun = 99,
    ForceImmunityParalysis = 100,
    ForceJump = 101,
    ForceJumpAdvanced = 102,
    ForceJumpMastery = 103,
    Dueling = 113,
    ImprovedDueling = 114,
    MasterDueling = 115,
    ForceSensitive = 116,
    ImprovedCaution = 117,
    MasterCaution = 118,
    GearHeadAdept = 119,
    GearHeadMaster = 120,
    ImprovedEmpathy = 121,
    MasterEmpathy = 122,
    ImprovedToughness = 123,
    MasterToughness = 124,

    // TSL

    Evasion = 125,
    Targeting1 = 126,
    Targeting2 = 127,
    Targeting3 = 128,
    Targeting4 = 129,
    Targeting5 = 130,
    Targeting6 = 131,
    Targeting7 = 132,
    Targeting8 = 133,
    Targeting9 = 134,
    Targeting10 = 135,
    CloseCombat = 139,
    ImprovedCloseCombat = 140,
    ImprovedForceCcamouflage = 141,
    MasterForceCamouflage = 142,
    RegenerateForcePoints = 143,
    DarkSideCorruption = 149,
    IgnorePain1 = 150,
    IgnorePain2 = 151,
    IgnorePain3 = 152,
    IncreaseCombatDamage1 = 153,
    IncreaseCombatDamage2 = 154,
    IncreaseCombatDamage3 = 155,
    SuperiorWeaponFocusLightsaber1 = 156,
    SuperiorWeaponFocusLightsaber2 = 157,
    SuperiorWeaponFocusLightsaber3 = 158,
    SuperiorWeaponFocusTwoWeapon1 = 159,
    SuperiorWeaponFocusTwoWeapon2 = 160,
    SuperiorWeaponFocusTwoWeapon3 = 161,
    LightSideEnlightenment = 167,
    Deflect = 168,
    InnerStrength1 = 169,
    InnerStrength2 = 170,
    InnerStrength3 = 171,
    IncreaseMeleeDamage1 = 172,
    IncreaseMeleeDamage2 = 173,
    IncreaseMeleeDamage3 = 174,
    Craft = 175,
    MastercraftWeapons1 = 176,
    MastercraftWeapons2 = 177,
    MastercraftWeapons3 = 178,
    MastercraftArmor1 = 179,
    MastercraftArmor2 = 180,
    MastercraftArmor3 = 181,
    DroidInterface = 182,
    ClassSkillAwareness = 183,
    ClassSkillComputerUse = 184,
    ClassSkillDemolitions = 185,
    ClassSkillRepair = 186,
    ClassSkillSecurity = 187,
    ClassSkillStealth = 188,
    ClassSkillTreatInjury = 189,
    DualStrike = 190,
    ImprovedDualStrike = 191,
    MasterDualStrike = 192,
    FinesseLightsabers = 193,
    FinesseMeleeWeapons = 194,
    Mobility = 195,
    RegenerateVitalityPoints = 196,
    StealthRun = 197,
    KineticCombat = 198,
    Survival = 199,
    MandalorianCourage = 200,
    PersonalCloakingShield = 201,
    Mentor = 202,
    ImplantSwitching = 203,
    Spirit = 204,
    ForceChain = 205,
    WarVeteran = 206,
    ComplexUnarmedAnims = 207,
    /** The first of three unarmed damage feats (209-211), each adding 1d4 to an unarmed hit. */
    UnarmedDamageThreeRanks1 = 209,
    /** The first of eight unarmed damage feats (212-219), each adding 1d4 to an unarmed hit. */
    UnarmedDamageEightRanks1 = 212,
    ShieldBreaker = 220,
    ImprovedWookieEndurance = 224,
    MasterWookieEndurance = 225,
    WookieeRageI = 231,
    WookieeRageII = 232,
    WookieeRageIII = 233,
    DroidTrick = 234,
    DroidConfusion = 235,
    FightingSpirit = 236,
    HeroicResolve = 237,
    MineImmunity = 238,
    PartyMineImmunity = 239,
    PreciseShot = 240,
    ImprovedPreciseShot = 241,
    MasterPreciseShot = 242,
    PreciseShotIV = 243,
    PreciseShotV = 244

    // END TSL
};

enum class SpellType {
    All = -1,
    MasterAlter = 0,
    MasterControl = 1,
    MasterSense = 2,
    ForceJumpAdvanced = 3,
    LightSaberThrowAdvanced = 4,
    RegnerationAdvanced = 5,
    AffectMind = 6,
    Affliction = 7,
    SpeedBurst = 8,
    Choke = 9,
    Cure = 10,
    DeathField = 11,
    DroidDisable = 12,
    DroidDestroy = 13,
    Dominate = 14,
    DrainLife = 15,
    Fear = 16,
    ForceArmor = 17,
    ForceAura = 18,
    ForceBreach = 19,
    ForceImmunity = 20,
    ForceJump = 21,
    ForceMind = 22,
    ForcePush = 23,
    ForceShield = 24,
    ForceStorm = 25,
    ForceWave = 26,
    ForceWhirlwind = 27,
    Heal = 28,
    Hold = 29,
    Horror = 30,
    Insanity = 31,
    Kill = 32,
    KnightMind = 33,
    KnightSpeed = 34,
    Lightning = 35,
    MindMastery = 36,
    SpeedMastery = 37,
    Plague = 38,
    Regeneration = 39,
    ResistColdHeatEnergy = 40,
    ResistForce = 41,
    ResistPoisonDiseaseSonic = 42,
    Shock = 43,
    Sleep = 44,
    Slow = 45,
    Stun = 46,
    DroidStun = 47,
    SupressForce = 48,
    LightSaberThrow = 49,
    Wound = 50,
    BattleMeditation = 51,
    BodyFuel = 52,
    CombatRegeneration = 53,
    WarriorStance = 54,
    SentinelStance = 55,
    DominateMind = 56,
    PsychicStance = 57,
    CatharReflexes = 58,
    EnhancedSenses = 59,
    Camoflage = 60,
    Taunt = 61,
    WhirlingDervish = 62,
    Rage = 63,

    // TSL

    MasterEnergyResistance = 133,
    MasterHeal = 134,
    ForceBarrier = 135,
    ImprovedForceBarrier = 136,
    MasterForceBarrier = 137,
    BattleMeditationPC = 138,
    ImprovedBattleMeditationPC = 139,
    MasterBattleMeditationPC = 140,
    BatMedEnemy = 141,
    ImpBatMedEnemy = 142,
    MasBatMedEnemy = 143,
    CrushOppositionI = 144,
    CrushOppositionII = 145,
    CrushOppositionIII = 146,
    CrushOppositionIV = 147,
    CrushOppositionV = 148,
    CrushOppositionVI = 149,
    ForceBody = 150,
    ImprovedForceBody = 151,
    MasterForceBody = 152,
    DrainForce = 153,
    ImprovedDrainForce = 154,
    MasterDrainForce = 155,
    ForceCamouflage = 156,
    ImprovedForceCamouflage = 157,
    MasterForceCamouflage = 158,
    ForceScream = 159,
    ImprovedForceScream = 160,
    MasterForceScream = 161,
    ForceRepulsion = 162,
    ForceRedirection = 163,
    Fury = 164,
    ImprovedFury = 165,
    MasterFury = 166,
    InspireFollowersI = 167,
    InspireFollowersII = 168,
    InspireFollowersIII = 169,
    InspireFollowersIV = 170,
    InspireFollowersV = 171,
    InspireFollowersVI = 172,
    Revitalize = 173,
    ImprovedRevitalize = 174,
    MasterRevitalize = 175,
    ForceSight = 176,
    ForceCrush = 177,
    Precognition = 178,
    BattlePrecognition = 179,
    ForceEnlightenment = 180,
    MindTrick = 181,
    Confusion = 200,
    BeastTrick = 182,
    BeastConfusion = 184,
    DroidTrick = 201,
    FormSaberIShiiCho = 258,
    FormSaberIIMakashi = 259,
    FormSaberIIISoresu = 260,
    FormSaberIVAtaru = 261,
    FormSaberVShien = 262,
    FormSaberVINiman = 263,
    FormSaberVIIJuyo = 264,
    FormForceIChannel = 265,
    FormForceIIPotency = 266,
    FormForceIIIAffinity = 267,
    FormForceIVMastery = 268,
    DroidConfusion = 269,
    BreathControl = 270,
    WookieeRageI = 271,
    WookieeRageII = 272,
    WookieeRageIII = 273

    // END TSL
};

/** How a creature takes part in combat: not at all, directly, or indirectly. */
enum class CombatActivation {
    None = 0,
    Direct = 1,
    Indirect = 2,
};

/** A TSL lightsaber or Force form, numbered as the spell that adopts it. */
enum class CombatForm : uint32_t {
    None = 0,
    SaberIShiiCho = static_cast<uint32_t>(SpellType::FormSaberIShiiCho),
    SaberIIMakashi = static_cast<uint32_t>(SpellType::FormSaberIIMakashi),
    SaberIIISoresu = static_cast<uint32_t>(SpellType::FormSaberIIISoresu),
    SaberIVAtaru = static_cast<uint32_t>(SpellType::FormSaberIVAtaru),
    SaberVShien = static_cast<uint32_t>(SpellType::FormSaberVShien),
    SaberVINiman = static_cast<uint32_t>(SpellType::FormSaberVINiman),
    SaberVIIJuyo = static_cast<uint32_t>(SpellType::FormSaberVIIJuyo),
    ForceIChannel = static_cast<uint32_t>(SpellType::FormForceIChannel),
    ForceIIPotency = static_cast<uint32_t>(SpellType::FormForceIIPotency),
    ForceIIIAffinity = static_cast<uint32_t>(SpellType::FormForceIIIAffinity),
    ForceIVMastery = static_cast<uint32_t>(SpellType::FormForceIVMastery)
};

/** Whether a form is one of the seven lightsaber forms. */
constexpr bool isSaberForm(CombatForm form) {
    return form >= CombatForm::SaberIShiiCho &&
           form <= CombatForm::SaberVIIJuyo;
}

/** A stance a creature holds instead of attacking. */
enum class CombatStance {
    None = -1,
    Meditative = 1
};

enum class CreatureType {
    Invalid = -1,

    RacialType = 0,
    PlayerChar = 1,
    Class = 2,
    Reputation = 3,
    IsAlive = 4,
    HasSpellEffect = 5,
    DoesNotHaveSpellEffect = 6,
    Perception = 7
};

enum class ReputationType {
    Friend = 0,
    Enemy = 1,
    Neutral = 2
};

enum class PerceptionType {
    SeenAndHeard = 0,
    NotSeenAndNotHeard = 1,
    HeardAndNotSeen = 2,
    SeenAndNotHeard = 3,
    NotHeard = 4,
    Heard = 5,
    NotSeen = 6,
    Seen = 7
};

enum class RacialType {
    Unknown = 0,
    Elf = 1,
    Gnome = 2,
    Halfling = 3,
    Halfelf = 4,
    Droid = 5,
    Human = 6,
    All = 7,
    Invalid = 8
};

enum class Subrace {
    None = 0,
    Wookie = 1,
    Beast = 2
};

enum class PartyAIStyle {
    Aggressive = 0,
    Defensive = 1,
    Passive = 2
};

enum class NPCAIStyle {
    DefaultAttack = 0,
    RangedAttack = 1,
    MeleeAttack = 2,
    Aid = 3,
    GrenadeThrower = 4,
    JediSupport = 5,

    // TSL

    Healer = 6,
    Skirmish = 7,
    Turtle = 8,
    PartyAggro = 9,
    PartyDefense = 10,
    PartyRanged = 11,
    PartyStationary = 12,
    PartySupport = 13,
    PartyRemote = 14,
    MonsterPowers = 15

    // END TSL
};

enum class ActionType {
    MoveToPoint = 0,
    PickUpItem = 1,
    DropItem = 2,
    AttackObject = 3,
    CastSpell = 4,
    OpenDoor = 5,
    CloseDoor = 6,
    DialogObject = 7,
    DisableTrap = 8,
    RecoverTrap = 9,
    FlagTrap = 10,
    ExamineTrap = 11,
    SetTrap = 12,
    OpenLock = 13,
    Lock = 14,
    UseObject = 15,
    AnimalEmpathy = 16,
    Rest = 17,
    Taunt = 18,
    ItemCastSpell = 19,
    CounterSpell = 31,
    Heal = 33,
    PickPocket = 34,
    Follow = 35,
    Wait = 36,
    Sit = 37,
    FollowLeader = 38,
    FollowOwner = 43,

    DoCommand = 0x1000,
    StartConversation = 0x1001,
    PauseConversation = 0x1002,
    ResumeConversation = 0x1003,
    MoveToObject = 0x1004,
    OpenContainer = 0x1005,
    JumpToObject = 0x1006,
    JumpToLocation = 0x1007,
    RandomWalk = 0x1008,
    MoveToLocation = 0x1009,
    MoveAwayFromObject = 0x100a,
    EquipItem = 0x100b,
    UnequipItem = 0x100c,
    SpeakString = 0x100d,
    PlayAnimation = 0x100e,
    CastSpellAtObject = 0x100f,
    GiveItem = 0x1010,
    TakeItem = 0x1011,
    ForceFollowObject = 0x1012,
    CastSpellAtLocation = 0x1013,
    SpeakStringByStrRef = 0x1014,
    UseFeat = 0x1015,
    UseSkill = 0x1016,
    UseTalentOnObject = 0x1017,
    UseTalentAtLocation = 0x1018,
    MoveAwayFromLocation = 0x101a,
    SurrenderToEnemies = 0x101b,
    BarkString = 0x1023,
    SwitchWeapons = 0x1024,
    PutDownItem = 0x1025,
    CombatDispatch = 0x1026,
    CombatStance = 0x1027,
    Appear = 0x1028,
    DoorSaber = 0x1029,
    ChangeFacing = 0x102a,
    OrientCamera = 0x102b,
    PlaySound = 0x102c,
    Drive = 0x102d,

    Invalid = 0xffff,
    QueueEmpty = 0xfffe
};

enum class TalkVolume {
    Talk = 0,
    Whisper = 1,
    Shout = 2,
    SilentTalk = 3,
    SilentShout = 4
};

enum class ProjectilePathType {
    Default = 0,
    Homing = 1,
    Ballistic = 2,
    HighBallistic = 3,
    Accelerating = 5,
    Spiral = 6,
    Linked = 7,
    Bounce = 8,
    Burst = 9,
    Grenade = 11
};

enum class SubSkill {
    FlagTrap = 100,
    RecoverTrap = 101,
    ExamineTrap = 102
};

enum class TalentType {
    Force = 0,
    Spell = 0,
    Feat = 1,
    Skill = 2,
    Invalid = 3
};

/** A saving throw, as scripts number it. */
enum class SavingThrow {
    None = 0,
    Fortitude = 1,
    Reflex = 2,
    Will = 3
};

/** The saving throw of an effect or item property that is on all of them. */
constexpr int kAllSavingThrows = 0;

/** The outcome of a saving throw, as scripts number it. */
enum class SavingThrowResult {
    Failed = 0,
    Saved = 1,
    Immune = 2
};

enum class SavingThrowType {
    All = 0,
    None = 0,
    Acid = 1,
    SneakAttack = 2,
    Cold = 3,
    Death = 4,
    Disease = 5,
    LightSide = 6,
    Electrical = 7,
    Fear = 8,
    Fire = 9,
    MindAffecting = 10,
    DarkSide = 11,
    Poison = 12,
    Sonic = 13,
    Trap = 14,
    ForcePower = 15,
    Ion = 16,
    Blaster = 17,
    Paralysis = 18
};

enum class Shape {
    SpellCylinder = 0,
    Cone = 1,
    Cube = 2,
    SpellCone = 3,
    Sphere = 4
};

/** An event that can pause play, as the autopause options name it. */
enum class AutoPauseReason {
    EnemySighted,
    EndOfCombatRound,
    ActionMenu,
    PartyKilled,
    MineSighted,
    NewTargetSelected
};

/** A perception change, in the order of its script event numbers. */
enum class PerceptionEvent {
    Heard,
    Inaudible,
    Seen,
    Vanished
};

/**
 * Why play is paused. The pause indicator shows only for the player's own
 * pause and the autopauses; any other pause shows no indicator.
 */
enum class PauseReason {
    Other,
    Player,
    EnemySighted,
    EndOfCombatRound,
    ActionMenu,
    NewTargetSelected,
    PartyKilled,
    MineSighted,
    /** A combat menu entry taken in combat mode during an autopause. */
    CombatOrder
};

enum class InGameMenuTab {
    None,
    Equipment,
    Inventory,
    Character,
    Abilities,
    Party,
    Messages,
    Journal,
    Map,
    Options
};

/** No input event: a tooltip that names no key. */
constexpr int kNoInputEvent = 0;

/**
 * The keymap.2da input events the game names. A single-key event takes its
 * keys from the row "action<event>", a two-key one from the rows
 * "action<event>a" and "b": the B row's key is the event's key, the A row's
 * its alternate.
 */
struct InputEvents {
    /** The single-key events: KotOR's end before TSL's. */
    static constexpr int firstMapped = 200;
    static constexpr int lastMappedK1 = 265;
    static constexpr int lastMappedTSL = 269;
    /** Target cycling, back and on. */
    static constexpr int selectPrevious = 204;
    static constexpr int selectNext = 205;
    static constexpr int changeCharacter = 206;
    /** Solo mode's query. */
    static constexpr int soloMode = 207;
    static constexpr int freeLook = 208;
    /**
     * The in-game menu's pages, in the order of the menu bar's buttons. The
     * fifth is KotOR's messages and TSL's party selection.
     */
    static constexpr int equipmentPage = 209;
    static constexpr int inventoryPage = 210;
    static constexpr int characterPage = 211;
    static constexpr int abilitiesPage = 212;
    static constexpr int messagesPage = 213;
    static constexpr int journalPage = 214;
    static constexpr int mapPage = 215;
    static constexpr int optionsPage = 216;
    static constexpr int firstMenuPage = equipmentPage;
    static constexpr int lastMenuPage = optionsPage;
    static constexpr int quickSave = 218;
    /** The minigames' fire. */
    static constexpr int minigameFire = 217;
    /** The left look-about, and the right, which turn the camera with the mouse while held. */
    static constexpr int leftLookAbout = 219;
    static constexpr int rightLookAbout = 220;
    /** The key that opens and closes the in-game menu. */
    static constexpr int menu = 223;
    /** The pause key's second binding. */
    static constexpr int pauseAlternate = 224;
    /** Tooltips show at once while it is held. */
    static constexpr int tooltips = 225;
    /** The action bars' keys: the target bars' and the personal bars'. */
    static constexpr int targetLeftAction = 226;
    static constexpr int targetMiddleAction = 228;
    static constexpr int targetRightAction = 230;
    static constexpr int personalPowerAction = 232;
    static constexpr int personalMedicalAction = 234;
    static constexpr int personalMinesAction = 236;
    static constexpr int personalOtherAction = 238;
    static constexpr int defaultAction = 239;
    static constexpr int cancelCombat = 240;
    static constexpr int pause = 241;
    static constexpr int flourish = 242;
    /** Over the in-game menu, the previous page and the next. */
    static constexpr int previousMenuPage = 243;
    static constexpr int nextMenuPage = 244;
    static constexpr int clearOneAction = 245;
    /** A controller's choice among the action menus, the one before and the next. */
    static constexpr int actionMenuPrevious = 246;
    static constexpr int actionMenuNext = 247;
    /** The action bars' arrows. */
    static constexpr int actionMenuUp = 248;
    static constexpr int actionMenuDown = 249;
    /** A controller's order of the action menus' entry after those under way. */
    static constexpr int actionMenuQueue = 250;
    /** The minigames' pause. */
    static constexpr int minigamePause = 253;
    static constexpr int quickLoad = 263;
    static constexpr int stealth = 264;
    /** TSL's weapon swap. */
    static constexpr int switchWeapons = 265;
    /** TSL's walk. */
    static constexpr int walk = 268;
    /** The two-key events. */
    static constexpr int firstTwoKey = 280;
    /** Forward (A) and back (B). */
    static constexpr int move = 280;
    /** Left (A) and right (B). */
    static constexpr int moveSideways = 281;
    /** The minigames' up (A) and down (B). */
    static constexpr int minigameMove = 282;
    /** The minigames' left (A) and right (B). */
    static constexpr int minigameMoveSideways = 283;
    /** The camera's turn left (A) and right (B). */
    static constexpr int cameraRotate = 284;
    /** The arrow keys, up (A) and down (B), and left (A) and right (B). */
    static constexpr int arrowsUpDown = 285;
    static constexpr int arrowsLeftRight = 286;
    static constexpr int lastTwoKey = 286;
};

/** A control's tooltip: its tag, its string and the input event whose key it names. */
struct ControlTooltip {
    const char *tag;
    int strRef;
    int inputEvent;
};

/** The tooltips of the buttons that open the in-game menu's pages, on the menu and on the HUD. */
constexpr std::array<ControlTooltip, 8> kPageButtonTooltipsK1 {{
    {"BTN_EQU", 48219, InputEvents::equipmentPage},
    {"BTN_INV", 48220, InputEvents::inventoryPage},
    {"BTN_CHAR", 48225, InputEvents::characterPage},
    {"BTN_MAP", 48221, InputEvents::mapPage},
    {"BTN_ABI", 48224, InputEvents::abilitiesPage},
    {"BTN_JOU", 48218, InputEvents::journalPage},
    {"BTN_OPT", 48222, InputEvents::optionsPage},
    {"BTN_MSG", 48223, InputEvents::messagesPage},
}};
constexpr std::array<ControlTooltip, 8> kPageButtonTooltipsTSL {{
    {"BTN_EQU", 31387, InputEvents::equipmentPage},
    {"BTN_INV", 48621, InputEvents::inventoryPage},
    {"BTN_CHAR", 48782, InputEvents::characterPage},
    {"BTN_MAP", 32181, InputEvents::mapPage},
    {"BTN_ABI", 48623, InputEvents::abilitiesPage},
    {"BTN_JOU", 48627, InputEvents::journalPage},
    {"BTN_OPT", 1584, InputEvents::optionsPage},
    {"BTN_MSG", 48625, InputEvents::messagesPage},
}};

enum class SaveLoadMode {
    Save,
    LoadFromMainMenu,
    LoadFromInGame,
    /** Loading instead of ending the game after the party has fallen; backing out ends it. */
    LoadAfterDeath
};

enum class MovementSpeed {
    PC = 0,
    Immobile = 1,
    VerySlow = 2,
    Slow = 3,
    Normal = 4,
    Fast = 5,
    VeryFast = 6,
    Default = 7,
    DMFast = 8
};

enum class TrapBaseType {
    FlashStunMinor = 0,
    FlashStunAverage = 1,
    FlashStunDeadly = 2,
    FragmentationMineMinor = 3,
    FragmentationMineAverage = 4,
    FragmentationMineDeadly = 5,
    LaserSlicingMinor = 6,
    LaserSlicingAverage = 7,
    LaserSlicingDeadly = 8,
    PoisonGasMinor = 9,
    PoisonGasAverage = 10,
    PoisonGasDeadly = 11,
    SonicChargeMinor = 14,
    SonicChargeAverage = 15,
    SonicChargeDeadly = 16,

    // TSL

    FlashStunStrong = 17,
    FlashStunDevastating = 18,
    FragmentationMineStrong = 19,
    FragmentationMineDevastating = 20,
    LaserSlicingStrong = 21,
    LaserSlicingDevastating = 22,
    PoisonGasStrong = 23,
    PoisonGasDevastating = 24,
    SonicChargeStrong = 25,
    SonicChargeDevastating = 26

    // END TSL
};

enum class GameDifficulty {
    VeryEasy = 0,
    Easy = 1,
    Normal = 2,
    CoreRules = 3,
    Difficult = 4
};

enum class CreatureSize {
    Invalid = 0,
    Tiny = 1,
    Small = 2,
    Medium = 3,
    Large = 4,
    Huge = 5
};

enum class Alignment {
    All = 0,
    Neutral = 1,
    LightSide = 2,
    DarkSide = 3,

    // TSL

    /** A good-evil score of exactly 0 or 100. */
    PureDarkSide = 4,
    PureLightSide = 5

    // END TSL
};

enum class ItemProperty {
    AbilityBonus = 0,
    AcBonus = 1,
    AcBonusVsAlignmentGroup = 2,
    AcBonusVsDamageType = 3,
    AcBonusVsRacialGroup = 4,
    EnhancementBonus = 5,
    EnhancementBonusVsAlignmentGroup = 6,
    EnhancementBonusVsRacialGroup = 7,
    AttackPenalty = 8,
    BonusFeat = 9,
    ActivateItem = 10,
    DamageBonus = 11,
    DamageBonusVsAlignmentGroup = 12,
    DamageBonusVsRacialGroup = 13,
    ImmunityDamageType = 14,
    DecreasedDamage = 15,
    DamageReduction = 16,
    DamageResistance = 17,
    DamageVulnerability = 18,
    DecreasedAbilityScore = 19,
    DecreasedAc = 20,
    DecreasedSkillModifier = 21,
    ExtraMeleeDamageType = 22,
    ExtraRangedDamageType = 23,
    Immunity = 24,
    ImprovedForceResistance = 25,
    ImprovedSavingThrow = 26,
    ImprovedSavingThrowSpecific = 27,
    Keen = 28,
    Light = 29,
    Mighty = 30,
    NoDamage = 31,
    OnHitProperties = 32,
    DecreasedSavingThrows = 33,
    DecreasedSavingThrowsSpecific = 34,
    Regeneration = 35,
    SkillBonus = 36,
    SecuritySpike = 37,
    AttackBonus = 38,
    AttackBonusVsAlignmentGroup = 39,
    AttackBonusVsRacialGroup = 40,
    DecreasedAttackModifier = 41,
    UnlimitedAmmunition = 42,
    UseLimitationAlignmentGroup = 43,
    UseLimitationClass = 44,
    UseLimitationRacialType = 45,
    Trap = 46,
    TrueSeeing = 47,
    OnMonsterHit = 48,
    MassiveCriticals = 49,
    FreedomOfMovement = 50,
    MonsterDamage = 51,
    SpecialWalk = 52,
    ComputerSpike = 53,
    RegenerationForcePoints = 54,
    BlasterBoltDeflectIncrease = 55,
    BlasterBoltDeflectDecrease = 56,
    UseLimitationFeat = 57,
    DroidRepairKit = 58,

    // TSL

    Disguise = 59,
    LimitUseByGender = 60,
    LimitUseBySubrace = 61,
    LimitUseByPc = 62,
    DampenSound = 63,
    Doorcutting = 64,
    Doorsabering = 65,
    SniperBonus = 66,
    RapidShotBonus = 67,
    MaxDexterityBonus = 68,
    LimitUseByAttribute = 69

    // END TSL
};

enum class PersistentZone {
    Active = 0,
    Follow = 1
};

enum class ImmunityType {
    All = 0,
    MindSpells = 1,
    Poison = 2,
    Disease = 3,
    Fear = 4,
    Trap = 5,
    Paralysis = 6,
    Blindness = 7,
    Deafness = 8,
    Slow = 9,
    Entangle = 10,
    Silence = 11,
    Stun = 12,
    Sleep = 13,
    Charm = 14,
    Dominate = 15,
    Confused = 16,
    Cursed = 17,
    Dazed = 18,
    AbilityDecrease = 19,
    AttackDecrease = 20,
    DamageDecrease = 21,
    DamageImmunityDecrease = 22,
    AcDecrease = 23,
    MovementSpeedDecrease = 24,
    SavingThrowDecrease = 25,
    ForceResistanceDecrease = 26,
    SkillDecrease = 27,
    Knockdown = 28,
    NegativeLevel = 29,
    SneakAttack = 30,
    CriticalHit = 31,
    Death = 32,
    DroidConfused = 33
};

/** The number of immunity types, All included: TSL adds Droid Confused. */
constexpr int immunityTypeCount(bool tsl) {
    return static_cast<int>(ImmunityType::DroidConfused) + (tsl ? 1 : 0);
}

enum class InventoryDisturbType {
    Added = 0,
    Removed = 1,
    Stolen = 2
};

enum class DoorAction {
    Open = 0,
    Unlock = 1,
    Bash = 2,
    Ignore = 3,
    Knock = 4
};

/**
 * Resting state of a door, as authored in the OpenState/AnimationState fields
 * of a UTD and as tracked at runtime. A door opens to one of two sides, each
 * with its own model pose and its own walkmesh. These are the only places a
 * door ever physically stands: one that is mid-transition is still standing in
 * the resting state it last reached, until the transition arrives at the next.
 */
enum class DoorState {
    Closed = 0,
    Opened1 = 1,
    Opened2 = 2,
    Destroyed = 3
};

/** Transition a door is playing towards its next resting state, if any. */
enum class DoorTransition {
    None,
    /** Swinging open to the first side (Opened1). */
    Opening1,
    /** Swinging open to the second side (Opened2). */
    Opening2,
    Closing
};

enum class DamagePower {
    Normal = 0,
    PlusOne = 1,
    PlusTwo = 2,
    PlusThree = 3,
    PlusFour = 4,
    PlusFive = 5,
    Energy = 6
};

enum class ACBonus {
    Invalid = -1,
    Dodge = 0,
    Natural = 1,
    ArmourEnchantment = 2,
    ShieldEnchantment = 3,
    Deflection = 4
};

/** The attack an attack modifier effect is for. */
enum class AttackBonus {
    Misc = 0,
    Onhand = 1,
    Offhand = 2,
    /** An attack with the left creature weapon. */
    CreatureWeapon = 3,
    Unarmed = 7
};

enum class BodyNode {
    Hand = 0,
    Chest = 1,
    Head = 2,
    HandLeft = 3,
    HandRight = 4
};

enum class Poison {
    AbilityScoreMild = 0,
    AbilityScoreAverage = 1,
    AbilityScoreVirulent = 2,
    DamageMild = 3,
    DamageAverage = 4,
    DamageVirulent = 5,
    AbilityAndDamageAverage = 6,
    AbilityAndDamageVirulent = 7,

    // TSL

    DamageRocket = 8,
    DamageNormalDart = 9,
    DamageKyberDart = 10,
    DamageKyberDartHalf = 11

    // END TSL
};

enum class InvisibilityType {
    Normal = 1,
    Darkness = 2,
    Improved = 4
};

using InventorySlot = int;

struct InventorySlots {
    static constexpr int head = 0;
    static constexpr int body = 1;
    static constexpr int hands = 3;
    static constexpr int rightWeapon = 4;
    static constexpr int leftWeapon = 5;
    static constexpr int leftArm = 7;
    static constexpr int rightArm = 8;
    static constexpr int implant = 9;
    static constexpr int belt = 10;
    static constexpr int cWeaponL = 14;
    static constexpr int cWeaponR = 15;
    static constexpr int cWeaponB = 16;
    static constexpr int cArmour = 17;
    static constexpr int rightWeapon2 = 18;
    static constexpr int leftWeapon2 = 19;

    /** The number of inventory slots. */
    static constexpr int count = 20;
};

struct Forfeit {
    static constexpr int noForcePowers = 1;
    static constexpr int noItems = 2;
    static constexpr int noWeapons = 4;
    static constexpr int dxunSwordOnly = 8;
    static constexpr int noArmor = 16;
    static constexpr int noRanged = 32;
    static constexpr int noLightsaber = 64;
    static constexpr int noItemButShield = 128;
};

struct PartySelectionContext {
    std::string exitScript;
    int forceNpc1 {-1};
    int forceNpc2 {-2};
    /**
     * A script opened the selection rather than a menu: TSL then lets the
     * party change whatever its state, and Back keeps the party only as
     * allowCancel says.
     */
    bool openedByScript {false};
    /** A TSL script lets Back leave the party as it was even when forced. */
    bool allowCancel {false};
};

/**
 * The class index a spell-like ability is cast through, and that of a spell
 * whose class is left for the caster to choose, as scripts and saved commands
 * give them.
 */
constexpr int kSpellLikeAbilityClass = 254;
constexpr int kUnselectedCastingClass = 255;
/** The caster level of a cast that leaves it to the caster. */
constexpr int kUnspecifiedCasterLevel = 255;

/** What a spell is cast through. */
enum class CastingSourceKind {
    Class,
    SpellLikeAbility,
    UnselectedClass,
};

/** What a spell cast through \p classIndex is cast through. */
constexpr CastingSourceKind castingSourceKind(int classIndex) {
    return classIndex == kSpellLikeAbilityClass    ? CastingSourceKind::SpellLikeAbility
           : classIndex == kUnselectedCastingClass ? CastingSourceKind::UnselectedClass
                                                   : CastingSourceKind::Class;
}

/** The class a spell is cast through and its caster level. */
struct SpellSelection {
    int classIndex {kUnselectedCastingClass};
    int casterLevel {kUnspecifiedCasterLevel};

    CastingSourceKind sourceKind() const { return castingSourceKind(classIndex); }
    bool hasExplicitLevel() const { return casterLevel != kUnspecifiedCasterLevel; }
};

} // namespace game

} // namespace reone
