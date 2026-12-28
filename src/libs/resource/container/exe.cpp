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

#include "reone/resource/container/exe.h"

#include "reone/resource/container/utils.h"
#include "reone/resource/format/pereader.h"
#include "reone/system/stream/filereader.h"

namespace reone {

namespace resource {

static std::unordered_map<PEResType, ResType> kPEResTypeToResType {
    {PEResType::Cursor, ResType::Cursor}, //
    {PEResType::CursorGroup, ResType::CursorGroup}};

void ExeResourceContainer::init() {
    _exe = std::make_shared<const FileReader>(_path);

    auto exeStream = FileReaderStream(*_exe);
    auto reader = PeReader(exeStream);
    reader.load();

    for (auto &peRes : reader.resources()) {
        auto resType = kPEResTypeToResType.find(peRes.type);
        if (resType == kPEResTypeToResType.end()) {
            continue;
        }
        auto resId = ResourceId(std::to_string(peRes.name), resType->second);
        _resourceIds.insert(resId);
        Resource res;
        res.offset = peRes.offset;
        res.size = peRes.size;
        _idToResource.insert(std::make_pair(resId, std::move(res)));
    }
}

std::shared_ptr<const IResourceBytes> ExeResourceContainer::openResource(const ResourceId &id) const {
    auto it = _idToResource.find(id);
    if (it == _idToResource.end()) {
        return nullptr;
    }
    return std::make_shared<ResourceRange<FileReader>>(_exe, it->second.offset, it->second.size, id.string());
}

std::optional<ByteBuffer> ExeResourceContainer::findResourceData(const ResourceId &id) const {
    auto it = _idToResource.find(id);
    if (it == _idToResource.end()) {
        return std::nullopt;
    }
    auto &res = it->second;
    if (res.size == 0) {
        return ByteBuffer();
    }
    ByteBuffer buf;
    buf.resize(res.size);

    _exe->readAt(res.offset, buf.data(), buf.size());

    return buf;
}

} // namespace resource

} // namespace reone
