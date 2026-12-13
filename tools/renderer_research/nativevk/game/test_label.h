// R5 Vulkan test label overlay. glm-5.3-flash (Z.ai, T3 Code sub-agent), 13 December 2026.
//
// Implements the shared test-build label agreement (docs/VULKAN_NATIVE_HANDOFF.md,
// "Test-build and video labels"): an inset top-left "R5 Vulkan / <test>" label in
// white over an opaque dark backing. Everything compiles out unless the coordinator
// builds with OGSR_VK_TEST_LABEL, so shipping builds are unaffected.
//
// Design constraints taken from the harness (ui.cpp, world.cpp) and the agreement:
//   - no GDI, no external assets, no new GPU resources: the label is drawn with two
//     batched vkCmdClearAttachments calls (one dark backing rect, then the white
//     glyph rects) inside a separate dynamic rendering instance with LOAD/STORE only;
//   - a tiny original 4x6 bitmap font covering ASCII lowercase, uppercase, digits,
//     space, hyphen, period and slash; scale = height / 360 makes the 6-row glyph
//     cell 24 px tall at 1440p (cap height 20 px), and the overlay is skipped when
//     the extent cannot fit the backing;
//   - the test name comes from OGSR_VK_TEST_NAME, read once per process, sanitized
//     to a short safe ASCII identifier, defaulting to "N4 materials" when absent;
//   - backing and glyph rectangles are cached per swapchain extent;
//   - the label records after the clean comparison/loading readbacks (UI
//     recordReadback, World::State::copyPlanes) and before endFrame, so captures
//     stay clean. A synchronization2 barrier waits on prior color attachment writes
//     plus transfer reads, enables color attachment read/write and keeps the
//     existing COLOR_ATTACHMENT_OPTIMAL layout, matching ui.cpp/world.cpp conventions.
#pragma once

