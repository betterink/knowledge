#include "InkStore.h"

QVariantList InkStore::strokes() const {
    QVariantList strokes;
    for (const auto &[id, stroke] : m_ink.strokes) {
        QJsonObject capture = stroke.capture;
        capture["id"] = id.uuid.toString(QUuid::WithoutBraces);
        capture["groupId"] = stroke.groupId.uuid.toString(QUuid::WithoutBraces);
        strokes << capture.toVariantMap();
    }
    return strokes;
}

void InkStore::draw(const QJsonObject &capture, const QString &groupId) {
    const StrokeId id{QUuid::fromString(capture["id"].toString())};
    dispatch(Draw{{id, GroupId{QUuid::fromString(groupId)}, capture["sourceHash"].toString(), capture}});
}

void InkStore::erase(const QStringList &strokeIds) {
    Erase erase;
    for (const QString &id : strokeIds)
        erase.strokeIds.insert(StrokeId{QUuid::fromString(id)});
    dispatch(erase);
}

void InkStore::dispatch(const InkAction &action) {
    InkState next = reduce(m_ink, action);
    if (next == m_ink) return;
    m_ink = std::move(next);
    emit changed();
}
