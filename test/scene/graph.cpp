/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "reone/graphics/material.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/particle.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/system/threadutil.h"

#include "../fixtures/audio.h"
#include "../fixtures/graphics.h"
#include "../fixtures/resource.h"
#include "../fixtures/scene.h"

using namespace reone;
using namespace reone::audio;
using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

using testing::_;
using testing::ByMove;
using testing::Invoke;
using testing::NiceMock;
using testing::Return;
using testing::ReturnRef;

namespace {

struct GraphFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<Walkmesh> walkmesh {std::make_shared<Walkmesh>()};

    GraphFixture() {
        // The graph's update checks it runs on the main thread.
        markMainThread();
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
    }

    // A model of a root with a mesh, a light and an emitter under it.
    std::shared_ptr<ModelSceneNode> newModel(const std::string &name, ModelUsage usage = ModelUsage::Placeable) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto mesh = std::make_shared<ModelNode>(1, "mesh_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        mesh->setMesh(std::make_shared<ModelNode::TriangleMesh>());
        root->addChild(mesh);
        auto light = std::make_shared<ModelNode>(2, "light_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        light->setLight(std::make_shared<ModelNode::Light>());
        root->addChild(light);
        auto emitter = std::make_shared<ModelNode>(3, "emitter_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        emitter->setEmitter(std::make_shared<ModelNode::Emitter>());
        root->addChild(emitter);
        models.push_back(root);
        return scene->newModel(std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), usage);
    }
    std::vector<std::shared_ptr<ModelNode>> models;

    // The revision after an update, which is when the graph looks again.
    uint32_t revisionAfterUpdate() {
        scene->update(0.0f);
        return scene->walkmeshRevision();
    }
};

// Records what each draw drew, and as what.
class DrawRecorder : public IRenderPass {
public:
    std::vector<std::pair<const Mesh *, MaterialType>> draws;

    void draw(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &) override {
        draws.emplace_back(&mesh, material.type);
    }

