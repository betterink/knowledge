add_executable(markdown-gallery main.cpp application.qrc)
target_link_libraries(markdown-gallery PRIVATE rm::markdown rm::media)
if(RM_TOOLKIT_BUILD_TESTS)
    add_test(NAME markdown-gallery-smoke COMMAND markdown-gallery --smoke-test)
    set_tests_properties(markdown-gallery-smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()
install(TARGETS markdown-gallery RUNTIME DESTINATION bin)
