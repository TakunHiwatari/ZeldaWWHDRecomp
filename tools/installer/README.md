# Setup (first start)

The release packages contain no game files and no game code. The first start of **Wind Waker HD**
builds the game on the player's machine from their own dump (a disc image, a Cemu archive or an
extracted game folder): it extracts the game (a disc image or archive only), translates its code to C, compiles it with a pinned compiler
and links it with the prebuilt runtime. Later starts launch the built game directly. Player
instructions are in the main README ("Install (releases)").

## Portable releases

A release folder contains `portable.txt`. Then everything stays in `<release>/data`:

| path | what |
|---|---|
| `data/bin/wwhd` | the built game; `data/bin/portable.txt` puts the runtime in portable mode |
| `data/game/` | game files extracted from a disc image or Cemu archive (an extracted folder chosen by the player is used where it is) |
| `data/save/` | saves |
| `data/user/` | settings, controls, graphics options, save states, shader caches (`host::portable_user_dir()`) |
| `data/captures/` | crash logs (the game runs in `data/`) |
| `data/install.json`, `data/setup.log` | what was prepared (paths inside `data/` relative, so the folder can move), and the setup log |
| `data/toolchain/`, `data/python/` | the downloaded compiler (kept by default for guest mods and repair) and Python (when the system has no Python 3) |

Guest builds use `data/guest-sdk.json`: setup's compiler argument vector, Python, translator
and runtime headers. Version 2 stores paths inside the portable release relative to the config
file, so moving the release folder preserves them; external/system tools remain absolute.
The Zig global cache also stays in the selected toolchain directory. Version 3 (current) adds
`$RELEASE/<path>` for paths inside an AppImage: its mount point (`/tmp/.mount_XXXXXX`) changes on
every start, so the game resolves them against the running image's `$APPDIR`. A version 2 config
written from an AppImage holds an earlier mount's absolute paths; the game maps those onto the
running image too, and `--repair-guest-python` rewrites them as `$RELEASE/`. Versions 1 and 2 remain
readable. Removing the downloaded compiler is optional, but guest builds then require running
setup again to restore it. No environment secrets are persisted in this file.

Runtime side: a `portable.txt` next to the game executable makes `host::config_dir()` return
`<folder>/user` (`runtime/src/platform/host.h`). Without the marker (source builds) nothing changes.
A shortcut (applications menu entry) is only created when the player asks for one.