#if defined(OGSR_VK_TEST_LABEL)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace gamevk
{
namespace testlabel
{
// 4x6 pixel glyphs, one nibble per row from the top; bit 3 of a nibble is the
// leftmost pixel. Caps and ascenders span rows 0-4, x-height rows 1-4, descenders
// row 5. Original design for this overlay.
struct Glyph
{
    char symbol;
    uint8_t rows[6];
};

inline constexpr Glyph glyphs[] = {
    {'A', {0x6, 0x9, 0x9, 0xF, 0x9, 0x0}}, {'B', {0xE, 0x9, 0xE, 0x9, 0xE, 0x0}},
    {'C', {0x7, 0x8, 0x8, 0x8, 0x7, 0x0}}, {'D', {0xE, 0x9, 0x9, 0x9, 0xE, 0x0}},
    {'E', {0xF, 0x8, 0xE, 0x8, 0xF, 0x0}}, {'F', {0xF, 0x8, 0xE, 0x8, 0x8, 0x0}},
    {'G', {0x7, 0x8, 0xB, 0x9, 0x7, 0x0}}, {'H', {0x9, 0x9, 0xF, 0x9, 0x9, 0x0}},
    {'I', {0xE, 0x4, 0x4, 0x4, 0xE, 0x0}}, {'J', {0x1, 0x1, 0x1, 0x9, 0x6, 0x0}},
    {'K', {0x9, 0xA, 0xC, 0xA, 0x9, 0x0}}, {'L', {0x8, 0x8, 0x8, 0x8, 0xF, 0x0}},
    {'M', {0x9, 0xF, 0x9, 0x9, 0x9, 0x0}}, {'N', {0x9, 0xD, 0xB, 0x9, 0x9, 0x0}},
    {'O', {0x6, 0x9, 0x9, 0x9, 0x6, 0x0}}, {'P', {0xE, 0x9, 0xE, 0x8, 0x8, 0x0}},
    {'Q', {0x6, 0x9, 0x9, 0xA, 0x5, 0x0}}, {'R', {0xE, 0x9, 0xE, 0xA, 0x9, 0x0}},
    {'S', {0x7, 0x8, 0x6, 0x1, 0xE, 0x0}}, {'T', {0xF, 0x2, 0x2, 0x2, 0x2, 0x0}},
    {'U', {0x9, 0x9, 0x9, 0x9, 0x6, 0x0}}, {'V', {0x9, 0x9, 0x9, 0x6, 0x2, 0x0}},
    {'W', {0x9, 0x9, 0x9, 0xA, 0x5, 0x0}}, {'X', {0x9, 0x5, 0x6, 0x5, 0x9, 0x0}},
    {'Y', {0x9, 0x9, 0x6, 0x2, 0x2, 0x0}}, {'Z', {0xF, 0x2, 0x6, 0x8, 0xF, 0x0}},
    {'a', {0x0, 0x6, 0x9, 0x9, 0xF, 0x0}}, {'b', {0x8, 0xE, 0x9, 0x9, 0xE, 0x0}},
    {'c', {0x0, 0x6, 0x8, 0x8, 0x6, 0x0}}, {'d', {0x1, 0x7, 0x9, 0x9, 0x7, 0x0}},
    {'e', {0x0, 0x6, 0x9, 0xF, 0x6, 0x0}}, {'f', {0x3, 0xE, 0x2, 0x2, 0x2, 0x0}},
    {'g', {0x0, 0x6, 0x9, 0x9, 0x6, 0xC}}, {'h', {0x8, 0xE, 0x9, 0x9, 0x9, 0x0}},
    {'i', {0x2, 0x0, 0x2, 0x2, 0x2, 0x0}}, {'j', {0x1, 0x0, 0x1, 0x1, 0x1, 0x3}},
    {'k', {0x8, 0xA, 0xC, 0xA, 0x9, 0x0}}, {'l', {0x8, 0x8, 0x8, 0x8, 0x8, 0x0}},
    {'m', {0x0, 0xF, 0xB, 0xD, 0x9, 0x0}}, {'n', {0x0, 0xE, 0x9, 0x9, 0x9, 0x0}},
    {'o', {0x0, 0x6, 0x9, 0x9, 0x6, 0x0}}, {'p', {0x0, 0xE, 0x9, 0x9, 0xE, 0x8}},
    {'q', {0x0, 0x7, 0x9, 0x9, 0x7, 0x1}}, {'r', {0x0, 0xC, 0xA, 0x8, 0x8, 0x0}},
    {'s', {0x0, 0x7, 0x8, 0x6, 0xE, 0x0}}, {'t', {0x2, 0x7, 0x2, 0x2, 0x3, 0x0}},
    {'u', {0x0, 0x9, 0x9, 0x9, 0x7, 0x0}}, {'v', {0x0, 0x9, 0x9, 0x6, 0x2, 0x0}},
    {'w', {0x0, 0x9, 0x9, 0xA, 0x5, 0x0}}, {'x', {0x0, 0x9, 0x6, 0x6, 0x9, 0x0}},
    {'y', {0x0, 0x9, 0x9, 0x7, 0x1, 0x6}}, {'z', {0x0, 0xF, 0x2, 0x4, 0xF, 0x0}},
    {'0', {0x6, 0x9, 0x9, 0x9, 0x6, 0x0}}, {'1', {0x4, 0xC, 0x4, 0x4, 0xE, 0x0}},
    {'2', {0x6, 0x9, 0x2, 0x4, 0xF, 0x0}}, {'3', {0xE, 0x1, 0x6, 0x1, 0xE, 0x0}},
    {'4', {0x9, 0x9, 0xF, 0x1, 0x1, 0x0}}, {'5', {0xF, 0x8, 0xE, 0x1, 0xE, 0x0}},
    {'6', {0x6, 0x8, 0xE, 0x9, 0x6, 0x0}}, {'7', {0xF, 0x1, 0x2, 0x2, 0x2, 0x0}},
    {'8', {0x6, 0x9, 0x6, 0x9, 0x6, 0x0}}, {'9', {0x6, 0x9, 0x7, 0x1, 0x6, 0x0}},
    {' ', {0x0, 0x0, 0x0, 0x0, 0x0, 0x0}}, {'-', {0x0, 0x0, 0xF, 0x0, 0x0, 0x0}},
    {'.', {0x0, 0x0, 0x0, 0x0, 0x6, 0x0}}, {'/', {0x1, 0x2, 0x4, 0x4, 0x8, 0x0}},
};

inline const Glyph* findGlyph(char symbol)
{
    for (const Glyph& glyph : glyphs)
        if (glyph.symbol == symbol) return &glyph;
    return nullptr;
}

// OGSR_VK_TEST_NAME is read once, on first use: the launcher's short test name,
// shared with the mutex owner label. Anything outside the label alphabet is
// dropped, surrounding spaces are trimmed, long or empty values fall back to the
// default so a hostile or broken launcher value cannot widen the overlay.
inline std::string readTestName()
{
    constexpr char defaultName[] = "N4 materials";
    constexpr DWORD rawLimit = 32;
    char raw[rawLimit]{};
    const DWORD length = GetEnvironmentVariableA("OGSR_VK_TEST_NAME", raw, rawLimit);
    std::string name;
    if (length && length < rawLimit)
    {
        for (DWORD i = 0; i < length; ++i)
        {
            const char c = raw[i];
            const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == ' ' || c == '-' || c == '.' || c == '/';
            if (allowed) name.push_back(c);
        }
        while (!name.empty() && name.front() == ' ') name.erase(name.begin());
        while (!name.empty() && name.back() == ' ') name.pop_back();
    }
    return name.empty() ? std::string(defaultName) : name;
}

inline const std::string& testName()
{
    static const std::string name = readTestName();
    return name;
}

struct Cache
{
    VkExtent2D extent{};
    bool fits = false;
    std::vector<VkClearRect> backing;
    std::vector<VkClearRect> glyphs;
};

inline const Cache& cache(VkExtent2D extent)
{
    static Cache cached;
    if (cached.extent.width == extent.width && cached.extent.height == extent.height) return cached;

    Cache fresh;
    fresh.extent = extent;
    const uint32_t scale = std::max(1u, extent.height / 360);
    const std::string text = "R5 Vulkan / " + testName();
    const uint32_t textWidth = (static_cast<uint32_t>(text.size()) * 5 - 1) * scale;
    const uint32_t textHeight = 6 * scale;
    const uint32_t inset = std::max(4u, 2 * scale);
    const VkRect2D area{{static_cast<int32_t>(inset), static_cast<int32_t>(inset)},
        {textWidth + 2 * inset, textHeight + 2 * inset}};
    const bool fits = textWidth &&
        static_cast<uint64_t>(area.offset.x) + area.extent.width <= extent.width &&
        static_cast<uint64_t>(area.offset.y) + area.extent.height <= extent.height;
    if (fits)
    {
        fresh.fits = true;
        fresh.backing.push_back({area, 0, 1});
        int32_t x = area.offset.x + static_cast<int32_t>(inset);
        for (const char symbol : text)
        {
            const Glyph* glyph = findGlyph(symbol);
            if (glyph)
            {
                for (uint32_t row = 0; row < 6; ++row)
                {
                    uint32_t column = 0;
                    while (column < 4)
                    {
                        if (!((glyph->rows[row] >> (3 - column)) & 1))
                        {
                            ++column;
                            continue;
                        }
                        uint32_t run = 1;
                        while (column + run < 4 && ((glyph->rows[row] >> (3 - column - run)) & 1)) ++run;
                        VkClearRect rect{};
                        rect.rect.offset = {x + static_cast<int32_t>(column * scale),
                            static_cast<int32_t>(area.offset.y + inset + row * scale)};
                        rect.rect.extent = {run * scale, scale};
                        rect.baseArrayLayer = 0;
                        rect.layerCount = 1;
                        fresh.glyphs.push_back(rect);
                        column += run;
                    }
                }
            }
            x += static_cast<int32_t>(5 * scale);
        }
    }
    cached = std::move(fresh);
    return cached;
}

// Records the label into frame.view. Call after every readback of the displayed
// image and before the presenter's endFrame, on the same command buffer. The image
// must already be in COLOR_ATTACHMENT_OPTIMAL, as the harness leaves it.
inline void record(VkCommandBuffer cmd, VkImage image, VkImageView view, VkExtent2D extent)
{
    const Cache& cached = cache(extent);
    if (!cached.fits) return;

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
    dark.clearValue.color = {{0.04f, 0.06f, 0.09f, 1.0f}};
    vkCmdClearAttachments(cmd, 1, &dark, static_cast<uint32_t>(cached.backing.size()), cached.backing.data());
    VkClearAttachment white{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
    white.clearValue.color = {{1.0f, 1.0f, 1.0f, 1.0f}};
    vkCmdClearAttachments(cmd, 1, &white, static_cast<uint32_t>(cached.glyphs.size()), cached.glyphs.data());
    vkCmdEndRendering(cmd);
}
}
}
#endif
