// CPU-only Vulkan UI DDS controls. GPT-6.2 Sol (Codex), December 2026.
// Run from the repository root in an x64 MSVC developer shell. Set $dxtexHeaders to
// the directory containing the pinned DirectXTex.h and $dxtexLib to the matching
// Release x64 DirectXTex.lib. Build the existing DirectXTex project if needed.
//
//   cl /nologo /std:c++20 /EHsc /O2 /MT /W4 /WX "/I$dxtexHeaders" tools/renderer_research/nativevk/game/test_ui_dds.cpp $dxtexLib ole32.lib /link /LTCG
//   ./test_ui_dds.exe Game/Resources_SoC_1.0006/gamedata/textures/ui/fonts/Bender-Bold.dds
//
// The test creates no window or graphics device. It is built independently of the Vulkan module.
#include "../../../../ogsr_engine/Layers/xrRenderPC_R4/vk_ui_dds.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

static void check(bool result, const char* description)
{
    if (!result)
    {
        std::fprintf(stderr, "FAIL %s\n", description);
        std::exit(1);
    }
}

using namespace vk_ui;
int main(int argc, char** argv)
{
    check(argc == 2, "asset argument");
    std::ifstream source(argv[1], std::ios::binary);
    std::vector<uint8_t> real((std::istreambuf_iterator<char>(source)), {});
    check(!real.empty(), "real font DDS open");
    Image realFont;
        check(SUCCEEDED(DecodeDds(real.data(), real.size(), ImageUse::font, realFont)), "real font DDS decode");
    check(realFont.rgba.size() == size_t(realFont.width) * realFont.height * 4, "packed real font pitch");
    bool hasVisible = false;
    bool hasTransparent = false;
    for (size_t i = 0; i < realFont.rgba.size(); i += 4)
    {
        check(realFont.rgba[i] == 255 && realFont.rgba[i + 1] == 255 && realFont.rgba[i + 2] == 255, "white font RGB");
        hasVisible |= realFont.rgba[i + 3] > 0;
        hasTransparent |= realFont.rgba[i + 3] == 0;
    }
    check(hasVisible && hasTransparent, "real font has glyph alpha and transparent space");
    Image image;
    check(FAILED(DecodeDds(real.data(), 16, ImageUse::font, image)), "malformed DDS rejection");
    check(FAILED(DecodeDds(real.data(), real.size() / 4, ImageUse::font, image)), "truncated DDS rejection");

    std::array<uint8_t, 4 * 4 * 4> pixels{};
    for (size_t i = 0; i < pixels.size(); i += 4)
    {
        pixels[i] = 192;
        pixels[i + 1] = 128;
        pixels[i + 2] = 64;
        pixels[i + 3] = 32;
    }
    const DirectX::Image input{4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, 16, 64, pixels.data()};
    DirectX::Blob bytes;
    check(SUCCEEDED(DirectX::SaveToDDSMemory(input, DirectX::DDS_FLAGS_NONE, bytes)), "fixture encode");
    auto* data = static_cast<const uint8_t*>(bytes.GetBufferPointer());
    const size_t size = bytes.GetBufferSize();
    check(SUCCEEDED(DecodeDds(data, size, ImageUse::color, image)) &&
        std::equal(pixels.begin(), pixels.end(), image.rgba.begin(), image.rgba.end()), "UI color and pitch");
    check(SUCCEEDED(DecodeDds(data, size, ImageUse::inverseAlphaFont, image)) &&
        image.rgba[0] == 192 && image.rgba[3] == 223, "font2 inverted alpha");
    check(SUCCEEDED(DecodeDds(data, size, ImageUse::font, image)) &&
        image.rgba[0] == 255 && image.rgba[3] == 32, "font multiplies vertex by atlas alpha");

    DirectX::ScratchImage compressed;
    check(SUCCEEDED(DirectX::Compress(input, DXGI_FORMAT_BC3_UNORM, DirectX::TEX_COMPRESS_DEFAULT, 0.5f, compressed)), "BC3 fixture encode");
    check(SUCCEEDED(DirectX::SaveToDDSMemory(*compressed.GetImage(0,0,0), DirectX::DDS_FLAGS_NONE, bytes)), "BC3 DDS fixture encode");
    check(SUCCEEDED(DecodeDds(static_cast<const uint8_t*>(bytes.GetBufferPointer()), bytes.GetBufferSize(), ImageUse::color, image)) &&
        image.width == 4 && image.height == 4 && image.rgba[3] == 32, "BC3 decompression");

    DirectX::ScratchImage array;
    check(SUCCEEDED(array.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, 2, 1)), "array fixture prepare");
    check(SUCCEEDED(DirectX::SaveToDDSMemory(array.GetImages(), array.GetImageCount(), array.GetMetadata(), DirectX::DDS_FLAGS_NONE, bytes)), "array fixture encode");
    check(FAILED(DecodeDds(static_cast<const uint8_t*>(bytes.GetBufferPointer()), bytes.GetBufferSize(), ImageUse::color, image)), "array rejection");
    std::printf("PASS real Bender-Bold DDS %ux%u, RGBA8/BC3, font alpha and malformed DDS controls\n", realFont.width, realFont.height);
}
