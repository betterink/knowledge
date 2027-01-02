#pragma once
#include "InkState.h"

// One saved part of a file's ink: the clock, a stroke, strike, group, submission, request body or edit.
struct InkRecord {
    QString key;
    // Null removes the key.
    QByteArray value;
    // Work a restart must resume.
    bool unsettled = false;
};

// The records that bring a saved `from` to `to`.
std::vector<InkRecord> changedRecords(const InkState &from, const InkState &to);
// The ink in records listed as first written; none, with the reason, if any is unreadable.
std::optional<InkState> readRecords(const std::vector<InkRecord> &records, QString *error);
