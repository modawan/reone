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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/options.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/collision.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/walkmesh.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;
using testing::NiceMock;

namespace {
class WalkmeshUser : public IUser {
};

std::shared_ptr<Walkmesh> makeWall() {
    auto walkmesh = std::make_shared<Walkmesh>();
    walkmesh->vertices = {
        {12.0f, -1.0f, -1.0f},
        {12.0f, 1.0f, -1.0f},
        {12.0f, 1.0f, 1.0f},
        {12.0f, -1.0f, -1.0f},
        {12.0f, 1.0f, 1.0f},
        {12.0f, -1.0f, 1.0f},
    };
    walkmesh->faces = {{0, 2, 1}, {3, 5, 4}};
    walkmesh->normals = {{-1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}};
    walkmesh->materials = {0, 0};
    return walkmesh;
}

class SceneWalk : public testing::Test {
protected:
    GraphicsOptions options;
    NiceMock<MockRenderPipelineFactory> pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    WalkmeshUser user;
    std::unique_ptr<SceneGraph> graph;
    std::shared_ptr<WalkmeshSceneNode> node;

    void SetUp() override {
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        graph = std::make_unique<SceneGraph>("test", pipelineFactory, options,
                                             graphicsModule.services(), audioModule.services(), resourceModule.services());
        node = std::make_shared<WalkmeshSceneNode>(makeWall(), *graph,
                                                   graphicsModule.services(), audioModule.services(), resourceModule.services());
        ASSERT_FALSE(node->aabb().isDegenerate());
        node->setUser(user);
        graph->addRoot(node);
        graph->setWalkcheckSurfaces({0});
        graph->setLineOfSightSurfaces({0});
    }
};
} // namespace

TEST_F(SceneWalk, should_test_a_distant_object_walkmesh_whose_geometry_reaches_the_walk) {
    Collision collision;
    ASSERT_TRUE(graph->testWalk({10.0f, 0.0f, 0.0f}, {14.0f, 0.0f, 0.0f}, nullptr, collision));
    EXPECT_NEAR(12.0f, collision.intersection.x, 1e-5f);
}

TEST_F(SceneWalk, a_line_of_sight_can_pass_beside_a_wall_or_stop_just_short_of_it) {
    Collision collision;
    const glm::vec3 origin {10.0f, 0.0f, 0.0f};
    // At x = 12 the diagonal has reached y = 1.5, beyond the end of the wall.
    EXPECT_FALSE(graph->testLineOfSight(origin, {14.0f, 3.0f, 0.0f}, collision));
    EXPECT_FALSE(graph->testLineOfSight(origin, {11.99f, 0.0f, 0.0f}, collision));
    ASSERT_TRUE(graph->testLineOfSight(origin, {12.01f, 0.0f, 0.0f}, collision));
    EXPECT_NEAR(12.0f, collision.intersection.x, 1e-5f);
}

TEST_F(SceneWalk, a_walk_and_a_line_of_sight_can_hit_either_edge_of_a_wall) {
    for (float y : {-1.0f, 1.0f}) {
        const glm::vec3 origin {10.0f, y, 0.0f};
        const glm::vec3 dest {14.0f, y, 0.0f};
        Collision collision;
        EXPECT_TRUE(graph->testWalk(origin, dest, nullptr, collision)) << "y = " << y;
        EXPECT_TRUE(graph->testLineOfSight(origin, dest, collision)) << "y = " << y;
    }
}

TEST_F(SceneWalk, a_line_of_sight_hits_a_turned_door) {
    // A quarter turn puts the door at y = 12 in world space.
    node->setLocalTransform(glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)));

    Collision collision;
    ASSERT_TRUE(graph->testLineOfSight({0.0f, 10.0f, 0.0f}, {0.0f, 14.0f, 0.0f}, collision));
    EXPECT_EQ(&user, collision.user);
    EXPECT_NEAR(12.0f, collision.intersection.y, 1e-5f);
    EXPECT_NEAR(-1.0f, collision.normal.y, 1e-5f);
}
