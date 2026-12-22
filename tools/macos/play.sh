#!/bin/sh
# Starts OpenXcom3D on macOS: the app's own starter (OpenXcom3D.app/Contents/MacOS/openxcom3d;
# make_release_macos.sh puts it there). The profile (saves, options, the log) is in
# ~/Library/Application Support/OpenXcom3D: it gets the mod that goes with this game every time,
# and the starting options the first time. The first time, it also links the original games'
# data into the profile: a UFO or TFTD folder there, next to the app, in the home folder or in
# plain OpenXcom's own folder (~/Library/Application Support/OpenXcom, or its data folder), or
# X-COM: UFO Defense and Terror From The Deep from a Steam library or a GOG app.
# --game selects one of ufo, tftd, twots, xcom-files or xpiratez (the package's .command scripts).
# Extra arguments are passed on, e.g.  .../openxcom3d -load mysave.sav
CONTENTS="$(cd "$(dirname "$0")/.." && pwd)"
APP="$(dirname "$CONTENTS")"
NEXT_TO="$(dirname "$APP")"
PROFILE="${OPENXCOM3D_PROFILE:-$HOME/Library/Application Support/OpenXcom3D}"
GAME=""
if [ "${1:-}" = --game ]; then
	GAME="${2:-}"
	case "$GAME" in ufo|tftd|twots|xcom-files|xpiratez) shift 2 ;;
		*) echo "Choose --game ufo, tftd, twots, xcom-files or xpiratez." >&2; exit 1 ;;
	esac
fi

# Says something the player must know: on the terminal, and in a window when there's none
# (started from the Finder or the Dock). OPENXCOM3D_NO_DIALOG=1 keeps it to the terminal (the
# automatic builds' check).
tell() {
	echo "$1"
	[ -t 1 ] && return
	[ -n "$OPENXCOM3D_NO_DIALOG" ] && return
	osascript - "$1" > /dev/null 2>&1 <<'APPLESCRIPT'
on run argv
	display alert "OpenXcom3D" message (item 1 of argv) as critical
end run
APPLESCRIPT
}

# The profile: the mod that goes with this game, and the starting options the first time
mkdir -p "$PROFILE/mods/OpenXcom3D" || exit 1
cp -R "$CONTENTS/Resources/mods/OpenXcom3D/." "$PROFILE/mods/OpenXcom3D/" || exit 1
[ -f "$PROFILE/options.cfg" ] || cp "$CONTENTS/Resources/options.cfg" "$PROFILE/options.cfg" || exit 1

# Is this an original game's data folder? (Both games have these folders, in either case.)
is_game() {
	[ -d "$1" ] || return 1
	for part in GEODATA GEOGRAPH MAPS UFOGRAPH; do
		ls "$1" 2>/dev/null | grep -qix "$part" || return 1
	done
}

# The Steam libraries: Steam's own folder and the other ones it lists (another disk).
steam_libraries() {
	steam="$HOME/Library/Application Support/Steam"
	[ -d "$steam/steamapps" ] || return
	echo "$steam"
	sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$steam/steamapps/libraryfolders.vdf" 2>/dev/null
}

# A game's data folder anywhere inside a folder (an app made for macOS keeps the DOS game
# inside itself, a few folders down): the first folder in it that is one, if any.
data_inside() {
	[ -d "$1" ] || return
	find "$1" -maxdepth 7 -type d -iname GEODATA 2>/dev/null | while read -r found; do
		if is_game "$(dirname "$found")"; then dirname "$found"; break; fi
	done
}

