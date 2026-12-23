# Device-owning offscreen test host. No window, no swapchain. It creates a GPU
# device, so there is deliberately no add_test(): run it on purpose, under the
# shared test lock.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(game_root "${CMAKE_CURRENT_SOURCE_DIR}/../game")
set(engine_include "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Include")
file(GLOB pass_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/passes/*.cpp")
add_executable(n7_offscreen host.cpp "${game_root}/level_gpu.cpp" ${pass_sources})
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
