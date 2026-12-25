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
 * FirstPersonVoxelBodies.cpp: how a body is made (see FirstPersonVoxelBodies.h and FirstPersonVoxelUnits.h).
 *
 * The parts' frames come from the game's own unit drawer (UnitSprite), each part on a frame of its
 * own (setPartCapture) for each of the 8 directions, with the unit's colours as the game draws them;
 * its walk's and death's frames likewise, the drawer told which to draw (setWalkOverride,
 * setFallOverride: the unit itself left as it is).
 * The isometric view draws a unit facing direction d with the projection column = 32 + (x - y),
 * row = 40 + (x + y) / 2 - up (in voxels from the middle of its tile's floor, on these 64x64
 * frames), so each frame is the same body seen from 45 degrees further round.
 */
#include "FirstPersonVoxelBodies.h"
#include "FirstPersonWalkCycle.h"
#include <array>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace OpenXcom
{

using namespace VoxelBodies;

namespace
{

// ---- The grid a body is made on: half a voxel a cell, 42 voxels up from 2 below the feet, and across and along 28 for
// a unit one tile big, 40 for one two tiles by two (set by useGrid for the unit being made, each of the
// builder's threads its own: see VoxelUnits::build) ----
constexpr float Cell = 0.5f;
constexpr int GridUp = 84 * VOXELSCALE;
constexpr float UpFrom = -2.0f * VOXELSCALE;
// (each begun with a constant: a thread's own that begins with another's value is looked up through a call each time)
thread_local int GridAcross = 56 * VOXELSCALE, GridAlong = 56 * VOXELSCALE, GridCells = 56 * VOXELSCALE * 56 * VOXELSCALE * GridUp;
thread_local float AcrossFrom = -14.0f * VOXELSCALE, AlongFrom = -14.0f * VOXELSCALE;
inline int cellIndex(int across, int along, int up) { return (across * GridAlong + along) * GridUp + up; }
inline float cellRight(int across) { return AcrossFrom + (across + 0.5f) * Cell; }
inline float cellAhead(int along) { return AlongFrom + (along + 0.5f) * Cell; }
inline float cellUp(int up) { return UpFrom + (up + 0.5f) * Cell; }

// ---- The frames ----
/// The parts are drawn on FrameSize frames with the unit at (16, 8), as the 3D view draws units: the
/// middle of its tile's floor at (32, 40); a big unit's four tiles around their shared corner, at (32, 48).
constexpr int FloorX = 32 * VOXELSCALE;
thread_local int FloorY = 40 * VOXELSCALE;
thread_local bool BigUnit = false; // (two tiles by two: see tileFloorRows)
/// The colour of the drawing's pixel a cell was made for, where it stands somewhere other than that pixel shows it
/// (a toe laid on the floor ahead, a shoe, a shin carried on down: see fillSlice, continueFeet, continueLimbs); 0 for
/// the rest, which are painted where they stand (see makeModel). Cleared for each body.
thread_local std::vector<Uint8> Painted;
thread_local bool SlantOnly = false; // (a big walker: read along the slant from any height, see project)
thread_local bool RoundTrunk = false; // (a long body the unit table names "trunk: round": see profile)
thread_local bool EarsApart = false; // (a long body the unit table names "ears: apart": see profile)
thread_local bool Feminine = false; // (a person the unit table names "figure: feminine": see standardBody)
/// The cells of a tail swept off to a side (see sweptTail) in the body being made. They are the legs' while the body is
/// made (the tail rests on the ground with them: joined to them, not taken for the trunk's foot, left where it is by a
/// body sat low, see sitLow), and the body's own once it is made, so it doesn't swing with either leg as the unit walks
/// (see makeModel, before makeWalk). Empty for any other body.
thread_local std::vector<Uint8> SweptTailCells;
/// A tube tail's colour group (see splitTail) in the body being made, -1 for none: the legs it is drawn over aren't
/// painted with it (see makeModel). Cleared for each body.
thread_local int TubeTailGroup = -1;
/// With "ears: apart", how many rows over the front drawing's top a side drawing's ear may reach (see profile).
const int EarsReach = 4;

/// The grid and the floor's place on the frames for a unit of this size (in tiles across).
void useGrid(int size)
{
	const int half = (size > 1 ? 20 : 14) * VOXELSCALE;
	GridAcross = GridAlong = (int)(2 * half / Cell);
	AcrossFrom = AlongFrom = (float)-half;
	GridCells = GridAcross * GridAlong * GridUp;
	FloorY = (size > 1 ? 48 : 40) * VOXELSCALE;
	BigUnit = size > 1;
	Painted.assign(GridCells, 0);
}
/// Sprite pixels a voxel across a frame (the projection's x - y along the unit's own axes).
constexpr float PixelsAcross = 1.41421356f;
constexpr Uint8 PartCodes[PartCount] = { VoxelUnitModel::Torso, VoxelUnitModel::LeftArm, VoxelUnitModel::RightArm, VoxelUnitModel::Legs, VoxelUnitModel::Item, VoxelUnitModel::Item };
/// Each palette block's 16 shades pushed this much further from the unit's mean shade in that block (the owner:
/// "put more contrast to the source sprite image to make it more recognisable"); the colours stay the palette's.
constexpr float Contrast = 1.6f;
/// A colour this dark (luminance, of 255) is near black: the sprites' outlines (TFTD's aliens are outlined in black),
/// which on a body's surface would be black blotches; and the contrast doesn't push a colour that dark.
constexpr int NearBlack = 24;
/// A big head on a narrow body (the Sectoid's: 10 pixels on 6) gets a chin at the front of the face and a thin neck
/// behind it (the owner: "head joined to body by neck"): a head at least HeadWidthMin pixels wide on a torso at most
/// NarrowTorso of that; the chin's ChinRows rows above the body ChinDepth voxels deep, the neck NeckRadius round.
constexpr int HeadWidthMin = 9 * VOXELSCALE;
constexpr float NarrowTorso = 0.65f, ChinDepth = 2.5f * VOXELSCALE, NeckRadius = 1.3f * VOXELSCALE;
constexpr int ChinRows = 3 * VOXELSCALE;
/// The walk: the thighs swing this many degrees either way, the knee bends this much while its leg swings forward,
/// the arms swing against the legs; the torso bobs as the game's frames do (see Routine). A walker drawn on one frame
/// has its legs below WholeHip of its height, each to its side of the middle (what's within WholeMiddle of the widest
/// part of them from the middle stays with the body: between the legs).
constexpr double LegSwing = 22.0, KneeBend = 38.0, ArmSwing = 16.0, BeastSwing = 26.0;
constexpr float WholeHip = 0.42f, WholeMiddle = 0.12f;
/// A body lying (see makeFalls) is at most this many voxels long, and this much thicker for each pixel inside its
/// corpse's picture's outline (in the picture's own measure).
constexpr float LyingLongest = 17.0f, LyingRound = 1.1f;
/// A death frame's shape lies flat once its picture is this low, of the standing height (leaning from FallUpright of it
/// on; see makeFalls).
constexpr float FallUpright = 0.85f, FallFlat = 0.4f;
/// The last death frame's shape leans back at least this many degrees, those before it in even steps; a low picture's
/// at most FallMostLean (flat, it would lie half as long again as it is drawn).
constexpr float FallLastLean = 50.0f, FallMostLean = 65.0f;
/// A big unit's wreck (see makeFalls) is never pressed lower than this much of its body's height; and a unit two tiles
/// by two stands at most WreckTallest voxels as a wreck (half a level), a little under a soldier kneeling (a soldier's
/// body stands 25 voxels, kneels about 16), however tall its wreck's picture stands (a tester, GitHub issue #291: "Stuff
/// like sectopods, FMP obliterators ... still maintain a pretty high corpse ... cap the height at, what 20 voxels? a
/// little under kneeling height ... for ALL 2x2": a Sectopod's wreck stood 20 voxels, Final Mod Pack's Obliterator's
/// 16); the unit table's "wreck: tall" keeps one as before.
constexpr float WreckLowest = 0.35f, WreckTallest = 12.0f;
/// A big animal's wreck (a unit the table names a beast or gives legs) is this much of its body's height at most: its
/// wreck's picture stands as tall as its own, and dead on its feet at seven tenths of its height a spider queen looked
/// alive ("bigspiders on the map don't QUITE look dead enough", a player, GitHub issue #250).
constexpr float AnimalWreckMost = 0.4f;
/// A piece added for a view (see matchViews) keeps to the body's own surface: a depth's agreement with the other views
/// counts BodyPull less for each voxel it lies from it (up to FarSteps half voxels: farther counts as that far).
constexpr float BodyPull = 1.0f;
constexpr Uint8 FarSteps = 24;

const Routine Routines[] = {
	{ 0, false, true, true, true, { 1, 0, -1, 0, 1, 0, -1, 0 } },
	{ 10, false, true, true, true, { 1, 1, 0, 0, 1, 1, 0, 0 } },
	{ 13, false, true, true, true, { 2, 1, 0, 1, 2, 1, 0, 1 } },
	{ 14, false, true, true, true, { 2, 1, 0, 1, 2, 1, 0, 1 } },
	{ 15, false, true, true, true, { 1, 0, 0, 1, 2, 1, 0, 0 } },
	{ 1, false, true, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ 6, false, true, false, false, { 1, 1, 0, -1, -2, -2, -1, 0 } },
	{ 7, false, false, true, true, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ 4, true, true, true, false, { 1, 0, -1, 0, 1, 0, -1, 0 } },
	{ 17, true, true, true, false, { 1, 0, -1, 0, 1, 0, -1, 0 } },
	{ 18, true, true, true, false, { 1, 0, -1, 0, 1, 0, -1, 0 } },
	{ 8, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ 9, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ 16, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	{ 19, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 } },
	// two tiles by two, all of each on one frame: the tanks, the Cyberdisc, the Sectopod and the Reaper (walkers); TFTD's
	// Coelacanth and Displacer, Hallucinoid, Triscene (a walker) and Xarquid
	{ 2, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
	{ 3, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
	{ 5, true, true, true, false, { 1, 0, 0, 0, 1, 0, 0, 0 }, true },
	{ 11, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
	{ 12, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
	{ 20, true, true, true, false, { 1, 0, 0, 0, 1, 0, 0, 0 }, true },
	{ 21, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
	{ 22, true, false, false, false, { 0, 0, 0, 0, 0, 0, 0, 0 }, true },
};

/// An item in hand: as long as its widest hand frame draws it, its inventory picture slimmer across and through by
/// ItemSlim, and no thicker than a rifle's (whose picture rows are RifleScale voxels each); held in both hands, it lies
/// across the waist tilted ItemTilt, the muzzle to the unit's left and up.
constexpr float ItemSlim = 0.75f, RifleScale = 0.34f;
constexpr double ItemTilt = 20.0;
/// An arm's skeleton (see ArmFrames): two bones of one length from the shoulder to the hand, ArmRadiusMin to ArmRadiusMax
/// thick (the carved arm keeps a thick arm's own shape); a free arm ArmBend longer than its reach (a little bent), and
/// with no free arm, ArmFromTorso of the shoulders' height above the hips (without legs, ArmNoLegs of the shoulders'
/// height: the Floater). Where the hands hold an item, from its butt,
/// of its length: in both hands, the hand holding it at GripButt and the other at GripFore; in one, at GripOne, GripBelow
/// below its axis (a pistol's grip). ArmFarthest: how far from a drawn pixel the fit looks, pixels.
constexpr float ArmRadiusMin = 0.6f * VOXELSCALE, ArmRadiusMax = 1.5f * VOXELSCALE, ArmBend = 1.04f, ArmFromTorso = 1.25f, ArmNoLegs = 0.5f, ArmFarthest = 4.0f * VOXELSCALE;
constexpr float GripButt = 0.3f, GripFore = 0.68f, GripOne = 0.2f, GripBelow = 0.15f;
constexpr double Pi = 3.14159265358979323846;

/// The directions' turns: the unit's right and ahead as map x, y.
struct Turn { float cosine, sine; };
const Turn Turns[8] = { { 1, 0 }, { 0.70710678f, 0.70710678f }, { 0, 1 }, { -0.70710678f, 0.70710678f }, { -1, 0 },
	{ -0.70710678f, -0.70710678f }, { 0, -1 }, { 0.70710678f, -0.70710678f } };

/// Where the view of direction d puts a body point on its frame: column, row and nearness to the camera (larger
/// nearer). Level: as a picture taken at the unit's height (the row by height alone, a big unit's by height on its
/// tile's own floor; nearness along the ground); else along the isometric view's slant. A big unit on legs (the
/// Sectopod, the Reaper, the Triscene) is read along the slant from any height: its legs, drawn across the tiles' seams,
/// come apart read level by tile.
/// A big unit's frame is its four tiles' pictures, each standing on its own tile's floor (see VoxelUnits::modelFor): the
/// rows below the frame's floor row that the floor of the tile a place (x, y on the map, turned to the view) is on lies:
/// -8 the tile behind, 8 the one in front, 0 those beside; 0 for a unit one tile big.
inline float tileFloorRows(float x, float y)
{
	return BigUnit ? ((x < 0.0f ? -8.0f : 8.0f) + (y < 0.0f ? -8.0f : 8.0f)) * 0.5f * VOXELSCALE : 0.0f;
}

inline void project(float right, float ahead, float up, int d, bool level, float &column, float &row, float &nearness)
{
	const float x = right * Turns[d].cosine + ahead * Turns[d].sine, y = right * Turns[d].sine - ahead * Turns[d].cosine;
	column = FloorX + (x - y);
	if (level && !SlantOnly)
	{
		row = FloorY + tileFloorRows(x, y) - up;
		nearness = x + y;
	}
	else
	{
		row = FloorY + (x + y) * 0.5f - up;
		nearness = x + y + up;
	}
}

/// How deep behind a part's nearest voxel, along a direction's view, a voxel still takes that direction's picture (see the
/// painting in makeModel), voxels.
const float FaceDepth = 2.0f * VOXELSCALE;

/// A limb's slice among several in its row is at most this many times as deep as it is wide (see limb).
const float SliceDepthMost = 1.5f;
/// A row of the front drawing below the floor's row lies on the ground ahead (see fillSlice): how far ahead a row down
/// is, and how thick what lies there is made (body units).
const float GroundAheadARow = 1.41421356f, GroundPlate = 1.0f * VOXELSCALE;
/// A long body's side drawing (see profile): how many rows below the floor's row count as lying on the floor, and the
/// least it is across, each way (body units: a cube and a half through).
const int ProfileBelow = 8 * VOXELSCALE;
const float ProfileHalfLeast = 0.75f;
/// A long body's part this thick or more (half of it, body units: four voxels through) is a thick one: see profile.
const float ProfileThick = 2.0f * VOXELSCALE;
/// A long body's round part lying along it: how far across it is, of half its drawn height (see profile).
const float ProfileLyingRound = 0.8165f;
/// An animal's face (see makeModel's colours): how many cells behind the foremost one on its line a cell still has
/// the front drawing's colour (the same at the back).
const int AnimalFaceDepth = 2 * VOXELSCALE;
/// A tail drawn with the legs (see limb) is this far across to either side of the body's middle: a pixel and a half
/// of the sprite in all.
const float TailHalf = 0.75f * VOXELSCALE / PixelsAcross;
/// A tail swept off to a side (see sweptTail) is at most this far across to either side of its middle: two pixels of
/// the sprite (the tails drawn are three to four across).
const float SweptTailHalf = 2.0f * VOXELSCALE / PixelsAcross;
/// A limb's shape is carved by its drawings' outlines grown by so many pixels (see carve): a limb a pixel or two thin
/// (a skeleton's shin, a spider's leg) is drawn a pixel here or there from frame to frame, and cut by the outlines as
/// drawn it was cut away: the body ended in stumps above the floor (GitHub issue #211 again). Half a sprite's pixel:
/// none on the coarse build.
const int LimbCarveReach = VOXELSCALE / 2;

/// A hull's drawings are made from 30 degrees above the ground (the isometric view): the camera's way, along the ground
/// and up; a voxel within HullSkinDepth of the nearest on its pixel is on the skin a drawing sees (see makeModel).
constexpr float HullCameraAlong = 0.8660254f, HullCameraUp = 0.5f, HullSkinDepth = 1.5f * VOXELSCALE;
/// One body, the same from every side (see makeModel); false: matched to each view's drawing (see matchViews).
constexpr bool OneBody = true;
/// Cells this near each other (in cells, each way) are one piece of a body (see makeModel, dropFloating).
const int Joined = 2 * VOXELSCALE;
/// A piece of the legs the carving cut off is joined back on (see makeModel) when it is MendLeast cells or more, a
/// voxel's worth; a piece that joins another one apart is joined on with it, in up to MendRounds rounds.
const int MendLeast = 8 * VOXELSCALE * VOXELSCALE * VOXELSCALE, MendRounds = 8;

/// The drawings a humanoid's shape is cut by (see carve, makeModel): from its front, its back and its two sides. No
/// cell lower than FeetZone is cut by the back's: a toe is behind the leg from there, and cut to a shin's width feet
/// went.
const int Cardinals = 1 << Front | 1 << ((Front + 4) % 8) | 1 << RightSide | 1 << LeftSide;

const float WaistLeast = 0.75f;
/// A tail drawn with the legs of a body the unit table names "sculpt: profiles" begins so far behind the hindmost of its
/// torso's side drawings (voxels): the hips' back stays the legs' (see profileTail).
const float ProfileTailGap = 0.5f;
/// A trunk the unit table names "sculpt: profiles" is cut by all eight of its drawings, as ever, where its four from
/// front, back and sides leave under this share of what those eight leave (see makeModel).
const float ProfilesKept = 0.5f;
/// A tube tail (see tubeTail) is at most this far across to either side of its middle (body units: two pixels of the
/// drawings, as a swept tail); its colour is the one the side drawings' rows below the hips end in behind, in at least
/// TubeTailLeast of them (see splitTail).
const float TubeTailHalf = 2.0f * VOXELSCALE / PixelsAcross;
const int TubeTailLeast = 6 * VOXELSCALE;
/// A tube tail (see tubeTail) narrows from TubeTailHalf at the hips to this at its tip; its ends are where its drawings'
/// top and lowest TubeTailEndRows rows are; its curve's middle point is TubeTailBack of the way back from its top to its
/// tip and TubeTailLow of the way up from the tip, so it hangs from the hips and runs back along the floor; it is moved
/// back a cell at a time, TubeTailClearSteps at most, till it is clear of the legs below the hips.
const float TubeTailTip = 0.6f * VOXELSCALE / PixelsAcross, TubeTailBack = 0.2f, TubeTailLow = 0.15f;
const int TubeTailEndRows = 1 * VOXELSCALE, TubeTailClearSteps = 6 * VOXELSCALE;

/// How far inside a slice's edge its cells' middles stay (see fillSlice), voxels.
const float SliceInset = 0.25f;

/// The most runs a frame's row may have, front and side, for the limbs' slices to be paired run by run (see limb).
const int MaxPairedRuns = 4;

/// The runs of drawn pixels in a frame's row: first and last columns.
std::vector<std::pair<int, int>> runs(const PartFrames &part, int direction, int row)
{
	std::vector<std::pair<int, int>> found;
	int start = -1;
	for (int column = 0; column <= FrameSize; ++column)
	{
		const bool drawn = column < FrameSize && part.at(direction, column, row) != 0;
		if (drawn && start < 0) start = column;
		if (!drawn && start >= 0) { found.push_back({ start, column - 1 }); start = -1; }
	}
	return found;
}

/// The cells at the height of a frame's row (a row is a voxel up from the floor's row).
inline bool atRow(int up, int row)
{
	return std::abs(cellUp(up) - (FloorY - row - 0.5f)) <= 0.5f;
}

/// A part's shape from all 8 of its frames: a cell is kept where at most `tolerance` frames put it outside the
/// part's outline (the visual hull, a little forgiving of hand drawn frames that don't quite agree). Only the cells of
/// `only` are looked at (the part's slices: the rest isn't kept anyway).
/// LevelToo: a frame has a cell where it has it read level as well (its rows heights, wherever the cell stands), not
/// only along the views' slant: see makeModel, an upright creature drawn on one frame. Views: the frames that count,
/// a bit a direction (all eight; a humanoid's four, see Cardinals). LowViews, lowUnder: other frames for the cells
/// lower than that (feet: what a toe shows from behind is behind the leg).
std::vector<Uint8> carve(const PartFrames &part, int tolerance, const std::vector<Uint8> &only, int reach = 0, bool levelToo = false, int views = 0xFF,
	int lowViews = -1, float lowUnder = 0.0f)
{
	std::vector<Uint8> kept(GridCells, 0);
	// (With a reach: the outlines grown by so many pixels, see LimbCarveReach.)
	std::vector<Uint8> about[8];
	for (int d = 0; d < 8 && reach > 0; ++d)
	{
		about[d].assign(FrameSize * FrameSize, 0);
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!part.frame[d][row * FrameSize + column]) continue;
				for (int r = std::max(0, row - reach); r <= std::min(FrameSize - 1, row + reach); ++r)
					for (int c = std::max(0, column - reach); c <= std::min(FrameSize - 1, column + reach); ++c) about[d][r * FrameSize + c] = 1;
			}
	}
	auto inside = [&](int d, int column, int row) -> bool
	{
		if (!reach) return part.at(d, column, row) != 0;
		return column >= 0 && row >= 0 && column < FrameSize && row < FrameSize && about[d][row * FrameSize + column];
	};
	for (int across = 0; across < GridAcross; ++across)
	{
		for (int along = 0; along < GridAlong; ++along)
		{
			float column[8], rowFloor[8];
			for (int d = 0; d < 8; ++d)
			{
				float nearness;
				project(cellRight(across), cellAhead(along), 0.0f, d, false, column[d], rowFloor[d], nearness);
			}
			for (int up = 0; up < GridUp; ++up)
			{
				if (!only[cellIndex(across, along, up)]) continue;
				int outside = 0;
				for (int d = 0; d < 8 && outside <= tolerance; ++d)
				{
					if (!((lowViews >= 0 && cellUp(up) < lowUnder ? lowViews : views) >> d & 1)) continue;
					if (!inside(d, (int)std::floor(column[d]), (int)std::floor(rowFloor[d] - cellUp(up)))
						&& !(levelToo && inside(d, (int)std::floor(column[d]), (int)std::floor(FloorY - cellUp(up))))) ++outside;
				}
				kept[cellIndex(across, along, up)] = outside <= tolerance;
			}
		}
	}
	return kept;
}

/// Whether a part's drawings are of a thin thing: under ThinInner of their pixels have a drawn pixel on all four sides
/// (a sprite's pixel away). The X-Com Files' cobra 0.34, its Chupacabra and bat 0.37; its dog 0.55, XPiratez's demons
/// 0.66 and more.
const float ThinInner = 0.42f;
bool thinDrawing(const PartFrames &part)
{
	int drawn = 0, inner = 0;
	const int step = VOXELSCALE;
	for (int d = 0; d < 8; ++d)
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!part.frame[d][row * FrameSize + column]) continue;
				++drawn;
				inner += part.at(d, column - step, row) && part.at(d, column + step, row) && part.at(d, column, row - step) && part.at(d, column, row + step);
			}
	return drawn > 0 && inner < drawn * ThinInner;
}

/// A body's pieces are joined: no limb stands a hair off the body it belongs to (the owner: "No thin slits should be
/// present ever!", and of a snake, "Cobra missing body - disjoined body").
/// Each part of a body is made on its own and stays a quarter of a voxel inside its drawn edge (see SliceInset), so
/// an arm drawn against a shoulder stood a cell off it, all round: a Skeleton's two arms and its toes, a soldier's
/// arm raised to aim, hung in the air beside the body. And a long body is its side drawing given width (see profile),
/// in pieces where that has a pixel's gap in a thin tail or a leg's bar stands off the rounded trunk above it.
/// So, of the pieces (cells touching by a face, an edge or a corner): wherever two stand SlitMost cells apart or
/// less, the cells between are filled, all along; a piece still apart gets a bridge three cells thick to the nearest
/// cell of the rest, if that is JoinMost or nearer. One further off stays where it is drawn. Cells gained are of the
/// part beside them. (The smallest pieces, a few cells each, were dropped as specks at first: they were a Skeleton's
/// toes, drawn a dot each, and its feet's lowest rows fell from 85% covered to 66%. They are joined as the rest are.)
const int SlitMost = 2, JoinMost = (int)(3.0f * VOXELSCALE / Cell);
void joinPieces(std::vector<Uint8> &owner)
{
	std::vector<int> piece(GridCells, -1);
	std::vector<std::vector<int>> pieces;
	for (int start = 0; start < GridCells; ++start)
	{
		if (!owner[start] || piece[start] >= 0) continue;
		const int label = (int)pieces.size();
		pieces.emplace_back(1, start);
		piece[start] = label;
		for (size_t i = 0; i < pieces[label].size(); ++i)
		{
			const int cell = pieces[label][i], up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
			for (int a = std::max(0, across - 1); a <= std::min(GridAcross - 1, across + 1); ++a)
				for (int b = std::max(0, along - 1); b <= std::min(GridAlong - 1, along + 1); ++b)
					for (int c = std::max(0, up - 1); c <= std::min(GridUp - 1, up + 1); ++c)
					{
						const int other = cellIndex(a, b, c);
						if (owner[other] && piece[other] < 0) { piece[other] = label; pieces[label].push_back(other); }
					}
		}
	}
	if (pieces.size() < 2) return;
	const int biggest = (int)(std::max_element(pieces.begin(), pieces.end(), [](const std::vector<int> &one, const std::vector<int> &other) { return one.size() < other.size(); }) - pieces.begin());
	auto place = [](int cell, int at[3]) { at[2] = cell % GridUp; at[1] = (cell / GridUp) % GridAlong; at[0] = cell / (GridUp * GridAlong); };
	// (which pieces are one by now: each one's first of them)
	std::vector<int> group(pieces.size());
	for (size_t i = 0; i < group.size(); ++i) group[i] = (int)i;
	auto groupOf = [&](int label) { while (group[label] != label) label = group[label] = group[group[label]]; return label; };
	// the cells between two pieces a slit apart
	std::vector<std::pair<int, Uint8>> gained;
	for (int label = 0; label < (int)pieces.size(); ++label)
	{
		if (label == biggest) continue;
		for (const int cell : pieces[label])
		{
			int a[3];
			place(cell, a);
			for (int da = -SlitMost - 1; da <= SlitMost + 1; ++da)
				for (int db = -SlitMost - 1; db <= SlitMost + 1; ++db)
					for (int dc = -SlitMost - 1; dc <= SlitMost + 1; ++dc)
					{
						const int across = a[0] + da, along = a[1] + db, up = a[2] + dc;
						if (across < 0 || along < 0 || up < 0 || across >= GridAcross || along >= GridAlong || up >= GridUp) continue;
						const int other = piece[cellIndex(across, along, up)];
						if (other < 0 || other == label) continue;
						group[groupOf(other)] = groupOf(label);
						const int steps = std::max({ std::abs(da), std::abs(db), std::abs(dc) });
						for (int step = 1; step < steps; ++step)
						{
							const int between = cellIndex(a[0] + (int)std::lround(da * (float)step / steps), a[1] + (int)std::lround(db * (float)step / steps),
								a[2] + (int)std::lround(dc * (float)step / steps));
							if (!owner[between]) gained.push_back({ between, owner[cell] });
						}
					}
		}
	}
	for (const std::pair<int, Uint8> &cell : gained) if (!owner[cell.first] && cellUp(cell.first % GridUp) >= 0.0f) owner[cell.first] = cell.second;
	// a bridge for each piece still apart, the bigger first
	std::vector<int> order;
	for (int label = 0; label < (int)pieces.size(); ++label) if (!pieces[label].empty() && groupOf(label) != groupOf(biggest)) order.push_back(label);
	std::sort(order.begin(), order.end(), [&](int one, int other) { return pieces[one].size() > pieces[other].size(); });
	for (const int label : order)
	{
		if (groupOf(label) == groupOf(biggest)) continue;
		int best = JoinMost * JoinMost + 1, from = -1, to = -1;
		for (const int cell : pieces[label])
		{
			int a[3];
			place(cell, a);
			for (int other = 0; other < (int)pieces.size(); ++other)
			{
				if (groupOf(other) != groupOf(biggest)) continue;
				for (const int there : pieces[other])
				{
					int b[3];
					place(there, b);
					const int apart = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
					if (apart < best) { best = apart; from = cell; to = there; }
				}
			}
		}
		if (from < 0) continue;
		int a[3], b[3];
		place(from, a);
		place(to, b);
		const int steps = std::max({ std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2]), 1 });
		for (int step = 0; step <= steps; ++step)
		{
			int at[3];
			for (int axis = 0; axis < 3; ++axis) at[axis] = a[axis] + (int)std::lround((b[axis] - a[axis]) * (float)step / steps);
			for (int da = -1; da <= 1; ++da)
				for (int db = -1; db <= 1; ++db)
					for (int dc = -1; dc <= 1; ++dc)
					{
						const int across = at[0] + da, along = at[1] + db, up = at[2] + dc;
						if (across < 0 || along < 0 || up < 0 || across >= GridAcross || along >= GridAlong || up >= GridUp || cellUp(up) < 0.0f) continue;
						if (!owner[cellIndex(across, along, up)]) owner[cellIndex(across, along, up)] = owner[from];
					}
		}
		group[groupOf(label)] = groupOf(biggest);
	}
}

/// A limb that ends early goes on down as its front drawing has it (a player, GitHub issue #211: XPiratez's "Imps
/// have 1 leg"; the owner: "Go and improve all these isues"). A body drawn on one frame in a stride has its legs one
/// before the other: the slice of a leg's row is stood where the other drawings show most of it (see limb), and where
/// they show the wrong leg there the carving cuts it off below the knee. So, row by row down the front drawing: a
/// stretch of drawn pixels that nothing of the body lands on, under a row the body does land on over half the stretch
/// or more, takes the body's cells behind each of that row's pixels, moved a row down: the thing goes on as it was,
/// wherever the front drawing has it. (Over half: what begins beside a thing is not carried on from the one pixel
/// next to it. A first version gave each stretch one slice as deep as all above it: a brim. And the same up the
/// drawing, for the tops of heads and for horns, built a tower on every head: a row up the front drawing is as
/// likely further back as higher.) Nothing is put under the floor.
/// @param part The frame's part (all of a body drawn on one frame).
/// @param code The part's code, for the cells it gains.
/// @param owner The body's cells so far: gained cells are added.
void continueLimbs(const PartFrames &part, Uint8 code, std::vector<Uint8> &owner)
{
	const int step = 1;
	const int pixels = FrameSize * FrameSize, rowCells = (int)std::lround(1.0f / Cell);
	std::vector<std::vector<int>> landing(pixels); // (the cells that land on each pixel of the front drawing)
	auto pixelOf = [&](int cell) -> int
	{
		const int up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
		float column, row, nearness;
		project(cellRight(across), cellAhead(along), cellUp(up), Front, false, column, row, nearness);
		const int c = (int)std::floor(column), r = (int)std::floor(row);
		return c >= 0 && r >= 0 && c < FrameSize && r < FrameSize ? r * FrameSize + c : -1;
	};
	for (int cell = 0; cell < GridCells; ++cell)
	{
		if (!owner[cell]) continue;
		const int at = pixelOf(cell);
		if (at >= 0) landing[at].push_back(cell);
	}
	for (int row = step > 0 ? 1 : FrameSize - 2; row >= 0 && row < FrameSize; row += step)
	{
		for (int column = 0, start = -1; column <= FrameSize; ++column)
		{
			const bool lacking = column < FrameSize && part.frame[Front][row * FrameSize + column] && landing[row * FrameSize + column].empty();
			if (lacking && start < 0) start = column;
			if (lacking || start < 0) continue;
			const int first = start, last = column - 1;
			start = -1;
			int over = 0;
			for (int c = first; c <= last; ++c) over += !landing[(row - step) * FrameSize + c].empty();
			if (over * 2 < last - first + 1) continue;
			// (Not a sliver along a thing the body has: the stretch is half or more of the drawing's own stretch there. A
			// hand held before a thigh went on down the thigh's edge to the floor, a stick, where the body's leg stood a
			// pixel narrower than drawn.)
			int runFirst = first, runLast = last;
			while (runFirst > 0 && part.frame[Front][row * FrameSize + runFirst - 1]) --runFirst;
			while (runLast < FrameSize - 1 && part.frame[Front][row * FrameSize + runLast + 1]) ++runLast;
			if ((last - first + 1) * 2 < runLast - runFirst + 1) continue;
			for (int c = first; c <= last; ++c)
			{
				const std::vector<int> from = landing[(row - step) * FrameSize + c]; // (a copy: the cells gained land on pixels too)
				for (const int cell : from)
				{
					// (a row down the drawing is a row's worth of cells lower; the half step between keeps it whole)
					for (int moved = 1; moved <= rowCells; ++moved)
					{
						const int up = cell % GridUp - moved * step;
						if (up < 0 || up >= GridUp || cellUp(up) < 0.0f) continue;
						const int gained = cell - cell % GridUp + up;
						if (owner[gained]) continue;
						owner[gained] = code;
						if ((int)Painted.size() == GridCells) Painted[gained] = part.frame[Front][row * FrameSize + c];
						const int at = pixelOf(gained);
						if (at >= 0) landing[at].push_back(gained);
					}
				}
			}
		}
	}
}

/// A big walker's shape, cut by its four drawings from front, back and sides (see makeModel), is rounded as it stands:
/// what four outlines leave is square where it is seen from between them, a block on legs. At each height every cell
/// has the body's stretch through it across and its stretch along; it stays where it lies within the oval those two
/// span, RoundSlack over. A leg comes out a round post, a trunk an oval, by what the four drawings left alone: no
/// quarter drawing is asked.
const float RoundSlack = 1.15f;
void roundPlan(std::vector<Uint8> &cells)
{
	std::vector<float> acrossOff((size_t)GridAcross * GridAlong), alongOff((size_t)GridAcross * GridAlong);
	for (int up = 0; up < GridUp; ++up)
	{
		bool any = false;
		// each cell's place in its stretch across, -1 to 1 from end to end
		for (int along = 0; along < GridAlong; ++along)
			for (int across = 0, start = -1; across <= GridAcross; ++across)
			{
				const bool in = across < GridAcross && cells[cellIndex(across, along, up)];
				if (in && start < 0) start = across;
				if (in || start < 0) continue;
				for (int a = start; a < across; ++a) acrossOff[(size_t)a * GridAlong + along] = (2.0f * (a - start) + 1.0f) / (across - start) - 1.0f;
				start = -1;
				any = true;
			}
		if (!any) continue;
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0, start = -1; along <= GridAlong; ++along)
			{
				const bool in = along < GridAlong && cells[cellIndex(across, along, up)];
				if (in && start < 0) start = along;
				if (in || start < 0) continue;
				for (int a = start; a < along; ++a) alongOff[(size_t)across * GridAlong + a] = (2.0f * (a - start) + 1.0f) / (along - start) - 1.0f;
				start = -1;
			}
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
			{
				const int cell = cellIndex(across, along, up);
				if (!cells[cell]) continue;
				const float x = acrossOff[(size_t)across * GridAlong + along], y = alongOff[(size_t)across * GridAlong + along];
				if (x * x + y * y > RoundSlack) cells[cell] = 2; // (marked: taken out below, the stretches stay as they were meanwhile)
			}
	}
	for (Uint8 &cell : cells) if (cell == 2) cell = 0;
}

/// ---- The standard humanoid ----
/// The owner: "For humanoid body set a general beautiful humanoid that conforms to standards. Legs waist feet neck
/// head and adapt our models to that!", and, of who it is for: "For humanoids i ment only people!", "Leave old units
/// as they were before!", "Make fixes on per unit basis always". So only a unit the table names a person
/// ("humanoid: standard": X-COM's soldiers, the civilians) is made so; every other body, a Sectoid's, a Muton's, a
/// zombie's, stays as its drawings alone leave it. A person's body is first made from its drawings, as every body
/// is (see makeModel): slices of its drawings' rows, cut by its outlines. That body has its drawings' size and pose,
/// and their pixels' steps, the notches where two drawings differ, a head that sits on the shoulders as a block, feet
/// that are plates. standardBody makes it again as a humanoid is built, to that body's own measures:
///  - every part is taken apart into its sections, a piece at a height, each an oval as wide and as deep as the piece
///    (a piece that is two joined by a thin bridge, the two legs at the hips, is two), and the sections that follow
///    each other up a limb are smoothed along it: a limb is a round tube, the trunk a little square;
///  - the head is an egg: its widest section's oval, round above it to the crown and round below it to the neck (what
///    stands thin above the crown, ears, horns, a plume, stays as drawn);
///  - there is a neck: where the body is thinnest between the head and the shoulders (no lower than where the arms
///    begin), NeckShare of the head thick at most, a voxel long, the shoulders sloping away from it;
///  - a waist, a little in, low on the trunk;
///  - an arm with bones (see armEnd, placeElbow) is its bones: a shoulder joined to the trunk, an upper arm, a
///    forearm tapering to the wrist, a hand;
///  - each leg goes straight down from its ankle (its thinnest above the foot) to a foot: a sole on the floor from
///    heel to toe, FootLong of the body's height long and pointing ahead, toes out no more than SplayMost, however
///    long and whichever way the drawing has the shoe (the games' civilians stand with their shoes out sideways; as
///    long as drawn, a foot was a fifth of the body: the owner, "Civilian has large feet correct!").
///  - a kneeling body's legs (of a body drawn in parts) are those of a body down on one knee: hips, a thigh ahead to a
///    raised knee and a shin down to a foot flat on the floor, the other thigh down to a knee on the floor and its
///    shin back to a foot on its toes; which side is which, how far ahead, how high and how far back, by what the
///    drawings left of the legs (the owner, of kneeling bodies: "Make kneeling beautiful"; a kneeling pair of legs
///    cut from eight small drawings was a lump under a disc of hips).
/// Sizes, places and the pose stay the drawings'; the colours are painted on after, as on any body. Of the named,
/// not made so: a body on one frame that shows no two legs, one drawn leaning (see makeModel).
/// (All in voxels but where said. StandardTrunk, StandardHead, StandardLimb: how far the smoothing along a limb
/// reaches. SplitDip: a piece is two where, along its length, it is this thin against both its sides. RoundWide: a
/// section's oval is at most this many times its cells' spread wide (a stray cell doesn't widen it). CapShare: a
/// limb's free end is rounded off over this much of its thickness. NeckPinch: a neck is at most this much of what is
/// above and below it, in area; ShoulderJump: without one, the shoulders begin where the body is this many times what
/// is above it. ChinLong, ShoulderLong: over how much the neck widens to the head and to the
/// shoulders. HeadMost: a head without arms to tell its end is at most this much of the body's height; HeadLong: an
/// egg at most this long for its width; HeadDome: its top round over this much of its half width; CrownShare: what
/// is thinner than this much of the head, for a voxel and more, is no part of the egg; HeadFlat: what is over the neck
/// and more than this many times as wide as it is high is no head (a frill, a wide hat, a Muton's shoulders). WaistIn: how much in. LegWide:
/// a leg's ankle is at most this thick, half across; AnkleReach: it is looked for this far above the foot's top.
/// FootHigh: a foot's top over the ankle; ToeHigh: its toe's, of that; FootLong, FootWide: its length and its
/// least half width, of the body's height. HeadFull: how full the egg is (2 an egg, more squarer: a head keeps its
/// hair's breadth; a plain egg left a woman's face a bald ball, the owner: "bald because face colour is taken to the
/// hair"). FaceTurn: a head's cubes turned to the front within this (the cosine: 53 degrees) are its face, painted by
/// the front drawing; HairReach: how far, in pixels, the back drawing is searched for the hair's colour where the
/// head is fuller than drawn (see makeModel). LimbRound: a limb at least LimbLong long is
/// at least this thick one way for the other, where it is no more than LimbThick across, half. TrunkSquare: the power of the trunk's sections' outline, 2 an oval.)
constexpr float StdTrunk = 0.6f, StdHead = 0.4f, StdLimb = 0.6f, SplitDip = 0.4f, CapShare = 1.0f, RoundWide = 2.2f, NeckPinch = 0.85f, NeckShare = 0.6f,
	NeckHalf = 0.5f, ChinLong = 1.0f, ShoulderLong = 1.25f, WaistIn = 0.10f, FootHigh = 1.5f, FootLong = 0.13f, ToeHigh = 0.65f, LegWide = 3.0f,
	TrunkSquare = 2.5f, SplayMost = 40.0f, FootWide = 0.028f, HeadFull = 2.6f, HeadDome = 0.7f, HeadMost = 0.42f, HeadLong = 1.3f, AnkleReach = 2.5f, LimbRound = 0.75f, LimbLong = 2.5f,
	CrownShare = 0.5f, HeadFlat = 1.6f, SectionSolid = 0.6f, LimbThick = 2.5f, ShoulderJump = 2.0f, FaceTurn = 0.6f;
constexpr int HairReach = 4 * VOXELSCALE;
/// A feminine figure (the unit table's "figure: feminine", see standardBody): the trunk's breadth, by its height from the
/// hips (0) to the neck (1), times FemBelt from the hips up to FemBeltTo (where a belt sits: wider than drawn, the
/// standard humanoid's waist pinch is there; the owner: "increase the waist - where chest meets the legs - where belt
/// would be"), FemWaist at the waist (FemWaistAt), FemChest at the chest (FemChestAt; "keep chest 85 %") and
/// FemShoulders at the shoulders, straight between; its depth times FemDepth; the arms' thickness times
/// FemLimb, the legs' FemLeg; the shoulder joints in as the shoulders are (the elbows half as far, the hands where they
/// are: what they hold stays in them). A bust at BustAt of that height: two balls BustApart of the chest's half breadth either side of its middle,
/// BustSize of it thick (half), standing BustOut of themselves out of the chest's front.
constexpr float FemBelt = 1.1f, FemBeltTo = 0.25f, FemWaist = 1.0f, FemWaistAt = 0.45f, FemChest = 0.85f, FemChestAt = 0.68f, FemShoulders = 0.62f, FemDepth = 0.85f,
	FemLimb = 0.62f, FemLeg = 0.72f, BustAt = 0.66f, BustApart = 0.45f, BustSize = 0.42f, BustOut = 0.75f;
/// A kneeling body's legs (see standardBody, the kneeling legs). ThighShare: a thigh's thickness, half, of the trunk's
/// half breadth at its foot, within ThighLeast and ThighMost voxels and no more than ThighTall of the body's height; KneeShare, ShinLeast, ShinMost: its knee's of
/// that, and its shin's, at the ankle; KneelLow: the legs' drawing under this many voxels is the feet and the shin
/// on the ground; KneeUpLeast: the raised knee stands at least this much of the legs' height; ShinLean: its shin
/// leans back from it at most this much of the knee's height, and ahead a third of that; RearFoot: the foot behind
/// stands on its toes this steep (degrees); FootKneeling: a kneeling body is this much lower than it stands (its
/// feet are as long as when it stands); KneeOut: a knee stands at most this many voxels further out than its hip.
constexpr float ThighShare = 0.62f, ThighLeast = 1.3f, ThighMost = 2.4f, KneeShare = 0.9f, ShinLeast = 0.55f, ShinMost = 1.0f, ThighTall = 0.075f, KneelLow = 2.0f, KneeUpLeast = 0.55f,
	ShinLean = 0.45f, RearFoot = 35.0f, FootKneeling = 1.2f, KneeOut = 1.5f;
/// An arm's bones as placed (see makeModel), for standardBody: its joints, and how thick its upper and lower bone are.
struct StandardArm { bool any = false; float shoulder[3], elbow[3], hand[3], radius[2]; };
/// A piece of a part at one height: its middle and its oval (the squares of its half sizes along its own axes, as a
/// matrix), in cells. Ragged: it fills less than SectionSolid of its oval: a star, a hook, a thing with arms out at
/// that height, no section of a limb; it stays as its cells are.
struct Section { Uint8 part; int up; float right, ahead, xx, xy, yy; std::vector<int> cells, above, below; bool ragged = false; };
inline float sectionRadius(const Section &one) { return std::sqrt(std::sqrt(std::max(one.xx * one.yy - one.xy * one.xy, 1e-6f))); }
/// Fills the empty cells within a round bar from a to b, radiusA thick at a and radiusB at b, with a part's code;
/// with `over`, the torso's cells too.
void fillBar(std::vector<Uint8> &cells, Uint8 code, const float a[3], const float b[3], float radiusA, float radiusB, bool over = false)
{
	const float most = std::max(radiusA, radiusB);
	auto range = [&](int axis, float from, int count, int &first, int &last) {
		first = std::max(0, (int)std::floor((std::min(a[axis], b[axis]) - most - from) / Cell));
		last = std::min(count - 1, (int)std::ceil((std::max(a[axis], b[axis]) + most - from) / Cell));
	};
	int across0, across1, along0, along1, up0, up1;
	range(0, AcrossFrom, GridAcross, across0, across1);
	range(1, AlongFrom, GridAlong, along0, along1);
	range(2, UpFrom, GridUp, up0, up1);
	const float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, length2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
	for (int across = across0; across <= across1; ++across)
		for (int along = along0; along <= along1; ++along)
			for (int up = up0; up <= up1; ++up)
			{
				const float point[3] = { cellRight(across) - a[0], cellAhead(along) - a[1], cellUp(up) - a[2] };
				const float t = length2 > 1e-9f ? std::clamp((point[0] * ab[0] + point[1] * ab[1] + point[2] * ab[2]) / length2, 0.0f, 1.0f) : 0.0f;
				const float off[3] = { point[0] - t * ab[0], point[1] - t * ab[1], point[2] - t * ab[2] }, radius = radiusA + (radiusB - radiusA) * t;
				Uint8 &cell = cells[cellIndex(across, along, up)];
				if ((!cell || (over && cell == VoxelUnitModel::Torso)) && off[0] * off[0] + off[1] * off[1] + off[2] * off[2] <= radius * radius) cell = code;
			}
}
/// Makes a body that walks on two legs again as the standard humanoid (see above). Whole: all of it is drawn on one
/// frame, and is the torso's part (its legs among it); stands: its legs stand (not kneeling); arms: its arms' bones
/// (left, right), where it has them; armsOver: they lie over the body where they touch it (the unit table's arms
/// outside); legsDrawn: its legs' drawings, to paint its feet by; headBottom: gets the height its head begins at,
/// over the neck (voxels; very high for a body without a head found), to paint its face and hair by (see makeModel).
void standardBody(std::vector<Uint8> &owner, bool whole, bool stands, const StandardArm armsDrawn[2], bool armsOver, const PartFrames &legsDrawn, float &headBottom)
{
	StandardArm arms[2] = { armsDrawn[0], armsDrawn[1] }; // (as placed; a feminine figure's shoulders come in, see step 4)
	headBottom = 1e9f;
	const float V = VOXELSCALE / Cell; // (cells a voxel)
	std::vector<Section> sections;
	std::vector<int> at(GridCells, -1);
	// 1. the sections: each part's pieces at each height, a piece that is two joined by a thin bridge taken apart
	{
		std::vector<int> stack;
		std::vector<std::vector<int>> work;
		for (int up = 0; up < GridUp; ++up)
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
				{
					const int first = cellIndex(across, along, up);
					if (!owner[first] || at[first] != -1) continue;
					const Uint8 part = owner[first];
					std::vector<int> blob;
					at[first] = -2;
					stack.push_back(first);
					while (!stack.empty())
					{
						const int cell = stack.back();
						stack.pop_back();
						blob.push_back(cell);
						const int b = (cell / GridUp) % GridAlong, a = cell / (GridUp * GridAlong);
						for (int da = -1; da <= 1; ++da)
							for (int db = -1; db <= 1; ++db)
							{
								if (a + da < 0 || b + db < 0 || a + da >= GridAcross || b + db >= GridAlong) continue;
								const int other = cellIndex(a + da, b + db, up);
								if (owner[other] == part && at[other] == -1) { at[other] = -2; stack.push_back(other); }
							}
					}
					work.clear();
					work.push_back(std::move(blob));
					for (int depth = 0; !work.empty(); ++depth)
					{
						std::vector<int> cells = std::move(work.back());
						work.pop_back();
						const int count = (int)cells.size();
						float ma = 0.0f, mb = 0.0f;
						for (int cell : cells) { ma += cell / (GridUp * GridAlong); mb += (cell / GridUp) % GridAlong; }
						ma /= count; mb /= count;
						float caa = 1.0f / 12.0f, cab = 0.0f, cbb = 1.0f / 12.0f;
						for (int cell : cells)
						{
							const float da = cell / (GridUp * GridAlong) - ma, db = (cell / GridUp) % GridAlong - mb;
							caa += da * da / count; cab += da * db / count; cbb += db * db / count;
						}
						const float angle = 0.5f * std::atan2(2.0f * cab, caa - cbb), ua = std::cos(angle), ub = std::sin(angle);
						float most = 0.0f, mostOther = 0.0f, least = 1e9f;
						for (int cell : cells)
						{
							const float da = cell / (GridUp * GridAlong) - ma, db = (cell / GridUp) % GridAlong - mb;
							most = std::max(most, std::abs(da * ua + db * ub));
							mostOther = std::max(mostOther, std::abs(-da * ub + db * ua));
							least = std::min(least, da * ua + db * ub);
						}
						// (two pieces joined by a thin bridge: taken apart where, along its length, it is thinnest)
						if (count >= 8 && depth < 6)
						{
							const int bins = (int)std::floor(2.0f * most) + 2;
							std::vector<int> counts(bins, 0);
							for (int cell : cells)
							{
								const float da = cell / (GridUp * GridAlong) - ma, db = (cell / GridUp) % GridAlong - mb;
								++counts[std::min(bins - 1, std::max(0, (int)std::floor(da * ua + db * ub - least)))];
							}
							int cut = -1;
							float lowest = SplitDip;
							for (int bin = 1; bin + 1 < bins; ++bin)
							{
								const int before = *std::max_element(counts.begin(), counts.begin() + bin), after = *std::max_element(counts.begin() + bin + 1, counts.end());
								const int sides = std::min(before, after);
								if (sides < 2) continue;
								const float share = (float)counts[bin] / sides;
								if (share < lowest) { lowest = share; cut = bin; }
							}
							if (cut >= 0)
							{
								std::vector<int> one, other;
								for (int cell : cells)
								{
									const float da = cell / (GridUp * GridAlong) - ma, db = (cell / GridUp) % GridAlong - mb;
									(da * ua + db * ub - least < cut + 0.5f ? one : other).push_back(cell);
								}
								if (one.size() >= 3 && other.size() >= 3)
								{
									work.push_back(std::move(one));
									work.push_back(std::move(other));
									continue;
								}
							}
						}
						const float mean = (caa + cbb) * 0.5f, spread = std::sqrt((caa - cbb) * (caa - cbb) * 0.25f + cab * cab);
						const float half = std::max(0.5f, std::min(most + 0.25f, RoundWide * std::sqrt(mean + spread))),
							halfOther = std::max(0.5f, std::min(mostOther + 0.25f, RoundWide * std::sqrt(std::max(mean - spread, 0.0f))));
						Section made;
						made.part = part;
						made.up = up;
						made.right = ma;
						made.ahead = mb;
						made.xx = half * half * ua * ua + halfOther * halfOther * ub * ub;
						made.xy = (half * half - halfOther * halfOther) * ua * ub;
						made.yy = half * half * ub * ub + halfOther * halfOther * ua * ua;
						made.ragged = count >= 12 && count < SectionSolid * 3.14159265f * half * halfOther;
						for (int cell : cells) at[cell] = (int)sections.size();
						made.cells = std::move(cells);
						sections.push_back(std::move(made));
					}
				}
	}
	// 2. a section and the one above it are of one limb where each has only the other
	for (size_t s = 0; s < sections.size(); ++s)
	{
		if (sections[s].up + 1 >= GridUp) continue;
		for (int cell : sections[s].cells)
		{
			const int t = at[cell + 1];
			if (t < 0 || sections[t].part != sections[s].part) continue;
			if (std::find(sections[s].above.begin(), sections[s].above.end(), t) == sections[s].above.end()) { sections[s].above.push_back(t); sections[t].below.push_back((int)s); }
		}
	}
	std::vector<std::vector<int>> chains;
	std::vector<int> chainOf(sections.size(), -1);
	for (size_t s = 0; s < sections.size(); ++s)
	{
		if (sections[s].below.size() == 1 && sections[sections[s].below[0]].above.size() == 1) continue; // (not a limb's lowest)
		std::vector<int> chain(1, (int)s);
		while (sections[chain.back()].above.size() == 1 && sections[sections[chain.back()].above[0]].below.size() == 1) chain.push_back(sections[chain.back()].above[0]);
		for (int k : chain) chainOf[k] = (int)chains.size();
		chains.push_back(std::move(chain));
	}
	// (the middles and the ovals of a run of sections smoothed along it)
	auto smoothRun = [&](const std::vector<int> &run, int from, int to, float sigma, bool middles, bool ovals) {
		const int length = to - from;
		if (length < 2 || sigma <= 0.0f) return;
		const int reach = (int)std::ceil(2.5f * sigma);
		std::vector<float> values(length * 5), smooth(length * 5);
		for (int i = 0; i < length; ++i)
		{
			const Section &one = sections[run[from + i]];
			const float all[5] = { one.right, one.ahead, one.xx, one.xy, one.yy };
			std::copy(all, all + 5, values.begin() + i * 5);
		}
		for (int i = 0; i < length; ++i)
		{
			float weights = 0.0f, sum[5] = {};
			for (int j = std::max(0, i - reach); j <= std::min(length - 1, i + reach); ++j)
			{
				const float weight = std::exp(-0.5f * (j - i) * (j - i) / (sigma * sigma));
				weights += weight;
				for (int v = 0; v < 5; ++v) sum[v] += weight * values[j * 5 + v];
			}
			for (int v = 0; v < 5; ++v) smooth[i * 5 + v] = sum[v] / weights;
		}
		for (int i = 0; i < length; ++i)
		{
			Section &one = sections[run[from + i]];
			if (middles) { one.right = smooth[i * 5]; one.ahead = smooth[i * 5 + 1]; }
			if (ovals) { one.xx = smooth[i * 5 + 2]; one.xy = smooth[i * 5 + 3]; one.yy = smooth[i * 5 + 4]; }
		}
	};
	auto scaleOval = [&](Section &one, float by) { one.xx *= by * by; one.xy *= by * by; one.yy *= by * by; };
	// (a run's free end rounded off: over as many sections as the end is thick, CapShare of it)
	auto freeEnd = [&](const Section &end, int step) {
		if (end.up + step < 0 || end.up + step >= GridUp) return true;
		int against = 0;
		for (int cell : end.cells) if (owner[cell + step]) ++against;
		return against * 4 < (int)end.cells.size();
	};
	auto capEnd = [&](const std::vector<int> &run, bool top) {
		const int length = (int)run.size();
		const Section &last = sections[top ? run.back() : run.front()];
		if (!(top ? last.above.empty() : last.below.empty()) || !freeEnd(last, top ? 1 : -1)) return;
		if (!top && cellUp(last.up) < 2.0f * VOXELSCALE) return; // (standing on the floor)
		const float mean = (last.xx + last.yy) * 0.5f, spread = std::sqrt((last.xx - last.yy) * (last.xx - last.yy) * 0.25f + last.xy * last.xy);
		const int cap = std::min(length / 2, (int)std::lround(CapShare * std::sqrt(std::max(mean - spread, 0.25f))));
		for (int k = 0; k < cap; ++k)
		{
			const float off = (cap - k - 0.5f) / cap;
			scaleOval(sections[top ? run[length - 1 - k] : run[k]], std::sqrt(1.0f - off * off));
		}
	};
	std::vector<char> left(sections.size(), 0); // (a section left out of the body made again)
	std::vector<char> rounded(sections.size(), 0); // (a section of the head: an oval, where the trunk's are a little square)
	// 3. the legs: the limbs that stand on the floor
	const Uint8 legsPart = whole ? (Uint8)VoxelUnitModel::Torso : (Uint8)VoxelUnitModel::Legs;
	const int footTop = (int)std::ceil((FootHigh * VOXELSCALE - UpFrom) / Cell - 0.5f);
	struct Leg { int chain, ankle; };
	std::vector<Leg> legs;
	std::vector<char> isLeg(chains.size(), 0);
	if (stands)
	{
		for (size_t c = 0; c < chains.size(); ++c)
		{
			const std::vector<int> &chain = chains[c];
			if (sections[chain[0]].part != legsPart || sections[chain[0]].up > footTop + (int)V || sections[chain.back()].up < footTop + 2 * (int)V) continue;
			// (its ankle: where it is thinnest above the foot; what is drawn of a shoe reaches higher than a foot's top)
			int ankle = -1;
			for (int k : chain)
			{
				if (sections[k].up < footTop) continue;
				if (sections[k].up > footTop + (int)(AnkleReach * V)) break;
				if (ankle < 0 || sectionRadius(sections[k]) < sectionRadius(sections[ankle])) ankle = k;
			}
			if (ankle >= 0 && sectionRadius(sections[ankle]) <= LegWide * V) legs.push_back({ (int)c, ankle });
		}
	}
	const bool feet = legs.size() == 2;
	if (whole && !feet) return; // (a robe, a thing on no legs: no humanoid to tell, left as it is)
	if (feet) for (const Leg &leg : legs) isLeg[leg.chain] = 1;
	// 4. the head, the neck and the trunk: the torso's sections from its top down
	std::vector<int> path;
	{
		int top = -1;
		for (size_t s = 0; s < sections.size(); ++s)
			if (sections[s].part == VoxelUnitModel::Torso && sections[s].cells.size() >= 4 && (top < 0 || sections[s].up > sections[top].up || (sections[s].up == sections[top].up && sections[s].cells.size() > sections[top].cells.size()))) top = (int)s;
		for (int s = top; s >= 0; )
		{
			if (isLeg[chainOf[s]]) break;
			path.push_back(s);
			int next = -1;
			for (int below : sections[s].below) if (next < 0 || sections[below].cells.size() > sections[next].cells.size()) next = below;
			s = next;
		}
		std::reverse(path.begin(), path.end());
	}
	std::vector<char> onPath(sections.size(), 0);
	for (int k : path) onPath[k] = 1;
	const int length = (int)path.size();
	bool headRound = false;
	float bust[2][3] = {}, bustRadius = 0.0f; // (a feminine figure's bust: see below and step 6)
	int headLow = 0, headHigh = 0; // (the head's egg: from this layer to this)
	float headThick = 0.0f;
	int neck = -1;
	if (length >= (int)(4 * V))
	{
		std::vector<float> area(length);
		for (int i = 0; i < length; ++i) area[i] = sectionRadius(sections[path[i]]) * sectionRadius(sections[path[i]]);
		float best = NeckPinch;
		// (no lower than where the arms begin; without arms to tell, a head is at most HeadMost of the body's height)
		float shoulders = -1e9f;
		for (int arm = 0; arm < 2; ++arm) if (arms[arm].any) shoulders = std::max(shoulders, arms[arm].shoulder[2]);
		const int shoulderLayer = (int)std::floor((shoulders - UpFrom) / Cell);
		int lowest = length - 1 - (int)(HeadMost * (sections[path.back()].up + 1 - (-UpFrom / Cell)));
		if (shoulders > -1e8f) for (int i = 0; i < length; ++i) if (sections[path[i]].up == shoulderLayer) lowest = i - (int)(0.5f * V);
		for (int i = length - 1 - (int)(1.5f * V); i >= std::max(1, lowest); --i)
		{
			const float above = *std::max_element(area.begin() + i + 1, area.end()), below = *std::max_element(area.begin() + std::max(0, i - (int)(3 * V)), area.begin() + i);
			const float score = area[i] / std::min(above, below);
			// (the first pinch from the top, followed down to where it is thinnest: under it may be another, between
			// the shoulders' armour and the chest)
			if (score < best)
			{
				// (down while it gets no thicker than a quarter over its thinnest; of sections as thin, the lowest)
				neck = i;
				for (int j = i - 1; j >= std::max(1, lowest) && area[j] <= 1.25f * area[neck]; --j) if (area[j] <= 1.05f * area[neck]) neck = j;
				break;
			}
			// (no pinch, and here the body is suddenly ShoulderJump times what is above it: a head that goes straight
			// into the shoulders. Its neck is the head's foot)
			if (area[i] >= ShoulderJump * above)
			{
				neck = std::min(length - 1 - (int)(1.5f * V), i + 1 + (int)std::lround(NeckHalf * V));
				break;
			}
		}
		// (a head is no wider than all the body under it, where there are no arms to tell the shoulders: such a
		// "neck" is a waist, and what is above it a chest with its arms)
		if (neck >= 0 && shoulders < -1e8f && *std::max_element(area.begin() + neck + 1, area.end()) >= *std::max_element(area.begin(), area.begin() + neck)) neck = -1;
		// (no pinch drawn: just over where the arms begin)
		if (neck < 0 && shoulders > -1e8f)
		{
			const int layer = (int)std::floor((shoulders + 0.5f * VOXELSCALE - UpFrom) / Cell);
			for (int i = 1; i < length - (int)(1.5f * V); ++i) if (sections[path[i]].up == layer) neck = i;
		}
	}
	// (what is over the neck must be a head: not far wider than it is high, a frill, a wide hat, the hunched
	// shoulders of a Muton with its head sunk between them; nor ragged. Without a head there is no neck to make)
	if (neck >= 0)
	{
		const int headFrom = std::min(length, neck + (int)std::lround(NeckHalf * V) + 1);
		float widest = 0.0f;
		bool ragged = false;
		for (int i = headFrom; i < length; ++i)
		{
			const Section &one = sections[path[i]];
			widest = std::max(widest, std::sqrt((one.xx + one.yy) * 0.5f + std::sqrt((one.xx - one.yy) * (one.xx - one.yy) * 0.25f + one.xy * one.xy)));
			ragged = ragged || one.ragged;
		}
		if (length - headFrom < (int)(2 * V) || 2.0f * widest > HeadFlat * (length - headFrom) || ragged) neck = -1;
	}
	if (length >= 2)
	{
		smoothRun(path, 0, length, StdTrunk * V, true, false);
		const int half = (int)std::lround(NeckHalf * V);
		if (neck >= 0)
		{
			const int headFrom = std::min(length, neck + half + 1), trunkTo = std::max(0, neck - half);
			if (headFrom < length) headBottom = cellUp(sections[path[headFrom]].up) - 0.5f * Cell;
			smoothRun(path, headFrom, length, StdHead * V, false, true);
			smoothRun(path, 0, trunkTo, StdTrunk * V, false, true);
			std::vector<float> radii;
			for (int i = headFrom; i < length; ++i) radii.push_back(sectionRadius(sections[path[i]]));
			std::sort(radii.begin(), radii.end());
			const float head = radii.empty() ? 0.0f : radii[radii.size() / 2];
			const float thin = std::min(sectionRadius(sections[path[neck]]), NeckShare * head);
			// (the head: an egg. Its widest section's oval, round above it to the top and round below it to the neck)
			bool ovoid = false;
			if (length - headFrom >= (int)(2 * V))
			{
				int widest = headFrom;
				for (int i = headFrom; i < length; ++i) if (sectionRadius(sections[path[i]]) > sectionRadius(sections[path[widest]])) widest = i;
				Section plan = sections[path[widest]];
				{
					float xx = 0.0f, xy = 0.0f, yy = 0.0f;
					int many = 0;
					for (int i = std::max(headFrom, widest - (int)(0.75f * V)); i <= std::min(length - 1, widest + (int)(0.75f * V)); ++i, ++many)
					{
						xx += sections[path[i]].xx; xy += sections[path[i]].xy; yy += sections[path[i]].yy;
					}
					plan.xx = xx / many; plan.xy = xy / many; plan.yy = yy / many;
					const float middle = (plan.xx + plan.yy) * 0.5f, apart = std::sqrt((plan.xx - plan.yy) * (plan.xx - plan.yy) * 0.25f + plan.xy * plan.xy);
					const float most = HeadLong * HeadLong * (middle - apart);
					if (middle + apart > most && apart > 1e-6f)
					{
						const float now = (most - (middle - apart)) * 0.5f, by = now / apart, centre = (most + middle - apart) * 0.5f;
						const float lean = (plan.xx - plan.yy) * 0.5f * by;
						plan.xx = centre + lean; plan.yy = centre - lean; plan.xy *= by;
					}
				}
				const float mean = (plan.xx + plan.yy) * 0.5f, spread = std::sqrt((plan.xx - plan.yy) * (plan.xx - plan.yy) * 0.25f + plan.xy * plan.xy);
				const int dome = std::max(1, (int)std::lround(HeadDome * std::sqrt(std::max(mean - spread, 0.25f))));
				// (its crown: the highest of it at least CrownShare as big as its widest; ears, horns, a plume above stay as drawn)
				// (thin for a voxel and more, and for a third of the head above its widest: the top of a round head is thin
				// too, for less)
				int crown = length - 1;
				while (crown > widest && sectionRadius(sections[path[crown]]) < CrownShare * sectionRadius(sections[path[widest]])) --crown;
				if (length - 1 - crown <= std::max((int)V, (crown - widest) / 3)) crown = length - 1;
				widest = std::max(headFrom, std::min(widest, crown - dome));
				const float own = sectionRadius(plan), above = crown + 0.5f - widest, below = widest - headFrom + 0.5f, least = std::min(1.0f, thin / own);
				for (int i = headFrom; i <= crown; ++i)
				{
					Section &one = sections[path[i]];
					const float off = i >= widest ? (i - widest) / above : (widest - i) / below, round = std::pow(std::max(0.0f, 1.0f - std::pow(off, HeadFull)), 1.0f / HeadFull);
					const float by = i >= widest ? round : least + (1.0f - least) * round;
					one.xx = plan.xx * by * by; one.xy = plan.xy * by * by; one.yy = plan.yy * by * by;
					rounded[path[i]] = 1;
				}
				ovoid = true;
				headThick = own;
				headLow = sections[path[headFrom]].up;
				headHigh = sections[path[crown]].up;
			}
			for (int i = 0; i < length && head > 0.0f; ++i)
			{
				Section &one = sections[path[i]];
				const int off = std::abs(i - neck) - half;
				const float own = sectionRadius(one);
				if (off <= 0)
				{
					if (thin < own) { one.xx = one.yy = thin * thin; one.xy = 0.0f; }
					continue;
				}
				if (i > neck && ovoid) continue;
				const float t = off / ((i > neck ? ChinLong : ShoulderLong) * V);
				if (t >= 1.0f) continue;
				const float most = thin + (own - thin) * std::sqrt(1.0f - (1.0f - t) * (1.0f - t));
				if (most < own) scaleOval(one, most / own);
			}
			if (ovoid) headRound = true;
		}
		else
		{
			smoothRun(path, 0, length, StdTrunk * V, false, true);
		}
		// the waist: a little in, between the hips and the chest
		const int trunkTop = neck >= 0 ? neck - half - (int)(ShoulderLong * V) : length * 2 / 3;
		if (trunkTop >= (int)(3 * V) && (feet || !whole))
		{
			const float middle = (whole ? 0.3f : 0.2f) * trunkTop, reach = 0.3f * trunkTop;
			for (int i = 0; i < trunkTop; ++i)
			{
				const float off = std::min(1.0f, std::abs(i - middle) / reach), bump = std::cos(1.5707963f * off) * std::cos(1.5707963f * off);
				const float in = 1.0f - WaistIn * bump, inDeep = 1.0f - 0.5f * WaistIn * bump;
				Section &one = sections[path[i]];
				one.xx *= in * in; one.xy *= in * inDeep; one.yy *= inDeep * inDeep;
			}
		}
		// A feminine figure (the unit table's "figure: feminine", by name: the owner, of a gal XPiratez draws broad and
		// muscular, "lets just make her body leaner, human like and feminine (breasts...)"): the trunk below the neck
		// narrower at the shoulders and the chest, the waist as drawn, wider where a belt sits above the legs (see
		// FemBelt), a little shallower; the limbs thinner (step 5 and 6); and a bust on the chest (step 6).
		if (Feminine && neck > (int)(3 * V))
		{
			auto breadth = [](float h) {
				const float heights[6] = { 0.0f, FemBeltTo, FemWaistAt, FemChestAt, 0.9f, 1.0f }, by[6] = { FemBelt, FemBelt, FemWaist, FemChest, FemShoulders, FemShoulders };
				for (int k = 1; k < 6; ++k) if (h <= heights[k]) return by[k - 1] + (by[k] - by[k - 1]) * (h - heights[k - 1]) / (heights[k] - heights[k - 1]);
				return FemShoulders;
			};
			for (int i = 0; i < neck; ++i)
			{
				const float across = breadth((float)i / neck);
				Section &one = sections[path[i]];
				one.xx *= across * across; one.xy *= across * FemDepth; one.yy *= FemDepth * FemDepth;
			}
			// (the shoulder joints in with the shoulders, from the trunk's middle at their height)
			for (int arm = 0; arm < 2; ++arm)
			{
				if (!arms[arm].any) continue;
				const int layer = (int)std::floor((arms[arm].shoulder[2] - UpFrom) / Cell);
				float middle = 0.0f;
				bool found = false;
				for (int i = 0; i < length && !found; ++i) if (sections[path[i]].up >= layer) { middle = AcrossFrom + (sections[path[i]].right + 0.5f) * Cell; found = true; }
				if (!found) continue;
				const float in = (arms[arm].shoulder[0] - middle) * (1.0f - FemShoulders);
				arms[arm].shoulder[0] -= in;
				arms[arm].elbow[0] -= 0.5f * in;
			}
			const Section &chest = sections[path[std::clamp((int)std::lround(BustAt * neck), 0, neck - 1)]];
			const float halfAcross = std::sqrt(std::max(chest.xx, 0.0f)), halfAhead = std::sqrt(std::max(chest.yy, 0.0f)); // (cells)
			bustRadius = std::max(0.75f * VOXELSCALE, BustSize * halfAcross * Cell);
			for (int side = 0; side < 2; ++side)
			{
				bust[side][0] = AcrossFrom + (chest.right + 0.5f + (side ? 1.0f : -1.0f) * BustApart * halfAcross) * Cell;
				bust[side][1] = AlongFrom + (chest.ahead + 0.5f) * Cell + halfAhead * Cell + bustRadius * (BustOut - 1.0f);
				bust[side][2] = UpFrom + (chest.up + 0.5f) * Cell - 0.5f * bustRadius;
			}
		}
		if (!headRound) capEnd(path, true);
	}
	// (a short piece beside the head, under its crown: a tuft of hair, the corner of a hat. The head's egg is the head)
	if (headRound)
	{
		for (size_t c = 0; c < chains.size(); ++c)
		{
			const std::vector<int> &chain = chains[c];
			if (onPath[chain[0]] || sections[chain[0]].part != VoxelUnitModel::Torso || (int)chain.size() >= (int)V) continue;
			float thick = 0.0f;
			for (int k : chain) thick = std::max(thick, sectionRadius(sections[k]));
			if (sections[chain[0]].up > headLow && sections[chain.back()].up <= headHigh && thick <= 0.5f * headThick) for (int k : chain) left[k] = 1;
		}
	}
	// 4b. a kneeling body's legs: the bones of a body down on one knee, placed by what its drawings left of the legs
	// (cut from eight small drawings a kneeling pair of legs is one lump: no knee, no shin to make round). The hips at
	// the trunk's foot; the side whose legs reach less far back on the floor has its knee up: its thigh ahead to the
	// knee, as far ahead and as high as the lump is there, its shin down to a foot flat on the floor, as far ahead as
	// the lump is on the floor; the other side's thigh down to its knee on the floor, its shin back along the floor to
	// a foot on its toes, as far back as the lump reaches. (All in the model's units; hip, knee, ankle: left, right.)
	struct { bool any = false; int raised = 0; float hip[2][3], knee[2][3], ankle[2][3], toe[3], thigh = 0.0f, kneeThick = 0.0f, shin = 0.0f, foot = 0.0f; } kneel;
	if (!stands && !whole && length >= (int)(2 * V))
	{
		const float M = (float)VOXELSCALE;
		float middle = 0.0f, ahead = 0.0f, half = 0.0f;
		const int low = std::min(length, (int)(2 * V));
		for (int i = 0; i < low; ++i)
		{
			const Section &one = sections[path[i]];
			middle += (AcrossFrom + (one.right + 0.5f) * Cell) / low;
			ahead += (AlongFrom + (one.ahead + 0.5f) * Cell) / low;
			half = std::max(half, std::sqrt(std::max(one.xx, 0.0f)) * Cell);
		}
		std::vector<int> perLayer(GridUp, 0);
		for (int cell = 0; cell < GridCells; ++cell) if (owner[cell] == legsPart) ++perLayer[cell % GridUp];
		int topLayer = -1;
		for (int up = GridUp - 1; up >= 0 && topLayer < 0; --up) if (perLayer[up] >= 4) topLayer = up;
		const float legsTop = topLayer >= 0 ? cellUp(topLayer) + 0.5f * Cell : 0.0f;
		if (legsTop >= 4.0f * M && half > 0.0f)
		{
			float backLow[2] = { 1e9f, 1e9f }, foreLow[2] = { -1e9f, -1e9f }, foreUp[2] = { -1e9f, -1e9f }, outFore[2] = {}, outBack[2] = {};
			int cellsOf[2] = {};
			std::vector<int> areaOf[2] = { std::vector<int>(GridUp, 0), std::vector<int>(GridUp, 0) };
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
					for (int up = 0; up <= topLayer; ++up)
					{
						if (owner[cellIndex(across, along, up)] != legsPart) continue;
						const float r = cellRight(across) - middle, a = cellAhead(along) - ahead, u = cellUp(up);
						if (u < 0.0f) continue;
						const int h = r < 0.0f ? 0 : 1;
						++areaOf[h][up];
						if (std::abs(r) < 0.25f * M) continue; // (the middle: either side's)
						++cellsOf[h];
						if (u < KneelLow * M)
						{
							backLow[h] = std::min(backLow[h], a); foreLow[h] = std::max(foreLow[h], a);
							float &out = a >= 0.0f ? outFore[h] : outBack[h];
							if (a >= 0.0f || a <= -1.0f * M) out = std::max(out, std::abs(r));
						}
						if (u >= 0.5f * legsTop) foreUp[h] = std::max(foreUp[h], a);
					}
			if (cellsOf[0] >= 8 && cellsOf[1] >= 8 && backLow[0] < 1e8f && backLow[1] < 1e8f && foreUp[0] > -1e8f && foreUp[1] > -1e8f)
			{
				const int U = backLow[0] > backLow[1] + 0.5f * M ? 0 : backLow[1] > backLow[0] + 0.5f * M ? 1 : foreUp[0] >= foreUp[1] ? 0 : 1, D = 1 - U;
				const float side[2] = { -1.0f, 1.0f };
				kneel.any = true;
				kneel.raised = U;
				const float kneelingTall = (sections[path.back()].up + 1 - (-UpFrom / Cell)) * Cell, bodyTall = FootKneeling * kneelingTall;
				kneel.thigh = std::clamp(std::min(ThighShare * half, ThighTall * kneelingTall), ThighLeast * M, ThighMost * M);
				kneel.kneeThick = KneeShare * kneel.thigh;
				// (the shin's thickness: the raised side's lump where it is thinnest between its foot and its knee)
				float thinnest = 1e9f;
				for (int up = footTop + (int)(0.5f * V); up <= topLayer && cellUp(up) <= 0.5f * legsTop; ++up) if (areaOf[U][up] > 0) thinnest = std::min(thinnest, std::sqrt(areaOf[U][up] * Cell * Cell / 3.14159265f));
				kneel.shin = std::clamp(thinnest, ShinLeast * kneel.thigh, ShinMost * kneel.thigh);
				const float hipHalf = std::max(0.5f * kneel.thigh + 0.25f * M, half - kneel.thigh), hipUp = legsTop - 1.05f * kneel.thigh;
				for (int h = 0; h < 2; ++h) { kneel.hip[h][0] = middle + side[h] * hipHalf; kneel.hip[h][1] = ahead; kneel.hip[h][2] = hipUp; }
				// (the raised knee: where the lump is furthest ahead in its upper half, and as high as it is there)
				float kneeUp = 0.0f, kneeOut = 0.0f;
				int many = 0;
				for (int across = 0; across < GridAcross; ++across)
					for (int along = 0; along < GridAlong; ++along)
						for (int up = 0; up <= topLayer; ++up)
						{
							if (owner[cellIndex(across, along, up)] != legsPart) continue;
							const float r = cellRight(across) - middle, a = cellAhead(along) - ahead, u = cellUp(up);
							if (r * side[U] < 0.25f * M || u < 0.4f * legsTop || a < foreUp[U] - 1.0f * M) continue;
							kneeUp += u; kneeOut = std::max(kneeOut, r * side[U]); ++many;
						}
				kneeUp = many ? kneeUp / many : hipUp;
				const float kneeOutU = std::clamp(kneeOut - kneel.kneeThick, hipHalf, hipHalf + KneeOut * M);
				kneel.knee[U][0] = middle + side[U] * kneeOutU;
				kneel.knee[U][1] = ahead + std::max(1.5f * kneel.thigh, foreUp[U] - kneel.kneeThick);
				kneel.knee[U][2] = std::clamp(kneeUp, KneeUpLeast * legsTop, legsTop - kneel.kneeThick);
				// (its foot: flat on the floor, its toe as far ahead as the lump is on the floor; the shin near upright)
				kneel.foot = FootLong * bodyTall;
				const float heel = std::max(1.1f * kneel.shin, 0.25f * kneel.foot), kneeHigh = kneel.knee[U][2];
				// (as far out as the lump is on the floor ahead: the foot stands under the knee or a little outside it)
				kneel.ankle[U][0] = middle + side[U] * std::clamp(outFore[U] - std::max(1.15f * kneel.shin, FootWide * bodyTall), kneeOutU - 0.5f * M, kneeOutU + 1.0f * M);
				kneel.ankle[U][1] = std::clamp(ahead + foreLow[U] - (kneel.foot - heel), kneel.knee[U][1] - ShinLean * kneeHigh, kneel.knee[U][1] + ShinLean / 3.0f * kneeHigh);
				kneel.ankle[U][2] = cellUp(footTop);
				// (the other knee: on the floor, as far ahead as the lump is there, no further than a thigh leaning half its height)
				const float kneeOutD = std::clamp(outFore[D] - kneel.kneeThick, hipHalf, hipHalf + KneeOut * M);
				kneel.knee[D][0] = middle + side[D] * kneeOutD;
				kneel.knee[D][2] = kneel.kneeThick;
				kneel.knee[D][1] = ahead + std::clamp(foreLow[D] - kneel.kneeThick, 0.0f, 0.5f * (hipUp - kneel.kneeThick));
				// (its foot: on its toes, as far back as the lump reaches on the floor, a thigh's length behind at least)
				const float steep = RearFoot * 0.0174533f, toeThick = 0.75f * kneel.shin;
				const float back = std::min(backLow[D], -(0.6f * (hipUp - kneel.kneeThick)));
				kneel.toe[0] = middle + side[D] * std::clamp(outBack[D] - toeThick, kneeOutD - 1.0f * M, kneeOutD + 1.0f * M); kneel.toe[1] = ahead + back + toeThick; kneel.toe[2] = toeThick;
				kneel.ankle[D][1] = kneel.toe[1] + std::cos(steep) * 0.8f * kneel.foot;
				kneel.ankle[D][0] = kneel.toe[0] + (kneel.knee[D][0] - kneel.toe[0]) * std::clamp((kneel.ankle[D][1] - kneel.toe[1]) / std::max(kneel.knee[D][1] - kneel.toe[1], 1e-3f), 0.0f, 1.0f);
				kneel.ankle[D][2] = kneel.toe[2] + std::sin(steep) * 0.8f * kneel.foot;
			}
		}
	}
	// 5. the other limbs, each smoothed along its length; an arm with bones is its bones
	for (size_t c = 0; c < chains.size(); ++c)
	{
		const std::vector<int> &chain = chains[c];
		const Uint8 part = sections[chain[0]].part;
		const int arm = part == VoxelUnitModel::LeftArm ? 0 : part == VoxelUnitModel::RightArm ? 1 : -1;
		if (arm >= 0 && arms[arm].any) { for (int k : chain) left[k] = 1; continue; }
		if (kneel.any && part == legsPart) { for (int k : chain) left[k] = 1; continue; }
		if (onPath[chain[0]]) continue;
		int from = 0;
		if (isLeg[c]) for (const Leg &leg : legs) if (leg.chain == (int)c) while (from < (int)chain.size() && chain[from] != leg.ankle) ++from;
		smoothRun(chain, from, (int)chain.size(), StdLimb * V, true, true);
		// (a leg goes straight down from its ankle to its foot)
		for (int i = 0; i < from; ++i)
		{
			Section &one = sections[chain[i]];
			const Section &ankle = sections[chain[from]];
			one.right = ankle.right; one.ahead = ankle.ahead; one.xx = ankle.xx; one.xy = ankle.xy; one.yy = ankle.yy;
		}
		// (a limb is round: at least LimbRound as thick one way as the other. A limb: long, and thin where it is cut
		// across; not a pair of ears or horns joined at their foot, nor an arm held out level, cut along its length:
		// wide flat pieces that would be made discs)
		for (int k : chain)
		{
			if ((int)chain.size() < (int)(LimbLong * V)) break;
			if (sections[k].xx + sections[k].yy > LimbThick * V * LimbThick * V) continue;
			Section &one = sections[k];
			const float mean = (one.xx + one.yy) * 0.5f, spread = std::sqrt((one.xx - one.yy) * (one.xx - one.yy) * 0.25f + one.xy * one.xy);
			const float least = LimbRound * LimbRound * (mean + spread);
			if (mean - spread >= least || spread < 1e-6f) continue;
			// (its thin axis grown to that: the same axes, the matrix moved towards a circle's)
			const float grown = (mean + spread + least) * 0.5f, apart = (mean + spread - least) * 0.5f, by = apart / spread;
			const float half = (one.xx - one.yy) * 0.5f * by, cross = one.xy * by;
			one.xx = grown + half; one.yy = grown - half; one.xy = cross;
		}
		capEnd(chain, true);
		capEnd(chain, false);
		// (a feminine figure's legs thinner, see step 4)
		if (Feminine && isLeg[c]) for (int k : chain) scaleOval(sections[k], FemLeg);
	}
	if (feet)
	{
		// (what was drawn of the feet goes: all of the legs' part under a foot's top, and beside the legs up to the ankles)
		const int ankles = std::min(sections[legs[0].ankle].up, sections[legs[1].ankle].up);
		for (size_t s = 0; s < sections.size(); ++s)
			if (sections[s].part == legsPart && (sections[s].up < footTop || (sections[s].up < ankles && !isLeg[chainOf[s]] && !onPath[s]))) left[s] = 1;
	}
	// 6. the body again: each section an oval (the trunk's a little square)
	std::vector<Uint8> made(GridCells, 0);
	auto fillSections = [&](Uint8 part) {
		for (size_t s = 0; s < sections.size(); ++s)
		{
			const Section &one = sections[s];
			if (one.part != part || left[s]) continue;
			if (one.ragged && !rounded[s])
			{
				for (int cell : one.cells) if (!made[cell]) made[cell] = part;
				continue;
			}
			const float mean = (one.xx + one.yy) * 0.5f, spread = std::sqrt((one.xx - one.yy) * (one.xx - one.yy) * 0.25f + one.xy * one.xy);
			const float half = std::sqrt(mean + spread), halfOther = std::sqrt(std::max(mean - spread, 0.0f));
			if (halfOther < 0.3f) continue;
			const float angle = 0.5f * std::atan2(2.0f * one.xy, one.xx - one.yy), ua = std::cos(angle), ub = std::sin(angle);
			const float power = onPath[s] && !rounded[s] ? TrunkSquare : 2.0f;
			const int reach = (int)std::ceil(half) + 1;
			for (int across = std::max(0, (int)std::floor(one.right) - reach); across <= std::min(GridAcross - 1, (int)std::ceil(one.right) + reach); ++across)
				for (int along = std::max(0, (int)std::floor(one.ahead) - reach); along <= std::min(GridAlong - 1, (int)std::ceil(one.ahead) + reach); ++along)
				{
					const float da = across - one.right, db = along - one.ahead;
					const float u = std::abs(da * ua + db * ub) / half, v = std::abs(-da * ub + db * ua) / halfOther;
					if (u > 1.0f || v > 1.0f || std::pow(u, power) + std::pow(v, power) > 1.0f) continue;
					Uint8 &cell = made[cellIndex(across, along, one.up)];
					if (!cell) cell = part;
				}
		}
	};
	fillSections(VoxelUnitModel::Torso);
	// (a feminine figure's bust, on the chest: see step 4)
	for (int side = 0; bustRadius > 0.0f && side < 2; ++side) fillBar(made, VoxelUnitModel::Torso, bust[side], bust[side], bustRadius, bustRadius);
	for (int arm = 0; arm < 2; ++arm)
	{
		const Uint8 part = arm ? VoxelUnitModel::RightArm : VoxelUnitModel::LeftArm;
		fillSections(part);
		if (!arms[arm].any) continue;
		const float upper = arms[arm].radius[0] * (Feminine ? FemLimb : 1.0f), lower = arms[arm].radius[1] * (Feminine ? FemLimb : 1.0f);
		// (its shoulder joined to the trunk: a bar in to the trunk's middle at that height)
		{
			const int layer = (int)std::floor((arms[arm].shoulder[2] - UpFrom) / Cell);
			for (int k : path)
			{
				if (sections[k].up != layer) continue;
				const float middle[3] = { AcrossFrom + (sections[k].right + 0.5f) * Cell, AlongFrom + (sections[k].ahead + 0.5f) * Cell, arms[arm].shoulder[2] };
				fillBar(made, part, arms[arm].shoulder, middle, upper, upper, false);
			}
		}
		fillBar(made, part, arms[arm].shoulder, arms[arm].shoulder, upper * 1.15f, upper * 1.15f, armsOver);
		fillBar(made, part, arms[arm].shoulder, arms[arm].elbow, upper * 1.05f, std::max(upper * 0.9f, lower), armsOver);
		fillBar(made, part, arms[arm].elbow, arms[arm].hand, std::max(upper * 0.9f, lower), lower * 0.9f, armsOver);
		fillBar(made, part, arms[arm].hand, arms[arm].hand, lower * 1.1f, lower * 1.1f, armsOver);
	}
	fillSections(VoxelUnitModel::Legs);
	// 7. the feet: each leg's, from its ankle along the floor the way its drawing has it, as long as a foot is
	std::vector<Uint8> painted;
	if ((int)Painted.size() == GridCells) painted = Painted;
	// (a foot on the floor under an ankle at footRight, footAhead (cells), thick there, its toe towards aimA, aimB)
	auto layFoot = [&](float footRight, float footAhead, float thick, float aimA, float aimB, float tall) {
		const float wide = std::max(1.15f * thick, FootWide * tall), heel = -std::max(1.1f * thick, 0.25f * FootLong * tall), high = footTop - 0.0f;
		const float toe = heel + FootLong * tall;
		const int reach = (int)std::ceil(toe + wide) + 1;
		for (int across = std::max(0, (int)footRight - reach); across <= std::min(GridAcross - 1, (int)footRight + reach); ++across)
			for (int along = std::max(0, (int)footAhead - reach); along <= std::min(GridAlong - 1, (int)footAhead + reach); ++along)
			{
				const float da = across - footRight, db = along - footAhead;
				const float u = da * aimA + db * aimB, v = -da * aimB + db * aimA;
				// (its sole: a bar with round ends from heel to toe)
				const float on = std::clamp(u, heel + wide, toe - wide), offU = u - on;
				if (offU * offU + v * v > wide * wide) continue;
				// (its top: the ankle's height over the heel, sloping to the toe's)
				const float slope = std::clamp(u / toe, 0.0f, 1.0f), top = high * (1.0f - slope * (1.0f - ToeHigh));
				for (int up = 0; up < footTop; ++up)
				{
					if (cellUp(up) < 0.0f) continue;
					const float layer = (cellUp(up) / Cell) / std::max(top - (-UpFrom / Cell), 1.0f);
					if (layer > 1.0f) continue;
					const float inside = (offU * offU + v * v) / (wide * wide);
					if (inside > 1.0f - 0.35f * layer * layer) continue; // (its upper edges rounded)
					const int cell = cellIndex(across, along, up);
					if (made[cell]) continue;
					made[cell] = legsPart;
					// (painted by its own drawing's pixel along the views' slant: read level, a shoe's toe took the shin's colour)
					if (!painted.empty())
					{
						for (int d : { Front, (Front + 4) % 8 })
						{
							float column, row, nearness;
							project(cellRight(across), cellAhead(along), cellUp(up), d, false, column, row, nearness);
							const Uint8 colour = legsDrawn.at(d, (int)std::floor(column), (int)std::floor(row));
							if (colour) { painted[cell] = colour; break; }
						}
					}
				}
			}
	};
	if (feet)
	{
		for (int l = 0; l < 2; ++l)
		{
			const Section &ankle = sections[legs[l].ankle], &other = sections[legs[1 - l].ankle];
			// (the leg goes straight down from its ankle to its foot's top, whatever was drawn between)
			{
				const float det = ankle.xx * ankle.yy - ankle.xy * ankle.xy;
				const int reachOval = (int)std::ceil(std::sqrt(std::max(ankle.xx, ankle.yy))) + 1;
				for (int up = footTop; up < ankle.up && det > 1e-6f; ++up)
					for (int across = std::max(0, (int)ankle.right - reachOval); across <= std::min(GridAcross - 1, (int)ankle.right + reachOval); ++across)
						for (int along = std::max(0, (int)ankle.ahead - reachOval); along <= std::min(GridAlong - 1, (int)ankle.ahead + reachOval); ++along)
						{
							const float da = across - ankle.right, db = along - ankle.ahead;
							if (ankle.yy * da * da - 2.0f * ankle.xy * da * db + ankle.xx * db * db > det) continue;
							Uint8 &cell = made[cellIndex(across, along, up)];
							if (!cell) cell = legsPart;
						}
			}
			const float tall = length > 0 ? sections[path.back()].up + 1 - (-UpFrom / Cell) : 22.0f * V; // (the body's height, cells)
			const float thick = sectionRadius(ankle);
			// (what was drawn of it: the part's cells under the ankle's height that are nearer this ankle than the other)
			float sumA = 0.0f, sumB = 0.0f;
			int many = 0;
			std::vector<std::pair<float, float>> drawn;
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
					for (int up = 0; up < ankle.up; ++up)
					{
						if (owner[cellIndex(across, along, up)] != legsPart) continue;
						const float da = across - ankle.right, db = along - ankle.ahead, oa = across - other.right, ob = along - other.ahead;
						if (da * da + db * db > oa * oa + ob * ob) continue;
						sumA += da; sumB += db; ++many;
						drawn.push_back({ da, db });
					}
			float aimA = 0.0f, aimB = 1.0f;
			if (many > 0 && std::sqrt(sumA * sumA + sumB * sumB) / many >= 0.35f * thick && sumB > 0.0f)
			{
				// (toes out at most SplayMost from straight ahead, and never in)
				const float outward = ankle.right >= other.right ? 1.0f : -1.0f;
				float turn = std::atan2(sumA * outward, sumB);
				turn = std::clamp(turn, 0.0f, SplayMost * 0.0174533f);
				aimA = std::sin(turn) * outward; aimB = std::cos(turn);
			}
			layFoot(ankle.right, ankle.ahead, thick, aimA, aimB, tall);
		}
	}
	// 7b. a kneeling body's legs, from their bones: the hips, a thigh and a shin a side, round, the knees a little
	// thicker; the foot ahead as a standing body's, the foot behind on its toes
	if (kneel.any)
	{
		const int U = kneel.raised, D = 1 - U;
		const float thigh = kneel.thigh, knee = kneel.kneeThick, shin = kneel.shin;
		fillBar(made, legsPart, kneel.hip[0], kneel.hip[1], 1.05f * thigh, 1.05f * thigh);
		// (joined to the trunk's foot, whatever is drawn between)
		{
			const Section &foot = sections[path[0]];
			const float from[3] = { 0.5f * (kneel.hip[0][0] + kneel.hip[1][0]), kneel.hip[0][1], kneel.hip[0][2] };
			const float to[3] = { AcrossFrom + (foot.right + 0.5f) * Cell, AlongFrom + (foot.ahead + 0.5f) * Cell, cellUp(foot.up) };
			if (to[2] > from[2]) fillBar(made, legsPart, from, to, thigh, thigh);
		}
		for (int h = 0; h < 2; ++h)
		{
			fillBar(made, legsPart, kneel.hip[h], kneel.knee[h], thigh, knee);
			fillBar(made, legsPart, kneel.knee[h], kneel.knee[h], 1.05f * knee, 1.05f * knee);
			fillBar(made, legsPart, kneel.knee[h], kneel.ankle[h], 0.95f * knee, shin);
		}
		// (the foot behind: painted as the foot ahead is, by its own drawing's pixel along the views' slant, the back
		// drawing's first: thrown straight through, a boot behind the body took the trousers' colour)
		{
			const Uint8 mark = 0xFE;
			fillBar(made, mark, kneel.ankle[D], kneel.toe, shin, 0.75f * shin);
			const int reach = (int)std::ceil(shin / Cell) + 1;
			auto cellOf = [&](float value, float from) { return (int)std::floor((value - from) / Cell); };
			for (int across = std::max(0, cellOf(std::min(kneel.ankle[D][0], kneel.toe[0]), AcrossFrom) - reach); across <= std::min(GridAcross - 1, cellOf(std::max(kneel.ankle[D][0], kneel.toe[0]), AcrossFrom) + reach); ++across)
				for (int along = std::max(0, cellOf(std::min(kneel.ankle[D][1], kneel.toe[1]), AlongFrom) - reach); along <= std::min(GridAlong - 1, cellOf(std::max(kneel.ankle[D][1], kneel.toe[1]), AlongFrom) + reach); ++along)
					for (int up = std::max(0, cellOf(std::min(kneel.ankle[D][2], kneel.toe[2]), UpFrom) - reach); up <= std::min(GridUp - 1, cellOf(std::max(kneel.ankle[D][2], kneel.toe[2]), UpFrom) + reach); ++up)
					{
						const int cell = cellIndex(across, along, up);
						if (made[cell] != mark) continue;
						made[cell] = legsPart;
						for (int d : { (Front + 4) % 8, Front })
						{
							if (painted.empty()) break;
							float column, row, nearness;
							project(cellRight(across), cellAhead(along), cellUp(up), d, false, column, row, nearness);
							const Uint8 colour = legsDrawn.at(d, (int)std::floor(column), (int)std::floor(row));
							if (colour) { painted[cell] = colour; break; }
						}
					}
		}
		// (the foot ahead: turned out as its leg is from the hip, SplayMost at most)
		const float outward = U ? 1.0f : -1.0f;
		const float turn = std::clamp(std::atan2((kneel.ankle[U][0] - kneel.hip[U][0]) * outward, std::max(kneel.ankle[U][1] - kneel.hip[U][1], 1e-3f)), 0.0f, SplayMost * 0.0174533f);
		layFoot((kneel.ankle[U][0] - AcrossFrom) / Cell - 0.5f, (kneel.ankle[U][1] - AlongFrom) / Cell - 0.5f, shin / Cell, std::sin(turn) * outward, std::cos(turn), kneel.foot / FootLong / Cell);
	}
	// (what stands apart from the body now goes: a tuft, the tip of a shoe that was)
	{
		std::vector<int> piece(GridCells, -1), sizes, stack;
		for (int start = 0; start < GridCells; ++start)
		{
			if (!made[start] || piece[start] >= 0) continue;
			const int label = (int)sizes.size();
			sizes.push_back(0);
			piece[start] = label;
			stack.push_back(start);
			while (!stack.empty())
			{
				const int cell = stack.back();
				stack.pop_back();
				++sizes[label];
				const int up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
				for (int a = std::max(0, across - 1); a <= std::min(GridAcross - 1, across + 1); ++a)
					for (int b = std::max(0, along - 1); b <= std::min(GridAlong - 1, along + 1); ++b)
						for (int c = std::max(0, up - 1); c <= std::min(GridUp - 1, up + 1); ++c)
						{
							const int other = cellIndex(a, b, c);
							if (made[other] && piece[other] < 0) { piece[other] = label; stack.push_back(other); }
						}
			}
		}
		if (sizes.size() > 1)
		{
			const int biggest = (int)(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
			for (int cell = 0; cell < GridCells; ++cell) if (made[cell] && piece[cell] != biggest) made[cell] = 0;
		}
	}
	// (a cell that wasn't there before, beside one painted by a pixel of its own: by that pixel too)
	if (!painted.empty())
	{
		for (int across = 2; across < GridAcross - 2; ++across)
			for (int along = 2; along < GridAlong - 2; ++along)
				for (int up = 2; up < GridUp - 2; ++up)
				{
					const int cell = cellIndex(across, along, up);
					if (!made[cell] || owner[cell] || painted[cell]) continue;
					int nearest = 99;
					for (int da = -2; da <= 2; ++da)
						for (int db = -2; db <= 2; ++db)
							for (int dc = -2; dc <= 2; ++dc)
							{
								const int beside = cellIndex(across + da, along + db, up + dc);
								const int far = da * da + db * db + dc * dc;
								if (Painted[beside] && owner[beside] && far < nearest) { nearest = far; painted[cell] = Painted[beside]; }
							}
				}
		Painted.swap(painted);
	}
	owner.swap(made);
}

/// The pits of a body cut from eight drawings are filled (the owner, of XPiratez's Baron of Hell: its "outline is still
/// ragged"; and "No thin slits should be present ever!"). Where hand drawn frames differ by a pixel the cut leaves
/// its skin pocked: single cells out, a cell deep, and grooves a cell wide. An empty cell with PitSides or more of its
/// six sides against the body is one of it, of the part beside it; twice over, so a groove two cells deep goes too.
const int PitSides = 5;
void fillPits(std::vector<Uint8> &owner)
{
	static const int Beside[6][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };
	for (int pass = 0; pass < 2; ++pass)
	{
		std::vector<std::pair<int, Uint8>> gained;
		for (int across = 1; across < GridAcross - 1; ++across)
			for (int along = 1; along < GridAlong - 1; ++along)
				for (int up = 1; up < GridUp - 1; ++up)
				{
					if (owner[cellIndex(across, along, up)] || cellUp(up) < 0.0f) continue;
					int sides = 0;
					Uint8 code = 0;
					for (const int *step : Beside)
					{
						const Uint8 beside = owner[cellIndex(across + step[0], along + step[1], up + step[2])];
						if (beside) { ++sides; code = beside; }
					}
					if (sides >= PitSides) gained.push_back({ cellIndex(across, along, up), code });
				}
		if (gained.empty()) break;
		for (const std::pair<int, Uint8> &cell : gained) owner[cell.first] = cell.second;
	}
}

/// A foot goes on along the floor as its side drawing has it (the owner, of creatures drawn on one frame, whose "feet
/// end a little high": "Make better"; a player, GitHub issue #211: units "seem to lack say, toes pushing out from
/// feet"). A body on one frame is made row by row from its front drawing (see limb), each slice as deep as the side
/// drawing's row there: but a row is read as a height, and a side drawing has its near foot lower than that, by the
/// views' slant, and a shoe's length in rows the front has for the ankle. So a civilian's legs ended as posts.
/// Each place across the body with cells in the lowest FeetZone, a leg's, takes the side drawing that has it near,
/// the right side's for the body's right. From the pixels its own lowest cells land on there, the drawn pixels joined
/// to them within FootReach, no higher than the zone, are its foot: each that nothing of the body lands on gets cells
/// at that place across, as far along the body and as high as it shows there; one drawn up to FootUnder under the
/// floor lies on it, one further under is another foot's. (With twice the zone and the reach and no such limit a
/// civilian stood on plates twice as long as its shoes: both feet of the drawing for each leg.)
/// Posed arms (see makeModel): what an arm's drawings make of it stays within this of its bones' skin: PosedShoulder
/// at the shoulder, less along the arm, PosedHand at the hand.
const float PosedShoulder = 2.0f * VOXELSCALE, PosedHand = 0.25f * VOXELSCALE;
/// A smooth back (the unit table's "back: smooth") has no hollow across it this high or lower (see makeModel).
const float BackSlot = 4.0f * VOXELSCALE;
/// A posed arm whose hand is on an item and whose drawing ends this much lower than that hand holds the item up: the
/// drawing's lower end is its elbow (the unit table's "arms: elbow", see makeModel).
const float PosedElbowUnder = 2.0f * VOXELSCALE;
/// A reaching arm (the unit table's "arms: reach", see makeModel): its hand at least this far under its shoulder, and its
/// elbow this far under its hand, voxels.
const float ReachUnder = 2.0f * VOXELSCALE, ReachElbowLower = 0.5f * VOXELSCALE;
const float FeetZone = 2.0f * VOXELSCALE, FootUnder = 1.0f * VOXELSCALE;
const int FootReach = (int)(2.5f * VOXELSCALE * PixelsAcross);
void continueFeet(const PartFrames &part, Uint8 code, std::vector<Uint8> &owner)
{
	// (Only a body that stands on legs: two stretches or more across it near the floor. One that stands on all its
	// breadth, a Silacoid, a robe, has no feet to find, and gained a rim all round.)
	int legs = 0;
	for (int across = 0, before = 0; across < GridAcross; ++across)
	{
		int low = 0;
		for (int along = 0; along < GridAlong && !low; ++along)
			for (int up = 0; up < GridUp && cellUp(up) < FeetZone && !low; ++up) low = owner[cellIndex(across, along, up)] != 0;
		legs += low && !before;
		before = low;
	}
	if (legs < 2) return;
	const int pixels = FrameSize * FrameSize;
	// where the body lands on each side drawing (0 the right side's, 1 the left's)
	static const int Sides[2] = { RightSide, LeftSide };
	std::vector<Uint8> landed[2];
	auto pixelOf = [&](int side, int across, int along, int up) -> int
	{
		float column, row, nearness;
		project(cellRight(across), cellAhead(along), cellUp(up), Sides[side], false, column, row, nearness);
		const int c = (int)std::floor(column), r = (int)std::floor(row);
		return c < 0 || r < 0 || c >= FrameSize || r >= FrameSize ? -1 : r * FrameSize + c;
	};
	for (int side = 0; side < 2; ++side)
	{
		landed[side].assign(pixels, 0);
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
				for (int up = 0; up < GridUp; ++up)
				{
					if (!owner[cellIndex(across, along, up)]) continue;
					const int at = pixelOf(side, across, along, up);
					if (at >= 0) landed[side][at] = 1;
				}
	}
	std::vector<std::pair<int, Uint8>> gained; // (found for every place across first: a foot is its own leg's, not its neighbour's new cells'; each with its pixel's colour)
	std::vector<int> reach(pixels), queue;
	for (int across = 0; across < GridAcross; ++across)
	{
		// (the side drawing that has this place across near, and which way along the body its columns run)
		const int side = cellRight(across) >= 0.0f ? 0 : 1;
		const float towards = side == 0 ? 1.0f : -1.0f;
		std::fill(reach.begin(), reach.end(), -1);
		queue.clear();
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp && cellUp(up) < FeetZone; ++up)
			{
				if (!owner[cellIndex(across, along, up)]) continue;
				const int at = pixelOf(side, across, along, up);
				if (at < 0 || reach[at] >= 0 || !part.frame[Sides[side]][at]) continue;
				reach[at] = 0;
				queue.push_back(at);
			}
		if (queue.empty()) continue;
		const float slant = towards * 0.70710678f * cellRight(across);
		const int topRow = (int)std::floor(FloorY - FeetZone + slant);
		for (size_t i = 0; i < queue.size(); ++i)
		{
			const int at = queue[i], c = at % FrameSize, r = at / FrameSize;
			if (reach[at] >= FootReach) continue;
			static const int Beside[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
			for (const int *step : Beside)
			{
				const int nc = c + step[0], nr = r + step[1];
				if (nc < 0 || nr < topRow || nc >= FrameSize || nr >= FrameSize || reach[nr * FrameSize + nc] >= 0 || !part.frame[Sides[side]][nr * FrameSize + nc]) continue;
				reach[nr * FrameSize + nc] = reach[at] + 1;
				queue.push_back(nr * FrameSize + nc);
			}
		}
		for (const int at : queue)
		{
			if (landed[side][at]) continue;
			const int c = at % FrameSize, r = at / FrameSize;
			const float ahead = towards * (c + 0.5f - FloorX) / PixelsAcross;
			if (FloorY - (r + 0.5f) + slant < -FootUnder) continue;
			const float height = std::max(FloorY - (r + 0.5f) + slant, Cell * 0.5f);
			if (height >= FeetZone) continue;
			for (int along = 0; along < GridAlong; ++along)
			{
				if (std::abs(cellAhead(along) - ahead) > 0.5f / PixelsAcross + Cell * 0.5f) continue;
				for (int up = 0; up < GridUp; ++up)
				{
					if (cellUp(up) < 0.0f || std::abs(cellUp(up) - height) > 0.5f + Cell * 0.5f) continue;
					if (!owner[cellIndex(across, along, up)]) gained.push_back({ cellIndex(across, along, up), part.frame[Sides[side]][at] });
				}
			}
		}
	}
	for (const std::pair<int, Uint8> &cell : gained)
	{
		owner[cell.first] = code;
		if ((int)Painted.size() == GridCells) Painted[cell.first] = cell.second;
	}
}

/// A turret's shape (a big unit that can't move, mounted on a vehicle: see makeModel), made a plain block. Its 8 frames are all
/// drawn from the same height above it, so what they leave of it (see carve) carries a cone on its roof and one under
/// its belly, each as high as a third of its width: a flat turret came out a spinning top. Its slab is what's between
/// the lowest level its roof can be cut to and the highest its belly can, with every frame's drawn pixels still having
/// a cell behind them (but LevelLoss of a frame's pixels: hand drawn frames don't quite agree, and a rim's last pixels
/// don't hold a roof up). The body is then its outline from straight above, as thick as the slab, its edges cut at a
/// slant, with its barrels (what of the outline is thinner than BarrelHalf each way) lying on it: rough, but a hull
/// (the owner: "just a rhomboid shape with a cannon laying flat on surface ... a rough but ok looking object").
constexpr float LevelLoss = 0.02f, HullThin = 0.3f, HullBevel = 0.3f, BarrelHalf = 2.5f * VOXELSCALE;
void levelOff(const PartFrames &part, std::vector<Uint8> &cells)
{
	const int pixels = FrameSize * FrameSize;
	int cuts[2] = { GridUp - 1, 0 }; // (the slab's top and bottom levels)
	for (int pass = 0; pass < 2; ++pass) // (the roof, then the belly of what is under it)
	{
		// the lowest (for the belly: the highest) cell behind each pixel of each frame
		std::vector<int> ends[8];
		for (int d = 0; d < 8; ++d) ends[d].assign(pixels, -1);
		for (int across = 0; across < GridAcross; ++across)
		{
			for (int along = 0; along < GridAlong; ++along)
			{
				float column[8], rowFloor[8];
				for (int d = 0; d < 8; ++d)
				{
					float nearness;
					project(cellRight(across), cellAhead(along), 0.0f, d, false, column[d], rowFloor[d], nearness);
				}
				for (int up = 0; up <= cuts[0]; ++up)
				{
					if (!cells[cellIndex(across, along, up)]) continue;
					for (int d = 0; d < 8; ++d)
					{
						const int x = (int)std::floor(column[d]), y = (int)std::floor(rowFloor[d] - cellUp(up));
						if (x < 0 || y < 0 || x >= FrameSize || y >= FrameSize || !part.frame[d][y * FrameSize + x]) continue;
						int &end = ends[d][y * FrameSize + x];
						if (end < 0 || (pass == 0 ? up < end : up > end)) end = up;
					}
				}
			}
		}
		// the pixels that cutting each level away would bare, frame by frame, and the cut as far as they allow
		std::vector<int> bare[8];
		int allowed[8], lost[8] = {};
		for (int d = 0; d < 8; ++d)
		{
			bare[d].assign(GridUp, 0);
			int covered = 0;
			for (int end : ends[d]) if (end >= 0) { ++bare[d][end]; ++covered; }
			allowed[d] = pass == 0 ? (int)(covered * LevelLoss) : 0; // (the belly strictly: a hull stands on what is under it)
		}
		const int step = pass == 0 ? -1 : 1;
		for (int &cut = cuts[pass]; cut != cuts[1 - pass]; cut += step)
		{
			bool fits = true;
			for (int d = 0; d < 8 && fits; ++d) fits = lost[d] + bare[d][cut] <= allowed[d];
			if (!fits) break;
			for (int d = 0; d < 8; ++d) lost[d] += bare[d][cut];
		}
	}
	// The block: the outline seen from straight above (the columns filled through most of the slab), as thick as the slab
	// and no thinner than HullThin of the outline's width (a disc's slab is one cell: its drawings are a flat ellipse).
	const int plan = GridAcross * GridAlong;
	std::vector<Uint8> outline(plan, 0);
	int first[2] = { GridAcross, GridAlong }, last[2] = { -1, -1 };
	for (int across = 0; across < GridAcross; ++across)
	{
		for (int along = 0; along < GridAlong; ++along)
		{
			int filled = 0;
			for (int up = cuts[1]; up <= cuts[0]; ++up) filled += cells[cellIndex(across, along, up)] != 0;
			if (filled * 2 <= cuts[0] - cuts[1]) continue;
			outline[across * GridAlong + along] = 1;
			first[0] = std::min(first[0], across); last[0] = std::max(last[0], across);
			first[1] = std::min(first[1], along); last[1] = std::max(last[1], along);
		}
	}
	if (last[0] < 0) return;
	// how far inside the outline each column is, in cells (by steps to the four sides)
	auto inside = [&](const std::vector<Uint8> &shape) {
		std::vector<int> depth(plan, 0);
		for (int pass = 0; pass < 2; ++pass)
		{
			for (int n = 0; n < plan; ++n)
			{
				const int i = pass == 0 ? n : plan - 1 - n, across = i / GridAlong, along = i % GridAlong;
				if (!shape[i]) continue;
				const int back = pass == 0 ? -1 : 1;
				const int one = across + back >= 0 && across + back < GridAcross ? depth[i + back * GridAlong] : 0;
				const int other = along + back >= 0 && along + back < GridAlong ? depth[i + back] : 0;
				depth[i] = pass == 0 ? std::min(one, other) + 1 : std::min(depth[i], std::min(one, other) + 1);
			}
		}
		return depth;
	};
	// the body: the outline without what is thinner than a barrel (worn away BarrelHalf deep, grown back); the rest, its
	// barrels, lying on it as thick as they are wide
	const std::vector<int> depth = inside(outline);
	const int wear = (int)std::lround(BarrelHalf / Cell);
	std::vector<Uint8> body(plan, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
		{
			if (depth[across * GridAlong + along] <= wear) continue;
			for (int a = std::max(0, across - wear); a <= std::min(GridAcross - 1, across + wear); ++a)
				for (int b = std::max(0, along - wear + std::abs(a - across)); b <= std::min(GridAlong - 1, along + wear - std::abs(a - across)); ++b)
					if (outline[a * GridAlong + b]) body[a * GridAlong + b] = 1;
		}
	bool any = false;
	for (Uint8 cell : body) any = any || cell;
	if (!any) body = outline; // (all of it thin: the block is the outline)
	const std::vector<int> bodyDepth = inside(body);
	const int width = std::min(last[0] - first[0], last[1] - first[1]) + 1;
	int bottom = cuts[1], top = cuts[0];
	while (top - bottom + 1 < (int)(width * HullThin) && (top < GridUp - 1 || bottom > 0))
	{
		if (top < GridUp - 1) ++top; // (upwards: it stands where it stood)
		else --bottom;
	}
	// (its upper edge cut at a slant, HullBevel of its thickness deep: a block with the look of a hull, flat underneath)
	const int thick = top - bottom + 1, bevel = (int)(thick * HullBevel), middle = (top + bottom) / 2;
	int barrel = 0;
	for (int i = 0; i < plan; ++i) if (outline[i] && !body[i]) barrel = std::max(barrel, depth[i]);
	barrel = std::min(barrel, thick / 2);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
		{
			const int i = across * GridAlong + along;
			for (int up = 0; up < GridUp; ++up)
			{
				bool keep = false;
				if (body[i]) keep = up >= bottom && up <= top && bodyDepth[i] > bevel - (top - up);
				else if (outline[i]) keep = std::abs(up - middle) < barrel;
				cells[cellIndex(across, along, up)] = keep;
			}
		}
}

/// A tank's hull cut flat (see makeModel): its 8 drawings are all made from the same height above it, so what they
/// leave of a flat hull (see carve) is two cones, one on its deck and one under its belly: "a dopey pyramid". Each is
/// cut off at the level where the hull is HullDeck of its widest, level by level from there: a deck for the turret to
/// stand on, sloping sides below it.
constexpr float HullDeck = 0.5f;
/// A tank's turret is read TurretSlack voxels lower than its front and side drawings' top rows; its barrel is where its
/// side drawing runs out ahead no higher than BarrelThin of the turret's tallest column (see makeModel).
constexpr float TurretSlack = 1.0f * VOXELSCALE, BarrelThin = 0.5f;
void flattenHull(std::vector<Uint8> &cells)
{
	std::vector<int> area(GridUp, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up) area[up] += cells[cellIndex(across, along, up)] != 0;
	const int widest = (int)(std::max_element(area.begin(), area.end()) - area.begin());
	if (area[widest] == 0) return;
	int deck = widest, belly = widest;
	while (deck + 1 < GridUp && area[deck + 1] >= area[widest] * HullDeck) ++deck;
	while (belly > 0 && area[belly - 1] >= area[widest] * HullDeck) --belly;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up) if (up > deck || up < belly) cells[cellIndex(across, along, up)] = 0;
}

/// A body pressed flatter (the unit table's "flat:" and "flatUnder:", for the units it names; a player, GitHub issue
/// #226, of the Cyberdisc and TFTD's Hallucinoid: "discs to be more 'disk' shaped", "tops being slightly flatter"). A
/// body whose drawings are all made from the same height above it carries, as the cut leaves it (see carve), a cone
/// on its top and one under it, each as high as a third of its width: a saucer came out a spinning top. What stands
/// above its widest level is pressed to `top` of its height, what hangs under it to `under` (1: as it is), and
/// rounded off: a level takes the place of one further out, further the nearer the tip (a cone pressed to half or
/// less becomes a dome; pressed less, its point is blunted). Only ever down towards the widest level, never out: all
/// of it stays within what the drawings show. The widest level: where the body has the most cells, and the levels
/// beside it within WidestBand of that (a disc's rim).
constexpr float WidestBand = 0.97f;
int pressFlat(std::vector<Uint8> &cells, float top, float under)
{
	std::vector<int> area(GridUp, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up) area[up] += cells[cellIndex(across, along, up)] != 0;
	const int widest = (int)(std::max_element(area.begin(), area.end()) - area.begin());
	if (area[widest] == 0) return -1;
	int high = widest, low = widest, topmost = widest, lowest = widest;
	while (high + 1 < GridUp && area[high + 1] >= area[widest] * WidestBand) ++high;
	while (low > 0 && area[low - 1] >= area[widest] * WidestBand) --low;
	for (int up = 0; up < GridUp; ++up) if (area[up] > 0) { topmost = std::max(topmost, up); lowest = std::min(lowest, up); }
	const bool painted = (int)Painted.size() == GridCells;
	// (the level that takes the place of the one `offset` out from the widest, of `tall` levels pressed to `share`)
	auto source = [](int offset, int tall, float share) {
		const float pressed = (offset - 0.5f) / tall, round = std::min(1.0f, 1.0f / share - 1.0f);
		const float from = round > 1e-3f ? ((1.0f + round) - std::sqrt(std::max(0.0f, (1.0f + round) * (1.0f + round) - 4.0f * round * pressed / share))) / (2.0f * round) : pressed / share;
		return std::clamp((int)std::lround(from * tall + 0.5f), offset, tall);
	};
	auto press = [&](int from, int tall, int step, float share) {
		if (share >= 0.995f || tall < 2) return;
		const int kept = std::max(1, (int)std::lround(tall * share));
		for (int offset = 1; offset <= tall; ++offset)
		{
			const int taken = offset <= kept ? source(offset, tall, share) : 0;
			if (taken == offset) continue;
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
				{
					const int cell = cellIndex(across, along, from + step * offset);
					cells[cell] = taken ? cells[cellIndex(across, along, from + step * taken)] : 0;
					if (painted) Painted[cell] = taken ? Painted[cellIndex(across, along, from + step * taken)] : 0;
				}
		}
	};
	press(high, topmost - high, 1, top);
	press(low, low - lowest, -1, under);
	return widest;
}

/// A saucer the drawings leave a spinning top (see pressFlat), found by its shape for every unit two tiles by two that
/// flies and isn't pressed by the unit table (a player, GitHub issue #291: Final Mod Pack's Obliterators and XPiratez's
/// Hanabu "need their top and bottom rounded a little, like discs. Preferably, make it a body check in algorithms so it
/// finds any other similar cases in other mods"): drawn alike from every side (see drawnAlike: SaucerAlike at least; the
/// Obliterator 0.996, a hover tank 0.81, a hoverbike with its rider 0.32), its widest level round (its cells SaucerRoundLeast to SaucerRoundMost
/// of the box round them: a disc's pi/4, an octagon's 0.83, a box's all), and the part above it, or under it, at least
/// SaucerTall of its width high, narrowing as a cone does (at half that part's height under SaucerConeMid of the widest
/// level's cells: a cone keeps a quarter there, a dome three quarters). That part is pressed as the Cyberdisc's is by
/// name: above to SaucerTop, under to SaucerUnder.
constexpr float SaucerAlike = 0.9f, SaucerRoundLeast = 0.68f, SaucerRoundMost = 0.88f, SaucerTall = 0.2f, SaucerConeMid = 0.5f, SaucerTop = 0.5f, SaucerUnder = 0.6f;
/// How alike a unit's eight drawings are, all its parts together: row by row, the narrowest of the eight against the
/// widest, over all the rows (1: the same from every side, as a saucer, round, is drawn).
float drawnAlike(const PartFrames parts[PartCount])
{
	long long narrowest = 0, widest = 0;
	for (int row = 0; row < FrameSize; ++row)
	{
		int least = FrameSize, most = 0;
		for (int direction = 0; direction < 8; ++direction)
		{
			int width = 0;
			for (int column = 0; column < FrameSize; ++column)
			{
				bool drawn = false;
				for (int p = 0; p < PartCount && !drawn; ++p) drawn = parts[p].any && parts[p].at(direction, column, row);
				width += drawn;
			}
			least = std::min(least, width);
			most = std::max(most, width);
		}
		narrowest += least;
		widest += most;
	}
	return widest > 0 ? (float)narrowest / widest : 0.0f;
}
void saucerCones(const std::vector<Uint8> &cells, float &top, float &under)
{
	std::vector<int> area(GridUp, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up) area[up] += cells[cellIndex(across, along, up)] != 0;
	const int widest = (int)(std::max_element(area.begin(), area.end()) - area.begin());
	if (area[widest] == 0) return;
	int high = widest, low = widest, topmost = widest, lowest = widest;
	while (high + 1 < GridUp && area[high + 1] >= area[widest] * WidestBand) ++high;
	while (low > 0 && area[low - 1] >= area[widest] * WidestBand) --low;
	for (int up = 0; up < GridUp; ++up) if (area[up] > 0) { topmost = std::max(topmost, up); lowest = std::min(lowest, up); }
	int left = GridAcross, right = -1, back = GridAlong, front = -1;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
		{
			if (!cells[cellIndex(across, along, widest)]) continue;
			left = std::min(left, across); right = std::max(right, across);
			back = std::min(back, along); front = std::max(front, along);
		}
	const float box = (float)(right - left + 1) * (front - back + 1), width = (float)std::max(right - left + 1, front - back + 1);
	const float round = area[widest] / box;
	if (round < SaucerRoundLeast || round > SaucerRoundMost) return;
	if (topmost - high >= SaucerTall * width && area[high + (topmost - high) / 2] < SaucerConeMid * area[widest]) top = std::min(top, SaucerTop);
	if (low - lowest >= SaucerTall * width && area[low - (low - lowest) / 2] < SaucerConeMid * area[widest]) under = std::min(under, SaucerUnder);
}

/// A long body (a beast on four legs: a dog, a cat, a rat, a pig) is one a mod's rules name a beast (the unit table,
/// see Routine), and no other: a unit that isn't named there is made as ever (the owner: a fix for one kind of unit
/// mustn't "break other voxel units that are good allready like sectoid, snakeman, mutton"). A named one whose side
/// drawing isn't LongNamed times as long as its frontal drawing is wide is left as it was all the same: it doesn't
/// stand as a beast does. (XPiratez's and The X-Com Files' animals are 1.9 to 4 times as long as wide, their
/// scorpions and beetles 1.55; a unit standing upright under 1.4.) Its legs are the rows of its side drawing below its belly:
/// from the ground up, the rows drawn for less than LegsShare of its longest row; and the belly's lowest rows between
/// them (BellyRise, BellyMost: see profile).
constexpr float LongNamed = 1.2f, LegsShare = 0.6f, BellyRise = 0.35f, BellyMost = 0.35f;

/// A frame's drawing: its first and last columns and rows; false if nothing is drawn.
bool drawnBox(const PartFrames &part, int direction, int &left, int &right, int &top, int &bottom)
{
	left = top = FrameSize; right = bottom = -1;
	for (int row = 0; row < FrameSize; ++row)
		for (int column = 0; column < FrameSize; ++column)
		{
			if (!part.at(direction, column, row)) continue;
			left = std::min(left, column); right = std::max(right, column);
			top = std::min(top, row); bottom = std::max(bottom, row);
		}
	return right >= 0;
}

/// Whether a body drawn on one frame stands upright: its front drawing taller above the floor's row than the body is
/// broad there (see makeModel: such a body's drawings are read level as well).
bool upright(const PartFrames &part)
{
	int left, right, top, bottom;
	if (!drawnBox(part, Front, left, right, top, bottom)) return false;
	return (float)(FloorY - top) > (float)(right - left + 1) / PixelsAcross;
}

/// How much of the top of a body's front drawing, its highest HeadRows, its cells show, seen level (see makeModel).
const int HeadRows = 5 * VOXELSCALE;
const float HeadKept = 0.75f;
float topShown(const PartFrames &part, const std::vector<Uint8> &cells)
{
	int left, right, top, bottom;
	if (!drawnBox(part, Front, left, right, top, bottom)) return 1.0f;
	std::vector<Uint8> landed((size_t)FrameSize * FrameSize, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
		{
			float column, rowFloor, nearness;
			project(cellRight(across), cellAhead(along), 0.0f, Front, true, column, rowFloor, nearness);
			const int c = (int)std::floor(column);
			if (c < 0 || c >= FrameSize) continue;
			for (int up = 0; up < GridUp; ++up)
			{
				const int r = (int)std::floor(rowFloor - cellUp(up));
				if (r >= top && r < top + HeadRows && r < FrameSize && cells[cellIndex(across, along, up)]) landed[(size_t)r * FrameSize + c] = 1;
			}
		}
	int drawn = 0, shown = 0;
	for (int row = top; row < std::min(top + HeadRows, FrameSize); ++row)
		for (int column = left; column <= right; ++column)
		{
			if (!part.at(Front, column, row)) continue;
			++drawn;
			shown += landed[(size_t)row * FrameSize + column];
		}
	return drawn ? (float)shown / drawn : 1.0f;
}

/// Whether a body drawn on one frame, named a beast by a mod's rules, is a long one (see LongNamed).
bool longBody(const PartFrames &part)
{
	int left, right, top, bottom, frontLeft, frontRight, frontTop, frontBottom;
	if (!drawnBox(part, RightSide, left, right, top, bottom) || !drawnBox(part, Front, frontLeft, frontRight, frontTop, frontBottom)) return false;
	return (float)(right - left + 1) >= LongNamed * (float)(frontRight - frontLeft + 1);
}

/// A long body's shape (see longBody): its right side's drawing, given width. Every cell whose place along the body
/// and height that drawing has, read level at the body's middle (a side frame's rows are heights there: they shift
/// with the place across only), as far across as the body is there (below). Read as a body standing upright is, row
/// by row from the front (see limb), its frontal drawing's rows took the far end of it for its top: each pair of legs
/// came out one block, the gap under the belly filled, the feet cut off (a player, GitHub issue #191: attack dogs
/// "look like extremely adorable capybaras with stumpy legs"). And cut to width by the other seven drawings (see
/// carve) it lost what they don't agree on, which for a thing drawn by hand in eight poses is its every thin end: a
/// dog its snout and tail, a Chupacabra its legs, a cobra all but a coil (a player, GitHub issue #211).
/// Its breadth: round. The side drawing's stretch through a pixel, up and down or along the body, whichever is the
/// shorter, is a round thing's thickness there: a trunk is a barrel lying, a neck or a tail a round bar. A thick part
/// of an animal (Legged: one a mod's rules name a beast) is as broad as its frontal drawings have it at that height,
/// see LongReading; a thin part of its front half the front drawing has in two stretches, its ears, stands on both.
/// Its legs (an animal's only) are the rows below its belly (see LegsShare). The belly is drawn lower than it is: the
/// drawings look down on the body, so its near side's lower edge stands BellyRise of its width below its middle's.
/// That much of the belly is taken off between the legs, and the legs go up to there: "long canine like legs", at
/// the body's own height. LegsTop is set to where the legs end. Each leg is a bar where the frontal drawing has it
/// (the front's for the front pair, the back's for the hind pair), on its own side.

/// How a long body's frontal drawings, its front's and its back's, lie on it (see profile): they show its breadth at
/// each height, and its face. A row of one is a height, and lower the further along the body towards that end, Slant
/// rows a unit: none where the drawing is as tall as the side's (a dog drawn head on, its head above its chest), up
/// to the views' own slant where it is taller by the body's length seen from above (a rat, its back rising behind its
/// head). Middle is each drawing's own middle column (they are drawn a pixel off the frame's).
struct LongReading
{
	bool slender = false;
	std::vector<Uint8> legMask; // Projected side pixels that actually belong to a leg.
	float slant = 0.0f, middle[2] = { (float)FloorX, (float)FloorX };
	float length = 1.0f; // (how long the body is, of its side drawing's length: see longShape)
	bool drawn[2] = { false, false };
	/// The row of an end's drawing (0 the front's, 1 the back's) a height at a place along the body is drawn on.
	int row(int end, float ahead, float up) const { return (int)std::floor(FloorY - up + (end ? -ahead : ahead) * slant); }
};

LongReading readLong(const PartFrames &part, bool legged)
{
	LongReading reading;
	int left, right, top, bottom;
	if (!drawnBox(part, RightSide, left, right, top, bottom)) return reading;
	int rows = 0, count = 0;
	for (int end = 0; legged && end < 2; ++end)
	{
		int l, r, t, b;
		if (!drawnBox(part, end ? (Front + 4) % 8 : Front, l, r, t, b)) continue;
		reading.drawn[end] = true;
		reading.middle[end] = (l + r + 1) * 0.5f;
		rows += b - t + 1;
		++count;
	}
	if (count) reading.slant = std::clamp((rows / (float)count - (bottom - top + 1)) * PixelsAcross / (right - left + 1), 0.0f, 0.70710678f);
	return reading;
}

std::vector<Uint8> profile(const PartFrames &part, float &legsTop, bool legged, LongReading &reading)
{
	std::vector<Uint8> cells(GridCells, 0);
	legsTop = 0.0f;
	int left, right, top, bottom, frontLeft, frontRight, frontTop, frontBottom;
	if (!drawnBox(part, RightSide, left, right, top, bottom)) return cells;
	// the legs' rows: from the lowest row up, while a row is drawn for less than LegsShare of the longest one
	int longest = 0;
	std::vector<int> drawn(FrameSize, 0);
	for (int row = top; row <= bottom; ++row)
	{
		for (int column = left; column <= right; ++column) drawn[row] += part.at(RightSide, column, row) != 0;
		longest = std::max(longest, drawn[row]);
	}
	// (a long body that is no beast by name, a snake, has no legs: its lowest rows, shorter than its longest as a leg's
	// are, were kept to the columns of legs it hasn't got, and it lay in pieces)
	int legRows = 0;
	while (legged && bottom - legRows > top && drawn[bottom - legRows] < longest * LegsShare) ++legRows;
	const int belly = bottom - legRows; // (the lowest row of the body as drawn)
	// (A body the unit table names "trunk: round": a leg stands on the ground. What the side drawing has under the belly
	// that ends well above the feet, joined to nothing that goes down to them, is no leg: a muzzle hanging lower than
	// the chest, a tail's tip. The X-Com Files' Gilldog's nose, two rows under its belly's, was a pair of legs a row
	// long, as far apart as its forelegs: "big dopey ears", a player, GitHub issue #245, "just a big fat head plz".
	// Hangs: such pixels, the body's own.)
	std::vector<Uint8> hangs;
	if ((RoundTrunk || reading.slender) && legRows > 0)
	{
		hangs.assign((size_t)FrameSize * FrameSize, 0);
		std::vector<Uint8> seen((size_t)FrameSize * FrameSize, 0);
		for (int row = belly + 1; row <= bottom; ++row)
			for (int column = left; column <= right; ++column)
			{
				if (!part.at(RightSide, column, row) || seen[(size_t)row * FrameSize + column]) continue;
				std::vector<std::pair<int, int>> piece, stack(1, { column, row });
				seen[(size_t)row * FrameSize + column] = 1;
				int lowest = row;
				while (!stack.empty())
				{
					const std::pair<int, int> at = stack.back();
					stack.pop_back();
					piece.push_back(at);
					lowest = std::max(lowest, at.second);
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							const int c = at.first + dx, r = at.second + dy;
							if (r <= belly || r > bottom || c < left || c > right || !part.at(RightSide, c, r) || seen[(size_t)r * FrameSize + c]) continue;
							seen[(size_t)r * FrameSize + c] = 1;
							stack.push_back({ c, r });
						}
				}
				if (lowest < bottom - legRows / 2) for (const std::pair<int, int> &at : piece) hangs[(size_t)at.second * FrameSize + at.first] = 1;
			}
	}
	auto hanging = [&](int column, int row) { return !hangs.empty() && column >= 0 && column < FrameSize && row >= 0 && row < FrameSize && hangs[(size_t)row * FrameSize + column]; };
	// how far the belly is raised: BellyRise of the body's width, at most BellyMost of the rows above the legs
	int rise = 0;
	if (legRows > 0 && drawnBox(part, Front, frontLeft, frontRight, frontTop, frontBottom))
	{
		rise = std::min((int)std::lround(BellyRise * (frontRight - frontLeft + 1) / PixelsAcross), (int)(BellyMost * (belly - top + 1)));
	}
	const int legsFrom = belly - rise + 1; // (the legs' first row)
	legsTop = (float)(FloorY - legsFrom);
	// where the legs stand along the body: the columns the side drawing has in the legs' upper rows
	std::vector<Uint8> stands(FrameSize, 0);
	for (int row = belly + 1; row <= std::min(bottom, belly + 1 + VOXELSCALE); ++row)
		for (int column = left; column <= right; ++column) if (part.at(RightSide, column, row) && !hanging(column, row)) stands[column] = 1;
	int standsFirst = FrameSize, standsLast = -1;
	for (int column = 0; column < FrameSize; ++column) if (stands[column]) { standsFirst = std::min(standsFirst, column); standsLast = column; }
	// the columns a pair of legs keeps to: what a drawing (the front's, the back's) has in its lowest rows
	auto legColumns = [&](int direction) {
		std::vector<Uint8> columns(FrameSize, 0);
		int l, r, t, b;
		if (legRows < 2 || !drawnBox(part, direction, l, r, t, b)) return std::vector<Uint8>(FrameSize, 1);
		for (int row = b; row > b - (legRows - 1) && row >= t; --row)
			for (int column = l; column <= r; ++column) if (part.at(direction, column, row)) columns[column] = 1;
		return columns;
	};
	const std::vector<Uint8> frontLegs = legColumns(Front), hindLegs = legColumns((Front + 4) % 8);
	// (no wider anywhere than its frontal drawing)
	float widest = 1e9f;
	if (drawnBox(part, Front, frontLeft, frontRight, frontTop, frontBottom)) widest = (frontRight - frontLeft + 1) * 0.5f / PixelsAcross;
	// (An animal's breadth, where it is thick, is its frontal drawings': see below. Each row of the two: its first and
	// last columns, and how many stretches it is drawn in.)
	std::vector<int> rowFirst[2], rowLast[2], rowRuns[2];
	for (int end = 0; end < 2; ++end)
	{
		rowFirst[end].assign(FrameSize, FrameSize); rowLast[end].assign(FrameSize, -1); rowRuns[end].assign(FrameSize, 0);
		for (int row = 0; reading.drawn[end] && row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!part.at(end ? (Front + 4) % 8 : Front, column, row)) continue;
				if (column == 0 || !part.at(end ? (Front + 4) % 8 : Front, column - 1, row)) ++rowRuns[end][row];
				rowFirst[end][row] = std::min(rowFirst[end][row], column);
				rowLast[end][row] = column;
			}
	}
	auto breadthAt = [&](int end, int row) {
		return row < 0 || row >= FrameSize || rowLast[end][row] < 0 ? 0.0f : (rowLast[end][row] - rowFirst[end][row] + 1) * 0.5f / PixelsAcross;
	};
	// (An animal's legs, row by row: each leg a bar where the frontal drawing has it at that height, so legs spread
	// wide stand as struts, as drawn. Kept to all the columns the drawing has in its lowest rows, as they were,
	// each was a wall as wide as its foot's way out: a Chupacabra, the owner's "disjoined body" and a thing with no
	// legs to tell. A row the drawing has in one stretch, where its legs meet under its chest, takes the nearest
	// row's below it that has two or more, or above it; a drawing with no such row leaves the legs as they were.)
	// (And each leg on its own side. The side drawing has a pair's two legs as two strokes, where they stand apart:
	// the near one, the unit's right, ends lower down the picture. Both stood on both bars, and each leg was the two
	// together, twice as thick as drawn: the owner, of the dog, "needs to be much more elegant". The strokes: what is
	// joined of the drawing from its first row under the belly that is in two stretches or more; of those of a
	// half of the body, front or hind, the lower-ending half are its right legs, the others its left; one alone, or
	// two ending level, is both.)
	std::vector<int> stroke((size_t)FrameSize * FrameSize, -1);
	std::vector<int> strokeSide;
	int strokesFrom = FrameSize;
	for (int row = belly + 1; legged && row <= bottom && strokesFrom == FrameSize; ++row)
	{
		int runs = 0;
		for (int column = left; column <= right; ++column) runs += part.at(RightSide, column, row) && !part.at(RightSide, column - 1, row);
		if (runs >= 2) strokesFrom = row;
	}
	struct Stroke { int label, count, top, bottom; float middle; };
	std::vector<Stroke> strokes;
	if (strokesFrom < FrameSize)
	{
		std::vector<Stroke> halves[2];
		for (int row = strokesFrom; row <= bottom; ++row)
			for (int column = left; column <= right; ++column)
			{
				// (what hangs under a round trunk's belly, see hangs, is no leg's stroke: taken for one, a muzzle was the
				// second foreleg, the left one, a stump under the chest, and the forelegs' own stroke the right one alone)
				if (!part.at(RightSide, column, row) || stroke[(size_t)row * FrameSize + column] >= 0 || hanging(column, row)) continue;
				Stroke found = { (int)strokeSide.size(), 0, row, row, 0.0f };
				std::vector<std::pair<int, int>> stack(1, { column, row });
				stroke[(size_t)row * FrameSize + column] = found.label;
				while (!stack.empty())
				{
					const std::pair<int, int> at = stack.back();
					stack.pop_back();
					++found.count;
					found.bottom = std::max(found.bottom, at.second);
					found.middle += at.first + 0.5f;
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							const int c = at.first + dx, r = at.second + dy;
							if (r < strokesFrom || r > bottom || c < left || c > right || !part.at(RightSide, c, r) || stroke[(size_t)r * FrameSize + c] >= 0 || hanging(c, r)) continue;
							stroke[(size_t)r * FrameSize + c] = found.label;
							stack.push_back({ c, r });
						}
				}
				found.middle /= found.count;
				strokeSide.push_back(0);
				strokes.push_back(found);
				if (found.count >= 3 * VOXELSCALE * VOXELSCALE) halves[found.middle >= FloorX ? 0 : 1].push_back(found);
			}
		for (std::vector<Stroke> &half : halves)
		{
			if (half.size() < 2) continue;
			std::sort(half.begin(), half.end(), [](const Stroke &one, const Stroke &other) { return one.bottom > other.bottom; });
			const size_t near = (half.size() + 1) / 2;
			if (half[near - 1].bottom == half[near].bottom) continue; // (ending level: no telling)
			for (size_t i = 0; i < half.size(); ++i) strokeSide[half[i].label] = i < near ? 1 : -1;
		}
	}
	// (the stroke a leg's pixel is of; above the strokes' first row, the one under it)
	auto strokeAt = [&](int column, int row) {
		if (strokesFrom == FrameSize || column < 0 || column >= FrameSize) return -1;
		for (int r = std::max(row, strokesFrom); r <= std::min(bottom, std::max(row, strokesFrom) + VOXELSCALE); ++r)
		{
			if (stroke[(size_t)r * FrameSize + column] >= 0) return stroke[(size_t)r * FrameSize + column];
			if (row >= strokesFrom) break;
		}
		return -1;
	};
	std::vector<std::vector<std::pair<float, float>>> rowBars[2];
	std::vector<int> barsRow[2];
	for (int end = 0; end < 2; ++end)
	{
		rowBars[end].resize(FrameSize);
		barsRow[end].assign(FrameSize, -1);
		if (!reading.drawn[end]) continue;
		const int direction = end ? (Front + 4) % 8 : Front;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0, start = -1; column <= FrameSize; ++column)
			{
				const bool on = column < FrameSize && part.at(direction, column, row);
				if (on && start < 0) start = column;
				if (on || start < 0) continue;
				const float middle = (reading.middle[end] - (start + column) * 0.5f) / PixelsAcross;
				rowBars[end][row].push_back({ end ? -middle : middle, (column - start) * 0.5f / PixelsAcross });
				start = -1;
			}
		for (int row = 0; row < FrameSize; ++row)
		{
			for (int lower = row; lower < FrameSize && barsRow[end][row] < 0; ++lower) if (rowRuns[end][lower] >= 2) barsRow[end][row] = lower;
			for (int upper = row; upper >= 0 && barsRow[end][row] < 0; --upper) if (rowRuns[end][upper] >= 2) barsRow[end][row] = upper;
		}
	}
	// (And each stroke one strut a side. A row of a frontal drawing with legs spread wide has several bars a side, a
	// leg before and a leg behind it, and a stroke stood on all of them: a Chupacabra showed more struts than it has
	// legs, and drew half as many pixels again as its sprite. So a stroke keeps to one bar on each side it stands on:
	// at its top, of its side's bars from the middle out, the first no stroke of its half has taken; further down,
	// the bar nearest the one it had a row above. Paths[side: 0 right, 1 left][stroke][row]: the bar's middle and
	// half width, none where its half width is 0.)
	std::vector<std::vector<std::pair<float, float>>> paths[2];
	for (int side = 0; side < 2; ++side) paths[side].assign(strokes.size(), std::vector<std::pair<float, float>>());
	for (int end = 0; end < 2 && !strokes.empty(); ++end)
	{
		std::vector<Stroke> half;
		for (const Stroke &one : strokes) if (one.count >= 3 * VOXELSCALE * VOXELSCALE && (one.middle >= FloorX ? 0 : 1) == end) half.push_back(one);
		std::sort(half.begin(), half.end(), [](const Stroke &one, const Stroke &other) { return one.top != other.top ? one.top < other.top : one.label < other.label; });
		int taken[2] = { 0, 0 };
		for (const Stroke &one : half)
		{
			// (the row of the frontal drawing a row of the side one is on, at the stroke's place along the body)
			const float ahead = (one.middle - FloorX) / PixelsAcross;
			const int shift = (int)std::lround((end ? -ahead : ahead) * reading.slant);
			for (int side = 0; side < 2; ++side)
			{
				if (strokeSide[one.label] && (strokeSide[one.label] > 0) != (side == 0)) continue;
				std::vector<std::pair<float, float>> &path = paths[side][one.label];
				path.assign(FrameSize, { 0.0f, 0.0f });
				const int slot = taken[side]++;
				float last = 0.0f;
				bool begun = false;
				for (int row = one.top; row <= one.bottom; ++row)
				{
					const int endRow = std::clamp(row + shift, 0, FrameSize - 1);
					if (barsRow[end][endRow] < 0) continue;
					std::vector<std::pair<float, float>> bars;
					for (const auto &bar : rowBars[end][barsRow[end][endRow]]) if ((bar.first > 0.0f) == (side == 0)) bars.push_back(bar);
					if (bars.empty()) bars = rowBars[end][barsRow[end][endRow]];
					if (bars.empty()) continue;
					std::sort(bars.begin(), bars.end(), [](const std::pair<float, float> &a, const std::pair<float, float> &b) { return std::abs(a.first) < std::abs(b.first); });
					size_t chosen = std::min((size_t)slot, bars.size() - 1);
					if (begun)
					{
						chosen = 0;
						for (size_t i = 1; i < bars.size(); ++i) if (std::abs(bars[i].first - last) < std::abs(bars[chosen].first - last)) chosen = i;
					}
					path[row] = bars[chosen];
					last = bars[chosen].first;
					begun = true;
				}
			}
		}
	}
	// (Each leg a bar where a frontal drawing has it, no thicker than the side drawing has it. The runs of a drawing's
	// leg columns: each one's middle and half width, across the body.)
	auto legBars = [&](const std::vector<Uint8> &columns, bool front) {
		std::vector<std::pair<float, float>> bars;
		for (int column = 0, start = -1; column <= FrameSize; ++column)
		{
			const bool on = column < FrameSize && columns[column];
			if (on && start < 0) start = column;
			if (!on && start >= 0)
			{
				const float middle = (FloorX - (start + column) * 0.5f) / PixelsAcross;
				bars.push_back({ front ? middle : -middle, (column - start) * 0.5f / PixelsAcross });
				start = -1;
			}
		}
		return bars;
	};
	if (reading.slender) reading.legMask.assign(GridAlong * GridUp, 0);
	const std::vector<std::pair<float, float>> frontBars = legBars(frontLegs, true), hindBars = legBars(hindLegs, false);
	for (int along = 0; along < GridAlong; ++along)
	{
		// (the body's place along its side drawing: see LongReading's length)
		const float drawnAhead = cellAhead(along) / reading.length;
		const int sideRight = (int)std::floor(FloorX + drawnAhead * PixelsAcross);
		for (int up = 0; up < GridUp; ++up)
		{
			// (nothing under the floor; what the side drawing has below the floor's row lies on it)
			if (cellUp(up) < 0.0f) continue;
			int row = (int)std::floor(FloorY - cellUp(up));
			if (cellUp(up) < GroundPlate)
			{
				for (int lower = row; lower <= std::min(FrameSize - 1, row + ProfileBelow); ++lower)
				{
					if (part.at(RightSide, sideRight, lower)) { row = lower; break; }
				}
			}
			if (!part.at(RightSide, sideRight, row)) continue;
			// (the legs' rows: below the belly all of them; of the belly's raised rows, what stands between the first leg
			// and the last. What the drawing has there behind the hind legs or before the front ones is no belly to
			// raise: a rat's tail lying low went with it.)
			const bool leg = row >= legsFrom && (row > belly || (sideRight >= standsFirst && sideRight <= standsLast)) && !hanging(sideRight, row);
			// (Round: the drawing's stretch through this pixel, up and down or along the body, whichever is the shorter,
			// is a round thing's thickness there, and it is as far across as that from its middle. As deep as the
			// outline is near, all of it was a slab with its edges cut: the owner, of the dog, "needs to be much more
			// elegant".)
			int runTop = row, runBottom = row, runFirst = sideRight, runLast = sideRight;
			while (runTop > 0 && part.at(RightSide, sideRight, runTop - 1)) --runTop;
			// (the trunk's stretch ends at the belly: the legs under it are their own)
			while (runBottom < FrameSize - 1 && part.at(RightSide, sideRight, runBottom + 1)
				&& (leg || runBottom + 1 < legsFrom || (runBottom + 1 <= belly && (sideRight < standsFirst || sideRight > standsLast)) || hanging(sideRight, runBottom + 1))) ++runBottom;
			while (runFirst > 0 && part.at(RightSide, runFirst - 1, row)) --runFirst;
			while (runLast < FrameSize - 1 && part.at(RightSide, runLast + 1, row)) ++runLast;
			const float tall = (runBottom - runTop + 1) * 0.5f, lengthways = (runLast - runFirst + 1) * 0.5f;
			const bool lying = tall <= lengthways / PixelsAcross * reading.length;
			const float off = lying ? (row + 0.5f - (runTop + runBottom + 1) * 0.5f) / tall : (sideRight + 0.5f - (runFirst + runLast + 1) * 0.5f) / lengthways;
			// (A round bar lying is drawn thicker than it is: the drawings look down on it, and its near side's lower
			// edge stands below its middle's. Drawn 1.22 times its thickness: so much less across.)
			float breadth = lying ? tall * ProfileLyingRound : lengthways / PixelsAcross * reading.length;
			// (An animal's thick parts, its trunk and its head, are as broad as its frontal drawings have them at their
			// height: the front's for its front half, the back's for its hind half. A part lying, the trunk, as its
			// broadest row there; a part standing, a head on a neck, row by row. So a dog's head is narrower than its
			// chest, as drawn; round as its side drawing is thick, it was as broad as the trunk. And a thin part of
			// its front half the front drawing has in two stretches or more, its ears, its horns, stands where they
			// are: on either side, the same on both.)
			const int end = cellAhead(along) >= 0.0f ? 0 : 1;
			const int endRow = reading.row(end, drawnAhead, cellUp(up)) + (row - (int)std::floor(FloorY - cellUp(up)));
			bool pair = false;
			// (the front drawing's row a pair of ears is looked up in: its own; with "ears: apart", a row of the side
			// drawing over the front drawing's top, the tips of ears drawn higher side on than from the front, takes
			// the front drawing's first rows, the ears' tips: a dog's stood as a column over the middle of its head)
			int pairRow = endRow;
			if (EarsApart && end == 0 && endRow >= 0 && endRow < FrameSize && rowRuns[0][endRow] == 0)
			{
				for (int below = endRow + 1; below < std::min(FrameSize, endRow + EarsReach); ++below)
					if (rowRuns[0][below] > 0) { pairRow = below; break; }
			}
			// (Not a body the unit table names "trunk: round": it stays as broad as it is tall. The X-Com Files' Gilldog is
			// drawn from the front crouching, its legs out beside it at its trunk's height: as broad as that drawing
			// its trunk and head were one barrel across the whole tile; a player, GitHub issue #221, "a very STRANGE
			// head ... it should probably assume a round shape, as thats more likely than whatever that is".)
			if (reading.drawn[end] && !leg)
			{
				if ((lying ? tall : breadth) >= ProfileThick)
				{
					float drawnBreadth = 0.0f;
					if (RoundTrunk) drawnBreadth = -1.0f;
					else
					if (lying) for (int r = runTop; r <= runBottom; ++r) drawnBreadth = std::max(drawnBreadth, breadthAt(end, endRow + r - row));
					else drawnBreadth = breadthAt(end, endRow);
					if (drawnBreadth > 0.0f) breadth = drawnBreadth;
					else if (RoundTrunk && !lying) breadth = std::min(breadth, tall); // (a part standing: no broader than it is tall there)
				}
				else pair = !RoundTrunk && end == 0 && endRow >= 0 && endRow < FrameSize && rowRuns[0][endRow] >= 2; // (a round trunk has no ears: a thin part of it is round too)
				// (Ears the side drawing draws thick, a dog's pointed ears seen side on, made a head's part as broad as its
				// row: across the gap between them, one plate over the head, "dog found a hat" (a player, GitHub issue
				// #259). With "ears: apart", a part standing, a head's, where the front drawing has two stretches or more
				// stands where they are, thick or thin.)
				if (EarsApart && !lying && end == 0 && pairRow >= 0 && pairRow < FrameSize && rowRuns[0][pairRow] >= 2) pair = true;
			}
			// A turned-up tail overlaps the rump in a rear drawing. Its thickness
			// comes from the narrow axis of the side stroke, never the full rump.
			if (reading.slender && !leg)
			{
				const bool tail = sideRight < standsFirst && end == 1;
				if (tail) pair = false;
				breadth = std::min(breadth, tail ? std::min(tall, lengthways / PixelsAcross) : tall);
			}
			const float half = std::min(widest, std::max(ProfileHalfLeast, breadth * std::sqrt(std::max(0.0f, 1.0f - off * off))));
			// (the belly's raised rows: only the legs are left of them)
			if (leg && row <= belly && !(sideRight >= 0 && sideRight < FrameSize && stands[sideRight])) continue;
			const int legStroke = leg ? strokeAt(sideRight, row) : -1;
			if (reading.slender && leg) reading.legMask[along * GridUp + up] = 1;
			const float legHalf = reading.slender ? std::min(half + 0.5f, 0.85f * VOXELSCALE) : half + 0.5f;
			for (int across = 0; across < GridAcross; ++across)
			{
				if (pair)
				{
					// (the front drawing has the unit's right on its left; either side's stretch counts for both)
					const float offset = cellRight(across) * PixelsAcross;
					if (!part.at(Front, (int)std::floor(reading.middle[0] - offset), pairRow) && !part.at(Front, (int)std::floor(reading.middle[0] + offset), pairRow)) continue;
				}
				else if (!leg && std::abs(cellRight(across)) > half) continue;
				const int legBarsRow = leg && endRow >= 0 && endRow < FrameSize ? barsRow[end][endRow] : -1;
				if (leg)
				{
					// (its stroke's own bars, see paths; a pixel of no stroke stands on every bar of its row)
					bool onBar = false, pathed = false;
					for (int side = 0; side < 2 && legStroke >= 0 && legBarsRow >= 0; ++side)
					{
						const std::vector<std::pair<float, float>> &path = paths[side][legStroke];
						if (path.empty()) continue;
						const std::pair<float, float> &bar = path[std::clamp(row, strokes[legStroke].top, strokes[legStroke].bottom)];
						if (bar.second <= 0.0f) continue;
						pathed = true;
						onBar = onBar || std::abs(cellRight(across) - bar.first) <= std::min(bar.second, legHalf);
					}
					for (const auto &bar : legBarsRow >= 0 ? rowBars[end][legBarsRow] : end == 0 ? frontBars : hindBars)
					{
						if (pathed) break;
						onBar = onBar || std::abs(cellRight(across) - bar.first) <= std::min(bar.second, legHalf);
					}
					if (!onBar) continue;
				}
				if (leg && legBarsRow < 0)
				{
					// (the front drawing has the unit's right on its left, the back drawing on its right)
					const int column = (int)std::floor(cellAhead(along) >= 0.0f ? FloorX - cellRight(across) * PixelsAcross : FloorX + cellRight(across) * PixelsAcross);
					if (column < 0 || column >= FrameSize || !(cellAhead(along) >= 0.0f ? frontLegs : hindLegs)[column]) continue;
				}
				cells[cellIndex(across, along, up)] = 1;
			}
		}
	}
	return cells;
}

/// A long body's shape at the length its drawings have it (the owner: "The dog and cobra should not be too large! Take
/// care on the size and keep original sprite sizes approximately"). Its side drawing alone makes it as long as that
/// drawing is wide, and the drawings from the quarters, drawn by hand, have most animals shorter: The X-Com Files' dog
/// is 28 pixels long from the side, 19.8 voxels, and 18 to 21 wide from the quarters, where a body that long would be
/// 22. Seen in the game beside its own sprites, from the same places, it was 7% wider from the side and 13% from a
/// quarter. So the six drawings that show its length each have a say: the body is made at its side drawing's length,
/// its width on each of the six is measured as the drawing's is, and it is made again at the length (LongLeast of the
/// side drawing's or more) that brings the six nearest their drawings' widths, each by its own share. The dog comes
/// out 0.9 of its side drawing's length; a snake drawn as long from every side stays as it is.
/// Reading's length is set to what was found.
const float LongLeast = 0.75f, LongStep = 0.025f;
std::vector<Uint8> longShape(const PartFrames &part, float &legsTop, bool legged, LongReading &reading)
{
	reading.length = 1.0f;
	std::vector<Uint8> shape = profile(part, legsTop, legged, reading);
	// where the body stands: its cells seen from above
	std::vector<std::pair<float, float>> stood;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				if (!shape[cellIndex(across, along, up)]) continue;
				stood.push_back({ cellRight(across), cellAhead(along) });
				break;
			}
	static const int Lengthways[6] = { RightSide, LeftSide, 0, 2, 4, 6 };
	float drawn[6];
	for (int i = 0; i < 6; ++i)
	{
		int left, right, top, bottom;
		drawn[i] = drawnBox(part, Lengthways[i], left, right, top, bottom) ? (float)(right - left + 1) : 0.0f;
	}
	float best = 1.0f, least = 1e30f;
	for (float length = 1.0f; length > LongLeast - 0.001f && !stood.empty(); length -= LongStep)
	{
		float off = 0.0f;
		for (int i = 0; i < 6; ++i)
		{
			if (drawn[i] <= 0.0f) continue;
			float first = 1e9f, last = -1e9f;
			for (const std::pair<float, float> &cell : stood)
			{
				float column, row, nearness;
				project(cell.first, cell.second * length, 0.0f, Lengthways[i], false, column, row, nearness);
				first = std::min(first, column);
				last = std::max(last, column);
			}
			const float share = (last - first + 1.0f - drawn[i]) / drawn[i];
			off += share * share;
		}
		if (off < least - 1e-6f) { least = off; best = length; }
	}
	if (best < 1.0f)
	{
		reading.length = best;
		shape = profile(part, legsTop, legged, reading);
	}
	return shape;
}

/// Fills the cells of an elliptical slice at a frame row's height: centre (right, ahead) and half sizes, voxels.
void fillSlice(std::vector<Uint8> &cells, int row, float centreRight, float halfRight, float centreAhead, float halfAhead, const PartFrames *drawn = nullptr)
{
	// (A cell is drawn as a square about its middle, VoxelSplatSize across: cells whose middles reach the slice's edge
	// stood a quarter of a voxel over it all round, and a slim body, a Sectoid's five pixels of torso, came out a
	// sixth too fat: the owner, "the sectoid in models looks too fat". So the middles stay SliceInset inside.)
	const float inset = SliceInset;
	halfRight = std::max(halfRight - inset, 0.35f);
	halfAhead = std::max(halfAhead - inset, 0.35f);
	// A row below the floor's row is no slice under the floor: the front drawing looks down along the slant, and what
	// it has below the floor's row lies on the ground ahead, so many rows down, so far ahead (a row is 1.41 of the
	// ahead axis: see project). Read as a height it sank into the floor the unit stands on: a foot's toes, the length
	// of a snake lying on the ground (a player, GitHub issue #211: "feet don't exist in voxel land", a cobra "slightly
	// inside the ground"). A plate GroundPlate thick on the floor, as wide as the row's run.
	const float below = row + 0.5f - FloorY;
	if (below > 0.0f && !BigUnit)
	{
		const float ahead = below * GroundAheadARow, half = 0.5f * GroundAheadARow;
		for (int up = 0; up < GridUp; ++up)
		{
			if (cellUp(up) < 0.0f || cellUp(up) > GroundPlate) continue;
			for (int across = 0; across < GridAcross; ++across)
			{
				if (std::abs(cellRight(across) - centreRight) > halfRight) continue;
				// (the front drawing has the unit's right on its left)
				const Uint8 colour = drawn ? drawn->at(Front, (int)std::floor(FloorX - cellRight(across) * PixelsAcross), row) : 0;
				for (int along = 0; along < GridAlong; ++along)
				{
					if (std::abs(cellAhead(along) - ahead) > half) continue;
					cells[cellIndex(across, along, up)] = 1;
					if (colour && (int)Painted.size() == GridCells) Painted[cellIndex(across, along, up)] = colour;
				}
			}
		}
		return;
	}
	for (int up = 0; up < GridUp; ++up)
	{
		if (!atRow(up, row)) continue;
		for (int across = 0; across < GridAcross; ++across)
		{
			const float r = (cellRight(across) - centreRight) / halfRight;
			if (r * r > 1.0f) continue;
			for (int along = 0; along < GridAlong; ++along)
			{
				const float a = (cellAhead(along) - centreAhead) / halfAhead;
				if (r * r + a * a <= 1.0f) cells[cellIndex(across, along, up)] = 1;
			}
		}
	}
}

/// The raised pincers and eyes are almost face-on even in the side art.
/// Keep the carved shell. Above it, build one narrow tube per frontal run
/// and carry the outer arms down to the shell without filling the gaps.
void raisedFeatures(const PartFrames &part, std::vector<Uint8> &owner)
{
	for (int row = 0; row < FloorY; ++row)
	{
		for (const auto &run : runs(part, Front, row))
		{
			const float middle = (FloorX - (run.first + run.second + 1) * 0.5f) / PixelsAcross;
			const float radius = (run.second - run.first + 1) * 0.5f / PixelsAcross;
			const float depth = std::clamp(radius, 0.6f * VOXELSCALE, 1.8f * VOXELSCALE);
			// The outer runs lean forward from the shoulder. Keep their root
			// on the shell and the central eye stalks on their own plane.
			const float spread = std::clamp((std::abs(middle) - 4 * VOXELSCALE) / (4 * VOXELSCALE), 0.0f, 1.0f);
			const float reach = std::clamp((FloorY - row - 3 * VOXELSCALE) * 0.4f, 0.0f, 3.5f * VOXELSCALE);
			fillSlice(owner, row, middle, radius, spread * reach, depth);
		}
	}
}

/// A side run (direction 1: the front to the right; 5: to the left) as the unit's ahead axis: back and front edges.
void sideExtent(const std::pair<int, int> &first, const std::pair<int, int> &last, int side, float &back, float &fore)
{
	if (side == RightSide)
	{
		back = (first.first - FloorX) / PixelsAcross;
		fore = (last.second + 1 - FloorX) / PixelsAcross;
	}
	else
	{
		back = (FloorX - (last.second + 1)) / PixelsAcross;
		fore = (FloorX - first.first) / PixelsAcross;
	}
}

/// The back of a torso as its side drawings draw it (see sideExtent): the hindmost of what either of them shows, on the
/// unit's ahead axis; 0 if they show nothing.
float torsoBack(const PartFrames &torso)
{
	float back = 1e9f;
	for (int side : { RightSide, LeftSide })
		for (int row = 0; row < FrameSize; ++row)
		{
			const auto profile = runs(torso, side, row);
			if (profile.empty()) continue;
			float rowBack, rowFore;
			sideExtent(profile.front(), profile.back(), side, rowBack, rowFore);
			back = std::min(back, rowBack);
		}
	return back < 1e8f ? back : 0.0f;
}

/// The first row of a torso's frontal drawing nearly as wide as its widest (9 tenths): the shoulders, the head above
/// them; FrameSize if nothing is drawn.
int shouldersRow(const PartFrames &torso)
{
	int widest = 0;
	for (int row = 0; row < FrameSize; ++row)
		for (const auto &run : runs(torso, Front, row)) widest = std::max(widest, run.second - run.first + 1);
	for (int row = 0; row < FrameSize && widest > 0; ++row)
		for (const auto &run : runs(torso, Front, row)) if ((run.second - run.first + 1) * 10 >= widest * 9) return row;
	return FrameSize;
}

/// The head and torso: each row of the frame a slice as wide as the frontal frame's row and as deep as the side
/// frame's (bits beside the main run small round slices); with a chin (bodyTop >= 0), the chin's rows a shallow
/// piece at the front of the face and a thin neck behind them from the head's underside to the torso.
/// DepthMost (the unit table's torsoDepth, for the units it names; 0: no limit): below the head (from the first row
/// nearly as wide as the widest, and no higher than the chin where one is found) a slice is at most that many times as
/// deep as it is wide, cut at the back: its front stays where the side drawing has it.
/// XPiratez's gals' torsos are drawn from the side up to 10 pixels deep on 8 wide, most of it behind the body's
/// middle (hair, a back plate, what lies under the arm and is never seen): as a body's depth it was a trunk deeper
/// than wide (a player, GitHub issue #184: "Gals got fat"). The limit was first cut at the front, and took the chest
/// off: the trunk stood behind the hips, which stuck out under it as a belly, and what was left behind looked like
/// "large back muscles" (GitHub issue #248). The owner, of the gals: "bulge in the belly is the problem. Make
/// emphasized back side and breasts and no bulge at the lower belly". Cut at the back, the chest is as far forward
/// as drawn, ahead of the hips, and the seat, which the legs' drawings give, stands out behind the back.
void headAndTorso(const PartFrames &torso, int bodyTop, std::vector<Uint8> &cells, std::vector<Uint8> &neck, float depthMost)
{
	std::vector<float> torsoAhead;
	const int shoulders = depthMost > 0.0f ? shouldersRow(torso) : FrameSize;
	for (int row = 0; row < FrameSize; ++row)
	{
		const auto front = runs(torso, Front, row), side = runs(torso, RightSide, row);
		if (front.empty() || side.empty()) continue;
		const auto main = *std::max_element(front.begin(), front.end(), [](const std::pair<int, int> &a, const std::pair<int, int> &b) { return a.second - a.first < b.second - b.first; });
		const float centreRight = (FloorX - (main.first + main.second + 1) * 0.5f) / PixelsAcross, halfRight = (main.second - main.first + 1) * 0.5f / PixelsAcross;
		float back, fore;
		sideExtent(side.front(), side.back(), RightSide, back, fore);
		if (bodyTop >= 0 && row >= bodyTop - ChinRows && row < bodyTop) back = std::max(back, fore - ChinDepth);
		if (depthMost > 0.0f && row >= std::max(shoulders, bodyTop)) back = std::max(back, fore - depthMost * 2.0f * halfRight);
		if (bodyTop >= 0 && row >= bodyTop) torsoAhead.push_back((back + fore) * 0.5f);
		fillSlice(cells, row, centreRight, halfRight, (back + fore) * 0.5f, (fore - back) * 0.5f);
		for (const auto &run : front)
		{
			if (run == main) continue;
			fillSlice(cells, row, (FloorX - (run.first + run.second + 1) * 0.5f) / PixelsAcross, (run.second - run.first + 1) * 0.5f / PixelsAcross, (back + fore) * 0.5f, 0.6f);
		}
	}
	if (bodyTop < 0) return;
	float neckAhead = 0.0f;
	for (float ahead : torsoAhead) neckAhead += ahead / torsoAhead.size();
	for (int row = bodyTop - ChinRows - 1; row <= bodyTop; ++row)
	{
		fillSlice(neck, row, 0.0f, NeckRadius, neckAhead, NeckRadius);
	}
	for (int i = 0; i < GridCells; ++i) cells[i] |= neck[i];
}

/// The Imp's shins overlap in profile. Intersecting all eight views carves
/// one down to a peg. Read both knees from the front and give each its own
/// ankle and tapered toes, leaving the rest of the model alone.
bool fitStride(const PartFrames &part, std::vector<Uint8> &owner)
{
	constexpr int height = 8 * VOXELSCALE;
	const auto knees = runs(part, Front, FloorY - height);
	if (knees.size() != 2 || knees[0].second >= FloorX || knees[1].first < FloorX) return false;

	// fillSlice writes a single solid part. Reuse the one-piece body's grid.
	static_assert(VoxelUnitModel::Torso == 1, "A filled slice must belong to the body");
	constexpr int belowKnees = (int)((height - UpFrom) / Cell);
	for (int column = 0; column < GridCells; column += GridUp)
	{
		std::fill_n(&owner[column], belowKnees, 0);
		std::fill_n(&Painted[column], belowKnees, 0);
	}
	for (int leg = 0; leg < 2; ++leg)
	{
		const auto &knee = knees[leg];
		const float right = (FloorX - (knee.first + knee.second + 1) * 0.5f) / PixelsAcross;
		const float radius = (knee.second - knee.first + 1) * 0.5f / PixelsAcross;
		// The right foot trails. Keep the two feet apart as the stance widens.
		for (int row = FloorY - height; row < FloorY; ++row)
		{
			const float up = (FloorY - row - 0.5f) / VOXELSCALE;
			const float bend = std::clamp((8.0f - up) / 5.5f, 0.0f, 1.0f);
			const float toe = std::clamp((2.5f - up) / 1.5f, 0.0f, 1.0f);
			const float width = radius * (1.0f - 0.38f * bend + 0.35f * toe);
			const float ahead = ((leg ? 1.0f : -2.0f) * bend + 1.4f * toe) * VOXELSCALE;
			fillSlice(owner, row, right * (1.0f + 0.28f * bend), width, ahead, width + 1.3f * toe * VOXELSCALE);
		}
	}
	return true;
}

/// An arm or the legs: each run of the frontal frame's rows its own slice (two legs stay two), as deep as the side
/// frame's row where the limb is nearest the camera. Where the side frame's row has several runs too (a leg forward
/// and a leg back), each slice is as deep as one of them: of the ways to give every frontal run and every side run a
/// slice with as few slices as can be, the one the four diagonal frames show most of (read level, at each slice's
/// middle); a tie goes as the row above went. (Every frontal run as deep as all the side runs together made four
/// legs of two, seen from between the directions: the owner, "check old models so they dont have 4 legs from the
/// side", "follow the contour of sprites".)
std::vector<Uint8> limb(const PartFrames &part, int side, int tail = 0)
{
	const bool tailed = tail != 0;
	std::vector<Uint8> cells(GridCells, 0);
	std::vector<std::pair<int, int>> pairsAbove;
	std::vector<float> aheadAbove; // (where each frontal run's slice stood in the row above, when it was cut to depth)
	for (int row = 0; row < FrameSize; ++row)
	{
		const auto front = runs(part, Front, row);
		if (front.empty()) { pairsAbove.clear(); continue; }
		auto profile = runs(part, side, row);
		// A tail drawn with the legs (the unit table's "tail: drawn" for the units it names): of the side drawing's runs
		// in a row the widest is the legs', and the others are the tail's, a slice each behind the body's middle, TailHalf
		// to either side. Taken for a second leg seen from the side, the tail had one of the two legs stand where it is,
		// now the left one, now the right, row by row: both legs in pieces off the hips, which then went as pieces apart
		// do (a player, GitHub issue #237, XPiratez's cat girls "amputees").
		if (tailed && profile.size() > 1)
		{
			size_t widest = 0;
			for (size_t run = 1; run < profile.size(); ++run)
				if (profile[run].second - profile[run].first > profile[widest].second - profile[widest].first) widest = run;
			// ("tail: swept", 2: the tail is made apart, where the drawings have it across the body: see sweptTail)
			for (size_t run = 0; run < profile.size() && tail == 1; ++run)
			{
				if (run == widest) continue;
				float back, fore;
				sideExtent(profile[run], profile[run], side, back, fore);
				fillSlice(cells, row, 0.0f, TailHalf, (back + fore) * 0.5f, (fore - back) * 0.5f, &part);
			}
			profile.assign(1, std::pair<int, int>(profile[widest]));
		}
		const int frontCount = (int)front.size(), sideCount = (int)profile.size();
		auto middleRight = [&](int run) { return (FloorX - (front[run].first + front[run].second + 1) * 0.5f) / PixelsAcross; };
		auto halfRight = [&](int run) { return (front[run].second - front[run].first + 1) * 0.5f / PixelsAcross; };
		if (sideCount < 2 || frontCount > MaxPairedRuns || sideCount > MaxPairedRuns)
		{
			float back = -0.8f, fore = 0.8f;
			if (!profile.empty()) sideExtent(profile.front(), profile.back(), side, back, fore);
			if (aheadAbove.size() != front.size()) aheadAbove.assign(front.size(), 1e9f);
			for (int run = 0; run < frontCount; ++run)
			{
				// Several runs from the front on one from the side (two thin legs side by side, their one side run as
				// long as their feet and their stance together): each no deeper than SliceDepthMost times its width, and
				// standing in the side run where the diagonal frames show most of it (read level; a tie: as the row
				// above, else the middle). Each as deep as the whole side run, a Sectoid's two-pixel legs were slabs,
				// twice as wide as the sprite's from every angle but the front (the owner: "looks too fat").
				float middle = (back + fore) * 0.5f, half = (fore - back) * 0.5f;
				const float halfMost = SliceDepthMost * halfRight(run);
				if (frontCount > 1 && !profile.empty() && half > halfMost)
				{
					float bestMiddle = middle;
					int bestShown = -1;
					for (float at = back + halfMost; at <= fore - halfMost + 0.01f; at += 0.25f)
					{
						int shown = 0;
						for (int d = 0; d < 8; d += 2)
						{
							for (float offset = -halfMost * 0.6f; offset <= halfMost * 0.61f; offset += halfMost * 0.6f)
							{
								float column, rowLevel, nearness;
								project(middleRight(run), at + offset, 0.0f, d, true, column, rowLevel, nearness);
								if (part.at(d, (int)std::floor(column), row)) ++shown;
							}
						}
						const float aim = aheadAbove[run] < 1e8f ? aheadAbove[run] : middle;
						if (shown > bestShown || (shown == bestShown && std::abs(at - aim) < std::abs(bestMiddle - aim))) { bestShown = shown; bestMiddle = at; }
					}
					middle = bestMiddle;
					half = halfMost;
					aheadAbove[run] = middle;
				}
				fillSlice(cells, row, middleRight(run), halfRight(run), middle, half, &part);
			}
			pairsAbove.clear();
			continue;
		}
		// How much the diagonal frames show of a slice at a frontal run and a side run: 0 to 4.
		int shown[MaxPairedRuns][MaxPairedRuns];
		float backs[MaxPairedRuns], fores[MaxPairedRuns];
		for (int sideRun = 0; sideRun < sideCount; ++sideRun) sideExtent(profile[sideRun], profile[sideRun], side, backs[sideRun], fores[sideRun]);
		for (int run = 0; run < frontCount; ++run)
		{
			for (int sideRun = 0; sideRun < sideCount; ++sideRun)
			{
				shown[run][sideRun] = 0;
				for (int d = 0; d < 8; d += 2)
				{
					float column, rowLevel, nearness;
					project(middleRight(run), (backs[sideRun] + fores[sideRun]) * 0.5f, 0.0f, d, true, column, rowLevel, nearness);
					const int at = (int)std::floor(column);
					if (part.at(d, at, row) || part.at(d, at - 1, row) || part.at(d, at + 1, row)) ++shown[run][sideRun];
				}
			}
		}
		// Every choice of max(frontCount, sideCount) pairs that leaves no run out (a bit a pair: at most 36).
		const int pairCount = frontCount * sideCount, wanted = std::max(frontCount, sideCount);
		std::vector<std::pair<int, int>> best;
		int bestScore = -1;
		for (Uint64 choice = 1; choice < (Uint64(1) << pairCount); ++choice)
		{
			int picked = 0, score = 0;
			unsigned frontSeen = 0, sideSeen = 0;
			for (int pair = 0; pair < pairCount && picked <= wanted; ++pair)
			{
				if (!(choice >> pair & 1)) continue;
				++picked;
				frontSeen |= 1u << (pair / sideCount);
				sideSeen |= 1u << (pair % sideCount);
				score += shown[pair / sideCount][pair % sideCount];
			}
			if (picked != wanted || frontSeen != (1u << frontCount) - 1 || sideSeen != (1u << sideCount) - 1) continue;
			std::vector<std::pair<int, int>> pairs;
			for (int pair = 0; pair < pairCount; ++pair) if (choice >> pair & 1) pairs.push_back({ pair / sideCount, pair % sideCount });
			score = score * 2 + (pairs == pairsAbove ? 1 : 0);
			if (score > bestScore) { bestScore = score; best = pairs; }
		}
		for (const auto &pair : best)
		{
			fillSlice(cells, row, middleRight(pair.first), halfRight(pair.first), (backs[pair.second] + fores[pair.second]) * 0.5f, (fores[pair.second] - backs[pair.second]) * 0.5f, &part);
		}
		pairsAbove = best;
	}
	return cells;
}
/// A shape cut by a part's drawings from front, back and sides (the unit table's "sculpt: profiles"), rounded off by its
/// diagonal drawings: a cell one of those leaves out goes only where it lies within a voxel of the shape's surface, so a
/// diagonal drawing rounds a limb's or a tail's edge and never cuts into it, joins it to another or lengthens it (a player,
/// GitHub issue #291: "MAYBE use diagonal profile to get a better idea of leg / tail shape once they are roughly
/// determined, but only like rough rounding of the limbs, not joining / merging / extending them more than a voxel, and
/// never trying to contradict the side / front profile determinations"; the owner's word, by name). Only where the shape
/// is thicker than that, beside a cell deeper in it than a voxel: a part thinner, a tail lying along the floor that the
/// diagonal drawings draw elsewhere, stays whole.
void roundByDiagonals(const PartFrames &part, std::vector<Uint8> &shape, int reach = 0)
{
	const std::vector<Uint8> diagonal = carve(part, 0, shape, reach, false, 0xFF & ~Cardinals);
	const int depth = VOXELSCALE;
	auto inShape = [&](int a, int b, int c) { return a >= 0 && b >= 0 && c >= 0 && a < GridAcross && b < GridAlong && c < GridUp && shape[cellIndex(a, b, c)]; };
	// (the shape's core: its cells no nearer its surface than a voxel, along the grid's three axes)
	std::vector<Uint8> core(GridCells, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				if (!shape[cellIndex(across, along, up)]) continue;
				bool surface = false;
				for (int axis = 0; axis < 3 && !surface; ++axis)
					for (int step = -depth; step <= depth && !surface; ++step)
						if (step) surface = !inShape(across + (axis == 0 ? step : 0), along + (axis == 1 ? step : 0), up + (axis == 2 ? step : 0));
				core[cellIndex(across, along, up)] = !surface;
			}
	std::vector<Uint8> rounded = shape;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				const int i = cellIndex(across, along, up);
				if (!shape[i] || diagonal[i] || core[i]) continue;
				bool besideCore = false;
				for (int axis = 0; axis < 3 && !besideCore; ++axis)
					for (int step = -depth; step <= depth && !besideCore; ++step)
					{
						const int a = across + (axis == 0 ? step : 0), b = along + (axis == 1 ? step : 0), c = up + (axis == 2 ? step : 0);
						besideCore = step && a >= 0 && b >= 0 && c >= 0 && a < GridAcross && b < GridAlong && c < GridUp && core[cellIndex(a, b, c)];
					}
				if (besideCore) rounded[i] = 0;
			}
	shape.swap(rounded);
}

/// A waist as drawn, but whole (the unit table's "waist: slim", for the units it names; a player, GitHub issue #259, of
/// XPiratez's gals and Synths: "Waist looked like it was toothpick, like torso and hips not actually 1 piece"). Their
/// waists draw in under the chest to hips wider again (see "waist: drawn"), and the drawings' narrowest rows left them a
/// waist two fifths of the hips across. Each row between the hips (the legs' widest near their top) and the chest (the
/// trunk's widest below its middle) is made no narrower across, nor shallower, than WaistLeast of the narrower of the
/// two: an oval about the row's own middle, so the waist stays where it is drawn, in under the chest and the seat; no
/// belly (the oval no wider or deeper than the hips and the chest).
void slimWaist(std::vector<Uint8> &owner)
{
	struct Row { int count = 0; float across[2] = { 1e9f, -1e9f }, along[2] = { 1e9f, -1e9f }; };
	std::vector<Row> torso(GridUp), legs(GridUp);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				const Uint8 part = owner[cellIndex(across, along, up)];
				Row *row = part == VoxelUnitModel::Torso ? &torso[up] : part == VoxelUnitModel::Legs ? &legs[up] : nullptr;
				if (!row) continue;
				++row->count;
				row->across[0] = std::min(row->across[0], cellRight(across)); row->across[1] = std::max(row->across[1], cellRight(across));
				row->along[0] = std::min(row->along[0], cellAhead(along)); row->along[1] = std::max(row->along[1], cellAhead(along));
			}
	int torsoLow = 0, torsoHigh = GridUp - 1, legsHigh = GridUp - 1;
	while (torsoLow < GridUp && !torso[torsoLow].count) ++torsoLow;
	while (torsoHigh >= 0 && !torso[torsoHigh].count) --torsoHigh;
	while (legsHigh >= 0 && !legs[legsHigh].count) --legsHigh;
	if (torsoLow >= GridUp || legsHigh < 0 || torsoHigh <= torsoLow) return;
	auto width = [](const Row &row) { return row.across[1] - row.across[0]; };
	auto depth = [](const Row &row) { return row.along[1] - row.along[0]; };
	// (the hips: the legs' widest within three voxels under their top; the chest: the trunk's widest in its lower half)
	const int look = 6 * VOXELSCALE;
	int hips = legsHigh, chest = torsoLow;
	for (int up = legsHigh; up >= std::max(0, legsHigh - look); --up) if (legs[up].count && width(legs[up]) > width(legs[hips])) hips = up;
	for (int up = torsoLow; up <= (torsoLow + torsoHigh) / 2; ++up) if (torso[up].count && width(torso[up]) > width(torso[chest])) chest = up;
	if (chest <= hips + 1) return;
	const float leastAcross = WaistLeast * std::min(width(legs[hips]), width(torso[chest])), leastAlong = WaistLeast * std::min(depth(legs[hips]), depth(torso[chest]));
	for (int up = hips + 1; up < chest; ++up)
	{
		const Row &row = torso[up].count ? torso[up] : legs[up];
		if (!row.count) continue;
		const float halfAcross = 0.5f * std::max(leastAcross, row.across[1] - row.across[0]), halfAlong = 0.5f * std::max(leastAlong, row.along[1] - row.along[0]);
		const float middleAcross = 0.5f * (row.across[0] + row.across[1]), middleAlong = 0.5f * (row.along[0] + row.along[1]);
		const Uint8 part = up <= legsHigh && !torso[up].count ? VoxelUnitModel::Legs : VoxelUnitModel::Torso;
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
			{
				const float x = (cellRight(across) - middleAcross) / halfAcross, y = (cellAhead(along) - middleAlong) / halfAlong;
				Uint8 &cell = owner[cellIndex(across, along, up)];
				if (!cell && x * x + y * y <= 1.0f) cell = part;
			}
	}
}

/// A tail drawn with the legs, of a body the table names "sculpt: profiles" (see makeModel): of the cells behind its torso
/// (behind), those both side drawings draw, its length and its curve; across, where the front and back drawings have it
/// at that height and depth, or where they have the rest of it, no wider than SweptTailHalf about its middle: seen from
/// the game's slant, a tail lying far behind a body is drawn higher in the front drawing than its artist drew it, and a
/// cut by that drawing took all but its root. The diagonal drawings round it off (see roundByDiagonals).
std::vector<Uint8> profileTail(const PartFrames &legs, const std::vector<Uint8> &behind)
{
	const int sides = 1 << RightSide | 1 << LeftSide;
	std::vector<Uint8> tail = carve(legs, 0, behind, 0, false, sides);
	const std::vector<Uint8> seen = carve(legs, 0, tail, 0, false, Cardinals);
	float sum = 0.0f;
	int count = 0;
	for (int i = 0; i < GridCells; ++i) if (seen[i]) { sum += cellRight(i / (GridUp * GridAlong)); ++count; }
	if (!count) return std::vector<Uint8>(GridCells, 0);
	const float rest = sum / count;
	for (int along = 0; along < GridAlong; ++along)
		for (int up = 0; up < GridUp; ++up)
		{
			float here = 0.0f;
			int hereCount = 0;
			for (int across = 0; across < GridAcross; ++across) if (seen[cellIndex(across, along, up)]) { here += cellRight(across); ++hereCount; }
			const float middle = hereCount ? here / hereCount : rest;
			for (int across = 0; across < GridAcross; ++across)
				if (std::abs(cellRight(across) - middle) > SweptTailHalf) tail[cellIndex(across, along, up)] = 0;
		}
	roundByDiagonals(legs, tail);
	return tail;
}

/// A tail drawn with the legs and swept off to one side as it goes down behind them (the unit table's "tail: swept",
/// for the units it names: The X-Com Files' reptoids, TFTD's Tasoths): what the side drawings draw as the tail (in a
/// row of either side drawing every run but the widest, the legs'; see limb), wherever across the body all eight
/// drawings agree it is (the legs' frames' visual hull, none forgiven: with two forgiven, as a limb is cut, it was a
/// skirt behind the legs), no wider than SweptTailHalf about its middle. Made in the
/// body's middle as "tail: drawn" makes a tail, it went straight back where the drawings curl it to a side, and the
/// diagonal drawings cut it to pieces; taken for a second leg, it was a leg (a player, GitHub issue #267: "tails seem
/// to merge with leg", a Tasoth's "one weird, deformed tail leg").
std::vector<Uint8> sweptTail(const PartFrames &part)
{
	std::vector<Uint8> candidates(GridCells, 0);
	for (int row = 0; row < FrameSize; ++row)
	{
		for (int side : { RightSide, LeftSide })
		{
			const auto profile = runs(part, side, row);
			if (profile.size() < 2) continue;
			size_t widest = 0;
			for (size_t run = 1; run < profile.size(); ++run)
				if (profile[run].second - profile[run].first > profile[widest].second - profile[widest].first) widest = run;
			for (size_t run = 0; run < profile.size(); ++run)
			{
				if (run == widest) continue;
				float back, fore;
				sideExtent(profile[run], profile[run], side, back, fore);
				for (int up = 0; up < GridUp; ++up)
				{
					if (!atRow(up, row)) continue;
					for (int along = 0; along < GridAlong; ++along)
					{
						if (cellAhead(along) < back || cellAhead(along) > fore) continue;
						for (int across = 0; across < GridAcross; ++across) candidates[cellIndex(across, along, up)] = 1;
					}
				}
			}
		}
	}
	std::vector<Uint8> tail = carve(part, 0, candidates);
	// (where the hull leaves it wider across than a tail is drawn, seen from a diagonal, a sheet: only the cells within
	// SweptTailHalf of its middle across, at each height and depth)
	for (int along = 0; along < GridAlong; ++along)
		for (int up = 0; up < GridUp; ++up)
		{
			float sum = 0.0f;
			int count = 0;
			for (int across = 0; across < GridAcross; ++across) if (tail[cellIndex(across, along, up)]) { sum += cellRight(across); ++count; }
			if (!count) continue;
			const float middle = sum / count;
			for (int across = 0; across < GridAcross; ++across) if (std::abs(cellRight(across) - middle) > SweptTailHalf) tail[cellIndex(across, along, up)] = 0;
		}
	return tail;
}


/// The unit table's "tail: tube" (for the units it names: TFTD's Tasoths): a tail drawn with the legs, down behind them
/// and off to one side, in a colour group of its own (a Tasoth's orange tail and crest on its yellow body). Of the legs'
/// drawings it is that group's pixels below the torso's drawings (above them it is the crest down the back, the body's);
/// legs: the drawings without them, tail: those pixels alone. The tail's colour group is the one the side drawings' rows
/// below the hips end in behind, the tail being the hindmost there; false (nothing made) where fewer than TubeTailLeast
/// rows do. Made from the legs' drawings with the tail in them, as "tail: swept" and "sculpt: profiles" make it, the
/// tail was "the tumor looking lump on leg" (a player, GitHub issue #300: "ideally tail should completely separate from
/// back and legs, and droop down").
bool splitTail(const PartFrames &legs, const PartFrames &torso, PartFrames &rest, PartFrames &tail)
{
	// (only below the hips, the torso's drawings' lowest row: above them the tail's colour is the crest down the back)
	int hips[8];
	for (int d = 0; d < 8; ++d)
	{
		hips[d] = -1;
		for (int i = 0; i < (int)torso.frame[d].size(); ++i) if (torso.frame[d][i]) hips[d] = std::max(hips[d], i / FrameSize);
	}
	// (the colour group of the hindmost pixel of the side drawings' rows below the hips: the tail behind the legs)
	int counts[16] = {};
	for (int side : { RightSide, LeftSide })
	{
		float behindColumn, aheadColumn, row, nearness;
		project(0.0f, -8.0f, 0.0f, side, false, behindColumn, row, nearness);
		project(0.0f, 8.0f, 0.0f, side, false, aheadColumn, row, nearness);
		for (int r = hips[side] + 1; r < FrameSize; ++r)
		{
			const auto drawn = runs(legs, side, r);
			if (drawn.empty()) continue;
			const int hindmost = behindColumn < aheadColumn ? drawn.front().first : drawn.back().second;
			++counts[legs.at(side, hindmost, r) >> 4];
		}
	}
	int group = 0;
	for (int g = 1; g < 16; ++g) if (counts[g] > counts[group]) group = g;
	if (counts[group] < TubeTailLeast) return false;
	TubeTailGroup = group;
	rest = legs;
	tail = legs;
	for (int d = 0; d < 8; ++d)
	{
		if (legs.frame[d].empty()) continue;
		// (below the torso's lowest drawn row in this drawing: the hips, where the crest down the back becomes the tail)
		for (int i = 0; i < FrameSize * FrameSize; ++i)
		{
			const bool tailPixel = legs.frame[d][i] && (legs.frame[d][i] >> 4) == group && i / FrameSize > hips[d];
			if (tailPixel) rest.frame[d][i] = 0;
			else tail.frame[d][i] = 0;
		}
	}
	return true;
}

bool partMiddle(const PartFrames &part, float middle[3]);
void fillCapsule(std::vector<Uint8> &cells, const float a[3], const float b[3], float radius);

/// The middle of a tail's (see splitTail) top or lowest TubeTailEndRows drawn rows in each of its drawings, where the
/// drawings agree it is (see partMiddle); false where fewer than two drawings draw it.
bool tailEnd(const PartFrames &tail, bool top, float point[3])
{
	PartFrames end = tail;
	for (int d = 0; d < 8; ++d)
	{
		std::vector<Uint8> &frame = end.frame[d];
		if (frame.empty()) continue;
		int first = FrameSize, last = -1;
		for (int i = 0; i < FrameSize * FrameSize; ++i) if (frame[i]) { first = std::min(first, i / FrameSize); last = std::max(last, i / FrameSize); }
		for (int i = 0; i < FrameSize * FrameSize; ++i)
		{
			const int row = i / FrameSize;
			if (top ? row > first + TubeTailEndRows : row < last - TubeTailEndRows) frame[i] = 0;
		}
	}
	return partMiddle(end, point);
}

/// A tube tail (see splitTail): a round tail from the back of the hips to its tip on the floor, each end where its eight
/// drawings agree it is (see tailEnd), narrowing from TubeTailHalf to TubeTailTip; it hangs from the hips and runs back
/// along the floor to its tip (see TubeTailBack), and is moved back till it is clear of the legs (`owner`: the body's
/// cells so far) below the hips. Carved from the back and side drawings, it lay in their outline right behind the legs,
/// on the back of one, with a fork at its end where the two side drawings drew it apart: "Tail has 2 tips, and still
/// halfway blends to leg (should CLEANLY separate from the crotch down)", a player, GitHub issue #303. Empty where its
/// drawings don't say where it is.
std::vector<Uint8> tubeTail(const PartFrames &tail, const std::vector<Uint8> &owner)
{
	std::vector<Uint8> tube(GridCells, 0);
	float top[3], tip[3];
	if (!tailEnd(tail, true, top) || !tailEnd(tail, false, tip) || tip[2] >= top[2]) return tube;
	tip[2] = std::max(tip[2], TubeTailTip); // (on the floor, not in it)
	float bend[3] = { (top[0] + tip[0]) * 0.5f, top[1] + (tip[1] - top[1]) * TubeTailBack, tip[2] + (top[2] - tip[2]) * TubeTailLow };
	const int Samples = 32;
	auto at = [&](int k, float point[3], float &radius) {
		const float t = (float)k / Samples;
		for (int i = 0; i < 3; ++i) point[i] = (1.0f - t) * (1.0f - t) * top[i] + 2.0f * t * (1.0f - t) * bend[i] + t * t * tip[i];
		radius = TubeTailHalf + (TubeTailTip - TubeTailHalf) * t;
	};
	// (a leg's cell within its radius and a cell of it, below the hips: where it hangs from them it is the body's)
	auto touchesLegs = [&]() {
		for (int k = 0; k <= Samples; ++k)
		{
			float point[3], radius;
			at(k, point, radius);
			if (point[2] > top[2] - 2.0f * TubeTailHalf) continue;
			const float reach = radius + Cell;
			for (int across = std::max(0, (int)std::floor((point[0] - reach - AcrossFrom) / Cell)); across < GridAcross && cellRight(across) <= point[0] + reach; ++across)
				for (int along = std::max(0, (int)std::floor((point[1] - reach - AlongFrom) / Cell)); along < GridAlong && cellAhead(along) <= point[1] + reach; ++along)
					for (int up = std::max(0, (int)std::floor((point[2] - reach - UpFrom) / Cell)); up < GridUp && cellUp(up) <= point[2] + reach; ++up)
					{
						const float off[3] = { cellRight(across) - point[0], cellAhead(along) - point[1], cellUp(up) - point[2] };
						if (owner[cellIndex(across, along, up)] == VoxelUnitModel::Legs && off[0] * off[0] + off[1] * off[1] + off[2] * off[2] <= reach * reach) return true;
					}
		}
		return false;
	};
	for (int step = 0; step < TubeTailClearSteps && touchesLegs(); ++step)
	{
		bend[1] -= Cell;
		tip[1] -= Cell;
	}
	float from[3], fromRadius;
	at(0, from, fromRadius);
	for (int k = 1; k <= Samples; ++k)
	{
		float to[3], toRadius;
		at(k, to, toRadius);
		fillCapsule(tube, from, to, (fromRadius + toRadius) * 0.5f);
		std::copy(to, to + 3, from);
		fromRadius = toRadius;
	}
	return tube;
}

/// Where a body with a big head on a narrow torso has its chin's end (the row its body starts: two below the
/// shoulders, where the arms' frames begin), or -1 for a body without (a soldier's head on its neck, a Muton's).
int chinEnd(const PartFrames &torso, const PartFrames &leftArm, const PartFrames &rightArm)
{
	int shoulders = -1;
	for (int row = 0; row < FrameSize && shoulders < 0; ++row)
	{
		for (const PartFrames *arm : { &leftArm, &rightArm })
		{
			if (arm->any && !runs(*arm, Front, row).empty()) { shoulders = row; break; }
		}
	}
	if (shoulders < 0) return -1;
	int headWidest = 0, torsoWidest = 0;
	for (int row = 0; row < FrameSize; ++row)
	{
		int width = 0;
		for (const auto &run : runs(torso, Front, row)) width += run.second - run.first + 1;
		if (row < shoulders) headWidest = std::max(headWidest, width);
		else if (row >= shoulders + 2 * VOXELSCALE) torsoWidest = std::max(torsoWidest, width);
	}
	return headWidest >= HeadWidthMin && torsoWidest > 0 && torsoWidest <= NarrowTorso * headWidest ? shoulders + 2 * VOXELSCALE : -1;
}

inline int luminance(const SDL_Color &colour)
{
	return (colour.r * 30 + colour.g * 59 + colour.b * 11) / 100;
}

/// Preserve the dome's painted transverse seam across the blind spot at
/// the crown. Under the rim use horizontal rings of the prevailing material
/// so hover sparks in the art do not become streaks across the hull.
void paintDome(VoxelUnitModel &model, const std::vector<int> &cells, int rim, const SDL_Color *palette)
{
	auto band = [rim](int cell) {
		const int row = cell % GridUp;
		return row < rim ? row : rim + (cell / GridUp) % GridAlong;
	};
	std::vector<std::array<unsigned, 256>> shades(rim + GridAlong);
	for (size_t k = 0; k < cells.size(); ++k)
		++shades[band(cells[k])][model.colours[k * 16]];

	std::vector<Uint8> paint(shades.size());
	for (int b = 0; b < (int)shades.size(); ++b)
	{
		const auto &counts = shades[b];
		const auto best = std::max_element(counts.begin() + 1, counts.end());
		if (!*best) continue;
		const int shade = (int)(best - counts.begin());
		if (b < rim)
		{
			const int shadow = std::min(shade + 2, shade | 15);
			paint[b] = (Uint8)(luminance(palette[shadow]) < luminance(palette[shade]) ? shadow : shade);
		}
		else
		{
			unsigned total = 0;
			for (unsigned n : counts) total += n;
			if (*best * 10 >= total * 7) paint[b] = (Uint8)shade;
		}
	}
	for (size_t k = 0; k < cells.size(); ++k)
	{
		const int b = band(cells[k]);
		const Uint8 shade = paint[b], was = model.colours[k * 16];
		if (!shade) continue;
		if (b >= rim && (shade / 16 != was / 16 || luminance(palette[was]) - luminance(palette[shade]) < 64)) continue;
		std::fill_n(model.colours.begin() + k * 16, 16, shade);
	}
}

/// A frame's solid drawing only (a big unit's: see makeModel): what's left of it where a 3x3 square of drawn pixels fits,
/// grown back by those squares; fine detail, a pixel or two wide (sparks, streaks), cleared.
void keepSolid(PartFrames &part)
{
	for (int d = 0; d < 8; ++d)
	{
		std::vector<Uint8> &frame = part.frame[d];
		std::vector<Uint8> core(FrameSize * FrameSize, 0), kept(FrameSize * FrameSize, 0);
		for (int row = 1; row < FrameSize - 1; ++row)
			for (int column = 1; column < FrameSize - 1; ++column)
			{
				bool full = true;
				for (int dy = -1; dy <= 1 && full; ++dy)
					for (int dx = -1; dx <= 1 && full; ++dx) full = frame[(row + dy) * FrameSize + column + dx] != 0;
				core[row * FrameSize + column] = full;
			}
		for (int row = 1; row < FrameSize - 1; ++row)
			for (int column = 1; column < FrameSize - 1; ++column)
			{
				if (!core[row * FrameSize + column]) continue;
				for (int dy = -1; dy <= 1; ++dy)
					for (int dx = -1; dx <= 1; ++dx) kept[(row + dy) * FrameSize + column + dx] = 1;
			}
		for (int i = 0; i < FrameSize * FrameSize; ++i) if (!kept[i]) frame[i] = 0;
	}
}

/// Each drawn pixel's shade the middle one of its own and its 8 neighbours' in the same palette block (as the body's
/// colours are smoothed, see makeModel; edges between colours stay): for the pieces added for views, painted straight
/// from the frames.
void smoothFrames(PartFrames parts[PartCount])
{
	for (int p = 0; p < PartCount; ++p)
	{
		if (!parts[p].any) continue;
		for (int d = 0; d < 8; ++d)
		{
			const std::vector<Uint8> before(parts[p].frame[d]);
			for (int row = 0; row < FrameSize; ++row)
				for (int column = 0; column < FrameSize; ++column)
				{
					const Uint8 colour = before[row * FrameSize + column];
					if (!colour) continue;
					int shades[9], count = 0;
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							const int c = column + dx, r = row + dy;
							if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize) continue;
							const Uint8 other = before[r * FrameSize + c];
							if (other && other / 16 == colour / 16) shades[count++] = other % 16;
						}
					if (count < 3) continue;
					std::nth_element(shades, shades + count / 2, shades + count);
					const Uint8 middle = (Uint8)(colour / 16 * 16 + shades[count / 2]);
					if (middle) parts[p].frame[d][row * FrameSize + column] = middle;
				}
		}
	}
}

/// The frames' outlines: a near black pixel with at most two near black neighbours (a line, not a black area such as
/// the Biodrone's dish) takes the colour most of its other neighbours have. Drawn in 2D at a silhouette's edges, they
/// would lie on the body's surface in 3D.
void removeOutlines(PartFrames parts[PartCount], const SDL_Color *palette)
{
	for (int p = 0; p < BodyParts; ++p)
	{
		if (!parts[p].any) continue;
		for (int d = 0; d < 8; ++d)
		{
			std::vector<Uint8> &frame = parts[p].frame[d];
			const std::vector<Uint8> before(frame);
			auto dark = [&](Uint8 colour) { return colour && luminance(palette[colour]) < NearBlack; };
			for (int row = 1; row < FrameSize - 1; ++row)
			{
				for (int column = 1; column < FrameSize - 1; ++column)
				{
					if (!dark(before[row * FrameSize + column])) continue;
					int darkAround = 0, found = 0;
					Uint8 around[8];
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							if (!dx && !dy) continue;
							const Uint8 colour = before[(row + dy) * FrameSize + column + dx];
							if (dark(colour)) ++darkAround;
							else if (colour) around[found++] = colour;
						}
					if (darkAround > 2 || !found) continue;
					Uint8 best = around[0];
					int bestCount = 0;
					for (int i = 0; i < found; ++i)
					{
						const int count = (int)std::count(around, around + found, around[i]);
						if (count > bestCount) { best = around[i]; bestCount = count; }
					}
					frame[row * FrameSize + column] = best;
				}
			}
		}
	}
}

/// Pushes the shades of every used palette block away from the unit's mean shade in that block (Contrast), but never
/// to near black from a colour that wasn't (some ramps, TFTD's dark greens, end in black).
void addContrast(PartFrames parts[PartCount], const SDL_Color *palette, int spriteHighlights)
{
	double sum[16] = {}, count[16] = {};
	for (int p = 0; p < PartCount; ++p)
	{
		if (!parts[p].any) continue;
		for (int d = 0; d < 8; ++d)
		{
			for (Uint8 colour : parts[p].frame[d]) if (colour) { sum[colour / 16] += colour % 16; count[colour / 16] += 1; }
		}
	}
	for (int p = 0; p < PartCount; ++p)
	{
		if (!parts[p].any) continue;
		for (int d = 0; d < 8; ++d)
		{
			for (Uint8 &colour : parts[p].frame[d])
			{
				if (!colour) continue;
				const int block = colour / 16;
				const double mean = sum[block] / count[block];
				int shade = (int)std::lround(std::clamp(mean + (colour % 16 - mean) * Contrast, 0.0, 15.0));
				const bool wasDark = luminance(palette[colour]) < NearBlack;
				while (!wasDark && shade != colour % 16 && luminance(palette[block * 16 + shade]) < NearBlack) shade += shade < colour % 16 ? 1 : -1;
				// Keep painted highlights on the specified body colours. Compare actual brightness
				// because mod palettes can order their shades differently. Shadows and items keep the boost.
				if (p < BodyParts && (spriteHighlights & (1 << block))
					&& luminance(palette[block * 16 + shade]) > luminance(palette[colour])) continue;
				colour = (Uint8)(block * 16 + shade);
				if (!colour) colour = 1; // (never the transparent colour)
			}
		}
	}
}

/// Turns the chosen points about the line through (ahead pivotAhead, up pivot) along the unit's right: feet forward for
/// a positive angle.
void swing(std::vector<float> &ahead, std::vector<float> &up, const std::vector<size_t> &chosen, float pivot, double angle, float pivotAhead = 0.0f)
{
	if (!angle || chosen.empty()) return;
	const float c = (float)std::cos(angle), s = (float)std::sin(angle);
	for (size_t k : chosen)
	{
		const float a = ahead[k] - pivotAhead, u = up[k] - pivot;
		ahead[k] = pivotAhead + a * c - u * s;
		up[k] = pivot + a * s + u * c;
	}
}

/// A pose of the walk: each thigh's swing (degrees; more, the foot forward) and knee's bend, each free arm's swing (more,
/// the hand forward), right then left; and the body's bob (voxels down).
struct WalkPose
{
	double thigh[2] = {}, knee[2] = {}, arm[2] = {};
	int bob = 0;
};

// Score the union and intersection while projecting. Count reference
// pixels once per frame, rather than rescanning the canvas for each trial.
struct WalkTarget
{
	const std::vector<Uint8> &frame;
	int ink;
	WalkTarget(const std::vector<Uint8> &f) : frame(f), ink((int)std::count_if(f.begin(), f.end(), [](Uint8 c) { return c != 0; })) {}
};

/// Compare a posed body or one separately drawn limb to its sprite.
/// Scratch storage is reused across every trial on the builder thread.
struct WalkMatch
{
	const VoxelUnitModel &model;
	size_t own;
	std::vector<Uint8> outline = std::vector<Uint8>(FrameSize * FrameSize);
	double score(const std::vector<float> &ahead, const std::vector<float> &up, Uint8 part,
		const WalkTarget &target, int direction)
	{
		if (!target.ink) return 0;
		int both = 0, either = target.ink;
		std::fill(outline.begin(), outline.end(), 0);
		for (size_t k = 0; k < own; k += 2)
		{
			if (part && model.part[k] != part) continue;
			float column, row, nearness;
			project(model.right[k], ahead[k], up[k], direction, false, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row);
			if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize) continue;
			const int i = r * FrameSize + c;
			if (outline[i]) continue;
			outline[i] = 1;
			if (target.frame[i]) ++both;
			else ++either;
		}
		return double(both) / either;
	}

	double operator()(const std::vector<float> &ahead, const std::vector<float> &up,
		Uint8 part, const WalkTarget (&targets)[2])
	{
		const double first = score(ahead, up, part, targets[0], WalkViews[0]);
		return first + score(ahead, up, part, targets[1], WalkViews[1]);
	}
};

bool changingOutline(const WalkFrames &frames)
{
	for (int view = 0; view < 2; ++view)
	{
		const auto &first = frames.legs[0][view];
		if (first.empty()) continue;
		for (const auto &phase : frames.legs)
		{
			const auto &frame = phase[view];
			if (frame.size() == first.size() && !std::equal(frame.begin(), frame.end(), first.begin(),
				[](Uint8 x, Uint8 y) { return bool(x) == bool(y); })) return true;
		}
	}
	return false;
}

/// A low-contrast or symmetric animal can fit the same silhouette on
/// every step, even with different joint angles. Check the actual motion.
bool lostStride(const VoxelUnitModel &model, const WalkFrames &frames)
{
	for (int t = 1; t < 8; ++t)
		if (model.walkAhead.positions[t] != model.walkAhead.positions[0] || model.walkUp.positions[t] != model.walkUp.positions[0]) return false;
	return changingOutline(frames);
}

/// Fit a quadruped or a walker whose silhouette changes into a bound.
bool animalWalk(VoxelUnitModel &model, const Routine &routine, const WalkFrames &frames,
	bool beast, const PartFrames *standing, WalkMatch &agreement)
{
	const size_t count = model.part.size(), own = agreement.own;
	// An upright animal may launch into a bound. Require a pronounced
	// change of aspect for most of its walk, not just one extended foot.
	auto bounds = [](const std::vector<Uint8> &frame) {
		int l = FrameSize, r = -1, t = FrameSize, b = -1;
		for (int i = 0; i < (int)frame.size(); ++i)
		{
			if (!frame[i]) continue;
			l = std::min(l, i % FrameSize); r = std::max(r, i % FrameSize);
			t = std::min(t, i / FrameSize); b = std::max(b, i / FrameSize);
		}
		struct Box { int width, height, bottom; float centre; };
		return Box{r - l + 1, b - t + 1, b, (l + r + 1) * 0.5f};
	};
	bool bounding = false, hopping = false;
	if (!beast && standing && frames.any && !frames.front[0].empty() && !routine.legsByWalk)
	{
		const auto rest = bounds(standing->frame[RightSide]);
		int wide = 0, horizontal = 0;
		for (const auto &phase : frames.legs)
		{
			const auto step = bounds(phase[0]);
			if (step.width > 1.5 * rest.width && step.height < rest.height) ++wide;
			if (step.height > 0 && step.width >= 0.8 * step.height) ++horizontal;
			if (step.height > 0 && step.bottom < FloorY - 2 * VOXELSCALE) hopping = true;
		}
		bounding = rest.width > 0 && rest.height > 2 * rest.width && wide >= 6 && horizontal >= 3;
		hopping = hopping && bounding; // Long, ground-hugging creatures keep the original stride.
	}
	if (!beast && !bounding) return false;
	float hip[4] = {}, ground = 1e9f;
	std::vector<size_t> leg[4];
	float middle[4] = {};
	int points[4] = {};
	for (size_t k = 0; k < count; ++k)
	{
		if (model.part[k] != VoxelUnitModel::Legs) continue;
		const int which = (model.right[k] > 0.0f ? 0 : 1) + (model.ahead[k] > 0.0f ? 0 : 2);
		leg[which].push_back(k);
		middle[which] += model.ahead[k];
		++points[which];
		hip[which] = std::max(hip[which], model.up[k]);
		ground = std::min(ground, model.up[k]);
	}
	// Independent front and hind pairs can trot or gather together.
	// Compare actual projections and prefer the natural trot on a tie.
	struct Stride { double front, rear, pitch; float lift; bool together; float shift = 0; };
	WalkCycle<Stride> cycle;
	if (ground == 1e9f) ground = *std::min_element(model.up.begin(), model.up.end());
	const float pivot = (*std::max_element(model.up.begin(), model.up.end()) + ground) * 0.5f;
	auto pose = [&](const Stride &stride, std::vector<float> &ahead, std::vector<float> &up) {
		ahead = model.ahead;
		up = model.up;
		for (int i = 0; i < 4; ++i)
		{
			if (!points[i]) continue;
			const double angle = (i < 2 ? stride.front : stride.rear) * (i % 2 && !stride.together ? -1 : 1);
			swing(ahead, up, leg[i], hip[i], angle * Pi / 180.0, middle[i] / points[i]);
		}
		const float c = (float)std::cos(stride.pitch * Pi / 180.0), sn = (float)std::sin(stride.pitch * Pi / 180.0);
		float lowest = 1e9f;
		for (size_t k = 0; k < own; ++k)
		{
			const float u = up[k] - pivot, a = ahead[k];
			ahead[k] = a * c + u * sn + stride.shift;
			up[k] = pivot + u * c - a * sn;
			// Keep the head upright during the bound. Blend at the neck so
			// the two surfaces still meet as the back extends.
			if (hopping)
			{
				const float neck = (pivot - ground) * 0.38f;
				const float weight = std::clamp(0.5f + (u - neck) / (3 * VOXELSCALE), 0.0f, 1.0f);
				ahead[k] += weight * (a * (1 - c) + (neck - u) * sn);
				up[k] += weight * ((u - neck) * (1 - c) + a * sn);
			}
			lowest = std::min(lowest, up[k]);
		}
		for (float &h : up) h += ground + stride.lift - lowest;
	};
	std::vector<float> ahead, up;
	for (int t = 0; t < 8; ++t)
	{
		const WalkTarget refs[] = {frames.legs[t][0], frames.legs[t][1]};
		const double angle = BeastSwing * std::cos(2.0 * Pi * t / 8.0);
		auto offer = [&](const Stride &stride, double bonus) {
			pose(stride, ahead, up);
			cycle.offer(t, stride, agreement(ahead, up, 0, refs) + bonus);
		};
		if (!hopping || !refs[0].ink || !refs[1].ink) offer({angle, -angle, 0, 0, false}, 0.012);
		if (!refs[0].ink || !refs[1].ink) continue;
		// A leap needs clear air below both projected feet. Otherwise
		// always put the lowest foot on the original contact plane.
		const int bottom = std::max(bounds(refs[0].frame).bottom, bounds(refs[1].frame).bottom);
		const float lift = std::clamp(float(FloorY - bottom - 1), 0.0f, 4.0f * VOXELSCALE);
		if (hopping)
		{
			// A bound has a compressed take-off and a simultaneous push from
			// both hind feet. Follow the side frame for lift and forward travel.
			const auto side = bounds(refs[0].frame);
			const float jump = std::clamp(float(FloorY - side.bottom - 1), 0.0f, 4.0f * VOXELSCALE);
			const float travel = std::clamp((side.centre - FloorX) / PixelsAcross, -2.0f * VOXELSCALE, 2.0f * VOXELSCALE);
			for (int pitch = 0; pitch <= 105; pitch += 15)
				for (double reach : {-25.0, 0.0, 35.0, 60.0})
					offer({reach, reach, double(pitch), jump, true, travel}, 0);
		}
		else if (bounding)
		{
			for (int pitch = 0; pitch <= 75; pitch += 15)
				for (double reach : {-25.0, 0.0, 25.0})
					offer({reach, reach, double(pitch), lift, true}, 0);
		}
		else
		{
			for (double front : {-BeastSwing, 0.0, BeastSwing})
				for (double rear : {-BeastSwing, 0.0, BeastSwing})
				{
					offer({front, rear, 0, lift, false}, 0);
					offer({front, rear, 0, lift, true}, 0);
				}
		}
	}
	const auto chosen = cycle.solve([](const Stride &a, const Stride &b) {
		auto square = [](double x) { return x * x; };
		return 0.000012 * (square(a.front - b.front) + square(a.rear - b.rear) + square(a.pitch - b.pitch))
			+ 0.006 * square((a.lift - b.lift) / VOXELSCALE) + (a.together == b.together ? 0 : 0.015);
	});
	// Smooth the joint angles, never the projected pixels. Keep the
	// two sides separate when a trot changes to a bound.
	for (int t = 0; t < 8; ++t)
	{
		Stride stride = chosen[t];
		auto smooth = [&](auto field) {
			return (chosen[(t + 7) % 8].*field + 2.0 * (stride.*field) + chosen[(t + 1) % 8].*field) * 0.25;
		};
		stride.front = smooth(&Stride::front);
		stride.rear = smooth(&Stride::rear);
		stride.pitch = smooth(&Stride::pitch);
		if (hopping) stride.shift = (float)smooth(&Stride::shift);
		stride.lift = (float)smooth(&Stride::lift);
		if (hopping) stride.lift = 0.5f * (stride.lift + chosen[t].lift);
		pose(stride, model.walkAhead.positions[t], model.walkUp.positions[t]);
	}
	if (lostStride(model, frames))
	{
		for (int t = 0; t < 8; ++t)
		{
			const double angle = 0.5 * BeastSwing * std::cos(2.0 * Pi * t / 8.0);
			pose({angle, -angle, chosen[t].pitch, chosen[t].lift, false, chosen[t].shift}, model.walkAhead.positions[t], model.walkUp.positions[t]);
		}
	}
	return true;
}

/// The walk's 8 poses of a standing body: each leg a thigh and a shin swung about the hip, the knee bending; the free arms
/// swung about the shoulders, not an arm holding an item (the game's frames hold it still); the body bobbing; the lowest
/// foot back on the ground. Each phase posed as the unit's walk frames show it, where it walks in frames of its own: the
/// stride (one thigh forward as much as the other back), the two knees, each free arm, and for a body drawn on one frame
/// the bob, whose outlines in the two views (WalkFrames) agree best with the frames'. Otherwise a stride of LegSwing either
/// way (the right leg forward at phase 0), the knee bending while its leg swings forward, the arms against the legs, the
/// routine's bob (see Routine).
/// LegSplit: where across the legs part (voxels right of the body's middle): the leg points right of it are the right
/// leg's, the rest the left's. 0 but for legs found by the walk (see walkLegsApart).
void makeWalk(VoxelUnitModel &model, const Routine &routine, bool leftHolds, bool rightHolds, const WalkFrames &frames, bool beast, float legSplit, const PartFrames *standing = nullptr)
{
	const size_t count = model.part.size(), own = std::min(count, model.addedFrom); // (the pieces added for a view: posed along, not fitted)

	if (!own) return;
	if (!beast && !routine.legsSwing && !routine.armsSwing &&
		std::all_of(std::begin(routine.bob), std::end(routine.bob), [](int b) { return b == 0; })) return;
	// A low shell travels level. Alternate the feet in diagonal pairs and
	// taper the stroke to zero at their roots so the pincers stay attached.
	if (routine.traits.raised && routine.whole && !routine.big && routine.legsSwing)
	{
		for (int t = 0; t < 8; ++t)
		{
			auto &ahead = model.walkAhead.positions[t], &up = model.walkUp.positions[t];
			ahead = model.ahead;
			up = model.up;
			const float stride = (float)std::cos(Pi * t / 4) * VOXELSCALE;
			const float lift = (float)std::sin(Pi * t / 4) * 0.6f * VOXELSCALE;
			for (size_t k = 0; k < count; ++k)
			{
				if (model.part[k] != VoxelUnitModel::Legs) continue;
				const float foot = std::clamp(1.0f - up[k] / (2 * VOXELSCALE), 0.0f, 1.0f);
				const float pair = model.right[k] * ahead[k] < 0 ? -foot : foot;
				ahead[k] += pair * stride;
				up[k] += std::max(0.0f, pair * lift);
			}
		}
		return;
	}
	WalkMatch agreement{model, own};
	if (animalWalk(model, routine, frames, beast, standing, agreement)) return;
	float hip = -1e9f, footStanding = 1e9f;
	for (size_t k = 0; k < own; ++k)
	{
		if (model.part[k] != VoxelUnitModel::Legs) continue;
		hip = std::max(hip, model.up[k]);
		footStanding = std::min(footStanding, model.up[k]);
	}
	const float knee = hip * 0.5f;
	const bool legs = hip > -1e8f && routine.legsSwing;
	const bool holds[2] = { rightHolds, leftHolds };
	const Uint8 armParts[2] = { VoxelUnitModel::RightArm, VoxelUnitModel::LeftArm };
	std::vector<size_t> leg[2], shin[2], arm[2];
	float shoulder[2] = { -1e9f, -1e9f };
	// Only iterate the points on the joint being tried. This inner loop
	// runs hundreds of times per body, so build the index lists once.
	for (size_t k = 0; k < count; ++k)
	{
		if (model.part[k] == VoxelUnitModel::Legs)
		{
			const int side = model.right[k] > legSplit ? 0 : 1;
			leg[side].push_back(k);
			if (model.up[k] < knee) shin[side].push_back(k);
		}
		for (int side = 0; side < 2; ++side)
		{
			if (model.part[k] != armParts[side]) continue;
			arm[side].push_back(k);
			if (k < own) shoulder[side] = std::max(shoulder[side], model.up[k]);
		}
	}
	// A pose's places (the body's points moved).
	auto posePoints = [&](const WalkPose &pose, std::vector<float> &ahead, std::vector<float> &up) {
		ahead = model.ahead;
		up = model.up;
		for (int side = 0; side < 2 && legs; ++side)
		{
			swing(ahead, up, shin[side], knee, -pose.knee[side] * Pi / 180.0);
			swing(ahead, up, leg[side], hip, pose.thigh[side] * Pi / 180.0);
		}
		for (int side = 0; side < 2; ++side)
		{
			if (routine.armsSwing && !holds[side] && shoulder[side] > -1e8f && pose.arm[side] != 0.0) swing(ahead, up, arm[side], shoulder[side], pose.arm[side] * Pi / 180.0);
		}
		float footNow = 1e9f;
		for (size_t k = 0; k < count; ++k)
		{
			if (model.part[k] != VoxelUnitModel::Legs) up[k] -= pose.bob * VOXELSCALE; // (the bob is in the frames' own pixels)
			else if (k < own) footNow = std::min(footNow, up[k]);
		}
		// OXCE already supplies the torso bob. Plant the feet without translating
		// the head or hands a second time when the knees bend. Blend the
		// correction up the leg to keep the hips attached.
		if (footNow < 1e8f)
		{
			const float delta = footStanding - footNow;
			if (!routine.whole && routine.humanoid && hip > footNow)
			{
				const float offset = -pose.bob * VOXELSCALE;
				const float stretch = std::max(-0.9f, (offset - delta) / (hip - footNow));
				for (size_t k = 0; k < count; ++k)
					if (model.part[k] == VoxelUnitModel::Legs)
						up[k] += delta + std::min(up[k] - footNow, hip - footNow) * stretch;
			}
			else for (float &height : up) height += delta;
		}
	};
	WalkCycle<WalkPose> gait;
	WalkCycle<double> arms[2];
	std::vector<float> ahead, up;
	for (int phase = 0; phase < 8; ++phase)
	{
		WalkPose pose;
		for (int side = 0; side < 2; ++side)
		{
			const double cycle = 2.0 * Pi * (phase / 8.0 + (side ? 0.5 : 0.0));
			pose.thigh[side] = LegSwing * std::cos(cycle);
			pose.knee[side] = KneeBend * std::max(0.0, -std::sin(cycle));
			pose.arm[side] = -ArmSwing * std::cos(cycle);
		}
		pose.bob = routine.bob[phase];
		const WalkTarget legFrames[] = {frames.legs[phase][0], frames.legs[phase][1]};
		const bool fit = frames.any && (legFrames[0].ink || legFrames[1].ink);
		if (fit && routine.whole)
		{
			double best = -1;
			for (int bob = -1; bob <= 2; ++bob)
			{
				WalkPose trial = pose;
				trial.bob = bob;
				posePoints(trial, ahead, up);
				const double score = agreement(ahead, up, 0, legFrames);
				if (score > best) { best = score; pose.bob = bob; }
			}
		}
		if (fit && legs)
		{
			for (int stride = -4; stride <= 4; ++stride)
				for (int right = 0; right <= 2; ++right)
					for (int left = 0; left <= 2; ++left)
					{
						WalkPose trial = pose;
						trial.thigh[0] = stride * 7.5;
						trial.thigh[1] = -trial.thigh[0];
						trial.knee[0] = right * 25.0;
						trial.knee[1] = left * 25.0;
						posePoints(trial, ahead, up);
						gait.offer(phase, trial, agreement(ahead, up, routine.whole ? 0 : VoxelUnitModel::Legs, legFrames));
					}
		}
		else gait.offer(phase, pose, 0);
	}
	// Silhouette agreement dominates. Prefer a continuous stride on close fits.
	auto square = [](double x) { return x * x; };
	auto poses = gait.solve([&](const WalkPose &a, const WalkPose &b) {
		// A whole-body score dilutes the leg signal with a large, static torso.
		const double weight = routine.whole ? 0.12 : 1.0;
		return weight * (0.000035 * square(a.thigh[0] - b.thigh[0])
			+ 0.000009 * (square(a.knee[0] - b.knee[0]) + square(a.knee[1] - b.knee[1])));
	});
	for (int side = 0; side < 2 && frames.any && routine.armsSwing; ++side)
	{
		if (holds[side] || shoulder[side] <= -1e8f) continue;
		for (int phase = 0; phase < 8; ++phase)
		{
			const WalkTarget refs[] = {frames.arms[phase][0][side], frames.arms[phase][1][side]};
			if (!refs[0].ink && !refs[1].ink) { arms[side].offer(phase, poses[phase].arm[side], 0); continue; }
			for (int swung = -4; swung <= 4; ++swung)
			{
				WalkPose trial = poses[phase];
				trial.arm[side] = swung * 7.5;
				posePoints(trial, ahead, up);
				arms[side].offer(phase, trial.arm[side], agreement(ahead, up, armParts[side], refs));
			}
		}
		const auto swing = arms[side].solve([&](double a, double b) { return 0.00002 * square(a - b); });
		for (int phase = 0; phase < 8; ++phase) poses[phase].arm[side] = swing[phase];
	}
	for (int phase = 0; phase < 8; ++phase)
	{
		posePoints(poses[phase], model.walkAhead.positions[phase], model.walkUp.positions[phase]);
	}
	// If smoothing hid a real stride, prefer each phase's best fit.
	if (legs && frames.any && lostStride(model, frames))
	{
		const auto independent = gait.solve([](const WalkPose &, const WalkPose &) { return 0.0; });
		for (int t = 0; t < 8; ++t)
		{
			auto pose = independent[t];
			for (int side = 0; side < 2; ++side) pose.arm[side] = poses[t].arm[side];
			posePoints(pose, model.walkAhead.positions[t], model.walkUp.positions[t]);
		}
	}
}

// ---- The unit table's "walk: frames" and "parts: colours", for a body drawn on one frame (see Routine::legsByWalk and
// Routine::colourParts): what its walk frames move ----

/// A walk frame is laid over the standing drawing seen the same way, shifted as the upper half of that drawing agrees
/// with it best (the bob, or the whole drawing drawn a pixel aside: up to WalkShiftAcross sprite pixels across and
/// WalkShiftUp up or down); a pixel drawn in the one and not in the other moves in that phase, and the walk moves it if
/// it does in WalkMovesLeast phases or more. (Colours alone change with the shading as a drawing is redrawn for each
/// phase: they are no movement.)
constexpr int WalkShiftAcross = 2, WalkShiftUp = 3, WalkMovesLeast = 2;
/// What the walk moves is the legs unless more than WalkTopMost of its moving pixels lie in the drawing's top third: the
/// whole body sways as it walks (XPiratez's Imp: an eighth to a fifth of them there; the 40k mod's Tyranid: none to one in
/// sixty).
/// Then, and where the walk moves under WalkMovingLeast sprite pixels, the legs are below WholeHip as ever.
constexpr float WalkTopMost = 0.05f;
constexpr int WalkMovingLeast = 8;
/// The legs' rows: from the lowest row with WalkRowLeast of the most moving pixels any row has, up, each with as many or
/// more; the highest is the hip (above it the walk moves no more than an arm's or a claw's edge). That lowest row lies
/// within WalkFeetReach of the drawing's height of its foot, or the walk moves no legs.
constexpr float WalkRowLeast = 0.25f, WalkFeetReach = 0.25f;
/// A leg's pixel, on the legs' rows: a pixel of the standing drawing that the walk moves, or that lies between two it
/// moves on its row no more than WalkFill sprite pixels apart, or that is of a stretch of its row's drawing no longer
/// than WalkRunMost sprite pixels which the walk moves at both ends (a leg's middle, drawn alike in every phase, its
/// edges moving).
constexpr int WalkFill = 4, WalkRunMost = 12;

/// The drawn rows of a frame, top and bottom; false if nothing is drawn.
bool drawnRows(const std::vector<Uint8> &frame, int &top, int &bottom)
{
	top = FrameSize; bottom = -1;
	for (int i = 0; i < (int)frame.size(); ++i) if (frame[i]) { top = std::min(top, i / FrameSize); bottom = std::max(bottom, i / FrameSize); }
	return bottom >= 0;
}

/// What a view's walk moves (see WalkMovesLeast), a byte a pixel: from the standing drawing seen that way and the walk's
/// 8 frames from there; false where a frame is missing or nothing is drawn.
bool walkMoving(const std::vector<Uint8> &stand, const std::vector<Uint8> *const walk[8], std::vector<Uint8> &moving)
{
	int top, bottom;
	if ((int)stand.size() != FrameSize * FrameSize || !drawnRows(stand, top, bottom)) return false;
	const int upper = top + (bottom - top + 1) / 2; // (the rows the shift is matched on)
	std::vector<Uint8> moves((size_t)FrameSize * FrameSize, 0);
	for (int phase = 0; phase < 8; ++phase)
	{
		const std::vector<Uint8> &frame = *walk[phase];
		if ((int)frame.size() != FrameSize * FrameSize || std::none_of(frame.begin(), frame.end(), [](Uint8 c) { return c != 0; })) return false;
		auto drawn = [&](int column, int row) { return column >= 0 && row >= 0 && column < FrameSize && row < FrameSize && frame[row * FrameSize + column] != 0; };
		int fewest = -1, shiftAcross = 0, shiftUp = 0;
		for (int dy = -WalkShiftUp; dy <= WalkShiftUp; ++dy)
			for (int dx = -WalkShiftAcross; dx <= WalkShiftAcross; ++dx)
			{
				int differ = 0;
				for (int row = 0; row < upper; ++row)
					for (int column = 0; column < FrameSize; ++column)
						differ += drawn(column - dx * VOXELSCALE, row - dy * VOXELSCALE) != (stand[row * FrameSize + column] != 0);
				// (the fewest differences; of shifts as good, the smallest)
				if (fewest < 0 || differ < fewest || (differ == fewest && std::abs(dx) + std::abs(dy) < std::abs(shiftAcross) + std::abs(shiftUp)))
				{
					fewest = differ; shiftAcross = dx; shiftUp = dy;
				}
			}
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if (drawn(column - shiftAcross * VOXELSCALE, row - shiftUp * VOXELSCALE) != (stand[row * FrameSize + column] != 0)) ++moves[row * FrameSize + column];
	}
	moving.assign((size_t)FrameSize * FrameSize, 0);
	for (int i = 0; i < FrameSize * FrameSize; ++i) moving[i] = moves[i] >= WalkMovesLeast;
	return true;
}

/// The legs in a view's standing drawing, by what its walk moves (see walkMoving, WalkTopMost, WalkRowLeast, WalkFill),
/// a byte a pixel; false where the walk moves no legs, the whole body swaying or nothing to read.
bool walkLegPixels(const std::vector<Uint8> &stand, const std::vector<Uint8> &moving, std::vector<Uint8> &legs)
{
	int top, bottom;
	if (!drawnRows(stand, top, bottom)) return false;
	const int height = bottom - top + 1;
	std::vector<int> count(FrameSize, 0);
	int total = 0, onTop = 0, most = 0;
	for (int i = 0; i < FrameSize * FrameSize; ++i)
	{
		if (!moving[i]) continue;
		++total;
		++count[i / FrameSize];
		if (i / FrameSize < top + height / 3) ++onTop;
	}
	for (int row = 0; row < FrameSize; ++row) most = std::max(most, count[row]);
	if (total < WalkMovingLeast * VOXELSCALE * VOXELSCALE || onTop > WalkTopMost * total) return false;
	int lowest = FrameSize - 1;
	while (lowest >= 0 && count[lowest] < WalkRowLeast * most) --lowest;
	if (lowest < 0 || lowest < bottom - WalkFeetReach * height) return false;
	int hip = lowest;
	while (hip > 0 && count[hip - 1] >= WalkRowLeast * most) --hip;
	legs.assign((size_t)FrameSize * FrameSize, 0);
	const int fill = WalkFill * VOXELSCALE, runMost = WalkRunMost * VOXELSCALE;
	for (int row = hip; row < FrameSize; ++row)
	{
		const Uint8 *moved = &moving[row * FrameSize], *drawn = &stand[row * FrameSize];
		auto movedAt = [&](int column) { return column >= 0 && column < FrameSize && moved[column]; };
		for (int column = 0; column < FrameSize; ++column)
		{
			if (!drawn[column]) continue;
			int left = -1, right = -1; // (the nearest moving pixels on either side, within reach)
			for (int c = column; c >= std::max(0, column - fill) && left < 0; --c) if (moved[c]) left = c;
			for (int c = column; c <= std::min(FrameSize - 1, column + fill) && right < 0; ++c) if (moved[c]) right = c;
			if (left >= 0 && right >= 0 && right - left <= fill) legs[row * FrameSize + column] = 1;
		}
		// (a stretch of the row's drawing moving at both ends, a leg's width or less: all of it)
		for (int first = 0; first < FrameSize;)
		{
			if (!drawn[first]) { ++first; continue; }
			int last = first;
			while (last + 1 < FrameSize && drawn[last + 1]) ++last;
			if (last - first + 1 <= runMost && (movedAt(first) || movedAt(first - 1)) && (movedAt(last) || movedAt(last + 1)))
				for (int column = first; column <= last; ++column) legs[row * FrameSize + column] = 1;
			first = last + 1;
		}
	}
	return true;
}

/// The legs of a body drawn on one frame that the unit table names "walk: frames", by what its walk moves: from the
/// front (its walk's frames seen from there, see WalkFrames::front) and, unless `frontOnly`, from its right side;
/// `legs[0]` the front's leg pixels, `legs[1]` the side's. False where either moves no legs (see walkLegPixels): the
/// legs are then below WholeHip as ever.
bool walkLegsOf(const PartFrames &whole, const WalkFrames &walks, bool frontOnly, std::vector<Uint8> legs[2])
{
	if (!walks.any) return false;
	const std::vector<Uint8> *front[8], *side[8];
	for (int phase = 0; phase < 8; ++phase)
	{
		front[phase] = &walks.front[phase];
		side[phase] = &walks.legs[phase][0]; // (WalkViews[0]: the right side)
	}
	std::vector<Uint8> moving;
	if (!walkMoving(whole.frame[Front], front, moving) || !walkLegPixels(whole.frame[Front], moving, legs[0])) return false;
	if (frontOnly) return true;
	return walkMoving(whole.frame[RightSide], side, moving) && walkLegPixels(whole.frame[RightSide], moving, legs[1]);
}

/// Whether a leg pixel of a view (see walkLegPixels) is where a point of the body is seen from there along the views'
/// slant, or a pixel beside it (a cube's middle may lie a pixel off its drawing: the carving forgives a drawing).
bool onWalkLegs(const std::vector<Uint8> &legs, int d, float right, float ahead, float up)
{
	float column, row, nearness;
	project(right, ahead, up, d, false, column, row, nearness);
	const int c = (int)std::floor(column), r = (int)std::floor(row);
	for (int dr = -VOXELSCALE; dr <= VOXELSCALE; ++dr)
		for (int dc = -VOXELSCALE; dc <= VOXELSCALE; ++dc)
		{
			const int x = c + dc, y = r + dr;
			if (x >= 0 && y >= 0 && x < FrameSize && y < FrameSize && legs[y * FrameSize + x]) return true;
		}
	return false;
}

/// Classify only the moving lower body. Two views must agree, and both
/// feet must survive. Keep explicit table entries even for asymmetric art.
/// Deliberately run after sculpting and painting so automatic inference
/// cannot change the standing shape, colours, held items or hit volume.
bool inferWalkingLegs(VoxelUnitModel &model, const std::vector<Uint8> masks[2], std::vector<Uint8> &original)
{
	std::vector<Uint8> proposal = model.part;
	size_t candidates = 0, moved = 0;
	float ground = 1e9f, feet[2] = { 1e9f, 1e9f };
	for (size_t k = 0; k < proposal.size(); ++k)
	{
		if (proposal[k] != VoxelUnitModel::Legs) continue;
		++candidates;
		ground = std::min(ground, model.up[k]);
		if (onWalkLegs(masks[0], Front, model.right[k], model.ahead[k], model.up[k])
			&& onWalkLegs(masks[1], RightSide, model.right[k], model.ahead[k], model.up[k]))
		{
			float &foot = feet[model.right[k] > 0.0f];
			foot = std::min(foot, model.up[k]);
			++moved;
		}
		else proposal[k] = VoxelUnitModel::Torso;
	}
	// A few isolated pixels, or a nearly identical split, are weak evidence.
	if (moved < 8 || moved * 10 > candidates * 9 || std::max(feet[0], feet[1]) > ground + VOXELSCALE) return false;
	original = std::move(model.part);
	model.part = std::move(proposal);
	return true;
}

/// Where across the legs found by the walk part (see makeWalk's legSplit): in the lower half of the legs, where they
/// stand apart, the middle of the widest gap across between their voxels, if it is a voxel or more wide; else the body's
/// middle.
float walkLegsApart(const VoxelUnitModel &model)
{
	float hip = -1e9f, foot = 1e9f;
	for (size_t k = 0; k < model.part.size(); ++k)
	{
		if (model.part[k] != VoxelUnitModel::Legs) continue;
		hip = std::max(hip, model.up[k]);
		foot = std::min(foot, model.up[k]);
	}
	std::vector<float> across;
	for (size_t k = 0; k < model.part.size(); ++k)
		if (model.part[k] == VoxelUnitModel::Legs && model.up[k] < (hip + foot) * 0.5f) across.push_back(model.right[k]);
	std::sort(across.begin(), across.end());
	float widest = 0.0f, split = 0.0f;
	for (size_t i = 1; i < across.size(); ++i)
		if (across[i] - across[i - 1] > widest) { widest = across[i] - across[i - 1]; split = (across[i] + across[i - 1]) * 0.5f; }
	return widest >= 1.0f * VOXELSCALE ? split : 0.0f;
}

/// Check both proposals on the front silhouette. Joint angles were
/// fitted to two other views, so this one can break ties independently.
double strideAgreement(const VoxelUnitModel &model, const WalkFrames &frames)
{
	WalkMatch match{model, std::min(model.addedFrom, model.part.size())};
	double total = 0;
	for (int t = 0; t < 8; ++t)
		total += match.score(model.aheadAt(t), model.upAt(t), 0, frames.front[t], Front);
	return total;
}

/// "parts: colours": a colour group (a block of 16 palette shades) is a part of its own if its walk views' standing
/// drawings (see WalkViews) draw ColourPartLeast sprite pixels of it or more in their legs' zone (below WholeHip of each
/// drawing's height), and its walk moves under ColourPartStill as large a share of those as of all the zone's pixels: a
/// shell, a tail, claws hanging there that the legs walk past (The X-Com Files' Spitter: its shell on its back, none of
/// it moving where three fifths of the rest there does). A part drawn in the legs' own colours stays a leg's: by colour,
/// the 40k mod's Obliterator's gun arm, flesh in its own colours but its metal the grey of its legs, came apart.
constexpr int ColourPartLeast = 12;
constexpr float ColourPartStill = 0.25f;

/// The colour groups of a body drawn on one frame that are parts of their own (see ColourPartLeast), a bit each.
Uint16 colourPartGroups(const PartFrames &whole, const WalkFrames &walks)
{
	if (!walks.any) return 0;
	int drawn[16] = {}, moved[16] = {}, allDrawn = 0, allMoved = 0;
	for (int view = 0; view < 2; ++view)
	{
		const int d = WalkViews[view];
		const std::vector<Uint8> *frames[8];
		for (int phase = 0; phase < 8; ++phase) frames[phase] = &walks.legs[phase][view];
		std::vector<Uint8> moving;
		int top, bottom;
		if (!walkMoving(whole.frame[d], frames, moving) || !drawnRows(whole.frame[d], top, bottom)) continue;
		const int zone = bottom + 1 - (int)(WholeHip * (bottom - top + 1));
		for (int i = std::max(0, zone) * FrameSize; i < FrameSize * FrameSize; ++i)
		{
			const Uint8 colour = whole.frame[d][i];
			if (!colour) continue;
			++drawn[colour >> 4];
			++allDrawn;
			if (moving[i]) { ++moved[colour >> 4]; ++allMoved; }
		}
	}
	Uint16 groups = 0;
	for (int group = 0; group < 16 && allDrawn; ++group)
	{
		if (drawn[group] < ColourPartLeast * VOXELSCALE * VOXELSCALE) continue;
		if ((float)moved[group] / drawn[group] < ColourPartStill * allMoved / allDrawn) groups |= (Uint16)(1u << group);
	}
	return groups;
}

/// A body's legs as "parts: colours" leaves them: a cube of a leg painted in a colour group that is a part of its own
/// (see colourPartGroups) is the body's, as a tail made apart is, and doesn't swing with the leg.
void keepColourParts(VoxelUnitModel &model, Uint16 groups)
{
	for (size_t k = 0; groups && k < model.part.size(); ++k)
		if (model.part[k] == VoxelUnitModel::Legs && (groups >> (model.colours[k * 16] >> 4) & 1)) model.part[k] = VoxelUnitModel::Torso;
}

/// Where the 8 frames of a part agree its middle is (right, ahead, up): the point whose projections come nearest the
/// middles of its pixels in each frame (least squares); false if fewer than 2 frames show it.
bool partMiddle(const PartFrames &part, float middle[3])
{
	double normal[3][3] = {}, sums[3] = {};
	int views = 0;
	for (int d = 0; d < 8; ++d)
	{
		double columns = 0.0, rows = 0.0;
		int count = 0;
		for (int row = 0; row < FrameSize; ++row)
		{
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!part.frame[d][row * FrameSize + column]) continue;
				columns += column + 0.5;
				rows += row + 0.5;
				++count;
			}
		}
		if (!count) continue;
		++views;
		// column - FloorX = right (cos - sin) + ahead (sin + cos); row - FloorY = (right (cos + sin) + ahead (sin - cos)) / 2 - up
		const double c = Turns[d].cosine, s = Turns[d].sine;
		const double equations[2][4] = { { c - s, s + c, 0.0, columns / count - FloorX }, { (c + s) / 2.0, (s - c) / 2.0, -1.0, rows / count - FloorY } };
		for (const auto &equation : equations)
		{
			for (int i = 0; i < 3; ++i)
			{
				for (int j = 0; j < 3; ++j) normal[i][j] += equation[i] * equation[j];
				sums[i] += equation[i] * equation[3];
			}
		}
	}
	if (views < 2) return false;
	auto determinant = [](const double m[3][3]) {
		return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	};
	const double whole = determinant(normal);
	if (std::abs(whole) < 1e-9) return false;
	for (int k = 0; k < 3; ++k)
	{
		double replaced[3][3];
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j) replaced[i][j] = j == k ? sums[i] : normal[i][j];
		middle[k] = (float)(determinant(replaced) / whole);
	}
	return true;
}

/// Where an item in hand is on the body: its middle (where its hand frames agree it is), its length (as its widest hand
/// frame draws it across: the inventory pictures draw a pistol nearly as big as a rifle), and its axes: along it from the
/// butt to the muzzle, across its picture to the picture's right (the magazine's side), and through it.
/// Upright: the item is drawn standing in the hand, taller than wide in every hand frame (a sword, a staff: see
/// placeItem); it is as long as it is drawn high, stands up, and one hand holds it at its lower end.
/// Straight: its picture's own long way is laid along it (see addItem): the pictures draw a staff or a spear from corner
/// to corner, and one stood in the hand, or laid the way its hand frames draw it, leant as its picture does.
/// Plate: an item standing in the hand that its hand frames draw broad from the front and the back and thin from the
/// sides (a shield): it stands with its picture's face ahead, the hand behind its middle.
struct ItemPlace
{
	float middle[3], length;
	float along[3], across[3], through[3];
	bool upright = false;
	bool plate = false;
	bool straight = false;
};
/// An item is drawn standing in the hand if its tallest hand frame is this many times as high as its widest is wide.
constexpr float ItemUpright = 1.5f;
/// An item's own length may lie inside the body for this many hundredths of it (looked at in ItemSamples places); one
/// deeper in is moved ahead, ItemOutMost voxels at most (see makeModel).
constexpr int ItemInBody = 30, ItemSamples = 16;
/// An arm coloured along its length (see makeModel) takes its colours in this many stretches from shoulder to hand.
constexpr int ArmBands = 10;
constexpr float ItemOutMost = 6.0f * VOXELSCALE;
/// An item standing in the hand is a plate if its front and back hand frames are each this many times as wide as the
/// wider of its two side frames.
constexpr float ItemPlate = 2.0f;
constexpr int ItemPlateFilled = 60;
/// A hand frame shows which way an item points if its drawing is this many times as long as it is wide; the frames'
/// own direction is taken for a melee weapon if it is this far (the cosine) from the way a gun would be held.
constexpr float ItemLong = 1.8f, ItemAxisAgree = 0.82f;

/// The way an item points, from its hand frames: the direction whose picture in each of the 8 views lies best along the
/// item's drawing there (each view's drawing has a long way: the direction it's spread widest in; the views that show
/// the item end on, a blob, say nothing). False if fewer than three views show it long. Its sign: ahead rather than
/// behind, then to the unit's left, then up (as a gun's muzzle is held). Length: how long the item is, voxels, where
/// the views show it.
bool itemAxis(const PartFrames &frames, float axis[3], float &length)
{
	double m[3][3] = {};
	int views = 0;
	struct Seen { double way[2], from, to; double p[2][3]; };
	std::vector<Seen> seen;
	for (int d = 0; d < 8; ++d)
	{
		double columns = 0.0, rows = 0.0;
		int count = 0;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if (frames.frame[d][row * FrameSize + column]) { columns += column; rows += row; ++count; }
		if (count < 4 * VOXELSCALE) continue;
		columns /= count; rows /= count;
		double xx = 0.0, xy = 0.0, yy = 0.0;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if (frames.frame[d][row * FrameSize + column]) { xx += (column - columns) * (column - columns); xy += (column - columns) * (row - rows); yy += (row - rows) * (row - rows); }
		xx /= count; xy /= count; yy /= count;
		const double turn = 0.5 * std::atan2(2.0 * xy, xx - yy), spread = std::sqrt((xx - yy) * (xx - yy) * 0.25 + xy * xy);
		const double longWay = (xx + yy) * 0.5 + spread, shortWay = std::max((xx + yy) * 0.5 - spread, 1.0 / 12.0 * VOXELSCALE * VOXELSCALE);
		if (longWay < ItemLong * ItemLong * shortWay) continue;
		Seen view;
		view.way[0] = std::cos(turn); view.way[1] = std::sin(turn);
		view.from = 1e9; view.to = -1e9;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if (frames.frame[d][row * FrameSize + column])
				{
					const double at = (column - columns) * view.way[0] + (row - rows) * view.way[1];
					view.from = std::min(view.from, at); view.to = std::max(view.to, at);
				}
		// (the view's picture of a step right, ahead and up: see project, along the slant)
		const Turn &t = Turns[d];
		const double p[2][3] = { { t.cosine - t.sine, t.sine + t.cosine, 0.0 }, { (t.cosine + t.sine) * 0.5, (t.sine - t.cosine) * 0.5, -1.0 } };
		std::copy(&p[0][0], &p[0][0] + 6, &view.p[0][0]);
		double along[3], beside[3];
		for (int i = 0; i < 3; ++i)
		{
			along[i] = p[0][i] * view.way[0] + p[1][i] * view.way[1];
			beside[i] = -p[0][i] * view.way[1] + p[1][i] * view.way[0];
		}
		const double weight = std::sqrt(longWay);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j) m[i][j] += weight * (along[i] * along[j] - beside[i] * beside[j]);
		seen.push_back(view);
		++views;
	}
	if (views < 3) return false;
	double shift = 0.0;
	for (const auto &row : m) for (double value : row) shift += std::abs(value);
	double v[3] = { 0.3, 0.8, 0.5 };
	for (int turn = 0; turn < 80; ++turn)
	{
		double next[3];
		for (int i = 0; i < 3; ++i) next[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2] + shift * v[i];
		const double size = std::sqrt(next[0] * next[0] + next[1] * next[1] + next[2] * next[2]);
		if (size < 1e-12) return false;
		for (int i = 0; i < 3; ++i) v[i] = next[i] / size;
	}
	if (v[1] - 0.6 * v[0] + 0.3 * v[2] < 0.0) for (double &value : v) value = -value;
	for (int i = 0; i < 3; ++i) axis[i] = (float)v[i];
	// as long as the views that see it well across draw it
	length = 0.0f;
	for (const Seen &view : seen)
	{
		const double column = view.p[0][0] * v[0] + view.p[0][1] * v[1] + view.p[0][2] * v[2], row = view.p[1][0] * v[0] + view.p[1][1] * v[1] + view.p[1][2] * v[2];
		const double shown = std::sqrt(column * column + row * row); // (pixels a voxel of it, in this view)
		if (shown >= 0.9) length = std::max(length, (float)((view.to - view.from) / shown));
	}
	return length > 0.0f;
}

/// Where an item in hand is, from its hand frames and how it's held: pointing ahead when aimed or held in one hand,
/// across the waist when held in both, its picture's right (the magazine's side) down; false if no frame shows it.
/// An item drawn standing in the hand (see ItemPlace::upright) stands up, its picture's top up. As long as its widest
/// frame is wide, laid across the waist for both hands as a rifle is, X-Com Files' greatsword was five cubes at the
/// chest, and the arms reaching for it lay folded inside the body: no arms, no sword (a player, GitHub issue #196,
/// "Picking up many melee weapons causes amputations").
/// A shield, drawn broad from the front and thin from the sides, stands with its face ahead (see ItemPlace::plate): laid
/// as a sword is, its edge ahead, X-Com Files' combat shield was "slanted as if trying to slice with blade, rather than
/// smack with front face ... sheild is very clearly with flat face outward in handobs" (a player, GitHub issue #208).
/// A melee weapon points the way its hand frames draw it (see itemAxis), where that is not the way a gun is held: a
/// katana drawn raised ahead lay across the waist as a rifle does (a player, GitHub issue #199: "most melees are a
/// bit janked ... Works REALLY well for guns").
bool placeItem(const PartFrames &frames, bool twoHanded, bool aiming, bool melee, ItemPlace &place)
{
	if (!frames.any || !partMiddle(frames, place.middle)) return false;
	int widest = 0, tallest = 0, wide[8] = {}, filled[8] = {};
	for (int d = 0; d < 8; ++d)
	{
		int left = FrameSize, right = -1, top = FrameSize, bottom = -1, drawn = 0;
		for (int row = 0; row < FrameSize; ++row)
		{
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!frames.frame[d][row * FrameSize + column]) continue;
				left = std::min(left, column);
				right = std::max(right, column);
				top = std::min(top, row);
				bottom = std::max(bottom, row);
				++drawn;
			}
		}
		widest = std::max(widest, right - left + 1);
		tallest = std::max(tallest, bottom - top + 1);
		wide[d] = std::max(0, right - left + 1);
		filled[d] = right >= left ? drawn * 100 / ((right - left + 1) * (bottom - top + 1)) : 0; // (of its box, in hundredths)
	}
	const int Back = (Front + 4) % 8;
	place.upright = tallest >= widest * ItemUpright;
	// (a plate: broad and tall from the front and the back, and solid there, most of its box drawn, not a staff with
	// sparks round it; thin from the sides; it need not be taller than wide)
	const int sideWide = std::max(wide[RightSide], wide[LeftSide]);
	place.plate = sideWide > 0 && std::min(wide[Front], wide[Back]) >= sideWide * ItemPlate && tallest >= std::min(wide[Front], wide[Back])
		&& std::min(wide[Front], wide[Back]) >= 5 * VOXELSCALE && std::min(filled[Front], filled[Back]) >= ItemPlateFilled;
	if (place.plate)
	{
		place.upright = true;
		place.length = std::max(1.0f, (float)(tallest - 1));
		// (its picture's top up, its right to the unit's left: from the front it is the picture)
		const float facing[3][3] = { { 0.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
		std::copy(facing[0], facing[0] + 3, place.along);
		std::copy(facing[1], facing[1] + 3, place.across);
		std::copy(facing[2], facing[2] + 3, place.through);
		return true;
	}
	if (place.upright)
	{
		place.length = std::max(1.0f, (float)(tallest - 1));
		// (Its picture's right ahead, its edge to the front, where the side frames draw it clearly broader than the
		// front ones; else turned half way, its picture's right ahead and to the unit's left: a blade the frames draw as
		// broad from the front as from the side shows its flat to both. Edge on to the front, a knife was one cube
		// thin there: "knives being missing", a player, GitHub issue #199.)
		const float c = 0.70710678f;
		const float standing[3][3] = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f } };
		const float turned[3][3] = { { 0.0f, 0.0f, 1.0f }, { -c, c, 0.0f }, { c, c, 0.0f } };
		const float (&axes)[3][3] = sideWide >= std::max(wide[Front], wide[Back]) + 2 * VOXELSCALE ? standing : turned;
		std::copy(axes[0], axes[0] + 3, place.along);
		std::copy(axes[1], axes[1] + 3, place.across);
		std::copy(axes[2], axes[2] + 3, place.through);
		place.straight = true;
		return true;
	}
	place.length = std::max(1.0f, (widest - 1) / PixelsAcross);
	const float c = (float)std::cos(ItemTilt * Pi / 180.0), s = (float)std::sin(ItemTilt * Pi / 180.0);
	const float ahead[3][3] = { { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, { 1.0f, 0.0f, 0.0f } };
	const float lying[3][3] = { { -c, 0.0f, s }, { -s, 0.0f, -c }, { 0.0f, 1.0f, 0.0f } };
	const float (&axes)[3][3] = twoHanded && !aiming ? lying : ahead;
	std::copy(axes[0], axes[0] + 3, place.along);
	std::copy(axes[1], axes[1] + 3, place.across);
	std::copy(axes[2], axes[2] + 3, place.through);
	// A melee weapon: the way its hand frames draw it, where they don't draw it held as a gun is.
	float drawn[3], drawnLength;
	if (melee && itemAxis(frames, drawn, drawnLength)
		&& std::abs(drawn[0] * place.along[0] + drawn[1] * place.along[1] + drawn[2] * place.along[2]) < ItemAxisAgree)
	{
		std::copy(drawn, drawn + 3, place.along);
		place.length = std::max(1.0f, drawnLength);
		place.straight = true;
		// (its picture's right, an edge or a hammer's head, as near down as may be; drawn pointing up or down: ahead)
		float down[3] = { drawn[2] * drawn[0], drawn[2] * drawn[1], drawn[2] * drawn[2] - 1.0f };
		float size = std::sqrt(down[0] * down[0] + down[1] * down[1] + down[2] * down[2]);
		if (size < 0.3f)
		{
			down[0] = -drawn[1] * drawn[0]; down[1] = 1.0f - drawn[1] * drawn[1]; down[2] = -drawn[1] * drawn[2];
			size = std::sqrt(down[0] * down[0] + down[1] * down[1] + down[2] * down[2]);
		}
		for (int i = 0; i < 3; ++i) place.across[i] = down[i] / size;
		place.through[0] = place.across[1] * place.along[2] - place.across[2] * place.along[1];
		place.through[1] = place.across[2] * place.along[0] - place.across[0] * place.along[2];
		place.through[2] = place.across[0] * place.along[1] - place.across[1] * place.along[0];
	}
	return true;
}

/// Where a hand holds an item: in both hands, the hand holding it near the butt and the other further along; in one,
/// near the butt and below the axis (a pistol's grip).
void gripOf(const ItemPlace &place, bool twoHanded, bool atButt, float hand[3])
{
	if (place.plate)
	{
		// (a plate: the hand behind its middle)
		for (int i = 0; i < 3; ++i) hand[i] = place.middle[i] - place.through[i] * 1.0f * VOXELSCALE;
		return;
	}
	twoHanded = twoHanded && !place.upright; // (an item standing in the hand: one hand, at its lower end, on its axis)
	const float along = place.length * ((twoHanded ? (atButt ? GripButt : GripFore) : GripOne) - 0.5f);
	const float below = twoHanded || place.upright ? 0.0f : place.length * GripBelow;
	for (int i = 0; i < 3; ++i) hand[i] = place.middle[i] + along * place.along[i] + below * place.across[i];
}

inline float distance3(const float a[3], const float b[3])
{
	return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

/// The length of (x, y). (Not std::hypot: on floats that is hypotf, which asks for glibc 2.35, and the release must
/// start on 2.34: see tools/portable/check.sh.)
inline float planeLength(float x, float y)
{
	return std::sqrt(x * x + y * y);
}

/// The distance from a point to the segment a - b, on a frame.
inline float segmentDistance(float x, float y, float ax, float ay, float bx, float by)
{
	const float abx = bx - ax, aby = by - ay, length2 = abx * abx + aby * aby;
	const float t = length2 > 1e-9f ? std::clamp(((x - ax) * abx + (y - ay) * aby) / length2, 0.0f, 1.0f) : 0.0f;
	return planeLength(x - (ax + t * abx), y - (ay + t * aby));
}

/// An arm's frames as its skeleton is fitted to them. A thin arm (a soldier's, a Sectoid's: two pixels) is drawn a
/// little differently in each of its 8 frames, so carving keeps next to nothing of it, and an arm reaching forward (a
/// pistol's, the rifle's) slants down the frontal frame, where the slices put it lower. So the arm is also given a
/// skeleton: a shoulder, an elbow and a hand, the elbow placed where the frames agree best. Each frame's drawn pixels
/// (their middles), and for every pixel of the frame how far the nearest drawn one is (up to ArmFarthest).
struct ArmFrames
{
	std::vector<float> columns[8], rows[8], distance[8];
	explicit ArmFrames(const PartFrames &part)
	{
		for (int d = 0; d < 8; ++d)
		{
			distance[d].assign(FrameSize * FrameSize, ArmFarthest);
			for (int row = 0; row < FrameSize; ++row)
			{
				for (int column = 0; column < FrameSize; ++column)
				{
					if (!part.frame[d][row * FrameSize + column]) continue;
					columns[d].push_back(column + 0.5f);
					rows[d].push_back(row + 0.5f);
					for (int y = std::max(0, row - 4); y <= std::min(FrameSize - 1, row + 4); ++y)
					{
						for (int x = std::max(0, column - 4); x <= std::min(FrameSize - 1, column + 4); ++x)
						{
							float &here = distance[d][y * FrameSize + x];
							here = std::min(here, planeLength((float)(x - column), (float)(y - row)));
						}
					}
				}
			}
		}
	}
	/// How badly a shoulder - elbow - hand line fits the frames: the line's points off the drawn arm, and the drawn arm
	/// away from the line (each capped, so that a frame drawing the arm differently doesn't rule).
	float cost(const float shoulder[3], const float elbow[3], const float hand[3]) const
	{
		float total = 0.0f;
		const float *joints[3] = { shoulder, elbow, hand };
		for (int d = 0; d < 8; ++d)
		{
			if (columns[d].empty()) continue;
			float column[3], row[3], nearness;
			for (int j = 0; j < 3; ++j) project(joints[j][0], joints[j][1], joints[j][2], d, false, column[j], row[j], nearness);
			float on = 0.0f;
			int samples = 0;
			for (int bone = 0; bone < 2; ++bone)
			{
				const float dx = column[bone + 1] - column[bone], dy = row[bone + 1] - row[bone];
				const int steps = std::max(2, (int)(planeLength(dx, dy) * 2.0f));
				for (int i = 0; i < steps; ++i)
				{
					const float t = i / (float)(steps - 1);
					const int x = std::clamp((int)std::floor(column[bone] + t * dx), 0, FrameSize - 1), y = std::clamp((int)std::floor(row[bone] + t * dy), 0, FrameSize - 1);
					const float off = distance[d][y * FrameSize + x];
					on += std::min(off * off, 9.0f);
					++samples;
				}
			}
			float cover = 0.0f;
			for (size_t i = 0; i < columns[d].size(); ++i)
			{
				const float off = std::min(segmentDistance(columns[d][i], rows[d][i], column[0], row[0], column[1], row[1]),
					segmentDistance(columns[d][i], rows[d][i], column[1], row[1], column[2], row[2]));
				cover += std::min(off * off, 16.0f);
			}
			total += on / samples + cover / columns[d].size();
		}
		return total;
	}
};

/// The top (or the bottom) of an arm's drawing as a point on the body: the frontal frame gives its right, and its height
/// less 0.7 of how far ahead it is; the near side frame (1 for the right arm, 5 for the left) how far ahead. False if
/// either frame is empty.
bool armEnd(const PartFrames &part, bool rightArm, bool top, float point[3])
{
	float columns[2], rows[2];
	const int views[2] = { Front, rightArm ? RightSide : LeftSide };
	for (int v = 0; v < 2; ++v)
	{
		int found = -1;
		for (int i = 0; i < FrameSize && found < 0; ++i)
		{
			const int row = top ? i : FrameSize - 1 - i;
			for (int column = 0; column < FrameSize && found < 0; ++column) if (part.frame[views[v]][row * FrameSize + column]) found = row;
		}
		if (found < 0) return false;
		float sum = 0.0f;
		int count = 0;
		for (int column = 0; column < FrameSize; ++column) if (part.frame[views[v]][found * FrameSize + column]) { sum += column + 0.5f; ++count; }
		columns[v] = sum / count;
		rows[v] = found + 0.5f;
	}
	point[0] = (FloorX - columns[0]) / PixelsAcross;
	point[1] = (rightArm ? columns[1] - FloorX : FloorX - columns[1]) / PixelsAcross;
	point[2] = FloorY + point[1] / PixelsAcross - rows[0];
	return true;
}

/// The elbow of an arm from the shoulder to the hand with two bones this long: of the circle of places it can be, the
/// one the frames agree with best (a little in favour of lower than halfway between shoulder and hand); halfway when the
/// hand is at the arm's full reach.
void placeElbow(const float shoulder[3], const float hand[3], float bone, const ArmFrames &frames, float elbow[3])
{
	float axis[3] = { hand[0] - shoulder[0], hand[1] - shoulder[1], hand[2] - shoulder[2] };
	const float reach = distance3(shoulder, hand);
	for (int i = 0; i < 3; ++i) elbow[i] = (shoulder[i] + hand[i]) * 0.5f;
	if (reach >= 2.0f * bone - 1e-3f || reach < 1e-3f) return;
	for (float &a : axis) a /= reach;
	// two ways square to the arm: across it level, and the third
	float side[3] = { axis[1], -axis[0], 0.0f };
	if (planeLength(side[0], side[1]) < 1e-4f) { side[0] = -axis[2]; side[1] = 0.0f; side[2] = axis[0]; }
	const float sideLength = std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
	for (float &a : side) a /= sideLength;
	const float other[3] = { axis[1] * side[2] - axis[2] * side[1], axis[2] * side[0] - axis[0] * side[2], axis[0] * side[1] - axis[1] * side[0] };
	const float radius = std::sqrt(bone * bone - reach * reach * 0.25f);
	float best = 1e30f;
	for (int k = 0; k < 36; ++k)
	{
		const float angle = (float)(2.0 * Pi * k / 36.0), c = std::cos(angle), s = std::sin(angle);
		float candidate[3];
		for (int i = 0; i < 3; ++i) candidate[i] = (shoulder[i] + hand[i]) * 0.5f + radius * (c * side[i] + s * other[i]);
		const float cost = frames.cost(shoulder, candidate, hand) + 0.3f * std::max(0.0f, candidate[2] - (shoulder[2] + hand[2]) * 0.5f);
		if (cost < best)
		{
			best = cost;
			std::copy(candidate, candidate + 3, elbow);
		}
	}
}

/// The arm's two bones' radii: the frames' pixels nearer each bone than the other over its drawn length is its width
/// (pixels, about 1.2 to a voxel), within ArmRadiusMin and ArmRadiusMax.
void armRadii(const ArmFrames &frames, const float shoulder[3], const float elbow[3], const float hand[3], float radius[2])
{
	float count[2] = {}, length[2] = {};
	const float *joints[3] = { shoulder, elbow, hand };
	for (int d = 0; d < 8; ++d)
	{
		if (frames.columns[d].empty()) continue;
		float column[3], row[3], nearness;
		for (int j = 0; j < 3; ++j) project(joints[j][0], joints[j][1], joints[j][2], d, false, column[j], row[j], nearness);
		for (size_t i = 0; i < frames.columns[d].size(); ++i)
		{
			const float upper = segmentDistance(frames.columns[d][i], frames.rows[d][i], column[0], row[0], column[1], row[1]);
			const float lower = segmentDistance(frames.columns[d][i], frames.rows[d][i], column[1], row[1], column[2], row[2]);
			count[upper <= lower ? 0 : 1] += 1.0f;
		}
		for (int bone = 0; bone < 2; ++bone) length[bone] += planeLength(column[bone + 1] - column[bone], row[bone + 1] - row[bone]) + 1.0f;
	}
	for (int bone = 0; bone < 2; ++bone) radius[bone] = std::clamp(count[bone] / std::max(length[bone], 1.0f) / 2.0f / 1.2f, ArmRadiusMin, ArmRadiusMax);
}

/// Fills the cells within a radius of the segment a - b.
void fillCapsule(std::vector<Uint8> &cells, const float a[3], const float b[3], float radius)
{
	auto range = [&](int axis, float from, int count, int &first, int &last) {
		first = std::max(0, (int)std::floor((std::min(a[axis], b[axis]) - radius - from) / Cell));
		last = std::min(count - 1, (int)std::ceil((std::max(a[axis], b[axis]) + radius - from) / Cell));
	};
	int across0, across1, along0, along1, up0, up1;
	range(0, AcrossFrom, GridAcross, across0, across1);
	range(1, AlongFrom, GridAlong, along0, along1);
	range(2, UpFrom, GridUp, up0, up1);
	const float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, length2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
	for (int across = across0; across <= across1; ++across)
		for (int along = along0; along <= along1; ++along)
			for (int up = up0; up <= up1; ++up)
			{
				const float point[3] = { cellRight(across) - a[0], cellAhead(along) - a[1], cellUp(up) - a[2] };
				const float t = length2 > 1e-9f ? std::clamp((point[0] * ab[0] + point[1] * ab[1] + point[2] * ab[2]) / length2, 0.0f, 1.0f) : 0.0f;
				const float off[3] = { point[0] - t * ab[0], point[1] - t * ab[1], point[2] - t * ab[2] };
				if (off[0] * off[0] + off[1] * off[1] + off[2] * off[2] <= radius * radius) cells[cellIndex(across, along, up)] = 1;
			}
}

/// Adds an item in hand to a body: its inventory picture given volume (cushion style, as the 3D view's weapon in hand:
/// each drawn pixel a column through its thickness, thicker inside its outline and rounded at its edges; only the
/// points on its surface kept), placed as its hand frames show it (see placeItem). The games draw an item standing up
/// in its picture, a gun's muzzle at the top. Its colours are the picture's, the same from every side.
void addItem(VoxelUnitModel &model, const HeldItem &held, const ItemPlace &place)
{
	if (held.picture.empty()) return;
	const int width = held.width, height = held.height;
	// How deep inside the picture's outline each drawn pixel is: 1 at the outline, up to 5.
	std::vector<int> depth(width * height, 0);
	std::vector<Uint8> inside(width * height);
	for (int i = 0; i < width * height; ++i) inside[i] = held.picture[i] != 0;
	auto at = [&](const std::vector<Uint8> &cells, int x, int y) { return x >= 0 && y >= 0 && x < width && y < height && cells[y * width + x]; };
	for (int step = 1; step <= 5; ++step)
	{
		std::vector<Uint8> deeper(width * height, 0);
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				if (!inside[y * width + x]) continue;
				depth[y * width + x] = step;
				deeper[y * width + x] = at(inside, x - 1, y) && at(inside, x + 1, y) && at(inside, x, y - 1) && at(inside, x, y + 1);
			}
		}
		inside.swap(deeper);
	}
	int top = height, bottom = -1, left = width, right = -1;
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			if (!held.picture[y * width + x]) continue;
			top = std::min(top, y); bottom = std::max(bottom, y);
			left = std::min(left, x); right = std::max(right, x);
		}
	}
	if (bottom < 0) return;
	const float *along = place.along, *across = place.across, *through = place.through, *middle = place.middle;
	// The picture's own measures: from a point on it, the way that is along the item (up the picture: the games draw an
	// item standing, a gun's muzzle at the top) and the way across it (to the picture's right), and how far it reaches
	// along and across. A long item drawn from corner to corner, where its place asks (ItemPlace::straight): along its
	// own long way, the way its pixels are spread widest, if that is ItemLong times its spread across.
	float origin[2] = { (left + right) * 0.5f, (float)bottom }, upWay[2] = { 0.0f, -1.0f }, reach = (float)(bottom - top), wideReach = (float)(right - left + 1);
	if (place.straight)
	{
		double columns = 0.0, rows = 0.0, xx = 0.0, xy = 0.0, yy = 0.0;
		int drawn = 0;
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x) if (held.picture[y * width + x]) { columns += x; rows += y; ++drawn; }
		columns /= drawn; rows /= drawn;
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x)
				if (held.picture[y * width + x]) { xx += (x - columns) * (x - columns); xy += (x - columns) * (y - rows); yy += (y - rows) * (y - rows); }
		const double turn = 0.5 * std::atan2(2.0 * xy, xx - yy), spread = std::sqrt((xx - yy) * (xx - yy) * 0.25 + xy * xy);
		const double longWay = (xx + yy) * 0.5 + spread, shortWay = std::max((xx + yy) * 0.5 - spread, drawn / 12.0);
		double way[2] = { std::cos(turn), std::sin(turn) };
		if (way[1] > 0.0) { way[0] = -way[0]; way[1] = -way[1]; }
		if (longWay >= ItemLong * ItemLong * shortWay && way[1] > -0.985)
		{
			double low = 1e9, high = -1e9, lowSide = 1e9, highSide = -1e9;
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
				{
					if (!held.picture[y * width + x]) continue;
					const double on = (x - columns) * way[0] + (y - rows) * way[1], beside = -(x - columns) * way[1] + (y - rows) * way[0];
					low = std::min(low, on); high = std::max(high, on); lowSide = std::min(lowSide, beside); highSide = std::max(highSide, beside);
				}
			const double sideMiddle = (lowSide + highSide) * 0.5;
			origin[0] = (float)(columns + low * way[0] - sideMiddle * way[1]);
			origin[1] = (float)(rows + low * way[1] + sideMiddle * way[0]);
			upWay[0] = (float)way[0]; upWay[1] = (float)way[1];
			reach = (float)(high - low);
			wideReach = (float)(highSide - lowSide + 1.0);
		}
	}
	const float rightWay[2] = { -upWay[1], upWay[0] };
	const float scale = place.length / std::max(1.0f, reach), thin = std::min(1.0f, scale / RifleScale);
	const float halfLength = reach * scale * 0.5f;
	// (The thickness is in the body's own measure whatever its fineness: on a fine body an item is half as thick in the
	// world as on a coarse one, slim as the owner chose it from pictures.)
	auto halfThickness = [&](int x, int y) { return x >= 0 && y >= 0 && x < width && y < height && depth[y * width + x] ? std::min(1.4f, 0.45f + 0.35f * depth[y * width + x]) * thin : 0.0f; };
	// The item fills the cells of the body's own grid (carried on past the grid's edges: a rifle reaches out of it):
	// little cubes side by side as the body's are, no gaps between them from any side. A cell is the item's when its
	// middle, in the item's own measures (along it, across it, through it), lies on a drawn pixel within the item's
	// thickness there, or within most of a cell of the picture's plane: a thin item is a cell thick at the least.
	const float *frame[3] = { along, across, through };
	float inverse[3][3]; // (rows: what a place off the item's middle is along, across and through it)
	{
		const float *u = frame[0], *v = frame[1], *w = frame[2];
		const float det = u[0] * (v[1] * w[2] - v[2] * w[1]) - u[1] * (v[0] * w[2] - v[2] * w[0]) + u[2] * (v[0] * w[1] - v[1] * w[0]);
		if (std::abs(det) < 1e-6f) return;
		const float cross[3][3] = { { v[1] * w[2] - v[2] * w[1], v[2] * w[0] - v[0] * w[2], v[0] * w[1] - v[1] * w[0] },
			{ w[1] * u[2] - w[2] * u[1], w[2] * u[0] - w[0] * u[2], w[0] * u[1] - w[1] * u[0] },
			{ u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] } };
		for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) inverse[r][c] = cross[r][c] / det;
	}
	// The box of cells round the item (its picture's corners, its greatest thickness).
	const float halfAcross = wideReach * 0.5f * scale * ItemSlim, thickest = 1.4f * thin * ItemSlim + Cell;
	float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
	for (int corner = 0; corner < 8; ++corner)
	{
		const float a = (corner & 1 ? 1.0f : -1.0f) * (halfLength + scale), c = (corner & 2 ? 1.0f : -1.0f) * (halfAcross + scale), t = (corner & 4 ? 1.0f : -1.0f) * thickest;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float cornerAt = middle[axis] + a * along[axis] + c * across[axis] + t * through[axis];
			low[axis] = std::min(low[axis], cornerAt); high[axis] = std::max(high[axis], cornerAt);
		}
	}
	const float from[3] = { AcrossFrom, AlongFrom, UpFrom };
	int first[3], size[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		first[axis] = (int)std::floor((low[axis] - from[axis]) / Cell) - 1;
		size[axis] = (int)std::floor((high[axis] - from[axis]) / Cell) + 2 - first[axis];
		if (size[axis] <= 0 || size[axis] > 4096) return;
	}
	if ((double)size[0] * size[1] * size[2] > 8e6) return;
	std::vector<Uint8> filled((size_t)size[0] * size[1] * size[2], 0);
	auto cellAt = [&](int i, int j, int k) -> Uint8 { return i >= 0 && j >= 0 && k >= 0 && i < size[0] && j < size[1] && k < size[2] ? filled[((size_t)i * size[1] + j) * size[2] + k] : 0; };
	for (int i = 0; i < size[0]; ++i)
		for (int j = 0; j < size[1]; ++j)
			for (int k = 0; k < size[2]; ++k)
			{
				const float off[3] = { from[0] + (first[0] + i + 0.5f) * Cell - middle[0], from[1] + (first[1] + j + 0.5f) * Cell - middle[1], from[2] + (first[2] + k + 0.5f) * Cell - middle[2] };
				const float a = inverse[0][0] * off[0] + inverse[0][1] * off[1] + inverse[0][2] * off[2];
				const float c = inverse[1][0] * off[0] + inverse[1][1] * off[1] + inverse[1][2] * off[2];
				const float t = inverse[2][0] * off[0] + inverse[2][1] * off[1] + inverse[2][2] * off[2];
				const float up = (a + halfLength) / scale, beside = c / (scale * ItemSlim);
				const int x = (int)std::lround(origin[0] + up * upWay[0] + beside * rightWay[0]), y = (int)std::lround(origin[1] + up * upWay[1] + beside * rightWay[1]);
				if (x < 0 || y < 0 || x >= width || y >= height) continue;
				const Uint8 colour = held.picture[y * width + x];
				if (colour && std::abs(t) <= std::max(halfThickness(x, y) * ItemSlim, Cell * 0.6f)) filled[((size_t)i * size[1] + j) * size[2] + k] = colour;
			}
	// (its surface: the cells with an empty one beside them)
	for (int i = 0; i < size[0]; ++i)
		for (int j = 0; j < size[1]; ++j)
			for (int k = 0; k < size[2]; ++k)
			{
				const Uint8 colour = cellAt(i, j, k);
				if (!colour || (cellAt(i - 1, j, k) && cellAt(i + 1, j, k) && cellAt(i, j - 1, k) && cellAt(i, j + 1, k) && cellAt(i, j, k - 1) && cellAt(i, j, k + 1))) continue;
				model.right.push_back(from[0] + (first[0] + i + 0.5f) * Cell);
				model.ahead.push_back(from[1] + (first[1] + j + 0.5f) * Cell);
				model.up.push_back(from[2] + (first[2] + k + 0.5f) * Cell);
				model.part.push_back(VoxelUnitModel::Item);
				model.colours.insert(model.colours.end(), 16, colour);
			}
}

/// How deep inside a picture's outline each drawn pixel is: 1 at the outline, up to most (0: not drawn).
std::vector<int> insideDepth(const std::vector<Uint8> &picture, int width, int height, int most)
{
	std::vector<int> depth(width * height, 0);
	std::vector<Uint8> inside(width * height);
	for (int i = 0; i < width * height; ++i) inside[i] = picture[i] != 0;
	auto at = [&](const std::vector<Uint8> &cells, int x, int y) { return x >= 0 && y >= 0 && x < width && y < height && cells[y * width + x]; };
	for (int step = 1; step <= most; ++step)
	{
		std::vector<Uint8> deeper(width * height, 0);
		bool any = false;
		for (int y = 0; y < height; ++y)
		{
			for (int x = 0; x < width; ++x)
			{
				if (!inside[y * width + x]) continue;
				depth[y * width + x] = step;
				any |= (deeper[y * width + x] = at(inside, x - 1, y) && at(inside, x + 1, y) && at(inside, x, y - 1) && at(inside, x, y + 1));
			}
		}
		if (!any) break;
		inside.swap(deeper);
	}
	return depth;
}

/// A picture without its near black pixels' blotches (the sprites' outlines, see NearBlack): each takes a drawn
/// neighbour's colour that isn't, if it has one.
std::vector<Uint8> withoutOutline(const std::vector<Uint8> &picture, int width, int height, const SDL_Color *palette)
{
	std::vector<Uint8> out = picture;
	auto dark = [&](Uint8 colour) { return luminance(palette[colour]) < NearBlack; };
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const Uint8 colour = picture[y * width + x];
			if (!colour || !dark(colour)) continue;
			for (int n = 0; n < 8; ++n)
			{
				static const int dx[8] = { 0, 0, -1, 1, -1, 1, -1, 1 }, dy[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };
				const int nx = x + dx[n], ny = y + dy[n];
				if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
				const Uint8 beside = picture[ny * width + nx];
				if (beside && !dark(beside)) { out[y * width + x] = beside; break; }
			}
		}
	}
	return out;
}

/// Fills a shape with the cells of the body's own grid (little cubes side by side, as the body's) in a box (low to
/// high: right, ahead, up) that colourAt gives a colour (0: empty; asked at each cell's middle); its surface kept, the
/// cells with an empty one beside them.
template <typename ColourAt>
void fillShape(VoxelUnitModel::FallShape &shape, const float low[3], const float high[3], ColourAt colourAt)
{
	const float from[3] = { AcrossFrom, AlongFrom, UpFrom };
	int first[3], size[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		first[axis] = (int)std::floor((low[axis] - from[axis]) / Cell);
		size[axis] = (int)std::floor((high[axis] - from[axis]) / Cell) + 1 - first[axis];
		if (size[axis] <= 0 || size[axis] > 4096) return;
	}
	if ((double)size[0] * size[1] * size[2] > 4e7) return;
	std::vector<Uint8> filled((size_t)size[0] * size[1] * size[2], 0);
	auto cellAt = [&](int i, int j, int k) -> Uint8 { return i >= 0 && j >= 0 && k >= 0 && i < size[0] && j < size[1] && k < size[2] ? filled[((size_t)i * size[1] + j) * size[2] + k] : 0; };
	for (int i = 0; i < size[0]; ++i)
		for (int j = 0; j < size[1]; ++j)
			for (int k = 0; k < size[2]; ++k)
				filled[((size_t)i * size[1] + j) * size[2] + k] = colourAt(from[0] + (first[0] + i + 0.5f) * Cell, from[1] + (first[1] + j + 0.5f) * Cell, from[2] + (first[2] + k + 0.5f) * Cell);
	for (int i = 0; i < size[0]; ++i)
		for (int j = 0; j < size[1]; ++j)
			for (int k = 0; k < size[2]; ++k)
			{
				const Uint8 colour = cellAt(i, j, k);
				if (!colour || (cellAt(i - 1, j, k) && cellAt(i + 1, j, k) && cellAt(i, j - 1, k) && cellAt(i, j + 1, k) && cellAt(i, j, k - 1) && cellAt(i, j, k + 1))) continue;
				shape.right.push_back(from[0] + (first[0] + i + 0.5f) * Cell);
				shape.ahead.push_back(from[1] + (first[1] + j + 0.5f) * Cell);
				shape.up.push_back(from[2] + (first[2] + k + 0.5f) * Cell);
				shape.colour.push_back(colour);
			}
}

/// A picture of the unit going down or lying, drawn as the map sees it (a death frame, or its corpse on the floor: the
/// unit facing the camera, direction Front, along the isometric slant), given volume: the picture thrown along the
/// view onto a slab through the unit's feet, leaning back by an angle (0 upright, 90 flat on the floor) and, in front
/// of the feet, onto the floor (what the picture draws below the feet lies there); thicker inside the picture's outline
/// and rounded at its edges (as an item's, see addItem), up to halfMost either side, its underside on the floor as it
/// lies. Seen as the map sees it, it is the picture; from elsewhere it has the picture's volume.
void fallRelief(VoxelUnitModel::FallShape &shape, const std::vector<Uint8> &picture, float degrees, float halfMost)
{
	const std::vector<int> depth = insideDepth(picture, FrameSize, FrameSize, (int)std::ceil(halfMost) + 1);
	int left = FrameSize, right = -1, top = FrameSize, bottom = -1;
	for (int y = 0; y < FrameSize; ++y)
		for (int x = 0; x < FrameSize; ++x)
			if (picture[y * FrameSize + x]) { left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y); }
	if (right < 0) return;
	const float c = (float)std::cos(degrees * Pi / 180.0), s = (float)std::sin(degrees * Pi / 180.0);
	// The box looked through: no wider than the picture (direction Front: a column is the unit's right, turned about,
	// times PixelsAcross), and no farther ahead or behind than a point can lie that the view throws onto one of the
	// picture's rows (a row is the floor's, and RowsAhead more for each voxel ahead, less one for each up) and that is
	// within the slab or on the floor in front of the feet. (Most of the grid is neither: the whole of it was looked
	// through for every shape, the better part of a body's making.)
	const float RowsAhead = 0.70710678f; // (direction Front, read along the slant: see project)
	const float upMost = std::min((float)FloorY, std::max(0.0f, (float)(FloorY - top)) + 2.0f * halfMost + 2.0f);
	float behind = std::max(-FrameSize * 0.75f, (top - FloorY) / RowsAhead - 2.0f), before = std::min(FrameSize * 0.75f, (bottom + 1 - FloorY + upMost) / RowsAhead + 2.0f);
	if (c > 0.2f)
	{
		// (within the slab: off its middle plane by no more than twice halfMost ahead, halfMost behind; or on the floor)
		behind = std::max(behind, (-halfMost - upMost * s) / c - 2.0f);
		before = std::min(before, std::max(2.0f * halfMost / c, (bottom + 1 - FloorY + halfMost) / RowsAhead) + 2.0f);
	}
	const float low[3] = { -(right + 1 - FloorX) / PixelsAcross, behind, 0.0f };
	const float high[3] = { -(left - 1 - FloorX) / PixelsAcross, before, upMost };
	fillShape(shape, low, high, [&](float across, float along, float up) -> Uint8 {
		// (off the slab's middle plane: ahead of it upright, above it lying)
		const float off = along * c + up * s;
		const bool onFloor = along > 0.0f && up <= halfMost;
		if (!onFloor && (off > 2.0f * halfMost || off < -halfMost)) return 0;
		float column, row, nearness;
		project(across, along, up, Front, false, column, row, nearness);
		const int x = (int)std::floor(column), y = (int)std::floor(row);
		if (x < 0 || y < 0 || x >= FrameSize || y >= FrameSize) return 0;
		const Uint8 colour = picture[y * FrameSize + x];
		if (!colour) return 0;
		const float half = std::max(Cell * 0.6f, std::min(halfMost, 0.2f * VOXELSCALE + 0.8f * depth[y * FrameSize + x]));
		// (upright: half either side of the plane; lying: from the floor up; in front of the feet: on the floor)
		return (off <= half * (1.0f + s) && off >= -half * (1.0f - s)) || (onFloor && up <= half) ? colour : 0;
	});
}

/// The body lying: its corpse's inventory picture laid on the floor (the picture's top away behind the unit, where
/// its head came down), as long as length, given volume as an item's: thicker inside the picture's outline, rounded at
/// its edges, up to highMost off the floor.
void lyingShape(VoxelUnitModel::FallShape &shape, const HeldItem &lying, float length, float highMost)
{
	const int width = lying.width, height = lying.height;
	int top = height, bottom = -1, left = width, right = -1;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
			if (lying.picture[y * width + x]) { top = std::min(top, y); bottom = std::max(bottom, y); left = std::min(left, x); right = std::max(right, x); }
	if (bottom < 0) return;
	const float scale = length / std::max(4, std::max(bottom - top, right - left) + 1);
	const float middleX = (left + right + 1) * 0.5f, middleY = (top + bottom + 1) * 0.5f;
	const std::vector<int> depth = insideDepth(lying.picture, width, height, (int)std::ceil(highMost / scale) + 1);
	const float low[3] = { (left - middleX) * scale, (top - middleY) * scale, 0.0f };
	const float high[3] = { (right + 1 - middleX) * scale, (bottom + 1 - middleY) * scale, highMost };
	fillShape(shape, low, high, [&](float across, float along, float up) -> Uint8 {
		const int x = (int)std::floor(middleX - across / scale), y = (int)std::floor(middleY + along / scale);
		if (x < 0 || y < 0 || x >= width || y >= height || up < 0.0f) return 0;
		const Uint8 colour = lying.picture[y * width + x];
		if (!colour) return 0;
		return up <= std::max(Cell * 1.2f, std::min(highMost, (depth[y * width + x] - 0.3f) * scale * LyingRound)) ? colour : 0;
	});
}

/// A solid cell only where there is a visible cube. Shared by falling bodies
/// and flying insects so shots can pass through the gaps between them.
void shapeHits(VoxelUnitModel::FallShape &shape)
{
	if (shape.colour.empty()) return;
	const std::vector<float> *place[3] = { &shape.right, &shape.ahead, &shape.up };
	int high[3];
	for (int i = 0; i < 3; ++i)
	{
		const auto ends = std::minmax_element(place[i]->begin(), place[i]->end());
		shape.hitFrom[i] = (int)std::floor(*ends.first);
		high[i] = (int)std::floor(*ends.second);
		shape.hitSize[i] = high[i] - shape.hitFrom[i] + 1;
	}
	shape.hits.assign((size_t)shape.hitSize[0] * shape.hitSize[1] * shape.hitSize[2], 0);
	for (size_t k = 0; k < shape.colour.size(); ++k)
	{
		const int x = (int)std::floor(shape.right[k]) - shape.hitFrom[0], y = (int)std::floor(shape.ahead[k]) - shape.hitFrom[1], z = (int)std::floor(shape.up[k]) - shape.hitFrom[2];
		shape.hits[((size_t)x * shape.hitSize[1] + y) * shape.hitSize[2] + z] = 1;
	}
}

/// A wreck takes its picture's colours this deep under the skin the picture shows, voxels (see makeFalls).
constexpr float WreckSkinDepth = 1.5f * VOXELSCALE;
/// The fall a body takes: a shape for each of its death frames in turn (each frame's own picture given volume, upright
/// while the picture stands tall, laid back as it gets low: the body goes down as its sprite does, not as a plank
/// tipping over), then the body
/// lying: its corpse's inventory picture laid on the floor and given volume (or, without one, its corpse's picture on
/// the map's floor). The owner: "deaths should not be like planks! The body should organically collapse like in
/// sprites - and the death should be like a dead body sprite (in equipment menu - just voxelised to give volume!)".
void makeFalls(VoxelUnitModel &model, const std::vector<std::vector<Uint8>> &deaths, const std::vector<Uint8> &corpse, const HeldItem &lying, const SDL_Color *palette, bool big, bool hull,
	bool animal = false, float tallest = 0.0f)
{
	// The standing body's height and depth: the fall's shapes are as thick as it stood deep, and it lies as long as it
	// stood tall (not much longer than its tile: it lies in the tile's middle, not through the walls round it).
	// (An animal, a unit the table names a beast or gives legs: as long as it was big. One longer or broader than tall,
	// a spider, a dog, lies as long as that. As long as it stood tall, a spider twelve voxels long was a corpse of
	// six: "some corpse items ... like spiders ... seem to MASSIVELY deflate on death", a player, GitHub issue #231.)
	float top = 0.0f, back = 1e9f, fore = -1e9f, least[2] = { 1e9f, 1e9f }, most[2] = { -1e9f, -1e9f };
	for (size_t k = 0; k < std::min(model.part.size(), model.addedFrom); ++k)
	{
		if (model.part[k] == VoxelUnitModel::Item) continue;
		top = std::max(top, model.up[k]);
		least[0] = std::min(least[0], model.right[k]); most[0] = std::max(most[0], model.right[k]);
		least[1] = std::min(least[1], model.ahead[k]); most[1] = std::max(most[1], model.ahead[k]);
		if (model.part[k] == VoxelUnitModel::Torso) { back = std::min(back, model.ahead[k]); fore = std::max(fore, model.ahead[k]); }
	}
	const float halfMost = std::clamp((fore - back) * 0.5f, 1.5f * VOXELSCALE, 3.5f * VOXELSCALE);
	const float length = std::min(animal ? std::max({ top, most[0] - least[0], most[1] - least[1] }) : top, LyingLongest * VOXELSCALE);
	// How tall a frame's picture stands, of the standing height.
	auto tallOf = [&](const std::vector<Uint8> &death) {
		int topRow = FrameSize;
		for (int i = 0; i < FrameSize * FrameSize && topRow == FrameSize; ++i) if (death[i]) topRow = i / FrameSize;
		return top > 0.0f ? (FloorY - topRow) / top : 1.0f;
	};
	// (a "death" that ends standing isn't a fall: the Zombie's, a Chryssalid rising out of it; its shapes stay upright)
	const bool goesDown = !deaths.empty() && tallOf(deaths.back()) < FallUpright;
	float lean = 0.0f;
	for (size_t frame = 0; frame < deaths.size(); ++frame)
	{
		const auto &death = deaths[frame];
		// How far back the frame's slab leans: a little more each frame (the last frames draw the body on the floor, as
		// the map sees it), and more once its picture has come low; never back up.
		if (goesDown) lean = std::max({ lean, FallMostLean * std::clamp((FallUpright - tallOf(death)) / (FallUpright - FallFlat), 0.0f, 1.0f), FallLastLean * (frame + 1) / deaths.size() });
		VoxelUnitModel::FallShape shape;
		fallRelief(shape, withoutOutline(death, FrameSize, FrameSize, palette), lean, halfMost);
		if (!shape.colour.empty()) model.falls.push_back(std::move(shape));
	}
	VoxelUnitModel::FallShape down;
	if (!lying.picture.empty())
	{
		HeldItem clean = lying;
		clean.picture = withoutOutline(lying.picture, lying.width, lying.height, palette);
		lyingShape(down, clean, length, halfMost * 1.6f);
	}
	// A big unit's wreck is its own body (the owner: "It should be the same cyberdisc with a hole on top sitting on the
	// ground", "They should reuse the body and compare with downed sprite. General shape should stay the same"): set
	// down on the ground (a hull that hovered: down to its widest row, what its drawings' outlines left under the rim
	// being under the ground then), made as much lower as its wreck's picture stands lower than its own, and painted as
	// that picture shows it from the map's side: its dents and holes on the body it had, the body's own colours where
	// the picture has none.
	if (big && !corpse.empty())
	{
		const size_t own = std::min(model.part.size(), model.addedFrom);
		std::vector<int> wide(GridUp, 0);
		float standsFrom = 1e9f, highest = 0.0f; // (the top row of its own picture from the map's side, and its top)
		for (size_t k = 0; k < own; ++k)
		{
			if (model.part[k] == VoxelUnitModel::Item) continue;
			const int level = (int)std::floor((model.up[k] - UpFrom) / Cell);
			if (level >= 0 && level < GridUp) ++wide[level];
			float column, row, nearness;
			project(model.right[k], model.ahead[k], model.up[k], Front, false, column, row, nearness);
			standsFrom = std::min(standsFrom, row);
			highest = std::max(highest, model.up[k]);
		}
		const int rim = (int)(std::max_element(wide.begin(), wide.end()) - wide.begin());
		const float drop = hull ? std::max(0.0f, std::floor((cellUp(rim) - 1.0f * VOXELSCALE) / Cell) * Cell) : 0.0f; // (whole cells: the cubes stay on the grid)
		int wreckFrom = FrameSize;
		for (int i = 0; i < FrameSize * FrameSize && wreckFrom == FrameSize; ++i) if (corpse[i]) wreckFrom = i / FrameSize;
		const float tall = std::max(1.0f, highest - drop), lost = std::max(0.0f, wreckFrom - standsFrom - drop);
		// (and at most tallest high, if that is said: see WreckTallest)
		const float squash = std::min(std::clamp((tall - lost) / tall, WreckLowest, animal ? AnimalWreckMost : 1.0f), tallest > 0.0f ? tallest / tall : 1.0f);
		std::unordered_set<long long> taken; // (two cubes pressed into one cell are one)
		for (size_t k = 0; k < own; ++k)
		{
			if (model.part[k] == VoxelUnitModel::Item || model.up[k] - drop < 0.0f) continue;
			const float up = (std::floor((model.up[k] - drop) * squash / Cell) + 0.5f) * Cell;
			const long long cell = ((long long)std::lround(model.right[k] / Cell * 2.0f) + 100000) * 1000000000000LL
				+ ((long long)std::lround(model.ahead[k] / Cell * 2.0f) + 100000) * 1000000LL + (long long)std::lround(up / Cell * 2.0f) + 100000;
			if (!taken.insert(cell).second) continue;
			down.right.push_back(model.right[k]);
			down.ahead.push_back(model.ahead[k]);
			down.up.push_back(up);
			down.colour.push_back(model.colours[k * 16]);
		}
		// (The picture only on the skin it shows: the wreck's nearest cubes on each of its pixels, from the map's side.
		// Thrown through the whole wreck, each pixel ran on down the far side and along the sides as a streak: the
		// owner's photo of a downed Cyberdisc, "vertical stripes". The rest keeps the body's own colours.)
		std::vector<float> skin((size_t)FrameSize * FrameSize + 1, -1e9f);
		auto pixelOf = [&](size_t k, float &nearness) -> size_t {
			float column, row;
			project(down.right[k], down.ahead[k], down.up[k], Front, false, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row);
			return c >= 0 && r >= 0 && c < FrameSize && r < FrameSize ? (size_t)r * FrameSize + c : (size_t)FrameSize * FrameSize;
		};
		for (size_t k = 0; k < down.colour.size(); ++k)
		{
			float nearness;
			float &nearest = skin[pixelOf(k, nearness)];
			nearest = std::max(nearest, nearness);
		}
		for (size_t k = 0; k < down.colour.size(); ++k)
		{
			float nearness;
			const size_t pixel = pixelOf(k, nearness);
			if (pixel < (size_t)FrameSize * FrameSize && corpse[pixel] && nearness >= skin[pixel] - WreckSkinDepth) down.colour[k] = corpse[pixel];
		}
	}
	if (down.colour.empty() && !corpse.empty()) fallRelief(down, withoutOutline(corpse, FrameSize, FrameSize, palette), 90.0f, halfMost * 0.8f);
	if (!down.colour.empty()) model.falls.push_back(std::move(down));
	for (auto &shape : model.falls) shapeHits(shape);
}

/// The part each frame pixel shows, as the game lays the parts over each other (composite: its colour there is the top
/// part's), for each direction; for a unit without one (drawn on one frame, a big unit's tiles), the first drawn there of
/// the items, the arms, the torso and the legs. -1 where nothing is drawn.
void partsOnTop(const PartFrames parts[PartCount], const std::vector<Uint8> composite[8], std::vector<int> onTop[8])
{
	const int preference[PartCount] = { RightItem, LeftItem, 2, 1, 0, 3 }; // (2 the right arm, 1 the left, 0 the torso, 3 the legs)
	for (int d = 0; d < 8; ++d)
	{
		onTop[d].assign(FrameSize * FrameSize, -1);
		for (int i = 0; i < FrameSize * FrameSize; ++i)
		{
			const Uint8 shown = composite[d].empty() ? 0 : composite[d][i];
			for (int p : preference)
			{
				if (!parts[p].any || !parts[p].frame[d][i]) continue;
				if (onTop[d][i] < 0) onTop[d][i] = p;
				if (shown && parts[p].frame[d][i] == shown)
				{
					onTop[d][i] = p;
					break;
				}
			}
		}
	}
}

/// A point on the line of sight of a frame's pixel (column, row: a place on the frame) in direction d's view, at a
/// nearness to the camera (see project): to the body's right, ahead and up. Level: the frame read as a picture taken
/// at the unit's height; else along the isometric view's slant.
inline void unproject(float column, float row, float nearness, int d, bool level, float &right, float &ahead, float &up)
{
	// (x - y and x + y on the map, and the height, from the projection)
	const float difference = column - FloorX;
	level = level && !SlantOnly;
	const float sum = level ? nearness : (nearness + (row - FloorY)) / 1.5f;
	const float x = (sum + difference) * 0.5f, y = (sum - difference) * 0.5f;
	up = level ? FloorY + tileFloorRows(x, y) - row : sum * 0.5f - (row - FloorY);
	right = x * Turns[d].cosine + y * Turns[d].sine;
	ahead = x * Turns[d].sine - y * Turns[d].cosine;
}

/// The colour slot (and the bit of VoxelUnitModel::views) of a view: direction d, level or slanted.
inline int viewSlot(int d, bool level)
{
	return (level ? 0 : 8) + d;
}

/// Whether a frame pixel is drawn (some part shows there; see partsOnTop): column, row a place on direction d's frame.
inline bool drawnAt(const std::vector<int> onTop[8], int d, float column, float row)
{
	const int c = (int)std::floor(column), r = (int)std::floor(row);
	return c >= 0 && r >= 0 && c < FrameSize && r < FrameSize && onTop[d][r * FrameSize + c] >= 0;
}

/// The views (bits as VoxelUnitModel::views) whose drawing a place of the body falls inside: right, ahead, up.
Uint16 viewsAt(const std::vector<int> onTop[8], float right, float ahead, float up)
{
	Uint16 views = 0;
	for (int reading = 0; reading < 2; ++reading)
	{
		for (int d = 0; d < 8; ++d)
		{
			float column, row, nearness;
			project(right, ahead, up, d, reading == 1, column, row, nearness);
			if (drawnAt(onTop, d, column, row)) views |= (Uint16)(1u << viewSlot(d, reading == 1));
		}
	}
	return views;
}

/// What a shot meets (see VoxelUnitModel::hits): the body's solid cells (owner: its filled half voxel cells, the inside
/// too) and the pieces added for views, not the items in its hands, in whole voxels; each the views it shows in (a cell's,
/// as its middle falls inside each view's solid drawing, see matchViews; a voxel's, as it shows). Nothing floats here
/// either: in each view, only the cells joined (within Joined cells, as dropFloating joins them) to a voxel that still
/// shows there are met; a speck hidden from the drawing isn't hit.
void makeHits(VoxelUnitModel &model, const std::vector<Uint8> &owner, const std::vector<int> solidOnTop[8])
{
	float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
	auto grow = [&](float right, float ahead, float up) {
		const float place[3] = { right, ahead, up };
		for (int i = 0; i < 3; ++i)
		{
			low[i] = std::min(low[i], place[i]);
			high[i] = std::max(high[i], place[i]);
		}
	};
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
				if (owner[cellIndex(across, along, up)]) grow(cellRight(across), cellAhead(along), cellUp(up));
	for (size_t k = 0; k < model.part.size(); ++k) grow(model.right[k], model.ahead[k], model.up[k]);
	if (low[0] > high[0]) return;
	for (int i = 0; i < 3; ++i)
	{
		model.hitFrom[i] = (int)std::floor(low[i]);
		model.hitSize[i] = (int)std::floor(high[i]) - model.hitFrom[i] + 1;
	}
	model.hits.assign((size_t)model.hitSize[0] * model.hitSize[1] * model.hitSize[2], 0);
	auto at = [&](float right, float ahead, float up) -> Uint16 & {
		const int x = (int)std::floor(right) - model.hitFrom[0], y = (int)std::floor(ahead) - model.hitFrom[1], z = (int)std::floor(up) - model.hitFrom[2];
		return model.hits[((size_t)x * model.hitSize[1] + y) * model.hitSize[2] + z];
	};
	// Each solid cell's views, and the views in which a voxel that shows (not an item) lies in it.
	std::vector<Uint16> solid(GridCells, 0), shown(GridCells, 0), met(GridCells, 0);
	std::vector<int> cells; // (the solid cells)
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				const int cell = cellIndex(across, along, up);
				if (!owner[cell]) continue;
				solid[cell] = OneBody ? (Uint16)0xFFFF : viewsAt(solidOnTop, cellRight(across), cellAhead(along), cellUp(up));
				if (solid[cell]) cells.push_back(cell);
			}
	// (One body, see OneBody, is one piece already, whole from every side: nothing of it floats, and looking for what
	// does through every solid cell, for each of the 16 views, was most of a body's making.)
	const bool matched = !OneBody && model.views.size() == model.part.size();
	for (size_t k = 0; matched && k < model.part.size(); ++k)
	{
		if (model.part[k] == VoxelUnitModel::Item) continue;
		const int across = (int)std::floor((model.right[k] - AcrossFrom) / Cell), along = (int)std::floor((model.ahead[k] - AlongFrom) / Cell),
			up = (int)std::floor((model.up[k] - UpFrom) / Cell);
		if (across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp) shown[cellIndex(across, along, up)] |= model.views[k];
	}
	std::vector<int> stack;
	if (OneBody) met = solid;
	for (int view = 0; view < 16 && !OneBody; ++view)
	{
		const Uint16 bit = (Uint16)(1u << view);
		for (int cell : cells) if ((solid[cell] & bit) && (shown[cell] & bit)) { met[cell] |= bit; stack.push_back(cell); }
		if (stack.empty())
		{
			for (int cell : cells) met[cell] |= solid[cell] & bit; // (a body unmatched, or nothing of it showing there: as it's solid)
			continue;
		}
		while (!stack.empty())
		{
			const int cell = stack.back(), up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
			stack.pop_back();
			for (int a = std::max(0, across - Joined); a <= std::min(GridAcross - 1, across + Joined); ++a)
				for (int b = std::max(0, along - Joined); b <= std::min(GridAlong - 1, along + Joined); ++b)
					for (int c = std::max(0, up - Joined); c <= std::min(GridUp - 1, up + Joined); ++c)
					{
						const int other = cellIndex(a, b, c);
						if ((solid[other] & bit) && !(met[other] & bit)) { met[other] |= bit; stack.push_back(other); }
					}
		}
	}
	for (int cell : cells)
	{
		const int up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
		at(cellRight(across), cellAhead(along), cellUp(up)) |= met[cell];
	}
	// (Not what it holds: a shot at the barrel of a gun goes on through it, to the body or past it. A held item was
	// part of what a shot meets, and "Kinda odd to hit a man shotguns barrel and he bleeds out": a player, GitHub
	// issue #198; the owner: "Yesyes".)
	for (size_t k = 0; k < model.part.size(); ++k) if (model.part[k] != VoxelUnitModel::Item) at(model.right[k], model.ahead[k], model.up[k]) |= model.views[k];
}

/// The body matched to its drawings view by view (the owner's choice: "view-matched"). A hand drawn unit's 8 frames don't
/// quite agree on one shape (a claw, a tail, a crest drawn a little differently in each), so seen from one of the 8
/// directions the body shows only its voxels inside that direction's drawing (along the slant for a camera above, level
/// for one at the unit's height: see VoxelUnitModel::views), and what the drawing has that they leave bare is added for
/// that direction: each pixel of it on its line of sight, at the depth where the most other views (their neighbours the
/// most) have it inside their drawing and the fewest off the unit (outside their drawing's row), as near the body's own
/// surface as that allows (BodyPull: a claw stays on the arm it's drawn on, a hover field's sparks under the disc); the
/// depths then evened out over each connected piece of it (each the middle one of its 3x3 neighbours' in the piece: the
/// piece follows the body's surface, not one flat layer); four voxels to a pixel, of the part on top there, coloured as
/// the drawing. A piece shows from its own direction only (level and slanted): seen from another it lies along that
/// view's line of sight, and seen from beside that, it would stretch into a streak. A pixel whose line of sight never
/// enters the body's space (a big unit's lowest rows, read level on their tile's floor: below the ground) gets none. A
/// big unit's own voxels show where its solid drawing is (solidOnTop: without the fine detail, see keepSolid): the
/// sparks of a hover field below a disc are the views' pieces, not the disc's shape seen there.
void matchViews(VoxelUnitModel &model, const PartFrames parts[PartCount], const std::vector<int> onTop[8], const std::vector<int> solidOnTop[8])
{
	const float half = AcrossFrom < 0.0f ? -AcrossFrom : 14.0f, top = UpFrom + GridUp * Cell;
	auto drawn = [&](int d, float column, float row) { return drawnAt(onTop, d, column, row); };
	// The views a voxel's place falls inside the drawing of, and its colour in each: the part on top's there.
	auto fits = [&](float right, float ahead, float up, Uint8 colours[16]) {
		for (int reading = 0; reading < 2; ++reading)
		{
			for (int d = 0; d < 8; ++d)
			{
				float column, row, nearness;
				project(right, ahead, up, d, reading == 1, column, row, nearness);
				if (!drawn(d, column, row)) continue;
				const int pixel = (int)std::floor(row) * FrameSize + (int)std::floor(column);
				colours[viewSlot(d, reading == 1)] = parts[onTop[d][pixel]].frame[d][pixel];
			}
		}
		return viewsAt(onTop, right, ahead, up);
	};
	std::unordered_set<long long> pieceCells; // (the cells the views' pieces fill, with the view: see the end)
	const size_t own = model.part.size();
	model.views.resize(own);
	for (size_t k = 0; k < own; ++k) model.views[k] = viewsAt(solidOnTop, model.right[k], model.ahead[k], model.up[k]);
	model.addedFrom = own;
	// Each direction's drawing's rows, from their first drawn pixel to their last: a place outside its row is off the unit.
	int rowFirst[8][FrameSize], rowLast[8][FrameSize];
	for (int d = 0; d < 8; ++d)
	{
		for (int row = 0; row < FrameSize; ++row)
		{
			rowFirst[d][row] = FrameSize;
			rowLast[d][row] = -1;
			for (int column = 0; column < FrameSize; ++column)
			{
				if (onTop[d][row * FrameSize + column] < 0) continue;
				rowFirst[d][row] = std::min(rowFirst[d][row], column);
				rowLast[d][row] = column;
			}
		}
	}
	auto offUnit = [&](int d, float column, float row) {
		const int c = (int)std::floor(column), r = (int)std::floor(row);
		return r < 0 || r >= FrameSize || c < rowFirst[d][r] || c > rowLast[d][r];
	};
	// How far each cell of the grid is from the body's own surface: steps along the grid's axes (from its surface voxels'
	// cells outwards), up to FarSteps.
	auto cellOf = [&](float right, float ahead, float up) {
		const int across = (int)std::floor((right - AcrossFrom) / Cell), along = (int)std::floor((ahead - AlongFrom) / Cell);
		const int height = (int)std::floor((up - UpFrom) / Cell);
		return across < 0 || along < 0 || height < 0 || across >= GridAcross || along >= GridAlong || height >= GridUp ? -1 : cellIndex(across, along, height);
	};
	std::vector<Uint8> away(GridCells, FarSteps);
	std::vector<int> wave;
	for (size_t k = 0; k < own; ++k)
	{
		const int cell = cellOf(model.right[k], model.ahead[k], model.up[k]);
		if (cell < 0 || !away[cell]) continue;
		away[cell] = 0;
		wave.push_back(cell);
	}
	for (size_t next = 0; next < wave.size(); ++next)
	{
		const int cell = wave[next], height = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
		if (away[cell] + 1 >= FarSteps) continue;
		const int around[6][3] = { { across - 1, along, height }, { across + 1, along, height }, { across, along - 1, height }, { across, along + 1, height },
			{ across, along, height - 1 }, { across, along, height + 1 } };
		for (const auto &place : around)
		{
			if (place[0] < 0 || place[1] < 0 || place[2] < 0 || place[0] >= GridAcross || place[1] >= GridAlong || place[2] >= GridUp) continue;
			Uint8 &there = away[cellIndex(place[0], place[1], place[2])];
			if (there <= away[cell] + 1) continue;
			there = (Uint8)(away[cell] + 1);
			wave.push_back(cellIndex(place[0], place[1], place[2]));
		}
	}
	constexpr float NoPlace = -1e9f;
	std::vector<Uint8> bare(FrameSize * FrameSize), inPiece(FrameSize * FrameSize, 0);
	std::vector<float> depth(FrameSize * FrameSize, NoPlace), evened;
	std::vector<int> piece;
	for (int reading = 0; reading < 2; ++reading)
	{
		const bool level = reading == 1;
		for (int d = 0; d < 8; ++d)
		{
			const int slot = viewSlot(d, level);
			const Uint16 ownDirection = (Uint16)((1u << viewSlot(d, true)) | (1u << viewSlot(d, false)));
			// the drawing's pixels no voxel shown in this view covers
			for (int i = 0; i < FrameSize * FrameSize; ++i) bare[i] = onTop[d][i] >= 0 && onTop[d][i] < BodyParts; // (the body's drawing: the items are their own models)
			for (size_t k = 0; k < model.part.size(); ++k)
			{
				if (!(model.views[k] >> slot & 1)) continue;
				float column, row, nearness;
				project(model.right[k], model.ahead[k], model.up[k], d, level, column, row, nearness);
				const int c = (int)std::floor(column), r = (int)std::floor(row);
				if (c >= 0 && r >= 0 && c < FrameSize && r < FrameSize) bare[r * FrameSize + c] = 0;
			}
			// each one's depth on its line of sight: where the other views agree most it's on the unit, near the body's surface
			for (int pixel = 0; pixel < FrameSize * FrameSize; ++pixel)
			{
				depth[pixel] = NoPlace;
				if (!bare[pixel]) continue;
				float best = -1e30f;
				for (float nearness = -26.0f * VOXELSCALE; nearness <= 26.0f * VOXELSCALE; nearness += 0.5f)
				{
					float right, ahead, up;
					unproject(pixel % FrameSize + 0.5f, pixel / FrameSize + 0.5f, nearness, d, level, right, ahead, up);
					if (std::abs(right) > half || std::abs(ahead) > half || up < UpFrom || up > top) continue;
					const int cell = cellOf(right, ahead, up);
					float score = -BodyPull * (cell < 0 ? FarSteps : away[cell]) * Cell - 0.01f * planeLength(right, ahead); // (alike: nearest the middle)
					for (int e = 0; e < 8; ++e)
					{
						if (e == d) continue;
						float column, row, other;
						project(right, ahead, up, e, level, column, row, other);
						const float weight = e == (d + 1) % 8 || e == (d + 7) % 8 ? 2.0f : 1.0f;
						if (drawn(e, column, row)) score += weight;
						else if (offUnit(e, column, row)) score -= weight;
					}
					if (score > best)
					{
						best = score;
						depth[pixel] = nearness;
					}
				}
			}
			// in connected pieces, the depths evened out, and the pieces added
			for (int start = 0; start < FrameSize * FrameSize; ++start)
			{
				if (!bare[start]) continue;
				piece.assign(1, start);
				bare[start] = 0;
				for (size_t next = 0; next < piece.size(); ++next)
				{
					const int column = piece[next] % FrameSize, row = piece[next] / FrameSize;
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							const int c = column + dx, r = row + dy;
							if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize || !bare[r * FrameSize + c]) continue;
							bare[r * FrameSize + c] = 0;
							piece.push_back(r * FrameSize + c);
						}
				}
				for (int pixel : piece) inPiece[pixel] = 1;
				evened.assign(piece.size(), NoPlace);
				for (size_t i = 0; i < piece.size(); ++i)
				{
					if (depth[piece[i]] == NoPlace) continue;
					float around[9];
					int many = 0;
					const int column = piece[i] % FrameSize, row = piece[i] / FrameSize;
					for (int dy = -1; dy <= 1; ++dy)
						for (int dx = -1; dx <= 1; ++dx)
						{
							const int c = column + dx, r = row + dy;
							if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize || !inPiece[r * FrameSize + c] || depth[r * FrameSize + c] == NoPlace) continue;
							around[many++] = depth[r * FrameSize + c];
						}
					std::nth_element(around, around + many / 2, around + many);
					evened[i] = around[many / 2];
				}
				for (int pixel : piece) inPiece[pixel] = 0;
				for (size_t i = 0; i < piece.size(); ++i)
				{
					if (evened[i] == NoPlace) continue;
					const int pixel = piece[i], part = onTop[d][pixel];
					for (int quarter = 0; quarter < 4; ++quarter)
					{
						// (four to a pixel, at its quarters' middles: nearer each other than a voxel's square is wide, no gaps up close)
						float right, ahead, up;
						unproject(pixel % FrameSize + 0.25f + 0.5f * (quarter % 2), pixel / FrameSize + 0.25f + 0.5f * (quarter / 2), evened[i], d, level,
							right, ahead, up);
						// (in the cell of the body's grid it falls in, a cube among the body's cubes; once for a view)
						const int cellAcross = (int)std::floor((right - AcrossFrom) / Cell), cellAlong = (int)std::floor((ahead - AlongFrom) / Cell),
							cellHigh = (int)std::floor((up - UpFrom) / Cell);
						if (!pieceCells.insert((((long long)(cellAcross + 4096) << 26 | (long long)(cellAlong + 4096) << 13 | (long long)(cellHigh + 4096)) << 5) | slot).second) continue;
						right = cellRight(cellAcross); ahead = cellAhead(cellAlong); up = cellUp(cellHigh);
						Uint8 colours[16];
						std::fill(colours, colours + 16, parts[part].frame[d][pixel]);
						const Uint16 views = (fits(right, ahead, up, colours) | (Uint16)(1u << slot)) & ownDirection;
						colours[slot] = parts[part].frame[d][pixel];
						model.right.push_back(right);
						model.ahead.push_back(ahead);
						model.up.push_back(up);
						model.part.push_back(PartCodes[part]);
						model.colours.insert(model.colours.end(), colours, colours + 16);
						model.views.push_back(views);
					}
				}
			}
		}
	}
}

}

/**
 * The routine's way of drawing (see Routine).
 * @param number The drawing routine's number.
 * @return Its way, or null for one not given a voxel body.
 */
const Routine *VoxelBodies::routineFor(int number)
{
	for (const Routine &routine : Routines) if (routine.number == number) return &routine;
	return nullptr;
}

/// How far from the body's own voxels a view's added piece may lie (see dropFarPieces), voxels.
const float PieceReach = 1.0f * VOXELSCALE;

/// Hides the views' added pieces (see matchViews) that lie farther than PieceReach from the body's own voxels. A piece
/// fills what one direction's drawing has and the body leaves bare: a toe, a claw's tip, the rim of a muscle. Close to
/// the body it's part of its skin from any side; one standing off it reads, from a little beside its own direction, as a
/// limb too many (the owner on a Muton: "What is that between the legs? Third leg?").
static void dropFarPieces(VoxelUnitModel &model, size_t bodyEnd)
{
	if (model.views.size() != model.part.size()) return;
	std::vector<Uint8> own(GridCells, 0);
	auto cell = [](float at, float from) { return (int)std::floor((at - from) / Cell); };
	for (size_t k = 0; k < bodyEnd && k < model.part.size(); ++k)
	{
		const int across = cell(model.right[k], AcrossFrom), along = cell(model.ahead[k], AlongFrom), up = cell(model.up[k], UpFrom);
		if (across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp) own[cellIndex(across, along, up)] = 1;
	}
	const int reach = (int)std::ceil(PieceReach / Cell);
	for (size_t k = model.addedFrom; k < model.part.size(); ++k)
	{
		if (model.part[k] == VoxelUnitModel::Item) continue;
		const int across = cell(model.right[k], AcrossFrom), along = cell(model.ahead[k], AlongFrom), up = cell(model.up[k], UpFrom);
		bool near = false;
		for (int a = std::max(0, across - reach); a <= std::min(GridAcross - 1, across + reach) && !near; ++a)
			for (int b = std::max(0, along - reach); b <= std::min(GridAlong - 1, along + reach) && !near; ++b)
				for (int c = std::max(0, up - reach); c <= std::min(GridUp - 1, up + reach) && !near; ++c)
				{
					if (!own[cellIndex(a, b, c)]) continue;
					const float dr = cellRight(a) - model.right[k], da = cellAhead(b) - model.ahead[k], du = cellUp(c) - model.up[k];
					near = dr * dr + da * da + du * du <= PieceReach * PieceReach;
				}
		if (!near) model.views[k] = 0;
	}
}

/// Makes a unit's body from its parts' frames (and, for a unit drawn in parts, the parts laid over each other as the game
/// draws them, each direction's: which part shows where), the items in its hands (right, left), its death frames, its
/// corpse's picture and its walk frames; null if it has no torso.
/// Nothing floats: in each view, of the voxels that show there (see VoxelUnitModel::views) only the biggest piece
/// stays in sight, and what stands apart from it in that view is hidden there (a view's added piece left hanging beside
/// the body, a speck). Voxels within Joined cells of each other are one piece; the items in hand always show.
static void dropFloating(VoxelUnitModel &model)
{
	const size_t count = model.part.size();
	if (model.views.size() != count) return;
	std::vector<int> cellOf(count, -1);
	for (size_t k = 0; k < count; ++k)
	{
		const int across = (int)std::floor((model.right[k] - AcrossFrom) / Cell), along = (int)std::floor((model.ahead[k] - AlongFrom) / Cell),
			up = (int)std::floor((model.up[k] - UpFrom) / Cell);
		if (across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp) cellOf[k] = cellIndex(across, along, up);
		else if (model.part[k] != VoxelUnitModel::Item) model.views[k] = 0; // (off the body's grid altogether: apart from it)
	}
	std::vector<int> firstAt(GridCells, -1), nextAt(count, -1); // (the voxels in each cell, chained)
	std::vector<int> piece(count), stack, sizes;
	for (int view = 0; view < 16; ++view)
	{
		std::fill(firstAt.begin(), firstAt.end(), -1);
		for (size_t k = 0; k < count; ++k)
		{
			piece[k] = -1;
			if (cellOf[k] < 0 || !(model.views[k] >> view & 1) || model.part[k] == VoxelUnitModel::Item) continue;
			nextAt[k] = firstAt[cellOf[k]];
			firstAt[cellOf[k]] = (int)k;
			piece[k] = -2; // (shown, not yet in a piece)
		}
		sizes.clear();
		for (size_t start = 0; start < count; ++start)
		{
			if (piece[start] != -2) continue;
			const int label = (int)sizes.size();
			sizes.push_back(0);
			piece[start] = label;
			stack.push_back((int)start);
			while (!stack.empty())
			{
				const int k = stack.back();
				stack.pop_back();
				++sizes[label];
				const int cell = cellOf[k], up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
				for (int a = std::max(0, across - Joined); a <= std::min(GridAcross - 1, across + Joined); ++a)
					for (int b = std::max(0, along - Joined); b <= std::min(GridAlong - 1, along + Joined); ++b)
						for (int c = std::max(0, up - Joined); c <= std::min(GridUp - 1, up + Joined); ++c)
							for (int other = firstAt[cellIndex(a, b, c)]; other >= 0; other = nextAt[other])
								if (piece[other] == -2) { piece[other] = label; stack.push_back(other); }
			}
		}
		if (sizes.size() < 2) continue;
		const int biggest = (int)(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
		for (size_t k = 0; k < count; ++k) if (piece[k] >= 0 && piece[k] != biggest) model.views[k] &= (Uint16)~(1u << view);
	}
}

/// A relief body is at most this thick either side of its drawing's plane, voxels; and this much of how deep inside
/// the drawing's outline a pixel is (a round blob of the drawing comes out about as deep as it is wide).
constexpr float ReliefHalfMost = 4.5f * VOXELSCALE, ReliefRound = 0.7f;
/// The body of a unit its sprite draws the same from every side, and lopsided (see Routine::relief): the one drawing,
/// standing upright through the middle of its feet and facing the way the unit does, given volume as a fall's shapes
/// are (see fallRelief): thicker inside the drawing's outline, rounded at its edges. A cube takes its pixel's colour,
/// the same from every side. (Carved from its eight drawings, all the same, such a body keeps only what the drawing
/// has on both sides of its middle: X-Com Files' Abomination, a cluster of bubbles off to one side, was left "flat
/// looking puddles", a player, GitHub issue #203.)
static std::unique_ptr<VoxelUnitModel> reliefModel(const PartFrames &part, const std::vector<std::vector<Uint8>> &deaths, const std::vector<Uint8> &corpse,
	const HeldItem &lying, const SDL_Color *palette, const Routine &routine, const WalkFrames &walks)
{
	const std::vector<Uint8> picture = withoutOutline(part.frame[Front], FrameSize, FrameSize, palette);
	const std::vector<int> depth = insideDepth(picture, FrameSize, FrameSize, (int)std::ceil(ReliefHalfMost / ReliefRound) + 1);
	int left = FrameSize, right = -1, top = FrameSize, bottom = -1;
	for (int y = 0; y < FrameSize; ++y)
		for (int x = 0; x < FrameSize; ++x)
			if (picture[y * FrameSize + x]) { left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y); }
	if (right < 0) return nullptr;
	// (direction Front, level: a column is the unit's right, turned about, times PixelsAcross; a row its height: see project)
	VoxelUnitModel::FallShape shape;
	const float low[3] = { -(right + 1 - FloorX) / PixelsAcross, -ReliefHalfMost, std::max(0.0f, (float)(FloorY - bottom - 1)) };
	const float high[3] = { -(left - 1 - FloorX) / PixelsAcross, ReliefHalfMost, (float)(FloorY - top + 1) };
	fillShape(shape, low, high, [&](float across, float along, float up) -> Uint8 {
		float column, row, nearness;
		project(across, 0.0f, up, Front, true, column, row, nearness);
		const int x = (int)std::floor(column), y = (int)std::floor(row);
		if (x < 0 || y < 0 || x >= FrameSize || y >= FrameSize) return 0;
		const Uint8 colour = picture[y * FrameSize + x];
		if (!colour) return 0;
		const float half = std::max(Cell * 1.2f, std::min(ReliefHalfMost, 0.2f * VOXELSCALE + ReliefRound * depth[y * FrameSize + x]));
		return std::abs(along) <= half ? colour : 0;
	});
	const size_t count = shape.colour.size();
	if (count == 0) return nullptr;
	auto model = std::make_unique<VoxelUnitModel>();
	model->part.assign(count, VoxelUnitModel::Torso);
	model->views.assign(count, 0xFFFF);
	model->colours.resize(count * 16);
	for (size_t k = 0; k < count; ++k) std::fill(model->colours.begin() + k * 16, model->colours.begin() + k * 16 + 16, shape.colour[k]);
	model->addedFrom = count;
	// What a shot meets: its cubes, in whole voxels, from every side.
	const std::vector<float> *place[3] = { &shape.right, &shape.ahead, &shape.up };
	for (int i = 0; i < 3; ++i)
	{
		const auto ends = std::minmax_element(place[i]->begin(), place[i]->end());
		model->hitFrom[i] = (int)std::floor(*ends.first);
		model->hitSize[i] = (int)std::floor(*ends.second) - model->hitFrom[i] + 1;
	}
	model->hits.assign((size_t)model->hitSize[0] * model->hitSize[1] * model->hitSize[2], 0);
	for (size_t k = 0; k < count; ++k)
	{
		const int x = (int)std::floor(shape.right[k]) - model->hitFrom[0], y = (int)std::floor(shape.ahead[k]) - model->hitFrom[1], z = (int)std::floor(shape.up[k]) - model->hitFrom[2];
		model->hits[((size_t)x * model->hitSize[1] + y) * model->hitSize[2] + z] = 0xFFFF;
	}
	model->right = std::move(shape.right);
	model->ahead = std::move(shape.ahead);
	model->up = std::move(shape.up);
	// (Named so, an upright walker, the 40k mod's Tyranid: its legs, as a carved one-frame walker's, below WholeHip of its
	// height and off its middle, swung as its walk frames have them (see makeWalk); made from its front drawing it stood
	// still as it walked. One the mod makes so by itself, drawn the same from every side, stands as it is.)
	if (routine.traits.namedRelief && routine.humanoid)
	{
		float top = 0.0f, side = 0.0f;
		for (size_t k = 0; k < count; ++k) top = std::max(top, model->up[k]);
		for (size_t k = 0; k < count; ++k) if (model->up[k] < top * WholeHip) side = std::max(side, std::abs(model->right[k]));
		for (size_t k = 0; k < count; ++k) if (model->up[k] < top * WholeHip && std::abs(model->right[k]) > side * WholeMiddle) model->part[k] = VoxelUnitModel::Legs;
		// (Named "walk: frames" too: its legs are the cubes whose pixels of the front drawing its walk seen from the front
		// moves, see walkLegsOf. Below WholeHip, the Tyranid's lower claws, hanging beside its legs, swung with them as
		// thighs, and so did its belly over its hip.)
		std::vector<Uint8> walkLegs[2];
		const bool legsWalked = routine.legsByWalk && routine.legsSwing && walkLegsOf(part, walks, true, walkLegs);
		for (size_t k = 0; legsWalked && k < count; ++k)
		{
			float column, row, nearness;
			project(model->right[k], 0.0f, model->up[k], Front, true, column, row, nearness); // (the pixel it was made from)
			const int x = (int)std::floor(column), y = (int)std::floor(row);
			const bool walked = x >= 0 && y >= 0 && x < FrameSize && y < FrameSize && walkLegs[0][y * FrameSize + x];
			model->part[k] = walked ? VoxelUnitModel::Legs : VoxelUnitModel::Torso;
		}
		// (and "parts: colours", see colourPartGroups)
		if (routine.colourParts) keepColourParts(*model, colourPartGroups(part, walks));
		makeWalk(*model, routine, false, false, walks, false, legsWalked ? walkLegsApart(*model) : 0.0f);
	}
	makeFalls(*model, deaths, corpse, lying, palette, false, false);
	return model;
}

/// A turret's gun as its drawings have it (see findGun): how many barrels, where each lies across the turret (voxels
/// right of its middle), their radius, how far ahead of the turret's middle they leave it and end, the height of
/// their axis as drawn, and where the right side drawing has them (its columns from..to, its rows top..bottom).
constexpr int MaxBarrels = 4;
struct Gun
{
	int barrels = 0;
	bool fitted = false;
	float right[MaxBarrels] = {};
	float radius = 0.0f, root = 0.0f, muzzle = 0.0f, height = 0.0f;
	int from = 0, to = 0, top = 0, bottom = 0;
};

/// Where a turret's side drawing runs out thin ahead of it: the columns from its front end inwards drawn no higher
/// than BarrelThin of its tallest column, two or more, and no more than BarrelMost of its length (a low body behind a
/// tall mast is no gun).
/// @param part The turret's drawings.
/// @param d The side drawing's direction.
/// @param atRight Its front is at the right.
/// @param from, to Set to the thin columns, left to right.
/// @param top, bottom Set to the rows they are drawn on: the middle one of their columns' first and last rows (where it
///   leaves the turret a gun is drawn into it, taller than it is thick).
/// @return True if it has such an end.
constexpr float BarrelMost = 0.5f;
static bool thinEnd(const PartFrames &part, int d, bool atRight, int &from, int &to, int &top, int &bottom)
{
	std::vector<int> high(FrameSize, 0), first(FrameSize, FrameSize), last(FrameSize, -1);
	int most = 0, left = FrameSize, right = -1;
	for (int column = 0; column < FrameSize; ++column)
	{
		for (int row = 0; row < FrameSize; ++row)
			if (part.frame[d][row * FrameSize + column]) { ++high[column]; first[column] = std::min(first[column], row); last[column] = row; }
		most = std::max(most, high[column]);
		if (high[column]) { left = std::min(left, column); right = std::max(right, column); }
	}
	if (right < 0) return false;
	from = to = atRight ? right : left;
	std::vector<int> tops, bottoms;
	for (int column = from; column >= left && column <= right && high[column] > 0 && high[column] <= most * BarrelThin; column += atRight ? -1 : 1)
	{
		(atRight ? from : to) = column;
		tops.push_back(first[column]); bottoms.push_back(last[column]);
	}
	if (tops.empty()) return false;
	std::sort(tops.begin(), tops.end());
	std::sort(bottoms.begin(), bottoms.end());
	top = tops[tops.size() / 2];
	bottom = std::max(top, bottoms[bottoms.size() / 2]);
	return to - from + 1 >= 2 * VOXELSCALE && to - from + 1 <= (right - left + 1) * BarrelMost;
}

/// A turret's gun, read from its drawings (the owner: "Artificially make one or two voxel barrels (depending on the
/// turret) and join them to the turret body at place indicated where sprite says it is a turret barrel"). Its length
/// and height are the thin end of its two side drawings (see thinEnd). How many barrels, where across the turret and
/// how thick: from its frontal drawing, whose gun is its rows from the bottom up that are no wider than BarrelThin
/// of its widest row. Two barrels where the lowest of those rows is drawn in two runs (two muzzles side by side),
/// each as thick as its run is wide; one otherwise, as thick as those rows are wide at their middle one. A gun the
/// frontal drawing doesn't show under the turret (a stub drawn on the turret's face) is one barrel on the turret's
/// middle line (the middle of all the frontal drawing shows of it: a turret needn't stand on its unit's middle). A barrel is never thicker than the side drawing has the gun: a round bar seen along the game's slant
/// is drawn BarrelSeen times as tall as it is thick, and one beside it is drawn half its distance lower. A turret
/// whose side drawings have no thin end has no gun, unless the unit table gives it barrels: then a gun of a plain
/// size on its front, so that any turret can be given barrels by name. By the unit table ("gun: sides") its barrels lie
/// on the turret's two sides instead, as rocket racks do (a player, GitHub issue #295: X-COM's rocket tank, whose
/// drawings show its launcher as a box on each side of the turret: "Better fits the idea of 2 rocket racks"): set into the
/// turret's two sides (SideBarrelInset in from the frontal drawing's widest row's ends, and half a barrel), two of them or
/// as many as the table says.
/// @param part The turret's drawings.
/// @param wanted How many barrels it has by the unit table (0: none, the turret as ever; under 0: as drawn).
/// @param gun Set to the gun.
/// @param sides Its barrels on the turret's sides, by the unit table.
/// @return True if it has a gun.
constexpr float BarrelSeen = 1.2247449f, BarrelLeast = 1.0f * VOXELSCALE, BarrelPlainLong = 0.2f, BarrelPlainThick = 0.3f;
constexpr float SideBarrelShare = 0.2f; // (barrels on the turret's sides: each at most this share of its width thick)
// (... and set in from its sides by this share of its width, into the cupola: at its very sides they stood off it, "they
// now look floaty", the owner on GitHub issue #295)
constexpr float SideBarrelInset = 0.14f;
static bool findGun(const PartFrames &part, int wanted, Gun &gun, bool sides = false)
{
	gun = Gun();
	int otherFrom, otherTo, otherTop, otherBottom;
	if (wanted == 0)
	{
		return false;
	}
	if (!thinEnd(part, RightSide, true, gun.from, gun.to, gun.top, gun.bottom) || !thinEnd(part, LeftSide, false, otherFrom, otherTo, otherTop, otherBottom))
	{
		// No thin end drawn. A turret the unit table gives barrels all the same has a gun of a plain size: from its
		// front end, BarrelPlainLong of its length long and BarrelPlainThick of its height thick, as high up as the
		// middle of its tallest part (so it comes out of the turret's face, not over it). So any turret can be given
		// barrels by name.
		if (wanted < 0)
		{
			return false;
		}
		int left = FrameSize, right = -1, most = 0, middle = 0;
		for (int column = 0; column < FrameSize; ++column)
		{
			int high = 0, first = FrameSize, last = -1;
			for (int row = 0; row < FrameSize; ++row)
				if (part.frame[RightSide][row * FrameSize + column]) { ++high; first = std::min(first, row); last = row; }
			if (high) { left = std::min(left, column); right = column; }
			if (high > most) { most = high; middle = (first + last) / 2; }
		}
		if (right < 0)
		{
			return false;
		}
		const int length = right - left + 1, thick = std::max(4 * VOXELSCALE, (int)(most * BarrelPlainThick));
		// A drawing can fill the frame. Keep the paint interval ordered for
		// the clamp in mountBarrels, even when only the last column fits.
		gun.from = std::min(FrameSize - 1, right + 1);
		gun.to = std::min(FrameSize - 1, right + std::max(4 * VOXELSCALE, (int)(length * BarrelPlainLong)));
		gun.top = std::max(0, middle - thick / 2);
		gun.bottom = std::min(FrameSize - 1, gun.top + thick - 1);
	}
	gun.root = (gun.from - FloorX) / PixelsAcross;
	gun.muzzle = (gun.to + 1 - FloorX) / PixelsAcross;
	gun.height = FloorY - (gun.top + gun.bottom + 1) * 0.5f;
	const float tall = (float)(gun.bottom - gun.top + 1);

	// The frontal drawing's gun: its rows, each one's first and last drawn pixel and its runs.
	std::vector<int> wide(FrameSize, 0), first(FrameSize, FrameSize), last(FrameSize, -1);
	int most = 0, lowest = -1, drawn = 0;
	float midline = 0.0f; // (the turret's middle line there: a gun the drawing doesn't show apart lies on it)
	for (int row = 0; row < FrameSize; ++row)
	{
		for (int column = 0; column < FrameSize; ++column)
			if (part.frame[Front][row * FrameSize + column]) { ++wide[row]; first[row] = std::min(first[row], column); last[row] = column; midline += column + 0.5f; ++drawn; }
		most = std::max(most, wide[row]);
		if (wide[row]) lowest = row;
	}
	midline = drawn ? midline / drawn : (float)FloorX;
	std::vector<int> rows;
	for (int row = lowest; row >= 0 && wide[row] > 0 && wide[row] <= most * BarrelThin; --row) rows.push_back(row);
	auto runsOf = [&](int row) {
		std::vector<std::pair<int, int>> runs;
		for (int column = 0; column < FrameSize; ++column)
		{
			if (!part.frame[Front][row * FrameSize + column]) continue;
			if (!runs.empty() && runs.back().second == column - 1) runs.back().second = column;
			else runs.push_back({ column, column });
		}
		return runs;
	};
	float centres[MaxBarrels] = { midline, midline, midline, midline }, width = tall / BarrelSeen * PixelsAcross; // (in the frontal drawing's pixels)
	gun.barrels = 1;
	if (!rows.empty())
	{
		const std::vector<std::pair<int, int>> muzzles = runsOf(rows[0]);
		if (muzzles.size() == 2 && muzzles[0].second - muzzles[0].first + 1 >= 2 * VOXELSCALE && muzzles[1].second - muzzles[1].first + 1 >= 2 * VOXELSCALE)
		{
			gun.barrels = 2;
			width = 0.0f;
			for (size_t n = 0; n < rows.size(); ++n)
			{
				const std::vector<std::pair<int, int>> runs = runsOf(rows[n]);
				if (runs.size() != 2) break;
				for (int side = 0; side < 2; ++side) width = std::max(width, (float)(runs[side].second - runs[side].first + 1));
			}
			for (int side = 0; side < 2; ++side) centres[side] = (muzzles[side].first + muzzles[side].second + 1) * 0.5f;
		}
		else
		{
			std::vector<int> widths;
			float middle = 0.0f;
			for (int row : rows) { widths.push_back(last[row] - first[row] + 1); middle += (first[row] + last[row] + 1) * 0.5f; }
			std::sort(widths.begin(), widths.end());
			width = (float)widths[widths.size() / 2];
			centres[0] = middle / rows.size();
		}
	}
	// (on the turret's sides, by the unit table: from the frontal drawing's widest row's left end to its right end, half a
	// barrel in from each)
	if (sides && most > 0)
	{
		int widest = 0;
		while (widest < FrameSize && wide[widest] != most) ++widest;
		gun.barrels = std::clamp(wanted > 0 ? wanted : 2, 2, MaxBarrels);
		width = std::min(width, most * SideBarrelShare); // (a rack's tube: no fatter than a share of the turret's width)
		const float left = first[widest] + most * SideBarrelInset + width * 0.5f, right = last[widest] + 1 - most * SideBarrelInset - width * 0.5f;
		for (int n = 0; n < gun.barrels; ++n) centres[n] = left + (right - left) * n / (gun.barrels - 1);
	}
	// (the unit table's count: that many, spread evenly over the gun's width where the drawing shows another number)
	else if (wanted > 0 && wanted != gun.barrels)
	{
		float left = centres[0] - width * 0.5f, right = centres[gun.barrels - 1] + width * 0.5f;
		if (gun.barrels == 1 && rows.empty()) { left = midline - width * wanted * 0.65f; right = midline + width * wanted * 0.65f; }
		gun.barrels = std::min(wanted, MaxBarrels);
		const float each = (right - left) / gun.barrels;
		for (int n = 0; n < gun.barrels; ++n) centres[n] = left + each * (n + 0.5f);
		width = std::min(width, std::max(each - 1.0f * VOXELSCALE, 2.0f * VOXELSCALE));
	}
	gun.radius = width / PixelsAcross * 0.5f;
	// (no thicker than the side drawing has the gun)
	const float apart = gun.barrels > 1 ? std::abs(centres[gun.barrels - 1] - centres[0]) / PixelsAcross : 0.0f;
	const float seen = (tall - apart * PixelsAcross * 0.5f) / BarrelSeen * 0.5f;
	if (seen > 0.0f) gun.radius = std::min(gun.radius, seen);
	gun.radius = std::max(gun.radius, BarrelLeast);
	for (int n = 0; n < gun.barrels; ++n) gun.right[n] = (FloorX - centres[n]) / PixelsAcross;
	return true;
}

/// A side mount can be drawn against the same edge of its vehicle in every
/// facing. Carving about the tile centre then cuts the left and right views
/// against empty space. Correct only a common shift of at least half a tile
/// face in opposing views. An off-centre feature would swap sides instead.
static void centreMount(PartFrames &part)
{
	auto offset = [&](int direction) {
		int left = FrameSize, right = -1;
		const auto &frame = part.frame[direction];
		for (int i = 0; i < (int)frame.size(); ++i)
			if (frame[i]) { left = std::min(left, i % FrameSize); right = std::max(right, i % FrameSize); }
		return (left + right + 1 - FrameSize) / 2;
	};
	constexpr int rear = (Front + 4) % 8;
	const int shift = offset(Front);
	if (std::abs(shift) < 8 * VOXELSCALE || offset(rear) != shift || part.frame[Front] == part.frame[rear]) return;
	for (auto &frame : part.frame)
	{
		std::vector<Uint8> aligned(frame.size());
		for (int y = 0; y + FrameSize <= (int)frame.size(); y += FrameSize)
			std::copy_n(frame.begin() + y + std::max(0, shift), FrameSize - std::abs(shift),
				aligned.begin() + y + std::max(0, -shift));
		frame.swap(aligned);
	}
}

/// An emplacement can have a base under its barrels, or a shield between them.
/// For these layouts the outer silhouette cannot tell us where the tubes start.
/// Use the measured axes but still take the metal and bore colours from the art.
static bool emplacementGun(const PartFrames &part, const VoxelTraits &traits, Gun &gun)
{
	if (traits.barrels == 0) return false;
	const auto [root, muzzle, height, radius, offset] = traits.gunMount;
	if (!muzzle)
	{
		// A repeated view gives no directional evidence. Two thin edges of
		// the same pillbox are not opposing views of a cannon (#410).
		if (traits.barrels < 0 && !traits.gunSides && std::all_of(part.frame + 1, part.frame + 8,
			[&](const auto &frame) { return frame == part.frame[0]; })) return false;
		return findGun(part, traits.barrels, gun, traits.gunSides);
	}
	if (muzzle * VOXELSCALE > -AlongFrom || (offset + radius) * VOXELSCALE > -AcrossFrom) return false;
	gun.fitted = true;
	gun.barrels = offset ? 2 : 1;
	gun.right[0] = offset * VOXELSCALE;
	gun.right[1] = -gun.right[0];
	gun.root = root * VOXELSCALE;
	gun.muzzle = muzzle * VOXELSCALE;
	gun.height = height * VOXELSCALE;
	gun.radius = radius * VOXELSCALE;
	gun.from = FloorX + (int)(gun.root * PixelsAcross);
	gun.to = FloorX + (int)(gun.muzzle * PixelsAcross);
	// Sample the near barrel in the side projection, not the gap between the pair.
	const int centre = FloorY - (int)gun.height + (int)std::lround(gun.right[0] * PixelsAcross * 0.5f);
	gun.top = std::max(0, centre - (int)gun.radius);
	gun.bottom = std::min(FrameSize - 1, centre + (int)gun.radius - 1);
	return true;
}

/// A turret's barrels, made and joined to it (the owner: "Artificially make one or two voxel barrels ... and join them
/// to the turret body at place indicated where sprite says it is a turret barrel. And yes turret barrels should be
/// hollow to look like proper tank barrels"; a player, GitHub issue #233: "barrel breach being more defined (round
/// looking black opening, and barrel ends being flatter"). Done on the finished body: what the turret has ahead of the
/// place its side drawings' thin end begins (the gun as its outlines left it: a slab, a lump on its face) goes, and each
/// barrel is a round tube from inside the turret to the gun's end as drawn, its end cut flat. Round on the grid: its
/// axis lies on the grid's lines and its radius is whole cells (two at least), so its cubes lie evenly round it.
/// Hollow from its mouth back to the turret, behind a wall of BarrelWall of its radius: two cells at least from three
/// cells of radius on, the inner one painted dark with the bore's end; a tube two cells in radius has a wall of one,
/// and a bore BarrelShallow cells deep, dark at its end alone. It is as high up the turret as drawn, moved only as
/// far as it must to meet the turret where it leaves it (looked for BarrelJoin back from there; on a turret lower than
/// the barrel is thick it stands on the turret's underside). Its skin is the side
/// drawing's gun, column for column along it, its rows from the top of the tube to its underside; what of the body
/// is left bare where the old gun was takes the nearest cube's colour. A tank's turret turned from its hull has its
/// barrels turned with it, about the tank's middle.
/// @param model The body, done but for its hit shape.
/// @param owner Its cells.
/// @param gun Its gun (see findGun), in the turret's own measure.
/// @param code The turret's cells' code in owner.
/// @param level The height of the gun's axis, in the grid's levels.
/// @param turn How far the turret is turned from the body, in eighths of a turn to the right.
/// @param part The turret's drawings, by the way the turret faces.
/// @param palette The battle's colours.
constexpr float BarrelWall = 0.35f, BarrelJoin = 6.0f * VOXELSCALE;
constexpr int BarrelShallow = 2, BarrelPaintReach = 8;
static void mountBarrels(VoxelUnitModel &model, std::vector<Uint8> &owner, const Gun &gun, Uint8 code, float level, int turn, const PartFrames &part, const SDL_Color *palette)
{
	// The turret's own ways over the body's grid: how far ahead of its middle a place is, and how far to its right.
	const float angle = turn * 0.78539816f, aheadWay[2] = { std::sin(angle), std::cos(angle) }, rightWay[2] = { std::cos(angle), -std::sin(angle) };
	auto aheadOf = [&](int across, int along) { return cellRight(across) * aheadWay[0] + cellAhead(along) * aheadWay[1]; };
	auto besideOf = [&](int across, int along) { return cellRight(across) * rightWay[0] + cellAhead(along) * rightWay[1]; };
	// The gun's root and end ahead of the turret's middle: three cells of it at least.
	const float muzzle = gun.muzzle, root = std::min(gun.root, muzzle - 3.0f * Cell);

	// A fitted gun replaces only the barrel band. Preserve the plinth below
	// it and the armour between widely spaced tubes in both mesh and hit mask.
	auto inBand = [&](int across, int along, int up) {
		if (!gun.fitted) return true;
		const float side = std::abs(besideOf(across, along));
		const float reach = gun.radius + Cell;
		return std::abs(cellUp(up) - gun.height) <= reach && side <= gun.right[0] + reach
			&& (gun.right[0] <= 2 * gun.radius || side >= gun.right[0] - reach);
	};
	const size_t count = model.part.size();
	const bool viewed = model.views.size() == count, noneAdded = model.addedFrom >= count;
	std::vector<Uint8> cube(GridCells, 0); // (the colour of the cube each cell has: 0 none)
	int first[3] = { GridAcross, GridAlong, GridUp }, last[3] = { -1, -1, -1 }; // (the cells changed)
	auto changed = [&](int across, int along, int up) {
		first[0] = std::min(first[0], across); first[1] = std::min(first[1], along); first[2] = std::min(first[2], up);
		last[0] = std::max(last[0], across); last[1] = std::max(last[1], along); last[2] = std::max(last[2], up);
	};
	size_t kept = 0;
	for (size_t k = 0; k < count; ++k)
	{
		const int across = (int)std::floor((model.right[k] - AcrossFrom) / Cell), along = (int)std::floor((model.ahead[k] - AlongFrom) / Cell),
			up = (int)std::floor((model.up[k] - UpFrom) / Cell);
		const bool inside = across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp;
		if (inside && owner[cellIndex(across, along, up)] == code && aheadOf(across, along) > root && inBand(across, along, up)) continue;
		if (inside) cube[cellIndex(across, along, up)] = std::max<Uint8>(1, model.colours[k * 16]);
		if (kept != k)
		{
			model.right[kept] = model.right[k]; model.ahead[kept] = model.ahead[k]; model.up[kept] = model.up[k]; model.part[kept] = model.part[k];
			std::copy(model.colours.begin() + k * 16, model.colours.begin() + k * 16 + 16, model.colours.begin() + kept * 16);
			if (viewed) model.views[kept] = model.views[k];
		}
		++kept;
	}
	model.right.resize(kept); model.ahead.resize(kept); model.up.resize(kept); model.part.resize(kept); model.colours.resize(kept * 16);
	if (viewed) model.views.resize(kept);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
		{
			if (aheadOf(across, along) <= root) continue;
			for (int up = 0; up < GridUp; ++up)
				if (owner[cellIndex(across, along, up)] == code && inBand(across, along, up))
				{
					owner[cellIndex(across, along, up)] = 0;
					changed(across, along, up);
				}
		}

	// The tubes. The radius in cells, no more than leaves two barrels apart; each axis on the grid's lines.
	int rings = std::max(2, (int)std::lround(gun.radius / Cell));
	float beside[MaxBarrels];
	for (int n = 0; n < gun.barrels; ++n) beside[n] = std::round(gun.right[n] / Cell) * Cell;
	for (int n = 1; n < gun.barrels; ++n) rings = std::max(2, std::min(rings, (int)std::lround(std::abs(beside[n] - beside[n - 1]) / Cell) / 2));
	const int wall = rings < 3 ? 1 : std::max(2, (int)std::lround(rings * BarrelWall));
	const float radius = rings * Cell, bore = (rings - wall) * Cell, boreFrom = rings < 3 ? std::max(root, muzzle - BarrelShallow * Cell) : root;
	std::vector<Uint8> tube(GridCells, 0); // (1: a barrel's wall; 2: its bore)
	for (int n = 0; n < gun.barrels; ++n)
	{
		// Where the barrel meets the turret: the nearest place back along its line that has the turret, and the levels
		// the turret has there.
		float height = UpFrom + std::round(level) * Cell, back = root - 2.0f * VOXELSCALE;
		for (float behind = Cell * 0.5f; behind <= BarrelJoin; behind += Cell * 0.5f)
		{
			const float place[2] = { beside[n] * rightWay[0] + (root - behind) * aheadWay[0], beside[n] * rightWay[1] + (root - behind) * aheadWay[1] };
			const int across = (int)std::floor((place[0] - AcrossFrom) / Cell), along = (int)std::floor((place[1] - AlongFrom) / Cell);
			if (across < 0 || along < 0 || across >= GridAcross || along >= GridAlong) break;
			if (gun.fitted)
			{
				// Look past a low base to the actual mount. Both axes stay level.
				if (owner[cellIndex(across, along, (int)level)] != code) continue;
			}
			else
			{
				int low = GridUp, high = -1;
				for (int up = 0; up < GridUp; ++up)
					if (owner[cellIndex(across, along, up)] == code) { low = std::min(low, up); high = up; }
				if (high < 0) continue;
				const float bottom = UpFrom + low * Cell, top = UpFrom + (high + 1) * Cell;
				height = top - bottom >= 2.0f * radius ? std::clamp(height, bottom + radius, top - radius) : bottom + radius;
			}
			back = root - behind - Cell;
			break;
		}
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
			{
				const float ahead = aheadOf(across, along), off = besideOf(across, along) - beside[n];
				if (ahead < back || ahead > muzzle || std::abs(off) > radius) continue;
				for (int up = 0; up < GridUp; ++up)
				{
					const float rise = cellUp(up) - height, far = off * off + rise * rise;
					if (far > radius * radius + 1e-4f) continue;
					const int cell = cellIndex(across, along, up);
					if (owner[cell]) continue;
					if (ahead > boreFrom && far <= bore * bore + 1e-4f) tube[cell] = 2;
					else { owner[cell] = code; tube[cell] = 1; }
					changed(across, along, up);
				}
			}
	}
	if (last[0] < 0) return;

	// Colours. The gun's own: the side drawing's nearest drawn pixel to a place on it; the dark of its bore: its
	// darkest colour, or the darkest shade of that colour's block of the palette.
	auto drawnNear = [&](int column, int row) -> Uint8 {
		for (int away = 0; away < FrameSize; ++away)
			for (int side = -1; side <= 1; side += 2)
			{
				const int c = column + away * side;
				if (c < 0 || c >= FrameSize) continue;
				for (int off = 0; off < FrameSize; ++off)
					for (int way = -1; way <= 1; way += 2)
					{
						const int r = row + off * way;
						if (r >= 0 && r < FrameSize && part.frame[RightSide][r * FrameSize + c]) return part.frame[RightSide][r * FrameSize + c];
					}
			}
		return 0;
	};
	Uint8 dark = 0;
	for (int column = gun.from; column <= gun.to; ++column)
		for (int row = gun.top; row <= gun.bottom; ++row)
		{
			const Uint8 colour = part.frame[RightSide][row * FrameSize + column];
			if (colour && (!dark || luminance(palette[colour]) < luminance(palette[dark]))) dark = colour;
		}
	if (!dark) dark = drawnNear(gun.from, (gun.top + gun.bottom) / 2); // (a gun of a plain size: the turret's colour there)
	if (dark && luminance(palette[dark / 16 * 16 + 15]) < luminance(palette[dark])) dark = (Uint8)(dark / 16 * 16 + 15);
	// (the nearest cube's colour, for a cell of the body laid bare)
	auto cubeNear = [&](int across, int along, int up) -> Uint8 {
		for (int reach = 1; reach <= BarrelPaintReach; ++reach)
			for (int a = across - reach; a <= across + reach; ++a)
				for (int b = along - reach; b <= along + reach; ++b)
					for (int c = up - reach; c <= up + reach; ++c)
					{
						if (std::max(std::abs(a - across), std::max(std::abs(b - along), std::abs(c - up))) != reach) continue;
						if (a < 0 || b < 0 || c < 0 || a >= GridAcross || b >= GridAlong || c >= GridUp) continue;
						if (cube[cellIndex(a, b, c)] > 1) return cube[cellIndex(a, b, c)];
					}
		return 0;
	};

	// The cubes: every cell round what changed that has air beside it and no cube yet: the tubes', and the body's
	// where the old gun stood against it.
	static const int Sides[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	const float middleRow = (gun.top + gun.bottom) * 0.5f, halfRows = (gun.bottom - gun.top) * 0.5f;
	for (int across = std::max(0, first[0] - 1); across <= std::min(GridAcross - 1, last[0] + 1); ++across)
		for (int along = std::max(0, first[1] - 1); along <= std::min(GridAlong - 1, last[1] + 1); ++along)
			for (int up = std::max(0, first[2] - 1); up <= std::min(GridUp - 1, last[2] + 1); ++up)
			{
				const int cell = cellIndex(across, along, up);
				if (!owner[cell] || cube[cell]) continue;
				bool outside = false, atBore = false;
				for (const int *step : Sides)
				{
					const int a = across + step[0], b = along + step[1], c = up + step[2];
					if (a < 0 || b < 0 || c < 0 || a >= GridAcross || b >= GridAlong || c >= GridUp) { outside = true; continue; }
					if (!owner[cellIndex(a, b, c)]) { outside = true; atBore = atBore || tube[cellIndex(a, b, c)] == 2; }
				}
				if (!outside) continue;
				const float ahead = aheadOf(across, along);
				Uint8 colour = 0;
				// (dark inside: the wall's inner cells where it is two thick, and whatever the bore ends on)
				if (atBore && (rings >= 3 || ahead <= boreFrom)) colour = dark;
				else if (tube[cell] == 1)
				{
					// (a cell of a barrel's skin: the side drawing's column along it, its row by how high on the tube it is)
					float low = 1e9f, high = -1e9f;
					for (int other = 0; other < GridUp; ++other) if (tube[cellIndex(across, along, other)]) { low = std::min(low, (float)other); high = std::max(high, (float)other); }
					const float share = high > low ? ((up - low) / (high - low)) * 2.0f - 1.0f : 0.0f; // (-1 its underside, 1 its top)
					const int column = std::clamp((int)std::floor(FloorX + ahead * PixelsAcross), gun.from, gun.to);
					colour = drawnNear(column, (int)std::lround(middleRow - share * halfRows));
				}
				else colour = cubeNear(across, along, up);
				if (!colour) colour = drawnNear(gun.from, (int)std::lround(middleRow));
				if (!colour) continue;
				model.right.push_back(cellRight(across));
				model.ahead.push_back(cellAhead(along));
				model.up.push_back(cellUp(up));
				model.part.push_back(PartCodes[0]);
				model.colours.insert(model.colours.end(), 16, colour);
				if (viewed) model.views.push_back(0xFFFF);
			}
	if (noneAdded) model.addedFrom = model.part.size();
}

/// A tank made as high as the game's units are (see Routine::tankHull): its hull, from its underside to its deck,
/// stretched to reach hullTop, and its turret, from the deck to its top, to reach turretTop; heights in the body's own
/// measure. The cells and the cubes move by whole layers of the grid: a layer of the body as made becomes the one or
/// more layers that stand for it now (or shares one with its neighbour, where the body got lower), each cube with the
/// colours it was painted with as drawn: the sides stay closed, the cubes on the grid. The owner's ruling on GitHub
/// issue #201 ("height should, overall, reflect hitbox. Hull of main chasis should be, roughly kneel height, and turret
/// maxing out on normal unit height. Tanks are often used as mobile cover"): "follow reporter instructions".
static void standTank(VoxelUnitModel &model, std::vector<Uint8> &owner, float hullTop, float turretTop)
{
	int bottom = GridUp, deck = -1, top = -1;
	for (int cell = 0; cell < GridCells; ++cell)
	{
		if (!owner[cell]) continue;
		const int up = cell % GridUp;
		if (owner[cell] == PartCodes[1]) top = std::max(top, up);
		else { bottom = std::min(bottom, up); deck = std::max(deck, up); }
	}
	if (deck < 0 || top <= deck || deck <= bottom) return;
	auto layerAt = [](float height) { return (int)std::lround((height - UpFrom) / Cell - 0.5f); };
	const int hullLayer = std::clamp(layerAt(hullTop), bottom + 2, GridUp - 4), topLayer = std::clamp(layerAt(turretTop), hullLayer + 2, GridUp - 1);
	// The layer of the body as made that each layer stands for now (-1: none), and the layers each one became.
	std::vector<int> source(GridUp, -1);
	std::vector<std::vector<int>> became(GridUp);
	for (int up = 0; up <= topLayer; ++up)
	{
		source[up] = up <= bottom ? up : up <= hullLayer ? bottom + (int)std::lround((double)(up - bottom) * (deck - bottom) / (hullLayer - bottom))
			: deck + (int)std::lround((double)(up - hullLayer) * (top - deck) / (topLayer - hullLayer));
		became[source[up]].push_back(up);
	}
	for (int up = bottom + 1; up <= top; ++up)
	{
		// (a layer none stands for, where the body got lower: with the layer it would be)
		if (became[up].empty())
		{
			became[up].push_back(up <= deck ? bottom + (int)std::lround((double)(up - bottom) * (hullLayer - bottom) / (deck - bottom))
				: hullLayer + (int)std::lround((double)(up - deck) * (topLayer - hullLayer) / (top - deck)));
		}
	}
	std::vector<Uint8> stood(GridCells, 0);
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
				if (source[up] >= 0) stood[cellIndex(across, along, up)] = owner[cellIndex(across, along, source[up])];
	owner.swap(stood);
	// The cubes: each one in every layer its own became, once a cell.
	const size_t count = model.part.size();
	const bool viewed = model.views.size() == count, noneAdded = model.addedFrom >= count;
	std::vector<float> right, ahead, up;
	std::vector<Uint8> part, colours;
	std::vector<Uint16> views;
	std::unordered_set<long long> taken;
	for (size_t k = 0; k < count; ++k)
	{
		const int layer = (int)std::floor((model.up[k] - UpFrom) / Cell);
		const int across = (int)std::floor((model.right[k] - AcrossFrom) / Cell), along = (int)std::floor((model.ahead[k] - AlongFrom) / Cell);
		static const std::vector<int> nowhere;
		const std::vector<int> &layers = layer >= 0 && layer < GridUp ? became[layer] : nowhere;
		for (int now : layers)
		{
			if (!taken.insert(((long long)across * 100000 + along) * 100000 + now).second) continue;
			right.push_back(model.right[k]);
			ahead.push_back(model.ahead[k]);
			up.push_back(cellUp(now));
			part.push_back(model.part[k]);
			colours.insert(colours.end(), model.colours.begin() + k * 16, model.colours.begin() + k * 16 + 16);
			if (viewed) views.push_back(model.views[k]);
		}
	}
	model.right.swap(right);
	model.ahead.swap(ahead);
	model.up.swap(up);
	model.part.swap(part);
	model.colours.swap(colours);
	if (viewed) model.views.swap(views);
	if (noneAdded) model.addedFrom = model.part.size();
}

/// A kneeling body sat low (the unit table's "kneel: low", for the units it names): the game's kneeling drawings have a
/// soldier on one knee with his back straight up, his hips at two thirds of their standing height and his head not three
/// pixels lower than as he stands, where the game's own rules have him two thirds as tall (14 voxels of 22). A body made
/// as drawn stands as high as a standing soldier's weapon: "shots at a flat angle will go DIRECTLY into the skull of the
/// forward unit ... I should be able to reliably fire over a kneeling units head", a player, GitHub issue #245, who
/// asked for "lowering the torso so the butt sits on (even partially merges with) the heel". So all of the body that
/// isn't its legs, with what its hands hold, comes straight down until its trunk's foot is KneelSeat over the ground,
/// in whole cells (every cube stays on the grid, the weapon level in the hands): it sits on its heel, its raised knee
/// before its chest. What comes under the ground is left out; cubes that end inside the body are dropped, and a cell
/// laid bare takes the colours of the nearest cube of its part.
constexpr float KneelSeat = 2.0f * VOXELSCALE;
static void sitLow(VoxelUnitModel &model, std::vector<Uint8> &owner)
{
	int trunkFoot = GridUp;
	for (int cell = 0; cell < GridCells; ++cell) if (owner[cell] == VoxelUnitModel::Torso) trunkFoot = std::min(trunkFoot, cell % GridUp);
	int seat = 0;
	while (seat < GridUp && cellUp(seat) < KneelSeat) ++seat;
	const int drop = trunkFoot - seat;
	if (trunkFoot >= GridUp || drop <= 0) return;
	std::vector<Uint8> sat(GridCells, 0);
	for (int cell = 0; cell < GridCells; ++cell) if (owner[cell] == VoxelUnitModel::Legs) sat[cell] = owner[cell];
	for (int cell = 0; cell < GridCells; ++cell)
	{
		const int up = cell % GridUp;
		if (!owner[cell] || owner[cell] == VoxelUnitModel::Legs || up - drop < 0 || cellUp(up - drop) < 0.0f) continue;
		sat[cell - drop] = owner[cell];
	}
	owner.swap(sat);
	auto bare = [&](int across, int along, int up) {
		static const int Beside[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
		for (const int *way : Beside)
		{
			const int a = across + way[0], b = along + way[1], c = up + way[2];
			if (a < 0 || b < 0 || c < 0 || a >= GridAcross || b >= GridAlong || c >= GridUp || !owner[cellIndex(a, b, c)]) return true;
		}
		return false;
	};
	const size_t count = model.part.size();
	const bool viewed = model.views.size() == count, noneAdded = model.addedFrom >= count;
	std::vector<float> right, ahead, up;
	std::vector<Uint8> part, colours;
	std::vector<Uint16> views;
	std::vector<int> cubeAt(GridCells, -1);
	auto keep = [&](size_t k, float height) {
		right.push_back(model.right[k]);
		ahead.push_back(model.ahead[k]);
		up.push_back(height);
		part.push_back(model.part[k]);
		colours.insert(colours.end(), model.colours.begin() + k * 16, model.colours.begin() + k * 16 + 16);
		if (viewed) views.push_back(model.views[k]);
	};
	for (size_t k = 0; k < count; ++k)
	{
		if (model.part[k] == VoxelUnitModel::Item) continue;
		const int across = (int)std::floor((model.right[k] - AcrossFrom) / Cell), along = (int)std::floor((model.ahead[k] - AlongFrom) / Cell);
		const int layer = (int)std::floor((model.up[k] - UpFrom) / Cell) - (model.part[k] == VoxelUnitModel::Legs ? 0 : drop);
		if (across < 0 || along < 0 || layer < 0 || across >= GridAcross || along >= GridAlong || layer >= GridUp) continue;
		const int cell = cellIndex(across, along, layer);
		// (its cell another part's now, or one already has it, or it is inside the body: gone)
		if ((owner[cell] == VoxelUnitModel::Legs) != (model.part[k] == VoxelUnitModel::Legs) || !owner[cell] || cubeAt[cell] >= 0 || !bare(across, along, layer)) continue;
		cubeAt[cell] = (int)part.size();
		keep(k, cellUp(layer));
	}
	// (cells laid bare: the legs' top behind the trunk, the trunk's foot where no leg is under it)
	const size_t painted = part.size();
	for (int across = 0; across < GridAcross && painted > 0; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int layer = 0; layer < GridUp; ++layer)
			{
				const int cell = cellIndex(across, along, layer);
				if (!owner[cell] || cubeAt[cell] >= 0 || !bare(across, along, layer)) continue;
				const float at[3] = { cellRight(across), cellAhead(along), cellUp(layer) };
				size_t nearest = 0;
				float least = 1e18f;
				for (size_t k = 0; k < painted; ++k)
				{
					const float off[3] = { right[k] - at[0], ahead[k] - at[1], up[k] - at[2] };
					// (a cube of its own part first)
					const float far = off[0] * off[0] + off[1] * off[1] + off[2] * off[2] + ((part[k] == VoxelUnitModel::Legs) != (owner[cell] == VoxelUnitModel::Legs) ? 1e6f : 0.0f);
					if (far < least) { least = far; nearest = k; }
				}
				cubeAt[cell] = (int)part.size();
				right.push_back(at[0]);
				ahead.push_back(at[1]);
				up.push_back(at[2]);
				part.push_back(owner[cell]);
				for (int i = 0; i < 16; ++i) colours.push_back(colours[nearest * 16 + i]);
				if (viewed) views.push_back(views[nearest]);
			}
	// (what its hands hold comes down with them, as it is)
	for (size_t k = 0; k < count; ++k) if (model.part[k] == VoxelUnitModel::Item) keep(k, model.up[k] - drop * Cell);
	model.right.swap(right);
	model.ahead.swap(ahead);
	model.up.swap(up);
	model.part.swap(part);
	model.colours.swap(colours);
	if (viewed) model.views.swap(views);
	if (noneAdded) model.addedFrom = model.part.size();
}

/// A creature on thin legs spread all round it, a spider (the unit table's "legs: N" for the units it names; a player,
/// GitHub issue #231, of spiders: "still have no legs"). Its drawings show legs a pixel thin, each drawn where the
/// artist had room for it: cut by the eight outlines nothing of them is left, and what is left of the body is whatever
/// the legs' pixels let stand. So its body is made from the thick part of its drawings alone (see thickPart), and its
/// legs are made anew (see spreadLegs): N of them round the body, as far out, as high at the knee and as thick as the
/// front and side drawings show them, painted as the front drawing's legs are.
/// LegThin: a drawing's thick part is what a square this many pixels a side fits into (the rest is thin: legs,
/// feelers). LegRadius: half a leg's thickness, a sprite's pixel through. LegFeet: a foot is looked for in the outer
/// part of the legs' reach, from this share of it on (nearer the body the front pair's feet are drawn, lower than they
/// stand: they are nearer the eye).
constexpr int LegThin = 2 * VOXELSCALE;
constexpr float LegRadius = 0.38f * VOXELSCALE, LegFeet = 0.7f;
/// (the legs of this body's drawings are thin by this many pixels: LegThin, or more where its legs are drawn thicker,
/// see legThin)
static thread_local int LegThinNow = LegThin;
PartFrames thickPart(const PartFrames &part)
{
	const int thin = LegThinNow;
	PartFrames thick;
	thick.any = part.any;
	for (int d = 0; d < 8; ++d)
	{
		thick.frame[d].assign((size_t)FrameSize * FrameSize, 0);
		for (int row = 0; row + thin <= FrameSize; ++row)
			for (int column = 0; column + thin <= FrameSize; ++column)
			{
				bool full = true;
				for (int dy = 0; dy < thin && full; ++dy)
					for (int dx = 0; dx < thin && full; ++dx) full = part.frame[d][(row + dy) * FrameSize + column + dx] != 0;
				if (!full) continue;
				for (int dy = 0; dy < thin; ++dy)
					for (int dx = 0; dx < thin; ++dx) thick.frame[d][(row + dy) * FrameSize + column + dx] = part.frame[d][(row + dy) * FrameSize + column + dx];
			}
	}
	return thick;
}

/// How thick a legged creature's legs are drawn (see thickPart; the unit table's "legs: N"): LegThin, where the front
/// drawing then has thin pixels beside its thick part, as ever. Where it has none, its legs are drawn thicker than
/// that and stood as part of the body: the next thickness up, a pixel at a time to twice LegThin, at which the front
/// drawing has legs beside a body that is still there. The X-Com Files' coloured giant spiders are its plain one
/// drawn anew with legs two pixels thick: "spiders, which are pallet swaps, do not retain legs", a player, GitHub
/// issue #247; they were a lump on a stalk.
static int legThin(const PartFrames &part)
{
	for (int thin = LegThin; thin <= 2 * LegThin; thin += VOXELSCALE)
	{
		LegThinNow = thin;
		const PartFrames thick = thickPart(part);
		int left = FrameSize, right = -1;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if (thick.frame[Front][row * FrameSize + column]) { left = std::min(left, column); right = std::max(right, column); }
		if (right < 0) break; // (no body left at this thickness, nor at any more)
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
				if ((column < left || column > right) && part.frame[Front][row * FrameSize + column]) return thin;
	}
	return LegThin;
}

/// The legs of a creature on thin legs (see thickPart): `perSide` of them on each side of the body made so far, spread
/// evenly from ahead round to behind. What the drawings show of the legs beside the body is read off the front drawing
/// (how far out they reach, how high and how far out the knee is, where they leave the body, their colours) and off
/// the right side's (how far ahead and behind they reach); each leg is two round bars, hip to knee to foot, its foot
/// on the floor. Nothing is added to a body whose front drawing has nothing thin beside it.
/// @param part The unit's drawings.
/// @param thick Their thick part (the body's).
/// @param perSide How many legs a side.
/// @param code The part the legs' cells are.
/// @param owner The body's cells: the legs' are added.
void spreadLegs(const PartFrames &part, const PartFrames &thick, int perSide, Uint8 code, std::vector<Uint8> &owner)
{
	// the body as made: its middle, how broad, long and tall it is
	float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
	double sums[2] = {};
	int count = 0;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				if (!owner[cellIndex(across, along, up)]) continue;
				const float at[3] = { cellRight(across), cellAhead(along), cellUp(up) };
				for (int i = 0; i < 3; ++i) { low[i] = std::min(low[i], at[i]); high[i] = std::max(high[i], at[i]); }
				sums[0] += at[0]; sums[1] += at[1];
				++count;
			}
	if (count == 0 || perSide < 1) return;
	const float middle[2] = { (float)(sums[0] / count), (float)(sums[1] / count) };
	// A drawing's thin pixels beside its thick part: how far out they reach to its left and its right (pixels from the
	// thick part's middle column), the knee (their top rows: its row, and how far out it is), the feet's row (the
	// lowest of the outer ones), the row they leave the body at.
	struct Reading { bool any = false; int left = 0, right = 0; float middle = 0.0f, reach[2] = {}, kneeRow = 0.0f, kneeOut = 0.0f, footRow = 0.0f, hipRow = 0.0f; };
	auto thin = [&](int d, int column, int row) { return part.frame[d][row * FrameSize + column] && !thick.frame[d][row * FrameSize + column]; };
	auto read = [&](int d)
	{
		Reading reading;
		int left = FrameSize, right = -1, top = FrameSize, bottom = -1;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				if (!thick.frame[d][row * FrameSize + column]) continue;
				left = std::min(left, column); right = std::max(right, column);
				top = std::min(top, row); bottom = std::max(bottom, row);
			}
		if (right < 0) return reading;
		reading.left = left; reading.right = right;
		reading.middle = (left + right + 1) * 0.5f;
		int kneeRow = FrameSize;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				// (before or behind the body, whose leg a pixel is can't be told)
				if ((column >= left && column <= right) || !thin(d, column, row)) continue;
				float &reach = reading.reach[column < left ? 0 : 1];
				reach = std::max(reach, std::abs(column + 0.5f - reading.middle));
				kneeRow = std::min(kneeRow, row);
				reading.any = true;
			}
		if (!reading.any) return reading;
		float outSum = 0.0f, hipSum = 0.0f;
		int outCount = 0, hipCount = 0, footRow = -1;
		for (int row = 0; row < FrameSize; ++row)
			for (int column = 0; column < FrameSize; ++column)
			{
				if ((column >= left && column <= right) || !thin(d, column, row)) continue;
				const float out = std::abs(column + 0.5f - reading.middle);
				if (row < kneeRow + LegThinNow) { outSum += out; ++outCount; }
				if (out >= LegFeet * reading.reach[column < left ? 0 : 1]) footRow = std::max(footRow, row);
				if (column >= left - LegThinNow && column <= right + LegThinNow) { hipSum += row + 0.5f; ++hipCount; }
			}
		reading.kneeRow = (float)kneeRow;
		reading.kneeOut = outSum / std::max(outCount, 1);
		reading.footRow = (float)(footRow + 1);
		reading.hipRow = hipCount ? hipSum / hipCount : (top + bottom + 1) * 0.5f;
		return reading;
	};
	const Reading front = read(Front), side = read(RightSide);
	if (!front.any) return;
	// (in the body's own measures: a pixel across a drawing is 1 / PixelsAcross of them, a row is one)
	const float reachAcross = std::max(front.reach[0], front.reach[1]) / PixelsAcross;
	const float reachAhead = side.any && side.reach[1] > 0.0f ? side.reach[1] / PixelsAcross : reachAcross;
	const float reachBehind = side.any && side.reach[0] > 0.0f ? side.reach[0] / PixelsAcross : reachAcross;
	const float kneeUp = std::max(2.0f * LegRadius, front.footRow - front.kneeRow - LegRadius);
	const float kneeShare = std::clamp(front.kneeOut / PixelsAcross / std::max(reachAcross, 0.01f), 0.25f, 0.8f);
	const float hipUp = std::clamp(front.footRow - front.hipRow, std::max(low[2], LegRadius), std::max(high[2], LegRadius));
	// the legs' colours: the front drawing's thin pixels beside the body, and the commonest of them
	int seen[256] = {};
	for (int row = 0; row < FrameSize; ++row)
		for (int column = 0; column < FrameSize; ++column)
			if ((column < front.left || column > front.right) && thin(Front, column, row)) ++seen[part.frame[Front][row * FrameSize + column]];
	const Uint8 commonest = (Uint8)(std::max_element(seen + 1, seen + 256) - seen);
	auto colourAt = [&](float share, float up, int sideSign) -> Uint8
	{
		// (the front drawing has the unit's right on its left)
		const float reach = front.reach[sideSign > 0 ? 0 : 1] > 0.0f ? front.reach[sideSign > 0 ? 0 : 1] : std::max(front.reach[0], front.reach[1]);
		const int column = (int)std::floor(front.middle - sideSign * share * reach), row = (int)std::floor(front.footRow - up);
		for (int ring = 0; ring <= 2 * LegThin; ++ring)
			for (int dy = -ring; dy <= ring; ++dy)
				for (int dx = -ring; dx <= ring; ++dx)
				{
					if (std::max(std::abs(dx), std::abs(dy)) != ring) continue;
					const int c = column + dx, r = row + dy;
					if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize || (c >= front.left && c <= front.right) || !thin(Front, c, r)) continue;
					return part.frame[Front][r * FrameSize + c];
				}
		return commonest;
	};
	// (the angles: evenly from ahead round to behind; the legs reach as far to the side, ahead and behind as drawn)
	float mostSine = 0.0f, mostCosine = 0.0f;
	for (int leg = 0; leg < perSide; ++leg)
	{
		const float angle = (float)(Pi * (leg + 0.5) / perSide);
		mostSine = std::max(mostSine, std::sin(angle));
		mostCosine = std::max(mostCosine, std::abs(std::cos(angle)));
	}
	std::vector<Uint8> cells(GridCells, 0);
	const bool painted = (int)Painted.size() == GridCells;
	for (int sideSign = -1; sideSign <= 1; sideSign += 2)
	{
		for (int leg = 0; leg < perSide; ++leg)
		{
			const float angle = (float)(Pi * (leg + 0.5) / perSide), sine = std::sin(angle), cosine = std::cos(angle);
			const float out = reachAcross / mostSine * sine, along = (cosine >= 0.0f ? reachAhead : reachBehind) / std::max(mostCosine, 0.3f) * cosine;
			const float hip[3] = { middle[0] + sideSign * (high[0] - low[0]) * 0.25f * sine, middle[1] + (high[1] - low[1]) * 0.25f * cosine, hipUp };
			const float foot[3] = { middle[0] + sideSign * out, middle[1] + along, LegRadius };
			const float knee[3] = { middle[0] + sideSign * out * kneeShare, middle[1] + along * kneeShare, kneeUp };
			std::fill(cells.begin(), cells.end(), (Uint8)0);
			fillCapsule(cells, hip, knee, LegRadius);
			fillCapsule(cells, knee, foot, LegRadius);
			const float far = std::max(planeLength(foot[0] - middle[0], foot[1] - middle[1]), 0.01f);
			for (int cell = 0; cell < GridCells; ++cell)
			{
				if (!cells[cell] || owner[cell] || cellUp(cell % GridUp) < 0.0f) continue;
				owner[cell] = code;
				if (!painted) continue;
				const float right = cellRight(cell / (GridUp * GridAlong)), ahead = cellAhead((cell / GridUp) % GridAlong);
				Painted[cell] = colourAt(std::min(1.0f, planeLength(right - middle[0], ahead - middle[1]) / far), cellUp(cell % GridUp), sideSign);
			}
		}
	}
}

/// A tank the unit table names "shape: tank" (see boxTank): the boxes' fit is a cell's step at a time, at most
/// BoxTankSteps of them from each of three turrets to start from (BoxTurretStarts of the hull's width), and
/// BoxTankFineSteps to finish, each box at least BoxTankLeast cells through; its gun starts BoxBarrelHalf thick each way,
/// at most BoxBarrelHalfMost (thicker, it stood in for the turret's dome), and half way from the turret's front to the
/// hull's. An outline's pixel the drawing hasn't costs BoxExtraCost of one the drawing has and the outlines miss.
constexpr int BoxTankSteps = 2500, BoxTankFineSteps = 400, BoxTankLeast = 2;
constexpr float BoxBarrelHalf = 1.0f * VOXELSCALE, BoxBarrelHalfMost = 1.5f * VOXELSCALE, BoxExtraCost = 0.6f, BoxTurretStarts[3] = { 0.3f, 0.5f, 0.7f };
/// ... its belly hollow where its front and back drawings' lowest rows between the tracks are BellyLeast rows or more
/// above the tracks' (see boxTank).
constexpr int BellyLeast = 2 * VOXELSCALE;
/**
 * A tank the unit table names "shape: tank", by name (XPiratez's: hull, turret and gun drawn in one picture a side, by a
 * walker's routine; carved from its eight drawings and painted as the gals are it was a lumpy purple loaf, "a lot more
 * goofy", a player on the forum; the owner: "specifically for that tank try to build a good boxy tank model with boxy
 * turret and barrel - lets optimise this"). Two boxes square to the tank's own axes on its middle line, the hull on the
 * ground and the turret standing on its deck, and its gun, a bar from the turret's face ahead. Their sizes are found by
 * optimising how well their outlines, seen along the slant as the eight drawings see the tank (see project; a box's
 * outline is the hull of its eight corners'), match the drawings: over the eight, the pixels both have against those
 * plus what the outlines add (BoxExtraCost each) and what they miss. (The plain overlap, extra and missed pixels alike,
 * made the turret a tall narrow cube: drawn along the slant, a low wide turret's flanks lie inside the hull's outline,
 * and only what of its dome rises over it counts; a tank's boxes should rather cover what is drawn.) From the box round
 * what the drawings leave (see carve), its lower half the hull's and the middle of its top the turret's, each size
 * steps a cell either way while that matches better; the hull and turret first, then the gun with them (a short gun
 * lies over the hull's deck in the side drawings, where no thin end shows it, see findGun: the drawings from behind and
 * the quarters, where it stands out past the turret, tell its length and height). Done from three turret widths to
 * start from, the best kept. Then each box is cut by what the drawings leave of the tank (see carve): its flat faces
 * stay, and what the drawings show sloped slopes (the owner, of the first, plain boxes: "too boxy! Now try to match
 * the sprites and adapt the boxes a bit", "Turret is too high! It should roughly have the rhombus shape"); the belly
 * between its tracks is hollow as its front and back drawings show it ("bottom should not be filled with voxels as it
 * is empty space"); and it stands as high as the game's tanks (see standTank: its deck at a kneeling soldier's height,
 * its turret's top at 20 voxels). About a second of the body builder's thread, once a battle. The gun is made a hollow
 * barrel as a turret's (see mountBarrels), and the tank is painted from the eight drawings as any hull is.
 * @param solid The tank's drawings, their thin detail left out (see keepSolid).
 * @param wanted How many barrels it has by the unit table (0: none; else one).
 * @param owner Set: the hull's cells to the body's code, the turret's to the second part's (see PartCodes).
 * @param gun Set to its gun.
 * @return True if it has a gun.
 */
static bool boxTank(const PartFrames &solid, int wanted, std::vector<Uint8> &owner, Gun &gun)
{
	gun = Gun();
	// What the drawings leave: where to start from.
	const std::vector<Uint8> carved = carve(solid, 0, std::vector<Uint8>(GridCells, 1));
	int low[3] = { GridAcross, GridAlong, GridUp }, high[3] = { -1, -1, -1 };
	for (int cell = 0; cell < GridCells; ++cell)
	{
		if (!carved[cell]) continue;
		const int at[3] = { cell / (GridUp * GridAlong), (cell / GridUp) % GridAlong, cell % GridUp };
		for (int axis = 0; axis < 3; ++axis) { low[axis] = std::min(low[axis], at[axis]); high[axis] = std::max(high[axis], at[axis]); }
	}
	if (high[0] < 0) return false;
	// The sizes, in cells: the hull's half width (from the middle line), back and front (along the grid, the front
	// past its last cell), bottom and deck (up the grid); the turret's half width, back, front and top; the gun's half
	// thickness, its underside (up the grid) and its muzzle (along it: it starts at the turret's front).
	enum { HullHalf, HullBack, HullFront, HullBottom, Deck, TurretHalf, TurretBack, TurretFront, TurretTop, GunHalf, GunLow, Muzzle, Sizes };
	const int middleAcross = GridAcross / 2;
	int first[Sizes];
	first[HullHalf] = std::max(BoxTankLeast, std::max(middleAcross - low[0], high[0] + 1 - middleAcross));
	first[HullBack] = low[1];
	first[HullFront] = high[1] + 1;
	first[HullBottom] = low[2];
	first[Deck] = low[2] + (high[2] + 1 - low[2]) / 2;
	first[TurretHalf] = first[HullHalf] / 2;
	first[TurretBack] = low[1] + (high[1] + 1 - low[1]) / 4;
	first[TurretFront] = high[1] + 1 - (high[1] + 1 - low[1]) / 4;
	first[TurretTop] = high[2] + 1;
	first[GunHalf] = std::max(1, (int)std::lround(BoxBarrelHalf / Cell));
	first[GunLow] = (first[Deck] + first[TurretTop]) / 2 - first[GunHalf];
	first[Muzzle] = (first[TurretFront] + first[HullFront]) / 2 + 1;
	const bool armed = wanted != 0;
	// A box's outline in a drawing: its corners seen along the slant, the hull round them, every pixel whose middle is in
	// it; and the rectangle round all the outlines drawn so far.
	auto outline = [](const float from[3], const float to[3], int d, int stride, std::vector<Uint8> &mask, int bounds[4]) {
		std::pair<float, float> corners[8], round[16];
		for (int corner = 0; corner < 8; ++corner)
		{
			float nearness;
			project(corner & 1 ? to[0] : from[0], corner & 2 ? to[1] : from[1], corner & 4 ? to[2] : from[2], d, false, corners[corner].first, corners[corner].second, nearness);
		}
		std::sort(corners, corners + 8);
		int count = 0;
		auto turnsLeft = [](const std::pair<float, float> &a, const std::pair<float, float> &b, const std::pair<float, float> &c) {
			return (b.first - a.first) * (c.second - a.second) - (b.second - a.second) * (c.first - a.first) > 0.0f;
		};
		for (int pass = 0; pass < 2; ++pass) // (the hull's lower side, then its upper: each ends where the other begins)
		{
			const int start = count;
			for (int n = 0; n < 8; ++n)
			{
				const std::pair<float, float> &next = corners[pass == 0 ? n : 7 - n];
				while (count >= start + 2 && !turnsLeft(round[count - 2], round[count - 1], next)) --count;
				round[count++] = next;
			}
			--count;
		}
		float left = FrameSize, right = 0.0f, top = FrameSize, bottom = 0.0f;
		for (int n = 0; n < count; ++n)
		{
			left = std::min(left, round[n].first); right = std::max(right, round[n].first);
			top = std::min(top, round[n].second); bottom = std::max(bottom, round[n].second);
		}
		// (every stride'th pixel each way: see match)
		const int rows[2] = { (std::max(0, (int)std::floor(top)) + stride - 1) / stride * stride, std::min(FrameSize, (int)std::ceil(bottom) + 1) };
		const int columns[2] = { (std::max(0, (int)std::floor(left)) + stride - 1) / stride * stride, std::min(FrameSize, (int)std::ceil(right) + 1) };
		for (int row = rows[0]; row < rows[1]; row += stride)
			for (int column = columns[0]; column < columns[1]; column += stride)
			{
				const std::pair<float, float> middle(column + 0.5f, row + 0.5f);
				bool inside = count >= 3;
				for (int n = 0; n < count && inside; ++n) inside = turnsLeft(round[n], round[(n + 1) % count], middle);
				if (inside) mask[row * FrameSize + column] = 1;
			}
		bounds[0] = std::min(bounds[0], columns[0]); bounds[1] = std::max(bounds[1], columns[1]);
		bounds[2] = std::min(bounds[2], rows[0]); bounds[3] = std::max(bounds[3], rows[1]);
	};
	// A box's corners in the body's measure, from its sizes: across from the middle line, along and up the grid.
	auto box = [](int half, int back, int front, int bottom, int top, float corners[2][3]) {
		corners[0][0] = -half * Cell; corners[1][0] = half * Cell;
		corners[0][1] = AlongFrom + back * Cell; corners[1][1] = AlongFrom + front * Cell;
		corners[0][2] = UpFrom + bottom * Cell; corners[1][2] = UpFrom + top * Cell;
	};
	// How well the boxes match the drawings (see above), added up over the eight; read on every pixel (stride 1), or on
	// every other one each way (2: a quarter of the work, for the first rough steps).
	int drawn[8][2] = {};
	for (int d = 0; d < 8; ++d)
		for (int pixel = 0; pixel < FrameSize * FrameSize; ++pixel)
		{
			if (!solid.frame[d][pixel]) continue;
			++drawn[d][0];
			if ((pixel / FrameSize) % 2 == 0 && (pixel % FrameSize) % 2 == 0) ++drawn[d][1];
		}
	std::vector<Uint8> mask(FrameSize * FrameSize, 0);
	auto match = [&](const int sizes[Sizes], bool withGun, int stride) {
		float hull[2][3], turret[2][3], barrel[2][3];
		box(sizes[HullHalf], sizes[HullBack], sizes[HullFront], sizes[HullBottom], sizes[Deck], hull);
		box(sizes[TurretHalf], sizes[TurretBack], sizes[TurretFront], sizes[Deck], sizes[TurretTop], turret);
		box(sizes[GunHalf], sizes[TurretFront], sizes[Muzzle], sizes[GunLow], sizes[GunLow] + 2 * sizes[GunHalf], barrel);
		double sum = 0.0;
		for (int d = 0; d < 8; ++d)
		{
			int bounds[4] = { FrameSize, 0, FrameSize, 0 };
			outline(hull[0], hull[1], d, stride, mask, bounds);
			outline(turret[0], turret[1], d, stride, mask, bounds);
			if (withGun) outline(barrel[0], barrel[1], d, stride, mask, bounds);
			int both = 0, outlined = 0;
			for (int row = bounds[2]; row < bounds[3]; row += stride)
				for (int column = bounds[0]; column < bounds[1]; column += stride)
				{
					Uint8 &in = mask[row * FrameSize + column];
					if (!in) continue;
					in = 0; // (cleared again for the next view)
					++outlined;
					both += solid.frame[d][row * FrameSize + column] != 0;
				}
			const double cost = both + BoxExtraCost * (outlined - both) + (drawn[d][stride - 1] - both);
			sum += cost > 0.0 ? both / cost : 0.0;
		}
		return sum;
	};
	auto fits = [&](const int sizes[Sizes]) {
		return sizes[HullHalf] >= BoxTankLeast && sizes[HullHalf] <= middleAcross && sizes[TurretHalf] >= BoxTankLeast && sizes[TurretHalf] <= middleAcross
			&& sizes[HullBack] >= 0 && sizes[HullFront] - sizes[HullBack] >= BoxTankLeast && sizes[HullFront] <= GridAlong
			&& sizes[TurretBack] >= 0 && sizes[TurretFront] - sizes[TurretBack] >= BoxTankLeast && sizes[TurretFront] <= GridAlong
			&& sizes[HullBottom] >= 0 && sizes[Deck] - sizes[HullBottom] >= BoxTankLeast && sizes[TurretTop] - sizes[Deck] >= BoxTankLeast && sizes[TurretTop] <= GridUp
			&& sizes[GunHalf] >= 1 && sizes[GunHalf] * Cell <= BoxBarrelHalfMost && sizes[GunHalf] < sizes[TurretHalf] && sizes[GunLow] >= sizes[Deck] && sizes[GunLow] + 2 * sizes[GunHalf] <= sizes[TurretTop]
			&& sizes[Muzzle] >= sizes[TurretFront] + BoxTankLeast && sizes[Muzzle] <= GridAlong;
	};
	// A search: a size at a time, by the steps given, the first step that matches better taken, until none does or the
	// steps run out. The score where it ends.
	int steps = 0;
	auto search = [&](int sizes[Sizes], bool withGun, int stride, std::initializer_list<int> bys, int most) {
		const int count = withGun ? Sizes : GunHalf;
		double best = match(sizes, withGun, stride);
		for (bool better = true; better && steps < most; )
		{
			better = false;
			for (int which = 0; which < count && !better && steps < most; ++which)
				for (const int by : bys)
				{
					int tried[Sizes];
					std::copy(sizes, sizes + Sizes, tried);
					tried[which] += by;
					if (!fits(tried)) continue;
					++steps;
					const double score = match(tried, withGun, stride);
					if (score > best + 1e-9)
					{
						best = score;
						std::copy(tried, tried + Sizes, sizes);
						better = true;
						break;
					}
				}
		}
		return best;
	};
	// From each turret to start from: the hull and turret, then the gun with them, in steps of two cells on every other
	// pixel (on the game's finer bodies: on the coarse ones a cell on every pixel); the best of the three then a cell at a
	// time on every pixel.
	int size[Sizes];
	std::copy(first, first + Sizes, size);
	double bestOfAll = -1.0;
	for (const float share : BoxTurretStarts)
	{
		int now[Sizes];
		std::copy(first, first + Sizes, now);
		now[TurretHalf] = std::max(BoxTankLeast, (int)std::lround(first[HullHalf] * share));
		steps = 0;
		double best = search(now, false, VOXELSCALE, { VOXELSCALE, -VOXELSCALE, 2 * VOXELSCALE, -2 * VOXELSCALE }, BoxTankSteps);
		if (armed) best = search(now, true, VOXELSCALE, { VOXELSCALE, -VOXELSCALE, 2 * VOXELSCALE, -2 * VOXELSCALE }, BoxTankSteps);
		if (best > bestOfAll)
		{
			bestOfAll = best;
			std::copy(now, now + Sizes, size);
		}
	}
	steps = 0;
	if (VOXELSCALE > 1) bestOfAll = search(size, armed, 1, { 1, -1, 2, -2 }, BoxTankFineSteps);
	// The hollow under its belly between its tracks, as its front and back drawings show it: the columns round its middle
	// whose lowest drawn row is BellyLeast rows or more above the tracks' lowest; as wide as they, as high as the least of
	// them is (the drawing's rows at its front end are heights). The narrower and lower of the two drawings'.
	float bellyHalf = 1e9f, bellyHigh = 1e9f;
	for (const int d : { Front, (Front + 4) % 8 })
	{
		std::vector<int> lowest(FrameSize, -1);
		int tracks = -1;
		for (int column = 0; column < FrameSize; ++column)
			for (int row = 0; row < FrameSize; ++row)
				if (solid.frame[d][row * FrameSize + column]) { lowest[column] = row; tracks = std::max(tracks, row); }
		int left = FloorX, right = FloorX - 1, notch = tracks;
		while (left - 1 >= 0 && lowest[left - 1] >= 0 && lowest[left - 1] <= tracks - BellyLeast) notch = std::min(notch, tracks - lowest[--left]);
		while (right + 1 < FrameSize && lowest[right + 1] >= 0 && lowest[right + 1] <= tracks - BellyLeast) notch = std::min(notch, tracks - lowest[++right]);
		if (right < left || tracks < 0)
		{
			bellyHalf = bellyHigh = 0.0f;
			break;
		}
		bellyHalf = std::min(bellyHalf, (right + 1 - left) * 0.5f / PixelsAcross);
		bellyHigh = std::min(bellyHigh, (float)notch);
	}
	// The hull's and the turret's cells: each box as far as the drawings leave it (see carve: a turret's sides slope as its
	// drawings have them, the hull's ends too), the belly hollow. (The gun is made a barrel later: see mountBarrels.)
	const float bellyTop = UpFrom + size[HullBottom] * Cell + bellyHigh;
	for (int across = 0; across < GridAcross; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				const int cell = cellIndex(across, along, up);
				if (!carved[cell]) continue;
				const int fromMiddle = across < middleAcross ? middleAcross - across : across + 1 - middleAcross;
				if (fromMiddle <= size[HullHalf] && along >= size[HullBack] && along < size[HullFront] && up >= size[HullBottom] && up < size[Deck])
				{
					if (std::abs(cellRight(across)) < bellyHalf && cellUp(up) < bellyTop) continue;
					owner[cell] = PartCodes[0];
				}
				else if (fromMiddle <= size[TurretHalf] && along >= size[TurretBack] && along < size[TurretFront] && up >= size[Deck] && up < size[TurretTop])
					owner[cell] = PartCodes[1];
			}
	if (!armed) return false;
	// The gun, one barrel on the middle line; where its side drawing has it, for its colours (see mountBarrels).
	gun.barrels = 1;
	gun.right[0] = 0.0f;
	gun.radius = size[GunHalf] * Cell;
	gun.root = AlongFrom + size[TurretFront] * Cell;
	gun.muzzle = AlongFrom + size[Muzzle] * Cell;
	gun.height = UpFrom + (size[GunLow] + size[GunHalf]) * Cell;
	gun.from = std::clamp((int)std::floor(FloorX + gun.root * PixelsAcross), 0, FrameSize - 1);
	gun.to = std::clamp((int)std::floor(FloorX + gun.muzzle * PixelsAcross) - 1, gun.from, FrameSize - 1);
	gun.top = std::clamp((int)std::floor(FloorY - gun.height - gun.radius), 0, FrameSize - 1);
	gun.bottom = std::clamp((int)std::floor(FloorY - gun.height + gun.radius), gun.top, FrameSize - 1);
	return true;
}

/// XPiratez draws the carriage, shield and gunner on one sheet. Intersecting
/// all eight silhouettes leaves only their common centre (#410). Reconstruct
/// the separate solids in game voxels, sampling their colours before contrast
/// or outline removal. Other layouts keep the ordinary turret builder.
static std::unique_ptr<VoxelUnitModel> fieldGun(const PartFrames &part, const SDL_Color *palette,
	const std::vector<int> solidOnTop[8])
{
	Gun gun;
	if (!findGun(part, -1, gun) || gun.muzzle < 12 * VOXELSCALE) return nullptr;
	// Coordinates in the native 64x64 side view. If the sheet has changed,
	// a transparent sample sends the sheet back to the normal builder.
	auto ink = [&](int x, int y) { return part.at(RightSide, x * VOXELSCALE, y * VOXELSCALE); };
	const Uint8 steel = ink(45, 31), light = ink(20, 31), dark = ink(45, 33);
	const Uint8 plate = ink(29, 29), trim = ink(39, 27), black = ink(26, 32);
	const Uint8 helmet = ink(17, 22), face = ink(18, 26), shade = ink(16, 26), cloth = ink(18, 36);
	if (!steel || !light || !dark || !plate || !trim || !black || !helmet || !face || !shade || !cloth) return nullptr;

	auto square = [](float n) { return n * n; };
	auto gunner = [&](float x, float y, float z) -> Uint8 {
		// Helmet, brim and face. The gunner leans forward over the controls.
		const float head = square(x) + square(y + 8.5f);
		if (z >= 15.5f && head + square(z - 15.5f) < 7)
			return z < 16 || x > 2 ? black : z > 17.5f ? dark : helmet;
		if (z > 12 && z < 16 && head < 4)
		{
			if (y < -9) return helmet;
			if (z > 14.5f && x > 0.5f && x < 1.5f && y > -8) return cloth;
			return y > -8 && z > 13 ? face : shade;
		}
		// Shoulder guards and forearms angled down to the grips.
		const float arm = square(x - 3.5f), forearm = z - 9 + (y + 5) * 0.45f;
		if (arm + square(y + 9) + square(z - 11.5f) < 4)
			return z < 11 ? dark : z > 12 && x < 4.5f ? light : steel;
		if (y > -10 && y < -4 && arm + square(forearm) < 1.3f)
			return y > -5 || forearm < 0 ? shade : face;
		const float back = y + 10 - (z - 7) * 0.2f;
		if (z >= 5 && z < 13 && square(x / 3) + square(back / 2.5f) < 1)
		{
			if (z < 7) return z < 6 ? cloth : dark;
			if (std::abs(x - 1.5f) < 0.4f) return steel;
			return back < -1 || z < 9 ? black : plate;
		}
		// Knees, folded legs and boots between the two trails.
		const float leg = square(x - 1.6f);
		if (y > -13 && y < -6 && leg + square(z - 1.25f) < 1.6f) return y < -10 ? dark : cloth;
		if (y > -11 && y < -5 && leg + square(z - 5) < 2.5f) return z > 5 ? shade : cloth;
		if (z < 5 && leg + square(y + 6.5f) < 2) return y > -6 ? shade : cloth;
		return 0;
	};

	// x is distance from the centreline. The wheels sit outboard of the
	// split trails, leaving open space below the axle and beside the crew.
	auto paint = [&](float x, float y, float z) -> Uint8 {
		const float dy = y - 2, dz = z - 4, radius2 = dy * dy + dz * dz;
		if (x < 9 && radius2 < 1) return x > 8.5f ? dark : dz > 0 ? light : steel;
		if (x > 6 && x < 8 && radius2 < 16)
		{
			if (radius2 > 10) return radius2 > 13 ? dark : z > 4 ? light : steel;
			const bool spoke = std::min(std::abs(dy), std::abs(dz)) < 0.3f || std::abs(std::abs(dy) - std::abs(dz)) < 0.4f;
			if (x < 7.5f && spoke) return steel;
		}
		const float rail = z - (3.5f + y * 0.18f);
		if (y < 2 && y > -16 && std::abs(x - (4 - y * 0.35f)) < 0.7f && std::abs(rail) < 0.7f)
			return rail > 0.4f ? light : rail > 0 ? steel : dark;
		if (y < -15 && y > -16.5f && x > 8 && x < 11 && z < 2) return z > 1.5f ? light : dark;

		// Stepped shield, armoured breech and its support over the axle.
		if (y > 5 && y < 6 && x < 10)
		{
			const float bottom = x < 8 ? 3 : 7, top = x < 3 ? 13 : 15;
			if (z >= bottom && z < top)
			{
				if (z < bottom + 0.75f || z >= top - 0.75f || x >= 9.25f ||
					(x >= 7.25f && x < 8 && z < 7) || (x >= 3 && x < 3.75f && z > 13)) return trim;
				return z < 6 || y < 5.5f ? helmet : plate;
			}
		}
		if (x < 2.5f && y > -5 && y < 6 && z >= 8 && z < 12)
		{
			if (z > 11) return plate;
			return z < 10 && y < 0 && (int(-y) % 2) ? cloth : black;
		}
		if (x < 3 && y >= 0 && y < 6 && z >= 4 && z < 9) return z > 7 ? steel : dark;
		if (x < 4 && y >= -6 && y < -4 && z >= 8 && z < 9) return steel;
		return y < -4 ? gunner(x, y, z) : 0;
	};

	// Keep the full volume for hits, but emit only the exposed skin. The
	// grid holds palette indices until each solid cell is marked as torso.
	std::vector<Uint8> cells(GridCells);
	std::vector<int> filled;
	constexpr int scale = VOXELSCALE;
	constexpr int floorCell = (int)(-UpFrom / Cell), topCell = (int)((18 * scale - UpFrom) / Cell);
	// Cap the helmet at the 18-voxel standing height. Leave a margin on
	// all six sides for the neighbour checks below.
	for (int a = 0; a < GridAcross; ++a)
		for (int b = 0; b < GridAlong; ++b)
		{
			const float x = std::abs(cellRight(a)) / scale, y = cellAhead(b) / scale;
			if (x >= 11 || y < -17 || y >= 6) continue;
			for (int c = floorCell; c < topCell; ++c)
			{
				const int index = cellIndex(a, b, c);
				cells[index] = paint(x, y, cellUp(c) / scale);
				if (cells[index]) filled.push_back(index);
			}
		}
	auto model = std::make_unique<VoxelUnitModel>();
	const int stride = GridUp * GridAlong;
	for (int i : filled)
	{
		const Uint8 colour = cells[i];
		cells[i] = PartCodes[0];
		if (cells[i - 1] && cells[i + 1] && cells[i - GridUp] && cells[i + GridUp] && cells[i - stride] && cells[i + stride]) continue;
		model->right.push_back(cellRight(i / stride));
		model->ahead.push_back(cellAhead(i / GridUp % GridAlong));
		model->up.push_back(cellUp(i % GridUp));
		model->part.push_back(PartCodes[0]);
		model->colours.insert(model->colours.end(), 16, colour);
	}
	model->views.assign(model->part.size(), 0xFFFF);
	model->addedFrom = model->part.size();
	gun.barrels = 1;
	gun.right[0] = 0;
	gun.root = 6 * scale;
	mountBarrels(*model, cells, gun, PartCodes[0], (10 * scale - UpFrom) / Cell, 0, part, palette);
	makeHits(*model, cells, solidOnTop);
	return model;
}

#if VOXELSCALE == 1
// A swarm has no front or sides to intersect. Each connected patch of ink
// in the mod's first pose supplies one insect, with its own colour and path.
// Generate the loop on the builder thread, never from the simulation RNG.
std::unique_ptr<VoxelUnitModel> VoxelBodies::makeSwarm(std::vector<Uint8> picture, int tiles, int height, const SDL_Color *palette)
{
	if (picture.size() != FrameSize * FrameSize || (tiles != 1 && tiles != 2) || height < 6 || height > 32 || !palette)
		return nullptr;
	struct Insect { float x, y; Uint8 shell, wing; };
	std::vector<Insect> insects;
	auto light = [&](Uint8 index) {
		const SDL_Color &c = palette[index];
		return 3 * c.r + 6 * c.g + c.b;
	};
	// Eight neighbours keep diagonally drawn wings attached. Limit both the
	// work and the geometry for modded sheets that contain solid artwork.
	for (int start = 0; start < FrameSize * FrameSize; ++start)
	{
		if (!picture[start]) continue;
		Uint8 shell = picture[start], wing = shell;
		std::array<int, 32> patch;
		patch[0] = start;
		picture[start] = 0;
		int count = 1, x = 0, y = 0;
		for (int i = 0; i < count; ++i)
		{
			const int u = patch[i] % FrameSize, v = patch[i] / FrameSize;
			x += u;
			y += v;
			for (int row = std::max(0, v - 1); row <= std::min(FrameSize - 1, v + 1); ++row)
				for (int col = std::max(0, u - 1); col <= std::min(FrameSize - 1, u + 1); ++col)
				{
					const int at = row * FrameSize + col;
					const Uint8 ink = picture[at];
					if (!ink) continue;
					if (count == (int)patch.size()) return nullptr;
					patch[count++] = at;
					picture[at] = 0;
					if (light(ink) < light(shell)) shell = ink;
					if (light(ink) > light(wing)) wing = ink;
				}
		}
		if (insects.size() >= 96) return nullptr;
		insects.push_back({float(x) / count, float(y) / count, shell, wing});
	}
	if (insects.size() < 3) return nullptr;

	// A distant insect may be a single dot. Borrow its wing highlight
	// from the same colour ramp in this drawing so the wings still read.
	Uint8 highlights[16] = {};
	for (const auto &bug : insects)
	{
		Uint8 &ink = highlights[bug.wing >> 4];
		if (!ink || light(bug.wing) > light(ink)) ink = bug.wing;
	}
	for (auto &bug : insects)
		if (bug.wing == bug.shell) bug.wing = highlights[bug.shell >> 4];

	// Preserve the spread of the drawing. Distribute depth along a chord
	// of the footprint, with space for a small orbit and beating wings.
	const auto xs = std::minmax_element(insects.begin(), insects.end(), [](const Insect &a, const Insect &b){ return a.x < b.x; });
	const auto ys = std::minmax_element(insects.begin(), insects.end(), [](const Insect &a, const Insect &b){ return a.y < b.y; });
	const float width = xs.second->x - xs.first->x, tall = ys.second->y - ys.first->y;
	if (width < 1 || tall < 1) return nullptr;
	auto model = std::make_unique<VoxelUnitModel>();
	model->unit = 0.75f;
	model->swarm = true;
	model->highest = (float)height;
	model->frames.resize(AnimFrames);
	const float step = model->unit * Cell;
	const float radius = 8 * tiles / step - 8; // orbital travel plus the longest wing
	const float altitude = height / step;
	constexpr float wave[] = {0, 0.7071f, 1, 0.7071f, 0, -0.7071f, -1, -0.7071f};
	for (int frame = 0; frame < AnimFrames; ++frame)
	{
		auto &shape = model->frames[frame];
		const size_t cells = insects.size() * 40;
		shape.right.reserve(cells);
		shape.ahead.reserve(cells);
		shape.up.reserve(cells);
		shape.colour.reserve(cells);
		for (int i = 0; i < (int)insects.size(); ++i)
		{
			const auto &bug = insects[i];
			const float lateral = 1.8f * ((bug.x - xs.first->x) / width - 0.5f);
			// A golden-ratio step separates neighbours in depth. Stagger
			// orbits and wing beats independently to avoid a pulsing sheet.
			const float depth = 2 * std::fmod((i + 1) * 0.618034f, 1.0f) - 1;
			const int phase = (i * 3 + (i % 2 ? frame : 8 - frame)) & 7;
			const float x = radius * lateral + 3 * wave[phase];
			const float y = radius * depth * std::sqrt(1 - lateral * lateral) + 3 * wave[(phase + 2) & 7];
			const float z = 5 + (altitude - 10) * (ys.second->y - bug.y) / tall + 1.5f * wave[(phase + i / 2) & 7];
			const int yaw = (i * 5 + (phase >= 4 ? 1 : 0)) & 7;
			const float dx = wave[yaw], dy = wave[(yaw + 2) & 7];
			auto cube = [&](int across, int along, int up, Uint8 colour) {
				shape.right.push_back((x + across * dy + along * dx) * Cell);
				shape.ahead.push_back((y - across * dx + along * dy) * Cell);
				shape.up.push_back((z + up) * Cell);
				shape.colour.push_back(colour);
			};
			// Thorax, segmented abdomen, eyes, tucked legs and swept wings.
			cube(0, 2, 1, bug.shell);
			cube(0, 2, 0, bug.shell);
			for (int k = -1; k <= 1; ++k)
			{
				cube(0, k, 0, bug.shell);
				cube(0, k, 1, bug.shell);
			}
			cube(0, -2, 0, bug.shell);
			cube(0, -2, 1, bug.wing);
			cube(0, 0, 2, bug.shell);
			cube(0, -3, 0, bug.shell);
			const int beat = (int)wave[(2 * phase + (i & 2)) & 7];
			for (int side : {-1, 1})
			{
				cube(side, 2, 1, bug.wing);
				cube(side, 1, 1, bug.shell);
				cube(side, 1, -1, bug.shell);
				cube(side, -1, -1, bug.shell);
				cube(side, 1, 0, bug.shell);
				cube(side, 0, 0, bug.shell);
				cube(side, -1, 0, bug.shell);
				cube(side, 0, 1, bug.shell);
				cube(2 * side, 0, 1 + beat, bug.wing);
				cube(2 * side, -1, 1 + beat, bug.wing);
				cube(3 * side, 0, 1 + 2 * beat, bug.wing);
				cube(3 * side, -1, 1 + 2 * beat, bug.wing);
				cube(3 * side, -2, 1 + 2 * beat, bug.wing);
				cube(4 * side, -1, 1 + 2 * beat, bug.wing);
			}
		}
		shapeHits(shape);
	}
	// The renderer and shot tests use frames. Keep the rest pose for callers
	// that sample the static body, such as shadows and impact particles.
	const auto &rest = model->frames.front();
	model->right = rest.right;
	model->ahead = rest.ahead;
	model->up = rest.up;
	model->part.assign(rest.colour.size(), VoxelUnitModel::Torso);
	model->colourStep = 1;
	model->colours = rest.colour;
	model->addedFrom = rest.colour.size();
	return model;
}
#endif

std::unique_ptr<VoxelUnitModel> VoxelBodies::makeModel(PartFrames parts[PartCount], const std::vector<Uint8> composite[8], const HeldItem items[2],
	const std::vector<std::vector<Uint8>> &deaths, const std::vector<Uint8> &corpse, const HeldItem &lying, const WalkFrames &walks, bool aiming, const Routine &routine,
	const SDL_Color *palette)
{
	if (!parts[0].any) return nullptr;
	useGrid(routine.big ? 2 : 1);
	if (routine.relief && routine.whole && !routine.big) return reliefModel(parts[0], deaths, corpse, lying, palette, routine, walks);
	// (The unit table's "walk: frames" and "parts: colours", for a body drawn on one frame, one tile big, by name: its legs
	// by what its walk moves, from the front and the right side, and the colour groups that are parts of their own;
	// read from its drawings as drawn, before their outlines go. See walkLegsOf and colourPartGroups.)
	std::vector<Uint8> walkLegs[2];
	const bool detectedLegs = (routine.legsByWalk || !walks.front[0].empty()) && routine.whole && !routine.big
		&& routine.humanoid && routine.legsSwing && walkLegsOf(parts[0], walks, false, walkLegs);
	bool legsWalked = routine.legsByWalk && detectedLegs;
	const Uint16 partGroups = routine.colourParts && routine.whole && !routine.big ? colourPartGroups(parts[0], walks) : 0;
	// (A tank the unit table names "shape: tank", hull, turret and gun drawn in one picture a side: two boxes fitted to
	// its drawings, see boxTank. Drawn by a walker's routine, it walks on no legs.)
	const bool boxed = routine.big && routine.whole && routine.traits.boxTank;
	// (a hull: a big unit that doesn't walk. One drawn by a walker's routine but without walk frames is a hull too: XPiratez's
	// truck turret, a turret drawn by the Sectopod's routine that never moves.)
	const bool bigHull = routine.big && (boxed || !(routine.legsSwing && walks.any));
	// (A turret: two tiles by two and unable to move, mounted on a vehicle. It alone is made a plain block and painted
	// from all eight drawings (see levelOff): the owner, "leave all units as before only the turrets (2x2) that cant
	// move make as simple shapes decorated from sprites and plop them on top of respective vehicles". Tanks, hover
	// tanks and the Cyberdisc keep the shape their eight drawings leave.)
	// (And a turret one tile big that the unit table names "shape: turret", a gun on a mount standing on a ring of
	// wire: carved from its eight drawings its ring and post went, thin as they are, and what was left of the gun hung
	// in the air, a lump: "turret hovers, when it shouldn't. Also, could use barrel definition", a player, GitHub issue
	// #250. The same block, standing on the floor, with its gun.)
	const bool smallTurret = routine.whole && !routine.big && routine.traits.smallTurret;
	const bool turret = (routine.big && routine.still) || smallTurret;
	if (turret && routine.big && routine.whole) centreMount(parts[0]);
	// (A tank: a hull with a turret of its own, whose drawings are on the left arm's frames, see VoxelUnits::modelFor.
	// Each is made a plain block as a turret is, the hull's and on it the turret's with its barrel, and painted from all
	// eight drawings: "turret, and body as seperate voxel models stacked", a player, GitHub issue #188.) The hull keeps
	// the shape its drawings leave, cut flat (see flattenHull); the turret is a plain block with its barrel (see levelOff).
	const bool tank = bigHull && !turret && (parts[1].any || boxed);
	// (A big walker the unit table names "sculpt: sides", a frog: its shape is its four drawings' from front, back and
	// sides alone, rounded between them (see roundPlan), and each of its cubes is painted by the drawing it is turned
	// to, as a humanoid's. Cut by all eight with one forgiven, as big walkers are, it had no legs to tell and no gap
	// under its belly: the owner, "frog is awful/ we must revisit its generator! (It looks like a green blob)". By
	// name only: UFO's Sectopod and Reaper agree less with their eight drawings made so (0.51 to 0.45 and 0.47 to
	// 0.43 of outline in common: fatter seen from the quarters), and stay as they were.)
	const bool fourSided = routine.big && !bigHull && routine.sides;
	SlantOnly = routine.big && !bigHull;
	RoundTrunk = routine.traits.roundTrunk;
	// (the unit table's "sculpt: profiles": shaped by the drawings from front, back and sides, see roundByDiagonals)
	// (and a big walker drawn on one frame so named: XCF's Chryssalid mother, see the tail below)
	const bool profiles = routine.traits.profiles && (!routine.big || (routine.whole && !bigHull && !boxed));
	const bool bigProfiles = profiles && routine.big;
	EarsApart = routine.traits.earsApart;
	Feminine = routine.traits.feminine;
	SweptTailCells.clear();
	TubeTailGroup = -1;
	// (A long body on four legs, a dog or a cat, named so by the mod's rules: made from its side drawings, see longBody
	// and profile.)
	// (a long body: a beast the mod's rules name; and any thin thing drawn longer than wide, a snake: see profile)
	// (A creature on thin legs spread round it, the unit table's "legs: N": how many a side; see spreadLegs. No long
	// body, whatever else the table calls it.)
	const int legsASide = routine.whole && !turret && !tank ? routine.traits.legsPerSide : 0;
	LegThinNow = legsASide ? legThin(parts[0]) : LegThin;
	const bool beast = routine.whole && !routine.big && !smallTurret && !legsASide && longBody(parts[0]) && (routine.beast || thinDrawing(parts[0]));
	LongReading longReading = beast ? readLong(parts[0], routine.beast) : LongReading(); // (its length is found with its shape: see longShape)
	longReading.slender = routine.traits.slender;
	float beastLegsTop = 0.0f;
	std::vector<int> onTop[8], solidOnTop[8];
	partsOnTop(parts, composite, onTop);
	if (routine.big)
	{
		PartFrames solid = parts[0]; // (a big unit is drawn on one frame: see Routine)
		keepSolid(solid);
		PartFrames solidParts[PartCount];
		solidParts[0] = solid;
		partsOnTop(solidParts, composite, solidOnTop);
	}
	else
	{
		std::copy(onTop, onTop + 8, solidOnTop);
	}
	if (routine.traits.fieldGun && routine.big && routine.whole && routine.still)
	{
		if (auto model = fieldGun(parts[0], palette, solidOnTop))
		{
			makeFalls(*model, deaths, corpse, lying, palette, true, true, false, routine.traits.wreckTall ? 0.0f : WreckTallest * VOXELSCALE);
			return model;
		}
	}
	removeOutlines(parts, palette);
	addContrast(parts, palette, routine.traits.spriteHighlights);

	// (A turret's or a tank's gun: see findGun. How many barrels the unit table says it has, the word "barrels:"; none
	// said, as many as its drawings show, one or two.)
	const int barrelsWanted = routine.traits.barrels;
	const bool gunSides = routine.traits.gunSides; // (its barrels on the turret's sides, by the unit table: see findGun)
	const int turretTurn = routine.traits.turretTurn; // (a tank's turret turned from its hull, eighths of a turn to the right)
	Gun mounted;
	PartFrames gunFrames;
	bool gunFound = false;

	// The parts' shapes, each claiming its cells in this order (the torso first).
	std::vector<Uint8> owner(GridCells, 0);
	bool leaning = false; // (a creature on one frame whose drawings are no standing body's seen along the slant: see below)
	float headBottom = 1e9f; // (a person's head begins here: see standardBody and the colours below)
	if (boxed)
	{
		// (a tank of two boxes fitted to its drawings, its gun found in them as a turret's: see boxTank)
		PartFrames solid = parts[0];
		if (!OneBody) keepSolid(solid);
		if ((gunFound = boxTank(solid, barrelsWanted, owner, mounted))) gunFrames = solid;
	}
	else if (routine.whole)
	{
		// all of it on one frame: each run of each row its own slice (two legs stay two, an arm beside the body its own); a
		// big unit's fine detail (the sparks and streaks of a hover field, a pixel or two wide) left out of its solid
		// shape, for the views' pieces to show as the drawings do (see matchViews)
		PartFrames solid = parts[0];
		// (with one body for every side, see OneBody, no view's pieces show that detail: it stays in the shape, a
		// Cacodemon's horns with it)
		if (routine.big && !OneBody) keepSolid(solid);
		// (a creature on thin legs: its body is its drawings' thick part; its legs are made after, see spreadLegs)
		if (legsASide) solid = thickPart(solid);
		// (a big unit's rows aren't heights: its four tiles' pictures stand on floors 8 rows apart, see tileFloorRows; its
		// shape is the 8 views' alone, strictly, but for a big walker's: its frames, as a one-tile unit's, don't quite
		// agree, and a strict hull of them lost its shell and horns)
		// (a long body, a beast on four legs: its side drawings' outline, see profile)
		const std::vector<Uint8> shape = routine.big || smallTurret ? std::vector<Uint8>(GridCells, 1) : beast ? longShape(solid, beastLegsTop, routine.beast, longReading) : limb(solid, RightSide);
		// (a thin thing drawn on one frame, a snake, a spider on long legs: carved as a limb is, see LimbCarveReach)
		// (a long body has its width from its own side drawing, see profile: the other drawings don't cut it)
		const bool thin = !routine.big && !smallTurret && thinDrawing(solid);
		// (A humanoid's shape is its frontal and side drawings' and no more: the owner, of a civilian cut by all eight,
		// "Just create a model from frontal and side and that is it. You can ignore the other positioning!", "use only
		// frontal sprite and back look and the front and left for side depth / profile. Diagonal only for colouring and
		// not for shape!!". So a body on one frame that is one tile big, no long one and no thin one, is its slices,
		// made from its front and right side (see limb), cut by the four drawings from its front, back and sides alone,
		// strictly: what a quarter drawing has or hasn't changes nothing of its shape.)
		// (Only for a person, a unit the table names "humanoid: standard": the owner, "For humanoids i ment only
		// people!", "Leave old units as they were before!", "Make fixes on per unit basis always". Every other body on
		// one frame is cut by all eight of its drawings, one forgiven, as it always was.)
		// (And a body the table names "sculpt: profiles", the same way, the diagonal drawings then rounding it off by a
		// voxel at most: see roundByDiagonals.)
		const bool humanoid = (routine.standard || profiles) && !routine.big && !beast && !thin;
		const int lowCardinals = Cardinals & ~(1 << ((Front + 4) % 8));
		std::vector<Uint8> hull = beast ? std::vector<Uint8>(GridCells, 1) : humanoid ? carve(solid, 0, shape, 0, false, Cardinals, lowCardinals, FeetZone)
			: fourSided || bigProfiles ? carve(solid, 0, shape, 0, false, Cardinals)
			: carve(solid, bigHull || smallTurret ? 0 : 1, shape, thin ? LimbCarveReach : 0);
		// (An upright creature that the cut leaves headless: its drawings are read level as well. Some are drawn as a
		// thing standing is looked at, not as the views' slant would show it: a head held forward no lower from the
		// front than from behind. Cut along the slant alone, what stands off such a body's middle goes wherever two
		// drawings differ so: XPiratez's Baron of Hell and its Imp, both drawn leaning, had no head from the front. So
		// where under HeadKept of the top of the front drawing is left, seen level, the cut is made again with both
		// readings. Not for every upright body: a civilian drawn standing straight keeps its head either way and came
		// out a tenth fatter.)
		if (humanoid && upright(solid) && topShown(solid, hull) < HeadKept)
		{
			hull = carve(solid, 0, shape, 0, true, Cardinals, lowCardinals, FeetZone);
			leaning = true;
		}
		if (humanoid && profiles) roundByDiagonals(solid, hull);
		else if (!routine.standard && !beast && !routine.big && !thin && upright(solid) && topShown(solid, hull) < HeadKept)
		{
			hull = carve(solid, 1, shape, 0, true);
		}
		if (fourSided) roundPlan(hull);
		if (bigProfiles) roundByDiagonals(solid, hull);
		if (turret) levelOff(solid, hull);
		// (a turret's gun: found in its drawings here, made once the body is done: see findGun and mountBarrels)
		if (turret && (gunFound = emplacementGun(solid, routine.traits, mounted))) gunFrames = solid;
		if (tank) flattenHull(hull);
		for (int i = 0; i < GridCells; ++i) if (shape[i] && hull[i]) owner[i] = PartCodes[0];
		// (A big walker the table names "sculpt: profiles": what its side drawings draw behind its middle, its tail and
		// the back of its head, is its own, as a tail drawn with the legs is (see profileTail): a tail on the ground far
		// behind is drawn along the floor in the front and back drawings, not up the slant as it would be seen, and the
		// cut by those drawings left the body without it, a lump; tester mumble on GitHub issue #291, of X-Com Files'
		// Chryssalid mother: "its overly relying on side profile contradictions and just smoothing it all into a potato".)
		if (bigProfiles)
		{
			std::vector<Uint8> behind(GridCells, 0);
			for (int along = 0; along < GridAlong; ++along)
			{
				if (cellAhead(along) >= 0.0f) continue;
				for (int across = 0; across < GridAcross; ++across)
					for (int up = 0; up < GridUp; ++up) behind[cellIndex(across, along, up)] = 1;
			}
			const std::vector<Uint8> tail = profileTail(solid, behind);
			for (int i = 0; i < GridCells; ++i) if (tail[i] && !owner[i]) owner[i] = PartCodes[0];
		}
		if (tank)
		{
			// the turret: its own drawings' block (its barrel is fine detail: nothing of it is left out), standing on
			// the hull: where there is air between them it reaches down to the hull's top
			std::vector<Uint8> gun = carve(parts[1], 0, std::vector<Uint8>(GridCells, 1));
			// (Its top as its front and side drawings have it: nothing of it higher, over each place across and along,
			// than those two show there, read as heights, TurretSlack lower for the slant they are drawn along. Its eight
			// outlines alone leave it one lump with a peak, the dome and what stands beside it run together: "turrets
			// could use better definition. Rocket tanks should roughly keep shape of rocket pods on sides", a player,
			// GitHub issue #201. So the dome rises above the pods beside it.)
			{
				std::vector<int> topFront(FrameSize, FrameSize), topSide(FrameSize, FrameSize);
				for (int column = 0; column < FrameSize; ++column)
					for (int row = FrameSize - 1; row >= 0; --row)
					{
						if (parts[1].frame[Front][row * FrameSize + column]) topFront[column] = row;
						if (parts[1].frame[RightSide][row * FrameSize + column]) topSide[column] = row;
					}
				for (int across = 0; across < GridAcross; ++across)
					for (int along = 0; along < GridAlong; ++along)
					{
						const int front = (int)std::floor(FloorX - cellRight(across) * PixelsAcross), side = (int)std::floor(FloorX + cellAhead(along) * PixelsAcross);
						const int row = front >= 0 && side >= 0 && front < FrameSize && side < FrameSize ? std::max(topFront[front], topSide[side]) : FrameSize;
						const float most = FloorY - row - TurretSlack;
						for (int up = 0; up < GridUp; ++up) if (cellUp(up) > most) gun[cellIndex(across, along, up)] = 0;
					}
			}
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
				{
					int lowest = -1, roof = -1;
					for (int up = 0; up < GridUp && lowest < 0; ++up) if (gun[cellIndex(across, along, up)]) lowest = up;
					if (lowest < 0) continue;
					for (int up = lowest - 1; up >= 0 && roof < 0; --up) if (owner[cellIndex(across, along, up)]) roof = up;
					for (int up = roof + 1; roof >= 0 && up < lowest; ++up) gun[cellIndex(across, along, up)] = 1;
				}
			// (Its barrel: where its side drawing runs out ahead of it thin: see findGun and mountBarrels, which makes it
			// once the body is done. "Tank barrel for cannon / laser / standard 1 barrel tank, should have a protruding
			// barrel, to give definition", the same issue; its outlines left the stub on the turret's face.)
			// (found in the turret's own drawings: turned from its hull, the turret looks right in another of the eight)
			gunFrames.any = parts[1].any;
			for (int d = 0; d < 8; ++d) gunFrames.frame[d] = parts[1].frame[(d - turretTurn + 8) % 8];
			gunFound = findGun(gunFrames, barrelsWanted, mounted, gunSides);
			for (int i = 0; i < GridCells; ++i) if (gun[i]) owner[i] = PartCodes[1];
		}
	}
	else
	{
		std::vector<Uint8> torso(GridCells, 0), neck(GridCells, 0);
		// (Not looked for on a body the unit table names "neck: none": XPiratez's Clickor, whose arms' frames, its lower
		// claws, begin at its waist, had its whole chest taken for a big head and its waist for the chin and neck under it:
		// a shallow piece at the front and a thin column behind, "just spinal cord between chest and hips", a player,
		// GitHub issue #259. Nor on a person, a standard humanoid: a person has no big head on a narrow torso, and a helmet
		// or a pack drawn above where the arms' frames begin read as one cut a slab out of the upper back, X-COM's own
		// soldiers' in Personal Armour too; a player, GitHub issue #291: "distortions like this should be checked across the
		// board with the model forming algo".)
		const bool chinLooked = !routine.traits.neckNone && !routine.standard;
		headAndTorso(parts[0], chinLooked ? chinEnd(parts[0], parts[1], parts[2]) : -1, torso, neck, routine.torsoDepth);
		// (and a body the table names "sculpt: profiles": by its drawings from front, back and sides, the diagonal ones
		// rounding it, see roundByDiagonals; unless those four leave under ProfilesKept of what all eight do: drawings
		// that disagree so, XPiratez's Tasoths' trunks drawn turned from the front, left no trunk at all)
		std::vector<Uint8> hull = routine.standard || profiles ? carve(parts[0], 0, torso, 0, false, Cardinals) : carve(parts[0], 1, torso);
		if (profiles && !routine.standard)
		{
			const std::vector<Uint8> eight = carve(parts[0], 1, torso);
			auto filled = [](const std::vector<Uint8> &cells) { return (float)std::count_if(cells.begin(), cells.end(), [](Uint8 cell) { return cell != 0; }); };
			if (filled(hull) < ProfilesKept * filled(eight)) hull = eight;
			else roundByDiagonals(parts[0], hull);
		}
		for (int i = 0; i < GridCells; ++i) if ((torso[i] && hull[i]) || neck[i]) owner[i] = PartCodes[0];
	}
	// The items in hand, where their frames show them, and the arms' skeletons (see ArmFrames): each from the top of its
	// drawing to its hand (on the item it holds, or the bottom of its drawing), as long as a free arm reaches.
	ItemPlace places[2];
	// (A body on one frame that is one tile big holds nothing: its drawing has no hands on an item, so the item hung in
	// the air before it, at a civilian's shoulder with its arms down. The owner: "floating pistol: In some sprites means
	// that pistol should be removed altogether!")
	const bool handless = routine.standard && routine.whole && !routine.big;
	const bool placed[2] = { !handless && placeItem(parts[RightItem], items[0].twoHanded, aiming, items[0].melee, places[0]),
		!handless && placeItem(parts[LeftItem], items[1].twoHanded, aiming, items[1].melee, places[1]) };
	// (A melee weapon that shares its hand drawing with longer ones is as much shorter than the drawing as its inventory
	// picture is shorter than the longest of theirs (HeldItem::share): its length from the hand that holds it, which
	// stays where the drawing has it. XPiratez draws its shiv, one inventory square, in the hand with its machete's
	// drawing: as long as the drawing, "the shiv ... I didn't even recognize it (the 1x1 knife, it looked like a
	// sword", a player, GitHub issue #223.)
	for (int hand = 0; hand < 2; ++hand)
	{
		if (!placed[hand] || items[hand].share >= 1.0f || places[hand].plate) continue;
		float grip[3], gripNow[3];
		gripOf(places[hand], items[hand].twoHanded, true, grip);
		places[hand].length = std::max(1.0f, places[hand].length * items[hand].share);
		gripOf(places[hand], items[hand].twoHanded, true, gripNow);
		for (int i = 0; i < 3; ++i) places[hand].middle[i] += grip[i] - gripNow[i];
	}
	// What it holds is held in front of it: an item whose own length lies inside the body for more than ItemInBody of
	// it (the hand frames only say where it is on the pictures; a deep body, a Muton's or a robe, reached out round
	// it) is moved ahead, half a voxel at a time, till it is not, ItemOutMost at most. The arms reach for it where it
	// is then. (A player, GitHub issue #207: "larger units ... have the gun imbedded in their stomach. While it being
	// slightly pushed in is fine, full inside the stomach is strange".)
	for (int hand = 0; hand < 2; ++hand)
	{
		if (!placed[hand] || places[hand].plate || routine.big || routine.whole) continue; // (a body drawn on one frame has its arms in it: the item lies on them)
		ItemPlace &place = places[hand];
		auto inBody = [&](float shift) {
			int in = 0;
			for (int step = 0; step < ItemSamples; ++step)
			{
				const float at = ((step + 0.5f) / ItemSamples - 0.5f) * place.length;
				const int across = (int)std::floor((place.middle[0] + at * place.along[0] - AcrossFrom) / Cell), along = (int)std::floor((place.middle[1] + shift + at * place.along[1] - AlongFrom) / Cell),
					up = (int)std::floor((place.middle[2] + at * place.along[2] - UpFrom) / Cell);
				if (across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp && owner[cellIndex(across, along, up)]) ++in;
			}
			return in;
		};
		float shift = 0.0f;
		while (shift < ItemOutMost && inBody(shift) * 100 > ItemSamples * ItemInBody) shift += Cell;
		place.middle[1] += shift;
	}
	std::vector<Uint8> skeletons[BodyParts];
	// (each arm's bones as placed: shoulder, elbow, hand; see the arms' colours below)
	struct ArmBones { bool any = false; float shoulder[3], elbow[3], hand[3], radius[2]; };
	ArmBones bones[BodyParts];
	{
		struct Arm { int part; bool right, holds, found; float shoulder[3], hand[3]; };
		Arm arms[2] = { { 1, false, false, false, {}, {} }, { 2, true, false, false, {}, {} } };
		for (Arm &arm : arms)
		{
			const int own = arm.right ? 0 : 1, other = 1 - own;
			arm.found = !tank && parts[arm.part].any && armEnd(parts[arm.part], arm.right, true, arm.shoulder); // (a tank's left arm's frames are its turret's)
			if (placed[own]) { gripOf(places[own], items[own].twoHanded, true, arm.hand); arm.holds = true; }
			else if (placed[other] && items[other].twoHanded && !places[other].upright) { gripOf(places[other], true, false, arm.hand); arm.holds = true; }
			else arm.found = arm.found && armEnd(parts[arm.part], arm.right, false, arm.hand);
		}
		float length = 0.0f, shoulders = 0.0f, legsTop = 0.0f;
		int found = 0;
		for (const Arm &arm : arms)
		{
			if (!arm.found) continue;
			if (!arm.holds) length = std::max(length, distance3(arm.shoulder, arm.hand) * ArmBend);
			shoulders += arm.shoulder[2];
			++found;
		}
		if (length <= 0.0f && found && !parts[3].any)
		{
			length = std::max(4.0f * VOXELSCALE, shoulders / found * ArmNoLegs);
		}
		else if (length <= 0.0f && found)
		{
			for (int d : { Front, RightSide })
			{
				for (int row = 0; row < FrameSize; ++row)
				{
					if (!runs(parts[3], d, row).empty()) { legsTop = std::max(legsTop, (float)(FloorY - row)); break; }
				}
			}
			length = std::max(4.0f * VOXELSCALE, (shoulders / found - legsTop) * ArmFromTorso);
		}
		for (const Arm &arm : arms)
		{
			if (!arm.found) continue;
			const ArmFrames frames(parts[arm.part]);
			const float bone = std::max(length, distance3(arm.shoulder, arm.hand) * 1.02f) * 0.5f;
			float shoulder[3], elbow[3], hand[3], radius[2];
			std::copy(arm.shoulder, arm.shoulder + 3, shoulder);
			std::copy(arm.hand, arm.hand + 3, hand);
			placeElbow(shoulder, hand, bone, frames, elbow);
			// (Posed arms, see below, with the unit table's "arms: elbow" for the units it names: a hand that holds its
			// item up, the arm's drawing ending well below it, PosedElbowUnder. The drawing's lower end is the elbow then,
			// no further ahead than the shoulder (the drawing's last row from the side is the forearm's, its middle ahead
			// of the elbow), the upper arm down to it and the forearm up to the item, each as long as that makes it. Two
			// bones of one length from the shoulder to a hand so near it fold far out, and the drawings, in which the arm
			// goes down, don't say which way: out behind the back, "arm is at awkward, tense angle (elbow behind back)
			// ... for that gun position, elbow should be facing almost straight down, with forearm up to hold gun", a
			// player, GitHub issue #240.)
			float drawnEnd[3];
			const bool elbowDrawn = (routine.arms & 24) == 24 && arm.holds && armEnd(parts[arm.part], arm.right, false, drawnEnd) && drawnEnd[2] < hand[2] - PosedElbowUnder && drawnEnd[2] < shoulder[2];
			if (elbowDrawn)
			{
				std::copy(drawnEnd, drawnEnd + 3, elbow);
				elbow[1] = std::min(elbow[1], shoulder[1]);
			}
			// (The unit table's "arms: reach", for the units it names: an arm whose hand holds its item well under the
			// shoulder hangs from the shoulder to the hand's height and reaches from there to the item, an upper arm down
			// and a forearm across, each as long as that makes it. XPiratez's Brutes are drawn with arms that hang to the
			// knee, and the arm on a pistol at the waist bent short from the front, hanging from the side: on two bones
			// of the free arm's length the elbow went down to the thigh and the forearm came back up to the pistol, an
			// arm hanging under a gun in the air: "Arm jank", a player, GitHub issue #249.)
			// (With "elbow" too, an elbow its drawing gives, under an item held up, is kept: TFTD's Tasoths reach for a pistol
			// held at the chest, and hold a rifle up at the snout on the elbow their drawings end at.)
			if ((routine.arms & 32) && !elbowDrawn && arm.holds && hand[2] < shoulder[2] - ReachUnder)
			{
				elbow[0] = shoulder[0];
				elbow[1] = std::min(shoulder[1], hand[1]);
				elbow[2] = hand[2] - ReachElbowLower;
			}
			armRadii(frames, shoulder, elbow, hand, radius);
			// Arms outside the body (the unit table's "arms: outside", for the units it names): a body drawn in a robe
			// is carved as wide as the robe, and the arms its drawings lay over the robe's sides were inside it, flat
			// stripes on its skin ("their arms are clearly outside robes, and should be painted OVER the robe, OR ...
			// extend the arms out", a player, GitHub issue #207). Each joint moves out to its own side till half its
			// bone's thickness is clear of the body; a hand on an item stays on it.
			if (routine.arms & 1)
			{
				const float side = arm.right ? 1.0f : -1.0f;
				auto clear = [&](float joint[3], float thick) {
					for (int step = 0; step < 24 * VOXELSCALE; ++step)
					{
						const int across = (int)std::floor((joint[0] - side * thick * 0.5f - AcrossFrom) / Cell), along = (int)std::floor((joint[1] - AlongFrom) / Cell),
							up = (int)std::floor((joint[2] - UpFrom) / Cell);
						if (across < 0 || along < 0 || up < 0 || across >= GridAcross || along >= GridAlong || up >= GridUp || owner[cellIndex(across, along, up)] != VoxelUnitModel::Torso) break;
						joint[0] += side * Cell;
					}
				};
				clear(shoulder, radius[0]);
				clear(elbow, std::max(radius[0], radius[1]));
				if (!arm.holds) clear(hand, radius[1]);
			}
			std::vector<Uint8> &cells = skeletons[arm.part];
			cells.assign(GridCells, 0);
			fillCapsule(cells, shoulder, elbow, radius[0]);
			fillCapsule(cells, elbow, hand, radius[1]);
			bones[arm.part].any = true;
			std::copy(shoulder, shoulder + 3, bones[arm.part].shoulder);
			std::copy(elbow, elbow + 3, bones[arm.part].elbow);
			std::copy(hand, hand + 3, bones[arm.part].hand);
			std::copy(radius, radius + 2, bones[arm.part].radius);
		}
	}
	for (int p = 1; p < BodyParts; ++p)
	{
		if (!parts[p].any || tank) continue;
		// the left arm is nearest the camera in direction 5, the right arm and the legs in 1; an arm's skeleton joins it
		// (a tail drawn with the legs, by the unit table: "tail: drawn" in the body's middle, "tail: swept" apart, see sweptTail)
		// ("tail: tube": the tail's own pixels taken out of the legs' drawings, and made apart, see splitTail and tubeTail)
		PartFrames tubeLegs, tubeOnly;
		const bool tube = PartCodes[p] == VoxelUnitModel::Legs && routine.traits.tubeTail && splitTail(parts[p], parts[0], tubeLegs, tubeOnly);
		const PartFrames &drawnPart = tube ? tubeLegs : parts[p];
		const int tail = PartCodes[p] != VoxelUnitModel::Legs || tube ? 0 : routine.traits.sweptTail ? 2 : routine.traits.drawnTail ? 1 : 0;
		// (a tube tail's legs as a swept tail's: a side drawing's row is the widest of its runs, the other leg's stride and
		// what is left of the tail beside it no second leg)
		std::vector<Uint8> shape = limb(drawnPart, PartCodes[p] == VoxelUnitModel::LeftArm ? LeftSide : RightSide, tube ? 2 : tail);
		// (With "sculpt: profiles" a tail drawn with the legs is what of the legs' drawings lies behind the torso's back,
		// by the drawings from front, back and sides, the diagonal ones rounding it: see profileTail. The legs end at the
		// torso's back: taken from the side drawings' runs, the tail's long one was taken for a leg's where it was the
		// widest in its row, and stood between the legs, short, the back jutting out over it.)
		const float tailFrom = profiles && tail ? torsoBack(parts[0]) - ProfileTailGap : -1e9f;
		if (profiles && tail)
			for (int along = 0; along < GridAlong; ++along)
			{
				if (cellAhead(along) >= tailFrom) continue;
				for (int across = 0; across < GridAcross; ++across)
					for (int up = 0; up < GridUp; ++up) shape[cellIndex(across, along, up)] = 0;
			}
		// (cut by the front and back drawings alone: see Cardinals)
		// (A limb drawn as a part of its own is still cut by all eight of its drawings, two of them forgiven: an arm
		// laid across the chest on a weapon is a bar slanting through the body, and its front and side drawings alone
		// make a plate of it as wide as it is from the front and as deep as it is from the side. Cut by the four
		// drawings from front, back and sides only, as the rest of a humanoid is, the limbs came out a fifth fatter
		// (the body's pixels outside its drawings 24.7% to 28.7% on 74 bodies), or, cut strictly, lost a soldier's left
		// arm a third and a Skeleton its feet.)
		// (with "sculpt: profiles", by the four drawings from front, back and sides, none forgiven, the diagonal ones
		// rounding it off by a voxel at most: see roundByDiagonals)
		// (a tube tail's legs are cut by their drawings with the tail in them: it hides the legs behind it there)
		std::vector<Uint8> hull = profiles ? carve(parts[p], 0, shape, LimbCarveReach, false, Cardinals) : carve(parts[p], 2, shape, LimbCarveReach);
		if (profiles) roundByDiagonals(parts[p], hull, LimbCarveReach);
		const bool skeleton = !skeletons[p].empty();
		// (Posed arms, the unit table's "arms: posed" for the units it names: an arm that has bones is where its bones
		// are, shoulder to elbow to the hand on what it holds; of what its drawings make of it, only what lies close to
		// the bones stays (see PosedShoulder). An item is placed by how it is held, pointing ahead, and the hand goes to it;
		// the arm as drawn, bent at the waist or hanging, stayed beside that one: "units in particular poses have
		// 'multiple' arms? I presume this is because the older, flawed arm code is still running, and leaves
		// leftovers", a player, GitHub issue #221.)
		const bool posed = (routine.arms & 8) && skeleton && bones[p].any;
		auto byBones = [&](int cell) {
			const float at[3] = { cellRight(cell / (GridUp * GridAlong)), cellAhead((cell / GridUp) % GridAlong), cellUp(cell % GridUp) };
			float nearest = 1e9f, where = 0.0f; // (how far from the bones' skin, and where along the arm: 0 the shoulder, 1 the hand)
			const float *ends[3] = { bones[p].shoulder, bones[p].elbow, bones[p].hand };
			for (int bone = 0; bone < 2; ++bone)
			{
				const float *a = ends[bone], *b = ends[bone + 1];
				const float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, ap[3] = { at[0] - a[0], at[1] - a[1], at[2] - a[2] };
				const float length2 = ab[0] * ab[0] + ab[1] * ab[1] + ab[2] * ab[2];
				const float t = length2 > 1e-9f ? std::clamp((ap[0] * ab[0] + ap[1] * ab[1] + ap[2] * ab[2]) / length2, 0.0f, 1.0f) : 0.0f;
				const float off[3] = { ap[0] - t * ab[0], ap[1] - t * ab[1], ap[2] - t * ab[2] };
				const float far = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]) - bones[p].radius[bone];
				if (far < nearest) { nearest = far; where = (bone + t) * 0.5f; }
			}
			// (more of the drawing at the shoulder, a pad, a sleeve's top; next to none at the hand)
			return nearest <= PosedShoulder + (PosedHand - PosedShoulder) * where;
		};
		for (int i = 0; i < GridCells; ++i) if (((shape[i] && hull[i] && (!posed || byBones(i))) || (skeleton && skeletons[p][i])) && !owner[i]) owner[i] = PartCodes[p];
		// (a swept tail is the legs' while the body is made, resting on the ground with them: joined to them, left where it
		// is by a body sat low; the body's once it is made, see SweptTailCells)
		if (tail == 2 || (tail && profiles))
		{
			std::vector<Uint8> swept;
			if (profiles)
			{
				std::vector<Uint8> behind(GridCells, 0);
				for (int along = 0; along < GridAlong; ++along)
				{
					if (cellAhead(along) >= tailFrom) continue;
					for (int across = 0; across < GridAcross; ++across)
						for (int up = 0; up < GridUp; ++up) behind[cellIndex(across, along, up)] = 1;
				}
				swept = profileTail(parts[p], behind);
			}
			else swept = sweptTail(parts[p]);
			SweptTailCells.assign(GridCells, 0);
			for (int i = 0; i < GridCells; ++i) if (swept[i] && !owner[i]) { owner[i] = VoxelUnitModel::Legs; SweptTailCells[i] = 1; }
		}
		if (tube)
		{
			const std::vector<Uint8> cells = tubeTail(tubeOnly, owner);
			SweptTailCells.assign(GridCells, 0);
			for (int i = 0; i < GridCells; ++i) if (cells[i] && !owner[i]) { owner[i] = VoxelUnitModel::Legs; SweptTailCells[i] = 1; }
		}
		// (arms outside the body, see above: the bones lie over the body where they touch it)
		if ((routine.arms & 1) && skeleton && (PartCodes[p] == VoxelUnitModel::LeftArm || PartCodes[p] == VoxelUnitModel::RightArm))
			for (int i = 0; i < GridCells; ++i) if (skeletons[p][i] && owner[i] == VoxelUnitModel::Torso) owner[i] = PartCodes[p];
	}
	// A body sculpted from its frontal drawings (the unit table's "sculpt: frontal", for the units it names; the owner:
	// the voxeliser "should maybe really look at the sprite frontals more (more than side positions) and carefully craft
	// body waist arms head and legs ... as drawn in sprites"): nothing of it stands outside what the front drawing or
	// the back drawing has drawn there (all the parts as the game lays them, along each drawing's own slant). The side
	// drawings give it its depth and no more: where they left the gap between an arm and the waist filled, or the legs
	// joined below the hips, the frontal outline cuts it open again.
	// (and a body the table names "sculpt: profiles": its front and back drawings set its outline, its side ones its depth)
	// (Only so far for it: a part the cut leaves under ProfilesKept of stays as it was. XPiratez's Tasoths' trunks and
	// arms, drawn turned from the front, went whole.)
	if ((routine.frontal || profiles) && !routine.big)
	{
		const int Back = (Front + 4) % 8;
		const std::vector<Uint8> uncut = profiles && !routine.frontal ? owner : std::vector<Uint8>();
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
				for (int up = 0; up < GridUp; ++up)
				{
					Uint8 &cell = owner[cellIndex(across, along, up)];
					if (!cell) continue;
					// (not a tail made by the side drawings, see profileTail: lying behind, it is drawn higher in the front
					// drawing than its artist drew it)
					if (profiles && (int)SweptTailCells.size() == GridCells && SweptTailCells[cellIndex(across, along, up)]) continue;
					for (int d : { Front, Back })
					{
						float column, row, nearness;
						project(cellRight(across), cellAhead(along), cellUp(up), d, false, column, row, nearness);
						const int c = (int)std::floor(column), r = (int)std::floor(row);
						if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize || onTop[d][r * FrameSize + c] < 0) { cell = 0; break; }
					}
				}
		if (!uncut.empty())
		{
			int before[256] = {}, after[256] = {};
			for (int i = 0; i < GridCells; ++i) { ++before[uncut[i]]; ++after[owner[i]]; }
			for (int i = 0; i < GridCells; ++i)
				if (uncut[i] && !owner[i] && after[uncut[i]] < ProfilesKept * before[uncut[i]]) owner[i] = uncut[i];
		}
	}
	// A smooth back (the unit table's "back: smooth", for the units it names): a head of hair, a helmet's crest or a
	// collar stands out behind the neck, and so does a jacket or a pack lower down; the rows between them, the nape and
	// the top of the back, are as deep as the side drawings have the neck, and the back has a channel across it under
	// the hair, a few voxels high and a voxel or two deep: "slot in back", a player, GitHub issue #245, of XPiratez's
	// slave soldiers, and "segmented back slot" of the 40k mod's Eldar (#233). Behind the body's middle, an empty
	// stretch of a column of cells with the trunk above it and below, BackSlot high at most, is the trunk's.
	if (routine.traits.smoothBack && !routine.whole && !routine.big)
	{
		const int slot = std::max(1, (int)std::floor(BackSlot / Cell));
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
			{
				if (cellAhead(along) >= 0.0f) continue;
				int kept = -1;
				for (int up = 0; up < GridUp; ++up)
				{
					const Uint8 cell = owner[cellIndex(across, along, up)];
					if (cell != VoxelUnitModel::Torso) { if (cell) kept = -1; continue; } // (another part between: not the trunk's own hollow)
					if (kept >= 0 && up - kept > 1 && up - kept - 1 <= slot)
					{
						for (int between = kept + 1; between < up; ++between) owner[cellIndex(across, along, between)] = VoxelUnitModel::Torso;
					}
					kept = up;
				}
			}
	}
	// Loose cells (fewer than 3 of their 6 neighbours filled) go, and with them the specks they'd show.
	auto filled = [&](int across, int along, int up) {
		return across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp && owner[cellIndex(across, along, up)];
	};
	// (Not a long body's: it is one drawing given width, see profile, with no speck that drawing hasn't got; and thin
	// as a snake is, the loose cells were its middle: the owner, "Cobra missing body - disjoined body".)
	std::vector<Uint8> keep(owner);
	for (int across = 0; across < GridAcross && !beast; ++across)
		for (int along = 0; along < GridAlong; ++along)
			for (int up = 0; up < GridUp; ++up)
			{
				if (!owner[cellIndex(across, along, up)]) continue;
				const int neighbours = filled(across - 1, along, up) + filled(across + 1, along, up) + filled(across, along - 1, up)
					+ filled(across, along + 1, up) + filled(across, along, up - 1) + filled(across, along, up + 1);
				if (neighbours < 3) keep[cellIndex(across, along, up)] = 0;
			}
	owner.swap(keep);
	// One body: the biggest piece of it stays, and what stands apart from that goes (the owner: "No voxels should be in
	// space from the main body"). Cells within Joined cells of each other are one piece (a hand a cell off its arm).
	{
		std::vector<int> piece(GridCells, -1), stack;
		std::vector<int> sizes;
		const int reach = Joined;
		auto findPieces = [&]()
		{
			std::fill(piece.begin(), piece.end(), -1);
			sizes.clear();
			for (int start = 0; start < GridCells; ++start)
			{
				if (!owner[start] || piece[start] >= 0) continue;
				const int label = (int)sizes.size();
				sizes.push_back(0);
				piece[start] = label;
				stack.push_back(start);
				while (!stack.empty())
				{
					const int cell = stack.back();
					stack.pop_back();
					++sizes[label];
					const int up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
					for (int a = std::max(0, across - reach); a <= std::min(GridAcross - 1, across + reach); ++a)
						for (int b = std::max(0, along - reach); b <= std::min(GridAlong - 1, along + reach); ++b)
							for (int c = std::max(0, up - reach); c <= std::min(GridUp - 1, up + reach); ++c)
							{
								const int other = cellIndex(a, b, c);
								if (owner[other] && piece[other] < 0) { piece[other] = label; stack.push_back(other); }
							}
				}
			}
		};
		findPieces();
		// (Legs apart under the torso, a body drawn in parts with none of its legs in its biggest piece: they reach up
		// to the torso above them, as the drawings show them meeting at the hips, and then are of it. A unit in the air
		// is drawn with the legs the game gives it there, bent up from the floor (XPiratez's space suits, flying in
		// orbit); its legs were carved a few cells under the torso's foot and went as a piece standing apart: a body
		// on no legs, a player, GitHub issue #277. Each column of the legs reaches up through at most as many empty
		// cells as the waist below looks across, and only to the torso. A body whose biggest piece has legs is made
		// as before.)
		if (sizes.size() > 1 && !beast && !routine.whole && !routine.big)
		{
			const int biggest = (int)(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
			bool legsKept = false, legsApart = false;
			for (int cell = 0; cell < GridCells; ++cell)
				if (owner[cell] == VoxelUnitModel::Legs) (piece[cell] == biggest ? legsKept : legsApart) = true;
			if (!legsKept && legsApart)
			{
				const int reachUp = 6 * VOXELSCALE; // (cells: three voxels, as the waist below looks)
				bool reached = false;
				for (int across = 0; across < GridAcross; ++across)
					for (int along = 0; along < GridAlong; ++along)
					{
						int top = GridUp - 1;
						while (top >= 0 && owner[cellIndex(across, along, top)] != VoxelUnitModel::Legs) --top;
						if (top < 0) continue;
						int above = top + 1;
						while (above < GridUp && above - top <= reachUp && !owner[cellIndex(across, along, above)]) ++above;
						if (above >= GridUp || above - top > reachUp || owner[cellIndex(across, along, above)] != VoxelUnitModel::Torso) continue;
						for (int up = top + 1; up < above; ++up) owner[cellIndex(across, along, up)] = VoxelUnitModel::Legs;
						reached = true;
					}
				if (reached) findPieces();
			}
		}
		// (Legs cut through, a piece of them apart: where a unit's drawings don't agree on where a leg stands, the
		// carving takes a band right through it, and the piece below went as a piece apart goes: Final Mod Pack's and
		// The X-Com Files' Chasers stood on one of their two bowed legs ("chasers in that have 1 leg", a player, GitHub
		// issue #291), XPiratez's smuggler on one, Tasoths and Crocs on no feet. Such a piece, a voxel's worth or more
		// and most of it the legs', is joined back on to the body's legs above it: row by row from its top up to the
		// nearest of them, a slice as wide as the front drawing's stretch of the legs that lies nearest the way there
		// (the thigh as drawn, from the knee to the hip), as deep as the piece's top, at a depth going evenly from the
		// piece's to the body's. A body with no such piece is made as before; the unit table's "pieces: dropped"
		// drops them, as before.)
		if (sizes.size() > 1 && !beast && !routine.whole && !routine.big && parts[3].any && !routine.traits.piecesDropped)
		{
			for (int round = 0; round < MendRounds && sizes.size() > 1; ++round)
			{
				const int biggest = (int)(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
				bool mended = false;
				for (int label = 0; label < (int)sizes.size(); ++label)
				{
					if (label == biggest || sizes[label] < MendLeast) continue;
					int legs = 0, top = -1;
					for (int cell = 0; cell < GridCells; ++cell)
						if (owner[cell] && piece[cell] == label) { legs += owner[cell] == VoxelUnitModel::Legs; top = std::max(top, cell % GridUp); }
					if (legs * 2 < sizes[label]) continue;
					// (its top: the middle of its highest rows of cells, and how deep they are about it)
					const int topRows = std::max(1, (int)std::lround(1.0f / Cell));
					auto atTop = [&](int cell) { return owner[cell] && piece[cell] == label && cell % GridUp > top - topRows; };
					float right = 0.0f, ahead = 0.0f;
					int count = 0;
					for (int cell = 0; cell < GridCells; ++cell)
						if (atTop(cell)) { right += cellRight(cell / (GridUp * GridAlong)); ahead += cellAhead((cell / GridUp) % GridAlong); ++count; }
					right /= count;
					ahead /= count;
					float deep = 0.5f;
					for (int cell = 0; cell < GridCells; ++cell) if (atTop(cell)) deep = std::max(deep, std::abs(cellAhead((cell / GridUp) % GridAlong) - ahead));
					// (the body's leg cell nearest it above it; with none above, the nearest anywhere)
					int target = -1;
					float nearest = 1e9f;
					for (int pass = 0; pass < 2 && target < 0; ++pass)
						for (int cell = 0; cell < GridCells; ++cell)
						{
							if (piece[cell] != biggest || owner[cell] != VoxelUnitModel::Legs || (pass == 0 && cell % GridUp <= top)) continue;
							const float r = cellRight(cell / (GridUp * GridAlong)) - right, a = cellAhead((cell / GridUp) % GridAlong) - ahead, u = cellUp(cell % GridUp) - cellUp(top);
							if (r * r + a * a + u * u < nearest) { nearest = r * r + a * a + u * u; target = cell; }
						}
					if (target < 0) continue;
					const float toRight = cellRight(target / (GridUp * GridAlong)), toAhead = cellAhead((target / GridUp) % GridAlong);
					const float fromUp = cellUp(top), toUp = cellUp(target % GridUp);
					const int rowFrom = (int)std::lround(FloorY - 0.5f - fromUp), rowTo = (int)std::lround(FloorY - 0.5f - toUp);
					std::vector<Uint8> bridge(GridCells, 0);
					for (int row = std::min(rowFrom, rowTo); row <= std::max(rowFrom, rowTo); ++row)
					{
						const float t = std::abs(toUp - fromUp) > 1e-3f ? std::clamp((FloorY - row - 0.5f - fromUp) / (toUp - fromUp), 0.0f, 1.0f) : 0.5f;
						float middle = right + (toRight - right) * t, half = deep, off = 1e9f;
						for (const auto &run : runs(parts[3], Front, row))
						{
							const float runMiddle = (FloorX - (run.first + run.second + 1) * 0.5f) / PixelsAcross, runHalf = (run.second - run.first + 1) * 0.5f / PixelsAcross;
							const float runOff = std::max(0.0f, std::abs(runMiddle - (right + (toRight - right) * t)) - runHalf);
							if (runOff < off) { off = runOff; middle = runMiddle; half = runHalf; }
						}
						fillSlice(bridge, row, middle, half, ahead + (toAhead - ahead) * t, deep);
					}
					for (int cell = 0; cell < GridCells; ++cell)
						if (bridge[cell] && !owner[cell] && cellUp(cell % GridUp) >= 0.0f) { owner[cell] = VoxelUnitModel::Legs; mended = true; }
				}
				if (!mended) break;
				findPieces();
			}
		}
		if (sizes.size() > 1 && !beast) // (a long body is whole as drawn, see above)
		{
			const int biggest = (int)(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
			for (int cell = 0; cell < GridCells; ++cell) if (owner[cell] && piece[cell] != biggest) owner[cell] = 0;
		}
	}

	if (routine.traits.raised && routine.whole && !routine.big && !beast && !turret) raisedFeatures(parts[0], owner);
	joinPieces(owner);

	// (a body on one frame that is no long one: its limbs go on as its front drawing has them, see continueLimbs,
	// its feet along the floor as its side drawings have them, see continueFeet, and its skin's pits are filled;
	// after the loose cells and the pieces apart went, which took a thin shin and all below it; not a thin thing, a
	// bat: its wings went on down as curtains)
	bool fittedStride = false;
	if (routine.whole && !routine.big && !beast && !tank && !turret && !legsASide && !thinDrawing(parts[0]))
	{
		fittedStride = routine.traits.stride && fitStride(parts[0], owner);
		if (!fittedStride)
		{
			continueLimbs(parts[0], PartCodes[0], owner);
			continueFeet(parts[0], PartCodes[0], owner);
		}
		fillPits(owner);
	}
	// (the legs of a creature on thin legs, round the body its drawings' thick part left: see spreadLegs)
	if (legsASide) spreadLegs(parts[0], thickPart(parts[0]), legsASide, PartCodes[0], owner);

	// The waist: each part's shape narrows to nothing at its ends, and where the torso's lowest rows met the legs' highest
	// the body pinched to a point (the owner on a Sectoid: "legs and torso join is too small. It looks like body is
	// floating on top of legs"). The rows between the torso's fullest row near its foot and the legs' fullest near
	// their top are filled out: the torso's section there, as far across as the legs reach.
	// (Not a body the unit table names "waist: drawn": XPiratez's gals' trunks don't end in a point but in a waist that
	// draws in under the chest, row by row, to hips narrower still; the fullest row near the trunk's foot is the one
	// under the bust, and its section carried down to the hips was a block from chest to crotch: the same belly, see
	// headAndTorso.)
	if (!routine.whole && !routine.big && !routine.traits.waistDrawn)
	{
		std::vector<int> torsoCells(GridUp, 0), legCells(GridUp, 0);
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
				for (int up = 0; up < GridUp; ++up)
				{
					const Uint8 part = owner[cellIndex(across, along, up)];
					if (part == VoxelUnitModel::Torso) ++torsoCells[up];
					else if (part == VoxelUnitModel::Legs) ++legCells[up];
				}
		int torsoLow = 0, legsHigh = GridUp - 1;
		while (torsoLow < GridUp && !torsoCells[torsoLow]) ++torsoLow;
		while (legsHigh >= 0 && !legCells[legsHigh]) --legsHigh;
		const int look = 6 * VOXELSCALE; // (cells: three voxels of each part's end)
		// (only where the two meet: a torso standing well clear of its legs is drawn so)
		if (torsoLow < GridUp && legsHigh >= 0 && legsHigh < torsoLow + look && torsoLow - legsHigh <= look)
		{
			int torsoRow = torsoLow, legsRow = legsHigh;
			for (int up = torsoLow; up < std::min(GridUp, torsoLow + look); ++up) if (torsoCells[up] > torsoCells[torsoRow]) torsoRow = up;
			for (int up = legsHigh; up >= std::max(0, legsHigh - look); --up) if (legCells[up] > legCells[legsRow]) legsRow = up;
			int legsFrom = GridAcross, legsTo = -1;
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
					if (owner[cellIndex(across, along, legsRow)] == VoxelUnitModel::Legs) { legsFrom = std::min(legsFrom, across); legsTo = std::max(legsTo, across); }
			for (int up = legsRow + 1; up < torsoRow; ++up)
				for (int across = legsFrom; across <= legsTo; ++across)
					for (int along = 0; along < GridAlong; ++along)
					{
						Uint8 &cell = owner[cellIndex(across, along, up)];
						if (!cell && owner[cellIndex(across, along, torsoRow)] == VoxelUnitModel::Torso) cell = up <= legsHigh ? VoxelUnitModel::Legs : VoxelUnitModel::Torso;
					}
		}
	}

	// (A head of face and hair, the unit table's "head: face" for the units it names, where no standard humanoid found
	// the head: of a body drawn in parts, the head is the torso above where its arms begin.)
	if (routine.traits.faceHead && headBottom > 1e8f && !routine.whole && !routine.big)
	{
		int shoulders = FrameSize;
		for (int p : { 1, 2 })
			for (int row = 0; parts[p].any && row < shoulders; ++row) if (!runs(parts[p], Front, row).empty()) shoulders = row;
		if (shoulders < FrameSize) headBottom = (float)(FloorY - shoulders);
	}
	// (pressed flatter, the unit table's "flat:" for the units it names: see pressFlat; else a saucer found by its shape,
	// a unit two tiles by two that flies: see saucerCones)
	float flatTop = routine.flatTop, flatUnder = routine.flatUnder;
	if (routine.big && routine.traits.flies && !routine.traits.flatSpecified && drawnAlike(parts) >= SaucerAlike) saucerCones(owner, flatTop, flatUnder);
	const int rim = (flatTop < 1.0f || flatUnder < 1.0f) ? pressFlat(owner, flatTop, flatUnder) : -1;
	const bool dome = routine.traits.dome && routine.big && !tank && !turret && rim >= 0;
	// The standard humanoid (see standardBody): a person, a unit the table names so, that walks on two legs, made from
	// its drawings so far, is made again as a humanoid is built: its trunk, a neck, a head, round limbs, feet. Not one
	// drawn leaning (its drawings are no standing body's: what the cut left of it is doubtful enough), nor a thin
	// thing.
	if (routine.standard && routine.humanoid && routine.legsSwing && !leaning && !routine.big && !beast && !tank && !turret && !(routine.whole && thinDrawing(parts[0])))
	{
		StandardArm standardArms[2];
		for (int arm = 0; arm < 2; ++arm)
		{
			const ArmBones &bone = bones[arm + 1];
			if (!bone.any) continue;
			standardArms[arm].any = true;
			std::copy(bone.shoulder, bone.shoulder + 3, standardArms[arm].shoulder);
			std::copy(bone.elbow, bone.elbow + 3, standardArms[arm].elbow);
			std::copy(bone.hand, bone.hand + 3, standardArms[arm].hand);
			std::copy(bone.radius, bone.radius + 2, standardArms[arm].radius);
		}
		standardBody(owner, routine.whole, !routine.kneeling, standardArms, (routine.arms & 1) != 0, parts[routine.whole ? 0 : 3], headBottom);
	}
	// (a waist as drawn but whole, by the unit table: see slimWaist)
	if (routine.traits.slimWaist && !routine.whole && !routine.big) slimWaist(owner);

	// The voxels: each a filled cell of the grid, a little cube; drawn side by side they pack without a gap. Kept are the
	// cells of the body's skin: those with an empty cell beside them, and those that are skin in some view. (Seen from
	// one of the 8 directions the body shows only its cells inside that direction's drawing, see matchViews: where a
	// cell is left out there, the cell behind it is that view's skin. Without those one looked into the hollow body and
	// out at its far side: thin slits up close.) A cell shows in the views it's skin in.
	auto model = std::make_unique<VoxelUnitModel>();
	std::vector<int> surfaceCells;
	std::vector<Uint16> skin;
	{
		std::vector<Uint16> shown(GridCells, 0);
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
				for (int up = 0; up < GridUp; ++up)
					if (owner[cellIndex(across, along, up)]) shown[cellIndex(across, along, up)] = viewsAt(solidOnTop, cellRight(across), cellAhead(along), cellUp(up));
		static const int Beside[6][3] = { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } };
		for (int across = 0; across < GridAcross; ++across)
			for (int along = 0; along < GridAlong; ++along)
				for (int up = 0; up < GridUp; ++up)
				{
					const int cell = cellIndex(across, along, up);
					if (!owner[cell]) continue;
					bool outside = false;
					Uint16 bare = 0; // (the views a cell beside it is left out of)
					for (const int *step : Beside)
					{
						if (!filled(across + step[0], along + step[1], up + step[2])) outside = true;
						else bare |= (Uint16)~shown[cellIndex(across + step[0], along + step[1], up + step[2])];
					}
					if (!outside && (OneBody || !(bare & shown[cell]))) continue; // (one body: its outer skin alone)
					surfaceCells.push_back(cell);
					skin.push_back(outside ? (Uint16)0xFFFF : bare);
					model->right.push_back(cellRight(across));
					model->ahead.push_back(cellAhead(along));
					model->up.push_back(cellUp(up));
					model->part.push_back(owner[cell]);
				}
	}
	const size_t count = surfaceCells.size();
	if (count == 0) return nullptr;

	// Colours: for each painting and direction, each part's frame paints the part's voxels on its drawn pixels, as a
	// picture thrown along the view onto them (seen from that direction, what shows is the drawing; see matchViews);
	// a voxel off its part's drawing but on another part's there, by that one's. Only the part's voxels facing that
	// direction take the picture: those within FaceDepth of the part's nearest there. What lies deeper (the far side, the
	// walls along the view) is left for the directions that do face it (the fill below): thrown through the whole part,
	// an eye was a dark band through the head, there to see whenever the body wasn't seen exactly along the view (from
	// between two directions, or up close near the screen's edge, where the perspective shows a body's depth: the
	// owner's "like they use 2 superimposed photos/sprites").
	model->colours.assign(count * 16, 0);
	std::vector<float> faceNear(BodyParts * FrameSize * FrameSize);
	for (int painting = 0; painting < 2; ++painting)
	{
		const bool level = painting == 0;
		for (int d = 0; d < 8; ++d)
		{
			std::fill(faceNear.begin(), faceNear.end(), -1e9f);
			for (size_t k = 0; k < count; ++k)
			{
				const int p = std::find(PartCodes, PartCodes + BodyParts, model->part[k]) - PartCodes;
				float column, row, nearness;
				project(model->right[k], model->ahead[k], model->up[k], d, level, column, row, nearness);
				const int c = (int)std::floor(column), r = (int)std::floor(row);
				if (p >= BodyParts || c < 0 || r < 0 || c >= FrameSize || r >= FrameSize) continue;
				float &nearest = faceNear[(p * FrameSize + r) * FrameSize + c];
				nearest = std::max(nearest, nearness);
			}
			for (size_t k = 0; k < count; ++k)
			{
				const int p = std::find(PartCodes, PartCodes + BodyParts, model->part[k]) - PartCodes;
				float column, row, nearness;
				project(model->right[k], model->ahead[k], model->up[k], d, level, column, row, nearness);
				const int c = (int)std::floor(column), r = (int)std::floor(row);
				if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize) continue;
				const int pixel = r * FrameSize + c;
				if (p < BodyParts && nearness < faceNear[(p * FrameSize + r) * FrameSize + c] - FaceDepth) continue;
				Uint8 colour = p < BodyParts && parts[p].any ? parts[p].frame[d][pixel] : 0;
				if (!colour && onTop[d][pixel] >= 0 && onTop[d][pixel] < BodyParts) colour = parts[onTop[d][pixel]].frame[d][pixel]; // (never an item's: see drawnColour)
				if (colour) model->colours[k * 16 + painting * 8 + d] = colour;
			}
		}
	}
	// Each surface voxel's neighbours on the grid (the 26 around it), for the fill and the smoothing.
	std::vector<int> voxelAt(GridCells, -1);
	for (size_t k = 0; k < count; ++k) voxelAt[surfaceCells[k]] = (int)k;
	auto neighbours = [&](size_t k, int found[26]) {
		const int cell = surfaceCells[k], up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
		int many = 0;
		for (int da = -1; da <= 1; ++da)
			for (int db = -1; db <= 1; ++db)
				for (int dc = -1; dc <= 1; ++dc)
				{
					const int a = across + da, b = along + db, c = up + dc;
					if ((!da && !db && !dc) || a < 0 || b < 0 || c < 0 || a >= GridAcross || b >= GridAlong || c >= GridUp) continue;
					const int j = voxelAt[cellIndex(a, b, c)];
					if (j >= 0) found[many++] = j;
				}
		return many;
	};
	// In each painting, what a direction's frame doesn't see takes the nearest direction's colour that does, and a voxel
	// the painting doesn't see from anywhere, the painting's colours of the nearest voxel it does see: across the surface
	// (spreading out from those seen), or, for a bit apart from the rest, anywhere. (A voxel left without a colour would
	// show black: never, see the end.)
	for (int painting = 0; painting < 2; ++painting)
	{
		std::vector<size_t> seen;
		std::vector<int> from(count, -1);
		for (size_t k = 0; k < count; ++k)
		{
			bool any = false;
			for (int d = 0; d < 8; ++d)
			{
				Uint8 &colour = model->colours[k * 16 + painting * 8 + d];
				for (int step = 1; step <= 4 && !colour; ++step)
				{
					const Uint8 one = model->colours[k * 16 + painting * 8 + (d + step) % 8], other = model->colours[k * 16 + painting * 8 + (d + 8 - step) % 8];
					colour = one ? one : other;
				}
				any |= colour != 0;
			}
			if (any) { seen.push_back(k); from[k] = (int)k; }
		}
		std::vector<size_t> wave(seen);
		for (size_t next = 0; next < wave.size(); ++next)
		{
			int around[26];
			const int many = neighbours(wave[next], around);
			for (int n = 0; n < many; ++n)
			{
				if (from[around[n]] >= 0) continue;
				from[around[n]] = from[wave[next]];
				wave.push_back(around[n]);
			}
		}
		for (size_t k = 0; k < count && !seen.empty(); ++k)
		{
			if (model->colours[k * 16 + painting * 8]) continue;
			if (from[k] >= 0)
			{
				std::copy(model->colours.begin() + from[k] * 16 + painting * 8, model->colours.begin() + from[k] * 16 + painting * 8 + 8, model->colours.begin() + k * 16 + painting * 8);
				continue;
			}
			size_t nearest = seen.front();
			float best = 1e9f;
			for (size_t j : seen)
			{
				const float dr = model->right[j] - model->right[k], da = model->ahead[j] - model->ahead[k], du = model->up[j] - model->up[k];
				const float distance = dr * dr + da * da + du * du;
				if (distance < best) { best = distance; nearest = j; }
			}
			std::copy(model->colours.begin() + nearest * 16 + painting * 8, model->colours.begin() + nearest * 16 + painting * 8 + 8, model->colours.begin() + k * 16 + painting * 8);
		}
	}
	// (one painting with nothing seen at all takes the other's; and failing everything, the body's first colour)
	Uint8 anyColour = 0;
	for (Uint8 colour : model->colours) if (colour) { anyColour = colour; break; }
	for (size_t k = 0; k < count; ++k)
		for (int slot = 0; slot < 16; ++slot)
		{
			Uint8 &colour = model->colours[k * 16 + slot];
			if (!colour) colour = model->colours[k * 16 + (slot + 8) % 16];
			if (!colour) colour = anyColour ? anyColour : 1;
		}
	// Smoothed: each colour's shade the middle one of its own and its neighbours' of the same palette block (the
	// sprites' dithered shading, pushed apart by the contrast, speckled a body; edges between colours, such as the
	// eyes, stay). The owner chose this over the plain colours and over no contrast.
	{
		std::vector<Uint8> smoothed(model->colours);
		for (size_t k = 0; k < count; ++k)
		{
			int around[26], same[27];
			const int many = neighbours(k, around);
			int found = 0;
			same[found++] = (int)k;
			for (int n = 0; n < many; ++n) if (model->part[around[n]] == model->part[k]) same[found++] = around[n];
			for (int slot = 0; slot < 16; ++slot)
			{
				const Uint8 colour = model->colours[k * 16 + slot];
				int shades[27], shadeCount = 0;
				for (int n = 0; n < found; ++n)
				{
					const Uint8 other = model->colours[same[n] * 16 + slot];
					if (other / 16 == colour / 16) shades[shadeCount++] = other % 16;
				}
				if (shadeCount < 3) continue;
				std::nth_element(shades, shades + shadeCount / 2, shades + shadeCount);
				const Uint8 middleShade = (Uint8)(colour / 16 * 16 + shades[shadeCount / 2]);
				smoothed[k * 16 + slot] = middleShade ? middleShade : colour;
			}
		}
		model->colours.swap(smoothed);
	}
	// A walker drawn on one frame: its legs, for the walk, the body below the hip, but for its middle.
	float wholeTop = 0.0f, wholeSide = 0.0f;
	if (beast)
	{
		// (a long body's legs: what's below its belly, see profile; the four swing each about its own hip, see makeWalk)
		for (size_t k = 0; k < count; ++k)
		{
			if (model->up[k] >= beastLegsTop) continue;
			if (!longReading.legMask.empty() && !longReading.legMask[surfaceCells[k] % (GridAlong * GridUp)]) continue;
			model->part[k] = VoxelUnitModel::Legs;
		}
	}
	else if (routine.whole && routine.humanoid)
	{
		for (size_t k = 0; k < count; ++k) wholeTop = std::max(wholeTop, model->up[k]);
		// A low shell stands on short feet. A pincer must never swing as a thigh.
		if (routine.traits.raised) wholeTop = std::min(wholeTop, 5.0f * VOXELSCALE);
		for (size_t k = 0; k < count; ++k) if (model->up[k] < wholeTop * WholeHip) wholeSide = std::max(wholeSide, std::abs(model->right[k]));
		if (fittedStride) wholeSide = 0.0f; // the inner edges of the feet also swing
		for (size_t k = 0; k < count; ++k)
		{
			if (model->up[k] < wholeTop * WholeHip && std::abs(model->right[k]) > wholeSide * WholeMiddle) model->part[k] = VoxelUnitModel::Legs;
		}
		// ("walk: frames": the legs are the cubes its walk moves both seen from the front and from the side, see walkLegsOf;
		// below WholeHip, what hangs beside the legs there, a hand, a claw, swung with them, and so did a belly over the hip)
		for (size_t k = 0; legsWalked && k < count; ++k)
		{
			const bool walked = onWalkLegs(walkLegs[0], Front, model->right[k], model->ahead[k], model->up[k]) && onWalkLegs(walkLegs[1], RightSide, model->right[k], model->ahead[k], model->up[k]);
			model->part[k] = walked ? VoxelUnitModel::Legs : VoxelUnitModel::Torso;
		}
	}
	// The items in hand; the body matched to its drawings view by view; and the walk (an arm holding something held still,
	// as the game's frames do: an item in both hands holds both).
	const size_t itemsFrom = model->part.size();
	if (placed[0]) addItem(*model, items[0], places[0]);
	if (placed[1]) addItem(*model, items[1], places[1]);
	// (An item in hand is its inventory picture given volume, in that picture's colours from every side, whole from
	// every view: the weapon's own model put in the hands. It was painted by the frames' drawing of it and cut to each
	// view's drawing, with pieces added where the drawing had more: a rifle's ends came out ragged. The owner: "use
	// just already made models for weapons we use in 3d view and plop them on models".)
	PartFrames smoothed[PartCount]; // (the added pieces' colours, smoothed as the body's)
	std::copy(parts, parts + PartCount, smoothed);
	smoothFrames(smoothed);
	// (A big unit that hovers: the views' pieces only where its solid drawing is. The sparks and the glow drawn under a
	// disc or a tank are left out: the owner, "lets just omit that floating effect and generate only main body".)
	if (OneBody)
	{
		// One body, the same from every side (the owner: "the unit voxel model is as is in world ... It should just be one
		// model no?"): the whole shape the eight drawings agree on, nothing cut to the view or added for it, and each
		// voxel one colour, from the front drawing or the back one (the owner: "main colouring and detail take from
		// frontal and back sprites"): the one its outward side (by the empty cells round it) is turned to, thrown
		// straight through onto it, its own part's drawing first; the slanted painting's where it faces up (the top of a
		// head as the drawing shows it). Where neither has it drawn (a part standing out past both outlines), the
		// drawing of the direction it faces most that has.
		model->views.assign(model->part.size(), 0xFFFF);
		model->addedFrom = model->part.size();
		const int Back = (Front + 4) % 8, reach = 2 * VOXELSCALE;
		// (a cube of a tail made apart, see SweptTailCells: the legs' till the body is made)
		auto tailPoint = [&](size_t k) {
			const int across = (int)std::floor((model->right[k] - AcrossFrom) / Cell), along = (int)std::floor((model->ahead[k] - AlongFrom) / Cell),
				up = (int)std::floor((model->up[k] - UpFrom) / Cell);
			return (int)SweptTailCells.size() == GridCells && across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp
				&& SweptTailCells[cellIndex(across, along, up)] != 0;
		};
		auto drawnColour = [&](size_t k, int d, int painting) -> Uint8 {
			float column, row, nearness;
			project(model->right[k], model->ahead[k], model->up[k], d, painting == 0, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row);
			if (c < 0 || r < 0 || c >= FrameSize || r >= FrameSize) return 0;
			const int pixel = r * FrameSize + c, part = (int)(std::find(PartCodes, PartCodes + BodyParts, model->part[k]) - PartCodes);
			// (A leg isn't painted with a tube tail drawn over it, see TubeTailGroup: the next drawing paints it. The back
			// drawing lays the tail over a leg, which went the tail's orange from hip to foot behind the tail made apart:
			// "still halfway blends to leg", a player, GitHub issue #303.)
			const bool leg = TubeTailGroup >= 0 && model->part[k] == VoxelUnitModel::Legs && !tailPoint(k);
			auto drawn = [&](int p) -> Uint8 {
				const Uint8 colour = parts[p].frame[d][pixel];
				return leg && (colour >> 4) == TubeTailGroup ? 0 : colour;
			};
			Uint8 colour = part < BodyParts && parts[part].any ? drawn(part) : 0;
			// (off its own part's drawing: the body part on top there. Never an item's: where a weapon is drawn over the
			// body, the cubes behind it took the weapon's grey, a patch of gun metal on a robe: a player, GitHub issue
			// #197, "gun model merges into body, dying voxels of body grey".)
			if (!colour && onTop[d][pixel] >= 0 && onTop[d][pixel] < BodyParts) colour = drawn(onTop[d][pixel]);
			for (int other = 0; !colour && other < BodyParts; ++other) if (parts[other].any) colour = drawn(other);
			return colour;
		};
		// (the body's skin seen from the front and from the back: the nearest of its voxels on each pixel)
		// (a cube's pixel of its own part's drawing, and nothing else's: see a person's arm below)
		auto ownColour = [&](size_t k, int d, int painting) -> Uint8 {
			float column, row, nearness;
			project(model->right[k], model->ahead[k], model->up[k], d, painting == 0, column, row, nearness);
			const int part = (int)(std::find(PartCodes, PartCodes + BodyParts, model->part[k]) - PartCodes);
			return part < BodyParts && parts[part].any ? parts[part].at(d, (int)std::floor(column), (int)std::floor(row)) : 0;
		};
		// (the nearest pixel a drawing has to where a cube stands, read level, within HairReach pixels: see the head below)
		auto drawnNear = [&](size_t k, int d) -> Uint8 {
			float column, row, nearness;
			project(model->right[k], model->ahead[k], model->up[k], d, true, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row), part = (int)(std::find(PartCodes, PartCodes + BodyParts, model->part[k]) - PartCodes);
			if (part >= BodyParts || !parts[part].any) return 0;
			for (int spread = 1; spread <= HairReach; ++spread)
				for (int dr = -spread; dr <= spread; ++dr)
					for (int dc = -spread; dc <= spread; ++dc)
					{
						if (std::max(std::abs(dr), std::abs(dc)) != spread) continue;
						if (const Uint8 colour = parts[part].at(d, c + dc, r + dr)) return colour;
					}
			return 0;
		};
		std::vector<float> frontSkin((size_t)FrameSize * FrameSize + 1, -1e9f), backSkin((size_t)FrameSize * FrameSize + 1, -1e9f);
		auto pixelAt = [&](size_t k, int d, float &nearness) -> size_t {
			float column, row;
			project(model->right[k], model->ahead[k], model->up[k], d, true, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row);
			return c < 0 || r < 0 || c >= FrameSize || r >= FrameSize ? (size_t)FrameSize * FrameSize : (size_t)r * FrameSize + c;
		};
		for (size_t k = 0; k < count; ++k)
		{
			float nearness;
			float &front = frontSkin[pixelAt(k, Front, nearness)];
			front = std::max(front, nearness);
			float &back = backSkin[pixelAt(k, Back, nearness)];
			back = std::max(back, nearness);
		}
		// (A turret, see above. Its drawings show it from above, all round, and
		// its shape is read along that slant (see carve, levelOff): each of its voxels takes its pixel of the drawing that
		// sees it best, of all eight, thrown along the slant onto the skin that drawing sees. So from where a drawing was
		// made the body shows that drawing, cube for pixel. The skin each drawing sees: the nearest voxel on each pixel.)
		// (So a long body on four legs, see longBody: most of it is its flanks, which the front and back drawings show
		// nothing of. Painted by those two, a dog's flanks took its chest's colour: one tan barrel, where its side drawings
		// have a dark flank on light legs.)
		// (And so a big body drawn on one frame, two tiles by two: a frog, a demon. Its drawings show it from all round,
		// and thrown straight through it the front drawing's colours ran along its long sides in streaks: a player,
		// GitHub issue #211, a Bullfrog's face "as if the front decided to adopt textures from the left". A body drawn
		// in parts, a human's, stays painted by its front and back.)
		// (Not a body on one frame that is one tile big, a civilian, an Ethereal, a Celatid, an Imp: painted by its front
		// and back as a human is. For a while they were painted this way too, and a hand drawn body's eight drawings
		// don't shade it alike nor lie on one solid: a civilian's white shirt was blotched with its arms' skin and
		// shadow, its shorts with its hands, its face a plain patch; a Celatid was striped, a Silacoid speckled. The
		// owner, of the civilian: "something is very wrong with this model and its colors".)
		// (and a body on one frame the unit table names "paint: hull": a small saucer is no standing figure with a front
		// and a back, and painted as one it had its drawings' lowest rows, a visor in its rim, under it: "the blue paint
		// on the underside, when it should be a frontal visor", a player, GitHub issue #236)
		const bool hull = turret || beast || tank || (routine.whole && routine.big && !fourSided) || (routine.whole && routine.traits.hullPaint);
		// (an animal's face, see below: the cells furthest ahead and furthest back on each line along the body)
		std::vector<int> foremost, rearmost;
		if (beast && routine.beast)
		{
			foremost.assign((size_t)GridAcross * GridUp, -1000); rearmost.assign((size_t)GridAcross * GridUp, 100000);
			for (int across = 0; across < GridAcross; ++across)
				for (int along = 0; along < GridAlong; ++along)
					for (int up = 0; up < GridUp; ++up)
					{
						if (!filled(across, along, up)) continue;
						foremost[(size_t)across * GridUp + up] = std::max(foremost[(size_t)across * GridUp + up], along);
						rearmost[(size_t)across * GridUp + up] = std::min(rearmost[(size_t)across * GridUp + up], along);
					}
		}
		std::vector<float> seenSkin[8];
		auto slantPixel = [&](size_t k, int d, float &nearness) -> size_t {
			float column, row;
			project(model->right[k], model->ahead[k], model->up[k], d, false, column, row, nearness);
			const int c = (int)std::floor(column), r = (int)std::floor(row);
			return c < 0 || r < 0 || c >= FrameSize || r >= FrameSize ? (size_t)FrameSize * FrameSize : (size_t)r * FrameSize + c;
		};
		// (A humanoid, any body not painted as a hull is: each cube by the drawing its outward side is turned to, of
		// all eight, thrown straight through onto it, where that drawing sees it. So from its side it shows its side
		// drawing, as from its front its front one: painted by front and back alone its flanks were those two's edges
		// run through it in streaks; the owner, "From the side it looks awful", "Diagonal only for colouring".)
		const bool facing = !hull && fourSided;
		// (A person, a unit the table names "humanoid: standard", is painted by its front and back, as every body
		// drawn in parts is. Each cube by whichever of the eight drawings it was turned to most, as for a while,
		// speckled a chest with its sides' pixels and gave a soldier's face its hair: the owner, "something is wrong
		// now with voxel models if you compare to experimental 1 release".)
		for (int d = 0; (hull || facing) && d < 8; ++d)
		{
			seenSkin[d].assign((size_t)FrameSize * FrameSize + 1, -1e9f);
			for (size_t k = 0; k < count; ++k)
			{
				float nearness;
				float &nearest = seenSkin[d][facing ? pixelAt(k, d, nearness) : slantPixel(k, d, nearness)];
				nearest = std::max(nearest, nearness);
			}
		}
		for (size_t k = 0; k < count; ++k)
		{
			const int cell = surfaceCells[k], up = cell % GridUp, along = (cell / GridUp) % GridAlong, across = cell / (GridUp * GridAlong);
			float out[3] = {};
			for (int a = -reach; a <= reach; ++a)
				for (int b = -reach; b <= reach; ++b)
					for (int c = -reach; c <= reach; ++c)
						if (!filled(across + a, along + b, up + c)) { out[0] += a; out[1] += b; out[2] += c; }
			// (BackTop, the unit table's "top: back" for the units it names: what faces up is painted by the back drawing,
			// at its own height. XPiratez's humans' faces are drawn high on the head and stand out in front of the
			// hair above them: the top of that ledge, and the front of the head's top along the slant, took the front
			// drawing's pixels there, the forehead's: skin up the hair to the crown (a player, GitHub issue #181: "unit
			// seems to be given bald spot"). From behind a head is hair all over.)
			const bool facesUp = out[2] > planeLength(out[0], out[1]) * 1.5f;
			// (A person's head, see standardBody: only its face is the front drawing's, the cubes turned to the front
			// within FaceTurn; all the rest of the head is the back drawing's, hair or helmet, its top too. Painted as
			// the rest of a body is, the half of the head nearer the front took the front drawing: the face's skin ran
			// back to the ears and up over an egg fuller than the drawn head. The owner, of the female civilian: "bald",
			// "keep only face from frontal. The rest of the head is hair!")
			const bool onHead = (routine.standard || routine.traits.faceHead) && model->part[k] == VoxelUnitModel::Torso && model->up[k] >= headBottom;
			// (the top of a person's head: the back drawing's too, along the slant, as that drawing shows the crown)
			const int painting = facesUp && !routine.backTop ? 1 : 0;
			// (each direction's camera: towards its nearness, see project)
			float fit[8];
			for (int d = 0; d < 8; ++d) fit[d] = out[0] * (Turns[d].cosine + Turns[d].sine) + out[1] * (Turns[d].sine - Turns[d].cosine);
			int order[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
			std::sort(order, order + 8, [&](int one, int other) { return fit[one] > fit[other]; });
			// (front or back: the skin it lies nearer, along the line through the body from the front to the back; its
			// outward side where it's as near both)
			float nearFront, nearBack;
			const float underFront = frontSkin[pixelAt(k, Front, nearFront)] - nearFront, underBack = backSkin[pixelAt(k, Back, nearBack)] - nearBack;
			const bool face = onHead && !facesUp && fit[Front] >= FaceTurn * 1.41421356f * planeLength(out[0], out[1]);
			const int first = onHead ? (face ? Front : Back) : facesUp && routine.backTop ? Back
				: std::abs(underFront - underBack) < 1.0f * VOXELSCALE ? (fit[Front] >= fit[Back] ? Front : Back) : underFront < underBack ? Front : Back;
			Uint8 colour = 0;
			// (A long body is its right side's drawing given width, see profile: each cube has the colour of the pixel of
			// that drawing it stands behind, on either flank. Painted by whichever drawing faced a cube, a body no
			// other drawing shaped was a patchwork.)
			// (An animal's face: what of it looks ahead, with nothing of the body before it, has its pixel of the front
			// drawing, read as its breadth is (see profile, LongReading); what looks back, behind all else, the back
			// drawing's. A player, GitHub issue #211, of a dog's face: "I would hope it would prioritize there".)
			if (beast && routine.beast)
			{
				const float lengthways = std::abs(out[1]);
				const int end = out[1] > 0.0f ? 0 : 1;
				const int edge = end ? rearmost[(size_t)across * GridUp + up] : foremost[(size_t)across * GridUp + up];
				if (longReading.drawn[end] && lengthways >= std::abs(out[0]) && lengthways >= std::abs(out[2]) && std::abs(along - edge) <= AnimalFaceDepth)
				{
					// (the front drawing has the unit's right on its left, the back drawing on its right)
					const int column = (int)std::floor(longReading.middle[end] + (end ? 1.0f : -1.0f) * model->right[k] * PixelsAcross);
					colour = parts[0].at(end ? (Front + 4) % 8 : Front, column, longReading.row(end, model->ahead[k] / longReading.length, model->up[k]));
				}
			}
			if (beast && !colour)
			{
				const int column = (int)std::floor(FloorX + model->ahead[k] / longReading.length * PixelsAcross), row = (int)std::floor(FloorY - model->up[k]);
				for (int lower = 0; lower <= ProfileBelow && !colour; ++lower) colour = parts[0].at(RightSide, column, row + lower);
				for (int spread = 1; spread <= 2 * VOXELSCALE && !colour; ++spread)
					for (int dy = -spread; dy <= spread && !colour; ++dy)
						for (int dx = -spread; dx <= spread && !colour; ++dx) colour = parts[0].at(RightSide, column + dx, row + dy);
			}
			if (hull && !colour)
			{
				// (how squarely each drawing's camera, HullCameraUp above the ground, looks onto the voxel's outward side)
				float best = -1e9f;
				for (int d = 0; d < 8; ++d)
				{
					float nearness;
					const size_t pixel = slantPixel(k, d, nearness);
					if (nearness < seenSkin[d][pixel] - HullSkinDepth) continue;
					const float square = fit[d] * 0.70710678f * HullCameraAlong + out[2] * HullCameraUp;
					if (square <= best) continue;
					if (const Uint8 drawn = drawnColour(k, d, 1)) { colour = drawn; best = square; }
				}
				for (int i = 0; i < 8 && !colour; ++i) colour = drawnColour(k, order[i], 1);
			}
			// (a cell made for a pixel it doesn't stand behind, a toe, a shoe: that pixel's colour)
			if ((facing || routine.standard) && (int)Painted.size() == GridCells) colour = Painted[cell];
			// (a leg made anew, see spreadLegs: the colour it was given)
			else if (legsASide && (int)Painted.size() == GridCells && Painted[cell]) colour = Painted[cell];
			if (facing && !colour && !facesUp)
			{
				// (the front, back and side drawings first, the one it is turned to most; the quarter drawings where none
				// of those has it. Each of the eight for the cubes turned its way gave a head a face half way round it:
				// a quarter drawing shows the face too, and a woman's hair framed nothing from the front.)
				for (int pass = 0; pass < 2 && !colour; ++pass)
				{
					for (int i = 0; i < 8 && !colour; ++i)
					{
						const int d = order[i];
						if ((d % 2 == 1) != (pass == 0)) continue;
						if (fit[d] <= 0.0f) break;
						float nearness;
						const size_t pixel = pixelAt(k, d, nearness);
						if (nearness < seenSkin[d][pixel] - HullSkinDepth) continue; // (hidden from there)
						colour = drawnColour(k, d, 0);
					}
				}
			}
			// (A person's arm, and that of a unit the table names "arms: own", is painted by its own drawing alone: where
			// that has no pixel for a cube, the nearest it has, not whatever part is drawn on top there. An arm's bones reach a little past its drawing, and the cubes
			// there took the torso's colours: "hands wrapped in shirt fabric", a player, GitHub issue #219.)
			const bool ownArm = (routine.standard || (routine.arms & 4)) && (model->part[k] == VoxelUnitModel::LeftArm || model->part[k] == VoxelUnitModel::RightArm);
			// (and so a kneeling person's legs, made from their bones: a knee held up before the body is no part of the
			// torso or of the arm drawn over it there)
			const bool ownLeg = routine.standard && routine.kneeling && !routine.whole && model->part[k] == VoxelUnitModel::Legs;
			if (!colour && (ownArm || ownLeg))
			{
				const int other = first == Front ? Back : Front;
				colour = ownColour(k, first, painting);
				if (!colour) colour = drawnNear(k, first);
				if (!colour) colour = ownColour(k, other, painting);
				if (!colour) colour = drawnNear(k, other);
			}
			if (!colour) colour = drawnColour(k, first, painting);
			// (hair past the back drawing's outline, where the head's egg is fuller than drawn: the nearest pixel that
			// drawing has, not the front drawing's skin)
			if (!colour && onHead && !face) colour = drawnNear(k, Back);
			if (!colour) colour = drawnColour(k, first == Front ? Back : Front, painting);
			for (int i = 0; i < 8 && !colour; ++i) colour = drawnColour(k, order[i], painting);
			for (int i = 0; i < 8 && !colour; ++i) colour = drawnColour(k, order[i], 1 - painting);
			for (int i = 0; i < 8 && !colour; ++i) colour = model->colours[k * 16 + order[i]];
			std::fill(model->colours.begin() + k * 16, model->colours.begin() + k * 16 + 16, colour);
		}
		if (dome) paintDome(*model, surfaceCells, rim, palette);
		// An arm's colours along its length (the unit table's "arms: along", for the units it names): an arm posed on
		// what it holds reaches ahead, where its drawings show it hanging or foreshortened; painted as a picture
		// thrown onto it, its sleeve's end and its hand came where the drawing's rows put them, not where they are
		// on the arm ("texture should probably be applied along length of limb, rather than height based? the dagon
		// disciples have longer, ragged looking sleeves", a player, GitHub issue #207). The drawing that shows the arm
		// longest gives its colours from the shoulder's end to the hand's, the commonest in each of ArmBands stretches;
		// each cube of the arm takes the colour of the stretch it is at along the bones.
		for (int p = 1; (routine.arms & 2) && p <= 2; ++p)
		{
			if (!bones[p].any || !smoothed[p].any) continue;
			int best = -1;
			double bestLong = 0.0, bestWay[2] = {}, bestMiddle[2] = {}, bestFrom = 0.0, bestTo = 0.0;
			for (int d = 0; d < 8; ++d)
			{
				double columns = 0.0, rows = 0.0;
				int drawn = 0;
				for (int row = 0; row < FrameSize; ++row)
					for (int column = 0; column < FrameSize; ++column)
						if (smoothed[p].frame[d][row * FrameSize + column]) { columns += column; rows += row; ++drawn; }
				if (drawn < 4 * VOXELSCALE) continue;
				columns /= drawn; rows /= drawn;
				double xx = 0.0, xy = 0.0, yy = 0.0;
				for (int row = 0; row < FrameSize; ++row)
					for (int column = 0; column < FrameSize; ++column)
						if (smoothed[p].frame[d][row * FrameSize + column]) { xx += (column - columns) * (column - columns); xy += (column - columns) * (row - rows); yy += (row - rows) * (row - rows); }
				const double turn = 0.5 * std::atan2(2.0 * xy, xx - yy);
				double way[2] = { std::cos(turn), std::sin(turn) };
				if (way[1] < 0.0) { way[0] = -way[0]; way[1] = -way[1]; } // (down the frame: from the shoulder to the hand)
				double from = 1e9, to = -1e9;
				for (int row = 0; row < FrameSize; ++row)
					for (int column = 0; column < FrameSize; ++column)
						if (smoothed[p].frame[d][row * FrameSize + column])
						{
							const double at = (column - columns) * way[0] + (row - rows) * way[1];
							from = std::min(from, at); to = std::max(to, at);
						}
				if (to - from > bestLong) { best = d; bestLong = to - from; bestWay[0] = way[0]; bestWay[1] = way[1]; bestMiddle[0] = columns; bestMiddle[1] = rows; bestFrom = from; bestTo = to; }
			}
			if (best < 0 || bestLong < 3.0 * VOXELSCALE) continue;
			Uint8 bands[ArmBands] = {};
			{
				int counts[ArmBands][256] = {};
				for (int row = 0; row < FrameSize; ++row)
					for (int column = 0; column < FrameSize; ++column)
					{
						const Uint8 colour = smoothed[p].frame[best][row * FrameSize + column];
						if (!colour) continue;
						const double at = ((column - bestMiddle[0]) * bestWay[0] + (row - bestMiddle[1]) * bestWay[1] - bestFrom) / (bestTo - bestFrom + 1e-9);
						++counts[std::clamp((int)(at * ArmBands), 0, ArmBands - 1)][colour];
					}
				for (int band = 0; band < ArmBands; ++band) bands[band] = (Uint8)(std::max_element(counts[band], counts[band] + 256) - counts[band]);
				for (int band = 1; band < ArmBands; ++band) if (!bands[band]) bands[band] = bands[band - 1];
				for (int band = ArmBands - 2; band >= 0; --band) if (!bands[band]) bands[band] = bands[band + 1];
			}
			const float upper = distance3(bones[p].shoulder, bones[p].elbow), lower = distance3(bones[p].elbow, bones[p].hand);
			if (upper + lower < 1.0f) continue;
			auto alongBone = [](const float a[3], const float b[3], const float at[3], float &off) {
				float t = 0.0f, size = 0.0f;
				for (int i = 0; i < 3; ++i) { t += (at[i] - a[i]) * (b[i] - a[i]); size += (b[i] - a[i]) * (b[i] - a[i]); }
				t = size > 0.0f ? std::clamp(t / size, 0.0f, 1.0f) : 0.0f;
				off = 0.0f;
				for (int i = 0; i < 3; ++i) off += (at[i] - a[i] - t * (b[i] - a[i])) * (at[i] - a[i] - t * (b[i] - a[i]));
				return t;
			};
			for (size_t k = 0; k < count; ++k)
			{
				if (model->part[k] != PartCodes[p]) continue;
				const float at[3] = { model->right[k], model->ahead[k], model->up[k] };
				float offUpper, offLower;
				const float onUpper = alongBone(bones[p].shoulder, bones[p].elbow, at, offUpper), onLower = alongBone(bones[p].elbow, bones[p].hand, at, offLower);
				// (past the hand's end the cubes are the hand's: the last stretch)
				const float reached = offUpper <= offLower ? onUpper * upper : upper + onLower * lower;
				const Uint8 colour = bands[std::clamp((int)(reached / (upper + lower) * ArmBands), 0, ArmBands - 1)];
				if (colour) std::fill(model->colours.begin() + k * 16, model->colours.begin() + k * 16 + 16, colour);
			}
		}
	}
	else
	{
	matchViews(*model, smoothed, bigHull ? solidOnTop : onTop, solidOnTop);
	for (size_t k = 0; k < count && k < model->views.size(); ++k) model->views[k] &= skin[k]; // (a cell inside the body shows where it's the view's skin)
	}
	for (size_t k = itemsFrom; k < model->addedFrom && k < model->views.size(); ++k) model->views[k] = 0xFFFF; // (the items: whole from every view)
	// (a one-frame walker's pieces over its legs are legs too: they swing with them)
	for (size_t k = model->addedFrom; wholeTop > 0.0f && k < model->part.size(); ++k)
	{
		if (model->part[k] == VoxelUnitModel::Item) continue;
		const bool walked = legsWalked && onWalkLegs(walkLegs[0], Front, model->right[k], model->ahead[k], model->up[k]) && onWalkLegs(walkLegs[1], RightSide, model->right[k], model->ahead[k], model->up[k]);
		if (legsWalked ? walked : (model->up[k] < wholeTop * WholeHip && std::abs(model->right[k]) > wholeSide * WholeMiddle)) model->part[k] = VoxelUnitModel::Legs;
	}
	if (!OneBody)
	{
		dropFarPieces(*model, itemsFrom);
		dropFloating(*model);
	}
	// (a tank's turret is of its body from here on: nothing of it swings, and a shot at it meets the tank)
	for (size_t k = 0; tank && k < model->part.size(); ++k) if (model->part[k] == PartCodes[1]) model->part[k] = PartCodes[0];
	// (a tank as high as the game's units are, by the owner's ruling: see standTank)
	// (the levels a tank's turret stands between as made, then as stood: its gun is as high up it as drawn)
	auto turretLevels = [&](int &low, int &high) {
		low = GridUp; high = -1;
		for (int cell = 0; cell < GridCells; ++cell)
			if (owner[cell] == PartCodes[1]) { low = std::min(low, cell % GridUp); high = std::max(high, cell % GridUp); }
	};
	int madeLow = 0, madeHigh = -1, stoodLow = 0, stoodHigh = -1;
	if (tank && gunFound) turretLevels(madeLow, madeHigh);
	if (tank && routine.tankTop > 0.0f) standTank(*model, owner, routine.tankHull * VOXELSCALE, routine.tankTop * VOXELSCALE);
	if (gunFound)
	{
		// (the height of the gun's axis, in levels of the grid from its bottom: a tank's carried with its turret)
		float level = (mounted.height - UpFrom) / Cell;
		if (tank)
		{
			turretLevels(stoodLow, stoodHigh);
			if (madeHigh > madeLow && stoodHigh > stoodLow) level = stoodLow + (level - madeLow) * (float)(stoodHigh - stoodLow) / (float)(madeHigh - madeLow);
		}
		// UNEXCOM's fixed battery has four identical ports around a single body.
		const int ports = mounted.fitted && mounted.barrels == 1 && barrelsWanted == 4 ? 4 : 1;
		for (int port = 0; port < ports; ++port)
			mountBarrels(*model, owner, mounted, tank ? PartCodes[1] : PartCodes[0], level,
				tank && !boxed ? turretTurn : port * 2, gunFrames, palette);
	}
	// (a kneeling body sat low, by the unit table: see sitLow)
	if (routine.kneeling && routine.traits.kneelLow && !routine.whole && !routine.big) sitLow(*model, owner);
	makeHits(*model, owner, solidOnTop);
	const bool rightHolds = placed[0] || (placed[1] && items[1].twoHanded && !places[1].upright);
	const bool leftHolds = placed[1] || (placed[0] && items[0].twoHanded && !places[0].upright);
	// (a swept tail, the legs' while it was made, is the body's: it doesn't swing with either leg, see SweptTailCells)
	for (size_t k = 0; (int)SweptTailCells.size() == GridCells && k < model->part.size(); ++k)
	{
		if (model->part[k] != VoxelUnitModel::Legs) continue;
		const int across = (int)std::floor((model->right[k] - AcrossFrom) / Cell), along = (int)std::floor((model->ahead[k] - AlongFrom) / Cell),
			up = (int)std::floor((model->up[k] - UpFrom) / Cell);
		if (across >= 0 && along >= 0 && up >= 0 && across < GridAcross && along < GridAlong && up < GridUp && SweptTailCells[cellIndex(across, along, up)])
			model->part[k] = VoxelUnitModel::Torso;
	}
	// ("parts: colours": what of the legs is painted in a part's colours is the body's, see colourPartGroups)
	keepColourParts(*model, partGroups);
	// Fitting the staggered feet back to the overlapping side views pins one
	// foot for the entire cycle. Use the normal alternating gait instead.
	if (fittedStride) makeWalk(*model, routine, leftHolds, rightHolds, WalkFrames{}, false, 0.0f);
	else makeWalk(*model, routine, leftHolds, rightHolds, walks, beast, legsWalked ? walkLegsApart(*model) : 0.0f, &parts[0]);
	if (!fittedStride && detectedLegs && !routine.legsByWalk && !beast && !tank && !turret && !smallTurret)
	{
		std::vector<Uint8> original;
		if (inferWalkingLegs(*model, walkLegs, original))
		{
			const double baseline = strideAgreement(*model, walks);
			auto ahead = std::move(model->walkAhead), up = std::move(model->walkUp);
			makeWalk(*model, routine, leftHolds, rightHolds, walks, false, walkLegsApart(*model), &parts[0]);
			// Ignore differences below a quarter of a percentage point per phase.
			if (strideAgreement(*model, walks) <= baseline + 8 * 0.0025)
			{
				model->part.swap(original);
				model->walkAhead = std::move(ahead);
				model->walkUp = std::move(up);
			}
		}
	}
	// (a small turret's wreck is its own block too, as a big turret's: its corpse's picture laid flat on the floor as a
	// body's is was "a big metal smear", the same issue)
	makeFalls(*model, deaths, corpse, lying, palette, routine.big || smallTurret, bigHull || smallTurret, routine.beast || legsASide,
		routine.big && !routine.traits.wreckTall ? WreckTallest * VOXELSCALE : 0.0f);
	return model;
}


#if VOXELSCALE == 1 || defined(VOXELSCALE_ALONE) // (the model's own functions, once: this source is built a second time, see FirstPersonVoxelBodiesFine.cpp; ALONE: the offline tools' build at a scale)
/**
 * The shape a body going down has at a point of its fall: each death frame's in turn, then the body lying.
 * @param progress How far the fall has come (0 standing, 1 down).
 * @return The shape, or null (a body without death frames or a corpse: it stays as it stood).
 */
const VoxelUnitModel::FallShape *VoxelUnitModel::fallAt(double progress) const
{
	if (falls.empty() || progress <= 0.0) return nullptr;
	return &falls[std::min((size_t)(std::min(progress, 1.0) * falls.size()), falls.size() - 1)];
}

/**
 * Whether a shot meets the body at a point (see hits): a solid voxel there that shows from where the shot comes.
 * @param across, along, height The point: voxels to the body's right, ahead and up from the middle of its feet.
 * @param direction The view the shot comes from (0-7, as the colours' direction: see colour).
 * @param level From about the body's height (else from above).
 * @return True if the shot meets it there.
 */
bool VoxelUnitModel::hitAt(float across, float along, float height, int direction, bool level) const
{
	if (swarm && !frames.empty()) return frames.front().hitAt(across, along, height);
	const int x = (int)std::floor(across) - hitFrom[0], y = (int)std::floor(along) - hitFrom[1], z = (int)std::floor(height) - hitFrom[2];
	if (hits.empty() || x < 0 || y < 0 || z < 0 || x >= hitSize[0] || y >= hitSize[1] || z >= hitSize[2]) return false;
	return hits[((size_t)x * hitSize[1] + y) * hitSize[2] + z] >> ((level ? 0 : 8) + direction) & 1;
}

/**
 * Whether a shot meets a body going down at a point: one of the shape's cubes there (a shape is the same from every side).
 * @param across, along, height The point: voxels to the body's right, ahead and up from the middle of its feet.
 * @return True if the shot meets it there.
 */
bool VoxelUnitModel::FallShape::hitAt(float across, float along, float height) const
{
	const int x = (int)std::floor(across) - hitFrom[0], y = (int)std::floor(along) - hitFrom[1], z = (int)std::floor(height) - hitFrom[2];
	if (hits.empty() || x < 0 || y < 0 || z < 0 || x >= hitSize[0] || y >= hitSize[1] || z >= hitSize[2]) return false;
	return hits[((size_t)x * hitSize[1] + y) * hitSize[2] + z] != 0;
}
#endif

/**
 * Writes a body into files (see VoxelUnits::dump): name.points, name.walk and name.fall.
 * @param model The body.
 * @param base The files' name, without its ending.
 */
void VoxelBodies::writeModel(const VoxelUnitModel &model, const std::string &base)
{
	const size_t count = model.part.size();
	// Diagnostic geometry is independent of sprite colours and of pose compression.
	if (FILE *file = std::fopen((base + ".hits").c_str(), "wb"))
	{
		std::fwrite(model.hitFrom, sizeof(int), 3, file);
		std::fwrite(model.hitSize, sizeof(int), 3, file);
		std::fwrite(model.hits.data(), sizeof(Uint16), model.hits.size(), file);
		std::fclose(file);
	}
	if (FILE *file = std::fopen((base + ".points").c_str(), "w"))
	{
		for (size_t k = 0; k < count; ++k)
		{
			std::fprintf(file, "%.2f %.2f %.2f %d", model.right[k], model.ahead[k], model.up[k], model.part[k]);
			for (int slot = 0; slot < 16; ++slot) std::fprintf(file, " %d", model.colour(k, slot % 8, slot < 8));
			std::fprintf(file, " %d %d\n", model.views.empty() ? 0xFFFF : model.views[k], k >= model.addedFrom);
		}
		std::fclose(file);
	}
	if (FILE *file = std::fopen((base + ".walk").c_str(), "w"))
	{
		for (int phase = 0; phase < 8; ++phase)
			for (size_t k = 0; k < count; ++k) std::fprintf(file, "%d %.2f %.2f %.2f\n", phase, model.right[k], model.aheadAt(phase)[k], model.upAt(phase)[k]);
		std::fclose(file);
	}
	// (each of the fall's shapes as a body of its own: fall0, fall1, ... in the .points' form)
	for (size_t shape = 0; shape < model.falls.size(); ++shape)
	{
		if (FILE *file = std::fopen((base + ".fall" + std::to_string(shape) + ".points").c_str(), "w"))
		{
			const VoxelUnitModel::FallShape &fall = model.falls[shape];
			for (size_t k = 0; k < fall.colour.size(); ++k)
			{
				std::fprintf(file, "%.2f %.2f %.2f %d", fall.right[k], fall.ahead[k], fall.up[k], VoxelUnitModel::Torso);
				for (int slot = 0; slot < 16; ++slot) std::fprintf(file, " %d", fall.colour[k]);
				std::fprintf(file, " %d 0\n", 0xFFFF);
			}
			std::fclose(file);
		}
	}
}

}
// Thanks mom and dad! You were the ones who exposed me to my first comp.
