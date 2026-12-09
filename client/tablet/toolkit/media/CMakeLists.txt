qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_MediaPlugin.
qt_add_qml_module(rm-media
    URI Ink.Media
    STATIC
    PLUGIN_TARGET rm-media
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Media
    SOURCES MediaProvider.cpp MediaProvider.h MediaStatus.cpp MediaStatus.h)
add_library(rm::media ALIAS rm-media)
target_include_directories(rm-media PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-media PUBLIC rm::network rm::storage Qt6::Quick)
