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

#include "../fixtures/engine.h"
#include "../fixtures/itempresentation.h"
#include "reone/game/d20/skill.h"
#include "reone/game/game.h"
#include "reone/game/gui/ingame.h"
#include "reone/game/gui/ingame/abilities.h"
#include "reone/game/gui/ingame/character.h"
#include "reone/gui/di/services.h"

namespace {

// Exercise each real menu's full initialization, using synthetic controls.
// Cover both-present, either one absent, and both-absent K1 layouts.
class K1PartyArrowMenus : public SharedPresentation, public WithParamInterface<std::tuple<bool, bool>> {
protected:
    enum class Menu {
        Character,
        Abilities,
    };

    void checkMenu(Menu type) {
        const auto [hasLeft, hasRight] = GetParam();
        TestEngine engine;
        engine.init();
        ScreenResources guis(options, scene, graphics, resources);
        if (!hasLeft) {
            guis.absent.insert("BTN_CHARLEFT");
        }
        if (!hasRight) {
            guis.absent.insert("BTN_CHARRIGHT");
        }
        gui::GUIServices guiServices(guis);
        auto &base = engine.services();
        game::ServicesView view(base.game, base.movie, audio.services(), graphics.services(),
                                scene.services(), guiServices, base.script, resources.services(), base.system);
        GameOptions gameOptions;
        audio::AudioOptions audioOptions;
        OptionsView optionView(gameOptions, options, audioOptions);
        StubConsole console;
        Game game(GameID::KotOR, {}, optionView, view, console);
        InGameMenu parent(game, view);
        std::shared_ptr<GameGUI> menu;
        if (type == Menu::Character) {
            menu = std::make_shared<CharacterMenu>(game, parent, view);
        } else {
            auto skill = std::make_shared<Skill>();
            skill->name = "Synthetic skill";
            ON_CALL(dynamic_cast<MockSkills &>(view.game.skills), get(_)).WillByDefault(Return(skill));
            menu = std::make_shared<AbilitiesMenu>(game, view);
        }
        menu->init();
        auto screen = guis.screens.at(type == Menu::Character ? "character" : "abilities");
        EXPECT_EQ(hasLeft, screen->findControl("BTN_CHARLEFT") != nullptr);
        EXPECT_EQ(hasRight, screen->findControl("BTN_CHARRIGHT") != nullptr);
        // Initialization must continue past arrow binding to the screen's other work.
        if (type == Menu::Character) {
            EXPECT_EQ(1u, guis.screens.count("scriptselect"));
        } else {
            const auto skills = std::static_pointer_cast<ListBox>(screen->findControl("LB_ABILITY"));
            EXPECT_EQ(kSkills.size(), static_cast<size_t>(skills->getItemCount()));
        }
    }
};

TEST_P(K1PartyArrowMenus, character_initializes_with_optional_party_arrows) {
    checkMenu(Menu::Character);
}

TEST_P(K1PartyArrowMenus, abilities_initializes_with_optional_party_arrows) {
    checkMenu(Menu::Abilities);
}
INSTANTIATE_TEST_SUITE_P(KotorLayouts, K1PartyArrowMenus, Combine(Bool(), Bool()));

} // namespace