    void drawSkinned(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {
        draws.emplace_back(&mesh, material.type);
    }
    void drawDangly(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec4> &) override {
        draws.emplace_back(&mesh, material.type);
    }
    void drawSaber(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawBillboard(Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override {}
    void drawParticles(Texture &, FaceCullMode, bool, const glm::ivec2 &, const std::vector<ParticleInstance> &) override {}
    void drawProjectedBeam(Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(float, float, const glm::vec3 &, bool, Texture &, std::optional<std::reference_wrapper<Texture>> &, const std::vector<GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4, ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(Texture *, const std::vector<ImageQuad> &, glm::vec4, ImageAlphaMode, int) override {}
};

// A scene of models with one mesh each, rendered once through a pipeline
// that keeps the passes the scene gives it.
struct PassFixture : GraphFixture {
    std::map<std::string, std::shared_ptr<Texture>> textures;
    std::map<RenderPassName, std::function<void(IRenderPass &)>> passes;
    Texture target {"target", TextureType::TwoDim, Texture::Properties {}};

    PassFixture() {
        auto texture = [this](const std::string &name, PixelFormat format, Texture::Blending blending) {
            auto made = std::make_shared<Texture>(name, TextureType::TwoDim, Texture::Properties {});
            made->setPixelFormat(format);
            Texture::Features features;
            features.blending = blending;
            made->setFeatures(features);
            textures[name] = made;
        };
        texture("blended", PixelFormat::RGBA8, Texture::Blending::None);
        texture("additive", PixelFormat::RGBA8, Texture::Blending::Additive);
        texture("opaque", PixelFormat::RGB8, Texture::Blending::None);
        ON_CALL(resourceModule.textures(), get(_, _)).WillByDefault([this](const std::string &name, TextureUsage) {
            auto it = textures.find(name);
            return it != textures.end() ? it->second : nullptr;
        });
    }

    // A model of one mesh with the named map, drawn wherever the camera is;
    // the mesh's alpha as its file gives it.
    const Mesh &addModel(const std::string &name, ModelUsage usage, const std::string &map, int classification = 0, float alpha = 1.0f) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto triangles = std::make_shared<ModelNode::TriangleMesh>();
        triangles->render = true;
        triangles->diffuseMap = map;
        triangles->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
        auto mesh = std::make_shared<ModelNode>(1, name + "_mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        mesh->setMesh(triangles);
        if (alpha != 1.0f) {
            mesh->floatTracks()[ControllerTypes::alpha].add(0.0f, alpha);
        }
        root->addChild(mesh);
        models.push_back(root);
        auto node = scene->newModel(std::make_shared<Model>(name, classification, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), usage);
        node->setCullingEnabled(false);
        scene->addRoot(node);
        modelNodes.push_back(node);
        return *triangles->mesh;
    }
    std::vector<std::shared_ptr<ModelSceneNode>> modelNodes;

    // A model whose meshes hang one under another from a dummy, a skinned one
    // where asked; the meshes in the order the model holds them.
    std::vector<const Mesh *> addModelOfMeshes(const std::string &name, ModelUsage usage, const std::string &map, const std::vector<bool> &skinned, const std::string &refers = "") {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto dummy = std::make_shared<ModelNode>(1, name + "_dummy", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        root->addChild(dummy);
        std::vector<const Mesh *> meshes;
        for (size_t i = 0; i < skinned.size(); ++i) {
            auto triangles = std::make_shared<ModelNode::TriangleMesh>();
            triangles->render = true;
            triangles->diffuseMap = map;
            triangles->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
            if (skinned[i]) {
                triangles->skin = std::make_shared<ModelNode::Skin>();
            }
            auto mesh = std::make_shared<ModelNode>(static_cast<uint16_t>(2 + i), name + "_mesh" + std::to_string(i), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, dummy.get());
            mesh->setMesh(triangles);
            dummy->addChild(mesh);
            meshes.push_back(triangles->mesh.get());
            // A node that refers to the named model, between the first mesh and the rest.
            if (!refers.empty() && i == 0) {
                auto node = std::make_shared<ModelNode>(static_cast<uint16_t>(100), name + "_reference", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, dummy.get());
                auto reference = std::make_shared<ModelNode::Reference>();
                reference->modelName = refers;
                node->setReference(std::move(reference));
                dummy->addChild(node);
            }
        }
        models.push_back(root);
        auto node = scene->newModel(std::make_shared<Model>(name, MdlClassification::character, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), usage);
        node->setCullingEnabled(false);
        scene->addRoot(node);
        modelNodes.push_back(node);
        return meshes;
    }

    // A model of one mesh with the named map that another model's file can
    // refer to by name.
    const Mesh &addReferredModel(const std::string &name, const std::string &map) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        auto triangles = std::make_shared<ModelNode::TriangleMesh>();
        triangles->render = true;
        triangles->diffuseMap = map;
        triangles->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
        auto mesh = std::make_shared<ModelNode>(1, name + "_mesh", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
        mesh->setMesh(triangles);
        root->addChild(mesh);
        models.push_back(root);
        referred[name] = std::make_shared<Model>(name, MdlClassification::effect, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
        ON_CALL(resourceModule.models(), get(_)).WillByDefault([this](const std::string &resRef) {
            auto it = referred.find(resRef);
            return it != referred.end() ? it->second : nullptr;
        });
        return *triangles->mesh;
    }
    std::map<std::string, std::shared_ptr<Model>> referred;

    // A texture that blends, of the given mean alpha.
    void addBlendedTexture(const std::string &name, float alphaMean) {
        auto texture = std::make_shared<Texture>(name, TextureType::TwoDim, Texture::Properties {});
        texture->setPixelFormat(PixelFormat::RGBA8);
        texture->setAlphaMean(alphaMean);
        textures[name] = texture;
    }

    // One room model of several surfaces, each with the named map and a
    // background where asked; the meshes in the order the model holds them.
    std::vector<const Mesh *> addRoomOfSurfaces(const std::string &name, const std::vector<std::pair<std::string, bool>> &surfaces) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        std::vector<const Mesh *> meshes;
        for (size_t i = 0; i < surfaces.size(); ++i) {
            auto triangles = std::make_shared<ModelNode::TriangleMesh>();
            triangles->render = true;
            triangles->diffuseMap = surfaces[i].first;
            triangles->backgroundGeometry = surfaces[i].second;
            triangles->mesh = std::make_shared<Mesh>(std::vector<Mesh::Vertex>(), Mesh::VertexLayout(), std::vector<Mesh::Face>());
            auto mesh = std::make_shared<ModelNode>(static_cast<uint16_t>(1 + i), name + "_mesh" + std::to_string(i), glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
            mesh->setMesh(triangles);
            root->addChild(mesh);
            meshes.push_back(triangles->mesh.get());
        }
        models.push_back(root);
        auto node = scene->newModel(std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Room);
        node->setCullingEnabled(false);
        scene->addRoot(node);
        modelNodes.push_back(node);
        return meshes;
    }

    void render() {
        auto camera = scene->newCamera();
        camera->setPerspectiveProjection(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
        scene->setActiveCamera(camera.get());
        cameras.push_back(camera);
        auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
        ON_CALL(*pipeline, inRenderPass(_, _)).WillByDefault([this](RenderPassName name, std::function<void(IRenderPass &)> block) {
            passes[name] = std::move(block);
        });
        ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
        std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
        EXPECT_CALL(pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
        scene->update(0.0f);
        scene->render(glm::ivec2(64, 48));
    }
    std::vector<std::shared_ptr<CameraSceneNode>> cameras;

    // What the pass drew, or nothing if the scene did not give the pass.
    std::vector<std::pair<const Mesh *, MaterialType>> drawnBy(RenderPassName name) {
        DrawRecorder recorder;
        auto it = passes.find(name);
        if (it != passes.end()) {
            it->second(recorder);
        }
        return recorder.draws;
    }
};

} // namespace

TEST(SceneGraph, blended_meshes_that_write_depth_are_drawn_once_and_apart_from_the_other_transparent_geometry) {
    PassFixture fixture;
    auto &objectBlended = fixture.addModel("object_blended", ModelUsage::Placeable, "blended");
    auto &roomAdditive = fixture.addModel("room_additive", ModelUsage::Room, "additive");
    auto &roomBlended = fixture.addModel("room_blended", ModelUsage::Room, "blended");

    fixture.render();

    using Draws = std::vector<std::pair<const Mesh *, MaterialType>>;
    // A room's surfaces are drawn before a model's.
    EXPECT_EQ((Draws {{&roomBlended, MaterialType::TransparentModel}, {&objectBlended, MaterialType::TransparentModel}}),
              fixture.drawnBy(RenderPassName::OrderedBlendedGeometry));
    EXPECT_TRUE(fixture.drawnBy(RenderPassName::BlendedGeometryDepth).empty());
    // An additive surface adds its light with the rest.
    EXPECT_EQ((Draws {{&roomAdditive, MaterialType::TransparentModel}}), fixture.drawnBy(RenderPassName::TransparentGeometry));
}

TEST(SceneGraph, a_scene_with_no_blended_mesh_that_writes_depth_draws_no_pass_for_them) {
    PassFixture fixture;
    fixture.addModel("room_opaque", ModelUsage::Room, "opaque");
    auto &roomAdditive = fixture.addModel("room_additive", ModelUsage::Room, "additive");

    fixture.render();

    EXPECT_EQ(0u, fixture.passes.count(RenderPassName::OrderedBlendedGeometry));
    using Draws = std::vector<std::pair<const Mesh *, MaterialType>>;
    EXPECT_EQ((Draws {{&roomAdditive, MaterialType::TransparentModel}}), fixture.drawnBy(RenderPassName::TransparentGeometry));
}

// The meshes a pass drew, in the order it drew them.
static std::vector<const Mesh *> meshesOf(const std::vector<std::pair<const Mesh *, MaterialType>> &draws) {
    std::vector<const Mesh *> meshes;
    for (const auto &draw : draws) {
        meshes.push_back(draw.first);
    }
    return meshes;
}

TEST(SceneGraph, blended_models_are_drawn_characters_first_then_the_rest_then_doors_then_lightsabers_and_effects_last) {
    PassFixture fixture;
    auto &effect = fixture.addModel("effect", ModelUsage::Placeable, "blended", MdlClassification::effect);
    auto &saber = fixture.addModel("saber", ModelUsage::Equipment, "blended", MdlClassification::lightsaber);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    auto &placeable = fixture.addModel("placeable", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&character, &placeable, &door, &saber, &effect}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, blended_models_are_drawn_doors_first_then_the_rest_then_characters_and_effects_last) {
    PassFixture fixture;
    auto &effect = fixture.addModel("effect", ModelUsage::Placeable, "blended", MdlClassification::effect);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &placeable = fixture.addModel("placeable", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::DoorsFirst);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&door, &placeable, &character, &effect}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_rooms_blended_surfaces_are_drawn_by_texture_from_the_most_solid_to_the_least) {
    PassFixture fixture;
    fixture.textures.at("blended")->setAlphaMean(0.5f);
    for (const auto &[name, mean] : std::map<std::string, float> {{"faint", 0.1f}, {"solid", 0.9f}}) {
        auto texture = std::make_shared<Texture>(name, TextureType::TwoDim, Texture::Properties {});
        texture->setPixelFormat(PixelFormat::RGBA8);
        texture->setAlphaMean(mean);
        fixture.textures[name] = texture;
    }
    auto &faint = fixture.addModel("room_faint", ModelUsage::Room, "faint");
    auto &solid = fixture.addModel("room_solid", ModelUsage::Room, "solid");
    auto &middle = fixture.addModel("room_middle", ModelUsage::Room, "blended");

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&solid, &middle, &faint}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, one_rooms_blended_surfaces_are_drawn_by_texture_whatever_order_its_file_holds_them) {
    PassFixture fixture;
    fixture.addBlendedTexture("faint", 0.1f);
    fixture.addBlendedTexture("middle", 0.5f);
    fixture.addBlendedTexture("solid", 0.9f);
    auto first = fixture.addRoomOfSurfaces("room_a", {{"faint", false}, {"solid", false}, {"middle", false}});
    auto second = fixture.addRoomOfSurfaces("room_b", {{"middle", false}, {"faint", false}, {"solid", false}});

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {first[1], second[2], first[2], second[0], first[0], second[1]}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_rooms_background_is_drawn_before_its_other_blended_surfaces_wherever_its_file_holds_it) {
    PassFixture fixture;
    fixture.addBlendedTexture("faint", 0.1f);
    fixture.addBlendedTexture("solid", 0.9f);
    auto meshes = fixture.addRoomOfSurfaces("room", {{"faint", false}, {"solid", false}, {"faint", true}});

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[2], meshes[1], meshes[0]}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, of_two_faded_blended_models_the_more_faded_is_drawn_later_whatever_their_kinds) {
    // In each game the model of the kind drawn first is the more faded, then
    // the less.
    struct Case {
        BlendedModelOrder order;
        ModelUsage firstUsage;
        int firstKind;
        ModelUsage secondUsage;
        int secondKind;
    };
    for (const auto &game : {Case {BlendedModelOrder::CharactersFirst, ModelUsage::Creature, MdlClassification::character, ModelUsage::Door, MdlClassification::door},
                             Case {BlendedModelOrder::DoorsFirst, ModelUsage::Door, MdlClassification::door, ModelUsage::Placeable, MdlClassification::placeable}}) {
        for (bool firstMoreFaded : {true, false}) {
            PassFixture fixture;
            auto &first = fixture.addModel("first", game.firstUsage, "blended", game.firstKind);
            auto &second = fixture.addModel("second", game.secondUsage, "blended", game.secondKind);
            fixture.scene->setBlendedModelOrder(game.order);
            fixture.modelNodes[0]->setFadeAlpha(firstMoreFaded ? 0.25f : 0.75f);
            fixture.modelNodes[1]->setFadeAlpha(firstMoreFaded ? 0.75f : 0.25f);

            fixture.render();

            EXPECT_EQ(firstMoreFaded ? (std::vector<const Mesh *> {&second, &first}) : (std::vector<const Mesh *> {&first, &second}),
                      meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)))
                << "order " << static_cast<int>(game.order) << ", first more faded " << firstMoreFaded;
        }
    }
}

TEST(SceneGraph, a_whole_model_with_a_see_through_mesh_is_drawn_before_a_half_faded_one) {
    PassFixture fixture;
    auto &fadedCharacter = fixture.addModel("faded", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &seeThroughDoor = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door, 0.5f);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);
    fixture.modelNodes[0]->setFadeAlpha(0.5f);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&seeThroughDoor, &fadedCharacter}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_blended_model_whose_file_gives_a_mesh_partial_alpha_is_drawn_after_the_others_of_its_fade) {
    PassFixture fixture;
    auto &seeThroughCharacter = fixture.addModel("see_through", ModelUsage::Creature, "blended", MdlClassification::character, 0.5f);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&door, &seeThroughCharacter}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_mesh_whose_alpha_an_animation_lowers_leaves_its_model_drawn_by_kind) {
    PassFixture fixture;
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);
    static_cast<MeshSceneNode *>(fixture.modelNodes[0]->getNodeByName("character_mesh"))->setAlpha(0.5f);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&character, &door}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_blended_model_is_drawn_after_the_unfaded_ones_only_while_it_fades) {
    PassFixture fixture;
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);
    using Meshes = std::vector<const Mesh *>;

    fixture.render();
    EXPECT_EQ((Meshes {&character, &door}), meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));

    fixture.modelNodes[0]->setFadeAlpha(0.5f);
    fixture.scene->update(0.0f);
    fixture.scene->render(glm::ivec2(64, 48));
    EXPECT_EQ((Meshes {&door, &character}), meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));

    fixture.modelNodes[0]->setFadeAlpha(1.0f);
    fixture.scene->update(0.0f);
    fixture.scene->render(glm::ivec2(64, 48));
    EXPECT_EQ((Meshes {&character, &door}), meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, blended_models_of_a_kind_are_drawn_from_the_farthest_to_the_nearest) {
    PassFixture fixture;
    auto &near = fixture.addModel("near", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    auto &far = fixture.addModel("far", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    auto &middle = fixture.addModel("middle", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    fixture.modelNodes[0]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
    fixture.modelNodes[1]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 9.0f, 0.0f)));
    fixture.modelNodes[2]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f)));

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&far, &middle, &near}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_models_blended_meshes_are_drawn_in_the_order_its_file_holds_them) {
    PassFixture fixture;
    // A skinned mesh hangs from its model, whatever node holds it in the file.
    auto meshes = fixture.addModelOfMeshes("head", ModelUsage::Creature, "blended", {true, false, false});

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[0], meshes[1], meshes[2]}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_blended_model_another_models_file_refers_to_is_drawn_where_it_is_referred_to) {
    PassFixture fixture;
    auto &gun = fixture.addReferredModel("gun", "blended");
    auto meshes = fixture.addModelOfMeshes("turret", ModelUsage::Placeable, "blended", {false, false}, "gun");

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[0], &gun, meshes[1]}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_model_referred_to_between_skinned_meshes_is_drawn_between_them) {
    PassFixture fixture;
    // The skinned meshes hang from the model and are met after everything else.
    auto &gun = fixture.addReferredModel("gun", "blended");
    auto meshes = fixture.addModelOfMeshes("body", ModelUsage::Creature, "blended", {true, false, true}, "gun");

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[0], &gun, meshes[1], meshes[2]}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, under_force_sight_blended_models_are_drawn_the_rest_and_effects_first_then_characters_then_doors) {
    PassFixture fixture;
    auto &effect = fixture.addModel("effect", ModelUsage::Placeable, "blended", MdlClassification::effect);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &placeable = fixture.addModel("placeable", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::DoorsFirst);
    VideoEffect effectOn;
    effectOn.forceSight = true;
    fixture.scene->setVideoEffect(effectOn);

    fixture.render();

    // Only the models Force Sight leaves as they are take part. Characters
    // and doors are drawn after everything else, effects included.
    EXPECT_EQ((std::vector<const Mesh *> {&placeable, &effect, &character, &door}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, under_force_sight_a_faded_model_is_drawn_before_grey_characters_and_doors) {
    PassFixture fixture;
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &placeable = fixture.addModel("placeable", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::DoorsFirst);
    fixture.modelNodes[0]->setForceSightStyle(ModelSceneNode::ForceSightStyle::Grey);
    fixture.modelNodes[1]->setForceSightStyle(ModelSceneNode::ForceSightStyle::Grey);
    fixture.modelNodes[2]->setFadeAlpha(0.5f);
    VideoEffect effectOn;
    effectOn.forceSight = true;
    fixture.scene->setVideoEffect(effectOn);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&placeable, &character, &door}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, under_force_sight_the_more_faded_of_a_grey_character_and_door_is_drawn_later) {
    PassFixture fixture;
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::DoorsFirst);
    fixture.modelNodes[0]->setForceSightStyle(ModelSceneNode::ForceSightStyle::Grey);
    fixture.modelNodes[1]->setForceSightStyle(ModelSceneNode::ForceSightStyle::Grey);
    fixture.modelNodes[0]->setFadeAlpha(0.75f);
    fixture.modelNodes[1]->setFadeAlpha(0.25f);
    VideoEffect effectOn;
    effectOn.forceSight = true;
    fixture.scene->setVideoEffect(effectOn);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&door, &character}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, force_sight_does_not_change_the_order_of_a_game_that_draws_characters_first) {
    PassFixture fixture;
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    auto &placeable = fixture.addModel("placeable", ModelUsage::Placeable, "blended", MdlClassification::placeable);
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);
    VideoEffect effectOn;
    effectOn.forceSight = true;
    fixture.scene->setVideoEffect(effectOn);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&character, &placeable, &door}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_blended_model_hung_from_another_is_drawn_by_its_own_kind) {
    PassFixture fixture;
    auto meshes = fixture.addModelOfMeshes("body", ModelUsage::Creature, "blended", {false, false});
    auto &effect = fixture.addModel("effect", ModelUsage::Placeable, "blended", MdlClassification::effect);
    fixture.scene->removeRoot(*fixture.modelNodes[1]);
    fixture.modelNodes[0]->attach("body_mesh0", *fixture.modelNodes[1]);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[0], meshes[1], &effect}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, walkmesh_revision_moves_on_when_a_walkmesh_comes_goes_switches_or_moves) {
    GraphFixture fixture;
    // Made directly, as newWalkmesh would also upload a mesh to draw.
    auto node = std::make_shared<WalkmeshSceneNode>(fixture.walkmesh, *fixture.scene,
                                                    fixture.graphicsModule.services(),
                                                    fixture.audioModule.services(),
                                                    fixture.resourceModule.services());
    fixture.scene->addRoot(node);
    uint32_t revision = fixture.revisionAfterUpdate();
    EXPECT_EQ(fixture.revisionAfterUpdate(), revision);

    node->setEnabled(false);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    node->setLocalTransform(glm::translate(glm::vec3(1.0f, 0.0f, 0.0f)));
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->removeRoot(*node);
    EXPECT_NE(fixture.revisionAfterUpdate(), revision);
    revision = fixture.scene->walkmeshRevision();

    fixture.scene->setLineOfSightSurfaces({1});
    EXPECT_NE(fixture.scene->walkmeshRevision(), revision);
}

