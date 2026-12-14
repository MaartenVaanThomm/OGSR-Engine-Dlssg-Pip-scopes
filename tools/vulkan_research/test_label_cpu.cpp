// CPU-only unit tests for test_label.h (OGSR_VK_TEST_LABEL).
// Gemini 4 Hydrogen (Medium), December 2026.

#ifndef OGSR_VK_TEST_LABEL
#define OGSR_VK_TEST_LABEL
#endif

#include "test_label.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void testLayoutAndScaling()
{
    const auto m1440 = gamevk::testlabel::computeLayoutMetrics({2560, 1440});
    require(m1440.fits, "1440p layout must fit");
    require(m1440.boxX == 8 && m1440.boxY == 4, "1440p inset must be (8, 4)");
    require(m1440.boxHeight == 46, "1440p height must be 46");
    require(m1440.emPx == 36, "1440p em height must be 36");
    require(m1440.padX == 14, "1440p horizontal padding must be 14");

    const auto m720 = gamevk::testlabel::computeLayoutMetrics({1280, 720});
    require(m720.fits, "720p layout must fit");
    require(m720.boxX == 4 && m720.boxY == 2, "720p inset must scale to (4, 2)");
    require(m720.boxHeight == 23, "720p height must scale to 23");
    require(m720.emPx == 18, "720p em height must scale to 18");
    require(m720.padX == 7, "720p horizontal padding must scale to 7");

    const auto m1080 = gamevk::testlabel::computeLayoutMetrics({1920, 1080});
    require(m1080.fits, "1080p layout must fit");
    require(m1080.boxX == 6 && m1080.boxY == 3, "1080p inset must scale to (6, 3)");
    require(m1080.emPx == 27, "1080p em height must scale to 27");

    require(!gamevk::testlabel::computeLayoutMetrics({0, 0}).fits, "0x0 must not fit");
    require(!gamevk::testlabel::computeLayoutMetrics({16, 16}).fits, "16x16 must not fit");
    require(!gamevk::testlabel::computeLayoutMetrics({120, 40}).fits, "120x40 must not fit");
}

void testSanitizationAndFallback()
{
    require(gamevk::testlabel::sanitizeTestName("") == "N6 vulkan-native", "empty name fallback");
    require(gamevk::testlabel::sanitizeTestName("   !@#$%^&*()  ") == "N6 vulkan-native", "invalid chars fallback");
    require(gamevk::testlabel::sanitizeTestName("  N6-cordon.v1/walk  ") == "N6-cordon.v1/walk", "allowed alphabet preserved");
    require(gamevk::testlabel::sanitizeTestName("abcdefghijklmnopqrstuvwxyz0123456789").size() <= gamevk::testlabel::kMaxTestNameChars,
        "test name length capped");

    _putenv_s("OGSR_VK_TEST_NAME", "");
    require(gamevk::testlabel::testName() == "N6 vulkan-native", "direct-run fallback when env unset");
}

