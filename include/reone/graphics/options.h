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

#pragma once

#include "types.h"

namespace reone {

namespace graphics {

struct GraphicsOptions {
    int width {1024};
    int height {768};
    int winScale {100};
    bool fullscreen {false};
    /**
     * The refresh rate of the display mode fullscreen takes, at width by
     * height; none keeps the desktop's mode.
     */
    int refreshRate {0};
    /** Hide the presentation window while retaining a renderable surface. */
    bool headless {false};
    /** Draw 3D scene content: the world and scene-backed GUI panels. */
    bool sceneRender {true};
    /**
     * Draw the world at the window's pixels, which a high-density display, or
     * fullscreen on a larger desktop, has more of than width by height; off,
     * the world is drawn at width by height and stretched to them.
     */
    bool worldFullResolution {false};
    /**
     * Stretch the screen to the window's shape where the two differ; off,
     * the screen keeps its shape, as large as fits and centred between black
     * bars.
     */
    bool stretch {false};
    /**
     * Show the game's cursor as the system's own cursor, which the system
     * moves with the mouse however long a frame takes; off, as by default,
     * the game draws it at the end of each frame. A pointer larger than 256
     * pixels a side is drawn by the game either way.
     */
    bool systemCursor {false};
    bool vsync {true};
    /** Ask for a debug context and log what the driver reports through KHR_debug. */
    bool debugOutput {false};
    bool grass {true};
    /**
     * Draw the shadow of the selected shadow light, or none at all.
     *
     * Off means the scene has no shadow light for the frame: no shadow pass
     * runs and no shadow term reaches the uniforms, rather than a pass that
     * renders and resolves to nothing. It exists so a comparison against
     * another build can exclude a subsystem whose two implementations are
     * known to differ, and it must therefore mean the same thing in both
     * builds - a switch that disables slightly different work on each side
     * measures itself.
     */
    bool shadows {true};
    /** A shadow's edge is filtered over neighbouring samples of the shadow map, rather than taken from one. */
    bool softShadows {true};
    /** Admit emitter particles, or leave them out of the frame entirely. */
    bool particles {true};
    bool pbr {false};
    bool ssao {false};
    bool ssr {false};
    bool fxaa {true};
    bool sharpen {true};
    /**
     * Each colour channel of the finished frame is raised to this power; 1
     * leaves the frame as drawn, less brightens it and more darkens it.
     */
    float gamma {1.0f};
    TextureQuality textureQuality {TextureQuality::High};
    int shadowResolution {2048};
    int anisotropicFiltering {2};
    float drawDistance {kDefaultObjectDrawDistance};
    float guiScale {1.0f};
    float guiTextScale {0.5f};
    float guiDialogTextScale {0.6f};
    float guiBorderScale {1.0f};
    float guiListScale {0.5f};
    /**
     * The pointer's size: at 1 it is its image's size on an 800x600 screen,
     * growing with the screen and the GUI scale as the HUD does; by default
     * half that. Above zero and at most 8.
     */
    float cursorScale {0.5f};
};

} // namespace graphics

} // namespace reone
