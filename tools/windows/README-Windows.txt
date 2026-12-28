OpenXcom3D for Windows 10 and 11 (64-bit)

You need your own copy of UFO: Enemy Unknown (X-COM: UFO Defense) or
X-COM: Terror From The Deep. The launcher checks your Steam libraries.

Choose a Windows download

  Setup.exe (recommended when available)
    Run Setup with the game closed. Open OpenXcom3D from Start. Setup
    installs for your account in %LOCALAPPDATA%\Programs\OpenXcom3D.
    Your profile is in Documents\OpenXcom3D, including when Windows
    redirects Documents. Start > OpenXcom3D > Open Mods Folder opens
    the mods directory. The desktop shortcut is optional.

    To update, back up your profile, close the game and run the new
    Setup. Leave the import field blank. Your saved games, mods and
    settings stay in place, even if you uninstall from Settings > Apps.

  Portable ZIP
    Extract the entire ZIP into a new, empty, writable folder such as
    C:\Games\OpenXcom3D-Portable. Double-click play.bat. Your profile
    is in user beside play.bat. Each ZIP has its own profile.
    Never unpack over another game, mod package or installed version.

Moving a portable campaign

  Back up the old user folder. In Setup, browse to the old folder
  containing play.bat and user. Setup copies missing .sav and .asav
  files and new third-party mod folders and ZIPs. Existing files win.
  Setup skips the bundled OpenXcom3D mod, settings, original game
  folders and linked folders. It leaves the old installation intact.

  To move to another ZIP, run its play.bat once, quit, then copy saves
  to matching folders in user (xcom1, xcom2, xcom2-twots or the mod's
  own folder). Keep newer saves. Install the same third-party mods.
  Leave the old OpenXcom3D mod, options.cfg and battle.cfg behind.
  Reapply your preferences in Options.

  Check Options > Folders and Mods > Open. Select the right base game
  and add-ons in Mods and test a copy of the save. Keep the old folder
  if your profile still links to original game data or mods there.

Game data and mods

  If Steam detection misses a game, put a UFO or TFTD folder inside
  your profile. GEODATA, GEOGRAPH, MAPS and UFOGRAPH go directly inside
  that game folder. You can also put it beside play.bat.

  An empty mods folder is normal. Both packages include OpenXcom3D
  under data\standard. For another campaign, check the profile for
  mods\ModName\metadata.yml. Restart after adding mods.

  For The World of (Terrifying) Silence, supply TFTD and extract the
  mod into mods\TWoTS. Use Play TWoTS in Start or Play-TWoTS.bat in
  the ZIP. Saves go in xcom2-twots and settings in twots\options.cfg
  inside the profile. The regular launcher keeps its usual settings.

In battle press F8 to switch views. See OpenXcom3D_manual.md or
https://b0realis.github.io/OpenXcom3D/play.html#mod-folders

Logs live in the profile. After a restart, see openxcom.previous.log
and the three most recent openxcom-crash-*.log reports for interrupted
sessions. Check for personal paths before sharing reports.
Source and official downloads at https://github.com/b0realis/OpenXcom3D
