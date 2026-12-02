add_executable(inline-text-test inline_text_test.cpp)
target_link_libraries(inline-text-test PRIVATE rm::markdown)
add_test(NAME markdown-inline COMMAND inline-text-test)
