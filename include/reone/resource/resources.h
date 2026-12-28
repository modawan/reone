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

#include "reone/system/types.h"

#include "container.h"
#include "container/memory.h"
#include "id.h"
#include "resource.h"
#include "sourcelist.h"

#include <set>

namespace reone {

namespace resource {

struct ResourceContainerPair {
    /// Shared with every detached list the source was copied into.
    std::shared_ptr<IResourceContainer> provider;
    ResourceOwner owner;
    std::optional<ResourceSourceBucket> bucket;
    ResourceSourceForm form;
    std::filesystem::path path;
    /// Names the mount, in every list that holds it.
    ResourceMountToken sequence {0};
    /// When this list took it in.
    ResourceMountToken entered {0};
};

using ResourceContainerList = ResourceSourceList<ResourceContainerPair>;

/**
 * Facade over the sources game data is read from.
 *
 * Every mount takes an optional bucket. Passing none keeps the source in the
 * insertion order the engine has always used, which is what all current
 * callers do; passing one places the source in the raw lookup order instead.
 * Which sources belong in which bucket is a decision for the callers, not for
 * this layer.
 *
 * The two are not mixed: whichever a backend is given first fixes how it
 * orders sources until it is emptied, and mounting across that choice throws
 * ValidationException. A caller migrating to buckets migrates every mount it
 * makes, because an unbucketed source has no position in the raw lookup order
 * to be ranked at.
 *
 * Every mount also takes an owner, which says what retires the source. Owner
 * and bucket are independent: clearing an owner never reorders what remains,
 * and a bucket never implies a lifetime.
 *
 * Every lookup reports the source that answered it (Resource::source), and
 * locate reports the same without reading anything. Whatever is decoded from
 * a resource is only as current as that report: once locate answers an id
 * differently, a lookup would no longer read the bytes it was decoded from.
 */
class IResources {
public:
    virtual ~IResources() = default;

    virtual void clear() = 0;

    /// Retire every source of one owner. The other owners are untouched, and
    /// the order of what remains does not change.
    virtual void clearOwner(ResourceOwner owner) = 0;

    /// The token a mount would take next, for undoing an operation that fails
    /// partway through. Prefer ResourceMountTransaction over calling this and
    /// rollbackTo by hand.
    virtual ResourceMountToken mountToken() const = 0;

    /// Retire every source that entered this list at or after the token,
    /// whatever its owner.
    virtual void rollbackTo(ResourceMountToken token) = 0;

