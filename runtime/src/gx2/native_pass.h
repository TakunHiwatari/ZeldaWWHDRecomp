// Native pass and copy descriptions (the port's native renderer: engine-level pass descriptions). Decomp build, fast mode,
// cmake WWHD_NATIVE_DRAW=ON only; nothing here exists in any other build.
//
// A decompiled site that starts rendering into a set of targets (agl's bindRenderTarget) describes the pass it begins
// (OP_PASS_BEGIN); a site that clears the pass's attachments describes that as the pass's load intent (OP_PASS_LOAD);
// a site that copies, expands or resolves a surface describes the copy (OP_PASS_COPY). The description is engine-level
// (attachments as images with format, size, mip and slices; load/store intents; copy kinds), not register words.
//
// Lowering today: the site still makes its own GX2 calls right after (or before) the description, so the register
// file, the full draw path and every port feature see exactly what they saw without descriptions; a description adds
// no register write and does not end a draw packet's lowered state. The render thread keeps the open pass and checks
// it against the registers at every draw (counters, and with WWHD_NATIVE_DRAW_VERIFY a mismatch is logged): this is
// what a later backend step needs before it may trust the open pass instead of deriving targets and pass per draw.
// A pass ends at the next OP_PASS_BEGIN, at a copy (store, then copy) and at the swap; OP_PASS_END is for sites that
// know their end (the hd 3D layer passes, SSAO, bloom, cascade shadow layers).
// The check covers every word the target binds write (base, size, view, info and the port's view-size conventions)
// and, once a site described it (sead's viewport and scissor calls), the viewport and scissor registers; a draw whose
// viewport or scissor was set by an undescribed call is counted apart (the targets may still be trusted).
//
// Run-time switch: WWHD_NATIVE_PASS=0/1 (default: on when packets are on, i.e. unless WWHD_NATIVE_DRAW=0; set, it
// is independent of WWHD_NATIVE_DRAW). The counter line
// ("[native-pass] ...", every 300 frames): passes, described draws (targets as described), draws outside a described
// pass, mismatches, load intents, copies by kind.
#pragma once
