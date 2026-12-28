add_executable(workspace-store-test workspace_store_test.cpp ../workspace/stores/WorkspaceStore.cpp
               ../workspace/stores/WorkspaceStore.h ../workspace/stores/VaultMedia.cpp ../workspace/stores/VaultMedia.h
               ../workspace/stores/VaultEvents.cpp ../workspace/stores/VaultEvents.h
               ../workspace/stores/VaultQueries.cpp ../workspace/stores/VaultQueries.h ../storage/InstanceCache.cpp
               ../storage/InstanceCache.h)
target_include_directories(workspace-store-test PRIVATE ../workspace/stores ../storage)
target_link_libraries(workspace-store-test PRIVATE rm::query rm::markdown rm::media rm::api rm::testing Qt6::Qml)
target_compile_definitions(workspace-store-test PRIVATE FIXTURE="${PROJECT_SOURCE_DIR}/api/tests/workspace.json")
add_test(NAME workspace-store COMMAND workspace-store-test)

add_executable(vault-events-test vault_events_test.cpp ../workspace/stores/VaultEvents.cpp
               ../workspace/stores/VaultEvents.h)
target_include_directories(vault-events-test PRIVATE ../workspace/stores)
target_link_libraries(vault-events-test PRIVATE rm::network rm::api rm::testing)
add_test(NAME vault-events COMMAND vault-events-test)

add_executable(workarea-state-test workarea_state_test.cpp ../workarea/WorkareaState.cpp ../workarea/WorkareaState.h)
target_include_directories(workarea-state-test PRIVATE ../workarea)
target_link_libraries(workarea-state-test PRIVATE rm::ink rm::testing Qt6::Qml)
add_test(NAME workarea-state COMMAND workarea-state-test)

add_executable(navigation-history-test navigation_history_test.cpp ../ui/NavigationHistory.cpp ../ui/NavigationHistory.h)
target_include_directories(navigation-history-test PRIVATE ../ui)
target_link_libraries(navigation-history-test PRIVATE rm::testing Qt6::Qml)
add_test(NAME navigation-history COMMAND navigation-history-test)

add_executable(page-screen-test page_screen_test.cpp ../../toolkit/display/tests/DisplayTestBackend.h)
target_include_directories(page-screen-test PRIVATE ../../toolkit/display/tests)
target_link_libraries(page-screen-test PRIVATE knowledge-app rm::testing)
target_compile_definitions(page-screen-test PRIVATE CORPUS="${PROJECT_SOURCE_DIR}/../../dataset/recognition")
add_test(NAME page-screen COMMAND page-screen-test)

add_executable(ink-geometry-test ink_geometry_test.cpp ../page/InkGeometry.cpp ../page/InkGeometry.h)
target_include_directories(ink-geometry-test PRIVATE ../page)
target_link_libraries(ink-geometry-test PRIVATE rm::ink rm::testing Qt6::Core)
target_compile_definitions(ink-geometry-test PRIVATE CORPUS="${PROJECT_SOURCE_DIR}/../../dataset/recognition")
add_test(NAME ink-geometry COMMAND ink-geometry-test)

add_executable(ink-crops-test ink_crops_test.cpp ../page/InkCrops.cpp ../page/InkCrops.h)
target_include_directories(ink-crops-test PRIVATE ../page)
target_link_libraries(ink-crops-test PRIVATE rm::ink rm::api rm::testing Qt6::Gui)
add_test(NAME ink-crops COMMAND ink-crops-test)

add_executable(vault-queries-test vault_queries_test.cpp ../workspace/stores/VaultEvents.cpp
               ../workspace/stores/VaultEvents.h ../workspace/stores/VaultQueries.cpp ../workspace/stores/VaultQueries.h
               ../storage/AppSchema.cpp ../storage/AppSchema.h)
target_include_directories(vault-queries-test PRIVATE ../workspace/stores ../storage)
target_link_libraries(vault-queries-test PRIVATE rm::query rm::markdown rm::api rm::testing)
add_test(NAME vault-queries COMMAND vault-queries-test)

