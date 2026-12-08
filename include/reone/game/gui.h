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

#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include "reone/game/di/services.h"
#include "reone/gui/sceneinitializer.h"

#include "presentationgui.h"
#include "rosterbrowse.h"

namespace reone::graphics {
class Model;
}

namespace reone::scene {
class ISceneGraph;
class ModelSceneNode;
} // namespace reone::scene

namespace reone::game {

class Creature;
class Game;

/** Strong gameplay facade for existing screen constructors and subclasses. */
class GameGUI : public PresentationGUI {
public:
    /** Whether the screen has a text box that takes typing now. */
    virtual bool wantsTextInput() const { return false; }

    /**
     * Moves the pointer to the middle of the named control as the screen or
     * panel opens, and returns where it is to go back to as that closes;
     * none when the layout lacks the control.
     */
    std::optional<glm::ivec2> pointAtControl(const std::string &tag);
    /** The middle of the named control on screen; none when the layout lacks it. */
    std::optional<glm::ivec2> screenCentreOf(const std::string &tag) const;

    /**
     * While a modal panel is open it takes every event; Escape, not repeated,
     * closes it with a click, or does what the panel gives it in its place,
     * and its repeats do nothing.
     */
    bool handle(const input::Event &event) override;
    /** The screen, then the modal panel on top. */
    void update(float dt) override;
    /** The screen, then its open modal panels, the first opened lowest. */
    void render() override;
    /** The open modal panels close, the last opened first. */
    void clearSelection() override;
    bool coversInGameMenu() const override { return !_modalPanels.empty(); }

protected:
    /**
     * The screen's safe margin, in screen pixels: panels that keep clear of
     * the screen's edges stay this far in from its left and right sides, and
     * from its top. A panel laid out at its GUI's scale takes the margin at
     * that scale.
     */
    static constexpr int kSafeMarginX = 48;
    static constexpr int kSafeMarginY = 36;
    /** The HUD's canvas, in layout pixels; the panels shown over the HUD are laid out on it too. */
    static constexpr int kHUDCanvasWidth = 800;
    static constexpr int kHUDCanvasHeight = 600;

    Game &_game;
    ServicesView &_services;

    /** No controls, for a title that names none of its own (showOnlyNamedControls). */
    static const std::unordered_set<std::string> kNoTitleControls;

    GameGUI(Game &game, ServicesView &services);

    /**
     * Shows only the controls the panel names: every control of the layout
     * whose tag is in neither \p controls nor \p titleControls is hidden.
     *
     * @param controls the controls the panel names in both titles
     * @param titleControls the controls it names in the current title only
     */
    void showOnlyNamedControls(
        const std::unordered_set<std::string> &controls,
        const std::unordered_set<std::string> &titleControls = kNoTitleControls);

    /**
     * Changes character by a portrait button on an in-game menu, as
     * changeCharacterByPortrait does: control goes to the member at party
     * place \p place.
     * @return whether control moved
     */
    bool changeMenuCharacterByPortrait(int place);

    /**
     * The party key on a screen that browses the roster
     * (changeCharacterOnKey): while the roster is browsed, \p browse shows the
     * next companion; otherwise control passes on through the party.
     * @return whether the screen has another character to show
     */
    bool changeMenuCharacterOnKey(RosterBrowse &browse);

    /**
     * Changes character by an arrow on an in-game menu, as
     * changeCharacterByPortrait does: control goes to the \p count-th member
     * standing after the leader, or before it for a negative count.
     * @return whether control moved
     */
    bool stepMenuCharacter(int count);
    /**
     * Changes character by the party key on an in-game menu, as
     * changeCharacterOnPartyKey does: control goes to the next member
     * standing.
     * @return whether control moved
     */
    bool changeMenuCharacterOnPartyKey();

    /**
     * Binds KotOR's portrait buttons and arrows on such a screen: a button
     * passes its number, 1 or 2, to \p change; an arrow pages \p browse's
     * buttons and shows them while the roster is browsed, and otherwise
     * passes control to the next or previous living member, calling
     * \p changed when it moved. \p left and \p right are none where the
     * screen has no arrows.
     */
    void bindMenuPortraits(RosterBrowse &browse, gui::Control &first, gui::Control &second, OptionalControl left,
                           OptionalControl right, std::function<void(int)> change, std::function<void()> changed);

    /**
     * A portrait button on such a screen (changeCharacterOnButton): while the
     * roster is browsed, \p browse shows the button's companion, when it has
     * one; otherwise control goes to the member the button shows. \p button
     * is the button's number, 1 or 2.
     * @return whether the screen shows its character again: always while the
     *         roster is browsed, else when control passed
     */
    bool changeMenuCharacterByButton(RosterBrowse &browse, int button);

    /**
     * The character such a screen shows: the leader, or the companion
     * \p browse shows. A companion no longer in the game gives way to the
     * leader, and the browse starts over.
     */
    std::shared_ptr<Creature> menuCharacter(RosterBrowse &browse);

    /**
     * Shows the portrait buttons on such a screen: while the roster is
     * browsed, \p browse's buttons, filled from the roster, and its arrows;
     * otherwise a button with the portrait of each member after the leader,
     * and the arrows while there is one.
     */
    void showMenuPortraits(RosterBrowse &browse, gui::Control &first, gui::Control &second, OptionalControl left,
                           OptionalControl right);

    /**
     * A creature for a 3D view on \p sceneGraph that looks as \p shown does:
     * its appearance, its good/evil, the texture variation it shows and a
     * copy of the item on its body, facing the camera.
     */
    std::shared_ptr<Creature> newShownCreature(scene::ISceneGraph &sceneGraph, const Creature &shown) const;