    virtual void addEXE(const std::filesystem::path &path,
                        std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addKEY(const std::filesystem::path &path,
                        std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addERF(const std::filesystem::path &path,
                        ResourceOwner owner = ResourceOwner::Global,
                        std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addMemERF(ByteBuffer buffer,
                           ResourceOwner owner,
                           std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addRIM(const std::filesystem::path &path,
                        ResourceOwner owner = ResourceOwner::Global,
                        std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addMemRIM(ByteBuffer buffer,
                           ResourceOwner owner = ResourceOwner::Global,
                           std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;
    virtual void addFolder(const std::filesystem::path &path,
                           ResourceOwner owner = ResourceOwner::Global,
                           std::optional<ResourceSourceBucket> bucket = std::nullopt) = 0;

    virtual Resource get(const ResourceId &id) = 0;
    virtual std::optional<Resource> find(const ResourceId &id) = 0;

    /**
     * The resource find would give, opened to be read by range instead of
     * read whole: the same source answers, and no bytes of the resource are
     * read here. What is returned reads from that source and no other for
     * as long as it is held, whatever is mounted, unmounted or replaced
     * since.
     *
     * @throws ResourceReadException when the source that answers cannot
     * open the resource
     */
    virtual std::optional<OpenedResource> open(const ResourceId &id) = 0;

    /**
     * How many bytes find would give for id, without reading them; none when
     * no source holds it. For reserving room before a resource is read.
     */
    virtual std::optional<std::uint64_t> size(const ResourceId &id) const = 0;

    /// The source a lookup of id would be answered by, without reading it.
    virtual std::optional<ResourceSourceRef> locate(const ResourceId &id) const = 0;

    /**
     * Every source holding id, in the order a lookup consults them: the first
     * answers it and the rest are shadowed. For diagnosing why a resource
     * comes from where it does.
     */
    virtual std::vector<ResourceSourceRef> explain(const ResourceId &id) const = 0;

    /**
     * Changes whenever the answer to some lookup may have changed: a source
     * was mounted or retired, or a replacement was set or removed. While it
     * stays the same, locate answers every id as it did before.
     */
    virtual std::uint64_t generation() const = 0;

    /**
     * Resolve through the normal lookup order while ignoring sources whose
     * lifetime owner is excluded.
     *
     * Destination preflight uses this to inspect a temporarily mounted module
     * beside the still-authoritative one. The candidate keeps its real bucket
     * precedence (including loose overrides), while the outgoing module's
     * generic resource names cannot satisfy the lookup accidentally.
     */
    /**
     * A list of its own holding the sources of every owner but the excluded
     * ones, open as they are here. Mounting into it, or retiring from it,
     * leaves this list as it is: a module is prepared in one while the
     * module being left stays mounted here.
     */
    virtual std::unique_ptr<IResources> detached(const std::set<ResourceOwner> &excludedOwners) const = 0;

    /**
     * What lookups through this list rest on when the excluded owners'
     * sources are passed over. Something prepared from a detached list is
     * still good for this one while this stays what it was when the list was
     * detached.
     */
    virtual ResourceViewIdentity viewIdentity(const std::set<ResourceOwner> &excludedOwners) const = 0;

    /**
     * The sources that entered this list at or after the token, in the order
     * they entered, each with the container it reads through.
     */
    virtual std::vector<ResourceContainerPair> mountsSince(ResourceMountToken token) const = 0;
    /**
     * Mounts a source another list has already opened, under the owner and in
     * the bucket it has there; the container is shared, not opened again. It
     * is the same mount, so lookups it answers report the source they
     * reported there. It enters this list at the next token, so a rollback to
     * a token read before it was adopted takes it back out. Adopting what
     * mountsSince gave, in that order, leaves the sources ranked as they were
     * in the list they came from.
     */
    virtual void adopt(ResourceContainerPair mount) = 0;
};

class Resources : public IResources, boost::noncopyable {
public:
    void clear() override {
        _containers.clear();
    }

    void clearOwner(ResourceOwner owner) override {
        _containers.clearOwner(owner);
    }

    ResourceMountToken mountToken() const override {
        return _containers.mountToken();
    }

    void rollbackTo(ResourceMountToken token) override {
        _containers.rollbackTo(token);
    }

    /// Mount resources the caller has placed in memory.
    void add(std::unique_ptr<MemoryResourceContainer> provider,
             ResourceOwner owner = ResourceOwner::Global,
             std::optional<ResourceSourceBucket> bucket = std::nullopt) {
        mount(std::move(provider), ResourceSourceForm::Memory, {}, owner, bucket);
    }

    void addEXE(const std::filesystem::path &path,
                std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addKEY(const std::filesystem::path &path,
                std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addERF(const std::filesystem::path &path,
                ResourceOwner owner = ResourceOwner::Global,
                std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addMemERF(ByteBuffer buffer,
                   ResourceOwner owner,
                   std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addRIM(const std::filesystem::path &path,
                ResourceOwner owner = ResourceOwner::Global,
                std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addMemRIM(ByteBuffer buffer,
                   ResourceOwner owner = ResourceOwner::Global,
                   std::optional<ResourceSourceBucket> bucket = std::nullopt) override;
    void addFolder(const std::filesystem::path &path,
                   ResourceOwner owner = ResourceOwner::Global,
                   std::optional<ResourceSourceBucket> bucket = std::nullopt) override;

    Resource get(const ResourceId &id) override;
    std::optional<Resource> find(const ResourceId &id) override;
    std::optional<OpenedResource> open(const ResourceId &id) override;
    std::optional<std::uint64_t> size(const ResourceId &id) const override;
    std::unique_ptr<IResources> detached(const std::set<ResourceOwner> &excludedOwners) const override;
    std::optional<ResourceSourceRef> locate(const ResourceId &id) const override;
    std::vector<ResourceSourceRef> explain(const ResourceId &id) const override;
    std::uint64_t generation() const override { return _containers.generation(); }
    ResourceViewIdentity viewIdentity(const std::set<ResourceOwner> &excludedOwners) const override {
        return ResourceViewIdentity {_containers.catalogue(), _containers.mounts(excludedOwners), 0};
    }

    std::vector<ResourceContainerPair> mountsSince(ResourceMountToken token) const override;
    void adopt(ResourceContainerPair mount) override {
        _containers.adopt(std::move(mount));
    }

    const ResourceContainerList &containers() const { return _containers; }

private:
    ResourceContainerList _containers;

    void mount(std::unique_ptr<IResourceContainer> provider,
               ResourceSourceForm form,
               std::filesystem::path path,
               ResourceOwner owner,
               std::optional<ResourceSourceBucket> bucket) {
        _containers.add(ResourceContainerPair {std::move(provider), owner, bucket, form, std::move(path)});
    }
};

} // namespace resource

} // namespace reone
