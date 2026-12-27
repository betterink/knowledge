#pragma once
#include "Scene.h"
#include <optional>

namespace excalidraw {

// What a library puts into a drawing at once.
struct LibraryItem : Scene {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawLibraryItem)
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(excalidraw::Scene scene READ scene)
public:
    // Made from its elements when the file has none.
    QString id;
    QString name;
    const Scene &scene() const { return *this; }
    friend bool operator==(const LibraryItem &a, const LibraryItem &b) {
        return a.id == b.id && a.name == b.name && a.scene() == b.scene();
    }
    friend bool operator!=(const LibraryItem &a, const LibraryItem &b) { return !(a == b); }
};

// Elements to put into drawings, as in an .excalidrawlib file.
struct Library {
    Q_GADGET
    QML_VALUE_TYPE(excalidrawLibrary)
    // What each item puts into a drawing, the newest first.
    Q_PROPERTY(QList<excalidraw::LibraryItem> items READ items)
public:
    // The whole file, so keys unknown here survive a save.
    QJsonObject json;

    QList<LibraryItem> items() const;
    // Those whose names hold the words, in any case.
    Q_INVOKABLE QList<excalidraw::LibraryItem> matching(const QString &words) const;
    Q_INVOKABLE excalidraw::Library without(const QString &id) const;
    // An empty name takes the item's name away.
    Q_INVOKABLE excalidraw::Library renamed(const QString &id, const QString &name) const;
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

// Theirs with what changed from base to mine, by item.
Library merged(const Library &base, const Library &mine, const Library &theirs, bool takesNew = true);
// All items in one; the first with an id counts.
Library joined(const QList<Library> &libraries);
// Takes an edited joined() apart; the first gets new items.
QList<Library> split(const QList<Library> &libraries, const Library &edited);

} // namespace excalidraw
