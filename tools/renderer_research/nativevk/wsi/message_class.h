// How vkwsi::Context counts a debug utils message. No device and no loader needed.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#pragma once
#include <vulkan/vulkan.h>

#include <cstring>

namespace vkwsi {

enum class MessageClass {
  Error,     // any ERROR
  Warning,   // WARNING of a counted type
  Expected,  // an unread vertex output
  Loader,    // the loader's layer naming notice below
  Other,     // any other WARNING
  Ignored,   // below WARNING
};

// Expected: a vertex output, at any location and component, that the fragment shader does not read.
inline bool unreadVertexOutput(const char *msg) {
  const auto skip = [&msg](const char *text) {
    const size_t n = std::strlen(text);
    if (std::strncmp(msg, text, n)) return false;
    msg += n;
    return true;
  };
  const auto number = [&msg] {
    const size_t n = std::strspn(msg, "0123456789");
    msg += n;
    return n != 0;
  };
  constexpr const char *start = "[VK_SHADER_STAGE_VERTEX_BIT] has an Output value declared at Location ";
  msg = std::strstr(msg, start);
  return msg && skip(start) && number() && skip(" Component ") && number() &&
         skip(", but there is no corresponding Input declared in [VK_SHADER_STAGE_FRAGMENT_BIT].");
}

// Expected: the loader (not the layer) on an implicit layer whose name lacks VK_LAYER_, here GalaxyOverlay.
// Vulkan-Loader v1.4.363: loader/log.c sets the ID and GENERAL type, loader/loader.c writes the text.
inline constexpr const char *kLoaderMessageId = "Loader Message";
inline constexpr const char *kLayerNaming = "does not conform to naming standard (Policy #LLP_LAYER_3)";

inline MessageClass classify(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type,
                             const char *id, const char *msg, bool countPerformanceWarnings) {
  if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) return MessageClass::Error;
  if (!(sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)) return MessageClass::Ignored;
  if (type == VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT && unreadVertexOutput(msg))
    return MessageClass::Expected;
  if (type == VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT && id && !std::strcmp(id, kLoaderMessageId) &&
      std::strstr(msg, kLayerNaming))
    return MessageClass::Loader;
  const VkDebugUtilsMessageTypeFlagsEXT counted =
      VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
      (countPerformanceWarnings ? VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT : 0u);
  return (type & counted) ? MessageClass::Warning : MessageClass::Other;
}

}  // namespace vkwsi
