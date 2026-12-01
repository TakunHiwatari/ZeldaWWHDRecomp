// Native draw packets (the port's native renderer: engine-level draw descriptions). Decomp build, fast mode, cmake
// WWHD_NATIVE_DRAW=ON only; nothing here exists in any other build.
//
// A hot decompiled draw site (decomp: wwhd_src/include/port_native_draw.h) describes its pass once as a packet
// (OP_PACKET_DEFINE) and each of its draws as an instance (OP_PACKET_DRAW). Both are ordinary commands: recorded into
// the display list being built, replayed in order with everything else.
//
// The packet is an engine-level description (what is drawn: a mesh table, material, textures, the instance blocks'
// uniform locations, pass), not pre-packed register words, so the site need not change when the backend does:
//   Packet    site, pass, variant, material, program, texture, the instance blocks (stage + uniform location, <= 6),
//             meshes[kind] (<= 8: primitive, count, index type, index address, as GX2DrawIndexedEx takes them)
//             and the instance register ranges (<= 6: stage + first register + count, in words as
//             GX2Set{Vertex,Pixel}UniformReg take them; the UI's per-quad values)
//   Instance  kind (or "effects only": no draw), the blocks the site bound since its last instance (<= 6:
//             stage + location, address, size), the vertex input it bound (fetch shader + <= 2 attribute buffers, or
//             the attribute buffers alone: the text's per-group stream, the fetch shader left as it is),
//             optionally an index range of its own (count and index address; the kind's primitive and index type),
//             and the register values it set (<= 6 ranges, <= 64 words in all: stage + offset + count + the values,
//             copied by value at the call, as GX2 copies them), each inside a declared register range
// Kinds alternate freely (trees: crown, trunk, stump parts). An instance's vertex input is either the one its kind
// was lowered with (a static mesh) or a stream of its own (a per-draw vertex buffer with the same fetch content and
// stride), which the replay copies like the full draw does.
//
// Today the render thread lowers the packet through the existing path: the first instance of each kind is drawn by
// the full draw (the same translation, pipeline, texture and support-uniform lookups), which captures what it
// resolved; the next instances of the packet only upload their blocks (and vertex stream), bind and draw
// (gfxvk::packet_draw). Anything else that changes state in between (a register write, another command, a draw that
// is not this packet's, a new submission or frame, a texture upload, an ended pass) makes the next instance lower
// again. Port features that act per draw (stereo, 60 fps (generated), grass draw distance, GamePad backdrop capture,
// clouds) and the Metal renderer take the full draw for every instance.
//
// The instance's register effects are applied exactly as the site's skipped GX2 calls would have applied them
// (GX2Set{Pixel,Vertex,Geometry}UniformBlock, GX2SetFetchShader, GX2SetAttribBuffer, GX2Set{Vertex,Pixel}UniformReg,
// in the site's order per kind), so the register file, the context shadow and the full path see the same state as
// without packets. Register values reach the shaders through the support uniforms (Cemu's uniform-register copy): the
// lowering draw records which support bytes come from the declared ranges, a replay patches exactly those from the
// registers (like the instance blocks' kcache entries). A layout projection (aspect.cpp's tagged upload,
// OP_SET_PROJ_REGS) is never an instance value: the site makes that call itself.
// A packet defined again with the same content in the same command stream segment is not emitted again (the game
// thread keys it by list_serial()), and a definition identical to the one held does not end the lowered
// state.
//
// Run-time switches (ON builds): WWHD_NATIVE_DRAW=0 turns packets off (on by default); WWHD_NATIVE_DRAW_<SITE>=0 keeps
// one site off (GRASS, TREE, WOOD, FLOWER, MAGMA, STAR, HOUSI, WAVE, MOYA, VRKUMO, RAIN, SEA, LINE, JPA, LAYOUT,
// TEXT, POST, SHADOW, AGLQUAD, AGLPAIR, SUN); WWHD_NATIVE_DRAW_JOURNAL=0 turns the register journal's check off
// (draw.cpp); WWHD_NATIVE_DRAW_KEEP=N keeps up to N earlier lowered states per kind (native_draw/alt_states.h; 8 by
// default, 0: off); WWHD_NATIVE_DRAW_VERIFY=N draws
// every Nth replayable instance through the full path and compares what it resolved with the packet (mismatches
// logged, "[native-draw] VERIFY MISMATCH"); WWHD_NATIVE_DRAW_J3D=1 turns the J3D material cache on (off by default,
// below).
//
// Shader-rewrite batches (WWHD_NATIVE_DRAW_BATCH; Vulkan; on by default in this build (cmake WWHD_NATIVE_DRAW_BATCH,
// ON), WWHD_NATIVE_DRAW_BATCH=0 turns them off): the replayable instances of a kind with the kind's own vertex input and
// index range (a static mesh whose instances differ only in their instance blocks) are not drawn one by one but
// collected and drawn as one instanced draw with a native shader pair: the kind's translated vertex (and pixel)
// program, rewritten so that the instance blocks' entries it reads come from a per-instance vertex stream (each
// instance's 16-byte block entries, raw as the support uniforms copy them) instead of the support uniforms. Every other
// operation of the program stays as translated (same operations, order and precision). The collected batch is drawn
// before any other command, at the end of each command chunk, and when an instance of another packet or kind comes. A
// kind whose program the rewrite cannot take (an instance block read as a buffer, instance-rate vertex input, its
// pipeline variant not compiled yet) replays its instances one by one.
// Not bit-exact: on GPUs whose automatic texture-level (mip LOD) choice depends on how the draws are split (Apple),
// one instanced draw can pick another level than one draw per instance at some pixels. That difference is accepted
// per kind, and only where it is the only one: a site is enabled (batch_site_on; WWHD_NATIVE_DRAW_BATCH_SITES lists
// them, default GRASS,TREE,WOOD,FLOWER,MAGMA,HOUSI,WAVE,MOYA,VRKUMO,JPA) only after its gate proved, for each of its kinds, that with every texture
// read at explicit LOD 0 the batched picture is bit-identical to the unbatched one. Every other kind refuses (logged
// once). (Fewer draws also move the draw-batch submission split, WWHD_VK_DRAW_BATCH, which by itself can change a
// pixel or two in scenes above the split's draw count, batched or not; the proof of such a scene runs with it off.)
// Stream batches: a kind whose instances bring a stream of their own (a vertex buffer of the instance's) and whose
// blocks vary from instance to instance (cloud cards: a colour pair per card; particles: material, frame and matrix
// blocks per particle) is batched the same way, its instances' streams copied back to back and drawn as one indirect
// draw, one command per instance (vertexOffset: its stream, firstInstance: its entries). Only for a kind whose vertex
// shader does not use the vertex index, with one vertex buffer (as multi-draw batches).
// A batch ends at every state change: an instance whose kind's lowered state no longer holds (another texture, render
// state, a changed packet definition) draws the open batch first; nothing outside the kind's own lowered state is
// varied per instance (no per-instance textures, no batches across textures).
// Multi-draw batches (below) are exact and take precedence: an instance with an index range of its own never joins a
// shader-rewrite batch, nor does an instance a range batch takes; an instance with a stream of its own joins one only
// for a kind whose blocks vary (a multi-draw batch, which needs the same blocks, takes at most one object's instances).
//
// How the register journal and the two kinds of batches work together (packet_draw): an instance is replayable when
// its kind's lowered state holds: the epoch is unchanged, or the journal shows that every register changed since the
// lowering holds its lowered value again (kRestored). Only a replayable instance joins a batch; otherwise the open
// batch is drawn first and the kind lowered again. Order of choice for a replayable instance: an open multi-draw or
// range batch it can join; a shader-rewrite batch (enabled site, the kind's own vertex input and index range, not a
// multi-draw or range candidate); a new multi-draw or range batch; a replay of its own. At most one batch is open:
// each is drawn before the other starts. A multi-draw batch stays open across register writes and unchanged packet
// definitions (the next instance's replayable check decides), and so does a shader-rewrite batch.
#pragma once
