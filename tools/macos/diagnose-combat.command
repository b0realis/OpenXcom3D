#!/bin/sh
# Optional combat-audio trace using the app's last selected game and existing profile.
PACKAGE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
PROFILE="${OPENXCOM3D_PROFILE:-$HOME/Library/Application Support/OpenXcom3D}"
echo "Combat diagnostics: reproduce a silent kill, then quit the game."
OXC3D_COMBAT_TRACE=1 "$PACKAGE/OpenXcom3D.app/Contents/MacOS/openxcom3d" "$@"
result=$?
if [ -f "$PROFILE/openxcom.log" ]; then
	cp "$PROFILE/openxcom.log" "$PACKAGE/3DIso-combat.log" && echo "Diagnostic log: $PACKAGE/3DIso-combat.log"
fi
exit "$result"
