qt_policy(SET QTP0001 NEW)
set_source_files_properties(Tokens.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# The library is its own static QML plugin; InkDesign::install imports it.
qt_add_qml_module(rm-design
    URI Ink.Design
    STATIC
    PLUGIN_TARGET rm-design
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Ink/Design
    SOURCES InkDesign.cpp InkDesign.h
    QML_FILES
        Tokens.qml InkText.qml VectorPath.qml Icon.qml lucide.js Rule.qml LocationMark.qml RegistrationTick.qml
        Button.qml IconButton.qml SegmentedControl.qml SectionHeading.qml Breadcrumb.qml
        Menu.qml Dialog.qml Toast.qml OverflowCue.qml Keyboard.qml TextEntry.qml
    RESOURCES
        fonts/OpenMono-Regular.ttf fonts/OpenMono-Medium.ttf fonts/OpenMono-SemiBold.ttf
        fonts/OpenMono-OFL.txt
        fonts/Geist-Regular.ttf fonts/Geist-SemiBold.ttf fonts/Geist-Italic.ttf
        fonts/Geist-Bold.ttf fonts/Geist-BoldItalic.ttf fonts/OFL.txt
        fonts/Excalifont-Regular.ttf fonts/Excalifont-OFL.txt)
add_library(rm::design ALIAS rm-design)
target_include_directories(rm-design PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(rm-design PUBLIC Qt6::Gui Qt6::Qml Qt6::Quick)
if(RM_TOOLKIT_BUILD_TESTS)
    add_subdirectory(tests)
    add_test(NAME design-qmllint COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target rm-design_qmllint)
    set_tests_properties(design-qmllint PROPERTIES FAIL_REGULAR_EXPRESSION "Warning: ")
endif()
