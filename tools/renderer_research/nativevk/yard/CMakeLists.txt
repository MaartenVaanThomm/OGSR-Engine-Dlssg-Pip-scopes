find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(yard_root "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Layers/xrRenderDX10")
set(spv "${CMAKE_CURRENT_BINARY_DIR}/yard_spv.h")
add_custom_command(OUTPUT "${spv}"
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/yard_shaders.py"
            --header "${yard_root}/r5_yard.h" --out "${spv}"
    DEPENDS yard_shaders.py "${yard_root}/r5_yard.h" VERBATIM)
set(game_root "${CMAKE_CURRENT_SOURCE_DIR}/../game")
set(engine_include "${CMAKE_CURRENT_SOURCE_DIR}/../../../../ogsr_engine/Include")
set(game_spv "${CMAKE_CURRENT_BINARY_DIR}/game_ui_spv.h")
find_program(game_glslc NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
find_program(game_spirv_val NAMES spirv-val HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
find_program(game_spirv_cross NAMES spirv-cross HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
add_custom_command(OUTPUT "${game_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B "${game_root}/ui_shaders.py"
            --glslc "${game_glslc}" --validate "${game_spirv_val}" --reflect "${game_spirv_cross}"
            --vertex "${game_root}/ui.vert" --fragment "${game_root}/ui.frag" --out "${game_spv}"
    DEPENDS "${game_root}/ui_shaders.py" "${game_root}/ui.vert" "${game_root}/ui.frag" VERBATIM)
set(world_spv "${CMAKE_CURRENT_BINARY_DIR}/game_world_spv.h")
add_custom_command(OUTPUT "${world_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B "${game_root}/ui_shaders.py" --world
            --glslc "${game_glslc}" --validate "${game_spirv_val}" --reflect "${game_spirv_cross}"
            --vertex "${game_root}/world.vert" --fragment "${game_root}/world.frag" --out "${world_spv}"
    DEPENDS "${game_root}/ui_shaders.py" "${game_root}/world.vert" "${game_root}/world.frag" VERBATIM)
# N4.1 D worker: compile_mip.py receives only the output header path and
# reads mip_probe.comp from its own directory. Amazon Ergo 1.0 (Bedrock US).
set(mip_spv "${CMAKE_CURRENT_BINARY_DIR}/game_mip_spv.h")
add_custom_command(OUTPUT "${mip_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_mip.py "${mip_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_mip.py" "${game_root}/mip_probe.comp" VERBATIM)
# N4.2 GLSL worker: compile_surface.py receives only the output header path
# and reads surface.vert/surface.frag from its own directory; the surface
# host translation unit joins with the N4.2 integration.
# GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
# N4.3 GLSL worker: surface_tree.vert is a third source of the same command
# and is read from the same directory; the tree host linkage joins with the
# N4.3 integration.
# GLM-5.3-flash (T3 Code), worker N4.3 GLSL.
set(surface_spv "${CMAKE_CURRENT_BINARY_DIR}/game_surface_spv.h")
add_custom_command(OUTPUT "${surface_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_surface.py "${surface_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_surface.py" "${game_root}/surface.vert" "${game_root}/surface_tree.vert" "${game_root}/surface.frag" VERBATIM)
# N4.4 GLSL worker: compile_lighting.py receives only the output header path
# and reads surface.frag (the lit variant via -DLIT=1), sky.vert and sky.frag
# from its own directory, reusing the compile_surface.py utilities it
# imports (hence the compile_surface.py dependency); the lighting host
# linkage joins with the N4.4 integration. The unlit surface header above
# keeps its own command and stays untouched.
# GLM-5.3-flash (T3 Code), worker N4.4 GLSL.
set(lighting_spv "${CMAKE_CURRENT_BINARY_DIR}/game_lighting_spv.h")
add_custom_command(OUTPUT "${lighting_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_lighting.py "${lighting_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_lighting.py" "${game_root}/compile_surface.py" "${game_root}/surface.frag" "${game_root}/sky.vert" "${game_root}/sky.frag" VERBATIM)
# N6.1 rigid-body shader build by Gemini 4 Hydrogen (Medium), December 2026.
set(rigid_spv "${CMAKE_CURRENT_BINARY_DIR}/game_rigid_spv.h")
add_custom_command(OUTPUT "${rigid_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_rigid.py "${rigid_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_rigid.py" "${game_root}/compile_surface.py" "${game_root}/rigid.vert" "${game_root}/rigid.frag" VERBATIM)
# N6.2 skinned shader build by Gemini 4 Hydrogen (Medium), December 2026.
set(skin_spv "${CMAKE_CURRENT_BINARY_DIR}/game_skin_spv.h")
add_custom_command(OUTPUT "${skin_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_skin.py "${skin_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_skin.py" "${game_root}/compile_surface.py" "${game_root}/skin.vert" "${game_root}/skin.frag" VERBATIM)
# N6.3 flat HUD composition shader build by Gemini 4 Hydrogen (Medium), December 2026.
# N6.3 flat UI host linkage (flat.cpp) by Gemini 4 Hydrogen (Medium), December 2026.
set(flat_spv "${CMAKE_CURRENT_BINARY_DIR}/game_flat_spv.h")
add_custom_command(OUTPUT "${flat_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_flat.py "${flat_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_flat.py" "${game_root}/compile_surface.py" "${game_root}/flat.vert" "${game_root}/flat.frag" VERBATIM)
# N7.1 deferred level-lighting shader build by GLM-5.3-flash (T3 Code),
# worker N71Shaders. compile_deferred.py receives only the output header
# path and reads the eight imported level_*_shader.h HLSL headers from the
# engine include directory relative to its own directory (hence the
# compile_surface.py dependency, whose utilities it reuses); the deferred
# host linkage joins with the N7.1 integration.
set(deferred_spv "${CMAKE_CURRENT_BINARY_DIR}/game_deferred_spv.h")
add_custom_command(OUTPUT "${deferred_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_deferred.py "${deferred_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_deferred.py" "${game_root}/compile_surface.py"
        "${game_root}/m1_hlsl/level_gbuffer_shader.h"
        "${game_root}/m1_hlsl/level_deferred_shader.h"
        "${game_root}/m1_hlsl/level_weather_shader.h"
        "${game_root}/m1_hlsl/level_surface_shader.h"
        "${game_root}/m1_hlsl/level_model_shader.h"
        "${game_root}/m1_hlsl/level_rigid_shader.h"
        "${game_root}/m1_hlsl/level_skin_shader.h"
        "${game_root}/m1_hlsl/level_model_pn_shader.h" VERBATIM)
# N7 M1 deferred pass sources and provenance, 15 December 2026:
# light_targets.cpp (World::Target light slots) from N71Targets through
# N71Targets4 by GLM 5.3 Flash and Claude Sonnet 5.5; deferred_surface.cpp by
# N71Surface2; deferred_model_assets.cpp and deferred_models.cpp by N71Models2;
# deferred_weather.cpp and deferred_lighting.cpp (both static pre-acquire
# validators) by N71Preflight. Host wiring joins with the N7 M1 game.cpp ABI 12
# integration by mistral-large-4-0 (Mistral Vibe, T3 Code sub-agent);
# N71Host2 attribution fix by Gemini 4 Hydrogen (Medium).
# The pinned N7 modules (model modes 10-12; tree wind and the light passes).
set(n7_spv "${CMAKE_CURRENT_BINARY_DIR}/n7_spv.h")
file(GLOB n7_hlsl "${engine_include}/level_*_shader.h")
add_custom_command(OUTPUT "${n7_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_n7_spv.py "${n7_spv}" "${CMAKE_CURRENT_BINARY_DIR}/n7_spv"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_n7_spv.py" "${game_root}/compile_n7.py" "${game_root}/n7_dump.cpp"
        "${game_root}/n7_shaders.manifest.json" ${n7_hlsl} VERBATIM)
# R4 reads the wallmark normal unswizzled: a vertex shader variant of the pinned one.
set(wallmark_spv "${CMAKE_CURRENT_BINARY_DIR}/wallmark_spv.h")
add_custom_command(OUTPUT "${wallmark_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_wallmarks.py "${CMAKE_CURRENT_BINARY_DIR}/n7_spv" "${wallmark_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_wallmarks.py" "${n7_spv}" VERBATIM)
# ABI 14 display route: forward, particle and encode shaders, then the passes.
set(particle_spv "${CMAKE_CURRENT_BINARY_DIR}/particle_spv.h")
add_custom_command(OUTPUT "${particle_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_particles.py "${CMAKE_CURRENT_BINARY_DIR}/n7_spv" "${particle_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_particles.py" "${n7_spv}" VERBATIM)
set(display_spv)
foreach(shader encode forward runtime)
    set(header "${CMAKE_CURRENT_BINARY_DIR}/${shader}_spv.h")
    add_custom_command(OUTPUT "${header}"
        COMMAND "${Python3_EXECUTABLE}" -B compile_${shader}.py "${header}"
        WORKING_DIRECTORY "${game_root}"
        DEPENDS "${game_root}/compile_${shader}.py" "${game_root}/${shader}.hlsl" "${game_root}/compile_n7.py" VERBATIM)
    list(APPEND display_spv "${header}")
endforeach()
set(display_sources "${particle_spv}" ${display_spv})
foreach(name display_stage display_chain display display_pass exposure phase_pp scene_encode second_order forward particles transparent distortion tracers)
    list(APPEND display_sources "${game_root}/${name}.cpp")
endforeach()
set(module_sources ${display_sources} "${n7_spv}" "${wallmark_spv}" "${game_root}/world.cpp" "${world_spv}" yard.cpp draw.cpp "${spv}" "${game_root}/game.cpp" "${game_root}/ui.cpp" "${game_spv}" "${game_root}/flat.cpp" "${game_root}/textures.cpp" "${game_root}/mip_probe.cpp" "${mip_spv}" "${surface_spv}" "${lighting_spv}" "${rigid_spv}" "${skin_spv}" "${flat_spv}" "${deferred_spv}" "${game_root}/light_targets.cpp" "${game_root}/deferred_surface.cpp" "${game_root}/deferred_model_assets.cpp" "${game_root}/deferred_models.cpp" "${game_root}/deferred_weather.cpp" "${game_root}/deferred_lighting.cpp" "${game_root}/level_gpu.cpp" "${game_root}/gpu_pass.cpp" "${game_root}/caster_recorder.cpp" "${game_root}/sun_shadow.cpp" "${game_root}/local_lights.cpp" "${game_root}/light_stage.cpp" "${game_root}/local_shadows.cpp" "${game_root}/local_shadow_array.cpp" "${game_root}/grass.cpp" "${game_root}/section_passes.cpp" "${game_root}/equipment.cpp" "${game_root}/wallmarks.cpp" "${game_root}/emissive.cpp")
add_library(renderer_r5_vk SHARED ${module_sources})
target_include_directories(renderer_r5_vk PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${yard_root}" "${engine_include}")
target_link_libraries(renderer_r5_vk PRIVATE vkwsi vkwsi_context)
target_compile_features(renderer_r5_vk PRIVATE cxx_std_20)
target_compile_options(renderer_r5_vk PRIVATE /utf-8 /W4 /permissive-)

# Test only: the same module with planted faults (game/planted.h); without the
# option no planting code is built. The yard launchers refuse both. The engine refuses
# renderer_r5_vk_planted.dll (module_frames' build). It loads
# renderer_r5_vk_scoring.dll, whose marker export has another name, for the
# control and fault runs of the scored views; its faults stay off until
# OGSR_VK_PLANT or OGSR_VK_V5_FAULT is set. Never ship either.
option(OGSR_VK_PLANTED "Build the test-only planted and scoring modules" OFF)
if(OGSR_VK_PLANTED)
    foreach(target renderer_r5_vk_planted renderer_r5_vk_scoring)
        add_library(${target} SHARED ${module_sources})
        add_dependencies(${target} renderer_r5_vk) # the generated shader headers once
        target_compile_definitions(${target} PRIVATE R5VK_PLANTED)
        foreach(property INCLUDE_DIRECTORIES LINK_LIBRARIES COMPILE_FEATURES COMPILE_OPTIONS COMPILE_DEFINITIONS)
            get_target_property(value renderer_r5_vk ${property})
            if(value)
                set_property(TARGET ${target} APPEND PROPERTY ${property} ${value})
            endif()
        endforeach()
    endforeach()
    target_compile_definitions(renderer_r5_vk_scoring PRIVATE R5VK_SCORING)
endif()
