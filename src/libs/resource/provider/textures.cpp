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

#include "reone/resource/provider/textures.h"

#include "reone/graphics/format/curreader.h"
#include "reone/graphics/format/tgareader.h"
#include "reone/graphics/format/tpcreader.h"
#include "reone/graphics/format/txireader.h"
#include "reone/graphics/options.h"
#include "reone/graphics/texture.h"
#include "reone/graphics/textureutil.h"
#include "reone/graphics/types.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/endofstream.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/profilezone.h"
#include "reone/system/stream/memoryinput.h"
#include "reone/system/threadutil.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

void Textures::init() {
}

void Textures::clear() {
    _cache.clear();
}

std::shared_ptr<Texture> Textures::get(const std::string &resRef, TextureUsage usage) {
    if (resRef.empty()) {
        return nullptr;
    }
    const auto lcResRef = boost::to_lower_copy(resRef);
    return _cache.get({lcResRef, usage}, [this, &lcResRef, usage](ResourceReads &reads) {
        return doGet(lcResRef, usage, reads);
    }).value;
}

// The features the TXI in a texture's TPC gives; none without a TPC or a
// TXI in it.
static std::optional<Texture::Features> tpcFeatures(IResources &resources, const std::string &resRef, TextureUsage usage, ResourceReads &reads) {
    auto tpcRes = reads.find(resources, ResourceId(resRef, ResType::Tpc));
    if (!tpcRes) {
        return std::nullopt;
    }
    auto tpc = MemoryInputStream(tpcRes->data);
    auto tpcReader = TpcReader(tpc, resRef, usage);
    tpcReader.loadTxi();
    if (tpcReader.txiData().empty()) {
        return std::nullopt;
    }
    return tpcReader.features();
}

// The kind of source a texture's format is found in, in the order a texture
// is looked for: a replacement set while running, then loose files, then
// resource images, then encapsulated archives of either class, and last the
// KEY's BIFs. A source the lookup places in one of those groups is ranked by
// its group; one placed in none, by what it reads from, resources held in
// memory with loose files and the executable last.
static int sourceKindOrder(const ResourceSourceRef &source) {
    if (source.form == ResourceSourceForm::Replacement) {
        return 0;
    }
    if (source.bucket) {
        switch (*source.bucket) {
        case ResourceSourceBucket::LooseDirectory:
            return 1;
        case ResourceSourceBucket::ResourceImage:
            return 2;
        case ResourceSourceBucket::EncapsulatedClass1:
        case ResourceSourceBucket::EncapsulatedClass2:
            return 3;
        case ResourceSourceBucket::KeyBif:
            return 4;
        }
    }
    switch (source.form) {
    case ResourceSourceForm::Folder:
    case ResourceSourceForm::Memory:
        return 1;
    case ResourceSourceForm::Rim:
        return 2;
    case ResourceSourceForm::Erf:
        return 3;
    default:
        return 4;
    }
}

// A texture found as both a TGA and a TPC takes the one found in the kind of
// source looked in first; within one kind, the TPC.
static bool takesTga(const std::optional<ResourceSourceRef> &tga, const std::optional<ResourceSourceRef> &tpc) {
    return tga && (!tpc || sourceKindOrder(*tga) < sourceKindOrder(*tpc));
}

// A file that ends before its pixels do, or holds pixels in a form not
// read, gives no texture, and says why.
static void warnUnreadable(const std::string &resRef, const std::string &reason) {
    warn("Texture " + reason + ": " + resRef, LogChannel::Resources);
}

// Whether a texture's reader read it; when it could not, the log says why.
template <class Reader>
static bool loadReader(Reader &reader, const std::string &resRef) {
    try {
        reader.load();
    } catch (const EndOfStreamException &) {
        warnUnreadable(resRef, "cut off");
        return false;
    } catch (const ValidationException &e) {
        warnUnreadable(resRef, std::string("unreadable (") + e.what() + ")");
        return false;
    }
    return true;
}

// A TGA read as a texture, with the features of the TXI found for it or,
// without one, of the TXI in its TPC; none without a TGA, or for one that
// cannot be read.
static std::shared_ptr<Texture> readTga(IResources &resources, const std::string &resRef, TextureUsage usage,
                                        std::optional<Texture::Features> features, ResourceReads &reads) {
    auto tgaRes = reads.find(resources, ResourceId(resRef, ResType::Tga));
    if (!tgaRes) {
        return nullptr;
    }
    // A TGA without a TXI of its own, as one in the override over a texture
    // pack's TPC, takes the TXI that TPC holds.
    if (!features) {
        features = tpcFeatures(resources, resRef, usage, reads);
    }
    auto tga = MemoryInputStream(tgaRes->data);
    const bool cube = features && features->cube;
    auto tgaReader = TgaReader(tga, resRef, usage, cube, cube ? glm::ivec2(features->numX, features->numY) : glm::ivec2(1));
    if (!loadReader(tgaReader, resRef)) {
        return nullptr;
    }
    auto texture = tgaReader.texture();
    if (features) {
        texture->setFeatures(*features);
        // A TGA holds a grid of frames as one image, which becomes frames
        // whenever the grid holds more than one; a cube map's faces are not
        // frames.
        if ((features->numX > 1 || features->numY > 1) && texture->layers().size() == 1) {
            convertGridTextureToArray(*texture, features->numX, features->numY);
        }
    }
    return texture;
}

