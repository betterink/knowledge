#include "MediaStatus.h"
#include <QtQml/QQmlEngine>

MediaFailure::Kind MediaStatus::failure(const QUrl &source) const {
    const QQmlEngine *engine = qmlEngine(this);
    const auto *provider = engine && source.scheme() == "image"
                               ? dynamic_cast<MediaProvider *>(engine->imageProvider(source.host()))
                               : nullptr;
    // The id as QQuickPixmap derives it.
    return provider ? provider->failureOf(source.toString(QUrl::RemoveScheme | QUrl::RemoveAuthority).mid(1))
                    : MediaFailure::None;
}
