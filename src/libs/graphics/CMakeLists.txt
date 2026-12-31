# Copyright (c) 2020-2023 The reone project contributors

# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.

set(GRAPHICS_INCLUDE_DIR ${REONE_INCLUDE_DIR}/reone/graphics)
set(GRAPHICS_SOURCE_DIR ${CMAKE_SOURCE_DIR}/src/libs/graphics)
set(GLAD_INCLUDE_DIR ${CMAKE_SOURCE_DIR}/extern/glad/include)

set(GRAPHICS_HEADERS
    ${GRAPHICS_INCLUDE_DIR}/aabb.h
    ${GRAPHICS_INCLUDE_DIR}/animation.h
    ${GRAPHICS_INCLUDE_DIR}/animationtree.h
    ${GRAPHICS_INCLUDE_DIR}/attachment.h
    ${GRAPHICS_INCLUDE_DIR}/barycentricutil.h
    ${GRAPHICS_INCLUDE_DIR}/camera.h
    ${GRAPHICS_INCLUDE_DIR}/camera/orthographic.h
    ${GRAPHICS_INCLUDE_DIR}/camera/perspective.h
    ${GRAPHICS_INCLUDE_DIR}/context.h
    ${GRAPHICS_INCLUDE_DIR}/cursor.h
    ${GRAPHICS_INCLUDE_DIR}/di/module.h
    ${GRAPHICS_INCLUDE_DIR}/di/services.h
    ${GRAPHICS_INCLUDE_DIR}/dxtutil.h
    ${GRAPHICS_INCLUDE_DIR}/font.h
    ${GRAPHICS_INCLUDE_DIR}/format/bwmreader.h
    ${GRAPHICS_INCLUDE_DIR}/format/curreader.h
    ${GRAPHICS_INCLUDE_DIR}/format/lipreader.h
    ${GRAPHICS_INCLUDE_DIR}/format/lipwriter.h
    ${GRAPHICS_INCLUDE_DIR}/format/mdlmdxreader.h
    ${GRAPHICS_INCLUDE_DIR}/format/tgareader.h
    ${GRAPHICS_INCLUDE_DIR}/format/tgawriter.h
    ${GRAPHICS_INCLUDE_DIR}/format/tpcreader.h
    ${GRAPHICS_INCLUDE_DIR}/format/txireader.h
    ${GRAPHICS_INCLUDE_DIR}/framebuffer.h
    ${GRAPHICS_INCLUDE_DIR}/grass.h
    ${GRAPHICS_INCLUDE_DIR}/imagequad.h
    ${GRAPHICS_INCLUDE_DIR}/keyframetrack.h
    ${GRAPHICS_INCLUDE_DIR}/lipanimation.h
    ${GRAPHICS_INCLUDE_DIR}/material.h
    ${GRAPHICS_INCLUDE_DIR}/mesh.h
    ${GRAPHICS_INCLUDE_DIR}/meshregistry.h
    ${GRAPHICS_INCLUDE_DIR}/model.h
    ${GRAPHICS_INCLUDE_DIR}/modelnode.h
    ${GRAPHICS_INCLUDE_DIR}/options.h
    ${GRAPHICS_INCLUDE_DIR}/pbrtextures.h
    ${GRAPHICS_INCLUDE_DIR}/particles.h
    ${GRAPHICS_INCLUDE_DIR}/pixelutil.h
    ${GRAPHICS_INCLUDE_DIR}/renderbuffer.h
    ${GRAPHICS_INCLUDE_DIR}/shader.h
    ${GRAPHICS_INCLUDE_DIR}/shaderprogram.h
    ${GRAPHICS_INCLUDE_DIR}/shaderregistry.h
    ${GRAPHICS_INCLUDE_DIR}/statistic.h
    ${GRAPHICS_INCLUDE_DIR}/surfaceset.h
    ${GRAPHICS_INCLUDE_DIR}/texture.h
    ${GRAPHICS_INCLUDE_DIR}/textureregistry.h
    ${GRAPHICS_INCLUDE_DIR}/textureutil.h
    ${GRAPHICS_INCLUDE_DIR}/textutil.h
    ${GRAPHICS_INCLUDE_DIR}/triangleutil.h
    ${GRAPHICS_INCLUDE_DIR}/types.h
    ${GRAPHICS_INCLUDE_DIR}/uniformbuffer.h
    ${GRAPHICS_INCLUDE_DIR}/uniforms.h
    ${GRAPHICS_INCLUDE_DIR}/visualrandom.h
    ${GRAPHICS_INCLUDE_DIR}/walkmesh.h
    ${GRAPHICS_INCLUDE_DIR}/window.h)