void testAntialiasAndBatches()
{
    const auto ink = gamevk::testlabel::rasterizeTextGdi(L"R5 Vulkan / N6 vulkan-native", 36);
    require(ink.width > 100 && ink.height > 15 && ink.height < 46, "1440p ink box dimensions plausible");
    require(ink.hasIntermediateCoverage, "ANTIALIASED_QUALITY must produce intermediate coverage");

    const auto cached1440 = gamevk::testlabel::buildCacheForTestName({2560, 1440}, "N6 vulkan-native");
    require(cached1440.fits, "1440p cache must fit");
    require(cached1440.renderedText == "R5 Vulkan / N6 vulkan-native", "exact label text");
    require(cached1440.backing.rect.offset.x == 8 && cached1440.backing.rect.offset.y == 4, "1440p backing offset");
    require(cached1440.backing.rect.extent.height == 46, "1440p backing height");
    require(cached1440.backing.rect.extent.width == ink.width + 28, "1440p backing width fits ink + 2*padX");
    require(cached1440.batches.size() >= 8 && cached1440.batches.size() <= gamevk::testlabel::kCoverageLevels,
        "coverage batching should use multiple quantized levels");

    bool sawFullWhite = false;
    bool sawIntermediate = false;
    for (const auto& batch : cached1440.batches)
    {
        const auto& c = batch.attachment.clearValue.color.float32;
        require(std::fabs(c[3] - 1.0f) < 1e-6f, "coverage batch alpha must be 1.0");
        require(c[0] >= gamevk::testlabel::kBgR - 1e-6f && c[0] <= 1.0f + 1e-6f, "R within [bg, 1]");
        require(c[1] >= gamevk::testlabel::kBgG - 1e-6f && c[1] <= 1.0f + 1e-6f, "G within [bg, 1]");
        require(c[2] >= gamevk::testlabel::kBgB - 1e-6f && c[2] <= 1.0f + 1e-6f, "B within [bg, 1]");
        require(c[0] <= c[1] + 1e-6f && c[1] <= c[2] + 1e-6f, "color channels preserve #0E1116 -> white ordering");
        if (c[0] > 0.99f && c[1] > 0.99f && c[2] > 0.99f)
            sawFullWhite = true;
        else
            sawIntermediate = true;

        for (const auto& r : batch.rects)
        {
            require(r.rect.extent.height == 1 && r.rect.extent.width >= 1, "horizontal 1px-tall runs");
            require(r.rect.offset.x >= cached1440.backing.rect.offset.x, "rect left inside backing");
            require(r.rect.offset.y >= cached1440.backing.rect.offset.y, "rect top inside backing");
            require(r.rect.offset.x + static_cast<int32_t>(r.rect.extent.width) <=
                    cached1440.backing.rect.offset.x + static_cast<int32_t>(cached1440.backing.rect.extent.width),
                "rect right inside backing");
            require(r.rect.offset.y + static_cast<int32_t>(r.rect.extent.height) <=
                    cached1440.backing.rect.offset.y + static_cast<int32_t>(cached1440.backing.rect.extent.height),
                "rect bottom inside backing");
        }
    }
    require(sawFullWhite && sawIntermediate, "must contain both full-white and antialiased intermediate batches");
}

void testWidthBoundingAndCache()
{
    const auto narrow = gamevk::testlabel::buildCacheForTestName({320, 1440}, "very-long-test-name-0123456789");
    require(narrow.fits, "320x1440 should fit after width truncation");
    require(narrow.backing.rect.extent.width <= 304, "narrow box width must be bounded inside extent");
    require(narrow.renderedText.rfind("R5 Vulkan", 0) == 0, "truncated label keeps R5 Vulkan prefix");

    const auto tooNarrow = gamevk::testlabel::buildCacheForTestName({64, 1440}, "N6 vulkan-native");
    require(!tooNarrow.fits, "64x1440 cannot fit and must safely skip");

    const auto& c1 = gamevk::testlabel::cache({2560, 1440});
    const auto& c2 = gamevk::testlabel::cache({2560, 1440});
    require(&c1 == &c2, "cache must reuse result for same extent");
    require(c1.extent.width == 2560 && c1.extent.height == 1440, "cache extent matches 1440p");

    const auto& c3 = gamevk::testlabel::cache({1280, 720});
    require(c3.extent.width == 1280 && c3.extent.height == 720 && c3.fits, "cache updates on extent change to 720p");
    require(c3.backing.rect.offset.x == 4 && c3.backing.rect.offset.y == 2 && c3.backing.rect.extent.height == 23,
        "720p cached backing matches scaled geometry");
}

void testMissingFontFailsExplicitly()
{
    bool threw = false;
    try
    {
        (void)gamevk::testlabel::rasterizeTextGdi(L"R5 Vulkan / test", 36, L"MissingFont_DoesNotExist_999");
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }
    require(threw, "missing font must throw explicitly without pixel fallback");
}
} // namespace

int main()
{
    testLayoutAndScaling();
    testSanitizationAndFallback();
    testAntialiasAndBatches();
    testWidthBoundingAndCache();
    testMissingFontFailsExplicitly();
    std::cout << "test_label_cpu: all checks passed\n";
    return 0;
}
