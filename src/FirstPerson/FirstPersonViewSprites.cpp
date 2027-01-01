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
 * FirstPersonViewSprites.cpp: units and items standing in the 3D world.
 *
 * The game's own unit and item sprites, drawn where they stand and turned to show the side that
 * faces the camera, easing between the game's steps, flinching when hit, with soft shadows;
 * smoke and fire on tiles; and the numbered markers over the visible enemies.
 */
#include "FirstPersonHudIcons.h"
#include "FirstPersonView.h"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <map>
#include <unordered_set>
#include <string>
#include <vector>
#include <SDL.h>
#include "FirstPersonApi.h"
#include "FirstPersonDamageNumbers.h"
#include "FirstPersonMode.h"
#include "../Mod/MapDataSet.h"
#include "../Engine/Font.h"
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Engine/Palette.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleEnviroEffects.h"
#include "../Mod/RuleItem.h"
#include "../Mod/Unit.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Battlescape/Pathfinding.h"
#include "../Savegame/Tile.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Battlescape/Camera.h"
#include "../Battlescape/ItemSprite.h"
#include "../Battlescape/Position.h"
#include "../Battlescape/UnitSprite.h"
#include "FirstPersonParticles.h"
#include "FirstPersonSpriteHits.h"
#include "FirstPersonViewShared.h"

namespace OpenXcom
{

/**
 * Projects a point in the world onto the view: where on the screen it is, and how far ahead
 * of the camera. The camera's axes are in true proportions, so the point's height is first
 * scaled from voxels to true proportions (see ZScale).
 * @param world The point, in voxels.
 * @param screenX Out: its pixel column on the view (fractional, may be off the view).
 * @param screenY Out: its pixel row on the view (fractional, may be off the view).
 * @param depth Out: its distance ahead of the camera along the view direction, the same
 *              measure as the depth buffer.
 * @return False if it's behind the camera, or closer than 4 (then nothing is set).
 */
bool FirstPersonView::projectToScreen(const double world[3], double &screenX, double &screenY, double &depth) const
{
	// The point relative to the eye, in the camera's frame: ahead, to the right and up.
	double relative[3], ahead = 0.0, toRight = 0.0, upward = 0.0;
	for (int axis = 0; axis < 3; ++axis)
	{
		relative[axis] = (world[axis] - _eye[axis]) * (axis == 2 ? ZScale : 1.0);
		ahead += relative[axis] * _forward[axis];
		toRight += relative[axis] * _right[axis];
		upward += relative[axis] * _up[axis];
	}
	if (ahead < 4.0)
	{
		return false;
	}
	// Perspective: the focal length is how many pixels one unit across is at a distance of one;
	// the view axis meets the picture in its middle (in VR, an eye's off-centre point: see axisX).
	const double focalLength = focalPixels();
	screenX = axisX() + toRight * focalLength / ahead;
	screenY = axisY() - upward * focalLength / ahead;
	depth = ahead;
	return true;
}

// At the map angle a 3D floor slab projects two voxels above the map's
// floor diamond. Its edge can cut into a broad unit in the preceding tile.
// Only an ordinary slab on the same level belongs underneath that unit.
bool FirstPersonView::isoFlatFloorUnderUnit(Uint32 sceneKey, Uint32 unitKey) const
{
	if (_isoVoxelShare < 1.0f || (sceneKey & 15) != 0) return false;
	const Uint32 index = sceneKey >> 4;
	if (index >= _tileViews.size() || index / _isoTilesPerLevel != (unitKey >> 4) / _isoTilesPerLevel) return false;
	const TileView &tile = _tileViews[index];
	const VoxelModel *floor = tile.part[O_FLOOR];
	return tile.discovered && floor && !floor->empty && floor->max[2] <= 1
		&& !floor->water && !floor->stillWater && !floor->liquidHeight && !floor->ghost;
}

// One projection for drawing and testing floor items. Test the original
// pixels before blending: the last visible pile can change when a nearer
// one fades, even with a stationary pointer (#366).
struct FirstPersonView::SpritePlane
{
	double anchor[3], level[2], cardUp[3], cardFacing[3];
	double anchorAcross, anchorFacing, columnSize, rowSize, lyingRowSize;
	double floorHeight, floorSlope, anchorAlong, floorReach, eyeZ, floorCut, ceilingCut;
	int anchorY, spriteHeight;
	bool lying;

	static double dot(const double a[3], const double b[3])
	{
		return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
	}

	SpritePlane(const FirstPersonView &view, const SpriteDraw &draw)
	{
		const double *eye = view._eye;
		eyeZ = eye[2];
		anchor[0] = draw.world[0] - eye[0];
		anchor[1] = draw.world[1] - eye[1];
		anchor[2] = (draw.world[2] - eyeZ) * ZScale;
		level[0] = std::cos(view._yaw);
		level[1] = std::sin(view._yaw);
		const double elevation = std::atan2(anchor[2], std::sqrt(anchor[0]*anchor[0] + anchor[1]*anchor[1]));
		const double tilt = view.spriteCardTilt(elevation, draw.layBack, draw.unit != nullptr, draw.leanRoom);
		const double c = std::cos(tilt), s = std::sin(tilt);
		cardUp[0] = -s * level[0]; cardUp[1] = -s * level[1]; cardUp[2] = c;
		cardFacing[0] = c * level[0]; cardFacing[1] = c * level[1]; cardFacing[2] = s;
		anchorAcross = dot(anchor, view._levelRight);
		anchorFacing = dot(anchor, cardFacing);
		anchorY = draw.anchorY;
		spriteHeight = draw.sprite->getHeight();
		columnSize = draw.scale * SpritePixelX;
		rowSize = draw.scale * ZScale * draw.standingSquash;
		lyingRowSize = draw.scale * LyingRowVoxels;
		floorCut = draw.floorCut;
		ceilingCut = draw.ceilingCut;
		// Art below the feet follows the slope towards the camera.
		lying = draw.pose == SpritePose::Lying;
		floorHeight = anchor[2] + SpriteFloorLift;
		floorSlope = draw.lyingSlope * ZScale;
		const double along = anchor[0] * level[0] + anchor[1] * level[1];
		const double lead = lying && view._isoTurned && draw.unit ? spriteFloorLead(along, anchor[2]) : 0.0;
		anchorAlong = along - lead;
		floorReach = (spriteHeight - anchorY) * lyingRowSize + lead;
	}

	// Intersect the upright card or its lower rows lying on the floor.
	bool meet(const double ray[3], bool belowAnchor, double &distance, double &spriteRow) const
	{
		distance = -1.0;
		spriteRow = 0.0;
		if (lying && belowAnchor && floorHeight >= 0.0)
		{
			return false;
		}
		// The floor's height towards the camera: floorHeight + floorSlope * (anchorAlong - along),
		// along being how far ahead the ray's point is; where the ray comes down onto it.
		const double rayAlong = ray[0] * level[0] + ray[1] * level[1];
		const double descent = ray[2] + floorSlope * rayAlong;
		if (lying && belowAnchor && descent < 0.0 && floorHeight < 0.0)
		{
			distance = (floorHeight + floorSlope * anchorAlong) / descent;
			const double towardsCamera = anchorAlong - rayAlong * distance;
			spriteRow = anchorY + towardsCamera / lyingRowSize;
		}
		if (spriteRow < anchorY || distance < 0.0)
		{
			const double facing = dot(ray, cardFacing);
			if (facing <= 1e-9) return false;
			distance = anchorFacing / facing;
			const double fromAnchor[3] = { ray[0] * distance - anchor[0], ray[1] * distance - anchor[1], ray[2] * distance - anchor[2] };
			spriteRow = anchorY - dot(fromAnchor, cardUp) / rowSize;
			// Nothing of the card below the floor it stands on (see SpriteDraw::floorCut): the art's
			// rows under a unit's feet would hang through the ceiling of the room below.
			// (nor at or above the floor over its head, see SpriteDraw::ceilingCut)
			const double pointHeight = eyeZ + ray[2] * distance / ZScale;
			if (pointHeight < floorCut || pointHeight >= ceilingCut) return false;
		}
		return distance >= 1.0 && spriteRow >= 0.0 && spriteRow < spriteHeight;
	}

	// Use the same camera rays as the renderer, including when leaning.
	// Check the centre first and tolerate a few pixels around thin edges.
	bool underPointer(const FirstPersonView &view, const SpriteDraw &draw) const
	{
		const double depth = dot(anchor, view._forward);
		if (depth < 1.0 || view._pointerX < 0 || view._pointerY < 0) return false;
		const double anchorRise = dot(anchor, view._levelUp) / depth;
		const double focal = view.focalPixels();
		for (int dy : {0, -PointerReach, PointerReach})
		for (int dx : {0, -PointerReach, PointerReach})
		{
			const int x = view._pointerX + dx, y = view._pointerY + dy;
			if (x < 0 || x >= view.getWidth() || y < 0 || y >= view.getHeight()) continue;
			const double across = (x + 0.5 - view.axisX()) / focal;
			const double rise = (view.axisY() - y - 0.5) / focal;
			double ray[3];
			for (int a = 0; a < 3; ++a) ray[a] = view._forward[a] + across * view._right[a] + rise * view._up[a];
			double distance, row;
			if (!meet(ray, dot(ray, view._levelUp) < anchorRise, distance, row)) continue;
			const double col = draw.anchorX + (dot(ray, view._levelRight) * distance - anchorAcross) / columnSize;
			if (col >= 0 && col < draw.sprite->getWidth() && draw.sprite->getPixel((int)col, (int)row)) return true;
		}
		return false;
	}
};

/**
 * Draws a sprite standing in the world: its anchor pixel at a point in voxels, at the size the
 * isometric map draws it (a sprite pixel is 1/sqrt(2) of a voxel across and one voxel up; times
 * scale), depth-tested against what's already drawn (the ray caster's depth
 * buffer and the sprites before it), so walls and nearer things hide it. Right in front of the
 * camera it fades out, dithered, rather than filling the screen with huge pixels.
 *
 * The sprite is a card standing at the anchor, turned to face the camera. It leans back as the
 * view looks down (and forward as it looks up), so it faces the camera square on, but only up to
 * CardTiltMax degrees: looking further down, the card stays that upright, its top coming
 * towards the camera, and a soldier or a corpse seen from above stays above the floor instead
 * of lying in it (and vanishing). Looking up it leans only CardTiltUpMax degrees: a unit right
 * beside the soldier, leaning in further, lurched at the camera. Within those pitches the card
 * is square to the view, which is simply the sprite scaled at the anchor's distance.
 * A sprite of something lying on the floor (SpritePose::Lying: items, corpses, and a unit's art
 * below its feet) stands only above the anchor: its rows below the anchor, where the isometric art draws the front half of
 * the floor's diamond, lie flat on the floor in front of the anchor (sqrt(2) voxels nearer the
 * camera a row), half a voxel above it, so they show on the floor rather than under it. Seen
 * from below that floor (a soldier downstairs looking up), they aren't drawn at all: the top of
 * a floor can't be seen from under it, and on the card they hung down through the ceiling.
 * Each screen row is worked out on its own: where its ray meets the card (or the floor), which
 * sprite row that is, how far away, and so how wide the sprite's pixels are along it. With the
 * view tilted by a lean (setRoll) the rows no longer run level, and each pixel is worked out on
 * its own instead; the card stays upright in the world, so it tilts on the screen with the rest.
 * A see-through sprite (the smoke) is laid over what's there by each pixel's opacity, in the
 * see-through steps, faded rather than dithered up close, and leaves the depth as it was (it
 * hides nothing drawn after it, so it is drawn last, farthest first). Over a unit drawn this
 * frame it stays thin (see _unitVeil): what the soldier sees stays clear.
 * @param draw The sprite, where it stands and how (see SpriteDraw): the sprite (palette colours,
 *        0 transparent); its anchor (the sprite pixel standing at the point); the point, in
 *        voxels; the depth bias (how much nearer than the point the sprite counts for the depth
 *        test, so it isn't hidden by the floor it stands on); the shade; the scale (world size
 *        per sprite pixel); how tall the card's rows are (squashed to fit under a floor); the
 *        pose (standing, all of it on the card, or lying, the rows below the anchor on the
 *        floor); how opaque each pixel of a see-through one is (or null: solid); and the unit it
 *        pictures (or null).
 * @param bandTop, bandBottom Only the screen rows from bandTop up to (not including) bandBottom
 *        are drawn: a band of the view, when the drawing is shared out between threads (each
 *        pixel comes out the same as when the sprite is drawn whole).
 */
void FirstPersonView::drawSprite(const SpriteDraw &draw, int bandTop, int bandBottom)
{
	if (_gpuRecording)
	{
		gpuRecordSprite(draw); // (the card draws it: see FirstPersonViewGpuEffects.cpp)
		if (_gpuRecordOnly) return;
	}
	const Surface *sprite = draw.sprite;
	const int anchorX = draw.anchorX, anchorY = draw.anchorY, shade = draw.shade;
	const double *world = draw.world;
	const double depthBias = draw.depthBias;
	const SeeThroughSprite *seeThroughSprite = draw.seeThrough;
	// Where the anchor lands on the view, and how far away it is.
	double anchorScreenX, anchorScreenY, viewDepth;
	if (!sprite || !projectToScreen(world, anchorScreenX, anchorScreenY, viewDepth))
	{
		return;
	}
	// Right in front of the camera a sprite is a wall of huge pixels: fade it out (dithered),
	// but not a unit on the next tile (melee range), which stays solid. A see-through sprite
	// fades out instead (its opacity times this). A faint one (a silhouette) is drawn so all along.
	const float opacity = (float)std::clamp((viewDepth - 4.0) / 6.0, 0.0, 1.0) * draw.faint;
	const float seeThroughOpacity = seeThroughSprite ? seeThroughSprite->opacity * opacity : 1.0f;
	if (opacity <= 0.0f || seeThroughOpacity * SeeThroughLevels < 0.5f)
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const int spriteWidth = sprite->getWidth(), spriteHeight = sprite->getHeight();
	const double focalLength = focalPixels();
	const double viewAxisX = axisX(), viewAxisY = axisY(); // where the view axis meets the picture (its middle, but in VR)
	auto dot = [](const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };

	const SpritePlane plane(*this, draw);
	// Puts one sprite pixel on the screen, shaded, where nothing nearer is drawn already, and
	// notes its depth so that farther sprites drawn later are hidden by it. A sprite pixel covers
	// whatever shone behind it, so that no longer glows (see drawLightHalos). A unit's pixel
	// notes that it may be veiled only thinly by see-through smoke, and, near where the player
	// points, whose picture it is (a body's too, on the floor); anything else solid drawn over it
	// takes these back.
	// A see-through pixel (opacity below SeeThroughLevels) is mixed over what's there instead,
	// within what's left of a unit's allowance, and leaves the depth alone; it only stops the
	// glow behind it when it is more than half opaque. A unit's, a body's or an item's pixel
	// keeps its colours under futuristic night vision; anything else solid (smoke more than
	// half opaque) drawn over it takes that back (see _ownColours).
	const Uint8 ownColours = draw.unit || draw.body || draw.pile ? 1 : 0;
	Uint32 isoUnitKey = 0xFFFFFFFFu, isoPartKeys[4] = {};
	int isoPartShades[4] = {};
	int isoPartBox[4][4] = { { -100000, -100000, 100000, 100000 }, { -100000, -100000, 100000, 100000 }, { -100000, -100000, 100000, 100000 }, { -100000, -100000, 100000, 100000 } };
	Uint32 isoPartAboveKeys[4] = {};      // (3DIso: a part drawn again from the tile above, see below; 0: not)
	int isoPartAboveBox[4][4] = {};
	int isoPixel = -1; // (the sprite pixel being plotted, for a big unit's part: see isoParts)
	// (3DIso, a sprite on a level, every one going by depth alone (the smoke, fire, explosions, shots): not where the map
	// draws something of a level above it, see isoAboveLevel. Its depth alone let it through the floor of the room above, a
	// floor's art being pushed back so that it hides nothing on its own level: the thin smoke of a room showed on the floor
	// over it in the original art, where the map draws the floor whole; a player, GitHub issue #300. A unit or a pile goes by
	// its keys, the map's order itself.)
	const int isoLevel = !_iso || draw.unit || draw.pile ? -1 : draw.isoLevel >= 0 ? draw.isoLevel : isoLevelOf(draw.world[2]);
	// (a big unit's parts were found on its frame in the sprite buffer; drawn smooth, its pixels are that many times smaller)
	auto isoPartsPixel = [](int spriteX, int spriteY, int frameWidth) {
		if (frameWidth <= SpriteBufferSize) return spriteY * frameWidth + spriteX;
		const int factor = frameWidth / SpriteBufferSize;
		return (spriteY / factor) * SpriteBufferSize + spriteX / factor;
	};
	if (_iso && draw.unit)
	{
		const Position at = draw.unit->getPosition();
		isoUnitKey = (Uint32)((at.z * _save->getMapSizeY() + at.y) * _save->getMapSizeX() + at.x) * 16 + 10;
		for (int part = 0; part < 4; ++part)
		{
			isoPartKeys[part] = (Uint32)((at.z * _save->getMapSizeY() + at.y + (part >> 1)) * _save->getMapSizeX() + at.x + (part & 1)) * 16 + 10;
			// (each part in its own tile's shade, as the map draws it: Map::drawUnit)
			Tile *partTile = _save->getTile(Position(at.x + (part & 1), at.y + (part >> 1), at.z));
			isoPartShades[part] = partTile && partTile->isDiscovered(O_FLOOR) ? ((_isoExtras & IsoExtraSmoothLight) ? shade : std::min(15, _map->reShade(partTile))) : 16;
			if (isoPartShades[part] < 16 && !_flares.empty() && !(_isoExtras & IsoExtraSmoothLight))
			{
				const float partChest[3] = { (float)world[0], (float)world[1], (float)world[2] + 12.0f };
				isoPartShades[part] = std::clamp(isoPartShades[part] - (int)std::lround(flareLight(partChest, nullptr, false) * 8.0f), 0, 15);
			}
			// (and the box the map lets it be drawn in there, Map::drawUnit: its tile and a tile to each side, from
			// 32 pixels above it on the view level, else 16, or 8 below its top when it reaches the tile above; a walking
			// unit's boxes follow its walk: not yet here)
			if (partTile)
			{
				const int tileX = (at.x + (part & 1)) * 16 - (at.y + (part >> 1)) * 16 + (int)_isoOffset[0];
				const int tileY = (at.x + (part & 1)) * 8 + (at.y + (part >> 1)) * 8 - at.z * 24 + (int)_isoOffset[1];
				const Tile *above = _save->getAboveTile(partTile);
				const int topMargin = at.z == _isoViewLevel ? 32 : (above && above->getOverlappingUnit(_save, TUO_ALWAYS) == draw.unit) ? -8 : 16;
				const bool moving = draw.unit->getStatus() == STATUS_WALKING || draw.unit->getStatus() == STATUS_FLYING;
				// (in the view's pixels: drawn bigger, see setIsoScale)
				isoPartBox[part][0] = moving ? -100000 : (int)std::lround(isoViewX(tileX - 16));
				isoPartBox[part][1] = moving ? -100000 : (int)std::lround(isoViewY(tileY - topMargin));
				isoPartBox[part][2] = moving ? 100000 : (int)std::lround(isoViewX(tileX + 48));
				isoPartBox[part][3] = moving ? 100000 : (int)std::lround(isoViewY(tileY + 40));
				// (a unit reaching into the tile above is drawn there again, in that level's pass: "from below", from 16
				// pixels above that tile to 8 below its top, over what the level under it drew, see Map::drawUnit)
				if (!moving && topMargin == -8)
				{
					isoPartAboveKeys[part] = (Uint32)(((at.z + 1) * _save->getMapSizeY() + at.y + (part >> 1)) * _save->getMapSizeX() + at.x + (part & 1)) * 16 + 10;
					isoPartAboveBox[part][0] = isoPartBox[part][0];
					isoPartAboveBox[part][1] = (int)std::lround(isoViewY(tileY - 40));
					isoPartAboveBox[part][2] = isoPartBox[part][2];
					isoPartAboveBox[part][3] = isoPartBox[part][1];
				}
			}
		}
	}
	else if (_iso && draw.pile)
	{
		// 3DIso: an item or a body on the floor, in the map's order: after its tile's back object, before a unit standing there
		// (a unit behind it isn't drawn over it, one on its tile is; see Map::overlayKeys)
		const Position at = draw.pile->getPosition();
		isoUnitKey = (Uint32)((at.z * _save->getMapSizeY() + at.y) * _save->getMapSizeX() + at.x) * 16 + 9;
	}
	const bool ownOverNight = ownColours && _nightVision && Options::fpsNightVisionUnits;
	const Uint8 nightGroup = _nightVision ? (Uint8)((_nightVision - 1) * 16) : 0;
	auto plot = [&](int pixelX, int pixelY, Uint8 color, float depth, int pixelOpacity) {
		const int index = pixelY * width + pixelX;
		float &depthHere = _depthBuffer[index];
		if (!color) return;
		Uint32 pixelKey = isoUnitKey;
		int pixelShade = shade;
		if (_iso && draw.unit)
		{
			// 3DIso: a unit over what the map draws before it, under what it draws after (its order: see Map::overlayKeys).
			const Uint8 part = draw.isoParts && isoPixel >= 0 && isoPixel < (int)draw.isoParts->size() ? (*draw.isoParts)[isoPixel] : 255;
			if (part < 4) { pixelKey = isoPartKeys[part]; pixelShade = isoPartShades[part]; }
			const int partIndex = part < 4 ? part : 0;
			const int *box = isoPartBox[partIndex];
			if (pixelX < box[0] || pixelY < box[1] || pixelX >= box[2] || pixelY >= box[3])
			{
				const int *above = isoPartAboveBox[partIndex];
				if (!isoPartAboveKeys[partIndex] || pixelX < above[0] || pixelY < above[1] || pixelX >= above[2] || pixelY >= above[3]) return;
				pixelKey = isoPartAboveKeys[partIndex];
			}
			if (pixelKey < _isoKeys[index] && !isoFlatFloorUnderUnit(_isoKeys[index], pixelKey)) return;
		}
		else if (depth >= depthHere) return;
		if (isoLevel >= 0 && isoAboveLevel(index, isoLevel)) return;
		// Smoke builds up on a pixel to its cap and no further (settings "Smoke opacity" and
		// "Night smoke opacity", a maximum); smoke with a cap is laid over what's there even where
		// it is opaque (the settings at 100), so a unit the soldier sees stays clear under it.
		const int smokeCap = seeThroughSprite ? seeThroughSprite->capLevels : 0;
		if (pixelOpacity < SeeThroughLevels || smokeCap > 0)
		{
			Uint8 &veilLeft = _unitVeil[index];
			pixelOpacity = std::min(pixelOpacity, (int)veilLeft);
			if (smokeCap > 0) pixelOpacity = std::min(pixelOpacity, smokeCap - (int)_smokeVeil[index]);
			if (pixelOpacity <= 0) return;
			if (veilLeft != 255) veilLeft -= pixelOpacity;
			// How much of what's there this layer takes: of what the smoke before it left showing, so
			// that layers add up to exactly what they veil together (at the cap, the setting's share;
			// with the setting at 100, nothing shows through).
			int mixLevel = pixelOpacity;
			if (smokeCap > 0)
			{
				const int showing = SeeThroughLevels - (int)_smokeVeil[index];
				mixLevel = (pixelOpacity * SeeThroughLevels + showing / 2) / showing;
				_smokeVeil[index] += (Uint8)pixelOpacity;
			}
			Uint8 *pixel = getRaw(pixelX, pixelY);
			// A faint picture that keeps its colours under futuristic night vision (a body or a pile
			// pointed past, setting "See-through corpses"; a player, GitHub issue #136: it went green
			// with the world): mixed over the world in the night vision's colours, and left alone by
			// the wash after (see washBands).
			if (ownOverNight && !_ownColours[index] && *pixel) *pixel = nightGroup | (*pixel & 15);
			const Uint8 over = shadeColor(color, shade);
			if (_nightVision && smokeCap > 0 && !_ownColours[index])
			{
				// (Smoke through the goggles, see SmokeNightBrightest: they show a colour by its shade alone, so the smoke's
				// shade, no brighter than that, is mixed with the shade of what is behind it, by the numbers: the mixing
				// table gives the nearest colour of any group, whose shade says nothing of how bright it is. Colour 0, 3DIso's
				// black round the map, is behind as the darkest shade: by the table smoke over it glowed bright green, GitHub
				// issue #301.)
				const int smoke = std::clamp((int)(over & 15), SmokeNightBrightest, SmokeNightDarkest), behind = *pixel ? *pixel & 15 : 15;
				*pixel = nightGroup | (Uint8)((behind * (SeeThroughLevels - mixLevel) + smoke * mixLevel + SeeThroughLevels / 2) / SeeThroughLevels);
			}
			else
			{
				*pixel = seeThrough(mixLevel, over, *pixel);
			}
			if (pixelOpacity > SeeThroughLevels / 2)
			{
				_glowMask[index] = 0;
				_ownColours[index] = ownColours;
			}
			else if (ownOverNight) _ownColours[index] = 1;
			return;
		}
		if (opacity < 1.0f && dither(pixelX, pixelY) >= opacity) return;
		*getRaw(pixelX, pixelY) = shadeColor(color, pixelShade);
		depthHere = depth;
		if (_iso && pixelKey != 0xFFFFFFFFu && index < (int)_isoKeys.size()) _isoKeys[index] = pixelKey; // (3DIso: a unit or an item, in its tile's order; nothing else takes a place in it)
		_glowMask[index] = 0;
		_unitVeil[index] = draw.unit ? UnitVeilMax : 255;
		_ownColours[index] = ownColours;
		const int patchX = pixelX - _pointerX + PointerReach, patchY = pixelY - _pointerY + PointerReach;
		if (patchX >= 0 && patchY >= 0 && patchX <= 2 * PointerReach && patchY <= 2 * PointerReach)
		{
			_pointerUnits[patchY][patchX] = draw.unit;
			_pointerBodies[patchY][patchX] = draw.body;
		}
	};
	const SDL_Surface *spriteSurface = const_cast<Surface*>(sprite)->getSurface(); // read only
	auto spritePixel = [&](int spriteX, int spriteY) { return ((const Uint8 *)spriteSurface->pixels)[spriteY * spriteSurface->pitch + spriteX]; };
	// How opaque a sprite pixel is, in see-through steps (SeeThroughLevels for a solid sprite).
	auto pixelOpacityAt = [&](int spriteX, int spriteY) {
		return !seeThroughSprite ? SeeThroughLevels : seeThroughSprite->opacityMap ? (int)(seeThroughSprite->opacityMap[spriteY * spriteWidth + spriteX] * seeThroughOpacity + 0.5f)
			: (int)(SeeThroughLevels * seeThroughOpacity + 0.5f);
	};

	// The view tilted by a lean (see setRoll): the screen's rows no longer run level across the
	// card, so each pixel is worked out on its own, the same way: its ray, where that meets the
	// sprite, and the sprite's column from how far across (level, square to the view) it does.
	if (_roll != 0.0)
	{
		// The pixels to look at: the box round the sprite's corners on the screen, the card's
		// and, for a lying sprite, the floor's in front of the anchor (all of the view if one is
		// behind the camera; the rays find what is really there).
		int left = width, right = 0, top = height, bottom = 0;
		auto addCorners = [&](const double middle[3]) {
			for (const double across : { -anchorX * plane.columnSize, (spriteWidth - anchorX) * plane.columnSize })
			{
				const double corner[3] = { middle[0] + _levelRight[0] * across, middle[1] + _levelRight[1] * across, middle[2] + _levelRight[2] * across };
				const double depth = dot(corner, _forward);
				if (depth <= 1.0)
				{
					left = top = 0; right = width; bottom = height;
					continue;
				}
				const double screenX = viewAxisX + dot(corner, _right) * focalLength / depth, screenY = viewAxisY - dot(corner, _up) * focalLength / depth;
				left = std::min(left, (int)std::floor(screenX)); right = std::max(right, (int)std::ceil(screenX));
				top = std::min(top, (int)std::floor(screenY)); bottom = std::max(bottom, (int)std::ceil(screenY));
			}
		};
		double topMiddle[3], bottomMiddle[3];
		for (int axis = 0; axis < 3; ++axis)
		{
			topMiddle[axis] = plane.anchor[axis] + plane.cardUp[axis] * anchorY * plane.rowSize;
			bottomMiddle[axis] = plane.anchor[axis] - plane.cardUp[axis] * (spriteHeight - anchorY) * plane.rowSize;
		}
		addCorners(topMiddle);
		if (plane.lying)
		{
			const double farFloor[3] = { plane.anchor[0], plane.anchor[1], plane.floorHeight };
			const double nearFloor[3] = { plane.anchor[0] - plane.level[0] * plane.floorReach,
				plane.anchor[1] - plane.level[1] * plane.floorReach, plane.floorHeight + plane.floorSlope * (spriteHeight - anchorY) * plane.lyingRowSize };
			addCorners(plane.anchor);
			addCorners(farFloor);
			addCorners(nearFloor);
		}
		else
		{
			addCorners(bottomMiddle);
		}
		left = std::max(0, left); top = std::max(std::max(0, bandTop), top); right = std::min(width, right); bottom = std::min(std::min(height, bandBottom), bottom);
		// How far up the anchor is on the image plane without the tilt: rays below that pass
		// below the anchor.
		const double anchorRise = dot(plane.anchor, _levelUp) / dot(plane.anchor, _forward);
		for (int pixelY = top; pixelY < bottom; ++pixelY)
		{
			const double rise = (viewAxisY - (pixelY + 0.5)) / focalLength;
			for (int pixelX = left; pixelX < right; ++pixelX)
			{
				const double across = (pixelX + 0.5 - viewAxisX) / focalLength;
				const double ray[3] = { _forward[0] + across * _right[0] + rise * _up[0], _forward[1] + across * _right[1] + rise * _up[1],
					_forward[2] + across * _right[2] + rise * _up[2] };
				double distance, spriteRow;
				if (!plane.meet(ray, dot(ray, _levelUp) < anchorRise, distance, spriteRow)) continue;
				const int spriteX = (int)std::floor(anchorX + (dot(ray, _levelRight) * distance - plane.anchorAcross) / plane.columnSize);
				if (spriteX < 0 || spriteX >= spriteWidth) continue;
				const int spriteY = (int)std::floor(spriteRow);
				isoPixel = isoPartsPixel(spriteX, spriteY, spriteWidth);
				plot(pixelX, pixelY, spritePixel(spriteX, spriteY), (float)std::max(1.0, distance - depthBias), pixelOpacityAt(spriteX, spriteY));
			}
		}
		return;
	}

	// The screen rows it may cover: from its top row's down to its bottom row's (an end behind
	// the camera reaches to the view's edge).
	auto screenRowOf = [&](const double point[3], double behindCamera) {
		const double depth = dot(point, _forward);
		return depth > 1.0 ? viewAxisY - dot(point, _up) * focalLength / depth : behindCamera;
	};
	double topPoint[3], bottomPoint[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		topPoint[axis] = plane.anchor[axis] + plane.cardUp[axis] * anchorY * plane.rowSize;
		bottomPoint[axis] = plane.lying ? (axis < 2 ? plane.anchor[axis] - plane.level[axis] * plane.floorReach : plane.floorHeight)
			: plane.anchor[axis] - plane.cardUp[axis] * (spriteHeight - anchorY) * plane.rowSize;
	}
	// (Seen from below a lying sprite's floor, the floor in front of the anchor shows above the
	// anchor: the card's rows still reach down to the anchor.)
	double bottomRow = screenRowOf(bottomPoint, height);
	if (plane.lying)
	{
		bottomRow = std::max(bottomRow, anchorScreenY + 1.0);
	}
	const int top = std::max(std::max(0, bandTop), (int)std::floor(screenRowOf(topPoint, 0.0)));
	const int bottom = std::min(std::min(height, bandBottom), (int)std::ceil(bottomRow));

	// The coloured part of a sprite row, from its first coloured pixel up to (not including) the
	// one after its last: most of a unit's frame is transparent round the unit, and up close
	// each of its pixels covers many on the screen. Found the first time a row is needed;
	// the screen rows showing the same sprite row share it.
	int spanRow = -1, spanFirst = 0, spanEnd = 0;
	auto findSpan = [&](int spriteY) {
		spanRow = spriteY;
		// Smoke frames already know their opaque runs. Reuse the outer
		// endpoints instead of scanning the same transparent margin per puff.
		if (seeThroughSprite && seeThroughSprite->rowRuns)
		{
			const int first = seeThroughSprite->rowRunStart[spriteY], end = seeThroughSprite->rowRunStart[spriteY + 1];
			spanFirst = first < end ? seeThroughSprite->rowRuns[first].first : 0;
			spanEnd = first < end ? seeThroughSprite->rowRuns[end - 1].second : 0;
			return;
		}
		const Uint8 *row = (const Uint8 *)spriteSurface->pixels + spriteY * spriteSurface->pitch;
		spanFirst = 0;
		spanEnd = spriteWidth;
		while (spanFirst < spanEnd && !row[spanFirst]) ++spanFirst;
		while (spanEnd > spanFirst && !row[spanEnd - 1]) --spanEnd;
	};

	// Row by row: the ray through the middle of the row, where it meets the sprite, and along
	// the row, at that distance, where the anchor's column is and how wide a sprite pixel is
	// (the card and the floor both run square across the view).
	for (int pixelY = top; pixelY < bottom; ++pixelY)
	{
		const double rise = (viewAxisY - (pixelY + 0.5)) / focalLength;
		const double ray[3] = { _forward[0] + rise * _up[0], _forward[1] + rise * _up[1], _forward[2] + rise * _up[2] };
		double distance, spriteRow;
		if (!plane.meet(ray, pixelY + 0.5 > anchorScreenY, distance, spriteRow)) continue;
		const int spriteY = (int)std::floor(spriteRow);
		if (spriteY != spanRow) findSpan(spriteY);
		if (spanFirst >= spanEnd) continue; // nothing coloured in this row
		// The screen pixels the sprite's row covers, cut down to its span's (a pixel more on each
		// side: each pixel's own column is worked out below, and anything outside the span is
		// transparent anyway, so the edges never depend on rounding).
		const double pixelsPerColumn = focalLength / distance * plane.columnSize;
		const double rowAnchorX = viewAxisX + plane.anchorAcross * focalLength / distance;
		const int left = std::max(std::max(0, (int)std::floor(rowAnchorX - anchorX * pixelsPerColumn)),
			(int)std::floor(rowAnchorX + (spanFirst - anchorX) * pixelsPerColumn) - 1);
		const int right = std::min(std::min(width, (int)std::ceil(rowAnchorX + (spriteWidth - anchorX) * pixelsPerColumn)),
			(int)std::ceil(rowAnchorX + (spanEnd - anchorX) * pixelsPerColumn) + 1);
		const float rowDepth = (float)std::max(1.0, distance - depthBias);
		// The row's screen pixels from `from` up to `to` that show its sprite columns from firstColumn up
		// to endColumn. A block of the view where everything drawn is nearer than the row (see
		// cullSmokeDraws) is passed over whole: every pixel of it would fail the depth test.
		const float *rowBlocks = seeThroughSprite && seeThroughSprite->depthBlocks ? seeThroughSprite->depthBlocks + (pixelY / SmokeCullBlock) * seeThroughSprite->depthBlockColumns : nullptr;
		// (Smoke where the pixel has its fill of it already adds nothing: passed over before anything is worked out.)
		const int smokeFill = seeThroughSprite ? seeThroughSprite->capLevels : 0;
		const Uint8 *smokeRow = &_smokeVeil[(size_t)pixelY * width];
		auto drawColumns = [&](int from, int to, int firstColumn, int endColumn)
		{
			for (int pixelX = from; pixelX < to; ++pixelX)
			{
				if (smokeFill > 0 && smokeRow[pixelX] >= smokeFill) continue;
				if (rowBlocks && rowBlocks[pixelX / SmokeCullBlock] <= rowDepth)
				{
					pixelX = pixelX / SmokeCullBlock * SmokeCullBlock + SmokeCullBlock - 1;
					continue;
				}
				// (Its column: the floor of where the pixel's middle falls, which once it's past the first
				// column, never below 0, is the whole part: no floor to call for each pixel.)
				const double column = anchorX + (pixelX + 0.5 - rowAnchorX) / pixelsPerColumn;
				if (column < firstColumn) continue;
				const int spriteX = (int)column;
				if (spriteX >= endColumn) continue;
				isoPixel = isoPartsPixel(spriteX, spriteY, spriteWidth);
				plot(pixelX, pixelY, spritePixel(spriteX, spriteY), rowDepth, pixelOpacityAt(spriteX, spriteY));
			}
		};
		// A sprite with its rows' runs of coloured pixels noted (see-through smoke: the original's dots
		// leave most of a frame empty) only along those runs (a little more each side, each pixel's own
		// column still worked out as above, so the gaps, which draw nothing, are all that's left out).
		if (seeThroughSprite && seeThroughSprite->rowRuns)
		{
			for (int run = seeThroughSprite->rowRunStart[spriteY]; run < seeThroughSprite->rowRunStart[spriteY + 1]; ++run)
			{
				const int firstColumn = seeThroughSprite->rowRuns[run].first, endColumn = seeThroughSprite->rowRuns[run].second;
				drawColumns(std::max(left, (int)(rowAnchorX + (firstColumn - anchorX) * pixelsPerColumn) - 2),
					std::min(right, (int)(rowAnchorX + (endColumn - anchorX) * pixelsPerColumn) + 2), firstColumn, endColumn); // (two more pixels each side: no floor or ceiling to call)
			}
		}
		else
		{
			drawColumns(left, right, 0, spriteWidth);
		}
	}
}

/**
 * Draws a sprite standing in the world (see drawSprite above), given piece by piece: something
 * that isn't a unit, all of it.
 */
void FirstPersonView::drawSprite(const Surface *sprite, int anchorX, int anchorY, const double world[3], double depthBias, int shade,
	double scale, SpritePose pose, const SeeThroughSprite *seeThroughSprite)
{
	SpriteDraw draw;
	draw.sprite = sprite;
	draw.anchorX = anchorX;
	draw.anchorY = anchorY;
	std::copy(world, world + 3, draw.world);
	draw.depthBias = depthBias;
	draw.shade = shade;
	draw.scale = scale;
	draw.pose = pose;
	draw.seeThrough = seeThroughSprite;
	drawSprite(draw);
}

/**
 * Draws the recorded steps (see DrawStep) on all the view's threads, each a band of rows at a
 * time (see drawListBands), and empties the list.
 */
void FirstPersonView::replayDrawList()
{
	finishVoxelJobs(); // (the bodies the CPU draws, worked out on all the view's threads)
	if (_gpuRecording)
	{
		// (Recorded for the card, in order: the funnels write each step down. Its check has the CPU draw them too, below.)
		const bool recordOnly = _gpuRecordOnly;
		_gpuRecordOnly = true;
		for (const DrawStep &step : _drawList)
		{
			switch (step.kind)
			{
			case DrawStep::Sprite:
				drawSprite(step.sprite);
				break;
			case DrawStep::GroundShade:
				drawGroundShade(step.centre, step.radius, step.steps, step.density, false, 0, 1 << 30, step.away, step.length, 0, step.widening);
				break;
			case DrawStep::Line:
				drawLine3D(step.from, step.to, step.color, step.thickness, step.opacity, 0.0f, 0, 1 << 30, step.glows, false, true, step.lineIsoLevel);
				break;
			case DrawStep::VoxelUnit:
				gpuRecordBody(step);
				break;
			}
		}
		_gpuRecordOnly = recordOnly;
		if (!recordOnly && !_drawList.empty())
		{
			_gpuRecording = false;
			runOnAllThreads(&FirstPersonView::drawListBands);
			_gpuRecording = true;
		}
	}
	else if (!_drawList.empty())
	{
		runOnAllThreads(&FirstPersonView::drawListBands);
	}
	_drawList.clear();
	_voxelSplats.clear();
	_voxelJobs.clear();
}

/**
 * The recorded steps over bands of the view's rows, taken one at a time from the shared counter
 * until none are left: a job for all the view's threads (see runOnAllThreads). Each band gets
 * every step in the order recorded, so every pixel comes out just as if one thread drew them
 * all, one after another.
 */
void FirstPersonView::drawListBands()
{
	const int bandCount = (getHeight() + BandRows - 1) / BandRows;
	for (int band = _rayWorkers.nextPiece++; band < bandCount; band = _rayWorkers.nextPiece++)
	{
		const int bandTop = band * BandRows, bandBottom = bandTop + BandRows;
		for (const DrawStep &step : _drawList)
		{
			switch (step.kind)
			{
			case DrawStep::Sprite:
				drawSprite(step.sprite, bandTop, bandBottom);
				break;
			case DrawStep::GroundShade:
				drawGroundShade(step.centre, step.radius, step.steps, step.density, false, bandTop, bandBottom, step.away, step.length, 0, step.widening);
				break;
			case DrawStep::Line:
				drawLine3D(step.from, step.to, step.color, step.thickness, step.opacity, 0.0f, bandTop, bandBottom, step.glows, false, true, step.lineIsoLevel);
				break;
			case DrawStep::VoxelUnit:
				drawVoxelUnit(step, bandTop, bandBottom);
				break;
			}
		}
	}
}

/**
 * Records a unit drawn as its voxel body (setting "Voxel units", see VoxelUnits): each of its surface voxels a little
 * square facing the camera, a little bigger than the voxel at its distance (no gaps between them), the body turned to
 * the unit's facing (and swung to the walk's phase), each voxel coloured by the frame of the direction its sprite
 * would show here and shaded by the light on the unit; projected here, once, sorted by screen row for the bands. Up
 * close it fades out as a sprite does (dithered, see drawSprite).
 * @param body The body.
 * @param walkPhase The walk's phase (0-7), or -1: as it was made.
 * @param facing The unit's direction (0 north, clockwise).
 * @param direction The frame that colours it (the direction its sprite would be drawn in here).
 * @param level Coloured by the frames as pictures taken at its height (else along the isometric slant).
 * @param feet The middle of its feet, in voxels.
 * @param floorCut Nothing of it below this height (the floor it stands on, see SpriteDraw::floorCut).
 * @param shade The shade of the light on it.
 * @param scale Its size (the setting "Unit size").
 * @param unit The unit (the pointer finds it in its pixels), or null for a body lying in a pile.
 * @param fall How far it has gone down: 0 standing, 1 down, in the shapes its death frames and its corpse's picture
 *        give (see VoxelUnitModel::falls).
 * @param items With the items in its hands (a body lying in a pile has dropped them: they're in the pile).
 * @param lyingBody The unconscious unit lying in the pile it pictures, if any (the pointer finds it: a medi-kit's patient).
 * @param pile The floor tile whose pile it pictures, if any (the pointer finds it).
 * @param faint How much of it shows (1 all; a pile made faint to see past it, setting "See-through corpses": dithered).
 */
/**
 * A unit's voxel body's colours as its mod recolours its sprite at this frame of the battle's animation: the big mods'
 * energy shields flash a shielded unit's sprite (XPiratez, The X-Com Files: blue, 4 frames in every 32), a hit makes it
 * blink. A body is made once, from the sprite at rest (see VoxelUnits::restFrame), and showed none of it (a player,
 * GitHub issue #214: "shield flicker ... doesn't properly engage on voxel models"). So each frame of the animation the
 * unit's script is asked what it makes of every colour now and what it made of it when the body was made; where the
 * two differ, the body's cubes are drawn in the colours of now.
 * @param unit The unit.
 * @return For each of the body's palette colours the colour to draw, or null: as they are.
 */
const Uint8 *FirstPersonView::bodyRecolour(const BattleUnit *unit)
{
	if (!unit || !_voxelUnits) return nullptr;
	UnitRecolour &known = _unitRecolours[unit];
	const int frame = _save->getAnimFrame();
	if (known.frame != frame)
	{
		known.frame = frame;
		known.changes = false;
		Uint8 now[256], made[256];
		if (VoxelUnits::recolourTable(unit, _save, frame, now) && VoxelUnits::recolourTable(unit, _save, _voxelUnits->restFrame(unit, _save), made))
		{
			// (a colour of the body is what the script made of some colour of the sprite then: the same colour, where it
			// left that alone)
			Uint8 from[256];
			for (int colour = 0; colour < 256; ++colour) from[colour] = (Uint8)colour;
			for (int colour = 255; colour > 0; --colour) if (made[made[colour]] != made[colour]) from[made[colour]] = (Uint8)colour;
			known.hash = 1469598103934665603ull;
			for (int colour = 0; colour < 256; ++colour)
			{
				known.table[colour] = made[from[colour]] == colour ? now[from[colour]] : (Uint8)colour;
				known.changes = known.changes || known.table[colour] != colour;
				known.hash = (known.hash ^ known.table[colour]) * 1099511628211ull;
			}
		}
	}
	return known.changes ? known.table : nullptr;
}

void FirstPersonView::recordVoxelUnit(const VoxelUnitModel &body, int walkPhase, int facing, int direction, bool level, const double feet[3], double floorCut,
	int shade, double scale, BattleUnit *unit, double fall, bool items, BattleUnit *lyingBody, const Tile *pile, double faint, double ceilingCut, bool charred)
{
	double anchorX, anchorY, anchorDepth;
	if (!projectToScreen(feet, anchorX, anchorY, anchorDepth)) return;
	const float opacity = (float)(std::clamp((anchorDepth - 4.0) / 6.0, 0.0, 1.0) * faint);
	if (opacity <= 0.0f) return;
	// (going down or lying: the fall's shape for how far it has come, a body of its own, see VoxelUnitModel::falls)
	// (or, standing: its shape at this frame of its sprite's own animation, a body of its own too: see VoxelUnitModel::frames)
	if (body.swarm) facing = 0; // Keep each insect in place as the unit turns (see hitBody).
	const VoxelUnitModel::FallShape *fallen = fall > 0.0 ? body.fallAt(fall) : body.frameAt(_save->getAnimFrame(), unit ? unit->getId() : 0);
	// (a standing unit's body in the colours its mod's script gives its sprite now: a shield's flash, see bodyRecolour;
	// not what it holds, nor a body going down or lying)
	const Uint8 *recolour = charred ? _colors.charTint : !lyingBody && !pile && fall <= 0.0 ? bodyRecolour(unit) : nullptr;
	const bool walking = !fallen && walkPhase >= 0 && walkPhase < 8;
	const std::vector<float> &right = fallen ? fallen->right : body.right;
	const std::vector<float> &ahead = fallen ? fallen->ahead : walking ? body.aheadAt(walkPhase) : body.ahead;
	const std::vector<float> &up = fallen ? fallen->up : walking ? body.upAt(walkPhase) : body.up;
	// The unit's right and ahead on the map: east and north turned by its facing.
	const double angle = facing * Pi / 4.0, cosine = std::cos(angle), sine = std::sin(angle);
	const double focalLength = focalPixels();
	const double bodyUnit = body.unit; // (voxels to one of the body's own measures: half for a fine body)
	// Each voxel is a little cube, the cell of the body's grid it fills: side by side they leave no gap from any side.
	// On the screen a cube is the six-sided outline of its three half edges (to the body's right, ahead and up) thrown
	// from its middle; those are taken once here, at the feet's depth, and shrink with each voxel's own depth. (A body
	// walking has its voxels moved off the grid, a little apart where a limb swings: their cubes are a little bigger.)
	const double halfEdge = 0.5 * VoxelCubeEdge * scale * bodyUnit * (walking ? 1.15 : 1.0);
	const double probe = 8.0; // (voxels each way from the feet: far enough to measure, near enough to stay in front of the eye)
	const double axes[3][3] = { { cosine, sine, 0.0 }, { sine, -cosine, 0.0 }, { 0.0, 0.0, 1.0 } };
	double edges[3][2], lean[3] = {}; // (lean: how much deeper each half edge goes; a cube off the view's middle shows it)
	bool cubes = true;
	for (int axis = 0; axis < 3 && cubes; ++axis)
	{
		const double far[3] = { feet[0] + axes[axis][0] * probe, feet[1] + axes[axis][1] * probe, feet[2] + axes[axis][2] * probe };
		const double near[3] = { feet[0] - axes[axis][0] * probe, feet[1] - axes[axis][1] * probe, feet[2] - axes[axis][2] * probe };
		double farX, farY, farDepth, nearX, nearY, nearDepth;
		cubes = projectToScreen(far, farX, farY, farDepth) && projectToScreen(near, nearX, nearY, nearDepth) && farDepth > 1.0 && nearDepth > 1.0;
		if (!cubes) break;
		// (each end's offset from the feet as it would be at the feet's depth: the perspective's part taken out)
		const double toFarX = (farX - anchorX) * farDepth / anchorDepth, toFarY = (farY - anchorY) * farDepth / anchorDepth;
		const double toNearX = (nearX - anchorX) * nearDepth / anchorDepth, toNearY = (nearY - anchorY) * nearDepth / anchorDepth;
		lean[axis] = (farDepth - nearDepth) / (2.0 * probe) * halfEdge;
		// (as seen straight ahead, at a depth of one: the feet's place off the view's middle taken out)
		edges[axis][0] = (toFarX - toNearX) / (2.0 * probe) * halfEdge * anchorDepth + (anchorX - axisX()) * lean[axis];
		edges[axis][1] = (toFarY - toNearY) / (2.0 * probe) * halfEdge * anchorDepth + (anchorY - axisY()) * lean[axis];
	}
	if (!cubes)
	{
		// (too near to measure: squares facing the view, as wide as a cube seen corner on)
		const double square = halfEdge * 1.5 * focalLength;
		edges[0][0] = square; edges[0][1] = 0.0; edges[1][0] = 0.0; edges[1][1] = square; edges[2][0] = edges[2][1] = 0.0;
		lean[0] = lean[1] = lean[2] = 0.0;
	}
	const double middleX = axisX(), middleY = axisY();
	const size_t voxels = right.size();
	// On the card (setting "Renderer": GPU) the card draws the cubes itself, from the body's own arrays (see
	// gpuRecordBody): nothing is worked out for each of them here, unless its check has the CPU draw them too.
	const bool onCard = _gpuRecording;
	// Far away a cube is smaller than a pixel, and its neighbours fall on the same pixels: the body is drawn coarser
	// there, a cube for each block of 2 or 4 cells each way (see VoxelUnitModel::Coarse), that many times as big. The
	// processor then works out a quarter or a sixteenth of the cubes for the same picture, a pixel here and there apart
	// (a player, GitHub issue #182: "I lose 15 fps using voxel models on cpu").
	int stride = 1;
	const VoxelUnitModel::Coarse *coarse = nullptr;
	if (cubes && !onCard)
	{
		const double half = 0.5 * (std::abs(edges[0][0]) + std::abs(edges[1][0]) + std::abs(edges[2][0]) + std::abs(edges[0][1]) + std::abs(edges[1][1]) + std::abs(edges[2][1])) / anchorDepth;
		stride = half < VoxelCoarseHalf / 2.0 ? 4 : half < VoxelCoarseHalf ? 2 : 1;
		if (stride > 1 && (fallen || body.right.size() == voxels))
		{
			VoxelUnitModel::Coarse &made = fallen ? fallen->coarse[stride / 4] : body.coarse[stride / 4];
			if (!made.made)
			{
				// (the blocks of the shape as it stands: the walk moves the same cubes)
				const std::vector<float> &r = fallen ? fallen->right : body.right, &a = fallen ? fallen->ahead : body.ahead, &u = fallen ? fallen->up : body.up;
				const float block = (float)VoxelCubeEdge * stride;
				std::unordered_set<Uint64> taken;
				for (size_t k = 0; k < r.size(); ++k)
				{
					if (!fallen && k < body.part.size() && body.part[k] == VoxelUnitModel::Item) continue; // (what it holds is drawn whole: thin, a block would fatten it)
					const float at[3] = { std::floor(r[k] / block), std::floor(a[k] / block), std::floor(u[k] / block) };
					const Uint64 key = ((Uint64)(Sint64)(at[0] + 4096.0f) << 42) | ((Uint64)(Sint64)(at[1] + 4096.0f) << 21) | (Uint64)(Sint64)(at[2] + 4096.0f);
					if (!taken.insert(key).second) continue;
					made.voxel.push_back((Uint32)k);
					const float from[3] = { r[k], a[k], u[k] };
					for (int axis = 0; axis < 3; ++axis) made.shift.push_back((at[axis] + 0.5f) * block - from[axis]);
				}
				made.made = true;
			}
			coarse = &made;
		}
		else
		{
			stride = 1;
		}
	}
	DrawStep step;
	step.kind = DrawStep::VoxelUnit;
	step.sprite.unit = unit;
	step.sprite.body = lyingBody;
	step.sprite.pile = pile;
	step.voxelFirst = _voxelSplats.size();
	step.voxelOpacity = opacity;
	if (onCard)
	{
		step.bodyRight = right.data(); step.bodyAhead = ahead.data(); step.bodyUp = up.data();
		// (a body is one colour a cube from every side, see VoxelBodies::makeModel: its first painting's is sent, once)
		step.bodyColours = fallen ? fallen->colour.data() : body.colours.data();
		step.bodyColourStep = fallen ? 1 : body.colourStep;
		if (recolour)
		{
			// (its cubes' colours through the table, kept by the table: a flash comes round again, and the card finds
			// the body it was sent before, see FirstPersonGpu::drawBodies)
			std::vector<Uint8> &again = _bodiesRecoloured[{ step.bodyColours, charred ? (_colors.paletteHash ^ 0x6368617272656400ull) : _unitRecolours[unit].hash }];
			if (again.size() != voxels)
			{
				again.resize(voxels);
				for (size_t k = 0; k < voxels; ++k)
				{
					const Uint8 colour = step.bodyColours[k * step.bodyColourStep];
					again[k] = !fallen && body.part[k] == VoxelUnitModel::Item ? colour : recolour[colour];
				}
			}
			step.bodyColours = again.data();
			step.bodyColourStep = 1;
		}
		step.bodyParts = fallen ? nullptr : body.part.data();
		step.bodyCount = voxels;
		std::copy(feet, feet + 3, step.bodyFeet);
		step.bodyCosine = cosine; step.bodySine = sine;
		step.bodyMeasure = scale * bodyUnit;
		step.bodyFloorCut = floorCut;
		step.bodyCeilingCut = ceilingCut;
		step.bodyItems = items;
		step.bodyShade = shade;
	}
	// Each cube's place on the screen: the feet's in the camera's frame (ahead, to the right, up) and the body's three
	// axes there, so a cube is three multiplications each way and one division (projectToScreen worked each out from
	// the world's point: half the time a body took).
	const double measure = scale * bodyUnit;
	float base[3] = {}, toCamera[3][3] = {};
	{
		const double *frame[3] = { _forward, _right, _up };
		const double relative[3] = { feet[0] - _eye[0], feet[1] - _eye[1], (feet[2] - _eye[2]) * ZScale };
		const double bodyAxes[3][3] = { { cosine * measure, sine * measure, 0.0 }, { sine * measure, -cosine * measure, 0.0 }, { 0.0, 0.0, measure * ZScale } };
		for (int way = 0; way < 3; ++way)
		{
			base[way] = (float)(relative[0] * frame[way][0] + relative[1] * frame[way][1] + relative[2] * frame[way][2]);
			for (int axis = 0; axis < 3; ++axis)
				toCamera[axis][way] = (float)(bodyAxes[axis][0] * frame[way][0] + bodyAxes[axis][1] * frame[way][1] + bodyAxes[axis][2] * frame[way][2]);
		}
	}
	const float focal = (float)focalLength, axisAcross = (float)middleX, axisDown = (float)middleY;
	const float cutBelow = (float)((floorCut - feet[2]) / measure); // (in the body's own measure, up from its feet)
	const float cutAbove = (float)std::min(1e9, (ceilingCut - feet[2]) / measure); // (the floor over its head, see ceilingAbove)
	float edgesNow[3][2], leanNow[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		edges[axis][0] *= stride; edges[axis][1] *= stride; lean[axis] *= stride;
		edgesNow[axis][0] = (float)edges[axis][0]; edgesNow[axis][1] = (float)edges[axis][1]; leanNow[axis] = (float)lean[axis];
	}
	// A cube that turns none of its bare faces to the eye is behind the body's near side: left out. Half a body's cubes
	// are, and they were projected, sorted and tested against the depths for nothing: most of what a body cost the
	// processor. (Standing or lying on its grid, drawn whole: the walk moves the cubes off the grid, a little apart.)
	const std::vector<Uint8> *bare = nullptr;
	float eyeAt[3] = {};
	// Insects turn independently off that grid. A neighbouring cell may
	// only cover part of a wing, so never discard a face on that basis.
	if (!onCard && !coarse && !walking && !body.swarm && cubes)
	{
		std::vector<Uint8> &faces = fallen ? fallen->bare : body.bare;
		if (faces.size() != voxels)
		{
			const float cell = (float)VoxelCubeEdge;
			auto keyOf = [cell](float r, float a, float u) {
				return ((Uint64)(Sint64)(std::floor(r / cell) + 4096.0f) << 42) | ((Uint64)(Sint64)(std::floor(a / cell) + 4096.0f) << 21) | (Uint64)(Sint64)(std::floor(u / cell) + 4096.0f);
			};
			std::unordered_set<Uint64> filled;
			for (size_t k = 0; k < voxels; ++k) filled.insert(keyOf(right[k], ahead[k], up[k]));
			faces.assign(voxels, 0x3F);
			static const float Beside[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
			for (size_t k = 0; k < voxels; ++k)
			{
				if (!fallen && k < body.part.size() && body.part[k] == VoxelUnitModel::Item) continue; // (off the grid: never left out)
				Uint8 found = 0;
				for (int face = 0; face < 6; ++face)
					if (!filled.count(keyOf(right[k] + Beside[face][0] * cell, ahead[k] + Beside[face][1] * cell, up[k] + Beside[face][2] * cell))) found |= (Uint8)(1 << face);
				faces[k] = found ? found : 0x3F; // (a cube with none bare is skin by another rule: kept)
			}
		}
		bare = &faces;
		const double toEye[3] = { _eye[0] - feet[0], _eye[1] - feet[1], _eye[2] - feet[2] };
		eyeAt[0] = (float)((toEye[0] * cosine + toEye[1] * sine) / measure);
		eyeAt[1] = (float)((toEye[0] * sine - toEye[1] * cosine) / measure);
		eyeAt[2] = (float)(toEye[2] / measure);
	}
	// The cubes themselves (see voxelJobSplats): drawn by the CPU, worked out later with every other body of the frame on
	// all the view's threads (see finishVoxelJobs: a squad's bodies were most of what 3DIso's frame took the processor
	// after the rays); for the card's check, here and now.
	VoxelJob job;
	job.body = &body;
	job.fallen = fallen;
	job.coarse = coarse;
	job.bare = bare;
	job.right = &right;
	job.ahead = &ahead;
	job.up = &up;
	job.recolour = recolour;
	job.voxels = voxels;
	job.drawn = coarse ? coarse->voxel.size() : voxels;
	job.direction = direction;
	job.shade = shade;
	job.stride = stride;
	job.level = level;
	job.items = items;
	std::copy(base, base + 3, job.base);
	for (int axis = 0; axis < 3; ++axis)
	{
		std::copy(toCamera[axis], toCamera[axis] + 3, job.toCamera[axis]);
		job.edgesNow[axis][0] = edgesNow[axis][0];
		job.edgesNow[axis][1] = edgesNow[axis][1];
		job.leanNow[axis] = leanNow[axis];
		job.eyeAt[axis] = eyeAt[axis];
	}
	job.focal = focal;
	job.axisAcross = axisAcross;
	job.axisDown = axisDown;
	job.cutBelow = cutBelow;
	job.cutAbove = cutAbove;
	// The cubes' outlines (see drawVoxelUnit): the three half edges as seen straight ahead at a depth of one, and how
	// much deeper each goes.
	step.voxelOutline = cubes;
	for (int axis = 0; axis < 3; ++axis)
	{
		step.voxelEdges[axis][0] = (float)edges[axis][0];
		step.voxelEdges[axis][1] = (float)edges[axis][1];
		step.voxelLean[axis] = (float)lean[axis];
	}
	step.voxelMiddle[0] = (float)middleX;
	step.voxelMiddle[1] = (float)middleY;
	if (!onCard)
	{
		// (its splats and their place in _voxelSplats filled in by finishVoxelJobs; a body none of whose cubes shows draws nothing)
		job.step = _drawList.size();
		step.voxelFirst = step.voxelCount = 0;
		_voxelJobs.push_back(job);
		_drawList.push_back(step);
		return;
	}
	if (!_gpuRecordOnly)
	{
		voxelJobSplats(job, _voxelSplats, step.voxelHalfMax);
	}
	step.voxelCount = _voxelSplats.size() - step.voxelFirst;
	if (step.voxelCount == 0 && voxels == 0) return;
	sortSplatsByRow(_voxelSplats, step.voxelFirst, _voxelRowStarts, _voxelSorted);
	_drawList.push_back(step);
}

/**
 * A voxel body's cubes as splats on the screen (see recordVoxelUnit, which worked out what they share): each one that
 * shows from this side, not cut by the floor or the ceiling, and turns a bare face to the eye, projected, sized and
 * shaded; then what it holds, left out of the coarse blocks, at its own size. Reads only the body and the job: run on
 * any of the view's threads (see finishVoxelJobs).
 * @param job The body's job.
 * @param splats Where they are added.
 * @param halfMax The biggest one's half height, raised to it.
 */
void FirstPersonView::voxelJobSplats(const VoxelJob &job, std::vector<VoxelSplat> &splats, float &halfMax) const
{
	const VoxelUnitModel &body = *job.body;
	const VoxelUnitModel::FallShape *fallen = job.fallen;
	const VoxelUnitModel::Coarse *coarse = job.coarse;
	const std::vector<Uint8> *bare = job.bare;
	const std::vector<float> &right = *job.right, &ahead = *job.ahead, &up = *job.up;
	const Uint8 *recolour = job.recolour;
	const size_t voxels = job.voxels;
	const int direction = job.direction, shade = job.shade, stride = job.stride;
	const bool level = job.level, items = job.items;
	const float *base = job.base, *eyeAt = job.eyeAt, *leanNow = job.leanNow;
	const float (*toCamera)[3] = job.toCamera;
	const float (*edgesNow)[2] = job.edgesNow;
	const float focal = job.focal, axisAcross = job.axisAcross, axisDown = job.axisDown, cutBelow = job.cutBelow, cutAbove = job.cutAbove;
	const float faceHalf = 0.5f * (float)VoxelCubeEdge;
	const size_t drawn = job.drawn;
	splats.reserve(splats.size() + drawn);
	for (size_t i = 0; i < drawn; ++i)
	{
		const size_t k = coarse ? coarse->voxel[i] : i;
		// (seen from one of the 8 directions, what fits its drawing and the pieces added for it, see VoxelUnitModel::views)
		if (!fallen && ((!items && body.part[k] == VoxelUnitModel::Item) || !body.shows(k, direction, level))) continue;
		float across = right[k], along = ahead[k], height = up[k];
		if (coarse) { across += coarse->shift[i * 3]; along += coarse->shift[i * 3 + 1]; height += coarse->shift[i * 3 + 2]; }
		if (height < cutBelow || height >= cutAbove) continue;
		if (bare)
		{
			const Uint8 turned = (Uint8)((eyeAt[0] > across + faceHalf ? 1 : 0) | (eyeAt[0] < across - faceHalf ? 2 : 0) | (eyeAt[1] > along + faceHalf ? 4 : 0)
				| (eyeAt[1] < along - faceHalf ? 8 : 0) | (eyeAt[2] > height + faceHalf ? 16 : 0) | (eyeAt[2] < height - faceHalf ? 32 : 0));
			if (!((*bare)[k] & turned)) continue;
		}
		const float depth = base[0] + across * toCamera[0][0] + along * toCamera[1][0] + height * toCamera[2][0];
		if (depth < 4.0f) continue;
		VoxelSplat splat;
		splat.nearer = 1.0f / depth;
		splat.x = axisAcross + (base[1] + across * toCamera[0][1] + along * toCamera[1][1] + height * toCamera[2][1]) * focal * splat.nearer;
		splat.y = axisDown - (base[2] + across * toCamera[0][2] + along * toCamera[1][2] + height * toCamera[2][2]) * focal * splat.nearer;
		float reachX = 0.0f, reachY = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			reachX += std::abs(edgesNow[axis][0] - (splat.x - axisAcross) * leanNow[axis]);
			reachY += std::abs(edgesNow[axis][1] - (splat.y - axisDown) * leanNow[axis]);
		}
		splat.halfX = std::min((float)VoxelSplatHalfMax, reachX * splat.nearer);
		splat.halfY = std::min((float)VoxelSplatHalfMax, reachY * splat.nearer);
		splat.depth = depth;
		const Uint8 own = fallen ? fallen->colour[k] : body.colour(k, direction, level);
		splat.colour = shadeColor(recolour && (fallen || body.part[k] != VoxelUnitModel::Item) ? recolour[own] : own, shade);
		halfMax = std::max(halfMax, splat.halfY);
		splats.push_back(splat);
	}
	// (what it holds, left out of the coarse blocks: its cubes whole, at their own size)
	if (coarse && !fallen && items)
	{
		for (size_t k = 0; k < voxels; ++k)
		{
			if (body.part[k] != VoxelUnitModel::Item || !body.shows(k, direction, level) || up[k] < cutBelow || up[k] >= cutAbove) continue;
			const float depth = base[0] + right[k] * toCamera[0][0] + ahead[k] * toCamera[1][0] + up[k] * toCamera[2][0];
			if (depth < 4.0f) continue;
			VoxelSplat splat;
			splat.nearer = 1.0f / depth;
			splat.x = axisAcross + (base[1] + right[k] * toCamera[0][1] + ahead[k] * toCamera[1][1] + up[k] * toCamera[2][1]) * focal * splat.nearer;
			splat.y = axisDown - (base[2] + right[k] * toCamera[0][2] + ahead[k] * toCamera[1][2] + up[k] * toCamera[2][2]) * focal * splat.nearer;
			float reachX = 0.0f, reachY = 0.0f;
			for (int axis = 0; axis < 3; ++axis)
			{
				reachX += std::abs(edgesNow[axis][0] - (splat.x - axisAcross) * leanNow[axis]);
				reachY += std::abs(edgesNow[axis][1] - (splat.y - axisDown) * leanNow[axis]);
			}
			splat.halfX = std::min((float)VoxelSplatHalfMax, reachX * splat.nearer / stride);
			splat.halfY = std::min((float)VoxelSplatHalfMax, reachY * splat.nearer / stride);
			splat.depth = depth;
			splat.colour = shadeColor(body.colour(k, direction, level), shade);
			halfMax = std::max(halfMax, splat.halfY);
			splats.push_back(splat);
		}
	}
}

/**
 * A body's splats sorted by row, for each band of the view to find its own (see drawVoxelUnit): into a bucket for each
 * row, in one pass. (Sorting them one against another was four fifths of what a body's cubes took to make ready: a
 * player, GitHub issue #182. Rows further off the view than a cube can reach share the first and the last bucket: no
 * band looks for them.) In each row they keep their order.
 * @param splats The splats; the body's are from `first` to the end.
 * @param first Its first.
 * @param rowStarts, sorted Room to work in.
 */
void FirstPersonView::sortSplatsByRow(std::vector<VoxelSplat> &splats, size_t first, std::vector<Uint32> &rowStarts, std::vector<VoxelSplat> &sorted) const
{
	const int margin = (int)VoxelSplatHalfMax + 2, rows = getHeight() + 2 * margin;
	auto rowOf = [margin, rows](const VoxelSplat &splat) { return std::clamp((int)std::floor(splat.y) + margin, 0, rows - 1); };
	rowStarts.assign((size_t)rows + 1, 0);
	const auto from = splats.begin() + first;
	for (auto splat = from; splat != splats.end(); ++splat) ++rowStarts[(size_t)rowOf(*splat) + 1];
	for (int row = 0; row < rows; ++row) rowStarts[(size_t)row + 1] += rowStarts[row];
	sorted.resize(splats.size() - first);
	for (auto splat = from; splat != splats.end(); ++splat) sorted[rowStarts[rowOf(*splat)]++] = *splat;
	std::copy(sorted.begin(), sorted.end(), from);
}

/**
 * The bodies recorded for the CPU this frame (see recordVoxelUnit), worked out now, before their steps are drawn: each
 * on whichever of the view's threads is free (a body reads only itself, see voxelJobSplats), sorted by row there, then
 * laid into _voxelSplats one after another in the steps' order, as if worked out one by one.
 */
void FirstPersonView::finishVoxelJobs()
{
	const size_t count = _voxelJobs.size();
	if (!count) return;
	if (_voxelJobOutputs.size() < count) _voxelJobOutputs.resize(count);
	forEachPiece((int)count, [this](int which) {
		VoxelJobOutput &output = _voxelJobOutputs[which];
		output.splats.clear();
		output.halfMax = 0.0f;
		voxelJobSplats(_voxelJobs[which], output.splats, output.halfMax);
		sortSplatsByRow(output.splats, 0, output.rowStarts, output.sorted);
	});
	for (size_t which = 0; which < count; ++which)
	{
		const VoxelJobOutput &output = _voxelJobOutputs[which];
		const size_t at = _voxelJobs[which].step;
		if (at >= _drawList.size() || _drawList[at].kind != DrawStep::VoxelUnit) continue;
		DrawStep &step = _drawList[at];
		step.voxelFirst = _voxelSplats.size();
		step.voxelCount = output.splats.size();
		step.voxelHalfMax = std::max(step.voxelHalfMax, output.halfMax);
		_voxelSplats.insert(_voxelSplats.end(), output.splats.begin(), output.splats.end());
	}
	_voxelJobs.clear();
}

/**
 * How far a voxel body going down by the game's own fall (a unit collapsing) has come: by the clock since it was first
 * seen collapsing, VoxelFallShapeTime for each of its fall's shapes (its death frames, then lying).
 * @param unit The unit.
 * @param now The time now (SDL ticks).
 * @return 0 to 1 (lying), or -1 if it wasn't seen collapsing (or the fall is long forgotten).
 */
double FirstPersonView::collapseFall(const BattleUnit *unit, Uint32 now) const
{
	auto started = _collapseStarts.find(unit);
	if (started == _collapseStarts.end()) return -1.0;
	const int frames = std::max(1, unit->getArmor()->getDeathFrames());
	// #340. An effects-off overkill leaves no ground item to finish the voxel fall.
	// Reach the final pose on the last collapse frame, even after skipped frames.
	if (unit->getOverKillDamage() > 0)
	{
		if (frames == 1 || unit->isOut()) return 1.0;
		const double elapsed = (now - started->second) / (double)BattlescapeState::DEFAULT_ANIM_SPEED;
		return std::min(1.0, std::max(elapsed, (double)unit->getFallingPhase()) / (frames - 1));
	}
	return std::min(1.0, (now - started->second) / (double)((frames + 1) * VoxelFallShapeTime));
}

/**
 * Draws a recorded voxel body (see recordVoxelUnit): its squares on the band's rows. Its pixels are depth-tested
 * against what's drawn (the rays, the steps before it) and marked as a unit's (or a pile's), as its sprite's would be:
 * smoke veils a unit only thinly, futuristic night vision leaves its colours, and near where the player points, the
 * pointer finds it.
 * @param step The recorded step.
 * @param bandTop The first screen row to draw.
 * @param bandBottom One past the last.
 */
void FirstPersonView::drawVoxelUnit(const DrawStep &step, int bandTop, int bandBottom)
{
	const int width = getWidth(), top = std::max(bandTop, 0), bottom = std::min(bandBottom, getHeight());
	const auto first = _voxelSplats.begin() + step.voxelFirst, last = first + step.voxelCount;
	// (sorted by row: from the first that the biggest square could reach the band's top from)
	auto splat = std::lower_bound(first, last, top - step.voxelHalfMax - 1.0f, [](const VoxelSplat &one, float row) { return one.y < row; });
	for (; splat != last && splat->y < bottom + step.voxelHalfMax + 1.0f; ++splat)
	{
		// The pixels whose middles the cube covers (those of the box round it that lie in its outline, for a cube big
		// enough on the screen to tell), and at least the one its middle is in.
		const int middleX = (int)std::floor(splat->x), middleY = (int)std::floor(splat->y);
		const int y0 = std::max(top, std::min(middleY, (int)std::ceil(splat->y - splat->halfY - 0.5f)));
		const int y1 = std::min(bottom, std::max(middleY + 1, (int)std::floor(splat->y + splat->halfY - 0.5f) + 1));
		if (y0 >= y1) continue;
		const int x0 = std::max(0, std::min(middleX, (int)std::ceil(splat->x - splat->halfX - 0.5f)));
		const int x1 = std::min(width, std::max(middleX + 1, (int)std::floor(splat->x + splat->halfX - 0.5f) + 1));
		// A cube big enough to tell is cut to its outline: its three half edges on the screen (leaning by its place off
		// the view's middle: seen a little from its side), six sides; a pixel is in it when, across each edge, it's no
		// farther from the cube's middle than the other two edges reach (and half a pixel: none lost between two cubes).
		const bool outlined = step.voxelOutline && (splat->halfX > VoxelOutlineFrom || splat->halfY > VoxelOutlineFrom);
		float edge[3][2], reach[3] = {};
		if (outlined)
		{
			for (int axis = 0; axis < 3; ++axis)
			{
				edge[axis][0] = (step.voxelEdges[axis][0] - (splat->x - step.voxelMiddle[0]) * step.voxelLean[axis]) * splat->nearer;
				edge[axis][1] = (step.voxelEdges[axis][1] - (splat->y - step.voxelMiddle[1]) * step.voxelLean[axis]) * splat->nearer;
			}
			for (int axis = 0; axis < 3; ++axis)
			{
				for (int other = 0; other < 3; ++other)
					if (other != axis) reach[axis] += std::abs(edge[axis][0] * edge[other][1] - edge[axis][1] * edge[other][0]);
				reach[axis] += 0.5f * std::sqrt(edge[axis][0] * edge[axis][0] + edge[axis][1] * edge[axis][1]); // (not hypot: for floats it needs a newer C library than the Linux release may ask for)
			}
		}
		for (int y = y0; y < y1; ++y)
		{
			for (int x = x0; x < x1; ++x)
			{
				if (outlined && (x != middleX || y != middleY))
				{
					const float px = x + 0.5f - splat->x, py = y + 0.5f - splat->y;
					bool inside = true;
					for (int axis = 0; axis < 3 && inside; ++axis)
					{
						inside = std::abs(edge[axis][0] * py - edge[axis][1] * px) <= reach[axis];
					}
					if (!inside) continue;
				}
				const int index = y * width + x;
				if (step.voxelIsoKey)
				{
					// (3DIso: in the map's order, see isoKeyOf; among its own cubes by depth)
					const Uint32 here = _isoKeys[index];
					if (here > step.voxelIsoKey && !isoFlatFloorUnderUnit(here, step.voxelIsoKey)) continue;
					if (here == step.voxelIsoKey && splat->depth >= _depthBuffer[index]) continue;
				}
				else if (splat->depth >= _depthBuffer[index]) continue;
				if (step.voxelOpacity < 1.0f && dither(x, y) >= step.voxelOpacity) continue;
				*getRaw(x, y) = splat->colour;
				_depthBuffer[index] = splat->depth;
				if (step.voxelIsoKey) _isoKeys[index] = step.voxelIsoKey;
				_glowMask[index] = 0;
				_unitVeil[index] = step.sprite.unit ? UnitVeilMax : 255;
				_ownColours[index] = 1;
				if (step.voxelHitOutline)
				{
					// (the hitbox's outline goes round these pixels, see drawUnitOutlines; a row is one band's alone)
					_outlineOwner[index] = step.voxelHitOutline;
					_outlineDepth[index] = splat->depth;
					_outlineRowLeft[y] = std::min(_outlineRowLeft[y], x);
					_outlineRowRight[y] = std::max(_outlineRowRight[y], x);
				}
				const int patchX = x - _pointerX + PointerReach, patchY = y - _pointerY + PointerReach;
				if (patchX >= 0 && patchY >= 0 && patchX <= 2 * PointerReach && patchY <= 2 * PointerReach)
				{
					_pointerUnits[patchY][patchX] = step.sprite.unit;
					_pointerBodies[patchY][patchX] = step.sprite.body;
				}
			}
		}
	}
}

// #339. A rice stalk can share a floor's voxel model. A lone column growing
// out of a broad slab is vegetation, even when it runs through the tile centre.
// Keep continuous slopes, raised floors and the separate liquid layers intact.
static int floorColumnTop(const FirstPersonView::VoxelModel &floor, int x, int y, int at)
{
	// Sparse shores store the surface alone in the second layer. Their
	// unpainted bed must not cause a dip between adjacent water columns.
	if (at == 0 && floor.stillWater && !floor.color[0][y][x] && floor.color[1][y][x]) at = 1;
	while (at < Position::TileZ && floor.color[at][y][x])
	{
		if (at >= 2 && !floor.liquidHeight && x > 0 && x < 15 && y > 0 && y < 15)
		{
			const auto &here = floor.color[at], &below = floor.color[at - 1];
			if (!here[y][x-1] && !here[y][x+1] && !here[y-1][x] && !here[y+1][x]
				&& below[y][x-1] && below[y][x+1] && below[y-1][x] && below[y+1][x]) break;
		}
		++at;
	}
	return at;
}

// A rendered liquid is a single translucent voxel layer over a solid bed.
// Use its upper face, including the last voxel of thickness, only where
// the artwork actually covers the column. Ordinary water uses the bed.
static int liquidTop(const FirstPersonView::VoxelModel &floor, int x, int y)
{
	if (!floor.liquidHeight || !floor.ghost || !Options::fpsGhostParts) return 0;
	const int layer = std::min<int>(floor.liquidHeight, Position::TileZ - 1);
	return floor.ghost->color[layer][y][x] ? layer + 1 : 0;
}

int FirstPersonView::liquidSurfaceZ(const double world[3]) const
{
	if (!Options::fpsGhostParts || !_save || (int)_tileViews.size() != _save->getMapSizeXYZ()
		|| world[0] < 0 || world[1] < 0 || world[2] < 0 || world[0] >= _save->getMapSizeX() * 16
		|| world[1] >= _save->getMapSizeY() * 16 || world[2] >= _save->getMapSizeZ() * Position::TileZ) return 0;
	const int x = (int)world[0], y = (int)world[1], level = (int)world[2] / Position::TileZ;
	const auto *floor = _tileViews[_save->getTileIndex(Position(x / 16, y / 16, level))].part[O_FLOOR];
	const int surface = floor ? liquidTop(*floor, x % 16, y % 16) : 0;
	return surface ? level * Position::TileZ + surface : 0;
}

// A fresh view has no terrain cached when the soldier's eye is placed.
// Check again after snapshotTiles, including the actual bob/lean/shake
// offset. Free cameras and flights can intentionally cross a surface.
void FirstPersonView::clearLiquidSurface()
{
	if (!_cameraUnit || _iso || _isoTurned || _flight || _hiddenFloor >= 0) return;
	const int base = _cameraUnit->getPosition().z * Position::TileZ;
	if (_eye[2] < base || _eye[2] >= base + Position::TileZ) return;
	const int surface = liquidSurfaceZ(_eye);
	if (surface) _eye[2] = std::max(_eye[2], (double)std::min(surface + 2, base + Position::TileZ - 1));
}

double FirstPersonView::minimumEyeZ(double x, double y, int level) const
{
	if (!_save || level < 0 || level >= _save->getMapSizeZ() || x < 0 || y < 0
		|| x >= _save->getMapSizeX() * 16 || y >= _save->getMapSizeY() * 16) return 0.0;
	const int vx = (int)x, vy = (int)y;
	const int index = _save->getTileIndex(Position(vx / 16, vy / 16, level));
	const Tile *tile = _save->getTile(index);
	if (!tile || !tile->getMapData(O_FLOOR)) return 0.0;
	const int base = level * Position::TileZ;
	// During the first frame the view has no snapshot yet. Even then the
	// ceiling search must not push the camera beneath its own tile.
	const VoxelModel *floor = (int)_tileViews.size() == _save->getMapSizeXYZ() ? _tileViews[index].part[O_FLOOR] : nullptr;
	const int top = floor ? std::max(floorColumnTop(*floor, vx % 16, vy % 16, 0),
		liquidTop(*floor, vx % 16, vy % 16)) : 0;
	return base + std::min(top + 2, Position::TileZ - 1);
}

/**
 * Where something standing on the ground at a point stands in the view: the point raised out
 * of the solid voxels it is in. The game stands units and items
 * at the foot of a tile's floor, where the isometric art draws the floor's surface; the 3D view
 * builds the floor from its line-of-fire shape, a slab two voxels thick, so drawn at the foot
 * they would sink into it. (A point deeper in something solid, such as a wall, stays put.)
 * @param world The point on the ground, in voxels.
 * @return The height to draw it standing at, in voxels.
 */
double FirstPersonView::standingHeight(const double world[3], const BattleUnit *unit) const
{
	// An impact can arrive before the first frame builds the terrain snapshot.
	// Keep the game's ground height until the floor voxels are available.
	if (!_save || (int)_tileViews.size() != _save->getMapSizeXYZ()) return world[2];

	const int x = (int)std::floor(world[0]), y = (int)std::floor(world[1]);
	const int level = (int)std::floor(world[2] / Position::TileZ);
	double support = world[2];
	if (x >= 0 && y >= 0 && x < _save->getMapSizeX() * 16 && y < _save->getMapSizeY() * 16)
	{
		for (int z = std::max(level, 0); z <= std::min(level + 1, _save->getMapSizeZ() - 1); ++z)
		{
			const int index = _save->getTileIndex(Position(x / 16, y / 16, z));
			const int base = z * Position::TileZ;
			const Tile *tile = _save->getTile(index);
			// A positive terrain level can place the game's feet below their own tile.
			if (base > world[2] && (!tile || base - tile->getTerrainLevel() > world[2] + 0.001)) continue;
			const VoxelModel *floor = _tileViews[index].part[O_FLOOR];
			if (!floor) continue;
			const int at = floorColumnTop(*floor, x % 16, y % 16, std::max(0, (int)std::floor(world[2]) - base));
			// A depressed paddy hides the bottom of the legs. Only units wade.
			// Do not lift them back onto the rice in riseOutOfSolid below.
			if (unit && floor->stillWater && !floor->liquidHeight && at > 0 && at <= 4 && tile && tile->getTerrainLevel() > 0)
				return std::max(world[2], (double)(base + std::max(0, at - tile->getTerrainLevel())));
			if (at < Position::TileZ && floor->color[at][y % 16][x % 16])
				return std::max(support, (double)(base + at));
			if (at > 0) support = std::max(support, (double)(base + at));
			const int surface = liquidTop(*floor, x % 16, y % 16);
			if (surface)
			{
				// Waders reach the bed or sink to roughly their waist. Use
				// standing stature so kneeling never floats their feet up.
				// Floating units and loose objects stay above the surface.
				const bool wading = unit && unit->getFloatHeight() == 0 && unit->getStatus() != STATUS_FLYING;
				const double depth = wading ? unit->getStandHeight() * std::clamp(Options::fpsUnitSize, 80, 100) / 200.0 : 0.0;
				support = std::max(support, base + surface - depth);
			}
		}
	}
	const double onFloor[] = {world[0], world[1], support};
	const int raise = riseOutOfSolid(onFloor, StandRaiseMax);
	if (raise >= 0) return raise ? std::floor(support) + raise : support;

	// TFTD coral can be ten voxels thick with a walk height of four. Only
	// extend the usual clearance for a solid step the unit can actually
	// stand on. Probe the column under the moving feet, not the tile's peak.
	if (!unit || unit->getFloatHeight() || unit->getStatus() == STATUS_FLYING) return support;
	const int z = (int)std::floor(support);
	const Tile *tile = _save->getTile(Position(x / 16, y / 16, z / Position::TileZ));
	const MapData *step = tile ? tile->getMapData(O_OBJECT) : nullptr;
	if (!step || step->getTerrainLevel() >= 0 || step->getTUCost(MT_WALK) >= Pathfinding::INVALID_MOVE_COST
		|| step->getBigWall() || step->isGravLift()) return support;

	const auto &parts = _tileViews[_save->getTileIndex(tile->getPosition())].part;
	const VoxelModel *object = parts[O_OBJECT], *floor = parts[O_FLOOR];
	if (!object || object->ghostly || (floor && (floor->liquidHeight || floor->waterGroups()))) return support;
	const int local = z % Position::TileZ;
	const int top = floorColumnTop(*object, x % 16, y % 16, local);
	// Bound the correction to one walkable step above the declared surface.
	const int maxStep = 8;
	if (top <= local || top > maxStep - step->getTerrainLevel() || solidVoxel(x, y, z - local + top)) return support;
	return z - local + top;
}

/**
 * Setting "Realistic hitboxes": the height this view stands a unit on at a point (see
 * standingHeight), so that the lines of fire meet a unit's picture where the view draws it (see
 * FirstPersonSpriteHits.cpp): only once it has drawn the map (its snapshot of the tiles is there).
 * @param world The point on the ground, in voxels.
 * @param height Set to the height, in voxels.
 * @return False if the view hasn't drawn the map yet.
 */
/**
 * Setting "Realistic hitboxes": the smooth (upscaled) picture of a unit this view drew last (up
 * close, setting "Sprite upscaling", see useSmoothVersion), if it drew this very frame smooth: the
 * same animation frame, seen from the same side, the same pixels as composed. The lines of the
 * soldier looked through meet that picture, as drawn (see FirstPersonSpriteHits.cpp).
 * @param unit The unit.
 * @param rotation The view rotation of its frame.
 * @param pixels The frame's solid pixels, as composed (SpriteBufferSize square).
 * @param factor Set to how many times bigger the smooth picture is.
 * @return The smooth picture, or null (not drawn smooth, or another frame).
 */
const Surface *FirstPersonView::smoothPicture(const BattleUnit *unit, int rotation, const std::vector<Uint8> &pixels, int &factor) const
{
	auto noted = _smoothPictures.find(unit);
	if (noted == _smoothPictures.end() || noted->second.animFrame != _save->getAnimFrame() || noted->second.rotation != rotation || noted->second.pixels != pixels)
	{
		return nullptr;
	}
	factor = noted->second.factor;
	return noted->second.smooth;
}

/**
 * Setting "Realistic hitboxes": where this view drew a unit's feet in its last frame (see drawUnits:
 * a unit on the move between the tiles of its step, every unit eased between the game's small steps;
 * not the flinch of a hit), so that the lines of the soldier looked through meet its picture there.
 * @param unit The unit.
 * @param feet Set to the point, in voxels (on its floor, before the raise onto the floor's top).
 * @return False if the last frame didn't draw it.
 */
bool FirstPersonView::drawnFeet(const BattleUnit *unit, double feet[3]) const
{
	auto glide = _unitGlides.find(unit);
	if (glide == _unitGlides.end() || !_unitLastTick || glide->second.seen != _unitLastTick)
	{
		return false;
	}
	std::copy(glide->second.pos, glide->second.pos + 3, feet);
	return true;
}

double FirstPersonView::drawnLift(const BattleUnit *unit) const
{
	auto glide = _unitGlides.find(unit);
	return glide != _unitGlides.end() && _unitLastTick && glide->second.seen == _unitLastTick ? glide->second.lift : 0.0;
}

bool FirstPersonView::standingHeightNow(const double world[3], double &height, const BattleUnit *unit) const
{
	if (!_save || (int)_tileViews.size() != _save->getMapSizeXYZ())
	{
		return false;
	}
	height = standingHeight(world, unit);
	return true;
}

/**
 * A unit's flat picture must stay upright throughout 3DIso rotation: leaning it
 * towards the overhead camera moves its head behind an adjacent wall while its
 * feet remain in front. Keep real depth occlusion instead of pulling the sprite
 * through walls with a depth bias. First-person cards retain their tilt, but a
 * unit's card leans back only as far as the terrain behind it leaves room (see
 * cardLeanRoom): looking down at a unit against a wall, its head went into the
 * wall, most of all in the flight between 3DIso and the soldier's eyes, whose
 * dive looks steeply down (the owner, play-testing). The flight eases the lean
 * in from 3DIso's upright card (see setFlightCardLean), so it doesn't jump.
 * CPU drawing, GPU recording and hit-test axes use this same placement rule;
 * non-unit effects keep their smooth transition near the original map angle.
 * @param leanRoom How far a unit's card may lean back, in radians (see cardLeanRoom).
 */
double FirstPersonView::spriteCardTilt(double elevation, double layBack, bool unit, double leanRoom) const
{
	if (unit && (_iso || _isoTurned)) return 0.0;
	const double slantKept = 1.0 - isoSlantShare();
	double tilt = cardTilt(_pitch * slantKept, elevation * slantKept, layBack);
	if (!unit) return tilt;
	if (_flight) tilt *= _flightCardLean;
	return std::max(tilt, -leanRoom);
}

/**
 * How far a unit's card may lean back (away from the eye, along the view's heading) before it
 * reaches the terrain behind the unit: at heights up its picture (UnitCardHeight rows at the
 * setting "Unit size") and across its body (CardLeanHalfWidth each way: a single line through its
 * middle slipped between a picket fence's pickets, and the soldier leaned into the fence), the
 * first solid voxel behind the anchor; a point of the card at a height leans back by that height
 * (true proportions) times the lean's tangent, and stays CardLeanMargin short of what it finds.
 * What is found at a height counts up to the next height looked at (a fence's top between two
 * of them let the card pass over its pickets' last voxels and lose an arm to them). Each line
 * looks no further than the lean found so far could reach. Open ground: CardLeanFree.
 * @param world The card's anchor (the unit's feet), in voxels.
 * @return The largest lean back, in radians.
 */
double FirstPersonView::cardLeanRoom(const double world[3]) const
{
	// (the hit side asks too, "Realistic hitboxes": before the view's first frame of this battle
	// it has no tiles to look at, and the card leans as on open ground)
	if (!_save || (int)_tileViews.size() != _save->getMapSizeXYZ())
	{
		return CardLeanFree;
	}
	const int unitSize = std::clamp(Options::fpsUnitSize, 80, 100);
	for (size_t i = 0; i < _leanCount; ++i)
	{
		const LeanSample &sample = _leanSamples[i];
		if (sample.x == world[0] && sample.y == world[1] && sample.z == world[2]
			&& sample.yaw == _yaw && sample.unitSize == unitSize) return sample.room;
	}
	const double level[2] = { std::cos(_yaw), std::sin(_yaw) }, across[2] = { -level[1], level[0] };
	const double top = UnitCardHeight * unitSize / 100.0;
	double room = CardLeanFree;
	for (double up = CardLeanStep; up <= top + 1e-9; up += CardLeanStep)
	{
		const int z = (int)std::floor(world[2] + up);
		const double slabTop = (up + CardLeanStep) * ZScale; // (the height up to the next one looked at, true proportions)
		for (double side = -CardLeanHalfWidth; side <= CardLeanHalfWidth + 1e-9; side += CardLeanSideStep)
		{
			const int reach = std::min(CardLeanReach, (int)std::ceil(slabTop * std::tan(room) + CardLeanMargin));
			for (int along = 1; along <= reach; ++along)
			{
				if (solidVoxel((int)std::floor(world[0] + level[0] * along + across[0] * side), (int)std::floor(world[1] + level[1] * along + across[1] * side), z))
				{
					room = std::min(room, std::atan(std::max(0.0, along - CardLeanMargin) / slabTop));
					break;
				}
			}
		}
	}
	if (_leanCount == _leanSamples.size()) _leanCount = 0;
	_leanSamples[_leanCount++] = { world[0], world[1], world[2], _yaw, room, unitSize };
	return room;
}

/**
 * Setting "Realistic hitboxes": the card a unit's picture stands on at a point, as drawSprite
 * draws it (the same reckoning): square to the view across the map, leaning back as the view looks
 * down (up to CardTiltMax) and forward as it looks up (CardTiltUpMax; a card steeply above the eye
 * leans towards it, up to CardTiltSteepMax). Gives one picture column to the right (SpritePixelX
 * of a voxel across, level) and one picture row up the card (a voxel up, upright), in voxels, both
 * times the scale. In 3DIso it stays upright at every angle. Thus the lines of fire meet the card drawn
 * (see FirstPersonSpriteHits.cpp).
 * @param world The anchor's point, in voxels.
 * @param scale The picture's scale (setting "Unit size").
 * @param column Set to one column to the right, in voxels.
 * @param row Set to one row up the card, in voxels.
 * @param layBack How far the card lies back whatever the pitch, in radians (a hull's: see hullLayBack).
 */
void FirstPersonView::cardAxes(const double world[3], double scale, double column[3], double row[3], double layBack) const
{
	const double level[2] = { std::cos(_yaw), std::sin(_yaw) }; // straight ahead, along the ground
	const double anchor[3] = { world[0] - _eye[0], world[1] - _eye[1], (world[2] - _eye[2]) * ZScale };
	const double elevation = std::atan2(anchor[2], std::sqrt(anchor[0] * anchor[0] + anchor[1] * anchor[1]));
	// Only a backward tilt can touch the wall behind the sprite.
	double tilt = spriteCardTilt(elevation, layBack, true);
	if (tilt < 0.0) tilt = std::max(tilt, -cardLeanRoom(world));
	// A column along the level right; a row up the card (cardUp in true proportions, a row
	// rowSize = scale * ZScale of it), its height back into voxels (divided by ZScale).
	const double levelRight[2] = { -level[1], level[0] };
	column[0] = levelRight[0] * SpritePixelX * scale;
	column[1] = levelRight[1] * SpritePixelX * scale;
	column[2] = 0.0;
	row[0] = -std::sin(tilt) * level[0] * scale * ZScale;
	row[1] = -std::sin(tilt) * level[1] * scale * ZScale;
	row[2] = std::cos(tilt) * scale;
}

/**
 * How far a point is raised out of the solid voxels it's in: the first voxel above it (or its
 * own) that nothing of the view's terrain fills, at most a number of voxels up.
 * @param world The point, in voxels.
 * @param maxRaise The most voxels to look up.
 * @return The voxels up to the open (0: it's in the open, or off the map); -1 if it's solid all
 *         that way (deep in a wall, say).
 */
int FirstPersonView::riseOutOfSolid(const double world[3], int maxRaise) const
{
	const int voxelX = (int)std::floor(world[0]), voxelY = (int)std::floor(world[1]), voxelZ = (int)std::floor(world[2]);
	if (voxelX < 0 || voxelY < 0 || voxelZ < 0 || voxelX >= _save->getMapSizeX() * 16 || voxelY >= _save->getMapSizeY() * 16)
	{
		return 0;
	}
	for (int raise = 0; raise <= maxRaise; ++raise)
	{
		const int z = voxelZ + raise;
		if (z >= _save->getMapSizeZ() * 24) break;
		if (!solidVoxel(voxelX, voxelY, z))
		{
			return raise;
		}
	}
	return -1;
}

/**
 * The underside of the floor slab something standing at a point is on: the bottom of the point's
 * level, when that level's bottom layer of voxels is solid right under it (a floor, which is the
 * ceiling of the room below). A unit's sprite is cut off there (a player's report: units on a
 * floor above showed on the floor below them slightly): its art reaches a few rows below its
 * feet, the front half of the floor's diamond, and from below those hung through the ceiling. On
 * the ground (level 0) nothing lies below to show through, and over a hole, a stair's open side
 * or the air nothing is cut.
 * @param world The point on the floor, in voxels.
 * @return The height of the floor's underside, in voxels; NoFloorCut without a floor there.
 */
double FirstPersonView::floorUnderside(const double world[3]) const
{
	const int level = (int)std::floor(world[2] / Position::TileZ);
	if (level <= 0)
	{
		return NoFloorCut;
	}
	return solidVoxel((int)std::floor(world[0]), (int)std::floor(world[1]), level * Position::TileZ) ? level * (double)Position::TileZ : NoFloorCut;
}

/**
 * The floor over the head of something standing at a point: where the level above has a floor there, its underside
 * (the ceiling of the room the point is in). A unit's picture and its voxel body are cut off there: a unit's art is
 * often taller than a level (a hat, a helmet's crest, a unit on a raised floor), the map draws the floor above over
 * it, and in 3D its top stood out of the roof for anyone up there to see (a player, GitHub issue #206, "head stuck in
 * roof"). The first floor up, through levels open between (see UnitCeilingLevels). Under the open sky, a stairwell or a
 * hole nothing is cut.
 * @param world The point it stands at, in voxels.
 * @return The height of the ceiling, in voxels; NoCeilingCut without a floor above.
 */
double FirstPersonView::ceilingAbove(const double world[3]) const
{
	if (!_save)
	{
		return NoCeilingCut;
	}
	// (the first floor up, through the levels open between: under a hall two levels high the roof, see UnitCeilingLevels)
	const int above = (int)std::floor(world[2] / Position::TileZ) + 1;
	for (int level = above; level < _save->getMapSizeZ() && level < above + UnitCeilingLevels; ++level)
	{
		if (solidVoxel((int)std::floor(world[0]), (int)std::floor(world[1]), level * Position::TileZ)) return level * (double)Position::TileZ;
	}
	return NoCeilingCut;
}

/**
 * The ceiling a unit is cut off at (see ceilingAbove): none where that would leave less than UnitCeilingCutLeast of its
 * height. A unit on a raised floor under a low roof, the deck of a transport, has half its height above the floor
 * over it: the map draws it whole over the roof, and cut off it was a stump ("the element to make voxel units NOT
 * appear through roofs goes a little too far ... if a unit is, say, above 35% 'reduced' under a roof ... just draw
 * completely", a player, GitHub issue #233).
 * @param world The point it stands at, in voxels.
 * @param unit The unit.
 * @return The height of the ceiling, in voxels; NoCeilingCut where it isn't cut.
 */
double FirstPersonView::ceilingOver(const double world[3], const BattleUnit *unit) const
{
	// (the view's floor over the point, or the map's over any of its tiles, the lower: a big unit under a lift's pad,
	// which has no voxels, stood up through the shaft into the room above, seen and shot there. A big unit by the map's
	// floors over half its tiles alone, as its hits go (FirstPersonSpriteHits: see unitCeiling): its point is the corner its
	// four tiles share, and a balcony over that one corner cut it as drawn while the shots still met it whole.)
	const double ceiling = unit->getArmor()->getSize() > 1 ? unitCeiling(_save, unit, world[2]) : std::min(ceilingAbove(world), unitCeiling(_save, unit, world[2]));
	return ceiling - world[2] < UnitCeilingCutLeast * (unit->getHeight() + unit->getFloatHeight()) ? NoCeilingCut : ceiling;
}

/**
 * The ceiling a unit is cut off at as this view shows it (see ceilingOver). In 3DIso as the map: the map draws the floor
 * over a unit's head after the unit, hiding the top of its art (a soldier's art reaches above his level's 24 voxels),
 * wherever that floor's level is shown (a floor not found yet too, in black: Map::drawTerrain's shade 16); with the levels
 * above cut away it draws the unit whole. 3DIso drew it whole everywhere, its head standing out of the floor of the room
 * above, as the smoke did (a player, GitHub issue #300: "smoke in 2nd floor displays in 3rd floor").
 * @param ceiling The physical ceiling returned by ceilingOver.
 * @return The height of the ceiling, in voxels; NoCeilingCut where it isn't cut.
 */
double FirstPersonView::shownCeiling(double ceiling) const
{
	// The GPU uses the turned camera even at the original map angle.
	if ((!_iso && !_isoTurned) || ceiling >= NoCeilingCut)
	{
		return ceiling;
	}
	return isoLevelShown(ceiling + 1.0) ? ceiling : NoCeilingCut;
}

double FirstPersonView::unitCeiling(const SavedBattleGame *save, const BattleUnit *unit, double feetZ)
{
	if (!save || !unit)
	{
		return NoCeilingCut;
	}
	const Position at = unit->getPosition();
	const int size = unit->getArmor()->getSize(), above = (int)std::floor(feetZ / Position::TileZ) + 1;
	for (int level = above; level < save->getMapSizeZ() && level < above + UnitCeilingLevels; ++level)
	{
		// (at least half its tiles under a floor: a big unit with a corner under a balcony stands whole in the open)
		int covered = 0;
		for (int dy = 0; dy < size; ++dy)
			for (int dx = 0; dx < size; ++dx)
			{
				const Tile *tile = const_cast<SavedBattleGame*>(save)->getTile(Position(at.x + dx, at.y + dy, level));
				covered += tile && tile->getMapData(O_FLOOR) ? 1 : 0;
			}
		if (covered * 2 >= size * size) return level * (double)Position::TileZ;
	}
	return NoCeilingCut;
}

/**
 * Whether a voxel is filled by the view's terrain: any of its tile's parts (floor, walls,
 * object) as the view builds them.
 * @param voxelX, voxelY, voxelZ The voxel.
 * @return True if it's solid; false if it's open, or off the map.
 */
bool FirstPersonView::solidVoxel(int voxelX, int voxelY, int voxelZ) const
{
	if (voxelX < 0 || voxelY < 0 || voxelZ < 0 || voxelX >= _save->getMapSizeX() * 16 || voxelY >= _save->getMapSizeY() * 16 || voxelZ >= _save->getMapSizeZ() * 24)
	{
		return false;
	}
	const TileView &view = _tileViews[_save->getTileIndex(Position(voxelX / 16, voxelY / 16, voxelZ / 24))];
	for (const VoxelModel *part : view.part)
	{
		if (part && part->color[voxelZ % 24][voxelY % 16][voxelX % 16])
		{
			return true;
		}
	}
	return false;
}

/**
 * The ground under something lying at a point (a player: items on stairs and slopes, seen from
 * the side, sank half into them): the plane that best fits the ground's surface round it (least
 * squares), from 5x5 points out to a reach each way: at each, the top of the first solid voxel
 * going down from GroundPlaneProbe voxels above the point's floor to as far below it (a point
 * that starts inside something solid, a wall or a tall object beside it, or finds nothing in
 * that range, is left out; below the map's bottom the bottom counts), lifted onto the highest of
 * those points above it (as something flat rests on the edges of steps). On a flat floor that's
 * the floor's top and no slope; on a ramp its slant; on stairs, the steps' slant, on their edges.
 * @param world The point (an item's anchor on its floor), in voxels.
 * @param reach How far out from it the points go each way, in voxels.
 * @param height Set to the plane's height at the point, in voxels.
 * @param slope Set to the plane's slope: voxels up for each voxel along x and along y, each at
 *        most LyingSlopeMax.
 * @return False if too few points found the ground for a plane (nothing set).
 */
bool FirstPersonView::groundPlane(const double world[3], double reach, double &height, double slope[2]) const
{
	// The sums for the least squares fit of surface = height + slope x * dx + slope y * dy, and
	// the points themselves (for the lift onto the highest, below).
	double sumX = 0.0, sumY = 0.0, sumZ = 0.0, sumXX = 0.0, sumYY = 0.0, sumXY = 0.0, sumXZ = 0.0, sumYZ = 0.0;
	int count = 0;
	struct GroundPoint { double dx, dy, surface; };
	GroundPoint points[25];
	const int probeTop = (int)std::floor(world[2]) + GroundPlaneProbe;
	for (int stepY = -2; stepY <= 2; ++stepY)
	{
		for (int stepX = -2; stepX <= 2; ++stepX)
		{
			const double dx = stepX * reach / 2.0, dy = stepY * reach / 2.0;
			const int voxelX = (int)std::floor(world[0] + dx), voxelY = (int)std::floor(world[1] + dy);
			if (voxelX < 0 || voxelY < 0 || voxelX >= _save->getMapSizeX() * 16 || voxelY >= _save->getMapSizeY() * 16 || solidVoxel(voxelX, voxelY, probeTop))
			{
				continue;
			}
			int surface = -1;
			for (int z = probeTop - 1; z >= probeTop - 2 * GroundPlaneProbe && surface < 0; --z)
			{
				if (z < 0 || solidVoxel(voxelX, voxelY, z))
				{
					surface = std::max(z + 1, 0);
				}
			}
			if (surface < 0)
			{
				continue;
			}
			sumX += dx; sumY += dy; sumZ += surface;
			sumXX += dx * dx; sumYY += dy * dy; sumXY += dx * dy; sumXZ += dx * surface; sumYZ += dy * surface;
			points[count++] = { dx, dy, (double)surface };
		}
	}
	if (count < 6)
	{
		return false;
	}
	// The normal equations, solved by Cramer's rule.
	const double matrix[3][3] = { { (double)count, sumX, sumY }, { sumX, sumXX, sumXY }, { sumY, sumXY, sumYY } };
	const double right[3] = { sumZ, sumXZ, sumYZ };
	auto determinant = [](const double m[3][3]) {
		return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	};
	const double whole = determinant(matrix);
	if (std::abs(whole) < 1e-9)
	{
		return false; // (the points all in a line)
	}
	double solution[3];
	for (int column = 0; column < 3; ++column)
	{
		double replaced[3][3];
		for (int row = 0; row < 3; ++row)
		{
			for (int col = 0; col < 3; ++col)
			{
				replaced[row][col] = col == column ? right[row] : matrix[row][col];
			}
		}
		solution[column] = determinant(replaced) / whole;
	}
	slope[0] = std::clamp(solution[1], -LyingSlopeMax, LyingSlopeMax);
	slope[1] = std::clamp(solution[2], -LyingSlopeMax, LyingSlopeMax);
	// Lifted onto the highest points above it (at most GroundPlaneLiftMax voxels): something flat
	// on steps rests on their edges, and the voxel steps of a ramp stand out of the average.
	double lift = 0.0;
	for (int point = 0; point < count; ++point)
	{
		lift = std::max(lift, points[point].surface - (solution[0] + slope[0] * points[point].dx + slope[1] * points[point].dy));
	}
	height = solution[0] + std::min(lift, (double)GroundPlaneLiftMax);
	return true;
}

/**
 * How steeply the ground in front of something lying at a point rises towards the camera (a step
 * of stairs, a slope; a player's report: items there sank into them): looked at every 2 voxels
 * along the floor towards the camera, within the lying rows' reach, how far the solid there rises
 * above the item's floor (up to LyingRiseMax), and the steepest rise for the way (at most
 * LyingSlopeMax). Ground that only falls, or is level, gives none.
 * @param world Where it lies (the anchor, on its floor), in voxels.
 * @param reach How far towards the camera its lying rows reach, in voxels.
 * @return Voxels up for each voxel towards the camera.
 */
double FirstPersonView::lyingRise(const double world[3], double reach) const
{
	double steepest = 0.0;
	const double towardsCamera[2] = { -std::cos(_yaw), -std::sin(_yaw) };
	for (double along = 2.0; along <= reach + 0.01; along += 2.0)
	{
		const double point[3] = { world[0] + towardsCamera[0] * along, world[1] + towardsCamera[1] * along, world[2] + 0.5 };
		const int rise = riseOutOfSolid(point, LyingRiseMax);
		if (rise > 0)
		{
			steepest = std::max(steepest, rise / along);
		}
	}
	return std::min(steepest, LyingSlopeMax);
}

/// Under water (see bloodInWater), blood clouds in the water: see-through puffs of the smoke's frames in its colour (see
/// bloodSmoke), at most BloodCloudOpacity opaque as they begin, thinning out as they spread from BloodCloudScaleFrom to
/// BloodCloudScaleTo of a smoke frame's size. A burst body (setting "Obliteration") clouds BloodCloudBurstPuffs a tile of it
/// for BloodCloudBurstLifeLeast to BloodCloudBurstLifeMost seconds; a hit on flesh BloodCloudHitPuffs for BloodCloudHitLifeLeast
/// to BloodCloudHitLifeMost seconds. Setting "Blood trails": each place's cloud hangs BloodTrailCloudOverFloor voxels over its
/// floor, at most BloodTrailCloudOpacity opaque and BloodTrailCloudScale of a frame big, from BloodTrailCloudFull of blood (a
/// place's blood: see FirstPerson::bleed), at the least BloodTrailCloudLeast of that.
const float BloodCloudOpacity = 0.75f, BloodTrailCloudOpacity = 0.5f, BloodTrailCloudFull = 20.0f, BloodTrailCloudLeast = 0.35f;
const double BloodCloudScaleFrom = 0.3, BloodCloudScaleTo = 1.3, BloodTrailCloudOverFloor = 7.0, BloodTrailCloudScale = 1.0;
const int BloodCloudBurstPuffs = 24, BloodCloudHitPuffs = 3;
/// Under water: a blood cloud is drawn with the smoke's frames for BloodCloudSmoke of smoke (thick, so its body isn't a few dots).
const int BloodCloudSmoke = 10;
const float BloodCloudBurstLifeLeast = 7.0f, BloodCloudBurstLifeMost = 11.0f, BloodCloudHitLifeLeast = 4.0f, BloodCloudHitLifeMost = 7.0f;
/// On land a body bursting (setting "Obliteration") puffs out BloodSplashPuffs a tile of the same clouds where it stood, flung
/// out and slowed at once, gone within BloodSplashLifeLeast to BloodSplashLifeMost seconds (see burstPieces).
/// They are in the blood's middle colour BloodSplashBrighter as bright, or brighter, till its brightest channel is
/// BloodSplashLeastTop: a dark blood's cloud read grey against the ground and the sky (a tester, GitHub issue #291, of Final
/// Mod Pack's sectoids, whose blood is a dark green: "Blood cloud APPEARS to be grey").
const int BloodSplashPuffs = 32;
const float BloodSplashLifeLeast = 0.35f, BloodSplashLifeMost = 0.6f;
const double BloodSplashBrighter = 1.7, BloodSplashLeastTop = 160.0;
/// ... drawn see-through, the sky showing through it (the owner: "The cloud should be more translucent"), and growing faster
/// than the clouds of blood in water (see drawSeeThroughSmoke): BloodSplashOpacity at most, from BloodSplashScaleFrom of the
/// smoke's size to BloodSplashScaleTo, full within BloodSplashIn of its life (the owner: "The visceral obliteration cloud
/// should be blood colour. And appear and dissipate quite quickly").
const float BloodSplashOpacity = 0.75f, BloodSplashIn = 0.12f;
/// ... its smoke's darker pixels no darker than BloodSplashLeastShare of the blood's colour: darker still, the palette's
/// nearest colours were no longer the blood's hue (a green cloud went navy and grey over the sky).
const double BloodSplashLeastShare = 0.75;
const double BloodSplashScaleFrom = 0.6, BloodSplashScaleTo = 1.3;
/// A machine bursting (setting "Obliteration") throws MachineBurstSparks sparks a tile, and MachineBurstSmoke puffs of smoke
/// (see burstPieces).
const int MachineBurstSparks = 45, MachineBurstSmoke = 12;
/// A burst's body (the owner: "Make the whole obliteration visceral"): ObliterationGoreShare of its pieces are meat, in its
/// blood's shades ObliterationGoreDarker darker, and one piece in ObliterationDripEvery drips ObliterationDrips drops of its
/// blood behind it as it flies, each ObliterationDripLag slower; a body that bleeds sprays ObliterationSprayDrops drops a
/// tile. A burst within LensBurstReach voxels before the eye spatters the view (setting "Blood on the lens", see
/// drawHurt): LensDropsLeast drops at the reach's end, LensDropsMost at the eye, for LensDropLifeLeast to LensDropLifeMost ms.
const float ObliterationGoreShare = 0.33f, ObliterationDripLag = 0.09f;
const int ObliterationGoreDarker = 2, ObliterationDripEvery = 4, ObliterationDrips = 2, ObliterationSprayDrops = 200;
const float LensBurstReach = 48.0f;
/// ... and a kill as close as the next tile (one of a unit that bleeds, by a blow or a hit that takes its health, not stun:
/// a blade, a fist, a gun's muzzle at it) spatters it with LensKillShare of the drops a burst there throws; a shot of which
/// LensPelletsLeast pellets or more meet a unit that bleeds as close as LensPelletTiles tiles, with LensPelletShare (a
/// tester, GitHub issue #300: "blood spray on lens for melee kills (or any bleeding causing kill in directly adjacent tile)
/// ... OR multi shot weapons (shotguns) within 2 tiles ... if 3 or more pellets connect").
const float LensKillShare = 0.6f, LensPelletShare = 0.45f;
const int LensPelletsLeast = 3, LensKillTiles = 1, LensPelletTiles = 2;
/// Setting "Blood trails": a hit's thrown drops fall as these, voxels per second squared (see throwBlood).
const float BloodThrownGravity = 160.0f;
const int LensDropsLeast = 8, LensDropsMost = 40;
const Uint32 LensDropLifeLeast = 1600, LensDropLifeMost = 2400;

/**
 * Watches the units for hits and kills, once a frame, by their health, their stun and whether
 * they are out (unconscious or dead) compared with the last frame. A hit unit flinches back from
 * the camera and flashes (see drawUnits; a downed one's body flashes, see drawFloorItems); one in
 * sight sprays blood (or sparks, from machines), a downed one from its body on the floor; and an
 * enemy hit, downed or killed in sight marks the crosshair (the hitmarker). (A player, GitHub
 * issue #74: units already down showed nothing when hit; and a knocked-out unit mostly takes
 * stun, which counts as a hit now, for standing units too.)
 */
extern int WatchedAlone; // (FirstPersonViewTerrain.cpp: the developer's camera on one unit)
static bool bleedsWhenBurst(const RuleFirstPerson &rules, const BattleUnit *unit);

void FirstPersonView::watchUnits()
{
	typedef FirstPersonParticles Particles;
	const Uint32 now = SDL_GetTicks();
	for (BattleUnit *unit : *_save->getUnits())
	{
		// A unit not watched yet: just remember how it is.
		const bool isOut = unit->isOut();
		auto found = _watchedUnits.find(unit);
		if (found == _watchedUnits.end())
		{
			// A fall already in progress belongs to the previous view too.
			const bool falling = !isOut && unit->getStunlevel() >= unit->getHealth();
			_watchedUnits.emplace(unit, UnitWatch{ unit->getHealth(), unit->getStunlevel(), isOut, unit->getStatus() == STATUS_DEAD, 0, { 0.0f, 0.0f }, falling });
			continue;
		}
		// Did it lose health or take stun, go down (knocked out or killed) or die where it lay,
		// since the last frame? And was it hit (see noteHit), and did a hit wound it? A flinch is a hit's, and blood or
		// sparks are a wounding hit's: not stun alone, nor what takes health without a hit, drowning, heat, cold, fire, the
		// game's bleeding (a player, GitHub issue #301: "underwater piratez stun, from drowning, causes bleeding lol ...
		// generally omitting bleeding in cases of no fatal damage, would be good practice?").
		UnitWatch &watch = found->second;
		const auto noted = _pelletHits.find(unit);
		const bool struck = noted != _pelletHits.end(), wounded = struck && noted->second > 0;
		const bool dead = unit->getStatus() == STATUS_DEAD;
		const bool wasDown = watch.out;
		const bool wasHit = unit->getHealth() < watch.health || unit->getStunlevel() > watch.stun;
		const bool killed = (isOut && !watch.out) || (dead && !watch.dead);
		// A blow that takes its health to nothing (or a standing one's stun up to its health) downs it: it marks the kill as it
		// lands, and the game's taking it down after (its fall, or none for one that burst, setting "Obliteration") marks
		// nothing more (a player, GitHub issue #300: a white mark, then a red one, for the one shot that burst it; the owner:
		// every kill so).
		const bool downingBlow = wasHit && (unit->getHealth() <= 0 || (!wasDown && unit->getStunlevel() >= unit->getHealth()));
		const bool markedAlready = killed && !wasHit && watch.killMarked;
		watch.health = unit->getHealth();
		watch.stun = unit->getStunlevel();
		watch.out = isOut;
		watch.dead = dead;
		if (!isOut && unit->getHealth() > 0 && unit->getStunlevel() < unit->getHealth())
		{
			watch.killMarked = false; // (up again)
		}
		if (!wasHit && !killed)
		{
			continue;
		}
		// Where it was hit: a standing unit's chest (the middle of its tiles, 60% of its height
		// up); one already down, its body, a little above the floor it lies on (none while it's
		// carried); and the level direction from the camera to it: dx, dy from the eye,
		// flatDistance their length. Seen: the unit in sight; a body, where the view draws it.
		float chest[3];
		bool seen;
		if (wasDown)
		{
			const BattleItem *body = nullptr;
			for (const BattleItem *item : *_save->getItems())
			{
				if (item->getUnit() == unit && item->getTile())
				{
					body = item;
					break;
				}
			}
			if (!body)
			{
				continue;
			}
			const Tile *bodyTile = body->getTile();
			const Position at = bodyTile->getPosition();
			chest[0] = at.x * 16.0f + 8.0f;
			chest[1] = at.y * 16.0f + 8.0f;
			chest[2] = at.z * 24.0f - bodyTile->getTerrainLevel() + BodySprayHeight;
			// (seen as the view draws it, on a tile seen before, as the map shows what lies there:
			// the game's sight may leave out a body just below a ledge the soldier stands on)
			seen = _tileViews[_save->getTileIndex(at)].discovered || bodyTile->getVisible() || _save->getDebugMode();
		}
		else
		{
			const Position tilePosition = unit->getPosition();
			const int unitSize = unit->getArmor()->getSize(); // tiles across: 1, or 2 for big units
			chest[0] = tilePosition.x * 16.0f + 8.0f * unitSize;
			chest[1] = tilePosition.y * 16.0f + 8.0f * unitSize;
			chest[2] = tilePosition.z * 24.0f + unit->getFloatHeight() + unit->getHeight() * 0.6f;
			seen = unit->getVisible() || _save->getDebugMode();
		}
		const float dx = chest[0] - (float)_eye[0], dy = chest[1] - (float)_eye[1];
		const float flatDistance = std::max(0.01f, std::sqrt(dx * dx + dy * dy));
		// A hit starts the flinch, pushing it away from the camera (straight above or below it, no
		// way across the map is away from the camera: none, see FirstPerson::unitViewRotation).
		if (wasHit && struck)
		{
			const bool straightAbove = flatDistance < 1.0f;
			watch.hitTick = now;
			watch.push[0] = straightAbove ? 0.0f : dx / flatDistance;
			watch.push[1] = straightAbove ? 0.0f : dy / flatDistance;
		}
		if (wounded && seen && unit != _cameraUnit && unit->isWoundable() && bloodInWater())
		{
			// Under water a hit on flesh clouds the water with its blood, drifting away from the camera (see bloodInWater).
			const std::vector<Uint8> &blood = bloodOf(unit);
			for (int puff = 0; puff < BloodCloudHitPuffs; ++puff)
			{
				Particles::Particle cloud;
				std::copy(chest, chest + 3, cloud.pos);
				const float speed = _particles.random(2.0f, 7.0f);
				cloud.vel[0] = dx / flatDistance * speed + _particles.random(-3.0f, 3.0f);
				cloud.vel[1] = dy / flatDistance * speed + _particles.random(-3.0f, 3.0f);
				cloud.vel[2] = _particles.random(-1.0f, 2.0f);
				cloud.age = 0; cloud.life = _particles.random(BloodCloudHitLifeLeast, BloodCloudHitLifeMost); cloud.gravity = -0.5f; cloud.drag = 0.8f;
				cloud.color = blood.empty() ? _colors.blood[1] : blood[std::min(blood.size() - 1, (size_t)(_particles.random() * blood.size()))];
				cloud.size = (Uint8)_particles.random(0.0f, 3.99f);
				cloud.kind = Particles::WISP; cloud.group = Particles::EFFECT;
				addImpactParticle(chest, cloud);
			}
		}
		else if (wounded && seen && unit != _cameraUnit)
		{
			// Blood or sparks, thrown away from the camera: 14 particles of two colours,
			// blood lit by the world, sparks shining by themselves, falling under gravity.
			const bool flesh = unit->isWoundable();
			const Uint8 sprayColors[2] = { flesh ? _colors.flareFire[0] : _colors.spark,
				flesh ? shadeColor(_colors.flareFire[0], 5) : _colors.fire[1] };
			for (int i = 0; i < 14; ++i)
			{
				Particles::Particle particle;
				std::copy(chest, chest + 3, particle.pos);
				const float speed = _particles.random(20, 60);
				particle.vel[0] = dx / flatDistance * speed + _particles.random(-15, 15);
				particle.vel[1] = dy / flatDistance * speed + _particles.random(-15, 15);
				particle.vel[2] = _particles.random(-5, 30);
				particle.age = 0; particle.life = _particles.random(0.3f, 0.8f); particle.gravity = 160; particle.drag = 0.8f;
				particle.color = sprayColors[i & 1]; particle.size = 2;
				particle.kind = flesh ? Particles::LIT : Particles::GLOW; particle.group = Particles::EFFECT;
				addImpactParticle(chest, particle);
			}
		}
		// Setting "Blood on the lens": a kill of a unit that bleeds in the next tile, a blow or a hit that takes its health (not
		// stun), or a shot of which LensPelletsLeast pellets met it, as close as LensPelletTiles (see LensKillShare). The
		// tiles counted from the one looked through to the unit's nearest; on the same level.
		if (Options::fpsObliterationLens && seen && _cameraUnit && unit != _cameraUnit && !wasDown && (!isObliterated(unit) || _obliterationFades.count(unit)))
		{
			const auto pellets = _pelletHits.find(unit);
			const int pelletCount = pellets != _pelletHits.end() ? pellets->second : 0;
			const bool closeKill = wounded && downingBlow && unit->getHealth() <= 0; // (the blow that takes its health, as it lands)
			if (closeKill || pelletCount >= LensPelletsLeast)
			{
				const Position at = unit->getPosition(), from = _cameraUnit->getPosition();
				const int size = std::max(1, unit->getArmor()->getSize());
				const int tilesX = std::max({ 0, at.x - from.x, from.x - (at.x + size - 1) }), tilesY = std::max({ 0, at.y - from.y, from.y - (at.y + size - 1) });
				const int tiles = std::max(tilesX, tilesY);
				const bool close = at.z == from.z && (closeKill ? tiles <= LensKillTiles : tiles <= LensPelletTiles);
				if (close && bleedsWhenBurst(_game->getMod()->getFirstPerson(), unit))
				{
					spatterLens(chest, splashColorOf(bloodOf(unit)), closeKill ? LensKillShare : LensPelletShare);
				}
			}
		}
		// An enemy hit, downed or killed in sight: the hitmarker on the crosshair (a kill marked once, see downingBlow).
		if (seen && unit->getFaction() == FACTION_HOSTILE && !markedAlready)
		{
			_hitMarkTick = now;
			_hitMarkKill = killed || downingBlow;
			watch.killMarked = watch.killMarked || _hitMarkKill;
		}
	}
	_pelletHits.clear(); // (this frame's: see noteHit)
}

/// Setting "Obliteration": how many pieces a body one tile big bursts into (a big unit's, of four tiles, four times as many).
const int ObliterationPieces = 300;
/// Setting "Obliteration": the particles a burst leaves the rest of the battle's effects at the least (it takes fewer
/// pieces when the system is that full).
const size_t ObliterationRoomKept = 1500;
/// Setting "Obliteration": the shade (within its colour's group) from which a picture's pixel is taken for its dark outline,
/// not for the body (see obliterateUnit).
const int OutlineShade = 13;

// Compare areas, not totals: a long animation must not outweigh one corpse.
// A pigment already worn in life must grow fourfold over its strongest frame.
const double BloodGroupLeast = 0.02, BloodLiveMost = 0.01, BloodGrowth = 4.0;
/// Setting "Obliteration": the colour of blood (see bloodGroup): a palette group whose middle shades (BloodShadesFrom to
/// BloodShadesTo) are mostly (BloodShadesLeast of them) at least BloodSaturationLeast saturated and BloodBrightnessLeast
/// bright, and not between BloodNotHueFrom and BloodNotHueTo degrees of hue (orange, gold and brown: skin, hair, cloth,
/// leather, fire); and all one colour, its hue within BloodHueSpreadMost degrees across them (counting each shade at
/// least BloodColouredLeast saturated and BloodHueBrightnessLeast bright). A colour of it under BloodColouredLeast
/// saturated (a ramp's whitish or greyish end) is no blood either.
const int BloodShadesFrom = 2, BloodShadesTo = 11, BloodShadesLeast = 6;
const double BloodSaturationLeast = 0.5, BloodBrightnessLeast = 0.25, BloodNotHueFrom = 12.0, BloodNotHueTo = 70.0;
const double BloodHueSpreadMost = 90.0, BloodColouredLeast = 0.3, BloodHueBrightnessLeast = 0.15;
/// Setting "Obliteration": a body bleeds one colour (see bloodOf). Of the corpse's colours of blood: red (a group within
/// BloodRedHueNear degrees of red's hue) when the living unit shows under BloodRedBodyMost of its pixels in that hue (it's
/// no red robe or hide); else the one whose hue (within BloodBodyHueNear degrees) the living unit shows least, its body's
/// colour being no blood; of two shown about as much (within BloodBodyShareTie of its pixels), the one the corpse shows more.
const double BloodRedHueNear = 15.0, BloodRedBodyMost = 0.25, BloodBodyHueNear = 30.0, BloodBodyShareTie = 0.02;

/**
 * A palette colour's hue (in degrees), saturation and brightness (each 0 to 1), as an artist's colour picker has them.
 * @param colour The colour.
 * @param hue, saturation, brightness Set to its own.
 */
static void colourHsv(const SDL_Color &colour, double &hue, double &saturation, double &brightness)
{
	const double r = colour.r / 255.0, g = colour.g / 255.0, b = colour.b / 255.0;
	const double most = std::max({ r, g, b }), least = std::min({ r, g, b }), range = most - least;
	brightness = most;
	saturation = most > 0.0 ? range / most : 0.0;
	if (range <= 0.0) { hue = 0.0; return; }
	hue = most == r ? 60.0 * std::fmod((g - b) / range + 6.0, 6.0) : most == g ? 60.0 * ((b - r) / range + 2.0) : 60.0 * ((r - g) / range + 4.0);
}

/**
 * Setting "Obliteration": whether a palette group is blood's colour (see the constants above): red, green, purple,
 * blue, but not the orange, gold, brown and pink of skin, hair and clothes, nor grey; and a group of one colour, as the
 * original games' battle palette has them all (Terror from the Deep's mixes colours in a group: it bleeds the game's red).
 * @param palette The palette.
 * @param group The group (a colour's index over 16).
 * @return True if it is.
 */
static bool bloodGroup(const SDL_Color *palette, int group)
{
	int bloodShades = 0;
	std::vector<double> hues;
	for (int shade = BloodShadesFrom; shade <= BloodShadesTo; ++shade)
	{
		double hue, saturation, brightness;
		colourHsv(palette[group * 16 + shade], hue, saturation, brightness);
		if (saturation >= BloodColouredLeast && brightness >= BloodHueBrightnessLeast) hues.push_back(hue);
		if (saturation >= BloodSaturationLeast && brightness >= BloodBrightnessLeast && !(hue >= BloodNotHueFrom && hue <= BloodNotHueTo)) ++bloodShades;
	}
	// (the hues' spread round the circle: the narrowest arc holding them all, measured from each in turn)
	double spread = 0.0;
	if (hues.size() > 1)
	{
		spread = 360.0;
		for (const double from : hues)
		{
			double low = 0.0, high = 0.0;
			for (const double hue : hues)
			{
				const double off = std::remainder(hue - from, 360.0);
				low = std::min(low, off);
				high = std::max(high, off);
			}
			spread = std::min(spread, high - low);
		}
	}
	return bloodShades >= BloodShadesLeast && spread <= BloodHueSpreadMost;
}

/**
 * Setting "Obliteration": the colours a body bleeds, read off its corpse's picture as the map draws it lying in its blood
 * (FLOOROB.PCK: a soldier's red, a Sectoid's, a Snakeman's or a Chryssalid's green; the owner: "the sectoid has green
 * blood so the overkill should sample particles from the dead body sprite! This should work also in 3D!"), whether its
 * body is a picture or of voxels: the corpse's pixels in the colour groups it shows and the living unit's sprite sheet
 * hardly does (see BloodGroupLeast), its dark outline left out. X-COM's: the armoured soldiers' red, the Sectoid's, the
 * Snakeman's and the Chryssalid's green, the Floater's purple; none on the soldier without armour (that corpse's red is
 * on the sheet too), so the game's red. Only colours of blood (see bloodGroup): the big mods draw many a corpse in
 * colours its living unit hardly shows (a shirt, a skin, a robe), and a body bled those, an XPiratez Humanist brown and
 * gold, X-COM's Ethereal its robe's gold and its lilac skin (a tester, GitHub issue #291: "Blood seems to occasionally
 * stain brown/ yellow?"). And one colour of them (see BloodRedHueNear): a corpse lying in its blood shows its body's colours
 * too, and Final Mod Pack's Salamandron, green in red blood, bled both. Where the map's corpse shows none, a unit of a race
 * (not a soldier) bleeds what the corpse's inventory picture shows by the same rules. Found once for an armour and corpse,
 * and kept for the battle.
 * @param armor The unit's armour (its sprite sheet: the living unit), or null.
 * @param corpses Its corpse's parts (a big unit's four).
 * @param race The unit's race (Unit::getRace; none for a soldier), for a colour the mod names by race (see below).
 * @return The blood's shades, each as often as the corpse shows it; empty for none found (the game's red, then).
 */
const std::vector<Uint8> &FirstPersonView::bloodOf(const Armor *armor, const std::vector<const RuleItem*> &corpses, const std::string &race)
{
	const auto key = std::make_tuple(armor, corpses.empty() ? (const RuleItem*)nullptr : corpses.front(), race);
	auto found = _bloodColors.find(key);
	if (found != _bloodColors.end())
	{
		return found->second;
	}
	std::vector<Uint8> &blood = _bloodColors[key];
	// (named in the mod's table `blood:`: the palette's colour nearest the one it gives, and the shades round it in its group;
	// by its armour, else by its race: a mod's unit of one of the original games' races in armour of its own bleeds as that
	// race, Final Mod Pack's Mutons orange, not the purple of their armour on the corpse, GitHub issue #300)
	const RuleFirstPerson &rules = _game->getMod()->getFirstPerson();
	const RuleFirstPerson::Blood *named = armor ? rules.getBlood(armor->getType()) : nullptr;
	if (!named || named->color.empty())
	{
		const RuleFirstPerson::Blood *byRace = rules.getBloodByRace(race);
		if (byRace && !byRace->color.empty()) named = byRace;
	}
	if (named && !named->color.empty())
	{
		if (const SDL_Color *palette = getPalette())
		{
			int nearest = 1, nearestDistance = INT_MAX;
			for (int color = 1; color < 256; ++color)
			{
				const int dr = palette[color].r - named->color[0], dg = palette[color].g - named->color[1], db = palette[color].b - named->color[2];
				const int distance = dr * dr + dg * dg + db * db;
				if (distance < nearestDistance) { nearestDistance = distance; nearest = color; }
			}
			for (int shade = -1; shade <= 2; ++shade)
			{
				// (within its run of shades: a mixed group's next shade may be another colour, see SceneColors::runDarkest)
				const int color = nearest + shade;
				if (color > 0 && color < 256 && color >> 4 == nearest >> 4 && (color & 15) >= _colors.runLightest[nearest] && (color & 15) <= _colors.runDarkest[nearest])
				{
					blood.push_back((Uint8)color);
				}
			}
		}
		for (const Uint8 color : blood) flagBlood(color);
		return blood;
	}
	SurfaceSet *floorSprites = _game->getMod()->getSurfaceSet("FLOOROB.PCK", false);
	SurfaceSet *sheet = armor ? _game->getMod()->getSurfaceSet(armor->getSpriteSheet(), false) : nullptr;
	if (!floorSprites || !sheet)
	{
		return blood;
	}
	const SDL_Color *palette = getPalette();
	if (!palette)
	{
		return blood;
	}
	// (the living unit's colours by group, and by hue: its coloured pixels, see BloodBodyHueNear)
	int liveCounts[16] = {}, live = 0, liveHues[360] = {};
	double peak[16] = {};
	for (int frame = 0; frame < (int)sheet->getTotalFrames(); ++frame)
	{
		const Surface *picture = sheet->getFrame(frame);
		int frameCounts[16] = {}, area = 0;
		for (int y = 0; picture && y < picture->getHeight(); ++y)
			for (int x = 0; x < picture->getWidth(); ++x)
			{
				const Uint8 color = picture->getPixel(x, y);
				if (!color) continue;
				++frameCounts[color >> 4];
				++area;
				++liveCounts[color >> 4];
				++live;
				double hue, saturation, brightness;
				colourHsv(palette[color], hue, saturation, brightness);
				if (saturation >= BloodColouredLeast && brightness >= BloodHueBrightnessLeast) ++liveHues[std::min(359, (int)hue)];
			}
		if (area)
		{
			for (int group = 0; group < 16; ++group)
				peak[group] = std::max(peak[group], (double)frameCounts[group] / area);
		}
	}
	// A pale ramp can also mean skin or a uniform. Use its dark violet
	// shades only when the independent inventory art shows the same stain.
	auto violet = [&](Uint8 colour)
	{
		double hue, saturation, brightness;
		colourHsv(palette[colour], hue, saturation, brightness);
		return hue >= 300.0 && hue <= 330.0 && saturation >= BloodSaturationLeast && brightness >= BloodHueBrightnessLeast;
	};
	auto inventoryConfirms = [&](int group)
	{
		const SurfaceSet *set = _game->getMod()->getSurfaceSet("BIGOBS.PCK", false);
		if (!set) return false;
		int area = 0, matches = 0;
		for (const RuleItem *corpse : corpses)
		{
			if (!corpse || corpse->getBigSprite() < 0) continue;
			const Surface *image = set->getFrame(corpse->getBigSprite());
			for (int y = 0; image && y < image->getHeight(); ++y)
			for (int x = 0; x < image->getWidth(); ++x)
			{
				const Uint8 colour = image->getPixel(x, y);
				if (!colour || (colour & 15) >= OutlineShade) continue;
				++area;
				if ((colour >> 4) == group && violet(colour)) ++matches;
			}
		}
		return area && matches >= 0.1 * area;
	};
	// (read off a corpse's pictures: as the map draws it lying (FLOOROB.PCK); big: its inventory picture (BIGOBS.PCK))
	auto readCorpse = [&](SurfaceSet *pictures, bool big)
	{
		std::vector<Uint8> dead;
		int deadCounts[16] = {};
		for (const RuleItem *corpse : corpses)
		{
			const int index = !corpse ? -1 : big ? corpse->getBigSprite() : corpse->getFloorSprite();
			const Surface *picture = pictures && index >= 0 ? pictures->getFrame(index) : nullptr;
			for (int y = 0; picture && y < picture->getHeight(); ++y)
				for (int x = 0; x < picture->getWidth(); ++x)
				{
					const Uint8 color = picture->getPixel(x, y);
					if (!color || (color & 15) >= OutlineShade) continue;
					dead.push_back(color);
					++deadCounts[color >> 4];
				}
		}
		if (!live || dead.empty())
		{
			return;
		}
		bool candidate[16] = {}, newColour[16] = {}, mixed[16] = {};
		for (int group = 0; group < 16; ++group)
		{
			const double share = (double)deadCounts[group] / dead.size();
			newColour[group] = liveCounts[group] < BloodLiveMost * live;
			if (share < BloodGroupLeast) continue;
			const bool grew = share >= BloodGrowth * peak[group] && !armor->getBleedImmune(false) && armor->allowsMoving();
			candidate[group] = (newColour[group] || grew) && bloodGroup(palette, group);
			if (!candidate[group] && !big && newColour[group])
			{
				// #368. A mixed palette ramp is weaker evidence. Reject skin
				// tones and isolated dark outlines in either picture.
				int dark = 0;
				for (Uint8 colour : dead)
					if ((colour >> 4) == group && violet(colour)) ++dark;
				mixed[group] = dark * 2 >= deadCounts[group] && inventoryConfirms(group);
			}
		}
		int bloodCounts[16] = {};
		for (const Uint8 color : dead)
		{
			const int group = color >> 4;
			if (!candidate[group] && !(mixed[group] && violet(color))) continue;
			double hue, saturation, brightness;
			colourHsv(palette[color], hue, saturation, brightness);
			if (saturation >= BloodColouredLeast)
			{
				blood.push_back(color);
				++bloodCounts[group];
			}
		}
		// One colour (a tester, GitHub issue #291: Final Mod Pack's Salamandron, a green body lying in red blood, bled "green, AND
		// red ... it should be picking only 1 color"): red, people and most beasts lying in red blood, unless the living unit is
		// red; else the group whose hue the living unit shows least (see BloodRedHueNear, BloodBodyHueNear).
		// Prefer a genuinely new colour over more of an existing one.
		bool anyNew = false;
		for (int group = 0; group < 16; ++group)
			if (bloodCounts[group] && newColour[group]) anyNew = true;
		int chosen = -1, red = -1;
		double chosenShare = 0.0;
		auto liveNear = [&](double hue, double near)
		{
			int count = 0;
			for (int at = 0; at < 360; ++at)
			{
				if (std::abs(std::remainder(at - hue, 360.0)) <= near) count += liveHues[at];
			}
			return (double)count / live;
		};
		for (int group = 0; group < 16; ++group)
		{
			if (!bloodCounts[group] || (anyNew && !newColour[group])) continue;
			// (the group's hue: the mean round the circle of its coloured middle shades)
			double sine = 0.0, cosine = 0.0;
			for (int shade = BloodShadesFrom; shade <= BloodShadesTo; ++shade)
			{
				double hue, saturation, brightness;
				colourHsv(palette[group * 16 + shade], hue, saturation, brightness);
				if (saturation < BloodColouredLeast || brightness < BloodHueBrightnessLeast) continue;
				sine += std::sin(hue * Pi / 180.0);
				cosine += std::cos(hue * Pi / 180.0);
			}
			const double groupHue = std::atan2(sine, cosine) * 180.0 / Pi, share = liveNear(groupHue, BloodBodyHueNear);
			if (std::abs(groupHue) <= BloodRedHueNear && liveNear(groupHue, BloodRedHueNear) < BloodRedBodyMost && (red < 0 || bloodCounts[group] > bloodCounts[red]))
			{
				red = group;
			}
			if (chosen < 0 || share < chosenShare - BloodBodyShareTie || (share <= chosenShare + BloodBodyShareTie && bloodCounts[group] > bloodCounts[chosen]))
			{
				chosen = group;
				chosenShare = share;
			}
		}
		if (red >= 0)
		{
			chosen = red;
		}
		if (chosen >= 0 && bloodCounts[chosen] < (int)blood.size())
		{
			blood.erase(std::remove_if(blood.begin(), blood.end(), [&](Uint8 color) { return color >> 4 != chosen; }), blood.end());
		}
	};
	readCorpse(floorSprites, false);
	// (the map's corpse showing no blood: what its inventory picture shows, the corpse lying on the ground of the inventory,
	// by the same rules (the owner's ruling on a tester's "match blood present in corpse object", GitHub issue #300). Not
	// a soldier's (no race): TFTD's divers' corpses show their suits' sea green there, which their living sheets hardly do)
	if (blood.empty() && !race.empty()) readCorpse(_game->getMod()->getSurfaceSet("BIGOBS.PCK", false), true);
	for (const Uint8 color : blood) flagBlood(color);
	return blood;
}

/**
 * A unit's blood (see bloodOf above): by its armour, its corpse and its race (a soldier has none).
 */
const std::vector<Uint8> &FirstPersonView::bloodOf(const BattleUnit *unit)
{
	return bloodOf(unit->getArmor(), unit->getArmor()->getCorpseBattlescape(), unit->getUnitRules() ? unit->getUnitRules()->getRace() : std::string());
}

/**
 * A blood's colour so many shades darker (by the light, the distance, a stain's middle), no darker than its run of shades
 * goes (SceneColors::runDarkest): the last shade of its group that is still its colour. A group of one colour, X-COM's red,
 * runs to its darkest, as shadeColor has it; Terror from the Deep's red in its mixed group 0 stops at shade 13, before the
 * group's bright red and black.
 * @param color The blood's colour.
 * @param shades How many shades darker.
 * @return The colour.
 */
Uint8 FirstPersonView::bloodShaded(Uint8 color, int shades) const
{
	if (shades <= 0) return color;
	return (Uint8)((color & 0xF0) | std::min<int>(_colors.runDarkest[color], (color & 15) + shades));
}

/**
 * Setting "Obliteration": whether a unit's body bleeds as it bursts, or throws sparks and smoke: flesh, unless it is a
 * vehicle (a hull: tanks, hover tanks, the Cyberdisc, TFTD's tanks, turrets; see FirstPerson::hullLayBack) or its armour
 * is named immune to bleeding (the big mods' robots and drones). (Not the game's own test, BattleUnit::isWoundable: without
 * the option that makes aliens bleed it takes every alien for one that doesn't, and a Sectoid burst into sparks.) The game
 * makes every armour bigger than one tile immune by its size (Armor::load), so every big unit is a machine here unless its
 * ruleset says `bleedImmune: false` or the table `blood:` says it bleeds: the original games' big creatures are named
 * there (GitHub issue #300: the Reaper burst into sparks); the big mods' big machines on a walker's routine (XPiratez's
 * tanks, bikes, turrets) say nothing and stay machines.
 * @param unit The unit.
 * @return True for flesh.
 */
static bool bleedsWhenBurst(const RuleFirstPerson &rules, const BattleUnit *unit)
{
	// (as the mod's table `blood:` names its armour, else a hull, a tank's, or bleed-immune armour bursts as a machine)
	const RuleFirstPerson::Blood *named = rules.getBlood(unit->getArmor()->getType());
	if (named && named->bleeds >= 0) return named->bleeds == 1;
	const RuleFirstPerson::Blood *byRace = unit->getUnitRules() ? rules.getBloodByRace(unit->getUnitRules()->getRace()) : nullptr;
	if (byRace && byRace->bleeds >= 0) return byRace->bleeds == 1;
	return FirstPerson::hullLayBack(unit) <= 0.0 && !unit->getArmor()->getBleedImmune(false);
}

// #335. Record the aftermath without spawning particles, touching the lens,
// suppressing a cry or asking an unseen unit to compose its sprite. Never
// disclose the position of a surviving unit through a deferred hit effect.
void FirstPersonView::unseenAftermath(const BattleUnit *unit, const Tile *tile, bool soft, bool lying)
{
	if (!Options::fpsObliterationGore || !_save || !tile) return;
	if (unit && (unit->getHealth() > 0 || !bleedsWhenBurst(_save->getMod()->getFirstPerson(), unit))) return;
	// In classic ISO this view may never have drawn its first frame.
	if (!_colors.blood[1]) updateColors();
	if (bloodInWater()) return;
	const int size = lying || !unit ? 1 : std::max(1, unit->getArmor()->getSize());
	Uint8 color = _colors.blood[1];
	if (unit && _game)
	{
		const auto &blood = bloodOf(unit);
		if (!blood.empty()) color = blood[blood.size() / 2];
	}
	floorResidue(tile, size, color, GorePoolRadius * size * (soft ? 0.65f : 1.0f), soft ? 8 : 16);
}

// Land on the supporting floor. Both kinds of residue use the existing
// save format and only become visible when the squad sees the tile.
void FirstPersonView::floorResidue(const Tile *tile, int size, Uint8 color, float radius, int drops)
{
	while (tile && tile->getPosition().z > 0 && tile->hasNoFloor(_save)) tile = _save->getBelowTile(tile);
	if (!tile) return;
	const Position at = tile->getPosition();
	const float floor = at.z * 24.0f + std::clamp(-tile->getTerrainLevel(), 0, 23);
	const float point[3] = { at.x * 16.0f + size * 8.0f, at.y * 16.0f + size * 8.0f, floor };
	addGore(point, color, radius, 4, true);
	if (!drops) return; // Acid leaves a pool alone.

	// #420. Trace a few short splashes straight to their resting places.
	// Use live terrain: a hidden view's last snapshot may predate the blast
	// (or never have existed). A closed door catches drops on its near face.
	const float from[3] = { point[0], point[1], floor + 6.0f };
	// A golden-angle spiral with uneven radii. No gameplay or particle RNG.
	for (int i = 0; i < drops; ++i)
	{
		const float angle = (i + at.x + 3 * at.y) * 2.399963f;
		const float reach = size * (4.5f + (i * 5 % 9));
		float end[3] = { point[0] + reach * std::cos(angle), point[1] + reach * std::sin(angle), floor };
		// The map boundary stops blood trails, but has no wall to stain.
		if (end[0] < 0 || end[1] < 0 || end[0] >= _save->getMapSizeX() * 16 || end[1] >= _save->getMapSizeY() * 16) continue;
		const int face = FirstPerson::clipBloodLanding(_save, from, end);
		if (face == FirstPersonParticles::Inside) continue;
		// Keep the evidence on the casualty's floor, out of neighbouring
		// visible tiles. A splash against a wall belongs to the near side.
		if (face >= 0 && (face & 1)) end[face / 2] -= 0.125f;
		// Stains are saved to eighths of a voxel. Rounding onto the next
		// tile would make the wrong room control discovery at a doorway.
		const float limit = size * 8.0f - 0.125f;
		if (std::abs(end[0] - point[0]) > limit || std::abs(end[1] - point[1]) > limit) continue;
		addGore(end, color, 1.0f + 0.25f * (i % 3), face < 0 ? 4 : face, true);
	}
}

/**
 * A blood's colour for its clouds and the lens (setting "Obliteration", "Blood on the lens"): its middle colour, brighter
 * (BloodSplashBrighter), the palette's nearest: a cloud of a dark blood read grey against the sky. Never past the brightest
 * channel's full, where the others would go on and the hue turn: an orange cloud went yellow.
 * @param blood The blood's shades (see bloodOf), empty for the game's red.
 * @return The colour.
 */
Uint8 FirstPersonView::splashColorOf(const std::vector<Uint8> &blood) const
{
	Uint8 splashColor = blood.empty() ? _colors.blood[1] : blood[blood.size() / 2];
	if (const SDL_Color *palette = getPalette(); palette && !_nearestRgb.empty())
	{
		const SDL_Color &from = palette[splashColor];
		const int top = std::max({ 1, (int)from.r, (int)from.g, (int)from.b });
		const double brighter = std::min(255.0 / top, std::max(BloodSplashBrighter, BloodSplashLeastTop / top));
		auto fiveBits = [brighter](int channel) { return std::clamp((int)std::lround(channel * brighter * 31.0 / 255.0), 0, 31); };
		splashColor = _nearestRgb[(fiveBits(from.r) << 10) | (fiveBits(from.g) << 5) | fiveBits(from.b)];
	}
	return splashColor;
}

/**
 * Setting "Blood on the lens": blood close before the eye spatters the view, more the closer, round where it is on the view,
 * the bigger drops running down (see drawHurt): a body bursting (setting "Obliteration"), a kill or a shotgun's pellets
 * close by (see watchUnits). Only blood the eye sees: no wall, floor or ceiling between (a burst in the next room, seen by
 * another soldier, left blood on this one's view). Not in 3DIso.
 * @param middle Where the blood is, in voxels.
 * @param splashColor Its colour (see splashColorOf).
 * @param share Of the drops a burst there throws, how many (a burst's 1).
 */
void FirstPersonView::spatterLens(const float middle[3], Uint8 splashColor, float share)
{
	if (_iso || _isoTurned || !_save || (int)_tileViews.size() != _save->getMapSizeXYZ())
	{
		return;
	}
	const double world[3] = { middle[0], middle[1], middle[2] };
	const double dx = world[0] - _eye[0], dy = world[1] - _eye[1], dz = world[2] - _eye[2];
	const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
	double screenX = 0.0, screenY = 0.0, depth = 0.0;
	if (distance >= LensBurstReach || !projectToScreen(world, screenX, screenY, depth) || getWidth() <= 0 || getHeight() <= 0)
	{
		return;
	}
	float eye[3] = { (float)_eye[0], (float)_eye[1], (float)_eye[2] };
	if (FirstPersonParticles::clip(middle, eye, [this](int x, int y, int z) { return solidVoxel(x, y, z); })
		!= FirstPersonParticles::Clear) return;
	const float closeness = 1.0f - (float)distance / LensBurstReach;
	const int drops = std::max(1, (int)std::lround((LensDropsLeast + (LensDropsMost - LensDropsLeast) * closeness) * share));
	const Uint32 now = SDL_GetTicks();
	auto bellAround = [&](float spread) { return (_particles.random() + _particles.random() + _particles.random() - 1.5f) * spread; };
	for (int drop = 0; drop < drops; ++drop)
	{
		LensDrop lens;
		lens.x = std::clamp((float)(screenX / getWidth()) + bellAround(0.35f), 0.02f, 0.98f);
		lens.y = std::clamp((float)(screenY / getHeight()) + bellAround(0.3f), 0.02f, 0.95f);
		lens.r = _particles.random(0.008f, 0.04f) * (0.7f + 0.6f * closeness);
		lens.speed = lens.r > 0.02f ? _particles.random(0.03f, 0.1f) : 0.0f;
		lens.start = now;
		lens.life = (Uint32)_particles.random((float)LensDropLifeLeast, (float)LensDropLifeMost);
		lens.rim = splashColor;
		lens.inner = bloodShaded(splashColor, 3);
		_lensDrops.push_back(lens);
	}
}

/**
 * Setting "Blood trails": a hit's blood thrown off the unit (see FirstPerson::bleedHit, where its drops land): a drop for
 * each, flying from its chest (a body's, from where it lies) to where it lands, falling as the other drops do, with two
 * smaller ones beside it a little slower or faster and to a side; in its blood's colours. Only one the squad sees, and
 * none under water (its blood clouds the water there, see bloodInWater) or with particles off.
 * @param unit The unit hit.
 * @param landings Where its drops land, in voxels (x, y: the floor's height is the world's).
 * @param count How many.
 */
void FirstPersonView::throwBlood(const BattleUnit *unit, const float landings[][2], int count)
{
	typedef FirstPersonParticles Particles;
	if (!unit || count <= 0 || !_particlesOn || Options::fpsParticles == 0 || bloodInWater() || unit == _cameraUnit
		|| (!unit->getVisible() && !_save->getDebugMode()))
	{
		return;
	}
	const Position at = unit->getPosition();
	const int size = std::max(1, unit->getArmor()->getSize());
	const Tile *tile = _save->getTile(at);
	const float floor = at.z * 24.0f - (tile ? tile->getTerrainLevel() : 0);
	const float chest[3] = { at.x * 16.0f + 8.0f * size, at.y * 16.0f + 8.0f * size,
		unit->isOut() ? floor + BodySprayHeight : at.z * 24.0f + unit->getFloatHeight() + unit->getHeight() * 0.6f };
	// (as long as a fall from the chest takes; the way across that long to land where it lands)
	const float fall = std::sqrt(2.0f * std::max(1.0f, chest[2] - floor) / BloodThrownGravity);
	const std::vector<Uint8> &blood = bloodOf(unit);
	for (int k = 0; k < count; ++k)
	{
		for (int drop = 0; drop < 3; ++drop)
		{
			Particles::Particle particle;
			std::copy(chest, chest + 3, particle.pos);
			const float pace = drop == 0 ? 1.0f : _particles.random(0.75f, 1.2f), aside = drop == 0 ? 0.0f : _particles.random(-0.25f, 0.25f);
			const float across = (landings[k][0] - chest[0]) / fall, along = (landings[k][1] - chest[1]) / fall;
			particle.vel[0] = (across - along * aside) * pace;
			particle.vel[1] = (along + across * aside) * pace;
			particle.vel[2] = _particles.random(0.0f, 6.0f);
			particle.age = 0.0f; particle.life = fall + _particles.random(0.3f, 0.6f); particle.gravity = BloodThrownGravity; particle.drag = 0.0f;
			particle.color = blood.empty() ? _colors.blood[drop & 1] : blood[std::min(blood.size() - 1, (size_t)(_particles.random() * blood.size()))];
			particle.size = (Uint8)(drop == 0 ? _particles.random(3.0f, 4.99f) : _particles.random(2.0f, 3.99f));
			particle.kind = Particles::CHUNK; particle.group = Particles::EFFECT;
			addImpactParticle(chest, particle);
		}
	}
}

/**
 * Setting "Obliteration": a unit taken beyond the game's own overkill, its rule for a unit that leaves no corpse (see
 * FirstPersonMode::unitObliterated), bursts into the pieces of its body as the view draws it: the cubes of its voxel body
 * (setting "Voxel units"), turned as it faces; else the pixels of its picture on its card, turned to the eye as drawn,
 * given a little depth. Each piece keeps its colour (a head's pieces are skin and hair, a Muton's green), charred as the
 * map chars it; see burstPieces for how they fly. One out of the squad's sight, or the one looked through, shows nothing,
 * and with particles off nothing flies; the one looked through bursts when asked, once its camera's picture is held
 * (see FirstPersonMode::deathCam). It isn't drawn again either way (see isObliterated): the game takes it down and
 * leaves no body, as on the map.
 * @param unit The unit.
 * @param away The way the pieces fly: away from the side struck (see FirstPersonMode::unitObliterated).
 * @param burn How much the hit chars them: the map's burn, 0 to 16 shades.
 * @param hot Fire, a laser or plasma: what it chars glows as it flies.
 * @param blast A blast's (they fly harder).
 * @param effects The 3D view shows: the pieces fly.
 * @param lookedThrough The one looked through bursts too.
 */
bool FirstPersonView::obliterateUnit(BattleUnit *unit, const float away[3], int burn, bool hot, bool blast, bool effects, bool lookedThrough)
{
	_obliterated.insert(unit);
	if (!effects || !_particlesOn || Options::fpsParticles == 0)
	{
		if (_save) unseenAftermath(unit, _save->getTile(unit->getPosition()), false, false);
		return false;
	}
	if (unit == _cameraUnit && !lookedThrough) return false;
	const int size = unit->getArmor()->getSize();
	if (!lookedThrough && !unit->getVisible() && !_save->getDebugMode())
	{
		// #401. A blind shot can hit a concealed unit on a floor the squad
		// can see. Show the impact there without drawing the hidden sprite.
		// A remembered tile alone still gets only the deferred stain (#335).
		const Position at = unit->getPosition();
		const Tile *tile = _save->getTile(at);
		if (!tile || tile->getVisible() <= 0 || !tile->isDiscovered(O_FLOOR) || unit->getHealth() > 0)
		{
			unseenAftermath(unit, tile, false, false);
			return false;
		}
		const float floor = at.z * 24.0f - tile->getTerrainLevel();
		const float middle[3] = { at.x * 16.0f + 8 * size, at.y * 16.0f + 8 * size,
			floor + unit->getFloatHeight() + unit->getHeight() * 0.5f };
		const bool flesh = bleedsWhenBurst(_save->getMod()->getFirstPerson(), unit);
		static const std::vector<Uint8> noBlood;
		burstPieces({}, middle, away, burn, hot, blast, flesh, size, _game && flesh ? bloodOf(unit) : noBlood, floor);
		return true;
	}
	const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	double feet[3];
	double lift = 0.0;
	std::vector<BodyPiece> pieces;
	bodyPieces(unit, ObliterationPieces * size * size, pieces, feet, lift);
	const float middle[3] = { (float)feet[0], (float)feet[1], (float)(feet[2] + 0.5 * unit->getHeight() * unitScale) };
	_burstLookedThrough = lookedThrough;
	burstPieces(pieces, middle, away, burn, hot, blast, bleedsWhenBurst(_game->getMod()->getFirstPerson(), unit), size, bloodOf(unit), (float)(feet[2] - lift));
	_burstLookedThrough = false;
	return true;
}

/**
 * Setting "Obliteration" in 3DIso without its 3D effects (the key "3DIso: 3D effects"): no pieces fly there, and the unit
 * vanished at once as it was hit, its death cry heard after (a player, GitHub issue #300: "with effects off, the unit
 * instantly vanishes, followed by death scream. Instead it should do OXCE death animation while fading black / red /
 * green and fading mid scream, just so theres a placeholder when 3d doesn't work"; the owner: as in first person). Now the
 * game's own death plays on (its turn to the screen and its fall, burning black as the map burns it): from the hit a
 * growing share of its pixels in its burst's colour over ObliterationTintMs (as its pieces would go, see burstPieces: one
 * that bleeds its blood's, each pixel keeping its shade; a machine, or a body fire, a laser or plasma charred through,
 * black), and over its fall the rest of it going, dithered, gone as it lands (see obliterationFading); its death cry,
 * which starts with the fall, fades out with it (see FirstPersonMode::deathCryPlayed). Then it isn't drawn, as one blown
 * apart; the game leaves no body.
 * @param unit The unit.
 * @param burn How much the hit chars it, 0 to 16 shades (the map's burn, see FirstPersonMode::unitObliterated).
 * @param hot Fire, a laser or plasma.
 */
void FirstPersonView::fadeObliterated(const BattleUnit *unit, int burn, bool hot)
{
	_obliterated.insert(unit);
	const bool flesh = bleedsWhenBurst(_game->getMod()->getFirstPerson(), unit) && !(hot && burn >= 16);
	Uint8 tint = _colors.tapeBlack;
	if (flesh)
	{
		const std::vector<Uint8> &blood = bloodOf(unit);
		tint = blood.empty() ? _colors.blood[0] : blood.front();
	}
	_obliterationFades[unit] = { SDL_GetTicks(), tint, flesh };
}

/**
 * How long a unit blown apart has still to fade (see fadeObliterated), for its death cry to fade with it.
 * @param unit The unit.
 * @return Milliseconds (0: over), or -1 if it never faded.
 */
int FirstPersonView::obliterationFadeLeft(const BattleUnit *unit) const
{
	const auto fade = _obliterationFades.find(unit);
	if (fade == _obliterationFades.end()) return -1;
	// (from its fall's start: as noted, or now, as it falls from now on; one not falling yet, from when it will fade anyway)
	const Uint32 now = SDL_GetTicks();
	const Uint32 from = fade->second.fallStart ? fade->second.fallStart
		: unit->getStatus() == STATUS_COLLAPSING ? now : std::max(now, fade->second.start + ObliterationFallWait);
	const Uint32 end = from + obliterationFallMs(unit);
	return end > now ? (int)(end - now) : 0;
}

/**
 * A unit's fall as the game plays it: its death frames, the game's animation step each (UnitDieBState::think).
 * @param unit The unit.
 * @return Milliseconds.
 */
Uint32 FirstPersonView::obliterationFallMs(const BattleUnit *unit)
{
	return (Uint32)std::max(1, unit->getArmor()->getDeathFrames()) * BattlescapeState::DEFAULT_ANIM_SPEED;
}

/**
 * Is a unit blown apart still fading out (see fadeObliterated)? It goes its burst's colour from the hit on, over
 * ObliterationTintMs; it fades out over its fall, from when it is first seen falling (the game's fall, or the one "Quick
 * deaths" plays), or ObliterationFallWait after the hit if it hasn't begun by then; once down it isn't drawn (it leaves
 * no body).
 * @param unit The unit.
 * @param now The time (SDL_GetTicks).
 * @param tinted Set to how far it has gone its burst's colour, 0 to 1.
 * @param gone Set to how far it has faded out, 0 to 1.
 * @return True while it fades.
 */
bool FirstPersonView::obliterationFading(const BattleUnit *unit, Uint32 now, float &tinted, float &gone)
{
	const auto fade = _obliterationFades.find(unit);
	if (fade == _obliterationFades.end()) return false;
	ObliterationFade &fading = fade->second;
	const bool quickFalling = unit->isOut() && FirstPerson::quickFallPhase(unit) >= 0;
	if (unit->isOut() && !quickFalling) return false;
	if (!fading.fallStart && (unit->getStatus() == STATUS_COLLAPSING || quickFalling)) fading.fallStart = now;
	tinted = std::min(1.0f, (float)(now - fading.start) / ObliterationTintMs);
	const Uint32 from = fading.fallStart ? fading.fallStart : fading.start + ObliterationFallWait;
	if ((Sint32)(now - from) < 0)
	{
		gone = 0.0f;
		return true;
	}
	const Uint32 fallMs = obliterationFallMs(unit);
	if (now - from >= fallMs) return false;
	gone = (float)(now - from) / fallMs;
	return true;
}

/**
 * A unit fading out as it goes down (see fadeObliterated): of its picture composed in the sprite buffer, a share of the
 * pixels (by the dither, so they stay put from frame to frame) turned its fade's colour: its blood's, each keeping its
 * own shade, or the char's black.
 * @param unit The unit.
 * @param tinted The share, 0 to 1 (see obliterationFading).
 */
void FirstPersonView::tintFading(const BattleUnit *unit, float tinted)
{
	const auto fade = _obliterationFades.find(unit);
	if (fade == _obliterationFades.end()) return;
	SDL_Surface *buffer = _spriteBuffer->getSurface();
	for (int y = 0; y < buffer->h; ++y)
	{
		Uint8 *row = (Uint8 *)buffer->pixels + y * buffer->pitch;
		for (int x = 0; x < buffer->w; ++x)
		{
			if (!row[x] || ditherFixed(x, y) >= tinted) continue;
			const Uint8 color = fade->second.blood ? (Uint8)((fade->second.tint & 0xF0) | (row[x] & 15)) : fade->second.tint;
			row[x] = color ? color : fade->second.tint; // (never the see-through 0)
		}
	}
}

/// Setting "Gore": a unit fire killed chars over CharFallMs as it goes down (see charring), and puffs out CharPuffClouds a tile
/// of haze, rising as blood clouds under water do, for CharPuffLifeLeast to CharPuffLifeMost seconds (see charPuff).
const Uint32 CharFallMs = 700;
const int CharPuffClouds = 14;
const float CharPuffLifeLeast = 2.0f, CharPuffLifeMost = 3.5f;

// Also used when a kill occurs before this view's first rendered frame.
// Resolve the colour against the active palette only when we need it.
static Uint8 spritePaletteColor(const SDL_Color *palette, int red, int green, int blue)
{
	int best = 1, bestDistance = 1 << 30;
	for (int index = 1; index < 256; ++index)
	{
		const int dr = palette[index].r - red, dg = palette[index].g - green, db = palette[index].b - blue;
		const int distance = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
		if (distance < bestDistance) { bestDistance = distance; best = index; }
	}
	return (Uint8)best;
}

// #341. Keep transient effects in the view that saw the kill. The existing
// charring animation supplies the smoke when the unit starts falling.
bool FirstPersonView::fatalShotEffect(const BattleUnit *unit, CorpseEffect effect, bool effects)
{
	using P = FirstPersonParticles;
	const SDL_Color *palette = getPalette();
	if (!_save || !palette || !unit) return false;
	const bool dissolve = effect == CorpseEffect::Dissolve;
	const int size = std::max(1, unit->getArmor()->getSize());
	const Tile *tile = _save->getTile(unit->getPosition());
	if (!tile) return false;
	const Uint8 acid = effect == CorpseEffect::Electric ? 0 : spritePaletteColor(palette, 94, 54, 22);
	if (acid && !bloodInWater())
		floorResidue(tile, size, acid, GorePoolRadius * size * (dissolve ? 1.5f : 1.0f));

	// A helmet camera can be the victim. Leave the falling pieces in the
	// world for the death camera and the next observer, as for a burst.
	if (!effects || !_particlesOn || !Options::fpsParticles || (unit == _cameraUnit && !dissolve) || unit->isOut()
		|| (!unit->getVisible() && !_save->getDebugMode())) return false;
	if (effect == CorpseEffect::Electric)
	{
		const Position at = unit->getPosition();
		const float middle[3] = { at.x * 16.0f + size * 8, at.y * 16.0f + size * 8,
			at.z * 24.0f - tile->getTerrainLevel() + unit->getFloatHeight() + unit->getHeight() * 0.5f };
		// A white core stays legible against TFTD's blue armour and water.
		const Uint8 sparks[] = { spritePaletteColor(palette, 108, 198, 255), spritePaletteColor(palette, 255, 255, 255) };
		_particles.burst(middle, 24, P::GLOW, P::EFFECT, sparks, 2, 42, 85, 0.25f, 65, 1.0f, 0.14f, 0.34f, 3);
		return false;
	}
	if (!dissolve) return false;

	// Sample the current pose, then let it slump in place. Fragments start
	// in the unit's own colours and darken as they fall. Only the live
	// particle pool supplies randomness, never the combat RNG.
	const int count = 128 * std::min(size, 2);
	_particles.makeRoom(count + ObliterationRoomKept);
	if (_particles.room() <= ObliterationRoomKept) return false;
	std::vector<BodyPiece> pieces;
	double feet[3], lift = 0;
	bodyPieces(unit, std::min(count, int(_particles.room() - ObliterationRoomKept)), pieces, feet, lift);
	if (pieces.empty()) return false;
	const float middle[3] = { (float)feet[0], (float)feet[1], (float)(feet[2] + 0.5 * unit->getHeight()) };
	const size_t before = _particles.all().size();
	for (const BodyPiece &piece : pieces)
	{
		P::Particle drop{};
		std::copy(piece.pos, piece.pos + 3, drop.pos);
		drop.vel[0] = _particles.random(-3.0f, 3.0f);
		drop.vel[1] = _particles.random(-3.0f, 3.0f);
		drop.vel[2] = _particles.random(-9.0f, 0.0f);
		drop.gravity = _particles.random(65.0f, 130.0f);
		drop.drag = 0.7f;
		drop.life = _particles.random(0.45f, 1.05f);
		drop.size = (Uint8)_particles.random(5.0f, 10.0f);
		drop.color = _particles.random() < 0.35f ? acid : piece.color;
		drop.burn = 10;
		drop.kind = P::CHUNK;
		drop.group = P::EFFECT;
		addImpactParticle(middle, drop);
	}
	if (_particles.all().size() == before) return false;
	// Stock UFO caps acid damage at zero HP. Its normal collapse would
	// otherwise leave an intact soldier standing among the falling pieces.
	// Keep the separate corpse item and every gameplay rule intact.
	_charFalls[unit] = { SDL_GetTicks(), true };
	charPuff(unit);
	return true;
}

bool FirstPersonView::dissolvedActor(const BattleUnit *unit) const
{
	if (unit->getHealth() > 0 || _charFalls.empty()) return false;
	const auto fall = _charFalls.find(unit);
	return fall != _charFalls.end() && fall->second.dissolved;
}

/**
 * Setting "Gore": should the body be drawn charred after fire, acid or electrical damage?
 * @param unit The unit (null: none).
 */
bool FirstPersonView::charredBody(const BattleUnit *unit) const
{
	if (!unit || !Options::fpsObliterationGore) return false;
	const std::vector<int> &charred = _save->getCharred();
	return !charred.empty() && std::find(charred.begin(), charred.end(), unit->getId()) != charred.end();
}

/**
 * Setting "Gore": of the picture composed in the sprite buffer, a share of the pixels (by the dither, so they stay put from frame
 * to frame) charred: darker and greyer (see SceneColors::charTint).
 * @param share The share, 0 to 1.
 */
void FirstPersonView::tintCharred(float share)
{
	if (share <= 0.0f) return;
	SDL_Surface *buffer = _spriteBuffer->getSurface();
	for (int y = 0; y < buffer->h; ++y)
	{
		Uint8 *row = (Uint8 *)buffer->pixels + y * buffer->pitch;
		for (int x = 0; x < buffer->w; ++x)
		{
			if (!row[x] || ditherFixed(x, y) >= share) continue;
			const Uint8 color = _colors.charTint[row[x]];
			if (color) row[x] = color; // (never the see-through 0)
		}
	}
}

/**
 * Setting "Gore": a unit fire killed going down (see charredBody): how far it has charred, from when it was first seen dead
 * (CharFallMs to the whole); that first time it puffs out its haze (see charPuff).
 * @param unit The unit.
 * @param now The time (ms).
 * @return The share charred, 0 to 1 (0: not charred).
 */
float FirstPersonView::charring(const BattleUnit *unit, Uint32 now)
{
	if (unit->getHealth() > 0 || !charredBody(unit)) return 0.0f;
	if (unit->getStatus() == STATUS_DEAD) return 1.0f; // (down already: a battle loaded, its body on the floor)
	const auto seen = _charFalls.find(unit);
	if (seen == _charFalls.end())
	{
		_charFalls[unit] = { now, false };
		charPuff(unit);
		return 0.0f;
	}
	return std::min(1.0f, (float)(now - seen->second.start) / CharFallMs);
}

/**
 * Setting "Gore": a unit fire killed puffs out a cloud of haze as it goes down, as a cloud of blood rises under water, in the
 * colour of smoke (the owner, GitHub issue #310: "a death puff of underwater blood effect, tinted smoke color"). Only one in
 * sight, not the one looked through; nothing with particles off.
 * @param unit The unit.
 */
void FirstPersonView::charPuff(const BattleUnit *unit)
{
	if (!unit || !_particlesOn || Options::fpsParticles == 0 || unit == _cameraUnit || (!unit->getVisible() && !_save->getDebugMode()))
	{
		return;
	}
	std::vector<BodyPiece> pieces;
	double feet[3];
	double lift = 0.0;
	bodyPieces(unit, 1, pieces, feet, lift);
	const int size = std::max(1, unit->getArmor()->getSize()), tiles = size * size;
	const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	const float middle[3] = { (float)feet[0], (float)feet[1], (float)(feet[2] + 0.5 * unit->getHeight() * unitScale) };
	smokePuff(middle, middle, size, CharPuffClouds * tiles, CharPuffLifeLeast, CharPuffLifeMost);
}

// #351. A projected exit, a jittered spray or the edge of a sprite can
// already be beyond a wall before the first physics tick. Sweep from the
// body's centre against terrain only. A unit never blocks its own effect.
bool FirstPersonView::addImpactParticle(const float middle[3], FirstPersonParticles::Particle &particle)
{
	if (_save && (int)_tileViews.size() == _save->getMapSizeXYZ())
	{
		if (FirstPersonParticles::clip(middle, particle.pos, [this](int x, int y, int z) { return solidVoxel(x, y, z); })
			== FirstPersonParticles::Inside) return false;
	}
	else std::copy(middle, middle + 3, particle.pos); // before the first terrain snapshot
	particle.impact = true;
	_particles.add(particle);
	return true;
}

void FirstPersonView::smokePuff(const float middle[3], const float origin[3], int size, int clouds, float lifeLeast, float lifeMost)
{
	using P = FirstPersonParticles;
	const size_t room = _particles.makeRoom(ObliterationRoomKept + clouds);
	if (room <= ObliterationRoomKept) return;
	clouds = std::min(clouds, (int)(room - ObliterationRoomKept));
	const Uint8 colors[2] = { _colors.smoke, shadeColor(_colors.smoke, 2) };
	for (int k = 0; k < clouds; ++k)
	{
		P::Particle cloud;
		for (int axis = 0; axis < 3; ++axis) cloud.pos[axis] = origin[axis] + _particles.random(-3.0f, 3.0f) * size;
		cloud.vel[0] = _particles.random(-6.0f, 6.0f);
		cloud.vel[1] = _particles.random(-6.0f, 6.0f);
		cloud.vel[2] = _particles.random(2.0f, 8.0f);
		cloud.age = 0.0f; cloud.life = _particles.random(lifeLeast, lifeMost); cloud.gravity = -1.5f; cloud.drag = 0.8f;
		cloud.color = colors[k & 1];
		cloud.size = (Uint8)_particles.random(0.0f, 3.99f); // (which of the smoke's four frames it begins on)
		cloud.kind = P::WISP; cloud.group = P::EFFECT;
		addImpactParticle(middle, cloud);
	}
}

/**
 * Setting "Obliteration": a body lying on the floor bursts the same way (see obliterateUnit): a corpse a blast destroyed
 * (see FirstPersonMode::itemBlasted), or one out cold a hit took beyond its overkill. Its pieces come from its body as the
 * view draws it lying there (see lyingPieces). Only on a tile the squad sees.
 * @param item The body (the item on the floor).
 * @param away The way the pieces fly (see obliterateUnit).
 * @param burn How much the hit chars them, 0 to 16 shades.
 * @param hot Fire, a laser or plasma: what it chars glows.
 * @param blast A blast's.
 * @param effects The 3D view shows: the pieces fly.
 */
void FirstPersonView::obliterateBody(const BattleItem *item, const float away[3], int burn, bool hot, bool blast, bool effects)
{
	const Tile *tile = item->getTile();
	if (!tile) return;
	if (!effects || !_particlesOn || Options::fpsParticles == 0 || (tile->getVisible() <= 0 && !_save->getDebugMode()))
	{
		unseenAftermath(item->getUnit(), tile, false, true);
		return;
	}
	const BattleUnit *owner = item->getUnit();
	std::vector<BodyPiece> pieces;
	double ground[3];
	lyingPieces(item, ObliterationPieces, pieces, ground);
	const float middle[3] = { (float)ground[0], (float)ground[1], (float)ground[2] + 3.0f };
	burstPieces(pieces, middle, away, burn, hot, blast, owner ? bleedsWhenBurst(_game->getMod()->getFirstPerson(), owner) : true, 1, bloodOf(owner ? owner->getArmor() : nullptr, { item->getRules() }, owner && owner->getUnitRules() ? owner->getUnitRules()->getRace() : std::string()), (float)ground[2]);
}

/**
 * Pieces of a body lying on the floor as the view draws it (setting "Obliteration", see obliterateBody; a soft burst, see
 * softBurst): from its voxel body lying as it fell (setting "Voxel units", a unit one tile big), else from its picture as the
 * map draws it on the floor (the item's floor sprite, composed as drawFloorItems does): the art below the middle of the
 * floor's diamond lying flat on the floor, back where the isometric view puts each pixel (a pixel across the diamond is half
 * a voxel along each of x and y; one down it, a voxel along both), the rest standing on the diamond's middle line. Each
 * where it is and in its colour, `wanted` of them at random.
 * @param item The body (the item on the floor, on a tile).
 * @param wanted How many.
 * @param pieces Given them.
 * @param ground Set to the floor under it, at its tile's middle, voxels.
 */
void FirstPersonView::lyingPieces(const BattleItem *item, int wanted, std::vector<BodyPiece> &pieces, double ground[3])
{
	const Tile *tile = item->getTile();
	const Position at = tile->getPosition();
	ground[0] = at.x * 16.0 + 8.0;
	ground[1] = at.y * 16.0 + 8.0;
	ground[2] = at.z * 24.0 - tile->getTerrainLevel();
	if (!_iso) ground[2] = standingHeight(ground);
	const double itemScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	const BattleUnit *owner = item->getUnit();
	pieces.reserve(pieces.size() + wanted);
	const bool voxelBodies = _iso ? (_isoExtras & IsoExtraVoxelUnits) != 0 : Options::fpsVoxelUnits;
	const VoxelUnitModel *body = voxelBodies && _voxelUnits && owner && owner->getArmor()->getSize() == 1 ? _voxelUnits->lastBody(owner) : nullptr;
	const VoxelUnitModel::FallShape *lying = body ? body->fallAt(1.0) : nullptr;
	if (lying && !lying->right.empty() && lying->colour.size() >= lying->right.size())
	{
		auto well = _facingsWell.find(owner);
		const double angle = (well != _facingsWell.end() ? well->second : owner->getDirection()) * Pi / 4.0, cosine = std::cos(angle), sine = std::sin(angle);
		const double measure = body->unit * itemScale;
		for (int piece = 0; piece < wanted; ++piece)
		{
			const size_t k = std::min(lying->right.size() - 1, (size_t)(_particles.random() * lying->right.size()));
			if (!lying->colour[k]) continue;
			pieces.push_back({ { (float)(ground[0] + (lying->right[k] * cosine + lying->ahead[k] * sine) * measure),
				(float)(ground[1] + (lying->right[k] * sine - lying->ahead[k] * cosine) * measure), (float)(ground[2] + lying->up[k] * measure) }, lying->colour[k] });
		}
	}
	else
	{
		ItemSprite itemSprite(_spriteBuffer, _game->getMod(), _save, _save->getAnimFrame());
		_spriteBuffer->clear();
		itemSprite.draw(item, 16, 8, 0); // (the floor diamond's middle at 32, 40, as drawFloorItems composes it)
		std::vector<int> drawn;
		for (int y = 0; y < SpriteBufferSize; ++y)
		{
			for (int x = 0; x < SpriteBufferSize; ++x)
			{
				const Uint8 color = _spriteBuffer->getPixel(x, y);
				if (color && (color & 15) < OutlineShade) drawn.push_back(y * SpriteBufferSize + x); // (not its dark outline)
			}
		}
		for (int piece = 0; piece < wanted && !drawn.empty(); ++piece)
		{
			const int pixel = drawn[std::min(drawn.size() - 1, (size_t)(_particles.random() * drawn.size()))];
			const double across = pixel % SpriteBufferSize + _particles.random() - 32.0, down = pixel / SpriteBufferSize + _particles.random() - 40.0;
			const bool flat = down >= 0.0;
			const double alongX = flat ? down + across / 2.0 : across / 2.0, alongY = flat ? down - across / 2.0 : -across / 2.0;
			const double height = flat ? _particles.random(0.3f, 2.5f) : -down * itemScale;
			pieces.push_back({ { (float)(ground[0] + alongX * itemScale), (float)(ground[1] + alongY * itemScale), (float)(ground[2] + height) },
				_spriteBuffer->getPixel(pixel % SpriteBufferSize, pixel / SpriteBufferSize) });
		}
		_spriteBuffer->clear();
	}
}

/**
 * Pieces of a standing unit's body as the view draws it (setting "Obliteration", see obliterateUnit; armour chipped, see
 * armourChips): the cubes of its voxel body (setting "Voxel units"), turned as it faces, not what it holds; else the pixels
 * of its picture on its card, turned to the eye as drawn, given a little depth (not the drawing's dark outline). Each where
 * it is and in its colour, `wanted` of them at random.
 * @param unit The unit.
 * @param wanted How many.
 * @param pieces Given them.
 * @param feet Set to where its feet are drawn, voxels.
 * @param lift Set to how much its voxel body is lifted off the floor (see hoverLift).
 */
void FirstPersonView::bodyPieces(const BattleUnit *unit, int wanted, std::vector<BodyPiece> &pieces, double feet[3], double &lift)
{
	const int size = unit->getArmor()->getSize();
	const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	// Where its feet are drawn (it eases between the game's steps, and a body is lifted to its float height: see
	// drawUnits); a unit not drawn of late, the middle of its tiles.
	lift = 0.0;
	auto glide = _unitGlides.find(unit);
	if (glide != _unitGlides.end() && SDL_GetTicks() - glide->second.seen < 250)
	{
		std::copy(glide->second.pos, glide->second.pos + 3, feet);
		lift = glide->second.lift;
	}
	else
	{
		const Position at = unit->getPosition();
		const Tile *tile = _save->getTile(at);
		feet[0] = at.x * 16.0 + 8.0 * size;
		feet[1] = at.y * 16.0 + 8.0 * size;
		feet[2] = at.z * 24.0 - (tile ? tile->getTerrainLevel() : 0);
	}
	feet[2] = (_iso ? feet[2] : standingHeight(feet)) + lift;
	pieces.reserve(pieces.size() + wanted);
	const bool voxelBodies = _iso ? (_isoExtras & IsoExtraVoxelUnits) != 0 : Options::fpsVoxelUnits;
	const VoxelUnitModel *body = voxelBodies && _voxelUnits ? _voxelUnits->lastBody(unit) : nullptr;
	if (body && !body->right.empty() && body->colours.size() >= body->right.size() * body->colourStep)
	{
		// Its voxel body as it stood, turned the way it faced (last seen well: see drawUnits), each piece a cube of it at
		// random (not what it held: that falls as the game drops it), in the cube's colour.
		auto well = _facingsWell.find(unit);
		const double angle = (well != _facingsWell.end() ? well->second : unit->getDirection()) * Pi / 4.0, cosine = std::cos(angle), sine = std::sin(angle);
		const double measure = body->unit * unitScale;
		const size_t cubes = std::min(body->right.size(), body->addedFrom);
		for (int piece = 0; piece < wanted && cubes > 0; ++piece)
		{
			size_t k = 0;
			for (int tries = 0; tries < 4; ++tries)
			{
				k = std::min(cubes - 1, (size_t)(_particles.random() * cubes));
				if (body->part.empty() || body->part[k] != VoxelUnitModel::Item) break;
			}
			if (!body->part.empty() && body->part[k] == VoxelUnitModel::Item) continue;
			const Uint8 color = body->colour(k, 0, true);
			if (!color) continue;
			pieces.push_back({ { (float)(feet[0] + (body->right[k] * cosine + body->ahead[k] * sine) * measure),
				(float)(feet[1] + (body->right[k] * sine - body->ahead[k] * cosine) * measure), (float)(feet[2] + body->up[k] * measure) }, color });
		}
	}
	else
	{
		// Its picture on its card, square to the eye across the map (see FirstPerson::mirrorCard): a picture pixel is
		// SpritePixelX of the card's scale across and the scale up; the art below the feet only for a unit drawn in the
		// air (on a floor it lies flat there). Each piece a pixel of it at random, a little before or behind the card.
		FirstPerson::MirrorCard card;
		if (FirstPerson::mirrorCard(_save, unit, card))
		{
			card.anchor[0] = feet[0];
			card.anchor[1] = feet[1];
			double towardsX = _steadyEye[0] - card.anchor[0], towardsY = _steadyEye[1] - card.anchor[1];
			if (std::hypot(towardsX, towardsY) < 1.0)
			{
				towardsX = towardsY = 1.0; // (straight above it: from the south-east, as the map shows it)
			}
			const double length = std::hypot(towardsX, towardsY);
			towardsX /= length;
			towardsY /= length;
			const int side = ((3 - FirstPerson::unitViewRotation(_steadyEye, card.anchor)) % 8 + 8) % 8;
			const std::vector<Uint8> &picture = FirstPerson::spriteColorsOf(_save, unit, side);
			// (not the drawing's dark outline, its darkest shades: it is no part of the body, and its pieces were all black)
			std::vector<int> drawn;
			for (int pixel = 0; pixel < (int)picture.size(); ++pixel)
			{
				if (picture[pixel] && (picture[pixel] & 15) < OutlineShade && (card.rowsBelow || pixel / SpriteBufferSize < card.anchorY)) drawn.push_back(pixel);
			}
			for (int piece = 0; piece < wanted && !drawn.empty(); ++piece)
			{
				const int pixel = drawn[std::min(drawn.size() - 1, (size_t)(_particles.random() * drawn.size()))];
				const double across = (pixel % SpriteBufferSize + _particles.random() - card.anchorX) * SpritePixelX * card.scale;
				const double depth = _particles.random(-2.5f, 2.5f) * size;
				pieces.push_back({ { (float)(card.anchor[0] + towardsY * across + towardsX * depth), (float)(card.anchor[1] - towardsX * across + towardsY * depth),
					(float)(card.anchor[2] + (card.anchorY - pixel / SpriteBufferSize - _particles.random()) * card.scale) }, picture[pixel] });
			}
		}
	}
}

/// Armour chipped by a hit (the owner: "much fewer armour chips compared to obliteration :) (just around the shot)"): a chip
/// flies for every ArmourChipPer points the hit took off the unit, its health's and its armour's, rounded down (a player,
/// GitHub issue #306: "Long las in 40k can frequently deal 25 damage, which SHOULD be a garenteed 2 chunks"; the owner: "lets
/// go for Mumbles suggestion at chunk per 10 Damage rounded down"; it was the armour's points alone, the rest a chip's odds,
/// at most 3: a long las's 25 took off 2 or 3 of armour, mostly none), at most ArmourChipsMost; taken from the
/// ArmourChipSampled pieces of the body nearest where it was struck (see armourChips).
const int ArmourChipPer = 10, ArmourChipsMost = 10, ArmourChipSampled = 80;

/**
 * Armour chipped by a hit (see FirstPersonMode::armourChipped): a chip or two of the unit's body (its voxel body's cubes with
 * "Voxel units", else its picture's pixels: see bodyPieces) nearest where it was struck flies a short way out from there, in
 * their colours, and falls: a round's from its point of impact; a blast's from the side turned to it. Smaller and far fewer
 * than a burst's pieces (see ArmourChipPer): a light hit mostly none. Only a unit in sight, standing, not the one looked
 * through, and not one bursting into its pieces anyway (setting "Obliteration"; one going down fading out, softly burst, as
 * any: see FirstPersonMode::unitObliteratedSoftly).
 * @param unit The unit hit.
 * @param damage What the hit took off it: its health's and its armour's points.
 * @param relative Where it was struck from its middle, as the game gives it: voxels for a shot or a blow, a way in tiles for a blast.
 * @param direct A shot's or a blow's (else a blast's).
 */
void FirstPersonView::armourChips(const BattleUnit *unit, int damage, const Position &relative, bool direct)
{
	typedef FirstPersonParticles P;
	if (!unit || damage < ArmourChipPer || !_particlesOn || Options::fpsParticles == 0 || unit == _cameraUnit || unit->isOut()
		|| dissolvedActor(unit) || ((isObliterated(unit) || (unit->getHealth() <= 0 && unit->getOverKillDamage() > 0)) && _obliterationFades.count(unit) == 0)
		|| (!unit->getVisible() && !_save->getDebugMode()))
	{
		return;
	}
	const int count = std::min(damage / ArmourChipPer, ArmourChipsMost);
	if (count <= 0 || _particles.room() <= ObliterationRoomKept)
	{
		return;
	}
	std::vector<BodyPiece> pieces;
	double feet[3];
	double lift = 0.0;
	bodyPieces(unit, ArmourChipSampled, pieces, feet, lift);
	if (pieces.empty())
	{
		return;
	}
	// Where it was struck: a round's point of impact (the game's middle of the unit, its float height up, and the way to the
	// point), up its body; a blast's, its body's middle moved a little towards the blast.
	const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0, height = unit->getHeight() * unitScale;
	const float middle[3] = { (float)feet[0], (float)feet[1], (float)(feet[2] + 0.5 * height) };
	float struck[3];
	if (direct)
	{
		struck[0] = (float)feet[0] + relative.x;
		struck[1] = (float)feet[1] + relative.y;
		struck[2] = (float)std::clamp(feet[2] - lift + unit->getFloatHeight() + relative.z, feet[2], feet[2] + height);
	}
	else
	{
		const float way[3] = { (float)relative.x, (float)relative.y, (float)relative.z };
		const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
		for (int axis = 0; axis < 3; ++axis) struck[axis] = middle[axis] + (length > 0.01f ? way[axis] / length * 6.0f : 0.0f);
	}
	// (the pieces nearest it)
	auto apart = [&](const BodyPiece &piece) {
		const float dx = piece.pos[0] - struck[0], dy = piece.pos[1] - struck[1], dz = piece.pos[2] - struck[2];
		return dx * dx + dy * dy + dz * dz;
	};
	const size_t taken = std::min(pieces.size(), (size_t)count);
	std::partial_sort(pieces.begin(), pieces.begin() + taken, pieces.end(), [&](const BodyPiece &a, const BodyPiece &b) { return apart(a) < apart(b); });
	// (out from the body's middle through where it was struck, flat, and a little up: a short way)
	float out[3] = { struck[0] - middle[0], struck[1] - middle[1], 0.0f };
	const float across = std::sqrt(out[0] * out[0] + out[1] * out[1]);
	if (across > 0.01f) { out[0] /= across; out[1] /= across; }
	for (size_t index = 0; index < taken; ++index)
	{
		const BodyPiece &piece = pieces[index];
		const float speed = _particles.random(15.0f, 35.0f);
		P::Particle chip;
		std::copy(piece.pos, piece.pos + 3, chip.pos);
		chip.vel[0] = out[0] * speed + _particles.random(-8.0f, 8.0f);
		chip.vel[1] = out[1] * speed + _particles.random(-8.0f, 8.0f);
		chip.vel[2] = _particles.random(10.0f, 25.0f);
		chip.age = 0.0f;
		chip.life = _particles.random(0.8f, 1.6f);
		chip.gravity = 190.0f;
		chip.drag = 0.6f;
		chip.size = (Uint8)_particles.random(3.0f, 5.99f); // (a burst's are 5 to 12; 8 is about a voxel)
		chip.kind = P::CHUNK;
		chip.group = P::EFFECT;
		chip.color = piece.color;
		addImpactParticle(middle, chip);
	}
}

/// Setting "Obliteration": a soft burst (see softBurst; a tester, GitHub issue #307: "For rounds that hit overkill threshold,
/// but are under 50, provide blood spout 3 out front at 1/4 velocity, 5 out back, higher velocity, to emulate a round
/// absolutely blowing through. few armor chunks flying out of back"). A round's blood spouts out of the side it went in by and
/// the side it came out by: SoftSpoutsMany spouts on one side at SoftSpoutSpeed (voxels a second), SoftSpoutsFew on the other
/// at SoftSpoutSlower of it (an armour-piercing round's many out of the back; another's out of the front, "reverse of armor
/// piercing, spraying more out front, than back"), SoftSpoutDrops drops each, a spout up to SoftSpoutCone off its side's way;
/// SoftRoundChunks pieces of the body fly out of the side of the many. A blast's ("sprays blood / few chunks in a wide spray
/// behind, 1/5th the blood if gib, maybe 5 armor chunks") sprays SoftBurstShare of a burst's blood (ObliterationSprayDrops; a
/// machine's sparks and smoke) and SoftBlastChunks pieces a tile across out of the side turned from it, up to SoftBlastSpread
/// off that way. A blow's ("sprays in a line along common cut angle of swing") flings SoftCutDrops drops from along
/// SoftCutLength voxels of the cut, along the swing: each flung along the cut, the faster the further along it (SoftCutFling
/// voxels a second a cut's length on), counted from SoftCutLead of its length back from its middle (so more of it goes the way
/// the edge went), and SoftCutOut out of the cut, back towards the striker: the blood flies out as a line drawn along the
/// swing; and SoftCutChunks pieces along the swing. Each puffs SoftBurstShare of a burst's quick cloud of blood
/// (BloodSplashPuffs) and throws as much of its blood on the lens (setting "Blood on the lens").
const int SoftSpoutsMany = 5, SoftSpoutsFew = 3, SoftSpoutDrops = 8, SoftRoundChunks = 3, SoftBlastChunks = 5, SoftCutDrops = 30, SoftCutChunks = 3;
const float SoftSpoutSpeed = 90.0f, SoftSpoutSlower = 0.25f, SoftSpoutCone = 0.45f, SoftBurstShare = 0.2f, SoftBlastSpread = 0.9f;
const float SoftCutLength = 12.0f, SoftCutLead = 0.3f, SoftCutFling = 110.0f, SoftCutOut = 35.0f;
/// ...a round comes out at least SoftExitLeast voxels on from where it went in (one that grazed the body).
const float SoftExitLeast = 4.0f;
/// ...the pieces are the ones nearest where they fly out of, of SoftPiecesSampled of the body.
const int SoftPiecesSampled = 80;

/**
 * Setting "Obliteration": a hit with less damage than a burst asks took a unit past its overkill (see
 * FirstPersonMode::unitObliteratedSoftly): it doesn't burst; the hit tears through it as it goes down. Its blood (a machine's
 * sparks; under water a cloud of its blood for each spout, see bloodInWater) and a few pieces of its body (its voxel body's
 * cubes or its picture's pixels, see bodyPieces; a body on the floor, see lyingPieces) fly out the way the hit went, as
 * SoftSpoutsMany and the rest say: a round's spouting from where it went in, back towards the shooter, and from across the
 * body, where it came out; a blast's spraying wide out of the side turned from it; a blow's flung out as a line along the
 * swing.
 * The blood stains what it meets (setting "Gore"). Only a unit in sight (a body on a tile in sight), not the
 * one looked through; nothing with particles off.
 * @param unit The unit.
 * @param relative Where the hit met it, from its middle, as the game gives it (voxels for a round or a blow).
 * @param through The way the hit went through it, across the map (straight up from under it).
 * @param line A blow's swing: the way its edge went.
 * @param kind The hit.
 * @param burn How much the hit chars the pieces, 0 to 16 shades.
 * @param smoke Emit a short-lived haze at the impact point, including on machines.
 * @param effects Whether the active view animates the hit. Persistent stains can still be recorded without it.
 */
void FirstPersonView::softBurst(const BattleUnit *unit, const Position &relative, const float through[3], const float line[3], SoftHit kind, int burn, bool smoke, bool effects)
{
	typedef FirstPersonParticles P;
	if (!unit || !_save) return;
	const bool animate = effects && _particlesOn && Options::fpsParticles != 0;
	if (animate && unit == _cameraUnit) return;
	// Its middle and where the hit met it (a blast's: its middle), and pieces of its body; one out cold, its body's middle
	// on the floor.
	std::vector<BodyPiece> pieces;
	float middle[3], struck[3];
	int size = std::max(1, unit->getArmor()->getSize());
	if (unit->getStatus() == STATUS_UNCONSCIOUS)
	{
		const BattleItem *body = nullptr;
		for (const BattleItem *item : *_save->getItems())
		{
			if (item->getUnit() == unit && item->getTile())
			{
				body = item;
				break;
			}
		}
		if (!body) return;
		if (!animate || (body->getTile()->getVisible() <= 0 && !_save->getDebugMode()))
		{
			unseenAftermath(unit, body->getTile(), true, true);
			return;
		}
		double ground[3];
		lyingPieces(body, SoftPiecesSampled, pieces, ground);
		middle[0] = (float)ground[0];
		middle[1] = (float)ground[1];
		middle[2] = (float)ground[2] + BodySprayHeight;
		std::copy(middle, middle + 3, struck);
		size = 1;
	}
	else
	{
		if (!animate || (!unit->getVisible() && !_save->getDebugMode()))
		{
			unseenAftermath(unit, _save->getTile(unit->getPosition()), true, false);
			return;
		}
		double feet[3];
		double lift = 0.0;
		bodyPieces(unit, SoftPiecesSampled, pieces, feet, lift);
		const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0, height = unit->getHeight() * unitScale;
		middle[0] = (float)feet[0];
		middle[1] = (float)feet[1];
		middle[2] = (float)(feet[2] + 0.5 * height);
		std::copy(middle, middle + 3, struck);
		if (kind != SoftBlast)
		{
			// (as a chip flies from it, see armourChips)
			struck[0] = (float)feet[0] + relative.x;
			struck[1] = (float)feet[1] + relative.y;
			struck[2] = (float)std::clamp(feet[2] - lift + unit->getFloatHeight() + relative.z, feet[2], feet[2] + height);
		}
	}
	const int tiles = size * size;
	_particles.makeRoom(ObliterationRoomKept + (size_t)(100 * tiles));
	if (_particles.room() <= ObliterationRoomKept)
	{
		return;
	}
	const bool flesh = bleedsWhenBurst(_game->getMod()->getFirstPerson(), unit);
	const bool inWater = flesh && bloodInWater();
	const std::vector<Uint8> &blood = bloodOf(unit);
	int bloodPick = 0;
	auto bloodColor = [&]() { return blood.empty() ? _colors.blood[bloodPick++ & 1] : blood[std::min(blood.size() - 1, (size_t)(_particles.random() * blood.size()))]; };
	// (a random way in all directions, spread evenly over a sphere)
	auto anyWay = [this](float way[3]) {
		const float yaw = _particles.random(0.0f, 6.2831853f), z = _particles.random(-1.0f, 1.0f), flat = std::sqrt(std::max(0.0f, 1.0f - z * z));
		way[0] = flat * std::cos(yaw); way[1] = flat * std::sin(yaw); way[2] = z;
	};
	auto normalized = [](float way[3]) {
		const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
		if (length > 0.001f) for (int axis = 0; axis < 3; ++axis) way[axis] /= length;
	};
	// A drop of its blood flying `way` at `speed`, landing as a burst's do (a machine's spark; under water a cloud of its blood
	// drifting that way).
	auto drop = [&](const float from[3], const float way[3], float speed, float jitter) {
		P::Particle particle;
		for (int axis = 0; axis < 3; ++axis) particle.pos[axis] = from[axis] + _particles.random(-1.0f, 1.0f);
		particle.age = 0.0f;
		particle.group = P::EFFECT;
		if (inWater)
		{
			for (int axis = 0; axis < 3; ++axis) particle.vel[axis] = way[axis] * speed * 0.1f + _particles.random(-3.0f, 3.0f);
			particle.life = _particles.random(BloodCloudHitLifeLeast, BloodCloudHitLifeMost); particle.gravity = -0.5f; particle.drag = 0.8f;
			particle.color = bloodColor(); particle.size = (Uint8)_particles.random(0.0f, 3.99f); // (which of the smoke's four frames it begins on)
			particle.kind = P::WISP;
		}
		else if (flesh)
		{
			for (int axis = 0; axis < 3; ++axis) particle.vel[axis] = way[axis] * speed + _particles.random(-jitter, jitter);
			particle.life = _particles.random(1.2f, 2.4f); particle.gravity = 200.0f; particle.drag = 0.5f;
			particle.color = bloodColor(); particle.size = (Uint8)_particles.random(3.0f, 5.99f); particle.kind = P::CHUNK;
			particle.stain = Options::fpsObliterationGore ? 1 : 0; // (setting "Gore": it stains what it meets, see addGore)
		}
		else
		{
			for (int axis = 0; axis < 3; ++axis) particle.vel[axis] = way[axis] * speed + _particles.random(-jitter, jitter);
			particle.life = _particles.random(0.3f, 0.8f); particle.gravity = 150.0f; particle.drag = 0.6f;
			particle.color = _particles.random() < 0.5f ? _colors.spark : _colors.fire[1]; particle.size = 2; particle.kind = P::GLOW;
		}
		addImpactParticle(middle, particle);
	};
	// A spout: SoftSpoutDrops drops one after another along a way up to SoftSpoutCone off `side`, a little up, each slower
	// than the last (a jet, strung out as it flies); under water one cloud.
	auto spout = [&](const float from[3], const float side[3], float speed) {
		float way[3], any[3];
		anyWay(any);
		for (int axis = 0; axis < 3; ++axis) way[axis] = side[axis] + any[axis] * SoftSpoutCone;
		way[2] += _particles.random(0.1f, 0.4f);
		normalized(way);
		const float pace = speed * _particles.random(0.8f, 1.2f);
		for (int k = 0; k < (inWater ? 1 : SoftSpoutDrops); ++k) drop(from, way, pace * (1.0f - 0.5f * k / SoftSpoutDrops), 3.0f);
	};
	// Pieces of its body, the `count` nearest `from`, flying out `side` and up, up to `spread` off it, charred by the hit.
	auto chunks = [&](const float from[3], const float side[3], int count, float speedLeast, float speedMost, float spread) {
		auto apart = [&](const BodyPiece &piece) {
			const float dx = piece.pos[0] - from[0], dy = piece.pos[1] - from[1], dz = piece.pos[2] - from[2];
			return dx * dx + dy * dy + dz * dz;
		};
		const size_t taken = std::min(pieces.size(), (size_t)std::max(0, count));
		std::partial_sort(pieces.begin(), pieces.begin() + taken, pieces.end(), [&](const BodyPiece &a, const BodyPiece &b) { return apart(a) < apart(b); });
		for (size_t index = 0; index < taken; ++index)
		{
			const BodyPiece &piece = pieces[index];
			P::Particle chunk;
			std::copy(piece.pos, piece.pos + 3, chunk.pos);
			float any[3];
			anyWay(any);
			const float speed = _particles.random(speedLeast, speedMost);
			for (int axis = 0; axis < 3; ++axis) chunk.vel[axis] = (side[axis] + any[axis] * spread) * speed;
			chunk.vel[2] += _particles.random(10.0f, 35.0f);
			chunk.age = 0.0f;
			chunk.life = _particles.random(2.0f, 4.0f);
			chunk.gravity = 190.0f;
			chunk.drag = 0.4f;
			chunk.size = (Uint8)_particles.random(5.0f, 9.99f); // (a burst's are 5 to 12; 8 is about a voxel)
			chunk.kind = P::CHUNK;
			chunk.group = P::EFFECT;
			chunk.color = piece.color;
			chunk.burn = (Uint8)std::lround(burn * _particles.random());
			addImpactParticle(middle, chunk);
		}
	};
	// A quick cloud of its blood puffing out `side` and gone within a second, and its blood on the lens close before the eye:
	// SoftBurstShare of a burst's (see burstPieces). Flesh on land only.
	auto splash = [&](const float from[3], const float side[3]) {
		if (!flesh || inWater)
		{
			return;
		}
		const Uint8 splashColor = splashColorOf(blood);
		if (Options::fpsObliterationLens) spatterLens(middle, splashColor, SoftBurstShare);
		for (int puff = 0; puff < (int)(BloodSplashPuffs * SoftBurstShare) * tiles; ++puff)
		{
			P::Particle cloud;
			float way[3];
			anyWay(way);
			for (int axis = 0; axis < 3; ++axis)
			{
				cloud.pos[axis] = from[axis] + _particles.random(-2.0f, 2.0f) * size;
				cloud.vel[axis] = side[axis] * _particles.random(20.0f, 60.0f) + way[axis] * _particles.random(10.0f, 30.0f);
			}
			cloud.vel[2] = cloud.vel[2] * 0.4f + _particles.random(0.0f, 5.0f);
			cloud.age = 0.0f; cloud.life = _particles.random(BloodSplashLifeLeast, BloodSplashLifeMost); cloud.gravity = 0.0f; cloud.drag = 5.0f;
			cloud.color = splashColor;
			cloud.burn = 1; // (a burst's: drawn thicker and growing faster than blood in water, see drawSeeThroughSmoke)
			cloud.size = (Uint8)_particles.random(0.0f, 3.99f); // (which of the smoke's four frames it begins on)
			cloud.kind = P::WISP; cloud.group = P::EFFECT;
			addImpactParticle(middle, cloud);
		}
	};
	const float front[3] = { -through[0], -through[1], -through[2] };
	if (kind == SoftPierce || kind == SoftShot)
	{
		// (where it came out: on along the way it went, as far past the body's middle as it went in before it, a few voxels at the
		// least, at that height)
		const float before = (middle[0] - struck[0]) * through[0] + (middle[1] - struck[1]) * through[1];
		const float across = std::max(2.0f * before, SoftExitLeast * size);
		const float out[3] = { struck[0] + through[0] * across, struck[1] + through[1] * across, struck[2] + through[2] * across };
		const bool piercing = kind == SoftPierce;
		const float *manyFrom = piercing ? out : struck, *fewFrom = piercing ? struck : out;
		const float *manyWay = piercing ? through : front, *fewWay = piercing ? front : through;
		for (int k = 0; k < SoftSpoutsMany; ++k) spout(manyFrom, manyWay, SoftSpoutSpeed);
		for (int k = 0; k < SoftSpoutsFew; ++k) spout(fewFrom, fewWay, SoftSpoutSpeed * SoftSpoutSlower);
		chunks(manyFrom, manyWay, SoftRoundChunks * size, 40.0f, 80.0f, 0.4f);
		splash(out, through); // (a cloud of it behind, where the round came out: a player, GitHub issue #310, "small blood clouds behind shot")
		if (!piercing) splash(struck, front);
	}
	else if (kind == SoftBlast)
	{
		// (out of the side turned from the blast, wide, on a bell curve as a burst's spray: see burstPieces)
		float far[3];
		for (int axis = 0; axis < 3; ++axis) far[axis] = middle[axis] + through[axis] * 4.0f * size;
		auto bell = [&](float low, float high) { return low + (high - low) * (_particles.random() + _particles.random() + _particles.random()) / 3.0f; };
		const int drops = (int)((inWater ? BloodCloudBurstPuffs : flesh ? ObliterationSprayDrops : MachineBurstSparks) * SoftBurstShare) * tiles;
		for (int k = 0; k < drops; ++k)
		{
			float way[3], any[3];
			anyWay(any);
			for (int axis = 0; axis < 3; ++axis) way[axis] = through[axis] + any[axis] * SoftBlastSpread;
			way[2] += _particles.random(0.1f, 0.5f);
			normalized(way);
			drop(far, way, bell(20.0f, 110.0f) * 1.3f, 6.0f);
		}
		if (!flesh)
		{
			const Uint8 smokeColors[2] = { _colors.smoke, shadeColor(_colors.smoke, 2) };
			_particles.burst(far, std::max(1, (int)(MachineBurstSmoke * SoftBurstShare)) * tiles, P::LIT, P::EFFECT, smokeColors, 2, 3, 12, 0.7f, -8, 0.8f, 1.5f, 3.0f, 6);
		}
		chunks(far, through, SoftBlastChunks * size, 40.0f, 100.0f, SoftBlastSpread);
		splash(far, through);
	}
	else
	{
		// (each drop from a point along the cut, flung along it, the further from the middle the faster, and out of it back
		// towards the striker: a line along the swing, growing as it flies)
		for (int k = 0; k < (inWater ? 3 : SoftCutDrops); ++k)
		{
			const float at = _particles.random(-0.5f, 0.5f);
			const float fling = (at + SoftCutLead) * SoftCutFling * _particles.random(0.8f, 1.2f), out = SoftCutOut * _particles.random(0.6f, 1.4f);
			float from[3], way[3];
			for (int axis = 0; axis < 3; ++axis)
			{
				from[axis] = struck[axis] + line[axis] * at * SoftCutLength * size;
				way[axis] = line[axis] * fling + front[axis] * out;
			}
			way[2] += _particles.random(5.0f, 20.0f);
			const float speed = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
			normalized(way);
			drop(from, way, speed, 2.0f);
		}
		chunks(struck, line, SoftCutChunks * size, 30.0f, 60.0f, 0.3f);
		splash(struck, front);
	}
	// #349. One puff at the visible impact, even on a machine. Keep it
	// separate from entry and exit splashes and let it outlast the spray.
	if (smoke) smokePuff(middle, struck, size, 7 * size, 0.8f, 1.4f);
}

/**
 * Setting "Obliteration": throws the pieces of a body out (see obliterateUnit, obliterateBody). Each piece flies away from
 * the side struck, and out from the body's middle, and a little up, faster from a blast; it falls, bounces off walls and
 * lands on the floor, where it lies for a few seconds and goes (see FirstPersonParticles::CHUNK). The pieces fly out in
 * the body's colours and char as they go, as the map burns a unit beyond its overkill over its fall (each piece by any
 * part of the burn, so some stay their colour: see drawParticles), down to its colour's darkest, gone beyond 26 shades;
 * from fire, a laser or plasma one that chars that far throws off a glowing ember. A body that bleeds also sprays drops of
 * blood in its own colours (see bloodOf), which land as the pieces do, puffs out a quick cloud of it and leaves a mist
 * of it hanging; a machine throws sparks and smoke. Fewer pieces when the particle system is near full (ObliterationRoomKept stay for the rest).
 * @param pieces The pieces: where each is and its colour.
 * @param middle The middle of the body, in voxels.
 * @param away The way the pieces fly.
 * @param burn How much they are charred, 0 to 16 shades.
 * @param hot Fire, a laser or plasma.
 * @param blast A blast's: they fly harder.
 * @param flesh A body that bleeds (else a machine's).
 * @param size The body's size in tiles across: 1, or 2 for a big unit.
 * @param blood The blood's colours, from its corpse's picture (see bloodOf); empty: the game's red.
 * @param floor The floor's height under the body (setting "Gore": its blood pools there), in voxels.
 */
void FirstPersonView::burstPieces(const std::vector<BodyPiece> &pieces, const float middle[3], const float away[3], int burn, bool hot, bool blast, bool flesh, int size, const std::vector<Uint8> &blood,
	float floor)
{
	typedef FirstPersonParticles P;
	const float strength = blast ? 1.3f : 1.0f;
	const size_t extras = (size_t)((ObliterationSprayDrops + BloodSplashPuffs + 20 + ObliterationPieces * ObliterationDrips / ObliterationDripEvery) * size * size);
	// (room for all of it, the life around the camera and the weather making way: under the sea the bubbles had filled the
	// pool and a body burst into nothing, GitHub issue #300)
	_particles.makeRoom(ObliterationRoomKept + extras + pieces.size());
	const size_t room = _particles.room() > ObliterationRoomKept ? _particles.room() - ObliterationRoomKept : 0;
	const size_t taken = std::min(pieces.size(), room > extras ? room - extras : 0);
	// A random way in all directions (spread evenly over a sphere), for the pieces at the body's very middle and the spray.
	auto anyWay = [this](float way[3]) {
		const float yaw = _particles.random(0.0f, 6.2831853f), z = _particles.random(-1.0f, 1.0f), flat = std::sqrt(std::max(0.0f, 1.0f - z * z));
		way[0] = flat * std::cos(yaw); way[1] = flat * std::sin(yaw); way[2] = z;
	};
	// (one of its blood's colours, as its corpse's picture shows it, at random: see bloodOf; else the game's red)
	const bool inWater = flesh && bloodInWater();
	int bloodPick = 0;
	auto bloodColor = [&]() { return blood.empty() ? _colors.blood[bloodPick++ & 1] : blood[std::min(blood.size() - 1, (size_t)(_particles.random() * blood.size()))]; };
	for (size_t index = 0; index < taken; ++index)
	{
		// (an even share of all the pieces when not all fit)
		const BodyPiece &piece = pieces[taken == pieces.size() ? index : index * pieces.size() / taken];
		float out[3] = { piece.pos[0] - middle[0], piece.pos[1] - middle[1], piece.pos[2] - middle[2] };
		const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
		if (length < 0.5f) anyWay(out);
		else for (float &component : out) component /= length;
		P::Particle chunk;
		std::copy(piece.pos, piece.pos + 3, chunk.pos);
		// (out from the middle less steeply up and down than across: a body bursts more to the sides than up)
		const float along = _particles.random(30.0f, 110.0f) * strength, spread = _particles.random(15.0f, 50.0f) * strength;
		out[2] *= 0.6f;
		for (int axis = 0; axis < 3; ++axis) chunk.vel[axis] = away[axis] * along + out[axis] * spread + _particles.random(-10.0f, 10.0f);
		chunk.vel[2] += _particles.random(5.0f, 30.0f) * strength;
		chunk.age = 0.0f;
		chunk.life = _particles.random(2.0f, 4.0f);
		chunk.gravity = 190.0f;
		chunk.drag = 0.4f;
		chunk.size = (Uint8)_particles.random(5.0f, size > 1 ? 18.99f : 12.99f); // (8 is about a voxel)
		chunk.kind = P::CHUNK;
		chunk.group = P::EFFECT;
		chunk.color = piece.color;
		// (a body that bleeds: some of it is meat, its blood's colours darker, and some of it drips blood as it flies, a trail
		// of drops each a little slower, landing behind it)
		if (flesh && _particles.random() < ObliterationGoreShare) chunk.color = bloodShaded(bloodColor(), ObliterationGoreDarker);
		// (charred as it flies, each piece by any part of the burn, some hardly, some all the way: see drawParticles)
		chunk.burn = (Uint8)std::lround(burn * _particles.random());
		// Drips and embers inherit this clipped position and collision policy.
		if (!addImpactParticle(middle, chunk)) continue;
		// (not under water: the blood clouds there, no drops, stains or pool, see below)
		for (int drip = 0; flesh && !inWater && index % ObliterationDripEvery == 0 && drip < ObliterationDrips; ++drip)
		{
			P::Particle drop = chunk;
			for (float &component : drop.vel) component *= 1.0f - ObliterationDripLag * (drip + 1);
			drop.vel[2] += _particles.random(-4.0f, 4.0f);
			drop.color = bloodColor(); drop.burn = 0; drop.size = (Uint8)_particles.random(3.0f, 5.99f);
			drop.stain = Options::fpsObliterationGore ? 1 : 0;
			_particles.add(drop);
		}
		if ((piece.color & 15) + chunk.burn > 15 && hot && _particles.random() < 0.5f)
		{
			// (an ember off it, glowing in the fire's colours and drifting as it cools)
			P::Particle ember = chunk;
			for (float &component : ember.vel) component *= 0.5f;
			ember.life = _particles.random(0.5f, 1.3f); ember.gravity = 40.0f; ember.drag = 1.2f;
			ember.color = _colors.fire[(int)_particles.random(0.0f, 2.99f)]; ember.size = (Uint8)_particles.random(2.0f, 3.99f); ember.kind = P::GLOW;
			_particles.add(ember);
		}
	}
	// A visible impact still produces spray or sparks when there is no
	// visible body to sample. Never exceed the effect pool's reserve.
	if (room < extras)
	{
		return;
	}
	const int tiles = size * size;
	if (flesh && bloodInWater())
	{
		// Under water the blood doesn't fly and land: it clouds out from where the body was into the water, drifting the
		// way the pieces went, spreading and thinning out (see bloodInWater; no drops, stains or pool).
		for (int puff = 0; puff < BloodCloudBurstPuffs * tiles; ++puff)
		{
			P::Particle cloud;
			for (int axis = 0; axis < 3; ++axis)
			{
				cloud.pos[axis] = middle[axis] + _particles.random(-4.0f, 4.0f) * size;
				cloud.vel[axis] = away[axis] * _particles.random(2.0f, 10.0f) * strength + _particles.random(-6.0f, 6.0f);
			}
			cloud.vel[2] += _particles.random(0.0f, 3.0f);
			cloud.age = 0.0f; cloud.life = _particles.random(BloodCloudBurstLifeLeast, BloodCloudBurstLifeMost); cloud.gravity = -0.5f; cloud.drag = 0.7f;
			cloud.color = blood.empty() ? _colors.blood[1] : blood[std::min(blood.size() - 1, (size_t)(_particles.random() * blood.size()))];
			cloud.size = (Uint8)_particles.random(0.0f, 3.99f); // (which of the smoke's four frames it begins on)
			cloud.kind = P::WISP; cloud.group = P::EFFECT;
			addImpactParticle(middle, cloud);
		}
	}
	else if (flesh)
	{
		// Drops of blood, thrown the way the pieces go and every way, landing as the pieces do; and a mist of it hanging
		// where the body was, fading within a second.
		// (Slower than the pieces and wider, on a bell curve: most of it splashes out behind them as they fly on, a little
		// of it far; it read as too little among the bigger pieces, which flew with it and covered it: a player, GitHub
		// issue #284, "think of how the blood splashes BEHIND a car impact, while the body keeps flying".)
		auto bell = [&](float low, float high) { return low + (high - low) * (_particles.random() + _particles.random() + _particles.random()) / 3.0f; };
		// (harder, the owner: "Make the whole obliteration visceral": twice the drops, flung faster and further)
		for (int spray = 0; spray < ObliterationSprayDrops * tiles; ++spray)
		{
			P::Particle drop;
			float way[3];
			anyWay(way);
			const float along = bell(20.0f, 110.0f) * strength, spread = bell(30.0f, 110.0f);
			for (int axis = 0; axis < 3; ++axis)
			{
				drop.pos[axis] = middle[axis] + _particles.random(-3.0f, 3.0f) * size;
				drop.vel[axis] = away[axis] * along + way[axis] * spread;
			}
			drop.vel[2] += _particles.random(10.0f, 45.0f);
			drop.age = 0.0f; drop.life = _particles.random(1.4f, 2.8f); drop.gravity = 200.0f; drop.drag = 0.5f;
			drop.color = bloodColor(); drop.size = (Uint8)_particles.random(4.0f, 7.99f); drop.kind = P::CHUNK; drop.group = P::EFFECT;
			drop.stain = Options::fpsObliterationGore ? 1 : 0; // (setting "Gore": it stains what it meets, see addGore)
			addImpactParticle(middle, drop);
		}
		// (setting "Gore": and a splash of it on the floor where it stood, the mark of a death that left no body)
		if (Options::fpsObliterationGore)
		{
			const float pool[3] = { middle[0], middle[1], floor };
			addGore(pool, blood.empty() ? _colors.blood[1] : blood[blood.size() / 2], (float)(GorePoolRadius * size + _particles.random(0.0f, 0.6f)), 4);
		}
		// And a quick cloud of it where the body burst, puffing out and gone within a second, drawn as the blood's clouds under
		// water are (see drawSeeThroughSmoke): the owner, "upon impact a quickly dissipating cloud in blood colour should also
		// appear to seal the shot and bring juice to the game besides gore we already have"; in 3D and in 3DIso with its
		// effects.
		// (its blood's middle colour, as its pool has, brighter (BloodSplashBrighter), the palette's nearest: a cloud of a dark blood read
		// grey against the sky)
		const Uint8 splashColor = splashColorOf(blood);
		// Setting "Blood on the lens": a burst close before the eye spatters the view with its blood (see spatterLens). Not from the
		// one looked through, whose camera holds its last picture clear (see FirstPersonMode::deathCam).
		if (Options::fpsObliterationLens && !_burstLookedThrough) spatterLens(middle, splashColor, 1.0f);
		for (int puff = 0; puff < BloodSplashPuffs * tiles; ++puff)
		{
			P::Particle cloud;
			float way[3];
			anyWay(way);
			for (int axis = 0; axis < 3; ++axis)
			{
				cloud.pos[axis] = middle[axis] + _particles.random(-3.0f, 3.0f) * size;
				cloud.vel[axis] = away[axis] * _particles.random(20.0f, 60.0f) * strength + way[axis] * _particles.random(20.0f, 45.0f);
			}
			cloud.vel[2] = cloud.vel[2] * 0.4f + _particles.random(0.0f, 5.0f);
			cloud.age = 0.0f; cloud.life = _particles.random(BloodSplashLifeLeast, BloodSplashLifeMost); cloud.gravity = 0.0f; cloud.drag = 5.0f;
			cloud.color = splashColor;
			cloud.burn = 1; // (a burst's: drawn thicker and growing faster than blood in water, see drawSeeThroughSmoke)
			cloud.size = (Uint8)_particles.random(0.0f, 3.99f); // (which of the smoke's four frames it begins on)
			cloud.kind = P::WISP; cloud.group = P::EFFECT;
			addImpactParticle(middle, cloud);
		}
		for (int puff = 0; puff < 20 * tiles; ++puff)
		{
			P::Particle mist;
			for (int axis = 0; axis < 3; ++axis)
			{
				mist.pos[axis] = middle[axis] + _particles.random(-4.0f, 4.0f) * size;
				mist.vel[axis] = away[axis] * _particles.random(5.0f, 20.0f) + _particles.random(-8.0f, 8.0f);
			}
			mist.age = 0.0f; mist.life = _particles.random(0.5f, 1.1f); mist.gravity = -3.0f; mist.drag = 2.0f;
			mist.color = bloodShaded(blood.empty() ? _colors.blood[1] : bloodColor(), (int)_particles.random(0.0f, 3.99f)); mist.size = (Uint8)_particles.random(6.0f, 8.99f);
			mist.kind = P::LIT; mist.group = P::EFFECT;
			addImpactParticle(middle, mist);
		}
	}
	else
	{
		// A machine: sparks every way, falling, and a puff of smoke rising.
		const Uint8 sparkColors[2] = { _colors.spark, _colors.fire[1] };
		_particles.burst(middle, MachineBurstSparks * tiles, P::GLOW, P::EFFECT, sparkColors, 2, 40, 120, 0.4f, 150, 0.6f, 0.3f, 0.8f, 2);
		const Uint8 smokeColors[2] = { _colors.smoke, shadeColor(_colors.smoke, 2) };
		_particles.burst(middle, MachineBurstSmoke * tiles, P::LIT, P::EFFECT, smokeColors, 2, 3, 12, 0.7f, -8, 0.8f, 1.5f, 3.0f, 6);
	}
}

/**
 * The HUD's hitbox mode is shared by every camera, including both 3DIso art styles and all
 * turns/tilts. The 3DIso extras switch may hide outlines, but never changes Blink to Always.
 */
float FirstPersonView::unitHitboxOpacity(Uint32 now) const
{
	if ((_iso || _isoTurned) && !(_isoExtras & IsoExtraOutlines)) return 0.0f;
	if (Options::fpsHitboxes == 2 || Options::fpsHitboxes == 3) return 1.0f;
	return Options::fpsHitboxes == 1 ? 0.5f + 0.5f * (float)std::cos((now % 1000) / 1000.0 * 2.0 * Pi) : 0.0f;
}

/**
 * Aimed at: in 3DIso, the visible unit under the map pointer, found from the last drawn frame
 * in either projection; in first person, the shot's target as before. No stale hover over HUD
 * controls or while the pointer is hidden for the free camera.
 */
bool FirstPersonView::hitboxForUnit(const BattleUnit *unit) const
{
	if (Options::fpsHitboxes != 3) return true;
	if (_iso || _isoTurned)
		return _pointerX >= 0 && _pointerY >= 0 && _pointerX < getWidth() && _pointerY < getHeight()
			&& unit && unit == _unitAtPointer;
	return unit && unit == _aimedUnit;
}

/**
 * Draws the visible units as billboards: the game's own unit sprites, standing where the unit
 * is, turned to show the side facing the camera. Walking units glide between tiles, and every
 * unit eases between the game's small steps; a hit unit flinches and flashes; each stands on a
 * soft shadow. Also notes where the numbered enemy markers go this frame (drawMarkers), and
 * outlines their hitboxes (setting "Hitboxes"; with "Realistic hitboxes", the pictures the lines
 * from the eye test: see noteTestedPictures, drawUnitOutlines). The unit being looked through is not drawn. Their pixels are noted as a unit's, so the
 * see-through smoke drawn later veils them only thinly (see _unitVeil).
 * Everything is worked out here, on the game's thread, and recorded (see DrawStep); then all of
 * it is drawn at once on all the view's threads (see replayDrawList).
 */
void FirstPersonView::drawUnits()
{
	_smokeSilhouettes.clear();
	if (_arena.ready) return; // (a developer's arena shows the map's parts alone: see arenaStep)
	// The sprite drawer, with the diving helmets on under the sea, on the game's own animation
	// counter (a frame every 100 ms), as the map draws: the 8-frame cycles, and the mods'
	// recolour scripts, which may count much longer ones (a wounded unit blinking red and white).
	UnitSprite unitSprite(_spriteBuffer, _game->getMod(), _save, _save->getAnimFrame(), _save->getDepth() != 0, 0, 0);
	const bool debug = _save->getDebugMode();
	_markerSpots.clear();
	_facingSpots.clear();
	// Time since the last frame in seconds (at most a tenth, none the first time), for the gliding.
	// (VR's second eye: the glides moved for the first eye already, this frame; see renderEyes.)
	const Uint32 now = SDL_GetTicks();
	const double elapsedSeconds = _unitLastTick ? std::min<Uint32>(100, now - _unitLastTick) / 1000.0 : 0.0;
	if (!_replayPass) _unitLastTick = now;
	// Where the units' pictures turn to face: the eye as placed, before this frame's shake (GitHub issue #112, see
	// _steadyEye); in VR the head's middle, so both eyes see the same frame of each.
	const double *spriteEye = _eyePass ? _spriteEye : _steadyEye;
	// The units' size (setting "Unit size", 80 to 100% of the isometric map's: smaller, standing
	// on the same spot), and their hitboxes (setting): always, fading in and out once a second, or
	// only the unit pointed at (Aimed at, see setAimedUnit), steady.
	const double unitScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	int voxelBuilds = _replayPass ? 0 : VoxelBuildsPerFrame; // (voxel bodies still to be made this frame, see below; VR's second eye makes none)
	const float hitboxOpacity = unitHitboxOpacity(now);
	// With "Realistic hitboxes" the hitbox is the picture: the same setting outlines that instead,
	// a line round it (the owner: "the sprites should be then surrounded by red line to show where you
	// can hit them"): round what the lines from the eye test, from the test's own cards (a player:
	// "a visualization of the actual hitbox would help"), noted once the units are drawn and drawn
	// over them (see noteTestedPictures, drawUnitOutlines).
	// (3DIso, on the map's slant or turned: a picture's is the box, the game's own measure of the unit; the picture the camera
	// sees is not the one a soldier's shot meets there, and the turned view outlined it where the slant drew the box: a player,
	// GitHub issue #280. A voxel body is the same solid whichever eye the shot comes from: outlined there too, as in first
	// person, round the pixels it's drawn on: the same player, GitHub issue #298, "3diso doesn't respect realistic hitbox
	// outlines, always shows cylinder hitbox".)
	const bool isoView = _iso || _isoTurned, bodiesHere = _iso ? (_isoExtras & IsoExtraVoxelUnits) != 0 : Options::fpsVoxelUnits;
	_outlining = hitboxOpacity > 0.05f && Options::fpsSpriteHitboxes && (!isoView || bodiesHere);
	_outlineColors.clear();
	_outlinedUnits.clear();
	_smoothPictures.clear(); // (noted afresh for the units drawn smooth this frame; a smooth picture unused for a frame may go)
	_outlineOpacity = hitboxOpacity;
	if (_outlining)
	{
		const size_t pixels = (size_t)getWidth() * getHeight();
		if (_outlineOwner.size() != pixels) _outlineOwner.assign(pixels, 0);
		if (_outlineDepth.size() != pixels) _outlineDepth.assign(pixels, 0.0f);
		_outlineRowLeft.assign(getHeight(), getWidth());
		_outlineRowRight.assign(getHeight(), -1);
	}

	// Notes the markers over a unit (see drawMarkers), at a point over it: one for each of its buttons that the mode
	// marks (an enemy has one; one of our own can have two, wounded and about to pass out), stacked as the game stacks
	// the buttons, the first at the bottom; and those of a body it carries (see EnemyMarker).
	auto noteMarkers = [&](const BattleUnit *unit, const double over[3]) {
		const size_t first = _markerSpots.size();
		for (const auto &marker : _markers)
		{
			if ((marker.carrier ? marker.carrier : marker.unit) == unit)
			{
				_markerSpots.push_back({ { over[0], over[1], over[2] }, marker.number, marker.kind, (int)(_markerSpots.size() - first), 0 });
			}
		}
		for (size_t spot = first; spot < _markerSpots.size(); ++spot)
		{
			_markerSpots[spot].stackSize = (int)(_markerSpots.size() - first);
		}
	};

	// The units are recorded first (their shadows, sprites and hitboxes, in order), then drawn
	// on all the view's threads at once (see replayDrawList). Each unit's frame is composed in
	// the sprite buffer, then kept in a frame of its own until then.
	int framesUsed = 0;
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (WatchedAlone != -1 && unit->getId() != WatchedAlone) continue; // (the developer's camera on one unit: see arenaStep)
		// (setting "Obliteration": blown apart, see obliterateUnit; or in 3DIso without its 3D effects, the game's own death
		// playing on as it fades, see fadeObliterated)
		float fadeTinted = 0.0f, fadeGone = 0.0f;
		const bool fading = isObliterated(unit) && obliterationFading(unit, now, fadeTinted, fadeGone);
		if ((isObliterated(unit) && !fading) || dissolvedActor(unit)) continue;
		const float charShare = charring(unit, now); // (setting "Gore": fire killed it, see charring; its sprite charred below, its puff now)
		// Only units still in the fight (not dead or unconscious), not the one looked through,
		// and in sight (any unit in debug mode). And one down a moment ago with "Quick deaths",
		// still falling (on its own, see FirstPerson::quickFallPhase): drawn in that fall. And one
		// gone down in the air, coming down to the ground (FirstPerson::airFallHeight): drawn
		// falling, lying once its own fall frames are over. And one a chain of explosions settled
		// at once took down (setting "Instant chain explosions"): standing as it was until the
		// chain's ripple has passed, the dead falling after it (FirstPerson::chainHeldStanding).
		const int chainFacing = unit->isOut() ? FirstPerson::chainHeldStanding(_save, unit) : -1;
		const bool chainHeld = chainFacing >= 0;
		const bool quickFall = !chainHeld && unit->isOut() && FirstPerson::quickFallPhase(unit) >= 0;
		Position airFallTile;
		double airFallFeetZ = 0.0;
		const bool airFall = !chainHeld && FirstPerson::airFallHeight(unit, airFallTile, airFallFeetZ);
		const bool fallingDown = quickFall || (airFall && unit->isOut());
		const bool lying = unit->isOut() && !fallingDown && !chainHeld;
		// One of our own lying out cold with markers (setting "Wounded markers": the game's blue or purple buttons for
		// it), not drawn here: its markers over the body, 5 voxels over its middle where it lies on its tile (as
		// drawDownedIcons finds it); a body carried has no tile (its markers go over the unit carrying it).
		if (lying && !_markers.empty() && unit->getStatus() == STATUS_UNCONSCIOUS && unit != _cameraUnit)
		{
			const Position bodyTile = unit->getPosition();
			if (const Tile *tile = _save->getTile(bodyTile))
			{
				const int bodySize = unit->getArmor()->getSize();
				const double ground[3] = { bodyTile.x * 16.0 + 8.0 * bodySize, bodyTile.y * 16.0 + 8.0 * bodySize, bodyTile.z * 24.0 - tile->getTerrainLevel() };
				const double overBody[3] = { ground[0], ground[1], standingHeight(ground) + 2.0 + 5.0 };
				noteMarkers(unit, overBody);
			}
		}
		if (_iso && unit->getTile() && unit->getTile()->getUnit() != unit && !unit->isOut()) continue; // (3DIso: as the map, only its tile's own unit)
		if (lying || unit == _cameraUnit || (!debug && !unit->getVisible() && !chainHeld) || !isoLevelShown(unit->getPosition().z * (double)Position::TileZ + 1.0))
		{
			continue;
		}
		// (a unit held standing is up, as it was, for all that's drawn of it here)
		const FirstPerson::ChainStandingPose chainPose(chainHeld ? unit : nullptr, chainFacing);
		const int unitSize = unit->getArmor()->getSize(); // tiles across: 1, or 2 for big units
		// Where the unit's feet are, in voxels: the middle of its tiles, on the floor (raised
		// by the tile's terrain level, such as rubble or a slope).
		double feet[3];
		auto place = [&](Position tilePosition, double out[3]) {
			const Tile *tile = _save->getTile(tilePosition);
			out[0] = tilePosition.x * 16.0 + 8.0 * unitSize;
			out[1] = tilePosition.y * 16.0 + 8.0 * unitSize;
			out[2] = tilePosition.z * 24.0 - (tile ? tile->getTerrainLevel() : 0);
		};
		if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
		{
			// On the move: between the tile it left and the one it's going to, by how far into
			// the step the game is (a diagonal step takes twice as many phases, 16 instead of 8).
			double fromFeet[3], toFeet[3];
			place(unit->getLastPosition(), fromFeet);
			place(unit->getDestination(), toFeet);
			const int direction = unit->getDirection();
			const double walkPhase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
			const double progress = std::clamp(walkPhase / ((direction % 2) ? 16.0 : 8.0), 0.0, 1.0);
			for (int axis = 0; axis < 3; ++axis) feet[axis] = fromFeet[axis] + (toFeet[axis] - fromFeet[axis]) * progress;
		}
		else
		{
			place(unit->getPosition(), feet);
		}
		if (airFall)
		{
			// Coming down from the air: over the tile it hovered over, as low as it has fallen.
			place(airFallTile, feet);
			feet[2] = airFallFeetZ;
		}
		const double stepFeet[3] = { feet[0], feet[1], feet[2] }; // (where its step has it, before the glide: for 3DIso, below)
		double sightLift = 0.0; // (3DIso: its picture moved along the map's line of sight, see below)
		// The game moves units in small steps a few times a second: glide between them
		// (but snap on anything big: a unit seen anew, teleported, falling a floor; and follow a
		// fall from the air as it is).
		Glide &glide = _unitGlides[unit];
		const double jump = std::abs(glide.pos[0] - feet[0]) + std::abs(glide.pos[1] - feet[1]) + std::abs(glide.pos[2] - feet[2]);
		if (_replayPass)
		{
			// VR's second eye: where the first eye's pass left the glide this frame.
			std::copy(glide.pos, glide.pos + 3, feet);
		}
		else if (now - glide.seen > 250 || jump > 24.0 || airFall)
		{
			std::copy(feet, feet + 3, glide.pos);
		}
		else
		{
			// Close part of the gap each frame, more after a longer frame (all of it once a
			// frame takes 1/18 of a second).
			const double follow = std::min(1.0, elapsedSeconds * 18.0);
			for (int axis = 0; axis < 3; ++axis)
			{
				glide.pos[axis] += (feet[axis] - glide.pos[axis]) * follow;
				feet[axis] = glide.pos[axis];
			}
		}
		if (!_replayPass) glide.seen = now;
		const float slantShare = isoSlantShare();
		if (slantShare > 0.0f && !airFall && !fallingDown)
		{
			// 3DIso: where the map draws it (no gliding): its tile's place moved by the map's offset on the screen (the
			// walk and the terrain level, Map::calculateWalkingOffset), a pixel across half a voxel each way, a pixel up a
			// voxel up. Turned or tilted near the map's slant, between that and the 3D view's place (see isoSlantShare).
			const Position at = unit->getPosition(), offset = _map->unitScreenOffset(unit);
			const double mapFeet[3] = { at.x * 16.0 + 8.0 * unitSize + offset.x / 2.0, at.y * 16.0 + 8.0 * unitSize - offset.x / 2.0, at.z * 24.0 - offset.y };
			if (!_iso && !unit->haveNoFloorBelow() && unit->getStatus() != STATUS_FLYING)
			{
				// (Drawn by depth (on the card, or turned), its picture stands on the floor's surface where its step has it, as
				// in every turned view: the map's place moved along the map's line of sight, a voxel each way, which leaves it
				// on the same pixels. That place's height is the tile's, inside the floor, and a pixel down the screen of the
				// walk's offset is taken as a voxel down: drawn so on the processor (a Mac without its 3DIso program) a unit
				// lost its legs below the knees to its floor, and walking it sank up to 4 voxels more for half of each step,
				// behind what it walked through. The owner: "upon walk animation every other step the legs disappear!!! Only in
				// default angle". The rest (its markers, shadows, the map's order unturned) keeps the map's place.)
				sightLift = (standingHeight(stepFeet, unit) - mapFeet[2]) * slantShare;
			}
			for (int axis = 0; axis < 3; ++axis) feet[axis] += (mapFeet[axis] - feet[axis]) * slantShare;
		}
		const double placedFeet[3] = { feet[0], feet[1], feet[2] }; // (before a hit's flinch: the side it's seen from, below)
		// A hit unit flinches back from the camera for a moment (HitFlinchTime, up to 3 voxels), and
		// flashes (setting "Hit flash", and "Muzzle flashes", which turns every flash off).
		float flash = 0.0f;
		auto watched = _watchedUnits.find(unit);
		if (watched != _watchedUnits.end() && watched->second.hitTick && now - watched->second.hitTick < HitFlinchTime)
		{
			const float flinch = 1.0f - (now - watched->second.hitTick) / (float)HitFlinchTime; // 1 at the hit, down to 0
			feet[0] += watched->second.push[0] * 3.0 * flinch;
			feet[1] += watched->second.push[1] * 3.0 * flinch;
			flash = Options::fpsMuzzleFlash && Options::fpsHitFlash ? flinch : 0.0f;
		}

		// A marked unit's markers go 5 voxels above its head (not over one falling: it's down).
		if (!fallingDown)
		{
			const double overHead[3] = { feet[0], feet[1], feet[2] + unit->getFloatHeight() + unit->getHeight() + 5.0 };
			noteMarkers(unit, overHead);
		}
		// An enemy the squad sees but the soldier looked through doesn't, with smoke on the line to
		// it: not drawn, as for one behind a wall (a player's report, GitHub issue #98: "if a unit is
		// visible, let me see it, if a unit is invisible, don't let me see it"), but as a faint white
		// silhouette through the smoke, over it, as a hit's flash whitens a unit (the owner's ruling,
		// GitHub issue #300: "Units which are hidden by smoke shouldn't be drawn as invisible, but as a
		// white silhouette"; the game sees it, so nothing is told that the game doesn't). Its picture,
		// not its voxel body; see drawSmokeSilhouettes. Enemies the soldier sees stay clear of the
		// smoke (see _unitVeil).
		bool smokeHidden = false;
		if (_cameraUnit && !debug && !fallingDown && unit->getFaction() == FACTION_HOSTILE && !_cameraUnit->hasVisibleUnit(unit))
		{
			const double middle[3] = { feet[0], feet[1], feet[2] + unit->getFloatHeight() + unit->getHeight() * 0.5 };
			smokeHidden = smokeSightUsedTo(middle) > 0.0f;
		}

		// The isometric sprites show units as seen from the south-east (direction 3).
		// Rotate the unit's facing so the side turned towards the camera is shown: the
		// direction from the unit to the camera, in the game's eight directions, from the eye
		// as placed to where the unit stands (neither a shake nor a hit's flinch turns it; in
		// VR the head's middle, see spriteEye); straight above or below it, from the south-east,
		// as the map shows it (see FirstPerson::unitViewRotation: the lines of fire test the
		// same picture, and a voxel body the same side).
		const int viewRotation = FirstPerson::unitViewRotation(spriteEye, placedFeet);
		unitSprite.setViewRotation(viewRotation);

		// The light on it, at its chest: the game's light, lamps, flashlight and flares, and
		// the flash of a hit; in the map's first debug vision mode no darker than
		// NightVisionShade, as the map draws units then (see debugVision).
		_spriteBuffer->clear();
		const float chest[3] = { (float)feet[0], (float)feet[1], (float)feet[2] + 12.0f };
		int shade = (int)std::lround(std::clamp(lightAt(chest[0], chest[1], chest[2]) - pointLight(chest, nullptr, false)
			- flareLight(chest, nullptr, false) * 8.0f - flash * HitFlashShade, 0.0f, 15.0f));
		if (debugVision() == 1) shade = std::min(shade, NightVisionShade);
		if (slantShare > 0.0f && !(_isoExtras & IsoExtraSmoothLight))
		{
			// 3DIso: the map's shade for the unit's tile (Map::drawUnit), no shadows. (With the extra "smooth light", the 3D
			// view's own light at its chest.) Turned near the map's slant, between the two.
			Tile *unitTile = _save->getTile(unit->getPosition());
			int mapShade = unitTile && unitTile->isDiscovered(O_FLOOR) ? std::min(15, _map->reShade(unitTile)) : 16;
			if (mapShade < 16 && !_flares.empty()) mapShade = std::clamp(mapShade - (int)std::lround(flareLight(chest, nullptr, false) * 8.0f), 0, 15); // (a tactical flare's light, as in 3D)
			shade = _iso || mapShade == 16 ? mapShade : (int)std::lround(shade + (mapShade - shade) * slantShare);
		}
		if (Options::fpsShadows)
		{
			if (!_iso && !_isoTurned) recordUnitShadow(feet, 5.5 * unitSize); // flying units too: the shadow on the ground shows where they hover
			// (the flares' and the sun's in 3DIso too, as its terrain has theirs; the disc under the feet not, as the map has none:
			// nor turned, or on the card (its picture drawn turned, see setIsoOnCard), where it had darkened the legs of a unit
			// walking in the map's angle, the owner's "legs clearly cut")
			recordFlareShadow(unit, feet, 5.5 * unitSize);
			recordSunShadow(unit, feet, 4.0 * unitSize);
		}
		// Setting "Voxel units": a unit (soldiers, aliens, civilians; one tile big or two by two) as its body made from
		// its own sprites (see VoxelUnits), turned to its facing and painted by the frame of the direction its sprite
		// would show here; level for a camera near its height, along the isometric slant from higher than
		// VoxelSlantAbove. Drawn as its sprite until it has been seen standing (the walk swings the standing body).
		const VoxelUnitModel *body = nullptr;
		bool bodyOutlined = false; // (its body drawn with the hitbox's outline round it: no box then, see below)
		int walkPhase = -1;
		double fall = 0.0;
		const bool collapsing = unit->getStatus() == STATUS_COLLAPSING;
		const bool wreckFalling = unitSize != 1 && fallingDown && unit->isOut(); // (a big unit destroyed in the air, coming down)
		const bool voxelBodies = _iso ? (_isoExtras & IsoExtraVoxelUnits) != 0 : Options::fpsVoxelUnits; // (3DIso: an extra of its own)
		if (voxelBodies && (unitSize == 1 || collapsing || wreckFalling) && (collapsing || fallingDown || airFall))
		{
			// Going down (the game's own fall, a quick death's, a body coming down from the air): the body it was last
			// drawn with goes down as its death frames show, to lie as its corpse's picture (see VoxelUnitModel::falls), as
			// far as the fall has come: by the clock, at the quick fall's pace (QuickFallFrameTime a frame; the game's own
			// frames go faster); down while it comes down from the air. (Its corpse then lies so, finishing a fall the game
			// is done with: see drawFloorItems.) A big unit falls in its own frames.
			body = _voxelUnits->lastBody(unit);
			if (collapsing)
			{
				_collapseStarts.emplace(unit, now);
				fall = collapseFall(unit, now);
			}
			else
			{
				const double quick = FirstPerson::quickFallProgress(unit);
				fall = quick >= 0.0 ? quick : 1.0;
			}
			fall = std::clamp(fall, 0.0, 1.0);
			// (A big unit has no fall's shapes yet: its body stands as it was while the game takes it down, then its wreck
			// lies there, see drawFloorItems. Destroyed in the air, it comes down as that wreck: it was its flat picture
			// all the way down. The owner: "it shows sprite when falling. It should be the destroyed model".)
			if (unitSize != 1) fall = wreckFalling && !collapsing ? 1.0 : 0.0;
			if (body && body->swarm) body = nullptr; // The mod supplies the dispersal and corpse sprites.
		}
		else if (voxelBodies && !quickFall && !fallingDown && !airFall && VoxelUnits::suits(unit))
		{
			// (a body is made only for a unit in view, and VoxelBuildsPerFrame a frame at most: a first look at a squad
			// doesn't stall the game; one waiting is drawn as its sprite meanwhile)
			double middleX, middleY, middleDepth;
			const double middle[3] = { feet[0], feet[1], feet[2] + 12.0 };
			const bool seen = projectToScreen(middle, middleX, middleY, middleDepth);
			const double reach = !seen ? 0.0 : _eyePass ? 24.0 * unitScale * _eyeFocal / middleDepth : 24.0 * unitScale * (getWidth() / 2.0) / _halfFovTangent / middleDepth;
			int noBuilds = 0;
			int &builds = seen && middleX > -reach && middleX < getWidth() + reach && middleY > -reach && middleY < getHeight() + reach ? voxelBuilds : noBuilds;
			// (A unit struck down but not yet falling, while the game turns it to face the screen: the body it had. Its
			// frames now may be others, burnt by a hit far beyond its health, and a body of those isn't made yet: it showed
			// as its flat picture for that moment, in the middle of its death. The owner: "one flat frame is seen".)
			const VoxelUnitModel *had = unit->isOutThresholdExceed() ? _voxelUnits->lastBody(unit) : nullptr;
			body = had ? had : _voxelUnits->modelFor(unit, unitSprite, _game->getMod()->getSurfaceSet("BIGOBS.PCK"), _game->getMod()->getSurfaceSet("FLOOROB.PCK"), _save,
				getPalette(), builds, walkPhase);
			unitSprite.setViewRotation(viewRotation);
			_spriteBuffer->clear(); // (anything the drawer drew there while the body was made: its sprite, if drawn instead, starts clean)
		}
		if (smokeHidden || fading) body = nullptr; // (a silhouette, or one fading as it goes down: its picture)
		// Near the classic angle the depth-tested picture moves along the line of sight to clear
		// its floor. Use the same anchor for the voxel body, sprite and equipment overlay.
		double standing[3] = { feet[0] + sightLift, feet[1] + sightLift,
			_iso ? feet[2] : feet[2] + sightLift + (standingHeight(feet, unit) - feet[2]) * (1.0 - slantShare) };
		// 3DIso can hide an upper floor. Keep the same clearance when that floor is shown again.
		const double ceiling = ceilingOver(feet, unit), cut = shownCeiling(ceiling);
		const double baseHeight = standing[2], room = ceiling - baseHeight;
		const bool hovering = unit->getFloatHeight() > 0 && !collapsing && !fallingDown;
		glide.lift = 0.0;
		if (body)
		{
			// The way it faces: the game turns a unit going down to face the screen first (its fall frames face it, see
			// UnitDieBState); a body keeps the way it faced, last seen well. (More than halfway down, painted as its
			// corpse lies: its front up, seen from above.)
			int facing = unit->getDirection(), struck = 0;
			const bool struckSince = FirstPerson::takeStruckFacing(unit, struck); // (struck while well since it was last drawn: see noteStruck)
			if (unit->isOut() || unit->isOutThresholdExceed() || collapsing)
			{
				if (struckSince) _facingsWell[unit] = struck; // (struck down between two frames: as it faced when struck, GitHub issue #320)
				auto well = _facingsWell.find(unit);
				if (well != _facingsWell.end()) facing = well->second;
			}
			else
			{
				_facingsWell[unit] = facing;
			}
			const bool fallen = fall > 0.5;
			const double flat = std::max(1.0, std::hypot(spriteEye[0] - feet[0], spriteEye[1] - feet[1]));
			const bool level = !fallen && std::atan2((spriteEye[2] - chest[2]) * ZScale, flat) < VoxelSlantAbove * Pi / 180.0;
			const int direction = fallen ? 3 : ((facing + viewRotation) % 8 + 8) % 8; // (viewRotation: 3 minus the direction to the camera)
			double bodyScale = unitScale;
			// A unit the game holds off the ground (its float height: its hit box starts there) whose body, by its
			// drawings, reaches lower, is lifted until its lowest cube is at that height (a player, GitHub issue #211:
			// XPiratez's Cacodemon "right against the floor when hitbox (and doom behavior) should indicate it hovering
			// slightly"). One whose drawings hold it up already, a Floater, stays as drawn.
			{
				double lift = fall <= 0.0 && unit->getFloatHeight() > 0 ? std::max(0.0, unit->getFloatHeight() - body->lowest * unitScale) : 0.0;
				// (And the other way, for a unit the table names "stands: floor": one the game stands on the ground whose
				// body, by its drawings, ends above it is set down until its lowest cube is on the floor: XPiratez's
				// Bullfrog, "slightly off ground", a player, GitHub issue #252.)
				if (body->onFloor && fall <= 0.0 && unit->getFloatHeight() <= 0) lift = -std::max(0.0, body->lowest * unitScale);
				standing[2] += lift;
				glide.lift = lift;
			}
			if (unit->getArmor()->getDrawingRoutine() == 9 && fall <= 0.0)
			{
				// (the Celatid, see CelatidBob: each one in its own step)
				const double turn = (now + (Uint32)unit->getId() * 377u) % CelatidBobTime / (double)CelatidBobTime * 2.0 * Pi;
				standing[2] += CelatidBob * (1.0 + std::sin(turn));
				bodyScale *= 1.0 + CelatidSwell * std::sin(turn * 2.0);
			}
			else if (body->pulse && fall <= 0.0)
			{
				// (a jellyfish's beat, see PulseBob: each one in its own step)
				const double turn = (now + (Uint32)unit->getId() * 377u) % PulseTime / (double)PulseTime * 2.0 * Pi;
				const double rise = PulseBob * (1.0 + std::sin(turn));
				standing[2] += rise;
				glide.lift += rise; // (what a shot meets rises with it: see drawnLift)
				bodyScale *= 1.0 + PulseSwell * std::sin(turn * 2.0);
			}
			if (hovering && fall <= 0.0)
			{
				const double drop = body->ceilingDrop(room, bodyScale, standing[2] - baseHeight);
				standing[2] -= drop;
				glide.lift -= drop;
			}
			const size_t stepsBefore = _drawList.size();
			// (a wreck coming down faces the way the unit did, as it will lie: see drawFloorItems)
			recordVoxelUnit(*body, walkPhase, facing, direction, level, standing, _iso ? -1e9 : floorUnderside(feet), shade, bodyScale, unit, fall,
				true, nullptr, nullptr, body->opacity, cut);
			if (_iso && _drawList.size() > stepsBefore)
			{
				// (3DIso: drawn when the map draws its front tile's unit, over what the map drew before it, see drawVoxelUnit)
				const Position front = unit->getPosition() + Position(unitSize - 1, unitSize - 1, 0);
				_drawList.back().voxelIsoKey = (Uint32)_save->getTileIndex(front) * 16 + 10;
			}
			// With realistic hitboxes the body is what the lines test (see FirstPerson::spriteHitAt): outlined as a
			// picture is (see drawUnitOutlines), round the pixels it's drawn on (noted as they're drawn, see
			// drawVoxelUnit); not one going down, nor one so close that it fades out.
			double bodyX, bodyY, bodyDepth;
			if (_outlining && _drawList.size() > stepsBefore && hitboxForUnit(unit) && fall <= 0.0 && _outlineColors.size() < 0xFFFF
				&& projectToScreen(standing, bodyX, bodyY, bodyDepth) && bodyDepth >= 10.0)
			{
				_outlineColors.push_back(_colors.hitbox[unit->getFaction() == FACTION_PLAYER ? 0 : unit->getFaction() == FACTION_HOSTILE ? 1 : 2]);
				_drawList.back().voxelHitOutline = (Uint16)_outlineColors.size();
				bodyOutlined = true;
			}
			// What the game draws over a unit's sprite, its flames when it burns and its breath's bubbles under the sea, is
			// drawn over its body: the drawer's overlay alone (the unit's parts drawn nowhere), standing at the unit, nearer
			// by VoxelOverlayNearer to show over the body's front; unshaded, as the game draws flames.
			// With particles on, a body burns and breathes in particles instead (see spawnBurningUnitFlames,
			// spawnBodyEffects): the owner, "we will not build burning from voxels but rather add particle effect burning
			// to voxel models. And all the rest effects also!"
			if ((unit->getFire() > 0 || unit->getBreathExhaleFrame() >= 0) && (!_particlesOn || Options::fpsParticles == 0))
			{
				_spriteBuffer->clear();
				Surface nowhere(SpriteBufferSize, SpriteBufferSize);
				Surface *parts[BODYPART_LARGE_TURRET + 4];
				std::fill(std::begin(parts), std::end(parts), &nowhere);
				const GraphSubset mask(SpriteBufferSize, SpriteBufferSize);
				unitSprite.setPartCapture(parts);
				unitSprite.draw(unit, 0, 16, 8, 0, mask, false);
				if (unitSize > 1)
				{
					unitSprite.draw(unit, 1, 32, 16, 0, mask, false);
					unitSprite.draw(unit, 2, 0, 16, 0, mask, false);
					unitSprite.draw(unit, 3, 16, 24, 0, mask, false);
				}
				unitSprite.setPartCapture(nullptr);
				bool overlaid = false;
				for (int y = 0; y < SpriteBufferSize && !overlaid; ++y)
					for (int x = 0; x < SpriteBufferSize && !overlaid; ++x) overlaid = _spriteBuffer->getPixel(x, y) != 0;
				if (overlaid)
				{
					DrawStep step;
					step.kind = DrawStep::Sprite;
					step.sprite.sprite = keepComposedFrame(framesUsed);
					step.sprite.anchorX = 32;
					step.sprite.anchorY = unitSize == 1 ? 40 : 48;
					std::copy(standing, standing + 3, step.sprite.world);
					step.sprite.depthBias = VoxelOverlayNearer;
					step.sprite.floorCut = floorUnderside(feet);
					step.sprite.ceilingCut = cut;
					step.sprite.scale = unitScale;
					step.sprite.unit = unit;
					step.sprite.layBack = FirstPerson::hullLayBack(unit);
					step.sprite.leanRoom = _iso || _isoTurned ? NoLeanLimit : cardLeanRoom(step.sprite.world);
					useSmoothVersion(step.sprite);
					_drawList.push_back(step);
				}
			}
		}
		else
		{
			// Compose the unit's frame in the sprite buffer and keep it in a frame of its own, then
			// record it standing in the world, on the floor's surface (the hitbox and the markers
			// keep the game's own heights). (Composed unlit and shaded when placed: an upscaled frame
			// then serves in any light.)
			const auto bounds = FirstPerson::unitFrameBounds(unit);
			const GraphSubset mask(SpriteBufferSize, bounds.rows);
			// Map views and the flight between cameras keep the original overhead art.
			bool eyeLevel = false;
			if (!isoNoDistanceCull() && !voxelBodies)
			{
				// Let the artwork follow the battle's fall, including quick deaths.
				// Interpolate inside a phase only. Pausing cannot finish a collapse.
				double progress = -1.0;
				if (collapsing)
				{
					const double phase = unit->getFallingPhase();
					const Uint32 start = _collapseStarts.emplace(unit, now).first->second;
					const double elapsed = (now - start) / double(BattlescapeState::DEFAULT_ANIM_SPEED);
					progress = std::clamp(elapsed, phase, phase + 0.999) / std::max(1, unit->getArmor()->getDeathFrames());
				}
				else if (fallingDown)
					progress = quickFall ? FirstPerson::quickFallProgress(unit) : 1.0;
				const unsigned shotAge = _map ? _map->dischargeAge(unit->getId(), now) : ~0u;
				eyeLevel = FirstPerson::drawTurretFrame(_save, unit, viewRotation, *_spriteBuffer, shotAge, progress);
			}
			if (!eyeLevel)
			{
				// (a quick fall's frame; a body coming down from the air after its own fall frames, the last)
				const int fallFrame = quickFall ? FirstPerson::quickFallPhase(unit) : fallingDown ? std::max(0, unit->getArmor()->getDeathFrames() - 1) : -1;
				const FirstPerson::QuickFallPose fallPose(fallingDown ? unit : nullptr, fallFrame);
				if (unitSize == 1)
				{
					unitSprite.draw(unit, 0, 16, 8, 0, mask, false);
				}
				else
				{
					// The parts are laid out on screen like the 2x2 tiles they cover, back to front.
					unitSprite.draw(unit, 0, 16, 8, 0, mask, false);
					unitSprite.draw(unit, 1, 32, 16, 0, mask, false);
					unitSprite.draw(unit, 2, 0, 16, 0, mask, false);
					unitSprite.draw(unit, 3, 16, 24, 0, mask, false);
					if (_iso)
					{
						// 3DIso: which part is under each pixel (each drawn alone; a later one over an earlier), for the map's
						// order: it draws each part in the turn of the tile it covers.
						if (!_isoPartBuffer) { _isoPartBuffer = new Surface(SpriteBufferSize, SpriteBufferSize); _isoPartBuffer->setPalette(getPalette()); }
						std::vector<Uint8> &parts = _isoParts[unit];
						parts.assign((size_t)SpriteBufferSize * SpriteBufferSize, 255);
						static const int partAt[4][2] = { { 16, 8 }, { 32, 16 }, { 0, 16 }, { 16, 24 } };
						for (int part = 0; part < 4; ++part)
						{
							_isoPartBuffer->clear();
							UnitSprite partSprite(_isoPartBuffer, _game->getMod(), _save, _save->getAnimFrame(), _save->getDepth() != 0, 0, 0);
							partSprite.setViewRotation(viewRotation);
							partSprite.draw(unit, part, partAt[part][0], partAt[part][1], 0, mask, false);
							const SDL_Surface *alone = _isoPartBuffer->getSurface();
							for (int y = 0; y < SpriteBufferSize; ++y)
								for (int x = 0; x < SpriteBufferSize; ++x)
									if (((const Uint8 *)alone->pixels)[y * alone->pitch + x]) parts[(size_t)y * SpriteBufferSize + x] = (Uint8)part;
						}
					}
				}
				if (!isoNoDistanceCull()) FirstPerson::cleanSpriteEdges(unit, *_spriteBuffer);
			}
			if (fading) tintFading(unit, fadeTinted); // (its burst's colour coming over it, see fadeObliterated)
			tintCharred(charShare);
			DrawStep step;
			step.kind = DrawStep::Sprite;
			step.sprite.sprite = keepComposedFrame(framesUsed);
			step.sprite.anchorX = 32;
			step.sprite.anchorY = unitSize == 1 ? 40 : 48; // the centre of the floor diamond; a big unit's, the corner its four tiles share
			std::copy(standing, standing + 3, step.sprite.world);
			step.sprite.floorCut = _iso ? -1e9 : floorUnderside(feet); // (its art below its feet stays out of the room below)
			step.sprite.ceilingCut = cut;
			step.sprite.scale = unitScale;
			const bool wading = !hovering && !_iso && !collapsing && !fallingDown && room < step.sprite.anchorY * unitScale
				&& standing[2] >= 0 && standing[2] < liquidSurfaceZ(standing);
			if (hovering || wading)
			{
				const Surface *frame = step.sprite.sprite;
				const bool fitBody = hovering && (bounds.height > 0 || _save->getMod()->getFirstPerson().fitHoverHeight(unit->getArmor()->getType()));
				const auto fit = FirstPerson::fitHoverSprite(step.sprite.anchorY, frame->getBuffer(), frame->getPitch(), room, unitScale, wading,
					fitBody ? unit->getHeight() : 0, unit->getFloatHeight());
				step.sprite.anchorY = fit.anchor;
				step.sprite.scale = fit.scale;
			}
			step.sprite.shade = shade;
			// The art below its feet (the front half of the floor's diamond: a snake's tail, a long
			// body in some facings) lies flat on the floor in front of them, as an item's does, instead
			// of sinking into it (a player's report, GitHub issue #31: X-Com Files' Asmodean Cobra "in
			// the ground" in some rotations; for most units only a few pixels of the feet). Not for a
			// unit in the air: its floor would be seen from below, where lying rows aren't drawn.
			if (step.sprite.anchorY < SpriteBufferSize && !unit->haveNoFloorBelow() && unit->getStatus() != STATUS_FLYING && !_iso)
			{
				step.sprite.pose = SpritePose::Lying;
			}
			step.sprite.unit = unit;
			if (_iso && unitSize == 2) step.sprite.isoParts = &_isoParts[unit];
			step.sprite.layBack = _iso || eyeLevel ? 0.0 : FirstPerson::hullLayBack(unit);
			step.sprite.leanRoom = _iso || _isoTurned ? NoLeanLimit : cardLeanRoom(step.sprite.world);
			const double fittedScale = step.sprite.scale;
			useSmoothVersion(step.sprite, !fading); // (smooth once, smooth while it's near: see useSmoothVersion; one fading, each frame its own)
			// (fading out over its fall, dithered, gone as it lands)
			if (fading) step.sprite.faint = 1.0f - fadeGone * fadeGone * (3.0f - 2.0f * fadeGone);
			// With realistic hitboxes, a picture drawn smooth (upscaled, up close) is the one the lines of the
			// soldier looked through meet: noted with the frame it is (see smoothPicture).
			if (Options::fpsSpriteHitboxes)
			{
				if (step.sprite.scale < fittedScale)
				{
					SmoothPicture &noted = _smoothPictures[unit];
					noted.animFrame = _save->getAnimFrame();
					noted.rotation = viewRotation;
					noted.pixels.resize((size_t)SpriteBufferSize * SpriteBufferSize);
					const SDL_Surface *composed = _spriteBuffer->getSurface(); // (still the frame composed)
					for (int y = 0; y < SpriteBufferSize; ++y)
					{
						for (int x = 0; x < SpriteBufferSize; ++x) noted.pixels[(size_t)y * SpriteBufferSize + x] = ((const Uint8 *)composed->pixels)[y * composed->pitch + x] != 0;
					}
					noted.smooth = step.sprite.sprite;
					noted.factor = spriteUpscaleFactor();
				}
				else
				{
					_smoothPictures.erase(unit);
				}
			}
			// With realistic hitboxes, what the lines test outlined where the box would be drawn (see
			// noteTestedPictures); not for one so close that it fades out, dithered (drawSprite: nearer
			// than 10 voxels), where the holes would be outlined.
			double screenX, screenY, screenDepth;
			if (_outlining && !isoView && !smokeHidden && hitboxForUnit(unit) && !fallingDown && _outlineColors.size() < 0xFFFF
				&& projectToScreen(step.sprite.world, screenX, screenY, screenDepth) && screenDepth >= 10.0)
			{
				_outlineColors.push_back(_colors.hitbox[unit->getFaction() == FACTION_PLAYER ? 0 : unit->getFaction() == FACTION_HOSTILE ? 1 : 2]);
				OutlinedUnit outlined;
				outlined.unit = unit;
				outlined.outline = (Uint16)_outlineColors.size();
				_outlinedUnits.push_back(outlined);
			}
			if (smokeHidden)
			{
				// (white, as a hit's flash whitens it, in a picture of its own: the smooth one is shared; see drawSmokeSilhouettes)
				const SDL_Surface *picture = const_cast<Surface*>(step.sprite.sprite)->getSurface();
				const size_t number = _smokeSilhouettes.size();
				if (_silhouetteFrames.size() <= number) _silhouetteFrames.emplace_back();
				std::unique_ptr<Surface> &white = _silhouetteFrames[number];
				if (!white || white->getWidth() != picture->w || white->getHeight() != picture->h) white.reset(new Surface(picture->w, picture->h));
				SDL_Surface *whiteSurface = white->getSurface();
				for (int y = 0; y < picture->h; ++y)
				{
					const Uint8 *from = (const Uint8 *)picture->pixels + y * picture->pitch;
					Uint8 *to = (Uint8 *)whiteSurface->pixels + y * whiteSurface->pitch;
					for (int x = 0; x < picture->w; ++x) to[x] = from[x] ? _colors.whiteTint[from[x]] : 0;
				}
				step.sprite.sprite = white.get();
				step.sprite.shade = 0;
				step.sprite.faint = SmokeSilhouetteShare;
				step.sprite.pose = SpritePose::Standing; // (nothing of it lying on the floor in front)
				_smokeSilhouettes.push_back(step.sprite);
			}
			else _drawList.push_back(step);
		}
		if (hitboxOpacity > 0.05f && hitboxForUnit(unit) && (!Options::fpsSpriteHitboxes || (isoView && !bodyOutlined)) && !fallingDown && !fading) // (with realistic hitboxes the picture is the hitbox, outlined above; one falling is down; one blown apart, fading, has none)
		{
			recordHitbox(unit, feet, standing[2], hitboxOpacity);
		}
		// Which way it faces, with the key for it held (see drawFacing): round its footprint (inside
		// its tiles, so neighbours' rings don't cross), at the bottom of its hitbox (under a flyer),
		// in the colour of its side.
		if (_showFacing && !fallingDown)
		{
			FacingSpot spot = { { feet[0], feet[1], feet[2] + unit->getFloatHeight() + 1.0 }, 8.0 * unitSize - 1.5, unit->getDirection(),
				_colors.hitbox[unit->getFaction() == FACTION_PLAYER ? 0 : unit->getFaction() == FACTION_HOSTILE ? 1 : 2],
				feet[2] + unit->getFloatHeight() + unit->getHeight() * FacingIconHeight };
			_facingSpots.push_back(spot);
		}
	}
	// (a fall is forgotten once over and the game is done with it: one woken and knocked out once more falls anew)
	for (auto started = _collapseStarts.begin(); started != _collapseStarts.end();)
	{
		started = started->first->getStatus() == STATUS_COLLAPSING || collapseFall(started->first, now) < 1.0 ? std::next(started) : _collapseStarts.erase(started);
	}
	// Then draw them all, and with realistic hitboxes the outlines of what the lines test over them (pictures, by
	// their cards; a voxel body by the pixels it was drawn on, see drawVoxelUnit).
	replayDrawList();
	if (_outlining)
	{
		noteTestedPictures();
		drawUnitOutlines();
	}
}

/**
 * Setting "Hitboxes" with "Realistic hitboxes": notes on the screen where each outlined unit's
 * picture is hit by the lines from the eye (the test's own card, see FirstPerson::viewCard: in the
 * view showing the battle, the very card drawn, its feet on the floor's top; the art below the feet
 * lying on the floor is never hit, nor what the picture reaches below a floor), so that the outline
 * goes round that (see drawUnitOutlines): which unit's on each pixel, how far ahead, and each row's
 * first and last such pixel. Only where it shows: nothing nearer drawn there (a wall, a unit in
 * front; its own drawn picture is as near). The cards are worked out here, on the game's thread;
 * the pixels on all the view's threads (see testedPictureBands).
 */
void FirstPersonView::noteTestedPictures()
{
	const int width = getWidth(), height = getHeight();
	// (in the view showing the battle the card tested is the one drawn: as near as its picture; in
	// another camera's it stands upright, a little off the picture drawn)
	_testedPictureSlack = this == FirstPersonMode::shootingView(_save->getBattleState()) ? TestedPictureDepthSlack : TestedPictureDepthSlackElsewhere;
	std::vector<OutlinedUnit> cards;
	for (OutlinedUnit &outlined : _outlinedUnits)
	{
		if (!FirstPerson::viewCard(_save, outlined.unit, this, outlined.card))
		{
			continue;
		}
		// The picture's solid pixels' bounds (the rows below the feet only when they count).
		const FirstPerson::SpriteCard &card = outlined.card;
		int firstColumn = SpriteBufferSize, lastColumn = -1, firstRow = SpriteBufferSize, lastRow = -1;
		// A fitted hover sprite can have its floor anchor below the last bitmap row.
		const int rows = card.rowsBelow ? SpriteBufferSize : std::min<int>(SpriteBufferSize, card.anchorY);
		for (int row = 0; row < rows; ++row)
		{
			for (int column = 0; column < SpriteBufferSize; ++column)
			{
				if (!(*card.picture)[(size_t)row * SpriteBufferSize + column]) continue;
				firstColumn = std::min(firstColumn, column); lastColumn = std::max(lastColumn, column);
				firstRow = std::min(firstRow, row); lastRow = std::max(lastRow, row);
			}
		}
		if (lastColumn < 0)
		{
			continue;
		}
		// The screen box round those bounds' corners on the card (all of the view if one is behind the eye).
		outlined.left = width; outlined.top = height; outlined.right = -1; outlined.bottom = -1;
		for (const int column : { firstColumn, lastColumn + 1 })
		{
			for (const int row : { firstRow, lastRow + 1 })
			{
				double corner[3], screenX, screenY, depth;
				for (int axis = 0; axis < 3; ++axis) corner[axis] = card.anchor[axis] + (column - card.anchorX) * card.column[axis] + (card.anchorY - row) * card.row[axis];
				if (!projectToScreen(corner, screenX, screenY, depth))
				{
					outlined.left = 0; outlined.top = 0; outlined.right = width - 1; outlined.bottom = height - 1;
					continue;
				}
				outlined.left = std::min(outlined.left, (int)std::floor(screenX) - 2);
				outlined.right = std::max(outlined.right, (int)std::ceil(screenX) + 2);
				outlined.top = std::min(outlined.top, (int)std::floor(screenY) - 2);
				outlined.bottom = std::max(outlined.bottom, (int)std::ceil(screenY) + 2);
			}
		}
		outlined.left = std::max(0, outlined.left); outlined.top = std::max(0, outlined.top);
		outlined.right = std::min(width - 1, outlined.right); outlined.bottom = std::min(height - 1, outlined.bottom);
		if (outlined.left <= outlined.right && outlined.top <= outlined.bottom)
		{
			cards.push_back(outlined);
		}
	}
	_outlinedUnits.swap(cards);
	if (_gpuRecording)
	{
		gpuRecordOutlines(); // (the card finds the pictures' pixels and draws the outlines: see FirstPersonViewGpuEffects.cpp)
		if (_gpuRecordOnly) return;
	}
	if (!_outlinedUnits.empty())
	{
		runOnAllThreads(&FirstPersonView::testedPictureBands);
	}
}

/**
 * The tested pictures (see noteTestedPictures) over bands of the view's rows, taken one at a time
 * from the shared counter until none are left: a job for all the view's threads. Each pixel's ray
 * from the eye meets each card where FirstPerson::cardRay finds it, as a line of fire would; a
 * solid pixel there that nothing nearer covers is noted (the nearest unit's, where two overlap).
 */
void FirstPersonView::testedPictureBands()
{
	const int width = getWidth(), height = getHeight();
	const int bandCount = (height + BandRows - 1) / BandRows;
	for (int band = _rayWorkers.nextPiece++; band < bandCount; band = _rayWorkers.nextPiece++)
	{
		const int bandBottom = std::min(height, band * BandRows + BandRows);
		for (int pixelY = band * BandRows; pixelY < bandBottom; ++pixelY)
		{
			for (const OutlinedUnit &outlined : _outlinedUnits)
			{
				if (pixelY < outlined.top || pixelY > outlined.bottom) continue;
				for (int pixelX = outlined.left; pixelX <= outlined.right; ++pixelX)
				{
					double ray[3], along;
					rayDirectionThrough(pixelX, pixelY, ray);
					if (!FirstPerson::cardRay(outlined.card, _eye, ray, along) || along <= 0.0) continue;
					// How far ahead it is, as the depth buffer measures (true proportions, along the view).
					const double ahead = ray[0] * along * _forward[0] + ray[1] * along * _forward[1] + ray[2] * along * ZScale * _forward[2];
					const int index = pixelY * width + pixelX;
					if (ahead < 1.0 || ahead > _depthBuffer[index] + _testedPictureSlack) continue;
					if (_outlineOwner[index] && _outlineDepth[index] <= ahead) continue;
					_outlineOwner[index] = outlined.outline;
					_outlineDepth[index] = (float)ahead;
					_outlineRowLeft[pixelY] = std::min(_outlineRowLeft[pixelY], pixelX);
					_outlineRowRight[pixelY] = std::max(_outlineRowRight[pixelY], pixelX);
				}
			}
		}
	}
}

/**
 * The units a mirror can show (setting "Reflections", the owner: "Windows and metals should also have unit and enemy
 * reflections besides the world"): everyone standing whom the squad sees, the soldier looked through too (who sees
 * himself in a window), the nearest MirrorUnitsMost within MirrorUnitReach of the eye. Each as an upright card with its
 * own drawings from all eight sides (see FirstPerson::mirrorCard, spriteColorsOf): the mirrored ray meets the card
 * turned square to where the ray comes from and takes the drawing of the side seen from there, so a mirror shows the
 * side of a unit turned to it. The drawings, not the cube bodies of "Voxel units": the bodies are made from them, and
 * no ray can walk a body's cubes on the card.
 * As numbers for the graphics card: how many; then for each MirrorUnitNumbers (where the anchor is across the map, in
 * sixteenths of a voxel, x and y in one number; its height; a spare; a picture row's height in 1024ths; the anchor pixel
 * with whether the art below it shows and the light on the unit; where its pictures begin, counted from the first
 * number); then each unit's eight pictures, four pixels a number.
 * @param numbers Set to the numbers (one number, 0, with nobody to show).
 */
void FirstPersonView::mirrorUnits(std::vector<Sint32> &numbers) const
{
	numbers.assign(1, 0);
	std::vector<std::pair<double, BattleUnit*>> near;
	const bool debug = _save->getDebugMode();
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (unit->isOut() || !unit->getTile() || (!debug && !unit->getVisible()) || isObliterated(unit) || dissolvedActor(unit))
		{
			continue;
		}
		const int unitSize = unit->getArmor()->getSize();
		const double away = std::hypot(unit->getPosition().x * 16.0 + 8.0 * unitSize - _steadyEye[0], unit->getPosition().y * 16.0 + 8.0 * unitSize - _steadyEye[1]);
		if (away <= MirrorUnitReach) near.push_back({ away, unit });
	}
	std::sort(near.begin(), near.end(), [](const std::pair<double, BattleUnit*> &a, const std::pair<double, BattleUnit*> &b) {
		return a.first != b.first ? a.first < b.first : a.second->getId() < b.second->getId();
	});
	if ((int)near.size() > MirrorUnitsMost) near.resize(MirrorUnitsMost);
	const size_t pictureNumbers = (size_t)SpriteBufferSize * SpriteBufferSize / 4;
	numbers.reserve(1 + near.size() * (MirrorUnitNumbers + 8 * pictureNumbers));
	numbers.resize(1 + near.size() * MirrorUnitNumbers, 0);
	int count = 0;
	for (const auto &seen : near)
	{
		BattleUnit *unit = seen.second;
		FirstPerson::MirrorCard card;
		if (!FirstPerson::mirrorCard(_save, unit, card))
		{
			continue;
		}
		// (the light on it as on its picture in the view, at its chest: see drawUnits)
		const float chest[3] = { (float)card.anchor[0], (float)card.anchor[1], (float)card.anchor[2] + 12.0f };
		const int shade = (int)std::lround(std::clamp(lightAt(chest[0], chest[1], chest[2]) - pointLight(chest, nullptr, false) - flareLight(chest, nullptr, false) * 8.0f, 0.0f, 15.0f));
		Sint32 *record = &numbers[1 + (size_t)count * MirrorUnitNumbers];
		record[0] = std::clamp((Sint32)std::lround(card.anchor[0] * 16.0), 0, 65535) | (std::clamp((Sint32)std::lround(card.anchor[1] * 16.0), 0, 65535) << 16);
		record[1] = (Sint32)std::lround(card.anchor[2] * 16.0);
		record[3] = (Sint32)std::lround(card.scale * 1024.0);
		record[4] = card.anchorX | (card.anchorY << 8) | (card.rowsBelow ? 1 << 16 : 0) | (shade << 20);
		record[5] = (Sint32)numbers.size(); // (counted from the first number, the count)
		// (a unit going down, its body drawn holding the way it faced while the game turns it round to fall, see
		// VoxelUnits::lastFacing: its pictures held too, so its reflection doesn't turn round and round where it stands; a
		// player, GitHub issue #291: a dying alien's reflection "spins around in place before dying")
		const bool voxelBodies = _iso ? (_isoExtras & IsoExtraVoxelUnits) != 0 : Options::fpsVoxelUnits;
		const bool held = voxelBodies && unit->isOutThresholdExceed();
		for (int side = 0; side < 8; ++side)
		{
			const std::vector<Uint8> &colors = FirstPerson::spriteColorsOf(_save, unit, side, held);
			const size_t at = numbers.size();
			numbers.resize(at + pictureNumbers, 0);
			if (colors.size() == pictureNumbers * 4)
			{
				// (four pixels a number, the first in its lowest byte, whatever the machine's byte order)
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
				std::memcpy(&numbers[at], colors.data(), pictureNumbers * 4);
#else
				for (size_t number = 0; number < pictureNumbers; ++number)
				{
					const Uint8 *four = &colors[number * 4];
					numbers[at + number] = (Sint32)((Uint32)four[0] | ((Uint32)four[1] << 8) | ((Uint32)four[2] << 16) | ((Uint32)four[3] << 24));
				}
#endif
			}
		}
		++count;
	}
	numbers[0] = count; // (a unit left out leaves a record unused behind the last one: the pictures' places stay)
}

/**
 * Setting "Hitboxes" with "Realistic hitboxes", where the hitbox is the unit's picture: outlines
 * what the lines from the eye test of each picture (noted by noteTestedPictures), a line a pixel wide just
 * outside its edge in the colour of its side, as the boxes are drawn. A pixel is outlined when it
 * isn't that unit's, borders one of its pixels (the eight round it) and what shows there is behind
 * the unit (farther than that pixel of it): the picture's silhouette against what's behind it, so
 * a wall or a unit in front of part of it is never outlined (nor the floor in front of its feet).
 * A pixel bordering more than one outlined picture it's behind takes the nearest's colour. Like the
 * boxes' lines it fades in and out with Blink (dithered), glows with "Glowing outlines", and
 * whatever is drawn after the units (fire, smoke, shots) covers it. Then the notes are cleared.
 * Only the rows the outlined pictures cover are looked at, a pixel either side of each row's.
 */
void FirstPersonView::drawUnitOutlines()
{
	if (!_outlineColors.empty() && !(_gpuRecording && _gpuRecordOnly))
	{
		runOnAllThreads(&FirstPersonView::outlineBands);
	}
	// Leave the notes all 0 for the next frame: only the rows' spans were written.
	const int width = getWidth();
	for (int row = 0; row < (int)_outlineRowLeft.size(); ++row)
	{
		if (_outlineRowLeft[row] <= _outlineRowRight[row])
		{
			std::fill(_outlineOwner.begin() + row * width + _outlineRowLeft[row], _outlineOwner.begin() + row * width + _outlineRowRight[row] + 1, (Uint16)0);
		}
	}
	_outlining = false;
}

/**
 * The outlines round the units' pictures (see drawUnitOutlines) over bands of the view's rows,
 * taken one at a time from the shared counter until none are left: a job for all the view's
 * threads (see runOnAllThreads). Each pixel is worked out from the notes and the depth buffer
 * alone, which nothing here changes, so the bands don't depend on each other.
 */
void FirstPersonView::outlineBands()
{
	const int width = getWidth(), height = getHeight();
	const int bandCount = (height + BandRows - 1) / BandRows;
	const Uint8 glows = Options::fpsGlowingOutlines ? 1 : 0; // (setting "Glowing outlines")
	for (int band = _rayWorkers.nextPiece++; band < bandCount; band = _rayWorkers.nextPiece++)
	{
		const int bandBottom = std::min(height, band * BandRows + BandRows);
		for (int pixelY = band * BandRows; pixelY < bandBottom; ++pixelY)
		{
			// The pixels that may border an outlined picture: a pixel either side of the span of this
			// row's, the row above's and the row below's.
			int left = width, right = -1;
			for (int row = std::max(0, pixelY - 1); row <= std::min(height - 1, pixelY + 1); ++row)
			{
				left = std::min(left, _outlineRowLeft[row] - 1);
				right = std::max(right, _outlineRowRight[row] + 1);
			}
			left = std::max(0, left);
			right = std::min(width - 1, right);
			for (int pixelX = left; pixelX <= right; ++pixelX)
			{
				const int index = pixelY * width + pixelX;
				const Uint16 here = _outlineOwner[index];
				// The nearest outlined picture beside it that it's behind, if any (by how far ahead the
				// tested picture is there).
				Uint16 outline = 0;
				float nearest = _depthBuffer[index];
				for (int offsetY = -1; offsetY <= 1; ++offsetY)
				{
					const int y = pixelY + offsetY;
					if (y < 0 || y >= height) continue;
					for (int offsetX = -1; offsetX <= 1; ++offsetX)
					{
						const int x = pixelX + offsetX;
						if (x < 0 || x >= width) continue;
						const Uint16 owner = _outlineOwner[y * width + x];
						if (owner && owner != here && _outlineDepth[y * width + x] < nearest)
						{
							outline = owner;
							nearest = _outlineDepth[y * width + x];
						}
					}
				}
				if (!outline || (_outlineOpacity < 1.0f && dither(pixelX, pixelY) >= _outlineOpacity)) continue;
				*getRaw(pixelX, pixelY) = _outlineColors[outline - 1];
				_glowMask[index] = glows;
				_ownColours[index] = 2; // (a mark keeps its colour under night vision: see washBands; a player, GitHub issue #152)
			}
		}
	}
}

/**
 * Outlines a unit's hitbox (setting "Hitboxes"), recorded as lines to be drawn with the units
 * (see drawUnits): the voxels the game counts as the unit when a shot or a blow reaches it,
 * which the sprite only hints at. As the game has it (see
 * TileEngine::voxelCheck), the unit is its armor's footprint (a LOFT template for each tile it
 * covers, read mirrored on x, the four parts of a big unit in the game's order) standing from
 * just above its floor (and its hovering height) up to its height, kneeling or standing. The
 * outline is the footprint's edge at the bottom and the top, with four upright edges at its
 * furthest points, in the colour of the unit's side; it is hidden behind walls and behind the
 * unit's own sprite like anything else in the world.
 * @param unit The unit.
 * @param feet Where it's drawn: the middle of its footprint on its floor, in voxels.
 * @param floorZ Surface supporting the rendered unit in this camera.
 * @param opacity How much of the outline shows (fading in and out with the blinking setting).
 */
void FirstPersonView::recordHitbox(const BattleUnit *unit, const double feet[3], double floorZ, float opacity)
{
	const std::vector<Uint16> *loftData = _game->getMod()->getVoxelData();
	const int size = unit->getArmor()->getSize(), cells = 16 * size;
	// The footprint, one voxel column per cell: solid where the part's LOFT row has the bit.
	auto solid = [&](int x, int y) -> bool {
		if (x < 0 || y < 0 || x >= cells || y >= cells) return false;
		static const int bigParts[] = { 1, 0, 3, 2 }; // the game's order for a 2x2 unit's parts
		const int part = size > 1 ? bigParts[x / 16 + (y / 16) * 2] : 0;
		const size_t row = (size_t)unit->getLoftemps(part) * 16 + y % 16;
		return row < loftData->size() && ((*loftData)[row] & (1 << (15 - x % 16)));
	};
	// Where it stands: the footprint's north-west corner, and the bottom and top of the column
	// (the game's solid voxels run from one above its floor and hovering height to its height).
	const float originX = (float)(feet[0] - 8.0 * size), originY = (float)(feet[1] - 8.0 * size);
	// A two-voxel floor slab can swallow the bottom edge (especially
	// noticeable on short units). Clip the outline at the visible surface.
	// Keep the upper bound and hovering units at their actual hit heights.
	const float first = (float)(feet[2] + unit->getFloatHeight() + 1.0);
	const float bottom = std::max(first, (float)floorZ), top = first + unit->getHeight();
	if (bottom >= top) return;
	const Uint8 color = _colors.hitbox[unit->getFaction() == FACTION_PLAYER ? 0 : unit->getFaction() == FACTION_HOSTILE ? 1 : 2];
	// Each edge is recorded as a line, to be drawn with the units (see drawUnits, replayDrawList).
	auto recordLine = [&](const float from[3], const float to[3]) {
		DrawStep step;
		step.kind = DrawStep::Line;
		std::copy(from, from + 3, step.from);
		std::copy(to, to + 3, step.to);
		step.color = color;
		step.thickness = 1;
		step.opacity = opacity;
		step.glows = Options::fpsGlowingOutlines; // (setting "Glowing outlines")
		step.lineIsoLevel = _iso ? unit->getPosition().z : -1; // (3DIso: under what the map draws on the levels above it, see drawLine3D)
		_drawList.push_back(step);
	};

	// The footprint's edge, at the bottom and the top: each side of a solid cell with no solid
	// neighbour beyond it. Meanwhile, its furthest points on each axis, for the upright edges.
	float extremes[4][2] = { { 1e9f, 0 }, { -1e9f, 0 }, { 0, 1e9f }, { 0, -1e9f } }; // west, east, north, south
	for (int y = 0; y < cells; ++y)
	{
		for (int x = 0; x < cells; ++x)
		{
			if (!solid(x, y)) continue;
			const float x0 = originX + x, y0 = originY + y, x1 = x0 + 1.0f, y1 = y0 + 1.0f;
			const float sides[4][4] = { { x0, y0, x0, y1 }, { x1, y0, x1, y1 }, { x0, y0, x1, y0 }, { x0, y1, x1, y1 } };
			const bool open[4] = { !solid(x - 1, y), !solid(x + 1, y), !solid(x, y - 1), !solid(x, y + 1) };
			for (int side = 0; side < 4; ++side)
			{
				if (!open[side]) continue;
				for (float z : { bottom, top })
				{
					const float from[3] = { sides[side][0], sides[side][1], z }, to[3] = { sides[side][2], sides[side][3], z };
					recordLine(from, to);
				}
			}
			const float middleX = x0 + 0.5f, middleY = y0 + 0.5f;
			if (x0 < extremes[0][0]) { extremes[0][0] = x0; extremes[0][1] = middleY; }
			if (x1 > extremes[1][0]) { extremes[1][0] = x1; extremes[1][1] = middleY; }
			if (y0 < extremes[2][1]) { extremes[2][1] = y0; extremes[2][0] = middleX; }
			if (y1 > extremes[3][1]) { extremes[3][1] = y1; extremes[3][0] = middleX; }
		}
	}
	// The upright edges, at the furthest points west, east, north and south.
	for (const auto &point : extremes)
	{
		if (point[0] > 1e8f || point[0] < -1e8f || point[1] > 1e8f || point[1] < -1e8f) continue;
		const float from[3] = { point[0], point[1], bottom }, to[3] = { point[0], point[1], top };
		recordLine(from, to);
	}
}

/**
 * Finds the unit the player points at, once the frame's sprites are drawn (see
 * getUnitAtPointer): the one whose picture shows right where the player points, or else the
 * nearest one within PointerReach pixels of it (a unit far off is only a few pixels across).
 * Only what's drawn counts, so only units in sight, standing, and not hidden behind anything
 * (and not one down a moment ago, still drawn falling with "Quick deaths": it's down).
 * The same for a body lying on the floor (an unconscious unit's, see getBodyAtPointer), when
 * its picture is nearer the pointer than any standing unit's (a medi-kit's patient).
 */
void FirstPersonView::findUnitAtPointer()
{
	_unitAtPointer = nullptr;
	_bodyAtPointer = nullptr;
	int nearestUnit = 1 << 30, nearestBody = 1 << 30;
	for (int patchY = 0; patchY <= 2 * PointerReach; ++patchY)
	{
		for (int patchX = 0; patchX <= 2 * PointerReach; ++patchX)
		{
			const int distanceSq = (patchX - PointerReach) * (patchX - PointerReach) + (patchY - PointerReach) * (patchY - PointerReach);
			if (_pointerUnits[patchY][patchX] && !_pointerUnits[patchY][patchX]->isOut() && distanceSq < nearestUnit)
			{
				nearestUnit = distanceSq;
				_unitAtPointer = _pointerUnits[patchY][patchX];
			}
			if (_pointerBodies[patchY][patchX] && distanceSq < nearestBody)
			{
				nearestBody = distanceSq;
				_bodyAtPointer = _pointerBodies[patchY][patchX];
			}
		}
	}
	if (nearestUnit <= nearestBody)
	{
		_bodyAtPointer = nullptr; // (a standing unit's picture is nearer, or as near)
	}
}

/**
 * A soft dark patch on the ground under a unit, so it stands on the floor instead of floating:
 * recorded, to be drawn with the units (see drawUnits, replayDrawList). It lies on the floor's
 * surface, where the unit stands in the view (see standingHeight): at the game's foot of the
 * floor, inside the slab, the floor seen past a few tiles off missed it (GitHub issue #73).
 * @param feet The point on the ground under the unit's middle, in voxels.
 * @param radius The patch's radius, in voxels.
 */
void FirstPersonView::recordUnitShadow(const double feet[3], double radius)
{
	DrawStep step;
	step.kind = DrawStep::GroundShade;
	std::copy(feet, feet + 3, step.centre);
	step.centre[2] = standingHeight(feet);
	step.radius = radius;
	step.steps = 2;
	step.density = 1.8f;
	step.length = 0.0;
	_drawList.push_back(step);
}

/**
 * A unit's shadow from the tactical flare lighting it most (a player, GitHub issue #73: "let tac
 * flares cast unit shadows"; the owner: a stretched soft shadow): a soft dark patch on the ground
 * from its feet away from the flare, as long as the unit's height thrown from the flare's (up to
 * FlareShadowMaxLength: a flare on the ground throws it that far), widening towards its end and
 * fading out there, as dark as the flare is bright at the unit. None from a flare the unit can't
 * see (a ray from its chest), nor from one fainter than FlareShadowMinPower or right under it.
 * Recorded, to be drawn with the units (see drawGroundShade).
 * @param unit The unit.
 * @param feet The point on the ground under the unit's middle, in voxels.
 * @param radius Its soft shadow's radius, in voxels (the patch's width at the feet).
 */
void FirstPersonView::recordFlareShadow(const BattleUnit *unit, const double feet[3], double radius)
{
	// The flare that lights the unit most (as they light a unit: no adding up, see flareLight).
	const float chest[3] = { (float)feet[0], (float)feet[1], (float)feet[2] + 12.0f };
	const FlareLight *brightest = nullptr;
	float brightestPower = 0.0f;
	for (const FlareLight &flare : _flareLights)
	{
		const float power = flarePower(flare, std::sqrt((flare.pos[0] - chest[0]) * (flare.pos[0] - chest[0])
			+ (flare.pos[1] - chest[1]) * (flare.pos[1] - chest[1]) + (flare.pos[2] - chest[2]) * (flare.pos[2] - chest[2])));
		if (power > brightestPower)
		{
			brightest = &flare;
			brightestPower = power;
		}
	}
	if (!brightest || brightestPower < FlareShadowMinPower || shadowed(chest, brightest->pos))
	{
		return;
	}
	// Away from the flare along the ground, and how far: the unit's top (at the pictures' size)
	// thrown from the flare's height onto the ground, or the longest for a flare no higher.
	const double awayX = feet[0] - brightest->pos[0], awayY = feet[1] - brightest->pos[1], across = std::hypot(awayX, awayY);
	if (across < 1.0)
	{
		return;
	}
	const double height = (unit->getFloatHeight() + unit->getHeight()) * Options::fpsUnitSize / 100.0;
	const double flareAbove = brightest->pos[2] - feet[2];
	const double length = flareAbove > height + 1.0 ? std::min(FlareShadowMaxLength, across * height / (flareAbove - height)) : FlareShadowMaxLength;
	DrawStep step;
	step.kind = DrawStep::GroundShade;
	std::copy(feet, feet + 3, step.centre);
	step.centre[2] = standingHeight(feet); // (on the floor's surface, see recordUnitShadow)
	step.radius = radius;
	step.steps = std::clamp((int)std::lround(brightestPower * FlareShadowShades), 1, FlareShadowMaxSteps);
	step.density = 1.4f;
	step.away[0] = awayX / across;
	step.away[1] = awayY / across;
	step.length = std::max(length, radius);
	_drawList.push_back(step);
}

/**
 * A unit's shadow from the sun (setting "Shadows"; a player, GitHub issue #288: "voxel models deserve the shadows too, actual
 * shadows like terrain get"; the owner: "Simplest possible and leanest and performant but still nice looking voxel unit
 * shadows"): a soft dark patch on the ground, away from the sun, as long as the sun throws the unit's height (its rise over
 * its run), about as wide as the unit and narrowing towards the head's end (SunShadowWidening), as dark as the terrain's sun
 * shadows. A unit hovering throws it from where its feet's shadow falls. Only where the terrain has sun shadows: by day, out
 * of doors, not under the sea, rain or snow clouds, or in a void; none for a unit in shade already (a ray from its chest to
 * the sun, as the terrain's). Recorded, to be drawn with the units (see drawGroundShade); one ray a unit drawn.
 * @param unit The unit.
 * @param feet The point on the ground under the unit's middle, in voxels.
 * @param radius The shadow's half width at the feet, in voxels.
 */
void FirstPersonView::recordSunShadow(const BattleUnit *unit, const double feet[3], double radius)
{
	const float daylight = _colors.underwater || _colors.overcast || _sky == SkyVoid ? 0.0f : 1.0f - _colors.night;
	const float *sun = _colors.sunDir;
	const double run = std::hypot((double)sun[0], (double)sun[1]);
	if (daylight <= 0.3f || sun[2] <= 0.05f || run < 1e-3)
	{
		return;
	}
	const float chest[3] = { (float)feet[0], (float)feet[1], (float)feet[2] + unit->getFloatHeight() + 12.0f };
	const float towardsSun[3] = { chest[0] + sun[0] * 260.0f, chest[1] + sun[1] * 260.0f, chest[2] + sun[2] * 260.0f };
	if (shadowed(chest, towardsSun))
	{
		return;
	}
	const double scale = Options::fpsUnitSize / 100.0, throwOut = run / sun[2]; // (how far the sun throws a voxel of height)
	const double away[2] = { -sun[0] / run, -sun[1] / run }, hover = unit->getFloatHeight() * scale * throwOut;
	DrawStep step;
	step.kind = DrawStep::GroundShade;
	step.centre[0] = feet[0] + away[0] * hover;
	step.centre[1] = feet[1] + away[1] * hover;
	step.centre[2] = feet[2];
	step.centre[2] = standingHeight(step.centre); // (on the floor's surface, see recordUnitShadow)
	step.radius = radius;
	step.steps = std::max(1, (int)std::lround(SunShadowShades * daylight));
	step.density = SunShadowDensity;
	step.away[0] = away[0];
	step.away[1] = away[1];
	step.length = std::max(radius, unit->getHeight() * scale * throwOut);
	step.widening = SunShadowWidening;
	_drawList.push_back(step);
}

/**
 * The screen rectangle round a shade on the ground (see drawGroundShade): the four corners of the box round its disc,
 * or round a stretched patch from its start to its end at its widest, projected. With a corner behind the eye (the
 * eye stands on the shade, or beside a big one) the box is the whole view below nothing: each pixel is asked. (Such a
 * shade was not drawn at all: a scorch gone the moment one stood on its rim.)
 * @param centre The shade's centre on the ground, in voxels (a stretched patch's start).
 * @param reach How far it reaches from there to each side, in voxels.
 * @param endX, endY A stretched patch's end (a disc: its centre).
 * @param left, top, right, bottom In: an empty box (the view's width and height, -1, -1). Out: the box, not yet cut to the view.
 * @return False if all of it is behind the eye.
 */
bool FirstPersonView::groundShadeBox(const double centre[3], double reach, double endX, double endY, int &left, int &top, int &right, int &bottom) const
{
	int behind = 0;
	for (int corner = 0; corner < 4; ++corner)
	{
		const double cornerPoint[3] = { (corner & 1) ? std::max(centre[0], endX) + reach : std::min(centre[0], endX) - reach,
			(corner & 2) ? std::max(centre[1], endY) + reach : std::min(centre[1], endY) - reach, centre[2] + 0.5 };
		double screenX, screenY, cornerDepth;
		if (!projectToScreen(cornerPoint, screenX, screenY, cornerDepth))
		{
			++behind;
			continue;
		}
		left = std::min(left, (int)screenX); right = std::max(right, (int)screenX + 1);
		top = std::min(top, (int)screenY); bottom = std::max(bottom, (int)screenY + 1);
	}
	if (behind == 4) return false;
	if (behind > 0)
	{
		left = 0; top = 0; right = getWidth() - 1; bottom = getHeight() - 1;
	}
	return true;
}

/**
 * Darkens the ground in a soft disc (unit shadows, scorched earth), or in a patch stretched away
 * from a light (a unit's shadow from a flare, see recordFlareShadow): pixels whose floor lies
 * within it lose up to `steps` shades, thinning out (dithered) towards the edge (and a stretched
 * patch towards its end too, widening there). Only pixels showing the floor right there are
 * darkened, not a wall or a unit in front of it. Or paints them a colour instead (blood, see
 * drawBlood): its colour group, as dark as the colour or the pixel, whichever is darker (so the
 * floor's light and shade stay).
 * @param centre The disc's centre on the ground, in voxels (a stretched patch's start).
 * @param radius The disc's radius, in voxels (a stretched patch's half width at its start).
 * @param steps How many shades darker it makes the ground.
 * @param density How solid it is: above 1 the middle is solid and only the rim thins out.
 * @param bandTop, bandBottom Only the screen rows from bandTop up to (not including) bandBottom
 *        are darkened (a band of the view, see replayDrawList).
 * @param away The direction a stretched patch runs along the ground (x, y; a unit vector), or null for a disc.
 * @param length How far a stretched patch runs, in voxels.
 * @param paint The colour it paints the ground, or 0 to darken it by `steps`.
 * @param widening How many times its start's width a stretched patch is at its end (a flare's spreads, the sun's tapers;
 *        0: a flare's, FlareShadowWidening).
 */
void FirstPersonView::drawGroundShade(const double centre[3], double radius, int steps, float density, bool mark, int bandTop, int bandBottom,
	const double *away, double length, Uint8 paint, double widening)
{
	if (widening <= 0.0) widening = FlareShadowWidening;
	if (_gpuRecording)
	{
		gpuRecordGroundShade(centre, radius, steps, density, mark, away, length, paint, widening);
		if (_gpuRecordOnly) return;
	}
	// (3DIso: on the art's floor, which lies at its tile's bottom, where its marks' depth is: see _isoMarkDepth)
	const double isoCentre[3] = { centre[0], centre[1], centre[2] - GroundTop + 0.5 };
	if (_iso) centre = isoCentre;
	// The screen rectangle around it: the four corners of the box around the disc, or around the
	// stretched patch from its start to its end at its widest, projected (nothing drawn if any is
	// behind the camera), cut to the view.
	const bool stretched = away && length > 0.0;
	const double reach = stretched ? radius * std::max(1.0, widening) : radius;
	const double endX = stretched ? centre[0] + away[0] * length : centre[0], endY = stretched ? centre[1] + away[1] * length : centre[1];
	const int width = getWidth(), height = getHeight();
	int left = width, top = height, right = -1, bottom = -1;
	if (!groundShadeBox(centre, reach, endX, endY, left, top, right, bottom)) return;
	left = std::max(0, left); top = std::max(std::max(0, bandTop), top); right = std::min(width - 1, right); bottom = std::min(std::min(height, bandBottom) - 1, bottom);
	// Each pixel's ray meets the ground plane half a voxel above the centre: if that is within
	// the disc and it is the floor the pixel shows, darken the pixel.
	const double groundZ = centre[2] + 0.5;
	const float *sceneDepth = _iso && _isoMarkDepth.size() == _depthBuffer.size() ? _isoMarkDepth.data() : _depthBuffer.data();
	for (int pixelY = top; pixelY <= bottom; ++pixelY)
	{
		Uint8 *pixelRow = getRaw(0, pixelY);
		for (int pixelX = left; pixelX <= right; ++pixelX)
		{
			// The ray through the pixel, which must go down to meet the ground.
			double rayDirection[3];
			rayDirectionThrough(pixelX, pixelY, rayDirection);
			if (rayDirection[2] > -1e-4) continue;
			const double distanceAlongRay = (groundZ - _eye[2]) / rayDirection[2];
			if (distanceAlongRay <= 0.0) continue;
			// Its depth along the view axis, in true proportions like the depth buffer's, for a step of the ray and where it
			// meets the ground plane.
			const double depthPerStep = rayDirection[0] * _forward[0] + rayDirection[1] * _forward[1] + rayDirection[2] * ZScale * _forward[2];
			const double viewDepth = distanceAlongRay * depthPerStep; // true depth
			// Where the pixel's ray ends, from the disc's centre (offsetX, offsetY in voxels): on the ground plane, or nearer,
			// where something stands on it (a wall's foot, a step, a slope rising), at that. Not the plane behind it: a
			// pool on the far side of a wall painted the foot of the wall's near face (a tester, GitHub issue #300: "Blood
			// pools bleed THROUGH walls in a strange way"). A floor lies under the plane: as before.
			const double sceneHere = sceneDepth[pixelY * width + pixelX];
			const double shownAlong = sceneHere < viewDepth - GroundShadeInFront ? sceneHere / depthPerStep : distanceAlongRay;
			const double offsetX = _eye[0] + rayDirection[0] * shownAlong - centre[0],
				offsetY = _eye[1] + rayDirection[1] * shownAlong - centre[1];
			// How close to the middle (0 at the edge .. 1): of the disc; of a stretched patch,
			// across it (as wide as the disc at its start, `widening` times at its end)
			// and fading along it (the disc under the unit covers its start).
			float closeness;
			if (stretched)
			{
				const double along = offsetX * away[0] + offsetY * away[1], aside = std::abs(offsetX * away[1] - offsetY * away[0]);
				if (along < 0.0 || along > length) continue;
				const double share = along / length, halfWidth = radius * (1.0 + (widening - 1.0) * share);
				if (aside > halfWidth) continue;
				closeness = (float)((1.0 - aside / halfWidth) * (1.0 - share));
			}
			else
			{
				const double distanceFromCentre = std::sqrt(offsetX * offsetX + offsetY * offsetY);
				if (distanceFromCentre > radius) continue;
				closeness = (float)(1.0 - distanceFromCentre / radius);
			}
			// (only on the floor right there: within GroundShadeHeight of the ground's height, see there)
			const double slack = std::max(GroundShadeDepth, GroundShadeHeight * viewDepth / std::max(1.0, _eye[2] - groundZ));
			if (std::abs(sceneHere - viewDepth) > slack) continue;
			// Darker towards the middle: more of the pixels get the shade (dithered), each
			// darkened within its colour group.
			// Only permanent marks wash away. Cast shadows still fall on water.
			if (mark && (_glowMask[pixelY * width + pixelX] & WaterSurface)) continue;
			if (closeness * density > dither(pixelX, pixelY) && pixelRow[pixelX])
			{
				pixelRow[pixelX] = paint ? bloodPainted(paint, pixelRow[pixelX])
					: (Uint8)((pixelRow[pixelX] & 0xF0) | std::min(15, (pixelRow[pixelX] & 15) + steps));
			}
		}
	}
}

/**
 * The topmost row of a sprite with anything coloured in it.
 * @param sprite The sprite (palette colours, 0 transparent).
 * @return The row; the sprite's height if it's all transparent.
 */
static int topColouredRow(const Surface *sprite)
{
	const SDL_Surface *surface = const_cast<Surface*>(sprite)->getSurface(); // read only
	for (int row = 0; row < surface->h; ++row)
	{
		const Uint8 *pixels = (const Uint8 *)surface->pixels + row * surface->pitch;
		for (int column = 0; column < surface->w; ++column)
		{
			if (pixels[column]) return row;
		}
	}
	return surface->h;
}

/**
 * The bottom row of a sprite with anything coloured in it.
 * @param sprite The sprite (palette colours, 0 transparent).
 * @return The row; -1 if it's all transparent.
 */
static int bottomColouredRow(const Surface *sprite)
{
	const SDL_Surface *surface = const_cast<Surface*>(sprite)->getSurface(); // read only
	for (int row = surface->h - 1; row >= 0; --row)
	{
		const Uint8 *pixels = (const Uint8 *)surface->pixels + row * surface->pitch;
		for (int column = 0; column < surface->w; ++column)
		{
			if (pixels[column]) return row;
		}
	}
	return -1;
}

/**
 * Draws the top item lying on each discovered tile (weapons, corpses, ...) as a sprite on the
 * floor, lit by the game's light just above it, at the units' size (setting "Unit size").
 * Something lying on a tall object (a shelf, a crate, the top of stairs) is right under the
 * floor above, if there is one: the part of it that stands up from the floor is squashed to fit
 * under that floor, a voxel short of it, or it poked up through the floor into the room above.
 * The rows lying on the floor rise with the ground in front (a step, a slope; see lyingRise).
 * A big unit's corpse lies in parts, one on each of its tiles (the armor's corpse items, part
 * y * 2 + x on the tile x, y from its corner, as the game drops them): while all four are the top
 * items of their tiles, they're drawn as one picture, put together as the map draws them, laid at
 * the corner the four tiles share and scaled round it (a player's report: a 2x2 corpse looked
 * chopped to pieces, each part shrunk round its own tile and standing on its own).
 * With the setting "See-through corpses" (off at first: the owner's), each pile under the crosshair or free cursor is drawn
 * faint, at the ghost opacity (setting "Ghost opacity"), while the game's line through the
 * pointer meets something past it, not the floor it lies on (a player's report, GitHub issue
 * #35: very tall corpses, XPiratez's, hid what a shot reaches, though the game's shots pass
 * through items; the owner: the whole picture faint): what's behind it shows.
 */
/**
 * The tiles with something lying on them, in the map's order: from the battle's items, each of which knows the tile it lies on
 * (Tile::addItem and removeItem keep the two together), instead of asking every tile of the map. Asking them all was a whole
 * walk over the map's tiles a frame, twice (the items and the downed icons), over a millisecond of a 3DIso frame on a slow
 * processor whatever the picture's size (a player, GitHub issue #309).
 */
const std::vector<int> &FirstPersonView::tilesWithItems()
{
	_itemTiles.clear();
	const int tileCount = _save->getMapSizeXYZ();
	for (const BattleItem *item : *_save->getItems())
	{
		const Tile *tile = item->getTile();
		if (!tile) continue;
		const int index = _save->getTileIndex(tile->getPosition());
		if (index >= 0 && index < tileCount) _itemTiles.push_back(index);
	}
	std::sort(_itemTiles.begin(), _itemTiles.end());
	_itemTiles.erase(std::unique(_itemTiles.begin(), _itemTiles.end()), _itemTiles.end());
	return _itemTiles;
}

// Test every candidate against the current pointer. Using last frame's
// foremost pile here made two overlapping sprites alternate on every draw.
bool FirstPersonView::fadePile(const SpriteDraw &draw, const std::vector<Tile*> &tiles) const
{
	if (!Options::fpsSeeThroughCorpses || !_pointerAimed || _iso || _isoTurned || !draw.sprite) return false;
	const Position aimTile = _pointerAim.toTile();
	for (const Tile *tile : tiles)
		if (tile->getPosition() == aimTile) return false;

	auto distanceSquared = [&](double x, double y, double z) {
		x -= _eye[0]; y -= _eye[1]; z -= _eye[2];
		return x*x + y*y + z*z;
	};
	const double target = distanceSquared(_pointerAim.x + 0.5, _pointerAim.y + 0.5, _pointerAim.z + 0.5);
	return target > distanceSquared(draw.world[0], draw.world[1], draw.world[2])
		&& SpritePlane(*this, draw).underPointer(*this, draw);
}

void FirstPersonView::drawFloorItems()
{
	ItemSprite itemSprite(_spriteBuffer, _game->getMod(), _save, _save->getAnimFrame()); // on the game's animation counter, as the map draws
	// The items' size: the units' (setting "Unit size"), so a unit going down doesn't grow into
	// a bigger corpse, and what lies by it keeps to the same scale.
	const double itemScale = std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
	// The tiles whose item went into a whole big corpse already.
	std::vector<int> partsDrawn;
	// A big unit's corpse part lying on a tile: the corner of the 2x2 corpse it's part of, when
	// all four parts lie there as the top items, in their places (the same unit's, each the
	// armor's corpse item for its place).
	auto wholeCorpseCorner = [&](const Tile *tile, const BattleItem *item, Position &corner) {
		const BattleUnit *unit = item->getUnit();
		if (!unit || item->getRules()->getBattleType() != BT_CORPSE || unit->getArmor()->getSize() != 2) return false;
		const auto &parts = unit->getArmor()->getCorpseBattlescape();
		if (parts.size() < 4) return false;
		const Position at = tile->getPosition();
		for (const Position &candidate : { at, at - Position(1, 0, 0), at - Position(0, 1, 0), at - Position(1, 1, 0) })
		{
			bool whole = true;
			for (int part = 0; part < 4 && whole; ++part)
			{
				const Tile *partTile = _save->getTile(candidate + Position(part % 2, part / 2, 0));
				const BattleItem *partItem = partTile ? const_cast<Tile*>(partTile)->getTopItem() : nullptr;
				whole = partItem && partItem->getUnit() == unit && partItem->getRules() == parts[part];
			}
			if (whole)
			{
				corner = candidate;
				return true;
			}
		}
		return false;
	};
	// The pile pointed at past: faint, at the ghost opacity.
	_faintPile = { nullptr, std::clamp(Options::fpsGhostOpacity, 0, 100) / 100.0f };
	// Status markers are composited once, over the finished terrain (drawDownedIcons).
	// The items are recorded first, then drawn on all the view's threads at once (see
	// replayDrawList); each one's frame is composed in the sprite buffer and kept till then.
	int framesUsed = 0;
	for (const int tileIndex : tilesWithItems())
	{
		// Only tiles with something on them, that have been seen.
		// (Not while a quick fall plays there, nor while a body coming down from the air hasn't
		// landed there: the body and what it dropped come once it's down.)
		Tile *tile = _save->getTile(tileIndex);
		if (tile->getInventory()->empty() || !_tileViews[tileIndex].discovered
			|| std::find(partsDrawn.begin(), partsDrawn.end(), tileIndex) != partsDrawn.end() || FirstPerson::quickFallOn(_save, tile)
			|| FirstPerson::airFallLandsOn(_save, tile))
		{
			continue;
		}
		BattleItem *item = tile->getTopItem();
		if (!item || (item->getUnit() && isObliterated(item->getUnit())) // (one out cold blown apart: see obliterateBody)
			|| !isoLevelShown(tile->getPosition().z * (double)Position::TileZ + 1.0)) // (3DIso: on a level it shows)
		{
			continue;
		}
		// The tiles it lies on: its own, or a whole big corpse's four.
		Position corner;
		const bool wholeCorpse = wholeCorpseCorner(tile, item, corner);
		std::vector<Tile*> tilesUnder = { tile };
		if (wholeCorpse)
		{
			tilesUnder.clear();
			for (int part = 0; part < 4; ++part)
			{
				Tile *partTile = _save->getTile(corner + Position(part % 2, part / 2, 0));
				tilesUnder.push_back(partTile);
				partsDrawn.push_back(_save->getTileIndex(partTile->getPosition()));
			}
		}
		// Where it lies: the middle of the tile's floor, or the corner a big corpse's tiles share,
		// on the highest of their floors; skip it if it's behind the camera or far off the sides.
		const Position tilePosition = tile->getPosition();
		double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0, tilePosition.z * 24.0 - tile->getTerrainLevel() };
		if (wholeCorpse)
		{
			ground[0] = corner.x * 16.0 + 16.0;
			ground[1] = corner.y * 16.0 + 16.0;
			for (const Tile *partTile : tilesUnder) ground[2] = std::max(ground[2], corner.z * 24.0 - partTile->getTerrainLevel());
		}
		double screenX, screenY, depth;
		const double lift = FirstPerson::bodyDropLift(_save, item);
		const double shown[3] = { ground[0], ground[1], ground[2] + lift };
		if ((lift > 0.0 && !isoLevelShown(shown[2] + 1.0))
			|| !projectToScreen(shown, screenX, screenY, depth) || screenX < -200 || screenX > getWidth() + 200)
		{
			continue;
		}
		// Compose the item's floor sprite in the buffer (unlit) and lay it on the floor's surface:
		// the art below the middle of the floor's diamond lies flat, the rest stands. A big corpse's
		// parts go where the map draws them, like the 2x2 tiles they cover, back to front, and its
		// middle is the corner the four share.
		_spriteBuffer->clear();
		const int shade = (int)std::lround(std::clamp(lightAt((float)ground[0], (float)ground[1], (float)ground[2] + 4.0f), 0.0f, 15.0f));
		if (wholeCorpse)
		{
			for (int part = 0; part < 4; ++part)
			{
				const int x = part % 2, y = part / 2;
				itemSprite.draw(tilesUnder[part]->getTopItem(), 16 + (x - y) * 16, 8 + (x + y) * 8, 0);
			}
		}
		else
		{
			itemSprite.draw(item, 16, 8, 0);
		}
		DrawStep step;
		step.kind = DrawStep::Sprite;
		step.sprite.sprite = keepComposedFrame(framesUsed);
		step.sprite.anchorX = 32;
		step.sprite.anchorY = wholeCorpse ? 48 : 40;
		step.sprite.world[0] = ground[0];
		step.sprite.world[1] = ground[1];
		// On stairs and slopes (a player: items there, seen from the side, sank half into them;
		// the owner: "just on top of stairs at half height") it lies level at the height of the
		// ground under its middle (the plane through the ground round it, on the steps' edges:
		// see groundPlane; failing that, the floor's top, see standingHeight), drawn over the
		// steps round it: the depth test gives way by as much as the ground rises within its
		// reach, up to SlopeItemDepthBiasMax voxels. (Only where a tile under it has a terrain level,
		// as stairs, ramps and slopes do: a flat floor's top is simply its slab's; and not under a
		// floor: a corpse on a shelf below a terrace, lifted onto the shelf's edge and drawn over
		// what's round it, showed through the terrace's floor. A stairwell is open above.)
		const double planeReach = wholeCorpse ? GroundPlaneReachCorpse : GroundPlaneReach;
		double planeHeight = 0.0, planeSlope[2] = { 0.0, 0.0 };
		bool raised = false, underFloor = false;
		for (Tile *under : tilesUnder)
		{
			raised = raised || under->getTerrainLevel() != 0;
			const Tile *aboveTile = _save->getAboveTile(under);
			underFloor = underFloor || (aboveTile && !aboveTile->hasNoFloor());
		}
		const bool onPlane = raised && !underFloor && groundPlane(ground, planeReach, planeHeight, planeSlope);
		step.sprite.world[2] = std::max(onPlane ? planeHeight : ground[2], standingHeight(ground)) + lift;
		step.sprite.depthBias = std::min(std::hypot(planeSlope[0], planeSlope[1]) * planeReach, SlopeItemDepthBiasMax);
		step.sprite.shade = shade;
		step.sprite.scale = itemScale;
		step.sprite.pose = SpritePose::Lying;
		step.sprite.pile = tilesUnder[0];
		// An unconscious unit lying in the pile (any of a big corpse's tiles): its picture can be
		// pointed at (a medi-kit's patient). A unit lying there hit a moment ago (or killed where it
		// lay): the pile flashes as a standing unit does when hit (settings "Hit flash" and "Muzzle
		// flashes"; a player, GitHub issue #74), at most once however many are hit.
		const Uint32 now = SDL_GetTicks();
		float flash = 0.0f;
		for (Tile *under : tilesUnder)
		{
			for (BattleItem *pileItem : *under->getInventory())
			{
				BattleUnit *lying = pileItem->getUnit();
				if (!lying)
				{
					continue;
				}
				if (!step.sprite.body && lying->getStatus() == STATUS_UNCONSCIOUS)
				{
					step.sprite.body = lying;
				}
				auto watched = _watchedUnits.find(lying);
				if (Options::fpsMuzzleFlash && Options::fpsHitFlash && watched != _watchedUnits.end() && watched->second.hitTick && now - watched->second.hitTick < HitFlinchTime)
				{
					flash = std::max(flash, 1.0f - (now - watched->second.hitTick) / (float)HitFlinchTime);
				}
			}
		}
		step.sprite.shade = (int)std::lround(std::clamp(shade - flash * HitFlashShade, 0.0f, 15.0f));
		// The ground in front rising (a step, a slope): the lying rows rise with it, within their reach.
		const int lyingRows = bottomColouredRow(step.sprite.sprite) - step.sprite.anchorY + 1;
		if (lyingRows > 0 && lift <= 0.0)
		{
			step.sprite.lyingSlope = lyingRise(step.sprite.world, lyingRows * LyingRowVoxels * itemScale);
		}
		// Room to stand up in under the floor above (its slab starts at the next level's foot),
		// against the sprite's coloured rows above the anchor, a voxel high each at full size.
		double headroom = 1e9;
		for (Tile *under : tilesUnder)
		{
			const Tile *aboveTile = _save->getAboveTile(under);
			if (aboveTile && !aboveTile->hasNoFloor())
			{
				headroom = std::min(headroom, (tilePosition.z + 1) * 24.0 - 1.0 - step.sprite.world[2]);
			}
		}
		const int standingRows = step.sprite.anchorY - topColouredRow(step.sprite.sprite);
		const double standingVoxels = standingRows * itemScale;
		if (headroom < 1e9 && standingRows > 0 && standingVoxels > headroom)
		{
			step.sprite.standingSquash = std::max(0.05, headroom) / standingVoxels;
		}
		// Setting "Voxel units": the corpse on top a unit's that was drawn as its voxel body (dead, or knocked out: one
		// tile big) lies here as that body, on its back as it fell (see drawUnits), its hands empty (what it held is in
		// the pile), faint when the pile is (see-through corpses); not under a floor it would poke through.
		// (Not a corpse whose own picture is blank: the map shows nothing of it, and neither does the 3D view. XPiratez's
		// ghosts leave such a corpse, an item of no size with an empty picture; a player, GitHub issue #245: "a ghost gal
		// ... dies, and leaves a 3d corpse, despite none in iso".)
		BattleUnit *owner = item->getUnit();
		const VoxelUnitModel *lying = Options::fpsVoxelUnits && owner && owner->isOut() && !wholeCorpse && bottomColouredRow(step.sprite.sprite) >= 0
			&& step.sprite.standingSquash >= 1.0 && owner->getArmor()->getSize() == 1 ? _voxelUnits->lastBody(owner) : nullptr;
		// (A big unit's whole corpse, its four parts in their places: its wreck as the map draws it, given volume, lying
		// the way the unit faced when it went down, as a one-tile body does; a player, GitHub issue #245: big units'
		// corpses "always face toward iso screen". The game turns a unit to the screen as it dies, so one that went
		// down unseen, or before the battle was loaded, lies as the map shows it. Parts carried apart are their pictures.)
		const VoxelUnitModel *wreck = Options::fpsVoxelUnits && owner && owner->isOut() && wholeCorpse ? _voxelUnits->lastBody(owner) : nullptr;
		// (A body lying there stands up from the floor, where its picture lay flat: a heap hides the legs of who stands
		// behind it, a wreck far more, and the picture's rule, the crosshair on it and the aim ending on another tile,
		// rarely held: aiming at the enemy over a heap the crosshair is on the enemy, and a wreck's four tiles take
		// nearly every line that crosses it. The owner saw all three: a heap solid before an enemy, a wreck never
		// see-through, and "it does turn, but too faintly to notice". So a body is see-through whenever it lies in the
		// way: the aim's line passes over it, within its reach on the ground, and ends beyond it; and fainter than a
		// picture, VoxelCorpseFaint of the ghost opacity: its cubes stand a layer behind another.)
		// (By where it lies and where the aim goes alone, not by whether its pixels are under the crosshair: drawn
		// see-through it leaves holes there, the crosshair found no body in them the next frame, and it was solid again:
		// the owner, a downed Cyberdisc "flashes transparent when I am near but turns solid again".)
		// (And only where it is in the way: the aim ends on a unit standing behind it, whose legs it hides, or goes
		// through the body to a place beyond it (see below). Looking straight ahead over the bodies at one's feet,
		// at a wall across the room, they stay solid: a player, GitHub issue #190, "looking straight ahead over them,
		// the units become invisible despite not looking at the voxel MODEL".)
		double bodyOpacity = 1.0;
		if ((lying || wreck) && Options::fpsSeeThroughCorpses && _pointerAimed)
		{
			const double reach = wreck ? VoxelWreckReach : VoxelCorpseReach;
			const double wayX = _pointerAim.x + 0.5 - _eye[0], wayY = _pointerAim.y + 0.5 - _eye[1], length = std::hypot(wayX, wayY);
			const double toX = step.sprite.world[0] - _eye[0], toY = step.sprite.world[1] - _eye[1];
			const double along = length > 0.0 ? (toX * wayX + toY * wayY) / length : 0.0;
			const double beside = length > 0.0 ? std::abs(toX * wayY - toY * wayX) / length : 1e9;
			// (Or the aim goes down past it: it ends half a level or more under the body, and its line meets the body's
			// floor within its reach. Looking down a UFO's lift shaft, a body lying on the lift's pad, the aim ends on
			// the pad below, right under the body, and it stayed solid: a player, GitHub issue #291, "Corpses ontop of
			// ufo lift tunnels block visibility, you cannot see down through lift".)
			const double floorAt = step.sprite.world[2], aimAt = _pointerAim.z + 0.5;
			if (aimAt < floorAt - VoxelCorpseDownPast && _eye[2] > floorAt)
			{
				const double share = (_eye[2] - floorAt) / (_eye[2] - aimAt);
				if (std::hypot(_eye[0] + wayX * share - step.sprite.world[0], _eye[1] + wayY * share - step.sprite.world[1]) <= reach) bodyOpacity = _faintPile.opacity;
			}
			if (bodyOpacity >= 1.0 && along > 0.0 && beside <= reach && length > along + reach)
			{
				// (Before a unit standing behind it, whose legs it hides. Else only where the body itself is between the
				// eye and the place aimed at: the aim's line goes through it, under the top it really has where it leaves
				// the body's reach, and ends a tile or more past it. A wreck was taken as 14 voxels high whatever it was,
				// and any aim a little downwards anywhere near one made it a ghost, the crosshair on the wreck itself
				// too: a Reaper down after a blast, seen through with its far side showing, "makes a unit ghostly", a
				// player, GitHub issue #222.)
				const double farHeight = _eye[2] + (_pointerAim.z + 0.5 - _eye[2]) * std::min(length, along + reach) / length;
				double top = step.sprite.world[2];
				if (const VoxelUnitModel::FallShape *shape = (wreck ? wreck : lying)->fallAt(1.0))
				{
					float highest = 0.0f;
					for (float up : shape->up) highest = std::max(highest, up);
					top += highest * itemScale * (wreck ? wreck : lying)->unit;
				}
				const Tile *ends = _save->getTile(_pointerAim.toTile());
				const BattleUnit *behind = ends ? ends->getUnit() : nullptr;
				if ((behind && !behind->isOut()) || (farHeight <= top && length > along + reach + VoxelCorpsePast)) bodyOpacity = _faintPile.opacity;
			}
		}
		if (bodyOpacity < 1.0) bodyOpacity *= VoxelCorpseFaint;
		if (wreck && wreck->fallAt(1.0))
		{
			auto well = _facingsWell.find(owner);
			recordVoxelUnit(*wreck, -1, well != _facingsWell.end() ? well->second : 3, 3, false, step.sprite.world, NoFloorCut, step.sprite.shade, itemScale, nullptr, 1.0, false,
				step.sprite.body, step.sprite.pile, bodyOpacity, NoCeilingCut, charredBody(owner));

			continue;
		}
		if (lying)
		{
			auto well = _facingsWell.find(owner);
			const double fall = collapseFall(owner, SDL_GetTicks());
			recordVoxelUnit(*lying, -1, well != _facingsWell.end() ? well->second : owner->getDirection(), 3, false, step.sprite.world, NoFloorCut,
				step.sprite.shade, itemScale, nullptr, fall >= 0.0 ? fall : 1.0, false, step.sprite.body, step.sprite.pile, bodyOpacity, NoCeilingCut, charredBody(owner));

			continue;
		}
		if (fadePile(step.sprite, tilesUnder)) step.sprite.seeThrough = &_faintPile;
		useSmoothVersion(step.sprite);
		_drawList.push_back(step);

	}
	// Then draw them all.
	replayDrawList();
}

/**
 * Keeps what's composed in the sprite buffer (a unit's frame, an item's) for a sprite recorded
 * to be drawn later (see replayDrawList): copies it into the next free composed frame, made the
 * first time it's needed and kept for the next frames.
 * @param framesUsed How many composed frames the stage uses so far; counts this one.
 * @return The frame holding the copy.
 */
Surface *FirstPersonView::keepComposedFrame(int &framesUsed)
{
	if (framesUsed == (int)_composedFrames.size())
	{
		_composedFrames.push_back(new Surface(SpriteBufferSize, SpriteBufferSize));
	}
	Surface *frame = _composedFrames[framesUsed++];
	const SDL_Surface *composed = _spriteBuffer->getSurface();
	SDL_Surface *kept = frame->getSurface();
	for (int y = 0; y < SpriteBufferSize; ++y)
	{
		std::copy_n((const Uint8 *)composed->pixels + y * composed->pitch, SpriteBufferSize, (Uint8 *)kept->pixels + y * kept->pitch);
	}
	return frame;
}

/**
 * Draws a sprite part way through dissolving into the next animation frame (ordered dither),
 * so animations such as smoke, fire and explosions flow instead of stepping. The two frames
 * are mixed pixel by pixel into a buffer with a 4x4 dither pattern, more of the next frame the
 * further the blend, and the shapes meet half way: both frames are stretched to the size in
 * between, around the base they rise from. Close up both frames are upscaled first.
 * @param from The frame showing now.
 * @param to The next frame (without it, or of another size, `from` is drawn alone).
 * @param blend How far into the change: 0 all `from` .. 1 all `to`.
 * @param anchorX The frames' pixel column that stands at the point.
 * @param anchorY The frames' pixel row that stands at the point.
 * @param world The point, in voxels.
 * @param depthBias How much nearer than the point it counts for the depth test, in voxels.
 * @param shade Palette shades to darken it by.
 * @param mixColours Where both frames have a pixel, the two colours are mixed by the blend (the palette's nearest to the
 *        mix, in FlameMixSteps steps) instead of one or the other being picked by the dither: fire flows from frame to
 *        frame without the speckle (the owner: "make classic fire animation a bit smoother"). Where only one frame has a
 *        pixel, the dither still brings it in or takes it out.
 */
void FirstPersonView::drawSpriteBlend(const Surface *from, const Surface *to, double blend, int anchorX, int anchorY, const double world[3],
	double depthBias, int shade, bool mixColours)
{
	if (!from)
	{
		return;
	}
	// Nothing to blend with: just the frame.
	if (!to || blend <= 0.0 || to->getWidth() != from->getWidth() || to->getHeight() != from->getHeight())
	{
		drawSpriteSmooth(from, anchorX, anchorY, world, depthBias, shade);
		return;
	}
	// Close up both frames are upscaled first (the boxes are measured on the originals, then
	// scaled up with them: each original pixel becomes factor x factor pixels).
	SpriteBox fromBox = spriteBox(from), toBox = spriteBox(to);
	double scale = 1.0;
	const int factor = spriteUpscaleFactor();
	const Surface *bigFrom = upscaleHere(world, 1.0) ? upscaled(from, factor) : nullptr;
	const Surface *bigTo = bigFrom ? upscaled(to, factor) : nullptr;
	if (bigFrom && bigTo)
	{
		from = bigFrom;
		to = bigTo;
		anchorX *= factor;
		anchorY *= factor;
		scale = 1.0 / factor;
		for (SpriteBox *box : { &fromBox, &toBox })
		{
			box->x0 *= factor; box->y0 *= factor;
			box->x1 = box->x1 * factor + factor - 1; box->y1 = box->y1 * factor + factor - 1;
		}
	}
	// The two dissolved are made once a frame and kept through it: a fire burns on many tiles at once, the same few
	// pairs of frames at the same moment on all of them, and each tile made its own, sent to the card by its bytes (two
	// thousand burning tiles: 17 ms a frame. A player, GitHub issue #239, "fire in excessive amounts kills frames").
	const int width = from->getWidth(), height = from->getHeight();
	const bool mixed = mixColours && !_nearestRgb.empty();
	auto show = [&](const BlendedSprite &made) {
		SpriteDraw draw;
		draw.sprite = made.picture.get();
		draw.crop = made.crop;
		draw.anchorX = anchorX; draw.anchorY = anchorY;
		std::copy(world, world + 3, draw.world);
		draw.depthBias = depthBias; draw.shade = shade; draw.scale = scale;
		draw.steady = true;
		drawSprite(draw);
		// The pixels only one of the two frames has, laid over what is behind them by how far they have faded: see-through,
		// as the smoke is, so a flame's edge comes and goes softly instead of in dots.
		if (made.fading)
		{
			SeeThroughSprite fadingPixels = { made.opacity.data(), 1.0f };
			fadingPixels.steady = true;
			draw.sprite = made.edge.get();
			draw.seeThrough = &fadingPixels;
			drawSprite(draw);
		}
	};
	for (size_t known = 0; known < _blendedCount; ++known)
	{
		const BlendedSprite &made = _blended[known];
		if (made.from == from && made.to == to && made.blend == blend && made.mixed == mixed)
		{
			show(made);
			return;
		}
	}
	if (_blendedCount == _blended.size()) _blended.emplace_back();
	BlendedSprite &made = _blended[_blendedCount++];
	made.from = from; made.to = to; made.blend = blend; made.mixed = mixed; made.fading = false; made.crop = {};
	if (!made.picture || made.picture->getWidth() != width || made.picture->getHeight() != height) made.picture = std::make_unique<Surface>(width, height);
	Surface *buffer = made.picture.get();
	// A 4x4 ordered dither in sprite space: the pattern travels with the sprite, so it doesn't
	// crawl. (The same Bayer matrix as the shared one, in whole sixteenths.) Pixels whose level
	// is below the threshold show the next frame.
	static const int bayerLevels[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	const int threshold = (int)(blend * 16.0);
	// (Mixing colours: how far, in whole steps, and the palette to mix in.)
	const int FlameMixSteps = 32;
	const int mixStep = (int)(blend * FlameMixSteps);
	const SDL_Color *palette = getPalette();
	const int fadeLevel = (int)(blend * SeeThroughLevels);
	bool fading = false;
	SDL_Surface *edgeSurface = nullptr;
	if (mixed)
	{
		// (The picture and the opacities of the pixels that fade: of the frames' size, cleared.)
		if (!made.edge || made.edge->getWidth() != width || made.edge->getHeight() != height) made.edge = std::make_unique<Surface>(width, height);
		edgeSurface = made.edge->getSurface();
		for (int y = 0; y < height; ++y) std::fill_n((Uint8 *)edgeSurface->pixels + y * edgeSurface->pitch, width, (Uint8)0);
		made.opacity.assign((size_t)width * height, 0);
	}
	// And the shapes meet half way: both frames stretched to the size in between, around the base
	// they rise from, so a growing explosion is one shape growing, not two ghosting into each other.
	const SDL_Surface *fromSurface = const_cast<Surface*>(from)->getSurface(), // read only
		*toSurface = const_cast<Surface*>(to)->getSurface();
	SDL_Surface *outSurface = buffer->getSurface();
	auto pixel = [](const SDL_Surface *surface, int x, int y) { return ((const Uint8 *)surface->pixels)[y * surface->pitch + x]; };
	// An empty frame has no shape to stretch: just dither the two frames together as they are.
	if (!fromBox.valid || !toBox.valid)
	{
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x)
				((Uint8 *)outSurface->pixels)[y * outSurface->pitch + x] = bayerLevels[y & 3][x & 3] < threshold
					? pixel(toSurface, x, y) : pixel(fromSurface, x, y);
		show(made);
		return;
	}
	// The size in between (the boxes' sizes blended), and the base each shape rises from: the
	// middle of its box's bottom edge, blended too.
	const double progress = blend;
	const double fromBoxWidth = fromBox.x1 - fromBox.x0 + 1.0, fromBoxHeight = fromBox.y1 - fromBox.y0 + 1.0;
	const double toBoxWidth = toBox.x1 - toBox.x0 + 1.0, toBoxHeight = toBox.y1 - toBox.y0 + 1.0;
	const double midWidth = fromBoxWidth + (toBoxWidth - fromBoxWidth) * progress,
		midHeight = fromBoxHeight + (toBoxHeight - fromBoxHeight) * progress;
	const double fromBase[2] = { (fromBox.x0 + fromBox.x1 + 1) / 2.0, fromBox.y1 + 1.0 },
		toBase[2] = { (toBox.x0 + toBox.x1 + 1) / 2.0, toBox.y1 + 1.0 };
	const double midBase[2] = { fromBase[0] + (toBase[0] - fromBase[0]) * progress,
		fromBase[1] + (toBase[1] - fromBase[1]) * progress };
	// Where each output column and row reads from in either frame (-1: outside it); only the box
	// the stretched shapes can reach is worked out, the rest of the buffer is cleared.
	_blendColumns.resize(4 * (size_t)std::max(width, height));
	int *fromColumns = _blendColumns.data(), *toColumns = fromColumns + width,
		*fromRows = toColumns + width, *toRows = fromRows + height;
	// The source pixel for an output pixel: the output's base point maps onto the frame's own
	// base, and distances from it shrink by the stretch (the size in between / the frame's).
	auto source = [](double frameBase, double outputAt, double outputBase, double stretch, int length) {
		const int sourceIndex = (int)std::floor(frameBase + (outputAt + 0.5 - outputBase) / stretch);
		return sourceIndex >= 0 && sourceIndex < length ? sourceIndex : -1;
	};
	// The columns and rows, and the output box (left..right, top..bottom) that shows either shape.
	int left = width, right = -1, top = height, bottom = -1;
	for (int x = 0; x < width; ++x)
	{
		fromColumns[x] = source(fromBase[0], x, midBase[0], midWidth / fromBoxWidth, width);
		toColumns[x] = source(toBase[0], x, midBase[0], midWidth / toBoxWidth, width);
		if ((fromColumns[x] >= fromBox.x0 && fromColumns[x] <= fromBox.x1) || (toColumns[x] >= toBox.x0 && toColumns[x] <= toBox.x1))
		{
			left = std::min(left, x);
			right = x;
		}
	}
	for (int y = 0; y < height; ++y)
	{
		fromRows[y] = source(fromBase[1], y, midBase[1], midHeight / fromBoxHeight, height);
		toRows[y] = source(toBase[1], y, midBase[1], midHeight / toBoxHeight, height);
		if ((fromRows[y] >= fromBox.y0 && fromRows[y] <= fromBox.y1) || (toRows[y] >= toBox.y0 && toRows[y] <= toBox.y1))
		{
			top = std::min(top, y);
			bottom = y;
		}
	}
	made.crop = { left, top, right, bottom, left <= right && top <= bottom };
	// Fill the buffer row by row: transparent outside the box, and inside it each pixel from
	// one frame or the other by the dither pattern.
	for (int y = 0; y < height; ++y)
	{
		Uint8 *outRow = (Uint8 *)outSurface->pixels + y * outSurface->pitch;
		if (y < top || y > bottom)
		{
			std::fill(outRow, outRow + width, (Uint8)0);
			continue;
		}
		std::fill(outRow, outRow + std::max(0, left), (Uint8)0);
		if (right + 1 < width) std::fill(outRow + right + 1, outRow + width, (Uint8)0);
		const Uint8 *fromLine = fromRows[y] >= 0 ? (const Uint8 *)fromSurface->pixels + fromRows[y] * fromSurface->pitch : nullptr;
		const Uint8 *toLine = toRows[y] >= 0 ? (const Uint8 *)toSurface->pixels + toRows[y] * toSurface->pitch : nullptr;
		const int *ditherRow = bayerLevels[y & 3];
		for (int x = left; x <= right; ++x)
		{
			const Uint8 toColor = toLine && toColumns[x] >= 0 ? toLine[toColumns[x]] : 0, fromColor = fromLine && fromColumns[x] >= 0 ? fromLine[fromColumns[x]] : 0;
			if (!mixed)
			{
				outRow[x] = ditherRow[x & 3] < threshold ? toColor : fromColor;
			}
			else if (toColor && fromColor)
			{
				// Both frames draw here: the colour part way from one to the other, solid.
				const SDL_Color &start = palette[fromColor], &end = palette[toColor];
				auto channel = [&](int startValue, int endValue) { return (startValue * (FlameMixSteps - mixStep) + endValue * mixStep) / FlameMixSteps * 31 / 255; };
				outRow[x] = toColor == fromColor ? fromColor : _nearestRgb[(channel(start.r, end.r) << 10) | (channel(start.g, end.g) << 5) | channel(start.b, end.b)];
			}
			else
			{
				// Only one frame draws here: its pixel fades out, or the next one's in (see below), on a picture of its own.
				outRow[x] = 0;
				const int level = fromColor ? SeeThroughLevels - fadeLevel : toColor ? fadeLevel : 0;
				if (level > 0)
				{
					Uint8 *edgeRow = (Uint8 *)edgeSurface->pixels + y * edgeSurface->pitch;
					edgeRow[x] = fromColor ? fromColor : toColor;
					made.opacity[(size_t)y * width + x] = (Uint8)level;
					fading = true;
				}
			}
		}
	}
	made.fading = fading;
	show(made);
}

/**
 * The box round a sprite frame's pixels: the first and last columns and rows that have any
 * (inclusive), or not valid for an empty frame. Measured once per frame, then remembered.
 */
const FirstPersonView::SpriteBox &FirstPersonView::spriteBox(const Surface *sprite)
{
	auto found = _spriteBoxes.find(sprite);
	if (found != _spriteBoxes.end())
	{
		return found->second;
	}
	// Grow the box around every opaque pixel (colour 0 is transparent).
	SpriteBox box = { sprite->getWidth(), sprite->getHeight(), -1, -1, false };
	for (int y = 0; y < sprite->getHeight(); ++y)
	{
		for (int x = 0; x < sprite->getWidth(); ++x)
		{
			if (!sprite->getPixel(x, y)) continue;
			box.x0 = std::min(box.x0, x); box.y0 = std::min(box.y0, y);
			box.x1 = std::max(box.x1, x); box.y1 = std::max(box.y1, y);
			box.valid = true;
		}
	}
	return _spriteBoxes.emplace(sprite, box).first->second;
}

/**
 * The discreet map edge (setting): instead of the tape round the map, small red dots on the
 * floor along its edge, every EdgeDotSpacing voxels, just inside it, on the ground floor's top.
 * Each is a little square that keeps its size in the world (at least two pixels, so it still
 * shows far away), hidden by what stands in front of it like anything else, and fading into
 * the haze in the distance.
 */
void FirstPersonView::drawEdgeDots()
{
	if (!Options::fpsDiscreetEdge)
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const float mapX = _save->getMapSizeX() * 16.0f, mapY = _save->getMapSizeY() * 16.0f;
	const double focalLength = focalPixels();
	// One dot: projected, sized by its distance, drawn where nothing nearer is.
	auto dot = [&](float x, float y) {
		const double point[3] = { x, y, GroundTop };
		double screenX, screenY, depth;
		if (!projectToScreen(point, screenX, screenY, depth) || depth > _maxDistance) return;
		const int size = std::max(2, (int)std::lround(EdgeDotSize * focalLength / depth));
		const float haze = smoothstep(_maxDistance * 0.3f, _maxDistance, (float)depth);
		const int left = (int)std::lround(screenX - size / 2.0), top = (int)std::lround(screenY - size / 2.0);
		if (_gpuRecording)
		{
			gpuRecordDot(left, top, size, size, depth, shadeColor(_colors.edgeDot, (int)(_colors.ambient * 0.5f)), 0, 1.0f, 0, -1.0f, haze);
			if (_gpuRecordOnly) return;
		}
		for (int pixelY = std::max(0, top); pixelY < std::min(height, top + size); ++pixelY)
		{
			for (int pixelX = std::max(0, left); pixelX < std::min(width, left + size); ++pixelX)
			{
				if ((float)depth >= _depthBuffer[pixelY * width + pixelX] + 1.0f || haze > dither(pixelX, pixelY)) continue;
				*getRaw(pixelX, pixelY) = shadeColor(_colors.edgeDot, (int)(_colors.ambient * 0.5f));
			}
		}
	};
	// Along the four edges, a dot every EdgeDotSpacing voxels, half a spacing from each corner.
	for (float along = EdgeDotSpacing / 2.0f; along < mapX; along += EdgeDotSpacing)
	{
		dot(along, EdgeDotInset);
		dot(along, mapY - EdgeDotInset);
	}
	for (float along = EdgeDotSpacing / 2.0f; along < mapY; along += EdgeDotSpacing)
	{
		dot(EdgeDotInset, along);
		dot(mapX - EdgeDotInset, along);
	}
}

/**
 * Fire on discovered tiles, animated like on the isometric map: the same sprites from SMOKE.PCK
 * (its first four frames), with the frames dissolving into each other. The smoke is drawn
 * see-through after everything else (drawSeeThroughSmoke), and with Modern solid where the
 * soldier's sight runs out in it, by the rays (see SmokeTrace).
 */
void FirstPersonView::drawFire()
{
	SurfaceSet *smokeSprites = _game->getMod()->getSurfaceSet("SMOKE.PCK", false);
	if (!smokeSprites)
	{
		return;
	}
	// The four frames last 200 ms each like on the map; each dissolves into the next meanwhile.
	const Uint32 now = SDL_GetTicks();
	const int halfAnimFrame = (now / 200) % 4; // the map's name for it: a frame every second animation tick
	const double blend = (now % 200) / 200.0;
	const int tileCount = _save->getMapSizeXYZ();
	for (int tileIndex : _fireAndSmokeTiles) // (the tiles seen that burn or smoke, see snapshotTiles)
	{
		if (tileIndex >= tileCount) continue;
		// Only burning tiles (a burning tile has smoke too) that have been seen (a chain of
		// explosions' fire once its ripple has passed over the tile: see shownFire).
		Tile *tile = _save->getTile(tileIndex);
		if (!tile->getSmoke() || !shownFire(tileIndex, tile) || !_tileViews[tileIndex].discovered)
		{
			continue;
		}
		// Fire is the set's first four frames, unshaded (it shines).
		const int firstFrame = 0, shade = 0;
		// Each tile is a little out of step with the others (its animation offset), like on
		// the map; the frame shown dissolves into the next one, on the middle of the floor.
		const int phase = (halfAnimFrame + tile->getAnimationOffset()) % 4;
		const Position tilePosition = tile->getPosition();
		const double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0,
			tilePosition.z * 24.0 - tile->getTerrainLevel() };
		if (!isoLevelShown(tilePosition.z * 24.0 + 1.0)) continue; // (3DIso: on a level it shows)
		drawSpriteBlend(smokeSprites->getFrame(firstFrame + phase), smokeSprites->getFrame(firstFrame + (phase + 1) % 4), blend, 16, 32,
			ground, 2.0, shade, Options::fpsSmoothFire);
	}
	// The map's own flames (see partKind: a campfire, a torch's fire; objects that light their surroundings and have no
	// voxels): the part's art standing on its tile, unshaded, the frame the view's calm clock shows flowing into the next.
	const std::set<const MapData*> &flameParts = (_sharedModelsOwner ? _sharedModelsOwner : this)->_flameParts;
	for (int tileIndex = 0; !flameParts.empty() && tileIndex < tileCount; ++tileIndex)
	{
		Tile *tile = _save->getTile(tileIndex);
		const MapData *object = tile->getMapData(O_OBJECT);
		if (!object || !flameParts.count(object) || !_tileViews[tileIndex].discovered || !object->getDataset() || !object->getDataset()->getSurfaceset())
		{
			continue;
		}
		const Position tilePosition = tile->getPosition();
		const double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0, tilePosition.z * 24.0 - tile->getTerrainLevel() };
		if (!tileEffectVisible(tilePosition.z, ground)) continue;
		SurfaceSet *art = object->getDataset()->getSurfaceset();
		// (The sprite's pixel that stands on the middle of the tile's floor, as buildModel lands the voxels on the art.)
		drawSpriteBlend(art->getFrame(object->getSprite(_calmFrame)), art->getFrame(object->getSprite((_calmFrame + 1) % 8)), _animationBlend, 16, 32 + object->getYOffset(),
			ground, 2.0, 0, Options::fpsSmoothFire);
	}
	// The art of animated parts that their models can't show (see artOverlay: a torch's flame above its holder, a
	// hologram over its base, bubbles without a shape): as sprites standing in their tiles, in the tile's light unless
	// the part is a light itself, the frame the calm clock shows flowing into the next. With "Parts without shape" on
	// lifts and ladders only, the lights among them; off, none.
	FirstPersonView *owner = _sharedModelsOwner ? _sharedModelsOwner : this;
	if (owner->_anyArtOverlay && Options::fpsGhostParts != 0)
	{
		// Where such parts are: every tile's parts are looked at once in a while (a part shot away, a door opened),
		// not every frame (four look-ups a tile on a big map came to a millisecond or two a frame).
		if (--_overlaySpotsAge <= 0)
		{
			_overlaySpotsAge = 64;
			_overlaySpots.clear();
			for (int tileIndex = 0; tileIndex < tileCount; ++tileIndex)
			{
				const Tile *tile = _save->getTile(tileIndex);
				for (int part = 0; part < 4; ++part)
				{
					const MapData *mapData = tile->getMapData((TilePart)part);
					if (!mapData) continue;
					const auto found = owner->_artOverlays.find(mapData);
					if (found != owner->_artOverlays.end() && found->second.frames[0]) _overlaySpots.push_back(tileIndex * 4 + part);
				}
			}
		}
		for (const int spot : _overlaySpots)
		{
			const int tileIndex = spot / 4;
			if (tileIndex >= tileCount || (!_tileViews[tileIndex].discovered && !_tileViews[tileIndex].seen))
			{
				continue;
			}
			Tile *tile = _save->getTile(tileIndex);
			const MapData *mapData = tile->getMapData((TilePart)(spot % 4));
			const auto found = mapData ? owner->_artOverlays.find(mapData) : owner->_artOverlays.end();
			if (found == owner->_artOverlays.end() || !found->second.frames[0] || (Options::fpsGhostParts == 1 && !found->second.lit))
			{
				continue; // (the part is gone, or not one of the kinds the setting shows)
			}
			const ArtOverlay &overlay = found->second;
			const Position tilePosition = tile->getPosition();
			const double point[3] = { tilePosition.x * 16.0 + overlay.point[0], tilePosition.y * 16.0 + overlay.point[1], tilePosition.z * 24.0 + overlay.point[2] };
			if (!tileEffectVisible(tilePosition.z, point)) continue;
			drawSpriteBlend(overlay.frames[_calmFrame], overlay.frames[(_calmFrame + 1) % 8], _animationBlend, overlay.anchorX, overlay.anchorY,
				point, 2.0, overlay.lit ? 0 : _tileViews[tileIndex].light, Options::fpsSmoothFire);
		}
	}
}

/**
 * The first of the four frames of SMOKE.PCK the map shows for a density of smoke (1 .. 15 or
 * so), as it picks them for the mod's smoke layout; under the sea, its own frames.
 * @param smoke The tile's smoke.
 * @return The frame number.
 */
int FirstPersonView::firstSmokeFrame(int smoke) const
{
	int firstFrame = _save->getDepth() > 0 ? Mod::UNDERWATER_SMOKE_OFFSET : Mod::SMOKE_OFFSET;
	if (Mod::EXTENDED_SMOKE_OFFSET == 0)
		firstFrame += int(std::floor((smoke / 6.0) - 0.1));
	else if (Mod::EXTENDED_SMOKE_OFFSET == 1)
		firstFrame += int(std::floor((smoke / 6.0) - 0.1)) * 4;
	else
		firstFrame += (smoke - 1) / 5 * 4;
	return firstFrame;
}

/**
 * The colour of the game's smoke, from its frames for the thickest smoke: the colours of their
 * dots mixed and turned most of the way to grey (as the see-through smoke's are, see
 * softSmokeFrame), so the puffs, trails and dust drawn in it match the game's smoke.
 * Grey if the mod has no smoke frames.
 * @param rgb Set to the colour (0 .. 255 per channel).
 */
void FirstPersonView::smokeRgb(float rgb[3]) const
{
	rgb[0] = rgb[1] = rgb[2] = 130.0f;
	SurfaceSet *smokeSprites = _game->getMod()->getSurfaceSet("SMOKE.PCK", false);
	if (!smokeSprites || !_save)
	{
		return;
	}
	const SDL_Color *palette = getPalette();
	double sum[3] = { 0.0, 0.0, 0.0 };
	int dots = 0;
	const int firstFrame = firstSmokeFrame(15);
	for (int frameNumber = firstFrame; frameNumber < firstFrame + 4; ++frameNumber)
	{
		Surface *frame = smokeSprites->getFrame(frameNumber);
		if (!frame) continue;
		const SDL_Surface *frameSurface = frame->getSurface();
		for (int y = 0; y < frame->getHeight(); ++y)
		{
			for (int x = 0; x < frame->getWidth(); ++x)
			{
				const Uint8 color = ((const Uint8 *)frameSurface->pixels)[y * frameSurface->pitch + x];
				if (!color) continue;
				sum[0] += palette[color].r; sum[1] += palette[color].g; sum[2] += palette[color].b;
				++dots;
			}
		}
	}
	if (dots)
	{
		const float mixed[3] = { (float)(sum[0] / dots), (float)(sum[1] / dots), (float)(sum[2] / dots) };
		const float grey = mixed[0] * 0.3f + mixed[1] * 0.59f + mixed[2] * 0.11f;
		for (int channel = 0; channel < 3; ++channel) rgb[channel] = grey + (mixed[channel] - grey) * SmokeColorKept;
	}
}

/**
 * Makes a frame of the game's smoke see-through. The original smoke is a stipple: scattered
 * dots, more of them where the smoke is thicker, standing in for see-through smoke on the
 * isometric map. Here the frame is made UpscaleFactor times bigger and the dots are blurred over
 * it (a Gaussian, about a pixel and a quarter of the original wide): how densely they lie becomes
 * how opaque the smoke is, their colours mixed become its colour (turned most of the way to
 * grey, as mixed dots of the palette's browns and greys would otherwise come out in patches of
 * colour). So the smoke keeps the game's
 * shapes, colours and animation, but soft, and truly see-through. A mod's smoke drawn solid
 * becomes evenly opaque, with soft edges. Made once per frame (and again for another palette).
 * @param frame The smoke frame (in the view's palette).
 * @return The see-through frame: colours (0 where there's no smoke) and the opacity of each
 *         pixel in see-through steps (0 .. SeeThroughLevels).
 */
const FirstPersonView::SoftSmoke &FirstPersonView::softSmokeFrame(const Surface *frame)
{
	auto made = _softSmoke.find(frame);
	if (made != _softSmoke.end())
	{
		return made->second;
	}

	// The original's dots: where they are (1) and their colours, as RGB weighted by that.
	const int width = frame->getWidth(), height = frame->getHeight();
	const int bigWidth = width * UpscaleFactor, bigHeight = height * UpscaleFactor;
	const SDL_Color *palette = getPalette();
	const SDL_Surface *frameSurface = const_cast<Surface*>(frame)->getSurface(); // read only
	std::vector<float> dots(width * height * 4, 0.0f); // per pixel: covered, then red, green, blue times that
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const Uint8 color = ((const Uint8 *)frameSurface->pixels)[y * frameSurface->pitch + x];
			if (!color) continue;
			float *dot = &dots[(y * width + x) * 4];
			dot[0] = 1.0f; dot[1] = palette[color].r; dot[2] = palette[color].g; dot[3] = palette[color].b;
		}
	}
	// The blur's weights for each big pixel along one axis: the original pixels around its
	// centre, by a Gaussian of their distance (sigma 1.25 original pixels), adding up to 1.
	// (The same along both axes, so the blur goes across, then down.)
	const int Taps = 9; // original pixels each big pixel takes from, round its centre
	auto blurWeights = [](int bigCount, std::vector<int> &firstPixel, std::vector<float> &weights) {
		firstPixel.resize(bigCount);
		weights.assign(bigCount * Taps, 0.0f);
		for (int big = 0; big < bigCount; ++big)
		{
			const float centre = (big + 0.5f) / UpscaleFactor - 0.5f; // in original pixels
			firstPixel[big] = (int)std::floor(centre) - Taps / 2;
			float total = 0.0f;
			for (int tap = 0; tap < Taps; ++tap)
			{
				const float distance = firstPixel[big] + tap - centre;
				total += weights[big * Taps + tap] = std::exp(-distance * distance / (2.0f * 1.25f * 1.25f));
			}
			for (int tap = 0; tap < Taps; ++tap) weights[big * Taps + tap] /= total;
		}
	};
	std::vector<int> firstColumn, firstRow;
	std::vector<float> columnWeights, rowWeights;
	blurWeights(bigWidth, firstColumn, columnWeights);
	blurWeights(bigHeight, firstRow, rowWeights);
	// Across: each original row blurred out to the big width.
	std::vector<float> across(height * bigWidth * 4, 0.0f);
	for (int y = 0; y < height; ++y)
	{
		for (int bigX = 0; bigX < bigWidth; ++bigX)
		{
			float *out = &across[(y * bigWidth + bigX) * 4];
			for (int tap = 0; tap < Taps; ++tap)
			{
				const int x = firstColumn[bigX] + tap;
				if (x < 0 || x >= width) continue;
				const float weight = columnWeights[bigX * Taps + tap];
				const float *dot = &dots[(y * width + x) * 4];
				for (int channel = 0; channel < 4; ++channel) out[channel] += dot[channel] * weight;
			}
		}
	}
	// Down: each big pixel from the rows round it. The opacity is how densely the dots lie
	// (more than twice that, as a stipple covers less than half the pixels where it means solid
	// smoke), the colour their colours mixed, back in the palette.
	SoftSmoke &soft = _softSmoke[frame];
	soft.colors = new Surface(bigWidth, bigHeight);
	soft.opacity.assign(bigWidth * bigHeight, 0);
	SDL_Surface *colorSurface = soft.colors->getSurface();
	for (int bigY = 0; bigY < bigHeight; ++bigY)
	{
		Uint8 *colorRow = (Uint8 *)colorSurface->pixels + bigY * colorSurface->pitch;
		for (int bigX = 0; bigX < bigWidth; ++bigX)
		{
			float sum[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			for (int tap = 0; tap < Taps; ++tap)
			{
				const int y = firstRow[bigY] + tap;
				if (y < 0 || y >= height) continue;
				const float weight = rowWeights[bigY * Taps + tap];
				const float *value = &across[(y * bigWidth + bigX) * 4];
				for (int channel = 0; channel < 4; ++channel) sum[channel] += value[channel] * weight;
			}
			const int opacity = (int)std::lround(std::min(1.0f, sum[0] * 2.6f) * SeeThroughLevels);
			colorRow[bigX] = 0;
			if (opacity <= 0) continue;
			const float mixed[3] = { sum[1] / sum[0], sum[2] / sum[0], sum[3] / sum[0] };
			const float grey = mixed[0] * 0.3f + mixed[1] * 0.59f + mixed[2] * 0.11f;
			auto toFiveBits = [&](int channel) { return std::clamp((int)std::lround((grey + (mixed[channel] - grey) * SmokeColorKept) * 31.0f / 255.0f), 0, 31); };
			colorRow[bigX] = _nearestRgb[(toFiveBits(0) << 10) | (toFiveBits(1) << 5) | toFiveBits(2)];
			soft.opacity[bigY * bigWidth + bigX] = (Uint8)opacity;
		}
	}
	return soft;
}

/**
 * A frame of the game's smoke as it is, for the setting "Smoke: Original": its dots in their own
 * colours, each one solid (opacity SeeThroughLevels) and the holes between them empty, UpscaleFactor
 * times bigger, so it's drawn as the soft frames are: with sprite upscaling on, the upscaler's
 * version (the dots rounded, as the solid smoke's are), each dot a block until that's ready. How
 * see-through it looks is left to the opacity of the whole frame (the smoke's density), and the
 * original's own stipple: thin smoke has few dots, thick smoke many. Made once per frame (and
 * again for another palette, with the soft ones; and once more when the upscaler's is ready).
 * @param frame The smoke frame (in the view's palette).
 * @return The frame: colours (0 where there's no dot) and opacities.
 */
const FirstPersonView::SoftSmoke &FirstPersonView::stippleSmokeFrame(const Surface *frame)
{
	// Many tiles share a frame. Poll the upscaler once on first use this pass.
	// Every later blend sees the same pixels, even if the worker finishes mid-pass.
	auto made = _stippleSmoke.find(frame);
	if (made != _stippleSmoke.end() && (made->second.smooth || made->second.checked))
		return made->second;
	const Surface *smooth = Options::fpsSpriteUpscale > 0 ? upscaled(frame, UpscaleFactor) : nullptr;
	if (made != _stippleSmoke.end())
	{
		if (!smooth)
		{
			made->second.checked = true;
			return made->second;
		}
		delete made->second.colors;
		_stippleSmoke.erase(made);
		for (auto blend = _softSmokeBlends.begin(); blend != _softSmokeBlends.end();)
		{
			if (std::get<3>(blend->first) && (std::get<0>(blend->first) == frame || std::get<1>(blend->first) == frame))
			{
				delete blend->second.colors;
				blend = _softSmokeBlends.erase(blend);
			}
			else ++blend;
		}
	}
	const int width = frame->getWidth(), height = frame->getHeight();
	const int bigWidth = width * UpscaleFactor, bigHeight = height * UpscaleFactor;
	SoftSmoke &stipple = _stippleSmoke[frame];
	stipple.colors = new Surface(bigWidth, bigHeight);
	stipple.opacity.assign(bigWidth * bigHeight, 0);
	stipple.smooth = smooth != nullptr;
	stipple.checked = true;
	const SDL_Surface *source = const_cast<Surface*>(smooth ? smooth : frame)->getSurface(); // read only
	const int sourceScale = smooth ? 1 : UpscaleFactor; // big pixels per source pixel
	SDL_Surface *colorSurface = stipple.colors->getSurface();
	for (int bigY = 0; bigY < bigHeight; ++bigY)
	{
		const Uint8 *sourceRow = (const Uint8 *)source->pixels + (bigY / sourceScale) * source->pitch;
		Uint8 *colorRow = (Uint8 *)colorSurface->pixels + bigY * colorSurface->pitch;
		for (int bigX = 0; bigX < bigWidth; ++bigX)
		{
			const Uint8 color = sourceRow[bigX / sourceScale];
			colorRow[bigX] = color;
			stipple.opacity[bigY * bigWidth + bigX] = color ? SeeThroughLevels : 0;
		}
	}
	return stipple;
}

/**
 * Two see-through smoke frames part way into each other, made once for each step and kept: each
 * pixel's opacity runs evenly from the first frame's to the second's, and its colour from the
 * first's to the second's (through the see-through mix; where only one has smoke, its colour).
 * So as the step goes up, each pixel only ever changes one way: the smoke melts from one frame
 * into the next without a pixel blinking back and forth.
 * @param from The frame the smoke is changing from (of SMOKE.PCK).
 * @param to The frame it's changing into (of the same size), or null.
 * @param step How far: 0 (all `from`) .. SmokeBlendSteps - 1.
 * @param original The original frames' dots as they are (setting "Smoke: Original"), not made soft.
 * @return The see-through frame between them.
 */
/**
 * Notes each row's runs of coloured pixels in a frame of see-through smoke, once (it is never
 * changed after: an upgraded or recoloured frame is made anew): the smoke is drawn only along them
 * (see drawSprite), an original frame's dots leaving most of it empty and a soft frame's edges
 * fading out to nothing. Found on the drawing thread before the frame's puffs are drawn (see
 * drawSeeThroughSmoke).
 */
void FirstPersonView::SoftSmoke::findRuns() const
{
	if (!runStart.empty() || !colors)
	{
		return;
	}
	const SDL_Surface *surface = colors->getSurface();
	for (int y = 0; y < surface->h; ++y)
	{
		runStart.push_back((int)runs.size());
		const Uint8 *row = (const Uint8 *)surface->pixels + y * surface->pitch;
		for (int x = 0; x < surface->w;)
		{
			while (x < surface->w && !row[x]) ++x;
			const int first = x;
			while (x < surface->w && row[x]) ++x;
			if (x <= first) continue;
			// (A gap of a few pixels is drawn over: a run costs more than the pixels it would skip.)
			if (!runs.empty() && (int)runs.size() > runStart.back() && first - runs.back().second < SmokeRunGapMin) runs.back().second = x;
			else runs.push_back({ first, x });
		}
	}
	runStart.push_back((int)runs.size());
}

const FirstPersonView::SoftSmoke &FirstPersonView::softSmokeBlend(const Surface *from, const Surface *to, int step, bool original)
{
	const SoftSmoke &softFrom = original ? stippleSmokeFrame(from) : softSmokeFrame(from);
	if (step <= 0 || !to || to->getWidth() != from->getWidth() || to->getHeight() != from->getHeight())
	{
		return softFrom;
	}
	const SoftSmoke &softTo = original ? stippleSmokeFrame(to) : softSmokeFrame(to);
	const auto key = std::make_tuple(from, to, step, original);
	auto made = _softSmokeBlends.find(key);
	if (made != _softSmokeBlends.end())
	{
		return made->second;
	}
	const int width = softFrom.colors->getWidth(), height = softFrom.colors->getHeight();
	SoftSmoke &blend = _softSmokeBlends[key];
	blend.colors = new Surface(width, height);
	blend.opacity.assign(width * height, 0);
	const SDL_Surface *fromSurface = softFrom.colors->getSurface(), *toSurface = softTo.colors->getSurface();
	SDL_Surface *blendSurface = blend.colors->getSurface();
	const int colorLevel = (step * SeeThroughLevels + SmokeBlendSteps / 2) / SmokeBlendSteps; // how far the colour has gone, in see-through steps
	for (int y = 0; y < height; ++y)
	{
		const Uint8 *fromRow = (const Uint8 *)fromSurface->pixels + y * fromSurface->pitch, *toRow = (const Uint8 *)toSurface->pixels + y * toSurface->pitch;
		Uint8 *blendRow = (Uint8 *)blendSurface->pixels + y * blendSurface->pitch;
		for (int x = 0; x < width; ++x)
		{
			const int index = y * width + x;
			blend.opacity[index] = (Uint8)((softFrom.opacity[index] * (SmokeBlendSteps - step) + softTo.opacity[index] * step + SmokeBlendSteps / 2) / SmokeBlendSteps);
			blendRow[x] = !fromRow[x] ? toRow[x] : !toRow[x] ? fromRow[x] : seeThrough(colorLevel, toRow[x], fromRow[x]);
			if (!blend.opacity[index]) blendRow[x] = 0;
		}
	}
	return blend;
}

/**
 * Under water blood doesn't fall and lie on the floor: it clouds in the water (the owner: "if mission is underwater the
 * bleeding should be a cloud instead of on the floor as blood diffuses in water"). A battle under the sea (its depth), or one
 * the 3D view shows under the sea's sky (see chooseSky: a sea floor the game keeps dry, the big mods' undersea missions;
 * a player, GitHub issue #291: "Levels in piratez or xcf, or anywhere deamed "underwater" with bubbles and stuff, should
 * have underwater blood effects"), with the setting "Blood in water" on (as it starts); Terror from the Deep's missions on
 * land keep their blood on the floor.
 * @return True for clouds.
 */
bool FirstPersonView::bloodInWater() const
{
	return Options::fpsUnderwaterBlood && _save && (_save->getDepth() > 0 || _sky == SkySea);
}

/**
 * A see-through smoke frame made a cloud of blood (see bloodInWater): the smoke's shape, how densely it lies and its
 * light and dark, in a blood's colour. Each colour of the frame becomes the blood's, as much lighter or darker than the
 * blood as it is than the frame's middle, the palette's nearest to that (by its colours, not its groups: Terror from the
 * Deep's palette mixes colours within a group). Made once for a frame and a blood, as long as the frames last.
 * @param soft The smoke frame (a soft one, see softSmokeBlend).
 * @param blood The blood's palette colour.
 * @return The cloud's frame.
 */
const FirstPersonView::SoftSmoke &FirstPersonView::bloodSmoke(const SoftSmoke &soft, Uint8 blood, bool vivid)
{
	const auto key = std::make_pair(&soft, blood | (vivid ? 256 : 0));
	auto made = _bloodSmoke.find(key);
	if (made != _bloodSmoke.end())
	{
		return made->second;
	}
	SoftSmoke &cloud = _bloodSmoke[key];
	const SDL_Color *palette = getPalette();
	const SDL_Surface *from = soft.colors->getSurface();
	const int width = soft.colors->getWidth(), height = soft.colors->getHeight();
	cloud.colors = new Surface(width, height);
	cloud.opacity = soft.opacity;
	cloud.smooth = soft.smooth;
	auto brightness = [&](Uint8 color) { return 0.299 * palette[color].r + 0.587 * palette[color].g + 0.114 * palette[color].b; };
	// (the frame's middle brightness: its coloured pixels' mean)
	double sum = 0.0;
	int count = 0;
	for (int y = 0; y < height; ++y)
	{
		const Uint8 *row = (const Uint8 *)from->pixels + y * from->pitch;
		for (int x = 0; x < width; ++x) if (row[x]) { sum += brightness(row[x]); ++count; }
	}
	const double middle = count ? std::max(1.0, sum / count) : 1.0;
	Uint8 remap[256] = {};
	for (int color = 1; color < 256; ++color)
	{
		const double share = std::max(vivid ? BloodSplashLeastShare : 0.0, brightness((Uint8)color) / middle);
		auto fiveBits = [&](int channel) { return std::clamp((int)std::lround(channel * share * 31.0 / 255.0), 0, 31); };
		remap[color] = _nearestRgb.empty() ? blood : _nearestRgb[(fiveBits(palette[blood].r) << 10) | (fiveBits(palette[blood].g) << 5) | fiveBits(palette[blood].b)];
		if (!remap[color]) remap[color] = blood; // (never the see-through colour)
	}
	SDL_Surface *to = cloud.colors->getSurface();
	for (int y = 0; y < height; ++y)
	{
		const Uint8 *row = (const Uint8 *)from->pixels + y * from->pitch;
		Uint8 *out = (Uint8 *)to->pixels + y * to->pitch;
		for (int x = 0; x < width; ++x) out[x] = row[x] ? remap[row[x]] : 0;
	}
	return cloud;
}

/**
 * The sight of the soldier the view looks through, for smoke drawn as the game's sight rules have
 * it (an enemy they don't see with smoke between isn't drawn, see drawUnits): the range in voxels, and how
 * much of the smoke and of the smoke over fire their eyes see through (the armor's heat vision,
 * in percent). The see-through smoke is drawn thinner by as much (a player: a scout drone's 50%
 * heat vision didn't look any better), down to SmokeSeenMin of itself (see drawSeeThroughSmoke).
 * @param sightVoxels Their sight range, in voxels.
 * @param throughSmoke How much of smoke they see through, in percent.
 * @param throughFire How much of smoke over fire they see through, in percent.
 */
/**
 * The most opaque see-through smoke may get where it hangs (the settings "Smoke opacity" and
 * "Night smoke opacity", a player: "non full smoke can be blinding for some players" at night
 * and on dark maps; since GitHub issue #98 a maximum: smoke over smoke builds up to it and no
 * further): the day value in the light, the night value in the dark. Dark is the darker of the
 * battle (a night mission, however lamps or the suit lights light the smoke: lit smoke on a dark
 * night is the blinding kind) and the game's shade where the smoke hangs (a dark base or an unlit
 * room by day; see SmokeNightFromShade). Only the smoke the soldier sees through: where their
 * sight runs out it stays solid.
 * @param shade The game's shade where the smoke hangs, 0 brightest .. 15 darkest.
 * @return The opacity, 0 (none drawn) .. 1 (nothing seen through it).
 */
float FirstPersonView::smokeOpacityAt(int shade) const
{
	const float darkness = std::max(_colors.night, std::clamp((shade - SmokeNightFromShade) / (SmokeNightToShade - SmokeNightFromShade), 0.0f, 1.0f));
	const float day = std::clamp(Options::fpsSmokeOpacity, 0, 100) / 100.0f, night = std::clamp(Options::fpsNightSmokeOpacity, 0, 100) / 100.0f;
	return day + (night - day) * darkness;
}

/**
 * The most see-through smoke may veil a pixel where it hangs, for these eyes (see smokeOpacityAt,
 * setSmokeSight), in whole see-through steps as it is drawn: none with the setting at 0 (the
 * smoke isn't drawn), else at least one step, SeeThroughLevels with the setting at 100 (opaque).
 * @param shade The game's shade where the smoke hangs, 0 brightest .. 15 darkest.
 * @return The cap, 0 .. 1 in steps of 1 / SeeThroughLevels.
 */
float FirstPersonView::smokeCapAt(int shade) const
{
	const float most = _smokeSeen * smokeOpacityAt(shade);
	return most <= 0.0f ? 0.0f : std::max(1, (int)std::lround(most * SeeThroughLevels)) / (float)SeeThroughLevels;
}

void FirstPersonView::setSmokeSight(float sightVoxels, int throughSmoke, int throughFire)
{
	_smokeSightVoxels = sightVoxels;
	_smokeBlock = (100 - std::clamp(throughSmoke, 0, 100)) / 300.0f;
	_fireBlock = (100 - std::clamp(throughFire, 0, 100)) / 300.0f;
	_smokeSeen = std::max(SmokeSeenMin, (100 - std::clamp(throughSmoke, 0, 100)) / 100.0f);
}

/**
 * The smoke on discovered tiles drawn as the map draws the game's smoke, nothing solid where the
 * soldier's sight runs out (a player's report, GitHub issue #98; the owner: "0.8's way": the game
 * hides units in smoke, not the world). With the setting "Smoke" Modern, the game's own smoke made
 * soft (see softSmokeFrame), and the wisps rising off it, more opaque the thicker the smoke, up to
 * the most the settings "Smoke opacity" and "Night smoke opacity" allow, which smoke over smoke
 * builds up to and no further (see smokeOpacityAt, _smokeVeil); with Original, the original
 * frames' own dots as they are, solid, one frame a tile, as on the map (see stippleSmokeFrame),
 * and no wisps. Drawn after everything solid, nearest first; units the soldier sees stay clear
 * (see _unitVeil), the others aren't drawn with smoke between (see drawUnits).
 * Each tile's smoke is the frame the map picks for its density; its frames melt into each other slowly (an eased cross-fade, nothing blinks),
 * each tile out of step with the others, a fifth bigger than on the map give or take a little
 * (so the clouds of neighbouring tiles overlap, and a cloud's edge isn't the tiles' square), set
 * off from the middle, and swaying and bobbing gently. A wisp is a small puff of the thinnest smoke that rises,
 * grows and thins out, fading in and away.
 */
/**
 * The units the game sees that this view's smoke hides (see drawUnits): their pictures in white, a faint share of their
 * pixels, over the smoke (drawn after it), behind what's solid in front of them as ever. The owner's ruling, GitHub issue
 * #300: "faint silhouettes".
 */
void FirstPersonView::drawSmokeSilhouettes()
{
	for (const SpriteDraw &silhouette : _smokeSilhouettes) drawSprite(silhouette);
	_smokeSilhouettes.clear();
}

// Reject a puff before sorting it or building a new blend. Bound the entire tilted
// sprite by a sphere, so a cloud can still drift in from just outside the picture.
static bool smokeOutsideView(double side, double up, double depth, double radius, double halfWidth, double halfHeight)
{
	return std::abs(side) > depth * halfWidth + radius * (1.0 + halfWidth)
		|| std::abs(up) > depth * halfHeight + radius * (1.0 + halfHeight);
}

void FirstPersonView::drawSeeThroughSmoke()
{
	SurfaceSet *smokeSprites = _game->getMod()->getSurfaceSet("SMOKE.PCK", false);
	if (!smokeSprites || _nearestRgb.empty())
	{
		return;
	}
	// Check once per pass. Original dots never need the blurred version of a frame.
	const bool paletteChanged = _softSmokePalette != _colors.paletteHash;
	if (paletteChanged)
	{
		for (auto &entry : _softSmoke) delete entry.second.colors;
		_softSmoke.clear();
		for (auto &entry : _stippleSmoke) delete entry.second.colors;
		_stippleSmoke.clear();
		for (auto &entry : _softSmokeBlends) delete entry.second.colors;
		_softSmokeBlends.clear();
		for (auto &entry : _bloodSmoke) delete entry.second.colors;
		_bloodSmoke.clear();
		_softSmokePalette = _colors.paletteHash;
	}
	const bool original = FirstPerson::smokeMode() == 1;
	// One blast can request all phases of the thin wisps at once. Prepare
	// those four frames and their blends once with the view's palette.
	// Leave other densities and oversized mod art on demand.
	if (!original && _particlesOn && Options::fpsParticles > 0 && paletteChanged
		&& (Options::fpsSmokeOpacity > 0 || Options::fpsNightSmokeOpacity > 0))
	{
		const int first = firstSmokeFrame(1);
		for (int phase = 0; phase < 4; ++phase)
		{
			const Surface *from = smokeSprites->getFrame(first + phase);
			const Surface *to = smokeSprites->getFrame(first + (phase + 1) % 4);
			if (!from || !to || from->getWidth() > 32 || from->getHeight() > 40) continue;
			for (int step = 1; step < SmokeBlendSteps; ++step) softSmokeBlend(from, to, step, false);
		}
	}
	typedef FirstPersonParticles Particles;
	const double seconds = SDL_GetTicks() / 1000.0;
	// A frame that changes into the next over FrameSeconds, eased in and out (smoothstep).
	const double FrameSeconds = 0.8;
	auto easedBlend = [](double fraction) { return fraction * fraction * (3.0 - 2.0 * fraction); };

	// Everything to draw: a puff of smoke, its anchor in the world (its frames' anchor pixel),
	// the two frames it is between, how far, how opaque (and the most its light allows, see
	// smokeOpacityAt), how big and how lit; and a cloud of blood's colour (see bloodSmoke), or 0 for smoke.
	struct Puff { double depth; double world[3]; int anchorY; const Surface *from, *to; double blend; float opacity, cap; double scale; int shade; Uint8 blood; bool vivid; double floorCut, ceilingCut; int level; };
	std::vector<Puff> puffs;
	// What of a puff's card stays on its level (a player, GitHub issue #300: "smoke in 2nd floor displays in 3rd floor
	// (just noclip up there)"). The game's smoke frames reach up to some 30 of their rows over the floor they stand on, a
	// fifth bigger here, a level being 24 voxels: the map draws the level above's floor over their tops, while in 3D they
	// stood 10 voxels and more out of that floor, for anyone up there to see; and their few rows below the floor hung
	// through the ceiling of the room below. Cut as a unit's picture is (see SpriteDraw::ceilingCut, floorCut): at the
	// floor over the puff's tile where the map has one (a lift's pad too, which has no voxels), and under its own floor
	// (in 3D only: 3DIso draws the frame's lower rows over its floor's edge, as the map does). In 3DIso the floor above cuts
	// only where the map draws it: on a level it shows (above the levels' cut the map draws the smoke whole).
	const bool isoPicture = _iso || _isoTurned || _flight;
	const double halfWidth = (getWidth() * 0.5 + 2.0) / focalPixels();
	const double halfHeight = (getHeight() * 0.5 + 2.0) / focalPixels();
	auto puffCuts = [&](const double world[3], int level, double &floorCut, double &ceilingCut) {
		const int tileX = (int)std::floor(world[0] / Position::TileXY), tileY = (int)std::floor(world[1] / Position::TileXY);
		const Tile *above = _save->getTile(Position(tileX, tileY, level + 1));
		const double ceiling = (level + 1) * (double)Position::TileZ;
		// (in 3DIso where its level shows: the map draws a floor not found yet too, in black, over what's below it)
		const bool covered = above && above->getMapData(O_FLOOR) && (!isoPicture || isoLevelShown(ceiling + 1.0));
		ceilingCut = covered ? ceiling : NoCeilingCut;
		const double underside[3] = { world[0], world[1], level * (double)Position::TileZ };
		floorCut = isoPicture ? NoFloorCut : floorUnderside(underside);
	};
	auto addPuff = [&](const double world[3], int level, int anchorY, int firstFrame, double frameTime, float opacity, float cap, double scale, int shade, Uint8 blood, bool vivid) {
		const int phase = ((int)std::floor(frameTime) % 4 + 4) % 4;
		Puff puff;
		const double delta[3] = { world[0] - _eye[0], world[1] - _eye[1], (world[2] - _eye[2]) * ZScale };
		puff.depth = SpritePlane::dot(delta, _forward);
		if (puff.depth < 1.0) return;
		puff.from = smokeSprites->getFrame(firstFrame + phase);
		if (!puff.from) return;
		if (isoPicture && !_eyePass)
		{
			const double x = std::max(16, puff.from->getWidth() - 16) * SpritePixelX;
			const double y = std::max(anchorY, puff.from->getHeight() - anchorY) * ZScale;
			if (smokeOutsideView(SpritePlane::dot(delta, _right), SpritePlane::dot(delta, _up), puff.depth,
				scale * std::sqrt(x*x + y*y), halfWidth, halfHeight)) return;
		}
		std::copy(world, world + 3, puff.world);
		puff.anchorY = anchorY;
		puff.to = smokeSprites->getFrame(firstFrame + (phase + 1) % 4);
		puff.blend = easedBlend(frameTime - std::floor(frameTime));
		puff.opacity = opacity;
		puff.cap = cap;
		puff.scale = scale;
		puff.shade = shade;
		puff.blood = blood;
		puff.vivid = vivid;
		puffCuts(world, level, puff.floorCut, puff.ceilingCut);
		puff.level = level;
		puffs.push_back(puff);
	};

	// Each smoky tile seen (a burning one shows its fire instead), within the view's reach.
	const int tileCount = _save->getMapSizeXYZ();
	for (int tileIndex : _fireAndSmokeTiles) // (the tiles seen that burn or smoke, see snapshotTiles)
	{
		if (tileIndex >= tileCount) continue;
		Tile *tile = _save->getTile(tileIndex);
		if (!tile->getSmoke() || tile->getFire() || !_tileViews[tileIndex].discovered)
		{
			continue;
		}
		const Position tilePosition = tile->getPosition();
		const double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0, tilePosition.z * 24.0 - tile->getTerrainLevel() };
		if (!tileEffectVisible(tilePosition.z, ground)) continue;
		// The tile's own variations, from its position: four numbers 0 .. 1.
		Uint32 hash = (Uint32)tileIndex * 2654435761u;
		float variation[4];
		for (float &value : variation)
		{
			hash ^= hash >> 15; hash *= 2246822519u; hash ^= hash >> 13;
			value = (hash & 0xFFFF) / 65535.0f;
		}
		// Set off from the middle; Modern's clouds sway and bob slowly, Original's stay put as on the
		// map (its solid dots would crawl a pixel at a time; its frames melt into each other instead).
		const double sway = original ? 0.0 : 1.0;
		const double world[3] = {
			ground[0] + (variation[0] - 0.5) * 4.0 + sway * 0.8 * std::sin(seconds * 0.5 + variation[1] * 2.0 * Pi),
			ground[1] + (variation[1] - 0.5) * 4.0 + sway * 0.8 * std::cos(seconds * 0.4 + variation[2] * 2.0 * Pi),
			ground[2] + sway * 1.0 * std::sin(seconds * 0.7 + variation[3] * 2.0 * Pi) };
		// The most smoke may veil a pixel here: the settings "Smoke opacity" and "Night smoke
		// opacity" by the light, a maximum smoke over smoke never passes (a player's report, GitHub
		// issue #98: stacked smoke hid more than the game's sight rules do; see smokeOpacityAt,
		// _smokeVeil), thinner for eyes with heat vision (see setSmokeSight).
		// Both follow the settings since GitHub issue #145 (the owner: "almost translucent at 5%",
		// "completely opaque at 100%", 0 none): Original's dots as see-through as the setting says,
		// at 100 solid as on the map (drawn as before, no cap needed). Modern: every cloud as opaque
		// in its body as the setting says, on its own (the owner: "use stacking as minimally as
		// possible"): the nearest cloud fills a pixel, and the clouds behind it are passed over
		// there (see drawSprite), adding only where its soft edge left room. How thick the smoke is
		// shows in its frame, as on the map (see firstSmokeFrame).
		const float most = smokeCapAt(_tileViews[tileIndex].light);
		if (most <= 0.0f)
		{
			continue;
		}
		const float cap = original && most >= 1.0f ? 0.0f : most;
		const float opacity = most;
		const int firstFrame = firstSmokeFrame(tile->getSmoke());
		const double frameTime = seconds / FrameSeconds + tile->getAnimationOffset() + variation[2], scale = 1.14 + variation[3] * 0.12;
		addPuff(world, tilePosition.z, 32, firstFrame, frameTime, opacity, cap, scale, _tileViews[tileIndex].light, 0, false);
	}
	// The wisps: the thinnest smoke's frames, anchored at their middle, growing as they rise,
	// fading in over their first quarter and away over their last half. And under water the clouds
	// of blood (a wisp of a blood's colour, see bloodInWater): whatever the smoke's settings, spreading
	// wider as they thin out.
	for (const auto &particle : _particles.all())
	{
		if (particle.kind != Particles::WISP || (original && !particle.color)) // (smoke's wisps left from Modern are dropped)
		{
			continue;
		}
		const float age = particle.age / particle.life; // 0 new .. 1 gone
		if (particle.color)
		{
			const double world[3] = { particle.pos[0], particle.pos[1], particle.pos[2] };
			const int shade = (int)std::lround(std::clamp(lightAt(particle.pos[0], particle.pos[1], particle.pos[2]), 0.0f, 15.0f));
			// (a burst's quick cloud on land, see burstPieces: in at once, thick, swelling fast and thinning out)
			const bool splash = particle.burn == 1;
			const float in = splash ? BloodSplashIn : 0.1f, most = splash ? BloodSplashOpacity : BloodCloudOpacity;
			const float thin = std::min(std::clamp(age / in, 0.0f, 1.0f), std::pow(1.0f - age, splash ? 1.2f : 1.5f));
			const double scaleFrom = splash ? BloodSplashScaleFrom : BloodCloudScaleFrom, scaleTo = splash ? BloodSplashScaleTo : BloodCloudScaleTo;
			addPuff(world, (int)std::floor(particle.pos[2] / Position::TileZ), 20, firstSmokeFrame(BloodCloudSmoke), seconds / (FrameSeconds * 2.0) + particle.size, most * thin, most,
				scaleFrom + (scaleTo - scaleFrom) * std::sqrt(age), shade, particle.color, splash);
			continue;
		}
		const float fade = std::min(std::clamp(age / 0.25f, 0.0f, 1.0f), std::clamp((1.0f - age) / 0.5f, 0.0f, 1.0f));
		const double world[3] = { particle.pos[0], particle.pos[1], particle.pos[2] };
		const int shade = (int)std::lround(std::clamp(lightAt(particle.pos[0], particle.pos[1], particle.pos[2]), 0.0f, 15.0f));
		const float cap = smokeCapAt(shade);
		if (cap <= 0.0f)
		{
			continue;
		}
		addPuff(world, (int)std::floor(particle.pos[2] / Position::TileZ), 20, firstSmokeFrame(1), seconds / (FrameSeconds * 1.5) + particle.size, cap * (0.45f / 0.85f) * fade * fade * (3.0f - 2.0f * fade),
			cap, 0.35 + 0.4 * age, shade, 0, false);
	}
	// Setting "Blood trails" under water: each place the wounded bled (see drawBlood) hangs as a faint cloud of their blood
	// over its floor for the rest of the battle, as thick as the blood there, swaying as the smoke does (the owner's choice:
	// "Linger for the battle", so blood still tells where the wounded went).
	if (Options::fpsBloodTrails && bloodInWater())
	{
		const std::vector<int> &blood = _save->getBlood();
		for (size_t at = 0; at + 2 < blood.size(); at += 3)
		{
			const Position tilePosition = _save->getTileCoords(blood[at]);
			const Tile *tile = _save->getTile(tilePosition);
			if (!tile || blood[at] < 0 || blood[at] >= (int)_tileViews.size() || !_tileViews[blood[at]].discovered) continue; // (as the floor's blood: once it's found)
			const double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0, tilePosition.z * 24.0 - tile->getTerrainLevel() };
			if ((!isoNoDistanceCull() && (std::abs(ground[0] - _eye[0]) > _maxDistance || std::abs(ground[1] - _eye[1]) > _maxDistance))
				|| !isoLevelShown(tilePosition.z * 24.0 + 1.0))
			{
				continue;
			}
			// (its place's own variations, from its tile and its unit, as its drops on land: see drawBlood)
			Uint32 hash = (Uint32)blood[at] * 2654435761u ^ (Uint32)(blood[at + 1] + 1) * 40503u;
			float variation[4];
			for (float &value : variation)
			{
				hash ^= hash >> 15; hash *= 2246822519u; hash ^= hash >> 13;
				value = (hash & 0xFFFF) / 65535.0f;
			}
			const double world[3] = {
				ground[0] + (variation[0] - 0.5) * 6.0 + 1.0 * std::sin(seconds * 0.3 + variation[1] * 2.0 * Pi),
				ground[1] + (variation[1] - 0.5) * 6.0 + 1.0 * std::cos(seconds * 0.25 + variation[2] * 2.0 * Pi),
				ground[2] + BloodTrailCloudOverFloor + 1.5 * std::sin(seconds * 0.4 + variation[3] * 2.0 * Pi) };
			const float thick = std::clamp((float)blood[at + 2] / BloodTrailCloudFull, BloodTrailCloudLeast, 1.0f);
			const int shade = (int)std::lround(std::clamp(lightAt((float)world[0], (float)world[1], (float)world[2]), 0.0f, 15.0f));
			const BattleUnit *unit = bloodUnit(blood[at + 1]);
			static const std::vector<Uint8> none;
			const std::vector<Uint8> &colors = unit ? bloodOf(unit) : none;
			const Uint8 color = colors.empty() ? _colors.blood[1] : colors[colors.size() / 2];
			addPuff(world, tilePosition.z, 20, firstSmokeFrame(BloodCloudSmoke), seconds / (FrameSeconds * 2.5) + variation[2] * 4.0, BloodTrailCloudOpacity * thick, BloodTrailCloudOpacity,
				BloodTrailCloudScale * (0.6 + 0.4 * thick), shade, color, false);
		}
	}

	// Nearest first so the front cloud keeps its shape when smoke reaches its opacity cap.
	std::sort(puffs.begin(), puffs.end(), [](const Puff &a, const Puff &b) { return a.depth < b.depth; });
	if (original)
		for (auto &entry : _stippleSmoke) entry.second.checked = false;
	_smokeDraws.clear();
	for (const Puff &puff : puffs)
	{
		const int step = std::min(SmokeBlendSteps - 1, (int)(puff.blend * SmokeBlendSteps));
		const SoftSmoke &soft = puff.blood ? bloodSmoke(softSmokeBlend(puff.from, puff.to, step, false), puff.blood, puff.vivid) : softSmokeBlend(puff.from, puff.to, step, original);
		if (!_gpuRecording || !_gpuRecordOnly) soft.findRuns(); // only the CPU walks the non-empty spans
		_smokeDraws.push_back({ &soft, { puff.world[0], puff.world[1], puff.world[2] }, puff.anchorY, puff.opacity, puff.cap, puff.scale, puff.shade, 0, 0, puff.floorCut, puff.ceilingCut, puff.level });
	}
	// Only what can show, each puff in the rows it may reach (see cullSmokeDraws); then drawn on
	// all the view's threads, each a band of rows at a time (see drawSmokeBands).
	if (_gpuRecording)
	{
		// (For the card, every puff once, whole: its own depth test leaves out what can't show. Each puff's frame keeps its
		// place in the card's sprite atlas, see SeeThroughSprite::atlasAt.)
		for (const SmokeDraw &smoke : _smokeDraws)
		{
			const SeeThroughSprite seeThroughSprite = { smoke.soft->opacity.data(), smoke.opacity, nullptr, nullptr, nullptr, 0, (int)std::lround(smoke.cap * SeeThroughLevels), true,
				&smoke.soft->atlasAt, &smoke.soft->atlasGeneration };
			SpriteDraw draw;
			draw.sprite = smoke.soft->colors;
			draw.anchorX = 16 * UpscaleFactor;
			draw.anchorY = smoke.anchorY * UpscaleFactor;
			std::copy(smoke.world, smoke.world + 3, draw.world);
			draw.depthBias = SmokeDepthBias;
			draw.shade = smoke.shade;
			draw.scale = smoke.scale / UpscaleFactor;
			draw.seeThrough = &seeThroughSprite;
			draw.floorCut = smoke.floorCut; // (on its own level, see drawSeeThroughSmoke)
			draw.ceilingCut = smoke.ceilingCut;
			gpuRecordSprite(draw);
		}
		if (_gpuRecordOnly) return;
	}
	cullSmokeDraws();
	if (!_smokeDraws.empty())
	{
		const bool recording = _gpuRecording;
		_gpuRecording = false; // (the check: the CPU draws them too, on its threads, nothing recorded twice)
		runOnAllThreads(&FirstPersonView::drawSmokeBands);
		_gpuRecording = recording;
	}
}

/**
 * Leaves out of this frame's see-through smoke the puffs that can't show, and notes the screen
 * rows each of the others covers, so that each band of rows draws only the puffs in it (see
 * drawSmokeBands): every band sets each of its puffs' cards up anew, and a thick cloud has
 * hundreds of them (GitHub issue #92, "smoke grenades drawing maybe 70 tiles of smoke"; the
 * owner: "still draw all smoke but check if we can do it efficiently"). A puff is left out when it
 * lies off the view, or wholly behind what's drawn already (a wall, a unit), where every pixel of
 * it would fail the depth test: the picture stays the same. The card is placed as drawSprite places it (upright, leaning with the
 * view's pitch, more steeply above the eye) and its four corners taken to the screen: its rows and
 * columns there (a row more each way), and its nearest corner's depth against the farthest depth
 * drawn in each block of the view it covers. With the view tilted by a lean, or a corner behind
 * the camera, a puff may be anywhere and is kept, on every row.
 */
void FirstPersonView::cullSmokeDraws()
{
	if (_smokeDraws.empty())
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const int blockColumns = (width + SmokeCullBlock - 1) / SmokeCullBlock, blockRows = (height + SmokeCullBlock - 1) / SmokeCullBlock;
	// The farthest depth drawn in each block (the sky's is infinite: nothing in front of it hides).
	// Each band owns whole blocks. Independent column maxima let the compiler
	// process a row in parallel instead of serializing all 64 comparisons.
	_smokeCullDepth.resize(blockColumns * blockRows);
	forEachBand(height, [&](int first, int end) {
		for (int y = first; y < end; y += SmokeCullBlock)
		{
			float *blockRow = &_smokeCullDepth[(y / SmokeCullBlock) * blockColumns];
			const int bottom = std::min(y + SmokeCullBlock, end);
			for (int x = 0; x < width; x += SmokeCullBlock)
			{
				float columns[SmokeCullBlock] = {};
				const int count = std::min(SmokeCullBlock, width - x);
				for (int row = y; row < bottom; ++row)
				{
					const float *depth = &_depthBuffer[row * width + x];
					for (int i = 0; i < count; ++i) columns[i] = std::max(columns[i], depth[i]);
				}
				blockRow[x / SmokeCullBlock] = *std::max_element(columns, columns + SmokeCullBlock);
			}
		}
	}, SmokeCullBlock * SmokeCullBands);
	const double focalLength = focalPixels();
	const double level[2] = { std::cos(_yaw), std::sin(_yaw) };
	auto dot = [](const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
	auto cannotShow = [&](SmokeDraw &smoke)
	{
		smoke.top = 0;
		smoke.bottom = height;
		if (_roll != 0.0)
		{
			return false;
		}
		// The card as drawSmokeBands draws it (anchorX 16 and anchorY its own, in the frame's
		// pixels, at its scale), leaning as drawSprite leans it.
		const Surface *sprite = smoke.soft->colors;
		const double scale = smoke.scale / UpscaleFactor, anchorX = 16.0 * UpscaleFactor, anchorY = smoke.anchorY * UpscaleFactor;
		const double columnSize = scale * SpritePixelX, rowSize = scale * ZScale;
		const double anchor[3] = { smoke.world[0] - _eye[0], smoke.world[1] - _eye[1], (smoke.world[2] - _eye[2]) * ZScale };
		const double elevation = std::atan2(anchor[2], std::sqrt(anchor[0] * anchor[0] + anchor[1] * anchor[1]));
		const double tilt = spriteCardTilt(elevation, 0.0, false);
		const double cardUp[3] = { -std::sin(tilt) * level[0], -std::sin(tilt) * level[1], std::cos(tilt) };
		// Its corners on the screen.
		double left = width, right = 0.0, top = height, bottom = 0.0, nearest = Infinity;
		for (const double up : { anchorY * rowSize, (anchorY - sprite->getHeight()) * rowSize })
			for (const double across : { -anchorX * columnSize, (sprite->getWidth() - anchorX) * columnSize })
			{
				const double corner[3] = { anchor[0] + cardUp[0] * up + _levelRight[0] * across, anchor[1] + cardUp[1] * up + _levelRight[1] * across,
					anchor[2] + cardUp[2] * up + _levelRight[2] * across };
				const double depth = dot(corner, _forward);
				if (depth <= 1.0)
				{
					return false;
				}
				const double screenX = axisX() + dot(corner, _right) * focalLength / depth, screenY = axisY() - dot(corner, _up) * focalLength / depth;
				left = std::min(left, screenX); right = std::max(right, screenX);
				top = std::min(top, screenY); bottom = std::max(bottom, screenY);
				nearest = std::min(nearest, depth);
			}
		const int firstColumn = std::max(0, (int)std::floor(left) - 1), endColumn = std::min(width, (int)std::ceil(right) + 1);
		smoke.top = std::max(0, (int)std::floor(top) - 1);
		smoke.bottom = std::min(height, (int)std::ceil(bottom) + 1);
		if (firstColumn >= endColumn || smoke.top >= smoke.bottom)
		{
			return true;
		}
		// Hidden when nothing drawn in the blocks it covers lies farther than its nearest pixel would.
		const float nearestPixel = (float)std::max(1.0, nearest - SmokeDepthBias);
		for (int blockY = smoke.top / SmokeCullBlock; blockY <= (smoke.bottom - 1) / SmokeCullBlock; ++blockY)
			for (int blockX = firstColumn / SmokeCullBlock; blockX <= (endColumn - 1) / SmokeCullBlock; ++blockX)
				if (_smokeCullDepth[blockY * blockColumns + blockX] > nearestPixel) return false;
		return true;
	};
	_smokeDraws.erase(std::remove_if(_smokeDraws.begin(), _smokeDraws.end(), cannotShow), _smokeDraws.end());
}

/**
 * Draws this frame's see-through smoke (made by drawSeeThroughSmoke) over bands of the view's
 * rows, taken one at a time from the shared counter until none are left: a job for all the
 * view's threads (see runOnAllThreads). Each band gets every puff, nearest first, so every
 * pixel comes out just as if one thread drew the puffs whole, one after another.
 */
void FirstPersonView::drawSmokeBands()
{
	const int bandCount = (getHeight() + BandRows - 1) / BandRows;
	for (int band = _rayWorkers.nextPiece++; band < bandCount; band = _rayWorkers.nextPiece++)
	{
		for (const SmokeDraw &smoke : _smokeDraws)
		{
			if (smoke.bottom <= band * BandRows || smoke.top >= (band + 1) * BandRows) continue; // (not in this band: see cullSmokeDraws)
			const SeeThroughSprite seeThroughSprite = { smoke.soft->opacity.data(), smoke.opacity, smoke.soft->runStart.data(), smoke.soft->runs.data(),
				_smokeCullDepth.data(), (getWidth() + SmokeCullBlock - 1) / SmokeCullBlock, (int)std::lround(smoke.cap * SeeThroughLevels) };
			SpriteDraw draw;
			draw.sprite = smoke.soft->colors;
			draw.anchorX = 16 * UpscaleFactor;
			draw.anchorY = smoke.anchorY * UpscaleFactor;
			std::copy(smoke.world, smoke.world + 3, draw.world);
			draw.depthBias = SmokeDepthBias;
			draw.shade = smoke.shade;
			draw.scale = smoke.scale / UpscaleFactor;
			draw.seeThrough = &seeThroughSprite;
			draw.floorCut = smoke.floorCut; // (on its own level, see drawSeeThroughSmoke)
			draw.ceilingCut = smoke.ceilingCut;
			draw.isoLevel = smoke.level; // (3DIso: under the levels above, see drawSprite)
			drawSprite(draw, band * BandRows, (band + 1) * BandRows);
		}
	}
}

/**
 * Shows which way the units in sight face, while the key for it is held (a player's report:
 * "Alt being able to show unit facing would be useful ... Some units are not sprited to display
 * facing"; the owner: a key of its own, a marker like the hitboxes): round each one's footprint,
 * flat at the bottom of its hitbox, a ring and an arrow out from it the way it faces, in the
 * colour of its side, drawn over everything (what the soldier knows of it, like the markers).
 */
void FirstPersonView::drawFacing()
{
	if (_facingSpots.empty()) return;
	// In 3DIso the arrows alone fit neighbouring tiles. Keep the floor rings
	// in first person and as a fallback for profiles with icons disabled.
	const bool iso = _iso || _isoTurned;
	if (!iso || !Options::fpsFacingIcons)
	{
		for (const FacingSpot &spot : _facingSpots)
		{
			// The ring: an octagon round the footprint, flat on the floor.
			float corners[8][3];
			for (int corner = 0; corner < 8; ++corner)
			{
				const double angle = (corner + 0.5) * Pi / 4.0;
				corners[corner][0] = (float)(spot.feet[0] + std::cos(angle) * spot.radius);
				corners[corner][1] = (float)(spot.feet[1] + std::sin(angle) * spot.radius);
				corners[corner][2] = (float)spot.feet[2];
			}
			for (int corner = 0; corner < 8; ++corner)
			{
				drawLine3D(corners[corner], corners[(corner + 1) % 8], spot.color, 1, 1.0f, 0.0f, 0, 1 << 30, false, true);
			}
			// The arrow: a triangle out from the ring the way the unit faces (the game's directions:
			// 0 north, clockwise; the view's angles from east, so a quarter turn back).
			const double facing = (spot.direction * 45.0 - 90.0) * Pi / 180.0;
			const double ahead[2] = { std::cos(facing), std::sin(facing) }, side[2] = { -ahead[1], ahead[0] };
			const float tip[3] = { (float)(spot.feet[0] + ahead[0] * (spot.radius + FacingArrowLength)), (float)(spot.feet[1] + ahead[1] * (spot.radius + FacingArrowLength)),
				(float)spot.feet[2] };
			float base[2][3];
			for (int end = 0; end < 2; ++end)
			{
				const double across = end ? FacingArrowWidth : -FacingArrowWidth;
				base[end][0] = (float)(spot.feet[0] + ahead[0] * spot.radius + side[0] * across);
				base[end][1] = (float)(spot.feet[1] + ahead[1] * spot.radius + side[1] * across);
				base[end][2] = (float)spot.feet[2];
			}
			drawLine3D(base[0], tip, spot.color, 2, 1.0f, 0.0f, 0, 1 << 30, false, true);
			drawLine3D(base[1], tip, spot.color, 2, 1.0f, 0.0f, 0, 1 << 30, false, true);
			drawLine3D(base[0], base[1], spot.color, 2, 1.0f, 0.0f, 0, 1 << 30, false, true);
		}
	}
	// Setting "Facing icons": and an arrow on each unit, at a fixed size on the screen as the downed units' icons are, so
	// it reads from any height and distance (a player, GitHub issue #245: the ring "under foot is unreliable to see,
	// depending on height and distance": from a soldier's eye a ring far off is a line). The unit as seen from above
	// with the viewer at the bottom: up, it faces away; down, this way; one of eight ways.
	if (!Options::fpsFacingIcons) return;
	// (the arrow pointing up and the one up to the right; the other six are these turned by quarter turns)
	static const char *const Arrows[2][7] = {
		{ "...#...", "..###..", ".#####.", "...#...", "...#...", "...#...", "...#..." },
		{ "..#####", "....###", "...#.##", "..#...#", ".#.....", "#......", "......." } };
	const int width = getWidth(), height = getHeight(), uiScale = std::max(1, (int)std::lround(_uiScale));
	for (const FacingSpot &spot : _facingSpots)
	{
		const double middle[3] = { spot.feet[0], spot.feet[1], spot.middle };
		double screenX, screenY, depth;
		if (!projectToScreen(middle, screenX, screenY, depth)) continue;
		if (iso && (screenX < 0 || screenX >= width || screenY < 0 || screenY >= height)) continue;
		// (away from the viewer and to the viewer's right, on the ground)
		double away[2] = { iso ? _forward[0] : spot.feet[0] - _eye[0], iso ? _forward[1] : spot.feet[1] - _eye[1] };
		const double far = std::hypot(away[0], away[1]);
		if (far < 1e-6) continue;
		away[0] /= far; away[1] /= far;
		double right[2] = { -away[1], away[0] };
		if (right[0] * _right[0] + right[1] * _right[1] < 0.0) { right[0] = -right[0]; right[1] = -right[1]; }
		const double facing = (spot.direction * 45.0 - 90.0) * Pi / 180.0;
		const double ahead[2] = { std::cos(facing), std::sin(facing) };
		const double turn = std::atan2(ahead[0] * right[0] + ahead[1] * right[1], ahead[0] * away[0] + ahead[1] * away[1]); // (0 away, a quarter turn to the right)
		const int way = (((int)std::lround(turn / (Pi / 4.0))) % 8 + 8) % 8;
		// Keep the large first-person markers. On the map an off-screen unit
		// must not leave a stray arrow clamped to the edge of the viewport.
		const int dot = iso ? std::max(1, (int)std::lround(_isoZoomTotal)) : 2 * uiScale;
		const int originX = iso ? (int)screenX : std::clamp((int)screenX, 5 * dot, width - 6 * dot);
		const int originY = iso ? (int)screenY : std::clamp((int)screenY, 5 * dot, height - 6 * dot);
		auto lit = [&](int column, int row) {
			// (the art turned back by the way's quarter turns to the right)
			for (int quarter = 0; quarter < way / 2; ++quarter) { const int was = column; column = row; row = 6 - was; }
			return column >= 0 && row >= 0 && column < 7 && row < 7 && Arrows[way % 2][row][column] == '#';
		};
		auto put = [&](int column, int row, Uint8 color) {
			const int pixelX = originX + (column - 3) * dot, pixelY = originY + (row - 3) * dot;
			for (int offsetY = 0; offsetY < dot; ++offsetY)
				for (int offsetX = 0; offsetX < dot; ++offsetX)
					if (pixelX + offsetX >= 0 && pixelY + offsetY >= 0 && pixelX + offsetX < width && pixelY + offsetY < height)
						*getRaw(pixelX + offsetX, pixelY + offsetY) = color;
		};
		// First a black outline round every lit pixel, then the pixels.
		for (int pass = 0; pass < 2; ++pass)
			for (int row = 0; row < 7; ++row)
				for (int column = 0; column < 7; ++column)
				{
					if (!lit(column, row)) continue;
					if (pass == 1) { put(column, row, spot.color); continue; }
					for (int outlineY = -1; outlineY <= 1; ++outlineY)
						for (int outlineX = -1; outlineX <= 1; ++outlineX) put(column + outlineX, row + outlineY, _colors.tapeBlack);
				}
	}
}

/**
 * Marks the visible enemies like the iso map's indicators do: an arrow over the head with the
 * enemy's number, drawn over everything (it's what the soldier knows, not what's in view), kept at
 * the screen edge when the enemy is off to the side; red, or in the colour of how the soldier knows
 * it (setting "Enemy markers": green as its button when only the squad sees it, yellow when his
 * line to it is clear, see MarkerKind). Our own the map flags the same way (setting "Wounded
 * markers"), in their buttons' blue and purple; a unit with two buttons has its markers stacked, as
 * the game stacks the buttons (each MarkerStackStep over the one before, the first at the bottom).
 * The pixel art is drawn bigger on big screens (the UI scale).
 */
void FirstPersonView::drawMarkers()
{
	const int width = getWidth(), height = getHeight();
	const double uiScale = std::max(1.0, _uiScale);
	int scaleOriginX = 0, scaleOriginY = 0; // the marker's point: the pixel art is drawn uiScale times bigger around it
	// Scale pixel edges, not a rounded size for the whole marker: fractional display ratios
	// keep the same relative size, with adjacent blocks meeting exactly and crisp pixel art.
	auto put = [&](int x, int y, Uint8 color) {
		const int left = scaleOriginX + (int)std::lround((x - scaleOriginX) * uiScale);
		const int right = scaleOriginX + (int)std::lround((x + 1 - scaleOriginX) * uiScale);
		const int top = scaleOriginY + (int)std::lround((y - scaleOriginY) * uiScale);
		const int bottom = scaleOriginY + (int)std::lround((y + 1 - scaleOriginY) * uiScale);
		for (int pixelY = std::max(0, top); pixelY < std::min(height, bottom); ++pixelY)
			for (int pixelX = std::max(0, left); pixelX < std::min(width, right); ++pixelX)
				*getRaw(pixelX, pixelY) = color;
	};
	for (const auto &spot : _markerSpots)
	{
		const Uint8 markerColor = spot.kind == MarkerSquadSeen ? _colors.markerSquadSeen : spot.kind == MarkerLineOfFire ? _colors.markerLineOfFire
			: spot.kind == MarkerWounded ? _colors.markerWounded : spot.kind == MarkerPassingOut ? _colors.markerPassingOut : _colors.marker;
		// Where the unit's head is on the view (no marker if it's behind the camera), kept
		// inside the view with room for the art around it (all of its stack's): the arrow's tip,
		// this marker's place in the stack over it.
		double screenX, screenY, depth;
		if (!projectToScreen(spot.pos, screenX, screenY, depth))
		{
			continue;
		}
		const int bottomMargin = (int)std::ceil(4 * uiScale);
		const int stackRoom = std::min((int)std::ceil((14 + (spot.stackSize - 1) * MarkerStackStep) * uiScale), height - bottomMargin);
		const int tipX = std::clamp((int)screenX, (int)std::ceil(6 * uiScale), width - (int)std::ceil(7 * uiScale)),
			tipY = std::clamp((int)screenY, stackRoom, height - bottomMargin) - (int)std::lround(spot.stack * MarkerStackStep * uiScale);
		scaleOriginX = tipX;
		scaleOriginY = tipY;
		// An arrow pointing down, 7 wide at the top, outlined: first a black triangle one pixel
		// bigger all round (one more row on top, every row one wider on each side), then the
		// coloured triangle over it, then a black pixel under its tip.
		for (int pass = 0; pass < 2; ++pass)
		{
			for (int row = pass == 0 ? -1 : 0; row < 4; ++row)
			{
				const int halfWidth = 3 - std::max(row, 0) + (pass == 0 ? 1 : 0);
				for (int offset = -halfWidth; offset <= halfWidth; ++offset)
				{
					put(tipX + offset, tipY - 4 + row, pass == 0 ? _colors.tapeBlack : markerColor);
				}
			}
		}
		put(tipX, tipY, _colors.tapeBlack);
		// The enemy's number above it, in the tiny 3x5 digits (4 pixels apart), centred: first
		// a black outline around every lit dot, then the coloured dots.
		const std::string digits = std::to_string(spot.number);
		const int textWidth = (int)digits.size() * 4 - 1;
		const int textLeft = tipX - textWidth / 2, textTop = tipY - 11;
		for (int pass = 0; pass < 2; ++pass)
		{
			for (size_t digitIndex = 0; digitIndex < digits.size(); ++digitIndex)
			{
				const Uint8 *glyph = DigitFont[digits[digitIndex] - '0'];
				for (int glyphRow = 0; glyphRow < 5; ++glyphRow)
				{
					for (int glyphColumn = 0; glyphColumn < 3; ++glyphColumn)
					{
						// Bit 2 of a glyph row is its left column.
						if (!(glyph[glyphRow] & (4 >> glyphColumn))) continue;
						const int dotX = textLeft + (int)digitIndex * 4 + glyphColumn, dotY = textTop + glyphRow;
						if (pass == 0)
						{
							for (int outlineY = -1; outlineY <= 1; ++outlineY)
								for (int outlineX = -1; outlineX <= 1; ++outlineX)
									put(dotX + outlineX, dotY + outlineY, _colors.tapeBlack);
						}
						else
						{
							put(dotX, dotY, markerColor);
						}
					}
				}
			}
		}
	}
}

/**
 * A spray burst being marked (the game's "spray" auto shot, a player: Ctrl+Shift and clicks, as on
 * the map; see FirstPersonMode::updateSprayMarks), drawn over everything like the enemy markers
 * (as much bigger on big screens), in light green so it's seen far off too (a player: "light green
 * vertical lines with numbers and mini targets ... so the player really sees in 3d what he
 * marked"): at each point a pole standing up from the tile's floor, two thirds of a level high (and
 * at least SprayPoleMinPixels on the screen, for a tile far off), a mini target on it where the game
 * aims the rounds (the tile's middle, waist high) and the point's number beside it in the tiny digits;
 * a dotted line along the floors from point to point, and a grey one on to the tile under the
 * crosshair (where the next click marks). What's behind the camera is left out.
 */
void FirstPersonView::drawSprayMarks()
{
	if (_sprayPoints.empty())
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const int uiScale = std::max(1, (int)std::lround(_uiScale));
	// One dot of the marks' art, uiScale x uiScale, clipped to the view.
	auto put = [&](int x, int y, Uint8 color) {
		for (int offsetY = 0; offsetY < uiScale; ++offsetY)
			for (int offsetX = 0; offsetX < uiScale; ++offsetX)
				if (x + offsetX >= 0 && y + offsetY >= 0 && x + offsetX < width && y + offsetY < height)
					*getRaw(x + offsetX, y + offsetY) = color;
	};
	// A dot with a dark outline round it (both passes: first the outlines, then the colour).
	auto outlined = [&](int x, int y, Uint8 color, int pass) {
		if (pass == 0)
		{
			for (int offsetY = -1; offsetY <= 1; ++offsetY)
				for (int offsetX = -1; offsetX <= 1; ++offsetX)
					put(x + offsetX * uiScale, y + offsetY * uiScale, _colors.tapeBlack);
		}
		else
		{
			put(x, y, color);
		}
	};
	// A point on the screen, or false behind the camera.
	auto onScreen = [&](const Position &voxel, double up, int &x, int &y) {
		const double world[3] = { (double)voxel.x, (double)voxel.y, voxel.z + up };
		double screenX, screenY, depth;
		if (!projectToScreen(world, screenX, screenY, depth)) return false;
		x = (int)std::lround(screenX);
		y = (int)std::lround(screenY);
		return true;
	};
	// The dotted line from one point to the next along the floors, a dot every SprayDotSpacing voxels.
	auto dottedLine = [&](const Position &from, const Position &to, Uint8 color) {
		const double delta[3] = { (double)(to.x - from.x), (double)(to.y - from.y), (double)(to.z - from.z) };
		const double length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
		for (int pass = 0; pass < 2; ++pass)
		{
			for (double along = 0.0; along <= length; along += SprayDotSpacing)
			{
				const double share = length > 0.0 ? along / length : 0.0;
				const Position point((int)std::lround(from.x + delta[0] * share), (int)std::lround(from.y + delta[1] * share), (int)std::lround(from.z + delta[2] * share));
				int x, y;
				if (onScreen(point, 0.0, x, y)) outlined(x, y, color, pass);
			}
		}
	};
	for (size_t point = 0; point + 1 < _sprayPoints.size(); ++point)
	{
		dottedLine(_sprayPoints[point], _sprayPoints[point + 1], _colors.sprayMark);
	}
	dottedLine(_sprayPoints.back(), _sprayNext, _colors.sprayNext);

	// The marks: the pole, the mini target on it, the number over it.
	for (size_t point = 0; point < _sprayPoints.size(); ++point)
	{
		int footX, footY, topX, topY, aimX, aimY;
		const Position &floor = _sprayPoints[point];
		if (!onScreen(floor, 0.0, footX, footY) || !onScreen(floor, SprayPoleVoxels, topX, topY) || !onScreen(floor, SprayAimVoxels, aimX, aimY))
		{
			continue;
		}
		// A pole far off stands at least SprayPoleMinPixels high, the mini target the same share up it.
		const int minimum = SprayPoleMinPixels * uiScale;
		if (footY - topY < minimum)
		{
			topY = footY - minimum;
			aimY = footY - minimum * SprayAimVoxels / SprayPoleVoxels;
		}
		for (int pass = 0; pass < 2; ++pass)
		{
			// The pole, a dot every row (a lean tilts it: the steps between foot and top).
			const int rows = std::max(1, std::abs(footY - topY) / uiScale);
			for (int row = 0; row <= rows; ++row)
			{
				outlined(footX + (topX - footX) * row / rows, footY + (topY - footY) * row / rows, _colors.sprayMark, pass);
			}
			// The mini target: a ring SprayTargetRadius across and a dot in its middle.
			const int radius = SprayTargetRadius * uiScale;
			for (int step = 0; step < 24; ++step)
			{
				const double angle = step * Pi / 12.0;
				outlined(aimX + (int)std::lround(radius * std::cos(angle)), aimY + (int)std::lround(radius * std::sin(angle)), _colors.sprayMark, pass);
			}
			outlined(aimX, aimY, _colors.sprayMark, pass);
			// The number right of the mini target.
			const std::string digits = std::to_string(point + 1);
			const int textLeft = aimX + (SprayTargetRadius + 3) * uiScale, textTop = aimY - 2 * uiScale;
			for (size_t digitIndex = 0; digitIndex < digits.size(); ++digitIndex)
			{
				const Uint8 *glyph = DigitFont[digits[digitIndex] - '0'];
				for (int glyphRow = 0; glyphRow < 5; ++glyphRow)
				{
					for (int glyphColumn = 0; glyphColumn < 3; ++glyphColumn)
					{
						if (!(glyph[glyphRow] & (4 >> glyphColumn))) continue; // (bit 2 of a glyph row is its left column)
						outlined(textLeft + ((int)digitIndex * 4 + glyphColumn) * uiScale, textTop + glyphRow * uiScale, _colors.sprayMark, pass);
					}
				}
			}
		}
	}
}

/**
 * Icons over the downed units in sight (setting "Downed unit icons"): over each body lying
 * unconscious on a tile seen, one small outlined icon for each thing the matter with it, in the
 * order the game's own floor indicators take (where a mod has them): burning (a flame),
 * bleeding (a drop of blood: fatal wounds), shock (a bolt: health draining away), and always out
 * cold (Zz). Our own pixel art, drawn over everything like the enemy markers and as much bigger
 * on big screens, on the body's near half (hanging from its middle on the screen: a unit standing
 * right behind the body, its feet higher up the screen, doesn't wear them on its legs; a player,
 * GitHub issue #116), but only where the body itself is in view (not behind a wall, nor in smoke
 * too thick to see through) and within the view's reach.
 * With "Crosshair", only for the body the player points at, just under the crosshair, where the
 * shot info is read too, strictly by what the crosshair, or the free cursor, is on, nearest first
 * (#116; the owner: "strictly pointing at the body if it is in-front of enemy behind it shows body
 * icons"): the body whose own picture is right under it, nearer than anything else drawn there,
 * even with the line of fire passing it to a unit standing behind (that unit's name shows, the
 * shot would hit it); none while a standing unit is pointed at otherwise (the one named there, see
 * FirstPersonMode::updatePointedUnit: a body in front of it made a fine unit look as if it bled
 * and burned); else the body whose picture is within a few pixels (see findUnitAtPointer), as a
 * melee blow and the medi-kit take it; else one far off (its tile narrower than
 * DownedFarTileShare of the view: its picture only a few pixels) within about a tile of where the
 * player points. A body drawn faint there ("See-through corpses": the line passes it) isn't
 * what's pointed at. A unit whose mod switches its indicators off gets none.
 */
/**
 * The mod's own mark the map draws on a body lying out cold on top of a pile (its floor indicators: burning, else
 * bleeding, else in shock, else out cold; the battle's own for the shock if it has one), or null: none (the original
 * games have none).
 * @param pileTop The tile's top item.
 * @return The mark's picture, or null.
 */
Surface *FirstPersonView::floorIndicatorOf(const BattleItem *pileTop) const
{
	const BattleUnit *unit = pileTop ? pileTop->getUnit() : nullptr;
	if (!unit || unit->getStatus() != STATUS_UNCONSCIOUS || !unit->indicatorsAreEnabled()) return nullptr;
	Mod *mod = _game->getMod();
	Surface *mark = nullptr;
	if (unit->getFire() > 0 && (mark = mod->getSurface("FloorBurnIndicator", false))) return mark;
	if (unit->getFatalWounds() > 0 && (mark = mod->getSurface("FloorWoundIndicator", false))) return mark;
	if (unit->hasNegativeHealthRegen())
	{
		const RuleEnviroEffects *enviro = _save->getEnviroEffects();
		mark = enviro && !enviro->getMapShockIndicator().empty() ? mod->getSurface(enviro->getMapShockIndicator(), false) : mod->getSurface("FloorShockIndicator", false);
		if (mark) return mark;
	}
	return mod->getSurface("FloorStunIndicator", false);
}

void FirstPersonView::drawDownedIcons()
{
	if (Options::fpsDownedIcons <= 0)
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const int uiScale = std::max(1, (int)std::lround(_uiScale));
	const double focalLength = focalPixels();
	using namespace HudIcons;

	// Each body in view: where its icons go (their bottom, in the middle), what's the matter with
	// it, how far it is from where the player points (in about a tile's breadth on the screen
	// there), that breadth, and whether its picture is the one pointed at.
	struct Downed { double screenX, screenY; int states; double fromPointer; bool pictured; const Surface *mark; };
	std::vector<Downed> downed;
	// #360. In 3DIso the cursor selects a map tile, including when a wall
	// covers its centre. Only the first-person crosshair picks by pixel depth.
	const bool iso = _iso || _isoTurned;
	const bool hoverTile = iso && Options::fpsDownedIcons == 1;
	const bool crosshair = !iso && Options::fpsDownedIcons == 1;
	Position selected;
	if (hoverTile)
	{
		if (!_map || _map->getCursorType() == CT_NONE) return;
		_map->getSelectorPosition(&selected);
	}
	// The body pointed at by its picture: with a standing unit pointed at too, only one whose
	// picture is right under the pointer (on top there: drawn nearer); else the one nearest it.
	const BattleUnit *pointedBody = _aimedUnit ? _pointerBodies[PointerReach][PointerReach] : _bodyAtPointer;
	for (const int tileIndex : tilesWithItems())
	{
		Tile *tile = _save->getTile(tileIndex);
		if (tile->getInventory()->empty() || !_tileViews[tileIndex].discovered)
		{
			continue;
		}
		const Position tilePosition = tile->getPosition();
		if (iso && (tilePosition.z > _isoViewLevel || !isoLevelShown(tilePosition.z * (double)Position::TileZ + 1.0)
			|| (hoverTile && tilePosition != selected)
			|| FirstPerson::quickFallOn(_save, tile) || FirstPerson::airFallLandsOn(_save, tile))) continue;
		int states = 0;
		double lift = 0.0;
		bool pictured = false;
		for (const BattleItem *item : *tile->getInventory())
		{
			const BattleUnit *unit = item->getUnit();
			if (!unit || unit->getStatus() != STATUS_UNCONSCIOUS || !unit->indicatorsAreEnabled()) continue;
			pictured = pictured || unit == pointedBody;
			if (iso) lift = std::max(lift, FirstPerson::bodyDropLift(_save, item));
			states |= OutCold;
			if (unit->getFire() > 0) states |= Burning;
			if (unit->getFatalWounds() > 0) states |= Bleeding;
			if (unit->hasNegativeHealthRegen()) states |= Shock;
		}
		if (!states || (crosshair && !pictured && _aimedUnit))
		{
			continue;
		}
		// The body on the floor in the middle of the tile, as drawFloorItems lays it: in view if
		// nothing nearer is drawn there (its own sprite is at its depth), and within reach, and
		// not on a floor above the eye (from under that floor it can't be seen, however near).
		// Seen from close by, its middle can be off the bottom of the view with the rest of it
		// on it: then a point a little higher up the body is looked at instead.
		const double ground[3] = { tilePosition.x * 16.0 + 8.0, tilePosition.y * 16.0 + 8.0, tilePosition.z * 24.0 - tile->getTerrainLevel() };
		const double onFloor[3] = { ground[0], ground[1], standingHeight(ground) + lift + 2.0 };
		if (lift > 0.0 && !isoLevelShown(ground[2] + lift + 1.0)) continue;
		if (!iso && _eye[2] < onFloor[2] - 2.0)
		{
			continue;
		}
		double screenX = 0.0, screenY = 0.0, depth = 0.0, fromPointer = 0.0;
		bool inView = false;
		for (const double rise : { 0.0, 6.0 })
		{
			const double point[3] = { onFloor[0], onFloor[1], onFloor[2] + rise };
			if (!projectToScreen(point, screenX, screenY, depth) || (!iso && depth > _maxDistance)) break;
			const int pixelX = (int)screenX, pixelY = (int)screenY;
			if (pixelX < 0 || pixelY < 0 || pixelX >= width || pixelY >= height) continue;
			// A single depth read can stall the entire frame on the Deck. Reject
			// bodies that cannot win the crosshair test before waiting for the GPU.
			// Keep the same first on-screen point and the exact occlusion test.
			if (crosshair)
			{
				const double tileOnScreen = std::max(1.0, 12.0 * focalLength / depth);
				fromPointer = std::hypot(screenX - _pointerX, screenY - _pointerY) / tileOnScreen;
				if (!pictured && (tileOnScreen >= DownedFarTileShare * width || fromPointer > 1.0)) break;
			}
			// A status icon on the selected floor is a HUD overlay. Keep the
			// occlusion test for lower floors so it cannot shine through a roof.
			inView = (iso && tilePosition.z == _isoViewLevel) || gpuDepthAt(pixelX, pixelY) >= depth - 8.0;
			break;
		}
		if (!inView)
		{
			continue;
		}
		// The icons hanging from its middle on the screen, their outline's top there (whatever
		// stands behind the body stands higher up the screen), kept on the view seen close by.
		const double bottom = std::min(screenY + 8.0 * uiScale, (double)(height - uiScale));
		const Surface *mark = classic(Options::fpsHudIcons, _iso || _isoTurned) ? floorIndicatorOf(tile->getTopItem()) : nullptr;
		downed.push_back({ screenX, bottom, states, fromPointer, pictured, mark });
	}
	// With "Crosshair", only the body pointed at, its icons just under the crosshair (which
	// reaches about 8 pixels of the art round where it points), below any name shown there:
	// the body by its picture (see pointedBody); none while a standing unit is pointed at
	// otherwise (its name there, the icons would read as its own); else one far off, within
	// about a tile.
	if (crosshair)
	{
		if (downed.empty()) return;
		const auto pointedAt = std::min_element(downed.begin(), downed.end(), [](const Downed &a, const Downed &b) {
			return a.pictured != b.pictured ? a.pictured : a.fromPointer < b.fromPointer;
		});
		Downed only = *pointedAt;
		only.screenX = _pointerX;
		only.screenY = _pointerY + 17 * uiScale + _pointerTextBelow;
		downed.assign(1, only);
	}

	for (const Downed &body : downed)
	{
		if (body.mark)
			HudIcons::sprite(*this, *body.mark, (int)body.screenX, (int)body.screenY, uiScale);
		else
			HudIcons::downed(*this, (int)body.screenX, (int)body.screenY, uiScale, body.states, _colors.downedIcon, _colors.tapeBlack);
	}
}

/**
 * The numbers rising over the units hit (setting "Damage numbers", see
 * FirstPersonDamageNumbers.cpp): each from the point just over the unit's head where it was hit,
 * in the world, drawn over everything, as the enemy markers are (a player, GitHub issue #151: a
 * big unit hit through a window, a third of it showing, had its number hidden behind the wall,
 * where the point over the middle of its head is; they were tested against the depth of what's
 * drawn), at a fixed size on the screen (the game's small font, as the HUD's text), so it reads
 * far off too; within the view's reach. Only units the squad sees get one (see
 * FirstPersonMode::unitDamaged). They rise from just over where the
 * enemy marker's arrow and number go, and are drawn after the markers, the downed icons and the
 * facing rings (GitHub issue #160: a number is on top of all of them). Numbers that would overlap step up over the newer ones (see placeDamageNumbers).
 */
void FirstPersonView::drawDamageNumbers()
{
	if (!_damageNumbers || _damageNumbers->numbers().empty())
	{
		return;
	}
	const std::vector<FirstPerson::DamageNumber> &numbers = _damageNumbers->numbers();
	const Font *font = _game->getMod()->getFont("FONT_SMALL");
	const FirstPerson::DamageNumberColors colors = FirstPerson::damageNumberColors(getPalette());
	const Uint32 now = SDL_GetTicks();
	const int uiScale = std::max(1, (int)std::lround(_uiScale));
	const int markerClearance = 14; // (the marker's art reaches 13 pixels over the head, see drawMarkers)
	// Where each one's point is on the view, and how far ahead (none behind the camera or past the view's reach).
	std::vector<FirstPerson::DamageNumberSpot> spots(numbers.size());
	std::vector<double> depths(numbers.size(), 0.0);
	for (size_t index = 0; index < numbers.size(); ++index)
	{
		double screenX = 0.0, screenY = 0.0;
		// Use the hit's tile level, rather than the point above its head: a tall unit's label may cross
		// the ceiling cut while the unit itself is still on a displayed level.
		const bool levelShown = !(_iso || _isoTurned)
			|| (numbers[index].level >= _isoLowLevel && numbers[index].level * Position::TileZ < _isoTop);
		const bool shown = levelShown && projectToScreen(numbers[index].head, screenX, screenY, depths[index]) && depths[index] <= _maxDistance;
		spots[index] = { (int)std::lround(screenX), (int)std::lround(screenY) - (int)std::ceil(markerClearance * std::max(1.0, _uiScale)), shown };
	}
	// Clear of the crosshair and the texts round it (drawn over the view after it: a unit struck
	// right under the crosshair, its number rises over the crosshair rather than behind them): the
	// crosshair's picture, the unit's name under it (see FirstPersonMode::updateUnitName), as wide
	// as a name.
	std::vector<FirstPerson::DamageNumberBox> keepClear;
	if (_pointerX >= 0 && _pointerY >= 0)
	{
		keepClear.push_back({ _pointerX - 24 * uiScale, _pointerX + 24 * uiScale, _pointerY - 11 * uiScale, _pointerY + 10 * uiScale + _pointerTextBelow });
	}
	const std::vector<int> bottoms = FirstPerson::placeDamageNumbers(numbers, spots, font, uiScale, now, keepClear);
	for (size_t index = 0; index < numbers.size(); ++index)
	{
		if (spots[index].shown)
		{
			FirstPerson::drawDamageNumber(this, font, numbers[index], spots[index].x, bottoms[index], uiScale, now, colors);
		}
	}
}

}

namespace OpenXcom
{

/**
 * 3DIso (research), extra "layer", and always turned: what the map draws over its own picture, drawn by us in the world, sharp
 * at any zoom and from any side: the path's arrows on the floors with what each step leaves (the map's colours: green, yellow,
 * red), the cursor as a box round its tile on the view level (red; yellow over a unit; aiming: with a cross; psi: purple;
 * throwing: green), the selected soldier's arrow over their head, bobbing.
 */
void FirstPersonView::drawIsoLayer()
{
	if (!_map || !_save) return;
	const SDL_Color *palette = getPalette();
	auto nearest = [palette](int red, int green, int blue) {
		return spritePaletteColor(palette, red, green, blue);
	};
	const bool artFloors = _iso && _isoVoxelShare < 0.5f; // (the original art's floors lie at their tiles' bottoms)
	const double zoom = std::max(1.0, _isoZoomTotal);
	const int textScale = std::max(1, (int)std::lround(std::max(1.0, _isoZoomTotal)));
	const int sizeX = _save->getMapSizeX(), sizeY = _save->getMapSizeY(), sizeZ = _save->getMapSizeZ();
	const int topLevel = std::min(_isoViewLevel, sizeZ - 1);
	const Uint32 now = SDL_GetTicks();
	auto floorOf = [&](const Tile *tile, int z) { return z * 24.0f + (artFloors ? 0.0f : (float)GroundTop) - tile->getTerrainLevel() + 0.5f; };

	// The path (the map's preview), as the game's "path preview" setting has it on the map: an arrow along each step's way,
	// flat on its floor; above it the time units left, the energy left, or both, the time units above (a player, GitHub
	// issue #285: "3diso preview paths don't display energy units ... as they are in normal iso"). (Tracing the AI, the
	// arrows and time units, as the map.)
	const Font *font = _game->getMod()->getFont("FONT_SMALL");
	const int preview = Options::traceAI ? (int)PATH_ARROW_TU : (int)Options::battleNewPreviewPath;
	const bool previewArrows = (preview & PATH_ARROWS) != 0, previewTu = (preview & PATH_TU_COST) != 0, previewEnergy = (preview & PATH_ENERGY_COST) != 0;
	static const int stepX[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, stepY[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
	const bool flat = _isoLayerPart != 1; // (the numbers, see _isoLayerPart)
	// #361. Anchor both rows to the same tile as the arrow. A lateral
	// collision adjustment can move a cost onto a different step after rotation.
	struct PathLabel { int x, y, tu, energy; Uint8 color; };
	double costScale = zoom;
	std::vector<PathLabel> labels;
	// The GPU records lines and labels separately. Skip a pass when
	// the player's preview settings have nothing for it to draw.
	const bool arrows = previewArrows && _isoLayerPart != 2;
	const bool costs = flat && font && (previewTu || previewEnergy);
	const Pathfinding *finder = _save->getPathfinding();
	const bool pathShown = (arrows || costs) && (Options::traceAI || (finder && finder->isPathPreviewed()));
	// The full font cell includes padding. Use the actual digit advance so
	// that ordinary 90-degree rotations keep the normal, readable size.
	const int digit = pathShown && font ? font->getChar('0').getCrop()->w + font->getSpacing() : 0;
	// AI tracing paints tiles independently of Pathfinding. Only that
	// diagnostic needs a full scan of the visible floors.
	const int plane = sizeX * sizeY;
	const int first = std::max(0, _isoLowLevel) * plane, end = (topLevel + 1) * plane;
	const auto *marks = pathShown && !Options::traceAI ? &finder->getPreviewTiles() : nullptr;
	const int count = !pathShown ? 0 : marks ? (int)marks->size() : end - first;
	for (int i = 0; i < count; ++i)
	{
		const int index = marks ? (*marks)[i] : first + i;
		if (index < first) continue;
		if (index >= end) break;
		const Tile *tile = _save->getTile(index);
		if (tile->getPreview() == -1 || !tile->isDiscovered(O_FLOOR)) continue;
		const Position pos = tile->getPosition();
		const int x = pos.x, y = pos.y, z = pos.z;
		// OXCE numbers the path palette ramps from one (Surface::blitRaw).
		// Use its verdict even at zero: the last affordable step may spend exactly all TU.
		const Uint8 ramp = Palette::blockOffset(std::max(0, tile->getMarkerColor() - 1));
		const Uint8 color = ramp + 3;
		const float middle[3] = { x * 16.0f + 8.0f, y * 16.0f + 8.0f, floorOf(tile, z) };
		const int way = tile->getPreview();
		if (!arrows)
		{
			// (numbers alone)
		}
		else if (way >= 0 && way < 8)
		{
			float length = std::sqrt((float)(stepX[way] * stepX[way] + stepY[way] * stepY[way]));
			const float along[2] = { stepX[way] / length, stepY[way] / length }, aside[2] = { -along[1], along[0] };
			const float tail[3] = { middle[0] - along[0] * 4.0f, middle[1] - along[1] * 4.0f, middle[2] };
			const float tip[3] = { middle[0] + along[0] * 5.0f, middle[1] + along[1] * 5.0f, middle[2] };
			const float wingA[3] = { tip[0] - along[0] * 3.0f + aside[0] * 2.5f, tip[1] - along[1] * 3.0f + aside[1] * 2.5f, middle[2] };
			const float wingB[3] = { tip[0] - along[0] * 3.0f - aside[0] * 2.5f, tip[1] - along[1] * 3.0f - aside[1] * 2.5f, middle[2] };
			drawLine3D(tail, tip, color, 2, 1.0f, 0.0f, 0, 1 << 30, false, false);
			drawLine3D(wingA, tip, color, 2, 1.0f, 0.0f, 0, 1 << 30, false, false);
			drawLine3D(wingB, tip, color, 2, 1.0f, 0.0f, 0, 1 << 30, false, false);
		}
		else
		{
			// (up or down: a ring on the floor)
			for (int corner = 0; corner < 8; ++corner)
			{
				const double a0 = corner * Pi / 4.0, a1 = (corner + 1) * Pi / 4.0;
				const float from[3] = { (float)(middle[0] + std::cos(a0) * 4.0), (float)(middle[1] + std::sin(a0) * 4.0), middle[2] };
				const float to[3] = { (float)(middle[0] + std::cos(a1) * 4.0), (float)(middle[1] + std::sin(a1) * 4.0), middle[2] };
				drawLine3D(from, to, color, 2, 1.0f, 0.0f, 0, 1 << 30, false, false);
			}
		}
		const bool showTu = previewTu && tile->getTUMarker() > -1, showEnergy = previewEnergy && tile->getEnergyMarker() > -1;
		if (costs && (showTu || showEnergy))
		{
			double screenX, screenY, depth;
			const double at[3] = { middle[0], middle[1], middle[2] };
			if (!projectToScreen(at, screenX, screenY, depth)) continue;
			// #364. Fit the whole route before viewport clipping. A pair
			// fits when separated along either axis. Comparing against a
			// rounded zoom here made the whole path jump in and out of
			// its smaller size as horizontal clearance crossed a pixel.
			if (costScale > 1 && showTu && showEnergy && way >= 0 && way < 8)
			{
				const Position next(x + stepX[way], y + stepY[way], z);
				const Tile *to = _save->getTile(next);
				if (to && to->getPreview() >= 0 && to->isDiscovered(O_FLOOR))
				{
					const double point[3] = { next.x * 16.0 + 8.0, next.y * 16.0 + 8.0, floorOf(to, z) };
					double nx, ny;
					if (isoViewOf(point, nx, ny))
					{
						const int largest = std::max({tile->getTUMarker(), tile->getEnergyMarker(), to->getTUMarker(), to->getEnergyMarker()});
						const int digits = largest >= 100 ? 3 : 2;
						const double across = std::abs(nx - screenX) / std::max(1, digits * digit);
						const double down = std::abs(ny - screenY) / 15.0;
						costScale = std::clamp(std::max(across, down), 1.0, costScale);
					}
				}
			}
			if (screenX < 0 || screenX >= getWidth() || screenY < 0 || screenY >= getHeight()) continue;
			labels.push_back({ (int)std::lround(screenX), (int)std::lround(screenY),
				showTu ? tile->getTUMarker() : -1, showEnergy ? tile->getEnergyMarker() : -1,
				static_cast<Uint8>(ramp + 1) });
		}
	}

	// The blaster's waypoints: a mark on each, its number, and the way the missile will fly from one to the next.
	std::vector<Position> *waypoints = _map->getWaypoints();
	if (waypoints && !waypoints->empty())
	{
		static Uint8 gold = 0;
		static Uint64 goldOf = 0; // (by the palette's colours: a palette at a freed one's address, or changed in place, is another)
		if (goldOf != _colors.paletteHash) { gold = nearest(255, 200, 40); goldOf = _colors.paletteHash; }
		const BattleUnit *shooter = _save->getSelectedUnit();
		float from[3] = { 0.0f, 0.0f, 0.0f };
		bool haveFrom = false;
		if (shooter && shooter->getTile())
		{
			const Position at = shooter->getPosition();
			from[0] = at.x * 16.0f + 8.0f; from[1] = at.y * 16.0f + 8.0f; from[2] = floorOf(shooter->getTile(), at.z) + shooter->getHeight() * 0.75f;
			haveFrom = true;
		}
		int number = 1;
		for (const Position &waypoint : *waypoints)
		{
			const Tile *tile = _save->getTile(waypoint);
			const float floor = tile ? floorOf(tile, waypoint.z) : waypoint.z * 24.0f;
			const float middle[3] = { waypoint.x * 16.0f + 8.0f, waypoint.y * 16.0f + 8.0f, floor + 12.0f };
			const float corners[4][3] = { { middle[0] - 6.0f, middle[1], floor }, { middle[0], middle[1] - 6.0f, floor }, { middle[0] + 6.0f, middle[1], floor }, { middle[0], middle[1] + 6.0f, floor } };
			for (int corner = 0; corner < 4; ++corner) drawLine3D(corners[corner], corners[(corner + 1) % 4], gold, 2, 1.0f, 0.0f, 0, 1 << 30, false, true);
			const float foot[3] = { middle[0], middle[1], floor };
			drawLine3D(foot, middle, gold, 1, 0.6f, 0.0f, 0, 1 << 30, false, true);
			if (haveFrom && _trajectory.empty()) drawLine3D(from, middle, gold, 1, 0.6f, 0.0f, 0, 1 << 30, false, true); // (the aimed path drawn instead, see FirstPersonMode::updateIsoTrajectory)
			std::copy(middle, middle + 3, from);
			haveFrom = true;
			double screenX, screenY, depth;
			const double above[3] = { middle[0], middle[1], middle[2] + 6.0 };
			if (flat && font && projectToScreen(above, screenX, screenY, depth))
			{
				FirstPerson::DamageNumber label = {};
				label.health = number;
				label.start = now;
				FirstPerson::DamageNumberColors colors = {};
				colors.health = gold;
				colors.outline = 15;
				FirstPerson::drawDamageNumber(this, font, label, (int)std::lround(screenX), (int)std::lround(screenY), textScale, now, colors);
			}
			++number;
		}
	}

	// The cursor: the map's own (see drawIsoCursor).
	drawIsoCursor();
	const CursorType cursor = _map->getCursorType();

	// The selected soldier's arrow over their head, bobbing (the map's: when its cursor shows, on the player's turn): at the
	// map's own slant its own sprite where it put it, over all; turned or tilted, one drawn here.
	const Surface *mapArrow = nullptr;
	int arrowX = 0, arrowY = 0;
	const bool classicArrow = HudIcons::classic(Options::fpsHudIcons, true);
	const bool arrowShown = _map->getSelectedArrow(mapArrow, arrowX, arrowY);
	if (_iso && flat && arrowShown)
	{
		const int x = arrowX + (int)_isoOffset[0], y = arrowY + (int)_isoOffset[1];
		if (classicArrow) drawIsoMapSprite(mapArrow, x, y, 0xFFFFFFF0u, 0, false, false);
		else HudIcons::arrow(*this, (int)isoViewX(x + 4), (int)isoViewY(y + 8), _isoZoomTotal, nearest(255,220,30), nearest(90,60,0));
	}
	const BattleUnit *soldier = _iso || !flat ? nullptr : _save->getSelectedUnit();
	if (soldier && cursor != CT_NONE && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()) && soldier->getPosition().z <= _isoViewLevel && soldier->getTile())
	{
		const int size = soldier->getArmor()->getSize();
		const Position at = soldier->getPosition();
		const double bob = 2.0 * std::sin(now / 1000.0 * 2.0 * Pi * 1.2);
		double head[3];
		if (!drawnFeet(soldier, head))
		{
			head[0] = at.x * 16.0 + 8.0 * size;
			head[1] = at.y * 16.0 + 8.0 * size;
			head[2] = floorOf(soldier->getTile(), at.z);
		}
		head[2] += soldier->getHeight() + soldier->getFloatHeight() + 6.0 + bob;
		double screenX, screenY, depth;
		if (projectToScreen(head, screenX, screenY, depth))
		{
			static Uint8 yellow = 0, dark = 0;
			static Uint64 colorsOf = 0;
			if (colorsOf != _colors.paletteHash) { yellow = nearest(255, 220, 30); dark = nearest(90, 60, 0); colorsOf = _colors.paletteHash; }
			const double scale = std::max(1.0, _iso || _isoTurned ? _isoZoomTotal : 1.0);
			const int tipX = (int)std::lround(screenX), tipY = (int)std::lround(screenY);
			if (classicArrow && mapArrow)
				HudIcons::sprite(*this, *mapArrow, tipX, tipY, scale);
			else
				HudIcons::arrow(*this, tipX, tipY, scale, yellow, dark);
		}
	}

	// #395. The original slant already gets these in the map overlay.
	// GPU and turned views need them once on the flat pass, above the selection arrow.
	if (_isoTurned && flat)
	{
		_map->forEachScannerContact([&](const Position &anchor, int delta) {
			const double point[3] = { (double)anchor.x, (double)anchor.y, (double)anchor.z };
			double x, y, depth;
			if (projectToScreen(point, x, y, depth))
				HudIcons::scanner(*this, (int)std::lround(x), (int)std::lround(y), textScale, delta);
		});
	}

	if (labels.empty()) return;
	const int line = (int)std::lround(7 * costScale);
	for (const auto &label : labels)
	{
		// With arrows, leave space directly below the costs for the direction.
		const int bottom = label.y + (previewArrows ? -(int)std::lround(zoom)
			: (int)std::lround(4 * costScale) + (label.tu >= 0 && label.energy >= 0 ? line / 2 : 0));
		FirstPerson::DamageNumberColors colors = {};
		colors.health = colors.none = label.color; // zero uses the marker's colour too
		colors.outline = 15;
		auto drawMarker = [&](int value, int y) {
			FirstPerson::DamageNumber number = {};
			number.health = value;
			number.start = now;
			FirstPerson::drawDamageNumber(this, font, number, label.x, y, costScale, now, colors);
		};
		if (label.tu >= 0) drawMarker(label.tu, bottom - (label.energy >= 0 ? line : 0));
		if (label.energy >= 0) drawMarker(label.energy, bottom);
	}
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
