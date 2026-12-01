#!/usr/bin/env python3
"""Package a release: the prebuilt runtime, the tools and the installer, without any game files.

usage: package.py --build BUILD_DIR --platform NAME --version VERSION --out OUT_DIR
                  [--license NAME=PATH ...] [--runtime-file PATH ...] [--linkonly-lib PATH ...]

BUILD_DIR is a Ninja build of this repository against placeholder guest code
(tools/recomp/stubgen.py): the release never contains recompiled game code. This script reads how
CMake compiled the placeholder code and linked the executable, and turns that into a recipe
(sdk/manifest.json) the installer replays on the player's machine with the game code generated
there:

  - gamecode: the compiler flags of build/gen/code_*.c (same flags, same compiler family);
  - link: the exact link line of the wwhd executable, with the runtime's object files and static
    libraries copied into sdk/ and libgamecode.a replaced by the player's own.

Output: OUT_DIR/WindWakerHD-VERSION-NAME/ and OUT_DIR/WindWakerHD-VERSION-NAME.zip.

The zip is the portable release (portable.txt). For the single-file Linux AppImage (issue #55) run
tools/release/appimage.py on the folder this produced: it drops portable.txt, so the read-only mount
sends every write to the per-user folders.
"""
import argparse
import json
import os
import re
import shlex
import shutil
import stat
import subprocess
import sys
import zipfile

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OBJ_EXT = (".o",)
LIB_EXT = (".a", ".so")
# files shipped from the source tree (relative to ROOT -> relative to the package)
TOOL_FILES = [
    "tools/rpx.py",
    "tools/shaderprep.py",
    "tools/shaderprep_format.py",
    "tools/release/guard.py",  # shaderprep.py export/merge check templates with it (issue #162)
    "tools/wudextract.py",
    "tools/recomp/recomp.py",
    "tools/recomp/analyze.py",
    "tools/recomp/ppc2c.py",
    "tools/recomp/builds.py",
    "tools/recomp/randomizer_compat.py",
    "tools/recomp/randomizer-usa.json",
    "tools/recomp/randomizer-eu.json",
    "tools/recomp/randomizer-jp.json",
    "tools/rando/places.py",  # the spoiler map's places from the player's own stage files
    "tools/recomp/crlive.py",
    "tools/recomp/leaflocal.py",
    "tools/recomp/rawstore.py",
    "tools/guestmod/build_guest_mod.py",
    "tools/guestmod/guestmod.py",
    "tools/story_mods/npc_catalogue.py",  # the NPC catalogue from the player's game files (story_npc_catalogue.h)
    "tools/story_mods/notebook_model.py",  # shared player-local BFRES template patching
    "tools/story_mods/collision_mesh.py",  # original static collision geometry
    "tools/story_mods/shoreline_model.py",  # player-local animated coast material
    "tools/story_mods/actor_model.py",  # original static GLB models using the player's own materials
    "tools/story_mods/multi_material.py",  # several materials and cut-outs for original static GLB models
    "tools/story_mods/game_piece_model.py",  # island buildings from the player's own room archives (material copier)
    "tools/story_mods/island_texture.py",  # a water body's banks painted with the island's own ground texture
    "tools/story_mods/kit_materials.py",  # kit materials (a game room's materials by name) for mod stages and world objects
    "tools/story_mods/kit_model.py",  # kit models: own GLBs drawn with a game room's materials (the editor's import_model with kit)
    "tools/story_mods/stage_builder.py",  # mod stages, list_kit_materials and stage templates from the player's own files
    "tools/story_mods/export_glb.py",  # the editor's export_glb: a game room or piece as a GLB in the player's own exports folder
    "tools/story_mods/skinned_actor_model.py",  # original rigged GLB and player-local skin material
    "tools/story_mods/actor_animation.py",  # original skeletal clips in the native format
    "tools/savegame/gc2hd.py",
    "tools/savegame/wwsave.py",
    "tools/savegame/README.md",
]
INSTALLER_FILES = [
    "tools/installer/setup.py",
    "tools/installer/code_mods.py",
    "tools/installer/randomizer_seeds.py",
    "tools/installer/object_cache.py",
    "tools/installer/build_cache.py",
    "tools/installer/release_update.py",
    "tools/installer/shader_prebuild.py",
    "tools/installer/model_sweep.py",
    "tools/installer/sweep_merge.py",
    "tools/installer/model_sweep_skip.txt",
    "tools/installer/toolchains.json",
    "tools/installer/README.md",
]
SETUP_APP = "Wind Waker HD"
PORTABLE_TXT = """Wind Waker HD (native PC port), portable release.

Start "Wind Waker HD". The first start prepares the game once from your own disc dump (releases never
contain game code, so it is built here); later starts launch the game directly.

Everything the setup and the game create stays in this folder (in "data"): the built game, the game
files extracted from a disc image (an extracted game folder is used where it is), saves, settings,
save states, shader caches, logs and the downloaded compiler. Nothing goes to your user folders
unless you ask for a shortcut. To remove everything, delete this folder.

Start Wind Waker HD with --setup to repair, update, change the game or import saves. The same setup
in a terminal: tools/setup-in-terminal.sh.

This file marks the folder as portable; without it, setup uses the per-user folders of earlier releases.
"""
LINUX_SETUP_DESKTOP = """[Desktop Entry]
Type=Application
Name=Wind Waker HD
Comment=The Wind Waker HD (native PC port); the first start prepares the game from your own disc dump
Exec=sh -c 'cd "$(dirname "%k")" && exec ./wind-waker-hd'
Terminal=false
Categories=Game;
Actions=setup;

[Desktop Action setup]
Name=Setup (repair, update, change the game)
Exec=sh -c 'cd "$(dirname "%k")" && exec ./wind-waker-hd --setup'
"""


