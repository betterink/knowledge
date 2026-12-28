#include "InkDesign.h"
#include "ScenePainter.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <cmath>

using namespace excalidraw;

namespace {

Scene read(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) qFatal("%s", qPrintable(file.errorString()));
    const auto scene = parseScene(QString::fromUtf8(file.readAll()));
    if (!scene) qFatal("%s is not a scene", qPrintable(path));
    return *scene;
}

Scene drawn(const QString &elements) {
    return parseScene(QString(R"({"elements": [%1]})").arg(elements)).value_or(Scene());
}

QImage painted(const Scene &scene, const QTransform &toPainter = {}, const QRect &clip = {}, QSize size = {560, 340}) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    if (!clip.isNull()) painter.setClipRect(clip);
    paintScene(painter, scene, toPainter);
    return image;
}

// Pixels that are not paper.
int marked(const QImage &image, const QRect &area) {
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            count += image.pixelColor(x, y) != QColor(Qt::white);
    return count;
}

int column(const QImage &image, int x, int top, int height) { return marked(image, {x, top, 1, height}); }

void shapes() {
    Scene scene = read(FIXTURE);
    // Its dashes are looked for on the very line.
    scene.elements[3].json["roughness"] = 0;
    const QImage image = painted(scene);
    const auto at = [&](int x, int y) { return image.pixelColor(x, y); };
    check(at(30, 80) == QColor("#a5d8ff") && at(100, 20) == QColor("#1e1e1e"), "a rectangle has its fill and stroke");
    check(at(21, 21) == QColor(Qt::white), "a rounded rectangle has round corners");
    check(at(300, 20) == QColor("#e03131") && at(300, 60) == QColor(Qt::white), "an ellipse without a fill is a ring");
    check(at(480, 60) == QColor("#b2f2bb") && at(424, 24) == QColor(Qt::white), "a diamond leaves its corners blank");
    int dark = 0;
    for (int x = 430; x < 470; ++x)
        dark += at(x, qRound(60 - (x - 420) * 40 / 60.)).lightness() < 60;
    check(dark > 10 && dark < 30, "a dashed stroke has gaps");
    check(at(210, 60) == QColor("#1e1e1e") && at(231, 63) == QColor("#1e1e1e") && at(210, 63) == QColor(Qt::white),
          "an arrow widens into its head");
    check(at(100, 199) == QColor("#1971c2") && at(180, 159) == QColor("#1971c2"), "a line passes through its points");
    check(at(90, 312) == QColor(255, 228, 228) && marked(image, {42, 262, 20, 16}) == 0,
          "a turned shape is painted where it turned to, as opaque as it says");
    check(at(480, 180) == QColor("#e7e7e7") && at(410, 180) == QColor(Qt::white), "an image without its file is grey");
    check(marked(painted(drawn(R"({"type": "embeddable", "x": 50, "y": 50, "width": 80, "height": 80,
        "strokeColor": "#1e1e1e", "backgroundColor": "#b2f2bb"})")),
                 {0, 0, 200, 200})
              == 0,
          "an unknown element is left out");
    check(marked(painted(read(FIXTURE), QTransform::fromTranslate(-1900, -1900)), {0, 0, 560, 340}) == 0,
          "a deleted element is left out");
    check(painted(read(FIXTURE), QTransform::fromScale(0.5, 0.5)).pixelColor(15, 40) == QColor("#a5d8ff"),
          "the transform places the scene");
}

void fills() {
    for (const char *type : {"line", "freedraw", "arrow"}) {
        const QString loop = R"({"id": "Loop0001", "type": "%1", "x": 50, "y": 50, "backgroundColor": "#b2f2bb",
            "points": [[0, 0], [80, 0], [80, 80], %2]})";
        const auto inside = [&](const char *last) { return painted(drawn(loop.arg(type, last))).pixelColor(110, 80); };
        const QColor blank = Qt::white, filled("#b2f2bb");
        check(inside("[2, 2]") == (QString(type) == "arrow" ? blank : filled), QString("a %1 loop").arg(type));
        check(inside("[0, 80]") == blank, QString("an open %1 has no fill").arg(type));
    }
}

