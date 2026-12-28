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
 * FirstPersonModeShared.h: the layout, timings and small helpers that the FirstPersonMode*.cpp
 * files share. Only those files include it (everything here is private to each of them).
 */
#include <cctype>
#include <climits>
#include <string>
#include <SDL.h>
#include "FirstPersonSdl.h"
#include "../Mod/RuleItem.h"

namespace OpenXcom
{

namespace
{

// ---- Layout of the top bar, the info panel, the crosshair and the soldier card ----
// In canvas pixels: the battlescape's base resolution divided by the UI scale (see
// FirstPersonMode::uiScaleFor), so the layout is the same on every screen size.

/// The top bar: its row, its height, and where its tool buttons sit (3D, HUD, INV) and how wide.
const int BarY = 1, BarH = 12;
const int ReadinessHeight = 6;
/// The game's own line at the top left (its debug messages and "Bug Hunt mode activated", see
/// FirstPersonMode::placeGameLine) goes this many pixels under the top bar (or the map camera's window).
const int GameLineGap = 1;
/// The compass (setting "Compass"): the disc's size, the room above it for the heading arrow, and
/// how far below the top bar it sits (canvas pixels).
const int CompassSize = 40, CompassArrowH = 7, CompassGap = 2;
/// The climb arrows beside the compass (see FirstPersonMode::updateClimbArrows): each ClimbArrowW x
/// ClimbArrowH pixels, the pair ClimbArrowsH high, ClimbArrowsGap pixels left of the dial.
const int ClimbArrowW = 13, ClimbArrowH = 9, ClimbArrowsH = 26, ClimbArrowsGap = 2;
/// The steps' costs round the compass (setting "Compass: step costs", see FirstPersonMode::updateCompassCosts):
/// each number CompassCostW x CompassCostH pixels, its middle CompassCostRadius from the dial's (clear of the
/// heading arrow on top of the dial), which takes CompassCostRoomX more room either side of the dial and
/// CompassCostRoomY above and below it.
const int CompassCostW = 14, CompassCostH = 8, CompassCostRadius = CompassSize / 2 + CompassArrowH + 4;
const int CompassCostRoomX = CompassCostRadius + CompassCostW / 2 - CompassSize / 2, CompassCostRoomY = CompassCostRadius + CompassCostH / 2 - CompassSize / 2;
/// A step onto ground dearer than plain ground's time units shows yellow, and red from this many percent of it.
const int CompassCostDearPercent = 160;
/// Turning by the rules: the compass warns this many degrees before the view reaches the
/// head's limit (HeadTurn), where looking further turns the soldier.
const double CompassWarnDegrees = 10.0;
const int ViewButtonX = 1, HudButtonX = 24, InventoryButtonX = 47, ToolButtonW = 22;
const int IsoFreeMarkSize = 17, IsoFreeMarksWidth = IsoFreeMarkSize * 3 + 4; // 3DIso research: the free camera's three marks under the top bar (see FirstPersonMode::updateIsoFreeMarks)
/// Where the squad buttons start, and the widths of the END and the previous / next buttons.
const int SquadX = 72;
const int EndTurnW = 30;
const int PrevNextW = 10;
const int IsoTurnButtonW = 14; // 3DIso: the top bar's two turn buttons after FREE (see FirstPersonMode::drawIsoTurnIcons)
/// Squad buttons shown at once (more scroll; more on a screen with room for them at their full
/// width, see layoutTopBar), the least width of one and the full width.
const int SquadWindow = 10, SquadMinW = 13, SquadFullW = 18;
/// A shotgun's pellets landing are each heard (the owner: "all pellets should impact, play sound and
/// show bulletholes"), but at most this many within PelletSoundWindow ms: the mixer has 16 channels,
/// and two shotguns' sixteen pellets at once would take them all (see FirstPersonMode::pelletLanded).
const int PelletSoundsAtOnce = 4;
const Uint32 PelletSoundWindow = 60;
/// ... and the pellets heard with a volley's round share this much of one sound's loudness between them (the round sounds as
/// the game plays it): the same sound started at once, each at full volume, adds up, so a toxigun's five at point blank
/// were five times as loud as one shot (a player, GitHub issue #300: "Harshly loud"). Now a volley is at most 1 +
/// PelletVolleyShare times as loud as a single round, however many pellets it has.
const float PelletVolleyShare = 0.5f;
/// The info panel, bottom left, and the width of a line of text in it.
const int PanelW = 150, PanelH = 54, PanelLineW = PanelW - 6;
/// The info panel's mana bar (a mod's mana, GitHub issue #77): a thin bar across both stat columns, in the gap between the
/// second stat row and the armour line (pixels from the panel's left and top; its width and height: 3, a frame round the
/// fill, as the map's).
const int PanelManaX = 3, PanelManaY = 41, PanelManaW = 141, PanelManaH = 3;
/// The crosshair's surface (square; room for the door mark left of the widest fire mode's shape, see DoorMarkX).
const int CrosshairSize = 47;
/// The analogue rangefinder's subject (setting "Rangefinder"), the scale's "1.7m": a standing soldier's picture from feet
/// to the top of the head, in voxels (measured on the view: soldiers put 12 and 20 tiles off stand 25 voxels tall).
const double RangeSubjectVoxels = 25.0;
/// One voxel up is this much of a voxel across, as the view draws it (the view's own ZScale, FirstPersonViewShared.h).
/// How far left of the crosshair's middle the analogue rangefinder's line ends, in canvas pixels.
const int RangeScaleGap = 28;
const double RangeVoxelRise = 0.81649658092772603;
/// How long a hit, a kill or a strike that did no harm marks the crosshair, in milliseconds.
const Uint32 HitMarkTime = 280;
/// A strike that did no harm (GitHub issue #82; the owner: "a mini blue shield to the lower left of the crosshair"): a
/// little shield, its top left corner this many pixels from the crosshair's centre (left and down), clear of every fire
/// mode's shape; its shape a row a string ('O' the outline, 'B' blue, 'L' a lighter blue along its left edge), its
/// colours the palette's nearest to these.
const int NoHarmShieldX = -17, NoHarmShieldY = 8;
const char *const NoHarmShield[9] = { "OOOOOOO", "OLBBBBO", "OLBBBBO", "OLBBBBO", "OLBBBBO", ".OLBBO.", ".OBBBO.", "..OBO..", "...O..." };
const int NoHarmShieldRed = 70, NoHarmShieldGreen = 130, NoHarmShieldBlue = 255;
const int NoHarmShieldLightRed = 170, NoHarmShieldLightGreen = 210, NoHarmShieldLightBlue = 255;
/// A door under the crosshair (GitHub issue #97: "a small green door icon beside the crosshair"; the owner then: "Move it
/// to the left of the crosshair"): a little door, its top left corner this many pixels from the crosshair's centre, level
/// with it and left of every fire mode's shape (psi's widest ring reaches 14 pixels out, its outline 15); its shape a row
/// a string ('O' the outline, 'G' green, 'L' a lighter green along its left edge, the knob in the outline's colour), its
/// colours the palette's nearest to these.
const int DoorMarkX = -23, DoorMarkY = -4;
const char *const DoorMark[9] = { "OOOOOOO", "OLGGGGO", "OLGGGGO", "OLGGGGO", "OLGGOGO", "OLGGGGO", "OLGGGGO", "OLGGGGO", "OOOOOOO" };
const int DoorMarkRed = 60, DoorMarkGreen = 200, DoorMarkBlue = 80;
const int DoorMarkLightRed = 160, DoorMarkLightGreen = 240, DoorMarkLightBlue = 150;
/// The crosshair on the open sky (nothing under it, see FirstPersonMode::aimAt): a shot aims at the
/// point this many voxels along its ray (20 tiles, the game's usual sight range), or nearer where
/// the ray leaves the map or the weapon's range ends. A point the soldier sees and can reach
/// costs no penalty a nearer one wouldn't, and the round flies on past it along the same line.
const double SkyAimReach = 320.0;
/// An FPS-style round at a unit's picture (setting "Realistic hitboxes") goes for a point this far beyond where
/// it leaves, through the very point of the picture under the crosshair (see FirstPersonMode::freeAimTarget), in
/// voxels: far enough that the whole voxels of the target keep its way true to a hundredth of a voxel at the picture.
const double FreeAimRoundReach = 2000.0;
/// An arcing shot or a throw at the open sky (GitHub issues #72 and #91; see FirstPersonMode::skyArcPoint): the points on
/// the crosshair's ray tried, from the point of air back towards the eye, this many voxels apart, for one whose arc stays
/// in the map and comes down on something.
const double SkyArcStep = 8.0;
/// The largest deviation the game's accuracy roll gives a successful roll (Projectile::
/// applyAccuracy: a roll under the accuracy, plus 10, so 9 at most), for the accuracy line of
/// "Faithful X-COM targeting" (see FirstPersonMode::hitCloudReach).
const int HitRollDeviation = 9;
/// With the game's own targeting, a point under the crosshair no line of fire reaches gives way
/// to the nearest point around it that one does, on the same target: at most this many voxels
/// away (a quarter tile), and at most this many lines tried for it (see FirstPersonMode::aimFor).
const int NearPointReach = 4;
const int NearPointMostTries = 160;
/// The accuracy line under the crosshair (setting "Accuracy line", see FirstPersonMode::
/// drawAccuracyLine), in canvas pixels: its reach to either side of the middle at the least (at
/// the most, the view's edges: GitHub issue #66), how far under the crosshair's middle it runs
/// (clear of the crosshair's shapes, which reach 13 down with their outline), and the room it
/// takes there (the unit's name and the icons over a downed unit go that much lower while it shows).
const int AccuracyLineLeast = 3;
const int AccuracyLineDrop = 16;
const int AccuracyLineRoom = 9;
/// With the game's own targeting, the accuracy line's dotted outer part reaches as far as a miss can stray: the game's
/// miss roll goes up to this less the hit chance (percent) (Projectile::applyAccuracy: 0 to 100, plus 50 for a miss).
const int MissRollDeviation = 150;
/// Where the game has pushed a soldier's sight under a floor right above (standing on something
/// tall under a ceiling), the 3D eye is only this many voxels under the game's (see eyeHeight).
const double PressedEyeLower = 1.0;
/// The soldier card under a hovered squad button, and its live helmet-camera view.
const int CardW = 124, CardY = 15, PreviewW = 116, PreviewH = 72;
/// The farthest the eye moves to get out of something solid (a big unit in a wide door, see clearEye), in voxels.
const double EyeClearReach = 10.0;
/// A melee blow at terrain by the crosshair (see FirstPersonMode::crosshairTerrainMelee) reaches this far from the eye, in voxels (a tile and a half).
const double MeleeTerrainReach = 24.0;
/// A soldier's rank beside their name (see FirstPersonMode::drawRankIcon): the icon's size in pixels,
/// the game's own battlescape badge (26x23) averaged down to it, or a mod's tiny rank (7x7) inside it;
/// and the room between the name and it.
const int RankIconW = 13, RankIconH = 11, RankIconGap = 3;
/// The badge's top is this many pixels above its text's top, so its bottom row is the letters' bottom
/// row (a player: it touched the weapon line under the name).
const int RankIconRise = 3;
/// A soldier's craft icon on the soldier card (setting "Craft icons", see FirstPersonMode::craftIcon): the craft screen's
/// figures' size, before the name and weapon lines (which move right by its width and the gap), from the card's top left.
const int CraftIconW = 12, CraftIconH = 20, CraftIconGap = 2, CraftIconX = 4, CraftIconY = 1;
/// The soldier card's weapon line leaves out the spare clips when the gun's name would get less room than this (pixels):
/// "R: Heavy C. 6 [AP]", not "R:. 6 [AP] | 3 clips (18)" (the craft icon before the line takes room).
const int CardWeaponNameMin = 24;
/// The key of a tank's craft icon among the soldiers' (FirstPersonMode::_craftIcons): this plus its sprite.
const int CraftIconItemKey = 1000000;
/// Mini uses the soldier card's camera size, capped at a fifth of the canvas on small screens.
/// Keep the saved values of Off, Small, Medium and Large (0–3).
const int MapCameraMini = 4;
/// The map camera's picture (small, medium, large) takes
/// this share of the canvas's width (96, 128 or 160 pixels on the smallest canvas, 320 wide;
/// twice that on one 640 wide), in the card camera's proportions, and at most MapCameraMaxHeight
/// of the canvas's height; its frame adds MapCameraBorder round it and a title line
/// MapCameraTitleH high above it. It sits at the top left under the top bar (CardY), right of
/// OXCE's touch buttons when they show (MapCameraTouchClear screen pixels from the left: they
/// take x 2 to 33).
const float MapCameraShare[] = { 0.0f, 0.30f, 0.40f, 0.50f, 0.20f }, MapCameraMaxHeight = 0.55f;
const int MapCameraBorder = 3, MapCameraTitleH = 10, MapCameraTouchClear = 36;
/// While an action is aimed on the map, the map camera looks this many voxels over the floor of
/// the tile under the cursor (with no unit seen there): about a crouching soldier's chest.
const double MapCameraAimHeight = 12.0;
/// The banner across the top of the view (big letters) and the line under it.
const int BannerW = 304;
/// The original's visible enemy buttons in full 3D (see FirstPersonMode::enemyButtonPlace): each this many pixels
/// above the one before, as the game stacks them, and the column at least this far from the compass's lines above
/// it and from SCOPING at its left.
const int EnemyButtonStep = 13, EnemyButtonsGap = 3;
/// Setting "Enemy markers": an enemy's line-of-fire answer (see FirstPersonMode::clearLineOfFire) is kept for at most
/// this many milliseconds while nothing it hangs on moves (a door may open, a wall fall), and at most one is worked out
/// each frame (a line a wall blocks takes a fifth of a millisecond: ten at once would make a frame stutter).
const Uint32 LineOfFireRefresh = 250;
/// The grav lift arrows.
const int LiftArrowW = 48, LiftArrowH = 14;

// ---- The weapon in hand ----

/// The weapon in hand is seen through the default 75 degree lens whatever the view's field of
/// view (1 / tan 37.5 = 1.303 times the 90 degree one), so it keeps its size and place.
const double WeaponLens = 1.303;
/// Where the weapon's muzzle (its bore) sits, for the right hand (the left mirrors it): right
/// of and below the crosshair, as a direction (x / depth, y / depth); through the lens that's
/// 0.42 half-widths of the view across and 0.45 down.
const double MuzzleScreen[2] = { 0.42 / WeaponLens, 0.45 / WeaponLens };
/// How much of the line from the stock point to the muzzle the weapon in hand fills.
const double WeaponScale = 0.9;
/// VR's weapon in hand (setting "VR weapon"): an item held up in the corner (a grenade, a medi-kit) is placed this many
/// times further out than the desktop's drawing puts it (one unit ahead, a lens's worth), the same look, so it isn't
/// held against the eyes (with the eyes' VrHeldScale, about 60 cm out); in a hand, as big as that.
const double VrHeldItemDepth = 4.0;
/// VR, the weapon in the right hand: a gun is held this far back from its muzzle, of its length (its pistol grip); a
/// melee weapon at GripAt.
const double VrHandAt = 0.62;
/// ...a recoil kick slides it back along its barrel this far at the full kick (the desktop weapon's units), and a dip
/// (a reload, another weapon) lowers it this far a unit of the desktop's dip.
const double VrKickBack = 0.5, VrDipDown = 0.012;
/// ...with no gun drawn (another item, or "VR weapon" NO), the laser and the aim start this far ahead of the hand (voxels).
const double VrBareMuzzleAhead = 1.5;
/// A weapon picture whose long axis is within this many degrees of upright (or of level) is
/// taken as exactly upright (or level): the games draw their weapons standing straight up, and a
/// grip, a magazine or a bulky body only tips the measured axis off the barrel.
const double WeaponUprightSnap = 30.0;
/// ...if the picture lies no more than this many times as wide across the upright (or level) axis as
/// across its measured one (and a pixel): a pole drawn on a slant keeps its slant.
const double WeaponSnapSpread = 1.25;
/// The way a melee weapon's tip points at rest, from its grip (camera space: x out to the weapon's side, y down, z ahead; any length).
const double MeleeUpright[3] = { 0.3, -1.0, 0.25 };
/// The aliens' turn cameras (setting "Aliens' turn cameras"): the least time the view stays with a soldier
/// before cutting to another who sees the alien acting, and how long a popped-up camera shows (ms).
const Uint32 AlienCameraHold = 1500, AlertTime = 3000;
/// Zoom (setting "Zoom"): how much closer the view looks, and how many seconds it takes to glide
/// all the way in (or out), so the SCOPING line's number can be read as it climbs.
const double ZoomFactor = 4.0, ZoomSeconds = 0.7;
/// Zoomed in, holding the jump key (Space) looks this many times closer instead (see updateZoom).
const double ZoomBoostFactor = 8.0;
/// The motion scanner held up in 3D (see FirstPersonScanner): how long its ring takes to sweep out to the
/// edge and how often a sweep goes out (ms), how long a blip takes to fade after the ring finds it (ms), the least
/// time between two pips (ms), and the round screen's radius on the game's scanner art (pixels of 320x200).
const Uint32 ScannerSweepMs = 1600, ScannerPeriodMs = 2200, ScannerBlipFadeMs = 1800, ScannerPipSpacingMs = 70;
const int ScannerRadius = 76;
/// The motion scanner's round screen in the view: its size across, as a share of the view's height.
const double ScannerPanelHeightShare = 0.36;
/// The scope cross shown while zoomed: its gap round the reticle and the spacing of its ticks, in canvas pixels.
const int ScopeGap = 12, ScopeTickSpacing = 24;
/// Looking down past LookDownSlideFrom degrees, the weapon in hand slides out of sight, gone at LookDownSlideTo.
const double LookDownSlideFrom = 45.0, LookDownSlideTo = 72.0;
/// A held item that isn't a weapon (grenade, medi-kit, scanner, clip...) is shown as voxels in
/// the bottom corner, its lower half out of sight: 2.6 canvas pixels per picture pixel on a
/// 200-line canvas (in proportion on bigger ones), a smaller picture than HeldItemMinPixels
/// across shown as big as that, and turned so its depth shows (degrees, for the right hand; the
/// left mirrors it): towards the screen's centre, its top tipped back, leaning in.
const double HeldItemScale = 2.6, HeldItemMinPixels = 20.0, HeldItemYaw = 22.0, HeldItemPitch = -14.0, HeldItemRoll = -10.0;
/// A body carried (a corpse, someone unconscious): this many times an item's size, and its middle this
/// share of its height above the screen's bottom edge (an item's is on the edge): over the shoulder.
const double HeldBodyScale = 1.4, HeldBodyLift = 0.15;
/// The shot preview's laser is "away" when, seen from the eye, its end is more than this many voxels off the point
/// under the crosshair at that point's distance: at least LaserAwayAngle (radians: far off, a voxel is nothing) and
/// never needing more than LaserAwayMostAngle (right in front of the eye two voxels are a wide angle, and the miss
/// plain to see).
/// Setting "Close range: from the eye": how near the eye the point under the crosshair must be, in voxels (two tiles).
const double CloseEyeRange = 32.0;
const double LaserAwayVoxels = 2.0, LaserAwayAngle = 0.01, LaserAwayMostAngle = 0.04;
/// A weapon shorter than the rifle (whose picture is about RiflePixels long) comes out smaller:
/// by its length to the power SizeCurve (a pistol, half a rifle's picture, at 70%), shrunk about
/// a point GripAt of the way from the muzzle towards the stock end (so it still points at the
/// crosshair).
const double RiflePixels = 41.0;
const double SizeCurve = 0.6;
/// A bow in the hands (see FirstPersonMode::analyzeWeapon), against a gun as long: it stands across the view.
const double BowScale = 0.5;
/// ...where it is held on the weapon's line (0 the far end .. 1 the near), and how far its curve is turned in from that line (degrees).
const double BowAt = 0.5, BowTurn = 40.0;
const double GripAt = 0.3;

// ---- Moving ----

/// Turning by the rules (setting "Turning costs TU"): how far, in degrees, the view may look off
/// the soldier's facing before they turn (their head turns that far for free).
const double HeadTurn = 45.0;
/// The classic HUD's map level buttons in 3D: a press tilts the view this many degrees up (or
/// down), towards the level above (or below), at SnapTurnSpeed.
const double LevelLookDegrees = 30.0;
/// How fast a snap turn (the turn keys) or a level look turns the view, in degrees a second.
const double SnapTurnSpeed = 360.0;
/// Leaning (setting "Lean shots"): how far, in voxels, the camera must stand to one side of its
/// tile's middle, across the line of fire, for a shot to start from that side.
const double LeanThreshold = 2.0;
/// Leaning out (setting "Lean", the lean keys held): how far the eye goes to the side at most,
/// in voxels; how much lower it gets there (a head bending sideways); how long a lean takes to
/// go all the way out (or back in), in seconds; how far short of anything solid the eye stops,
/// and the steps it is looked for in, in voxels; and how far the view tilts with "Tilt", in
/// degrees.
const double LeanReach = 6.0;
const double LeanDrop = 1.5;
const double LeanTime = 0.2;
const double LeanWallMargin = 2.0;
const double LeanCheckStep = 0.5;
const double LeanTiltDegrees = 10.0;

/// How close (in voxels) the camera may get to a tile edge it can't cross.
const double EdgeMargin = 5.0;

/// How far over a tile's edge the camera may walk while the game is still busy with the last step
/// (see updateMovement), in voxels.
const double StepLead = 5.0;
/// Walking diagonally (see updateMovement): a straight edge crossed is held, the camera walking on past it, while the
/// other edge is at most this many voxels further along the walk, so that the step taken is the diagonal one, as the
/// map's soldiers walk (at exactly 45 degrees the two edges are at most 8 times the square root of 2 apart: always).
const double DiagonalWalkLead = 12.0;
/// Doom IDCLIP: a wall or object part whose voxels (the game's shape of it) come this near the eye, in voxels, is left
/// out of the picture (the eye is inside it, or as good as: its 3D picture can stand a little wider than its voxels).
const int NoclipReach = 2;
/// A melee weapon's inventory picture is a plate, a shield, held up with its face to the view (see FirstPersonMode::analyzeWeapon),
/// when this much of its box is drawn and the box's short side is this much of its long one.
const double HeldPlateFilled = 0.8, HeldPlateSquare = 0.5;
/// Doom IDCLIP, the eye inside a solid block (see FirstPersonMode::updateNoclipView): the block is looked for this many
/// tiles from the eye each way, NoclipBlockTiles tiles of it at most.
const int NoclipBlockReach = 10, NoclipBlockTiles = 600;
/// The main menu's version (see FirstPerson::addMenuVersion): its small text's size, how far right of the title's
/// "OpenXcom3D" it starts, and how far below the title's top, so its digits' feet sit on the big letters' feet.
const int MenuVersionHeight = 9, MenuVersionGap = 3, MenuVersionDrop = 5;
/// On the 3D VIEW tab's Controls, a key waiting to be rebound shows a "_" in its key's place, on and off this many
/// milliseconds each (see OptionsFirstPersonState::think).
const Uint32 KeyWaitBlinkTime = 400;
/// Tile moves: how long the movement keys are held before the move starts, in milliseconds (a
/// second key pressed with the first, W and D say, makes it a diagonal).
const Uint32 TileMoveKeyWait = 60;
/// The numpad: a move key's press waits this long (ms) for a key of the other axis to join it (8
/// and 4 together: a diagonal, as W and A make one), so pressing two at once isn't two moves.
const Uint32 NumpadComboWait = 60;
/// Tile moves: a move that hasn't come closer to its tile for this long (ms) is over (the step
/// was refused, or a door or a vault moved the camera on its own).
const Uint32 TileMoveStuck = 300;
/// A numpad move's speed, voxels a second: a tile in a tenth of a second, almost at once, like
/// a step on the isometric map.
const double NumpadMoveSpeed = 160.0;
/// Sprinting (its key): the walking pace times this, while the soldier runs (the game's run).
const double SprintPace = 1.6;
/// VR mode, free walking (setting "Movement": Free): a comfortable 1.5 metres a second in a headset, in voxels a second
/// (a voxel across is 10 cm); the desktop's 4 tiles a second is 6 m/s, a sprint. (Tile moves are quick steps instead,
/// a tile in a tenth of a second: NumpadMoveSpeed.) Sprinting is SprintPace times it.
const double VrFreeWalkSpeed = 15.0;
/// On a grav lift or a ladder, W climbs while the view looks up more than this many degrees,
/// and goes down while it looks down as much (S the other way round); see updateClimb.
const double ClimbPitch = 30.0;
/// A climb with W the game refused (not enough time units, say) is tried again after this many
/// milliseconds while the key stays held, so its message isn't repeated every frame.
const Uint32 ClimbRetryTime = 700;
/// How long the camera waits in front of a door it opened, in milliseconds (the 3D view swings
/// it open meanwhile).
const Uint32 DoorWait = 150;
/// Shots and explosions in 3D: while they're on the map, the battle's timer may run up to
/// CatchUpSteps steps it missed during a frame, so a burst fires and a long chain goes off at the
/// isometric map's pace (a fast hit's or a chain's steps come a millisecond apart, and the map
/// runs them between its quick frames: about a 50 ms frame's worth); and for CatchUpGrace
/// milliseconds after, for the step that fires a burst's next round (see catchUp).
const int CatchUpSteps = 50;
const Uint32 CatchUpGrace = 100;
/// The open door key, with no door under the crosshair: it opens the closed door within reach
/// nearest the way the view looks, up to this many degrees off it (see doorWithinReach).
const double DoorPointSlack = 60.0;
/// Where the view tips to when a failed close-quarters check knocks the shot at the soldier's
/// feet or straight up (degrees of pitch; see followDeflectedShot).
const double DeflectedDownPitch = -75.0, DeflectedUpPitch = 60.0;
/// How far from a closed door the camera stops (from the tile edge, in voxels).
const double DoorMargin = 11.0;
/// Up or down one level (a grav lift, a ladder, flying, a fall) takes as long as walking RideTiles
/// tiles at RidePace of the walk speed setting (a level is 24 voxels high, a tile 16 across; see
/// rideTime): 0.75 s at the usual 4 tiles a second (a fall speeding up within it, as by gravity).
/// (All took 1.4 s at any speed, while the game itself is done in about 0.3 s: a player's report on
/// 1.03.) Any other change of level where the soldier stands glides in DropTime milliseconds.
const double RideTiles = 1.5, RidePace = 0.5;
const Uint32 DropTime = 600;
/// On landing after a fall the view dips LandingDip voxels and comes back up, over LandingDipTime
/// milliseconds.
const double LandingDip = 2.0;
const Uint32 LandingDipTime = 250;
/// A jump: a free hop this high (voxels) and this long (milliseconds); a vault over something
/// low arcs higher.
const double JumpHeight = 6.0, VaultHeight = 9.0;
const Uint32 JumpTime = 520;
/// The highest obstacle a soldier can jump over, in voxels: waist high (a soldier is about 22).
const int VaultMaxHeight = 15;
/// What a vault costs in time units, the walk over included (the owner, on GitHub issue #124: "30 TU"); more only if the
/// walk itself costs more.
const int VaultTimeUnits = 30;
/// What a plain hop on the spot costs, in time units (the owner, GitHub issue #124).
const int HopTimeUnits = 1;
/// The emergency climb (see FirstPersonMode::emergencyClimb). What it costs, in hundredths of the unit's full bar of
/// time units: half with nothing carried, and a hundredth more for every two hundredths of its strength it carries, up
/// to the whole bar at a full load (see FirstPersonMode::climbTimeUnits). The highest thing climbed over, in voxels
/// (five sixths of a level: a wall to the ceiling is no fence; under the open sky, taller if sight passes it), and how
/// long the camera takes over it (milliseconds).
const int ClimbShareEmpty = 50, ClimbShareLoaded = 100, ClimbMaxHeight = 20;
const Uint32 ClimbTime = 900;

// ---- Fighting ----

/// A melee swing in the view: wind up, strike, back (milliseconds).
const Uint32 SwingTime = 420;
/// A step off a ledge onto an unsafe landing (setting "Check the landing", see FirstPersonMode::landingSafe):
/// after its warning, pushing that way again within this many milliseconds goes over; later, it warns again.
const Uint32 UnsafeLandingTime = 6000;
/// Akimbo on the map (Ctrl+Shift+click on a hand's weapon, see FirstPersonMode::toggleMapAkimbo): mini targets in
/// each hand's box, one for both guns at once, two for in turn, from (MapAkimboMarkX, MapAkimboMarkY) in the box (its
/// bottom left, clear of the ammo counts and the reaction and two-handed marks), MapAkimboMarkStep pixels apart, in
/// the palette's colour nearest to this yellow; their shape a row a string, 'X' drawn.
const int MapAkimboMarkX = 1, MapAkimboMarkY = 40, MapAkimboMarkStep = 8;
const int MapAkimboMarkRed = 255, MapAkimboMarkGreen = 216, MapAkimboMarkBlue = 64;
const char *const MapAkimboMark[7] = { "...X...", ".XX.XX.", ".X...X.", "X..X..X", ".X...X.", ".XX.XX.", "...X..." };
/// Doom free grenades: their gravity (voxels a second, each second, down), the usual speed of a throw (voxels a
/// second: the flight time is the distance over it, within FreeGrenadeTimeMin and Max seconds).
const float FreeGrenadeGravity = 360.0f, FreeGrenadeSpeed = 240.0f, FreeGrenadeTimeMin = 0.25f, FreeGrenadeTimeMax = 1.4f;
/// Doom free grenades reach no further than a person can throw (the game's own reach is far longer: 21 tiles at strength 27, 51
/// at 60): FreeGrenadeMaxTiles (25 tiles, about 40 m, taking a tile as about 1.6 m from a soldier's height) at strength
/// FreeGrenadeFullStrength or more, less in proportion below it.
const float FreeGrenadeMaxTiles = 25.0f, FreeGrenadeFullStrength = 60.0f;
/// Doom mode with real-time grenades (a first step towards a real-time mode): a thrown grenade
/// burns for the setting "Doom grenade fuse" (1 to FirstPerson::DoomFuseMaxSeconds seconds) from
/// the moment it leaves the hand, then goes off wherever it is, as in a first-person shooter.

// ---- What happens to the soldier (milliseconds) ----

/// How long the view stays with a soldier who was killed, knocked unconscious or taken over,
/// and how long the next soldier's view takes to come in out of it.
const Uint32 DeathCamTime = 2600, FaintTime = 2400, ControlledTime = 2400, AfterFallTime = 600;
/// A soldier looked through bursting (setting "Obliteration"; a player, GitHub issue #294): their helmet camera goes with
/// them. Its picture runs on BurstFreezeAfter (about two frames), is held still for BurstFrozenTime, then the feed is black
/// with NO VIDEO for the rest of the show (a camera blown apart has no static: "it sends like 2 more frames ..., freezes
/// on last frame, then signal is lost"). The card's fall (setting "Quick deaths") goes the same way, and so does a camera
/// card that showed the soldier as they burst. BurstFrozenTime from GitHub issue #291 (the player: "freeze longer on last
/// frame, so you get maybe 600 ms seeing their last moments in a frozen frame ... before cutting to no video"; the owner: a
/// second).
const Uint32 BurstFreezeAfter = 60, BurstFrozenTime = 1000;
/// ... and with the setting "Burst sound freeze" the sound of the blow that burst them hangs as a frozen computer's does (a
/// player, GitHub issue #291: "play maybe the first 100ms of it, before "freezing" audio (like if a computer freezes up mid
/// playing audio) before muting at 700ms"): its first BurstSoundLoop over and over until BurstSoundSilentAt after the
/// burst, then silence.
const Uint32 BurstSoundLoop = 100, BurstSoundSilentAt = 700;
/// ... the black feed's NO VIDEO tag: green, as a video feed's on-screen tags (red, green, blue).
const int NoVideoGreen[3] = { 90, 255, 90 };
/// Setting "Quick deaths": the soldier looked through going down plays on their helmet camera card (for AlertTime)
/// while the view goes on to the next soldier at once: how long the fall shows on the card before its static, and how
/// long the next soldier's view takes to come in out of the static (ms).
const Uint32 DeathFeedFallTime = 1500, QuickHandOverTime = 300;
/// Looking through a unit under our mind control: a purple haze at the view's edges (see
/// controlHaze), ControlHazeStrength strong, breathing in and out (by ControlHazeBreath of it) every
/// ControlHazePeriod milliseconds.
const float ControlHazeStrength = 0.7f, ControlHazeBreath = 0.25f;
const Uint32 ControlHazePeriod = 2400;
/// A soldier killed and turned into a zombie: down, up again, and the camera gives out.
const Uint32 ZombieCamTime = 4200;
/// A soldier's breakdown (panic, berserk): the game holds this long while the view washes out
/// (as long as its own "has panicked" box would stay up), the screen shows at least so long,
/// and coming to (the white fading away) takes this.
const Uint32 BreakdownPauseTime = 2000, BreakdownMinTime = 2600, ComeToTime = 1200;

const double Pi = 3.14159265358979323846;
/// With "Voxel units", units' frames are gathered for their bodies from the battle's start, seen or not, for at most this
/// many milliseconds a frame (one unit's at least; see FirstPersonMode::makeVoxelBodies; the 3D views make theirs too,
/// VoxelBuildsPerFrame).
const double VoxelBodiesMs = 2.0;
/// The first 3D frame's waiting is done where a battle begins (see FirstPersonMode::primeView): the graphics card is
/// waited for this long at most while it is still being opened (the driver building the shaders: under a second
/// where it kept them from last time), and the units' bodies this long at most.
const int PrimeCardWaitMs = 8000;
const int PrimeIsoCardWaitMs = 45000; // (3DIso on, research: its program is built with the rest, a big one: see FirstPersonGpu::prebuild)
const double PrimeBodiesMs = 1000.0;
/// The ammo tag's colour by damage type (see FirstPersonMode::ammoTag; GitHub issue #51): none, armor piercing (grey-white),
/// incendiary (red), high explosive (orange), laser (pink), plasma (green), stun (light blue), melee (grey), acid
/// (yellow-green), smoke (grey); a mod's own types (10 to 19) AmmoTagModColor (purple).
const Uint8 AmmoTagColors[][3] = { { 200, 200, 200 }, { 225, 225, 225 }, { 240, 60, 40 }, { 255, 150, 40 }, { 255, 110, 170 },
	{ 90, 230, 90 }, { 110, 190, 255 }, { 170, 170, 170 }, { 190, 230, 60 }, { 170, 170, 170 } };
const Uint8 AmmoTagModColor[3] = { 190, 120, 255 };

// ---- Colours for our texts and drawings ----
// The game draws in a 256-colour palette; these find the palette entries closest to a colour.
// Distances weigh green most and blue least, roughly as the eye does.

/**
 * The palette colour nearest to (red, green, blue). Index 0 is transparent and never picked.
 */
inline Uint8 nearestColor(const SDL_Color *palette, int red, int green, int blue)
{
	int best = 1, bestDistance = INT_MAX;
	for (int index = 1; index < 256; ++index)
	{
		const int dr = palette[index].r - red, dg = palette[index].g - green, db = palette[index].b - blue;
		const int distance = dr * dr * 3 + dg * dg * 6 + db * db;
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = index;
		}
	}
	return (Uint8)best;
}

/**
 * The start of the colour group whose text shades look most like (red, green, blue). The game's
 * Text draws glyphs in its colour + 3, 6 and 9 (high contrast), which must stay inside one
 * 16-colour group, so a text colour is always a group's start.
 */
inline Uint8 textColor(const SDL_Color *palette, int red, int green, int blue)
{
	int best = 16, bestDistance = INT_MAX;
	for (int group = 0; group < 16; ++group)
	{
		const SDL_Color &glyphShade = palette[group * 16 + 3];
		const int dr = glyphShade.r - red, dg = glyphShade.g - green, db = glyphShade.b - blue;
		const int distance = dr * dr * 3 + dg * dg * 6 + db * db;
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = group * 16;
		}
	}
	return (Uint8)best;
}

