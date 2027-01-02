#include "ConversionResults.h"
#include "ApiModels.h"
#include <QtCore/QJsonDocument>
#include <algorithm>

namespace {

StrokeIds toStrokeIds(const std::vector<QString> &ids) {
    StrokeIds strokeIds;
    for (const QString &id : ids)
        strokeIds.insert(StrokeId{QUuid::fromString(id)});
    return strokeIds;
}

// Readers take the parsed value and its JSON, whose hunks are kept as core wrote them.
Proposal toProposal(const api::Proposed &proposed, const QString &label, const QJsonValue &json) {
    std::vector<Replacement> replacements;
    for (const api::Splice &splice : proposed.splices)
        replacements.push_back({splice.start, splice.end, splice.text});
    return {ProposalId{proposed.proposalId}, toStrokeIds(proposed.strokeIds), label, json["hunks"].toArray(),
            replacements};
}

using ProposedEdit = std::pair<const EditId, std::vector<Proposal>>;
ProposedEdit toEdit(const api::Proposed &proposed, const QJsonValue &json) {
    return {EditId{proposed.proposalId}, {toProposal(proposed, {}, json)}};
}
ProposedEdit toEdit(const api::Ambiguous &ambiguous, const QJsonValue &json) {
    std::vector<Proposal> choices;
    for (const api::Choice &choice : ambiguous.choices)
        choices.push_back(
            toProposal(choice.proposal, choice.label, json["choices"][qsizetype(choices.size())]["proposal"]));
    return {EditId{ambiguous.editId}, choices};
}

struct ToOutcome {
    const QJsonValue &json;
    std::optional<Outcome> operator()(const api::Queued &) const { return std::nullopt; }
    std::optional<Outcome> operator()(const api::Merged &) const { return Merged{}; }
    std::optional<Outcome> operator()(const api::Superseded &) const { return Superseded{}; }
    std::optional<Outcome> operator()(const api::Unresolved &) const { return Unresolved{}; }
    std::optional<Outcome> operator()(const api::Rejected &) const { return Rejected{json["reason"].toString()}; }
    std::optional<Outcome> operator()(const api::Recognised &recognised) const {
        Recognised outcome{ResultId{recognised.recognitionId}, {}, toStrokeIds(recognised.unresolvedStrokeIds)};
        for (size_t i = 0; i < recognised.edits.size(); ++i)
            outcome.edits.insert(std::visit([&](const auto &edit) { return toEdit(edit, json["edits"][qsizetype(i)]); },
                                            recognised.edits[i]));
        return outcome;
    }
    // An edit outside a recognition is the group's whole result.
    template <class Edit> std::optional<Outcome> operator()(const Edit &edit) const {
        const ProposedEdit only = toEdit(edit, json);
        return Recognised{ResultId{only.first.value}, {only}, {}};
    }
};

ProposalState toState(api::ProposalState state) {
    switch (state) {
    case api::ProposalState::pending: return ProposalState::Pending;
    case api::ProposalState::confirmed: return ProposalState::Confirmed;
    case api::ProposalState::applied: return ProposalState::Applied;
    case api::ProposalState::spent: return ProposalState::Spent;
    case api::ProposalState::stale: return ProposalState::Stale;
    case api::ProposalState::conflict: return ProposalState::Conflict;
    case api::ProposalState::dismissed: return ProposalState::Dismissed;
    case api::ProposalState::superseded: return ProposalState::Superseded;
    }
    Q_UNREACHABLE_RETURN(ProposalState::Pending);
}

} // namespace

std::optional<JobSnapshot> readJob(const QByteArray &json, QString *error) {
    const auto job = api::parse<api::ConversionJob>(json, error);
    if (!job) return std::nullopt;
    const QJsonValue groups = QJsonDocument::fromJson(json)["groups"];
    JobSnapshot snapshot{JobId{job->jobId}, {}};
    for (size_t i = 0; i < job->groups.size(); ++i) {
        const api::ConversionGroupStatus &group = job->groups[i];
        const QJsonValue outcomeJson = groups[qsizetype(i)]["outcome"];
        if (const auto outcome = std::visit(ToOutcome{outcomeJson}, group.outcome))
            snapshot.finished.push_back({GroupId{QUuid::fromString(group.groupId)}, int(group.revision), *outcome});
    }
    return snapshot;
}

std::optional<std::vector<Receipt>> readReceipts(const std::vector<ProposalId> &proposals, const QByteArray &json,
                                                 QString *error) {
    const auto receipt = api::parse<api::ApplicationReceipt>(json, error);
    if (!receipt) return std::nullopt;
    std::vector<Receipt> receipts;
    for (const ProposalId &proposal : proposals) {
        const auto found =
            std::find_if(receipt->proposals.begin(), receipt->proposals.end(),
                         [&](const api::ProposalApplication &each) { return each.proposalId == proposal.value; });
        if (found == receipt->proposals.end()) {
            *error = "proposal missing from its receipt";
            return std::nullopt;
        }
        receipts.push_back({proposal, toState(found->state), toStrokeIds(found->retiredStrokeIds)});
    }
    return receipts;
}
