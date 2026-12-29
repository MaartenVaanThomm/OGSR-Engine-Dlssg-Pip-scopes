#include "stdafx.h"

#include <wincodec.h>
#include <DirectXTex.h>

#include "../xrRenderDX10/r5_device.h"
#include "../../Include/r5_audit.h"
#include "../../Include/pip_dlssg_math.h"
#include "../xrRenderPC_R4/level_ui_images.h"
#include "../xrRenderPC_R4/level_ui_tap.h"
#include "../../Include/r5_timing.h"

using namespace DirectX;

extern bool use_reshade;

extern void get_screenshot_width_and_height(uint32_t* out_width, uint32_t* out_height);
extern void capture_screenshot(uint8_t* pixels);

void level_ui_tap::invalidateSave(const char* path)
{
    level_ui_images::invalidateSave(path);
}

void CRender::ScreenshotImpl(ScreenshotMode mode, LPCSTR name)
{
    ScratchImage SImage{};
    Blob SavedBlob{};

    // пример как снимать скриншоты через reshade
    // оно вроде б как должно делать скрины с эффектами но по факту не сохраняет 3д мир вообще

    //if (use_reshade)
    //{
    //    uint32_t width, height;

    //    get_screenshot_width_and_height(&width, &height);
    //    xr_vector<uint8_t> pixels(width * height * 4);

    //    capture_screenshot(pixels.data());

    //    SImage.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, width, height, 1, 1);

    //    const auto data = SImage.GetPixels();

    //    std::memcpy(data, pixels.data(), pixels.size());
    //}
    //else
    if (HW.nativeOnly)
    {
        // No R4 base target: take the last presented image from the D3D12 side.
        std::vector<unsigned char> pixels;
        unsigned width = 0, height = 0;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        const HRESULT hr = r5::captureLastPresent(pixels, width, height, format);
        if (pipdlssg::SkipNormalScreenshot(mode == IRender_interface::SM_NORMAL, hr, r5::waitingForFirstPresent()))
        {
            Msg("! R5CAPTURE screenshot skipped: no presented image since the reset");
            return;
        }
        const bool world = r5::worldPresentedSinceReset();
        if (pipdlssg::SkipSaveThumbnail(mode == IRender_interface::SM_FOR_GAMESAVE, hr, world))
        {
            Msg("! R5CAPTURE thumbnail skipped: no %s since the reset, the save is kept hr=0x%08x",
                SUCCEEDED(hr) ? "world frame" : "presented image", static_cast<u32>(hr));
            return;
        }
        if (FAILED(hr))
        {
            r5_audit::emitStopWithStack([](const char* line) { Msg("%s", line); }, "screen_capture");
            Msg("! R5 screen capture failed hr=0x%08x", static_cast<u32>(hr));
            FATAL("R5 native-only: screen capture failed");
        }
        CHK_DX(SImage.Initialize2D(format, width, height, 1, 1));
        const Image* image = SImage.GetImage(0, 0, 0);
        for (unsigned y = 0; y < height; ++y)
        {
            std::uint8_t* row = image->pixels + image->rowPitch * y;
            std::memcpy(row, pixels.data() + std::size_t(width) * 4u * y, std::size_t(width) * 4u);
            for (unsigned x = 0; x < width; ++x)
                row[x * 4u + 3u] = 0xff; // the presented image is opaque
        }
        Msg("R5CAPTURE mode=%u extent=%ux%u", unsigned(mode), width, height);
    }
    else
    {
        Microsoft::WRL::ComPtr<ID3DResource> pSrcTexture;
        Target->get_base_rt()->GetResource(pSrcTexture.GetAddressOf());

        CHK_DX(CaptureTexture(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID), pSrcTexture.Get(), SImage));
    }

    switch (mode)
    {
    case IRender_interface::SM_NORMAL: {

        static const bool UseTGA = !!strstr(Core.Params, "-ss_tga");
        static const bool UsePNG = !strstr(Core.Params, "-ss_jpg");

        string32 TimeBuf;
        using namespace std::chrono;
        const auto now = system_clock::now();
        const auto time = system_clock::to_time_t(now);
        std::strftime(TimeBuf, sizeof(TimeBuf), "%Y-%m-%d_%H-%M-%S", std::localtime(&time));

        string_path buf;
        sprintf_s(buf, sizeof(buf), "ss_%s_%s-(%s).%s", Core.UserName, TimeBuf, g_pGameLevel ? g_pGameLevel->name().c_str() : "mainmenu", UsePNG ? "png" : UseTGA ? "bmp" : "jpg");

        if (UseTGA)
        {
            SaveToTGAMemory(*SImage.GetImage(0, 0, 0), TGA_FLAGS_NONE, SavedBlob);
        }
        else if (UsePNG)
        {
            ScratchImage rgbImage{};
            Convert(*SImage.GetImage(0, 0, 0), DXGI_FORMAT_B8G8R8X8_UNORM, TEX_FILTER_DEFAULT, 0.0f, rgbImage);
            SaveToWICMemory(*rgbImage.GetImage(0, 0, 0), WIC_FLAGS_FORCE_SRGB, GUID_ContainerFormatPng, SavedBlob);
        }
        else
        {
            SaveToWICMemory(*SImage.GetImage(0, 0, 0), WIC_FLAGS_FORCE_SRGB, GUID_ContainerFormatJpeg, SavedBlob);
        }

        auto fs = FS.w_open(fsgame::screenshots, buf);
        R_ASSERT(fs);
        fs->w(SavedBlob.GetBufferPointer(), SavedBlob.GetBufferSize());
        FS.w_close(fs);
    }
    break;
    case IRender_interface::SM_FOR_GAMESAVE: {
        ScratchImage SImageSmall{};
        CHK_DX(Resize(*SImage.GetImage(0, 0, 0), GAMESAVE_SIZE, GAMESAVE_SIZE, TEX_FILTER_DEFAULT, SImageSmall));

        HRESULT hr;

        ScratchImage SImageCompressed{};
        hr = Compress(*SImageSmall.GetImage(0, 0, 0), DXGI_FORMAT_BC3_UNORM, TEX_COMPRESS_DEFAULT, TEX_THRESHOLD_DEFAULT, SImageCompressed);

        if (hr == D3D_OK)
        {
            hr = SaveToDDSMemory(*SImageCompressed.GetImage(0, 0, 0), DDS_FLAGS_NONE, SavedBlob);
            if (hr == D3D_OK)
            {
                auto fs = FS.w_open(name);
                if (fs)
                {
                    fs->w(SavedBlob.GetBufferPointer(), SavedBlob.GetBufferSize());
                    FS.w_close(fs);
                    level_ui_images::invalidateSave(name);
                }
            }
        }

        SImageCompressed.Release();
        SImageSmall.Release();
    }
    break;
    case IRender_interface::SM_FOR_LEVELMAP:
    case IRender_interface::SM_FOR_CUBEMAP: {
        ScratchImage SImageSmall{};
        CHK_DX(Resize(*SImage.GetImage(0, 0, 0), Device.dwHeight, Device.dwHeight, TEX_FILTER_FLAGS::TEX_FILTER_LINEAR, SImageSmall));

        const auto hr = SaveToTGAMemory(*SImageSmall.GetImage(0, 0, 0), TGA_FLAGS::TGA_FLAGS_NONE, SavedBlob);
        if (hr == D3D_OK)
        {
            string_path buf;
            VERIFY(name);
            strconcat(sizeof(buf), buf, name, ".tga");
            auto fs = FS.w_open(fsgame::screenshots, buf);
            if (fs)
            {
                fs->w(SavedBlob.GetBufferPointer(), SavedBlob.GetBufferSize());
                FS.w_close(fs);
            }
        }

        SImageSmall.Release();
    }
    break;
    }

    SavedBlob.Release();
    SImage.Release();
}

void CRender::Screenshot(ScreenshotMode mode, LPCSTR name)
{
    r5_timing::Span span("screenshot", name);
    ScreenshotImpl(mode, name);
}
