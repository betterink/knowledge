#include "FileInkStates.h"
#include "InkCodec.h"
#include <QtCore/QDebug>
#include <algorithm>

FileInkStates::FileInkStates(Database &db, QObject *parent) : QObject(parent), m_db(db) {}

InkStore *FileInkStates::forFile(const QString &fileId) {
    if (InkStore *open = m_stores.value(fileId)) return open;
    std::optional<InkState> ink = fileId.isEmpty() ? std::nullopt : read(fileId);
    const bool usable = ink.has_value();
    const SaveInk save = [this, fileId](const InkState &from, const InkState &to) {
        return this->save(fileId, from, to);
    };
    auto *store = new InkStore(std::move(ink).value_or(InkState{}), usable ? save : SaveInk(), this);
    m_stores.insert(fileId, store);
    connect(store, &InkStore::saveSettled, this, &FileInkStates::savesSettled);
    if (usable) emit opened(fileId, store);
    else if (!fileId.isEmpty()) emit unreadable(fileId);
    return store;
}

std::optional<InkState> FileInkStates::read(const QString &fileId) {
    const auto rows = m_db.query("SELECT key, value FROM ink WHERE file_id = ? ORDER BY position", {fileId});
    QString error = m_db.lastError();
    std::vector<InkRecord> records;
    for (const QVariantList &row : rows.value_or(QList<QVariantList>()))
        records.push_back({row[0].toString(), row[1].toByteArray()});
    std::optional<InkState> ink = rows ? readRecords(records, &error) : std::nullopt;
    if (!ink) qCritical().noquote() << "Ink of file" << fileId << "left as it is:" << error;
    return ink;
}

bool FileInkStates::save(const QString &fileId, const InkState &from, const InkState &to) {
    bool saved = m_db.exec("BEGIN");
    for (const InkRecord &record : changedRecords(from, to))
        saved = saved
                && (record.value.isNull()
                        ? m_db.exec("DELETE FROM ink WHERE file_id = ? AND key = ?", {fileId, record.key})
                        : m_db.exec("INSERT INTO ink(file_id, key, unsettled, value) VALUES(?, ?, ?, ?)"
                                    " ON CONFLICT(file_id, key) DO UPDATE SET unsettled = excluded.unsettled,"
                                    " value = excluded.value",
                                    {fileId, record.key, record.unsettled, record.value}));
    saved = saved && m_db.exec("COMMIT");
    if (saved) return true;
    qCritical().noquote() << "Ink of file" << fileId << "not saved:" << m_db.lastError();
    m_db.exec("ROLLBACK");
    return false;
}

QStringList FileInkStates::unsettled() const {
    const auto rows = m_db.query("SELECT DISTINCT file_id FROM ink WHERE unsettled");
    if (!rows) qCritical().noquote() << "Unsettled ink unreadable:" << m_db.lastError();
    QStringList fileIds;
    for (const QVariantList &row : rows.value_or(QList<QVariantList>()))
        fileIds << row[0].toString();
    return fileIds;
}

bool FileInkStates::unsaved() const {
    return std::any_of(m_stores.begin(), m_stores.end(), [](const InkStore *store) { return store->unsaved(); });
}

void FileInkStates::resave() {
    const QList<InkStore *> stores = m_stores.values();
    for (InkStore *store : stores)
        store->resave();
}
