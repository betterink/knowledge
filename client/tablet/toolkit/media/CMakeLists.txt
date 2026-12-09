qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_MediaPlugin.
qt_add_qml_module(rm-media
    URI Ink.Media
    STATIC
    PLUGIN_TARGET rm-media
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Media
    # Where qmllint and qmlcachegen find Ink.Design.
    IMPORT_PATH ${CMAKE_CURRENT_BINARY_DIR}/../design
    SOURCES MediaProvider.cpp MediaProvider.h MediaStatus.cpp MediaStatus.h
    QML_FILES MediaFrame.qml)
add_library(rm::media ALIAS rm-media)
target_include_directories(rm-media PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-media PUBLIC rm::network rm::storage rm::design Qt6::Quick)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME media-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target rm-media_qmllint)
    set_tests_properties(media-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
endif()
