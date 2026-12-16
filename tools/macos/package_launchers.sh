#!/bin/sh
# Add the five Finder/Terminal launchers to either macOS release variant.
set -eu
SOURCE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PACKAGE=$1
test -x "$PACKAGE/OpenXcom3D.app/Contents/MacOS/openxcom3d"
for name in UFO TFTD XCom-Files XPiratez TWoTS; do
	cp "$SOURCE/play-game.command" "$PACKAGE/Play-$name.command"
	chmod 755 "$PACKAGE/Play-$name.command"
done
cp "$SOURCE/diagnose-combat.command" "$PACKAGE/Diagnose-3DIso.command"
chmod 755 "$PACKAGE/Diagnose-3DIso.command"
cp "$SOURCE/README-Launchers.txt" "$PACKAGE/START-HERE.txt"
mkdir -p "$PACKAGE/mods"
cat > "$PACKAGE/mods/README.txt" <<'TXT'
Put the extracted X-Com Files, Piratez or TWoTS folders here. Each mod folder
must contain metadata.yml. For a full X-Piratez download, use user/mods/Piratez.
The launchers also find mods already in your OpenXcom3D or OpenXcom profile.
Keep this folder beside OpenXcom3D.app. See ../START-HERE.txt for game data.
TXT
