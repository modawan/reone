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

#include <cstring>
#include <map>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/audio/clip.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/resource/format/erfwriter.h"
#include "reone/resource/format/rimwriter.h"
#include "reone/resource/provider/audioclips.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/replacementresources.h"
#include "reone/resource/replacements.h"
#include "reone/system/jobs.h"
#include "reone/system/memorybudget.h"
#include "reone/system/stream/memoryoutput.h"
#include "reone/system/threadutil.h"

#include "../../fixtures/gl.h"
#include "../../fixtures/modelfiles.h"
#include "../../fixtures/resource.h"
#include "../../fixtures/system.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::NiceMock;

namespace {

struct NamedModel {
    std::string resRef;
    test::ModelFiles files;
};

NamedModel model(const std::string &resRef, const std::string &builtOn = "NULL", uint32_t controllerValues = 0, uint16_t vertices = 0) {
    return NamedModel {resRef, test::modelFiles(resRef, builtOn, controllerValues, vertices)};
}

// What reading a model holds for its files: each is read into a block of its
// own.
std::uint64_t filesHeld(const test::ModelFiles &files) {
    return heapBytes(files.mdl.size()) + heapBytes(files.mdx.size());
}

ByteBuffer erfOf(const std::vector<NamedModel> &models) {
    ErfWriter writer;
    for (const auto &model : models) {
        writer.add(ErfWriter::Resource {model.resRef, ResType::Mdl, model.files.mdl});
        writer.add(ErfWriter::Resource {model.resRef, ResType::Mdx, model.files.mdx});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

ByteBuffer erfWith(const std::string &resRef, ResType type, const std::string &data) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, type, ByteBuffer(data.begin(), data.end())});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

ByteBuffer rimOf(const std::vector<NamedModel> &models) {
    RimWriter writer;
    for (const auto &model : models) {
        writer.add(RimWriter::Resource {model.resRef, ResType::Mdl, model.files.mdl});
        writer.add(RimWriter::Resource {model.resRef, ResType::Mdx, model.files.mdx});
    }
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(stream);
    return buffer;
}

// Waits until the one worker of a service has run every job handed over so
// far, through the lane least likely to be full: a test may fill the others.
void drain(JobService &jobs) {
    JobRequest request;
    request.priority = JobPriority::Speculative;
    jobs.wait(submitJob(jobs, std::move(request), [](const JobContext &) {}));
}

// Opens a gate on the way out of a test, however it leaves: a worker held on
// it is let go before the workers are waited for.
struct OpensOnLeaving {
    test::Gate &gate;
    ~OpensOnLeaving() { gate.open(); }
};

// The world the fixture's jobs are asked for.
constexpr std::uint64_t kWorld = 1;

} // namespace

// Models read ahead through a list detached from the game's, and then asked
// for from the game's. The game's list counts what is read through it: a
// model taken as a worker read it is not read through the game's list at all.
class ModelsReadAhead : public testing::Test {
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
        makeModels(Models::kPreparationMemoryLimit);
    }

    void TearDown() override {
        // Before the workers, which it cancels its jobs on.
        _models.reset();
    }

    void makeModels(std::uint64_t memoryLimit) {
        _models = std::make_unique<Models>(_textures, _game, &_jobs, memoryLimit);
    }

    void mountGlobal(const std::vector<NamedModel> &models) {
        _sources.addMemERF(erfOf(models), ResourceOwner::Global);
    }

    std::shared_ptr<IResources> view() {
        return _sources.detached({ResourceOwner::ActiveModule, ResourceOwner::ActiveModuleState});
    }

    /// A view with a module's archive mounted in it, as preparing the module mounts it.
    std::shared_ptr<IResources> viewWithModule(const std::vector<NamedModel> &models) {
        auto prepared = view();
        auto firstMount = prepared->mountToken();
        prepared->addMemRIM(rimOf(models), ResourceOwner::ActiveModule);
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

    std::shared_ptr<ModelPreparation> readAhead(const std::vector<std::string> &names, std::shared_ptr<IResources> through) {
        return _models->readAhead(std::move(through), names, kWorld);
    }

    /// Waits until the one worker has run every job handed over so far.
    void settle() {
        JobRequest request;
        request.world = kWorld;
        _jobs.wait(submitJob(_jobs, std::move(request), [](const JobContext &) {}));
    }

    /// Holds the one worker until the gate opens.
    void holdWorker(test::Gate &release) {
        auto started = std::make_shared<test::Gate>();
        JobRequest request;
        request.world = kWorld;
        submitJob(_jobs, std::move(request), [started, &release](const JobContext &) {
            started->open();
            release.wait();
        });
        started->wait();
    }

    /// What reading the model holds once it is read, with nothing else held.
    int readThroughGame(const std::string &resRef, ResType type) const {
        return static_cast<int>(std::count(_readThroughGame.begin(), _readThroughGame.end(), ResourceId(resRef, type)));
    }

    ResourceReplacements _replacements;
    ReplacementResources _sources {std::make_unique<Resources>(), _replacements};
    NiceMock<MockResources> _game;
    std::vector<ResourceId> _readThroughGame;
    std::vector<ResourceContainerPair> _moduleMounts;

    GraphicsOptions _options;
    JobService _jobs {[]() {
        JobServiceOptions options;
        options.workers = 1;
        return options;
    }()};
    resource::Textures _textures {_options, _game, &_jobs};
    std::unique_ptr<Models> _models;
};

TEST_F(ModelsReadAhead, the_textures_a_room_read_ahead_is_drawn_with_are_decoded_ahead_with_it) {
    mountGlobal({NamedModel {"room_a", test::modelFiles("room_a", "NULL", 0, 3, "wall")}});
    // An uncompressed TGA of one pixel.
    std::string tga(18 + 3, '\0');
    tga[2] = 2;
    tga[12] = 1;
    tga[14] = 1;
    tga[16] = 24;
    _sources.addMemERF(erfWith("wall", ResType::Tga, tga), ResourceOwner::Global);

    auto reading = readAhead({"room_a"}, view());
    settle();
    settle();

    ASSERT_TRUE(reading->textures());
    auto stats = reading->textures()->stats();
    EXPECT_EQ(1, stats.textures);
    EXPECT_EQ(1, stats.untaken) << "decoded by the time the room is asked for";
    const auto held = _models->preparationMemory().reserved();
    _models->adopt(reading);
    _models->endPreparation();
    EXPECT_EQ(held - heapBytes(3), _models->preparationMemory().reserved()) << "ending the reading lets go of the textures nobody took";
}

TEST_F(ModelsReadAhead, a_room_another_is_built_on_is_read_by_its_own_job_and_has_its_textures_asked_for) {
    mountGlobal({model("room_a", "room_b"), NamedModel {"room_b", test::modelFiles("room_b", "NULL", 0, 3, "wall")}});

    // The one worker comes to the second room first as what the first is
    // built on, and of such a model no texture is asked for.
    auto reading = readAhead({"room_a", "room_b"}, view());
    settle();
    settle();

    EXPECT_EQ(2, reading->stats().models);
    ASSERT_TRUE(reading->textures());
    EXPECT_EQ(1, reading->textures()->stats().textures);
}

