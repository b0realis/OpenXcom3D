<p align="center"><img src="docs/logo/openxcom3d_logo.png" width="240" alt="OpenXcom3D"></p>

# OpenXcom3D

**Oxce3D** is the official short name for OpenXcom3D. Look for **OpenXcom3D** in the Mods menu, downloads and profile folders.

*A humble attempt at a wish from young days: to stand on the battlescape of* UFO: Enemy Unknown *and look around through a soldier's eyes.*

![Night, through a soldier's eyes](docs/screenshots/night.png)

*UFO: Enemy Unknown* (X-COM: UFO Defense, 1994) is perhaps the greatest game of all time. OpenXcom3D adds a first-person 3D battlescape to **OpenXcom Extended**: you can switch between the isometric map and your soldier's view at any moment, and walk, fight and die in it. The latest stable release is **[1.20 — Into the swarm](https://github.com/b0realis/OpenXcom3D/releases/tag/v1.20)** for Linux, Windows, Steam Deck and macOS.

**Both games are supported,** *UFO: Enemy Unknown* and *X-COM: Terror From The Deep*, and the big mods built on OXCE run in it too (XPiratez is played and tested here).

> **▶ [How to play it](https://b0realis.github.io/OpenXcom3D/play.html)**: the ready builds on Linux, Windows, the Steam Deck and macOS, step by step, and where your UFO and TFTD data goes; then [every key](https://b0realis.github.io/OpenXcom3D/play.html#keys), [every setting](https://b0realis.github.io/OpenXcom3D/play.html#settings) and what it means for how you play, what's on the screen, and every feature in pictures.
>
> **⚙ [How to build it](https://b0realis.github.io/OpenXcom3D/)**: compile it from source on Linux, on Windows, or for Windows on Linux.
>
> Downloads: the [latest release](https://github.com/b0realis/OpenXcom3D/releases/latest). Every key and setting: the [manual](OpenXcom3D_manual.md).

## What you can do

- **Switch at any moment:** **F8** takes you from the isometric map into the selected soldier's eyes and back, in the middle of a turn. Whatever you do in 3D is the game's own action, by its own rules: time units, energy, accuracy, reaction fire, line of sight, doors, morale.
- **Move:** walk and step sideways with **W A S D** in real time, each tile paid as you cross into it, or a tile at a time; sprint, jump, vault a fence, drop off a ledge, climb ladders and ride grav lifts, fly with flying armor, open doors (a little green door by the crosshair says it's on one), and lean round a corner.
- **Fight:** fire at the crosshair in every mode the weapon has (snap, aimed, auto, throw, launch, melee, psi), with the game's accuracy and line of fire, the path shown before you fire; or FPS style, each round where the crosshair points. Zoom in, fire two guns at once or one after the other, watch a shotgun's pellets fly, and in a tank turn the turret alone.
- **See:** the original maps, sprites, palette and sounds, rebuilt in 3D from the game's own voxel data: light and shadow, a flashlight and flares, night vision, smoke as the map draws it, rain and snow under a grey sky, windows that shatter, swinging doors, glowing UFOs, bullet holes and scorch marks, out to 200 tiles; the stars over XPiratez's space stations; under the sea, bubbles, marine snow and caustics.
- **Lead the squad:** every soldier's live helmet camera on the top bar (hover for their card, right click for the big soldier cam), a camera window over the isometric map, and the aliens' turn watched through the eyes of whoever sees the alien.
- **Feel it:** recoil and muzzle flashes, marks on the crosshair (white ticks for a hit, red for a kill, a blue shield when a strike does no harm), each hit's damage rising over the unit, shots whizzing past, rain, wind and fires heard round you, blood on the view and a heartbeat when badly hurt, panic and berserk through your soldier's own eyes, and a helmet camera dying in static.
- **Make it yours:** 107 settings and 42 keys of its own (**Options → 3D VIEW**: type there to search them), and a controller layout made for the Steam Deck.

| | |
|---|---|
| ![A city street at dusk, a terror site](docs/screenshots/city_dusk.png) | ![A heavy plasma round leaving the gun](docs/screenshots/plasma.png) |
| ![The Skyranger](docs/screenshots/skyranger.png) | ![Terror From The Deep: on the sea floor](docs/screenshots/tftd.png) |
| ![Dual wield](docs/screenshots/akimbo.png) | ![Signal lost](docs/screenshots/signal_lost.png) |
| ![Terror From The Deep, an island attack: a Gillman ahead, a Deep One in a teammate's helmet camera](docs/screenshots/tftd_island.png) | ![A rocket going off far down an alien base hall](docs/screenshots/alien_base.png) |

## The goal

The research and testing goal of this project was to bring the battlescape into 3D while staying **faithful to the original game**: seamless, so that it feels as if it had been introduced the day *UFO: Enemy Unknown* was released. It uses **only the original assets** — the game's own maps, voxel shapes, sprites, palette and sounds (the few new sounds, such as the hit marker's tick, are made in code) — and no modern art spins that would split the game in two. Every action still goes through the original rules: time units, energy, accuracy, reaction fire, line of sight, doors, morale. The few deliberate additions (jumping over low obstacles, free flight between levels, falling off ledges, FPS-style shooting, dual wield) are settings. A real-time mode will be attempted in the future, as a setting too.

The art, honestly, does not lend itself to full 3D: soldiers and aliens are 32×40 pixel sprites, terrain is 16×16×24 voxels, and there are 256 colours. Good ideas for that are welcome (a few are listed in the manual, under [Known limits and ideas](OpenXcom3D_manual.md#9-known-limits-and-ideas)). Nevertheless the gameplay turned out to be quite engaging and deep: a dark UFO corridor, a door that slides open, a shape you can't make out yet, and your squad's time units ticking away.

**But be careful!** It can be a traumatic experience.

## 1.20 · Into the swarm

[![Swarmids in The X-Com Files, divers among the ruins in TWoTS, Locusts on a TWoTS street and a chain reaction in X-Piratez’s Chem Town](pages/img/gallery/into-the-swarm.png)](docs/releases/v1.20.md)

Try the Locusts in TWoTS or the Swarmids in The X-Com Files with **Voxel units** on. Circle the swarm in first person or rotate 3DIso to see individual insects in flight. The kill feed now names civilian and allied unit types when their mod supplies a translation.

Chain explosions run more smoothly in first person and 3DIso. On Steam Deck, affected Mesa drivers use the faster display path from the first launch. Press **F7** twice to see frame time and rendering details below the minimap or camera window.

**Tested large mods** include The X-Com Files, X-Piratez and [The World of (Terrifying) Silence](https://b0realis.github.io/OpenXcom3D/play.html#twots) (TWoTS 2.8). Other OXCE-compatible mods are supported too. Versions and combinations of add-ons can affect compatibility.

For TWoTS, install **Terror from the Deep** and put the extracted TWoTS folder containing `metadata.yml` in your profile’s `mods` directory. Run **Play-TWoTS.command** on Mac, **Play-TWoTS.bat** on Windows or **./play-twots.sh** on Linux and Steam Deck. The AppImage accepts **--twots**. The launcher keeps its saves in `xcom2-twots` and its settings in `twots/options.cfg`. It leaves your original TFTD campaign alone.

In the Live command feed, choose **ISO** for full colour and **3D** to see a wider area at 75% or 50%. Name labels and boxes work in colour too. Press **Esc** to pause during an enemy turn.

The first-person minimap distinguishes steps from blocked props. Aligned barrels fade together, floating aliens fit under low ceilings and the Betarian leaves purple stains. Cancelling a route clears its markers even after the path changes.

This build also fixes unseen fixed turrets interrupting hidden movement in The X-Com Files and path numbers changing size abruptly during 3DIso zoom.

[Read the player manual](https://b0realis.github.io/OpenXcom3D/play.html#manual) · [Download the printable PDF](https://b0realis.github.io/OpenXcom3D/downloads/OpenXcom3D-Player-Manual.pdf)

**Shift+Q** opens the command wheel with a mouse. The wheel shows shot cost and TU left. An optional blue **Friendly fire?** prompt appears near the first-person crosshair when the preview puts a teammate at risk.

Try the new first-person sprites for vehicles and turrets. With **Voxel units** off, walk around a vehicle and watch its turret turn. With the option on, look for changes to creature shapes and walking animations. [Download 1.20](https://github.com/b0realis/OpenXcom3D/releases/tag/v1.20) · [Changes since 1.19](docs/releases/v1.20.md)

## New in 1.19

**polish & couch** brings faster first-person and 3DIso rendering, a dedicated Steam Deck launcher, a radial command wheel and a steadier camera.

[![Underwater explosions at a plane wreck, the Triton in 3DIso, the Steam Deck command wheel and two Chryssalids charging in first person](pages/img/gallery/polish-and-couch.png)](https://b0realis.github.io/OpenXcom3D/play.html#release-119)

- **Steam Deck** — Run `play-deck.sh` once and apply **OpenXcom3D - Deck** in Steam. Use the left pad for commands and the right pad to point or look. [Full layout](docs/CONTROLLERS.md#steam-deck)
- **Navigation** — Press **Shift+M** in first person or hold **L4** on Deck for the [minimap](OpenXcom3D_manual.md#first-person-minimap). Choose a top-down or isometric view and follow your trail back.
- **Movement** — In 3DIso hold **apostrophe** (`'`) for walking range and **Alt** to check facing. **U** opens the UFOPaedia. Turn on **Soldier readiness** to see squad status under the numbers.
- **Projectile camera** — Smart follows a distant target once per burst. For a steady view, select **Fixed** under **Options → Advanced → OXC → Battlescape → Projectile camera** or hold **Alt** when confirming a shot. Classic keeps the previous tracking.

[All changes since 1.18](docs/releases/v1.19.md) · [Illustrated guide](https://b0realis.github.io/OpenXcom3D/play.html#release-119) · [Downloads](https://github.com/b0realis/OpenXcom3D/releases/tag/v1.19)

## New in 1.18

A bugfix release: players' reports worked through in four test builds (their notes: [1](docs/releases/v1.18-experimental.md), [2](docs/releases/v1.18-experimental-2.md), [3](docs/releases/v1.18-experimental-3.md), [4](docs/releases/v1.18-experimental-4.md)).

- **Fixed:** black faces and water on the Steam Deck's preview driver; a crash in the settings search; UFO undersides, door ends and hull edges, and our crafts' unseen sides; storeys on pillars and white siding in shade; smoke, fire and rain through floors and hulls; blood in the colours of blood; voxel units' legs, backs and tails; big units through ceilings; lost sounds in heavy bursts; 3DIso's cursor, accuracy, night vision and drag scroll, and it jumps straight to a shot that leaves the picture, animates terrain at the map's pace and resets its zoom with the view; U opens the UFOpedia in first person, as on the map; upgrading keeps your saves, settings, game data and mod files; lots of work on robustness.
- **Faster:** 3DIso at twice the battlescape's size by default, sharp and about half again as fast as at the display's size; first person can be drawn at 2x, 3x or 4x the battlescape too.
- **New:** a search on the 3D VIEW tab; *Blast radius*; *Flash what's in the way*; falls that hurt in every view; blood by race, in water and on the lens; the UFOs' navigation screens behind glass; installing by the XDG base directories, or portable.
- **Hot-fixed 2026-12-12:** a click on the map moves the game's own way again and Ctrl is the game's run; the safe way down by stairs is a key of its own, *Safe path*, unbound until you give it one (#312).
- **Hot-fixed 2026-12-11:** a *3DIso aim* setting, Classic by default (a unit's middle, as before) with a modifier for an exact shot (#308, now Shift); a softer obliteration, explosives, lasers and plasma under 50 damage leaving the corpse and tearing through the unit instead of bursting it (#307).
- **Hot-fixed 2026-12-10:** only hits that wound draw blood (a stun, drowning, heat or cold no longer do); units cast soft shadows in the sun; a *3DIso flashlight* following the cursor, the soldier's Half-Life beam or a light of its own (F); later that day: 3DIso's fire, shots and sparks in the night vision's colours on the map's own side too, the log noting units drawn as sprites while their voxel bodies are made (a downed unit's body made first), Tasoths and Deep Ones holding a pistol with a natural arm, the Tasoth's tail hanging free of its legs, TFTD's island palms full from every side, *3D resolution* found by a search for *first person* or *scale*, no unit met through a closed door, the 40k mod's Tyranid made from its front drawing with its four arms, on a Mac the first battle ready sooner and no stop at 3DIso's first turn, a move on the map walking round a fall (Ctrl+click for the shortest way), no bursting by rifles and pistols, 3DIso's cursor light fading from its middle, an armour chunk for every 10 points of a hit, 3DIso's *laser sight* and *arc preview* settings with aiming at the exact point under the cursor, one program on every graphics card (a quarter as many to build), and two unit-table words: legs from a unit's walk animation (the 40k Tyranid) and parts by colour (The X-Com Files' Spitter).

## New in 1.17

*The 3DIso roundtrip release.*

- **3DIso (experimental)**, off by default (3D VIEW, Advanced, EXPERIMENTAL): the isometric map drawn in 3D. Turn it, tilt it, zoom, fly a free camera, switch between the original art and 3D art (F11), and fly smoothly into a soldier's eyes and back; aiming, throwing, psi and waypoint cursors, damage numbers, hitboxes and effects work there too. See [3DIso](https://b0realis.github.io/OpenXcom3D/play.html#3diso) in the play guide, and tell us what looks wrong: [open an issue](https://github.com/b0realis/OpenXcom3D/issues) with a screenshot and the save.
- **Controllers:** Xbox and PlayStation gamepads play natively in the menus, on the map, in 3DIso and in first person; the Steam Controller through Steam Input; text fields open an on-screen keyboard ([docs/CONTROLLERS.md](docs/CONTROLLERS.md)).
- **Under the sea:** the Jet Harpoon and the Gas Cannon fire in bubbles, the Gas Cannon with a pressure burst and a cloud.
- **Motion scanner:** Use Scanner opens it in 3D and over 3DIso, turning with the map.
- **Our craft:** the side the map hides painted as the mirror image of the side it shows, the Skyranger's and the Triton's noses carved to their art, the Skyranger's X straight on both flanks.
- **Fixed:** mirrors show what the view shows (#271); the alien bases' entertainment panels line their rooms all round (#272); Escape always opens the menu; the Triton lands on sloped ground; no light dashes across our craft's hull; the release runs on older Linux (glibc 2.34).
- **macOS:** launchers for UFO, TFTD, The X-Com Files and X-Piratez.
- **Hot-fixed 2026-12-05:** a turned or tilted 3DIso holds still while the game follows a shot, and the *3DIso shot camera* keeps the shot in the middle; a round flying over the map's top level no longer darkens it for two frames.

## New in 1.16

A bug-fix and robustness release.

- **Fixed:** units walk diagonally in 3D, as on the map; no falling into solid rock, and thin walls are not ground; *Obliteration* in UFO and TFTD only with the mod on; blood only on explored floors; *Recommended game options* says Apply while one isn't set; no crash quitting early on the GPU; trees, outer walls, lifts, window mirrors and voxel units' tails, backs and waists fixed; OK on the options screen keeps the window.
- **Robustness:** four independent code reviews of every change since 1.15, and the full test suite (smoothness, about 1,150 game steps, memory and thread checks).
- **New settings:** *Blood trails* (the wounded bleed where they walk and stand), *Obliteration*, overkill damage numbers, *Liquid screens*.

## New in 1.15

- **Voxel units (experimental)**, off by default; the switch is the last one in the 3D VIEW settings, under Advanced (EXPERIMENTAL): soldiers, aliens, civilians and tanks as 3D bodies of small cubes made from their own sprites, in both games and in mods: they turn smoothly, walk, kneel, fall and lie where they fell, and what you see is what a shot hits. **Tell us what looks wrong:** [open an issue](https://github.com/b0realis/OpenXcom3D/issues) with a screenshot and, if you can, the save. Save must be ZIPPED to upload, which can be done locally, or there are websites for it. saves can be found HERE in openxcom3d by clicking this line
<img width="1280" height="800" alt="save" src="https://github.com/user-attachments/assets/48f0eeb2-6ec7-4e95-ba5f-df39ea638922" />

- **The 3D VIEW settings redesigned:** a first page of nine rows, Controls, and Advanced by section; **Gameplay** in six presets (FAITHFUL, Extended+, TACTICUS, XMbl, FullQoL, FPS), **Graphics detail** Low, Medium or High, and **Recommended game options** on a click.
- **Tactical map:** the map opened from the 3D view fills the screen, with soldiers' numbers, the enemies' classes and a view cone on every dot.
- **On the graphics card:** *Surface relief* (walls and hulls catch the light by what is drawn on them), *Metallic surfaces* (a UFO's hull glints, sparkles and mirrors), reflections on window glass and still water, and no freeze on a battle's first 3D frame.
- **Flashlight** as a beam or a far light; the flashlight, flares, zoom (now up to 8 times) and night vision are always there.
- **Emergency climb** (a key) for units stuck in a pit or a fenced yard, **a right click opens the door you point at**, **facing icons**, and **V** for the map / 3D switch.
- **Fixed:** fire in great amounts no longer costs frames; every animated tile part moves in 3D; a unit killed in the air plummets; a melee blow at a wall no longer turns the soldier away; swamp water has no pits; smoke through night vision has no neon rings.
- **Hot-fixed 2026-11-23:** voxel units hold their weapons properly across XPiratez's units and soldiers, and the gals, spiders, turrets and frogs are shaped right; the units stand in every mirror; the hit log reads in 3D as on the map, and a *Detailed hit log* names whom each hit hurt; a shot at a wall beside you no longer spins the soldier round; glass walls are flat, scorch marks whole.

## New in 1.14

- **A GPU renderer** (setting *Renderer*: GPU; proved on Linux and on an Apple silicon Mac, new on Windows): the graphics card casts the 3D world's rays, the same walk and the same shading as the CPU's, checked pixel for pixel against it, and draws the units and effects over them. The CPU renderer stays the default, and takes over by itself wherever the card can't.
- **3D resolution:** the 3D world as fine as its HUD, as the battlescape, or as the display itself, whatever the battlescape's scale: a full 1920×1080 view at 60 frames a second and more on a graphics card.
- **HUD scale:** the 3D HUD's magnification on big screens is yours to choose (Auto, x1 to x4).
- **A finer picture on the graphics card** (all off by default): supersampling, soft sun shadows, a shadow from every lamp and flare, ambient occlusion; the 3D world in true colour with smooth light (no dither dots), coloured light from shots, explosions and fires, a sea that mirrors the sky, and light shafts in smoke and under the sea.
- **Lift beams:** a grav lift's floor sends motes and streaks of light up its shaft.
- **Throwing:** Classic (by tile) or Modern: throws and arcing shots go for the exact point under the crosshair.
- **Step costs round the compass**, **the alien turn seen as your soldier faces**, **fall damage** apart from *Falling*, and a **rangefinder** (digital, or an analogue scope scale), each a setting.
- **Smoother:** fire's flames blend from frame to frame; walking diagonally no longer stutters and costs a diagonal's time units; dark places fade to black through the palette's darker colours.
- **Fixed:** a bow is held as a bow; a mod's flames and campfires no longer flicker between shapes; a hit on an energy shield shows what the shield lost; walking into a unit you can't see stops as at a wall; buildings a mod lists among its UFOs are no longer lit as UFOs. Hot-fixed 2026-11-16: *Smoke opacity* from 0% to 100% for both smoke looks, flares bounce off glass, a pool's water fills its tiles, someone unconscious in hand shows their name,, *Smooth fire* and *Close range: from the eye* are settings, jumping over low obstacles costs 30 TU, consoles and racks without a shape are solid, posters show on their walls, a wrecked wall is only rubble, and the shot preview's laser says OFF when the round won't land under the crosshair. *True colour* and the settings that need it now show with the default video output; *Light shafts* no longer glare white in thick smoke over lamps, a mod's buildings on mission sites keep their own walls (they were mirrored as crafts), curtains look the same from both sides, walls with repeated frames no longer pulse, damage numbers are on top of the markers, drag scroll no longer sets the cursor back on every movement, walking the way you look is never a sidestep, and *Render scale* (50 to 100%, or Auto) is a new setting for weak graphics cards. The new setting *Sidesteps face the view*, the Lightning's door opens once, the weapon in hand no longer goes bright and dark as you walk, the free cursor comes back where you left it, and on a Mac the first switch to 3D no longer stalls and the pointer lands where it should on a Retina display.

## New in 1.12

- **Further, and the unseen in mist:** *View distance* reaches 60 to 200 tiles; *Unseen terrain* draws what your squad hasn't seen as slate shapes in a mist (or 0.9's fog, or as it is); with *Fog of war in 3D* off, the default, the floor below the stairs shows as you look at it.
- **Walls in the paint of their side:** a wall's face the map never shows takes the paint of the side it faces, a house's outside from behind.
- **Enemy markers in the buttons' colours:** red seen, green seen only by the squad, yellow hidden but in a clear line of fire.
- **Wounded markers:** our own wounded in the map buttons' blue, those about to pass out in purple.
- **Damage numbers:** a hit's damage rises over the unit, in 3D and on the map: health red, armour blue, stun purple, a grey 0 when the armour stopped it.
- **Ambient sounds:** rain and wind, muffled under a roof, and fires crackling near you.
- **Camera artifacts:** the helmet cameras' static and glitches as they are, lighter (no glitch over 0.15 s) or gone; a fallen soldier's camera keeps its static.
- **Hit as drawn:** with *Realistic hitboxes* a unit is hit exactly where its picture shows, between two tiles while it walks or flies, by arrows and other arcing shots too (a big unit aimed at its middle); *Hitboxes* outlines what the shots test.
- **Fixed:** a sprint walks on past enemies coming into sight, and any walk stops when the soldier is shot at, as on the map; a laser up close starts at the gun, with its flash and kick; a guided missile takes only its launcher's waypoints in 3D; a built-in weapon counts as one when both hands are full; a unit straight below or above no longer spins as you shoot it; a sidestep short of time units no longer jitters; downed unit icons only for the body under the crosshair; no red marker over your own wounded; *Pixel size* goes round; seven setting values renamed to fit their column (Each side, All rooms, Clear shot, As map, Percent, Smooth+).

## New in 1.11

- **Skies by the weather and the place:** rain and snow fall from a grey deck of cloud, with no sun, moon or stars and no sun shadows. Space and orbit are black and starry, the Earth below XPiratez's stations; the Moon has the Earth's disc in its sky; Mars is butterscotch by day and dark by night; XPiratez's Shadowlands lie in a violet void. The big mods' seas run on past the map's edge as TFTD's does, and 19 more underground maps (metros, sewers, crypts, lairs) lie under rock.
- **Reload from anywhere:** **R** in 3D loads a clip that fits from anywhere the soldier carries one, and says why when nothing loads: already loaded, no clip that fits, or the time units it needs (the big mods charge a clip's move to the hand).
- **A door under the crosshair:** a little green door left of the crosshair when it's on a door you have seen.
- **Flight kept:** a soldier's flight switch (**B**) stays as it was through a save and a load.
- **Enemy buttons at the right:** in 3D the buttons for the enemies in sight stand in a column at the right, centred on the screen's height on any screen, clear of the red arrows at the edge.
- **Smoke as the map draws it**, as in 0.8: no grey wall where your soldier's sight runs out, nothing stacked; Modern's soft clouds never more opaque than *Smoke opacity*, now a maximum (80% by day, 45% at night by default, up to 95%), Original's dots as on the map. And cheaper.
- **Enemies by your soldier's own eyes:** an enemy only squadmates see isn't drawn through smoke, only its marker.
- **A tank's turret switch:** **TURRET** on the top bar turns the turret alone, at the turret's cost; off, the whole tank turns as before.
- **Live motion scanner**, a setting (off, on from the FullQoL preset): off, the scanner is one look from where it's used, as in the game.
- **Finer sprites up close:** *Sprite upscaling*'s new top choice, **Finest** (the default), draws units, items and effects six times finer, with softer shading and small eyes and highlights kept; *Smooth* and *Smooth + detail* are cleaner too.
- **Chain explosions as one blast:** with *Instant chain explosions* on, a chain of explosives resolves at once, shown as a fireball at each explosive in quick succession with a single explosion sound; the damage is the game's own, and an explosion that sets nothing off is unchanged.
- **A melee blow's hit chance** by the crosshair, as a shot's (**MELEE 23% 4TU**).
- **Fixed:** T'leth's first stage and the artifact site's second have their own dark green rock overhead, not black; the game's Bug Hunt and debug line sits under the top bar, not over its buttons; flying with *Falling* off goes sideways through the air again; touching down keeps flight on (Page Down on the ground switches it off); Ctrl+End's debug light lights the 3D view as it lights the map; a melee blow strikes a body lying on a diagonal tile too.
- **The logo** in every download: its picture, a sharper icon (256 pixels), and on Windows an icon for a shortcut.

## Earlier versions

- **1.10:** window glass that shatters, a blue shield for no harm, hits on downed units, arcs at the open sky, flare shadows, futuristic night vision, cameras that see as the eyes, *Screen shake* and *Recoil*, akimbo at 20%, and the fire modes from quantity to quality.
- **1.09:** a UFO's light inside it even, smoke opacity by day and at night, melee by the crosshair and at floors, the motion scanner in 3D, full sprite hitboxes, quick deaths, *Playstyle*, Doom IDCLIP, instant chain explosions, and a logo of its own.
- **1.08:** every pellet of a shotgun lands on its own, akimbo on the isometric map, the sea in waves, rooms in their own light; aiming at the fringes, an accuracy line under the crosshair, stat bars that read, a check before an unsafe landing, XPiratez's sludge with a surface and catwalks that show, and the play guide with every key and setting.
- **1.07:** akimbo's two guns take turns round by round, each its whole burst, both lasers; UFO's shop racks in their shape, the sea on TFTD's islands, see-through glass doors; units above no longer through the ceiling; mods' own mode names on the crosshair; no more shotgun lag on the map.
- **1.06:** everything by the crosshair (melee, medi-kits, every cost of an action), spray bursts from 3D, flying with the view, heat vision thinning the smoke, Cydonia's lift cages, *Ghost opacity*, the rank before the name.
- **1.05:** a crash ending a long battle fixed, helmet cameras that feel live (static in spells), the top bar across a wide screen, akimbo in turn, shotgun pellets on the map, arcing shots at the exact point.
- **1.04:** a long play report: doors you open by looking at them, bullet holes on everything, the map camera, aiming that tells the truth (no "No line of fire" with the shot on the unit), underground maps in rock, akimbo reworked, unit facing on **Left Alt**, shotgun pellets in flight, falls and lifts at the walking pace, a purple haze through a mind-controlled alien's eyes, and a first macOS build.
- **1.03:** a first Windows build; the aliens' turn on the map; sprint and en passant; ladders and lifts; helmet cameras with a bad signal; priming in one click; looking straight up and down; the XPiratez weapons.
- **1.02:** gunplay gone over gun by gun: every weapon its own round, tracer, muzzle flash and kick; rocket trails; Original and Modern smoke.
- **1.01:** the flashlight on its own key, the soldier cam, every key and setting gone over once more.
- **1.0:** smoke you can see through, melee weapons swung, zoom, the path of a throw, the aliens' turn watched, a tactical flashlight, and 20–32% faster.
- **0.9:** the first play-test round: ledges, diagonal gaps, lean, the classic HUD in 3D, and more on the Steam Deck's buttons.

Every version, in full: the manual's [version history](OpenXcom3D_manual.md#11-version-history).

## Getting it

You need your own copy of the original game data (*UFO: Enemy Unknown / X-COM: UFO Defense* and/or *X-COM: Terror From The Deep*, from Steam, GOG or the old CDs). Nothing of it is included here. The **[play guide](https://b0realis.github.io/OpenXcom3D/play.html)** has every step for your system; in short:

- **Linux (x86-64):** from the [latest release](https://github.com/b0realis/OpenXcom3D/releases/latest) take the **AppImage** (one file: make it executable and run it) or the **archive** (unpack it anywhere and run `./play.sh`). Nothing needs installing; it runs on any Linux from 2021 on (glibc 2.34: Ubuntu 22.04 and newer, Debian 12, Fedora, Arch, SteamOS).
- **Windows 10 and 11 (64-bit):** take the **zip**, unpack it into a folder of yours (not *Program Files*) and double-click `play.bat`. It's not signed, so Windows may warn the first time: *More info*, then *Run anyway*.
- **Steam Deck** — In the Linux archive, add `play-deck.sh` to Steam for a [60 FPS profile](OpenXcom3D_manual.md#steam-deck) with automatic handheld and Full HD output. Older archives use `play.sh`.
- **macOS (Apple silicon and Intel, macOS 11 and newer):** the **macOS zip** from the latest release: unpack it and open **OpenXcom3D.app**. Made by the [automatic builds](https://github.com/b0realis/OpenXcom3D/actions/workflows/build.yml?query=branch%3Amain) and played on an Apple silicon Mac; an Intel Mac hasn't been tried yet.
- **Install on Linux:** in the unpacked archive, `python3 install.py` installs it by the [XDG base directories](https://specifications.freedesktop.org/basedir/latest/) (the game and your saves in `~/.local/share/openxcom3d`, the options in `~/.config/openxcom3d`, the log in `~/.local/state/openxcom3d`, a launcher `openxcom3d` in `~/.local/bin`); `python3 install.py --portable` puts everything in one folder instead (default `~/Games/OpenXcom3D`). Installing again updates it and keeps your options and saves; `--uninstall` takes it out again (`--purge` your profile too). From this repository, add `--from-source` (below).
- **From source:** `git clone https://github.com/b0realis/OpenXcom3D.git && cd OpenXcom3D && python3 install.py --from-source` (add `--portable` for one folder) clones OXCE at the commit below, applies the patch, builds and installs; the [manual](OpenXcom3D_manual.md#option-b-build-from-source) has the short path and patching by hand, and the **[build guide](https://b0realis.github.io/OpenXcom3D/)** every step, for Linux and for Windows.
- **Meta Quest 3 (experimental, *VR game design experimentation — not for gaming at the moment*):** a standalone headset build from source, installed with adb: [quest3/README.md](quest3/README.md).

The first time, it finds *X-COM: UFO Defense* and *Terror From The Deep* in your Steam libraries by itself; otherwise put the game's folder next to it, named `UFO` (or `TFTD`). Its data is only linked, never copied or changed. Then start a game (or a **New Battle**) and press **F8** in battle: mouse to look, **W A S D** to walk, the left button to fire, **F8** back to the map.

**CPU or GPU?** *Options → 3D VIEW → Settings → Renderer* chooses who draws the 3D world: the processor (CPU) or the graphics card (GPU). A graphics card of its own (NVIDIA, AMD) or an Apple silicon Mac's is usually faster. A processor's built-in graphics (Intel's Arc and Iris, some laptops' AMD chips) can be slower than a strong processor, especially in 3DIso: on one Intel Arc laptop, 3DIso drew 44–46 frames a second on the CPU and 27–33 on the card. Try both and keep the faster. The game writes its frame rate once a minute to its log (`openxcom.log`): `the last minute: 45.1 frames a second ... (rays on the card)` or `(rays on the processor)`.

## Help wanted

If someone in the ingenious OpenXcom community has the will to improve this further, help is very welcome: ideas for the art, translations, play-testing, and making the code better. Issues and pull requests are open.

**Players on Intel Macs** especially, and **reports from Windows:** the macOS version is played on an Apple silicon Mac, but nobody has tried it on an Intel Mac yet. The Windows zip is made on Linux (with llvm-mingw) and played under Wine; GitHub's Windows checks that it starts and finds the games in Steam, but nobody has played a battle on a real Windows machine yet. Trying either and saying how it went would help a lot.

## What it is based on

OpenXcom3D stems from **OpenXcom Extended** at exactly this commit:

| | |
|---|---|
| Repository | **https://github.com/MeridianOXC/OpenXcom** |
| Branch | **`oxce-plus`** |
| Commit | **`f0134ef8065799c7723953d64b565f7832bfd782`** (2026-09-29 15:04:49 +0200, Meridian: "Merge remote-tracking branch 'SupSuper/master' into oxce-plus") |
| Version | **OpenXcom Extended 8.7.1 (v2026-09-19)** |

All changes on top of it are in one file, [`openxcom3d.patch`](openxcom3d.patch) (it applies with `git apply` to a clean checkout of that commit):

- [`src/FirstPerson/`](src/FirstPerson): the 3D view, an engine add-on (renderer, controller, sounds, options), one file per topic and commented throughout;
- hooks in the core (69 files, about 3,800 lines, a quarter of them the shot's own in `ProjectileFlyBState`): see the patch;
- [`mod/OpenXcom3D/`](mod/OpenXcom3D): the data mod that switches it on.

`src/` and `mod/` in this repository are the same files as in the patch, for reading. Built with `-DOXCE_FIRSTPERSON=OFF`, it is plain OXCE again.

## Thanks

To the open-source community and the GNU project, whose tools and licence make work like this possible, and to the **OpenXcom** and **OpenXcom Extended** developers — SupSuper, Meridian and everyone who contributed — for doing an amazing job keeping this game alive. OpenXcom3D is only a small addition on top of their work.

To **John Carmack** and **id Software**, for spearheading 3D games. Wolfenstein 3D, Doom and Quake showed the world what a ray cast through a grid and a fast loop could do, and every first-person game since stands on their shoulders, this one included: its 3D view is a ray caster at heart. The cheats in the 3D view, **Doom mode**, **IDKFA** and **IDDQD**, are a small tribute to you. Thank you, guys!

To **tapahob**, for the kill feed (pull request #314).

To **Dioxine and the XPiratez team** and **Solarius Scorch and The X-Com Files team**: the original games' civilians lie in corpse pictures from your mods (GitHub issue #311). Thank you!

The original games and their data belong to their owners. OpenXcom, OpenXcom Extended and OpenXcom3D are free software under the [GNU GPL v3](LICENSE).

I wish you all health, and enjoy playing.

*OpenXcom3D team · b0realis, mumble, tapahob*<br>
Special thanks to our testers, **Spinx42** and **SufferNot**. Without them we’d be nowhere.
