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

#include "reone/game/gui/map.h"

#include <cmath>

#include "reone/game/areamapstate.h"
#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/module.h"
#include "reone/game/object/waypoint.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/imagequad.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/resource/provider/textures.h"

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

static constexpr int kArrowSize = 32;
/** TSL's smaller arrow on the minimap. */
static constexpr int kTSLMinimapArrowSize = 20;
static constexpr int kCompanionSize = 16;
static constexpr int kMapNoteSize = 14;
static constexpr int kSelectedMapNoteSize = 20;

/**
 * The height the minimap shows an area's map at, at the layout's scale. It is
 * the height map images are drawn at, whatever an image's own resolution.
 */
static constexpr float kMinimapMapHeight = 256.0f;

/**
 * The fog blot is drawn several cells wide so that neighbouring blots overlap
 * into continuous cover rather than a grid of dots.
 */
static constexpr float kFogBlotCells = 4.0f;

/** The orange the map marks a companion in. */
static const glm::vec3 kCompanionColor {0.98f, 0.45f, 0.0f};

/** The leader's arrow on the map screen. */
static constexpr char kMapArrowResRef[] = "mm_barrow";

/** The image the map screen shows for an area without a map. */
static constexpr char kStandInMapResRef[] = "lbl_mapm28aa";

Map::Map(Game &game, ServicesView &services) :
    _game(game),
    _services(services) {
    // TSL's minimap has an arrow of its own; its map screen, and both of
    // KotOR's maps, draw the map screen's.
    _minimapArrowResRef = game.isTSL() ? "mm_barrow_p" : kMapArrowResRef;
    _minimapArrowSize = game.isTSL() ? kTSLMinimapArrowSize : kArrowSize;
}

void Map::load(const std::string &area) {
    loadTextures(area);
}

void Map::retireRuntimeSession() {
    _areaTexture.reset();
    _selectedNote.reset();
    _hoveredNote.reset();
}

void Map::loadTextures(const std::string &area) {
    _areaTexture = _services.resource.textures.get(AreaMapState::imageResRef(area), TextureUsage::AreaMap);

    if (!_arrowTexture) {
        _arrowTexture = _services.resource.textures.get(kMapArrowResRef, TextureUsage::GUI);
    }
    if (!_minimapArrowTexture) {
        _minimapArrowTexture = _services.resource.textures.get(_minimapArrowResRef, TextureUsage::GUI);
    }
    if (!_noteTexture) {
        _noteTexture = _services.resource.textures.get("whitetarget", TextureUsage::GUI);
    }
    if (!_companionTexture) {
        _companionTexture = _services.resource.textures.get("lbl_mapcircle", TextureUsage::GUI);
    }
    if (!_fogTexture) {
        _fogTexture = _services.resource.textures.get("blackdot", TextureUsage::GUI);
    }
}

const AreaMapState *Map::mapState() const {
    const AreaMapState &state = _game.module()->area()->mapState();
    return state.isLoaded() ? &state : nullptr;
}

void Map::render(Mode mode, const glm::vec4 &bounds, float scale, float pulsingAlpha) {
    // While the party's map is disabled (TSL), nothing is drawn; the map screen
    // shows static through its own control.
    if (isDisabled()) {
        return;
    }
    // An area without a map shows the stand-in image on the map screen, with
    // nothing over it, and no minimap.
    if (!mapState()) {
        if (mode == Mode::Default) {
            renderStandIn(bounds);
        }
        return;
    }
    if (!isLoaded()) {
        return;
    }
    // The minimap follows the party leader, so without one it shows nothing.
    if (mode == Mode::Minimap && !_game.party().getLeader()) {
        return;
    }
    const glm::vec4 rect(mapRect(mode, bounds, scale));
    _services.graphics.context.withBlendMode(BlendMode::Normal, [&]() {
        renderScissored(bounds, [&]() {
            renderArea(*_areaTexture, rect);
            renderFog(bounds, rect);
            renderNotes(mode, rect, scale);
            renderParty(mode, rect, scale, pulsingAlpha);
        });
    });
}

void Map::renderScissored(const glm::vec4 &bounds, const std::function<void()> &block) {
    const glm::ivec4 clip(bounds[0], bounds[1], bounds[2], bounds[3]);
    const auto &options = _game.options().graphics;
    graphics::withScissorRect(_services.graphics.context, {options.width, options.height}, clip, block, true);
}

