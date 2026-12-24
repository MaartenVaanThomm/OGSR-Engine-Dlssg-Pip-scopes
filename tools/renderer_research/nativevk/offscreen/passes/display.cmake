# V5 display passes: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/display.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/display.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "DISPLAY_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/display_tolerance.txt\"")
