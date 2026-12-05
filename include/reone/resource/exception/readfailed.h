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

namespace reone {

namespace resource {

/**
 * The source that answers a lookup could not give the resource's bytes: its
 * file is cut short, gone or unreadable. The lookup is not answered by any
 * other source, because that would change which one wins.
 */
class ResourceReadException : public std::runtime_error {
public:
    ResourceReadException(const std::string &message) :
        std::runtime_error(message) {
    }
};

} // namespace resource

} // namespace reone
