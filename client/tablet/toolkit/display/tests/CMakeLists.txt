add_executable(display-test display_test.cpp DisplayTestBackend.h)
target_link_libraries(display-test PRIVATE rm::display)
add_test(NAME display COMMAND display-test)