void hatches() {
    const QString shape = R"({"type": "%1", "x": 100, "y": 100, "width": 100, "height": 100, "strokeWidth": 2,
        "strokeColor": "transparent", "backgroundColor": "#2f9e44", "fillStyle": "%2", "angle": %3})";
    const QRect inside(120, 120, 60, 60);
    // How often a line of pixels goes from paper to paint.
    const auto lines = [](const QImage &image, QPoint from, QPoint step) {
        int count = 0;
        for (int i = 0; i < 60; ++i) {
            const auto isPaint = [&](int at) { return image.pixelColor(from + step * at).lightness() < 215; };
            count += isPaint(i + 1) && !isPaint(i);
        }
        return count;
    };
    const auto filled = [&](const char *style, const char *type = "rectangle", qreal angle = 0) {
        return painted(drawn(shape.arg(type, style).arg(angle)));
    };
    const int solid = marked(filled("solid"), inside), hachure = marked(filled("hachure"), inside),
              cross = marked(filled("cross-hatch"), inside);
    check(solid == 3600 && hachure > 400 && hachure < 1800 && cross > 1.5 * hachure && cross < 3000,
          "hachure leaves gaps, which cross-hatch halves");
    // Lines 8 apart at 41 degrees are 8 / cos(41) = 10.6 apart down and 8 / sin(41) = 12.2 across.
    const QImage rising = filled("hachure");
    const int down = lines(rising, {150, 120}, {0, 1}), across = lines(rising, {120, 150}, {1, 0});
    check(down >= 5 && down <= 6 && across >= 4 && across <= 5, "hachure lines are four stroke widths apart");
    int same = 0;
    for (int x = 120; x < 160; ++x)
        for (int y = 140; y < 180; ++y)
            same += (rising.pixelColor(x, y) == Qt::white) == (rising.pixelColor(x + 8, y - 7) == Qt::white);
    check(same > 1500, "they rise to the right");
    check(marked(filled("hachure", "ellipse"), {100, 100, 12, 12}) == 0
              && marked(filled("hachure", "ellipse"), inside) > 400,
          "they stay inside the shape");
    check(filled("zigzag") == rising, "a zigzag is hatched too");
    const QImage level = filled("hachure", "rectangle", 41 * M_PI / 180);
    check(lines(level, {120, 150}, {1, 0}) == 0 && lines(level, {150, 120}, {0, 1}) >= 7, "they turn with the shape");
}

void hatchedOutlines() {
    const auto filled = [](const char *points, qreal angle = 0) {
        return painted(drawn(QString(R"({"type": "line", "x": 100, "y": 100, "strokeWidth": 2, "angle": %1,
            "strokeColor": "transparent", "backgroundColor": "#2f9e44", "fillStyle": "cross-hatch", "points": %2})")
                                 .arg(angle)
                                 .arg(points)));
    };
    const char *notched = "[[0, 0], [160, 0], [160, 160], [80, 40], [0, 160], [0, 0]]";
    const QImage notch = filled(notched), turned = filled(notched, M_PI);
    check(marked(notch, {160, 190, 40, 60}) == 0 && marked(notch, {104, 104, 40, 40}) > 400
              && marked(notch, {216, 104, 40, 40}) > 400,
          "hatches skip a notch and go on beyond it");
    check(marked(turned, {160, 112, 40, 56}) == 0 && marked(turned, {104, 216, 40, 40}) > 400, "so do turned ones");
    const QImage star = filled("[[80, 0], [140, 180], [-15, 70], [175, 70], [20, 180], [80, 0]]");
    check(marked(star, {160, 180, 40, 40}) == 0 && marked(star, {165, 130, 30, 38}) > 200,
          "a crossed outline has a hole, as in a solid fill");
}

void ink() {
    const QImage image = painted(read(FIXTURE));
    const int light = column(image, 244, 160, 40), heavy = column(image, 354, 160, 50);
    check(light >= 3 && light <= 6 && heavy >= 8 && heavy <= 11, "pressing harder draws wider");
    const QImage crossed = painted(drawn(R"({"type": "freedraw", "x": 50, "y": 50, "strokeWidth": 4, "opacity": 50,
        "strokeColor": "#000000", "points": [[0, 0], [80, 80], [80, 0], [0, 80]]})"));
    check(crossed.pixelColor(90, 90) == crossed.pixelColor(70, 70)
              && std::abs(crossed.pixelColor(90, 90).lightness() - 127) <= 1,
          "a translucent stroke is even where it crosses itself");
    check(marked(painted(drawn(R"({"type": "freedraw", "x": 50, "y": 50, "points": [[0, 0]]})")), {40, 40, 20, 20})
              > 80,
          "a dot is painted");
}

