#include "ScenePainter.h"
#include "SceneCrop.h"
#include "SceneGeometry.h"
#include "SceneText.h"
#include <QtCore/QCache>
#include <QtCore/QLineF>
#include <QtCore/QtMath>
#include <QtGui/QPainter>
#include <algorithm>
#include <cmath>
#include <random>

namespace excalidraw {
namespace {

QPen strokePen(const Element &element, StrokeStyle style) {
    const qreal width = element.strokeWidth();
    if (width <= 0) return Qt::NoPen;
    QPen pen(element.strokeColor(), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    // Excalidraw's dash and gap; Qt counts both in pen widths.
    if (style == StrokeStyle::Dashed) pen.setDashPattern({8 / width, (8 + width) / width});
    if (style == StrokeStyle::Dotted) pen.setDashPattern({1.5 / width, (6 + width) / width});
    return pen;
}

// Files give every element a roughness, even where none shows.
qreal roughnessOf(const Element &element) {
    return element.styleKeys().contains("roughness") ? std::max(0., element.json["roughness"].toDouble()) : 0;
}

// How far each step of roughness lets a point stray, in scene units.
constexpr qreal stray = 2;

// A side of a path as a curve, in the part of the path that begins at start.
struct Side {
    QPointF start, from, leaving, arriving, to;
    bool isFirst = false, isCurve = false;
};

QList<Side> sidesOf(const QPainterPath &path) {
    QList<Side> sides;
    Side side;
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element &step = path.elementAt(i);
        if (step.isMoveTo()) {
            side.start = side.to = step;
            side.isFirst = true;
            continue;
        }
        side.isCurve = step.isCurveTo();
        side.from = side.to;
        side.to = path.elementAt(side.isCurve ? i + 2 : i);
        const QPointF third = (side.to - side.from) / 3;
        side.leaving = side.isCurve ? QPointF(step) : side.from + third;
        side.arriving = side.isCurve ? QPointF(path.elementAt(i + 1)) : side.to - third;
        if (side.isCurve) i += 2;
        if (side.from == side.to) continue;
        sides.append(side);
        side.isFirst = false;
    }
    return sides;
}

// Strokes along a path as a hand draws them, always alike for an element's seed.
QPainterPath sketched(const QPainterPath &path, const Element &element, int strokes) {
    const qreal roughness = roughnessOf(element);
    if (roughness == 0 || path.elementCount() == 0) return path;
    std::minstd_rand random(quint32(element.json["seed"].toInteger()));
    // Standard distributions would differ between the Mac and the tablet.
    const auto within = [&](qreal reach) { return reach * (2. * random() / random.max() - 1); };
    const auto shift = [&](qreal reach) {
        const qreal distance = within(reach), direction = within(180);
        // Turns with the element, so that it keeps its look.
        return QLineF::fromPolar(distance, direction - qRadiansToDegrees(element.angle())).p2();
    };
    const QList<Side> sides = sidesOf(path);
    QPainterPath sketch(path.elementAt(0));
    QPointF startShift, fromShift;
    const auto draw = [&](const Side &side) {
        const QPointF along = side.to - side.from;
        const qreal length = std::hypot(along.x(), along.y());
        // Small shapes stay recognisable.
        const qreal reach = roughness * std::min(stray, length / 20);
        // As in Excalidraw, only the sloppiest lines miss their corners.
        const auto corner = [&] { return side.isCurve || roughness > 1 ? shift(reach) : QPointF(); };
        if (side.isFirst) {
            startShift = fromShift = corner();
            sketch.moveTo(side.from + fromShift);
        }
        const QPointF toShift = side.to == side.start ? startShift : corner();
        QPointF leaving = side.leaving + fromShift, arriving = side.arriving + toShift;
        // Curves only move with their ends, so they stay smooth.
        if (!side.isCurve) {
            const qreal bend = within(roughness * std::min(stray, length / 100)) / length;
            const QPointF bow = QPointF(-along.y(), along.x()) * bend;
            leaving += bow + shift(reach);
            arriving += bow + shift(reach);
        }
        sketch.cubicTo(leaving, arriving, side.to + toShift);
        fromShift = toShift;
    };
    for (int stroke = 0; stroke < strokes; ++stroke)
        std::for_each(sides.begin(), sides.end(), draw);
    return sketch;
}

// The pen's width at a pressure, as Excalidraw's perfect-freehand draws it.
qreal inkWidth(const Element &ink, qreal pressure) {
    const bool constant = ink.json["strokeOptions"]["variability"].toString() == "constant";
    return ink.strokeWidth() * (constant ? 2.8 : 8.5 * std::sin(M_PI_2 * (0.2 + 0.6 * pressure)));
}

// One area, so overlaps of a translucent stroke do not darken.
QPainterPath inkArea(const Element &ink) {
    const QList<QPointF> points = ink.points();
    const QList<qreal> pressures = ink.pressures();
    QPainterPath area;
    area.setFillRule(Qt::WindingFill);
    QPointF from, edge;
    qreal fromRadius = 0;
    for (qsizetype i = 0; i < points.size(); ++i) {
        const QPointF to = points[i];
        const qreal radius = inkWidth(ink, pressures.value(i, 0.5)) / 2;
        if (i > 0 && from != to) {
            const QPointF across = QPointF(to.y() - from.y(), from.x() - to.x()) / QLineF(from, to).length();
            // Sharp turns and ends are round; other parts share an edge.
            if (QPointF::dotProduct(edge, across) < 0.9) {
                area.addEllipse(from, fromRadius, fromRadius);
                edge = across;
            }
            // Winds the way ellipses do, else they would cancel out.
            area.addPolygon({{from + edge * fromRadius, to + across * radius, to - across * radius,
                              from - edge * fromRadius, from + edge * fromRadius}});
            edge = across;
        }
        from = to;
        fromRadius = radius;
    }
    if (!points.isEmpty()) area.addEllipse(from, fromRadius, fromRadius);
    return area;
}

// The parts of parallel lines inside an outline; level takes them level.
QPainterPath hatching(const QPainterPath &outline, const QTransform &level, qreal first, qreal gap) {
    QList<QList<qreal>> crossings(qsizetype(std::ceil(-2 * first / gap)) + 1);
    for (const QPolygonF &part : outline.toSubpathPolygons(level)) {
        QPointF from = part.last();
        for (const QPointF to : part) {
            const QPointF along = to - from;
            const qreal top = std::min(from.y(), to.y()), bottom = std::max(from.y(), to.y());
            for (auto i = qsizetype(std::max(0., std::ceil((top - first) / gap))); i < crossings.size(); ++i) {
                const qreal y = first + qreal(i) * gap;
                if (y >= bottom) break;
                crossings[i].append(from.x() + along.x() * (y - from.y()) / along.y());
            }
            from = to;
        }
    }
    QPainterPath lines;
    for (qsizetype i = 0; i < crossings.size(); ++i) {
        QList<qreal> &ends = crossings[i];
        std::sort(ends.begin(), ends.end());
        for (qsizetype end = 1; end < ends.size(); end += 2) {
            lines.moveTo(ends[end - 1], first + qreal(i) * gap);
            lines.lineTo(ends[end], first + qreal(i) * gap);
        }
    }
    return level.inverted().map(lines);
}

void paintFill(QPainter &painter, const Element &element) {
    if (!element.isFilled()) return;
    const QPainterPath outline = element.outline();
    const FillStyle style = element.fillStyle();
    if (style == FillStyle::Solid) return painter.fillPath(outline, element.backgroundColor());
    // Excalidraw's gap and angles; no width still leaves a gap.
    const qreal gap = 4 * std::max(element.strokeWidth(), 0.5);
    const QRectF box = element.box();
    const QPointF centre = box.center();
    // Curves are as smooth as the pixels allow.
    const qreal pixels = std::sqrt(std::abs(painter.deviceTransform().determinant()));
    // A line more or less would change every stroke after it.
    const qreal zoom = roughnessOf(element) > 0 ? 1 : pixels;
    const auto hatched = [&](qreal degrees) {
        const QTransform turned = QTransform::fromTranslate(centre.x(), centre.y()).rotate(degrees);
        const QTransform level = (turned * element.rotation()).inverted() * QTransform::fromScale(zoom, zoom);
        return hatching(outline, level, -std::hypot(box.width(), box.height()) / 2 * zoom, gap * zoom);
    };
    QPainterPath lines = hatched(-41);
    if (style == FillStyle::CrossHatch) lines.addPath(hatched(49));
    QColor color = element.backgroundColor();
    if (roughnessOf(element) == 0) return painter.strokePath(lines, QPen(color, gap / 8, Qt::SolidLine, Qt::FlatCap));
    const QPainterPath sketch = sketched(lines, element, 2);
    const qreal opacity = color.alphaF();
    color.setAlphaF(1);
    paintSheet(painter, paintedBounds(element), opacity, [&](QPainter &on) {
        // One line at a time, as Qt is slow with many in one area.
        for (int i = 0; i + 3 < sketch.elementCount(); i += 4) {
            QPainterPath line(sketch.elementAt(i));
            line.cubicTo(sketch.elementAt(i + 1), sketch.elementAt(i + 2), sketch.elementAt(i + 3));
            on.strokePath(line, QPen(color, gap / 8, Qt::SolidLine, Qt::FlatCap));
        }
    });
}

void paintInk(QPainter &painter, const Element &ink) {
    paintFill(painter, ink);
    painter.fillPath(ink.rotation().map(inkArea(ink)), ink.strokeColor());
}

// Names not drawn here, such as cardinalities, get the plain arrow.
void paintArrowhead(QPainter &painter, const Element &arrow, const QString &name, QPointF tip, QPointF from,
                    const QColor &paper) {
    if (name.isEmpty() || tip == from) return;
    const QLineF shaft(tip, from);
    const bool diamond = name.startsWith("diamond"), triangle = name.startsWith("triangle");
    const bool plain = !diamond && !triangle && name != "bar" && !name.startsWith("circle") && name != "dot";
    const qreal size = std::min(plain ? 25. : diamond ? 12. : 15., shaft.length() * (diamond ? 0.25 : 0.5));
    // The point at size from the tip, this many degrees off the shaft.
    const auto beside = [&](qreal degrees) { return tip + QLineF::fromPolar(size, shaft.angle() + degrees).p2(); };
    QPainterPath head;
    if (plain) head.addPolygon(QPolygonF{beside(20), tip, beside(-20)});
    else if (name == "bar") head.addPolygon(QPolygonF{beside(90), beside(-90)});
    else if (triangle) head.addPolygon(QPolygonF{tip, beside(25), beside(-25), tip});
    else if (diamond) head.addPolygon(QPolygonF{tip, beside(25), tip + (beside(0) - tip) * 2, beside(-25), tip});
    else head.addEllipse(tip, size / 2, size / 2);
    if (!plain && name != "bar") painter.fillPath(head, name.endsWith("_outline") ? paper : arrow.strokeColor());
    painter.strokePath(sketched(head, arrow, 2), strokePen(arrow, StrokeStyle::Solid));
}

// Between an arrow's label and its line.
constexpr qreal labelGap = 5;

// Keeps an arrow's line from running through its label.
void cutLabel(QPainter &painter, const Element &arrow, const QList<Element> &visible) {
    for (const Element &label : visible) {
        if (label.containerId() != arrow.id()) continue;
        QPainterPath around;
        around.addRect(paintedBounds(arrow));
        around.addRect(label.box().adjusted(-labelGap, -labelGap, labelGap, labelGap));
        painter.setClipPath(around, Qt::IntersectClip);
    }
}

void paintShape(QPainter &painter, const Element &shape, const QColor &paper) {
    paintFill(painter, shape);
    // As in Excalidraw, a second stroke would fill the gaps of the first.
    const int strokes = shape.strokeStyle() == StrokeStyle::Solid ? 2 : 1;
    const QPainterPath lines = sketched(shape.outline(), shape, strokes);
    painter.strokePath(lines, strokePen(shape, shape.strokeStyle()));
    if (shape.type() != ElementType::Arrow) return;
    QPolygonF points = shape.rotation().map(QPolygonF(shape.points()));
    if (points.size() < 2) return;
    paintArrowhead(painter, shape, shape.startArrowhead(), lines.elementAt(0), points[1], paper);
    paintArrowhead(painter, shape, shape.endArrowhead(), lines.currentPosition(), points[points.size() - 2], paper);
}

// Only Excalifont is Excalidraw's own; the rest stand in.
void paintText(QPainter &painter, const Element &text) {
    const QFont font = textFont(text.fontFamily());
    const QStringList lines = text.text().split('\n');
    const QRectF box = text.box();
    const qreal scale = text.fontSize() / textEm;
    // Wider letters are squeezed into the width the text was wrapped to.
    const qreal across = std::min(scale, box.width() / std::max(1., textWidth(text.text(), font)));
    painter.setTransform(text.rotation(), true);
    painter.translate(box.topLeft());
    painter.scale(across, scale);
    painter.setFont(font);
    painter.setPen(text.strokeColor());
    const QSizeF line(box.width() / across, textEm * text.lineHeight());
    for (qsizetype i = 0; i < lines.size(); ++i)
        painter.drawText(QRectF({0, qreal(i) * line.height()}, line),
                         int(text.textAlign() | Qt::AlignVCenter) | Qt::TextDontClip, lines[i]);
}

// A file's picture as the scene holds it, or none; ids name their content.
QImage embeddedPicture(const Scene &scene, const QString &fileId) {
    static thread_local QCache<QString, QImage> pictures(64 << 20);
    if (const QImage *known = pictures[fileId]) return *known;
    const QString url = scene.rest["files"][fileId]["dataURL"].toString();
    if (url.isEmpty()) return {};
    const QImage picture = QImage::fromData(QByteArray::fromBase64(url.mid(url.indexOf(',') + 1).toLatin1()));
    pictures.insert(fileId, new QImage(picture), std::max<qsizetype>(picture.sizeInBytes(), 1));
    return picture;
}

void paintImage(QPainter &painter, const Element &image, const QImage &picture) {
    // Excalidraw's placeholder.
    if (picture.isNull()) return painter.fillPath(image.outline(), QColor("#e7e7e7"));
    const QJsonValue flip = image.json["scale"];
    const QRectF box = image.box();
    painter.setClipPath(image.outline(), Qt::IntersectClip);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setTransform(image.rotation(), true);
    painter.translate(box.center());
    painter.scale(flip[0].toDouble(1), flip[1].toDouble(1));
    painter.drawImage(box.translated(-box.center()), picture, shownPart(image, picture.size()));
}

void paintElement(QPainter &painter, const Element &element, const Scene &scene, const QList<Element> &visible,
                  const Pictures &pictures) {
    const QColor paper = scene.background();
    switch (element.type()) {
    case ElementType::Unknown: break;
    case ElementType::Freedraw: paintInk(painter, element); break;
    case ElementType::Text: paintText(painter, element); break;
    case ElementType::Image: {
        const QImage loaded = pictures.files.value(element.fileId());
        paintImage(painter, element, loaded.isNull() ? embeddedPicture(scene, element.fileId()) : loaded);
        break;
    }
    case ElementType::Frame:
        paintShape(painter, element, paper);
        paintText(painter, nameOf(element));
        break;
    case ElementType::Arrow: cutLabel(painter, element, visible); [[fallthrough]];
    default: paintShape(painter, element, paper);
    }
}

QHash<QString, Element> framesAmong(const QList<Element> &visible) {
    QHash<QString, Element> frames;
    for (const Element &element : visible)
        if (element.type() == ElementType::Frame) frames.insert(element.id(), element);
    return frames;
}

// Clips to the element's frame and tells its opacity there.
qreal framed(QPainter &painter, const Element &element, const QHash<QString, Element> &frames) {
    const auto frame = frames.constFind(element.frameId());
    if (frame == frames.constEnd()) return element.opacity();
    painter.setClipPath(frame->outline(), Qt::IntersectClip);
    return element.opacity() * frame->opacity();
}

} // namespace

void paintSheet(QPainter &painter, const QRectF &bounds, qreal opacity, const std::function<void(QPainter &)> &paint) {
    if (opacity >= 1) return paint(painter);
    const QTransform toDevice = painter.combinedTransform();
    const QRectF shown = painter.hasClipping() ? bounds & painter.clipBoundingRect() : bounds;
    const QRect area =
        toDevice.mapRect(shown).toAlignedRect() & QRect(0, 0, painter.device()->width(), painter.device()->height());
    if (area.isEmpty()) return;
    QImage sheet(area.size(), QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::transparent);
    QPainter onSheet(&sheet);
    onSheet.setRenderHints(painter.renderHints());
    onSheet.setTransform(toDevice * QTransform::fromTranslate(-area.x(), -area.y()));
    paint(onSheet);
    onSheet.end();
    painter.save();
    painter.setTransform(toDevice.inverted(), true);
    painter.setOpacity(painter.opacity() * opacity);
    painter.drawImage(area.topLeft(), sheet);
    painter.restore();
}

void paintScene(QPainter &painter, const Scene &scene, const QTransform &toPainter, const Pictures &pictures) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(toPainter, true);
    const bool clipped = painter.hasClipping();
    const QRectF clip = painter.clipBoundingRect();
    const QList<Element> visible = scene.visible();
    const QHash<QString, Element> frames = framesAmong(visible);
    for (const Element &element : visible) {
        const QRectF bounds = paintedBounds(element);
        if (clipped && !clip.intersects(bounds)) continue;
        painter.save();
        const qreal opacity = framed(painter, element, frames);
        paintSheet(painter, bounds, opacity,
                   [&](QPainter &on) { paintElement(on, element, scene, visible, pictures); });
        painter.restore();
    }
    painter.restore();
}

