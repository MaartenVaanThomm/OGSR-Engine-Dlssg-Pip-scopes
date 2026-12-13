find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(yard_root "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Layers/xrRenderDX10")
set(spv "${CMAKE_CURRENT_BINARY_DIR}/yard_spv.h")
add_custom_command(OUTPUT "${spv}"
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/yard_shaders.py"
            --header "${yard_root}/r5_yard.h" --out "${spv}"
    DEPENDS yard_shaders.py "${yard_root}/r5_yard.h" VERBATIM)
set(game_root "${CMAKE_CURRENT_SOURCE_DIR}/../game")
set(engine_include "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Include")
add_library(renderer_r5_vk SHARED yard.cpp draw.cpp "${spv}" "${game_root}/game.cpp")
target_include_directories(renderer_r5_vk PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${yard_root}" "${engine_include}")
target_link_libraries(renderer_r5_vk PRIVATE vkwsi vkwsi_context)
target_compile_features(renderer_r5_vk PRIVATE cxx_std_20)
target_compile_options(renderer_r5_vk PRIVATE /utf-8 /W4 /permissive-)
