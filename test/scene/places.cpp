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

#include "reone/graphics/camera.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/system/framerate.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

namespace {

const glm::quat kUnturned(1.0f, 0.0f, 0.0f, 0.0f);
const glm::quat kQuarterTurn {glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f))};
constexpr float kTolerance = 1e-5f;

// The places in here are arbitrary, but no two are alike, so that one left out
// or taken twice shows.
const Stance kArm {.place = {0.0f, 0.5f, 1.0f}, .turn = glm::angleAxis(0.5f, glm::vec3(1.0f, 0.0f, 0.0f))};
const Stance kHand {.place = {0.25f, 0.0f, 0.75f}};
const Stance kFlame {.place = {0.0f, 0.125f, 0.0f}};
// Where the clip has the arm and the hand.
const Stance kReachingArm {.place = {1.0f, 0.5f, 1.5f}, .turn = kQuarterTurn};
const Stance kReachingHand {.place = {0.25f, 0.0f, 1.75f}, .turn = glm::angleAxis(-0.75f, glm::vec3(0.0f, 1.0f, 0.0f)), .size = 2.0f};

// A body with an arm and a hand. The hand has a mesh, a light and an emitter of
// the body's own, wears a sword, and has a camera and a ghost of the sword that
// only hang from it.
struct ArmedBody : TestScene {
    std::shared_ptr<ModelSceneNode> body;
    std::shared_ptr<ModelSceneNode> sword;
    std::shared_ptr<ModelSceneNode> ghost;
    std::shared_ptr<CameraSceneNode> camera;
    Hook hand;

    const glm::mat4 onHand {Stance {.place = {0.0f, 0.0f, 0.375f}, .turn = kQuarterTurn}.transform()};
    const glm::mat4 cameraOnHand {glm::translate(glm::vec3(-0.5f, 0.0f, 0.0f))};

