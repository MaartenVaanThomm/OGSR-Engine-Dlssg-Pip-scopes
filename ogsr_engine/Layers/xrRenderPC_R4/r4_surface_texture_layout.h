#pragma once
// Pure CPU-only D3D11 subblock BC texture upload layout planner for R4 surface
// textures. Computes the legal 4x4-aligned parent Texture2D dimensions and
// leading mip count for block-compressed images on the armed static path,
// preserving the exact logical mip data and exposing only the original mips
// via SRV MostDetailedMip.
// Author: Gemini 4 Hydrogen (Medium) (Google Antigravity, T3 Code), 14 December 2026.

#include <cstddef>
#include <cstdint>
#include <vector>

#if __has_include("../../Include/level_texture.h")
#include "../../Include/level_texture.h"
#else
#include "level_texture.h"
#endif

namespace r4surface {

struct UploadLayoutPlan {
    uint32_t textureWidth = 0;
    uint32_t textureHeight = 0;
    uint32_t leadingMips = 0;
    uint32_t logicalMips = 0;
    uint32_t totalMips = 0;
    bool subblockPromoted = false;
};

struct LeadingMipDimensions {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t rowBytes = 0;
    uint32_t rows = 0;
};

inline bool isBlockCompressed(level_texture::Format format) {
    return level_texture::detail::formatCompressed(format);
}

inline uint32_t blockBytes(level_texture::Format format) {
    return level_texture::detail::formatBlockBytes(format);
}

// Plans the D3D11 Texture2D + SRV layout for one decoded image.
// Validates dimensions, mip count (1..16), mip chain progression, and per-mip
// layout/pitches. When allowSubblockBcPromotion is true and the format is BC
// with non-4x4-aligned top dimensions (e.g. 1x1, 2x2, 1x2, 2x1), computes
// the minimal power-of-two parent dimensions divisible by 4 in both axes and
// the corresponding leadingMips offset for SRV MostDetailedMip.
inline bool planUploadLayout(const level_texture::Image& image, bool allowSubblockBcPromotion, UploadLayoutPlan& out) {
    out = {};
    if (image.mips.empty() || image.mips.size() > 16u)
        return false;
    if (image.width == 0u || image.height == 0u ||
        image.width > level_texture::maxDimension || image.height > level_texture::maxDimension)
        return false;
    if (blockBytes(image.format) == 0u)
        return false;

    uint32_t expectedW = image.width;
    uint32_t expectedH = image.height;
    for (size_t i = 0; i < image.mips.size(); ++i) {
        const level_texture::Mip& mip = image.mips[i];
        if (mip.width != expectedW || mip.height != expectedH)
            return false;
        uint32_t rowBytes = 0u;
        uint32_t rows = 0u;
        if (!mip.data ||
            !level_texture::layout(image.format, mip.width, mip.height, rowBytes, rows) ||
            rowBytes == 0u || rows == 0u || mip.rowPitch < rowBytes ||
            static_cast<uint64_t>(mip.slicePitch) < rowBytes ||
            (rows > 1u && static_cast<uint64_t>(mip.rowPitch) >
                              (static_cast<uint64_t>(mip.slicePitch) - rowBytes) / (rows - 1u)) ||
            static_cast<uint64_t>(mip.rowPitch) > static_cast<uint64_t>(UINT32_MAX) ||
            static_cast<uint64_t>(mip.slicePitch) > static_cast<uint64_t>(UINT32_MAX))
            return false;
        if (expectedW == 1u && expectedH == 1u && i + 1u < image.mips.size())
            return false;
        expectedW = expectedW > 1u ? (expectedW >> 1u) : 1u;
        expectedH = expectedH > 1u ? (expectedH >> 1u) : 1u;
    }

    uint32_t parentW = image.width;
    uint32_t parentH = image.height;
    uint32_t leading = 0u;
    const bool bc = isBlockCompressed(image.format);
    if (bc && ((parentW % 4u) != 0u || (parentH % 4u) != 0u)) {
        if (!allowSubblockBcPromotion)
            return false;
        while ((parentW % 4u) != 0u || (parentH % 4u) != 0u) {
            if (parentW > level_texture::maxDimension / 2u ||
                parentH > level_texture::maxDimension / 2u)
                return false;
            parentW *= 2u;
            parentH *= 2u;
            ++leading;
            if (leading + image.mips.size() > 16u)
                return false;
        }
    }

    // Verify that shifting down from (parentW, parentH) by `leading` steps
    // lands on the exact logical mip 0 dimensions.
    uint32_t checkW = parentW;
    uint32_t checkH = parentH;
    for (uint32_t i = 0; i < leading; ++i) {
        checkW = checkW > 1u ? (checkW >> 1u) : 1u;
        checkH = checkH > 1u ? (checkH >> 1u) : 1u;
    }
    if (checkW != image.width || checkH != image.height)
        return false;

    out.textureWidth = parentW;
    out.textureHeight = parentH;
    out.leadingMips = leading;
    out.logicalMips = static_cast<uint32_t>(image.mips.size());
    out.totalMips = leading + out.logicalMips;
    out.subblockPromoted = leading > 0u;
    return true;
}

// Computes the dimensions and packed row layout for each extra leading mip
// [0 .. plan.leadingMips - 1] and optionally fills a tightly packed buffer
// per leading mip using the first compressed block of mip 0.
inline bool buildLeadingMipDescriptors(level_texture::Format format, const UploadLayoutPlan& plan,
                                       std::vector<LeadingMipDimensions>& outDims) {
    outDims.clear();
    if (plan.leadingMips == 0u)
        return true;
    if (!isBlockCompressed(format))
        return false;

    outDims.resize(plan.leadingMips);
    uint32_t w = plan.textureWidth;
    uint32_t h = plan.textureHeight;
    for (uint32_t i = 0; i < plan.leadingMips; ++i) {
        uint32_t rowBytes = 0u;
        uint32_t rows = 0u;
        if (!level_texture::layout(format, w, h, rowBytes, rows) || rowBytes == 0u || rows == 0u)
            return false;
        outDims[i].width = w;
        outDims[i].height = h;
        outDims[i].rowBytes = rowBytes;
        outDims[i].rows = rows;
        w = w > 1u ? (w >> 1u) : 1u;
        h = h > 1u ? (h >> 1u) : 1u;
    }
    return true;
}

inline void fillLeadingMipFromFirstBlock(const uint8_t* firstBlock, uint32_t blockSizeBytes,
                                         const LeadingMipDimensions& dims, std::vector<uint8_t>& outBytes) {
    const size_t totalBytes = static_cast<size_t>(dims.rowBytes) * static_cast<size_t>(dims.rows);
    outBytes.resize(totalBytes);
    for (size_t offset = 0; offset + blockSizeBytes <= totalBytes; offset += blockSizeBytes) {
        for (uint32_t b = 0; b < blockSizeBytes; ++b)
            outBytes[offset + b] = firstBlock[b];
    }
}

} // namespace r4surface
