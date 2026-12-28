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
#include <tuple>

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
    return act(state, AddText{{}, text, {}, shape});
}

bool isNear(QPointF a, QPointF b) { return QLineF(a, b).length() < 0.01; }

QStringList textsOf(const Element &text) {
    return {text.text(), text.json["originalText"].toString(), text.json["rawText"].toString()};
}

const Style red{"#e03131", "transparent", 2, "solid", "solid", 40};

QImage pixels(const Element &element) {
    QImage image(1000, 1000, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    paintScene(painter, {{element}, {}}, {});
    painter.end();
    return image;
}

// The columns and rows an element's paint takes up.
QRect painted(const Element &element) {
    const QImage image = pixels(element);
    QRect paint;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixelColor(x, y) != Qt::white) paint |= QRect(x, y, 1, 1);
    return paint;
}

void adding() {
    const SceneState state = act(fixture(), AddText{{600, 100}, "Hello\nwide world", red});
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
    const Element text = act(fixture(), AddText{{600, 100}, "Hello\nwide world", red}).scene.elements.last();
    const QRectF box = text.box();
    const QRect paint = painted(text);
    check(box.toAlignedRect().contains(paint) && box.right() - paint.right() < 6 && paint.left() - box.left() < 6,
          "it measures what the painter needs");
    const auto height = [](int family) {
        Style style;
        style.fontFamily = family;
        return act(fixture(), AddText{{600, 100}, "Code", style}).scene.elements.last().box().height();
    };
    check(height(5) == 25 && height(3) == 24 && height(2) == 23, "a line is as high as Excalidraw makes it");
}

void typefaces() {
    const auto written = [](int family, const QString &words) {
        Style style{"#1e1e1e", "transparent", 1, "solid", "solid", 100};
        style.fontFamily = family;
        return act(fixture(), AddText{{100, 100}, words, style}).scene.elements.last();
    };
    const auto look = [&](int family) {
        Element text = written(family, "Hand");
        text.json["lineHeight"] = 1.25;
        return std::pair(text.box().width(), pixels(text));
    };
    const auto handDrawn = look(5), normal = look(6), code = look(8), heading = look(7);
    check(handDrawn.second != normal.second && handDrawn.second != code.second && normal.second != code.second,
          "hand-drawn, normal and code texts look different");
    check(heading.second != normal.second && heading.first > normal.first,
          "a heading font is heavier than a normal one");
    check(look(1) == handDrawn && look(2) == normal && look(9) == normal && look(3) == code,
          "fonts of one kind look alike");
    for (const int family : {5, 6, 7, 8})
        for (const char *words : {"fjord", "jiff", "JET /", "Wolf", "Ångström", "ďaľ"}) {
            const Element text = written(family, words);
            check(paintedBounds(text).toAlignedRect().contains(painted(text)),
                  QString("%1 in font %2 paints inside its painted bounds").arg(words).arg(family));
        }
}

// Sizes and ink are those of Excalidraw 0.18.1.
void handwriting() {
    const auto written = [](const QString &words, int size) {
        Style style;
        style.fontSize = size;
        style.fontFamily = 5;
        return act(fixture(), AddText{{100, 100}, words, style}).scene.elements.last();
    };
    const QList<std::pair<QString, QSizeF>> sizes{{"Hello\nwide world", {100.28, 50}},
                                                  {"AVAToTeWaYo.,LT", {174.04, 25}},
                                                  {"fi fl ffi office", {131.96, 25}},
                                                  {"Ελληνικά и русский", {180.82, 25}}};
    for (const auto &[words, size] : sizes) {
        const QSizeF box = written(words, 20).box().size();
        check(std::abs(box.width() - size.width()) < 0.05 && box.height() == size.height(),
              QString("%1 is as large as in Excalidraw, not %2 wide").arg(words).arg(box.width()));
    }
    const QList<std::tuple<QString, int, QRect>> inks{{"H", 200, {QPoint(108, 146), QPoint(205, 293)}},
                                                      {"Hand", 100, {QPoint(104, 108), QPoint(324, 196)}},
                                                      {"Ågjď", 100, {QPoint(100, 79), QPoint(328, 225)}}};
    for (const auto &[words, size, ink] : inks) {
        const QRect paint = painted(written(words, size));
        check(ink.adjusted(-1, -1, 1, 1).contains(paint) && paint.contains(ink.adjusted(1, 1, -1, -1)),
              QString("%1 is painted where Excalidraw paints it, not in %2, %3 to %4, %5")
                  .arg(words)
                  .arg(paint.left())
                  .arg(paint.top())
                  .arg(paint.right())
                  .arg(paint.bottom()));
    }
}

