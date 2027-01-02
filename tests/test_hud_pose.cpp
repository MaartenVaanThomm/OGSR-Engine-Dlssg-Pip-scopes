#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
struct PureMat4
{
    float m[16]{};

    void identity()
    {
        for (int i = 0; i < 16; ++i)
            m[i] = 0.f;
        m[0] = m[5] = m[10] = m[15] = 1.f;
    }

    void mul(const PureMat4& a, const PureMat4& b)
    {
        PureMat4 r;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
            {
                float s = 0.f;
                for (int k = 0; k < 4; ++k)
                    s += a.m[row * 4 + k] * b.m[k * 4 + col];
                r.m[row * 4 + col] = s;
            }
        *this = r;
    }

    void invert()
    {
        PureMat4 copy = *this;
        invert(copy);
    }

    void invert(const PureMat4& src)
    {
        PureMat4 a = src;
        PureMat4 inv;
        inv.identity();
        for (int col = 0; col < 4; ++col)
        {
            int piv = col;
            for (int r = col + 1; r < 4; ++r)
                if (std::fabs(a.m[r * 4 + col]) > std::fabs(a.m[piv * 4 + col]))
                    piv = r;
            for (int k = 0; k < 4; ++k)
            {
                std::swap(a.m[col * 4 + k], a.m[piv * 4 + k]);
                std::swap(inv.m[col * 4 + k], inv.m[piv * 4 + k]);
            }
            const float d = a.m[col * 4 + col];
            for (int k = 0; k < 4; ++k)
            {
                a.m[col * 4 + k] /= d;
                inv.m[col * 4 + k] /= d;
            }
            for (int r = 0; r < 4; ++r)
            {
                if (r == col)
                    continue;
                const float f = a.m[r * 4 + col];
                for (int k = 0; k < 4; ++k)
                {
                    a.m[r * 4 + k] -= f * a.m[col * 4 + k];
                    inv.m[r * 4 + k] -= f * inv.m[col * 4 + k];
                }
            }
        }
        *this = inv;
    }

    static PureMat4 make_affine(float yaw, float pitch, float roll, float x, float y, float z)
    {
        const float cy = std::cos(yaw), sy = std::sin(yaw);
        const float cp = std::cos(pitch), sp = std::sin(pitch);
        const float cr = std::cos(roll), sr = std::sin(roll);
        PureMat4 r;
        r.identity();
        r.m[0] = cy * cr + sy * sp * sr;
        r.m[1] = sr * cp;
        r.m[2] = -sy * cr + cy * sp * sr;
        r.m[4] = -cy * sr + sy * sp * cr;
        r.m[5] = cr * cp;
        r.m[6] = sy * sr + cy * sp * cr;
        r.m[8] = sy * cp;
        r.m[9] = -sp;
        r.m[10] = cy * cp;
        r.m[12] = x;
        r.m[13] = y;
        r.m[14] = z;
        return r;
    }

    void expect_near(const PureMat4& other, float eps) const
    {
        for (int i = 0; i < 16; ++i)
            CHECK_NEAR(m[i], other.m[i], eps);
    }
};
} // namespace

TEST(HudPose, ConjugateByTransformIsTMTinv)
{
    const PureMat4 T = PureMat4::make_affine(0.3f, -0.2f, 0.1f, 1.5f, -0.4f, 2.0f);
    const PureMat4 M = PureMat4::make_affine(-0.5f, 0.4f, -0.3f, 0.02f, -0.05f, 0.12f);
    const PureMat4 Q = pipdlssg::ConjugateByTransform(T, M);
    PureMat4 tinv = T;
    tinv.invert();
    PureMat4 expected;
    expected.mul(T, M);
    expected.mul(expected, tinv);
    Q.expect_near(expected, 1e-4f);
}

TEST(HudPose, PoseZoomFadeSmoothstepBoundsAndMonotonic)
{
    CHECK_NEAR(pipdlssg::InspectPoseZoomFade(0.f), 1.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseZoomFade(1.f), 0.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseZoomFade(0.5f), 0.5f, 1e-6f);
    CHECK_NEAR(pipdlssg::InspectPoseZoomFade(-0.2f), 1.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseZoomFade(1.2f), 0.f, 1e-7f);
    float prev = 1.f;
    for (int i = 1; i <= 20; ++i)
    {
        const float f = pipdlssg::InspectPoseZoomFade(static_cast<float>(i) / 20.f);
        CHECK(f <= prev + 1e-7f);
        CHECK(f >= 0.f && f <= 1.f);
        prev = f;
    }
}

