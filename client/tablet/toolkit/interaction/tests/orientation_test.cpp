#include "DeviceOrientation.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <limits>
#include <memory>
#include <sys/stat.h>

namespace {

void read(DeviceOrientation &orientation) {
    QEventLoop loop;
    QObject::connect(&orientation, &DeviceOrientation::polled, &loop, &QEventLoop::quit);
    orientation.poll();
    loop.exec();
}

// How long poll() holds its caller while the sensor gives no reading.
qint64 blockedBySlowSensor(DeviceOrientation &orientation, const QString &path) {
    // A pipe without a writer blocks its reader.
    QFile::remove(path);
    if (mkfifo(QFile::encodeName(path).constData(), 0600) != 0) return std::numeric_limits<qint64>::max();
    QElapsedTimer clock;
    clock.start();
    // Frees a caller that does block, so the test ends.
    const std::unique_ptr<QThread> writer(QThread::create([path] {
        QThread::msleep(2000);
        QFile pipe(path);
        if (pipe.open(QIODevice::WriteOnly)) pipe.write("0\n");
    }));
    writer->start();
    orientation.poll();
    QCoreApplication::processEvents();
    const qint64 blocked = clock.elapsed();
    writer->wait();
    return blocked;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir devices;
    const QString sensor = devices.filePath("iio:device0/");
    QDir().mkpath(sensor);
    const auto write = [&](const QString &name, const QByteArray &value) {
        QFile file(sensor + name);
        return file.open(QIODevice::WriteOnly) && file.write(value + "\n") > 0;
    };
    // The Paper Pro's own matrix.
    write("in_accel_mount_matrix", "0, 1, 0; 1, 0, 0; 0, 0, -1");
    DeviceOrientation orientation;
    orientation.setProperty("devices", devices.path());
    const auto hold = [&](int x, int y, int z) {
        write("in_accel_x_raw", QByteArray::number(x));
        write("in_accel_y_raw", QByteArray::number(y));
        write("in_accel_z_raw", QByteArray::number(z));
        read(orientation);
        const int first = orientation.quarterTurns();
        read(orientation);
        return std::pair(first, orientation.quarterTurns());
    };
    const struct {
        const char *name;
        int x, y, z, before, after;
    } cases[] = {
        {"upright", 16384, 0, 0, 0, 0},
        {"right edge up", 0, 16384, 0, 0, 1},
        {"flat keeps the turn", -250, -290, -17300, 1, 1},
        {"upside down", -16384, 0, 0, 1, 2},
        {"left edge up", 0, -16384, 0, 2, 3},
        {"tilted keeps the turn", 11000, 0, -12000, 3, 3},
        {"upright again", 16384, 0, 0, 3, 0},
    };
    for (const auto &test : cases) {
        const auto turns = hold(test.x, test.y, test.z);
        if (turns == std::pair(test.before, test.after)) continue;
        qWarning() << "FAIL" << test.name << turns.first << turns.second;
        return 1;
    }
    if (const qint64 blocked = blockedBySlowSensor(orientation, sensor + "in_accel_x_raw"); blocked > 1000) {
        qWarning() << "FAIL a slow sensor holds up the caller for" << blocked << "ms";
        return 1;
    }
    qInfo() << "PASS: orientation follows the accelerometer after two readings";
    return 0;
}
