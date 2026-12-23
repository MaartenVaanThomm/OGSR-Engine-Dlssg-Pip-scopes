// Standalone instance/device bootstrap with validation + synchronization validation.
// Only for the diagnostic executable; a game passes its own handles to vkwsi::Presenter.
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
// N4.1 optional native texture features by Amazon Ergo 1.0 (Bedrock US).
// N6.3 opt-in Bresenham line rasterization by Gemini 4 Hydrogen (Medium), December 2026.
// N7.1 opt-in core tessellationShader for the deferred PN path by GLM 5.3 Flash (Z.ai), 14 December 2026.
// N7.1 Patch 3 opt-in maintenance4 confirmation for the deferred PN path by GLM 5.3 Flash (Z.ai), 14 December 2026.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <windows.h>

#include <vulkan/vulkan.h>

#include <atomic>
#include <functional>
#include <string>

namespace vkwsi {

class Context {
public:
  struct Options {
    bool validation = true;  // layer + synchronization validation; create() fails if missing
    int gpu = -1;            // physical device index, -1 = best suitable
    bool bresenhamLines = false;  // opt-in VK_EXT_line_rasterization bresenhamLines (falls back if unsupported)
    // N7.1: opt-in core tessellationShader for the deferred PN path. When set,
    // adapters without the feature or without the needed patch/control limits
    // (maxTessellationPatchSize >= 3, maxTessellationGenerationLevel >= 8) are
    // rejected during selection and create() fails if none remains.
    bool tessellationShader = false;
    // Also count performance-type warnings (the layer files shader interface
    // mismatches there). Off by default: the module's teardown fails on any
    // counted warning.
    bool countPerformanceWarnings = false;
    std::function<void(const std::string &)> log;
  };

  ~Context() { destroy(); }
  bool create(const Options &o);
  void destroy();
  // Deterministic negative control: feeds one synthetic error through the message callback.
  void injectValidationMessage();

  const std::string &error() const { return error_; }
  // true when create() failed because Vulkan, the layer, a GPU or a feature is missing
  bool environmentUnavailable() const { return unavailable_; }

  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  std::string adapter;
  bool validationActive = false;
  // N4.1: true only when the corresponding feature/queue capability was
  // available, requested at device creation and confirmed on the selected
  // physical device/queue. textureBegin requires all three.
  bool samplerAnisotropy = false;
  bool textureCompressionBC = false;
  bool computeQueue = false;
  // N6.3: true only when Options::bresenhamLines was requested and the line
  // rasterization extension + bresenhamLines feature were confirmed and enabled.
  bool bresenhamLines = false;
  // N7.1: true only when Options::tessellationShader was requested and the
  // core tessellationShader feature plus the needed patch/control limits
  // were confirmed on the selected physical device and enabled at device
  // creation. Reset by destroy().
  bool tessellationShader = false;
  // N7.1 Patch 3: true only when Options::tessellationShader was requested
  // and the Vulkan 1.3 maintenance4 feature was available on the selected
  // physical device and enabled at device creation (it relaxes the HS->DS
  // interface vector-size match behind the deferred PN Location 11
  // performance warnings). Never a device selection requirement. Reset by
  // destroy().
  bool maintenance4 = false;
  // Counters survive destroy(). Errors: any ERROR message. Warnings: WARNING of type VALIDATION,
  // plus PERFORMANCE with Options::countPerformanceWarnings. Every other WARNING is in otherWarnings,
  // except the two named in message_class.h, which are in expectedWarnings and loaderWarnings.
  std::atomic<unsigned> validationErrors{0}, validationWarnings{0}, otherWarnings{0}, expectedWarnings{0},
      loaderWarnings{0};

  void onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type, const char *id,
                 const char *msg);

private:
  bool fail(const std::string &e, bool unavailable);
  Options opts_;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  PFN_vkDestroyDebugUtilsMessengerEXT destroyMessenger_ = nullptr;
  std::string error_;
  bool unavailable_ = false;
};

}  // namespace vkwsi
