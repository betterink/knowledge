#include "InkGeometry.h"
#include "TestSupport.h"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>
#include <algorithm>

namespace {

const QList<QPointF> square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};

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
        samples.append({{point, 0.5, double(samples.size())},
                        geometry::anchorSample(point, previous, probeIn(lines), placeIn(lines))});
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

void erasing() {
    const QList<QPointF> stroke = {{0, 0}, {100, 0}};
    check(geometry::hits({{50, -10}, {50, 10}}, stroke, 1), "an eraser crossing a stroke hits it");
    check(geometry::hits({{50, 5}}, stroke, 6), "an eraser tap within the radius hits");
    check(!geometry::hits({{50, 5}}, stroke, 4), "an eraser tap beyond the radius misses");
    check(!geometry::hits({{0, 20}, {100, 20}}, stroke, 10), "a parallel eraser beyond the radius misses");
    check(geometry::hits({{100, 3}}, {{100, 0}}, 3), "a one-point stroke is hit at the radius");
    check(!geometry::hits({}, stroke, 10), "an empty eraser hits nothing");
    QList<std::optional<QPointF>> path;
    for (int x = 0; x <= 100; x += 10)
        path.append(QPointF(x, 0));
    const auto left = [&path](const QList<QPointF> &eraser, InkPen::Eraser type = InkPen::Eraser::Rubber) {
        QString runs;
        for (const geometry::Run &run : geometry::spared(path, eraser, 5, {}, type))
            runs += QString("%1-%2 ").arg(run.begin).arg(run.end);
        return runs.trimmed();
    };
    check(left({{50, -10}, {50, 10}}) == "0-5 6-11", "an eraser takes only the points it touches");
    check(left({{45, 0}}) == "0-4 6-11", "points at the radius go");
    check(left({{-20, 0}, {12, 0}}) == "2-11", "an eraser along the start shortens the stroke");
    check(left({{85, -10}, {85, 10}}) == "0-8", "a lone point left behind goes too");
    check(left({{0, 0}, {100, 0}}).isEmpty() && left({{50, 40}}) == "0-11" && left({}) == "0-11",
          "an eraser over everything leaves nothing; one beyond the radius leaves all");
    const auto outside = [&left](const QList<QPointF> &outline) { return left(outline, InkPen::Eraser::Selection); };
    const QList<QPointF> box{{25, -20}, {65, -20}, {65, 20}, {25, 20}};
    check(outside(box) == "0-3 7-11" && outside(box + box) == "0-3 7-11",
          "an outline closes itself and takes the points inside, however often it goes around");
    check(outside({{25, -20}, {65, 20}, {65, -20}, {25, 20}}) == "0-3 7-11", "both lobes of a crossed outline count");
    check(outside({{43, -5}, {47, -5}, {47, 5}, {43, 5}}) == "0-5 5-11", "a line through an outline is cut");
    const QPointF start(21, -15), step(24, 31 / 3.);
    check(outside({{50, 0}}) == "0-11" && outside({}) == "0-11"
              && outside({start, start + step, start + 2 * step, start + 3 * step}) == "0-11",
          "a point and a straight line enclose nothing");
    path[5] = std::nullopt;
    check(left({{50, -10}, {50, 10}}) == "0-11", "a point not laid out stays");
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
    check(moved.value(0).value(5).pressure == 0.5 && moved.value(0).value(5).elapsedMs == 5,
          "a placed sample keeps its pressure and time");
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
    const auto mixed = capture({{-10, 10}, {-10, 30}, {52, 30}, {62, 30}, {-10, 50}}, lines);
    check(kinds(mixed) == "M0 M0 T T T", "margin before text is a run; margin after text keeps its text anchor");
}