void text() {
    const QImage image = painted(read(FIXTURE));
    const auto darkest = [&](const QRect &area) {
        int lightness = 255;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x)
                lightness = std::min(lightness, image.pixelColor(x, y).lightness());
        return lightness;
    };
    check(darkest({70, 48, 60, 24}) < 80 && darkest({30, 48, 38, 24}) > 150, "a label is centred over its shape");
    check(marked(image, {240, 240, 200, 25}) > 100 && marked(image, {240, 265, 200, 25}) > 100, "each line is painted");
    const QString narrow = R"({"type": "text", "x": 100, "y": 100, "width": 60, "height": 25, "fontSize": 20,
        "text": "Far wider than its box", "textAlign": "%1"})";
    for (const char *align : {"left", "center", "right"}) {
        const QImage squeezed = painted(drawn(narrow.arg(align)));
        check(marked(squeezed, {100, 100, 60, 25}) > 50 && marked(squeezed, {164, 100, 200, 25}) == 0
                  && marked(squeezed, {0, 100, 96, 25}) == 0,
              QString("wide text aligned %1 stays inside its box").arg(align));
    }
}

// A scene with one image element of a file whose quarters are red, green, blue and black.
Scene pictured(const QString &fileId, const QString &more) {
    QImage quarters(20, 20, QImage::Format_RGB32);
    quarters.fill(Qt::black);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 20; ++x)
            if (x < 10 || y < 10) quarters.setPixelColor(x, y, y >= 10 ? Qt::blue : x < 10 ? Qt::red : Qt::green);
    QByteArray png;
    QBuffer buffer(&png);
    quarters.save(&buffer, "PNG");
    return parseScene(QString(R"({"elements": [{"type": "image", "x": 100, "y": 100, "width": 80, "height": 80,
        "fileId": "%1"%2}], "files": {"%1": {"dataURL": "data:image/png;base64,%3"}}})")
                          .arg(fileId, more, QString::fromLatin1(png.toBase64())))
        .value();
}

void images() {
    // The colours of an image's quarters, in reading order.
    const auto quarters = [](const QString &more) {
        const QImage image = painted(pictured("quarters", more));
        QStringList names;
        for (const QPoint at : {QPoint(115, 115), QPoint(165, 115), QPoint(115, 165), QPoint(165, 165)})
            names << image.pixelColor(at).name();
        return names.join(' ');
    };
    const QString red = "#ff0000", green = "#00ff00", blue = "#0000ff", black = "#000000";
    check(quarters("") == QStringList{red, green, blue, black}.join(' '), "an image shows the picture of its file");
    check(quarters(R"(, "scale": [-1, 1])") == QStringList{green, red, black, blue}.join(' '), "it can be mirrored");
    check(quarters(R"(, "crop": {"x": 0, "y": 0, "width": 10, "height": 20})")
              == QStringList{red, red, blue, blue}.join(' '),
          "it can be cropped");
    check(quarters(R"(, "angle": 1.5707963267948966)") == QStringList{blue, red, black, green}.join(' '),
          "it can be turned");
    check(painted(pictured("quarters", R"(, "roundness": {"type": 3})")).pixelColor(102, 102) == Qt::white,
          "it can have round corners");
    Scene broken = pictured("broken", "");
    broken.rest["files"] = QJsonObject{{"broken", QJsonObject{{"dataURL", "data:image/png;base64,AAAA"}}}};
    check(painted(broken).pixelColor(115, 115) == QColor("#e7e7e7"), "a file that is no picture is grey");
}

