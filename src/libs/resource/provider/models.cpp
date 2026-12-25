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

#include "reone/resource/provider/models.h"

#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/model.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/validation.h"
#include "reone/system/jobs.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

// Reads a model's files and makes the model of them, wherever it is called:
// the model is not set up for drawing and not joined to the model it is
// built on. Gives none when a file is missing or unreadable, or when the
// files cannot be read as a model, which failure then says.
//
// With memory to hold it against, the files' bytes are held from before they
// are read until they are let go, and the model as the reader holds it.
static std::shared_ptr<Model> readModel(IResources &resources,
                                        const std::string &resRef,
                                        ResourceReads &reads,
                                        std::string &failure,
                                        MemoryReservation *memory = nullptr) {
    ResourceId mdlId(resRef, ResType::Mdl);
    ResourceId mdxId(resRef, ResType::Mdx);
    // Each file is read into a block of its own.
    auto heldFor = [](std::optional<std::uint64_t> size) { return size ? heapBytes(*size) : 0; };
    std::uint64_t fileBytes = 0;
    if (memory) {
        fileBytes = heldFor(resources.size(mdlId)) + heldFor(resources.size(mdxId));
        memory->grow(fileBytes);
    }
    std::shared_ptr<Model> model;
    {
        auto mdlRes = reads.find(resources, mdlId);
        auto mdxRes = reads.find(resources, mdxId);
        if (memory) {
            // A loose file can change between being sized and being read:
            // what was read is what is held, before anything is made of it.
            std::uint64_t readBytes = heldFor(mdlRes ? std::make_optional<std::uint64_t>(mdlRes->data.size()) : std::nullopt) +
                                      heldFor(mdxRes ? std::make_optional<std::uint64_t>(mdxRes->data.size()) : std::nullopt);
            memory->resize(memory->bytes() - fileBytes + readBytes);
            fileBytes = readBytes;
        }
        if (mdlRes && mdxRes) {
            auto mdl = MemoryInputStream(mdlRes->data);
            auto mdx = MemoryInputStream(mdxRes->data);
            auto reader = MdlMdxReader(mdl, mdx, memory);
            try {
                reader.load();
                model = reader.model();
            } catch (const ValidationException &e) {
                failure = e.what();
            }
        }
    }
    if (memory) {
        // The files are let go, and so is everything when no model was made.
        memory->shrink(model ? fileBytes : memory->bytes());
    }
    return model;
}

struct ModelPreparation::Slot {
    enum class Progress {
        NotStarted,
        Running,
        /** Made by a worker. */
        Read,
        /** Left to the thread that asks for it. */
        Left
    };

    enum class LeftFor {
        NotStarted,
        NoRoom,
        Oversized,
        Failed,
        /** Not named, and found by the thread that asked before any worker came to it. */
        NotNamed
    };

    Progress progress {Progress::NotStarted};
    LeftFor leftFor {LeftFor::NotStarted};
    /** Named as a model the load will ask for, rather than found to be built on. */
    bool named {false};
    bool asked {false};
    std::unique_ptr<Parsed> parsed;
    /** The job that reads the model, if one was given it: for the thread that owns the models. */
    std::shared_ptr<Job> job;
    bool promoted {false};
    /** What reading it was found to need, when the budget turned it away. */
    std::uint64_t needed {0};
};

struct ModelPreparation::State {
    mutable std::mutex mutex;
    std::condition_variable changed;
    // A slot stays where it is while the table grows, so one is held by
    // reference across a wait.
    std::unordered_map<std::string, Slot> slots;
    /** Let go of: nothing made is taken any more. */
    bool closed {false};
    Stats stats;
};