# Links one game's data into the profile unless it's there (the profile's own UFO or TFTD folder
# comes first, as always): the game's name (UFO or TFTD), its folder in a Steam library, and a
# word in the name of its macOS app (GOG's, say). A link left pointing nowhere (the data moved) is
# replaced. Plain OpenXcom keeps the games in ~/Library/Application Support/OpenXcom (its data
# folder, or data/ in it in older versions): a player of it finds them there.
link_game() {
	is_game "$PROFILE/$1" && return
	[ -L "$PROFILE/$1" ] && rm "$PROFILE/$1"
	[ -e "$PROFILE/$1" ] && return
	{
		echo "$NEXT_TO/$1"; echo "$HOME/$1"
		echo "$HOME/Library/Application Support/OpenXcom/$1"; echo "$HOME/Library/Application Support/OpenXcom/data/$1"
		steam_libraries | while read -r library; do
			echo "$library/steamapps/common/$2"
			data_inside "$library/steamapps/common/$(dirname "$2")"
		done
		for apps in /Applications "$HOME/Applications"; do
			for app in "$apps"/*"$3"*.app; do data_inside "$app"; done
		done
	} | while read -r folder; do
		if is_game "$folder"; then
			ln -sfn "$folder" "$PROFILE/$1" && echo "OpenXcom3D: using the $1 data in $folder"
			break
		fi
	done
}
link_game UFO "XCom UFO Defense/XCOM" "UFO"
link_game TFTD "X-COM Terror from the Deep/TFD" "Terror"

# Read a simple top-level metadata scalar without needing Python or a YAML installation.
# Mod IDs are validated below before they are used in a path or an options entry.
metadata_value() {
	awk -v key="$2" '
		$0 ~ "^" key ":[[:space:]]*" {
			sub(/^[^:]*:[[:space:]]*/, ""); sub(/[[:space:]]+#.*$/, ""); sub(/[[:space:]\r]*$/, "")
			if ($0 ~ /^".*"$/ || $0 ~ /^\047.*\047$/) $0 = substr($0, 2, length($0)-2)
			print; exit
		}' "$1"
}

