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

#include "reone/system/exception/fileread.h"
#include "reone/system/stream/filereader.h"
#include "reone/system/stream/memoryinput.h"

namespace reone {

namespace resource {

/**
 * An archive's bytes: a file or a buffer. Reads by offset are safe from any
 * number of threads at once; a stream from openStream has a position of its
 * own, for parsing the archive's tables.
 */
class Storage {
public:
    Storage(const std::filesystem::path &path) :
        _file(std::make_unique<FileReader>(path)) {}
    Storage(ByteBuffer buffer) :
        _buffer(std::move(buffer)) {}

    uint64_t length() const {
        return _file ? _file->size() : _buffer.size();
    }

    /** @throws FileReadException when the storage holds fewer bytes from offset */
    void readAt(uint64_t offset, char *buf, size_t size) const {
        if (_file) {
            _file->readAt(offset, buf, size);
            return;
        }
        if (offset > _buffer.size() || size > _buffer.size() - offset) {
            throw FileReadException("Cannot read " + std::to_string(size) + " bytes at " +
                                    std::to_string(offset) + " from an archive held in memory: it holds " +
                                    std::to_string(_buffer.size()));
        }
        if (size > 0) {
            std::memcpy(buf, _buffer.data() + offset, size);
        }
    }

    std::unique_ptr<IInputStream> openStream() const {
        if (_file) {
            return std::make_unique<FileReaderStream>(*_file);
        }
        // The stream takes a plain pointer but only ever reads through it.
        return std::make_unique<MemoryInputStream>(const_cast<char *>(_buffer.data()), _buffer.size());
    }

private:
    std::unique_ptr<FileReader> _file;
    ByteBuffer _buffer;
};

} // namespace resource
} // namespace reone
