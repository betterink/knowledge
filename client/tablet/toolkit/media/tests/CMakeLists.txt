add_executable(media-test media_test.cpp)
target_link_libraries(media-test PRIVATE rm::media rm::testing)
add_test(NAME media COMMAND media-test)
