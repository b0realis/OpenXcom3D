#!/usr/bin/env python3
"""Link the isometric presentation regression against an already built OXCE engine.

Usage: python3 tools/ci/check_iso_display.py OpenXcom/build-m4-optimized
Requires a CMake Makefiles build, its engine objects, and the matching libraries.
No game data, window, or save is needed.
"""
import os
from pathlib import Path
import shlex
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
def run(command, **kwargs):
    result = subprocess.run(command, **kwargs)
    if result.returncode:
        raise SystemExit(result.returncode)

build = Path(sys.argv[1]).resolve()
source = build.parent
work = build / "iso-display-test"
work.mkdir(exist_ok=True)
link = shlex.split((build / "src/CMakeFiles/openxcom.dir/link.txt").read_text())
flags_text = (build / "src/CMakeFiles/openxcom.dir/flags.make").read_text()
flags = {}
for line in flags_text.splitlines():
    if " = " in line:
        key, value = line.split(" = ", 1)
        flags[key] = shlex.split(value)
obj, binary = work / "iso_display_smoke.o", work / "iso_display_smoke"
run([link[0], *flags["CXX_FLAGS"], *flags["CXX_INCLUDES"],
                "-I", str(source / "src"), "-c", str(root / "tools/ci/iso_display_smoke.cpp"),
                "-o", str(obj)])
command = []
at = 0
while at < len(link):
    arg = link[at]
    if arg == "-o":
        command += [arg, str(binary)]
        at += 2
        continue
    if arg.endswith("/main.cpp.o") or arg.endswith("/apple/SDLMain.m.o") or arg == "-lSDLmain":
        at += 1
        continue
    command.append(arg)
    at += 1
command.append(str(obj))
run(command, cwd=build / "src")
env = dict(os.environ)
prefix = build / "deps/prefix/lib"
if sys.platform == "darwin":
    env["DYLD_LIBRARY_PATH"] = str(prefix)
else:
    env["LD_LIBRARY_PATH"] = str(prefix)
run([str(binary), str(root / "mod/OpenXcom3D/OpenXcom3D.rul"), str(source / "bin")], env=env)
