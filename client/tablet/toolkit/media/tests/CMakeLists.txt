add_executable(media-test media_test.cpp)
target_link_libraries(media-test PRIVATE rm::media rm::testing)
add_test(NAME media COMMAND media-test)
set_tests_properties(media PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
