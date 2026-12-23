#pragma once
#include "Database.h"
#include "HttpClient.h"
#include <QtCore/QDateTime>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtQml/qqmlregistration.h>
#include <functional>
#include <map>
#include <memory>
#include <optional>

// Fetches and parses the keys under one prefix.
struct QueryDefinition {
    std::function<QString(const QStringList &key)> url;
    // Body to data; setting error fails the fetch.
    std::function<QVariant(const QByteArray &body, QString *error)> parse;
    // Sends a read-only POST built from the data held; its superseded answers are discarded.
    std::function<QByteArray(const QStringList &key, const QVariant &held)> postBody;
    // The version setVersion compares, when data carries its own.
    std::function<QString(const QVariant &data)> version;
};

struct QueryEntry;
class QueryClient;

// Observes one key's data and fetch state.
class Query : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QueryClient *client READ client WRITE setClient NOTIFY clientChanged)
    Q_PROPERTY(QStringList key READ key WRITE setKey NOTIFY keyChanged)
    Q_PROPERTY(QVariant data READ data NOTIFY dataChanged)
    Q_PROPERTY(Status status READ status NOTIFY stateChanged)
    Q_PROPERTY(FetchStatus fetchStatus READ fetchStatus NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // The last answer's HTTP status; 0 before one or after a failed transfer.
    Q_PROPERTY(int httpStatus READ httpStatus NOTIFY stateChanged)
    // When data was last fetched; invalid while there is none.
    Q_PROPERTY(QDateTime updatedAt READ updatedAt NOTIFY stateChanged)
public:
    // Error keeps any earlier data.
    enum class Status { Pending, Success, Error };
    Q_ENUM(Status)
    // Paused: unreachable until the next invalidation.
    enum class FetchStatus { Idle, Fetching, Paused };
    Q_ENUM(FetchStatus)
    explicit Query(QObject *parent = nullptr);
    Query(QueryClient *client, const QStringList &key, QObject *parent = nullptr);
    ~Query() override;
    QueryClient *client() const { return m_client; }
    void setClient(QueryClient *client);
    QStringList key() const { return m_key; }
    void setKey(const QStringList &key);
    QVariant data() const;
    Status status() const;
    FetchStatus fetchStatus() const;
    QString error() const;
    int httpStatus() const;
    QDateTime updatedAt() const;
signals:
    void clientChanged();
    void keyChanged();
    void dataChanged();
    void stateChanged();
    // A fetch failed after its retries.
    void failed(const QString &error);
private:
    friend class QueryClient;
    void observe();
    void unobserve();
    const QueryEntry *entry() const { return m_client ? m_entry : nullptr; }
    QPointer<QueryClient> m_client;
    QStringList m_key;
    QueryEntry *m_entry = nullptr;
};

// Caches resources by key; saves bodies in query_cache(key, hash, body, fetched_at).
class QueryClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created in C++")
public:
    // Without http, saved data shows and fetches pause.
    QueryClient(HttpClient *http, Database &db, qint64 memoryLimitBytes, int retryDelayMs = 1000,
                QObject *parent = nullptr);
    ~QueryClient() override;
    void define(const QString &prefix, QueryDefinition definition);
    // Marks keys under prefix stale; observed ones refetch.
    void invalidate(const QStringList &prefix);
    // Marks key stale unless it holds or is receiving this version: the definition's, else the answer's ETag,
    // else its body's SHA-256.
    void setVersion(const QStringList &key, const QString &hash);
private:
    friend class Query;
    QueryEntry *observe(Query *query, const QStringList &key);
    void unobserve(Query *query, QueryEntry *entry);
    void markStale(QueryEntry *entry, const std::optional<QString> &version = {});
    void load(QueryEntry *entry);
    void fetch(QueryEntry *entry);
    void request(QueryEntry *entry);
    void settle(QueryEntry *entry, const HttpResponse &response);
    void notify(QueryEntry *entry, bool data, const QString &failure = {});
    void evict();
    HttpClient *m_http;
    Database &m_db;
    qint64 m_memoryLimitBytes;
    int m_retryDelayMs;
    std::map<QString, QueryDefinition> m_definitions;
    std::map<QString, std::unique_ptr<QueryEntry>> m_entries; // By key as JSON text.
    quint64 m_clock = 0;
};
