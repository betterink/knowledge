#include "DeviceOrientation.h"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <chrono>
#include <cmath>
#include <optional>

namespace {

constexpr std::chrono::milliseconds interval(500);
constexpr float upright = 0.75f;

QString read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll()).trimmed() : QString();
}

// Which way is up in the device's frame, as a unit vector: x right, y up the screen.
std::optional<QVector3D> upward(const QString &device) {
    QVector3D raw;
    const QString axes = "xyz";
    for (int axis = 0; axis < 3; ++axis) {
        bool ok = false;
        raw[axis] = read(device + "/in_accel_" + axes[axis] + "_raw").toFloat(&ok);
        if (!ok) return std::nullopt;
    }
    const QStringList rows = read(device + "/in_accel_mount_matrix").split(';');
    if (rows.size() != 3) return std::nullopt;
    QVector3D mounted;
    for (int row = 0; row < 3; ++row) {
        const QStringList cells = rows[row].split(',');
        if (cells.size() != 3) return std::nullopt;
        for (int column = 0; column < 3; ++column)
            mounted[row] += cells[column].trimmed().toFloat() * raw[column];
    }
    return mounted.normalized();
}

QString accelerometer(const QDir &devices) {
    for (const QString &name : devices.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (devices.exists(name + "/in_accel_mount_matrix")) return devices.filePath(name);
    return {};
}

} // namespace

DeviceOrientation::DeviceOrientation(QObject *parent) : QObject(parent) {
    m_pool.setMaxThreadCount(1);
    m_timer.setSingleShot(true);
    m_timer.setInterval(interval);
    connect(&m_timer, &QTimer::timeout, this, &DeviceOrientation::poll);
    connect(this, &DeviceOrientation::polled, &m_timer, qOverload<>(&QTimer::start));
    m_timer.start();
}

void DeviceOrientation::poll() {
    m_pool.start([this, devices = m_devices] {
        const auto up = upward(accelerometer(QDir(devices)));
        QMetaObject::invokeMethod(
            this,
            [this, up] {
                if (up) follow(*up);
                emit polled();
            },
            Qt::QueuedConnection);
    });
}

void DeviceOrientation::follow(const QVector3D &up) {
    int turns = m_quarterTurns;
    if (std::abs(up.y()) > upright) turns = up.y() > 0 ? 0 : 2;
    else if (std::abs(up.x()) > upright) turns = up.x() > 0 ? 1 : 3;
    // Two readings must agree, so a knock does not turn the page.
    if (turns == m_candidate && turns != m_quarterTurns) {
        m_quarterTurns = turns;
        emit quarterTurnsChanged();
    }
    m_candidate = turns;
}
