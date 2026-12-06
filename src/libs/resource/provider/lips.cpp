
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

#include "reone/resource/provider/lips.h"

#include "reone/graphics/format/lipreader.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

std::shared_ptr<LipAnimation> Lips::doGet(const std::string &resRef, ResourceReads &reads) {
    auto res = reads.find(_resources, ResourceId(resRef, ResType::Lip));
    if (!res) {
        return nullptr;
    }
    auto stream = MemoryInputStream(res->data);
    auto reader = LipReader(stream, resRef);
    // A file that is empty, ends before its entries do, or does not start with
    // the LIP signature gives no animation, so the line is spoken without
    // mouth movement instead of ending the engine.
    try {
        reader.load();
    } catch (const EndOfStreamException &) {
        warn("Lip sync cut off: " + resRef, LogChannel::Resources);
        return nullptr;
    } catch (const ValidationException &e) {
        warn(std::string("Lip sync unreadable (") + e.what() + "): " + resRef, LogChannel::Resources);
        return nullptr;
    }
    return reader.animation();
}

} // namespace resource

} // namespace reone
