OpenXcom3D - five Mac launchers

Extract the whole ZIP into a new, empty folder, even when updating.
Keep the app and these launchers together. Double-click the one you want.
  Play-UFO.command          X-COM: UFO Defense / UFO: Enemy Unknown
  Play-TFTD.command         X-COM: Terror From The Deep
  Play-TWoTS.command        The World of (Terrifying) Silence
  Play-XCom-Files.command   The X-Com Files
  Play-XPiratez.command     X-Piratez

Opening OpenXcom3D.app directly uses your regular profile.
Each launcher explicitly selects its game. Your saves remain in the existing
profile, with OXCE's separate save folder for each game/mod:
  ~/Library/Application Support/OpenXcom3D
Back up this folder before updating. Keep your existing saves and settings.
The TWoTS launcher has separate settings. Run one instance at a time.
Choose Mods > Open to find your mods. Leave the old OpenXcom3D mod behind
when transferring mods to a new profile. The app supplies its own copy.

Original game data
The package contains the engine, its libraries, OpenXcom3D and the launchers.
It does not contain the original commercial games or third-party mods.
Use your own UFO/TFTD installation. Steam and GOG locations are detected as
described in README-macOS.txt. You can also put UFO and TFTD folders beside
OpenXcom3D.app, or in the profile above. Each data folder contains GEODATA,
GEOGRAPH, MAPS and UFOGRAPH. TFTD and TWoTS need TFTD data.\nThe other launchers need UFO.

The three large mods
Use the versions matching your current campaigns. Put each extracted mod
folder, containing metadata.yml, inside this package's mods folder. For a
full X-Piratez download, take its user/mods/Piratez folder. Existing mods in
the OpenXcom3D profile are preferred; the standard OpenXcom profile is also
searched. A newly found mod is linked into the OpenXcom3D profile, without
changing the source mod. Keep it at that location after linking.

X-Piratez and The X-Com Files can be installed together. With UFO data
available, both extracted campaigns beside the app appear under Mods →
Base game from the first launch. Choose one at a time. The list below
shows compatible add-ons for the selected campaign. Each campaign keeps
its own saves. Restart the game after adding or moving a mod.

TWoTS uses TFTD as its master. Its launcher keeps saves in xcom2-twots and
settings in twots/options.cfg under the profile above. Copy matching TWoTS
saves into xcom2-twots to continue them. Infinite Gauss is optional.

Official project/download pages:
  TWoTS: https://mod.io/g/openxcom/m/the-world-of-terrifying-silence
  The X-Com Files: https://github.com/SolariusScorch/XComFiles
  X-Piratez: https://www.moddb.com/mods/x-piratez/downloads

On first use, a new master mod is registered in options.cfg so OXCE selects
it immediately. The original config is saved once as
options.cfg.before-game-launch. If required data or a mod is missing, the
launcher explains what to install and stops instead of starting another game.

The app is signed ad hoc. If macOS blocks it, follow README-macOS.txt.
Terminal users can pass extra arguments, for example:
  ./Play-XCom-Files.command -load campaign.sav

Optional combat sound diagnostics
Diagnose-3DIso.command starts the last selected game with detailed audio logging.
Reproduce a missing death scream and quit. It copies the log to 3DIso-combat.log
beside the app. The five regular game launchers leave this tracing off.
