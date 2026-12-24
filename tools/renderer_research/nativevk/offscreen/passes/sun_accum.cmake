# Sun and local lights in one accumulation; game sources come from local_lights.cmake.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/sun_accum.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "LOCAL_LIGHTS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/local_lights_tolerance.txt\"")
