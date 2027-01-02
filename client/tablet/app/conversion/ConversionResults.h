#pragma once
#include "InkState.h"
#include <optional>
#include <vector>

struct JobSnapshot {
    JobId id;
    // Groups core has finished; the rest are still queued.
    std::vector<GroupResult> finished;
};
// None on invalid JSON, with the reason in error.
std::optional<JobSnapshot> readJob(const QByteArray &json, QString *error);
// What core's receipt says of each proposal; none when it leaves one out.
std::optional<std::vector<Receipt>> readReceipts(const std::vector<ProposalId> &proposals, const QByteArray &json,
                                                 QString *error);
