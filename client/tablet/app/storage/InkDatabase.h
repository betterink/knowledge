#pragma once
#include "Database.h"
#include <QtCore/QString>
#include <memory>

// Holds ink and unsaved edits; in memory without an instanceId.
std::unique_ptr<Database> openInkDatabase(const QString &dataPath, const QString &instanceId, QString *error);
