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

#include "../id.h"
#include "../sourcelist.h"

namespace reone {

namespace resource {

/**
 * The source that answers a lookup could not give the resource's bytes: its
 * file is cut short, gone or unreadable. The lookup is not answered by any
 * other source, because that would change which one wins.
 */
class ResourceReadException : public std::runtime_error {
public:
    /**
     * @param cause what the source said of the read that failed: the file,
     * and where the offset and size are known, those and what the file held
     */
    ResourceReadException(ResourceId id, ResourceSourceRef source, const std::string &cause) :
        std::runtime_error("Resource " + id.string() + " in " + describe(source) + " cannot be read: " + cause),
        _id(std::move(id)),
        _source(std::move(source)) {
    }

    /** The resource asked for. */
    const ResourceId &id() const { return _id; }

    /** The source that answers for it, and could not give its bytes. */
    const ResourceSourceRef &source() const { return _source; }

private:
    ResourceId _id;
    ResourceSourceRef _source;
};

} // namespace resource

} // namespace reone
