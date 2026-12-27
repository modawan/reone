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

#include "reone/graphics/uniformbuffer.h"

#include "reone/system/checkutil.h"
#include "reone/system/threadutil.h"

namespace reone {

namespace graphics {

/**
 * How much storage the updates of a buffer share before it is given new
 * storage. A block that needs more has storage for one update.
 *
 * On macOS new storage is what an update takes longest over. Elsewhere each
 * update has its own, since sharing needs a map: a driver with a thread of its
 * own, as NVIDIA's and Mesa's may have, has to catch up with it at each one.
 */
#ifdef __APPLE__
static constexpr ptrdiff_t kSharedStorageSize = 256 * 1024;
#else
static constexpr ptrdiff_t kSharedStorageSize = 0;
#endif

void UniformBuffer::init() {
    if (_inited) {
        return;
    }
    checkMainThread();
    checkGreater<ptrdiff_t>("block size", _size, 0);
    GLint alignment = 1;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
    _capacity = _size;
    _stride = (_capacity + alignment - 1) / alignment * alignment;
    _storageSize = std::max<ptrdiff_t>(kSharedStorageSize / _stride, 1) * _stride;
    _offset = 0;
    glGenBuffers(1, &_nameGL);
    glBindBuffer(GL_UNIFORM_BUFFER, _nameGL);
    glBufferData(GL_UNIFORM_BUFFER, _storageSize, nullptr, GL_DYNAMIC_DRAW);
    write();
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    _inited = true;
}

void UniformBuffer::deinit() {
    if (!_inited) {
        return;
    }
    checkMainThread();
    glDeleteBuffers(1, &_nameGL);
    _inited = false;
}

void UniformBuffer::bind(int index) {
    glBindBufferRange(GL_UNIFORM_BUFFER, index, _nameGL, _offset, _capacity);
}

void UniformBuffer::unbind(int index) {
    glBindBufferBase(GL_UNIFORM_BUFFER, index, 0);
}

// The buffer is bound first, so the update goes to it whatever was bound.
void UniformBuffer::refresh() {
    if (_size == 0) {
        return;
    }
    checkLessOrEqual("update size", _size, _capacity);
    glBindBuffer(GL_UNIFORM_BUFFER, _nameGL);
    _offset += _stride;
    if (_offset == _storageSize) {
        glBufferData(GL_UNIFORM_BUFFER, _storageSize, nullptr, GL_DYNAMIC_DRAW);
        _offset = 0;
    }
    write();
}

void UniformBuffer::write() {
#ifdef __APPLE__
    // Nothing has been drawn from this part of the storage since the buffer was
    // given it, so there is nothing to wait for. glBufferSubData would wait here
    // for every draw that reads any of the storage.
    void *place = glMapBufferRange(GL_UNIFORM_BUFFER, _offset, _size, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (place) {
        std::memcpy(place, _data, static_cast<size_t>(_size));
        if (glUnmapBuffer(GL_UNIFORM_BUFFER)) {
            return;
        }
    }
    // The driver would not map it, or lost what was written.
#endif
    glBufferSubData(GL_UNIFORM_BUFFER, _offset, _size, _data);
}

} // namespace graphics

} // namespace reone
