#include "QueryClient.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDebug>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <algorithm>
#include <optional>
#include <vector>

static constexpr int maxRetries = 3;
// UTC, in SQLite's CURRENT_TIMESTAMP format.
static const QString timestampFormat = "yyyy-MM-dd HH:mm:ss";

struct QueryEntry {
    QStringList key;
    QString id; // The key as JSON text.
    // In memory; when absent, a valid updatedAt means saved.
    std::optional<QVariant> data;
    qint64 bytes = 0; // Body size while data is in memory.
    QString hash;
    QDateTime updatedAt;
    Query::Status status = Query::Status::Pending;
    Query::FetchStatus fetchStatus = Query::FetchStatus::Idle;
    QString error;
    int httpStatus = 0;
    bool stale = true;              // Needs a request sent after the last invalidation.
    std::optional<QString> awaited; // An answer in flight at this version clears stale.
    int failures = 0;
    std::unique_ptr<QObject> fetch; // Request or retry wait; deleting it cancels.
    QList<Query *> observers;
    quint64 usedAt = 0;
};

// The server's ETag without quotes, else the body's SHA-256.
static QString versionOf(const HttpResponse &response) {
    QByteArray tag = response.etag;
    if (tag.size() >= 2 && tag.startsWith('"') && tag.endsWith('"')) tag = tag.mid(1, tag.size() - 2);
    if (!tag.isEmpty()) return QString::fromUtf8(tag);
    return QCryptographicHash::hash(response.body, QCryptographicHash::Sha256).toHex();
}

static QString idOf(const QStringList &key) {
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(key)).toJson(QJsonDocument::Compact));
}

Query::Query(QObject *parent) : QObject(parent) {}

Query::Query(QueryClient *client, const QStringList &key, QObject *parent)
    : QObject(parent), m_client(client), m_key(key) {
    observe();
}

Query::~Query() { unobserve(); }

void Query::setClient(QueryClient *client) {
    if (client == m_client) return;
    unobserve();
    m_client = client;
    observe();
    emit clientChanged();
}

void Query::setKey(const QStringList &key) {
    if (key == m_key) return;
    unobserve();
    m_key = key;
    observe();
    emit keyChanged();
}

void Query::observe() {
    if (m_client && !m_key.isEmpty()) m_entry = m_client->observe(this, m_key);
    emit dataChanged();
    emit stateChanged();
}

void Query::unobserve() {
    if (m_client && m_entry) m_client->unobserve(this, m_entry);
    m_entry = nullptr;
}

QVariant Query::data() const { return entry() && entry()->data ? *entry()->data : QVariant(); }
Query::Status Query::status() const { return entry() ? entry()->status : Status::Pending; }
Query::FetchStatus Query::fetchStatus() const { return entry() ? entry()->fetchStatus : FetchStatus::Idle; }
QString Query::error() const { return entry() ? entry()->error : QString(); }
int Query::httpStatus() const { return entry() ? entry()->httpStatus : 0; }
QDateTime Query::updatedAt() const { return entry() ? entry()->updatedAt : QDateTime(); }

QueryClient::QueryClient(HttpClient *http, Database &db, qint64 memoryLimitBytes, int retryDelayMs, QObject *parent)
    : QObject(parent), m_http(http), m_db(db), m_memoryLimitBytes(memoryLimitBytes), m_retryDelayMs(retryDelayMs) {
    const auto rows = m_db.query("SELECT key, hash, fetched_at FROM query_cache");
    if (!rows) qWarning().noquote() << "Query cache unreadable:" << m_db.lastError();
    for (const QVariantList &row : rows.value_or(QList<QVariantList>())) {
        auto entry = std::make_unique<QueryEntry>();
        entry->id = row[0].toString();
        entry->key = QJsonDocument::fromJson(entry->id.toUtf8()).toVariant().toStringList();
        entry->hash = row[1].toString();
        entry->updatedAt = QDateTime::fromString(row[2].toString() + "Z", timestampFormat + "t");
        entry->status = Query::Status::Success;
        m_entries[entry->id] = std::move(entry);
    }
}

QueryClient::~QueryClient() = default;

