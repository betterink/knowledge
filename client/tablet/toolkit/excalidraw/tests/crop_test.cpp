#include "SceneState.h"
#include "TestApplication.h"
#include "TestSupport.h"
#include <QtCore/QJsonArray>
#include <QtGui/QPolygonF>
#include <cmath>

using namespace excalidraw;

namespace {

constexpr qint64 now = 1767225600000;
const QSizeF original(400, 200);

SceneState act(const SceneState &state, const Edit &edit) { return reduce(state, {edit, now, 7}); }

// An image at (100, 100), an arrow at its right.
SceneState picture(const QJsonObject &more = {}) {
    const QString json = R"({"elements": [
        {"id": "Imag0001", "type": "image", "x": 100, "y": 100, "width": 200, "height": 100, "angle": 0,
         "fileId": "f1", "scale": [1, 1], "crop": null, "version": 3},
        {"id": "Arrw0001", "type": "arrow", "x": 300, "y": 150, "width": 100, "height": 0,
         "points": [[0, 0], [100, 0]], "startBinding": {"elementId": "Imag0001", "focus": 0, "gap": 0}},
        {"id": "Boxx0001", "type": "rectangle", "x": 600, "y": 100, "width": 50, "height": 50}]})";
    SceneState state{parseScene(json).value(), {}, {}, {"Imag0001"}};
    for (auto each = more.begin(); each != more.end(); ++each)
        state.scene.elements[0].json[each.key()] = each.value();
    return state;
}

QJsonObject cropOf(qreal x, qreal y, qreal width, qreal height) {
    return {{"x", x},
            {"y", y},
            {"width", width},
            {"height", height},
            {"naturalWidth", original.width()},
            {"naturalHeight", original.height()}};
}

QList<qreal> boxOf(const SceneState &state) {
    const QJsonObject json = state.scene.elements[0].json;
    return {json["x"].toDouble(), json["y"].toDouble(), json["width"].toDouble(), json["height"].toDouble()};
}

// The crop as stored, or nothing for none.
QList<qreal> partOf(const SceneState &state) {
    const QJsonValue crop = state.scene.elements[0].json.value("crop");
    QList<qreal> part;
    for (const char *key : {"x", "y", "width", "height", "naturalWidth", "naturalHeight"})
        if (crop.isObject()) part.append(crop[key].toDouble());
    return part;
}

bool isNear(const QList<qreal> &a, const QList<qreal> &b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](qreal x, qreal y) { return std::abs(x - y) < 0.001; });
}

// Each result is that of cropElement in Excalidraw 0.18.1.
void cropping() {
    const auto becomes = [](const QString &what, const QJsonObject &more, Qt::Edges edges, QPointF by,
                            const QList<qreal> &box, const QList<qreal> &part) {
        const SceneState state = act(act(picture(more), StartCrop{original}), CropImage{edges, by});
        check(isNear(boxOf(state), box) && isNear(partOf(state), part), what);
    };
    const QJsonValue crop = cropOf(100, 50, 200, 100);
    const QJsonObject cropped{{"crop", crop}}, across{{"scale", QJsonArray{-1, 1}}}, down{{"scale", QJsonArray{1, -1}}};
    const Qt::Edges corner = Qt::TopEdge | Qt::LeftEdge;
    becomes("an edge cuts its side off", {}, Qt::RightEdge, {-50, 30}, {100, 100, 150, 100},
            {0, 0, 300, 200, 400, 200});
    becomes("a corner cuts off two", {}, corner, {50, 20}, {150, 120, 150, 80}, {100, 40, 300, 160, 400, 200});
    becomes("no edge leaves the picture", {}, Qt::RightEdge | Qt::BottomEdge, {40, 40}, {100, 100, 200, 100}, {});
    becomes("an edge brings back what was cut off", cropped, Qt::LeftEdge, {-30, 0}, {70, 100, 230, 100},
            {70, 50, 230, 100, 400, 200});
    becomes("as far as the picture reaches", cropped, Qt::LeftEdge, {-300, 0}, {0, 100, 300, 100},
            {0, 50, 300, 100, 400, 200});
    becomes("also down", cropped, Qt::BottomEdge, {0, 300}, {100, 100, 200, 150}, {100, 50, 200, 150, 400, 200});
    becomes("ten units stay", {}, Qt::RightEdge, {-500, 0}, {100, 100, 10, 100}, {0, 0, 20, 200, 400, 200});
    becomes("a mirrored picture loses the side that shows there", across, Qt::LeftEdge, {50, 0}, {150, 100, 150, 100},
            {0, 0, 300, 200, 400, 200});
    becomes("or gets it back", {{"crop", crop}, {"scale", across["scale"]}}, Qt::RightEdge, {300, 0},
            {100, 100, 300, 100}, {0, 50, 300, 100, 400, 200});
    becomes("so does one that is upside down", down, Qt::TopEdge, {0, 20}, {100, 120, 200, 80},
            {0, 0, 400, 160, 400, 200});
    becomes("a turned image is cut along its own side", {{"angle", M_PI_2}}, Qt::RightEdge, {0, -50},
            {125, 75, 150, 100}, {0, 0, 300, 200, 400, 200});
    becomes("and at its own corner", {{"angle", M_PI / 6}}, corner, {40, 40}, {147.3205, 127.3205, 145.359, 85.359},
            {109.282, 29.282, 290.718, 170.718, 400, 200});
    becomes("an image that shows all again has no crop", {{"crop", cropOf(0, 0, 300, 200)}}, Qt::RightEdge, {500, 0},
            {100, 100, 266.6667, 100}, {});

    const SceneState uneven = picture({{"y", 0.1}, {"width", 70}, {"height", 90}, {"crop", cropOf(30, 10, 210, 110)}});
    const SceneState cut = act(act(uneven, StartCrop{original}), CropImage{Qt::RightEdge, {-7, 0}});
    check(partOf(cut).mid(0, 2) == QList<qreal>{30, 10} && partOf(cut)[3] == 110, "what stays keeps its exact numbers");
}

