qt_policy(SET QTP0001 NEW)
# md4c is C.
enable_language(C)
# The library is its own static QML plugin; InkMarkdown::install imports it.
qt_add_qml_module(rm-markdown
    URI Ink.Markdown
    STATIC
    PLUGIN_TARGET rm-markdown
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Markdown
    # Where qmllint and qmlcachegen find Ink.Design.
    IMPORT_PATH ${CMAKE_CURRENT_BINARY_DIR}/../design
    SOURCES
        FootnoteMargin.cpp FootnoteMargin.h InkMarkdown.cpp InkMarkdown.h InlineDocument.cpp InlineDocument.h
        InlineLayout.cpp InlineLayout.h InlineText.cpp InlineText.h MarkdownParser.cpp MarkdownParser.h
        RangeMarks.cpp RangeMarks.h TargetCandidates.cpp TargetCandidates.h
        third_party/md4c/md4c.c third_party/md4c/md4c.h
    QML_FILES
        BlockView.qml MarkdownView.qml BlockLoader.qml InlineLabel.qml
        HeadingBlock.qml ParagraphBlock.qml ListItemBlock.qml TaskBlock.qml QuoteBlock.qml CalloutBlock.qml
        CodeBlock.qml TableBlock.qml ThematicBreakBlock.qml EmbedBlock.qml FootnoteBlock.qml UnsupportedBlock.qml)
add_library(rm::markdown ALIAS rm-markdown)
target_include_directories(rm-markdown PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-markdown PUBLIC Qt6::Gui Qt6::Qml Qt6::Quick rm::design)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME markdown-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target rm-markdown_qmllint)
    set_tests_properties(markdown-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
endif()
