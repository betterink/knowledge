#pragma once
#include "Scene.h"
#include <optional>

namespace excalidraw {

// Elements to put into drawings, as in an .excalidrawlib file.
struct Library {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawLibrary)
    // What each item puts into a drawing, the newest first.
    Q_PROPERTY(QList<excalidraw::Scene> items READ items)
public:
    // The whole file, so keys unknown here survive a save.
    QJsonObject json;

    QList<Scene> items() const;
    friend bool operator==(const Library &a, const Library &b) { return a.json == b.json; }
    friend bool operator!=(const Library &a, const Library &b) { return !(a == b); }
};

// Nothing when the text is not an Excalidraw library.
std::optional<Library> parseLibrary(const QString &json);
QString toJson(const Library &library);

// As in Excalidraw, a library takes no images.
bool isCollectable(const QList<Element> &elements);
// With these as its newest item.
Library collected(const Library &library, const QList<Element> &elements, qint64 epochMs, quint32 seed);

} // namespace excalidraw