void frames() {
    const QImage image = painted(drawn(R"(
        {"id": "Boxx0001", "type": "rectangle", "x": 60, "y": 120, "width": 80, "height": 40, "frameId": "Fram0001",
         "backgroundColor": "#b2f2bb"},
        {"id": "Boxx0002", "type": "rectangle", "x": 60, "y": 170, "width": 80, "height": 40, "backgroundColor": "#b2f2bb"},
        {"id": "Fram0001", "type": "frame", "x": 100, "y": 100, "width": 200, "height": 120, "strokeColor": "#bbb"})"));
    check(image.pixelColor(200, 100) == QColor("#bbbbbb") && image.pixelColor(200, 150) == Qt::white,
          "a frame shows its edge");
    check(image.pixelColor(120, 140) == QColor("#b2f2bb") && image.pixelColor(80, 140) == Qt::white,
          "a frame cuts its contents off");
    check(image.pixelColor(80, 190) == QColor("#b2f2bb"), "but nothing else");
}

void frameNames() {
    // The columns its name takes up, above a frame 200 wide.
    const auto name = [](const QString &keys, int width = 200) {
        const QImage image = painted(drawn(QString(R"({"id": "Fram0001", "type": "frame", "x": 100, "y": 100,
            "width": %1, "height": 100, "strokeColor": "#bbb"%2})")
                                               .arg(width)
                                               .arg(keys)));
        QRect ink;
        for (int y = 0; y < 98; ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y) != Qt::white) ink |= QRect(x, y, 1, 1);
        return ink;
    };
    const QRect plain = name("");
    check(plain.left() >= 100 && plain.left() < 104 && plain.top() > 79 && plain.width() > 30 && plain.width() < 60,
          "a frame without a name shows a short one above its corner");
    check(name(R"(, "name": null)") == plain && name(R"(, "name": "Frame")") == plain, "which is Frame");
    const QRect lengthy = name(R"(, "name": "Everything that happens between a tap and a save")");
    check(lengthy.width() > 150 && lengthy.right() <= 300, "a long name is cut to the frame's width");
    check(name("", 3).isEmpty(), "a tiny frame shows none");
}

void arrowheads() {
    for (const char *name : {"arrow", "bar", "triangle", "triangle_outline", "circle", "circle_outline", "diamond",
                             "diamond_outline", "cardinality_many"}) {
        const QString arrow =
            R"({"id": "Arrw0001", "type": "arrow", "x": 40, "y": 40, "points": [[0, 0], [100, 0]], "%1": "%2"})";
        const auto spread = [&](const char *end, const QRect &area) {
            const QImage image = painted(drawn(arrow.arg(end, name)));
            int rows = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                rows += marked(image, {area.left(), y, area.width(), 1}) > 0;
            return rows;
        };
        const QRect start(30, 20, 40, 40), end(110, 20, 40, 40);
        check(spread("startArrowhead", start) > 8 && spread("endArrowhead", end) > 8,
              QString("%1 is painted at the end it names").arg(name));
        check(spread("startArrowhead", end) < 5, QString("%1 is painted at no other end").arg(name));
    }
}

void elbows() {
    const QString arrow = R"({"id": "Elbo", "type": "arrow", "x": 100, "y": 100, "strokeWidth": 2,
        "strokeColor": "#1e1e1e", "endArrowhead": null, "elbowed": %1, "points": %2})";
    const auto shows = [&](const char *elbowed, const char *points, QPoint at) {
        return marked(painted(drawn(arrow.arg(elbowed, points))), {at, QSize(1, 1)}) == 1;
    };
    const char *wide = "[[0, 0], [100, 0], [100, 100]]", *narrow = "[[0, 0], [10, 0], [10, 100]]";
    check(shows("true", wide, {195, 103}) && !shows("true", wide, {199, 100}) && shows("false", wide, {199, 100}),
          "an elbow arrow has round corners, as in Excalidraw");
    check(shows("true", narrow, {103, 100}) && shows("true", narrow, {109, 106}) && !shows("true", narrow, {105, 104}),
          "they are smaller where a part is short");
}

