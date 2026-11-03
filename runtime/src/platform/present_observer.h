#pragma once
#include <cstdint>
namespace present_observer {
inline bool enabled() { return false; }
inline uint64_t native_now_ns() { return 0; }
inline void fail(const char *) {}
inline bool begin_drawable_identity(uint64_t, uint32_t, uint64_t) { return false; }
inline void end_drawable_identity() {}
inline void scenario_origin(uint64_t, uint64_t) {}
inline void google_present(uint64_t, uint32_t, uint64_t) {}
inline void google_history(uint64_t, uint32_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t) {}
inline void render_swap(uint64_t, uint64_t) {}
inline void scheduler_due(uint64_t, int64_t, uint64_t, int64_t, int64_t,
                          uint32_t, bool, bool) {}
inline void presentation_topology(uint64_t, uint32_t, uint32_t, uint32_t,
                                  uint32_t, bool) {}
inline void flush() {}
} // namespace present_observer

namespace present_observer {
// Observer-only scope: never changes acquisition, recording or presentation.
class DrawableIdentityScope {
  bool owned_;
public:
  DrawableIdentityScope(uint64_t epoch, uint32_t id, uint64_t frame)
      : owned_(begin_drawable_identity(epoch, id, frame)) {}
  ~DrawableIdentityScope() { if (owned_) end_drawable_identity(); }
  DrawableIdentityScope(const DrawableIdentityScope&) = delete;
  DrawableIdentityScope& operator=(const DrawableIdentityScope&) = delete;
};
} // namespace present_observer
