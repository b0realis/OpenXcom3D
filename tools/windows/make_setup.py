#!/usr/bin/env python3
"""Build a per-user NSIS installer from a freshly packaged Windows release ZIP."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile


def build(archive):
    match = re.fullmatch(r"OpenXcom3D-([\w.-]+)-windows-x86_64.zip", archive.name)
    if not match:
        raise SystemExit("Expected the OpenXcom3D Windows x64 release ZIP")
    version = match[1]
    setup = archive.with_name(f"OpenXcom3D-{version}-Setup.exe")
    script = Path(__file__).resolve().with_name("setup.nsi")
    with tempfile.TemporaryDirectory() as work, zipfile.ZipFile(archive) as package:
        # Only package the release, never a developer's working or portable profile.
        for entry in package.infolist():
            parts = Path(entry.filename).parts
            if not parts or parts[0] != archive.stem or '..' in parts or any(c in entry.filename for c in '"$\\:\r\n'):
                raise ValueError(f"Invalid package path: {entry.filename!r}")
            if len(parts) > 1 and parts[1].lower() != 'user':
                package.extract(entry, work)
        root = Path(work) / archive.stem
        for required in ('bin/openxcom.exe', 'data/standard/OpenXcom3D/metadata.yml', 'play.bat', 'Play-TWoTS.bat'):
            if not (root / required).is_file():
                raise ValueError(f"Missing {required}")
        (root / 'installed.flag').write_text('OpenXcom3D\n')
        # Remove only files we ship. Even a player-created file in the program tree survives.
        cleanup = Path(work) / 'remove.nsh'
        with cleanup.open('w', encoding='utf-8-sig') as out:
            for path in sorted(root.rglob('*'), reverse=True):
                name = str(path.relative_to(root)).replace('/', '\\')
                op = 'Delete' if path.is_file() else 'RMDir'
                print(f'{op} "$INSTDIR\\{name}"', file=out)
        subprocess.run(['makensis', '-WX', '-V2', f'-DVERSION={version}', f'-DROOT={root}',
                        f'-DOUTPUT={setup}', f'-DCLEANUP={cleanup}', str(script)], check=True)
    print(f"Installer: {setup}")


if __name__ == '__main__':
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 tools/windows/make_setup.py release/*-windows-x86_64.zip")
    build(Path(sys.argv[1]).resolve())
