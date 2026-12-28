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

#include "reone/system/exception/filenotfound.h"
#include "reone/system/exception/fileread.h"
#include "reone/system/stream/filereader.h"

#include "../../fixtures/archive.h"

using namespace reone;

namespace {

/// The byte a test file holds at an offset: no two nearby offsets, and no
/// two offsets a read-ahead apart, hold the same run of bytes.
char byteAt(uint64_t offset, int salt = 0) {
    return static_cast<char>((offset * 31 + (offset >> 8) * 7 + (offset >> 16) + salt) & 0xff);
}

ByteBuffer bytesAt(uint64_t offset, size_t length, int salt = 0) {
    ByteBuffer bytes(length);
    for (size_t i = 0; i < length; ++i) {
        bytes[i] = byteAt(offset + i, salt);
    }
    return bytes;
}

/// A file of the bytes above, in a directory removed when the test ends.
class TestFile {
public:
    TestFile(const std::string &name, size_t length, int salt = 0) :
        _dir("reone_test_file_reader_" + name),
        _path(_dir.path / "file.bin") {
        write(length, salt);
    }

    const std::filesystem::path &path() const { return _path; }

    /// Puts the file's bytes back, without closing a reader that has it open.
    void write(size_t length, int salt) {
        auto bytes = bytesAt(0, length, salt);
        test::detail::writeFile(_path, std::string(bytes.begin(), bytes.end()));
    }

    void truncate(size_t length) {
        std::filesystem::resize_file(_path, length);
    }

private:
    test::TmpDir _dir;
    std::filesystem::path _path;
};

constexpr size_t kReadAhead = 64 * 1024;

} // namespace

TEST(FileReader, reads_the_bytes_at_each_offset_it_is_asked_for) {
    TestFile file("offsets", 200000);
    FileReader reader(file.path());

    // Out of order, so that no read can be answered from where another left off.
    for (uint64_t offset : {150000ull, 0ull, 199990ull, 65535ull, 1ull, 65536ull}) {
        ByteBuffer buf(10);
        reader.readAt(offset, buf.data(), buf.size());
        EXPECT_EQ(bytesAt(offset, 10), buf) << "at " << offset;
    }
}

TEST(FileReader, reads_the_whole_file_and_its_last_byte) {
    TestFile file("boundary", 1000);
    FileReader reader(file.path());

    ByteBuffer whole(1000);
    reader.readAt(0, whole.data(), whole.size());
    char last = 0;
    reader.readAt(999, &last, 1);

    EXPECT_EQ(1000u, reader.size());
    EXPECT_EQ(bytesAt(0, 1000), whole);
    EXPECT_EQ(byteAt(999), last);
}

TEST(FileReader, reads_nothing_when_asked_for_nothing) {
    TestFile file("empty_read", 1000);
    TestFile emptyFile("empty_file", 0);
    FileReader reader(file.path());
    FileReader emptyReader(emptyFile.path());

    char untouched = 'x';
    EXPECT_NO_THROW(reader.readAt(0, &untouched, 0));
    EXPECT_NO_THROW(reader.readAt(500, &untouched, 0));
    // The end of the file is an offset like any other for a read of nothing.
    EXPECT_NO_THROW(reader.readAt(1000, &untouched, 0));
    EXPECT_NO_THROW(emptyReader.readAt(0, &untouched, 0));

    EXPECT_EQ(0u, emptyReader.size());
    EXPECT_EQ('x', untouched);
}

TEST(FileReader, refuses_a_read_that_reaches_past_the_end) {
    TestFile file("bounds", 1000);
    FileReader reader(file.path());
    ByteBuffer buf(2000, 'x');

    EXPECT_THROW(reader.readAt(1000, buf.data(), 1), FileReadException);
    EXPECT_THROW(reader.readAt(999, buf.data(), 2), FileReadException);
    EXPECT_THROW(reader.readAt(0, buf.data(), 1001), FileReadException);
    EXPECT_THROW(reader.readAt(1001, buf.data(), 0), FileReadException);
    // An offset and a size that would wrap around when added.
    EXPECT_THROW(reader.readAt(std::numeric_limits<uint64_t>::max(), buf.data(), 2), FileReadException);
    EXPECT_THROW(reader.readAt(2, buf.data(), std::numeric_limits<size_t>::max()), FileReadException);

    // A refused read writes nothing.
    EXPECT_EQ(ByteBuffer(2000, 'x'), buf);
}

