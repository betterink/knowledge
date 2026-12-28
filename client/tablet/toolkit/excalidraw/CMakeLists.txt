qt_policy(SET QTP0001 NEW)
# The library is its own static QML plugin; QML hosts import Ink_ExcalidrawPlugin.
qt_add_qml_module(rm-excalidraw
    URI Ink.Excalidraw
    STATIC
    PLUGIN_TARGET rm-excalidraw
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Excalidraw
    DEPENDENCIES QtQuick Ink.Strokes
    # Where qmllint and qmlcachegen find toolkit modules.
    IMPORT_PATH ${CMAKE_CURRENT_BINARY_DIR}/../design ${CMAKE_CURRENT_BINARY_DIR}/../ink
    SOURCES Scene.cpp Scene.h ScenePainter.cpp ScenePainter.h SceneText.cpp SceneText.h SceneView.cpp SceneView.h
        SceneGeometry.cpp SceneGeometry.h SceneBinding.cpp SceneBinding.h SceneElbow.cpp SceneElbow.h
        SceneState.cpp SceneState.h SceneSnap.cpp SceneSnap.h SceneCrop.cpp SceneCrop.h SceneLibrary.cpp SceneLibrary.h
        SceneStore.cpp SceneStore.h SceneCanvas.cpp SceneCanvas.h SceneStrokeSurface.h ScenePinchGesture.h
    QML_FILES SceneEditor.qml Workspace.qml Panel.qml Title.qml Swatch.qml ColorGrid.qml MoreColors.qml CanvasMenu.qml
        LibraryPanel.qml)
add_library(rm::excalidraw ALIAS rm-excalidraw)
target_include_directories(rm-excalidraw PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-excalidraw PUBLIC rm::interaction rm::design Qt6::Qml Qt6::Quick)
add_dependencies(rm-excalidraw_qmltyperegistration rm-interaction)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME excalidraw-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target rm-excalidraw_qmllint)
    set_tests_properties(excalidraw-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
endif()
