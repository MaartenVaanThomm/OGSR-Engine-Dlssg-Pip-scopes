// Pass "cube_upload": gamevk::Textures::uploadCube. The upload reads every face
// and mip back and compares it byte for byte; the pass checks the returned hash
// against one computed here over the mip-major bytes (level_reflection::Cube),
// for an RGBA8 chain with padded rows and faces and for a BC1 chain, next to a
// 2D image in the same set. Faults in the fixture: a swapped face changes the
// hash, and shapes a cube cannot have are rejected.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "textures.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace
{
using level_texture::Format;

struct Chain
{
    std::vector<std::vector<uint8_t>> mips; // padded, per mip
    level_texture::Image image;
    uint64_t hash = 0; // FNV-1a 64 of the tight mip-major bytes
};

// faces[f] says which pattern face f holds; rowPadding and facePadding bytes
// follow every row and face and must not reach the image.
Chain chain(uint32_t id, Format format, uint32_t edge, uint32_t faceCount, const uint32_t (&faces)[6],
    size_t rowPadding, size_t facePadding)
{
    Chain out;
    out.image.id = id;
    out.image.width = out.image.height = edge;
    out.image.format = format;
    out.hash = offscreen::hash(nullptr, 0);
    for (uint32_t mip = 0, size = edge; size; ++mip, size /= 2)
    {
        uint32_t rowBytes = 0, rows = 0;
        if (!level_texture::layout(format, size, size, rowBytes, rows))
            throw std::runtime_error("cube_upload: layout");
        const size_t rowPitch = rowBytes + rowPadding, slicePitch = rowPitch * rows + facePadding;
        std::vector<uint8_t> bytes(slicePitch * faceCount, 0xEE);
        for (uint32_t face = 0; face < faceCount; ++face)
            for (uint32_t row = 0; row < rows; ++row)
            {
                uint8_t* at = &bytes[face * slicePitch + row * rowPitch];
                for (uint32_t x = 0; x < rowBytes; ++x)
                    at[x] = static_cast<uint8_t>(faces[face] * 37 + mip * 11 + row * 5 + x);
                out.hash = offscreen::hash(at, rowBytes, out.hash);
            }
        out.mips.push_back(std::move(bytes));
        out.image.mips.push_back({size, size, out.mips.back().data(), rowPitch, slicePitch});
    }
    return out;
}

bool rejected(gamevk::Textures& textures, const level_texture::Image& image)
{
    try
    {
        textures.uploadCube(image);
    }
    catch (const std::runtime_error&)
    {
        return true;
    }
    return false;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    constexpr uint32_t order[6]{0, 1, 2, 3, 4, 5}, swapped[6]{0, 1, 3, 2, 4, 5};
    const Chain rgba = chain(0, Format::RGBA8, 16, 6, order, 12, 20);
    const Chain bc1 = chain(1, Format::BC1, 16, 6, order, 0, 0);
    const Chain flat = chain(2, Format::RGBA8, 8, 1, order, 4, 0);
    const Chain other = chain(0, Format::RGBA8, 16, 6, swapped, 12, 20);

    gamevk::Textures textures(device.physical, device.device, device.queue, device.family, 3, {});
    Chain narrow = chain(0, Format::RGBA8, 16, 6, order, 0, 0);
    narrow.image.width = 8; // not square, and no longer the chain's shape
    Chain tight = chain(0, Format::RGBA8, 16, 6, order, 0, 0);
    tight.image.mips[0].slicePitch = 0;
    const bool refused = rejected(textures, narrow.image) && rejected(textures, tight.image);

    const uint64_t rgbaHash = textures.uploadCube(rgba.image);
    const uint64_t bc1Hash = textures.uploadCube(bc1.image);
    const uint64_t flatHash = textures.upload(flat.image);
    textures.seal();

    const bool hashes = rgbaHash == rgba.hash && bc1Hash == bc1.hash && flatHash == flat.hash;
    const bool order_ = rgbaHash != other.hash;
    const bool views = textures.view(0) && textures.view(1) && textures.view(2);
    std::printf("cube_upload: rgba8=%016llx bc1=%016llx 2d=%016llx hashes %s, face order %s, bad shapes %s\n",
        static_cast<unsigned long long>(rgbaHash), static_cast<unsigned long long>(bc1Hash),
        static_cast<unsigned long long>(flatHash), hashes ? "match" : "DIFFER", order_ ? "detected" : "MISSED",
        refused ? "rejected" : "ACCEPTED");
    const uint64_t digest[3]{rgbaHash, bc1Hash, flatHash};
    return {hashes && order_ && views && refused, offscreen::hash(digest, sizeof(digest))};
}
}

HOST_PASS(cube_upload, run);
