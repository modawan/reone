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

#include "reone/system/memorybudget.h"

#include "../decodedcache.h"
#include "../types.h"

namespace reone {

class IJobService;
class Job;
class JobContext;
enum class JobPriority;

namespace graphics {

class Model;

} // namespace graphics

namespace resource {

class TexturePreparation;
class Textures;

class IModels {
public:
    virtual ~IModels() {
    }

    /**
     * The model, or null when there is none. Waits for a worker that is
     * reading it, or a model it is built on, now.
     */
    virtual std::shared_ptr<graphics::Model> get(const std::string &resRef) = 0;

    /**
     * As get, without waiting for a worker: nothing while a worker is still
     * reading the model or a model it is built on, and the caller comes back
     * for it. A caller with a frame to give back asks this, so there is no
     * answering it with get: whatever serves models says how it is polled.
     */
    virtual std::optional<std::shared_ptr<graphics::Model>> poll(const std::string &resRef) = 0;

    /**
     * Ends what was read ahead for a load: the load has asked for every model
     * it needs, or is over. What was read and never asked for is let go.
     */
    virtual void endPreparation() {}

    /**
     * What is kept of the models read, and what of it something uses now;
     * of the rest, what was last asked for before the time given is counted
     * as stale.
     */
    virtual Residency residency(DemandTime before = 0) const { return Residency(); }

    /** The models asked for from here on are asked for at this time. */
    virtual void setDemandTime(DemandTime now) {}

    /**
     * Lets go of the models kept that nothing uses and nothing has asked
     * for since before, until the deadline; one that is asked for again is
     * read again. A model another is built on is in use while that one is
     * kept. For the thread that owns the models. From within a call to them,
     * and while any reading ahead that was told what is kept has not been let
     * go of, taken in or not, nothing is let go of and there is more to do.
     */
    virtual Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) { return Retired(); }
};

/**
 * What a model takes: the vertices and faces of its own meshes, on the heap
 * and as handed to the graphics device. The model it is built on is counted
 * where it is kept itself. Nodes, animations and what a model's emitters and
 * lights hold are not counted.
 */
struct ModelCost {
    ResourceCost operator()(const graphics::Model &model) const;
};

/**
 * Models read ahead of need, on the workers, through a list of sources the
 * game is not reading from yet.
 *
 * Each model named is read by a job of its own, and with it the models it is
 * built on. What a worker makes is the model as its files give it and the
 * lookups it was read from: no graphics object, so nothing here touches the
 * graphics device or needs its thread. The lookups are kept apart from the
 * list they were made through, which need not outlast the reading.
 *
 * Models looks here for a model when it is asked for it, and for each model
 * that model is built on, before it takes any of them. Each look is decided
 * under one lock: a model is made, being read, or the asking thread's to read.
 * A model no worker has started is not waited for: looking at it claims it,
 * the thread that asked reads it, and the job finds it claimed and leaves it.
 * What that thread reads is its own and never kept here. Models judges whether
 * the game would read each model from the same sources before it takes it.
 *
 * A model that was named has the textures its meshes name asked for as it
 * is read, where textures are decoded ahead with it.
 *
 * What is read is held against a memory budget from before its files are
 * read until it is taken or let go. A model the budget has no room for is
 * not read here, and is left to the thread that asks for it; so is one too
 * large for the budget ever to hold.
 *
 * Letting go of this lets go of every model made and not taken, and cancels
 * the jobs not yet started; one that is running ends by itself and lets go of
 * what it made.
 */
class ModelPreparation : boost::noncopyable {
public:
    /** What was read of one model, by a worker or by the thread that asked. */
    struct Parsed {
        // What the model occupies, held until this is let go: declared first
        // so that the model is gone when it is given back.
        MemoryReservation memory;
        /** The model, read and not set up; none when a file is missing or cannot be read as a model. */
        std::shared_ptr<graphics::Model> model;
        /** Why the files could not be read as a model, when they could not. */
        std::string failure;
        std::vector<ResourceReads::Record> reads;
    };

    using ParsedByName = std::unordered_map<std::string, std::unique_ptr<Parsed>>;