void tailAfterText() {
    const QList<QPointF> overshoot = {{152, 10}, {162, 10}, {172, 10}, {182, 10},
                                      {192, 10}, {206, 10}, {218, 10}, {230, 10}};
    const auto samples = capture(overshoot, oneLine);
    check(kinds(samples) == "T T T T T T T T", "a strike past a line's end anchors its tail to the last word");
    const auto rewrapped = geometry::placeStroke(samples, placeIn({{0, 15, {0, 0}}, {15, 20, {0, 20}}}), 1);
    check(rewrapped.size() == 1 && positions(rewrapped.value(0)) == shifted(overshoot, {-150, 20}),
          "the tail follows the last word when it wraps to the next line");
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

// A level 40-wide stroke.
QList<QPointF> level(qreal x, qreal y) { return {{x, y}, {x + 40, y}}; }

// The group a stroke joins, "" for its own.
QString joined(const geometry::NewStroke &stroke, const QList<geometry::GroupedStroke> &drawn, qreal unit = 1,
               const QString &source = {}) {
    return geometry::groupFor(stroke, drawn, source, unit).value_or("");
}

void groupingByInk() {
    const QList<geometry::GroupedStroke> one = {{"a", level(0, 0), 1000, {}}};
    check(joined({level(0, -16), 90000, {}}, one) == "a", "ink within the near reach joins after any pause");
    check(joined({level(0, -17), 90000, {}}, one).isEmpty(), "ink past the near reach stays apart after a long pause");
    check(joined({level(0, -32), 90000, {}}, one, 2) == "a", "the reach grows with the unit");
    check(joined({level(94, 0), 2500, {}}, one) == "a", "ink further along the line joins after a short pause");
    check(joined({level(94, 0), 2501, {}}, one).isEmpty(), "the same ink stays apart after a longer pause");
    check(joined({level(95, 0), 2500, {{0, 3}}}, one).isEmpty(), "ink on the text past the recent reach stays apart");
    check(joined({level(0, 35), 2500, {}}, one) == "a" && joined({level(0, 36), 2500, {}}, one).isEmpty(),
          "the recent reach is shorter down the page than along it");
    check(joined({level(94, 0), 500, {}}, one).isEmpty(), "a clock that restarted makes no pause short");
    const QList<geometry::GroupedStroke> longer = {one[0], {"a", level(0, 400), 5000, {}}};
    check(joined({level(94, 0), 5100, {}}, longer) == "a", "the pause runs from the group's last stroke");
    const QList<geometry::GroupedStroke> two = {{"a", level(0, 0), 1000, {}}, {"b", level(0, 30), 2000, {}}};
    check(joined({level(0, 10), 2100, {}}, two) == "a", "the nearest ink wins over more recent ink");
    check(joined({{{20, 0}, {20, 30}}, 2100, {}}, two) == "b", "a stroke touching two groups joins the later one");
    check(joined({level(0, 0), 0, {}}, {}).isEmpty(), "the first stroke starts a group");
}

// Writing off the text flows on in one group, however wide its spaces.
void groupingByWriting() {
    const QList<geometry::GroupedStroke> word = {{"a", level(600, 0), 1000, {}}};
    check(joined({level(900, 0), 2500, {}}, word) == "a", "the next word joins across a wide space");
    check(joined({level(0, 35), 2500, {}}, word) == "a", "the next line joins from its far end");
    check(joined({level(0, 36), 2500, {}}, word).isEmpty(), "writing further down stays apart");
    check(joined({level(0, 35), 2501, {}}, word).isEmpty(), "writing after a longer pause stays apart");
    check(joined({level(0, 35), 1100, {{0, 3}}}, word).isEmpty(), "ink on the text stays apart from writing off it");
    const QList<geometry::GroupedStroke> earlier = {word[0], {"a", level(0, 200), 2000, {}}};
    check(joined({level(200, 0), 2100, {}}, earlier).isEmpty(), "writing follows the group's last stroke only");
    QList<geometry::GroupedStroke> tall = {{"a", level(600, 0), 1000, {}}, {"a", level(600, 420), 2000, {}}};
    check(joined({level(0, 450), 2100, {}}, tall) == "a", "writing joins while one capture can show the group");
    check(joined({level(0, 451), 2100, {}}, tall).isEmpty(), "writing past that height starts a group");
    check(joined({level(600, 451), 2100, {}}, tall).isEmpty(), "so does writing right below the last line");
    check(joined({level(600, 451), 2100, {{4, 8}}},
                 {{"a", level(600, 0), 1000, {{0, 3}}}, {"a", level(600, 420), 2000, {{0, 3}}}}, 1, "one two")
              == "a",
          "marks on the text have no such limit");
}

void groupingByText() {
    const QString source = "one two three\nfour";
    // Whether ink far apart joins, given each stroke's source range.
    const auto continues = [&](geometry::TextRange before, geometry::TextRange after, qreal startMs = 1100,
                               const QString &in = "one two three\nfour") {
        return joined({level(0, 27), startMs, after}, {{"a", level(300, 0), 1000, before}}, 1, in) == "a";
    };
    check(continues({4, 13}, {14, 18}), "a strike continued on the next line joins");
    check(continues({14, 18}, {4, 13}), "the continuation may come first");
    check(continues({4, 11}, {16, 18}), "words the strokes only partly cover do not separate them");
    check(continues({4, 14}, {15, 18}), "a strike may overshoot to the next word");
    check(!continues({4, 7}, {14, 18}) && !continues({4, 8}, {14, 18}) && !continues({4, 7}, {13, 18}),
          "a whole word between the strokes separates them");
    check(!continues({4, 13}, {14, 18}, 2501), "a long pause separates continued text");
    check(!continues({4, 13}, {15, 19}, 1100, "one two three\n\nfour"), "a blank line separates paragraphs");
    check(joined({level(0, 27), 1100, {}}, {{"a", level(300, 0), 1000, {{4, 13}}}}, 1, source).isEmpty(),
          "ink off the text continues none");
}

QByteArray readCase(const QString &name, const QString &file) {
    QFile input(QDir(CORPUS).filePath(name + "/" + file));
    return input.open(QIODevice::ReadOnly) ? input.readAll() : QByteArray();
}

// The source under points, from the painted words' boxes.
std::optional<geometry::TextRange> textUnder(const QList<QPointF> &points, const QJsonArray &candidates) {
    std::optional<geometry::TextRange> range;
    for (const QJsonValue &word : candidates)
        for (const QJsonValue &box : word["kind"] == "WORD" ? word["bounds"].toArray() : QJsonArray())
            for (const QPointF point : points) {
                const qreal x = (point.x() - box["x"].toDouble()) / box["width"].toDouble();
                const qreal y = (point.y() - box["y"].toDouble()) / box["height"].toDouble();
                if (x < 0 || x > 1 || y < 0 || y > 1) continue;
                const qsizetype start = word["start"].toInteger(), end = word["end"].toInteger();
                const qsizetype offset = start + qRound(x * (end - start));
                range = {range ? std::min(range->start, offset) : offset,
                         range ? std::max(range->end, offset) : offset};
            }
    return range;
}

void coverage() {
    using geometry::Layer;
    const QList<std::pair<geometry::Coverage, std::optional<Layer>>> table{
        {{0, 0, 0}, std::nullopt}, {{3, 0, 0}, Layer::Ink},    {{0, 3, 0}, Layer::Strike}, {{0, 0, 3}, Layer::Text},
        {{5, 2, 2}, Layer::Ink},   {{3, 2, 2}, Layer::Strike}, {{3, 1, 3}, Layer::Text},   {{1, 5, 4}, Layer::Strike},
        {{1, 4, 5}, Layer::Text},  {{4, 2, 2}, Layer::Ink}, // As much ink as all text.
        {{4, 0, 4}, Layer::Ink},   {{4, 4, 0}, Layer::Ink},    {{0, 3, 3}, Layer::Strike},
    };
    for (const auto &[covered, layer] : table)
        check(geometry::dominant(covered) == layer, QString("ink %1, strike %2, text %3 takes another layer")
                                                        .arg(covered.ink)
                                                        .arg(covered.strike)
                                                        .arg(covered.text));
}

struct Replayed {
    QString asked, group;
};

// Groups a case's strokes in the order drawn, by stroke ID.
QHash<QString, Replayed> replay(const QString &name) {
    QHash<QString, Replayed> replayed;
    QList<geometry::GroupedStroke> drawn;
    const QJsonDocument request = QJsonDocument::fromJson(readCase(name, "request.json"));
    const qreal scale = QJsonDocument::fromJson(readCase(name, "expected.json"))["scale"].toDouble(1);
    for (const QJsonValue &action : request["actions"].toArray())
        for (const QJsonValue &stroke : action["strokes"].toArray()) {
            const QJsonArray samples = stroke["samples"].toArray();
            QList<QPointF> points;
            for (const QJsonValue &sample : samples)
                points.append({sample["x"].toDouble(), sample["y"].toDouble()});
            const auto text = textUnder(points, action["candidates"].toArray());
            const QString id = stroke["id"].toString();
            const QString group = geometry::groupFor({points, samples.first()["elapsedMs"].toDouble(), text}, drawn,
                                                     readCase(name, "note.txt"), scale)
                                      .value_or(id);
            drawn.append({group, points, samples.last()["elapsedMs"].toDouble(), text});
            replayed.insert(id, {action["groupId"].toString(), group});
        }
    return replayed;
}

// Desktop-drawn ink cannot fit the limits for a tablet.
void corpus() {
    const QStringList names = QDir(CORPUS).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        const auto strokes = replay(name);
        check(!strokes.isEmpty(), name + " has strokes");
        const QJsonDocument expected = QJsonDocument::fromJson(readCase(name, "expected.json"));
        for (const QJsonValue &reading : expected["answer"]["acceptable"].toArray())
            for (const QJsonValue &edit : reading["edits"].toArray()) {
                QHash<QString, QString> groups;
                for (const QJsonValue &id : edit["strokeIds"].toArray()) {
                    const Replayed stroke = strokes[id.toString()];
                    if (!groups.contains(stroke.asked)) groups.insert(stroke.asked, stroke.group);
                    check(groups[stroke.asked] == stroke.group, name + " splits " + id.toString() + " from its edit");
                }
            }
    }
    const auto apart = [](const QString &name) {
        const auto strokes = replay(name);
        return strokes["s1"].group != strokes["s2"].group;
    };
    check(apart("separate-edits") && apart("interleaved-notes"), "edits in two paragraphs stay apart");
}

} // namespace

int main() {
    polygon();
    erasing();
    coverage();
    followingText();
    lineEnd();
    crossingLines();
    unplaced();
    marginRuns();
    tailAfterText();
    marginLineGone();
    layoutChangeWhileDrawing();
    unanchored();
    groupingByInk();
    groupingByWriting();
    groupingByText();
    corpus();
    return failures == 0 ? 0 : 1;
}
