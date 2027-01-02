#!/usr/bin/env python3
"""Check the real Linux launch scripts with a fake screen and argument recorder."""
import hashlib
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
scripts = runpy.run_path(str(root / "install.py"))
layout = runpy.run_path(str(root / "steamdeck/use_layout.py"))
generator = runpy.run_path(str(root / "steamdeck/make_deck_layout.py"))
template = root / "steamdeck" / layout["DECK_LAYOUT"]
assert template.read_text() == generator["layout"]()
sources = {source: (mode, buttons, settings) for source, mode, buttons, settings in generator["groups"]}
mode, buttons, settings = sources["left_trackpad"]
assert mode == "dpad" and settings["requires_click"] == 0
assert "output_joystick" not in settings and all("mouse" not in b for b in buttons.values())
assert [buttons["dpad_" + d] for d in ("north", "east", "south", "west")] == [
    "key_press LEFT_BRACKET", "key_press PERIOD", "key_press RIGHT_BRACKET", "key_press COMMA"]
assert buttons["click"] == "xinput_button A" and buttons["touch"] == "key_press SEMICOLON"
assert "key_press SLASH" not in template.read_text()
assert settings["deadzone"] >= 8000
for source, side in (("joystick", "LEFT"), ("right_joystick", "RIGHT")):
    mode, buttons, settings = sources[source]
    assert mode == "joystick_move" and "output_joystick" not in settings
    assert buttons["click"] == "xinput_button JOYSTICK_" + side
assert sources["right_trackpad"][0] == "absolute_mouse"
assert [sources["switch"][1]["button_back_" + b] for b in ("left_upper", "right_upper", "left", "right")] == [
    "key_press M", "key_press F", "key_press N", "key_press F10"]
assert layout["shortcut_layout"]({"Exe": '"/a b/play-deck.sh"'}) == template.name
assert layout["shortcut_layout"]({"Exe": "play.sh", "LaunchOptions": "--steam-deck"}) == template.name
assert layout["shortcut_layout"]({"Exe": "play.sh"}) == layout["LAYOUT"]


def executable(path, text):
    path.write_text(text)
    path.chmod(0o755)


