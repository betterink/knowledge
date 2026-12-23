#include "InkGeometry.h"
#include "TestSupport.h"
#include <QtCore/QStringList>
#include <algorithm>

namespace {

const QList<QPointF> square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
const QList<geometry::Block> column = {{"a", {0, 0, 100, 20}}, {"b", {0, 40, 100, 20}}, {"c", {0, 40, 50, 20}}};

// A painted line of 10-wide glyphs, 20 tall.
struct Line {
    qsizetype start, end;
    QPointF origin;
};
using Lines = QList<Line>;

const Lines oneLine = {{0, 20, {0, 0}}};
const Lines twoLines = {{0, 20, {0, 0}}, {20, 40, {0, 20}}};
// Strikes the word at offsets [5, 11).
const QList<QPointF> strike = {{52, 10}, {62, 10}, {72, 10}, {82, 10}, {92, 10}, {102, 10}};
// Runs down through both lines.
const QList<QPointF> descent = {{52, 5}, {52, 15}, {52, 25}, {52, 35}};

qreal gap(const Line &line, QPointF point) {
    return std::max({line.origin.y() - point.y(), point.y() - line.origin.y() - 20, 0.0});
}

// Glyphs are text; everything else is margin of the nearest line.
geometry::ProbeAt probeIn(const Lines &lines) {
    return [lines](QPointF point) -> std::optional<geometry::Probe> {
        if (lines.isEmpty()) return std::nullopt;
        const Line &line = *std::min_element(
            lines.begin(), lines.end(), [&](const Line &a, const Line &b) { return gap(a, point) < gap(b, point); });
        const qreal x = point.x() - line.origin.x();
        if (gap(line, point) > 0 || x < 0 || x > 10 * (line.end - line.start))
            return geometry::MarginHit{line.start, line.origin};
        const qsizetype offset = line.start + qRound(x / 10);
        const auto affinity = offset == line.end ? TextAnchor::Affinity::Before : TextAnchor::Affinity::After;
        return geometry::TextHit{offset, affinity, line.origin + QPointF(10 * (offset - line.start), 0)};
    };
}

// A text anchor's caret, or a margin anchor's line origin.
geometry::Place placeIn(const Lines &lines) {
    return [lines](const Anchor &anchor) -> std::optional<QPointF> {
        const auto *text = std::get_if<TextAnchor>(&anchor);
        const qsizetype offset = text ? text->offset : std::get<MarginAnchor>(anchor).lineOffset;
        const bool before = text && text->affinity == TextAnchor::Affinity::Before;
        const auto line = std::find_if(lines.begin(), lines.end(), [&](const Line &each) {
            return before ? each.start < offset && offset <= each.end : each.start <= offset && offset < each.end;
        });
        if (line == lines.end()) return std::nullopt;
        return line->origin + QPointF(text ? 10 * (offset - line->start) : 0, 0);
    };
}

// Anchors each point as it arrives, against lines.
QList<geometry::Sample> capture(const QList<QPointF> &points, const Lines &lines) {
    QList<geometry::Sample> samples;
    for (const QPointF point : points) {
        const std::optional<Anchor> previous = samples.isEmpty() ? std::nullopt : samples.last().anchor;
        samples.append({{point, 0.5}, geometry::anchorSample(point, previous, probeIn(lines), placeIn(lines))});
    }
    return samples;
}

// T for text, M and its line for margin, - for none.
QString kinds(const QList<geometry::Sample> &samples) {
    QStringList result;
    for (const geometry::Sample &sample : samples) {
        const auto *margin = sample.anchor ? std::get_if<MarginAnchor>(&*sample.anchor) : nullptr;
        result.append(!sample.anchor ? "-" : margin ? QString("M%1").arg(margin->lineOffset) : "T");
    }
    return result.join(' ');
}

QList<QPointF> positions(const QList<geometry::InkPoint> &path) {
    QList<QPointF> result;
    for (const geometry::InkPoint &point : path)
        result.append(point.at);
    return result;
}

QList<QPointF> shifted(QList<QPointF> points, QPointF by) {
    for (QPointF &point : points)
        point += by;
    return points;
}

void polygon() {
    check(geometry::insidePolygon({5, 5}, square), "a point inside a square is inside");
    check(!geometry::insidePolygon({15, 5}, square), "a point right of a square is outside");
    check(!geometry::insidePolygon({5, -1}, square), "a point above a square is outside");
    check(!geometry::insidePolygon({5, 5}, {}), "nothing is inside an empty polygon");
}

void anchors() {
    const auto inside = geometry::anchor({30, 10}, column);
    check(inside && inside->id == "a" && inside->offset == QPointF(30, 10), "a point anchors to the block it is in");
    const auto between = geometry::anchor({30, 35}, column);
    check(between && between->id == "b" && between->offset == QPointF(30, -5),
          "a point between blocks anchors to the nearer one");
    const auto tie = geometry::anchor({30, 50}, column);
    check(tie && tie->id == "b", "the first of equally near blocks wins");
    check(!geometry::anchor({30, 10}, {}), "no blocks gives no anchor");
}

void erasing() {
    const QList<QPointF> stroke = {{0, 0}, {100, 0}};
    check(geometry::hits({{50, -10}, {50, 10}}, stroke, 1), "an eraser crossing a stroke hits it");
    check(geometry::hits({{50, 5}}, stroke, 6), "an eraser tap within the radius hits");
    check(!geometry::hits({{50, 5}}, stroke, 4), "an eraser tap beyond the radius misses");
    check(!geometry::hits({{0, 20}, {100, 20}}, stroke, 10), "a parallel eraser beyond the radius misses");
    check(geometry::hits({{100, 3}}, {{100, 0}}, 3), "a one-point stroke is hit at the radius");
    check(!geometry::hits({}, stroke, 10), "an empty eraser hits nothing");
}

void paths() {
    const geometry::Stroke stroke{"s",
                                  {{{1, 1}, 0.5}, {{2, 2}, 0.4}, {{3, 3}, 0.3}, {{4, 4}, 0.2}},
                                  {geometry::Anchor{"a", {1, 1}}, geometry::Anchor{"gone", {0, 0}}, std::nullopt}};
    const auto drawn = geometry::strokePaths(stroke, {{"a", QRectF(10, 20, 50, 50)}});
    check(drawn.size() == 2 && drawn[0].size() == 1 && drawn[1].size() == 2,
          "a point whose block is not laid out splits the path");
    check(drawn.value(0).value(0).at == QPointF(11, 21) && drawn.value(0).value(0).pressure == 0.5,
          "an anchored point moves with its block and keeps its pressure");
    check(drawn.value(1).value(0).at == QPointF(3, 3) && drawn.value(1).value(1).at == QPointF(4, 4),
          "unanchored points draw where they were captured");
    check(geometry::strokePaths({"e", {}, {}}, {}).isEmpty(), "an empty stroke draws nothing");
}

void followingText() {
    const auto samples = capture(strike, oneLine);
    check(kinds(samples) == "T T T T T T", "a strike along a word anchors to text");
    const auto still = geometry::placeStroke(samples, placeIn(oneLine), 1);
    check(still.size() == 1 && positions(still.value(0)) == strike,
          "a strike draws where it was captured while the layout holds");
    const auto moved = geometry::placeStroke(samples, placeIn({{0, 20, {30, 100}}}), 1);
    check(moved.size() == 1 && positions(moved.value(0)) == shifted(strike, {30, 100}),
          "a strike follows its word when the word moves");
    check(moved.value(0).value(0).pressure == 0.5, "a placed sample keeps its pressure");
    const auto rewrapped = geometry::placeStroke(samples, placeIn({{0, 8, {0, 0}}, {8, 20, {0, 20}}}), 1);
    check(rewrapped.size() == 2, "a wrap through the word breaks the strike once");
    check(positions(rewrapped.value(0)) == QList<QPointF>{{52, 10}, {62, 10}, {72, 10}}
              && positions(rewrapped.value(1)) == QList<QPointF>{{2, 30}, {12, 30}, {22, 30}},
          "each half follows its line and no segment crosses the gap");
}

void lineEnd() {
    const QList<QPointF> points = {{198, 5}};
    const auto drawn = geometry::placeStroke(capture(points, twoLines), placeIn(twoLines), 1);
    check(positions(drawn.value(0)) == points, "a sample at a line's end stays there, not at the next line's start");
}

void crossingLines() {
    const auto samples = capture(descent, twoLines);
    const auto moved = geometry::placeStroke(samples, placeIn({{0, 20, {30, 100}}, {20, 40, {30, 120}}}), 1);
    check(moved.size() == 1 && positions(moved.value(0)) == shifted(descent, {30, 100}),
          "a gesture across two lines that move together stays whole");
    const auto nudged = placeIn({{0, 20, {0, 0}}, {20, 40, {3, 20}}});
    const auto within = geometry::placeStroke(samples, nudged, 5);
    check(within.size() == 1, "a change under the tolerance does not break the path");
    const auto beyond = geometry::placeStroke(samples, nudged, 2);
    check(beyond.size() == 2, "the same change over the tolerance breaks the path");
}

void unplaced() {
    const auto samples = capture({{52, 10}, {62, 10}, {62, 30}, {72, 10}, {82, 10}}, twoLines);
    const auto drawn = geometry::placeStroke(samples, placeIn(oneLine), 100);
    check(drawn.size() == 2 && positions(drawn.value(0)) == QList<QPointF>{{52, 10}, {62, 10}}
              && positions(drawn.value(1)) == QList<QPointF>{{72, 10}, {82, 10}},
          "a sample whose text is not laid out ends the path at any tolerance");
}

void marginRuns() {
    const Lines three = {{0, 10, {0, 0}}, {10, 20, {0, 20}}, {20, 30, {0, 40}}};
    const QList<QPointF> loop = {{-20, 5}, {-10, 30}, {-20, 55}, {-30, 30}, {-21, 6}};
    const auto samples = capture(loop, three);
    check(kinds(samples) == "M0 M0 M0 M0 M0", "a margin loop over three lines is one run on its first line");
    const auto rewrapped = geometry::placeStroke(samples, placeIn({{0, 15, {0, 100}}, {15, 30, {0, 120}}}), 1);
    check(rewrapped.size() == 1 && positions(rewrapped.value(0)) == shifted(loop, {0, 100}),
          "a margin loop keeps its exact shape after its lines re-wrap");
    const Lines lines = {{0, 20, {0, 0}}, {20, 40, {0, 20}}, {40, 60, {0, 40}}};
    const auto mixed =
        capture({{52, 10}, {62, 10}, {-10, 10}, {-10, 30}, {-10, 50}, {52, 50}, {62, 50}, {-10, 50}}, lines);
    check(kinds(mixed) == "T T M0 M0 M0 T T M40", "text, margin, text samples make two text runs and one margin run");
}

void marginLineGone() {
    const Lines scrolled = {{20, 40, {0, 20}}};
    const auto first = geometry::anchorSample({-10, 10}, std::nullopt, probeIn(twoLines), placeIn(twoLines));
    const auto second = geometry::anchorSample({-10, 30}, first, probeIn(scrolled), placeIn(scrolled));
    check(first == Anchor{MarginAnchor{0, -10, 10}} && second == Anchor{MarginAnchor{20, -10, 10}},
          "a margin run whose line is no longer laid out takes the nearest line");
}

void layoutChangeWhileDrawing() {
    const Lines before = oneLine;
    const Lines after = {{0, 20, {0, 100}}};
    const auto first = geometry::anchorSample({-10, 10}, std::nullopt, probeIn(before), placeIn(before));
    const auto second = geometry::anchorSample({-10, 12}, first, probeIn(after), placeIn(after));
    const auto drawn =
        geometry::placeStroke({{{{-10, 10}, 0.5}, first}, {{{-10, 12}, 0.5}, second}}, placeIn(after), 1);
    check(drawn.size() == 2 && positions(drawn.value(0)) == QList<QPointF>{{-10, 110}}
              && positions(drawn.value(1)) == QList<QPointF>{{-10, 12}},
          "margin ink drawn after its line moved stays where it was drawn");
}

void unanchored() {
    const QList<QPointF> points = {{5, 5}, {15, 25}};
    const auto samples = capture(points, {});
    const auto drawn = geometry::placeStroke(samples, placeIn(twoLines), 1);
    check(kinds(samples) == "- -" && drawn.size() == 1 && positions(drawn.value(0)) == points,
          "unanchored samples draw where they were captured");
    const auto empty = geometry::placeStroke({}, placeIn(twoLines), 1);
    check(empty.isEmpty(), "an empty stroke places nothing");
}

} // namespace

int main() {
    polygon();
    anchors();
    erasing();
    paths();
    followingText();
    lineEnd();
    crossingLines();
    unplaced();
    marginRuns();
    marginLineGone();
    layoutChangeWhileDrawing();
    unanchored();
    return failures == 0 ? 0 : 1;
}
