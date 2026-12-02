#pragma once
#include "QueryClient.h"
#include "VaultEvents.h"
#include <QtCore/QStringList>

namespace VaultQueries {
// The app database schema; append only.
extern const QStringList migrations;
// Refetches what vault changes touch; the workspace once per burst.
void follow(VaultEvents &events, QueryClient &client);
} // namespace VaultQueries
