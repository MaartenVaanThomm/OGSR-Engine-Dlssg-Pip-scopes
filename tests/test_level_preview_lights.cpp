#include "mini_test.h"

#include "../ogsr_engine/Include/level_preview_lights.h"

#include <algorithm>
#include <cstdint>
#include <vector>

// View culling and relevance order of the interactive shadow budget (lead 408).
// Tests by Claude Sonnet 5.6 (Claude Code).
namespace
{
constexpr uint32_t kPoint = 0, kSpot = 1, kOmni = 2;

struct V
{
    float x = 0.f, y = 0.f, z = 0.f;
};
struct C
{
    float r = 1.f, g = 1.f, b = 1.f;
};
struct F
{
    uint32_t type = kPoint;
    bool bShadow = true;
};
struct L
{
    V position, direction{0.f, 0.f, 1.f};
    float range = 6.f, cone = 2.07f;
    C color;
    F flags;
};

namespace lp = level_preview_lights;

// Camera at the origin looking along +Z, 90 degrees wide, near 0.2. Outward normals.
constexpr float kS = 0.70710678f;
const pipdlssg::PipFrustumPlane kView[5] = {
    {-kS, 0.f, -kS, 0.f}, {kS, 0.f, -kS, 0.f}, {0.f, -kS, -kS, 0.f}, {0.f, kS, -kS, 0.f}, {0.f, 0.f, -1.f, 0.2f}};
const float kCamera[3] = {0.f, 0.f, 0.f};

bool Touches(const L& light)
{
    return lp::touchesView(light, kPoint, kCamera, kView, 5);
}

L Lamp(float x, float y, float z, float range, uint32_t type = kPoint)
{
    L l;
    l.position = {x, y, z};
    l.range = range;
    l.flags.type = type;
    return l;
}

// The six faces of one point light in export order.
std::vector<L> Cube(float z, float range)
{
    const V dirs[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    std::vector<L> faces;
    for (const V& d : dirs)
    {
        L l = Lamp(0.f, 0.f, z, range, kOmni);
        l.direction = d;
        faces.push_back(l);
    }
    return faces;
}

std::vector<L*> Pointers(std::vector<L>& lights)
{
    std::vector<L*> out;
    for (L& l : lights)
        out.push_back(&l);
    return out;
}
} // namespace

TEST(LevelPreviewLights, BehindCameraIsCulledOnlyBeyondItsRange)
{
    CHECK(!Touches(Lamp(0.f, 0.f, -10.f, 6.f)));
    CHECK(Touches(Lamp(0.f, 0.f, -5.f, 6.f)));
    CHECK(Touches(Lamp(0.f, 0.f, 10.f, 6.f)));
}

TEST(LevelPreviewLights, CameraInsideAndVeryLargeRangeAreKept)
{
    L spot = Lamp(0.f, 0.f, -3.f, 6.f, kSpot);
    spot.direction = {0.f, 0.f, -1.f};
    CHECK(Touches(spot));
    CHECK(Touches(Lamp(500.f, 0.f, -500.f, 10000.f)));
}

TEST(LevelPreviewLights, FaceEdgeOnTheFrustumBorder)
{
    // Point light whose sphere just reaches the right plane (x = z).
    CHECK(Touches(Lamp(20.f, 0.f, 10.f, 7.1f)));
    CHECK(!Touches(Lamp(20.f, 0.f, 10.f, 6.f)));
    // A +X face right of the view points away from it; the -X face reaches in.
    L face = Lamp(20.f, 0.f, 10.f, 12.f, kOmni);
    face.direction = {1.f, 0.f, 0.f};
    CHECK(!Touches(face));
    face.direction = {-1.f, 0.f, 0.f};
    CHECK(Touches(face));
    // Corner exactly on the near plane: kept.
    L back = Lamp(0.f, 0.f, -9.8f, 8.f, kSpot);
    back.cone = 1.f;
    back.range = 10.f;
    back.position = {0.f, 0.f, -9.8f};
    CHECK(lp::touchesView(back, kPoint, std::vector<float>{0.f, 0.f, 20.f}.data(), kView, 5));
}

TEST(LevelPreviewLights, GroupsFollowTheFacesThatRemain)
{
    auto faces = Cube(5.f, 6.f);
    faces.erase(faces.begin() + 1);
    auto second = Cube(5.f, 6.f);
    faces.insert(faces.end(), second.begin(), second.end());
    auto list = Pointers(faces);
    CHECK(lp::groupSize(list, 0, kOmni) == 5u);
    CHECK(lp::groupSize(list, 5, kOmni) == 6u);
    size_t keep = 0;
    CHECK(lp::shadowPrefix(list, true, 8, kOmni, kSpot, keep));
    CHECK(keep == 5u);
}

TEST(LevelPreviewLights, NearSmallLampBeatsFarLargeOne)
{
    auto far = Cube(40.f, 11.f);
    auto near = Cube(5.f, 6.f);
    std::vector<L> all = far;
    all.insert(all.end(), near.begin(), near.end());
    all.push_back(Lamp(0.f, 0.f, 3.f, 4.f, kSpot)); // camera inside
    auto list = Pointers(all);
    lp::orderByRelevance(list, 7, kOmni, kCamera);
    size_t keep = 0;
    CHECK(lp::shadowPrefix(list, true, 7, kOmni, kSpot, keep));
    CHECK(keep == 7u);
    // Kept groups in descending range, cube faces together and in order.
    for (size_t i = 0; i < 6; ++i)
        CHECK(list[i] == &all[6 + i]);
    CHECK(list[6] == &all[12]);
    CHECK(list[7] == &all[0]);
}

TEST(LevelPreviewLights, PrefixStopsAtTheFirstGroupThatDoesNotFit)
{
    auto near = Cube(5.f, 6.f);
    auto mid = Cube(8.f, 6.f);
    std::vector<L> all = near;
    all.insert(all.end(), mid.begin(), mid.end());
    all.push_back(Lamp(0.f, 0.f, 90.f, 30.f, kSpot));
    auto list = Pointers(all);
    lp::orderByRelevance(list, 7, kOmni, kCamera);
    size_t keep = 0;
    CHECK(lp::shadowPrefix(list, true, 7, kOmni, kSpot, keep));
    CHECK(keep == 6u);
}

TEST(LevelPreviewLights, UnderBudgetOrderIsUntouched)
{
    std::vector<L> all = {Lamp(0.f, 0.f, 50.f, 20.f, kSpot), Lamp(0.f, 0.f, 1.f, 6.f, kSpot)};
    auto list = Pointers(all);
    lp::orderByRelevance(list, 80, kOmni, kCamera);
    CHECK(list[0] == &all[0]);
}

TEST(LevelPreviewLights, CeilingPacksWholeLightsAndCutsTheRest)
{
    std::vector<L> all;
    for (int i = 0; i < 3; ++i)
    {
        auto cube = Cube(5.f + 2.f * i, 4.f);
        all.insert(all.end(), cube.begin(), cube.end());
    }
    auto list = Pointers(all);
    size_t keep = 0;
    // Two batches of eight hold one cube each; the third cube is beyond the ceiling.
    CHECK(lp::shadowPrefix(list, true, 8, kOmni, kSpot, keep, 2));
    CHECK(keep == 12u);
    CHECK(lp::shadowPrefix(list, true, 8, kOmni, kSpot, keep, 3));
    CHECK(keep == 18u);
}

TEST(LevelPreviewLights, BelowTheCeilingTheOrderIsUntouched)
{
    std::vector<L> all = {Lamp(0.f, 0.f, 50.f, 20.f, kSpot), Lamp(0.f, 0.f, 1.f, 6.f, kSpot)};
    auto list = Pointers(all);
    lp::orderByRelevance(list, 1, kOmni, kCamera, 2);
    CHECK(list[0] == &all[0]);
}

// Review 1c6 finding 2: the same 81 entries in replay, hybrid and native-only play.
TEST(LevelPreviewLights, OnlyNativeInteractivePlayBatches)
{
    std::vector<L> all(81, Lamp(0.f, 0.f, 5.f, 6.f, kSpot));
    auto list = Pointers(all);
    const struct { bool interactive, native, relevance; size_t keep; } modes[] = {
        {false, true, false, 81}, {true, false, false, 80}, {true, true, true, 81}};
    for (const auto& mode : modes)
    {
        const lp::Budget budget = lp::viewBudget(mode.interactive, mode.native, 8);
        CHECK(budget.relevance == mode.relevance);
        size_t keep = 0;
        CHECK(lp::shadowPrefix(list, mode.interactive, 80, kOmni, kSpot, keep, budget.batches));
        CHECK(keep == mode.keep); // the replay's 81 is then refused by the strict count check
    }
}

// Finding 3: a receiver 1.5 cm outside the exact volume still falls inside the occlusion box.
TEST(LevelPreviewLights, OcclusionBoxCoversTheReceiverOffset)
{
    L spot = Lamp(0.f, 0.f, 0.f, 10.f, kSpot);
    spot.cone = 1.f;
    float low[3], high[3];
    lp::occlusionBox(lp::lightBounds(spot, kPoint), low, high);
    const lp::Bounds exact = lp::lightBounds(spot, kPoint);
    float side = 0.f;
    for (int i = 0; i < exact.count; ++i)
        side = std::max(side, exact.points[i][0]);
    CHECK(high[0] >= side + 0.015f);
    CHECK(low[2] <= -0.015f);
    CHECK(lp::cameraInRange(Lamp(0.f, 0.f, 5.f, 5.f), kCamera));
    CHECK(!lp::cameraInRange(Lamp(0.f, 0.f, 5.f, 4.f), kCamera));
}

// Finding 4: the chosen set is the longest relevance prefix that packs in range order.
TEST(LevelPreviewLights, RangeOrderNeverEvictsAMoreRelevantLight)
{
    // Limit 80, eight batches: six full ones, then 8 spots + 12 cubes, 13 cubes + 2 spots, one spot.
    std::vector<L> all;
    float distance = 10.f;
    const auto spots = [&](int n, float range) {
        for (int i = 0; i < n; ++i, distance += 1.f)
        {
            L l = Lamp(0.f, 0.f, 0.f, range, kSpot);
            l.position.z = range * distance; // relevance = 1 / distance
            all.push_back(l);
        }
    };
    const auto cubes = [&](int n, float range) {
        for (int i = 0; i < n; ++i, distance += 1.f)
        {
            auto cube = Cube(range * distance, range);
            all.insert(all.end(), cube.begin(), cube.end());
        }
    };
    spots(480, 30.f);
    spots(8, 20.f);
    cubes(12, 10.f);
    cubes(13, 10.f);
    spots(2, 20.f);
    spots(1, 5.f);
    auto list = Pointers(all);
    const std::vector<L*> relevance = list;
    const size_t chosen = lp::orderByRelevance(list, 80, kOmni, kCamera, 8);
    size_t keep = 0;
    CHECK(lp::shadowPrefix(list, true, 80, kOmni, kSpot, keep, 8));
    CHECK(chosen <= keep && chosen < all.size());
    bool prefix = true;
    for (size_t i = 0; i < chosen; ++i)
        prefix = prefix && std::find(relevance.begin(), relevance.begin() + chosen, list[i]) != relevance.begin() + chosen;
    CHECK(prefix);
}

// Finding 5: a refused light leaves fewer shadow rows than the source boundary.
TEST(LevelPreviewLights, OverflowSortsAfterTheEmittedShadowRows)
{
    std::vector<L> all = Cube(5.f, 6.f);
    all.push_back(Lamp(0.f, 0.f, 9.f, 4.f, kSpot));
    auto list = Pointers(all);
    for (const size_t ordinary : {size_t(0), size_t(3)})
    {
        level_lighting::Stream stream;
        for (size_t i = 0; i < ordinary; ++i)
        {
            level_lighting::Light l{};
            l.kind = level_lighting::Kind::Point;
            l.range = 2.f;
            stream.lights.push_back(l);
        }
        // The whole cube was refused: keep = 6, emitted shadow rows = 0.
        CHECK(lp::appendOverflow(list, 6, kOmni, stream,
            [&](const L* light, level_lighting::Kind kind, uint32_t shadow, bool) {
                level_lighting::Light l{};
                l.kind = kind;
                l.shadow = shadow;
                l.range = light->range;
                stream.lights.push_back(l);
            },
            0));
        CHECK(stream.lights.size() == ordinary + 1);
        CHECK(stream.lights.back().kind == level_lighting::Kind::Spot);
    }
}
