add_library(rm-testing INTERFACE)
add_library(rm::testing ALIAS rm-testing)
target_include_directories(rm-testing INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-testing INTERFACE Qt6::Core)
