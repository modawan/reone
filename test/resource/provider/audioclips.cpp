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

/**
 * Where a streamed asset is resolved from.
 *
 * The streaming directories are not part of the Odyssey raw lookup order, so
 * this precedence belongs to the streaming subsystem rather than to a bucket.
 */

#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/audio/format/opener.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/stringbuilder.h"

#include "../../fixtures/archive.h"
#include "../../fixtures/audiodata.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

namespace {

/// A one-sample mono WAV whose sample rate identifies the source it came from.
ByteBuffer wavBytes(uint32_t sampleRate) {
    std::string rate;
    for (int i = 0; i < 4; ++i) {
        rate.push_back(static_cast<char>((sampleRate >> (8 * i)) & 0xff));
    }
    auto data = StringBuilder()
                    .append("RIFF")
                    .append("\x00\x00\x00\x00", 4)
                    .append("WAVE")
                    .append("fmt ")
                    .append("\x10\x00\x00\x00", 4)
                    .append("\x01\x00", 2)
                    .append("\x01\x00", 2)
                    .append(rate.data(), 4)
                    .append("\x00\x00\x00\x00", 4)
                    .append("\x00\x00", 2)
                    .append("\x08\x00", 2)
                    .append("data")
                    .append("\x02\x00\x00\x00", 4)
                    .append("\xff\x7f", 2)
                    .string();
    return ByteBuffer(data.begin(), data.end());
}

ByteBuffer erfWith(const std::string &resRef, ResType type, ByteBuffer data) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, type, std::move(data)});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

constexpr uint32_t kStreamRate = 22050;
constexpr uint32_t kOrdinaryRate = 44100;

} // namespace

TEST(AudioClips, resolves_a_streamed_asset_from_the_streaming_location_first) {
    // A retail K2 installation ships hundreds of voice lines in both the
    // streaming directories and the key tables. The streamed copy is the one
    // that must play, so an ordinary source may not take its place.
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, falls_back_to_ordinary_resources_for_anything_not_streamed) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, reports_a_clip_that_neither_location_holds) {
    Resources ordinary;
    Resources streams;

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("missing")));
}

