# The whole V5 display chain (display_pass, display, exposure, phase_pp and
# emissive are added by their own fragments).
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/display_chain.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/display_chain.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "DISPLAY_CHAIN_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/display_chain_tolerance.txt\"")
