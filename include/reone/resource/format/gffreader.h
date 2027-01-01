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

#include "reone/system/binaryreader.h"
#include "reone/system/stream/input.h"

#include "../gff.h"

namespace reone {

namespace resource {

class GffReader : boost::noncopyable {
public:
    /**
     * How deep structs may be nested, the root counting as one. Each level is
     * read by a call within the last, so what a file may ask for has to have
     * an end. The deepest file known, a saved area, goes ten deep.
     */
    static constexpr size_t kMaxNesting = 128;

    GffReader(IInputStream &gff) :
        _gff(gff) {
    }

    /**
     * @throws ValidationException when a struct is inside itself, when structs
     * are nested more than kMaxNesting deep, or when a list, a text or other
     * data is longer than the file has left
     */
    void load();

    std::shared_ptr<Gff> root() const {
        return _root;
    }

private:
    struct LocString {
        int32_t strRef {-1};
        std::vector<Gff::LocSubstring> substrings;
    };

    BinaryReader _gff;

    uint32_t _structOffset {0};
    int _structCount {0};
    uint32_t _fieldOffset {0};
    int _fieldCount {0};
    uint32_t _labelOffset {0};
    int _labelCount {0};
    uint32_t _fieldDataOffset {0};
    int _fieldDataCount {0};
    uint32_t _fieldIndicesOffset {0};
    int _fieldIncidesCount {0};
    uint32_t _listIndicesOffset {0};
    int _listIndicesCount {0};
    std::shared_ptr<Gff> _root;
    /** The structs being read, each inside the one before it. */
    std::vector<int> _nesting;

    std::unique_ptr<Gff> readStruct(int idx);
    Gff::Field readField(int idx);
    std::string readLabel(int idx);
    std::vector<uint32_t> readFieldIndices(uint32_t off, uint32_t count);
    uint64_t readQWordFieldData(uint32_t off);
    std::string readStringFieldData(uint32_t off);
    std::string readResRefFieldData(uint32_t off);
    LocString readCExoLocStringFieldData(uint32_t off);
    int32_t readStrRefFieldData(uint32_t off);
    ByteBuffer readByteBufferFieldData(uint32_t off);
    std::vector<uint32_t> readList(uint32_t off);
    void checkFileHolds(const std::string &what, uint64_t size) const;
};

} // namespace resource

} // namespace reone