    ArmedBody() {
        auto root = graphics::makeNode(0, "root", true, nullptr);
        auto arm = std::make_shared<ModelNode>(1, "arm", kArm.place, kArm.turn, true, root.get());
        root->addChild(arm);
        auto handNode = std::make_shared<ModelNode>(2, "rhand", kHand.place, kHand.turn, true, arm.get());
        arm->addChild(handNode);
        addSquareNode(*handNode, 3, "glove");
        auto lamp = graphics::makeNode(4, "lamp", true, handNode.get());
        lamp->setLight(std::make_shared<ModelNode::Light>());
        addEmitterNode(*handNode, 5, "flame", ModelNode::Emitter::UpdateMode::Fountain, 1.0f, kFlame.place);
        const std::vector<std::shared_ptr<Animation>> clips {makeStanceClip("reach", {{arm.get(), kReachingArm}, {handNode.get(), kReachingHand}})};
        body = scene->newModel(std::make_shared<Model>("body", MdlClassification::character, root, clips, "", 1.0f), ModelUsage::Creature);
        body->setLocalTransform(glm::translate(glm::vec3(10.0f, 20.0f, 30.0f)) * glm::mat4_cast(kQuarterTurn));

        auto swordRoot = graphics::makeNode(0, "root", true, nullptr);
        addSquareNode(*swordRoot, 1, "blade");
        const auto swordModel = std::make_shared<Model>("sword", 0, swordRoot, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        sword = scene->newModel(swordModel, ModelUsage::Equipment);
        sword->setLocalTransform(onHand);
        body->attach("rhand", sword);
        ghost = scene->newModel(swordModel, ModelUsage::Placeable);
        ghost->setLocalTransform(onHand);
        body->hang("rhand", ghost);
        camera = scene->newCamera();
        camera->setLocalTransform(cameraOnHand);
        body->hang("rhand", camera);
        hand = body->findHook("rhand");
    }

    void reach() {
        body->playAnimation("reach", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
        body->update(kReferenceFrameTime);
    }

    /** Expects the hand, its parts and what is in it where \p handOnBody puts them on the body. */
    void expectAllAt(const glm::mat4 &handOnBody) const {
        const glm::mat4 handAt = body->absoluteTransform() * handOnBody;
        expectAt(handAt, hand.transform(), "the hand");
        expectAt(handAt, body->meshes().front()->absoluteTransform(), "the glove");
        expectAt(handAt, body->lights().front()->absoluteTransform(), "the lamp");
        expectAt(handAt * kFlame.transform(), body->emitters().front()->absoluteTransform(), "the flame");
        for (const auto &held : {sword, ghost}) {
            expectAt(handAt * onHand, held->absoluteTransform(), "what is held");
            expectAt(handAt * onHand, held->meshes().front()->absoluteTransform(), "its blade");
            expectAt(glm::inverse(handAt * onHand), held->meshes().front()->absoluteTransformInverse(), "its blade, the other way");
        }
        expectAt(handAt * cameraOnHand, camera->absoluteTransform(), "the camera");
        EXPECT_LT(glm::distance(glm::vec3(handAt[3]), hand.origin()), kTolerance);
    }
};

const glm::mat4 kRestingHandOnBody {kArm.transform() * kHand.transform()};
const glm::mat4 kReachingHandOnBody {kReachingArm.transform() * kReachingHand.transform()};

} // namespace

TEST(Places, a_hand_and_all_that_is_in_it_are_where_a_clip_has_the_hand) {
    ArmedBody fixture;
    fixture.expectAllAt(kRestingHandOnBody);

    fixture.reach();

    fixture.expectAllAt(kReachingHandOnBody);
}

TEST(Places, a_hand_and_all_that_is_in_it_go_with_the_body_before_the_next_update) {
    ArmedBody fixture;
    const auto elsewhere = glm::translate(glm::vec3(-4.0f, 5.0f, 6.0f));

    fixture.body->setLocalTransform(elsewhere);
    fixture.expectAllAt(kRestingHandOnBody);

    fixture.reach();
    fixture.body->setLocalTransform(elsewhere * glm::mat4_cast(kQuarterTurn));
    fixture.expectAllAt(kReachingHandOnBody);
}

TEST(Places, a_hand_out_of_view_is_where_a_clip_has_it) {
    ArmedBody fixture;
    fixture.body->setCulled(true);

    fixture.reach();
    fixture.expectAllAt(kReachingHandOnBody);
    fixture.body->setLocalTransform(glm::translate(glm::vec3(-4.0f, 5.0f, 6.0f)));
    fixture.expectAllAt(kReachingHandOnBody);
}

TEST(Places, a_hand_no_clip_holds_any_more_stays_where_the_last_one_left_it) {
    ArmedBody fixture;
    fixture.reach();
    fixture.body->removeAnimation("reach");
    fixture.expectAllAt(kReachingHandOnBody);

    fixture.body->update(kReferenceFrameTime);
    fixture.expectAllAt(kReachingHandOnBody);
}

TEST(Places, what_is_in_a_hand_is_where_its_own_clip_has_it_whether_the_body_is_in_view_or_not) {
    const Stance drawn {.place = {0.0f, 0.25f, 0.5f}, .turn = kQuarterTurn};
    for (const bool culled : {false, true}) {
        ArmedBody fixture;
        fixture.body->setCulled(culled);

        holdNode(*fixture.sword, "blade", drawn);

        expectAt(fixture.hand.transform() * fixture.onHand * drawn.transform(), fixture.sword->meshes().front()->absoluteTransform(), culled ? "out of view" : "in view");
    }
}

TEST(Places, what_is_in_a_hand_goes_to_the_place_it_is_given_there_and_stays_in_the_world_once_taken_off) {
    ArmedBody fixture;
    fixture.reach();
    const auto raised = glm::translate(glm::vec3(0.0f, 0.0f, 1.0f));

    fixture.sword->setLocalTransform(raised);
    expectAt(fixture.hand.transform() * raised, fixture.sword->absoluteTransform(), "the raised sword");

    // Off the hand, its place there is its place in the world.
    fixture.body->detach(*fixture.sword);
    expectAt(raised, fixture.sword->absoluteTransform(), "the loose sword");
}

TEST(Places, a_new_model_takes_the_place_of_the_one_before_it_at_rest) {
    ArmedBody fixture;
    fixture.reach();
    const auto stood = fixture.body->absoluteTransform();

    fixture.body->setModel(makeHookedModel("other", {{"rhand", kHand.place}}));

    expectAt(stood * glm::translate(kHand.place), fixture.body->findHook("rhand").transform(), "the new hand");
}

TEST(Places, a_line_meets_a_mesh_where_a_clip_has_it) {
    ArmedBody fixture;
    fixture.reach();
    // Through the middle of the glove, along the way it faces.
    const glm::mat4 glove = fixture.body->meshes().front()->absoluteTransform();
    const glm::vec3 middle(glove[3]);
    const glm::vec3 back = -glm::normalize(glm::vec3(glove[0]));

    const auto hit = fixture.body->findSegmentHit(middle + 3.0f * back, middle - back);

    ASSERT_TRUE(hit);
    EXPECT_NEAR(0.75f, hit->share, kTolerance);
    EXPECT_LT(glm::distance(back, hit->normal), kTolerance);
    EXPECT_FALSE(fixture.body->findSegmentHit(glm::vec3(0.0f), glm::vec3(1.0f)));
}

TEST(Places, what_hangs_from_a_looking_head_turns_with_it_in_view_or_not) {
    const glm::vec3 neck(0.0f, 0.0f, 1.5f);
    const glm::vec3 hat(0.0f, 0.5f, 0.25f);
    for (const bool culled : {false, true}) {
        TestScene test;
        auto root = graphics::makeNode(0, "root", true, nullptr);
        root->addChild(std::make_shared<ModelNode>(1, "neck", neck, kUnturned, true, root.get()));
        auto body = test.scene->newModel(std::make_shared<Model>("body", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Creature);
        auto mask = test.scene->newModel(makeHookedModel("mask", {{"hat", hat}}), ModelUsage::Equipment);
        body->attach("neck", mask);
        body->setCulled(culled);

        ASSERT_TRUE(body->beginLookAt("neck", 80.0f, 30.0f, false));
        // Level with the neck and to its right.
        body->setLookAtPoint(neck + glm::vec3(10.0f, 10.0f, 0.0f));
        for (int frame = 0; frame < 120; ++frame) {
            body->update(kReferenceFrameTime);
        }

        // An eighth of a turn to the right, but for the little that is left of it.
        const auto turned = glm::angleAxis(-glm::quarter_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f));
        EXPECT_LT(glm::distance(neck + turned * hat, mask->findHook("hat").origin()), 1e-3f) << (culled ? "out of view" : "in view");
    }
}

// The bone is another node of the new model, and what that model's file refers
// to is placed as soon as the model is made.
TEST(Places, a_new_model_has_only_its_own_looking_bone_turned) {
    TestScene test;
    const auto bag = makeHookedModel("bag", {});
    EXPECT_CALL(test.resourceModule.models(), get("bag")).WillRepeatedly(testing::Return(bag));
    auto body = test.scene->newModel(makeHookedModel("body", {{"neck", glm::vec3(0.0f, 0.0f, 1.5f)}}), ModelUsage::Creature);
    ASSERT_TRUE(body->beginLookAt("neck", 80.0f, 30.0f, false));
    body->setLookAtPoint(glm::vec3(10.0f, 10.0f, 1.5f));
    for (int frame = 0; frame < 120; ++frame) {
        body->update(kReferenceFrameTime);
    }
    const glm::vec3 packPlace(0.0f, -0.5f, 1.0f);
    const auto other = makeHookedModel("other", {{"pack", packPlace}, {"neck", glm::vec3(0.0f, 0.0f, 1.75f)}});
    auto reference = std::make_shared<ModelNode::Reference>();
    reference->modelName = "bag";
    other->getNodeByName("pack")->setReference(std::move(reference));

    body->setModel(other);

    expectAt(glm::translate(packPlace), hungModels(*body).at(0)->absoluteTransform(), "the bag");
    EXPECT_GT(body->findHook("neck").transform()[1].x, 0.5f) << "the head is still turned";
}

TEST(Places, a_worn_head_looks_from_where_a_clip_has_the_neck) {
    TestScene test;
    auto root = graphics::makeNode(0, "root", true, nullptr);
    auto neck = std::make_shared<ModelNode>(1, "neck", glm::vec3(0.0f, 0.0f, 1.5f), kUnturned, true, root.get());
    root->addChild(neck);
    const Stance bowed {.place = {0.5f, 1.0f, 1.0f}, .turn = kQuarterTurn};
    auto body = test.scene->newModel(std::make_shared<Model>("body", 0, root, std::vector<std::shared_ptr<Animation>> {makeStanceClip("bow", {{neck.get(), bowed}})}, "", 1.0f), ModelUsage::Creature);
    auto headRoot = graphics::makeNode(0, "root", true, nullptr);
    graphics::makeNode(1, "skull", true, headRoot.get());
    auto head = test.scene->newModel(std::make_shared<Model>("head", 0, headRoot, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Creature);
    body->setLocalTransform(glm::translate(glm::vec3(10.0f, 20.0f, 30.0f)));
    body->attach("neck", head);
    body->playAnimation("bow", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));

    // Level with the head as it is bowed, ahead and to its right.
    const glm::vec3 point(body->absoluteTransform() * bowed.transform() * glm::vec4(5.0f, 10.0f, 0.0f, 1.0f));
    ASSERT_TRUE(head->beginLookAt("skull", 80.0f, 30.0f, false));
    head->setLookAtPoint(point);
    for (int frame = 0; frame < 120; ++frame) {
        body->update(kReferenceFrameTime);
    }

    const glm::mat4 skull = head->findHook("skull").transform();
    EXPECT_LT(glm::distance(glm::normalize(point - glm::vec3(skull[3])), glm::vec3(skull[1])), 1e-3f);
}

// The offset is along the axes of the world, however the camera's hook turns.
TEST(Places, a_gui_camera_looks_from_its_hook_and_an_offset_as_a_clip_moves_the_hook) {
    TestScene test;
    auto root = graphics::makeNode(0, "root", true, nullptr);
    auto hook = graphics::makeNode(1, "camerahook", true, root.get());
    const Stance moved {.place = {3.0f, 4.0f, 5.0f}, .turn = kQuarterTurn};
    auto model = std::make_shared<Model>("view", 0, root, std::vector<std::shared_ptr<Animation>> {makeStanceClip("turn", {{hook.get(), moved}})}, "", 1.0f);
    std::shared_ptr<ModelSceneNode> shown;
    const glm::vec3 onHook(1.0f, 0.0f, 0.0f);
    const glm::vec3 offset(0.0f, 0.0f, 0.5f);
    gui::SceneInitializer(*test.scene)
        .modelSupplier([&model, &shown](ISceneGraph &graph) {
            shown = graph.newModel(model, ModelUsage::GUI);
            return shown;
        })
        .cameraFromModelNode("camerahook")
        .cameraTransform(glm::translate(onHook))
        .cameraWorldOffset(offset)
        .invoke();

    shown->playAnimation("turn", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    test.scene->update(kReferenceFrameTime);

    const auto &camera = *test.scene->camera()->get().camera();
    EXPECT_LT(glm::distance(moved.place + moved.turn * onHook + offset, camera.position()), kTolerance);
    // It looks along the -z of its hook, with its y up.
    EXPECT_LT(glm::distance(glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(camera.viewInv()[1])), kTolerance);
}
