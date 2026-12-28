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

#include "reone/game/event.h"

#include "reone/game/object.h"
#include "reone/script/types.h"

namespace reone {

namespace game {

Event::Event(
    int number,
    std::vector<int32_t> integers,
    std::vector<float> floats,
    std::vector<std::string> strings,
    std::vector<std::shared_ptr<Object>> objects) :
    Event(number, std::move(integers), std::move(floats), std::move(strings), std::move(objects), std::vector<uint32_t> {}) {
}

Event::Event(
    int number,
    std::vector<int32_t> integers,
    std::vector<float> floats,
    std::vector<std::string> strings,
    std::vector<std::shared_ptr<Object>> objects,
    std::vector<uint32_t> objectIds) :
    _number(number),
    _integers(std::move(integers)),
    _floats(std::move(floats)),
    _strings(std::move(strings)) {
    _objects.reserve(objects.size());
    _objectIds.reserve(objects.size());
    for (size_t index = 0; index < objects.size(); ++index) {
        _objects.emplace_back(objects[index]);
        if (objects[index]) {
            _objectIds.push_back(objects[index]->id());
        } else {
            _objectIds.push_back(index < objectIds.size() ? objectIds[index] : script::kObjectInvalid);
        }
    }
}

std::vector<uint32_t> Event::objects() const {
    std::vector<uint32_t> result;
    result.reserve(_objects.size());
    for (size_t index = 0; index < _objects.size(); ++index) {
        if (_objects[index].empty()) {
            result.push_back(_objectIds[index]);
            continue;
        }
        auto object = _objects[index].resolve();
        result.push_back(object ? object->id() : script::kObjectInvalid);
    }
    return result;
}

bool Event::equalForScript(const script::EngineType &other) const {
    const auto &event = static_cast<const Event &>(other);
    return _number == event._number && _integers == event._integers && _floats == event._floats &&
           _strings == event._strings && _objectIds == event._objectIds;
}

bool Event::equalsUnsetForScript() const {
    return _integers.empty() && _floats.empty() && _strings.empty() && _objectIds.empty();
}

} // namespace game

} // namespace reone
