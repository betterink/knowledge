qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; InkMarkdown::install imports it.
qt_add_qml_module(rm-markdown
    URI Ink.Markdown
    STATIC
    PLUGIN_TARGET rm-markdown
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Markdown
    # Where qmllint and qmlcachegen find Ink.Design.
    IMPORT_PATH ${CMAKE_CURRENT_BINARY_DIR}/../design
    SOURCES InkMarkdown.cpp InkMarkdown.h InlineText.cpp InlineText.h)
add_library(rm::markdown ALIAS rm-markdown)
target_include_directories(rm-markdown PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-markdown PUBLIC Qt6::Gui Qt6::Qml Qt6::Quick rm::design)
