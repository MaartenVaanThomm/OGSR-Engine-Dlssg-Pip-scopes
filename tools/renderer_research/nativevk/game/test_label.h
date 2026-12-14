// R5 Vulkan test label overlay.
// Original 4x6 bitmap overlay by glm-5.3-flash (Z.ai, T3 Code sub-agent), 13 December 2026.
// Antialiased Segoe UI Semibold GDI overlay by Gemini 4 Hydrogen (Medium), December 2026.
//
// Implements the shared test-build label agreement (docs/VULKAN_NATIVE_HANDOFF.md,
// "Test-build and video labels" and "Phase preview checklist"): an inset top-left
// "R5 Vulkan / <test>" label in antialiased white Segoe UI Semibold (seguisb.ttf)
// over an opaque #0E1116 backing. Everything compiles out unless the coordinator
// builds with OGSR_VK_TEST_LABEL, so shipping builds are unaffected.
//
// Design constraints taken from the harness (ui.cpp, world.cpp, game.cpp) and the spec:
//   - Windows GDI memory DC + top-down 32-bit DIB, CreateFontW negative em height,
//     Segoe UI Semibold (weight 600), ANTIALIASED_QUALITY grayscale coverage,
//     explicit family/coverage verification, GdiFlush, RAII exception-safe cleanup,
//     no font redistribution, explicit failure if Segoe UI Semibold is unavailable;
//   - 2560x1440 reference: x=8, y=4, height=46, em=36, horizontal padding=14,
//     width fit to centered true ink box, proportional scaling at other extents
//     including 1280x720 (x=4, y=2, height=23, em=18);
//   - test name from OGSR_VK_TEST_NAME (read once per process, sanitized alphabet,
//     meaningful direct-run fallback "N6 vulkan-native"), width-bounded for long
//     names, safely skipped for tiny extents;
//   - cached per swapchain extent and recorded after clean comparison/loading
//     readbacks and before endFrame via vkCmdClearAttachments with horizontal
//     coverage-level runs atop the opaque #0E1116 backing.
#pragma once