    /**
     * The node of a creature view's light model that the view's camera
     * hangs from: the T3-M4, HK-47 and Zaalbar views' own (TSL's 3C-FD
     * shares T3-M4's), when \p light has it, else the common one.
     *
     * @param tag the tag of the creature shown; empty for a creature not in the world
     */
    std::string viewCameraHook(const graphics::Model &light, const std::string &tag) const;

    /**
     * Poses a creature view by the good/evil \p goodEvil. The creature's
     * animation is pause1 for T3-M4 and HK-47 (and TSL's 3C-FD), else the
     * pose of its side: evil at 40 and below (kDarkSideMaxGoodEvil), good at
     * 60 and above (kLightSideMinGoodEvil) and neutral between; the creature loops it, head included, only when
     * \p play is set. The light model loops good at 100, evil at 0 and
     * between them the alignment step of every five, or, when it has no such
     * animation, the pose of the creature's side.
     *
     * @param tag the tag of the creature shown; empty for a creature not in the world
     */
    void poseView(scene::ModelSceneNode &light, scene::ModelSceneNode &creature, int goodEvil,
                  const std::string &tag, bool play) const;

    /**
     * The creature views' light model, from which a creature shown in a 3D
     * view hangs; null where the game has none, and no creature view is set
     * up.
     */
    std::shared_ptr<graphics::Model> creatureViewLight() const;

    /**
     * Shows \p creature in the 3D view \p view, drawn from \p sceneGraph:
     * the creature hangs from the creature views' light model in the GUI
     * room, posed as poseView poses it; the camera hangs from the light's
     * hook (viewCameraHook), raised along the world's up axis by the
     * creature's camera hook height, and sees as the GUI views do
     * (gui::kGUIViewAngle, between gui::kGUIViewClipNear and
     * gui::kGUIViewClipFar).
     *
     * @param creature the creature shown, its appearance loaded in \p sceneGraph
     * @param goodEvil the good/evil the view is posed for
     * @param tag the tag of the creature the view stands for; empty for a creature not in the world
     * @param play whether the creature plays its pose
     */
    void showCreatureView(gui::Control &view, scene::ISceneGraph &sceneGraph, Creature &creature,
                          int goodEvil, const std::string &tag, bool play) const;

    /**
     * Shows the light model \p light in the 3D view \p view, drawn from
     * \p sceneGraph, in the GUI room (gui::newGUIRoom), turned half round
     * about the up axis. The camera hangs from the light's node
     * \p cameraHook, placed under it by \p cameraTransform and moved along
     * the world's axes by \p cameraWorldOffset, and sees as the GUI views do
     * (gui::kGUIViewAngle, between gui::kGUIViewClipNear and
     * gui::kGUIViewClipFar).
     *
     * @param hang hangs what the view shows from the light model, and poses them, as the scene is built
     */
    void showLightView(gui::Control &view, scene::ISceneGraph &sceneGraph, std::shared_ptr<graphics::Model> light,
                       const std::function<void(scene::ModelSceneNode &)> &hang, const std::string &cameraHook,
                       const glm::mat4 &cameraTransform, const glm::vec3 &cameraWorldOffset) const;

    /**
     * The scene graph \p name made anew, holding nothing an earlier view built
     * in it, for a 3D view to be built again; it keeps the old graph's render
     * pipeline (ISceneGraphs::renew).
     */
    scene::ISceneGraph &newViewGraph(const std::string &name) const;

    /**
     * Drops scene \p sceneName, which the 3D view \p view was built in, and
     * leaves the view showing no scene.
     */
    void releaseView(gui::Control &view, const std::string &sceneName) const;

    /**
     * Fits the camera of the 3D view \p view to the view's extent as it is
     * now, seeing \p angle degrees from top to bottom between
     * gui::kGUIViewClipNear and gui::kGUIViewClipFar. A view that shows no
     * scene is left as it is.
     */
    void fitViewCamera(const gui::Control &view, float angle = gui::kGUIViewAngle) const;

    /**
     * Opens \p panel modally over the screen, above any panel already open:
     * it takes every event until it closes, and hovers what is under the
     * pointer as it opens. \p leave runs as it closes; \p escape, when
     * given, runs for Escape in place of closing it.
     */
    void openModalPanel(std::shared_ptr<gui::IGUI> panel, std::function<void()> leave = {},
                        std::function<void()> escape = {});
    /** The modal panel on top closes: it loses its selection, then its leave runs. Nothing happens with none open. */
    void closeModalPanel();
    bool modalPanelOpen() const { return !_modalPanels.empty(); }
    /** Whether \p panel is the modal panel on top. */
    bool isTopModalPanel(const gui::IGUI &panel) const;
    /** The modal panel on top; none when none is open. */
    gui::IGUI *topModalPanel() const { return _modalPanels.empty() ? nullptr : _modalPanels.back().gui.get(); }

private:
    /** Hands control to the member at party place \p place, as the in-game menus' portrait buttons do. */
    bool takeMenuMember(int place);
    /** How such a screen changes character, with \p browse as KotOR's roster browse. */
    MenuCharacterChange menuCharacterChange(RosterBrowse &browse);

    /** A modal panel open over the screen, and what its closing does. */
    struct ModalPanel {
        std::shared_ptr<gui::IGUI> gui;
        std::function<void()> leave;
        /** What Escape does in place of closing the panel; none to close it. */
        std::function<void()> escape;
    };

    std::vector<ModalPanel> _modalPanels;
};

} // namespace reone::game
