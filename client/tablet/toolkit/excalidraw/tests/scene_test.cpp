#include "Scene.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

QString fixture() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return QString::fromUtf8(file.readAll());
}

QJsonObject object(const QString &json) { return QJsonDocument::fromJson(json.toUtf8()).object(); }

Scene parsed(const QString &json) {
    const auto scene = parseScene(json);
    if (!scene) qFatal("not a scene: %s", qPrintable(json));
    return *scene;
}

// A scene of these elements, each given as JSON members.
Scene drawn(const QStringList &elements) {
    return parsed(QString(R"({"elements": [{%1}]})").arg(elements.join("}, {")));
}

bool near(const QRectF &a, const QRectF &b) {
    const QMarginsF off(b.left() - a.left(), b.top() - a.top(), b.right() - a.right(), b.bottom() - a.bottom());
    return std::max({std::abs(off.left()), std::abs(off.top()), std::abs(off.right()), std::abs(off.bottom())}) < 0.05;
}

void roundTrip() {
    const Scene scene = parsed(fixture());
    check(object(toJson(scene)) == object(fixture()), "a scene is written as it was read, unknown keys included");
    check(scene.elements.size() == 11, "every element is read, unknown and deleted ones included");
    check(parsed(toJson(scene)) == scene, "a written scene reads back the same");
    const QList<Element> visible = scene.visible();
    check(visible.size() == 10 && visible.first().id() == "Rect0001" && visible.last().id() == "Text0001",
          "visible elements leave out deleted ones and keep their order");
}

void rejected() {
    for (const char *text : {"", "[]", "{", "{}", R"({"elements": {}})", R"({"elements": [null]})"})
        check(!parseScene(text), QString("not a scene: %1").arg(text));
    check(parsed(R"({"elements": []})").elements.isEmpty(), "an empty drawing is a scene");
}

void accessors() {
    const Scene scene = parsed(fixture());
    const QList<Element> &elements = scene.elements;
    const auto find = [&](const char *id) {
        return *std::find_if(elements.begin(), elements.end(), [&](const Element &each) { return each.id() == id; });
    };
    const Element box = find("Rect0001"), arrow = find("Arrw0001"), ink = find("Free0001"), text = find("Text0001");
    check(box.type() == ElementType::Rectangle && box.strokeColor() == QColor("#1e1e1e") && box.strokeWidth() == 2
              && box.backgroundColor() == QColor("#a5d8ff") && box.opacity() == 1,
          "a shape's style is read");
    check(find("Dmnd0001").strokeStyle() == StrokeStyle::Dashed && find("Turn0001").opacity() == 0.5
              && find("Elps0001").backgroundColor().alpha() == 0,
          "dashes, opacity and no fill are read");
    check(arrow.points() == QList<QPointF>{{180, 60}, {240, 60}} && arrow.startArrowhead().isEmpty()
              && arrow.endArrowhead() == "triangle",
          "an arrow's points are in scene coordinates");
    check(ink.pressures() == QList<qreal>{0.1, 0.4, 0.8, 1} && ink.points().size() == 4, "pen pressure is read");
    check(text.text() == "Two lines\nof text" && text.fontSize() == 20 && text.fontFamily() == 3
              && text.textAlign() == Qt::AlignLeft && find("Labl0001").textAlign() == Qt::AlignHCenter,
          "text is read as wrapped");
    check(scene.background() == QColor(Qt::white), "the canvas colour is read");
    check(find("Imag0001").type() == ElementType::Image
              && drawn({R"("type": "magicframe")"}).elements.first().type() == ElementType::Frame
              && drawn({R"("type": "embeddable")"}).elements.first().type() == ElementType::Unknown,
          "images and frames are known, embedded pages are not");
    check(drawn({R"("strokeColor": "#11223380")"}).elements.first().strokeColor() == QColor(0x11, 0x22, 0x33, 0x80),
          "a CSS colour's alpha comes last");
    check(drawn({R"("backgroundColor": "#1238")"}).elements.first().backgroundColor() == QColor(0x11, 0x22, 0x33, 0x88)
              && !drawn({R"("type": "rectangle", "backgroundColor": "#1230")"}).elements.first().isFilled(),
          "so it does with one digit for each part");
}

void bounds() {
    const QString box = R"("type": "rectangle", "x": 10, "y": 20, "width": 100, "height": 50)";
    check(drawn({box}).bounds() == QRectF(10, 20, 100, 50), "a shape spans its box");
    check(near(drawn({box + QString(R"(, "angle": %1)").arg(M_PI / 2)}).bounds(), {35, -5, 50, 100}),
          "a quarter turn swaps a shape's sides about its centre");
    const QString turned = R"(, "x": 10, "y": 20, "width": 100, "height": 50, "angle": 0.5)";
    for (const char *type : {"rectangle", "image", "diamond"}) {
        const QString sharp = QString(R"("type": "%1")").arg(type) + turned;
        const Element round = drawn({sharp + R"(, "roundness": {"type": 2})"}).elements.first();
        check(round.box() == QRectF(10, 20, 100, 50) && near(round.bounds(), drawn({sharp}).bounds()),
              QString("%1: round corners span as much as sharp ones").arg(type));
    }
    check(near(drawn({R"("type": "ellipse", "x": 0, "y": 0, "width": 40, "height": 40, "angle": 0.7853981633974483)"})
                   .bounds(),
               {0, 0, 40, 40}),
          "a turned circle spans the same box");
    const QString points = R"(, "x": 100, "y": 100, "points": [[0, 0], [-30, 10], [20, -5]])";
    for (const char *type : {"line", "arrow", "freedraw"})
        check(drawn({QString(R"("id": "Shap0001", "type": "%1")").arg(type) + points}).bounds()
                  == QRectF(70, 95, 50, 15),
              QString("a %1 spans its points, not its origin").arg(type));
    check(near(drawn({R"("type": "line", "angle": 1.5707963267948966)" + points}).bounds(), {87.5, 77.5, 15, 50}),
          "a line turns about the centre of its points");
    const QString dot = R"("type": "freedraw", "x": 300, "y": 5, "points": [[0, 0]])";
    check(drawn({box, dot}).bounds() == QRectF(10, 5, 290, 65), "a dot counts although it has no size");
    check(drawn({box, dot + R"(, "isDeleted": true)"}).bounds() == QRectF(10, 20, 100, 50),
          "deleted elements take no room");
    check(drawn({R"("type": "frame", "x": 10, "y": 50, "width": 100, "height": 50)"}).bounds()
              == QRectF(10, 29.5, 100, 70.5),
          "a frame has room for its name");
    check(parsed(R"({"elements": []})").bounds().isNull(), "an empty drawing has no bounds");
}

} // namespace

int main() {
    roundTrip();
    rejected();
    accessors();
    bounds();
    return failures ? 1 : 0;
}
