// Standalone instance/device bootstrap with validation + synchronization validation.
// Only for the diagnostic executable; a game passes its own handles to vkwsi::Presenter.
// Author: Claude Sonnet 5.5 (Claude Code), 13 December 2026.
// N4.1 optional native texture features by Amazon Ergo 1.0 (Bedrock US).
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
  // Counters survive destroy(). Errors: any ERROR message. Warnings: WARNING of type VALIDATION.
  std::atomic<unsigned> validationErrors{0}, validationWarnings{0};

  void onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type, const char *msg);

private:
  bool fail(const std::string &e, bool unavailable);
  Options opts_;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  PFN_vkDestroyDebugUtilsMessengerEXT destroyMessenger_ = nullptr;
  std::string error_;
  bool unavailable_ = false;
};

}  // namespace vkwsi
