#include "MediaProvider.h"
#include <QtCore/QCryptographicHash>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtGui/QImageReader>
#include <QtQuick/QQuickTextureFactory>

class MediaResponse : public QQuickImageResponse {
public:
    MediaResponse(MediaProvider *provider, const QString &id, const QSize &requested)
        : provider(provider), id(id), requested(requested) {}
    QQuickTextureFactory *textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_error; }
    // Engine thread: drop queued work, then finish.
    void cancel() override {
        QMetaObject::invokeMethod(
            this,
            [this] {
                provider->cancel(this);
                finish({}, "Cancelled");
            },
            Qt::QueuedConnection);
    }
    void finish(const QImage &image, const QString &error) {
        if (m_finished) return;
        m_finished = true;
        m_image = image;
        m_error = error;
        emit finished();
    }
    MediaProvider *const provider;
    const QString id;
    const QSize requested;
private:
    QImage m_image;
    QString m_error;
    bool m_finished = false;
};

// Fits within requested keeping aspect; never enlarges.
static QSize fitted(const QSize &source, const QSize &requested) {
    const QSize bound(requested.width() > 0 ? requested.width() : source.width(),
                      requested.height() > 0 ? requested.height() : source.height());
    return source.scaled(bound.boundedTo(source), Qt::KeepAspectRatio);
}

static QString fileOf(const QString &id) {
    return QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex();
}

static QString memoryKey(const QString &id, const QSize &requested) {
    return QString::number(requested.width()) + 'x' + QString::number(requested.height()) + ' ' + id;
}

MediaProvider::MediaProvider(HttpClient *http, MediaSource source, const QString &directory, qint64 diskBytes,
                             qint64 memoryBytes)
    : m_http(http), m_source(std::move(source)), m_directory(directory), m_diskBytes(diskBytes), m_images(memoryBytes) {
    m_db = Database::open(QDir(directory).filePath("media.db"),
                          {"CREATE TABLE media_cache(id TEXT PRIMARY KEY, file TEXT, size INTEGER, last_used INTEGER)"},
                          &m_dbError);
    const auto rows = m_db ? m_db->query("SELECT file, last_used FROM media_cache") : std::nullopt;
    if (!rows) {
        qWarning().noquote() << "Media cache unavailable:" << (m_db ? m_db->lastError() : m_dbError);
        return;
    }
    QSet<QString> files;
    for (const QVariantList &row : *rows) {
        files.insert(row[0].toString());
        m_clock = std::max(m_clock, row[1].toLongLong());
    }
    // Removes files a crash left without a row.
    for (const QString &name : QDir(directory).entryList(QDir::Files))
        if (!name.startsWith("media.db") && !files.contains(name)) QFile::remove(QDir(directory).filePath(name));
}

MediaProvider::~MediaProvider() = default;

QQuickImageResponse *MediaProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    // Reader thread: hand the response to the cache's thread.
    auto *response = new MediaResponse(this, id, requestedSize);
    response->moveToThread(thread());
    QMetaObject::invokeMethod(response, [this, response] { load(response); }, Qt::QueuedConnection);
    return response;
}

void MediaProvider::load(MediaResponse *response) {
    if (!m_db) return finish(response, {}, {MediaFailure::Error, "Media cache unavailable: " + m_dbError});
    m_db->exec("UPDATE media_cache SET last_used = ? WHERE id = ?", {++m_clock, response->id});
    if (const QImage *image = m_images.object(memoryKey(response->id, response->requested)))
        return finish(response, *image, {});
    const auto rows = m_db->query("SELECT 1 FROM media_cache WHERE id = ?", {response->id});
    if (rows && !rows->isEmpty()) return decode(response);
    if (!m_http) return finish(response, {}, {MediaFailure::Offline, "Offline and not cached"});
    const auto [it, added] = m_fetches.try_emplace(response->id);
    it->second.waiters.append(response);
    if (!added) return;
    m_queue.append(response->id);
    pump();
}

void MediaProvider::cancel(MediaResponse *response) {
    const auto it = m_fetches.find(response->id);
    if (it == m_fetches.end()) return;
    it->second.waiters.removeOne(response);
    if (it->second.waiters.isEmpty() && m_queue.removeOne(response->id)) m_fetches.erase(it);
}

