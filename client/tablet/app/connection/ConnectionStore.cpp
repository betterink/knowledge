#include "ConnectionStore.h"

std::optional<QList<Connection>> ConnectionStore::list() {
    const auto rows =
        m_db.query("SELECT instance_id, name, token, device_info, endpoints FROM connection ORDER BY position");
    if (!rows) return std::nullopt;
    QList<Connection> connections;
    for (const QVariantList &row : *rows)
        connections.append({row[0].toString(), row[1].toString(), row[2].toByteArray(), row[3].toString(),
                            row[4].toString().split('\n')});
    return connections;
}

bool ConnectionStore::save(const Connection &connection) {
    return m_db.exec("INSERT INTO connection(instance_id, name, token, device_info, endpoints, position)"
                     " VALUES(?, ?, ?, ?, ?, (SELECT COALESCE(MAX(position), 0) + 1 FROM connection))"
                     " ON CONFLICT(instance_id) DO UPDATE SET name = excluded.name, token = excluded.token,"
                     " device_info = excluded.device_info, endpoints = excluded.endpoints",
                     {connection.instanceId, connection.name, connection.token, connection.deviceInfo,
                      connection.endpoints.join('\n')});
}

bool ConnectionStore::setDefault(const QString &instanceId) {
    return m_db.exec("UPDATE connection SET position = (SELECT MIN(position) - 1 FROM connection)"
                     " WHERE instance_id = ?",
                     {instanceId});
}

bool ConnectionStore::remove(const QString &instanceId) {
    return m_db.exec("DELETE FROM connection WHERE instance_id = ?", {instanceId});
}
