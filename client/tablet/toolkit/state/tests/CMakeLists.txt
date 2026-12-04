add_executable(state-test state_test.cpp)
target_link_libraries(state-test PRIVATE rm::state)
add_test(NAME state COMMAND state-test)
