#pragma once
#include <chrono>

namespace PowerButton {
// Ends the app when the tablet's power button is held for 3 seconds: asks it to
// quit, then kills it if it does not. Works while the event loop is blocked.
void exitOnHold();
// Reads input events until the power button is held; false when the device ends.
bool waitForHold(int device, std::chrono::milliseconds hold);
} // namespace PowerButton
