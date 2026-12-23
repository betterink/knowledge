#pragma once
#include <QtGui/QGuiApplication>

// Opens no windows unless QT_QPA_PLATFORM names a platform.
class TestApplication : public QGuiApplication {
public:
    TestApplication(int &argc, char **argv) : QGuiApplication(headless(argc), argv) {}

private:
    // Qt reads the platform while QGuiApplication is constructed.
    static int &headless(int &argc) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            qputenv("QT_QUICK_BACKEND", "software");
        }
        return argc;
    }
};
