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

#include "reone/graphics/font.h"

#include <cmath>

#include "reone/graphics/context.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderregistry.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"

namespace reone {

namespace graphics {

// One glyph for each value of a byte.
static constexpr std::size_t kGlyphCount = 256;

void Font::load(std::shared_ptr<Texture> texture) {
    _texture = texture;

    const Texture::Features &features = texture->features();
    _height = features.fontHeight * 100.0f;
    _spacingR = features.spacingR * 100.0f;
    _lineSpan = (features.fontHeight + features.spacingB) * 100.0f;
    // Every byte has a glyph: those past the font's characters, or past the
    // coordinates its TXI gives, are blank.
    const std::size_t charCount = std::min({static_cast<std::size_t>(std::max(features.numChars, 0)),
                                            features.upperLeftCoords.size(),
                                            features.lowerRightCoords.size()});
    _glyphs.clear();
    _glyphs.reserve(std::max(charCount, kGlyphCount));

    float textureAspect = static_cast<float>(texture->width()) / texture->height();

    for (std::size_t i = 0; i < charCount; ++i) {
        glm::vec2 ul(features.upperLeftCoords[i]);
        glm::vec2 lr(features.lowerRightCoords[i]);
        float w = lr.x - ul.x;
        float h = ul.y - lr.y;
        float aspect = h != 0.0f ? (w / h) * textureAspect : 0.0f;

        Glyph glyph;
        glyph.ul = std::move(ul);
        glyph.lr = std::move(lr);
        glyph.size = glm::vec2(aspect * _height, _height);

        _glyphs.push_back(std::move(glyph));
    }
    _glyphs.resize(std::max(charCount, kGlyphCount));
}

void Font::render(std::string_view text, const glm::vec3 &position, const glm::vec3 &color, TextGravity gravity, float scale) {
    render(text, position, glm::vec4(color, 1.0f), gravity, scale);
}

void Font::render(std::string_view text, const glm::vec3 &position, const glm::vec4 &color, TextGravity gravity, float scale) {
    if (text.empty()) {
        return;
    }
    beginText(color);
    glm::vec3 textOffset(getTextOffset(text, gravity, scale), 0.0f);
    queueGlyphs(text, position, textOffset, scale);
    drawQueuedGlyphs();
}

// A block whose lines are all empty takes up no program and draws nothing.
void Font::beginLines(const glm::vec4 &color) {
    _linesColor = color;
}

void Font::queueLine(std::string_view text, const glm::vec3 &position, TextGravity gravity, float scale) {
    if (text.empty()) {
        return;
    }
    if (_linesColor) {
        beginText(*_linesColor);
        _linesColor.reset();
    }
    glm::vec3 textOffset(getTextOffset(text, gravity, scale), 0.0f);
    queueGlyphs(text, position, textOffset, scale);
}

void Font::finishLines() {
    drawQueuedGlyphs();
    _linesColor.reset();
}

void Font::beginText(const glm::vec4 &color) {
    _context.useProgram(_shaderRegistry.get(ShaderProgramId::text));
    _context.bindTexture(*_texture);

    _uniforms.setLocals([&color](auto &locals) {
        locals.reset();
        locals.color = color;
    });
}

glm::vec2 Font::getTextOffset(std::string_view text, TextGravity gravity, float scale) const {
    // Both metrics are in glyph space, so the gravity offset takes the same
    // scale the glyphs are drawn at; otherwise scaled text drifts off its
    // anchor by the difference.
    float w = measure(text, scale);
    float h = _height * scale;

    switch (gravity) {
    case TextGravity::LeftBottom:
        return glm::vec2(-w, 0.0f);
    case TextGravity::LeftCenter:
        return glm::vec2(-w, -0.5f * h);
    case TextGravity::LeftTop:
        return glm::vec2(-w, -h);
    case TextGravity::CenterBottom:
        return glm::vec2(-0.5f * w, 0.0f);
    case TextGravity::CenterTop:
        return glm::vec2(-0.5f * w, -h);
    case TextGravity::RightBottom:
        return glm::vec2(0.0f, 0.0f);
    case TextGravity::RightCenter:
        return glm::vec2(0.0f, -0.5f * h);
    case TextGravity::RightTop:
        return glm::vec2(0.0f, -h);
    case TextGravity::CenterCenter:
    default:
        return glm::vec2(-0.5f * w, -0.5f * h);
    }
};

int Font::blockHeight(int lineCount, float scale) const {
    return static_cast<int>(std::lround(_lineSpan * scale * static_cast<float>(lineCount)));
}

float Font::lineAdvance(float scale) const {
    return _lineSpan * scale;
}

// Text is measured as it is drawn, so that aligned text sits on its anchor
// and wrapped text fills the width it was wrapped to.
float Font::measure(std::string_view text, float scale) const {
    float w = 0.0f;
    for (const char &ch : text) {
        w += glyphAdvance(_glyphs[static_cast<unsigned char>(ch)], scale);
    }
    return w;
}

void Font::renderLine(std::string_view text, const glm::vec3 &position, glm::vec3 &textOffset, float scale) {
    queueGlyphs(text, position, textOffset, scale);
    drawQueuedGlyphs();
}

void Font::queueGlyphs(std::string_view text, const glm::vec3 &position, glm::vec3 &textOffset, float scale) {
    for (const char &ch : text) {
        // The text block holds kMaxTextChars glyphs, so a full queue is drawn
        // before the next glyph joins it.
        if (_queuedGlyphs.size() == static_cast<size_t>(kMaxTextChars)) {
            drawQueuedGlyphs();
        }
        const Glyph &glyph = _glyphs[static_cast<unsigned char>(ch)];

        QueuedGlyph queued;
        queued.posScale = glm::vec4(position.x + textOffset.x,
                                    position.y + textOffset.y,
                                    glyph.size.x * scale,
                                    glyph.size.y * scale);
        queued.uv = glm::vec4(glyph.ul.x, glyph.lr.y, glyph.lr.x - glyph.ul.x, glyph.ul.y - glyph.lr.y);
        _queuedGlyphs.push_back(queued);

        textOffset.x += glyphAdvance(glyph, scale);
    }
}

void Font::drawQueuedGlyphs() {
    if (_queuedGlyphs.empty()) {
        return;
    }
    auto fillGlyphs = [this](TextUniforms &uniforms) {
        for (size_t i = 0; i < _queuedGlyphs.size(); ++i) {
            uniforms.chars[i].posScale = _queuedGlyphs[i].posScale;
            uniforms.chars[i].uv = _queuedGlyphs[i].uv;
        }
    };
    _uniforms.setText(fillGlyphs, static_cast<int>(_queuedGlyphs.size()));
    _meshRegistry.get(MeshName::quad).drawInstanced(_queuedGlyphs.size(), _statistic);
    _queuedGlyphs.clear();
}

float Font::glyphAdvance(const Glyph &glyph, float scale) const {
    return (glyph.size.x + _spacingR) * scale;
}

} // namespace graphics

} // namespace reone
