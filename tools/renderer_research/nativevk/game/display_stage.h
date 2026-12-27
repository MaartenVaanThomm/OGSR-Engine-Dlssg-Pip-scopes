#pragma once
// What R4 does between the lit scene and the UI, on a submit-route frame with a
// display section (ABI 14, N7_DISPLAY_FORMAT.md): scene encoding, forward and
// blended draws, then the display chain into the swapchain image. One per frame
// slot. It also holds the V5 capture dumps of the slot.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <filesystem>
#include <memory>
#include <span>

#include "vk_frame.h"

namespace gamevk
{
class DisplayChain;
class LevelGpu;
class Textures;

struct DisplayStageInputs
{
    uint32_t slot = 0;
    VkExtent2D extent{};
    const vk_frame::Frame* frame = nullptr; // validated; views[0] has a display section
    const LevelGpu* level = nullptr;
    const Textures* levelTextures = nullptr;
    const Textures* frameImages = nullptr; // by Frame::images index
    std::span<const VkImageView> cubes;    // by Frame::cubes index
    VkImageView environment = VK_NULL_HANDLE;
    VkImageView sky[2]{};
    // The lit, linear scene; COLOR_ATTACHMENT_OPTIMAL before and after.
    VkImage scene = VK_NULL_HANDLE;
    VkImageView sceneView = VK_NULL_HANDLE;
    VkImageView position = VK_NULL_HANDLE, accum = VK_NULL_HANDLE; // SHADER_READ_ONLY_OPTIMAL
    VkImageView depth = VK_NULL_HANDLE; // D32_SFLOAT, DEPTH_STENCIL_ATTACHMENT_OPTIMAL
    // The swapchain image, BGRA8, COLOR_ATTACHMENT_OPTIMAL before and after.
    VkImage output = VK_NULL_HANDLE;
    VkImageView outputView = VK_NULL_HANDLE;
    DisplayChain* chain = nullptr; // already resized to extent
    bool capture = false;
};

class DisplayStage
{
public:
    DisplayStage(VkPhysicalDevice physical, VkDevice device, float mipBias); // r__tf_mipbias
    ~DisplayStage();
    DisplayStage(const DisplayStage&) = delete;
    DisplayStage& operator=(const DisplayStage&) = delete;

    // Outside rendering; the slot's previous recording must have finished.
    void record(VkCommandBuffer command, const DisplayStageInputs& inputs);
    // After the UI, on a captured frame: output is what gets presented.
    void capturePresented(VkCommandBuffer command, VkImage output);
    // After the submission completed: writes main.scene.encoded.raw,
    // main.display.{toned,combined,output,presented}.raw and main.exposure.raw.
    void write(const std::filesystem::path& directory) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