TEST_F(ModelsReadAhead, a_reading_let_go_of_lets_go_of_its_textures_though_a_job_reading_a_model_holds_them_still) {
    mountGlobal({NamedModel {"room_a", test::modelFiles("room_a", "NULL", 0, 3, "wall")}});
    // An uncompressed TGA of one pixel.
    std::string tga(18 + 3, '\0');
    tga[2] = 2;
    tga[12] = 1;
    tga[14] = 1;
    tga[16] = 24;
    _sources.addMemERF(erfWith("wall", ResType::Tga, tga), ResourceOwner::Global);
    auto reading = readAhead({"room_a"}, view());
    settle();
    settle();
    // Held as a job in the middle of a model holds them.
    auto textures = reading->textures();
    ASSERT_EQ(1, textures->stats().untaken);

    reading.reset();

    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

TEST_F(ModelsReadAhead, a_model_read_ahead_is_taken_without_being_read_again) {
    mountGlobal({model("room_a")});
    auto through = viewWithModule({model("room_b")});
    std::weak_ptr<IResources> throughAlive = through;

    auto reading = readAhead({"room_a", "Room_B", "ROOM_A"}, std::move(through));
    settle();
    ASSERT_EQ(2, reading->stats().models) << "a room named twice is read once";
    ASSERT_TRUE(throughAlive.expired()) << "the list the models were read through does not outlast the reading";
    adoptModule();
    _models->adopt(reading);
    auto roomA = _models->get("room_a");
    auto roomB = _models->get("room_b");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(roomB);
    EXPECT_EQ("room_a", roomA->name());
    EXPECT_EQ("room_b", roomB->name());
    EXPECT_TRUE(_readThroughGame.empty()) << "neither the global model nor the module's was read a second time";
    EXPECT_EQ(2, reading->stats().taken);
    EXPECT_EQ(roomA, _models->get("room_a")) << "and it is the cache that serves it from here";
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

TEST_F(ModelsReadAhead, a_model_the_cache_holds_as_the_destination_would_read_it_is_not_read_ahead) {
    mountGlobal({model("room_a"), model("room_b")});
    auto heldA = _models->get("room_a");
    ASSERT_TRUE(_models->get("room_b"));
    _readThroughGame.clear();

    // The destination's archive has a room_b of its own.
    auto reading = readAhead({"room_a", "room_b"}, viewWithModule({NamedModel {"room_b", test::modelFiles("module_b")}}));
    settle();
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.held);
    EXPECT_EQ(1, stats.models) << "only the room the destination reads from elsewhere is read";
    adoptModule();
    _models->adopt(reading);

    EXPECT_EQ(heldA, _models->get("room_a")) << "the cache serves the model it holds";
    auto roomB = _models->get("room_b");
    ASSERT_TRUE(roomB);
    EXPECT_EQ("module_b", roomB->name());
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(1, reading->stats().taken);
}

// A destination the game has been to has every room of it held: nothing is
// read ahead, so no reading is begun and no worker is given anything.
TEST_F(ModelsReadAhead, a_destination_whose_every_room_the_cache_holds_is_given_no_reading) {
    mountGlobal({model("room_a"), model("room_b")});
    auto heldA = _models->get("room_a");
    auto heldB = _models->get("room_b");
    _readThroughGame.clear();
    const auto done = _jobs.stats().done;

    auto reading = readAhead({"room_a", "ROOM_B"}, view());
    settle();

    EXPECT_FALSE(reading);
    EXPECT_EQ(done + 1, _jobs.stats().done) << "the workers ran the job that waits for them, and no other";
    _models->adopt(reading);
    auto roomA = _models->poll("room_a");
    auto roomB = _models->poll("room_b");
    ASSERT_TRUE(roomA && roomB) << "a room the cache holds is not come back for";
    EXPECT_EQ(heldA, *roomA);
    EXPECT_EQ(heldB, *roomB);
    EXPECT_TRUE(_readThroughGame.empty());
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// With no reading there is no worker to give a room to: one held when the
// destination was prepared and replaced before it is asked for is read where
// it is asked for, and not come back for.
TEST_F(ModelsReadAhead, a_room_held_when_nothing_was_read_ahead_and_replaced_since_is_read_where_it_is_asked_for) {
    mountGlobal({model("room_a")});
    ASSERT_TRUE(_models->get("room_a"));
    auto reading = readAhead({"room_a"}, view());
    ASSERT_FALSE(reading);
    _models->adopt(reading);
    _replacements.replaceResource(ResourceId("room_a", ResType::Mdl), test::modelFiles("replaced_a").mdl);
    _readThroughGame.clear();

    auto room = _models->poll("room_a");

    ASSERT_TRUE(room);
    ASSERT_TRUE(*room);
    EXPECT_EQ("replaced_a", (*room)->name());
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
}

TEST_F(ModelsReadAhead, a_model_whose_file_was_replaced_since_is_read_again) {
    mountGlobal({model("room_a"), model("room_b")});
    auto reading = readAhead({"room_a", "room_b"}, view());
    settle();

    // One has its MDL replaced, the other its MDX.
    _replacements.replaceResource(ResourceId("room_a", ResType::Mdl), test::modelFiles("replaced_a").mdl);
    _replacements.replaceResource(ResourceId("room_b", ResType::Mdx), ByteBuffer(4, '\0'));
    _models->adopt(reading);
    auto roomA = _models->get("room_a");
    auto roomB = _models->get("room_b");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(roomB);
    EXPECT_EQ("replaced_a", roomA->name());
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("room_b", ResType::Mdx));
    EXPECT_EQ(0, reading->stats().taken) << "a model read from sources the game no longer reads is let go, not taken";
    EXPECT_EQ(0u, _models->preparationMemory().reserved()) << "what was read ahead and not used is let go";
}

TEST_F(ModelsReadAhead, a_model_keeps_what_was_read_ahead_when_only_the_model_it_is_built_on_changed) {
    mountGlobal({model("base"), model("child", "base")});
    auto reading = readAhead({"child"}, view());
    settle();
    ASSERT_EQ(2, reading->stats().models) << "the model it is built on is read ahead with it";

    _replacements.replaceResource(ResourceId("base", ResType::Mdl), test::modelFiles("new_base").mdl);
    _models->adopt(reading);
    auto child = _models->get("child");

    ASSERT_TRUE(child);
    ASSERT_TRUE(child->superModel());
    EXPECT_EQ("new_base", child->superModel()->name());
    EXPECT_EQ(0, readThroughGame("child", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl));

    // The model is only as current as the one it is built on.
    _replacements.replaceResource(ResourceId("base", ResType::Mdl), test::modelFiles("newer_base").mdl);
    EXPECT_EQ("newer_base", _models->get("child")->superModel()->name());
}

namespace {

// A view that counts the MDLs read through it.
struct CountingView {
    std::shared_ptr<IResources> through;
    std::shared_ptr<NiceMock<MockResources>> view {std::make_shared<NiceMock<MockResources>>()};
    std::mutex mutex;
    std::vector<std::string> mdls;

    explicit CountingView(std::shared_ptr<IResources> through_) :
        through(std::move(through_)) {
        ON_CALL(*view, size(_)).WillByDefault([this](const ResourceId &id) { return through->size(id); });
        ON_CALL(*view, locate(_)).WillByDefault([this](const ResourceId &id) { return through->locate(id); });
        ON_CALL(*view, find(_)).WillByDefault([this](const ResourceId &id) {
            if (id.type == ResType::Mdl) {
                std::lock_guard<std::mutex> lock {mutex};
                mdls.push_back(id.resRef.value());
            }
            return through->find(id);
        });
    }

    int read(const std::string &resRef) {
        std::lock_guard<std::mutex> lock {mutex};
        return static_cast<int>(std::count(mdls.begin(), mdls.end(), resRef));
    }
};

} // namespace

// The cache holds the model two rooms are built on, as the destination would
// read it: the workers read the rooms and leave that model to the cache, and
// both rooms are built on the one it holds.
TEST_F(ModelsReadAhead, rooms_built_on_a_model_the_cache_holds_are_read_ahead_without_it) {
    mountGlobal({model("base"), model("earlier", "base"), model("room_a", "base"), model("room_b", "base")});
    auto base = _models->get("earlier")->superModel();
    ASSERT_TRUE(base);
    CountingView counting(view());
    auto reading = readAhead({"room_a", "room_b"}, counting.view);
    settle();
    _models->adopt(reading);

    auto roomA = _models->poll("room_a");
    auto roomB = _models->poll("room_b");

    ASSERT_TRUE(roomA && *roomA);
    ASSERT_TRUE(roomB && *roomB);
    EXPECT_EQ(base, (*roomA)->superModel());
    EXPECT_EQ(base, (*roomB)->superModel());
    EXPECT_EQ(1, counting.read("room_a"));
    EXPECT_EQ(0, counting.read("base"));
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl)) << "only when the cache first held it";
    auto stats = reading->stats();
    EXPECT_EQ(2, stats.models);
    EXPECT_EQ(2, stats.superModelsHeld);
    EXPECT_EQ(0, stats.untaken);
}

// The cache holds the model a room is built on, and the destination's module
// has its own: the worker reads the module's, and the room is built on it.
TEST_F(ModelsReadAhead, a_room_built_on_a_model_the_destination_reads_from_elsewhere_than_the_cache_did_is_read_ahead_with_it) {
    mountGlobal({model("base"), model("earlier", "base")});
    auto cachedBase = _models->get("earlier")->superModel();
    auto through = viewWithModule({model("base"), model("room_a", "base")});
    auto reading = readAhead({"room_a"}, through);
    settle();
    adoptModule();
    _models->adopt(reading);

    auto roomA = _models->poll("room_a");

    ASSERT_TRUE(roomA && *roomA);
    ASSERT_TRUE((*roomA)->superModel());
    EXPECT_NE(cachedBase, (*roomA)->superModel());
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl)) << "only when the cache first held it";
    auto stats = reading->stats();
    EXPECT_EQ(2, stats.models);
    EXPECT_EQ(0, stats.superModelsHeld);
    EXPECT_EQ(2, stats.taken);
}

TEST_F(ModelsReadAhead, a_model_read_ahead_from_an_archive_the_game_mounted_afresh_is_read_again) {
    auto archive = rimOf({model("room_b")});
    auto through = view();
    through->addMemRIM(archive, ResourceOwner::ActiveModule);
    auto reading = readAhead({"room_b"}, std::move(through));
    settle();

    // The same bytes, and a mount of the game's own all the same.
    _sources.addMemRIM(archive, ResourceOwner::ActiveModule);
    _models->adopt(reading);
    auto roomB = _models->get("room_b");

    ASSERT_TRUE(roomB);
    EXPECT_EQ(1, readThroughGame("room_b", ResType::Mdl));
    EXPECT_EQ(0, reading->stats().untaken);
}

TEST_F(ModelsReadAhead, a_model_missing_when_read_ahead_and_mounted_since_is_found) {
    auto reading = readAhead({"room_c"}, view());
    settle();

    mountGlobal({model("room_c")});
    _models->adopt(reading);

    EXPECT_TRUE(_models->get("room_c"));
}

TEST_F(ModelsReadAhead, a_model_no_worker_has_started_is_read_where_it_is_asked_for_and_by_no_worker_after) {
    mountGlobal({model("room_a")});
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    holdWorker(release);

    auto reading = readAhead({"room_a"}, view());
    _models->adopt(reading);
    auto roomA = _models->get("room_a");

    ASSERT_TRUE(roomA);
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    release.open();
    settle();
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.notStarted);
    EXPECT_EQ(0, stats.untaken) << "the job found the model spoken for and left it";
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

TEST_F(ModelsReadAhead, a_model_whose_job_the_workers_turn_away_is_read_where_it_is_asked_for) {
    mountGlobal({model("room_a"), model("room_b")});
    // One worker, held, and room for one job more at the transition's priority.
    test::Gate release;
    JobService jobs([]() {
        JobServiceOptions options;
        options.workers = 1;
        options.maxPending = {1, 1, 1};
        return options;
    }());
    OpensOnLeaving releaseOnLeaving {release};
    auto started = std::make_shared<test::Gate>();
    JobRequest held;
    held.priority = JobPriority::Demand;
    submitJob(jobs, std::move(held), [started, &release](const JobContext &) {
        started->open();
        release.wait();
    });
    started->wait();
    Models models(_textures, _game, &jobs);

    auto reading = models.readAhead(view(), {"room_a", "room_b"}, kWorld);
    models.adopt(reading);
    auto roomA = models.get("room_a");
    auto roomB = models.get("room_b");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(roomB);
    EXPECT_EQ(2, reading->stats().notStarted) << "neither was waited for";
    EXPECT_EQ(1, readThroughGame("room_b", ResType::Mdl));
    release.open();
    models.endPreparation();
    reading.reset();
    drain(jobs);
    EXPECT_EQ(0u, models.preparationMemory().reserved());
}

namespace {

// A view whose read of one model's MDL waits on a gate, so that the worker
// reading that model is held in the middle of it.
struct HeldRead {
    std::shared_ptr<IResources> through;
    std::shared_ptr<NiceMock<MockResources>> view {std::make_shared<NiceMock<MockResources>>()};
    test::Gate started;
    test::Gate release;
    std::atomic_int reads {0};

    HeldRead(std::shared_ptr<IResources> through_, const std::string &held) :
        through(std::move(through_)) {
        ON_CALL(*view, size(_)).WillByDefault([this](const ResourceId &id) {
            return through->size(id);
        });
        ON_CALL(*view, find(_)).WillByDefault([this, held](const ResourceId &id) {
            ++reads;
            if (id == ResourceId(held, ResType::Mdl)) {
                started.open();
                release.wait();
            }
            return through->find(id);
        });
    }

    ~HeldRead() { release.open(); }
};

} // namespace

