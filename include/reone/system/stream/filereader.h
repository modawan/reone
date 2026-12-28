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

#include "input.h"

namespace reone {

/**
 * A file read by offset. A read names where it starts and moves no position
 * shared with other reads, so any number of threads may read one file at once.
 */
class FileReader : boost::noncopyable {
public:
    /** @throws FileNotFoundException when the file cannot be opened */
    explicit FileReader(const std::filesystem::path &path);
    ~FileReader();

    /** The file's length when it was opened. */
    uint64_t size() const { return _size; }

    /**
     * Reads exactly length bytes starting at offset.
     *
     * @throws FileReadException when the file held fewer bytes from there
     * when it was opened, or the read fails
     */
    void readAt(uint64_t offset, char *buf, size_t length) const;

private:
    std::filesystem::path _path;
    uint64_t _size {0};
#ifdef _WIN32
    void *_handle {nullptr};
#else
    int _fd {-1};
#endif

    void readSome(uint64_t offset, char *buf, size_t length) const;
};

/**
 * A stream over a file reader, with a position of its own. Each holder of one
 * reads independently of every other stream over the same reader.
 */
class FileReaderStream : public IInputStream {
public:
    explicit FileReaderStream(const FileReader &file) :
        _file(file) {
    }

    void seek(int64_t offset, SeekOrigin origin) override;
    int readByte() override;
    int read(char *buf, int length) override;

    size_t position() override { return static_cast<size_t>(_position); }
    size_t length() override { return static_cast<size_t>(_file.size()); }

private:
    // How much is read ahead. The size is a choice, not a format's: it has
    // only to be large enough that an archive's header and tables, parsed a
    // field at a time, cost few reads, and small enough to be cheap to hold
    // for every open stream.
    static constexpr size_t kBufferSize = 64 * 1024;

    const FileReader &_file;
    uint64_t _position {0};

    // Read ahead, so that headers parsed a field at a time are not read a
    // field at a time.
    std::vector<char> _buffer;
    uint64_t _bufferStart {0};
    size_t _bufferLength {0};

    bool fill();
};

} // namespace reone
