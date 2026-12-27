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

#include "reone/resource/provider/textures.h"

#include "reone/graphics/format/curreader.h"
#include "reone/graphics/format/tgareader.h"
#include "reone/graphics/format/tpcreader.h"
#include "reone/graphics/format/txireader.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/types.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/jobs.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/threadutil.h"

#include "preparedslots.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

// A resource read with its bytes held against memory, where there is memory
// to hold them against: what its source says it holds from before it is
// read, and what was read once it is. They stay held until whatever is made
// of them is settled.
static std::optional<Resource> findHeld(IResources &resources, const ResourceId &id, ResourceReads &reads, MemoryReservation *memory) {
    std::uint64_t held = 0;
    if (memory) {
        if (auto size = resources.size(id)) {
            held = heapBytes(*size);
            memory->grow(held);
        }
    }
    auto resource = reads.find(resources, id);
    if (memory) {
        // A loose file can change between being sized and being read.
        const std::uint64_t read = resource ? heapBytes(resource->data.size()) : 0;
        if (read > held) {
            memory->grow(read - held);
        } else {
            memory->shrink(held - read);
        }
    }
    return resource;
}

// The features the TXI in a texture's TPC gives; none without a TPC or a
// TXI in it.
static std::optional<Texture::Features> tpcFeatures(IResources &resources, const std::string &resRef, TextureUsage usage,
                                                    ResourceReads &reads, MemoryReservation *memory) {
    auto tpcRes = findHeld(resources, ResourceId(resRef, ResType::Tpc), reads, memory);
    if (!tpcRes) {
        return std::nullopt;
    }
    auto tpc = MemoryInputStream(tpcRes->data);
    auto tpcReader = TpcReader(tpc, resRef, usage);
    tpcReader.loadTxi();
    if (tpcReader.txiData().empty()) {
        return std::nullopt;
    }
    return tpcReader.features();
}

// The kind of source a texture's format is found in, in the order a texture
// is looked for: a replacement set while running, then loose files, then
// resource images, then encapsulated archives of either class, and last the
// KEY's BIFs. A source the lookup places in one of those groups is ranked by
// its group; one placed in none, by what it reads from, resources held in
// memory with loose files and the executable last.
static int sourceKindOrder(const ResourceSourceRef &source) {
    if (source.form == ResourceSourceForm::Replacement) {
        return 0;
    }
    if (source.bucket) {
        switch (*source.bucket) {
        case ResourceSourceBucket::LooseDirectory:
            return 1;
        case ResourceSourceBucket::ResourceImage:
            return 2;
        case ResourceSourceBucket::EncapsulatedClass1:
        case ResourceSourceBucket::EncapsulatedClass2:
            return 3;
        case ResourceSourceBucket::KeyBif:
            return 4;
        }
    }
    switch (source.form) {
    case ResourceSourceForm::Folder:
    case ResourceSourceForm::Memory:
        return 1;
    case ResourceSourceForm::Rim:
        return 2;
    case ResourceSourceForm::Erf:
        return 3;
    default:
        return 4;
    }
}

// A texture found as both a TGA and a TPC takes the one found in the kind of
// source looked in first; within one kind, the TPC.
static bool takesTga(const std::optional<ResourceSourceRef> &tga, const std::optional<ResourceSourceRef> &tpc) {
    return tga && (!tpc || sourceKindOrder(*tga) < sourceKindOrder(*tpc));
}

// Whether a texture's reader read it; when it could not, warnings is given
// why: a file that ends before its pixels do, or holds pixels in a form not
// read, gives no texture.
template <class Reader>
static bool loadReader(Reader &reader, const std::string &resRef, std::vector<std::string> &warnings) {
    try {
        reader.load();
    } catch (const EndOfStreamException &) {
        warnings.push_back("Texture cut off: " + resRef);
        return false;
    } catch (const ValidationException &e) {
        warnings.push_back("Texture unreadable (" + std::string(e.what()) + "): " + resRef);
        return false;
    }
    return true;
}

