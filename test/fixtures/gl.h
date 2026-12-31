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

#pragma once

#include <algorithm>
#include <vector>

#include <glad/gl.h>

namespace reone {

namespace graphics {

/** A fake driver that keeps what it is given while it lives: vertex attributes, the size of the last buffer, where draws read positions, instances drawn and the size of each. */
struct VertexSetupGL {
    struct Attribute {
        GLuint vertexArray;
        GLuint buffer;
        GLuint location;
        GLint components;
        GLenum type;
        bool integer; /**< the shader takes it as one, as it is */
        GLsizei stride;
        size_t offset;
        GLuint divisor {0};
    };
    inline static std::vector<Attribute> attributes;
    inline static std::vector<Attribute> positionsDrawn; /**< what location 0 was read from by each draw without instances */
    inline static std::vector<GLsizei> instancesDrawn;   /**< by each draw */
    inline static GLsizeiptr lastBufferSize;             /**< in bytes */
    inline static GLsizei lastInstanceSize;              /**< in bytes, of what the last draw read for each instance */

    VertexSetupGL() {
        attributes.clear();
        positionsDrawn.clear();
        instancesDrawn.clear();
        lastBufferSize = 0;
        lastInstanceSize = 0;
        _lastName = _vertexArray = _buffer = 0;
        glad_glGenBuffers = [](GLsizei, GLuint *names) { *names = ++_lastName; };
        glad_glGenVertexArrays = [](GLsizei, GLuint *names) { *names = ++_lastName; };
        glad_glBindVertexArray = [](GLuint name) { _vertexArray = name; };
        glad_glBindBuffer = [](GLenum target, GLuint name) {
            if (target == GL_ARRAY_BUFFER) {
                _buffer = name;
            }
        };
        glad_glBufferData = [](GLenum, GLsizeiptr size, const void *, GLenum) { lastBufferSize = size; };
        glad_glEnableVertexAttribArray = [](GLuint) {};
        glad_glVertexAttribPointer = [](GLuint location, GLint components, GLenum type, GLboolean, GLsizei stride, const void *offset) {
            attributes.push_back({_vertexArray, _buffer, location, components, type, false, stride, reinterpret_cast<size_t>(offset)});
        };
        glad_glVertexAttribIPointer = [](GLuint location, GLint components, GLenum type, GLsizei stride, const void *offset) {
            attributes.push_back({_vertexArray, _buffer, location, components, type, true, stride, reinterpret_cast<size_t>(offset)});
        };
        glad_glVertexAttribDivisor = [](GLuint location, GLuint divisor) {
            for (auto &attribute : attributes) {
                if (attribute.vertexArray == _vertexArray && attribute.location == location) {
                    attribute.divisor = divisor;
                }
            }
        };
        glad_glDrawElements = [](GLenum, GLsizei, GLenum, const void *) {
            // The last pointer given for a location is the one in use.
            const auto positions = std::find_if(attributes.rbegin(), attributes.rend(), [](const auto &attribute) {
                return attribute.vertexArray == _vertexArray && attribute.location == 0;
            });
            if (positions != attributes.rend()) {
                positionsDrawn.push_back(*positions);
            }
        };
        glad_glDrawElementsInstanced = [](GLenum, GLsizei, GLenum, const void *, GLsizei count) {
            instancesDrawn.push_back(count);
            for (const auto &attribute : attributes) {
                if (attribute.vertexArray == _vertexArray && attribute.divisor != 0) {
                    lastInstanceSize = attribute.stride;
                }
            }
        };
        glad_glDeleteVertexArrays = [](GLsizei, const GLuint *) {};
        glad_glDeleteBuffers = [](GLsizei, const GLuint *) {};
    }

