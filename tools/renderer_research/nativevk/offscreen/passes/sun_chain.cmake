# Sun shadows into the accumulation; game sources come from the two passes' fragments.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_chain.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "LOCAL_LIGHTS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/local_lights_tolerance.txt\""
    "SUN_SHADOW_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_shadow_tolerance.txt\"")