// A TGA read as a texture, with the features of the TXI found for it or,
// without one, of the TXI in its TPC; none without a TGA, or for one that
// cannot be read.
static std::shared_ptr<Texture> readTga(IResources &resources, const std::string &resRef, TextureUsage usage,
                                        std::optional<Texture::Features> features, ResourceReads &reads,
                                        std::vector<std::string> &warnings, MemoryReservation *memory) {
    auto tgaRes = findHeld(resources, ResourceId(resRef, ResType::Tga), reads, memory);
    if (!tgaRes) {
        return nullptr;
    }
    // A TGA without a TXI of its own, as one in the override over a texture
    // pack's TPC, takes the TXI that TPC holds.
    if (!features) {
        features = tpcFeatures(resources, resRef, usage, reads, memory);
    }
    auto tga = MemoryInputStream(tgaRes->data);
    const bool cube = features && features->cube;
    auto tgaReader = TgaReader(tga, resRef, usage, cube, cube ? glm::ivec2(features->numX, features->numY) : glm::ivec2(1), memory);
    if (!loadReader(tgaReader, resRef, warnings)) {
        return nullptr;
    }
    auto texture = tgaReader.texture();
    if (features) {
        texture->setFeatures(*features);
        // A TGA holds a grid of frames as one image, which becomes frames
        // whenever the grid holds more than one; a cube map's faces are not
        // frames.
        if ((features->numX > 1 || features->numY > 1) && texture->layers().size() == 1) {
            convertGridTextureToArray(*texture, features->numX, features->numY, memory);
        }
    }
    return texture;
}

// A TPC read as a texture, with the features of the TXI found for it in place
// of its own; none without a TPC, or for one that cannot be read.
static std::shared_ptr<Texture> readTpc(IResources &resources, const std::string &resRef, TextureUsage usage,
                                        const std::optional<Texture::Features> &features, ResourceReads &reads,
                                        std::vector<std::string> &warnings, MemoryReservation *memory) {
    auto tpcRes = findHeld(resources, ResourceId(resRef, ResType::Tpc), reads, memory);
    if (!tpcRes) {
        return nullptr;
    }
    auto tpc = MemoryInputStream(tpcRes->data);
    auto tpcReader = TpcReader(tpc, resRef, usage, features ? std::make_optional(features->cube) : std::nullopt, memory);
    if (!loadReader(tpcReader, resRef, warnings)) {
        return nullptr;
    }
    auto texture = tpcReader.texture();
    if (texture && features) {
        texture->setFeatures(*features);
    }
    return texture;
}

// Whether a texture is drawn as one image where it is used, as a lightmap,
// an environment map, a bump map of colour and a sprite are; a grayscale
// bump map is drawn from its frames.
static bool isDrawnAsOneImage(TextureUsage usage, const Texture &texture) {
    return usage == TextureUsage::Lightmap ||
           usage == TextureUsage::EnvironmentMap ||
           usage == TextureUsage::Sprite ||
           (usage == TextureUsage::BumpMap && !texture.isGrayscale());
}

// What the pixels a texture keeps take of the heap: every image of every
// layer, and of every frame of a cube map that cycles.
static std::uint64_t pixelBytes(Texture &texture) {
    std::uint64_t bytes = 0;
    for (int frame = 0; frame < texture.numCubeFrames(); ++frame) {
        for (const auto &layer : texture.cubeFrame(frame).layers()) {
            if (layer.pixels) {
                bytes += heapBytes(layer.pixels->size());
            }
            for (const auto &mip : layer.mips) {
                if (mip) {
                    bytes += heapBytes(mip->size());
                }
            }
        }
    }
    return bytes;
}