Without `portable.txt` (a source build, or a Linux AppImage: its mount is read-only, issue #55) the
same tree lives in the per-user folders of earlier releases instead: `data/` above becomes
`$XDG_DATA_HOME/wwhd` (`~/.local/share/wwhd`), and `data/user/` becomes `host::config_dir()`
(`~/.config/wwhd`). `setup.py default_data_dir()` and `gui/setup_gui.cpp data_dir_of()`
implement the same rule; `tools/release/appimage.py` drops `portable.txt` from the package for exactly
this reason. `install.json` then keeps `exe` and `game_dir` as absolute paths (`rel_to_data` is a
no-op without the marker).

## Pieces

| file | what |
|---|---|
| `setup.py` | all of the installation logic (Python 3.8+, standard library only) |
| `toolchains.json` | pinned compilers and Python downloads (URL + SHA-256); CI builds with the same ones |
| `gui/setup_gui.cpp` | **Wind Waker HD**, the program a release starts: first-start setup, then the game launcher (SDL3 + Dear ImGui) |
| `install-linux.sh` | setup in a terminal, Linux (`tools/setup-in-terminal.sh`; falls back to a pinned standalone Python) |
| `build_cache.py` | kept translations (`data/code-translations`) and copy-on-write copies (updates, below) |
| `release_update.py` | updating from an earlier release folder (below) |
| `test_setup.py` | unit tests of the helpers (`python3 tools/installer/test_setup.py`) |
| `test_release_update.py` | unit tests of the update pieces |

In a release folder the program is `wind-waker-hd` plus `Wind Waker HD.desktop`; the terminal setup
in `tools/` is the fallback.

## Updating to a new release

A new release keeps everything the player has and builds only what changed.

- **What is reused.** The translated game code is kept by its inputs in `data/code-translations/`
  (`build_cache.py`: the game's code, the shipped translator, its arguments; two kept, compressed): an
  update whose translator is unchanged translates nothing. Compiled objects are kept in
  `data/code-objects/` by their preprocessed source, flags and compiler (`object_cache.py`; the release
  folder's own path does not count), so a changed translator or runtime header recompiles only the files
  whose text changed. Shaders: the prepared generation is keyed by the renderer's identity
  (`cmake/pipeline_identity_inputs.txt`), not by the game binary, so an update that leaves the renderer
  as it was keeps it as it is; when only the renderer changed, the head start is reused and only the
  pipelines are compiled again (the driver's own caches keep what still matches).
- **Staged.** The new game is linked into `data/bin.staging`, started once (`wwhd --build-identity`) and
  only then swapped in. The game before it stays as `data/bin.previous` (one previous build; an older
  one goes once the new build has passed its check). An interruption leaves the game before it in
  place; one between the two renames is finished at the next start.
- **From an earlier release folder.** The Welcome screen of a new release that has nothing prepared
  offers *Update from <version>* when an earlier release folder with a prepared game is next to it (or
  one the player chooses). The game is built from that folder's game files and caches first; then its
  data comes over: game files, saves, settings, controls, mods, randomized games, shader caches, the
  compiler and the caches. Where the drive has copy-on-write clones (Btrfs or XFS) everything is cloned, which takes no extra space, and the earlier release keeps working on its
  own copy. Elsewhere (ext4) it is moved; the screen says before the player confirms that the
  earlier release will not start the game afterwards, its game is kept as `data/bin.previous` and a
  `DATA-MOVED.txt` in its folder says where the data went. The transfer is journaled
  (`data/update-from.json`); an interrupted one is finished from the Welcome screen (*Finish the
  update*). Console: the same question, or `setup.py --update-from <folder> [--allow-move]`.
- **Not brought over:** the earlier release's game binary, its code-mod and randomized-game builds
  (`code-builds/`: they belong to that release; this one builds its own when they are played) and its logs.

## Wind Waker HD (the program a release starts)

On start, when `data/install.json` says the game is prepared for this release (same version as
`sdk/manifest.json`, the executable and the game files are there), it starts the game right away and
shows no window of its own (it `exec`s the game). Otherwise, or with `--setup`, it shows the setup.

Game options given to the program are passed on to the game: `--editor` (the [world
editor](../../docs/mod-editor.md)), `--trace`, `--warm-shaders`, `--renderer NAME`, and everything after
`--`. For example `./wind-waker-hd --editor`. All other options are for the setup. The terminal setup (`setup.py`) passes game
options on in the same way when it starts the game.

The setup is only a front end: it runs the release's terminal setup with `--gui-protocol` as a child
process (so Python is found or fetched exactly as in the terminal setup) and talks to `setup.py`
over its stdin/stdout. Screens: welcome (or, when installed: play / update / repair / reinstall /
import saves or settings / open the folder), choose the disc image, Cemu archive or game folder (native file dialogs), keys
(disc images only: disc key found next to the image or chosen; common key as a file or pasted into a hidden field), installation
(a bar per step, an overall bar, the log under "Details"), optional save import (an HD `cking.sav`
folder, a GameCube `.gci` converted with `tools/savegame/gc2hd.py`, or the saves and settings of an
earlier installation or another release folder, copied), done (Play, Open folder, Quit; in a portable
release also: remove the downloaded compiler, add a shortcut), and error screens with Retry and Copy
log.

Finding the release folder: the program looks for `tools/installer/setup.py` next to itself. Before
the setup starts, the data folder is checked for writing (a read-only drive). Every "Setup could not continue" screen says what failed (path, operation, error
text) and what to do, offers to show the folder involved, and appends the same text to
`data/setup-window.log` (or, when there is no writable release folder,
`$TMPDIR/wind-waker-hd-setup.log`).

Build: `-DWWHD_SETUP_GUI=ON` adds the `wwhd-setup` target (`cmake/SetupGui.cmake`). It uses the
shared SDL3 the release ships in `sdk/runtime`. The ImGui SDL3 and SDL_Renderer backends are the unmodified ones of
the vendored ImGui release.

## Linux on x86-64 and arm64

There are two Linux releases, `linux-x86_64` and `linux-aarch64`, built by the same release job on
an x86-64 and an arm64 runner. Each records its toolchain in `sdk/manifest.json`: `zig-0.16.0`
(x86-64 host, target `x86_64-linux-gnu.2.35`) or `zig-0.16.0-aarch64` (arm64 host, target
`aarch64-linux-gnu.2.35`), both pinned with their SHA-256 in `toolchains.json`, so the game code a
player compiles always matches the prebuilt runtime. `setup.py` refuses a release for the other
architecture (`uname -m`), and the terminal setup fetches the matching standalone Python
(`python.linux` or `python.linux-aarch64`) when the system has no Python 3.8+.

On Linux arm64 the runtime reserves the guest's 4 GB at 64 GiB instead of 32 TiB (`PPC_MEM_BASE`,
as on Android): many arm64 kernels (Raspberry Pi OS and other 4K-page configurations) give processes
only a 39-bit (512 GiB) address space. Plain `char` is built signed there (`-fsigned-char`, also
for the player-compiled game code), as on x86-64.

The game code is compiled without debug information (`-g0`, on every platform): zig writes it by
default, which made the Linux game about 500 MB. Function names stay in the symbol table, so crash
reports still name them. Developers keep the debug information with `--debug-info` or
`WWHD_SETUP_DEBUG_INFO=1`.

Options: arguments it does not know are passed to `setup.py` (`--data-dir DIR`, `--app-dir DIR`,
`--jobs N`). For tests: `--self-test` (start setup.py, wait for its hello, render the first screen,
exit 0), `--automate SCRIPT.json` (scripted clicks, see the comment in `setup_gui.cpp`) and
`--screenshots DIR`. With `SDL_VIDEO_DRIVER=offscreen` nothing is shown on screen (software
rendering), which is how CI and local tests run it.

## `setup.py --gui-protocol`

One JSON object per line. Events on stdout all have `"event"`:

| event | fields |
|---|---|
| `hello` | `version`, `platform`, `data_dir`, `app_dir`, `log`, `portable`, `package`, `installed` (state or null), `game_files`, `game_dir`, `save_exists`, `legacy` (an earlier installation to copy from), `free_bytes`, `language_sources` (as the `language_sources` reply), `toolchain`, `code_mods`, `model_sweep` (the experimental step "Preparing shaders: models", off by default; the last choice), `model_sweep_text` |
| `log` | `text` (also written to `setup.log`) |
| `plan` | `steps`: `[{id, title}]` of the installation that starts |
| `step` | `n`, `total`, `title`, `id` (`keys`, `archive`, `folder`, `compiler`, `extract`, `copy`, `translate`, `compile`, `app`, `shaders`) |
| `progress` | `label`, `done`, `total`, `detail` |
| `reply` | `id` and `cmd` of the request, `ok`; on failure `problem` and `message` |
| `fatal` | `message` (setup cannot run, e.g. the wrong release for this system) |

Requests on stdin: `{"cmd": ..., "id": n, ...}`

| cmd | fields | reply |
|---|---|---|
| `probe` | `path` | `kind` (`image`/`archive`/`folder`), `disc_key` (found next to the image), `common_key` (where one was found); for a folder `in_place`, `bytes`; for an archive `title`, `folder`, `bytes`, `message` (which title is used and why); problem `wrong_title` when the archive has no usable game |
| `check_keys` | `image`, optional `disc_key_file`, `common_key_file` or `common_key_hex` | `title_id`, `files`, `bytes`; problems `disc_key_wrong`, `common_key_wrong`, `wrong_title`, ... |
| `install` | `source` (`image`/`archive`/`folder`/`installed`), `path`, optional `jobs`, `code_mods`, `model_sweep` (also prepare model shaders, experimental; remembered) | streams `plan`/`step`/`progress`/`log`, then `app`, `exe`, `data_dir`, `game_dir`, `toolchain_bytes` |
| `import_save` | `kind` (`hd`/`gc`), `path`, optional `replace` | `message`; problem `exists` when a save is installed and `replace` is not set (with `replace`, the old save is moved to `save/user.backup-<time>` first) |
| `import_existing` | optional `path` (another release folder; none: the earlier per-user installation), `replace` | `message` (saves and settings copied, never moved; problem `exists` as above) |
| `language_sources` | | `sources`: `[{region (EU/JP), title_id, source, packs: [{file, language, bytes, sha256}]}]` (experimental, [docs/language-packs.md](../../docs/language-packs.md)) |
| `add_language_source` | `path` (a European or Japanese `.wux`/`.wud`, `.wua` or extracted folder), for an image optional `disc_key_file`, `common_key_file` or `common_key_hex` | `sources` (the added ones); only `content/Common/Pack/permanent_2d_*.pack` and `meta/meta.xml` are taken, into `data/game-lang/<EU\|JP>`; problem `language_source` (e.g. the USA game, an update, no packs) or a key problem as for `check_keys` |
| `remove_language_source` | `region` (`EU`/`JP`) | `removed` (the folder) |
| `remove_toolchain` | | `freed` bytes |
| `shortcut` | | `path` of the created shortcut |
| `launch` | | starts the installed game |
| `quit` | | |

Keys: an image install uses the keys from the last successful `check_keys`; they stay in the
`setup.py` process's memory and are dropped when the installation starts extracting. Requests are
never logged or echoed, and no key is written to disk or passed on a command line.

## Cemu archives (`.wua`)

A `.wua` is Cemu's Wii U archive: a [ZArchive](https://github.com/Exzap/ZArchive) file (zstd-compressed
64 KiB blocks, SHA-256 of the whole file in its footer) with already decrypted titles, one folder per
title named `<title id>_v<version>`, often the game, its update and DLC together. No keys are needed:
the GUI skips the key screen and the terminal setup asks for none.

`wwhd-extract --title 0005000010143500 info GAME.wua` lists every title folder and the one selected;
setup then decides (`archive_choice` in `setup.py`) and logs which title it uses and why:

- the game itself, `0005000010143500_v0`, `0005000010143600_v0` or `0005000010143400_v0`, is used: the port's translated
  code and its hooks are made for version 0 of the USA, European or Japanese game (the disc and eShop release);
- an update (`0005000e10143500_v..`) is not used, neither its code (another version) nor its data
  files (they belong to the update's code); DLC or other titles are listed as not used;
- an unsupported region, an archive with only the update, another game, or a version other than 0 stop
  with an explanation.

`wwhd-extract --title FOLDER --progress extract GAME.wua data/game.partial` first checks the archive's
SHA-256 ("phase verify", the step's bar shows "checking the archive"), then writes the title folder's
`code`, `content` and `meta` ("phase extract"); damaged archives (exit 8), truncated or foreign files
(exit 7) and a missing title (exit 10) are reported before anything is written. The space check is
the selected title's size plus 1 GB, as for a disc image. Tests: `extract_wua` (ctest, a synthetic
archive written by the test) and `ArchiveTitles` in `test_setup.py`.

## Game version check

The hooks (`tools/recomp/hooks*.txt`) use canonical USA addresses. Setup accepts `code/cking.rpx`
from The Wind Waker HD USA (00050000-10143500), Europe (00050000-10143600) or Japan (00050000-10143400),
version 0. The build registry (`tools/recomp/builds.py`, `builds/eu.json`, `builds/jp.json`) keeps each SHA-256
(a checksum only: it identifies the file and contains nothing of it;
`guard.py` flags 32-digit, key-shaped strings, not 64-digit sums) and `check_game_version` compares
it for every source before anything is translated: an extracted folder at the "folder" step (and
already when the window probes it), a disc image or Cemu archive right after extracting (into
`game.partial`, which is then removed, so an earlier `game/` stays), a repair or update with the
installed files. On a mismatch the message says what was found (another title, "an update merged in"
when `code/app.xml` or `meta/meta.xml` give a version above 0 or the update's title id, otherwise
"not a file the port knows" with the start of its SHA-256), what is needed and how to get it. Tests:
`GameVersion` in `test_setup.py` (synthetic files; `WWHD_GAME_DIR=game` also checks your own copy).
The recompiler reads only `code/cking.rpx` (the runtime checks at start that it matches the translated
code); the other files in `code/` (`app.xml`, `cos.xml`) are metadata and are not checked.
For Europe it emits mapped hooks and runtime address tables automatically; no USA dump or
separate language source is needed. See [regional builds](../../docs/builds.md).


## Local setup Python capabilities

Guest compilation and Python mod setup use the interpreter recorded in `guest-sdk.json`.
Setup verifies Python 3.14 or newer and an actual isolated `compression.zstd` round trip,
rather than assuming that a version number guarantees the optional compiled codec.

On Linux (aarch64 and x86_64), a capable setup interpreter is reused. Otherwise the trusted installer downloads the architecture-specific standalone
Python pinned in `toolchains.json`, verifies its SHA-256, and installs it privately under
`data/setup-python/`. It probes the staged interpreter before selecting it. The system
Python is unchanged. Downloads remain installer operations; mod setup tools retain their
reviewed local file capabilities and cannot download or launch programs.

If that download fails after its retries (issue #472: GitHub answering HTTP 504), setup
still finishes and the game starts. `guest-sdk.json` then names the private Python's
future path in `python`, the reason in `python_pending`, and the interpreter that ran
setup in `setup_python`; `install.json` records `setup_python_missing`. The first mod tool
that needs the Python starts `setup.py --repair-guest-python` with `setup_python` in the
background and shows that it is downloading; a failure is shown once and the next use
retries. A code-mod rebuild or randomizer build first downloads it the same way.

Existing installations can update only this interpreter, preserving the compiler and
other bridge settings, by passing `--repair-guest-python` to their release's terminal
setup launcher (plus `--data-dir PATH` for a nondefault installation). This does not rebuild
game code. A normal setup/repair also refreshes the interpreter configuration. Portable
format-v2 paths remain relative to the data directory and survive moving the release.

Standalone pins use the publisher's SHA-256 asset digests from
[python-build-standalone 20261003](https://github.com/astral-sh/python-build-standalone/releases/tag/20261003).
Android guest mods remain unsupported; these interpreter paths describe supported desktop setup.