TEST(SceneGraphs, a_renewed_graph_renders_with_the_pipeline_of_the_graph_it_replaces) {
    GraphFixture fixture;
    SceneGraphs graphs(fixture.pipelineFactory, fixture.graphicsOpt,
                       fixture.graphicsModule.services(),
                       fixture.audioModule.services(),
                       fixture.resourceModule.services());
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    // One pipeline is made, for the first graph's first render.
    EXPECT_CALL(fixture.pipelineFactory, create(_, glm::ivec2(64, 48)))
        .WillOnce(Return(ByMove(std::move(made))));

    graphs.renew("view");
    graphs.get("view").render(glm::ivec2(64, 48));
    graphs.renew("view");
    EXPECT_EQ(&target, &graphs.get("view").render(glm::ivec2(64, 48)));
}

TEST(SceneGraph, a_cleared_graph_lets_go_of_the_models_nothing_holds_and_keeps_those_something_does) {
    GraphFixture fixture;
    auto kept = fixture.newModel("kept");
    std::weak_ptr<ModelSceneNode> released = fixture.newModel("released");
    fixture.scene->addRoot(kept);
    fixture.scene->addRoot(released.lock());
    std::weak_ptr<ModelSceneNode> rootHeld = fixture.newModel("root");
    fixture.scene->addRoot(rootHeld.lock());

    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(released.expired());
    EXPECT_FALSE(rootHeld.expired());

    fixture.scene->clear();
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(released.expired());
    EXPECT_TRUE(rootHeld.expired());
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(kept->getNodeByName("mesh_node")->type()));
}

