#include "InkDesign.h"
#include "PenStroke.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtGui/QPainter>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlExtensionPlugin>
#include <cmath>
#include <memory>

Q_IMPORT_QML_PLUGIN(Ink_StrokesPlugin)

namespace {

using InkPen::Style, InkPen::Type;

QImage line(const Style &style, qreal pressure, int strokes = 1, const QColor &under = Qt::white) {
    QImage image(200, 100, QImage::Format_RGB32);
    image.fill(under);
    QPainter painter(&image);
    for (int stroke = 0; stroke < strokes; ++stroke)
        InkPen::draw(painter, style, {20, 50}, {180, 50}, InkPen::width(style, pressure, {1, 0}), pressure, stroke);
    return image;
}

int inked(const QImage &image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            count += image.pixelColor(x, y) != QColor(Qt::white);
    return count;
}

void styles() {
    const auto wide = [](Type type, qreal pressure, QPointF along = {1, 0}, int thickness = 2) {
        return InkPen::width({type, thickness, Qt::black}, pressure, along);
    };
    check(wide(Type::Fineliner, 0.1) == wide(Type::Fineliner, 1)
              && wide(Type::MechanicalPencil, 0.1) == wide(Type::MechanicalPencil, 1),
          "a fineliner and a mechanical pencil keep their width");
    check(wide(Type::Paintbrush, 1) > 4 * wide(Type::Paintbrush, 0.2), "a paintbrush widens with pressure");
    check(wide(Type::Calligraphy, 0.5, {1, 1}) > 2 * wide(Type::Calligraphy, 0.5, {1, -1}),
          "a calligraphy pen depends on the direction");
    for (int type = 0; type <= int(Type::Shader); ++type)
        check(wide(Type(type), 0.5, {1, 0}, 1) < wide(Type(type), 0.5)
                  && wide(Type(type), 0.5) < wide(Type(type), 0.5, {1, 0}, 3),
              QString("type %1 has three thicknesses").arg(type));
    check(InkPen::width({Type::Calligraphy, 2, Qt::black}, 0.5, {}) <= wide(Type::Calligraphy, 0.5, {1, -1}),
          "a calligraphy stroke starts no wider than its thinnest line");
    const QColor clear(255, 0, 0, 0), half(100, 0, 0, 128);
    check(inked(line({Type::Highlighter, 2, clear}, 0.5)) == 0, "a clear highlighter leaves no mark");
    const QColor mixed = line({Type::MechanicalPencil, 3, half}, 0.9).pixelColor(100, 50);
    check(std::abs(mixed.red() - 177) <= 1 && std::abs(mixed.green() - 127) <= 1,
          "a translucent pencil mixes with the paper");
    const Style pencil{Type::MechanicalPencil, 3, Qt::black};
    check(inked(line(pencil, 0.1)) < inked(line(pencil, 1)), "a mechanical pencil darkens with pressure");
    const Style shader{Type::Shader, 2, Qt::black};
    check(inked(line(shader, 0.5, 3)) > 1.5 * inked(line(shader, 0.5)), "shading adds up between strokes");
    const Style highlighter{Type::Highlighter, 2, "#f7e851"};
    check(line(highlighter, 0.5) == line(highlighter, 0.5, 4), "a highlighter does not darken where it overlaps");
    check(line(highlighter, 0.5, 1, Qt::black).pixelColor(100, 50) == QColor(Qt::black),
          "text shows through a highlighter");
}

void saving() {
    for (int type = 0; type <= int(Type::Shader); ++type) {
        const Style style{Type(type), 1 + type % 3, QColor(179, 62, 57, 128)};
        check(InkPen::toStyle(InkPen::toJson(style)) == style, QString("type %1 reads back as saved").arg(type));
    }
    check(InkPen::toJson({Type::Marker, 3, QColor(179, 62, 57, 128)})
              == QJsonObject{{"type", "Marker"}, {"thickness", 3}, {"color", "#80b33e39"}},
          "a pen is saved by its name");
    const Style standard;
    check(InkPen::toStyle({}) == standard, "a pen that was not saved is the default");
    for (const QJsonObject &bad : {QJsonObject{{"type", "Crayon"}, {"thickness", 4}, {"color", "reddish"}},
                                   QJsonObject{{"type", 2}, {"thickness", "3"}, {"color", 7}},
                                   QJsonObject{{"type", QJsonValue()}, {"thickness", 0}, {"color", ""}},
                                   QJsonObject{{"type", "marker"}, {"thickness", 2.5}}})
        check(InkPen::toStyle(bad) == standard, "malformed fields give the default");
    check(InkPen::toStyle({{"type", "Marker"}, {"thickness", 9}}) == Style{Type::Marker, 2, Qt::black},
          "a malformed field leaves the others");
}

void overlaying() {
    const Style highlighter{Type::Highlighter, 2, "#f7e851"};
    const auto overlay = [&](int strokes) {
        QImage image(200, 100, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        for (int stroke = 0; stroke < strokes; ++stroke)
            InkPen::draw(painter, highlighter, {20, 50}, {180, 50}, InkPen::width(highlighter, 0.5, {1, 0}), 0.5,
                         stroke, InkPen::Surface::Transparent);
        return image;
    };
    const auto over = [&](const QColor &under) {
        QImage image(200, 100, QImage::Format_RGB32);
        image.fill(under);
        QPainter(&image).drawImage(0, 0, overlay(1));
        return image.pixelColor(100, 50);
    };
    const auto near = [](const QColor &a, const QColor &b) {
        return std::abs(a.red() - b.red()) <= 1 && std::abs(a.green() - b.green()) <= 1
               && std::abs(a.blue() - b.blue()) <= 1;
    };
    check(qAlpha(overlay(1).pixel(100, 50)) == qRound(0.35 * 255) && qAlpha(overlay(1).pixel(100, 5)) == 0,
          "a highlight on a transparent surface is translucent");
    check(overlay(1) == overlay(4), "it does not darken where it overlaps itself");
    check(near(over(Qt::white), line(highlighter, 0.5).pixelColor(100, 50)), "over paper it looks as on paper");
    check(over(Qt::white).lightness() - over(Qt::black).lightness() > 128, "text under it stays readable");
}

void toolbar() {
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import Ink.Strokes\nPenToolbar { width: 900; height: 1200 }", {});
    const std::unique_ptr<QObject> toolbar(component.create());
    check(toolbar != nullptr, "the toolbar loads: " + component.errorString());
    if (!toolbar) return;
    const auto thickness = [&] { return toolbar->property("pen").value<QJSValue>().property("thickness").toInt(); };
    QMetaObject::invokeMethod(toolbar.get(), "change", Q_ARG(QVariant, QVariantMap({{"thickness", 3}})));
    check(thickness() == 3, "a choice changes the current pen");
    toolbar->setProperty("current", 1);
    check(thickness() == 2, "the other pen keeps its own choices");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    styles();
    saving();
    overlaying();
    toolbar();
    return failures ? 1 : 0;
}
