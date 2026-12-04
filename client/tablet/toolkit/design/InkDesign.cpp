#include "InkDesign.h"
#include <QtGui/QFont>
#include <QtGui/QFontDatabase>
#include <QtQml/QQmlExtensionPlugin>

Q_IMPORT_QML_PLUGIN(Ink_DesignPlugin)

void InkDesign::install(QGuiApplication &app) {
    for (const char *face : {"OpenMono-Regular", "OpenMono-Medium", "OpenMono-SemiBold", "SourceSerif4-Regular",
                             "SourceSerif4-Semibold", "SourceSerif4-It", "SourceSerif4-Bold", "SourceSerif4-BoldIt"}) {
        const QString path = QString(":/qt/qml/Ink/Design/fonts/%1.ttf").arg(face);
        if (QFontDatabase::addApplicationFont(path) < 0)
            qFatal("Ink.Design: font %s did not register", qPrintable(path));
    }
    app.setFont(QFont("OpenMono"));
}