void arrowLabels() {
    const QString label = R"({"type": "text", "containerId": "Arrw0001", "x": 0, "y": 0, "width": 40, "height": 20,
        "fontSize": 16, "text": "ref"%1})";
    const QString arrow = R"({"id": "Arrw0001", "type": "arrow", "x": 100, "y": 100, "points": %1%2})";
    const auto placed = [&](const QString &points, const QString &style = {}, const QString &position = {}) {
        return drawn(arrow.arg(points, style) + "," + label.arg(position)).visible().last().box().center();
    };
    check(placed("[[0, 0], [200, 0]]") == QPointF(200, 100), "a label sits halfway along a straight arrow");
    check(placed("[[0, 0], [30, 50], [200, 0]]") == QPointF(130, 150), "a label sits on the middle point");
    const QString bend = "[[0, 0], [0, 80], [80, 80], [80, 0]]";
    check(placed(bend) == QPointF(140, 180) && placed(bend, R"(, "roundness": {"type": 2})") == QPointF(140, 190),
          "a label sits halfway along the middle segment, bent or not");
    check(placed(bend, {}, R"(, "labelPosition": 0.2)") == QPointF(20, 10), "a label that was dragged stays there");
    const QImage image = painted(drawn(arrow.arg("[[0, 0], [200, 0]]", "") + "," + label.arg("")));
    check(marked(image, {176, 95, 4, 10}) == 0 && marked(image, {221, 95, 4, 10}) == 0
              && marked(image, {150, 95, 4, 10}) > 0,
          "an arrow leaves room for its label");
}

void opacities() {
    const auto isNear = [](const QColor &a, const QColor &b) {
        return std::abs(a.red() - b.red()) <= 2 && std::abs(a.green() - b.green()) <= 2
               && std::abs(a.blue() - b.blue()) <= 2;
    };
    // Over white paper.
    const auto isBlack = [&](const QColor &color, int percent) {
        const int grey = 255 - 255 * percent / 100;
        return isNear(color, {grey, grey, grey});
    };
    const auto at = [](const QString &keys, QPoint point, const QTransform &toPainter = {}) {
        return painted(
                   drawn(
                       QString(R"({"id": "Fade0001", "x": 100, "y": 100, "width": 100, "height": 100, "strokeWidth": 20,
            "strokeColor": "#000000", "backgroundColor": "#b2f2bb", %1})")
                           .arg(keys)),
                   toPainter)
            .pixelColor(point);
    };
    const QString box = R"("type": "rectangle", "opacity": 40)";
    // Its line covers 90 to 110, half of it over the fill.
    check(isBlack(at(box, {95, 150}), 40) && isBlack(at(box, {105, 150}), 40), "a fill does not show through its line");
    check(isNear(at(box, {150, 150}), {224, 250, 228}), "a fill fades");
    check(isBlack(at(box, {210, 300}, QTransform::fromScale(2, 2)), 40), "at any zoom");
    const QString arrow = R"("type": "arrow", "opacity": 40, "endArrowhead": "bar", "points": [[0, 0], [100, 0]])";
    check(isBlack(at(arrow, {150, 100}), 40) && isBlack(at(arrow, {198, 100}), 40)
              && isBlack(at(arrow, {198, 104}), 40),
          "an arrow is even where its head crosses its line");
    const Scene image = pictured("quarters", R"(, "opacity": 20)");
    check(isBlack(painted(image).pixelColor(165, 165), 20), "an image fades");
    const QString text = R"({"type": "text", "x": 100, "y": 100, "width": 200, "height": 125, "fontSize": 100,
        "strokeColor": "#000000", "text": "III", "opacity": %1})";
    const auto darkest = [&](int opacity) {
        const QImage image = painted(drawn(text.arg(opacity)));
        QColor darkest = Qt::white;
        for (int x = 100; x < 300; ++x)
            if (image.pixelColor(x, 160).red() < darkest.red()) darkest = image.pixelColor(x, 160);
        return darkest;
    };
    check(isBlack(darkest(100), 100) && isBlack(darkest(60), 60), "a text fades");
    const QImage framed = painted(drawn(R"(
        {"type": "rectangle", "x": 120, "y": 120, "width": 80, "height": 40, "frameId": "Fram0001", "opacity": 50,
         "strokeColor": "#000000", "backgroundColor": "#000000"},
        {"id": "Fram0001", "type": "frame", "x": 100, "y": 100, "width": 200, "height": 120, "opacity": 40})"));
    check(isBlack(framed.pixelColor(150, 140), 20), "a faint frame fades its contents too");
}

