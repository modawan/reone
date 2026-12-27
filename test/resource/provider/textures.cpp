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

#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/rimwriter.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/replacements.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/model.h"
#include "reone/system/jobs.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/threadutil.h"

#include "../../fixtures/audio.h"
#include "../../fixtures/gl.h"
#include "../../fixtures/graphics.h"
#include "../../fixtures/modelfiles.h"
#include "../../fixtures/resource.h"
#include "../../fixtures/scene.h"
#include "../../fixtures/system.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::NiceMock;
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

namespace {

struct NamedFile {
    std::string resRef;
    ResType type;
    ByteBuffer data;
};

// An uncompressed TGA of 24 bits a pixel, every byte of its pixels the one given.
NamedFile tga(const std::string &resRef, uint16_t width = 2, uint16_t height = 2, char fill = '\x40') {
    ByteBuffer data(18, '\0');
    data[2] = 2;
    data[12] = static_cast<char>(width & 0xff);
    data[13] = static_cast<char>(width >> 8);
    data[14] = static_cast<char>(height & 0xff);
    data[15] = static_cast<char>(height >> 8);
    data[16] = 24;
    data.resize(18 + size_t {3} * width * height, fill);
    return NamedFile {resRef, ResType::Tga, std::move(data)};
}

NamedFile txi(const std::string &resRef, const std::string &text) {
    return NamedFile {resRef, ResType::Txi, ByteBuffer(text.begin(), text.end())};
}

ByteBuffer erfOf(const std::vector<NamedFile> &files) {
    ErfWriter writer;
    for (const auto &file : files) {
        writer.add(ErfWriter::Resource {file.resRef, file.type, file.data});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

ByteBuffer rimOf(const std::vector<NamedFile> &files) {
    RimWriter writer;
    for (const auto &file : files) {
        writer.add(RimWriter::Resource {file.resRef, file.type, file.data});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(stream);
    return buffer;
}

// What the pixels of a TGA of 24 bits a pixel hold once decoded.
std::uint64_t pixelsHeld(uint16_t width, uint16_t height) {
    return heapBytes(std::uint64_t {3} * width * height);
}

// Stands in for the graphics device while a test gives textures to it, and
// keeps the thread each was given on.
struct TextureThreadsGL : TextureSetupGL {
    static std::vector<std::thread::id> made;
    /// Run as each texture is given to the device.
    static std::function<void()> given;

    TextureThreadsGL() {
        made.clear();
        given = nullptr;
        glad_glGenTextures = [](GLsizei, GLuint *names) {
            made.push_back(std::this_thread::get_id());
            *names = 1;
            if (given) {
                given();
            }
        };
    }
};

std::vector<std::thread::id> TextureThreadsGL::made;
std::function<void()> TextureThreadsGL::given;

// Opens a gate on the way out of a test, however it leaves: a worker held on
// it is let go before the workers are waited for.
struct OpensOnLeaving {
    test::Gate &gate;
    ~OpensOnLeaving() { gate.open(); }
};

constexpr std::uint64_t kWorld = 1;
// Work that is no load's, as a clip being decoded.
constexpr std::uint64_t kNoWorld = 0;
constexpr std::uint64_t kLimit = 16 * 1024 * 1024;

const TexturePreparation::Key kWall {"wall", TextureUsage::MainTex};

// Whether something the workers are to bring about comes about, asked again
// and again. Workers that never do so fail the test and do not hang it.
template <class Condition>
bool comesAbout(const Condition &condition) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!condition()) {
        if (std::chrono::steady_clock::now() >= until) {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

// The order in which the workers came to things.
class Order {
public:
    void add(const std::string &what) {
        std::lock_guard<std::mutex> lock {_mutex};
        _things.push_back(what);
    }

    std::vector<std::string> things() const {
        std::lock_guard<std::mutex> lock {_mutex};
        return _things;
    }

private:
    mutable std::mutex _mutex;
    std::vector<std::string> _things;
};

// A job service that tells a test of each job as it is handed over.
class NotesSubmissions : public IJobService {
public:
    explicit NotesSubmissions(IJobService &jobs) :
        _jobs(jobs) {
    }

    std::function<void()> submitting;
    /// Run when the workers have the job, and whoever handed it over does not know yet.
    std::function<void()> submitted;

    void submit(std::shared_ptr<Job> job, JobRequest request) override {
        if (submitting) {
            submitting();
        }
        _jobs.submit(std::move(job), std::move(request));
        if (submitted) {
            submitted();
        }
    }
    void cancel(const std::shared_ptr<Job> &job) override { _jobs.cancel(job); }
    void promote(const std::shared_ptr<Job> &job, JobPriority priority) override { _jobs.promote(job, priority); }
    void wait(const std::shared_ptr<Job> &job) override { _jobs.wait(job); }
    JobServiceStats stats() const override { return _jobs.stats(); }
    bool busyElsewhere(std::uint64_t world) const override { return _jobs.busyElsewhere(world); }

private:
    IJobService &_jobs;
};

// A list of sources that reads as another does, but for what a test makes
// it do on the way.
std::shared_ptr<NiceMock<MockResources>> readingAs(std::shared_ptr<IResources> inner) {
    auto view = std::make_shared<NiceMock<MockResources>>();
    ON_CALL(*view, find(_)).WillByDefault([inner](const ResourceId &id) { return inner->find(id); });
    ON_CALL(*view, locate(_)).WillByDefault([inner](const ResourceId &id) { return inner->locate(id); });
    ON_CALL(*view, size(_)).WillByDefault([inner](const ResourceId &id) { return inner->size(id); });
    ON_CALL(*view, generation()).WillByDefault([inner]() { return inner->generation(); });
    return view;
}

} // namespace

// Textures decoded ahead through a list detached from the game's, and then
// asked for from the game's. The game's list counts what is read through it:
// a texture taken as a worker decoded it is not read through the game's list
// at all.
class TexturesDecodedAhead : public testing::Test {
protected:
    void SetUp() override {
        markMainThread();
        ON_CALL(_game, find(_)).WillByDefault([this](const ResourceId &id) {
            _readThroughGame.push_back(id);
            return _sources.find(id);
        });
        ON_CALL(_game, locate(_)).WillByDefault([this](const ResourceId &id) {
            return _sources.locate(id);
        });
        ON_CALL(_game, generation()).WillByDefault([this]() {
            return _sources.generation();
        });
        ON_CALL(_game, detached(_)).WillByDefault([this](const std::set<ResourceOwner> &excludedOwners) {
            return _sources.detached(excludedOwners);
        });
        makeJobs(JobServiceOptions {1});
    }

    void TearDown() override {
        // Before the workers, which it cancels its jobs on.
        _textures.reset();
        _jobs.reset();
    }

    void makeJobs(JobServiceOptions options) {
        _textures.reset();
        _jobs = std::make_unique<JobService>(options);
        _textures = std::make_unique<resource::Textures>(_options, _game, _jobs.get());
    }

    void mountGlobal(const std::vector<NamedFile> &files) {
        _sources.addMemERF(erfOf(files), ResourceOwner::Global);
    }

    std::shared_ptr<IResources> view() {
        return _sources.detached({ResourceOwner::ActiveModule, ResourceOwner::ActiveModuleState});
    }

    /// A view with a module's archive mounted in it, as preparing the module mounts it.
    std::shared_ptr<IResources> viewWithModule(const std::vector<NamedFile> &files) {
        auto prepared = view();
        auto firstMount = prepared->mountToken();
        prepared->addMemRIM(rimOf(files), ResourceOwner::ActiveModule);
        _moduleMounts = prepared->mountsSince(firstMount);
        return prepared;
    }

    /// The game takes in what the view mounted, as a commit does.
    void adoptModule() {
        for (auto &mount : _moduleMounts) {
            _sources.adopt(std::move(mount));
        }
        _moduleMounts.clear();
    }

    std::shared_ptr<TexturePreparation> decodeAhead(std::shared_ptr<IResources> through, std::uint64_t limit = kLimit) {
        _budget = std::make_shared<MemoryBudget>(limit);
        _through = std::move(through);
        return _textures->readAhead(kWorld, _budget);
    }

    /// Waits until the workers have run every job handed over so far, and the jobs those handed over.
    void settle() {
        for (int i = 0; i < 8; ++i) {
            JobRequest request;
            request.priority = JobPriority::Speculative;
            request.world = kWorld;
            _jobs->wait(submitJob(*_jobs, std::move(request), [](const JobContext &) {}));
        }
    }

    /// Holds the one worker until the gate opens, on work of the world given.
    void holdWorker(test::Gate &release, std::uint64_t world = kNoWorld) {
        auto started = std::make_shared<test::Gate>();
        JobRequest request;
        request.priority = JobPriority::Demand;
        request.world = world;
        submitJob(*_jobs, std::move(request), [started, &release](const JobContext &) {
            started->open();
            release.wait();
        });
        started->wait();
    }

    /// Queues work that notes when a worker comes to it.
    void queue(Order &order, const std::string &what, JobPriority priority, std::uint64_t world) {
        JobRequest request;
        request.priority = priority;
        request.world = world;
        submitJob(*_jobs, std::move(request), [&order, what](const JobContext &) { order.add(what); });
    }

    /// The list textures are asked for through, noting each TGA as a worker
    /// comes to read it; at the one held, the worker waits.
    std::shared_ptr<IResources> notingReads(Order &order, const std::string &held = "", test::Gate *reached = nullptr, test::Gate *release = nullptr) {
        auto noting = readingAs(_through);
        ON_CALL(*noting, find(_)).WillByDefault([through = _through, &order, held, reached, release](const ResourceId &id) {
            if (id.type == ResType::Tga) {
                order.add(id.resRef.value());
                if (id.resRef.value() == held) {
                    reached->open();
                    release->wait();
                }
            }
            return through->find(id);
        });
        return noting;
    }

    int readThroughGame(const std::string &resRef, ResType type) const {
        return static_cast<int>(std::count(_readThroughGame.begin(), _readThroughGame.end(), ResourceId(resRef, type)));
    }

    ResourceReplacements _replacements;
    ReplacementResources _sources {std::make_unique<Resources>(), _replacements};
    NiceMock<MockResources> _game;
    std::vector<ResourceId> _readThroughGame;
    std::vector<ResourceContainerPair> _moduleMounts;

    GraphicsOptions _options;
    TextureThreadsGL _device;
    std::shared_ptr<MemoryBudget> _budget;
    /// The list textures are asked for through.
    std::shared_ptr<IResources> _through;
    std::unique_ptr<JobService> _jobs;
    std::unique_ptr<resource::Textures> _textures;
};


TEST_F(TexturesDecodedAhead, what_the_cache_holds_is_counted_once_a_texture_by_the_pixels_it_keeps) {
    mountGlobal({tga("wall"), tga("floor", 4, 4), tga("sky", 8, 8)});

    auto wall = _textures->get("wall", TextureUsage::MainTex);
    auto alsoWall = _textures->get("WALL", TextureUsage::MainTex);
    auto floor = _textures->get("floor", TextureUsage::MainTex);
    _textures->get("sky", TextureUsage::MainTex);
    _textures->get("nowhere", TextureUsage::MainTex);
    auto residency = _textures->residency();

    EXPECT_EQ(wall, alsoWall);
    EXPECT_EQ(2u, residency.held.entries) << "a texture two users share is counted once";
    EXPECT_EQ(pixelsHeld(2, 2) + pixelsHeld(4, 4), residency.held.cpuBytes);
    EXPECT_EQ(residency.held.cpuBytes, residency.held.deviceBytes) << "the pixels kept are the pixels given to the device";
    EXPECT_EQ(1u, residency.alone.entries);
    EXPECT_EQ(pixelsHeld(8, 8), residency.alone.cpuBytes);
    EXPECT_EQ(1u, residency.absent.entries);

    // when: nothing uses the floor any more
    floor.reset();
    residency = _textures->residency();

    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(pixelsHeld(2, 2), residency.held.cpuBytes);
    EXPECT_EQ(2u, residency.alone.entries);
    EXPECT_EQ(pixelsHeld(4, 4) + pixelsHeld(8, 8), residency.alone.cpuBytes);
}

const auto kNoHurry = std::chrono::steady_clock::time_point::max();

TEST_F(TexturesDecodedAhead, a_texture_nothing_uses_or_has_asked_for_since_is_let_go_of_and_decoded_again_when_asked_for) {
    mountGlobal({tga("old", 4, 4), tga("old_used"), tga("asked_again"), tga("new")});
    _textures->setDemandTime(1);
    _textures->get("old", TextureUsage::MainTex);
    auto used = _textures->get("old_used", TextureUsage::MainTex);
    _textures->get("asked_again", TextureUsage::MainTex);
    _textures->get("nowhere", TextureUsage::MainTex);
    _textures->setDemandTime(2);
    _textures->get("ASKED_AGAIN", TextureUsage::MainTex);
    _textures->get("new", TextureUsage::MainTex);
    const int readBefore = readThroughGame("old", ResType::Tga);
    EXPECT_EQ(pixelsHeld(4, 4), _textures->residency(2).stale.cpuBytes);

    auto retired = _textures->retire(2, kNoHurry);

    EXPECT_EQ(1u, retired.released.entries);
    EXPECT_EQ(pixelsHeld(4, 4), retired.released.cpuBytes);
    EXPECT_FALSE(retired.more);
    auto residency = _textures->residency(2);
    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(2u, residency.alone.entries);
    EXPECT_EQ(0u, residency.stale.entries);
    EXPECT_EQ(1u, residency.absent.entries);
    EXPECT_EQ(used, _textures->get("old_used", TextureUsage::MainTex)) << "a texture in use is the one handed out";

    auto again = _textures->get("old", TextureUsage::MainTex);
    ASSERT_TRUE(again);
    EXPECT_EQ(4, again->width());
    EXPECT_EQ(readBefore + 1, readThroughGame("old", ResType::Tga))
        << "decoded again as the game reads it now";
}

TEST_F(TexturesDecodedAhead, no_texture_is_let_go_of_while_textures_are_decoded_ahead_or_taken_in) {
    mountGlobal({tga("old"), tga("wall")});
    _textures->setDemandTime(1);
    _textures->get("old", TextureUsage::MainTex);
    _textures->setDemandTime(2);

    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    _through.reset();
    auto whileDecoded = _textures->retire(2, kNoHurry);
    EXPECT_EQ(0u, whileDecoded.released.entries);
    EXPECT_TRUE(whileDecoded.more) << "it is to be come back to";

    settle();
    _textures->adopt(ahead);
    ahead.reset();
    auto whileTakenIn = _textures->retire(2, kNoHurry);
    EXPECT_EQ(0u, whileTakenIn.released.entries);
    EXPECT_TRUE(whileTakenIn.more);
    ASSERT_TRUE(_textures->get("wall", TextureUsage::MainTex));

    _textures->endPreparation();
    auto after = _textures->retire(2, kNoHurry);
    EXPECT_EQ(1u, after.released.entries);
    EXPECT_FALSE(after.more);
}

// More than one decoding ahead may be outstanding, and they may end in any
// order. Each was told what the cache holds, so nothing is let go of until
// the last of them has ended; and once it has, nothing is held back.
class TexturesDecodedAheadOutstanding : public TexturesDecodedAhead {
protected:
    void SetUp() override {
        TexturesDecodedAhead::SetUp();
        mountGlobal({tga("old"), tga("wall"), tga("floor")});
        _textures->setDemandTime(1);
        _textures->get("old", TextureUsage::MainTex);
        _textures->setDemandTime(2);
    }
};

TEST_F(TexturesDecodedAheadOutstanding, the_first_begun_holds_textures_back_after_the_second_is_let_go_of) {
    auto first = decodeAhead(view());
    first->request("wall", TextureUsage::MainTex, _through);
    auto second = decodeAhead(view());
    _through.reset();

    second.reset();
    EXPECT_TRUE(heldBack(*_textures, 2)) << "the first was told what the cache holds, and may yet be taken in";

    settle();
    EXPECT_TRUE(heldBack(*_textures, 2)) << "decoded, and not yet taken in";

    _textures->adopt(first);
    first.reset();
    ASSERT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    EXPECT_TRUE(heldBack(*_textures, 2));

    _textures->endPreparation();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2));
}

// What it costs when a texture is let go of under a decoding: the one it
// left to the cache is decoded again where the load asks for it.
TEST_F(TexturesDecodedAheadOutstanding, a_texture_a_decoding_left_to_the_cache_is_there_when_it_is_taken_in_after_a_later_one_was_let_go_of) {
    auto first = decodeAhead(view());
    first->request("old", TextureUsage::MainTex, _through);
    auto second = decodeAhead(view());
    _through.reset();
    settle();
    ASSERT_EQ(1, first->stats().held) << "the cache holds the old texture, so no worker decodes it";
    const int before = readThroughGame("old", ResType::Tga);

    second.reset();
    _textures->retire(2, kNoHurry);
    _textures->adopt(first);
    first.reset();
    ASSERT_TRUE(_textures->get("old", TextureUsage::MainTex));

    EXPECT_EQ(before, readThroughGame("old", ResType::Tga)) << "not read a second time, where the load asked for it";
}

TEST_F(TexturesDecodedAheadOutstanding, the_second_begun_holds_textures_back_after_the_first_is_let_go_of) {
    auto first = decodeAhead(view());
    auto second = decodeAhead(view());
    _through.reset();

    first.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    second.reset();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2));
}

