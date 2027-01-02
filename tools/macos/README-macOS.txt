OpenXcom3D for macOS (macOS 11 and newer, Apple silicon and Intel)

OpenXcom Extended with a first-person 3D battlescape. It needs the original game's data:
X-COM: UFO Defense (UFO: Enemy Unknown) and/or X-COM: Terror From The Deep.

Universal releases support Apple silicon and Intel. Local optimized builds identify their
architecture and CPU target in BUILD-INFO.json and the accompanying build README.
Reports of how it runs are welcome (see the address at the bottom).

Before you unpack or update
  Extract the whole ZIP into a new, empty folder. Never merge it with an existing
  OpenXcom, OXCE, OpenXcom3D or mod installation such as X-Piratez.
  Back up ~/Library/Application Support/OpenXcom3D before updating. The new app
  reuses that profile. Leave saves, settings and mods in place. Keep any
  game data or mods that the profile links to beside the old app.
  Check Options > Folders for paths and Mods > Open for your mods folder.
  For a new profile, transfer campaign saves (.sav), autosaves and quicksaves
  (.asav) and matching third-party mods. Keep any newer saves at the destination.
  The app loads its own OpenXcom3D files before profile mods. It leaves old
  copies in your profile alone. Test a copy of your save before removing the old app.

Five game launchers
  The Play-*.command scripts next to the app select UFO, TFTD, TWoTS, The X-Com Files or X-Piratez.
  See START-HERE.txt for installation and mod discovery. Keep the package together.
  Opening the app directly uses the regular profile.

Opening it the first time
  The app is signed ad hoc, not by Apple, so macOS stops it the first time ("can't be
  opened", or "Apple could not verify ..."). Either:
  - open it once, then go to System Settings > Privacy & Security and click "Open Anyway"
    next to OpenXcom3D; or
  - in Terminal:  xattr -dr com.apple.quarantine /path/to/OpenXcom3D.app
  After that it opens with a double-click like any other app.

The game's data
  The first time, it looks for the games in your Steam library and in apps named after
  them in Applications (GOG's), and links them into its profile (it changes nothing
  there). Otherwise copy the game's folder (the one with GEODATA, GEOGRAPH, MAPS and
  UFOGRAPH in it) to
    ~/Library/Application Support/OpenXcom3D/UFO   (or TFTD)
  or put it next to OpenXcom3D.app, named UFO (or TFTD). The app says so if it finds none.

In battle press F8 (or click the 3D button at the top left) for the first-person view. Every
key and setting is in OpenXcom3D_manual.md (a text file: any editor or browser shows it).

Your saves, the options and the log (openxcom.log) are in
  ~/Library/Application Support/OpenXcom3D
After a restart, see openxcom.previous.log and the three most recent
openxcom-crash-*.log reports for interrupted sessions. Check for personal
paths before sharing a report.
Source, news and reports: https://github.com/b0realis/OpenXcom3D
