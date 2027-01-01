/* Copyright (c) 2026 The reone project contributors */

#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "reone/graphics/material.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/particles.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/uniforms.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/hook.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/emitter.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/mesh.h"
#include "reone/scene/node/model.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/shownmodel.h"
#include "reone/system/threadutil.h"

#include "../fixtures/scene.h"
#include "../fixtures/walkmesh.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::scene;

using testing::_;
using testing::Invoke;
using testing::NiceMock;
using testing::ReturnRef;

namespace {

struct GraphFixture : TestScene {
    std::shared_ptr<Walkmesh> walkmesh {std::make_shared<Walkmesh>()};

    GraphFixture() {
        // The graph's update checks it runs on the main thread.
        markMainThread();
    }

    // A model of a root with a mesh, a light and an emitter under it.
    std::shared_ptr<ModelSceneNode> newModel(const std::string &name) {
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
        return scene->newModel(std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable);
    }
    std::vector<std::shared_ptr<ModelNode>> models;

    // Renders the scene as it is, and gives what it shares with every shader:
    // its lights and shadows, say.
    const GlobalUniforms &renderGlobals() {
        ON_CALL(graphicsModule.uniforms(), setGlobals(_)).WillByDefault(Invoke([this](const auto &edit) {
            edit(globals);
        }));
        servePipeline();
        scene->render(glm::ivec2(64, 48));
        return globals;
    }
    GlobalUniforms globals;

    using Pass = std::function<void(IRenderPass &)>;

    // Has the scene render to target, through a pipeline that hands each pass
    // to onPass.
    void servePipeline(const std::function<void(RenderPassName, Pass)> &onPass = [](auto, auto) {}) {
        EXPECT_CALL(pipelineFactory, create(_, _)).WillRepeatedly(Invoke([this, onPass](auto, auto) {
            auto pipeline = std::make_unique<NiceMock<MockRenderPipeline>>();
            ON_CALL(*pipeline, inRenderPass(_, _)).WillByDefault(Invoke(onPass));
            ON_CALL(*pipeline, render(_)).WillByDefault(ReturnRef(target));
            return pipeline;
        }));
    }
    Texture target {"target", TextureType::TwoDim, Texture::Properties {}};

    // The revision after an update, which is when the graph looks again.
    uint32_t revisionAfterUpdate() {
        scene->update(0.0f);
        return scene->walkmeshRevision();
    }
};

// Records what each draw drew, and as what.
class DrawRecorder : public NullRenderPass {
public:
    std::vector<std::pair<const Mesh *, MaterialType>> draws;

    void draw(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &) override {
        draws.emplace_back(&mesh, material.type);
    }

    void drawSkinned(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {
        draws.emplace_back(&mesh, material.type);
    }
    void drawDangly(Mesh &mesh, Material &material, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec3> &) override {
        draws.emplace_back(&mesh, material.type);
    }
};

// A scene of models with one mesh each, rendered once through a pipeline
// that keeps the passes the scene gives it.
struct PassFixture : GraphFixture {
    std::map<std::string, std::shared_ptr<Texture>> textures;
    std::map<RenderPassName, std::function<void(IRenderPass &)>> passes;