set(GRAPHICS_SOURCES
    ${CMAKE_SOURCE_DIR}/extern/glad/src/gl.c
    ${GRAPHICS_SOURCE_DIR}/aabb.cpp
    ${GRAPHICS_SOURCE_DIR}/animation.cpp
    ${GRAPHICS_SOURCE_DIR}/animationtree.cpp
    ${GRAPHICS_SOURCE_DIR}/camera.cpp
    ${GRAPHICS_SOURCE_DIR}/context.cpp
    ${GRAPHICS_SOURCE_DIR}/cursor.cpp
    ${GRAPHICS_SOURCE_DIR}/di/module.cpp
    ${GRAPHICS_SOURCE_DIR}/dxtutil.cpp
    ${GRAPHICS_SOURCE_DIR}/font.cpp
    ${GRAPHICS_SOURCE_DIR}/format/bwmreader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/curreader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/lipreader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/lipwriter.cpp
    ${GRAPHICS_SOURCE_DIR}/format/mdlmdxreader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/tgareader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/tgawriter.cpp
    ${GRAPHICS_SOURCE_DIR}/format/tpcreader.cpp
    ${GRAPHICS_SOURCE_DIR}/format/txireader.cpp
    ${GRAPHICS_SOURCE_DIR}/framebuffer.cpp
    ${GRAPHICS_SOURCE_DIR}/grass.cpp
    ${GRAPHICS_SOURCE_DIR}/imagequad.cpp
    ${GRAPHICS_SOURCE_DIR}/lipanimation.cpp
    ${GRAPHICS_SOURCE_DIR}/material.cpp
    ${GRAPHICS_SOURCE_DIR}/mesh.cpp
    ${GRAPHICS_SOURCE_DIR}/meshregistry.cpp
    ${GRAPHICS_SOURCE_DIR}/model.cpp
    ${GRAPHICS_SOURCE_DIR}/modelnode.cpp
    ${GRAPHICS_SOURCE_DIR}/pbrtextures.cpp
    ${GRAPHICS_SOURCE_DIR}/particles.cpp
    ${GRAPHICS_SOURCE_DIR}/pixelutil.cpp
    ${GRAPHICS_SOURCE_DIR}/renderbuffer.cpp
    ${GRAPHICS_SOURCE_DIR}/shader.cpp
    ${GRAPHICS_SOURCE_DIR}/shaderprogram.cpp
    ${GRAPHICS_SOURCE_DIR}/texture.cpp
    ${GRAPHICS_SOURCE_DIR}/textureregistry.cpp
    ${GRAPHICS_SOURCE_DIR}/textureutil.cpp
    ${GRAPHICS_SOURCE_DIR}/textutil.cpp
    ${GRAPHICS_SOURCE_DIR}/uniformbuffer.cpp
    ${GRAPHICS_SOURCE_DIR}/uniforms.cpp
    ${GRAPHICS_SOURCE_DIR}/walkmesh.cpp
    ${GRAPHICS_SOURCE_DIR}/window.cpp)

add_library(graphics STATIC ${GRAPHICS_HEADERS} ${GRAPHICS_SOURCES} ${CLANG_FORMAT_PATH})
set_target_properties(graphics PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}$<$<CONFIG:Debug>:/debug>/lib)
set_target_properties(graphics PROPERTIES DEBUG_POSTFIX "d")
set_source_files_properties(${CMAKE_SOURCE_DIR}/extern/glad/src/gl.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(graphics PRIVATE ${CMAKE_SOURCE_DIR}/src/pch.h)
target_include_directories(graphics PRIVATE ${GLAD_INCLUDE_DIR})
target_link_libraries(graphics PRIVATE ${OPENGL_LIBRARIES} ${CMAKE_DL_LIBS})

if(MSVC)
    target_link_libraries(graphics PRIVATE SDL3::SDL3)
else()
    target_link_libraries(graphics PRIVATE ${SDL3_LIBRARIES} ${SDL3_LDFLAGS})
endif()
