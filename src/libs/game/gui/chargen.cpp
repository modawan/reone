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

#include "reone/game/gui/chargen.h"

#include <set>
#include <unordered_set>

#include "reone/game/d20/classes.h"
#include "reone/game/d20/feats.h"
#include "reone/game/d20/races.h"
#include "reone/game/d20/spells.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/party.h"
#include "reone/game/physicalcombatrules.h"
#include "reone/game/portraits.h"
#include "reone/game/types.h"
#include "reone/graphics/di/services.h"
#include "reone/gui/control/label.h"
#include "reone/resource/resources.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/system/clock.h"

using namespace reone::audio;

using namespace reone::gui;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

/** The tutorial windows that the attribute, skill and power screens bring. */
static constexpr int kAttributesTutorial = 16;
static constexpr int kSkillsTutorial = 17;
static constexpr int kGrantedFeatsTutorial = 18;
static constexpr int kPowersTutorial = 19;
/** The TSL globals that record the player character's alignment and level. */
static constexpr char kPlayerAlignmentGlobal[] = "G_PC_Align_Val";
static constexpr char kPlayerLevelGlobal[] = "G_PC_LEVEL";
/** The caption before the level a level-up rises to, on a panel without a separate level caption. */
static constexpr int kLevelValueStrRef = 74696;
/** The movement rate of the player's pace. */
static constexpr int kPlayerMovementRate = 0;
/** The question before cancelling a character past its first step. */
static constexpr int kTSLCancelConfirmStrRef = 109863;
static constexpr int kK1CancelConfirmStrRef = 48541;

/** The controls the panel shows in both titles, at creation or on a level-up. */
static const std::unordered_set<std::string> kPanelControls {
    "MAIN_TITLE_LBL", "LBL_NAME", "LBL_CLASS", "LBL_LEVEL_VAL",
    "STR_LBL", "DEX_LBL", "CON_LBL", "INT_LBL", "WIS_LBL", "CHA_LBL",
    "STR_AB_LBL", "DEX_AB_LBL", "CON_AB_LBL", "INT_AB_LBL", "WIS_AB_LBL", "CHA_AB_LBL",
    "NEW_FORT_LBL", "NEW_REFL_LBL", "NEW_WILL_LBL",
    "LBL_BEVEL_L", "LBL_BEVEL_M", "LBL_BEVEL_R", "LBL_FORTITUDE", "LBL_REFLEX", "LBL_WILL",
    "LBL_VIT", "LBL_DEF", "MODEL_LBL", "PORTRAIT_LBL"};
/** The controls the panel also shows in KotOR: its separate level caption. */
static const std::unordered_set<std::string> kK1PanelControls {"LBL_LEVEL"};
/** The controls the panel also shows in TSL: its statistics frame and captions. */
static const std::unordered_set<std::string> kTSLPanelControls {
    "LBL_STATSBACK", "LBL_STATSBORDER", "LBL_PORTBORDER", "LBL_VIT_NAME", "LBL_DEF_NAME", "LBL_BAR1"};

/**
 * The grants of \p granted that were not held before, each named once, in
 * the order granted.
 */
template <class Type>
static std::vector<Type> newGrants(const std::vector<Type> &granted, std::set<Type> held) {
    std::vector<Type> result;
    for (Type type : granted) {
        if (held.insert(type).second) {
            result.push_back(type);
        }
    }
    return result;
}

CharacterGeneration::CharacterGeneration(Game &game, ServicesView &services) :
    GameGUI(game, services) {
    _resRef = guiResRef("maincg");

    // KotOR's character generation plays its own menu music; TSL's plays its
    // loading screen's music instead, from the loading-screen table.
    _musicResRef = game.isTSL() ? "" : "mus_theme_rep";
}

void CharacterGeneration::onGUILoaded() {
    loadBackground(BackgroundType::Menu);
    bindControls();

    _controls.LBL_NAME->setTextMessage("");
    _creationTitle = _controls.MAIN_TITLE_LBL->text().text;

    showOnlyNamedControls(kPanelControls, _game.isTSL() ? kTSLPanelControls : kK1PanelControls);
    // KotOR's layout also holds labels for a level-up's old and new
    // statistics.
    if (!_game.isTSL()) {
        _levelUpComparison = {
            _controls.OLD_LBL, _controls.NEW_LBL,
            _controls.OLD_VIT_LBL, _controls.VIT_ARROW_LBL, _controls.NEW_VIT_LBL,
            _controls.OLD_DEF_LBL, _controls.DEF_ARROW_LBL, _controls.NEW_DEF_LBL,
            _controls.OLD_FORT_LBL, _controls.FORT_ARROW_LBL,
            _controls.OLD_REFL_LBL, _controls.REFL_ARROW_LBL,
            _controls.OLD_WILL_LBL, _controls.WILL_ARROW_LBL};
    }
    showLevelUpLabels(false);
    followKeyboard(*_gui, {});

    loadClassSelection();
    loadQuickOrCustom();
    loadQuick();
    loadPortraitSelection();
    loadNameEntry();
    loadCustom();
    loadAbilities();
    loadSkills();
    loadFeats();
    loadPowers();
    loadLevelUp();
    loadInfoBox();
}

