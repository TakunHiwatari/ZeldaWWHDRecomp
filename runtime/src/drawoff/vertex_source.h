// The renderers' vertex reads at the original guest address (drawoff/drawoff.h, stage c2): with c2 a display list's
// dynamic vertex ranges are read from the copy taken when the list was called, everywhere else from guest memory.
// Outside the decomp build's fast mode the macros are the plain reads they replace (identical preprocessed text).
#pragma once
#define WWHD_VERTEX_PTR(addr, size) mem::ptr(addr)
#define WWHD_VERTEX_CACHE_OK(addr, size) buffer_cache_enabled()
