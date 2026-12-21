#pragma once
// N8 M1 portable motion contract (1C). Self-contained (C++ standard
// library only): no D3D/DXGI/Vulkan/engine types appear here. This header is
// the API-independent seam between the per-view producer, which fills one
// ViewMotion per rendered view (plus one ObjectMotion per moving rigid draw),
// and any consumer that needs screen-space motion vectors (velocity in NDC)
// without touching a renderer.
//
// Matrix convention (matches the engine's float[16] viewProjection usage in
// level_view::View): Mat4 stores 16 floats row-major, m[row * 4 + col], and
// points are row vectors transformed as v' = v * M. For a world/object point
// p = (x, y, z, 1):
//   clip.x = x*m[0] + y*m[4] + z*m[8]  + m[12]
//   clip.y = x*m[1] + y*m[5] + z*m[9]  + m[13]
//   clip.z = x*m[2] + y*m[6] + z*m[10] + m[14]
//   clip.w = x*m[3] + y*m[7] + z*m[11] + m[15]
// so translations live in m[12..14] and the perspective divisor is clip.w.
// multiply(a, b) returns a * b, the matrix that applies a first and then b
// (v * (a * b) == (v * a) * b), consistent with viewProjection == view *
// projection under the same row-vector convention.
//
// Velocity: computeVelocityNdc projects one point with the current
// view-projection and with the previous view-projection (reprojecting the
// point through the object's previous transform when an ObjectMotion is
// given) and writes outVelocity = currentNDC.xy - previousNDC.xy. It fails
// closed (returns false, error set) when there is no previous frame, when any
// matrix or the point is non-finite, or when either projection lands the
// point behind the camera (clip w <= 0 or non-finite NDC).
//
// validateMotion checks the structural contract only: every matrix finite
// and hasPrevious consistency - with hasPrevious == false the previous matrix
// must be bitwise identical to the current one (the same no-history rule as
// level_rigid::Draw), so a stale previous matrix cannot leak into a
// no-history frame. A previous matrix that was merely paired with the wrong
// view or object (swapped) is still a finite, well-formed matrix, so it
// passes validateMotion; the swap is caught by comparing the velocity from
// computeVelocityNdc against the expected value, as the unit tests do.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace level_motion {

struct Mat4 {
    float m[16]{};
};

struct ViewMotion {
    Mat4 view{};
    Mat4 projection{};
    Mat4 viewProjection{};
    Mat4 prevViewProjection{};
    bool hasPrevious = false;
    bool pip = false;
};

struct ObjectMotion {
    Mat4 current{};
    Mat4 previous{};
    bool hasPrevious = false;
    uint32_t id = 0;
};

inline Mat4 identity() {
    Mat4 r{};
    r.m[0] = 1.0f;
    r.m[5] = 1.0f;
    r.m[10] = 1.0f;
    r.m[15] = 1.0f;
    return r;
}

// Row-major, row-vector product: result applies a first, then b.
inline Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
                sum += a.m[row * 4 + k] * b.m[k * 4 + col];
            r.m[row * 4 + col] = sum;
        }
    }
    return r;
}

namespace detail {

inline bool isFinite(const Mat4& mat) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(mat.m[i]))
            return false;
    }
    return true;
}

inline bool sameBits(const Mat4& a, const Mat4& b) {
    return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
}

// v * M for v = (x, y, z, 1), row-major storage (see header convention).
inline void transformPoint(const Mat4& mat, const float p[3], float out[4]) {
    const float x = p[0];
    const float y = p[1];
    const float z = p[2];
    out[0] = x * mat.m[0] + y * mat.m[4] + z * mat.m[8] + mat.m[12];
    out[1] = x * mat.m[1] + y * mat.m[5] + z * mat.m[9] + mat.m[13];
    out[2] = x * mat.m[2] + y * mat.m[6] + z * mat.m[10] + mat.m[14];
    out[3] = x * mat.m[3] + y * mat.m[7] + z * mat.m[11] + mat.m[15];
}

} // namespace detail