void CharacterGeneration::loadClassSelection() {
    _classSelection = std::make_unique<ClassSelection>(*this, _game, _services);
    _classSelection->init();
}

void CharacterGeneration::loadQuickOrCustom() {
    _quickOrCustom = std::make_unique<QuickOrCustom>(*this, _game, _services);
    _quickOrCustom->init();
}

void CharacterGeneration::loadQuick() {
    _quick = std::make_unique<QuickCharacterGeneration>(*this, _game, _services);
    _quick->init();
}

void CharacterGeneration::loadCustom() {
    _custom = std::make_unique<CustomCharacterGeneration>(*this, _game, _services);
    _custom->init();
}

void CharacterGeneration::loadPortraitSelection() {
    _portraitSelection = std::make_unique<PortraitSelection>(*this, _game, _services);
    _portraitSelection->init();
}

void CharacterGeneration::loadAbilities() {
    _abilities = std::make_unique<CharGenAbilities>(*this, _game, _services);
    _abilities->init();
}

void CharacterGeneration::loadSkills() {
    _charGenSkills = std::make_unique<CharGenSkills>(*this, _game, _services);
    _charGenSkills->init();
}

void CharacterGeneration::loadFeats() {
    _charGenFeats = std::make_unique<CharGenFeats>(*this, _game, _services);
    _charGenFeats->init();
}

void CharacterGeneration::loadPowers() {
    _charGenPowers = std::make_unique<CharGenPowers>(*this, _game, _services);
    _charGenPowers->init();
}

void CharacterGeneration::loadNameEntry() {
    _nameEntry = std::make_unique<NameEntry>(*this, _game, _services);
    _nameEntry->init();
}

void CharacterGeneration::loadLevelUp() {
    _levelUp = std::make_unique<LevelUpMenu>(*this, _game, _services);
    _levelUp->init();
}

void CharacterGeneration::loadInfoBox() {
    _infoBox = std::make_unique<SkillInfoBox>(_game, _services);
    _infoBox->init();
}

bool CharacterGeneration::handle(const input::Event &event) {
    // The box takes all input while it is up.
    if (_infoBox->isVisible()) {
        _infoBox->handle(event);
        return true;
    }
    // Escape acts as the back button of the panel in front; its repeats do
    // nothing.
    if (event.type == input::EventType::KeyDown && event.key.code == input::KeyCode::Escape) {
        if (!event.key.repeat && !escapeCoolingDown()) {
            getSubGUI()->clickControl(_screen == CharGenScreen::Powers ? "BACK_BTN" : "BTN_BACK");
        }
        return true;
    }
    if (getSubGUI()->handle(event)) {
        return true;
    }
    return mainPanelShown() && _gui->handle(event);
}

// Both games ignore Escape for half a second as the class selection of a new
// character opens, not as it is returned to.
static constexpr uint32_t kClassSelectionEscapeCooldownMillis = 500;

bool CharacterGeneration::escapeCoolingDown() const {
    return _screen == CharGenScreen::ClassSelection && _classSelectionShownMillis &&
           _services.system.clock.millis() - *_classSelectionShownMillis < kClassSelectionEscapeCooldownMillis;
}

// The class selection comes before the main panel exists.
bool CharacterGeneration::mainPanelShown() const {
    return _screen != CharGenScreen::ClassSelection;
}

GameGUI *CharacterGeneration::getSubGUI() const {
    switch (_screen) {
    case CharGenScreen::ClassSelection:
        return _classSelection.get();
    case CharGenScreen::QuickOrCustom:
        return _quickOrCustom.get();
    case CharGenScreen::Quick:
        return _quick.get();
    case CharGenScreen::Custom:
        return _custom.get();
    case CharGenScreen::PortraitSelection:
        return _portraitSelection.get();
    case CharGenScreen::Abilities:
        return _abilities.get();
    case CharGenScreen::Skills:
        return _charGenSkills.get();
    case CharGenScreen::Feats:
        return _charGenFeats.get();
    case CharGenScreen::Powers:
        return _charGenPowers.get();
    case CharGenScreen::Name:
        return _nameEntry.get();
    case CharGenScreen::LevelUp:
        return _levelUp.get();
    default:
        throw std::logic_error("Invalid screen: " + std::to_string(static_cast<int>(_screen)));
    }
}

void CharacterGeneration::update(float dt) {
    GameGUI::update(dt);
    _characterIdle.update(dt);
    getSubGUI()->update(dt);
    if (_infoBox->isVisible()) {
        _infoBox->update(dt);
    }
}

void CharacterGeneration::render() {
    if (mainPanelShown()) {
        GameGUI::render();
    }
    getSubGUI()->render();
    if (_infoBox->isVisible()) {
        _infoBox->render();
    }
}

