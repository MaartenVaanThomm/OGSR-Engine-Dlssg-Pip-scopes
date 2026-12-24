# Exposure pass. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
target_sources(n7_offscreen PRIVATE "${game_root}/display_pass.cpp" "${game_root}/exposure.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/exposure.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "EXPOSURE_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/exposure_tolerance.txt\"")
