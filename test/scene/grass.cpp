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

#include <gtest/gtest.h>

#include "reone/graphics/mesh.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/texture.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/grass.h"
#include "reone/system/randomutil.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

using testing::Return;

namespace {

constexpr uint32_t kGrassMaterial = 3;
constexpr uint32_t kDirtMaterial = 1;

/** Records each draw of grass. */
class GrassDrawRecorder : public NullRenderPass {
public:
    struct Draw {
        float radius;
        float quadSize;
        glm::vec3 selfIllumColor;
        bool affectedByFog;
        const Texture *texture;
        const Texture *lightmap;
        std::vector<GrassInstance> instances;
    };
    std::vector<Draw> draws;

    void drawGrass(float radius, float quadSize, const glm::vec3 &selfIllumColor, bool affectedByFog, Texture &texture,
                   std::optional<std::reference_wrapper<Texture>> &lightmap, const std::vector<GrassInstance> &instances) override {
        draws.push_back({radius, quadSize, selfIllumColor, affectedByFog, &texture, lightmap ? &lightmap->get() : nullptr, instances});
    }
};

/** A level square of ground, 8 metres a side, whose corner of least X and Y is at (x, 0). */
struct Square {
    float x;
    uint32_t material {kGrassMaterial};
};

constexpr float kSquareSide = 8.0f;
constexpr float kSquareArea = kSquareSide * kSquareSide;
/** Where the scene has the ground, which the model has at zero. */
constexpr glm::vec3 kGroundOffset {0.0f, 100.0f, 5.0f};

/** A scene of one room's ground, seen from above. */
struct Field : TestScene {
    std::shared_ptr<CameraSceneNode> camera;
    std::shared_ptr<ModelNode> ground;
    GrassProperties properties;
    std::shared_ptr<GrassSceneNode> grass;
    std::shared_ptr<Texture> texture {std::make_shared<Texture>("grass", TextureType::TwoDim, Texture::Properties())};
    std::shared_ptr<Texture> lightmap {std::make_shared<Texture>("room_lm0", TextureType::TwoDim, Texture::Properties())};

