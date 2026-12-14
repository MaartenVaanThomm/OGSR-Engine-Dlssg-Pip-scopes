#include "mini_test.h"

#include "../ogsr_engine/Layers/xrRenderPC_R4/r4_surface_texture_layout.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

// N71StaticHook3 CPU-only portable tests for D3D11 subblock BC layout planning
// and invalid-case rejection in r4_surface_texture_layout.h.
// Author: Gemini 4 Hydrogen (Medium) (Google Antigravity, T3 Code), 14 December 2026.

namespace
{

using level_texture::Format;
using level_texture::Image;
using level_texture::Mip;

TEST(R4SurfaceLayout, Bc1_1x1_ArmedPromotesTo4x4)
{
    const std::array<uint8_t, 8> block = {0x11, 0x22, 0x33, 0x44, 0xaa, 0xbb, 0xcc, 0xdd};
    Image img;
    img.id = 414;
    img.width = 1;
    img.height = 1;
    img.format = Format::BC1;
    img.mips.push_back(Mip{1, 1, block.data(), 8, 8});

    r4surface::UploadLayoutPlan plan{};
    CHECK(r4surface::planUploadLayout(img, true, plan));
    CHECK(plan.subblockPromoted);
    CHECK_EQ(plan.textureWidth, 4u);
    CHECK_EQ(plan.textureHeight, 4u);
    CHECK_EQ(plan.leadingMips, 2u);
    CHECK_EQ(plan.logicalMips, 1u);
    CHECK_EQ(plan.totalMips, 3u);

    std::vector<r4surface::LeadingMipDimensions> leading;
    CHECK(r4surface::buildLeadingMipDescriptors(img.format, plan, leading));
    CHECK_EQ(leading.size(), size_t(2));
    CHECK_EQ(leading[0].width, 4u);
    CHECK_EQ(leading[0].height, 4u);
    CHECK_EQ(leading[0].rowBytes, 8u);
    CHECK_EQ(leading[0].rows, 1u);
    CHECK_EQ(leading[1].width, 2u);
    CHECK_EQ(leading[1].height, 2u);
    CHECK_EQ(leading[1].rowBytes, 8u);
    CHECK_EQ(leading[1].rows, 1u);

    std::vector<uint8_t> buf;
    r4surface::fillLeadingMipFromFirstBlock(block.data(), r4surface::blockBytes(img.format), leading[0], buf);
    CHECK_EQ(buf.size(), size_t(8));
    CHECK(std::memcmp(buf.data(), block.data(), 8) == 0);
}

TEST(R4SurfaceLayout, Bc3_2x2_TwoMips_ArmedPromotesTo4x4)
{
    const std::array<uint8_t, 16> mip0 = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    const std::array<uint8_t, 16> mip1 = {16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
    Image img;
    img.id = 10;
    img.width = 2;
    img.height = 2;
    img.format = Format::BC3;
    img.mips.push_back(Mip{2, 2, mip0.data(), 16, 16});
    img.mips.push_back(Mip{1, 1, mip1.data(), 16, 16});

    r4surface::UploadLayoutPlan plan{};
    CHECK(r4surface::planUploadLayout(img, true, plan));
    CHECK(plan.subblockPromoted);
    CHECK_EQ(plan.textureWidth, 4u);
    CHECK_EQ(plan.textureHeight, 4u);
    CHECK_EQ(plan.leadingMips, 1u);
    CHECK_EQ(plan.logicalMips, 2u);
    CHECK_EQ(plan.totalMips, 3u);
}

TEST(R4SurfaceLayout, Bc1_1x2_And_2x4_Shapes)
{
    const std::array<uint8_t, 8> blk = {0, 1, 2, 3, 4, 5, 6, 7};
    {
        Image img;
        img.width = 1;
        img.height = 2;
        img.format = Format::BC1;
        img.mips.push_back(Mip{1, 2, blk.data(), 8, 8});
        r4surface::UploadLayoutPlan plan{};
        CHECK(r4surface::planUploadLayout(img, true, plan));
        CHECK_EQ(plan.textureWidth, 4u);
        CHECK_EQ(plan.textureHeight, 8u);
        CHECK_EQ(plan.leadingMips, 2u);
        CHECK_EQ(plan.totalMips, 3u);

        std::vector<r4surface::LeadingMipDimensions> leading;
        CHECK(r4surface::buildLeadingMipDescriptors(img.format, plan, leading));
        CHECK_EQ(leading[0].width, 4u);
        CHECK_EQ(leading[0].height, 8u);
        CHECK_EQ(leading[0].rowBytes, 8u);
        CHECK_EQ(leading[0].rows, 2u);

        std::vector<uint8_t> buf;
        r4surface::fillLeadingMipFromFirstBlock(blk.data(), r4surface::blockBytes(img.format), leading[0], buf);
        CHECK_EQ(buf.size(), size_t(16));
        CHECK(std::memcmp(buf.data(), blk.data(), 8) == 0);
        CHECK(std::memcmp(buf.data() + 8, blk.data(), 8) == 0);
    }
    {
        Image img;
        img.width = 2;
        img.height = 4;
        img.format = Format::BC1;
        img.mips.push_back(Mip{2, 4, blk.data(), 8, 8});
        r4surface::UploadLayoutPlan plan{};
        CHECK(r4surface::planUploadLayout(img, true, plan));
        CHECK_EQ(plan.textureWidth, 4u);
        CHECK_EQ(plan.textureHeight, 8u);
        CHECK_EQ(plan.leadingMips, 1u);
        CHECK_EQ(plan.totalMips, 2u);
    }
}

TEST(R4SurfaceLayout, UnarmedRejectsSubblockBcAndAllowsLegal)
{
    const std::array<uint8_t, 8> blk = {0, 1, 2, 3, 4, 5, 6, 7};
    Image sub;
    sub.width = 1;
    sub.height = 1;
    sub.format = Format::BC1;
    sub.mips.push_back(Mip{1, 1, blk.data(), 8, 8});

    r4surface::UploadLayoutPlan plan{};
    CHECK(!r4surface::planUploadLayout(sub, false, plan));

    Image legal;
    legal.width = 4;
    legal.height = 4;
    legal.format = Format::BC1;
    legal.mips.push_back(Mip{4, 4, blk.data(), 8, 8});
    CHECK(r4surface::planUploadLayout(legal, false, plan));
    CHECK(!plan.subblockPromoted);
    CHECK_EQ(plan.leadingMips, 0u);
    CHECK_EQ(plan.textureWidth, 4u);
    CHECK_EQ(plan.textureHeight, 4u);
}

TEST(R4SurfaceLayout, NonBc_1x1_NeverPromoted)
{
    const std::array<uint8_t, 4> px = {255, 128, 64, 255};
    Image img;
    img.width = 1;
    img.height = 1;
    img.format = Format::BGRA8;
    img.mips.push_back(Mip{1, 1, px.data(), 4, 4});

    r4surface::UploadLayoutPlan plan{};
    CHECK(r4surface::planUploadLayout(img, true, plan));
    CHECK(!plan.subblockPromoted);
    CHECK_EQ(plan.leadingMips, 0u);
    CHECK_EQ(plan.textureWidth, 1u);
    CHECK_EQ(plan.textureHeight, 1u);
    CHECK_EQ(plan.logicalMips, 1u);
    CHECK_EQ(plan.totalMips, 1u);
}

TEST(R4SurfaceLayout, RejectsInvalidInputs)
{
    const std::array<uint8_t, 16> data = {};
    r4surface::UploadLayoutPlan plan{};

    Image empty{0, 4, 4, Format::BC1, {}};
    CHECK(!r4surface::planUploadLayout(empty, true, plan));

    Image zeroW{0, 0, 4, Format::BC1, {Mip{0, 4, data.data(), 8, 8}}};
    CHECK(!r4surface::planUploadLayout(zeroW, true, plan));

    Image badFmt{0, 4, 4, Format::Invalid, {Mip{4, 4, data.data(), 16, 16}}};
    CHECK(!r4surface::planUploadLayout(badFmt, true, plan));

    Image nullData{0, 4, 4, Format::BC1, {Mip{4, 4, nullptr, 8, 8}}};
    CHECK(!r4surface::planUploadLayout(nullData, true, plan));

    Image badPitch{0, 4, 4, Format::BC1, {Mip{4, 4, data.data(), 4, 8}}};
    CHECK(!r4surface::planUploadLayout(badPitch, true, plan));

    Image badSlice{0, 8, 8, Format::BC1, {Mip{8, 8, data.data(), 16, 16}}};
    CHECK(!r4surface::planUploadLayout(badSlice, true, plan));

    Image badChain{0, 4, 4, Format::BC1, {Mip{4, 4, data.data(), 8, 8}, Mip{4, 4, data.data(), 8, 8}}};
    CHECK(!r4surface::planUploadLayout(badChain, true, plan));

    Image tooMany;
    tooMany.width = 1;
    tooMany.height = 1;
    tooMany.format = Format::BC1;
    for (int i = 0; i < 15; ++i)
        tooMany.mips.push_back(Mip{1, 1, data.data(), 8, 8});
    CHECK(!r4surface::planUploadLayout(tooMany, true, plan));
}

} // namespace
