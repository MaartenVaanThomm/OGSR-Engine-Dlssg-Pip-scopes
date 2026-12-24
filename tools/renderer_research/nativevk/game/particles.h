#pragma once
// Particle pass (ABI 13 Blended::particles): the offscreen host and, later, the
// module record the same commands.
//
// Blending follows R4: the fragment shader must write gamma-encoded colour
// (particle_spv.h, not the linearising d1c6ee9f0 PSMain) into a gamma-encoded
// scene. Encoding a linear scene before this pass and decoding it afterwards is
// a separate step that is NOT here: open until DX12 N8 M2 is accepted.
//
// Raster state: R4 sets the cull mode per effect (ParticleEffect.cpp:563):
// none unless the effect has dfCulling, then CULL_CCW or CULL_CW. The front
// face is clockwise on screen (dx10StateUtils.cpp:120; CULL_CCW is D3D back,
// :25). vk_frame::ParticleDraw carries no cull mode, so every draw gets the
// no-flag state, none: effects with dfCulling are wrong until the format has it.
//
// Clamped sprite addressing (Blender_Particle.cpp:103, oClamp) and HUD-mode
// particles are not in ABI 13 either. prepare() takes them as ABI 14's
// ParticleDraw::state: bit 0 no culling, bit 1 clamped sprite, bit 2 HUD
// projection. Clamping applies to the colour sprite only; R4's sampler change
// is on smp_base.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "gpu_pass.h"
#include "textures.h"
#include "vk_frame.h"

namespace gamevk
{
class Particles
{
public:
    enum class Stage
    {
        Scene, // Blended::additive, then Blended::sorted
        Mask   // Blended::distort
    };
    struct Shaders
    {
        Shader vertex, pixel, distort;
    };
    // cull: the default is R4's state for an effect without dfCulling; other
    // values only serve the test until vk_frame carries them. gpu_pass.h fixes
    // the front face to VK_FRONT_FACE_CLOCKWISE, which is D3D's clockwise
    // because setViewport's negative height keeps D3D's picture.
    Particles(VkPhysicalDevice physical, VkDevice device, const Shaders& shaders, VkFormat scene, VkFormat mask,
        VkFormat depth, VkCullModeFlags cull = VK_CULL_MODE_NONE);
    ~Particles();
    Particles(const Particles&) = delete;
    Particles& operator=(const Particles&) = delete;

    // states: empty (ABI 13: repeated sprite, no culling) or one ABI 14 state
    // per particle draw, by index. Throws by name on a culled or HUD particle
    // and on an unknown bit.
    // Copies the particle vertices and binds this frame's resources. images
    // holds Frame::images by index. position is the view-space position buffer
    // (z is read per pixel), in SHADER_READ_ONLY_OPTIMAL. One instance per
    // frame in flight: the previous use must have completed.
    void prepare(const vk_frame::Blended& blended, const Textures& images, uint32_t imageCount, VkImageView position,
        const float viewProjection[16], std::span<const uint32_t> states = {});

    // Records inside the caller's dynamic rendering (colour of the stage and the
    // camera depth, which is tested and not written) after the caller set the
    // viewport (setViewport). Walks the stage's lists in order. A transparent
    // item goes to other, which may rebind anything; without it such an item
    // throws.
    void record(VkCommandBuffer command, Stage stage,
        const std::function<void(const vk_frame::PassItem&)>& other = {}) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