// Paint farther than reach pixels from any paint of the other image.
int stray(const QImage &image, const QImage &other, int reach) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            count += image.pixelColor(x, y) != Qt::white
                     && marked(other, QRect(x - reach, y - reach, 2 * reach + 1, 2 * reach + 1) & other.rect()) == 0;
    return count;
}

// How much paint there is, however it falls on the pixels.
qreal amount(const QImage &image) {
    qreal sum = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            sum += 255 - image.pixelColor(x, y).lightness();
    return sum;
}

// Pixels that clearly differ, more than the edges of the same lines do.
int unlike(const QImage &a, const QImage &b) {
    int count = 0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x)
            count += std::abs(a.pixelColor(x, y).lightness() - b.pixelColor(x, y).lightness()) > 100;
    return count;
}

Scene sketch(const QString &type, int roughness, int seed = 1168441347, const QString &keys = {}) {
    return drawn(QString(R"({"id": "Shap0001", "type": "%1", "x": 100, "y": 100, "width": 200, "height": 140,
        "strokeColor": "#1e1e1e", "points": [[0, 0], [120, 140], [200, 0]], "roughness": %2, "seed": %3%4})")
                     .arg(type)
                     .arg(roughness)
                     .arg(seed)
                     .arg(keys));
}

void sketches() {
    for (const char *type : {"rectangle", "diamond", "ellipse", "line", "arrow"}) {
        const QString name = type;
        const QImage clean = painted(sketch(type, 0)), artist = painted(sketch(type, 1)),
                     cartoonist = painted(sketch(type, 2));
        check(clean == painted(sketch(type, 0, 5)) && artist != clean, name + " shows its sloppiness");
        check(amount(artist) > 1.2 * amount(clean) && amount(cartoonist) > 1.4 * amount(clean),
              name + " has a second stroke beside the first");
        check(stray(artist, clean, 5) == 0 && stray(cartoonist, clean, 10) == 0, name + " has both near its lines");
        check(stray(cartoonist, clean, 2) > stray(artist, clean, 2),
              name + " strays farther when drawn by a cartoonist");
        check(artist == painted(sketch(type, 1)) && unlike(artist, painted(sketch(type, 1, 5))) > 20,
              name + " has the strokes its seed gives it");
        const QString dashed = R"(, "strokeStyle": "dashed")";
        const QImage once = painted(sketch(type, 0, 1, dashed)), rough = painted(sketch(type, 2, 1, dashed));
        check(rough != once && std::abs(amount(rough) / amount(once) - 1) < 0.05,
              name + " has its dashes drawn once, as in Excalidraw");
    }
    check(painted(sketch("frame", 2)) == painted(sketch("frame", 0)), "a frame is always clean");
    // Around the top left corner; ten seeds, as some strokes meet it by chance.
    const auto missed = [](int roughness) {
        int count = 0;
        for (int seed = 1; seed <= 10; ++seed)
            count += stray(painted(sketch("rectangle", roughness, seed * 71993)).copy(90, 90, 14, 14),
                           painted(sketch("rectangle", 0)).copy(90, 90, 14, 14), 1);
        return count;
    };
    check(missed(1) == 0 && missed(2) > 50, "only a cartoonist misses the corners");
}