// Reads a texture's files and makes the texture of them, wherever it is
// called: its pixels and what its files say of it, all but given to the
// graphics device. Gives none when it has no file, or none that can be read
// as a texture; warnings is given what the log is to be told of it.
//
// With memory to hold it against, what is about to be allocated is held from
// before it is: the files' bytes, and every image as the files declare it.
// When the texture is made, what is held becomes what its pixels come to.
static std::shared_ptr<Texture> decodeTexture(IResources &resources,
                                              const std::string &resRef,
                                              TextureUsage usage,
                                              ResourceReads &reads,
                                              std::vector<std::string> &warnings,
                                              MemoryReservation *memory = nullptr) {
    std::optional<Texture::Features> features;
    const auto tgaSource = reads.locate(resources, ResourceId(resRef, ResType::Tga));
    const auto tpcSource = reads.locate(resources, ResourceId(resRef, ResType::Tpc));
    const bool tgaFirst = takesTga(tgaSource, tpcSource);

    auto txiRes = findHeld(resources, ResourceId(resRef, ResType::Txi), reads, memory);
    if (txiRes) {
        auto txi = MemoryInputStream(txiRes->data);
        auto txiReader = TxiReader();
        txiReader.load(txi);
        features = txiReader.features();
    }

    // The format taken first is read, and the other when it gives no
    // texture: a TPC that cannot be read leaves its TGA to be read in its
    // place. A file that cannot be read says so as it is read. So does one
    // whose source cannot give its bytes, and the other format is read in
    // its place the same way: the two are formats of one texture, and either
    // source still answers only for its own format. What the original games
    // do with a damaged texture file has not been observed.
    std::shared_ptr<Texture> texture;
    if (tgaFirst) {
        texture = readTga(resources, resRef, usage, features, reads, warnings, memory);
        if (!texture) {
            texture = readTpc(resources, resRef, usage, features, reads, warnings, memory);
        }
    } else {
        texture = readTpc(resources, resRef, usage, features, reads, warnings, memory);
        if (!texture) {
            texture = readTga(resources, resRef, usage, features, reads, warnings, memory);
        }
    }

    if (texture) {
        // A lightmap, an environment map, a bump map of colour and a sprite
        // are drawn as one image, so one made of frames is kept as its first
        // frame.
        if (texture->is2DArray() && isDrawnAsOneImage(usage, *texture)) {
            keepFirstFrame(*texture);
        }
        // A cube map shows its frames after the first only while it cycles
        // through them.
        if (texture->isCubeMap() && texture->features().procedureType != Texture::ProcedureType::Cycle) {
            texture->setCubeFrames({});
        }
        // A grayscale bump map is drawn from a texture of frames, as one
        // that cycles is, so one of a single image is made a texture of that
        // one frame.
        if (usage == TextureUsage::BumpMap && texture->is2D() && texture->isGrayscale()) {
            texture->setType(TextureType::TwoDimArray);
        }
    } else if (!tgaSource && !tpcSource) {
        warnings.push_back("Texture not found: " + resRef);
    }

    if (memory) {
        // The files and whatever was made on the way are gone by the time
        // this returns: what stays is the pixels.
        const std::uint64_t kept = texture ? pixelBytes(*texture) : 0;
        if (kept > memory->bytes()) {
            memory->grow(kept - memory->bytes());
        } else {
            memory->shrink(memory->bytes() - kept);
        }
    }
    return texture;
}

// Calls visit with each texture the meshes of a node and of the nodes under
// it name, and the use each is drawn for.
template <class Visit>
static void visitNodeTextures(const ModelNode &node, const Visit &visit) {
    if (auto mesh = node.mesh()) {
        visitMeshTextures(*mesh, visit);
    }
    for (const auto &child : node.children()) {
        visitNodeTextures(*child, visit);
    }
}

struct TexturePreparation::State {
    struct Notes {
        bool promoted {false};
        bool readmitted {false};
    };

    using Slots = PreparedSlots<Key, Decoded, Notes, KeyHash>;
    using Progress = Slots::Progress;
    using LeftFor = Slots::LeftFor;

    IJobService &jobs;
    const std::shared_ptr<MemoryBudget> budget;
    const std::uint64_t world;
    const std::shared_ptr<const Held> held;
    /** The most jobs given to the workers at a time. */
    const int maxJobs;

    /** Closed when this is let go of: nothing more is asked for or decoded. */
    Slots slots;

    // Everything below is under the lock of the slots.

    /** The list the workers read through, while there are textures for them to decode. */
    std::shared_ptr<IResources> view;
    /** The textures no worker has started, in the order they are decoded. */
    std::deque<Key> pending;
    /** A job given to the workers, and whether its work has ended. */
    struct Decoding {
        std::shared_ptr<Job> job;
        std::shared_ptr<std::atomic_bool> ended;
        /** Made as urgent as a texture come for. */
        bool hurried {false};
    };
    std::vector<Decoding> decoding;
    Stats stats;
    /** What the textures made and not taken hold. */
    std::uint64_t madeBytes {0};

    State(IJobService &jobs, std::shared_ptr<MemoryBudget> budget, std::uint64_t world, std::shared_ptr<const Held> held) :
        jobs(jobs),
        budget(std::move(budget)),
        world(world),
        held(std::move(held)),
        // One worker is left to whatever else is asked of them, where there
        // is more than one.
        maxJobs(std::max(1, jobs.stats().workers - 1)) {
    }

    /** Whether a job is with the workers whose work has not ended. Called with the lock held. */
    bool hasDecoding() {
        decoding.erase(std::remove_if(decoding.begin(), decoding.end(), [](const Decoding &one) {
                           return *one.ended || (one.job && one.job->finished());
                       }),
                       decoding.end());
        return !decoding.empty();
    }

