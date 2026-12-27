// Console settings the native renderer cannot honour (lead items 202 and 203).
// Where the native D3D12 renderer is the renderer (-r5_native_only, interactive
// and replay runs), it uses the value it supports and leaves the player's saved
// setting alone. Hybrid, -r5_native without _only and legacy N7 keep the player's
// value and the existing hard stop.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once

#include "../xrRenderDX10/level_live_mode.h"
#include "../xrRenderPC_R4/level_interactive.h"

namespace r5_options
{
inline constexpr float kDepthScale = 1.00001f; // xrRender_console.cpp default r2_ls_depth_scale
inline constexpr float kDepthBias = -0.00005f; // and r2_ls_depth_bias

inline bool substitute() noexcept
{
    static const bool value = level_interactive::nativeOnly() && !r5::legacyN7Mode();
    return value;
}

// The one predicate every substituted setting goes through, engine and native side.
template <typename T>
inline T pick(T player, T supported) noexcept
{
    return substitute() ? supported : player;
}
} // namespace r5_options
