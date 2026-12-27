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

#include <gtest/gtest.h>

#include "reone/graphics/context.h"
#include "reone/graphics/uniformbuffer.h"
#include "reone/graphics/uniforms.h"
#include "reone/system/exception/validation.h"
#include "reone/system/threadutil.h"

using namespace reone;
using namespace reone::graphics;

namespace {

constexpr GLint kAlignment = 256;

/** A fake driver that keeps every storage a buffer was ever given, as one with draws still to do would. */
struct UniformBufferGL {
    struct Range {
        size_t storage;
        GLintptr offset;
        GLsizeiptr size;
    };
    inline static std::vector<std::vector<char>> storages;
    inline static std::map<GLuint, Range> bound; /**< by binding point */
    inline static Range written;
    inline static bool mapFails;
    inline static bool unmapFails;

    UniformBufferGL() {
        markMainThread(); // GL objects are made on the main thread
        storages.clear();
        bound.clear();
        written = {};
        mapFails = unmapFails = false;
        _storageOf.clear();
        _buffer = _lastName = 0;
        glad_glGetIntegerv = [](GLenum, GLint *value) { *value = kAlignment; };
        glad_glGenBuffers = [](GLsizei, GLuint *name) { *name = ++_lastName; };
        glad_glDeleteBuffers = [](GLsizei, const GLuint *) {};
        glad_glBindBuffer = [](GLenum, GLuint name) { _buffer = name; };
        glad_glBufferData = [](GLenum, GLsizeiptr size, const void *, GLenum) {
            _storageOf[_buffer] = storages.size();
            storages.emplace_back(size);
        };
        glad_glBufferSubData = [](GLenum, GLintptr offset, GLsizeiptr size, const void *data) { std::memcpy(write(offset, size), data, size); };
        glad_glMapBufferRange = [](GLenum, GLintptr offset, GLsizeiptr size, GLbitfield) -> void * { return mapFails ? nullptr : write(offset, size); };
        glad_glUnmapBuffer = [](GLenum) -> GLboolean {
            if (unmapFails) {
                std::memset(write(written.offset, written.size), 0, written.size);
            }
            return !unmapFails;
        };
        glad_glBindBufferRange = [](GLenum, GLuint index, GLuint name, GLintptr offset, GLsizeiptr size) {
            bound[index] = {_storageOf.at(name), offset, size};
        };
    }

    ~UniformBufferGL() {
        glad_glGetIntegerv = _getIntegerv;
        glad_glGenBuffers = _genBuffers;
        glad_glDeleteBuffers = _deleteBuffers;
        glad_glBindBuffer = _bindBuffer;
        glad_glBufferData = _bufferData;
        glad_glBufferSubData = _bufferSubData;
        glad_glMapBufferRange = _mapBufferRange;
        glad_glUnmapBuffer = _unmapBuffer;
        glad_glBindBufferRange = _bindBufferRange;
    }

    static int valueAt(const Range &range) {
        int value;
        std::memcpy(&value, storages.at(range.storage).data() + range.offset, sizeof(value));
        return value;
    }

private:
    inline static std::map<GLuint, size_t> _storageOf; /**< by buffer */
    inline static GLuint _buffer;
    inline static GLuint _lastName;

    static char *write(GLintptr offset, GLsizeiptr size) {
        written = {_storageOf.at(_buffer), offset, size};
        return storages.at(written.storage).data() + offset;
    }

    decltype(glad_glGetIntegerv) _getIntegerv {glad_glGetIntegerv};
    decltype(glad_glGenBuffers) _genBuffers {glad_glGenBuffers};
    decltype(glad_glDeleteBuffers) _deleteBuffers {glad_glDeleteBuffers};
    decltype(glad_glBindBuffer) _bindBuffer {glad_glBindBuffer};
    decltype(glad_glBufferData) _bufferData {glad_glBufferData};
    decltype(glad_glBufferSubData) _bufferSubData {glad_glBufferSubData};
    decltype(glad_glMapBufferRange) _mapBufferRange {glad_glMapBufferRange};
    decltype(glad_glUnmapBuffer) _unmapBuffer {glad_glUnmapBuffer};
    decltype(glad_glBindBufferRange) _bindBufferRange {glad_glBindBufferRange};
};

struct Block {
    int value {0};
    char rest[396] {};
};

} // namespace

