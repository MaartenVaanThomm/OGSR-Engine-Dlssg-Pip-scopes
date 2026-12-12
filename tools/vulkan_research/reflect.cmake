add_executable(vulkan_reflect "${CMAKE_CURRENT_LIST_DIR}/reflect.cpp")
target_compile_features(vulkan_reflect PRIVATE cxx_std_17)
target_link_libraries(vulkan_reflect PRIVATE frozen_format d3dcompiler dxguid)

add_executable(vulkan_proof_test "${CMAKE_CURRENT_LIST_DIR}/proof_test.cpp")
target_compile_features(vulkan_proof_test PRIVATE cxx_std_17)
target_link_libraries(vulkan_proof_test PRIVATE frozen_format crypt32)
add_test(NAME vulkan_proof_test COMMAND vulkan_proof_test)
