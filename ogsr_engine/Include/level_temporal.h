#pragma once
// Portable main-view temporal resolve reference (N8 M1 1E). Self-contained
// (C++ standard library only). This is the CPU contract the GPU TAA pass
// follows; it models the measured R4 main path: rt_Generic_0 history in
// rt_Generic_0_prev, reset copies current over history
// (ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp ProcessTAA), and the
// history is only valid after a presented frame warms it. Wrong jitter phase
// and stale-generation history are rejected, never blended. The scope/PiP
// view does NOT use this resolve (see level_pip.h).

#include <cmath>
#include <cstdint>
#include <string>

namespace level_temporal {

constexpr float kHistoryWeight = 0.925f;
constexpr float kBicubicSharpness = 0.468f;
// NDC spans [-1, 1] x [-1, 1] -> image diagonal squared is 2^2 + 2^2 = 8.
constexpr float kMaxVelocityNdcSq = 8.0f;

// Previous pixel for a current pixel under an NDC velocity (1C convention:
// velocity = current NDC - previous NDC). Pixel x grows with NDC x; pixel y
// grows against NDC y, hence the sign difference.
inline void reproject(int x, int y, const float velocityNdc[2], int width, int height,
                      int& prevX, int& prevY) {
    prevX = static_cast<int>(std::lround(static_cast<float>(x) - velocityNdc[0] * 0.5f * static_cast<float>(width)));
    prevY = static_cast<int>(std::lround(static_cast<float>(y) + velocityNdc[1] * 0.5f * static_cast<float>(height)));
}

// Continuous reprojected pixel-center coordinate matching reproject() and
// postprocess_taa.ps (tc0 - mv * float2(0.5, -0.5)).
inline void reprojectContinuous(int x, int y, const float velocityNdc[2], int width, int height,
                                float& prevX, float& prevY) {
    prevX = static_cast<float>(x) - velocityNdc[0] * 0.5f * static_cast<float>(width);
    prevY = static_cast<float>(y) + velocityNdc[1] * 0.5f * static_cast<float>(height);
}

// Exact R4 postprocess_taa.ps velocity magnitude encoding and history weight.
inline float computeMotionMag(const float velocityNdc[2]) {
    const float len = std::sqrt(velocityNdc[0] * velocityNdc[0] + velocityNdc[1] * velocityNdc[1]);
    return std::sqrt(5.0f * len);
}

inline bool isValidVelocity(const float velocityNdc[2]) {
    if (!std::isfinite(velocityNdc[0]) || !std::isfinite(velocityNdc[1]))
        return false;
    const float lenSq = velocityNdc[0] * velocityNdc[0] + velocityNdc[1] * velocityNdc[1];
    return std::isfinite(lenSq) && lenSq <= kMaxVelocityNdcSq;
}

inline float computeHistoryWeight(float maxWeight, float currentMag, float previousMag) {
    if (!std::isfinite(maxWeight) || !std::isfinite(currentMag) || !std::isfinite(previousMag) ||
        currentMag < 0.0f || previousMag < 0.0f) {
        return 0.0f;
    }
    const float delta = std::fabs(currentMag * currentMag - previousMag * previousMag) * 0.2f;
    const float t = 1.0f - std::sqrt(delta) * 8.0f;
    const float sat = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return maxWeight * sat;
}

// Exact R4 postprocess_taa.ps SMAABicubicFilter arithmetic (applied in the
// existing linear pre-grade domain; A1 measured 1-step linear-vs-display
// difference at H=0.9982-0.9986, MAE 0.50-0.52 codes).
inline float smaaBicubicFilter(float top, float bottom, float left, float right,
                               float center, float prev, float fx, float fy) {
    const float wx = kBicubicSharpness * (fx * fx - fx);
    const float wy = kBicubicSharpness * (fy * fy - fy);
    const float lr = left * (1.0f - fx) + right * fx;
    const float tb = top * (1.0f - fy) + bottom * fy;
    const float cw = wx + wy;
    const float num = lr * wx + tb * wy + (1.0f + cw) * prev - cw * center;
    const float den = cw + 1.0f;
    return num / den;
}

// Exact R4 postprocess_taa.ps 3x3 closest-depth offset selection (row-major
// (-1,-1)..(1,1), strict '<' starting from depth 1.0 and offset (0,0)).
inline void selectClosestDepthOffset(int x, int y, const float* depth, int width, int height,
                                     int& outOx, int& outOy) {
    outOx = 0;
    outOy = 0;
    if (!depth)
        return;
    float closest = 1.0f;
    for (int oy = -1; oy <= 1; ++oy) {
        int ny = y + oy;
        if (ny < 0) ny = 0;
        if (ny >= height) ny = height - 1;
        for (int ox = -1; ox <= 1; ++ox) {
            int nx = x + ox;
            if (nx < 0) nx = 0;
            if (nx >= width) nx = width - 1;
            const float d = depth[ny * width + nx];
            if (d < closest) {
                closest = d;
                outOx = ox;
                outOy = oy;
            }
        }
    }
}

// Near-field hands and equipment share a temporal surface class.
constexpr bool isHudSurface(uint32_t id) { return (id >> 28) >= 0xeu; }

struct Jitter {
    float x = 0.f;
    float y = 0.f;
};

// The frame records store raster pixels. A missing predecessor carries no
// correction. NDC y grows opposite to raster y.
inline Jitter jitterDeltaNdc(Jitter current, const Jitter* previous, int width, int height) {
    if (!previous)
        return {};
    return {2.f * (current.x - previous->x) / static_cast<float>(width),
           -2.f * (current.y - previous->y) / static_cast<float>(height)};
}

struct Input {
    const float* current = nullptr;  // RGB, width*height*3
    const float* history = nullptr;  // RGB, same size; may be null when invalid
    const float* velocity = nullptr; // NDC xy per pixel; null means zero motion
    const float* depth = nullptr;    // optional D32 depth, width*height; null = own pixel
    const float* historyMotionMag = nullptr; // optional previous mags.x, width*height; null = 0
    const uint32_t* currentId = nullptr; // width*height native object IDs
    const uint32_t* historyId = nullptr; // IDs from the frame that wrote history
    int width = 0;
    int height = 0;
    uint32_t jitterPhase = 0;
    uint32_t expectedJitterPhase = 0;
    uint32_t generation = 0;
    uint32_t historyGeneration = 0;
    bool historyValid = false;
    // No history because of a camera cut, not startup, reload or resize. As in R4
    // the frame still stores its motion magnitude: large where the old picture
    // holds the pixel, so the next frame ignores this one, and 0 elsewhere.
    bool cameraCut = false;
    float historyWeight = kHistoryWeight; // max weight cap (0.925 matching R4)
    Jitter worldJitterDeltaNdc{}; // actual bound velocity includes this delta for world draws
};

// Resolves one frame. outUsedHistory (width*height, may be null) reports per
// pixel whether history contributed. outMotionMag (width*height, may be null)
// receives the R4 motion magnitude history plane (0 on warm-up/fallback).
// Uses 3x3 closest-depth velocity selection, bilinear history sampling across
// 4 explicit taps, strict HUD/world rejection on all contributing taps,
// SMAABicubicFilter, 3x3 current min/max clamp, and R4 velocity-magnitude
// history weighting capped at in.historyWeight.
// Out-of-bounds contributing taps or any tap crossing the HUD/world boundary
// fall back to current. Exact integer right/bottom border samples with zero
// fractional weight reuse the in-bounds tap rather than rejecting the border.
inline bool resolve(const Input& in, float* out, bool* outUsedHistory, std::string& error,
                    float* outMotionMag = nullptr) {
    if (!in.current || !out || in.width <= 0 || in.height <= 0) { error = "temporal_bad_input"; return false; }
    if (in.jitterPhase != in.expectedJitterPhase) { error = "temporal_wrong_jitter_phase"; return false; }
    if (in.historyValid && in.historyGeneration != in.generation) { error = "temporal_stale_history"; return false; }
    if (in.historyValid && !in.history) { error = "temporal_missing_history"; return false; }
    if (in.historyValid && (!in.currentId || !in.historyId)) { error = "temporal_missing_surface"; return false; }

    const float maxW = in.historyWeight;
    auto clampX = [&](int v) { return v < 0 ? 0 : (v >= in.width ? in.width - 1 : v); };
    auto clampY = [&](int v) { return v < 0 ? 0 : (v >= in.height ? in.height - 1 : v); };

    for (int y = 0; y < in.height; ++y) {
        for (int x = 0; x < in.width; ++x) {
            const int px = y * in.width + x;
            float* dst = out + px * 3;
            const float* cur = in.current + px * 3;
            bool used = false;
            float motionMag = 0.0f;
            const bool cut = in.cameraCut && !in.historyValid && in.currentId;
            const bool curFinite =
                std::isfinite(cur[0]) && std::isfinite(cur[1]) && std::isfinite(cur[2]);
            if ((in.historyValid || cut) && curFinite) {
                int dox = 0, doy = 0;
                selectClosestDepthOffset(x, y, in.depth, in.width, in.height, dox, doy);
                const int mvX = clampX(x + dox);
                const int mvY = clampY(y + doy);
                const int mvPx = mvY * in.width + mvX;

                float vel[2] = {0.f, 0.f};
                const uint32_t curId = in.currentId[px];
                const uint32_t mvId = in.currentId[mvPx];
                bool velValid = true;
                if (in.velocity) {
                    vel[0] = in.velocity[mvPx * 2];
                    vel[1] = in.velocity[mvPx * 2 + 1];
                    velValid = isValidVelocity(vel);
                    // Stage D/D2 jitter compensation follows the velocity writer:
                    // only world draws carry worldJitterDeltaNdc.
                    if (velValid && mvId != 0 && !isHudSurface(mvId) && (vel[0] != 0.f || vel[1] != 0.f)) {
                        vel[0] -= in.worldJitterDeltaNdc.x;
                        vel[1] -= in.worldJitterDeltaNdc.y;
                        velValid = isValidVelocity(vel);
                    }
                }
                if (velValid) {
                    float prevXf = 0.f, prevYf = 0.f;
                    reprojectContinuous(x, y, vel, in.width, in.height, prevXf, prevYf);
                    // Float bounds check before int cast avoids UB on extreme velocities.
                    const bool floatInBounds =
                        std::isfinite(prevXf) && std::isfinite(prevYf) &&
                        prevXf >= 0.f && prevYf >= 0.f &&
                        prevXf <= static_cast<float>(in.width - 1) &&
                        prevYf <= static_cast<float>(in.height - 1);
                    if (floatInBounds && cut) {
                        motionMag = computeMotionMag(vel);
                    } else if (floatInBounds) {
                        const int x0 = static_cast<int>(std::floor(prevXf));
                        const int y0 = static_cast<int>(std::floor(prevYf));
                        const float fx = prevXf - static_cast<float>(x0);
                        const float fy = prevYf - static_cast<float>(y0);
                        const int sx1 = fx > 0.f ? x0 + 1 : x0;
                        const int sy1 = fy > 0.f ? y0 + 1 : y0;
                        const int p00 = y0 * in.width + x0;
                        const int p10 = y0 * in.width + sx1;
                        const int p01 = sy1 * in.width + x0;
                        const int p11 = sy1 * in.width + sx1;
                        const bool curHud = isHudSurface(curId);
                        const bool allSameClass =
                            (curHud == isHudSurface(in.historyId[p00])) &&
                            (curHud == isHudSurface(in.historyId[p10])) &&
                            (curHud == isHudSurface(in.historyId[p01])) &&
                            (curHud == isHudSurface(in.historyId[p11]));
                        const float* h00 = in.history + p00 * 3;
                        const float* h10 = in.history + p10 * 3;
                        const float* h01 = in.history + p01 * 3;
                        const float* h11 = in.history + p11 * 3;
                        const bool histFinite =
                            std::isfinite(h00[0]) && std::isfinite(h00[1]) && std::isfinite(h00[2]) &&
                            std::isfinite(h10[0]) && std::isfinite(h10[1]) && std::isfinite(h10[2]) &&
                            std::isfinite(h01[0]) && std::isfinite(h01[1]) && std::isfinite(h01[2]) &&
                            std::isfinite(h11[0]) && std::isfinite(h11[1]) && std::isfinite(h11[2]);
                        const int nearX = clampX(static_cast<int>(std::floor(prevXf + 0.5f)));
                        const int nearY = clampY(static_cast<int>(std::floor(prevYf + 0.5f)));
                        const float prevMag = in.historyMotionMag
                            ? in.historyMotionMag[nearY * in.width + nearX]
                            : 0.0f;
                        const bool prevMagValid = std::isfinite(prevMag) && prevMag >= 0.0f;
                        if (allSameClass && histFinite && prevMagValid) {
                            float nRgb[9][3]{};
                            bool nbrFinite = true;
                            for (int oy = -1; oy <= 1; ++oy) {
                                const int ny = clampY(y + oy);
                                for (int ox = -1; ox <= 1; ++ox) {
                                    const int nx = clampX(x + ox);
                                    const int idx = (oy + 1) * 3 + (ox + 1);
                                    const float* src = (ox == 0 && oy == 0)
                                        ? cur
                                        : in.current + (ny * in.width + nx) * 3;
                                    nRgb[idx][0] = src[0];
                                    nRgb[idx][1] = src[1];
                                    nRgb[idx][2] = src[2];
                                    if (!std::isfinite(src[0]) || !std::isfinite(src[1]) ||
                                        !std::isfinite(src[2])) {
                                        nbrFinite = false;
                                    }
                                }
                            }
                            if (nbrFinite) {
                                const float curMag = computeMotionMag(vel);
                                const float w = computeHistoryWeight(maxW, curMag, prevMag);
                                for (int c = 0; c < 3; ++c) {
                                    const float top = h00[c] * (1.f - fx) + h10[c] * fx;
                                    const float bot = h01[c] * (1.f - fx) + h11[c] * fx;
                                    float histVal = top * (1.f - fy) + bot * fy;
                                    histVal = smaaBicubicFilter(
                                        nRgb[1][c], nRgb[7][c], nRgb[3][c], nRgb[5][c],
                                        cur[c], histVal, fx, fy);

                                    float lo = cur[c], hi = cur[c];
                                    for (int i = 0; i < 9; ++i) {
                                        if (nRgb[i][c] < lo) lo = nRgb[i][c];
                                        if (nRgb[i][c] > hi) hi = nRgb[i][c];
                                    }
                                    const float clamped = histVal < lo ? lo : (histVal > hi ? hi : histVal);
                                    dst[c] = cur[c] * (1.f - w) + clamped * w;
                                }
                                motionMag = curMag;
                                used = true;
                            }
                        }
                    }
                }
            }
            if (!used) { dst[0] = cur[0]; dst[1] = cur[1]; dst[2] = cur[2]; }
            if (outUsedHistory) outUsedHistory[px] = used;
            if (outMotionMag) outMotionMag[px] = motionMag;
        }
    }
    return true;
}

} // namespace level_temporal
