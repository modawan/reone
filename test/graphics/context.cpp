/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <gtest/gtest.h>

#include "reone/graphics/context.h"
#include "reone/graphics/framebuffer.h"
#include "reone/system/threadutil.h"

using namespace reone;
using namespace reone::graphics;

namespace {
// Exercise the real binding cache without a window, driver, or retail assets.
struct ReadbackGL {
    decltype(glad_glBindFramebuffer) bind {glad_glBindFramebuffer};
    decltype(glad_glReadBuffer) read {glad_glReadBuffer};
    decltype(glad_glPixelStorei) store {glad_glPixelStorei};
    decltype(glad_glReadPixels) pixels {glad_glReadPixels};
    ~ReadbackGL() {
        glad_glBindFramebuffer = bind;
        glad_glReadBuffer = read;
        glad_glPixelStorei = store;
        glad_glReadPixels = pixels;
    }
};

TEST(GraphicsContext, readback_invalidates_read_framebuffer_binding) {
    ReadbackGL restore;
    static int bindings;
    bindings = 0;
    glad_glBindFramebuffer = [](GLenum target, GLuint) {
        EXPECT_EQ(GL_READ_FRAMEBUFFER, target);
        ++bindings;
    };
    glad_glReadBuffer = [](GLenum) {};
    glad_glPixelStorei = [](GLenum, GLint) {};
    glad_glReadPixels = [](GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *) {};

    GraphicsOptions options;
    Context context(options);
    Framebuffer scene;
    context.bindReadFramebuffer(scene, 0);
    EXPECT_EQ(1, bindings);
    context.captureScreen(1, 1);
    EXPECT_EQ(2, bindings);
    // The next scene blit must rebind its source, not read the window because
    // the cache still claims that source was left bound before the screenshot.
    context.bindReadFramebuffer(scene, 0);
    EXPECT_EQ(3, bindings);
}

// The framebuffer bindings of a fake driver, and what the last blit read.
struct FramebufferGL {
    decltype(glad_glGenFramebuffers) gen {glad_glGenFramebuffers};
    decltype(glad_glDeleteFramebuffers) del {glad_glDeleteFramebuffers};
    decltype(glad_glBindFramebuffer) bind {glad_glBindFramebuffer};
    decltype(glad_glGetIntegerv) get {glad_glGetIntegerv};
    decltype(glad_glReadBuffer) read {glad_glReadBuffer};
    decltype(glad_glDrawBuffers) drawBuffers {glad_glDrawBuffers};
    decltype(glad_glBlitFramebuffer) blit {glad_glBlitFramebuffer};

    static GLuint drawBound;
    static GLuint readBound;
    static GLuint blitSource;
    static GLuint nextName;

    FramebufferGL() {
        drawBound = 0;
        readBound = 0;
        blitSource = 0;
        nextName = 10;
        glad_glGenFramebuffers = [](GLsizei n, GLuint *names) {
            for (GLsizei i = 0; i < n; ++i) {
                names[i] = nextName++;
            }
        };
        glad_glDeleteFramebuffers = [](GLsizei, const GLuint *) {};
        glad_glBindFramebuffer = [](GLenum target, GLuint name) {
            if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER) {
                drawBound = name;
            }
            if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER) {
                readBound = name;
            }
        };
        glad_glGetIntegerv = [](GLenum name, GLint *value) {
            *value = name == GL_DRAW_FRAMEBUFFER_BINDING   ? static_cast<GLint>(drawBound)
                     : name == GL_READ_FRAMEBUFFER_BINDING ? static_cast<GLint>(readBound)
                                                           : 0;
        };
        glad_glReadBuffer = [](GLenum) {};
        glad_glDrawBuffers = [](GLsizei, const GLenum *) {};
        glad_glBlitFramebuffer = [](GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) {
            blitSource = readBound;
        };
    }

    ~FramebufferGL() {
        glad_glGenFramebuffers = gen;
        glad_glDeleteFramebuffers = del;
        glad_glBindFramebuffer = bind;
        glad_glGetIntegerv = get;
        glad_glReadBuffer = read;
        glad_glDrawBuffers = drawBuffers;
        glad_glBlitFramebuffer = blit;
    }
};

GLuint FramebufferGL::drawBound = 0;
GLuint FramebufferGL::readBound = 0;
GLuint FramebufferGL::blitSource = 0;
GLuint FramebufferGL::nextName = 10;

// Making a render target bound it and then bound 0, behind the
// context's back. The context still took the last blit's source for bound,
// so the next blit from it read the window instead, for a frame: a flash
// whenever a screen or effect made a new target.
TEST(GraphicsContext, making_a_framebuffer_keeps_the_bindings_the_context_remembers) {
    FramebufferGL gl;
    markMainThread(); // GL objects are made on the main thread
    GraphicsOptions options;
    Context context(options);
    Framebuffer source;
    Framebuffer destination;
    source.init();
    destination.init();
    const glm::ivec4 rect {0, 0, 4, 4};
    context.blitFramebuffer(source, destination, rect, rect);
    ASSERT_EQ(source.nameGL(), FramebufferGL::blitSource);

    Framebuffer made;
    made.init();
    EXPECT_EQ(source.nameGL(), FramebufferGL::readBound);
    EXPECT_EQ(destination.nameGL(), FramebufferGL::drawBound);

    context.blitFramebuffer(source, destination, rect, rect);
    EXPECT_EQ(source.nameGL(), FramebufferGL::blitSource) << "the blit reads its source, not the window";
}
} // namespace
