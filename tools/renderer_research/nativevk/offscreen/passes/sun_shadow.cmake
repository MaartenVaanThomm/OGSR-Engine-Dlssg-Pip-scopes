# Sun shadow pass: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/sun_shadow.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_shadow.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "SUN_SHADOW_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_shadow_tolerance.txt\"")
