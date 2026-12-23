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
  const std::string expected = std::string("vkCreateGraphicsPipelines(): pCreateInfos[0] (SPIR-V Interface) ") +
                               vkwsi::kUnreadParticleOutput;
  std::string location4 = expected;
  location4.replace(location4.find("Location 3"), 10, "Location 4");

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
    check(__LINE__, vkwsi::classify(warning, performance, nullptr, location4.c_str(), count),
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
