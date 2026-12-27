// hud_scope as the artwork role. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
#include "mini_test.h"
#include "../ogsr_engine/Include/level_ui_hud_scope.h"

#include <array>

namespace
{
using level_ui::Vertex;
namespace hs = level_ui_hud_scope;

// A full quad whose four corners differ in every colour channel.
std::vector<Vertex> Quad(float width, float height, float u0 = 0.f, float u1 = 1.f)
{
    const Vertex a{0.f, 0.f, 0xff102030u, u0, 0.f}, b{width, 0.f, 0xff902030u, u1, 0.f};
    const Vertex c{0.f, height, 0xff1020f0u, u0, 1.f}, d{width, height, 0xff90e0f0u, u1, 1.f};
    return {a, b, c, c, b, d};
}

struct Sample { int hits = 0; float u = 0, v = 0; std::array<float, 4> color{}; };

Sample At(const std::vector<Vertex>& list, double px, double py)
{
    Sample s;
    for (std::size_t i = 0; i + 2 < list.size(); i += 3)
    {
        const Vertex &a = list[i], &b = list[i + 1], &c = list[i + 2];
        const double area = double(b.x - a.x) * (c.y - a.y) - double(c.x - a.x) * (b.y - a.y);
        const double wb = ((px - a.x) * (c.y - a.y) - double(c.x - a.x) * (py - a.y)) / area;
        const double wc = (double(b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / area;
        const double wa = 1.0 - wb - wc;
        if (wa < 0 || wb < 0 || wc < 0)
            continue;
        ++s.hits;
        s.u = static_cast<float>(wa * a.u + wb * b.u + wc * c.u);
        s.v = static_cast<float>(wa * a.v + wb * b.v + wc * c.v);
        for (int ch = 0; ch < 4; ++ch)
            s.color[ch] = static_cast<float>(wa * ((a.color >> (8 * ch)) & 255) + wb * ((b.color >> (8 * ch)) & 255) +
                wc * ((c.color >> (8 * ch)) & 255));
    }
    return s;
}

// Compares what the module would draw (it adds half a pixel and reads ARGB as ARGB, so a
// pixel at p takes the attributes our list has at p - 0.5) with what R4 draws at p
// (the original positions, wrapped remapped u, red and blue swapped). Returns mismatches.
int Mismatches(float width, float height, hs::Fault fault, float u0 = 0.f, float u1 = 1.f)
{
    const std::vector<Vertex> source = Quad(width, height, u0, u1);
    std::vector<Vertex> list = source;
    if (hs::apply(list, height / width, fault))
        return -1;
    const float x = 1.f / (height / width * 1.6f);
    int bad = 0;
    for (int iy = 0; iy < 23; ++iy)
        for (int ix = 0; ix < 211; ++ix)
        {
            // Irrational-looking offsets keep the samples off every edge and cut.
            const double px = 0.6131 + (width - 1.37) * ix / 211.0, py = 0.6173 + (height - 1.41) * iy / 23.0;
            const Sample want = At(source, px, py), got = At(list, px - 0.5, py - 0.5);
            const float u = want.u * x + 0.5f * (1.f - x);
            bool same = got.hits == 1 && std::fabs(got.u - (u - std::floor(u))) < 5e-5f && std::fabs(got.v - want.v) < 5e-5f;
            const int swapped[4] = {2, 1, 0, 3};
            for (int ch = 0; same && ch < 4; ++ch)
                same = std::fabs(got.color[ch] - want.color[swapped[ch]]) <= 1.f;
            bad += !same;
        }
    return bad;
}

const float kSizes[][2] = {{2560, 1440}, {2560, 1600}, {1600, 1200}};
}

TEST(UiHudScope, MatchesR4AtThreeAspects)
{
    for (const auto& size : kSizes)
        CHECK(Mismatches(size[0], size[1], hs::Fault::none) == 0);
    // Several whole-number u inside one triangle.
    CHECK(Mismatches(2560, 1440, hs::Fault::none, -2.3f, 3.7f) == 0);
    // Mirrored quad: u falls from left to right.
    CHECK(Mismatches(2560, 1440, hs::Fault::none, 1.f, 0.f) == 0);
}

TEST(UiHudScope, PlantedFaultsAreSeen)
{
    CHECK(Mismatches(2560, 1440, hs::Fault::no_remap) > 0);
    CHECK(Mismatches(2560, 1440, hs::Fault::clamp) > 0);
    CHECK(Mismatches(2560, 1440, hs::Fault::no_half_pixel) > 0);
    CHECK(Mismatches(2560, 1440, hs::Fault::no_swap) > 0);
    CHECK(Mismatches(2560, 1600, hs::Fault::no_swap) > 0);
    CHECK(Mismatches(1600, 1200, hs::Fault::no_remap) > 0);
}

TEST(UiHudScope, HalfPixelAndColourSwap)
{
    std::vector<Vertex> list = {{10.f, 20.f, 0x80112233u, 0.4f, 0.f}, {30.f, 20.f, 0x80112233u, 0.6f, 0.f},
        {10.f, 40.f, 0x80112233u, 0.4f, 1.f}};
    CHECK(hs::apply(list, 0.625f) == nullptr); // 16:10 squeezes nothing
    CHECK(list.size() == 3u);
    CHECK(list[0].x == 9.5f);
    CHECK(list[0].y == 19.5f);
    CHECK(list[0].color == 0x80332211u);
}

TEST(UiHudScope, CutsAreSharedAndHaveArea)
{
    std::vector<Vertex> list = Quad(2560, 1440);
    CHECK(hs::apply(list, 1440.f / 2560.f) == nullptr);
    double area = 0;
    for (std::size_t i = 0; i + 2 < list.size(); i += 3)
    {
        const Vertex &a = list[i], &b = list[i + 1], &c = list[i + 2];
        const double twice = std::fabs(double(b.x - a.x) * (c.y - a.y) - double(c.x - a.x) * (b.y - a.y));
        CHECK(twice > 0);
        area += twice / 2;
        for (const Vertex& v : {a, b, c})
            CHECK(v.u >= 0.f && v.u <= 1.f);
    }
    CHECK(std::fabs(area - 2560.0 * 1440.0) < 1.0);
    // Every cut point on the shared diagonal appears with identical bits from both source triangles.
    for (const Vertex& v : list)
    {
        if (v.u != 0.f && v.u != 1.f)
            continue;
        for (const Vertex& w : list)
            if (std::fabs(v.x - w.x) < 0.01f && std::fabs(v.y - w.y) < 0.01f)
                CHECK(v.x == w.x && v.y == w.y);
    }
}

TEST(UiHudScope, RefusesByNameAndKeepsTheBatch)
{
    std::vector<Vertex> list = Quad(2560, 1440);
    list[2].v = 1.25f;
    const std::vector<Vertex> before = list;
    const char* refusal = hs::apply(list, 0.5625f);
    CHECK(refusal && std::string_view(refusal) == "ui_hud_scope_v");
    CHECK(list.size() == before.size() && list[0].x == before[0].x && list[0].u == before[0].u);
}
