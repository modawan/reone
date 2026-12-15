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

#include <optional>

#include "reone/gui/control/label.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/model.h"

#include "../character.h"
#include "../gui.h"

#include "idlecycle.h"

#include "chargen/abilities.h"
#include "chargen/classselect.h"
#include "chargen/custom.h"
#include "chargen/feats.h"
#include "chargen/levelup.h"
#include "chargen/nameentry.h"
#include "chargen/panel.h"
#include "chargen/portraitselect.h"
#include "chargen/powers.h"
#include "chargen/quick.h"
#include "chargen/quickorcustom.h"
#include "chargen/skills.h"
#include "skillinfobox.h"

namespace reone {

namespace gui {

class Label;

}

namespace game {

class CreatureClass;
class IFeats;

enum class CharGenScreen {
    ClassSelection,
    QuickOrCustom,
    Quick,
    PortraitSelection,
    Name,
    Custom,
    Abilities,
    Skills,
    Feats,
    Powers,
    LevelUp
};

/**
 * Character creation and level-up: the screens a character is made or
 * levelled up through, and the stats panel they share.
 */
class CharacterGeneration : public GameGUI {
public:
    /** The name entry takes typing. */
    bool wantsTextInput() const override { return _screen == CharGenScreen::Name; }

    /** The titles of the boxes naming the feats and powers granted with a level. */
    static constexpr int kGrantedFeatsStrRef = 42258;
    static constexpr int kGrantedPowersStrRef = 111635;
    /** The lowest ability score a new character can have, and every score's start. */
    static constexpr int kMinAbilityScore = 8;
    /** A new character starts balanced between the light and dark sides. */
    static constexpr int kNewCharacterGoodEvil = 50;
    /** The title the ability, skill and feat screens show during a level-up. */
    static constexpr int kLevelUpTitleStrRef = 1071;
    /** The prefixes of the feat and power screens' select and remove buttons. */
    static constexpr int kSelectStrRef = 38455;
    static constexpr int kRemoveStrRef = 38456;

    enum class Type {
        Quick,
        Custom,
        LevelUp
    };

    CharacterGeneration(Game &game, ServicesView &services);

    bool handle(const input::Event &event) override;
    void update(float dt) override;
    void render() override;
    /** The panel and the screen in front hover what is under the pointer. */
    void hoverOnOpening(glm::ivec2 pointer) override;

    /**
     * Starts creating a new character: the panel returns to its creation
     * state, with no character yet, and opens the class selection with new
     * characters to choose from.
     */
    void startCreation();
    void startQuick();
    void startCustom();
    /**
     * Takes back every choice made for the new character, as abandoning its
     * quick or custom creation, or going back to its abilities step, does:
     * every ability score returns to 8, no skill has ranks or points left,
     * it knows no powers, and its feats are those its class grants at its
     * first level. The panel shows it so, its statistics hidden until its
     * abilities are chosen again.
     */
    void clearPackage();
    /**
     * Takes every feat away from the new character, granting none back, as
     * going back to TSL's skills step does. The feats screen grants its
     * class's feats again when it opens. The panel shows it so.
     */
    void clearFeats();
    /**
     * Start levelling up the controlled creature. Only a TSL level-up that was
     * not forced can be cancelled; a forced one returns to play when finished.
     */
    void startLevelUp(bool forced = false);
    /**
     * Takes back the choices made in a level-up step, as entering it does.
     * The attributes panel keeps what it shows.
     */
    void clearLevelUpStep(LevelUpStep step);

    void finish();
    void cancel();
    /** Ask whether to cancel the character being made; onConfirm runs on Yes. */
    void confirmCancel(std::function<void()> onConfirm);

    void openClassSelection();
    void openNameEntry();
    void openAbilities();
    void openSkills();
    CharGenSkills &skills() { return *_charGenSkills; }
    CharGenFeats &feats() { return *_charGenFeats; }
    CharGenPowers &powers() { return *_charGenPowers; }
    /** The box naming granted or recommended feats and powers over the screens. */
    SkillInfoBox &infoBox() { return *_infoBox; }

