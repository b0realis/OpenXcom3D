#!/bin/sh
# Checks the Linux release on one distribution (the automatic builds run it in containers of
# several, from the oldest glibc the release supports, 2.34, to the newest):
# - the game loads with that system's own libraries and the ones it comes with, every symbol
#   bound at start (a missing glibc version shows at once), and says its version;
# - play.sh, with no game data anywhere, says where the data goes and stops;
# - the AppImage does the same, keeping the add-on bundled and seeding only the XDG settings.
# - Deck mode offers the same template as the tarball and preserves edits.
# Usage: linux_release_check.sh OpenXcom3D-<version>-linux-x86_64.tar.gz OpenXcom3D-<version>-x86_64.AppImage
TARBALL="$1"
APPIMAGE="$2"
[ -f "$TARBALL" ] && [ -f "$APPIMAGE" ] || { echo "usage: linux_release_check.sh TARBALL APPIMAGE"; exit 1; }
failures=0
# One check's result (its exit status, what it checks), and a count of the failed ones
check() {
	if [ "$1" = 0 ]; then echo "ok    $2"; else echo "FAIL  $2"; failures=$((failures + 1)); fi
}
work=$(mktemp -d)
mkdir -p "$work/userhome"
echo "on $(. /etc/os-release && echo "$PRETTY_NAME"), $(ldd --version 2>&1 | head -1)"

# The tarball: the game itself, then its starter
tar xzf "$TARBALL" -C "$work"
R=$(ls -d "$work"/OpenXcom3D-*-linux-x86_64)
[ -f "$R/data/standard/OpenXcom3D/metadata.yml" ] && [ ! -e "$R/user/mods/OpenXcom3D" ]
check $? "the portable add-on is independent of the user profile"
out=$(LD_BIND_NOW=1 "$R/bin/openxcom" -version 2>&1); code=$?
check $code "the game loads and says its version: $out"
out=$(env -u XDG_DATA_HOME -u XDG_CONFIG_HOME -u XDG_STATE_HOME HOME="$work/userhome" sh "$R/play.sh" 2>&1); code=$?
[ $code = 1 ] && echo "$out" | grep -q "needs the data of the original game"
check $? "play.sh without game data says where it goes (exit $code)"
[ $code = 1 ] || echo "$out"
[ -x "$R/play-deck.sh" ] && sh -n "$R/play-deck.sh"
check $? "executable Steam Deck launcher"

# The AppImage (unpacked as it runs: containers have no FUSE)
cp "$APPIMAGE" "$work/OpenXcom3D.AppImage"
chmod +x "$work/OpenXcom3D.AppImage"
run_appimage() (
	cd "$work" || exit 1
	env -u XDG_DATA_HOME -u XDG_CONFIG_HOME -u XDG_STATE_HOME HOME="$work/userhome" \
		APPIMAGE_EXTRACT_AND_RUN=1 ./OpenXcom3D.AppImage "$@"
)
out=$(run_appimage 2>&1); code=$?
[ $code = 1 ] && echo "$out" | grep -q "needs the data of the original game"
check $? "the AppImage without game data says where it goes (exit $code)"
[ $code = 1 ] || echo "$out"
[ ! -e "$work/userhome/.local/share/openxcom3d/mods/OpenXcom3D" ] && [ -f "$work/userhome/.config/openxcom3d/options.cfg" ]
check $? "the AppImage seeds settings without copying the add-on to the profile"
language=data/standard/OpenXcom3D/Language/en-US.yml
(cd "$work" && ./OpenXcom3D.AppImage --appimage-extract >/dev/null) &&
	expected=$(sha256sum < "$R/$language") &&
	[ "$(sha256sum < "$work/squashfs-root/$language")" = "$expected" ]
check $? "the AppImage bundles the same 3D option labels and help as the tarball"

# An empty game directory gets the launcher past discovery. The engine exits
# at -version, before it needs any original data or a display.
template=controller_neptune_oxc3d_deck.vdf
templates="$work/userhome/.local/share/Steam/controller_base/templates"
mkdir -p "$templates" "$work/userhome/.local/share/openxcom3d/UFO"
run_appimage --steam-deck -version && [ -s "$templates/$template" ] &&
	expected=$(sha256sum < "$R/steamdeck/$template") &&
	[ "$(sha256sum < "$templates/$template")" = "$expected" ]
check $? "the AppImage installs the archive's Steam Deck template"
echo custom > "$templates/$template"
run_appimage --steam-deck -version && [ "$(cat "$templates/$template")" = custom ]
check $? "the AppImage preserves a customized Steam Deck template"

[ $failures = 0 ] || { echo "$failures check(s) failed"; exit 1; }
echo "all checks passed"
