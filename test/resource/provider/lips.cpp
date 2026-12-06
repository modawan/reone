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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/resource/provider/lips.h"
#include "reone/system/logger.h"

#include "../../fixtures/resource.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::Return;

namespace {

void appendBytes(ByteBuffer &data, const void *bytes, size_t size) {
    auto chars = static_cast<const char *>(bytes);
    data.insert(data.end(), chars, chars + size);
}

void appendSignature(ByteBuffer &data) {
    appendBytes(data, "LIP V1.0", 8);
}

void appendFloat(ByteBuffer &data, float value) {
    appendBytes(data, &value, sizeof(value));
}

void appendUint32(ByteBuffer &data, uint32_t value) {
    appendBytes(data, &value, sizeof(value));
}

void appendEntry(ByteBuffer &data, float time, uint8_t shape) {
    appendFloat(data, time);
    appendBytes(data, &shape, 1);
}

ByteBuffer header(float length, uint32_t count) {
    ByteBuffer data;
    appendSignature(data);
    appendFloat(data, length);
    appendUint32(data, count);
    return data;
}

ByteBuffer validFile() {
    auto data = header(1.5f, 2);
    appendEntry(data, 0.0f, 3);
    appendEntry(data, 1.5f, 7);
    return data;
}

ByteBuffer text(const std::string &str) {
    return ByteBuffer(str.begin(), str.end());
}

} // namespace

class LipsTest : public testing::Test {
protected:
    void SetUp() override {
        // The logger is shared by the whole test run, so it is put back as
        // it was found once a test has read its lines.
        _wasInited = Logger::instance.isInited();
        resetLogger();
        auto stream = std::make_unique<std::ostringstream>();
        _log = stream.get();
        Logger::instance.init(LogSeverity::Warn, {}, std::move(stream));

        _source.form = ResourceSourceForm::Memory;
        ON_CALL(_resources, locate(_)).WillByDefault(Return(_source));
    }

    void TearDown() override {
        _log = nullptr;
        resetLogger();
        if (_wasInited) {
            Logger::instance.init(LogSeverity::None, {}, std::nullopt);
        }
    }

    void provide(const std::string &resRef, ByteBuffer data) {
        EXPECT_CALL(_resources, find(ResourceId(resRef, ResType::Lip)))
            .WillRepeatedly(Return(Resource {std::move(data), _source}));
    }

    std::string logText() {
        Logger::instance.flush();
        return _log->str();
    }

    int warningCount() {
        auto lines = logText();
        int count = 0;
        for (auto at = lines.find("Lip sync"); at != std::string::npos; at = lines.find("Lip sync", at + 1)) {
            ++count;
        }
        return count;
    }

    testing::NiceMock<MockResources> _resources;
    ResourceSourceRef _source;
    std::ostringstream *_log {nullptr};

private:
    bool _wasInited {false};

    static void resetLogger() {
        Logger::instance.~Logger();
        new (&Logger::instance) Logger();
    }
};

TEST_F(LipsTest, should_read_a_valid_file) {
    // given
    provide("a", validFile());
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    ASSERT_NE(animation, nullptr);
    EXPECT_FLOAT_EQ(1.5f, animation->length());
    ASSERT_EQ(2, animation->keyframes().size());
    EXPECT_FLOAT_EQ(0.0f, animation->keyframes()[0].time);
    EXPECT_EQ(3, animation->keyframes()[0].shape);
    EXPECT_FLOAT_EQ(1.5f, animation->keyframes()[1].time);
    EXPECT_EQ(7, animation->keyframes()[1].shape);
    EXPECT_EQ(0, warningCount());
}

TEST_F(LipsTest, should_give_nothing_without_a_warning_for_a_missing_file) {
    // given
    EXPECT_CALL(_resources, find(_)).WillRepeatedly(Return(std::nullopt));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(0, warningCount());
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_an_empty_file) {
    // given
    provide("a", ByteBuffer());
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(1, warningCount());
    EXPECT_NE(std::string::npos, logText().find("Lip sync cut off: a"));
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_file_shorter_than_its_signature) {
    // given
    provide("a", text("LIP V1."));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(1, warningCount());
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_file_cut_off_in_its_header) {
    // given
    ByteBuffer lengthOnly;
    appendSignature(lengthOnly);
    appendFloat(lengthOnly, 1.5f);
    ByteBuffer partialCount = lengthOnly;
    appendBytes(partialCount, "\x02\x00", 2);
    provide("a", std::move(lengthOnly));
    provide("b", std::move(partialCount));
    auto lips = Lips(_resources);

    // when
    auto first = lips.get("a");
    auto second = lips.get("b");

    // then
    EXPECT_EQ(first, nullptr);
    EXPECT_EQ(second, nullptr);
    EXPECT_EQ(2, warningCount());
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_file_with_fewer_entries_than_its_count) {
    // given
    auto data = header(1.5f, 3);
    appendEntry(data, 0.0f, 3);
    appendEntry(data, 1.5f, 7);
    provide("a", std::move(data));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(1, warningCount());
    EXPECT_NE(std::string::npos, logText().find("Lip sync cut off: a"));
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_file_missing_the_shape_of_its_last_entry) {
    // given
    auto data = header(1.5f, 3);
    appendEntry(data, 0.0f, 3);
    appendEntry(data, 1.0f, 7);
    appendFloat(data, 1.5f);
    provide("a", std::move(data));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(1, warningCount());
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_file_without_the_signature) {
    // given
    auto otherVersion = text("LIP V2.0");
    otherVersion.resize(40);
    auto arbitrary = text("This is not a lip sync file at all, no.");
    provide("a", std::move(otherVersion));
    provide("b", std::move(arbitrary));
    auto lips = Lips(_resources);

    // when
    auto first = lips.get("a");
    auto second = lips.get("b");

    // then
    EXPECT_EQ(first, nullptr);
    EXPECT_EQ(second, nullptr);
    EXPECT_EQ(2, warningCount());
    EXPECT_NE(std::string::npos, logText().find("Lip sync unreadable ("));
}

TEST_F(LipsTest, should_give_nothing_and_warn_for_a_huge_count_in_a_short_file) {
    // given
    auto data = header(1.5f, 0xFFFFFFFFu);
    appendFloat(data, 0.0f);
    EXPECT_EQ(20, data.size());
    provide("a", std::move(data));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    EXPECT_EQ(animation, nullptr);
    EXPECT_EQ(1, warningCount());
}

TEST_F(LipsTest, should_ignore_bytes_after_the_last_entry) {
    // given
    auto data = validFile();
    appendBytes(data, "xyz", 3);
    provide("a", std::move(data));
    auto lips = Lips(_resources);

    // when
    auto animation = lips.get("a");

    // then
    ASSERT_NE(animation, nullptr);
    EXPECT_FLOAT_EQ(1.5f, animation->length());
    EXPECT_EQ(2, animation->keyframes().size());
    EXPECT_EQ(0, warningCount());
}

TEST_F(LipsTest, should_warn_once_per_spelling_of_a_name_that_gives_nothing) {
    // given
    provide("a", ByteBuffer());
    provide("A", ByteBuffer());
    auto lips = Lips(_resources);

    // when
    auto first = lips.get("a");
    auto again = lips.get("a");
    auto warningsForOneSpelling = warningCount();
    auto otherSpelling = lips.get("A");

    // then
    EXPECT_EQ(first, nullptr);
    EXPECT_EQ(again, nullptr);
    EXPECT_EQ(otherSpelling, nullptr);
    EXPECT_EQ(1, warningsForOneSpelling);
    EXPECT_EQ(2, warningCount());
}
