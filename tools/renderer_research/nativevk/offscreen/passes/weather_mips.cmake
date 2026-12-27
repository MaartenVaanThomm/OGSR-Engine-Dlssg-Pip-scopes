# Weather mip pass: the module's weather pass and light targets, the M1 deferred
# shaders (equipment.cmake generates them), the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/deferred_weather.cpp" "${game_root}/light_targets.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/weather_mips.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "WEATHER_MIPS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/weather_mips_tolerance.txt\"")
