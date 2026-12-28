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

#include "reone/system/stream/fileinput.h"

#include "../container.h"
#include "utils.h"

namespace reone {

namespace resource {

class RimResourceContainer : public IResourceContainer, boost::noncopyable {
public:
    RimResourceContainer(Storage storage) :
        _storage(std::make_shared<const Storage>(std::move(storage))) {}

    void init();

    // IResourceContainer

    std::shared_ptr<const IResourceBytes> openResource(const ResourceId &id) const override;
    std::optional<ByteBuffer> findResourceData(const ResourceId &id) const override;

    std::optional<std::uint64_t> resourceSize(const ResourceId &id) const override {
        auto it = _idToResource.find(id);
        return it != _idToResource.end() ? std::make_optional<std::uint64_t>(it->second.fileSize) : std::nullopt;
    }

    const std::unordered_set<ResourceId> &resourceIds() const override { return _resourceIds; }

    // END IResourceContainer

private:
    struct Resource {
        ResourceId id;
        uint32_t offset {0};
        uint32_t fileSize {0};
    };

    /** Shared with the resources opened from it, which read on after the container goes. */
    std::shared_ptr<const Storage> _storage;

    std::unordered_set<ResourceId> _resourceIds;
    std::unordered_map<ResourceId, Resource> _idToResource;
};

} // namespace resource

} // namespace reone
