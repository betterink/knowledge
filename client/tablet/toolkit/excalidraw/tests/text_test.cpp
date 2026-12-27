#include "InkDesign.h"
#include "ScenePainter.h"
#include "SceneState.h"
#include "SceneText.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, now, 7}); }

SceneState fixture() {
    QFile file(FIXTURE);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    return {parseScene(QString::fromUtf8(file.readAll())).value(), {}, {}, {}};
}

// As the scene shows it, or an element without keys.
Element find(const SceneState &state, const QString &id) {
    for (const Element &element : state.scene.visible())
        if (element.id() == id) return element;
    return {};
}

Element labelOf(const SceneState &state, const QString &shape) {
    for (const Element &element : state.scene.visible())
        if (element.containerId() == shape) return element;
    return {};
}

SceneState labelled(const QString &shape, const QString &text, const SceneState &state = fixture()) {
    return act(state, AddText{{}, text, {}, 20, 5, shape});
}

bool isNear(QPointF a, QPointF b) { return QLineF(a, b).length() < 0.01; }

QStringList textsOf(const Element &text) {
    return {text.text(), text.json["originalText"].toString(), text.json["rawText"].toString()};
}

// The columns and rows an element's paint takes up.
QRect painted(const Element &element) {
    QImage image(1000, 1000, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    paintScene(painter, {{element}, {}}, {});
    painter.end();
    QRect paint;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixelColor(x, y) != Qt::white) paint |= QRect(x, y, 1, 1);
    return paint;
}

void adding() {
    const SceneState state = act(fixture(), AddText{{600, 100}, "Hello\nwide world", {"#e03131"}, 40});
    QJsonObject json = state.scene.elements.last().json;
    const QString id = json.take("id").toString();
    check(id.size() == 8 && std::all_of(id.begin(), id.end(), [](QChar c) { return c.isLetterOrNumber(); }),
          "a text has an id Obsidian keeps");
    for (const char *key : {"seed", "versionNonce", "width"})
        check(json.take(key).toDouble() > 0, QString("a text has a %1").arg(key));
    const QJsonValue null = QJsonValue::Null;
    check(json
              == QJsonObject{{"type", "text"},
                             {"x", 600},
                             {"y", 100},
                             {"height", 100},
                             {"angle", 0},
                             {"strokeColor", "#e03131"},
                             {"backgroundColor", "transparent"},
                             {"fillStyle", "solid"},
                             {"strokeWidth", 2},
                             {"strokeStyle", "solid"},
                             {"roughness", 0},
                             {"opacity", 100},
                             {"groupIds", QJsonArray()},
                             {"frameId", null},
                             {"index", null},
                             {"roundness", null},
                             {"version", 1},
                             {"isDeleted", false},
                             {"boundElements", null},
                             {"updated", now},
                             {"created", now},
                             {"link", null},
                             {"locked", false},
                             {"text", "Hello\nwide world"},
                             {"originalText", "Hello\nwide world"},
                             {"rawText", "Hello\nwide world"},
                             {"fontSize", 40},
                             {"fontFamily", 5},
                             {"lineHeight", 1.25},
                             {"textAlign", "left"},
                             {"verticalAlign", "top"},
                             {"containerId", null},
                             {"autoResize", true},
                             {"baseFontSize", null},
                             {"labelPosition", null},
                             {"hasTextLink", false}},
          "a text has every key of an Excalidraw text");
    check(act(fixture(), AddText{{600, 100}, " \n"}) == fixture(), "a text of nothing is not added");
}

void measuring() {
    const Element text = act(fixture(), AddText{{600, 100}, "Hello\nwide world", {}, 40}).scene.elements.last();
    const QRectF box = text.box();
    const QRect paint = painted(text);
    check(box.toAlignedRect().contains(paint) && box.right() - paint.right() < 6 && paint.left() - box.left() < 6,
          "it measures what the painter needs");
    const auto height = [](int family) {
        return act(fixture(), AddText{{600, 100}, "Code", {}, 20, family}).scene.elements.last().box().height();
    };
    check(height(5) == 25 && height(3) == 24 && height(2) == 23, "a line is as high as Excalidraw makes it");
}

void framing() {
    SceneState framed = fixture();
    const QJsonObject frame{{"id", "Fram0001"}, {"type", "frame"}, {"x", 600},
                            {"y", 0},           {"width", 300},    {"height", 300}};
    framed.scene.elements.append({frame});
    framed = act(framed, AddText{{620, 20}, "Inside"});
    check(framed.scene.elements.last().frameId() == "Fram0001", "a text added inside a frame joins it");
}