void QueryClient::define(const QString &prefix, QueryDefinition definition) {
    m_definitions[prefix] = std::move(definition);
}

void QueryClient::invalidate(const QStringList &prefix) {
    std::vector<QueryEntry *> matches;
    for (const auto &[id, entry] : m_entries)
        if (entry->key.mid(0, prefix.size()) == prefix) matches.push_back(entry.get());
    for (QueryEntry *entry : matches)
        markStale(entry);
}

void QueryClient::setVersion(const QStringList &key, const QString &hash) {
    const auto found = m_entries.find(idOf(key));
    if (found == m_entries.end()) return;
    QueryEntry *entry = found->second.get();
    const auto definition = m_definitions.find(key.value(0));
    const bool versioned = entry->data && definition != m_definitions.end() && definition->second.version;
    const QString held = versioned ? definition->second.version(*entry->data) : entry->hash;
    // The version is only current for a settled success.
    if (held != hash || entry->status != Query::Status::Success || entry->fetchStatus == Query::FetchStatus::Fetching)
        markStale(entry, hash);
    else if (!versioned) entry->stale = false; // Versioned data can change within one version.
}

QueryEntry *QueryClient::observe(Query *query, const QStringList &key) {
    const QString id = idOf(key);
    std::unique_ptr<QueryEntry> &slot = m_entries[id];
    if (!slot) slot.reset(new QueryEntry{key, id});
    QueryEntry *entry = slot.get();
    load(entry);
    if (entry->stale && entry->fetchStatus != Query::FetchStatus::Fetching) fetch(entry);
    entry->observers.append(query);
    entry->usedAt = ++m_clock;
    evict();
    return entry;
}

void QueryClient::unobserve(Query *query, QueryEntry *entry) {
    entry->observers.removeOne(query);
    entry->usedAt = ++m_clock;
    evict();
}

void QueryClient::markStale(QueryEntry *entry, const std::optional<QString> &version) {
    // No version can settle an earlier invalidation.
    if (!entry->stale || entry->awaited) entry->awaited = version;
    entry->stale = true;
    if (entry->fetchStatus == Query::FetchStatus::Fetching) return; // Refetches once it settles.
    if (entry->observers.isEmpty()) entry->fetchStatus = Query::FetchStatus::Idle;
    else fetch(entry);
}

void QueryClient::load(QueryEntry *entry) {
    const auto definition = m_definitions.find(entry->key.value(0));
    if (entry->data || !entry->updatedAt.isValid() || definition == m_definitions.end()) return;
    const auto rows = m_db.query("SELECT hash, body FROM query_cache WHERE key = ?", {entry->id});
    QString error = !rows                                        ? m_db.lastError()
                    : rows->isEmpty()                            ? QString("no saved body")
                    : rows->first()[0].toString() != entry->hash ? QString("saved body is another version")
                                                                 : QString();
    const QByteArray body = error.isEmpty() ? rows->first()[1].toByteArray() : QByteArray();
    QVariant data = error.isEmpty() ? definition->second.parse(body, &error) : QVariant();
    if (!error.isEmpty()) {
        qWarning().noquote() << "Query cache unreadable for" << entry->id << error;
        entry->hash.clear();
        entry->updatedAt = {};
        entry->status = Query::Status::Pending;
        entry->stale = true;
        return;
    }
    entry->data = std::move(data);
    entry->bytes = body.size();
}

void QueryClient::fetch(QueryEntry *entry) {
    if (!m_definitions.count(entry->key.value(0))) {
        qWarning().noquote() << "Query: nothing defines" << entry->id;
        return;
    }
    entry->fetchStatus = m_http ? Query::FetchStatus::Fetching : Query::FetchStatus::Paused;
    if (m_http) {
        entry->fetch = std::make_unique<QObject>();
        request(entry);
    }
    notify(entry, false);
}

void QueryClient::request(QueryEntry *entry) {
    entry->stale = false;
    entry->awaited.reset();
    const QueryDefinition &definition = m_definitions.at(entry->key.value(0));
    const QString path = definition.url(entry->key);
    const auto done = [this, entry](const HttpResponse &response) { settle(entry, response); };
    if (definition.postBody)
        m_http->postJson(path, definition.postBody(entry->key, entry->data.value_or(QVariant())), entry->fetch.get(),
                         done);
    else m_http->get(path, entry->fetch.get(), done);
}

