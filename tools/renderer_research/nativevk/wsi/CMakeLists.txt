# Phase 4B native Vulkan Win32 WSI lifecycle (diagnostic).
# Standalone project; also usable via add_subdirectory(wsi) from a parent that wants the libraries.
# Needs: Vulkan SDK 1.3+ (headers + vulkan-1.lib). No shaders, no glslc.
cmake_minimum_required(VERSION 3.20)
if(NOT PROJECT_NAME)
    project(vkwsi LANGUAGES CXX)
endif()
if(NOT WIN32)
    message(FATAL_ERROR "vkwsi is Win32-only")
endif()
if(NOT TARGET Vulkan::Vulkan)
    find_package(Vulkan 1.3 REQUIRED)
endif()

# Reusable part: copy vkwsi.h / vkwsi.cpp into a game, or link this target.
add_library(vkwsi STATIC vkwsi.cpp vkwsi.h)
# Bootstrap used only by the test executable (instance, device, validation messenger).
add_library(vkwsi_context STATIC vkwsi_context.cpp vkwsi_context.h)
add_executable(vkwsi_test wsi_test.cpp)

foreach(target vkwsi vkwsi_context vkwsi_test)
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_definitions(${target} PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN VK_USE_PLATFORM_WIN32_KHR _CRT_SECURE_NO_WARNINGS)
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${target} PUBLIC Vulkan::Vulkan)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    endif()
endforeach()
target_link_libraries(vkwsi_test PRIVATE vkwsi vkwsi_context)
# Deliberately no add_test(): the executable opens windows and uses the GPU, so it must only
# run on purpose (under the shared test lock), never from a stray ctest.

# CPU only: no instance, no device.
add_executable(message_class_test message_class_test.cpp)
target_compile_features(message_class_test PRIVATE cxx_std_20)
target_link_libraries(message_class_test PRIVATE Vulkan::Headers)
if(MSVC)
    target_compile_options(message_class_test PRIVATE /W4 /permissive- /utf-8)
endif()
add_test(NAME vkwsi_message_class COMMAND message_class_test)
