# Equipment pass: drawing code from game/, the M1 deferred model shaders, the
# tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(deferred_spv "${CMAKE_CURRENT_BINARY_DIR}/game_deferred_spv.h")
file(GLOB m1_hlsl "${game_root}/m1_hlsl/*.h")
add_custom_command(OUTPUT "${deferred_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_deferred.py "${deferred_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_deferred.py" "${game_root}/compile_surface.py" ${m1_hlsl} VERBATIM)
target_sources(n7_offscreen PRIVATE "${game_root}/equipment.cpp" "${game_root}/deferred_models.cpp"
    "${game_root}/deferred_model_assets.cpp" "${deferred_spv}")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/equipment.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "EQUIPMENT_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/equipment_tolerance.txt\"")
