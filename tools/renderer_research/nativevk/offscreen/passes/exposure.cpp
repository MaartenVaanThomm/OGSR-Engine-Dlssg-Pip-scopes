// Pass "exposure": six frames of exposure_fixture.h through game/exposure.cpp.
// Every step of every frame is compared with the CPU, then planted faults must
// be seen.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
#include "host.h"

#include "display_image.h"
#include "exposure.h"
#include "exposure_fixture.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace fx = exposure_fixture;

namespace
{
constexpr VkImageLayout kWrite = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

std::map<std::string, double> tolerances()
{
    std::ifstream file(EXPOSURE_TOLERANCE);
    std::map<std::string, double> values;
    for (std::string line; std::getline(file, line);)
        if (!line.empty() && line[0] != '#')
            values[line.substr(0, line.find(' '))] = std::stod(line.substr(line.find(' ') + 1));
    if (values.size() != 9)
        throw std::runtime_error("exposure tolerance file is incomplete");
    return values;
}

struct Measured
{
    std::vector<uint8_t> bloom, lum64, lum8, mapped[2]; // mapped: ACES, then without
    float scale = 0.f;
};

enum class Order
{
    R4,
    TonemapFirst // tone map before the exposure chain, from the second frame
};

std::vector<Measured> draw(const offscreen::Device& device, const gamevk::ExposureFaults& faults, Order order)
{
    std::vector<std::unique_ptr<pass_common::Image>> scenes;
    for (uint32_t n = 0; n < fx::kFrames; ++n)
    {
        const std::vector<uint16_t> texels = fx::scene(n);
        scenes.push_back(std::make_unique<pass_common::Image>(device, VK_FORMAT_R16G16B16A16_SFLOAT, fx::kWidth,
            fx::kHeight, texels.data(), texels.size() * 2));
    }
    constexpr VkExtent2D extent{fx::kWidth, fx::kHeight};
    gamevk::Exposure exposure(device.physical, device.device, faults);
    gamevk::Tonemap tonemap(device.physical, device.device);
    const gamevk::Target output(device.physical, device.device, VK_FORMAT_R16G16B16A16_SFLOAT, fx::kWidth,
        fx::kHeight);
    device.submit([&](VkCommandBuffer command) { output.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kWrite); });

    gamevk::ExposureInputs inputs{};
    std::memcpy(inputs.middleGray, fx::kMiddleGray, sizeof(inputs.middleGray));
    std::vector<Measured> out;
    for (uint32_t n = 0; n < fx::kFrames; ++n)
    {
        exposure.prepare(scenes[n]->view(), extent);
        tonemap.prepare(scenes[n]->view(), exposure);
        const uint32_t index = exposure.current();
        const auto map = [&](uint32_t flags) {
            const gamevk::TonemapInputs t{fx::kExposure, fx::kSaturation,
                {fx::kGrading[0], fx::kGrading[1], fx::kGrading[2]}, flags};
            device.submit([&](VkCommandBuffer command) { tonemap.record(command, t, index, output.view(), extent); });
            return offscreen::readback(device, output, kWrite);
        };
        Measured m;
        // The scale images get their clear in the first record(), so the
        // planted order starts with the second frame.
        const bool early = order == Order::TonemapFirst && n > 0;
        if (early)
            m.mapped[0] = map(1);
        device.submit([&](VkCommandBuffer command) { exposure.record(command, inputs); });
        if (!early)
            m.mapped[0] = map(1);
        m.mapped[1] = map(0);
        m.bloom = offscreen::readback(device, exposure.bloom(), kRead);
        m.lum64 = offscreen::readback(device, exposure.luminance64(), kRead);
        m.lum8 = offscreen::readback(device, exposure.luminance8(), kRead);
        const std::vector<uint8_t> scale = offscreen::readback(device, exposure.scale(index), kRead);
        std::memcpy(&m.scale, scale.data(), 4);
        out.push_back(std::move(m));
        exposure.swap();
    }
    return out;
}

uint32_t wrongPixels(const std::vector<uint8_t>& got, const std::vector<uint16_t>& scene, float scale, bool aces,
    std::map<std::string, double>& t)
{
    uint32_t wrong = 0;
    for (size_t p = 0; p < size_t(fx::kWidth) * fx::kHeight; ++p)
    {
        uint16_t half[4];
        std::memcpy(half, got.data() + p * 8, 8);
        const fx::Color want = fx::tonemap(
            {fx::fromHalf(scene[p * 4]), fx::fromHalf(scene[p * 4 + 1]), fx::fromHalf(scene[p * 4 + 2])}, scale, aces);
        bool bad = fx::fromHalf(half[3]) != fx::fromHalf(scene[p * 4 + 3]);
        for (int c = 0; c < 3; ++c)
            bad |= !(std::fabs(fx::fromHalf(half[c]) - want[c]) <=
                t["tonemap_absolute"] + t["tonemap_relative"] * want[c]);
        wrong += bad;
    }
    return wrong;
}

