#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace r5_slow_render {
// Diagnostic surrogate only: background QoS is not hard CPU affinity.
inline bool enabled_value(const char* value) noexcept {
    return value && !std::strcmp(value, "1");
}
inline bool requested() noexcept {
    return false;
}
// Called once at entry of ONLY GX2 render and Vulkan record. True means the
// override was requested, including failure: never hide a failed request by
// subsequently boosting the thread. A benchmark must reject nonzero errors or
// an actual class other than background. Guest-thread QoS remains unchanged.
inline bool apply(const char* thread) noexcept {
    (void)thread;
    return false;
}
} // namespace r5_slow_render
