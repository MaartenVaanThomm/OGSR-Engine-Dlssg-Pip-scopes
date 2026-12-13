#include "mini_test.h"

#include "../ogsr_engine/Include/level_texture.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace
{
using level_texture::Format;
using level_texture::Image;
using level_texture::Mip;
using level_texture::layout;
using level_texture::inspect;
using level_texture::formatName;

constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

// Independent FNV-1a64 reference implementation over a byte sequence.
uint64_t RefFnv1a64(const uint8_t* data, size_t len)
{
    uint64_t h = kFnvOffsetBasis;
    for (size_t i = 0; i < len; ++i)
    {
        h ^= data[i];
        h *= kFnvPrime;
    }
    return h;
}

// Independent FNV-1a64 over concatenated active row bytes of all mips (rowPitch * rows per mip).
uint64_t RefImageHash(const Image& img)
{
    uint64_t h = kFnvOffsetBasis;
    for (const Mip& mip : img.mips)
    {
        if (!mip.data)
            continue;
        uint32_t rowBytes = 0, rows = 0;
        if (!layout(img.format, mip.width, mip.height, rowBytes, rows))
            continue;
        for (uint32_t y = 0; y < rows; ++y)
        {
            const uint8_t* rowPtr = mip.data + static_cast<size_t>(y) * mip.rowPitch;
            for (uint32_t x = 0; x < rowBytes; ++x)
            {
                h ^= rowPtr[x];
                h *= kFnvPrime;
            }
        }
    }
    return h;
}

Image MakeImage(uint32_t id, uint32_t w, uint32_t h, Format fmt, std::vector<Mip>&& mips)
{
    Image img{};
    img.id = id;
    img.width = w;
    img.height = h;
    img.format = fmt;
    img.mips = std::move(mips);
    return img;
}

Mip MakeMip(uint32_t w, uint32_t h, const uint8_t* data, size_t rowPitch, size_t slicePitch)
{
    Mip m{};
    m.width = w;
    m.height = h;
    m.data = data;
    m.rowPitch = rowPitch;
    m.slicePitch = slicePitch;
    return m;
}

// ---------------------------------------------------------------------------
// layout() tests
// ---------------------------------------------------------------------------

TEST(LevelTexture, LayoutBc1BlockSizes)
{
    uint32_t rowBytes = 0, rows = 0;

    // 4x4 block -> 1 block row, 8 bytes per block row
    CHECK(layout(Format::BC1, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 1u);

    // 5x5 -> 2x2 blocks
    CHECK(layout(Format::BC1, 5, 5, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 2u);

    // 1x1 -> 1x1 block
    CHECK(layout(Format::BC1, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 1u);

    // 17x1 -> 5 blocks wide
    CHECK(layout(Format::BC1, 17, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 40u);
    CHECK_EQ(rows, 1u);

    // 1x17 -> 5 blocks tall
    CHECK(layout(Format::BC1, 1, 17, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 5u);
}

TEST(LevelTexture, LayoutBc2Bc3BlockSizes)
{
    uint32_t rowBytes = 0, rows = 0;

    // BC2/BC3: 16 bytes per 4x4 block
    CHECK(layout(Format::BC2, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BC3, 8, 8, rowBytes, rows));
    CHECK_EQ(rowBytes, 32u);
    CHECK_EQ(rows, 2u);

    CHECK(layout(Format::BC2_SRGB, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);
}

TEST(LevelTexture, LayoutBc4Bc5BlockSizes)
{
    uint32_t rowBytes = 0, rows = 0;

    // BC4: 8 bytes per block
    CHECK(layout(Format::BC4, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BC4_SNORM, 8, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);

    // BC5: 16 bytes per block
    CHECK(layout(Format::BC5, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BC5_SNORM, 4, 8, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 2u);
}

TEST(LevelTexture, LayoutBc6HBc7BlockSizes)
{
    uint32_t rowBytes = 0, rows = 0;

    // BC6H/BC7: 16 bytes per block
    CHECK(layout(Format::BC6H_UF16, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BC6H_SF16, 8, 8, rowBytes, rows));
    CHECK_EQ(rowBytes, 32u);
    CHECK_EQ(rows, 2u);

    CHECK(layout(Format::BC7, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BC7_SRGB, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 1u);
}

TEST(LevelTexture, LayoutLinearFormats)
{
    uint32_t rowBytes = 0, rows = 0;

    // RGBA8: 4 bytes per pixel
    CHECK(layout(Format::RGBA8, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 4u);

    CHECK(layout(Format::RGBA8_SRGB, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 4u);
    CHECK_EQ(rows, 1u);

    CHECK(layout(Format::BGRA8, 5, 3, rowBytes, rows));
    CHECK_EQ(rowBytes, 20u);
    CHECK_EQ(rows, 3u);

    CHECK(layout(Format::BGRA8_SRGB, 0, 10, rowBytes, rows)); // zero width handled below
}

TEST(LevelTexture, LayoutBgrxAndSingleChannel)
{
    uint32_t rowBytes = 0, rows = 0;

    // BGRX8: 4 bytes per pixel (X ignored but occupies space)
    CHECK(layout(Format::BGRX8, 3, 2, rowBytes, rows));
    CHECK_EQ(rowBytes, 12u);
    CHECK_EQ(rows, 2u);

    CHECK(layout(Format::BGRX8_SRGB, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 4u);
    CHECK_EQ(rows, 1u);

    // R8: 1 byte per pixel
    CHECK(layout(Format::R8, 8, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 4u);

    // RG8: 2 bytes per pixel
    CHECK(layout(Format::RG8, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 8u);
    CHECK_EQ(rows, 4u);

    // A8: 1 byte per pixel
    CHECK(layout(Format::A8, 1, 1, rowBytes, rows));
    CHECK_EQ(rowBytes, 1u);
    CHECK_EQ(rows, 1u);

    // RGBA16F: 8 bytes per pixel
    CHECK(layout(Format::RGBA16F, 2, 2, rowBytes, rows));
    CHECK_EQ(rowBytes, 16u);
    CHECK_EQ(rows, 2u);
}

TEST(LevelTexture, LayoutInvalidFormatReturnsFalse)
{
    uint32_t rowBytes = 0, rows = 0;
    CHECK(!layout(Format::Invalid, 4, 4, rowBytes, rows));
    CHECK_EQ(rowBytes, 0u);
    CHECK_EQ(rows, 0u);
}

TEST(LevelTexture, LayoutDimensionTooLargeReturnsFalse)
{
    uint32_t rowBytes = 0, rows = 0;
    // > 16384 in either dimension
    CHECK(!layout(Format::RGBA8, 16385, 1, rowBytes, rows));
    CHECK(!layout(Format::RGBA8, 1, 16385, rowBytes, rows));
    CHECK(!layout(Format::BC1, 16385, 16385, rowBytes, rows));
    // Exactly 16384 is valid
    CHECK(layout(Format::RGBA8, 16384, 16384, rowBytes, rows));
    CHECK_EQ(rowBytes, 16384u * 4u);
    CHECK_EQ(rows, 16384u);
}

TEST(LevelTexture, LayoutZeroDimensionReturnsFalse)
{
    uint32_t rowBytes = 0, rows = 0;
    CHECK(!layout(Format::RGBA8, 0, 4, rowBytes, rows));
    CHECK(!layout(Format::RGBA8, 4, 0, rowBytes, rows));
    CHECK(!layout(Format::BC1, 0, 4, rowBytes, rows));
    CHECK(!layout(Format::BC1, 4, 0, rowBytes, rows));
}

// ---------------------------------------------------------------------------
// formatName() tests
// ---------------------------------------------------------------------------

TEST(LevelTexture, FormatNameExactEnumSpelling)
{
    CHECK_EQ(formatName(Format::BC1), "BC1");
    CHECK_EQ(formatName(Format::BC1_SRGB), "BC1_SRGB");
    CHECK_EQ(formatName(Format::BC2), "BC2");
    CHECK_EQ(formatName(Format::BC2_SRGB), "BC2_SRGB");
    CHECK_EQ(formatName(Format::BC3), "BC3");
    CHECK_EQ(formatName(Format::BC3_SRGB), "BC3_SRGB");
    CHECK_EQ(formatName(Format::BC4), "BC4");
    CHECK_EQ(formatName(Format::BC4_SNORM), "BC4_SNORM");
    CHECK_EQ(formatName(Format::BC5), "BC5");
    CHECK_EQ(formatName(Format::BC5_SNORM), "BC5_SNORM");
    CHECK_EQ(formatName(Format::BC6H_UF16), "BC6H_UF16");
    CHECK_EQ(formatName(Format::BC6H_SF16), "BC6H_SF16");
    CHECK_EQ(formatName(Format::BC7), "BC7");
    CHECK_EQ(formatName(Format::BC7_SRGB), "BC7_SRGB");
    CHECK_EQ(formatName(Format::RGBA8), "RGBA8");
    CHECK_EQ(formatName(Format::RGBA8_SRGB), "RGBA8_SRGB");
    CHECK_EQ(formatName(Format::BGRA8), "BGRA8");
    CHECK_EQ(formatName(Format::BGRA8_SRGB), "BGRA8_SRGB");
    CHECK_EQ(formatName(Format::BGRX8), "BGRX8");
    CHECK_EQ(formatName(Format::BGRX8_SRGB), "BGRX8_SRGB");
    CHECK_EQ(formatName(Format::R8), "R8");
    CHECK_EQ(formatName(Format::RG8), "RG8");
    CHECK_EQ(formatName(Format::A8), "A8");
    CHECK_EQ(formatName(Format::RGBA16F), "RGBA16F");
    CHECK_EQ(formatName(Format::Invalid), "Invalid");
}

// ---------------------------------------------------------------------------
// inspect() tests
// ---------------------------------------------------------------------------

TEST(LevelTexture, InspectNullImageDataReturnsFalse)
{
    Image img = MakeImage(1, 4, 4, Format::RGBA8, {});
    img.mips.push_back(MakeMip(4, 4, nullptr, 16, 64)); // null data
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectEmptyMipChainReturnsFalse)
{
    Image img = MakeImage(1, 4, 4, Format::RGBA8, {}); // no mips
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectInvalidFormatReturnsFalse)
{
    std::vector<uint8_t> data(64, 0xAA);
    Image img = MakeImage(1, 4, 4, Format::Invalid, {MakeMip(4, 4, data.data(), 16, 64)});
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectDimensionMismatchReturnsFalse)
{
    // Image claims 8x8 but mip is 4x4
    std::vector<uint8_t> data(64, 0xAA);
    Image img = MakeImage(1, 8, 8, Format::RGBA8, {MakeMip(4, 4, data.data(), 16, 64)});
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectMipChainLengthMismatch)
{
    // Image claims 4x4 (1 mip for non-mipmapped) but provides 2 mips
    std::vector<uint8_t> data0(64, 0xAA);
    std::vector<uint8_t> data1(16, 0xBB);
    Image img = MakeImage(1, 4, 4, Format::RGBA8,
        {MakeMip(4, 4, data0.data(), 16, 64), MakeMip(2, 2, data1.data(), 8, 16)});
    uint64_t bytes = 0, hash = 0;
    // Single-mip image (4x4) shouldn't have a chain; this is a malformed chain
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectShortRowPitchReturnsFalse)
{
    // rowPitch < expected rowBytes
    std::vector<uint8_t> data(64, 0xAA);
    Image img = MakeImage(1, 4, 4, Format::RGBA8, {MakeMip(4, 4, data.data(), 8, 64)}); // rowPitch 8 < 16
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectShortSlicePitchReturnsFalse)
{
    // slicePitch < rowPitch * rows for multi-row mip
    std::vector<uint8_t> data(128, 0xAA);
    Image img = MakeImage(1, 4, 8, Format::RGBA8, {MakeMip(4, 8, data.data(), 16, 64)}); // slicePitch 64 < 16*8=128
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash));
}

TEST(LevelTexture, InspectPaddingIgnoredInHash)
{
    // rowPitch > rowBytes: padding bytes must not affect hash
    std::vector<uint8_t> data0(128, 0xAA); // 4 rows * 32 pitch = 128, but rowBytes=16
    std::vector<uint8_t> data1(128, 0xBB); // different padding pattern

    Image img0 = MakeImage(1, 4, 4, Format::RGBA8, {MakeMip(4, 4, data0.data(), 32, 128)});
    Image img1 = MakeImage(1, 4, 4, Format::RGBA8, {MakeMip(4, 4, data1.data(), 32, 128)});

    uint64_t bytes0 = 0, hash0 = 0;
    uint64_t bytes1 = 0, hash1 = 0;

    CHECK(inspect(img0, bytes0, hash0));
    CHECK(inspect(img1, bytes1, hash1));

    CHECK_EQ(bytes0, bytes1);
    CHECK_EQ(hash0, hash1); // padding must be ignored
    CHECK_EQ(bytes0, 64u);  // 4 rows * 16 bytes = 64 active bytes
}

TEST(LevelTexture, InspectMultiMipChainActiveBytesSum)
{
    // 4x4 RGBA8 base mip + 2x2 mip + 1x1 mip
    std::vector<uint8_t> data0(64, 0x11);  // 4x4 * 4 = 64
    std::vector<uint8_t> data1(16, 0x22);  // 2x2 * 4 = 16
    std::vector<uint8_t> data2(4, 0x33);   // 1x1 * 4 = 4

    Image img = MakeImage(1, 4, 4, Format::RGBA8,
        {
            MakeMip(4, 4, data0.data(), 16, 64),
            MakeMip(2, 2, data1.data(), 8, 16),
            MakeMip(1, 1, data2.data(), 4, 4),
        });

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 84u); // 64 + 16 + 4
}

TEST(LevelTexture, InspectBcMipChainActiveBytesSum)
{
    // BC1: 4x4 base (1 block = 8 bytes) + 2x2 (1 block = 8) + 1x1 (1 block = 8)
    std::vector<uint8_t> data0(8, 0x11);
    std::vector<uint8_t> data1(8, 0x22);
    std::vector<uint8_t> data2(8, 0x33);

    Image img = MakeImage(1, 4, 4, Format::BC1,
        {
            MakeMip(4, 4, data0.data(), 8, 8),
            MakeMip(2, 2, data1.data(), 8, 8),
            MakeMip(1, 1, data2.data(), 8, 8),
        });

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 24u); // 8 + 8 + 8
}

TEST(LevelTexture, InspectOddTinyTailMips)
{
    // Non-power-of-two tail mips: 5x5 -> 2x2 blocks, 3x3 -> 1x1 block, 2x1 -> 1x1 block
    std::vector<uint8_t> data0(32, 0xAA); // 5x5 BC1: 2x2 blocks = 4 blocks * 8 = 32
    std::vector<uint8_t> data1(8, 0xBB);  // 3x3 BC1: 1x1 block = 8
    std::vector<uint8_t> data2(8, 0xCC);  // 2x1 BC1: 1x1 block = 8

    Image img = MakeImage(1, 5, 5, Format::BC1,
        {
            MakeMip(5, 5, data0.data(), 16, 32),
            MakeMip(3, 3, data1.data(), 8, 8),
            MakeMip(2, 1, data2.data(), 8, 8),
        });

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 48u); // 32 + 8 + 8
}

TEST(LevelTexture, InspectHashMatchesIndependentFnv1a64)
{
    // Construct image with known pattern, verify hash matches independent FNV-1a64
    std::vector<uint8_t> data0(64);
    for (size_t i = 0; i < data0.size(); ++i) data0[i] = static_cast<uint8_t>(i);

    std::vector<uint8_t> data1(16);
    for (size_t i = 0; i < data1.size(); ++i) data1[i] = static_cast<uint8_t>(i + 64);

    Image img = MakeImage(42, 4, 4, Format::RGBA8,
        {
            MakeMip(4, 4, data0.data(), 16, 64),
            MakeMip(2, 2, data1.data(), 8, 16),
        });

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));

    uint64_t expectedHash = RefImageHash(img);
    CHECK_EQ(hash, expectedHash);
    CHECK_NE(hash, kFnvOffsetBasis); // non-empty input
}

TEST(LevelTexture, InspectHashOrderSensitivity)
{
    // Swap mip order: same data, different order -> different hash
    std::vector<uint8_t> dataA(64, 0xAA);
    std::vector<uint8_t> dataB(16, 0xBB);

    Image img1 = MakeImage(1, 4, 4, Format::RGBA8,
        {MakeMip(4, 4, dataA.data(), 16, 64), MakeMip(2, 2, dataB.data(), 8, 16)});

    Image img2 = MakeImage(1, 4, 4, Format::RGBA8,
        {MakeMip(2, 2, dataB.data(), 8, 16), MakeMip(4, 4, dataA.data(), 16, 64)});

    uint64_t bytes1 = 0, hash1 = 0;
    uint64_t bytes2 = 0, hash2 = 0;

    CHECK(inspect(img1, bytes1, hash1));
    CHECK(inspect(img2, bytes2, hash2));

    CHECK_EQ(bytes1, bytes2);
    CHECK_NE(hash1, hash2); // order matters
}

TEST(LevelTexture, InspectNullAndEmptyInputsHashToOffsetBasis)
{
    // Null image data handled above; here test inspect with empty mip vector
    Image img = MakeImage(1, 4, 4, Format::RGBA8, {});
    uint64_t bytes = 0, hash = 0;
    CHECK(!inspect(img, bytes, hash)); // empty chain is invalid

    // But if we had a valid single mip with zero active bytes (impossible for valid formats)
    // the hash would be offset basis. Verify the reference function behavior:
    CHECK_EQ(RefFnv1a64(nullptr, 0), kFnvOffsetBasis);
}

TEST(LevelTexture, InspectLinearFormatHashWithRowPadding)
{
    // RGBA8 3x2 with rowPitch=16 (rowBytes=12, 4 bytes padding per row)
    std::vector<uint8_t> data(32, 0xFF); // 2 rows * 16 pitch = 32
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<uint8_t>(i);

    Image img = MakeImage(1, 3, 2, Format::RGBA8, {MakeMip(3, 2, data.data(), 16, 32)});

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 24u); // 2 rows * 12 bytes = 24 active

    uint64_t expectedHash = RefImageHash(img);
    CHECK_EQ(hash, expectedHash);
}

TEST(LevelTexture, InspectBcFormatHashWithRowPadding)
{
    // BC1 5x5: rowBytes=16 (2 blocks), rows=2. Use rowPitch=24 (8 bytes padding)
    std::vector<uint8_t> data(48, 0xAB); // 2 rows * 24 pitch = 48
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<uint8_t>(i ^ 0x55);

    Image img = MakeImage(1, 5, 5, Format::BC1, {MakeMip(5, 5, data.data(), 24, 48)});

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 32u); // 2 rows * 16 bytes = 32 active

    uint64_t expectedHash = RefImageHash(img);
    CHECK_EQ(hash, expectedHash);
}

TEST(LevelTexture, InspectSingleMipValidReturnsTrue)
{
    std::vector<uint8_t> data(64, 0x77);
    Image img = MakeImage(99, 4, 4, Format::RGBA8, {MakeMip(4, 4, data.data(), 16, 64)});

    uint64_t bytes = 0, hash = 0;
    CHECK(inspect(img, bytes, hash));
    CHECK_EQ(bytes, 64u);
    CHECK_NE(hash, kFnvOffsetBasis);
}

TEST(LevelTexture, InspectMaxDimensionsValid)
{
    // 16384x16384 RGBA8 single mip - large but valid
    // We don't allocate actual data, just verify layout doesn't overflow
    uint32_t rowBytes = 0, rows = 0;
    CHECK(layout(Format::RGBA8, 16384, 16384, rowBytes, rows));
    CHECK_EQ(rowBytes, 16384u * 4u);
    CHECK_EQ(rows, 16384u);

    // bytes would be 16384*16384*4 = 1,073,741,824 (1 GB) - fits in uint64_t
    // We won't actually allocate this in a unit test.
}

TEST(LevelTexture, InspectAllFormatsAccepted)
{
    // Smoke test: every valid format should be accepted by layout/inspect for a minimal image
    Format formats[] = {
        Format::BC1, Format::BC1_SRGB, Format::BC2, Format::BC2_SRGB,
        Format::BC3, Format::BC3_SRGB, Format::BC4, Format::BC4_SNORM,
        Format::BC5, Format::BC5_SNORM, Format::BC6H_UF16, Format::BC6H_SF16,
        Format::BC7, Format::BC7_SRGB, Format::RGBA8, Format::RGBA8_SRGB,
        Format::BGRA8, Format::BGRA8_SRGB, Format::BGRX8, Format::BGRX8_SRGB,
        Format::R8, Format::RG8, Format::A8, Format::RGBA16F
    };

    for (Format fmt : formats)
    {
        uint32_t rowBytes = 0, rows = 0;
        // Use 4x4 for block formats, 1x1 for linear
        bool isBlock = (static_cast<uint32_t>(fmt) <= static_cast<uint32_t>(Format::BC7_SRGB));
        uint32_t w = isBlock ? 4 : 1;
        uint32_t h = isBlock ? 4 : 1;

        CHECK(layout(fmt, w, h, rowBytes, rows));

        std::vector<uint8_t> data(rowBytes * rows, 0xCD);
        Image img = MakeImage(1, w, h, fmt, {MakeMip(w, h, data.data(), rowBytes, rowBytes * rows)});

        uint64_t bytes = 0, hash = 0;
        CHECK(inspect(img, bytes, hash));
        CHECK_EQ(bytes, static_cast<uint64_t>(rowBytes) * rows);
        CHECK_NE(hash, kFnvOffsetBasis);
    }
}

} // namespace
