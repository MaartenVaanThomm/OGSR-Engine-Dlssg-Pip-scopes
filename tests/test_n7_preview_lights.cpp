// N7 interactive preview light budget tests by GPT-6.3 Astra (Codex).
#include "mini_test.h"
#include "../ogsr_engine/Include/level_preview_lights.h"
#include "../ogsr_engine/Include/level_local.h"
#include <deque>
#include <limits>

namespace
{
using level_lighting::Kind;
constexpr uint32_t omni = 4, spot = 2;

struct Candidate
{
    struct { uint32_t type = spot; bool bShadow = true; } flags;
    struct Vec { float x, y, z; } position{}, direction{0, 0, 1};
    struct { float r, g, b; } color{1, 1, 1};
    float range = 10;
};

struct BudgetFixture
{
    std::deque<Candidate> storage;
    std::vector<Candidate*> list;
    size_t keep = 0;

    void spots(size_t n, float range = 10)
    {
        for (size_t i = 0; i < n; ++i)
        {
            auto& light = storage.emplace_back();
            light.range = range;
            list.push_back(&light);
        }
    }

    void cube(float range = 10)
    {
        for (auto axis : {Candidate::Vec{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}})
        {
            spots(1, range);
            list.back()->flags.type = omni;
            list.back()->direction = axis;
        }
    }

    bool plan(bool preview = true)
    {
        return level_preview_lights::shadowPrefix(list, preview, level_local::kMaxVolumes, omni, spot, keep);
    }
};

level_lighting::Light makeRow(Kind kind, uint32_t shadow, float range)
{
    level_lighting::Light row{};
    row.kind = kind;
    row.shadow = shadow;
    row.range = range;
    row.lod = 1;
    const float r = range * .95f;
    row.invRange2 = 1.f / (r * r);
    if (kind != Kind::Point)
        row.direction[2] = 1;
    return row;
}
}

TEST(N7LightBudget, NoChangeAtCapacityOrInReplay)
{
    BudgetFixture f;
    f.spots(58);
    f.cube();
    CHECK(f.plan() && f.keep == 64);
    f.spots(1);
    CHECK(f.plan(false) && f.keep == 65);
    CHECK(f.plan() && f.keep == 64);
}

TEST(N7LightBudget, NeverSplitsAnOmniLight)
{
    BudgetFixture f;
    for (int i = 0; i < 11; ++i)
        f.cube();
    CHECK(f.plan() && f.keep == 60);
    level_lighting::Stream s{};
    s.lights.resize(60);
    CHECK(level_preview_lights::appendOverflow(f.list, f.keep, omni, s,
        [&](Candidate* light, Kind kind, uint32_t shadow, bool fromCube) {
            CHECK(light == f.list[60] && fromCube && kind == Kind::Point && shadow == 0);
            s.lights.push_back(makeRow(kind, shadow, light->range));
        }));
    CHECK(s.lights.size() == 61);
    CHECK(f.list.size() == 66 && f.plan() && f.keep == 60);
}

TEST(N7LightBudget, MixedTailMatchesLightingValidator)
{
    BudgetFixture f;
    f.spots(59, 20);
    f.cube(15);
    f.spots(1, 12);
    f.cube(8);
    CHECK(f.plan() && f.keep == 59);
    level_lighting::Stream s{};
    s.active = true;
    s.generation = 1;
    s.view[0] = s.view[5] = s.view[10] = s.view[15] = 1;
    s.projection[0] = s.projection[5] = s.projection[11] = 1;
    s.projection[14] = -1;
    s.lights.assign(59, makeRow(Kind::Spot, 1, 20));
    s.lights.push_back(makeRow(Kind::Point, 0, 9));
    s.lights.push_back(makeRow(Kind::Spot, 0, 5));
    CHECK(level_preview_lights::appendOverflow(f.list, f.keep, omni, s,
        [&](Candidate* light, Kind kind, uint32_t shadow, bool fromCube) {
            CHECK(fromCube == (light->flags.type == omni));
            s.lights.push_back(makeRow(kind, shadow, light->range));
        }));
    CHECK(s.lights.size() == 64 && level_lighting::validate(s));
    CHECK(s.lights.at(58).shadow == 1 && s.lights.at(59).shadow == 0);
    CHECK(s.lights.at(59).range == 15 && s.lights.at(60).range == 9 && s.lights.at(61).range == 8);
    CHECK(s.lights.at(62).kind == Kind::Spot && s.lights.at(62).range == 12);
}

TEST(N7LightBudget, RejectBrokenCubesAndWrongTypes)
{
    BudgetFixture f;
    f.spots(64);
    f.cube();
    Candidate* last = f.list.back();
    const auto original = *last;
    last->position.y += 1;
    CHECK(!f.plan());
    *last = original;
    last->color.b = 0;
    CHECK(!f.plan());
    *last = original;
    last->range = 9;
    CHECK(!f.plan());
    *last = original;
    last->flags.bShadow = false;
    CHECK(!f.plan());
    *last = original;
    last->direction.z = 1;
    CHECK(!f.plan());
    *last = original;
    last->flags.type = spot;
    CHECK(!f.plan());
    f.list.back() = nullptr;
    CHECK(!f.plan());
    f.list.pop_back();
    CHECK(!f.plan());
    f.list.resize(65);
    f.list.back()->flags.type = 99;
    CHECK(!f.plan());
}