TEST(HudPose, PoseGivesWayToAdsCantAndSafe)
{
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, 0.f, 0.f, 0.f), 1.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(.4f, 0.f, 0.f, 0.f), pipdlssg::InspectPoseZoomFade(.4f), 1e-7f);
    // The scoped rig leaves the eye after the gameplay ramp has ended.
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, .7f, 0.f, 0.f), pipdlssg::InspectPoseZoomFade(.7f), 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(1.f, .2f, 0.f, 0.f), 0.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, 1.f, 0.f, 0.f), 0.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, 0.f, 1.f, 0.f), 0.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, 0.f, 0.f, 1.f), 0.f, 1e-7f);
    CHECK_NEAR(pipdlssg::InspectPoseFade(0.f, 0.f, 0.f, .25f), .75f, 1e-6f);
}

// A shot fired while the menu pose Q closes, with hip and mount motion on top: item = D2 * D1 * Q * W * clean.
TEST(HudPose, OuterMotionKeepsTheShotRayClean)
{
    const PureMat4 raw = PureMat4::make_affine(0.1f, 0.05f, -0.04f, 0.01f, 0.02f, 0.3f);
    const PureMat4 sway = PureMat4::make_affine(0.03f, -0.02f, 0.05f, 0.003f, 0.004f, 0.0f);
    const PureMat4 pose = PureMat4::make_affine(-0.35f, -0.28f, -0.2f, 0.01f, 0.05f, 0.13f);
    const PureMat4 turn = PureMat4::make_affine(0.07f, -0.03f, 0.12f, 0.002f, -0.004f, 0.001f);
    const PureMat4 gesture = PureMat4::make_affine(-0.02f, 0.05f, 0.03f, -0.003f, 0.002f, 0.004f);

    for (bool hasSway : {false, true})
        for (bool hasPose : {false, true})
        {
            PureMat4 item = raw, W = sway, Q = pose;
            if (hasSway) item.mul(sway, item);
            if (hasPose) item.mul(pose, item);
            bool tagged = hasSway;
            for (const auto& motion : {turn, gesture})
            {
                item.mul(motion, item);
                pipdlssg::TagOuterMotion(motion, W, tagged, Q, hasPose);
            }
            CHECK(tagged);
            pipdlssg::UnapplyWorldTags(item, W, tagged, Q, hasPose).expect_near(raw, 1e-4f);
        }

    // The former bookkeeping put the motion into the sway tag only and skewed the ray.
    PureMat4 item, W;
    item.mul(turn, pose);
    item.mul(item, sway);
    item.mul(item, raw);
    W.mul(turn, sway);
    const PureMat4 skewed = pipdlssg::UnapplyWorldTags(item, W, true, pose, true);
    float worst = 0.f;
    for (int i = 0; i < 12; ++i)
        worst = (std::max)(worst, std::fabs(skewed.m[i] - raw.m[i]));
    CHECK(worst > .01f);
}

TEST(HudPose, UnapplyWorldTagsRemovesPoseAndSway)
{
    const PureMat4 raw = PureMat4::make_affine(0.1f, 0.05f, -0.04f, 0.01f, 0.02f, 0.3f);
    const PureMat4 sway = PureMat4::make_affine(0.03f, -0.02f, 0.05f, 0.003f, 0.004f, 0.0f);
    const PureMat4 pose = PureMat4::make_affine(0.7f, 0.5f, 0.38f, 0.04f, 0.09f, 0.26f);

    PureMat4 item;
    item.mul(pose, sway);
    item.mul(item, raw);

    const PureMat4 clean_both = pipdlssg::UnapplyWorldTags(item, sway, true, pose, true);
    clean_both.expect_near(raw, 1e-4f);

    PureMat4 only_pose_item;
    only_pose_item.mul(pose, raw);
    const PureMat4 clean_no_sway = pipdlssg::UnapplyWorldTags(only_pose_item, sway, false, pose, true);
    clean_no_sway.expect_near(raw, 1e-4f);

    PureMat4 sway_item;
    sway_item.mul(sway, raw);
    const PureMat4 clean_no_pose = pipdlssg::UnapplyWorldTags(sway_item, sway, true, pose, false);
    clean_no_pose.expect_near(raw, 1e-4f);

    const PureMat4 no_tags = pipdlssg::UnapplyWorldTags(item, sway, false, pose, false);
    no_tags.expect_near(item, 1e-5f);
}
