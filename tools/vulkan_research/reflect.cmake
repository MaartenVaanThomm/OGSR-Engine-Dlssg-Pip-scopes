add_executable(vulkan_reflect "${CMAKE_CURRENT_LIST_DIR}/reflect.cpp")
target_compile_features(vulkan_reflect PRIVATE cxx_std_17)
target_link_libraries(vulkan_reflect PRIVATE frozen_format d3dcompiler dxguid)
