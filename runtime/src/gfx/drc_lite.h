// The GamePad screen at 1x and 30 fps (RedotOS default; WWHD_DRC_LITE=0/1 wins): it only shows the game's
// UI, so on the AYN Thor it need not follow the internal resolution or the interpolated frame rate.
//  - its render targets (854x480 and their reductions, surfaces.cpp drc_shaped) keep the console's size;
//  - on interpolation hold passes (no new logic step) the render thread skips the draws, clears and
//    copies into them and the copy to the GamePad's scan buffer (gx2_core.cpp), and the GamePad window
//    is not presented (backend.cpp swap): it shows the picture of the last logic step.
// Off while the GamePad shows the game's 3D picture (Off-TV Play) or has no window of its own
// (aspect.cpp drc_lite_wanted, game thread, sent with each pass's start: OP_FRAME_KIND).
#pragma once
#include <atomic>
#include <cstdint>

namespace drc_lite {
// render thread (set by OP_FRAME_KIND before the pass's commands run)
inline std::atomic<bool> on{false};    // the mode applies to this frame
inline std::atomic<bool> hold{false};  // this frame is an interpolation hold pass
inline bool skip() { return on.load(std::memory_order_relaxed) && hold.load(std::memory_order_relaxed); }
// the GamePad's buffers (854x480) and their reductions
inline bool shaped(uint32_t width, uint32_t height) {
    if (width < 32) return false;
    for (uint32_t w = 854, h = 480; w >= 32; w >>= 1, h >>= 1)
        if ((width == w || width == w + 1) && height == h) return true;
    return false;
}
}  // namespace drc_lite
