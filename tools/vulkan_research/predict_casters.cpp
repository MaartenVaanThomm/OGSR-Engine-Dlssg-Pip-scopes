// Depth rasterizer of one sun cascade for predict_casters.py.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
//
// predict_casters_raster <size> <triangles.bin> <textures.bin> <out.bin>
// triangles: Triangle records, positions in the cascade's clip space (w = 1).
// textures: uint32 count, then per texture uint32 width, height and width*height alpha bytes.
// out: size*size nearest depth (float), its caster id (int32), and the nearest
// depth of any other caster (float).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

struct Triangle
{
    float p[9], uv[6];
    int32_t id, texture;
    float alphaRef;
};

struct Texture
{
    uint32_t width, height;
    std::vector<uint8_t> alpha;
};

static void read(FILE* f, void* data, size_t bytes)
{
    if (bytes && std::fread(data, 1, bytes, f) != bytes)
        std::exit(2);
}

int main(int argc, char** argv)
{
    if (argc != 5)
        return 2;
    const int size = std::atoi(argv[1]);
    std::vector<Texture> textures;
    FILE* f = std::fopen(argv[3], "rb");
    if (!f)
        return 2;
    uint32_t count = 0;
    read(f, &count, 4);
    textures.resize(count);
    for (Texture& t : textures)
    {
        read(f, &t.width, 4), read(f, &t.height, 4);
        t.alpha.resize(size_t(t.width) * t.height);
        read(f, t.alpha.data(), t.alpha.size());
    }
    std::fclose(f);

    const size_t texels = size_t(size) * size;
    std::vector<float> first(texels, 2.f), second(texels, 2.f);
    std::vector<int32_t> owner(texels, -1);
    FILE* in = std::fopen(argv[2], "rb");
    if (!in)
        return 2;
    Triangle t;
    while (std::fread(&t, sizeof t, 1, in) == 1)
    {
        float x[3], y[3], z[3];
        for (int i = 0; i < 3; ++i)
        {
            x[i] = (t.p[i * 3] + 1.f) * 0.5f * size;
            y[i] = (1.f - t.p[i * 3 + 1]) * 0.5f * size;
            z[i] = t.p[i * 3 + 2];
        }
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (area == 0.f || !std::isfinite(area))
            continue;
        const int left = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]}))));
        const int right = std::min(size - 1, int(std::ceil(std::max({x[0], x[1], x[2]}))));
        const int top = std::max(0, int(std::floor(std::min({y[0], y[1], y[2]}))));
        const int bottom = std::min(size - 1, int(std::ceil(std::max({y[0], y[1], y[2]}))));
        for (int py = top; py <= bottom; ++py)
            for (int px = left; px <= right; ++px)
            {
                const float cx = px + 0.5f, cy = py + 0.5f;
                const float a = ((x[1] - cx) * (y[2] - cy) - (x[2] - cx) * (y[1] - cy)) / area;
                const float b = ((x[2] - cx) * (y[0] - cy) - (x[0] - cx) * (y[2] - cy)) / area;
                const float c = 1.f - a - b;
                if (a < 0.f || b < 0.f || c < 0.f)
                    continue;
                const float depth = a * z[0] + b * z[1] + c * z[2];
                const size_t at = size_t(py) * size + px;
                if (owner[at] == t.id ? depth >= first[at] : depth >= second[at])
                    continue;
                if (t.texture >= 0)
                {
                    const Texture& tex = textures[t.texture];
                    float u = a * t.uv[0] + b * t.uv[2] + c * t.uv[4];
                    float v = a * t.uv[1] + b * t.uv[3] + c * t.uv[5];
                    u -= std::floor(u), v -= std::floor(v);
                    const uint32_t tx = std::min(tex.width - 1, uint32_t(u * tex.width));
                    const uint32_t ty = std::min(tex.height - 1, uint32_t(v * tex.height));
                    if (tex.alpha[size_t(ty) * tex.width + tx] < t.alphaRef * 255.f)
                        continue;
                }
                if (owner[at] == t.id)
                    first[at] = depth;
                else if (depth < first[at])
                    second[at] = first[at], first[at] = depth, owner[at] = t.id;
                else
                    second[at] = depth;
            }
    }
    std::fclose(in);
    FILE* out = std::fopen(argv[4], "wb");
    if (!out)
        return 2;
    std::fwrite(first.data(), 4, texels, out);
    std::fwrite(owner.data(), 4, texels, out);
    std::fwrite(second.data(), 4, texels, out);
    return std::fclose(out) ? 2 : 0;
}