    /**
     * Opens the feats screen for the choice of the level's normal feats, or,
     * on a level-up that gains no normal feats, of its bonus feats.
     */
    void openFeats();
    /** Opens the feats screen for the choice of the level's bonus feats. */
    void openBonusFeats();
    void openPowers();
    /**
     * Opens the portrait list anew: it lists the portraits of the character's
     * gender and starts at the character's portrait, or at the first one when
     * the character's is not listed.
     */
    void openPortraitSelection();
    void openQuickOrCustom();
    void openCustom();
    void openSteps();
    /** Shows the level-up panel, entering its current step again. */
    void openLevelUp();

    /**
     * The open screen was accepted: the custom or quick panel moves to the
     * step after that screen's, or a level-up to its next step, and the panel
     * is shown again, entering that step.
     */
    void acceptScreen();

    const Character &character() const { return _character; }
    /**
     * The name of the character's portrait: the new character's
     * portraits.2da row's, none past the table, or the levelled creature's
     * own portrait's.
     *
     * @param goodEvilVariant whether a levelled creature shows the variant of
     *        its good/evil band rather than its base portrait
     */
    std::string characterPortrait(bool goodEvilVariant) const;

    /** The level-up character's attributes with its coming level. */
    CreatureAttributes levelledAttributes() const;
    /**
     * The class the level-up character gains its coming level in, its
     * newest, and its level in that class with the coming level.
     */
    std::pair<CreatureClass *, int> levelledClass() const;
    /** The level-up character's total level with its coming level. */
    int levelledTotalLevel() const;

    /**
     * Makes \p character the one being made or levelled. Its view and
     * portrait are built again when its appearance, portrait or class
     * changes, or when \p reloadView is set.
     */
    void setCharacter(Character character, bool reloadView = false);
    void setCharacterName(std::string name);

    /** The menu music character generation plays: KotOR's own; none in TSL, where the class selection's loading music plays on. */
    const std::string &musicResRef() const {
        return _musicResRef;
    }

private:
    /** The controls the code reads or changes; the panel shows the others by name. */
    struct Controls {
        std::shared_ptr<gui::Label> CHA_AB_LBL;
        std::shared_ptr<gui::Label> CON_AB_LBL;
        std::shared_ptr<gui::Label> DEF_ARROW_LBL;
        std::shared_ptr<gui::Label> DEX_AB_LBL;
        std::shared_ptr<gui::Label> FORT_ARROW_LBL;
        std::shared_ptr<gui::Label> INT_AB_LBL;
        std::shared_ptr<gui::Label> LBL_CLASS;
        std::shared_ptr<gui::Label> LBL_DEF;
        std::shared_ptr<gui::Label> LBL_LEVEL;
        std::shared_ptr<gui::Label> LBL_LEVEL_VAL;
        std::shared_ptr<gui::Label> LBL_NAME;
        std::shared_ptr<gui::Label> LBL_VIT;
        std::shared_ptr<gui::Label> MAIN_TITLE_LBL;
        std::shared_ptr<gui::Label> MODEL_LBL;
        std::shared_ptr<gui::Label> NEW_DEF_LBL;
        std::shared_ptr<gui::Label> NEW_FORT_LBL;
        std::shared_ptr<gui::Label> NEW_LBL;
        std::shared_ptr<gui::Label> NEW_REFL_LBL;
        std::shared_ptr<gui::Label> NEW_VIT_LBL;
        std::shared_ptr<gui::Label> NEW_WILL_LBL;
        std::shared_ptr<gui::Label> OLD_DEF_LBL;
        std::shared_ptr<gui::Label> OLD_FORT_LBL;
        std::shared_ptr<gui::Label> OLD_LBL;
        std::shared_ptr<gui::Label> OLD_REFL_LBL;
        std::shared_ptr<gui::Label> OLD_VIT_LBL;
        std::shared_ptr<gui::Label> OLD_WILL_LBL;
        std::shared_ptr<gui::Label> PORTRAIT_LBL;
        std::shared_ptr<gui::Label> REFL_ARROW_LBL;
        std::shared_ptr<gui::Label> STR_AB_LBL;
        std::shared_ptr<gui::Label> VIT_ARROW_LBL;
        std::shared_ptr<gui::Label> WILL_ARROW_LBL;
        std::shared_ptr<gui::Label> WIS_AB_LBL;
    };

    Controls _controls;

    std::string _musicResRef;