ModelPreparation::ModelPreparation(IJobService &jobs,
                                   std::shared_ptr<MemoryBudget> budget,
                                   std::shared_ptr<IResources> view,
                                   const std::vector<std::string> &names,
                                   std::uint64_t world,
                                   const std::function<bool(const std::string &)> &held,
                                   std::shared_ptr<const Held> heldSuperModels,
                                   std::shared_ptr<TexturePreparation> textures) :
    _jobs(jobs),
    _budget(std::move(budget)),
    _world(world),
    _heldSuperModels(std::move(heldSuperModels)),
    _textures(std::move(textures)),
    _state(std::make_shared<State>()) {
    std::vector<std::string> asked;
    std::unordered_set<std::string> heldNames;
    for (const auto &name : names) {
        auto lcName = boost::to_lower_copy(name);
        if (lcName.empty() || _state->slots.count(lcName) > 0 || heldNames.count(lcName) > 0) {
            continue;
        }
        if (held && held(lcName)) {
            heldNames.insert(std::move(lcName));
            continue;
        }
        _state->slots[lcName].named = true;
        asked.push_back(std::move(lcName));
    }
    _state->stats.models = static_cast<int>(asked.size());
    _state->stats.held = static_cast<int>(heldNames.size());
    for (auto &name : asked) {
        auto job = submit(name, view, JobPriority::Transition);
        std::lock_guard<std::mutex> lock {_state->mutex};
        _state->slots.at(name).job = std::move(job);
    }
}

ModelPreparation::~ModelPreparation() {
    for (const auto &job : _reading) {
        if (!job->finished()) {
            _jobs.cancel(job);
        }
    }
    // The textures decoded ahead with the models are let go with them. A
    // job still reading a model holds them to ask of them, and would keep
    // what they made until it ends.
    if (_textures) {
        _textures->close();
    }
    // A job still running keeps the table its slot is in: what the others
    // made is let go now, off the lock, and not when that job ends.
    std::vector<std::unique_ptr<Parsed>> made;
    std::lock_guard<std::mutex> lock {_state->mutex};
    _state->closed = true;
    for (auto &slot : _state->slots) {
        made.push_back(std::move(slot.second.parsed));
    }
}

// The job lets go of the list it read through as it ends, so the list lasts
// as long as the reading and no longer.
std::shared_ptr<Job> ModelPreparation::submit(const std::string &name, std::shared_ptr<IResources> view, JobPriority priority) {
    JobRequest request;
    request.name = "read model " + name;
    request.priority = priority;
    request.world = _world;
    auto job = submitJob(_jobs, std::move(request), [state = _state, view, budget = _budget, held = _heldSuperModels, textures = _textures, name](const JobContext &context) mutable {
        read(*state, view, budget, held.get(), textures.get(), name, context);
        view.reset();
    });
    _reading.push_back(job);
    return job;
}

// Reads the model, then each model it is built on that nothing else has in
// hand. A model is read by whoever marks it first: the thread that asks for
// one not started takes it from under its job, and the job leaves it. The
// asker has in hand a model it holds as the view would read it.
void ModelPreparation::read(State &state,
                            const std::shared_ptr<IResources> &view,
                            const std::shared_ptr<MemoryBudget> &budget,
                            const Held *heldSuperModels,
                            TexturePreparation *textures,
                            std::string name,
                            const JobContext &context) {
    bool named = true;
    while (!name.empty() && !context.cancelled()) {
        if (!named && heldSuperModels) {
            auto held = heldSuperModels->find(name);
            if (held != heldSuperModels->end() && ResourceReads().adopt(*view, held->second)) {
                std::lock_guard<std::mutex> lock {state.mutex};
                ++state.stats.superModelsHeld;
                return;
            }
        }
        Slot *slot;
        {
            std::lock_guard<std::mutex> lock {state.mutex};
            auto found = state.slots.try_emplace(name);
            slot = &found.first->second;
            if (named ? slot->progress != Slot::Progress::NotStarted : !found.second) {
                return;
            }
            if (!named) {
                ++state.stats.models;
            }
            slot->progress = Slot::Progress::Running;
        }

        // A scene shows the meshes of the model that was named, and none of
        // a model it is built on: only its textures are asked for.
        name = readClaimed(state, *slot, view, budget, named ? textures : nullptr, name);
        named = false;
    }
}

