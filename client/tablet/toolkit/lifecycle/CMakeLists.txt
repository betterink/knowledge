add_library(rm-lifecycle STATIC InputEvent.h PowerButton.cpp PowerButton.h Watchdog.cpp Watchdog.h)
add_library(rm::lifecycle ALIAS rm-lifecycle)
target_include_directories(rm-lifecycle PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-lifecycle PUBLIC Qt6::Core)