# The Base game dropdown is built from the profile. Discover both UFO campaigns
# beside the app on the first launch, but only select the one the player asked for.
# Prefer existing profile installations, even when their folder names differ.
discover_mods() {
	found=" "
	plain="$HOME/Library/Application Support/OpenXcom/mods"
	have_ufo=false
	if is_game "$PROFILE/UFO"; then have_ufo=true; fi
	[ "$have_ufo" = true ] || [ "$GAME" = twots ] || return 0
	set -- "$PROFILE/mods"/* "$NEXT_TO/mods"/* "$NEXT_TO/user/mods"/*
	# Only search the separate OpenXcom installation for an explicit request.
	case "$GAME" in xcom-files|xpiratez|twots) set -- "$@" "$plain"/* ;; esac
	for folder do
		[ -f "$folder/metadata.yml" ] || continue
		id=$(metadata_value "$folder/metadata.yml" id)
		[ -n "$id" ] || id=$(basename "$folder")
		case "$id" in *[!A-Za-z0-9_-]*|'') continue ;; esac
		key=$(printf '%s' "$id" | tr '[:upper:]' '[:lower:]' | tr -d '_-')
		case "$key" in
			xcomfiles) campaign=xcom-files ;;
			piratez|xpiratez) campaign=xpiratez ;;
			twots) campaign=twots ;;
			*) continue ;;
		esac
		case "$found" in *" $campaign "*) continue ;; esac
		if [ "$campaign" != "$GAME" ]; then
			case "$folder" in "$plain"/*) continue ;; esac
			[ "$campaign" != twots ] && [ "$have_ufo" = true ] || continue
		fi
		is_master=$(metadata_value "$folder/metadata.yml" isMaster | tr '[:upper:]' '[:lower:]')
		if [ "$campaign" = twots ]; then
			[ "$id" = TWoTS ] && [ "$is_master" != true ] && [ "$(metadata_value "$folder/metadata.yml" master)" = xcom2 ] || continue
		else
			[ "$is_master" = true ] || continue
		fi
		case "$folder" in "$PROFILE/mods/"*) ;;
			*)
				target="$PROFILE/mods/$id"
				if [ -L "$target" ] && [ ! -e "$target" ]; then rm "$target" || continue; fi
				if [ -e "$target" ] || [ -L "$target" ]; then continue; fi
				ln -s "$folder" "$target" || continue
				;;
		esac
		found="$found$campaign "
		[ "$campaign" = "$GAME" ] || continue
		if [ "$GAME" = twots ]; then MASTER=xcom2; else MASTER="$id"; fi
	done
}

MASTER=""
discover_mods
if [ -n "$GAME" ]; then
	case "$GAME" in
		ufo) MASTER=xcom1; title="X-COM: UFO Defense"; data=UFO ;;
		tftd) MASTER=xcom2; title="Terror From The Deep"; data=TFTD ;;
		twots) title="The World of (Terrifying) Silence"; data=TFTD ;;
		xcom-files) title="The X-Com Files"; data=UFO ;;
		xpiratez) title="X-Piratez"; data=UFO ;;
	esac
	if ! is_game "$PROFILE/$data"; then
		tell "$title needs the original $data game data. Put its folder (containing GEODATA, GEOGRAPH, MAPS and UFOGRAPH) next to OpenXcom3D.app as $data, or in $PROFILE/$data."
		exit 1
	fi
	if [ -z "$MASTER" ]; then
		tell "$title is not installed. Put its extracted mod folder (containing metadata.yml) inside the mods folder next to OpenXcom3D.app, or in $PROFILE/mods. For X-Piratez, this is the Piratez folder inside its download's user/mods folder. Then run this launcher again."
		exit 1
	fi
	# OXCE applies -master only to mods already listed in options.cfg. Register a newly
	# installed master before its first launch, keeping every existing option and mod entry.
	if [ "$GAME" = twots ]; then
		# The engine registers the expansion in its private configuration.
		set -- -twots true "$@"
	elif ! awk -v wanted="$MASTER" '
		/^mods:[[:space:]]*(#.*)?$/ { inMods=1; next }
		/^[^[:space:]#-]/ { inMods=0 }
		inMods {
			line=$0; sub(/^[[:space:]]*(-[[:space:]]*)?id:[[:space:]]*/, "", line)
			if (line == $0) next
			sub(/[[:space:]]+#.*$/, "", line); sub(/[[:space:]\r]*$/, "", line)
			if (line ~ /^".*"$/ || line ~ /^\047.*\047$/) line=substr(line,2,length(line)-2)
			if (line == wanted) found=1
		}
		END { exit !found }' "$PROFILE/options.cfg"; then
		temporary=$(mktemp "$PROFILE/options.cfg.launch.XXXXXX") || exit 1
		if ! awk -v wanted="$MASTER" '
			{ line[NR]=$0 }
			/^mods:[[:space:]]*(#.*)?$/ { start=NR }
			END {
				if (!start) exit 1
				indent="  "
				for (i=start+1; i<=NR; i++) {
					if (line[i] ~ /^[[:space:]]*-/) { indent=line[i]; sub(/-.*/, "", indent); break }
					if (line[i] ~ /^[^[:space:]#]/) break
				}
				for (i=1; i<=NR; i++) {
					print line[i]
					if (i == start) print indent "- active: true\n" indent "  id: " wanted
				}
			}
			' "$PROFILE/options.cfg" > "$temporary"; then
			rm -f "$temporary"
			tell "Could not register $title in options.cfg. Choose it once in the game Mods menu, then run this launcher again. Your options have not been changed."
			exit 1
		fi
		if [ ! -e "$PROFILE/options.cfg.before-game-launch" ]; then
			cp -p "$PROFILE/options.cfg" "$PROFILE/options.cfg.before-game-launch" || { rm -f "$temporary"; exit 1; }
		fi
		mv "$temporary" "$PROFILE/options.cfg" || exit 1
	fi
	set -- -master "$MASTER" "$@"
fi
if ! is_game "$PROFILE/UFO" && ! is_game "$PROFILE/TFTD"; then
	tell "OpenXcom3D needs the data of the original game: X-COM: UFO Defense (UFO: Enemy Unknown) and/or X-COM: Terror From The Deep.

Copy the game's folder (the one with GEODATA, GEOGRAPH, MAPS and UFOGRAPH in it) to
  $PROFILE/UFO   (or TFTD)
or put it next to OpenXcom3D.app as UFO (or TFTD), and start OpenXcom3D again."
	exit 1
fi

# A profile the game hasn't written yet (only the starting options): switch on the game that's
# there (UFO if both).
if [ "$GAME" != twots ] && [ "$(wc -l < "$PROFILE/options.cfg")" -lt 25 ] && ! is_game "$PROFILE/UFO"; then
	awk '{ line[NR] = $0 } /id: xcom1$/ { sub(/true/, "false", line[NR-1]) } /id: xcom2$/ { sub(/false/, "true", line[NR-1]) }
		END { for (i = 1; i <= NR; i++) print line[i] }' "$PROFILE/options.cfg" > "$PROFILE/options.cfg.new" &&
		mv "$PROFILE/options.cfg.new" "$PROFILE/options.cfg"
fi

exec "$CONTENTS/MacOS/openxcom" -data "$CONTENTS/Resources/data/" -user "$PROFILE/" -cfg "$PROFILE/" "$@"
