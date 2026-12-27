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

#include <limits>
#include <utility>

#include "reone/graphics/types.h"
#include "reone/system/memorybudget.h"

#include "../decodedcache.h"

namespace reone {

class IJobService;

namespace graphics {

class GraphicsOptions;
class Model;
class Texture;

} // namespace graphics

namespace resource {

class ITextures {
public:
    virtual ~ITextures() {
    }

    virtual void clear() = 0;

    /**
     * The texture, or null when there is none. Waits for a worker that is
     * decoding it now.
     */
    virtual std::shared_ptr<graphics::Texture> get(const std::string &resRef, graphics::TextureUsage usage = graphics::TextureUsage::Default) = 0;

    /**
     * As get, without waiting for a worker: nothing while a worker is still
     * decoding the texture, and the caller comes back for it.
     */
    virtual std::optional<std::shared_ptr<graphics::Texture>> poll(const std::string &resRef, graphics::TextureUsage usage) {
        return get(resRef, usage);
    }

    /**
     * Takes in every texture the meshes of a model name, and the textures
     * those name in turn, as a scene shows the model with them: each is then
     * held, and get gives it without reading anything. Waits for a worker
     * that is decoding one of them now.
     */
    virtual void load(const std::shared_ptr<graphics::Model> &model) {}

    /**
     * As load, without waiting for a worker and for no longer than until: a
     * texture a worker is still decoding is passed over, and what is left
     * when the time is up is left. A caller with a frame to give back asks
     * this, and comes back: with the model it asked for, or with any that
     * shares it. Another model is taken in by its own names, though it has
     * the name of the first, or is made where the first was.
     *
     * @return whether every one of the textures is held now
     */
    virtual bool poll(const std::shared_ptr<graphics::Model> &model, std::chrono::steady_clock::time_point until) { return true; }

    /**
     * Ends what was decoded ahead for a load: the load has asked for every
     * texture it needs, or is over. What was decoded and never asked for is
     * let go.
     */
    virtual void endPreparation() {}

    /**
     * What is kept of the textures decoded, and what of it something uses
     * now; of the rest, what was last asked for before the time given is
     * counted as stale.
     */
    virtual Residency residency(DemandTime before = 0) const { return Residency(); }

    /** The textures asked for from here on are asked for at this time. */
    virtual void setDemandTime(DemandTime now) {}

    /**
     * Lets go of the textures kept that nothing uses and nothing has asked
     * for since before, until the deadline; one that is asked for again is
     * decoded again. For the thread that owns the textures. From within a
     * call to them, and while any decoding ahead that was told what is kept
     * has not been closed, taken in or not, nothing is let go of and there is
     * more to do.
     */
    virtual Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) { return Retired(); }
};

/**
 * What a texture takes: the pixels it keeps, on the heap and as handed to
 * the graphics device. Levels the device makes itself are not counted.
 */
struct TextureCost {
    ResourceCost operator()(graphics::Texture &texture) const;
};

/**
 * Textures decoded ahead of need, on the workers, through a list of sources
 * the game is not reading from yet.
 *
 * A texture is asked for by its name and the use it is drawn for, from any
 * thread: a worker that has read a model asks for the textures its meshes
 * name. One asked for twice is decoded once. What a worker makes is the
 * texture's pixels and what its files say of it, with the lookups it was
 * decoded from: nothing is given to the graphics device, which only the
 * thread that owns the textures does. A texture that names others to be
 * drawn with has those asked for as it is decoded.
 *
 * No more jobs are with the workers at a time than leaves one worker free
 * where there is more than one, and each job decodes one texture: whatever
 * is more urgent, as a sound the game waits for, starts before the next.
 *
 * Textures looks here for a texture when it is asked for it. Each look is
 * decided under one lock: a texture is made, being decoded, or the asking
 * thread's to decode. Textures judges whether the game would read the
 * texture from the same sources before it takes it.
 *
 * What is decoded is held against a memory budget from before its files are
 * read until it is taken or let go. While it is decoded what is held is an
 * estimate, made before each allocation from what the files declare; once
 * decoded it is what the pixels kept come to. A texture the budget has no
 * room for is not decoded here: it is given to a worker once more when room
 * has been made, and otherwise left to the thread that asks for it, as one
 * too large for the budget ever to hold is.
 *
 * Letting go of this lets go of every texture made and not taken, and
 * cancels the jobs not yet started; one that is running ends by itself and
 * lets go of what it made.
 */
class TexturePreparation : boost::noncopyable {
public:
    using Key = std::pair<std::string, graphics::TextureUsage>;
    using KeyHash = boost::hash<Key>;

