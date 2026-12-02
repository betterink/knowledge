qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_QueryPlugin.
qt_add_qml_module(rm-query
    URI Ink.Query
    STATIC
    PLUGIN_TARGET rm-query
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Query
    SOURCES QueryClient.cpp QueryClient.h)
add_library(rm::query ALIAS rm-query)
target_include_directories(rm-query PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-query PUBLIC rm::network rm::storage Qt6::Qml)
