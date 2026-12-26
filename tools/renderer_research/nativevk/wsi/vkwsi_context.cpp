// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
// N4.1 optional native texture features by Amazon Ergo 1.0 (Bedrock US).
// N6.3 opt-in Bresenham line rasterization by Gemini 4 Hydrogen (Medium), December 2026.
// N7.1 opt-in core tessellationShader for the deferred PN path by GLM 5.3 Flash (Z.ai), 14 December 2026.
// N7.1 Patch 3 opt-in maintenance4 confirmation for the deferred PN path by GLM 5.3 Flash (Z.ai), 14 December 2026.
#include "vkwsi_context.h"

#include "message_class.h"

#include <vulkan/vk_enum_string_helper.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace vkwsi {
namespace {
constexpr const char *kLayer = "VK_LAYER_KHRONOS_validation";

VKAPI_ATTR VkBool32 VKAPI_CALL messageCallback(VkDebugUtilsMessageSeverityFlagBitsEXT sev,
                                               VkDebugUtilsMessageTypeFlagsEXT type,
                                               const VkDebugUtilsMessengerCallbackDataEXT *data, void *user) {
  static_cast<Context *>(user)->onMessage(sev, type, data->pMessageIdName, data->pMessage ? data->pMessage : "");
  return VK_FALSE;
}

bool hasName(const std::vector<VkExtensionProperties> &v, const char *name) {
  return std::any_of(v.begin(), v.end(), [&](const VkExtensionProperties &p) { return !std::strcmp(p.extensionName, name); });
}
std::string versionString(uint32_t v) {
  return std::to_string(VK_VERSION_MAJOR(v)) + "." + std::to_string(VK_VERSION_MINOR(v)) + "." + std::to_string(VK_VERSION_PATCH(v));
}
}  // namespace

void Context::onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type, const char *id, const char *msg) {
  const MessageClass c = classify(sev, type, id, msg, opts_.countPerformanceWarnings);
  if (c == MessageClass::Error) ++validationErrors;
  else if (c == MessageClass::Warning) ++validationWarnings;
  else if (c == MessageClass::Expected) ++expectedWarnings;
  else if (c == MessageClass::Loader) ++loaderWarnings;
  else if (c == MessageClass::Other) ++otherWarnings;
  if (opts_.log) opts_.log(std::string(c == MessageClass::Error ? "validation ERROR: " : "validation warning: ") + msg);
}

bool Context::fail(const std::string &e, bool unavailable) {
  error_ = e;
  unavailable_ = unavailable;
  destroy();
  return false;
}

void Context::injectValidationMessage() {
  onMessage(VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT,
            nullptr, "injected synthetic validation error (negative control)");
}

