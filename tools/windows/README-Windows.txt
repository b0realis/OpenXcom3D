OpenXcom3D for Windows (64-bit, Windows 10 and 11)

OpenXcom Extended with a first-person 3D battlescape. It needs the original game's data:
X-COM: UFO Defense (UFO: Enemy Unknown) and/or X-COM: Terror From The Deep.

Before you unpack or update
  Extract the whole ZIP into a new, empty folder. Never merge it with an existing
  OpenXcom, OXCE, OpenXcom3D or mod installation such as X-Piratez.
  Back up your old user folder. Run the new play.bat once, then copy your campaign
  saves and install the matching third-party mods in user\mods.
  The bundled OpenXcom3D mod lives in data\standard. Leave it in place.
  Keep the old folder if the launcher links to your UFO or TFTD data there.

Starting
  Double-click play.bat. The first time, it looks for the games in your Steam library and
  links them in (it changes nothing there). Without Steam, copy the game's folder (the one
  with GEODATA, GEOGRAPH, MAPS and UFOGRAPH in it) into the user folder here and name it UFO
  (or TFTD), or put it next to play.bat.

  For The World of (Terrifying) Silence, install TFTD and extract the mod to
  user\mods\TWoTS so it contains metadata.yml. Double-click Play-TWoTS.bat.
  This launcher stores saves in user\xcom2-twots and settings in user\twots.
  The regular play.bat still uses your usual settings.

  Keep this folder somewhere of yours (Documents, the Desktop, C:\Games): the game writes its
  saves and options into its user folder, and can't in Program Files.

  Windows may warn the first time ("Windows protected your PC"), since the game isn't signed:
  click "More info", then "Run anyway".

  A shortcut with the logo: right-click play.bat, Show more options, Send to, Desktop (create
  shortcut); then in the shortcut's Properties, Change Icon..., Browse..., openxcom3d.ico here.

In battle press F8 (or click the 3D button at the top left) for the first-person view. Every
key and setting is in OpenXcom3D_manual.md (a text file: any editor or browser shows it).

Your saves, the options and the log (openxcom.log) are in the user folder.
After a restart, see openxcom.previous.log and the three most recent
openxcom-crash-*.log reports for interrupted sessions. Check for personal
paths before sharing a report.
Source, news and the Linux version: https://github.com/b0realis/OpenXcom3D
