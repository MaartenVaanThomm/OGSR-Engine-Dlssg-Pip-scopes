#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(PipSsgi, FrameWithoutLightDoesNotCount)
{
    CHECK(PipSsgiHistory(0, 0.96f) == 0.f);
    CHECK(PipSsgiHistory(1, 0.96f) == 0.f);
}

TEST(PipSsgi, PlainAverageThenTheLimit)
{
    // Accumulate x_n with lerp(x_n, avg, weight): has to equal the mean
    float avg = 0.f, sum = 0.f;
    for (unsigned n = 1; n <= 20; ++n)
    {
        const float x = static_cast<float>(n * n % 7);
        const float k = PipSsgiHistory(n, 0.96f);
        avg = x + (avg - x) * k;
        sum += x;
        CHECK(std::fabs(avg - sum / static_cast<float>(n)) < 1e-4f);
    }
    CHECK(PipSsgiHistory(25, 0.96f) <= 0.96f);
    CHECK(PipSsgiHistory(1000000, 0.96f) == 0.96f);
}
