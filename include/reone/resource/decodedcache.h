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

#pragma once

#include "reone/system/logutil.h"

#include "exception/readfailed.h"
#include "residency.h"
#include "resources.h"

namespace reone {

namespace resource {

/**
 * The lookups a decoded value was made from, each with the source that
 * answered it. A lookup nothing answered is recorded too: a resource that
 * appears later changes the value as surely as one that is replaced.
 *
 * A value is current while every one of its lookups would still be answered
 * the same way, because decoding it again would then read the same bytes.
 */
class ResourceReads {
public:
    /// What a lookup that reads gave.
    struct ResourceLookup {
        /// The resource; none when no source holds it, or it is unreadable.
        std::optional<Resource> resource;
        /// The source that answers for the resource holds it and could not
        /// give its bytes: its file is cut short, gone or cannot be read.
        bool unreadable {false};
    };

    /// Look id up and record which source answered.
    ///
    /// The result tells a resource no source holds from one whose source
    /// could not give its bytes. The second is reported here, and its source
    /// is still recorded as the one that answered, so a value decoded
    /// without it stays current until a different source would answer.
    ResourceLookup read(IResources &resources, const ResourceId &id) {
        ResourceLookup lookup;
        try {
            lookup.resource = resources.find(id);
        } catch (const ResourceReadException &e) {
            error(e.what(), LogChannel::Resources);
            _reads.push_back(Read {&resources, id, e.source()});
            lookup.unreadable = true;
            return lookup;
        }
        auto &resource = lookup.resource;
        _reads.push_back(Read {&resources, id, resource ? std::make_optional(resource->source) : std::nullopt});
        if (Logger::instance.isEnabled(LogChannel::ResourcesLookups, LogSeverity::Debug)) {
            debug("Read " + id.string() + ": " + (resource ? describe(resource->source) : std::string("not found")), LogChannel::ResourcesLookups);
        }
        return lookup;
    }

    /// What a lookup that opens gave.
    struct ResourceOpening {
        /// The resource; none when no source holds it, or it cannot be opened.
        std::optional<OpenedResource> resource;
        /// The source that answers for the resource holds it and could not open it.
        bool unreadable {false};
    };

    /// As read, for a resource to be read by range: the lookup is recorded
    /// with the source that answered it, and none of its bytes are read.
    ResourceOpening open(IResources &resources, const ResourceId &id) {
        ResourceOpening opening;
        try {
            opening.resource = resources.open(id);
        } catch (const ResourceReadException &e) {
            error(e.what(), LogChannel::Resources);
            _reads.push_back(Read {&resources, id, e.source()});
            opening.unreadable = true;
            return opening;
        }
        auto &resource = opening.resource;
        _reads.push_back(Read {&resources, id, resource ? std::make_optional(resource->source) : std::nullopt});
        if (Logger::instance.isEnabled(LogChannel::ResourcesLookups, LogSeverity::Debug)) {
            debug("Opened " + id.string() + ": " + (resource ? describe(resource->source) : std::string("not found")), LogChannel::ResourcesLookups);
        }
        return opening;
    }

    /// As read, for a caller with nowhere else to look: a resource whose
    /// source could not give its bytes gives nothing, as a missing one does.
    /// A caller that would look somewhere else on a miss asks read, and
    /// decides what an unreadable resource means for it.
    std::optional<Resource> find(IResources &resources, const ResourceId &id) {
        return read(resources, id).resource;
    }

    /// Record which source would answer id, without reading the resource.
    std::optional<ResourceSourceRef> locate(IResources &resources, const ResourceId &id) {
        auto source = resources.locate(id);
        _reads.push_back(Read {&resources, id, source});
        if (Logger::instance.isEnabled(LogChannel::ResourcesLookups, LogSeverity::Debug)) {
            debug("Located " + id.string() + ": " + (source ? describe(*source) : std::string("not found")), LogChannel::ResourcesLookups);
        }
        return source;
    }

    /// Take on the lookups of a value this one is built from.
    void add(const ResourceReads &other) {
        _reads.insert(_reads.end(), other._reads.begin(), other._reads.end());
    }

    /// A lookup and the source that answered it, apart from the collection
    /// it was made through.
    struct Record {
        ResourceId id;
        std::optional<ResourceSourceRef> source;
    };

    /// The lookups as records: what a value decoded through one collection
    /// carries to another, and all of them that outlasts the first.
    std::vector<Record> records() const {
        std::vector<Record> records;
        records.reserve(_reads.size());
        for (const auto &read : _reads) {
            records.push_back(Record {read.id, read.source});
        }
        return records;
    }

    /// Take on lookups made through another collection as lookups through
    /// this one, when this one would answer each of them from the same
    /// source: the same mount of it, under the same replacement revision.
    /// Decoding through this collection would then have read the same bytes.
    /// When one would be answered differently, or was answered and now is
    /// not, or the other way round, none is taken on.
    ///
    /// @return whether the lookups were taken on
    bool adopt(IResources &resources, const std::vector<Record> &records) {
        for (const auto &record : records) {
            if (resources.locate(record.id) != record.source) {
                return false;
            }
        }
        for (const auto &record : records) {
            _reads.push_back(Read {&resources, record.id, record.source});
        }
        return true;
    }

