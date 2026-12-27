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

namespace reone {

namespace graphics {

/**
 * A block of uniform values that changes between draws.
 *
 * Each update is written past the ones that draws already issued read from, so
 * it waits for no draw. Once the storage is full the buffer is given new
 * storage, and the driver keeps the old for as long as a draw needs it.
 */
class UniformBuffer : boost::noncopyable {
public:
    ~UniformBuffer() { deinit(); }

    /** Makes the buffer for a block of the size last set, which can't be zero. */
    void init();
    void deinit();

    /** Binds the values as last updated. An update has to be bound after it to be seen. */
    void bind(int index);
    void unbind(int index);

    void refresh();

    /** An update can write less than the block, or nothing, but not more. */
    void setData(const void *data, ptrdiff_t size, bool refresh = true) {
        _data = data;
        _size = size;

        if (refresh) {
            this->refresh();
        }
    }

    uint32_t nameGL() const {
        return _nameGL;
    }

private:
    bool _inited {false};
    const void *_data {nullptr};
    ptrdiff_t _size {0};
    /** The size of the block, which is what is bound, however little of it an update writes. */
    ptrdiff_t _capacity {0};
    /** From one update's place to the next: the block's size, aligned as the driver asks. */
    ptrdiff_t _stride {0};
    ptrdiff_t _storageSize {0};
    /** Where the last update was written. */
    ptrdiff_t _offset {0};

    // OpenGL

    uint32_t _nameGL {0};

    // END OpenGL

    void write();
};

} // namespace graphics

} // namespace reone
