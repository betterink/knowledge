#pragma once
#include "Database.h"
#include "HttpClient.h"
#include <QtCore/QCache>
#include <QtCore/QThreadPool>
#include <QtGui/QImage>
#include <QtQuick/QQuickAsyncImageProvider>
#include <functional>
#include <map>
#include <memory>

// Maps a request id to the path HttpClient fetches.
using MediaSource = std::function<QString(const QString &id)>;

class MediaResponse;

// Loads images by id from memory, then disk, then source.
class MediaProvider : public QQuickAsyncImageProvider {
public:
    static constexpr int maxFetches = 3;
    // Call on http's thread. Null http: cached only. Owns directory.
    MediaProvider(HttpClient *http, MediaSource source, const QString &directory, qint64 diskBytes, qint64 memoryBytes);
    ~MediaProvider() override;
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
private:
    friend class MediaResponse;
    struct Fetch {
        QList<MediaResponse *> waiters;
        std::unique_ptr<QObject> request; // Deleting it cancels the request.
    };
    void load(MediaResponse *response);
    void cancel(MediaResponse *response);
    void pump();
    void fetched(const QString &id, const HttpResponse &response);
    void settle(const QString &id, qint64 size, const QString &error);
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
    QThreadPool m_pool; // Last, so it drains first.
};
