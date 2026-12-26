add_library(rm-display STATIC EpaperDisplayControl.cpp EpaperDisplayControl.h)
add_library(rm::display ALIAS rm-display)
target_include_directories(rm-display PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-display PUBLIC Qt6::Core PRIVATE Qt6::Gui)
