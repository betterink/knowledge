#pragma once
#include <QtCore/QAbstractListModel>
#include <QtQml/QJSValue>
#include <QtQml/qqmlregistration.h>
#include <functional>

// Back and forward history of opened notes and folders.
class NavigationHistory : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int current READ current NOTIFY changed)
    Q_PROPERTY(Kind kind READ kind NOTIFY changed)
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY changed)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY changed)
public:
    enum class Kind { Folder, Note };
    Q_ENUM(Kind)
    using Exists = std::function<bool(Kind, const QString &)>;
    explicit NavigationHistory(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int current() const { return m_current; }
    Kind kind() const { return m_entries.value(m_current).kind; }
    QString path() const { return m_entries.value(m_current).path; }
    bool canGoBack() const { return m_current > 0; }
    bool canGoForward() const { return m_current < m_entries.size() - 1; }
    Q_INVOKABLE void open(Kind kind, const QString &path, const QString &label);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    // Drops destinations that no longer exist, then merges adjacent repeats.
    Q_INVOKABLE void reconcile(const QJSValue &exists);
    void reconcile(const Exists &exists);
signals:
    void changed();
private:
    struct Entry {
        Kind kind = Kind::Folder;
        QString path;
        QString label;
    };
    enum Role { KindRole = Qt::UserRole, PathRole, LabelRole };
    void append(const Entry &entry);
    void remove(int first, int last);
    int removeMissing(const Exists &exists);
    int mergeRepeats(int current);
    QList<Entry> m_entries;
    int m_current = 0;
};
