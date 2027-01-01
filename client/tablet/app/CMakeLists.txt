qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
set_source_files_properties(page/InkClipboard.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The app's types and screens are a static QML plugin, so tests can load them; main.cpp imports KnowledgeAppPlugin.
qt_add_qml_module(knowledge-app
    URI KnowledgeApp
    STATIC
    PLUGIN_TARGET knowledge-app
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/KnowledgeApp
    DEPENDENCIES QtQuick Ink.Strokes Ink.Query Ink.Excalidraw
    # Where qmllint and qmlcachegen find toolkit modules.
    IMPORT_PATH ${PROJECT_BINARY_DIR}/toolkit/design ${PROJECT_BINARY_DIR}/toolkit/markdown
        ${PROJECT_BINARY_DIR}/toolkit/query ${PROJECT_BINARY_DIR}/toolkit/ink
        ${PROJECT_BINARY_DIR}/toolkit/excalidraw
    SOURCES workspace/stores/WorkspaceStore.cpp workspace/stores/WorkspaceStore.h
        workspace/stores/VaultEvents.cpp workspace/stores/VaultEvents.h
        workspace/stores/VaultQueries.cpp workspace/stores/VaultQueries.h
        workspace/stores/ConflictStore.cpp workspace/stores/ConflictStore.h
        workspace/stores/DrawingStore.cpp workspace/stores/DrawingStore.h
        workspace/stores/LibraryStore.cpp workspace/stores/LibraryStore.h
        workspace/stores/SaveError.h
        workspace/stores/VaultMedia.cpp workspace/stores/VaultMedia.h
        workarea/WorkareaState.cpp workarea/WorkareaState.h ui/NavigationHistory.cpp ui/NavigationHistory.h
        ui/PageOrientation.h ui/PageDisplay.h
        page/PagePicture.cpp page/PagePicture.h page/PageDrawings.cpp page/PageDrawings.h
        page/DrawingPictures.cpp page/DrawingPictures.h
        page/PageStrokeSurface.h page/PageDoubleTapGesture.h page/FileInkStates.cpp page/FileInkStates.h page/Uuid.h
        page/InkGeometry.cpp page/InkGeometry.h page/InkCrops.cpp page/InkCrops.h
        page/PageInkCanvas.cpp page/PageInkCanvas.h page/PageEvidence.cpp page/PageEvidence.h
        connection/ConnectionStore.cpp connection/ConnectionStore.h connection/PairingStore.cpp
        connection/PairingStore.h storage/AppSchema.cpp storage/AppSchema.h
        storage/InstanceCache.cpp storage/InstanceCache.h
        conversion/ConversionRequest.cpp conversion/ConversionRequest.h
        conversion/ConversionOutbox.cpp conversion/ConversionOutbox.h
        conversion/ConversionResults.cpp conversion/ConversionResults.h
        conversion/PageConversion.cpp conversion/PageConversion.h storage/InkDatabase.cpp storage/InkDatabase.h
    QML_FILES
        ui/Main.qml workspace/screens/WorkspaceScreen.qml workspace/screens/VaultSidebar.qml
        workspace/screens/FolderTree.qml workspace/screens/FolderView.qml
        workspace/screens/DeletedDrawings.qml page/PageScreen.qml page/BaseBlock.qml
        page/PageEmbed.qml page/DrawingBlock.qml page/EditMenu.qml page/ImagePicker.qml page/PageInk.qml page/SelectionBar.qml page/InkClipboard.qml page/blocks.js workarea/WorkareaScreen.qml workarea/ContextPanel.qml workarea/ChangesList.qml
        workarea/ConflictReview.qml ui/PairingWindow.qml connection/PairingScreen.qml connection/KeyPad.qml)
# Lets qmllint and qmlcachegen resolve qrc:/toolkit imports.
set_property(TARGET knowledge-app APPEND PROPERTY _qt_generated_qrc_files
    ${PROJECT_SOURCE_DIR}/toolkit/interaction/components.qrc)
target_include_directories(knowledge-app PUBLIC workspace/stores workarea page ui connection storage
    conversion)
find_package(Qt6 6.8 REQUIRED COMPONENTS QuickPrivate)
target_link_libraries(knowledge-app PUBLIC rm::toolkit rm::api)
target_link_libraries(knowledge-app PRIVATE Qt6::QuickPrivate)
add_dependencies(knowledge-app_qmltyperegistration rm-interaction rm-display)
add_executable(knowledge main.cpp)
target_link_libraries(knowledge PRIVATE knowledge-app)
if(THEATRE_DIR)
    target_link_libraries(knowledge PRIVATE rm::theatre)
    target_compile_definitions(knowledge PRIVATE KNOWLEDGE_THEATRE)
endif()
add_test(NAME app-smoke COMMAND knowledge --smoke-test)
add_test(NAME app-smoke-paired COMMAND knowledge --smoke-test --connection ${CMAKE_CURRENT_SOURCE_DIR}/tests/unreachable.json)
set_tests_properties(app-smoke app-smoke-paired PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
install(TARGETS knowledge RUNTIME DESTINATION bin)
add_test(NAME app-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target knowledge-app_qmllint)
set_tests_properties(app-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
