#!/bin/sh
# Installed beside the app under each game's name by package_launchers.sh.
PACKAGE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
case "$(basename -- "$0")" in
	Play-UFO.command) game=ufo ;;
	Play-TFTD.command) game=tftd ;;
	Play-TWoTS.command) game=twots ;;
	Play-XCom-Files.command) game=xcom-files ;;
	Play-XPiratez.command) game=xpiratez ;;
	*) echo "Use one of the five Play-*.command launchers in the release package." >&2; exit 1 ;;
esac
exec "$PACKAGE/OpenXcom3D.app/Contents/MacOS/openxcom3d" --game "$game" "$@"
