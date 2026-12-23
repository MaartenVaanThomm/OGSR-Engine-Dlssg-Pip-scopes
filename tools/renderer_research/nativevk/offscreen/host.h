#pragma once
// Offscreen test host: owns one Vulkan 1.3 device with validation and runs
// registered passes. A pass lives in its own files: put a .cpp with a
// HOST_PASS into passes/ and, if it needs generated files or extra settings, a
// .cmake fragment next to it (target name: n7_offscreen). Both are picked up
// by glob; no existing file changes. See README.md.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "gpu_pass.h"

namespace offscreen
{
struct Device
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    uint32_t family; // graphics queue family
    VkPhysicalDeviceMemoryProperties memory;
    std::filesystem::path out; // this pass's existing output directory, may be empty

    // Records into a fresh primary command buffer, submits it and waits.
    // Throws on any Vulkan failure.
    void submit(const std::function<void(VkCommandBuffer)>& record) const;
};

// The target's texels, rows top down and tightly packed. Depth formats give the
// depth aspect: 4 bytes a texel, D24 in the low 24 bits. layout is the target's
// current layout and is restored.
std::vector<uint8_t> readback(const Device& device, const gamevk::Target& target, VkImageLayout layout);

// FNV-1a 64, chained through seed.
uint64_t hash(const void* data, size_t bytes, uint64_t seed = 14695981039346656037ULL);
// Writes out/name when out is set. Throws when the file cannot be written.
void write(const Device& device, const std::string& name, const void* data, size_t bytes);

struct Outcome
{
    bool passed = false;
    uint64_t digest = 0; // over the pass's outputs; equal between two runs
};
// Report lines go to stdout and must be the same on every run.
using Run = Outcome (*)(const Device&);

struct Pass
{
    const char* name;
    Run run;
};
std::vector<Pass>& passes();
struct Register
{
    Register(const char* name, Run run) { passes().push_back({name, run}); }
};
}

#define HOST_PASS(name, run) static const offscreen::Register hostPass_##name(#name, run)
