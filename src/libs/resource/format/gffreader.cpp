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

#include "reone/resource/format/gffreader.h"

#include <limits>

#include <boost/core/bit.hpp>

#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"

namespace reone {

namespace resource {

void GffReader::load() {
    // A load that was refused leaves what it had come to.
    _nesting.clear();

    std::string signature = _gff.readString(8);

    _structOffset = _gff.readUint32();
    _structCount = _gff.readUint32();
    _fieldOffset = _gff.readUint32();
    _fieldCount = _gff.readUint32();
    _labelOffset = _gff.readUint32();
    _labelCount = _gff.readUint32();
    _fieldDataOffset = _gff.readUint32();
    _fieldDataCount = _gff.readUint32();
    _fieldIndicesOffset = _gff.readUint32();
    _fieldIncidesCount = _gff.readUint32();
    _listIndicesOffset = _gff.readUint32();
    _listIndicesCount = _gff.readUint32();

    _root = std::move(readStruct(0));
    _root->setSignature(signature);
}

std::unique_ptr<Gff> GffReader::readStruct(int idx) {
    if (std::find(_nesting.begin(), _nesting.end(), idx) != _nesting.end()) {
        throw ValidationException("GFF struct " + std::to_string(idx) + " is inside itself");
    }
    if (_nesting.size() == kMaxNesting) {
        throw ValidationException("GFF structs are nested more than " + std::to_string(kMaxNesting) + " deep");
    }
    _nesting.push_back(idx);

    _gff.seek(_structOffset + 12ll * idx);

    uint32_t type = _gff.readUint32();
    uint32_t dataOffset = _gff.readUint32();
    uint32_t fieldCount = _gff.readUint32();

    auto fields = std::vector<Gff::Field>();

    if (fieldCount == 1) {
        fields.push_back(readField(dataOffset));
    } else {
        std::vector<uint32_t> indices(readFieldIndices(dataOffset, fieldCount));
        for (auto &idx : indices) {
            fields.push_back(readField(idx));
        }
    }

    _nesting.pop_back();
    return std::make_unique<Gff>(type, std::move(fields));
}

Gff::Field GffReader::readField(int idx) {
    _gff.seek(_fieldOffset + 12ll * idx);

    uint32_t type = _gff.readUint32();
    uint32_t labelIndex = _gff.readUint32();
    uint32_t dataOrDataOffset = _gff.readUint32();

    Gff::Field field;
    field.type = static_cast<Gff::FieldType>(type);
    field.label = readLabel(labelIndex);

    switch (field.type) {
    case Gff::FieldType::Byte:
    case Gff::FieldType::Word:
    case Gff::FieldType::Dword:
        field.uintValue = dataOrDataOffset;
        break;
    case Gff::FieldType::Char:
    case Gff::FieldType::Short:
    case Gff::FieldType::Int:
        field.intValue = *reinterpret_cast<int *>(&dataOrDataOffset);
        break;
    case Gff::FieldType::Dword64:
        field.uint64Value = readQWordFieldData(dataOrDataOffset);
        break;
    case Gff::FieldType::Int64: {
        uint64_t tmp = readQWordFieldData(dataOrDataOffset);
        field.int64Value = *reinterpret_cast<int64_t *>(&tmp);
        break;
    }
    case Gff::FieldType::Float:
        field.floatValue = boost::core::bit_cast<float>(dataOrDataOffset);
        break;
    case Gff::FieldType::Double: {
        uint64_t tmp = readQWordFieldData(dataOrDataOffset);
        field.doubleValue = boost::core::bit_cast<double>(tmp);
        break;
    }
    case Gff::FieldType::CExoString:
        field.strValue = readStringFieldData(dataOrDataOffset);
        break;
    case Gff::FieldType::ResRef:
        field.strValue = readResRefFieldData(dataOrDataOffset);
        break;
    case Gff::FieldType::CExoLocString: {
        LocString locString(readCExoLocStringFieldData(dataOrDataOffset));
        field.intValue = locString.strRef;
        field.locSubstrings = std::move(locString.substrings);
        if (!field.locSubstrings.empty()) {
            field.strValue = field.locSubstrings.front().text;
        }
        break;
    }
    case Gff::FieldType::Void:
        field.data = readByteBufferFieldData(dataOrDataOffset);
        break;
    case Gff::FieldType::Struct:
        field.children.push_back(readStruct(dataOrDataOffset));
        break;
    case Gff::FieldType::List: {
        if (dataOrDataOffset == std::numeric_limits<uint32_t>::max()) {
            break;
        }
        std::vector<uint32_t> list(readList(dataOrDataOffset));
        for (auto &item : list) {
            field.children.push_back(readStruct(item));
        }
        break;
    }
    case Gff::FieldType::Orientation: {
        std::vector<float> values(_gff.readFloatArrayAt(_fieldDataOffset + dataOrDataOffset, 4));
        field.quatValue = glm::quat(values[0], values[1], values[2], values[3]);
        break;
    }
    case Gff::FieldType::Vector: {
        std::vector<float> values(_gff.readFloatArrayAt(_fieldDataOffset + dataOrDataOffset, 3));
        field.vecValue = glm::make_vec3(values.data());
        break;
    }
    case Gff::FieldType::StrRef:
        field.intValue = readStrRefFieldData(dataOrDataOffset);
        break;
    default:
        throw ValidationException("Unsupported field type: " + std::to_string(type));
    }

    return field;
}

std::string GffReader::readLabel(int idx) {
    uint32_t off = _labelOffset + 16 * idx;
    return _gff.readStringAt(off, 16);
}

std::vector<uint32_t> GffReader::readFieldIndices(uint32_t off, uint32_t count) {
    return _gff.readAt<std::vector<uint32_t>>(_fieldIndicesOffset + off, [this, count]() {
        checkFileHolds("GFF struct", 4ull * count);
        return _gff.readUint32Array(count);
    });
}

uint64_t GffReader::readQWordFieldData(uint32_t off) {
    return _gff.readAt<uint64_t>(_fieldDataOffset + off, [this]() {
        return _gff.readUint64();
    });
}

std::string GffReader::readStringFieldData(uint32_t off) {
    return _gff.readAt<std::string>(_fieldDataOffset + off, [this]() {
        uint32_t size = _gff.readUint32();
        checkFileHolds("CExoString", size);
        return _gff.readString(size);
    });
}

std::string GffReader::readResRefFieldData(uint32_t off) {
    return _gff.readAt<std::string>(_fieldDataOffset + off, [this]() {
        uint8_t size = _gff.readByte();
        return _gff.readString(size);
    });
}

GffReader::LocString GffReader::readCExoLocStringFieldData(uint32_t off) {
    return _gff.readAt<LocString>(_fieldDataOffset + off, [this]() {
        uint32_t size = _gff.readUint32();
        if (size < 8) {
            throw ValidationException("Invalid CExoLocString size");
        }
        auto end = static_cast<uint64_t>(_gff.position()) + size;
        if (end > _gff.length()) {
            throw ValidationException("CExoLocString extends beyond GFF data");
        }
        int32_t ref = _gff.readInt32();
        uint32_t count = _gff.readUint32();
        if (count > (size - 8) / 8) {
            throw ValidationException("Invalid CExoLocString substring count");
        }

        LocString loc;
        loc.strRef = ref;
        loc.substrings.reserve(count);
        std::unordered_set<uint32_t> ids;
        for (uint32_t i = 0; i < count; ++i) {
            if (static_cast<uint64_t>(_gff.position()) + 8 > end) {
                throw ValidationException("Invalid CExoLocString substring header");
            }
            uint32_t id = _gff.readUint32();
            uint32_t ssSize = _gff.readUint32();
            if (ssSize > end - _gff.position()) {
                throw ValidationException("Invalid CExoLocString substring length");
            }
            if (!ids.insert(id).second) {
                throw ValidationException("Duplicate CExoLocString substring ID");
            }
            loc.substrings.push_back(Gff::LocSubstring {id, _gff.readString(ssSize)});
        }
        if (_gff.position() != end) {
            throw ValidationException("CExoLocString size does not match its contents");
        }
        return loc;
    });
}

int32_t GffReader::readStrRefFieldData(uint32_t off) {
    return _gff.readAt<int32_t>(_fieldDataOffset + off, [this]() {
        uint32_t size = _gff.readUint32();
        int32_t ref = _gff.readInt32();
        return ref;
    });
}

ByteBuffer GffReader::readByteBufferFieldData(uint32_t off) {
    return _gff.readAt<ByteBuffer>(_fieldDataOffset + off, [this]() {
        uint32_t size = _gff.readUint32();
        if (size == 0) {
            return ByteBuffer();
        }
        checkFileHolds("Void data", size);
        return _gff.readBytes(size);
    });
}

std::vector<uint32_t> GffReader::readList(uint32_t off) {
    return _gff.readAt<std::vector<uint32_t>>(_listIndicesOffset + off, [this]() {
        uint32_t count = _gff.readUint32();
        checkFileHolds("GFF list", 4ull * count);
        return _gff.readUint32Array(count);
    });
}

// A size is only what the file says it is: it is checked before memory is
// made for what it counts.
void GffReader::checkFileHolds(const std::string &what, uint64_t size) const {
    if (size > _gff.bytesLeft()) {
        throw ValidationException(what + " extends beyond GFF data");
    }
}

} // namespace resource

} // namespace reone