// Channels of an RGBA16F image further than allowed from the expectation.
uint32_t misses(const std::vector<uint8_t>& bytes, const std::vector<std::array<float, 4>>& want, double allowed)
{
    uint32_t count = 0;
    for (size_t p = 0; p < want.size(); ++p)
        for (int c = 0; c < 4; ++c)
        {
            uint16_t half;
            std::memcpy(&half, bytes.data() + p * 8 + c * 2, 2);
            count += !(std::fabs(fx::fromHalf(half) - want[p][c]) <= allowed);
        }
    return count;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    std::map<std::string, double> t = tolerances();
    const std::vector<fx::Frame> expected = fx::frames();

    const std::vector<Measured> got = draw(device, {}, Order::R4);
    for (uint32_t n = 0; n < fx::kFrames; ++n)
    {
        const fx::Frame& e = expected[n];
        const Measured& m = got[n];
        uint32_t bloom = 0, lum = 0;
        for (size_t p = 0; p < 256 * 256; ++p)
            for (int c = 0; c < 3; ++c)
                bloom += std::abs(int(m.bloom[p * 4 + c]) - int(e.bloom[p * 3 + c])) > t["bloom_codes"];
        const double allowed = t[n ? "luminance_absolute" : "flat_luminance_absolute"];
        for (const auto& [bytes, want] : {std::pair{&m.lum64, &e.lum64}, std::pair{&m.lum8, &e.lum8}})
            lum += misses(*bytes, *want, allowed);
        const bool scaleOk = std::fabs(m.scale - e.scale) <= t["scale_relative"] * e.scale;
        const std::vector<uint16_t> scene = fx::scene(n);
        const uint32_t aces = wrongPixels(m.mapped[0], scene, e.scale, true, t);
        const uint32_t plain = wrongPixels(m.mapped[1], scene, e.scale, false, t);
        const bool ok = !bloom && !lum && scaleOk && !aces && !plain;
        std::printf("exposure: frame %u bloom_wrong=%u luminance_wrong=%u scale=%.5f expected=%.5f "
                    "aces_wrong=%u plain_wrong=%u %s\n",
            n, bloom, lum, m.scale, e.scale, aces, plain, ok ? "ok" : "BAD");
        outcome.passed &= ok;
        for (const auto* bytes : {&m.bloom, &m.lum64, &m.lum8, &m.mapped[0], &m.mapped[1]})
            outcome.digest = offscreen::hash(bytes->data(), bytes->size(), outcome.digest);
        outcome.digest = offscreen::hash(&m.scale, 4, outcome.digest);
        const std::string name = "frame" + std::to_string(n);
        offscreen::write(device, name + ".scale.r32f", &m.scale, 4);
        offscreen::write(device, name + ".aces.rgba16f", m.mapped[0].data(), m.mapped[0].size());
        offscreen::write(device, name + ".plain.rgba16f", m.mapped[1].data(), m.mapped[1].size());
    }

    const struct
    {
        const char* name;
        gamevk::ExposureFaults faults;
    } controls[]{{"last_frames_scale", {true, false, false}}, {"wrong_order", {false, false, true}}};
    for (const auto& control : controls)
    {
        const std::vector<Measured> bad = draw(device, control.faults, Order::R4);
        double worst = 0.;
        for (uint32_t n = 0; n < fx::kFrames; ++n)
            worst = std::max(worst, std::fabs(double(bad[n].scale) - expected[n].scale) / expected[n].scale);
        const bool seen = worst >= t["control_ratio"] * t["scale_relative"];
        std::printf("exposure: control %s worst_scale_error=%.4f %s\n", control.name, worst, seen ? "seen" : "MISSED");
        outcome.passed &= seen;
    }
    {
        // A wider bloom image keeps what R4 rounds away.
        const std::vector<Measured> bad = draw(device, {false, true, false}, Order::R4);
        const uint32_t wrong = misses(bad[0].lum64, expected[0].lum64, t["flat_control_absolute"]);
        const bool seen = wrong == 64 * 64 * 4;
        std::printf("exposure: control wide_bloom wrong_values=%u %s\n", wrong, seen ? "seen" : "MISSED");
        outcome.passed &= seen;
    }
    {
        // Tone mapping before the adaptation reads an older frame's scale.
        const std::vector<Measured> bad = draw(device, {}, Order::TonemapFirst);
        uint32_t worst = 0;
        for (uint32_t n = 1; n < fx::kFrames; ++n)
            worst = std::max(worst, wrongPixels(bad[n].mapped[0], fx::scene(n), expected[n].scale, true, t));
        const bool seen = worst >= t["min_control_pixels"];
        std::printf("exposure: control tonemap_first wrong_pixels=%u %s\n", worst, seen ? "seen" : "MISSED");
        outcome.passed &= seen;
    }
    return outcome;
}
}

HOST_PASS(exposure, run);
