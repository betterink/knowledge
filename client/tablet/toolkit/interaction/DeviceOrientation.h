#pragma once
#include <QtCore/QObject>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtGui/QVector3D>

// How the device is held, from its accelerometer; flat keeps the last value.
class DeviceOrientation : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString devices MEMBER m_devices NOTIFY devicesChanged)
    // Clockwise quarter turns that keep content upright.
    Q_PROPERTY(int quarterTurns READ quarterTurns NOTIFY quarterTurnsChanged)
public:
    explicit DeviceOrientation(QObject *parent = nullptr);
    int quarterTurns() const { return m_quarterTurns; }
    // Reads off this thread, as the tablet's sensor takes seconds; ends in polled().
    void poll();
signals:
    void polled();
    void devicesChanged();
    void quarterTurnsChanged();
private:
    void follow(const QVector3D &up);
    QString m_devices = "/sys/bus/iio/devices";
    QTimer m_timer;
    int m_quarterTurns = 0;
    int m_candidate = 0;
    QThreadPool m_pool; // Last, so it drains first.
};