    /**
     * The jobs to make as urgent as the textures come for that still wait:
     * one for each, and none for the textures nobody has come for. A job
     * decodes the first texture waiting, and those come for are the first, so
     * it is no matter which job. Called with the lock held, whenever a texture
     * is come for or a job is with the workers: a job there is none of yet
     * when its texture is come for is found once it has been handed over.
     */
    std::vector<std::shared_ptr<Job>> takeToHurry() {
        std::size_t comeFor = 0;
        while (comeFor < pending.size() && comeFor < decoding.size() && slots.at(pending[comeFor]).notes.promoted) {
            ++comeFor;
        }
        auto waits = [](const Decoding &one) {
            return !*one.ended && one.job && one.job->state() == JobState::Queued;
        };
        std::size_t hurried = std::count_if(decoding.begin(), decoding.end(), [&waits](const Decoding &one) {
            return one.hurried && waits(one);
        });
        std::vector<std::shared_ptr<Job>> jobs;
        for (auto one = decoding.begin(); one != decoding.end() && hurried < comeFor; ++one) {
            if (!one->hurried && waits(*one)) {
                one->hurried = true;
                ++hurried;
                jobs.push_back(one->job);
            }
        }
        return jobs;
    }

    void forget(const Key &key) {
        pending.erase(std::remove(pending.begin(), pending.end(), key), pending.end());
    }

    static void request(const std::shared_ptr<State> &state, const std::string &name, TextureUsage usage, std::shared_ptr<IResources> view);
    static void rest(const std::shared_ptr<State> &state);
    static void pump(const std::shared_ptr<State> &state, std::atomic_bool *endedJob = nullptr);
    static void decodeNext(const std::shared_ptr<State> &state, const JobContext &context);
};

TexturePreparation::TexturePreparation(IJobService &jobs,
                                       std::shared_ptr<MemoryBudget> budget,
                                       std::uint64_t world,
                                       std::shared_ptr<const Held> held,
                                       std::shared_ptr<const void> outstanding) :
    _state(std::make_shared<State>(jobs, std::move(budget), world, std::move(held))),
    _outstanding(std::move(outstanding)) {
}

TexturePreparation::~TexturePreparation() {
    close();
}

void TexturePreparation::close() {
    // Nothing is taken from it from here on, whoever holds it still.
    _outstanding.reset();
    // A job still running keeps the table its slot is in: what the others
    // made is let go now, off the lock, and not when that job ends.
    std::vector<std::unique_ptr<Decoded>> made;
    std::vector<State::Decoding> decoding;
    std::shared_ptr<IResources> view;
    {
        auto lock = _state->slots.lock();
        made = _state->slots.close();
        _state->pending.clear();
        view = std::move(_state->view);
        decoding.swap(_state->decoding);
    }
    for (const auto &one : decoding) {
        if (one.job && !one.job->finished()) {
            _state->jobs.cancel(one.job);
        }
    }
}

void TexturePreparation::request(const std::string &name, TextureUsage usage, std::shared_ptr<IResources> view) {
    State::request(_state, name, usage, std::move(view));
}

std::vector<TexturePreparation::Key> TexturePreparation::named(const Model &model) {
    std::vector<Key> textures;
    if (auto root = model.rootNode()) {
        std::unordered_set<Key, KeyHash> seen;
        visitNodeTextures(*root, [&textures, &seen](const std::string &name, TextureUsage usage) {
            Key key {boost::to_lower_copy(name), usage};
            if (!key.first.empty() && seen.insert(key).second) {
                textures.push_back(std::move(key));
            }
        });
    }
    return textures;
}

void TexturePreparation::request(const std::vector<Key> &textures, const std::shared_ptr<IResources> &view) {
    for (const auto &texture : textures) {
        State::request(_state, texture.first, texture.second, view);
    }
}

void TexturePreparation::State::request(const std::shared_ptr<State> &state, const std::string &name, TextureUsage usage, std::shared_ptr<IResources> view) {
    Key key {boost::to_lower_copy(name), usage};
    if (key.first.empty() || !view) {
        return;
    }
    // Asking is no more than this: whoever asks is not held up by it. What
    // the sources say of the texture is left to the job.
    {
        auto lock = state->slots.lock();
        if (state->slots.closed()) {
            return;
        }
        if (!state->slots.add(key).second) {
            ++state->stats.shared;
            return;
        }
        state->pending.push_back(std::move(key));
        state->view = std::move(view);
    }
    pump(state);
}

// The list the workers read through goes with the last texture they had to
// decode.
void TexturePreparation::State::rest(const std::shared_ptr<State> &state) {
    std::shared_ptr<IResources> gone;
    auto lock = state->slots.lock();
    if (state->pending.empty() && !state->hasDecoding()) {
        gone = std::move(state->view);
    }
}

