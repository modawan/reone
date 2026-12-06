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

#include <gtest/gtest.h>

#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"

using namespace reone;
using namespace reone::graphics;

namespace {

std::shared_ptr<ModelNode> makeNode(uint16_t number, const std::string &name, ModelNode &parent) {
    auto node = std::make_shared<ModelNode>(number, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, &parent);
    parent.addChild(node);
    return node;
}

std::shared_ptr<ModelNode::TriangleMesh> makeTriangleMesh(float x) {
    auto layout = Mesh::VertexLayoutBuilder().stride(sizeof(float) * 3).offPosition(0).build();
    std::vector<Mesh::Vertex> vertices(3);
    vertices[0].position = glm::vec3(x, 0.0f, 0.0f);
    vertices[1].position = glm::vec3(x + 1.0f, 0.0f, 0.0f);
    vertices[2].position = glm::vec3(x, 1.0f, 0.0f);
    std::vector<Mesh::Face> faces {Mesh::Face({0, 1, 2})};
    auto triangleMesh = std::make_shared<ModelNode::TriangleMesh>();
    triangleMesh->mesh = std::make_shared<Mesh>(std::move(vertices), std::move(layout), std::move(faces));
    return triangleMesh;
}

} // namespace

TEST(Model, should_find_aabb_node_when_another_node_repeats_its_number) {
    // given
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto walkmesh = makeNode(33, "walk", *root);
    auto aabbTriangleMesh = makeTriangleMesh(0.0f);
    aabbTriangleMesh->aabbTree = std::make_shared<ModelNode::AABBTree>();
    walkmesh->setMesh(aabbTriangleMesh);
    auto lights = makeNode(33, "lights", *root);

    // when
    auto model = Model("room", 0, root, {}, "", 1.0f);

    // then
    EXPECT_EQ(walkmesh, model.getAABBNode());
}

TEST(Model, should_include_meshes_of_nodes_that_repeat_a_number_in_bounding_box) {
    // given
    auto root = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    auto first = makeNode(7, "first", *root);
    first->setMesh(makeTriangleMesh(0.0f));
    auto second = makeNode(7, "second", *root);
    second->setMesh(makeTriangleMesh(10.0f));

    // when
    auto model = Model("room", 0, root, {}, "", 1.0f);

    // then
    EXPECT_NEAR(0.0f, model.aabb().min().x, 1e-5);
    EXPECT_NEAR(11.0f, model.aabb().max().x, 1e-5);
    EXPECT_NEAR(0.0f, model.meshBox().min().x, 1e-5);
    EXPECT_NEAR(11.0f, model.meshBox().max().x, 1e-5);
}
