#pragma once
/*
 * ==============================================================================================
 *  OpenXcom3D: a first-person 3D battlescape for OpenXcom Extended
 * ==============================================================================================
 *
 *  Our philosophy
 *
 *  - Faithful first. The 3D view should feel as if it had shipped with UFO: Enemy Unknown on
 *    the day the game came out.
 *  - Another camera on the same battle. The original rules decide everything: time units,
 *    energy, accuracy, line of fire, reaction fire, doors and morale. The 3D view only shows
 *    what the game does.
 *  - Only the original assets: the game's own maps, voxel shapes, sprites, palette and sounds.
 *  - Every addition is a setting. Jumping, night vision as gear, falling, FPS-style shooting
 *    and dual wield can all be switched off.
 *  - Light on the engine. Our code lives in this folder, the core only gets small hooks, and
 *    without the OpenXcom3D mod nothing changes.
 *  - Runs anywhere: a software renderer on the CPU, no graphics card needed.
 *  - Written for people: descriptive names, and a comment for every function and every block.
 *
 *  Date: 2026-10-19
 *
 *  We wish everyone all the best and all health!
 * ==============================================================================================
 */
/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */

/*
 * FirstPersonViewShared.h: the constants and small helpers that the FirstPersonView*.cpp files
 * share (proportions of the voxel world, timings, dithering, colour shading, noise, the tiny
 * fonts). Only those files include it (everything here is private to each of them).
 */
#include <algorithm>
#include <cmath>
#include <limits>
#include <SDL.h>
#include "../Battlescape/Position.h"