// Reads a model the worker has claimed, and gives the name of the model it is
// built on when it was read. However the reading ends, even by an exception,
// the slot is given its outcome and whoever waits for it is told: a slot left
// running would be waited for, or come back to, for ever.
std::string ModelPreparation::readClaimed(State &state,
                                          Slot &slot,
                                          const std::shared_ptr<IResources> &view,
                                          const std::shared_ptr<MemoryBudget> &budget,
                                          TexturePreparation *textures,
                                          const std::string &name) {
    struct Outcome {
        State &state;
        Slot &slot;
        std::unique_ptr<Parsed> parsed;
        Slot::Progress progress {Slot::Progress::Left};
        Slot::LeftFor leftFor {Slot::LeftFor::Failed};
        std::uint64_t needed {0};

        ~Outcome() {
            if (progress != Slot::Progress::Read) {
                // Let go here, off the lock, with what it held.
                parsed.reset();
            }
            {
                std::lock_guard<std::mutex> lock {state.mutex};
                if (state.closed) {
                    // Nothing will take it. It goes when this does, off the lock.
                    progress = Slot::Progress::Left;
                } else {
                    slot.parsed = std::move(parsed);
                }
                slot.leftFor = leftFor;
                slot.progress = progress;
                if (needed > 0) {
                    slot.needed = needed;
                }
            }
            state.changed.notify_all();
        }
    };

    std::string builtOn;
    {
        Outcome outcome {state, slot};
        try {
            outcome.parsed = std::make_unique<Parsed>();
            outcome.parsed->memory = MemoryReservation(budget);
            ResourceReads reads;
            outcome.parsed->model = readModel(*view, name, reads, outcome.parsed->failure, &outcome.parsed->memory);
            outcome.parsed->reads = reads.records();
            if (outcome.parsed->model) {
                builtOn = outcome.parsed->model->superModelName();
                if (textures) {
                    // Before the model is anyone else's to take: whoever
                    // takes it finds its textures asked for. Asking looks
                    // nothing up.
                    textures->request(*outcome.parsed->model, view);
                }
            }
            outcome.progress = Slot::Progress::Read;
        } catch (const MemoryBudgetExceededException &e) {
            // Too large for the budget ever to hold when what it needed by then
            // passes the limit; otherwise there was no room for it this time.
            outcome.leftFor = e.needed() > budget->limit() ? Slot::LeftFor::Oversized : Slot::LeftFor::NoRoom;
            outcome.needed = e.needed();
        } catch (...) {
            // Whoever asks for the model reads it, and meets the failure there.
        }
        if (outcome.progress != Slot::Progress::Read) {
            return std::string();
        }
    }
    return builtOn;
}