TEST_F(TexturesDecodedAheadOutstanding, one_not_taken_in_holds_textures_back_after_the_one_taken_in_has_ended) {
    auto first = decodeAhead(view());
    auto second = decodeAhead(view());
    _through.reset();
    settle();

    _textures->adopt(second);
    second.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    _textures->endPreparation();
    EXPECT_TRUE(heldBack(*_textures, 2)) << "the first is outstanding still";

    first.reset();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2));
}

TEST_F(TexturesDecodedAheadOutstanding, two_outstanding_hold_textures_back_until_both_are_let_go_of) {
    auto first = decodeAhead(view());
    auto second = decodeAhead(view());
    _through.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    second.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    first.reset();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2)) << "nothing holds textures back for good";
    EXPECT_FALSE(_textures->retire(2, kNoHurry).more);
}

TEST_F(TexturesDecodedAheadOutstanding, a_decoding_begun_after_others_have_ended_holds_textures_back_as_they_did) {
    auto first = decodeAhead(view());
    auto second = decodeAhead(view());
    first.reset();
    second.reset();

    auto third = decodeAhead(view());
    _through.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    third.reset();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2));
}

// A decoding made elsewhere was told nothing by the textures. A load taking
// it in holds them back all the same, until it has ended.
TEST_F(TexturesDecodedAheadOutstanding, a_decoding_made_elsewhere_holds_textures_back_while_a_load_takes_it_in) {
    auto elsewhere = std::make_shared<resource::TexturePreparation>(*_jobs, std::make_shared<MemoryBudget>(std::uint64_t(1) << 20), kWorld);

    _textures->adopt(elsewhere);
    elsewhere.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    _textures->endPreparation();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2));
}

