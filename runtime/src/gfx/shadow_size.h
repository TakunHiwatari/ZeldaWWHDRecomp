// "Shadow maps follow the resolution" (settings.ini shadowsFollowRes): the shadow cascades (depth arrays,
// the console's 1024x1024) scale with the internal resolution, as upstream does by default; off keeps
// them at the console's size at every resolution. RedotOS: off by default. At 1.5x (1080p) on the AYN
// Thor the cascades at 1536x1536 cost about 4.8 ms of GPU a frame in Outset's forest, at 1024x1024
// about 3.6 (46.8 -> 50.5 fps); issue #67's notes: both sizes give practically the same soft edges.
// WWHD_SHADOW_SCALE=n (surfaces.cpp target_scale) still wins over both.
#pragma once
#include <atomic>

namespace gfx::shadow_size {
#ifdef WWHD_REDOTOS
inline std::atomic<bool> follow_res{false};
#else
inline std::atomic<bool> follow_res{true};
#endif
inline bool follows() { return follow_res.load(std::memory_order_relaxed); }
inline void set_follows(bool on) { follow_res.store(on, std::memory_order_relaxed); }
}  // namespace gfx::shadow_size