void labelling() {
    const SceneState start = fixture();
    const SceneState state = labelled("Elps0001", "Core");
    const Element label = labelOf(state, "Elps0001"), shape = find(state, "Elps0001");
    check(isNear(label.box().center(), {300, 60}) && label.textAlign() == Qt::AlignHCenter
              && label.json["verticalAlign"] == "middle",
          "a label is centred in its shape");
    const QJsonArray bound{QJsonObject{{"id", "Arrw0001"}, {"type", "arrow"}},
                           QJsonObject{{"id", label.id()}, {"type", "text"}}};
    check(shape.json["boundElements"] == bound && shape.json["version"] == 13
              && shape.box() == QRectF(240, 20, 120, 80),
          "the shape names its label and keeps its size");
    const qsizetype place = state.scene.elements.indexOf(shape);
    check(state.scene.elements[place + 1].id() == label.id(), "a label lies right above its shape");
    const SceneState moved = act(act(state, Select{{300, 20}, 2}), MoveSelection{10, 50});
    check(isNear(labelOf(moved, "Elps0001").box().center(), {310, 110}), "a label follows its shape");
    check(act(moved, DeleteSelection{}).scene.visible().size() == 9, "and goes with it");
    const SceneState onArrow = labelled("Arrw0001", "reads");
    check(isNear(labelOf(onArrow, "Arrw0001").box().center(), {210, 60})
              && isNear(QRectF(onArrow.scene.elements[5].json["x"].toDouble(),
                               onArrow.scene.elements[5].json["y"].toDouble(),
                               labelOf(onArrow, "Arrw0001").box().width(), 25)
                            .center(),
                        {210, 60}),
          "a label sits halfway along its arrow");
    SceneState turned = start;
    turned.scene.elements[2].json["angle"] = 0.5;
    turned.scene.elements[2].json["groupIds"] = QJsonArray{"group"};
    const Element tilted = labelOf(labelled("Elps0001", "Core", turned), "Elps0001");
    check(tilted.angle() == 0.5 && tilted.groupId() == "group", "a label turns with its shape and joins its group");
    turned = labelled("Elps0001", "Every change goes through one reducer that never waits", turned);
    const Element grown = find(turned, "Elps0001");
    check(isNear(labelOf(turned, "Elps0001").box().center(), grown.box().center()) && grown.box().width() == 120
              && grown.box().height() > 80,
          "a turned shape grows along its own sides");
    const SceneState twice = act(state, AddText{{250, 30}, "Late", {}, 20, 5, "Elps0001"});
    const Element late = twice.scene.elements.last();
    check(late.text() == "Late" && late.containerId().isEmpty() && late.box().topLeft() == QPointF(250, 30)
              && find(twice, "Elps0001") == shape,
          "a second label for a shape stays a text of its own");
}

void wrapping() {
    const auto grown = [](const QString &shape, const QString &text) {
        const SceneState state = labelled(shape, text);
        const QRectF box = find(state, shape).box(), label = labelOf(state, shape).box();
        check(isNear(box.center(), label.center()), "a label stays centred in " + shape);
        return QSizeF((box.width() - label.width()) / 2, (box.height() - label.height()) / 2);
    };
    const QString words = "Every change goes through one reducer that never waits";
    const Element label = labelOf(labelled("Elps0001", words), "Elps0001");
    check(label.text().count('\n') > 3 && textsOf(label).mid(1) == QStringList{words, words}
              && label.text().split('\n').join(' ') == words,
          "a label breaks between words and remembers how it was typed");
    check(label.box().width() <= 120 * M_SQRT1_2 - 10 && label.box().height() == 25 * (label.text().count('\n') + 1),
          "its lines fit the width of an ellipse");
    check(labelOf(labelled("Dmnd0001", words), "Dmnd0001").box().width() <= 50, "and of a diamond");
    const SceneState ring = labelled("Elps0001", words);
    const QRectF ringBox = find(ring, "Elps0001").box(), ringLabel = labelOf(ring, "Elps0001").box();
    check(ringBox.topLeft() == QPointF(240, 20) && ringBox.width() == 120
              && std::abs(ringBox.height() - (ringLabel.height() + 10) * M_SQRT2) < 0.01,
          "an ellipse grows down just enough to hold its label");
    check(find(ring, "Arrw0001").box().bottom() > 100, "an arrow stays bound to the shape that grew");
    check(grown("Dmnd0001", "Core").height() == (80 - 25) / 2., "a label that fits changes no shape");
    SceneState narrow = fixture();
    narrow.scene.elements[3].json["type"] = "rectangle";
    narrow.scene.elements[3].json["width"] = 4;
    const SceneState letters = labelled("Dmnd0001", "WWW", narrow);
    check(labelOf(letters, "Dmnd0001").text() == "W\nW\nW" && find(letters, "Dmnd0001").box().width() > 25,
          "a shape narrower than a letter grows to hold one");
}

void saving() {
    const SceneState state = labelled("Dmnd0001", "Grüße 你好\nzweite Zeile");
    const std::optional<Scene> read = parseScene(toJson(state.scene));
    check(read == state.scene && read->bounds() == state.scene.bounds(), "texts survive a save");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    adding();
    measuring();
    framing();
    labelling();
    wrapping();
    saving();
    return failures ? 1 : 0;
}