// A job reading a model holds the decoding it asks textures of. Once the
// decoding is ended no load takes anything from it, and what that job
// still holds keeps no texture back.
TEST_F(TexturesDecodedAheadOutstanding, a_decoding_ended_holds_no_texture_back_though_something_holds_it_still) {
    auto first = decodeAhead(view());
    _through.reset();
    auto asAJobHoldsIt = first;

    _textures->adopt(first);
    first.reset();
    EXPECT_TRUE(heldBack(*_textures, 2));

    _textures->endPreparation();
    EXPECT_TRUE(letsGoOfOne(*_textures, 2)) << "ended, though held still";
}

// A texture the cache holds is handed out by another path while textures
// decoded ahead are taken in: it is asked for all the same.
TEST_F(TexturesDecodedAhead, a_texture_the_cache_holds_is_asked_for_when_handed_out_while_others_are_taken_in) {
    mountGlobal({tga("old"), tga("wall")});
    _textures->setDemandTime(1);
    _textures->get("old", TextureUsage::MainTex);
    _textures->get("wall", TextureUsage::MainTex);
    _textures->setDemandTime(2);
    auto ahead = decodeAhead(view());
    _through.reset();
    settle();
    _textures->adopt(ahead);
    ahead.reset();

    ASSERT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    _textures->endPreparation();

    EXPECT_EQ(1u, _textures->retire(2, kNoHurry).released.entries) << "the old texture, and not the wall";
    EXPECT_EQ(1u, _textures->residency().alone.entries);
}

TEST_F(TexturesDecodedAhead, no_texture_is_let_go_of_from_within_a_call_for_a_texture) {
    mountGlobal({tga("old"), tga("new")});
    _textures->setDemandTime(1);
    _textures->get("old", TextureUsage::MainTex);
    _textures->setDemandTime(2);
    int refused = 0;
    ON_CALL(_game, find(_)).WillByDefault([this, &refused](const ResourceId &id) {
        EXPECT_TRUE(heldBack(*_textures, 2));
        ++refused;
        return _sources.find(id);
    });

    ASSERT_TRUE(_textures->get("new", TextureUsage::MainTex));

    EXPECT_GT(refused, 0);
    EXPECT_EQ(1u, _textures->residency(2).stale.entries) << "the old texture is still there";
    EXPECT_EQ(1u, _textures->retire(2, kNoHurry).released.entries);
}

