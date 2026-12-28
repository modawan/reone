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

#include "reone/graphics/imagequad.h"
#include "reone/graphics/texture.h"

namespace reone {

namespace game {

struct ServicesView;

class AreaMapState;
class Game;
class Waypoint;

/**
 * Draws the active area's map, the party's place on it, its map notes and the
 * fog over what the party has not explored.
 *
 * The map and its markers are drawn into a control's rect but not by the
 * control, so the owning GUI passes its layout scale in.
 */
class Map {
public:
    enum class Mode {
        Default,
        Minimap
    };

    /** A map note the map draws, and the rect it answers a click in. */
    struct NoteMarker {
        std::shared_ptr<Waypoint> waypoint;
        glm::vec4 bounds {0.0f};
    };

    Map(Game &game, ServicesView &services);

    void load(const std::string &area);

    void retireRuntimeSession();

    /**
     * @param scale the factor the owning GUI draws its layout at.
     * @param pulsingAlpha the owning GUI's pulsing alpha, which the party
     *                     leader's arrow is drawn at on the map screen.
     */
    void render(Mode mode, const glm::vec4 &bounds, float scale, float pulsingAlpha);

    /** Whether there is a map to show: the area carries one and its image loaded. */
    bool isLoaded() const { return _areaTexture && mapState(); }
    /**
     * Whether the party's map is disabled (TSL): neither the map screen nor
     * the minimap draws the map or its notes, and the map screen shows static
     * in its place.
     */
    bool isDisabled() const;

    /** The map notes the map shows, with the rect each one occupies. */
    std::vector<NoteMarker> noteMarkers(const glm::vec4 &bounds, float scale) const;

    void setSelectedNote(std::shared_ptr<Waypoint> waypoint) { _selectedNote = std::move(waypoint); }
    /** The note under the pointer on the map screen, drawn lit; none for no note. */
    const std::shared_ptr<Waypoint> &hoveredNote() const { return _hoveredNote; }
    void setHoveredNote(std::shared_ptr<Waypoint> waypoint) { _hoveredNote = std::move(waypoint); }

    /**
     * Whether the map shows \p waypoint: it carries a note, the note is on,
     * and its place is explored.
     */
    bool isNoteVisible(const Waypoint &waypoint) const;

private:
    Game &_game;
    ServicesView &_services;

    /** The fog's blots of the frame being drawn, kept to be filled again each frame. */
    std::vector<graphics::ImageQuad> _fogQuads;

    std::shared_ptr<graphics::Texture> _areaTexture;
    /** The leader's arrow on the map screen. */
    std::shared_ptr<graphics::Texture> _arrowTexture;
    /** The leader's arrow on the minimap. */
    std::shared_ptr<graphics::Texture> _minimapArrowTexture;
    std::shared_ptr<graphics::Texture> _noteTexture;
    std::shared_ptr<graphics::Texture> _companionTexture;
    std::shared_ptr<graphics::Texture> _fogTexture;
    /** The image the map screen shows for an area without a map, if the game has it. */
    std::shared_ptr<graphics::Texture> _standInTexture;
    bool _standInLoaded {false};

    std::string _minimapArrowResRef;
    /** The size of the leader's arrow on the minimap, before scaling. */
    int _minimapArrowSize {0};
    std::shared_ptr<Waypoint> _selectedNote;
    std::shared_ptr<Waypoint> _hoveredNote;

    void loadTextures(const std::string &area);

    /** The area's map, or none when no area is active or it carries no map. */
    const AreaMapState *mapState() const;

    /** Draws the stand-in image over the map screen's rect, if the game has one. */
    void renderStandIn(const glm::vec4 &bounds);
    /** Draws \p texture keeping its proportions, its height spanning \p rect. */
    void renderArea(graphics::Texture &texture, const glm::vec4 &rect);
    void renderFog(const glm::vec4 &bounds, const glm::vec4 &rect);
    void renderNotes(Mode mode, const glm::vec4 &rect, float scale);
    void renderParty(Mode mode, const glm::vec4 &rect, float scale, float pulsingAlpha);

    /**
     * The rect the area image is drawn into. On the map screen that is the
     * control's rect; the minimap centres the image on the party leader.
     */
    glm::vec4 mapRect(Mode mode, const glm::vec4 &bounds, float scale) const;

    /** Draws \p texture over \p rect, tinted \p color, through \p program. */
    void renderMarker(
        const glm::vec4 &rect,
        graphics::Texture &texture,
        const glm::vec4 &color,
        const char *program);

    void renderScissored(const glm::vec4 &bounds, const std::function<void()> &block);
};

} // namespace game

} // namespace reone
