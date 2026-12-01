// Native J3D material descriptions (the port's native renderer, stage D0). Decomp build, fast mode, cmake
// WWHD_NATIVE_DRAW=ON only; nothing here exists in any other build. Code: native_draw/j3d_desc.cpp (game-side entry
// points, tables, render-side verify) and gfx/vulkan/draw.cpp (one call: what a described draw resolved).
// Game side: decomp JSystem/J3DGraph/J3DNativeDesc.cpp (one hook in j3d::ShapePacket::submitShape, after the
// program choice), port_native_draw.h wwhd_j3ddesc_*.
//
// A J3D shape draw is described by three published records and one command:
//   Desc  per (material binding, pass, program record, view class): the static part of the draw, made from the game
//         objects the site's bind calls read. Validity key = exactly those objects' words (program record, frame
//         record, shader + its display list, draw state, binding state parts, the vertex streams and the material
//         sampler slots, see J3DNativeDesc.h). The register image is made at define by running the site's own bind
//         callees (same code, same inputs) into a capture that is never emitted, in three segments in site order:
//         program (shader mode, stage programs or the program's display-list call), material (textures/samplers of
//         the material units, vertex streams/fetch shader) and state (render state of passes 1/2; pass 0's fixed
//         state + alpha state).
//   Env   per (draw input, frame record, pass, view), re-made once per game frame and whenever its key changes: the
//         pass's frame textures (units 8-14, RenderTextureBindings::bindExtra) and, in pass 0, the view's projection
//         render state (applyShapeProjection). Units 8-14's bindings and the projection belong to the pass, not to
//         the material: pass-0 cascade slices share one Desc.
//   Mesh  the index range the shape draws (agl::gx2util::IndexedMesh::draw: primitive, count, index type, index
//         address, base vertex), published once.
//   OP_J3D_DESC_DRAW (gx2_cmd.h 0x50): {desc id, desc version, env id, env version, mesh id, flags, block count,
//         blocks {stage << 16 | location, address, size}}. The blocks are the draw's uniform blocks in the site's
//         order (view, model matrices, shape, material, extra), computed game-side from the objects exactly as the
//         bind calls compute them. Their contents stay where the game wrote them.
// Records are not commands: J3D draws are recorded into display lists that execute later (possibly again), so every
// version is published, immutable, into tables shared with the render thread before the first draw naming it is
// recorded; the render thread finds it by (id, version).
//
// Register effect of a described draw (what the site's calls leave in the register file): env image, then the desc
// segments (program, material, state), then the blocks, net per register. Registers the draw reads but J3D never sets
// (ambient: texture words of units a program declares but J3D never binds, A0E1/A0E2, A187, ...) are not in it: they
// are taken as a per-pass snapshot (user decision 1, 2026-11-14): if one changes mid-pass, that draw falls back to the
// translated path.
//
// Switch WWHD_NATIVE_J3D_DESC (with packets on; fast build default 2; 0 = off: nothing described, nothing emitted):
//   1  describe and verify (D0): the site keeps every GX2 call and its draw; OP_J3D_DESC_DRAW goes before the site's
//      binds and the render thread checks it at the site's draw (the next OP_DRAW_INDEXED).
//   2  (D1, the default) described draws: the site makes no GX2 call; the render thread binds and draws from the
//      records.
// WWHD_NATIVE_J3D_DESC_VERIFY=N (mode 1; default 1): every Nth described draw is checked (0: none, counters only).
// WWHD_NATIVE_J3D_DESC_TIMING=1: game-thread cost of the description (key compare, whole hook) in the counter line.
// Counters: one "[j3d-desc]" line per 300 frames (inventory, defines, verify results, ambient, timing).
#pragma once