TEST_F(TexturesDecodedAhead, a_texture_decoded_ahead_is_taken_without_being_read_again_and_given_to_the_device_by_its_owner) {
    mountGlobal({tga("wall")});
    auto through = viewWithModule({tga("floor", 4, 4)});

    auto ahead = decodeAhead(std::move(through));
    ahead->request("Wall", TextureUsage::MainTex, _through);
    ahead->request("floor", TextureUsage::MainTex, _through);
    ahead->request("WALL", TextureUsage::MainTex, _through);
    std::weak_ptr<IResources> throughAlive = _through;
    _through.reset();
    settle();
    EXPECT_TRUE(throughAlive.expired()) << "the list the textures were read through does not outlast the decoding";
    EXPECT_TRUE(TextureThreadsGL::made.empty()) << "a worker gives nothing to the device";
    EXPECT_EQ(pixelsHeld(2, 2) + pixelsHeld(4, 4), _budget->reserved()) << "what is held once decoded is the pixels kept";
    adoptModule();
    _textures->adopt(ahead);
    auto wall = _textures->get("wall", TextureUsage::MainTex);
    auto floor = _textures->get("floor", TextureUsage::MainTex);

    ASSERT_TRUE(wall);
    ASSERT_TRUE(floor);
    EXPECT_EQ(4, floor->width());
    EXPECT_TRUE(_readThroughGame.empty()) << "neither the global texture nor the module's was read a second time";
    auto stats = ahead->stats();
    EXPECT_EQ(2, stats.textures);
    EXPECT_EQ(1, stats.shared) << "a texture asked for twice is decoded once";
    EXPECT_EQ(2, stats.taken);
    EXPECT_EQ(pixelsHeld(2, 2) + pixelsHeld(4, 4), stats.takenBytes);
    ASSERT_EQ(2u, TextureThreadsGL::made.size());
    EXPECT_EQ(std::this_thread::get_id(), TextureThreadsGL::made[0]);
    EXPECT_EQ(std::this_thread::get_id(), TextureThreadsGL::made[1]);
    EXPECT_EQ(wall, _textures->get("wall", TextureUsage::MainTex)) << "and it is the cache that serves it from here";
    EXPECT_EQ(0u, _budget->reserved());
}

TEST_F(TexturesDecodedAhead, a_texture_with_no_file_is_taken_as_none_without_being_looked_for_again) {
    auto ahead = decodeAhead(view());
    ahead->request("nowhere", TextureUsage::MainTex, _through);
    settle();
    _textures->adopt(ahead);

    EXPECT_FALSE(_textures->get("nowhere", TextureUsage::MainTex));
    EXPECT_TRUE(_readThroughGame.empty());
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.taken);
    EXPECT_EQ(1, stats.takenWithout);
    EXPECT_EQ(0u, _budget->reserved());
}

TEST_F(TexturesDecodedAhead, a_texture_the_cache_holds_as_the_destination_would_read_it_is_not_decoded_ahead) {
    mountGlobal({tga("wall"), tga("floor")});
    auto heldWall = _textures->get("wall", TextureUsage::MainTex);
    ASSERT_TRUE(_textures->get("floor", TextureUsage::MainTex));

    // The destination's archive has a floor of its own.
    auto ahead = decodeAhead(viewWithModule({tga("floor", 4, 4)}));
    ahead->request("wall", TextureUsage::MainTex, _through);
    ahead->request("floor", TextureUsage::MainTex, _through);
    settle();
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.held);
    EXPECT_EQ(1, stats.textures) << "only the texture the destination reads from elsewhere is decoded";
    adoptModule();
    _textures->adopt(ahead);

    EXPECT_EQ(heldWall, _textures->get("wall", TextureUsage::MainTex));
    EXPECT_EQ(4, _textures->get("floor", TextureUsage::MainTex)->width()) << "the module's own floor";
}

TEST_F(TexturesDecodedAhead, a_texture_decoded_from_sources_the_game_does_not_read_it_from_is_decoded_again) {
    mountGlobal({tga("wall")});
    // Decoded through a module's archive that the game never takes in: the
    // game reads the global texture.
    auto ahead = decodeAhead(viewWithModule({tga("wall", 4, 4)}));
    ahead->request("wall", TextureUsage::MainTex, _through);
    settle();
    _moduleMounts.clear();
    _textures->adopt(ahead);

    auto wall = _textures->get("wall", TextureUsage::MainTex);

    ASSERT_TRUE(wall);
    EXPECT_EQ(2, wall->width()) << "the texture the game reads, not the one decoded ahead";
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga));
    EXPECT_EQ(1, ahead->stats().stale);
    EXPECT_EQ(0, ahead->stats().taken);
    EXPECT_EQ(0u, _budget->reserved()) << "what was decoded ahead is let go";
}

TEST_F(TexturesDecodedAhead, the_textures_a_texture_names_are_decoded_ahead_with_it_from_the_format_and_text_the_game_would_read) {
    // A TGA in the module over a global one, with a TXI that names an environment map.
    mountGlobal({tga("wall"), tga("shiny", 8, 8)});
    auto ahead = decodeAhead(viewWithModule({tga("wall", 4, 4), txi("wall", "envmaptexture shiny")}));
    ahead->request("wall", TextureUsage::MainTex, _through);
    settle();
    adoptModule();
    _textures->adopt(ahead);

    auto wall = _textures->get("wall", TextureUsage::MainTex);
    auto shiny = _textures->get("shiny", TextureUsage::EnvironmentMap);

    ASSERT_TRUE(wall);
    ASSERT_TRUE(shiny);
    EXPECT_EQ(4, wall->width());
    EXPECT_EQ("shiny", wall->features().envmapTexture);
    EXPECT_EQ(8, shiny->width());
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(2, ahead->stats().taken);
}

TEST_F(TexturesDecodedAhead, the_textures_a_texture_names_are_asked_for_before_it_is_anyone_elses_to_take) {
    mountGlobal({tga("wall"), txi("wall", "envmaptexture shiny\nbumpmaptexture bumps"), tga("shiny"), tga("bumps")});
    // Room for a second job: with two textures named and one job at work,
    // one of the two is handed over as they are asked for.
    makeJobs(JobServiceOptions {3});
    NotesSubmissions noting {*_jobs};
    auto textures = std::make_unique<resource::Textures>(_options, _game, &noting);
    _budget = std::make_shared<MemoryBudget>(kLimit);
    auto ahead = textures->readAhead(kWorld, _budget);
    // How the wall stands as a worker hands over the first job.
    std::once_flag first;
    std::optional<TexturePreparation::Look::Kind> wallAsTheyAreAskedFor;
    noting.submitting = [&]() {
        if (!isMainThread()) {
            std::call_once(first, [&]() { wallAsTheyAreAskedFor = ahead->look(kWall, false).kind; });
        }
    };

    // The wall is read once this thread is done handing its job over: until
    // then this thread could hand over the next one too.
    _through = view();
    Order order;
    test::Gate reached;
    test::Gate release;
    OpensOnLeaving opens {release};
    ahead->request("wall", TextureUsage::MainTex, notingReads(order, "wall", &reached, &release));
    release.open();
    EXPECT_TRUE(comesAbout([&]() { return ahead->stats().untaken == 3; }));
    _jobs->shutdown();

    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, wallAsTheyAreAskedFor) << "whoever takes it finds what it names asked for";
}

TEST_F(TexturesDecodedAhead, the_textures_a_room_read_ahead_names_are_asked_for_before_it_is_anyone_elses_to_take) {
    const auto files = test::modelFiles("room", "NULL", 0, 3, "wall");
    mountGlobal({NamedFile {"room", ResType::Mdl, files.mdl}, NamedFile {"room", ResType::Mdx, files.mdx}, tga("wall")});
    NotesSubmissions noting {*_jobs};
    resource::Textures textures {_options, _game, &noting};
    Models models {textures, _game, &noting, kLimit};
    // How the room stands as the worker reading it hands over the first
    // texture.
    test::Gate given;
    OpensOnLeaving opens {given};
    std::shared_ptr<ModelPreparation> reading;
    std::optional<ModelPreparation::Look::Kind> roomAsTheyAreAskedFor;
    noting.submitting = [&]() {
        if (!isMainThread()) {
            given.wait();
            roomAsTheyAreAskedFor = reading->look("room", false).kind;
        }
    };

    reading = models.readAhead(view(), {"room"}, kWorld);
    given.open();
    ASSERT_TRUE(comesAbout([&]() { return reading->textures()->stats().untaken == 1; }));
    _jobs->shutdown();

    EXPECT_EQ(ModelPreparation::Look::Kind::BeingRead, roomAsTheyAreAskedFor) << "whoever takes it finds its textures asked for";
}

