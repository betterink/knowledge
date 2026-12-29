#include "InputEvent.h"
#include "PowerButton.h"
#include "TestSupport.h"
#include <array>
#include <initializer_list>
#include <unistd.h>

namespace {

constexpr std::chrono::milliseconds hold(100);

InputEvent button(std::int32_t value, std::int64_t second, std::uint16_t code = InputEvent::power) {
    return {second, 0, InputEvent::key, code, value};
}

// Whether these events count as a hold; the device then stays open or ends.
bool held(std::initializer_list<InputEvent> events, bool ends) {
    std::array<int, 2> pipe{};
    check(::pipe(pipe.data()) == 0, "the pipe opens");
    for (const InputEvent &event : events)
        check(::write(pipe[1], &event, sizeof event) == ssize_t(sizeof event), "the event is written");
    if (ends) ::close(pipe[1]);
    const bool result = PowerButton::waitForHold(pipe[0], hold);
    if (!ends) ::close(pipe[1]);
    ::close(pipe[0]);
    return result;
}

} // namespace

int main() {
    constexpr std::uint16_t volume = 115;
    const InputEvent press = button(InputEvent::pressed, 10);
    const InputEvent release = button(InputEvent::released, 10);
    check(held({press}, false), "a button that stays down is a hold");
    check(!held({press, release}, true), "a short press is not a hold");
    check(held({press, release, press}, false), "a hold after a short press counts");
    check(held({press, button(InputEvent::released, 20)}, true), "a hold the tablet slept through counts");
    check(!held({button(InputEvent::pressed, 10, volume), button(InputEvent::released, 20, volume)}, true),
          "another button does not count");
    check(!held({release}, true), "a release without a press is not a hold");
    return failures == 0 ? 0 : 1;
}