void substituting() {
    check(textWidth("→←≥", textFont(5)) == textWidth("→←≥", textFont(6)),
          "characters that the handwriting lacks come from the app's own font");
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
    const SceneState twice = act(state, AddText{{250, 30}, "Late", {}, "Elps0001"});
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
    check(label.text() == "Every\nchange\ngoes\nthroug\nh one\nreducer\nthat\nnever\nwaits"
              && textsOf(label).mid(1) == QStringList{words, words},
          "a label breaks where Excalidraw 0.18.1 breaks it and remembers how it was typed");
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
    const auto fitted = [](const QString &type, qreal width, qreal size = 20) {
        SceneState state = fixture();
        state.scene.elements[2].json["type"] = type;
        state.scene.elements[2].json["width"] = width;
        Style style;
        style.fontSize = size;
        state = act(state, AddText{{}, "through", style, "Elps0001"});
        const bool isKept = std::abs(find(state, "Elps0001").box().width() - width) < 0.01;
        return isKept ? labelOf(state, "Elps0001").text() : "a wider shape";
    };
    // The word is 76.04 wide at size 20.
    check(fitted("ellipse", 121.7) == "throug\nh" && fitted("ellipse", 122.4) == "through",
          "the room in an ellipse is rounded as in Excalidraw 0.18.1");
    check(fitted("ellipse", 122.4, 20.2) == "through", "which a line may fill without widening it");
    check(fitted("diamond", 172.9) == "throug\nh" && fitted("diamond", 173.2) == "through",
          "and so is the room in a diamond");
    SceneState narrow = fixture();
    narrow.scene.elements[3].json["type"] = "rectangle";
    narrow.scene.elements[3].json["width"] = 4;
    const SceneState letters = labelled("Dmnd0001", "WWW", narrow);
    check(labelOf(letters, "Dmnd0001").text() == "W\nW\nW" && find(letters, "Dmnd0001").box().width() > 25,
          "a shape narrower than a letter grows to hold one");
}

void placing() {
    SceneState turned = fixture();
    turned.scene.elements[2].json["type"] = "rectangle";
    turned.scene.elements[2].json["angle"] = M_PI_2;
    turned = labelled("Elps0001", "Core", turned);
    turned.scene.elements[3].json["verticalAlign"] = "bottom";
    turned = act(turned, SetText{turned.scene.elements[3].id(), "Core API"});
    check(isNear(labelOf(turned, "Elps0001").box().center(), {277.5, 60}),
          "a label at the bottom of a turned shape stays there");
    SceneState own = act(fixture(), AddText{{600, 300}, "Two", {}});
    Element &text = own.scene.elements.last();
    text.json["angle"] = 0.5;
    const auto corner = [](const Element &each) { return each.rotation().map(each.box().topLeft()); };
    const Element longer = act(own, SetText{text.id(), "Two lines\nof text"}).scene.elements.last();
    check(longer.box().width() > text.box().width() && longer.box().height() == 50
              && isNear(corner(longer), corner(text)),
          "a turned text stays where it starts");
}