TEST_F(TexturesDecodedAhead, the_textures_the_meshes_of_a_model_name_are_asked_for_by_the_use_each_is_drawn_for) {
    mountGlobal({tga("wall"), tga("light")});
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false);
    auto child = std::make_shared<ModelNode>(1, "mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
    auto mesh = std::make_shared<ModelNode::TriangleMesh>();
    mesh->diffuseMap = "Wall";
    mesh->lightmap = "light";
    child->setMesh(std::move(mesh));
    root->addChild(child);
    auto room = std::make_shared<Model>("room", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);

    auto ahead = decodeAhead(view());
    ahead->request(*room, _through);
    settle();
    _textures->adopt(ahead);

    EXPECT_TRUE(_textures->poll(room, std::chrono::steady_clock::now() + std::chrono::seconds(10)));
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(2, ahead->stats().taken);
    EXPECT_TRUE(_textures->get("light", TextureUsage::Lightmap));
    EXPECT_TRUE(_readThroughGame.empty()) << "the lightmap was taken in as a lightmap";
}

TEST_F(TexturesDecodedAhead, a_scene_shows_a_room_taken_in_without_any_texture_being_read_again) {
    mountGlobal({
        tga("wall"),
        txi("wall", "envmaptexture shiny\nbumpmaptexture bumps"),
        tga("shiny"),
        tga("bumps"),
        tga("light"),
        tga("relief"),
        tga("floor"),
        txi("floor", "bumpyshinytexture gloss"),
        tga("gloss"),
    });
    auto node = [](uint16_t number, const std::string &name, ModelNode *parent) {
        return std::make_shared<ModelNode>(number, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, parent);
    };
    auto root = node(0, "root", nullptr);
    auto wall = node(1, "wall", root.get());
    auto wallMesh = std::make_shared<ModelNode::TriangleMesh>();
    wallMesh->diffuseMap = "Wall";
    wallMesh->lightmap = "light";
    wallMesh->bumpmap = "relief";
    wall->setMesh(std::move(wallMesh));
    root->addChild(wall);
    auto floor = node(2, "floor", wall.get());
    auto floorMesh = std::make_shared<ModelNode::TriangleMesh>();
    floorMesh->diffuseMap = "floor";
    floor->setMesh(std::move(floorMesh));
    wall->addChild(floor);
    auto room = std::make_shared<Model>("room", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto ahead = decodeAhead(view());
    ahead->request(*room, _through);
    settle();
    _textures->adopt(ahead);
    ASSERT_TRUE(_textures->poll(room, std::chrono::steady_clock::now() + std::chrono::seconds(10)));
    const auto given = TextureThreadsGL::made.size();

    // The meshes are made by the scene, which asks for textures as it does in the game.
    TestGraphicsModule graphics;
    audio::TestAudioModule audio;
    TestResourceModule resources;
    graphics.init();
    audio.init();
    resources.init();
    std::set<std::pair<std::string, TextureUsage>> asked;
    ON_CALL(resources.textures(), get(_, _)).WillByDefault([this, &asked](const std::string &name, TextureUsage usage) {
        asked.emplace(boost::to_lower_copy(name), usage);
        return _textures->get(name, usage);
    });
    scene::MockRenderPipelineFactory pipelines;
    scene::SceneGraph graph("test", pipelines, _options, graphics.services(), audio.services(), resources.services());
    auto shown = graph.newModel(room, scene::ModelUsage::Room);
    shown->init();

    EXPECT_EQ((std::set<std::pair<std::string, TextureUsage>> {
                  {"wall", TextureUsage::MainTex},
                  {"shiny", TextureUsage::EnvironmentMap},
                  {"bumps", TextureUsage::BumpMap},
                  {"light", TextureUsage::Lightmap},
                  {"relief", TextureUsage::BumpMap},
                  {"floor", TextureUsage::MainTex},
                  {"gloss", TextureUsage::EnvironmentMap},
              }),
              asked);
    EXPECT_TRUE(_readThroughGame.empty()) << "what the meshes ask for is what was taken in";
    EXPECT_EQ(given, TextureThreadsGL::made.size());
    EXPECT_EQ(static_cast<int>(asked.size()), ahead->stats().taken) << "and nothing was taken in that they do not ask for";
}

TEST_F(TexturesDecodedAhead, a_caller_that_comes_back_is_not_held_by_a_worker_decoding_textures_and_takes_the_texture_once_decoded) {
    mountGlobal({tga("wall"), tga("floor")});
    auto ahead = decodeAhead(view());
    // The one worker is held in the middle of the floor, with the wall behind it.
    test::Gate reading;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto held = readingAs(_through);
    auto inner = _through;
    ON_CALL(*held, find(_)).WillByDefault([inner, &reading, &release](const ResourceId &id) {
        if (id == ResourceId("floor", ResType::Tga)) {
            reading.open();
            release.wait();
        }
        return inner->find(id);
    });
    ahead->request("floor", TextureUsage::MainTex, held);
    ahead->request("wall", TextureUsage::MainTex, held);
    reading.wait();
    _textures->adopt(ahead);

    auto look = ahead->look(kWall, false);

    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, look.kind) << "the workers are on the textures, and it is not waited for";
    EXPECT_TRUE(_readThroughGame.empty());
    release.open();
    settle();
    EXPECT_EQ(TexturePreparation::Look::Kind::Made, ahead->look(kWall, false).kind);
    EXPECT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(1, ahead->stats().promoted);
}

TEST_F(TexturesDecodedAhead, a_texture_being_decoded_is_waited_for_by_get_rather_than_decoded_twice) {
    mountGlobal({tga("wall")});
    auto ahead = decodeAhead(view());
    Order order;
    test::Gate reached;
    test::Gate release;
    OpensOnLeaving opens {release};
    ahead->request("wall", TextureUsage::MainTex, notingReads(order, "wall", &reached, &release));
    reached.wait();
    _textures->adopt(ahead);

    // The worker is let go once the asking is seen to wait.
    std::thread opener([&]() {
        comesAbout([&]() { return ahead->stats().waitedFor > 0; });
        release.open();
    });
    auto wall = _textures->get("wall", TextureUsage::MainTex);
    opener.join();

    EXPECT_TRUE(wall);
    EXPECT_EQ(0, readThroughGame("wall", ResType::Tga));
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.waitedFor);
    EXPECT_EQ(1, stats.taken);
}

