#pragma once
#include "Database.h"
#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <optional>

// A paired Core instance. Every endpoint is pinned to instanceId.
struct Connection {
    QString instanceId;
    QString name;
    QByteArray token;
    QString deviceInfo;
    QStringList endpoints; // In the order to try.
};

// The connections saved in the app database.
class ConnectionStore {
public:
    explicit ConnectionStore(Database &db) : m_db(db) {}
    // The default comes first; nullopt on a database error.
    std::optional<QList<Connection>> list();
    // Upserts by instanceId; a new connection goes last.
    bool save(const Connection &connection);
    bool setDefault(const QString &instanceId);
    bool remove(const QString &instanceId);
private:
    Database &m_db;
};