TEST_F(ModelsReadAhead, a_model_being_read_is_come_back_for_by_a_poll_and_waited_for_by_get_rather_than_read_twice) {
    mountGlobal({model("room_a"), model("room_b")});
    HeldRead held(view(), "room_a");
    auto reading = readAhead({"room_a", "room_b"}, held.view);
    held.started.wait();
    _models->adopt(reading);

    EXPECT_FALSE(_models->poll("room_a")) << "a poll does not wait for the worker";
    EXPECT_FALSE(_models->poll("room_b")) << "queued behind room_a, and come back for rather than read here";
    EXPECT_EQ(0, reading->stats().waitedFor);

    // Asking with get all the same waits for the worker, which is let go once
    // the asking is seen to wait.
    std::thread opener([&]() {
        while (reading->stats().waitedFor == 0) {
            std::this_thread::yield();
        }
        held.release.open();
    });
    auto roomA = _models->get("room_a");
    opener.join();

    ASSERT_TRUE(roomA);
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, reading->stats().taken);
    settle();
    EXPECT_TRUE(_models->get("room_b"));
    EXPECT_EQ(0, readThroughGame("room_b", ResType::Mdl));
}

// A room's job is queued when the step first polls it, and a worker claims it
// before the step polls again: the step comes back for it, and never waits on
// the worker reading it.
TEST_F(ModelsReadAhead, a_poll_does_not_wait_for_a_room_a_worker_claims_after_the_poll_before) {
    mountGlobal({model("room_a")});
    HeldRead held(view(), "room_a");
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    holdWorker(release);
    auto reading = readAhead({"room_a"}, held.view);
    _models->adopt(reading);

    EXPECT_FALSE(_models->poll("room_a"));
    release.open();
    held.started.wait();
    EXPECT_FALSE(_models->poll("room_a"));
    held.release.open();
    settle();
    auto roomA = _models->poll("room_a");

    ASSERT_TRUE(roomA && *roomA);
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(0, stats.waitedFor);
    EXPECT_EQ(2, stats.cameBack);
    EXPECT_EQ(1, stats.taken);
}

// The poll reads a room itself, as the workers turn away its job and would
// turn it away again; as it does, another room's job starts on the model
// both are built on. The poll comes back for the room rather than wait, and
// keeps the room it read for then.
TEST_F(ModelsReadAhead, a_poll_does_not_wait_for_a_supermodel_a_worker_starts_while_the_poll_reads_its_room) {
    mountGlobal({model("base"), model("room_a", "base"), model("room_b", "base")});
    // One worker, held, with a job queued on the urgent lane and room for no
    // other on either lane once room_b's job is queued.
    test::Gate release;
    JobService jobs([]() {
        JobServiceOptions options;
        options.workers = 1;
        options.maxPending = {1, 1, 1};
        return options;
    }());
    OpensOnLeaving releaseOnLeaving {release};
    auto started = std::make_shared<test::Gate>();
    JobRequest holding;
    holding.priority = JobPriority::Demand;
    submitJob(jobs, std::move(holding), [started, &release](const JobContext &) {
        started->open();
        release.wait();
    });
    started->wait();
    JobRequest filling;
    filling.priority = JobPriority::Demand;
    submitJob(jobs, std::move(filling), [](const JobContext &) {});
    HeldRead held(view(), "base");
    Models models(_textures, _game, &jobs);
    auto reading = models.readAhead(held.view, {"room_b", "room_a"}, kWorld);
    models.adopt(reading);
    ON_CALL(_game, find(ResourceId("room_a", ResType::Mdl))).WillByDefault([&](const ResourceId &id) {
        // room_b's job reads room_b, then base.
        release.open();
        held.started.wait();
        _readThroughGame.push_back(id);
        return _sources.find(id);
    });
    // Should the poll wait, the worker is let go so that the test fails
    // rather than hang.
    std::thread opener([&]() {
        while (reading->stats().waitedFor == 0 && reading->stats().cameBack == 0) {
            std::this_thread::yield();
        }
        held.release.open();
    });

    auto first = models.poll("room_a");
    opener.join();
    EXPECT_FALSE(first);
    EXPECT_EQ(0, reading->stats().waitedFor);
    drain(jobs);
    auto roomA = models.poll("room_a");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(*roomA);
    ASSERT_TRUE((*roomA)->superModel());
    EXPECT_EQ("base", (*roomA)->superModel()->name());
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl)) << "the room read before was kept, not read again";
    EXPECT_EQ(0, readThroughGame("base", ResType::Mdl));
    models.endPreparation();
    reading.reset();
    drain(jobs);
}

// Models whose supermodels lead back to them cannot be made, and asking for
// one returns rather than go round the loop. One built on the loop is made
// without it, as one built on a model that cannot be read is.
TEST_F(ModelsReadAhead, a_model_whose_supermodels_lead_back_to_it_is_none_and_one_built_on_it_is_made_without_it) {
    mountGlobal({model("loop_a", "loop_b"), model("loop_b", "loop_a"), model("self", "self"), model("above", "loop_a")});

    auto above = _models->get("above");
    ASSERT_TRUE(above);
    EXPECT_FALSE(above->superModel());
    EXPECT_FALSE(_models->get("loop_a"));
    EXPECT_FALSE(_models->get("loop_b"));
    EXPECT_FALSE(_models->get("self"));

    // Once one model of the loop is built on something else, the loop is
    // read again.
    _replacements.replaceResource(ResourceId("loop_b", ResType::Mdl), test::modelFiles("loop_b").mdl);
    auto loopA = _models->get("loop_a");
    ASSERT_TRUE(loopA);
    ASSERT_TRUE(loopA->superModel());
    EXPECT_EQ("loop_b", loopA->superModel()->name());
    EXPECT_EQ(loopA->superModel(), _models->get("above")->superModel()->superModel());
}

// Read ahead, a loop is found by the poll as by get, a model built on itself
// too, and rooms that share a model they are built on share the one the
// worker made.
TEST_F(ModelsReadAhead, a_poll_ends_a_loop_of_models_read_ahead_and_rooms_share_the_model_they_are_built_on) {
    mountGlobal({model("loop_a", "loop_b"), model("loop_b", "loop_a"), model("self", "self"), model("base"), model("room_a", "base"), model("room_b", "base")});
    auto reading = readAhead({"loop_a", "self", "room_a", "room_b"}, view());
    settle();
    _models->adopt(reading);

    auto loopA = _models->poll("loop_a");
    ASSERT_TRUE(loopA);
    EXPECT_FALSE(*loopA);
    auto self = _models->poll("self");
    ASSERT_TRUE(self);
    EXPECT_FALSE(*self);
    auto roomA = _models->poll("room_a");
    auto roomB = _models->get("room_b");
    ASSERT_TRUE(roomA);
    ASSERT_TRUE(*roomA);
    ASSERT_TRUE(roomB);
    ASSERT_TRUE((*roomA)->superModel());
    EXPECT_EQ((*roomA)->superModel(), roomB->superModel());
    EXPECT_TRUE(_readThroughGame.empty()) << "none was read again: every model, the loop's too, came from the worker";
    EXPECT_EQ(3, reading->stats().taken) << "the rooms and the model they share are used, and the models of a loop let go";
    EXPECT_EQ(0, reading->stats().untaken);
}

TEST_F(ModelsReadAhead, reading_let_go_of_holds_nothing_once_its_running_job_ends_and_starts_no_other_job) {
    mountGlobal({model("room_a"), model("room_b")});
    HeldRead held(view(), "room_a");
    auto reading = readAhead({"room_a", "room_b"}, held.view);
    held.started.wait();
    EXPECT_GT(_models->preparationMemory().reserved(), 0u) << "a model's files are held from before they are read";

    reading.reset();
    held.release.open();
    settle();

    EXPECT_EQ(0u, _models->preparationMemory().reserved());
    EXPECT_EQ(2, held.reads) << "the job that was running read its model's two files, and the other never started";
}

// Two workers read a room each as the reading is let go. What the first to
// end made goes then, and not when the other ends.
TEST_F(ModelsReadAhead, a_room_a_reading_let_go_finishes_is_let_go_though_another_is_still_read) {
    auto roomB = model("room_b");
    mountGlobal({model("room_a"), roomB});
    JobService jobs(JobServiceOptions {2});
    Models models(_textures, _game, &jobs);
    HeldRead heldA(view(), "room_a");
    HeldRead heldB(heldA.view, "room_b");
    auto reading = models.readAhead(heldB.view, {"room_a", "room_b"}, kWorld);
    heldA.started.wait();
    heldB.started.wait();

    reading.reset();
    heldA.release.open();
    while (jobs.stats().running > 1) {
        std::this_thread::yield();
    }
    EXPECT_EQ(filesHeld(roomB.files), models.preparationMemory().reserved()) << "only what the room still read holds";

    heldB.release.open();
    jobs.shutdown();
    EXPECT_EQ(0u, models.preparationMemory().reserved());
}

// A reading is let go while its job runs, and another reads the same room.
// The job that ran on finishes into the reading it belonged to, and the room
// is taken from the reading after it.
TEST_F(ModelsReadAhead, a_room_a_reading_let_go_finishes_late_is_taken_from_the_reading_after_it) {
    mountGlobal({model("room_a")});
    HeldRead held(view(), "room_a");
    auto first = readAhead({"room_a"}, held.view);
    held.started.wait();
    first.reset();
    auto second = readAhead({"room_a"}, view());
    _models->adopt(second);
    held.release.open();
    settle();

    EXPECT_TRUE(_models->get("room_a"));
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(2, held.reads) << "the job let go read its model's two files, and nothing after";
    auto stats = second->stats();
    EXPECT_EQ(1, stats.taken);
    EXPECT_EQ(0, stats.untaken);
    _models->endPreparation();
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// Each model here is read into more than its files hold: its controller
// values are held as they are read and again as what is made of them.
TEST_F(ModelsReadAhead, a_model_the_budget_has_no_room_for_is_left_to_be_read_where_it_is_asked_for) {
    static constexpr uint32_t kValues = 4096;
    static constexpr std::uint64_t kLimit = 100 * 1024;
    makeModels(kLimit);
    mountGlobal({model("room_a", "NULL", kValues), model("room_b", "NULL", kValues)});

    auto reading = readAhead({"room_a", "room_b"}, view());
    settle();
    auto heldAfterReading = _models->preparationMemory().reserved();
    EXPECT_GT(heldAfterReading, 0u);
    EXPECT_LE(heldAfterReading, kLimit);
    _models->adopt(reading);
    auto roomA = _models->get("room_a");
    EXPECT_EQ(0u, _models->preparationMemory().reserved()) << "a model taken is the cache's, and no longer held here";
    auto roomB = _models->get("room_b");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(roomB);
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.taken);
    EXPECT_EQ(1, stats.noRoom);
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("room_b", ResType::Mdl));
}

TEST_F(ModelsReadAhead, a_model_larger_than_the_budget_is_never_read_ahead_and_is_read_where_it_is_asked_for) {
    static constexpr std::uint64_t kLimit = 8 * 1024;
    makeModels(kLimit);
    mountGlobal({model("room_a", "NULL", 4096)});
    HeldRead through(view(), "none");

    auto reading = readAhead({"room_a"}, through.view);
    settle();
    EXPECT_EQ(0, through.reads) << "its size was asked, and it was not read";
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
    _models->adopt(reading);
    auto roomA = _models->get("room_a");

    ASSERT_TRUE(roomA);
    EXPECT_EQ(1, reading->stats().oversized);
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
}

