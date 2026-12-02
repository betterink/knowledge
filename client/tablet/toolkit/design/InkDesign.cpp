#include "InkDesign.h"
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_DesignPlugin)

void InkDesign::install(QGuiApplication &app) {
    for (const char *family : {"Geist", "GeistMono"})
        for (const char *weight : {"Regular", "Medium", "SemiBold"}) {
            const QString path = QString(":/qt/qml/Ink/Design/fonts/%1-%2.ttf").arg(family, weight);
            if (QFontDatabase::addApplicationFont(path) < 0)
                qFatal("Ink.Design: font %s did not register", qPrintable(path));
        }
    app.setFont(QFont("Geist"));
}