TEST(FileReader, says_where_a_refused_read_was_and_what_the_file_holds) {
    TestFile file("message", 1000);
    FileReader reader(file.path());
    char buf[8];

    try {
        reader.readAt(996, buf, 8);
        FAIL() << "the read was not refused";
    } catch (const FileReadException &e) {
        std::string message = e.what();
        EXPECT_NE(std::string::npos, message.find("8 bytes at 996")) << message;
        EXPECT_NE(std::string::npos, message.find("1000")) << message;
        EXPECT_NE(std::string::npos, message.find(file.path().string())) << message;
    }
}

TEST(FileReader, cannot_open_a_file_that_is_not_there) {
    auto path = std::filesystem::temp_directory_path() / "reone_test_file_reader_missing";
    std::filesystem::remove(path);

    EXPECT_THROW(FileReader reader(path), FileNotFoundException);
}

TEST(FileReader, fails_a_read_of_what_was_cut_off_after_opening) {
    TestFile file("truncated", 200000);
    FileReader reader(file.path());
    file.truncate(100000);
    ByteBuffer buf(1000, 'x');

    // The size is the one the file had when it was opened.
    EXPECT_EQ(200000u, reader.size());
    // Wholly in what was cut off, and straddling the cut.
    EXPECT_THROW(reader.readAt(150000, buf.data(), buf.size()), FileReadException);
    EXPECT_THROW(reader.readAt(99500, buf.data(), buf.size()), FileReadException);
    // What is still there is still read.
    reader.readAt(99000, buf.data(), buf.size());
    EXPECT_EQ(bytesAt(99000, 1000), buf);
}

TEST(FileReader, gives_each_of_several_threads_the_bytes_it_asked_for) {
    static constexpr size_t kFileSize = 1 << 20;
    static constexpr int kThreads = 8;
    static constexpr int kReadsPerThread = 2000;

    TestFile file("threads", kFileSize);
    FileReader reader(file.path());
    std::atomic<int> wrong {0};
    std::atomic<int> failed {0};
    std::atomic<bool> go {false};

    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&, t]() {
            // Each thread also parses through a stream of its own over the
            // one reader, as an archive's tables are read.
            FileReaderStream stream(reader);
            std::mt19937 random(1234 + t);
            ByteBuffer buf(5000);
            while (!go) {
                std::this_thread::yield();
            }
            try {
                for (int i = 0; i < kReadsPerThread; ++i) {
                    const size_t length = 1 + random() % buf.size();
                    const uint64_t offset = random() % (kFileSize - length);
                    if (i % 2 == 0) {
                        reader.readAt(offset, buf.data(), length);
                    } else {
                        stream.seek(static_cast<int64_t>(offset), SeekOrigin::Begin);
                        if (stream.read(buf.data(), static_cast<int>(length)) != static_cast<int>(length)) {
                            ++wrong;
                            continue;
                        }
                    }
                    for (size_t b = 0; b < length; ++b) {
                        if (buf[b] != byteAt(offset + b)) {
                            ++wrong;
                            break;
                        }
                    }
                }
            } catch (const std::exception &) {
                ++failed;
            }
        });
    }
    go = true;
    for (auto &thread : threads) {
        thread.join();
    }

    EXPECT_EQ(0, wrong);
    EXPECT_EQ(0, failed);
}