def add_setup_gui(pkg, exe):
    """The program a release starts: the first start prepares the game, later starts launch it."""
    copy(exe, os.path.join(pkg, "wind-waker-hd"))
    os.chmod(os.path.join(pkg, "wind-waker-hd"), 0o755)
    with open(os.path.join(pkg, SETUP_APP + ".desktop"), "w") as f:
        f.write(LINUX_SETUP_DESKTOP)
    os.chmod(os.path.join(pkg, SETUP_APP + ".desktop"), 0o755)
VENDORED_LICENSES = {
    "Cemu (MPL-2.0)": "runtime/third_party/cemu/LICENSE.txt",
    "Dear ImGui (MIT)": "runtime/third_party/imgui/LICENSE.txt",
    "fmt (MIT)": "runtime/third_party/fmt/LICENSE",
    "ImGuizmo (MIT)": "runtime/third_party/imguizmo/LICENSE",
    "xxHash (BSD-2-Clause)": "runtime/third_party/xxhash/LICENSE",
}
# tools/bin/wwhd-rando (tools/rando, CMake -DWWHD_RANDO=ON): the in-app randomizer and its libraries
RANDO_LICENSES = {
    "TWWHD Randomizer (MIT)": "tools/rando/twwhd_rando/LICENSE.txt",
    "yaml-cpp (MIT)": "tools/rando/twwhd_rando/libs/yaml-cpp/LICENSE",
    "TinyXML-2 (Zlib)": "tools/rando/twwhd_rando/libs/tinyxml2/LICENSE.txt",
    "base64pp (MIT)": "tools/rando/twwhd_rando/libs/base64pp/LICENSE",
    "BS thread_pool (MIT)": "tools/rando/twwhd_rando/libs/thread-pool/LICENSE.txt",
}


def split_command(cmd):
    """Tokenize a command line as Ninja runs it (POSIX shell rules)."""
    return shlex.split(cmd)


def link_command(build):
    lines = subprocess.check_output(["ninja", "-C", build, "-t", "commands", "wwhd"], text=True).splitlines()
    cmd = lines[-1].strip()
    # CMake wraps link rules (": && CMD && :") and may chain post-build steps: keep the part that writes wwhd
    parts = [p.strip() for p in cmd.split(" && ")]
    links = [p for p in parts if re.search(r"(^|\s)-o\s+\"?wwhd\"?(\s|$)", p)]
    if len(links) != 1:
        sys.exit("cannot find the link step in: " + cmd)
    cmd = links[0]
    args = []
    for a in split_command(cmd):
        if a.startswith("@") and os.path.isfile(os.path.join(build, a[1:])):  # response file (ninja -d keeprsp)
            with open(os.path.join(build, a[1:])) as f:
                args += split_command(f.read().replace("\n", " "))
        else:
            args.append(a)
    return args


