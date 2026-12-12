#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace frozen
{
// Decode binary16 without relying on host floating-point packing or alignment.
inline double halfValue(uint16_t bits)
{
    const unsigned exponent = (bits >> 10) & 31, fraction = bits & 1023;
    double value = exponent == 0 ? std::ldexp(double(fraction), -24) :
        exponent == 31 ? (fraction ? std::numeric_limits<double>::quiet_NaN() :
            std::numeric_limits<double>::infinity()) : std::ldexp(double(1024 + fraction), int(exponent) - 25);
    return bits & 0x8000 ? -value : value;
}
inline uint16_t halfBits(const unsigned char* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
inline bool depthCovered(const unsigned char* before, const unsigned char* after)
{
    return before[0] != after[0] || before[1] != after[1] || before[2] != after[2];
}
struct VelocitySample
{
    size_t subresource{}, x{}, y{};
    double actual[2]{}, expected[2]{}, ndcError[2]{}, pixelError[2]{};
};
struct VelocityStats
{
    size_t pixels{}, differing{}, nonfinite{}, signedZeroOnly{}, aboveThreshold{}, unchangedMismatch{};
    double maxNdc[2]{}, maxPixels[2]{}, sumSquares[2]{}, sumNdcSquares[2]{};
    bool hasFirst{}, hasWorst{};
    VelocitySample first{}, worst{};
    double worstError{};
    void add(const unsigned char* actual, const unsigned char* expected, size_t subresource,
        size_t x, size_t y, size_t width, size_t height, bool covered = true,
        const unsigned char* previousActual = nullptr, const unsigned char* previousExpected = nullptr)
    {
        VelocitySample s{}; s.subresource = subresource; s.x = x; s.y = y;
        bool differs = false, zerosOnly = true, finite = true;
        for (size_t c = 0; c < 2; ++c)
        {
            const auto a = halfBits(actual + c * 2), e = halfBits(expected + c * 2);
            differs |= a != e;
            if (a != e && !((a & 0x7fff) == 0 && (e & 0x7fff) == 0)) zerosOnly = false;
            s.actual[c] = halfValue(a); s.expected[c] = halfValue(e);
            finite &= std::isfinite(s.actual[c]) && std::isfinite(s.expected[c]);
        }
        ++pixels;
        if (!covered)
        {
            bool unchanged = true;
            for (size_t c = 0; c < 4; ++c)
                unchanged &= previousActual && previousExpected ?
                    actual[c] == previousActual[c] && expected[c] == previousExpected[c] : actual[c] == expected[c];
            if (!unchanged) ++unchangedMismatch;
        }
        if (differs) { ++differing; if (zerosOnly) ++signedZeroOnly; if (!hasFirst) { first = s; hasFirst = true; } }
        if (!finite) ++nonfinite;
        double score = 0;
        for (size_t c = 0; c < 2; ++c)
        {
            // Nonfinite values cannot produce a meaningful error, so propagate infinity.
            const double error = std::isfinite(s.actual[c]) && std::isfinite(s.expected[c]) ?
                std::abs(s.actual[c] - s.expected[c]) : std::numeric_limits<double>::infinity();
            s.ndcError[c] = error; s.pixelError[c] = error * double(c == 0 ? width : height) / 2.0;
            if (error > maxNdc[c]) maxNdc[c] = error;
            if (s.pixelError[c] > maxPixels[c]) maxPixels[c] = s.pixelError[c];
            sumSquares[c] += s.pixelError[c] * s.pixelError[c];
            sumNdcSquares[c] += error * error;
            if (s.pixelError[c] > score) score = s.pixelError[c];
        }
        if (score > 1.0 / 256.0) ++aboveThreshold;
        if (!hasWorst || score > worstError) { worst = s; worstError = score; hasWorst = true; }
    }
};
}