TEST_F(TexturesDecodedAhead, one_worker_is_left_to_other_work_while_the_rest_decode) {
    makeJobs(JobServiceOptions {3});
    // More than there are workers: no more jobs are given out at a time
    // than there are textures waiting for one.
    const std::vector<std::string> names {"wall", "floor", "roof", "door", "lamp"};
    std::vector<NamedFile> files;
    for (const auto &name : names) {
        files.push_back(tga(name));
    }
    mountGlobal(files);
    auto ahead = decodeAhead(view());
    Order order;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto held = readingAs(_through);
    ON_CALL(*held, find(_)).WillByDefault([through = _through, &order, &release](const ResourceId &id) {
        if (id.type == ResType::Tga) {
            order.add(id.resRef.value());
            release.wait();
        }
        return through->find(id);
    });
    for (const auto &name : names) {
        ahead->request(name, TextureUsage::MainTex, held);
    }
    EXPECT_TRUE(comesAbout([&order]() { return order.things().size() == 2; }));

    // The least urgent work of all: no texture is started before it.
    JobRequest request;
    request.priority = JobPriority::Speculative;
    auto other = submitJob(*_jobs, std::move(request), [](const JobContext &) {});
    EXPECT_TRUE(comesAbout([&other]() { return other->finished(); }));
    EXPECT_EQ(2u, order.things().size());

    release.open();
    EXPECT_TRUE(comesAbout([&ahead]() { return ahead->stats().untaken == 5; }));
}

TEST_F(TexturesDecodedAhead, a_texture_queued_while_the_workers_read_the_models_of_its_load_is_come_back_for_and_is_the_next_they_take) {
    mountGlobal({tga("wall"), tga("floor")});
    // The one worker is in the middle of a room's model, and another room's is queued.
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release, kWorld);
    auto ahead = decodeAhead(view());
    std::atomic_int madeBeforeTheNextModel {-1};
    JobRequest nextModel;
    nextModel.world = kWorld;
    submitJob(*_jobs, std::move(nextModel), [&ahead, &madeBeforeTheNextModel](const JobContext &) {
        madeBeforeTheNextModel = ahead->stats().untaken;
    });
    ahead->request("floor", TextureUsage::MainTex, _through);
    ahead->request("wall", TextureUsage::MainTex, _through);
    _textures->adopt(ahead);

    EXPECT_FALSE(_textures->poll("wall", TextureUsage::MainTex)) << "the workers are on the load it is part of";
    EXPECT_FALSE(_textures->poll("wall", TextureUsage::MainTex)) << "however often it is come back for";
    EXPECT_TRUE(_readThroughGame.empty());
    release.open();
    settle();

    EXPECT_EQ(1, madeBeforeTheNextModel.load()) << "it went ahead of the model nobody had come for";
    auto wall = _textures->poll("wall", TextureUsage::MainTex);
    ASSERT_TRUE(wall);
    EXPECT_TRUE(*wall);
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(1, ahead->stats().promoted);
    EXPECT_EQ(0, ahead->stats().notStarted);
}

TEST_F(TexturesDecodedAhead, textures_come_back_for_while_the_one_worker_goes_from_each_to_the_next_are_all_left_to_it) {
    std::vector<NamedFile> files;
    for (int i = 0; i < 500; ++i) {
        files.push_back(tga("wall" + std::to_string(i)));
    }
    mountGlobal(files);
    auto ahead = decodeAhead(view());
    for (const auto &file : files) {
        ahead->request(file.resRef, TextureUsage::MainTex, _through);
    }
    _textures->adopt(ahead);

    // The last is asked for all the time the worker is on those before it,
    // and so between any two of them.
    for (auto file = files.rbegin(); file != files.rend(); ++file) {
        ASSERT_TRUE(comesAbout([&]() { return _textures->poll(file->resRef, TextureUsage::MainTex).has_value(); })) << file->resRef;
    }

    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(static_cast<int>(files.size()), ahead->stats().taken);
    EXPECT_EQ(0, ahead->stats().refused);
}

TEST_F(TexturesDecodedAhead, a_texture_come_for_while_another_is_decoded_goes_ahead_of_the_work_nobody_has_come_for) {
    mountGlobal({tga("wall"), tga("floor"), tga("roof")});
    auto ahead = decodeAhead(view());
    // The one worker is in the middle of the floor. Its job is the only one
    // with the workers: the wall's is handed over when it ends.
    Order order;
    test::Gate reached;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto noting = notingReads(order, "floor", &reached, &release);
    ahead->request("floor", TextureUsage::MainTex, noting);
    reached.wait();
    ahead->request("roof", TextureUsage::MainTex, noting);
    ahead->request("wall", TextureUsage::MainTex, noting);
    queue(order, "model", JobPriority::Transition, kWorld);
    queue(order, "another model", JobPriority::Transition, kWorld);
    queue(order, "clip", JobPriority::Demand, kNoWorld);

    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, ahead->look(kWall, false).kind);
    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, ahead->look(kWall, false).kind);
    release.open();
    settle();

    EXPECT_EQ((std::vector<std::string> {"floor", "clip", "wall", "model", "another model", "roof"}), order.things())
        << "behind what was as urgent before it, and the roof, which nobody came for, no sooner than it was";
}

TEST_F(TexturesDecodedAhead, a_texture_come_for_as_its_job_is_handed_over_goes_ahead_of_the_work_nobody_has_come_for) {
    mountGlobal({tga("wall")});
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release, kWorld);
    Order order;
    queue(order, "model", JobPriority::Transition, kWorld);
    NotesSubmissions handingOver {*_jobs};
    TexturePreparation ahead {handingOver, std::make_shared<MemoryBudget>(kLimit), kWorld, nullptr};
    std::optional<TexturePreparation::Look::Kind> wall;
    handingOver.submitted = [&]() { wall = ahead.look(kWall, false).kind; };

    _through = view();
    ahead.request("wall", TextureUsage::MainTex, notingReads(order));
    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, wall);
    release.open();
    settle();

    EXPECT_EQ((std::vector<std::string> {"wall", "model"}), order.things());
}

TEST_F(TexturesDecodedAhead, a_texture_is_come_back_for_while_a_worker_ends_what_a_load_let_go_of_was_on) {
    mountGlobal({tga("wall"), tga("floor"), tga("roof")});
    auto before = decodeAhead(view());
    Order order;
    test::Gate reached;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto noting = notingReads(order, "floor", &reached, &release);
    before->request("floor", TextureUsage::MainTex, noting);
    before->request("roof", TextureUsage::MainTex, noting);
    reached.wait();
    before.reset();

    // The same game goes elsewhere: its loads are all of one world.
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, noting);
    EXPECT_EQ(TexturePreparation::Look::Kind::BeingDecoded, ahead->look(kWall, false).kind);
    release.open();
    settle();

    EXPECT_EQ(TexturePreparation::Look::Kind::Made, ahead->look(kWall, false).kind);
    EXPECT_EQ((std::vector<std::string> {"floor", "wall"}), order.things()) << "what was let go of has nothing more started";
}

TEST_F(TexturesDecodedAhead, a_texture_queued_behind_workers_busy_with_something_else_is_decoded_where_it_is_asked_for) {
    mountGlobal({tga("wall")});
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release);
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    _textures->adopt(ahead);

    auto wall = _textures->poll("wall", TextureUsage::MainTex);

    ASSERT_TRUE(wall) << "the load does not come back for it until the workers are free";
    EXPECT_TRUE(*wall);
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga));
    release.open();
    settle();
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.notStarted);
    EXPECT_EQ(0, stats.textures) << "the worker that came to it afterwards found nothing to decode";
    EXPECT_EQ(0u, _budget->reserved());
}