void changing() {
    const SceneState start = fixture();
    const SceneState changed = act(start, SetText{"Labl0001", "Vault index"});
    const Element label = find(changed, "Labl0001");
    check(textsOf(label) == QStringList{"Vault index", "Vault index", "Vault index"} && label.json["version"] == 13
              && label.json["updated"].toInteger() == now,
          "changed words reach every key that holds them");
    check(isNear(label.box().center(), {100, 60}) && label.box().width() > 60, "a changed label stays centred");
    check(find(changed, "Rect0001") == find(start, "Rect0001"), "a shape with room is left alone");
    check(changed.undo.size() == 1 && act(changed, Undo{}).scene.visible().size() == 10
              && find(act(changed, Undo{}), "Labl0001").text() == "Vault"
              && find(act(act(changed, Undo{}), Redo{}), "Labl0001").text() == "Vault index",
          "a change is one step to undo and redo");
    check(act(start, SetText{"Labl0001", "Vault"}) == start && act(start, SetText{"Gone0001", "Vault"}) == start,
          "the same words, or a text that is gone, are no edit");
    const Element fixed = find(act(start, SetText{"Text0001", "Three lines of text here"}), "Text0001");
    check(fixed.box().topLeft() == QPointF(240, 240) && fixed.box().width() == 200 && fixed.text().contains('\n')
              && fixed.json["originalText"] == "Three lines of text here",
          "a text of a fixed width breaks there");
    SceneState aligned = act(start, AddText{{600, 100}, "Right"});
    Element &text = aligned.scene.elements.last();
    text.json["textAlign"] = "right";
    text.json["rawText"] = "[[Right]]";
    const Element longer = find(act(aligned, SetText{text.id(), "Further right"}), text.id());
    check(std::abs(longer.box().right() - text.box().right()) < 0.01 && longer.box().width() > text.box().width(),
          "a text aligned right keeps its right edge");
    check(text.typedText() == "[[Right]]" && act(aligned, SetText{text.id(), "[[Right]]"}) == aligned,
          "a link that stays as typed is no edit");
}

void resizing() {
    SceneState start = labelled("Elps0001", "Every change goes through one reducer");
    start.selection = {"Elps0001", labelOf(start, "Elps0001").id()};
    const SceneState large = act(start, SetStyle{{{"fontSize", 36}}});
    const Element label = labelOf(large, "Elps0001"), shape = find(large, "Elps0001");
    check(label.fontSize() == 36 && label.typedText() == "Every change goes through one reducer"
              && qRound(label.box().height()) == 45 * (label.text().count('\n') + 1)
              && label.text().count('\n') > labelOf(start, "Elps0001").text().count('\n'),
          "larger words break again");
    check(shape.box().height() > find(start, "Elps0001").box().height()
              && isNear(shape.box().center(), label.box().center()) && !shape.json.contains("fontSize"),
          "their shape grows around them and takes no size");
    check(large.undo.size() == start.undo.size() + 1 && act(large, SetStyle{{{"fontSize", 36}}}) == large,
          "a size is one step, and the same size none");
    SceneState linked = act(fixture(), AddText{{600, 100}, "Page"});
    Element &link = linked.scene.elements.last();
    link.json["rawText"] = "[[Page]]";
    linked.selection = {link.id()};
    const Element grown = act(linked, SetStyle{{{"fontSize", 28}}}).scene.elements.last();
    check(textsOf(grown) == QStringList{"Page", "Page", "[[Page]]"} && grown.box().height() == 35
              && grown.box().topLeft() == QPointF(600, 100),
          "a link stays a link in another size");
}

