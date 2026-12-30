#pragma once
#include <chrono>
#include <cstdint>

// Linux's input_event on a 64-bit system, so tests can write one on a Mac.
struct InputEvent {
    static constexpr std::uint16_t key = 1;
    static constexpr std::uint16_t power = 116;
    static constexpr std::int32_t released = 0;
    static constexpr std::int32_t pressed = 1;

    std::int64_t seconds = 0;
    std::int64_t microseconds = 0;
    std::uint16_t type = 0;
    std::uint16_t code = 0;
    std::int32_t value = 0;

    std::chrono::microseconds time() const {
        return std::chrono::seconds(seconds) + std::chrono::microseconds(microseconds);
    }
};