void QueryClient::settle(QueryEntry *entry, const HttpResponse &response) {
    const bool transferFailed = !response.error.isEmpty();
    if (transferFailed && entry->failures < maxRetries) {
        QTimer::singleShot(m_retryDelayMs << entry->failures++, entry->fetch.get(), [this, entry] { request(entry); });
        return;
    }
    entry->fetch.release()->deleteLater(); // This reply's handler is still running.
    entry->failures = 0;
    entry->httpStatus = transferFailed ? 0 : response.status;
    QString error = response.ok()    ? QString()
                    : transferFailed ? response.error
                                     : QString("HTTP %1").arg(response.status);
    const QString hash = versionOf(response);
    const bool changed = error.isEmpty() && (hash != entry->hash || !entry->data);
    const QueryDefinition &definition = m_definitions.at(entry->key.value(0));
    QVariant data = changed ? definition.parse(response.body, &error) : entry->data.value_or(QVariant());
    if (!error.isEmpty()) {
        qWarning().noquote() << "Query" << entry->id << "failed:" << error;
        const bool invalidated = entry->stale;
        entry->stale = true;
        entry->status = Query::Status::Error;
        entry->error = error;
        entry->fetchStatus = transferFailed ? Query::FetchStatus::Paused : Query::FetchStatus::Idle;
        notify(entry, false, error);
        if (invalidated && !entry->observers.isEmpty()) fetch(entry); // Invalidated while in flight.
        return;
    }
    const QString received = definition.version ? definition.version(data) : hash;
    if (entry->awaited == received) entry->stale = false;
    if (definition.postBody && entry->stale) { // Superseded while in flight.
        entry->fetchStatus = Query::FetchStatus::Idle;
        if (!entry->observers.isEmpty()) fetch(entry);
        return;
    }
    if (changed) {
        entry->data = std::move(data);
        entry->bytes = response.body.size();
        entry->hash = hash;
    }
    entry->updatedAt = QDateTime::currentDateTimeUtc();
    entry->status = Query::Status::Success;
    entry->error.clear();
    entry->fetchStatus = Query::FetchStatus::Idle;
    if (!m_db.exec("INSERT INTO query_cache(key, hash, body, fetched_at) VALUES(?, ?, ?, ?) ON CONFLICT(key)"
                   " DO UPDATE SET hash = excluded.hash, body = excluded.body, fetched_at = excluded.fetched_at",
                   {entry->id, hash, response.body, entry->updatedAt.toString(timestampFormat)}))
        qWarning().noquote() << "Query cache write failed for" << entry->id << m_db.lastError();
    evict();
    notify(entry, changed);
    if (entry->stale && !entry->observers.isEmpty()) fetch(entry); // Invalidated while in flight.
}

void QueryClient::notify(QueryEntry *entry, bool data, const QString &failure) {
    // A handler may delete another observer.
    const QList<QPointer<Query>> observers(entry->observers.begin(), entry->observers.end());
    for (const QPointer<Query> &query : observers) {
        if (query && data) emit query->dataChanged();
        if (query) emit query->stateChanged();
        if (query && !failure.isEmpty()) emit query->failed(failure);
    }
}

void QueryClient::evict() {
    qint64 bytes = 0;
    std::vector<QueryEntry *> unobserved;
    for (const auto &[id, entry] : m_entries) {
        if (!entry->data) continue;
        bytes += entry->bytes;
        if (entry->observers.isEmpty()) unobserved.push_back(entry.get());
    }
    std::sort(unobserved.begin(), unobserved.end(),
              [](const QueryEntry *a, const QueryEntry *b) { return a->usedAt < b->usedAt; });
    for (auto it = unobserved.begin(); bytes > m_memoryLimitBytes && it != unobserved.end(); ++it) {
        bytes -= (*it)->bytes;
        (*it)->data.reset();
        (*it)->bytes = 0;
    }
}