TEST(SceneGraph, finished_effects_and_their_particles_go_while_the_area_stays) {
    PassFixture fixture;
    auto &scene = *fixture.scene;
    std::weak_ptr<ModelSceneNode> body = fixture.newModel("body");
    scene.addRoot(body.lock());
    auto *hook = body.lock()->getNodeByName("root_node");
    fixture.render();

    // A flash hangs from a hook. A projectile is a root of its own.
    std::weak_ptr<ModelSceneNode> flash = fixture.newModel("flash", ModelUsage::Projectile);
    hook->addChild(*flash.lock());
    auto shot = fixture.newModel("shot", ModelUsage::Projectile);
    scene.addRoot(shot);
    auto &emitter = static_cast<EmitterSceneNode &>(*shot->getNodeByName("emitter_node"));
    std::weak_ptr<ParticleSceneNode> particle = scene.newParticle(emitter);
    scene.removeRoot(*shot);

    // Keep making and finishing impacts across several frames, without
    // clearing the scene or asking it to release nodes explicitly.
    auto impacts = [&]() {
        for (int i = 0; i < 64; ++i) {
            auto impact = fixture.newModel("impact", ModelUsage::Projectile);
            scene.addRoot(impact);
            auto &source = static_cast<EmitterSceneNode &>(*impact->getNodeByName("emitter_node"));
            for (int j = 0; j < 32; ++j) {
                scene.newParticle(source);
            }
            scene.removeRoot(*impact);
        }
        scene.update(0.0f);
        scene.render(glm::ivec2(64, 48));
    };
    impacts();
    ASSERT_FALSE(flash.expired());
    EXPECT_FALSE(particle.expired());

    hook->removeChild(*flash.lock());
    shot.reset();
    impacts();
    EXPECT_TRUE(flash.expired());
    EXPECT_TRUE(particle.expired());
    EXPECT_FALSE(body.expired());
}

