add_executable(network-test network_test.cpp)
target_link_libraries(network-test PRIVATE rm::network rm::testing)
target_compile_definitions(network-test PRIVATE NETWORK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME network COMMAND network-test)
