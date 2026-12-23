add_executable(workspace-store-test workspace_store_test.cpp ../workspace/stores/WorkspaceStore.cpp
               ../workspace/stores/WorkspaceStore.h ../workspace/stores/VaultEvents.cpp ../workspace/stores/VaultEvents.h
               ../workspace/stores/VaultQueries.cpp ../workspace/stores/VaultQueries.h)
target_include_directories(workspace-store-test PRIVATE ../workspace/stores)
target_link_libraries(workspace-store-test PRIVATE rm::query rm::markdown rm::api rm::testing Qt6::Qml)
target_compile_definitions(workspace-store-test PRIVATE FIXTURE="${PROJECT_SOURCE_DIR}/api/tests/workspace.json")
add_test(NAME workspace-store COMMAND workspace-store-test)

add_executable(vault-events-test vault_events_test.cpp ../workspace/stores/VaultEvents.cpp
               ../workspace/stores/VaultEvents.h)
target_include_directories(vault-events-test PRIVATE ../workspace/stores)
target_link_libraries(vault-events-test PRIVATE rm::network rm::api rm::testing)
add_test(NAME vault-events COMMAND vault-events-test)

add_executable(workarea-state-test workarea_state_test.cpp ../workarea/WorkareaState.cpp ../workarea/WorkareaState.h)
target_include_directories(workarea-state-test PRIVATE ../workarea)
target_link_libraries(workarea-state-test PRIVATE rm::testing Qt6::Qml)
add_test(NAME workarea-state COMMAND workarea-state-test)

add_executable(navigation-history-test navigation_history_test.cpp ../ui/NavigationHistory.cpp ../ui/NavigationHistory.h)
target_include_directories(navigation-history-test PRIVATE ../ui)
target_link_libraries(navigation-history-test PRIVATE rm::testing Qt6::Qml)
add_test(NAME navigation-history COMMAND navigation-history-test)

add_executable(page-screen-test page_screen_test.cpp)
target_link_libraries(page-screen-test PRIVATE knowledge-app rm::testing)
add_test(NAME page-screen COMMAND page-screen-test)
set_tests_properties(page-screen PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

add_executable(ink-geometry-test ink_geometry_test.cpp ../page/InkGeometry.cpp ../page/InkGeometry.h)
target_include_directories(ink-geometry-test PRIVATE ../page)
target_link_libraries(ink-geometry-test PRIVATE rm::ink rm::testing Qt6::Core)
add_test(NAME ink-geometry COMMAND ink-geometry-test)

add_executable(vault-queries-test vault_queries_test.cpp ../workspace/stores/VaultEvents.cpp
               ../workspace/stores/VaultEvents.h ../workspace/stores/VaultQueries.cpp ../workspace/stores/VaultQueries.h)
target_include_directories(vault-queries-test PRIVATE ../workspace/stores)
target_link_libraries(vault-queries-test PRIVATE rm::query rm::markdown rm::api rm::testing)
add_test(NAME vault-queries COMMAND vault-queries-test)

add_executable(conflict-store-test conflict_store_test.cpp ../workspace/stores/ConflictStore.cpp
               ../workspace/stores/ConflictStore.h ../workspace/stores/VaultEvents.cpp ../workspace/stores/VaultEvents.h
               ../workspace/stores/VaultQueries.cpp ../workspace/stores/VaultQueries.h)
target_include_directories(conflict-store-test PRIVATE ../workspace/stores)
target_link_libraries(conflict-store-test PRIVATE rm::query rm::markdown rm::api rm::testing Qt6::Qml)
add_test(NAME conflict-store COMMAND conflict-store-test)

add_executable(conflict-review-test conflict_review_test.cpp)
target_link_libraries(conflict-review-test PRIVATE knowledge-app rm::testing)
add_test(NAME conflict-review COMMAND conflict-review-test)
set_tests_properties(conflict-review PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