void sketchedHatches() {
    const QString hatched = R"(, "strokeColor": "transparent", "backgroundColor": "#1e1e1e", "fillStyle": "%1")";
    for (const char *style : {"hachure", "cross-hatch"}) {
        const QString keys = hatched.arg(style);
        const QImage clean = painted(sketch("ellipse", 0, 1, keys)), rough = painted(sketch("ellipse", 1, 1, keys));
        check(unlike(rough, clean) > 100 && amount(rough) > 1.3 * amount(clean),
              QString("a sloppy %1 is drawn twice").arg(style));
        check(stray(rough, painted(sketch("ellipse", 0, 1, R"(, "backgroundColor": "#1e1e1e")")), 5) == 0,
              "it stays near the shape");
    }
    const QString faint =
        R"(, "strokeColor": "transparent", "backgroundColor": "#00000080", "fillStyle": "cross-hatch")";
    const QImage image = painted(sketch("rectangle", 2, 1, faint));
    int darkest = 255;
    for (int x = 100; x < 300; ++x)
        for (int y = 100; y < 240; ++y)
            darkest = std::min(darkest, image.pixelColor(x, y).lightness());
    check(std::abs(darkest - 127) <= 2, "a translucent one is even where its lines cross");
}

void steadySketches() {
    // Pixels cut its curve into other lines at some zooms.
    const QString hatched = R"(, "width": 284, "height": 198.8, "strokeWidth": 1, "backgroundColor": "#1e1e1e",
        "fillStyle": "cross-hatch")";
    const auto shown = [&](const QTransform &toPainter, int seed, const QString &angle = {}) {
        const QTransform zoomed = toPainter * QTransform::fromScale(4, 4);
        return painted(sketch("ellipse", 2, seed, hatched + angle), zoomed, {}, {2240, 1360})
            .scaled(560, 340, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    };
    const QImage plain = shown({}, 77123);
    const int other = unlike(plain, shown({}, 5));
    const auto isSame = [&](const QImage &image) { return unlike(image, plain) < other / 10; };
    Scene scene = sketch("ellipse", 2, 77123, hatched);
    check(isSame(painted(scene)), "a preview shows the strokes of the workspace");
    scene.elements[0].json["x"] = 133.3;
    check(isSame(painted(scene, QTransform::fromTranslate(-33.3, 0))), "a moved shape keeps its strokes");
    const QTransform back = QTransform::fromTranslate(242, 199.4).rotate(-30).translate(-242, -199.4);
    check(isSame(shown(back, 77123, R"(, "angle": 0.5235987755982988)")), "so does a turned one");
}

void bounds() {
    Scene scene = read(FIXTURE);
    scene.elements[0].json["opacity"] = 60;
    scene.elements +=
        drawn(R"({"id": "Fram0001", "type": "frame", "x": 200, "y": 80, "width": 90, "height": 60})").elements;
    for (const Element &element : scene.visible()) {
        // Fading cuts the paint to these bounds.
        Element opaque = element;
        opaque.json["opacity"] = 100;
        const QImage image = painted({{opaque}, {}});
        const QRect inside = paintedBounds(element).toAlignedRect();
        check(marked(image, image.rect()) == marked(image, inside & image.rect()),
              element.id() + " paints inside its painted bounds");
    }
    for (const char *type : {"rectangle", "ellipse", "line", "arrow"})
        for (int seed = 1; seed < 30; ++seed) {
            const QString loop = R"(, "points": [[0, 0], [200, 0], [100, 140], [0, 0]], "fillStyle": "cross-hatch",
                "backgroundColor": "#b2f2bb", "startArrowhead": "bar", "endArrowhead": "circle", "strokeWidth": 0.5)";
            const Scene sloppy = sketch(type, 2, seed * 71993, loop);
            const QImage image = painted(sloppy);
            const QRect inside = paintedBounds(sloppy.elements[0]).toAlignedRect();
            check(marked(image, image.rect()) == marked(image, inside),
                  QString("a sloppy %1 paints inside its painted bounds").arg(type));
        }
    const QRect clip(150, 40, 200, 150);
    check(painted(scene, {}, clip).copy(clip) == painted(scene).copy(clip), "a clipped repaint matches a full one");
}

} // namespace

// With --capture <scene> <png> it paints that scene to a picture instead.
int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    InkDesign::install(app);
    if (argc == 4 && QString(argv[1]) == "--capture") {
        const Scene scene = read(argv[2]);
        const QRectF bounds = scene.bounds().adjusted(-20, -20, 20, 20);
        const QTransform toImage = QTransform::fromScale(2, 2).translate(-bounds.x(), -bounds.y());
        return painted(scene, toImage, {}, (bounds.size() * 2).toSize()).save(argv[3]) ? 0 : 1;
    }
    shapes();
    fills();
    hatches();
    hatchedOutlines();
    ink();
    text();
    images();
    frames();
    frameNames();
    arrowheads();
    elbows();
    arrowLabels();
    opacities();
    sketches();
    sketchedHatches();
    steadySketches();
    bounds();
    return failures ? 1 : 0;
}
