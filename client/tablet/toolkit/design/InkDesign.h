#pragma once
#include <QtGui/QGuiApplication>

namespace InkDesign {
// Registers the Ink.Design QML module and its fonts, sets the default font and stops carets from blinking.
// Call before loading QML.
void install(QGuiApplication &app);
} // namespace InkDesign
