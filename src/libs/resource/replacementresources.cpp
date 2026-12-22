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

#include "reone/resource/replacementresources.h"

#include "reone/resource/exception/notfound.h"

namespace reone {

namespace resource {

void ReplacementResources::clear() {
    _backend->clear();
}

void ReplacementResources::clearOwner(ResourceOwner owner) {
    _backend->clearOwner(owner);
}

ResourceMountToken ReplacementResources::mountToken() const {
    return _backend->mountToken();
}

void ReplacementResources::rollbackTo(ResourceMountToken token) {
    _backend->rollbackTo(token);
}

void ReplacementResources::addEXE(const std::filesystem::path &path, std::optional<ResourceSourceBucket> bucket) {
    _backend->addEXE(path, bucket);
}

void ReplacementResources::addKEY(const std::filesystem::path &path, std::optional<ResourceSourceBucket> bucket) {
    _backend->addKEY(path, bucket);
}

void ReplacementResources::addERF(const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket) {
    _backend->addERF(path, owner, bucket);
}

void ReplacementResources::addMemERF(ByteBuffer buffer, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket) {
    _backend->addMemERF(std::move(buffer), owner, bucket);
}

void ReplacementResources::addRIM(const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket) {
    _backend->addRIM(path, owner, bucket);
}

void ReplacementResources::addMemRIM(ByteBuffer buffer, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket) {
    _backend->addMemRIM(std::move(buffer), owner, bucket);
}

void ReplacementResources::addFolder(const std::filesystem::path &path, ResourceOwner owner, std::optional<ResourceSourceBucket> bucket) {
    _backend->addFolder(path, owner, bucket);
}

Resource ReplacementResources::get(const ResourceId &id) {
    auto data = find(id);
    if (!data) {
        throw ResourceNotFoundException(id.string());
    }
    return *data;
}

// A detached list reads the replacements as they stood when it was taken: one
// set or removed in the game afterwards does not reach it.
std::unique_ptr<IResources> ReplacementResources::detached(const std::set<ResourceOwner> &excludedOwners) const {
    return std::make_unique<ReplacementResources>(_backend->detached(excludedOwners), _replacements.snapshot());
}

std::optional<Resource> ReplacementResources::find(const ResourceId &id) {
    auto replacement = _replacements.findResourceReplacement(id);
    if (replacement) {
        return replacement;
    }
    auto resource = _backend->find(id);
    if (resource) {
        resource->source.replacementRevision = _replacements.revision(id);
    }
    return resource;
}

std::optional<OpenedResource> ReplacementResources::open(const ResourceId &id) {
    auto replacement = _replacements.openResourceReplacement(id);
    if (replacement) {
        return replacement;
    }
    auto resource = _backend->open(id);
    if (resource) {
        resource->source.replacementRevision = _replacements.revision(id);
    }
    return resource;
}

std::optional<std::uint64_t> ReplacementResources::size(const ResourceId &id) const {
    if (auto size = _replacements.replacementSize(id)) {
        return size;
    }
    return _backend->size(id);
}

std::optional<ResourceSourceRef> ReplacementResources::locate(const ResourceId &id) const {
    auto replacement = _replacements.findResourceReplacement(id);
    if (replacement) {
        return replacement->source;
    }
    auto source = _backend->locate(id);
    if (source) {
        source->replacementRevision = _replacements.revision(id);
    }
    return source;
}

std::vector<ResourceSourceRef> ReplacementResources::explain(const ResourceId &id) const {
    std::vector<ResourceSourceRef> sources;
    auto replacement = _replacements.findResourceReplacement(id);
    if (replacement) {
        sources.push_back(replacement->source);
    }
    auto revision = _replacements.revision(id);
    for (auto &source : _backend->explain(id)) {
        source.replacementRevision = revision;
        sources.push_back(std::move(source));
    }
    return sources;
}

ResourceViewIdentity ReplacementResources::viewIdentity(const std::set<ResourceOwner> &excludedOwners) const {
    auto identity = _backend->viewIdentity(excludedOwners);
    identity.replacements = _replacements.generation();
    return identity;
}

std::uint64_t ReplacementResources::generation() const {
    // Both counters only ever grow, so their sum changes whenever either does.
    return _backend->generation() + _replacements.generation();
}

} // namespace resource

} // namespace reone
