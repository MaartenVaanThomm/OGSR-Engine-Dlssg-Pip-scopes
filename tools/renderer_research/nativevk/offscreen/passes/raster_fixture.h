#pragma once
// What the wallmark and emissive expectations share: a CPU rasteriser with
// D3D's conventions (pixel centres, clockwise front, y down), bilinear
// sampling and the half/float helpers. Standard library only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace raster_fixture
{
constexpr uint32_t kWidth = 256, kHeight = 192;
constexpr size_t kPixels = size_t{kWidth} * kHeight;
constexpr float kProjectionX = 1.f, kProjectionY = 4.f / 3.f, kNear = 0.1f;

inline void projection(float out[16])
{
    std::fill(out, out + 16, 0.f);
    out[0] = kProjectionX;
    out[5] = kProjectionY;
    out[10] = out[11] = 1.f;
    out[14] = -kNear;
}
inline float ndcDepth(float viewZ) { return (viewZ - kNear) / viewZ; }

struct Rect // whole pixels
{
    int32_t x, y;
    uint32_t width, height;
    bool contains(uint32_t px, uint32_t py) const
    {
        return int64_t{px} >= x && int64_t{px} < int64_t{x} + width && int64_t{py} >= y && int64_t{py} < int64_t{y} + height;
    }
};

struct Texture // RGBA8, one mip, square
{
    uint32_t edge = 0;
    std::vector<uint8_t> texels;
};
// Bilinear with the weights rounded to 8 bits, as the sampler does.
inline std::array<float, 4> sample(const Texture& t, float u, float v, bool wrap)
{
    const float x = u * static_cast<float>(t.edge) - 0.5f, y = v * static_cast<float>(t.edge) - 0.5f;
    const float fx = std::round((x - std::floor(x)) * 256.f) / 256.f;
    const float fy = std::round((y - std::floor(y)) * 256.f) / 256.f;
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const int edge = static_cast<int>(t.edge);
    const auto address = [&](int i) { return wrap ? (i % edge + edge) % edge : std::clamp(i, 0, edge - 1); };
    std::array<float, 4> out{};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i)
        {
            const int tx = address(x0 + i), ty = address(y0 + j);
            const float weight = (i ? fx : 1.f - fx) * (j ? fy : 1.f - fy);
            for (int c = 0; c < 4; ++c)
                out[c] += weight * static_cast<float>(t.texels[static_cast<size_t>(ty * edge + tx) * 4 + c]) / 255.f;
        }
    return out;
}

struct Point // a view-space position (w = z) and its uv
{
    float x, y, z, u, v;
};

// Calls pixel(index, ndc depth, u, v) for every covered pixel centre and clears
// scored[index] for centres within edgePx of an edge.
template <class Pixel>
void triangle(const Point (&p)[3], bool cullBack, double edgePx, std::vector<uint8_t>& scored, Pixel&& pixel)
{
    float sx[3], sy[3], invW[3], exactX[3], exactY[3];
    for (int k = 0; k < 3; ++k)
    {
        invW[k] = 1.f / p[k].z;
        exactX[k] = (p[k].x * kProjectionX * invW[k] * 0.5f + 0.5f) * kWidth;
        exactY[k] = (0.5f - p[k].y * kProjectionY * invW[k] * 0.5f) * kHeight;
        // Vertices snap to 1/256 pixel (D3D11 and the GPU under test: 8
        // subpixel bits). It moves uv too: on the texture's wrap seam that is one
        // filter weight step.
        sx[k] = std::round(exactX[k] * 256.f) / 256.f;
        sy[k] = std::round(exactY[k] * 256.f) / 256.f;
    }
    const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
    if (area == 0.f || (cullBack && area < 0.f)) // positive: clockwise on screen
        return;
    for (uint32_t py = 0; py < kHeight; ++py)
        for (uint32_t px = 0; px < kWidth; ++px)
        {
            const float cx = static_cast<float>(px) + 0.5f, cy = static_cast<float>(py) + 0.5f;
            const size_t at = size_t{py} * kWidth + px;
            float weight[3];
            bool inside = true;
            for (int k = 0; k < 3; ++k)
            {
                const int a = (k + 1) % 3, c = (k + 2) % 3;
                const float ex = sx[c] - sx[a], ey = sy[c] - sy[a];
                weight[k] = (ex * (cy - sy[a]) - ey * (cx - sx[a])) / area;
                inside &= weight[k] >= 0.f;
                // The edge skip uses the unsnapped positions.
                const float dx = exactX[c] - exactX[a], dy = exactY[c] - exactY[a];
                const float t = std::clamp(((cx - exactX[a]) * dx + (cy - exactY[a]) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
                if (std::hypot(cx - exactX[a] - t * dx, cy - exactY[a] - t * dy) < edgePx)
                    scored[at] = 0;
            }
            if (!inside)
                continue;
            float sum = 0.f, ndc = 0.f, u = 0.f, v = 0.f;
            for (int k = 0; k < 3; ++k)
            {
                const float persp = weight[k] * invW[k];
                sum += persp;
                u += persp * p[k].u;
                v += persp * p[k].v;
                ndc += weight[k] * ndcDepth(p[k].z);
            }
            pixel(at, ndc, u / sum, v / sum);
        }
}

// "name value" lines, '#' comments. False when a name is missing or extra.
inline bool load(const std::string& path, std::initializer_list<std::pair<const char*, double*>> fields)
{
    std::ifstream file(path);
    std::map<std::string, double> values;
    for (std::string line; std::getline(file, line);)
    {
        if (line.empty() || line[0] == '#')
            continue;
        const size_t space = line.find(' ');
        if (space == std::string::npos)
            return false;
        values[line.substr(0, space)] = std::stod(line.substr(space + 1));
    }
    if (values.size() != fields.size())
        return false;
    for (const auto& [name, out] : fields)
    {
        const auto found = values.find(name);
        if (found == values.end() || !(found->second > 0))
            return false;
        *out = found->second;
    }
    return true;
}

inline float halfToFloat(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
        : exponent == 31              ? INFINITY
                                      : std::ldexp(static_cast<float>(mantissa + 1024), exponent - 25);
    return h >> 15 ? -value : value;
}
}