// Gives the workers a job for a texture not started, while there is one and
// fewer jobs are with them than may be. A job the workers take none of ends
// it: the next call tries again.
//
// A job that calls this as it ends is marked as ended in the same breath as
// the next takes its place: were there a moment with neither, whoever looked
// then would take it that the workers have no job for the textures.
void TexturePreparation::State::pump(const std::shared_ptr<State> &state, std::atomic_bool *endedJob) {
    for (;;) {
        auto ended = std::make_shared<std::atomic_bool>(false);
        {
            auto lock = state->slots.lock();
            if (endedJob) {
                endedJob->store(true);
            }
            if (state->slots.closed() || state->pending.empty()) {
                return;
            }
            state->hasDecoding();
            if (static_cast<int>(state->decoding.size()) >= std::min<int>(state->maxJobs, static_cast<int>(state->pending.size()))) {
                return;
            }
            state->decoding.push_back(Decoding {nullptr, ended});
        }
        JobRequest request;
        request.name = "decode a texture";
        request.priority = JobPriority::Transition;
        request.world = state->world;
        // Each job decodes one texture and asks for the next to be given to
        // the workers: whatever is more urgent starts in between.
        std::shared_ptr<Job> job;
        try {
            job = submitJob(state->jobs, std::move(request), [state, ended](const JobContext &context) {
                // However the job ends, it is counted as ended, the next
                // texture is given to the workers, and the list goes with
                // the last.
                struct Ended {
                    const std::shared_ptr<State> &state;
                    const std::shared_ptr<std::atomic_bool> &ended;

                    ~Ended() {
                        try {
                            pump(state, ended.get());
                        } catch (...) {
                            // No job could be made for the next: whoever asks for it is told so.
                            ended->store(true);
                        }
                        rest(state);
                    }
                } atEnd {state, ended};
                decodeNext(state, context);
            });
        } catch (...) {
            // No job was made: its place is not left counted as one.
            ended->store(true);
            throw;
        }
        bool closed;
        std::vector<std::shared_ptr<Job>> urgent;
        {
            auto lock = state->slots.lock();
            auto mine = std::find_if(state->decoding.begin(), state->decoding.end(), [&ended](const Decoding &one) {
                return one.ended == ended;
            });
            if (job->state() == JobState::Refused) {
                if (mine != state->decoding.end()) {
                    state->decoding.erase(mine);
                }
                return;
            }
            if (mine != state->decoding.end()) {
                mine->job = job;
            }
            closed = state->slots.closed();
            // It may be for a texture come for already, behind the one the
            // job before it was on, or while this one was handed over.
            urgent = state->takeToHurry();
        }
        if (closed) {
            // Ended while the job was handed over: it was not there to be
            // cancelled with the others.
            state->jobs.cancel(job);
            return;
        }
        for (const auto &one : urgent) {
            state->jobs.promote(one, JobPriority::Demand);
        }
    }
}

// Decodes the first texture waiting, and asks for the textures it names to be
// drawn with.
void TexturePreparation::State::decodeNext(const std::shared_ptr<State> &state, const JobContext &context) {
    auto lock = state->slots.lock();
    if (state->slots.closed() || context.cancelled() || state->pending.empty()) {
        return;
    }
    const Key key = std::move(state->pending.front());
    state->pending.pop_front();
    const auto view = state->view;
    auto decode = [&state, &key, &view]() -> std::unique_ptr<Decoded> {
        // The asker has in hand a texture it holds as the view would read
        // it: its cache serves it, and it is not decoded again. The sources
        // are asked in here, so that one that throws leaves the texture to
        // the asker as a decoding that throws does.
        if (state->held) {
            auto held = state->held->find(key);
            if (held != state->held->end() && ResourceReads().adopt(*view, held->second)) {
                return nullptr;
            }
        }
        auto decoded = std::make_unique<Decoded>();
        decoded->memory = MemoryReservation(state->budget);
        ResourceReads reads;
        decoded->texture = decodeTexture(*view, key.first, key.second, reads, decoded->warnings, &decoded->memory);
        decoded->reads = reads.records();
        if (decoded->texture && key.second == TextureUsage::MainTex) {
            // Before the texture is anyone else's to take: whoever takes it
            // finds the textures it names asked for. Asking looks nothing
            // up.
            visitCompanionTextures(decoded->texture->features(), [&state, &view](const std::string &name, TextureUsage usage) {
                request(state, name, usage, view);
            });
        }
        return decoded;
    };
    state->slots.fill(std::move(lock), state->slots.at(key), *state->budget, decode, [&state](const Slots::Slot &slot) noexcept {
        auto &stats = state->stats;
        if (slot.progress() == Progress::Left && slot.leftFor() == LeftFor::Held) {
            ++stats.held;
        } else {
            ++stats.textures;
        }
        if (slot.made()) {
            state->madeBytes += slot.made()->memory.bytes();
            stats.mostMadeBytes = std::max(stats.mostMadeBytes, state->madeBytes);
        }
    });
}

