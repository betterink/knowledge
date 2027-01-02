#pragma once
#include "ApiModels.h"
#include "InkStore.h"
#include "PageConversion.h"

template <class T> T id(const char *name) { return T{QUuid::createUuidV5(QUuid(), QString(name))}; }
inline QString text(const QUuid &uuid) { return uuid.toString(QUuid::WithoutBraces); }

inline const GroupId G = id<GroupId>("g"), H = id<GroupId>("h"), K = id<GroupId>("k");
inline const StrokeId A = id<StrokeId>("a"), B = id<StrokeId>("b"), C = id<StrokeId>("c");
inline const QString path = "Notes/A b.md", hash = "5ad9", source = "Ship 😀 Friday, review Friday.\n";

inline void draw(InkStore &ink, const StrokeId &stroke, const GroupId &group) {
    ink.draw({{"id", text(stroke.uuid)}, {"sourceHash", hash}}, text(group.uuid));
}

// Group G holds A and B; group H holds C.
inline void drawBoth(InkStore &ink) {
    draw(ink, A, G);
    draw(ink, B, G);
    draw(ink, C, H);
}

// Strikes "Friday, review" out of source.
inline void strike(InkStore &ink, const GroupId &group, const QString &placedOn = hash) {
    ink.restrike({}, {QJsonObject{{"groupId", text(group.uuid)}, {"start", 8}, {"end", 22}, {"placedOn", placedOn}}});
}

// Shows a revision of the note and its ink.
inline void show(PageConversion &page, InkStore &ink, const QString &markdown = source,
                 const QString &revision = hash) {
    page.setInkStore(&ink);
    page.setProperty("notePath", path);
    page.setProperty("sourceHash", revision);
    page.setProperty("source", markdown);
}

// A group's evidence; each stroke's samples start at x.
inline api::InkGroup evidence(const GroupId &group, const std::vector<StrokeId> &strokes, double x = 1.25) {
    api::InkGroup shown{text(group.uuid), 0, {}, {}, {{0, 0, 9, 9}, 2, {"aW5r"}, {"cGFnZQ=="}}};
    for (const StrokeId &stroke : strokes)
        shown.strokes.push_back({text(stroke.uuid), {{x, 2.5, 0, 0.4}, {x + 1, 3.5, 12, 0.6}}});
    return shown;
}