ModelPreparation::Look ModelPreparation::look(const std::string &name, bool wait, const IResources *sources) {
    std::unique_lock<std::mutex> lock {_state->mutex};
    auto &stats = _state->stats;
    auto found = _state->slots.try_emplace(name);
    auto &slot = found.first->second;
    if (found.second) {
        // No one named it: the thread that asked has found it first.
        slot.progress = Slot::Progress::Left;
        slot.leftFor = Slot::LeftFor::NotNamed;
    }
    if (slot.progress == Slot::Progress::NotStarted) {
        if (!wait && slot.job && !slot.job->finished()) {
            // Its job is queued: the caller comes back, and the job goes
            // ahead of what is not asked for yet.
            ++stats.cameBack;
            if (!slot.promoted) {
                slot.promoted = true;
                ++stats.promoted;
                auto job = slot.job;
                lock.unlock();
                _jobs.promote(job, JobPriority::Demand);
            }
            return Look {Look::Kind::BeingRead};
        }
        slot.progress = Slot::Progress::Left;
        slot.leftFor = Slot::LeftFor::NotStarted;
    } else if (slot.progress == Slot::Progress::Running) {
        if (!wait) {
            ++stats.cameBack;
            return Look {Look::Kind::BeingRead};
        }
        ++stats.waitedFor;
        _state->changed.wait(lock, [&slot]() { return slot.progress != Slot::Progress::Running; });
    }
    if (slot.progress == Slot::Progress::Read && !slot.asked) {
        const auto &model = slot.parsed->model;
        return Look {Look::Kind::Made, model ? model->superModelName() : std::string()};
    }
    if (slot.asked) {
        // Taken before: the game reads it again, from its own sources.
        return Look {Look::Kind::ReadHere};
    }

    // Left, and no worker will read it. One whose job the workers turned
    // away, or that was never named, is given to a worker again for a
    // caller that comes back. One the budget turned away, or whose reading
    // threw, is read where it is asked for, as are all for a caller that
    // waits: coming back until the budget had room for it would give a
    // frame to each such model, which costs more than reading it here.
    if (!wait && sources && (slot.leftFor == Slot::LeftFor::NotStarted || slot.leftFor == Slot::LeftFor::NotNamed)) {
        auto leftFor = slot.leftFor;
        slot.progress = Slot::Progress::NotStarted;
        slot.leftFor = Slot::LeftFor::NotStarted;
        slot.promoted = true;
        lock.unlock();
        std::shared_ptr<IResources> view = sources->detached({});
        auto job = submit(name, std::move(view), JobPriority::Demand);
        lock.lock();
        slot.job = job;
        if (job->state() != JobState::Refused) {
            ++stats.cameBack;
            ++stats.readmitted;
            return Look {Look::Kind::BeingRead};
        }
        // Turned away by the workers: it is read here after all, for the
        // reason it was left. No worker took it up meanwhile: one reading
        // a model built on it takes up only a model no one has looked at.
        slot.progress = Slot::Progress::Left;
        slot.leftFor = leftFor;
    }
    slot.asked = true;
    switch (slot.leftFor) {
    case Slot::LeftFor::NotStarted:
        ++stats.notStarted;
        break;
    case Slot::LeftFor::NoRoom:
        ++stats.noRoom;
        break;
    case Slot::LeftFor::Oversized:
        ++stats.oversized;
        break;
    case Slot::LeftFor::Failed:
        ++stats.failed;
        break;
    case Slot::LeftFor::NotNamed:
        break;
    }
    Look look {Look::Kind::ReadHere};
    look.oversized = slot.leftFor == Slot::LeftFor::Oversized;
    look.needed = slot.needed;
    return look;
}

std::unique_ptr<ModelPreparation::Parsed> ModelPreparation::take(const std::string &name) {
    std::lock_guard<std::mutex> lock {_state->mutex};
    auto &slot = _state->slots.at(name);
    slot.asked = true;
    ++_state->stats.taken;
    return std::move(slot.parsed);
}

void ModelPreparation::letGo(const std::string &name) {
    std::unique_ptr<Parsed> parsed;
    std::lock_guard<std::mutex> lock {_state->mutex};
    auto &slot = _state->slots.at(name);
    slot.asked = true;
    parsed = std::move(slot.parsed);
}

const ModelPreparation::Parsed &ModelPreparation::made(const std::string &name) const {
    std::lock_guard<std::mutex> lock {_state->mutex};
    return *_state->slots.at(name).parsed;
}

std::optional<ModelPreparation::RoomBuiltOn> ModelPreparation::roomBuiltOn(const ParsedByName &models) const {
    std::lock_guard<std::mutex> lock {_state->mutex};
    // What a model of the chain is built on, while the chain goes through
    // those given and those made and not asked for.
    auto builtOn = [&](const std::string &name) -> const graphics::Model * {
        auto given = models.find(name);
        if (given != models.end()) {
            return given->second->model.get();
        }
        auto slot = _state->slots.find(name);
        if (slot == _state->slots.end() || slot->second.progress != Slot::Progress::Read || slot->second.asked) {
            return nullptr;
        }
        return slot->second.parsed->model.get();
    };
    for (const auto &[name, slot] : _state->slots) {
        if (!slot.named || slot.progress != Slot::Progress::Read || slot.asked) {
            continue;
        }
        RoomBuiltOn room {name};
        std::unordered_set<std::string> seen;
        for (auto link = name; seen.insert(link).second;) {
            if (link != name && models.count(link) > 0) {
                room.builtOn.push_back(link);
            }
            auto model = builtOn(link);
            if (!model || model->superModelName().empty()) {
                break;
            }
            link = model->superModelName();
        }
        if (!room.builtOn.empty()) {
            return room;
        }
    }
    return std::nullopt;
}

