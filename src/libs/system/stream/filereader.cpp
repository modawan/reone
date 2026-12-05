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

#include "reone/system/stream/filereader.h"

#include "reone/system/exception/filenotfound.h"
#include "reone/system/exception/fileread.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// A read names its offset as an off_t, and archives may pass 2 GB.
static_assert(sizeof(off_t) >= 8, "FileReader needs a 64-bit off_t (_FILE_OFFSET_BITS=64)");
#endif

namespace reone {

#ifdef _WIN32

FileReader::FileReader(const std::filesystem::path &path) :
    _path(path) {
    HANDLE handle = CreateFileW(
        path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        throw FileNotFoundException("Cannot open file: " + path.string());
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(handle, &size)) {
        CloseHandle(handle);
        throw FileNotFoundException("Cannot read the size of file: " + path.string());
    }
    _handle = handle;
    _size = static_cast<uint64_t>(size.QuadPart);
}

FileReader::~FileReader() {
    if (_handle) {
        CloseHandle(static_cast<HANDLE>(_handle));
    }
}

void FileReader::readSome(uint64_t offset, char *buf, size_t length) const {
    while (length > 0) {
        // Each read says where it starts, so no file position is shared.
        OVERLAPPED at {};
        at.Offset = static_cast<DWORD>(offset & 0xffffffffull);
        at.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD wanted = static_cast<DWORD>(std::min<size_t>(length, 1u << 30));
        DWORD got = 0;
        if (!ReadFile(static_cast<HANDLE>(_handle), buf, wanted, &got, &at) || got == 0) {
            throw FileReadException("Cannot read " + std::to_string(length) + " bytes at " +
                                    std::to_string(offset) + " from " + _path.string());
        }
        buf += got;
        offset += got;
        length -= got;
    }
}

#else

FileReader::FileReader(const std::filesystem::path &path) :
    _path(path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        throw FileNotFoundException("Cannot open file: " + path.string());
    }
    struct stat st;
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        throw FileNotFoundException("Cannot read the size of file: " + path.string());
    }
    _fd = fd;
    _size = static_cast<uint64_t>(st.st_size);
}

FileReader::~FileReader() {
    if (_fd >= 0) {
        ::close(_fd);
    }
}

void FileReader::readSome(uint64_t offset, char *buf, size_t length) const {
    while (length > 0) {
        ssize_t got = ::pread(_fd, buf, length, static_cast<off_t>(offset));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            throw FileReadException("Cannot read " + std::to_string(length) + " bytes at " +
                                    std::to_string(offset) + " from " + _path.string());
        }
        buf += got;
        offset += static_cast<uint64_t>(got);
        length -= static_cast<size_t>(got);
    }
}

#endif

void FileReader::readAt(uint64_t offset, char *buf, size_t length) const {
    // The size is the one taken when the file was opened: a read never
    // reaches past it, whatever has happened to the file since.
    if (offset > _size || length > _size - offset) {
        throw FileReadException("Cannot read " + std::to_string(length) + " bytes at " +
                                std::to_string(offset) + " from " + _path.string() + ": it holds " +
                                std::to_string(_size));
    }
    if (length > 0) {
        readSome(offset, buf, length);
    }
}

void FileReaderStream::seek(int64_t offset, SeekOrigin origin) {
    int64_t base = 0;
    if (origin == SeekOrigin::Current) {
        base = static_cast<int64_t>(_position);
    } else if (origin == SeekOrigin::End) {
        base = static_cast<int64_t>(_file.size());
    } else if (origin != SeekOrigin::Begin) {
        throw std::invalid_argument("Invalid origin: " + std::to_string(static_cast<int>(origin)));
    }
    _position = static_cast<uint64_t>(std::max<int64_t>(0, base + offset));
}

bool FileReaderStream::fill() {
    if (_position >= _file.size()) {
        return false;
    }
    if (_position >= _bufferStart && _position < _bufferStart + _bufferLength) {
        return true;
    }
    // Nothing is held until the read has succeeded: a read that fails must
    // not leave the bytes of an earlier one standing for this range.
    _bufferLength = 0;
    _buffer.resize(kBufferSize);
    auto wanted = static_cast<size_t>(std::min<uint64_t>(kBufferSize, _file.size() - _position));
    _file.readAt(_position, _buffer.data(), wanted);
    _bufferStart = _position;
    _bufferLength = wanted;
    return true;
}

int FileReaderStream::readByte() {
    if (!fill()) {
        return -1;
    }
    return static_cast<unsigned char>(_buffer[static_cast<size_t>(_position++ - _bufferStart)]);
}

int FileReaderStream::read(char *buf, int length) {
    if (length <= 0 || _position >= _file.size()) {
        return 0;
    }
    auto count = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(length), _file.size() - _position));
    if (count >= kBufferSize) {
        _file.readAt(_position, buf, count);
        _position += count;
        return static_cast<int>(count);
    }
    size_t done = 0;
    while (done < count) {
        fill();
        auto offset = static_cast<size_t>(_position - _bufferStart);
        auto chunk = std::min(count - done, _bufferLength - offset);
        std::memcpy(buf + done, _buffer.data() + offset, chunk);
        done += chunk;
        _position += chunk;
    }
    return static_cast<int>(count);
}

} // namespace reone