TEST(FileReaderStream, reads_in_order_across_what_it_reads_ahead) {
    static constexpr size_t kFileSize = 3 * kReadAhead + 100;
    TestFile file("stream_order", kFileSize);
    FileReader reader(file.path());
    FileReaderStream stream(reader);

    ByteBuffer actual;
    // Pieces that do not divide what is read ahead, and one larger than it.
    for (size_t piece : {size_t(1), size_t(7), size_t(4096), kReadAhead - 3, kReadAhead + 11, kFileSize}) {
        ByteBuffer buf(piece);
        int got = stream.read(buf.data(), static_cast<int>(piece));
        actual.insert(actual.end(), buf.begin(), buf.begin() + got);
    }
    char past = 'x';

    EXPECT_EQ(bytesAt(0, kFileSize), actual);
    EXPECT_EQ(kFileSize, stream.position());
    EXPECT_EQ(kFileSize, stream.length());
    // At the end there is nothing more: no bytes and no byte.
    EXPECT_EQ(0, stream.read(&past, 1));
    EXPECT_EQ(-1, stream.readByte());
    EXPECT_EQ('x', past);
}

TEST(FileReaderStream, reads_from_wherever_it_is_moved_to) {
    static constexpr size_t kFileSize = 2 * kReadAhead + 50;
    TestFile file("stream_seek", kFileSize);
    FileReader reader(file.path());
    FileReaderStream stream(reader);

    stream.seek(static_cast<int64_t>(kReadAhead) + 5, SeekOrigin::Begin);
    int afterBegin = stream.readByte();
    stream.seek(-6, SeekOrigin::Current);
    int afterBack = stream.readByte();
    stream.seek(-1, SeekOrigin::End);
    int last = stream.readByte();
    stream.seek(0, SeekOrigin::Begin);
    int first = stream.readByte();

    EXPECT_EQ(static_cast<unsigned char>(byteAt(kReadAhead + 5)), afterBegin);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(kReadAhead)), afterBack);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(kFileSize - 1)), last);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(0)), first);
}

TEST(FileReaderStream, keeps_a_position_of_its_own_over_a_shared_reader) {
    TestFile file("stream_shared", 1000);
    FileReader reader(file.path());
    FileReaderStream one(reader);
    FileReaderStream other(reader);

    one.seek(100, SeekOrigin::Begin);
    other.seek(700, SeekOrigin::Begin);
    int fromOne = one.readByte();
    int fromOther = other.readByte();
    int nextFromOne = one.readByte();

    EXPECT_EQ(static_cast<unsigned char>(byteAt(100)), fromOne);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(700)), fromOther);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(101)), nextFromOne);
}

TEST(FileReaderStream, shows_no_bytes_of_an_earlier_read_after_one_that_failed) {
    static constexpr size_t kFileSize = 200000;
    static constexpr int64_t kCutOff = 150000;
    static constexpr int kNewSalt = 99;
    TestFile file("stream_retry", kFileSize);
    FileReader reader(file.path());
    FileReaderStream stream(reader);

    // Bytes from the start of the file are held, read ahead.
    ASSERT_EQ(static_cast<unsigned char>(byteAt(0)), stream.readByte());

    // The file loses its end, and the stream is asked for a byte of it.
    file.truncate(100000);
    stream.seek(kCutOff, SeekOrigin::Begin);
    EXPECT_THROW(stream.readByte(), FileReadException);
    // Asked again, it fails again: the bytes held from the start of the
    // file do not stand in for the ones that could not be read.
    EXPECT_THROW(stream.readByte(), FileReadException);
    char buf[16];
    EXPECT_THROW(stream.read(buf, sizeof(buf)), FileReadException);
    EXPECT_EQ(static_cast<size_t>(kCutOff), stream.position());

    // The file is put back with other bytes, and the read is tried again.
    file.write(kFileSize, kNewSalt);
    int retried = stream.readByte();
    ASSERT_EQ(static_cast<int>(sizeof(buf)), stream.read(buf, sizeof(buf)));

    EXPECT_EQ(static_cast<unsigned char>(byteAt(kCutOff, kNewSalt)), retried);
    EXPECT_EQ(bytesAt(kCutOff + 1, sizeof(buf), kNewSalt), ByteBuffer(buf, buf + sizeof(buf)));
    // Nor does what was held before the failure answer for the start of
    // the file, which now holds other bytes.
    stream.seek(0, SeekOrigin::Begin);
    EXPECT_EQ(static_cast<unsigned char>(byteAt(0, kNewSalt)), stream.readByte());
}