glm::vec4 Map::mapRect(Mode mode, const glm::vec4 &bounds, float scale) const {
    if (mode == Mode::Default) {
        // The map screen lays the area's map over its map control.
        return bounds;
    }
    // The minimap shows the map at a fixed size, at the layout's scale, and
    // keeps the party leader under the centre of its frame, on the map or off
    // it.
    auto state = mapState();
    const float height = kMinimapMapHeight * scale;
    const float width = height * state->canvasWidth() / state->canvasHeight();

    const glm::vec2 mapPos(state->toCanvasPosition(glm::vec2(_game.party().getLeader()->position())));
    return glm::vec4(
        bounds[0] + 0.5f * bounds[2] - mapPos.x * width,
        bounds[1] + 0.5f * bounds[3] - mapPos.y * height,
        width,
        height);
}

bool Map::isDisabled() const {
    return _game.isTSL() && _game.party().isMapDisabled();
}

void Map::renderStandIn(const glm::vec4 &bounds) {
    if (!_standInLoaded) {
        _standInTexture = _services.resource.textures.get(kStandInMapResRef, TextureUsage::AreaMap);
        _standInLoaded = true;
    }
    if (!_standInTexture) {
        return;
    }
    _services.graphics.context.withBlendMode(BlendMode::Normal, [&]() {
        renderScissored(bounds, [&]() { renderArea(*_standInTexture, bounds); });
    });
}

void Map::renderArea(graphics::Texture &texture, const glm::vec4 &rect) {
    // The image keeps its own proportions, scaled so its height spans the
    // map. KotOR's images are wider than the map they carry, and the empty
    // strip past the map's right edge falls outside the frame.
    const float width = rect[3] * texture.width() / texture.height();

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect[0], rect[1], 0.0f));
    transform = glm::scale(transform, glm::vec3(width, rect[3], 1.0f));

    // The map is drawn in the blending its texture's TXI asks for.
    drawImageQuad(_services.graphics, texture, transform, glm::vec4(1.0f), ShaderProgramId::mvpTexture);
}

// The blots are drawn together, in one draw while they fit one, each placed
// on whole pixels, its edges rounded.
void Map::renderFog(const glm::vec4 &bounds, const glm::vec4 &rect) {
    auto state = mapState();
    const float cellWidth = rect[2] / state->gridWidth();
    const float cellHeight = rect[3] / state->gridHeight();
    const float blotWidth = cellWidth * kFogBlotCells;
    const float blotHeight = cellHeight * kFogBlotCells;

    _fogQuads.clear();
    for (int gridY = 0; gridY <= state->gridHeight(); ++gridY) {
        for (int gridX = 0; gridX <= state->gridWidth(); ++gridX) {
            if (state->isCellExplored(gridX, gridY)) {
                continue;
            }
            const float centerX = rect[0] + gridX * cellWidth;
            const float centerY = rect[1] + gridY * cellHeight;
            if (centerX + 0.5f * blotWidth < bounds[0] ||
                centerX - 0.5f * blotWidth > bounds[0] + bounds[2] ||
                centerY + 0.5f * blotHeight < bounds[1] ||
                centerY - 0.5f * blotHeight > bounds[1] + bounds[3]) {
                continue;
            }
            const int left = static_cast<int>(std::lround(centerX - 0.5f * blotWidth));
            const int top = static_cast<int>(std::lround(centerY - 0.5f * blotHeight));
            const int right = static_cast<int>(std::lround(centerX + 0.5f * blotWidth));
            const int bottom = static_cast<int>(std::lround(centerY + 0.5f * blotHeight));
            _fogQuads.push_back(ImageQuad {{left, top}, {right - left, bottom - top}});
        }
    }
    if (_fogQuads.empty() || !_fogTexture) {
        return;
    }
    // The blot carries its own colour: a dark centre crossed by the grid
    // lines that neighbouring blots join up into a lattice. It is drawn
    // untinted, and through the plain textured program, so that its soft
    // edge survives being magnified to cell size.
    auto &graphics = _services.graphics;
    drawImages(graphics.context, graphics.uniforms, graphics.shaderRegistry, graphics.meshRegistry, graphics.statistic,
               _fogTexture.get(), _fogQuads, glm::vec4(1.0f), false, 0);
}

// A disabled map shows no notes.
bool Map::isNoteVisible(const Waypoint &waypoint) const {
    if (isDisabled() || !waypoint.hasMapNote() || !waypoint.isMapNoteEnabled()) {
        return false;
    }
    auto state = mapState();
    return state && state->isExplored(glm::vec2(waypoint.position()));
}

