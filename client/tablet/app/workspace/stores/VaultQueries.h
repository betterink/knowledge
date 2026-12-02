#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <QtCore/QStringList>

namespace VaultQueries {
// The app database schema; append only.
extern const QStringList migrations;
// {"file", path}: a markdown file's wire-schema blocks (see MarkdownView), parsed once per file version.
void defineFiles(QueryClient &client);
// {"views"}: each Base embed's view id as {host path: {embed raw text: id}}.
// {"view", id}: one embed's table as {columns, grouped, groups: [{title, rows: [{path, cells}]}], error}, with
// values as display text; adjacent rows with one group value share a group.
void defineViews(QueryClient &client);
// Refetches what vault changes touch; the workspace once per burst.
void follow(VaultEvents &events, QueryClient &client);
} // namespace VaultQueries