    CharGenScreen _screen {CharGenScreen::ClassSelection};
    Type _type {Type::Quick};
    Character _character;
    /** How the new character the panel shows idles. */
    IdleCycle _characterIdle {newCharacterIdle()};
    /**
     * The creature the panel's view shows, kept while the view shows its
     * model, which tells it of its animations' events.
     */
    std::shared_ptr<Creature> _viewCreature;
    /** Whether the level-up was forced, which returns to play when finished. */
    bool _levelUpForced {false};
    /** The panel's title as the layout gives it, which creation shows. */
    std::string _creationTitle;
    /** KotOR's labels that set a level-up's statistics beside their values before the level. */
    std::vector<std::shared_ptr<gui::Label>> _levelUpComparison;

    // Sub GUI

    std::unique_ptr<ClassSelection> _classSelection;
    std::unique_ptr<QuickOrCustom> _quickOrCustom;
    std::unique_ptr<QuickCharacterGeneration> _quick;
    std::unique_ptr<CustomCharacterGeneration> _custom;
    std::unique_ptr<PortraitSelection> _portraitSelection;
    std::unique_ptr<CharGenAbilities> _abilities;
    std::unique_ptr<CharGenSkills> _charGenSkills;
    std::unique_ptr<CharGenFeats> _charGenFeats;
    std::unique_ptr<CharGenPowers> _charGenPowers;
    std::unique_ptr<NameEntry> _nameEntry;
    std::unique_ptr<LevelUpMenu> _levelUp;
    std::unique_ptr<SkillInfoBox> _infoBox;

    // END Sub GUI

    /** When a new character creation showed the class selection, on the system clock. */
    std::optional<uint32_t> _classSelectionShownMillis;

    void onGUILoaded() override;

    void bindControls() {
        _controls.CHA_AB_LBL = findControl<gui::Label>("CHA_AB_LBL");
        _controls.CON_AB_LBL = findControl<gui::Label>("CON_AB_LBL");
        _controls.DEF_ARROW_LBL = findControl<gui::Label>("DEF_ARROW_LBL");
        _controls.DEX_AB_LBL = findControl<gui::Label>("DEX_AB_LBL");
        _controls.FORT_ARROW_LBL = findControl<gui::Label>("FORT_ARROW_LBL");
        _controls.INT_AB_LBL = findControl<gui::Label>("INT_AB_LBL");
        _controls.LBL_CLASS = findControl<gui::Label>("LBL_CLASS");
        _controls.LBL_DEF = findControl<gui::Label>("LBL_DEF");
        _controls.LBL_LEVEL = findControl<gui::Label>("LBL_LEVEL");
        _controls.LBL_LEVEL_VAL = findControl<gui::Label>("LBL_LEVEL_VAL");
        _controls.LBL_NAME = findControl<gui::Label>("LBL_NAME");
        _controls.LBL_VIT = findControl<gui::Label>("LBL_VIT");
        _controls.MAIN_TITLE_LBL = findControl<gui::Label>("MAIN_TITLE_LBL");
        _controls.MODEL_LBL = findControl<gui::Label>("MODEL_LBL");
        _controls.NEW_DEF_LBL = findControl<gui::Label>("NEW_DEF_LBL");
        _controls.NEW_FORT_LBL = findControl<gui::Label>("NEW_FORT_LBL");
        _controls.NEW_LBL = findControl<gui::Label>("NEW_LBL");
        _controls.NEW_REFL_LBL = findControl<gui::Label>("NEW_REFL_LBL");
        _controls.NEW_VIT_LBL = findControl<gui::Label>("NEW_VIT_LBL");
        _controls.NEW_WILL_LBL = findControl<gui::Label>("NEW_WILL_LBL");
        _controls.OLD_DEF_LBL = findControl<gui::Label>("OLD_DEF_LBL");
        _controls.OLD_FORT_LBL = findControl<gui::Label>("OLD_FORT_LBL");
        _controls.OLD_LBL = findControl<gui::Label>("OLD_LBL");
        _controls.OLD_REFL_LBL = findControl<gui::Label>("OLD_REFL_LBL");
        _controls.OLD_VIT_LBL = findControl<gui::Label>("OLD_VIT_LBL");
        _controls.OLD_WILL_LBL = findControl<gui::Label>("OLD_WILL_LBL");
        _controls.PORTRAIT_LBL = findControl<gui::Label>("PORTRAIT_LBL");
        _controls.REFL_ARROW_LBL = findControl<gui::Label>("REFL_ARROW_LBL");
        _controls.STR_AB_LBL = findControl<gui::Label>("STR_AB_LBL");
        _controls.VIT_ARROW_LBL = findControl<gui::Label>("VIT_ARROW_LBL");
        _controls.WILL_ARROW_LBL = findControl<gui::Label>("WILL_ARROW_LBL");
        _controls.WIS_AB_LBL = findControl<gui::Label>("WIS_AB_LBL");
    }

