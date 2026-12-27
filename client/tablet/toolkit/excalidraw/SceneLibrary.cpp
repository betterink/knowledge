#include "SceneLibrary.h"
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <algorithm>

namespace excalidraw {
namespace {

// Version 1 items are bare lists of elements.
QJsonArray itemsOf(const QJsonObject &library) {
    const QJsonValue items = library["libraryItems"];
    return (items.isArray() ? items : library["library"]).toArray();
}

} // namespace

QList<Scene> Library::items() const {
    QList<Scene> scenes;
    for (const QJsonValue &item : itemsOf(json)) {
        Scene scene;
        for (const QJsonValue &element : (item.isArray() ? item : item["elements"]).toArray())
            if (!element["isDeleted"].toBool()) scene.elements.append({element.toObject()});
        if (!scene.elements.isEmpty()) scenes.append(scene);
    }
    return scenes;
}

std::optional<Library> parseLibrary(const QString &json) {
    const QJsonObject library = QJsonDocument::fromJson(json.toUtf8()).object();
    return library["type"] == "excalidrawlib" ? std::optional(Library{library}) : std::nullopt;
}

QString toJson(const Library &library) {
    return QString::fromUtf8(QJsonDocument(library.json).toJson(QJsonDocument::Compact));
}

bool isCollectable(const QList<Element> &elements) {
    return !elements.isEmpty() && std::none_of(elements.begin(), elements.end(), [](const Element &element) {
        const QJsonValue type = element.json["type"];
        return type == "image" || type == "iframe" || type == "embeddable";
    });
}

Library collected(const Library &library, const QList<Element> &elements, qint64 epochMs, quint32 seed) {
    QJsonArray copies, items = itemsOf(library.json);
    for (const Element &element : elements)
        copies.append(element.json);
    items.prepend(QJsonObject{{"id", QString::number(epochMs, 36) + QString::number(seed, 36)},
                              {"status", "unpublished"},
                              {"elements", copies},
                              {"created", epochMs}});
    Library next = library;
    next.json.remove("library");
    next.json["type"] = "excalidrawlib";
    next.json["version"] = 2;
    next.json["libraryItems"] = items;
    return next;
}

} // namespace excalidraw
