#pragma once
// Inputs of the V5 display fixtures. 320x180: bloom levels 8 to 64 have
// fractional blur_setup sizes (22.5, 11.25, 5.625, 2.8125), as at 2560x1440.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "display_expect.h"

namespace display::fixture
{
constexpr int width = 320, height = 180;

inline float hash(int x, int y, int channel)
{
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(channel) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 1023u) / 1023.f;
}
// Blocks of constant colour: edges for the filters, flat areas for exactness.
inline Image blocks(int w, int h, int block, int seed, float scale, Format format)
{
    Image image(w, h, format);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            image.store(x, y, {hash(x / block, y / block, seed) * scale, hash(x / block, y / block, seed + 1) * scale,
                hash(x / block, y / block, seed + 2) * scale, 1});
    return image;
}
inline Image scene() { return blocks(width, height, 12, 1, .9f, Format::half); }
// View depth in z: sky (0), HUD (1.2), near and far geometry.
inline Image position()
{
    Image image(width, height, Format::half);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            float z = 0;
            if (y > 120)
                z = 40.f;
            if ((x / 24) % 3 == 0 && y > 60)
                z = 9.f;
            if (x > 130 && x < 250 && y > 60 && y < 100)
                z = 1.2f;
            image.store(x, y, {0, 0, z, 1});
        }
    return image;
}
// The emissive draws' own RGBA8 target, cleared to black. Sparse bright squares.
inline Image emissive()
{
    Image image(width, height, Format::unorm8);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if ((x / 8) % 5 == 2 && (y / 8) % 4 == 1)
                image.store(x, y, {1.5f, .75f, .25f, 1}); // the first channel clips in RGBA8
    return image;
}
inline Image noise() { return blocks(8, 8, 1, 11, .8f, Format::unorm8); }
inline Image gradient()
{
    Image image(16, 16, Format::unorm8);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
        {
            const float a = saturate(1 - std::hypot(x - 7.5f, y - 7.5f) / 8);
            image.store(x, y, {1, .8f + .2f * hash(x, y, 4), .6f, a});
        }
    return image;
}

// Eye at the origin looking along +z, 90 degrees across.
inline View view()
{
    View v{};
    const float nearZ = .2f, q = 300.f / (300.f - nearZ);
    v.viewProjection[0] = 1.f;
    v.viewProjection[5] = float(width) / height;
    v.viewProjection[10] = q;
    v.viewProjection[11] = 1.f;
    v.viewProjection[14] = -nearZ * q;
    v.eyeDirection[2] = 1.f;
    return v;
}

// Holds pointers to its own members: do not copy.
struct Inputs
{
    Image sceneImage = scene(), positionImage = position(), emissiveImage = emissive(), noiseImage = noise(),
          gradientImage = gradient();
    SunShafts shafts{.8f * 3.3f * .3f, 1.f, 2.f, nullptr, nullptr, nullptr};
    FlareQuad flare{};
    Display display{};
    View camera = view();
    Inputs(const Inputs&) = delete;
    Inputs()
    {
        // The sun is in front, just up and right of the centre (the screen-space flare
        // only appears there); the light travels towards the eye.
        const float s[3] = {-.08f, -.06f, -1.f};
        const float n = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        for (int i = 0; i < 3; ++i)
            display.sunDirection[i] = s[i] / n;
        display.shafts = &shafts;
        display.flare = &flare;
        const float bloom[4] = {3.5f, 1.8f, 1.f, .6f}, blurSettings[4] = {3.f, 1.2f, 1.f, 1.f};
        const float grading[3] = {.52f, .5f, .47f}, sunColor[3] = {1.f, .85f, .6f};
        for (int i = 0; i < 4; ++i)
        {
            display.bloom[i] = bloom[i];
            display.blur[i] = blurSettings[i];
        }
        for (int i = 0; i < 3; ++i)
        {
            display.grading[i] = grading[i];
            display.sunColor[i] = sunColor[i];
        }
        display.exposure = 1.05f;
        display.gamma = 1.1f;
        display.saturation = 1.1f;
        display.flareBlend = .8f;
        display.blueNoise = &noiseImage;
        display.lensDirt = &noiseImage;
        display.aces = 1;
        // Sprite 10 units away, centred on the sun, across the HUD block.
        const float cx = .8f, cy = .6f, cz = 10.f, r = 2.5f;
        const float corners[4][4] = {{cx + r, cy - r, cz, 1}, {cx + r, cy + r, cz, 1},
            {cx - r, cy - r, cz, 1}, {cx - r, cy + r, cz, 1}};
        const float color[4] = {.9f, .7f, .5f, .85f};
        for (int i = 0; i < 4; ++i)
        {
            for (int j = 0; j < 4; ++j)
                flare.corners[i][j] = corners[i][j];
            flare.color[i] = color[i];
        }
        flare.image = &gradientImage;
    }
};

// The chain in R4's order. The sprite changes generic_combine, not the postprocess0 copy.
struct Chain
{
    Shafts shaftImages;
    Blur blurImages;
    Bloom bloomImages;
    Image combined;   // generic_combine after the final combine (= the postprocess0 copy)
    Image withSprite; // generic_combine after the sprite, the input of phase_pp
};
inline Chain run(const Inputs& in)
{
    Chain c;
    c.shaftImages = shafts(in.sceneImage, in.positionImage, in.display, in.camera);
    c.blurImages = blur(c.shaftImages.combined);
    c.bloomImages = bloom(c.blurImages.vertical, in.emissiveImage, in.positionImage, in.display, width, height);
    c.combined = finalCombine(c.shaftImages.combined, c.bloomImages.result, in.display, in.camera);
    c.withSprite = c.combined;
    flareSprite(c.withSprite, in.positionImage, in.flare, in.camera);
    return c;
}
}
