#include "InkStore.h"

std::optional<Anchor> toAnchor(const QJsonObject &json) {
    if (!json["dx"].isDouble() || !json["dy"].isDouble()) return std::nullopt;
    const qreal dx = json["dx"].toDouble(), dy = json["dy"].toDouble();
    const QString kind = json["kind"].toString(), affinity = json["affinity"].toString();
    // Missing, fractional or non-numeric offsets read as -1.
    if (kind == "text") {
        const qsizetype offset = json["offset"].toInteger(-1);
        if (offset < 0 || (affinity != "before" && affinity != "after")) return std::nullopt;
        return TextAnchor{offset, affinity == "before" ? TextAnchor::Affinity::Before : TextAnchor::Affinity::After, dx,
                          dy};
    }
    if (kind == "margin") {
        const qsizetype lineOffset = json["lineOffset"].toInteger(-1);
        if (lineOffset < 0) return std::nullopt;
        return MarginAnchor{lineOffset, dx, dy};
    }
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
    case Stale::Reason::SourceReplaced: return "sourceReplaced";
    }
    Q_UNREACHABLE_RETURN(QString());
}

QString toName(Accepts accepts) {
    switch (accepts) {
    case Accepts::Nothing: return "nothing";
    case Accepts::Convertible: return "convertible";
    case Accepts::LocalOnly: return "localOnly";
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
        const Phase &phase = m_ink.groups.at(stroke.groupId).phase;
        capture["accepts"] = toName(accepts(phase));
        if (const auto *stale = std::get_if<Stale>(&phase)) capture["stale"] = toName(stale->reason);
        strokes << capture.toVariantMap();
    }
    return strokes;
}

QStringList InkStore::outstanding() const {
    QStringList hashes;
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

// Drops malformed transformations, including a changed hash without splices.
void InkStore::rebase(const QString &from, const QString &to, const QJsonArray &splices, const QStringList &applied) {
    if (from.isEmpty() || to.isEmpty() || (splices.isEmpty() && from != to)) return;
    Rebase rebase{from, to, {}, {}};
    qsizetype end = 0;
    for (const QJsonValue &value : splices) {
        const QJsonObject json = value.toObject();
        // Missing, fractional or non-numeric fields read as -1.
        const Splice splice{json["start"].toInteger(-1), json["end"].toInteger(-1), json["length"].toInteger(-1)};
        if (splice.start < end || splice.end < splice.start || splice.length < 0) return;
        end = splice.end;
        rebase.splices.push_back(splice);
    }
    for (const QString &id : applied)
        rebase.applied.insert(ProposalId{id});
    dispatch(rebase);
}

void InkStore::dispatch(const InkAction &action) {
    InkState next = reduce(m_ink, action);
    if (next == m_ink) return;
    m_ink = std::move(next);
    emit changed();
}
