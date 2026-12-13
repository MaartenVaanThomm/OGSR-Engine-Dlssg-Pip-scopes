#pragma once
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
  if (severity & (VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT))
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
template <class F>
void withDevice(const std::string &fault, bool opaqueDraw, F work, bool geometry = false, bool indexedMaterials = false) {
  const char *layers[] = {"VK_LAYER_KHRONOS_validation"};
  const char *extensions[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME,
                              VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME};
  ValidationFeatureEnableEXT enables[] = {
      ValidationFeatureEnableEXT::eSynchronizationValidation};
  ValidationFeaturesEXT vf(1, enables);
  ApplicationInfo app(geometry ? "nativevk_linked" : opaqueDraw ? "nativevk_opaque" : "nativevk_fixture", 1,
                      "research", 1, VK_API_VERSION_1_3);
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
#ifdef R5_VK_TWIN
  if (std::strcmp(props.deviceName.data(), "NVIDIA GeForce RTX 3090") || props.driverVersion != 2588573696u)
    throw std::runtime_error("twin requires the measured GPU and driver");
#endif
  float priority = 1;
  DeviceQueueCreateInfo qi({}, family, 1, &priority);
  PhysicalDeviceVulkan13Features features;
  features.dynamicRendering = true;
  PhysicalDeviceFeatures enabled;
  if (indexedMaterials) {
    if (!gpu.getFeatures().shaderUniformBufferArrayDynamicIndexing)
      throw std::runtime_error("dynamic material indexing unavailable");
    enabled.shaderUniformBufferArrayDynamicIndexing = true;
  }
  if (opaqueDraw) {
    enabled.geometryShader = geometry;
    features.shaderDemoteToHelperInvocation = geometry;
    enabled.textureCompressionBC = true;
    enabled.samplerAnisotropy = true;
    enabled.independentBlend = true;
    features.maintenance4 = true;
  }
  DeviceCreateInfo dc({}, qi);
  dc.pNext = &features;
  dc.pEnabledFeatures = &enabled;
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
  if constexpr (std::is_invocable_v<F, Device, Queue, uint32_t, decltype(allocate), decltype(buffer), PhysicalDevice>)
    work(d, queue, family, allocate, buffer, gpu);
  else
    work(d, queue, family, allocate, buffer);
}
} // namespace
