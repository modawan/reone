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

#include "reone/resource/format/erfwriter.h"
#include "reone/resource/mounttransaction.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/replacements.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/stream/memoryoutput.h"

using namespace reone;
using namespace reone::resource;

namespace {

ByteBuffer bytes(std::string_view value) {
    return ByteBuffer(value.begin(), value.end());
}

ByteBuffer erfBytes(const std::vector<ErfWriter::Resource> &resources) {
    ErfWriter writer;
    for (auto resource : resources) {
        writer.add(std::move(resource));
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

std::string dataOf(const std::optional<Resource> &resource) {
    if (!resource) {
        return "<not found>";
    }
    return std::string(resource->data.begin(), resource->data.end());
}

class ReplacementResourcesTest : public testing::Test {
protected:
    void SetUp() override {
        std::unique_ptr<IResources> backend;
        backend = std::make_unique<Resources>();
        _resources = std::make_unique<ReplacementResources>(std::move(backend), _replacements);
    }

    ResourceId id(std::string resRef) const {
        return ResourceId(std::move(resRef), ResType::Txt);
    }

    void addMounted(std::string resRef, std::string data, ResourceOwner owner = ResourceOwner::Global) {
        _resources->addMemERF(erfBytes({ErfWriter::Resource {std::move(resRef), ResType::Txt, bytes(data)}}), owner);
    }

    ResourceReplacements _replacements;
    std::unique_ptr<ReplacementResources> _resources;
};

TEST_F(ReplacementResourcesTest, replacement_beats_a_mounted_resource) {
    addMounted("shared", "mounted");

    _replacements.replaceResource(id("shared"), bytes("replacement"));

    EXPECT_EQ("replacement", dataOf(_resources->find(id("shared"))));
}

TEST_F(ReplacementResourcesTest, replacement_supplies_a_missing_resource) {
    _replacements.replaceResource(id("missing"), bytes("replacement"));

    EXPECT_EQ("replacement", dataOf(_resources->find(id("missing"))));
}

TEST_F(ReplacementResourcesTest, repeated_replacement_uses_the_newest_bytes) {
    _replacements.replaceResource(id("shared"), bytes("first"));
    _replacements.replaceResource(id("shared"), bytes("second"));

    EXPECT_EQ("second", dataOf(_resources->find(id("shared"))));
}

TEST_F(ReplacementResourcesTest, detached_list_keeps_the_replacements_as_they_stood) {
    addMounted("before", "mounted");
    addMounted("after", "mounted");
    addMounted("removed", "mounted");
    _replacements.replaceResource(id("before"), bytes("replacement"));
    _replacements.replaceResource(id("removed"), bytes("replacement"));

    auto detached = _resources->detached({});
    _replacements.replaceResource(id("after"), bytes("replacement"));
    _replacements.removeResourceReplacement(id("removed"));

    // One set before the list was detached is seen through both.
    EXPECT_EQ("replacement", dataOf(_resources->find(id("before"))));
    EXPECT_EQ("replacement", dataOf(detached->find(id("before"))));
    // One set afterwards reaches the game's list and not the detached one,
    // which still gives the mounted bytes.
    EXPECT_EQ("replacement", dataOf(_resources->find(id("after"))));
    EXPECT_EQ("mounted", dataOf(detached->find(id("after"))));
    // Nor does one removed afterwards leave the detached list.
    EXPECT_EQ("mounted", dataOf(_resources->find(id("removed"))));
    EXPECT_EQ("replacement", dataOf(detached->find(id("removed"))));
}

TEST_F(ReplacementResourcesTest, a_replaced_resource_has_the_size_of_its_replacement) {
    addMounted("mounted", "mounted");
    addMounted("shared", "mounted");
    _replacements.replaceResource(id("shared"), bytes("a longer replacement"));

    EXPECT_EQ(std::optional<std::uint64_t>(7), _resources->size(id("mounted")));
    EXPECT_EQ(std::optional<std::uint64_t>(20), _resources->size(id("shared")));
}

TEST_F(ReplacementResourcesTest, setting_or_removing_a_replacement_changes_what_lookups_rest_on) {
    addMounted("shared", "mounted");
    auto mounted = _resources->viewIdentity({});
    EXPECT_TRUE(mounted == _resources->viewIdentity({}));

    _replacements.replaceResource(id("shared"), bytes("replacement"));
    auto replaced = _resources->viewIdentity({});
    EXPECT_TRUE(mounted != replaced);

    _replacements.removeResourceReplacement(id("shared"));
    EXPECT_TRUE(replaced != _resources->viewIdentity({}));
}

TEST_F(ReplacementResourcesTest, a_resource_is_opened_from_what_a_read_of_it_is_answered_from) {
    addMounted("replaced", "mounted");
    addMounted("mounted", "mounted");
    _replacements.replaceResource(id("replaced"), bytes("replacement"));

    for (const auto &resRef : {"replaced", "mounted"}) {
        const auto read = _resources->find(id(resRef));
        const auto opened = _resources->open(id(resRef));
        ASSERT_TRUE(static_cast<bool>(opened)) << resRef;
        // The same source, at the same revision: a value made of either goes stale with the other.
        EXPECT_EQ(read->source, opened->source) << resRef;
        ByteBuffer range(opened->bytes->size());
        opened->bytes->readAt(0, range.data(), range.size());
        EXPECT_EQ(read->data, range) << resRef;
    }
    EXPECT_FALSE(static_cast<bool>(_resources->open(id("missing"))));
}

TEST_F(ReplacementResourcesTest, an_opened_replacement_reads_on_after_it_is_replaced_and_removed) {
    _replacements.replaceResource(id("shared"), bytes("first"));
    const auto opened = _resources->open(id("shared"));
    ByteBuffer range(3);

    _replacements.replaceResource(id("shared"), bytes("second"));
    opened->bytes->readAt(2, range.data(), 3);
    EXPECT_EQ(bytes("rst"), range);

    _replacements.removeResourceReplacement(id("shared"));
    opened->bytes->readAt(0, range.data(), 3);
    EXPECT_EQ(bytes("fir"), range);
    EXPECT_EQ(5u, opened->bytes->size());
}

TEST_F(ReplacementResourcesTest, removal_restores_the_mounted_resource) {
    addMounted("shared", "mounted");
    _replacements.replaceResource(id("shared"), bytes("replacement"));

    _replacements.removeResourceReplacement(id("shared"));

    EXPECT_EQ("mounted", dataOf(_resources->find(id("shared"))));
}

TEST_F(ReplacementResourcesTest, clear_restores_all_mounted_resources) {
    addMounted("first", "first mounted");
    addMounted("second", "second mounted");
    _replacements.replaceResource(id("first"), bytes("first replacement"));
    _replacements.replaceResource(id("second"), bytes("second replacement"));

    _replacements.clearResourceReplacements();

    EXPECT_EQ("first mounted", dataOf(_resources->find(id("first"))));
    EXPECT_EQ("second mounted", dataOf(_resources->find(id("second"))));
}

TEST_F(ReplacementResourcesTest, empty_replacement_is_present) {
    _replacements.replaceResource(id("empty"), {});

    auto resource = _resources->find(id("empty"));

    ASSERT_TRUE(resource);
    EXPECT_TRUE(resource->data.empty());
}

TEST_F(ReplacementResourcesTest, resource_ids_are_case_normalized) {
    _replacements.replaceResource(id("MiXeD"), bytes("replacement"));

    EXPECT_EQ("replacement", dataOf(_resources->find(id("mixed"))));
    EXPECT_EQ("replacement", dataOf(_resources->find(id("MIXED"))));
}

TEST_F(ReplacementResourcesTest, preserves_fallback_behavior_without_replacements) {
    addMounted("mounted", "mounted");

    EXPECT_EQ("mounted", dataOf(_resources->find(id("mounted"))));
    EXPECT_FALSE(_resources->find(id("missing")));
}

TEST_F(ReplacementResourcesTest, returned_data_remains_valid_after_replacement_changes) {
    _replacements.replaceResource(id("shared"), bytes("first"));
    auto first = _resources->get(id("shared"));
    MemoryInputStream stream(first.data);

    _replacements.replaceResource(id("shared"), bytes("second"));
    _replacements.removeResourceReplacement(id("shared"));

    ByteBuffer read(first.data.size());
    stream.read(read.data(), read.size());
    EXPECT_EQ("first", std::string(read.begin(), read.end()));
}

TEST_F(ReplacementResourcesTest, replacements_survive_local_and_save_scope_changes) {
    addMounted("shared", "global", ResourceOwner::Global);
    addMounted("shared", "save", ResourceOwner::SaveSlot);
    addMounted("shared", "local", ResourceOwner::ActiveModule);
    _replacements.replaceResource(id("shared"), bytes("replacement"));

    _resources->clearOwner(ResourceOwner::ActiveModule);
    _resources->clearOwner(ResourceOwner::SaveSlot);

    EXPECT_EQ("replacement", dataOf(_resources->find(id("shared"))));
}

TEST_F(ReplacementResourcesTest, replacements_survive_an_undone_mount) {
    addMounted("shared", "global", ResourceOwner::Global);
    _replacements.replaceResource(id("shared"), bytes("replacement"));

    {
        ResourceMountTransaction transaction(*_resources);
        addMounted("shared", "module", ResourceOwner::ActiveModule);
    }

    // Replacements are not mounted sources. Taking back the sources of a failed
    // operation cannot reach them, and cannot move them either.
    EXPECT_EQ("replacement", dataOf(_resources->find(id("shared"))));

    _replacements.clearResourceReplacements();
    EXPECT_EQ("global", dataOf(_resources->find(id("shared"))))
        << "the undone mount really was removed underneath the replacement";
}

TEST(ResourceReplacementsRevision, advances_on_every_meaningful_state_transition) {
    ResourceReplacements replacements;
    ResourceId id("script", ResType::Ncs);

    EXPECT_EQ(0u, replacements.revision(id));

    replacements.replaceResource(id, bytes("first"));
    auto first = replacements.revision(id);
    replacements.removeResourceReplacement(id);
    auto removed = replacements.revision(id);
    replacements.replaceResource(id, bytes("second"));
    auto second = replacements.revision(id);
    replacements.clearResourceReplacements();
    auto cleared = replacements.revision(id);
    replacements.replaceResource(id, bytes("third"));
    auto third = replacements.revision(id);

    EXPECT_LT(first, removed);
    EXPECT_LT(removed, second);
    EXPECT_LT(second, cleared);
    EXPECT_LT(cleared, third);
}

} // namespace
