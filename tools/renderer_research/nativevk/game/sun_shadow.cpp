// The three sun cascades: targets and layouts here, drawing in
// caster_recorder.cpp, which also cites the state sources.
//  depth format  D24S8: DX12 d1c6ee9f0 r5_native_shadow_targets.h:333,421;
//                R4 xrRenderPC_R4/r4_rendertarget.cpp:345-348.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "sun_shadow.h"

#include "gpu_pass.h"

#include <array>
#include <stdexcept>

namespace gamevk
{
struct SunShadowPass::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    CasterRecorder recorder;
    std::array<std::unique_ptr<Target>, 3> targets;

    State(VkPhysicalDevice physicalDevice, VkDevice dev)
        : physical(physicalDevice), device(dev), recorder(physicalDevice, dev) {}
};

SunShadowPass::SunShadowPass(VkPhysicalDevice physical, VkDevice device)
    : state_(std::make_unique<State>(physical, device))
{
}
SunShadowPass::~SunShadowPass() = default;

void SunShadowPass::record(VkCommandBuffer command, const SunCasters& in)
{
    if (!in.sun)
        throw std::runtime_error("sun shadow: missing inputs");
    std::array<CasterTarget, 3> draws{};
    for (uint32_t c = 0; c < 3; ++c)
    {
        const uint32_t edge = c < 2 ? in.sun->nearEdge : in.sun->farEdge;
        std::unique_ptr<Target>& target = state_->targets[c];
        if (!target || target->extent().width != edge)
            target = std::make_unique<Target>(state_->physical, state_->device, VK_FORMAT_D24_UNORM_S8_UINT, edge, edge);
        target->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        draws[c] = {&in.sun->cascades[c], target->view(), edge};
    }
    const CasterInputs inputs{in.wind, in.meshes, in.meshCount, in.level, in.levelTextures, in.frameImages};
    state_->recorder.record(command, inputs, draws, in.twoSidedStatic ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT);
    for (const std::unique_ptr<Target>& target : state_->targets)
        target->transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}

const Target& SunShadowPass::cascade(uint32_t index) const { return *state_->targets.at(index); }
}
