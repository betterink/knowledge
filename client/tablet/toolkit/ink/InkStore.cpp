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

QString toName(Outdated::Reason reason) {
    switch (reason) {
    case Outdated::Reason::Spent: return "spent";
    case Outdated::Reason::Stale: return "stale";
    case Outdated::Reason::Conflict: return "conflict";
    case Outdated::Reason::Dismissed: return "dismissed";
    case Outdated::Reason::Superseded: return "superseded";
    }
    Q_UNREACHABLE_RETURN(QString());
}

// A phase or edit state as QML sees it.
struct Describe {
    QVariantMap operator()(const Drafting &drafting) const {
        if (!drafting.refusal) return {{"phase", "drafting"}};
        const QVariantMap refusal{{"status", drafting.refusal->status}, {"message", drafting.refusal->message}};
        return {{"phase", "drafting"}, {"refusal", refusal}};
    }
    QVariantMap operator()(const Queued &) const { return {{"phase", "queued"}}; }
    QVariantMap operator()(const Delivered &) const { return {{"phase", "delivered"}}; }
    QVariantMap operator()(const Unresolved &) const { return {{"phase", "unresolved"}}; }
    QVariantMap operator()(const Rejected &rejected) const {
        return {{"phase", "rejected"}, {"reason", rejected.reason}};
    }
    QVariantMap operator()(const Stale &stale) const { return {{"phase", "stale"}, {"reason", toName(stale.reason)}}; }
    QVariantMap operator()(const LocalOnly &) const { return {{"phase", "localOnly"}}; }
    QVariantMap operator()(const Applied &) const { return {{"phase", "applied"}}; }
    QVariantMap operator()(const Open &) const { return {{"state", "open"}}; }
    QVariantMap operator()(const Applying &applying) const {
        return {{"state", "applying"}, {"proposalId", applying.proposalId.value}};
    }
    QVariantMap operator()(const Dismissed &) const { return {{"state", "dismissed"}}; }
    QVariantMap operator()(const Outdated &outdated) const {
        return {{"state", "outdated"}, {"reason", toName(outdated.reason)}};
    }
};

// A strike or block edit with its group's phase.
template <class Command> QVariantMap toMap(const Command &command, const Change &change) {
    QVariantMap described = std::visit(Describe{}, change.phase);
    described["groupId"] = command.groupId.uuid.toString(QUuid::WithoutBraces);
    described["start"] = qint64(command.start);
    described["end"] = qint64(command.end);
    described["placedOn"] = command.placedOn;
    return described;
}

QVariantMap toMap(const Proposal &proposal) {
    QStringList strokeIds;
    for (const StrokeId &id : proposal.strokeIds)
        strokeIds << id.uuid.toString(QUuid::WithoutBraces);
    QVariantList replacements;
    for (const Replacement &range : proposal.replacements)
        replacements << QVariantMap{{"start", qint64(range.start)}, {"end", qint64(range.end)}, {"text", range.text}};
    return {{"id", proposal.id.value},
            {"label", proposal.label},
            {"strokeIds", strokeIds},
            {"hunks", proposal.hunks.toVariantList()},
            {"replacements", replacements}};
}

} // namespace

QVariantList InkStore::groups() const {
    QVariantList groups;
    for (const auto &[id, change] : m_ink.groups) {
        QVariantMap group = std::visit(Describe{}, change.phase);
        group["id"] = id.uuid.toString(QUuid::WithoutBraces);
        group["revision"] = change.revision;
        group["retryable"] = retryable(m_ink, change);
        groups << group;
    }
    return groups;
}

QVariantList InkStore::strikes() const {
    QVariantList strikes;
    for (const auto &[id, strike] : m_ink.strikes)
        strikes << toMap(strike, m_ink.groups.at(id));
    return strikes;
}

QVariantList InkStore::blockEdits() const {
    QVariantList edits;
    for (const auto &[id, edit] : m_ink.blockEdits) {
        QVariantMap described = toMap(edit, m_ink.groups.at(id));
        if (edit.destination) described["destination"] = qint64(*edit.destination);
        edits << described;
    }
    return edits;
}

