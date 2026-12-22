#!/usr/bin/env python3
"""Exercise the real log rotation in separate processes, without game data."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
probe = r'''
#include "SessionLog.h"
#include <cstdlib>

int main(int argc, char **argv)
{
    using namespace OpenXcom;
    const std::string path = "openxcom.log";
    // A fixed last-write time exercises multiple crashes in one second.
    if (!SessionLog::begin(path, 1788048000)) return 1;
    std::ofstream(path, std::ios::app) << argv[1] << "\n";
    if (argc > 2) std::_Exit(42); // abrupt exit, no destructors or callbacks
    SessionLog::finish(path);
}
'''

with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp) / "Test profile ä"
    directory.mkdir()
    source = Path(tmp) / "session.cpp"
    source.write_text(probe)
    binary = Path(tmp) / ("session.exe" if os.name == "nt" else "session")
    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                    "-I", root / "src/FirstPerson", source, "-o", binary], check=True)

    def launch(label, crash=False):
        result = subprocess.run([binary, label] + (["stop"] if crash else []), cwd=directory)
        assert result.returncode == (42 if crash else 0)

    def archives():
        return [p.read_bytes() for p in directory.glob("openxcom-crash-????????-??????-??.log")
                if p.is_file()]

    current = directory / "openxcom.log"
    previous = directory / "openxcom.previous.log"
    current.write_bytes(b"older build")
    launch("normal")
    assert previous.read_bytes() == b"older build"
    clean = current.read_bytes()
    launch("gameplay", True)
    assert previous.read_bytes() == clean and not archives()
    stopped = current.read_bytes()
    launch("restart")
    assert previous.read_bytes() == stopped and archives() == [stopped]
    launch("second restart")
    assert archives() == [stopped] and b"restart" in previous.read_bytes()

    unrelated = directory / "openxcom-crash-my-notes.log"
    unrelated.write_text("keep")
    other = directory / "openxcom-crash-19990101-000000-00.log"
    other.mkdir()
    expected = []
    for i in range(7):
        launch(f"interrupted {i}", True)
        expected.append(current.read_bytes())
    launch("clean")
    assert sorted(archives()) == sorted(expected[-3:])
    assert unrelated.read_text() == "keep" and other.is_dir()

    launch("build and mods", True)
    with current.open("ab") as out:
        out.write(b"." * 500000 + b"[FATAL] final stack frame")
    launch("recovery")
    large = max(archives(), key=len)
    assert len(large) == 256 * 1024 and b"build and mods" in large
    assert large.endswith(b"[FATAL] final stack frame") and previous.stat().st_size > len(large)
    assert len(archives()) == 3

    # A failed rename must not truncate the current log or impede startup.
    previous.unlink()
    previous.mkdir()
    launch("still playable")
    assert b"recovery" in current.read_bytes() and b"still playable" in current.read_bytes()
    print("Session log restart, retention, truncation and rotation failure checks passed.")