// Coming back from the panel a class opened, the class chosen stays lit.
void CharacterGeneration::openClassSelection() {
    _controls.MODEL_LBL->setVisible(false);
    if (_screen != CharGenScreen::ClassSelection) {
        _classSelection->relightChosenClass();
    }
    changeScreen(CharGenScreen::ClassSelection);
}

void CharacterGeneration::changeScreen(CharGenScreen screen) {
    dropTutorialRequests();
    getSubGUI()->clearSelection();
    _screen = screen;
    getSubGUI()->hoverOnOpening(_game.pointerForOpening());
}

void CharacterGeneration::hoverOnOpening(glm::ivec2 pointer) {
    if (mainPanelShown()) {
        GameGUI::hoverOnOpening(pointer);
    }
    getSubGUI()->hoverOnOpening(pointer);
}

// Opened by a class, the panel starts anew; returned to from a cancelled
// character, it is as it was left.
void CharacterGeneration::openQuickOrCustom() {
    setAttributesVisible(false);
    _controls.MODEL_LBL->setVisible(true);
    _quickOrCustom->open(_screen == CharGenScreen::ClassSelection);
    changeScreen(CharGenScreen::QuickOrCustom);
}

void CharacterGeneration::setAttributesVisible(bool visible) {
    std::vector<Label *> attributesLabels {
        _controls.LBL_VIT.get(),
        _controls.LBL_DEF.get(),
        _controls.STR_AB_LBL.get(),
        _controls.DEX_AB_LBL.get(),
        _controls.CON_AB_LBL.get(),
        _controls.INT_AB_LBL.get(),
        _controls.WIS_AB_LBL.get(),
        _controls.CHA_AB_LBL.get(),
        _controls.NEW_FORT_LBL.get(),
        _controls.NEW_REFL_LBL.get(),
        _controls.NEW_WILL_LBL.get()};
    for (auto &label : attributesLabels) {
        label->setVisible(visible);
    }
}

void CharacterGeneration::startCreation() {
    // A box left up when the screens were last left goes with them.
    _infoBox->hide();
    _type = Type::Quick;
    _character = Character();
    _characterIdle.stop();
    _characterIdle.restartWait(false);
    // The panel shows nothing of an earlier character until a class is
    // picked.
    _controls.LBL_NAME->setTextMessage("");
    _controls.LBL_CLASS->setTextMessage("");
    _controls.PORTRAIT_LBL->setBorderFill(std::shared_ptr<Texture> {});
    setAttributesVisible(false);
    showLevelUpLabels(false);
    _classSelection->setupClassButtons();
    openClassSelection();
    _classSelectionShownMillis = _services.system.clock.millis();
}

void CharacterGeneration::startCustom() {
    _type = Type::Custom;
    showLevelUpLabels(false);
    _custom->setStep(CustomCharacterGeneration::kPortraitStep);
    openSteps();
}

void CharacterGeneration::startQuick() {
    setAttributesVisible(true);
    _type = Type::Quick;
    showLevelUpLabels(false);
    // A quick character is made at once: its class's scores, feats,
    // recommended feats and recommended skills.
    Character character(_character);
    character.attributes = quickCharacterAttributes(
        *_services.game.classes.get(_character.attributes.getEffectiveClass()),
        _services.game.feats, _services.game.skills, _game.isTSL());
    setCharacter(std::move(character));
    _quick->setStep(QuickCharacterGeneration::kPortraitStep);
    openSteps();
}

void CharacterGeneration::startLevelUp(bool forced) {
    _infoBox->hide();
    _type = Type::LevelUp;

    std::shared_ptr<Creature> partyLeader(_game.party().getLeader());

    Character character;
    character.name = partyLeader->name();
    character.appearance = partyLeader->appearance();
    character.portraitId = partyLeader->portraitId();
    character.gender = partyLeader->gender();
    character.attributes = partyLeader->attributes();
    // Every level-up shows the levelled creature afresh, posed and portrayed
    // for its good/evil as it is now.
    setCharacter(std::move(character), true);

    // The level the character is rising to, after its caption when the
    // panel has no separate level caption.
    const std::string level = std::to_string(levelledTotalLevel());
    _controls.LBL_LEVEL_VAL->setTextMessage(_game.isTSL() ? _services.resource.strings.getText(kLevelValueStrRef) + level : level);
    showLevelUpLabels(true);

    // The coming level grants its feats and powers at once when it offers no
    // choice of them, and otherwise when their screens open. The panel
    // names those not held before.
    const std::set<FeatType> featsBefore = _character.attributes.feats();
    const std::set<SpellType> powersBefore = _character.attributes.spells();
    std::vector<FeatType> grantedFeats;
    if (!_levelUp->hasFeatChoices()) {
        grantedFeats = newGrants(addLevelFeats(), featsBefore);
    }
    std::vector<SpellType> grantedPowers;
    if (!_levelUp->hasPowerChoices()) {
        grantedPowers = newGrants(addLevelPowers(), powersBefore);
    }

    // Only a TSL level-up that was not forced can be cancelled.
    _levelUpForced = forced;
    _levelUp->start(_game.isTSL() && !forced);

    openSteps();

    // The level-up panel names the feats and then the powers it granted at
    // once, as it opens; KotOR grants no powers at once.
    std::function<void()> showPowers;
    if (!grantedPowers.empty()) {
        showPowers = [this, grantedPowers]() {
            _infoBox->showPowers(kGrantedPowersStrRef, grantedPowers);
        };
    }
    if (!grantedFeats.empty()) {
        _infoBox->showFeats(kGrantedFeatsStrRef, grantedFeats, std::move(showPowers));
    } else if (showPowers) {
        showPowers();
    }
}

