#include "ConversionRequest.h"
#include <algorithm>

namespace {

// Core accepts empty crops, but its model would see nothing.
bool hasCrops(const api::InkGroup &group) {
    return !group.capture.inkCrop.pngBase64.isEmpty() && !group.capture.pageCrop.pngBase64.isEmpty();
}

bool showsInk(const api::InkGroup &evidence, const InkState &ink, const GroupId &group) {
    StrokeIds shown, held;
    for (const api::Stroke &stroke : evidence.strokes)
        shown.insert(StrokeId{QUuid::fromString(stroke.id)});
    for (const auto &[id, stroke] : ink.strokes)
        if (stroke.groupId == group) held.insert(id);
    return shown == held;
}

api::TargetCandidate candidate(const QString &id, api::TargetKind kind, qsizetype start, qsizetype end,
                               const QString &source) {
    return {id, {}, kind, int(start), int(end), source.mid(start, end - start)};
}

// Core deletes this slice, widened to whole words.
api::ExplicitCommand deletion(const Strike &strike, int revision, const QString &source) {
    const QString target = "strike";
    return {strike.groupId.uuid.toString(QUuid::WithoutBraces),
            revision,
            {candidate(target, api::TargetKind::RANGE, strike.start, strike.end, source)},
            api::DeleteRange{target}};
}

// Core moves or deletes the block as whole lines.
api::ExplicitCommand blockCommand(const BlockEdit &edit, int revision, const QString &source) {
    const QString block = "block", gap = "gap";
    api::ExplicitCommand command{edit.groupId.uuid.toString(QUuid::WithoutBraces),
                                 revision,
                                 {candidate(block, api::TargetKind::BLOCK, edit.start, edit.end, source)},
                                 api::DeleteRange{block}};
    if (edit.destination) {
        command.candidates.push_back(
            candidate(gap, api::TargetKind::GAP, *edit.destination, *edit.destination, source));
        command.command = api::MoveRange{block, gap};
    }
    return command;
}

// A note change can leave the gap inside a line.
qsizetype lineStart(const QString &source, qsizetype at) {
    return at > 0 && at < source.size() ? source.lastIndexOf('\n', at - 1) + 1 : at;
}

// Whether only blank lines part the block from its gap.
bool stays(const BlockEdit &edit, const QString &source) {
    if (!edit.destination) return false;
    const qsizetype from = std::min(edit.end, *edit.destination), to = std::max(edit.start, *edit.destination);
    return source.mid(from, to - from).trimmed().isEmpty();
}

} // namespace

std::set<GroupId> convertible(const InkState &ink) {
    std::set<GroupId> groups;
    for (const auto &[id, change] : ink.groups)
        if (std::holds_alternative<Drafting>(change.phase) && !ink.blockEdits.count(id)) groups.insert(id);
    // Core may have written these strokes already.
    for (const auto &entry : ink.edits) {
        if (!std::holds_alternative<Applying>(entry.second.state)) continue;
        for (const Proposal &proposal : entry.second.proposals)
            for (const StrokeId &id : proposal.strokeIds)
                if (const auto stroke = ink.strokes.find(id); stroke != ink.strokes.end())
                    groups.erase(stroke->second.groupId);
    }
    return groups;
}

std::optional<Queue> conversionRequest(const InkState &ink, const QString &notePath, const QString &baseSourceHash,
                                       const QString &source, const std::vector<api::InkGroup> &evidence) {
    const SubmissionId id{QUuid::createUuid()};
    Queue queue{id, notePath, baseSourceHash, {}, {}};
    api::ConversionRequest request{id.uuid.toString(QUuid::WithoutBraces), notePath, baseSourceHash, {}};
    const std::set<GroupId> groups = convertible(ink);
    for (api::InkGroup group : evidence) {
        const GroupId groupId{QUuid::fromString(group.groupId)};
        if (!groups.count(groupId) || !hasCrops(group) || !showsInk(group, ink, groupId)) continue;
        const int revision = ink.groups.at(groupId).revision;
        group.revision = revision;
        queue.members.push_back({groupId, revision});
        request.actions.emplace_back(std::move(group));
    }
    for (const auto &[group, strike] : ink.strikes) {
        if (!groups.count(group) || strike.placedOn != baseSourceHash) continue;
        const int revision = ink.groups.at(group).revision;
        queue.members.push_back({group, revision});
        request.actions.emplace_back(deletion(strike, revision, source));
    }
    if (queue.members.empty()) return std::nullopt;
    queue.body = api::encode(request);
    return queue;
}

std::vector<InkAction> blockEditActions(const InkState &ink, const QString &notePath, const QString &baseSourceHash,
                                        const QString &source) {
    std::vector<InkAction> actions;
    for (auto [group, edit] : ink.blockEdits) {
        const Change &change = ink.groups.at(group);
        const auto *drafting = std::get_if<Drafting>(&change.phase);
        if (!drafting || drafting->refusal || edit.placedOn != baseSourceHash) continue;
        if (edit.destination) edit.destination = lineStart(source, *edit.destination);
        if (stays(edit, source)) {
            actions.emplace_back(Withdraw{group});
            continue;
        }
        const SubmissionId id{QUuid::createUuid()};
        const api::ConversionRequest request{id.uuid.toString(QUuid::WithoutBraces),
                                             notePath,
                                             baseSourceHash,
                                             {blockCommand(edit, change.revision, source)}};
        actions.emplace_back(Queue{id, notePath, baseSourceHash, {{group, change.revision}}, api::encode(request)});
    }
    return actions;
}
