#include "SceneLibrary.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QSet>
#include <algorithm>

namespace excalidraw {
namespace {

// Version 1 items are bare lists of elements.
QJsonArray itemsOf(const QJsonObject &library) {
    const QJsonValue items = library["libraryItems"];
    return (items.isArray() ? items : library["library"]).toArray();
}

QJsonArray elementsOf(const QJsonValue &item) { return (item.isArray() ? item : item["elements"]).toArray(); }

QString idOf(const QJsonValue &item) {
    const QString id = item["id"].toString();
    if (!id.isEmpty()) return id;
    const QByteArray elements = QJsonDocument(elementsOf(item)).toJson(QJsonDocument::Compact);
    return QCryptographicHash::hash(elements, QCryptographicHash::Sha1).toHex();
}

QHash<QString, QJsonValue> byId(const Library &library) {
    QHash<QString, QJsonValue> items;
    for (const QJsonValue &item : itemsOf(library.json))
        items.insert(idOf(item), item);
    return items;
}

QJsonObject naming(QJsonObject image, const QString &path) {
    QJsonObject data = image["customData"].toObject();
    data["vaultPath"] = path;
    image["customData"] = data;
    return image;
}

// The library as version 2 with these items.
Library holding(Library library, const QJsonArray &items) {
    library.json.remove("library");
    library.json["type"] = "excalidrawlib";
    library.json["version"] = 2;
    library.json["libraryItems"] = items;
    return library;
}

} // namespace

QList<LibraryItem> Library::items() const {
    QList<LibraryItem> items;
    for (const QJsonValue &each : itemsOf(json)) {
        LibraryItem item{{}, idOf(each), each["name"].toString()};
        for (const QJsonValue &element : elementsOf(each))
            if (!element["isDeleted"].toBool()) item.elements.append({element.toObject()});
        if (!item.elements.isEmpty()) items.append(item);
    }
    return items;
}

QVariantMap Library::files() const {
    QVariantMap files;
    for (const LibraryItem &item : items())
        for (const Element &element : item.elements)
            if (const QString path = vaultPath(element); !path.isEmpty() && !files.contains(element.fileId()))
                files.insert(element.fileId(), path);
    return files;
}

QList<LibraryItem> Library::matching(const QString &words) const {
    QList<LibraryItem> found = items();
    found.removeIf([sought = words.trimmed()](const LibraryItem &item) {
        return !item.name.contains(sought, Qt::CaseInsensitive);
    });
    return found;
}

Library Library::shownWith(const Pictures &pictures) const { return {json, pictures}; }

Library Library::without(const QString &id) const {
    QJsonArray items;
    for (const QJsonValue &item : itemsOf(json))
        if (idOf(item) != id) items.append(item);
    return items == itemsOf(json) ? *this : holding(*this, items);
}

Library Library::renamed(const QString &id, const QString &name) const {
    QJsonArray items;
    for (const QJsonValue &each : itemsOf(json)) {
        QJsonObject item = each.isArray() ? QJsonObject{{"elements", each}} : each.toObject();
        item["id"] = id;
        if (const QString words = name.simplified(); words.isEmpty()) item.remove("name");
        else item["name"] = words;
        items.append(idOf(each) == id ? item : each);
    }
    return holding(*this, items);
}

std::optional<Library> parseLibrary(const QString &json) {
    const QJsonObject library = QJsonDocument::fromJson(json.toUtf8()).object();
    return library["type"] == "excalidrawlib" ? std::optional(Library{library}) : std::nullopt;
}

QString toJson(const Library &library) {
    return QString::fromUtf8(QJsonDocument(library.json).toJson(QJsonDocument::Compact));
}

QString vaultPath(const Element &element) { return element.json["customData"]["vaultPath"].toString(); }

bool isCollectable(const QList<Element> &elements) {
    return !elements.isEmpty() && std::none_of(elements.begin(), elements.end(), [](const Element &element) {
        const QJsonValue type = element.json["type"];
        return type == "iframe" || type == "embeddable";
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
    return holding(library, items);
}

std::optional<Library> withFiles(const Library &before, const Library &after, const QVariantMap &files) {
    const auto known = byId(before);
    QJsonArray items;
    for (const QJsonValue &each : itemsOf(after.json)) {
        if (known.contains(idOf(each))) {
            items.append(each);
            continue;
        }
        QJsonObject item = each.toObject();
        QJsonArray elements;
        for (const QJsonValue &element : elementsOf(each)) {
            const QString path = files.value(element["fileId"].toString()).toString();
            if (element["type"] != "image") elements.append(element);
            else if (path.isEmpty()) return std::nullopt;
            else elements.append(naming(element.toObject(), path));
        }
        item["elements"] = elements;
        items.append(item);
    }
    return holding(after, items);
}

Library merged(const Library &base, const Library &mine, const Library &theirs) {
    const auto before = byId(base), after = byId(mine), there = byId(theirs);
    QJsonArray items;
    for (const QJsonValue &item : itemsOf(mine.json))
        if (!before.contains(idOf(item)) && !there.contains(idOf(item))) items.append(item);
    for (const QJsonValue &item : itemsOf(theirs.json)) {
        const auto was = before.find(idOf(item)), is = after.find(idOf(item));
        if (was == before.end() || (is != after.end() && *is == *was)) items.append(item);
        else if (is != after.end()) items.append(*is);
    }
    return items == itemsOf(theirs.json) ? theirs : holding(theirs, items);
}

Library joined(const QList<Library> &libraries) {
    QJsonArray items;
    QSet<QString> ids;
    for (const Library &library : libraries)
        for (const QJsonValue &item : itemsOf(library.json)) {
            if (ids.contains(idOf(item))) continue;
            ids.insert(idOf(item));
            items.append(item);
        }
    return holding({}, items);
}

QList<Library> split(const QList<Library> &libraries, const Library &edited) {
    const auto before = byId(joined(libraries)), now = byId(edited);
    QList<Library> after;
    for (const Library &library : libraries) {
        QJsonArray items;
        for (const QJsonValue &item : itemsOf(edited.json))
            if (after.isEmpty() && !before.contains(idOf(item))) items.append(item);
        for (const QJsonValue &item : itemsOf(library.json))
            if (const auto is = now.find(idOf(item)); is != now.end())
                items.append(item == before[idOf(item)] ? *is : item);
        after.append(items == itemsOf(library.json) ? library : holding(library, items));
    }
    return after;
}

} // namespace excalidraw
