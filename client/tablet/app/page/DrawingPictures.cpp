#include "DrawingPictures.h"
#include "MediaProvider.h"
#include "VaultMedia.h"
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtQml/QQmlEngine>
#include <memory>
#include <utility>

static constexpr int retryDelayMs = 3000;

void DrawingPictures::setImages(const QVariantMap &images) {
    if (images == m_images) return;
    const QVariantMap before = std::exchange(m_images, images);
    for (const auto &[fileId, picture] : images.asKeyValueRange())
        if (picture != before.value(fileId)) load(fileId);
    const auto hasLeft = [&](const auto &held) { return !images.contains(held.key()); };
    m_pictures.sizes.removeIf(hasLeft);
    if (m_pictures.files.removeIf(hasLeft)) emit picturesChanged();
}

void DrawingPictures::load(const QString &fileId) {
    const QVariant picture = m_images.value(fileId);
    const QString id = QUrl(picture.toString()).path().mid(1);
    auto *media = static_cast<MediaProvider *>(qmlEngine(this)->imageProvider(VaultMedia::provider));
    QQuickImageResponse *response = media->requestImageResponse(id, {longest, longest});
    connect(response, &QQuickImageResponse::finished, response, &QObject::deleteLater);
    connect(response, &QQuickImageResponse::finished, this, [this, fileId, picture, id, media, response] {
        // The file changed or left while this loaded.
        if (m_images.value(fileId) != picture) return;
        if (const std::unique_ptr<QQuickTextureFactory> loaded(response->textureFactory()); loaded) {
            m_pictures.files[fileId] = loaded->image();
            m_pictures.sizes[fileId] = media->sizeOf(id);
            emit picturesChanged();
        } else if (media->failureOf(id) == MediaFailure::Offline) {
            QTimer::singleShot(retryDelayMs, this, [this, fileId, picture] {
                if (m_images.value(fileId) == picture) load(fileId);
            });
        }
    });
}
