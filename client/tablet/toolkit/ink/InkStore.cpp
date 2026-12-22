#include "InkStore.h"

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

namespace {

QString toName(Stale::Reason reason) {
    switch (reason) {
    case Stale::Reason::TextDeleted: return "textDeleted";
    case Stale::Reason::TextRewritten: return "textRewritten";
    case Stale::Reason::LayoutSplit: return "layoutSplit";
    case Stale::Reason::SourceReplaced: return "sourceReplaced";
    }
    Q_UNREACHABLE_RETURN(QString());
}

} // namespace

QVariantList InkStore::strokes() const {
    QVariantList strokes;
    for (const auto &[id, stroke] : m_ink.strokes) {
        QJsonObject capture = stroke.capture;
        capture["id"] = id.uuid.toString(QUuid::WithoutBraces);
        capture["groupId"] = stroke.groupId.uuid.toString(QUuid::WithoutBraces);
        capture["sourceHash"] = stroke.placedOn;
        capture["drawnOn"] = stroke.drawnOn;
        QJsonArray anchors = stroke.capture["anchors"].toArray();
        for (size_t i = 0; i < stroke.anchors.size(); ++i)
            if (stroke.anchors[i]) anchors[qsizetype(i)] = toJson(*stroke.anchors[i]);
        if (!stroke.anchors.empty()) capture["anchors"] = anchors;
        if (const auto *stale = std::get_if<Stale>(&m_ink.groups.at(stroke.groupId).phase))
            capture["stale"] = toName(stale->reason);
        strokes << capture.toVariantMap();
    }
    return strokes;
}

QStringList InkStore::outstanding() const {
    QStringList hashes;
    if (!m_shown.isEmpty()) hashes << m_shown;
    for (const auto &[id, stroke] : m_ink.strokes)
        hashes << stroke.placedOn;
    hashes.removeDuplicates();
    return hashes;
}

void InkStore::draw(const QJsonObject &capture, const QString &groupId, bool localOnly) {
    const StrokeId id{QUuid::fromString(capture["id"].toString())};
    std::vector<std::optional<Anchor>> anchors;
    for (const QJsonValue &anchor : capture["anchors"].toArray())
        anchors.push_back(toAnchor(anchor.toObject()));
    dispatch(
        Draw{{id, GroupId{QUuid::fromString(groupId)}, capture["sourceHash"].toString(), capture, anchors}, localOnly});
}

void InkStore::erase(const QStringList &strokeIds) {
    Erase erase;
    for (const QString &id : strokeIds)
        erase.strokeIds.insert(StrokeId{QUuid::fromString(id)});
    dispatch(erase);
}

// Drops transformations whose splices are unsorted, overlapping or negative.
void InkStore::rebase(const QString &from, const QString &to, const QJsonArray &splices, const QStringList &applied) {
    Rebase rebase{from, to, {}, {}};
    qsizetype end = 0;
    for (const QJsonValue &value : splices) {
        const QJsonObject json = value.toObject();
        const Splice splice{json["start"].toInt(), json["end"].toInt(), json["length"].toInt()};
        if (splice.start < end || splice.end < splice.start || splice.length < 0) return;
        end = splice.end;
        rebase.splices.push_back(splice);
    }
    for (const QString &id : applied)
        rebase.applied.insert(ProposalId{id});
    dispatch(rebase);
}

void InkStore::markLayoutSplit(const QString &groupId) {
    dispatch(MarkStale{GroupId{QUuid::fromString(groupId)}, Stale::Reason::LayoutSplit});
}

void InkStore::dispatch(const InkAction &action) {
    InkState next = reduce(m_ink, action);
    if (next == m_ink) return;
    m_ink = std::move(next);
    emit changed();
}