TexturePreparation::Look TexturePreparation::look(const Key &key, bool wait, const IResources *sources) {
    using Progress = State::Progress;
    using LeftFor = State::LeftFor;
    auto &slots = _state->slots;
    auto &stats = _state->stats;
    auto lock = slots.lock();
    auto [slot, added] = slots.add(key);
    auto &notes = slot.notes;
    if (added) {
        slots.leave(slot, LeftFor::NotAsked);
    }
    for (;;) {
        if (slot.progress() == Progress::NotStarted) {
            if (wait) {
                // Decoded where it is asked for, rather than waited for
                // behind whatever the workers have before it.
                _state->forget(key);
                slots.leave(slot, LeftFor::NotStarted);
                continue;
            }
            if (!notes.promoted) {
                notes.promoted = true;
                ++stats.promoted;
                _state->forget(key);
                _state->pending.push_front(key);
            }
            // A job takes the texture at the front: one is started before
            // the models and textures nobody has come for yet.
            auto urgent = _state->takeToHurry();
            // The workers may have taken no job when it was asked for, and
            // are asked again.
            lock.unlock();
            for (const auto &job : urgent) {
                _state->jobs.promote(job, JobPriority::Demand);
            }
            State::pump(_state);
            lock.lock();
            if (slot.progress() != Progress::NotStarted) {
                continue;
            }
            const bool withTheWorkers = _state->hasDecoding();
            if (withTheWorkers && !_state->jobs.busyElsewhere(_state->world)) {
                // A worker is free to start on the textures, or is on work
                // of their world: a texture, or the model of a room, which
                // has to be read all the same. What a load let go of has
                // still running may be of that world too, and is as short:
                // one texture or one model. This texture is come back for.
                ++stats.cameBack;
                return Look {Look::Kind::BeingDecoded};
            }
            // The workers take no job now either, or every one of them is
            // busy with something of another world. The load is not kept
            // waiting behind that: the texture is decoded where it is asked
            // for.
            _state->forget(key);
            slots.leave(slot, withTheWorkers ? LeftFor::NotStarted : LeftFor::Refused);
            continue;
        }
        if (slot.progress() == Progress::Running) {
            if (!wait) {
                ++stats.cameBack;
                return Look {Look::Kind::BeingDecoded};
            }
            ++stats.waitedFor;
            slots.wait(lock, slot);
            continue;
        }
        if (slot.progress() == Progress::Made) {
            return Look {Look::Kind::Made};
        }
        if (slot.progress() == Progress::Taken) {
            // Taken or claimed before: the game decodes it, from its own sources.
            return Look {Look::Kind::DecodedHere};
        }
        // Left, and no worker will decode it. One the budget had no room
        // for is given to a worker once more for a caller that comes back,
        // when the budget has room for what it was found to need: what was
        // made before it has been taken since. Once only, so that it is not
        // come back for without end.
        const auto leftFor = slot.leftFor();
        if (!wait && sources && leftFor == LeftFor::NoRoom && !notes.readmitted &&
            _state->budget->limit() - std::min(_state->budget->limit(), _state->budget->reserved()) >= slot.needed()) {
            if (!_state->view) {
                // The list it was first read through went with the last
                // texture the workers had: the sources are detached off the
                // lock, and only this thread gives a texture left back.
                lock.unlock();
                std::shared_ptr<IResources> fresh = sources->detached({});
                lock.lock();
                if (!_state->view) {
                    _state->view = std::move(fresh);
                }
            }
            notes.readmitted = true;
            notes.promoted = true;
            ++stats.readmitted;
            slots.giveBack(slot);
            _state->pending.push_front(key);
            continue;
        }
        slots.take(slot);
        switch (leftFor) {
        case LeftFor::NotStarted:
            ++stats.notStarted;
            break;
        case LeftFor::Refused:
            ++stats.refused;
            break;
        case LeftFor::NoRoom:
            ++stats.noRoom;
            break;
        case LeftFor::Oversized:
            ++stats.oversized;
            break;
        case LeftFor::Failed:
            ++stats.failed;
            break;
        case LeftFor::Held:
        case LeftFor::NotAsked:
            break;
        }
        Look look {Look::Kind::DecodedHere};
        look.oversized = leftFor == LeftFor::Oversized;
        look.needed = slot.needed();
        return look;
    }
}