void aligning() {
    const auto added = [](int family, const QString &align) {
        Style style = red;
        style.fontFamily = family;
        style.textAlign = align;
        return act(fixture(), AddText{{600, 100}, "Hello\nwide world", style}).scene.elements.last();
    };
    const Element code = added(8, "center"), left = added(8, "left"), right = added(8, "right");
    check(code.json["fontFamily"] == 8 && code.json["textAlign"] == "center" && code.lineHeight() == 1.25,
          "a new text has the font and alignment chosen");
    check(isNear(code.box().center(), {600, 150}) && isNear(left.box().topLeft(), {600, 100})
              && isNear(right.box().topRight(), {600, 100}),
          "it is centred on its place, or starts or ends there");
    check(left.box().width() > added(5, "left").box().width(), "each font measures as wide as it is");
    const auto ragged = [](const Element &text) {
        Element first = text;
        first.json["text"] = "Hello\n";
        const QRect line = painted(first);
        return std::pair(qRound(line.left() - text.box().left()), qRound(text.box().right() - line.right()));
    };
    check(ragged(left).first < 8 && ragged(left).second > 80 && ragged(right).first > 80 && ragged(right).second < 8
              && std::abs(ragged(code).first - ragged(code).second) < 8,
          "its lines are painted where they are aligned");
}

void restyling() {
    SceneState start = act(fixture(), AddText{{600, 100}, "Hello\nwide world"});
    const QString id = start.scene.elements.last().id();
    start.selection = {id};
    const Element plain = find(start, id);
    const SceneState changed = act(start, SetStyle{{{"fontFamily", 3}, {"textAlign", "right"}}});
    const Element code = find(changed, id);
    check(code.fontFamily() == 3 && code.lineHeight() == 1.2 && code.box().height() == 48
              && code.box().width() > plain.box().width(),
          "another font is measured, with the line height Excalidraw gives it");
    check(std::abs(code.box().right() - plain.box().right()) < 0.01, "it grows away from where it is aligned");
    check(changed.undo.size() == start.undo.size() + 1 && find(act(changed, Undo{}), id).box() == plain.box()
              && find(act(act(changed, Undo{}), Redo{}), id).box() == code.box()
              && parseScene(toJson(changed.scene)) == changed.scene,
          "both are one step, and survive a save");
    const SceneState aligned = act(start, SetStyle{{{"textAlign", "center"}}});
    check(find(aligned, id).box() == plain.box() && find(aligned, id).json["textAlign"] == "center",
          "an alignment alone moves only the lines");
    const Element wide = find(act(start, SetStyle{{{"fontFamily", 8}}}), id);
    check(wide.box().topLeft() == plain.box().topLeft() && wide.box().width() > plain.box().width(),
          "a font alone is measured too");

    SceneState coloured = fixture();
    coloured.selection = {"Text0001"};
    coloured = act(coloured, SetStyle{{{"strokeColor", "#e03131"}}});
    check(find(coloured, "Text0001").text() == "Two lines\nof text", "a colour does not lay a text out again");
}

void restylingLabels() {
    Style style;
    style.textAlign = "right";
    style.fontFamily = 8;
    const auto label = [&](const QString &shape) { return act(fixture(), AddText{{}, "Core", style, shape}); };
    SceneState ring = label("Elps0001"), arrow = label("Arrw0001");
    check(labelOf(ring, "Elps0001").json["textAlign"] == "center" && labelOf(ring, "Elps0001").fontFamily() == 8
              && isNear(labelOf(ring, "Elps0001").box().center(), {300, 60}),
          "a new label is centred, whatever texts are");
    SceneState shape = fixture();
    shape.selection = {"Rect0001", "Labl0001"};
    const Element right = find(act(shape, SetStyle{{{"textAlign", "right"}}}), "Labl0001");
    check(right.json["textAlign"] == "right" && std::abs(right.box().right() - 175) < 0.01
              && std::abs(right.box().center().y() - 60) < 0.01,
          "a label can be aligned inside its shape");
    arrow.selection = {"Arrw0001", labelOf(arrow, "Arrw0001").id()};
    check(act(arrow, SetStyle{{{"textAlign", "left"}}}) == arrow, "but stays centred on an arrow");
}

