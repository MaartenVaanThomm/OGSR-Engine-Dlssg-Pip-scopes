# Phase 4.2 standalone Vulkan GPU visibility + indirect draw test.
# Add from nativevk/CMakeLists.txt with add_subdirectory(visibility), inside the
# RESEARCH_VULKAN block. Needs dxc (SPIR-V codegen) and glslc from the Vulkan SDK.
cmake_minimum_required(VERSION 3.20)
find_program(VISVK_DXC NAMES dxc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
find_program(VISVK_GLSLC NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
set(VISVK_D3D_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../visibility")
if(NOT TARGET visibility_geometry)
    add_library(visibility_geometry STATIC "${VISVK_D3D_DIR}/geometry.cpp")
    target_compile_features(visibility_geometry PUBLIC cxx_std_17)
endif()

set(VISVK_SHADERS "")
foreach(entry CSMain CompactMain CSMain64)
    set(defines "")
    set(fn ${entry})
    if(entry STREQUAL "CSMain64")
        set(defines -DVISVK_DOUBLE=1)
        set(fn CSMain)
    endif()
    set(out "${CMAKE_CURRENT_BINARY_DIR}/${entry}.spv")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${VISVK_DXC}" -spirv -fspv-target-env=vulkan1.3 -T cs_6_0 -E ${fn} ${defines}
                -fvk-use-dx-layout -fvk-b-shift 0 0 -fvk-t-shift 1 0 -fvk-u-shift 2 0
                -I "${VISVK_D3D_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/cull_vk.hlsl" -Fo "${out}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cull_vk.hlsl" "${VISVK_D3D_DIR}/cull.hlsl" "${VISVK_D3D_DIR}/bins.hlsli" VERBATIM)
    list(APPEND VISVK_SHADERS "${out}")
endforeach()
foreach(stage vert frag)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/raster.${stage}.spv")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${VISVK_GLSLC}" "${CMAKE_CURRENT_SOURCE_DIR}/raster.${stage}" -o "${out}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/raster.${stage}" VERBATIM)
    list(APPEND VISVK_SHADERS "${out}")
endforeach()

add_executable(visibility_vk main.cpp ${VISVK_SHADERS})
target_compile_features(visibility_vk PRIVATE cxx_std_20)
target_compile_definitions(visibility_vk PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
    VISVK_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(visibility_vk PRIVATE "${VISVK_D3D_DIR}")
target_link_libraries(visibility_vk PRIVATE visibility_geometry Vulkan::Vulkan)

add_executable(visibility_vk_logic_test logic_test.cpp)
target_compile_definitions(visibility_vk_logic_test PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_features(visibility_vk_logic_test PRIVATE cxx_std_20)
target_include_directories(visibility_vk_logic_test PRIVATE "${VISVK_D3D_DIR}")
target_link_libraries(visibility_vk_logic_test PRIVATE visibility_geometry)
if(MSVC)
    target_compile_options(visibility_vk PRIVATE /W4 /permissive-)
    target_compile_options(visibility_vk_logic_test PRIVATE /W4 /permissive-)
endif()
if(BUILD_TESTING)
    add_test(NAME visibility_vk_logic_test COMMAND visibility_vk_logic_test)
endif()
