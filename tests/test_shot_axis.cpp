#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

namespace
{
float Len(const Vec3f& v) { return std::sqrt(Dot(v, v)); }

Vec3f Norm(const Vec3f& v)
{
    const float l = Len(v);
    return {v.x / l, v.y / l, v.z / l};
}
} // namespace

TEST(ShotAxis, SameDirectionLeavesVectorUnchanged)
{
    const Vec3f v{0.1f, -0.2f, 0.97f};
    const Vec3f r = RotateByArc(v, Vec3f{0.f, 0.f, 2.f}, Vec3f{0.f, 0.f, 1.f});
    CHECK_NEAR(r.x, v.x, 1e-6f);
    CHECK_NEAR(r.y, v.y, 1e-6f);
    CHECK_NEAR(r.z, v.z, 1e-6f);
}

TEST(ShotAxis, TakesFromOntoTo)
{
    const Vec3f from{0.03f, -0.01f, 1.f};
    const Vec3f to{-0.02f, 0.025f, 1.f};
    const Vec3f r = RotateByArc(Norm(from), from, to);
    const Vec3f t = Norm(to);
    CHECK_NEAR(r.x, t.x, 1e-5f);
    CHECK_NEAR(r.y, t.y, 1e-5f);
    CHECK_NEAR(r.z, t.z, 1e-5f);
}

TEST(ShotAxis, YawTurnsForwardAndKeepsUp)
{
    // 45 degrees about the vertical axis: forward turns half-way to the right, up stays up.
    const Vec3f from{0.f, 0.f, 1.f};
    const Vec3f to{1.f, 0.f, 1.f};
    const Vec3f f = RotateByArc(Vec3f{0.f, 0.f, 1.f}, from, to);
    CHECK_NEAR(f.x, 0.70710678f, 1e-5f);
    CHECK_NEAR(f.y, 0.f, 1e-6f);
    CHECK_NEAR(f.z, 0.70710678f, 1e-5f);
    const Vec3f u = RotateByArc(Vec3f{0.f, 1.f, 0.f}, from, to);
    CHECK_NEAR(u.x, 0.f, 1e-6f);
    CHECK_NEAR(u.y, 1.f, 1e-6f);
    CHECK_NEAR(u.z, 0.f, 1e-6f);
}

TEST(ShotAxis, PreservesLengthAndAppliesSameTurnToOtherVectors)
{
    // The camera axis is turned by the same small arc as the weapon: the angle between the turned
    // camera axis and the turned barrel equals the angle before the turn.
    const Vec3f clean{0.02f, 0.01f, 1.f};
    const Vec3f visible{0.035f, -0.006f, 1.f};
    const Vec3f cam{0.f, 0.f, 1.f};
    const Vec3f r = RotateByArc(cam, clean, visible);
    CHECK_NEAR(Len(r), 1.f, 1e-5f);
    const float before = Dot(cam, Norm(clean));
    const float after = Dot(r, Norm(visible));
    CHECK_NEAR(before, after, 1e-5f);
}

TEST(ShotAxis, DegenerateInputLeavesVectorUnchanged)
{
    const Vec3f v{0.f, 0.f, 1.f};
    const Vec3f zero = RotateByArc(v, Vec3f{0.f, 0.f, 0.f}, Vec3f{0.f, 0.f, 1.f});
    CHECK_NEAR(zero.z, 1.f, 1e-6f);
    const Vec3f opposite = RotateByArc(v, Vec3f{0.f, 0.f, 1.f}, Vec3f{0.f, 0.f, -1.f});
    CHECK_NEAR(opposite.z, 1.f, 1e-6f);
    const Vec3f wide = RotateByArc(v, Vec3f{0.f, 0.f, 1.f}, Vec3f{1.f, 0.f, -0.1f});
    CHECK_NEAR(wide.z, 1.f, 1e-6f);
}

TEST(ShotAxis, ScreenAndPipOffsets)
{
    ScopeAxisUv uv{};
    // Straight ahead: no offset.
    CHECK(ScopeAxisOffsets(Vec3f{0.f, 0.f, 1.f}, 1.5f, 2.f, 0.6f, 0.15f, uv));
    CHECK_NEAR(uv.screenU, 0.f, 1e-7f);
    CHECK_NEAR(uv.pipV, 0.f, 1e-7f);

    // Right and up: u grows, v shrinks (UV v points down); the PiP offset is the screen offset times
    // tanHalfMain / tanHalfPip.
    CHECK(ScopeAxisOffsets(Vec3f{0.1f, 0.05f, 1.f}, 1.5f, 2.f, 0.6f, 0.15f, uv));
    CHECK_NEAR(uv.screenU, 0.5f * 1.5f * 0.1f, 1e-6f);
    CHECK_NEAR(uv.screenV, -0.5f * 2.f * 0.05f, 1e-6f);
    CHECK_NEAR(uv.pipU, uv.screenU * 4.f, 1e-5f);
    CHECK_NEAR(uv.pipV, uv.screenV * 4.f, 1e-5f);

    // Not forward: rejected, all zero.
    CHECK(!ScopeAxisOffsets(Vec3f{0.f, 0.f, -1.f}, 1.5f, 2.f, 0.6f, 0.15f, uv));
    CHECK_NEAR(uv.pipU, 0.f, 1e-7f);
}

TEST(ShotAxis, PipHalfTanMatchesRenderPass)
{
    // RenderPipScopePass: pip_fov = 2 * atan(tan(scope / 2) / rs)
    const float scope = 20.f;
    const float rs = 0.8f;
    const float pipFov = 2.f * std::atan(std::tan(scope * kHalfDegToRad) / rs) / (kPi / 180.f);
    CHECK_NEAR(PipHalfTan(scope, rs), std::tan(pipFov * kHalfDegToRad), 1e-5f);
}