void CharacterGeneration::clearLevelUpStep(LevelUpStep step) {
    const CreatureAttributes &leader = _game.party().getLeader()->attributes();
    CreatureAttributes &attributes = _character.attributes;
    switch (step) {
    case LevelUpStep::Abilities:
        for (Ability ability : kAbilities) {
            attributes.setAbilityScore(ability, leader.getAbilityScore(ability));
        }
        break;
    case LevelUpStep::Skills:
        for (SkillType skill : kSkills) {
            attributes.setSkillRank(skill, leader.getSkillRank(skill));
        }
        attributes.setUnspentSkillPoints(leader.unspentSkillPoints());
        break;
    case LevelUpStep::Feats: {
        // Entering the feats step, the first time or again, takes back the
        // level's granted and chosen feats: a level-up only adds feats, so
        // those the leader does not hold are the level's. The level's first
        // feats screen, normal or (on a bonus-only level) bonus, grants them
        // again when it opens. A level that offers no feat to pick never
        // enters this step, so the feats granted at its start are kept.
        std::vector<FeatType> chosen;
        for (auto feat : attributes.featOrder()) {
            if (!leader.hasFeat(feat)) {
                chosen.push_back(feat);
            }
        }
        for (auto feat : chosen) {
            attributes.removeFeat(feat);
        }
        break;
    }
    case LevelUpStep::Powers: {
        // The powers screen grants the level's powers again when it opens.
        std::vector<SpellType> chosen;
        for (auto power : attributes.spells()) {
            if (!leader.hasSpell(power)) {
                chosen.push_back(power);
            }
        }
        for (auto power : chosen) {
            attributes.removeSpell(power);
        }
        break;
    }
    default:
        break;
    }
}

void CharacterGeneration::openSteps() {
    switch (_type) {
    case Type::LevelUp:
        openLevelUp();
        break;
    case Type::Custom:
        openCustom();
        break;
    default:
        openQuick();
        break;
    }
}

void CharacterGeneration::openQuick() {
    _quick->refreshStep();
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::Quick);
}

void CharacterGeneration::openCustom() {
    _custom->refreshStep();
    // The statistics show once the abilities are chosen.
    setAttributesVisible(_custom->step() > CustomCharacterGeneration::kAbilitiesStep);
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::Custom);
}

void CharacterGeneration::openPortraitSelection() {
    _portraitSelection->updatePortraits();
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::PortraitSelection);
}

void CharacterGeneration::openAbilities() {
    _abilities->reset(_type != Type::LevelUp);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Abilities);
    _game.requestTutorialWindow(kAttributesTutorial);
}

void CharacterGeneration::openSkills() {
    _charGenSkills->reset(_type != Type::LevelUp);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Skills);
    _game.requestTutorialWindow(kSkillsTutorial);
}

void CharacterGeneration::openFeats() {
    // A level-up that gains no normal feats chooses its bonus feats.
    openFeatsScreen(_type == Type::LevelUp && levelGainsNoNormalFeats());
}

void CharacterGeneration::openBonusFeats() {
    openFeatsScreen(true);
}

void CharacterGeneration::openFeatsScreen(bool bonus) {
    std::set<FeatType> originalFeats;
    std::vector<FeatType> grantedFeats;
    if (_type == Type::LevelUp) {
        originalFeats = _character.attributes.feats();
        // A level that offers only bonus feats grants its feats when the
        // bonus screen opens, as the normal screen does.
        if (!bonus || levelGainsNoNormalFeats()) {
            grantedFeats = addLevelFeats();
        }
    } else if (bonus) {
        originalFeats = _character.attributes.feats();
    } else {
        // A new character's feats screen starts from the feats its class
        // grants, taking back any it was given before.
        grantedFeats = regrantCreationFeats(true);
    }
    std::vector<FeatType> listedFeats = newGrants(grantedFeats, originalFeats);
    _charGenFeats->reset(_type == Type::LevelUp, bonus, std::move(originalFeats), std::move(listedFeats));
    // With nothing to choose the screen is accepted unseen, and the step
    // after it follows as when it is accepted.
    if (_charGenFeats->remainingPicks() == 0) {
        changeScreen(CharGenScreen::Feats);
        _charGenFeats->accept();
        return;
    }
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Feats);
    // The feats the screen's grant listed that were not held before are
    // named after the granted feats tutorial; with none, neither shows.
    if (!_charGenFeats->grantedFeats().empty()) {
        showAfterTutorial(kGrantedFeatsTutorial, [this, listed = _charGenFeats->grantedFeats()]() {
            _infoBox->showFeats(kGrantedFeatsStrRef, listed);
        });
    }
}