void changingDraggedLabels() {
    SceneState start = labelled("Arrw0001", "Reads");
    const QString id = labelOf(start, "Arrw0001").id();
    for (Element &element : start.scene.elements) {
        if (element.id() != id) continue;
        element.json["labelPosition"] = 0.9;
        element.json["x"] = element.json["x"].toDouble() + 24;
    }
    const SceneState changed = act(start, SetText{id, "Reads and writes"});
    check(isNear(find(start, id).box().center(), {234, 60}) && isNear(find(changed, id).box().center(), {234, 60})
              && find(changed, id).box().width() > find(start, id).box().width(),
          "a label dragged along its arrow stays there when it changes");
}

void emptying() {
    const SceneState start = fixture();
    const SceneState emptied = act(start, SetText{"Labl0001", "  "});
    check(emptied.scene.elements[1].isDeleted() && emptied.scene.elements[1].json["version"] == 13
              && emptied.scene.elements.size() == 11,
          "a text without words stays in the file as deleted");
    check(find(emptied, "Rect0001").json["boundElements"].toArray()
              == QJsonArray{QJsonObject{{"id", "Arrw0001"}, {"type", "arrow"}}},
          "its shape forgets it");
    check(labelOf(labelled("Rect0001", "Again", emptied), "Rect0001").text() == "Again", "and can have another label");
    const SceneState back = act(emptied, Undo{});
    check(find(back, "Labl0001").text() == "Vault"
              && find(back, "Rect0001").json["boundElements"] == find(start, "Rect0001").json["boundElements"],
          "undo brings both back");
}

void saving() {
    const SceneState state = labelled("Dmnd0001", "Grüße 你好\nzweite Zeile");
    const std::optional<Scene> read = parseScene(toJson(state.scene));
    check(read == state.scene && read->bounds() == state.scene.bounds(), "texts survive a save");
}

void targeting() {
    const SceneState start = fixture();
    const auto at = [&](QPointF point) {
        const TextTarget target = textAt(start.scene, point, 10);
        return QStringList{target.textId, target.containerId, target.text}.join('|');
    };
    check(at({300, 250}) == "Text0001||Two lines of text", "a text is found as it was typed");
    check(at({100, 60}) == "Labl0001|Rect0001|Vault" && at({100, 85}) == "Labl0001|Rect0001|Vault",
          "a label is found on it and near it");
    check(at({300, 60}) == "|Elps0001|" && textAt(start.scene, {300, 60}, 10).box == QRectF(240, 20, 120, 80),
          "a shape without a label is found by its middle");
    check(at({300, 22}) == "||" && at({30, 90}) == "||", "but not by its edge, where a text can stand alone");
    check(at({210, 65}) == "|Arrw0001|", "an arrow is found on its line");
    SceneState turned = start;
    turned.scene.elements[2].json["angle"] = M_PI_2;
    check(textAt(turned.scene, {300, 60}, 10).box.toAlignedRect() == QRect(260, 0, 80, 120), "turned as it is");
    SceneState covered = act(start, AddShape{Shape::Rectangle, {420, 20}, {540, 100}});
    Element &cover = covered.scene.elements.last();
    check(textAt(covered.scene, {480, 60}, 10).containerId == cover.id(), "the front shape is found first");
    cover.json["locked"] = true;
    check(textAt(covered.scene, {480, 60}, 10).containerId == "Dmnd0001", "a locked one is passed over");
    const SceneState small = act(start, AddShape{Shape::Rectangle, {600, 600}, {620, 620}});
    check(textAt(small.scene, {635, 610}, 10).containerId.isEmpty(), "a point beside a small shape is not in it");
    check(at({300, 180}) == "||" && at({480, 180}) == "||" && at({800, 800}) == "||", "ink and images take no label");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    adding();
    measuring();
    typefaces();
    handwriting();
    substituting();
    framing();
    labelling();
    wrapping();
    placing();
    changing();
    resizing();
    aligning();
    restyling();
    restylingLabels();
    changingDraggedLabels();
    emptying();
    saving();
    targeting();
    return failures ? 1 : 0;
}
