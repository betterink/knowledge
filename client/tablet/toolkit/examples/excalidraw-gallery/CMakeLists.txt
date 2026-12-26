add_executable(excalidraw-gallery main.cpp application.qrc)
target_link_libraries(excalidraw-gallery PRIVATE rm::excalidraw)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME excalidraw-gallery-smoke COMMAND excalidraw-gallery --smoke-test)
    set_tests_properties(excalidraw-gallery-smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()