with tempfile.TemporaryDirectory(prefix="OpenXcom3D Deck ") as directory:
    game = Path(directory)
    tools = game / "bin"
    tools.mkdir()
    user = game / "user"
    (user / "UFO").mkdir(parents=True)
    starter = "mods:\n  - active: true\n    id: piratez\noptions:\n  language: sl\n  fullscreen: false\n"
    starter += "  fpsControllerHints: false\n"
    (user / "options.cfg").write_text(starter)
    executable(tools / "ldd", "#!/bin/sh\nexit 0\n")
    executable(tools / "xrandr", '#!/bin/sh\nprintf "%s\\n" "$SCREENS"\n')
    executable(tools / "openxcom", '#!/bin/sh\nprintf "%s\\n" "$@" > "$HOME/args"\n'
               'echo "$OXC3D_DECK_PROFILE/$SDL_JOYSTICK_HIDAPI_STEAMDECK/$SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD" > "$HOME/pad"\n')
    (game / "steamdeck").mkdir()
    (game / "steamdeck" / template.name).write_bytes(template.read_bytes())
    installed = game / ".local/share/Steam/controller_base/templates" / template.name
    installed.parent.mkdir(parents=True)
    executable(game / "play.sh", scripts["PLAY_SH"])
    executable(game / "play-deck.sh", scripts["DECK_SH"])
    executable(game / "play-twots.sh", scripts["TWOTS_SH"])
    twots = {"Exe": f'"{game}/play-twots.sh"'}
    assert layout["is_openxcom3d"](twots) and layout["shortcut_layout"](twots) == template.name
    assert layout["is_openxcom3d"]({"Exe": f'"{game}/play-deck.sh"'})
    env = dict(PATH=str(tools) + os.pathsep + os.defpath, HOME=directory, SteamDeck="1", SteamAppId="123")
    # Create the shortcut with the actual scripts, including a space in the path.
    (game / "install.py").write_bytes((root / "install.py").read_bytes())
    (game / "openxcom3d.png").touch()
    desktop = game / "Local Desktop"
    desktop.mkdir()
    executable(tools / "xdg-user-dir", '#!/bin/sh\nprintf "%s\\n" "$HOME/Local Desktop"\n')
    shortcut = desktop / "openxcom3d-deck.desktop"
    create = [str(game / "play-deck.sh"), "--desktop"]
    for _ in range(2):
        subprocess.run(create, env=env, cwd=tools, check=True, stdout=subprocess.PIPE)
        assert os.access(shortcut, os.X_OK)
        assert 'Exec="%s/play-deck.sh"' % game.resolve() in shortcut.read_text().splitlines()
        assert "Icon=%s/openxcom3d.png" % game.resolve() in shortcut.read_text().splitlines()
        assert not (game / "args").exists()
    shortcut.write_text("Another shortcut")
    assert subprocess.run(create, env=env, cwd=tools, stdout=subprocess.PIPE).returncode == 1
    assert shortcut.read_text() == "Another shortcut"

    def launch(*args, screens="", command="play-deck.sh"):
        subprocess.run([game / command, *args], env=dict(env, SCREENS=screens),
                       cwd=tools, check=True, stdout=subprocess.PIPE)
        return (game / "args").read_text().splitlines()

    def value(args, name):
        return args[args.index("-" + name) + 1]

    internal = "eDP-1 connected primary 1280x800+0+0"
    dock = "DP-1 connected primary 1920x1080+1280+0"
    for folder in ("GEODATA", "GEOGRAPH", "MAPS", "UFOGRAPH"):
        (user / "TFTD" / folder).mkdir(parents=True)
    expansion = launch("-load", "sea test.sav", screens=internal, command="play-twots.sh")
    assert value(expansion, "twots") == "true" and value(expansion, "load") == "sea test.sav"
    assert value(expansion, "displayWidth") == "1280"
    sea = user / "steamdeck/twots/options.cfg"
    deck = user / "steamdeck/options.cfg"
    assert sea.is_file() and not deck.exists()
    # The stub never saves. A second attempt must still request the GPU
    # until the engine writes its settings, independently for each profile.
    assert value(launch("--twots", screens=internal), "fpsRenderer") == "1"
    sea.write_text(starter + "  fpsRenderer: 0\n")
    assert "-geoscapeScale" not in launch("--twots", screens=internal)
    args = launch("-load", "two words.sav", screens=internal)
    assert "-twots" not in args
    assert (game / "pad").read_text().strip() == "1/0/1"
    assert value(args, "battleEdgeScroll") == "2" and value(args, "fpsLean") == "1"
    assert "-fpsControllerHints" not in args and "fpsControllerHints: false" in (user / "steamdeck/options.cfg").read_text()
    assert installed.read_bytes() == template.read_bytes()
    # Simulate the original factory template without shipping a second VDF.
    if not shutil.which("sha256sum", path=env["PATH"]):
        executable(tools / "sha256sum", "#!/bin/sh\nexec shasum -a 256\n")
    original = b"unmodified old factory layout"
    for old_hash in ("9f6f146faaa887813811c732e911bab62f11fc61488dc7aac5d2846a0977f405",
                     "e192556a3ba4a1467c7b86fffe77b69c45cf6f68077ddadae069b7d492697be4",
                     "fa75be1eafffddfa04026031e64005530a651fa0bfb8923517bbcc09e88c79db"):
        assert old_hash in scripts["PLAY_SH"]
        executable(game / "play.sh", scripts["PLAY_SH"].replace(old_hash, hashlib.sha256(original).hexdigest()))
        installed.write_bytes(original)
        launch()
        assert installed.read_bytes() == template.read_bytes()
    executable(game / "play.sh", scripts["PLAY_SH"])
    installed.write_text("custom")
    assert value(args, "load") == "two words.sav"
    assert value(args, "displayWidth") == "1280"
    assert value(args, "battlescapeScale") == value(args, "geoscapeScale") == "4"
    assert value(args, "FPS") == "60" and value(args, "fpsSupersampling") == "0"
    assert value(args, "fpsRenderer") == "1" and value(args, "fpsMapCamera") == "0"
    assert value(args, "fpsDownedIcons") == "1" and value(args, "fpsIsoResolution") == "1"
    assert value(args, "fpsViewResolution") == "2" and value(args, "fpsRenderScale") == "100"
    assert value(args, "fpsPixelSize") == "1" and value(args, "useOpenGLSmoothing") == "false"
    assert Path(value(args, "user")) == user and Path(value(args, "cfg")) == user / "steamdeck"
    assert "id: piratez" in deck.read_text()
    assert value(launch(screens=internal), "fpsRenderer") == "1"
    assert "-fpsRenderer" not in launch("--twots", screens=internal)
    deck.write_text(starter + "  fpsRenderer: 0\n  fpsMapCamera: 1\n  fpsRenderScale: 75\n  battleEdgeScroll: 0\n" + "\n" * 25)
    # Each view keeps its own preference, even after docking and undocking.
    saved = deck.read_text() + "  geoscapeScale: 3\n  battlescapeScale: 4\n"
    deck.write_text(saved)
    for screens, height in ((internal, "800"), (internal.replace(" primary", "") + "\n" + dock, "1080"), (internal, "800")):
        args = launch(screens=screens)
        assert value(args, "displayHeight") == height
        assert "-geoscapeScale" not in args and "-battlescapeScale" not in args
        assert "-fpsRenderer" not in args
        assert deck.read_text() == saved
    assert "-fpsMapCamera" not in args and "fpsMapCamera: 1" in deck.read_text()
    assert "-fpsRenderScale" not in args and "fpsRenderScale: 75" in deck.read_text()
    assert "-battleEdgeScroll" not in args and "battleEdgeScroll: 0" in deck.read_text()
    assert value(launch(screens=internal + "\nDP-1 connected 2560x1440+1280+0"), "displayWidth") == "1280"
    assert value(launch("--handheld", screens=dock), "displayHeight") == "800"
    assert value(launch("--1080p", screens=internal), "displayWidth") == "1920"
    assert value(launch("--steam-deck", command="play.sh"), "displayWidth") == "1280"
    assert (user / "options.cfg").read_text() == starter
    launch("SDL_JOYSTICK_HIDAPI_STEAMDECK=1", "SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=0")
    assert (game / "pad").read_text().strip() == "1/1/0"
    del env["SteamAppId"]
    launch()
    assert (game / "pad").read_text().strip() == "1//"
    regular = launch(command="play.sh")
    assert (game / "pad").read_text().strip() == "//" and installed.read_text() == "custom"
    assert Path(value(regular, "cfg")) == user and "-displayWidth" not in regular
    assert "-battleEdgeScroll" not in regular
    user.rename(game / "portable-test")
    bundled = game / "data/standard/OpenXcom3D"
    bundled.mkdir(parents=True)
    (bundled / "metadata.yml").write_text("version: current\n")
    for installed in (False, True):
        xdg = game / ("installed" if installed else "appimage")
        (xdg / "data/openxcom3d/TFTD").mkdir(parents=True)
        defaults = game / ("defaults" if installed else "user")
        defaults.mkdir()
        (defaults / "options.cfg").write_text(scripts["OPTIONS_CFG"] % {"ufo": "true", "tftd": "false"})
        env.update(XDG_DATA_HOME=str(xdg / "data"), XDG_CONFIG_HOME=str(xdg / "cfg"), XDG_STATE_HOME=str(xdg / "state"))
        if installed:
            env.pop("APPDIR")
            env.pop("APPIMAGE")
            executable(game / "play.sh", scripts["PLAY_SH"].replace("INSTALLED=0", "INSTALLED=1"))
        else:
            env.update(APPDIR=str(game), APPIMAGE=str(game / "OpenXcom3D.AppImage"))
        args = launch("--1080p", command="play.sh")
        assert value(args, "fpsViewResolution") == "2" and value(args, "fpsIsoResolution") == "1"
        assert value(args, "fpsRenderScale") == "100"
        assert value(args, "battlescapeScale") == value(args, "geoscapeScale") == "3"
        profile = xdg / "cfg/openxcom3d"
        assert Path(value(args, "cfg")) == profile / "steamdeck"
        assert Path(value(args, "user")) == xdg / "data/openxcom3d"
        assert (Path(value(args, "data")) / "standard/OpenXcom3D").samefile(bundled)
        old = xdg / "data/openxcom3d/mods/OpenXcom3D"
        assert not old.exists()
        old.mkdir()
        (old / "metadata.yml").write_text("version: previous\n")
        assert "active: true\n    id: xcom2" in (profile / "steamdeck/options.cfg").read_text()
        assert (profile / "options.cfg").read_bytes() == (defaults / "options.cfg").read_bytes()
        assert value(launch("--handheld", command="play.sh"), "fpsRenderer") == "1"
        assert (old / "metadata.yml").read_text() == "version: previous\n"
        (profile / "steamdeck/options.cfg").write_text(starter + "  fpsRenderer: 1\n")
        again = launch("--handheld", command="play.sh")
        assert "-geoscapeScale" not in again and "-battlescapeScale" not in again
        if not installed:
            defaults.rename(game / "appimage-test")
    print("DECK_LAUNCHER_OK desktop shortcut, handheld, external, forced modes, shared saves, private settings and Steam Input")
