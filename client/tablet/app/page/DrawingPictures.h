#pragma once
#include "Scene.h"
#include <QtCore/QObject>
#include <QtCore/QVariantMap>
#include <QtQml/qqmlregistration.h>

// Holds the pictures of a drawing's images while something shows them.
class DrawingPictures : public QObject {
    Q_OBJECT
    QML_ELEMENT
    // The vault picture of each image, by file ID.
    Q_PROPERTY(QVariantMap images READ images WRITE setImages REQUIRED)
    // Those loaded so far.
    Q_PROPERTY(excalidraw::Pictures pictures READ pictures NOTIFY picturesChanged)
public:
    // The longest side of a loaded picture, in pixels.
    static constexpr int longest = 1024;
    using QObject::QObject;
    QVariantMap images() const { return m_images; }
    void setImages(const QVariantMap &images);
    const excalidraw::Pictures &pictures() const { return m_pictures; }
signals:
    void picturesChanged();
private:
    void load(const QString &fileId);
    QVariantMap m_images;
    excalidraw::Pictures m_pictures;
};