inline bool validateMotion(const ViewMotion& vm, const ObjectMotion* obj, std::string& error) {
    error.clear();
    if (!detail::isFinite(vm.view)) {
        error = "motion_non_finite_view";
        return false;
    }
    if (!detail::isFinite(vm.projection)) {
        error = "motion_non_finite_projection";
        return false;
    }
    if (!detail::isFinite(vm.viewProjection)) {
        error = "motion_non_finite_view_projection";
        return false;
    }
    if (!detail::isFinite(vm.prevViewProjection)) {
        error = "motion_non_finite_prev_view_projection";
        return false;
    }
    // No-history frames must not carry a stale previous matrix.
    if (!vm.hasPrevious && !detail::sameBits(vm.prevViewProjection, vm.viewProjection)) {
        error = "motion_prev_without_history";
        return false;
    }
    if (obj != nullptr) {
        if (!detail::isFinite(obj->current)) {
            error = "motion_non_finite_object_current";
            return false;
        }
        if (!detail::isFinite(obj->previous)) {
            error = "motion_non_finite_object_previous";
            return false;
        }
        if (!obj->hasPrevious && !detail::sameBits(obj->previous, obj->current)) {
            error = "motion_object_prev_without_history";
            return false;
        }
    }
    return true;
}

// outVelocity = currentNDC.xy - previousNDC.xy. When obj is non-null,
// worldPos is the point in object (local) space and is reprojected through
// obj->current for the current frame and obj->previous for the previous
// frame; when obj is null, worldPos is already in world space.
inline bool computeVelocityNdc(const ViewMotion& vm, const float worldPos[3],
                               const ObjectMotion* obj, float outVelocity[2],
                               std::string& error) {
    error.clear();
    outVelocity[0] = 0.0f;
    outVelocity[1] = 0.0f;
    if (!validateMotion(vm, obj, error))
        return false;
    if (!vm.hasPrevious) {
        error = "motion_no_previous_frame";
        return false;
    }
    if (obj != nullptr && !obj->hasPrevious) {
        error = "motion_object_no_previous";
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(worldPos[i])) {
            error = "motion_non_finite_world_pos";
            return false;
        }
    }

    // Object-space point to per-frame world points.
    float curWorld[3] = {worldPos[0], worldPos[1], worldPos[2]};
    float prevWorld[3] = {worldPos[0], worldPos[1], worldPos[2]};
    if (obj != nullptr) {
        float clip[4];
        detail::transformPoint(obj->current, worldPos, clip);
        curWorld[0] = clip[0];
        curWorld[1] = clip[1];
        curWorld[2] = clip[2];
        detail::transformPoint(obj->previous, worldPos, clip);
        prevWorld[0] = clip[0];
        prevWorld[1] = clip[1];
        prevWorld[2] = clip[2];
    }

    float curClip[4];
    float prevClip[4];
    detail::transformPoint(vm.viewProjection, curWorld, curClip);
    detail::transformPoint(vm.prevViewProjection, prevWorld, prevClip);
    if (!std::isfinite(curClip[3]) || curClip[3] <= 0.0f) {
        error = "motion_behind_camera_current";
        return false;
    }
    if (!std::isfinite(prevClip[3]) || prevClip[3] <= 0.0f) {
        error = "motion_behind_camera_previous";
        return false;
    }
    const float curNdcX = curClip[0] / curClip[3];
    const float curNdcY = curClip[1] / curClip[3];
    const float prevNdcX = prevClip[0] / prevClip[3];
    const float prevNdcY = prevClip[1] / prevClip[3];
    if (!std::isfinite(curNdcX) || !std::isfinite(curNdcY) ||
        !std::isfinite(prevNdcX) || !std::isfinite(prevNdcY)) {
        error = "motion_non_finite_ndc";
        return false;
    }
    outVelocity[0] = curNdcX - prevNdcX;
    outVelocity[1] = curNdcY - prevNdcY;
    return true;
}

} // namespace level_motion
