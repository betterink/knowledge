#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <map>

namespace VaultQueries {
QString fileUrl(const QString &path);
QString pdfPageUrl(const QString &path, const QString &query);
// {"file", path}: source, body hash and parsed blocks.
void defineFiles(QueryClient &client);
QString drawingUrl(const QString &path);
QVariantMap toVariantMap(const std::map<QString, QString> &map);
// {"drawing", path}: path, the file's hash, its Excalidraw scene as JSON text, and by file ID the vault path of each
// image, the note's entry for each other file and the {path, query} of each PDF page.
void defineDrawings(QueryClient &client);
QString libraryUrl(const QString &path);
// {"library", path}: the file's hash and its library's JSON.
void defineLibraries(QueryClient &client);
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
