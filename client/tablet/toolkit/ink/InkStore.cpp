#include "InkStore.h"

namespace {

// Legacy block anchors and nulls parse as unanchored.
std::optional<Anchor> toAnchor(const QJsonObject &json) {
    const qreal dx = json["dx"].toDouble(), dy = json["dy"].toDouble();
    const auto affinity =
        json["affinity"].toString() == "before" ? TextAnchor::Affinity::Before : TextAnchor::Affinity::After;
    if (json["kind"].toString() == "text") return TextAnchor{json["offset"].toInt(), affinity, dx, dy};
    if (json["kind"].toString() == "margin") return MarginAnchor{json["lineOffset"].toInt(), dx, dy};
    return std::nullopt;
}

QJsonObject toJson(const Anchor &anchor) {
    if (const auto *text = std::get_if<TextAnchor>(&anchor))
        return {{"kind", "text"},
                {"offset", qint64(text->offset)},
                {"affinity", text->affinity == TextAnchor::Affinity::Before ? "before" : "after"},
                {"dx", text->dx},
                {"dy", text->dy}};
    const auto &margin = std::get<MarginAnchor>(anchor);
    return {{"kind", "margin"}, {"lineOffset", qint64(margin.lineOffset)}, {"dx", margin.dx}, {"dy", margin.dy}};
}

} // namespace

QVariantList InkStore::strokes() const {
    QVariantList strokes;
    for (const auto &[id, stroke] : m_ink.strokes) {
        QJsonObject capture = stroke.capture;
        capture["id"] = id.uuid.toString(QUuid::WithoutBraces);
        capture["groupId"] = stroke.groupId.uuid.toString(QUuid::WithoutBraces);
        capture["sourceHash"] = stroke.drawnOn;
        QJsonArray anchors = stroke.capture["anchors"].toArray();
        for (size_t i = 0; i < stroke.anchors.size(); ++i)
            if (stroke.anchors[i]) anchors[qsizetype(i)] = toJson(*stroke.anchors[i]);
        if (!stroke.anchors.empty()) capture["anchors"] = anchors;
        strokes << capture.toVariantMap();
    }
    return strokes;
}

void InkStore::draw(const QJsonObject &capture, const QString &groupId) {
    const StrokeId id{QUuid::fromString(capture["id"].toString())};
    std::vector<std::optional<Anchor>> anchors;
    for (const QJsonValue &anchor : capture["anchors"].toArray())
        anchors.push_back(toAnchor(anchor.toObject()));
    dispatch(Draw{{id, GroupId{QUuid::fromString(groupId)}, capture["sourceHash"].toString(), capture, anchors}});
}

void InkStore::erase(const QStringList &strokeIds) {
    Erase erase;
    for (const QString &id : strokeIds)
        erase.strokeIds.insert(StrokeId{QUuid::fromString(id)});
    dispatch(erase);
}

void InkStore::rebase(const QString &from, const QString &to, const QJsonArray &splices) {
    Rebase rebase{from, to, {}};
    for (const QJsonValue &value : splices) {
        const QJsonObject splice = value.toObject();
        rebase.splices.push_back({splice["start"].toInt(), splice["end"].toInt(), splice["length"].toInt()});
    }
    dispatch(rebase);
}

void InkStore::markStale(const QString &groupId, const QString &reason) {
    dispatch(MarkStale{GroupId{QUuid::fromString(groupId)}, reason});
}

void InkStore::dispatch(const InkAction &action) {
    InkState next = reduce(m_ink, action);
    if (next == m_ink) return;
    m_ink = std::move(next);
    emit changed();
}
