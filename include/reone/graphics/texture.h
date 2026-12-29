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

#include "reone/system/types.h"

#include "attachment.h"
#include "types.h"

namespace reone {

namespace graphics {

enum class TextureType {
    TwoDim,
    TwoDimArray,
    CubeMap,
    CubeMapArray
};

class Texture : public IAttachment, public std::enable_shared_from_this<Texture>, boost::noncopyable {
public:
    enum class Filtering {
        Nearest,
        Linear,
        NearestMipmapNearest,
        LinearMipmapNearest,
        NearestMipmapLinear,
        LinearMipmapLinear
    };

    enum class Wrapping {
        Repeat,
        ClampToEdge,
        ClampToBorder
    };

    enum class Blending {
        None,
        Default,
        Additive,
        PunchThrough
    };

    enum class ProcedureType {
        Invalid,
        Cycle,
        Arturo,
        Water
    };

    struct Properties {
        Filtering minFilter {Filtering::LinearMipmapLinear};
        Filtering magFilter {Filtering::Linear};
        Wrapping wrap {Wrapping::Repeat};
        glm::vec4 borderColor {0.0f};
        float anisotropy {1.0f};
    };

    struct Features {
        Blending blending {Blending::None};
        float waterAlpha {-1.0f};
        bool cube {false};
        bool decal {false};
        /** The mean of the alpha of the pixels, where the texture's own text gives one; negative where it gives none. */
        float alphaMean {-1.0f};

        // Companion textures

        std::string envmapTexture;
        std::string bumpyShinyTexture;
        std::string bumpmapTexture;

        float bumpMapScaling {1.0f};

        // END Companion textures

        // Font

        int numChars {0};
        float fontHeight {0.0f};
        float spacingR {0.0f};
        /** The spacing below each line of text, in the font height's units. */
        float spacingB {0.0f};
        std::vector<glm::vec3> upperLeftCoords;
        std::vector<glm::vec3> lowerRightCoords;

        // END Font

        // Animation

        ProcedureType procedureType {ProcedureType::Invalid};
        int numX {1};
        int numY {1};
        /** Frames a second; a texture that cycles without one cycles at one. */
        float fps {1.0f};

        // END Animation
    };

    struct Layer {
        std::shared_ptr<ByteBuffer> pixels;

        /**
         * Levels 1 and beyond, when the file shipped them. Level i is
         * max(1, width >> i) by max(1, height >> i).
         */
        std::vector<std::shared_ptr<ByteBuffer>> mips;
    };

    Texture(std::string name,
            TextureType type,
            Properties properties) :
        _name(std::move(name)),
        _type(type),
        _properties(std::move(properties)) {
    }

    ~Texture() { deinit(); }

    void init();
    void deinit();

    void bind();
    void unbind();

    void flushGPUToCPU();

    bool is2D() const { return _type == TextureType::TwoDim; }
    bool is2DArray() const { return _type == TextureType::TwoDimArray; }
    bool isCubeMap() const { return _type == TextureType::CubeMap; }
    bool isCubeMapArray() const { return _type == TextureType::CubeMapArray; };

    bool isGrayscale() const { return _pixelFormat == PixelFormat::R8; }

    bool isTexture() const override { return true; }
    bool isRenderbuffer() const override { return false; }

    const std::string &name() const { return _name; }
    TextureType type() const { return _type; }
    int width() const { return _width; }
    int height() const { return _height; }
    std::vector<Layer> &layers() { return _layers; }
    const std::vector<Layer> &layers() const { return _layers; }
    const Features &features() const { return _features; }
    /**
     * The mean of the alpha of the pixels, from none of them showing (0) to
     * all of them solid (1): what the texture's own text gives, or else
     * what its file gives or its pixels come to.
     */
    float alphaMean() const { return _features.alphaMean >= 0.0f ? _features.alphaMean : _alphaMean; }
    void setAlphaMean(float mean) { _alphaMean = mean; }
    /** Works the mean alpha out from the pixels of every layer, where they are stored one byte a channel with alpha, or as DXT5. */
    void setAlphaMeanFromPixels();
    /**
     * The blending an image of the texture is drawn with: additive when its
     * TXI asks for it, normal otherwise.
     */
    BlendMode imageBlendMode() const {
        return _features.blending == Blending::Additive ? BlendMode::Additive : BlendMode::Normal;
    }
    /**
     * The shader features an image of the texture is drawn with: punching
     * through when its TXI asks for it, so that it is opaque where its alpha
     * is above the threshold and not drawn elsewhere.
     */
    int imageFeatureMask() const;
    PixelFormat pixelFormat() const { return _pixelFormat; }

    void setType(TextureType type) { _type = type; }
    void setFeatures(Features features) { _features = std::move(features); }
    void setPixelFormat(PixelFormat format) { _pixelFormat = format; }
    void setAnisotropy(float anisotropy);

    // Cube map frames

    /**
     * Frame \p index of a cube map that cycles through frames, the first
     * being this one; past its frames, this one.
     */
    Texture &cubeFrame(int index);
    /** The frames a cube map cycles through, this one included. */
    int numCubeFrames() const { return 1 + static_cast<int>(_cubeFrames.size()); }
    /** Sets the frames after this one of a cube map that cycles through frames, each a cube map of its own. */
    void setCubeFrames(std::vector<std::shared_ptr<Texture>> frames) { _cubeFrames = std::move(frames); }

    // END Cube map frames

    // Pixels

    void clear(int w, int h, PixelFormat format, int numLayers = 1, bool refresh = false);

    void setPixels(int w, int h, PixelFormat format, Layer layer, bool refresh = false);
    void setPixels(int w, int h, PixelFormat format, std::vector<Layer> layers, bool refresh = false);

    // END Pixels

    // OpenGL

    uint32_t nameGL() const { return _nameGL; }

    // END OpenGL

private:
    std::string _name;
    TextureType _type;
    Properties _properties;

    bool _inited {false};

    int _width {0};
    int _height {0};
    PixelFormat _pixelFormat {PixelFormat::BGR8};
    std::vector<Layer> _layers; /**< either one for 2D textures, or six for cube maps */
    Features _features;
    float _alphaMean {1.0f};
    /** A cube map's frames after this one (setCubeFrames). */
    std::vector<std::shared_ptr<Texture>> _cubeFrames;

    // OpenGL

    uint32_t _nameGL {0};

    // END OpenGL

    void configure();
    void refresh();

    void configure2D();
    void configureCubeMap();

    int refresh2D();
    void refresh2DArray();
    int refreshCubeMap();
    void refreshCubeMapArray();
    /**
     * Uploads a layer's base level and any levels it shipped, and returns how
     * many. A null layer allocates an empty base level.
     */
    int uploadLayer(uint32_t target, const Layer *layer);
    void uploadLevel(uint32_t target, int level, int width, int height, const ByteBuffer *pixels);

    uint32_t getTargetGL() const;
};

} // namespace graphics

} // namespace reone
