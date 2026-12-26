#!/usr/bin/env python3
# ==============================================================================================
#  OpenXcom3D: a first-person 3D battlescape for OpenXcom Extended
# ==============================================================================================
#
#  Our philosophy
#
#  - Faithful first. The 3D view should feel as if it had shipped with UFO: Enemy Unknown on
#    the day the game came out.
#  - Another camera on the same battle. The original rules decide everything: time units,
#    energy, accuracy, line of fire, reaction fire, doors and morale. The 3D view only shows
#    what the game does.
#  - Only the original assets: the game's own maps, voxel shapes, sprites, palette and sounds.
#  - Every addition is a setting. Jumping, night vision as gear, falling, FPS-style shooting
#    and dual wield can all be switched off.
#  - Light on the engine. Our code lives in its own folder, the core only gets small hooks, and
#    without the OpenXcom3D mod nothing changes.
#  - Runs anywhere: a software renderer on the CPU, no graphics card needed.
#  - Written for people: descriptive names, and a comment for every function and every block.
#
#  Date: 2026-10-19
#
#  We wish everyone all the best and all health!
# ==============================================================================================
"""
OpenXcom3D installer (Linux).

OpenXcom3D is OpenXcom Extended (OXCE) with a first-person 3D battlescape add-on and its
data mod. This script installs it with your own copy of the original games' data:

  python3 install.py                       install the prebuilt release (asks where things are)
  python3 install.py --ufo ~/UFO --tftd ~/TFTD --target ~/Games/OpenXcom3D --yes
  python3 install.py --from-source         clone OXCE at the exact base commit, apply the
                                           OpenXcom3D patch, build it, then install
  python3 install.py --check               check the build tools and libraries only

The original game folders (UFO: Enemy Unknown / X-COM: UFO Defense, and Terror From The
Deep) are never modified: the installed profile only links to them.

  python3 install.py --portable            everything in one folder (default ~/Games/OpenXcom3D): the game, its
                                           profile (options, saves, mods, log), the source build; nothing elsewhere
  python3 install.py --uninstall           remove the game, its launcher, menu entry and cache
                                           (keeps the options, saves and logs; --purge removes them too;
                                           with --portable, the portable folder's)

It follows the XDG Base Directory specification (https://specifications.freedesktop.org/basedir/latest/):

  $XDG_DATA_HOME/openxcom3d/         the game (--target puts it elsewhere): bin/openxcom, lib/ (the SDL
                                     libraries the prebuilt release comes with), data/ (the engine's own),
                                     defaults/ (the mod and starting options), play.sh; and the profile:
                                     saves, mods (the OpenXcom3D mod), links to the original games
  $XDG_CONFIG_HOME/openxcom3d/       options.cfg
  $XDG_STATE_HOME/openxcom3d/        openxcom.log
  $XDG_CACHE_HOME/openxcom3d/build/  the source build (--from-source); it can be deleted
  ~/.local/bin/openxcom3d            starts the game
  $XDG_DATA_HOME/applications/       the menu entry (--desktop), its icon in $XDG_DATA_HOME/icons/

(each variable unset, empty or not an absolute path: ~/.local/share, ~/.config, ~/.local/state, ~/.cache).
Installing again replaces the game, updates its mod (files you added to it stay) and keeps the options, saves and links. A profile from an older
version is taken over on the first start: the AppImage's (already here) has its options copied to the config folder,
an older install's (~/Games/OpenXcom3D/user, or the folder its menu entry started) is copied over, and the games its profile links
are the ones installed with; the old one is left as it was. The release unpacked and started in its folder keeps everything there instead (user/).

The prebuilt release needs nothing installed: only glibc 2.34 or newer (2021 on) and the
system's own display, sound and OpenGL, which every desktop and the Steam Deck have.
"""

import argparse
import multiprocessing
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# ---- What is installed, and what it is built from ----

def mod_version(default="1.21"):
    """Prefer the packaged version even if an old profile contains another copy."""
    for folder in ["data/standard/OpenXcom3D", "mod/OpenXcom3D", "OpenXcom/mod/OpenXcom3D",
                   "defaults/mods/OpenXcom3D", "user/mods/OpenXcom3D"]:
        metadata = Path(__file__).resolve().parent / folder / "metadata.yml"
        if metadata.is_file():
            for line in metadata.read_text(errors="replace").splitlines():
                if line.startswith("version:"):
                    return line.split(":", 1)[1].strip().strip('"')
    return default


VERSION = mod_version()
# OpenXcom3D is a patch on one exact commit of OpenXcom Extended (OXCE).
BASE_REPO = "https://github.com/MeridianOXC/OpenXcom.git"
BASE_BRANCH = "oxce-plus"
BASE_COMMIT = "f0134ef8065799c7723953d64b565f7832bfd782"
BASE_VERSION = "OpenXcom Extended 8.7.1 (v2026-09-19)"
PATCH_NAME = "openxcom3d.patch"
RELEASE_NAME = "OpenXcom3D-%s-linux-x86_64" % VERSION

# The folder this script is in (a release, or a copy of the repository).
HERE = Path(__file__).resolve().parent


def xdg_home(variable, default):
    """An XDG base directory: the variable's value if it is an absolute path, else the default under the home folder
    (unset, empty or relative, the specification says to ignore it)."""
    value = os.environ.get(variable, "")
    return Path(value) if value.startswith("/") else Path.home() / default


DATA_HOME = xdg_home("XDG_DATA_HOME", ".local/share")
CONFIG_HOME = xdg_home("XDG_CONFIG_HOME", ".config")
STATE_HOME = xdg_home("XDG_STATE_HOME", ".local/state")
CACHE_HOME = xdg_home("XDG_CACHE_HOME", ".cache")
LOCAL_BIN = Path.home() / ".local" / "bin"   # (the specification's place for a user's programs; it has no variable)
GAME_HOME = DATA_HOME / "openxcom3d"           # the game, by default, and its profile (saves, mods, links to the games)
MARKER = ".openxcom3d-installed"               # in an install folder: what install.py put there (see uninstall)
# What an install folder holds of the game (replaced by an install, removed by --uninstall); the profile is elsewhere.
GAME_PARTS = ["bin", "lib", "data", "defaults", "source", "play.sh", "play-deck.sh", "play-twots.sh", "install.py", "README.md", "OpenXcom3D_manual.md", "openxcom3d.png", MARKER]
PORTABLE_HOME = Path.home() / "Games" / "OpenXcom3D"  # a portable install's folder, by default (everything in it)

# ---- What building from source needs ----

# Debian / Ubuntu packages for the build tools and libraries, and the libraries pkg-config checks.
APT_PACKAGES = ["git", "cmake", "g++", "make", "pkg-config", "libsdl1.2-dev", "libsdl-mixer1.2-dev",
                "libsdl-image1.2-dev", "libsdl-gfx1.2-dev", "zlib1g-dev", "libglu1-mesa-dev"]
PKGCONFIG_LIBS = ["sdl", "SDL_mixer", "SDL_image", "SDL_gfx", "zlib", "gl"]

