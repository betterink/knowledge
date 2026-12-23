#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <QtCore/QStringList>

namespace VaultQueries {
// The app database schema; append only.
extern const QStringList migrations;
// {"file", path}: source, body hash and parsed blocks.
void defineFiles(QueryClient &client);
// {"changes", path, from...}: the note's hash, the transformations [{from, to, splices: [{start, end, length}],
// applied}] that reach it from those revisions, the unavailable revisions and the open conflict IDs.
void defineChanges(QueryClient &client);
// {"views"}: each Base embed's view id as {host path: {embed raw text: id}}.
// {"view", id}: one embed's table as {columns, grouped, groups: [{title, rows: [{path, cells}]}], error}, with
// values as display text; adjacent rows with one group value share a group.
void defineViews(QueryClient &client);
// Refetches what vault changes touch; the workspace once per burst.
void follow(VaultEvents &events, QueryClient &client);
} // namespace VaultQueries
