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
// Also not in the frame format: clamped sprite addressing
// (Blender_Particle.cpp oClamp) and HUD-mode particles.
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
    // For all pipelines. The defaults are R4's state for an effect without
    // dfCulling; other values only serve the test until vk_frame carries them.
    // VK_FRONT_FACE_CLOCKWISE is D3D's clockwise because setViewport's negative
    // height keeps D3D's picture, and Vulkan takes winding in framebuffer space.
    struct Raster
    {
        VkCullModeFlags cull = VK_CULL_MODE_NONE;
        VkFrontFace front = VK_FRONT_FACE_CLOCKWISE;
    };

    Particles(VkPhysicalDevice physical, VkDevice device, const Shaders& shaders, VkFormat scene, VkFormat mask,
        VkFormat depth, const Raster& raster = {});
    ~Particles();
    Particles(const Particles&) = delete;
    Particles& operator=(const Particles&) = delete;

    // Copies the particle vertices and binds this frame's resources. images
    // holds Frame::images by index. position is the view-space position buffer
    // (z is read per pixel), in SHADER_READ_ONLY_OPTIMAL. One instance per
    // frame in flight: the previous use must have completed.
    void prepare(const vk_frame::Blended& blended, const Textures& images, uint32_t imageCount, VkImageView position,
        const float viewProjection[16]);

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
