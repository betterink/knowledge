#pragma once
#include "Database.h"
#include "HttpClient.h"
#include <QtCore/QCache>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QThreadPool>
#include <QtGui/QImage>
#include <QtQml/qqmlregistration.h>
#include <QtQuick/QQuickAsyncImageProvider>
#include <functional>
#include <map>
#include <memory>

// Maps a request id to the path HttpClient fetches.
using MediaSource = std::function<QString(const QString &id)>;

// Why an id's last load failed.
namespace MediaFailure {
Q_NAMESPACE
QML_ELEMENT
// Offline: no server or no transfer. Error: refused or unusable bytes.
enum Kind { None, Offline, Error };
Q_ENUM_NS(Kind)
} // namespace MediaFailure

class MediaResponse;

// Loads images by id from memory, then disk, then source.
class MediaProvider : public QQuickAsyncImageProvider {
public:
    static constexpr int maxFetches = 3;
    // Call on http's thread. Null http: cached only. Owns directory.
    MediaProvider(HttpClient *http, MediaSource source, const QString &directory, qint64 diskBytes, qint64 memoryBytes);
    ~MediaProvider() override;
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
    // None once id loads. Any thread.
    MediaFailure::Kind failureOf(const QString &id) const;
    // Of its file, upright; empty for an SVG. Any thread.
    QSize sizeOf(const QString &id) const;
private:
    friend class MediaResponse;
    struct Fetch {
        QList<MediaResponse *> waiters;
        std::unique_ptr<QObject> request; // Deleting it cancels the request.
    };
    // Kind None: the load succeeded.
    struct Failure {
        MediaFailure::Kind kind = MediaFailure::None;
        QString error;
    };
    void load(MediaResponse *response);
    void cancel(MediaResponse *response);
    void finish(MediaResponse *response, const QImage &image, const Failure &failure);
    void pump();
    void fetched(const QString &id, const HttpResponse &response);
    void settle(const QString &id, qint64 size, const Failure &failure);
    void decode(MediaResponse *response);
    void evict();
    void drop(const QString &id);
    QString pathOf(const QString &id) const;
    HttpClient *m_http;
    MediaSource m_source;
    QString m_directory;
    qint64 m_diskBytes;
    std::unique_ptr<Database> m_db;
    QString m_dbError;
    QCache<QString, QImage> m_images; // By size and id.
    std::map<QString, Fetch> m_fetches;
    QStringList m_queue; // Ids waiting for a fetch slot.
    int m_running = 0;
    qint64 m_clock = 0;
    mutable QMutex m_resultsLock;
    // Guarded by m_resultsLock.
    QHash<QString, MediaFailure::Kind> m_failures;
    QHash<QString, QSize> m_sizes;
    QThreadPool m_pool; // Last, so it drains first.
};
