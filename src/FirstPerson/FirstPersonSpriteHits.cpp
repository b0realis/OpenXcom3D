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
 * FirstPersonSpriteHits.cpp: setting "Realistic hitboxes": a unit is hit where its picture shows (with "Voxel units",
 * where its body is).
 *
 * A line of fire meets a unit's picture where it crosses the picture's card (see SpriteCard): the
 * very pixel the line goes through counts, solid or see-through, wherever the card reaches (over
 * the neighbouring tiles too: a bat's wings, a Cyberdisc's rim). The card stands as the 3D view
 * draws the picture, its feet on the floor's top, and for the soldier looked through in 3D it is
 * the card the view draws, leaning as it leans: what he sees is what he hits. With "Voxel units" a
 * unit whose body is made is hit where its body is solid instead (see LineBody), the body standing
 * and turned as the view draws it; a body has no card (nor an outline, see viewCard).
 */
#include "FirstPersonApi.h"
#include "FirstPersonSpriteHits.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>
#include "FirstPersonMode.h"
#include "FirstPersonView.h"
#include "FirstPersonViewShared.h"
#include "FirstPersonVoxelUnits.h"
#include "../Engine/Script.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Battlescape/TileEngine.h"
#include "../Battlescape/UnitSprite.h"
#include "../Engine/FileMap.h"
#include "../Engine/GraphSubset.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"