TEST(SceneGraph, nodes_joined_to_one_something_holds_stay) {
    GraphFixture fixture;
    // A model attached to one that is held, and one that a held node is
    // attached to, each stay; so do the parts of both.
    auto body = fixture.newModel("body");
    std::weak_ptr<ModelSceneNode> head = fixture.newModel("head");
    body->attach("root_node", *head.lock());
    std::weak_ptr<ModelSceneNode> mount = fixture.newModel("mount");
    auto gun = fixture.newModel("gun");
    mount.lock()->attach("root_node", *gun);
    // A particle hangs on its emitter by pointer only.
    auto &emitter = static_cast<EmitterSceneNode &>(*body->getNodeByName("emitter_node"));
    std::weak_ptr<ParticleSceneNode> particle = fixture.scene->newParticle(emitter);
    // The graph's camera stays while it is the camera.
    std::weak_ptr<CameraSceneNode> camera = fixture.scene->newCamera();
    fixture.scene->setActiveCamera(camera.lock().get());
    std::weak_ptr<CameraSceneNode> unused = fixture.scene->newCamera();

    fixture.scene->clear();
    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(head.expired());
    EXPECT_EQ(head.lock().get(), body->getAttachment("root_node"));
    EXPECT_FALSE(mount.expired());
    EXPECT_FALSE(particle.expired());
    EXPECT_FALSE(camera.expired());
    EXPECT_TRUE(unused.expired());

    // Once nothing holds them, they go together.
    body.reset();
    gun.reset();
    fixture.scene->setActiveCamera(nullptr);
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(head.expired());
    EXPECT_TRUE(mount.expired());
    EXPECT_TRUE(particle.expired());
    EXPECT_TRUE(camera.expired());
}