    struct Stats {
        /** Models named and models found to be built on, but for those held already. */
        int models {0};
        /** Named, and not read: the one who asked holds them already. */
        int held {0};
        /** Taken as a worker made them, and used. */
        int taken {0};
        /** Asked for while a worker was reading them, and waited for. */
        int waitedFor {0};
        /** Asked for while a worker was reading them, by a caller that came back later. */
        int cameBack {0};
        /** Left to the thread that asked: no worker had started them. */
        int notStarted {0};
        /** Left to the thread that asked: the budget had no room for them then. */
        int noRoom {0};
        /** Left to the thread that asked: larger than the budget. */
        int oversized {0};
        /** Left to the thread that asked: reading them threw. */
        int failed {0};
        /** Read by a worker and not asked for yet. */
        int untaken {0};
        /** Asked for by a caller that comes back, before a worker had started them: made more urgent. */
        int promoted {0};
        /** Given to a worker again for a caller that comes back: their jobs were turned away, or they were never named. */
        int readmitted {0};
        /** Times a worker found a model built on one the asker holds, and left that one to it. */
        int superModelsHeld {0};
    };

    /** Models the asker holds, with the lookups each was read from. */
    using Held = std::unordered_map<std::string, std::vector<ResourceReads::Record>>;

    /**
     * Starts reading the models named, but for those held says are held
     * already, which it is asked about here and now. A model found to be
     * built on one of heldSuperModels is not read either, when the view would
     * read that one from the sources it was read from: the asker has it.
     *
     * @param textures where the textures the models named name are asked
     *                 for, each as its model is read; none are without it
     * @param outstanding kept for as long as this is: the hold on the
     *                    models the asker says it holds
     */
    ModelPreparation(IJobService &jobs,
                     std::shared_ptr<MemoryBudget> budget,
                     std::shared_ptr<IResources> view,
                     const std::vector<std::string> &names,
                     std::uint64_t world,
                     const std::function<bool(const std::string &)> &held = nullptr,
                     std::shared_ptr<const Held> heldSuperModels = nullptr,
                     std::shared_ptr<TexturePreparation> textures = nullptr,
                     std::shared_ptr<const void> outstanding = nullptr);
    ~ModelPreparation();

    /** The textures decoded ahead with the models, if any are. */
    const std::shared_ptr<TexturePreparation> &textures() const { return _textures; }

    // What follows is for the thread that owns the models.

    /** Where a model stands, for the thread that owns the models. */
    struct Look {
        enum class Kind {
            /** Made by a worker and not yet taken. */
            Made,
            /** A worker is reading it now. */
            BeingRead,
            /** That thread reads it itself; no worker will. */
            ReadHere
        };

        Kind kind;
        /** For a model made, the model it is built on, if any. */
        std::string builtOn;
        /** For one read here, whether it is too large for the budget ever to hold. */
        bool oversized {false};
        /** For one read here that the budget turned away, the least reading it was found to need. */
        std::uint64_t needed {0};
    };

    /**
     * Looks at the model for the thread that owns the models, claiming it
     * when no worker has it: from then on that thread reads it, and a job
     * that comes to it leaves it. One a worker is reading now is waited for
     * when wait is set.
     *
     * Without wait, the caller comes back rather than wait for a worker:
     * one whose job is queued is made more urgent, and one whose job the
     * workers turned away, or that was never named, is given to a worker
     * again, through sources as the game reads them. The caller reads a
     * model itself when the budget turned it away or its reading threw.
     *
     * @param sources the game's sources, for a model given to a worker again
     */
    Look look(const std::string &name, bool wait, const IResources *sources = nullptr);

    /** What was made of a model look found made, which stays here until it is taken. */
    const Parsed &made(const std::string &name) const;

    /** What was made of a model look found made, handed over once to be used. */
    std::unique_ptr<Parsed> take(const std::string &name);

    /**
     * Lets go of what was made of a model look found made, unused: the game
     * reads it from other sources now, or it is built on itself.
     */
    void letGo(const std::string &name);

    /** A model named and made ahead, and which of some models given it is built on. */
    struct RoomBuiltOn {
        std::string room;
        std::vector<std::string> builtOn;
    };

    /**
     * A model that was named, is made and is not asked for yet, and is built
     * on some of those given: itself, or through others made and not asked
     * for. Those given are looked at before what was made of the same name.
     */
    std::optional<RoomBuiltOn> roomBuiltOn(const ParsedByName &models) const;

    Stats stats() const;

private:
    struct State;

    IJobService &_jobs;
    std::shared_ptr<MemoryBudget> _budget;
    std::uint64_t _world;
    std::shared_ptr<const Held> _heldSuperModels;
    std::shared_ptr<TexturePreparation> _textures;
    std::shared_ptr<const void> _outstanding;
    std::shared_ptr<State> _state;
    /** Jobs that may not have ended: for the thread that owns the models. */
    std::vector<std::shared_ptr<Job>> _reading;