namespace OpenXcom
{

/// Where the dither pattern (see dither) starts on the picture being drawn: 0, 0, but for 3DIso's, which carries it along
/// as the picture scrolls, so its pixels keep their pattern (see FirstPersonView::draw). One picture is drawn at a time.
extern int DitherShift[2];

namespace
{

// ---- Numbers ----

const double Pi = 3.14159265358979323846;
/// The size of one tile in voxels on each axis: 16 across (x, y), 24 up (z).
const float CellSize[3] = { (float)Position::TileXY, (float)Position::TileXY, (float)Position::TileZ };
const float Infinity = std::numeric_limits<float>::infinity();

// ---- Sprites ----

/// Unit and item sprites are 32x40 isometric frames; this buffer fits a 2x2 unit.
const int SpriteBufferSize = 64;
/// Sprite upscaling (an option): how much bigger the smooth copy is (xBRZ), and from how many
/// screen pixels per sprite pixel on it is used (further away the original looks as good).
const int UpscaleFactor = 4;
const double UpscaleFrom = 1.6;
const double UpscaleFromSmooth = 1.35;   // ...a unit drawn smooth goes back to its pixels only below this (see useSmoothVersion)
const Uint32 SmoothHoldMs = 500;         // ...and its last smooth picture stands in for a new one being made, if drawn this recently (ms)
/// With "Finest", units', items' and effects' copies are this many times bigger (finer up close,
/// 2.25 times the memory); the soft smoke frames keep UpscaleFactor.
const int FinestUpscaleFactor = 6;
/// How many upscaled frames are kept (the least recently used goes; a unit's 64x64 frame is 64 KB
/// at 4x, 147 KB at 6x: about 26 or 59 MB when full).
const size_t UpscaleCacheFrames = 400;     // the smoothed frames a view keeps (see upscaledSprite)
const size_t IsoUpscaleCacheFrames = 1200; // ...3DIso's, its terrain's frames too: a map's worth (see prepareIsoSmoothArt)
/// The softened shading inside a ramp: a neighbour more than this many shades from a pixel's own
/// (an outline, a highlight) never mixes in; each colour moves this much of the way (all of it) to
/// the neighbours' Gaussian average.
const int UpscaleSoftenShades = 1;
const float UpscaleSoftenAmount = 1.0f;
/// The detail pass ("Smooth+", "Finest"): each colour is pushed this much further away from
/// the average of its neighbours of the same ramp, where they differ by more than this (out of 255).
const float UpscaleDetailAmount = 0.5f, UpscaleDetailThreshold = 3.0f;
/// A small feature ("Finest" keeps them as xBRZ draws them): an original pixel brighter or darker
/// than every one of its solid neighbours, at least this many of the 8, by this much luminance.
const int UpscaleFeatureNeighbours = 6;
const float UpscaleFeatureContrast = 20.0f;
/// A thrown item flies as its voxel model (its inventory picture given volume): this many voxels
/// per picture pixel (a grenade's picture, about 12 pixels, is a third of a tile across),
/// turning end over end this many times a second.
const double ThrownItemScale = 0.35, ThrownItemSpin = 1.6;

// ---- Timings and limits ----

/// How long doors take to open in the view, in milliseconds, so you see them move (the game's
/// own doors open at once): a door swinging on its hinge, a UFO door sliding aside.
const Uint32 DoorSwingTime = 500, UfoDoorTime = 600;
/// The rounds that landed since the view's last frame (Map::noteShotLanded) are caught up on only if
/// that frame was at most this many milliseconds ago; a view that wasn't drawing for longer (the map
/// shown, the aliens' turn watched there, a screen on top) starts from now, or every round that
/// landed meanwhile would flash its sparks and beam at once (see FirstPersonView::followShots).
const Uint32 LandedShotsCatchUpTime = 1000;
/// Without a weapon shown in hand, a straight shot's laser (the trajectory) starts this many voxels
/// along the game's line, past the hand (see FirstPersonView::drawTrajectoryPath), and so does our own
/// round that went unseen (see FirstPersonView::ownRoundLeft).
const float TrajectorySkip = 14.0f;
/// Animated terrain (water, machinery, the lights and lit floors of UFOs) steps to its next
/// frame every CalmFrameTime milliseconds in the view, cross-fading over the whole step. The
/// game steps every 100 ms, which up close made whole lit panels blink five to ten times a
/// second: a photosensitivity hazard (WCAG 2.3 allows at most three flashes a second). At this
/// pace a two-frame blink is a soft pulse of about 1.6 Hz.
const Uint32 CalmFrameTime = 320;
/// The cross-fade shows the next frame on a growing share of the pixels, in a dot pattern. Between two colours
/// near each other (a light pulsing, water shimmering: the same hue, at most this many shades apart) the dots
/// are the palette's ordinary shading. Between colours far apart (a piston's gold band where its grey rod was,
/// steps folding flat) they are a coarse speckle, and a part in motion stood in it nearly all the time (the
/// owner, on XPiratez's T'leth base: "some animated parts look bad ingame (3d) while lifts and some parts are
/// superb"). So where a voxel's colours in the two frames are far apart it goes over whole, at the step's
/// middle. Not a part whose animation is a light: two pictures taking turns (a pad pulsing, a lamp blinking), or
/// frames that keep their pattern of shades while the colours change (a dance floor's tiles going through eight
/// hues; TFTD's pyramid floors): those the cross-fade is there to soften (see CalmFrameTime), whatever their
/// colours (VoxelModel::pulse; pulsingFrames in FirstPersonViewTerrain.cpp). At three steps a second nothing changes back and
/// forth three times a second either way.
/// In full colour with "Smooth light" the card mixes the two frames smoothly instead, near or far.
const int AnimatedNearShades = 3;
/// ... and how alike the shades of two successive frames must be, on average, for the part to count as such a
/// light (the correlation of the shades of the pixels that change: 1 the same pattern, 0 none in common). In
/// XPiratez's T'leth base the parts in motion have 0.21 (pedestals), 0.59 (steps folding flat) and under 0 (a
/// hatch); a dance floor 1.00, the pyramid's floors 0.94.
const float AnimatedPulseAlike = 0.7f;
// A part turned from its art (the mod's table `turned:`, see turnFromArt): how much wider (voxels) than the far rims of
// the discs below a height's row of the art has to be for a disc of its own. A row's width goes by half pixels, a third
// of a voxel.
const float TurnedRimSlack = 0.5f;
/// The art of an animated part that stands still in the view, its shape showing none of what changes, is drawn as a
/// sprite (see FirstPersonView::artOverlay) if at least this many pixels change outside the shape (counted over its
/// eight frames): a pixel or two glinting on a lava floor's edge isn't worth a sprite on every tile of the field.
const int ArtOverlayMinPixels = 4;
/// The marks on a UFO's tiles in FirstPersonView::_ufoPhaseOfTile, above the pulse phase (bits
/// 0-3): a tile of the UFO, and one of its outer skin (beside a tile that isn't the UFO's).
const Uint8 UfoTileBit = 0x80, UfoSkinBit = 0x40;
/// How strongly a UFO's light colours its inside (its tiles under its roof), per unit of its
/// glow there (0.12 low down inside, see findUfos): by day, and more on top of it at night. So
/// the inside takes about a fifth of the light's colour by day, two fifths at night (an even
/// tint, see FirstPersonView::shade), where its hull outside keeps its detail with less.
const float UfoInsideTint = 1.8f, UfoInsideTintNight = 1.5f;
/// Setting "Surface relief" (the graphics card's rays: FirstPersonGpuShaders.h, RELIEF): how far a
/// step of one shade's brightness in a face's drawing tilts the face, as the tangent of the
/// angle, for Subtle and for Strong. At Strong, walls drawn as smooth ramps of shades (inside a
/// UFO, a base) come out rippled; at Subtle they keep their look.
const float ReliefSubtle = 0.5f, ReliefStrong = 1.0f;
/// Setting "Metallic surfaces" (the card's rays, see ShadeSource): a UFO's parts are metal. The sun glints on them, as
/// tight as MetalShine (the exponent of the highlight) and MetalSun shades bright at its middle; seen along its face a
/// hull shows the sky's light, up to MetalRim shades; and whatever lamp lights it (the flashlight, a flare, a shot)
/// gleams where the face is turned to the eye, MetalLamp of that light again (it was 0.8: close under the flashlight, at
/// 7 tiles, a hull's drawing went nearly white at night; halved on the owner's word). A highlight makes a colour up to
/// MetalBrightest shades brighter than its drawing has it, in its own colour group, and no more than MetalRoom of the
/// shades it is from its group's brightest (what is drawn bright already was a white patch). With "Reflections" the hull shows what
/// its face mirrors, tinted by its own colour, MetalMirror of it at most (seen along the face; a third of that head on).
/// And it is speckled (the owner: "Finish with speckle also"): one voxel in MetalFlakeEvery is a flake turned up to
/// MetalFlakeTilt its own way, glinting MetalFlake shades where the sun or a lamp catches it, as tight as MetalFlakeShine.
const float MetalShine = 14.0f, MetalSun = 3.5f, MetalRim = 2.0f, MetalLamp = 0.4f, MetalBrightest = 3.5f, MetalRoom = 0.5f, MetalMirror = 0.35f;
const float MetalFlakeTilt = 0.35f, MetalFlake = 3.0f, MetalFlakeShine = 40.0f;
const int MetalFlakeEvery = 5;
/// Tactical flares: how long they burn (seconds), how far their light reaches (voxels), and how
/// many can burn at once.
const float FlareLife = 60.0f, FlareReach = 150.0f;
const size_t FlareMax = 8;
/// A unit's shadow from a tactical flare (GitHub issue #73; the owner: a stretched soft shadow, see
/// FirstPersonView::recordFlareShadow): at most this long (voxels, 3 tiles), widening to this many
/// times the unit's soft shadow's radius at its end, at most this many shades dark (by the flare's
/// light at the feet, 0..1, times FlareShadowShades), and none from a flare fainter than this there.
const double FlareShadowMaxLength = 48.0, FlareShadowWidening = 1.6;
const int FlareShadowMaxSteps = 5;
/// A unit's shadow from the sun (see FirstPersonView::recordSunShadow): SunShadowShades shades dark in full daylight (the
/// terrain's sun shadow, RoofShade), solid but for its rim and its far end (SunShadowDensity), and SunShadowWidening
/// times its width at the feet at its far end: a body narrowing to its head, the sun's light coming in parallel.
const float SunShadowShades = 2.0f, SunShadowDensity = 2.2f;
const double SunShadowWidening = 0.7;
const float FlareShadowShades = 8.0f, FlareShadowMinPower = 0.06f;
/// Pixel size Auto (the option at 0): views up to this size get full detail, bigger ones blocks
/// of 2. A 1920x1080 screen at the default battlescape scale makes a 960x540 view, which ran at
/// 40-51 FPS in a busy town; in blocks of 2 it holds 60 and looks almost the same.
const int AutoPixelMaxWidth = 640, AutoPixelMaxHeight = 400;
/// Setting "Render scale" on Auto: the scales it steps through (percent each way), finest first (see FirstPersonView::noteDrawTime).
const int RenderScaleSteps[] = { 100, 85, 75, 67, 60, 50 };
const int RenderScaleStepCount = sizeof(RenderScaleSteps) / sizeof(RenderScaleSteps[0]);
const double RenderScaleBudget = 0.8; // the share of a frame's time (at the game's frame-rate limit) the view's drawing may take
const double RenderScaleSpare = 0.85; // it goes a step finer when that step's time, reckoned from this one's, is under this share of the budget
const int SmallViewPixels = 320 * 200; // a view of at most this many pixels (the cards' cameras, the small and medium map camera) is never drawn with bigger pixels

// ---- Proportions of the voxel world ----

/// Top of the ground-level floor, in voxels (floors are solid in voxel layers 0-1).
const float GroundTop = 2.0f;
/// The discreet map edge (setting): a small red dot on the floor along the edge every this many
/// voxels (16 to a tile), this far inside the edge, this big across (voxels).
const float EdgeDotSpacing = 16.0f, EdgeDotInset = 3.0f, EdgeDotSize = 2.5f;
/// X-COM's voxels aren't cubes. The isometric art is drawn in 2:1 dimetric with one pixel per
/// voxel up, where a true projection of cubes would draw 1.22 pixels: one voxel up is sqrt(2/3)
/// of one voxel across. The camera works in true proportions; rays walk the voxel grid.
const double ZScale = 0.81649658092772603;
/// A voxel unit (setting "Voxel units") is painted by its sprites as pictures taken at its height up to a camera this many
/// degrees above its chest, along the isometric view's slant from higher (see VoxelUnitModel::colours).
const double VoxelSlantAbove = 15.0;
/// A voxel unit's voxel (half a voxel big) is drawn as a square this many voxels wide, so that no gaps show between them,
/// and at most this many pixels from its middle (right up against the camera).
/// A voxel body's voxel: a cube this big (the body's own measure: a cell of its grid), drawn at most VoxelSplatHalfMax
/// pixels each way from its middle, cut to its six-sided outline once it's over VoxelOutlineFrom pixels each way.
const double VoxelCubeEdge = 0.5, VoxelSplatHalfMax = 48.0;
/// On the processor a body whose cubes are smaller than this on the screen (half their width seen corner on, pixels)
/// is drawn in blocks of 2 cells each way, under half of it in blocks of 4 (see recordVoxelUnit).
const double VoxelCoarseHalf = 0.6;
const float VoxelOutlineFrom = 1.5f;
/// At most this many voxel units' bodies are made a frame (each takes a few milliseconds; see VoxelUnits).
const int VoxelBuildsPerFrame = 1;
/// What the game draws over a voxel unit's sprite (flames, bubbles) is drawn this many voxels nearer than the unit, over
/// its body's front.
const double VoxelOverlayNearer = 8.0;
/// 3DIso: how much nearer than a pile's picture the map's mark on a body out cold counts, so it lies over it (voxels; see drawFloorItems).
const double IndicatorNearer = 0.5;
const float ZScaleF = (float)ZScale;
/// An isometric sprite pixel across is 1/sqrt(2) of a voxel (32 pixels span a tile's diagonal).
const double SpritePixelX = 0.70710678118654752;
/// Setting "Realistic hitboxes" (see FirstPersonSpriteHits.cpp): how far a voxel of a line of fire may be in front of or
/// behind a unit's picture card and still meet it, in voxels: a line steps up to a voxel along each axis at a time, so
/// the card is that thick that no line slips through it between two steps.
const double SpriteHitSlab = 0.8;
/// Setting "Realistic hitboxes": how far a round's point of impact on a unit's picture is pushed out towards the
/// shooter for the armour side and body part it hits, in voxels (about the radius of the game's hit shape of a
/// soldier, which would have stopped the round on its near side; see FirstPerson::spriteHitRelative).
const double SpriteHitPush = 6.0;
/// Setting "Hitboxes" with "Realistic hitboxes": a unit's tested picture is outlined where it shows (see
/// FirstPersonView::noteTestedPictures): no farther than what's drawn there and this much more, in voxels (in the
/// view showing the battle the card tested is the one drawn, the picture as near; in another camera's it stands
/// upright, a little off the leaning card drawn).
const float TestedPictureDepthSlack = 0.5f, TestedPictureDepthSlackElsewhere = 4.0f;
/// Setting "Quick deaths" (see FirstPersonQuickDeaths.cpp): how long each frame of a quick fall shows (ms: the game's own
/// pace, BattlescapeState::DEFAULT_ANIM_SPEED a frame; GitHub issue #58: the fall needn't hurry, nothing waits for it),
/// and the most fall frames it shows (a fall is surely over after that many: the armors have 3 or so, mods may give more).
const Uint32 QuickFallFrameTime = 100;
/// A voxel body going down by the game's own fall shows each of its fall's shapes (one for each death frame, then lying)
/// this long, ms: at the frames' own pace the whole fall was over in a third of a second, and read as standing, then a
/// pile (the owner: "does it have any death animation? It is perceived as standing - and a pile on floor").
const Uint32 VoxelFallShapeTime = 170;
/// Setting "See-through corpses" on a voxel body lying on the floor (see drawFloorItems): it is in the way of an aim whose
/// line passes within this far of its middle on the ground, voxels (a heap; a big unit's wreck), and is drawn at this
/// share of the ghost opacity.
const double VoxelCorpseReach = 9.0, VoxelWreckReach = 18.0, VoxelCorpseFaint = 0.6;
/// And only where it is in the way: the aim ends on a unit standing behind it; or the aim's line goes through the body
/// itself, under its own top where it leaves the body's reach, and ends VoxelCorpsePast or more beyond that (a tile:
/// looking at the body, or over it at what lies behind, it is solid).
const double VoxelCorpsePast = 16.0;
/// Or the aim goes down past it: it ends this far or more under the body's floor, voxels (half a level), its line meeting
/// that floor within the body's reach (looking down a lift's shaft past a body on the lift).
const double VoxelCorpseDownPast = 12.0;
/// A Celatid's voxel body hovers as its picture's frames do: up and down by this much (voxels), once in this long (ms),
/// swelling and shrinking by this share meanwhile (the owner: "Celatid should have some movement in voxel units also").
const double CelatidBob = 1.2, CelatidSwell = 0.04;
const Uint32 CelatidBobTime = 1400;
/// A body the unit table names "animation: pulse" (a jellyfish: TFTD's Hallucinoid) beats the same way, slower and a
/// little more: up and down by PulseBob (voxels), once in PulseTime (ms), swelling and shrinking by PulseSwell.
const double PulseBob = 1.5, PulseSwell = 0.05;
const Uint32 PulseTime = 1800;
/// A hit unit flinches back and flashes for this many milliseconds (see FirstPersonView::watchUnits), the flash up to
/// HitFlashShade shade steps brighter at the hit (settings "Hit flash" and "Muzzle flashes", which turns every flash
/// off); a downed unit's body flashes the same way.
/// Blood from a body sprays from BodySprayHeight voxels above the floor it lies on.
/// A UFO rule whose most damage is no more than this is a mission site set on the map with a UFO's rules (X-Com Files'
/// museum, bank, barn...), not a craft: its terrain's sets aren't UFO hulls (see FirstPersonView::collectUfoDataSets).
const int UfoSiteDamageMax = 1;
/// Our own craft's face the art never shows, along the way the craft doesn't mirror, looks inside when more of the craft is
/// no further than this many voxels in front of it (see FirstPersonView::mirroredColor).
const int CraftAcrossReach = 48;
/// ... and the space in front of such a face is the craft's cabin when its roofed floor goes on at least this many voxels
/// (half a tile) with no face met: less is the lip of a plate jutting out past a diagonal wall, outside (the Lightning's
/// corners; see FirstPersonView::mirroredColor).
const int CraftCabinDepth = 8;
/// A pane of glass (see paneOfGlass): a wall whose art's holes join into a patch of at least this many pixels (a fence's
/// gaps and a chain-link mesh are smaller). Broken, its edges stay: a band BrokenPaneEdgeMin to BrokenPaneEdgeMin +
/// BrokenPaneEdgeExtra voxels wide round the inside of its frame (see FirstPersonView::addBrokenPaneEdges).
const int GlassPaneMinPixels = 40, BrokenPaneEdgeMin = 1, BrokenPaneEdgeExtra = 2;
/// A window of small panes (see paneOfGlass; GitHub issue #75's follow-up: a house's window split by bars): its art's hole
/// patches of at least GlassSmallPaneMin pixels add up to GlassPaneMinPixels, with at most GlassMeshPatchesMax patches
/// smaller than that (a fence's mesh has many more), on a wall whose shape covers at least GlassWallCoverMin of its plane.
const int GlassSmallPaneMin = 10, GlassMeshPatchesMax = 6;
const float GlassWallCoverMin = 0.5f;
/// A pane of painted glass (see paneOfGlass; the owner, of X-Com Files' market: its pale panels let the map see through,
/// "the building should have translucent windows all around"): a wall the game sees through whose shape is solid
/// (covering at least GlassPaintedCoverMin of its plane) and whose art, with no pane-sized hole, is at least
/// GlassPaintedPaleMin pale bluish glass: colours no darker than GlassPaleMinChannel in any channel, their blue no more
/// than GlassPaleBlueSlack under their red, their channels within GlassPaleSpread of each other (cave rock, wood, a
/// decorated wall or a craft's hull is far less).
const float GlassPaintedCoverMin = 0.9f, GlassPaintedPaleMin = 0.5f;
const int GlassPaleMinChannel = 150, GlassPaleBlueSlack = 8, GlassPaleSpread = 70;
/// Glass only in a window (the owner: "barn windows in farm are just openings as before without glass", then "railings
/// open"): a big pane's wall covers at least GlassBigPaneCoverMin of its plane (barbed wire, a blasted breach, an arch's
/// thin frame less); a window's wall reaches at least GlassWallTopMin voxels up (a deck railing stops lower); painted glass
/// and the glass filled into openings only in a wall at most GlassThinRowsMax voxel rows thick (an ice cave's rock, a
/// plane's fuselage more).
const float GlassBigPaneCoverMin = 0.3f;
const int GlassWallTopMin = 20, GlassThinRowsMax = 3;
/// A slot in a pane's wall (see FirstPersonView::fillPaneOpenings): the game's shape without a voxel for this many voxels
/// up at most, between its own solid voxels: a bar of the frame goes on through it.
const int GlassSlotMost = 2;
/// Window glass breaking (FirstPersonView::spawnGlassShards; the owner: "glass shatters (by the travelling bullets)
/// ... only visual and for visceral feel"): shards from GlassShardsAcross voxels of the pane at most, falling, and,
/// where a round went through, GlassShardsAtHit flying on with it and GlassGlints glints; none from a pane further
/// than GlassSeenFar voxels away (30 tiles, as debris), and heard fading to a quarter at GlassHeardFar voxels.
const int GlassShardsAcross = 48, GlassShardsAtHit = 16, GlassGlints = 6;
const float GlassSeenFar = 480.0f, GlassHeardFar = 640.0f;
const Uint32 HitFlinchTime = 220;
const float HitFlashShade = 6.0f;
const float BodySprayHeight = 4.0f;
/// A unit going down as it hovers over no floor comes down to the ground in 3D (GitHub issue #62, see
/// FirstPerson::noteAirFall), falling by this gravity, in voxels a second a second (a level of 24 voxels in half a second).
const double AirFallGravity = 192.0;
/// A unit struck in the air that the game never sends down counts as landed after this long, in milliseconds (see
/// FirstPerson::startAirFall).
const Uint32 AirFallWait = 3000;
const int QuickFallMaxFrames = 32;
/// Sprites stand like cards facing the camera, leaning with the view's pitch; looking down
/// further than this many degrees, a card leans only this far, so it stays above the floor
/// instead of lying in it (see drawSprite).
const double CardTiltMax = 45.0;
/// Looking up, a card leans only this far (its top comes towards the camera): a unit right
/// beside the soldier leaning in by much more lurched at the camera.
const double CardTiltUpMax = 10.0;
/// A card standing high above the eye also leans towards the eye, by how much steeper than
/// CardTiltUpMax it is, at most this far: a unit straight overhead faces down at the soldier
/// instead of showing its edge (see drawSprite).
const double CardTiltSteepMax = 80.0;
/// A hull's card (a big unit that doesn't walk: a tank, a turret, a hover tank, a Cyberdisc) lies back this far, in
/// degrees, whatever the view's pitch, and further only as the view looks down further: its picture is drawn from
/// above, its roof showing, and upright it showed that roof to the soldier like a lid (see drawSprite, hullLayBack).
const double HullLayBack = 50.0;
/// A hull's card steeply above the eye leans towards the eye as any other card does (lying back there it turned its
/// back on a soldier below it and wasn't drawn at all: a Cyberdisc overhead): the lying back fades out over this
/// many degrees of the card's elevation above the eye.
const double HullLayBackFade = 30.0;
/// A unit's card leans back only as far as the terrain behind it leaves room (see FirstPersonView::cardLeanRoom): looked at
/// up its picture of UnitCardHeight rows (at the setting "Unit size") every CardLeanStep voxels of height, across its
/// body CardLeanHalfWidth voxels each way every CardLeanSideStep (so a picket fence's gaps don't let it through), out to
/// CardLeanReach voxels behind it, staying CardLeanMargin voxels short of what it finds there. CardLeanFree: more than any
/// card leans (CardTiltMax, HullLayBack), no limit.
const double UnitCardHeight = 40.0, CardLeanStep = 4.0, CardLeanMargin = 1.0, CardLeanHalfWidth = 5.0, CardLeanSideStep = 2.0;
const double CardLeanFree = (HullLayBack + 5.0) * Pi / 180.0;
const int CardLeanReach = 48;
/// How far a unit's card leans, in radians, positive with its top towards the camera (see drawSprite): with the
/// view's pitch, between CardTiltMax looking down and CardTiltUpMax looking up; a card steeply above the eye
/// towards the eye by how much steeper than CardTiltUpMax it stands, up to CardTiltSteepMax; a hull's lying back
/// by layBack at least (in radians, 0 for any other card), less the higher above the eye it stands.
inline double cardTilt(double pitch, double elevation, double layBack)
{
	const double degree = Pi / 180.0;
	double tilt = std::clamp(pitch, -CardTiltMax * degree, CardTiltUpMax * degree);
	if (elevation > CardTiltUpMax * degree)
	{
		tilt = std::max(tilt, std::min(elevation - CardTiltUpMax * degree, CardTiltSteepMax * degree));
	}
	if (layBack <= 0.0) return tilt;
	const double lying = std::min(std::clamp(pitch, -CardTiltMax * degree, 0.0), -layBack);
	const double above = std::clamp(elevation / (HullLayBackFade * degree), 0.0, 1.0);
	return lying + (tilt - lying) * above;
}
/// How far the view can look up or down, in degrees: all but straight up and down (the camera
/// keeps its heading there).
const double MaxPitch = 89.0;
/// Setting "Obliteration", 3DIso without its 3D effects (see FirstPersonView::fadeObliterated): a unit blown apart goes its
/// burst's colour over ObliterationTintMs from the hit, and fades out over its fall (its death frames, the game's
/// animation step each); one not falling ObliterationFallWait ms after the hit fades out as if it fell then. Its death
/// cry fades out with it (see FirstPersonMode::deathCryPlayed).
const Uint32 ObliterationTintMs = 600, ObliterationFallWait = 1500;
/// See-through smoke over a unit the soldier sees veils it by at most this many see-through steps
/// (of FirstPersonView::SeeThroughLevels) in all, however much smoke lies in front: it stays clear.
const int UnitVeilMax = 5;
/// Setting "Water warble": under the sea, up to FirstPersonView::WaterPatches patches of stirred water at a time, each a spot in the world
/// WaterPatchRadius voxels round (give or take a third) drifting WaterPatchDrift voxels a second, living WaterPatchLife ms
/// (up to half as long again) and fading in and out over WaterPatchFade ms; on the picture it moves the pixels round its
/// middle sideways (and half as much up and down) in waves WaterWaveShare of its radius long, by up to WaterBendMost pixels
/// (WaterBendShare of its radius on the screen, at least WaterBendLeast). Its radius on the screen is at most
/// WaterPatchWidest of the picture's height (see FirstPersonView::waterWarble).
const double WaterPatchRadius = 14.0, WaterPatchDrift = 1.8;
const Uint32 WaterPatchLife = 6000, WaterPatchFade = 1500;
const double WaterWaveShare = 0.6, WaterBendShare = 0.03, WaterBendLeast = 1.2, WaterBendMost = 2.5, WaterPatchWidest = 0.22;
/// ...in 3DIso at least WaterIsoLeast of the picture's height round (the map's own projection draws a tile small: round a
/// soldier the patch was a few pixels, and its bend a pixel in its middle only).
const double WaterIsoLeast = 0.09;
/// A unit the game sees that the smoke hides is drawn over the smoke as a white silhouette, this share of its pixels (see
/// FirstPersonView::drawSmokeSilhouettes).
const float SmokeSilhouetteShare = 0.35f;
/// Through night vision smoke's shade (0 brightest .. 15 darkest, of the goggles' colours) is kept between these, and is
/// mixed with the shade of what is behind it by the numbers (see drawSprite). Mixed by the see-through tables, it came
/// out as the nearest colour of any group, and the goggles show a colour by its shade alone, which says nothing of how
/// bright that colour was: dark smoke over a dark night glowed in bright green swirls and rings (a player, GitHub issue
/// #183: "neon green halos ... thinking it's an energy aura").
const int SmokeNightBrightest = 7, SmokeNightDarkest = 12;
/// The see-through smoke keeps this share of its colours (the rest turned to grey; see softSmokeFrame).
const float SmokeColorKept = 0.35f;
/// Where the night value takes over by day, by the game's shade where the smoke hangs (0
/// brightest .. 15 darkest): the day value up to the first, the night value from the second,
/// blended between (an alien base's dark rooms, an unlit room). On a night mission the night
/// value holds anyway (the battle's darkness, on the same scale: see smokeOpacityAt).
const float SmokeNightFromShade = 3.0f, SmokeNightToShade = 12.0f;
/// Eyes with heat vision (the armor's heatVision, in percent: how much of the smoke they see
/// through, by the game's sight rules) see the see-through smoke that much thinner (a player: a
/// scout drone's 50% heat vision didn't look any better), but never less than this share of it,
/// so smoke stays in sight (see FirstPersonView::setSmokeSight).
const float SmokeSeenMin = 0.2f;
/// A lying sprite's rows below its anchor lie on the floor, each this many voxels nearer the
/// camera: one isometric pixel down is sqrt(2) voxels along the floor towards the viewer.
const double LyingRowVoxels = 1.41421356237309505;
/// Things on the ground are drawn standing on the floor slab the view builds (two voxels thick),
/// raised out of whatever solid they are in by at most this many voxels (see standingHeight).
const int StandRaiseMax = 4;
/// The bloom over a pixel too dark to show its colour group's hue (palette luminance, 0..255,
/// below DarkGlowLuma: night's black, the void past the map) adds the glow's own colour, as much
/// of it as brightens by DarkGlowStepLuma for each shade of brightening, about what a shade up a
/// dark colour group does (see FirstPersonView::drawLightHalos); a brighter pixel goes up its own
/// colour group as before.
const float DarkGlowLuma = 28.0f;
const float DarkGlowStepLuma = 10.0f;
/// A floor the art draws as a box of liquid (XPiratez's sewers under its bases: a green block about
/// half a level tall, though the game gives it only the floor's thin slab of voxels and slows
/// walking through it; a player: "very intentionally about thigh deep"): the art's outline must be
/// a tile-wide box this many voxels tall, LiquidMinHeight to LiquidMaxHeight, matching it on this
/// share of their pixels together (see liquidHeightOf), and walking it must cost more time units
/// than a plain floor.
const int LiquidMinHeight = 6, LiquidMaxHeight = 20;
const float LiquidOutlineMatch = 0.97f;
/// Setting "Parts without shape" at Lifts (the default): a part without a shape whose art stays low on its own tile (the
/// big mods' crops, broken glass; GitHub issues #56, #52) shows too, drawn solid as the map draws it: all but
/// LowArtOutside of its drawn pixels inside the floor's diamond swept up by LowArtMaxHeight voxels (half a level: knee
/// to thigh high). Art lying flat inside the diamond is laid in the voxel layer LowArtFlatLayer, on top of a floor's slab
/// (layers 0-1, see GroundTop), not in it (see buildRelief).
const int LowArtMaxHeight = 12;
const float LowArtOutside = 0.03f;
const int LowArtFlatLayer = 2;
/// Setting "Parts without shape" (Lifts or All): an object the art draws as a tile-wide block, CropBlockMinHeight to
/// CropBlockMaxHeight voxels tall (its outline and the box's sharing CropBlockMatch of their pixels together; X-Com
/// Files' wheat: 14 voxels, its ears above the block costing a few percent), whose own voxels fill under
/// CropBlockVoxelShare of the block (the wheat: a floor's slab and four thin posts; GitHub issue #56), stands as a
/// solid block of it (see cropBlockOf, buildCropBlock); knee to waist high at most, and only one walks through.
const int CropBlockMinHeight = 4, CropBlockMaxHeight = 16;
/// An object's upright ghost on the tile's west or north edge stands this many voxels into the tile, clear of the
/// wall there (a wall is two voxels thick; see buildGhost).
const int GhostWallClearance = 2;
/// Setting "Wall paint": the faces of walls the isometric art never shows (a west wall's west face, a north wall's
/// north face) take the paint of the side they face, from a wall whose face the art does show (see
/// FirstPersonView::findWallPaints). A choice of three on the tab (a player, GitHub issue #111); since GitHub issue
/// #264 it has no row there and is always All rooms (the owner: "lets have All rooms always and thats it. ... leave
/// options in code and comment what every setting means!": FirstPerson's HiddenSettings, which gives a profile with
/// another value All rooms; OPENXCOM3D_ALL_SETTINGS=1 lists its row again). Each choice is a level of
/// FirstPersonView::WallPaint's kind, a paint showing where its kind is at most the setting:
/// - WallPaintArt (0, "As the art"): no paint at all: both faces of every wall show the art of the face the map shows,
///   as the 3D view did before #111 (from behind a house its rooms' beige, inside a room the brick of its front);
/// - WallPaintEachSide (1, "Each side"): a building's outer walls take the paint of the side they face, its outside or
///   the room inside; the walls between its rooms keep the art on both faces;
/// - WallPaintAllRooms (2, "All rooms", the one played): the walls between rooms too, each face in the paint of the
///   room it faces; and the back of a display (a wall whose art animates: an alien base's entertainment panels) a
///   plain wall's (GitHub issue #264).
enum WallPaintLevel { WallPaintArt = 0, WallPaintEachSide = 1, WallPaintAllRooms = 2 };
/// Wall paint: in place of a colour group, every voxel of a wall's hidden face takes the paint (a wall with nothing to
/// see through; see FirstPersonView::findWallPaints). The card's shader has the number too (wallPaintColor).
const int WallPaintWhole = 255;
/// Wall paint: the back of a display takes the paint of the nearest plain wall made of the display's own frame (see
/// FirstPersonView::findWallPaints): a colour group is the frame's when DisplayFrameGroupShare of the display's still
/// voxels on its shown face (those no frame of its animation changes) are in it, and a plain wall is made of it when
/// DisplayFrameMatch of its shown face is in the frame's groups (the alien base's grey wall on a pedestal, not the
/// cave's rock beside it, whose brown veins the panels' frames lack). None that close: the closest there is.
const float DisplayFrameGroupShare = 0.05f, DisplayFrameMatch = 0.9f;
/// Wall paint: a room is lined with displays when at least this many of its walls of one kind (west or north) facing into
/// it are displays, and at least half of them (see FirstPersonView::findWallPaints: the alien base's ring of a hallway).
const int RoomLinedLeast = 4;
// Setting "Reflections": the units a mirror shows (window glass, still water, a UFO's metal): the nearest MirrorUnitsMost
// within MirrorUnitReach voxels of the eye across the map, each MirrorUnitNumbers numbers and its eight pictures
// (see FirstPersonView::mirrorUnits, and mirrorUnit in the shader).
const int MirrorUnitsMost = 12;
const double MirrorUnitReach = 20 * 16.0;
const int MirrorUnitNumbers = 8;
/// An object with voxels is a flat picture on an edge (a poster, moved clear of the wall likewise, see buildModel)
/// when it is thinner than that and at least this many voxels high and wide.
const int PosterMinExtent = 6;
/// An object without voxels that no one can walk through is built as a body from its art when the art draws at
/// least this many pixels (of a frame's 32 x 40: a console, a rack; see artBody).
const int ArtBodyMinPixels = 500;
const float CropBlockMatch = 0.92f, CropBlockVoxelShare = 0.5f;
/// A mass of foliage (a big tree's crown, see foliageArt; GitHub issue #59): at least FoliageGreenShare of its art's drawn
/// pixels green (greener than red and blue by FoliageGreenMargin), its voxels filling FoliageBulkShare of the tile or
/// more. Drawn leafy on a tile without a floor (carveLeaves): a voxel left out by a fixed pattern with LeafHoleChance
/// percent by its depth from the surface (1, 2, 3, 4 voxels in), none deeper.
/// A layer of an object's game shape is a scatter of lone voxels (palm fronds, see scatteredLayers) with at least
/// ScatterLeastPins voxels, ScatterLoneShare of them touching no other; at least ScatterLeastLayers such layers and the
/// object is made from its art on them, as leaves ScatterLeafHalf voxels either side of their line's middle.
const int ScatterLeastPins = 3, ScatterLeastLayers = 5, ScatterLeafHalf = 1;
/// Palms (the mod's table `palms:`, see FirstPersonView::buildPalmCrowns): a frond is joined to the crown's middle, the
/// voxels within PalmCoreHalf of the trunk's axis each way, by a stem PalmStemDarker shades darker than the frond.
const float PalmCoreHalf = 4.5f;
const int PalmStemDarker = 2;
/// A unit's picture or voxel body is cut off at the floor over its head, the first one above it through the levels open
/// between (a UFO's hall two levels high), as the map draws that floor over it; looked for up to UnitCeilingLevels levels
/// up, and not where it would leave less than UnitCeilingCutLeast of the unit's height. Drawn so (FirstPersonView::ceilingOver)
/// and met so by the lines of sight and fire (FirstPersonSpriteHits.cpp: a player, GitHub issue #291, of a Final Mod Pack
/// Salamandron two levels down, "HUGE units ... clip THROUGH ceilings, and CAN be both spotted, and killed this way").
const double UnitCeilingCutLeast = 0.65;
const int UnitCeilingLevels = 3;
const float ScatterLoneShare = 0.9f;
const float FoliageGreenShare = 0.6f, FoliageBulkShare = 0.4f;
const int FoliageGreenMargin = 4;
const int LeafHoleChance[] = { 60, 45, 30, 15 };
/// Setting "See-through crops": the share of the pixels on which the view draws the solid ghosts (the crops, flower beds
/// and rubble above: VoxelModel::solidGhost), near or far, apart from the ghosts' opacity; off, all of them.
const float SeeThroughCropOpacity = 0.75f;
const int PlainFloorWalkCost = 4;
/// The floor under such a liquid is drawn this many shades darker than the liquid's top, so its
/// surface (a ghost, see buildLiquid) reads as a layer above it.
const int LiquidBottomShades = 3;
/// A floor or wall whose voxels leave out most of its art (a catwalk's grating given a few voxels a
/// layer, a railing posts on every other layer, so shots go through: see sparseArt): its voxels all
/// within ArtFillPlaneDepth voxels of its plane (a floor's bottom, a wall's edge), filling under
/// ArtFillShare of the cells of that plane its art draws, of which there are ArtFillMinCells at least
/// (not a scrap of trim).
const int ArtFillPlaneDepth = 4;
const float ArtFillShare = 0.5f;
const int ArtFillMinCells = 40;
/// A floor is still water (see buildModel, RuleFirstPerson::getStillWater) where this much of its art or more is of
/// the water's colour groups: a tile of grass with a few blue flowers is none.
const float StillWaterLeast = 0.15f;
/// Setting "Flashlight": Far light (see FirstPersonView::pointLight): the light stands this many voxels off the surface
/// the crosshair's line meets (and AimLightLift off a floor or a ceiling), lights what is within AimLightReach voxels
/// of it (six tiles: a small flare's pool), AimLightPower shades at its middle, and the line is followed this far at
/// most (voxels).
const float AimLightOff = 6.0f, AimLightLift = 10.0f, AimLightReach = 96.0f, AimLightPower = 12.0f, AimLightFarthest = 16.0f * 300.0f;
/// Setting "3DIso flashlight": Cursor (see FirstPersonView::pointLight): a light standing at the cursor, lighting round it as a
/// lamp does, brightest at its middle (CursorLightPower shades, as the far light's) and falling off by a light's square law
/// beyond a core of CursorLightCore voxels, faded smoothly to nothing at CursorLightReach (seven tiles), down to a twentieth of a
/// shade (CursorLightLeast), so no rim. It was the far light's (see above), a shelf of light two tiles round and cut off at a
/// quarter of a shade five tiles out (the owner: "can the cursor flashlight in 3DIso make a natural light that decays from the
/// cursor center (not an evenly lighted circle?)").
const float CursorLightCore = 20.0f, CursorLightReach = 112.0f, CursorLightPower = 12.0f, CursorLightLeast = 0.05f;
/// A wall drawn flat reads its art as on the tile's edge through all its thickness (see buildModel, wallPlane): its
/// art may reach this many pixels over the sprite's middle, and the game's shape of it this many voxels from the edge.
const int WallPlaneSlack = 2, WallPlaneThick = 5;
/// The floor a lying sprite's rows lie on (items, corpses) rises towards the camera with the ground
/// in front of it, a step or a slope (see lyingRise), so they lie on it rather than in it (a
/// player's report: items on stairs and slopes sank into them): the ground looked for up to
/// LyingRiseMax voxels above the item's floor, the slope at most LyingSlopeMax (voxels up for each
/// voxel towards the camera).
const int LyingRiseMax = 12;
const double LyingSlopeMax = 1.5;
/// Something lying on sloping ground (a ramp, the steps of stairs; a player: items there, seen
/// from the side, sank half into it) lies level at the ground's height under its middle, drawn
/// over the steps round it (the owner: "just on top of stairs at half height"; see
/// FirstPersonView::groundPlane): the plane through the ground's surface at 5x5 points round it,
/// GroundPlaneReach voxels out from it each way (a lone item's within its tile, a big corpse's
/// over its four), the surface looked for from GroundPlaneProbe voxels above the item's floor
/// down to as far below, the plane then lifted onto the highest of those points (resting on the
/// edges of steps) by at most GroundPlaneLiftMax; the depth test gives way by the ground's rise
/// within that reach, at most SlopeItemDepthBiasMax voxels (more would show it through a wall).
const double GroundPlaneReach = 6.0, GroundPlaneReachCorpse = 12.0, SlopeItemDepthBiasMax = 6.0;
const int GroundPlaneProbe = 12, GroundPlaneLiftMax = 4;
/// Bullet holes and scorch marks (see drawDecals): a mark's radius, in voxels, per step of its
/// size (a bullet hole is size 1, a scorch 3); drawn at most this much of the view's height from
/// its middle, right against it (so one mark never fills the view); a bullet hole's core this
/// many shades darker (its edge by the mark's own darkness, 4), so it shows on busy textures such
/// as the desert's sand.
const double MarkRadius = 0.3;
/// Setting "Gore" (see FirstPersonView::addGore): a drop's stain, in voxels for each pixel of its size (4 to 8:
/// about 0.7 to 1.3 voxels, a little more or less at random: it splashes as it lands), and the pool a burst leaves on the
/// floor where the body stood, in voxels for each tile of its size across (half a tile across for one tile big).
const float GoreDropRadius = 0.16f, GorePoolRadius = 4.0f;
/// A shade on the ground (see drawGroundShade: a unit's shadow, scorched earth) darkens only what lies on the ground
/// right there: within GroundShadeHeight voxels of its height, and never less than GroundShadeDepth along the view.
/// (It was GroundShadeDepth along the view alone. Looked at from low and far, the same floor half a voxel under the
/// shade's plane is many voxels further off along the ray, the more the further away: a scorch stopped at a straight
/// line a few tiles ahead, "the dark explosion patches on the ground are cut off at a certain distance", and a unit's
/// shadow was gone beyond seven tiles.)
const double GroundShadeDepth = 3.0, GroundShadeHeight = 2.0;
/// A shade on the ground lies where a pixel's ray meets its plane, unless the scene there is more than GroundShadeInFront
/// (along the view, true proportions) nearer: then where the ray ends, on what stands on the ground (see drawGroundShade).
const double GroundShadeInFront = 0.25;
const double MarkMostOfView = 0.25;
const int BulletHoleCoreShades = 7;
/// Unexplored terrain turns misty with distance (see shadeHit): blended towards the haze from
/// UnexploredMistFrom to UnexploredMistTo times the game's sight range (10 to 30 tiles at its
/// usual 20), at most UnexploredMistMax of the way, so far shapes are a soft blue-grey, never
/// sky-coloured boxes; the distance haze still takes them fully at the view's reach.
const float UnexploredMistFrom = 0.5f, UnexploredMistTo = 1.5f, UnexploredMistMax = 0.6f;
/// Terrain is a shade darker for every DistanceShadeVoxels of distance (20 tiles), or for every
/// DistanceShadeReachParts-th of the view's reach when that is longer (setting "View distance"), so
/// terrain at the reach, and the ground beyond the map's edge out to the horizon, is no darker at
/// 200 tiles than at 60 (at 200 the far ground sank into its darkest, all but black, shades before
/// the haze reached it).
const float DistanceShadeVoxels = 320.0f, DistanceShadeReachParts = 3.0f;
/// The setting "Unseen terrain" (see shadeHit). Fog: the shapes grow a shade darker every
/// UnseenFogDarkening voxels away (10 tiles, as 0.9 drew them), and a fog rises over them from the
/// game's sight range (at most UnseenFogFromMax of the view's reach) to the reach, as thick as the
/// setting "Distance haze" has it: all at Normal (UnseenFogNormal), half at Light (UnseenFogLight),
/// none at Clear. Visible: drawn as seen terrain is, each colour then toned UnseenToneShare of the
/// way to a slate grey (UnseenToneRgb's hue) as bright as itself (see updateColors).
const float UnseenFogDarkening = 160.0f, UnseenFogFromMax = 0.5f, UnseenFogNormal = 1.0f, UnseenFogLight = 0.5f;
const float UnseenToneShare = 0.4f;
/// Setting "Gore": a body fire killed is drawn charred, each colour keeping CharKept of itself in a grey as bright as it, the
/// whole at CharBrightness (see SceneColors::charTint; the owner, GitHub issue #310: "several shades darker / more greyscale").
const float CharKept = 0.35f, CharBrightness = 0.6f;
/// A unit's flat sprite and its own tile (see ownTileHalf): what lies inside the tile, OwnTileMargin voxels in from its edges
/// (where the walls stand), from OwnTileDrop voxels under its feet to OwnTileRise over them, hides no part of it, as the map
/// draws a unit after its own tile's object (the owner on GitHub issue #315: soldiers' legs gone in crops, in 3DIso and first person).
const double OwnTileMargin = 2.5, OwnTileDrop = 1.0, OwnTileRise = 24.0;

/// ...the half width, round the sprite's anchor, of the part of its own tile that never hides a unit's flat sprite standing
/// (a two by two unit's four tiles; `unitSize` its tiles across, 0 for no unit): 0 for any other sprite (an item, smoke, a body lying).
inline double ownTileHalf(int unitSize, bool lying)
{
	return unitSize > 0 && !lying ? 8.0 * unitSize - OwnTileMargin : 0.0;
}
const float UnseenToneRgb[3] = { 78.0f, 88.0f, 110.0f };
/// The sea's waves (the mod's water, TFTD's sea: see FirstPersonView::waveHeight): trains of waves
/// crossing, each its length from crest to crest (voxels, 16 to a tile), its heading (radians
/// from east towards south), its speed (voxels a second) and its share of the height (together
/// 1). Each flattens out from fadeFrom to fadeTo voxels away, before its lines grow finer than the
/// pixels and shimmer. Its crests bend along their length, bendDepth voxels to and fro over
/// bendLength (straight crests crossing drew a regular lattice of diamonds further out).
struct WaveTrain { float length, heading, speed, share, fadeFrom, fadeTo, bendLength, bendDepth; };
const WaveTrain WaveTrains[] = {
	{ 56.0f, 0.6f, 11.0f, 0.5f, 320.0f, 640.0f, 173.0f, 11.0f },  // the swell, three and a half tiles long
	{ 31.0f, -0.4f, 8.0f, 0.32f, 200.0f, 400.0f, 109.0f, 7.0f },  // a second swell across it
	{ 17.0f, 2.4f, 5.0f, 0.18f, 100.0f, 200.0f, 61.0f, 4.0f } }; // the chop, about a tile long, running against them
const int WaveTrainCount = (int)(sizeof(WaveTrains) / sizeof(WaveTrains[0]));
/// A wave's crest is WaveShades lighter than the sea's plain colour and its trough as much darker;
/// above FoamFrom of the height (-1 .. 1) a crest breaks into foam (the plain colour FoamShades
/// lighter), more of it towards the top; below -DeepFrom a trough takes the sea's deep colour.
const float WaveShades = 2.0f, FoamFrom = 0.5f, DeepFrom = 0.3f;
const int FoamShades = 2;
/// The sea is shaded no darker than this shade of its colour group (0 brightest .. 15 darkest)
/// unless the place is really dark (see DarkOverflowFrom): the last shades of TFTD's sea colours
/// are all but black, and its troughs at dusk were black blotches.
const int WaterDarkestShade = 12;
/// The sea's plain and deep colours (RGB) where a map's water is a dark floor standing in for it
/// (TFTD's liner and cargo ship, round their hulls): TFTD's own sea's green and teal.
const float StandInSeaPlain[3] = { 31.0f, 155.0f, 110.0f }, StandInSeaDeep[3] = { 0.0f, 120.0f, 120.0f };
/// The sine the waves are made of is a table of this many steps a turn: cheap for every pixel of sea.
const int WaveSineSteps = 1024;
/// The purple haze of a unit under our mind control (see FirstPersonView::setControlHaze) creeps in
/// from this share of the way from the middle of the view to its corners, fully at the corners.
const float ControlHazeFrom = 0.45f;
/// The units' facing rings (see FirstPersonView::drawFacing): the arrow reaches this many voxels out
/// from the ring, this many to each side at its base.
const double FacingArrowLength = 7.0, FacingArrowWidth = 4.0;
/// The facing icon (setting "Facing icons", see drawFacing) is on a unit at this share of its height.
const double FacingIconHeight = 0.6;
/// A rocket's or a cannon shell's lasting trail (see spawnTrailSegment): its white specks hang this
/// many seconds, at random between the two (a player: they lasted "far, far too long" at 25 to 35,
/// "cut their particle lifetime down 2 thirds"; the owner: the specks only, not the smoke puffs).
const float TrailSpeckLifeLeast = 8.0f, TrailSpeckLifeMost = 12.0f;
/// A helmet camera's feed (the soldier cam, the map camera) gets a spell of TV static now and then,
/// not all the time (the owner's ask: "gradually from zero to lots of static and back down - the
/// duration random, the speed random and interval between static random - from 10s to 2 min"):
/// StaticGapShortest to StaticGapLongest ms after the last one, it lasts StaticSpellShortest to
/// StaticSpellLongest ms, rising to a peak of StaticPeakLeast to StaticPeakMost of the pixels and
/// falling back, each over StaticRampLeast to StaticRampMost percent of it, at random (see
/// FirstPersonView::updateStaticSpell). With a bad signal
/// (the hardest missions, inside a UFO: "more interference is expected") a low static all the time,
/// BadStaticFloor, and spells more often, longer and stronger (the Bad... values).
const int StaticGapShortest = 10000, StaticGapLongest = 120000;
const int StaticSpellShortest = 2500, StaticSpellLongest = 8000;
const float StaticPeakLeast = 0.35f, StaticPeakMost = 0.85f;
const int StaticRampLeast = 25, StaticRampMost = 45;
const float BadStaticFloor = 0.03f;
const int BadStaticGapShortest = 5000, BadStaticGapLongest = 40000;
const int BadStaticSpellShortest = 3000, BadStaticSpellLongest = 10000;
const float BadStaticPeakLeast = 0.5f, BadStaticPeakMost = 0.95f;
/// The setting "Camera artifacts" Light (a player, GitHub issue #121: the feed "LESS neat when Camera
/// becomes illegible for longer than say, 250ms"; the owner: lighter grain and static, and nothing
/// unreadable for longer than 250 ms, the effect's character kept): the bad signal's low static at
/// LightStaticFloorShare of Normal's, the spells as they come but at LightStaticSpellShare of their
/// peak (at most 0.29 of the pixels: never a snowstorm), and each glitch (blocks, green squares, a
/// tear, a freeze) shortened in proportion so its kind's longest lasts LightGlitchLongest ms, on
/// any signal (a frame or two late to end, still well under 250 ms on the screen).
const float LightStaticFloorShare = 0.5f, LightStaticSpellShare = 0.3f;
const int LightGlitchLongest = 150;
/// Under night vision the aimed path (see FirstPersonView::drawTrajectory) is light in the goggles,
/// as a laser sight is: its core this share white, the rest the goggles' brightest green (dithered:
/// a white-green, the owner's choice), in a green glare; a forced arc's dashes turn to dots
/// (colour can't tell it from a normal arc there), NightForcedDotSize pixels across, one every
/// NightForcedDotSpacing pixels along the path on the screen.
const float NightLightWhiteShare = 0.5f;
/// A straight shot the game will refuse (no line of fire; the owner's ask after a player's report)
/// shows its laser dimmed: dark red, this share of its pixels (dithered), its dot no brighter.
const float RefusedLineOpacity = 0.5f;
const int NightForcedDotSize = 2;
const float NightForcedDotSpacing = 8.0f;
/// A level of a map is underground at its edges when at least this share of its outer ring of
/// tiles is rock: a wall or an object (the rock a base or a cave is cut into), or a floor with
/// something over it (a base's sewers). 100% on every base, colony and Cydonia map seen; at
/// most 65% at ground level outdoors, trees, fences and roofed houses included.
const float UndergroundRingShare = 0.9f;
/// The rock round and over an underground map is mottled over this many shades (see rockColor),
/// from this shade of the colour group of the map's own rock (see chooseGround).
const int RockMottleShades = 3, RockBaseShade = 6;
/// From orbit (see FirstPersonView::airlessSkyColor) the Earth fills the view from its edge down:
/// the sine of how far below the level the edge is (20 degrees, a station's low orbit); the glow
/// of its air in a band this high over the edge (in the same sines).
const float OrbitEarthEdge = 0.34f, OrbitAirGlow = 0.035f;
/// Over the Moon the Earth hangs high in the south-east (a unit direction: x east, y south, z up),
/// its disc this big (the cosine and the sine of its radius, 3.2 degrees: bigger than it really
/// looks, so it shows on the low-resolution view).
const float MoonEarthDirection[3] = { 0.433f, 0.75f, 0.5f };
const float MoonEarthCos = 0.99844f, MoonEarthSin = 0.0558f;
/// A rain or snow cloud deck (and a void's wisps: see FirstPersonView::skyColor) is mottled by its
/// noise over this many of the sky's 32 bands either way.
const float CloudDeckMottle = 14.0f;
/// A colour shaded past the darkest of its group turns black only where the place is really
/// dark (see shadeHit): the light there (the game's, less lamps, the flashlight and flares; 0
/// brightest .. 15 darkest) from DarkOverflowFrom (none of it, the group's darkest instead) to
/// DarkOverflowTo (all of it), dithered between. A lit house is 2, the Piratez hideout's rooms
/// about 4.5, a night field at the edge of a soldier's light about 6.5, far from it 15.
const float DarkOverflowFrom = 5.0f, DarkOverflowTo = 8.0f;
/// Detail in the half-dark (the owner, play-testing: a stone wall flat grey at dusk while the brick wall behind it kept its
/// detail): what the 3D view adds to the place's own light (the face's turn, a sun shadow, distance; on the card a crease
/// too) takes a colour towards its group's darkest only part of the way it has left (that way times extra / (way +
/// extra)), so colours the place's light still tells apart, as the map shows them, never all become the group's darkest;
/// the place's own light as ever (and past its group's end, the fade to black where the place is really dark: there the
/// extra comes back in over the first shade past it). Smooth in every input: a jump where the place's light crossed 0, as
/// daylight does, made a still eye's sub-pixel creep speckle the ground. The card's shader has the same, keptDetail.
/// @param shade The face's shade, all of it. @param placeShade The place's own (the game's light, lamps and flares).
/// @param color The face's colour, unshaded.
/// @return The shade to give the colour.
inline float keptDetail(float shade, float placeShade, Uint8 color)
{
	const float extraShade = shade - placeShade, room = 15.0f - (color & 15) - std::max(0.0f, placeShade);
	if (extraShade <= 0.0f) return shade;
	return room > 0.0f ? placeShade + room * extraShade / (room + extraShade) : placeShade + extraShade * std::min(1.0f, -room);
}

/// The darkest shade (0 brightest .. 15 darkest) the isometric map's night vision leaves near the
/// soldiers (Map::NIGHT_VISION_SHADE): the 3D view's night vision lights the tiles and the open
/// ground no darker, and the units too in the map's first debug vision mode (see mapShade).
const int NightVisionShade = 4;
/// A ceiling under rock (see underRock) whose plain colour is this far down its group (its shade,
/// 0 brightest .. 15 darkest) or further shows its top's pattern, its middle shade stopping
/// RockMottleShades short of the darkest, as the rock beyond the map (see shadeHit): dark rock
/// sank into one flat darkest colour. Brighter art (a base's grey roof plates) keeps its plain
/// ceiling: its top's pattern is the iso art's shading.
const int DarkCeilingShade = 8;
/// A shot's mark goes where its line meets what the view draws, searched from this many voxels
/// back along the line (an object's art can stand out in front of its collision shape; see
/// spawnShotImpact).
const float ImpactSearchBack = 8.0f;
/// A shot that ends with no surface drawn along its line and nothing solid within this many voxels
/// of its end ended in the open (off into the sky, where the game's line leaves the map): no impact
/// at all (see spawnShotImpact).
const int ImpactSolidReach = 2;
/// A part without shape whose art is bars on the floor's two back edges is a cage, built on all
/// four edges (see cageArt): each drawn column ends at most this many rows below the back edges'
/// line, and there are at least CageMinColumns on each edge.
const int CageEdgeRows = 3, CageMinColumns = 2;

// ---- Colour helpers ----

/// Ordered dithering (a 4x4 Bayer matrix): a threshold per pixel, used to turn fractional
/// shades, washes and gradients into the 8-bit palette's whole colours without banding.
const float Bayer[4][4] = {
	{ 0 / 16.0f, 8 / 16.0f, 2 / 16.0f, 10 / 16.0f },
	{ 12 / 16.0f, 4 / 16.0f, 14 / 16.0f, 6 / 16.0f },
	{ 3 / 16.0f, 11 / 16.0f, 1 / 16.0f, 9 / 16.0f },
	{ 15 / 16.0f, 7 / 16.0f, 13 / 16.0f, 5 / 16.0f } };

/**
 * The dithering threshold (0 .. 15/16) for a pixel: something covering a fraction f of the
 * screen is drawn on the pixels where dither(x, y) < f.
 */
inline float dither(int x, int y) { return Bayer[(y + DitherShift[1]) & 3][(x + DitherShift[0]) & 3]; }
/// The same for a point already counted on the world (3DIso's map pixels with the map's offset): no shift on top.
inline float ditherFixed(int x, int y) { return Bayer[y & 3][x & 3]; }
/**
 * Darkens a palette colour within its 16-colour group, like the game's StandardShade (each
 * group runs from bright to dark): anything that would spill into the next group becomes black.
 * @param color The palette index.
 * @param shade How many steps darker (0 or less: unchanged).
 */
/// A colour's run of shades (see FirstPersonView::bloodShaded): it ends at a shade near black (its channels adding up to
/// under BloodRunBlackest), at one brighter than the shade before, or at one of another hue, more than BloodRunHueMost
/// degrees off (both coloured).
const int BloodRunBlackest = 12;
const double BloodRunHueMost = 45.0;

inline Uint8 shadeColor(Uint8 color, int shade)
{
	if (shade <= 0)
	{
		return color;
	}
	const int shaded = color + shade;
	if (shaded > 255 || ((shaded ^ color) & 0xF0))
	{
		return 0x0F;
	}
	return (Uint8)shaded;
}

/**
 * A smooth step from 0 (at or below edgeLow) to 1 (at or above edgeHigh), easing in and out.
 */
inline float smoothstep(float edgeLow, float edgeHigh, float value)
{
	const float progress = std::clamp((value - edgeLow) / (edgeHigh - edgeLow), 0.0f, 1.0f);
	return progress * progress * (3.0f - 2.0f * progress);
}

// ---- Noise (clouds, flicker, scattering) ----

/**
 * A well-mixed hash of two integers: the same pair always gives the same pseudo-random bits.
 */
inline Uint32 hash2(int x, int y)
{
	Uint32 mixed = (Uint32)x * 374761393u + (Uint32)y * 668265263u;
	mixed = (mixed ^ (mixed >> 13)) * 1274126177u;
	return mixed ^ (mixed >> 16);
}

/// How many star cells go to a radian of the sky, up and down (see starCell).
const float StarCellsARadian = 160.0f;

/**
 * The star cell a direction of the sky lies in, hashed (a share of the cells are stars: see
 * skyColor, airlessSkyColor). The sky is in rings, StarCellsARadian to the radian of elevation,
 * and each ring in as many cells as go round it at its height: a cell is as near square overhead
 * as at the horizon. (With as many cells to the radian of azimuth at every height, they narrowed
 * to slivers towards the zenith, all pointing at it: a player looking straight up at the stars
 * saw "warp speed".)
 */
inline Uint32 starCell(const float rayDirection[3])
{
	const float azimuth = std::atan2(rayDirection[1], rayDirection[0]), elevationAngle = std::asin(std::clamp(rayDirection[2], -1.0f, 1.0f));
	const float ring = std::floor(elevationAngle * StarCellsARadian);
	const float round = std::max(1.0f, std::floor(2.0f * (float)Pi * StarCellsARadian * std::cos((ring + 0.5f) / StarCellsARadian) + 0.5f));
	return hash2((int)std::floor((azimuth + (float)Pi) / (2.0f * (float)Pi) * round), (int)ring);
}

/**
 * Smooth value noise in [0, 1): a random value at every whole point of the plane, blended
 * smoothly in between.
 */
inline float valueNoise(float x, float y)
{
	// The grid square the point is in, and where in it (eased, so the blend has no creases).
	const int cornerX = (int)std::floor(x), cornerY = (int)std::floor(y);
	const float insideX = x - cornerX, insideY = y - cornerY;
	const float easeX = insideX * insideX * (3 - 2 * insideX), easeY = insideY * insideY * (3 - 2 * insideY);
	// The random values at its four corners, blended along x, then along y.
	auto cornerValue = [](int gridX, int gridY) { return (hash2(gridX, gridY) & 0xFFFF) / 65536.0f; };
	const float topLeft = cornerValue(cornerX, cornerY), topRight = cornerValue(cornerX + 1, cornerY);
	const float bottomLeft = cornerValue(cornerX, cornerY + 1), bottomRight = cornerValue(cornerX + 1, cornerY + 1);
	return (topLeft + (topRight - topLeft) * easeX) + ((bottomLeft + (bottomRight - bottomLeft) * easeX) - (topLeft + (topRight - topLeft) * easeX)) * easeY;
}

/**
 * Cloud-like noise: three layers of value noise, each finer and fainter than the last.
 */
inline float cloudNoise(float x, float y)
{
	return valueNoise(x, y) * 0.55f + valueNoise(x * 2.1f + 17.0f, y * 2.1f) * 0.3f + valueNoise(x * 4.3f, y * 4.3f + 31.0f) * 0.15f;
}

// ---- Tiny fonts, drawn into the world ----

/// 3x5 glyphs for the text on the yellow tape around the map border: rows top to bottom, each
/// row three bits with bit 2 the left column.
const Uint8 TapeFont[][5] = {
	{ 5, 5, 2, 5, 5 }, // X
	{ 0, 0, 7, 0, 0 }, // -
	{ 7, 4, 4, 4, 7 }, // C
	{ 7, 5, 5, 5, 7 }, // O
	{ 5, 7, 7, 5, 5 }, // M
	{ 0, 0, 0, 0, 0 }, // space
};
/// The tape's text, repeated along it, as glyphs of TapeFont: "X-COM  ".
const int TapeText[] = { 0, 1, 2, 3, 4, 5, 5 };
/// The numbered markers' stack over a unit with more than one (see FirstPersonView::drawMarkers): each this many pixels
/// (at the UI scale) over the one before, a pixel apart (the art is 13 pixels high, its tip the lowest), as the game stacks
/// the buttons.
const int MarkerStackStep = 14;
/// 3x5 digits for the numbered markers over the visible enemies, same layout as TapeFont.
/// A spray burst's marks (see FirstPersonView::drawSprayMarks): a dot of the line along them every
/// SprayDotSpacing voxels; each mark a pole SprayPoleVoxels high from the tile's floor (two thirds of a level; at least
/// SprayPoleMinPixels on the screen, far off), a mini target SprayTargetRadius pixels across on it
/// SprayAimVoxels up (the game aims the rounds at the tile's middle, waist high).
const double SprayDotSpacing = 4.0, SprayPoleVoxels = 16.0, SprayAimVoxels = 11.0;
const int SprayPoleMinPixels = 18, SprayTargetRadius = 3;
const Uint8 DigitFont[10][5] = {
	{ 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 3, 1, 7 }, { 5, 5, 7, 1, 1 },
	{ 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 2, 2 }, { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 } };
const int TapeTextLength = sizeof(TapeText) / sizeof(TapeText[0]);
/// The icons over the downed units with "Crosshair" (see FirstPersonView::drawDownedIcons): a body
/// whose tile is narrower on the screen than this share of the view's width counts as far off (its
/// picture only a few pixels across, about ten tiles off at the default field of view), taken
/// within about a tile of where the player points when its picture isn't under the pointer.
const double DownedFarTileShare = 0.05;

}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
