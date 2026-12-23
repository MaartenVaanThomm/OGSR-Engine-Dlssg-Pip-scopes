// CPU test of the debug message classification.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "message_class.h"

#include <cstdio>
#include <string>

int main() {
  using vkwsi::MessageClass;
  constexpr auto error = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  constexpr auto warning = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
  constexpr auto info = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT;
  constexpr auto general = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT;
  constexpr auto validation = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
  constexpr auto performance = VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  const std::string expected =
      "vkCreateGraphicsPipelines(): pCreateInfos[0] (SPIR-V Interface) [VK_SHADER_STAGE_VERTEX_BIT] has an Output "
      "value declared at Location 3 Component 0, but there is no corresponding Input declared in "
      "[VK_SHADER_STAGE_FRAGMENT_BIT].";
  std::string other = expected;
  other.replace(other.find("Location 3 Component 0"), 22, "Location 17 Component 2");
  const std::string repeated =
      "(Warning - This VUID has now been reported 10 times, which is the duplicate_message_limit value, this will be "
      "the last time reporting it).\n" + expected;
  const std::string unfed =
      "vkCreateGraphicsPipelines(): pCreateInfos[0] (SPIR-V Interface) [VK_SHADER_STAGE_FRAGMENT_BIT] has an Input "
      "value declared at Location 3 Component 0, but there is no corresponding Output declared in "
      "[VK_SHADER_STAGE_VERTEX_BIT].";

  const std::string naming = std::string("Layer name GalaxyOverlayVkLayer ") + vkwsi::kLayerNaming;
  const char *loader = vkwsi::kLoaderMessageId;

  int failures = 0;
  auto check = [&](int line, MessageClass got, MessageClass want) {
    if (got != want) {
      std::printf("line %d: got %d, want %d\n", line, static_cast<int>(got), static_cast<int>(want));
      ++failures;
    }
  };
  for (bool count : {false, true}) {
    check(__LINE__, vkwsi::classify(error, performance, nullptr, expected.c_str(), count), MessageClass::Error);
    check(__LINE__, vkwsi::classify(info, general, nullptr, "x", count), MessageClass::Ignored);
    check(__LINE__, vkwsi::classify(warning, validation, nullptr, "x", count), MessageClass::Warning);
    check(__LINE__, vkwsi::classify(warning, general, nullptr, "x", count), MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, performance, nullptr, expected.c_str(), count), MessageClass::Expected);
    check(__LINE__, vkwsi::classify(warning, validation, nullptr, expected.c_str(), count), MessageClass::Warning);
    check(__LINE__, vkwsi::classify(warning, general, nullptr, expected.c_str(), count), MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, performance, nullptr, other.c_str(), count), MessageClass::Expected);
    check(__LINE__, vkwsi::classify(warning, performance, nullptr, repeated.c_str(), count), MessageClass::Expected);
    check(__LINE__, vkwsi::classify(warning, performance, nullptr, unfed.c_str(), count),
          count ? MessageClass::Warning : MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, performance | general, nullptr, expected.c_str(), count),
          count ? MessageClass::Warning : MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, general, loader, naming.c_str(), count), MessageClass::Loader);
    check(__LINE__, vkwsi::classify(error, general, loader, naming.c_str(), count), MessageClass::Error);
    check(__LINE__, vkwsi::classify(info, general, loader, naming.c_str(), count), MessageClass::Ignored);
    check(__LINE__, vkwsi::classify(warning, validation, loader, naming.c_str(), count), MessageClass::Warning);
    check(__LINE__, vkwsi::classify(warning, general | validation, loader, naming.c_str(), count), MessageClass::Warning);
    check(__LINE__, vkwsi::classify(warning, performance, loader, naming.c_str(), count),
          count ? MessageClass::Warning : MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, general, nullptr, naming.c_str(), count), MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, general, "Loader Message 2", naming.c_str(), count), MessageClass::Other);
    check(__LINE__, vkwsi::classify(warning, general, loader, "another loader warning", count), MessageClass::Other);
  }
  std::printf("message_class_test failures=%d\n", failures);
  return failures ? 1 : 0;
}