// A poll for a model whose job is still queued comes back for it, and the job
// goes ahead of work queued before it that is not asked for yet.
TEST_F(ModelsReadAhead, a_poll_makes_a_queued_model_more_urgent_rather_than_read_it) {
    mountGlobal({model("room_a"), model("room_b")});
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    holdWorker(release);
    std::mutex orderMutex;
    std::vector<std::string> order;
    JobRequest earlier;
    earlier.priority = JobPriority::Transition;
    earlier.world = kWorld;
    submitJob(_jobs, std::move(earlier), [&](const JobContext &) {
        std::lock_guard<std::mutex> lock {orderMutex};
        order.push_back("earlier");
    });
    auto through = std::make_shared<NiceMock<MockResources>>();
    auto detached = view();
    ON_CALL(*through, size(_)).WillByDefault([detached](const ResourceId &id) { return detached->size(id); });
    ON_CALL(*through, find(_)).WillByDefault([&, detached](const ResourceId &id) {
        if (id.type == ResType::Mdl) {
            std::lock_guard<std::mutex> lock {orderMutex};
            order.push_back(id.resRef.value());
        }
        return detached->find(id);
    });
    auto reading = readAhead({"room_a", "room_b"}, through);
    _models->adopt(reading);

    EXPECT_FALSE(_models->poll("room_b"));
    EXPECT_FALSE(_models->poll("room_b"));
    release.open();
    settle();
    auto roomB = _models->poll("room_b");

    ASSERT_TRUE(roomB);
    EXPECT_TRUE(*roomB);
    EXPECT_EQ((std::vector<std::string> {"room_b", "earlier", "room_a"}), order);
    EXPECT_EQ(0, readThroughGame("room_b", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.promoted);
    EXPECT_EQ(0, stats.notStarted);
}

// Rooms a load polls for and music are as urgent as each other, and take
// turns: the music waits for one room more than the worker has in hand, not
// for all of them, and the workers have room for it.
TEST_F(ModelsReadAhead, music_asked_for_behind_every_room_a_load_polls_for_is_decoded_after_the_next_one) {
    mountGlobal({model("room_a"), model("room_b"), model("room_c"), model("room_d")});
    _sources.addMemERF(erfWith("music", ResType::Wav, "not a sound"), ResourceOwner::Global);
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    holdWorker(release);
    std::mutex mutex;
    std::vector<int> queuedAsRead;
    auto through = std::make_shared<NiceMock<MockResources>>();
    auto detached = view();
    ON_CALL(*through, size(_)).WillByDefault([detached](const ResourceId &id) { return detached->size(id); });
    ON_CALL(*through, find(_)).WillByDefault([&, detached](const ResourceId &id) {
        if (id.type == ResType::Mdl) {
            std::lock_guard<std::mutex> lock {mutex};
            queuedAsRead.push_back(_jobs.stats().pending[static_cast<int>(JobPriority::Demand)]);
        }
        return detached->find(id);
    });
    _models->adopt(readAhead({"room_a", "room_b", "room_c", "room_d"}, through));
    for (const auto &room : {"room_a", "room_b", "room_c", "room_d"}) {
        EXPECT_FALSE(_models->poll(room));
    }
    Resources streams;
    MockClock clock;
    AudioClips clips(_sources, streams, &_jobs, &clock);

    auto music = clips.request("music");
    EXPECT_FALSE(music->poll());
    release.open();
    drain(_jobs);

    // The rooms left and the music, then the rooms alone.
    EXPECT_EQ((std::vector<int> {4, 2, 1, 0}), queuedAsRead);
    EXPECT_TRUE(music->poll());
}

// A model whose job the workers turned away is given to a worker again for a
// poll, through the sources the game reads.
TEST_F(ModelsReadAhead, a_poll_gives_a_model_whose_job_the_workers_turned_away_to_a_worker_again) {
    mountGlobal({model("room_a"), model("room_b")});
    test::Gate release;
    JobService jobs([]() {
        JobServiceOptions options;
        options.workers = 1;
        options.maxPending = {1, 1, 1};
        return options;
    }());
    OpensOnLeaving releaseOnLeaving {release};
    auto started = std::make_shared<test::Gate>();
    JobRequest held;
    held.priority = JobPriority::Demand;
    submitJob(jobs, std::move(held), [started, &release](const JobContext &) {
        started->open();
        release.wait();
    });
    started->wait();
    Models models(_textures, _game, &jobs);
    auto reading = models.readAhead(view(), {"room_a", "room_b"}, kWorld);
    models.adopt(reading);

    EXPECT_FALSE(models.poll("room_b"));
    release.open();
    drain(jobs);
    auto roomB = models.poll("room_b");

    ASSERT_TRUE(roomB);
    EXPECT_TRUE(*roomB);
    EXPECT_EQ(0, readThroughGame("room_b", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.readmitted);
    EXPECT_EQ(0, stats.notStarted);
    models.endPreparation();
    reading.reset();
    drain(jobs);
    EXPECT_EQ(0u, models.preparationMemory().reserved());
}

// A model the budget turned away is read where a poll asks for it, though
// what is being read may yet make room: coming back for it would give a
// frame to each such model.
TEST_F(ModelsReadAhead, a_poll_reads_a_model_the_budget_turned_away_where_it_is_asked_for) {
    static constexpr uint32_t kValues = 4096;
    static constexpr std::uint64_t kLimit = 100 * 1024;
    makeModels(kLimit);
    mountGlobal({model("room_a", "NULL", kValues), model("room_b", "NULL", kValues), model("room_c")});
    HeldRead held(view(), "room_c");
    auto reading = readAhead({"room_a", "room_b", "room_c"}, held.view);
    held.started.wait();
    _models->adopt(reading);

    auto roomB = _models->poll("room_b");
    held.release.open();
    settle();

    ASSERT_TRUE(roomB);
    EXPECT_TRUE(*roomB) << "read here while room_c was being read";
    EXPECT_EQ(1, readThroughGame("room_b", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.noRoom);
    EXPECT_EQ(0, stats.readmitted);
    EXPECT_EQ(0, stats.cameBack);
}

// A room read ahead holds what the budget has, and the model it is built on
// was turned away for want of it: the poll reads the supermodel itself.
TEST_F(ModelsReadAhead, a_poll_reads_a_supermodel_itself_when_only_the_room_built_on_it_holds_the_budget) {
    static constexpr uint32_t kValues = 4096;
    static constexpr std::uint64_t kLimit = 100 * 1024;
    makeModels(kLimit);
    mountGlobal({model("base", "NULL", kValues), model("room_a", "base", kValues)});
    auto reading = readAhead({"room_a"}, view());
    settle();
    _models->adopt(reading);

    auto roomA = _models->poll("room_a");

    ASSERT_TRUE(roomA);
    ASSERT_TRUE(*roomA);
    ASSERT_TRUE((*roomA)->superModel());
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl));
    EXPECT_EQ(1, reading->stats().noRoom);
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// A model larger than the budget is read where a poll asks for it.
TEST_F(ModelsReadAhead, a_poll_reads_a_model_larger_than_the_budget_where_it_is_asked_for) {
    static constexpr std::uint64_t kLimit = 8 * 1024;
    makeModels(kLimit);
    mountGlobal({model("room_a", "NULL", 4096)});
    auto reading = readAhead({"room_a"}, view());
    settle();
    _models->adopt(reading);

    auto roomA = _models->poll("room_a");

    ASSERT_TRUE(roomA);
    EXPECT_TRUE(*roomA);
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.oversized);
    EXPECT_EQ(0, stats.readmitted);
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// A loose file can be larger when read than when it was sized. What the
// files were read as is held before the model is made of them: had they been
// held as sized, the model would have fitted.
TEST_F(ModelsReadAhead, files_larger_when_read_than_when_sized_are_held_as_read) {
    static constexpr uint32_t kValues = 4096;
    mountGlobal({model("room_a", "NULL", kValues)});
    std::uint64_t fileBytes = filesHeld(test::modelFiles("room_a", "NULL", kValues));
    std::uint64_t modelBytes = 0;
    {
        auto reading = readAhead({"room_a"}, view());
        settle();
        modelBytes = _models->preparationMemory().reserved();
    }
    makeModels(modelBytes + fileBytes - 1);
    auto through = view();
    auto sizedAsNothing = std::make_shared<NiceMock<MockResources>>();
    ON_CALL(*sizedAsNothing, size(_)).WillByDefault([](const ResourceId &) { return std::optional<std::uint64_t>(0); });
    ON_CALL(*sizedAsNothing, find(_)).WillByDefault([through](const ResourceId &id) { return through->find(id); });
    auto reading = readAhead({"room_a"}, sizedAsNothing);
    settle();
    _models->adopt(reading);

    EXPECT_TRUE(_models->get("room_a"));
    EXPECT_EQ(1, reading->stats().oversized);
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

TEST_F(ModelsReadAhead, a_model_a_worker_could_not_make_is_not_read_again_where_it_is_asked_for) {
    auto unreadable = model("room_a");
    // The root node says it is of a kind no model is made of.
    uint32_t offRoot;
    std::memcpy(&offRoot, &unreadable.files.mdl[52], sizeof(offRoot));
    unreadable.files.mdl[12 + offRoot + 1] = '\x80';
    auto cut = model("room_b");
    cut.files.mdl.resize(cut.files.mdl.size() / 2);
    mountGlobal({unreadable, cut});

    auto reading = readAhead({"room_a", "room_b"}, view());
    settle();
    EXPECT_EQ(0u, _models->preparationMemory().reserved()) << "nothing is held for a model that was not made";
    _models->adopt(reading);

    for (const char *room : {"room_a", "room_b"}) {
        EXPECT_FALSE(_models->get(room));
        EXPECT_EQ(0, readThroughGame(room, ResType::Mdl)) << "the files the worker could not read are not read again";
    }
    EXPECT_EQ(2, reading->stats().taken);
}

namespace {

// A view that answers through another until it is told to fail, and then
// throws from the lookup it was told to.
struct FailingView {
    std::shared_ptr<IResources> through;
    std::shared_ptr<NiceMock<MockResources>> view {std::make_shared<NiceMock<MockResources>>()};
    int sizesAnswered {0};

    explicit FailingView(std::shared_ptr<IResources> through_) :
        through(std::move(through_)) {
        ON_CALL(*view, size(_)).WillByDefault([this](const ResourceId &id) {
            return through->size(id);
        });
        ON_CALL(*view, find(_)).WillByDefault([this](const ResourceId &id) {
            return through->find(id);
        });
    }
};

} // namespace

TEST_F(ModelsReadAhead, a_model_whose_reading_throws_what_no_reader_expects_is_left_to_be_read_where_it_is_asked_for) {
    mountGlobal({model("room_a")});
    FailingView failing(view());
    ON_CALL(*failing.view, find(ResourceId("room_a", ResType::Mdl))).WillByDefault([](const ResourceId &) -> std::optional<Resource> {
        throw 7;
    });

    auto reading = readAhead({"room_a"}, failing.view);
    settle();
    EXPECT_EQ(0u, _models->preparationMemory().reserved()) << "what the read held is let go with it";
    _models->adopt(reading);

    EXPECT_TRUE(_models->get("room_a")) << "the model is not waited for, and is read here";
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, reading->stats().failed);
}

// The worker reading a model fails while get waits for it: the waiting
// thread is told, and reads the model itself.
TEST_F(ModelsReadAhead, a_model_whose_reading_fails_while_get_waits_for_it_is_read_where_it_is_asked_for) {
    mountGlobal({model("room_a")});
    FailingView failing(view());
    test::Gate started;
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    ON_CALL(*failing.view, find(ResourceId("room_a", ResType::Mdl))).WillByDefault([&](const ResourceId &) -> std::optional<Resource> {
        started.open();
        release.wait();
        throw std::runtime_error("The archive is gone");
    });
    auto reading = readAhead({"room_a"}, failing.view);
    started.wait();
    _models->adopt(reading);

    std::thread opener([&]() {
        while (reading->stats().waitedFor == 0) {
            std::this_thread::yield();
        }
        release.open();
    });
    auto roomA = _models->get("room_a");
    opener.join();

    EXPECT_TRUE(roomA);
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    auto stats = reading->stats();
    EXPECT_EQ(1, stats.waitedFor);
    EXPECT_EQ(1, stats.failed);
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

TEST_F(ModelsReadAhead, a_model_the_budget_cannot_hold_is_given_up_without_looking_anything_up_again) {
    makeModels(40 * 1024);
    mountGlobal({model("room_a", "NULL", 4096)});
    // Its files are looked up and fit; any lookup after that fails.
    FailingView failing(view());
    ON_CALL(*failing.view, size(_)).WillByDefault([&failing](const ResourceId &id) -> std::optional<std::uint64_t> {
        if (failing.sizesAnswered++ >= 2) {
            throw std::runtime_error("The archive is gone");
        }
        return failing.through->size(id);
    });

    auto reading = readAhead({"room_a"}, failing.view);
    settle();
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
    _models->adopt(reading);

    EXPECT_TRUE(_models->get("room_a"));
    EXPECT_EQ(1, reading->stats().oversized);
}

namespace {

// A driver that notes the thread each buffer is made on.
struct BufferThreadsGL : VertexSetupGL {
    static std::vector<std::thread::id> made;

    BufferThreadsGL() {
        made.clear();
        glad_glGenBuffers = [](GLsizei, GLuint *names) {
            made.push_back(std::this_thread::get_id());
            *names = 1;
        };
    }
};

std::vector<std::thread::id> BufferThreadsGL::made;

} // namespace

// No worker reads a room the cache holds, and so none is asked for its
// textures: one that changed since the room was last shown is decoded as the
// game reads it now, by the thread that takes the room in.
TEST_F(ModelsReadAhead, a_room_the_cache_holds_is_taken_in_with_a_texture_that_changed_since) {
    BufferThreadsGL gl;
    TextureSetupGL textureGl;
    auto tga = [](uint8_t width) {
        std::string file(18 + 3 * width, '\0');
        file[2] = 2;
        file[12] = static_cast<char>(width);
        file[14] = 1;
        file[16] = 24;
        return file;
    };
    mountGlobal({NamedModel {"room_a", test::modelFiles("room_a", "NULL", 0, 3, "wall")}});
    _sources.addMemERF(erfWith("wall", ResType::Tga, tga(1)), ResourceOwner::Global);
    auto room = _models->get("room_a");
    ASSERT_TRUE(room);
    _textures.load(room);
    ASSERT_EQ(1, _textures.get("wall", TextureUsage::MainTex)->width());

    // The destination's module has a wall of its own.
    auto prepared = view();
    auto firstMount = prepared->mountToken();
    prepared->addMemERF(erfWith("wall", ResType::Tga, tga(2)), ResourceOwner::ActiveModule);
    _moduleMounts = prepared->mountsSince(firstMount);
    auto reading = readAhead({"room_a"}, prepared);
    adoptModule();
    _models->adopt(reading);

    auto taken = _models->poll("room_a");
    ASSERT_TRUE(taken);
    EXPECT_EQ(room, *taken);
    EXPECT_TRUE(_textures.poll(*taken, std::chrono::steady_clock::now() + std::chrono::seconds(10)));
    auto wall = _textures.get("wall", TextureUsage::MainTex);
    ASSERT_TRUE(wall);
    EXPECT_EQ(2, wall->width()) << "the wall the destination's module holds";
    EXPECT_EQ(2, readThroughGame("wall", ResType::Tga)) << "once when the room was first shown, once now";
    // While the stand-ins for the device are there to let go of them on.
    _models->clear();
    _textures.clear();
}

TEST_F(ModelsReadAhead, what_the_cache_holds_is_counted_once_a_model_by_the_meshes_of_its_own) {
    BufferThreadsGL gl;
    // Under each root but the last, a mesh of 8 vertices and no faces.
    mountGlobal({model("base", "NULL", 0, 8), model("room", "base", 0, 8), model("crate", "NULL", 0, 8), model("bare")});

    auto room = _models->get("room");
    auto alsoRoom = _models->get("room");
    _models->get("crate");
    _models->get("bare");
    _models->get("nowhere");
    auto residency = _models->residency();

    ASSERT_TRUE(room);
    ASSERT_EQ(1u, room->rootNode()->children().size());
    const auto &mesh = *room->rootNode()->children().front()->mesh()->mesh;
    ASSERT_EQ(8, mesh.vertexCount());
    EXPECT_EQ(8 * sizeof(Mesh::Vertex) + mesh.deviceBytes(), mesh.heapBytes()) << "the vertices and their packed copy";
    EXPECT_GT(mesh.deviceBytes(), 0u);
    EXPECT_EQ(2u, residency.held.entries) << "the room two users share, once, and the model it is built on, which it holds";
    EXPECT_EQ(2 * mesh.heapBytes(), residency.held.cpuBytes) << "the model a room is built on is counted where it is kept itself";
    EXPECT_EQ(2 * mesh.deviceBytes(), residency.held.deviceBytes);
    EXPECT_EQ(2u, residency.alone.entries);
    EXPECT_EQ(mesh.heapBytes(), residency.alone.cpuBytes) << "a model of no mesh counts nothing";
    EXPECT_EQ(mesh.deviceBytes(), residency.alone.deviceBytes);
    EXPECT_EQ(1u, residency.absent.entries);

    // when: nothing uses the room any more
    const std::uint64_t each = mesh.heapBytes();
    room.reset();
    alsoRoom.reset();
    residency = _models->residency();

    EXPECT_EQ(1u, residency.held.entries) << "the cache's room still holds the model it is built on";
    EXPECT_EQ(each, residency.held.cpuBytes);
    EXPECT_EQ(3u, residency.alone.entries);
    EXPECT_EQ(2 * each, residency.alone.cpuBytes);
    // While the stand-in for the device is there to let go of the buffers on.
    _models->clear();
}

const auto kNoHurry = std::chrono::steady_clock::time_point::max();

TEST_F(ModelsReadAhead, a_model_nothing_uses_or_has_asked_for_since_is_let_go_of_and_read_again_when_asked_for) {
    mountGlobal({model("old"), model("old_used"), model("asked_again"), model("new")});
    _models->setDemandTime(1);
    _models->get("old");
    auto used = _models->get("old_used");
    _models->get("asked_again");
    _models->get("nowhere");
    _models->setDemandTime(2);
    _models->get("ASKED_AGAIN");
    _models->get("new");
    ASSERT_EQ(1, readThroughGame("old", ResType::Mdl));
    EXPECT_EQ(1u, _models->residency(2).stale.entries);

    auto retired = _models->retire(2, kNoHurry);

    EXPECT_EQ(1u, retired.released.entries);
    EXPECT_FALSE(retired.more);
    auto residency = _models->residency(2);
    EXPECT_EQ(1u, residency.held.entries);
    EXPECT_EQ(2u, residency.alone.entries);
    EXPECT_EQ(0u, residency.stale.entries);
    EXPECT_EQ(1u, residency.absent.entries) << "what could not be read is not asked the sources for again";
    EXPECT_EQ(used, _models->get("old_used")) << "a model in use is the one handed out";
    EXPECT_EQ(1, readThroughGame("old_used", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("asked_again", ResType::Mdl));

    auto again = _models->get("old");
    ASSERT_TRUE(again);
    EXPECT_EQ("old", again->name());
    EXPECT_EQ(2, readThroughGame("old", ResType::Mdl)) << "read again as the game reads it now";
}

// A model keeps the one it is built on. That one is in use for as long as
// the cache keeps a model built on it, and is kept through a window of its
// own from when the last of them is let go of.
TEST_F(ModelsReadAhead, a_model_another_is_built_on_is_kept_while_that_one_is_and_as_long_again) {
    mountGlobal({model("base"), model("room", "base"), model("hall", "base")});
    _models->setDemandTime(1);
    _models->get("room");
    _models->setDemandTime(3);
    _models->get("hall");

    EXPECT_EQ(1u, _models->retire(3, kNoHurry).released.entries) << "the room";
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl));
    _models->setDemandTime(6);
    EXPECT_EQ(1u, _models->retire(6, kNoHurry).released.entries) << "the hall, and not what it was built on";
    EXPECT_TRUE(_models->get("room"));
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl)) << "the room read again is built on the model kept";
    EXPECT_EQ(2, readThroughGame("room", ResType::Mdl));

    _models->setDemandTime(9);
    EXPECT_EQ(1u, _models->retire(9, kNoHurry).released.entries) << "the room again";
    _models->setDemandTime(10);
    EXPECT_EQ(1u, _models->retire(10, kNoHurry).released.entries) << "and then the model it was built on";
    EXPECT_EQ(0u, _models->residency().alone.entries);
}

