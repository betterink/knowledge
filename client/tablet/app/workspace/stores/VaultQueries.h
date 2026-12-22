#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <QtCore/QStringList>
#include <functional>

namespace VaultQueries {
// The app database schema; append only.
extern const QStringList migrations;
// {"file", path}: source, body hash and parsed blocks.
void defineFiles(QueryClient &client);
// {"source", path}: a note's source, hash and blocks, the transformations [{from, to, splices: [{start, end,
// length}], applied}] that reach it, unavailable revisions and open conflict IDs. Each request names the revision
// held and those outstanding returns for the path.
void defineSources(QueryClient &client, std::function<QStringList(const QString &path)> outstanding);
// {"views"}: each Base embed's view id as {host path: {embed raw text: id}}.
// {"view", id}: one embed's table as {columns, grouped, groups: [{title, rows: [{path, cells}]}], error}, with
// values as display text; adjacent rows with one group value share a group.
void defineViews(QueryClient &client);
// Refetches what vault changes touch; the workspace once per burst.
void follow(VaultEvents &events, QueryClient &client);
} // namespace VaultQueries
