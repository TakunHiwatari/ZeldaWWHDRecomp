#!/bin/bash
# Cross-builds The Wind Waker HD (this port) for RedotOS (aarch64, the AYN Thor)
# on the PC and stages it for the RedotOS package (ROCKNIX fork, games/zeldawwhd).
#
#   platforms/redotos/build.sh            recompile (when the game code changed) + configure + build + stage
#   JOBS=N platforms/redotos/build.sh     parallel jobs (default: 12; GAMECODE_JOBS=4 of them game code)
#   RUNTIME_OPT=-O3 RUNTIME_TUNE=cortex-x3 RUNTIME_LTO=thin RUNTIME_PGO=gen|<file.profdata>|none
#                                         code generation for the runtime only (CMakeLists.txt WWHD_RUNTIME_*)
#
# Default: -O3, tuned for the Cortex-X3 (the render thread's core), ThinLTO and profile-guided
# optimisation with RUNTIME_PROFILE (default <work>/zeldawwhd/pgo/wwhd-runtime.profdata) when it exists.
# On the Thor that cut the render thread's CPU time per frame by 18-19% in Dragon Roost cavern and
# Outset (6.61 -> 5.43 and 5.53 -> 4.47 ms at 720p 120 fps). RUNTIME_LTO= RUNTIME_PGO=none RUNTIME_OPT=
# RUNTIME_TUNE= builds as upstream does.
#
# Making the profile (after larger runtime changes; a stale one only optimises less):
#   RUNTIME_PGO=gen RUNTIME_PGO_RESOURCE_DIR=<clang resource dir with libclang_rt.profile-aarch64.a> \
#     platforms/redotos/build.sh                      (the instrumented build writes /tmp/wwhd-pgo/*.profraw
#                                                      when the game quits)
#   play or bench the usual scenes on the Thor with that binary (forest, cavern, Outset, Windfall,
#   Forest Haven; 720p 120 and 1080p 60), then on the PC:
#   llvm-profdata merge -o <work>/zeldawwhd/pgo/wwhd-runtime.profdata <the .profraw files>
#
# Needs the player's own game code, code/cking.rpx of The Wind Waker HD (USA,
# version 0): tools/recomp/recomp.py turns it into C at build time. Nothing from
# the game is staged except the compiled code inside the binary; the game's
# files stay on the device (the launcher extracts the player's .wua there).
#
# Environment (defaults are the RedotOS work tree's):
#   WWHD_RPX         the game's code          (default: <work>/wwhd-game/code/cking.rpx)
#   GEN_DIR          recompiler output         (default: <work>/zeldawwhd/gen)
#   REDOTOS_SYSROOT  Arch Linux ARM root with the build dependencies (alarm-tree/root)
#   REDOTOS_LLD      lld for the link, when it isn't on PATH as ld.lld
#   BUILD_DIR        build tree                (default: <work>/zeldawwhd/build)
#   STAGE_DIR        install staging           (default: <work>/alarm-tree/build/zeldawwhd/stage)
set -euo pipefail
SRC=$(cd "$(dirname "$0")/../.." && pwd)
WORK=${WORK:-$(cd "$SRC/../../work" 2>/dev/null && pwd || true)}
export REDOTOS_SYSROOT=${REDOTOS_SYSROOT:-$WORK/alarm-tree/root}
if [ -z "${REDOTOS_LLD:-}" ] && ! command -v ld.lld >/dev/null && [ -x "$HOME/.local/opt/lld/bin/ld.lld" ]; then
	export REDOTOS_LLD=$HOME/.local/opt/lld/bin/ld.lld
fi
WWHD_RPX=${WWHD_RPX:-$WORK/wwhd-game/code/cking.rpx}
GEN_DIR=${GEN_DIR:-$WORK/zeldawwhd/gen}
BUILD_DIR=${BUILD_DIR:-$WORK/zeldawwhd/build}
STAGE_DIR=${STAGE_DIR:-$WORK/alarm-tree/build/zeldawwhd/stage}
JOBS=${JOBS:-12}
RUNTIME_PROFILE=${RUNTIME_PROFILE:-$WORK/zeldawwhd/pgo/wwhd-runtime.profdata}
RUNTIME_OPT=${RUNTIME_OPT--O3}
RUNTIME_TUNE=${RUNTIME_TUNE-cortex-x3}
RUNTIME_LTO=${RUNTIME_LTO-thin}
if [ -z "${RUNTIME_PGO+x}" ]; then
	if [ -f "$RUNTIME_PROFILE" ]; then RUNTIME_PGO=$RUNTIME_PROFILE
	else echo "note: no runtime profile at $RUNTIME_PROFILE: building without PGO" >&2; RUNTIME_PGO=; fi
