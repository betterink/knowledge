#pragma once
#include "ApiModels.h"
#include "InkStore.h"

template <class T> T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }
inline QString text(const QUuid &uuid) { return uuid.toString(QUuid::WithoutBraces); }

inline const GroupId G = id<GroupId>("g"), H = id<GroupId>("h");
inline const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
inline const QString path = "Notes/A b.md", hash = "5ad9";

inline void draw(InkStore &ink, const StrokeId &stroke, const GroupId &group) {
    ink.draw({{"id", text(stroke.uuid)}, {"sourceHash", hash}}, text(group.uuid));
}

// Group G holds A and B; group H holds C.
inline void drawBoth(InkStore &ink) {
    draw(ink, A, G);
    draw(ink, B, G);
    draw(ink, C, H);
}

// A group's evidence; each stroke's samples start at x.
inline api::InkGroup evidence(const GroupId &group, const std::vector<StrokeId> &strokes, double x = 1.25) {
    api::InkGroup shown{text(group.uuid), 0, {}, {}, {{0, 0, 9, 9}, 2, {"aW5r"}, {"cGFnZQ=="}}};
    for (const StrokeId &stroke : strokes)
        shown.strokes.push_back({text(stroke.uuid), {{x, 2.5, 0, 0.4}, {x + 1, 3.5, 12, 0.6}}});
    return shown;
}