    std::shared_ptr<Job> submit(const std::string &name, std::shared_ptr<IResources> view, JobPriority priority);

    static void read(State &state, const std::shared_ptr<IResources> &view, const std::shared_ptr<MemoryBudget> &budget, const Held *heldSuperModels, TexturePreparation *textures, std::string name, const JobContext &context);
};

class Models : public IModels, boost::noncopyable {
public:
    /**
     * The most that models being read ahead, and those read and not yet
     * asked for, may hold at once, together with the textures decoded ahead
     * for them. A choice: several times what the rooms of the largest areas
     * come to, so that a whole area is read ahead, and small beside the
     * memory the game has to run in.
     */
    static constexpr std::uint64_t kPreparationMemoryLimit = 128ull * 1024 * 1024;

    /** @param jobs where models are read ahead; without them none are */
    Models(Textures &textures,
           IResources &resources,
           IJobService *jobs = nullptr,
           std::uint64_t preparationMemoryLimit = kPreparationMemoryLimit) :
        _textures(textures),
        _resources(resources),
        _jobs(jobs),
        _preparationMemory(std::make_shared<MemoryBudget>(preparationMemoryLimit)),
        _memoryReadHere(std::make_shared<MemoryBudget>(std::numeric_limits<std::uint64_t>::max())) {
    }

    void clear();
    Residency residency(DemandTime before = 0) const override;
    void setDemandTime(DemandTime now) override { _cache.setDemandTime(now); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) override;

    std::shared_ptr<graphics::Model> get(const std::string &resRef) override;
    std::optional<std::shared_ptr<graphics::Model>> poll(const std::string &resRef) override;
    void endPreparation() override;

    /**
     * Starts reading the models named ahead through a list of sources, for
     * the world given: all but those this provider holds as the list would
     * read them, which it goes on serving once the game reads from the list.
     * For the thread that owns the models. None without workers, and none
     * when it holds every one of them: there is then nothing to read.
     */
    std::shared_ptr<ModelPreparation> readAhead(std::shared_ptr<IResources> view,
                                                const std::vector<std::string> &names,
                                                std::uint64_t world);

    /**
     * Takes what was read ahead, once the game reads from the sources it was
     * read through: get then takes a model from it rather than read it, when
     * the game would read that model from the same sources. Replaces what
     * was taken before.
     */
    void adopt(std::shared_ptr<ModelPreparation> preparation);

    /** What models read ahead hold now, and the limit on it. */
    const MemoryBudget &preparationMemory() const { return *_preparationMemory; }

    /**
     * What models hold that were read where they were asked for, with a
     * reading ahead in hand, and are not the cache's yet. It is outside the
     * limit on what is read ahead, which had turned them away, and nothing is
     * refused; what bounds it is that from one poll to the next no more is
     * kept than one model asked for and the models it is built on.
     */
    const MemoryBudget &memoryReadHere() const { return *_memoryReadHere; }

    /** What has become of the models read ahead that were last taken in; nothing counted once they are ended. */
    ModelPreparation::Stats preparationStats() const {
        return _preparation ? _preparation->stats() : ModelPreparation::Stats {};
    }

private:
    using ModelCache = DecodedCache<std::string, graphics::Model, std::hash<std::string>, ModelCost>;

    Textures &_textures;
    IResources &_resources;
    IJobService *_jobs;
    std::shared_ptr<MemoryBudget> _preparationMemory;
    std::shared_ptr<MemoryBudget> _memoryReadHere;

    ModelCache _cache;
    /** Names models were found to be built on: what read-ahead workers may find the cache holds. */
    std::unordered_set<std::string> _superModels;
    std::shared_ptr<ModelPreparation> _preparation;
    /**
     * A model a poll will come back for, with what was read here of it and of
     * the models it is built on: the one there may be at a time.
     */
    struct Waiting {
        std::string name;
        ModelPreparation::ParsedByName models;
    };
    std::optional<Waiting> _waiting;
    /** Models of the preparation that were read from sources the game does not read them from. */
    int _stale {0};

    std::optional<std::shared_ptr<graphics::Model>> resolve(const std::string &resRef, bool wait);
    void leaveToRoomBuiltOn(ModelPreparation::ParsedByName models);
    std::unique_ptr<ModelPreparation::Parsed> readHere(const std::string &resRef);
};

} // namespace resource

} // namespace reone