// The check a reading ahead makes of what the cache holds asks for nothing.
TEST_F(ModelsReadAhead, a_model_found_held_when_reading_ahead_is_not_thereby_asked_for) {
    mountGlobal({model("room_a")});
    _models->setDemandTime(1);
    _models->get("room_a");
    _models->setDemandTime(2);

    ASSERT_FALSE(readAhead({"room_a"}, view())) << "the cache holds it";

    EXPECT_EQ(1u, _models->retire(2, kNoHurry).released.entries);
}

// What is read ahead was told what the cache holds when it began, and the
// load it is for is to find that there.
TEST_F(ModelsReadAhead, no_model_is_let_go_of_while_models_are_read_ahead_or_taken_in) {
    mountGlobal({model("old"), model("room_a")});
    _models->setDemandTime(1);
    _models->get("old");
    _models->setDemandTime(2);

    auto reading = readAhead({"room_a"}, view());
    ASSERT_TRUE(reading);
    auto whileRead = _models->retire(2, kNoHurry);
    EXPECT_EQ(0u, whileRead.released.entries);
    EXPECT_TRUE(whileRead.more) << "it is to be come back to";

    settle();
    _models->adopt(reading);
    reading.reset();
    auto whileTakenIn = _models->retire(2, kNoHurry);
    EXPECT_EQ(0u, whileTakenIn.released.entries);
    EXPECT_TRUE(whileTakenIn.more);
    ASSERT_TRUE(_models->get("room_a"));

    _models->endPreparation();
    auto after = _models->retire(2, kNoHurry);
    EXPECT_EQ(1u, after.released.entries);
    EXPECT_FALSE(after.more);
}

