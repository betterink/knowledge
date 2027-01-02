#include "ConversionRequest.h"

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

// Core deletes this slice, widened to whole words.
api::ExplicitCommand deletion(const Strike &strike, int revision, const QString &source) {
    const QString target = "strike";
    const api::TargetCandidate struck{target,
                                      {},
                                      api::TargetKind::RANGE,
                                      int(strike.start),
                                      int(strike.end),
                                      source.mid(strike.start, strike.end - strike.start)};
    return {strike.groupId.uuid.toString(QUuid::WithoutBraces), revision, {struck}, api::DeleteRange{target}};
}

} // namespace

std::set<GroupId> convertible(const InkState &ink) {
    std::set<GroupId> groups;
    for (const auto &[id, change] : ink.groups)
        if (std::holds_alternative<Drafting>(change.phase)) groups.insert(id);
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
