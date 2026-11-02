// "Lighting buffers follow the resolution" (settings.ini lightFollowsRes): the game's 960x540 buffers (the
// light buffer, ambient occlusion in R and the sun shadow mask in G, its separable blur's intermediate,
// and the depth-of-field / blur chain beside it) scale with the internal resolution, as upstream does by
// default; off keeps them at the console's 960x540 at every resolution, as the bloom chain already is
// (target_size.h). RedotOS: off by default. On the AYN Thor at 1.5x (1080p) their four passes took about
// 1.9 ms of GPU a frame at 1440x810, 0.8 ms at 960x540: Outset's forest at 60 fps 50.6 -> 55.8, Forest
// Haven 57.4 -> 59.9. The blurs' area-sampled taps (area_sample.h) read the console's footprint either way.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace gfx::light_size {
// (WWHD_LIGHT_FOLLOWS_RES=0/1 wins over the default and the saved setting)
inline std::atomic<bool> follow_res{[] {
    if (const char* e = std::getenv("WWHD_LIGHT_FOLLOWS_RES")) return std::atoi(e) != 0;
#ifdef WWHD_REDOTOS
    return false;
#else
    return true;
#endif
}()};
inline bool follows() { return follow_res.load(std::memory_order_relaxed); }
inline void set_follows(bool on) { follow_res.store(on, std::memory_order_relaxed); }
// a guest colour target the option keeps at the console's size
inline bool console_sized(uint32_t width, uint32_t height, bool depth, uint32_t slices) {
    return !follows() && !depth && slices == 1 && width == 960 && height == 540;
}
}  // namespace gfx::light_size
