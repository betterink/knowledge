qt_policy(SET QTP0001 NEW)
add_executable(state-counter main.cpp)
qt_add_qml_module(state-counter
    URI StateCounter
    SOURCES Counter.h
    QML_FILES Main.qml)
target_link_libraries(state-counter PRIVATE rm::state)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME state-counter-smoke COMMAND state-counter)
endif()
