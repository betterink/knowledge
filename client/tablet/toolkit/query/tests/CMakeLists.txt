add_executable(query-test query_test.cpp)
target_link_libraries(query-test PRIVATE rm::query)
add_test(NAME query COMMAND query-test)