ModelPreparation::Stats ModelPreparation::stats() const {
    std::lock_guard<std::mutex> lock {_state->mutex};
    auto stats = _state->stats;
    for (const auto &slot : _state->slots) {
        if (slot.second.progress == Slot::Progress::Read && !slot.second.asked) {
            ++stats.untaken;
        }
    }
    return stats;
}

void Models::clear() {
    _cache.clear();
    _superModels.clear();
    _preparation.reset();
    _waiting.reset();
    _textures.endPreparation();
}

std::shared_ptr<ModelPreparation> Models::readAhead(std::shared_ptr<IResources> view,
                                                   const std::vector<std::string> &names,
                                                   std::uint64_t world) {
    if (!_jobs) {
        return nullptr;
    }
    // A model the cache holds as the view would read it is served by the
    // cache once the game reads from the view: reading it again would make
    // what is already made.
    const IResources &sources = *view;
    auto held = [this, &sources](const std::string &name) {
        auto cached = _cache.find(name);
        return cached && cached->reads.currentIn(sources);
    };
    // With every model named held that way there is nothing to read ahead,
    // and so no reading: no worker would be given a model, nor a texture by
    // one. The game asks for each room as it does with no worker to read it.
    if (std::all_of(names.begin(), names.end(), [&held](const std::string &name) {
            return name.empty() || held(boost::to_lower_copy(name));
        })) {
        debug(LogChannel::Loading, "Models read ahead: none, the %d named are held already", static_cast<int>(names.size()));
        return nullptr;
    }
    // A model found to be built on one the cache holds that way is served
    // by the cache too: the workers are given the lookups of each supermodel
    // the cache holds, and never the cache itself.
    auto heldSuperModels = std::make_shared<ModelPreparation::Held>();
    for (const auto &name : _superModels) {
        if (auto cached = _cache.find(name)) {
            heldSuperModels->emplace(name, cached->reads.records());
        }
    }
    // The textures the models' meshes name are decoded ahead with them,
    // through the same list and against the same budget.
    auto textures = _textures.readAhead(world, _preparationMemory);
    return std::make_shared<ModelPreparation>(
        *_jobs, _preparationMemory, std::move(view), names, world, held, std::move(heldSuperModels), std::move(textures));
}

void Models::adopt(std::shared_ptr<ModelPreparation> preparation) {
    endPreparation();
    _textures.adopt(preparation ? preparation->textures() : nullptr);
    _preparation = std::move(preparation);
}

void Models::endPreparation() {
    _textures.endPreparation();
    if (!_preparation) {
        return;
    }
    auto stats = _preparation->stats();
    // Letting go of it first lets go of what it still holds, so the most
    // held is counted up to here and the next count starts from nothing of
    // this one's.
    _preparation.reset();
    _waiting.reset();
    debug(LogChannel::Loading,
          "Models read ahead: %d (%d held already), of which %d taken as read (%d waited for, %d come back for; "
          "%d made more urgent, %d given to a worker again), %d read when asked for "
          "(%d not started, %d without room, %d oversized, %d failed), %d from changed sources, %d not asked for; "
          "%d supermodels left to the cache; most reserved at once %d KiB of %d, and %d KiB for what was read when asked for",
          stats.models, stats.held, stats.taken, stats.waitedFor, stats.cameBack,
          stats.promoted, stats.readmitted,
          stats.notStarted + stats.noRoom + stats.oversized + stats.failed,
          stats.notStarted, stats.noRoom, stats.oversized, stats.failed,
          _stale, stats.untaken, stats.superModelsHeld,
          static_cast<int>(_preparationMemory->takePeak() / 1024),
          static_cast<int>(_preparationMemory->limit() / 1024),
          static_cast<int>(_memoryReadHere->takePeak() / 1024));
    _stale = 0;
}

std::shared_ptr<Model> Models::get(const std::string &resRef) {
    if (resRef.empty()) {
        return nullptr;
    }
    return *resolve(boost::to_lower_copy(resRef), true);
}

std::optional<std::shared_ptr<Model>> Models::poll(const std::string &resRef) {
    if (resRef.empty()) {
        return std::shared_ptr<Model>();
    }
    return resolve(boost::to_lower_copy(resRef), false);
}