# How to get what the game needs, per family of Linux systems (told apart by /etc/os-release):
# to run the prebuilt game (it comes with its SDL libraries: only OpenGL could be missing, on a
# system without graphics drivers), and to build it from source.
FAMILY_NAMES = {"debian": "Debian, Ubuntu, Mint", "arch": "Arch, Manjaro", "fedora": "Fedora"}
RUN_PACKAGES = {
    "debian": "sudo apt install libgl1",
    "arch": "sudo pacman -S libglvnd",
    "fedora": "sudo dnf install libglvnd-glx",
}
BUILD_PACKAGES = {
    "debian": "sudo apt install " + " ".join(APT_PACKAGES),
    "arch": "sudo pacman -S --needed base-devel git cmake sdl12-compat sdl_image sdl_mixer sdl_gfx glu zlib",
    "fedora": "sudo dnf install git cmake gcc-c++ make pkgconf sdl12-compat-devel SDL_image-devel "
              "SDL_mixer-devel SDL_gfx-devel zlib-devel mesa-libGLU-devel",
}

# ---- Files written into the installation ----

# A fresh profile's options: the games found switched on (UFO first if both), the OpenXcom3D mod
# on, and a 1280x800 window.
OPTIONS_CFG = """mods:
  - active: %(ufo)s
    id: xcom1
  - active: %(tftd)s
    id: xcom2
  - active: true
    id: OpenXcom3D
options:
  displayWidth: 1280
  displayHeight: 800
  fullscreen: false
  keepAspectRatio: true
  battlescapeScale: 4
  geoscapeScale: 4
  FPS: 60
"""

# A separate shortcut keeps Steam Input bindings and launch options easy to find.
# The common launcher handles data discovery, installed profiles and the AppImage.
DECK_SH = r"""#!/bin/sh
HERE="$(cd "$(dirname "$0")" && pwd)" || exit 1
case ${1-} in
    --desktop) exec python3 -I "$HERE/install.py" --deck-shortcut ;;
    --handheld|--1080p|--steam-deck) ;;
    *) set -- --steam-deck "$@" ;;
esac
exec "$HERE/play.sh" "$@"
"""

# TWoTS shares the original game data and mods. The engine isolates its
# saves and settings. Pass the Deck selector first for Steam Input.
TWOTS_SH = r"""#!/bin/sh
HERE="$(cd "$(dirname "$0")" && pwd)" || exit 1
case ${1-} in
    --handheld|--1080p|--steam-deck) mode=$1; shift; exec "$HERE/play.sh" "$mode" --twots "$@" ;;
esac
if [ "${SteamDeck:-}" = 1 ] || grep -qs '^ID=steamos' /etc/os-release; then
    exec "$HERE/play-deck.sh" --twots "$@"
fi
exec "$HERE/play.sh" --twots "$@"
"""

