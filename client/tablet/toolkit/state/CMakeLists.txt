qt_policy(SET QTP0001 NEW)
qt_add_qml_module(rm-state
    URI Ink.State
    STATIC
    PLUGIN_TARGET rm-state
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/State
    SOURCES StateStore.cpp StateStore.h)
add_library(rm::state ALIAS rm-state)
target_include_directories(rm-state PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-state PUBLIC Qt6::Qml)