namespace {

/// Writes an archive of one resource into the directory and gives its path.
std::filesystem::path writeStreamArchive(const TmpDir &dir, const std::string &resRef, ResType type, const ByteBuffer &data) {
    auto path = dir.path / "stream.erf";
    writeErf(path, ErfWriter::FileType::ERF, {{resRef, type, std::string(data.begin(), data.end())}});
    return path;
}

/// Cuts the end off an archive: its last resource can no longer be read.
void cutShort(const std::filesystem::path &path) {
    std::filesystem::resize_file(path, std::filesystem::file_size(path) - 4);
}

} // namespace

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_clip_that_cannot_be_read) {
    // The streaming location is the authority for what it holds. A streamed
    // copy that is there and cannot be read is a clip that cannot be played,
    // not one to be looked for among the ordinary sources.
    TmpDir dir("reone_test_audio_clips_unreadable_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Wav, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, does_not_play_an_ordinary_copy_in_the_other_format_either) {
    TmpDir dir("reone_test_audio_clips_unreadable_mp3");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    streams.addERF(archive, ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, plays_the_streamed_copy_in_the_other_format_when_one_cannot_be_read) {
    // MP3 and WAV are two formats of one clip: the WAV is still tried when
    // the MP3 gives no clip, within the streaming location.
    TmpDir dir("reone_test_audio_clips_unreadable_mp3_streamed_wav");
    auto archive = writeStreamArchive(dir, "vo", ResType::Mp3, wavBytes(kOrdinaryRate));
    Resources ordinary;
    Resources streams;
    streams.addERF(archive, ResourceOwner::Global);
    streams.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kStreamRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, still_falls_back_to_ordinary_resources_when_the_ordinary_copy_is_what_cannot_be_read) {
    // Nothing streamed: the ordinary MP3 cannot be read, and the ordinary
    // WAV is the clip's other format.
    TmpDir dir("reone_test_audio_clips_unreadable_ordinary_mp3");
    auto archive = writeStreamArchive(dir, "sfx", ResType::Mp3, wavBytes(kStreamRate));
    Resources ordinary;
    Resources streams;
    ordinary.addERF(archive, ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);
    cutShort(archive);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

namespace {

/// Bytes with no MP3 frame in them: an MP3 that decodes to nothing.
ByteBuffer undecodableMp3() {
    return ByteBuffer(64, '\x55');
}

} // namespace

TEST(AudioClips, plays_the_wav_when_the_mp3_does_not_decode) {
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    ASSERT_EQ(1, clip->getFrameCount());
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, does_not_play_the_ordinary_copy_of_a_streamed_mp3_that_does_not_decode) {
    // A streamed MP3 that decodes to nothing has failed to give the clip,
    // as one that cannot be read has.
    Resources ordinary;
    Resources streams;
    streams.addMemERF(erfWith("vo", ResType::Mp3, undecodableMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("vo")));
}

TEST(AudioClips, plays_an_ogg_or_flac_a_mod_added_over_the_stock_clip) {
    // The games ship no Ogg or FLAC, so one is there only to replace the clip.
    Resources ordinary;
    Resources streams;
    streams.addMemERF(erfWith("mus_theme", ResType::Wav, wavBytes(kStreamRate)), ResourceOwner::Global);
    streams.addMemERF(erfWith("mus_theme", ResType::Mp3, audio::sineMonoMp3()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus_theme", ResType::Ogg, audio::sineMonoVorbis()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus_area", ResType::Flac, audio::triangleStereoFlac()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("mus_area", ResType::Mp3, audio::sineMonoMp3()), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto theme = clips.get("mus_theme");
    auto area = clips.get("mus_area");

    // The Ogg and the streamed MP3 are both the sine at 44.1 kHz: only the
    // samples tell which played.
    auto vorbis = audio::openAudio(audio::sineMonoVorbis(), audio::AudioContainer::Unknown);
    auto expected = audio::int16Samples(*audio::AudioClip::decodeWhole(*vorbis));
    ASSERT_TRUE(static_cast<bool>(theme));
    EXPECT_EQ(expected, audio::int16Samples(*theme));
    ASSERT_TRUE(static_cast<bool>(area));
    EXPECT_EQ(audio::triangleStereoPcm(), audio::int16Samples(*area));
}

TEST(AudioClips, plays_a_clip_by_what_it_holds_not_by_its_type) {
    // A mod renamed an Ogg .wav.
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, audio::sineMonoVorbis()), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("sfx");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(4410u, audio::int16Samples(*clip).size());
}

TEST(AudioClips, plays_the_next_format_when_an_ogg_or_flac_cannot_be_decoded) {
    // A damaged Ogg and an Opus named .flac give no clip; the WAV plays.
    auto damaged = audio::sineMonoVorbis();
    damaged.resize(200);
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("vo", ResType::Ogg, damaged), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Flac, audio::sineMonoOpusFirstPage()), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("vo", ResType::Wav, wavBytes(kOrdinaryRate)), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);
    auto clip = clips.get("vo");

    ASSERT_TRUE(static_cast<bool>(clip));
    EXPECT_EQ(kOrdinaryRate, clip->getFrame(0).format.sampleRate);
}

TEST(AudioClips, gives_no_clip_rather_than_throwing_for_a_truncated_wav) {
    // The WAV stops inside its fmt chunk: no clip, and no exception out of
    // get(). One that claims more data than it has plays what it has.
    std::string cut("RIFF\x24\x00\x00\x00WAVEfmt \x10\x00\x00\x00\x01\x00", 22);
    auto longData = wavBytes(kOrdinaryRate);
    longData[40] = '\xff';
    longData[41] = '\xff';
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("cut", ResType::Wav, ByteBuffer(cut.begin(), cut.end())), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("long", ResType::Wav, longData), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("cut")));
    auto longClip = clips.get("long");
    ASSERT_TRUE(static_cast<bool>(longClip));
    EXPECT_EQ(ByteBuffer({'\xff', '\x7f'}), longClip->getFrame(0).samples);
}

TEST(AudioClips, gives_no_clip_rather_than_throwing_for_a_wav_nothing_decodes) {
    // A WAV in an encoding nothing decodes (format tag 0x1234) used to
    // throw out of get(), and so did one that is not a WAV at all.
    auto unknownTag = wavBytes(kOrdinaryRate);
    unknownTag[20] = '\x34';
    unknownTag[21] = '\x12';
    Resources ordinary;
    Resources streams;
    ordinary.addMemERF(erfWith("sfx", ResType::Wav, unknownTag), ResourceOwner::Global);
    ordinary.addMemERF(erfWith("junk", ResType::Wav, ByteBuffer(64, '\x55')), ResourceOwner::Global);

    AudioClips clips(ordinary, streams);

    EXPECT_FALSE(static_cast<bool>(clips.get("sfx")));
    EXPECT_FALSE(static_cast<bool>(clips.get("junk")));
}