bool Context::create(const Options &o) {
  opts_ = o;
  error_.clear();
  unavailable_ = false;
  bresenhamLines = false;
  tessellationShader = false;
  maintenance4 = false;
  auto log = [&](const std::string &s) { if (opts_.log) opts_.log(s); };

  uint32_t apiVersion = VK_API_VERSION_1_0;
  if (vkEnumerateInstanceVersion(&apiVersion) != VK_SUCCESS || apiVersion < VK_API_VERSION_1_3)
    return fail("Vulkan loader older than 1.3 (" + versionString(apiVersion) + ")", true);

  std::vector<const char *> layers;
  std::vector<const char *> exts = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
  uint32_t n = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> global(n);
  vkEnumerateInstanceExtensionProperties(nullptr, &n, global.data());
  for (const char *e : exts)
    if (!hasName(global, e)) return fail(std::string("instance extension missing: ") + e, true);

  if (opts_.validation) {
    n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> lp(n);
    vkEnumerateInstanceLayerProperties(&n, lp.data());
    const auto it = std::find_if(lp.begin(), lp.end(), [](const VkLayerProperties &p) { return !std::strcmp(p.layerName, kLayer); });
    if (it == lp.end()) return fail(std::string(kLayer) + " not installed (use --no-validation to run unvalidated)", true);
    n = 0;
    vkEnumerateInstanceExtensionProperties(kLayer, &n, nullptr);
    std::vector<VkExtensionProperties> layerExt(n);
    vkEnumerateInstanceExtensionProperties(kLayer, &n, layerExt.data());
    for (const char *e : {VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME}) {
      if (!hasName(layerExt, e)) return fail(std::string("validation layer lacks ") + e, true);
      exts.push_back(e);
    }
    if (!hasName(global, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) && !hasName(layerExt, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
      return fail("VK_EXT_debug_utils unavailable", true);
    exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    layers.push_back(kLayer);
    log(std::string("validation layer ") + kLayer + " spec " + versionString(it->specVersion) + " impl " + std::to_string(it->implementationVersion));
  }

  VkDebugUtilsMessengerCreateInfoEXT dbg{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
  dbg.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  dbg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  dbg.pfnUserCallback = messageCallback;
  dbg.pUserData = this;
  const VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
  VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
  vf.enabledValidationFeatureCount = 1;
  vf.pEnabledValidationFeatures = enables;
  vf.pNext = &dbg;  // also reports instance create/destroy messages

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "vkwsi_test";
  app.applicationVersion = 1;
  app.pEngineName = "research";
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  ici.enabledLayerCount = static_cast<uint32_t>(layers.size());
  ici.ppEnabledLayerNames = layers.data();
  ici.enabledExtensionCount = static_cast<uint32_t>(exts.size());
  ici.ppEnabledExtensionNames = exts.data();
  if (opts_.validation) ici.pNext = &vf;
  VkResult vr = vkCreateInstance(&ici, nullptr, &instance);
  if (vr != VK_SUCCESS) return fail(std::string("vkCreateInstance: ") + string_VkResult(vr), vr == VK_ERROR_INCOMPATIBLE_DRIVER);

  if (opts_.validation) {
    auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
    destroyMessenger_ = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
    if (!create || !destroyMessenger_) return fail("debug utils entry points missing", true);
    vr = create(instance, &dbg, nullptr, &messenger_);
    if (vr != VK_SUCCESS) return fail(std::string("vkCreateDebugUtilsMessengerEXT: ") + string_VkResult(vr), false);
    validationActive = true;
  }

  n = 0;
  vkEnumeratePhysicalDevices(instance, &n, nullptr);
  std::vector<VkPhysicalDevice> gpus(n);
  vkEnumeratePhysicalDevices(instance, &n, gpus.data());
  if (gpus.empty()) return fail("no Vulkan physical device", true);

  int best = -1, bestScore = -1;
  uint32_t bestFamily = 0;
  for (size_t i = 0; i < gpus.size(); ++i) {
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpus[i], &props);
    auto reject = [&](const char *why) { log("gpu " + std::to_string(i) + " " + props.deviceName + ": rejected, " + why); };
    if (opts_.gpu >= 0 && static_cast<int>(i) != opts_.gpu) { reject("not selected"); continue; }
    if (props.apiVersion < VK_API_VERSION_1_3) { reject("api < 1.3"); continue; }
    uint32_t dn = 0;
    vkEnumerateDeviceExtensionProperties(gpus[i], nullptr, &dn, nullptr);
    std::vector<VkExtensionProperties> dext(dn);
    vkEnumerateDeviceExtensionProperties(gpus[i], nullptr, &dn, dext.data());
    if (!hasName(dext, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) { reject("no VK_KHR_swapchain"); continue; }
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    vkGetPhysicalDeviceFeatures2(gpus[i], &f2);
    if (!f13.dynamicRendering || !f13.synchronization2) { reject("dynamicRendering/synchronization2 missing"); continue; }
    // N7: the sun's blocker search loads outside the shadow map and relies on
    // D3D's rule that such a read returns 0.
    if (!f13.robustImageAccess) { reject("robustImageAccess missing"); continue; }
    // The flat HUD material writes gloss 0 through its own blend state.
    if (!f2.features.independentBlend) { reject("independentBlend missing"); continue; }
    if (opts_.tessellationShader) {
      // N7.1: reject adapters without the core tessellationShader feature or
      // the patch/control limits the deferred PN path needs (3 control points,
      // tessellation generation levels up to 8).
      VkPhysicalDeviceFeatures feats{};
      vkGetPhysicalDeviceFeatures(gpus[i], &feats);
      if (!feats.tessellationShader) { reject("tessellationShader feature missing"); continue; }
      if (props.limits.maxTessellationPatchSize < 3) { reject("maxTessellationPatchSize < 3"); continue; }
      if (props.limits.maxTessellationGenerationLevel < 8) { reject("maxTessellationGenerationLevel < 8"); continue; }
    }
    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &qn, qf.data());
    int fam = -1;
    for (uint32_t q = 0; q < qn; ++q)
      if ((qf[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && vkGetPhysicalDeviceWin32PresentationSupportKHR(gpus[i], q)) { fam = static_cast<int>(q); break; }
    if (fam < 0) { reject("no graphics queue with Win32 presentation"); continue; }
    const int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
    log("gpu " + std::to_string(i) + " " + props.deviceName + ": usable, " + string_VkPhysicalDeviceType(props.deviceType) +
        ", api " + versionString(props.apiVersion) + ", driver raw " + std::to_string(props.driverVersion));
    if (score > bestScore) { best = static_cast<int>(i); bestScore = score; bestFamily = static_cast<uint32_t>(fam); }
  }
  if (best < 0) return fail("no suitable GPU (1.3, swapchain, dynamic rendering, sync2, robustImageAccess, independentBlend, presentation queue)", true);
  physical = gpus[static_cast<size_t>(best)];
  family = bestFamily;
  VkPhysicalDeviceProperties props{};
  vkGetPhysicalDeviceProperties(physical, &props);
  adapter = props.deviceName;
  uint32_t queueCount = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(physical, &queueCount, nullptr);
  std::vector<VkQueueFamilyProperties> queueProps(queueCount);
  vkGetPhysicalDeviceQueueFamilyProperties(physical, &queueCount, queueProps.data());
  computeQueue = family < queueCount && (queueProps[family].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;

  VkPhysicalDeviceFeatures available{};
  vkGetPhysicalDeviceFeatures(physical, &available);
  VkPhysicalDeviceFeatures enabled{};
  enabled.independentBlend = VK_TRUE; // selection rejected adapters without it
  if (available.samplerAnisotropy) enabled.samplerAnisotropy = VK_TRUE;
  if (available.textureCompressionBC) enabled.textureCompressionBC = VK_TRUE;
  // N7.1: core tessellationShader only on opt-in; selection already rejected
  // adapters without the feature or the needed patch/control limits.
  if (o.tessellationShader) enabled.tessellationShader = VK_TRUE;

  // N7.1 Patch 3: maintenance4 relaxes the HS->DS interface vector-size
  // match behind the deferred PN "Location 11 output discarded" performance
  // warnings. Enabled only when the tessellation opt-in is requested AND the
  // selected adapter supports it; never a device selection requirement.
  VkPhysicalDeviceVulkan13Features selectedF13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  VkPhysicalDeviceFeatures2 selectedF2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  selectedF2.pNext = &selectedF13;
  vkGetPhysicalDeviceFeatures2(physical, &selectedF2);
  const bool maintenance4Available = selectedF13.maintenance4 == VK_TRUE;

  const float prio = 1.0f;
  VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qci.queueFamilyIndex = family;
  qci.queueCount = 1;
  qci.pQueuePriorities = &prio;
  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  f13.dynamicRendering = VK_TRUE;
  f13.synchronization2 = VK_TRUE;
  f13.robustImageAccess = VK_TRUE;
  if (o.tessellationShader && maintenance4Available) f13.maintenance4 = VK_TRUE;
  std::vector<const char *> devExt = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
  VkPhysicalDeviceLineRasterizationFeaturesEXT lineEnable{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT};
  bool wantBresenham = false;
  const char *enabledLineExt = nullptr;
  const char *lineFallbackReason = nullptr;
  if (o.bresenhamLines) {
    uint32_t dn = 0;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &dn, nullptr);
    std::vector<VkExtensionProperties> dext(dn);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &dn, dext.data());
    const char *lineExt = hasName(dext, VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME)
                              ? VK_EXT_LINE_RASTERIZATION_EXTENSION_NAME
                              : (hasName(dext, VK_KHR_LINE_RASTERIZATION_EXTENSION_NAME) ? VK_KHR_LINE_RASTERIZATION_EXTENSION_NAME : nullptr);
    if (lineExt) {
      VkPhysicalDeviceLineRasterizationFeaturesEXT lineAvail{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES_EXT};
      VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
      f2.pNext = &lineAvail;
      vkGetPhysicalDeviceFeatures2(physical, &f2);
      if (lineAvail.bresenhamLines == VK_TRUE) {
        devExt.push_back(lineExt);
        lineEnable.bresenhamLines = VK_TRUE;
        f13.pNext = &lineEnable;
        wantBresenham = true;
        enabledLineExt = lineExt;
      } else {
        lineFallbackReason = "bresenhamLines feature unsupported";
      }
    } else {
      lineFallbackReason = "VK_EXT_line_rasterization / VK_KHR_line_rasterization unavailable";
    }
  }
  VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  dci.pNext = &f13;
  dci.queueCreateInfoCount = 1;
  dci.pQueueCreateInfos = &qci;
  dci.enabledExtensionCount = static_cast<uint32_t>(devExt.size());
  dci.ppEnabledExtensionNames = devExt.data();
  dci.pEnabledFeatures = &enabled;
  vr = vkCreateDevice(physical, &dci, nullptr, &device);
  if (vr != VK_SUCCESS) return fail(std::string("vkCreateDevice: ") + string_VkResult(vr), false);
  vkGetDeviceQueue(device, family, 0, &queue);
  // Vulkan enables supported requested core features; confirm the request
  // against the physical-device feature set before exposing textureBegin.
  samplerAnisotropy = enabled.samplerAnisotropy == VK_TRUE && available.samplerAnisotropy == VK_TRUE;
  textureCompressionBC = enabled.textureCompressionBC == VK_TRUE && available.textureCompressionBC == VK_TRUE;
  bresenhamLines = wantBresenham && lineEnable.bresenhamLines == VK_TRUE;
  tessellationShader = o.tessellationShader && enabled.tessellationShader == VK_TRUE && available.tessellationShader == VK_TRUE;
  maintenance4 = o.tessellationShader && maintenance4Available && f13.maintenance4 == VK_TRUE;
  log("adapter: " + adapter + " (queue family " + std::to_string(family) + ", validation " + (validationActive ? "on" : "off") + ")");
  if (o.tessellationShader) log(std::string("tessellationShader=") + (tessellationShader ? "1" : "0"));
  if (o.tessellationShader) log(std::string("maintenance4=") + (maintenance4 ? "1" : "0"));
  if (o.bresenhamLines) {
    if (bresenhamLines)
      log(std::string("bresenhamLines=1 (") + enabledLineExt + ")");
    else
      log(std::string("bresenhamLines=0 (fallback: ") + (lineFallbackReason ? lineFallbackReason : "unknown") + ")");
  }
  return true;
}

void Context::destroy() {
  if (device) vkDeviceWaitIdle(device);
  if (device) vkDestroyDevice(device, nullptr);
  device = VK_NULL_HANDLE;
  queue = VK_NULL_HANDLE;
  samplerAnisotropy = false;
  textureCompressionBC = false;
  computeQueue = false;
  bresenhamLines = false;
  tessellationShader = false;
  maintenance4 = false;
  if (messenger_ && destroyMessenger_) destroyMessenger_(instance, messenger_, nullptr);
  messenger_ = VK_NULL_HANDLE;
  if (instance) vkDestroyInstance(instance, nullptr);
  instance = VK_NULL_HANDLE;
  physical = VK_NULL_HANDLE;
}

}  // namespace vkwsi
