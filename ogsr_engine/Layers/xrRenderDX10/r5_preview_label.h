#pragma once
// Interactive preview by GPT-6.3 Astra (Codex). Shared R5 label sizing
// and Segoe UI mask convention by Gemini 4 Hydrogen (Medium).
#include <wrl/client.h>
#include <cstdint>
#include <cstring>

#pragma comment(lib, "gdi32.lib")

namespace r5
{
// One immutable upload, released after the swap chain drains. No GPU reads
// back to the CPU, and no edits to the world, UI or comparison surfaces.
class PreviewLabel
{
    Microsoft::WRL::ComPtr<ID3D12Resource> pixels_;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout_{};
    UINT x_ = 0, y_ = 0;

public:
    bool prepare(ID3D12Device* device, ID3D12Resource* output)
    {
        const auto desc = output->GetDesc();
#if defined(OGSR_PRIVATE_N8_B5_LABEL)
        const bool bgra = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
        if ((!bgra && desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM) || desc.Height < 360)
#else
        if (desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM || desc.Height < 360)
#endif
            return false;
        if (pixels_)
            return x_ + layout_.Footprint.Width <= desc.Width && y_ + layout_.Footprint.Height <= desc.Height;
        const auto scale = [&](int v) { return MulDiv(v, static_cast<int>(desc.Height), 1440); };
        x_ = scale(8);
        y_ = scale(4);
        const int h = scale(46);
#if defined(OGSR_PRIVATE_N8_B5_LABEL)
        constexpr wchar_t text[] = L"R5 / n8-b5";
#else
        constexpr wchar_t text[] = L"R5 / N7 Interactive";
#endif
        constexpr int chars = static_cast<int>(sizeof(text) / sizeof(wchar_t)) - 1;
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc)
            return false;
        HFONT font = CreateFontW(-scale(36), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH, L"Segoe UI Semibold");
        auto oldFont = font ? SelectObject(dc, font) : nullptr;
        SIZE size{};
        const bool measured = oldFont && GetTextExtentPoint32W(dc, text, chars, &size);
        const int w = size.cx + 2 * scale(14);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HBITMAP bmp = measured && x_ + w <= desc.Width ?
            CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        auto oldBitmap = bmp ? SelectObject(dc, bmp) : nullptr;
        RECT rect{0, 0, w, h};
        SetBkColor(dc, RGB(14, 17, 22));
        SetTextColor(dc, RGB(255, 255, 255));
        if (oldBitmap && bits && ExtTextOutW(dc, scale(14), (h - size.cy) / 2, ETO_OPAQUE, &rect, text, chars, nullptr) && GdiFlush())
        {
            const UINT pitch = (w * 4 + 255u) & ~255u;
            layout_.Footprint = {desc.Format, static_cast<UINT>(w), static_cast<UINT>(h), 1, pitch};
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC buffer{};
            buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            buffer.Width = pitch * h;
            buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
            buffer.SampleDesc.Count = 1;
            buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            Microsoft::WRL::ComPtr<ID3D12Resource> upload;
            D3D12_RANGE empty{};
            void* mapped = nullptr;
            if (SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload))) &&
                SUCCEEDED(upload->Map(0, &empty, &mapped)))
            {
                for (int y = 0; y < h; ++y)
                {
                    auto row = reinterpret_cast<uint32_t*>(static_cast<unsigned char*>(mapped) + y * pitch);
                    for (int x = 0; x < w; ++x)
                    {
                        const auto bgr = static_cast<const uint32_t*>(bits)[y * w + x];
                        const auto rgb = ((bgr & 255) << 16) | (bgr & 0xff00) | ((bgr >> 16) & 255);
#if defined(OGSR_PRIVATE_N8_B5_LABEL)
                    row[x] = 0xff000000u | (bgra ? (bgr & 0x00ffffff) : rgb);
#else
                    row[x] = 0xff000000u | rgb;
#endif
                    }
                }
                upload->Unmap(0, nullptr);
                pixels_.Swap(upload);
            }
        }
        if (oldBitmap) SelectObject(dc, oldBitmap);
        if (bmp) DeleteObject(bmp);
        if (oldFont) SelectObject(dc, oldFont);
        if (font) DeleteObject(font);
        DeleteDC(dc);
        return pixels_ != nullptr;
    }

    void draw(ID3D12GraphicsCommandList* list, ID3D12Resource* output) const
    {
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.pResource = pixels_.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = layout_;
        dst.pResource = output;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, x_, y_, 0, &src, nullptr);
    }
};
}
