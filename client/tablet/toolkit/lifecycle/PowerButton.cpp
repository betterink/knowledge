#include "PowerButton.h"
#include "InputEvent.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <array>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <optional>
#include <poll.h>
#include <thread>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <ctime>
#include <linux/input.h>
#include <sys/ioctl.h>
static_assert(sizeof(InputEvent) == sizeof(input_event));
static_assert(InputEvent::key == EV_KEY && InputEvent::power == KEY_POWER);
#endif

namespace {

using Clock = std::chrono::steady_clock;

// The input device that has a power button, or -1.
int openPowerButton() {
#ifdef Q_OS_LINUX
    const QDir inputs("/dev/input");
    for (const QString &name : inputs.entryList({"event*"}, QDir::System)) {
        const int device = ::open(qPrintable(inputs.filePath(name)), O_RDONLY | O_CLOEXEC);
        if (device < 0) continue;
        std::array<unsigned char, KEY_MAX / 8 + 1> keys{};
        if (::ioctl(device, EVIOCGBIT(EV_KEY, keys.size()), keys.data()) >= 0
            && (keys[KEY_POWER / 8] >> (KEY_POWER % 8) & 1) != 0) {
            // Event times keep counting while the tablet sleeps.
            int clock = CLOCK_BOOTTIME;
            ::ioctl(device, EVIOCSCLOCKID, &clock);
            return device;
        }
        ::close(device);
    }
#endif
    return -1;
}

} // namespace

bool PowerButton::waitForHold(int device, std::chrono::milliseconds hold) {
    std::optional<Clock::time_point> deadline;
    std::chrono::microseconds pressedAt{};
    while (true) {
        int timeout = -1;
        if (deadline) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*deadline - Clock::now());
            if (left.count() <= 0) return true;
            timeout = int(left.count());
        }
        pollfd waiting{device, POLLIN, 0};
        const int ready = ::poll(&waiting, 1, timeout);
        if (ready == 0 || (ready < 0 && errno == EINTR)) continue;
        InputEvent event;
        if (ready < 0 || ::read(device, &event, sizeof event) != ssize_t(sizeof event)) return false;
        if (event.type != InputEvent::key || event.code != InputEvent::power) continue;
        if (event.value == InputEvent::pressed) {
            pressedAt = event.time();
            deadline = Clock::now() + hold;
        } else if (event.value == InputEvent::released && deadline) {
            // The tablet may have slept through the deadline.
            if (event.time() - pressedAt >= hold) return true;
            deadline.reset();
        }
    }
}

void PowerButton::exitOnHold() {
    const int device = openPowerButton();
    if (device < 0) return;
    std::thread([device] {
        if (!waitForHold(device, std::chrono::seconds(3))) {
            qWarning() << "The power button can no longer be read";
            return;
        }
        qInfo() << "Power button held: exiting";
        QCoreApplication::quit();
        std::this_thread::sleep_for(std::chrono::seconds(3));
        ::kill(::getpid(), SIGKILL);
    }).detach();
}