std::vector<Map::NoteMarker> Map::noteMarkers(const glm::vec4 &bounds, float scale) const {
    std::vector<NoteMarker> result;
    auto state = mapState();
    if (!state) {
        return result;
    }
    for (auto &object : _game.module()->area()->getObjectsByType(ObjectType::Waypoint)) {
        auto waypoint = std::static_pointer_cast<Waypoint>(object);
        if (!isNoteVisible(*waypoint)) {
            continue;
        }
        auto mapPos = state->toMapPosition(glm::vec2(waypoint->position()));
        if (!mapPos) {
            continue;
        }
        const float size =
            (waypoint == _selectedNote ? kSelectedMapNoteSize : kMapNoteSize) * scale;
        const float centerX = bounds[0] + mapPos->x * bounds[2];
        const float centerY = bounds[1] + mapPos->y * bounds[3];
        result.push_back(
            NoteMarker {
                waypoint,
                glm::vec4(
                    centerX - 0.5f * size,
                    centerY - 0.5f * size,
                    size,
                    size)});
    }
    return result;
}

void Map::renderNotes(Mode mode, const glm::vec4 &rect, float scale) {
    if (mode != Mode::Default) {
        return;
    }
    // The selected note, and a note under the pointer, are lit: KotOR's in
    // yellow over blue, TSL's in its bonus orange over its text green.
    const bool tsl = _game.isTSL();
    const glm::vec3 litColor(tsl ? kTSLColorBonus : kK1ColorYellow);
    const glm::vec3 color(tsl ? kTSLColorNewText : kK1ColorBlue);

    for (const auto &marker : noteMarkers(rect, scale)) {
        const bool lit = marker.waypoint == _selectedNote || marker.waypoint == _hoveredNote;
        renderMarker(
            marker.bounds,
            *_noteTexture,
            glm::vec4(lit ? litColor : color, 1.0f),
            ShaderProgramId::mvpIcon);
    }
}

void Map::renderParty(Mode mode, const glm::vec4 &rect, float scale, float pulsingAlpha) {
    auto state = mapState();
    auto &party = _game.party();

    // The map screen marks where the companions stand; the minimap shows the
    // leader alone. Both carry the leader's arrow.
    for (int index = 1; mode == Mode::Default && index < party.getSize(); ++index) {
        // A place in the party can name no one for a while, and has no marker.
        auto member = party.getMember(index);
        if (!member) {
            continue;
        }
        auto mapPos = state->toMapPosition(glm::vec2(member->position()));
        if (!mapPos) {
            continue;
        }
        const float size = kCompanionSize * scale;
        renderMarker(
            glm::vec4(
                rect[0] + mapPos->x * rect[2] - 0.5f * size,
                rect[1] + mapPos->y * rect[3] - 0.5f * size,
                size,
                size),
            *_companionTexture,
            glm::vec4(kCompanionColor, 1.0f),
            ShaderProgramId::mvpIcon);
    }

    // A party with no leader has no arrow, nor does a game without the
    // arrow's art.
    auto leader = party.getLeader();
    const auto &arrow = mode == Mode::Minimap ? _minimapArrowTexture : _arrowTexture;
    if (!leader || !arrow) {
        return;
    }
    // The minimap keeps the leader under its centre, on the map or off it, and
    // so always shows its arrow; the map screen has none for a leader off the
    // map.
    const glm::vec2 leaderPosition(leader->position());
    const auto mapPos = mode == Mode::Minimap ? std::make_optional(state->toCanvasPosition(leaderPosition))
                                              : state->toMapPosition(leaderPosition);
    if (!mapPos) {
        return;
    }
    const float size = (mode == Mode::Minimap ? _minimapArrowSize : kArrowSize) * scale;
    const glm::vec3 arrowPos(
        rect[0] + mapPos->x * rect[2],
        rect[1] + mapPos->y * rect[3],
        0.0f);

    // The map's angles run counter-clockwise, the GUI's clockwise.
    const float facing = -state->toMapFacing(leader->getFacing());

    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, arrowPos);
    transform = glm::rotate(transform, facing, glm::vec3(0.0f, 0.0f, 1.0f));
    transform = glm::translate(transform, glm::vec3(-0.5f * size, -0.5f * size, 0.0f));
    transform = glm::scale(transform, glm::vec3(size, size, 1.0f));

    // On the map screen the arrow pulses; on the minimap it is steady.
    const float alpha = mode == Mode::Default ? pulsingAlpha : 1.0f;

    drawImageQuad(_services.graphics, *arrow, transform, glm::vec4(1.0f, 1.0f, 1.0f, alpha), ShaderProgramId::mvpIcon);
}

// A marker is drawn in the blending its texture's TXI asks for.
void Map::renderMarker(
    const glm::vec4 &rect,
    graphics::Texture &texture,
    const glm::vec4 &color,
    const char *program) {
    glm::mat4 transform(1.0f);
    transform = glm::translate(transform, glm::vec3(rect[0], rect[1], 0.0f));
    transform = glm::scale(transform, glm::vec3(rect[2], rect[3], 1.0f));

    drawImageQuad(_services.graphics, texture, transform, color, program);
}

} // namespace game

} // namespace reone
