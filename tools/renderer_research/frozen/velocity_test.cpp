#include "velocity.h"
#include "colour.h"
#include <stdexcept>
#include <cmath>
#include <limits>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error("Check failed: " #condition); } while (false)

int main()
{
    using namespace frozen;
    CHECK(halfValue(0x3c00) == 1.0);
    CHECK(halfValue(0xc000) == -2.0);
    CHECK(halfValue(0x0001) == std::ldexp(1.0, -24));
    CHECK(halfValue(0x03ff) == std::ldexp(1023.0, -24));
    CHECK(halfValue(0x0400) == std::ldexp(1.0, -14));
    CHECK(std::signbit(halfValue(0x8000)));
    CHECK(std::isinf(halfValue(0x7c00)));
    CHECK(std::isnan(halfValue(0x7e00)));
    const unsigned char expected[] = {0, 0, 0, 0};
    const unsigned char actual[] = {0x00, 0x3c, 0x00, 0xc0};
    VelocityStats stats;
    stats.add(actual, expected, 2, 3, 4, 1920, 1080);
    CHECK(stats.differing == 1 && stats.aboveThreshold == 1 && stats.nonfinite == 0);
    CHECK(stats.maxNdc[0] == 1 && stats.maxNdc[1] == 2);
    CHECK(stats.maxPixels[0] == 960 && stats.maxPixels[1] == 1080);
    CHECK(stats.first.subresource == 2 && stats.worst.x == 3 && stats.worst.y == 4);
    const unsigned char signedZero[] = {0, 0x80, 0, 0};
    stats.add(signedZero, expected, 0, 0, 0, 1920, 1080);
    CHECK(stats.signedZeroOnly == 1 && stats.differing == 2);
    const unsigned char nan[] = {0, 0x7e, 0, 0};
    stats.add(nan, expected, 0, 1, 0, 1920, 1080);
    CHECK(stats.nonfinite == 1 && stats.aboveThreshold == 2);
    CHECK(std::isinf(stats.maxPixels[0]) && std::isinf(stats.sumSquares[0]));

    VelocityStats boundaries;
    const unsigned char threshold[] = {0x00, 0x1c, 0, 0}; // 1/256 NDC at width 2
    const unsigned char above[] = {0x01, 0x1c, 0, 0}; // next binary16 value
    const unsigned char subnormal[] = {0x01, 0x00, 0, 0};
    boundaries.add(threshold, expected, 0, 0, 0, 2, 2);
    CHECK(boundaries.maxPixels[0] == 1.0 / 256.0 && boundaries.aboveThreshold == 0);
    boundaries.add(above, expected, 0, 0, 0, 2, 2);
    CHECK(boundaries.maxPixels[0] == halfValue(0x1c01) && boundaries.aboveThreshold == 1);
    boundaries.add(subnormal, expected, 0, 0, 0, 2, 2);
    CHECK(boundaries.differing == 3 && boundaries.aboveThreshold == 1);
    boundaries.add(subnormal, subnormal, 0, 0, 0, 2, 2);
    CHECK(boundaries.pixels == 4 && boundaries.differing == 3 && boundaries.aboveThreshold == 1);

    const unsigned char depthBefore[] = {1, 2, 3, 4};
    const unsigned char depthChanged[] = {2, 2, 3, 4};
    const unsigned char stencilChanged[] = {1, 2, 3, 5};
    CHECK(depthCovered(depthBefore, depthChanged));
    CHECK(!depthCovered(depthBefore, depthBefore));
    CHECK(!depthCovered(depthBefore, stencilChanged));
    VelocityStats policy;
    // The oracle velocity remains zero even though the depth changed.
    policy.add(subnormal, expected, 0, 0, 0, 2, 2, depthCovered(depthBefore, depthChanged));
    CHECK(policy.aboveThreshold == 0 && policy.unchangedMismatch == 0);
    policy.add(subnormal, expected, 0, 0, 0, 2, 2, depthCovered(depthBefore, depthBefore));
    CHECK(policy.unchangedMismatch == 1);
    policy.add(signedZero, expected, 0, 0, 0, 2, 2, depthCovered(depthBefore, stencilChanged));
    CHECK(policy.unchangedMismatch == 2);
    policy.add(above, expected, 0, 0, 0, 2, 2, true);
    CHECK(policy.aboveThreshold == 1 && policy.unchangedMismatch == 2);
    policy.add(nan, nan, 0, 0, 0, 2, 2, true);
    CHECK(policy.nonfinite == 1);

    // A prior accepted discrepancy must survive unchanged depth, including stencil-only changes.
    VelocityStats continuity;
    continuity.add(subnormal, expected, 0, 0, 0, 2, 2, false, subnormal, expected);
    CHECK(continuity.differing == 1 && continuity.unchangedMismatch == 0 && continuity.aboveThreshold == 0);
    continuity.add(expected, expected, 0, 0, 0, 2, 2, false, subnormal, expected);
    CHECK(continuity.unchangedMismatch == 1); // Actual changed even though the discrepancy disappeared.
    continuity.add(subnormal, subnormal, 0, 0, 0, 2, 2, false, subnormal, expected);
    CHECK(continuity.unchangedMismatch == 2); // Reference changed independently.
    continuity.add(signedZero, expected, 0, 0, 0, 2, 2,
        depthCovered(depthBefore, stencilChanged), expected, expected);
    CHECK(continuity.unchangedMismatch == 3);
    continuity.add(subnormal, expected, 0, 0, 0, 2, 2,
        depthCovered(depthBefore, depthChanged), expected, expected);
    CHECK(continuity.unchangedMismatch == 3); // New bounded difference is allowed inside coverage.
    continuity.add(above, expected, 0, 0, 0, 2, 2, true, expected, expected);
    CHECK(continuity.aboveThreshold == 1);
    continuity.add(nan, nan, 0, 0, 0, 2, 2, false, nan, nan);
    CHECK(continuity.nonfinite == 1 && continuity.unchangedMismatch == 3);

    const unsigned char zero4[8] = {};
    const unsigned char colourActual[8] = {1, 0x3c, 0, 0x80, 1, 0, 0, 0x40};
    const unsigned char colourExpected[8] = {0, 0x3c, 0, 0, 0, 0, 0, 0x3c};
    ColourStats colours;
    colours.add(colourActual, colourExpected, colourExpected, 3, 5, 7);
    CHECK(colours.pixels == 1 && colours.differing == 1 && colours.unchangedMismatch == 1);
    CHECK(colours.channel[0].maxUlp == 1 && colours.channel[1].maxUlp == 0);
    CHECK(colours.channel[2].maxAbs == std::ldexp(1.0, -24));
    CHECK(colours.channel[3].maxAbs == 1 && colours.channel[3].sumSquares == 1);
    CHECK(colours.channel[3].subresource == 3 && colours.channel[3].x == 5 && colours.channel[3].y == 7);
    colours.add(zero4, zero4, colourExpected, 0, 0, 0);
    CHECK(colours.differing == 1 && colours.unchangedMismatch == 1 && colours.pixels == 2);
    const unsigned char nonfinite4[8] = {0, 0x7e, 0, 0x7c, 0, 0, 0, 0};
    colours.add(nonfinite4, nonfinite4, nonfinite4, 0, 1, 0);
    CHECK(colours.channel[0].nonfinite == 1 && colours.channel[1].nonfinite == 1);
    CHECK(std::isinf(colours.channel[0].maxAbs) && colours.channel[0].x == 1);
    const unsigned char opposite[8] = {1, 0x80, 0, 0, 0, 0, 0, 0};
    const unsigned char positive[8] = {1, 0, 0, 0, 0, 0, 0, 0};
    ColourStats signs; signs.add(opposite, positive, zero4, 0, 0, 0);
    CHECK(signs.channel[0].maxUlp == 2 && signs.unchangedMismatch == 0);

    // Exercise each acceptance boundary independently at the required full-image count.
    constexpr size_t colourPixels = 2560u * 1440u;
    ColourStats acceptance;
    CHECK(!acceptance.accepted());
    acceptance.pixels = colourPixels;
    CHECK(acceptance.accepted());
    acceptance.pixels--;
    CHECK(!acceptance.accepted());
    acceptance.pixels += 2;
    CHECK(!acceptance.accepted());
    acceptance.pixels = colourPixels;
    auto& c = acceptance.channel[0];
    c.maxAbs = 1.0 / 512.0;
    c.maxUlp = 8;
    c.sumSquares = double(colourPixels) / (65536.0 * 65536.0);
    CHECK(acceptance.accepted());
    c.maxAbs = std::nextafter(c.maxAbs, std::numeric_limits<double>::infinity());
    CHECK(!acceptance.accepted());
    c.maxAbs = 1.0 / 512.0;
    c.maxUlp = 9;
    CHECK(!acceptance.accepted());
    c.maxUlp = 8;
    c.sumSquares = std::nextafter(c.sumSquares, std::numeric_limits<double>::infinity());
    CHECK(!acceptance.accepted());
    c.sumSquares = 0;
    c.nonfinite = 1;
    CHECK(!acceptance.accepted());
    c.nonfinite = 0;
    c.sumSquares = std::numeric_limits<double>::quiet_NaN();
    CHECK(!acceptance.accepted());
    c.sumSquares = 0;
    c.maxAbs = std::numeric_limits<double>::infinity();
    CHECK(!acceptance.accepted());

    ColourStats scissor;
    scissor.add(zero4, zero4, zero4, 0, 0, 0, false);
    scissor.add(opposite, positive, zero4, 0, 1, 0, true);
    CHECK(scissor.outsideScissorMismatch == 0);
    scissor.add(opposite, positive, zero4, 0, 2, 0, false);
    CHECK(scissor.outsideScissorMismatch == 1);
    scissor.pixels = colourPixels;
    CHECK(!scissor.accepted());
    ColourStats nonfiniteAcceptance;
    nonfiniteAcceptance.add(nonfinite4, nonfinite4, nonfinite4, 0, 0, 0);
    nonfiniteAcceptance.pixels = colourPixels;
    CHECK(!nonfiniteAcceptance.accepted());

}