QVariantList InkStore::edits() const {
    QVariantList edits;
    for (const auto &[id, edit] : m_ink.edits) {
        QVariantList contributors, proposals;
        for (const Member &member : edit.contributors)
            contributors << QVariantMap{{"id", member.groupId.uuid.toString(QUuid::WithoutBraces)},
                                        {"revision", member.revision}};
        for (const Proposal &proposal : edit.proposals)
            proposals << toMap(proposal);
        QVariantMap described = std::visit(Describe{}, edit.state);
        described["id"] = id.value;
        described["placedOn"] = edit.placedOn;
        described["contributors"] = contributors;
        described["proposals"] = proposals;
        edits << described;
    }
    return edits;
}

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
        capture["accepts"] = toName(accepts(m_ink, stroke.groupId));
        if (const auto *stale = std::get_if<Stale>(&phase)) capture["stale"] = toName(stale->reason);
        strokes << capture.toVariantMap();
    }
    return strokes;
}

QStringList InkStore::outstanding() const {
    const std::set<QString> placed = placements(m_ink);
    QStringList hashes(placed.begin(), placed.end());
    for (const auto &[id, strike] : m_ink.strikes)
        hashes << strike.placedOn;
    for (const auto &[id, edit] : m_ink.blockEdits)
        hashes << edit.placedOn;
    for (const auto &[id, edit] : m_ink.edits)
        if (std::holds_alternative<Open>(edit.state)) hashes << edit.placedOn;
    hashes.removeDuplicates();
    return hashes;
}

// Starts the clock without saving it.
void InkStore::startClock(qint64 ms) {
    if (m_originMs) return;
    InkState ink = m_ink;
    ink.originMs.reset();
    m_originMs = reduce(std::move(ink), StartClock{ms}).originMs;
    emit changed();
}

void InkStore::draw(const QJsonObject &capture, const QString &groupId, bool localOnly) {
    const StrokeId id{QUuid::fromString(capture["id"].toString())};
    std::vector<std::optional<Anchor>> anchors;
    for (const QJsonValue &anchor : capture["anchors"].toArray())
        anchors.push_back(toAnchor(anchor.toObject()));
    dispatch(Draw{{id, GroupId{QUuid::fromString(groupId)}, capture["sourceHash"].toString(), capture, anchors},
                  localOnly,
                  m_originMs});
}

void InkStore::erase(const QStringList &strokeIds) {
    Erase erase;
    for (const QString &id : strokeIds)
        erase.strokeIds.insert(StrokeId{QUuid::fromString(id)});
    dispatch(erase);
}

// One malformed strike drops the whole change.
void InkStore::restrike(const QStringList &removed, const QJsonArray &added) {
    Restrike restrike;
    for (const QString &id : removed)
        restrike.removed.insert(GroupId{QUuid::fromString(id)});
    for (const QJsonValue &value : added) {
        const QJsonObject json = value.toObject();
        // Missing, fractional or non-numeric offsets read as -1.
        const Strike strike{{QUuid::fromString(json["groupId"].toString())},
                            json["start"].toInteger(-1),
                            json["end"].toInteger(-1),
                            json["placedOn"].toString()};
        if (strike.groupId.uuid.isNull() || strike.start < 0 || strike.end <= strike.start || strike.placedOn.isEmpty())
            return;
        restrike.added.push_back(strike);
    }
    dispatch(restrike);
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

void InkStore::applyAll(const QVariantMap &proposals) {
    const ApplicationId request{QUuid::createUuid()};
    std::vector<InkAction> actions;
    for (const auto &[editId, proposalId] : proposals.asKeyValueRange())
        actions.emplace_back(Apply{{editId}, {proposalId.toString()}, request});
    dispatch(actions);
}

void InkStore::dispatch(const std::vector<InkAction> &actions) {
    if (!m_save) return;
    InkState next = m_unsaved.value_or(m_ink);
    for (const InkAction &action : actions)
        next = reduce(std::move(next), action);
    settle(std::move(next));
}

void InkStore::resave() {
    if (m_unsaved) settle(*m_unsaved);
}

void InkStore::settle(InkState next) {
    const bool changes = !(next == m_ink);
    if (changes && !m_save(m_ink, next)) {
        m_unsaved = std::move(next);
        emit saveSettled();
        return;
    }
    const bool recovered = m_unsaved.has_value();
    m_unsaved.reset();
    if (changes) {
        m_ink = std::move(next);
        emit changed();
    }
    if (recovered) emit saveSettled();
}

void InkStore::clear() {
    m_unsaved.reset();
    m_ink = {};
    emit changed();
    emit saveSettled();
}
