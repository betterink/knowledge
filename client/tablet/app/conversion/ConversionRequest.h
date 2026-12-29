#pragma once
#include "ApiModels.h"
#include "InkState.h"
#include <optional>
#include <set>
#include <vector>

// Drafting groups, less those with a stroke an Applying edit covers.
std::set<GroupId> convertible(const InkState &ink);
// Asks core to read the convertible groups whose evidence shows exactly their ink, crops included,
// and to delete the convertible strikes placed on source, whose hash is baseSourceHash.
// None when no group qualifies; each group's revision comes from ink.
std::optional<Queue> conversionRequest(const InkState &ink, const QString &notePath, const QString &baseSourceHash,
                                       const QString &source, const std::vector<api::InkGroup> &evidence);