def gamecode_flags(build):
    with open(os.path.join(build, "compile_commands.json")) as f:
        db = json.load(f)
    e = next(e for e in db if re.search(r"[\\/]code_000\.c$", e["file"]))
    args = e.get("arguments") or split_command(e["command"])
    out, skip = [], False
    gen_dir = os.path.dirname(e["file"])
    inc_runtime = os.path.normcase(os.path.normpath(os.path.join(ROOT, "runtime", "include")))
    for i, a in enumerate(args[1:], 1):
        if skip:
            skip = False
            continue
        if a in ("-o", "-c", "-MF", "-MT", "-MQ", "-isysroot"):
            skip = True
            continue
        if a in ("-MD", "-MMD") or a == e["file"]:
            continue
        if a.startswith("-I"):
            p = os.path.normcase(os.path.normpath(a[2:]))
            if p == inc_runtime:
                out.append("-I{sdk}/include")
            elif p == os.path.normcase(os.path.normpath(gen_dir)):
                out.append("-I{gen}")
            else:
                sys.exit("unexpected include directory in the gamecode compile command: " + a)
            continue
        if a.startswith("--sysroot") or a.startswith("-isysroot"):
            continue
        out.append(a)
    return out


def is_system_path(p):
    p = p.replace("\\", "/")
    return p.startswith("/usr/lib/") or p.startswith("/lib/")


def build_link_recipe(build, pkg, linkonly):
    args = link_command(build)
    recipe, objs, libs = [], 0, 0
    os.makedirs(os.path.join(pkg, "sdk", "obj"), exist_ok=True)
    os.makedirs(os.path.join(pkg, "sdk", "lib"), exist_ok=True)
    skip = False
    seen_names = {}
    linkonly = {os.path.realpath(p) for p in linkonly}
    it = iter(enumerate(args))
    for i, a in it:
        if i == 0:
            continue  # the compiler driver: the installer supplies its own
        if skip:
            skip = False
            continue
        if a == "-o":
            recipe += ["-o", "{out}"]
            skip = True
            continue
        if a.startswith("-Wl,--out-implib") or a.startswith("-Wl,-rpath,"):
            continue  # build-machine paths; the installer sets its own rpath ($ORIGIN on Linux)
        if a == "-isysroot":
            skip = True
            continue
        path = a if os.path.isabs(a) else os.path.join(build, a)
        if not a.startswith("-") and os.path.isfile(path):
            name = os.path.basename(a)
            if name == "libgamecode.a":
                recipe.append("{gamecode}")
                continue
            if a.lower().endswith(OBJ_EXT):
                # flatten CMakeFiles/wwhd.dir/runtime/src/x.cpp.o -> obj/runtime_src_x.cpp.o
                rel = os.path.relpath(path, build).replace("\\", "/")
                rel = re.sub(r"^CMakeFiles/[^/]+\.dir/", "", rel)
                flat = re.sub(r"[^A-Za-z0-9_.+-]", "_", rel)
                shutil.copy2(path, os.path.join(pkg, "sdk", "obj", flat))
                recipe.append("{sdk}/obj/" + flat)
                objs += 1
                continue
            if is_system_path(path) and os.path.realpath(path) not in linkonly:
                # an SDK / system library: link by name so the player's own SDK provides it
                base = re.sub(r"^lib", "", name)
                base = re.sub(r"\.so(\.\d+)*$", "", base)
                recipe.append("-l" + base)
                continue
            if re.search(r"\.(a|so)(\.\d+)*$", name.lower()):
                real = os.path.realpath(path)
                if seen_names.get(name, real) != real:
                    sys.exit("two different libraries named %s on the link line" % name)
                if name not in seen_names:
                    seen_names[name] = real
                    shutil.copy2(real, os.path.join(pkg, "sdk", "lib", name))
                    libs += 1
                recipe.append("{sdk}/lib/" + name)  # repeated libraries keep their place (link order)
                continue
            sys.exit("unexpected file on the link line: " + a)
        recipe.append(a)
    if objs == 0 or "{gamecode}" not in recipe:
        sys.exit("link line not understood (no objects or no libgamecode.a): " + " ".join(args))
    return args[0], recipe, objs, libs


def copy(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)


def make_zip(src_dir, zip_path):
    base = os.path.basename(src_dir)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for dirpath, dirnames, filenames in os.walk(src_dir):
            dirnames.sort()
            for fn in sorted(filenames):
                full = os.path.join(dirpath, fn)
                arc = os.path.join(base, os.path.relpath(full, src_dir)).replace("\\", "/")
                info = zipfile.ZipInfo.from_file(full, arc)
                mode = os.stat(full).st_mode
                info.external_attr = (stat.S_IFREG | (0o755 if mode & 0o111 or fn.endswith(".sh") else 0o644)) << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                with open(full, "rb") as f:
                    z.writestr(info, f.read(), compresslevel=9)