# The starter script: runs the game with this installation's data and profile, after saying
# plainly what the system lacks, if anything (the release's play.sh is this one too).
PLAY_SH = r"""#!/bin/sh
# Starts OpenXcom3D. Unpacked from the release, it plays with the data and the profile in its
# folder (user/); installed (install.py) or as the AppImage, with the profile in the XDG places
# (see below). The first time, it links the
# original games' data into the profile: a UFO or TFTD folder in this folder, next to it or in
# the home folder, or X-COM: UFO Defense and Terror From The Deep from a Steam library.
# Extra arguments are passed on, e.g.  ./play.sh -load mysave.sav
# A NAME=value argument sets the environment, e.g.  ./play.sh AMD_DEBUG=usellvm
HERE="$(cd "$(dirname "$0")" && pwd)"

# Says something the player must know: on the terminal, and in a window when there's none
# (started from a menu, a file manager or Steam).
tell() {
	echo "$1"
	[ -t 1 ] && return
	zenity --error --no-wrap --title=OpenXcom3D --text="$1" 2>/dev/null ||
		kdialog --title OpenXcom3D --error "$1" 2>/dev/null || xmessage -center "$1" 2>/dev/null
}

# The installer writes 1 here: an installed game plays with the XDG profile (see below).
INSTALLED=0
# And here the profile of an older install it found by its menu entry, in a folder of the player's choosing (see below).
OLDER=""

# The XDG base directories (https://specifications.freedesktop.org/basedir/latest/): a variable set to an absolute
# path, else its default (unset, empty or relative, it is ignored).
xdg() { case "$1" in /*) echo "$1" ;; *) echo "$HOME/$2" ;; esac; }
DATA_HOME=$(xdg "$XDG_DATA_HOME" .local/share)
CONFIG_HOME=$(xdg "$XDG_CONFIG_HOME" .config)
STATE_HOME=$(xdg "$XDG_STATE_HOME" .local/state)

# The profile, and where else to look for the games' data. Unpacked from the release, the game is portable: its
# options, saves and mods stay in its own user/ folder. Installed (install.py) or as the AppImage, it keeps them
# in the XDG places: the options in $XDG_CONFIG_HOME/openxcom3d, the saves, mods and links to the games in
# $XDG_DATA_HOME/openxcom3d (where the game started by hand keeps them too), the log in $XDG_STATE_HOME/openxcom3d.
if [ -n "$APPIMAGE" ] && [ -n "$APPDIR" ]; then
	HERE="$APPDIR"
	STARTERS="$APPDIR/user"
	NEXT_TO="$(dirname "$APPIMAGE")"
elif [ "$INSTALLED" = 1 ]; then
	STARTERS="$HERE/defaults"
	NEXT_TO="$(dirname "$HERE")"
else
	STARTERS=""
	NEXT_TO="$(dirname "$HERE")"
fi
if [ -n "$STARTERS" ]; then
	PROFILE="$DATA_HOME/openxcom3d"
	CONFIG="$CONFIG_HOME/openxcom3d"
	LOGS="$STATE_HOME/openxcom3d"
	(umask 077 && mkdir -p "$PROFILE/mods" "$CONFIG" "$LOGS")
	# The first start of this version: the options of a profile from before go to the config folder (the AppImage's,
	# already in $XDG_DATA_HOME/openxcom3d, keeps the rest there); an installed game's (its folder's user/, an older
	# install's in the folder its menu entry started, the old default install's ~/Games/OpenXcom3D/user) is copied
	# over once, the options and the rest apart (the player's own mods too). The old one is left as it was.
	if [ ! -f "$CONFIG/options.cfg" ]; then
		if [ -f "$PROFILE/options.cfg" ]; then
			cp "$PROFILE/options.cfg" "$CONFIG/options.cfg"
			echo "OpenXcom3D: your options are now in $CONFIG"
		else
			for old in "$HERE/user" ${OLDER:+"$OLDER"} "$HOME/Games/OpenXcom3D/user"; do
				[ -f "$old/options.cfg" ] || continue
				cp "$old/options.cfg" "$CONFIG/options.cfg"
				for entry in "$old"/* "$old"/.[!.]*; do
					[ -e "$entry" ] || [ -L "$entry" ] || continue
					name=$(basename "$entry")
					case $name in options.cfg|openxcom.log|openxcom.previous.log|openxcom-crash-*.log) continue ;; esac
					if [ "$name" = mods ]; then
						# (the player's own mods, and what they put in OpenXcom3D's: its own files come new below)
						for mod in "$entry"/*; do
							[ -e "$mod" ] && [ ! -e "$PROFILE/mods/$(basename "$mod")" ] && cp -a "$mod" "$PROFILE/mods/"
						done
						continue
					fi
					[ -e "$PROFILE/$name" ] || [ -L "$PROFILE/$name" ] || cp -a "$entry" "$PROFILE/$name"
				done
				echo "OpenXcom3D: copied your profile from $old (left there as it was)"
				break
			done
		fi
	fi
	# The mod that goes with this game, every time: its files copied over the folder's, so what a player put in it stays,
	# as it always has (no file of the mod has ever been dropped: one that is must be deleted here by its name); the
	# starting options the first time.
	mkdir -p "$PROFILE/mods/OpenXcom3D"
	cp -R "$STARTERS/mods/OpenXcom3D/." "$PROFILE/mods/OpenXcom3D/"
	[ -f "$CONFIG/options.cfg" ] || cp "$STARTERS/options.cfg" "$CONFIG/options.cfg"
	export OPENXCOM3D_LOG_FOLDER="$LOGS/"
else
	PROFILE="$HERE/user"
	CONFIG="$HERE/user"
fi

# What this system lacks to start the game, if anything (it comes with its SDL libraries).
missing=$(ldd "$HERE/bin/openxcom" 2>&1 | grep "not found" | sed 's/^[[:space:]]*//')
if [ -n "$missing" ]; then
	if echo "$missing" | grep -q GLIBC_; then
		tell "OpenXcom3D can't start: this system's C library is older than glibc 2.34 (2021).
Build the game here instead:  python3 install.py --from-source
($missing)"
	else
		tell "OpenXcom3D can't start: this system lacks
$missing
That's the OpenGL library, which comes with the graphics drivers:
  Debian, Ubuntu, Mint:  sudo apt install libgl1
  Arch, Manjaro:         sudo pacman -S libglvnd
  Fedora:                sudo dnf install libglvnd-glx"
	fi
	exit 1
fi

# Is this an original game's data folder? (Both games have these folders, in either case.)
is_game() {
	[ -d "$1" ] || return 1
	for part in GEODATA GEOGRAPH MAPS UFOGRAPH; do
		ls "$1" 2>/dev/null | grep -qix "$part" || return 1
	done
}

# The Steam libraries: Steam's own folder (installed natively, as a Flatpak or as a Snap) and
# the other ones it lists (another disk, the Steam Deck's SD card).
steam_libraries() {
	for steam in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.steam/debian-installation" \
		"$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam" "$HOME/snap/steam/common/.local/share/Steam"; do
		[ -d "$steam/steamapps" ] || continue
		echo "$steam"
		sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' "$steam/steamapps/libraryfolders.vdf" 2>/dev/null
	done
}

# Links one game's data into the profile unless it's there: the game's name (UFO or TFTD) and
# its folder in a Steam library. A link left pointing nowhere (the data moved) is replaced. An
# older version unpacked next to this one (OpenXcom3D-1.17-linux-x86_64, say) lends its data too:
# what its profile links to, or the folder a player copied into it, linked as the real folder.
link_game() {
	[ -e "$PROFILE/$1" ] && return
	{
		echo "$HERE/$1"; echo "$NEXT_TO/$1"; echo "$HOME/$1"
		for older in "$NEXT_TO"/OpenXcom3D*/user/"$1"; do
			[ "$older" = "$PROFILE/$1" ] || readlink -f "$older" 2>/dev/null || echo "$older"
		done
		steam_libraries | while read -r library; do echo "$library/steamapps/common/$2"; done
	} | while read -r folder; do
		if is_game "$folder"; then
			ln -sfn "$folder" "$PROFILE/$1" && echo "OpenXcom3D: using the $1 data in $folder"
			break
		fi
	done
}
link_game UFO "XCom UFO Defense/XCOM"
link_game TFTD "X-COM Terror from the Deep/TFD"
if [ ! -e "$PROFILE/UFO" ] && [ ! -e "$PROFILE/TFTD" ]; then
	tell "OpenXcom3D needs the data of the original game: X-COM: UFO Defense (UFO: Enemy Unknown)
and/or X-COM: Terror From The Deep. Install it on Steam (it is then found by itself), or
copy the game's folder (the one with GEODATA, GEOGRAPH, MAPS and UFOGRAPH in it) to
  $PROFILE/UFO   (or TFTD)
and start OpenXcom3D again."
	exit 1
fi

# The Deck shares saves, game data and mods. Seed its own settings before
# touching even the new-profile defaults in the regular options file.
deck=""
case ${1-} in
	--steam-deck|--handheld|--1080p) deck=$1; shift ;;
esac
twots=""
if [ "${1-}" = --twots ]; then
	shift
	twots=1
	if ! is_game "$PROFILE/TFTD"; then tell "TWoTS needs the original TFTD data in $PROFILE/TFTD."; exit 1; fi
	set -- -twots true "$@"
fi
if [ -n "$deck" ]; then
	# Only consider the current primary output, never the combined desktop
	# width or modes a monitor merely advertises. Game Mode may expose just
	# one virtual screen. The explicit switches also work without xrandr.
	if [ "$deck" = --steam-deck ]; then
		deck=$(LC_ALL=C xrandr --current 2>/dev/null | awk '
			$2 == "connected" {
				geometry = ($3 == "primary" ? $4 : $3)
				if (geometry !~ /^[0-9]+x[0-9]+[+-]/) next
				if (!active || $3 == "primary") active = geometry
			}
			END {
				split(active, size, /[x+-]/)
				print (size[1]+0 >= 1920 && size[2]+0 >= 1080 ? "--1080p" : "--handheld")
			}')
	fi
	if [ "$deck" = --1080p ]; then
		width=1920; height=1080; ui=3  # 640x360 at 3x
	else
		width=1280; height=800; ui=4   # 640x400 at 2x
	fi
	export OXC3D_DECK_PROFILE=1
	# Offer the editable template without touching a player's active layout.
	template=controller_neptune_oxc3d_deck.vdf
	for steam in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
		dest="$steam/controller_base/templates"
		file="$dest/$template"
		[ -d "$dest" ] && [ -f "$HERE/steamdeck/$template" ] && [ ! -L "$file" ] || continue
		if [ ! -e "$file" ]; then
			cp -n "$HERE/steamdeck/$template" "$file" || echo "Could not install $template" >&2
		elif [ -f "$file" ] && command -v sha256sum >/dev/null 2>&1; then
			# Upgrade known factory Deck layouts, preserving custom bindings.
			case "$(sha256sum < "$file" | cut -d' ' -f1)" in
				9f6f146faaa887813811c732e911bab62f11fc61488dc7aac5d2846a0977f405|e192556a3ba4a1467c7b86fffe77b69c45cf6f68077ddadae069b7d492697be4|fa75be1eafffddfa04026031e64005530a651fa0bfb8923517bbcc09e88c79db)
					cp "$HERE/steamdeck/$template" "$file" || echo "Could not refresh $template" >&2
					;;
			esac
		fi
	done
	# Let Steam Input own the physical Deck while it presents a virtual
	# gamepad. Opening the raw HID device too can take input from Steam.
	if [ -n "${SteamAppId:-}" ]; then
		# SDL can otherwise filter out Steam's virtual pad (28de:11ff)
		# and leave a non-Steam shortcut with no mapped controller.
		export SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD="${SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD:-1}"
		export SDL_JOYSTICK_HIDAPI_STEAMDECK="${SDL_JOYSTICK_HIDAPI_STEAMDECK:-0}"
	fi
	original="$CONFIG/options.cfg"
	CONFIG="$CONFIG/steamdeck"
	if ! (umask 077 && mkdir -p "$CONFIG"); then
		tell "Cannot create the Steam Deck settings folder $CONFIG"
		exit 1
	fi
	# The engine rewrites options.cfg without comments when it saves. Until
	# then the copy still has desktop settings, even after an interrupted start.
	pending='# OpenXcom3D Deck defaults pending'
	needs_deck_defaults() {
		[ ! -f "$1/options.cfg" ] || grep -Fqx "$pending" "$1/options.cfg"
	}
	# TWoTS normally inherits a completed Deck profile in the engine. Keep
	# each first run independent if either profile is still being set up.
	seed="$CONFIG"
	if [ -n "$twots" ] && { [ -f "$CONFIG/twots/options.cfg" ] || needs_deck_defaults "$CONFIG"; }; then
		seed="$CONFIG/twots"
		mkdir -p "$seed" || exit 1
	fi
	if [ ! -f "$seed/options.cfg" ]; then
		tmp=$(mktemp "$seed/options.cfg.XXXXXX") || exit 1
		{ cat "$original" && printf '\n%s\n' "$pending"; } > "$tmp" &&
			mv "$tmp" "$seed/options.cfg" || exit 1
	fi
	if needs_deck_defaults "$seed"; then
		# First launch only. The game saves these with the Deck profile so the
		# player can change the quality, camera or controls in Options afterwards.
		set -- -battlescapeScale "$ui" -geoscapeScale "$ui" -FPS 60 -fullscreen true -borderless false -allowResize false \
			-keepAspectRatio true -nonSquarePixelRatio false -useOpenGL true \
			-useOpenGLShader Shaders/Raw.OpenGL.shader -useOpenGLSmoothing false \
			-useScaleFilter false -useHQXFilter false -useXBRZFilter false -vSyncForOpenGL false \
			-fpsRenderer 1 -fpsViewResolution 2 -fpsIsoResolution 1 -fpsIso true -fpsIsoArt 0 \
			-fpsIsoEffects true -fpsTrueColor true -fpsPixelSize 1 -fpsRenderScale 100 \
			-fpsSupersampling 0 -fpsSurfaceRelief 0 -fpsMapCamera 0 -fpsVoxelUnits false \
			-fpsSpriteUpscale 0 -fpsShadows false -fpsSoftShadows false -fpsAllLightShadows false \
			-fpsAmbientOcclusion false -fpsReflections false -fpsColoredLights false \
			-fpsLightShafts false -fpsIsoWeather false -fpsDownedIcons 1 -fpsParticles 1 \
			-fpsController true -fpsControllerProfile 0 -fpsLean 1 \
			-battleEdgeScroll 2 "$@"
	fi
	echo "OpenXcom3D Steam Deck ${width}x${height} ($CONFIG)"
	set -- -displayWidth "$width" -displayHeight "$height" "$@"
fi

# A profile the game hasn't written yet (only the starting options): switch on the game that's
# there (UFO if both), and play fullscreen on the Steam Deck.
if [ -z "$twots" ] && [ "$(wc -l < "$CONFIG/options.cfg")" -lt 25 ]; then
	if [ ! -e "$PROFILE/UFO" ]; then
		awk '{ line[NR] = $0 } /id: xcom1$/ { sub(/true/, "false", line[NR-1]) } /id: xcom2$/ { sub(/false/, "true", line[NR-1]) }
			END { for (i = 1; i <= NR; i++) print line[i] }' "$CONFIG/options.cfg" > "$CONFIG/options.cfg.new" &&
			mv "$CONFIG/options.cfg.new" "$CONFIG/options.cfg"
	fi
	if grep -qs '^ID=steamos' /etc/os-release; then
		sed 's/^  fullscreen: false/  fullscreen: true/' "$CONFIG/options.cfg" > "$CONFIG/options.cfg.new" &&
			mv "$CONFIG/options.cfg.new" "$CONFIG/options.cfg"
	fi
fi

# The arguments: the game's own options go on (-load mysave.sav, -continue); a NAME=value one sets
# the environment, as Steam's launch options "NAME=value %command%" do (without %command% Steam
# hands the text over as arguments, and the game quit on one it didn't know, without a word); any
# other the game wouldn't know is said and left out.
count=$#
value=0
unknown=""
while [ "$count" -gt 0 ]; do
	arg=$1
	shift
	count=$((count - 1))
	if [ "$value" = 1 ]; then
		set -- "$@" "$arg"
		value=0
		continue
	fi
	case $arg in
		-cont|-continue|--cont|--continue|--) set -- "$@" "$arg" ;;
		-cfg|-config|--cfg|--config)
			if [ -n "$deck" ]; then tell "Use play.sh for a custom configuration folder."; exit 1; fi
			set -- "$@" "$arg"; value=1 ;;
		-?*) set -- "$@" "$arg"; value=1 ;;
		[A-Za-z_]*=*)
			case ${arg%%=*} in
				*[!A-Za-z0-9_]*) unknown="$unknown '$arg'" ;;
				*) export "$arg"; echo "OpenXcom3D: $arg" ;;
			esac ;;
		*) unknown="$unknown '$arg'" ;;
	esac
done
if [ -n "$unknown" ]; then
	tell "OpenXcom3D starts without what it doesn't know:$unknown
(Steam's launch options: NAME=value, with or without %command%.)"
fi

exec "$HERE/bin/openxcom" -data "$HERE/data/" -user "$PROFILE/" -cfg "$CONFIG/" "$@"
"""

