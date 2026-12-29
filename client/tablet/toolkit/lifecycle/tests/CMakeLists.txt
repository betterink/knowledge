add_executable(watchdog-test watchdog_test.cpp)
target_link_libraries(watchdog-test PRIVATE rm::lifecycle rm::testing)
add_test(NAME watchdog COMMAND watchdog-test)
