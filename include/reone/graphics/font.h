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

#include "types.h"

namespace reone {

namespace graphics {

class IStatistic;

class Context;
class MeshRegistry;
class ShaderRegistry;
class Texture;
class Uniforms;

class Font {
public:
    Font(
        Context &context,
        MeshRegistry &meshRegistry,
        ShaderRegistry &shaderRegistry,
        IStatistic &statistic,
        Uniforms &uniforms) :
        _context(context),
        _meshRegistry(meshRegistry),
        _shaderRegistry(shaderRegistry),
        _statistic(statistic),
        _uniforms(uniforms) {
    }

    void load(std::shared_ptr<Texture> texture);

    /** @param scale multiplies glyph size and advance, for scaled layouts. */
    void render(
        std::string_view text,
        const glm::vec3 &position,
        const glm::vec3 &color = glm::vec3(1.0f, 1.0f, 1.0f),
        TextGravity align = TextGravity::CenterCenter,
        float scale = 1.0f);

    /**
     * Draws \p text at \p position, placed by \p align against its width
     * (measure), each glyph a glyph advance (glyphAdvance) after the one
     * before.
     *
     * @param scale multiplies glyph size and advance, for scaled layouts
     */
    void render(
        std::string_view text,
        const glm::vec3 &position,
        const glm::vec4 &color,
        TextGravity align = TextGravity::CenterCenter,
        float scale = 1.0f);

    /**
     * Starts a block of lines in \p color. Each line queueLine adds is placed
     * as render places its text, and their glyphs are drawn together,
     * kMaxTextChars to a draw; finishLines draws what is left.
     */
    void beginLines(const glm::vec4 &color);
    /** @param scale multiplies glyph size and advance, for scaled layouts */
    void queueLine(
        std::string_view text,
        const glm::vec3 &position,
        TextGravity align = TextGravity::CenterCenter,
        float scale = 1.0f);
    void finishLines();

    /** The width \p text takes when drawn at \p scale: the sum of its glyph advances. */
    float measure(std::string_view text, float scale = 1.0f) const;

    /**
     * Draws \p text from \p position offset by \p textOffset, which each
     * glyph moves on by its glyph advance, kMaxTextChars glyphs to a draw.
     */
    void renderLine(std::string_view text,
                    const glm::vec3 &position,
                    glm::vec3 &textOffset,
                    float scale = 1.0f);

    float height() const { return _height; }

    /**
     * The height of \p lineCount lines of text measured as one block, in
     * whole pixels: the glyphs' height and the spacing below a line, scaled,
     * over all the lines, rounded once.
     *
     * @param lineCount the number of lines
     * @param scale the scale the text is drawn at
     */
    int blockHeight(int lineCount, float scale) const;

    /**
     * How far each line of drawn text is below the one before, unrounded:
     * the glyphs' height and the spacing below a line, at \p scale.
     */
    float lineAdvance(float scale) const;

    Texture &texture() { return *_texture; }

private:
    struct Glyph {
        glm::vec2 ul {0.0f};
        glm::vec2 lr {0.0f};
        glm::vec2 size {0.0f};
    };

    std::shared_ptr<Texture> _texture;
    float _height {0.0f};
    float _spacingR {0.0f};
    /** The height a line takes unscaled, the spacing below it included. */
    float _lineSpan {0.0f};
    std::vector<Glyph> _glyphs;

    // Services

    Context &_context;
    MeshRegistry &_meshRegistry;
    ShaderRegistry &_shaderRegistry;
    IStatistic &_statistic;
    Uniforms &_uniforms;

    // END Services

    /** A glyph waiting to be drawn: where it goes, its size, and its place in the texture. */
    struct QueuedGlyph {
        glm::vec4 posScale {0.0f};
        glm::vec4 uv {0.0f};
    };

    /** The glyphs waiting to be drawn, at most kMaxTextChars. */
    std::vector<QueuedGlyph> _queuedGlyphs;
    /** The colour of the block of lines begun, until its first glyph takes up the program. */
    std::optional<glm::vec4> _linesColor;

    glm::vec2 getTextOffset(std::string_view text, TextGravity gravity, float scale = 1.0f) const;
    /** Takes up the text program, the font's texture and \p color for the draws that follow. */
    void beginText(const glm::vec4 &color);
    /**
     * Queues the glyphs of \p text from \p position offset by \p textOffset,
     * which each glyph moves on by its glyph advance, drawing the queue
     * whenever it is full.
     */
    void queueGlyphs(std::string_view text, const glm::vec3 &position, glm::vec3 &textOffset, float scale);
    /** Draws the queued glyphs in one draw, and empties the queue. */
    void drawQueuedGlyphs();
    /** How far the pen moves on after drawing \p glyph, unrounded: its width and the spacing after it, at \p scale. */
    float glyphAdvance(const Glyph &glyph, float scale) const;
};

} // namespace graphics

} // namespace reone