// A TPC read as a texture, with the features of the TXI found for it in place
// of its own; none without a TPC, or for one that cannot be read.
static std::shared_ptr<Texture> readTpc(IResources &resources, const std::string &resRef, TextureUsage usage,
                                        const std::optional<Texture::Features> &features, ResourceReads &reads) {
    auto tpcRes = reads.find(resources, ResourceId(resRef, ResType::Tpc));
    if (!tpcRes) {
        return nullptr;
    }
    auto tpc = MemoryInputStream(tpcRes->data);
    auto tpcReader = TpcReader(tpc, resRef, usage, features ? std::make_optional(features->cube) : std::nullopt);
    if (!loadReader(tpcReader, resRef)) {
        return nullptr;
    }
    auto texture = tpcReader.texture();
    if (texture && features) {
        texture->setFeatures(*features);
    }
    return texture;
}

// Whether a texture is drawn as one image where it is used, as a lightmap,
// an environment map, a bump map of colour and a sprite are; a grayscale
// bump map is drawn from its frames.
static bool isDrawnAsOneImage(TextureUsage usage, const Texture &texture) {
    return usage == TextureUsage::Lightmap ||
           usage == TextureUsage::EnvironmentMap ||
           usage == TextureUsage::Sprite ||
           (usage == TextureUsage::BumpMap && !texture.isGrayscale());
}

std::shared_ptr<Texture> Textures::doGet(const std::string &resRef, TextureUsage usage, ResourceReads &reads) {
    R_PROFILE_ZONE("read texture");
    R_PROFILE_ZONE_NAME(resRef);
    std::optional<Texture::Features> features;
    const auto tgaSource = reads.locate(_resources, ResourceId(resRef, ResType::Tga));
    const auto tpcSource = reads.locate(_resources, ResourceId(resRef, ResType::Tpc));
    const bool tgaFirst = takesTga(tgaSource, tpcSource);

    auto txiRes = reads.find(_resources, ResourceId(resRef, ResType::Txi));
    if (txiRes) {
        auto txi = MemoryInputStream(txiRes->data);
        auto txiReader = TxiReader();
        txiReader.load(txi);
        features = txiReader.features();
    }

    // The format taken first is read, and the other when it gives no
    // texture: a TPC that cannot be read leaves its TGA to be read in its
    // place. A file that cannot be read says so as it is read. So does one
    // whose source cannot give its bytes, and the other format is read in
    // its place the same way: the two are formats of one texture, and either
    // source still answers only for its own format. What the original games
    // do with a damaged texture file has not been observed.
    std::shared_ptr<Texture> texture;
    if (tgaFirst) {
        texture = readTga(_resources, resRef, usage, features, reads);
        if (!texture) {
            texture = readTpc(_resources, resRef, usage, features, reads);
        }
    } else {
        texture = readTpc(_resources, resRef, usage, features, reads);
        if (!texture) {
            texture = readTga(_resources, resRef, usage, features, reads);
        }
    }

    if (texture) {
        // A lightmap, an environment map, a bump map of colour and a sprite
        // are drawn as one image, so one made of frames is kept as its first
        // frame.
        if (texture->is2DArray() && isDrawnAsOneImage(usage, *texture)) {
            keepFirstFrame(*texture);
        }
        // A cube map shows its frames after the first only while it cycles
        // through them.
        if (texture->isCubeMap() && texture->features().procedureType != Texture::ProcedureType::Cycle) {
            texture->setCubeFrames({});
        }
        // A grayscale bump map is drawn from a texture of frames, as one
        // that cycles is, so one of a single image is made a texture of that
        // one frame.
        if (usage == TextureUsage::BumpMap && texture->is2D() && texture->isGrayscale()) {
            texture->setType(TextureType::TwoDimArray);
        }
        float anisotropy = std::max(1.0f, exp2f(_options.anisotropicFiltering));
        texture->setAnisotropy(anisotropy);
        texture->init();
    } else if (!tgaSource && !tpcSource) {
        warn("Texture not found: " + resRef, LogChannel::Resources);
    }

    return texture;
}

} // namespace resource

} // namespace reone
