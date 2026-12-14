#pragma once

// Pure logic (std only) for the N6.1 reference-only idle crouch choice of
// CStalkerAnimationManager::legs_no_move_animation (xrGame/stalker_animation_legs.cpp).
//
// The N6.1 trace showed the first motion-choice difference between the R4 reference and Vulkan at
// the random idle pose (cr_idle_0 vs cr_idle_1) after identical earlier events: the ::Random stream
// position still depends on unrelated consumers. In the matched N6.1 reference runs only, the idle
// bit is therefore a stable hash of the reference seed, a fixed call-site constant, the object ID
// and the frame, the same scheme as cros_ref_delay in Layers/xrRender/LightTrack.cpp. The engine
// still performs its one normal ::Random.randI(2) draw so other consumers of the stream see the
// same sequence as before. Configured (non -1) choices and the default R4 / Vulkan paths are not
// touched. No object ID, frame, value or pose is special-cased, and the renderer is not an input.
//
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5)

#include <cstdint>

namespace vk_reference_pose
{
// Fixed call-site constant ("CRID"), analogous to cros_site_* in LightTrack.cpp.
constexpr std::uint32_t CrouchIdleSite = 0x43524944u;

// True only for the matched N6.1 reference runs: -immersion_reference active AND either the matched
// opaque R4 control (-r4_rigid_control) or Vulkan rigid mode, mirroring the join in xr_3da/device.cpp.
constexpr bool Active(bool referenceActive, bool matchedRigidControl, bool rigid, bool modeIsR4)
{
    return referenceActive && (matchedRigidControl || (rigid && !modeIsR4));
}

constexpr std::uint64_t Mix(std::uint64_t h, std::uint64_t w)
{
    h ^= w;
    h *= 1099511628211ull;
    return h;
}

constexpr std::uint64_t Avalanche(std::uint64_t z)
{
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// Idle bit (0 or 1). Same mixing order as cros_ref_delay: frame, seed, site, object ID.
constexpr int IdleBit(std::uint32_t seed, std::uint32_t site, std::uint32_t objectId, std::uint32_t frame)
{
    std::uint64_t h = 1469598103934665603ull;
    h = Mix(h, frame);
    h = Mix(h, seed);
    h = Mix(h, site);
    h = Mix(h, objectId);
    return static_cast<int>(Avalanche(h) % 2u);
}

// Crouch state to store. `drawn` is the value of the unconditional ::Random.randI(2) draw, which the
// caller makes first for config == -1 on every path.
constexpr int ResolveCrouchState(int config, int drawn, bool active, std::uint32_t seed, std::uint32_t objectId, std::uint32_t frame)
{
    if (config != -1)
        return config;
    return active ? IdleBit(seed, CrouchIdleSite, objectId, frame) : drawn;
}
} // namespace vk_reference_pose
