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
// What core's receipt says of proposal; none when it says nothing.
std::optional<Receipt> readReceipt(const ProposalId &proposal, const QByteArray &json, QString *error);