# A desktop menu entry (with --desktop).
DESKTOP = """[Desktop Entry]
Type=Application
Name=OpenXcom3D
Comment=X-COM with a first-person 3D battlescape (OpenXcom Extended + OpenXcom3D)
Exec=%(play)s
Path=%(dir)s
Icon=%(icon)s
Terminal=false
Categories=Game;StrategyGame;
"""


# ---- Small helpers ----

def deck_shortcut():
    """Create or refresh this release's shortcut without running an install or changing Steam."""
    play = HERE / "play-deck.sh"
    if not play.is_file() or not os.access(play, os.X_OK):
        fail("run this from an unpacked Linux release with an executable play-deck.sh")
    location = ""
    if shutil.which("xdg-user-dir"):
        location = subprocess.run(["xdg-user-dir", "DESKTOP"], stdout=subprocess.PIPE,
                                  universal_newlines=True).stdout.rstrip("\n")
    desktop = Path(location) if location.startswith("/") else Path.home() / "Desktop"
    if desktop == Path.home() or not desktop.is_dir():
        fail("no desktop folder found")
    entry = desktop / "openxcom3d-deck.desktop"
    marker = "X-OpenXcom3D-Deck=true"
    if entry.is_symlink() or (entry.exists() and marker not in entry.read_text().splitlines()):
        fail("keeping the existing shortcut at %s" % entry)
    if any(c in str(HERE) for c in "\r\n\t"):
        fail("choose a game folder without line breaks or tabs")
    # Exec has two escaping layers. Quote one executable, with no shell.
    command = re.sub(r'(["$\\`])', r'\\\1', str(play)).replace("%", "%%")
    command = command.replace("\\", "\\\\")
    folder = str(HERE).replace("\\", "\\\\")
    icon = HERE / "openxcom3d.png"
    image = folder + "/openxcom3d.png" if icon.is_file() else folder + "/data/common/openxcom.png"
    with tempfile.TemporaryDirectory(dir=desktop, prefix=".openxcom3d-") as staging:
        temp = Path(staging) / entry.name
        temp.write_text('[Desktop Entry]\nType=Application\nName=OpenXcom3D (Steam Deck)\n'
                        'Comment=Play with the Steam Deck performance profile\n'
                        'Exec="%s"\nPath=%s\nIcon=%s\nTerminal=false\nCategories=Game;StrategyGame;\n%s\n'
                        % (command, folder, image, marker), encoding="utf-8")
        temp.chmod(0o755)
        temp.replace(entry)
    say("Created %s" % entry)


