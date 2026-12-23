// n7_offscreen [--out <directory>] [pass name...]
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "vkwsi_context.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace offscreen
{
std::vector<Pass>& passes()
{
    static std::vector<Pass> registry;
    return registry;
}

uint64_t hash(const void* data, size_t bytes, uint64_t seed)
{
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < bytes; ++i)
        seed = (seed ^ p[i]) * 1099511628211ULL;
    return seed;
}

void write(const Device& device, const std::string& name, const void* data, size_t bytes)
{
    if (device.out.empty())
        return;
    std::ofstream file(device.out / name, std::ios::binary);
    file.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
    if (!file.flush())
        throw std::runtime_error("cannot write " + name);
}

void Device::submit(const std::function<void(VkCommandBuffer)>& record) const
{
    using gamevk::require;
    VkCommandPool pool{};
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    poolInfo.queueFamilyIndex = family;
    require(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "create pass pool");
    try
    {
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        VkCommandBuffer command{};
        require(vkAllocateCommandBuffers(device, &allocate, &command), "allocate pass commands");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        require(vkBeginCommandBuffer(command, &begin), "begin pass commands");
        record(command);
        require(vkEndCommandBuffer(command), "end pass commands");
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        info.commandBufferCount = 1;
        info.pCommandBuffers = &command;
        require(vkQueueSubmit(queue, 1, &info, VK_NULL_HANDLE), "submit pass commands");
        require(vkQueueWaitIdle(queue), "wait pass commands");
    }
    catch (...)
    {
        vkDeviceWaitIdle(device);
        vkDestroyCommandPool(device, pool, nullptr);
        throw;
    }
    vkDestroyCommandPool(device, pool, nullptr);
}
}

int main(int argc, char** argv)
{
    std::filesystem::path out;
    std::vector<std::string> names;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--out") && i + 1 < argc)
            out = argv[++i];
        else
            names.emplace_back(argv[i]);
    }
    std::vector<offscreen::Pass> selected = offscreen::passes();
    std::sort(selected.begin(), selected.end(),
        [](const offscreen::Pass& a, const offscreen::Pass& b) { return std::strcmp(a.name, b.name) < 0; });
    if (!names.empty())
    {
        for (const std::string& name : names)
            if (std::none_of(selected.begin(), selected.end(), [&](const offscreen::Pass& p) { return name == p.name; }))
            {
                std::printf("unknown pass %s\n", name.c_str());
                return 2;
            }
        std::erase_if(selected, [&](const offscreen::Pass& p) {
            return std::find(names.begin(), names.end(), p.name) == names.end();
        });
    }

    vkwsi::Context context;
    vkwsi::Context::Options options;
    options.log = [](const std::string& line) { std::fprintf(stderr, "%s\n", line.c_str()); };
    if (!context.create(options))
    {
        std::printf("device unavailable: %s\n", context.error().c_str());
        return 2;
    }
    std::printf("N7 offscreen host: adapter %s\n", context.adapter.c_str());
    unsigned failed = 0;
    for (const offscreen::Pass& pass : selected)
    {
        offscreen::Outcome outcome;
        try
        {
            offscreen::Device device{context.physical, context.device, context.queue, context.family, {}, {}};
            vkGetPhysicalDeviceMemoryProperties(context.physical, &device.memory);
            if (!out.empty())
            {
                device.out = out / pass.name;
                std::filesystem::create_directories(device.out);
            }
            outcome = pass.run(device);
        }
        catch (const std::exception& e)
        {
            std::printf("%s: exception: %s\n", pass.name, e.what());
        }
        failed += !outcome.passed;
        std::printf("%s %s digest=%016llx\n", outcome.passed ? "PASS" : "FAIL", pass.name,
            static_cast<unsigned long long>(outcome.digest));
        std::fflush(stdout);
    }
    vkDeviceWaitIdle(context.device);
    context.destroy(); // validation also reports leaked objects here
    const unsigned errors = context.validationErrors.load();
    std::printf("validation errors=%u warnings=%u\n", errors, context.validationWarnings.load());
    const bool ok = !failed && !errors && !selected.empty();
    std::printf("RESULT %s passes=%zu failed=%u\n", ok ? "pass" : "fail", selected.size(), failed);
    return ok ? 0 : 1;
}
