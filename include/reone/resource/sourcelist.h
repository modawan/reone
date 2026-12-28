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

#include "modulepolicy.h"

#include "reone/system/exception/validation.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <optional>
#include <set>
#include <vector>

namespace reone {

namespace resource {

/**
 * A point in the mount sequence.
 *
 * Every mount, and every adoption of a mount into another list, takes the
 * next value, so a token read before an operation names exactly the sources
 * that operation went on to add or adopt. This is what makes a failed
 * operation removable without knowing what it tried to mount.
 */
using ResourceMountToken = std::uint64_t;

/**
 * One mount sequence for the process: every mount in every list takes the
 * next value, so a token names one mount however many lists come to hold it,
 * and a list copied from another mounts above everything it inherited.
 */
inline std::atomic<ResourceMountToken> &resourceMountSequence() {
    static std::atomic<ResourceMountToken> next {0};
    return next;
}

/// What a source reads its resources from.
enum class ResourceSourceForm {
    KeyBif,
    Erf,
    Rim,
    Folder,
    Executable,
    /// Resources a caller placed in memory one by one.
    Memory,
    /// The runtime replacement store, which answers above every source.
    Replacement,
};

/**
 * The source that answered a lookup, and why it was the one to answer.
 *
 * The mount sequence identifies a mounted source. A list never reuses one, so
 * a reference names a single mount of a single source even when the same file
 * is mounted again later. A detached copy or an adopting list holds the same
 * mount, so it keeps the sequence. The rest describes that mount: what it
 * reads from (the path is empty for an archive mounted from memory), the
 * bucket that placed it in the lookup order, and the owner whose retirement
 * removes it.
 *
 * The replacement revision is the looked-up id's revision in the runtime
 * replacement store at the time of the lookup, whichever source answered. A
 * replacement itself has no mount, bucket or path, and nothing but its own
 * removal retires it, which is why its owner is Global.
 *
 * Two lookups of one id that report equal references were answered from the
 * same mount with the same replacement revision, so they read the same bytes.
 */
struct ResourceSourceRef {
    ResourceSourceForm form {ResourceSourceForm::Replacement};
    std::filesystem::path path;
    std::optional<ResourceSourceBucket> bucket;
    ResourceOwner owner {ResourceOwner::Global};
    ResourceMountToken sequence {0};
    std::uint64_t replacementRevision {0};

    bool operator==(const ResourceSourceRef &other) const {
        return form == other.form &&
               path == other.path &&
               bucket == other.bucket &&
               owner == other.owner &&
               sequence == other.sequence &&
               replacementRevision == other.replacementRevision;
    }

    bool operator!=(const ResourceSourceRef &other) const {
        return !(*this == other);
    }
};

/// A source in words: what it reads from, the bucket that placed it and the
/// owner that retires it.
std::string describe(const ResourceSourceRef &source);

/// A number no other source list in the process has: which list is which.
inline std::uint64_t nextResourceCatalogue() {
    static std::atomic<std::uint64_t> next {0};
    return ++next;
}

/**
 * What every lookup through a list rests on, besides the id asked for: which
 * list it is, the mounts it can see in lookup order, and the state of the
 * replacements above them. While this stays equal, every lookup through that
 * list past the same owners is answered as before.
 */
struct ResourceViewIdentity {
    std::uint64_t catalogue {0};
    std::vector<ResourceMountToken> mounts;
    std::uint64_t replacements {0};

    bool operator==(const ResourceViewIdentity &other) const {
        return catalogue == other.catalogue &&
               mounts == other.mounts &&
               replacements == other.replacements;
    }

