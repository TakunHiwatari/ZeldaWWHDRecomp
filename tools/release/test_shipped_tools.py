#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The release's Python tools start in an isolated interpreter (issue #280).

The game runs its tools through a bootstrap, and a tool can be started with "python -I -S": then the folder of a
script is not on sys.path and there is no site-packages. A tool that imports a sibling module (actor_model.py imports
notebook_model.py) must put its own folder there itself; the tools find their own modules in every interpreter mode.

Checks, with no game files:
- every tools/story_mods script the game starts (runtime/src/mods/*.cpp) is a file the release ships (TOOL_FILES);
- the game starts each of them through the bootstrap that puts the tool's folder on sys.path (BuildBridge::
  tool_python, runtime/src/mods/guest_build.h), and each starts that way under an isolated Python ("-I -S") with the
  tool's own sys.path line taken out (the bootstrap alone is enough);
- every shipped tool (TOOL_FILES and INSTALLER_FILES), copied into a folder laid out as the release is, starts from
  another working directory under an isolated Python ("-I -S"), and every module it and the modules it loads import
  later, inside functions, resolves.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import package  # noqa: E402

# Shipped tools that need a package outside the standard library; the game and setup never start them.
NEEDS_PACKAGES = {"tools/wudextract.py": "Crypto"}  # manual disc reader: pycryptodome, see its usage text
# Imports inside functions that put their module's folder on sys.path right before (the probe can't see that).
PLACED_IMPORTS = {"guard", "places"}  # shaderprep.py guard_template: tools/release; randomizer_seeds.py: tools/rando

# Runs inside the release interpreter (no access to this file's folder): loads a tool (a script: it has a main) without
# running its main, then
# imports every module that the tool and each project module it loaded import anywhere (also inside functions), the
# way the tool's own code would later. Prints the names that do not resolve, as JSON.
PROBE = r'''
import ast, importlib, json, os, runpy, sys
tool, tree, placed = sys.argv[1], os.path.realpath(sys.argv[2]), set(sys.argv[3].split(","))
sys.argv = [tool, "--help"]
runpy.run_path(tool, run_name="__wwhd_probe__")
stdlib = set(sys.stdlib_module_names)
seen, missing = set(), {}
def ours(module):
    path = getattr(module, "__file__", None)
    return (module.__name__.split(".")[0] not in stdlib and bool(path) and os.path.isfile(path)
            and os.path.realpath(path).startswith(tree + os.sep))
def imports(path):
    for node in ast.walk(ast.parse(open(path, encoding="utf-8").read())):
        if isinstance(node, ast.Import):
            yield from (alias.name for alias in node.names)
        elif isinstance(node, ast.ImportFrom) and not node.level and node.module:
            yield node.module
pending = [tool] + [m.__file__ for m in list(sys.modules.values()) if ours(m)]
while pending:
    path = os.path.realpath(pending.pop())
    if path in seen:
        continue
    seen.add(path)
    for name in imports(path):
        if name.split(".")[0] in stdlib or name in placed:
            continue
        try:
            module = importlib.import_module(name)
        except ImportError as error:
            missing.setdefault(name, os.path.relpath(path, tree) + ": " + str(error))
            continue
        if ours(module):
            pending.append(module.__file__)
print("WWHD-PROBE " + json.dumps(missing, sort_keys=True))
'''


def started_by_the_game():
    """story_mods scripts the runtime starts: the "<name>.py" strings of its mod sources that are such scripts"""
    names = set()
    folder = os.path.join(ROOT, "runtime", "src", "mods")
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".cpp"):
            continue
        with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
            text = f.read()
        if '"story_mods"' not in text:
            continue
        for script in re.findall(r'"([a-z_]+\.py)"', text):
            if os.path.isfile(os.path.join(ROOT, "tools", "story_mods", script)):
                names.add("tools/story_mods/" + script)
    return names


def bootstrap():
    """BuildBridge::tool_bootstrap: the Python code the game runs a tool with (-c CODE TOOL ARGS...)"""
    with open(os.path.join(ROOT, "runtime", "src", "mods", "guest_build.h"), encoding="utf-8") as f:
        match = re.search(r'inline constexpr const char\* tool_bootstrap=\s*((?:"(?:[^"\\]|\\.)*"\s*)+);', f.read())
    return "".join(json.loads(part) for part in re.findall(r'"(?:[^"\\]|\\.)*"', match.group(1)))


class ShippedTools(unittest.TestCase):
    def test_every_tool_the_game_starts_is_shipped(self):
        started = started_by_the_game()
        self.assertIn("tools/story_mods/actor_model.py", started)
        self.assertIn("tools/story_mods/kit_model.py", started)
        missing = sorted(started - set(package.TOOL_FILES))
        self.assertEqual(missing, [], "the game starts these tools, but the release doesn't ship them")

    def test_the_game_starts_story_tools_through_the_bootstrap(self):
        folder = os.path.join(ROOT, "runtime", "src", "mods")
        direct = []
        for name in sorted(os.listdir(folder)):
            if name.endswith(".cpp"):
                with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                    text = f.read()
                if '"story_mods"' in text and re.search(r"bridge\.python\b", text):
                    direct.append(name)
        self.assertEqual(direct, [], "these start a story_mods tool with bridge.python, not bridge.tool_python()")
        with tempfile.TemporaryDirectory() as temporary:
            temporary = os.path.realpath(temporary)
            tree = os.path.join(temporary, "release")
            for rel in package.TOOL_FILES:
                target = os.path.join(tree, rel)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
                    text = f.read()
                if rel in started_by_the_game():  # without its own line, the bootstrap must find the siblings
                    text = text.replace("sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))", "pass")
                with open(target, "w", encoding="utf-8") as f:
                    f.write(text)
            python = [sys.executable, "-I", "-S"]
            elsewhere = os.path.join(temporary, "elsewhere")
            os.makedirs(elsewhere)
            env = {k: v for k, v in os.environ.items() if k not in ("PYTHONPATH", "PYTHONHOME", "PYTHONSTARTUP")}
            env["PYTHONDONTWRITEBYTECODE"] = "1"
            for rel in sorted(started_by_the_game()):
                with self.subTest(tool=rel):
                    result = subprocess.run(python + ["-c", bootstrap(), os.path.join(tree, rel), "--help"], cwd=elsewhere,
                                            env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=120)
                    self.assertNotIn("ModuleNotFoundError", result.stderr)
                    self.assertEqual(result.returncode, 0, result.stderr[-400:])

    def test_shipped_tools_start_under_the_release_python(self):
        shipped = [rel for rel in package.TOOL_FILES + package.INSTALLER_FILES if rel.endswith(".py")]
        self.assertIn("tools/story_mods/actor_model.py", shipped)
        with tempfile.TemporaryDirectory() as temporary:
            temporary = os.path.realpath(temporary)
            tree = os.path.join(temporary, "release")
            for rel in package.TOOL_FILES + package.INSTALLER_FILES:
                target = os.path.join(tree, rel)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                shutil.copy2(os.path.join(ROOT, rel), target)
            python = [sys.executable, "-I", "-S"]
            probe = os.path.join(temporary, "probe", "probe.py")
            os.makedirs(os.path.dirname(probe))
            with open(probe, "w") as f:
                f.write(PROBE)
            elsewhere = os.path.join(temporary, "elsewhere")
            os.makedirs(elsewhere)
            env = {k: v for k, v in os.environ.items() if k not in ("PYTHONPATH", "PYTHONHOME", "PYTHONSTARTUP")}
            env["PYTHONDONTWRITEBYTECODE"] = "1"

            def run(*arguments):
                return subprocess.run(python + list(arguments), cwd=elsewhere, env=env, stdout=subprocess.PIPE,
                                      stderr=subprocess.PIPE, text=True, timeout=120)

            flags = run("-c", "import sys; print(sys.flags.isolated, sys.flags.no_site, 'site' in sys.modules, "
                              "any('site-packages' in p for p in sys.path))")
            self.assertEqual(flags.stdout.split(), ["1", "1", "False", "False"], flags.stderr)
            for rel in shipped:
                with self.subTest(tool=rel):
                    started = run(os.path.join(tree, rel), "--help")
                    if rel in NEEDS_PACKAGES:
                        self.assertIn("No module named '%s'" % NEEDS_PACKAGES[rel], started.stderr)
                        continue
                    self.assertNotIn("ModuleNotFoundError", started.stderr)
                    self.assertNotIn("ImportError", started.stderr)
                    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
                        if "__main__" not in f.read():
                            continue  # a library: its imports are checked with the tools that load it
                    probed = run(probe, os.path.join(tree, rel), tree, ",".join(sorted(PLACED_IMPORTS)))
                    lines = [line for line in probed.stdout.splitlines() if line.startswith("WWHD-PROBE ")]
                    self.assertTrue(lines, probed.stderr[-400:])
                    self.assertEqual(json.loads(lines[-1][len("WWHD-PROBE "):]), {},
                                     "imports of this tool that the release Python cannot resolve")


if __name__ == "__main__":
    unittest.main()
