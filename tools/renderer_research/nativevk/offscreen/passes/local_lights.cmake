# Local-light pass: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/local_lights.cpp" "${game_root}/local_shadow_array.cpp"
    "${game_root}/light_stage.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/local_lights.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "LOCAL_LIGHTS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/local_lights_tolerance.txt\"")
# Shadow drawing: the caster recorder itself is already in the target.
target_sources(n7_offscreen PRIVATE "${game_root}/local_shadows.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/local_shadows.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "LOCAL_LIGHTS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/local_lights_tolerance.txt\"")