    /** What was decoded of one texture. */
    struct Decoded {
        // What the texture occupies, held until this is let go: declared
        // first so that the texture is gone when it is given back.
        MemoryReservation memory;
        /** The texture, not given to the device; none when it has no file that can be read as one. */
        std::shared_ptr<graphics::Texture> texture;
        /** What the log is told of the texture when something asks for it. */
        std::vector<std::string> warnings;
        std::vector<ResourceReads::Record> reads;
    };

    struct Stats {
        /** Decodings a worker started: one given to a worker once more is counted twice. */
        int textures {0};
        /** Asked for again while known: decoded once. */
        int shared {0};
        /** Asked for, and not decoded: the one who asked holds them already. */
        int held {0};
        /** Taken as a worker made them. */
        int taken {0};
        /** Of those taken, the ones with no texture to them: missing, or not readable. */
        int takenWithout {0};
        /** Asked for while a worker was decoding them, and waited for. */
        int waitedFor {0};
        /** Times a caller that comes back found one not yet decoded. */
        int cameBack {0};
        /** Left to the thread that asked: no worker had started them. */
        int notStarted {0};
        /** Left to the thread that asked: the workers took no job for them. */
        int refused {0};
        /** Left to the thread that asked: the budget had no room for them. */
        int noRoom {0};
        /** Left to the thread that asked: larger than the budget. */
        int oversized {0};
        /** Left to the thread that asked: decoding them threw. */
        int failed {0};
        /** Decoded by a worker from sources the game does not read them from, and let go of. */
        int stale {0};
        /** Decoded by a worker and not asked for yet. */
        int untaken {0};
        /** Asked for by a caller that comes back before a worker had started them: put first. */
        int promoted {0};
        /** Given to a worker once more, when the budget had room again. */
        int readmitted {0};
        /** The pixels of the textures taken as made, in bytes: measured, not estimated. */
        std::uint64_t takenBytes {0};
        /** The most that textures made and not yet taken held at once, in bytes: measured. */
        std::uint64_t mostMadeBytes {0};
    };

    /** Textures the asker holds, with the lookups each was decoded from. */
    using Held = std::unordered_map<Key, std::vector<ResourceReads::Record>, KeyHash>;

    /**
     * @param held textures the asker holds: one asked for is not decoded
     *             when the list it is asked for through would read it from
     *             the sources it was decoded from
     * @param outstanding kept until this is closed: the hold on the textures
     *                    the asker says it holds
     */
    TexturePreparation(IJobService &jobs,
                       std::shared_ptr<MemoryBudget> budget,
                       std::uint64_t world,
                       std::shared_ptr<const Held> held = nullptr,
                       std::shared_ptr<const void> outstanding = nullptr);
    ~TexturePreparation();

    // From any thread. The list a texture is asked for through is the one
    // the workers read it from, and is kept no longer than there are
    // textures to decode: it does not outlast the decoding.

    /** Asks for a texture, by its name and the use it is drawn for. */
    void request(const std::string &name, graphics::TextureUsage usage, std::shared_ptr<IResources> view);

    /** The textures the meshes of a model name, each once, by the use it is drawn for. */
    static std::vector<Key> named(const graphics::Model &model);

    /** Asks for each of the textures. */
    void request(const std::vector<Key> &textures, const std::shared_ptr<IResources> &view);

    /** Asks for every texture the meshes of a model name. */
    void request(const graphics::Model &model, const std::shared_ptr<IResources> &view) {
        request(named(model), view);
    }

    // What follows is for the thread that owns the textures.

    /** Where a texture stands, for the thread that owns the textures. */
    struct Look {
        enum class Kind {
            /** Made by a worker and not yet taken. */
            Made,
            /** With the workers: decoding now, or about to be. */
            BeingDecoded,
            /** That thread decodes it itself; no worker will. */
            DecodedHere
        };

        Kind kind;
        /** For one decoded here, whether it is too large for the budget ever to hold. */
        bool oversized {false};
        /** For one decoded here that the budget turned away, the least decoding it was found to need. */
        std::uint64_t needed {0};
    };

    /**
     * Looks at the texture for the thread that owns the textures, claiming
     * it when no worker will decode it: from then on that thread decodes it.
     *
     * With wait, one a worker is decoding now is waited for, and one no
     * worker has started is claimed. Without, the caller comes back rather
     * than wait: one not started is put first, and is claimed only when the
     * workers take no job for it, or are all busy with work of other worlds
     * than its own, whose work is the reading ahead of models too; one the
     * budget turned away is given to a worker once more when the budget has
     * room for it now, to be read through a list detached from sources, the
     * ones the caller reads from.
     */
    Look look(const Key &key, bool wait, const IResources *sources = nullptr);

