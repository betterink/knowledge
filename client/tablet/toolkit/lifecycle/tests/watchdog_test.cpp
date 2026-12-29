#include "TestSupport.h"
#include "Watchdog.h"
#include <QtCore/QTemporaryDir>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

// The messages waiting on a socket, oldest first.
QByteArrayList received(int descriptor) {
    QByteArrayList messages;
    char buffer[64];
    for (ssize_t size = 0; (size = ::recv(descriptor, buffer, sizeof buffer, MSG_DONTWAIT)) > 0;)
        messages << QByteArray(buffer, size);
    return messages;
}

} // namespace

int main(int argc, char **argv) {
    const QTemporaryDir directory("/tmp/watchdog-XXXXXX");
    const QByteArray path = directory.filePath("notify").toUtf8();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()));
    const int systemd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    check(::bind(systemd, reinterpret_cast<const sockaddr *>(&address), sizeof address) == 0, "the socket is bound");

    QCoreApplication app(argc, argv);
    QByteArrayList messages;
    const auto arrived = [&](qsizetype count) {
        messages += received(systemd);
        return messages.size() >= count;
    };

    Watchdog::start(app);
    check(!waitUntil([&] { return arrived(1); }, 100), "nothing is sent without a socket name");

    qputenv("NOTIFY_SOCKET", path);
    qputenv("WATCHDOG_USEC", "300000");
    Watchdog::start(app);
    check(!arrived(1), "the app is not ready before its event loop turns");
    check(waitUntil([&] { return arrived(4); }), "signals keep coming");
    check(messages.value(0) == "READY=1", "the first signal says ready");
    check(messages.mid(1).count("WATCHDOG=1") == messages.size() - 1, "later signals feed the watchdog");

    received(systemd);
    ::usleep(400'000);
    check(received(systemd).isEmpty(), "a blocked event loop sends nothing");
    ::close(systemd);
    return failures == 0 ? 0 : 1;
}