// Every load ends here, so failureOf holds before Image sees the result.
void MediaProvider::finish(MediaResponse *response, const QImage &image, const Failure &failure) {
    {
        const QMutexLocker lock(&m_resultsLock);
        if (failure.kind == MediaFailure::None) m_failures.remove(response->id);
        else m_failures.insert(response->id, failure.kind);
    }
    response->finish(image, failure.error);
}

MediaFailure::Kind MediaProvider::failureOf(const QString &id) const {
    const QMutexLocker lock(&m_resultsLock);
    return m_failures.value(id, MediaFailure::None);
}

QSize MediaProvider::sizeOf(const QString &id) const {
    const QMutexLocker lock(&m_resultsLock);
    return m_sizes.value(id);
}

void MediaProvider::pump() {
    while (m_running < maxFetches && !m_queue.isEmpty()) {
        const QString id = m_queue.takeFirst();
        Fetch &fetch = m_fetches.at(id);
        fetch.request = std::make_unique<QObject>();
        ++m_running;
        m_http->get(m_source(id), fetch.request.get(), [this, id](const HttpResponse &reply) { fetched(id, reply); });
    }
}

void MediaProvider::fetched(const QString &id, const HttpResponse &response) {
    m_fetches.at(id).request.release()->deleteLater(); // The reply's handler is still running.
    --m_running;
    pump();
    if (!response.error.isEmpty()) return settle(id, 0, {MediaFailure::Offline, response.error});
    if (!response.ok()) return settle(id, 0, {MediaFailure::Error, QString("HTTP %1").arg(response.status)});
    m_pool.start([this, id, path = pathOf(id), body = response.body] {
        QSaveFile file(path);
        const bool written = file.open(QIODevice::WriteOnly) && file.write(body) == body.size() && file.commit();
        const Failure failure = written ? Failure() : Failure{MediaFailure::Error, file.errorString()};
        QMetaObject::invokeMethod(
            this, [this, id, size = body.size(), failure] { settle(id, size, failure); }, Qt::QueuedConnection);
    });
}

void MediaProvider::settle(const QString &id, qint64 size, const Failure &failure) {
    const bool saved = failure.kind == MediaFailure::None;
    if (saved
        && !m_db->exec("INSERT OR REPLACE INTO media_cache(id, file, size, last_used) VALUES(?, ?, ?, ?)",
                       {id, fileOf(id), size, ++m_clock}))
        qWarning().noquote() << "Media cache write failed for" << id << m_db->lastError();
    if (saved) evict();
    const QList<MediaResponse *> waiters = m_fetches.extract(id).mapped().waiters;
    for (MediaResponse *response : waiters)
        if (saved) decode(response);
        else finish(response, {}, failure);
}

void MediaProvider::decode(MediaResponse *response) {
    m_pool.start([this, response = QPointer<MediaResponse>(response), id = response->id,
                  requested = response->requested, path = pathOf(response->id)] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        // The size to scale to is the stored one, before the turn.
        const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
        const QSize stored = turned ? requested.transposed() : requested;
        // Browsers count the pixels of an SVG differently.
        const QSize size = reader.format().startsWith("svg") ? QSize() : reader.size();
        if (reader.size().isValid()) reader.setScaledSize(fitted(reader.size(), stored));
        const QImage image = reader.read();
        const Failure failure = image.isNull() ? Failure{MediaFailure::Error, reader.errorString()} : Failure();
        QMetaObject::invokeMethod(
            this,
            [this, response, id, requested, original = turned ? size.transposed() : size, image, failure] {
                if (image.isNull()) drop(id); // Unreadable bytes refetch next time.
                else m_images.insert(memoryKey(id, requested), new QImage(image), image.sizeInBytes());
                {
                    const QMutexLocker lock(&m_resultsLock);
                    m_sizes.insert(id, original);
                }
                if (response) finish(response, image, failure);
            },
            Qt::QueuedConnection);
    });
}

// Keeps the newest entries that fit; the newest always stays.
void MediaProvider::evict() {
    const auto rows = m_db->query("SELECT id, size FROM media_cache ORDER BY last_used DESC");
    qint64 kept = 0;
    for (qsizetype i = 0; rows && i < rows->size(); ++i)
        if ((kept += rows->at(i)[1].toLongLong()) > m_diskBytes && i > 0) drop(rows->at(i)[0].toString());
}

void MediaProvider::drop(const QString &id) {
    m_db->exec("DELETE FROM media_cache WHERE id = ?", {id});
    QFile::remove(pathOf(id));
}

QString MediaProvider::pathOf(const QString &id) const { return QDir(m_directory).filePath(fileOf(id)); }
