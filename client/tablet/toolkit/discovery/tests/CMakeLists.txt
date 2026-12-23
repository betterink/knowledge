add_executable(discovery-test discovery_test.cpp)
target_link_libraries(discovery-test PRIVATE rm::discovery rm::testing)
add_test(NAME discovery COMMAND discovery-test)
