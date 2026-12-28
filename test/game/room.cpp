/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include "reone/game/room.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"

#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::scene;

namespace {

// A room model named "room" whose root holds its walls and, when animated, an
// animation root holding a screen.
struct RoomModelFixture : TestScene {
    std::shared_ptr<ModelSceneNode> model;

    explicit RoomModelFixture(bool animated, bool withEmptyRoot = false) {
        const glm::quat identity {1.0f, 0.0f, 0.0f, 0.0f};
        auto root = std::make_shared<ModelNode>(0, "room", glm::vec3(0.0f), identity, false);
        // Some rooms give several meshes one name.
        addSquareNode(*root, 1, "walls");
        addSquareNode(*root, 4, "walls");
        if (animated) {
            auto animationRoot = std::make_shared<ModelNode>(2, "rooma", glm::vec3(0.0f), identity, true, root.get());
            addSquareNode(*animationRoot, 3, "screen");
            root->addChild(animationRoot);
        }
        if (withEmptyRoot) {
            graphics::makeNode(5, "rooma", true, root.get());
        }
        auto roomModel = std::make_shared<Model>("room", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        model = scene->newModel(roomModel, ModelUsage::Room);
    }
};

} // namespace

TEST(Room, hiding_a_room_keeps_its_animation_root_shown) {
    RoomModelFixture fixture(/*animated=*/true);
    Room room {"room", glm::vec3(0.0f), fixture.model, nullptr};

    room.setVisible(false);

    EXPECT_FALSE(room.isVisible());
    EXPECT_TRUE(fixture.model->isEnabled());
    EXPECT_TRUE(NamedNode(*fixture.model, "screen").isShown());
    EXPECT_FALSE(NamedNode(*fixture.model, "walls").isShown());

    room.setVisible(true);

    EXPECT_TRUE(NamedNode(*fixture.model, "walls").isShown());
}

TEST(Room, every_mesh_outside_the_animation_root_is_static) {
    for (const bool withEmptyRoot : {false, true}) {
        RoomModelFixture fixture(/*animated=*/true, withEmptyRoot);
        Room room {"room", glm::vec3(0.0f), fixture.model, nullptr};

        ASSERT_EQ(3u, fixture.model->meshes().size());
        for (const auto *mesh : fixture.model->meshes()) {
            EXPECT_EQ(mesh->modelNode().name() == "walls", mesh->isStatic()) << mesh->modelNode().name() << (withEmptyRoot ? ", with a second animation root" : "");
        }
    }
}

TEST(Room, hiding_a_room_without_an_animation_root_hides_its_whole_model) {
    RoomModelFixture fixture(/*animated=*/false);
    Room room {"room", glm::vec3(0.0f), fixture.model, nullptr};

    room.setVisible(false);

    EXPECT_FALSE(fixture.model->isEnabled());
}

TEST(RoomEnvironment, env_audio_names_the_eax_room_types_in_order) {
    EXPECT_EQ(environmentOfEnvAudio(0), audio::Environment::Generic);
    EXPECT_EQ(environmentOfEnvAudio(2), audio::Environment::Room);
    EXPECT_EQ(environmentOfEnvAudio(22), audio::Environment::Underwater);
}

TEST(RoomEnvironment, env_audio_23_repeats_generic) {
    EXPECT_EQ(environmentOfEnvAudio(23), audio::Environment::Generic);
}

TEST(RoomEnvironment, env_audio_past_23_or_below_0_names_none) {
    // 40 and 92 are among the values K1's areas use.
    EXPECT_EQ(environmentOfEnvAudio(24), std::nullopt);
    EXPECT_EQ(environmentOfEnvAudio(40), std::nullopt);
    EXPECT_EQ(environmentOfEnvAudio(92), std::nullopt);
    EXPECT_EQ(environmentOfEnvAudio(-1), std::nullopt);
}

TEST(RoomEnvironment, only_room_types_past_generic_reverberate) {
    EXPECT_FALSE(envAudioReverberates(0));
    EXPECT_TRUE(envAudioReverberates(1));
    EXPECT_TRUE(envAudioReverberates(22));
    EXPECT_FALSE(envAudioReverberates(23));
    EXPECT_FALSE(envAudioReverberates(40));
    EXPECT_FALSE(envAudioReverberates(-1));
}