void CharacterGeneration::openPowers() {
    const std::set<SpellType> knownBefore = _character.attributes.spells();
    std::vector<SpellType> granted;
    if (_type == Type::LevelUp) {
        granted = addLevelPowers();
    }
    _charGenPowers->reset(_type == Type::LevelUp);
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Powers);
    // KotOR shows the powers tutorial on every opening. TSL shows it only
    // when the screen's grant listed powers not known before, ahead of
    // naming them, each once.
    if (!_game.isTSL()) {
        _game.requestTutorialWindow(kPowersTutorial);
        return;
    }
    const std::vector<SpellType> listed = newGrants(granted, knownBefore);
    if (!listed.empty()) {
        showAfterTutorial(kPowersTutorial, [this, listed]() {
            _infoBox->showPowers(kGrantedPowersStrRef, listed);
        });
    }
}

void CharacterGeneration::showAfterTutorial(int tutorial, const std::function<void()> &show) {
    if (!_game.requestTutorialWindow(tutorial, show)) {
        show();
    }
}

void CharacterGeneration::openNameEntry() {
    _nameEntry->reset();
    _controls.MODEL_LBL->setVisible(false);
    changeScreen(CharGenScreen::Name);
}

void CharacterGeneration::openLevelUp() {
    _levelUp->refreshStep();
    _controls.MODEL_LBL->setVisible(true);
    changeScreen(CharGenScreen::LevelUp);
}

void CharacterGeneration::clearPackage() {
    CreatureAttributes &attributes = _character.attributes;
    // Every ability returns to the lowest score.
    for (Ability ability : kAbilities) {
        attributes.setAbilityScore(ability, kMinAbilityScore);
    }
    for (SkillType skill : kSkills) {
        attributes.setSkillRank(skill, 0);
    }
    attributes.setUnspentSkillPoints(0);
    std::vector<SpellType> powers(attributes.spells().begin(), attributes.spells().end());
    for (auto power : powers) {
        attributes.removeSpell(power);
    }
    regrantCreationFeats(false);
    // The panel shows the cleared character, its statistics hidden until
    // its abilities are chosen again.
    setCharacter(Character(_character));
    setAttributesVisible(false);
}

static void removeEveryFeat(CreatureAttributes &attributes) {
    auto held = attributes.featOrder();
    for (auto feat : held) {
        attributes.removeFeat(feat);
    }
}

void CharacterGeneration::clearFeats() {
    removeEveryFeat(_character.attributes);
    // The panel shows the character without its feats.
    setCharacter(Character(_character));
}

std::vector<FeatType> CharacterGeneration::regrantCreationFeats(bool newCharacter) {
    removeEveryFeat(_character.attributes);
    return addCreationFeats(_character.attributes, _services.game.feats, newCharacter);
}

std::vector<FeatType> addCreationFeats(CreatureAttributes &attributes, const IFeats &feats, bool newCharacter) {
    // A new character has no experience.
    return feats.addGrantedFeats(attributes, kNewCharacterRace, 0, kObjectTagPlayer, newCharacter);
}

// A tutorial window a screen asked for, and what it holds back, go with the
// screen when it is left before the window opens.
void CharacterGeneration::dropTutorialRequests() {
    for (int tutorial : {kAttributesTutorial, kSkillsTutorial, kGrantedFeatsTutorial, kPowersTutorial}) {
        _game.cancelTutorialRequest(tutorial);
    }
}

void CharacterGeneration::cancel() {
    if (_type == Type::LevelUp) {
        if (!_levelUp->canCancel()) {
            return;
        }
        dropTutorialRequests();
        _game.closeLevelUp(false);
        releaseCharacterView();
    } else {
        dropTutorialRequests();
        // The class selection's loading music ends with it.
        _game.stopLoadMusic();
        _game.openMainMenu();
        releaseCreationViews();
    }
}

void CharacterGeneration::confirmCancel(std::function<void()> onConfirm) {
    const int strRef = _game.isTSL() ? kTSLCancelConfirmStrRef : kK1CancelConfirmStrRef;
    _game.showConfirmPopup(_services.resource.strings.getText(strRef), std::move(onConfirm));
}

