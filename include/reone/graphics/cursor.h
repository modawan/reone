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

struct SDL_Cursor;

namespace reone {

namespace graphics {

class IStatistic;

class Context;
class MeshRegistry;
class ShaderRegistry;
class Texture;
class Uniforms;

class Cursor : boost::noncopyable {
public:
    Cursor(
        std::shared_ptr<Texture> up,
        std::shared_ptr<Texture> down,
        Context &context,
        MeshRegistry &meshRegistry,
        ShaderRegistry &shaderRegistry,
        Uniforms &uniforms,
        IStatistic &statistic) :
        _up(std::move(up)),
        _down(std::move(down)),
        _context(context),
        _meshRegistry(meshRegistry),
        _shaderRegistry(shaderRegistry),
        _uniforms(uniforms),
        _statistic(statistic) {
    }

    ~Cursor();

    void render(float scale);

    /**
     * Shows the cursor as the system's own cursor instead of drawing it, so
     * that it moves with the mouse however long a frame takes: its image,
     * pressed or not, at \p scale window units per texture pixel across and
     * down, with a copy \p density times as large for a high-density
     * display, its click point at its top left corner. Once shown, it
     * changes image when it is pressed or released, without waiting for the
     * cursor to be drawn.
     *
     * @return whether the system cursor shows the image; if it cannot, or
     *         the image would be larger than 256 pixels a side, the cursor
     *         is to be drawn
     */
    bool showAsSystemCursor(glm::vec2 scale, float density);
    /**
     * The system cursor no longer shows the cursor's image: a press or
     * release leaves it as it is until the cursor is shown again.
     */
    void leaveSystemCursor() { _systemShown = false; }

    void setPosition(glm::ivec2 position) { _position = std::move(position); }
    void setPressed(bool pressed);

private:
    std::shared_ptr<Texture> _up;
    std::shared_ptr<Texture> _down;

    glm::ivec2 _position {0};
    bool _pressed {false};

    /** The system cursors of the two images, made at the scale and density last asked for. */
    SDL_Cursor *_systemUp {nullptr};
    SDL_Cursor *_systemDown {nullptr};
    glm::vec2 _systemScale {0.0f};
    float _systemDensity {0.0f};
    /** Whether the system cursor shows this cursor's image. */
    bool _systemShown {false};

    // Services

    Context &_context;
    MeshRegistry &_meshRegistry;
    ShaderRegistry &_shaderRegistry;
    Uniforms &_uniforms;
    IStatistic &_statistic;

    // END Services

    void releaseSystemCursors();
    void selectSystemCursor();
};

/** The system cursor shows the system's own default image. */
void showDefaultSystemCursor();

} // namespace graphics

} // namespace reone
