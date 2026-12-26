qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_ExcalidrawPlugin.
qt_add_qml_module(rm-excalidraw
    URI Ink.Excalidraw
    STATIC
    PLUGIN_TARGET rm-excalidraw
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Excalidraw
    SOURCES Scene.cpp Scene.h ScenePainter.cpp ScenePainter.h SceneView.cpp SceneView.h
        SceneGeometry.cpp SceneGeometry.h SceneState.cpp SceneState.h
        SceneStore.cpp SceneStore.h)
add_library(rm::excalidraw ALIAS rm-excalidraw)
target_include_directories(rm-excalidraw PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-excalidraw PUBLIC Qt6::Qml Qt6::Quick)