void CharacterGeneration::finish() {
    dropTutorialRequests();
    if (_type == Type::LevelUp) {
        CreatureClass &clazz = *levelledClass().first;
        std::shared_ptr<Creature> partyLeader(_game.party().getLeader());
        partyLeader->applyLevelUp(std::move(_character.attributes), clazz);
        // The player character's new level moves every companion with a
        // creature through its influence.
        if (partyLeader->isPlayerCreated()) {
            _game.party().recomputeCompanionInfluence();
        }
        _game.notifyLevelUpStillAvailable(*partyLeader);
        _game.closeLevelUp(_levelUpForced);
        releaseCharacterView();
        // The module hears of a player character's level-up.
        _game.signalPlayerLevelUp(*partyLeader);
    } else {
        // Character preview objects belong to the pre-playable character-
        // generation runtime. Retire them before publishing the new game.
        _game.retireRuntimeSession();
        releaseCreationViews();

        std::vector<std::shared_ptr<Object>> noObsolete;
        std::shared_ptr<Creature> player;
        _game.replaceRuntimeObjectGraph(
            noObsolete,
            [&]() {
                player = _game.newCreature();
                player->setTag(kObjectTagPlayer);
                player->setPlayerCreated(true);
                // The entered name is the first name.
                player->setFirstAndLastName(
                    resource::LocString(-1, _character.name, _services.resource.strings), resource::LocString());
                player->setGender(_character.gender);
                player->setAppearance(_character.appearance);
                player->setPortraitId(_character.portraitId);
                player->setSoundSet(_character.soundSet);
                player->loadAppearance();
                // A new character moves at the player's pace.
                player->setMovementRate(kPlayerMovementRate);
                player->setFaction(Faction::Player);
                player->setRacialType(kNewCharacterRace);
                player->setGoodEvil(kNewCharacterGoodEvil);
                player->attributes() = _character.attributes;
                player->initializeGeneratedVitality();

                player->setOnHeartbeat("k_hen_heartbt01");
                player->setOnSpawn("k_hen_spawn01");
                player->setOnNotice("k_hen_percept01");
                player->setOnEndRound("k_hen_combend01");
                player->setOnSpellAt("k_def_spellat01");
                player->setOnAttacked("k_hen_attacked01");
                player->setOnDamaged("k_def_damage01");
                player->setOnBlocked("k_def_blocked01");
                player->setOnDialogue("k_hen_dialogue01");
                player->setOnUserDefined("k_def_userdef01");
            },
            []() noexcept {});

        Party &party = _game.party();
        party.reset();
        party.initializeNewGameState();
        party.addMember(kNpcPlayer, player);
        party.setPlayer(player);
        // The canonical PC has to exist before any script hands control to a
        // stand-in, or there is nothing to hand control back to.
        party.setActualPlayer(player);
        // TSL starts the player character's recorded alignment balanced, and
        // records the new character's level before the first module loads, so
        // creatures balanced there freeze it rather than following it later.
        if (_game.isTSL()) {
            _game.setGlobalNumber(kPlayerAlignmentGlobal, kNewCharacterGoodEvil);
            _game.setGlobalNumber(kPlayerLevelGlobal, player->attributes().getAggregateLevel());
            // A finished game is remembered by the configuration and told to
            // every new game.
            _game.tellGameCompleted();
        }

        // Starting the game first fades the menu music out.
        _game.fadeOutMenuMusic();

        std::string moduleName(!_game.isTSL() ? "end_m01aa" : "001ebo");
        // The new game's loading screen plays the module's music; TSL first
        // stops character generation's.
        if (_game.isTSL()) {
            _game.stopLoadMusic();
        }
        _game.setLoadMusicForModule(moduleName);
        _game.loadModule(moduleName);
    }
}

void CharacterGeneration::setCharacter(Character character, bool reloadView) {
    // A new character's clothing follows its class too.
    bool viewChanged = reloadView ||
                       character.appearance != _character.appearance ||
                       character.portraitId != _character.portraitId ||
                       character.attributes.getEffectiveClass() != _character.attributes.getEffectiveClass();

    _character = std::move(character);
    _controls.LBL_NAME->setTextMessage(_character.name);
    if (_type != Type::LevelUp) {
        // The class button keeps the portrait, body and voice chosen.
        _classSelection->keepCharacter(_character);
    }

    if (viewChanged) {
        reloadCharacterModel();
    }

    updateAttributes();
}

void CharacterGeneration::setCharacterName(std::string name) {
    _character.name = std::move(name);
    _controls.LBL_NAME->setTextMessage(_character.name);
}

void CharacterGeneration::reloadCharacterModel() {
    _viewCreature.reset();
    auto &sceneGraph = emptyViewGraph(kSceneCharGen);
    // A level-up shows the levelled creature as the character sheet does, in
    // what it wears and posed for its good/evil; a new character is not in the
    // world yet, and its view poses only the light.
    const auto subject = _type == Type::LevelUp ? _game.party().getLeader() : nullptr;
    auto creature = subject ? newShownCreature(sceneGraph, *subject)
                            : newPreviewCreature(_game, sceneGraph, _character.appearance,
                                                 _character.attributes.getEffectiveClass());
    _viewCreature = creature;
    showCreatureView(*_controls.MODEL_LBL, sceneGraph, *creature,
                     subject ? subject->goodEvil() : creature->goodEvil(), subject ? subject->tag() : std::string(),
                     static_cast<bool>(subject));
    // A new character, when it is a full character, idles.
    if (!subject && creature->modelType() == Creature::ModelType::Character) {
        _characterIdle.start(std::static_pointer_cast<ModelSceneNode>(creature->sceneNode()));
    } else {
        _characterIdle.stop();
    }

    _controls.PORTRAIT_LBL->setBorderFill(characterPortrait(true));
}