TEST(SceneGraph, a_node_under_one_of_another_graph_stays) {
    GraphFixture fixture;
    SceneGraph view("view", fixture.pipelineFactory, fixture.graphicsOpt,
                    fixture.graphicsModule.services(),
                    fixture.audioModule.services(),
                    fixture.resourceModule.services());
    auto light = view.newCamera();
    std::weak_ptr<ModelSceneNode> shown = fixture.newModel("shown");
    light->addChild(*shown.lock());

    fixture.scene->releaseUnheldNodes();
    EXPECT_FALSE(shown.expired());

    light->removeChild(*shown.lock());
    fixture.scene->releaseUnheldNodes();
    EXPECT_TRUE(shown.expired());
}

// Seen from either end of a row, the same lamps rank in opposite orders, so
// whichever way their addresses run, one view goes against them.
TEST(SceneGraph, new_lights_reach_the_shader_in_the_order_they_rank) {
    const std::vector<std::pair<float, std::vector<float>>> views {
        {0.0f, {10.0f, 20.0f, 30.0f, 40.0f}},
        {50.0f, {40.0f, 30.0f, 20.0f, 10.0f}},
    };
    for (const auto &[cameraX, nearestFirst] : views) {
        GraphFixture fixture;
        // Arbitrary, but distinct and within reach of a light with no radius.
        for (float x : {10.0f, 20.0f, 30.0f, 40.0f}) {
            auto lamp = fixture.newModel("lamp");
            lamp->setLocalTransform(glm::translate(glm::vec3(x, 0.0f, 0.0f)));
            fixture.scene->addRoot(lamp);
        }
        auto camera = fixture.scene->newCamera();
        camera->setPerspectiveProjection(1.0f, 1.0f, 0.1f, 100.0f);
        camera->setLocalTransform(glm::translate(glm::vec3(cameraX, 0.0f, 0.0f)));
        fixture.scene->setActiveCamera(camera.get());
        fixture.scene->update(0.0f);

        GlobalUniforms globals;
        ON_CALL(fixture.graphicsModule.uniforms(), setGlobals(_)).WillByDefault(Invoke([&globals](const auto &edit) {
            edit(globals);
        }));
        Texture target("target", TextureType::TwoDim, Texture::Properties {});
        auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
        ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
        std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
        EXPECT_CALL(fixture.pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
        fixture.scene->render(glm::ivec2(64, 48));

        ASSERT_EQ(4, globals.numLights) << "seen from x = " << cameraX;
        for (int i = 0; i < 4; ++i) {
            EXPECT_FLOAT_EQ(nearestFirst[i], globals.lights[i].position.x) << "seen from x = " << cameraX;
        }
    }
}

// A swoop race's camera sees to 40000 units. Its shadows are cast over the
// distances of ordinary play all the same, so a cascade's texels are as fine.
TEST(SceneGraph, shadow_cascades_span_the_distances_of_ordinary_play_however_far_a_camera_sees) {
    GraphFixture fixture;
    auto rootNode = std::make_shared<ModelNode>(0, "root", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
    auto sun = std::make_shared<ModelNode::Light>();
    sun->shadow = true;
    auto sunNode = std::make_shared<ModelNode>(1, "sun", glm::vec3(0.0f, 0.0f, 500.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, rootNode.get());
    sunNode->setLight(sun);
    sunNode->floatTracks()[ControllerTypes::radius].add(0.0f, 1000.0f);
    sunNode->vectorTracks()[ControllerTypes::color].add(0.0f, glm::vec3(1.0f));
    rootNode->addChild(sunNode);
    auto modelData = std::make_shared<Model>("track", 0, rootNode, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    modelData->init();
    auto room = fixture.scene->newModel(modelData, ModelUsage::Room);
    room->init();
    fixture.scene->addRoot(room);
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(glm::radians(65.0f), 16.0f / 9.0f, 0.1f, 40000.0f);
    fixture.scene->setActiveCamera(camera.get());
    fixture.scene->update(0.0f);

    GlobalUniforms globals;
    ON_CALL(fixture.graphicsModule.uniforms(), setGlobals(_)).WillByDefault(Invoke([&globals](const auto &edit) {
        edit(globals);
    }));
    Texture target("target", TextureType::TwoDim, Texture::Properties {});
    auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
    ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
    std::unique_ptr<IRenderPipeline> made = std::move(pipeline);
    EXPECT_CALL(fixture.pipelineFactory, create(_, _)).WillOnce(Return(ByMove(std::move(made))));
    fixture.scene->render(glm::ivec2(64, 48));

    // As for a camera that sees to the usual 2500.
    EXPECT_FLOAT_EQ(12.5f, globals.shadowCascadeFarPlanes[0]);
    EXPECT_FLOAT_EQ(37.5f, globals.shadowCascadeFarPlanes[1]);
    EXPECT_FLOAT_EQ(112.5f, globals.shadowCascadeFarPlanes[2]);
    EXPECT_FLOAT_EQ(337.5f, globals.shadowCascadeFarPlanes[3]);
}

TEST(SceneGraph, a_nodes_inverse_transform_stays_current_as_it_or_an_ancestor_moves_or_it_is_detached) {
    GraphFixture fixture;
    auto body = fixture.newModel("body");
    auto head = fixture.newModel("head");
    body->attach("root_node", *head);
    auto &bodyMesh = *body->getNodeByName("mesh_node");
    auto &headMesh = *head->getNodeByName("mesh_node");
    auto isInverse = [](const SceneNode &node) {
        return node.absoluteTransformInverse() == glm::inverse(node.absoluteTransform());
    };
    // Each move comes after a read, so the read after it tests the cache.
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)));
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    body->setWorldOffset(glm::vec3(0.0f, 0.0f, 0.5f));
    EXPECT_TRUE(isInverse(bodyMesh));
    EXPECT_TRUE(isInverse(headMesh));

    head->setLocalTransform(glm::rotate(glm::mat4(1.0f), 1.0f, glm::vec3(0.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(isInverse(headMesh));

    bodyMesh.setLocalTransform(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)));
    EXPECT_TRUE(isInverse(bodyMesh));

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(-4.0f, 0.0f, 1.0f)));
    EXPECT_TRUE(isInverse(headMesh));

    body->detach(*head);
    EXPECT_TRUE(isInverse(headMesh));
}

TEST(SceneGraph, a_moved_camera_looks_from_where_it_is) {
    GraphFixture fixture;
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(1.0f, 1.0f, 0.1f, 100.0f);
    camera->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(4.0f, 5.0f, 6.0f)));
    EXPECT_EQ(glm::inverse(camera->absoluteTransform()), camera->camera()->view());
    camera->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(-1.0f, 0.0f, 2.0f)));
    EXPECT_EQ(glm::inverse(camera->absoluteTransform()), camera->camera()->view());
}