    /** @param clustersPerSquare an even number, since each square is two faces */
    Field(const std::vector<Square> &squares, int clustersPerSquare, glm::vec4 probabilities = glm::vec4(0.25f), bool withLightmapUV = true) {
        setRandomSeed(1);
        EXPECT_CALL(resourceModule.textures(), get("room_lm0", TextureUsage::Lightmap)).WillRepeatedly(Return(lightmap));
        std::vector<Mesh::Vertex> vertices;
        std::vector<Mesh::Face> faces;
        for (const auto &square : squares) {
            const auto first = static_cast<uint16_t>(vertices.size());
            for (const auto &corner : {glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(1.0f), glm::vec2(0.0f, 1.0f)}) {
                const glm::vec3 position(square.x + kSquareSide * corner.x, kSquareSide * corner.y, 0.0f);
                auto vertex = Mesh::VertexBuilder().position(position);
                if (withLightmapUV) {
                    vertex.uv2(lightmapUVAt(position));
                }
                vertices.push_back(vertex.build());
            }
            for (const auto &corners : {std::array<int, 3> {0, 1, 2}, std::array<int, 3> {0, 2, 3}}) {
                Mesh::Face face({static_cast<uint16_t>(first + corners[0]), static_cast<uint16_t>(first + corners[1]), static_cast<uint16_t>(first + corners[2])});
                face.material = square.material;
                faces.push_back(face);
            }
        }
        auto layout = Mesh::VertexLayoutBuilder().stride(5 * sizeof(float)).offPosition(0).offUV2(3 * sizeof(float)).build();
        if (!withLightmapUV) {
            layout = Mesh::VertexLayoutBuilder().stride(3 * sizeof(float)).offPosition(0).build();
        }
        auto triangles = std::make_shared<ModelNode::TriangleMesh>();
        triangles->mesh = std::make_shared<Mesh>(std::move(vertices), layout, std::move(faces));
        triangles->lightmap = "room_lm0";
        ground = std::make_shared<ModelNode>(0, "ground", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        ground->setMesh(triangles);

        // A quarter of the density is the clusters on a square metre.
        properties.density = 4.0f * clustersPerSquare / kSquareArea;
        properties.quadSize = 2.0f;
        properties.selfIllumColor = glm::vec3(0.1f, 0.2f, 0.3f);
        properties.probabilities = probabilities;
        properties.materials = {kGrassMaterial};
        properties.texture = texture;
        grass = addRoom(kGroundOffset);

        camera = scene->newCamera();
        seeWithin(100.0f);
        scene->setActiveCamera(camera.get());
        lookFrom(0.0f);
    }

    /** Adds the grass of a room with this ground at \p offset. */
    std::shared_ptr<GrassSceneNode> addRoom(const glm::vec3 &offset) {
        auto node = scene->newGrass(properties, *ground);
        node->setLocalTransform(glm::translate(offset));
        scene->addRoot(node);
        return node;
    }

    static glm::vec2 lightmapUVAt(const glm::vec3 &position) {
        return glm::vec2(position) / 100.0f;
    }

    /** Puts the camera level with the ground, \p x along it. */
    void lookFrom(float x) {
        camera->setLocalTransform(glm::translate(kGroundOffset + glm::vec3(x, 0.0f, 0.0f)));
    }

    /** Has the camera see the ground no farther than \p x to either side of it. */
    void seeWithin(float x) {
        camera->setOrthographicProjection(-x, x, -100.0f, 100.0f, -100.0f, 100.0f);
    }

    std::vector<GrassDrawRecorder::Draw> draws() {
        GrassDrawRecorder pass;
        scene->renderOpaque(pass);
        return pass.draws;
    }

    /** What is drawn after an update, whatever number of draws it takes. */
    std::vector<GrassInstance> updateAndDraw(float dt = 0.0f) {
        scene->update(dt);
        std::vector<GrassInstance> instances;
        for (const auto &draw : draws()) {
            instances.insert(instances.end(), draw.instances.begin(), draw.instances.end());
        }
        return instances;
    }
};

/** How many of the clusters are on the square at \p x. */
size_t countOnSquare(const std::vector<GrassInstance> &instances, float x) {
    return std::ranges::count_if(instances, [x](const auto &instance) {
        return instance.position.x >= x && instance.position.x < x + kSquareSide;
    });
}

std::vector<glm::vec3> positionsOf(const std::vector<GrassInstance> &instances) {
    std::vector<glm::vec3> positions;
    for (const auto &instance : instances) {
        positions.push_back(instance.position);
    }
    return positions;
}

} // namespace

TEST(GrassSceneNode, grows_on_the_ground_of_its_materials_lit_as_the_ground_there) {
    Field field({{0.0f}, {kSquareSide, kDirtMaterial}}, 16);

    const auto instances = field.updateAndDraw();

    EXPECT_EQ(16u, instances.size());
    EXPECT_EQ(16u, countOnSquare(instances, 0.0f));
    for (const auto &instance : instances) {
        const auto place = instance.position - kGroundOffset;
        EXPECT_GE(place.y, 0.0f);
        EXPECT_LE(place.y, kSquareSide);
        EXPECT_FLOAT_EQ(0.0f, place.z);
        const auto uv = Field::lightmapUVAt(place);
        EXPECT_NEAR(uv.x, instance.lightmapUV.x, 1e-5f);
        EXPECT_NEAR(uv.y, instance.lightmapUV.y, 1e-5f);
    }
}

TEST(GrassSceneNode, is_drawn_with_the_look_the_area_gives_it) {
    Field field({{0.0f}}, 16);
    FogProperties fog;
    fog.enabled = true;
    field.scene->setFog(fog);
    field.scene->update(0.0f);

    const auto draws = field.draws();

    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(32.0f, draws[0].radius);
    EXPECT_EQ(2.0f, draws[0].quadSize);
    EXPECT_EQ(glm::vec3(0.1f, 0.2f, 0.3f), draws[0].selfIllumColor);
    EXPECT_TRUE(draws[0].affectedByFog);
    EXPECT_EQ(field.texture.get(), draws[0].texture);
    EXPECT_EQ(field.lightmap.get(), draws[0].lightmap);
}

TEST(GrassSceneNode, on_ground_without_lightmap_coordinates_is_drawn_without_a_lightmap) {
    Field field({{0.0f}}, 16, glm::vec4(0.25f), false);
    field.scene->update(0.0f);

    const auto draws = field.draws();

    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(16u, draws[0].instances.size());
    EXPECT_EQ(nullptr, draws[0].lightmap);
}

TEST(GrassSceneNode, shows_the_quarters_of_its_texture_as_often_as_the_area_says) {
    Field field({{0.0f}}, 1000, glm::vec4(0.0f, 0.3f, 0.0f, 0.1f));

    std::array<int, 4> counts {};
    for (const auto &instance : field.updateAndDraw()) {
        ++counts.at(instance.variant);
    }

    EXPECT_EQ(0, counts[0]);
    EXPECT_EQ(0, counts[2]);
    // Three in four. Chance strays by about 14, so 75 is well past it.
    EXPECT_NEAR(750, counts[1], 75);
    EXPECT_EQ(1000, counts[1] + counts[3]);
}

TEST(GrassSceneNode, grows_within_reach_of_the_camera_and_stays_put_until_out_of_it) {
    Field field({{0.0f}, {48.0f}}, 16);

    const auto first = field.updateAndDraw();
    EXPECT_EQ(16u, first.size());
    EXPECT_EQ(16u, countOnSquare(first, 0.0f));

    field.lookFrom(28.0f);
    const auto both = field.updateAndDraw();
    ASSERT_EQ(32u, both.size());
    EXPECT_EQ(16u, countOnSquare(both, 0.0f));
    EXPECT_EQ(16u, countOnSquare(both, 48.0f));
    EXPECT_EQ(positionsOf(first), positionsOf({both.begin(), both.begin() + 16}));

    field.lookFrom(48.0f);
    const auto last = field.updateAndDraw();
    EXPECT_EQ(positionsOf({both.begin() + 16, both.end()}), positionsOf(last));
}

TEST(GrassSceneNode, grows_on_the_nearest_ground_first_where_there_is_more_than_a_room_may_have) {
    // The far square comes first in the room's model.
    Field field({{16.0f}, {8.0f}, {0.0f}}, 900);

    const auto instances = field.updateAndDraw();
    EXPECT_EQ(2048u, instances.size());
    EXPECT_EQ(900u, countOnSquare(instances, 0.0f));
    EXPECT_EQ(900u, countOnSquare(instances, 8.0f));
    EXPECT_EQ(248u, countOnSquare(instances, 16.0f));

    // Grass that goes out of reach leaves its share to the faces that have
    // none. The face cut off at 248 stays as it is.
    field.lookFrom(38.0f);
    const auto later = field.updateAndDraw();
    EXPECT_EQ(0u, countOnSquare(later, 0.0f));
    EXPECT_EQ(900u, countOnSquare(later, 8.0f));
    EXPECT_EQ(698u, countOnSquare(later, 16.0f));
}

TEST(GrassSceneNode, is_drawn_where_the_camera_looks_and_no_more_at_once_than_a_draw_holds) {
    Field field({{0.0f}, {16.0f}}, 600);
    field.scene->update(0.0f);

    std::vector<size_t> sizes;
    for (const auto &draw : field.draws()) {
        sizes.push_back(draw.instances.size());
    }
    EXPECT_EQ((std::vector<size_t> {256, 256, 256, 256, 176}), sizes);

    // The view ends between the squares.
    field.seeWithin(12.0f);
    const auto seen = field.updateAndDraw();
    EXPECT_EQ(600u, seen.size());
    EXPECT_EQ(600u, countOnSquare(seen, 0.0f));
}

TEST(GrassSceneNode, does_not_grow_where_the_area_gives_it_a_negative_density) {
    Field field({{0.0f}}, -16);

    EXPECT_TRUE(field.updateAndDraw().empty());
}

TEST(GrassSceneNode, has_a_limit_and_draws_of_its_own_in_each_room) {
    Field field({{0.0f}, {8.0f}, {16.0f}}, 900);
    const float nextRoomY = kGroundOffset.y + 10.0f;
    field.addRoom({kGroundOffset.x, nextRoomY, kGroundOffset.z});
    const auto countInNextRoom = [nextRoomY](const auto &instances) {
        return static_cast<size_t>(std::ranges::count_if(instances, [nextRoomY](const auto &instance) { return instance.position.y >= nextRoomY; }));
    };

    const auto both = field.updateAndDraw();
    EXPECT_EQ(4096u, both.size());
    EXPECT_EQ(2048u, countInNextRoom(both));

    // Only the first square of each room is in view, whose clusters don't
    // come to a whole number of draws.
    field.seeWithin(8.0f);
    EXPECT_EQ(1800u, field.updateAndDraw().size());
    for (const auto &draw : field.draws()) {
        const auto numNext = countInNextRoom(draw.instances);
        EXPECT_TRUE(numNext == 0 || numNext == draw.instances.size());
    }
}

TEST(GrassSceneNode, is_drawn_as_the_view_changes_while_the_game_is_paused) {
    Field field({{0.0f}, {16.0f}}, 16);
    EXPECT_EQ(32u, field.updateAndDraw().size());

    field.seeWithin(12.0f);
    field.scene->update(0.0f, std::nullopt);

    const auto draws = field.draws();
    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(16u, draws[0].instances.size());
}

TEST(GrassSceneNode, leans_toward_the_wind_of_its_square_metre) {
    Field field({{0.0f}}, 100);
    for (const auto &instance : field.updateAndDraw(0.5f)) {
        EXPECT_EQ(glm::vec2(0.0f), instance.sway);
    }

    WindProperties wind;
    wind.velocity = glm::vec3(3.0f, 1.0f, 0.0f);
    field.scene->setWind(wind);
    const auto instances = field.updateAndDraw(0.5f);

    // In half a second, grass of size 2 comes all but 1/e of the way.
    const float covered = 1.0f - glm::exp(-1.0f);
    ASSERT_EQ(100u, instances.size());
    for (const auto &instance : instances) {
        const auto lean = covered * glm::vec2(field.scene->windAt(instance.position));
        EXPECT_GT(lean.x, 0.0f);
        EXPECT_NEAR(lean.x, instance.sway.x, 1e-5f);
        EXPECT_NEAR(lean.y, instance.sway.y, 1e-5f);
    }
}

TEST(GrassSceneNode, is_drawn_only_while_the_option_and_its_room_show_it) {
    Field field({{0.0f}}, 16);
    field.graphicsOpt.grass = false;
    EXPECT_TRUE(field.updateAndDraw().empty());

    field.graphicsOpt.grass = true;
    const auto shown = field.updateAndDraw();
    EXPECT_EQ(16u, shown.size());

    field.graphicsOpt.grass = false;
    EXPECT_TRUE(field.updateAndDraw().empty());

    field.graphicsOpt.grass = true;
    field.grass->setEnabled(false);
    EXPECT_TRUE(field.updateAndDraw().empty());

    field.grass->setEnabled(true);
    EXPECT_EQ(positionsOf(shown), positionsOf(field.updateAndDraw()));
}
