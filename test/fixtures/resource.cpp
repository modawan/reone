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

#include "resource.h"

namespace reone {

namespace resource {

MockGffs::MockGffs() = default;
MockGffs::~MockGffs() = default;

MockResources::MockResources() = default;
MockResources::~MockResources() = default;

MockResourceReplacements::MockResourceReplacements() = default;
MockResourceReplacements::~MockResourceReplacements() = default;

MockStrings::MockStrings() = default;
MockStrings::~MockStrings() = default;

MockTwoDAs::MockTwoDAs() = default;
MockTwoDAs::~MockTwoDAs() = default;

MockScripts::MockScripts() = default;
MockScripts::~MockScripts() = default;

MockMovies::MockMovies() = default;
MockMovies::~MockMovies() = default;

MockAudioClips::MockAudioClips() = default;
MockAudioClips::~MockAudioClips() = default;

MockCursors::MockCursors() = default;
MockCursors::~MockCursors() = default;

MockFonts::MockFonts() = default;
MockFonts::~MockFonts() = default;

MockLips::MockLips() = default;
MockLips::~MockLips() = default;

MockModels::MockModels() = default;
MockModels::~MockModels() = default;

MockTextures::MockTextures() = default;
MockTextures::~MockTextures() = default;

MockWalkmeshes::MockWalkmeshes() = default;
MockWalkmeshes::~MockWalkmeshes() = default;

MockDialogs::MockDialogs() = default;
MockDialogs::~MockDialogs() = default;

MockLayouts::MockLayouts() = default;
MockLayouts::~MockLayouts() = default;

MockPaths::MockPaths() = default;
MockPaths::~MockPaths() = default;

MockSoundSets::MockSoundSets() = default;
MockSoundSets::~MockSoundSets() = default;

MockVisiblities::MockVisiblities() = default;
MockVisiblities::~MockVisiblities() = default;

MockLtrs::MockLtrs() = default;
MockLtrs::~MockLtrs() = default;

MockResourceDirector::MockResourceDirector() {
    ON_CALL(*this, beginModulePreparation(testing::_, testing::_))
        .WillByDefault([this](const std::string &name, std::shared_ptr<const SaveWorkingState> workingState) {
            return IResourceDirector::beginModulePreparation(name, std::move(workingState));
        });
}
MockResourceDirector::~MockResourceDirector() = default;

} // namespace resource

} // namespace reone
