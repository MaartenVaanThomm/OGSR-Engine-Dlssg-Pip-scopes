#include "mini_test.h"

#include "../ogsr_engine/Include/level_pip_cutout.h"

#include <limits>

namespace
{
struct CutoutFixture
{
    level_view::View view{};
    level_view::Draw draw{};
    level_view::TreeBatch tree{};
    level_surface::Binding binding{};

    CutoutFixture()
    {
        view.pip = true;
        view.deferred = true;
        view.foliage = true;
        view.pipTreeAlphaRef = 0.75f;
        tree.instances.resize(1);
        binding.kind = level_surface::Kind::Cutout;
        binding.alphaRef = 0.5f;
    }

    std::optional<float> select() const
    {
        return level_pip_cutout::selectAlphaRef(view, draw, &tree, binding);
    }
};
}

TEST(LevelPipCutout, SelectsViewThresholdForDeferredPipTree)
{
    CutoutFixture f;
    CHECK(f.select() == 0.75f);

    for (float endpoint : {0.f, 1.f})
    {
        f.view.pipTreeAlphaRef = endpoint;
        CHECK(f.select() == endpoint);
    }

    f.view.pipTreeAlphaRef.reset();
    CHECK(f.select() == f.binding.alphaRef);
}

TEST(LevelPipCutout, PreservesOtherDraws)
{
    CutoutFixture f;
    f.view.pip = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.pip = true;
    f.view.deferred = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.deferred = true;
    f.view.foliage = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.foliage = true;

    CHECK(level_pip_cutout::selectAlphaRef(f.view, f.draw, nullptr,
        f.binding) == f.binding.alphaRef);
    ++f.tree.ordinal;
    CHECK(f.select() == f.binding.alphaRef);
    --f.tree.ordinal;

    for (auto kind : {level_surface::Kind::Base, level_surface::Kind::Terrain,
             level_surface::Kind::Diagnostic})
    {
        f.binding.kind = kind;
        CHECK(f.select() == f.binding.alphaRef);
    }
    f.binding.kind = level_surface::Kind::Cutout;
    f.tree.instances.clear();
    CHECK(f.select() == f.binding.alphaRef);
}

TEST(LevelPipCutout, RejectsInvalidCapturedThreshold)
{
    CutoutFixture f;
    using Limits = std::numeric_limits<float>;
    for (float invalid : {-0.01f, 1.01f, Limits::infinity(), Limits::quiet_NaN()})
    {
        f.view.pipTreeAlphaRef = invalid;
        CHECK(!f.select());
    }
}

TEST(LevelPipCutout, MainThresholdIsIndependentAndLimitedToDeferredTreeCutouts)
{
    CutoutFixture f;
    f.view.pip = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.mainWind = true;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.mainWind = false;
    f.view.mainTreeAlphaRef = 0.25f;
    CHECK(f.select() == 0.25f);
    f.view.pip = true;
    CHECK(f.select() == 0.75f);

    f.view.pip = false;
    f.view.deferred = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.deferred = true;
    f.view.foliage = false;
    CHECK(f.select() == f.binding.alphaRef);
    f.view.foliage = true;
    ++f.tree.ordinal;
    CHECK(f.select() == f.binding.alphaRef);
    --f.tree.ordinal;
    f.binding.kind = level_surface::Kind::Base;
    CHECK(f.select() == f.binding.alphaRef);
    f.binding.kind = level_surface::Kind::Cutout;
    f.view.mainTreeAlphaRef = std::numeric_limits<float>::quiet_NaN();
    CHECK(!f.select());
}

TEST(LevelPipCutout, GradeDefaultsAndExplicitOverrides)
{
    using level_view::mainTreeParityEnabled;
    CHECK(mainTreeParityEnabled(true, true, L'\0'));
    CHECK(mainTreeParityEnabled(true, true, L'1'));
    CHECK(!mainTreeParityEnabled(true, true, L'0'));
    CHECK(!mainTreeParityEnabled(true, false, L'1'));
    CHECK(!mainTreeParityEnabled(false, true, L'1'));
    using level_view::pipTreeParityEnabled;
    CHECK(pipTreeParityEnabled(true, true, L'\0'));
    CHECK(!pipTreeParityEnabled(true, false, L'\0'));
    CHECK(!pipTreeParityEnabled(true, true, L'0'));
    CHECK(pipTreeParityEnabled(true, false, L'1'));
    CHECK(pipTreeParityEnabled(true, true, L'x'));
    CHECK(!pipTreeParityEnabled(true, false, L'x'));
    CHECK(!pipTreeParityEnabled(false, true, L'1'));
}
