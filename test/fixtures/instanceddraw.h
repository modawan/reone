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

#pragma once

#include <gmock/gmock.h>

#include "reone/graphics/meshregistry.h"
#include "reone/graphics/shaderprogram.h"
#include "reone/graphics/statistic.h"
#include "reone/system/threadutil.h"

#include "gl.h"
#include "graphics.h"

namespace reone {

namespace graphics {

/** What a draw of many instances of one of the registry's meshes is handed, and what it gives the uniforms and the driver. */
struct InstancedDraw {
    VertexSetupGL gl;
    ::testing::NiceMock<MockContext> context;
    ::testing::NiceMock<MockShaderRegistry> shaders;
    ::testing::NiceMock<MockUniforms> uniforms;
    Statistic statistic;
    MeshRegistry meshes {statistic};
    ShaderProgram program {{}};
    LocalUniforms locals;

    /** For a draw with the program named \p programId. */
    explicit InstancedDraw(const std::string &programId) {
        markMainThread();
        meshes.init();
        // What another draw left.
        locals.featureMask = -1;
        ON_CALL(context, withFaceCullMode(::testing::_, ::testing::_)).WillByDefault(::testing::InvokeArgument<1>());
        ON_CALL(shaders, get(programId)).WillByDefault(::testing::ReturnRef(program));
        ON_CALL(uniforms, setLocals(::testing::_)).WillByDefault(::testing::Invoke([this](auto block) { block(locals); }));
    }
};

} // namespace graphics

} // namespace reone