TEST(UniformBuffer, should_leave_the_values_of_every_draw_as_they_were_when_it_was_issued) {
    // given
    UniformBufferGL gl;
    Block block;
    UniformBuffer buffer;
    buffer.setData(&block, sizeof(block), false);
    buffer.init();

    // when there are updates for several storages, each drawn with
    std::vector<UniformBufferGL::Range> draws;
    for (block.value = 1; block.value <= 2000; ++block.value) {
        buffer.setData(&block, sizeof(block));
        buffer.bind(0);
        draws.push_back(gl.bound[0]);
    }

    // then
    for (int i = 0; i < 2000; ++i) {
        ASSERT_EQ(gl.valueAt(draws[i]), i + 1);
        ASSERT_EQ(draws[i].offset % kAlignment, 0);
        ASSERT_EQ(draws[i].size, sizeof(block));
    }
#ifdef __APPLE__
    EXPECT_EQ(gl.storages.size(), 4) << "512 updates share a storage of 256 KB";
#else
    EXPECT_EQ(gl.storages.size(), 2001) << "each update has storage of its own";
#endif
}

TEST(UniformBuffer, should_write_only_what_is_given_of_a_block_and_bind_all_of_it) {
    // given
    UniformBufferGL gl;
    Block block;
    UniformBuffer buffer;
    buffer.setData(&block, sizeof(block), false);
    buffer.init();

    // when
    buffer.setData(&block, 16);
    buffer.bind(0);

    // then
    EXPECT_EQ(gl.written.size, 16);
    EXPECT_EQ(gl.bound[0].size, sizeof(block));
}

TEST(UniformBuffer, should_not_be_made_for_a_block_of_no_size) {
    // given
    UniformBufferGL gl;
    Block block;
    UniformBuffer buffer;
    buffer.setData(&block, 0, false);

    // when, then
    EXPECT_THROW(buffer.init(), ValidationException);
    EXPECT_EQ(buffer.nameGL(), 0);
    EXPECT_TRUE(gl.storages.empty());
}

TEST(UniformBuffer, should_keep_its_values_when_an_update_is_empty_or_larger_than_the_block) {
    // given
    UniformBufferGL gl;
    Block block;
    UniformBuffer buffer;
    buffer.setData(&block, sizeof(block), false);
    buffer.init();
    block.value = 1;
    buffer.setData(&block, sizeof(block));
    const auto storages = gl.storages;
    const std::vector<char> larger(sizeof(block) + 1, 2);

    // when
    buffer.setData(larger.data(), 0);
    EXPECT_THROW(buffer.setData(larger.data(), larger.size()), ValidationException);
    buffer.bind(0);

    // then
    EXPECT_EQ(gl.valueAt(gl.bound[0]), 1);
    EXPECT_EQ(gl.storages, storages) << "nothing is written";
}

#ifdef __APPLE__
TEST(UniformBuffer, should_write_an_update_again_that_the_driver_would_not_map_or_lost) {
    // given
    UniformBufferGL gl;
    Block block;
    UniformBuffer buffer;
    buffer.setData(&block, sizeof(block), false);
    buffer.init();

    // when
    gl.mapFails = true;
    block.value = 1;
    buffer.setData(&block, sizeof(block));
    buffer.bind(0);
    const auto unmapped = gl.bound[0];
    gl.mapFails = false;
    gl.unmapFails = true;
    block.value = 2;
    buffer.setData(&block, sizeof(block));
    buffer.bind(0);

    // then
    EXPECT_EQ(gl.valueAt(unmapped), 1);
    EXPECT_EQ(gl.valueAt(gl.bound[0]), 2);
}
#endif

TEST(Uniforms, should_bind_each_block_to_the_values_it_was_last_set_to) {
    // given
    UniformBufferGL gl;
    GraphicsOptions options;
    Context context(options);
    Uniforms uniforms(context);
    uniforms.init();
    int value = 0;
    const auto set = [&value](auto &block) { std::memcpy(static_cast<void *>(&block), &value, sizeof(value)); };
    const std::map<int, std::function<void()>> setters {
        {UniformBlockBindingPoints::globals, [&]() { uniforms.setGlobals(set); }},
        {UniformBlockBindingPoints::locals, [&]() { uniforms.setLocals(set); }},
        {UniformBlockBindingPoints::bones, [&]() { uniforms.setBones(set); }},
        {UniformBlockBindingPoints::dangly, [&]() { uniforms.setDangly({glm::vec4(glm::intBitsToFloat(value))}); }},
        {UniformBlockBindingPoints::particles, [&]() { uniforms.setParticles(set); }},
        {UniformBlockBindingPoints::grass, [&]() { uniforms.setGrass(set); }},
        {UniformBlockBindingPoints::walkmesh, [&]() { uniforms.setWalkmesh(set); }},
        {UniformBlockBindingPoints::text, [&]() { uniforms.setText(set, 1); }},
        {UniformBlockBindingPoints::screenEffect, [&]() { uniforms.setScreenEffect(set); }}};

    // when each is set, and then each again
    for (int round = 0; round < 2; ++round) {
        for (const auto &[index, setter] : setters) {
            value = 100 * round + index + 1;
            setter();
        }
    }

    // then
    for (const auto &[index, setter] : setters) {
        EXPECT_EQ(gl.valueAt(gl.bound.at(index)), 100 + index + 1) << "binding point " << index;
    }
}
