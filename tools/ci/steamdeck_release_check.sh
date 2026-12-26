#!/bin/sh
# Test the downloaded ZIP in an isolated Steam home. The game exits at
# -version, so no Steam account, display or original game files are needed.
set -eu
[ "$#" = 1 ] && [ -f "$1" ] || { echo "usage: $0 DECK.zip" >&2; exit 1; }
root=$(cd "$(dirname "$0")/../.." && pwd)
expected=${GITHUB_SHA:-$(git -C "$root" rev-parse HEAD)}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
unzip -q "$1" -d "$work"
game="$work/$(basename "$1" .zip)"
for program in bin/openxcom play.sh play-deck.sh play-twots.sh; do
    test -x "$game/$program" || { echo "Missing or not executable: $program" >&2; exit 1; }
done
test -s "$game/data/standard/OpenXcom3D/metadata.yml"
test -s "$game/docs/CONTROLLERS.md"
for layout in "$root"/steamdeck/controller_neptune_*.vdf; do
    cmp "$layout" "$game/steamdeck/$(basename "$layout")"
done

export HOME="$work/home" SteamDeck=1 SteamAppId=1234 LD_BIND_NOW=1
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_STATE_HOME DISPLAY
templates="$HOME/.local/share/Steam/controller_base/templates"
template=controller_neptune_oxc3d_deck.vdf
mkdir -p "$templates" "$game/user/UFO"
cp "$game/user/options.cfg" "$work/desktop.cfg"
out=$("$game/play-deck.sh" -version)
echo "$out"
echo "$out" | grep -F "OpenXcom3D Steam Deck 1280x800"
echo "$out" | grep -F "OpenXcom3D build $expected"
test -s "$game/user/steamdeck/options.cfg"
cmp "$root/steamdeck/$template" "$templates/$template"

# A second launch on a dock must leave the player's layout and desktop profile alone.
echo custom > "$templates/$template"
out=$("$game/play-deck.sh" --1080p -version)
echo "$out" | grep -F 'OpenXcom3D Steam Deck 1920x1080'
test "$(cat "$templates/$template")" = custom
cmp "$work/desktop.cfg" "$game/user/options.cfg"
echo "Steam Deck launch, profile and controller layout checks passed"
