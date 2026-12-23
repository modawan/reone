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

#include <array>

#include "mesh.h"

namespace reone {

namespace graphics {

/**
 * The most quads drawn in one draw from the quads mesh; more are drawn in
 * several. The number is a choice, not a limit of the drawing, and a
 * border's run of pieces is far fewer. The mesh's faces index its
 * 4 * kMaxImageQuads vertices in 16 bits, so they must stay within 65,536.
 */
constexpr int kMaxImageQuads = 1024;
static_assert(4 * kMaxImageQuads <= 65536, "the quads mesh's vertices must be indexable in 16 bits");

/** A corner of the unit quad: where it lies, and where on the image. */
struct UnitQuadCorner {
    float x;
    float y;
    float u;
    float v;
};

/**
 * The unit quad's corners, in the order its faces index them. The quad
 * meshes and the quads drawn together (drawImages) are made from them, so
 * both map an image alike.
 */
constexpr std::array<UnitQuadCorner, 4> kUnitQuadCorners {{
    {0.0f, 0.0f, 0.0f, 1.0f},
    {1.0f, 0.0f, 1.0f, 1.0f},
    {1.0f, 1.0f, 1.0f, 0.0f},
    {0.0f, 1.0f, 0.0f, 0.0f},
}};

struct MeshName {
    static constexpr char quad[] = "quad";
    /**
     * Room for kMaxImageQuads quads, whose vertices are made anew for each
     * draw of several (drawImages).
     */
    static constexpr char quads[] = "quads";
    static constexpr char quadNDC[] = "quad_ndc";
    static constexpr char billboard[] = "billboard";
    static constexpr char particle[] = "particle";
    static constexpr char grass[] = "grass";
    static constexpr char aabb[] = "box";
    static constexpr char cubemap[] = "cubemap";
};

class IMeshRegistry {
public:
    virtual ~IMeshRegistry() = default;

    virtual Mesh &get(const std::string &name) = 0;
};

class Statistic;

class MeshRegistry : public IMeshRegistry, boost::noncopyable {
public:
    MeshRegistry(Statistic &statistic) :
        _statistic(statistic) {
    }

    ~MeshRegistry() { deinit(); }

    void init();
    void deinit();

    void add(std::string name, std::shared_ptr<Mesh> mesh) {
        _nameToMesh[std::move(name)] = std::move(mesh);
    }

    Mesh &get(const std::string &name) override {
        auto mesh = _nameToMesh.find(name);
        if (mesh == _nameToMesh.end()) {
            throw std::runtime_error("Mesh not found by name: " + name);
        }
        return *mesh->second;
    }

private:
    Statistic &_statistic;

    bool _inited {false};

    std::map<std::string, std::shared_ptr<Mesh>> _nameToMesh;
};

} // namespace graphics

} // namespace reone