void CharacterGeneration::releaseCreationViews() {
    _classSelection->releaseViews();
    _portraitSelection->releaseHeadView();
    releaseCharacterView();
}

void CharacterGeneration::releaseCharacterView() {
    _characterIdle.stop();
    _viewCreature.reset();
    releaseView(*_controls.MODEL_LBL, kSceneCharGen);
}

std::string CharacterGeneration::characterPortrait(bool goodEvilVariant) const {
    // A level-up shows the levelled creature's own portrait.
    if (_type == Type::LevelUp) {
        auto leader = _game.party().getLeader();
        return goodEvilVariant ? leader->portraitResRefForGoodEvil() : leader->basePortraitResRef();
    }
    const auto &rows = _services.game.portraits.portraits();
    const auto &portraitId = _character.portraitId;
    return portraitId && *portraitId >= 0 && *portraitId < static_cast<int>(rows.size())
               ? rows[*portraitId].resRef
               : std::string();
}

// The texture TSL's default clothing shows on a new character of a Jedi class.
static std::optional<int> tslClassClothingTexture(ClassType clazz) {
    switch (clazz) {
    case ClassType::JediGuardian:
        return 1;
    case ClassType::JediSentinel:
        return 2;
    case ClassType::JediConsular:
        return 3;
    default:
        return std::nullopt;
    }
}

std::shared_ptr<Creature> newPreviewCreature(Game &game, ISceneGraph &sceneGraph, int appearance,
                                             ClassType clazz) {
    std::shared_ptr<Creature> creature = game.newPresentationCreature(sceneGraph.name());
    creature->setFacing(-glm::half_pi<float>());
    creature->setAppearance(appearance);
    auto clothing = game.newPresentationItem();
    clothing->loadFromBlueprint(kDefaultClothingTag);
    if (const auto texture = game.isTSL() ? tslClassClothingTexture(clazz) : std::nullopt) {
        clothing->setTextureVariation(*texture);
    }
    creature->equip(InventorySlots::body, clothing);
    creature->loadAppearance();
    creature->updateModelAnimation();
    return creature;
}

void CharacterGeneration::updateAttributes() {
    std::shared_ptr<CreatureClass> clazz(_services.game.classes.get(_character.attributes.getEffectiveClass()));
    _controls.LBL_CLASS->setTextMessage(clazz->name());

    const CreatureAttributes &attributes = _character.attributes;
    int vitality = 0;
    int defense = 0;
    int fortitude = 0;
    int reflex = 0;
    int will = 0;
    if (_type == Type::LevelUp) {
        // A level-up shows what the levelled creature's character sheet will:
        // its own statistics with the coming level and the choices made.
        const LevelUpPreview preview = _game.party().getLeader()->previewLevelUp(levelledAttributes(), clazz->hitdie());
        vitality = preview.maxHitPoints;
        defense = preview.defense;
        fortitude = preview.fortitude;
        reflex = preview.reflex;
        will = preview.will;
    } else {
        // A new character, with no effects or equipment, counts as the made
        // character will: its class's hit die, the Constitution modifier and
        // its vitality feats; its class defense and Dexterity modifier; and
        // its class saves, Conditioning and ability modifiers.
        const auto modifier = [this, &attributes](Ability ability) {
            const int adjustment = _services.game.races.get(kNewCharacterRace).abilityAdjustments[static_cast<size_t>(ability)];
            return getAbilityModifierFromScore(getAbilityScoreFromParts(attributes.getAbilityScore(ability), 0, adjustment));
        };
        const auto hasFeat = [&attributes](FeatType feat) { return attributes.hasFeat(feat); };
        const int hitDie = attributes.classLevels().back().first->hitdie();
        const int constitution = modifier(Ability::Constitution);
        vitality = attributes.getLevelHistoryMaxHitPoints([hitDie](int) { return hitDie; }, constitution, hasFeat);
        defense = kBaseDefense + attributes.getAggregateDefenseBonus(_game.isTSL()) + modifier(Ability::Dexterity);
        const SavingThrows throws = attributes.getAggregateSavingThrows();
        const int conditioning = conditioningSavingThrowBonus(hasFeat);
        const auto save = [conditioning](int classSave, int abilityModifier) {
            return getDerivedSavingThrowBonus(getBaseSavingThrowBonus(classSave, conditioning, 0), abilityModifier, 0);
        };
        fortitude = save(throws.fortitude, constitution);
        reflex = save(throws.reflex, modifier(Ability::Dexterity));
        will = save(throws.will, modifier(Ability::Wisdom));
    }
    // KotOR's level-up shows the vitality and defense over the leader's values
    // before the level, and each save after its value before.
    const bool compared = _type == Type::LevelUp && !_levelUpComparison.empty();
    _controls.LBL_VIT->setTextMessage(compared ? "" : std::to_string(vitality));
    _controls.LBL_DEF->setTextMessage(compared ? "" : std::to_string(defense));
    if (compared) {
        const auto leader = _game.party().getLeader();
        _controls.OLD_VIT_LBL->setTextMessage(std::to_string(leader->maxHitPoints()));
        _controls.NEW_VIT_LBL->setTextMessage(std::to_string(vitality));
        _controls.OLD_DEF_LBL->setTextMessage(std::to_string(leader->getDefense()));
        _controls.NEW_DEF_LBL->setTextMessage(std::to_string(defense));
        _controls.OLD_FORT_LBL->setTextMessage(std::to_string(leader->getSavingThrowBreakdown(SavingThrow::Fortitude).total()));
        _controls.OLD_REFL_LBL->setTextMessage(std::to_string(leader->getSavingThrowBreakdown(SavingThrow::Reflex).total()));
        _controls.OLD_WILL_LBL->setTextMessage(std::to_string(leader->getSavingThrowBreakdown(SavingThrow::Will).total()));
    }
    _controls.NEW_FORT_LBL->setTextMessage(std::to_string(fortitude));
    _controls.NEW_REFL_LBL->setTextMessage(std::to_string(reflex));
    _controls.NEW_WILL_LBL->setTextMessage(std::to_string(will));

    _controls.STR_AB_LBL->setTextMessage(std::to_string(attributes.strength()));
    _controls.DEX_AB_LBL->setTextMessage(std::to_string(attributes.dexterity()));
    _controls.CON_AB_LBL->setTextMessage(std::to_string(attributes.constitution()));
    _controls.INT_AB_LBL->setTextMessage(std::to_string(attributes.intelligence()));
    _controls.WIS_AB_LBL->setTextMessage(std::to_string(attributes.wisdom()));
    _controls.CHA_AB_LBL->setTextMessage(std::to_string(attributes.charisma()));
}

