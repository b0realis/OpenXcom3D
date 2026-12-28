<p align="center"><img src="docs/logo/openxcom3d_logo.png" width="240" alt="OpenXcom3D"></p>

# OpenXcom3D

**Oxce3D** is the official short name for OpenXcom3D. Look for **OpenXcom3D** in the Mods menu, downloads and profile folders.

*A humble attempt at a wish from young days: to stand on the battlescape of* UFO: Enemy Unknown *and look around through a soldier's eyes.*

![Night, through a soldier's eyes](docs/screenshots/night.png)

*My first OpenXcom3D screenshot. No armour, a rifle and a 40% snap shot.*

*UFO: Enemy Unknown* (X-COM: UFO Defense, 1994) is perhaps the greatest game of all time. OpenXcom3D adds a first-person 3D battlescape to **OpenXcom Extended**: you can switch between the isometric map and your soldier's view at any moment, and walk, fight and die in it. The latest stable release is **[1.21 — Through the sights](https://github.com/b0realis/OpenXcom3D/releases/latest)** for Linux, Windows, Steam Deck and macOS.

**Both games are supported,** *UFO: Enemy Unknown* and *X-COM: Terror From The Deep*, and the big mods built on OXCE run in it too (XPiratez is played and tested here).

> [!CAUTION]
> **Unpack OpenXcom3D into a new, empty folder, even when updating.**
> Never extract it over OpenXcom (OXC), OXCE, an older OpenXcom3D build or a mod bundle such as X-Piratez. Players who merged installations have reported missing gore, broken coloured lighting and slowdowns. [How to keep your saves](#getting-it)

> **▶ [How to play it](https://b0realis.github.io/OpenXcom3D/play.html)**: the ready builds on Linux, Windows, the Steam Deck and macOS, step by step, and where your UFO and TFTD data goes; then [every key](https://b0realis.github.io/OpenXcom3D/play.html#keys), [every setting](https://b0realis.github.io/OpenXcom3D/play.html#settings) and what it means for how you play, what's on the screen, and every feature in pictures.
>
> **⚙ [Build the full source](https://github.com/b0realis/OXCE3D/blob/main/BUILDING.md)** in Visual Studio 2022, on Linux or on macOS. The [patch build guide](https://b0realis.github.io/OpenXcom3D/) remains available for this repository.
>
> Downloads: the [latest release](https://github.com/b0realis/OpenXcom3D/releases/latest). Every key and setting: the [manual](OpenXcom3D_manual.md).

[Getting it](#getting-it) · [Games and mods](#games-and-mods) · [Your first night out](#your-first-night-out) · [Screenshots](#screenshots)

## What you can do

- **Switch at any moment:** **F8** or **V** takes you from the isometric map into the selected soldier's eyes and back, in the middle of a turn. Whatever you do in 3D is the game's own action, by its own rules: time units, energy, accuracy, reaction fire, line of sight, doors, morale.
- **Move:** walk and step sideways with **W A S D** in real time, each tile paid as you cross into it, or a tile at a time; sprint, jump, vault a fence, drop off a ledge, climb ladders and ride grav lifts, fly with flying armor, open doors (a little green door by the crosshair says it's on one), and lean round a corner. **k** to kneel.
- **Fight:** fire at the crosshair in every mode the weapon has (snap, aimed, auto, throw, launch, melee, psi) swapped with **MOUSEWHEEL UP/DOWN** to swap item functions, and **G** to swap hands left and right, with the game's accuracy and line of fire, the path shown before you fire; or FPS style, each round where the crosshair points. Zoom in, fire two guns at once or one after the other, watch a shotgun's pellets fly, and in a tank turn the turret alone. **MOUSE2** to zoom in (cosmetic) **SPACE** to zoom further when mid zoom. 
- **See:** the original maps, sprites, palette and sounds, rebuilt in 3D from the game's own voxel data: light and shadow, a flashlight and flares, night vision, smoke as the map draws it, rain and snow under a grey sky, windows that shatter, swinging doors, glowing UFOs, bullet holes and scorch marks, out to 200 tiles; the stars over XPiratez's space stations; under the sea, bubbles, marine snow and caustics.
- **Lead the squad:** every soldier's live helmet camera on the top bar (hover for their card, right click for the big soldier cam), a camera window over the isometric map, and the aliens' turn watched through the eyes of whoever sees the alien.
- **Feel it:** recoil and muzzle flashes, marks on the crosshair (white ticks for a hit, red for a kill, a blue shield when a strike does no harm), each hit's damage rising over the unit, shots whizzing past, rain, wind and fires heard round you, blood on the view and a heartbeat when badly hurt, panic and berserk through your soldier's own eyes, and a helmet camera dying in static.
- **Make it yours:** gameplay and graphics presets, individual settings and rebindable keys (**Options → 3D VIEW**: type there to search them), and a controller layout made for the Steam Deck.

## The goal

The research and testing goal of this project was to bring the battlescape into 3D while staying **faithful to the original game**: seamless, so that it feels as if it had been introduced the day *UFO: Enemy Unknown* was released. It uses **only the original assets** — the game's own maps, voxel shapes, sprites, palette and sounds (the few new sounds, such as the hit marker's tick, are made in code) — and no modern art spins that would split the game in two. Every action still goes through the original rules: time units, energy, accuracy, reaction fire, line of sight, doors, morale. The few deliberate additions (jumping over low obstacles, free flight between levels, falling off ledges, FPS-style shooting, dual wield) are settings. A real-time mode will be attempted in the future, as a setting too.

The art, honestly, does not lend itself to full 3D: soldiers and aliens are 32×40 pixel sprites, terrain is 16×16×24 voxels, and there are 256 colours. Good ideas for that are welcome (a few are listed in the manual, under [Known limits and ideas](OpenXcom3D_manual.md#9-known-limits-and-ideas)). Nevertheless the gameplay turned out to be quite engaging and deep: a dark UFO corridor, a door that slides open, a shape you can't make out yet, and your squad's time units ticking away.

**But be careful!** It can be a traumatic experience.

## Getting it

**[Download the latest stable release](https://github.com/b0realis/OpenXcom3D/releases/latest)** · [Printable player manual (PDF)](https://b0realis.github.io/OpenXcom3D/downloads/OpenXcom3D-Player-Manual.pdf) · [Installation guide](https://b0realis.github.io/OpenXcom3D/play.html#setup)

Bring your own copy of *UFO: Enemy Unknown* or *X-COM: Terror from the Deep*. The launchers look in your Steam libraries. For GOG or the original CDs, put the game data in a folder named `UFO` or `TFTD` in [your profile](https://b0realis.github.io/OpenXcom3D/play.html#mod-folders).

**Windows Setup or portable ZIP?** Choose `OpenXcom3D-<version>-Setup.exe` when available to keep your campaigns, mods and settings in `Documents\OpenXcom3D` across updates. Open the game or **Open Mods Folder** from Start. To bring over a portable campaign, browse to the old folder containing `play.bat` in Setup. [Windows installation and import](https://b0realis.github.io/OpenXcom3D/play.html#windows-setup) · [Windows test builds](https://github.com/b0realis/OpenXcom3D/actions/workflows/build.yml?query=branch%3Amain) (download `windows-release`).

**Upgrading or already merged two installs?**

If the main menu reports **Possible mixed install**, it found another engine or a second set of game files in the release folder. **OK** dismisses the notice. Your files stay in place. Follow these steps even if you merged folders and saw no warning.

1. Open **Options → Folders** to find your [profile](https://b0realis.github.io/OpenXcom3D/play.html#mod-folders). **Mods → Open** takes you straight to the mods folder. Quit and back up your saves, mods and settings.
2. Run the new Windows Setup, launch the new AppImage or extract the complete archive into a **new, empty folder**. Update shortcuts, run the new launcher once and check **Options → Folders** again.
3. **Same profile?** Keep your saves, mods and settings in place. Windows Setup, the macOS app, Linux AppImage and standard Linux installation normally reuse your profile across updates.
4. **New profile?** The Windows ZIP, Steam Deck ZIP and unpacked Linux archive each have their own `user/` folder. Quit and copy your saves (`.sav`) and any autosaves or quicksaves (`.asav`) into the matching campaign folders (`xcom1`, `xcom2`, `xcom2-twots` or the mod’s own folder). Keep any newer saves at the destination. Install the same versions of your third-party mods in `mods/` inside the new profile. Leave the old **OpenXcom3D** mod, `options.cfg` and `battle.cfg` behind. Reapply preferences in **Options**.

An empty `user/mods/` is normal in a fresh 1.21 portable release. The game loads its own add-on from `data/standard/OpenXcom3D` first. In **Mods**, select the correct base game and enable OpenXcom3D and your campaign’s add-ons. Test a copy of your save. Keep the old folder if the new profile links to game data or mods there.

If the game closes during **Preparing 3D**, try the same battle with **Options → 3D VIEW → Renderer → CPU**. Include the latest `openxcom-crash-*.log` from the next launch with your report and say whether CPU worked.

| Platform | Download and first launch |
| --- | --- |
| Windows 10 or 11, 64-bit | Run Setup and start **OpenXcom3D** from Start. For a separate portable copy, extract the ZIP to an empty, writable folder and run `play.bat`. |
| Linux, x86-64 | Make the AppImage executable, or unpack the Linux archive and run `./play.sh`. |
| Steam Deck | In Desktop Mode, extract the **Steam Deck ZIP** and run `./play-deck.sh` once. Add it to Steam and select **OpenXcom3D - Deck** under Controller settings → Templates. |
| macOS 11 or later | Unpack the macOS ZIP and open `OpenXcom3D.app`. The app runs on Apple silicon and Intel Macs. |

**On Steam Deck**, add `play-deck.sh` to Steam as a non-Steam game. In the shortcut’s **Controller Settings → Templates**, select **OpenXcom3D - Deck**. Press **Menu** to switch views. Walk with the left stick, look around with the right pad and give orders with the left pad. [Deck layout](docs/CONTROLLERS.md#steam-deck) · [Other controllers](https://b0realis.github.io/OpenXcom3D/play.html#controllers)

### Games and mods

We tested **OpenXcom3D 1.21** with both original games and all ten mod setups below. Each ran a battle, switched between 3DIso and first person, and reloaded a battle save. We tried both sprite and voxel units.

**UNEXCOM 1.5.2** needs [a small Ufopaedia fix](docs/mods/README.md#unexcom). **Bureau 11** runs with [six asset errors](docs/mods/README.md#bureau-11). **Community Map Pack** needs [maps and routes from TFTD](docs/mods/README.md#community-map-pack). See the [mod screenshots](#mods-in-action) or [tested versions and setup instructions](docs/mods/README.md).

Download mods separately and put each extracted folder in your profile’s `mods` directory. Look for `metadata.yml` just inside the mod folder. In **Mods**, choose the game or mod you want to play and enable **OpenXcom3D**.

| Mod | Original data | Something to try |
| --- | --- | --- |
| [The X-Com Files](https://b0realis.github.io/OpenXcom3D/play.html#x-files) | UFO | Turn on **Voxel units** and circle a cloud of Swarmids. |
| [X-Piratez](https://b0realis.github.io/OpenXcom3D/play.html#piratez) | UFO | Rotate the map in Chem Town, then step onto a catwalk and look down through the grating. |
| [The World of (Terrifying) Silence](https://b0realis.github.io/OpenXcom3D/play.html#twots) | TFTD | Take a squad down to the ruins. Keep an eye on which way you left the Triton. |
| [Final Mod Pack](docs/mods/README.md#final-mod-pack) | UFO | Bring the Skyraider down among the warehouses. |
| [40k](docs/mods/README.md#40k) | UFO | Look over the barricades at an Ork base. |
| [40k with ROSIGMA](docs/mods/README.md#40k-with-rosigma) | UFO | Defend a Guard outpost with 40k 039 and ROSIGMA 3.3. |
| [UNEXCOM](docs/mods/README.md#unexcom) | UFO | Apply the Ufopaedia fix before deploying in a Hind. |
| [UNEXCOM: Bureau 11](docs/mods/README.md#bureau-11) | UFO | Investigate crop circles. Bureau 11 runs independently of UNEXCOM. |
| [Area 51](docs/mods/README.md#area-51) | UFO | Fly the Blackbird to the perimeter fence. |
| [Community Map Pack](docs/mods/README.md#community-map-pack) | UFO and TFTD | Try a winter landing in Snow Village. |

For **TWoTS**, use `Play-TWoTS.command` on Mac, **Play TWoTS** in Start or `Play-TWoTS.bat` in the Windows ZIP or `./play-twots.sh` on Linux and Steam Deck. The AppImage accepts `--twots`. The launcher keeps the campaign in `xcom2-twots` and its settings in `twots/options.cfg`, separate from your TFTD campaign.

Other OXCE mods can work too. If you play a combination we haven't tried, we'd love to hear how it goes.

## Your first night out

Try **New Battle** on a farm at night. Give someone a rifle and a motion scanner. Select the first soldier on the ramp and press **V** or **F8**. You can switch back to the map at any point in the turn.

| In first person | Default controls |
| --- | --- |
| Walk and look around | **W A S D** and the mouse. **C** frees the pointer for the HUD. |
| See in the dark | **F** for the flashlight, **N** for night vision. |
| Open a door | Face it and press **O**. You can stay on your side of the door. |
| Check your weapon | **Q** and **E** open the hand menus. **G** changes hands. **R** reloads. |
| Give an order | **Shift+Q** opens the command wheel. Check the shot cost and the time units you'll have left. |
| Take a shot | Left-click to fire. A blue **Friendly fire?** warning can flag a squadmate in the line of fire or within the blast radius. |
| Find your way back | **M** opens the tactical map. **Shift+M** brings up an [isometric or top-down minimap](https://b0realis.github.io/OpenXcom3D/play.html#corner-map). |

For a first game, try **Options → 3D VIEW → Gameplay → FAITHFUL**. If you like the sound of the scanner in *Aliens*, switch on **Live motion scanner** and leave it up during the aliens’ turn. A blip behind you is a good reason to look back.

### Commanding from the map

- **[3DIso](https://b0realis.github.io/OpenXcom3D/play.html#3diso)** keeps the familiar orders and bottom panel. With **FREE** off, hold **Ctrl** and drag with the right button to rotate or the middle button to pan. **Ctrl + mouse wheel** zooms. **F11** restores the original angle and zoom. At that angle, press it again to switch between the original artwork and the 3D rendering for this battle.
- **Plan a move.** Hold **apostrophe** in 3DIso to see how far you can walk and still keep your reserve. **Soldier readiness** puts warnings under the squad numbers for wounds, fire and low ammunition.
- **Watch two places at once.** The [live command feed](https://b0realis.github.io/OpenXcom3D/play.html#command-feed) puts a soldier’s camera beside the squad list, tactical map and a classic or 3DIso view.
- **Check a shot.** With crosshair information enabled, hold **Alt** while aiming in 3DIso for damage or psi estimates. Hold it when firing to keep the camera still.
- **Check the floor.** After a motion scan, hold **Alt** on either map during the same turn. Yellow arrows point to contacts above or below you. A diamond marks a contact on the displayed floor.

### Picture and performance

Choose **CPU** or **GPU** under **Options → 3D VIEW → Settings → Renderer**. Try both on the same save, especially on a laptop. Press **F7** twice to see frame time, renderer, resolution and effective render scale. **GPU DIRECT** keeps the finished 3D picture on the graphics card. **GPU READBACK** copies it to the CPU for display. If you see readback with a software filter, try **Disabled**. You can adjust the 3D resolution independently of the HUD.

If you want to see what the lighting does, try throwing a flare down a dark street. For a tougher test, set off a row of tanks in Chem Town. Leave **Instant chain explosions** off to spread the work over several frames.

[All controls](https://b0realis.github.io/OpenXcom3D/play.html#keys) · [Every setting](https://b0realis.github.io/OpenXcom3D/play.html#settings) · [Performance guide](OpenXcom3D_manual.md#8-performance)

## What's changed

[Latest release notes and downloads](https://github.com/b0realis/OpenXcom3D/releases/latest) · [Past releases](docs/releases) · [Full version history](OpenXcom3D_manual.md#11-version-history)

- **[1.21 · Through the sights](docs/releases/v1.21.md)** — eight views of gun emplacements, new vehicle sprites, armour and flight badges, smoother 3DIso smoke, fixes for hidden movement and more reliable Steam Deck setup.
- **[1.20 · Into the swarm](docs/releases/v1.20.md)** — individual insects in voxel swarms, new first-person artwork for vehicles and turrets, smoother chain reactions, a mouse command wheel and a printable manual. The [illustrated guide](https://b0realis.github.io/OpenXcom3D/play.html#release-120) shows the controls in action.
- **[1.19 · polish & couch](docs/releases/v1.19.md)** — native Steam Deck support, faster first person and 3DIso, a steadier camera during long bursts and the first-person minimap.

## Help wanted

Thousands of units were drawn by hand, a few dozen pixels at a time. If an alien looks odd, a turret points the wrong way or a floor disappears, please [open an issue](https://github.com/b0realis/OpenXcom3D/issues). A screenshot, the mod and version, your **Voxel units** setting and a save from just before it happened help us reproduce it. Include the two characters after the version on the main menu. For an exact build ID, look for **OpenXcom3D build** near the start of `openxcom.log`. For a slowdown, press **F7** twice and include the full line, especially **MAX**, along with your hardware.

**After a crash**, you can reopen the game. The last session moves to `openxcom.previous.log`. For an interrupted session, the game also keeps a dated `openxcom-crash-*.log` beside it. The [manual](OpenXcom3D_manual.md#after-a-crash) lists the folders. Review logs for personal paths before sharing.

Play-testing, translations and ideas for the artwork are welcome. We'd especially like to hear from players on Windows and Intel Macs.

**Contributing code?** Send pull requests to [b0realis/OXCE3D](https://github.com/b0realis/OXCE3D). That fork includes the full engine and 3D sources in one checkout, with `main`, `Oxce3D-RTC` and `Oxce3D-boxce` branches. Keep using this repository for downloads, the play guide and player reports.

## What it is based on

OpenXcom3D builds on [OpenXcom Extended](https://github.com/MeridianOXC/OpenXcom), branch `oxce-plus`, version **8.7.1**. The build pins [commit `f0134ef8065799c7723953d64b565f7832bfd782`](https://github.com/MeridianOXC/OpenXcom/commit/f0134ef8065799c7723953d64b565f7832bfd782).

[`openxcom3d.patch`](openxcom3d.patch) applies to that checkout with `git apply`. It includes the engine hooks, [renderer, controls and sound](src/FirstPerson) and the [data mod](mod/OpenXcom3D). The source folders here mirror the patch so you can read the changes directly. Build with `-DOXCE_FIRSTPERSON=OFF` for plain OXCE.

<details>
<summary><strong>Build this patch snapshot or install on Linux</strong></summary>

On Linux, follow the [build guide](https://b0realis.github.io/OpenXcom3D/) for dependencies, then run

```sh
git clone https://github.com/b0realis/OpenXcom3D.git
cd OpenXcom3D
python3 install.py --from-source
```

The installer fetches the pinned OXCE revision, applies the patch and builds the game. Add `--portable` to keep it in one folder.

From the unpacked Linux archive, `python3 install.py` installs the prebuilt game. Saves live in `~/.local/share/openxcom3d`, settings in `~/.config/openxcom3d` and logs in `~/.local/state/openxcom3d`. Use `python3 install.py --portable` for a single folder instead.

[Building by hand](OpenXcom3D_manual.md#option-b-build-from-source) · [Automated builds](https://github.com/b0realis/OpenXcom3D/actions/workflows/build.yml) · [Experimental Meta Quest 3 build](quest3/README.md)

</details>

## Thanks

To the open-source community and the GNU project, whose tools and licence make work like this possible, and to the **OpenXcom** and **OpenXcom Extended** developers — SupSuper, Meridian and everyone who contributed — for doing an amazing job keeping this game alive. OpenXcom3D is only a small addition on top of their work.

To **John Carmack** and **id Software**, for spearheading 3D games. Wolfenstein 3D, Doom and Quake showed the world what a ray cast through a grid and a fast loop could do, and every first-person game since stands on their shoulders, this one included: its 3D view is a ray caster at heart. The cheats in the 3D view, **Doom mode**, **IDKFA** and **IDDQD**, are a small tribute to you. Thank you, guys!

To **tapahob**, for the [Counter-Strike-style kill feed](https://github.com/b0realis/OpenXcom3D/pull/314).

To **Dioxine and the XPiratez team** and **Solarius Scorch and The X-Com Files team**: the original games' civilians lie in corpse pictures from your mods (GitHub issue #311). Thank you!

The original games and their data belong to their owners. OpenXcom, OpenXcom Extended and OpenXcom3D are free software under the [GNU GPL v3](LICENSE).

I wish you all health, and enjoy playing.

*OpenXcom3D team · b0realis, mumble, tapahob*<br>
Special thanks to our testers, **Spinx42** and **SufferNot**. Without them we’d be nowhere.

## Screenshots

Some of these are from the earliest builds. You can open any picture at full size.

### Down the Skyranger ramp

<table>
<tr>
<td width="50%" valign="top"><img src="pages/img/guide/map_camera.png" alt="Isometric view of the squad inside the Skyranger with a live camera inset"><br><b>Before the first step.</b> From inside the Skyranger, the soldier can already see the garden fence.</td>
<td width="50%" valign="top"><img src="docs/screenshots/skyranger.png" alt="The open Skyranger ramp seen over a white picket fence"><br><b>Looking back.</b> The same white fence, this time from the other side.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/screenshots/city_dusk.png" alt="Street lamps along an empty road at dusk"><br><b>Terror site at dusk.</b> The last of the daylight in one of the early builds.</td>
<td width="50%" valign="top"><img src="pages/img/guide/gpu_street_114.png" alt="Lamplight on the road and smoke between the buildings"><br><b>A later patrol.</b> Soft light from the street lamps catches the smoke on the GPU renderer.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="pages/img/guide/ufo_motion_scanner.png" alt="Two orange contacts below the centre of a handheld motion scanner"><br><b>All quiet ahead.</b> Both blips on the scanner are behind you.</td>
<td width="50%" valign="top"><img src="pages/img/guide/ufo_glass_shatters.png" alt="Shards flying from a window into the garden"><br><b>Through the window.</b> A shot scatters glass over the garden.</td>
</tr>
</table>

### Contact

<table>
<tr>
<td width="50%" valign="top"><img src="docs/screenshots/plasma.png" alt="A bright green plasma round just beyond the muzzle"><br><b>Heavy plasma.</b> A round leaves the muzzle on its way across the lawn.</td>
<td width="50%" valign="top"><img src="docs/screenshots/akimbo.png" alt="Two pistols pointed past the soldiers in front"><br><b>Akimbo.</b> Two pistols ready for a dual snap shot. Mind the people in front.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/screenshots/alien_base.png" alt="A rocket exploding behind an alien at the end of a passage"><br><b>Alien base.</b> The far end of the passage lights up. The launcher is empty.</td>
<td width="50%" valign="top"><img src="docs/screenshots/signal_lost.png" alt="Red static and the words Killed in Action"><br><b>Signal lost.</b> The last picture from a soldier’s camera dissolves into static.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/releases/v1.15/tank.png" alt="A tank facing the camera with a Reaper and a Cyberdisc behind it"><br><b>Down the barrel.</b> A close look at the voxel tank, with a Reaper and a Cyberdisc behind it.</td>
<td width="50%" valign="top"><img src="docs/releases/v1.15/sea_creatures.png" alt="Three voxel creatures from Terror from the Deep seen at eye level"><br><b>On dry land.</b> A Triscene, a Xarquid and a Hallucinoid from <i>Terror from the Deep</i>.</td>
</tr>
</table>

### Terror from the Deep

<table>
<tr>
<td width="50%" valign="top"><img src="docs/screenshots/tftd.png" alt="An aquanaut looking across the sand towards submerged columns"><br><b>On the seabed.</b> Bubbles rise past a row of ruined columns.</td>
<td width="50%" valign="top"><img src="docs/screenshots/tftd_island.png" alt="Two first-person views of aliens among palm trees on an island"><br><b>Back on shore.</b> A Gill Man straight ahead and a Deep One in a squadmate’s helmet camera.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="pages/img/guide/3diso-rotated-tftd.png" alt="Cutaway of a submerged craft viewed from a rotated isometric angle"><br><b>Inside the hull.</b> Turn and tilt 3DIso to trace a route through the compartments.</td>
<td width="50%" valign="top"><img src="pages/img/guide/command-feed-tftd.png" alt="A squad roster, aquanaut camera, isometric view and tactical map"><br><b>Live command feed.</b> Olivia King has the harpoon. The other three panels show her squad and where they are.</td>
</tr>
</table>

![Underwater explosions, the Triton in 3DIso, the command wheel and two approaching Chryssalids](pages/img/gallery/polish-and-couch.png)

*Above, a chain reaction at a sunken plane wreck and the Triton seen from 3DIso. Below, the Steam Deck command wheel underwater and two Chryssalids closing in on a pirate.*

### The big mods

<table>
<tr>
<td width="50%" valign="top"><img src="docs/releases/v1.18/xcf_jungle_rocket_day.png" alt="A bright blast among trees beside an armoured vehicle"><br><b>The X-Com Files, by day.</b> A rocket goes off in the jungle beside the armoured vehicle.</td>
<td width="50%" valign="top"><img src="docs/releases/v1.18/xcf_town_rocket_flares.png" alt="Red flares along a dark street with a blast beside a building"><br><b>The X-Com Files, by night.</b> Flares mark the road. A blast lights up the house on the corner.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/releases/v1.18/ptz_chemtown_flares.png" alt="Red light falling on the pipes and towers of an industrial yard"><br><b>X-Piratez, Chem Town.</b> A flare picks out the pipes between the tanks.</td>
<td width="50%" valign="top"><img src="pages/img/guide/piratez_earth_orbit.png" alt="The blue curve of Earth under a sky full of stars"><br><b>X-Piratez, in orbit.</b> Earth below the station. A good spot for a quiet moment.</td>
</tr>
</table>

![Swarmids in The X-Com Files, an underwater patrol and Locusts in TWoTS, and the Chem Town refinery exploding in X-Piratez](pages/img/gallery/into-the-swarm.png)

*Above, a Swarmid cloud in The X-Com Files and a dive among the ruins in The World of (Terrifying) Silence. Below, Locusts on a TWoTS street and the moment the tanks in X-Piratez’s Chem Town start going up together.*

### A close look

![A Xarquid filling the aquanaut’s view in front of an underwater colony](docs/releases/v1.15/xarquid.png)

*The Xarquid, at a distance I can no longer recommend. Aaaaaa :)*

## Mods in action

Ten mod setups tested during 1.21 development. Select any image to open the full-size screenshot. The [battle gallery](docs/mods/README.md) has the tested versions, setup notes and a few more encounters.

[![A camouflaged Hind carrying the UNEXCOM squad between fields](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom.png)

**UNEXCOM · 3DIso.** The Mi-24 Hind has landed between the fields. Eight soldiers are still deciding who goes first.

[![Two Sectopods between a tree and the hull of a UFO](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom-sectopod.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom-sectopod.png)

**UNEXCOM · first person.** There’s a second Sectopod behind the first. Maybe stay in the helicopter.

<table>
<tr>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11.png" alt="Five Bureau 11 operatives around a red Cadillac in a field"></a><br><b>UNEXCOM · Bureau 11.</b> Five agents, a red Cadillac and a farmer with questions about his crop circles.</td>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/area-51.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/area-51.png" alt="Blackbird and troops just outside the perimeter fence"></a><br><b>Area 51.</b> The Blackbird sets down just outside the perimeter fence.</td>
</tr>
<tr>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/40k.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/40k.png" alt="Red-armoured foes and a towering walker beyond the barricades at an Ork base"></a><br><b>40k.</b> The view from the barricade on the way into an Ork base.</td>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/rosigma.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/rosigma.png" alt="An enemy in red armour in the trench ahead of the player's gold weapon"></a><br><b>40k with ROSIGMA.</b> A close encounter in the trench during a Guard outpost defence.</td>
</tr>
<tr>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack.png" alt="A Skyraider landing among brick warehouses and loading yards"></a><br><b>Final Mod Pack · 3DIso.</b> The Skyraider squeezes between the warehouses in Industrial Slum.</td>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack-waspite.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack-waspite.png" alt="A green Waspite above the tiles beside a swimming pool"></a><br><b>Final Mod Pack · first person.</b> Three tiles from a Waspite at the swimming pool.</td>
</tr>
<tr>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/community-map-pack.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/community-map-pack.png" alt="Skyranger between snow-covered houses and fenced fields"></a><br><b>Community Map Pack.</b> A Skyranger in Snow Village on a winter recovery mission.</td>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-com-files.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-com-files.png" alt="A lone agent in a café with a courtyard fountain beyond the doors"></a><br><b>The X-Com Files.</b> A lone agent takes cover behind the café counter on the trail of the Church of Dagon.</td>
</tr>
<tr>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-piratez.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-piratez.png" alt="A pirate aiming past striped drums towards the industrial catwalks"></a><br><b>X-Piratez.</b> The catwalks of Chem Town. Mind those drums.</td>
<td width="50%" valign="top"><a href="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/twots.png"><img src="https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/twots.png" alt="A translucent Hallucinoid fills the sights between the pillars of a submerged ruin"></a><br><b>The World of (Terrifying) Silence.</b> A Hallucinoid drifts out of the ruins and straight into the sights.</td>
</tr>
</table>

## Battlescape control panels

The buttons along the bottom of the map may look familiar. Which ones did you learn to play with?

[![Eight Battlescape panels from UFO, TFTD, The X-Com Files, X-Piratez, UNEXCOM, Bureau 11, 40k and ROSIGMA](https://raw.githubusercontent.com/b0realis/OpenXcom3D/2bf018df4424b0cf01a2916811985f7ef49155f4/mods/v1.21/battlescape-panels.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/2bf018df4424b0cf01a2916811985f7ef49155f4/mods/v1.21/battlescape-panels.png)

*Each panel measures 320 × 56 pixels in the game. We captured them in battle and enlarged them 4× without smoothing.*

[Compare all twelve setups side by side](https://raw.githubusercontent.com/b0realis/OpenXcom3D/2bf018df4424b0cf01a2916811985f7ef49155f4/mods/v1.21/battlescape-panels-all.png). Area 51, Community Map Pack and Final Mod Pack use the original UFO panel. The World of (Terrifying) Silence keeps TFTD’s gold frame. Look closely at 40k and ROSIGMA to spot the subtle palette change.