def copy_shader_template(source, destination):
    """Optional private payload: forks remain installable without it."""
    relative = "tools/shadercache/template.bin"
    path = os.path.join(source, relative)
    if os.path.isfile(path):
        copy(path, os.path.join(destination, relative))
        return True
    print("Shader template unavailable; shader preparation will be skipped")
    return False


def copy_sdk_headers(pkg):
    """Shared by every platform: public declarations use wwhd/, never a game/ tree."""
    shutil.copytree(os.path.join(ROOT, "runtime", "include"), os.path.join(pkg, "sdk", "include"))
    shutil.copytree(os.path.join(ROOT, "runtime", "guest", "include"),
                    os.path.join(pkg, "sdk", "guest", "include"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", required=True)
    ap.add_argument("--platform", required=True, choices=("linux-x86_64", "linux-aarch64"))
    ap.add_argument("--version", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--toolchain", required=True, help="toolchain id from tools/installer/toolchains.json")
    ap.add_argument("--license", action="append", default=[], help="NAME=PATH of a dependency's license")
    ap.add_argument("--license-source", action="append", default=[],
                    help="NAME=TEXT: version and source location of a --license dependency (shown in the index)")
    ap.add_argument("--runtime-file", action="append", default=[], help="file to install next to the executable")
    ap.add_argument("--linkonly-lib", action="append", default=[], help="system library to ship for linking only")
    ap.add_argument("--setup-gui", help="the built graphical installer (wwhd-setup) to include")
    ap.add_argument("--no-rando", action="store_true", help="leave out the in-app randomizer (a build without -DWWHD_RANDO=ON)")
    ap.add_argument("--no-zip", action="store_true")
    a = ap.parse_args()

    build = os.path.abspath(a.build)
    name = "WindWakerHD-%s-%s" % (a.version, a.platform)
    pkg = os.path.join(os.path.abspath(a.out), name)
    if os.path.exists(pkg):
        shutil.rmtree(pkg)
    os.makedirs(pkg)

    driver, link, nobj, nlib = build_link_recipe(build, pkg, a.linkonly_lib)
    cflags = gamecode_flags(build)
    copy_sdk_headers(pkg)
    runtime_files = []
    for f in a.runtime_file:
        copy(f, os.path.join(pkg, "sdk", "runtime", os.path.basename(f)))
        runtime_files.append(os.path.basename(f))
    with open(os.path.join(ROOT, "tools", "installer", "toolchains.json")) as f:
        toolchains = json.load(f)
    if a.toolchain not in toolchains["toolchains"]:
        sys.exit("unknown toolchain " + a.toolchain)
    manifest = {
        "format": 1,
        "version": a.version,
        "platform": a.platform,
        "toolchain": a.toolchain,
        "exe": "wwhd",
        "built_with": os.path.basename(driver),
        "gamecode_cflags": cflags,
        "link": link,
        "runtime_files": runtime_files,
        # the game answers --build-identity (runtime/src/main.cpp): setup checks a new build with it before it
        # replaces the one before, and keys the prepared shaders by its pipeline identity
        "build_identity": 1,
    }
    with open(os.path.join(pkg, "sdk", "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)

    for rel in TOOL_FILES + INSTALLER_FILES:
        copy(os.path.join(ROOT, rel), os.path.join(pkg, rel))
    copy_shader_template(ROOT, pkg)
    for hp in sorted(os.listdir(os.path.join(ROOT, "tools", "recomp"))):
        if re.match(r"hooks.*\.txt$", hp):
            copy(os.path.join(ROOT, "tools", "recomp", hp), os.path.join(pkg, "tools", "recomp", hp))
    # the address maps of the builds the port can be made from (tools/recomp/builds.py, docs/builds.md)
    for bp in sorted(os.listdir(os.path.join(ROOT, "tools", "recomp", "builds"))):
        if bp.endswith(".json"):
            copy(os.path.join(ROOT, "tools", "recomp", "builds", bp),
                 os.path.join(pkg, "tools", "recomp", "builds", bp))
    # the extractor must be self-contained: zstd from the pinned source, linked statically (cmake/Zstd.cmake)
    try:
        with open(os.path.join(build, "wwhd-zstd.txt")) as f:
            kind, _, zstd_license = f.read().strip().partition(" ")
    except OSError:
        kind, zstd_license = "", ""
    if kind != "bundled":
        sys.exit("wwhd-extract in %s uses a system zstd; configure release builds with -DWWHD_BUNDLED_ZSTD=ON "
                 "(on by default with -DWWHD_BUNDLED_DEPS=ON)" % build)
    copy(os.path.join(build, "wwhd-extract"), os.path.join(pkg, "tools", "bin", "wwhd-extract"))
    # the native Yaz0 decoder for tools/shaderprep.py (CMake target wwhd_yaz0); without it, preparing
    # shaders falls back to a pure-Python decoder that takes minutes
    yaz0_name = "libyaz0.so"
    if not os.path.isfile(os.path.join(build, yaz0_name)):
        sys.exit("%s missing in %s (CMake target wwhd_yaz0)" % (yaz0_name, build))
    copy(os.path.join(build, yaz0_name), os.path.join(pkg, "tools", "lib", yaz0_name))
    # the in-app randomizer (tools/rando): its command and its data (no game files: tools/release/guard.py)
    rando = os.path.join(build, "tools", "rando")
    if not a.no_rando:
        if not os.path.isfile(os.path.join(rando, "wwhd-rando")):
            sys.exit("wwhd-rando missing in %s: configure release builds with -DWWHD_RANDO=ON (or --no-rando)" % rando)
        copy(os.path.join(rando, "wwhd-rando"), os.path.join(pkg, "tools", "bin", "wwhd-rando"))
        shutil.copytree(os.path.join(rando, "data"), os.path.join(pkg, "tools", "rando", "data"))

    # the setup in a terminal (the fallback for the program above), in tools/
    inst = os.path.join(ROOT, "tools", "installer")
    copy(os.path.join(inst, "install-linux.sh"), os.path.join(pkg, "tools", "setup-in-terminal.sh"))
    # portable release: everything stays in this folder (setup.py and the game look for this file)
    with open(os.path.join(pkg, "portable.txt"), "w") as f:
        f.write(PORTABLE_TXT)

    if a.setup_gui:
        add_setup_gui(pkg, a.setup_gui)

    copy(os.path.join(ROOT, "README.md"), os.path.join(pkg, "README.md"))
    copy(os.path.join(ROOT, "CHANGELOG.md"), os.path.join(pkg, "CHANGELOG.md"))
    lic = os.path.join(ROOT, "LICENSE")
    if os.path.isfile(lic):
        copy(lic, os.path.join(pkg, "LICENSE"))
    elif os.environ.get("CI"):
        sys.exit("LICENSE missing")
    licdir = os.path.join(pkg, "third-party-licenses")
    os.makedirs(licdir)
    entries = dict(VENDORED_LICENSES)
    if not a.no_rando:
        entries.update(RANDO_LICENSES)
    # zstd: compiled into tools/bin/wwhd-extract on every platform (pinned source, cmake/Zstd.cmake)
    entries["Zstandard (BSD-3-Clause)"] = zstd_license
    for spec in a.license:
        k, _, v = spec.partition("=")
        entries[k] = v
    sources = dict(spec.partition("=")[::2] for spec in a.license_source)
    for k in sources:
        if k not in entries:
            sys.exit("--license-source for %s has no matching --license" % k)
    index = ["Third-party software in this package and its license files:\n"]
    for k, v in sorted(entries.items()):
        src = v if os.path.isabs(v) else os.path.join(ROOT, v)
        if not os.path.isfile(src):
            sys.exit("license file for %s not found: %s" % (k, src))
        fn = re.sub(r"[^A-Za-z0-9]+", "-", k.split(" (")[0]).strip("-") + ".txt"
        copy(src, os.path.join(licdir, fn))
        index.append("  %-28s %s\n" % (k, fn))
        if k in sources:
            index.append("  %-28s %s\n" % ("", sources[k]))
    with open(os.path.join(licdir, "README.txt"), "w") as f:
        f.writelines(index)
    with open(os.path.join(pkg, "VERSION.txt"), "w") as f:
        f.write("Wind Waker HD native PC port %s (%s)\n"
                "This package contains no game code, game data or keys; the installer builds the game\n"
                "from your own disc dump on your machine.\n" % (a.version, a.platform))

    print("packaged %s: %d runtime objects, %d libraries, %d gamecode flags" % (name, nobj, nlib, len(cflags)))
    if not a.no_zip:
        zp = pkg + ".zip"
        make_zip(pkg, zp)
        print("wrote", zp, os.path.getsize(zp) // (1 << 20), "MiB")


if __name__ == "__main__":
    main()