/**
 * A text colour for letters of any shade, dark ones too (with high contrast off): the palette
 * index whose glyph shades (the next five) come nearest to (red, green, blue), inside one
 * colour group.
 */
inline Uint8 inkColor(const SDL_Color *palette, int red, int green, int blue)
{
	int best = 0, bestDistance = INT_MAX;
	for (int index = 0; index < 256; ++index)
	{
		// Its glyph shades must not run into the next group.
		if ((index & 15) > 10) continue;
		const SDL_Color &glyphShade = palette[index + 3];
		const int dr = glyphShade.r - red, dg = glyphShade.g - green, db = glyphShade.b - blue;
		const int distance = dr * dr * 3 + dg * dg * 6 + db * db;
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = index;
		}
	}
	return (Uint8)best;
}

/**
 * A key's name in capitals, as the game spells key names (e.g. "PAGE UP"), for messages that
 * tell the player which key to press.
 */
inline std::string keyLabel(SDL_Keycode key)
{
	// An unbound key has no name to show (SDL would say "UNKNOWN KEY").
	if (key == SDLK_UNKNOWN)
	{
		return "";
	}
	std::string text = SDL_GetKeyName(key);
	for (char &letter : text) letter = (char)toupper((unsigned char)letter);
	return text;
}

/**
 * Is this action a gun's shot (snap, aimed or auto), as opposed to a throw, a melee hit, psi or
 * using an item?
 */
inline bool isShot(BattleActionType mode)
{
	return mode == BA_SNAPSHOT || mode == BA_AIMEDSHOT || mode == BA_AUTOSHOT;
}

}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
