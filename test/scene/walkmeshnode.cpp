/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gtest/gtest.h>

#include "reone/graphics/mesh.h"
#include "reone/graphics/options.h"
#include "reone/graphics/walkmesh.h"
#include "reone/scene/graph.h"
#include "reone/scene/node/walkmesh.h"
#include "reone/scene/render/pass.h"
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

namespace {

// Stands in for the driver, so that the real Mesh::init runs without a window,
// and counts what it asks the driver for.
struct MeshGL {
    decltype(glad_glGenBuffers) genBuffers {glad_glGenBuffers};
    decltype(glad_glGenVertexArrays) genVertexArrays {glad_glGenVertexArrays};
    decltype(glad_glBindVertexArray) bindVertexArray {glad_glBindVertexArray};
    decltype(glad_glBindBuffer) bindBuffer {glad_glBindBuffer};
    decltype(glad_glBufferData) bufferData {glad_glBufferData};
    decltype(glad_glEnableVertexAttribArray) enableAttrib {glad_glEnableVertexAttribArray};
    decltype(glad_glVertexAttribPointer) attribPointer {glad_glVertexAttribPointer};
    decltype(glad_glDeleteVertexArrays) deleteVertexArrays {glad_glDeleteVertexArrays};
    decltype(glad_glDeleteBuffers) deleteBuffers {glad_glDeleteBuffers};

    static inline int vertexArrays;
    static inline int attribPointers;

    MeshGL() {
        vertexArrays = 0;
        attribPointers = 0;
        glad_glGenBuffers = [](GLsizei, GLuint *) {};
        glad_glGenVertexArrays = [](GLsizei, GLuint *) { ++vertexArrays; };
        glad_glBindVertexArray = [](GLuint) {};
        glad_glBindBuffer = [](GLenum, GLuint) {};
        glad_glBufferData = [](GLenum, GLsizeiptr, const void *, GLenum) {};
        glad_glEnableVertexAttribArray = [](GLuint) {};
        glad_glVertexAttribPointer = [](GLuint, GLint, GLenum, GLboolean, GLsizei, const void *) { ++attribPointers; };
        glad_glDeleteVertexArrays = [](GLsizei, const GLuint *) {};
        glad_glDeleteBuffers = [](GLsizei, const GLuint *) {};
    }

    ~MeshGL() {
        glad_glGenBuffers = genBuffers;
        glad_glGenVertexArrays = genVertexArrays;
        glad_glBindVertexArray = bindVertexArray;
        glad_glBindBuffer = bindBuffer;
        glad_glBufferData = bufferData;
        glad_glEnableVertexAttribArray = enableAttrib;
        glad_glVertexAttribPointer = attribPointer;
        glad_glDeleteVertexArrays = deleteVertexArrays;
        glad_glDeleteBuffers = deleteBuffers;
    }
};

class CountingRenderPass : public IRenderPass {
public:
    void draw(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &) override { ++draws; }
    void drawSkinned(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::mat4> &) override {}
    void drawDangly(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const std::vector<glm::vec4> &) override {}
    void drawSaber(Mesh &, Material &, const glm::mat4 &, const glm::mat4 &, const glm::mat4 &) override {}
    void drawBillboard(Texture &, const glm::vec4 &, const glm::mat4 &, const glm::mat4 &, std::optional<float>) override {}
    void drawParticles(Texture &, FaceCullMode, bool, const glm::ivec2 &, const std::vector<ParticleInstance> &) override {}
    void drawProjectedBeam(Mesh &, const glm::mat4 &, const glm::mat4 &, const glm::vec4 &) override {}
    void drawGrass(float, float, Texture &, std::optional<std::reference_wrapper<Texture>> &, const std::vector<GrassInstance> &) override {}
    void drawAABB(const std::vector<glm::vec4> &) override {}
    void drawImage(Texture &, const glm::ivec2 &, const glm::ivec2 &, glm::vec4, glm::mat3x4, ImageAlphaMode, int) override {}
    void drawQuad(const glm::ivec2 &, const glm::ivec2 &, glm::vec4) override {}
    void drawImages(Texture *, const std::vector<ImageQuad> &, glm::vec4, ImageAlphaMode, int) override {}

    int draws {0};
};

struct WalkmeshNodeFixture {
    GraphicsOptions graphicsOpt;
    MockRenderPipelineFactory pipelineFactory;
    TestGraphicsModule graphicsModule;
    TestAudioModule audioModule;
    TestResourceModule resourceModule;
    std::unique_ptr<SceneGraph> scene;
    std::shared_ptr<Walkmesh> walkmesh {std::make_shared<Walkmesh>()};

    WalkmeshNodeFixture() {
        // Mesh::init checks it runs on the main thread.
        markMainThread();
        graphicsModule.init();
        audioModule.init();
        resourceModule.init();
        scene = std::make_unique<SceneGraph>("test", pipelineFactory, graphicsOpt,
                                             graphicsModule.services(),
                                             audioModule.services(),
                                             resourceModule.services());
    }

    // A walkmesh of one flat face.
    void addFace() {
        walkmesh->vertices = {glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)};
        walkmesh->normals = {glm::vec3(0.0f, 0.0f, 1.0f)};
        walkmesh->faces = {{0, 1, 2}};
        walkmesh->materials = {1};
    }

    std::shared_ptr<WalkmeshSceneNode> makeNode() {
        return std::make_shared<WalkmeshSceneNode>(walkmesh, *scene,
                                                   graphicsModule.services(),
                                                   audioModule.services(),
                                                   resourceModule.services());
    }
};

} // namespace

TEST(WalkmeshSceneNode, builds_no_gpu_mesh_for_a_walkmesh_without_faces) {
    MeshGL gl;
    WalkmeshNodeFixture fixture;
    auto node = fixture.makeNode();

    node->init();

    // A mesh without vertex data has no buffer for its attributes to point at.
    EXPECT_EQ(0, MeshGL::vertexArrays);
    EXPECT_EQ(0, MeshGL::attribPointers);
}

TEST(WalkmeshSceneNode, draws_nothing_for_a_walkmesh_without_faces) {
    MeshGL gl;
    WalkmeshNodeFixture fixture;
    auto node = fixture.makeNode();
    node->init();
    CountingRenderPass pass;

    node->render(pass);

    EXPECT_EQ(0, pass.draws);
}

TEST(WalkmeshSceneNode, draws_a_walkmesh_with_faces) {
    MeshGL gl;
    WalkmeshNodeFixture fixture;
    fixture.addFace();
    auto node = fixture.makeNode();
    node->init();
    CountingRenderPass pass;

    node->render(pass);

    EXPECT_EQ(1, MeshGL::vertexArrays);
    EXPECT_GT(MeshGL::attribPointers, 0);
    EXPECT_EQ(1, pass.draws);
}
