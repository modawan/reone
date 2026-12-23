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
        GrassLook look;
        std::vector<GrassInstance> instances;
    };
    std::vector<Draw> draws;

    void drawGrass(const GrassLook &look, const std::vector<GrassInstance> &instances) override {
        draws.push_back({.look = look, .instances = instances});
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

    /** Each square is two faces, which have half of \p clustersPerSquare each. */
    Field(const std::vector<Square> &squares, float clustersPerSquare, glm::vec4 probabilities = glm::vec4(0.25f), bool withLightmapUV = true) {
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

        properties.density = clustersPerSquare / kSquareArea;
        properties.quadSize = 2.0f;
        properties.selfIllumColor = glm::vec3(0.1f, 0.2f, 0.3f);
        properties.probabilities = probabilities;
        properties.tops = glm::vec4(0.6f, 0.7f, 0.8f, 0.9f);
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

    /** What is drawn after an update, in all rooms. */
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
        EXPECT_NEAR(0.0f, place.z, 1e-5f);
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
    EXPECT_EQ(30.0f, draws[0].look.radius);
    EXPECT_EQ(15.0f, draws[0].look.fullRadius);
    EXPECT_EQ(2.0f, draws[0].look.quadSize);
    EXPECT_EQ(glm::vec4(0.6f, 0.7f, 0.8f, 0.9f), draws[0].look.tops);
    EXPECT_EQ(glm::vec3(0.1f, 0.2f, 0.3f), draws[0].look.selfIllumColor);
    EXPECT_FALSE(draws[0].look.affectedByShadows);
    EXPECT_TRUE(draws[0].look.affectedByFog);
    EXPECT_EQ(field.texture.get(), &draws[0].look.texture);
    EXPECT_EQ(field.lightmap.get(), draws[0].look.lightmap);
}

TEST(GrassSceneNode, is_shaded_while_a_light_casts_shadows_and_the_option_has_them) {
    Field field({{0.0f}}, 16);
    field.addShadowLight(glm::vec3(0.0f));
    field.scene->update(0.0f);

    ASSERT_EQ(1u, field.draws().size());
    EXPECT_TRUE(field.draws()[0].look.affectedByShadows);

    field.graphicsOpt.shadows = false;
    EXPECT_FALSE(field.draws()[0].look.affectedByShadows);
}

TEST(GrassSceneNode, on_ground_without_lightmap_coordinates_is_drawn_without_a_lightmap) {
    Field field({{0.0f}}, 16, glm::vec4(0.25f), false);
    field.scene->update(0.0f);

    const auto draws = field.draws();

    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(16u, draws[0].instances.size());
    EXPECT_EQ(nullptr, draws[0].look.lightmap);
}

TEST(GrassSceneNode, whose_lightmap_is_missing_is_drawn_without_one) {
    Field field({{0.0f}}, 16);
    EXPECT_CALL(field.resourceModule.textures(), get("room_lm0", TextureUsage::Lightmap)).WillRepeatedly(Return(nullptr));
    field.scene->update(0.0f);

    const auto draws = field.draws();

    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(16u, draws[0].instances.size());
    EXPECT_EQ(nullptr, draws[0].look.lightmap);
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

// The numbers come from the generator worked by hand: seeded by the sum of the
// first corner's x, the second's y and the third's z, it gives a cluster three
// weights, its turn, its quarter and its height, in ten thousandths.
TEST(GrassSceneNode, is_scattered_over_a_face_by_the_faces_own_numbers) {
    Field field({{0.0f}}, 8);

    const auto instances = field.updateAndDraw();

    struct Expected {
        size_t index;
        glm::vec3 place;
        float turn;
        int variant;
        float height;
    };
    // The first two on each of the square's faces.
    ASSERT_EQ(8u, instances.size());
    for (const auto &expected : {Expected {0, {7.7411f, 6.2527f, 0.0f}, 3.7379f, 0, 0.8355f},
                                 Expected {1, {5.5821f, 2.4086f, 0.0f}, 4.8110f, 1, 0.9090f},
                                 Expected {4, {4.2572f, 7.8245f, 0.0f}, 1.1605f, 3, 1.1813f},
                                 Expected {5, {3.6624f, 7.0460f, 0.0f}, 2.5183f, 0, 0.8124f}}) {
        const auto &instance = instances[expected.index];
        const auto place = instance.position - kGroundOffset;
        EXPECT_LT(glm::distance(expected.place, place), 1e-3f) << "cluster " << expected.index;
        EXPECT_NEAR(expected.turn, instance.turn, 1e-3f) << "cluster " << expected.index;
        EXPECT_EQ(expected.variant, instance.variant) << "cluster " << expected.index;
        EXPECT_NEAR(expected.height, instance.height, 1e-3f) << "cluster " << expected.index;
    }
}

// As above, for a room turned on its side at negative coordinates, whose corners
// add up to less than nothing and each have a height of their own.
TEST(GrassSceneNode, is_scattered_by_where_a_face_is_in_the_world) {
    Field field({{0.0f}}, 8);
    const auto offset = glm::vec3(-300.0f, -100.0f, 5.0f);
    field.grass->setLocalTransform(glm::translate(offset) * glm::rotate(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
    field.camera->setLocalTransform(glm::translate(offset));

    const auto instances = field.updateAndDraw();

    ASSERT_EQ(8u, instances.size());
    EXPECT_LT(glm::distance(glm::vec3(-292.9478f, -100.0f, 6.1383f), instances[0].position), 1e-3f);
    EXPECT_NEAR(5.5380f, instances[0].turn, 1e-3f);
    EXPECT_EQ(1, instances[0].variant);
    EXPECT_NEAR(0.8899f, instances[0].height, 1e-3f);
}

TEST(GrassSceneNode, rounds_what_a_face_grows_with_halves_to_the_even_number) {
    // Two and a half, three and a half and less than a half on each face.
    EXPECT_EQ(4u, Field({{0.0f}}, 5.0f).updateAndDraw().size());
    EXPECT_EQ(8u, Field({{0.0f}}, 7.0f).updateAndDraw().size());
    EXPECT_EQ(0u, Field({{0.0f}}, 0.8f).updateAndDraw().size());
}

TEST(GrassSceneNode, shows_the_lower_left_quarter_where_the_area_gives_no_odds) {
    for (const auto &instance : Field({{0.0f}}, 16, glm::vec4(0.0f)).updateAndDraw()) {
        EXPECT_EQ(0, instance.variant);
    }
}

TEST(GrassSceneNode, is_drawn_on_a_face_whose_middle_is_out_of_view) {
    Field field({{0.0f}}, 16);
    // The middles of the faces are 4 metres along.
    field.seeWithin(2.0f);

    EXPECT_EQ(16u, field.updateAndDraw().size());
}

TEST(GrassSceneNode, grows_within_reach_of_the_camera_and_comes_back_as_it_was) {
    Field field({{0.0f}, {48.0f}}, 16);

    const auto first = field.updateAndDraw();
    EXPECT_EQ(16u, first.size());
    EXPECT_EQ(16u, countOnSquare(first, 0.0f));

    field.lookFrom(28.0f);
    const auto both = field.updateAndDraw();
    ASSERT_EQ(32u, both.size());
    EXPECT_EQ(positionsOf(first), positionsOf({both.begin(), both.begin() + 16}));

    field.lookFrom(48.0f);
    EXPECT_EQ(positionsOf({both.begin() + 16, both.end()}), positionsOf(field.updateAndDraw()));

    field.lookFrom(0.0f);
    EXPECT_EQ(positionsOf(first), positionsOf(field.updateAndDraw()));
}

TEST(GrassSceneNode, is_drawn_only_as_far_as_it_reaches_on_a_face_that_goes_on) {
    Field field({{0.0f}}, 1000);
    field.lookFrom(-26.0f);

    const auto instances = field.updateAndDraw();

    EXPECT_GT(instances.size(), 0u);
    EXPECT_LT(instances.size(), 1000u);
    for (const auto &instance : instances) {
        EXPECT_LT(glm::distance(field.camera->origin(), instance.position), 30.0f);
    }
}

TEST(GrassSceneNode, grows_as_thick_as_the_area_says_however_much_that_is) {
    Field field({{0.0f}, {8.0f}, {16.0f}}, 4000);

    EXPECT_EQ(12000u, field.updateAndDraw().size());
}

TEST(GrassSceneNode, takes_nothing_from_the_games_random_numbers) {
    setRandomSeed(2);
    const float expected = randomFloat(0.0f, 1.0f);
    Field field({{0.0f}}, 16);
    setRandomSeed(2);

    field.updateAndDraw();

    EXPECT_EQ(expected, randomFloat(0.0f, 1.0f));
}

TEST(GrassSceneNode, is_drawn_all_at_once_where_the_camera_looks) {
    Field field({{0.0f}, {16.0f}}, 600);
    field.scene->update(0.0f);

    const auto draws = field.draws();
    ASSERT_EQ(1u, draws.size());
    EXPECT_EQ(1200u, draws[0].instances.size());

    // The view ends between the squares.
    field.seeWithin(9.0f);
    const auto seen = field.updateAndDraw();
    EXPECT_EQ(600u, seen.size());
    EXPECT_EQ(600u, countOnSquare(seen, 0.0f));
}

TEST(GrassSceneNode, does_not_grow_where_the_area_gives_it_a_negative_density) {
    Field field({{0.0f}}, -16);

    EXPECT_TRUE(field.updateAndDraw().empty());
}

TEST(GrassSceneNode, is_drawn_by_itself_in_each_room) {
    Field field({{0.0f}}, 16);
    const float nextRoomY = kGroundOffset.y + 10.0f;
    field.addRoom({kGroundOffset.x, nextRoomY, kGroundOffset.z});
    field.scene->update(0.0f);

    const auto draws = field.draws();

    ASSERT_EQ(2u, draws.size());
    const auto isInNextRoom = [nextRoomY](const auto &instance) { return instance.position.y >= nextRoomY; };
    EXPECT_EQ(16u, draws[0].instances.size());
    EXPECT_TRUE(std::ranges::none_of(draws[0].instances, isInNextRoom));
    EXPECT_EQ(16u, draws[1].instances.size());
    EXPECT_TRUE(std::ranges::all_of(draws[1].instances, isInNextRoom));
}

TEST(GrassSceneNode, is_drawn_as_the_view_changes_while_the_game_is_paused) {
    Field field({{0.0f}, {16.0f}}, 16);
    EXPECT_EQ(32u, field.updateAndDraw().size());

    field.seeWithin(9.0f);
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
