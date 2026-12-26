qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_StrokesPlugin.
qt_add_qml_module(rm-ink
    URI Ink.Strokes
    STATIC
    PLUGIN_TARGET rm-ink
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Strokes
    SOURCES InkState.cpp InkState.h InkStore.cpp InkStore.h InkCodec.cpp InkCodec.h
        PenStroke.cpp PenStroke.h ToolIcon.cpp ToolIcon.h
    QML_FILES PenToolbar.qml)
add_library(rm::ink ALIAS rm-ink)
target_include_directories(rm-ink PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-ink PUBLIC Qt6::Qml Qt6::Quick)
