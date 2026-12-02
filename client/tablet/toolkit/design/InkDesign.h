#pragma once
#include <QtGui/QGuiApplication>

namespace InkDesign {
// Registers the Ink.Design QML module and its fonts, and makes Geist the default font. Call before loading QML.
void install(QGuiApplication &app);
} // namespace InkDesign