namespace OpenXcom
{
namespace FirstPerson
{

// Some sheets contain one or two pixels from an adjacent cell. At eye level
// these become floating squares. Only touch the known positions in the copy
// used for the camera and its silhouette. Keep connected details and effects.
void cleanSpriteEdges(const BattleUnit *unit, Surface &frame)
{
	const auto &sheet = unit->getArmor()->getSpriteSheet();
	auto clearIsolated = [&](int x, int y, int w, int h) {
		for (int j = y - 2; j < y + h + 2; ++j)
			for (int i = x - 2; i < x + w + 2; ++i)
				if ((i < x || i >= x + w || j < y || j >= y + h) && frame.getPixel(i, j))
					return;
		for (int j = y; j < y + h; ++j)
			for (int i = x; i < x + w; ++i)
				frame.setPixel(i, j, 0);
	};
	if (unit->getArmor()->getSize() == 1)
	{
		// In the 32x40 sheets, the top left corner is at (16,8).
		if ((frame.getPixel(16, 8) || frame.getPixel(16, 9))
			&& (sheet == "REPTOID_COMMANDO.PCK" || sheet == "REPTOID_SHADOW.PCK"
				|| sheet == "XCOM_CLERGY_H.PCK" || sheet == "FORCE_WARSUIT_H.PCK" || sheet == "XNEKO_041.PCK"
				|| sheet == "CROC.PCK" || sheet == "LOBSTERMAN_BLUE.PCK" || sheet == "MTN_1.PCK"
				|| sheet == "MTN_2.PCK" || sheet == "PIR_725.PCK"))
			clearIsolated(16, 8, 1, 2);
		else if ((frame.getPixel(37, 47) || frame.getPixel(28, 47))
			&& (sheet == "ANTMAN_WORKER.PCK" || sheet == "ANTMAN_WARRIOR.PCK" || sheet == "CLICKOR.PCK"))
		{
			clearIsolated(37, 47, 1, 1);
			clearIsolated(28, 47, 1, 1);
		}
		else if (frame.getPixel(17, 22) && sheet == "ETHEREAL_GRAND_MASTER.PCK")
			clearIsolated(17, 22, 1, 1);
	}
	else if (sheet == "HELLCRAB.PCK")
	{
		clearIsolated(32, 8, 2, 1);
		clearIsolated(14, 16, 1, 1);
	}
	else if (sheet == "DEM_8.PCK" || sheet == "DOOM_PINKY.PCK")
		clearIsolated(0, 55, 1, 1);
	else if (sheet == "SALAMANDRON.PCK" || sheet == "GHOST_DINOSAUR.PCK")
		clearIsolated(31, 63, 2, 1);
	else if (sheet == "BULLFROG.PCK" || sheet == "BADASS_CHRYSSALID.PCK")
	{
		clearIsolated(7, 50, 1, 1);
		clearIsolated(53, 49, 2, sheet == "BULLFROG.PCK" ? 2 : 3);
		if (sheet == "BULLFROG.PCK")
		{
			clearIsolated(49, 53, 1, 1);
			clearIsolated(46, 45, 1, 3);
		}
	}
}

UnitFrameBounds unitFrameBounds(const BattleUnit *unit)
{
	// XCF's Betarian sheet spills the next frame's head into rows 38–39
	// of the arm frames. The arm solver read those pixels as fingertips.
	// Capture starts at y=8. Keep the mod art and classic map intact (#389).
	const auto *armor = unit->getArmor();
	if (armor->getDrawingRoutine() == 1 && armor->getType() == "STR_BETARIAN_ARMOR" && armor->getSpriteSheet() == "BETARIAN.PCK")
		return {8 + 38, unit->getHeight()};
	return {SpriteBufferSize, 0};
}

namespace
{

/// How far a unit's picture reaches across the map from the middle of its tiles, in voxels: half its
/// 32 picture columns (a big unit's 64), SpritePixelX of a voxel each, and a voxel for the gate; a
/// card that leans (the looked-through soldier's own lines) up to its rows' height along the ground
/// more (53 rows, in true proportions).
const double PictureReachSmall = 16 * SpritePixelX + 1.0, PictureReachBig = 32 * SpritePixelX + 1.0, PictureLeanReach = 53 * ZScale;
/// How far below its anchor and above it a unit's picture reaches, in voxels: the rows under the
/// anchor (24 at most) and over it (48 at most), and a voxel for the gate.
const double PictureBelow = 25.0, PictureAbove = 48.0 + 1.0;
/// How much farther off its feet a body going down reaches than its picture standing, in voxels.
const double FallReach = 12.0;
/// How far the 3D view may draw a unit from where the game has it between its small steps (it eases
/// after them, see FirstPersonView::drawUnits), in voxels: the looked-through soldier's own lines meet
/// the picture where it's drawn.
const double GlideReach = 8.0;
/// A line's voxel meets a card where the line crosses it: the voxel's middle within this of the
/// card's plane (a line steps up to a voxel along each axis at a time, up to 1.73 voxels across
/// a tilted card, so a gate this wide is never stepped over) and of the crossing along the line.
const double CardGate = 0.9, CardGateAlong = 1.5;
/// A line counts as the looked-through soldier's own (his crosshair, his shots: see SpriteCard)
/// when it starts within this of the 3D view's eye across the map, in voxels (the game's muzzle
/// point is up to 7 from the middle of his tile).
const double OwnLineReach = 12.0;
/// A point within this of straight above or below a unit across the map, in voxels, sees it from
/// no side: it's seen from the south-east, as the map shows it (see unitViewRotation, uprightCard).
const double StraightAboveReach = 1.0;

double dot(const double a[3], const double b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/**
 * What of a unit picks its sprite frame, besides the battle's animation frame and the side it's
 * seen from: its status (standing, walking, aiming...), facings, steps, falls, kneeling, hovering
 * and what it holds. A unit's picture is made again when any of it changes.
 */
struct Pose
{
	int status = -1, direction = 0, faceDirection = 0, turretDirection = 0, turretType = -1, verticalDirection = 0;
	int walkingPhase = 0, diagonalPhase = 0, fallingPhase = 0;
	bool kneeled = false, floating = false, burning = false, bubbles = false, voxels = false;
	const BattleItem *rightHand = nullptr, *leftHand = nullptr;

	/// The unit's pose now.
	explicit Pose(const BattleUnit *unit = nullptr)
	{
		if (!unit) return;
		status = (int)unit->getStatus();
		direction = unit->getDirection();
		faceDirection = unit->getFaceDirection();
		turretDirection = unit->getTurretDirection();
		turretType = unit->getTurretType();
		verticalDirection = unit->getVerticalDirection();
		walkingPhase = unit->getWalkingPhase();
		diagonalPhase = unit->getDiagonalWalkingPhase();
		fallingPhase = unit->getFallingPhase();
		kneeled = unit->isKneeled();
		floating = unit->isFloating();
		burning = unit->getFire() > 0;
		bubbles = unit->getBreathExhaleFrame() >= 0 && !unit->getFloorAbove();
		voxels = Options::fpsVoxelUnits;
		rightHand = unit->getRightHandWeapon();
		leftHand = unit->getLeftHandWeapon();
	}

	/// The same pose?
	bool operator==(const Pose &other) const
	{
		return status == other.status && direction == other.direction && faceDirection == other.faceDirection
			&& turretDirection == other.turretDirection && turretType == other.turretType && verticalDirection == other.verticalDirection
			&& walkingPhase == other.walkingPhase && diagonalPhase == other.diagonalPhase && fallingPhase == other.fallingPhase
			&& burning == other.burning && bubbles == other.bubbles && voxels == other.voxels
			&& kneeled == other.kneeled && floating == other.floating && rightHand == other.rightHand && leftHand == other.leftHand;
	}
};

/**
 * The units' pictures as lines see them, kept while the battle's animation frame lasts (a tenth
 * of a second: within it the AI weighs many lines at the same units) and the unit keeps its pose
 * (it turns, kneels, takes aim or steps on: made again, see Pose): each unit's frame, as the 3D
 * view composes it from a side (see FirstPersonView::drawUnits), as its solid pixels.
 */
struct Picture
{
	Pose pose;
	bool eyeLevel = false;
	std::vector<Uint8> pixels; // SpriteBufferSize square, 1 for a solid pixel
	std::vector<Uint8> colors; // the same picture's palette colours, unlit (0: nothing there): what a mirror shows (see spriteColorsOf)
};
struct SpriteCache
{
	const SavedBattleGame *save = nullptr;    // the battle they were made for
	int animFrame = -1;                       // and its animation frame
	std::map<std::pair<const BattleUnit*, int>, Picture> pictures; // by unit and view rotation
	Surface *buffer = nullptr;                // where a frame is composed
};

/**
 * The cache (made on first use, kept for the game's life).
 */
SpriteCache &spriteCache()
{
	static SpriteCache cache;
	return cache;
}

/**
 * A unit's picture as seen from one side, as the 3D view composes it (see FirstPersonView::
 * drawUnits): its sprite in the game's own animation frame, turned by the view rotation (the
 * isometric art shows units from the south-east), a big unit's four parts put together as the
 * map draws them; its solid pixels, SpriteBufferSize square.
 * @param save The battle.
 * @param unit The unit.
 * @param rotation The view rotation (3 minus the direction from the unit to the one looking).
 * @param firstPerson Request the eye-level variant for the current soldier and mirrors.
 */
const Picture &pictureOf(SavedBattleGame *save, const BattleUnit *unit, int rotation, bool firstPerson)
{
	SpriteCache &cache = spriteCache();
	if (cache.save != save || cache.animFrame != save->getAnimFrame())
	{
		cache.save = save;
		cache.animFrame = save->getAnimFrame();
		cache.pictures.clear();
	}
	const Pose pose(unit);
	// Do not let a camera frame replace a map or AI frame viewed from the same side.
	Picture &picture = cache.pictures[{ unit, (rotation + 8) % 8 + (firstPerson ? 8 : 0) }];
	if (!picture.pixels.empty() && picture.pose == pose)
	{
		return picture;
	}
	if (!cache.buffer)
	{
		cache.buffer = new Surface(SpriteBufferSize, SpriteBufferSize);
	}
	cache.buffer->clear();
	picture.eyeLevel = firstPerson && drawTurretFrame(save, unit, rotation, *cache.buffer);
	if (!picture.eyeLevel)
	{
		UnitSprite unitSprite(cache.buffer, save->getMod(), save, save->getAnimFrame(), save->getDepth() != 0, 0, 0);
		unitSprite.setViewRotation(rotation);
		const GraphSubset mask(SpriteBufferSize, unitFrameBounds(unit).rows);
		if (unit->getArmor()->getSize() == 1)
		{
			unitSprite.draw(unit, 0, 16, 8, 0, mask, false);
		}
		else
		{
			unitSprite.draw(unit, 0, 16, 8, 0, mask, false);
			unitSprite.draw(unit, 1, 32, 16, 0, mask, false);
			unitSprite.draw(unit, 2, 0, 16, 0, mask, false);
			unitSprite.draw(unit, 3, 16, 24, 0, mask, false);
		}
		if (firstPerson) cleanSpriteEdges(unit, *cache.buffer);
	}
	picture.pose = pose;
	picture.pixels.assign((size_t)SpriteBufferSize * SpriteBufferSize, 0);
	picture.colors.assign((size_t)SpriteBufferSize * SpriteBufferSize, 0);
	cache.buffer->lock();
	for (int y = 0; y < SpriteBufferSize; ++y)
	{
		for (int x = 0; x < SpriteBufferSize; ++x)
		{
			const Uint8 color = cache.buffer->getPixel(x, y);
			picture.colors[(size_t)y * SpriteBufferSize + x] = color;
			picture.pixels[(size_t)y * SpriteBufferSize + x] = color != 0;
		}
	}
	cache.buffer->unlock();
	return picture;
}

/**
 * Whether a voxel is solid in the game's own shapes of the terrain (as TileEngine::voxelCheck
 * finds it: a part's line-of-fire template, an open UFO door left out; a grav lift's floor).
 * @param save The battle.
 * @param x, y, z The voxel.
 * @return True if it's solid; false if open, or off the map.
 */
bool gameSolidVoxel(SavedBattleGame *save, int x, int y, int z)
{
	if (x < 0 || y < 0 || z < 0) return false;
	const Tile *tile = save->getTile(Position(x / 16, y / 16, z / 24));
	if (!tile) return false;
	if (tile->hasGravLiftFloor() && z % 24 < 2)
	{
		const Tile *below = save->getBelowTile(tile);
		if (!(below && below->hasGravLiftFloor())) return true;
	}
	const std::vector<Uint16> *voxelData = save->getMod()->getVoxelData();
	for (int part = O_FLOOR; part <= O_OBJECT; ++part)
	{
		if ((part == O_WESTWALL || part == O_NORTHWALL) && tile->isUfoDoorOpen((TilePart)part)) continue;
		const MapData *data = tile->getMapData((TilePart)part);
		if (!data) continue;
		const size_t index = (size_t)data->getLoftID((z % 24) / 2) * 16 + y % 16;
		if (index < voxelData->size() && ((*voxelData)[index] & (1 << (15 - x % 16)))) return true;
	}
	return false;
}

/**
 * Where a unit's picture stands (see SpriteCard), worked out afresh: the anchor pixel at the middle
 * of its tiles, on its tile's floor (by the tile's terrain level; a unit on the move between the
 * tiles of its step, where the 3D view draws it), raised out of the floor's solid voxels as the 3D
 * view raises it (see FirstPersonView::standingHeight: it builds a floor two voxels
 * thick and stands units on its top). While the view shows the battle, by the view's own reckoning;
 * on the map the same way through the game's voxels (the same for every ordinary floor).
 * @param save The battle.
 * @param unit The unit.
 * @param view The 3D view showing the battle, or null.
 * @param anchor Set to the point, in voxels.
 */
void standingAnchor(SavedBattleGame *save, const BattleUnit *unit, const FirstPersonView *view, double anchor[3])
{
	const int size = unit->getArmor()->getSize();
	// The middle of a unit's tiles at a position, on the floor (by the tile's terrain level).
	auto place = [&](const Position &at, double out[3]) {
		const Tile *tile = save->getTile(at);
		out[0] = at.x * 16.0 + 8.0 * size;
		out[1] = at.y * 16.0 + 8.0 * size;
		out[2] = at.z * 24.0 - (tile ? tile->getTerrainLevel() : 0);
	};
	if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
	{
		// On the move: between the tile it left and the one it's going to, by how far into the step
		// the game is (a diagonal step takes twice as many phases), as the 3D view draws it (see
		// FirstPersonView::drawUnits): not on the tile the game moves it to half way.
		double from[3], to[3];
		place(unit->getLastPosition(), from);
		place(unit->getDestination(), to);
		const double walkPhase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
		const double progress = std::clamp(walkPhase / ((unit->getDirection() % 2) ? 16.0 : 8.0), 0.0, 1.0);
		for (int axis = 0; axis < 3; ++axis) anchor[axis] = from[axis] + (to[axis] - from[axis]) * progress;
	}
	else
	{
		place(unit->getPosition(), anchor);
	}
	double height;
	if (view && view->standingHeightNow(anchor, height, unit))
	{
		anchor[2] = height;
		return;
	}
	// (FirstPersonView::riseOutOfSolid in the game's voxels: the first open voxel up, StandRaiseMax at most)
	const int x = (int)std::floor(anchor[0]), y = (int)std::floor(anchor[1]), z = (int)std::floor(anchor[2]);
	if (x >= save->getMapSizeX() * 16 || y >= save->getMapSizeY() * 16) return;
	for (int raise = 0; raise <= StandRaiseMax; ++raise)
	{
		if (z + raise >= save->getMapSizeZ() * 24) return;
		if (!gameSolidVoxel(save, x, y, z + raise))
		{
			if (raise > 0) anchor[2] = z + raise;
			return;
		}
	}
}

/**
 * Where a unit's picture stands (see standingAnchor), kept while the battle's animation frame lasts,
 * the unit on the same tile and as far into its step, and the 3D view showing the battle or not, as
 * it was: the lines ask it again and again.
 * @param save The battle.
 * @param unit The unit.
 * @param anchor Set to the point, in voxels.
 */
void pictureAnchor(SavedBattleGame *save, const BattleUnit *unit, double anchor[3])
{
	struct Anchor
	{
		const SavedBattleGame *save = nullptr;
		int animFrame = -1, status = -1, phase = -1;
		Position at;
		bool viewed = false;
		double point[3] = {};
	};
	static std::map<const BattleUnit*, Anchor> anchors;
	static const SavedBattleGame *anchorsSave = nullptr;
	if (anchorsSave != save)
	{
		anchors.clear(); // (a new battle's units)
		anchorsSave = save;
	}
	const FirstPersonView *view = FirstPersonMode::shootingView(save->getBattleState());
	Anchor &kept = anchors[unit];
	const int status = (int)unit->getStatus(), phase = unit->getWalkingPhase() + 100 * unit->getDiagonalWalkingPhase();
	if (kept.save != save || kept.animFrame != save->getAnimFrame() || kept.at != unit->getPosition() || kept.viewed != (view != nullptr)
		|| kept.status != status || kept.phase != phase)
	{
		kept.save = save;
		kept.animFrame = save->getAnimFrame();
		kept.status = status;
		kept.phase = phase;
		kept.at = unit->getPosition();
		kept.viewed = view != nullptr;
		standingAnchor(save, unit, view, kept.point);
	}
	std::copy(kept.point, kept.point + 3, anchor);
}

/**
 * The view rotation for a unit's frame seen from a point: the isometric art shows units from the
 * south-east (direction 3); turned by the direction from the unit to the point (0 north,
 * clockwise; atan2 measures from east, so a quarter turn is added), as the 3D view turns it.
 * @param towardsX, towardsY The way from the unit to the point.
 * @return The rotation.
 */
int rotationTowards(double towardsX, double towardsY)
{
	const double degrees = std::atan2(towardsY, towardsX) * 180.0 / Pi;
	const int direction = (((int)std::lround((degrees + 90.0) / 45.0)) % 8 + 8) % 8;
	return 3 - direction;
}

/**
 * The parts of a card every card shares: the unit, where it stands, its anchor pixel and the
 * setting "Unit size", and whether its art below the feet counts (a unit drawn standing in the
 * air: on a floor that art lies flat on the floor, see FirstPersonView::drawUnits).
 * @param save The battle.
 * @param unit The unit.
 * @param card The card to start.
 * @return The card's scale (world size per picture pixel).
 */
double startCard(SavedBattleGame *save, const BattleUnit *unit, SpriteCard &card)
{
	card.unit = unit;
	pictureAnchor(save, unit, card.anchor);
	card.anchorX = 32;
	card.anchorY = unit->getArmor()->getSize() == 1 ? 40 : 48; // the floor diamond's middle; a big unit's, the corner its four tiles share
	card.rowsBelow = unit->haveNoFloorBelow() || unit->getStatus() == STATUS_FLYING;
	return std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
}

// Keep the outline and mirror in step with the displayed frame. A floor that is too near to
// be a real ceiling (stairs, movement between levels) is ignored just as in ceilingOver.
double fitHoverCard(SavedBattleGame *save, SpriteCard &card, double scale)
{
	const BattleUnit *unit = card.unit;
	if (unit->getStatus() == STATUS_COLLAPSING) return scale;
	const bool grounded = unit->getFloatHeight() == 0;
	if (grounded)
	{
		const auto *view = FirstPersonMode::shootingView(save->getBattleState());
		if (!view || card.anchor[2] < 0 || card.anchor[2] >= view->liquidSurfaceZ(card.anchor)) return scale;
	}
	const double room = FirstPersonView::unitCeiling(save, unit, card.anchor[2]) - card.anchor[2];
	const bool fitBody = !grounded && (unitFrameBounds(unit).height > 0 || save->getMod()->getFirstPerson().fitHoverHeight(unit->getArmor()->getType()));
	if (!fitBody && (room >= card.anchorY * scale || room < UnitCeilingCutLeast * (unit->getHeight() + unit->getFloatHeight()))) return scale;
	const auto &picture = card.picture ? *card.picture : pictureOf(save, unit, 0, true).pixels;
	const auto fit = fitHoverSprite(card.anchorY, picture.data(), SpriteBufferSize, room, scale, grounded,
		fitBody ? unit->getHeight() : 0, unit->getFloatHeight());
	card.anchorY = fit.anchor;
	if (fit.scale != scale)
	{
		for (double &axis : card.column) axis *= fit.scale / scale;
		for (double &axis : card.row) axis *= fit.scale / scale;
	}
	return fit.scale;
}

/**
 * A unit's card for a line from a point (everyone's but the looked-through soldier's own): upright,
 * facing the point across the map (straight above or below it, the way the map shows units, from
 * the south-east), its frame the one seen from that side.
 * @param save The battle.
 * @param unit The unit.
 * @param from The point, in voxels.
 * @param card Set to the card.
 */
void uprightCard(SavedBattleGame *save, const BattleUnit *unit, const double from[3], SpriteCard &card)
{
	const double scale = startCard(save, unit, card);
	double towardsX = from[0] - card.anchor[0], towardsY = from[1] - card.anchor[1];
	if (std::hypot(towardsX, towardsY) < StraightAboveReach)
	{
		towardsX = 1.0;
		towardsY = 1.0;
	}
	const double length = std::hypot(towardsX, towardsY);
	towardsX /= length;
	towardsY /= length;
	// Looking along minus towards, right is (towardsY, -towardsX); a picture pixel is SpritePixelX
	// of a voxel across and one voxel up, as the isometric art draws, times the scale.
	const double column[3] = { towardsY * SpritePixelX * scale, -towardsX * SpritePixelX * scale, 0.0 };
	const double row[3] = { 0.0, 0.0, scale };
	const double normal[3] = { towardsX, towardsY, 0.0 };
	std::copy(column, column + 3, card.column);
	std::copy(row, row + 3, card.row);
	std::copy(normal, normal + 3, card.normal);
	card.picture = &pictureOf(save, unit, rotationTowards(towardsX, towardsY), false).pixels;
	fitHoverCard(save, card, scale);
}

/**
 * A unit's card as the 3D view draws it (the looked-through soldier's own lines, see SpriteCard):
 * where it drew it last (a unit on the move as it glides between the game's small steps),
 * square to the view across the map, leaning as the view looks up or down (see FirstPersonView::
 * cardAxes), its frame the one the view shows (smooth up close, as the view draws it: see
 * FirstPersonView::smoothPicture).
 * @param save The battle.
 * @param unit The unit.
 * @param view The view.
 * @param card Set to the card.
 */
void drawnCard(SavedBattleGame *save, const BattleUnit *unit, const FirstPersonView *view, SpriteCard &card)
{
	const double scale = startCard(save, unit, card);
	// Where the view drew it last (it eases each unit between the game's small steps, see
	// FirstPersonView::drawUnits): there, its feet on the floor's top as the view stands it.
	double feet[3], height;
	if (view->drawnFeet(unit, feet) && view->standingHeightNow(feet, height, unit))
	{
		card.anchor[0] = feet[0];
		card.anchor[1] = feet[1];
		card.anchor[2] = height;
	}
	double eye[3];
	view->getSteadyEye(eye);
	const int rotation = unitViewRotation(eye, card.anchor); // (the side the view draws it from)
	const Picture &picture = pictureOf(save, unit, rotation, !view->isoNoDistanceCull());
	card.picture = &picture.pixels;
	view->cardAxes(card.anchor, scale, card.column, card.row, picture.eyeLevel ? 0.0 : hullLayBack(unit));
	// The normal: column cross row, made a unit vector.
	double normal[3] = { card.column[1] * card.row[2] - card.column[2] * card.row[1], card.column[2] * card.row[0] - card.column[0] * card.row[2],
		card.column[0] * card.row[1] - card.column[1] * card.row[0] };
	const double length = std::sqrt(dot(normal, normal));
	for (int axis = 0; axis < 3; ++axis) card.normal[axis] = length > 0.0 ? normal[axis] / length : 0.0;
	fitHoverCard(save, card, scale);
	// Drawn smooth up close (setting "Sprite upscaling"): that picture, the very frame (see FirstPersonView::smoothPicture).
	card.smooth = view->smoothPicture(unit, rotation, *card.picture, card.factor);
	if (!card.smooth) card.factor = 1;
}

/**
 * The voxel body a unit is hit by (settings "Voxel units" and "Realistic hitboxes", the owner's: "hit-boxes should be
 * their whole bodies"): the one made for it as it is now (every unit's is made from the battle's start, see
 * FirstPersonMode::makeVoxelBodies; a unit without one yet is hit by its picture). A unit going down (the game's own
 * fall; one tile big, as the view draws the fall) is hit by the shape the body it was last drawn with has at the fall
 * frame the game has come to (see VoxelUnitModel::falls), turned the way it last faced.
 * @param save The battle.
 * @param unit The unit.
 * @param fall Set to the fall's shape for a unit going down, else null.
 * @param facing Set to the way the body faces.
 * @return The body, or null (hit by its picture).
 */
const VoxelUnitModel *hitBody(SavedBattleGame *save, const BattleUnit *unit, const VoxelUnitModel::FallShape *&fall, int &facing)
{
	fall = nullptr;
	facing = unit->getDirection();
	if (!Options::fpsVoxelUnits)
	{
		return nullptr;
	}
	VoxelUnits *bodies = FirstPersonMode::voxelUnits(save->getBattleState());
	if (!bodies) return nullptr;
	if (unit->getStatus() == STATUS_COLLAPSING && unit->getArmor()->getSize() == 1)
	{
		const VoxelUnitModel *body = bodies->lastBody(unit);
		const int frames = std::max(1, unit->getArmor()->getDeathFrames());
		fall = body ? body->fallAt((unit->getFallingPhase() + 0.5) / (frames + 1)) : nullptr;
		facing = bodies->lastFacing(unit);
		return fall ? body : nullptr;
	}
	const VoxelUnitModel *body = VoxelUnits::suits(unit) ? bodies->bodyNow(unit) : nullptr;
	// (a unit whose sprite is animated: what a shot meets is its body at this frame, see VoxelUnitModel::frames)
	if (body)
	{
		if (body->swarm) facing = 0; // A turn changes the unit's aim, not the cloud.
		fall = body->frameAt(save->getAnimFrame(), unit->getId());
	}
	return body;
}

/// The body a unit is hit by, whichever way (see above).
const VoxelUnitModel *hitBody(SavedBattleGame *save, const BattleUnit *unit)
{
	const VoxelUnitModel::FallShape *fall;
	int facing;
	return hitBody(save, unit, fall, facing);
}

/**
 * A unit's voxel body as a line tests it (see hitBody): where it stands and how it's turned, worked out once for the
 * line (see bodyStance), then tested voxel by voxel (see bodyHit).
 */
struct LineBody
{
	const VoxelUnitModel *body = nullptr;
	const VoxelUnitModel::FallShape *fall = nullptr; // going down: the fall's shape it's hit by
	double feet[3] = {};             // the middle of its feet, in voxels
	double cosine = 1.0, sine = 0.0; // turned to the way it faces
	double scale = 1.0;              // the setting "Unit size"
	int direction = 0;               // the side it shows (its frames' direction, 0-7)
	bool level = true;               // seen level with it, or from above
	int shut = 0;                    // the tiles round it a wall or a closed door shuts off from it (see shutOffTiles)
	int footX = 0, footY = 0, size = 1; // its tiles: the first, and how many across
};

/**
 * The tiles round a unit (a ring a tile wide round its own: bit (y + 1) * (size + 2) + x + 1 for the tile x, y off its
 * first) that a wall or a closed door shuts off from its own, as sight has them (see TileEngine::horizontalBlockage; an
 * open door, a window's glass, an object standing there shut nothing). Nothing of its body is met there: a body reaching
 * past its tile through a closed door was met behind it, the crosshair's shot readout jumping with an Ooze's pulse on the
 * far side of a door no one could see through, and a shot at the door could hit it (a player, GitHub issue #304: "the
 * slime model partially clipped through the door, revealing it strangely ... Should have check to prevent this").
 * @param save The battle.
 * @param unit The unit.
 * @return The tiles shut off.
 */
int shutOffTiles(SavedBattleGame *save, const BattleUnit *unit)
{
	const Position at = unit->getPosition();
	const int size = std::clamp(unit->getArmor()->getSize(), 1, 2);
	int shut = 0;
	for (int y = -1; y <= size; ++y)
		for (int x = -1; x <= size; ++x)
		{
			if (x >= 0 && y >= 0 && x < size && y < size) continue;
			// (from the tile of its own nearest that one)
			Tile *from = save->getTile(Position(at.x + std::clamp(x, 0, size - 1), at.y + std::clamp(y, 0, size - 1), at.z));
			Tile *to = save->getTile(Position(at.x + x, at.y + y, at.z));
			if (from && to && save->getTileEngine()->horizontalBlockage(from, to, DT_NONE, true) > 0) shut |= 1 << ((y + 1) * (size + 2) + x + 1);
		}
	return shut;
}

/**
 * Where a unit's body stands for a line, and what of it shows to the line (see LineBody), as the 3D view draws it (see
 * FirstPersonView::drawUnits, recordVoxelUnit): its feet where its picture's card would stand (see startCard and
 * drawnCard: for the looked-through soldier's own lines where the view drew it last, else where it stands, on the move
 * between the tiles of its step, on the floor's top), turned to the way it faces, at the setting "Unit size", showing
 * the side turned towards the line's start (for his own lines, towards the view's steady eye; straight above or below
 * it, from the south-east: see unitViewRotation), level with it or from higher than VoxelSlantAbove (see
 * VoxelUnitModel::views).
 * @param save The battle.
 * @param unit The unit.
 * @param body Its body.
 * @param fall The fall's shape for a unit going down, else null.
 * @param facing The way the body faces.
 * @param ownView The 3D view for the looked-through soldier's own lines, else null.
 * @param from The line's start, in voxels (a step of a curve: the curve's start, see ArcLines).
 * @param ceiling The same overhead floor that limits the line.
 * @param stance Set to the body as the line tests it.
 */
void bodyStance(SavedBattleGame *save, const BattleUnit *unit, const VoxelUnitModel *body, const VoxelUnitModel::FallShape *fall, int facing, const FirstPersonView *ownView,
	const double from[3], double ceiling, LineBody &stance)
{
	stance.body = body;
	stance.fall = fall;
	stance.shut = shutOffTiles(save, unit);
	stance.footX = unit->getPosition().x;
	stance.footY = unit->getPosition().y;
	stance.size = std::clamp(unit->getArmor()->getSize(), 1, 2);
	SpriteCard card;
	stance.scale = startCard(save, unit, card);
	std::copy(card.anchor, card.anchor + 3, stance.feet);
	if (unit->getStatus() != STATUS_COLLAPSING && unit->getFloatHeight() > 0)
	{
		const double lift = std::max(0.0, unit->getFloatHeight() - body->lowest * stance.scale);
		stance.feet[2] += lift - body->ceilingDrop(ceiling - card.anchor[2], stance.scale, lift);
	}
	double eye[3] = { from[0], from[1], from[2] };
	if (ownView)
	{
		double feet[3], height;
		if (ownView->drawnFeet(unit, feet) && ownView->standingHeightNow(feet, height, unit))
		{
			stance.feet[0] = feet[0];
			stance.feet[1] = feet[1];
			stance.feet[2] = height + ownView->drawnLift(unit); // (a unit held off the ground: its body lifted, see drawUnits)
		}
		ownView->getSteadyEye(eye);
	}
	const double angle = facing * Pi / 4.0;
	stance.cosine = std::cos(angle);
	stance.sine = std::sin(angle);
	stance.direction = ((facing + unitViewRotation(eye, stance.feet)) % 8 + 8) % 8;
	const double flat = std::max(1.0, std::hypot(eye[0] - stance.feet[0], eye[1] - stance.feet[1]));
	stance.level = std::atan2((eye[2] - (stance.feet[2] + 12.0)) * ZScale, flat) < VoxelSlantAbove * Pi / 180.0;
}

/**
 * Does a point of a line hit a unit's body where it stands for the line (see bodyStance)? Where the body is solid there
 * (in its own right, ahead and up, at its size), as it shows from that side.
 * @param stance The body as the line tests it.
 * @param point The point (a voxel's middle), in voxels.
 * @return True if it's hit there.
 */
bool bodyHit(const LineBody &stance, const double point[3])
{
	// (not in a tile a wall or a closed door shuts off from its own, see shutOffTiles)
	if (stance.shut)
	{
		const int x = (int)std::floor(point[0] / Position::TileXY) - stance.footX, y = (int)std::floor(point[1] / Position::TileXY) - stance.footY;
		if (x >= -1 && y >= -1 && x <= stance.size && y <= stance.size && (stance.shut >> ((y + 1) * (stance.size + 2) + x + 1) & 1)) return false;
	}
	const double relativeX = point[0] - stance.feet[0], relativeY = point[1] - stance.feet[1];
	const double measure = stance.scale * stance.body->unit; // (voxels to one of the body's own measures: half for a fine body)
	const float right = (float)((relativeX * stance.cosine + relativeY * stance.sine) / measure);
	const float ahead = (float)((relativeX * stance.sine - relativeY * stance.cosine) / measure);
	const float up = (float)((point[2] - stance.feet[2]) / measure);
	return stance.fall ? stance.fall->hitAt(right, ahead, up) : stance.body->hitAt(right, ahead, up, stance.direction, stance.level);
}

/**
 * The line being walked (see spriteHitAt), worked out once for all its voxels: where it starts
 * and which way it goes, and the cards of the units near enough to it, with where it crosses each
 * and whether on a solid pixel (with "Voxel units", a unit hit by its body has its body instead,
 * see LineBody). A line has a serial number from the game (TileEngine): a new one is worked out
 * afresh.
 */
struct LineCard
{
	BattleUnit *unit;
	SpriteCard card;
	double along;  // where the line crosses the card, in voxels from its start
	bool solid;    // on a solid pixel of the picture
	LineBody body; // with "Voxel units": its body (body.body set), tested voxel by voxel instead of the card
	double ceiling = std::numeric_limits<double>::max(); // nothing of it met at or above this height (the floor over its head, see hitCeiling)
};
struct LineContext
{
	const SavedBattleGame *save = nullptr;
	unsigned serial = 0;
	double start[3] = {}, direction[3] = {};
	std::vector<LineCard> cards;
	bool exact = false; // along the crosshair's exact ray (see ExactLine)
};

/**
 * The line being walked now (one at a time: the game's thread).
 */
LineContext &lineContext()
{
	static LineContext line;
	return line;
}

/**
 * The crosshair's exact ray (see ExactLine): set while the aim's line is walked.
 */
struct ExactRay
{
	bool active = false;
	double eye[3] = {}, direction[3] = {};
	Position start;
	bool crossed = false;   // the last exact line met a picture
	double crossing[3] = {}; // where
};
ExactRay &exactRay()
{
	static ExactRay ray;
	return ray;
}

/**
 * The curve being walked (see ArcLines): while it is, the pictures its steps meet face its start.
 */
struct ArcFacing
{
	bool active = false;
	double from[3] = {}; // the curve's start, in voxels (the middle of its first voxel)
};
ArcFacing &arcFacing()
{
	static ArcFacing facing;
	return facing;
}

/**
 * Works out a line afresh (see LineContext): its start and direction (between the middles of its
 * first and last voxels; the crosshair's own exact ray instead, see ExactLine), whose line it is
 * (the looked-through soldier's own when he is left out of it, the 3D view shows the battle and
 * it starts at his eye: then the pictures are the cards the view draws), and the cards of the
 * units it passes near, but the one left out (or all but the only one tested). A step of a curve
 * (see ArcLines): the cards face the curve's start, the line itself still what crosses them (with
 * "Voxel units", a body shows the curve's start its side, tested at the step's own voxels).
 * @param save The battle.
 * @param origin, target The line's first and last voxels.
 * @param serial The line's serial number.
 * @param excludeUnit The unit left out of it (or null).
 * @param excludeAllBut The only unit it tests (or null: all).
 */
void prepareLine(SavedBattleGame *save, const Position &origin, const Position &target, unsigned serial, const BattleUnit *excludeUnit, const BattleUnit *excludeAllBut)
{
	LineContext &line = lineContext();
	line.save = save;
	line.serial = serial;
	line.cards.clear();
	const ExactRay &ray = exactRay();
	line.exact = ray.active && origin == ray.start;
	double length;
	if (line.exact)
	{
		std::copy(ray.eye, ray.eye + 3, line.start);
		std::copy(ray.direction, ray.direction + 3, line.direction);
		length = std::sqrt(std::pow(target.x - origin.x, 2.0) + std::pow(target.y - origin.y, 2.0) + std::pow(target.z - origin.z, 2.0)) + 1.0;
	}
	else
	{
		const double start[3] = { origin.x + 0.5, origin.y + 0.5, origin.z + 0.5 };
		const double end[3] = { target.x + 0.5, target.y + 0.5, target.z + 0.5 };
		const double span[3] = { end[0] - start[0], end[1] - start[1], end[2] - start[2] };
		length = std::sqrt(dot(span, span));
		if (length < 1e-6) return; // (a line going nowhere crosses nothing)
		std::copy(start, start + 3, line.start);
		for (int axis = 0; axis < 3; ++axis) line.direction[axis] = span[axis] / length;
	}
	// Whose line: the looked-through soldier's own, from his eye, while the 3D view shows the battle.
	const FirstPersonView *view = FirstPersonMode::shootingView(save->getBattleState());
	bool own = false;
	if (view && excludeUnit && excludeUnit == view->getCameraUnit())
	{
		double eye[3];
		view->getEye(eye);
		own = std::hypot(line.start[0] - eye[0], line.start[1] - eye[1]) <= OwnLineReach;
	}
	// The units whose pictures the line may reach (down or left out of it not): where the line is
	// within the heights a unit's picture may have, from below its tile to above it, how near it
	// comes to the middle of its tiles across the map, within the picture's reach.
	// (first a box round the line, as far out as any picture reaches: most units lie outside it)
	const double flat = line.direction[0] * line.direction[0] + line.direction[1] * line.direction[1];
	const double boxReach = PictureReachBig + (own ? PictureLeanReach + GlideReach : 0.0) + 24.0;
	const double end[3] = { line.start[0] + line.direction[0] * length, line.start[1] + line.direction[1] * length, line.start[2] + line.direction[2] * length };
	const double boxLow[3] = { std::min(line.start[0], end[0]) - boxReach, std::min(line.start[1], end[1]) - boxReach, std::min(line.start[2], end[2]) - PictureAbove - 48.0 };
	const double boxHigh[3] = { std::max(line.start[0], end[0]) + boxReach, std::max(line.start[1], end[1]) + boxReach, std::max(line.start[2], end[2]) + PictureBelow + 24.0 };
	for (BattleUnit *unit : *save->getUnits())
	{
		const Position at = unit->getPosition();
		if (at.x * 16.0 < boxLow[0] || at.x * 16.0 > boxHigh[0] || at.y * 16.0 < boxLow[1] || at.y * 16.0 > boxHigh[1] || at.z * 24.0 < boxLow[2] || at.z * 24.0 > boxHigh[2]) continue;
		if (unit->isOut() || unit == excludeUnit || (excludeAllBut && unit != excludeAllBut) || !unit->getTile()) continue;
		const int size = unit->getArmor()->getSize();
		double anchor[3];
		pictureAnchor(save, unit, anchor);
		double from = -1.0, to = length + 1.0;
		const double slack = own ? GlideReach : 0.0;
		const double low = anchor[2] - PictureBelow - slack - line.start[2], high = anchor[2] + PictureAbove + slack - line.start[2];
		if (std::abs(line.direction[2]) > 1e-9)
		{
			const double first = low / line.direction[2], last = high / line.direction[2];
			from = std::max(from, std::min(first, last));
			to = std::min(to, std::max(first, last));
		}
		else if (low > 0.0 || high < 0.0)
		{
			continue;
		}
		if (from > to) continue;
		const double middleX = anchor[0] - line.start[0], middleY = anchor[1] - line.start[1];
		const double nearest = std::clamp(flat > 1e-12 ? (middleX * line.direction[0] + middleY * line.direction[1]) / flat : from, from, to);
		const double asideX = middleX - nearest * line.direction[0], asideY = middleY - nearest * line.direction[1];
		// (a body going down leans back off its feet, farther than its picture is wide: see hitBody)
		const double reach = (size == 1 ? PictureReachSmall : PictureReachBig) + (own ? PictureLeanReach + GlideReach : 0.0)
			+ (unit->getStatus() == STATUS_COLLAPSING ? FallReach : 0.0);
		if (asideX * asideX + asideY * asideY > reach * reach) continue;
		LineCard lineCard;
		lineCard.unit = unit;
		// (nothing of it above the floor over its head, where it isn't drawn: see FirstPersonView::unitCeiling)
		const double ceiling = FirstPersonView::unitCeiling(save, unit, anchor[2]);
		if (ceiling - anchor[2] >= UnitCeilingCutLeast * (unit->getHeight() + unit->getFloatHeight())) lineCard.ceiling = ceiling;
		const VoxelUnitModel::FallShape *fall;
		int facing;
		if (const VoxelUnitModel *body = hitBody(save, unit, fall, facing))
		{
			// (with "Voxel units": its body, tested at each voxel of the line)
			// (a step of a curve: the side shown to the curve's start, as a card faces it, see ArcLines)
			bodyStance(save, unit, body, fall, facing, own ? view : nullptr, arcFacing().active ? arcFacing().from : line.start,
				lineCard.ceiling, lineCard.body);
			lineCard.along = 0.0;
			lineCard.solid = true;
			line.cards.push_back(lineCard);
			continue;
		}
		if (own) drawnCard(save, unit, view, lineCard.card);
		else uprightCard(save, unit, arcFacing().active ? arcFacing().from : line.start, lineCard.card);
		lineCard.solid = cardRay(lineCard.card, line.start, line.direction, lineCard.along);
		if (lineCard.solid) line.cards.push_back(lineCard);
	}
}

}

/**
 * Setting "Realistic hitboxes" (the owner's, GitHub issue #42: "Setting for hit-boxes the same size
 * as sprites!"; the battle's rule, for everyone's shots and the game's line of fire checks, and so
 * its sight too, which walks the same lines (TileEngine::visible, canTargetUnit), in 3D and on the
 * map): on, and the mod's 3D view in the battle.
 * @param state The battle's screen.
 * @return True if units are hit by their pictures.
 */
bool spriteHitboxes(BattlescapeState *state)
{
	return FirstPersonMode::spriteHitboxes(state);
}

/**
 * Which unit's picture a voxel of a line of fire hits (setting "Realistic hitboxes"): the line
 * meets a picture where it crosses its card (see SpriteCard), on the very pixel it goes through
 * there (see cardRay), at the voxel of the line at that crossing; see-through pixels let it on.
 * Any unit's whose card reaches the line, not only the one on the voxel's tile: a picture
 * reaching over a neighbouring tile is hit there too. With "Voxel units" a unit whose body is made
 * is hit where its body is solid (see bodyHit), over a neighbouring tile too. Of two met at the
 * same voxel, the nearer.
 * @param save The battle.
 * @param voxel The voxel.
 * @param origin, target The line's first and last voxels.
 * @param serial The line's serial number (TileEngine counts the lines it walks).
 * @param excludeUnit The unit left out of the line (or null).
 * @param onlyVisible Whether only units the player sees count.
 * @param excludeAllBut The only unit tested (or null: all).
 * @return The unit hit, or null.
 */
BattleUnit *spriteHitAt(SavedBattleGame *save, const Position &voxel, const Position &origin, const Position &target, unsigned serial,
	const BattleUnit *excludeUnit, bool onlyVisible, const BattleUnit *excludeAllBut)
{
	LineContext &line = lineContext();
	if (line.save != save || line.serial != serial)
	{
		prepareLine(save, origin, target, serial, excludeUnit, excludeAllBut);
	}
	const double middle[3] = { voxel.x + 0.5, voxel.y + 0.5, voxel.z + 0.5 };
	const double fromStart[3] = { middle[0] - line.start[0], middle[1] - line.start[1], middle[2] - line.start[2] };
	const double voxelAlong = dot(fromStart, line.direction);
	BattleUnit *hit = nullptr;
	double hitAlong = std::numeric_limits<double>::max();
	for (const LineCard &lineCard : line.cards)
	{
		if (onlyVisible && !lineCard.unit->getVisible()) continue;
		if (middle[2] >= lineCard.ceiling) continue; // (above the floor over its head, where it isn't drawn)
		double along;
		if (lineCard.body.body)
		{
			// A body (setting "Voxel units"): hit at the voxel itself where the body is solid.
			if (!bodyHit(lineCard.body, middle)) continue;
			along = voxelAlong;
		}
		else
		{
			const SpriteCard &card = lineCard.card;
			const double fromAnchor[3] = { middle[0] - card.anchor[0], middle[1] - card.anchor[1], middle[2] - card.anchor[2] };
			if (std::abs(dot(fromAnchor, card.normal)) > CardGate || std::abs(voxelAlong - lineCard.along) > CardGateAlong) continue;
			along = lineCard.along;
		}
		if (along < hitAlong)
		{
			hit = lineCard.unit;
			hitAlong = along;
		}
	}
	if (hit && line.exact)
	{
		ExactRay &ray = exactRay();
		ray.crossed = true;
		for (int axis = 0; axis < 3; ++axis) ray.crossing[axis] = line.start[axis] + line.direction[axis] * hitAlong;
	}
	return hit;
}

/**
 * Starts a curve's lines (see FirstPersonApi.h): with the setting on, the pictures they meet face
 * the curve's start.
 * @param save The battle.
 * @param origin The curve's first voxel.
 */
ArcLines::ArcLines(SavedBattleGame *save, const Position &origin) : _set(save && spriteHitboxes(save->getBattleState()))
{
	ArcFacing &facing = arcFacing();
	_outerActive = facing.active;
	std::copy(facing.from, facing.from + 3, _outerFrom);
	if (_set)
	{
		facing.active = true;
		facing.from[0] = origin.x + 0.5;
		facing.from[1] = origin.y + 0.5;
		facing.from[2] = origin.z + 0.5;
		lineContext().save = nullptr; // (worked out afresh, as ExactLine does)
	}
}

/**
 * Ends a curve's lines: the pictures face each line's own start again.
 */
ArcLines::~ArcLines()
{
	if (_set)
	{
		ArcFacing &facing = arcFacing();
		facing.active = _outerActive;
		std::copy(_outerFrom, _outerFrom + 3, facing.from);
		lineContext().save = nullptr;
	}
}

/**
 * Where an arcing shot at a unit aims across the map (see FirstPersonApi.h): with the setting on, a
 * big unit's middle (its picture stands there, see standingAnchor; the game aims at the tile's).
 * @param state The battle's screen.
 * @param unit The unit aimed at.
 * @param aim The point aimed at, its across the map (x, y) set to the big unit's middle.
 */
void arcAimAtPicture(BattlescapeState *state, const BattleUnit *unit, Position &aim)
{
	const int size = unit ? unit->getArmor()->getSize() : 1;
	if (size < 2 || !spriteHitboxes(state))
	{
		return;
	}
	aim.x = unit->getPosition().x * 16 + 8 * size;
	aim.y = unit->getPosition().y * 16 + 8 * size;
}

/**
 * Does a curve tried for an arcing shot land on the unit aimed at (see FirstPersonApi.h)? With the
 * setting on, a shot's curve that met the unit on the aimed tile (its picture: see spriteImpact, the
 * stop on one of its tiles) on any of its tiles.
 * @param save The battle.
 * @param thrown A throw's curve (never: an item stopped by a unit drops short of its tile).
 * @param meets What the curve met (V_UNIT...).
 * @param impact Where it stopped.
 * @param aimTile The tile of the point aimed at.
 * @return True if it lands on the unit aimed at.
 */
bool arcMeetsAimedUnit(SavedBattleGame *save, bool thrown, int meets, const Position &impact, const Position &aimTile)
{
	if (thrown || meets != V_UNIT || !spriteHitboxes(save->getBattleState()))
	{
		return false;
	}
	const Tile *aimed = save->getTile(aimTile), *stopped = save->getTile(impact.toTile());
	const BattleUnit *unit = aimed ? aimed->getOverlappingUnit(save) : nullptr;
	return unit && stopped && stopped->getOverlappingUnit(save) == unit;
}

/**
 * Where the game is to count a round that met a unit's picture as stopping (setting "Full sprite
 * hitboxes"; its hits, the body part and the blast are worked out from there, on the unit's tile):
 * the voxel itself if it lies on one of the unit's tiles, else the nearest voxel of them (a picture
 * reaching over a neighbouring tile, or above its level, was hit there).
 * @param save The battle.
 * @param unit The unit hit.
 * @param voxel The voxel of the line where it met the picture.
 * @return The voxel.
 */
Position spriteImpact(SavedBattleGame *, const BattleUnit *unit, const Position &voxel)
{
	const int size = unit->getArmor()->getSize();
	const Position at = unit->getPosition();
	return Position(std::clamp<int>(voxel.x, at.x * 16, (at.x + size) * 16 - 1), std::clamp<int>(voxel.y, at.y * 16, (at.y + size) * 16 - 1),
		std::clamp<int>(voxel.z, at.z * 24, at.z * 24 + 23));
}

// These are optional graphics. A missing or unreadable sheet must leave
// UnitSprite in charge, including with OXCE's eager resource loading enabled.
static Surface *turretPicture(RuleFirstPerson::TurretAtlas &atlas)
{
	if (!atlas.tried)
	{
		atlas.tried = true;
		if (atlas.file.empty() || !FileMap::fileExists(atlas.file)) return nullptr;
		try
		{
			auto picture = std::make_shared<Surface>(1, 1);
			picture->loadImage(atlas.file);
			if (picture->getSurface() && picture->getSurface()->format->BytesPerPixel == 1)
				atlas.picture = std::move(picture);
		}
		catch (const std::exception &error)
		{
			Log(LOG_WARNING) << "OpenXcom3D: using original sprites for " << atlas.file << ": " << error.what();
		}
	}
	return atlas.picture.get();
}

// Inset outlines need the same choice as the camera. Sheet names alone can
// collide across mods (OBLITERATOR is a disc in XCF and infantry in 40k).
static const RuleFirstPerson::TurretSprite *eyeLevelArt(const SavedBattleGame *save, const BattleUnit *unit, bool falling = false)
{
	if (Options::fpsVoxelUnits) return nullptr;
	const auto &rules = save->getMod()->getFirstPerson();
	if (!rules.isEnabled()) return nullptr;
	const Armor *armor = unit->getArmor();
	const auto *art = rules.turretSprite(armor->getSpriteSheet(), armor->getType());
	if (!art || art->size != armor->getSize() || (!art->unit.empty() && art->unit != unit->getType()))
		return nullptr;
	if (falling)
	{
		// A stunned pilot can get back up. Keep the mod's ordinary fall.
		if (unit->getHealth() > 0 || (Options::fpsMuzzleFlash ? art->destroy : art->collapse).empty()) return nullptr;
	}
	else if (unit->isOut() || unit->getStatus() == STATUS_COLLAPSING || unit->getFire() > 0)
		return nullptr;
	const int type = unit->getTurretType();
	if (!art->mounts.empty() && art->mountRow(type) < 0) return nullptr;
	return art;
}

/**
 * One composition for the first-person picture, its outline and reflections.
 * The atlas uses battle palette indices with transparent zero, just like UnitSprite.
 */
bool drawTurretFrame(const SavedBattleGame *save, const BattleUnit *unit, int rotation, Surface &buffer,
	unsigned shotAge, double fall)
{
	const auto *art = eyeLevelArt(save, unit, fall >= 0.0);
	if (!art) return false;
	const auto &rules = save->getMod()->getFirstPerson();
	const int type = unit->getTurretType();
	// Hover propulsion cycles with the battle. Running gear only advances
	// when the chassis moves, never when the turret alone turns.
	int body = art->body;
	if (unit->getOriginalMovementType() == MT_FLY && !art->hover.empty())
	{
		const size_t phase = save->getAnimFrame() + size_t(unit->getId()) * art->hoverOffset;
		body = art->hover[phase % art->hover.size()];
	}
	else if (!art->walk.empty() && unit->getStatus() == STATUS_WALKING)
		body = art->walk[unit->getWalkingPhase() % art->walk.size()];
	// A swivelling gun recoils independently of its chassis. A wreck is
	// a single silhouette facing with the hull, even on a turreted unit.
	const bool mounted = fall < 0.0 && !art->mounts.empty();
	int mount = mounted ? art->mountRow(type) : -1;
	if (fall >= 0.0)
	{
		const auto &rows = Options::fpsMuzzleFlash ? art->destroy : art->collapse;
		body = rows[std::min(size_t(fall * rows.size()), rows.size() - 1)];
	}
	else
	{
		constexpr unsigned frameMs = 55;
		const auto &rows = Options::fpsMuzzleFlash ? art->fire : art->recoil;
		const size_t frame = shotAge / frameMs;
		if (frame < rows.size())
		{
			if (mounted) mount = rows[frame];
			else body = rows[frame];
		}
	}
	// The outer sixteen rows on either side of the art are always transparent.
	// Store the middle strip once per hull / turret, never their combinations.
	constexpr int width = SpriteBufferSize, height = 32, firstRow = (SpriteBufferSize - height) / 2;
	const Surface *atlas = turretPicture(rules.turretAtlas());
	if (!atlas || atlas->getWidth() != width * 8 || atlas->getHeight() % height != 0
		|| body < 0 || (mounted && mount < 0) || std::max(body, mount) >= atlas->getHeight() / height) return false;

	// Column 3 faces the viewer, as in OXCE. Only a separate mount swivels
	// independently. A one-piece sentry turns as a whole with its turret.
	const int hullDir = (unit->getDirection() + rotation + 8) % 8;
	const int turretDir = type < 0 ? hullDir : (unit->getTurretDirection() + rotation + 8) % 8;
	// Test both layers before writing either one. A hole in a mod's atlas
	// must never leave a floating mount or a vehicle with its turret missing.
	auto frameAt = [&](int row, int dir) -> const Uint8 * {
		const Uint8 *start = atlas->getRaw(dir * width, row * height);
		for (int y = 0; y < height; ++y)
		{
			const Uint8 *line = start + y * atlas->getPitch();
			if (std::any_of(line, line + width, [](Uint8 c) { return c != 0; })) return start;
		}
		return nullptr;
	};
	const Uint8 *base = frameAt(body, mounted || fall >= 0.0 ? hullDir : turretDir);
	const Uint8 *top = mounted ? frameAt(mount, turretDir) : nullptr;
	if (!base || (mounted && !top)) return false;
	// Eye-level art bypasses UnitSprite. Use the same palette script for
	// rider hair and skin, and for TWoTS corrosion on both layers.
	using AcidTag = ScriptValues<BattleUnit>::Tag;
	const auto acid = save->getMod()->getFirstPerson().twots()
		? save->getMod()->getScriptGlobal()->getTag<AcidTag>("Tag.ACID_LEVEL") : AcidTag{};
	Uint8 tint[256];
	const bool recolor = (art->recolor || (acid && unit->getScriptValues().get(acid) > 0))
		&& VoxelUnits::recolourTable(unit, save, save->getAnimFrame(), tint);
	for (int y = 0; y < height; ++y)
	{
		auto *dst = buffer.getRaw(0, firstRow + y);
		const int offset = y * atlas->getPitch();
		std::copy_n(base + offset, width, dst);
		if (top)
		{
			for (int x = 0; x < width; ++x) if (top[offset + x]) dst[x] = top[offset + x];
		}
		if (recolor)
		{
			for (int x = 0; x < width; ++x) if (dst[x]) dst[x] = tint[dst[x]];
		}
	}
	// Match UnitSprite's exhale height. A 2x2 walker has a single centered
	// breathing point. Switching the whole body back to isometric art for
	// each bubble would briefly change its shape and weapon direction.
	const int breath = unit->getBreathExhaleFrame();
	if (breath >= 0 && save->getDepth() && unit->getArmor()->drawBubbles() && !unit->getFloorAbove())
	{
		auto *set = const_cast<Mod *>(save->getMod())->getSurfaceSet("BREATH-1.PCK", false);
		if (auto *bubble = set ? set->getFrame(breath) : nullptr)
			bubble->blitNShade(&buffer, 16, (art->size == 2 ? 8 : 0) - unit->getHeight(), 0, GraphSubset(width, width));
	}
	return true;
}

/**
 * How far a unit's card lies back whatever the view's pitch (see FirstPersonSpriteHits.h): a hull's, a unit two
 * tiles by two that is a vehicle: drawn by the tanks' routine (2: tanks, hover tanks, turrets), the Cyberdisc's (3) or
 * TFTD's tanks' (11: the Coelacanth, the Displacer), or unable to move whatever draws it (a turret drawn by a walker's
 * routine: XPiratez's truck turret). The big creatures stand upright as the small units do: the walkers (the Sectopod,
 * the Reaper, the Triscene) and TFTD's Hallucinoid and Xarquid (lying back, the Xarquid's shell lay on the seabed like
 * a plate: the owner, "this looks wrong").
 */
double hullLayBack(const BattleUnit *unit)
{
	if (!unit || unit->getArmor()->getSize() < 2) return 0.0;
	const int routine = unit->getArmor()->getDrawingRoutine();
	const bool vehicle = routine == 2 || routine == 3 || routine == 11 || !unit->getArmor()->allowsMoving();
	return vehicle ? HullLayBack * Pi / 180.0 : 0.0;
}

/**
 * A unit's upright card for a mirror (see FirstPersonSpriteHits.h).
 */
bool mirrorCard(SavedBattleGame *save, const BattleUnit *unit, MirrorCard &card)
{
	if (!save || !unit || unit->isOut() || !unit->getTile())
	{
		return false;
	}
	SpriteCard standing;
	card.scale = startCard(save, unit, standing);
	card.scale = fitHoverCard(save, standing, card.scale);
	std::copy(standing.anchor, standing.anchor + 3, card.anchor);
	card.anchorX = standing.anchorX;
	card.anchorY = standing.anchorY;
	card.rowsBelow = standing.rowsBelow;
	return true;
}

HoverFit fitHoverSprite(int anchor, const Uint8 *pixels, int pitch, double room, double scale, bool wading, int bodyHeight, int clearance)
{
	const HoverFit unchanged{anchor, scale};
	if (room <= 0.0 || scale <= 0.0 || !pixels
		|| anchor <= 0 || anchor >= SpriteBufferSize || pitch < SpriteBufferSize) return unchanged;
	const int limit = room >= anchor * scale ? 0 : anchor - (int)std::floor(room / scale);
	auto blank = [&](int row) {
		const Uint8 *line = pixels + row * pitch;
		return std::all_of(line, line + SpriteBufferSize, [](Uint8 pixel) { return pixel == 0; });
	};
	// Include rows below the floor diamond only for artwork known to fill
	// the entire frame. Leave room underneath for the unit's real hover.
	if (bodyHeight > 0)
	{
		int first = 0, last = SpriteBufferSize - 1;
		while (first <= last && blank(first)) ++first;
		if (first > last) return unchanged;
		while (last > first && blank(last)) --last;
		const double fitted = std::min(scale, std::min(double(bodyHeight), room) / (last - first + 1));
		const double gap = std::clamp(room - fitted * (last - first + 1), 0.0, double(std::max(0, clearance)));
		return {last + 1 + (int)std::floor(gap / fitted), fitted};
	}
	if (limit <= 0) return unchanged;
	int top = 0;
	while (top < limit && blank(top)) ++top;
	if (top == limit) return unchanged;

	// Tall isometric art can exceed the remaining headroom in a sewer.
	// Keep the wader's feet planted and fit the whole figure uniformly.
	if (wading) return {anchor, std::max(scale * 0.8, room / (anchor - top))};

	// Rows below the floor diamond can contain a detached shadow or even
	// the next frame's pixels (#367). They do not occupy air in this room.
	// Never lower a frame that actually reaches the ground.
	if (!blank(anchor) || !blank(anchor - 1)) return unchanged;
	int bottom = anchor - 2;
	while (bottom > top && blank(bottom)) --bottom;
	const int fitted = std::max(anchor - (limit - top), bottom + 2);
	// Move first. Only if the body itself is taller than the remaining
	// space, allow a modest uniform reduction, preserving its proportions.
	return { fitted, std::clamp(room / (fitted - top), scale * 0.85, scale) };
}

/**
 * A unit's picture from one of its eight sides, in its colours (see FirstPersonSpriteHits.h).
 */
const std::vector<Uint8> &spriteColorsOf(SavedBattleGame *save, const BattleUnit *unit, int side, bool hold)
{
	// Kept apart from the lines' pictures, which are made anew every animation frame: a mirror asks for all eight
	// sides of a dozen units every frame drawn, and composing those ten times a second cost half a millisecond a
	// frame. A side is made again when the unit's pose changes (it turns, kneels, takes aim, steps on), and else
	// every MirrorPictureLasts ms, each unit and side at its own moment (what only the animation moves, a flame, a
	// floater's sway, is a little late in a mirror).
	const Uint32 MirrorPictureLasts = 400;
	struct Kept
	{
		Pose pose;
		Uint32 made = 0;
		std::vector<Uint8> colors;
	};
	static const SavedBattleGame *keptFor = nullptr;
	static std::map<std::pair<const BattleUnit*, int>, Kept> keptPictures;
	if (keptFor != save)
	{
		keptFor = save;
		keptPictures.clear();
	}
	Kept &kept = keptPictures[{ unit, side }];
	const Pose pose(unit);
	const Uint32 now = SDL_GetTicks();
	// (held: the picture it had, a unit going down whose body holds its last facing while the game turns it round)
	if (kept.colors.empty() || (!hold && (!(kept.pose == pose) || now - kept.made >= MirrorPictureLasts)))
	{
		const int rotation = 3 - side;
		if (kept.colors.empty()) kept.made = now - (Uint32)((unit->getId() * 37 + side * 53) % (int)MirrorPictureLasts); // (its own moment)
		else kept.made = now;
		kept.pose = pose;
		kept.colors = pictureOf(save, unit, rotation, true).colors;
	}
	return kept.colors;
}

/**
 * The side a unit's frame is drawn from in a 3D view (see FirstPersonSpriteHits.h).
 */
int unitViewRotation(const double eye[3], const double feet[3])
{
	const double towardsX = eye[0] - feet[0], towardsY = eye[1] - feet[1];
	if (std::hypot(towardsX, towardsY) < StraightAboveReach)
	{
		return rotationTowards(1.0, 1.0); // from the south-east, as the map shows it
	}
	return rotationTowards(towardsX, towardsY);
}

/**
 * The card the lines from a 3D view's eye test for a unit (see FirstPersonSpriteHits.h).
 */
bool viewCard(SavedBattleGame *save, const BattleUnit *unit, const FirstPersonView *view, SpriteCard &card)
{
	if (!save || !unit || !view || unit->isOut() || !unit->getTile() || hitBody(save, unit))
	{
		return false; // (with "Voxel units" a unit hit by its body has no card: bodies aren't outlined)
	}
	// A first-person inset also shows eye-level art, even though it does
	// not own the active soldier's camera.
	if (view == FirstPersonMode::shootingView(save->getBattleState())
		|| (!view->isoNoDistanceCull() && eyeLevelArt(save, unit)))
	{
		drawnCard(save, unit, view, card);
	}
	else
	{
		double eye[3];
		view->getEye(eye);
		uprightCard(save, unit, eye, card);
	}
	return true;
}

/**
 * Where a line crosses a card, and whether on a solid pixel (see FirstPersonSpriteHits.h): the
 * point on the card's plane, its picture column and row (the floor of how many pixels across and
 * down from the anchor pixel it lies, as the 3D view finds a pixel, see FirstPersonView::drawSprite).
 */
bool cardRay(const SpriteCard &card, const double start[3], const double direction[3], double &along)
{
	along = 0.0;
	const double facing = dot(direction, card.normal);
	if (std::abs(facing) < 1e-9 || !card.picture)
	{
		return false; // (a line along the card's plane: it's seen edge on)
	}
	const double toAnchor[3] = { card.anchor[0] - start[0], card.anchor[1] - start[1], card.anchor[2] - start[2] };
	along = dot(toAnchor, card.normal) / facing;
	const double fromAnchor[3] = { start[0] + direction[0] * along - card.anchor[0], start[1] + direction[1] * along - card.anchor[1],
		start[2] + direction[2] * along - card.anchor[2] };
	const double across = dot(fromAnchor, card.column) / dot(card.column, card.column);
	const double up = dot(fromAnchor, card.row) / dot(card.row, card.row);
	if (card.smooth)
	{
		// The smooth picture: factor times as many pixels each way, its anchor pixel as many times further in.
		const SDL_Surface *surface = const_cast<Surface*>(card.smooth)->getSurface(); // read only
		const double column = std::floor(card.factor * (card.anchorX + across)), row = std::floor(card.factor * (card.anchorY - up));
		if (column < 0 || row < 0 || column >= surface->w || row >= surface->h || (row >= card.anchorY * card.factor && !card.rowsBelow))
		{
			return false;
		}
		return ((const Uint8 *)surface->pixels)[(size_t)row * surface->pitch + (size_t)column] != 0;
	}
	const double column = std::floor(card.anchorX + across), row = std::floor(card.anchorY - up);
	if (column < 0 || row < 0 || column >= SpriteBufferSize || row >= SpriteBufferSize || (row >= card.anchorY && !card.rowsBelow))
	{
		return false;
	}
	return (*card.picture)[(size_t)row * SpriteBufferSize + (size_t)column] != 0;
}

/**
 * Starts the crosshair's exact ray (see FirstPersonSpriteHits.h).
 */
ExactLine::ExactLine(const double eye[3], const double direction[3], const Position &start)
{
	ExactRay &ray = exactRay();
	ray.active = true;
	std::copy(eye, eye + 3, ray.eye);
	std::copy(direction, direction + 3, ray.direction);
	ray.start = start;
	ray.crossed = false;
	lineContext().save = nullptr; // (worked out afresh: the same voxels may have been walked before without it)
}

/**
 * Ends the crosshair's exact ray.
 */
ExactLine::~ExactLine()
{
	exactRay().active = false;
	lineContext().save = nullptr;
}

/**
 * Where the last exact line met a picture (see FirstPersonSpriteHits.h).
 */
bool lastExactCrossing(double point[3])
{
	const ExactRay &ray = exactRay();
	if (!ray.crossed) return false;
	std::copy(ray.crossing, ray.crossing + 3, point);
	return true;
}

/**
 * Where a round that met a unit's picture struck it, for the armour side and the body part it hits
 * (setting "Realistic hitboxes"; BattleUnit::damage tells the side by which way that point lies
 * from the unit's middle). The picture is a card through the middle, so the point lies to the side
 * along the card and hardly towards the shooter at all: a round from straight ahead would hit the
 * flank, or the rear. It's pushed out towards the shooter by SpriteHitPush, as the game's own hit
 * shape would have stopped the round on its near side; how far to the side and how high it struck
 * stay. A shooter straight above or below pushes nothing.
 * @param relative Where it struck, from the unit's middle (at its floor), in voxels.
 * @param unit The unit hit.
 * @param shooter Who fired.
 * @return The point to tell the side and the body part by.
 */
Position spriteHitRelative(const Position &relative, const BattleUnit *unit, const BattleUnit *shooter)
{
	const int unitSize = unit->getArmor()->getSize(), shooterSize = shooter->getArmor()->getSize();
	const double towardsX = (shooter->getPosition().x * 16.0 + 8.0 * shooterSize) - (unit->getPosition().x * 16.0 + 8.0 * unitSize);
	const double towardsY = (shooter->getPosition().y * 16.0 + 8.0 * shooterSize) - (unit->getPosition().y * 16.0 + 8.0 * unitSize);
	const double length = std::hypot(towardsX, towardsY);
	if (length < 1.0)
	{
		return relative;
	}
	return Position(relative.x + (int)std::lround(towardsX / length * SpriteHitPush), relative.y + (int)std::lround(towardsY / length * SpriteHitPush), relative.z);
}

}
}
