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

#include "reone/graphics/options.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/fileoutput.h"

#include <boost/algorithm/string.hpp>

#include "../../fixtures/archive.h"
#include "../../fixtures/resource.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::Return;

// Each decode of a texture that doesn't exist looks for a TXI, a TGA and a TPC.

TEST(Textures, should_decode_a_texture_once_whatever_the_case_of_its_resref) {
    // given
    auto options = GraphicsOptions();
    auto resources = MockResources();
    EXPECT_CALL(resources, find(_)).Times(3).WillRepeatedly(Return(std::nullopt));
    auto textures = resource::Textures(options, resources);

    // when
    textures.get("Sample", TextureUsage::MainTex);
    textures.get("sample", TextureUsage::MainTex);
    textures.get("SAMPLE", TextureUsage::MainTex);
}

TEST(Textures, should_decode_a_texture_again_for_another_usage) {
    // given
    auto options = GraphicsOptions();
    auto resources = MockResources();
    EXPECT_CALL(resources, find(_)).Times(6).WillRepeatedly(Return(std::nullopt));
    auto textures = resource::Textures(options, resources);

    // when
    textures.get("sample", TextureUsage::GUI);
    textures.get("sample", TextureUsage::MainTex);
    textures.get("sample", TextureUsage::GUI);
}

// Which of a TGA and a TPC of one name is read. The original game looks a
// texture up source by source, so whichever format is found in the source
// searched first wins, and within one source the TPC wins: an override TGA
// replaces a texture pack's TPC, and when the override holds both, the TPC.
// The sources are mounted as K1 mounts them, each in its lookup bucket.

namespace {

struct TexturePrecedence {
    reone::test::TmpDir tmp {"reone_test_texture_precedence"};
    Resources resources;

    void loose(const std::string &dir, const std::string &filename) {
        auto path = tmp.path / dir;
        std::filesystem::create_directories(path);
        reone::test::detail::writeFile(path / filename, "x");
    }

    void mountLoose(const std::string &dir) {
        resources.addFolder(tmp.path / dir, ResourceOwner::Global, ResourceSourceBucket::LooseDirectory);
    }

    void erf(const std::string &filename, const std::vector<reone::test::ArchiveRes> &contents, ResourceSourceBucket bucket) {
        reone::test::writeErf(tmp.path / filename, ErfWriter::FileType::ERF, contents);
        resources.addERF(tmp.path / filename, ResourceOwner::Global, bucket);
    }

    void rim(const std::string &filename, const std::vector<reone::test::ArchiveRes> &contents) {
        reone::test::writeRim(tmp.path / filename, contents);
        resources.addRIM(tmp.path / filename, ResourceOwner::Global, ResourceSourceBucket::ResourceImage);
    }

    void bif(const std::vector<reone::test::ArchiveRes> &contents) {
        reone::test::writeKeyBif(tmp.path, "data/textures.bif", contents);
        resources.addKEY(tmp.path / "chitin.key", ResourceSourceBucket::KeyBif);
    }

    bool tgaWins(const std::string &resRef = "p_carthba01") {
        return takesTga(resources.locate(ResourceId(resRef, ResType::Tga)),
                        resources.locate(ResourceId(resRef, ResType::Tpc)));
    }
};

reone::test::ArchiveRes tga(const std::string &resRef = "p_carthba01") {
    return {resRef, ResType::Tga, "tga"};
}

reone::test::ArchiveRes tpc(const std::string &resRef = "p_carthba01") {
    return {resRef, ResType::Tpc, "tpc"};
}

} // namespace

TEST(TexturePrecedence, should_take_the_tpc_when_the_override_holds_both) {
    TexturePrecedence p;
    p.loose("override", "p_carthba01.tga");
    p.loose("override", "p_carthba01.tpc");
    p.mountLoose("override");

    EXPECT_FALSE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_an_override_tga_over_a_texture_pack_tpc) {
    TexturePrecedence p;
    p.loose("override", "p_carthba01.tga");
    p.mountLoose("override");
    p.erf("swpc_tex_tpa.erf", {tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_TRUE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_the_override_tpc_when_the_override_holds_both_over_a_texture_pack) {
    TexturePrecedence p;
    p.loose("override", "p_carthba01.tga");
    p.loose("override", "p_carthba01.tpc");
    p.mountLoose("override");
    p.erf("swpc_tex_tpa.erf", {tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_FALSE(p.tgaWins());
    EXPECT_EQ(ResourceSourceForm::Folder, p.resources.locate(ResourceId("p_carthba01", ResType::Tpc))->form);
}

TEST(TexturePrecedence, should_take_an_override_tpc_over_a_texture_pack_tga) {
    TexturePrecedence p;
    p.loose("override", "p_carthba01.tpc");
    p.mountLoose("override");
    p.erf("swpc_tex_tpa.erf", {tga()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_FALSE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_the_tpc_when_one_archive_holds_both) {
    TexturePrecedence p;
    p.erf("swpc_tex_tpa.erf", {tga(), tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_FALSE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_whichever_format_is_the_only_one_found) {
    TexturePrecedence p;
    p.erf("swpc_tex_tpa.erf", {tga("only_tga"), tpc("only_tpc")}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_TRUE(p.tgaWins("only_tga"));
    EXPECT_FALSE(p.tgaWins("only_tpc"));
    EXPECT_FALSE(p.tgaWins("neither"));
}

TEST(TexturePrecedence, should_take_a_module_image_tga_over_a_texture_pack_tpc) {
    TexturePrecedence p;
    p.rim("danm13.rim", {tga()});
    p.erf("swpc_tex_tpa.erf", {tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_TRUE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_a_class_1_archive_tga_over_an_image_or_a_class_2_tpc) {
    // Class 1 (patch.erf, override/textures.erf) is searched before resource
    // images and class 2 archives.
    TexturePrecedence p;
    p.erf("patch.erf", {tga()}, ResourceSourceBucket::EncapsulatedClass1);
    p.rim("global.rim", {tpc()});
    p.erf("swpc_tex_tpa.erf", {tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_TRUE(p.tgaWins());
}

TEST(TexturePrecedence, should_take_a_texture_pack_tpc_over_a_bif_tga) {
    TexturePrecedence p;
    p.bif({tga()});
    p.erf("swpc_tex_tpa.erf", {tpc()}, ResourceSourceBucket::EncapsulatedClass2);

    EXPECT_FALSE(p.tgaWins());
}

TEST(TexturePrecedence, should_rank_unbucketed_sources_by_what_they_read_from) {
    TexturePrecedence p;
    p.loose("loose", "p_carthba01.tga");
    p.resources.addFolder(p.tmp.path / "loose");
    reone::test::writeErf(p.tmp.path / "pack.erf", ErfWriter::FileType::ERF, {tpc(), tga("both"), tpc("both")});
    p.resources.addERF(p.tmp.path / "pack.erf");

    EXPECT_TRUE(p.tgaWins());
    EXPECT_FALSE(p.tgaWins("both"));
}
