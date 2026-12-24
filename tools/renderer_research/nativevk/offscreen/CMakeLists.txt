# Device-owning offscreen test host. No window, no swapchain. It creates a GPU
# device, so there is deliberately no add_test(): run it on purpose, under the
# shared test lock.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(game_root "${CMAKE_CURRENT_SOURCE_DIR}/../game")
set(engine_include "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Include")
file(GLOB pass_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/passes/*.cpp")
# Every pinned N7 module, for any pass: #include "n7_spv.h".
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(n7_spv "${CMAKE_CURRENT_BINARY_DIR}/n7_spv.h")
file(GLOB n7_hlsl "${engine_include}/level_*_shader.h")
add_custom_command(OUTPUT "${n7_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_n7_spv.py "${n7_spv}" "${CMAKE_CURRENT_BINARY_DIR}/n7_spv"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_n7_spv.py" "${game_root}/compile_n7.py" "${game_root}/n7_dump.cpp"
        "${game_root}/n7_shaders.manifest.json" ${n7_hlsl} VERBATIM)
add_executable(n7_offscreen host.cpp "${game_root}/level_gpu.cpp" "${game_root}/textures.cpp"
    "${game_root}/gpu_pass.cpp" "${game_root}/caster_recorder.cpp"
    "${n7_spv}" ${pass_sources})
target_include_directories(n7_offscreen PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${game_root}" "${engine_include}"
    "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(n7_offscreen PRIVATE vkwsi_context)
target_compile_features(n7_offscreen PRIVATE cxx_std_20)
target_compile_options(n7_offscreen PRIVATE /utf-8 /W4 /permissive-)
# Per-pass settings (generated shaders and the like).
file(GLOB pass_fragments CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/passes/*.cmake")
foreach(fragment IN LISTS pass_fragments)
    include("${fragment}")
endforeach()

# The module's own uploadLevel entry point, called once through the DLL.
add_executable(n7_module_level module_level.cpp)
target_include_directories(n7_module_level PRIVATE "${engine_include}")
target_link_libraries(n7_module_level PRIVATE Vulkan::Headers)
target_compile_features(n7_module_level PRIVATE cxx_std_20)
target_compile_options(n7_module_level PRIVATE /utf-8 /W4 /permissive-)
target_compile_definitions(n7_module_level PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

# The synthetic level drawn through the module's table: the old calls against
# submitFrame.
add_executable(n7_module_frames module_frames.cpp)
target_include_directories(n7_module_frames PRIVATE "${engine_include}")
target_link_libraries(n7_module_frames PRIVATE Vulkan::Headers)
target_compile_features(n7_module_frames PRIVATE cxx_std_20)
target_compile_options(n7_module_frames PRIVATE /utf-8 /W4 /permissive-)
target_compile_definitions(n7_module_frames PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
    "POINT_RAW_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/point_raw_tolerance.txt\"")
