#pragma once
#include "Database.h"
#include <QtCore/QString>
#include <memory>

// Opens one instance's saved ink under dataPath; in memory without an instanceId.
std::unique_ptr<Database> openInkDatabase(const QString &dataPath, const QString &instanceId, QString *error);