std::unique_ptr<TexturePreparation::Decoded> TexturePreparation::take(const Key &key, bool current) {
    auto lock = _state->slots.lock();
    auto decoded = _state->slots.take(_state->slots.at(key));
    const auto bytes = decoded->memory.bytes();
    if (current) {
        ++_state->stats.taken;
        if (!decoded->texture) {
            ++_state->stats.takenWithout;
        }
        _state->stats.takenBytes += bytes;
    } else {
        ++_state->stats.stale;
    }
    _state->madeBytes -= bytes;
    return decoded;
}

const TexturePreparation::Decoded &TexturePreparation::made(const Key &key) const {
    auto lock = _state->slots.lock();
    return *_state->slots.at(key).made();
}

TexturePreparation::Stats TexturePreparation::stats() const {
    auto lock = _state->slots.lock();
    auto stats = _state->stats;
    stats.untaken = _state->slots.untaken();
    return stats;
}

std::uint64_t TexturePreparation::budgetLimit() const {
    return _state->budget->limit();
}

void Textures::init() {
}

ResourceCost TextureCost::operator()(Texture &texture) const {
    const std::uint64_t pixels = pixelBytes(texture);
    return ResourceCost {pixels, pixels};
}

Residency Textures::residency(DemandTime before) const {
    return _cache.census(before);
}

Retired Textures::retire(DemandTime before, std::chrono::steady_clock::time_point deadline) {
    checkMainThread();
    if (_preparation) {
        // The load that takes it in counts on finding what the cache held,
        // and one made elsewhere has no hold on that.
        Retired retired;
        retired.more = true;
        return retired;
    }
    return _cache.retire(before, deadline);
}

void Textures::clear() {
    _cache.clear();
    _left.clear();
    if (_preparation) {
        _preparation->close();
        _preparation.reset();
    }
}

std::shared_ptr<TexturePreparation> Textures::readAhead(std::uint64_t world,
                                                       std::shared_ptr<MemoryBudget> budget) {
    if (!_jobs) {
        return nullptr;
    }
    // A texture the cache holds as the destination would read it is served by
    // the cache once the game reads as the destination: decoding it again would make
    // what is already made. The workers are given the lookups of each
    // texture the cache holds, and never the cache itself.
    auto held = std::make_shared<TexturePreparation::Held>();
    _cache.visit([&held](const Key &key, const auto &entry) {
        held->emplace(key, entry.reads.records());
    });
    return std::make_shared<TexturePreparation>(*_jobs, std::move(budget), world, std::move(held), _cache.hold());
}

void Textures::adopt(std::shared_ptr<TexturePreparation> preparation) {
    endPreparation();
    _preparation = std::move(preparation);
}

void Textures::endPreparation() {
    // A load that ends has come back for its last model.
    _left.clear();
    if (!_preparation) {
        return;
    }
    auto stats = _preparation->stats();
    // A job reading a model may still hold it, to ask of it: it is ended
    // here and now.
    _preparation->close();
    _preparation.reset();
    debug(LogChannel::Loading,
          "Textures decoded ahead: %d (%d more held already, %d asked for again), of which %d taken as decoded (%d with no texture to them; "
          "%d waited for, %d times come back for; %d put first, %d given to a worker once more), %d decoded when asked for "
          "(%d not started, %d the workers took no job for, %d without room, %d oversized, %d failed), %d from changed sources, %d not asked for; "
          "the pixels taken come to %d KiB, the most made and not yet taken to %d KiB, and the most held at once for one decoded when asked for to %d KiB",
          stats.textures, stats.held, stats.shared, stats.taken, stats.takenWithout,
          stats.waitedFor, stats.cameBack, stats.promoted, stats.readmitted,
          stats.notStarted + stats.refused + stats.noRoom + stats.oversized + stats.failed,
          stats.notStarted, stats.refused, stats.noRoom, stats.oversized, stats.failed,
          stats.stale, stats.untaken,
          static_cast<int>(stats.takenBytes / 1024),
          static_cast<int>(stats.mostMadeBytes / 1024),
          static_cast<int>(_memoryDecodedHere->takePeak() / 1024));
}

std::shared_ptr<Texture> Textures::get(const std::string &resRef, TextureUsage usage) {
    if (resRef.empty()) {
        return nullptr;
    }
    return *resolve(Key {boost::to_lower_copy(resRef), usage}, true);
}

std::optional<std::shared_ptr<Texture>> Textures::poll(const std::string &resRef, TextureUsage usage) {
    if (resRef.empty()) {
        return std::shared_ptr<Texture>();
    }
    return resolve(Key {boost::to_lower_copy(resRef), usage}, false);
}

void Textures::load(const std::shared_ptr<Model> &model) {
    resolve(model, true, std::nullopt);
}

bool Textures::poll(const std::shared_ptr<Model> &model, std::chrono::steady_clock::time_point until) {
    return resolve(model, false, until);
}

