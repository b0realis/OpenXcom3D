# OpenXcom3D 1.21 · Battle gallery

Two original games, ten mod setups and fifteen screenshots from the 1.21 development build. Select any picture to open the full-size capture.

[Mod gallery · sheet 1](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/gallery-01.png) · [Mod gallery · sheet 2](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/gallery-02.png) · [How we tested](#what-we-tested)

**Before you play** — use your own original game data and install each mod separately. In **Mods**, select the master game, enable the listed add-on if needed and turn on **OpenXcom3D**. The rows below are separate setups. Only ROSIGMA was tested on top of 40k.

| Game or mod | Select as master | Enable alongside OpenXcom3D | Battle test |
| --- | --- | --- | --- |
| [UNEXCOM 1.5.2](#unexcom) | UNEXCOM | Small Launcher fix | Passed after extraction and fix |
| [Bureau 11 0.2.4](#bureau-11) | UNEXCOM: Bureau 11 | — | Passed with asset errors |
| [40k 039](#40k) | 40k | — | Passed |
| [ROSIGMA 3.3](#40k-with-rosigma) | 40k 039 | 40k ROSIGMA Submod | Passed |
| [Area 51 0.9.8b](#area-51) | UFO | Area 51 | Passed |
| [Community Map Pack 0.8 Vanilla](#community-map-pack) | UFO | Community Map Pack – Vanilla Edition | Passed with TFTD maps and routes |
| [Final Mod Pack 4.1](#final-mod-pack) | UFO | Final Mod Pack | Passed |
| [The X-Com Files 4.2](#the-x-com-files) | X-Com Files | — | Passed |
| [X-Piratez v.o2](#x-piratez) | X-Piratez | — | Passed |
| [The World of (Terrifying) Silence 2.8](#twots) | TFTD | The World of (Terrifying) Silence | Passed |
| [UFO: Enemy Unknown](#ufo) | UFO | — | Passed |
| [Terror from the Deep](#tftd) | TFTD | — | Passed |

## What we tested

On 23 December 2026 we tested the 1.21 development build on Apple silicon with OXCE 8.7.1 and the CPU renderer. We used the game's New Battle generator in separate profiles and checked the active mod IDs and mission content. This matters because a skipped mod can leave you playing the original game.

Each setup ran once with sprites and once with voxel units. We switched from rotated 3DIso to first person and back, then reopened the sprite battle save in a fresh process and checked the mission, map dimensions, unit count and rendering. With a second Final Mod Pack mission and a local Bureau 11 repair trial, **28 battle runs and 14 reloads passed**. The original Bureau 11 package still logged the errors described below.

New Battle skipped some items when filling the Hind, Ventura and café inventories in UNEXCOM, X-Piratez and The X-Com Files. ROSIGMA logged a version-format warning. We confirmed the expected mods and mission content in each case.

The gallery uses sprite units. We revealed terrain for the overviews and positioned the camera or a soldier for some shots. These checks cover the sampled battles. Full campaigns, every item, audio playback, GPU rendering and other mod combinations remain untested here.

## UNEXCOM

**[UNEXCOM 1.5.2](https://mod.io/g/openxcom/m/unexcom) needs two setup steps on this build.** The mod menu reports version 1.5 for the 1.5.2 download (file 6082187).

1. Extract the mod so that `mods/IDT_UNEXCOM/metadata.yml` exists. Keep the original ZIP outside `mods`. The archive lacks an explicit top-level directory entry, so the game skipped it and started UFO in our ZIP-only test.
2. Put the [Small Launcher fix ZIP](unexcom-152-ufopaedia.zip?raw=1) in `mods` as a separate add-on. In **Mods**, select **UNEXCOM**, enable **UNEXCOM 1.5.2 - Small Launcher Ufopaedia fix** and **OpenXcom3D**, then confirm.

The extracted mod alone stopped during loading, even with OpenXcom3D disabled. It defines the same Ufopaedia article twice. The second entry refers to missing research `STR_REMAN_SMALL_LAUNCHER`. The optional ZIP restores the first entry's requirement for that article only. It leaves the original files intact. Use it only with this version of UNEXCOM. Bureau 11 runs independently.

**Suggested fix for the mod author.** Include the `IDT_UNEXCOM/` directory entry when packing the ZIP. In `Ruleset/ufopaedia_UNEXCOM.rul`, remove the second `STR_HUMAN_SMALL_LAUNCHER` article so the first entry keeps its valid research requirement.

<details>
<summary>Complete ruleset in the fix</summary>

```yaml
ufopaedia:
  - id: STR_HUMAN_SMALL_LAUNCHER
    requires:
      - STR_SMALL_LAUNCHER
```

</details>

[![A camouflaged Hind carrying the UNEXCOM squad between fields](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom.png)

*Soviet operations, rotated 3DIso. The cutaway shows the squad inside the Mi-24 Hind. The battle loaded with the fix enabled.*

[![Two Sectopods between a tree and the hull of a UFO](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom-sectopod.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/unexcom-sectopod.png)

*UNEXCOM, first person. Watch the gap between the tree and the hull. There’s a second Sectopod behind the first.*

## Bureau 11

Select [UNEXCOM: Bureau 11](https://mod.io/g/openxcom/m/unexcom-bureau-11) as its own master with UFO data. We tested the original ZIP and the extracted folder.

[![Five Bureau 11 operatives around a red Cadillac in a field](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11.png)

*Crop circle investigation, 3DIso. The agents have parked their Cadillac in the middle of a farmer's field.*

The battle ran and reloaded. We found six asset errors in the 0.2.4 download. Four reload sounds failed to decode (Heart Attack Gun, M3 Greasegun, M60 Hog and Ithaca 37). Three of those WAV files contain PNG images. Two Devil Axe images, `Gadget_Big.png` and `Gadget_Floor.png`, contain GIF data. We verified the files in the original archive.

**Suggested fix for the mod author.** Give both Devil Axe images a `.gif` extension and update their paths in `Ruleset/Gadgets.rul`. Restore the four reload recordings or point their entries in `Ruleset/Weapons.rul` to working sounds. We tested the following substitutions in a separate local copy and cleared all six errors on battle creation and reload. The original mod remains unchanged.

| Weapon | Existing reload sound used in the test |
| --- | --- |
| Heart Attack Gun | High Standard HDM |
| M3 Greasegun | United Defense M42 |
| M60 Hog | FN FAL |
| Ithaca 37 | Winchester Model 12 |

[![Two Sectoids in the field ahead of a Bureau 11 agent](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11-contact.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/bureau-11-contact.png)

*Bureau 11, first person. Two Sectoids show up in the field at dusk.*

## 40k

We tested [40k 039](https://mod.io/g/openxcom/m/40k) with UFO data and the optional chapter changes off.

[![Red-armoured foes and a towering walker beyond the barricades at an Ork base](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/40k.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/40k.png)

*Ork base assault, first person. A glance to the left of the gate reveals what is waiting behind the barricade.*

## 40k with ROSIGMA

Select **40k 039** and then enable [ROSIGMA 3.3](https://mod.io/g/openxcom/m/rosigma). Both mods also loaded directly from their original ZIPs together.

[![An enemy in red armour in the trench ahead of the player's gold weapon](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/rosigma.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/rosigma.png)

*Guard outpost defence, first person. A close contact in the trench, with more silhouettes along the ridge.*

## Area 51

[Area 51](https://mod.io/g/openxcom/m/area-51) runs as a UFO add-on. The original ZIP and the extracted folder both loaded.

[![Blackbird and troops just outside the perimeter fence](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/area-51.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/area-51.png)

*Area 51 base assault, 3DIso. The Blackbird has landed just short of the fence on a 40 × 80 map.*

## Community Map Pack

The [Vanilla edition](https://mod.io/g/openxcom/m/community-map-pack) uses **both games**. Extract the pack, then merge the `MAPS` and `ROUTES` folders from your own TFTD installation into the pack's corresponding folders. Keep the pack's existing files. Select UFO and enable the pack.

[![Skyranger between snow-covered houses and fenced fields](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/community-map-pack.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/community-map-pack.png)

*Snow Village, 3DIso. The recovery mission used the pack's snow-covered barns, roofs and village terrain. We checked the map data for `IDT_SNOWVILBAN`.*

## Final Mod Pack

[![A Skyraider landing among brick warehouses and loading yards](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack.png)

*Industrial Slum, 3DIso. The Skyraider sets down between brick warehouses on a UFO recovery mission.*

[![A green Waspite above the tiles beside a swimming pool](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack-waspite.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/final-mod-pack-waspite.png)

*Final Mod Pack, first person. Three tiles separate the soldier from a Waspite by the swimming pool.*

## The X-Com Files

[![A lone agent in a café with a courtyard fountain beyond the doors](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-com-files.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-com-files.png)

*Church of Dagon apprehension, 3DIso. A lone agent starts behind the counter, a few steps from the courtyard.*

## X-Piratez

[![A pirate aiming past striped drums towards the industrial catwalks](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-piratez.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/x-piratez.png)

*Chem Town, first person. Three drums sit between the landing party and the overhead walkways.*

## TWoTS

[![A translucent Hallucinoid fills the sights between the pillars of a submerged ruin](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/twots.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/twots.png)

*The World of (Terrifying) Silence, first person. A Hallucinoid drifts into view among the submerged ruins.*

## UFO

[![A rifle trained on the scout's door under a starry sky](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/ufo.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/ufo.png)

*UFO: Enemy Unknown, first person. A farm track leads straight to the scout's door after dark.*

## TFTD

[![Aquanauts inside the Triton with a weapon crossing the foreground](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/tftd.png)](https://raw.githubusercontent.com/b0realis/OpenXcom3D/33aa5e7249d3c1a6035969b743f699061d61c73a/mods/v1.21/tftd.png)

*X-COM: Terror from the Deep, first person. Looking back along the crowded troop compartment before the aquanauts disembark.*

[Back to OpenXcom3D](../../README.md#games-and-mods) · [Illustrated play guide](https://b0realis.github.io/OpenXcom3D/play.html)
