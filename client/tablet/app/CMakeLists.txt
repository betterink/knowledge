add_executable(knowledge main.cpp)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)
qt_add_qml_module(knowledge
    URI KnowledgeApp
    # Where qmllint and qmlcachegen find Ink.Design.
    IMPORT_PATH ${PROJECT_BINARY_DIR}/toolkit/design
    SOURCES workspace/stores/WorkspaceStore.cpp workspace/stores/WorkspaceStore.h workspace/stores/VaultEvents.cpp
        workspace/stores/VaultEvents.h workspace/stores/VaultQueries.cpp workspace/stores/VaultQueries.h
    QML_FILES
        ui/Main.qml
        workspace/screens/WorkspaceScreen.qml workspace/screens/VaultSidebar.qml workspace/screens/FolderTree.qml
        workspace/screens/FolderView.qml)
# Lets qmllint and qmlcachegen resolve qrc:/toolkit imports.
set_property(TARGET knowledge APPEND PROPERTY _qt_generated_qrc_files ${PROJECT_SOURCE_DIR}/toolkit/interaction/components.qrc)
target_include_directories(knowledge PRIVATE workspace/stores)
target_link_libraries(knowledge PRIVATE rm::toolkit rm::api)
add_test(NAME app-smoke COMMAND knowledge --smoke-test)
set_tests_properties(app-smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
install(TARGETS knowledge RUNTIME DESTINATION bin)
add_test(NAME app-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target knowledge_qmllint)
set_tests_properties(app-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