TEST_F(TexturesDecodedAhead, a_texture_the_workers_take_no_job_for_is_decoded_where_it_is_asked_for) {
    mountGlobal({tga("wall")});
    // No room for a job of a load.
    JobServiceOptions options;
    options.workers = 1;
    options.maxPending = {8, 0, 8};
    makeJobs(options);
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    _textures->adopt(ahead);

    auto wall = _textures->poll("wall", TextureUsage::MainTex);

    ASSERT_TRUE(wall) << "the caller that comes back is answered at once";
    EXPECT_TRUE(*wall);
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga));
    EXPECT_EQ(1, ahead->stats().refused);
}

TEST_F(TexturesDecodedAhead, a_texture_asked_for_by_a_caller_that_waits_before_a_worker_starts_it_is_decoded_once_by_that_caller) {
    mountGlobal({tga("wall")});
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release);
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    _textures->adopt(ahead);

    auto wall = _textures->get("wall", TextureUsage::MainTex);
    release.open();
    settle();

    ASSERT_TRUE(wall);
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga));
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.notStarted);
    EXPECT_EQ(0, stats.untaken) << "the worker that came to it afterwards left it";
    EXPECT_EQ(0u, _budget->reserved());
}

TEST_F(TexturesDecodedAhead, a_texture_the_budget_has_no_room_for_is_given_to_a_worker_once_more_when_room_is_made) {
    mountGlobal({tga("wall", 64, 64), tga("floor", 64, 64)});
    // Room for the pixels of one of the two and its file, and not of both.
    auto ahead = decodeAhead(view(), 2 * pixelsHeld(64, 64) + 1024);
    ahead->request("wall", TextureUsage::MainTex, _through);
    ahead->request("floor", TextureUsage::MainTex, _through);
    settle();
    _textures->adopt(ahead);
    const TexturePreparation::Key floor {"floor", TextureUsage::MainTex};

    ASSERT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    // Room was made by taking the first, and a worker has it again. Whether
    // the worker has made it by the time this returns is the worker's to say.
    _textures->poll("floor", TextureUsage::MainTex);
    settle();
    auto second = _textures->poll("floor", TextureUsage::MainTex);

    ASSERT_TRUE(second);
    EXPECT_TRUE(*second);
    EXPECT_TRUE(_readThroughGame.empty());
    auto stats = ahead->stats();
    EXPECT_EQ(1, stats.readmitted);
    EXPECT_EQ(2, stats.taken);
    EXPECT_EQ(pixelsHeld(64, 64), stats.mostMadeBytes) << "what is taken is no longer counted as held for the load";
    EXPECT_EQ(0u, _budget->reserved());
}

TEST_F(TexturesDecodedAhead, a_texture_larger_than_the_budget_is_decoded_where_it_is_asked_for_and_holds_nothing) {
    mountGlobal({tga("wall", 64, 64)});
    auto ahead = decodeAhead(view(), pixelsHeld(64, 64) / 2);
    ahead->request("wall", TextureUsage::MainTex, _through);
    settle();
    EXPECT_EQ(0u, _budget->reserved());
    _textures->adopt(ahead);
    std::uint64_t heldAsGiven = 0;
    TextureThreadsGL::given = [this, &heldAsGiven]() {
        heldAsGiven = _textures->memoryDecodedHere().reserved();
    };

    auto wall = _textures->poll("wall", TextureUsage::MainTex);

    ASSERT_TRUE(wall) << "it is not come back for: no worker will ever decode it";
    EXPECT_TRUE(*wall);
    EXPECT_EQ(1, ahead->stats().oversized);
    EXPECT_EQ(0u, _budget->reserved());
    EXPECT_EQ(pixelsHeld(64, 64), heldAsGiven) << "what it is decoded into is counted, apart from what is decoded ahead";
    EXPECT_EQ(0u, _textures->memoryDecodedHere().reserved()) << "and let go once the texture is the cache's";
}

TEST_F(TexturesDecodedAhead, something_more_urgent_starts_between_two_textures) {
    mountGlobal({tga("wall"), tga("floor"), tga("roof")});
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release);
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    ahead->request("floor", TextureUsage::MainTex, _through);
    ahead->request("roof", TextureUsage::MainTex, _through);
    EXPECT_EQ(1, _jobs->stats().pending[1]) << "one job at a time is with the one worker";
    // Asked for once the first texture's job is queued.
    std::atomic_int decodedBefore {-1};
    JobRequest urgent;
    urgent.priority = JobPriority::Demand;
    submitJob(*_jobs, std::move(urgent), [&ahead, &decodedBefore](const JobContext &) {
        decodedBefore = ahead->stats().untaken;
    });

    release.open();
    settle();

    EXPECT_EQ(0, decodedBefore.load()) << "it ran before any texture";
    EXPECT_EQ(3, ahead->stats().untaken);
}

TEST_F(TexturesDecodedAhead, ending_it_lets_go_of_what_was_decoded_and_of_what_a_running_job_goes_on_to_make) {
    mountGlobal({tga("wall"), tga("floor")});
    auto ahead = decodeAhead(view());
    ahead->request("wall", TextureUsage::MainTex, _through);
    settle();
    ASSERT_GT(_budget->reserved(), 0u);
    test::Gate release;
    OpensOnLeaving opens {release};
    holdWorker(release);
    ahead->request("floor", TextureUsage::MainTex, _through);
    _textures->adopt(ahead);

    _textures->endPreparation();
    EXPECT_EQ(0u, _budget->reserved()) << "what was made is let go at once, not when the last job ends";
    ahead->request("roof", TextureUsage::MainTex, _through);
    release.open();
    settle();

    EXPECT_EQ(0u, _budget->reserved());
    EXPECT_EQ(0, _jobs->stats().pending[1]);
    EXPECT_TRUE(_textures->get("floor", TextureUsage::MainTex)) << "and the game decodes what it asks for itself";
    EXPECT_EQ(1, readThroughGame("floor", ResType::Tga));
}

TEST_F(TexturesDecodedAhead, a_texture_whose_sources_throw_as_a_worker_asks_them_is_left_to_the_caller_and_the_next_is_decoded) {
    mountGlobal({tga("wall"), tga("floor")});
    // The cache holds the wall: a worker asks the sources whether the
    // destination would read it as the cache did, and they throw.
    ASSERT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    auto ahead = decodeAhead(view());
    auto throwing = readingAs(_through);
    ON_CALL(*throwing, locate(_)).WillByDefault([](const ResourceId &) -> std::optional<ResourceSourceRef> {
        throw std::runtime_error("the sources cannot be asked");
    });
    ON_CALL(*throwing, find(_)).WillByDefault([](const ResourceId &) -> std::optional<Resource> {
        throw std::runtime_error("the sources cannot be asked");
    });

    ahead->request("wall", TextureUsage::MainTex, throwing);
    settle();
    ahead->request("floor", TextureUsage::MainTex, _through);
    settle();

    EXPECT_EQ(TexturePreparation::Look::Kind::DecodedHere, ahead->look(kWall, false).kind) << "it is not left as being decoded for ever";
    EXPECT_EQ(1, ahead->stats().failed);
    EXPECT_EQ(TexturePreparation::Look::Kind::Made, ahead->look(TexturePreparation::Key {"floor", TextureUsage::MainTex}, false).kind) << "and the workers go on to the next";
    EXPECT_EQ(pixelsHeld(2, 2), _budget->reserved()) << "nothing is held for the one that failed";
}

