#!/usr/bin/env python3
"""Link the production engine into a native SDL virtual-gamepad/UI smoke test.

Requires a built Makefile-based Mac engine, a TFTD profile and a tactical save.
Only the test profile is written; original game data is linked, never copied into
the repository or packages. Disconnect physical pads while running this test.
"""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import subprocess

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build', type=Path, default=root / 'OpenXcom/build-m4-optimized')
parser.add_argument('--profile', type=Path, required=True, help='Existing TFTD profile with options.cfg and TFTD/mods data paths')
parser.add_argument('--save', type=Path, required=True, help='A TFTD tactical save to copy into the test profile')
parser.add_argument('--output', type=Path, required=True, help='New disposable directory for captures, binary and test profile')
args = parser.parse_args()
build, original, output = args.build.resolve(), args.profile.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=False)
profile = output / 'profile'
(profile / 'xcom2').mkdir(parents=True)
shutil.copy2(original / 'options.cfg', profile / 'options.cfg')
shutil.copy2(args.save, profile / 'xcom2/test1.sav')
for name in ('UFO', 'TFTD', 'mods'):
    source = original / name
    if source.exists():
        (profile / name).symlink_to(source.resolve(), target_is_directory=True)
make = build / 'src/CMakeFiles/openxcom.dir'
link = shlex.split((make / 'link.txt').read_text())
flags = {key: shlex.split(value) for line in (make / 'flags.make').read_text().splitlines()
         if ' = ' in line for key, value in [line.split(' = ', 1)]}
obj, binary = output / 'controller-smoke.o', output / 'controller-smoke'
subprocess.run([link[0], *flags['CXX_FLAGS'], *flags['CXX_INCLUDES'], '-I', str(root / 'OpenXcom/src'),
                '-c', str(root / 'tools/ci/controller_macos_smoke.cpp'), '-o', str(obj)], check=True)
command = []
index = 0
while index < len(link):
    arg = link[index]
    if arg == '-o':
        command += ['-o', str(binary)]
        index += 2
        continue
    if not (arg.endswith('/main.cpp.o') or arg.endswith('/apple/SDLMain.m.o') or arg == '-lSDLmain'):
        command.append(arg)
    index += 1
subprocess.run(command + [str(obj)], cwd=build / 'src', check=True)
env = dict(os.environ, DYLD_LIBRARY_PATH=str(build / 'deps/prefix/lib'))
subprocess.run([str(binary), '-data', str(root / 'OpenXcom/bin'), '-user', str(profile),
                '-cfg', str(profile), '-master', 'xcom2'], cwd=output, env=env, check=True)
