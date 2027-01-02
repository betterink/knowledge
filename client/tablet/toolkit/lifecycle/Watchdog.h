#pragma once
class QCoreApplication;

namespace Watchdog {
// Tells systemd that app runs, then keeps telling it while the event loop turns.
// Without systemd's NOTIFY_SOCKET it does nothing.
void start(QCoreApplication &app);
} // namespace Watchdog
