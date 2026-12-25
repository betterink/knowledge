#pragma once
#include "Database.h"
#include "InkStore.h"
#include <QtCore/QHash>
#include <QtCore/QSet>

class WorkspaceStore;

// Every file's ink, saved under core's ID for the file, so it follows renames.
class FileInkStates : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in main.cpp")
    // Whether any file has ink that could not be saved.
    Q_PROPERTY(bool unsaved READ unsaved NOTIFY savesSettled)
public:
    explicit FileInkStates(Database &db, QObject *parent = nullptr);
    // The file's ink, read on first use; it takes no ink without an ID or when unreadable.
    Q_INVOKABLE InkStore *forFile(const QString &fileId);
    // Files with a submission in the outbox or an edit being applied.
    QStringList unsettled() const;
    bool unsaved() const;
    // Saves refused changes again.
    Q_INVOKABLE void resave();
    // Deletes the ink of files that leave the vault.
    void follow(const WorkspaceStore &workspace);
signals:
    // A file's ink is in use for the first time; its store lives as long as this.
    void opened(const QString &fileId, InkStore *store);
    void unreadable(const QString &fileId);
    // A save failed, or succeeded after one that did.
    void savesSettled();
private:
    std::optional<InkState> read(const QString &fileId);
    bool save(const QString &fileId, const InkState &from, const InkState &to);
    void reconcile(const QSet<QString> &listed);
    void remove(const QString &fileId);
    Database &m_db;
    QHash<QString, InkStore *> m_stores;
    // The files in core's last listing.
    QSet<QString> m_listed;
};