    /// Whether every lookup would still be answered by the source that answered it.
    bool current() const {
        return std::all_of(_reads.begin(), _reads.end(), [](const Read &read) {
            return read.resources->locate(read.id) == read.source;
        });
    }

    /// Whether another collection would answer every lookup from the source
    /// that answered it: decoding through it would read the same bytes.
    bool currentIn(const IResources &resources) const {
        return std::all_of(_reads.begin(), _reads.end(), [&resources](const Read &read) {
            return resources.locate(read.id) == read.source;
        });
    }

    /// Call visit with the resources of every lookup, repeats included.
    template <class Visit>
    void visitResources(Visit visit) const {
        for (const auto &read : _reads) {
            visit(*read.resources);
        }
    }

private:
    struct Read {
        IResources *resources;
        ResourceId id;
        std::optional<ResourceSourceRef> source;
    };

    std::vector<Read> _reads;
};

/** Counts nothing: for a cache that does not say what its values take. */
struct NoResourceCost {
    template <class Value>
    ResourceCost operator()(const Value &) const {
        return ResourceCost();
    }
};

/**
 * Decoded values by key, each served only while it is current.
 *
 * A value outlives module transitions, save loads and replacement changes for
 * as long as every lookup it was decoded from would still be answered by the
 * same source, so a value read from a global source is decoded once. A value
 * stops being served once a source it was read from is retired, a source
 * mounted since would answer one of its lookups instead, or a replacement is
 * set or removed for one of its ids; the next request decodes it again.
 *
 * Every time a resource collection the cache has read through changes
 * generation, all entries are checked before anything is served and stale
 * ones are dropped, so the cache holds nothing from a retired source.
 * Dropping an entry only stops the cache serving it: whoever holds the value
 * keeps it.
 *
 * Cost says what a value takes, and is asked once, when the value is taken
 * in: what it answers is kept with the entry.
 */
template <class Key, class Value, class Hash = std::hash<Key>, class Cost = NoResourceCost>
class DecodedCache : boost::noncopyable {
public:
    struct Entry {
        std::shared_ptr<Value> value;
        ResourceReads reads;
        /** What the value was counted as taking when it was taken in. */
        ResourceCost cost;
    };

    void clear() {
        _entries.clear();
        _watched.clear();
    }

    /**
     * The current entry under key. When there is none, decode(reads) makes the
     * value, recording into reads every lookup it makes.
     */
    template <class Decode>
    const Entry &get(const Key &key, Decode decode) {
        dropStale();
        auto it = _entries.find(key);
        if (it != _entries.end()) {
            return it->second;
        }
        Entry entry;
        entry.value = decode(entry.reads);
        count(entry);
        watch(entry.reads);
        return _entries.emplace(key, std::move(entry)).first->second;
    }

    /** The current entry under key, if there is one; nothing is decoded. */
    const Entry *find(const Key &key) {
        dropStale();
        auto it = _entries.find(key);
        return it != _entries.end() ? &it->second : nullptr;
    }

    /**
     * Keeps a value decoded elsewhere under key, with the lookups it was
     * decoded from, unless an entry is there already. One whose lookups would
     * no longer be answered the same way is not kept: its sources changed
     * while it was being decoded.
     */
    void insert(const Key &key, Entry entry) {
        dropStale();
        if (_entries.count(key) > 0 || !entry.reads.current()) {
            return;
        }
        count(entry);
        watch(entry.reads);
        _entries.emplace(key, std::move(entry));
    }

    /**
     * What the cache holds, current or not, each entry counted once: with
     * what is held when inUse(entry) says something outside the cache uses
     * its value, and with what the cache holds alone otherwise. Looks at
     * every entry and changes none.
     */
    template <class InUse>
    Residency census(InUse inUse) const {
        Residency residency;
        for (const auto &[key, entry] : _entries) {
            if (!entry.value) {
                residency.absent.add(entry.cost);
            } else if (inUse(entry)) {
                residency.held.add(entry.cost);
            } else {
                residency.alone.add(entry.cost);
            }
        }
        return residency;
    }

    /** Calls visit with the key and the entry of everything held, current or not. */
    template <class Visit>
    void visit(Visit visit) const {
        for (const auto &[key, entry] : _entries) {
            visit(key, entry);
        }
    }

private:
    struct Watched {
        const IResources *resources;
        std::uint64_t generation;
    };

    std::unordered_map<Key, Entry, Hash> _entries;
    std::vector<Watched> _watched;

    void count(Entry &entry) {
        entry.cost = entry.value ? Cost()(*entry.value) : ResourceCost();
    }

    void dropStale() {
        bool changed = false;
        for (auto &watched : _watched) {
            auto generation = watched.resources->generation();
            if (generation != watched.generation) {
                watched.generation = generation;
                changed = true;
            }
        }
        if (!changed) {
            return;
        }
        for (auto it = _entries.begin(); it != _entries.end();) {
            if (it->second.reads.current()) {
                ++it;
            } else {
                it = _entries.erase(it);
            }
        }
    }

    void watch(const ResourceReads &reads) {
        reads.visitResources([this](const IResources &resources) {
            auto known = std::any_of(_watched.begin(), _watched.end(), [&resources](const Watched &watched) {
                return watched.resources == &resources;
            });
            if (!known) {
                _watched.push_back(Watched {&resources, resources.generation()});
            }
        });
    }
};

} // namespace resource

} // namespace reone