TEST_F(TexturesDecodedAhead, ending_it_while_a_worker_reads_a_texture_keeps_what_the_read_holds_until_it_ends_and_nothing_after) {
    mountGlobal({tga("wall", 8, 8)});
    auto ahead = decodeAhead(view());
    // The worker is held in the middle of reading the file.
    test::Gate reading;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto held = readingAs(_through);
    auto inner = _through;
    ON_CALL(*held, find(_)).WillByDefault([inner, &reading, &release](const ResourceId &id) {
        if (id.type == ResType::Tga) {
            reading.open();
            release.wait();
        }
        return inner->find(id);
    });
    ahead->request("wall", TextureUsage::MainTex, held);
    reading.wait();
    const auto heldForTheFile = _budget->reserved();
    ASSERT_GT(heldForTheFile, 0u) << "the file is held for before it is read";
    _textures->adopt(ahead);

    _textures->endPreparation();
    EXPECT_EQ(heldForTheFile, _budget->reserved()) << "what the worker is reading into is not let go under it";
    release.open();
    settle();

    EXPECT_EQ(0u, _budget->reserved()) << "and goes when the read ends";
    EXPECT_EQ(0, ahead->stats().untaken) << "what it made is not kept";
    EXPECT_EQ(TexturePreparation::Look::Kind::DecodedHere, ahead->look(kWall, false).kind) << "nor there to be taken";
    EXPECT_TRUE(_textures->get("wall", TextureUsage::MainTex));
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga)) << "the game decodes it itself";
}

TEST_F(TexturesDecodedAhead, a_model_naming_more_textures_than_one_step_can_visit_is_taken_in_over_several_steps) {
    // A hundred thousand meshes naming four textures between them: more
    // names than a step of two milliseconds can so much as look at.
    const std::vector<std::string> names {"wall", "floor", "roof", "door"};
    mountGlobal({tga("wall"), tga("floor"), tga("roof"), tga("door")});
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false);
    for (int i = 0; i < 100000; ++i) {
        auto child = std::make_shared<ModelNode>(i + 1, "mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
        auto mesh = std::make_shared<ModelNode::TriangleMesh>();
        mesh->diffuseMap = names[i % names.size()];
        child->setMesh(std::move(mesh));
        root->addChild(child);
    }
    auto room = std::make_shared<Model>("room", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto ahead = decodeAhead(view());
    ahead->request(*room, _through);
    settle();
    _textures->adopt(ahead);

    int steps = 0;
    bool all = false;
    while (!all && steps < 200) {
        all = _textures->poll(room, std::chrono::steady_clock::now() + std::chrono::milliseconds(2));
        ++steps;
    }

    EXPECT_TRUE(all) << "each step goes on from where the last one stopped";
    EXPECT_EQ(4, ahead->stats().taken);
    EXPECT_TRUE(_readThroughGame.empty());
}

namespace {

/** The root of a model with a mesh for each texture named. */
std::shared_ptr<ModelNode> rootNaming(const std::vector<std::string> &textures) {
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false);
    for (size_t i = 0; i < textures.size(); ++i) {
        auto child = std::make_shared<ModelNode>(static_cast<uint16_t>(i + 1), "mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
        auto mesh = std::make_shared<ModelNode::TriangleMesh>();
        mesh->diffuseMap = textures[i];
        child->setMesh(std::move(mesh));
        root->addChild(child);
    }
    return root;
}

std::shared_ptr<Model> roomNaming(const std::vector<std::string> &textures) {
    return std::make_shared<Model>("room", 0, rootNaming(textures), std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
}

} // namespace

// What a model is left with is that model's. A step with no time looks at
// nothing, and leaves every name to come back for.
TEST_F(TexturesDecodedAhead, a_model_made_where_one_come_back_for_was_is_taken_in_by_its_own_names) {
    mountGlobal({tga("wall"), tga("floor")});
    // One place for two models, one after the other.
    alignas(Model) std::byte place[sizeof(Model)];
    auto at = [&place](const std::vector<std::string> &textures) {
        return std::shared_ptr<Model>(
            new (place) Model("room", 0, rootNaming(textures), std::vector<std::shared_ptr<Animation>>(), "", 1.0f),
            [](Model *model) { model->~Model(); });
    };
    auto first = at({"wall"});
    ASSERT_FALSE(_textures->poll(first, std::chrono::steady_clock::now()));
    first.reset();
    auto second = at({"floor"});

    EXPECT_TRUE(_textures->poll(second, std::chrono::steady_clock::now() + std::chrono::seconds(10)));

    EXPECT_EQ(1, readThroughGame("floor", ResType::Tga)) << "the texture it names is taken in";
    EXPECT_EQ(0, readThroughGame("wall", ResType::Tga)) << "and not what the model that was there before it was left with";
}

TEST_F(TexturesDecodedAhead, a_model_read_again_under_its_name_is_taken_in_by_its_own_names) {
    mountGlobal({tga("wall"), tga("floor")});
    auto first = roomNaming({"wall"});
    ASSERT_FALSE(_textures->poll(first, std::chrono::steady_clock::now()));
    // Read again as its sources give it now, while something still shows the first.
    auto second = roomNaming({"floor"});

    EXPECT_TRUE(_textures->poll(second, std::chrono::steady_clock::now() + std::chrono::seconds(10)));
    EXPECT_EQ(1, readThroughGame("floor", ResType::Tga));
    EXPECT_EQ(0, readThroughGame("wall", ResType::Tga)) << "the first model's list is the first model's";

    EXPECT_TRUE(_textures->poll(first, std::chrono::steady_clock::now() + std::chrono::seconds(10)));
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga));
}

TEST_F(TexturesDecodedAhead, a_model_come_back_for_is_taken_in_anew_once_the_load_it_was_part_of_has_ended_and_as_the_game_reads_it_now) {
    mountGlobal({tga("wall"), tga("floor")});
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false);
    auto child = std::make_shared<ModelNode>(1, "mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
    auto mesh = std::make_shared<ModelNode::TriangleMesh>();
    mesh->diffuseMap = "wall";
    mesh->lightmap = "floor";
    child->setMesh(std::move(mesh));
    root->addChild(child);
    auto room = std::make_shared<Model>("room", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    auto ahead = decodeAhead(view());
    // The wall is decoded; the one worker is held in the middle of the floor.
    test::Gate reading;
    test::Gate release;
    OpensOnLeaving opens {release};
    auto held = readingAs(_through);
    auto inner = _through;
    ON_CALL(*held, find(_)).WillByDefault([inner, &reading, &release](const ResourceId &id) {
        if (id == ResourceId("floor", ResType::Tga)) {
            reading.open();
            release.wait();
        }
        return inner->find(id);
    });
    ahead->request(*room, held);
    reading.wait();
    _textures->adopt(ahead);
    ASSERT_FALSE(_textures->poll(room, std::chrono::steady_clock::now() + std::chrono::seconds(10))) << "the wall is taken in, the floor come back for";
    ASSERT_EQ(1, ahead->stats().taken);

    // The load ends and the game's sources change under the wall.
    _textures->endPreparation();
    release.open();
    settle();
    _sources.addMemRIM(rimOf({tga("wall", 4, 4)}), ResourceOwner::ActiveModule);

    EXPECT_TRUE(_textures->poll(room, std::chrono::steady_clock::now() + std::chrono::seconds(10))) << "every name is looked at again, not the floor alone";
    EXPECT_EQ(1, readThroughGame("floor", ResType::Tga)) << "the game decodes the floor itself";
    EXPECT_EQ(1, readThroughGame("wall", ResType::Tga)) << "and the wall, as it reads it now";
    auto wall = _textures->get("wall", TextureUsage::MainTex);
    ASSERT_TRUE(wall);
    EXPECT_EQ(4, wall->width());
}