    /** What was made of a texture look found made, which stays here until it is taken. */
    const Decoded &made(const Key &key) const;

    /**
     * What was made of a texture look found made, handed over once. Not
     * current when the game does not read the texture from the sources it
     * was decoded from: it is handed over to be let go of.
     */
    std::unique_ptr<Decoded> take(const Key &key, bool current = true);

    Stats stats() const;

    /**
     * Lets go of every texture made and not taken, and of the jobs not yet
     * started: nothing more is asked for or decoded. What its destruction
     * does, for the one who ends it while a job that asks of it still runs.
     */
    void close();

    /** The most that what is decoded here may hold at once. */
    std::uint64_t budgetLimit() const;

private:
    struct State;

    std::shared_ptr<State> _state;
    /** Let go of as this is closed, by the one thread that closes it. */
    std::shared_ptr<const void> _outstanding;
};

class Textures : public ITextures, boost::noncopyable {
public:
    /** @param jobs where textures are decoded ahead; without them none are */
    Textures(graphics::GraphicsOptions &options, IResources &resources, IJobService *jobs = nullptr) :
        _options(options),
        _resources(resources),
        _jobs(jobs) {
    }

    void init();

    void clear() override;
    Residency residency(DemandTime before = 0) const override;
    void setDemandTime(DemandTime now) override { _cache.setDemandTime(now); }
    Retired retire(DemandTime before, std::chrono::steady_clock::time_point deadline) override;

    std::shared_ptr<graphics::Texture> get(const std::string &resRef, graphics::TextureUsage usage = graphics::TextureUsage::Default) override;
    std::optional<std::shared_ptr<graphics::Texture>> poll(const std::string &resRef, graphics::TextureUsage usage) override;
    void load(const std::shared_ptr<graphics::Model> &model) override;
    bool poll(const std::shared_ptr<graphics::Model> &model, std::chrono::steady_clock::time_point until) override;
    using ITextures::poll;
    void endPreparation() override;

    /**
     * Starts decoding ahead for the world given: whatever is then asked of
     * what is returned, but for the textures this provider holds as the
     * list each is asked for through would read them. For the thread that
     * owns the textures. None without workers.
     *
     * @param budget what is decoded ahead is held against
     */
    std::shared_ptr<TexturePreparation> readAhead(std::uint64_t world,
                                                  std::shared_ptr<MemoryBudget> budget);

    /**
     * Takes what was decoded ahead, once the game reads from the sources it
     * was decoded through: a texture is then taken from it rather than
     * decoded, when the game would read it from the same sources. Replaces
     * what was taken before.
     */
    void adopt(std::shared_ptr<TexturePreparation> preparation);

    /** What has become of the textures decoded ahead that were last taken in; nothing counted once they are ended. */
    TexturePreparation::Stats preparationStats() const {
        return _preparation ? _preparation->stats() : TexturePreparation::Stats {};
    }

    /**
     * What is held for a texture decoded where it was asked for while
     * textures are decoded ahead, from before it is read until it is the
     * cache's. Apart from what is decoded ahead, and against no limit.
     */
    const MemoryBudget &memoryDecodedHere() const { return *_memoryDecodedHere; }

private:
    int _activeUnit {0};

    graphics::GraphicsOptions &_options;
    IResources &_resources;
    IJobService *_jobs;

    // Filtering and wrapping depend on the usage, so the usage is part of the key.
    using Key = TexturePreparation::Key;

    DecodedCache<Key, graphics::Texture, TexturePreparation::KeyHash, TextureCost> _cache;
    std::shared_ptr<TexturePreparation> _preparation;
    /**
     * The textures of a model that a caller is to come back for: those not
     * yet looked at and those still being decoded. By the model as those
     * that share it know it, which holds no model here and is no other
     * model's while the list stands: not one of the same name, nor one made
     * at the address of a model that is gone. Kept for the length of one
     * load.
     */
    std::map<std::weak_ptr<const graphics::Model>, std::vector<Key>, std::owner_less<>> _left;
    /** What textures decoded where they were asked for hold while textures are decoded ahead: counted, not limited. */
    std::shared_ptr<MemoryBudget> _memoryDecodedHere {std::make_shared<MemoryBudget>(std::numeric_limits<std::uint64_t>::max())};

    std::optional<std::shared_ptr<graphics::Texture>> resolve(const Key &key, bool wait);
    bool resolve(const std::shared_ptr<graphics::Model> &model, bool wait, std::optional<std::chrono::steady_clock::time_point> until);
    std::shared_ptr<graphics::Texture> decodeHere(const Key &key, ResourceReads &reads);
    void giveToDevice(graphics::Texture &texture);
};

} // namespace resource

} // namespace reone
