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

#include "../decodedcache.h"
#include "../types.h"

namespace reone {

namespace graphics {

class Walkmesh;
}

namespace resource {

class IWalkmeshes {
public:
    virtual ~IWalkmeshes() = default;

    virtual void clear() = 0;

    /**
     * The walkmesh, or none when no source holds it.
     *
     * @throws ResourceReadException when it is held and cannot be read
     */
    virtual std::shared_ptr<graphics::Walkmesh> get(const std::string &resRef, ResType type) = 0;
};

class Walkmeshes : public IWalkmeshes, boost::noncopyable {
public:
    Walkmeshes(resource::IResources &resources);

    void clear() override;

    std::shared_ptr<graphics::Walkmesh> get(const std::string &resRef, ResType type) override;

private:
    resource::IResources &_resources;

    DecodedCache<ResourceId, graphics::Walkmesh> _cache;
};

} // namespace resource

} // namespace reone