    PassFixture() {
        auto texture = [this](const std::string &name, PixelFormat format, Texture::Blending blending) {
            auto made = std::make_shared<Texture>(name, TextureType::TwoDim, Texture::Properties {});
            made->setPixelFormat(format);
            Texture::Features features;
            features.blending = blending;
            made->setFeatures(features);
            textures[name] = made;
        };
        // Arbitrary, but below one.
        addBlendedTexture("blended", 0.5f);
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
    // refer to by name; the mesh's alpha as its file gives it.
    const Mesh &addReferredModel(const std::string &name, const std::string &map, float alpha = 1.0f) {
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
        scene->setActiveCamera(camera);
        cameras.push_back(camera);
        servePipeline([this](RenderPassName name, Pass pass) { passes[name] = std::move(pass); });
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

// Models with a Single emitter each at x, and one at 0 with a see-through mesh.
TEST(SceneGraph, particles_in_view_are_drawn_after_the_transparent_meshes_in_the_order_of_their_emitters) {
    struct Recorder : NullRenderPass {
        std::vector<std::string> drawn;

        void draw(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &) override { drawn.emplace_back("mesh"); }
        void drawParticles(const ParticleLook &, const std::vector<ParticleInstance> &particles) override {
            for (const auto &particle : particles) {
                drawn.push_back("particle at " + std::to_string(static_cast<int>(particle.position.x)));
            }
        }
    };
    PassFixture fixture;
    for (const float x : {2.0f, 1000.0f, 1.0f}) {
        auto root = std::make_shared<ModelNode>(0, "root_node", glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, nullptr);
        addEmitterNode(*root, 1, "emitter_node", ModelNode::Emitter::UpdateMode::Single, 1.0f, glm::vec3(x, 0.0f, 0.0f))->emitter()->textureName = "additive";
        fixture.models.push_back(root);
        auto model = fixture.scene->newModel(std::make_shared<Model>("sparks", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable);
        model->setCullingEnabled(false);
        fixture.scene->addRoot(model);
    }
    fixture.addModel("window", ModelUsage::Room, "additive");
    auto camera = fixture.scene->newCamera();
    camera->setOrthographicProjection(-10.0f, 10.0f, -10.0f, 10.0f, -10.0f, 10.0f);
    fixture.scene->setActiveCamera(camera);
    const auto drawn = [&fixture]() {
        fixture.scene->update(0.0f);
        Recorder pass;
        fixture.scene->renderTransparent(pass);
        return pass.drawn;
    };

    EXPECT_EQ((std::vector<std::string> {"mesh", "particle at 2", "particle at 1"}), drawn());
    fixture.graphicsOpt.particles = false;
    EXPECT_EQ((std::vector<std::string> {"mesh"}), drawn());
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
    fixture.addBlendedTexture("faint", 0.1f);
    fixture.addBlendedTexture("solid", 0.9f);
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

TEST(SceneGraph, a_blended_model_that_refers_to_one_with_partial_alpha_is_drawn_after_the_others_of_its_fade) {
    PassFixture fixture;
    auto &visor = fixture.addReferredModel("visor", "blended", 0.5f);
    auto helmet = fixture.addModelOfMeshes("helmet", ModelUsage::Creature, "blended", {false}, "visor");
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {&door, helmet[0], &visor}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

TEST(SceneGraph, a_mesh_whose_alpha_an_animation_lowers_leaves_its_model_drawn_by_kind) {
    PassFixture fixture;
    auto &character = fixture.addModel("character", ModelUsage::Creature, "blended", MdlClassification::character);
    auto &door = fixture.addModel("door", ModelUsage::Door, "blended", MdlClassification::door);
    fixture.scene->setBlendedModelOrder(BlendedModelOrder::CharactersFirst);
    static_cast<MeshSceneNode *>(fixture.modelNodes[0]->findPart("character_mesh"))->setAlpha(0.5f);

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

TEST(SceneGraph, a_model_referred_to_by_a_node_whose_name_comes_again_stands_at_that_node) {
    PassFixture fixture;
    fixture.addReferredModel("gun", "blended");
    auto root = graphics::makeNode(0, "root_node", true, nullptr);
    const glm::vec3 place(1.0f, 2.0f, 3.0f);
    auto mount = std::make_shared<ModelNode>(1, "mount", place, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true, root.get());
    mount->setReference(std::make_shared<ModelNode::Reference>(ModelNode::Reference {.modelName = "gun"}));
    root->addChild(mount);
    graphics::makeNode(2, "mount", true, root.get());

    auto turret = fixture.scene->newModel(std::make_shared<Model>("turret", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable);

    const auto guns = hungModels(*turret);
    ASSERT_EQ(1u, guns.size());
    EXPECT_EQ(place, guns.front()->origin());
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
    fixture.modelNodes[0]->attach("body_mesh0", fixture.modelNodes[1]);

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {meshes[0], meshes[1], &effect}),
              meshesOf(fixture.drawnBy(RenderPassName::OrderedBlendedGeometry)));
}

namespace {

// A body of a dummy with two meshes on it and a skinned one, and models of one
// mesh each that hang from it: two from the dummy, one from the first mesh,
// and one from the body itself.
struct HungModelsFixture : PassFixture {
    std::vector<const Mesh *> body {addModelOfMeshes("body", ModelUsage::Creature, "opaque", {false, false, true})};
    const Mesh &first {hang("first", "body_dummy")};
    const Mesh &second {hang("second", "body_dummy")};
    const Mesh &onMesh {hang("on_mesh", "body_mesh0")};
    const Mesh &onBody {hang("on_body")};

    const Mesh &hang(const std::string &name, const std::string &at = "") {
        auto &mesh = addModel(name, ModelUsage::Placeable, "opaque");
        scene->removeRoot(*modelNodes.back());
        if (!at.empty()) {
            modelNodes[0]->hang(at, modelNodes.back());
        } else {
            modelNodes[0]->hang(modelNodes.back());
        }
        return mesh;
    }
};

} // namespace

TEST(SceneGraph, models_that_hang_from_a_node_are_drawn_after_its_own_meshes_in_the_order_they_were_hung) {
    HungModelsFixture fixture;

    fixture.render();

    EXPECT_EQ((std::vector<const Mesh *> {fixture.body[0], &fixture.onMesh, fixture.body[1], &fixture.first, &fixture.second, fixture.body[2], &fixture.onBody}),
              meshesOf(fixture.drawnBy(RenderPassName::OpaqueGeometry)));
}

TEST(SceneGraph, models_that_hang_from_a_node_are_hidden_with_it) {
    HungModelsFixture fixture;
    auto &body = *fixture.modelNodes[0];
    body.showNode(body.model().getNodeByName("body_dummy")->index(), false);

    fixture.render();

    // The skinned mesh hangs from the body, whatever node holds it in the file.
    EXPECT_EQ((std::vector<const Mesh *> {fixture.body[2], &fixture.onBody}),
              meshesOf(fixture.drawnBy(RenderPassName::OpaqueGeometry)));
}

TEST(SceneGraph, a_node_hidden_by_itself_stays_so_when_the_one_above_it_is_shown_again) {
    HungModelsFixture fixture;
    auto &body = *fixture.modelNodes[0];
    const uint32_t dummy = body.model().getNodeByName("body_dummy")->index();
    const std::array both {dummy, body.model().getNodeByName("body_mesh0")->index()};
    body.showNodes(both, false);
    const auto &late = fixture.hang("late", "body_dummy");

    fixture.render();
    EXPECT_EQ((std::vector<const Mesh *> {fixture.body[2], &fixture.onBody}),
              meshesOf(fixture.drawnBy(RenderPassName::OpaqueGeometry)));

    body.showNode(dummy, true);
    fixture.render();
    EXPECT_EQ((std::vector<const Mesh *> {fixture.body[1], &fixture.first, &fixture.second, &late, fixture.body[2], &fixture.onBody}),
              meshesOf(fixture.drawnBy(RenderPassName::OpaqueGeometry)));
}

TEST(SceneGraph, walkmesh_revision_moves_on_when_a_walkmesh_comes_goes_switches_or_moves) {
    GraphFixture fixture;
    // Made directly, as newWalkmesh would also upload a mesh to draw.
    auto node = fixture.makeNode<WalkmeshSceneNode>(fixture.walkmesh);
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

namespace {

// A body in the scene, seen by a camera, with one lamp that has a light, a
// mesh and an emitter. Only the lamp's light counts.
struct LampFixture : GraphFixture {
    std::shared_ptr<ModelSceneNode> body {newModel("body")};
    std::shared_ptr<ModelSceneNode> lamp {newModel("lamp")};

    LampFixture() {
        body->lights().front()->setEnabled(false);
        scene->addRoot(body);
        seeFrom();
    }

    int numLights() { return renderGlobals().numLights; }
};

} // namespace

TEST(SceneGraph, a_model_goes_as_it_leaves_the_scene_unless_something_holds_it) {
    GraphFixture fixture;
    const auto kept = fixture.newModel("kept");
    fixture.scene->addRoot(kept);
    const auto addModel = [&fixture](const std::string &name) {
        auto model = fixture.newModel(name);
        fixture.scene->addRoot(model);
        return std::weak_ptr<ModelSceneNode>(model);
    };
    const auto removed = addModel("removed");
    const auto cleared = addModel("cleared");

    fixture.scene->removeRoot(*removed.lock());
    EXPECT_TRUE(removed.expired());
    EXPECT_FALSE(cleared.expired());

    fixture.scene->clear();
    EXPECT_TRUE(cleared.expired());
    EXPECT_EQ(static_cast<int>(SceneNodeType::Mesh), static_cast<int>(kept->findPart("mesh_node")->type()));
}

TEST(SceneGraph, a_light_goes_out_as_its_model_leaves_the_scene) {
    using Leave = std::function<void(LampFixture &)>;
    const auto stand = [](LampFixture &fixture) { fixture.scene->addRoot(fixture.lamp); };
    const auto hang = [](LampFixture &fixture) { fixture.body->hang("mesh_node", fixture.lamp); };
    const auto wear = [](LampFixture &fixture) { fixture.body->attach("mesh_node", fixture.lamp); };
    const auto detach = [](LampFixture &fixture) { fixture.body->detach(*fixture.lamp); };
    const auto removeBody = [](LampFixture &fixture) { fixture.scene->removeRoot(*fixture.body); };
    const auto changeBody = [](LampFixture &fixture) { fixture.body->setModel(makeHookedModel("bare", {})); };
    const std::vector<std::tuple<const char *, Leave, Leave>> cases {
        {"standing by itself", stand, [](LampFixture &fixture) { fixture.scene->removeRoot(*fixture.lamp); }},
        {"hanging, taken off", hang, detach},
        {"worn, taken off", wear, detach},
        {"hanging from a body that leaves", hang, removeBody},
        {"worn by a body that leaves", wear, removeBody},
        {"hanging from a body that shows another model", hang, changeBody}};
    for (const auto &[name, enter, leave] : cases) {
        LampFixture fixture;
        enter(fixture);
        fixture.scene->update(0.1f);
        ASSERT_EQ(1, fixture.numLights()) << name;

        leave(fixture);
        EXPECT_EQ(0, fixture.numLights()) << name << ", before the next update";
        fixture.scene->update(0.1f);
        EXPECT_EQ(0, fixture.numLights()) << name;
    }
}

TEST(SceneGraph, a_floor_between_a_light_and_the_camera_hides_the_light_only_where_floors_are_stacked) {
    Walkmesh floor;
    addFloor(floor, {-5.0f, -5.0f}, {5.0f, 5.0f}, 2.0f, 0);
    enum class Floors { Plain,
                        Stacked,
                        StackedUntilCleared };
    for (Floors floors : {Floors::Plain, Floors::Stacked, Floors::StackedUntilCleared}) {
        LampFixture fixture;
        fixture.scene->setStackedFloors(floors != Floors::Plain);
        if (floors == Floors::StackedUntilCleared) {
            fixture.scene->clear();
            fixture.seeFrom();
        }
        fixture.scene->addRoot(fixture.makeNode<WalkmeshSceneNode>(asRoomWalkmesh(floor, /*floors=*/2)));
        fixture.scene->setLineOfSightSurfaces({0});
        // Over the floor that is over the camera, within reach of a light with
        // no radius.
        fixture.lamp->setLocalTransform(glm::translate(glm::vec3(1.0f, 0.5f, 4.0f)));
        fixture.scene->addRoot(fixture.lamp);

        fixture.scene->update(0.0f);

        EXPECT_EQ(floors == Floors::Stacked ? 0 : 1, fixture.numLights()) << static_cast<int>(floors);
    }
}

TEST(SceneGraph, a_model_that_leaves_between_an_update_and_the_picture_is_not_drawn) {
    HungModelsFixture fixture;
    fixture.render();
    const auto draws = [&fixture]() { return meshesOf(fixture.drawnBy(RenderPassName::OpaqueGeometry)); };
    ASSERT_EQ(7u, draws().size());

    // The body holds the last of it once the fixture lets go.
    fixture.modelNodes[0]->detach(*fixture.modelNodes[1]);
    fixture.modelNodes.resize(1);
    EXPECT_EQ((std::vector<const Mesh *> {fixture.body[0], &fixture.onMesh, fixture.body[1], &fixture.second, fixture.body[2], &fixture.onBody}), draws());

    fixture.scene->removeRoot(*fixture.modelNodes[0]);
    fixture.modelNodes.clear();
    EXPECT_TRUE(draws().empty());
}

TEST(SceneGraph, a_model_that_leaves_between_an_update_and_the_picture_is_in_none_of_its_passes) {
    struct Counter : NullRenderPass {
        int draws {0};

        void draw(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &) override { ++draws; }
        void drawBillboard(Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override { ++draws; }
        void drawParticles(const ParticleLook &, const std::vector<ParticleInstance> &) override { ++draws; }
    };
    PassFixture fixture;
    fixture.graphicsOpt.shadows = true;
    ON_CALL(fixture.graphicsModule.context(), withFaceCullMode(_, _)).WillByDefault(Invoke([](auto, const auto &block) { block(); }));
    ON_CALL(fixture.graphicsModule.context(), withDepthTestMode(_, _)).WillByDefault(Invoke([](auto, const auto &block) { block(); }));
    const auto &texture = fixture.textures.at("opaque");
    fixture.addModel("crate_in_a_shell", ModelUsage::Placeable, "opaque");
    fixture.modelNodes.back()->setBumpedOutShell(texture, 0.1f);
    fixture.addModel("glass", ModelUsage::Placeable, "blended");
    fixture.addModel("glow", ModelUsage::Placeable, "additive");
    fixture.addModel("hologram", ModelUsage::Placeable, "opaque");
    fixture.modelNodes.back()->setHologramTexture(texture);
    // A lamp that casts shadows, flares and sparks.
    auto root = makeNode(0, "root_node", false, nullptr);
    auto light = std::make_shared<ModelNode::Light>();
    light->shadow = true;
    light->flareRadius = 1000.0f;
    light->flares.push_back({.textureName = "opaque"});
    root->setLight(light);
    root->floatTracks()[ControllerTypes::radius].add(0.0f, 1000.0f);
    root->vectorTracks()[ControllerTypes::color].add(0.0f, glm::vec3(1.0f));
    addEmitterNode(*root, 1, "emitter_node", ModelNode::Emitter::UpdateMode::Single, 1.0f, glm::vec3(0.0f, 0.0f, -10.0f))->emitter()->textureName = "additive";
    fixture.modelNodes.push_back(fixture.scene->newModel(std::make_shared<Model>("lamp", 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f), ModelUsage::Placeable));
    fixture.modelNodes.back()->setCullingEnabled(false);
    fixture.scene->addRoot(fixture.modelNodes.back());
    fixture.render();
    const auto drawsIn = [&fixture](RenderPassName name) {
        Counter counter;
        fixture.passes.at(name)(counter);
        return counter.draws;
    };
    const std::vector<std::pair<RenderPassName, int>> passes {
        {RenderPassName::DirLightShadowsPass, 3},    // all but the hologram
        {RenderPassName::OpaqueGeometry, 1},         // the crate
        {RenderPassName::OrderedBlendedGeometry, 1}, // the glass
        {RenderPassName::BlendedGeometryDepth, 1},   // the hologram
        {RenderPassName::TransparentGeometry, 4},    // the glow, the hologram, the sparks and the shell
        {RenderPassName::PostProcessing, 1}};        // the flare
    for (const auto &[name, draws] : passes) {
        ASSERT_EQ(draws, drawsIn(name)) << "pass " << static_cast<int>(name);
    }

    for (const auto &model : fixture.modelNodes) {
        fixture.scene->removeRoot(*model);
    }

    for (const auto &[name, draws] : passes) {
        EXPECT_EQ(0, drawsIn(name)) << "pass " << static_cast<int>(name);
    }
}

TEST(SceneGraph, shadows_fade_out_where_their_light_was_once_it_has_left) {
    GraphFixture fixture;
    fixture.graphicsOpt.shadows = true;
    const glm::vec3 place(0.0f, 0.0f, 500.0f);
    const auto lamp = fixture.addShadowLight(place);
    fixture.seeFrom();
    for (int i = 0; i < 2; ++i) {
        fixture.scene->update(1.0f);
    }
    ASSERT_EQ(1.0f, fixture.renderGlobals().shadowStrength);

    fixture.scene->removeRoot(*lamp);
    lamp->setLocalTransform(glm::translate(glm::vec3(10.0f, 0.0f, 0.0f)));
    fixture.scene->update(0.125f);
    EXPECT_EQ(0.75f, fixture.renderGlobals().shadowStrength);
    EXPECT_EQ(place, glm::vec3(fixture.globals.shadowLightPosition));
    EXPECT_EQ(1000.0f, fixture.globals.shadowRadius);
    fixture.scene->update(1.0f);
    EXPECT_FALSE(fixture.scene->hasShadowLight());
}

TEST(SceneGraph, a_camera_is_held_while_the_scene_is_seen_through_it) {
    GraphFixture fixture;
    std::weak_ptr<CameraSceneNode> seenThrough;
    {
        auto model = fixture.newModel("model");
        auto camera = fixture.scene->newCamera();
        model->setLocalTransform(glm::translate(glm::vec3(1.0f, 2.0f, 3.0f)));
        model->hang("mesh_node", camera);
        fixture.scene->setActiveCamera(camera);
        seenThrough = camera;
    }

    ASSERT_FALSE(seenThrough.expired());
    EXPECT_FALSE(seenThrough.lock()->isHanging());
    EXPECT_EQ(glm::vec3(1.0f, 2.0f, 3.0f), seenThrough.lock()->origin()) << "it stays where the model had it";
    fixture.scene->setActiveCamera(nullptr);
    EXPECT_TRUE(seenThrough.expired());
}

TEST(SceneGraph, a_light_on_a_model_that_hangs_from_one_out_of_view_shines) {
    GraphFixture fixture;
    auto body = fixture.newModel("body");
    body->findPart("light_node")->setEnabled(false);
    // Behind the camera, which looks along -z, and within reach of a light
    // with no radius.
    body->setLocalTransform(glm::translate(glm::vec3(0.0f, 0.0f, 20.0f)));
    fixture.scene->addRoot(body);
    ShownModel lamp(fixture.newModel("lamp"));
    lamp.hangOn(body->findHook("mesh_node"));
    fixture.seeFrom();

    fixture.scene->update(0.0f);

    ASSERT_TRUE(body->isCulled());
    const auto &globals = fixture.renderGlobals();
    ASSERT_EQ(1, globals.numLights);
    EXPECT_FLOAT_EQ(20.0f, globals.lights[0].position.z);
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
        fixture.seeFrom(glm::vec3(cameraX, 0.0f, 0.0f));
        fixture.scene->update(0.0f);

        const auto &globals = fixture.renderGlobals();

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
    fixture.addShadowLight(glm::vec3(0.0f, 0.0f, 500.0f));
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(glm::radians(65.0f), 16.0f / 9.0f, 0.1f, 40000.0f);
    fixture.scene->setActiveCamera(camera);
    fixture.scene->update(0.0f);

    const auto &globals = fixture.renderGlobals();

    // As for a camera that sees to the usual 2500.
    EXPECT_FLOAT_EQ(12.5f, globals.shadowCascadeFarPlanes[0]);
    EXPECT_FLOAT_EQ(37.5f, globals.shadowCascadeFarPlanes[1]);
    EXPECT_FLOAT_EQ(112.5f, globals.shadowCascadeFarPlanes[2]);
    EXPECT_FLOAT_EQ(337.5f, globals.shadowCascadeFarPlanes[3]);
}

TEST(SceneGraph, a_shadow_cascade_covers_its_part_of_the_view_from_side_to_side) {
    GraphFixture fixture;
    fixture.addShadowLight(glm::vec3(100.0f, 200.0f, 500.0f));
    constexpr float kNear = 0.1f;
    const float fovy = glm::radians(65.0f);
    const float aspect = 16.0f / 9.0f;
    auto camera = fixture.scene->newCamera();
    camera->setPerspectiveProjection(fovy, aspect, kNear, 2500.0f);
    fixture.scene->setActiveCamera(camera);
    fixture.scene->update(0.0f);

    const auto &globals = fixture.renderGlobals();

    float near = kNear;
    for (int cascade = 0; cascade < kNumShadowCascades; ++cascade) {
        const float far = globals.shadowCascadeFarPlanes[cascade];
        const glm::mat4 toView = glm::inverse(glm::perspective(fovy, aspect, near, far));
        AABB covered;
        for (const glm::vec3 &corner : AABB(glm::vec3(-1.0f), glm::vec3(1.0f)).corners()) {
            const glm::vec4 seen = toView * glm::vec4(corner, 1.0f);
            covered.expand(glm::vec3(globals.shadowLightSpace[cascade] * (seen / seen.w)));
        }
        EXPECT_LT(glm::distance(glm::vec2(-1.0f), glm::vec2(covered.min())), 1e-4f) << "cascade " << cascade;
        EXPECT_LT(glm::distance(glm::vec2(1.0f), glm::vec2(covered.max())), 1e-4f) << "cascade " << cascade;
        // What stands between the light and the view casts into it too.
        EXPECT_GT(covered.min().z, -1.0f) << "cascade " << cascade;
        EXPECT_LT(covered.max().z, 1.0f) << "cascade " << cascade;
        near = far;
    }
}

TEST(SceneGraph, a_nodes_inverse_transform_stays_current_as_it_or_an_ancestor_moves_or_it_is_detached) {
    GraphFixture fixture;
    auto body = fixture.newModel("body");
    auto head = fixture.newModel("head");
    body->attach("root_node", head);
    auto &bodyMesh = *body->findPart("mesh_node");
    auto &headMesh = *head->findPart("mesh_node");
    const auto expectInverse = [](const auto &node) { expectAt(glm::mat4(1.0f), node.absoluteTransformInverse() * node.absoluteTransform()); };
    // Each move follows a read, so a stale inverse shows in the next one.
    expectInverse(*body);
    expectInverse(bodyMesh);
    expectInverse(headMesh);

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)));
    expectInverse(bodyMesh);
    expectInverse(headMesh);

    body->setWorldOffset(glm::vec3(0.0f, 0.0f, 0.5f));
    expectInverse(bodyMesh);
    expectInverse(headMesh);

    head->setLocalTransform(glm::rotate(glm::mat4(1.0f), 1.0f, glm::vec3(0.0f, 0.0f, 1.0f)));
    expectInverse(headMesh);

    holdNode(*body, "mesh_node", {.size = 2.0f});
    expectInverse(bodyMesh);

    body->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(-4.0f, 0.0f, 1.0f)));
    expectInverse(*body);
    expectInverse(headMesh);

    body->detach(*head);
    expectInverse(headMesh);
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