def say(text=""):
    """Prints a line at once (so it shows up between the output of long commands)."""
    print(text, flush=True)


def fail(text):
    """Prints an error and stops the installer."""
    say("error: " + text)
    sys.exit(1)


def run(command, cwd=None):
    """Runs a command, showing it first; stops the installer if it fails."""
    say("  $ " + " ".join(str(part) for part in command))
    result = subprocess.run([str(part) for part in command], cwd=str(cwd) if cwd else None)
    if result.returncode != 0:
        fail("command failed (exit %d): %s" % (result.returncode, " ".join(str(part) for part in command)))


def ask(question, default=None, assume_yes=False):
    """Asks the user (Enter takes the default); with --yes, or without a terminal, takes the default."""
    if assume_yes:
        return default
    prompt = "%s [%s]: " % (question, default) if default else "%s: " % question
    try:
        answer = input(prompt).strip()
    except EOFError:
        answer = ""
    return answer or default


# ---- Finding the original games ----

def find_child(folder, name):
    """A child folder by name, ignoring case (the original data comes in either case)."""
    for child in folder.iterdir():
        if child.name.lower() == name.lower():
            return child
    return None


def looks_like_game(folder, kind):
    """Is this an original game data folder? Both games have GEODATA, GEOGRAPH, MAPS, UFOGRAPH."""
    if not folder or not folder.is_dir():
        return False
    needed = ["GEODATA", "GEOGRAPH", "MAPS", "UFOGRAPH"]
    return all(find_child(folder, name) is not None for name in needed)


def steam_libraries():
    """
    Steam's libraries, as the launcher finds them: Steam's own folder (installed natively, as a
    Flatpak or as a Snap) and the other ones it lists (another disk, the Steam Deck's SD card).
    """
    home = Path.home()
    libraries = []
    for steam in [home / ".local/share/Steam", home / ".steam/steam", home / ".steam/debian-installation",
                  home / ".var/app/com.valvesoftware.Steam/.local/share/Steam", home / "snap/steam/common/.local/share/Steam"]:
        if not (steam / "steamapps").is_dir():
            continue
        libraries.append(steam)
        try:
            listed = (steam / "steamapps" / "libraryfolders.vdf").read_text(errors="replace")
        except OSError:
            continue
        libraries += [Path(path) for path in re.findall(r'^\s*"path"\s*"(.*)"\s*$', listed, re.M)]
    return libraries