    ~VertexSetupGL() {
        glad_glGenBuffers = _genBuffers;
        glad_glGenVertexArrays = _genVertexArrays;
        glad_glBindVertexArray = _bindVertexArray;
        glad_glBindBuffer = _bindBuffer;
        glad_glBufferData = _bufferData;
        glad_glEnableVertexAttribArray = _enableAttribute;
        glad_glVertexAttribPointer = _attributePointer;
        glad_glVertexAttribIPointer = _attributeIPointer;
        glad_glVertexAttribDivisor = _attributeDivisor;
        glad_glDrawElements = _drawElements;
        glad_glDrawElementsInstanced = _drawElementsInstanced;
        glad_glDeleteVertexArrays = _deleteVertexArrays;
        glad_glDeleteBuffers = _deleteBuffers;
    }

private:
    inline static GLuint _lastName;
    inline static GLuint _vertexArray;
    inline static GLuint _buffer;

    decltype(glad_glGenBuffers) _genBuffers {glad_glGenBuffers};
    decltype(glad_glGenVertexArrays) _genVertexArrays {glad_glGenVertexArrays};
    decltype(glad_glBindVertexArray) _bindVertexArray {glad_glBindVertexArray};
    decltype(glad_glBindBuffer) _bindBuffer {glad_glBindBuffer};
    decltype(glad_glBufferData) _bufferData {glad_glBufferData};
    decltype(glad_glEnableVertexAttribArray) _enableAttribute {glad_glEnableVertexAttribArray};
    decltype(glad_glVertexAttribPointer) _attributePointer {glad_glVertexAttribPointer};
    decltype(glad_glVertexAttribIPointer) _attributeIPointer {glad_glVertexAttribIPointer};
    decltype(glad_glVertexAttribDivisor) _attributeDivisor {glad_glVertexAttribDivisor};
    decltype(glad_glDrawElements) _drawElements {glad_glDrawElements};
    decltype(glad_glDrawElementsInstanced) _drawElementsInstanced {glad_glDrawElementsInstanced};
    decltype(glad_glDeleteVertexArrays) _deleteVertexArrays {glad_glDeleteVertexArrays};
    decltype(glad_glDeleteBuffers) _deleteBuffers {glad_glDeleteBuffers};
};

/** A fake driver that takes textures while it lives, and keeps nothing of them. */
struct TextureSetupGL {
    TextureSetupGL() {
        glad_glGenTextures = [](GLsizei, GLuint *names) { *names = 1; };
        glad_glBindTexture = [](GLenum, GLuint) {};
        glad_glTexParameteri = [](GLenum, GLenum, GLint) {};
        glad_glTexParameterf = [](GLenum, GLenum, GLfloat) {};
        glad_glTexParameterfv = [](GLenum, GLenum, const GLfloat *) {};
        glad_glTexImage2D = [](GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *) {};
        glad_glGenerateMipmap = [](GLenum) {};
        glad_glDeleteTextures = [](GLsizei, const GLuint *) {};
    }

    ~TextureSetupGL() {
        glad_glGenTextures = _genTextures;
        glad_glBindTexture = _bindTexture;
        glad_glTexParameteri = _texParameteri;
        glad_glTexParameterf = _texParameterf;
        glad_glTexParameterfv = _texParameterfv;
        glad_glTexImage2D = _texImage2D;
        glad_glGenerateMipmap = _generateMipmap;
        glad_glDeleteTextures = _deleteTextures;
    }

private:
    decltype(glad_glGenTextures) _genTextures {glad_glGenTextures};
    decltype(glad_glBindTexture) _bindTexture {glad_glBindTexture};
    decltype(glad_glTexParameteri) _texParameteri {glad_glTexParameteri};
    decltype(glad_glTexParameterf) _texParameterf {glad_glTexParameterf};
    decltype(glad_glTexParameterfv) _texParameterfv {glad_glTexParameterfv};
    decltype(glad_glTexImage2D) _texImage2D {glad_glTexImage2D};
    decltype(glad_glGenerateMipmap) _generateMipmap {glad_glGenerateMipmap};
    decltype(glad_glDeleteTextures) _deleteTextures {glad_glDeleteTextures};
};

} // namespace graphics

} // namespace reone
