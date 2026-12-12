#include "velocity.h"
#include <cassert>
#include <cmath>
#include <limits>

int main()
{
    using namespace frozen;
    assert(halfValue(0x3c00) == 1.0);
    assert(halfValue(0xc000) == -2.0);
    assert(halfValue(0x0001) == std::ldexp(1.0, -24));
    assert(halfValue(0x03ff) == std::ldexp(1023.0, -24));
    assert(halfValue(0x0400) == std::ldexp(1.0, -14));
    assert(std::signbit(halfValue(0x8000)));
    assert(std::isinf(halfValue(0x7c00)));
    assert(std::isnan(halfValue(0x7e00)));
    const unsigned char expected[] = {0, 0, 0, 0};
    const unsigned char actual[] = {0x00, 0x3c, 0x00, 0xc0};
    VelocityStats stats;
    stats.add(actual, expected, 2, 3, 4, 1920, 1080);
    assert(stats.differing == 1 && stats.aboveThreshold == 1 && stats.nonfinite == 0);
    assert(stats.maxNdc[0] == 1 && stats.maxNdc[1] == 2);
    assert(stats.maxPixels[0] == 960 && stats.maxPixels[1] == 1080);
    assert(stats.first.subresource == 2 && stats.worst.x == 3 && stats.worst.y == 4);
    const unsigned char signedZero[] = {0, 0x80, 0, 0};
    stats.add(signedZero, expected, 0, 0, 0, 1920, 1080);
    assert(stats.signedZeroOnly == 1 && stats.differing == 2);
    const unsigned char nan[] = {0, 0x7e, 0, 0};
    stats.add(nan, expected, 0, 1, 0, 1920, 1080);
    assert(stats.nonfinite == 1 && stats.aboveThreshold == 2);
    assert(std::isinf(stats.maxPixels[0]) && std::isinf(stats.sumSquares[0]));
}
