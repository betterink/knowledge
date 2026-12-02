#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <QtCore/QStringList>

namespace VaultQueries {
// The app database schema; append only.
extern const QStringList migrations;
// {"file", path}: a markdown file's wire-schema blocks (see MarkdownView), parsed once per file version.
void defineFiles(QueryClient &client);
// Refetches what vault changes touch; the workspace once per burst.
void follow(VaultEvents &events, QueryClient &client);
} // namespace VaultQueries