// More than one reading ahead may be outstanding, and they may end in any
// order. Each was told what the cache holds, so nothing is let go of until
// the last of them has ended; and once it has, nothing is held back.
class ModelsReadAheadOutstanding : public ModelsReadAhead {
protected:
    void SetUp() override {
        ModelsReadAhead::SetUp();
        mountGlobal({model("old"), model("room_a"), model("room_b"), model("room_c")});
        _models->setDemandTime(1);
        _models->get("old");
        _models->setDemandTime(2);
    }
};

TEST_F(ModelsReadAheadOutstanding, the_first_begun_holds_models_back_after_the_second_is_let_go_of) {
    auto first = readAhead({"room_a"}, view());
    auto second = readAhead({"room_b"}, view());
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);

    second.reset();
    EXPECT_TRUE(heldBack(*_models, 2)) << "the first was told what the cache holds, and may yet be taken in";

    settle();
    EXPECT_TRUE(heldBack(*_models, 2)) << "read, and not yet taken in";

    _models->adopt(first);
    first.reset();
    ASSERT_TRUE(_models->get("room_a"));
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl)) << "taken as read ahead";
    EXPECT_TRUE(heldBack(*_models, 2));

    _models->endPreparation();
    EXPECT_TRUE(letsGoOfOne(*_models, 2));
}

// What it costs when a model is let go of under a reading: the room the
// reading left to the cache is read again where the load asks for it.
TEST_F(ModelsReadAheadOutstanding, a_room_a_reading_left_to_the_cache_is_there_when_it_is_taken_in_after_a_later_one_was_let_go_of) {
    auto first = readAhead({"old", "room_a"}, view());
    auto second = readAhead({"room_b"}, view());
    ASSERT_TRUE(first);
    ASSERT_EQ(1, first->stats().held) << "the cache holds the old room, so no worker reads it";
    ASSERT_EQ(1, readThroughGame("old", ResType::Mdl));

    second.reset();
    _models->retire(2, kNoHurry);
    settle();
    _models->adopt(first);
    first.reset();
    ASSERT_TRUE(_models->get("old"));

    EXPECT_EQ(1, readThroughGame("old", ResType::Mdl)) << "not read a second time, where the load asked for it";
}

TEST_F(ModelsReadAheadOutstanding, the_second_begun_holds_models_back_after_the_first_is_let_go_of) {
    auto first = readAhead({"room_a"}, view());
    auto second = readAhead({"room_b"}, view());

    first.reset();
    EXPECT_TRUE(heldBack(*_models, 2));

    second.reset();
    EXPECT_TRUE(letsGoOfOne(*_models, 2));
}

TEST_F(ModelsReadAheadOutstanding, one_not_taken_in_holds_models_back_after_the_one_taken_in_has_ended) {
    auto first = readAhead({"room_a"}, view());
    auto second = readAhead({"room_b"}, view());
    settle();

    _models->adopt(second);
    second.reset();
    EXPECT_TRUE(heldBack(*_models, 2));

    _models->endPreparation();
    EXPECT_TRUE(heldBack(*_models, 2)) << "the first is outstanding still";

    first.reset();
    EXPECT_TRUE(letsGoOfOne(*_models, 2));
}

TEST_F(ModelsReadAheadOutstanding, two_outstanding_hold_models_back_until_both_are_let_go_of) {
    auto first = readAhead({"room_a"}, view());
    auto second = readAhead({"room_b"}, view());
    EXPECT_TRUE(heldBack(*_models, 2));

    second.reset();
    EXPECT_TRUE(heldBack(*_models, 2));

    first.reset();
    EXPECT_TRUE(letsGoOfOne(*_models, 2)) << "nothing holds models back for good";
    EXPECT_FALSE(_models->retire(2, kNoHurry).more);
}

TEST_F(ModelsReadAheadOutstanding, a_reading_begun_after_others_have_ended_holds_models_back_as_they_did) {
    auto first = readAhead({"room_a"}, view());
    auto second = readAhead({"room_b"}, view());
    first.reset();
    second.reset();

    auto third = readAhead({"room_c"}, view());
    ASSERT_TRUE(third);
    EXPECT_TRUE(heldBack(*_models, 2));

    third.reset();
    EXPECT_TRUE(letsGoOfOne(*_models, 2));
}

// A reading made elsewhere was told nothing by the models. A load taking it
// in holds them back all the same, until it has ended.
TEST_F(ModelsReadAheadOutstanding, a_reading_made_elsewhere_holds_models_back_while_a_load_takes_it_in) {
    auto elsewhere = std::make_shared<ModelPreparation>(
        _jobs, std::make_shared<MemoryBudget>(std::uint64_t(1) << 20), view(), std::vector<std::string> {"room_a"}, kWorld);

    _models->adopt(elsewhere);
    elsewhere.reset();
    EXPECT_TRUE(heldBack(*_models, 2));

    _models->endPreparation();
    EXPECT_TRUE(letsGoOfOne(*_models, 2));
}

// A reading let go of while a worker is in the middle of one of its models
// is over for the cache: the job goes on to its end and nobody takes what
// it makes.
TEST_F(ModelsReadAheadOutstanding, a_reading_let_go_of_holds_no_model_back_though_a_job_of_it_still_runs) {
    HeldRead held(view(), "room_a");
    auto first = readAhead({"room_a"}, held.view);
    auto second = readAhead({"room_b"}, view());
    held.started.wait();

    second.reset();
    EXPECT_TRUE(heldBack(*_models, 2)) << "the first is outstanding, its job running";

    first.reset();
    EXPECT_TRUE(letsGoOfOne(*_models, 2)) << "let go of, it is taken in by no load";

    held.release.open();
    settle();
}

// A client that asks all the time and has no loads: the clock is its own,
// and it gives retiring a turn whenever it likes, here with no time at all,
// which lets go of one model a turn. Two users hold sets that overlap and
// move on a model a tick, twice round forty models.
TEST_F(ModelsReadAhead, a_client_with_its_own_clock_and_no_loads_keeps_what_it_uses_and_a_bounded_rest) {
    constexpr int kModels = 40;
    // The last tick asks for the last model of the second time round.
    constexpr int kTicks = 2 * kModels - 5;
    constexpr DemandTime kKept = 2;
    std::vector<NamedModel> files;
    auto name = [](int i) { return "m" + std::to_string(i % kModels); };
    for (int i = 0; i < kModels; ++i) {
        files.push_back(model(name(i)));
    }
    mountGlobal(files);
    const auto noTime = std::chrono::steady_clock::time_point::min();
    std::vector<std::shared_ptr<Model>> first;
    std::vector<std::shared_ptr<Model>> second;
    std::uint64_t mostAlone = 0;

    for (int tick = 1; tick <= kTicks; ++tick) {
        _models->setDemandTime(tick);
        std::vector<std::shared_ptr<Model>> firstNow;
        std::vector<std::shared_ptr<Model>> secondNow;
        for (int i = 0; i < 4; ++i) {
            firstNow.push_back(_models->get(name(tick - 1 + i)));
            secondNow.push_back(_models->get(name(tick + 1 + i)));
            ASSERT_TRUE(firstNow.back());
            ASSERT_TRUE(secondNow.back());
        }
        // What both hold is one model, and what was held a tick ago and is
        // held still is the model it was.
        EXPECT_EQ(firstNow[2], secondNow[0]);
        EXPECT_EQ(firstNow[3], secondNow[1]);
        if (!first.empty()) {
            EXPECT_EQ(first[1], firstNow[0]);
            EXPECT_EQ(second[3], secondNow[2]);
        }
        first = std::move(firstNow);
        second = std::move(secondNow);

        auto retired = _models->retire(tick >= static_cast<int>(kKept) ? tick - kKept + 1 : 0, noTime);
        EXPECT_LE(retired.released.entries, 1u);
        auto residency = _models->residency();
        EXPECT_EQ(6u, residency.held.entries) << "at tick " << tick;
        mostAlone = std::max(mostAlone, residency.alone.entries);
    }

    EXPECT_LE(mostAlone, kKept + 1) << "what is kept unused does not grow with the ticks";
    for (int i = 0; i < kModels; ++i) {
        EXPECT_EQ(2, readThroughGame(name(i), ResType::Mdl)) << name(i) << " is read once each time round";
    }
}

TEST_F(ModelsReadAhead, no_model_is_let_go_of_from_within_a_call_for_a_model) {
    mountGlobal({model("old"), model("new")});
    _models->setDemandTime(1);
    _models->get("old");
    _models->setDemandTime(2);
    int refused = 0;
    ON_CALL(_game, find(_)).WillByDefault([this, &refused](const ResourceId &id) {
        EXPECT_TRUE(heldBack(*_models, 2));
        ++refused;
        return _sources.find(id);
    });

    ASSERT_TRUE(_models->get("new"));

    EXPECT_GT(refused, 0);
    EXPECT_EQ(1u, _models->residency(2).stale.entries) << "the old model is still there";
    EXPECT_EQ(1u, _models->retire(2, kNoHurry).released.entries);
}

