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

#include "id.h"

namespace reone {

namespace resource {

/**
 * A resource's bytes, read a range at a time rather than all at once.
 *
 * It keeps open what it reads from, so it goes on reading the bytes it was
 * opened on after its container is unmounted, replaced or destroyed. It never
 * reads from any other source than that one.
 */
class IResourceBytes {
public:
    virtual ~IResourceBytes() = default;

    /** How many bytes the resource holds. */
    virtual std::uint64_t size() const = 0;

    /**
     * Reads exactly length bytes starting at offset, which counts from the
     * resource's first byte. Only those bytes are read. Safe to call from
     * any number of threads at once: no read moves another's place.
     *
     * @throws FileReadException when the resource holds fewer bytes from
     * offset: the read is refused and nothing is written to buf. Also when
     * reading from the source fails: buf may then hold part of the range
     */
    virtual void readAt(std::uint64_t offset, char *buf, size_t length) const = 0;
};

class IResourceContainer {
public:
    virtual ~IResourceContainer() {
    }

    /**
     * The resource's bytes, to be read by range; none when the container
     * does not hold it. Nothing of the resource is read here. Safe to call
     * from any number of threads at once.
     *
     * @throws FileNotFoundException when a loose file cannot be opened
     */
    virtual std::shared_ptr<const IResourceBytes> openResource(const ResourceId &id) const = 0;

    /** Safe to call from any number of threads at once. */
    virtual std::optional<ByteBuffer> findResourceData(const ResourceId &id) const = 0;

    /**
     * How many bytes findResourceData would give for the resource, without
     * reading it; none when the container does not hold it. Safe to call
     * from any number of threads at once.
     */
    virtual std::optional<std::uint64_t> resourceSize(const ResourceId &id) const = 0;

    virtual const std::unordered_set<ResourceId> &resourceIds() const = 0;
};

/**
 * Open a container, indexed and ready to read.
 *
 * Everything that reads an archive or a folder of loose files by itself opens
 * it here and holds only the interface, so which reader stands behind a
 * format is decided in one place.
 */
std::unique_ptr<IResourceContainer> openKeyBif(const std::filesystem::path &keyPath);
std::unique_ptr<IResourceContainer> openErf(const std::filesystem::path &path);
std::unique_ptr<IResourceContainer> openErf(ByteBuffer bytes);
std::unique_ptr<IResourceContainer> openErf(std::shared_ptr<const ByteBuffer> bytes);
std::unique_ptr<IResourceContainer> openRim(const std::filesystem::path &path);
std::unique_ptr<IResourceContainer> openRim(ByteBuffer bytes);
std::unique_ptr<IResourceContainer> openFolder(const std::filesystem::path &path);
std::unique_ptr<IResourceContainer> openExe(const std::filesystem::path &path);

} // namespace resource

} // namespace reone
