// RedotOS (platforms/redotos): the defaults of RedotOS's game mode on the AYN Thor, compiled in by the
// RedotOS build (-DWWHD_REDOTOS=ON). Every one of them is only a default: a choice saved in
// settings.ini / controls.json, or a WWHD_* variable, still wins.
//
// - Two screens: the GamePad screen in its own window, full screen on the second display (the Thor's
//   bottom panel; sway's game mode also sends windows titled "GamePad" there), the TV window full
//   screen on the first (the top panel).
// - Frame rate: frame interpolation at 120 fps (the top panel's refresh rate); the menus offer
//   30, 60, 90 and 120 fps only.
// - Internal resolution: 1x (1280x720) or 1.5x (1920x1080, the top panel's own size) only.
// - Controls: the Thor's face buttons are printed in the Nintendo layout and InputPlumber's pad
//   reports them by position, so the default "by position" binding is already right; the prompts
//   keep the game's own A/B/X/Y and L/R/ZL/ZR (not the PlayStation shapes the virtual DualSense
//   Edge would get), the built-in pad gets no setup offer, and the gyro aims with the built-in
//   pad's motion sensors.
#pragma once
#include <cstring>

namespace redotos {
#ifdef WWHD_REDOTOS
inline constexpr bool kBuild = true;
#else
inline constexpr bool kBuild = false;
#endif
// the frame rate without a saved choice (Settings: 30, 60, 90 or 120). 60 for now (Bart, 2026-11-01): 720p at
// 60 holds everywhere measured so far; 120 reaches 77-118 fps depending on the scene.
inline constexpr int kDefaultFps = 60;
// The Thor's built-in pad as SDL names it: InputPlumber's virtual DualSense Edge ("Sony Interactive
// Entertainment DualSense Edge Wireless Controller" through evdev, "DualSense Edge Wireless
// Controller" through HIDAPI)
inline bool builtin_pad(const char* name) { return kBuild && name && std::strstr(name, "DualSense Edge"); }
}  // namespace redotos
