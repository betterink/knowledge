#pragma once
#include "ApiModels.h"
#include "InkState.h"
#include <optional>
#include <set>
#include <vector>

// Drafting ink and strikes, less groups an Applying edit covers.
std::set<GroupId> convertible(const InkState &ink);
// Asks core to read ink and delete strikes on source.
// None when no group qualifies; each group's revision comes from ink.
std::optional<Queue> conversionRequest(const InkState &ink, const QString &notePath, const QString &baseSourceHash,
                                       const QString &source, const std::vector<api::InkGroup> &evidence);
// Queues block edits on source; withdraws moves that change nothing.
std::vector<InkAction> blockEditActions(const InkState &ink, const QString &notePath, const QString &baseSourceHash,
                                        const QString &source);