    bool operator!=(const ResourceViewIdentity &other) const {
        return !(*this == other);
    }
};

/**
 * How a source list orders what it holds.
 *
 * A list has no mode until something is mounted, takes its mode from the first
 * source registered, and releases it once it is empty again. There is no third
 * mode: bucketed and unbucketed sources never coexist.
 */
enum class ResourceSourceOrder {
    Empty,
    Insertion,
    Bucketed,
};

/// Position of a bucket in the raw lookup order. Derived from
/// kRawResourceLookupOrder rather than restated, so the two cannot come to
/// disagree. Only a bucketed source has a rank; an unbucketed one has none,
/// which is why the two cannot be ordered against each other.
constexpr std::size_t bucketRank(ResourceSourceBucket bucket) {
    std::size_t rank = 0;
    for (auto candidate : kRawResourceLookupOrder) {
        if (candidate == bucket) {
            break;
        }
        ++rank;
    }
    return rank;
}

/**
 * Ordered list of mounted resource sources. Entries are held in lookup order,
 * so an id resolves to the first source in the list that holds it.
 *
 * Entry must expose a ResourceOwner owner, an
 * std::optional<ResourceSourceBucket> bucket, a ResourceSourceForm form, a
 * std::filesystem::path path, a ResourceMountToken sequence that names the
 * mount, and a ResourceMountToken entered this list assigns. Everything else
 * about an entry, including how the source is actually read, belongs to its
 * owner: what is decided here is which source wins and when a source goes
 * away. Resolving a lookup is therefore done here too, given only whether
 * each source holds the resource.
 *
 * Owner and bucket answer different questions and are never derived from each
 * other. The bucket says where a source is searched; the owner says what makes
 * it go away. A source is not searched earlier for being shorter-lived, and it
 * does not live longer for being searched first.
 *
 * A list is homogeneous. In insertion mode, which is what every caller uses
 * today, the source added last wins and the list behaves exactly like the
 * insertion-ordered list it replaces. In bucketed mode sources follow
 * kRawResourceLookupOrder, and within one bucket the source added last wins.
 *
 * The two modes are never mixed. Ranking an unbucketed source against a
 * bucketed one would require inventing a position for it in the raw lookup
 * order, and any position invented would be wrong: a source that has not been
 * placed has no place. Mounting across modes is therefore rejected rather than
 * resolved, so that migrating a call site is a complete change or no change.
 */
template <class Entry>
class ResourceSourceList {
public:
    using Entries = std::list<Entry>;
    using iterator = typename Entries::iterator;
    using const_iterator = typename Entries::const_iterator;

    ResourceSourceList() = default;
    // detached() is the only way to copy a list. A plain copy would take the
    // catalogue with it, and two lists would answer as one.
    ResourceSourceList(const ResourceSourceList &) = delete;
    ResourceSourceList &operator=(const ResourceSourceList &) = delete;
    ResourceSourceList(ResourceSourceList &&) = default;
    ResourceSourceList &operator=(ResourceSourceList &&) = default;

    ResourceSourceOrder order() const {
        if (_entries.empty()) {
            return ResourceSourceOrder::Empty;
        }
        return _entries.front().bucket ? ResourceSourceOrder::Bucketed
                                       : ResourceSourceOrder::Insertion;
    }

    /**
     * Mount a source at the front of its rank, or at the front of the list in
     * insertion mode. It takes the next token, both to be named by and to
     * have entered at.
     *
     * Throws ValidationException when the source does not match the mode the
     * list is already in.
     */
    void add(Entry entry) {
        enter(std::move(entry), true);
    }

    /**
     * Take in a source another list has already opened, placed as add would
     * place it. It keeps the sequence that names it, so a lookup it answers
     * reports the source it reported there, and enters at the next token, so
     * a rollback to a token read before it was taken in removes it.
     *
     * Throws ValidationException as add does.
     */
    void adopt(Entry entry) {
        enter(std::move(entry), false);
    }

    /**
     * Drop every source.
     *
     * The mount sequence deliberately keeps counting. Reusing a spent token
     * would let a rollback taken before the clear match sources mounted after
     * it, which is the one way a token could name something it never covered.
     */
    void clear() {
        removeIf([](const Entry &) { return true; });
    }

    /// Drop every source of one owner, in every bucket. Ownership answers when
    /// a source goes away; it never answers where a source is searched.
    void clearOwner(ResourceOwner owner) {
        removeIf([owner](const Entry &entry) {
            return entry.owner == owner;
        });
    }

    /// The token a mount would take next. Read it before an operation to be
    /// able to undo exactly that operation.
    ResourceMountToken mountToken() const { return resourceMountSequence() + 1; }

    /**
     * Drop every source that entered at or after the token, whatever its owner.
     *
     * This undoes an operation rather than retiring a lifetime, which is why it
     * is expressed in mount order and not in ownership: a failed operation has
     * to take back what it added, including sources whose owner still has other
     * members that must survive.
     */
    void rollbackTo(ResourceMountToken token) {
        removeIf([token](const Entry &entry) {
            return entry.entered >= token;
        });
    }

    /**
     * Changes whenever the set of mounted sources does: a mount, or a clear,
     * retirement or rollback that removes something. Until it changes, every
     * lookup is answered by the source that answered it last.
     */
    std::uint64_t generation() const { return _generation; }