TEST_F(ModelsReadAhead, a_model_read_ahead_has_its_buffers_made_by_the_thread_that_asks_for_it) {
    BufferThreadsGL gl;
    mountGlobal({model("room_a", "NULL", 0, 3)});

    auto reading = readAhead({"room_a"}, view());
    settle();
    EXPECT_TRUE(BufferThreadsGL::made.empty()) << "reading a model ahead makes no graphics object";
    _models->adopt(reading);
    auto roomA = _models->get("room_a");

    ASSERT_TRUE(roomA);
    ASSERT_EQ(1, reading->stats().taken);
    ASSERT_FALSE(BufferThreadsGL::made.empty());
    for (auto thread : BufferThreadsGL::made) {
        EXPECT_EQ(std::this_thread::get_id(), thread);
    }
    // The model's buffers are let go on this thread too, while the driver is
    // still the test's.
    roomA.reset();
    _models->clear();
}

// What a poll reads itself and cannot finish, as the model it is built on is
// still being read, is held outside the budget. One room is held that way at
// a time, and what it holds is counted: the other rooms are come back for,
// unread, and each is read once.
class ModelsReadHereByPolls : public ModelsReadAhead {
protected:
    static constexpr std::uint64_t kLimit = 512 * 1024;
    // Files over the limit, and kept as several times that.
    static constexpr uint16_t kLargeVertices = 60000;

    // Large rooms have buffers made as they are set up.
    BufferThreadsGL _gl;

    void SetUp() override {
        ModelsReadAhead::SetUp();
        makeModels(kLimit);
    }

    static NamedModel largeRoom(const std::string &resRef, const std::string &builtOn = "base") {
        return model(resRef, builtOn, 0, kLargeVertices);
    }

    /// Polls each room as a step does; says how many were made.
    int step(const std::vector<std::string> &rooms) {
        int made = 0;
        for (const auto &room : rooms) {
            auto polled = _models->poll(room);
            made += polled && *polled ? 1 : 0;
        }
        return made;
    }

    int roomsRead(const std::vector<std::string> &rooms) const {
        int read = 0;
        for (const auto &room : rooms) {
            read += readThroughGame(room, ResType::Mdl);
        }
        return read;
    }
};

TEST_F(ModelsReadHereByPolls, large_rooms_waiting_on_the_model_they_share_are_read_and_held_one_at_a_time) {
    std::vector<std::string> rooms;
    std::vector<NamedModel> models {model("base"), largeRoom("alone", "NULL")};
    for (int i = 0; i < 8; ++i) {
        rooms.push_back("room_" + std::to_string(i));
        models.push_back(largeRoom(rooms.back()));
    }
    mountGlobal(models);
    std::uint64_t oneRoom = 0;
    {
        Models unlimited(_textures, _game, &_jobs);
        auto alone = unlimited.readAhead(view(), {"alone"}, kWorld);
        settle();
        oneRoom = unlimited.preparationMemory().reserved();
    }
    ASSERT_GT(oneRoom, kLimit);
    HeldRead held(view(), "base");
    auto names = rooms;
    names.push_back("base");
    auto reading = readAhead(names, held.view);
    held.started.wait();
    _models->adopt(reading);

    // However often the step comes back, and from whichever room it starts.
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(0, step(rooms));
        std::rotate(rooms.begin(), rooms.begin() + 3, rooms.end());
    }
    EXPECT_EQ(1, roomsRead(rooms));
    EXPECT_EQ(oneRoom, _models->memoryReadHere().reserved()) << "what it is kept as, and no more than one";

    held.release.open();
    settle();
    EXPECT_EQ(8, step(rooms));
    EXPECT_EQ(8, roomsRead(rooms)) << "each was read once";
    EXPECT_EQ(0, reading->stats().waitedFor);
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// The rooms would each fit, but for what the budget holds already. The one
// held is not asked for again: a poll for another finishes it first.
TEST_F(ModelsReadHereByPolls, rooms_there_is_no_room_left_for_are_held_one_at_a_time_and_the_one_held_is_finished_by_any_poll) {
    mountGlobal({model("base"), model("full", "NULL", 18 * 1024), model("room_a", "base", 12 * 1024), model("room_b", "base", 12 * 1024), model("room_c", "base", 12 * 1024)});
    HeldRead held(view(), "base");
    const std::vector<std::string> rooms {"room_a", "room_b", "room_c"};
    auto reading = readAhead({"full", "room_a", "room_b", "room_c", "base"}, held.view);
    held.started.wait();
    _models->adopt(reading);

    EXPECT_EQ(0, step(rooms));
    EXPECT_EQ(0, step(rooms));
    EXPECT_EQ(3, reading->stats().noRoom);
    EXPECT_EQ(1, roomsRead(rooms));

    held.release.open();
    settle();
    EXPECT_EQ(1, step({"room_c"}));
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(2, step({"room_a", "room_b"}));
    EXPECT_EQ(3, roomsRead(rooms));
}

// The room held is built on a model that is itself left to the poll, which is
// built on one a worker reads: both are the room's, and it goes on.
TEST_F(ModelsReadHereByPolls, a_room_and_every_model_it_is_built_on_are_read_by_its_own_polls) {
    mountGlobal({model("base"), largeRoom("middle"), largeRoom("room_a", "middle"), largeRoom("room_b", "middle")});
    HeldRead held(view(), "base");
    auto reading = readAhead({"room_a", "room_b", "middle", "base"}, held.view);
    held.started.wait();
    _models->adopt(reading);

    EXPECT_EQ(0, step({"room_a", "room_b"}));
    EXPECT_EQ(0, step({"room_a", "room_b"}));
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("middle", ResType::Mdl));
    EXPECT_EQ(0, readThroughGame("room_b", ResType::Mdl));

    held.release.open();
    settle();
    auto roomB = _models->poll("room_b");
    auto roomA = _models->poll("room_a");
    ASSERT_TRUE(roomA && *roomA);
    ASSERT_TRUE(roomB && *roomB);
    EXPECT_EQ((*roomA)->superModel(), (*roomB)->superModel());
    EXPECT_EQ("base", (*roomA)->superModel()->superModel()->name());
    EXPECT_EQ(1, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(1, readThroughGame("middle", ResType::Mdl));
}

// The load is given up with a room held and the worker still reading: what
// the room holds goes at once, not when the worker ends, and a load after it
// starts with nothing held.
TEST_F(ModelsReadHereByPolls, a_room_held_is_let_go_with_the_reading_and_holds_up_no_load_after) {
    mountGlobal({model("base"), model("made", "base"), largeRoom("room_a"), largeRoom("room_b", "NULL")});
    HeldRead held(view(), "base");
    auto reading = readAhead({"room_a", "room_b", "made"}, held.view);
    held.started.wait();
    _models->adopt(reading);
    EXPECT_EQ(0, step({"room_a", "room_b"}));
    EXPECT_GT(_models->memoryReadHere().reserved(), 0u);

    reading.reset();
    _models->endPreparation();
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());

    held.release.open();
    _models->adopt(readAhead({"room_b"}, view()));
    settle();
    EXPECT_EQ(1, step({"room_b"}));
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// The model the room held is built on cannot be read by the worker, and then
// is replaced: the poll reads the new one, and the room it had read stands.
TEST_F(ModelsReadHereByPolls, a_room_held_outlives_the_failure_and_the_replacement_of_the_model_it_is_built_on) {
    mountGlobal({model("base"), largeRoom("room_a"), largeRoom("room_b")});
    FailingView failing(view());
    test::Gate started;
    test::Gate release;
    OpensOnLeaving releaseOnLeaving {release};
    ON_CALL(*failing.view, find(ResourceId("base", ResType::Mdl))).WillByDefault([&](const ResourceId &) -> std::optional<Resource> {
        started.open();
        release.wait();
        throw std::runtime_error("The archive is gone");
    });
    auto reading = readAhead({"room_a", "room_b", "base"}, failing.view);
    started.wait();
    _models->adopt(reading);
    EXPECT_EQ(0, step({"room_a", "room_b"}));

    _replacements.replaceResource(ResourceId("base", ResType::Mdl), test::modelFiles("new_base").mdl);
    release.open();
    settle();
    EXPECT_EQ(2, step({"room_a", "room_b"}));
    EXPECT_EQ("new_base", (*_models->poll("room_b"))->superModel()->name());
    EXPECT_EQ(2, roomsRead({"room_a", "room_b"}));
    EXPECT_EQ(1, readThroughGame("base", ResType::Mdl));
    EXPECT_EQ(1, reading->stats().failed);
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
}

// A room's file declares more names than it could hold. The worker gives it
// up as a file that cannot be read, not as one too large for the budget, and
// the room has no model, with nothing held and nothing read again.
TEST_F(ModelsReadHereByPolls, a_room_whose_file_declares_more_than_it_has_is_none_with_nothing_held) {
    auto malformed = model("room_a");
    const uint32_t names = 0xf3400000;
    std::memcpy(&malformed.files.mdl[200], &names, sizeof(names));
    mountGlobal({malformed, model("room_b")});
    auto reading = readAhead({"room_a", "room_b"}, view());
    settle();
    _models->adopt(reading);

    auto roomA = _models->poll("room_a");
    ASSERT_TRUE(roomA);
    EXPECT_FALSE(*roomA);
    EXPECT_EQ(0, readThroughGame("room_a", ResType::Mdl));
    EXPECT_EQ(0, reading->stats().oversized);
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(1, step({"room_b"}));
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// Rooms the workers made are read again as their files were replaced, and
// the new ones are built on a model still being read: reading again is held
// to the same as reading what the workers left.
TEST_F(ModelsReadHereByPolls, rooms_read_again_as_their_sources_changed_are_held_one_at_a_time) {
    mountGlobal({model("base"), model("room_a"), model("room_b"), model("room_c")});
    HeldRead held(view(), "base");
    const std::vector<std::string> rooms {"room_a", "room_b", "room_c"};
    auto reading = readAhead({"room_a", "room_b", "room_c", "base"}, held.view);
    held.started.wait();
    _models->adopt(reading);
    for (const auto &room : rooms) {
        _replacements.replaceResource(ResourceId(room, ResType::Mdl), test::modelFiles(room, "base", 1024).mdl);
    }

    EXPECT_EQ(0, step(rooms));
    EXPECT_EQ(0, step(rooms));
    EXPECT_EQ(1, roomsRead(rooms));

    held.release.open();
    settle();
    EXPECT_EQ(3, step(rooms));
    EXPECT_EQ(3, roomsRead(rooms));
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
}

namespace {

// A view whose reads of some models' MDLs each wait on a gate of their own.
struct HeldReads {
    struct Gates {
        test::Gate started;
        test::Gate release;
    };

    std::shared_ptr<IResources> through;
    std::shared_ptr<NiceMock<MockResources>> view {std::make_shared<NiceMock<MockResources>>()};
    std::map<std::string, Gates> held;

    HeldReads(std::shared_ptr<IResources> through_, const std::vector<std::string> &names) :
        through(std::move(through_)) {
        for (const auto &name : names) {
            held.try_emplace(name);
        }
        ON_CALL(*view, size(_)).WillByDefault([this](const ResourceId &id) { return through->size(id); });
        ON_CALL(*view, find(_)).WillByDefault([this](const ResourceId &id) {
            auto gates = held.find(id.resRef.value());
            if (id.type == ResType::Mdl && gates != held.end()) {
                gates->second.started.open();
                gates->second.release.wait();
            }
            return through->find(id);
        });
    }

    ~HeldReads() {
        for (auto &gates : held) {
            gates.second.release.open();
        }
    }
};

} // namespace

// A room and the model it is built on are held while a worker reads a third,
// which turns out to be built on the room. The room was replaced meanwhile
// and is built on nothing now: what it was built on goes with it, for one
// room after another, and what the worker made stays to be asked for.
TEST_F(ModelsReadHereByPolls, what_a_replaced_room_is_no_longer_built_on_is_let_go_for_room_after_room) {
    constexpr int kRooms = 8;
    std::vector<NamedModel> models;
    std::vector<std::string> names;
    std::vector<std::string> last;
    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        models.push_back(largeRoom("room_" + n, "middle_" + n));
        models.push_back(largeRoom("middle_" + n, "last_" + n));
        models.push_back(model("last_" + n, "room_" + n));
        names.push_back("room_" + n);
        names.push_back("middle_" + n);
        last.push_back("last_" + n);
    }
    mountGlobal(models);
    HeldReads held(view(), last);
    names.insert(names.end(), last.begin(), last.end());
    auto reading = readAhead(names, held.view);
    _models->adopt(reading);

    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        held.held.at("last_" + n).started.wait();
        EXPECT_EQ(0, step({"room_" + n}));
        EXPECT_GT(_models->memoryReadHere().reserved(), 2 * kLimit) << "the room and the model it is built on";

        _replacements.replaceResource(ResourceId("room_" + n, ResType::Mdl), test::modelFiles("room_" + n).mdl);
        held.held.at("last_" + n).release.open();
        if (i + 1 < kRooms) {
            held.held.at("last_" + std::to_string(i + 1)).started.wait();
        } else {
            settle();
        }
        auto room = _models->poll("room_" + n);
        ASSERT_TRUE(room && *room);
        EXPECT_FALSE((*room)->superModel());
        EXPECT_EQ(0u, _models->memoryReadHere().reserved()) << "after room " << i;
        EXPECT_EQ(1, readThroughGame("middle_" + n, ResType::Mdl));
        EXPECT_EQ(0, readThroughGame("last_" + n, ResType::Mdl));
    }
    EXPECT_EQ(kRooms, reading->stats().untaken) << "what the workers made";
    EXPECT_EQ(0, reading->stats().waitedFor);
}