// A texture decoded ahead is taken only if the game would read it from the
// very sources it was decoded from. Then what the log is told of it is told
// now, as something asks for it, and it is given to the graphics device
// here, on the thread that owns the textures. One with no texture to it is
// taken too: the game would find none either. Otherwise it is let go, and
// the texture decoded as though it had never been.
std::optional<std::shared_ptr<Texture>> Textures::resolve(const Key &key, bool wait) {
    // Nothing is retired from under it.
    const auto hold = _cache.hold();
    if (_preparation) {
        if (auto cached = _cache.use(key)) {
            return cached->value;
        }
        auto look = _preparation->look(key, wait, &_resources);
        if (look.kind == TexturePreparation::Look::Kind::BeingDecoded) {
            return std::nullopt;
        }
        if (look.kind == TexturePreparation::Look::Kind::Made) {
            decltype(_cache)::Entry entry;
            const bool current = entry.reads.adopt(_resources, _preparation->made(key).reads);
            auto decoded = _preparation->take(key, current);
            if (current) {
                for (const auto &warning : decoded->warnings) {
                    warn(warning, LogChannel::Resources);
                }
                entry.value = std::move(decoded->texture);
                // What held the texture while it waited to be asked for is
                // given back: it is the cache's from here.
                decoded.reset();
                if (entry.value) {
                    giveToDevice(*entry.value);
                }
                auto texture = entry.value;
                _cache.insert(key, std::move(entry));
                return texture;
            }
            debug(LogChannel::Loading, "Texture %s was decoded ahead from sources the game does not read it from", key.first);
        } else if (look.oversized) {
            info(LogChannel::Loading,
                 "Texture %s needs at least %d bytes, more than the %d that what is read ahead may hold, and is decoded where it is asked for",
                 key.first,
                 look.needed,
                 _preparation->budgetLimit());
        }
    }
    return _cache.get(key, [this, &key](ResourceReads &reads) {
                     return decodeHere(key, reads);
                 })
        .value;
}

// Every texture the model's meshes name, and those each names in turn, in
// the order a scene asks for them. A caller that comes back goes on with
// those it was left with, and no name is looked at twice: a model with more
// names than one step can look at would otherwise never be done with.
bool Textures::resolve(const std::shared_ptr<Model> &model, bool wait, std::optional<std::chrono::steady_clock::time_point> until) {
    if (!model) {
        return true;
    }
    std::vector<Key> names;
    if (auto left = _left.find(model); left != _left.end()) {
        names = std::move(left->second);
        _left.erase(left);
    } else {
        names = TexturePreparation::named(*model);
    }
    std::vector<Key> still;
    auto one = [&](Key key) -> std::shared_ptr<Texture> {
        if (until && std::chrono::steady_clock::now() >= *until) {
            still.push_back(std::move(key));
            return nullptr;
        }
        auto texture = resolve(key, wait);
        if (!texture) {
            still.push_back(std::move(key));
            return nullptr;
        }
        return *texture;
    };
    for (auto &name : names) {
        const bool named = name.second == TextureUsage::MainTex;
        auto texture = one(std::move(name));
        if (texture && named) {
            visitCompanionTextures(texture->features(), [&one](const std::string &companion, TextureUsage usage) {
                one(Key {boost::to_lower_copy(companion), usage});
            });
        }
    }
    if (still.empty()) {
        return true;
    }
    _left.insert_or_assign(model, std::move(still));
    return false;
}

// Decodes the texture here, through the game's own sources.
std::shared_ptr<Texture> Textures::decodeHere(const Key &key, ResourceReads &reads) {
    R_PROFILE_ZONE("read texture");
    R_PROFILE_ZONE_NAME(key.first);
    std::vector<std::string> warnings;
    // While textures are decoded ahead, what one decoded here is read and
    // decoded into is counted too, apart from what is decoded ahead and
    // against no limit: it is not refused. It is held until the texture is
    // the cache's.
    MemoryReservation memory;
    if (_preparation) {
        memory = MemoryReservation(_memoryDecodedHere);
    }
    auto texture = decodeTexture(_resources, key.first, key.second, reads, warnings, _preparation ? &memory : nullptr);
    for (const auto &warning : warnings) {
        warn(warning, LogChannel::Resources);
    }
    if (texture) {
        giveToDevice(*texture);
    }
    return texture;
}

void Textures::giveToDevice(Texture &texture) {
    float anisotropy = std::max(1.0f, exp2f(_options.anisotropicFiltering));
    texture.setAnisotropy(anisotropy);
    texture.init();
}

} // namespace resource

} // namespace reone
