#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

namespace
{
void StepRepeated(float& x, float& v, float target, float omega, float zeta, float dt, int count)
{
    for (int i = 0; i < count; ++i)
    {
        float nextX = 0.f;
        float nextV = 0.f;
        AnalyticDampedSpringStep(x, v, target, omega, zeta, dt, nextX, nextV);
        x = nextX;
        v = nextV;
    }
}
}

TEST(ImmersionSpring, ConvergesForAllDampingBranches)
{
    for (float zeta : {0.5f, 1.0f, 2.0f})
    {
        float x = -1.0f;
        float v = 0.25f;
        StepRepeated(x, v, 1.0f, 8.0f, zeta, 1.f / 240.f, 2400);
        CHECK_NEAR(x, 1.0f, 2e-3f);
        CHECK(std::fabs(v) < 2e-2f);
    }
}

TEST(ImmersionSpring, StepSizeIndependence)
{
    const float dt = 1.0f;
    const int count = 100;
    float xOne = -0.75f;
    float vOne = 0.4f;
    float xMany = xOne;
    float vMany = vOne;

    float nextX = 0.f;
    float nextV = 0.f;
    AnalyticDampedSpringStep(xOne, vOne, 1.25f, 6.0f, 0.8f, dt, nextX, nextV);
    xOne = nextX;
    vOne = nextV;
    StepRepeated(xMany, vMany, 1.25f, 6.0f, 0.8f, dt / count, count);

    CHECK_NEAR(xOne, xMany, 2e-4f);
    CHECK_NEAR(vOne, vMany, 2e-3f);
}

TEST(ImmersionSpring, ContinuousAcrossCriticalDamping)
{
    float xLow = -0.5f;
    float vLow = 0.2f;
    float xExact = xLow;
    float vExact = vLow;
    float xHigh = xLow;
    float vHigh = vLow;
    const float dt = 1.f / 60.f;

    float nextX = 0.f;
    float nextV = 0.f;
    AnalyticDampedSpringStep(xLow, vLow, 0.75f, 10.0f, 1.0f - 1e-4f, dt, nextX, nextV);
    xLow = nextX;
    vLow = nextV;
    AnalyticDampedSpringStep(xExact, vExact, 0.75f, 10.0f, 1.0f, dt, nextX, nextV);
    xExact = nextX;
    vExact = nextV;
    AnalyticDampedSpringStep(xHigh, vHigh, 0.75f, 10.0f, 1.0f + 1e-4f, dt, nextX, nextV);
    xHigh = nextX;
    vHigh = nextV;

    CHECK_NEAR(xLow, xExact, 2e-6f);
    CHECK_NEAR(xHigh, xExact, 2e-6f);
    CHECK_NEAR(vLow, vExact, 2e-5f);
    CHECK_NEAR(vHigh, vExact, 2e-5f);
}

TEST(ImmersionSpring, ZeroDtIsNoOp)
{
    float x = -3.25f;
    float v = 1.75f;
    float nextX = 123.f;
    float nextV = 456.f;
    AnalyticDampedSpringStep(x, v, 9.0f, 12.0f, 0.5f, 0.f, nextX, nextV);
    CHECK_EQ(nextX, x);
    CHECK_EQ(nextV, v);
}
