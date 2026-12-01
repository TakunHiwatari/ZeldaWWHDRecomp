// window_focus.h: the game window in front (issue #406).
#include "window_focus.h"

namespace window_focus {
#ifdef WWHD_TEST_WINDOW_FOCUS
static SDL_Window* g_test_foreground = nullptr;
void test_set_os_foreground(SDL_Window* window) { g_test_foreground = window; }
#endif
bool os_foreground(SDL_Window* window) {
#ifdef WWHD_TEST_WINDOW_FOCUS
    if (g_test_foreground) return window == g_test_foreground;
#endif
    (void)window;
    return false;
}

Front front(SDL_Window* tv, SDL_Window* gamepad) {
    if (!tv && !gamepad) return Front::NoWindows;
    SDL_Window* keyboard = SDL_GetKeyboardFocus();
    auto in_front = [&](SDL_Window* w) { return w && (keyboard == w || os_foreground(w)); };
    if (in_front(tv)) return Front::TV;
    if (in_front(gamepad)) return Front::GamePad;
    return Front::None;
}
}
