#pragma once
#include <chrono>
#include <thread>

namespace host {
inline void sleep_until(std::chrono::steady_clock::time_point deadline) {
    std::this_thread::sleep_until(deadline);
}
}