fi
[ "$RUNTIME_PGO" = none ] && RUNTIME_PGO=
[ -d "$REDOTOS_SYSROOT/usr/lib" ] || { echo "no sysroot at $REDOTOS_SYSROOT" >&2; exit 1; }
[ -f "$WWHD_RPX" ] || { echo "no game code at $WWHD_RPX (set WWHD_RPX)" >&2; exit 1; }
# Host tools first (python for the recompiler and the configure-time generators, git).
export PATH=/usr/bin:$PATH
step() { printf '\n==> %s\n' "$*"; }

# 1. The game's code to C, again whenever the recompiler or the game code changed.
step "Recompiling the game code"
stamp=$GEN_DIR/.redotos-stamp
want=$( { sha256sum < "$WWHD_RPX"; git -C "$SRC" log -1 --format=%H -- tools/recomp; } | sha256sum)
if [ "$(cat "$stamp" 2>/dev/null)" != "$want" ]; then
	rm -rf "$GEN_DIR"
	nice -n 10 python3 "$SRC/tools/recomp/recomp.py" "$WWHD_RPX" "$GEN_DIR"
	echo "$want" > "$stamp"
else
	echo "  up to date ($GEN_DIR)"
fi

# 2. Configure (every run: cheap once configured) and cross-build.
# The Thor's SM8550 cores (Cortex-X3/A715/A710/A510) all run Armv8.5-A plus
# fp16, fp16fml, i8mm and the crypto extensions, and no SVE (Qualcomm leaves it
# off: /proc/cpuinfo), so the code targets exactly that, tuned for the A715.
step "Cross-building for aarch64"
cpu_flags="-march=armv8.5-a+fp16+fp16fml+i8mm+crypto+sha3+sm4 -mtune=cortex-a715"
cmake -G Ninja -S "$SRC" -B "$BUILD_DIR" \
	-DCMAKE_TOOLCHAIN_FILE="$SRC/platforms/redotos/aarch64-toolchain.cmake" \
	-DCMAKE_BUILD_TYPE=RelWithDebInfo \
	-DGEN_DIR="$GEN_DIR" \
	-DWWHD_RENDERER=VULKAN \
	-DWWHD_REDOTOS=ON \
	-DWWHD_EDITOR_MCP=OFF \
	`# a game-code file takes 1-3 GB at -O3: 24 at once ran a 23 GB PC out of memory` \
	-DWWHD_GAMECODE_JOBS="${GAMECODE_JOBS:-4}" \
	-DCMAKE_C_FLAGS="$cpu_flags" \
	-DCMAKE_CXX_FLAGS="$cpu_flags" \
	-DWWHD_RUNTIME_OPT="${RUNTIME_OPT-}" \
	-DWWHD_RUNTIME_TUNE="${RUNTIME_TUNE-}" \
	-DWWHD_RUNTIME_LTO="${RUNTIME_LTO-}" \
	-DWWHD_RUNTIME_PGO="${RUNTIME_PGO-}" \
	-DWWHD_RUNTIME_PGO_RESOURCE_DIR="${RUNTIME_PGO_RESOURCE_DIR-}"
nice -n 10 cmake --build "$BUILD_DIR" --target wwhd wwhd-extract -j "$JOBS"

# 3. Stage: /usr/lib/zeldawwhd/{wwhd,wwhd-extract}; the launcher is the package's.
step "Staging"
rm -rf "$STAGE_DIR"
dest=$STAGE_DIR/usr/lib/zeldawwhd
install -Dm755 "$BUILD_DIR/wwhd" "$dest/wwhd"
install -Dm755 "$BUILD_DIR/wwhd-extract" "$dest/wwhd-extract"
install -Dm644 "$SRC/LICENSE" "$STAGE_DIR/usr/share/licenses/zeldawwhd/LICENSE"
# the game code this build was recompiled from: the launcher checks the player's against it
sha256sum < "$WWHD_RPX" | cut -d' ' -f1 > "$dest/cking.rpx.sha256"
# Debug info stays here (gdb/addr2line on a device crash); the package gets the stripped binary.
for b in wwhd wwhd-extract; do
	llvm-objcopy --only-keep-debug "$dest/$b" "$BUILD_DIR/$b.debug"
	llvm-strip --strip-debug "$dest/$b"
	llvm-objcopy --add-gnu-debuglink="$BUILD_DIR/$b.debug" "$dest/$b"
done
echo "staged in $STAGE_DIR"