add_executable(conflict-store-test conflict_store_test.cpp ../workspace/stores/ConflictStore.cpp
               ../workspace/stores/ConflictStore.h ../storage/InstanceCache.cpp ../storage/InstanceCache.h)
target_include_directories(conflict-store-test PRIVATE ../workspace/stores ../storage)
target_link_libraries(conflict-store-test PRIVATE rm::query rm::api rm::testing Qt6::Qml)
add_test(NAME conflict-store COMMAND conflict-store-test)

add_executable(drawing-store-test drawing_store_test.cpp)
target_link_libraries(drawing-store-test PRIVATE knowledge-app rm::testing)
add_test(NAME drawing-store COMMAND drawing-store-test)

add_executable(library-store-test library_store_test.cpp)
target_link_libraries(library-store-test PRIVATE knowledge-app rm::testing)
add_test(NAME library-store COMMAND library-store-test)

add_executable(drawing-images-test drawing_images_test.cpp)
target_link_libraries(drawing-images-test PRIVATE knowledge-app rm::testing)
add_test(NAME drawing-images COMMAND drawing-images-test)

add_executable(deleted-drawings-test deleted_drawings_test.cpp)
target_link_libraries(deleted-drawings-test PRIVATE knowledge-app rm::testing)
add_test(NAME deleted-drawings COMMAND deleted-drawings-test)

add_executable(conflict-review-test conflict_review_test.cpp)
target_link_libraries(conflict-review-test PRIVATE knowledge-app rm::testing)
add_test(NAME conflict-review COMMAND conflict-review-test)

add_executable(connection-store-test connection_store_test.cpp)
target_link_libraries(connection-store-test PRIVATE knowledge-app rm::testing)
add_test(NAME connection-store COMMAND connection-store-test)

add_executable(pairing-store-test pairing_store_test.cpp)
target_link_libraries(pairing-store-test PRIVATE knowledge-app rm::testing)
target_compile_definitions(pairing-store-test PRIVATE NETWORK_FIXTURES="${PROJECT_SOURCE_DIR}/toolkit/network/tests")
add_test(NAME pairing-store COMMAND pairing-store-test)

add_executable(pairing-screen-test pairing_screen_test.cpp)
target_link_libraries(pairing-screen-test PRIVATE knowledge-app rm::testing)
target_compile_definitions(pairing-screen-test PRIVATE NETWORK_FIXTURES="${PROJECT_SOURCE_DIR}/toolkit/network/tests")
add_test(NAME pairing-screen COMMAND pairing-screen-test)

add_executable(instance-cache-test instance_cache_test.cpp)
target_link_libraries(instance-cache-test PRIVATE knowledge-app rm::testing)
add_test(NAME instance-cache COMMAND instance-cache-test)

add_executable(changes-tab-test changes_tab_test.cpp)
target_link_libraries(changes-tab-test PRIVATE knowledge-app rm::testing)
add_test(NAME changes-tab COMMAND changes-tab-test)

add_executable(file-ink-states-test file_ink_states_test.cpp)
target_link_libraries(file-ink-states-test PRIVATE knowledge-app rm::testing)
add_test(NAME file-ink-states COMMAND file-ink-states-test)

add_executable(conversion-request-test conversion_request_test.cpp)
target_link_libraries(conversion-request-test PRIVATE knowledge-app rm::testing)
add_test(NAME conversion-request COMMAND conversion-request-test)

add_executable(conversion-outbox-test conversion_outbox_test.cpp)
target_link_libraries(conversion-outbox-test PRIVATE knowledge-app rm::testing)
add_test(NAME conversion-outbox COMMAND conversion-outbox-test)

add_executable(conversion-results-test conversion_results_test.cpp)
target_link_libraries(conversion-results-test PRIVATE knowledge-app rm::testing)
add_test(NAME conversion-results COMMAND conversion-results-test)
