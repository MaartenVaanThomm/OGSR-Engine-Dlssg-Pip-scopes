#include "dump.h"
#include "replay.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <vulkan/vulkan.hpp>
using namespace vk;
namespace {
std::atomic<unsigned> errors{0};
VKAPI_ATTR VkBool32 VKAPI_CALL
report(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
       VkDebugUtilsMessageTypeFlagsEXT,
       const VkDebugUtilsMessengerCallbackDataEXT *data, void *) {
  if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    ++errors;
  std::fprintf(stderr, "validation: %s\n", data->pMessage);
  return VK_FALSE;
}
UniqueShaderModule shader(Device d, const std::string &path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  auto n = in.tellg();
  if (n <= 0 || n % 4)
    throw std::runtime_error("invalid shader: " + path);
  std::vector<uint32_t> words(static_cast<size_t>(n) / 4);
  in.seekg(0);
  if (!in.read(reinterpret_cast<char *>(words.data()), n))
    throw std::runtime_error("shader read failed");
  return d.createShaderModuleUnique(ShaderModuleCreateInfo({}, words));
}
struct Buffer {
  UniqueDeviceMemory memory;
  UniqueBuffer buffer;
};
struct Target {
  UniqueDeviceMemory memory;
  UniqueImage image;
  UniqueImageView view;
  ImageLayout layout = ImageLayout::eUndefined;
};
struct Constants {
  float world[16], view[16], color[4];
  uint32_t id;
  uint32_t padding[3];
};
void run(const renderer_replay::Scene &scene, unsigned repeat,
         const std::string &dump, const std::string &fault, bool shifted) {
  const char *layers[] = {"VK_LAYER_KHRONOS_validation"};
  const char *extensions[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME,
                              VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME};
  ValidationFeatureEnableEXT enables[] = {
      ValidationFeatureEnableEXT::eSynchronizationValidation};
  ValidationFeaturesEXT vf(1, enables);
  ApplicationInfo app("nativevk_fixture", 1, "research", 1, VK_API_VERSION_1_3);
  InstanceCreateInfo ici({}, &app, 1, layers, 2, extensions);
  ici.pNext = &vf;
  auto instance = createInstanceUnique(ici);
  auto createDebug = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
      instance->getProcAddr("vkCreateDebugUtilsMessengerEXT"));
  auto destroyDebug = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
      instance->getProcAddr("vkDestroyDebugUtilsMessengerEXT"));
  if (!createDebug || !destroyDebug)
    throw std::runtime_error("debug utils unavailable");
  VkDebugUtilsMessengerCreateInfoEXT di{
      VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
  di.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  di.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                   VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                   VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  di.pfnUserCallback = report;
  VkDebugUtilsMessengerEXT messenger{};
  if (createDebug(static_cast<VkInstance>(*instance), &di, nullptr,
                  &messenger) != VK_SUCCESS)
    throw std::runtime_error("debug messenger");
  struct DebugGuard {
    VkInstance i;
    VkDebugUtilsMessengerEXT m;
    PFN_vkDestroyDebugUtilsMessengerEXT f;
    ~DebugGuard() { f(i, m, nullptr); }
  } guard{static_cast<VkInstance>(*instance), messenger, destroyDebug};
  if (fault == "validation-error") {
    auto submit = reinterpret_cast<PFN_vkSubmitDebugUtilsMessageEXT>(
        instance->getProcAddr("vkSubmitDebugUtilsMessageEXT"));
    if (!submit)
      throw std::runtime_error("debug submission unavailable");
    VkDebugUtilsMessengerCallbackDataEXT message{
        VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT};
    message.pMessage = "injected fixture error";
    submit(*instance, VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
           VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &message);
  }
  auto devices = instance->enumeratePhysicalDevices();
  if (devices.empty())
    throw std::runtime_error("no Vulkan device");
  PhysicalDevice gpu;
  uint32_t family = 0;
  for (auto candidate : devices) {
    auto props = candidate.getProperties();
    auto fs = candidate.getQueueFamilyProperties();
    auto caps = candidate.getFeatures2<PhysicalDeviceFeatures2,
                                       PhysicalDeviceVulkan13Features>();
    for (uint32_t i = 0; i < fs.size(); ++i)
      if (props.apiVersion >= VK_API_VERSION_1_3 &&
          caps.get<PhysicalDeviceVulkan13Features>().dynamicRendering &&
          (fs[i].queueFlags & QueueFlagBits::eGraphics)) {
        gpu = candidate;
        family = i;
        break;
      }
    if (gpu)
      break;
  }
  if (!gpu)
    throw std::runtime_error(
        "no Vulkan 1.3 graphics device with dynamic rendering");
  auto props = gpu.getProperties();
  std::printf("adapter: %s driver: %u; validation + synchronization validation "
              "enabled\n",
              props.deviceName.data(), props.driverVersion);
  float priority = 1;
  DeviceQueueCreateInfo qi({}, family, 1, &priority);
  PhysicalDeviceVulkan13Features features;
  features.dynamicRendering = true;
  DeviceCreateInfo dc({}, qi);
  dc.pNext = &features;
  auto device = gpu.createDeviceUnique(dc);
  auto d = *device;
  auto queue = d.getQueue(family, 0);
  auto allocate = [&](MemoryRequirements req, MemoryPropertyFlags flags) {
    auto mp = gpu.getMemoryProperties();
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
      if ((req.memoryTypeBits & (1u << i)) &&
          (mp.memoryTypes[i].propertyFlags & flags) == flags)
        return d.allocateMemoryUnique({req.size, i});
    throw std::runtime_error("memory type unavailable");
  };
  auto buffer = [&](DeviceSize size, BufferUsageFlags usage) {
    Buffer b;
    b.buffer = d.createBufferUnique({{}, size, usage});
    b.memory = allocate(d.getBufferMemoryRequirements(*b.buffer),
                        MemoryPropertyFlagBits::eHostVisible |
                            MemoryPropertyFlagBits::eHostCoherent);
    d.bindBufferMemory(*b.buffer, *b.memory, 0);
    return b;
  };
  auto target = [&](Format format, ImageAspectFlags aspect,
                    ImageUsageFlags usage) {
    Target t;
    t.image = d.createImageUnique({{},
                                   ImageType::e2D,
                                   format,
                                   {scene.width, scene.height, 1},
                                   1,
                                   1,
                                   SampleCountFlagBits::e1,
                                   ImageTiling::eOptimal,
                                   usage | ImageUsageFlagBits::eTransferSrc});
    t.memory = allocate(d.getImageMemoryRequirements(*t.image),
                        MemoryPropertyFlagBits::eDeviceLocal);
    d.bindImageMemory(*t.image, *t.memory, 0);
    t.view = d.createImageViewUnique(
        {{}, *t.image, ImageViewType::e2D, format, {}, {aspect, 0, 1, 0, 1}});
    return t;
  };
  auto color = target(Format::eR8G8B8A8Unorm, ImageAspectFlagBits::eColor,
                      ImageUsageFlagBits::eColorAttachment);
  auto pip = target(Format::eR8G8B8A8Unorm, ImageAspectFlagBits::eColor,
                    ImageUsageFlagBits::eColorAttachment);
  auto id = target(Format::eR32Uint, ImageAspectFlagBits::eColor,
                   ImageUsageFlagBits::eColorAttachment);
  auto depth = target(Format::eD32Sfloat, ImageAspectFlagBits::eDepth,
                      ImageUsageFlagBits::eDepthStencilAttachment);
  auto vb = buffer(scene.vertices.size() * sizeof(scene.vertices[0]),
                   BufferUsageFlagBits::eVertexBuffer);
  auto ib = buffer(scene.indices.size() * sizeof(scene.indices[0]),
                   BufferUsageFlagBits::eIndexBuffer);
  const DeviceSize imageBytes = DeviceSize(scene.width) * scene.height * 4;
  auto upload = [&](Buffer &b, const void *src, size_t n) {
    void *p = d.mapMemory(*b.memory, 0, n);
    std::memcpy(p, src, n);
    d.unmapMemory(*b.memory);
  };
  upload(vb, scene.vertices.data(),
         scene.vertices.size() * sizeof(scene.vertices[0]));
  upload(ib, scene.indices.data(),
         scene.indices.size() * sizeof(scene.indices[0]));
  DescriptorSetLayoutBinding binding(0, DescriptorType::eUniformBuffer, 1,
                                     ShaderStageFlagBits::eVertex |
                                         ShaderStageFlagBits::eFragment);
  auto setLayout = d.createDescriptorSetLayoutUnique({{}, binding});
  auto layout = d.createPipelineLayoutUnique({{}, *setLayout});

  // Six pass submissions per two-frame batch plus a spare for the skipped draw
  // control.
  constexpr unsigned count = 6;
  DescriptorPoolSize ps(DescriptorType::eUniformBuffer, count + 1);
  auto pool = d.createDescriptorPoolUnique({{}, count + 1, ps});
  std::array<Buffer, count + 1> uniforms;
  std::array<DescriptorSet, count + 1> sets;
  std::array<unsigned, count + 1> descriptorOwner{}, uploadOwner{},
      boundStorage{};
  for (unsigned i = 0; i <= count; ++i) {
    uniforms[i] =
        buffer(sizeof(Constants), BufferUsageFlagBits::eUniformBuffer);
    sets[i] = d.allocateDescriptorSets({*pool, *setLayout}).front();
  }
  auto prepare = [&](unsigned descriptor, unsigned storage,
                     const Constants &data, unsigned ticket) {
    if (descriptorOwner.at(descriptor))
      throw std::runtime_error("descriptor reuse before retirement");
    if (uploadOwner.at(storage))
      throw std::runtime_error("upload reuse before retirement");
    auto &uniform = uniforms[storage];
    upload(uniform, &data, sizeof(data));
    DescriptorBufferInfo bi(*uniform.buffer, 0, sizeof(Constants));
    d.updateDescriptorSets(WriteDescriptorSet(sets[descriptor], 0, 0, 1,
                                              DescriptorType::eUniformBuffer,
                                              nullptr, &bi),
                           {});
    boundStorage[descriptor] = storage;
    descriptorOwner[descriptor] = uploadOwner[storage] = ticket;
  };
  auto vs = shader(d, std::string(NATIVEVK_SHADER_DIR) + "/fixture.vert.spv");
  auto fs = shader(d, std::string(NATIVEVK_SHADER_DIR) + "/fixture.frag.spv");
  std::array<PipelineShaderStageCreateInfo, 2> stages{
      {{{}, ShaderStageFlagBits::eVertex, *vs, "main"},
       {{}, ShaderStageFlagBits::eFragment, *fs, "main"}}};
  VertexInputBindingDescription vbd(0, sizeof(scene.vertices[0]));
  VertexInputAttributeDescription va(0, 0, Format::eR32G32B32Sfloat, 0);
  PipelineVertexInputStateCreateInfo vi({}, vbd, va);
  PipelineInputAssemblyStateCreateInfo ia({}, PrimitiveTopology::eTriangleList);
  Viewport viewport(0, float(scene.height), float(scene.width),
                    -float(scene.height), 0, 1);
  if (fault == "viewport") {
    viewport.y = 0;
    viewport.height = float(scene.height);
  }
  Rect2D scissor({0, 0}, {scene.width, scene.height});
  PipelineViewportStateCreateInfo vp({}, viewport, scissor);
  PipelineRasterizationStateCreateInfo rs(
      {}, false, false, PolygonMode::eFill, CullModeFlagBits::eNone,
      FrontFace::eCounterClockwise, false, 0, 0, 0, 1);
  PipelineMultisampleStateCreateInfo ms({}, SampleCountFlagBits::e1);
  PipelineDepthStencilStateCreateInfo ds({}, true, true, CompareOp::eLess);
  std::array<PipelineColorBlendAttachmentState, 2> blend{};
  for (auto &b : blend)
    b.colorWriteMask = ColorComponentFlagBits::eR | ColorComponentFlagBits::eG |
                       ColorComponentFlagBits::eB | ColorComponentFlagBits::eA;
  PipelineColorBlendStateCreateInfo cb({}, false, LogicOp::eCopy, blend);
  std::array<Format, 2> formats{Format::eR8G8B8A8Unorm, Format::eR32Uint};
  PipelineRenderingCreateInfo rendering({}, formats, Format::eD32Sfloat);
  GraphicsPipelineCreateInfo pc({}, stages, &vi, &ia, nullptr, &vp, &rs, &ms,
                                &ds, &cb, nullptr, *layout);
  pc.pNext = &rendering;
  auto mainPipeline = d.createGraphicsPipelineUnique({}, pc).value;
  PipelineColorBlendStateCreateInfo shadowBlend;
  PipelineRenderingCreateInfo shadowRendering({}, {}, Format::eD32Sfloat);
  pc.stageCount = 1;
  pc.pColorBlendState = &shadowBlend;
  pc.pNext = &shadowRendering;
  auto shadowPipeline = d.createGraphicsPipelineUnique({}, pc).value;
  auto commandPool = d.createCommandPoolUnique(
      {CommandPoolCreateFlagBits::eResetCommandBuffer, family});

  auto commands = d.allocateCommandBuffers(
      {*commandPool, CommandBufferLevel::ePrimary, count});
  std::array<Buffer, count> readbacks;
  std::array<UniqueFence, count> fences;
  for (unsigned i = 0; i < count; ++i) {
    readbacks[i] = buffer(imageBytes * 4, BufferUsageFlagBits::eTransferDst);
    fences[i] = d.createFenceUnique({});
  }
  // Faults may unwind while prior passes are still queued.
  struct Drain {
    Device device;
    ~Drain() { vkDeviceWaitIdle(device); }
  } drain{d};
  CommandBuffer cmd;
  auto transition = [&](Target &t, ImageLayout next, ImageAspectFlags aspect) {
    ImageMemoryBarrier b;
    b.oldLayout = t.layout;
    b.newLayout = next;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = *t.image;
    b.subresourceRange = {aspect, 0, 1, 0, 1};
    b.srcAccessMask =
        AccessFlagBits::eMemoryRead | AccessFlagBits::eMemoryWrite;
    b.dstAccessMask =
        AccessFlagBits::eMemoryRead | AccessFlagBits::eMemoryWrite;
    cmd.pipelineBarrier(PipelineStageFlagBits::eAllCommands,
                        PipelineStageFlagBits::eAllCommands, {}, nullptr,
                        nullptr, b);
    t.layout = next;
  };

  if (scene.frames.size() != 2)
    throw std::runtime_error("expected two frames");
  for (unsigned iteration = 0; iteration < repeat; ++iteration) {
    std::array<renderer_validation::FrameResult, 2> results;
    using Kind = renderer_validation::Pass;
    struct History {
      std::optional<unsigned> frame;
      const renderer_replay::Pass *source = nullptr;
    };
    std::array<History, 3> history{};
    std::array<unsigned, 3> schedule{0, 1, 2};
    if (fault == "order")
      std::swap(schedule[0], schedule[1]);
    unsigned submitted = 0;
    unsigned frameIndex = 0;
    for (const auto &frame : scene.frames) {
      if (frame.passes.size() != 3)
        throw std::runtime_error("expected three passes");
      auto &result = results.at(frameIndex++);
      result.frame = frame.number;
      for (auto pi : schedule) {
        const auto &pass = frame.passes[pi];
        bool shadow = pass.kind == renderer_validation::Pass::shadow;
        unsigned slot = submitted++;
        unsigned storage = (slot + iteration) % count;
        cmd = commands[slot];
        auto &readback = readbacks[slot];
        auto &fence = fences[slot];
        if (pass.depth_target != "depth" ||
            (shadow &&
             (pass.color_target != "none" || pass.id_target != "none")) ||
            (!shadow && (pass.id_target != "main_id" ||
                         (pass.color_target != "main_color" &&
                          pass.color_target != "pip_color"))))
          throw std::runtime_error("unsupported pass targets");

        Target &ct =
            pass.color_target == "pip_color" && fault != "alias" ? pip : color;
        auto &prior = history.at(static_cast<size_t>(pass.kind));
        if (frame.number &&
            ((pass.kind == Kind::main && fault == "main-history") ||
             (pass.kind == Kind::pip && fault == "pip-history")))
          prior = {};
        if (prior.frame != pass.history)
          throw std::runtime_error(
              pass.kind == Kind::main  ? "main history mismatch"
              : pass.kind == Kind::pip ? "pip history mismatch"
                                       : "shadow history mismatch");
        if (prior.source && (prior.source->kind != pass.kind ||
                             pass.previous_view != prior.source->view))
          throw std::runtime_error("runtime view history mismatch");
        renderer_validation::PassResult observed{};
        observed.pass = pass.kind;
        cmd.reset();
        cmd.begin({CommandBufferUsageFlagBits::eOneTimeSubmit});
        transition(depth, ImageLayout::eDepthAttachmentOptimal,
                   ImageAspectFlagBits::eDepth);
        if (!shadow) {
          transition(ct, ImageLayout::eColorAttachmentOptimal,
                     ImageAspectFlagBits::eColor);
          transition(id, ImageLayout::eColorAttachmentOptimal,
                     ImageAspectFlagBits::eColor);
        }
        ClearValue cc;
        for (int c = 0; c < 4; ++c)
          cc.color.float32[c] = pass.clear_color[c] / 255.f;
        ClearValue ci;
        ci.color.uint32[0] = pass.clear_id;
        ClearValue cd;
        cd.depthStencil = ClearDepthStencilValue(pass.clear_depth, 0);
        std::array<RenderingAttachmentInfo, 2> ca{
            {{*ct.view,
              ImageLayout::eColorAttachmentOptimal,
              ResolveModeFlagBits::eNone,
              {},
              ImageLayout::eUndefined,
              AttachmentLoadOp::eClear,
              AttachmentStoreOp::eStore,
              cc},
             {*id.view,
              ImageLayout::eColorAttachmentOptimal,
              ResolveModeFlagBits::eNone,
              {},
              ImageLayout::eUndefined,
              AttachmentLoadOp::eClear,
              AttachmentStoreOp::eStore,
              ci}}};
        RenderingAttachmentInfo da(
            *depth.view, ImageLayout::eDepthAttachmentOptimal,
            ResolveModeFlagBits::eNone, {}, ImageLayout::eUndefined,
            AttachmentLoadOp::eClear, AttachmentStoreOp::eStore, cd);
        RenderingInfo ri({}, scissor, 1, 0, shadow ? 0u : 2u,
                         shadow ? nullptr : ca.data(), &da);
        cmd.beginRendering(ri);
        cmd.bindPipeline(PipelineBindPoint::eGraphics,
                         shadow ? *shadowPipeline : *mainPipeline);

        DeviceSize offset = 0;
        cmd.bindVertexBuffers(0, *vb.buffer, offset);
        cmd.bindIndexBuffer(*ib.buffer, 0, IndexType::eUint32);
        unsigned issued = 0;
        for (const auto &draw : pass.draws) {
          if (prior.source) {
            const auto &draws = prior.source->draws;
            auto old =
                std::find_if(draws.begin(), draws.end(), [&](const auto &d) {
                  return d.identity == draw.identity;
                });
            if (old == draws.end() || old->current != draw.previous)
              throw std::runtime_error("runtime world history mismatch");
          }
          observed.draws.push_back(draw.identity);
          if (draw.skipped && !(fault == "skip" && slot == 1)) {
            if (draw.fallback_reason != "unsupported_material")
              throw std::runtime_error("unexpected fallback reason");
            observed.skipped.push_back(draw.identity);
            continue;
          }
          if (!draw.skipped && ++issued != 1)
            throw std::runtime_error("multiple active draws unsupported");
          auto mesh = fault == "missing" ? std::string{} : draw.mesh;
          auto shaderName = fault == "permutation" ? "wrong" : draw.shader;
          if (mesh != scene.mesh)
            throw std::runtime_error("missing mesh resource");
          if (shaderName != "flat")
            throw std::runtime_error("unknown shader permutation");
          Constants constants{};
          std::memcpy(constants.world, draw.current.data(), 64);
          std::memcpy(constants.view, pass.view.data(), 64);
          if (shifted)
            constants.world[13] += .25f;
          for (int c = 0; c < 4; ++c)
            constants.color[c] = draw.color[c] / 255.f;
          constants.id = draw.object_id;
          if (slot == 1) {
            if (fault == "color")
              constants.color[0] = 0;
            if (fault == "id")
              ++constants.id;
            if (fault == "depth")
              constants.world[14] += .125f;
          }
          unsigned descriptor = draw.skipped ? count : slot;
          unsigned backing = draw.skipped ? count : storage;
          if (iteration == 1 && slot == 4) {
            if (fault == "descriptor")
              descriptor = 0;
            if (fault == "upload")
              backing = iteration % count;
          }
          prepare(descriptor, backing, constants, slot + 1);
          if (fault == "binding" && slot == 2)
            descriptor = 1;
          // On this single queue the last reader fence also covers earlier
          // readers.
          if (!descriptorOwner.at(descriptor))
            throw std::runtime_error("unprepared descriptor");
          descriptorOwner[descriptor] =
              uploadOwner.at(boundStorage[descriptor]) = slot + 1;
          cmd.bindDescriptorSets(PipelineBindPoint::eGraphics, *layout, 0,
                                 sets[descriptor], {});
          cmd.drawIndexed(draw.index_count, 1, draw.first_index,
                          draw.base_vertex, 0);
        }
        if (!issued)
          throw std::runtime_error("missing active draw");
        cmd.endRendering();
        auto copy = [&](Target &t, ImageAspectFlags aspect, DeviceSize off) {
          transition(t, ImageLayout::eTransferSrcOptimal, aspect);
          BufferImageCopy region(off, 0, 0, {aspect, 0, 0, 1}, {0, 0, 0},
                                 {scene.width, scene.height, 1});
          cmd.copyImageToBuffer(*t.image, ImageLayout::eTransferSrcOptimal,
                                *readback.buffer, region);
        };
        if (!shadow) {
          copy(ct, ImageAspectFlagBits::eColor, 0);
          copy(id, ImageAspectFlagBits::eColor, imageBytes);
        }
        copy(depth, ImageAspectFlagBits::eDepth, imageBytes * 2);
        if (pass.kind == renderer_validation::Pass::pip)
          copy(color, ImageAspectFlagBits::eColor, imageBytes * 3);
        MemoryBarrier host(AccessFlagBits::eTransferWrite,
                           AccessFlagBits::eHostRead);
        cmd.pipelineBarrier(PipelineStageFlagBits::eTransfer,
                            PipelineStageFlagBits::eHost, {}, host, nullptr,
                            nullptr);
        cmd.end();
        d.resetFences(*fence);
        queue.submit(SubmitInfo({}, {}, cmd), *fence);
        result.passes.push_back(std::move(observed));
        if (pass.kind == Kind::main)
          result.main_history = prior.frame;
        if (pass.kind == Kind::pip)
          result.pip_history = prior.frame;
        prior = {frame.number, &pass};
      }
    }
    unsigned retired = 0;
    for (auto &result : results) {
      const renderer_validation::Image *savedMain = nullptr;
      for (size_t pi = 0; pi < result.passes.size(); ++pi) {
        auto &pass = result.passes[pi];
        bool shadow = pass.pass == renderer_validation::Pass::shadow;
        unsigned slot = retired++;
        if (pass.pass == Kind::main)
          savedMain = &pass.image;
        if (pass.pass == Kind::pip && !savedMain)
          throw std::runtime_error("PiP issued before main");
        auto &fence = fences[slot];
        auto &readback = readbacks[slot];
        if (d.waitForFences(*fence, true, UINT64_MAX) != Result::eSuccess)
          throw std::runtime_error("fence wait failed");
        for (auto *owners : {&descriptorOwner, &uploadOwner})
          for (auto &owner : *owners)
            if (owner == slot + 1)
              owner = 0;
        if (fault == "binding" && slot == 1) {
          if (descriptorOwner[1] != 3 || uploadOwner[boundStorage[1]] != 3)
            throw std::runtime_error("last reader lost after first fence");
          std::puts("retained main binding through PiP ticket 3");
        }
        auto bytes = static_cast<const unsigned char *>(
            d.mapMemory(*readback.memory, 0, imageBytes * 4));
        auto &pixels = result.passes[pi].image.pixels;
        pixels.resize(size_t(scene.width) * scene.height);
        for (size_t i = 0; i < pixels.size(); ++i) {
          if (!shadow) {
            std::memcpy(pixels[i].color.data(), bytes + i * 4, 4);
            std::memcpy(&pixels[i].id, bytes + imageBytes + i * 4, 4);
          }
          std::memcpy(&pixels[i].depth, bytes + imageBytes * 2 + i * 4, 4);
        }
        if (pass.pass == renderer_validation::Pass::pip)
          for (size_t i = 0; i < pixels.size(); ++i)
            if (std::memcmp(bytes + imageBytes * 3 + i * 4,
                            savedMain->pixels[i].color.data(), 4)) {
              d.unmapMemory(*readback.memory);
              throw std::runtime_error("main color lost after PiP");
            }
        d.unmapMemory(*readback.memory);
      }

      // Translate the asymmetric probe back by eight rows, preserving every
      // pixel.
      if (shifted)
        for (auto &pass : result.passes) {
          auto &pixels = pass.image.pixels;
          std::rotate(pixels.begin(), pixels.end() - 8 * scene.width,
                      pixels.end());
        }
      auto mismatches = renderer_validation::compare(result);
      for (const auto &e : mismatches)
        std::fprintf(stderr, "frame %u: %s\n", result.frame, e.c_str());
      if (!mismatches.empty())
        throw std::runtime_error("comparison failed");
      if (!dump.empty() && iteration + 1 == repeat)
        renderer_validation::dump_frame(result, dump);
    }
  }
  d.waitIdle();
}
void verify(unsigned repeat, size_t frames) {
  std::printf("PASS: %u repetitions, %zu frames\n", repeat, frames);
}
} // namespace
int main(int argc, char **argv) {
  try {
    std::string path, dump, fault;
    bool shifted = false;
    unsigned repeat = 1;
    for (int i = 1; i < argc; ++i) {
      if (!std::strcmp(argv[i], "--fixture") && i + 1 < argc)
        path = argv[++i];
      else if (!std::strcmp(argv[i], "--dump") && i + 1 < argc)
        dump = argv[++i];
      else if (!std::strcmp(argv[i], "--fault") && i + 1 < argc)
        fault = argv[++i];
      else if (!std::strcmp(argv[i], "--shift"))
        shifted = true;
      else if (!std::strcmp(argv[i], "--repeat") && i + 1 < argc) {
        char *end = nullptr;
        const char *s = argv[++i];
        auto n = std::strtoul(s, &end, 10);
        if (!*s || *s == '-' || *end || !n || n > 10000)
          throw std::runtime_error("repeat must be 1..10000");
        repeat = static_cast<unsigned>(n);
      } else
        throw std::runtime_error(
            "usage: nativevk_fixture --fixture path [--repeat N] [--dump dir | "
            "--shift | --fault name]");
    }
    if (path.empty())
      throw std::runtime_error("fixture path required");
    std::ifstream in(path);
    if (!in)
      throw std::runtime_error("cannot open fixture");
    const auto scene = renderer_replay::decode(renderer_fixture::read(in));
    if (!dump.empty() && (shifted || !fault.empty()))
      throw std::runtime_error("dump requires unmodified replay");
    run(scene, repeat, dump, fault, shifted || fault == "viewport");
    if (errors)
      throw std::runtime_error("Vulkan validation errors");
    if (!fault.empty())
      throw std::runtime_error("fault undetected: " + fault);
    verify(repeat, scene.frames.size());
    return 0;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "FAIL: %s\n", e.what());
    return 1;
  }
}