void CharacterGeneration::showLevelUpLabels(bool levelUp) {
    _controls.MAIN_TITLE_LBL->setTextMessage(levelUp ? _services.resource.strings.getText(CharacterGeneration::kLevelUpTitleStrRef) : _creationTitle);
    _controls.LBL_LEVEL_VAL->setVisible(levelUp);
    if (!_game.isTSL()) {
        _controls.LBL_LEVEL->setVisible(levelUp);
    }
    for (auto &label : _levelUpComparison) {
        label->setVisible(levelUp);
    }
}

CreatureAttributes CharacterGeneration::levelledAttributes() const {
    return _character.attributes.withComingLevel();
}

std::pair<CreatureClass *, int> CharacterGeneration::levelledClass() const {
    const auto &[clazz, classLevel] = _character.attributes.classLevels().back();
    return {clazz, classLevel + 1};
}

int CharacterGeneration::levelledTotalLevel() const {
    return _character.attributes.getAggregateLevel() + 1;
}

bool CharacterGeneration::levelGainsNoNormalFeats() const {
    const auto [clazz, classLevel] = levelledClass();
    return clazz->getFeatGain(classLevel) == 0;
}

std::vector<FeatType> CharacterGeneration::addLevelFeats() {
    auto partyLeader = _game.party().getLeader();
    return addLevelGrantedFeats(_character.attributes, _services.game.feats, partyLeader->racialType(), partyLeader->xp(), partyLeader->tag());
}

std::vector<SpellType> CharacterGeneration::addLevelPowers() {
    auto partyLeader = _game.party().getLeader();
    return addLevelGrantedPowers(_character.attributes, _services.game.spells, [&partyLeader](SpellType power, ClassType clazz) {
        return partyLeader->canLearnPower(power, clazz);
    });
}

void CharacterGeneration::acceptScreen() {
    goToNextStep();
    openSteps();
}

// Each accepted screen names the step that follows it, rather than counting
// on from the current one.
void CharacterGeneration::goToNextStep() {
    const CharGenScreen screen {_screen};
    switch (_type) {
    case Type::LevelUp:
        _levelUp->goToNextStep();
        break;
    case Type::Custom:
        switch (screen) {
        case CharGenScreen::PortraitSelection:
            _custom->setStep(CustomCharacterGeneration::kAbilitiesStep);
            break;
        case CharGenScreen::Abilities:
            _custom->setStep(CustomCharacterGeneration::kSkillsStep);
            break;
        case CharGenScreen::Skills:
            _custom->setStep(CustomCharacterGeneration::kFeatsStep);
            break;
        case CharGenScreen::Feats:
            _custom->setStep(CustomCharacterGeneration::kNameStep);
            break;
        case CharGenScreen::Name:
            _custom->setStep(CustomCharacterGeneration::kPlayStep);
            break;
        default:
            break;
        }
        break;
    default:
        switch (screen) {
        case CharGenScreen::PortraitSelection:
            _quick->setStep(QuickCharacterGeneration::kNameStep);
            break;
        case CharGenScreen::Name:
            _quick->setStep(QuickCharacterGeneration::kPlayStep);
            break;
        default:
            break;
        }
        break;
    }
}

} // namespace game

} // namespace reone
