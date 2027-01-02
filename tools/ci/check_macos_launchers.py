#!/usr/bin/env python3
"""Exercise packaged Mac launchers with isolated profiles and a recording engine.

No original game data, GUI, or third-party Python package is needed. The real
launcher does discovery, validation, profile setup and command-line selection.
"""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
DEFAULTS = """mods:
  - active: true
    id: xcom1
  - active: false
    id: xcom2
  - active: true
    id: OpenXcom3D
options:
  displayWidth: 1920
  fpsRenderer: 1
"""


def game_data(folder):
    for part in ("GEODATA", "GEOGRAPH", "MAPS", "UFOGRAPH"):
        (folder / part).mkdir(parents=True)


def mod(folder, ident, master=True):
    folder.mkdir(parents=True)
    (folder / "metadata.yml").write_text(
        f'name: "{folder.name}"\nid: "{ident}" # stable identifier\n'
        f'isMaster: {str(master).lower()}\nmaster: xcom1\n')


with tempfile.TemporaryDirectory(prefix="ox3d launchers ") as temp:
    base = Path(temp)
    package = base / "Package with spaces"
    contents = package / "OpenXcom3D.app/Contents"
    macos = contents / "MacOS"
    resources = contents / "Resources"
    macos.mkdir(parents=True)
    mod(resources / "data/standard/OpenXcom3D", "OpenXcom3D", master=False)
    (resources / "options.cfg").write_text(DEFAULTS)
    shutil.copy2(ROOT / "tools/macos/play.sh", macos / "openxcom3d")
    (macos / "openxcom3d").chmod(0o755)
    (macos / "openxcom").write_text('#!/bin/sh\nprintf "%s\\n" "$@" > "$OX3D_TEST_ARGS"\n'
        'if [ -n "$OXC3D_COMBAT_TRACE" ]; then printf "combat trace\\n" > "$OPENXCOM3D_PROFILE/openxcom.log"; fi\n')
    (macos / "openxcom").chmod(0o755)
    subprocess.run(["sh", str(ROOT / "tools/macos/package_launchers.sh"), str(package)], check=True)
    calls = base / "engine-arguments.txt"
    runs = 0

    def launch(name, profile, *args, success=True):
        global runs
        calls.unlink(missing_ok=True)
        env = dict(os.environ, HOME=str(base / "Home"), OPENXCOM3D_PROFILE=str(profile),
                   OPENXCOM3D_NO_DIALOG="1", OX3D_TEST_ARGS=str(calls))
        env.pop("OXC3D_COMBAT_TRACE", None)
        command = package / name if name.endswith(".command") else macos / name
        result = subprocess.run([str(command), *args], env=env, cwd=base,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        runs += 1
        assert (result.returncode == 0) == success, result.stdout
        assert calls.exists() == success, result.stdout
        return calls.read_text().splitlines() if success else result.stdout

    game_data(package / "UFO")
    game_data(package / "TFTD")
    mod(package / "mods/XCom Files release", "x-com-files")
    mod(package / "mods/Piratez release", "piratez")
    # OXCE builds the Base game dropdown from the profile, even when both
    # campaigns are installed beside the app. Neither needs a prior launch.
    def check_campaigns(profile):
        for folder, ident in [("XCom Files release", "x-com-files"), ("Piratez release", "piratez")]:
            assert (profile / "mods" / ident).resolve() == (package / "mods" / folder).resolve(), (profile, ident)

    for name, ident in [("UFO", "xcom1"), ("TFTD", "xcom2"),
                        ("XCom-Files", "x-com-files"), ("XPiratez", "piratez")]:
        profile = base / ("Profile " + name)
        args = launch(f"Play-{name}.command", profile, "-load", "my campaign.sav")
        assert args[-4:] == ["-master", ident, "-load", "my campaign.sav"]
        assert args[args.index("-user") + 1] == str(profile) + "/"
        assert args[args.index("-data") + 1] == str(resources / "data") + "/"
        assert not (profile / "mods/OpenXcom3D").exists()
        config = (profile / "options.cfg").read_text()
        assert config.count("id: " + ident + "\n") == 1
        assert "displayWidth: 1920" in config and "fpsRenderer: 1" in config
        launch(f"Play-{name}.command", profile)
        assert (profile / "options.cfg").read_text() == config
        if name in ("XCom-Files", "XPiratez"):
            check_campaigns(profile)
            assert (profile / "mods" / ident).is_symlink()
            assert (profile / "options.cfg.before-game-launch").read_text() == DEFAULTS

    # Upgrades must leave an old profile copy alone, including symlink targets.
    old = base / "old add-on"
    mod(old, "OpenXcom3D", master=False)
    (profile / "mods/OpenXcom3D").symlink_to(old)
    before = (old / "metadata.yml").read_bytes()
    launch("Play-UFO.command", profile)
    assert (old / "metadata.yml").read_bytes() == before
    assert (profile / "mods/OpenXcom3D").samefile(old)

    # TWoTS is an expansion of TFTD. Do not select it as an OXCE master,
    # edit the ordinary mod list or match a similarly named UFO add-on.
    profile = base / "Expansion test"
    folder = package / "mods/World of Silence"
    mod(folder, "TWoTS", master=False)
    assert "not installed" in launch("Play-TWoTS.command", profile, success=False)
    (folder / "metadata.yml").write_text("id: TWoTS\nisMaster: false\nmaster: xcom2\n")
    for _ in range(2):
        args = launch("Play-TWoTS.command", profile, "-load", "my save.sav")
        assert args[-6:] == ["-master", "xcom2", "-twots", "true", "-load", "my save.sav"]
        assert (profile / "mods/TWoTS").resolve() == folder.resolve()
        assert (profile / "options.cfg").read_text() == DEFAULTS
    assert "-twots" not in launch("Play-TFTD.command", profile)

    # Existing profile wins, including a differently cased metadata ID. Extra mods,
    # comments, settings and the original config backup survive initial registration.
    profile = base / "Existing profile"
    mod(profile / "mods/My Piratez", "Piratez")
    config = DEFAULTS.replace("  - active: true\n    id: OpenXcom3D", "  - id: my-addon\n    active: true\n  - active: true\n    id: OpenXcom3D") + "# keep my settings\n"
    (profile / "options.cfg").write_text(config)
    args = launch("Play-XPiratez.command", profile)
    assert args[-2:] == ["-master", "Piratez"]
    changed = (profile / "options.cfg").read_text()
    assert changed.replace("  - active: true\n    id: Piratez\n", "", 1) == config
    assert not (profile / "mods/piratez").exists()
    assert (profile / "mods/x-com-files").is_symlink()

    # An unindented YAML sequence must stay unindented; quoted existing IDs are
    # recognized without duplicate registration or rewriting the user's file.
    profile = base / "Unindented profile"
    profile.mkdir()
    config = DEFAULTS.replace("  -", "-").replace("    id:", "  id:")
    (profile / "options.cfg").write_text(config)
    launch("Play-XCom-Files.command", profile)
    assert (profile / "options.cfg").read_text().replace("- active: true\n  id: x-com-files\n", "", 1) == config
    profile = base / "Quoted profile"
    profile.mkdir()
    config = DEFAULTS.replace("mods:\n", "mods:\n  - id: 'x-com-files' # selected before\n    active: false\n")
    (profile / "options.cfg").write_text(config)
    launch("Play-XCom-Files.command", profile)
    assert (profile / "options.cfg").read_text() == config

    # Plain app startup retains its prior behavior and does not force any master.
    args = launch("openxcom3d", base / "Default profile", "-load", "old save.sav")
    assert "-master" not in args and args[-2:] == ["-load", "old save.sav"]
    check_campaigns(base / "Default profile")

    args = launch("Diagnose-3DIso.command", base / "Diagnostic profile", "-load", "silent kill.sav")
    assert "-master" not in args and args[-2:] == ["-load", "silent kill.sav"]
    assert (package / "3DIso-combat.log").read_text() == "combat trace\n"
    launch("Play-UFO.command", base / "Normal after diagnostics")
    assert not (base / "Normal after diagnostics/openxcom.log").exists()

    profile = base / "Moved mod"
    (profile / "mods").mkdir(parents=True)
    (profile / "mods/x-com-files").symlink_to(base / "Old package/mods/XCom Files")
    launch("Play-XPiratez.command", profile)
    check_campaigns(profile)
    launch("Play-XCom-Files.command", profile)
    assert (profile / "mods/x-com-files").resolve() == (package / "mods/XCom Files release").resolve()

    (package / "UFO").rename(package / "UFO temporarily moved")
    profile = base / "TFTD only"
    launch("openxcom3d", profile)
    assert "active: true\n    id: xcom2" in (profile / "options.cfg").read_text()
    assert not (profile / "mods/piratez").exists()
    assert "original UFO" in launch("Play-UFO.command", profile, success=False)
    (package / "UFO temporarily moved").rename(package / "UFO")

    # Missing mod/data and unsupported config never fall back to a different game.
    shutil.rmtree(package / "mods/XCom Files release")
    assert "not installed" in launch("Play-XCom-Files.command", base / "Missing mod", success=False)
    mod(package / "mods/Addon", "x-com-files", master=False)
    assert "not installed" in launch("Play-XCom-Files.command", base / "Addon only", success=False)
    # Do not silently import a campaign from an unrelated OpenXcom installation.
    external = base / "Home/Library/Application Support/OpenXcom/mods/XCF"
    mod(external, "x-com-files")
    profile = base / "External campaign"
    launch("Play-XPiratez.command", profile)
    assert not (profile / "mods/x-com-files").exists()
    launch("Play-XCom-Files.command", profile)
    assert (profile / "mods/x-com-files").resolve() == external.resolve()
    shutil.rmtree(package / "TFTD")
    assert "original TFTD" in launch("Play-TWoTS.command", base / "Missing expansion data", success=False)
    assert "original TFTD" in launch("Play-TFTD.command", base / "Missing TFTD", success=False)
    profile = base / "Unsupported config"
    profile.mkdir()
    config = "mods: []\noptions:\n  displayWidth: 1024\n"
    (profile / "options.cfg").write_text(config)
    assert "have not been changed" in launch("Play-XPiratez.command", profile, success=False)
    assert (profile / "options.cfg").read_text() == config
    assert "Choose --game" in launch("openxcom3d", base / "Bad request", "--game", success=False)

    print(f"MAC_LAUNCHERS_OK: {runs} runs; five games, first launch/relaunch, paths with spaces, "
          "metadata IDs, profile priority, config preservation, missing data/mod errors, optional combat trace")
