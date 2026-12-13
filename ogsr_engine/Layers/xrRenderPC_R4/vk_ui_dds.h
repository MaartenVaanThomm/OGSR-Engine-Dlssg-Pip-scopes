// CPU DDS conversion for Vulkan UI uploads. GPT-6.2 Sol (Codex), December 2026.
#pragma once

#include <DirectXTex.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vk_ui
{
struct Image
{
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

enum class ImageUse { color, font, inverseAlphaFont };

inline HRESULT DecodeDds(const uint8_t* bytes, size_t size, ImageUse use, Image& image)
{
    DirectX::TexMetadata metadata{};
    HRESULT status = DirectX::GetMetadataFromDDSMemory(bytes, size, DirectX::DDS_FLAGS_PERMISSIVE, metadata);
    if (FAILED(status))
        return status;
    constexpr size_t maxDimension = 16384;
    if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.IsCubemap() || metadata.arraySize != 1 ||
        !metadata.width || !metadata.height || metadata.width > maxDimension || metadata.height > maxDimension)
        return E_INVALIDARG;

    DirectX::ScratchImage source;
    status = DirectX::LoadFromDDSMemory(bytes, size, DirectX::DDS_FLAGS_PERMISSIVE, nullptr, source);
    if (FAILED(status))
        return status;
    const auto* base = source.GetImage(0, 0, 0);
    if (!base)
        return E_FAIL;

    // UI artwork uses the stored display-space values. The Vulkan UI image is UNORM.
    DirectX::Image linear = *base;
    linear.format = DirectX::MakeLinear(linear.format);
    DirectX::ScratchImage converted;
    constexpr auto rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (DirectX::IsCompressed(linear.format))
        status = DirectX::Decompress(linear, rgba8, converted);
    else if (linear.format != rgba8)
        status = DirectX::Convert(linear, rgba8, DirectX::TEX_FILTER_FORCE_NON_WIC, DirectX::TEX_THRESHOLD_DEFAULT, converted);
    if (FAILED(status))
        return status;

    const auto* rgba = converted.GetImage(0, 0, 0);
    if (!rgba)
        rgba = &linear;
    const size_t rowBytes = rgba->width * 4;
    image.rgba.resize(rowBytes * rgba->height);
    for (size_t y = 0; y < rgba->height; ++y)
        std::memcpy(image.rgba.data() + y * rowBytes, rgba->pixels + y * rgba->rowPitch, rowBytes);

    // hud_font samples only atlas alpha. font2 keeps the atlas RGB and inverts alpha.
    if (use == ImageUse::font)
    {
        for (size_t i = 0; i < image.rgba.size(); i += 4)
            image.rgba[i] = image.rgba[i + 1] = image.rgba[i + 2] = 255;
    }
    else if (use == ImageUse::inverseAlphaFont)
    {
        for (size_t i = 3; i < image.rgba.size(); i += 4)
            image.rgba[i] = 255 - image.rgba[i];
    }

    image.width = static_cast<uint32_t>(rgba->width);
    image.height = static_cast<uint32_t>(rgba->height);
    return S_OK;
}
} // namespace vk_ui
