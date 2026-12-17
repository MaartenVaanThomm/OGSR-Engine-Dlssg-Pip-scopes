#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

// Author: Claude Opus 5.5 (Anthropic)

namespace
{
// right-handed rotation of v by the rotation vector r (Rodrigues)
void Rotate(const float r[3], const float v[3], float out[3])
{
    const float a = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (a < 1e-9f)
    {
        for (int i = 0; i < 3; ++i)
            out[i] = v[i];
        return;
    }
    const float k[3] = {r[0] / a, r[1] / a, r[2] / a};
    const float c = std::cos(a), s = std::sin(a), d = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
    const float x[3] = {k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0]};
    for (int i = 0; i < 3; ++i)
        out[i] = v[i] * c + x[i] * s + k[i] * d * (1.f - c);
}
} // namespace

TEST(PipCenter, CenteredGlassNeedsNothing)
{
    const float p[3] = {0.f, 0.f, 0.08f}, n[3] = {0.f, 0.f, -1.f};
    float rot[3], shift[3];
    CHECK_NEAR(PipCenterTarget(p, n, 0.14f, 0.03f, rot, shift), 0.0, 1e-6);
    CHECK_NEAR(rot[0], 0.0, 1e-6);
    CHECK_NEAR(rot[1], 0.0, 1e-6);
    CHECK_NEAR(shift[0], 0.0, 1e-6);
    CHECK_NEAR(shift[1], 0.0, 1e-6);
}

TEST(PipCenter, TurnsTheAxisOntoTheEye)
{
    // glass 2 deg off the view axis, off centre by 4 x -3 mm
    const float t = 2.f * 3.14159265f / 180.f;
    const float n[3] = {std::sin(t) * 0.6f, -std::sin(t) * 0.8f, -std::cos(t)};
    const float p[3] = {0.004f, -0.003f, 0.08f};
    float rot[3], shift[3], m[3];
    CHECK_NEAR(PipCenterTarget(p, n, 0.14f, 0.03f, rot, shift), t, 1e-5);
    Rotate(rot, n, m);
    CHECK_NEAR(m[0], 0.0, 1e-5);
    CHECK_NEAR(m[1], 0.0, 1e-5);
    CHECK_NEAR(m[2], -1.0, 1e-5);
    CHECK_NEAR(shift[0], -0.004, 1e-7);
    CHECK_NEAR(shift[1], 0.003, 1e-7);
    CHECK_NEAR(shift[2], 0.0, 1e-7);
}

TEST(PipCenter, ClampsAngleAndShift)
{
    const float t = 20.f * 3.14159265f / 180.f;
    const float n[3] = {0.f, std::sin(t), -std::cos(t)};
    const float p[3] = {0.f, 0.05f, 0.08f};
    float rot[3], shift[3];
    CHECK_NEAR(PipCenterTarget(p, n, 0.1f, 0.03f, rot, shift), t, 1e-5);
    CHECK_NEAR(std::sqrt(rot[0] * rot[0] + rot[1] * rot[1]), 0.1, 1e-6);
    CHECK_NEAR(shift[1], -0.03, 1e-7);
}
