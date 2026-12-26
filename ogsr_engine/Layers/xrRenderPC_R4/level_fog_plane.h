#pragma once
// Shared R4 fog_plane calculation. The active transform differs for HUD leaves.
namespace level_particle_bridge
{
inline bool copyFogPlane(const Fmatrix& matrix, float out[4])
{
    if (g_pGamePersistent == nullptr ||
        g_pGamePersistent->Environment().CurrentEnv == nullptr)
        return false;

    Fvector4 plane;
    plane.x = -(matrix._14 + matrix._13);
    plane.y = -(matrix._24 + matrix._23);
    plane.z = -(matrix._34 + matrix._33);
    plane.w = -(matrix._44 + matrix._43);
    const float denominator =
        -1.0f / _sqrt(_sqr(plane.x) + _sqr(plane.y) + _sqr(plane.z));
    if (!std::isfinite(denominator))
        return false;
    plane.mul(denominator);

    const auto& environment = *g_pGamePersistent->Environment().CurrentEnv;
    const float nearPlane = environment.fog_near;
    const float inverseRange = 1.0f / (environment.fog_far - nearPlane);
    if (!std::isfinite(nearPlane) || !std::isfinite(inverseRange))
        return false;
    Fvector4 result;
    result.set(
        -plane.x * inverseRange,
        -plane.y * inverseRange,
        -plane.z * inverseRange,
        1.0f - (plane.w - nearPlane) * inverseRange);
    out[0] = result.x;
    out[1] = result.y;
    out[2] = result.z;
    out[3] = result.w;
    return std::isfinite(out[0]) && std::isfinite(out[1]) &&
        std::isfinite(out[2]) && std::isfinite(out[3]);
}
}
