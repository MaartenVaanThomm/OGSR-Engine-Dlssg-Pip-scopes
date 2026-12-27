# Sun disc pass: the real weather pass and its light targets from game/; the
# deferred SPIR-V header comes from equipment.cmake.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/deferred_weather.cpp" "${game_root}/light_targets.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_disc.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "SUN_DISC_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_disc_tolerance.txt\"")