// The model and the models it is built on, down to the first the cache holds,
// are looked at before any is taken: each look is decided at once, so nothing
// a worker starts between two looks is waited for unless wait is set. Then
// the chain is taken, judged and set up from the bottom up, each model into
// the cache.
//
// What is read here is this call's until the cache has it. A call that comes
// back for a worker leaves what its chain needs with the model it was asked
// for, so that it is read once, and is the only one that may: such a model is
// outside the limit on what is read ahead, and one call after another reading
// its own would hold as many as were asked for. Any other poll that comes to a
// model it would have to read finishes the one waiting first, or comes back
// too. What was read for a chain that has changed since goes when the call
// that read it ends, however it ends, unless another room is built on it.
//
// A chain that leads back into itself ends there. No model on the loop can be
// made, as each is built on one built on it: each is cached as none, with the
// lookups of the whole loop, so that a change to any of its files lets the
// loop be read again. A model above the loop is made without the model it is
// built on, as when that model could not be read.
std::optional<std::shared_ptr<Model>> Models::resolve(const std::string &resRef, bool wait) {
    using Parsed = ModelPreparation::Parsed;
    using Look = ModelPreparation::Look;
    struct Link {
        std::string name;
        std::string builtOn;
    };
    ModelPreparation::ParsedByName inHand;
    if (_waiting && _waiting->name == resRef) {
        inHand = std::move(_waiting->models);
        _waiting.reset();
    }
    // Where a model read here is: with this call, or with the poll left waiting.
    auto readBefore = [&](const std::string &name) -> ModelPreparation::ParsedByName * {
        if (inHand.count(name) > 0) {
            return &inHand;
        }
        return _waiting && _waiting->models.count(name) > 0 ? &_waiting->models : nullptr;
    };
    auto comeBack = [&](const std::vector<Link> &chain) {
        ModelPreparation::ParsedByName needed;
        for (const auto &link : chain) {
            needed.insert(inHand.extract(link.name));
        }
        if (!needed.empty()) {
            _waiting = Waiting {resRef, std::move(needed)};
        }
        return std::nullopt;
    };
    for (;;) {
        std::vector<Link> chain;
        std::optional<size_t> loopFrom;
        bool changed = false;
        for (auto name = resRef; !name.empty() && !_cache.find(name);) {
            auto seen = std::find_if(chain.begin(), chain.end(), [&name](const Link &link) { return link.name == name; });
            if (seen != chain.end()) {
                loopFrom = seen - chain.begin();
                break;
            }
            Link link {name};
            auto held = readBefore(name);
            if (!held) {
                auto look = _preparation ? _preparation->look(name, wait, &_resources) : Look {Look::Kind::ReadHere};
                if (look.kind == Look::Kind::BeingRead) {
                    return comeBack(chain);
                }
                if (look.kind == Look::Kind::Made) {
                    link.builtOn = std::move(look.builtOn);
                } else {
                    if (look.oversized) {
                        info(LogChannel::Loading,
                             "Model %s needs at least %d bytes, more than the %d read-ahead models may hold, and is read where it is asked for",
                             name,
                             look.needed,
                             _preparationMemory->limit());
                    }
                    if (!wait && _waiting) {
                        if (!resolve(std::string(_waiting->name), false)) {
                            return comeBack(chain);
                        }
                        // The cache may hold models of this chain now.
                        changed = true;
                        break;
                    }
                    inHand.emplace(name, readHere(name));
                    held = &inHand;
                }
            }
            if (held && held->at(name)->model) {
                link.builtOn = held->at(name)->model->superModelName();
            }
            name = link.builtOn;
            chain.push_back(std::move(link));
        }
        if (changed) {
            continue;
        }

        auto take = [&](const std::string &name) -> std::unique_ptr<Parsed> {
            if (auto held = readBefore(name)) {
                return std::move(held->extract(name).mapped());
            }
            return _preparation->take(name);
        };
        auto letGo = [&](const std::string &name) {
            if (auto held = readBefore(name)) {
                held->erase(name);
            } else {
                _preparation->letGo(name);
            }
        };
        // Whether a link's model, made ahead or before this call, stands for
        // the model now: only if the game would read it from the very sources
        // it was made from, whose lookups are then added to those given.
        // Otherwise it is let go: the chain is looked at again, and the model
        // read as though it had never been.
        auto current = [&](const std::string &name, ResourceReads &reads) {
            auto held = readBefore(name);
            if (reads.adopt(_resources, (held ? *held->at(name) : _preparation->made(name)).reads)) {
                return true;
            }
            debug(LogChannel::Loading, "Model %s was read ahead from sources the game does not read it from", name);
            ++_stale;
            letGo(name);
            return false;
        };

        auto setUpFrom = chain.size();
        if (loopFrom) {
            ResourceReads loopReads;
            std::string loop;
            for (auto link = chain.begin() + *loopFrom; link != chain.end() && !changed; ++link) {
                changed = !current(link->name, loopReads);
                loop += link->name + " > ";
            }
            if (changed) {
                continue;
            }
            loop += chain[*loopFrom].name;
            for (auto link = chain.begin() + *loopFrom; link != chain.end(); ++link) {
                error(str(boost::format("Error loading model %s: the models it is built on lead back to it: %s") % link->name % loop), LogChannel::Resources);
                letGo(link->name);
                _cache.insert(link->name, ModelCache::Entry {nullptr, loopReads});
            }
            setUpFrom = *loopFrom;
        }
        for (auto link = chain.rend() - setUpFrom; link != chain.rend() && !changed; ++link) {
            ModelCache::Entry entry;
            if (!current(link->name, entry.reads)) {
                changed = true;
                break;
            }
            auto parsed = take(link->name);
            if (!parsed->failure.empty()) {
                error(str(boost::format("Error loading model %s: %s") % link->name % parsed->failure), LogChannel::Resources);
            }
            entry.value = std::move(parsed->model);
            // What held the model while it waited to be asked for is given
            // back: it is the cache's from here.
            parsed.reset();
            if (entry.value) {
                if (!link->builtOn.empty()) {
                    // A model is only as current as the supermodel it was built on.
                    _superModels.insert(link->builtOn);
                    const auto &superModel = *_cache.find(link->builtOn);
                    entry.reads.add(superModel.reads);
                    entry.value->setSuperModel(superModel.value);
                }
                entry.value->init();
            }
            _cache.insert(link->name, std::move(entry));
        }
        if (_waiting && _cache.find(_waiting->name)) {
            // Made by this call, for a model built on it.
            auto models = std::move(_waiting->models);
            _waiting.reset();
            leaveToRoomBuiltOn(std::move(models));
        }
        if (!changed) {
            if (!_waiting) {
                leaveToRoomBuiltOn(std::move(inHand));
            }
            return _cache.find(resRef)->value;
        }
    }
}

