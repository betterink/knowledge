#pragma once
#include "HttpClient.h"
#include <QtCore/QString>
#include <QtCore/QVariantMap>

class MediaProvider;
class WorkspaceStore;

// image://vault/: the vault's image files and PDF pages from memory, disk or core.
namespace VaultMedia {
inline const QString provider = "vault";
// Changes with the file's content and outlives its renames.
QString urlOf(const QVariantMap &file);
// page: the query of a {"drawing", path} PDF page.
QString urlOf(const QVariantMap &pdf, const QString &page);
// Give it to an engine that http and workspace outlive.
MediaProvider *create(HttpClient *http, const WorkspaceStore &workspace, const QString &directory);
} // namespace VaultMedia
