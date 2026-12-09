qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_InkPlugin.
qt_add_qml_module(rm-ink
    URI Ink.Ink
    STATIC
    PLUGIN_TARGET rm-ink
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Ink
    SOURCES NoteInk.cpp NoteInk.h NoteInkState.cpp NoteInkState.h)
add_library(rm::ink ALIAS rm-ink)
target_include_directories(rm-ink PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-ink PUBLIC Qt6::Qml)
