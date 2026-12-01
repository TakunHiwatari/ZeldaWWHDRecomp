// Native J3D material descriptions, stage D1, render side: described draws (WWHD_NATIVE_J3D_DESC=2). Decomp build,
// fast mode, cmake WWHD_NATIVE_DRAW=ON only; nothing here exists in any other build. The records and the command are
// gx2/native_j3d_desc.h (stage D0); in mode 2 the J3D site makes no GX2 call and OP_J3D_DESC_DRAW is the draw.
// Code: native_draw/j3d_desc_draw.cpp (records -> items, the run's register effects, dispatch, counters) and
// native_draw/j3d_desc_vk.h (included by gfx/vulkan/draw.cpp: the Vulkan states and the per-draw binds and draw).
//
// Item: one (Desc version, Env version), resolved once: the net register effect of env image + program, material,
//   state segments (display lists from the define's bytes), as the site's calls leave it. Kept with the Desc version
//   (records are immutable and never freed), found per draw by index (desc id slot), not by a register read.
// State (Vulkan, per item and target pass): made from the item's first full draw (the translated path, captured): the
//   pipeline, descriptor layouts and writes, support bytes + copy list, vertex buffers, index form, dynamic state, the
//   textures, and the ambient words (what the draw reads that neither the item nor the draw's blocks write). A later
//   draw of the item into the same targets is drawn from the state: lookups by index, binds, the draw; no register read
//   (ambient words are checked once per run per ambient class, see below).
// Register effects (what later commands read): a described draw drawn from its state writes no register. Its effect
//   (item + blocks, in that order) is appended to the open run; before any other command that may read or write the
//   register file (and at the end of every command chunk) the run is settled: each register written by the run gets
//   the value of its last write in the run, through apply_regs, once (exact by construction: the run is replayed
//   backwards, first-seen per register wins; WWHD_NATIVE_J3D_DESC_RUNCHECK=1 checks it against the sequential order).
// Ambient words (registers the draw reads but J3D does not set: user decision 1, 2026-11-14, exact: (a)):
//   - not written by any J3D item or block bind seen so far (the "J3D-written" set W): they change only by other
//     commands, which end the run. They are interned as ambient classes (same registers, same values) and each class
//     is compared once per run in which it is used (memcmp); a difference is a fallback to the translated path.
//   - in W (e.g. a texture unit a program declares but this material does not bind, bound by another J3D material):
//     the run is settled before the draw (the register file then holds the run's effects) and they are compared.
//     W only grows; a state re-splits its ambient words when it grew (g_wGen).
// Fallback (the translated path, per draw, counted by reason): settle the run, apply the item's effect and the blocks
//   through apply_regs, render::draw (captured: a new state).
// WWHD_NATIVE_J3D_DESC_VERIFY=N (mode 2: default 0): every Nth draw that would be drawn from its state is drawn the
//   translated way instead and what it resolved is compared with the state (pipeline, programs, targets, raster,
//   descriptor writes, textures, support bytes, vertex layout, index form, the state's stored register words).
// WWHD_NATIVE_J3D_DESC_D1DEBUG=1: a fallback reason histogram every 300 frames.
#pragma once