void panning() {
    const auto pan = [](const QJsonObject &more, QPointF by) {
        QJsonObject cropped{{"crop", cropOf(100, 50, 200, 100)}};
        for (auto each = more.begin(); each != more.end(); ++each)
            cropped[each.key()] = each.value();
        const SceneState state = act(act(picture(cropped), StartCrop{original}), CropImage{{}, by});
        check(boxOf(state) == QList<qreal>{100, 100, 200, 100}, "the image stays while its picture moves");
        return partOf(state);
    };
    check(isNear(pan({}, {30, -20}), {70, 70, 200, 100, 400, 200}), "the picture follows the pen");
    check(isNear(pan({}, {500, -500}), {0, 100, 200, 100, 400, 200}), "until it ends");
    check(isNear(pan({{"scale", QJsonArray{-1, 1}}}, {30, 0}), {130, 50, 200, 100, 400, 200}), "also when mirrored");
    check(isNear(pan({{"angle", M_PI_2}}, {0, 30}), {70, 50, 200, 100, 400, 200}), "and when turned");
    const SceneState whole = act(picture(), StartCrop{original});
    check(act(whole, CropImage{{}, {30, 30}}) == whole, "a whole picture has nowhere to go");
}

void undoing() {
    const SceneState start = picture(), started = act(start, StartCrop{original});
    check(started.cropping && started.scene == start.scene && started.undo.isEmpty(), "starting changes nothing");
    const SceneState once = act(started, CropImage{Qt::RightEdge, {-50, 0}});
    check(isNear({once.scene.elements[1].points().first().x()}, {250}), "a bound arrow stays at its edge");
    check(once.scene.elements[0].json["version"] == 4 && once.scene.elements[2] == start.scene.elements[2],
          "only what changes is dated");
    const SceneState twice = act(act(once, CropImage{Qt::TopEdge, {0, 20}}), CropImage{{}, {0, -10}});
    check(twice.cropping && twice.undo == QList<Scene>{start.scene}, "however often the pen lands, it is one step");
    const SceneState back = act(twice, Undo{});
    check(!back.cropping && boxOf(back) == boxOf(start) && partOf(back).isEmpty() && !back.undo.size(),
          "which undo takes back and ends");
    check(partOf(act(back, Redo{})) == partOf(twice), "and redo brings back");
    const SceneState done = act(twice, ClearSelection{});
    check(!done.cropping && done.scene == twice.scene && done.undo.size() == 1, "letting go ends it");
    check(act(act(act(twice, Select{{200, 150}, 2}), StartCrop{original}), CropImage{Qt::LeftEdge, {20, 0}}).undo.size()
              == 2,
          "the next crop is a step of its own");
}

void starting() {
    SceneState box = picture(), both = picture();
    box.selection = {"Boxx0001"};
    both.selection = {"Boxx0001", "Imag0001"};
    for (const SceneState &state : {box, both})
        check(!state.image() && act(state, StartCrop{original}) == state, "only an image on its own can be cropped");
    check(act(picture(), StartCrop{{}}) == picture(), "nor one whose picture has no known size");
    check(act(picture(), CropImage{Qt::LeftEdge, {20, 0}}) == picture(), "no image is cropped before the start");
}

void keeping() {
    const QJsonObject crop = cropOf(100, 50, 200, 100);
    const SceneState large = act(picture({{"crop", crop}}), ResizeSelection{Qt::TopLeftCorner, 2, 2});
    check(boxOf(large) == QList<qreal>{100, 100, 400, 200} && large.scene.elements[0].json["crop"] == crop,
          "a cropped image keeps its crop when it is resized");
    const SceneState wider = act(act(large, StartCrop{original}), CropImage{Qt::RightEdge, {50, 0}});
    check(isNear(partOf(wider), {100, 50, 225, 100, 400, 200}), "and is then cropped at its new size");
}

} // namespace

int main(int argc, char **argv) {
    TestApplication app(argc, argv);
    cropping();
    panning();
    undoing();
    starting();
    keeping();
    return failures ? 1 : 0;
}
