add_executable(renderer_grouping main.cpp)
target_link_libraries(renderer_grouping PRIVATE renderer_validation)
target_compile_features(renderer_grouping PRIVATE cxx_std_17)
add_test(NAME grouping_cli_tests COMMAND ${CMAKE_COMMAND}
    -DCLI=$<TARGET_FILE:renderer_grouping>
    -DEXAMPLE=${CMAKE_CURRENT_SOURCE_DIR}/example.txt
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/test.cmake)