    /**
     * The source a lookup resolves to: the first in lookup order that holds the
     * resource, passing over sources of the excluded owners. holds(entry) says
     * whether a source has it; how a source knows is the caller's business.
     */
    template <class Holds>
    const Entry *resolve(Holds holds) const {
        for (const auto &entry : _entries) {
            if (holds(entry)) {
                return &entry;
            }
        }
        return nullptr;
    }

    /**
     * A list of its own with the entries of every owner but the excluded
     * ones, in this list's order. Mounting into the copy or retiring from it
     * leaves this list as it is.
     *
     * The entries copied keep their tokens, since they are the same mounts.
     * What the copy mounts itself takes tokens from the process-wide
     * sequence, above every token it was given, so a rollback in the copy
     * covers exactly what the copy added.
     */
    ResourceSourceList detached(const std::set<ResourceOwner> &excludedOwners) const {
        ResourceSourceList copy;
        for (const auto &entry : _entries) {
            if (excludedOwners.count(entry.owner) == 0) {
                copy._entries.push_back(entry);
            }
        }
        copy._generation = _generation;
        return copy;
    }

    /// Which list this is. A detached copy is a list of its own.
    std::uint64_t catalogue() const { return _catalogue; }

    /// The tokens of the mounts of every owner but the excluded ones, in lookup order.
    std::vector<ResourceMountToken> mounts(const std::set<ResourceOwner> &excludedOwners) const {
        std::vector<ResourceMountToken> tokens;
        for (const auto &entry : _entries) {
            if (excludedOwners.count(entry.owner) == 0) {
                tokens.push_back(entry.sequence);
            }
        }
        return tokens;
    }

    /// Every source that holds the resource, in lookup order. The first is the
    /// one resolve answers with; the rest are what it shadows.
    template <class Holds>
    std::vector<const Entry *> candidates(Holds holds) const {
        std::vector<const Entry *> found;
        for (const auto &entry : _entries) {
            if (holds(entry)) {
                found.push_back(&entry);
            }
        }
        return found;
    }

    /// How a lookup answered by this source reports it.
    static ResourceSourceRef sourceRef(const Entry &entry) {
        ResourceSourceRef ref;
        ref.form = entry.form;
        ref.path = entry.path;
        ref.bucket = entry.bucket;
        ref.owner = entry.owner;
        ref.sequence = entry.sequence;
        return ref;
    }

    iterator begin() { return _entries.begin(); }
    iterator end() { return _entries.end(); }
    const_iterator begin() const { return _entries.begin(); }
    const_iterator end() const { return _entries.end(); }

    bool empty() const { return _entries.empty(); }
    std::size_t size() const { return _entries.size(); }

private:
    Entries _entries;
    std::uint64_t _catalogue {nextResourceCatalogue()};
    std::uint64_t _generation {0};

    void enter(Entry entry, bool mountedAfresh) {
        auto required = entry.bucket ? ResourceSourceOrder::Bucketed
                                     : ResourceSourceOrder::Insertion;
        auto current = order();
        // The mode is checked before the sequence is spent, so a rejected mount
        // leaves the list exactly as it was, token included.
        if (current != ResourceSourceOrder::Empty && current != required) {
            throw ValidationException(
                required == ResourceSourceOrder::Bucketed
                    ? "Cannot mount a bucketed source into an insertion-ordered resource source list"
                    : "Cannot mount an unbucketed source into a bucketed resource source list");
        }
        entry.entered = ++resourceMountSequence();
        if (mountedAfresh) {
            entry.sequence = entry.entered;
        }
        ++_generation;
        if (current == ResourceSourceOrder::Empty ||
            current == ResourceSourceOrder::Insertion) {
            _entries.push_front(std::move(entry));
            return;
        }
        // Every entry carries a bucket in this mode, which is what the check
        // above maintains, so neither dereference here needs a guard.
        auto rank = bucketRank(*entry.bucket);
        auto position = std::find_if(_entries.begin(), _entries.end(), [rank](const Entry &other) {
            return bucketRank(*other.bucket) >= rank;
        });
        _entries.insert(position, std::move(entry));
    }

    template <class Predicate>
    void removeIf(Predicate predicate) {
        auto before = _entries.size();
        _entries.remove_if(predicate);
        if (_entries.size() != before) {
            ++_generation;
        }
    }
};

} // namespace resource

} // namespace reone
