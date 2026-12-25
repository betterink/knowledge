#pragma once
#include "Database.h"
#include <QtCore/QString>
#include <memory>

// Opens one instance's query cache under dataPath; in memory without an instanceId.
std::unique_ptr<Database> openInstanceCache(const QString &dataPath, const QString &instanceId, QString *error);
