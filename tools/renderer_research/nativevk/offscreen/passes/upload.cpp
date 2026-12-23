// Pass "upload": uploadLevel's device half. Both sets go to device-local
// buffers and are read back byte for byte.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "level_gpu.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
offscreen::Outcome run(const offscreen::Device& device)
{
    // Odd sizes exercise the 4-byte range alignment.
    std::vector<uint8_t> bytes[2][3];
    vk_game::VertexSource vertices[2][2];
    vk_game::IndexSource indices[2];
    vk_frame::LevelBuffers level{};
    level.bytes = sizeof(level);
    level.worldGeneration = 1;
    for (uint32_t s = 0; s < 2; ++s)
    {
        const size_t sizes[3]{5 * 32, 7 * 2, 9 * 2};
        for (uint32_t r = 0; r < 3; ++r)
        {
            bytes[s][r].resize(sizes[r]);
            for (size_t i = 0; i < sizes[r]; ++i)
                bytes[s][r][i] = static_cast<uint8_t>(1 + i * 7 + r * 31 + s * 101);
        }
        vertices[s][0] = {bytes[s][0].data(), 5, 32};
        vertices[s][1] = {bytes[s][1].data(), 7, 2};
        indices[s] = {reinterpret_cast<const uint16_t*>(bytes[s][2].data()), 9};
        level.sets[s] = {vertices[s], &indices[s], 2, 1};
    }

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    for (const bool alternate : {true, false})
    {
        if (!alternate)
            level.sets[1] = {};
        const gamevk::LevelGpu gpu(device.physical, device.device, device.queue, device.family, level);
        for (uint32_t s = 0; s < 2; ++s)
        {
            const vk_level::SetPlan& set = gpu.layout(s);
            if (s == 1 && !alternate)
            {
                outcome.passed &= gpu.buffer(s) == VK_NULL_HANDLE && !set.bytes;
                continue;
            }
            gamevk::MappedBuffer readback(device.device);
            readback.ensure(device.memory, set.bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            device.submit([&](VkCommandBuffer command) {
                const VkBufferCopy copy{0, 0, set.bytes};
                vkCmdCopyBuffer(command, gpu.buffer(s), readback.buffer, 1, &copy);
                VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
                barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
                VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                dependency.memoryBarrierCount = 1;
                dependency.pMemoryBarriers = &barrier;
                vkCmdPipelineBarrier2(command, &dependency);
            });
            readback.invalidate();
            const vk_level::Range ranges[3]{set.vertices[0], set.vertices[1], set.indices[0]};
            // Planted fault: one changed byte in the middle range of each set
            // must be seen by the same comparison.
            {
                const uint8_t* uploaded = readback.mapped + ranges[1].offset;
                std::vector<uint8_t> faulty = bytes[s][1];
                faulty[faulty.size() / 2] ^= 1;
                const bool detected = std::memcmp(uploaded, faulty.data(), faulty.size()) != 0;
                if (alternate)
                    std::printf("upload: set %u planted byte %s\n", s, detected ? "detected" : "MISSED");
                outcome.passed &= detected;
            }
            for (uint32_t r = 0; r < 3; ++r)
            {
                const bool equal =
                    std::memcmp(readback.mapped + ranges[r].offset, bytes[s][r].data(), bytes[s][r].size()) == 0;
                if (!equal)
                    std::printf("upload: set %u range %u differs\n", s, r);
                outcome.passed &= equal;
                outcome.digest = offscreen::hash(readback.mapped + ranges[r].offset, bytes[s][r].size(), outcome.digest);
            }
        }
    }
    return outcome;
}
}

HOST_PASS(upload, run);