    void reloadCharacterModel();
    void updateAttributes();
    /** Whether the level-up character's coming level gains no normal feats, only bonus feats if any. */
    bool levelGainsNoNormalFeats() const;
    /**
     * Drops the class, portrait and panel views' scenes, as character
     * creation ends; the next new character builds them again.
     */
    void releaseCreationViews();
    /**
     * Drops the panel's view scene, as character creation or a level-up ends;
     * the next one builds it again.
     */
    void releaseCharacterView();
    /**
     * Takes back the new character's feats and gives it those its class
     * grants at its first level; \p newCharacter adds the player-character
     * feats and War Veteran a new character starts with.
     *
     * @return the feats the grant lists as granted
     */
    std::vector<FeatType> regrantCreationFeats(bool newCharacter);
    /**
     * Shows the level-up panel's title, its level labels and, in KotOR, the
     * statistics beside their values before the level; or the creation
     * panel's title without them.
     */
    void showLevelUpLabels(bool levelUp);
    /**
     * Gives the level-up character the feats its coming level grants.
     *
     * @return the feats the grant lists as granted
     */
    std::vector<FeatType> addLevelFeats();
    /**
     * Gives the level-up character the powers its coming level grants.
     *
     * @return the powers the grant lists as granted
     */
    std::vector<SpellType> addLevelPowers();
    /**
     * Shows what a tutorial window holds back once it is dismissed, or at
     * once when the window does not open.
     */
    void showAfterTutorial(int tutorial, const std::function<void()> &show);
    /** Shows the screen, dropping the tutorial windows the screen left asked for. */
    void changeScreen(CharGenScreen screen);
    /** Drops the screens' tutorial windows asked for but not yet open. */
    void dropTutorialRequests();
    /** Shows the quick panel, entering its current step again. */
    void openQuick();
    /** Makes the step after the accepted screen's the panel's current one (acceptScreen). */
    void goToNextStep();
    /**
     * Opens the feats screen. The choice of normal feats first grants the
     * level's feats; with nothing to choose, the screen accepts at once.
     */
    void openFeatsScreen(bool bonus);

    GameGUI *getSubGUI() const;
    /** Whether the main panel is shown behind the panel in front: it is not during the class selection. */
    bool mainPanelShown() const;
    /** Whether Escape is still ignored as the class selection opens. */
    bool escapeCoolingDown() const;

    void setAttributesVisible(bool visible);

    // Loading

    void loadClassSelection();
    void loadQuickOrCustom();
    void loadQuick();
    void loadPortraitSelection();
    void loadNameEntry();
    void loadCustom();
    void loadAbilities();
    void loadSkills();
    void loadFeats();
    void loadPowers();
    void loadLevelUp();
    void loadInfoBox();

    // END Loading
};

/**
 * A new character a character generation view shows on \p sceneGraph: the
 * appearance in the default clothing, facing the camera. On TSL a character
 * of \p clazz wears it in its class's texture: the first for a Jedi
 * Guardian, the second for a Jedi Sentinel, the third for a Jedi Consular.
 */
std::shared_ptr<Creature> newPreviewCreature(Game &game, scene::ISceneGraph &sceneGraph, int appearance,
                                             ClassType clazz);

/** The race of every new character. */
constexpr RacialType kNewCharacterRace = RacialType::Human;

/**
 * Gives a new character, a player character of kNewCharacterRace, the
 * feats its class grants at its first level; \p newCharacter adds the
 * player-character feats and War Veteran a new character starts with.
 *
 * @return the feats the grant lists as granted
 */
std::vector<FeatType> addCreationFeats(CreatureAttributes &attributes, const IFeats &feats, bool newCharacter);

} // namespace game

} // namespace reone