def default_jobs():
    """Compiles at once: one per processor, at most 8, and one per GB of free memory (the add-on's biggest files take
    half a GB each to compile, some of OXCE's more: too many at once and the compiler is killed)."""
    jobs = min(8, multiprocessing.cpu_count())
    try:
        with open("/proc/meminfo") as meminfo:
            for line in meminfo:
                if line.startswith("MemAvailable:"):
                    jobs = min(jobs, max(1, int(line.split()[1]) // (1024 * 1024)))
    except (OSError, ValueError):
        pass
    return jobs


def older_profiles(named=None):
    """
    The profiles OpenXcom3D was played with before, newest kinds first (those with options in them): an install of 1.17
    or older in the folder named with --target (named: its user folder; 1.17 kept the game and its profile together), at
    ~/Games/OpenXcom3D/user by default, else in the folder its menu entry starts (which this install's entry replaces),
    the release this script is in as it was played unpacked, and older versions unpacked next to it. Their links to the
    original games are the games to install with; PLAY_SH takes an older install's profile over.
    (A 1.17 install in a folder of the player's own with no menu entry can't be known but by that folder, as 1.17's
    installer took it: the release checks of 1.18 found it asking for the games again, its saves left behind.)
    """
    candidates = ([named] if named else []) + [Path.home() / "Games" / "OpenXcom3D" / "user"]
    try:
        entry = (DATA_HOME / "applications" / "openxcom3d.desktop").read_text(errors="replace")
        if "OpenXcom3D" in entry:
            candidates += [Path(line[5:].strip()) / "user" for line in entry.splitlines() if line.startswith("Path=") and line[5:].strip()]
    except OSError:
        pass
    candidates.append(HERE / "user")
    candidates += sorted(HERE.parent.glob("OpenXcom3D*/user"), reverse=True)
    found = []
    for folder in candidates:
        if (folder / "options.cfg").is_file() and all(folder.resolve() != other.resolve() for other in found):
            found.append(folder)
    return found


def find_game(given, kind, assume_yes, profile, older=()):
    """
    Works out (or asks for) the folder of one of the original games ("UFO" or "TFTD").
    Returns None to install without it.
    """
    # Where to look: the folder given on the command line, or the usual places (the game the
    # profile links already, when installing again; the games an older version's profile links,
    # see older_profiles; next to this script; Steam's libraries; the home folder).
    candidates = []
    if given:
        candidates.append(Path(given).expanduser())
    else:
        steam_folder = "XCom UFO Defense/XCOM" if kind == "UFO" else "X-COM Terror from the Deep/TFD"
        candidates += [profile / kind] + [folder / kind for folder in older] + [HERE / kind, HERE.parent / kind]
        candidates += [library / "steamapps" / "common" / steam_folder for library in steam_libraries()]
        candidates.append(Path.home() / kind)

    # The first one that holds the game's data, confirmed by the user (unless given or --yes).
    for folder in candidates:
        if looks_like_game(folder, kind):
            if given or assume_yes:
                return folder.resolve()
            answer = ask("Use %s data from %s? (y/n)" % (kind, folder), "y")
            if answer.lower().startswith("y"):
                return folder.resolve()

    # A folder given on the command line must be right; with --yes, a game not found is skipped.
    if given:
        fail("%s doesn't look like the %s data folder (it needs GEODATA, GEOGRAPH, MAPS, UFOGRAPH)" % (given, kind))
    if assume_yes:
        return None

    # Otherwise ask until we get a good folder, or nothing (skip this game).
    while True:
        answer = ask("Folder with the original %s data (empty to skip)" % kind, "")
        if not answer:
            return None
        folder = Path(answer).expanduser()
        if looks_like_game(folder, kind):
            return folder.resolve()
        say("  that folder has no GEODATA/GEOGRAPH/MAPS/UFOGRAPH; try again")


def distro_family():
    """This system's family of Linux systems (debian, arch or fedora), or None if it's another."""
    try:
        with open("/etc/os-release") as release:
            fields = dict(line.rstrip("\n").split("=", 1) for line in release if "=" in line)
    except OSError:
        return None
    names = (fields.get("ID", "") + " " + fields.get("ID_LIKE", "")).replace('"', "").split()
    for family, members in [("debian", ["debian", "ubuntu"]), ("arch", ["arch"]), ("fedora", ["fedora", "rhel", "centos"])]:
        if any(name in members for name in names):
            return family
    return None


def show_packages(commands):
    """Says how to install what's missing: this system's command, or every family's."""
    family = distro_family()
    if family:
        say("  " + commands[family])
    else:
        for family, command in commands.items():
            say("  %-22s %s" % (FAMILY_NAMES[family] + ":", command))


# ---- Getting the game: built from source, or the prebuilt release ----

def check_runtime(binary):
    """
    Checks that this system can run the prebuilt game, and says what's missing and how to get
    it. Returns True if nothing is missing. (It comes with its SDL libraries in lib/: only an old
    glibc or a missing OpenGL library can stop it.)
    """
    problems = []
    old_glibc = False
    # The libraries the game asks for when it starts (ldd says which aren't there).
    result = subprocess.run(["ldd", str(binary)], capture_output=True, text=True)
    for line in (result.stdout + result.stderr).splitlines():
        if "not found" in line:
            problems.append(line.strip())
            old_glibc = old_glibc or "GLIBC_" in line
    if not problems:
        return True
    say("  this system lacks what the game needs to run:")
    for problem in problems:
        say("    " + problem)
    if old_glibc:
        say("  its C library is older than glibc 2.34: build the game here instead, with --from-source")
    else:
        say("  that's the OpenGL library (it comes with the graphics drivers); install it with:")
        show_packages(RUN_PACKAGES)
    return False


def check_tools():
    """Reports what's missing to build from source; returns True if everything is there."""
    all_present = True
    # The programs.
    for tool in ["git", "cmake", "make", "c++", "pkg-config"]:
        if not shutil.which(tool):
            say("  missing: %s" % tool)
            all_present = False
    # The libraries (as far as pkg-config can tell).
    if shutil.which("pkg-config"):
        for library in PKGCONFIG_LIBS:
            if subprocess.run(["pkg-config", "--exists", library]).returncode != 0:
                say("  missing library: %s" % library)
                all_present = False
    # How to get what's missing.
    if not all_present:
        say("\nInstall them with:")
        show_packages(BUILD_PACKAGES)
    else:
        say("  build tools and libraries: all present")
    return all_present


def build_from_source(workdir, repo, jobs):
    """
    Clones OXCE at the base commit, applies the OpenXcom3D patch and builds it.
    Returns the folder with the built game (and its data), and the OpenXcom3D mod folder.
    """
    patch = HERE / PATCH_NAME
    if not patch.is_file():
        fail("%s not found next to this script" % PATCH_NAME)
    if not check_tools():
        fail("install the missing build tools first")

    # The source at exactly the base commit (a clone made earlier is reused).
    source = workdir / "OpenXcom"
    workdir.mkdir(parents=True, exist_ok=True)
    if not source.exists():
        run(["git", "clone", "--branch", BASE_BRANCH, repo, source])
    run(["git", "-C", source, "fetch", "--quiet", "origin", BASE_COMMIT])
    # (exactly the base commit, whatever an earlier run left in this clone: an older version's patch, its added files;
    # they made the new patch fail to apply, "CMakeLists.txt: patch does not apply", "... already exists in working
    # directory". The build folder stays, so a rebuild only compiles what changed.)
    run(["git", "-C", source, "checkout", "--quiet", "--force", "--detach", BASE_COMMIT])
    run(["git", "-C", source, "reset", "--quiet", "--hard", BASE_COMMIT])
    run(["git", "-C", source, "clean", "-fdq", "-e", "/build/"])

    # The patch on top.
    if subprocess.run(["git", "-C", str(source), "apply", "--check", str(patch)]).returncode != 0:
        fail("the patch doesn't apply to %s at %s" % (source, BASE_COMMIT))
    run(["git", "-C", source, "apply", patch])

    # A release build.
    build = source / "build"
    run(["cmake", "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DDEV_BUILD=OFF", "-DBUILD_PACKAGE=OFF"])
    run(["cmake", "--build", build, "--", "-j%d" % jobs])
    return build / "bin", source / "mod" / "OpenXcom3D"


def find_release():
    """
    The prebuilt files: this folder if it is a release, else the release folder next to it.
    Returns the folders of the game, its data and the OpenXcom3D mod, or None if there's none
    (the game's libraries are in lib/ next to bin/).
    """
    for folder in [HERE, HERE / "release" / RELEASE_NAME]:
        if (folder / "bin" / "openxcom").is_file() and (folder / "data" / "standard").is_dir():
            mod = folder / "data" / "standard" / "OpenXcom3D"
            if not mod.is_dir():  # releases through 1.20
                mod = folder / "user" / "mods" / "OpenXcom3D"
            if mod.is_dir():
                return folder / "bin", folder / "data", mod
    return None


# ---- Installing ----

def remove(path):
    """Removes a file, a link or a folder (a link to a folder only the link, never what it points to)."""
    if path.is_symlink() or path.is_file():
        path.unlink()
    elif path.is_dir():
        shutil.rmtree(path)


def install(target, binary_dir, data_dir, mod_dir, ufo, tftd, desktop, portable=False, older=None):
    """
    Installs the game into the target (bin/, lib/, data/, defaults/, play.sh), replacing what an earlier install put
    there, and its profile's links to the original games in the XDG data place; the launcher in ~/.local/bin and, if
    asked, the menu entry. The options, saves and the player's mods stay as they are (play.sh brings the new mod and,
    the first time, the starting options or an older profile; see PLAY_SH).
    Portable: everything in the target: the profile is its user/ (options, saves, mods, links to the games, the log),
    no launcher and nothing in the XDG places (but the menu entry, if asked); play.sh plays with it as the release
    unpacked does.
    """
    # (a folder of something else is never written into: only an empty one, or one with this game in it)
    # (ours: an install, a portable one's profile kept by --uninstall, the release unpacked, the XDG data place)
    if target.is_dir() and any(entry.name != "source" for entry in target.iterdir()) and not (target / MARKER).exists() \
            and not (target / "bin" / "openxcom").exists() and not (target / "user").is_dir() and target != GAME_HOME:
        fail("%s isn't empty and holds no OpenXcom3D: choose an empty folder or the one it is installed in" % target)
    target.mkdir(parents=True, exist_ok=True)
    # The game: what an earlier install put here goes first, so nothing of an older version stays.
    for part in ["bin", "lib", "data", "defaults"]:
        remove(target / part)
    (target / "bin").mkdir()
    shutil.copy2(binary_dir / "openxcom", target / "bin" / "openxcom")
    os.chmod(target / "bin" / "openxcom", 0o755)
    if (binary_dir.parent / "lib" / "libSDL2-2.0.so.0").exists():
        shutil.copytree(binary_dir.parent / "lib", target / "lib")
    for part in ["common", "standard"]:
        data_source = data_dir / part
        if not data_source.is_dir():
            fail("missing %s" % data_source)
        shutil.copytree(data_source, target / "data" / part)

    # A portable install loads the bundled add-on before any old profile copy.
    # The desktop launcher already refreshes its shared profile from defaults.
    bundled = target / "data" / "standard" / "OpenXcom3D"
    if not bundled.is_dir():  # built from source
        shutil.copytree(mod_dir, bundled)
    options = OPTIONS_CFG % {"ufo": "true" if ufo or not tftd else "false", "tftd": "true" if tftd and not ufo else "false"}
    if portable:
        profile = target / "user"
        (profile / "mods").mkdir(parents=True, exist_ok=True)
        if (profile / "options.cfg").exists():
            say("  keeping the existing %s" % (profile / "options.cfg"))
        else:
            (profile / "options.cfg").write_text(options)
    else:
        (target / "defaults" / "mods").mkdir(parents=True)
        bundled.rename(target / "defaults" / "mods" / "OpenXcom3D")
        (target / "defaults" / "options.cfg").write_text(options)
        profile = GAME_HOME
        profile.mkdir(mode=0o700, parents=True, exist_ok=True)

    # The profile's links to the original games (never copies, so their folders are never written to); a real folder
    # already there is kept.
    for name, folder in [("UFO", ufo), ("TFTD", tftd)]:
        link = profile / name
        if folder is None:
            continue
        if link.is_symlink():
            link.unlink()
        elif link.exists():
            say("  keeping the existing %s (not a link)" % link)
            continue
        link.symlink_to(folder, target_is_directory=True)
        say("  linked %s -> %s" % (link, folder))

    # The starter script (installed: the XDG profile), the documentation and the logo.
    play = target / "play.sh"
    starter = PLAY_SH if portable else PLAY_SH.replace("\nINSTALLED=0\n", "\nINSTALLED=1\n", 1)
    if older and not portable and not any(sign in str(older) for sign in '"$`\\\n'):
        starter = starter.replace('\nOLDER=""\n', '\nOLDER="%s"\n' % older, 1)
        say("  an older install's profile in %s: copied over on the first start" % older)
    play.write_text(starter)
    os.chmod(play, 0o755)
    deck = target / "play-deck.sh"
    deck.write_text(DECK_SH)
    deck.chmod(0o755)
    twots = target / "play-twots.sh"
    twots.write_text(TWOTS_SH)
    twots.chmod(0o755)
    if (HERE / "steamdeck").is_dir() and (HERE / "steamdeck").resolve() != (target / "steamdeck").resolve():
        (target / "steamdeck").mkdir(exist_ok=True)
        for filename in ("controller_neptune_oxc3d_deck.vdf", "controller_neptune_openxcom3d.vdf",
                         "add_controller_layout.sh", "use_layout.py"):
            if (HERE / "steamdeck" / filename).is_file():
                shutil.copy2(HERE / "steamdeck" / filename, target / "steamdeck" / filename)
    for doc in ["README.md", "OpenXcom3D_manual.md", "install.py"]:
        if (HERE / doc).is_file() and (HERE / doc).resolve() != (target / doc).resolve():
            shutil.copy2(HERE / doc, target / doc)
    icon = target / "data" / "common" / "openxcom.png"
    for logo in [HERE / "openxcom3d.png", HERE / "docs" / "logo" / "openxcom3d_icon_256.png"]:
        if logo.is_file():
            icon = target / "openxcom3d.png"
            if logo.resolve() != icon.resolve():
                shutil.copy2(logo, icon)
            break

    # The launcher, in the specification's place for a user's programs (portable: none, nothing outside its folder).
    installed = []
    LOCAL_BIN.mkdir(parents=True, exist_ok=True) if not portable else None
    launcher = LOCAL_BIN / "openxcom3d"
    if portable:
        pass
    elif launcher.exists() and "OpenXcom3D" not in launcher.read_text(errors="replace"):
        say("  keeping %s: it isn't OpenXcom3D's" % launcher)
    else:
        launcher.write_text("#!/bin/sh\n# Starts OpenXcom3D (installed by its install.py)\nexec \"%s\" \"$@\"\n" % play)
        os.chmod(launcher, 0o755)
        installed.append(launcher)
        say("  launcher: %s" % launcher)
        if str(LOCAL_BIN) not in os.environ.get("PATH", "").split(":"):
            say("  (%s isn't on your PATH: start it as %s, or add the folder to PATH)" % (LOCAL_BIN, launcher))

    # The menu entry, and its icon in the icon theme's folder (if asked).
    if desktop:
        icons = DATA_HOME / "icons" / "hicolor" / "256x256" / "apps"
        icons.mkdir(parents=True, exist_ok=True)
        shutil.copy2(icon, icons / "openxcom3d.png")
        apps = DATA_HOME / "applications"
        apps.mkdir(parents=True, exist_ok=True)
        entry = apps / "openxcom3d.desktop"
        entry.write_text(DESKTOP % {"play": play, "dir": target, "icon": icons / "openxcom3d.png"})
        installed += [entry, icons / "openxcom3d.png"]
        say("  menu entry: %s" % entry)

    # What install.py put where (for --uninstall).
    (target / MARKER).write_text("OpenXcom3D %s%s\n%s\n" % (VERSION, " portable" if portable else "", "\n".join(str(path) for path in installed)))
    old = Path.home() / "Games" / "OpenXcom3D"
    if not portable and (old / "user" / "options.cfg").exists() and old.resolve() != target.resolve():
        say("  an older install in %s: its profile is copied over on the first start; delete it once you've played" % old)
    return play


def uninstall(target, purge, assume_yes, portable_asked=False):
    """
    Removes the game from the target (what install.py put there, by its marker), the launcher and the menu entry it
    made, and the source build's cache; with purge the profile too: options, saves, mods, logs. The original games'
    folders are never touched (the profile only links to them).
    """
    marker = target / MARKER
    portable = portable_asked or (marker.exists() and "portable" in marker.read_text(errors="replace").splitlines()[0])
    doomed = []
    if marker.exists():
        doomed += [target / part for part in GAME_PARTS if (target / part).exists() or (target / part).is_symlink()]
        for line in marker.read_text(errors="replace").splitlines()[1:]:
            path = Path(line.strip())
            if line.strip() and path.is_absolute() and (path.exists() or path.is_symlink()):
                doomed.append(path)
    else:
        say("  no OpenXcom3D installed in %s (no %s there)" % (target, MARKER))
    # (the launcher, menu entry and icon in their usual places too, whatever the last install noted: each only if it is
    # OpenXcom3D's; a portable install's only if they start this one)
    entry, icon = DATA_HOME / "applications" / "openxcom3d.desktop", DATA_HOME / "icons" / "hicolor" / "256x256" / "apps" / "openxcom3d.png"
    for path in [LOCAL_BIN / "openxcom3d", entry]:
        text = path.read_text(errors="replace") if path.is_file() else ""
        if "OpenXcom3D" in text and (not portable or str(target / "play.sh") in text) and path not in doomed:
            doomed.append(path)
    if icon.is_file() and (entry in doomed or not entry.exists()) and icon not in doomed and not portable:
        doomed.append(icon)
    for cache in [CACHE_HOME / "openxcom3d", CACHE_HOME / "openxcom3d-build"]:
        if cache.exists() and not portable:
            doomed.append(cache)
    if purge and portable:
        # (a portable install's profile: its user/, but a real UFO or TFTD folder put there by hand)
        user = target / "user"
        if user.is_dir():
            for entry_ in sorted(user.iterdir()):
                if entry_.name in ("UFO", "TFTD") and entry_.is_dir() and not entry_.is_symlink():
                    say("  keeping %s: the game's own data" % entry_)
                else:
                    doomed.append(entry_)
    elif purge:
        doomed += [folder for folder in [CONFIG_HOME / "openxcom3d", STATE_HOME / "openxcom3d"] if folder.exists()]
        # (the profile: everything in it but a real UFO or TFTD folder put there by hand, the games' own data)
        if GAME_HOME.is_dir():
            for entry in sorted(GAME_HOME.iterdir()):
                if entry.name in ("UFO", "TFTD") and entry.is_dir() and not entry.is_symlink():
                    say("  keeping %s: the game's own data" % entry)
                elif entry not in doomed:
                    doomed.append(entry)
    if not doomed:
        say("Nothing to remove.")
        return
    say("To be removed:")
    for path in doomed:
        say("  %s" % path)
    if not purge and portable:
        say("Kept: the profile (%s: options, saves, mods, log); --purge removes it too." % (target / "user"))
    elif not purge:
        say("Kept: the options (%s), saves and mods (%s) and logs (%s); --purge removes them too."
            % (CONFIG_HOME / "openxcom3d", GAME_HOME, STATE_HOME / "openxcom3d"))
    if not assume_yes and ask("Remove these? (yes/no)", "no", False).lower() not in ("y", "yes"):
        fail("nothing removed")
    for path in doomed:
        remove(path)
    for folder in [target / "user", target, GAME_HOME]:
        if folder.is_dir() and not any(folder.iterdir()):
            folder.rmdir()
    say("Removed.")


def main():
    """Reads the command line, finds the games and the game (prebuilt or built), and installs."""
    # The command line.
    parser = argparse.ArgumentParser(description="Install OpenXcom3D %s (based on %s, %s@%s)" % (VERSION, BASE_VERSION, BASE_BRANCH, BASE_COMMIT[:10]))
    parser.add_argument("--target", help="install folder (default $XDG_DATA_HOME/openxcom3d, ~/.local/share/openxcom3d without it)")
    parser.add_argument("--ufo", help="folder with the original UFO: Enemy Unknown / UFO Defense data")
    parser.add_argument("--tftd", help="folder with the original Terror From The Deep data")
    parser.add_argument("--from-source", action="store_true", help="build from the OXCE base commit plus the OpenXcom3D patch")
    parser.add_argument("--workdir", help="where to clone and build with --from-source (default $XDG_CACHE_HOME/openxcom3d/build, ~/.cache/openxcom3d/build without it); it can be deleted after the install")
    parser.add_argument("--repo", default=BASE_REPO, help="OXCE repository to clone (default %(default)s)")
    parser.add_argument("--jobs", type=int, default=default_jobs(), help="parallel build jobs (default %(default)s: one per processor and per GB of free memory, at most 8)")
    parser.add_argument("--desktop", action="store_true", help="also add a menu entry")
    parser.add_argument("--deck-shortcut", action="store_true", help="only create the Steam Deck desktop shortcut for this folder")
    parser.add_argument("--portable", action="store_true", help="everything in the install folder (default ~/Games/OpenXcom3D): the game, its profile (options, saves, mods, log) and the source build; nothing in the XDG places, no launcher")
    parser.add_argument("--check", action="store_true", help="only check the build tools and libraries (and what the prebuilt game needs)")
    parser.add_argument("--uninstall", action="store_true", help="remove the game, its launcher, menu entry and cache (keeps the options, saves and logs)")
    parser.add_argument("--purge", action="store_true", help="with --uninstall: remove the options, saves, mods and logs too")
    parser.add_argument("--yes", action="store_true", help="don't ask, use the defaults and what was given")
    args = parser.parse_args()

    if args.deck_shortcut:
        deck_shortcut()
        return
    say("OpenXcom3D %s installer" % VERSION)
    say("  base: %s, branch %s, commit %s (%s)" % (BASE_REPO, BASE_BRANCH, BASE_COMMIT, BASE_VERSION))
    if not sys.platform.startswith("linux"):
        fail("this installer is for Linux")
    if args.check:
        # The build tools, and if this is a release, what its prebuilt game needs to run.
        found = find_release()
        runnable = check_runtime(found[0] / "openxcom") if found else True
        sys.exit(0 if check_tools() and runnable else 1)
    if args.uninstall or args.purge:
        # (the installer's copy in an install takes out the install it is in)
        here = HERE if (HERE / MARKER).exists() else None
        uninstall(Path(args.target or here or (PORTABLE_HOME if args.portable else GAME_HOME)).expanduser().resolve(), args.purge, args.yes, args.portable)
        return

    # The prebuilt game next to this script (a release unpacked), unless it's built from source: looked for before
    # anything is asked.
    found = None
    if not args.from_source:
        found = find_release()
        if not found:
            fail("no prebuilt game next to this script (in the source repository, build it: python3 install.py --from-source)")

    # Where to install, and the original games (at least one; neither may contain the install
    # folder, nor sit inside it, since their folders are never written to).
    target = Path(args.target or ask("Install folder", str(PORTABLE_HOME if args.portable else GAME_HOME), args.yes)).expanduser().resolve()
    if found and target == HERE.resolve():
        fail("%s is the folder this installer runs from: unpacked, the release plays from there as it is (./play.sh). "
             "To install it, choose another folder (--target)." % target)
    profile = target / "user" if args.portable else GAME_HOME
    named = None if args.portable else target / "user"  # (a portable install's own profile is its profile, not an older one)
    older = older_profiles(named)  # (before this install's menu entry replaces an older one's)
    ufo = find_game(args.ufo, "UFO", args.yes, profile, older)
    tftd = find_game(args.tftd, "TFTD", args.yes, profile, older)
    if not ufo and not tftd:
        fail("at least one of the original games is needed (--ufo or --tftd); an older version installed in a folder of your own: "
             "name that folder with --target, and the games and the profile it has are taken over")
    for name, folder in [("UFO", ufo), ("TFTD", tftd)]:
        if folder and (folder == target or target in folder.parents or folder in target.parents):
            fail("the install folder must be outside the %s data folder (%s), which is never written to" % (name, folder))

    # The game: built from source, or the prebuilt release next to this script.
    if args.from_source:
        workdir = Path(args.workdir or (target / "source" if args.portable else CACHE_HOME / "openxcom3d" / "build")).expanduser().resolve()
        say("Building in %s (a cache: it can be deleted after the install; --workdir puts it elsewhere)" % workdir)
        binary_dir, mod_dir = build_from_source(workdir, args.repo, max(1, args.jobs))
        data_dir = binary_dir
    else:
        binary_dir, data_dir, mod_dir = found

    # Install it, and say how to start.
    say("Installing into %s" % target)
    # (an older install the launcher can't know of: one in a folder of the player's choosing, found by its menu entry)
    # (and one in the folder named with --target, the game going in beside it, wherever that folder is: its profile copied
    # over all the same)
    chosen = [folder for folder in older if folder == named or (folder.parent != HERE and folder.parent.parent != HERE.parent
              and folder != Path.home() / "Games" / "OpenXcom3D" / "user" and folder.resolve() != (target / "user").resolve())]
    play = install(target, binary_dir, data_dir, mod_dir, ufo, tftd, args.desktop, args.portable, chosen[0] if chosen else None)
    runnable = args.from_source or check_runtime(target / "bin" / "openxcom")
    say("")
    if not runnable:
        say("Installed, but install what's missing (above) before playing.")
    say("Done. Start the game with:\n  %s" % (play if args.portable else "openxcom3d   (or %s)" % play))
    say("In battle press F8 (or click the 3D button at the top left) for the first-person view.")


if __name__ == "__main__":
    main()

# Thanks mom and dad! You were the ones who exposed me to my first comp.