// The chain these were read for has changed and does not need them. A room
// made ahead and not asked for yet may be built on some: those are that
// room's then, and it is the one waiting. The rest are let go.
void Models::leaveToRoomBuiltOn(ModelPreparation::ParsedByName models) {
    if (models.empty()) {
        return;
    }
    if (auto room = _preparation->roomBuiltOn(models)) {
        ModelPreparation::ParsedByName builtOn;
        for (const auto &name : room->builtOn) {
            builtOn.insert(models.extract(name));
        }
        _waiting = Waiting {std::move(room->room), std::move(builtOn)};
    }
}

// Reads the model here, through the game's own sources.
std::unique_ptr<ModelPreparation::Parsed> Models::readHere(const std::string &resRef) {
    R_PROFILE_ZONE("read model");
    R_PROFILE_ZONE_NAME(resRef);
    debug(LogChannel::Resources, "Load model %s", resRef);
    auto parsed = std::make_unique<ModelPreparation::Parsed>();
    ResourceReads reads;
    if (_preparation) {
        parsed->memory = MemoryReservation(_memoryReadHere);
    }
    parsed->model = readModel(_resources, resRef, reads, parsed->failure, _preparation ? &parsed->memory : nullptr);
    parsed->reads = reads.records();
    return parsed;
}

} // namespace resource

} // namespace reone
