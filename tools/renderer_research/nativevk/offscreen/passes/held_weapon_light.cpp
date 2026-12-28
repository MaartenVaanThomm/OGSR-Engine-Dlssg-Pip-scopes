// Pass "held_weapon_light": game/local_lights on held-weapon depth (<= 0.02),
// where R4 picks a light volume by the pixel's ray at the world near plane
// (point Q) instead of by the surface point P. Per light: the accumulation
// without the camera depth is the world picture (scored by local_lights); with
// it, the top half is at depth 0.02 and may only lose pixels, which the CPU
// decides here, and the bottom half at 0.0201 must not change by a bit.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "local_harness.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
using namespace local_harness;

constexpr float kHeld = 0.02f, kWorld = 0.0201f;
constexpr float kNear = 0.1f; // -projection[3][2] / projection[2][2] of the harness
constexpr float kShift = 0.015f;

enum class Keep
{
    No,
    Yes,
    Edge // too close to the rule's boundary to score
};

struct Case
{
    const char* name;
    level_lighting::Kind kind;
    float position[3];
    float direction[3]; // unit; unused by a point light
    float range;
    float cosHalf;
    bool removes, keeps; // held pixels the case must take away and must leave
};

// The rule of the issue, restated: view = identity and N = (0, 0, -1).
Keep keep(const Case& c, float px, float py)
{
    const float P[3]{px, py, local_fixture::kReceiverZ};
    float q[3], p[3];
    for (int i = 0; i < 3; ++i)
    {
        q[i] = P[i] * (kNear / P[2]) - c.position[i];
        p[i] = P[i] - c.position[i];
    }
    p[2] -= kShift;
    const float distance = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    if (c.kind == level_lighting::Kind::Spot) // a flat-based cone: the range is along the axis
    {
        const float axial = q[0] * c.direction[0] + q[1] * c.direction[1] + q[2] * c.direction[2];
        return axial <= c.range && axial >= c.cosHalf * distance ? Keep::Yes : Keep::No;
    }
    if (distance > c.range)
        return Keep::No;
    if (c.kind == level_lighting::Kind::OmniFace)
    {
        int axis = 0;
        if (std::abs(q[1]) > std::abs(q[0]) && std::abs(q[1]) >= std::abs(q[2]))
            axis = 1;
        else if (std::abs(q[2]) > std::abs(q[0]) && std::abs(q[2]) > std::abs(q[1]))
            axis = 2;
        const float along = q[axis] < 0.f ? -p[axis] : p[axis];
        if (std::abs(along) < 0.02f)
            return Keep::Edge;
        return along > 0.f ? Keep::Yes : Keep::No;
    }
    return Keep::Yes;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    using level_lighting::Kind;
    const Case cases[]{
        // Q lies on the light's -X face; the surface is in front of that face's plane for x < 2.
        {"six_face", Kind::OmniFace, {2.f, 0.f, 1.f}, {0.f, 0.f, 1.f}, 20.f, 0.f, true, true},
        // The surface is inside the cone, Q is behind the light.
        {"spot_q_outside_cone", Kind::Spot, {0.f, 0.f, 2.f}, {0.f, 0.f, 1.f}, 20.f, 0.7071068f, true, false},
        // Q is inside a wide cone, 1.1 along the axis, but more than the range away from the light.
        {"spot_q_past_radius", Kind::Spot, {8.1f, 0.f, -1.f}, {0.f, 0.f, 1.f}, 8.f, 0.05f, false, true},
        // Q is inside the cone, 4 along the axis: past the range of 3.5.
        {"spot_q_past_base", Kind::Spot, {4.f, 0.f, 4.f}, {-1.f, 0.f, 0.f}, 3.5f, 0.3f, true, false},
        {"point_q_outside_range", Kind::Point, {0.f, 0.f, 4.f}, {}, 2.5f, 0.f, true, false},
        {"point_q_inside_range", Kind::Point, {0.f, 0.f, 2.f}, {}, 10.f, 0.f, false, true},
    };

    Harness harness(device);
    std::vector<float> depth(kPixels, kWorld);
    std::fill(depth.begin(), depth.begin() + kPixels / 2, kHeld);
    const Plane camera(device, VK_FORMAT_R32_SFLOAT, depth.data(), kPixels * 4);

    bool passed = true;
    std::vector<uint8_t> outputs;
    for (const Case& c : cases)
    {
        level_lighting::Light light{};
        std::memcpy(light.position, c.position, sizeof(light.position));
        light.range = c.range;
        light.invRange2 = 1.f / ((.95f * c.range) * (.95f * c.range));
        light.kind = c.kind;
        if (c.kind != Kind::Point)
        {
            std::memcpy(light.direction, c.direction, sizeof(light.direction));
            light.cosHalf = c.cosHalf;
        }
        light.color[0] = light.color[1] = light.color[2] = 1.f;
        light.specular = 0.3f;
        const auto render = [&](bool cameraDepth) {
            return harness.render(Control::None, [&](gamevk::LocalLightInputs& in) {
                in.lights = &light;
                in.lightCount = 1;
                in.local = nullptr;
                if (cameraDepth)
                    in.cameraDepth = camera.view;
            });
        };
        const std::vector<uint8_t> world = render(false), ruled = render(true);
        outputs.insert(outputs.end(), ruled.begin(), ruled.end());

        uint32_t wrong = 0, removed = 0, kept = 0, edge = 0;
        static constexpr uint8_t kClear[8]{};
        for (uint32_t y = 0; y < kHeight; ++y)
            for (uint32_t x = 0; x < kWidth; ++x)
            {
                const size_t at = size_t{y} * kWidth + x;
                const bool same = !std::memcmp(&ruled[at * 8], &world[at * 8], 8);
                if (y >= kHeight / 2)
                {
                    wrong += !same;
                    continue;
                }
                const bool lit = std::memcmp(&world[at * 8], kClear, 8) != 0;
                const float ndcX = (x + 0.5f) / kWidth * 2.f - 1.f, ndcY = 1.f - (y + 0.5f) / kHeight * 2.f;
                const Keep expected = keep(c, ndcX * local_fixture::kReceiverZ / local_fixture::kProjectionX,
                    ndcY * local_fixture::kReceiverZ / local_fixture::kProjectionY);
                if (!lit)
                    wrong += !same;
                else if (expected == Keep::Edge)
                    ++edge;
                else if (expected == Keep::Yes)
                    kept += same, wrong += !same;
                else
                {
                    const bool cleared = !std::memcmp(&ruled[at * 8], kClear, 8);
                    removed += cleared, wrong += !cleared;
                }
            }
        const bool ok = !wrong && (c.removes ? removed >= 500 : !removed) && (c.keeps ? kept >= 500 : !kept);
        std::printf("held_weapon_light: %s removed=%u kept=%u edge=%u wrong=%u %s\n", c.name, removed, kept, edge,
            wrong, ok ? "ok" : "BAD");
        passed &= ok;
    }

    offscreen::write(device, "accum.rgba16f", outputs.data(), outputs.size());
    return {passed, offscreen::hash(outputs.data(), outputs.size())};
}
}

HOST_PASS(held_weapon_light, run);
