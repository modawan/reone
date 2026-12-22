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

#include "reone/resource/container/folder.h"

#include "reone/resource/container/utils.h"
#include "reone/resource/typeutil.h"
#include "reone/system/stream/filereader.h"

namespace reone {

namespace resource {

void FolderResourceContainer::init() {
    loadDirectory(_path);
}

void FolderResourceContainer::loadDirectory(const std::filesystem::path &path) {
    for (auto &entry : std::filesystem::directory_iterator(path)) {
        if (entry.is_directory()) {
            loadDirectory(entry.path());
            continue;
        }
        // A file with no extension names no resource type.
        if (!entry.path().has_extension()) {
            continue;
        }
        auto ext = boost::to_lower_copy(entry.path().extension().string().substr(1));
        auto resType = getResTypeByExt(ext, false);
        if (resType == ResType::Invalid) {
            continue;
        }
        auto resRef = boost::to_lower_copy(entry.path().filename().replace_extension("").string());
        auto resId = ResourceId(resRef, resType);

        Resource res;
        res.path = entry.path();
        res.type = resType;

        _resourceIds.insert(resId);
        _idToResource.insert(std::make_pair(resId, std::move(res)));
    }
}

// The file is opened here and kept open by what is returned: reads go on
// from that file, as long as it was then, whatever is done since to the
// folder or to the name the file had in it.
std::shared_ptr<const IResourceBytes> FolderResourceContainer::openResource(const ResourceId &id) const {
    auto it = _idToResource.find(id);
    if (it == _idToResource.end()) {
        return nullptr;
    }
    auto file = std::make_shared<const FileReader>(it->second.path);
    auto size = file->size();
    return std::make_shared<ResourceRange<FileReader>>(std::move(file), 0, size, it->second.path.string());
}

std::optional<ByteBuffer> FolderResourceContainer::findResourceData(const ResourceId &id) const {
    auto it = _idToResource.find(id);
    if (it == _idToResource.end()) {
        return std::nullopt;
    }
    auto &resource = it->second;

    auto file = FileReader(resource.path);
    if (file.size() == 0) {
        return ByteBuffer();
    }

    ByteBuffer buf;
    buf.resize(file.size());
    file.readAt(0, buf.data(), buf.size());

    return buf;
}

// A file that cannot be asked its size is given none to hold: reading it is
// what reports that it cannot be read.
std::optional<std::uint64_t> FolderResourceContainer::resourceSize(const ResourceId &id) const {
    auto it = _idToResource.find(id);
    if (it == _idToResource.end()) {
        return std::nullopt;
    }
    std::error_code error;
    auto size = std::filesystem::file_size(it->second.path, error);
    return error ? 0 : static_cast<std::uint64_t>(size);
}

} // namespace resource

} // namespace reone