QColor colorAt(const Scene &scene, QPointF point, qreal radius, const Pictures &pictures) {
    const QList<Element> visible = scene.visible();
    const QHash<QString, Element> frames = framesAmong(visible);
    const QRectF spot(point - QPointF(1, 1), QSizeF(2, 2));
    QImage dot(1, 1, QImage::Format_RGB32);
    dot.fill(Qt::white);
    QPainter painter(&dot);
    painter.translate(QPointF(0.5, 0.5) - point);
    painter.fillRect(spot, scene.background());
    for (const Element &element : visible) {
        const QRectF reached = paintedBounds(element).adjusted(-radius, -radius, radius, radius);
        if (element.type() == ElementType::Unknown || !reached.contains(point)) continue;
        painter.save();
        const qreal opacity = framed(painter, element, frames);
        paintSheet(painter, spot, opacity, [&](QPainter &on) {
            if (element.type() == ElementType::Image) return paintElement(on, element, scene, visible, pictures);
            if (element.isFilled() && element.outline().contains(point)) on.fillRect(spot, element.backgroundColor());
            Element lines = element;
            lines.json["backgroundColor"] = "transparent";
            if (touches(lines, {point}, radius)) return on.fillRect(spot, element.strokeColor());
            // Arrowheads, pressed ink and sloppy lines reach further.
            paintElement(on, lines, scene, visible, pictures);
        });
        painter.restore();
    }
    return dot.pixelColor(0, 0);
}

QRectF paintedBounds(const Element &element) {
    const qreal width = element.strokeWidth();
    // Excalifont's accents and tails reach out of their box.
    const qreal overhang = element.type() == ElementType::Text ? 0.25 * element.fontSize() : 0;
    // Half the widest ink, the widest arrowhead or a label's gap.
    const qreal reach = element.type() == ElementType::Freedraw ? 4.25 * width
                        : element.type() == ElementType::Arrow  ? 15 + width
                        : !element.containerId().isEmpty()      ? std::max({width, labelGap, overhang})
                                                                : std::max(width, overhang);
    const qreal name = element.type() == ElementType::Frame ? frameNameHeight : 0;
    // A corner that strays, and between corners a bow that strays twice.
    const qreal sloppy = 2.5 * stray * roughnessOf(element);
    return element.bounds().adjusted(-reach - sloppy, -reach - name - sloppy, reach + sloppy, reach + sloppy);
}

} // namespace excalidraw
