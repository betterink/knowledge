#include "Watchdog.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QTimer>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

// The protocol of sd_notify(3): one datagram to the socket systemd names.
void notify(const QByteArray &path, const QByteArray &message) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof address.sun_path)) return;
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()));
    // A leading @ names an abstract socket.
    if (address.sun_path[0] == '@') address.sun_path[0] = '\0';
    const int descriptor = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (descriptor < 0) return;
    const auto length = socklen_t(offsetof(sockaddr_un, sun_path) + size_t(path.size()));
    if (::sendto(descriptor, message.constData(), size_t(message.size()), 0,
                 reinterpret_cast<const sockaddr *>(&address), length)
        < 0)
        qWarning() << "Watchdog signal failed:" << std::strerror(errno);
    ::close(descriptor);
}

} // namespace

void Watchdog::start(QCoreApplication &app) {
    const QByteArray path = qgetenv("NOTIFY_SOCKET");
    if (path.isEmpty()) return;
    QTimer::singleShot(0, &app, [path] { notify(path, "READY=1"); });
    const std::chrono::microseconds limit(qEnvironmentVariable("WATCHDOG_USEC").toLongLong());
    if (limit.count() <= 0) return;
    auto *timer = new QTimer(&app);
    QObject::connect(timer, &QTimer::timeout, &app, [path] { notify(path, "WATCHDOG=1"); });
    timer->start(
        std::max(std::chrono::duration_cast<std::chrono::milliseconds>(limit) / 3, std::chrono::milliseconds(1)));
}