#if defined(OGSR_VK_TEST_LABEL)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(_MSC_VER)
#pragma comment(lib, "gdi32.lib")
#endif

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gamevk
{
namespace testlabel
{
inline constexpr double kRefHeight = 1440.0;
inline constexpr double kRefX = 8.0;
inline constexpr double kRefY = 4.0;
inline constexpr double kRefBoxHeight = 46.0;
inline constexpr double kRefEmHeight = 36.0;
inline constexpr double kRefPadX = 14.0;

inline constexpr uint8_t kBgByteR = 0x0E;
inline constexpr uint8_t kBgByteG = 0x11;
inline constexpr uint8_t kBgByteB = 0x16;
inline constexpr float kBgR = static_cast<float>(kBgByteR) / 255.0f;
inline constexpr float kBgG = static_cast<float>(kBgByteG) / 255.0f;
inline constexpr float kBgB = static_cast<float>(kBgByteB) / 255.0f;

inline constexpr uint32_t kCoverageLevels = 64;
inline constexpr size_t kMaxTestNameChars = 32;
inline constexpr char kDefaultTestName[] = "N6 vulkan-native";
inline constexpr wchar_t kFontFamily[] = L"Segoe UI Semibold";

inline bool isAllowedChar(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        c == ' ' || c == '-' || c == '.' || c == '/';
}

// Sanitizes a raw test-name string to the allowed label alphabet, trims outer
// spaces, caps length, and falls back to a meaningful direct-run identifier.
inline std::string sanitizeTestName(std::string_view raw)
{
    std::string name;
    name.reserve((std::min)(raw.size(), kMaxTestNameChars));
    for (const char c : raw)
    {
        if (isAllowedChar(c))
            name.push_back(c);
    }
    while (!name.empty() && name.front() == ' ')
        name.erase(name.begin());
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    if (name.size() > kMaxTestNameChars)
    {
        name.resize(kMaxTestNameChars);
        while (!name.empty() && name.back() == ' ')
            name.pop_back();
    }
    return name.empty() ? std::string(kDefaultTestName) : name;
}

inline std::string readTestName()
{
    constexpr DWORD rawLimit = 256;
    char raw[rawLimit]{};
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_TEST_NAME", raw, rawLimit);
    if (length == 0 || length >= rawLimit)
        return std::string(kDefaultTestName);
    return sanitizeTestName(std::string_view(raw, length));
}

inline const std::string& testName()
{
    static const std::string name = readTestName();
    return name;
}

inline std::wstring toWideAscii(std::string_view text)
{
    std::wstring out;
    out.reserve(text.size());
    for (const char c : text)
        out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    return out;
}

struct ScopedDc
{
    HDC handle = nullptr;
    ScopedDc() = default;
    explicit ScopedDc(HDC dc) noexcept : handle(dc) {}
    ~ScopedDc()
    {
        if (handle)
            DeleteDC(handle);
    }
    ScopedDc(const ScopedDc&) = delete;
    ScopedDc& operator=(const ScopedDc&) = delete;
};

struct ScopedGdiObject
{
    HGDIOBJ handle = nullptr;
    ScopedGdiObject() = default;
    explicit ScopedGdiObject(HGDIOBJ obj) noexcept : handle(obj) {}
    ~ScopedGdiObject()
    {
        if (handle)
            DeleteObject(handle);
    }
    ScopedGdiObject(const ScopedGdiObject&) = delete;
    ScopedGdiObject& operator=(const ScopedGdiObject&) = delete;
};

struct ScopedSelectObject
{
    HDC dc = nullptr;
    HGDIOBJ previous = nullptr;
    ScopedSelectObject(HDC targetDc, HGDIOBJ obj)
        : dc(targetDc)
        , previous(SelectObject(targetDc, obj))
    {
        if (!previous || previous == HGDI_ERROR)
        {
            previous = nullptr;
            throw std::runtime_error("R5 Vulkan test label: SelectObject failed");
        }
    }
    ~ScopedSelectObject()
    {
        if (dc && previous)
            SelectObject(dc, previous);
    }
    ScopedSelectObject(const ScopedSelectObject&) = delete;
    ScopedSelectObject& operator=(const ScopedSelectObject&) = delete;
};

struct RasterizedInk
{
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> coverage; // row-major 0..255 grayscale alpha
    bool hasIntermediateCoverage = false;
};

inline RasterizedInk rasterizeTextGdi(const std::wstring& text, uint32_t emPx, const wchar_t* requestedFamily = kFontFamily)
{
    if (text.empty())
        throw std::runtime_error("R5 Vulkan test label: cannot rasterize empty text");
    if (emPx == 0)
        throw std::runtime_error("R5 Vulkan test label: invalid zero em height");

    ScopedDc dc(CreateCompatibleDC(nullptr));
    if (!dc.handle)
        throw std::runtime_error("R5 Vulkan test label: CreateCompatibleDC failed");

    ScopedGdiObject font(CreateFontW(
        -static_cast<int>(emPx),
        0,
        0,
        0,
        FW_SEMIBOLD,
        FALSE,
        FALSE,
        FALSE,
        DEFAULT_CHARSET,
        OUT_TT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        requestedFamily));
    if (!font.handle)
        throw std::runtime_error("R5 Vulkan test label: CreateFontW failed");

    ScopedSelectObject fontGuard(dc.handle, font.handle);

    wchar_t selectedFace[128]{};
    const int faceLen = GetTextFaceW(dc.handle, static_cast<int>(sizeof(selectedFace) / sizeof(selectedFace[0])), selectedFace);
    if (faceLen <= 0 || _wcsicmp(selectedFace, requestedFamily) != 0)
        throw std::runtime_error("R5 Vulkan test label: required font 'Segoe UI Semibold' is missing or substituted");

    SIZE extentPx{};
    if (!GetTextExtentPoint32W(dc.handle, text.c_str(), static_cast<int>(text.size()), &extentPx) ||
        extentPx.cx <= 0 || extentPx.cy <= 0)
        throw std::runtime_error("R5 Vulkan test label: GetTextExtentPoint32W failed");

    const int margin = (std::max)(8, static_cast<int>(emPx / 2));
    const int dibWidth = static_cast<int>(extentPx.cx) + 2 * margin;
    const int dibHeight = static_cast<int>(extentPx.cy) + 2 * margin;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dibWidth;
    bmi.bmiHeader.biHeight = -dibHeight; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* rawBits = nullptr;
    ScopedGdiObject dib(CreateDIBSection(dc.handle, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0));
    if (!dib.handle || !rawBits)
        throw std::runtime_error("R5 Vulkan test label: CreateDIBSection failed");

    ScopedSelectObject dibGuard(dc.handle, dib.handle);

    std::memset(rawBits, 0, static_cast<size_t>(dibWidth) * static_cast<size_t>(dibHeight) * 4u);
    SetBkMode(dc.handle, TRANSPARENT);
    SetBkColor(dc.handle, 0x00000000u);
    SetTextColor(dc.handle, 0x00FFFFFFu);

    if (!ExtTextOutW(dc.handle, margin, margin, 0, nullptr, text.c_str(), static_cast<UINT>(text.size()), nullptr))
        throw std::runtime_error("R5 Vulkan test label: ExtTextOutW failed");

    if (!GdiFlush())
        throw std::runtime_error("R5 Vulkan test label: GdiFlush failed");

    const auto* pixels = static_cast<const uint32_t*>(rawBits);
    int minX = dibWidth;
    int maxX = -1;
    int minY = dibHeight;
    int maxY = -1;
    size_t nonZeroCount = 0;
    bool hasIntermediate = false;

    for (int y = 0; y < dibHeight; ++y)
    {
        for (int x = 0; x < dibWidth; ++x)
        {
            const uint32_t px = pixels[static_cast<size_t>(y) * static_cast<size_t>(dibWidth) + static_cast<size_t>(x)];
            const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
            const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
            const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
            if (r != g || g != b)
                throw std::runtime_error("R5 Vulkan test label: expected grayscale ANTIALIASED_QUALITY coverage");
            if (r > 0)
            {
                ++nonZeroCount;
                if (r < 255)
                    hasIntermediate = true;
                minX = (std::min)(minX, x);
                maxX = (std::max)(maxX, x);
                minY = (std::min)(minY, y);
                maxY = (std::max)(maxY, y);
            }
        }
    }

    if (nonZeroCount == 0 || maxX < minX || maxY < minY)
        throw std::runtime_error("R5 Vulkan test label: GDI rasterization produced zero ink coverage");

    RasterizedInk ink;
    ink.width = static_cast<uint32_t>(maxX - minX + 1);
    ink.height = static_cast<uint32_t>(maxY - minY + 1);
    ink.hasIntermediateCoverage = hasIntermediate;
    ink.coverage.resize(static_cast<size_t>(ink.width) * static_cast<size_t>(ink.height));
    for (uint32_t y = 0; y < ink.height; ++y)
    {
        for (uint32_t x = 0; x < ink.width; ++x)
        {
            const int sx = minX + static_cast<int>(x);
            const int sy = minY + static_cast<int>(y);
            const uint32_t px = pixels[static_cast<size_t>(sy) * static_cast<size_t>(dibWidth) + static_cast<size_t>(sx)];
            ink.coverage[static_cast<size_t>(y) * static_cast<size_t>(ink.width) + static_cast<size_t>(x)] =
                static_cast<uint8_t>((px >> 16) & 0xFFu);
        }
    }
    return ink;
}

struct LayoutMetrics
{
    bool fits = false;
    int32_t boxX = 0;
    int32_t boxY = 0;
    uint32_t boxHeight = 0;
    uint32_t emPx = 0;
    uint32_t padX = 0;
    uint32_t maxBoxWidth = 0;
};

inline LayoutMetrics computeLayoutMetrics(VkExtent2D extent) noexcept
{
    LayoutMetrics m;
    if (extent.width == 0 || extent.height == 0)
        return m;

    const double scale = static_cast<double>(extent.height) / kRefHeight;
    const long xRounded = std::lround(kRefX * scale);
    const long yRounded = std::lround(kRefY * scale);
    const long hRounded = std::lround(kRefBoxHeight * scale);
    const long emRounded = std::lround(kRefEmHeight * scale);
    const long padRounded = std::lround(kRefPadX * scale);

    if (xRounded < 1 || yRounded < 1 || hRounded < 8 || emRounded < 4 || padRounded < 1)
        return m;

    m.boxX = static_cast<int32_t>(xRounded);
    m.boxY = static_cast<int32_t>(yRounded);
    m.boxHeight = static_cast<uint32_t>(hRounded);
    m.emPx = static_cast<uint32_t>(emRounded);
    m.padX = static_cast<uint32_t>(padRounded);

    const uint64_t marginX2 = static_cast<uint64_t>(m.boxX) * 2ull;
    if (marginX2 >= extent.width || static_cast<uint64_t>(m.boxY) + m.boxHeight > extent.height)
        return m;

    m.maxBoxWidth = extent.width - static_cast<uint32_t>(marginX2);
    if (m.maxBoxWidth <= 2u * m.padX + 4u)
        return m;

    m.fits = true;
    return m;
}

struct CoverageBatch
{
    VkClearAttachment attachment{};
    std::vector<VkClearRect> rects;
};

struct Cache
{
    VkExtent2D extent{};
    bool fits = false;
    std::string renderedText;
    VkClearRect backing{};
    std::vector<CoverageBatch> batches;
};

inline VkClearValue blendedCoverageColor(uint32_t level) noexcept
{
    const float alpha = static_cast<float>(level) / static_cast<float>(kCoverageLevels);
    VkClearValue clear{};
    clear.color.float32[0] = kBgR + alpha * (1.0f - kBgR);
    clear.color.float32[1] = kBgG + alpha * (1.0f - kBgG);
    clear.color.float32[2] = kBgB + alpha * (1.0f - kBgB);
    clear.color.float32[3] = 1.0f;
    return clear;
}

inline Cache buildCacheForTestName(VkExtent2D extent, std::string_view rawTestName)
{
    Cache fresh;
    fresh.extent = extent;

    const LayoutMetrics metrics = computeLayoutMetrics(extent);
    if (!metrics.fits)
        return fresh;

    const std::string sanitizedName = sanitizeTestName(rawTestName);
    const std::string prefix = "R5 Vulkan / ";
    std::string labelText = prefix + sanitizedName;
    RasterizedInk ink = rasterizeTextGdi(toWideAscii(labelText), metrics.emPx);

    // Bound width for long names or narrow swapchain extents by trimming trailing
    // characters from the test name (with "..." when space permits).
    if (ink.width + 2u * metrics.padX > metrics.maxBoxWidth)
    {
        bool fitted = false;
        size_t lo = 0;
        size_t hi = sanitizedName.size();
        std::string bestText;
        RasterizedInk bestInk;
        while (lo <= hi)
        {
            const size_t mid = lo + (hi - lo) / 2u;
            std::string candidate = (mid == sanitizedName.size())
                ? (prefix + sanitizedName)
                : (mid > 0 ? (prefix + sanitizedName.substr(0, mid) + "...") : std::string("R5 Vulkan"));
            RasterizedInk candidateInk = rasterizeTextGdi(toWideAscii(candidate), metrics.emPx);
            if (candidateInk.width + 2u * metrics.padX <= metrics.maxBoxWidth)
            {
                fitted = true;
                bestText = std::move(candidate);
                bestInk = std::move(candidateInk);
                lo = mid + 1u;
            }
            else
            {
                if (mid == 0)
                    break;
                hi = mid - 1u;
            }
        }
        if (!fitted)
            return fresh;
        labelText = std::move(bestText);
        ink = std::move(bestInk);
    }

    const uint32_t boxWidth = ink.width + 2u * metrics.padX;
    fresh.fits = true;
    fresh.renderedText = std::move(labelText);
    fresh.backing.rect.offset = {metrics.boxX, metrics.boxY};
    fresh.backing.rect.extent = {boxWidth, metrics.boxHeight};
    fresh.backing.baseArrayLayer = 0;
    fresh.backing.layerCount = 1;

    const int32_t inkDstX = metrics.boxX + static_cast<int32_t>((boxWidth - ink.width) / 2u);
    const int32_t inkDstY = metrics.boxY +
        (static_cast<int32_t>(metrics.boxHeight) - static_cast<int32_t>(ink.height)) / 2;

    std::vector<std::vector<VkClearRect>> levelRects(kCoverageLevels + 1u);
    for (uint32_t y = 0; y < ink.height; ++y)
    {
        const int32_t dstY = inkDstY + static_cast<int32_t>(y);
        if (dstY < metrics.boxY || dstY >= metrics.boxY + static_cast<int32_t>(metrics.boxHeight))
            continue;

        uint32_t x = 0;
        while (x < ink.width)
        {
            const uint8_t cov = ink.coverage[static_cast<size_t>(y) * static_cast<size_t>(ink.width) + static_cast<size_t>(x)];
            uint32_t level = (static_cast<uint32_t>(cov) * kCoverageLevels + 127u) / 255u;
            if (cov > 0 && level == 0)
                level = 1u;
            if (level == 0)
            {
                ++x;
                continue;
            }

            uint32_t run = 1u;
            while (x + run < ink.width)
            {
                const uint8_t nextCov = ink.coverage[static_cast<size_t>(y) * static_cast<size_t>(ink.width) + static_cast<size_t>(x + run)];
                uint32_t nextLevel = (static_cast<uint32_t>(nextCov) * kCoverageLevels + 127u) / 255u;
                if (nextCov > 0 && nextLevel == 0)
                    nextLevel = 1u;
                if (nextLevel != level)
                    break;
                ++run;
            }

            const int32_t dstX = inkDstX + static_cast<int32_t>(x);
            const int32_t clipLeft = (std::max)(dstX, metrics.boxX);
            const int32_t clipRight = (std::min)(dstX + static_cast<int32_t>(run), metrics.boxX + static_cast<int32_t>(boxWidth));
            if (clipRight > clipLeft)
            {
                VkClearRect rect{};
                rect.rect.offset = {clipLeft, dstY};
                rect.rect.extent = {static_cast<uint32_t>(clipRight - clipLeft), 1u};
                rect.baseArrayLayer = 0;
                rect.layerCount = 1;
                levelRects[level].push_back(rect);
            }
            x += run;
        }
    }

    for (uint32_t level = 1u; level <= kCoverageLevels; ++level)
    {
        if (levelRects[level].empty())
            continue;
        CoverageBatch batch;
        batch.attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        batch.attachment.colorAttachment = 0;
        batch.attachment.clearValue = blendedCoverageColor(level);
        batch.rects = std::move(levelRects[level]);
        fresh.batches.push_back(std::move(batch));
    }

    return fresh;
}

inline const Cache& cache(VkExtent2D extent)
{
    static Cache cached;
    if (cached.extent.width == extent.width && cached.extent.height == extent.height)
        return cached;

    cached = buildCacheForTestName(extent, testName());
    return cached;
}

// Records the label into frame.view. Call after every readback of the displayed
// image and before the presenter's endFrame, on the same command buffer. The image
// must already be in COLOR_ATTACHMENT_OPTIMAL, as the harness leaves it.
inline void record(VkCommandBuffer cmd, VkImage image, VkImageView view, VkExtent2D extent)
{
    const Cache& cached = cache(extent);
    if (!cached.fits)
        return;

    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dependency);

    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &rendering);

    VkClearAttachment dark{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
    dark.clearValue.color = {{kBgR, kBgG, kBgB, 1.0f}};
    vkCmdClearAttachments(cmd, 1, &dark, 1, &cached.backing);

    for (const CoverageBatch& batch : cached.batches)
    {
        vkCmdClearAttachments(
            cmd,
            1,
            &batch.attachment,
            static_cast<uint32_t>(batch.rects.size()),
            batch.rects.data());
    }
    vkCmdEndRendering(cmd);
}
}
}
#endif
