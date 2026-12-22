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

#include "replacements.h"
#include "resources.h"

namespace reone {

namespace resource {

/**
 * A backend with the runtime replacement store above every source it holds.
 *
 * A replaced id is answered by its replacement. Every other id is answered by
 * the backend, and its reference carries the id's current replacement
 * revision, so setting or removing a replacement changes how the id is
 * reported even where the backend's answer stays the same.
 */
class ReplacementResources : public IResources, boost::noncopyable {
public:
    ReplacementResources(std::unique_ptr<IResources> backend,
                         IResourceReplacements &replacements) :
        _backend(std::move(backend)),
        _replacements(replacements) {
    }

    /// Over replacements this holds itself, as a detached list does.
    ReplacementResources(std::unique_ptr<IResources> backend,
                         std::shared_ptr<const IResourceReplacements> replacements) :
        _backend(std::move(backend)),
        _held(std::move(replacements)),
        _replacements(*_held) {
    }

    void clear() override;
    void clearOwner(ResourceOwner owner) override;
    ResourceMountToken mountToken() const override;
    void rollbackTo(ResourceMountToken token) override;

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
    std::uint64_t generation() const override;
    ResourceViewIdentity viewIdentity(const std::set<ResourceOwner> &excludedOwners) const override;
    std::vector<ResourceContainerPair> mountsSince(ResourceMountToken token) const override {
        return _backend->mountsSince(token);
    }
    void adopt(ResourceContainerPair mount) override {
        _backend->adopt(std::move(mount));
    }

private:
    std::unique_ptr<IResources> _backend;
    std::shared_ptr<const IResourceReplacements> _held;
    const IResourceReplacements &_replacements;
};

} // namespace resource

} // namespace reone