// As above, and each model the room was built on is one another room is
// built on too, through a third: it is that room's then, and is read once.
// It is still held for one room at a time.
TEST_F(ModelsReadHereByPolls, what_a_replaced_room_shared_with_a_room_made_ahead_is_that_rooms_and_read_once) {
    constexpr int kRooms = 4;
    std::vector<NamedModel> models;
    std::vector<std::string> names;
    std::vector<std::string> last;
    std::vector<std::string> others;
    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        models.push_back(largeRoom("room_" + n, "shared_" + n));
        models.push_back(largeRoom("shared_" + n, "last_" + n));
        models.push_back(model("last_" + n, "room_" + n));
        models.push_back(model("other_" + n, "between_" + n));
        models.push_back(model("between_" + n, "shared_" + n));
        names.push_back("room_" + n);
        names.push_back("shared_" + n);
        others.push_back("other_" + n);
        last.push_back("last_" + n);
    }
    mountGlobal(models);
    HeldReads held(view(), last);
    names.insert(names.end(), others.begin(), others.end());
    names.insert(names.end(), last.begin(), last.end());
    auto reading = readAhead(names, held.view);
    _models->adopt(reading);

    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        held.held.at("last_" + n).started.wait();
        EXPECT_EQ(0, step({"room_" + n}));
        auto roomAndShared = _models->memoryReadHere().reserved();
        _replacements.replaceResource(ResourceId("room_" + n, ResType::Mdl), test::modelFiles("room_" + n).mdl);
        held.held.at("last_" + n).release.open();
        if (i + 1 < kRooms) {
            held.held.at("last_" + std::to_string(i + 1)).started.wait();
        } else {
            settle();
        }
        EXPECT_EQ(1, step({"room_" + n}));
        EXPECT_LE(_models->memoryReadHere().reserved(), roomAndShared / 2) << "after room " << i;
    }

    EXPECT_EQ(kRooms, step(others));
    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        auto shared = (*_models->poll("other_" + n))->superModel()->superModel();
        ASSERT_TRUE(shared);
        EXPECT_EQ("shared_" + n, shared->name());
        EXPECT_EQ(*_models->poll("room_" + n), shared->superModel()->superModel());
        EXPECT_EQ(1, readThroughGame("shared_" + n, ResType::Mdl));
    }
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// The room is held with two models it is built on, one built on the other,
// and is replaced by one built on nothing. A room made ahead is built on the
// second alone: that one is the room's, read once, and the first goes. Room
// after room, nothing more is held.
TEST_F(ModelsReadHereByPolls, a_room_made_ahead_takes_only_what_a_replaced_room_left_that_it_is_built_on) {
    constexpr int kRooms = 4;
    std::vector<NamedModel> models;
    std::vector<std::string> names;
    std::vector<std::string> made;
    std::vector<std::string> last;
    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        models.push_back(largeRoom("room_" + n, "middle_" + n));
        models.push_back(largeRoom("middle_" + n, "below_" + n));
        models.push_back(largeRoom("below_" + n, "last_" + n));
        models.push_back(model("last_" + n, "room_" + n));
        models.push_back(model("made_" + n, "below_" + n));
        names.insert(names.end(), {"room_" + n, "middle_" + n, "below_" + n});
        made.push_back("made_" + n);
        last.push_back("last_" + n);
    }
    mountGlobal(models);
    HeldReads held(view(), last);
    names.insert(names.end(), made.begin(), made.end());
    names.insert(names.end(), last.begin(), last.end());
    auto reading = readAhead(names, held.view);
    _models->adopt(reading);

    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        held.held.at("last_" + n).started.wait();
        EXPECT_EQ(0, step({"room_" + n}));
        auto roomAndBoth = _models->memoryReadHere().reserved();
        _replacements.replaceResource(ResourceId("room_" + n, ResType::Mdl), test::modelFiles("room_" + n).mdl);
        held.held.at("last_" + n).release.open();
        if (i + 1 < kRooms) {
            held.held.at("last_" + std::to_string(i + 1)).started.wait();
        } else {
            settle();
        }
        EXPECT_EQ(1, step({"room_" + n}));
        EXPECT_GT(_models->memoryReadHere().reserved(), 0u) << "after room " << i;
        EXPECT_LT(_models->memoryReadHere().reserved(), roomAndBoth / 2) << "after room " << i;
    }

    EXPECT_EQ(kRooms, step(made));
    for (int i = 0; i < kRooms; ++i) {
        auto n = std::to_string(i);
        EXPECT_EQ("below_" + n, (*_models->poll("made_" + n))->superModel()->name());
        EXPECT_EQ(1, readThroughGame("below_" + n, ResType::Mdl));
        EXPECT_EQ(1, readThroughGame("middle_" + n, ResType::Mdl));
    }
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// The room is replaced by one built on a model still being read: it waits
// again, without what it was built on before, until the load is given up.
TEST_F(ModelsReadHereByPolls, a_room_waiting_again_after_it_was_replaced_holds_only_what_it_is_built_on_now) {
    mountGlobal({largeRoom("room_a", "middle"), largeRoom("middle", "last"), model("last", "room_a"), model("other")});
    HeldReads held(view(), {"last", "other"});
    auto reading = readAhead({"room_a", "middle", "last", "other"}, held.view);
    _models->adopt(reading);
    held.held.at("last").started.wait();
    EXPECT_EQ(0, step({"room_a"}));

    _replacements.replaceResource(ResourceId("room_a", ResType::Mdl), test::modelFiles("room_a", "other").mdl);
    held.held.at("last").release.open();
    held.held.at("other").started.wait();
    EXPECT_EQ(0, step({"room_a"}));
    EXPECT_GT(_models->memoryReadHere().reserved(), 0u);
    EXPECT_LT(_models->memoryReadHere().reserved(), kLimit);
    EXPECT_EQ(0, step({"room_a"}));
    EXPECT_EQ(2, readThroughGame("room_a", ResType::Mdl));

    reading.reset();
    _models->endPreparation();
    EXPECT_EQ(0u, _models->memoryReadHere().reserved()) << "with a worker still reading";
    held.held.at("other").release.open();
    settle();
    EXPECT_EQ(0u, _models->preparationMemory().reserved());
}

// The room is replaced by files no model can be read from: it has no model,
// and the poll neither holds on to what it was built on nor fails the next.
TEST_F(ModelsReadHereByPolls, a_room_that_fails_to_be_read_again_is_let_go_with_what_it_was_built_on) {
    mountGlobal({largeRoom("room_a", "middle"), largeRoom("middle", "last"), model("last", "room_a"), largeRoom("room_b", "NULL")});
    HeldReads held(view(), {"last"});
    _models->adopt(readAhead({"room_a", "middle", "room_b", "last"}, held.view));
    held.held.at("last").started.wait();
    EXPECT_EQ(0, step({"room_a"}));

    _replacements.replaceResource(ResourceId("room_a", ResType::Mdl), ByteBuffer(16, '\0'));
    held.held.at("last").release.open();
    settle();
    auto roomA = _models->poll("room_a");
    ASSERT_TRUE(roomA);
    EXPECT_FALSE(*roomA);
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(1, step({"room_b"}));
}

// Another room is built on the one waiting, and its poll makes both: what the
// one waiting was built on before goes then, and not when it is polled.
TEST_F(ModelsReadHereByPolls, a_room_waiting_that_another_rooms_poll_makes_holds_nothing_more) {
    mountGlobal({largeRoom("room_a", "middle"), largeRoom("middle", "last"), model("last", "room_a"), model("room_b", "room_a")});
    HeldReads held(view(), {"last"});
    _models->adopt(readAhead({"room_a", "middle", "room_b", "last"}, held.view));
    held.held.at("last").started.wait();
    EXPECT_EQ(0, step({"room_a"}));

    _replacements.replaceResource(ResourceId("room_a", ResType::Mdl), test::modelFiles("room_a").mdl);
    held.held.at("last").release.open();
    settle();
    EXPECT_TRUE(_models->get("room_b"));
    EXPECT_EQ(0u, _models->memoryReadHere().reserved());
    EXPECT_EQ(2, readThroughGame("room_a", ResType::Mdl));
}
