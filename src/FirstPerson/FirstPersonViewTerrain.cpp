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
 * FirstPersonViewTerrain.cpp: the battlescape as voxels.
 *
 * Each tile part's voxel model is built from its LOFT shapes (the ones line of fire uses) and
 * coloured from its isometric sprite; the sides of crafts the art never shows are mirrored from
 * the sides it does; doors swing and slide; the ground runs on outside the map; and every frame
 * a snapshot of every tile is taken for the ray caster to read.
 */
#include "FirstPersonView.h"
#include <memory>
#include <algorithm>
#include <chrono>
#include <array>
#include <bitset>
#include <climits>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>
#include <SDL.h>
#include "../Engine/Game.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/Palette.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Battlescape/BattlescapeState.h" // (DEFAULT_ANIM_SPEED: 3DIso steps animated terrain at the map's pace)
#include "../Battlescape/Map.h"
#include "../Battlescape/Pathfinding.h"
#include "../Battlescape/TileEngine.h"
#include "../Mod/MapData.h"
#include "../Mod/MapDataSet.h"
#include "../Mod/RuleDamageType.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleCraft.h"
#include "../Mod/RuleTerrain.h"
#include "../Mod/RuleUfo.h"
#include "../Savegame/Ufo.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/Base.h"
#include "../Savegame/Craft.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Battlescape/Position.h"
#include "RuleFirstPerson.h"
#include "FirstPersonViewShared.h"

namespace OpenXcom
{

namespace
{

/// When a voxel projects onto a transparent pixel of its sprite (the art left a gap there), the
/// nearest drawn pixel up or down the same sprite column gives its colour instead. These are
/// the row offsets tried, nearest first, in sprite pixels.
const int SpriteNudges[] = { 0, -1, 1, -2, 2, -3, 3, -4, 4, -6, 6, -8, 8, -12, 12 };

/// A patch of solid black in a UFO part's art is a hole in the picture, not its colour, when at
/// least this many black pixels touch each other, or when it touches the art's outline (see
/// findHollowPixels).
const int HollowBlackPixels = 40;

/**
 * Finds the pixels of a UFO part's sprite that are a hole in the art rather than its colour:
 * patches of solid black that are big (HollowBlackPixels or more black pixels touching side by
 * side) or touch the picture's outline (a transparent pixel or the sprite's edge beside them).
 * The curved hull of X-COM's UFOs is drawn with black triangles where the isometric camera
 * would look into it, and outlined in black along its edges; in 3D the voxels behind them
 * showed as black stripes and wedges on the inner walls. Small black specks inside the picture
 * (the shadows in a texture) are left alone.
 * @param sprite The sprite.
 * @param palette Its palette, to tell black (darker than 14 of 255 to the eye).
 * @param hollow Set for each pixel (row by row, the sprite's width across) in such a patch.
 * @return True if any pixel is.
 */
bool findHollowPixels(const Surface *sprite, const SDL_Color *palette, std::vector<char> &hollow)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	hollow.assign(width * height, 0);
	auto isBlack = [&](int x, int y)
	{
		const Uint8 color = sprite->getPixel(x, y);
		return color && palette[color].r * 299 + palette[color].g * 587 + palette[color].b * 114 < 14000;
	};
	std::vector<char> visited(width * height, 0);
	std::vector<int> patch, toVisit;
	bool found = false;
	for (int start = 0; start < width * height; ++start)
	{
		if (visited[start] || !isBlack(start % width, start / width)) continue;

		// The patch: every black pixel joined to this one, side by side, and whether it touches
		// the outline.
		patch.clear();
		toVisit.assign(1, start);
		visited[start] = 1;
		bool onOutline = false;
		while (!toVisit.empty())
		{
			const int pixel = toVisit.back();
			toVisit.pop_back();
			patch.push_back(pixel);
			const int x = pixel % width, y = pixel / width;
			const int sides[4][2] = { { x - 1, y }, { x + 1, y }, { x, y - 1 }, { x, y + 1 } };
			for (const auto &side : sides)
			{
				if (side[0] < 0 || side[1] < 0 || side[0] >= width || side[1] >= height || !sprite->getPixel(side[0], side[1]))
				{
					onOutline = true;
					continue;
				}
				const int sideIndex = side[1] * width + side[0];
				if (!visited[sideIndex] && isBlack(side[0], side[1]))
				{
					visited[sideIndex] = 1;
					toVisit.push_back(sideIndex);
				}
			}
		}

		// Big enough, or on the outline: a hole.
		if ((int)patch.size() >= HollowBlackPixels || onOutline)
		{
			for (const int pixel : patch) hollow[pixel] = 1;
			found = true;
		}
	}
	return found;
}

/**
 * Paints the voxels that took their colour from a hole in the art (see findHollowPixels) like
 * the voxels around them: pass by pass, each takes the colour of a neighbour with a real colour
 * (one of its six; the ones in the same layer first), so the paint spreads in from the hole's
 * edges. Any with no such voxel within reach take the sprite's most common colour.
 * @param model The model, its voxels coloured (the hollow ones too, black).
 * @param hollowVoxels The hollow voxels, as (z * 16 + y) * 16 + x; used up.
 * @param fallbackColor The sprite's most common colour.
 */
void fillHollowVoxels(FirstPersonView::VoxelModel &model, std::vector<int> &hollowVoxels, Uint8 fallbackColor)
{
	std::vector<char> unpainted(24 * 16 * 16, 0);
	for (const int voxel : hollowVoxels) unpainted[voxel] = 1;
	const int sides[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	std::vector<std::pair<int, Uint8>> paintedNow;
	for (int pass = 0; pass < 48 && !hollowVoxels.empty(); ++pass)
	{
		// Each hollow voxel next to a painted one takes its colour (all at once, after the pass,
		// so the paint moves one voxel a pass).
		paintedNow.clear();
		for (const int voxel : hollowVoxels)
		{
			const int x = voxel % 16, y = (voxel / 16) % 16, z = voxel / 256;
			for (const auto &side : sides)
			{
				const int sideX = x + side[0], sideY = y + side[1], sideZ = z + side[2];
				if (sideX < 0 || sideY < 0 || sideZ < 0 || sideX > 15 || sideY > 15 || sideZ > 23) continue;
				const Uint8 sideColor = model.color[sideZ][sideY][sideX];
				if (sideColor && !unpainted[(sideZ * 16 + sideY) * 16 + sideX])
				{
					paintedNow.push_back({ voxel, sideColor });
					break;
				}
			}
		}
		if (paintedNow.empty()) break;
		for (const auto &painted : paintedNow)
		{
			model.color[painted.first / 256][(painted.first / 16) % 16][painted.first % 16] = painted.second;
			unpainted[painted.first] = 0;
		}
		hollowVoxels.erase(std::remove_if(hollowVoxels.begin(), hollowVoxels.end(), [&](int voxel) { return !unpainted[voxel]; }), hollowVoxels.end());
	}
	for (const int voxel : hollowVoxels) model.color[voxel / 256][(voxel / 16) % 16][voxel % 16] = fallbackColor;
}

/**
 * Empties a voxel model, ready to be built: no solid voxels, no glass, no glow, no colours for
 * the hidden sides, and an inverted bounding box (min 255, max 0) that the first solid voxel
 * will set.
 * @param model The model to clear.
 */
void clearModel(FirstPersonView::VoxelModel &model)
{
	// Every colour 0 (empty) and every glass and hole bit off.
	std::fill(&model.color[0][0][0], &model.color[0][0][0] + sizeof(model.color), (Uint8)0);
	std::fill(&model.glass[0][0], &model.glass[0][0] + 24 * 16, (Uint16)0);
	std::fill(&model.lookOnly[0][0], &model.lookOnly[0][0] + 24 * 16, (Uint16)0);
	std::fill(&model.clear[0][0], &model.clear[0][0] + 24 * 16, (Uint16)0);

	model.pulse = false;
	// No light source found yet.
	model.glow[0] = model.glow[1] = model.glow[2] = 0.0f;
	model.glowCount = 0;
	model.glowColor = 0;
	model.glowMinZ = 0;

	// No colours yet for the sides the isometric art never shows.
	std::fill(&model.plan[0][0], &model.plan[0][0] + 16 * 16, (Uint8)0);
	std::fill(&model.east[0][0], &model.east[0][0] + 24 * 16, (Uint8)0);
	std::fill(&model.south[0][0], &model.south[0][0] + 24 * 16, (Uint8)0);

	// Not a UFO part's steady model (see buildUfoModel): no lights marked, no smooth shading.
	model.lit = nullptr;
	model.exposed = nullptr;
	model.pulseKind = 0;

	// Empty, not a ghost, with a bounding box that any solid voxel will shrink onto.
	model.empty = true;
	model.ghostly = false;
	model.solidGhost = false;
	model.wayThrough = false;
	model.water = false;
	model.stillWater = 0;
	std::fill(model.screen, model.screen + 24, (Uint16)0);
	model.screenWest = false;
	model.glassScreen = false;
	model.liquidHeight = 0;
	model.artFill = false;
	model.openingGlass = false;
	model.cropBlock = 0;
	model.ghostKind = 0;
	model.reliefRises = false;
	model.foliage = false;
	model.ghost = nullptr;
	for (int axis = 0; axis < 3; ++axis)
	{
		model.min[axis] = 255;
		model.max[axis] = 0;
	}
}

using FloorFace = Uint8[16][16];

// A two-colour grid (base tiles, deck plates) is drawn in pixel pairs.
// Each pair samples a square with odd x+y. A single background sample
// rules out a grid line through that row and column. Only fill the other
// squares if the inferred grid reproduces every painted pair exactly.
bool restoreFloorGrid(FloorFace &face, Uint8 background)
{
	std::bitset<16> rows, columns;
	rows.set();
	columns.set();
	Uint8 line = 0;
	for (int y = 0; y < 16; ++y)
		for (int x = 1 - y % 2; x < 16; x += 2)
		{
			const Uint8 color = face[y][x];
			if (color == background)
			{
				rows.reset(y);
				columns.reset(x);
			}
			else if (line && color != line) return false;
			else line = color;
		}
	if (!line || rows.none() || columns.none()) return false;
	for (int y = 0; y < 16; ++y)
		for (int x = 1 - y % 2; x < 16; x += 2)
			if (face[y][x] == line && !rows[y] && !columns[x]) return false;

	for (int y = 0; y < 16; ++y)
		for (int x = y % 2; x < 16; x += 2)
			face[y][x] = rows[y] || columns[x] ? line : background;
	return true;
}

// Look for a stripe between two bands of the same background colour.
// Half a tile also picks up the approach to a bend. Compare palette
// groups so shading along a stripe doesn't break it.
bool hasFloorStripe(const FloorFace &face)
{
	for (bool across : {false, true})
		for (int start : {0, 8})
		{
			int before = -1, last = -1;
			for (int i = 0; i < 16; ++i)
			{
				auto group = [&](int j) { return (across ? face[i][j] : face[j][i]) >> 4; };
				int band = group(start);
				for (int j = start + 1; j < start + 8; ++j)
					if (group(j) != band) { band = -1; break; }
				if (band == last) continue;
				if (band >= 0 && last >= 0 && band == before) return true;
				before = last;
				last = band;
			}
		}
	return false;
}

// A complete floor diamond has exactly 256 painted pixels. Each run of
// four in the 2:1 artwork covers a 2x2 square. Projecting the top of the
// collision slab instead shifts the paint inwards until it meets the
// corrected border, putting a kink in straight lines at every tile join.
bool paintStripedFloor(FirstPersonView::VoxelModel &model, const Surface &sprite, Uint8 background)
{
	FloorFace face;
	bool paired = true;
	for (int y = 0; y < 16; y += 2)
		for (int x = 0; x < 16; x += 2)
		{
			const int col = 14 + x - y, row = 25 + (x + y) / 2;
			const Uint8 *pixels = sprite.getRaw(col, row);
			for (int i = 0; i < 4; ++i)
				if (!pixels[i] || !model.color[1][y + i / 2][x + i % 2]) return false;

			// The outer pixels are west and east. The middle two share
			// a column in projection. Follow the colour groups above and
			// below to decide which belongs to the north corner.
			Uint8 west = pixels[0], north = pixels[1], south = pixels[2], east = pixels[3];
			if (west != north || south != east) paired = false;
			if ((north >> 4) != (south >> 4))
			{
				auto vote = [&](Uint8 sample) {
					if (!sample) return 0;
					return ((sample >> 4) == (north >> 4)) - ((sample >> 4) == (south >> 4));
				};
				auto support = [&](int i, int dy) { return vote(sprite.getPixel(col + i, row + dy)); };
				// A one-pixel vertical stroke in the sprite runs diagonally
				// on the ground. Keep it connected across successive rows.
				if (vote(west) == -1 && vote(east) == -1 && support(1,-1) == 1 && support(1,1) == 1)
					std::swap(west, north);
				else if (vote(west) == 1 && vote(east) == 1 && support(2,-1) == -1 && support(2,1) == -1)
					std::swap(east, south);
				else if (support(1,-1) + support(2,-1) < support(1,1) + support(2,1))
					std::swap(north, south);
			}
			face[y][x] = north;
			face[y][x + 1] = east;
			face[y + 1][x] = west;
			face[y + 1][x + 1] = south;
		}
	// Commit the candidate only for a verified grid or a continuous
	// marking. Ordinary textures keep the original sampling.
	const bool grid = paired && restoreFloorGrid(face, background);
	if (!grid && !hasFloorStripe(face)) return false;
	std::memcpy(model.color[1], face, sizeof(face));
	return true;
}

// A two-voxel wall can be drawn as a solid prism instead of a flat face.
// Its sprite has a 16-column face, a two-column end and a stepped top.
// Reading the end as part of the face repeats a dark post at every join
// (e.g. UFO barn brickwork, #415). Check the outline in both directions
// before changing any colours. Windows can interrupt the middle of a wall.
bool paintPrismWall(FirstPersonView::VoxelModel &model, const Surface &art, const MapData &part)
{
	const bool north = part.getObjectType() == O_NORTHWALL;
	const int across = north ? 1 : 0;
	if (art.getWidth() != 32 || art.getHeight() != 40 || model.empty
		|| model.min[across] != 0 || model.max[across] != 1
		|| model.min[1 - across] != 0 || model.max[1 - across] != 15
		|| model.min[2] != 0 || model.max[2] != 23) return false;
	for (int frame = 1; frame < 8; ++frame)
		if (part.getSprite(frame) != part.getSprite(0)) return false;

	auto column = [north](int i) { return north ? 14 + i : 17 - i; };
	for (int row = 0; row < 40; ++row)
		if (art.getPixel(column(-1), row)) return false;
	for (int i = 0; i < 18; ++i)
	{
		const int x = column(i);
		const int top = std::max(1, i / 2), bottom = std::min(32, 25 + i / 2);
		if (!art.getPixel(x, top) || art.getPixel(x, top - 1) || art.getPixel(x, bottom + 1)
			|| (!art.getPixel(x, bottom) && !art.getPixel(x, bottom - 1))) return false;
		// The far end must run the full height of the sprite.
		if (i >= 16)
			for (int row = 9; row <= 32; ++row)
				if (!art.getPixel(x, row)) return false;
	}

	// Keep the rim on top. The face starts one row lower, two columns
	// towards the centre of the sprite. Never add voxels or move a pane.
	for (int along = 0; along < 16; ++along)
		for (int z = 0; z < 24; ++z)
		{
			const Uint8 paint = z == 23 ? art.getPixel(column(along + 2), 1 + along / 2)
				: art.getPixel(column(along), 25 + along / 2 - z);
			if (!paint) continue;
			for (int depth = 0; depth < 2; ++depth)
			{
				const int x = north ? along : depth, y = north ? depth : along;
				if (model.color[z][y][x] && !((model.glass[z][y] | model.clear[z][y]) & (1 << x)))
					model.color[z][y][x] = paint;
			}
		}
	return true;
}

// Only a complete west face proves which side of the centre pixel to use.
// Its sixteen columns run from 15 to 0, mirroring a north wall's 16 to 31.
// Sampling 16 to 1 instead cuts off the last column and staggers the trim.
bool completeWestFace(const MapData &part, const std::vector<Uint16> &lofts, const Surface &art)
{
	if (art.getWidth() != 32 || art.getHeight() != 40 || part.getYOffset() != 0) return false;
	for (int frame = 1; frame < 8; ++frame)
		if (part.getSprite(frame) != part.getSprite(0)) return false;
	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t start = part.getLoftID(layer) * 16;
		if (start + 16 > lofts.size()) return false;
		for (int y = 0; y < 16; ++y)
			if (!(lofts[start + y] & 0x8000)) return false;
	}
	for (int along = 0; along < 16; ++along)
	{
		const int column = 15 - along, top = 1 + along / 2;
		if (art.getPixel(column, top - 1)) return false;
		for (int row = top; row < top + 24; ++row)
			if (!art.getPixel(column, row)) return false;
	}
	return true;
}

// The transport ramp is a thin sheet of four equal treads. The first
// LOFT strip has only three rows, leaving a slit across the whole ramp.
// Require that exact profile and a painted tread across the missing row.
// This affects the view alone. The shared collision templates stay intact.
int rampSeamLayer(const MapData &part, const std::vector<Uint16> &lofts, const Surface &art)
{
	const int base = -part.getTerrainLevel() - 4;
	if ((base != 0 && base != 8 && base != 16) || part.getYOffset() != base
		|| part.getTUCost(MT_WALK) >= Pathfinding::INVALID_MOVE_COST || part.getBigWall()
		|| part.isGravLift() || part.isDoor() || part.isUFODoor()) return -1;

	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t start = part.getLoftID(layer) * 16;
		if (start + 16 > lofts.size()) return -1;
		for (int y = 0; y < 16; ++y)
		{
			const bool tread = y != 3 && layer == base / 2 + y / 4;
			if (lofts[start + y] != (tread ? 0xffff : 0)) return -1;
		}
	}
	// A tread is two voxels high. Some mods draw it one row lower.
	for (int row : { 23, 24 })
	{
		bool painted = true;
		for (int x = 0; x < 16; ++x)
			painted = painted && art.getPixel(16 + x - 3, row + (x + 3) / 2);
		if (painted) return base / 2;
	}
	return -1;
}

/**
 * Recolours the top of a thin plate (a floor, a roof) that the art draws as a raised slab. On
 * such a sprite the plate's top, projected where its voxels really are, lands on the slab's
 * side edge instead of its top face (the Skyranger's roof plates; a band of cabin trim on every
 * tile). So the top layer's projection is lifted until its outline meets the top of what the
 * sprite draws, and the top layer takes its colours again from there.
 *
 * The geometry is the same as in buildModel: the voxel (x, y, z) of the tile lands on sprite
 * pixel (16 + x - y, 24 + (x + y) / 2 - z + yOffset).
 * @param model The model, already built from its LOFT templates; only its top layer changes.
 * @param sprite The tile part's isometric sprite (32x40 pixels).
 * @param yOffset How many pixels higher than usual the map draws this sprite (MapData::getYOffset).
 * @param nudgeCount How many of SpriteNudges to try when a pixel is transparent.
 */
void fitPlateTopToSprite(FirstPersonView::VoxelModel &model, const Surface *sprite, int yOffset, int nudgeCount)
{
	// For each sprite column, the first row from the top that the art draws (-1: nothing in it).
	int spriteTop[32];
	for (int spriteX = 0; spriteX < 32; ++spriteX)
	{
		spriteTop[spriteX] = -1;
		for (int spriteY = 0; spriteX < sprite->getWidth() && spriteY < sprite->getHeight(); ++spriteY)
		{
			if (sprite->getPixel(spriteX, spriteY)) { spriteTop[spriteX] = spriteY; break; }
		}
	}

	// How badly the plate's top fits the sprite when lifted by some pixels: for each sprite
	// column, the highest row the top layer's voxels land on (left in plateOutline, used below)
	// against the first row the art draws there; the average gap over the columns where both
	// exist, times 16 to keep some precision in integers (INT_MAX: no column to compare).
	int plateOutline[32];
	auto misfit = [&](int lift)
	{
		// The outline of the top layer, projected and lifted.
		std::fill(plateOutline, plateOutline + 32, INT_MAX);
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const int topLayer = model.max[2];
				if (!model.color[topLayer][y][x]) continue;
				const int spriteX = std::clamp(16 + x - y, 0, 31);
				plateOutline[spriteX] = std::min(plateOutline[spriteX], 24 + (x + y) / 2 - topLayer + yOffset - lift);
			}
		// The average gap between that outline and the drawn top, column by column.
		int totalGap = 0, columnCount = 0;
		for (int spriteX = 0; spriteX < 32; ++spriteX)
		{
			if (plateOutline[spriteX] == INT_MAX || spriteTop[spriteX] < 0) continue;
			totalGap += std::abs(spriteTop[spriteX] - plateOutline[spriteX]);
			++columnCount;
		}
		return columnCount ? totalGap * 16 / columnCount : INT_MAX;
	};

	// Try lifting by 1 to 12 pixels and keep the lift that fits best.
	int bestLift = 0, bestMisfit = misfit(0);
	for (int lift = 1; lift <= 12; ++lift)
	{
		const int liftMisfit = misfit(lift);
		if (liftMisfit < bestMisfit) { bestLift = lift; bestMisfit = liftMisfit; }
	}

	// Only a lift that fits at least twice as well as none is believed: then the art really
	// draws a raised slab.
	if (bestLift > 0 && bestMisfit * 2 < misfit(0)) // (misfit(0) leaves the unlifted outline behind)
	{
		// Each column of the sprite is lifted by its own amount, the gap between the unlifted
		// outline and the drawn top there (a curved roof is drawn higher on one side); a column
		// without both takes the best overall lift.
		int columnLift[32];
		for (int spriteX = 0; spriteX < 32; ++spriteX)
		{
			columnLift[spriteX] = plateOutline[spriteX] != INT_MAX && spriteTop[spriteX] >= 0
				? std::clamp(plateOutline[spriteX] - spriteTop[spriteX], 0, 12) : bestLift;
		}

		// Recolour every solid voxel of the top layer from the lifted spot in the sprite (the
		// nearest drawn pixel up or down the column if it is transparent; unchanged if none).
		const int topLayer = model.max[2];
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				if (!model.color[topLayer][y][x]) continue;
				const int spriteX = std::clamp(16 + x - y, 0, sprite->getWidth() - 1);
				const int spriteY = 24 + (x + y) / 2 - topLayer + yOffset - columnLift[std::min(spriteX, 31)];
				Uint8 color = 0;
				for (int nudge = 0; nudge < nudgeCount && !color; ++nudge) color = sprite->getPixel(spriteX, spriteY + SpriteNudges[nudge]);
				if (color) model.color[topLayer][y][x] = color;
			}
	}
}

/**
 * The colour of a palette nearest to an RGB colour (0..255 per channel), weighting the channels
 * by how bright they look to the eye. Colour 0 is transparent, so it is never picked.
 */
Uint8 nearestColor(const SDL_Color *palette, const float *rgb)
{
	int best = 1;
	float bestDistance = 1e9f;
	for (int index = 1; index < 256; ++index)
	{
		const float dr = palette[index].r - rgb[0], dg = palette[index].g - rgb[1], db = palette[index].b - rgb[2];
		const float distance = dr * dr * 0.3f + dg * dg * 0.59f + db * db * 0.11f;
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = index;
		}
	}
	return (Uint8)best;
}

/**
 * Which pixels of a wall's art its animation changes, in any of its frames (a display's show): a flag per pixel of its first
 * frame's sprite, row by row; empty for art that doesn't animate or has no sprite.
 * @param mapData The wall's record.
 * @param width Set to the sprite's width.
 * @param height Set to its height.
 * @param firstFrame Set to its first frame's sprite (null without one).
 * @param movingGroups Set to the colour groups of the changing pixels, in any of the frames, a bit each.
 * @return The flags.
 */
static std::vector<char> animatedPixels(const MapData *mapData, int &width, int &height, const Surface **firstFrame = nullptr, Uint16 *movingGroups = nullptr)
{
	SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
	const Surface *first = art ? art->getFrame(mapData->getSprite(0)) : nullptr;
	if (firstFrame) *firstFrame = first;
	if (movingGroups) *movingGroups = 0;
	if (!first)
	{
		return {};
	}
	width = first->getWidth();
	height = first->getHeight();
	std::vector<const Surface*> frames;
	for (int frame = 1; frame < 8; ++frame)
	{
		const Surface *other = art->getFrame(mapData->getSprite(frame));
		if (other && other != first && other->getWidth() == width && other->getHeight() == height) frames.push_back(other);
	}
	std::vector<char> moving((size_t)width * height, 0);
	bool any = false;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const Uint8 color = first->getPixel(x, y);
			for (const Surface *other : frames)
			{
				const Uint8 otherColor = other->getPixel(x, y);
				if (otherColor == color) continue;
				moving[(size_t)y * width + x] = 1;
				any = true;
				if (movingGroups && otherColor) *movingGroups |= (Uint16)(1 << (otherColor >> 4));
			}
			if (movingGroups && color && moving[(size_t)y * width + x]) *movingGroups |= (Uint16)(1 << (color >> 4));
		}
	if (!any) moving.clear();
	return moving;
}

/**
 * A liquid screen's show on its art (setting "Liquid screens"): the pixels its animation changes (see animatedPixels),
 * and the still pixels joined to them, side by side, in one of their colour groups that isn't the frame's (a group of
 * the art's outline, a pixel beside a transparent one or the sprite's edge, is the frame's). A computer's screen plays a
 * few glyphs blinking on a show that stands still (a player, GitHub issue #300: X-COM's UFO navigation screens, 37 to 46
 * of their 175 to 188 green pixels change): the show is the whole screen, as the entertainment panels' is (whose
 * animation changes nearly all of it: they gain a few pixels inside it, of their own colours).
 * @param mapData The wall's record.
 * @param width Set to the sprite's width.
 * @param height Set to its height.
 * @param firstFrame Set to its first frame's sprite (null without one).
 * @param movingGroups Set to the colour groups of the changing pixels, in any of the frames, a bit each.
 * @return A flag per pixel of its first frame's sprite, row by row; empty for art that doesn't animate.
 */
static std::vector<char> screenPixels(const MapData *mapData, int &width, int &height, const Surface **firstFrame = nullptr, Uint16 *movingGroups = nullptr)
{
	const Surface *first = nullptr;
	Uint16 moved = 0;
	std::vector<char> show = animatedPixels(mapData, width, height, &first, &moved);
	if (firstFrame) *firstFrame = first;
	if (movingGroups) *movingGroups = moved;
	if (!first || show.empty())
	{
		return show;
	}
	auto drawn = [&](int x, int y) { return x >= 0 && y >= 0 && x < width && y < height && first->getPixel(x, y) != 0; };
	Uint16 outline = 0;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const Uint8 color = first->getPixel(x, y);
			if (color && !(drawn(x + 1, y) && drawn(x - 1, y) && drawn(x, y + 1) && drawn(x, y - 1))) outline |= (Uint16)(1 << (color >> 4));
		}
	const Uint16 joining = moved & (Uint16)~outline;
	std::vector<int> next;
	for (int pixel = 0; pixel < width * height; ++pixel)
		if (show[pixel]) next.push_back(pixel);
	while (!next.empty())
	{
		const int pixel = next.back(), x = pixel % width, y = pixel / width;
		next.pop_back();
		static const int Sides[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (const auto &side : Sides)
		{
			const int sideX = x + side[0], sideY = y + side[1];
			if (!drawn(sideX, sideY) || show[sideY * width + sideX] || !((joining >> (first->getPixel(sideX, sideY) >> 4)) & 1)) continue;
			show[sideY * width + sideX] = 1;
			next.push_back(sideY * width + sideX);
		}
	}
	return show;
}

/**
 * The colour groups of a liquid screen (setting "Liquid screens", the mod's table `liquidScreens:`): those of the
 * pixels of its show (see screenPixels) in any of its frames, less those of its frame (a group is the frame's when
 * DisplayFrameGroupShare of the still pixels outside the show are in it). The alien entertainment panels: the yellow
 * show's six groups, the blue one's blues and pinks; not the grey pedestal round them. A computer's screen: its green.
 * @param mapData The wall's record.
 * @return The groups, a bit each; 0 for a wall whose art doesn't animate.
 */
static Uint16 screenGroups(const MapData *mapData)
{
	int width = 0, height = 0;
	const Surface *first = nullptr;
	Uint16 movingGroups = 0;
	const std::vector<char> moving = screenPixels(mapData, width, height, &first, &movingGroups);
	if (!first || moving.empty())
	{
		return 0;
	}
	int stillCounts[16] = {}, still = 0;
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const Uint8 color = first->getPixel(x, y);
			if (!color || moving[y * width + x]) continue;
			++stillCounts[color >> 4];
			++still;
		}
	Uint16 stillGroups = 0;
	for (int group = 0; group < 16; ++group)
		if (still && stillCounts[group] >= DisplayFrameGroupShare * still) stillGroups |= (Uint16)(1 << group);
	return movingGroups & (Uint16)~stillGroups;
}

/**
 * A liquid screen's show on its shown face (setting "Liquid screens"; a player, GitHub issue #272): each voxel of the face
 * whose pixel is the show (see screenPixels) is the show (VoxelModel::screen), whatever its colour group. The blue panels' show has
 * pinks and purples their still frame has too, and the groups alone (see screenGroups) left those flat and unmirrored
 * ("blue panels seem to lose reflection on pink / purple pixels"). And the panel's end along the wall: its art has a strip
 * of the frame's purple two pixels wide there, which the map hides under the next panel along the wall; in 3D it stood as a
 * purple line between every two panels (the same player: "probably should be removed ... to mirror properly"). Its voxels on
 * the face take the show beside them, in each frame.
 * @param model The wall's model, its voxels coloured from this frame's art.
 * @param mapData Its record.
 * @param yOffset How many pixels higher than usual the map draws its sprite.
 */
static void liquidScreenFace(FirstPersonView::VoxelModel &model, const MapData *mapData, int yOffset)
{
	int width = 0, height = 0;
	const std::vector<char> moving = screenPixels(mapData, width, height);
	if (moving.empty())
	{
		return;
	}
	const bool west = mapData->getObjectType() == O_WESTWALL;
	model.screenWest = west;
	for (int z = 0; z < Position::TileZ; ++z)
	{
		// The face's voxel at each place along the wall, the one the map's view meets first (a west wall's eastmost, a
		// north wall's southmost), and whether its pixel is the show.
		int depthOf[Position::TileXY];
		for (int along = 0; along < Position::TileXY; ++along)
		{
			depthOf[along] = -1;
			for (int depth = Position::TileXY - 1; depth >= 0 && depthOf[along] < 0; --depth)
			{
				if (model.color[z][west ? along : depth][west ? depth : along]) depthOf[along] = depth;
			}
			if (depthOf[along] < 0) continue;
			const int x = west ? depthOf[along] : along, y = west ? along : depthOf[along];
			const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
			if (spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height && moving[spriteY * width + spriteX]) model.screen[z] |= (Uint16)(1 << along);
		}
		// The end strip (a west wall's south end, a north wall's east end, the last two voxels): where it isn't the show and
		// differs in colour group from the voxel beside it, it takes that voxel's colour (the show's, or the pedestal's below
		// the screen), and is the show where that is.
		for (int along = Position::TileXY - 2; along < Position::TileXY; ++along)
		{
			if (depthOf[along] < 0 || depthOf[along - 1] < 0 || ((model.screen[z] >> along) & 1)) continue;
			const int x = west ? depthOf[along] : along, y = west ? along : depthOf[along];
			const int fromX = west ? depthOf[along - 1] : along - 1, fromY = west ? along - 1 : depthOf[along - 1];
			if ((model.color[z][y][x] >> 4) == (model.color[z][fromY][fromX] >> 4)) continue;
			model.color[z][y][x] = model.color[z][fromY][fromX];
			model.screen[z] |= (Uint16)(model.screen[z] >> (along - 1) & 1) << along;
		}
	}
}

/**
 * Gives what stands above still water the art's colours that aren't the water's (a player, GitHub issue #261: a
 * paddy's rice, the game's own voxels, a few thin stalks, "all of its actual sprite data is green"): projected, those
 * voxels landed on the water the art draws behind its tufts and stood blue. Each voxel above the water's face (the
 * highest layer with voxels over half the tile) coloured as the water takes the colour of the art's nearest pixel that
 * isn't water. Art all water is left as it is.
 * And where all that stands above the water is thin stalks (no two side by side: the rice), the water's face is water
 * wherever no stalk stands: the art's tufts, projected flat, had painted it green round them, and that paint went with
 * the stalks when they were shot (the same player: "green paint should be limited TO the stock"). Each such voxel of the
 * face takes the colour of the art's nearest water pixel. Islands of mud or moss, more than stalks, keep their faces.
 * @param model The floor's model, its voxels coloured from its art, its face filled in.
 * @param sprite Its sprite frame.
 * @param groups The water's colour groups, a bit each (VoxelModel::stillWater).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void dryAboveWater(FirstPersonView::VoxelModel &model, const Surface *sprite, Uint16 groups, int yOffset)
{
	auto water = [groups](Uint8 color) { return ((groups >> (color >> 4)) & 1) != 0; };
	int face = -1;
	for (int z = 0; z < Position::TileZ; ++z)
	{
		int filled = 0;
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x) filled += model.color[z][y][x] != 0;
		if (filled * 2 >= Position::TileXY * Position::TileXY) face = z;
	}
	if (face < 0) return;
	// The colour of the art's pixel nearest to where a voxel lands (buildModel's projection) that is water, or isn't.
	const int width = sprite->getWidth(), height = sprite->getHeight();
	auto nearest = [&](int x, int y, int z, bool wet, Uint8 &color)
	{
		const int atX = 16 + x - y, atY = 24 + (x + y) / 2 - z + yOffset;
		int best = INT_MAX;
		for (int spriteY = 0; spriteY < height; ++spriteY)
			for (int spriteX = 0; spriteX < width; ++spriteX)
			{
				const Uint8 pixel = sprite->getPixel(spriteX, spriteY);
				const int distance = (spriteX - atX) * (spriteX - atX) + (spriteY - atY) * (spriteY - atY);
				if (pixel && water(pixel) == wet && distance < best)
				{
					best = distance;
					color = pixel;
				}
			}
	};
	bool standing = false, stalks = true;
	bool stalkAt[Position::TileXY][Position::TileXY] = {};
	for (int z = face + 1; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!model.color[z][y][x]) continue;
				standing = stalkAt[y][x] = true;
				if ((x > 0 && model.color[z][y][x - 1]) || (y > 0 && model.color[z][y - 1][x])) stalks = false;
				if (water(model.color[z][y][x])) nearest(x, y, z, false, model.color[z][y][x]);
			}
	if (!standing || !stalks) return;
	for (int y = 0; y < Position::TileXY; ++y)
		for (int x = 0; x < Position::TileXY; ++x)
			if (model.color[face][y][x] && !stalkAt[y][x] && !water(model.color[face][y][x])) nearest(x, y, face, true, model.color[face][y][x]);
}

/**
 * Repaints the voxels of a terrain part coloured with its art's filler (the mod's table `filler:`: a colour of no
 * meaning, painted where the map never shows the picture, covered by the tiles beside it): each takes the colour of
 * the nearest voxel of the part's own colours in its layer, or, with none there, the part's commonest one. A part
 * wholly of filler stays as drawn unless its rule supplies a fallback colour.
 * @param model The model, its voxels coloured from its art.
 * @param paint The filler colours and optional fallback.
 */
void repaintFiller(FirstPersonView::VoxelModel &model, const RuleFirstPerson::Filler &paint)
{
	const auto &filler = paint.colors;
	int counts[256] = {};
	bool any = false;
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = model.color[z][y][x];
				if (!color) continue;
				if (filler[color]) any = true;
				else ++counts[color];
			}
	int common = 0;
	for (int color = 1; color < 256; ++color) if (counts[color] > counts[common]) common = color;
	if (!common) common = paint.fallback;
	if (!any || !common) return;
	for (int z = 0; z < 24; ++z)
	{
		// (the layer as it was: a repainted voxel is no source for the next)
		Uint8 layer[16][16];
		std::memcpy(layer, model.color[z], sizeof(layer));
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				if (!filler[layer[y][x]]) continue;
				int best = INT_MAX;
				Uint8 color = (Uint8)common;
				for (int b = 0; b < 16; ++b)
					for (int a = 0; a < 16; ++a)
					{
						const Uint8 own = layer[b][a];
						const int distance = (a - x) * (a - x) + (b - y) * (b - y);
						if (distance < best && own && !filler[own]) { best = distance; color = own; }
					}
				model.color[z][y][x] = color;
			}
	}
}

/**
 * Paints a picture on a part's side straight (the mod's table `decals:`, see RuleFirstPerson::Decal; the owner: "The X on
 * the side is skewed!"). The art draws it as on a flat panel facing east (south); the voxels the side shows under it lie at
 * different depths (the Skyranger's hull narrowing to its nose: 13 voxels in at one end, 6 at the other), and each coloured
 * from the pixel it lands on, the picture shears across them. Each voxel the side shows on a row (the first from the east,
 * the south) is painted from the pixel where the panel would be on that row: the panel stands at the middle depth of those
 * voxels under the picture. From the side the picture is then as drawn; from the map's own angle it moves by a few pixels
 * where the voxels lie off the panel, so near that angle the part shows the art as it is (see decalModel). Only the voxels
 * under the picture, where it was or where it goes, change, up to the hull's shoulder.
 * @param model The part's model, coloured.
 * @param sprite The art it was coloured from.
 * @param decal The picture's area in the art and the side it is on.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
static void paintDecal(FirstPersonView::VoxelModel &model, const Surface *sprite, const RuleFirstPerson::Decal &decal, int yOffset)
{
	static constexpr int DecalShoulder = 2; // (how far behind the panel a step whose top shows is the hull's shoulder: see below)
	const int width = sprite->getWidth(), height = sprite->getHeight();
	auto inArea = [&decal](int spriteX, int spriteY) {
		return spriteX >= decal.area[0] && spriteY >= decal.area[1] && spriteX <= decal.area[2] && spriteY <= decal.area[3];
	};
	// (the voxel at a depth on a row, and the pixel it lands on: buildModel's projection)
	auto voxelAt = [&model, &decal](int z, int across, int depth) -> Uint8& {
		return decal.south ? model.color[z][depth][across] : model.color[z][across][depth];
	};
	auto pixelOf = [&decal, yOffset](int z, int across, int depth, int &spriteX, int &spriteY) {
		const int x = decal.south ? across : depth, y = decal.south ? depth : across;
		spriteX = 16 + x - y;
		spriteY = 24 + (x + y) / 2 - z + yOffset;
	};
	// The voxel the side shows on each row (-1: none), and the depths of those under the picture.
	int shown[24][16];
	std::vector<int> depths;
	for (int z = 0; z < 24; ++z)
		for (int across = 0; across < 16; ++across)
		{
			shown[z][across] = -1;
			for (int depth = 15; depth >= 0; --depth)
				if (voxelAt(z, across, depth)) { shown[z][across] = depth; break; }
			if (shown[z][across] < 0) continue;
			int spriteX, spriteY;
			pixelOf(z, across, shown[z][across], spriteX, spriteY);
			if (inArea(spriteX, spriteY)) depths.push_back(shown[z][across]);
		}
	if (depths.empty()) return;
	std::nth_element(depths.begin(), depths.begin() + depths.size() / 2, depths.end());
	const int panel = depths[depths.size() / 2];
	// (the voxel the side shows on a row painted from the panel's pixel: where that or its own pixel is the picture's)
	auto painted = [&](int z, int across, int &spriteX, int &spriteY, int &panelX, int &panelY) {
		const int depth = shown[z][across];
		if (depth < 0) return false;
		pixelOf(z, across, depth, spriteX, spriteY);
		pixelOf(z, across, panel, panelX, panelY);
		return (inArea(spriteX, spriteY) || inArea(panelX, panelY)) && panelX >= 0 && panelY >= 0 && panelX < width && panelY < height;
	};
	// Up each column the picture ends at the hull's shoulder: the first step well behind the panel whose top shows (seen
	// from above it would carry the picture onto the hull's top; and the ledge above it is the hull's, not the side's).
	int end[16];
	for (int across = 0; across < 16; ++across)
	{
		end[across] = 24;
		for (int z = 0; z < 24 && end[across] == 24; ++z)
		{
			int spriteX, spriteY, panelX, panelY;
			const int depth = shown[z][across];
			if (painted(z, across, spriteX, spriteY, panelX, panelY) && (z == 23 || !voxelAt(z + 1, across, depth)) && depth < panel - DecalShoulder)
				end[across] = z;
		}
	}
	for (int z = 0; z < 24; ++z)
		for (int across = 0; across < 16; ++across)
		{
			int spriteX, spriteY, panelX, panelY;
			if (z >= end[across] || !painted(z, across, spriteX, spriteY, panelX, panelY)) continue;
			if (const Uint8 color = sprite->getPixel(panelX, panelY)) voxelAt(z, across, shown[z][across]) = color;
		}
	// A picture that goes on into the next tile's part along the wall (`joined`): the art ends in a strip of the part's end, a
	// wall's east (a west wall's south) end two pixels wide, which the map hides under the next part, drawn after it; the
	// side's last voxel on each row lands on it and stood as a bar across the picture where the two meet (Final Mod Pack's
	// cinema marquee: a player, GitHub issue #291). It takes the colour of the voxel beside it, as the liquid screens' ends
	// do (see liquidScreenFace).
	for (int z = 0; decal.joined && z < 24; ++z)
	{
		int spriteX, spriteY, panelX, panelY;
		if (z >= end[15] || z >= end[14] || shown[z][14] < 0 || !painted(z, 15, spriteX, spriteY, panelX, panelY)) continue;
		if (const Uint8 beside = voxelAt(z, 14, shown[z][14])) voxelAt(z, 15, shown[z][15]) = beside;
	}
}

/**
 * A part's decal by the mod's table (see paintDecal), by its data set, record and the game; null: none. Kept per part.
 * @param known The parts' decals found so far.
 * @param game The game, for the mod's rules.
 * @param mapData The part.
 * @return Its decal, or null.
 */
static const RuleFirstPerson::Decal *decalFor(std::unordered_map<const MapData*, const void*> &known, Game *game, const MapData *mapData)
{
	const auto found = known.find(mapData);
	if (found != known.end()) return static_cast<const RuleFirstPerson::Decal*>(found->second);
	const RuleFirstPerson::Decal *decal = nullptr;
	if (MapDataSet *dataSet = mapData ? mapData->getDataset() : nullptr)
	{
		for (size_t record = 0; record < dataSet->getSize(); ++record)
			if (dataSet->getObject(record) == mapData)
			{
				decal = game->getMod()->getFirstPerson().getDecal(dataSet->getName(), (int)record, Options::getActiveMaster());
				break;
			}
	}
	known[mapData] = decal;
	return decal;
}

/**
 * Works out the colours of the sides the isometric art never shows. The art looks at the map
 * from above and from the south-east, so it shows only tops and the faces looking east and
 * south. Seen in 3D, an underside, a plate's ceiling, and the faces looking west and north
 * would otherwise show whatever colour the projection happened to put through them. Fills in
 * model.plan (each column as seen from above), model.ceiling (a thin plate's underside),
 * model.east and model.south (each row as seen from the east or the south).
 * @param model The model, with its voxels already coloured.
 * @param sprite The sprite it was coloured from, for its palette.
 */
void colorHiddenSides(FirstPersonView::VoxelModel &model, const Surface *sprite)
{
	// The underside (a ceiling seen from below, the bottom of a table) shows the pattern seen
	// from above, column by column: the colour of the highest solid voxel in each column. Its
	// own voxels would show the top's shading smeared down the projection in diagonal bands.
	for (int y = 0; y < 16; ++y)
		for (int x = 0; x < 16; ++x)
			for (int z = 23; z >= 0; --z)
			{
				if (model.color[z][y][x]) { model.plan[y][x] = model.color[z][y][x]; break; }
			}

	// A plate's underside is a ceiling the art never shows (and its top often runs onto a trim
	// drawn along its edge), so it gets one plain colour: of the colours its top shows, the one
	// nearest their average. A plate is a model with all its voxels in the bottom 4 layers.
	model.ceiling = 0;
	const SDL_Palette *palette = const_cast<Surface*>(sprite)->getSurface()->format->palette;
	if (!model.empty && model.max[2] <= 3 && palette && palette->ncolors >= 256)
	{
		// Sum up the red, green and blue of the top's colours.
		int colorSum[3] = {}, topCount = 0;
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = model.plan[y][x];
				if (!color) continue;
				colorSum[0] += palette->colors[color].r; colorSum[1] += palette->colors[color].g; colorSum[2] += palette->colors[color].b;
				++topCount;
			}
		// Pick the top colour nearest the average (red, green and blue differences added up).
		// dr, dg and db are each channel's difference from the average, times topCount, so
		// the average itself never needs a division.
		int bestDistance = INT_MAX;
		for (int y = 0; y < 16 && topCount; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = model.plan[y][x];
				if (!color) continue;
				const int dr = palette->colors[color].r * topCount - colorSum[0],
					dg = palette->colors[color].g * topCount - colorSum[1],
					db = palette->colors[color].b * topCount - colorSum[2];
				const int distance = (std::abs(dr) + std::abs(dg) + std::abs(db)) / topCount;
				if (distance < bestDistance) { bestDistance = distance; model.ceiling = color; }
			}
	}

	// Likewise the sides the art never shows (facing west or north) show what the same row of
	// voxels looks like from the side it does show (east or south): the colour of the row's
	// easternmost (southernmost) solid voxel. A wall then has its texture on both sides.
	for (int z = 0; z < 24; ++z)
		for (int row = 0; row < 16; ++row)
		{
			// The row running east-west at y = row, seen from the east.
			for (int x = 15; x >= 0; --x)
			{
				if (model.color[z][row][x]) { model.east[z][row] = model.color[z][row][x]; break; }
			}
			// The row running north-south at x = row, seen from the south.
			for (int y = 15; y >= 0; --y)
			{
				if (model.color[z][y][row]) { model.south[z][row] = model.color[z][y][row]; break; }
			}
		}
}

/**
 * Finds the lit part of a model that may be a light source: its brightest shades in the top
 * third of the object (a lamp's bulb sits on top). In the game's palette each group of 16
 * colours runs from bright to dark, so a "bright shade" is one of the first four of its group.
 * Fills in model.glowMinZ (the lowest layer that may shine), model.glow (the centre of the
 * bright voxels, in voxels within the tile), model.glowCount and model.glowColor. Whether the
 * part really is a light source is the MapData's business (see snapshotTile).
 * @param model The model, with its voxels already coloured.
 */
void findGlow(FirstPersonView::VoxelModel &model)
{
	if (model.empty)
	{
		return;
	}
	// Only the top third of the object may shine.
	model.glowMinZ = (Uint8)(model.max[2] - (model.max[2] - model.min[2]) / 3);

	// Add up the centres of the bright voxels there; the first one found gives the glow colour.
	for (int z = model.glowMinZ; z <= model.max[2]; ++z)
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = model.color[z][y][x];
				if (!color || (color & 15) > 3) continue;
				model.glow[0] += x + 0.5f;
				model.glow[1] += y + 0.5f;
				model.glow[2] += z + 0.5f;
				if (!model.glowCount++) model.glowColor = color;
			}

	// Their average is the centre of the glow.
	if (model.glowCount)
	{
		for (float &coordinate : model.glow) coordinate /= model.glowCount;
	}
}

/**
 * Fit the Small Scout's curved skin around its one-tile lift. Its eight game
 * walls are vertical collision planes. In classic ISO they paint one continuous
 * saucer, with most of each plane hidden by the next. Work in coordinates about
 * the lift so adjacent parts meet, but return one cached model per record and
 * frame. Destroying a sector still removes just that sector.
 */
bool buildSmallScout(FirstPersonView::VoxelModel &model, MapDataSet &set, int record, int spriteIndex)
{
	// A mod can replace UFO1. Require the original frame layout before using
	// the offsets below. The lift and the alternate wreckage keep their LOFTs.
	const bool hull = record >= 0 && record < 8;
	const bool leg = record >= 16 && record <= 19;
	if ((!hull && !leg && record != 10) || set.getSize() != 20) return false;
	static constexpr int offsets[][2] = {
		{-1,0}, {0,-1}, {-1,-1}, {-1,1}, {0,1}, {1,1}, {1,0}, {1,-1}
	};
	static constexpr int feet[][2] = { {-1,1}, {1,-1}, {-1,-1}, {1,1} };
	const int *offset = leg ? feet[record - 16] : hull ? offsets[record] : nullptr;
	auto *sheet = set.getSurfaceset();
	if (set.getObject(9)->getSprite(0) != 8 || set.getObject(10)->getSprite(0) != 9
		|| set.getObject(16)->getSprite(0) != 23) return false;
	if (leg && spriteIndex != record + 7) return false;
	if (record == 10 && (spriteIndex < 9 || spriteIndex > 11)) return false;

	// Composite the eight original sprites in map order, including their
	// alternating running lights. This avoids ever sampling a hidden seam.
	Uint8 paint[72][96] = {};
	int rim[96] = {};
	if (hull)
	{
		const int frame = spriteIndex == record ? 0 : 1;
		for (int part : {2,1,7,0,6,3,4,5})
		{
			const auto *data = set.getObject(part);
			if (data->getSprite(0) != part) return false;
			const auto *piece = sheet->getFrame(data->getSprite(frame));
			if (!piece || piece->getWidth() != 32 || piece->getHeight() != 40) return false;
			const int left = 32 + 16 * (offsets[part][0] - offsets[part][1]);
			const int top = 16 + 8 * (offsets[part][0] + offsets[part][1]);
			for (int v = 0; v < 40; ++v)
				for (int u = 0; u < 32; ++u)
					if (Uint8 color = piece->getPixel(u, v)) paint[top + v][left + u] = color;
		}
		for (int col = 0; col < 96; ++col)
		{
			rim[col] = 63;
			while (rim[col] > 45 && !paint[rim[col]][col]) --rim[col];
		}
	}
	// Radii from the 64-pixel-wide silhouette, from the blue rim up to the
	// lid. The last ring closes around all four corners of the square lift.
	static constexpr float radii[] = {
		20,21,22,22.6f,22.6f,22.6f,22.6f,22,21,20,20,19,18,17,16,15,14,13,12.5f,12,11.5f,11.5f,11,10
	};
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const float u = x - 7.5f, v = y - 7.5f;
				Uint8 color;
				if (hull)
				{
					const float dx = std::abs(u + offset[0] * 16), dy = std::abs(v + offset[1] * 16);
					if (dx * dx + dy * dy > radii[z] * radii[z]) continue;
					// Sample the same quadrant as the renderer's two hull mirrors.
					// Anchor the two lowest rings to the animated edge of each column.
					const int col = 48 + (int)(dx - dy);
					const int row = z <= 2 ? rim[col] - z : 48 + ((int)(dx + dy) - 1) / 2 - z;
					color = paint[row][col];
					// Keep the blue and white lamps. Continue the steel gradient
					// wherever the projection would show interior upholstery.
					const bool lamp = z <= 3 && ((color >= 112 && color <= 134) || color == 224);
					if (color < 240 && !lamp)
						color = (Uint8)(245 + (int)(dx - dy) / 6);
				}
				else if (leg)
				{
					// Each piston slopes from the pad to the belly rather than
					// jumping sideways halfway up as the two collision boxes do.
					const float dx = u + offset[0] * z / 5.0f, dy = v + offset[1] * z / 5.0f;
					const float radius = z < 3 ? 3.5f : z < 12 ? 1.35f : 2.25f;
					if (dx * dx + dy * dy > radius * radius) continue;
					color = (Uint8)((z < 3 || z == 12 ? 248 : z < 12 ? 229 : 244) + (int)(std::abs(dx) - std::abs(dy)));
				}
				else
				{
					// The separate roof tile carries the three-frame violet beacon.
					const float r2 = u * u + v * v;
					if (z > 2 || (z == 2 && r2 > 36) || (z == 1 && r2 > 56)) continue;
					color = r2 <= 22 ? (Uint8)(192 + 2 * (spriteIndex - 9) + (int)(r2 / 10)) :
						(Uint8)(245 + (int)(std::abs(u) - std::abs(v)) / 3);
				}
				model.color[z][y][x] = color;
				model.empty = false;
				model.min[0] = std::min<int>(model.min[0], x); model.max[0] = std::max<int>(model.max[0], x);
				model.min[1] = std::min<int>(model.min[1], y); model.max[1] = std::max<int>(model.max[1], y);
				model.min[2] = std::min<int>(model.min[2], z); model.max[2] = std::max<int>(model.max[2], z);
			}
	return true;
}

/**
 * Does a wall the mod lists as a window really look like one? The list goes by data set name
 * and record number, and another mod may use the same data set name for records of its own, so
 * the number could point at a plain wall, whose pixels in the glass colours would then turn
 * see-through. A window is a wall (west or north) that is a door (a glass door), or whose shape
 * is thinner somewhere between its bottom and top layers than at its bottom (an opening, or a
 * pane thinner than the wall).
 * @param mapData The record.
 * @param loftData The game's LOFT templates (16 rows of 16 voxels each).
 * @return True if it may have glass.
 */
bool looksLikeWindow(const MapData *mapData, const std::vector<Uint16> &loftData)
{
	if (mapData->getObjectType() != O_WESTWALL && mapData->getObjectType() != O_NORTHWALL)
	{
		return false;
	}
	if (mapData->isDoor())
	{
		return true;
	}
	// The solid voxels in each of the 12 layers (each LOFT template covers two voxel layers).
	int solid[12] = {};
	int topLayer = -1;
	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t loftStart = mapData->getLoftID(layer) * 16;
		for (int row = 0; row < 16 && loftStart + 16 <= loftData.size(); ++row)
		{
			solid[layer] += std::bitset<16>(loftData[loftStart + row]).count();
		}
		if (solid[layer]) topLayer = layer;
	}
	// Thinner than the bottom somewhere in between.
	for (int layer = 1; layer < topLayer; ++layer)
	{
		if (solid[layer] < solid[0]) return true;
	}
	return false;
}

/**
 * Finds the holes in a part's art: transparent pixels the drawn ones close in all round, which
 * no transparent path joins to the sprite's edge (a glass door's panes, the gaps in a fence, a
 * chain-link mesh's every other pixel). On the map one sees through them what lies behind,
 * though the game's voxels there are solid; the 3D view sees through the voxels behind them too
 * (a player's report: the gas station's glass doors were see-through on the map, opaque in 3D).
 * @param sprite The part's sprite frame.
 * @param holes Gets one entry per pixel, row by row: 1 for a hole.
 * @return True if the art has any hole.
 */
bool findArtHoles(const Surface *sprite, std::vector<char> &holes)
{
	// Every transparent pixel reachable from the edge without crossing a drawn one is outside;
	// the transparent ones left are holes.
	const int width = sprite->getWidth(), height = sprite->getHeight();
	std::vector<char> outside(width * height, 0);
	std::vector<int> toVisit;
	for (int x = 0; x < width; ++x) { toVisit.push_back(x); toVisit.push_back((height - 1) * width + x); }
	for (int y = 0; y < height; ++y) { toVisit.push_back(y * width); toVisit.push_back(y * width + width - 1); }
	while (!toVisit.empty())
	{
		const int pixel = toVisit.back();
		toVisit.pop_back();
		const int x = pixel % width, y = pixel / width;
		if (outside[pixel] || sprite->getPixel(x, y)) continue;
		outside[pixel] = 1;
		if (x > 0) toVisit.push_back(pixel - 1);
		if (x < width - 1) toVisit.push_back(pixel + 1);
		if (y > 0) toVisit.push_back(pixel - width);
		if (y < height - 1) toVisit.push_back(pixel + width);
	}
	holes.assign(width * height, 0);
	bool found = false;
	for (int pixel = 0; pixel < width * height; ++pixel)
	{
		if (!outside[pixel] && !sprite->getPixel(pixel % width, pixel / width))
		{
			holes[pixel] = 1;
			found = true;
		}
	}
	return found;
}

/**
 * A wall's shape (the game's voxels) seen across it, on its plane: for each cell along the wall
 * by its height (16 by 24), whether any of its rows across has a voxel there; the rows across
 * with voxels at all (x for a west wall, y for a north wall); and how high it reaches.
 */
struct WallPlane
{
	bool covered[Position::TileZ][Position::TileXY]; // [z][along]
	Uint16 rows = 0;      // bit per row across with a voxel
	int coveredCells = 0; // how many cells are covered
	int top = -1;         // the highest height with a covered cell; -1 none
	/// The share of the plane covered, 0..1.
	float cover() const { return coveredCells / (float)(Position::TileZ * Position::TileXY); }
	/// How many rows across it fills (its thickness).
	int thickness() const { return std::bitset<16>(rows).count(); }
};

/**
 * A wall's plane (see WallPlane), from the LOFT templates of its layers.
 * @param mapData The wall's record.
 * @param loftData The LOFT templates.
 * @return Its plane.
 */
WallPlane wallPlane(const MapData *mapData, const std::vector<Uint16> &loftData)
{
	const bool westWall = mapData->getObjectType() == O_WESTWALL;
	WallPlane plane;
	for (int z = 0; z < Position::TileZ; ++z)
	{
		const size_t loftStart = mapData->getLoftID(z / 2) * 16;
		for (int along = 0; along < Position::TileXY; ++along)
		{
			bool any = false;
			for (int across = 0; across < Position::TileXY && loftStart + 16 <= loftData.size(); ++across)
			{
				const int x = westWall ? across : along, y = westWall ? along : across;
				if ((loftData[loftStart + y] >> (15 - x)) & 1)
				{
					any = true;
					plane.rows |= (Uint16)(1 << across);
				}
			}
			plane.covered[z][along] = any;
			if (any)
			{
				++plane.coveredCells;
				plane.top = z;
			}
		}
	}
	return plane;
}

/**
 * Behind the art's holes, how much of a wall's plane its shape covers: of the plane's cells whose
 * place in the art (in any of the wall's rows across, as buildModel lays voxels on the art) is a
 * hole, how many are covered (the game's own glass there: sight passes, shots stop) and how many
 * open (an opening: shots pass, as a barn's window).
 * @param mapData The wall's record.
 * @param sprite Its sprite frame.
 * @param holes Its art's holes (see findArtHoles).
 * @param plane Its plane (see wallPlane).
 * @param covered Gets the covered cells behind the holes.
 * @param open Gets the open ones.
 */
void shapeBehindHoles(const MapData *mapData, const Surface *sprite, const std::vector<char> &holes, const WallPlane &plane, int &covered, int &open)
{
	const bool westWall = mapData->getObjectType() == O_WESTWALL;
	const int width = sprite->getWidth(), height = sprite->getHeight(), yOffset = mapData->getYOffset();
	covered = open = 0;
	for (int z = 0; z < Position::TileZ; ++z)
	{
		for (int along = 0; along < Position::TileXY; ++along)
		{
			bool behindHole = false;
			for (int across = 0; across < Position::TileXY && !behindHole; ++across)
			{
				if (!((plane.rows >> across) & 1)) continue;
				const int x = westWall ? across : along, y = westWall ? along : across;
				const int spriteX = std::clamp(16 + x - y, 0, width - 1);
				const int spriteY = 24 + (x + y) / 2 - z + yOffset;
				behindHole = spriteY >= 0 && spriteY < height && holes[spriteY * width + spriteX];
			}
			if (behindHole) ++(plane.covered[z][along] ? covered : open);
		}
	}
}

/**
 * The glass of a pane with holes in its art, as the game's voxels behind it show it: in each
 * column of the art, from the top to the bottom of the window's holes there (the patches of at
 * least GlassSmallPaneMin pixels; a frame's tiny gaps don't count), the holes and what's drawn
 * among them (a glass panel's glints and streaks, a crossbar), not the art above or below them
 * (a shop's wall round its small window, which a pane taken as all inside the art's edge made
 * glass: the owner, "in iso there are windows and in 3d the whole wall is seethrough?").
 * @param sprite Its sprite frame.
 * @param holes Its art's holes (see findArtHoles).
 * @param glass Gets one entry per pixel, row by row: 1 for glass.
 */
void paneHoleSpans(const Surface *sprite, const std::vector<char> &holes, std::vector<char> &glass)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	glass.assign(width * height, 0);
	if (holes.empty())
	{
		return;
	}
	// The window's holes: the patches big enough, joined together.
	std::vector<char> windowHole(width * height, 0), seen(width * height, 0);
	for (int start = 0; start < width * height; ++start)
	{
		if (!holes[start] || seen[start]) continue;
		std::vector<int> patch = { start }, toVisit = { start };
		seen[start] = 1;
		while (!toVisit.empty())
		{
			const int pixel = toVisit.back();
			toVisit.pop_back();
			const int x = pixel % width, y = pixel / width;
			const int neighbours[4] = { x > 0 ? pixel - 1 : -1, x < width - 1 ? pixel + 1 : -1, y > 0 ? pixel - width : -1, y < height - 1 ? pixel + width : -1 };
			for (int next : neighbours)
			{
				if (next >= 0 && holes[next] && !seen[next])
				{
					seen[next] = 1;
					toVisit.push_back(next);
					patch.push_back(next);
				}
			}
		}
		if ((int)patch.size() >= GlassSmallPaneMin)
		{
			for (int pixel : patch) windowHole[pixel] = 1;
		}
	}
	// Each column: from its top window hole to its bottom one, the art (hole or drawn) is glass.
	for (int x = 0; x < width; ++x)
	{
		int top = -1, bottom = -1;
		for (int y = 0; y < height; ++y)
		{
			if (!windowHole[y * width + x]) continue;
			if (top < 0) top = y;
			bottom = y;
		}
		for (int y = top; top >= 0 && y <= bottom; ++y)
		{
			if (holes[y * width + x] || sprite->getPixel(x, y)) glass[y * width + x] = 1;
		}
	}
}

/**
 * Is most of a sprite's art pale bluish glass (see GlassPaintedPaleMin): its drawn pixels' colours
 * light in every channel, no warmer than a touch, and nearly grey or lilac?
 * @param sprite The sprite (palette colours, 0 transparent).
 * @param palette The battlescape's palette.
 * @return True if it is.
 */
bool paintedGlass(const Surface *sprite, const SDL_Color *palette)
{
	if (!palette)
	{
		return false;
	}
	int drawn = 0, pale = 0;
	for (int y = 0; y < sprite->getHeight(); ++y)
	{
		for (int x = 0; x < sprite->getWidth(); ++x)
		{
			const Uint8 color = sprite->getPixel(x, y);
			if (!color) continue;
			++drawn;
			const SDL_Color &rgb = palette[color];
			const int lowest = std::min({ (int)rgb.r, (int)rgb.g, (int)rgb.b }), highest = std::max({ (int)rgb.r, (int)rgb.g, (int)rgb.b });
			if (lowest >= GlassPaleMinChannel && rgb.b + GlassPaleBlueSlack >= rgb.r && highest - lowest <= GlassPaleSpread) ++pale;
		}
	}
	return drawn > 0 && pale >= GlassPaintedPaleMin * drawn;
}

/**
 * Is a wall a pane of glass (a shop's window, a glass wall)? The game lets sight through it (it
 * doesn't block the view, though its voxels stop shots), and its art is a frame round a big
 * see-through area (holes of at least GlassPaneMinPixels joined together; a fence's gaps and a
 * chain-link mesh are smaller), or round a window of small panes (a house's window split by
 * bars: patches of at least GlassSmallPaneMin pixels adding up to GlassPaneMinPixels, with at most
 * GlassMeshPatchesMax smaller ones, a mesh having many more, on a wall whose shape covers at least
 * GlassWallCoverMin of its plane, not a post or a railing; the owner, after GitHub issue #75:
 * "glass by the game's rules"). Its pane is everything inside the frame: the holes and what the
 * art draws among them (glints, streaks, bars), not the frame itself (the drawn pixels next to the
 * transparent ones outside it, or on the sprite's edge). Or its glass is painted (no holes) on a
 * solid shape the game sees through: most of its art pale bluish glass, its shape a whole wall,
 * thin (see GlassPaintedPaleMin; X-Com Files' panels and glass doors, the market's: the map shows
 * the room behind them; not an ice cave's rock). A player, GitHub issue #75: X-Com Files' shop
 * windows were opaque; the owner: "just a smooth see-through pane".
 * Only a window's (the owner: "barn windows in farm are just openings as before without glass", then
 * "railings open"): a big pane's wall covers at least GlassBigPaneCoverMin of its plane (not barbed
 * wire, a blasted breach, an arch); a window's wall reaches GlassWallTopMin up (a deck railing's
 * gaps are no panes); and one hole with no bars across it is glass only where the game's own shape
 * stands across most of it (a kiosk's glass, a glass door: sight passes, shots stop), while one the
 * game leaves open is an opening, as the map and 1.09 show it (a barn's window, an alien base's).
 * @param mapData The record.
 * @param sprite Its sprite frame.
 * @param holes Its art's holes (see findArtHoles).
 * @param loftData The LOFT templates (the wall's shape).
 * @param palette The battlescape's palette (for painted glass's colours).
 * @param pane Gets one entry per pixel, row by row: 1 inside the pane.
 * @param painted Set true for painted glass (its whole pane is glass on the game's voxels; a pane
 *        with holes is glass there only behind its holes, see buildModel).
 * @return True if it's a pane of glass.
 */
bool paneOfGlass(const MapData *mapData, const Surface *sprite, const std::vector<char> &holes, const std::vector<Uint16> &loftData, const SDL_Color *palette,
	std::vector<char> &pane, bool &painted)
{
	if ((mapData->getObjectType() != O_WESTWALL && mapData->getObjectType() != O_NORTHWALL) || mapData->getBlock(DT_NONE) != 0)
	{
		return false;
	}
	// The patches of holes joined together: the biggest, the small panes' total and how many
	// tiny ones (a mesh's).
	const int width = sprite->getWidth(), height = sprite->getHeight();
	std::vector<char> seen(width * height, 0);
	int biggest = 0, smallPanes = 0, tinyPatches = 0, paneCount = 0;
	for (int start = 0; start < width * height; ++start)
	{
		if (!holes[start] || seen[start]) continue;
		int size = 0;
		std::vector<int> toVisit = { start };
		seen[start] = 1;
		while (!toVisit.empty())
		{
			const int pixel = toVisit.back();
			toVisit.pop_back();
			++size;
			const int x = pixel % width, y = pixel / width;
			const int neighbours[4] = { x > 0 ? pixel - 1 : -1, x < width - 1 ? pixel + 1 : -1, y > 0 ? pixel - width : -1, y < height - 1 ? pixel + width : -1 };
			for (int next : neighbours)
			{
				if (next >= 0 && holes[next] && !seen[next])
				{
					seen[next] = 1;
					toVisit.push_back(next);
				}
			}
		}
		biggest = std::max(biggest, size);
		if (size >= GlassSmallPaneMin)
		{
			smallPanes += size;
			++paneCount;
		}
		else
		{
			++tinyPatches;
		}
	}
	const WallPlane plane = wallPlane(mapData, loftData);
	const bool bigPane = biggest >= GlassPaneMinPixels && plane.cover() >= GlassBigPaneCoverMin;
	const bool smallPaned = smallPanes >= GlassPaneMinPixels && tinyPatches <= GlassMeshPatchesMax && plane.cover() >= GlassWallCoverMin;
	painted = !bigPane && !smallPaned && biggest < GlassSmallPaneMin && plane.thickness() <= GlassThinRowsMax && paintedGlass(sprite, palette)
		&& plane.cover() >= GlassPaintedCoverMin;
	if (!bigPane && !smallPaned && !painted)
	{
		return false;
	}
	if (!painted)
	{
		// A railing's gaps: its wall stops short of the top, where a window has wall above it.
		if (plane.top < GlassWallTopMin)
		{
			return false;
		}
		// One hole the game leaves open: an opening.
		int covered = 0, open = 0;
		if (paneCount <= 1)
		{
			shapeBehindHoles(mapData, sprite, holes, plane, covered, open);
			if (covered < open)
			{
				return false;
			}
		}
	}
	// The pane: the holes, and the drawn pixels with no transparent pixel outside the frame next
	// to them (nor on the sprite's edge).
	pane.assign(width * height, 0);
	auto outsideAt = [&](int x, int y) { return x < 0 || y < 0 || x >= width || y >= height || (!sprite->getPixel(x, y) && !holes[y * width + x]); };
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const int pixel = y * width + x;
			if (holes[pixel])
			{
				pane[pixel] = 1;
			}
			else if (sprite->getPixel(x, y) && !outsideAt(x - 1, y) && !outsideAt(x + 1, y) && !outsideAt(x, y - 1) && !outsideAt(x, y + 1))
			{
				pane[pixel] = 1;
			}
		}
	}
	return true;
}

/**
 * Does the game give a record no voxels at all (every layer's LOFT template empty)? Shots and
 * sight pass through it, whatever the map draws.
 * @param mapData The record.
 * @param loftData The game's LOFT templates (16 rows of 16 voxels each).
 * @return True if it has no solid voxel.
 */
bool hasNoVoxels(const MapData *mapData, const std::vector<Uint16> &loftData)
{
	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t loftStart = mapData->getLoftID(layer) * 16;
		for (int row = 0; row < 16 && loftStart + 16 <= loftData.size(); ++row)
		{
			if (loftData[loftStart + row]) return false;
		}
	}
	return true;
}

/**
 * The layers of an object's game shape that are a scatter of lone voxels (XPiratez's palm fronds: LOFT template 78, nine
 * single voxels over the tile, so that a shot now and then meets a leaf; repeated over eight layers they stood as nine
 * pillars a voxel thin and two thirds of a tile high, green from the art: "why do trees have floating green blocks?",
 * the owner). Such a layer is no body to draw: its look is made from the art instead (see buildModel). A layer counts
 * when ScatterLeastPins voxels or more are filled and at least ScatterLoneShare of them touch no other (none of their
 * eight neighbours in the layer filled): a lamp's single post isn't a scatter. Only runs of ScatterLeastLayers such
 * layers one over another count.
 * @param mapData The record.
 * @param loftData The game's LOFT templates.
 * @return One bit per layer (layer 0 the lowest) that is a scatter in such a run; 0 if none.
 */
Uint16 scatteredLayers(const MapData *mapData, const std::vector<Uint16> &loftData)
{
	if (mapData->getObjectType() != O_OBJECT)
	{
		return 0;
	}
	Uint16 layers = 0;
	int count = 0;
	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t loftStart = mapData->getLoftID(layer) * 16;
		if (!mapData->getLoftID(layer) || loftStart + 16 > loftData.size()) continue;
		auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < 16 && y < 16 && (loftData[loftStart + y] & (1 << (15 - x))); };
		int voxels = 0, lone = 0;
		for (int y = 0; y < 16; ++y)
		{
			for (int x = 0; x < 16; ++x)
			{
				if (!filled(x, y)) continue;
				++voxels;
				bool touches = false;
				for (int dy = -1; dy <= 1 && !touches; ++dy)
					for (int dx = -1; dx <= 1 && !touches; ++dx) touches = (dx || dy) && filled(x + dx, y + dy);
				if (!touches) ++lone;
			}
		}
		if (voxels >= ScatterLeastPins && lone >= voxels * ScatterLoneShare)
		{
			layers |= (Uint16)(1 << layer);
		}
	}
	// (only runs of ScatterLeastLayers such layers one over another: a car or a tower that has the scatter on every other
	// layer between solid ones, for shots to pass between them, keeps the game's shape)
	Uint16 runs = 0;
	for (int layer = 0; layer < 12; )
	{
		int end = layer;
		while (end < 12 && ((layers >> end) & 1)) ++end;
		if (end - layer >= ScatterLeastLayers)
		{
			for (int each = layer; each < end; ++each) runs |= (Uint16)(1 << each);
			count += end - layer;
		}
		layer = end > layer ? end : layer + 1;
	}
	return count ? runs : 0;
}

/**
 * Keeps a window's glass inside its panes. The art draws a wall's top edge, the sill and lintel
 * of a window and the ends of a wall in the same light colours as the glass, and seen through,
 * those would let the sky show through a wall in single pixels (looking down from a roof, say).
 * So a glass voxel stays glass only if the voxels above and below it are solid (not the top of
 * the wall, nor next to the window's opening) and it isn't at either end of the wall.
 * @param model The window's model, with its voxels and glass already filled in.
 * @param part The wall it is: O_WESTWALL (it runs north-south, along y) or O_NORTHWALL (along x).
 */
void keepGlassInPanes(FirstPersonView::VoxelModel &model, TilePart part)
{
	for (int z = 0; z < 24; ++z)
	{
		for (int y = 0; y < 16; ++y)
		{
			if (!model.glass[z][y]) continue;
			for (int x = 0; x < 16; ++x)
			{
				if (!(model.glass[z][y] & (1 << x))) continue;
				// Air above (the wall's top, or the opening over a sill) or below (the opening
				// under a lintel); below the bottom layer counts as solid ground.
				const bool airAbove = z == 23 || !model.color[z + 1][y][x];
				const bool airBelow = z > 0 && !model.color[z - 1][y][x];
				// An end of the wall: its first or last voxel along its length.
				const int along = part == O_WESTWALL ? y : x;
				if (airAbove || airBelow || along == 0 || along == 15)
				{
					model.glass[z][y] &= (Uint16)~(1 << x);
				}
			}
		}
	}
}

/**
 * Is a part's art a cage (a player: the bars round Cydonia's pyramid lifts should stand "on all
 * sides of tile, like a cage")? Bars standing on the floor's two back edges, as the isometric
 * art draws a fence round a tile (the front ones would hide what stands inside): an object whose
 * every drawn column ends at the back edges' line (within CageEdgeRows rows below it, none
 * above), at least CageMinColumns columns on each half of the sprite (the west edge's and the
 * north edge's).
 * @param sprite The part's sprite frame.
 * @param partType Which part of a tile it is (only an object can be one).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @return True for a cage.
 */
bool cageArt(const Surface *sprite, int partType, int yOffset)
{
	if (partType != O_OBJECT || !sprite)
	{
		return false;
	}
	const int width = sprite->getWidth(), height = sprite->getHeight();
	int westColumns = 0, northColumns = 0;
	for (int spriteX = 0; spriteX < width; ++spriteX)
	{
		// The column's lowest drawn pixel, against where the back edges' floor line runs there.
		int bottom = -1;
		for (int spriteY = height - 1; spriteY >= 0 && bottom < 0; --spriteY)
		{
			if (sprite->getPixel(spriteX, spriteY)) bottom = spriteY;
		}
		if (bottom < 0)
		{
			continue;
		}
		const double backEdgeRow = 24 + std::abs(spriteX - 16) / 2.0 + yOffset;
		if (bottom < backEdgeRow - 0.5 || bottom > backEdgeRow + CageEdgeRows)
		{
			return false; // (something that doesn't stand on the back edges)
		}
		if (spriteX < 16) ++westColumns;
		else if (spriteX > 16) ++northColumns;
	}
	return westColumns >= CageMinColumns && northColumns >= CageMinColumns;
}

/**
 * Builds the ghost of a part the map draws but gives no voxels at all (setting "Parts without
 * shape"): a ladder, a lift's pad, a wall of laser beams, a lift's cage of bars. Its art, voxel
 * for voxel, on one plane of the tile (a cage on four), so that it shows where it stands:
 * - a west or north wall on the tile's west or north edge, where the art draws walls;
 * - a floor or an object whose art keeps low, inside the floor's diamond (a lift's pad), flat on
 *   the floor;
 * - one whose art rises above it (a ladder, drawn upright), upright, on the plane across the
 *   tile (running north-south or east-west) that shows the most of the art; ties go to the plane
 *   nearer the tile's middle, then to the north-south one;
 * - a cage (see cageArt): on the tile's west and north edges, where the art draws its bars, and
 *   the same again on the east and south edges, all round.
 * Each voxel takes the colour of the pixel it lands on (the projection buildModel uses), and
 * there's no voxel where that pixel is transparent, so a ladder keeps the gaps between its
 * rungs. On one plane no two voxels land on the same pixel. The model comes out ghostly: rays
 * see through it on some pixels, more of them the further away it is (see traceTile), and
 * nothing else takes it for solid.
 * @param model The empty model to build it in.
 * @param sprite The part's sprite frame.
 * @param partType Which part of a tile it is (O_FLOOR, O_WESTWALL, O_NORTHWALL, O_OBJECT).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
/**
 * Tells whether art lies on the floor as buildGhost reads it: no more than a quarter of its drawn
 * pixels well above the floor's diamond (more than two rows above its top corner).
 * @param sprite The part's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @return True if it lies flat (and something of it is drawn).
 */
bool artLiesFlat(const Surface *sprite, int yOffset)
{
	int drawn = 0, rising = 0;
	for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
	{
		for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX)
		{
			if (!sprite->getPixel(spriteX, spriteY)) continue;
			++drawn;
			if (spriteY < 22 + yOffset) ++rising;
		}
	}
	return drawn && rising * 4 <= drawn;
}

/**
 * Tells whether an object without voxels is a body the art draws and the game lets no one walk
 * through (a console, a rack of machines: the owner on GitHub issue #150, "make an object from the
 * art"): not walkable, no lift, no door, and its art big, at least ArtBodyMinPixels drawn.
 * @param mapData The object's record.
 * @param sprite Its sprite frame.
 * @return True if it is built as a body from its art (see buildArtBody).
 */
bool artBody(const MapData *mapData, const Surface *sprite)
{
	if (mapData->getObjectType() != O_OBJECT || mapData->isGravLift() || mapData->isDoor() || mapData->isUFODoor()
		|| mapData->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST)
	{
		return false;
	}
	int drawn = 0;
	for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
		for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX) drawn += sprite->getPixel(spriteX, spriteY) != 0;
	return drawn >= ArtBodyMinPixels;
}

/**
 * Builds an object without voxels as a body from its art (see artBody): every voxel of the tile
 * whose pixel the art draws (the projection buildModel uses), up to the height the art reaches (its
 * topmost drawn row, taken as the top's far corner, as a box's is), in that pixel's colour. From
 * where the map looks its outline and picture are the art's exactly; from elsewhere it is the
 * biggest body that looks so. A ghost the view draws solid (VoxelModel::solidGhost): the game's
 * shots and sight go through it, as the game gives it no voxels.
 * @param model The empty model to build it in.
 * @param sprite The object's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void buildArtBody(FirstPersonView::VoxelModel &model, const Surface *sprite, int yOffset)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	int topRow = -1;
	for (int spriteY = 0; spriteY < height && topRow < 0; ++spriteY)
		for (int spriteX = 0; spriteX < width && topRow < 0; ++spriteX)
			if (sprite->getPixel(spriteX, spriteY)) topRow = spriteY;
	if (topRow < 0)
	{
		return;
	}
	const int top = std::clamp(24 + yOffset - topRow, 0, Position::TileZ - 1);
	for (int z = 0; z <= top; ++z)
	{
		for (int y = 0; y < Position::TileXY; ++y)
		{
			for (int x = 0; x < Position::TileXY; ++x)
			{
				const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
				const Uint8 color = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
				if (!color) continue;
				model.color[z][y][x] = color;
				model.empty = false;
				const int voxel[3] = { x, y, z };
				for (int axis = 0; axis < 3; ++axis)
				{
					model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
					model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
				}
			}
		}
	}
	model.ghostly = model.solidGhost = !model.empty;
}

void buildGhost(FirstPersonView::VoxelModel &model, const Surface *sprite, int partType, int yOffset)
{
	// The colour of a voxel's pixel; 0 (transparent) outside the sprite.
	const int width = sprite->getWidth(), height = sprite->getHeight();
	auto pixelOf = [&](int x, int y, int z) -> Uint8
	{
		const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
		return spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
	};

	// The art's drawn pixels, and how many of them are well above the floor's diamond (more than
	// two rows above its top corner, where nothing lying on the floor can show).
	int drawn = 0, rising = 0;
	for (int spriteY = 0; spriteY < height; ++spriteY)
	{
		for (int spriteX = 0; spriteX < width; ++spriteX)
		{
			if (!sprite->getPixel(spriteX, spriteY)) continue;
			++drawn;
			if (spriteY < 22 + yOffset) ++rising;
		}
	}
	if (!drawn)
	{
		return;
	}

	// A plane across the tile: axis 0 is x = offset (it runs north-south, along y), axis 1 is
	// y = offset (east-west, along x); -1 for flat on the floor.
	int axis = -1, offset = 0;
	auto planeVoxel = [](int planeAxis, int planeOffset, int along, int &x, int &y)
	{
		x = planeAxis == 0 ? planeOffset : along;
		y = planeAxis == 0 ? along : planeOffset;
	};
	if (partType == O_WESTWALL || partType == O_NORTHWALL)
	{
		axis = partType == O_WESTWALL ? 0 : 1;
	}
	else if (rising * 4 > drawn)
	{
		// Upright (more than a quarter of the art above the floor): the plane whose voxels land
		// on the most drawn pixels.
		int bestCount = -1;
		double bestFromMiddle = 0.0;
		for (int planeAxis = 0; planeAxis < 2; ++planeAxis)
		{
			for (int planeOffset = 0; planeOffset < 16; ++planeOffset)
			{
				int count = 0;
				for (int along = 0; along < 16; ++along)
				{
					for (int z = 0; z < 24; ++z)
					{
						int x, y;
						planeVoxel(planeAxis, planeOffset, along, x, y);
						if (pixelOf(x, y, z)) ++count;
					}
				}
				const double fromMiddle = std::abs(planeOffset - 7.5);
				if (count > bestCount || (count == bestCount && fromMiddle < bestFromMiddle))
				{
					bestCount = count;
					bestFromMiddle = fromMiddle;
					axis = planeAxis;
					offset = planeOffset;
				}
			}
		}
	}

	// An object's upright picture on the tile's west or north edge (a poster on the wall there) stands
	// GhostWallClearance voxels into the tile: on the edge itself it is inside the wall's own voxels,
	// and showed only once the wall was shot away (a player, GitHub issue #138). Its picture stays
	// the one the edge's plane has.
	const int shown = partType == O_OBJECT && axis >= 0 && offset < GhostWallClearance ? GhostWallClearance : offset;

	// The voxels: each where its pixel is drawn, with that pixel's colour.
	auto place = [&](int x, int y, int z)
	{
		const Uint8 color = pixelOf(x, y, z);
		if (!color) return;
		if (shown != offset) (axis == 0 ? x : y) = shown;
		model.color[z][y][x] = color;
		model.empty = false;
		const int voxel[3] = { x, y, z };
		for (int boxAxis = 0; boxAxis < 3; ++boxAxis)
		{
			model.min[boxAxis] = std::min<int>(model.min[boxAxis], voxel[boxAxis]);
			model.max[boxAxis] = std::max<int>(model.max[boxAxis], voxel[boxAxis]);
		}
	};
	if (cageArt(sprite, partType, yOffset))
	{
		// A cage: the west edge's bars (x = 0) again on the east edge, the north edge's (y = 0)
		// on the south edge.
		for (int along = 0; along < 16; ++along)
		{
			for (int z = 0; z < 24; ++z)
			{
				place(0, along, z);
				place(along, 0, z);
				const Uint8 west = pixelOf(0, along, z), north = pixelOf(along, 0, z);
				if (west) { model.color[z][along][15] = west; model.max[0] = 15; model.max[1] = std::max<int>(model.max[1], along); model.min[1] = std::min<int>(model.min[1], along); }
				if (north) { model.color[z][15][along] = north; model.max[1] = 15; model.max[0] = std::max<int>(model.max[0], along); model.min[0] = std::min<int>(model.min[0], along); }
			}
		}
	}
	else if (axis < 0)
	{
		// (Flat on the floor. A floor's diamond is drawn a pixel row lower than a voxel's pixel is read: a whole
		// diamond leaves the tile's north row of voxels, and every other voxel of its west edge, without a pixel.
		// Those take the pixel below theirs, so floor meets floor: a sea of such tiles had a dark line along every
		// tile's edge, what is under it showing through (a player, GitHub issue #194: "Water tiles don't completely
		// span across ... should cleanly tile, with 0 gaps in between").)
		for (int y = 0; y < 16; ++y)
		{
			for (int x = 0; x < 16; ++x)
			{
				if (pixelOf(x, y, 0)) { place(x, y, 0); continue; }
				const int spriteX = 16 + x - y, spriteY = 25 + (x + y) / 2 + yOffset;
				const Uint8 below = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
				if (!below) continue;
				model.color[0][y][x] = below;
				model.empty = false;
				model.min[0] = std::min<int>(model.min[0], x); model.max[0] = std::max<int>(model.max[0], x);
				model.min[1] = std::min<int>(model.min[1], y); model.max[1] = std::max<int>(model.max[1], y);
				model.min[2] = std::min<int>(model.min[2], 0); model.max[2] = std::max<int>(model.max[2], 0);
			}
		}
	}
	else
	{
		for (int along = 0; along < 16; ++along)
		{
			for (int z = 0; z < 24; ++z)
			{
				int x, y;
				planeVoxel(axis, offset, along, x, y);
				place(x, y, z);
			}
		}
	}
	model.ghostly = !model.empty;
}

/**
 * Builds a part the game gives no voxels from the shape the mod gives it (`firstPerson: shapes:`,
 * RuleFirstPerson::Shape; a player's report: the shops' metal racks can't be walked into, yet
 * they had no voxels to show in 3D): the voxels of its boxes, each coloured by the pixel it
 * lands on (the projection buildModel uses), and none where that pixel is transparent, so the
 * art's own outline trims the boxes (the legs stay legs, the gap under a shelf stays open, a box
 * drawn a little too big loses what the art doesn't show). The model comes out ghostly, as
 * buildGhost's: the game's shots and sight pass through the part.
 * @param model The empty model to build it in.
 * @param sprite The part's sprite frame.
 * @param shape Its boxes.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void buildShape(FirstPersonView::VoxelModel &model, const Surface *sprite, const RuleFirstPerson::Shape &shape, int yOffset)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	for (const auto &box : shape.boxes)
	{
		for (int z = box[2]; z <= box[5]; ++z)
		{
			for (int y = box[1]; y <= box[4]; ++y)
			{
				for (int x = box[0]; x <= box[3]; ++x)
				{
					// The pixel the voxel lands on (see buildModel); none outside the sprite.
					const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
					const Uint8 color = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
					if (!color) continue;
					model.color[z][y][x] = color;
					model.empty = false;
					const int voxel[3] = { x, y, z };
					for (int axis = 0; axis < 3; ++axis)
					{
						model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
						model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
					}
				}
			}
		}
	}
	model.ghostly = !model.empty;
}

/**
 * Does a part without a shape stand low on its own tile (setting "Parts without shape" at Lifts,
 * asked for objects only: a floor without voxels is drawn as it was,
 * a player's reports, GitHub issues #56 and #52: X-Com Files' and XPiratez's crops, X-Com Files'
 * broken glass had no 3D shape and showed as nothing)? Its drawn pixels inside the floor's
 * diamond (as buildModel projects it: 32 pixels wide, 16 high, its top corner at pixel (16, 24))
 * swept up by LowArtMaxHeight pixels (a voxel a pixel up), all but LowArtOutside of them: a
 * crop, a heap, a scatter of glass; not a wall, a lamp post or anything reaching up or beyond.
 * @param sprite The part's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @param rises Set to whether some of it rises above the floor's own diamond (a crop, a heap);
 *   art lying wholly inside it may be paint on the floor (TFTD's Triton has such a patch by its
 *   nose), which buildRelief lays on the floor instead of standing it up.
 * @return True for low art (and some drawn at all).
 */
bool lowArt(const Surface *sprite, int yOffset, bool &rises)
{
	// Is a pixel inside the floor's diamond lifted by some pixels? On each of the diamond's 16 rows
	// its half width grows by two pixels a row down to its widest row, then shrinks again.
	auto inLiftedDiamond = [&](int spriteX, int spriteY, int lift)
	{
		const int row = spriteY + lift - 24 - yOffset;
		const int halfWidth = row < 0 || row > 15 ? -1 : row < 8 ? (row + 1) * 2 : (16 - row) * 2;
		return halfWidth > 0 && spriteX >= 16 - halfWidth && spriteX < 16 + halfWidth;
	};

	int inside = 0, outside = 0, rising = 0;
	for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
	{
		for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX)
		{
			if (!sprite->getPixel(spriteX, spriteY)) continue;
			bool low = false;
			for (int lift = 0; lift <= LowArtMaxHeight && !low; ++lift)
			{
				low = inLiftedDiamond(spriteX, spriteY, lift);
			}
			(low ? inside : outside) += 1;
			if (low && !inLiftedDiamond(spriteX, spriteY, 0)) ++rising;
		}
	}
	rises = rising > 0;
	return inside > 0 && outside <= (inside + outside) * LowArtOutside;
}

/**
 * Builds the ghost of low art (see lowArt: a crop, a heap, a scatter of glass) standing up as the
 * map draws it (the owner: the isometric map is the reference; laid flat, as buildGhost lays a
 * lift's pad, it sank into the floor under it and showed as nothing). Each column of the sprite
 * crosses the floor's diamond along one line of voxels, front to back (buildModel's projection).
 * Read from the bottom up: where a drawn pixel meets the diamond, the run of drawn pixels above it
 * (at most LowArtMaxHeight + 1) stands there as a column of voxels, each the colour of its pixel;
 * drawn pixels above that run, where they meet the diamond again, stand further back. From the
 * map's side it looks as the map draws it; from elsewhere, as thin cards. Art lying flat inside
 * the floor's diamond (paint on the floor, shards of glass) is laid on the floor instead: one
 * layer of voxels on top of a floor's slab (LowArtFlatLayer), each the colour of the pixel the
 * floor shows there. A ghost that the view draws solid, as the map does
 * (VoxelModel::solidGhost), not seen through on some pixels: in the game nothing stops at it,
 * but a field of crops is no lift pad to watch through.
 * @param model The empty model to build it in.
 * @param sprite The part's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @param rises Whether the art rises above the floor's diamond (see lowArt).
 * @param leftOut The pixels to leave out, as if transparent (width x height, a row after another:
 *   a block's own, see buildCropBlock); null for none.
 * @param baseZ The height the art stands on, in voxels: 0 for the floor; a block's top for what
 *   stands on it (rising art only).
 */
void buildRelief(FirstPersonView::VoxelModel &model, const Surface *sprite, int yOffset, bool rises, const std::vector<char> *leftOut = nullptr, int baseZ = 0)
{
	// The colour of a pixel; 0 (transparent) outside the sprite or left out.
	const int width = sprite->getWidth(), height = sprite->getHeight();
	auto pixelAt = [&](int spriteX, int spriteY) -> Uint8
	{
		if (spriteX < 0 || spriteY < 0 || spriteX >= width || spriteY >= height) return 0;
		if (leftOut && (*leftOut)[spriteY * width + spriteX]) return 0;
		return sprite->getPixel(spriteX, spriteY);
	};
	// A voxel in the model, its bounds grown round it.
	auto place = [&](int x, int y, int z, Uint8 color)
	{
		model.color[z][y][x] = color;
		model.empty = false;
		const int voxel[3] = { x, y, z };
		for (int boxAxis = 0; boxAxis < 3; ++boxAxis)
		{
			model.min[boxAxis] = std::min<int>(model.min[boxAxis], voxel[boxAxis]);
			model.max[boxAxis] = std::max<int>(model.max[boxAxis], voxel[boxAxis]);
		}
	};

	if (!rises)
	{
		// Flat: each voxel of the floor's diamond the colour of its pixel, on top of the slab.
		for (int y = 0; y < 16; ++y)
		{
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = pixelAt(16 + x - y, 24 + (x + y) / 2 + yOffset);
				if (color) place(x, y, LowArtFlatLayer, color);
			}
		}
		model.ghostly = model.solidGhost = !model.empty;
		return;
	}

	for (int spriteX = 0; spriteX < width; ++spriteX)
	{
		// The voxels this column crosses: those with x - y = spriteX - 16, one a row, the front
		// one (the highest x + y) lowest.
		const int diagonal = spriteX - 16;
		if (diagonal < -15 || diagonal > 15) continue;
		int claimedTop = INT_MAX; // the highest row a run nearer the front took
		for (int y = std::min(15, 15 - diagonal); y >= std::max(0, -diagonal); --y)
		{
			const int x = y + diagonal;
			const int floorRow = 24 + (x + y) / 2 - baseZ + yOffset;
			if (floorRow >= claimedTop || !pixelAt(spriteX, floorRow)) continue;

			// The run of drawn pixels up from here, a voxel a pixel.
			int run = 0;
			while (run <= LowArtMaxHeight && baseZ + run < Position::TileZ && pixelAt(spriteX, floorRow - run)) ++run;
			for (int z = 0; z < run; ++z)
			{
				place(x, y, baseZ + z, pixelAt(spriteX, floorRow - z));
			}
			claimedTop = floorRow - run + 1;
		}
	}
	model.ghostly = model.solidGhost = !model.empty;
}

/**
 * Tells whether a floor's art is a box of liquid, and how tall: XPiratez's sewers under its bases
 * are a green block about half a level tall (a player: "very intentionally about thigh deep"),
 * though the game gives the record only the floor's thin slab of voxels. The art's outline (its
 * drawn pixels) is compared with that of a tile-wide box of each height from LiquidMinHeight to
 * LiquidMaxHeight: the floor's diamond (where buildModel projects the floor: 32 pixels wide, 16
 * high, its top corner at pixel (16, 24)) swept up by that many pixels.
 * @param sprite The floor's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @return The box's height in voxels, where its outline and the art's share LiquidOutlineMatch
 *   of their pixels together; 0 for none.
 */
int boxHeightOf(const Surface *sprite, int yOffset, int minHeight, int maxHeight, float minMatch);
int liquidHeightOf(const Surface *sprite, int yOffset)
{
	return boxHeightOf(sprite, yOffset, LiquidMinHeight, LiquidMaxHeight, LiquidOutlineMatch);
}

/**
 * The height of the tile-wide box whose outline the art matches (see liquidHeightOf, cropBlockOf):
 * the art's outline (its drawn pixels) against that of a box of each height from minHeight to
 * maxHeight, the floor's diamond swept up by that many pixels.
 * @param sprite The part's sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @param minHeight, maxHeight The heights to try, in voxels.
 * @param minMatch The share of the two outlines' pixels together they must share at least.
 * @return The best matching box's height in voxels; 0 for none matching well enough.
 */
int boxHeightOf(const Surface *sprite, int yOffset, int minHeight, int maxHeight, float minMatch)
{
	// Is a pixel inside the floor's diamond lifted by some pixels? On each of the diamond's 16 rows
	// its half width grows by two pixels a row down to its widest row, then shrinks again.
	auto inLiftedDiamond = [&](int spriteX, int spriteY, int lift)
	{
		const int row = spriteY + lift - 24 - yOffset;
		if (row < 0 || row > 15) return false;
		const int halfWidth = row < 8 ? (row + 1) * 2 : (16 - row) * 2;
		return spriteX >= 16 - halfWidth && spriteX < 16 + halfWidth;
	};
	const int width = sprite->getWidth(), height = sprite->getHeight();
	int bestHeight = 0;
	float bestMatch = 0.0f;
	for (int boxHeight = minHeight; boxHeight <= maxHeight; ++boxHeight)
	{
		// The box's outline: the diamond swept up from the floor to the box's top.
		int both = 0, either = 0;
		for (int spriteY = 0; spriteY < height; ++spriteY)
		{
			for (int spriteX = 0; spriteX < width; ++spriteX)
			{
				bool inBox = false;
				for (int lift = 0; lift <= boxHeight && !inBox; ++lift) inBox = inLiftedDiamond(spriteX, spriteY, lift);
				const bool drawn = sprite->getPixel(spriteX, spriteY) != 0;
				both += inBox && drawn;
				either += inBox || drawn;
			}
		}
		const float match = either ? (float)both / either : 0.0f;
		if (match > bestMatch)
		{
			bestMatch = match;
			bestHeight = boxHeight;
		}
	}
	return bestMatch >= minMatch ? bestHeight : 0;
}

/**
 * Builds the surface of a floor the art draws as a box of liquid (see liquidHeightOf): a ghost
 * (see VoxelModel::ghostly), one layer of voxels across the tile at the box's height, each
 * coloured by the pixel of the box's top it lands on (the projection buildModel uses). Soldiers
 * wading through it show through it on some pixels from their thighs down, as the map draws them
 * sunk in it; the game's shots and sight pass through it, as the game gives it no voxels. With
 * the setting "Parts without shape" off, as no ghost shows, there is none (the model stays empty).
 * @param model The empty model to build it in.
 * @param sprite The floor's sprite frame.
 * @param surfaceHeight The box's height in voxels (VoxelModel::liquidHeight).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void buildLiquid(FirstPersonView::VoxelModel &model, const Surface *sprite, int surfaceHeight, int yOffset)
{
	if (Options::fpsGhostParts == 0)
	{
		return;
	}
	const int layer = std::min(surfaceHeight, Position::TileZ - 1), width = sprite->getWidth(), height = sprite->getHeight();
	for (int y = 0; y < Position::TileXY; ++y)
	{
		for (int x = 0; x < Position::TileXY; ++x)
		{
			const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - layer + yOffset;
			const Uint8 color = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
			if (!color) continue;
			model.color[layer][y][x] = color;
			model.empty = false;
			const int voxel[3] = { x, y, layer };
			for (int axis = 0; axis < 3; ++axis)
			{
				model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
				model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
			}
		}
	}
	model.ghostly = !model.empty;
	if (!model.empty) colorHiddenSides(model, sprite);
}

/**
 * Tells whether an object's art is a block of crops, and how tall (a player, GitHub issue #56: X-Com
 * Files' wheat fields "have no wheat"): its art a tile-wide block CropBlockMinHeight to
 * CropBlockMaxHeight voxels tall (see boxHeightOf, CropBlockMatch), while its own voxels fill under
 * CropBlockVoxelShare of the block (the wheat: the floor's slab and four thin posts up to half its
 * height), so the 3D view showed thin posts where the map draws a field. Only what one walks through
 * as through a field: walkable, at the floor's own level (not a mound one stands on, as TFTD's
 * islands have; nor a UFO's hull or a colony's wall, drawn as tall blocks no one walks through).
 * None with "Parts without shape" off, and none for a door.
 * @param model The object's model built from its voxels; null for an object without voxels.
 * @param mapData The object's record.
 * @param sprite Its sprite frame.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @return The block's height in voxels; 0 for none.
 */
int cropBlockOf(const FirstPersonView::VoxelModel *model, const MapData *mapData, const Surface *sprite, int yOffset)
{
	if (Options::fpsGhostParts == 0 || mapData->getObjectType() != O_OBJECT || mapData->isDoor() || mapData->isUFODoor() || mapData->getAltMCD() != 0
		|| mapData->getTUCost(MT_WALK) >= Pathfinding::INVALID_MOVE_COST || mapData->getTerrainLevel() != 0)
	{
		return 0;
	}
	const int blockHeight = boxHeightOf(sprite, yOffset, CropBlockMinHeight, CropBlockMaxHeight, CropBlockMatch);
	if (!blockHeight || !model)
	{
		return blockHeight;
	}

	// The object's own voxels inside the block, against the block's.
	const int top = std::min(blockHeight, Position::TileZ - 1);
	int inside = 0;
	for (int z = 0; z <= top; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
				inside += model->color[z][y][x] != 0;
	return inside < Position::TileXY * Position::TileXY * (top + 1) * CropBlockVoxelShare ? blockHeight : 0;
}

/**
 * Builds a block of crops (see cropBlockOf; the owner: a solid block, as the map draws the field): a
 * ghost the view draws solid (VoxelModel::solidGhost), the block's shell (its top layer at the
 * block's height and its four sides down to the floor), each voxel the colour of the pixel it lands
 * on (the projection buildModel uses; where the art has a hole, its commonest colour). In a field
 * the tiles' sides inside it are hidden by their neighbours', so the field shows sides only where
 * it ends; whoever stands in it is hidden below its top, and a soldier kneeling in it sees the
 * crops round him (the shell's inside). What the art draws above the block (the wheat's ears)
 * stands on its top (see buildRelief). The game's shots, sight and walking go through it, as the
 * game gives it no such voxels.
 * @param model The empty model to build it in.
 * @param sprite The object's sprite frame.
 * @param blockHeight The block's height in voxels (VoxelModel::cropBlock).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void buildCropBlock(FirstPersonView::VoxelModel &model, const Surface *sprite, int blockHeight, int yOffset)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	const int top = std::min(blockHeight, Position::TileZ - 1);

	// The art's commonest colour, for its holes.
	int counts[256] = {};
	for (int spriteY = 0; spriteY < height; ++spriteY)
		for (int spriteX = 0; spriteX < width; ++spriteX) ++counts[sprite->getPixel(spriteX, spriteY)];
	counts[0] = 0;
	const Uint8 common = (Uint8)(std::max_element(counts, counts + 256) - counts);

	// The shell: the top layer and the four sides.
	for (int z = 0; z <= top; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (z != top && x != 0 && y != 0 && x != Position::TileXY - 1 && y != Position::TileXY - 1) continue;
				const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
				const Uint8 color = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
				model.color[z][y][x] = color ? color : common;
			}
	model.empty = false;
	model.min[0] = model.min[1] = model.min[2] = 0;
	model.max[0] = model.max[1] = Position::TileXY - 1;
	model.max[2] = top;

	// What the art draws above the block's outline (the floor's diamond swept up to its top): standing
	// on its top.
	std::vector<char> blockPixels(width * height, 0);
	for (int spriteY = 0; spriteY < height; ++spriteY)
		for (int spriteX = 0; spriteX < width; ++spriteX)
			for (int lift = 0; lift <= blockHeight && !blockPixels[spriteY * width + spriteX]; ++lift)
			{
				const int row = spriteY + lift - 24 - yOffset;
				const int halfWidth = row < 0 || row > 15 ? -1 : row < 8 ? (row + 1) * 2 : (16 - row) * 2;
				blockPixels[spriteY * width + spriteX] = halfWidth > 0 && spriteX >= 16 - halfWidth && spriteX < 16 + halfWidth;
			}
	if (top + 1 < Position::TileZ)
	{
		buildRelief(model, sprite, yOffset, true, &blockPixels, top + 1);
	}
	model.ghostly = model.solidGhost = true;
	colorHiddenSides(model, sprite);
}

/**
 * Tells whether a part's art and shape are a mass of foliage (a player, GitHub issue #59: X-Com
 * Files' forest "in iso they look good, in first, they look like cubes of playdoh": its big pines'
 * crowns are solid boxes, three tiles by three and two levels tall, which the map shows only from
 * above and the south-east): its drawn pixels mostly green (FoliageGreenShare, a pixel greener than
 * it is red or blue), and its voxels filling a good part of the tile (FoliageBulkShare). Whether it
 * is drawn leafy is the tile's to say (see leafyModel: only on a tile without a floor, a crown, not
 * a green wall of an alien base standing on one).
 * @param model The part's model, built from its voxels.
 * @param sprite Its sprite frame.
 * @param palette The palette its colours are in.
 * @return True for foliage.
 */
bool foliageArt(const FirstPersonView::VoxelModel &model, const Surface *sprite, const SDL_Color *palette)
{
	if (model.empty)
	{
		return false;
	}
	int drawn = 0, green = 0, voxels = 0;
	for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
		for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX)
		{
			const Uint8 color = sprite->getPixel(spriteX, spriteY);
			if (!color) continue;
			++drawn;
			const SDL_Color &rgb = palette[color];
			green += rgb.g > rgb.r + FoliageGreenMargin && rgb.g > rgb.b + FoliageGreenMargin;
		}
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x) voxels += model.color[z][y][x] != 0;
	return drawn > 0 && green >= drawn * FoliageGreenShare && voxels >= Position::TileXY * Position::TileXY * Position::TileZ * FoliageBulkShare;
}

/**
 * Makes a model of foliage leafy (see foliageArt, leafyModel; the owner: holes in it, more towards
 * its edges, so sky and light show through, and it reads as leaves, not as a box): voxels left out
 * by a fixed pattern (a hash of the voxel and the part's sprite, the same every time), the more of
 * them the nearer the surface: LeafHoleChance by the voxel's depth (1 for a voxel touching the
 * outside or the tile's side, then inwards), none deeper. Only a picture: the game's shots and
 * sight go by its own voxels.
 * @param model The model, built from its voxels.
 * @param seed The pattern's seed (the part's sprite).
 */
void carveLeaves(FirstPersonView::VoxelModel &model, unsigned seed)
{
	// Each voxel's depth: 0 for air, 1 for one touching air or the tile's side, then inwards.
	const int deepest = (int)(sizeof(LeafHoleChance) / sizeof(LeafHoleChance[0]));
	int depth[Position::TileZ][Position::TileXY][Position::TileXY];
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x) depth[z][y][x] = model.color[z][y][x] ? deepest + 1 : 0;
	const int steps[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	for (int pass = 0; pass < deepest; ++pass)
		for (int z = 0; z < Position::TileZ; ++z)
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					if (!depth[z][y][x]) continue;
					for (const auto &step : steps)
					{
						const int nx = x + step[0], ny = y + step[1], nz = z + step[2];
						const bool outside = nx < 0 || ny < 0 || nz < 0 || nx >= Position::TileXY || ny >= Position::TileXY || nz >= Position::TileZ;
						depth[z][y][x] = std::min(depth[z][y][x], (outside ? 0 : depth[nz][ny][nx]) + 1);
					}
				}

	// The holes.
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				const int voxelDepth = depth[z][y][x];
				if (!voxelDepth || voxelDepth > deepest) continue;
				unsigned hash = (unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u ^ seed;
				hash ^= hash >> 13;
				hash *= 0x5bd1e995u;
				hash ^= hash >> 15;
				if ((int)(hash % 100) < LeafHoleChance[voxelDepth - 1]) model.color[z][y][x] = 0;
			}
}


/**
 * Tells whether a floor's or a wall's voxels leave out most of its art (a player's report: XPiratez's
 * catwalks in Chem Town "look like nothing", their gratings given nine voxels a layer and their
 * railings posts on every other layer, so shots go through, while the art draws a whole grating, a
 * rail, a chain-link mesh): its voxels all lie in its own plane (a floor's, ArtFillPlaneDepth voxels
 * up from its bottom; a wall's, as deep in from its edge) and fill under ArtFillShare of the cells of
 * that plane the art draws (a floor's columns whose top lands on a drawn pixel, a wall's cells of its
 * face; ArtFillMinCells of them at least). A part whose voxels stand elsewhere in the tile is left as
 * it is: the rest of its art would land at the wrong depth.
 * @param model The part's model, built from its voxels.
 * @param sprite Its sprite frame.
 * @param partType O_FLOOR, O_WESTWALL or O_NORTHWALL (anything else: no).
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @return True if the rest of its art should be drawn as a ghost (see buildArtFill).
 */
bool sparseArt(const FirstPersonView::VoxelModel &model, const Surface *sprite, int partType, int yOffset)
{
	if (model.empty)
	{
		return false;
	}
	// Does the art draw the pixel a voxel lands on (the projection buildModel uses)?
	const int width = sprite->getWidth(), height = sprite->getHeight();
	auto drawn = [&](int x, int y, int z)
	{
		const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
		return spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height && sprite->getPixel(spriteX, spriteY) != 0;
	};
	int artCells = 0, filledCells = 0;
	if (partType == O_FLOOR && model.max[2] < ArtFillPlaneDepth)
	{
		// A floor: its columns, the art at its top.
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!drawn(x, y, model.max[2])) continue;
				++artCells;
				bool filled = false;
				for (int z = 0; z <= model.max[2] && !filled; ++z) filled = model.color[z][y][x] != 0;
				filledCells += filled;
			}
	}
	else if ((partType == O_WESTWALL && model.max[0] < ArtFillPlaneDepth) || (partType == O_NORTHWALL && model.max[1] < ArtFillPlaneDepth))
	{
		// A wall: the cells of its face (along it and up), the art on its outer side.
		const bool west = partType == O_WESTWALL;
		for (int z = 0; z < Position::TileZ; ++z)
			for (int along = 0; along < Position::TileXY; ++along)
			{
				if (!drawn(west ? 0 : along, west ? along : 0, z)) continue;
				++artCells;
				bool filled = false;
				for (int in = 0; in < ArtFillPlaneDepth && !filled; ++in) filled = (west ? model.color[z][along][in] : model.color[z][in][along]) != 0;
				filledCells += filled;
			}
	}
	return artCells >= ArtFillMinCells && filledCells < artCells * ArtFillShare;
}

/**
 * Builds the rest of the art of a floor or wall whose voxels leave most of it out (see sparseArt): a
 * ghost (see VoxelModel::ghostly) in the part's own plane, a voxel wherever the art draws a pixel and
 * the part has no voxel in that column or cell (on a floor's top layer; on a wall's outer layer, at its
 * edge), coloured by that pixel, so a grating keeps its holes and a fence its mesh where the art has
 * them. The part's own voxels stay as they are, solid, as the game has them. With the setting "Parts
 * without shape" off, as no ghost shows, there is none (the model stays empty).
 * @param fill The empty model to build it in.
 * @param part The part's own model.
 * @param sprite Its sprite frame.
 * @param partType O_FLOOR, O_WESTWALL or O_NORTHWALL.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 */
void buildArtFill(FirstPersonView::VoxelModel &fill, const FirstPersonView::VoxelModel &part, const Surface *sprite, int partType, int yOffset)
{
	if (Options::fpsGhostParts == 0)
	{
		return;
	}
	const int width = sprite->getWidth(), height = sprite->getHeight();
	// A voxel of the fill where the art draws the pixel it lands on, in that pixel's colour.
	auto put = [&](int x, int y, int z)
	{
		const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
		const Uint8 color = spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
		if (!color) return;
		fill.color[z][y][x] = color;
		fill.empty = false;
		const int voxel[3] = { x, y, z };
		for (int axis = 0; axis < 3; ++axis)
		{
			fill.min[axis] = std::min<int>(fill.min[axis], voxel[axis]);
			fill.max[axis] = std::max<int>(fill.max[axis], voxel[axis]);
		}
	};
	if (partType == O_FLOOR)
	{
		const int top = part.max[2];
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				bool filled = false;
				for (int z = 0; z <= top && !filled; ++z) filled = part.color[z][y][x] != 0;
				if (!filled) put(x, y, top);
			}
	}
	else
	{
		const bool west = partType == O_WESTWALL;
		for (int z = 0; z < Position::TileZ; ++z)
			for (int along = 0; along < Position::TileXY; ++along)
			{
				bool filled = false;
				for (int in = 0; in < ArtFillPlaneDepth && !filled; ++in) filled = (west ? part.color[z][along][in] : part.color[z][in][along]) != 0;
				if (!filled) put(west ? 0 : along, west ? along : 0, z);
			}
	}
	fill.ghostly = !fill.empty;
	if (!fill.empty) colorHiddenSides(fill, sprite);
}

}

/**
 * Finds the crafts and UFOs on the map, so their hidden sides can be mirrored (mirroredColor).
 *
 * A craft is a group of connected tiles built from the terrains of crafts and UFOs (and of no
 * other terrain). The isometric art shows only their east and south sides; their west and
 * north sides show whatever the projection puts there (the Skyranger's west flank is a thin
 * shell drawn only from the inside, its east one a solid block). Crafts are symmetric, so a
 * hidden side can borrow the colours of the side opposite. For each craft this finds the box
 * of its voxels, whether its shape mirrors east-west and north-south, and for each row of
 * voxels the open east / south faces (see the Mirror struct). Runs once per battle; coordinates
 * are world voxels (16 per tile across, 24 up).
 */
void FirstPersonView::findMirrors()
{
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ(),
		tileCount = mapSizeX * mapSizeY * mapSizeZ;
	_mirrors.clear();
	_mirrorOfTile.assign(tileCount, -1);
	const Mod *mod = _save->getMod();
	if (!mod)
	{
		return;
	}
	// A view that borrows another's models (the soldier's card, the cameras: see shareCache) takes
	// its map of the crafts too, once that view has made it for this battle: the map is the same
	// for every view, and making it took some 20 ms each, four or five times at a battle's start.
	const FirstPersonView *sharedWith = _sharedModelsOwner;
	if (sharedWith && sharedWith->_save == _save && (int)sharedWith->_mirrorOfTile.size() == tileCount)
	{
		_mirrors = sharedWith->_mirrors;
		_mirrorOfTile = sharedWith->_mirrorOfTile;
		return;
	}
	const Uint32 startTick = SDL_GetTicks();

	// The names of the map data sets that crafts and UFOs are built from, minus any that an
	// ordinary terrain uses too.
	std::set<std::string> craftSets, terrainSets, ownCraftSets; // (ownCraftSets: the player's crafts' alone)
	auto collect = [](RuleTerrain *terrain, std::set<std::string> &into)
	{
		if (!terrain) return;
		for (const MapDataSet *dataSet : *terrain->getMapDataSets()) into.insert(dataSet->getName());
	};
	for (const auto &type : mod->getCraftsList()) collect(mod->getCraft(type)->getBattlescapeTerrainData(), craftSets);
	// The player's own craft: the one landed in this battle (a mod may build other things from a
	// craft's map data, XPiratez its temples); without one to ask, every craft the mod has.
	// And whether a UFO is in this battle at all: on a mission site there is none, whatever its
	// buildings are made of (lifts and all).
	bool ufoInBattle = true;
	if (SavedGame *game = _game->getSavedGame())
	{
		for (Base *base : *game->getBases())
			for (Craft *craft : *base->getCrafts())
				if (craft->isInBattlescape()) collect(craft->getRules()->getBattlescapeTerrainData(), ownCraftSets);
		ufoInBattle = false;
		for (Ufo *ufo : *game->getUfos()) ufoInBattle = ufoInBattle || ufo->isInBattlescape();
	}
	else
	{
		for (const auto &type : mod->getCraftsList()) collect(mod->getCraft(type)->getBattlescapeTerrainData(), ownCraftSets);
	}
	for (const auto &type : mod->getUfosList()) collect(mod->getUfo(type)->getBattlescapeTerrainData(), craftSets);
	for (const auto &type : mod->getTerrainList()) collect(mod->getTerrain(type), terrainSets);
	for (const auto &setName : terrainSets) craftSets.erase(setName); // (BLANKS and the like are everywhere)
	for (const auto &setName : terrainSets) ownCraftSets.erase(setName);
	// The map's columns the battle built from a UFO's own map blocks (the battle's save says which UFO or terrain each block
	// came from; not a mission site's "UFO", see collectUfoDataSets): there a part of a UFO's set is the UFO's though an
	// ordinary terrain uses that set too (a tester, GitHub issue #300, the owner's word: Final Mod Pack builds its alien base
	// from the Battleship's sets, so they were nobody's craft here and the Battleship was never mirrored; as findUfos finds a
	// UFO). A battle saved without it: by the sets alone, as before.
	std::vector<char> ufoBlockColumn((size_t)mapSizeX * mapSizeY, 0);
	bool anyUfoBlock = false;
	{
		const auto &blockNames = _save->getFlattenedMapTerrainNames();
		for (size_t blockX = 0; blockX < blockNames.size(); ++blockX)
			for (size_t blockY = 0; blockY < blockNames[blockX].size(); ++blockY)
			{
				const RuleUfo *blockUfo = blockNames[blockX][blockY].empty() ? nullptr : mod->getUfo(blockNames[blockX][blockY], false);
				if (!blockUfo || blockUfo->getStats().damageMax <= UfoSiteDamageMax) continue;
				anyUfoBlock = true;
				for (int y = (int)blockY * 10; y < std::min(mapSizeY, (int)blockY * 10 + 10); ++y)
					for (int x = (int)blockX * 10; x < std::min(mapSizeX, (int)blockX * 10 + 10); ++x) ufoBlockColumn[(size_t)y * mapSizeX + x] = 1;
			}
	}
	if (craftSets.empty() && !anyUfoBlock)
	{
		return;
	}

	// Each tile's parts as first drawn (null for none, an empty model or a ghost, which is never
	// solid); a tile is part of a craft if any of its parts comes from a craft's data set (or, on a UFO's own map blocks,
	// from a UFO's).
	std::vector<std::array<const VoxelModel*, 4>> tileModels(tileCount);
	std::vector<char> isCraftTile(tileCount, 0);
	for (int tileIndex = 0; tileIndex < tileCount; ++tileIndex)
	{
		const Tile *tile = _save->getTile(tileIndex);
		for (int part = 0; part < 4; ++part)
		{
			const MapData *mapData = tile->getMapData((TilePart)part);
			const VoxelModel *model = mapData ? getModel(mapData, -1, false) : nullptr;
			tileModels[tileIndex][part] = model && !model->empty && !model->ghostly ? model : nullptr;
			if (!tileModels[tileIndex][part] || !mapData->getDataset()) continue;
			const std::string setName = mapData->getDataset()->getName();
			if (craftSets.count(setName) || (ufoBlockColumn[tileIndex % (mapSizeX * mapSizeY)] && _ufoDataSets.count(setName))) isCraftTile[tileIndex] = 1;
		}
	}

	// Is there something solid at a world voxel? Anything at all (owner < 0), or only the tiles
	// of the given craft (owner = its index in _mirrors). Outside the map nothing is.
	auto solidAt = [&](int worldX, int worldY, int worldZ, int owner)
	{
		if (worldX < 0 || worldY < 0 || worldZ < 0 || worldX >= mapSizeX * 16 || worldY >= mapSizeY * 16 || worldZ >= mapSizeZ * 24)
			return false;
		const int tileIndex = ((worldZ / 24) * mapSizeY + worldY / 16) * mapSizeX + worldX / 16;
		if (owner >= 0 && _mirrorOfTile[tileIndex] != owner) return false;
		for (const VoxelModel *model : tileModels[tileIndex])
		{
			if (model && model->color[worldZ % 24][worldY % 16][worldX % 16]) return true;
		}
		return false;
	};

	// Is a world voxel a way into a craft: a door's or a curtain's, or an object's one climbs, its ramp or steps (one walks on it
	// and it lifts the walker: not a post one merely walks past, the Avenger's back corners)? Such a part keeps its own look on
	// the outside of our own craft along an axis it doesn't mirror (see the hull colour below and mirroredColor).
	auto wayInAt = [&](const int world[3], bool includeRamps = true)
	{
		const int tileIndex = ((world[2] / 24) * mapSizeY + world[1] / 16) * mapSizeX + world[0] / 16;
		for (int part = 0; part < 4; ++part)
		{
			const VoxelModel *model = tileModels[tileIndex][part];
			if (!model || !model->color[world[2] % 24][world[1] % 16][world[0] % 16]) continue;
			if (model->wayThrough || !includeRamps || part != O_OBJECT) return model->wayThrough;
			const MapData *mapData = _save->getTile(tileIndex)->getMapData(O_OBJECT);
			return mapData && mapData->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST && mapData->getTerrainLevel() < 0;
		}
		return false;
	};

	// Every craft tile not yet given to a craft starts a new craft (at most 64 of them).
	std::vector<int> craftTiles, toVisit;
	for (int seed = 0; seed < tileCount; ++seed)
	{
		if (!isCraftTile[seed] || _mirrorOfTile[seed] >= 0 || _mirrors.size() >= 64) continue;
		const int craftId = (int)_mirrors.size();
		_mirrors.emplace_back();
		Mirror &mirror = _mirrors.back();

		// Flood fill from the seed: gather the craft's connected tiles (touching in any of the
		// 26 directions, diagonals and levels included) and the box of their solid voxels.
		craftTiles.clear();
		toVisit.assign(1, seed);
		_mirrorOfTile[seed] = craftId;
		int voxelLow[3] = { INT_MAX, INT_MAX, INT_MAX }, voxelHigh[3] = { INT_MIN, INT_MIN, INT_MIN };
		while (!toVisit.empty())
		{
			const int tileIndex = toVisit.back();
			toVisit.pop_back();
			craftTiles.push_back(tileIndex);
			const int tilePos[3] = { tileIndex % mapSizeX, (tileIndex / mapSizeX) % mapSizeY, tileIndex / (mapSizeX * mapSizeY) };

			// Grow the box by the solid voxels of this tile's parts.
			for (const VoxelModel *model : tileModels[tileIndex])
			{
				if (!model) continue;
				for (int axis = 0; axis < 3; ++axis)
				{
					const int voxelsPerTile = axis < 2 ? 16 : 24;
					voxelLow[axis] = std::min(voxelLow[axis], tilePos[axis] * voxelsPerTile + model->min[axis]);
					voxelHigh[axis] = std::max(voxelHigh[axis], tilePos[axis] * voxelsPerTile + model->max[axis]);
				}
			}

			// Queue the neighbouring craft tiles that belong to no craft yet.
			for (int dz = -1; dz <= 1; ++dz)
				for (int dy = -1; dy <= 1; ++dy)
					for (int dx = -1; dx <= 1; ++dx)
					{
						const int neighbourX = tilePos[0] + dx, neighbourY = tilePos[1] + dy, neighbourZ = tilePos[2] + dz;
						if (neighbourX < 0 || neighbourY < 0 || neighbourZ < 0
							|| neighbourX >= mapSizeX || neighbourY >= mapSizeY || neighbourZ >= mapSizeZ) continue;
						const int neighbour = (neighbourZ * mapSizeY + neighbourY) * mapSizeX + neighbourX;
						if (isCraftTile[neighbour] && _mirrorOfTile[neighbour] < 0)
						{
							_mirrorOfTile[neighbour] = craftId;
							toVisit.push_back(neighbour);
						}
					}
		}
		// A building the mod's rules list among its UFOs (XPiratez lands its enemies in temples,
		// mansions and bunkers that way) is no craft to mirror: a building isn't symmetric as a hull
		// is, and its walls came out in patches, the far side's look where the mirror found any and
		// their own elsewhere (a player, GitHub issue #156: a tower room's stone wall wore the planks
		// opposite in the outline of the stairs there). Told as the UFOs' lights tell it (see
		// findUfos): a UFO has a power source, a navigation console or a grav lift, and there is one in
		// the battle (a temple has its lifts too). The player's own craft, the one landed here, has
		// none and is mirrored as ever. A building's walls take their paint by its
		// rooms instead (see findWallPaints).
		bool machinery = false, ownCraft = false;
		for (const int tileIndex : craftTiles)
		{
			const Tile *tile = _save->getTile(tileIndex);
			for (int part = 0; part < 4; ++part)
			{
				const MapData *mapData = tile->getMapData((TilePart)part);
				if (!mapData) continue;
				const SpecialTileType special = mapData->getSpecialType();
				machinery = machinery || special == UFO_POWER_SOURCE || special == UFO_NAVIGATION || (part == O_FLOOR && mapData->isGravLift());
				ownCraft = ownCraft || (mapData->getDataset() && ownCraftSets.count(mapData->getDataset()->getName()));
			}
		}
		if (!ownCraft && !(machinery && ufoInBattle))
		{
			for (const int tileIndex : craftTiles)
			{
				_mirrorOfTile[tileIndex] = -1;
				isCraftTile[tileIndex] = 0;
			}
			_mirrors.pop_back();
			Log(LOG_INFO) << "OpenXcom3D: a building of " << craftTiles.size() << " tiles from a craft's or a UFO's map (" << (ufoInBattle ? "no power source, navigation or grav lift" : "no UFO in this battle") << "): not mirrored as a craft";
			continue;
		}
		// The craft's box: its first voxel and its size along each axis.
		for (int axis = 0; axis < 3; ++axis)
		{
			mirror.lo[axis] = voxelLow[axis];
			mirror.size[axis] = voxelHigh[axis] - voxelLow[axis] + 1;
		}

		// Mirror east-west (flipping x), then north-south (flipping y).
		for (int axis = 0; axis < 2; ++axis)
		{
			// The mirror line runs through the middle of the box; keeping it doubled (low +
			// high) keeps it a whole number: a voxel at w mirrors to sum - w.
			mirror.sum[axis] = voxelLow[axis] + voxelHigh[axis];
			// (a craft's size: a mod may build bits of its maps from a craft's data, X-Com Files a café's walls and shop fronts in
			// groups of a few tiles, never a hull to mirror; the smallest craft has some twenty tiles, the Skyranger a hundred)
			mirror.ownCraft = ownCraft && craftTiles.size() >= 8;

			// Does it mirror? Yes if at least 70% of its solid voxels have a solid twin across
			// the middle.
			int solidVoxels = 0, twinVoxels = 0;
			for (const int tileIndex : craftTiles)
			{
				const int tilePos[3] = { tileIndex % mapSizeX, (tileIndex / mapSizeX) % mapSizeY, tileIndex / (mapSizeX * mapSizeY) };
				for (int voxelZ = 0; voxelZ < 24; ++voxelZ)
					for (int voxelY = 0; voxelY < 16; ++voxelY)
						for (int voxelX = 0; voxelX < 16; ++voxelX)
						{
							int worldVoxel[3] = { tilePos[0] * 16 + voxelX, tilePos[1] * 16 + voxelY, tilePos[2] * 24 + voxelZ };
							if (!solidAt(worldVoxel[0], worldVoxel[1], worldVoxel[2], craftId)) continue;
							++solidVoxels;
							worldVoxel[axis] = mirror.sum[axis] - worldVoxel[axis];
							twinVoxels += solidAt(worldVoxel[0], worldVoxel[1], worldVoxel[2], craftId);
						}
			}
			mirror.symmetric[axis] = solidVoxels > 0 && twinVoxels * 10 >= solidVoxels * 7;

			// Index the open east (south) faces along every row of voxels that runs along the
			// axis: rows are numbered by height, then position across (row = up * acrossSize +
			// across). start[row] .. start[row + 1] is the row's slice of pos (a craft that
			// doesn't mirror this way keeps every row empty).
			const int alongSize = mirror.size[axis], acrossSize = mirror.size[1 - axis], rowCount = acrossSize * mirror.size[2];
			mirror.start[axis].assign(rowCount + 1, 0);
			mirror.pos[axis].clear();
			mirror.outer[axis].assign(rowCount, -1);
			mirror.farEnd[axis].clear();
			// (our own craft that doesn't mirror this way: its skins alone, from the west (north), whose faces the art never
			// shows, and from the east (south), the side it does: see the hull colour below and mirroredColor)
			const bool skinsAlone = !mirror.symmetric[axis] && mirror.ownCraft;
			if (!mirror.symmetric[axis] && !skinsAlone) continue;
			if (skinsAlone) mirror.farEnd[axis].assign(rowCount, -1);
			for (int row = 0; row < rowCount; ++row)
			{
				mirror.start[axis][row] = (int)mirror.pos[axis].size();
				int worldVoxel[3];
				worldVoxel[2] = voxelLow[2] + row / acrossSize;
				worldVoxel[1 - axis] = voxelLow[1 - axis] + row % acrossSize;
				// Walk the row from west to east (north to south).
				for (int offset = 0; offset < alongSize; ++offset)
				{
					worldVoxel[axis] = voxelLow[axis] + offset;
					if (!solidAt(worldVoxel[0], worldVoxel[1], worldVoxel[2], craftId)) continue;
					// The first solid voxel is the craft's outer skin on the west (north).
					if (mirror.outer[axis][row] < 0) mirror.outer[axis][row] = (Sint16)worldVoxel[axis];
					if (skinsAlone)
					{
						mirror.farEnd[axis][row] = (Sint16)worldVoxel[axis];
						continue;
					}
					// A solid voxel with nothing at all east (south) of it has an open face there.
					int nextVoxel[3] = { worldVoxel[0], worldVoxel[1], worldVoxel[2] };
					++nextVoxel[axis];
					if (!solidAt(nextVoxel[0], nextVoxel[1], nextVoxel[2], -1)) mirror.pos[axis].push_back((Sint16)worldVoxel[axis]);
				}
				// A solid UFO panel opposite a door needs the hull beside that door. Mark the row
				// once from the closed geometry so opening the door can't change the other side (#353).
				if (!mirror.ownCraft && mirror.start[axis][row] < (int)mirror.pos[axis].size())
				{
					worldVoxel[axis] = mirror.pos[axis].back();
					Sint16 &skin = mirror.outer[axis][row];
					if (std::abs(mirror.sum[axis] - skin - worldVoxel[axis]) <= 16 && wayInAt(worldVoxel, false))
						skin = (Sint16)(-2 - skin);
				}
			}
			mirror.start[axis][rowCount] = (int)mirror.pos[axis].size();
			// (a way in on the outside, a door or the ramp, keeps its own look: its skin kept as -2 - its place, see mirroredColor)
			for (int row = 0; skinsAlone && row < rowCount; ++row)
			{
				if (mirror.outer[axis][row] < 0) continue;
				int worldVoxel[3];
				worldVoxel[2] = voxelLow[2] + row / acrossSize;
				worldVoxel[1 - axis] = voxelLow[1 - axis] + row % acrossSize;
				worldVoxel[axis] = mirror.outer[axis][row];
				if (wayInAt(worldVoxel)) mirror.outer[axis][row] = (Sint16)(-2 - mirror.outer[axis][row]);
			}
		}
		// Our own craft's hull colour, for its faces the art never shows along an axis it doesn't mirror (a tester, GitHub
		// issue #300, the Avenger's back: "a lot of pink ... rest should probably be metalic grey like the rest"; the owner:
		// "outside hull, inside should reflect inside"; see mirroredColor). Of the last voxel of every row from the west and
		// from the north, its skin on the sides the art shows (not the ways in), the colour group most of them have, and in it
		// the colour nearest their average (as a plate's underside, see colorHiddenSides).
		mirror.hull = 0;
		if (mirror.ownCraft && !(mirror.symmetric[0] && mirror.symmetric[1]))
		{
			const SDL_Color *palette = getPalette();
			int paletteBrightness = 0;
			for (int index = 0; palette && index < 256; ++index) paletteBrightness += palette[index].r + palette[index].g + palette[index].b;
			if (!paletteBrightness)
			{
				const Palette *modPalette = _game->getMod()->getPalette("PAL_BATTLESCAPE", false);
				palette = modPalette ? modPalette->getColors() : nullptr;
			}
			int counts[256] = {};
			for (int axis = 0; axis < 2; ++axis)
			{
				const int acrossSize = mirror.size[1 - axis];
				for (int row = 0; row < acrossSize * mirror.size[2]; ++row)
				{
					int world[3];
					world[2] = voxelLow[2] + row / acrossSize;
					world[1 - axis] = voxelLow[1 - axis] + row % acrossSize;
					for (int offset = mirror.size[axis] - 1; offset >= 0; --offset)
					{
						world[axis] = voxelLow[axis] + offset;
						if (!solidAt(world[0], world[1], world[2], craftId)) continue;
						if (wayInAt(world)) break;
						const int tileIndex = ((world[2] / 24) * mapSizeY + world[1] / 16) * mapSizeX + world[0] / 16;
						for (const VoxelModel *model : tileModels[tileIndex])
						{
							const Uint8 color = model ? model->color[world[2] % 24][world[1] % 16][world[0] % 16] : 0;
							if (color) { ++counts[color]; break; }
						}
						break;
					}
				}
			}
			int groups[16] = {};
			for (int color = 1; color < 256; ++color) groups[color >> 4] += counts[color];
			const int group = (int)(std::max_element(groups, groups + 16) - groups);
			if (palette && groups[group])
			{
				long sum[3] = {};
				for (int color = std::max(1, group * 16); color < group * 16 + 16; ++color)
				{
					sum[0] += (long)palette[color].r * counts[color]; sum[1] += (long)palette[color].g * counts[color]; sum[2] += (long)palette[color].b * counts[color];
				}
				long bestDistance = LONG_MAX;
				for (int color = std::max(1, group * 16); color < group * 16 + 16; ++color)
				{
					if (!counts[color]) continue;
					const long distance = std::abs(palette[color].r * (long)groups[group] - sum[0]) + std::abs(palette[color].g * (long)groups[group] - sum[1])
						+ std::abs(palette[color].b * (long)groups[group] - sum[2]);
					if (distance < bestDistance)
					{
						bestDistance = distance;
						mirror.hull = (Uint8)color;
					}
				}
			}
		}
		Log(LOG_INFO) << "OpenXcom3D: craft/UFO of " << craftTiles.size() << " tiles, mirrors east-west: " << (mirror.symmetric[0] ? "yes" : "no")
			<< ", north-south: " << (mirror.symmetric[1] ? "yes" : "no") << (mirror.hull ? ", the other way outside its hull, inside its inside" : "");
	}
	if (!_mirrors.empty())
	{
		Log(LOG_INFO) << "OpenXcom3D: crafts/UFOs mapped in " << SDL_GetTicks() - startTick << " ms";
	}
}

/**
 * Has a part a decal by the mod's table (see paintDecal)?
 * @param mapData The part.
 * @return True if it has.
 */
bool FirstPersonView::hasDecal(const MapData *mapData)
{
	return decalFor(_decalOf, _game, mapData) != nullptr;
}

/**
 * A part's model with its decal painted straight (see paintDecal): made once per model and kept (the card knows a model by
 * its place). The model as it is for a part without one.
 * @param mapData The part.
 * @param model Its model (its first frame's art).
 * @return The model with the decal, or the model.
 */
const FirstPersonView::VoxelModel *FirstPersonView::decalModel(const MapData *mapData, const VoxelModel *model)
{
	const RuleFirstPerson::Decal *decal = model && !model->empty ? decalFor(_decalOf, _game, mapData) : nullptr;
	if (!decal) return model;
	const auto known = _decalModels.find(model);
	if (known != _decalModels.end()) return &known->second;
	const Surface *sprite = mapData->getDataset()->getSurfaceset() ? mapData->getDataset()->getSurfaceset()->getFrame(mapData->getSprite(0)) : nullptr;
	VoxelModel &painted = _decalModels[model];
	painted = *model;
	if (sprite)
	{
		paintDecal(painted, sprite, *decal, mapData->getYOffset());
		colorHiddenSides(painted, sprite);
	}
	painted.frameOf = model->frameOf ? model->frameOf : model; // (the same part's: its wall paint goes by the model it was made from)
	return &painted;
}

/**
 * Does the map draw a part, standing in a tile's object place, over the tile's walls (the mod's table `overWalls:`, by its data
 * set, record and the game; see wallUnderObject)? Kept per part.
 * @param mapData The part.
 * @return True if it does.
 */
bool FirstPersonView::overWalls(const MapData *mapData)
{
	const auto found = _overWallsOf.find(mapData);
	if (found != _overWallsOf.end()) return found->second;
	bool listed = false;
	if (MapDataSet *dataSet = mapData ? mapData->getDataset() : nullptr)
	{
		for (size_t record = 0; record < dataSet->getSize(); ++record)
			if (dataSet->getObject(record) == mapData)
			{
				listed = _game->getMod()->getFirstPerson().isOverWalls(dataSet->getName(), (int)record, Options::getActiveMaster());
				break;
			}
	}
	_overWallsOf[mapData] = listed;
	return listed;
}

/**
 * A wall's model with only what the map shows of it round its tile's object (the mod's table `overWalls:`). The map draws a
 * tile's object after its walls, so where the object's art has a pixel no wall of the tile shows, whatever stands in front.
 * In 3D a wall's voxels in the object's (two walls in one tile: the one in the object's place shares their corner) or in front
 * of it showed the wall there instead (Final Mod Pack's "WINO" billboard, hung on a wooden post whose top stood through its
 * lettering: a player, GitHub issue #291, "the wooden posts cut off some of the text compared to normal iso"). So each of the
 * wall's voxels stays only where it lands (see buildModel) on a pixel of the wall's own art, not of the object's: the rest
 * the map never shows (a post's voxels past its art, beside the billboard's end). Made once per wall model and the two arts,
 * and kept (the card knows a model by its place).
 * @param wall The wall's model.
 * @param wallArt The wall's art, in the frame of that model.
 * @param wallYOffset How many pixels higher than usual the map draws the wall's art.
 * @param objectArt The object's art, in the frame it shows.
 * @param objectYOffset How many pixels higher than usual the map draws the object's art.
 * @return The wall's model with only those voxels (empty when none are left).
 */
const FirstPersonView::VoxelModel *FirstPersonView::wallUnderObject(const VoxelModel *wall, const Surface *wallArt, int wallYOffset, const Surface *objectArt, int objectYOffset)
{
	const auto key = std::make_tuple(wall, wallArt, wallYOffset, objectArt, objectYOffset);
	const auto known = _wallsUnderObjects.find(key);
	if (known != _wallsUnderObjects.end()) return &known->second;
	// (a pixel of a part's art drawn, where a voxel of the tile lands: buildModel's projection)
	auto drawn = [](const Surface *art, int yOffset, int x, int y, int z) {
		const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
		return spriteX >= 0 && spriteY >= 0 && spriteX < art->getWidth() && spriteY < art->getHeight() && art->getPixel(spriteX, spriteY) != 0;
	};
	VoxelModel &shown = _wallsUnderObjects[key];
	shown = *wall;
	shown.empty = true;
	for (int axis = 0; axis < 3; ++axis)
	{
		shown.min[axis] = 255;
		shown.max[axis] = 0;
	}
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!shown.color[z][y][x]) continue;
				if (drawn(objectArt, objectYOffset, x, y, z) || !drawn(wallArt, wallYOffset, x, y, z))
				{
					shown.color[z][y][x] = 0;
					const Uint16 others = (Uint16)~(1 << x);
					shown.glass[z][y] &= others;
					shown.lookOnly[z][y] &= others;
					shown.clear[z][y] &= others;
					continue;
				}
				shown.empty = false;
				const int voxel[3] = { x, y, z };
				for (int axis = 0; axis < 3; ++axis)
				{
					shown.min[axis] = std::min<int>(shown.min[axis], voxel[axis]);
					shown.max[axis] = std::max<int>(shown.max[axis], voxel[axis]);
				}
			}
	shown.frameOf = wall->frameOf ? wall->frameOf : wall; // (the same wall's: its paint goes by the model it was made from)
	return &shown;
}

/**
 * Our own crafts' hidden halves (the owner: "could we improve it by just using symmetry copy at the center?"): a craft the iso
 * art shows only from the east and the south has, on its west or north half, shapes the art never drew (the Skyranger's west
 * flank is a thin shell seen from inside); that half is drawn as the mirror image of the half the art shows, part by part,
 * tile for tile across the craft's mirror line, in the 3D view and in 3DIso alike. Only where the line runs on the tiles' grid
 * (a tile's edge or middle: the middle tile stays as it is), and only for parts that hold still (no door, nothing animated):
 * a tile with one of those keeps its own parts. Only where the game's own craft has hull (the owner's ruling: the copy drawn
 * as a whole put hull where the game has the thin flank's open space, shots and sight went through it, and a soldier
 * beside it was hidden): each tile keeps its own parts' shapes, coloured by its twin's parts mirrored where those have a
 * voxel (mirrored across x, the twin's west wall lands on the tile's east edge; across y its north wall on the south edge),
 * its own colours elsewhere. Runs once per battle, after findMirrors and findUfos (the crafts' steady models).
 */
void FirstPersonView::buildCraftCopies()
{
	_craftCopies.clear();
	_craftFlipped.clear();
	_craftMerged.clear();
	_craftCopyModels.clear();
	// (OXC3D_NOCRAFTCOPY: none, the craft as the art has it, for comparing)
	static const bool noCopies = getenv("OXC3D_NOCRAFTCOPY") && *getenv("OXC3D_NOCRAFTCOPY");
	if (!_save || _mirrors.empty() || _mirrorOfTile.empty() || noCopies) return;
	// (each view its own copies, also one that borrows another's models: those are read here only, and the 3D view the others
	// borrow from is made anew when the display changes, taking its store with it)
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), tileCount = _save->getMapSizeXYZ();
	// (the model a part shows when it holds still: its steady model, else its first frame; none for a part that moves)
	const bool ufoLightsOn = Options::fpsUfoLights && !_ufos.empty();
	_craftCopiesUfoLights = ufoLightsOn;
	// (and as the copied half shows it: carved to the hidden half's art where that disagrees with its own, see craftCarves)
	const auto &twinCarved = (_sharedModelsOwner ? _sharedModelsOwner : this)->_craftTwinModels;
	auto stillModel = [&](const MapData *mapData, bool &moves, bool asTwin = false) -> const VoxelModel* {
		if (!mapData) return nullptr;
		if (mapData->isDoor() || mapData->isUFODoor()) { moves = true; return nullptr; }
		const Frames &frames = getFrames(mapData);
		// (as snapshotTile chooses: a steady model where it always shows, or with the UFO lights option and a UFO in the battle)
		const auto twinCarve = asTwin && frames.steady && frames.steadyAlways ? twinCarved.find(mapData) : twinCarved.end();
		if (twinCarve != twinCarved.end()) return &twinCarve->second.model;
		if (frames.steady && (frames.steadyAlways || ufoLightsOn)) return frames.steady;
		if (frames.animated) { moves = true; return nullptr; }
		return getModel(mapData, frames.sprite[0], false);
	};
	// (a world voxel of a craft: one of its tiles' parts as they hold still has it)
	std::unordered_map<int, std::array<const VoxelModel*, 4>> partsOf;
	auto craftSolidAt = [&](int craftId, const int world[3]) {
		if (world[0] < 0 || world[1] < 0 || world[2] < 0 || world[0] >= mapSizeX * 16 || world[1] >= mapSizeY * 16 || world[2] >= _save->getMapSizeZ() * 24) return false;
		const int tileIndex = ((world[2] / 24) * mapSizeY + world[1] / 16) * mapSizeX + world[0] / 16;
		if (_mirrorOfTile[tileIndex] != craftId) return false;
		auto known = partsOf.find(tileIndex);
		if (known == partsOf.end())
		{
			std::array<const VoxelModel*, 4> parts = {};
			const Tile *tile = _save->getTile(tileIndex);
			for (int part = 0; part < 4 && tile; ++part)
			{
				bool moves = false;
				parts[part] = stillModel(tile->getMapData((TilePart)part), moves);
			}
			known = partsOf.emplace(tileIndex, parts).first;
		}
		for (const VoxelModel *model : known->second)
			if (model && !model->empty && model->color[world[2] % 24][world[1] % 16][world[0] % 16]) return true;
		return false;
	};
	// Per own craft, its ends on every row along its length (the axis across its mirror axis; world voxels, -1 none):
	// [((z - its lowest) * its size along the mirror axis + along - its first) * 2], first and last.
	std::unordered_map<int, std::vector<Sint16>> lengthEnds;
	for (int craftId = 0; craftId < (int)_mirrors.size(); ++craftId)
	{
		const Mirror &mirror = _mirrors[craftId];
		const int axis = mirror.symmetric[0] ? 0 : mirror.symmetric[1] ? 1 : -1;
		if (!mirror.ownCraft || axis < 0) continue;
		const int length = 1 - axis, rows = mirror.size[axis] * mirror.size[2];
		std::vector<Sint16> &ends = lengthEnds[craftId];
		ends.assign(rows * 2, -1);
		for (int row = 0; row < rows; ++row)
		{
			int world[3];
			world[2] = mirror.lo[2] + row / mirror.size[axis];
			world[axis] = mirror.lo[axis] + row % mirror.size[axis];
			for (int offset = 0; offset < mirror.size[length]; ++offset)
			{
				world[length] = mirror.lo[length] + offset;
				if (craftSolidAt(craftId, world)) { ends[row * 2] = (Sint16)world[length]; break; }
			}
			if (ends[row * 2] < 0) continue;
			for (int offset = mirror.size[length] - 1; offset >= 0; --offset)
			{
				world[length] = mirror.lo[length] + offset;
				if (craftSolidAt(craftId, world)) { ends[row * 2 + 1] = (Sint16)world[length]; break; }
			}
		}
	}
	int copied = 0;
	for (int index = 0; index < tileCount; ++index)
	{
		const int craftId = _mirrorOfTile[index];
		if (craftId < 0) continue;
		const Mirror &mirror = _mirrors[craftId];
		if (!mirror.ownCraft) continue;
		const int axis = mirror.symmetric[0] ? 0 : mirror.symmetric[1] ? 1 : -1;
		if (axis < 0 || mirror.sum[axis] % 16 != 15) continue; // (the line not on the grid)
		int position[3] = { index % mapSizeX, (index / mapSizeX) % mapSizeY, index / (mapSizeX * mapSizeY) };
		const int across = (mirror.sum[axis] - 15) / 16, twinAlong = across - position[axis];
		if (position[axis] >= twinAlong) continue; // (the shown half, and a middle tile)
		position[axis] = twinAlong;
		if (position[0] < 0 || position[1] < 0 || position[0] >= mapSizeX || position[1] >= mapSizeY) continue;
		const int twin = (position[2] * mapSizeY + position[1]) * mapSizeX + position[0];
		if (_mirrorOfTile[twin] != craftId) continue;
		const Tile *tile = _save->getTile(index), *twinTile = _save->getTile(twin);
		if (!tile || !twinTile) continue;
		CraftCopy copy;
		copy.twin = twin;
		bool moves = false;
		const VoxelModel *twinModels[4] = {};
		for (int part = 0; part < 4; ++part)
		{
			copy.own[part] = tile->getMapData((TilePart)part);
			copy.twinParts[part] = twinTile->getMapData((TilePart)part);
			twinModels[part] = stillModel(copy.twinParts[part], moves, true);
			bool ownMoves = false;
			stillModel(copy.own[part], ownMoves);
			moves = moves || ownMoves;
		}
		if (moves) continue;
		// The twin's parts mirrored, in one: its floor, its object, its wall along the line, and its crossing wall, which lands
		// on this tile's far edge (the colours the copy gives).
		const int keptWall = axis == 0 ? O_NORTHWALL : O_WESTWALL, crossedWall = axis == 0 ? O_WESTWALL : O_NORTHWALL;
		const VoxelModel *mirrored = craftMerged(craftMerged(craftFlipped(twinModels[O_FLOOR], axis), craftFlipped(twinModels[O_OBJECT], axis)),
			craftMerged(craftFlipped(twinModels[keptWall], axis), craftFlipped(twinModels[crossedWall], axis)));
		// (and with the twin's decals painted straight, where it has one: see paintDecal, snapshotTile)
		const VoxelModel *straightModels[4] = {};
		bool anyDecal = false;
		for (int part = 0; part < 4; ++part)
		{
			straightModels[part] = decalModel(copy.twinParts[part], twinModels[part]);
			anyDecal = anyDecal || straightModels[part] != twinModels[part];
		}
		const VoxelModel *mirroredStraight = !anyDecal ? mirrored
			: craftMerged(craftMerged(craftFlipped(straightModels[O_FLOOR], axis), craftFlipped(straightModels[O_OBJECT], axis)),
				craftMerged(craftFlipped(straightModels[keptWall], axis), craftFlipped(straightModels[crossedWall], axis)));
		// Where the craft's outer skin on the hidden side lies in this tile, row by row (the first voxel of the craft from the
		// west, or the north: findMirrors): [z][across in the tile] the position along the axis in the tile, -1 none here.
		Sint8 skin[24][16];
		{
			const int position0[3] = { index % mapSizeX, (index / mapSizeX) % mapSizeY, index / (mapSizeX * mapSizeY) };
			const int acrossSize = mirror.size[1 - axis];
			for (int z = 0; z < 24; ++z)
				for (int sideways = 0; sideways < 16; ++sideways)
				{
					skin[z][sideways] = -1;
					const int rowAcross = position0[1 - axis] * 16 + sideways - mirror.lo[1 - axis], rowUp = position0[2] * 24 + z - mirror.lo[2];
					if (rowAcross < 0 || rowAcross >= acrossSize || rowUp < 0 || rowUp >= mirror.size[2]) continue;
					const int along = mirror.outer[axis][rowUp * acrossSize + rowAcross] - position0[axis] * 16;
					if (along >= 0 && along < 16) skin[z][sideways] = (Sint8)along;
				}
		}
		// The tile's parts together, the tiles on each side against its edges (their parts as they hold still; past the map:
		// none), and the craft's ends on the rows along its length through the tile.
		CraftEdges edges = {};
		edges.decal = anyDecal;
		{
			const int position0[3] = { index % mapSizeX, (index / mapSizeX) % mapSizeY, index / (mapSizeX * mapSizeY) };
			const std::vector<Sint16> &ends = lengthEnds[craftId];
			for (int z = 0; z < 24; ++z)
				for (int along = 0; along < 16; ++along)
				{
					Sint16 &first = edges.lengthFirst[z][along], &last = edges.lengthLast[z][along];
					first = 1, last = 0;
					const int rowAlong = position0[axis] * 16 + along - mirror.lo[axis], rowUp = position0[2] * 24 + z - mirror.lo[2];
					if (rowAlong < 0 || rowAlong >= mirror.size[axis] || rowUp < 0 || rowUp >= mirror.size[2]) continue;
					const int row = rowUp * mirror.size[axis] + rowAlong;
					if (ends.empty() || ends[row * 2] < 0) continue;
					first = (Sint16)(ends[row * 2] - position0[1 - axis] * 16);
					last = (Sint16)(ends[row * 2 + 1] - position0[1 - axis] * 16);
				}
		}
		for (int part = 0; part < 4; ++part)
		{
			bool ownMoves = false;
			const VoxelModel *model = stillModel(copy.own[part], ownMoves);
			if (!model || model->empty) continue;
			for (int z = 0; z < 24; ++z)
				for (int y = 0; y < 16; ++y)
					for (int x = 0; x < 16; ++x)
						edges.filled[z][y][x] |= model->color[z][y][x] != 0;
		}
		{
			const int at[3] = { index % mapSizeX, (index / mapSizeX) % mapSizeY, index / (mapSizeX * mapSizeY) };
			const int mapSize[3] = { mapSizeX, mapSizeY, _save->getMapSizeZ() };
			for (int side = 0; side < 6; ++side)
			{
				const int dimension = side % 3, step = side < 3 ? 1 : -1;
				int next[3] = { at[0], at[1], at[2] };
				next[dimension] += step;
				if (next[dimension] < 0 || next[dimension] >= mapSize[dimension]) continue;
				const Tile *neighbour = _save->getTile(Position(next[0], next[1], next[2]));
				for (int part = 0; part < 4 && neighbour; ++part)
				{
					bool neighbourMoves = false;
					const VoxelModel *model = stillModel(neighbour->getMapData((TilePart)part), neighbourMoves);
					if (!model || model->empty) continue;
					for (int a = 0; a < 24; ++a)
						for (int b = 0; b < 16; ++b)
							switch (side)
							{
							case 0: edges.east[a][b] |= model->color[a][b][0] != 0; break;
							case 1: edges.south[a][b] |= model->color[a][0][b] != 0; break;
							case 2: if (a < 16) edges.above[a][b] |= model->color[0][a][b] != 0; break;
							case 3: edges.west[a][b] |= model->color[a][b][15] != 0; break;
							case 4: edges.north[a][b] |= model->color[a][15][b] != 0; break;
							default: if (a < 16) edges.below[a][b] |= model->color[23][a][b] != 0; break;
							}
				}
			}
		}
		// Only where the game's own craft has hull (the owner: the copy fills only there): each part as the tile has it, the
		// game's shape exactly, in the mirrored colours where the twin has a voxel there; none where the tile has none.
		for (int part = 0; part < 4; ++part)
		{
			bool ownMoves = false;
			copy.part[part] = craftRecoloured(stillModel(copy.own[part], ownMoves), mirrored, axis, skin, edges);
			copy.straight[part] = anyDecal ? craftRecoloured(stillModel(copy.own[part], ownMoves), mirroredStraight, axis, skin, edges) : copy.part[part];
		}
		_craftCopies[index] = copy;
		++copied;
	}
	if (copied)
	{
		Log(LOG_INFO) << "OpenXcom3D: our craft's hidden half drawn as its shown half's mirror image: " << copied << " tiles";
	}
}

/**
 * Palms (the mod's table `palms:`; a player, GitHub issue #291: "you could probably apply this effect on EACH cardinal side
 * (rotate, apply, rotate, apply) and the leaves should probably still all connect to the tree in some way"; the owner's word,
 * a crown full from every side). The map draws a palm's crown on three tiles of the level over its trunk: its middle over the
 * trunk, and fronds hanging on the tiles south and east of it; built from that art, seen from any side but the map's the crown
 * was a thin sheet and its fronds floated. So the three parts' voxels are taken together round the trunk's axis, and turned
 * to its other three sides with it, a quarter turn at a time, filling only where there is nothing yet (the art's own voxels
 * keep their colours): the fronds then hang on all four sides, the north and west ones on the tiles there, which had no
 * object (a tile that has one keeps it). And a frond that touches nothing leading to the crown's middle (PalmCoreHalf of the
 * axis) is joined to it by a stem, a line of voxels a shade darker than the frond, from the frond's voxel nearest the axis to
 * the crown's voxel nearest that. Only a picture: shots and sight go by the game's own shapes. Each view its own, made once
 * a battle, after the models (see snapshotTile, which shows them while the palm's three records stand where they were).
 * Made for each set of the three records that may stand (a frond shot away takes its own art and its turned copies with it,
 * the rest of the crown staying as it was: as on the map, where it leaves the others. A player, GitHub issue #300: "palm
 * tree leaves lose multiple leaves, when you shoot only 1?"; all five tiles had gone back to the bare art).
 */
void FirstPersonView::buildPalmCrowns()
{
	_palmParts.clear();
	_palmModels.clear();
	// (OXC3D_NOPALMS: the crowns as the art has them, for comparing)
	static const bool noPalms = getenv("OXC3D_NOPALMS") && *getenv("OXC3D_NOPALMS");
	if (!_save || !_game || noPalms) return;
	const RuleFirstPerson &firstPerson = _game->getMod()->getFirstPerson();
	constexpr int Grid = 3 * Position::TileXY, Layers = Position::TileZ; // (the crown's three tiles by three, the middle one over the trunk)
	// (where each of the five tiles lies in the grid: the middle, south, east, north, west)
	const int corner[5][2] = { { 16, 16 }, { 16, 32 }, { 32, 16 }, { 16, 0 }, { 0, 16 } };
	struct Crown { const MapData *parts[3]; const VoxelModel *models[5][8]; };
	std::vector<Crown> crowns;
	std::set<const MapDataSet*> done;
	for (MapDataSet *dataSet : *_save->getMapDataSets())
	{
		const std::vector<RuleFirstPerson::Palm> *palms = firstPerson.getPalms(dataSet->getName());
		if (!palms || !done.insert(dataSet).second) continue;
		for (const RuleFirstPerson::Palm &palm : *palms)
		{
			if (std::max({ palm.crown, palm.south, palm.east }) >= (int)dataSet->getSize()) continue;
			Crown crown;
			crown.parts[0] = dataSet->getObject(palm.crown);
			crown.parts[1] = dataSet->getObject(palm.south);
			crown.parts[2] = dataSet->getObject(palm.east);
			bool usable = true;
			const VoxelModel *own[3] = {};
			for (int which = 0; which < 3 && usable; ++which)
			{
				const MapData *mapData = crown.parts[which];
				const Frames &frames = getFrames(mapData);
				usable = mapData->getObjectType() == O_OBJECT && !frames.animated;
				if (!usable) break;
				// (as snapshotTile shows it on a tile with no floor under it, as a crown's are: leafy where it is foliage)
				own[which] = getModel(mapData, frames.sprite[0], false);
				if (own[which]->foliage) own[which] = leafyModel(mapData, frames.sprite[0]);
			}
			if (!usable) continue;
			for (auto &models : crown.models) std::fill(models, models + 8, nullptr);
			// For each set of the three that may stand (bits as in PalmPart::models):
			for (int standing = 1; standing < 8; ++standing)
			{
				// The standing parts' voxels together.
				std::vector<Uint8> grid((size_t)Grid * Grid * Layers, 0);
				auto at = [&](int x, int y, int z) -> Uint8 & { return grid[((size_t)z * Grid + y) * Grid + x]; };
				for (int which = 0; which < 3; ++which)
					if ((standing >> which) & 1)
						for (int z = 0; z < Layers; ++z)
							for (int y = 0; y < Position::TileXY; ++y)
								for (int x = 0; x < Position::TileXY; ++x)
									if (own[which]->color[z][y][x]) at(corner[which][0] + x, corner[which][1] + y, z) = own[which]->color[z][y][x];
				// Turned a quarter, a half and three quarters round the trunk's axis (the middle tile's centre).
				const std::vector<Uint8> art = grid;
				for (int z = 0; z < Layers; ++z)
					for (int y = 0; y < Grid; ++y)
						for (int x = 0; x < Grid; ++x)
						{
							const Uint8 color = art[((size_t)z * Grid + y) * Grid + x];
							if (!color) continue;
							const int turned[3][2] = { { Grid - 1 - y, x }, { Grid - 1 - x, Grid - 1 - y }, { y, Grid - 1 - x } };
							for (const auto &to : turned)
								if (!at(to[0], to[1], z)) at(to[0], to[1], z) = color;
						}
				// Each frond joined to the crown's middle: the pieces (voxels touching, edges and corners too) that reach no voxel
				// within PalmCoreHalf of the axis, each from its voxel nearest the axis to the middle's voxel nearest that.
				std::vector<int> piece(grid.size(), -1);
				std::vector<int> stack;
				std::vector<std::array<int, 3>> core;
				const float axis = Grid / 2.0f - 0.5f;
				auto inCore = [&](int x, int y) { return std::abs(x - axis) <= PalmCoreHalf && std::abs(y - axis) <= PalmCoreHalf; };
				for (int z = 0; z < Layers; ++z)
					for (int y = 0; y < Grid; ++y)
						for (int x = 0; x < Grid; ++x)
							if (at(x, y, z) && inCore(x, y)) core.push_back({ x, y, z });
				int pieces = 0;
				for (size_t start = 0; start < grid.size() && !core.empty(); ++start)
				{
					if (!grid[start] || piece[start] >= 0) continue;
					// (the piece, and whether it reaches the middle; its voxel nearest the axis, the highest of the nearest)
					bool reaches = false;
					int nearest[3] = { 0, 0, -1 };
					float nearestDistance = 1e9f;
					piece[start] = pieces;
					stack.assign(1, (int)start);
					while (!stack.empty())
					{
						const int cell = stack.back();
						stack.pop_back();
						const int x = cell % Grid, y = (cell / Grid) % Grid, z = cell / (Grid * Grid);
						reaches = reaches || inCore(x, y);
						const float distance = (x - axis) * (x - axis) + (y - axis) * (y - axis);
						if (distance < nearestDistance || (distance == nearestDistance && z > nearest[2]))
						{
							nearestDistance = distance;
							nearest[0] = x; nearest[1] = y; nearest[2] = z;
						}
						for (int dz = -1; dz <= 1; ++dz)
							for (int dy = -1; dy <= 1; ++dy)
								for (int dx = -1; dx <= 1; ++dx)
								{
									const int nx = x + dx, ny = y + dy, nz = z + dz;
									if (nx < 0 || ny < 0 || nz < 0 || nx >= Grid || ny >= Grid || nz >= Layers) continue;
									const size_t next = ((size_t)nz * Grid + ny) * Grid + nx;
									if (!grid[next] || piece[next] >= 0) continue;
									piece[next] = pieces;
									stack.push_back((int)next);
								}
					}
					++pieces;
					if (reaches) continue;
					const std::array<int, 3> *to = nullptr;
					int toDistance = INT_MAX;
					for (const auto &voxel : core)
					{
						const int dx = voxel[0] - nearest[0], dy = voxel[1] - nearest[1], dz = voxel[2] - nearest[2];
						if (dx * dx + dy * dy + dz * dz < toDistance) { toDistance = dx * dx + dy * dy + dz * dz; to = &voxel; }
					}
					const Uint8 frond = at(nearest[0], nearest[1], nearest[2]);
					const Uint8 stem = (Uint8)((frond & 0xF0) | std::min(15, (frond & 15) + PalmStemDarker));
					const int steps = std::max({ std::abs((*to)[0] - nearest[0]), std::abs((*to)[1] - nearest[1]), std::abs((*to)[2] - nearest[2]) });
					for (int step = 1; step < steps; ++step)
					{
						const int x = nearest[0] + (int)std::lround(((*to)[0] - nearest[0]) * (double)step / steps);
						const int y = nearest[1] + (int)std::lround(((*to)[1] - nearest[1]) * (double)step / steps);
						const int z = nearest[2] + (int)std::lround(((*to)[2] - nearest[2]) * (double)step / steps);
						if (!at(x, y, z)) at(x, y, z) = stem;
					}
				}
				// The five tiles' models.
				const Surface *sprite = crown.parts[0]->getDataset()->getSurfaceset()->getFrame(getFrames(crown.parts[0]).sprite[0]);
				for (int which = 0; which < 5; ++which)
				{
					VoxelModel &model = _palmModels.emplace_back();
					clearModel(model);
					for (int z = 0; z < Layers; ++z)
						for (int y = 0; y < Position::TileXY; ++y)
							for (int x = 0; x < Position::TileXY; ++x)
							{
								const Uint8 color = at(corner[which][0] + x, corner[which][1] + y, z);
								if (!color) continue;
								model.color[z][y][x] = color;
								model.empty = false;
								const int place[3] = { x, y, z };
								for (int axisIndex = 0; axisIndex < 3; ++axisIndex)
								{
									model.min[axisIndex] = std::min<int>(model.min[axisIndex], place[axisIndex]);
									model.max[axisIndex] = std::max<int>(model.max[axisIndex], place[axisIndex]);
								}
							}
					colorHiddenSides(model, sprite);
					crown.models[which][standing] = &model;
				}
			}
			crowns.push_back(crown);
		}
	}
	if (crowns.empty()) return;
	// The palms standing on the map: each crown's middle with its fronds south and east of it.
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	auto objectAt = [&](int x, int y, int z) -> const MapData* {
		if (x < 0 || y < 0 || x >= mapSizeX || y >= mapSizeY) return nullptr;
		const Tile *tile = _save->getTile(Position(x, y, z));
		return tile ? tile->getMapData(O_OBJECT) : nullptr;
	};
	int placed = 0;
	for (int z = 0; z < mapSizeZ; ++z)
		for (int y = 0; y < mapSizeY; ++y)
			for (int x = 0; x < mapSizeX; ++x)
			{
				const MapData *middle = objectAt(x, y, z);
				if (!middle) continue;
				for (const Crown &crown : crowns)
				{
					if (middle != crown.parts[0] || objectAt(x, y + 1, z) != crown.parts[1] || objectAt(x + 1, y, z) != crown.parts[2]) continue;
					const int tiles[5][2] = { { x, y }, { x, y + 1 }, { x + 1, y }, { x, y - 1 }, { x - 1, y } };
					PalmPart part;
					for (int which = 0; which < 3; ++which)
					{
						part.tiles[which] = (z * mapSizeY + tiles[which][1]) * mapSizeX + tiles[which][0];
						part.parts[which] = crown.parts[which];
					}
					for (int which = 0; which < 5; ++which)
					{
						const int tileX = tiles[which][0], tileY = tiles[which][1];
						if (tileX < 0 || tileY < 0 || tileX >= mapSizeX || tileY >= mapSizeY) continue;
						const int index = (z * mapSizeY + tileY) * mapSizeX + tileX;
						part.own = which < 3 ? crown.parts[which] : nullptr;
						std::copy(crown.models[which], crown.models[which] + 8, part.models);
						// (north and west: a tile with an object of its own keeps it, and another palm's part stays that palm's)
						if ((which >= 3 && objectAt(tileX, tileY, z)) || crown.models[which][7]->empty || _palmParts.count(index)) continue;
						_palmParts[index] = part;
					}
					++placed;
					break;
				}
			}
	if (placed)
	{
		Log(LOG_INFO) << "OpenXcom3D: " << placed << " palms' crowns turned to all four sides of their trunks";
	}
}

/**
 * Two-sided signs (the owner, of a player's report, GitHub issue #300: Final Mod Pack's "WINO" billboard on its wooden posts
 * read back to front from behind, "flip them so it reads normally on that side"): walls a map sets in a tile's object place
 * (a wall's record there: the billboard hangs its two over the posts, see the mod's `overWalls:`), not animated. The face
 * the art never shows took the row of the face it shows (see colorHiddenSides), so from behind the picture was its mirror
 * image, the whole sign back to front. Now it reads as from the front: each tile's back shows, the other way round, the
 * front of the tile as far from the sign's other end, the sign being the run of such walls side by side whose records follow
 * one another as the map shows them from the left (a west wall's run northwards, seen from the east; a north wall's
 * eastwards); a sign of one tile its own front. Its walls' voxels, and so shots and sight, as they were: only the colours
 * of that face. Each view its own, made once a battle after the models (see snapshotTile, which shows them while the sign's
 * records stand where they were).
 */
void FirstPersonView::buildSignBacks()
{
	_signBacks.clear();
	_signBackModels.clear();
	if (!_save || !_game) return;
	std::map<const MapData*, int> recordOf;
	for (MapDataSet *dataSet : *_save->getMapDataSets())
		for (size_t record = 0; record < dataSet->getSize(); ++record) recordOf.emplace(dataSet->getObject(record), (int)record);
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	// (a wall in a tile's object place, not animated: its record; else null)
	auto signAt = [&](int x, int y, int z) -> const MapData* {
		if (x < 0 || y < 0 || x >= mapSizeX || y >= mapSizeY) return nullptr;
		const MapData *object = _save->getTile(Position(x, y, z))->getMapData(O_OBJECT);
		if (!object || (object->getObjectType() != O_WESTWALL && object->getObjectType() != O_NORTHWALL) || getFrames(object).animated) return nullptr;
		return object;
	};
	// (the right one's record follows the left one's, of the same kind and data set)
	auto follows = [&](const MapData *left, const MapData *right) {
		const auto a = recordOf.find(left), b = recordOf.find(right);
		return left->getObjectType() == right->getObjectType() && left->getDataset() == right->getDataset() && a != recordOf.end()
			&& b != recordOf.end() && b->second == a->second + 1;
	};
	int made = 0;
	for (int z = 0; z < mapSizeZ; ++z)
		for (int y = 0; y < mapSizeY; ++y)
			for (int x = 0; x < mapSizeX; ++x)
			{
				const MapData *first = signAt(x, y, z);
				if (!first) continue;
				const bool west = first->getObjectType() == O_WESTWALL;
				const int stepX = west ? 0 : 1, stepY = west ? -1 : 0; // (from the left to the right, as the map shows it)
				const MapData *left = signAt(x - stepX, y - stepY, z);
				if (left && follows(left, first)) continue; // (not the sign's first tile)
				std::vector<std::pair<int, const MapData*>> sign;
				for (int atX = x, atY = y; ; atX += stepX, atY += stepY)
				{
					const MapData *at = signAt(atX, atY, z);
					if (!at || (!sign.empty() && !follows(sign.back().second, at))) break;
					sign.emplace_back((z * mapSizeY + atY) * mapSizeX + atX, at);
				}
				const size_t count = sign.size();
				for (size_t i = 0; i < count; ++i)
				{
					const auto &own = sign[i], &partner = sign[count - 1 - i];
					const VoxelModel *plain = getModel(own.second, getFrames(own.second).sprite[0], false);
					const VoxelModel *front = getModel(partner.second, getFrames(partner.second).sprite[0], false);
					if (plain->empty || plain->ghostly || front->empty) continue;
					VoxelModel &model = _signBackModels.emplace_back(*plain);
					for (int voxelZ = 0; voxelZ < Position::TileZ; ++voxelZ)
						for (int along = 0; along < Position::TileXY; ++along)
						{
							// (seen from behind, its left end on the left: the front's row the other way round)
							const Uint8 color = west ? front->east[voxelZ][Position::TileXY - 1 - along] : front->south[voxelZ][Position::TileXY - 1 - along];
							if (!color) continue;
							if (west) model.east[voxelZ][along] = color;
							else model.south[voxelZ][along] = color;
						}
					_signBacks[own.first] = { own.second, partner.first, partner.second, plain, &model };
					++made;
				}
			}
	if (made)
	{
		Log(LOG_INFO) << "OpenXcom3D: " << made << " tiles of two-sided signs read the right way round from behind";
	}
}

/**
 * A model mirrored along an axis (see buildCraftCopies): its voxels, glass and open faces, its view from above and from the
 * side the art shows; made once per model and axis.
 */
const FirstPersonView::VoxelModel *FirstPersonView::craftFlipped(const VoxelModel *model, int axis)
{
	if (!model || model->empty) return nullptr;
	const auto known = _craftFlipped.find({ model, axis });
	if (known != _craftFlipped.end()) return known->second;
	_craftCopyModels.emplace_back();
	FlippedModel &made = _craftCopyModels.back();
	VoxelModel &flipped = made.model;
	flipped = *model;
	auto reversed = [](Uint16 bits) { Uint16 out = 0; for (int bit = 0; bit < 16; ++bit) if (bits & (1 << bit)) out |= (Uint16)(1 << (15 - bit)); return out; };
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
				flipped.color[z][y][x] = axis == 0 ? model->color[z][y][15 - x] : model->color[z][15 - y][x];
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
		{
			flipped.glass[z][y] = axis == 0 ? reversed(model->glass[z][y]) : model->glass[z][15 - y];
			flipped.lookOnly[z][y] = axis == 0 ? reversed(model->lookOnly[z][y]) : model->lookOnly[z][15 - y];
			flipped.clear[z][y] = axis == 0 ? reversed(model->clear[z][y]) : model->clear[z][15 - y];
		}
	flipped.min[axis] = (Uint8)(15 - model->max[axis]);
	flipped.max[axis] = (Uint8)(15 - model->min[axis]);
	for (int y = 0; y < 16; ++y)
		for (int x = 0; x < 16; ++x) flipped.plan[y][x] = axis == 0 ? model->plan[y][15 - x] : model->plan[15 - y][x];
	// (the side the art shows across the axis: now the side that was hidden, as the flipped voxels show it; the other side
	// as it was, mirrored)
	for (int z = 0; z < 24; ++z)
		for (int along = 0; along < 16; ++along)
		{
			if (axis == 0)
			{
				Uint8 seen = 0;
				for (int x = 15; x >= 0 && !seen; --x) seen = flipped.color[z][along][x];
				flipped.east[z][along] = seen;
				flipped.south[z][along] = model->south[z][15 - along];
			}
			else
			{
				Uint8 seen = 0;
				for (int y = 15; y >= 0 && !seen; --y) seen = flipped.color[z][y][along];
				flipped.south[z][along] = seen;
				flipped.east[z][along] = model->east[z][15 - along];
			}
		}
	if (model->glowCount) flipped.glow[axis] = 16.0f - model->glow[axis]; // (an average of voxels' middles, x + 0.5)
	if (model->exposed)
	{
		// (open faces, a bit each: +x -x +y -y +z -z; across the axis the two swap)
		made.exposed.resize(24 * 16 * 16);
		const int shift = axis * 2;
		for (int z = 0; z < 24; ++z)
			for (int y = 0; y < 16; ++y)
				for (int x = 0; x < 16; ++x)
				{
					const Uint8 faces = axis == 0 ? model->exposed[z][y][15 - x] : model->exposed[z][15 - y][x];
					const Uint8 pair = (Uint8)((faces >> shift) & 3);
					made.exposed[(z * 16 + y) * 16 + x] = (Uint8)((faces & ~(3 << shift)) | (((pair & 1) << 1 | (pair >> 1)) << shift));
				}
		flipped.exposed = reinterpret_cast<const Uint8 (*)[16][16]>(made.exposed.data());
	}
	if (model->lit)
	{
		made.lit.resize(24 * 16);
		for (int z = 0; z < 24; ++z)
			for (int y = 0; y < 16; ++y) made.lit[z * 16 + y] = axis == 0 ? reversed(model->lit[z][y]) : model->lit[z][15 - y];
		flipped.lit = reinterpret_cast<const Uint16 (*)[16]>(made.lit.data());
	}
	flipped.frameOf = nullptr;
	flipped.ghost = model->ghost ? craftFlipped(model->ghost, axis) : nullptr;
	_craftFlipped[{ model, axis }] = &flipped;
	return &flipped;
}

/**
 * One of a craft copy's tile's own models in its twin's mirrored colours (see buildCraftCopies): its voxels, its glass,
 * its open faces, its lights, all as they are (the game's shape). A voxel with a face open toward the mirror line keeps its
 * own colour: the art shows the hidden half's walls looking into the craft, its cabin as the map paints it; every other one
 * takes the colour the mirrored half shows through the faces it shows (see below; the owner: "But try to make it
 * beautiful"). The sides it is seen from (above, east, south) as the voxels seen there now are.
 * @param own The tile's own model (null: none, and none is drawn).
 * @param mirrored The twin's parts mirrored, in one.
 * @param axis The mirror axis (0 east-west, 1 north-south).
 * @param skin Where the craft's outer skin on the hidden side lies in the tile: [z][across] the position along the axis, -1
 *        none (it takes the mirrored model's skin colour on its row); null: none known.
 * @param edges The tile's voxels, the tiles beside it against its edges, and the craft's ends on its rows along its length.
 * @return The recoloured model, or own as it is.
 */
const FirstPersonView::VoxelModel *FirstPersonView::craftRecoloured(const VoxelModel *own, const VoxelModel *mirrored, int axis, const Sint8 (*skin)[16], const CraftEdges &edges)
{
	if (!own || own->empty || !mirrored) return own;
	_craftCopyModels.emplace_back();
	FlippedModel &made = _craftCopyModels.back();
	VoxelModel &model = made.model;
	model = *own;
	// The faces by number: 0 east (+x), 1 west, 2 south (+y), 3 north, 4 up (+z), 5 down; a step out through each.
	static const int FaceStep[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
	// (a face of the tile's own voxel is open where nothing of the tile, nor of the tile next to it, lies against it)
	auto openFace = [&edges](int x, int y, int z, int face) {
		const int nx = x + FaceStep[face][0], ny = y + FaceStep[face][1], nz = z + FaceStep[face][2];
		if (nx >= 0 && nx < 16 && ny >= 0 && ny < 16 && nz >= 0 && nz < 24) return !edges.filled[nz][ny][nx];
		switch (face)
		{
		case 0: return !edges.east[z][y];
		case 1: return !edges.west[z][y];
		case 2: return !edges.south[z][x];
		case 3: return !edges.north[z][x];
		case 4: return !edges.above[y][x];
		default: return !edges.below[y][x];
		}
	};
	// (the mirrored half's surface seen through the same face: the nearest of its voxels on the line through one along the
	// face's way whose face that way is open, on the line itself, else on a line beside it; 0: none in the tile)
	auto mirroredSurface = [mirrored](int x, int y, int z, int face, int reach) -> Uint8 {
		const int dimension = face / 2, size = dimension == 2 ? 24 : 16;
		static const int Beside[5][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (const auto &beside : Beside)
		{
			int at[3] = { x, y, z };
			at[(dimension + 1) % 3] += beside[0];
			at[(dimension + 2) % 3] += beside[1];
			if (at[0] < 0 || at[0] > 15 || at[1] < 0 || at[1] > 15 || at[2] < 0 || at[2] > 23) continue;
			const int from = at[dimension];
			for (int distance = 0; distance <= reach && distance < size; ++distance)
				for (const int sign : { 1, -1 })
				{
					if (distance == 0 && sign < 0) continue;
					at[dimension] = from + sign * distance;
					if (at[dimension] < 0 || at[dimension] >= size) continue;
					const Uint8 color = mirrored->color[at[2]][at[1]][at[0]];
					if (!color) continue;
					const int nx = at[0] + FaceStep[face][0], ny = at[1] + FaceStep[face][1], nz = at[2] + FaceStep[face][2];
					if (nx < 0 || nx > 15 || ny < 0 || ny > 15 || nz < 0 || nz > 23 || !mirrored->color[nz][ny][nx]) return color;
				}
		}
		return 0;
	};
	// (the nearest mirrored voxel along the axis from one, on its row or a row or two up or down; 0: none in the tile)
	auto nearestMirrored = [mirrored, axis](int x, int y, int z) -> Uint8 {
		static const int RowsUpDown[] = { 0, -1, 1, -2, 2 };
		for (int distance = 1; distance < 16; ++distance)
			for (const int up : RowsUpDown)
			{
				const int atZ = z + up;
				if (atZ < 0 || atZ > 23) continue;
				for (const int side : { -distance, distance })
				{
					const int atX = axis == 0 ? x + side : x, atY = axis == 0 ? y : y + side;
					if (atX < 0 || atX > 15 || atY < 0 || atY > 15) continue;
					if (const Uint8 color = mirrored->color[atZ][atY][atX]) return color;
				}
			}
		return 0;
	};
	// (a face along the craft's length at its end: the voxel is the craft's last on its row that way; the nose's front, the
	// tail's back; not a cabin wall's end at a doorway, the craft going on past it)
	auto openToAir = [&edges, axis](int x, int y, int z, int face) {
		const int along = axis == 0 ? x : y, across = axis == 0 ? y : x;
		return FaceStep[face][1 - axis] > 0 ? across == edges.lengthLast[z][along] : across == edges.lengthFirst[z][along];
	};
	// Each voxel with a face turned to the mirror line open (east across x, south across y) keeps its own paint: what the art
	// shows of the hidden half's walls looking into the craft, its cabin as the map paints it (the Skyranger's slats, the
	// Avenger's beige; the owner: "beautiful outer shell but keep the interior also"), its outer face showing the shell
	// opposite all the same (see mirroredColor); unless it also shows a face along the craft's length to the air (the nose's
	// front seen head-on: the owner, "Skyranger symmetry"). Every other voxel takes the colour the mirrored half shows through
	// a face it shows: a voxel of the outer side (its side, and a step's top) as the mirrored outer skin on its row (the colour
	// the side gets from the shell opposite: the shown half's steps show one colour on both; the cockpit's side had light
	// streaks, its steps' tops in the canopy's colour), else the top as the mirrored top, else the faces along the length as
	// the mirrored ones, else the bottom as the mirrored bottom, each sought near the voxel only (a farther one is another
	// part of the hull). A voxel that shows nothing found so (inside the hull) takes the mirrored voxel's colour there, else
	// the nearest along the axis.
	const int inside = axis == 0 ? 0 : 2, outside = inside + 1, lengthFaces[2] = { axis == 0 ? 2 : 0, axis == 0 ? 3 : 1 };
	bool changed = false;
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				if (!own->color[z][y][x]) continue;
				bool open[6], atEnd[2];
				for (int face = 0; face < 6; ++face) open[face] = openFace(x, y, z, face);
				for (int length = 0; length < 2; ++length) atEnd[length] = open[lengthFaces[length]] && openToAir(x, y, z, lengthFaces[length]);
				if (open[inside] && !atEnd[0] && !atEnd[1]) continue; // (the cabin's paint, kept)
				Uint8 color = 0;
				for (int length = 0; length < 2 && !color; ++length)
					if (atEnd[length]) color = mirroredSurface(x, y, z, lengthFaces[length], 6);
				// An exposed ledge above a decal needs paint from its own height.
				// Searching down for a top face first smeared the Skyranger's X over the shoulder.
				if (!color && (open[outside] || (edges.decal && open[4])))
					color = mirroredSurface(x, y, z, outside, 8);
				if (!color && open[4]) color = mirroredSurface(x, y, z, 4, 4);
				for (int length = 0; length < 2 && !color; ++length)
					if (open[lengthFaces[length]]) color = mirroredSurface(x, y, z, lengthFaces[length], 6);
				if (!color && open[5]) color = mirroredSurface(x, y, z, 5, 4);
				if (!color) color = mirrored->color[z][y][x];
				if (!color) color = nearestMirrored(x, y, z);
				if (color && color != own->color[z][y][x])
				{
					model.color[z][y][x] = color;
					changed = true;
				}
			}
	if (!changed)
	{
		_craftCopyModels.pop_back();
		return own;
	}
	// (the colour a side shows: the first voxel seen from there, as it is now)
	for (int z = 0; z < 24; ++z)
		for (int along = 0; along < 16; ++along)
		{
			for (int x = 15; x >= 0; --x)
				if (own->color[z][along][x]) { if (model.color[z][along][x] != own->color[z][along][x]) model.east[z][along] = model.color[z][along][x]; break; }
			for (int y = 15; y >= 0; --y)
				if (own->color[z][y][along]) { if (model.color[z][y][along] != own->color[z][y][along]) model.south[z][along] = model.color[z][y][along]; break; }
		}
	for (int y = 0; y < 16; ++y)
		for (int x = 0; x < 16; ++x)
			for (int z = 23; z >= 0; --z)
				if (own->color[z][y][x]) { if (model.color[z][y][x] != own->color[z][y][x]) model.plan[y][x] = model.color[z][y][x]; break; }
	// (the hidden side's face, where the shell opposite lends nothing (its colour too dark to borrow, see mirroredColor), shows
	// the row as seen from the shown side: on the hidden side's outer skin that is the skin's new colour, not the cabin's paint
	// behind it, which the art shows and the voxels inside keep)
	if (skin)
		for (int z = 0; z < 24; ++z)
			for (int across = 0; across < 16; ++across)
			{
				const int along = skin[z][across];
				if (along < 0) continue;
				const Uint8 skinColor = axis == 0 ? model.color[z][across][along] : model.color[z][along][across];
				const Uint8 ownColor = axis == 0 ? own->color[z][across][along] : own->color[z][along][across];
				if (!skinColor || skinColor == ownColor) continue;
				if (axis == 0) model.east[z][across] = skinColor;
				else model.south[z][across] = skinColor;
			}
	model.frameOf = nullptr;
	return &model;
}

/**
 * Two models in one (see buildCraftCopies: a twin's wall that lands in the object's place): the first's voxels, and the
 * second's where the first has none; the open faces worked out again where either had them.
 */
const FirstPersonView::VoxelModel *FirstPersonView::craftMerged(const VoxelModel *first, const VoxelModel *second)
{
	if (!second) return first;
	if (!first) return second;
	const auto known = _craftMerged.find({ first, second });
	if (known != _craftMerged.end()) return known->second;
	_craftCopyModels.emplace_back();
	FlippedModel &made = _craftCopyModels.back();
	VoxelModel &merged = made.model;
	merged = *first;
	for (int z = 0; z < 24; ++z)
		for (int y = 0; y < 16; ++y)
		{
			for (int x = 0; x < 16; ++x)
				if (!merged.color[z][y][x]) merged.color[z][y][x] = second->color[z][y][x];
			merged.glass[z][y] |= second->glass[z][y];
			merged.lookOnly[z][y] |= second->lookOnly[z][y];
			merged.clear[z][y] |= second->clear[z][y];
			if (!merged.east[z][y]) merged.east[z][y] = second->east[z][y];
			if (!merged.south[z][y]) merged.south[z][y] = second->south[z][y];
		}
	for (int y = 0; y < 16; ++y)
		for (int x = 0; x < 16; ++x)
			if (!merged.plan[y][x]) merged.plan[y][x] = second->plan[y][x];
	for (int axis = 0; axis < 3; ++axis)
	{
		merged.min[axis] = std::min(first->min[axis], second->min[axis]);
		merged.max[axis] = std::max(first->max[axis], second->max[axis]);
	}
	merged.empty = false;
	if (first->exposed || second->exposed)
	{
		made.exposed.assign(24 * 16 * 16, 0);
		auto solid = [&](int x, int y, int z) { return x < 0 || y < 0 || z < 0 || x > 15 || y > 15 || z > 23 || merged.color[z][y][x] != 0; }; // (past the tile's edge: closed, as buildUfoModel has it)
		for (int z = 0; z < 24; ++z)
			for (int y = 0; y < 16; ++y)
				for (int x = 0; x < 16; ++x)
				{
					if (!merged.color[z][y][x]) continue;
					made.exposed[(z * 16 + y) * 16 + x] = (Uint8)((!solid(x + 1, y, z) ? 1 : 0) | (!solid(x - 1, y, z) ? 2 : 0) | (!solid(x, y + 1, z) ? 4 : 0)
						| (!solid(x, y - 1, z) ? 8 : 0) | (!solid(x, y, z + 1) ? 16 : 0) | (!solid(x, y, z - 1) ? 32 : 0));
				}
		merged.exposed = reinterpret_cast<const Uint8 (*)[16][16]>(made.exposed.data());
	}
	merged.frameOf = nullptr;
	_craftMerged[{ first, second }] = &merged;
	return &merged;
}

/**
 * Gets the colour of whatever is solid at a world voxel in this frame's tile snapshot (so what
 * has been blown away since the battle began is gone).
 * @param worldX Voxel position east, from the map's west edge (16 per tile).
 * @param worldY Voxel position south, from the map's north edge (16 per tile).
 * @param worldZ Voxel height, from the bottom of the map (24 per level).
 * @param nextFrame Read an animated part's next frame instead (a pixel already dissolved into it).
 * @param onlyPart Only this tile part counts (0 floor, 1 west wall, 2 north wall, 3 object); -1 any.
 * @param noWaysThrough A wall one goes through (a door, a curtain: VoxelModel::wayThrough) doesn't count.
 * @return The palette colour, 0 if nothing is there or the voxel is outside the map.
 */
Uint8 FirstPersonView::voxelColorAt(int worldX, int worldY, int worldZ, bool nextFrame, int onlyPart, bool noWaysThrough) const
{
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	if (worldX < 0 || worldY < 0 || worldZ < 0 || worldX >= mapSizeX * 16 || worldY >= mapSizeY * 16 || worldZ >= mapSizeZ * 24) return 0;
	// The first of the tile's parts that is solid at that voxel gives the colour (from the
	// part's next frame if asked and it has one).
	const TileView &tileView = _tileViews[((worldZ / 24) * mapSizeY + worldY / 16) * mapSizeX + worldX / 16];
	for (int part = 0; part < 4; ++part)
	{
		if (onlyPart >= 0 && part != onlyPart) continue;
		const VoxelModel *model = nextFrame && tileView.next[part] ? tileView.next[part] : tileView.part[part];
		if (model && noWaysThrough && model->wayThrough) continue;
		const Uint8 color = model ? model->color[worldZ % 24][worldY % 16][worldX % 16] : 0;
		if (color) return color;
	}
	return 0;
}

/**
 * Gets the colour a craft's hidden side should show, mirrored from the side the art does show.
 * For a face looking west (axis 0) or north (axis 1) it is the colour of the surface across the
 * craft's middle on the same row of voxels: for the craft's outer skin, the outer skin opposite;
 * for anything inside, the open east / south face nearest the mirrored spot (walls differ in
 * thickness, so the exact mirrored voxel may be inside a wall or in the air). A row with
 * nothing there borrows from the rows next to it. See findMirrors for the data it reads.
 * Two things are never borrowed: black (the art outlines a hull's edge in black, which made
 * black stripes on the inside of a UFO's stepped walls), and, inside the craft, the colour of
 * another kind of tile part (a craft's insides aren't quite symmetric: a wall took the
 * texture of the gore tubes standing opposite it in the Harvester). Then the face shows its
 * own row's colour instead (see shadeHit).
 * @param hit Where a ray hit a tile part.
 * @param axis 0 to mirror east-west, 1 to mirror north-south.
 * @param skinOnly Only answer for the craft's outer skin (0 for anything inside).
 * @param nextFrame Borrow from animated parts' next frames (a pixel already dissolved into them).
 * @param ownSkin Set if the colour is for the outer skin of one of our own crafts (its face then shows it, whatever the
 *        voxel shows on its other faces: see shadeHit), else cleared; null: not asked.
 * @return The mirrored colour; 0 if the hit is not on a craft, the craft doesn't mirror that
 *         way, or no row nearby has anything to borrow. On our own craft that doesn't mirror that way: outside, its hull's
 *         colour (see findMirrors), inside the paint straight across; 0 where the face keeps its own (GitHub issue #300).
 */
Uint8 FirstPersonView::mirroredColor(const Hit &hit, int axis, bool skinOnly, bool nextFrame, bool *ownSkin) const
{
	if (ownSkin) *ownSkin = false;
	// Which craft is the hit tile part of, and does that craft mirror along this axis?
	const int craftId = _mirrorOfTile.empty() ? -1 : _mirrorOfTile[hit.tile];
	// (our own craft that doesn't mirror this way: its outside its hull, its inside the inside, see below)
	const bool hullAlone = craftId >= 0 && !_mirrors[craftId].symmetric[axis] && _mirrors[craftId].ownCraft && _mirrors[craftId].hull
		&& !_mirrors[craftId].farEnd[axis].empty();
	if (craftId < 0 || (!_mirrors[craftId].symmetric[axis] && !hullAlone))
	{
		return 0;
	}
	// A wall one goes through (a door, a curtain) keeps its own look on both its faces: it says
	// "this way" from either side (a player, GitHub issue #156: a curtain was a curtain on one side
	// only, the other the wall's opposite).
	if (hit.part >= 0)
	{
		const VoxelModel *own = _tileViews[hit.tile].part[hit.part];
		if (own && own->wayThrough) return 0;
	}
	const Mirror &mirror = _mirrors[craftId];

	// The hit voxel in world voxels, and its row: position across the axis and height, both
	// counted from the craft's box corner.
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY();
	int worldVoxel[3] = {
		(hit.tile % mapSizeX) * 16 + hit.voxel[0],
		((hit.tile / mapSizeX) % mapSizeY) * 16 + hit.voxel[1],
		(hit.tile / (mapSizeX * mapSizeY)) * 24 + hit.voxel[2] };
	const int acrossPos = worldVoxel[1 - axis] - mirror.lo[1 - axis], upPos = worldVoxel[2] - mirror.lo[2],
		acrossSize = mirror.size[1 - axis];
	if (acrossPos < 0 || acrossPos >= acrossSize || upPos < 0 || upPos >= mirror.size[2])
	{
		return 0;
	}

	// Is the hit voxel the craft's outer skin (the first voxel of its row from the west / north)?
	const int skin = mirror.outer[axis][upPos * acrossSize + acrossPos];
	const bool oppositeDoor = !mirror.ownCraft && skin == -2 - worldVoxel[axis];
	const bool onSkin = skin == worldVoxel[axis] || oppositeDoor;
	if (skinOnly && !onSkin)
	{
		return 0;
	}

	// Where the hit voxel lands mirrored across the craft's middle, along the axis.
	const int mirroredPos = mirror.sum[axis] - worldVoxel[axis];

	// Black, to the eye (darker than 14 of 255), in the view's palette.
	const SDL_Color *palette = getPalette();
	auto isBlack = [palette](Uint8 color) { return palette && palette[color].r * 299 + palette[color].g * 587 + palette[color].b * 114 < 14000; };

	// Our own craft that doesn't mirror this way (the Avenger's back, the Lightning's west end): no shown side across the
	// craft to borrow from, and each face took its own row's paint seen from the other side, the cargo bay's lilac on the
	// outside (a tester, GitHub issue #300). The owner: "outside hull, inside should reflect inside".
	if (hullAlone)
	{
		if (skinOnly || hit.part < 0) return 0;
		// (a way in on the outside, the ramp: its own look, see findMirrors)
		if (skin == -2 - worldVoxel[axis]) return 0;
		const TileView &tileView = _tileViews[hit.tile];
		const VoxelModel *own = tileView.part[hit.part];
		if (!own) return 0;
		// Inside: a face looking into the craft's cabin, the space straight in front of it a floor of the craft under a roof of
		// the craft (a voxel of a floor of the craft under that very spot and of one over it: a diagonal hull's tile is half
		// outside, its plates triangles, and the space under a wing has no floor) up to the face it looks at, or for at least
		// CraftCabinDepth voxels with none met (less is the lip of a plate jutting out past a diagonal wall: the Lightning's
		// corners); else that space is the outside, or a notch of it between the craft's parts. Inside, it shows the paint of what
		// it looks at, the face straight across no further than CraftAcrossReach, as a house's wall shows the paint of the room
		// it looks into (see Wall paint); with nothing there, or a door's or curtain's look, or black, its own paint.
		const int tilesPerLevel = mapSizeX * mapSizeY;
		int across[3] = { worldVoxel[0], worldVoxel[1], worldVoxel[2] };
		int depth = 0;
		for (; depth < CraftAcrossReach; ++depth)
		{
			--across[axis];
			if (across[axis] < mirror.lo[axis]) break;
			const int acrossTile = ((across[2] / 24) * mapSizeY + across[1] / 16) * mapSizeX + across[0] / 16;
			if (_mirrorOfTile[acrossTile] != craftId) break;
			if (voxelColorAt(across[0], across[1], across[2], nextFrame, -1, false))
			{
				const Uint8 color = voxelColorAt(across[0], across[1], across[2], nextFrame, -1, true);
				if (!color || isBlack(color)) return 0;
				if (ownSkin) *ownSkin = true;
				return color;
			}
			const VoxelModel *floorUnder = _tileViews[acrossTile].part[O_FLOOR];
			bool roofed = false;
			if (floorUnder && !floorUnder->empty && floorUnder->plan[across[1] % 16][across[0] % 16] != 0)
			{
				for (int above = acrossTile + tilesPerLevel; above < (int)_tileViews.size() && !roofed; above += tilesPerLevel)
				{
					const VoxelModel *roof = _mirrorOfTile[above] == craftId ? _tileViews[above].part[O_FLOOR] : nullptr;
					roofed = roof && !roof->empty && roof->plan[across[1] % 16][across[0] % 16] != 0;
				}
			}
			if (!roofed) break;
		}
		if (depth >= CraftCabinDepth) return 0;
		// Outside: the hull's colour, but for paint of the hull's own colour group
		// (its grey detail), a part that shines, and paint from the craft's outside on the other side (a part whose row ends on
		// the craft's skin there: an engine's glow on its back); the ways in keep theirs (see findMirrors).
		const int voxelX = hit.voxel[0], voxelY = hit.voxel[1], voxelZ = hit.voxel[2];
		const bool ownAllRound = own->exposed && (own->exposed[voxelZ][voxelY][voxelX] & 0x15);
		const Uint8 paint = ownAllRound ? own->color[voxelZ][voxelY][voxelX] : axis == 0 ? own->east[voxelZ][voxelY] : own->south[voxelZ][voxelX];
		if (!paint || (paint >> 4) == (mirror.hull >> 4) || ((tileView.emissive >> hit.part) & 1)) return 0;
		if (!ownAllRound)
		{
			int end = 15;
			while (end >= 0 && !(axis == 0 ? own->color[voxelZ][voxelY][end] : own->color[voxelZ][end][voxelX])) --end;
			const int tileStart = axis == 0 ? (hit.tile % mapSizeX) * 16 : ((hit.tile / mapSizeX) % mapSizeY) * 16;
			if (end >= 0 && mirror.farEnd[axis][upPos * acrossSize + acrossPos] == tileStart + end) return 0;
		}
		if (ownSkin) *ownSkin = true;
		return mirror.hull;
	}

	// Look on the hit voxel's own row first, then on the rows beside it (across, then up and
	// down, then further across): offsets as { across, up }.
	static const int NearbyRows[][2] = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { -2, 0 }, { 2, 0 }, { -3, 0 }, { 3, 0 } };
	// Across a doorway, keep the same column of the adjacent hull tile. Searching a few
	// voxels sideways would smear its rim and leave the cabin artwork in the middle.
	static const int BesideDoor[][2] = { { -16, 0 }, { 16, 0 } };
	const auto *rows = oppositeDoor ? BesideDoor : NearbyRows;
	const size_t rowCount = oppositeDoor ? std::size(BesideDoor) : std::size(NearbyRows);
	for (size_t i = 0; i < rowCount; ++i)
	{
		const int rowAcross = acrossPos + rows[i][0], rowUp = upPos + rows[i][1];
		if (rowAcross < 0 || rowAcross >= acrossSize || rowUp < 0 || rowUp >= mirror.size[2]) continue;

		// The row's open east / south faces, positions along the axis in increasing order.
		const int row = rowUp * acrossSize + rowAcross;
		if (oppositeDoor && mirror.outer[axis][row] != worldVoxel[axis]) continue;
		const Sint16 *rowFirst = mirror.pos[axis].data() + mirror.start[axis][row],
			*rowEnd = mirror.pos[axis].data() + mirror.start[axis][row + 1];
		if (rowFirst == rowEnd) continue;

		// Pick the face to borrow from, no further than a tile from the mirrored spot.
		int bestPos = -1;
		if (onSkin)
		{
			// The outer skin borrows from the outer skin opposite: the row's last open face.
			if (std::abs(rowEnd[-1] - mirroredPos) <= 16) bestPos = rowEnd[-1];
		}
		else
		{
			// Anything inside borrows from the open face nearest the mirrored spot, on either side.
			const Sint16 *nextFace = std::lower_bound(rowFirst, rowEnd, (Sint16)mirroredPos);
			int bestDistance = 17; // (no further than a tile from the mirrored spot)
			if (nextFace != rowEnd && *nextFace - mirroredPos < bestDistance) { bestPos = *nextFace; bestDistance = *nextFace - mirroredPos; }
			if (nextFace != rowFirst && mirroredPos - nextFace[-1] < bestDistance) bestPos = nextFace[-1];
		}
		if (bestPos < 0) continue;

		// That voxel's colour as it is now: the colour the art gives its open east / south face
		// (inside the craft, only from the same kind of tile part as the hit; never black).
		int sourceVoxel[3] = { worldVoxel[0], worldVoxel[1], worldVoxel[2] };
		sourceVoxel[axis] = bestPos;
		sourceVoxel[1 - axis] = mirror.lo[1 - axis] + rowAcross;
		sourceVoxel[2] = mirror.lo[2] + rowUp;
		// (Never a door's or a curtain's look, a wall one goes through: a player, GitHub issue #147, XPiratez's
		// temple, mirrored as a craft is, wore its curtain's red on the solid wall opposite, "OH A DOOR!!!....wait".)
		const Uint8 color = voxelColorAt(sourceVoxel[0], sourceVoxel[1], sourceVoxel[2], nextFrame, onSkin ? -1 : hit.part, true); // (0 if it has been blown away since)
		if (color && !isBlack(color))
		{
			if (ownSkin) *ownSkin = onSkin && mirror.ownCraft;
			return color;
		}
	}
	return 0;
}

// #354. A cut through a ship ends one level below its ceiling. These are the
// interior floor finishes in the original modules. Railings also enclose rooms
// in plan, so a flood fill alone would put a ceiling over an open deck.
static bool shipCabin(const std::string &block, const std::string &set, int record, int x, int y)
{
	if (block == "LINERB02" || block == "LINERB03")
	{
		// Lower liner stage. Leave the atrium, stairs and lift openings clear.
		return (set == "LINERD" && ((record >= 0 && record <= 2) || record == 8 || record == 9))
			|| (set == "LINERA" && (record == 49 || record == 62 || record == 67));
	}
	if (block == "LINERT01" || block == "LINERT00")
	{
		// The two deckhouses. The surrounding promenade uses LINERA 49.
		return (set == "LINERD" && record == 8) || (set == "LINERA" && record == 53);
	}
	// The cargo ship shares the deck's floor with the cabins inside its
	// forward superstructure. Keep the open hold and fenced platforms outside.
	return block == "CARGO01" && set == "CARGO1" && x >= 6 && x <= 21 && y >= 11 && y <= 19
		&& (record == 46 || record == 78 || record == 85);
}

/**
 * Wall paint (a player, GitHub issue #111; a setting, with no row on the tab and always All rooms
 * since GitHub issue #264: see WallPaintLevel): for each wall, which side its face the isometric art never shows looks onto,
 * and which wall lends that face the paint of that side.
 *
 * The art shows a west wall from the east and a north wall from the south only, the room with its
 * roof cut away: so a building's west and north outer walls are drawn in the paint of the rooms
 * they close, its east and south ones in its outside paint (the city's brick house, beige inside;
 * TFTD's island houses, pink plaster inside, white siding out). In 3D both faces of a wall show
 * the one paint (see colorHiddenSides): from behind a house its rooms' beige, inside a room the
 * brick of its front. Once per battle (with chooseGround, which knows the levels under rock):
 * - each level's tiles fall into regions, the tiles reached from each other without crossing a
 *   wall (a west or north wall part, a door, a window, a big object's wall along an edge; a big
 *   object that fills its tile is in none). A region that reaches the map's edge, or is mostly
 *   without a roof over it (as indoorsAt counts a roof: a floor or an object on a level above),
 *   is the outdoors; none is under rock. The others are rooms, and rooms touching across walls,
 *   or up and down, are a building;
 * - a wall's tile is where its shown face looks, the tile west (north) of it where its hidden
 *   face does. One whose shown face looks into a room and its hidden face outdoors (a building's
 *   west or north outer wall) takes on its hidden face the paint of the nearest of the building's
 *   outer walls whose shown face looks outdoors; one the other way round (an east or south outer
 *   wall) the paint of the walls of that room that close it to the outdoors (else the building's):
 *   the paint of the same kind of wall, so a barn's outer walls keep their brick inside, not the
 *   wood of its stalls; and, with All rooms, a wall between two rooms the paint of the walls
 *   between rooms of the room it faces;
 * - a donor is a plain wall: no door, no glass, no holes in its art, nearly full height; of the
 *   same kind (west or north: the art shades the two sides differently) first, on the same level,
 *   the nearest. A wall with nothing to see through takes its colours on all of that face. Of a
 *   wall with a window, only the voxels of its own paint do: the colour group most of the nearest
 *   plain wall on the same side shows (the window's frame, its glass and curtains, painted panes
 *   keep theirs). Doors keep theirs whole, and so do fences, ghosts, the walls of crafts and UFOs
 *   (mirrored, see mirroredColor) and walls with no donor;
 * - a display (a wall whose art animates: an alien base's entertainment panels, a computer's
 *   screen) lends no paint to the walls round it (a copy of one of its frames stood still there),
 *   only its show, as it plays, to a wall's hidden face straight across the room it looks into (the
 *   panels line their room all round: GitHub issue #272), a display's back too; in a room lined
 *   with displays (RoomLinedLeast) a hidden face with none straight across takes the nearest one's
 *   (a ring of a hallway: GitHub issue #291; a room with no walls of its kind facing into it goes by
 *   the other kind's, a UFO's room with panels on its one straight wall); else a display's back takes, whichever sides its
 *   faces look onto, the paint of the nearest plain wall made of the display's own frame (see
 *   DisplayFrameMatch): the base's grey wall, not the cave's rock. A paint holds in every frame of
 *   the wall's animation (see showsWall).
 * A craft's or a UFO's walls keep their mirrored faces (see mirroredColor), but for a display's show lent to them and a
 *   display's own back, as above (its back mirrored the show: GitHub issue #291).
 * Coordinates are tiles. A wall blown away later leaves its rubble as the art has it (see
 * wallPaintColor), and the rest keep theirs: the regions stay as they were found (a saved battle
 * loaded finds them anew, from the map as it is then: a room blown open is the outdoors then).
 */
void FirstPersonView::findWallPaints()
{
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	const int tilesPerLevel = mapSizeX * mapSizeY, tileCount = tilesPerLevel * mapSizeZ;
	_wallPaints.clear();
	_wallPaintOf.assign(tileCount * 2, 0);
	const Uint32 startTick = SDL_GetTicks();
	auto indexOf = [&](int x, int y, int z) { return (z * mapSizeY + y) * mapSizeX + x; };
	auto bigWallOf = [&](int index) { const MapData *object = _save->getTile(index)->getMapData(O_OBJECT); return object ? object->getBigWall() : 0; };

	// A roof over each tile: a floor or an object on any level above (as indoorsAt has it). Each
	// column from the top down.
	std::vector<char> roofed(tileCount, 0);
	for (int column = 0; column < tilesPerLevel; ++column)
	{
		bool roofAbove = false;
		for (int index = column + tileCount - tilesPerLevel; index >= 0; index -= tilesPerLevel)
		{
			roofed[index] = roofAbove;
			const Tile *tile = _save->getTile(index);
			roofAbove = roofAbove || tile->getMapData(O_FLOOR) || tile->getMapData(O_OBJECT);
		}
	}

	// Is the edge between a tile and its neighbour a step (dx, dy) away walled: a west or north
	// wall part on it, or a big object's wall along it (Pathfinding's BIGWALLWEST 4, NORTH 5, EAST
	// 6, SOUTH 7, EASTANDSOUTH 8, WESTANDNORTH 9)? A big object that fills its tile (BIGWALLBLOCK 1,
	// the diagonals 2 and 3) keeps its tile out of every region.
	auto walled = [&](int x, int y, int z, int dx, int dy)
	{
		const int nx = x + dx, ny = y + dy;
		const bool onMap = nx >= 0 && ny >= 0 && nx < mapSizeX && ny < mapSizeY;
		const Tile *tile = _save->getTile(indexOf(x, y, z)), *next = onMap ? _save->getTile(indexOf(nx, ny, z)) : nullptr;
		const int big = bigWallOf(indexOf(x, y, z)), nextBig = onMap ? bigWallOf(indexOf(nx, ny, z)) : 0;
		if (dx == 1) return (next && next->getMapData(O_WESTWALL)) || big == 6 || big == 8 || nextBig == 4 || nextBig == 9;
		if (dx == -1) return tile->getMapData(O_WESTWALL) || big == 4 || big == 9 || nextBig == 6 || nextBig == 8;
		if (dy == 1) return (next && next->getMapData(O_NORTHWALL)) || big == 7 || big == 8 || nextBig == 5 || nextBig == 9;
		return tile->getMapData(O_NORTHWALL) || big == 5 || big == 9 || nextBig == 7 || nextBig == 8;
	};
	auto fillsTile = [&](int index) { const int big = bigWallOf(index); return big >= 1 && big <= 3; };
	static const int Steps[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

	// The regions of each level, by a flood fill from each tile not in one yet, and which of them
	// are the outdoors.
	std::vector<int> region(tileCount, -1);
	std::vector<char> outdoors;
	std::vector<int> stack;
	for (int z = 0; z < mapSizeZ; ++z)
	{
		const bool underRockHere = _enclosed || z < _surfaceLevel;
		for (int y0 = 0; y0 < mapSizeY; ++y0)
			for (int x0 = 0; x0 < mapSizeX; ++x0)
			{
				const int seed = indexOf(x0, y0, z);
				if (region[seed] >= 0 || fillsTile(seed)) continue;
				const int id = (int)outdoors.size();
				region[seed] = id;
				stack.assign(1, seed);
				int cells = 0, unroofed = 0;
				bool reachesEdge = false;
				while (!stack.empty())
				{
					const int index = stack.back();
					stack.pop_back();
					++cells;
					unroofed += !roofed[index];
					const int x = index % mapSizeX, y = (index / mapSizeX) % mapSizeY;
					for (const auto &step : Steps)
					{
						if (walled(x, y, z, step[0], step[1])) continue;
						const int nx = x + step[0], ny = y + step[1];
						if (nx < 0 || ny < 0 || nx >= mapSizeX || ny >= mapSizeY)
						{
							reachesEdge = true;
							continue;
						}
						const int next = indexOf(nx, ny, z);
						if (region[next] >= 0 || fillsTile(next)) continue;
						region[next] = id;
						stack.push_back(next);
					}
				}
				outdoors.push_back(!underRockHere && (reachesEdge || unroofed * 2 > cells));
			}
	}
	auto indoors = [&](int index) { return index >= 0 && region[index] >= 0 && !outdoors[region[index]]; };

	// The buildings: rooms touching across walls, and up and down (a flood fill over the rooms' tiles).
	std::vector<int> building(tileCount, -1);
	int buildingCount = 0;
	for (int seed = 0; seed < tileCount; ++seed)
	{
		if (building[seed] >= 0 || !indoors(seed)) continue;
		building[seed] = buildingCount;
		stack.assign(1, seed);
		while (!stack.empty())
		{
			const int index = stack.back();
			stack.pop_back();
			const int x = index % mapSizeX, y = (index / mapSizeX) % mapSizeY, z = index / tilesPerLevel;
			const int nearby[6][3] = { { x + 1, y, z }, { x - 1, y, z }, { x, y + 1, z }, { x, y - 1, z }, { x, y, z + 1 }, { x, y, z - 1 } };
			for (const auto &cell : nearby)
			{
				if (cell[0] < 0 || cell[1] < 0 || cell[2] < 0 || cell[0] >= mapSizeX || cell[1] >= mapSizeY || cell[2] >= mapSizeZ) continue;
				const int next = indexOf(cell[0], cell[1], cell[2]);
				if (building[next] >= 0 || !indoors(next)) continue;
				building[next] = buildingCount;
				stack.push_back(next);
			}
		}
		++buildingCount;
	}

	// A display: a wall whose art animates, some frame of it another model than its first (a door is never asked: it
	// keeps its own). The alien bases' entertainment panels, a computer's screen. It lends none of its paint (a copy of
	// one of its frames stood still on the walls round it), and its back takes a plain wall's (both faces had shown the
	// show; a player, GitHub issue #264).
	std::map<const MapData*, bool> displays;
	auto isDisplay = [&](const MapData *data)
	{
		auto found = displays.find(data);
		if (found != displays.end()) return found->second;
		const VoxelModel *first = getModel(data, -1, false);
		bool display = false;
		for (int frame = 1; frame < 8 && !display; ++frame) display = getModel(data, data->getSprite(frame), false) != first;
		displays[data] = display;
		return display;
	};

	// What a wall part can be here: 0 kept as it is (a door, a wall one walks through, a fence, a ghost, nothing to see), 1
	// repainted, 2 repainted and a donor (a plain wall: no glass, no holes in its art, from the
	// floor to nearly the top, its shown face nearly whole, not a display), 3 a window (glass or holes in its
	// art): its frame and glass keep theirs, the wall round them may take the paint.
	std::map<const MapData*, int> wallKinds;
	auto wallKind = [&](const MapData *data)
	{
		auto found = wallKinds.find(data);
		if (found != wallKinds.end()) return found->second;
		const VoxelModel *model = getModel(data, -1, false);
		int kind = 0;
		// (A wall one walks through, a curtain, is as a door: it keeps its own and lends none. A player,
		// GitHub issue #147: XPiratez's temple walls wore its curtains' red on their hidden faces, a way
		// through where there is none.)
		const bool walkedThrough = data->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST;
		if (!data->isDoor() && !data->isUFODoor() && !walkedThrough && !model->empty && !model->ghostly && !model->artFill)
		{
			bool seeThrough = model->openingGlass;
			for (int z = 0; z < Position::TileZ && !seeThrough; ++z)
				for (int y = 0; y < Position::TileXY && !seeThrough; ++y)
					seeThrough = model->glass[z][y] || model->clear[z][y] || model->lookOnly[z][y];
			int shownVoxels = 0;
			for (int z = 0; z < Position::TileZ; ++z)
				for (int along = 0; along < Position::TileXY; ++along)
					shownVoxels += (data->getObjectType() == O_WESTWALL ? model->east[z][along] : model->south[z][along]) != 0;
			kind = seeThrough ? 3 : model->max[2] >= 20 && model->min[2] <= 2 && shownVoxels >= 16 * 20 ? 2 : 1;
			if (kind == 2 && isDisplay(data)) kind = 1;
		}
		wallKinds[data] = kind;
		return kind;
	};

	// Every wall part: its tile (where its shown face looks), the tile its hidden face looks onto
	// (-1 off the map), whether each is indoors, and whether it is a craft's or a UFO's (mirrored: its hidden faces
	// mirror its craft's other side, see mirroredColor; of it only the displays' shows and backs are painted, below).
	// Not one beside a big object that fills its tile.
	struct WallSide { int tile, hiddenTile, part; const MapData *data; bool shownIn, hiddenIn, craft; };
	std::vector<WallSide> walls;
	for (int index = 0; index < tileCount; ++index)
	{
		const bool craft = !_mirrorOfTile.empty() && _mirrorOfTile[index] >= 0;
		const int x = index % mapSizeX, y = (index / mapSizeX) % mapSizeY, z = index / tilesPerLevel;
		for (int part = O_WESTWALL; part <= O_NORTHWALL; ++part)
		{
			const MapData *data = _save->getTile(index)->getMapData((TilePart)part);
			if (!data || data->getObjectType() != (TilePart)part) continue;
			const int hiddenX = part == O_WESTWALL ? x - 1 : x, hiddenY = part == O_NORTHWALL ? y - 1 : y;
			const int hidden = hiddenX >= 0 && hiddenY >= 0 ? indexOf(hiddenX, hiddenY, z) : -1;
			if (region[index] < 0 || (hidden >= 0 && region[hidden] < 0)) continue;
			walls.push_back({ index, hidden, part, data, indoors(index), indoors(hidden), craft });
		}
	}

	// The donors, by the kind of wall they are: a building's outer walls whose shown face looks
	// outdoors (its outside paint), by building; its outer walls whose shown face looks into a
	// room (the inside paint of its outer walls), by room and by building; the walls between two
	// rooms (a partition's paint), by the room their shown face looks into.
	std::map<int, std::vector<int>> outsideOf, outerInsideOfRoom, outerInsideOfBuilding, partitionsOfRoom;
	for (int wall = 0; wall < (int)walls.size(); ++wall)
	{
		const WallSide &side = walls[wall];
		if (wallKind(side.data) != 2 || side.craft) continue; // (a craft's walls lend a building none)
		if (!side.shownIn && side.hiddenIn) outsideOf[building[side.hiddenTile]].push_back(wall);
		if (side.shownIn && !side.hiddenIn)
		{
			outerInsideOfRoom[region[side.tile]].push_back(wall);
			outerInsideOfBuilding[building[side.tile]].push_back(wall);
		}
		if (side.shownIn && side.hiddenIn && region[side.tile] != region[side.hiddenTile]) partitionsOfRoom[region[side.tile]].push_back(wall);
	}
	auto listOf = [](std::map<int, std::vector<int>> &lists, int key) -> const std::vector<int>*
	{
		auto found = lists.find(key);
		return found == lists.end() ? nullptr : &found->second;
	};
	// Pictures spanning walls side by side (a shop's sign, a poster, a mural; a player, GitHub issue #300, Final Mod Pack's
	// "X-WARS" sign over a shop front, two north walls, shown halved and back to front on the building's far side): a run of
	// walls of one kind on one level, of one data set, whose records follow one another as the map shows them from the left
	// (a north wall's eastwards, its face seen from the south; a west wall's northwards, seen from the east). A picture lends
	// its art whole or not at all, the right way round (see after the walls' paints below). Its walls, from the left.
	std::map<const MapData*, int> recordOf;
	for (MapDataSet *dataSet : *_save->getMapDataSets())
		for (size_t record = 0; record < dataSet->getSize(); ++record) recordOf.emplace(dataSet->getObject(record), (int)record);
	std::vector<int> wallAt(tileCount * 2, -1);
	for (int wall = 0; wall < (int)walls.size(); ++wall) wallAt[walls[wall].tile * 2 + walls[wall].part - O_WESTWALL] = wall;
	auto rightOf = [&](int wall) // the wall right of it, as the map shows it (-1 none)
	{
		const WallSide &side = walls[wall];
		const int x = side.tile % mapSizeX + (side.part == O_NORTHWALL ? 1 : 0), y = (side.tile / mapSizeX) % mapSizeY - (side.part == O_WESTWALL ? 1 : 0);
		return x < mapSizeX && y >= 0 ? wallAt[indexOf(x, y, side.tile / tilesPerLevel) * 2 + side.part - O_WESTWALL] : -1;
	};
	auto continues = [&](int left, int right) // the right wall's record follows the left one's, in its data set (no door)
	{
		const MapData *a = walls[left].data, *b = walls[right].data;
		const auto ra = recordOf.find(a), rb = recordOf.find(b);
		return a->getDataset() == b->getDataset() && ra != recordOf.end() && rb != recordOf.end() && rb->second == ra->second + 1
			&& wallKind(a) != 0 && wallKind(b) != 0;
	};
	std::vector<int> pictureOf(walls.size(), -1);
	std::vector<std::vector<int>> pictures;
	{
		std::vector<char> leftHas(walls.size(), 0);
		for (int wall = 0; wall < (int)walls.size(); ++wall)
		{
			const int right = rightOf(wall);
			if (right >= 0 && continues(wall, right)) leftHas[right] = 1;
		}
		for (int wall = 0; wall < (int)walls.size(); ++wall)
		{
			if (leftHas[wall] || walls[wall].craft) continue;
			std::vector<int> run(1, wall);
			for (int right = rightOf(wall); right >= 0 && continues(run.back(), right); right = rightOf(right)) run.push_back(right);
			if (run.size() < 2) continue;
			for (const int each : run) pictureOf[each] = (int)pictures.size();
			pictures.push_back(run);
		}
	}

	// The nearest wall in a list to another: on the same level first, then the fewest tiles away;
	// of the same kind (west or north) only, or of either; with noPictures, none of a picture. -1 for none.
	auto nearestIn = [&](const WallSide &to, const std::vector<int> *list, bool sameKindOnly, bool noPictures)
	{
		int best = -1, bestScore = INT_MAX;
		if (!list) return best;
		const int x = to.tile % mapSizeX, y = (to.tile / mapSizeX) % mapSizeY, z = to.tile / tilesPerLevel;
		for (const int wall : *list)
		{
			const WallSide &from = walls[wall];
			if ((sameKindOnly && from.part != to.part) || (noPictures && pictureOf[wall] >= 0)) continue;
			const int fromX = from.tile % mapSizeX, fromY = (from.tile / mapSizeX) % mapSizeY, fromZ = from.tile / tilesPerLevel;
			const int score = std::abs(fromZ - z) * 1000 + std::abs(fromX - x) + std::abs(fromY - y);
			if (score < bestScore)
			{
				bestScore = score;
				best = wall;
			}
		}
		return best;
	};
	// The nearest of the same kind from the first list that has one, else of either kind from the
	// first that has any.
	auto nearest = [&](const WallSide &to, std::initializer_list<const std::vector<int>*> lists, bool noPictures = false)
	{
		for (const bool sameKindOnly : { true, false })
			for (const std::vector<int> *list : lists)
			{
				const int found = nearestIn(to, list, sameKindOnly, noPictures);
				if (found >= 0) return found;
			}
		return -1;
	};

	// The plain wall whose paint a display's back takes: one made of the display's frame (its shown face
	// DisplayFrameMatch in the colour groups of the display's still voxels; else the closest match there is), of the
	// same kind (west or north) first, its shown face looking onto the side the display's back faces first, then the
	// nearest, on the same level first. -1 for none.
	auto shownFace = [](const VoxelModel *model, const MapData *data) -> const Uint8 (*)[Position::TileXY]
	{
		return data->getObjectType() == O_WESTWALL ? model->east : model->south;
	};
	std::map<const MapData*, Uint16> frameGroupsOf; // a display's frame: its colour groups, a bit each
	auto frameGroups = [&](const MapData *data)
	{
		auto found = frameGroupsOf.find(data);
		if (found != frameGroupsOf.end()) return found->second;
		const Uint8 (*face)[Position::TileXY] = shownFace(getModel(data, -1, false), data);
		bool moving[Position::TileZ][Position::TileXY] = {};
		for (int frame = 1; frame < 8; ++frame)
		{
			const Uint8 (*other)[Position::TileXY] = shownFace(getModel(data, data->getSprite(frame), false), data);
			for (int z = 0; z < Position::TileZ; ++z)
				for (int along = 0; along < Position::TileXY; ++along) moving[z][along] = moving[z][along] || other[z][along] != face[z][along];
		}
		int counts[16] = {}, still = 0;
		for (int z = 0; z < Position::TileZ; ++z)
			for (int along = 0; along < Position::TileXY; ++along)
				if (face[z][along] && !moving[z][along])
				{
					++counts[face[z][along] >> 4];
					++still;
				}
		Uint16 groups = 0;
		for (int group = 0; group < 16; ++group)
			if (still && counts[group] >= DisplayFrameGroupShare * still) groups |= (Uint16)(1 << group);
		frameGroupsOf[data] = groups;
		return groups;
	};
	std::map<std::pair<const MapData*, Uint16>, float> frameMatches; // how much of a plain wall's shown face is in a frame's groups
	auto frameMatch = [&](const MapData *data, Uint16 groups)
	{
		const auto key = std::make_pair(data, groups);
		auto found = frameMatches.find(key);
		if (found != frameMatches.end()) return found->second;
		const Uint8 (*face)[Position::TileXY] = shownFace(getModel(data, -1, false), data);
		int in = 0, all = 0;
		for (int z = 0; z < Position::TileZ; ++z)
			for (int along = 0; along < Position::TileXY; ++along)
				if (face[z][along])
				{
					++all;
					in += (groups >> (face[z][along] >> 4)) & 1;
				}
		const float match = all ? (float)in / all : 0.0f;
		frameMatches[key] = match;
		return match;
	};
	auto displayDonor = [&](const WallSide &to)
	{
		const Uint16 groups = frameGroups(to.data);
		const int x = to.tile % mapSizeX, y = (to.tile / mapSizeX) % mapSizeY, z = to.tile / tilesPerLevel;
		int best = -1;
		long long bestScore = LLONG_MAX;
		for (int wall = 0; wall < (int)walls.size(); ++wall)
		{
			const WallSide &from = walls[wall];
			if (wallKind(from.data) != 2 || from.craft != to.craft) continue; // (a UFO's display backs the UFO's plain metal)
			const float match = frameMatch(from.data, groups);
			const int fromX = from.tile % mapSizeX, fromY = (from.tile / mapSizeX) % mapSizeY, fromZ = from.tile / tilesPerLevel;
			const long long score = (match >= DisplayFrameMatch ? 0LL : 1LL + (long long)((1.0f - match) * 20.0f)) * 100000000LL
				+ (from.part != to.part ? 10000000LL : 0LL) + (region[from.tile] != region[to.hiddenTile] ? 1000000LL : 0LL)
				+ std::abs(fromZ - z) * 1000LL + std::abs(fromX - x) + std::abs(fromY - y);
			if (score < bestScore)
			{
				bestScore = score;
				best = wall;
			}
		}
		return best;
	};

	// The display straight across the room a wall's hidden face looks into (a player, GitHub issue #272: the alien
	// entertainment panels lining their room, "so looking on either end looks identical"): going from the hidden face across
	// that room, the first wall of the same kind (west or north) met, if it is a display whose shown face looks into the
	// room. Its show is lent in whichever frame the display shows (see WallPaint::donorTile). -1 for none.
	auto displayAcross = [&](const WallSide &to)
	{
		const int room = region[to.hiddenTile];
		const int x = to.hiddenTile % mapSizeX, y = (to.hiddenTile / mapSizeX) % mapSizeY, z = to.hiddenTile / tilesPerLevel;
		const bool west = to.part == O_WESTWALL;
		for (int step = 0; ; ++step)
		{
			const int atX = west ? x - step : x, atY = west ? y : y - step;
			if (atX < 0 || atY < 0) return -1;
			const int at = indexOf(atX, atY, z);
			if (region[at] != room) return -1;
			const int wall = wallAt[at * 2 + to.part - O_WESTWALL];
			if (wall >= 0) return wallKind(walls[wall].data) != 0 && isDisplay(walls[wall].data) ? wall : -1;
			if (walled(atX, atY, z, west ? -1 : 0, west ? 0 : -1)) return -1; // (a big object's wall, a craft's)
		}
	};

	// The displays lining each room (a player, GitHub issue #291: the alien base's hallway running round a smaller room
	// like a ring, its panels on the ring's outer walls, to be "a continuous loop of panels"; straight across the ring
	// from its far outer walls stand the inner room's plain walls; and a UFO's room with panels on its one straight wall,
	// the rest of it the hull's slant, "One wall is panels, the other is metal"): by the room their shown face looks into
	// and their kind (west or north), with how many walls of that kind face into the room at all. A room is lined with
	// displays when, of its walls of one kind facing into it, or of all of them, RoomLinedLeast at least are displays and
	// at least half: a hidden face looking into it, with no display straight across, takes the show of the nearest of its
	// own kind's displays there, or of the other kind's where it has none (on its level; see displayAcross for the rest).
	// Not the outdoors.
	std::map<std::pair<int, int>, std::vector<int>> liningDisplays;
	std::map<std::pair<int, int>, int> liningWalls;
	for (int wall = 0; wall < (int)walls.size(); ++wall)
	{
		const WallSide &side = walls[wall];
		if (!wallKind(side.data) || outdoors[region[side.tile]]) continue;
		const std::pair<int, int> key(region[side.tile], side.part);
		++liningWalls[key];
		if (isDisplay(side.data)) liningDisplays[key].push_back(wall);
	}
	auto displayLining = [&](const WallSide &to)
	{
		const int room = region[to.hiddenTile];
		const int other = to.part == O_WESTWALL ? O_NORTHWALL : O_WESTWALL;
		auto displaysOf = [&](int kind) { const auto found = liningDisplays.find(std::make_pair(room, kind)); return found == liningDisplays.end() ? 0 : (int)found->second.size(); };
		auto wallsOf = [&](int kind) { const auto found = liningWalls.find(std::make_pair(room, kind)); return found == liningWalls.end() ? 0 : found->second; };
		const int ownDisplays = displaysOf(to.part), otherDisplays = displaysOf(other), ownWalls = wallsOf(to.part), otherWalls = wallsOf(other);
		auto lined = [](int shows, int all) { return shows >= RoomLinedLeast && shows * 2 >= all; };
		if (!lined(ownDisplays, ownWalls) && !lined(otherDisplays, otherWalls) && !lined(ownDisplays + otherDisplays, ownWalls + otherWalls))
		{
			return -1;
		}
		const std::vector<int> &candidates = liningDisplays[std::make_pair(room, ownDisplays ? to.part : other)];
		const int x = to.hiddenTile % mapSizeX, y = (to.hiddenTile / mapSizeX) % mapSizeY;
		int best = -1, bestDistance = INT_MAX;
		for (const int wall : candidates)
		{
			const int distance = std::abs(walls[wall].tile % mapSizeX - x) + std::abs((walls[wall].tile / mapSizeX) % mapSizeY - y);
			if (distance < bestDistance)
			{
				bestDistance = distance;
				best = wall;
			}
		}
		return best;
	};

	// Each wall whose two faces look onto different sides, and each display: its donor, and the paint of its own side.
	int kept = 0, outerCount = 0, betweenCount = 0, displayCount = 0, acrossCount = 0;
	// (the donor of a wall whose faces look onto different sides, by the kind of wall it is; with noPictures none of a picture)
	auto plainDonor = [&](const WallSide &side, bool noPictures, int &donor, int &reference, Uint8 &kind)
	{
		if (side.shownIn && !side.hiddenIn)
		{
			// A building's west or north outer wall, drawn in the room's paint: outdoors, the building's outside.
			kind = 1;
			donor = nearest(side, { listOf(outsideOf, building[side.tile]) }, noPictures);
			reference = nearest(side, { listOf(outerInsideOfRoom, region[side.tile]), listOf(outerInsideOfBuilding, building[side.tile]) });
		}
		else if (!side.shownIn && side.hiddenIn)
		{
			// An east or south outer wall, drawn in the outside paint: inside, that room's outer walls' paint, else the building's.
			kind = 1;
			donor = nearest(side, { listOf(outerInsideOfRoom, region[side.hiddenTile]), listOf(outerInsideOfBuilding, building[side.hiddenTile]) }, noPictures);
			reference = nearest(side, { listOf(outsideOf, building[side.hiddenTile]) });
		}
		else if (side.shownIn && side.hiddenIn && region[side.tile] != region[side.hiddenTile])
		{
			// A wall between two rooms: the paint of the walls between rooms of the room it faces.
			kind = 2;
			donor = nearest(side, { listOf(partitionsOfRoom, region[side.hiddenTile]) }, noPictures);
			reference = nearest(side, { listOf(partitionsOfRoom, region[side.tile]) });
		}
	};
	// (the paint given: the donor's, on the voxels of the wall's own side's paint)
	auto paintWall = [&](const WallSide &side, int donor, int reference, Uint8 kind, int across)
	{
		// (A display's back across the room from a display of its own kind still takes that one's show, as it plays there.)
		if (donor < 0 || (walls[donor].data == side.data && across < 0) || (reference < 0 && wallKind(side.data) == 3 && across < 0) || _wallPaints.size() >= 0xFFFF)
		{
			++kept;
			return;
		}
		// The paint of the wall's own side: the colour group most of the reference's shown face is
		// in (a wall with none goes by its own).
		const MapData *paintData = reference >= 0 ? walls[reference].data : side.data;
		const bool paintWest = (reference >= 0 ? walls[reference].part : side.part) == O_WESTWALL;
		const VoxelModel *paintModel = getModel(paintData, -1, false);
		int groupCounts[16] = {};
		for (int z = 0; z < Position::TileZ; ++z)
			for (int along = 0; along < Position::TileXY; ++along)
			{
				const Uint8 color = paintWest ? paintModel->east[z][along] : paintModel->south[z][along];
				if (color) ++groupCounts[color >> 4];
			}
		// Does the wall's line end at its north (west) end: no wall of its kind on the tile north (west) of it?
		const int x = side.tile % mapSizeX, y = (side.tile / mapSizeX) % mapSizeY, z = side.tile / tilesPerLevel;
		const int endX = side.part == O_NORTHWALL ? x - 1 : x, endY = side.part == O_WESTWALL ? y - 1 : y;
		const bool openEnd = endX < 0 || endY < 0 || !_save->getTile(indexOf(endX, endY, z))->getMapData((TilePart)side.part);
		// (A wall with nothing to see through, no glass and no holes in its art, takes the paint on all of that face,
		// whatever its colours: WallPaintWhole. Its own paint may be of two colour groups, a mirror wall's steel with its
		// glints in plain grey: only the steel took the outside's plaster, and the glints stood on it as grey blocks, a
		// player, GitHub issue #255, "smeared wall". What keeps its own on both faces is a window's: its frame, its glass.)
		const Uint8 paintGroup = wallKind(side.data) != 3 ? WallPaintWhole : (Uint8)(std::max_element(groupCounts, groupCounts + 16) - groupCounts);
		_wallPaints.push_back({ getModel(side.data, -1, false), getModel(walls[donor].data, -1, false), walls[donor].part == O_WESTWALL, openEnd, kind, paintGroup });
		_wallPaintOf[side.tile * 2 + side.part - O_WESTWALL] = (Uint16)_wallPaints.size();
		if (across >= 0)
		{
			_wallPaints.back().donorTile = walls[donor].tile;
			_wallPaints.back().donorPart = (Uint8)walls[donor].part;
			++acrossCount;
		}
		else if (wallKind(side.data) != 3 && isDisplay(side.data)) ++displayCount;
		else if (kind == 1) ++outerCount;
		else ++betweenCount;
	};
	struct Taker { int wall, donor, reference; Uint8 kind; };
	std::map<int, std::vector<Taker>> lent; // the walls whose nearest donor is a picture's, by the picture
	int picturesLent = 0;
	for (int index = 0; index < (int)walls.size(); ++index)
	{
		const WallSide &side = walls[index];
		if (!wallKind(side.data) || side.hiddenTile < 0) continue;
		int donor = -1, reference = -1; // the wall lending its paint; a plain wall on this wall's own side, for its paint
		Uint8 kind = 0;
		// (A display's back too: a room lined with displays shows them all round, its walls' backs between two such rooms
		// alike; GitHub issue #291. Its back takes a plain wall's paint only where no display looks back at it.)
		int across = displayAcross(side);
		if (across < 0) across = displayLining(side);
		// (a craft's or a UFO's wall keeps its mirrored faces but for a display's show lent it, and a display's own back:
		// a UFO's panels showed on their backs too, out into the corridor and out of the hull where a panel wall meets
		// it, "the trippy pannel color when it probably should be metalic", GitHub issue #291)
		if (side.craft && across < 0 && !(wallKind(side.data) != 3 && isDisplay(side.data))) continue;
		if (across >= 0)
		{
			// Across the room from a display: its show, as the display shows it (a flat wall's face is painted with it: the
			// panel's lip stays the panel's own; a wall with holes in its art or a window, on its own paint's voxels only).
			kind = side.shownIn != side.hiddenIn ? WallPaintEachSide : WallPaintAllRooms;
			donor = across;
		}
		else if (wallKind(side.data) != 3 && isDisplay(side.data))
		{
			// A display's back: a plain wall's paint, whichever sides its two faces look onto (a ring of the alien base's
			// panels has the show inside and out; see displayDonor).
			kind = side.shownIn != side.hiddenIn ? WallPaintEachSide : WallPaintAllRooms;
			donor = displayDonor(side);
		}
		else
		{
			plainDonor(side, false, donor, reference, kind);
			// (one of a picture's walls: the picture is lent whole or not at all, below)
			if (kind && donor >= 0 && pictureOf[donor] >= 0 && walls[donor].data != side.data)
			{
				lent[pictureOf[donor]].push_back({ index, donor, reference, kind });
				continue;
			}
		}
		if (!kind) continue;
		paintWall(side, donor, reference, kind, across);
	}
	// The pictures lent. The walls that took one's walls as their nearest donors show it if they stand side by side as many
	// as it has, of one kind, on one level in one line (of more such, those nearest to it): each the picture's wall in the
	// place it reads from the left, seen from that side (a north wall's hidden face is seen from the north, east on the left;
	// a west wall's from the west, north on the left; see wallPaintColor, which reads each wall's own columns the right way
	// round). The rest take the nearest donor that is no picture's, if there is one (the player: "check if enough room, and if
	// not room for BOTH ALL tiles of 'poster', don't use, and 2, flip them so it reads normally on that side").
	for (auto &taken : lent)
	{
		const std::vector<int> &picture = pictures[taken.first];
		std::vector<Taker> &takers = taken.second;
		auto placeOf = [&](const Taker &taker) // (its line, and its place along it from the left as its hidden face is seen)
		{
			const WallSide &side = walls[taker.wall];
			const int x = side.tile % mapSizeX, y = (side.tile / mapSizeX) % mapSizeY, z = side.tile / tilesPerLevel;
			const long long line = ((long long)side.part * mapSizeZ + z) * (mapSizeX + mapSizeY) + (side.part == O_NORTHWALL ? y : x);
			return std::make_pair(line, side.part == O_NORTHWALL ? -x : y);
		};
		std::sort(takers.begin(), takers.end(), [&](const Taker &a, const Taker &b) { return placeOf(a) < placeOf(b); });
		const size_t length = picture.size();
		std::vector<char> shows(takers.size(), 0);
		// (only a picture whose every wall is a plain one can be lent whole: one with a window in it never is)
		bool whole = true;
		for (const int wall : picture) whole = whole && wallKind(walls[wall].data) == 2;
		for (size_t first = 0; first < takers.size() && whole; )
		{
			// (a run side by side in one line)
			size_t last = first;
			while (last + 1 < takers.size() && placeOf(takers[last + 1]).first == placeOf(takers[first]).first
				&& placeOf(takers[last + 1]).second == placeOf(takers[last]).second + 1) ++last;
			if (last - first + 1 >= length)
			{
				// (of a longer run, the stretch nearest the picture, each to its wall)
				size_t best = first;
				int bestDistance = INT_MAX;
				for (size_t start = first; start + length <= last + 1; ++start)
				{
					int distance = 0;
					for (size_t i = 0; i < length; ++i)
					{
						const int a = walls[takers[start + i].wall].tile, b = walls[picture[i]].tile;
						distance += std::abs(a % mapSizeX - b % mapSizeX) + std::abs((a / mapSizeX) % mapSizeY - (b / mapSizeX) % mapSizeY);
					}
					if (distance < bestDistance)
					{
						bestDistance = distance;
						best = start;
					}
				}
				for (size_t i = 0; i < length; ++i)
				{
					const Taker &taker = takers[best + i];
					paintWall(walls[taker.wall], picture[i], taker.reference, taker.kind, -1);
					shows[best + i] = 1;
				}
				++picturesLent;
			}
			first = last + 1;
		}
		for (size_t i = 0; i < takers.size(); ++i)
		{
			if (shows[i]) continue;
			int donor = -1, reference = -1;
			Uint8 kind = 0;
			plainDonor(walls[takers[i].wall], true, donor, reference, kind);
			if (kind) paintWall(walls[takers[i].wall], donor >= 0 ? donor : takers[i].donor, takers[i].reference, takers[i].kind, -1);
		}
	}

	// The floors of a building's rooms hanging over the outdoors (a storey jutting out, a room up on pillars): their
	// undersides are the building's outside, as the map shows it, not its rooms' floors (a player, GitHub issue #300,
	// Final Mod Pack's city: a glass room on pillars showed its green carpet as one green plane overhead, "mismatched
	// ceilings"; as a UFO's floors hanging over the ground show its hull, GitHub issue #291, see hullUndersideFloor). The
	// colour most of the building's outer walls show outdoors (the plain walls lending its outside paint, above); a
	// building without one keeps its floors' own. Not a craft's or a UFO's tiles, nor a floor over a room. Open air is a
	// roofed pocket of the outdoors (its tiles with a roof over them, joined without a wall between) whose edges are open,
	// to a tile with no roof over it or off the map, at least as often as walled: under a storey on pillars, a raised
	// cabin. A room the outdoors reaches into (an open door, a barn's doorway, a blown wall: the outdoors, as the regions
	// go) is no open air: its ceilings stay as they are.
	std::vector<int> pocket(tileCount, -1);
	std::vector<char> pocketOpen;
	for (int seed = 0; seed < tileCount; ++seed)
	{
		if (pocket[seed] >= 0 || region[seed] < 0 || !outdoors[region[seed]] || !roofed[seed]) continue;
		const int id = (int)pocketOpen.size();
		pocket[seed] = id;
		stack.assign(1, seed);
		int openEdges = 0, walledEdges = 0;
		while (!stack.empty())
		{
			const int index = stack.back();
			stack.pop_back();
			const int x = index % mapSizeX, y = (index / mapSizeX) % mapSizeY, z = index / tilesPerLevel;
			for (const auto &step : Steps)
			{
				if (walled(x, y, z, step[0], step[1]))
				{
					++walledEdges;
					continue;
				}
				const int nx = x + step[0], ny = y + step[1];
				if (nx < 0 || ny < 0 || nx >= mapSizeX || ny >= mapSizeY)
				{
					++openEdges;
					continue;
				}
				const int next = indexOf(nx, ny, z);
				if (fillsTile(next)) ++walledEdges;
				else if (!roofed[next]) ++openEdges;
				else if (pocket[next] < 0)
				{
					pocket[next] = id;
					stack.push_back(next);
				}
			}
		}
		pocketOpen.push_back(openEdges >= walledEdges);
	}
	std::vector<Uint8> hangingOver(tileCount, 0);
	// (the colour most of some walls' shown faces show, the paint they lend; 0 none)
	auto mostShown = [&](std::initializer_list<const std::vector<int>*> lists)
	{
		int counts[256] = {};
		for (const std::vector<int> *list : lists)
			for (size_t at = 0; list && at < list->size(); ++at)
			{
				const int wall = (*list)[at];
				const VoxelModel *model = getModel(walls[wall].data, -1, false);
				const bool west = walls[wall].part == O_WESTWALL;
				for (int z = 0; z < Position::TileZ; ++z)
					for (int along = 0; along < Position::TileXY; ++along) ++counts[west ? model->east[z][along] : model->south[z][along]];
			}
		const int most = (int)(std::max_element(counts + 1, counts + 256) - counts);
		return counts[most] ? (Uint8)most : (Uint8)0;
	};
	// Only the upper boundary needs a lining. Physical floors and all their
	// original artwork still take precedence. Cache the finish once alongside
	// wall paint, so opening a door never repaints a cabin.
	_topLining.clear();
	const std::string &mission = _save->getMissionType();
	const std::string master = Options::getActiveMaster();
	const bool base = _enclosed && mission == "STR_BASE_DEFENSE";
	const bool ufo = base && master == "xcom1" && mapSizeZ == 2;
	const bool sub = base && master == "xcom2" && mapSizeZ == 4;
	const bool ship = !_enclosed && master == "xcom2" && mapSizeX == 30 && mapSizeY == 70 && mapSizeZ == 4
		&& (mission == "STR_CRUISE_SHIP_P1" || mission == "STR_CRUISE_SHIP_P2" || mission == "STR_CARGO_SHIP_P2");
	if (ufo || sub || ship)
	{
		const auto &blocks = _save->getFlattenedMapBlockNames();
		const int top = tileCount - tilesPerLevel;
		std::map<int, std::vector<int>> panels;
		std::vector<int> plain;
		if (ship)
		{
			for (int wall = 0; wall < (int)walls.size(); ++wall)
			{
				const WallSide &side = walls[wall];
				if (side.tile < top || side.craft || wallKind(side.data) != 2) continue;
				plain.push_back(wall);
				panels[region[side.tile]].push_back(wall);
			}
		}
		const Uint8 fallback = mostShown({ &plain });
		std::map<int, Uint8> colors;
		for (int column = 0; column < tilesPerLevel; ++column)
		{
			const int x = column % mapSizeX, y = column / mapSizeX;
			if (x / 10 >= (int)blocks.size() || y / 10 >= (int)blocks[x / 10].size()) continue;
			const std::string &block = blocks[x / 10][y / 10];
			const int index = top + column;
			Uint8 paint;
			if (ship)
			{
				const MapData *floor = _save->getTile(index)->getMapData(O_FLOOR);
				const auto found = recordOf.find(floor);
				if (!floor || found == recordOf.end() || floor->isGravLift()
					|| !shipCabin(block, floor->getDataset()->getName(), found->second, x, y)) continue;
				// Take the room's wall hue. Keep one value so furniture, which
				// sometimes splits a region, doesn't put patches on the ceiling.
				const int room = region[index];
				auto color = colors.try_emplace(room, fallback);
				if (color.second && room >= 0)
				{
					const Uint8 local = mostShown({ listOf(panels, room) });
					if (local) color.first->second = local;
				}
				if (!color.first->second) continue;
				paint = (color.first->second & 240) | 4;
			}
			else if (sub)
			{
				// The pen's lattice walls have no plain faces to sample.
				if (block != "XBASES16" && block != "XBASES17" && block != "XBASES18" && block != "XBASES19") continue;
				paint = 12 * 16 + 4; // TFTD's blue-grey steel
			}
			else
			{
				// The original lift's five-tile shaft. Shade its centre a little
				// deeper than the frame in the same taupe as the shaft walls.
				const int dx = std::abs(x % 10 - 4), dy = std::abs(y % 10 - 4);
				if (block != "XBASE_00" || dx > 2 || dy > 2) continue;
				paint = 5 * 16 + (dx == 2 || dy == 2 ? 4 : 7);
			}
			if (_topLining.empty()) _topLining.resize(tilesPerLevel);
			_topLining[column] = paint;
			for (int tile = index; tile >= 0; tile -= tilesPerLevel) _tileLights[tile].roofed = true;
		}
	}

	std::map<int, Uint8> outsideColors; // by building: the colour most of its outer walls' faces looking outdoors show, 0 none
	auto outsideColor = [&](int which)
	{
		auto found = outsideColors.find(which);
		if (found != outsideColors.end()) return found->second;
		return outsideColors[which] = mostShown({ listOf(outsideOf, which) });
	};
	int hangingCount = 0;
	for (int index = tilesPerLevel; index < tileCount; ++index)
	{
		const int below = index - tilesPerLevel;
		if (!indoors(index) || building[index] < 0 || pocket[below] < 0 || !pocketOpen[pocket[below]]) continue;
		if (!_mirrorOfTile.empty() && (_mirrorOfTile[index] >= 0 || _mirrorOfTile[below] >= 0)) continue;
		if (!(hangingOver[index] = outsideColor(building[index]))) continue;
		++hangingCount;
		// (the first frame's snapshot was taken before this: the floor is looked at again, see snapshotTile)
		if (index < (int)_tileMemos.size())
		{
			_tileMemos[index].hullFloorOf = nullptr;
			setRestless(index, true);
		}
	}
	// And the ceilings: a floor over a room, its underside looking into it, takes the paint of the room it looks into, as a
	// wall's hidden face does (the owner, GitHub issue #300: "a ceiling takes the paint of the room it looks into"; it showed
	// its top's colour, the carpet or the tiles of the room above, a roof's tar, a terrace's paving: Final Mod Pack's green
	// carpet over a plastered room): the colour most of the room's plain walls show into it as the map draws them (its outer walls'
	// inside and the walls between it and the next rooms, the walls lending its paint above), else most of its building's
	// outer walls' inside. A craft's and a UFO's rooms keep theirs (their walls lend no paint; a UFO's floors are its own, see
	// hullUndersideFloor), and so does a room the outdoors reaches into (an open door) and one without a plain wall, and a
	// room under rock (an alien base, X-COM's base, a hideout: its ceiling the rock over it, its texture shown, see underRock).
	std::map<int, Uint8> roomColors; // by room: the colour most of its walls show into it, else its building's, 0 none
	auto roomColor = [&](int room, int house)
	{
		auto found = roomColors.find(room);
		if (found != roomColors.end()) return found->second;
		Uint8 color = mostShown({ listOf(outerInsideOfRoom, room), listOf(partitionsOfRoom, room) });
		if (!color) color = mostShown({ listOf(outerInsideOfBuilding, house) });
		return roomColors[room] = color;
	};
	int ceilingCount = 0;
	for (int index = tilesPerLevel; index < tileCount; ++index)
	{
		const int below = index - tilesPerLevel;
		if (hangingOver[index] || !indoors(below) || !_save->getTile(index)->getMapData(O_FLOOR)) continue;
		if (!_mirrorOfTile.empty() && (_mirrorOfTile[index] >= 0 || _mirrorOfTile[below] >= 0)) continue;
		if (_enclosed || below / tilesPerLevel < _surfaceLevel) continue; // (under rock: the rock's texture, see underRock)
		if (!(hangingOver[index] = roomColor(region[below], building[below]))) continue;
		++ceilingCount;
		if (index < (int)_tileMemos.size())
		{
			_tileMemos[index].hullFloorOf = nullptr;
			setRestless(index, true);
		}
	}
	if (hangingCount || ceilingCount) _undersidePaintOf.swap(hangingOver);
	else _undersidePaintOf.clear();
	Log(LOG_INFO) << "OpenXcom3D: wall paint: " << buildingCount << " buildings, " << outerCount << " outer walls and " << betweenCount
		<< " walls between rooms take the paint of the side they face, " << displayCount << " displays' backs a plain wall's, " << acrossCount
		<< " walls across a room from a display its show (" << kept
		<< " keep theirs; " << pictures.size() << " pictures over walls, " << picturesLent << " lent whole), " << hangingCount << " floors over the outdoors the building's outside underneath, " << ceilingCount << " ceilings their room's paint, found in " << SDL_GetTicks() - startTick << " ms";
}

/**
 * Wall paint: the colour a wall's face the isometric art never shows takes from the side
 * it faces (see findWallPaints): the donor's shown face on the same row of voxels, read as one
 * standing before it sees it (its left end on the left), the nearest column of it where it has
 * nothing there. Only on the wall's back plane (its westmost or northmost voxels: the faces inside
 * its thickness, a window opening's jambs, are seen alike from both sides), on the voxels of its
 * own side's paint (all of them, of a wall without a window: see findWallPaints), and on the wall
 * as the map was built (its rubble keeps its own). A wall's end
 * standing in the other wall's plane (a west wall's north end inside the tile's north wall) is
 * that wall's face; any other end takes the paint at a corner only (the wall's line ends there).
 * @param hit A hit on a face looking west or north.
 * @param tileView The hit tile's snapshot.
 * @param ownColor The colour the face shows as the art has it.
 * @return The colour; 0 to keep its own.
 */
Uint8 FirstPersonView::wallPaintColor(const Hit &hit, const TileView &tileView, Uint8 ownColor, bool nextFrame) const
{
	if (Options::fpsWallPaint <= WallPaintArt || (hit.part != O_WESTWALL && hit.part != O_NORTHWALL) || hit.ghost || !ownColor
		|| hit.axis < 0 || hit.axis > 1 || _wallPaintOf.empty())
	{
		return 0;
	}
	const bool end = hit.axis != hit.part - O_WESTWALL; // a west wall's north end, a north wall's west end
	if (end)
	{
		const int other = O_WESTWALL + O_NORTHWALL - hit.part;
		const VoxelModel *otherWall = tileView.part[other];
		if (otherWall && otherWall->color[hit.voxel[2]][hit.voxel[1]][hit.voxel[0]])
		{
			Hit asOther = hit;
			asOther.part = other;
			return wallPaintColor(asOther, tileView, ownColor, nextFrame);
		}
	}
	const Uint16 paintIndex = _wallPaintOf[hit.tile * 2 + hit.part - O_WESTWALL];
	if (!paintIndex)
	{
		return 0;
	}
	const WallPaint &paint = _wallPaints[paintIndex - 1];
	if (paint.kind > Options::fpsWallPaint || !showsWall(tileView.part[hit.part], paint.wall) || (paint.paintGroup != WallPaintWhole && (ownColor >> 4) != paint.paintGroup))
	{
		return 0;
	}
	// On the wall's back plane (its westmost or northmost voxels), or at its very end, at a corner.
	if ((end && !paint.openEnd) || hit.voxel[hit.axis] != paint.wall->min[hit.axis])
	{
		return 0;
	}
	// The donor's column: seen from the west a west wall has north on the left, seen from the north
	// a north wall east; the donor's shown face, seen from the east (south), south (west).
	const VoxelModel *donor = paint.donor;
	if (paint.donorTile >= 0)
	{
		// (a display's show across the room: the frame it shows now; none once it is gone)
		const TileView &donorView = _tileViews[paint.donorTile];
		donor = nextFrame && donorView.next[paint.donorPart] ? donorView.next[paint.donorPart] : donorView.part[paint.donorPart];
		if (!showsWall(donor, paint.donor)) return 0;
	}
	const int column = hit.part == O_WESTWALL ? (paint.donorWest ? 15 - hit.voxel[1] : hit.voxel[1]) : (paint.donorWest ? hit.voxel[0] : 15 - hit.voxel[0]);
	const Uint8 *row = paint.donorWest ? donor->east[hit.voxel[2]] : donor->south[hit.voxel[2]];
	static const int Nearby[] = { 0, -1, 1, -2, 2, -3, 3 };
	for (const int offset : Nearby)
	{
		const int along = column + offset;
		if (along >= 0 && along < Position::TileXY && row[along]) return row[along];
	}
	return 0;
}

/**
 * A floor's side at the tile's edge where a wall stands on that edge (an upper storey's floor seen from outside, under
 * the outer wall's foot: a player, GitHub issue #264, "Siding on some faces uses some of the interior floor texture"):
 * the map draws the wall down to the floor there and never the floor's edge, so the side takes the wall's colour at its
 * lowest row: on the side the art shows, the wall's own; on the side it never shows, as the wall's own face there is
 * coloured (a craft's mirrored side, else its row seen from the other side, then "Wall paint"). The wall is the tile's
 * own west or north wall for a side looking west or north, the next tile's for one looking east or south.
 * @param hit What the ray hit (a floor's side).
 * @param fromLow True if the ray goes east or south (the side looks west or north).
 * @param nextFrame Whether the next frame of an animated part is shown.
 * @return The colour, or 0 when no wall stands there (the floor's own).
 */
Uint8 FirstPersonView::floorSideUnderWall(const Hit &hit, bool fromLow, bool nextFrame) const
{
	if (hit.part != O_FLOOR || hit.ghost || hit.axis < 0 || hit.axis > 1 || hit.voxel[hit.axis] != (fromLow ? 0 : Position::TileXY - 1))
	{
		return 0;
	}
	const int axis = hit.axis;
	int wallTile = hit.tile;
	if (!fromLow)
	{
		const Position where = _save->getTileCoords(hit.tile);
		if (axis == 0 ? where.x + 1 >= _save->getMapSizeX() : where.y + 1 >= _save->getMapSizeY()) return 0;
		wallTile = hit.tile + (axis == 0 ? 1 : _save->getMapSizeX());
	}
	const int wallPart = axis == 0 ? O_WESTWALL : O_NORTHWALL;
	const TileView &wallView = _tileViews[wallTile];
	const VoxelModel *wall = wallView.part[wallPart];
	if (!wall)
	{
		return 0;
	}
	const int along = hit.voxel[1 - axis];
	for (int z = 0; z < Position::TileZ; ++z)
	{
		const Uint8 own = axis == 0 ? wall->east[z][along] : wall->south[z][along];
		if (!own) continue;
		if (!fromLow) return own;
		// (the wall's back at that point: its first voxel from the west or the north, as a ray from there meets it)
		Hit asWall = hit;
		asWall.part = wallPart;
		asWall.tile = wallTile;
		asWall.voxel[2] = (Uint8)z;
		for (int across = 0; across < Position::TileXY; ++across)
		{
			const Uint8 solid = axis == 0 ? wall->color[z][along][across] : wall->color[z][across][along];
			if (solid)
			{
				asWall.voxel[axis] = (Uint8)across;
				break;
			}
		}
		Uint8 shown = mirroredColor(asWall, axis, false, nextFrame);
		if (!shown) shown = own;
		const Uint8 painted = wallPaintColor(asWall, wallView, shown, nextFrame);
		return painted ? painted : shown;
	}
	return 0;
}

static void turnFromArt(FirstPersonView::VoxelModel &model, const Surface *sprite, int yOffset, int from); // (below)

/**
 * Tells whether an animated record's frames are a light pulsing, blinking or changing its colour, not a thing in
 * motion: such a part always cross-fades softly from frame to frame (see AnimatedNearShades). Two pictures taking
 * turns are (a lift's pad, a blinking light). So are frames whose shades keep their pattern while the colours
 * change: of the pixels two successive frames both draw, in another colour, the shades (a colour's place in its
 * hue's sixteen) rise and fall together (their correlation, AnimatedPulseAlike or more on average). A dance
 * floor's tiles going through eight hues do, pixel for pixel; a piston's band moving up its rod doesn't.
 * @param mapData The tile part's record.
 * @return True for a pulse; false for a part in motion, and for one that doesn't animate.
 */
static bool pulsingFrames(const MapData *mapData)
{
	SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
	int pictures[8], count = 0;
	for (int frame = 0; frame < 8; ++frame)
	{
		const int picture = mapData->getSprite(frame);
		if (std::find(pictures, pictures + count, picture) == pictures + count) pictures[count++] = picture;
	}
	if (count <= 2 || !art)
	{
		return count == 2;
	}
	double alike = 0.0;
	int steps = 0;
	for (int frame = 0; frame < 8; ++frame)
	{
		const int now = mapData->getSprite(frame), next = mapData->getSprite((frame + 1) % 8);
		const Surface *from = art->getFrame(now), *to = art->getFrame(next);
		if (now == next || !from || !to || from->getWidth() != to->getWidth() || from->getHeight() != to->getHeight())
		{
			continue;
		}
		// (the two shades of each pixel that changes: sums for their correlation)
		double count2 = 0.0, sumA = 0.0, sumB = 0.0, sumAA = 0.0, sumBB = 0.0, sumAB = 0.0;
		for (int y = 0; y < from->getHeight(); ++y)
		{
			for (int x = 0; x < from->getWidth(); ++x)
			{
				const Uint8 before = from->getPixel(x, y), after = to->getPixel(x, y);
				if (!before || !after || before == after) continue;
				const double a = before & 15, b = after & 15;
				count2 += 1.0; sumA += a; sumB += b; sumAA += a * a; sumBB += b * b; sumAB += a * b;
			}
		}
		// (Few pixels changing, or all of one shade going to all of another: nothing moves in that.)
		double correlation = 1.0;
		if (count2 >= 16.0)
		{
			const double varA = sumAA - sumA * sumA / count2, varB = sumBB - sumB * sumB / count2, both = sumAB - sumA * sumB / count2;
			if (varA > 1e-6 && varB > 1e-6) correlation = both / std::sqrt(varA * varB);
		}
		alike += correlation;
		++steps;
	}
	return steps && alike / steps >= AnimatedPulseAlike;
}

/**
 * Works out again the colours of a model's sides the art never shows (see colorHiddenSides), for a model changed after it
 * was built: a part of our craft carved to its outline (see buildUfoModel).
 * @param model The model.
 * @param sprite The sprite it was coloured from, for its palette.
 */
void FirstPersonView::colorModelHiddenSides(VoxelModel &model, const Surface *sprite)
{
	colorHiddenSides(model, sprite);
}

/**
 * Does a model stand as a diagonal wall: its voxels a band stepping across the tile at 45 degrees, as the games' own
 * diagonal shapes are (a UFO's hull, our craft's, an X-COM base's diagonal walls; the voxel shapes of UFO, TFTD, XPiratez
 * and X-Com Files have no other slant)? A mirror on its side reflects off the flat slanted face the steps go along, not
 * off each voxel's face (the card's rays, see slantNormal in FirstPersonGpuShaders.h: a tester,
 * GitHub issue #291, "Suggestion for DIAGONAL walls which stagger back and forth on voxels, to actually have reflection
 * facing diagonal, as if the surface is flat reflective surface, even if the surface isn't actually flat?").
 * Each layer with voxels must be such a band, all of them the same way: no more than DiagonalBandWidest diagonals across
 * (the games' shapes are three), running at least DiagonalRunLeast diagonals along without a gap (a tile's diagonal is 31;
 * a line one voxel thin steps every other one); and the band stands DiagonalLayersLeast layers high or more. Anything else
 * in the model (a post, a floor, a corner where two walls meet) makes it no diagonal wall: its faces stay as they are.
 * @param model The model.
 * @return 0 no; 1 a band from the tile's north-west corner to its south-east (x - y the same along it); 2 from its
 *         north-east corner to its south-west (x + y the same).
 */
int FirstPersonView::diagonalWallOf(const VoxelModel &model)
{
	const int DiagonalBandWidest = 5, DiagonalRunLeast = 12, DiagonalLayersLeast = 4;
	if (model.empty)
	{
		return 0;
	}
	for (int slant = 1; slant <= 2; ++slant)
	{
		int layers = 0;
		bool band = true;
		for (int z = 0; z < 24 && band; ++z)
		{
			// (across: which diagonal of the slant a voxel is on; along: where on it)
			int acrossLow = INT_MAX, acrossHigh = INT_MIN, alongLow = INT_MAX, alongHigh = INT_MIN;
			bool along[31] = {};
			for (int y = 0; y < 16; ++y)
				for (int x = 0; x < 16; ++x)
				{
					if (!model.color[z][y][x]) continue;
					const int across = slant == 1 ? x - y : x + y, at = slant == 1 ? x + y : x - y + 15;
					acrossLow = std::min(acrossLow, across);
					acrossHigh = std::max(acrossHigh, across);
					alongLow = std::min(alongLow, at);
					alongHigh = std::max(alongHigh, at);
					along[at] = true;
				}
			if (alongLow == INT_MAX) continue;
			++layers;
			band = acrossHigh - acrossLow < DiagonalBandWidest && alongHigh - alongLow >= DiagonalRunLeast;
			for (int at = alongLow + 1; band && at < alongHigh; ++at)
			{
				band = along[at] || along[at + 1]; // (a gap of two diagonals ends the run)
			}
		}
		if (band && layers >= DiagonalLayersLeast)
		{
			return slant;
		}
	}
	return 0;
}

/**
 * Gets the voxel colour model of a MapData record (a tile part) shown with a given sprite
 * (animation frame), building it on first use (see buildModel). A view that shares another
 * view's models (the small extra view) asks that view instead.
 * @param mapData The tile part's record.
 * @param spriteIndex The frame of the record's surface set; -1 for its first animation frame.
 * @param cutout Leave out the voxels whose sprite pixel is transparent: used for the frames of
 *        a UFO door sliding open, where the door has gone.
 * @param loneLift The record is a grav lift's floor, here on a tile with no other over or under it
 *        (see liftAt): it is a floor like any other here, even where it is a lift elsewhere on the map.
 * @return The model; it stays valid until the battle changes (setSavedBattleGame).
 */
const FirstPersonView::VoxelModel *FirstPersonView::getModel(const MapData *mapData, int spriteIndex, bool cutout, bool loneLift)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->getModel(mapData, spriteIndex, cutout, loneLift);
	}
	if (spriteIndex < 0)
	{
		spriteIndex = mapData->getSprite(0);
	}
	// (A lone lift's floor differs from the record's model only where the record is a lift somewhere else on the map.)
	loneLift = loneLift && mapData->isGravLift() && mapData->getObjectType() == O_FLOOR && liftInUse(mapData);
	// One key for record, frame, lone lift and cut-out: the record's address in the high bits, the frame (14 bits), the
	// lone lift flag and the cut-out flag (the lowest bit) below it.
	const Uint64 key = ((Uint64)(uintptr_t)mapData << 16) | ((Uint64)(spriteIndex & 0x3FFF) << 2) | (loneLift ? 2 : 0) | (cutout ? 1 : 0);
	auto found = _models.find(key);
	if (found == _models.end())
	{
		// A later frame whose art is the first frame's, pixel for pixel (a mod's wall with two sprite
		// numbers for one picture: XPiratez's NUKE_CITY_2), is the first frame's model: the part
		// doesn't animate at all. As a model of its own it "pulsed" (a player, GitHub issue #157):
		// what goes by the model, a wall's paint on its hidden face (see findWallPaints), held for
		// the first frame only, one tick in eight.
		const int firstSprite = mapData->getSprite(0);
		auto sameArt = _sameArtModels.find(key);
		if (sameArt != _sameArtModels.end())
		{
			return sameArt->second;
		}
		if (spriteIndex != firstSprite)
		{
			SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
			const Surface *first = art ? art->getFrame(firstSprite) : nullptr, *frame = art ? art->getFrame(spriteIndex) : nullptr;
			bool same = first && frame && first->getWidth() == frame->getWidth() && first->getHeight() == frame->getHeight();
			for (int y = 0; same && y < first->getHeight(); ++y)
			{
				same = std::equal(first->getRaw(0, y), first->getRaw(0, y) + first->getWidth(), frame->getRaw(0, y));
			}
			if (same)
			{
				const VoxelModel *firstModel = getModel(mapData, firstSprite, cutout, loneLift);
				_sameArtModels.emplace(key, firstModel);
				return firstModel;
			}
		}
		// Not built yet: build it in place (the map keeps it at the same address from then on). A later frame of a
		// part that animates is built as the kind of part its first frame is (see buildModel).
		// And a part without voxels is, in every frame, the kind of ghost any one of its frames makes it (see partKind).
		const VoxelModel *firstFrame = spriteIndex != firstSprite ? getModel(mapData, firstSprite, cutout, loneLift) : nullptr;
		// The rotor turns at draw time. Its housing and wall paint stay still.
		if (firstFrame && firstFrame->ventFan)
		{
			_sameArtModels.emplace(key, firstFrame);
			return firstFrame;
		}
		if (const VoxelModel *kind = partKind(mapData, cutout, loneLift)) firstFrame = kind;
		found = _models.emplace(key, VoxelModel()).first;
		buildModel(mapData, spriteIndex, cutout, found->second, firstFrame, loneLift);
		found->second.pulse = pulsingFrames(mapData);
		// (A later frame knows its record's first frame: a wall's paint goes by the wall, whichever frame it shows. Held by
		// the first frame's model alone, an animated wall's back took the paint one tick in four: a player, GitHub issue #264.)
		found->second.frameOf = spriteIndex != firstSprite ? getModel(mapData, firstSprite, cutout, loneLift) : nullptr;
		// (A thing in motion round its own upright axis, named in the mod's table: this frame's shape turned from this frame's art. See turnedFrom.)
		const int turned = cutout || found->second.empty || found->second.ghostly ? -1 : turnedFrom(mapData);
		if (turned >= 0)
		{
			const Surface *sprite = mapData->getDataset()->getSurfaceset()->getFrame(spriteIndex);
			turnFromArt(found->second, sprite, mapData->getYOffset(), turned);
			if (!found->second.empty) colorHiddenSides(found->second, sprite);
		}
		// The part's own ghost (VoxelModel::ghost): a floor drawn as a box of liquid, its surface
		// (see buildLiquid); a floor or wall whose voxels leave out most of its art, the rest of it
		// (see buildArtFill); an object the art draws as a block of crops, the block (see
		// buildCropBlock).
		if (found->second.liquidHeight || found->second.artFill || found->second.cropBlock)
		{
			VoxelModel &ghost = _ghostModels.emplace(key, VoxelModel()).first->second;
			clearModel(ghost);
			const Surface *sprite = mapData->getDataset()->getSurfaceset()->getFrame(spriteIndex);
			if (found->second.liquidHeight)
			{
				buildLiquid(ghost, sprite, found->second.liquidHeight, mapData->getYOffset());
			}
			else if (found->second.artFill)
			{
				buildArtFill(ghost, found->second, sprite, mapData->getObjectType(), mapData->getYOffset());
			}
			else
			{
				buildCropBlock(ghost, sprite, found->second.cropBlock, mapData->getYOffset());
			}
			found->second.ghost = ghost.empty ? nullptr : &ghost;
		}
		// A pane of glass broken (its "die" record): the edges left standing in its frame (see addBrokenPaneEdges) are its
		// ghost, seen through and never in the way, as the parts without shape are: the game's shape there is only the shards
		// on the floor, shots and sight pass (a player, GitHub issue #300: "Broken glass wall remains, should be ghost object
		// effect, since they don't exist hitbox wise"). With "Parts without shape" off, solid as before (see buildModel).
		if (!cutout && Options::fpsGhostParts != 0 && !found->second.ghostly && !found->second.ghost)
		{
			auto edges = std::make_unique<VoxelModel>();
			clearModel(*edges);
			addBrokenPaneEdges(mapData, found->second, *edges);
			if (!edges->empty)
			{
				VoxelModel &ghost = _ghostModels.insert_or_assign(key, std::move(*edges)).first->second; // (over an empty ghost of its own)
				ghost.ghostly = true;
				colorHiddenSides(ghost, mapData->getDataset()->getSurfaceset()->getFrame(spriteIndex));
				found->second.ghost = &ghost;
			}
		}
	}
	return &found->second;
}

/**
 * Is a floor the game calls a grav lift one on this map: has some tile it floors another grav lift's floor directly
 * over or under it? The game floats a unit up or down only from one such floor to another, so a single one is no
 * lift. Found once for a record and kept for the battle.
 * @param floor The floor's record (a grav lift's).
 * @return True if it is a lift somewhere on the map.
 */
bool FirstPersonView::liftInUse(const MapData *floor) const
{
	auto known = _liftRecords.find(floor);
	if (known != _liftRecords.end()) return known->second;
	bool used = false;
	const int level = _save->getMapSizeX() * _save->getMapSizeY(), tiles = _save->getMapSizeXYZ();
	for (int index = 0; index < tiles && !used; ++index)
	{
		if (_save->getTile(index)->getMapData(O_FLOOR) != floor) continue;
		for (int other : { index - level, index + level })
		{
			if (other < 0 || other >= tiles) continue;
			const MapData *beside = _save->getTile(other)->getMapData(O_FLOOR);
			used = used || (beside && beside->isGravLift());
		}
	}
	_liftRecords[floor] = used;
	return used;
}

/**
 * Is a tile's floor a lift: a grav lift's, with another grav lift's floor directly over or under it? The game floats
 * a unit up or down only from one such floor to the next (Pathfinding), so one on its own is no lift, whatever its
 * record is elsewhere: a floor like any other, with no beam and no see-through pad (a player, GitHub issue #265: "is
 * there a navigable path directly up? ... directly down? If not, don't apply"; the X-Com Files' maps lay single ones).
 * @param tileIndex The tile.
 * @return True if it is a lift.
 */
bool FirstPersonView::liftAt(int tileIndex) const
{
	const Tile *tile = _save->getTile(tileIndex);
	const MapData *floor = tile ? tile->getMapData(O_FLOOR) : nullptr;
	if (!floor || !floor->isGravLift()) return false;
	const int level = _save->getMapSizeX() * _save->getMapSizeY(), tiles = _save->getMapSizeXYZ();
	for (int other : { tileIndex - level, tileIndex + level })
	{
		if (other < 0 || other >= tiles) continue;
		const MapData *beside = _save->getTile(other)->getMapData(O_FLOOR);
		if (beside && beside->isGravLift()) return true;
	}
	return false;
}

/**
 * The kind of ghost a part that animates and has no voxels is drawn as, in all its frames: what
 * the first of its frames that gets a ghost at all is made (low art standing up, a block, a plain
 * ghost: see buildModel), read off that frame's art. A flame's frames differ enough that some
 * were low art, drawn solid, some a see-through ghost and some nothing: XPiratez's campfire
 * stood as a yellow pillar, then as red streaks, then vanished (a player, GitHub issue #134).
 * Worked out once for a record and kept.
 * @return A model holding the kind (its ghostKind, reliefRises and cropBlock; nothing else of it
 *         is meant to be drawn), or null for a part that doesn't animate or has voxels of its own.
 */
const FirstPersonView::VoxelModel *FirstPersonView::partKind(const MapData *mapData, bool cutout, bool loneLift)
{
	bool animates = false;
	for (int frame = 1; frame < 8 && !animates; ++frame) animates = mapData->getSprite(frame) != mapData->getSprite(0);
	if (!animates)
	{
		return nullptr;
	}
	const Uint64 key = ((Uint64)(uintptr_t)mapData << 2) | (loneLift ? 2 : 0) | (cutout ? 1 : 0);
	auto found = _partKinds.find(key);
	if (found == _partKinds.end())
	{
		found = _partKinds.emplace(key, VoxelModel()).first;
		VoxelModel &kind = found->second;
		for (int frame = 0; frame < 8; ++frame)
		{
			buildModel(mapData, mapData->getSprite(frame), cutout, kind, nullptr, loneLift);
			if (kind.ghostKind != 0 || !kind.empty)
			{
				break; // (a ghost: that kind; or voxels of its own: it follows its first frame instead, see getModel)
			}
		}
		// A flame (an object that lights its surroundings, by the game's rules, has no voxels, and whose art's outline changes as it burns: a campfire, a torch's
		// fire) is no ghost of any kind: its art stands on the tile as a sprite, each frame flowing into the next, as
		// the game's own fire does (see drawFire). With "Parts without shape" off it isn't drawn, as any such part.
		if (kind.empty || kind.ghostKind != 0)
		{
			// A flame's outline changes from frame to frame. A machine with lights that blink keeps its
			// outline, and is a ghost as any part without shape (a player, GitHub issue #150: the consoles
			// of XPiratez's radar room, which light the room, stood as flat pictures turned to the eye,
			// and hung through the floor seen from below).
			bool outlineChanges = false;
			if (SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr)
			{
				const Surface *first = art->getFrame(mapData->getSprite(0));
				for (int frame = 1; first && frame < 8 && !outlineChanges; ++frame)
				{
					const Surface *other = art->getFrame(mapData->getSprite(frame));
					if (!other || other == first) continue;
					if (other->getWidth() != first->getWidth() || other->getHeight() != first->getHeight())
					{
						outlineChanges = true;
						break;
					}
					for (int y = 0; y < first->getHeight() && !outlineChanges; ++y)
						for (int x = 0; x < first->getWidth() && !outlineChanges; ++x)
							outlineChanges = (first->getPixel(x, y) != 0) != (other->getPixel(x, y) != 0);
				}
			}
			if (outlineChanges && Options::fpsGhostParts != 0 && !cutout && mapData->getObjectType() == O_OBJECT && mapData->getLightSource() > 0)
			{
				clearModel(kind);
				kind.ghostKind = 5;
				_flameParts.insert(mapData);
				Log(LOG_VERBOSE) << "OpenXcom3D: a flame drawn as a sprite: " << mapData->getDataset()->getName() << ", its art's frames " << mapData->getSprite(0) << " to " << mapData->getSprite(7);
			}
		}
	}
	const VoxelModel &kind = found->second;
	return kind.ghostKind != 0 || kind.empty ? &kind : nullptr;
}

/**
 * Gets the leafy model of a mass of foliage (see foliageArt, carveLeaves): the part's model with
 * holes in it, for a tile where it hangs with no floor under it (a tree's crown). Built on first
 * use, as getModel's.
 * @param mapData The tile part's record.
 * @param spriteIndex The frame of the record's surface set.
 * @return The model; it stays valid until the battle changes.
 */
const FirstPersonView::VoxelModel *FirstPersonView::leafyModel(const MapData *mapData, int spriteIndex)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->leafyModel(mapData, spriteIndex);
	}
	const Uint64 key = ((Uint64)(uintptr_t)mapData << 16) | ((Uint64)(spriteIndex & 0x7FFF) << 1);
	auto found = _leafyModels.find(key);
	if (found == _leafyModels.end())
	{
		found = _leafyModels.emplace(key, VoxelModel()).first;
		buildModel(mapData, spriteIndex, false, found->second);
		carveLeaves(found->second, (unsigned)spriteIndex * 2654435761u);
		colorHiddenSides(found->second, mapData->getDataset()->getSurfaceset()->getFrame(spriteIndex));
	}
	return &found->second;
}

/**
 * Gets the sprite frames of a MapData record: the sprite index of each of its 8 animation
 * frames, the pixel buffer of each (to tell which frame a tile shows by comparing buffers), and
 * whether it animates at all. Looked up once per record and kept; a view that shares another
 * view's models asks that view.
 * @param mapData The tile part's record.
 */
const FirstPersonView::Frames &FirstPersonView::getFrames(const MapData *mapData)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->getFrames(mapData);
	}
	auto found = _frames.find(mapData);
	if (found == _frames.end())
	{
		// First time: read the 8 frames from the record and its surface set. It animates if
		// any frame differs from the first.
		Frames frames;
		frames.animated = false;
		SurfaceSet *surfaceSet = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
		for (int frame = 0; frame < 8; ++frame)
		{
			frames.sprite[frame] = mapData->getSprite(frame);
			const Surface *surface = surfaceSet ? surfaceSet->getFrame(frames.sprite[frame]) : nullptr;
			frames.buffer[frame] = surface ? surface->getBuffer() : nullptr;
			frames.animated |= frames.sprite[frame] != frames.sprite[0];
		}
		found = _frames.emplace(mapData, frames).first;
	}
	return found->second;
}

/**
 * Builds the voxel colour model of a MapData record (a tile part) shown with one sprite frame.
 *
 * Which voxels are solid comes from the record's LOFT templates, exactly as the game's line of
 * fire reads them (TileEngine::voxelCheck): a tile is 16x16 voxels across and 24 high, and each
 * of its 12 layers of two voxels has a LOFT template, 16 rows of 16 bits (bit 15 - x for voxel
 * x). Each solid voxel's colour comes from the isometric sprite, at the pixel the voxel
 * projects to (see the comment in the loop). Then the plate tops are fitted, the hidden sides
 * coloured, and the glow of a lamp found.
 * @param mapData The tile part's record.
 * @param spriteIndex The frame of the record's surface set to colour it from.
 * @param cutout Leave out the voxels whose pixel is transparent (a sliding UFO door's frames).
 * @param model Where to build it.
 * @param firstFrame A later frame's: what its first frame was built as (see getModel), or null.
 * @param loneLift A grav lift's floor on a tile with no other over or under it: a floor like any other (see getModel).
 */
void FirstPersonView::buildModel(const MapData *mapData, int spriteIndex, bool cutout, VoxelModel &model, const VoxelModel *firstFrame, bool loneLift) const
{
	clearModel(model);
	model.wayThrough = (mapData->getObjectType() == O_WESTWALL || mapData->getObjectType() == O_NORTHWALL)
		&& (mapData->isDoor() || mapData->isUFODoor() || mapData->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST);

	// The sprite frame to colour it from; without one it stays empty.
	const Surface *sprite = nullptr;
	if (mapData->getDataset() && mapData->getDataset()->getSurfaceset())
	{
		sprite = mapData->getDataset()->getSurfaceset()->getFrame(spriteIndex);
	}
	if (!sprite)
	{
		return;
	}

	// A UFO part's art may have holes drawn in solid black (the inside of its curved hull, see
	// findHollowPixels): the voxels behind them are painted like their neighbours instead
	// (fillHollowVoxels). The sprite's palette tells black; while it's still all black (the
	// battle not shown yet), the mod's battlescape palette.
	std::vector<char> hollowPixels;
	std::vector<int> hollowVoxels;
	bool hasHollows = false;
	if (_ufoDataSets.count(mapData->getDataset()->getName()))
	{
		const SDL_Palette *spritePalette = const_cast<Surface*>(sprite)->getSurface()->format->palette;
		const SDL_Color *palette = spritePalette && spritePalette->ncolors >= 256 ? spritePalette->colors : nullptr;
		int brightness = 0;
		for (int index = 0; palette && index < 256; ++index) brightness += palette[index].r + palette[index].g + palette[index].b;
		if (!brightness)
		{
			const Palette *modPalette = _game->getMod()->getPalette("PAL_BATTLESCAPE", false);
			palette = modPalette ? modPalette->getColors() : nullptr;
		}
		hasHollows = palette && findHollowPixels(sprite, palette, hollowPixels);
	}

	// The most common drawn (not transparent) colour of the sprite, for voxels that project
	// onto transparent pixels (not counting the holes in the art, unless that's all there is).
	// A sprite with no pixels at all is invisible in the isometric view too, so keep it empty.
	int histogram[256] = {}, holeHistogram[256] = {};
	for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
	{
		for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX)
		{
			int *counts = hasHollows && hollowPixels[spriteY * sprite->getWidth() + spriteX] ? holeHistogram : histogram;
			counts[sprite->getPixel(spriteX, spriteY)]++;
		}
	}
	Uint8 fallbackColor = (Uint8)(std::max_element(histogram + 1, histogram + 256) - histogram);
	if (histogram[fallbackColor] == 0)
	{
		fallbackColor = (Uint8)(std::max_element(holeHistogram + 1, holeHistogram + 256) - holeHistogram);
		if (holeHistogram[fallbackColor] == 0)
		{
			return;
		}
	}

	// The record's number in its data set: the mod's tables (windows, shapes) go by it.
	MapDataSet *dataSet = mapData->getDataset();
	int record = -1;
	for (size_t index = 0; index < dataSet->getSize() && record < 0; ++index)
	{
		if (dataSet->getObject(index) == mapData) record = (int)index;
	}

	// Is this record a window (declared by the mod, by data set and record number, and shaped
	// like one, see looksLikeWindow), and which of its colours are glass?
	const std::vector<Uint16> *loftData = _game->getMod()->getVoxelData();
	const RuleFirstPerson &firstPerson = _game->getMod()->getFirstPerson();
	const std::bitset<256> *glassColors = nullptr;
	if (const RuleFirstPerson::Windows *windows = firstPerson.getWindows(dataSet->getName()))
	{
		if (windows->records.count(record) && looksLikeWindow(mapData, *loftData)) glassColors = &windows->glass;
	}

	// A record the game gives no voxels may have a shape in the mod's table (`firstPerson:
	// shapes:`). One that isn't a ghost (a floor: TFTD's sea, which showed the ground outside the
	// map through it) is built here as if the game had given it those voxels, its rows of voxels
	// standing in for the LOFT templates' (bit 15 - x for x, as theirs); a ghost after the loop.
	// (Or one whose voxels the art never shows, `gameVoxels: false`: TFTD's rising bubbles, a plate of voxels under a few
	// drifting dots, built solid in a fallback colour that shaded into the deep's background black, floating slabs on every
	// level of their column: a player, GitHub issue #319. Its voxels are set aside for its shape's boxes; without boxes,
	// nothing is built.)
	const RuleFirstPerson::Shape *tableShape = firstPerson.getShape(dataSet->getName(), record, Options::getActiveMaster());
	if (tableShape && tableShape->smallScout)
	{
		if (buildSmallScout(model, *dataSet, record, spriteIndex))
		{
			colorHiddenSides(model, sprite);
			findGlow(model);
			return;
		}
		tableShape = nullptr;
	}
	const RuleFirstPerson::Shape *shape = tableShape && (!tableShape->gameVoxels || hasNoVoxels(mapData, *loftData)) ? tableShape : nullptr;
	const bool voxelsSetAside = shape && !shape->gameVoxels;
	std::array<std::array<Uint16, Position::TileXY>, Position::TileZ> shapeRows = {};
	const bool solidShape = shape && !shape->ghost && !cutout;
	// The sea (the mod's water floors) is drawn as waves on its top (see waterColor), and whole:
	// its shape isn't cut to the art, whose few transparent pixels at a tile's corner left holes
	// through to the bottom of the map.
	const bool waterFloor = mapData->getObjectType() == O_FLOOR && firstPerson.isWater(dataSet->getName(), record);
	if (solidShape)
	{
		for (const auto &box : shape->boxes)
			for (int z = box[2]; z <= box[5]; ++z)
				for (int y = box[1]; y <= box[4]; ++y)
					for (int x = box[0]; x <= box[3]; ++x) shapeRows[z][y] |= (Uint16)(1 << (15 - x));
	}

	// An object whose game shape is a scatter of lone voxels on some layers (palm fronds, see scatteredLayers): on those
	// layers it is made from its art instead, as leaves a few voxels deep. Each drawn pixel of the art stands for the
	// line of voxels the map would see through it (east, south and up together); of that line inside the tile only
	// those within ScatterLeafHalf steps of its middle are kept, the middle pulled into the tile where the line is
	// short (the art's top rows lie at the tile's back). From the map's angle the leaves are the art; from the ground
	// a thin crown of them, no pillars. Shots still meet the game's own scatter.
	const Uint16 leafLayers = solidShape || cutout || voxelsSetAside ? 0 : scatteredLayers(mapData, *loftData);
	if (leafLayers)
	{
		const int artYOffset = mapData->getYOffset();
		const int width = sprite->getWidth(), height = sprite->getHeight();
		std::vector<int> lineFrom((size_t)width * height, INT_MAX), lineTo((size_t)width * height, INT_MIN);
		auto pixelOf = [&](int x, int y, int z, int &pixel) {
			const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + artYOffset;
			if (spriteX < 0 || spriteY < 0 || spriteX >= width || spriteY >= height || !sprite->getPixel(spriteX, spriteY)) return false;
			pixel = spriteY * width + spriteX;
			return true;
		};
		for (int z = 0; z < Position::TileZ; ++z)
		{
			if (!((leafLayers >> (z / 2)) & 1)) continue;
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					int pixel = 0;
					if (!pixelOf(x, y, z, pixel)) continue;
					lineFrom[pixel] = std::min(lineFrom[pixel], x + y);
					lineTo[pixel] = std::max(lineTo[pixel], x + y);
				}
		}
		for (int z = 0; z < Position::TileZ; ++z)
		{
			if (!((leafLayers >> (z / 2)) & 1)) continue;
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					int pixel = 0;
					if (!pixelOf(x, y, z, pixel)) continue;
					// (a step along the line is two in x + y)
					const int from = lineFrom[pixel], to = lineTo[pixel], half = 2 * ScatterLeafHalf;
					const int middle = to - from <= 2 * half ? (from + to) / 2 : std::clamp(Position::TileXY, from + half, to - half);
					if (std::abs(x + y - middle) <= half) shapeRows[z][y] |= (Uint16)(1 << (15 - x));
				}
		}
	}

	// A wall's or door's art with holes in it (a glass door's panes, a fence's gaps, see
	// findArtHoles): the voxels behind them are seen through. Not a UFO's walls, whose art's
	// holes are painted over (see findHollowPixels), nor objects (big things drawn tile by tile).
	std::vector<char> artHoles;
	const bool wallArt = (mapData->getObjectType() == O_WESTWALL || mapData->getObjectType() == O_NORTHWALL) && !hasHollows
		&& !_ufoDataSets.count(dataSet->getName());
	const bool hasArtHoles = wallArt && findArtHoles(sprite, artHoles); // (the holes, none or some, are found for any such wall)
	// A pane of glass (see paneOfGlass): the voxels behind its pane are window glass, a smooth
	// see-through tint of what lies behind, its frame solid.
	std::vector<char> pane;
	bool paintedPane = false;
	const bool glassPane = wallArt && !cutout && paneOfGlass(mapData, sprite, artHoles, *loftData, getPalette(), pane, paintedPane); // (painted glass has no holes)
	// On the game's own voxels a pane is glass only where its window is (see paneHoleSpans): the art
	// round it (a shop's wall round its small window) stays solid. Painted glass has no holes: its
	// whole pane is glass.
	std::vector<char> windowGlass;
	if (glassPane && !paintedPane)
	{
		paneHoleSpans(sprite, artHoles, windowGlass);
	}
	const std::vector<char> &glassPixels = paintedPane ? pane : windowGlass;

	// A wall drawn flat: a north wall's art on the right half of its sprite alone, a west wall's on the left half, a
	// plain slab's face as the map's eye sees it, standing on the tile's edge. The game's shape gives the wall two or
	// three voxels of thickness, and read voxel by voxel each layer behind the edge takes the art a voxel further
	// east (or south) and a voxel higher: the face turned to the room showed the drawing shifted so, its top rows gone
	// over the wall's top and its end columns off the art. A wall of panes drawn as a grid, a line down each pane's
	// end and one along its top, had no top lines and its end lines doubled (a player, GitHub issue #233, "texture is
	// meant to be a GRID, but seemingly 2 parts are omitted as black"). So every layer of such a wall reads the art
	// as the layer on the tile's edge does. Not a wall with glass, holes or a shape of the mod's (their own readings
	// go voxel by voxel), nor one thicker than WallPlaneThick, nor a door's leaves.
	int wallPlane = -1; // (the axis the wall is thin along: 0 a west wall's, 1 a north wall's; -1: read voxel by voxel)
	if (wallArt && !glassPane && !hasArtHoles && !solidShape && !cutout && !mapData->isDoor() && !mapData->isUFODoor())
	{
		const bool north = mapData->getObjectType() == O_NORTHWALL;
		bool flat = true, any = false;
		for (int spriteY = 0; spriteY < sprite->getHeight() && flat; ++spriteY)
			for (int spriteX = 0; spriteX < sprite->getWidth() && flat; ++spriteX)
			{
				if (!sprite->getPixel(spriteX, spriteY)) continue;
				any = true;
				flat = north ? spriteX >= 16 - WallPlaneSlack : spriteX < 16 + WallPlaneSlack;
			}
		int thinFrom = Position::TileXY, thinTo = -1;
		for (int z = 0; z < Position::TileZ && flat && any; ++z)
		{
			const size_t loftStart = mapData->getLoftID(z / 2) * 16;
			if (loftStart + 16 > loftData->size()) continue;
			for (int y = 0; y < Position::TileXY; ++y)
			{
				const Uint16 loftRow = (*loftData)[loftStart + y];
				for (int x = 0; loftRow && x < Position::TileXY; ++x)
				{
					if (!(loftRow & (1 << (15 - x)))) continue;
					thinFrom = std::min(thinFrom, north ? y : x);
					thinTo = std::max(thinTo, north ? y : x);
				}
			}
		}
		if (flat && any && thinTo >= 0 && thinTo < WallPlaneThick) wallPlane = north ? 1 : 0;
	}

	// What is left of a door struck down, where a unit can walk through it: a wall or an object that is some door's
	// destroyed version in its set and costs time units to cross, not all of them. Its art is rubble on the floor;
	// the shape some sets give it is the door's own slab, half as high or more, and its voxels behind no art took
	// the nearest colour or the part's plain one: a wall where the door had been, that units walked through
	// (players: "the wall texture was there while they walked through"). Of such a part only the voxels its art
	// draws are made.
	bool doorRemains = false;
	if (!cutout && !solidShape && mapData->getObjectType() != O_FLOOR && !mapData->isDoor() && !mapData->isUFODoor()
		&& mapData->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST && record >= 0)
	{
		for (size_t other = 0; other < dataSet->getSize() && !doorRemains; ++other)
		{
			const MapData *door = dataSet->getObject(other);
			doorRemains = door && door != mapData && (door->isDoor() || door->isUFODoor()) && door->getDieMCD() == record;
		}
	}

	const int artOrigin = wallPlane == 0 && !shape && !glassColors && !hasHollows
		&& completeWestFace(*mapData, *loftData, *sprite) ? 15 : 16;
	const int rampLayer = mapData->getObjectType() == O_OBJECT && !shape && !leafLayers && !cutout
		&& !doorRemains && !glassColors && !hasHollows ? rampSeamLayer(*mapData, *loftData, *sprite) : -1;

	// Go through the tile's voxels, layer by layer from the bottom (z), row by row from the
	// north (y), west to east (x).
	const int yOffset = mapData->getYOffset();
	const int nudgeCount = cutout ? 3 : (int)(sizeof(SpriteNudges) / sizeof(SpriteNudges[0]));
	for (int z = 0; z < Position::TileZ; ++z)
	{
		// The LOFT template of this voxel's layer (each template covers two voxel layers).
		const size_t loftStart = mapData->getLoftID(z / 2) * 16;
		if (!solidShape && loftStart + 16 > loftData->size())
		{
			continue;
		}
		for (int y = 0; y < Position::TileXY; ++y)
		{
			const bool leafLayer = (leafLayers >> (z / 2)) & 1; // (made from the art: see leafLayers)
			const Uint16 loftRow = solidShape || leafLayer ? shapeRows[z][y] : voxelsSetAside ? (Uint16)0
				: (y == 3 && z / 2 == rampLayer) ? (Uint16)0xffff : (*loftData)[loftStart + y];
			if (!loftRow)
			{
				continue;
			}
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!(loftRow & (1 << (15 - x))))
				{
					continue;
				}
				// Where this voxel lands in the 32x40 sprite. The art is 2:1 dimetric: the
				// tile's floor is a diamond 32 pixels wide and 16 high at the bottom of the
				// sprite, its top corner (voxel 0, 0, 0: the tile's north-west corner) at
				// pixel (16, 24). One voxel east (+x) is one pixel right and half a pixel down,
				// one voxel south (+y) one pixel left and half a pixel down, one voxel up (+z)
				// one pixel up. The map draws this sprite yOffset pixels higher than usual, so
				// the voxel lands that many rows further down in it. A line of voxels going
				// east, south and up together lands on the same pixel, so they all take the
				// colour of the front one, the one the art shows (hence colorHiddenSides).
				// (a wall drawn flat: every layer as the one on the tile's edge, see wallPlane)
				const int artX = wallPlane == 0 ? 0 : x, artY = wallPlane == 1 ? 0 : y;
				const int spriteX = std::clamp(artOrigin + artX - artY, 0, sprite->getWidth() - 1);
				const int spriteY = 24 + (artX + artY) / 2 - z + yOffset;

				// The pixel's colour, or if the art left it transparent the nearest drawn pixel
				// up or down the column (a pixel outside the sprite counts as transparent).
				Uint8 color = 0;
				int nudge = 0;
				for (; nudge < nudgeCount; ++nudge)
				{
					color = sprite->getPixel(spriteX, spriteY + SpriteNudges[nudge]);
					if (color) break;
				}
				if ((solidShape || leafLayer) && !waterFloor && !sprite->getPixel(spriteX, spriteY))
				{
					continue; // a shape the mod gave keeps to the art's outline (see buildShape), and leaves made from it
				}
				if (doorRemains && !sprite->getPixel(spriteX, spriteY))
				{
					continue; // a struck-down door's remains are what their art draws (see doorRemains)
				}
				if (!color)
				{
					if (cutout) continue; // that part of the door has slid away
					color = fallbackColor;
				}
				else if (hasHollows && hollowPixels[(spriteY + SpriteNudges[nudge]) * sprite->getWidth() + spriteX])
				{
					hollowVoxels.push_back((z * 16 + y) * 16 + x); // a hole in the art: painted after
				}

				// Store the voxel: its colour, whether it is window glass or behind a hole in the art,
				// and the bounding box.
				model.color[z][y][x] = color;
				if (glassColors && glassColors->test(color))
				{
					model.glass[z][y] |= (Uint16)(1 << x), _anyGlass = true;
				}
				if (glassPane && spriteY >= 0 && spriteY < sprite->getHeight() && glassPixels[spriteY * sprite->getWidth() + spriteX])
				{
					model.glass[z][y] |= (Uint16)(1 << x), _anyGlass = true;
				}
				else if (hasArtHoles && spriteY >= 0 && spriteY < sprite->getHeight() && artHoles[spriteY * sprite->getWidth() + spriteX])
				{
					model.clear[z][y] |= (Uint16)(1 << x);
				}
				model.empty = false;
				const int voxel[3] = { x, y, z };
				for (int axis = 0; axis < 3; ++axis)
				{
					model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
					model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
				}
			}
		}
	}

	const bool prismWall = wallArt && !shape && !cutout && !mapData->isDoor() && !mapData->isUFODoor()
		&& yOffset == 0 && !doorRemains && !paintedPane && !glassColors
		&& paintPrismWall(model, *sprite, *mapData);

	// The art's top edge (a tester, GitHub issue #300, "Jagged metal on a ufo siding"). Where x + y is even a voxel's middle lands
	// between two rows of the art: it took the lower one, where its side is drawn, and its top face is drawn in the row above.
	// The art draws a wall's top as a rim a pixel thin, stepping a row every two pixels; where its steps fall the other way
	// from the voxels', every other voxel of the top layer took the rim and the next the darker hull under it: teeth along the
	// top of every UFO's hull pieces on its west side (U_EXT02's records 2 and 8 in UFO and in mods: the pods and the siding of
	// Final Mod Pack's Battleship), though the map draws one unbroken rim. So a voxel on top of its column whose middle lands
	// between two rows takes the row above where that colour is its neighbours' (those on top of theirs, on its layer) more
	// often than the one it took: a rim runs on as the map draws it, and art that already ran on keeps its look. Not floors
	// (their edges, see below), nor glass and the holes in the art.
	if (mapData->getObjectType() != O_FLOOR && !model.empty && !prismWall)
	{
		Uint8 taken[24][16][16];
		std::memcpy(taken, model.color, sizeof(taken));
		auto onTop = [&taken](int x, int y, int z) { return taken[z][y][x] && (z == Position::TileZ - 1 || !taken[z + 1][y][x]); };
		auto alike = [](Uint8 one, Uint8 other) { return one && other && (one >> 4) == (other >> 4) && std::abs((one & 15) - (other & 15)) <= 1; };
		static const int Beside[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (int z = model.min[2]; z <= model.max[2]; ++z)
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					const int artX = wallPlane == 0 ? 0 : x, artY = wallPlane == 1 ? 0 : y;
					if (!onTop(x, y, z) || ((artX + artY) & 1) || (((model.glass[z][y] | model.clear[z][y] | model.lookOnly[z][y]) >> x) & 1)) continue;
					const int spriteX = std::clamp(artOrigin + artX - artY, 0, sprite->getWidth() - 1), spriteY = 24 + (artX + artY) / 2 - z + yOffset;
					if (spriteY < 1 || spriteY > sprite->getHeight()) continue;
					const Uint8 above = sprite->getPixel(spriteX, spriteY - 1), own = taken[z][y][x];
					if (!above || above == own) continue;
					int forAbove = 0, forOwn = 0;
					for (const auto &step : Beside)
					{
						const int besideX = x + step[0], besideY = y + step[1];
						if (besideX < 0 || besideY < 0 || besideX >= Position::TileXY || besideY >= Position::TileXY || !onTop(besideX, besideY, z)) continue;
						forAbove += alike(taken[z][besideY][besideX], above);
						forOwn += alike(taken[z][besideY][besideX], own);
					}
					if (forAbove > forOwn) model.color[z][y][x] = above;
				}
	}

	// Only plain, solid slabs with a complete diamond qualify. Other
	// shapes keep their own edge, relief and raised-plate handling.
	const bool floorArt = mapData->getObjectType() == O_FLOOR && !cutout && !waterFloor && !model.empty;
	const bool stripedFloor = floorArt && model.max[2] == 1 && !shape && !glassColors && !hasHollows
		&& sprite->getWidth() == 32 && sprite->getHeight() == 40 && yOffset == 0
		&& 32 * 40 - histogram[0] == 256 && histogram[fallbackColor] < 256
		&& !firstPerson.getStillWater(dataSet->getName(), record)
		&& paintStripedFloor(model, *sprite, fallbackColor);

	// A floor's border lines. The art's diamond is 32 pixels wide and 16 high, and a tile's top 16 voxels by 16: each
	// voxel takes one pixel of the two it lies under, and along three of the tile's four edges the pixel taken is the
	// next one inwards for every other voxel or for all of them (only the north edge's voxels land on the diamond's
	// own edge). So a line drawn along a floor's edge came out dotted, or not at all: a deck drawn as a grid, a line
	// along each tile's two lower edges, showed one way only (a player, GitHub issue #233, "texture is meant to be a
	// GRID, but seemingly 2 parts are omitted as black, creating a NOT grid"). Along its west, south and east edges
	// the floor's top voxels take the diamond's own edge pixel, where that is of another colour group than what they
	// took: a line, not the floor's own grain a shade off.
	if (floorArt && !stripedFloor)
	{
		for (int along = 0; along < Position::TileXY; ++along)
		{
			// (the west edge down from the tile's north-west corner, the south edge and the east edge on to its south-east one)
			const int cells[3][4] = { { 0, along, 15 - along, along / 2 }, { along, Position::TileXY - 1, along, 8 + along / 2 }, { Position::TileXY - 1, along, 31 - along, 8 + along / 2 } };
			for (const int *cell : cells)
			{
				const int x = cell[0], y = cell[1];
				int top = model.max[2];
				while (top >= 0 && !model.color[top][y][x]) --top;
				if (top < 0) continue;
				const Uint8 edge = sprite->getPixel(cell[2], 24 + cell[3] - top + yOffset), taken = model.color[top][y][x];
				if (edge && (edge >> 4) != (taken >> 4)) model.color[top][y][x] = edge;
			}
		}
	}

	// A pane's openings in the game's shape (a house's window has no voxels where its glass is:
	// sight and shots go through) filled with glass too, a look only (see fillPaneOpenings).
	if (glassPane)
	{
		fillPaneOpenings(mapData, sprite, pane, fallbackColor, model);
	}

	// What a pane of glass breaks into: its edges stay in the frame (see addBrokenPaneEdges); with "Parts without shape" on,
	// as its ghost (made in getModel; its shards on the floor are then no part lying in the slab, below: the remains stand).
	bool paneEdges = false;
	if (!cutout && Options::fpsGhostParts == 0)
	{
		addBrokenPaneEdges(mapData, model, model);
	}
	else if (!cutout)
	{
		auto edges = std::make_unique<VoxelModel>();
		clearModel(*edges);
		addBrokenPaneEdges(mapData, model, *edges);
		paneEdges = !edges->empty;
	}

	// A wall or an object whose shape lies wholly inside a floor's slab (the two bottom rows of voxels: the remains
	// of a fence, a tuft of grass, a pond, a stump, a grate glowing in a deck): on a floor its voxels are the floor's
	// own, and the rays meet the floor's first, so it showed only where it had no floor under it; the map draws it
	// over the floor. (Found by the developer's arena, see arenaStep: every one of them laid on a floor showed as
	// nothing.) With the setting "Parts without shape" on at all it is made from its art as a part without a shape
	// is whose art is low (see buildRelief): what lies in the floor's diamond laid on the slab, what rises from it
	// standing up. If its art is nowhere near the ground (sparks in the air over a plate) nothing is made: where it
	// animates, it is drawn as a sprite (see artOverlay); where it doesn't, the game's shape is kept.
	const bool inSlab = !model.empty && !cutout && !shape && !glassPane && !paneEdges && Options::fpsGhostParts != 0 && mapData->getObjectType() != O_FLOOR
		&& model.max[2] < LowArtFlatLayer;
	VoxelModel slabModel;
	if (inSlab)
	{
		slabModel = model;
		clearModel(model);
		model.wayThrough = slabModel.wayThrough;
	}

	// No voxels at all, though the map draws it (a ladder, a lift's pad, a wall of laser beams):
	// with the setting "Parts without shape" (1: lifts and ladders, the parts with the grav lift
	// flag, cages, as round a lift, and low art, as crops, see lowArt; 2: all of them), a
	// see-through ghost of its art (low art standing up as the map draws it, see buildRelief), with
	// the sides the art never shows coloured; no plate fitting, no glow.
	// A ghost shape from the mod's table (the shops' racks, see buildShape) is built instead, with
	// the setting on at all. Walkable or not, every ghost shows at the setting "Ghost opacity" (the
	// owner took back a fainter ghost where no one can walk: the racks looked far too ghostly).
	// Still water by the mod's table (`stillWater:`, see below): the palette's colour groups that are water on this
	// floor, a bit each, or 0: a floor, no sea's, on which StillWaterLeast of the art's pixels or more are of the groups
	// the table names for its record.
	// (A floor that animates is in every frame what its first frame is: water in all of them or in none, and its face
	// filled in in all of them. Each frame was asked by its own art, and the first frame's filling took the later
	// frames' with it: a swamp's deep water was a pit of five columns in some frames of its ripples, a player, GitHub
	// issue #238, "some frames of animations remove tiles".)
	auto stillWaterOn = [&](const VoxelModel *first) -> Uint16 {
		if (mapData->getObjectType() != O_FLOOR || waterFloor || cutout) return 0;
		const Uint16 groups = firstPerson.getStillWater(dataSet->getName(), record);
		if (!groups) return 0;
		if (first) return first->stillWater != 0 ? groups : (Uint16)0;
		int drawn = 0, wet = 0;
		for (int spriteY = 0; spriteY < sprite->getHeight(); ++spriteY)
			for (int spriteX = 0; spriteX < sprite->getWidth(); ++spriteX)
			{
				const Uint8 color = sprite->getPixel(spriteX, spriteY);
				if (!color) continue;
				++drawn;
				wet += (groups >> (color >> 4)) & 1;
			}
		return drawn > 0 && wet >= StillWaterLeast * drawn ? groups : (Uint16)0;
	};
	if (model.empty)
	{
		const bool ghostShape = shape && shape->ghost;
		bool rises = false;
		bool low = lowArt(sprite, yOffset, rises) && mapData->getObjectType() == O_OBJECT;
		low = low || inSlab; // (a shape in the floor's slab is low, whatever its art)
		int block = cutout ? 0 : cropBlockOf(nullptr, mapData, sprite, yOffset);
		// A floor without shape lying flat that is no lift's pad (a pool's water in XPiratez: no voxels,
		// no floor to stand on): the map draws it whole, so it fills its tile here too, solid, with
		// the setting on at all (a player, GitHub issue #142: half its pixels showed, "loose tiles of
		// water"; with lifts and ladders only, nothing of it, a pit). A lift's pad stays see-through:
		// who is above or below it is a threat to watch.
		// (A lift's pad: a floor the game calls a grav lift that has one over or under it somewhere on this map, see
		// liftInUse. One that never has is a floor like any other: XPiratez lays whole rooms with such a record, a
		// house's upper storey, and seen through as a pad it was a glass floor: a player, GitHub issue #216. And so is
		// one on a tile of its own, with no other over or under it, where the record is a lift elsewhere: the game
		// floats no one from it, a player, GitHub issue #265, "nukes all instances of this bug". See liftAt.)
		const bool lift = mapData->isGravLift() && (mapData->getObjectType() != O_FLOOR || (liftInUse(mapData) && !loneLift));
		bool flatFloor = mapData->getObjectType() == O_FLOOR && !lift && !ghostShape && !cageArt(sprite, O_FLOOR, yOffset) && artLiesFlat(sprite, yOffset);
		// (An object that lights its surroundings shows with Lifts too, as its light does: a console, a
		// lamp without shape. A flame among them isn't built here: see partKind.)
		const bool lit = mapData->getObjectType() == O_OBJECT && mapData->getLightSource() > 0;
		// An object the game lets no one walk through, its art big: a body made from the art, solid, with
		// the setting on at all (see artBody).
		bool body = !ghostShape && !low && !block && artBody(mapData, sprite);
		// (A floor lying flat that units stand on is there with the setting off too: it is the tile's floor, and left
		// out it was a pit from above and the sky from below.)
		bool ghostWanted = Options::fpsGhostParts == 2
			|| (Options::fpsGhostParts == 1 && (ghostShape || lift || cageArt(sprite, mapData->getObjectType(), yOffset) || low || block || flatFloor || lit || body))
			|| (flatFloor && !mapData->isNoFloor());
		// A part that animates is what its first frame is, in every frame: what kind of ghost it gets is read off the
		// art (how low it is, how like a block or a cage), and a frame whose art falls just the other side of a line
		// (a fireplace's flames, one frame in four; a player, GitHub issue #134) lost its ghost, or stood as another kind.
		if (firstFrame && firstFrame->empty == false && firstFrame->ghostKind == 0)
		{
			firstFrame = nullptr; // (the first frame has voxels of its own, this one's art none: nothing to follow)
		}
		if (firstFrame && firstFrame->ghostKind == 5)
		{
			return; // (a flame: no model, its art is drawn as a sprite; see partKind)
		}
		if (voxelsSetAside && shape->boxes.empty())
		{
			return; // (its voxels set aside and no shape given: nothing, as the map's few dots of TFTD's bubbles are next to nothing)
		}
		if (firstFrame)
		{
			ghostWanted = firstFrame->ghostKind != 0;
			block = firstFrame->ghostKind == 2 ? std::max<int>(1, block ? block : firstFrame->cropBlock) : 0;
			low = firstFrame->ghostKind == 3;
			if (low) rises = firstFrame->reliefRises;
			flatFloor = firstFrame->ghostKind == 6;
			body = firstFrame->ghostKind == 7;
		}
		if (ghostWanted && !cutout)
		{
			if (ghostShape)
			{
				model.ghostKind = 1;
				buildShape(model, sprite, *shape, yOffset);
			}
			else if (block)
			{
				model.ghostKind = 2;
				model.cropBlock = (Uint8)block; // (kept for the frames after the first: see above)
				buildCropBlock(model, sprite, block, yOffset);
			}
			else if (low)
			{
				model.ghostKind = 3;
				model.reliefRises = rises;
				buildRelief(model, sprite, yOffset, rises);
			}
			else if (body)
			{
				model.ghostKind = 7;
				buildArtBody(model, sprite, yOffset);
			}
			else
			{
				model.ghostKind = flatFloor ? 6 : 4;
				buildGhost(model, sprite, mapData->getObjectType(), yOffset);
				if (flatFloor) model.solidGhost = !model.empty;
				// (Still water the game gives no voxels at all, a swimming pool's: its flat face, filled in above, mirrors as
				// a pond's does (the mod's table `stillWater:`, see below, where a floor with voxels is asked): "pool ...
				// could use reflective water effect", a player, GitHub issue #253.)
				if (flatFloor && !model.empty)
				{
					model.stillWater = stillWaterOn(firstFrame);
					if (model.stillWater) _anyGlass = true; // (a model that mirrors: the card's program with the reflections is wanted)
				}
			}
			if (!model.empty) colorHiddenSides(model, sprite);
		}
		if (inSlab && model.empty)
		{
			bool animated = false;
			for (int frame = 1; frame < 8; ++frame) animated = animated || mapData->getSprite(frame) != mapData->getSprite(0);
			if (!animated) model = slabModel;
		}
		return;
	}

	// The voxels behind holes in the art, painted like their neighbours.
	if (!hollowVoxels.empty())
	{
		fillHollowVoxels(model, hollowVoxels, fallbackColor);
	}

	// A window's glass only inside its panes, not on its frame or the wall's edges.
	if (glassColors)
	{
		keepGlassInPanes(model, mapData->getObjectType());
	}

	// An object that is a flat picture on the tile's west or north edge (a poster: thinner than a
	// wall, upright, XPiratez's pin-ups) stands GhostWallClearance voxels into the tile: on the edge
	// it is inside the voxels of the wall it hangs on, which the rays meet first from either side,
	// so it showed only once the wall was shot away (a player, GitHub issue #138; the map draws the
	// object over the wall). Its colours are those its own place gave it. The game's own voxels
	// for it stay where they are: the shift is the view's.
	if (mapData->getObjectType() == O_OBJECT && !model.empty && !cutout && !glassColors && model.max[2] - model.min[2] >= PosterMinExtent)
	{
		for (int axis = 0; axis < 2; ++axis)
		{
			const int other = 1 - axis;
			if (model.max[axis] >= GhostWallClearance || model.max[other] - model.min[other] < PosterMinExtent) continue;
			for (int z = 0; z < Position::TileZ; ++z)
			{
				for (int y = Position::TileXY - 1; y >= 0; --y)
				{
					if (axis == 0)
					{
						for (int x = GhostWallClearance - 1; x >= 0; --x)
						{
							model.color[z][y][x + GhostWallClearance] = model.color[z][y][x];
							model.color[z][y][x] = 0;
						}
						for (Uint16 *bits : { &model.glass[z][y], &model.lookOnly[z][y], &model.clear[z][y] }) *bits = (Uint16)(*bits << GhostWallClearance);
					}
					else if (y < GhostWallClearance)
					{
						for (int x = 0; x < Position::TileXY; ++x)
						{
							model.color[z][y + GhostWallClearance][x] = model.color[z][y][x];
							model.color[z][y][x] = 0;
						}
						for (auto rows : { model.glass, model.lookOnly, model.clear })
						{
							rows[z][y + GhostWallClearance] = rows[z][y];
							rows[z][y] = 0;
						}
					}
				}
			}
			model.min[axis] += GhostWallClearance;
			model.max[axis] += GhostWallClearance;
			break;
		}
	}

	// A thin plate (all its voxels in the bottom 4 layers) may be drawn as a raised slab: fit its top.
	if (!model.empty && model.max[2] <= 3 && !cutout && !stripedFloor)
	{
		fitPlateTopToSprite(model, sprite, yOffset, nudgeCount);
	}

	// A floor drawn as a box of liquid that slows walking (XPiratez's sewer sludge, see
	// liquidHeightOf): the game's thin slab stays the floor, its top (the bottom under the liquid)
	// a few shades darker; the liquid's surface is a ghost model of its own (see getModel).
	const int walkCost = mapData->getTUCost(MT_WALK);
	// (As for a part without voxels: one that animates is in every frame what its first frame is, a floor of liquid, a
	// part with the rest of its art as a ghost, a block of crops, a mass of foliage; see firstFrame above.)
	if (firstFrame && (firstFrame->empty || firstFrame->ghostKind != 0))
	{
		firstFrame = nullptr;
	}
	if (mapData->getObjectType() == O_FLOOR && !model.empty && model.max[2] <= 3 && !cutout
		&& walkCost > PlainFloorWalkCost && walkCost < Pathfinding::INVALID_MOVE_COST)
	{
		model.liquidHeight = firstFrame ? firstFrame->liquidHeight : (Uint8)liquidHeightOf(sprite, yOffset);
		// (with "Parts without shape" off, no surface: the floor as it is)
		for (int y = 0; model.liquidHeight && Options::fpsGhostParts != 0 && y < Position::TileXY; ++y)
		{
			for (int x = 0; x < Position::TileXY; ++x)
			{
				Uint8 &color = model.color[model.max[2]][y][x];
				if (color) color = (Uint8)((color & 0xF0) | std::min(15, (color & 15) + LiquidBottomShades));
			}
		}
	}

	// A floor or wall whose voxels leave out most of its art (a catwalk's grating, a railing, a
	// chain-link fence: see sparseArt): the rest of its art is a ghost model of its own (see getModel).
	// Not a door, nor a door's other version (an open one: its art shows its leaves swung open, which
	// would stand as a ghost across the doorway; TFTD's liner).
	if (!model.liquidHeight && !cutout && !mapData->isDoor() && !mapData->isUFODoor() && mapData->getAltMCD() == 0)
	{
		model.artFill = firstFrame ? firstFrame->artFill : sparseArt(model, sprite, mapData->getObjectType(), yOffset);
	}
	// Still water (the mod's table `stillWater:`, a pond, a swamp, a paddy, the shallows of a beach: a player, GitHub
	// issue #213, of the sea's mirror: "it could be expanded to additional surfaces ... especially if you can make it
	// green"): a floor on which StillWaterLeast of the art's pixels or more are of the water's colour groups. Those
	// pixels mirror on its top (setting "Reflections", see the shaders' onPond) and keep their colours; the bank, the
	// reeds and the lilies beside them stay what they are. Where the game gives such a floor only a few voxels (the
	// deep water of the big mods' swamps and beaches: five of its tile's 256 columns), the rest of its art is filled
	// in solid, not as a ghost seen through: it is the water's face.
	if (!model.empty)
	{
		if (const Uint16 groups = stillWaterOn(firstFrame))
		{
			model.stillWater = groups;
			_anyGlass = true; // (a model that mirrors: the card's program with the reflections is wanted)
			// (the rest of its art on its top layer, solid, whatever "Parts without shape" says: it is the tile's floor)
			const int top = model.max[2];
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					bool filled = false;
					for (int z = 0; z <= top && !filled; ++z) filled = model.color[z][y][x] != 0;
					if (filled) continue;
					const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - top + yOffset;
					Uint8 color = sprite->getPixel(spriteX, spriteY);
					// A thin water tile can project just above the back edge of its
					// diamond (POLAR 65 and the swamps). Sample down to the painted
					// edge, without extending raised banks or filling interior holes.
					if (!color && top <= 1 && std::min(x, y) <= top)
						for (int dy = 1; dy <= top + 1 && !color; ++dy)
							color = sprite->getPixel(spriteX, spriteY + dy);
					if (!color) continue;
					model.color[top][y][x] = color;
					model.min[0] = std::min<int>(model.min[0], x); model.max[0] = std::max<int>(model.max[0], x);
					model.min[1] = std::min<int>(model.min[1], y); model.max[1] = std::max<int>(model.max[1], y);
				}
			model.artFill = false;
			dryAboveWater(model, sprite, groups, yOffset); // (a paddy's rice the art's green, not the water's blue)
		}
	}
	// Only the wall's shown face has a rotor. The back keeps its ordinary wall paint.
	const bool wall = !model.empty && !cutout && (mapData->getObjectType() == O_WESTWALL || mapData->getObjectType() == O_NORTHWALL);
	model.ventFan = wall && firstPerson.isVentFan(dataSet->getName(), record);
	// Liquid screens (the mod's table `liquidScreens:`, the alien entertainment panels; a player, GitHub issue #261:
	// "could this trippy water effect apply to [them]?"): a wall whose screen is still water standing on end. The
	// voxels of its shown face in the screen's colour groups (see screenGroups) ripple and mirror the room (setting
	// "Liquid screens", with "Reflections": see the shaders' onScreen); kept as a floor's still water is. A glass
	// screen's show (`glassScreens:`, the UFOs' navigation screens; GitHub issue #301) is found the same way, and
	// mirrors flat, as glass (with "Reflections" alone: see the shaders' glassScreenMirror).
	const bool glassScreen = firstPerson.isGlassScreen(dataSet->getName(), record);
	if (wall && (glassScreen || firstPerson.isLiquidScreen(dataSet->getName(), record)))
	{
		model.glassScreen = glassScreen;
		model.stillWater = firstFrame ? firstFrame->stillWater : screenGroups(mapData);
		if (model.stillWater) _anyGlass = true; // (a model that mirrors: the card's program with the reflections is wanted)
		if (model.stillWater) liquidScreenFace(model, mapData, yOffset);
	}
	// An object the art draws as a block of crops though the game gives it only a few voxels
	// (X-Com Files' wheat: see cropBlockOf): the block is a ghost model of its own (see getModel).
	if (!model.empty && !cutout)
	{
		model.cropBlock = firstFrame ? firstFrame->cropBlock : (Uint8)cropBlockOf(&model, mapData, sprite, yOffset);
	}
	// A mass of foliage: drawn leafy on a tile without a floor (see foliageArt, leafyModel).
	model.foliage = firstFrame ? firstFrame->foliage : mapData->getObjectType() == O_OBJECT && !cutout && foliageArt(model, sprite, getPalette());
	// (the art's filler, by the mod's table: the part's own colours instead, see repaintFiller)
	if (const auto *filler = !model.empty ? firstPerson.getFiller(dataSet->getName(), record) : nullptr) repaintFiller(model, *filler);
	colorHiddenSides(model, sprite);
	findGlow(model);
	model.water = waterFloor && !model.empty;
}

/**
 * Is the glass in the openings of a tile part's window broken (see breakGlassAt)? The battle keeps
 * the list (SavedBattleGame::getBrokenGlass), so it's kept in the save.
 * @param tileIndex The tile's index in the map.
 * @param part Its part.
 * @return True if broken.
 */
bool FirstPersonView::glassBroken(int tileIndex, int part) const
{
	const std::vector<int> &broken = _save->getBrokenGlass();
	return std::binary_search(broken.begin(), broken.end(), tileIndex * 4 + part);
}

/**
 * What is left of a sliding door once it has slid open (a UFO's door, a mod's electric door:
 * the last frame's picture, cut out where the door has gone), as a ghost: seen through and
 * never in the way, as any part the game gives no shape (setting "Parts without shape"). The
 * Setting "Open doors as ghosts". The
 * game has an open door as no obstacle and nothing to see past, and what the picture still
 * shows of it stood solid in the doorway (a player, GitHub issue #165: "any voxels without
 * hitbox should become ghost when open, to prevent visibility hampering"). Made the first time
 * it's needed, kept as long as the models.
 * @param model The open door's model.
 * @return The same voxels as a ghost.
 */
const FirstPersonView::VoxelModel *FirstPersonView::openDoorModel(const VoxelModel *model)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->openDoorModel(model);
	}
	auto made = _openDoorModels.find(model);
	if (made == _openDoorModels.end())
	{
		made = _openDoorModels.emplace(model, *model).first;
		made->second.ghostly = true;
		if (!made->second.ghostKind) made->second.ghostKind = 4; // (a plain ghost)
	}
	return &made->second;
}

/**
 * A model with the glass filled into its openings (VoxelModel::lookOnly, see fillPaneOpenings)
 * broken out, as a round going through left it (see breakGlassAt): the opening empty, as the
 * game has it (and as 1.09 showed it). Made the first time it's needed, and kept as long as the
 * models (a view that shares another's models shares these too).
 * @param model The whole model.
 * @return The model without its opening's glass.
 */
const FirstPersonView::VoxelModel *FirstPersonView::openedModel(const VoxelModel *model)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->openedModel(model);
	}
	auto made = _openedModels.find(model);
	if (made == _openedModels.end())
	{
		made = _openedModels.emplace(model, *model).first;
		VoxelModel &opened = made->second;
		// The opening's glass voxels gone; the bounding box and emptiness again from what's left.
		opened.openingGlass = false;
		opened.empty = true;
		for (int axis = 0; axis < 3; ++axis)
		{
			opened.min[axis] = 255;
			opened.max[axis] = 0;
		}
		for (int z = 0; z < Position::TileZ; ++z)
		{
			for (int y = 0; y < Position::TileXY; ++y)
			{
				const Uint16 broken = opened.lookOnly[z][y];
				opened.glass[z][y] &= (Uint16)~broken;
				opened.lookOnly[z][y] = 0;
				for (int x = 0; x < Position::TileXY; ++x)
				{
					if ((broken >> x) & 1) opened.color[z][y][x] = 0;
					if (!opened.color[z][y][x]) continue;
					opened.empty = false;
					const int voxel[3] = { x, y, z };
					for (int axis = 0; axis < 3; ++axis)
					{
						opened.min[axis] = (Uint8)std::min<int>(opened.min[axis], voxel[axis]);
						opened.max[axis] = (Uint8)std::max<int>(opened.max[axis], voxel[axis]);
					}
				}
			}
		}
	}
	return &made->second;
}

/**
 * Fills a pane of glass's openings with glass: where the game's shape has no voxel across the
 * wall (a house's window, whose glass the game leaves open, so sight and shots go through), or
 * glass in some of the wall's rows only, and the art there is inside the pane (see paneOfGlass),
 * glass voxels in the wall's own rows, so the window shows a pane, not a hole, as thick as the
 * wall and flat; none in a wall thicker than GlassThinRowsMax rows (a plane's
 * fuselage, whose rows would fill into a block) (the owner, after GitHub issue #75: "glass by the game's
 * rules"). They're a look only (VoxelModel::lookOnly): the aim goes through them as the game's
 * rounds do, and they don't break into shards (see addBrokenPaneEdges); a round going through
 * breaks them out, for the rest of the battle (see breakGlassAt).
 * @param mapData The wall's record.
 * @param sprite Its sprite frame.
 * @param pane Its pane (see paneOfGlass).
 * @param fallbackColor A colour for a voxel over a hole in the art (glass is drawn by the tint of
 *        what's behind it, not its colour).
 * @param model Its model, its own voxels already in.
 */
void FirstPersonView::fillPaneOpenings(const MapData *mapData, const Surface *sprite, const std::vector<char> &pane, Uint8 fallbackColor, VoxelModel &model) const
{
	if (model.empty)
	{
		return;
	}
	// The wall's rows across it: y for a north wall, x for a west wall (the ones its voxels are in);
	// none filled in a thick one (a plane's fuselage: its openings stay open).
	const bool westWall = mapData->getObjectType() == O_WESTWALL;
	Uint16 rows = 0;
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
				if (model.color[z][y][x]) rows |= (Uint16)(1 << (westWall ? x : y));
	if ((int)std::bitset<16>(rows).count() > GlassThinRowsMax)
	{
		return;
	}
	const int width = sprite->getWidth(), height = sprite->getHeight(), yOffset = mapData->getYOffset();
	for (int z = 0; z < Position::TileZ; ++z)
	{
		for (int along = 0; along < Position::TileXY; ++along)
		{
			// Only where the wall has no voxel at all across it, or none but glass: there the rows it has no voxel in
			// are filled, so the pane is as thick as the wall all over, flat on both faces. (A glass wall the game
			// shapes as a grid, whole slabs two voxels thick on every other layer and posts one voxel thick between
			// them: the openings were filled two thick, the posts stayed one, and the pane's face had a pocket a voxel
			// deep at every post: "glass ... recessed slightly into the wall, looks ugly. Should ATTEMPT to keep flat
			// glass", a player, GitHub issue #255.)
			bool solid = false;
			for (int across = 0; across < Position::TileXY && !solid; ++across)
			{
				const int x = westWall ? across : along, y = westWall ? along : across;
				solid = model.color[z][y][x] != 0 && !((model.glass[z][y] >> x) & 1);
			}
			if (solid) continue;
			for (int across = 0; across < Position::TileXY; ++across)
			{
				if (!((rows >> across) & 1)) continue;
				const int x = westWall ? across : along, y = westWall ? along : across;
				if (model.color[z][y][x]) continue; // (the game's own glass there)
				// Where the voxel lands in the art (as in buildModel): inside the pane?
				const int spriteX = std::clamp(16 + x - y, 0, width - 1);
				const int spriteY = 24 + (x + y) / 2 - z + yOffset;
				if (spriteY < 0 || spriteY >= height || !pane[spriteY * width + spriteX]) continue;
				const Uint8 color = sprite->getPixel(spriteX, spriteY);
				model.color[z][y][x] = color ? color : fallbackColor;
				model.glass[z][y] |= (Uint16)(1 << x), _anyGlass = true;
				model.lookOnly[z][y] |= (Uint16)(1 << x);
				model.openingGlass = true;
				const int voxel[3] = { x, y, z };
				for (int axis = 0; axis < 3; ++axis)
				{
					model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
					model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
				}
			}
		}
	}
	// A bar of the frame goes on through a slot. The glass filled in above is glass wherever the art is inside the
	// pane, a bar the art draws there too; the wall's own voxels show such a bar solid (see paneHoleSpans). So where
	// the game's shape has a slot, a layer with posts only between whole slabs, a mullion was solid on the slabs and
	// glass in the slots: a stack of dark boxes on the pane (the same issue's picture). A cell between two of the
	// wall's own solid voxels of its own row and column, GlassSlotMost voxels apart at most, where the art draws a
	// pixel, is solid in that pixel's colour, glass filled in or empty as it was (the frame's own art is outside the
	// pane, and was not filled): still a look only, and gone with the opening's glass when it breaks. An empty cell
	// of such a slot between two of the wall's own voxels of which one is glass is glass: no pocket in the pane. A
	// window's own opening is taller than a slot: its bars stay under the smooth pane (the owner: "just a smooth
	// see-through pane").
	for (int along = 0; along < Position::TileXY; ++along)
	{
		for (int across = 0; across < Position::TileXY; ++across)
		{
			if (!((rows >> across) & 1)) continue;
			const int x = westWall ? across : along, y = westWall ? along : across;
			auto own = [&](int z) { return z >= 0 && z < Position::TileZ && model.color[z][y][x] && !((model.lookOnly[z][y] >> x) & 1); };
			auto ownSolid = [&](int z) { return own(z) && !((model.glass[z][y] >> x) & 1) && !((model.clear[z][y] >> x) & 1); };
			// (the slot's cells: the glass filled in, or nothing at all where the art is the frame's own, outside the pane)
			auto inSlot = [&](int z) { return z < Position::TileZ && (!model.color[z][y][x] || ((model.lookOnly[z][y] >> x) & 1)); };
			for (int z = 1; z < Position::TileZ - 1; ++z)
			{
				if (!inSlot(z) || !own(z - 1)) continue;
				int top = z;
				while (inSlot(top)) ++top;
				if (top - z <= GlassSlotMost && own(top))
				{
					const bool bar = ownSolid(z - 1) && ownSolid(top);
					for (int slot = z; slot < top; ++slot)
					{
						const int spriteX = std::clamp(16 + x - y, 0, width - 1), spriteY = 24 + (x + y) / 2 - slot + yOffset;
						const Uint8 color = spriteY >= 0 && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
						if (bar && color)
						{
							model.color[slot][y][x] = color;
							model.glass[slot][y] &= (Uint16)~(1 << x);
						}
						else if (!model.color[slot][y][x])
						{
							// (glass above it and below it, or a bar the art has a hole in there: the pane's glass)
							model.color[slot][y][x] = color ? color : fallbackColor;
							model.glass[slot][y] |= (Uint16)(1 << x), _anyGlass = true;
						}
						else continue;
						model.lookOnly[slot][y] |= (Uint16)(1 << x);
						model.openingGlass = true;
					}
				}
				z = top;
			}
		}
	}
}

/**
 * The record a pane of glass turns into when broken (its "die" record, see paneOfGlass) keeps
 * the pane's edges: a jagged band of glass, one to three voxels wide, all round the inside of the
 * frame (and the frame itself), as shards left standing; the middle is open (the owner,
 * GitHub issue #75: "when broken only voxels on the edges shown"). Its own voxels (the shards on
 * the floor) stay. The edges have no shape in the game: they are the record's ghost (see getModel; solid, in its own
 * model, with "Parts without shape" off). Only a pane, at least half the game's own glass: a wall with a window in it
 * breaks into its rubble alone. The pane's model is built here, not taken from the models kept (that cache may
 * grow while this one is being built).
 * @param mapData The record being built.
 * @param own Its model, its own voxels already in: the edges go where it has none.
 * @param model The model the edges go into (its own, or its ghost).
 */
void FirstPersonView::addBrokenPaneEdges(const MapData *mapData, const VoxelModel &own, VoxelModel &model) const
{
	static thread_local bool searching = false; // (a pane's own model isn't searched again)
	MapDataSet *dataSet = mapData->getDataset();
	if (searching || !dataSet)
	{
		return;
	}
	for (size_t index = 0; index < dataSet->getSize(); ++index)
	{
		const MapData *intact = dataSet->getObject(index);
		if (intact == mapData || intact->getDieMCD() <= 0 || intact->getDieMCD() >= (int)dataSet->getSize()
			|| dataSet->getObject(intact->getDieMCD()) != mapData || intact->getObjectType() != mapData->getObjectType())
		{
			continue;
		}
		// The intact pane's model; glass in it means it was a pane.
		searching = true;
		auto paneModel = std::make_unique<VoxelModel>();
		buildModel(intact, intact->getSprite(0), false, *paneModel);
		searching = false;
		// A pane: most of it the game's own glass (not glass filled into an opening, a look only).
		// A wall with a window in it is no pane: what it breaks into is the game's rubble and
		// nothing more (a player, GitHub issue #149: XPiratez's temple walls shot down stood on as
		// frames round a hole, the whole wall but its window, where the game has a low stump and
		// rounds pass).
		int glassVoxels = 0, allVoxels = 0;
		for (int z = 0; z < Position::TileZ; ++z)
		{
			for (int y = 0; y < Position::TileXY; ++y)
			{
				for (int x = 0; x < Position::TileXY; ++x)
				{
					if (!paneModel->color[z][y][x] || ((paneModel->lookOnly[z][y] >> x) & 1)) continue;
					++allVoxels;
					if ((paneModel->glass[z][y] >> x) & 1) ++glassVoxels;
				}
			}
		}
		if (paneModel->empty || glassVoxels * 2 < allVoxels || !glassVoxels)
		{
			continue;
		}
		// Along the wall: y for a west wall, x for a north wall. A glass voxel stays within its
		// band of the pane's edge (1 to 3 voxels, by a fixed scatter), a frame voxel always.
		const bool westWall = mapData->getObjectType() == O_WESTWALL;
		const int alongMin = paneModel->min[westWall ? 1 : 0], alongMax = paneModel->max[westWall ? 1 : 0];
		for (int z = 0; z < Position::TileZ; ++z)
		{
			for (int y = 0; y < Position::TileXY; ++y)
			{
				for (int x = 0; x < Position::TileXY; ++x)
				{
					const Uint8 color = paneModel->color[z][y][x];
					if (!color || own.color[z][y][x] || model.color[z][y][x] || ((paneModel->lookOnly[z][y] >> x) & 1)) continue; // (glass filled into an opening isn't the game's: no shards)
					if ((paneModel->glass[z][y] >> x) & 1)
					{
						const int along = westWall ? y : x;
						const int edge = std::min({ along - alongMin, alongMax - along, z - paneModel->min[2], paneModel->max[2] - z });
						if (edge >= BrokenPaneEdgeMin + (along * 7 + z * 13) % (BrokenPaneEdgeExtra + 1)) continue;
					}
					model.color[z][y][x] = color;
					model.empty = false;
					const int voxel[3] = { x, y, z };
					for (int axis = 0; axis < 3; ++axis)
					{
						model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
						model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
					}
				}
			}
		}
		return;
	}
}

/**
 * Notices the doors that just turned on a tile and starts their swing. When the game opens an
 * ordinary door it replaces the door in the wall with its other version (the record's
 * alternative MCD), which stands in the tile's other wall: a door in the north wall turns into
 * the west wall and back, around the tile's north-west corner, its hinge. Both versions are
 * doors (the open key turns an open one back), so the 3D view doesn't tell opening from
 * shutting: a wall that was a door last frame and is something else now, while its other
 * version shows up on the tile, means the door just turned, through the tile, to where the game
 * has it now. UFO doors slide instead (see snapshotTile).
 * @param index The tile's index in the map.
 * @param tile The tile.
 */
void FirstPersonView::trackDoors(int index, Tile *tile)
{
	// The tile's two walls: west (0) and north (1).
	for (int wall = 0; wall < 2; ++wall)
	{
		// What the wall is now and what it was last frame (and remember it for next frame).
		const TilePart part = wall ? O_NORTHWALL : O_WESTWALL;
		const MapData *wallNow = tile->getMapData(part);
		const MapData *wallBefore = _wallsLastFrame[wall][index];
		_wallsLastFrame[wall][index] = wallNow;
		// Track the real transition once, but never replay a hidden swing
		// when the squad later sees the door in its new position.
		if (!wallBefore || wallBefore == wallNow || tile->displayPart(part) != wallNow
			|| !wallBefore->isDoor() || wallBefore->isUFODoor() || !wallBefore->getDataset())
		{
			continue;
		}

		// Look for the door's other version on any part of the tile.
		const MapData *otherDoor = wallBefore->getDataset()->getObject(wallBefore->getAltMCD());
		for (int otherPart = 0; otherPart < 4; ++otherPart)
		{
			if (otherDoor && tile->getMapData((TilePart)otherPart) == otherDoor)
			{
				// The swing: from along the wall it left (north: east, 0; west: south, 90
				// degrees) a quarter turn through the tile to the other wall, as the game turned
				// it. This door's last swing ends: one that brought it into the wall it leaves
				// now (it turned again before that swing ended) hands over the angle it had got
				// to, so the door swings back from there. (Another door of the tile, in its other
				// wall, keeps its own swing.)
				const float quarterTurn = 1.5707963f;
				float fromAngle = part == O_NORTHWALL ? 0.0f : quarterTurn;
				const float toAngle = part == O_NORTHWALL ? quarterTurn : 0.0f;
				const Uint32 now = SDL_GetTicks();
				for (auto old = _doorAnimations.begin(); old != _doorAnimations.end();)
				{
					if (old->tile != index || (old->hiddenPart != (int)part && old->part != (int)part))
					{
						++old;
						continue;
					}
					if (old->hiddenPart == (int)part)
					{
						const float progress = std::min(1.0f, (now - old->start) / (float)DoorSwingTime);
						const float eased = progress * progress * (3.0f - 2.0f * progress);
						fromAngle = old->fromAngle + (old->toAngle - old->fromAngle) * eased;
					}
					old = _doorAnimations.erase(old);
				}
				_doorAnimations.push_back({ index, part, otherPart, getModel(wallBefore), now, fromAngle, toAngle, otherDoor });
				break;
			}
		}
	}
}

/**
 * Is the door in this wall still moving? An ordinary door swings for DoorSwingTime ms after it
 * turned; a UFO door slides through its animation frames for UfoDoorTime ms (one the view has
 * not started sliding yet counts as moving too). The first-person mode waits for it before
 * stepping through the doorway.
 * @param pos The tile.
 * @param part The wall (a TilePart: O_WESTWALL or O_NORTHWALL).
 */
bool FirstPersonView::isDoorMoving(const Position &pos, int part)
{
	Tile *tile = _save->getTile(pos);
	if (!tile)
	{
		return false;
	}
	// An ordinary door still swinging.
	const int index = _save->getTileIndex(pos);
	for (const auto &animation : _doorAnimations)
	{
		if (animation.tile == index && animation.part == part && SDL_GetTicks() - animation.start < DoorSwingTime)
		{
			return true;
		}
	}
	// An open UFO door still sliding.
	const MapData *mapData = tile->getMapData((TilePart)part);
	if (mapData && mapData->isUFODoor() && tile->isUfoDoorOpen((TilePart)part))
	{
		auto opening = _ufoDoorOpening.find(index * 4 + part);
		return opening == _ufoDoorOpening.end() || SDL_GetTicks() - opening->second < UfoDoorTime;
	}
	return false;
}

/**
 * Works out what lies past the map's border (see colorOutsideMap), from its outer ring of tiles:
 * - where its surface is: the first level, from the bottom, whose ring isn't underground (at
 *   least UndergroundRingShare of its tiles rock: a wall or an object, the rock a base or a cave
 *   is cut into, or a floor with something over it). On any map outdoors that's ground level; on a map that starts on the surface
 *   and goes on underground, the surface's level; where the sea lies on a level above that (round
 *   a ship's lower decks), the sea's. Beyond the border, below the surface, is rock;
 * - whether the map is underground all the way up (every level of the ring is rock: a base, an
 *   alien colony's inside, Cydonia's complex), or its mission is listed as underground in the
 *   mod (RuleFirstPerson::isUnderground): then rock lies beyond the border at every height and
 *   over the map too, where it would otherwise show the sky (or, under the sea, the water);
 * - the ground that runs on past the border at the surface's level: the most common floor of the
 *   ring there (grass on a farm, sand in the desert, ...). Only a floor whose model reaches down
 *   to the bottom voxel layer counts;
 * - the water: where a floor of the mod's water (RuleFirstPerson::isWater: TFTD's sea, the big
 *   mods' copy of it, the sea round TFTD's ships among their parts) reaches
 *   the border, the sea goes on beyond that stretch of it, the most common water floor of the
 *   ring. A coast over 40% water has open sea beyond the whole side. Otherwise the ground runs on
 *   past the rest, but for a stretch at most NarrowLandMost tiles wide between water on both sides (a pier, a dock
 *   reaching the edge), which has the sea beyond it too. A ring of water alone (round a ship) is the ground too. The sea's colours
 *   for its waves (see waterColor) come from that floor's top, or with no water at the edge
 *   from the commonest water floor on the map.
 * In space (a station, a ship: see chooseSky) none of it: only space lies past the map's edge,
 * round it, under it and over it, however walled in its edges are.
 * Sets _surfaceLevel, _enclosed, _groundModel (left as it was if no floor qualifies),
 * _waterModel, _waterAtEdge, _waterColors and _groundChosen; then finds the walls' paints (see
 * findWallPaints), which go by the levels under rock.
 */
/// The widest stretch of the map's border, in tiles, that isn't water between water on both sides and has the sea beyond
/// it all the same (a pier, a dock: see chooseGround).
const int NarrowLandMost = 4;

void FirstPersonView::chooseGround()
{
	_groundChosen = true;
	chooseSky();
	const bool inSpace = _sky == SkySpace || _sky == SkyOrbit;
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	// Calls a function on each tile of the ring at a level.
	auto forEachRingTile = [&](int z, auto &&visit)
	{
		for (int y = 0; y < mapSizeY; ++y)
		{
			for (int x = 0; x < mapSizeX; ++x)
			{
				if (x == 0 || y == 0 || x == mapSizeX - 1 || y == mapSizeY - 1)
				{
					visit(_save->getTile(Position(x, y, z)));
				}
			}
		}
	};

	// The surface: the levels from the bottom whose ring is rock are underground. A ring tile is
	// rock when it holds a wall or an object, or a floor with anything over it (a base's sewers
	// running out to the edge under the rock).
	_surfaceLevel = 0;
	for (int z = 0; z < mapSizeZ; ++z)
	{
		int ringTiles = 0, rockTiles = 0;
		forEachRingTile(z, [&](const Tile *tile)
		{
			++ringTiles;
			bool rock = tile->getMapData(O_WESTWALL) || tile->getMapData(O_NORTHWALL) || tile->getMapData(O_OBJECT);
			for (int above = z + 1; !rock && tile->getMapData(O_FLOOR) && above < mapSizeZ; ++above)
			{
				const Tile *over = _save->getTile(tile->getPosition() + Position(0, 0, above - z));
				rock = over->getMapData(O_FLOOR) || over->getMapData(O_WESTWALL) || over->getMapData(O_NORTHWALL) || over->getMapData(O_OBJECT);
			}
			if (rock) ++rockTiles;
		});
		if (ringTiles == 0 || rockTiles < ringTiles * UndergroundRingShare)
		{
			break;
		}
		_surfaceLevel = z + 1;
	}
	_enclosed = _surfaceLevel >= mapSizeZ || _save->getMod()->getFirstPerson().isUnderground(_save->getMissionType());
	if (_enclosed)
	{
		_surfaceLevel = mapSizeZ;
	}
	if (inSpace)
	{
		_surfaceLevel = 0;
		_enclosed = false;
	}
	// The sea round a ship's lower decks (TFTD's liner, its second stage) lies on a level above
	// the floors at the edge: the surface is the highest level of the ring that is mostly water.
	for (int z = mapSizeZ - 1; !_enclosed && !inSpace && z > _surfaceLevel; --z)
	{
		int ringTiles = 0, waterTiles = 0;
		forEachRingTile(z, [&](const Tile *tile)
		{
			++ringTiles;
			const MapData *floor = tile->getMapData(O_FLOOR);
			if (floor && getModel(floor)->water) ++waterTiles;
		});
		if (waterTiles * 2 > ringTiles)
		{
			_surfaceLevel = z;
		}
	}
	// The rock's colour: the commonest colour group among the walls and objects round the map's
	// underground levels (the rock it's cut into, in whatever palette the battle has: a fixed
	// brown came out olive or watery blue under the sea), at a middle shade, with room to shade
	// it either way. Every third voxel of their models is enough to tell. A group too dark at that
	// shade to show its hue (below DarkGlowLuma) can't be rock: T'leth's first level is walled
	// round in the deep sea palette's black (group 112, black at every shade), and its ceiling
	// stayed black under night vision and the flashlight (the owner: "How does ceiling look like
	// in final?"); the commonest of the others is taken (the map's own colours still), and with
	// none, the plain rock (see rockColor). A dark rock that shows its hue (XPiratez's sewers,
	// its Thule base) stays as it is.
	_rockBase = 0;
	std::map<int, int> rockGroups;
	for (int z = 0; z < std::min(_surfaceLevel, mapSizeZ); ++z)
	{
		forEachRingTile(z, [&](const Tile *tile)
		{
			for (TilePart part : { O_WESTWALL, O_NORTHWALL, O_OBJECT })
			{
				const MapData *mapData = tile->getMapData(part);
				if (!mapData) continue;
				const VoxelModel *model = getModel(mapData);
				for (int voxelZ = 0; voxelZ < 24; voxelZ += 3)
					for (int voxelY = 0; voxelY < 16; voxelY += 3)
						for (int voxelX = 0; voxelX < 16; voxelX += 3)
							if (const Uint8 color = model->color[voxelZ][voxelY][voxelX]) rockGroups[color & 0xF0]++;
			}
		});
	}
	const SDL_Color *palette = getPalette();
	int rockCount = 0, mostVoxels = 0, mostGroup = -1;
	for (const auto &group : rockGroups)
	{
		const SDL_Color &middle = palette[group.first | RockBaseShade];
		if (group.second > rockCount && middle.r * 0.3f + middle.g * 0.59f + middle.b * 0.11f >= DarkGlowLuma)
		{
			rockCount = group.second;
			_rockBase = (Uint8)(group.first | RockBaseShade);
		}
		if (group.second > mostVoxels)
		{
			mostVoxels = group.second;
			mostGroup = group.first;
		}
	}
	Log(LOG_VERBOSE) << "OpenXcom3D: " << _save->getMissionType() << ": " << (_enclosed ? "underground all the way up (rock round the map and over it)"
		: "the surface at the map's edges is level " + std::to_string(_surfaceLevel) + " (rock beyond the edges below it)")
		<< ", the rock in " << (_rockBase ? "colour group " + std::to_string(_rockBase & 0xF0) : std::string("plain colours"))
		<< (mostGroup >= 0 && mostGroup != (_rockBase & 0xF0) ? " (the commonest, " + std::to_string(mostGroup) + ", too dark)" : std::string());

	// Count the floors of the ring at the surface's level (the bottom one on an enclosed map,
	// which shows no ground beyond the border anyway), the water's apart, and note where the
	// water is (by the tile's x and y).
	std::map<const MapData*, int> floorCounts, waterCounts;
	_waterAtEdge.assign(mapSizeX * mapSizeY, 0);
	// #404. Measure each coast before filling pier gaps. Count shallows
	// alongside sea tiles, but never turn an inland pond into an ocean.
	struct Coast
	{
		int wet = 0;
		bool sea = false;
		void count(const VoxelModel &model)
		{
			if (model.water || model.stillWater) ++wet;
			if (model.water) sea = true;
		}
	} north, south, west, east;
	forEachRingTile(std::min(_surfaceLevel, mapSizeZ - 1), [&](const Tile *tile)
	{
		if (const MapData *floor = tile->getMapData(O_FLOOR))
		{
			const VoxelModel &model = *getModel(floor);
			(model.water ? waterCounts : floorCounts)[floor]++;
			const Position at = tile->getPosition();
			if (model.water) _waterAtEdge[at.y * mapSizeX + at.x] = SeaBeyondX | SeaBeyondY;
			if (at.y == 0) north.count(model);
			if (at.y == mapSizeY - 1) south.count(model);
			if (at.x == 0) west.count(model);
			if (at.x == mapSizeX - 1) east.count(model);
		}
	});

	// A narrow stretch of the border that isn't water, between water on both sides of it along the border (a pier or a
	// dock reaching the edge: TFTD's ports), has the sea beyond it too: the ground ran on beyond it to the horizon as a
	// strip across the sea (a player, GitHub issue #291: "Docks extension into the ether looks....WEIRD....like a train
	// track across the sea?"). A wider stretch is land: the shore runs on.
	auto extendCoast = [&](const Coast &coast, int count, Uint8 direction, auto at)
	{
		if (!coast.sea) return;
		if (5 * coast.wet > 2 * count) // strictly more than 40%
		{
			for (int i = 0; i < count; ++i) _waterAtEdge[at(i)] |= direction;
			return;
		}
		auto water = [&](int i) { return (_waterAtEdge[at(i)] & direction) != 0; };
		for (int start = 0; start < count;)
		{
			if (water(start)) { ++start; continue; }
			int end = start;
			while (end < count && !water(end)) ++end;
			if (start > 0 && end < count && end - start <= NarrowLandMost)
			{
				for (int i = start; i < end; ++i) _waterAtEdge[at(i)] |= direction;
			}
			start = end;
		}
	};
	extendCoast(north, mapSizeX, SeaBeyondY, [&](int x) { return x; });
	extendCoast(south, mapSizeX, SeaBeyondY, [&](int x) { return (mapSizeY - 1) * mapSizeX + x; });
	extendCoast(west, mapSizeY, SeaBeyondX, [&](int y) { return y * mapSizeX; });
	extendCoast(east, mapSizeY, SeaBeyondX, [&](int y) { return y * mapSizeX + mapSizeX - 1; });

	// Of each, the most common one with a model that lies on the ground (a ghost never does).
	auto commonest = [&](const std::map<const MapData*, int> &counts) -> const VoxelModel*
	{
		const VoxelModel *best = nullptr;
		int bestCount = 0;
		for (const auto &entry : counts)
		{
			const VoxelModel *model = getModel(entry.first);
			if (entry.second > bestCount && !model->empty && !model->ghostly && model->min[2] == 0)
			{
				bestCount = entry.second;
				best = model;
			}
		}
		return best;
	};
	_waterModel = inSpace ? nullptr : commonest(waterCounts);
	if (inSpace)
	{
		_groundModel = nullptr;
	}
	else if (const VoxelModel *ground = commonest(floorCounts))
	{
		_groundModel = ground;
	}
	else if (_waterModel)
	{
		_groundModel = _waterModel; // nothing but water round the map
	}

	// No water at the edge: the commonest water floor on the whole level, for the sea's colours.
	const VoxelModel *seaModel = _waterModel;
	if (!seaModel)
	{
		std::map<const MapData*, int> mapWaterCounts;
		const int level = std::min(_surfaceLevel, mapSizeZ - 1);
		for (int y = 0; y < mapSizeY; ++y)
			for (int x = 0; x < mapSizeX; ++x)
			{
				const MapData *floor = _save->getTile(Position(x, y, level))->getMapData(O_FLOOR);
				if (floor && getModel(floor)->water) mapWaterCounts[floor]++;
			}
		seaModel = commonest(mapWaterCounts);
	}
	// A ship at sea (the mod's seaMissions: TFTD's cargo ship and liner, X-Com Files' cruises): the sea all round it, and its
	// edge wall closed where a deck reaches the map's edge through a gap in it (a player, GitHub issue #317, on TFTD's liner:
	// "back wall by spawn needs a wall put up. It looks unnaturally like its just open to the sea, boats are contained ... make
	// ALL out of bounds tiles water"; the liner's well by the spawn is open to the edge in the original map too, between its
	// stern walls, and its deck's floor had run on to the horizon like a calm sea). Every ring tile at the surface is water
	// beyond; a deck (a floor, not water) on the north or west border without a wall on that border (where a map keeps a
	// tile's outer walls) is marked ShipHull: the hull stands there on the border, in the colours of the commonest wall the decks
	// have on the border, see-through where that wall is (a railing). Decks with no wall on the border anywhere: none.
	_hullModel = nullptr;
	if (!_enclosed && !inSpace && seaModel && _save->getMod()->getFirstPerson().isSeaMission(_save->getMissionType()))
	{
		std::map<std::pair<const MapData*, int>, int> borderWalls;
		std::vector<int> gaps;
		forEachRingTile(std::min(_surfaceLevel, mapSizeZ - 1), [&](const Tile *tile)
		{
			const Position at = tile->getPosition();
			const int index = at.y * mapSizeX + at.x;
			_waterAtEdge[index] = SeaBeyondX | SeaBeyondY;
			const MapData *floor = tile->getMapData(O_FLOOR);
			if (!floor || getModel(floor)->water) return;
			bool gap = false;
			for (const TilePart side : { O_NORTHWALL, O_WESTWALL })
			{
				if (!(side == O_NORTHWALL ? at.y == 0 : at.x == 0)) continue;
				if (const MapData *wall = tile->getMapData(side)) borderWalls[{ wall, side == O_NORTHWALL ? 0 : 1 }]++;
				else gap = true;
			}
			if (gap) gaps.push_back(index);
		});
		int mostWalls = 0;
		for (const auto &wall : borderWalls)
		{
			const VoxelModel *model = getModel(wall.first.first);
			if (wall.second > mostWalls && !model->empty && !model->ghostly)
			{
				mostWalls = wall.second;
				_hullModel = model;
				_hullAcross = wall.first.second;
			}
		}
		if (_hullModel)
		{
			for (const int index : gaps) _waterAtEdge[index] |= ShipHull;
			// (its face: the first coloured voxel looking into the wall, along its thin side, at each spot up and along it)
			for (int z = 0; z < 24; ++z)
				for (int u = 0; u < 16; ++u)
				{
					Uint8 color = 0;
					for (int into = 0; into < 16 && !color; ++into) color = _hullAcross == 0 ? _hullModel->color[z][into][u] : _hullModel->color[z][u][into];
					_hullFace[z][u] = color;
				}
		}
		if (!_waterModel) _waterModel = seaModel;
		Log(LOG_VERBOSE) << "OpenXcom3D: " << _save->getMissionType() << ": a ship at sea, the sea all round it, "
			<< (_hullModel ? std::to_string(gaps.size()) + " gaps in its decks' wall on the map's edge closed" : std::string("no wall on the map's edge to close"));
	}
	chooseWaterColors(seaModel);
	// The walls' faces the art never shows, once the levels under rock are known (setting "Wall paint").
	findWallPaints();
}

/**
 * Picks the sea's colours for its waves (see waterColor) from its floor's top, in whatever
 * palette the battle has: the plain colour (the top's colour nearest their average), the deep
 * colour (the commonest of the top's colours from another colour group that is darker but not
 * too dark to show its hue: TFTD's teal under its sea-green; without one the plain colour three
 * shades darker) and the foam (the plain colour FoamShades lighter). Each is kept WaveShades
 * lighter, as on a crest (as far as its group goes): the wave's shade takes it down.
 * @param seaModel The sea's floor, or null for a map without water (no colours: no waves).
 */
void FirstPersonView::chooseWaterColors(const VoxelModel *seaModel)
{
	_waterColors[0] = _waterColors[1] = _waterColors[2] = 0;
	if (!seaModel || !seaModel->ceiling)
	{
		return;
	}
	// Each colour's brightness to the eye, and a colour so many shades lighter within its group.
	const SDL_Color *palette = getPalette();
	auto luminance = [palette](Uint8 color) { return palette[color].r * 0.3f + palette[color].g * 0.59f + palette[color].b * 0.11f; };
	auto lighter = [](Uint8 color, int shades) { return (Uint8)((color & 0xF0) | std::max(0, (color & 15) - shades)); };
	Uint8 plain = seaModel->ceiling, deep = 0;
	if (luminance(plain) < DarkGlowLuma)
	{
		// A ship's dark floor round its hull standing in for the sea (TFTD's liner draws it black,
		// its cargo ship all but black): the colours of TFTD's sea instead, the palette's nearest.
		plain = nearestColor(palette, StandInSeaPlain);
		deep = nearestColor(palette, StandInSeaDeep);
	}
	else
	{
		// The deep colour: count the top's colours of other groups, darker than the plain one.
		int counts[256] = {};
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				const Uint8 color = seaModel->plan[y][x];
				if (color && (color & 0xF0) != (plain & 0xF0) && luminance(color) < luminance(plain) && luminance(color) >= DarkGlowLuma) counts[color]++;
			}
		const int deepest = (int)(std::max_element(counts, counts + 256) - counts);
		deep = counts[deepest] ? (Uint8)deepest : (Uint8)((plain & 0xF0) | std::min(13, (plain & 15) + 3));
	}
	const int crest = (int)std::lround(WaveShades);
	_waterColors[0] = lighter(plain, crest);
	_waterColors[1] = lighter(deep, crest);
	_waterColors[2] = lighter(plain, crest + FoamShades);
}

/**
 * Takes this frame's snapshot of the map for the rays (one TileView per tile): which voxel
 * model (and animation frame) sits in each tile part, the light, the fog of war, and the doors
 * swinging open. Since it reads the map afresh every frame, opened doors, destruction and the
 * like show up by themselves; on the way it notices what changed since the last frame (doors
 * opening, fires burning out, parts destroyed) and gathers the light sources and UFO devices
 * near the camera.
 */
void FirstPersonView::snapshotTiles()
{
	_leanCount = 0; // Doors, animation and destruction can all change the space behind a unit.
	// The first frame of a battle (or after a reload, or the map changed size): start the
	// per-tile memories of the last frame afresh; this frame only notes the map as it is,
	// without looking for changes.
	const int tileCount = _save->getMapSizeXYZ();
	const bool trackWalls = (int)_wallsLastFrame[0].size() == tileCount;
	if (!trackWalls)
	{
		_wallsLastFrame[0].assign(tileCount, nullptr);
		_wallsLastFrame[1].assign(tileCount, nullptr);
		for (auto &parts : _partsLastFrame) parts.assign(tileCount, nullptr);
		_burningLastFrame.assign(tileCount, 0);
		_tileMemos.assign(tileCount, TileMemo{ {}, nullptr, {}, nullptr });
		_restlessByte.assign(tileCount, 0);
		_restlessStale = true;
		_snapshotTrackReady = false;
		_partMemos.assign(tileCount, std::array<PartMemo, 4>());
		_doorAnimations.clear();
	}
	_tileViews.resize(tileCount);

	// Animated tiles run on the view's own calm clock rather than the game's 100 ms tick (see
	// CalmFrameTime): the frame they show now, and how far (eased in and out) they have
	// dissolved into the next one. 3DIso's at the game's own tick, as the map it stands for
	// steps them: on the calm clock its fuel pods, lift bars and entertainment panels ran at a
	// third of the map's pace (a player, GitHub issue #301: "all seem to run at half speed in 3d
	// iso"; the owner: "fix this!"). The calm clock is for the 3D view, where one lit panel up
	// close fills the view.
	const Uint32 now = SDL_GetTicks();
	const Uint32 frameTime = _iso || _isoTurned ? (Uint32)BattlescapeState::DEFAULT_ANIM_SPEED : CalmFrameTime;
	_calmFrame = (int)((now / frameTime) % 8);
	_animationBlend = smoothstep(0.0f, 1.0f, (now % frameTime) / (float)frameTime);
	// UFO parts show their steady models when the UFO lights option is on (see findUfos).
	_ufoLightsOn = Options::fpsUfoLights && !_ufos.empty();

	// Every tile: notice what changed (or start watching it), take its snapshot, and note the
	// light sources and devices on it. Then, while the tile is still at hand, the byte the rays
	// look at first as they walk the map: anything to trace in the tile, smoke on it, and the
	// height of its highest solid voxel (see castRay); and its light, close together with the
	// others' for the shading (see lightAt).
	// Every tile's snapshot is taken afresh on the first frame, and when something changed that
	// any tile's may hang on: the map's debug vision, the UFO lights, the floor left out, parts
	// left out. A tile a door swung through last frame (the swing writes into its snapshot, see
	// updateDoorSwings) has its own taken afresh.
	const bool debug = _save->getDebugMode(), leftOut = !_leftOutParts.empty() || !_ghostedParts.empty();
	const bool everyTile = !trackWalls || debug != _snapshotDebug || _ufoLightsOn != _snapshotUfoLights || _hiddenFloor != _snapshotHiddenFloor
		|| leftOut || _snapshotLeftOut;
	_snapshotDebug = debug;
	_snapshotUfoLights = _ufoLightsOn;
	_snapshotHiddenFloor = _hiddenFloor;
	_snapshotLeftOut = leftOut;
	for (int swung : _swungTiles)
	{
		if (swung < tileCount) setRestless(swung, true);
	}
	_swungTiles.clear();
	// The parts with a decal (see paintDecal) show it painted straight, but near the map's own slant in 3DIso the art as it
	// is: their tiles' snapshots taken afresh as the view crosses over (half way in its 20 degrees of turn, see isoSlantShare).
	const bool decalsStraight = isoSlantShare() < 0.5f;
	if (decalsStraight != _decalsStraight)
	{
		_decalsStraight = decalsStraight;
		for (int decalTile : _decalTiles)
		{
			if (decalTile < tileCount) setRestless(decalTile, true);
		}
	}
	_nearbyLights.clear();
	_nearbyDevices.clear();
	_tileFlags.resize(tileCount);
	_tileLights.resize(tileCount);
	_objectBehind.resize(tileCount);
	_snapshotSmoke.resize(tileCount);
	_snapshotLit.resize(tileCount);
	_snapshotMark.resize(tileCount);
	if (_restlessByte.size() != (size_t)tileCount)
	{
		_restlessByte.assign(tileCount, 0);
		for (int index = 0; index < tileCount; ++index) _restlessByte[index] = _tileMemos[index].restless ? 1 : 0;
		_restlessStale = true;
	}
	const Uint32 countAtStart = Tile::changeCountNow;
	// Read by what changed (a player, GitHub issue #309; the owner: "only changes updated?"): with nothing changed that every
	// tile's reading hangs on (the light's switches: night vision, debug vision, the UFOs seen, the obstacles pulsing; no
	// chain's ripple passing, the eye where it was or 3DIso's far off; the last snapshot this view's, of this map), only the
	// tiles OXCE changed since (Tile::noteChange: their parts, a door, light, smoke, fire, what's discovered of them), the
	// restless ones, and a rolling thirty-second share of the rest all the same (anything a change count missed comes right
	// within that many frames). The rest keep last frame's findings: a still picture reads a few hundred tiles, not the map's
	// 64,000 (X-Com Files' downtown: each far off in memory, a millisecond and more of every frame on a slow processor). More
	// than a quarter of the map changed (OXCE's lighting worked out anew after a step): all read, as below.
	// (OPENXCOM3D_SNAPSHOT_TRACK=0: all read every frame, to compare)
	static const char *const threadsAsked = getenv("OPENXCOM3D_SNAPSHOT_THREADS");
	static const char *const trackAsked = getenv("OPENXCOM3D_SNAPSHOT_TRACK");
	const bool threaded = trackWalls && !everyTile && tileCount >= 4096 && !(threadsAsked && std::strcmp(threadsAsked, "0") == 0);
	const bool chainShowing = FirstPerson::chainRippleShowing(_save);
	if (chainShowing) _snapshotFullFrames = 3; // (and two frames after: the tiles it revealed last read again)
	else if (_snapshotFullFrames > 0) --_snapshotFullFrames;
	const bool obstaclesShown = _map && _map->showsObstacles();
	// updateUfos invalidates the snapshot on discovery.
	const Uint64 lightKey = (Uint64)(debugVision() & 15) | (Uint64)(_nightVision & 255) << 4 | (Uint64)(Options::fpsObstacleFlash || _iso) << 12
		| (Uint64)obstaclesShown << 13;
	const bool eyeSame = _eye[0] == _snapshotEye[0] && _eye[1] == _snapshotEye[1] && _eye[2] == _snapshotEye[2];
	const bool countsHere = Tile::changeCounts && Tile::changeCountsSize == (size_t)tileCount && Tile::changeCountsFirst == _save->getTile(0);
	bool tracked = threaded && !(trackAsked && std::strcmp(trackAsked, "0") == 0) && _snapshotTrackReady && countsHere && _snapshotFullFrames == 0
		&& (eyeSame || _iso || _isoTurned) && lightKey == _snapshotLightKey && !obstaclesShown;
	_snapshotChanged.clear();
	if (tracked)
	{
		auto mark = [this](int index) {
			if (_snapshotMark[index]) return;
			_snapshotMark[index] = 1;
			_snapshotChanged.push_back(index);
		};
		const Uint32 *counts = Tile::changeCounts;
		// Avoid scanning the change array on quiet frames. Unsigned ages keep
		// the interval (previous snapshot, now] valid across counter wrap.
		const Uint32 changes = countAtStart - _snapshotSeenCount;
		if (changes)
		{
			for (int index = 0; index < tileCount; ++index)
			{
				if (countAtStart - counts[index] < changes) mark(index);
			}
		}
		if (_restlessStale)
		{
			_restlessList.clear();
			for (int index = 0; index < tileCount; ++index)
			{
				if (_restlessByte[index]) _restlessList.push_back(index);
			}
			_restlessStale = false;
		}
		for (const int index : _restlessList) mark(index);
		const int rollShare = std::max(1, tileCount / 32);
		for (int step = 0; step < rollShare; ++step) mark((_snapshotRoll + step) % tileCount);
		_snapshotRoll = (_snapshotRoll + rollShare) % tileCount;
		for (const int index : _snapshotChanged) _snapshotMark[index] = 0;
		if ((int)_snapshotChanged.size() > tileCount / 4)
		{
			tracked = false;
			_snapshotChanged.clear();
		}
	}
	// A neighbouring tile can keep the same parts while losing the deck
	// that supplied its paint. Collect only actual floor changes, in both
	// snapshot paths. Resolve their joins after all parts have advanced.
	std::vector<int> changedFloors;
	auto notice = [&](int index, Tile *tile) {
		const MapData *before = _partsLastFrame[O_FLOOR][index];
		const bool changed = noticeTileChanges(index, tile);
		if (changed && before != _partsLastFrame[O_FLOOR][index])
		{
			_partMemos[index][O_OBJECT].frame = -1; // foliage depends on the floor beneath it
			if (!_ufoDataSets.empty()) changedFloors.push_back(index);
		}
		return changed;
	};
	bool roofsAgain = true;
	if (tracked)
	{
		// Only those (see above): the rest as last frame left them, its lists of the smoke and fire, and of the lights and
		// devices, made again only where a tile read changed what it puts in them.
		bool partsChanged = false, listsStale = false;
		for (const int index : _snapshotChanged)
		{
			Tile *tile = _save->getTile(index);
			_objectBehind[index] = tile->isBackTileObject(O_OBJECT) ? 1 : 0;
			const bool changed = notice(index, tile);
			partsChanged = partsChanged || changed;
			if (changed || _tileMemos[index].restless)
			{
				snapshotTile(index, tile, true);
			}
			else
			{
				snapshotTileLight(index, tile);
			}
			const TileView &tileView = _tileViews[index];
			const int top = tileView.max[2] >= tileView.min[2] ? tileView.max[2] : 0;
			_tileFlags[index] = (Uint8)((tileView.empty ? 0 : TileTraced) | (top << TileTopShift));
			_tileLights[index] = { tileView.light, tileView.ufoGlow, tileView.discovered, _tileLights[index].roofed };
			const Uint8 smoke = tileView.discovered && (tileView.smoke || tileView.burning || tile->getFire()) ? 1 : 0;
			const Uint8 lit = hasLightsOrDevices(tile, tileView) ? 1 : 0;
			if (smoke != _snapshotSmoke[index] || lit != _snapshotLit[index])
			{
				_snapshotSmoke[index] = smoke;
				_snapshotLit[index] = lit;
				listsStale = true;
			}
		}
		if (listsStale)
		{
			_fireAndSmokeTiles.clear();
			_litTiles.clear();
			for (int index = 0; index < tileCount; ++index)
			{
				if (_snapshotSmoke[index]) _fireAndSmokeTiles.push_back(index);
				if (_snapshotLit[index]) _litTiles.push_back(index);
			}
		}
		for (const int index : _litTiles) noteLightsAndDevices(_save->getTile(index), _tileViews[index]);
		// (a part come or gone: the roofs found again below, and the card sent every tile, their roofs with them)
		if (partsChanged) tracked = false;
		else std::sort(_snapshotChanged.begin(), _snapshotChanged.end());
		roofsAgain = partsChanged;
	}
	else
	{
		_fireAndSmokeTiles.clear();
		_litTiles.clear();
		// The quiet tiles (nearly all: walls, parts and fire as last frame's, nothing restless, no snapshot asked of every tile)
		// only have their light taken: that on the view's threads, band by band (on X-Com Files' downtown, 64,000 tiles each far
		// off in memory, 2.7 ms of a 3DIso frame on the game's thread). Their lights and devices, and the rest of the tiles,
		// here in the map's order as ever. OPENXCOM3D_SNAPSHOT_THREADS=0: all here, to compare.
		if (threaded)
		{
			_snapshotQuiet.assign(tileCount, 0);
			forEachBand(tileCount, [&](int first, int end) {
				for (int index = first; index < end; ++index)
				{
					Tile *tile = _save->getTile(index);
					_objectBehind[index] = tile->isBackTileObject(O_OBJECT) ? 1 : 0; // (the tile at hand: see isoKeysSetup)
					if (_tileMemos[index].restless || !quietTile(index, tile))
					{
						_snapshotQuiet[index] = 1;
						continue;
					}
					snapshotTileLight(index, tile);
					const TileView &tileView = _tileViews[index];
					const int top = tileView.max[2] >= tileView.min[2] ? tileView.max[2] : 0;
					_tileFlags[index] = (Uint8)((tileView.empty ? 0 : TileTraced) | (top << TileTopShift));
					_tileLights[index] = { tileView.light, tileView.ufoGlow, tileView.discovered, false };
					_snapshotQuiet[index] = (Uint8)((hasLightsOrDevices(tile, tileView) ? 2 : 0)
						| (tileView.discovered && (tileView.smoke || tileView.burning || tile->getFire()) ? 4 : 0));
				}
			}, 2048);
		}
		for (int index = 0; index < tileCount; ++index)
		{
			if (threaded && !(_snapshotQuiet[index] & 1))
			{
				const Uint8 quiet = _snapshotQuiet[index];
				_snapshotSmoke[index] = (quiet & 4) ? 1 : 0;
				_snapshotLit[index] = (quiet & 2) ? 1 : 0;
				if (quiet & 4) _fireAndSmokeTiles.push_back(index);
				if (quiet & 2)
				{
					noteLightsAndDevices(_save->getTile(index), _tileViews[index]);
					_litTiles.push_back(index);
				}
				continue;
			}
			Tile *tile = _save->getTile(index);
			if (!threaded) _objectBehind[index] = tile->isBackTileObject(O_OBJECT) ? 1 : 0; // (the band above took it when threaded)
			bool changed = true;
			if (trackWalls)
			{
				changed = notice(index, tile);
			}
			else
			{
				startWatchingTile(index, tile);
			}
			// Tiles hardly ever change: one whose parts are last frame's, and that shows nothing that
			// moves by itself (see TileMemo::restless), keeps its snapshot; only its light is read.
			if (everyTile || changed || _tileMemos[index].restless)
			{
				snapshotTile(index, tile, trackWalls);
			}
			else
			{
				snapshotTileLight(index, tile);
			}
			const TileView &tileView = _tileViews[index];
			_snapshotSmoke[index] = tileView.discovered && (tileView.smoke || tileView.burning || tile->getFire()) ? 1 : 0;
			_snapshotLit[index] = hasLightsOrDevices(tile, tileView) ? 1 : 0;
			if (_snapshotSmoke[index]) _fireAndSmokeTiles.push_back(index);
			if (_snapshotLit[index]) _litTiles.push_back(index);
			noteLightsAndDevices(tile, tileView);
			const int top = tileView.max[2] >= tileView.min[2] ? tileView.max[2] : 0;
			_tileFlags[index] = (Uint8)((tileView.empty ? 0 : TileTraced) | (top << TileTopShift));
			_tileLights[index] = { tileView.light, tileView.ufoGlow, tileView.discovered, false };
		}
	}
	for (int index : changedFloors)
	{
		const Position at = _save->getTile(index)->getPosition();
		for (const Position &offset : { Position(-1,0,0), Position(1,0,0), Position(0,-1,0), Position(0,1,0), Position(0,0,1) })
		{
			Tile *nearby = _save->getTile(at + offset);
			if (!nearby) continue;
			const int other = _save->getTileIndex(at + offset);
			TileMemo &memo = _tileMemos[other];
			// Horizontal neighbours borrow deck paint. Only the tile above
			// can change from an interior ceiling to an exposed underside.
			if (offset.z ? !memo.hullFloorOf : !memo.paintParts[O_FLOOR]) continue;
			if (offset.z) memo.hullFloorOf = nullptr;
			else memo.paintParts = {};
			snapshotTile(other, nearby, true);
		}
	}
	if (roofsAgain)
	{
		// Which tiles have a roof over them (see indoorsAt): a floor or an object on any level above,
		// as the game counts a roof when it takes the sun's light away (TileEngine::calculateSunShading).
		// Each column from the top down, the columns in bands on the view's threads (a walk over every tile of the map, on the game's
		// thread most of a millisecond of a 3DIso frame on a slow processor: a player, GitHub issue #309).
		const int tilesPerLevel = _save->getMapSizeX() * _save->getMapSizeY();
		forEachBand(tilesPerLevel, [&](int first, int end) {
			for (int column = first; column < end; ++column)
			{
				bool roofAbove = !_topLining.empty() && _topLining[column];
				for (int index = column + tileCount - tilesPerLevel; index >= 0; index -= tilesPerLevel)
				{
					_tileLights[index].roofed = roofAbove;
					// The simulation can already be past the visible chain reaction.
					roofAbove = roofAbove || _partsLastFrame[O_FLOOR][index] || _partsLastFrame[O_OBJECT][index];
				}
			}
		}, 512);
	}
	// (what the next snapshot starts from)
	_snapshotSeenCount = countAtStart;
	std::copy(_eye, _eye + 3, _snapshotEye);
	_snapshotLightKey = lightKey;
	_snapshotTrackReady = countsHere && trackWalls;
	_snapshotTracked = tracked;
	if (!tracked) _snapshotChanged.clear();

	// Then keep only the nearest lamps, and put the swinging doors into the snapshot (their
	// tiles are marked in the flags too).
	keepNearestLights();
	updateDoorSwings(tileCount);
	if (_snapshotTracked && !_swungTiles.empty())
	{
		// (the doors swinging wrote into their tiles' snapshots: theirs read anew too, for the card)
		_snapshotChanged.insert(_snapshotChanged.end(), _swungTiles.begin(), _swungTiles.end());
		std::sort(_snapshotChanged.begin(), _snapshotChanged.end());
		_snapshotChanged.erase(std::unique(_snapshotChanged.begin(), _snapshotChanged.end()), _snapshotChanged.end());
	}
}

/**
 * Uses another view's voxel models (and frames) instead of building its own: the soldier card's
 * small view borrows the big view's. Whatever this view kept that points at the models it used
 * before (the ground beyond the map, doors swinging, what each tile showed last frame) is
 * forgotten, to be found again among the new owner's: the old owner may be about to go (a new
 * big view replaces it when the window changes size).
 * @param owner The view whose models to use.
 */
void FirstPersonView::shareCache(FirstPersonView *owner)
{
	_leanCount = 0;
	_sharedModelsOwner = owner;
	_groundModel = nullptr;
	_waterModel = nullptr;
	_groundChosen = false;
	_topLining.clear();
	_doorAnimations.clear();
	gpuForgetModels();
	_solidMasks.clear();
	_paintedFloors.clear();
	_hullUndersides.clear();
	_undersidePaintOf.clear();
	_anyGlass = false;
	_wallPaints.clear(); // (found again with the ground, among the new owner's models)
	_wallPaintOf.clear();
	for (auto &memo : _tileMemos) memo = TileMemo{ {}, nullptr, {}, nullptr };
	std::fill(_restlessByte.begin(), _restlessByte.end(), (Uint8)0);
	_restlessStale = true;
	_snapshotTrackReady = false;
	for (auto &memos : _partMemos) memos = std::array<PartMemo, 4>();
	// (the craft copies keep some of the old owner's models, the walls left as they were: made anew from the new owner's; none
	// yet in a view still being made, setSavedBattleGame makes them)
	buildCraftCopies();
}

/**
 * The solid mask of a tile with these four parts: for each row of voxels (by height and y), a
 * bit for each x where any of the parts has a voxel (window glass included: the ray notes glass
 * in the parts themselves). Made the first time the four parts come together on a tile, and
 * kept (the parts' models live as long as the view's model cache).
 * @param parts The tile's four parts (floor, west wall, north wall, object), null where none.
 * @return The mask, [z][y] with bit x.
 */
FirstPersonView::SolidRows FirstPersonView::solidMaskOf(const std::array<const VoxelModel*, 4> &parts)
{
	auto made = _solidMasks.find(parts);
	if (made == _solidMasks.end())
	{
		SolidMask mask = {};
		for (const VoxelModel *part : parts)
		{
			// The part, and its own ghost (VoxelModel::ghost).
			for (const VoxelModel *model : { part, part ? part->ghost : nullptr })
			{
				if (!model) continue;
				for (int z = 0; z < 24; ++z)
					for (int y = 0; y < 16; ++y)
						for (int x = 0; x < 16; ++x)
							if (model->color[z][y][x]) mask.rows[z][y] |= (Uint16)(1 << x);
			}
		}
		made = _solidMasks.emplace(parts, mask).first;
	}
	return made->second.rows;
}

/**
 * Notices what changed on a tile since the last frame: doors that just opened start swinging,
 * a fire that burnt out leaves the ground blackened, and a part destroyed since (not a door
 * opening) throws debris if the camera is near enough (480 voxels, 30 tiles) to see it.
 * @param index The tile's index in the map.
 * @param tile The tile.
 * @return True if one of its parts is another than last frame (see snapshotTiles).
 */
bool FirstPersonView::quietTile(int index, Tile *tile) const
{
	for (int wall = 0; wall < 2; ++wall)
	{
		if (tile->getMapData(wall ? O_NORTHWALL : O_WESTWALL) != _wallsLastFrame[wall][index]) return false;
	}
	for (int part = 0; part < 4; ++part)
	{
		if (shownPart(index, tile, part) != _partsLastFrame[part][index]) return false;
	}
	return (shownFire(index, tile) > 0) == (_burningLastFrame[index] != 0);
}

bool FirstPersonView::hasLightsOrDevices(const Tile *tile, const TileView &tileView) const
{
	if (tileView.empty) return false;
	const Position tilePos = tile->getPosition();
	const float dx = tilePos.x * 16.0f + 8.0f - (float)_eye[0], dy = tilePos.y * 16.0f + 8.0f - (float)_eye[1];
	if (dx * dx + dy * dy >= 480.0f * 480.0f) return false;
	for (int part = 0; part < 4; ++part)
	{
		const MapData *mapData = tile->getMapData((TilePart)part);
		if (!tileView.part[part] || !mapData) continue;
		if (((tileView.emissive >> part) & 1) && mapData->getLightSource() > 0) return true;
		const SpecialTileType specialType = mapData->getSpecialType();
		if (tileView.discovered && (specialType == UFO_POWER_SOURCE || specialType == UFO_NAVIGATION) && dx * dx + dy * dy < 240.0f * 240.0f) return true;
	}
	return false;
}

bool FirstPersonView::noticeTileChanges(int index, Tile *tile)
{
	trackDoors(index, tile);
	bool changed = false;

	// A fire burnt out here: the ground is left blackened (a scorch mark of radius 10 voxels on
	// the floor's surface in the middle of the tile; at most 200 of them).
	const bool burning = shownFire(index, tile) > 0;
	if (_burningLastFrame[index] && !burning && _scorches.size() < 200)
	{
		const Position tilePos = tile->getPosition();
		_scorches.push_back({ { tilePos.x * 16.0f + 8.0f, tilePos.y * 16.0f + 8.0f, tilePos.z * 24.0f + GroundTop - tile->getTerrainLevel() },
			10.0f });
	}
	_burningLastFrame[index] = burning;

	// Something destroyed here since last frame (not a door opening): debris. A part counts as
	// destroyed when it vanished or turned into its destroyed version (the record's "die MCD").
	// (A chain of explosions' wreckage, as its ripple passes over it: see shownPart.)
	for (int part = 0; part < 4; ++part)
	{
		const MapData *partBefore = _partsLastFrame[part][index], *partNow = shownPart(index, tile, part);
		_partsLastFrame[part][index] = partNow;
		changed = changed || partBefore != partNow;
		if (!partBefore || partBefore == partNow || partBefore->isDoor() || partBefore->isUFODoor() || !partBefore->getDataset()) continue;
		const MapData *destroyedVersion = partBefore->getDieMCD() ? partBefore->getDataset()->getObject(partBefore->getDieMCD()) : nullptr;
		if (partNow && partNow != destroyedVersion) continue;
		// dx, dy: from the camera to the middle of the tile, in voxels.
		const Position tilePos = tile->getPosition();
		const double dx = tilePos.x * 16.0 + 8.0 - (_iso ? _isoMiddle[0] : _eye[0]), dy = tilePos.y * 16.0 + 8.0 - (_iso ? _isoMiddle[1] : _eye[1]); // (3DIso: from the view's middle, its eye is far)
		if (dx * dx + dy * dy < 480.0 * 480.0) spawnDebris(tilePos, part, partBefore);
		// A pane of glass among it (on the game's own voxels, see paneOfGlass; or filled into its
		// openings, still whole): its shards fly too, and it's heard (the owner: "same shards and
		// sound").
		if (spawnGlassShards(tilePos, getModel(partBefore), !glassBroken(index, part), true, nullptr, nullptr, 1.2f))
		{
			Log(LOG_VERBOSE) << "OpenXcom3D: a pane of glass destroyed at " << tilePos.x << "," << tilePos.y << "," << tilePos.z << ", part " << part; // (for the tests)
		}
	}
	return changed;
}

/**
 * Starts watching a tile, on the first frame of a battle (or after a reload): notes its walls,
 * parts and fire, so the next frames can tell what changed (see noticeTileChanges).
 * @param index The tile's index in the map.
 * @param tile The tile.
 */
void FirstPersonView::startWatchingTile(int index, Tile *tile)
{
	_wallsLastFrame[0][index] = tile->getMapData(O_WESTWALL);
	_wallsLastFrame[1][index] = tile->getMapData(O_NORTHWALL);
	for (int part = 0; part < 4; ++part) _partsLastFrame[part][index] = shownPart(index, tile, part);
	_burningLastFrame[index] = shownFire(index, tile) > 0;
}

/**
 * A tile's part as the view shows it this frame: the game's, but while a chain of explosions
 * settled at once (setting "Instant chain explosions") hasn't rippled over the tile yet, the part
 * as it was before the chain (its wreckage comes as the fireball nearest to it grows over it, see
 * FirstPersonChains.cpp).
 * @param index The tile's index in the map.
 * @param tile The tile.
 * @param part The part (floor, west wall, north wall, object).
 * @return The part shown, or null for none.
 */
const MapData *FirstPersonView::shownPart(int index, Tile *tile, int part) const
{
	const FirstPerson::ChainHeldTile *held = _chainHeld.at(index);
	return held ? held->parts[part] : tile->displayPart((TilePart)part);
}

/**
 * A tile's fire as the view shows it this frame: the game's, but as it was before a chain of
 * explosions while the chain's ripple hasn't passed over the tile yet (see shownPart).
 * @param index The tile's index in the map.
 * @param tile The tile.
 * @return The fire shown (the game's number of turns it burns; 0 none).
 */
int FirstPersonView::shownFire(int index, const Tile *tile) const
{
	const FirstPerson::ChainHeldTile *held = _chainHeld.at(index);
	return held ? held->fire : tile->getFire();
}

/**
 * Takes one tile's snapshot for the rays: the voxel model (in the animation frame the tile
 * shows) in each of its parts, the frame each part dissolves into next, the frames of sliding
 * UFO doors, the bounding box of all its parts' solid voxels, which parts are light sources,
 * its light, and what of it has been seen (the fog of war; all of it in debug mode).
 * This runs for every tile every frame, but tiles hardly ever change: what each part showed
 * last frame is kept (see PartMemo), and its models are looked up again only when its record,
 * its frame, its door cut-out or its steady UFO model changed.
 * @param index The tile's index in the map.
 * @param tile The tile.
 * @param trackWalls False on the first frame of a battle: a UFO door already open then is
 *        shown open at once instead of sliding.
 */
void FirstPersonView::snapshotTile(int index, Tile *tile, bool trackWalls)
{
	// Start empty: no parts, no door swings (updateDoorSwings adds them later), nothing that
	// shines, and an inverted bounding box.
	TileView &tileView = _tileViews[index];
	tileView.empty = true;
	tileView.swing[0] = tileView.swing[1] = -1;
	tileView.emissive = 0;
	// Does the tile show anything that changes without its parts changing (see snapshotTiles)?
	bool restless = index == _hiddenFloor;
	for (int axis = 0; axis < 3; ++axis)
	{
		tileView.min[axis] = 255;
		tileView.max[axis] = 0;
	}

	// The four parts: floor, west wall, north wall, object.
	for (int part = 0; part < 4; ++part)
	{
		tileView.part[part] = nullptr;
		tileView.next[part] = nullptr;
		// Nothing there, or the floor left out (the lift platform the camera rides through), or a
		// part the eye is inside (Doom IDCLIP). (A chain of explosions' ripple not over it yet: as it
		// was, see shownPart.)
		const MapData *mapData = shownPart(index, tile, part);
		if (!mapData || (part == O_FLOOR && (int)index == _hiddenFloor)
			|| (!_leftOutParts.empty() && std::binary_search(_leftOutParts.begin(), _leftOutParts.end(), std::make_pair((int)index, part))))
		{
			continue;
		}

		// The part's memo: a new record (destroyed, swapped for its open door...) starts it afresh.
		PartMemo &memo = _partMemos[index][part];
		if (memo.mapData != mapData)
		{
			memo = PartMemo();
			memo.mapData = mapData;
			memo.frames = &getFrames(mapData);
			// A light source (by the game's rules) with bright voxels: those shine. Judged by its
			// first frame, so an animated lamp doesn't switch its shine on and off with its frames.
			memo.lamp = mapData->getLightSource() > 0 && getModel(mapData)->glowCount;
		}

		// Which animation frame does the part show? A UFO door's frames are its sliding open,
		// so it shows the game's frame: the game keeps the shown frame's sprite on the tile, so
		// find whose pixels those are. Anything else that animates (water, lights, computers,
		// the lit panels of UFOs) follows the view's calm clock instead (see CalmFrameTime).
		const Frames &frames = *memo.frames;
		restless = restless || frames.animated || mapData->isUFODoor(); // (its frames turn; a UFO door slides)
		int frame = 0;
		if (frames.animated && !mapData->isUFODoor())
		{
			frame = _calmFrame;
		}
		else if (frames.animated)
		{
			const Uint8 *shownBuffer = tile->getSprite((TilePart)part).getBuffer();
			for (int candidate = 0; candidate < 8; ++candidate)
			{
				if (frames.buffer[candidate] == shownBuffer)
				{
					frame = candidate;
					break;
				}
			}
		}

		// A UFO door opening shows its sliding frames (1 to 7), cut out where the door has gone,
		// at the view's own pace (UfoDoorTime) so it's seen sliding open. A closed UFO door
		// forgets when it last opened.
		const bool ufoWall = mapData->isUFODoor() && (part == O_WESTWALL || part == O_NORTHWALL);
		const bool cutout = ufoWall && tile->isUfoDoorOpen((TilePart)part) && !tile->hiddenSlide((TilePart)part);
		if (cutout)
		{
			auto opening = _ufoDoorOpening.find(index * 4 + part);
			if (opening == _ufoDoorOpening.end())
			{
				// It starts sliding now; already open when the view first saw it: no replay
				// (it started long enough ago to be fully open).
				opening = _ufoDoorOpening.emplace(index * 4 + part, trackWalls ? SDL_GetTicks() : SDL_GetTicks() - 10 * UfoDoorTime).first;
			}
			const Uint32 age = SDL_GetTicks() - opening->second; // ms since it started sliding
			// The frames of its sliding open: 1 to 7, or fewer where the record's list starts over (the
			// Lightning's door has four pictures, listed twice: shut, three of opening, shut again, the
			// three again. The map runs through all eight in a blink; here, at the view's pace, the door
			// was seen to open, shut and open again: the owner, "as the door would open twice in 3d and
			// skips a bit"). So only as far as each frame is a new picture, at the same pace a frame,
			// and then the game's last frame, the door open.
			int slidingFrames = 1;
			while (slidingFrames < 7)
			{
				bool seen = false;
				for (int earlier = 0; earlier <= slidingFrames; ++earlier) seen = seen || frames.sprite[earlier] == frames.sprite[slidingFrames + 1];
				if (seen) break;
				++slidingFrames;
			}
			const Uint32 slidingTime = UfoDoorTime * slidingFrames / 7;
			frame = age < slidingTime ? std::clamp(1 + (int)(age * 6 / UfoDoorTime), 1, slidingFrames) : 7;
		}
		else if (ufoWall && tile->hiddenSlide((TilePart)part))
		{
			// Its animation happened off camera. If sight returns before it
			// shuts, show the open passage immediately, without a second slide.
			frame = 0;
			_ufoDoorOpening[index * 4 + part] = SDL_GetTicks() - UfoDoorTime;
		}
		else if (ufoWall)
		{
			_ufoDoorOpening.erase(index * 4 + part);
		}

		// The part's model in that frame (an empty one is left out), and the frame it steps to
		// next, to dissolve into over the step (not for UFO doors, nor for a steady UFO model): the
		// memo's, unless the frame, the cut-out or the steady model changed. A UFO part shows its
		// steady model instead with the UFO lights option: no frames, only its lights glow.
		const VoxelModel *steady = _ufoLightsOn || frames.steadyAlways ? frames.steady : nullptr;
		if (memo.frame != frame || memo.cutout != cutout || memo.steady != steady)
		{
			memo.frame = frame;
			memo.cutout = cutout;
			memo.steady = steady;
			// (A grav lift's floor with no other over or under it is a floor like any other: see liftAt.)
			const bool loneLift = part == O_FLOOR && mapData->isGravLift() && !liftAt(index);
			memo.model = steady ? steady : getModel(mapData, frames.sprite[frame], cutout, loneLift);
			// A tree's crown (foliage on a tile with no floor under it: a big tree's upper levels):
			// leafy (see leafyModel), also where a mod counts its forest among a UFO's tile sets
			// (X-Com Files: a crown has no lights for a steady model to show).
			if (!cutout && part == O_OBJECT && !shownPart(index, tile, O_FLOOR) && getModel(mapData, frames.sprite[frame], false)->foliage)
			{
				memo.model = leafyModel(mapData, frames.sprite[frame]);
			}
			memo.next = nullptr;
			if (frames.animated && !mapData->isUFODoor() && memo.model != frames.steady && frames.sprite[(frame + 1) % 8] != frames.sprite[frame])
			{
				const VoxelModel *nextModel = getModel(mapData, frames.sprite[(frame + 1) % 8], false, loneLift);
				if (nextModel != memo.model && !nextModel->empty) memo.next = nextModel;
			}
		}
		// The glass in a window's opening broken (see breakGlassAt): the opening shown empty.
		const VoxelModel *model = memo.model, *next = memo.next;
		// A sliding door open, its sliding done: what is left of it a ghost (setting "Open doors as ghosts", see openDoorModel).
		if (Options::fpsGhostOpenDoors && cutout && frame == 7 && !model->empty && !model->ghostly)
		{
			model = openDoorModel(model);
		}
		// (the skin of the solid block the eye is inside, Doom IDCLIP: a ghost, see setGhostedParts)
		if (!_ghostedParts.empty() && !model->empty && !model->ghostly && std::binary_search(_ghostedParts.begin(), _ghostedParts.end(), std::make_pair((int)index, part)))
		{
			model = openDoorModel(model);
			next = nullptr;
		}
		restless = restless || model->openingGlass; // (its glass may be broken any frame)
		if (model->openingGlass && glassBroken(index, part))
		{
			model = openedModel(model);
			if (next && next->openingGlass) next = openedModel(next);
		}
		// A picture on its side painted straight (the mod's table `decals:`, see paintDecal), but near the map's own slant in
		// 3DIso the art as it is (see snapshotTiles: taken afresh when the view crosses over).
		if (hasDecal(mapData))
		{
			_decalTiles.insert((int)index);
			if (_decalsStraight) model = decalModel(mapData, model);
		}
		if (model->empty)
		{
			continue;
		}
		tileView.part[part] = model;
		tileView.next[part] = next;
		tileView.empty = false;

		// A light source with bright voxels shines there (see the memo).
		if (memo.lamp)
		{
			tileView.emissive |= (Uint8)(1 << part);
		}
		// A steady UFO model with lights: those shine too (see buildUfoModel).
		if (model->pulseKind)
		{
			tileView.emissive |= (Uint8)(1 << part);
		}

		// Grow the tile's bounding box by the part's (and by its own ghost's).
		for (const VoxelModel *grown : { model, model->ghost })
		{
			if (!grown) continue;
			for (int axis = 0; axis < 3; ++axis)
			{
				tileView.min[axis] = std::min(tileView.min[axis], grown->min[axis]);
				tileView.max[axis] = std::max(tileView.max[axis], grown->max[axis]);
			}
		}
	}

	// An object the map draws over its tile's walls (the mod's table `overWalls:`): of the walls only what the map shows of them
	// round it, so its art shows there as on the map (see wallUnderObject).
	if (tileView.part[O_OBJECT] && (tileView.part[O_WESTWALL] || tileView.part[O_NORTHWALL]))
	{
		const PartMemo &objectMemo = _partMemos[index][O_OBJECT];
		const MapData *object = objectMemo.mapData;
		const SurfaceSet *objectArts = object && overWalls(object) ? object->getDataset()->getSurfaceset() : nullptr;
		const Surface *objectArt = objectArts ? objectArts->getFrame(objectMemo.frames->sprite[objectMemo.frame]) : nullptr;
		for (int wall = O_WESTWALL; objectArt && wall <= O_NORTHWALL; ++wall)
		{
			const PartMemo &wallMemo = _partMemos[index][wall];
			const SurfaceSet *wallArts = tileView.part[wall] ? wallMemo.mapData->getDataset()->getSurfaceset() : nullptr;
			for (int ahead = 0; wallArts && ahead < 2; ++ahead)
			{
				// (the frame shown, and the one it dissolves into)
				const VoxelModel *&model = ahead ? tileView.next[wall] : tileView.part[wall];
				const Surface *wallArt = model ? wallArts->getFrame(wallMemo.frames->sprite[(wallMemo.frame + ahead) % 8]) : nullptr;
				if (!wallArt) continue;
				const VoxelModel *shown = wallUnderObject(model, wallArt, wallMemo.mapData->getYOffset(), objectArt, object->getYOffset());
				model = shown->empty ? nullptr : shown;
			}
			if (!tileView.part[wall]) tileView.next[wall] = nullptr;
		}
	}

	// Our craft's hidden half: the shown half's mirror image (see buildCraftCopies), while the tile and its twin stand as built
	// and no part of the tile is left out (the camera inside it); watched every frame for that.
	if (!_craftCopies.empty())
	{
		const auto found = _craftCopies.find(index);
		if (found != _craftCopies.end())
		{
			restless = true;
			const CraftCopy &copy = found->second;
			const Tile *twinTile = _save->getTile(copy.twin);
			bool holds = twinTile != nullptr && _leftOutParts.empty() && _ghostedParts.empty() && (int)index != _hiddenFloor
				&& _ufoLightsOn == _craftCopiesUfoLights; // (the UFO lights option switched since: the parts show other models)
			for (int part = 0; part < 4 && holds; ++part)
			{
				holds = tile->getMapData((TilePart)part) == copy.own[part] && twinTile->getMapData((TilePart)part) == copy.twinParts[part];
			}
			if (holds)
			{
				tileView.empty = true;
				tileView.emissive = 0;
				for (int axis = 0; axis < 3; ++axis)
				{
					tileView.min[axis] = 255;
					tileView.max[axis] = 0;
				}
				for (int part = 0; part < 4; ++part)
				{
					// (with the twin's decal painted straight but near the map's own slant in 3DIso, as the twin shows it)
					if (copy.straight[part] != copy.part[part]) _decalTiles.insert((int)index);
					const VoxelModel *model = _decalsStraight ? copy.straight[part] : copy.part[part];
					tileView.part[part] = model && !model->empty ? model : nullptr;
					tileView.next[part] = nullptr;
					if (!tileView.part[part]) continue;
					tileView.empty = false;
					for (const VoxelModel *grown : { model, model->ghost })
					{
						if (!grown) continue;
						for (int axis = 0; axis < 3; ++axis)
						{
							tileView.min[axis] = std::min(tileView.min[axis], grown->min[axis]);
							tileView.max[axis] = std::max(tileView.max[axis], grown->max[axis]);
						}
					}
				}
			}
		}
	}

	// A palm's crown turned to all four sides of its trunk (see buildPalmCrowns), of those of the palm's three crown records that
	// stand where they were, while the tile's own object is as built; watched every frame for that.
	if (!_palmParts.empty())
	{
		const auto found = _palmParts.find(index);
		if (found != _palmParts.end())
		{
			restless = true;
			const PalmPart &palm = found->second;
			int standing = 0;
			for (int which = 0; which < 3; ++which)
			{
				const Tile *crownTile = _save->getTile(palm.tiles[which]);
				if (crownTile && crownTile->getMapData(O_OBJECT) == palm.parts[which]) standing |= 1 << which;
			}
			const VoxelModel *shown = _leftOutParts.empty() && _ghostedParts.empty() && tile->getMapData(O_OBJECT) == palm.own ? palm.models[standing] : nullptr;
			if (shown && !shown->empty)
			{
				tileView.part[O_OBJECT] = shown;
				tileView.next[O_OBJECT] = nullptr;
				tileView.empty = false;
				for (int axis = 0; axis < 3; ++axis)
				{
					tileView.min[axis] = std::min(tileView.min[axis], shown->min[axis]);
					tileView.max[axis] = std::max(tileView.max[axis], shown->max[axis]);
				}
			}
		}
	}

	// A two-sided sign's back the right way round (see buildSignBacks), while it and the tile whose front it shows stand as
	// built, as the tile shows them; watched every frame for that.
	if (!_signBacks.empty())
	{
		const auto found = _signBacks.find(index);
		if (found != _signBacks.end())
		{
			restless = true;
			const SignBack &sign = found->second;
			const Tile *partnerTile = _save->getTile(sign.partnerTile);
			if (tileView.part[O_OBJECT] == sign.plain && tile->getMapData(O_OBJECT) == sign.own && partnerTile && partnerTile->getMapData(O_OBJECT) == sign.partner)
			{
				tileView.part[O_OBJECT] = sign.model;
			}
		}
	}

	// The floor under a UFO's hull, with the UFO's floor going on inside (see paintedFloor):
	// looked up only when the tile's parts changed since the last frame.
	TileMemo &memo = _tileMemos[index];
	if (tileView.part[O_FLOOR] && (tileView.part[O_WESTWALL] || tileView.part[O_NORTHWALL] || tileView.part[O_OBJECT]))
	{
		const std::array<const VoxelModel*, 4> shown = { tileView.part[0], tileView.part[1], tileView.part[2], tileView.part[3] };
		if (memo.paintParts != shown)
		{
			memo.paintParts = shown;
			memo.paintedFloor = paintedFloor(index, shown);
		}
		if (memo.paintedFloor)
		{
			tileView.part[O_FLOOR] = memo.paintedFloor;
			tileView.next[O_FLOOR] = nullptr; // (no dissolving into an unpainted next frame)
		}
	}

	// A UFO's floor hanging over the outside, its underside the craft's hull, a building's the building's outside, and a floor
	// over a room the room's paint (see hullUndersideFloor): looked up only when the floor changed since the last frame.
	if (tileView.part[O_FLOOR] && (!_ufos.empty() || !_undersidePaintOf.empty()))
	{
		if (memo.hullFloorOf != tileView.part[O_FLOOR])
		{
			memo.hullFloorOf = tileView.part[O_FLOOR];
			memo.hullFloor = hullUndersideFloor(index, tileView.part[O_FLOOR]);
		}
		if (memo.hullFloor)
		{
			tileView.part[O_FLOOR] = memo.hullFloor;
			tileView.next[O_FLOOR] = nullptr;
		}
	}

	// The parts' voxels together, for the rays (see traceTile): looked up only when the tile's
	// parts changed since the last frame.
	const std::array<const VoxelModel*, 4> parts = { tileView.part[0], tileView.part[1], tileView.part[2], tileView.part[3] };
	if (!memo.solid || memo.parts != parts)
	{
		memo.parts = parts;
		memo.solid = solidMaskOf(parts);
	}
	tileView.solid = memo.solid;
	setRestless(index, restless);
	snapshotTileLight(index, tile);
}

/**
 * The part of a tile's snapshot read afresh every frame, whatever else of it is kept (see
 * snapshotTiles): its light, the fog of war, its smoke and whether it burns.
 * @param index The tile's index in the map.
 * @param tile The tile.
 */
/**
 * Whether a tile shows something that changes without its parts changing (see TileMemo::restless), noted beside it too for
 * the snapshot's list of them (see snapshotTiles).
 */
void FirstPersonView::setRestless(int index, bool restless)
{
	_tileMemos[index].restless = restless;
	if (index < (int)_restlessByte.size() && _restlessByte[index] != (Uint8)restless)
	{
		_restlessByte[index] = (Uint8)restless;
		_restlessStale = true;
	}
}

void FirstPersonView::snapshotTileLight(int index, Tile *tile)
{
	const bool debug = _save->getDebugMode();
	TileView &tileView = _tileViews[index];
	// The game's shade for the tile as the map shows it (with night vision no darker than
	// NightVisionShade, and the map's debug vision: see mapShade), and the fog of war: the floor
	// and the object are seen with the floor, each wall on its own (a wall is seen from either
	// side, as on the isometric map).
	// (a tile in the way of a shot the game refused pulses while OXCE shows the obstacles, as on the map, with the setting "Flash
	// what's in the way", and in 3DIso, which is the map: see Map::obstacleTileShade)
	tileView.light = (Uint8)mapShade(Options::fpsObstacleFlash || _iso ? _map->obstacleTileShade(tile, tile->getShade()) : tile->getShade());
	// A UFO's light (the UFO lights option), once that UFO has been seen (see findUfos).
	tileView.ufoGlow = _ufoLightsOn && _ufoOfTile[index] && _ufos[_ufoOfTile[index] - 1].seen ? _ufoGlowOfTile[index] : 0;
	tileView.discovered = debug || tile->isDiscovered(O_FLOOR);
	tileView.seenDoors = 0;
	for (const TilePart wall : { O_WESTWALL, O_NORTHWALL })
		if (debug || tile->isDiscovered(wall))
		{
			const MapData *face = tile->displayPart(wall);
			if (face && (face->isDoor() || face->isUFODoor())) tileView.seenDoors |= (Uint8)(1 << wall);
		}
	tileView.seen = (Uint8)((tileView.discovered ? (1 << O_FLOOR) | (1 << O_OBJECT) : 0)
		| (debug || tile->isDiscovered(O_WESTWALL) ? 1 << O_WESTWALL : 0)
		| (debug || tile->isDiscovered(O_NORTHWALL) ? 1 << O_NORTHWALL : 0));
	// Its smoke, once the tile has been seen (as the map shows smoke only there), and whether
	// it burns.
	tileView.smoke = tileView.discovered ? (Uint8)std::clamp(tile->getSmoke(), 0, 255) : 0;
	tileView.burning = shownFire(index, tile) > 0;
}

/**
 * The floor of a tile under a UFO's hull: the UFO's map leaves the floor of the
 * tiles it doesn't cover whole (only a floor of the ground: one of a UFO's own sets is its floor already), so where a diagonal piece of its hull stands, the tile's floor is
 * still the ground it landed on, and the 3D view showed grass (or road...) inside the UFO. (The
 * map draws the inside of the hull over it in the hull's art: black.) So the UFO's floor goes on
 * inside: from the tile's sides that border the UFO's floor (a neighbour on the same level whose
 * floor is of a data set UFOs are built from, the hull's or its fittings'), the floor is flooded
 * up to the hull's voxels standing on it, and what's reached takes the colours of those
 * neighbours' floors at the same spot (see below); the rest (outside the hull) stays the ground.
 * Made once for each set of parts and neighbouring floors.
 * @param index The tile's index.
 * @param parts The tile's four parts' models, as shown: the floor first.
 * @return The floor with the UFO's floor going on inside, or null if it isn't such a tile.
 */
const FirstPersonView::VoxelModel *FirstPersonView::paintedFloor(int index, const std::array<const VoxelModel*, 4> &parts)
{
	// The floor's data set, and the walls and object of a UFO's set standing on it (the hull;
	// other buildings, a barn's walls on a field, keep their ground as it is).
	Tile *tile = _save->getTile(index);
	const MapData *floorData = shownPart(index, tile, O_FLOOR);
	if (!floorData || !floorData->getDataset())
	{
		return nullptr;
	}
	// (A floor of one of the UFOs' own sets is the UFO's floor already, as the map draws it. Final Mod Pack's UFOs stand
	// fittings of another of their sets on their own floors, and the floors round them were painted over each other's: a
	// fuel pylon's purple floor grey, grey floors beside a fire pit purple; a player, GitHub issue #291: "3diso ... draws
	// tiles where they shouldn't be ... Or removes others, like purple tile under the fuel pylon".)
	if (_ufoDataSets.count(floorData->getDataset()->getName()))
	{
		return nullptr;
	}
	const MapDataSet *hullSet = nullptr;
	for (int part = O_WESTWALL; part <= O_OBJECT; ++part)
	{
		const MapData *partData = shownPart(index, tile, part);
		if (parts[part] && partData && partData->getDataset() && partData->getDataset() != floorData->getDataset()
			&& _ufoDataSets.count(partData->getDataset()->getName()))
		{
			hullSet = partData->getDataset();
			break;
		}
	}
	if (!hullSet)
	{
		return nullptr;
	}

	// The sides bordering the UFO's floor (west, north, east, south): each one's floor, or null.
	const Position here = tile->getPosition();
	const int sideSteps[4][2] = { { -1, 0 }, { 0, -1 }, { 1, 0 }, { 0, 1 } };
	std::array<const VoxelModel*, 4> sideFloors = {};
	bool bordering = false;
	for (int side = 0; side < 4; ++side)
	{
		const Position at = here + Position(sideSteps[side][0], sideSteps[side][1], 0);
		Tile *neighbour = _save->getTile(at);
		const MapData *neighbourFloor = neighbour ? shownPart(_save->getTileIndex(at), neighbour, O_FLOOR) : nullptr;
		if (neighbourFloor && neighbourFloor->getDataset() && neighbourFloor->getDataset() != floorData->getDataset()
			&& _ufoDataSets.count(neighbourFloor->getDataset()->getName()))
		{
			const VoxelModel *model = getModel(neighbourFloor);
			if (model->empty || model->ghostly) continue;
			sideFloors[side] = model;
			bordering = true;
		}
	}
	if (!bordering)
	{
		return nullptr;
	}

	// Made already for these parts and those floors?
	const std::array<const VoxelModel*, 8> key = { parts[0], parts[1], parts[2], parts[3], sideFloors[0], sideFloors[1], sideFloors[2], sideFloors[3] };
	auto made = _paintedFloors.find(key);
	if (made != _paintedFloors.end())
	{
		return made->second.get();
	}

	// Each column's top floor voxel (-1: none), and whether the hull stands there (a voxel of
	// the walls or the object within six voxels above the floor).
	const VoxelModel &floor = *parts[O_FLOOR];
	int top[16][16];
	bool standing[16][16];
	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x < 16; ++x)
		{
			top[y][x] = -1;
			for (int z = floor.max[2]; z >= floor.min[2] && top[y][x] < 0; --z)
			{
				if (floor.color[z][y][x]) top[y][x] = z;
			}
			standing[y][x] = false;
			const int fromZ = std::max(0, top[y][x] + 1), toZ = std::min(23, top[y][x] + 6);
			for (int part = O_WESTWALL; part <= O_OBJECT && !standing[y][x]; ++part)
			{
				if (!parts[part] || parts[part]->ghostly) continue;
				for (int z = fromZ; z <= toZ && !standing[y][x]; ++z) standing[y][x] = parts[part]->color[z][y][x] != 0;
			}
		}
	}

	// Flood from the bordering sides, side by side, up to where the hull stands.
	bool inside[16][16] = {};
	std::vector<std::pair<int, int>> toVisit;
	auto visit = [&](int x, int y)
	{
		if (x < 0 || y < 0 || x > 15 || y > 15 || inside[y][x] || standing[y][x]) return;
		inside[y][x] = true;
		toVisit.push_back({ x, y });
	};
	for (int along = 0; along < 16; ++along)
	{
		if (sideFloors[0]) visit(0, along);
		if (sideFloors[1]) visit(along, 0);
		if (sideFloors[2]) visit(15, along);
		if (sideFloors[3]) visit(along, 15);
	}
	while (!toVisit.empty())
	{
		const auto [x, y] = toVisit.back();
		toVisit.pop_back();
		visit(x - 1, y);
		visit(x + 1, y);
		visit(x, y - 1);
		visit(x, y + 1);
	}

	// The floors to take colours from, the fullest first (by how many of its columns have a
	// voxel): a neighbour that is a hull tile itself may have only part of a floor (a triangle by
	// its own diagonal piece of hull), and the colours of that one alone left most of this floor
	// the ground's (grass in the Abductor's north-west corners).
	std::vector<std::pair<int, const VoxelModel*>> sources; // (columns with a voxel, floor)
	for (const VoxelModel *sideFloor : sideFloors)
	{
		if (!sideFloor || std::any_of(sources.begin(), sources.end(), [sideFloor](const auto &source) { return source.second == sideFloor; }))
		{
			continue;
		}
		int columns = 0;
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x) columns += sideFloor->plan[y][x] != 0;
		sources.push_back({ columns, sideFloor });
	}
	std::stable_sort(sources.begin(), sources.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
	// A spot's colour: as seen from above on the first of those floors with a voxel there, or
	// failing that, at the fullest one's nearest spot that has one (rings round the spot).
	const VoxelModel &fullest = *sources.front().second;
	auto colorAt = [&](int x, int y) -> Uint8
	{
		for (const auto &source : sources)
		{
			if (source.second->plan[y][x]) return source.second->plan[y][x];
		}
		for (int reach = 1; reach < 16; ++reach)
		{
			for (int dy = -reach; dy <= reach; ++dy)
			{
				for (int dx = -reach; dx <= reach; ++dx)
				{
					const int nearX = x + dx, nearY = y + dy;
					if (std::max(std::abs(dx), std::abs(dy)) == reach && nearX >= 0 && nearY >= 0 && nearX < 16 && nearY < 16 && fullest.plan[nearY][nearX])
					{
						return fullest.plan[nearY][nearX];
					}
				}
			}
		}
		return 0;
	};

	// What's inside takes those floors' colours at the same spot (on this floor's top voxel).
	std::unique_ptr<VoxelModel> painted;
	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x < 16; ++x)
		{
			if (!inside[y][x] || top[y][x] < 0) continue;
			const Uint8 color = colorAt(x, y);
			if (!color) continue;
			if (!painted) painted = std::make_unique<VoxelModel>(floor);
			painted->color[top[y][x]][y][x] = color;
			painted->plan[y][x] = color;
		}
	}
	return (_paintedFloors[key] = std::move(painted)).get();
}

/// A floor that is a thin plate: all its voxels in its bottom layers (as colorHiddenSides tells a plate, and a lift's pad,
/// laid flat on the floor by buildGhost).
const int PlateTopLayerMost = 3;

/**
 * The floor of a UFO's tile that hangs over the outside, the tile under it no part of the UFO (a player, GitHub issue #291:
 * Final Mod Pack's Battleship juts its upper rooms out over the ground, and from under them their floors showed the rooms'
 * purple floor panels, as a plate's underside shows its top's colour, see colorHiddenSides; a grav lift's pad hanging
 * there, a ghost seen through on some pixels, was a hole in the hull to look in by). Its underside is the craft's outer
 * hull: the colour most of the UFO's floors over the outside show from below (its hull plates, see hullUndersideOf). A
 * lift's pad there is a whole plate, its art on top as the map draws it, the rest of the plate the hull's: no hole to
 * look through. Interior ceilings keep their own colours except the battleship command deck lining below. A tile under
 * it that holds only the UFO's outer walls, standing on the ground's own floor, is outside (see overUfoRoom). But for a
 * lift's pad at the bottom of its shaft, a lift over it and none under it (see liftAt): the game floats no one down from it,
 * so over a room of the UFO too it is a whole plate with the hull's underside (a tester, GitHub issue #300, "lifts still
 * display underside opening where there should be none": the Harvester's two lifts from its middle deck up stand over
 * rooms of its lowest, which looked up through the pad's see-through ghost into the deck above).
 * Likewise a building's room hanging over the outdoors: its floor's underside is the building's outside; and a floor over a
 * room, its ceiling: the room's paint (see findWallPaints, _undersidePaintOf; GitHub issue #300).
 * @param index The tile's index in the map.
 * @param floor The floor the tile shows.
 * @return That floor with the hull's underside, or null for as it is.
 */
const FirstPersonView::VoxelModel *FirstPersonView::hullUndersideFloor(int index, const VoxelModel *floor)
{
	if (floor->empty || floor->max[2] > PlateTopLayerMost) return nullptr;
	const int tilesPerLevel = _save->getMapSizeX() * _save->getMapSizeY();
	Uint8 hull = 0;
	if (index >= tilesPerLevel && index < (int)_ufoPhaseOfTile.size() && index < (int)_ufoOfTile.size()
		&& (_ufoPhaseOfTile[index] & UfoTileBit) && _ufoOfTile[index])
	{
		const MapData *floorUnder = _save->getTile(index - tilesPerLevel)->getMapData(O_FLOOR);
		const bool shaftBottom = floor->ghostly && liftAt(index) && !(floorUnder && floorUnder->isGravLift());
		const bool interior = !shaftBottom && overUfoRoom(index);
		if (interior)
		{
			// #341. The command deck's purple finish belongs upstairs. Use the
			// craft's hull colour underneath this panel, two shades darker than
			// the reinforced plates. Leave lifts and other materials alone.
			const MapData *panel = shownPart(index, _save->getTile(index), O_FLOOR);
			MapDataSet *set = panel ? panel->getDataset() : nullptr;
			if (floor->ghostly || !set || set->getSize() <= 15 || set->getObject(15) != panel || set->getName() != "U_WALL02")
				return nullptr;
		}
		hull = hullUndersideOf(_ufoOfTile[index]);
		if (interior && hull) hull = shadeColor(hull, std::min(2, 15 - (hull & 15)));
		if (!hull && shaftBottom) hull = floor->ceiling; // (a UFO with no floor over the outside to tell its hull: the pad's own)
	}
	else if (index >= 0 && index < (int)_undersidePaintOf.size() && !floor->ghostly)
	{
		hull = _undersidePaintOf[index]; // (a building's: its see-through floors, a lift's pad, stay so)
	}
	if (!hull || (!floor->ghostly && floor->ceiling == hull))
	{
		return nullptr;
	}
	const std::pair<const VoxelModel*, Uint8> key(floor, hull);
	const auto made = _hullUndersides.find(key);
	if (made != _hullUndersides.end())
	{
		return made->second.get();
	}
	auto under = std::make_unique<VoxelModel>(*floor);
	under->ceiling = hull;
	if (floor->ghostly)
	{
		// A lift's pad: its art where it is drawn, the hull's plate under the rest of the floor's diamond.
		under->ghostly = false;
		under->solidGhost = false;
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				bool drawn = false;
				for (int z = 0; z <= PlateTopLayerMost && !drawn; ++z) drawn = floor->color[z][y][x] != 0;
				if (drawn) continue;
				under->color[0][y][x] = hull;
				under->plan[y][x] = hull;
			}
		for (int axis = 0; axis < 2; ++axis)
		{
			under->min[axis] = 0;
			under->max[axis] = 15;
		}
		under->min[2] = 0;
	}
	return (_hullUndersides[key] = std::move(under)).get();
}

/**
 * The colour a UFO's floors hanging over the outside show from below (see hullUndersideFloor), chosen once per battle: of
 * its plates hanging there, the underside colour most of them have (a plate's underside: its top's colour nearest their
 * average, see colorHiddenSides): Final Mod Pack's Battleship hangs 214 of its hull's grey plates and 42 of its rooms'
 * purple floor panels over the ground.
 * @param ufoNumber The UFO's index in _ufos, plus 1.
 * @return The colour; 0 for none (no plate of it hangs over the outside).
 */
Uint8 FirstPersonView::hullUndersideOf(int ufoNumber)
{
	UfoSpot &ufo = _ufos[ufoNumber - 1];
	if (ufo.hullUnderside >= 0)
	{
		return (Uint8)ufo.hullUnderside;
	}
	const int tilesPerLevel = _save->getMapSizeX() * _save->getMapSizeY();
	int counts[256] = {};
	for (const int tileIndex : ufo.tiles)
	{
		if (tileIndex < tilesPerLevel || overUfoRoom(tileIndex)) continue;
		const MapData *floorData = _save->getTile(tileIndex)->getMapData(O_FLOOR);
		const VoxelModel *plate = floorData ? getModel(floorData, -1, false) : nullptr;
		if (plate && !plate->empty && !plate->ghostly && plate->ceiling && plate->max[2] <= PlateTopLayerMost) ++counts[plate->ceiling];
	}
	const int most = (int)(std::max_element(counts + 1, counts + 256) - counts);
	ufo.hullUnderside = counts[most] ? most : 0;
	return (Uint8)ufo.hullUnderside;
}

/**
 * Is a UFO's tile over one of the UFO's rooms: is the tile under it the UFO's, and on the UFO's own floor (or on none)? The
 * map closes a room with walls on its tiles' west and north edges, so the tile just past a room's east or south wall holds
 * that wall and stands on the ground round the UFO: it is the outside (a tester, GitHub issue #300, Final Mod Pack's
 * Battleship: the floors over its pods' outer walls, a ring of the rooms' purple panels round every pod, showed from below
 * while the rest of the underside was the hull: "entire underside hull per floor should be one color").
 * @param index The tile's index in the map (on a level above the lowest).
 * @return True if a room of the UFO is under it.
 */
bool FirstPersonView::overUfoRoom(int index) const
{
	const int below = index - _save->getMapSizeX() * _save->getMapSizeY();
	if (below < 0 || below >= (int)_ufoPhaseOfTile.size() || !(_ufoPhaseOfTile[below] & UfoTileBit))
	{
		return false;
	}
	const MapData *floor = shownPart(below, _save->getTile(below), O_FLOOR);
	return !floor || !floor->getDataset() || _ufoDataSets.count(floor->getDataset()->getName()) > 0;
}

/**
 * Notes the light sources and UFO machinery on a tile near the camera: lamps (within 480
 * voxels, 30 tiles) for the pools of light they cast, and discovered UFO power sources and
 * navigation consoles (within 240 voxels) for their particles. A lamp shines on what you see
 * even if its own tile is still unexplored.
 * @param tile The tile.
 * @param tileView Its snapshot for this frame (see snapshotTile).
 */
void FirstPersonView::noteLightsAndDevices(const Tile *tile, const TileView &tileView)
{
	if (tileView.empty)
	{
		return;
	}
	// The tile's north-west bottom corner in world voxels, and (dx, dy) from the camera to the
	// middle of the tile.
	const Position tilePos = tile->getPosition();
	const float originX = tilePos.x * 16.0f, originY = tilePos.y * 16.0f, originZ = tilePos.z * 24.0f;
	const float dx = originX + 8.0f - (float)_eye[0], dy = originY + 8.0f - (float)_eye[1];
	if (dx * dx + dy * dy < 480.0f * 480.0f)
	{
		for (int part = 0; part < 4; ++part)
		{
			const VoxelModel *model = tileView.part[part];
			const MapData *mapData = tile->getMapData((TilePart)part);
			if (!model || !mapData) continue;

			// A part that shines by the game's rules: a lamp at the centre of its bright voxels,
			// as strong as the game's light level for it says (12 or more is full strength), in
			// its glow colour. Taken from its first frame, so the pool of light it casts stays
			// put while the part animates.
			if (((tileView.emissive >> part) & 1) && mapData->getLightSource() > 0)
			{
				const VoxelModel *steadyModel = getModel(mapData);
				LightSpot light = { { originX + steadyModel->glow[0], originY + steadyModel->glow[1], originZ + steadyModel->glow[2] },
					std::min(1.0f, mapData->getLightSource() / 12.0f), steadyModel->glowColor };
				_nearbyLights.push_back(light);
			}

			// A UFO power source or navigation console that has been seen, closer: the box of
			// its solid voxels (centre and half size, in world voxels).
			const SpecialTileType specialType = mapData->getSpecialType();
			if (tileView.discovered && (specialType == UFO_POWER_SOURCE || specialType == UFO_NAVIGATION) && dx * dx + dy * dy < 240.0f * 240.0f)
			{
				DeviceSpot device;
				for (int axis = 0; axis < 3; ++axis)
				{
					const float axisOrigin = axis == 0 ? originX : axis == 1 ? originY : originZ;
					device.pos[axis] = axisOrigin + (model->min[axis] + model->max[axis] + 1) * 0.5f;
					device.half[axis] = (model->max[axis] + 1 - model->min[axis]) * 0.5f;
				}
				device.power = specialType == UFO_POWER_SOURCE;
				_nearbyDevices.push_back(device);
			}
		}
	}
}

/**
 * Keeps only the 16 lamps nearest the camera (measured across the ground, ignoring height).
 * Every shaded pixel looks at every lamp, so their number is what the lighting costs.
 */
void FirstPersonView::keepNearestLights()
{
	const size_t maxLights = 16;
	if (_nearbyLights.size() > maxLights)
	{
		// Sort just the nearest 16 to the front (by squared distance), and drop the rest.
		const float eyeX = (float)_eye[0], eyeY = (float)_eye[1];
		std::partial_sort(_nearbyLights.begin(), _nearbyLights.begin() + maxLights, _nearbyLights.end(),
			[eyeX, eyeY](const LightSpot &first, const LightSpot &second) {
			return (first.pos[0] - eyeX) * (first.pos[0] - eyeX) + (first.pos[1] - eyeY) * (first.pos[1] - eyeY)
				< (second.pos[0] - eyeX) * (second.pos[0] - eyeX) + (second.pos[1] - eyeY) * (second.pos[1] - eyeY);
		});
		_nearbyLights.resize(maxLights);
	}
}

/**
 * Puts the doors swinging into this frame's snapshot. Each door turns as a slab around its hinge
 * over DoorSwingTime ms (eased in and out), coloured from the door as it was, from the wall it
 * left to where the game has it now (see trackDoors); meanwhile the door's new part is hidden,
 * so the game's own door appears only when the swing ends, right where the swing put it.
 * @param tileCount The number of tiles on the map.
 */
void FirstPersonView::updateDoorSwings(int tileCount)
{
	_doorSwings.clear();
	const Uint32 now = SDL_GetTicks();
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY();
	// Points a tile's rays at a swing, in its first free slot: two doors can swing through one
	// tile at once (its west and north doors). A third at the same moment isn't traced.
	auto addSwingTo = [this](int tileIndex, Sint16 swingIndex)
	{
		TileView &tileView = _tileViews[tileIndex];
		for (Sint16 &slot : tileView.swing)
		{
			if (slot < 0) { slot = swingIndex; break; }
		}
		tileView.empty = false;
		_tileFlags[tileIndex] |= TileTraced | TileSwinging; // the rays look into it, and always trace the door
		_swungTiles.push_back(tileIndex); // (its snapshot is taken afresh next frame, see snapshotTiles)
	};
	for (auto door = _doorAnimations.begin(); door != _doorAnimations.end();)
	{
		// How far the swing has got (0 to 1), and where the door's tile is (in tiles).
		const float progress = std::min(1.0f, (now - door->start) / (float)DoorSwingTime);
		const int tileX = door->tile % mapSizeX, tileY = (door->tile / mapSizeX) % mapSizeY, tileZ = door->tile / (mapSizeX * mapSizeY);
		const bool westWall = door->part == O_WESTWALL;

		// Forget the swing when it has ended (the game's own door shows where it came to rest),
		// or when the door is no longer there (it turned again, or was destroyed: its record has
		// gone from the part). (The swing index has to fit a Sint16.)
		const bool stillThere = door->tile < tileCount && _save->getTile(door->tile)->getMapData((TilePart)door->hiddenPart) == door->openDoor;
		if (!stillThere || progress >= 1.0f || _doorSwings.size() >= 32000)
		{
			door = _doorAnimations.erase(door);
			continue;
		}

		// The door's angle around the hinge, eased (smoothstep), in radians from +x (east)
		// towards +y (south).
		const float eased = progress * progress * (3.0f - 2.0f * progress);
		const float angle = door->fromAngle + (door->toAngle - door->fromAngle) * eased;

		// The swinging slab: hinged one voxel in from the tile's north-west corner, as tall as
		// the door, in world voxels.
		DoorSwing swing;
		swing.hinge[0] = tileX * 16.0f + 1.0f;
		swing.hinge[1] = tileY * 16.0f + 1.0f;
		swing.dir[0] = std::cos(angle);
		swing.dir[1] = std::sin(angle);
		swing.z0 = tileZ * 24.0f + door->model->min[2];
		swing.z1 = tileZ * 24.0f + door->model->max[2] + 1;
		swing.model = door->model;
		swing.westWall = westWall;

		// In the door's own tile (it turns inside it): hide the door's new part and point the
		// rays at the swing.
		TileView &tileView = _tileViews[door->tile];
		_swungTiles.push_back(door->tile);
		tileView.part[door->hiddenPart] = nullptr;
		tileView.next[door->hiddenPart] = nullptr;
		addSwingTo(door->tile, (Sint16)_doorSwings.size());
		_doorSwings.push_back(swing);
		++door;
	}
}

/// The length of (x, y). (Not std::hypot: on floats that is hypotf, which asks for glibc 2.35, and the release must run on 2.34.)
static float flatLength(float x, float y)
{
	return std::sqrt(x * x + y * y);
}

/**
 * Turns a frame's shape from its art, as on a lathe, from a height up: for a thing in motion round its own upright
 * axis that the mod's table names (`turned:`, see FirstPersonView::turnedFrom). The game's shape is one for all the
 * frames, so a collar rising round a rod and the thin rod standing alone were the same block with other paint (the
 * owner: the pedestals of XPiratez's T'leth base "do not move as shapes").
 * The thing is taken as discs about the axis, one a height. The art shows a disc as an ellipse: as wide as the disc
 * on the row its middle lands on, and its far rim on the rows above, narrowing. So, from the bottom up, a height
 * whose row is wider than the far rims of the discs below it would be has a disc of its own, as wide as the row
 * (a drum's side, a collar); a height whose row those rims account for shows nothing of its own, and what stands
 * there is what stands on the disc: the next disc found above, or, with none above, the game's shape. Read plainly,
 * row by row, a flat slab became a dome.
 * (A disc is cut by the tile's sides, so a wide one is the tile's square, and its far rim the square's corner.)
 * Voxels the game's shape hasn't got are coloured as the others, by the pixel they land on, or the nearest drawn one
 * toward the axis. Below the height the game's shape stands.
 * @param model The frame's model, built from the game's shape.
 * @param sprite The frame's art.
 * @param yOffset How much higher than usual the map draws the sprite (see buildModel).
 * @param from The height (voxels) the turned shape starts at.
 */
static void turnFromArt(FirstPersonView::VoxelModel &model, const Surface *sprite, int yOffset, int from)
{
	const int width = sprite->getWidth(), height = sprite->getHeight();
	// The shape's own upright axis (the middle of its voxels), and how far it reaches from it at each height.
	double sumX = 0.0, sumY = 0.0;
	int count = 0;
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
				if (model.color[z][y][x]) { sumX += x; sumY += y; ++count; }
	if (!count) return;
	const float axisX = (float)(sumX / count), axisY = (float)(sumY / count);
	float shape[Position::TileZ] = {}, art[Position::TileZ] = {}, reach[Position::TileZ] = {};
	bool own[Position::TileZ] = {};
	for (int z = 0; z < Position::TileZ; ++z)
	{
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
				if (model.color[z][y][x]) shape[z] = std::max(shape[z], flatLength(x - axisX, y - axisY) + 0.5f);
		// (Half the row's span: a pixel across is a voxel times the square root of two along the tile's diagonal.)
		const int row = (int)std::lround(24.0f + (axisX + axisY) * 0.5f - z + yOffset);
		int first = width, last = -1;
		for (int x = 0; row >= 0 && row < height && x < width; ++x)
		{
			if (sprite->getPixel(x, row))
			{
				first = std::min(first, x);
				last = x;
			}
		}
		art[z] = last < 0 ? 0.0f : (last - first + 1) * 0.5f / 1.41421356f;
	}
	// From the bottom up: the heights with a disc of their own.
	for (int z = 0; z < Position::TileZ; ++z)
	{
		// As wide as the far rims of the discs below are on this row. A disc's rim d rows up: the square root of its
		// reach squared less two d squared; and no disc goes past the tile, whose far corner narrows by the square
		// root of two a row (a slab filling the tile shows a diamond, not an ellipse).
		float rims = 0.0f;
		for (int below = 0; below < z; ++below)
		{
			if (!own[below]) continue;
			const float rows = (float)(z - below), left = reach[below] * reach[below] - 2.0f * rows * rows;
			const float rim = std::min(left > 0.0f ? std::sqrt(left) : 0.0f, (Position::TileXY * 0.5f - rows) * 1.41421356f);
			rims = std::max(rims, rim);
		}
		own[z] = art[z] > rims + TurnedRimSlack;
		reach[z] = own[z] ? art[z] : 0.0f;
	}
	// From the top down: the others have what stands on the disc below them, no wider than their row.
	float above = -1.0f;
	for (int z = Position::TileZ - 1; z >= 0; --z)
	{
		if (own[z]) above = reach[z];
		else reach[z] = std::min(art[z], above >= 0.0f ? above : shape[z]);
	}
	auto pixelAt = [&](int x, int y, int z) -> Uint8
	{
		const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
		return spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height ? sprite->getPixel(spriteX, spriteY) : 0;
	};
	for (int z = std::max(0, from); z < Position::TileZ; ++z)
	{
		for (int y = 0; y < Position::TileXY; ++y)
		{
			for (int x = 0; x < Position::TileXY; ++x)
			{
				const float fromAxisX = x - axisX, fromAxisY = y - axisY;
				const bool inside = reach[z] > 0.0f && fromAxisX * fromAxisX + fromAxisY * fromAxisY <= reach[z] * reach[z];
				if (!inside)
				{
					model.color[z][y][x] = 0;
					model.glass[z][y] &= (Uint16)~(1 << x);
					model.clear[z][y] &= (Uint16)~(1 << x);
				}
				else if (!model.color[z][y][x])
				{
					// (the pixel it lands on, or the first drawn one on the way to the axis)
					Uint8 color = 0;
					float atX = (float)x, atY = (float)y;
					for (int step = 0; !color && step < Position::TileXY; ++step)
					{
						color = pixelAt((int)std::lround(atX), (int)std::lround(atY), z);
						const float toAxisX = axisX - atX, toAxisY = axisY - atY, far = flatLength(toAxisX, toAxisY);
						if (far < 0.5f) break;
						atX += toAxisX / far;
						atY += toAxisY / far;
					}
					model.color[z][y][x] = color;
				}
			}
		}
	}
	// A voxel of a disc's top that the art hides behind what stands on the disc (the far side of a collar's top, behind
	// the rod) landed on that other's pixel: the far half of the top had the rod's shaded side for its colours. Turned
	// about its axis the thing is the same all round, so such a voxel takes the colour of one of the top's that the art
	// does show, as far from the axis: of those, the nearest to the point across the axis from it. (Only the tops: a
	// side's voxels hidden behind the thing's own side higher up land on that side, which is their look.)
	// (The art looks along x, y and z all growing by one.)
	struct Shown { float far; int x, y; Uint8 color; };
	std::vector<Shown> shown;
	std::vector<std::pair<int, int>> behind;
	for (int z = std::max(0, from); z < Position::TileZ; ++z)
	{
		shown.clear();
		behind.clear();
		for (int y = 0; y < Position::TileXY; ++y)
		{
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!model.color[z][y][x] || (z + 1 < Position::TileZ && model.color[z + 1][y][x])) continue;
				bool hidden = false;
				for (int step = 1; !hidden && x + step < Position::TileXY && y + step < Position::TileXY && z + step < Position::TileZ; ++step)
				{
					hidden = model.color[z + step][y + step][x + step] != 0;
				}
				if (hidden) behind.emplace_back(x, y);
				else shown.push_back({ flatLength(x - axisX, y - axisY), x, y, model.color[z][y][x] });
			}
		}
		for (const auto &voxel : behind)
		{
			const float far = flatLength(voxel.first - axisX, voxel.second - axisY), acrossX = 2.0f * axisX - voxel.first, acrossY = 2.0f * axisY - voxel.second;
			float best = FLT_MAX;
			for (const Shown &one : shown)
			{
				// (as far from the axis first: a voxel off counts as four across)
				const float score = std::abs(one.far - far) * 4.0f + flatLength(one.x - acrossX, one.y - acrossY);
				if (score < best)
				{
					best = score;
					model.color[z][voxel.second][voxel.first] = one.color;
				}
			}
		}
	}
	// (Its box again, over what there is now.)
	bool any = false;
	for (int axis = 0; axis < 3; ++axis)
	{
		model.min[axis] = 255;
		model.max[axis] = 0;
	}
	for (int z = 0; z < Position::TileZ; ++z)
		for (int y = 0; y < Position::TileXY; ++y)
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!model.color[z][y][x]) continue;
				any = true;
				const int voxel[3] = { x, y, z };
				for (int axis = 0; axis < 3; ++axis)
				{
					model.min[axis] = std::min<int>(model.min[axis], voxel[axis]);
					model.max[axis] = std::max<int>(model.max[axis], voxel[axis]);
				}
			}
	model.empty = !any;
}

/**
 * The height from which an animated part's frames are each turned from their art (see turnFromArt): what the mod's
 * table `turned:` gives for the part's data set and record, if its frames are different pictures. Kept for the record.
 * @param mapData The tile part's record.
 * @return The height in voxels, or -1 for a part the table doesn't name.
 */
int FirstPersonView::turnedFrom(const MapData *mapData)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->turnedFrom(mapData);
	}
	auto known = _turnedParts.find(mapData);
	if (known != _turnedParts.end())
	{
		return known->second;
	}
	int &from = _turnedParts[mapData];
	from = -1;
	MapDataSet *dataSet = mapData->getDataset();
	if (!dataSet || mapData->isUFODoor() || !artAnimates(mapData))
	{
		return from;
	}
	for (size_t record = 0; record < dataSet->getSize(); ++record)
	{
		if (dataSet->getObject(record) == mapData)
		{
			from = _game->getMod()->getFirstPerson().getTurnedFrom(dataSet->getName(), (int)record);
			break;
		}
	}
	return from;
}

/**
 * Tells whether a record's frames are different pictures: an animated part by its art, not only by its numbers (a
 * mod's wall may have two sprite numbers for one picture, see getModel).
 * @param mapData The tile part's record.
 * @return True if any frame's picture differs from the first's.
 */
bool FirstPersonView::artAnimates(const MapData *mapData)
{
	const Frames &frames = getFrames(mapData);
	SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
	const Surface *first = art && frames.animated ? art->getFrame(frames.sprite[0]) : nullptr;
	for (int frame = 1; first && frame < 8; ++frame)
	{
		const Surface *other = frames.sprite[frame] != frames.sprite[0] ? art->getFrame(frames.sprite[frame]) : nullptr;
		if (!other) continue;
		if (other->getWidth() != first->getWidth() || other->getHeight() != first->getHeight()) return true;
		for (int y = 0; y < first->getHeight(); ++y)
			for (int x = 0; x < first->getWidth(); ++x)
				if (first->getPixel(x, y) != other->getPixel(x, y)) return true;
	}
	return false;
}

/**
 * Tells whether a record's frames give different models: whether its animation shows in the view by its voxels (or
 * its own ghost's).
 * @param mapData The tile part's record.
 * @return True if a model animates at draw time or any frame differs from the first.
 */
bool FirstPersonView::modelsAnimate(const MapData *mapData)
{
	const Frames &frames = getFrames(mapData);
	const VoxelModel *first = getModel(mapData, frames.sprite[0], false);
	if (first->ventFan) return true; // no extra sprite over the spinning blades
	for (int frame = 1; frames.animated && frame < 8; ++frame)
	{
		const VoxelModel *other = getModel(mapData, frames.sprite[frame], false);
		if (other == first) continue;
		if (std::memcmp(other->color, first->color, sizeof(first->color)) != 0) return true;
		if (other->ghost != first->ghost && (!other->ghost || !first->ghost || std::memcmp(other->ghost->color, first->ghost->color, sizeof(first->color)) != 0)) return true;
	}
	return false;
}

/**
 * The art of an animated part that its model has no voxels for, to be drawn as a sprite standing in its tile (the
 * owner: "Test all animated world tiles so they actually animate in 3D"). A model is the game's shape for the part
 * coloured from its art, and the art is often more than the shape: a torch's flame above its holder, a candelabra's
 * candles, a hologram turning over its base, an aerial rising from a mound. Where that part of the art is what
 * animates, the part stood still in the view though the map shows it alive: 73 of XPiratez's animated records, 26 of
 * The X-Com Files', 3 of TFTD's, 1 of UFO's (see checkAnimatedParts). And some parts without any voxels got no ghost
 * either, their art being nowhere their kind of ghost stands (bubbles, sea spray, a planet turning as a "floor"):
 * those were not drawn at all.
 *
 * With voxels, and only where no two of its frames' models differ (the part stands still in the view): the pixels
 * no voxel of the shape lands on, of the pieces of art that change from frame to frame
 * (a piece: drawn pixels touching each other, among those the shape leaves out; so a flame comes whole, with the
 * candle under it, and art that never changes stays as it was). They stand on the shape: the sprite's pixel where
 * the middle of the shape's top lands is held there, so the piece keeps its place over the part from every side.
 * Without voxels and without a ghost in any frame: the whole art, standing where its middle column meets the floor
 * across the tile. A flame (see partKind) is drawn by its own rule; a sliding door's frames are its opening.
 * @param mapData The tile part's record.
 * @return What to draw, or null for none.
 */
const FirstPersonView::ArtOverlay *FirstPersonView::artOverlay(const MapData *mapData)
{
	if (_sharedModelsOwner)
	{
		return _sharedModelsOwner->artOverlay(mapData);
	}
	auto known = _artOverlays.find(mapData);
	if (known != _artOverlays.end())
	{
		return known->second.frames[0] ? &known->second : nullptr;
	}
	ArtOverlay &overlay = _artOverlays[mapData];
	const Frames &frames = getFrames(mapData);
	SurfaceSet *art = mapData->getDataset() ? mapData->getDataset()->getSurfaceset() : nullptr;
	if (!art || mapData->isUFODoor() || !artAnimates(mapData))
	{
		return nullptr;
	}
	// (A part the mod's table sets its voxels aside for and gives no shape, `gameVoxels: false`: nothing, its art neither.
	// TFTD's rising bubbles, a few dots in the deep's haze, stood out darker than the sea behind them; the view's own
	// bubbles rise everywhere under the sea. See buildModel.)
	if (MapDataSet *dataSet = mapData->getDataset())
	{
		int record = -1;
		for (size_t index = 0; index < dataSet->getSize() && record < 0; ++index)
		{
			if (dataSet->getObject(index) == mapData) record = (int)index;
		}
		const RuleFirstPerson::Shape *shape = _game->getMod()->getFirstPerson().getShape(dataSet->getName(), record, Options::getActiveMaster());
		if (shape && !shape->gameVoxels && shape->boxes.empty()) return nullptr;
	}
	if (const VoxelModel *kind = partKind(mapData, false))
	{
		if (kind->ghostKind == 5) return nullptr; // (a flame: drawn as its sprite already)
	}
	const Surface *pictures[8];
	int width = 0, height = 0;
	for (int frame = 0; frame < 8; ++frame)
	{
		pictures[frame] = art->getFrame(frames.sprite[frame]);
		if (!pictures[frame] || (frame && (pictures[frame]->getWidth() != width || pictures[frame]->getHeight() != height))) return nullptr;
		width = pictures[frame]->getWidth();
		height = pictures[frame]->getHeight();
	}
	// The models of its frames: has it voxels (its own, or a ghost's) in any of them?
	const VoxelModel *models[8];
	bool anyVoxels = false, ownVoxels = false;
	for (int frame = 0; frame < 8; ++frame)
	{
		models[frame] = getModel(mapData, frames.sprite[frame], false);
		anyVoxels = anyVoxels || !models[frame]->empty || models[frame]->ghost;
		// (Its own voxels, or a ghost the view draws solid: low art laid or stood on the floor, which shows what of the
		// art is near the ground and nothing of what floats over it: a globe turning over its projector.)
		ownVoxels = ownVoxels || (!models[frame]->empty && (!models[frame]->ghostly || models[frame]->solidGhost));
	}
	const int yOffset = mapData->getYOffset();
	std::vector<char> shown[8];
	int total = 0;
	if (!anyVoxels)
	{
		// Nothing of it is drawn: its whole art, where its middle column meets the floor across the tile's middle.
		long columns = 0, drawn = 0;
		for (int frame = 0; frame < 8; ++frame)
		{
			shown[frame].assign((size_t)width * height, 0);
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
					if (pictures[frame]->getPixel(x, y)) { shown[frame][(size_t)y * width + x] = 1; columns += x; ++drawn; }
		}
		if (!drawn) return nullptr;
		total = (int)drawn;
		const float column = std::clamp(columns / (float)drawn, 0.0f, 32.0f);
		overlay.anchorX = (int)std::lround(column);
		overlay.anchorY = 32 + yOffset;
		overlay.point[0] = column / 2.0f;
		overlay.point[1] = 16.0f - column / 2.0f;
		overlay.point[2] = 0.0f;
	}
	else if (ownVoxels)
	{
		// The pixels the shape's voxels land on (the first frame's: the game's shape is one for all its frames),
		// the middle of the shape, and its top.
		const VoxelModel &shape = *models[0];
		if (shape.empty || (shape.ghostly && !shape.solidGhost)) return nullptr;
		// Only a part that stands still in the view: no two of its frames' models differ. One whose model shows its
		// animation is left as it is, whatever more its art has round it (a first version drew a sprite for every part
		// with changing art outside its shape: 697 of XPiratez's records, the sea's every tile among TFTD's).
		if (modelsAnimate(mapData)) return nullptr;
		std::vector<char> covered((size_t)width * height, 0);
		double sumX = 0.0, sumY = 0.0;
		int count = 0;
		for (int z = 0; z < Position::TileZ; ++z)
			for (int y = 0; y < Position::TileXY; ++y)
				for (int x = 0; x < Position::TileXY; ++x)
				{
					if (!shape.color[z][y][x]) continue;
					sumX += x; sumY += y; ++count;
					const int spriteX = 16 + x - y, spriteY = 24 + (x + y) / 2 - z + yOffset;
					if (spriteX >= 0 && spriteY >= 0 && spriteX < width && spriteY < height) covered[(size_t)spriteY * width + spriteX] = 1;
				}
		if (!count) return nullptr;
		// The pixels that change from frame to frame.
		std::vector<char> changing((size_t)width * height, 0);
		for (int frame = 1; frame < 8; ++frame)
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
					if (pictures[frame]->getPixel(x, y) != pictures[0]->getPixel(x, y)) changing[(size_t)y * width + x] = 1;
		// Each frame: the pieces of its art outside the shape that hold a changing pixel, whole.
		std::vector<int> toVisit;
		int seeds = 0;
		for (int frame = 0; frame < 8; ++frame)
		{
			shown[frame].assign((size_t)width * height, 0);
			toVisit.clear();
			for (int at = 0; at < width * height; ++at)
			{
				if (changing[at] && !covered[at] && pictures[frame]->getPixel(at % width, at / width))
				{
					shown[frame][at] = 1;
					toVisit.push_back(at);
					++seeds;
				}
			}
			while (!toVisit.empty())
			{
				const int at = toVisit.back();
				toVisit.pop_back();
				for (int dy = -1; dy <= 1; ++dy)
					for (int dx = -1; dx <= 1; ++dx)
					{
						const int x = at % width + dx, y = at / width + dy;
						if (x < 0 || y < 0 || x >= width || y >= height) continue;
						const int next = y * width + x;
						if (shown[frame][next] || covered[next] || !pictures[frame]->getPixel(x, y)) continue;
						shown[frame][next] = 1;
						toVisit.push_back(next);
					}
			}
			for (const char pixel : shown[frame]) total += pixel;
		}
		if (seeds < ArtOverlayMinPixels) return nullptr; // (a speck or two: not worth a sprite)
		const float middleX = (float)(sumX / count) + 0.5f, middleY = (float)(sumY / count) + 0.5f, top = shape.max[2] + 1.0f;
		overlay.point[0] = middleX;
		overlay.point[1] = middleY;
		overlay.point[2] = top;
		overlay.anchorX = (int)std::lround(16.0f + middleX - middleY);
		overlay.anchorY = (int)std::lround(24.0f + (middleX + middleY) / 2.0f - top + yOffset);
	}
	else
	{
		return nullptr; // (a ghost shows it)
	}
	overlay.lit = mapData->getLightSource() > 0;
	for (int frame = 0; frame < 8; ++frame)
	{
		overlay.frames[frame] = new Surface(width, height);
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x)
				if (shown[frame][(size_t)y * width + x]) overlay.frames[frame]->setPixel(x, y, pictures[frame]->getPixel(x, y));
	}
	_anyArtOverlay = true;
	return &overlay;
}

void FirstPersonView::clearArtOverlays()
{
	for (auto &entry : _artOverlays)
	{
		for (Surface *&frame : entry.second.frames)
		{
			delete frame;
			frame = nullptr;
		}
	}
	_artOverlays.clear();
	_anyArtOverlay = false;
}

/**
 * Every tile set the mod knows: its terrains', its UFOs' and its crafts' (for the developer's checks below).
 * @param mod The mod.
 * @return The sets, each once.
 */
static std::vector<MapDataSet*> everyTileSet(Mod *mod)
{
	std::vector<MapDataSet*> sets;
	auto add = [&](RuleTerrain *terrain)
	{
		if (!terrain) return;
		for (MapDataSet *set : *terrain->getMapDataSets())
		{
			if (std::find(sets.begin(), sets.end(), set) == sets.end()) sets.push_back(set);
		}
	};
	for (const std::string &name : mod->getTerrainList()) add(mod->getTerrain(name));
	for (const std::string &name : mod->getUfosList()) add(mod->getUfo(name) ? mod->getUfo(name)->getBattlescapeTerrainData() : nullptr);
	for (const std::string &name : mod->getCraftsList()) add(mod->getCraft(name) ? mod->getCraft(name)->getBattlescapeTerrainData() : nullptr);
	return sets;
}

/**
 * A developer's check, run where a battle begins when OPENXCOM3D_ANIMATION_CHECK names a file: every animated
 * record (a tile part whose eight frames aren't one picture) of every tile set the mod knows, its terrains', its
 * UFOs' and its crafts', and whether its animation shows in the view, as the view would build it with the settings
 * that are on. Written to the file, a line a record, tab between the fields:
 *   set, record, part (floor, west, north, object), pictures, the share of its drawn pixels that changes a step
 *   (%), its voxels, the steps of its art (frames that differ from the one before) and how many of them show (the
 *   two frames' models differ), the share of its voxels that changes a step (%), the kind of ghost it is (0: it has
 *   voxels), "light" or "motion" (see pulsingFrames), and the verdict:
 *   animates  every step of its art shows;
 *   rotor     the housing stays still while the blades turn at draw time;
 *   partly    some steps show, some are the same model twice;
 *   frozen    no step shows: the art changes where the model has nothing (above or beside the game's shape);
 *   unseen    it is not drawn at all (no voxels and no ghost of it);
 *   sprite    a flame, drawn as its sprite and animated so (see partKind);
 *   door      a sliding door: its frames are its opening (see snapshotTile);
 *   animates+sprite  ... and the art outside its shape that animates is drawn as a sprite (see artOverlay);
 *   lights    a UFO's part with the setting "UFO lights": a steady model whose lights pulse (so many voxels);
 *   steady+sprite  ... without lights, its models all alike: the art outside its shape that animates is a sprite;
 *   steady    ... and nothing of it moves.
 * @param path The file to write.
 */
void FirstPersonView::checkAnimatedParts(const char *path)
{
	Mod *mod = _game->getMod();
	std::vector<MapDataSet*> sets = everyTileSet(mod);

	FILE *out = fopen(path, "w");
	if (!out)
	{
		return;
	}
	std::map<std::string, int> verdicts;
	const std::vector<Uint16> *loftData = mod->getVoxelData();
	static const char *const partNames[] = { "floor", "west", "north", "object" };
	for (MapDataSet *set : sets)
	{
		try
		{
			set->loadData(mod->getMCDPatch(set->getName()));
		}
		catch (const std::exception &)
		{
			fprintf(out, "%s\t-\t-\t-\t-\t-\t-\t-\t-\t-\t-\tnot loaded\n", set->getName().c_str());
			continue;
		}
		SurfaceSet *art = set->getSurfaceset();
		for (size_t record = 0; art && record < set->getSize(); ++record)
		{
			const MapData *mapData = set->getObject(record);
			const Frames &frames = getFrames(mapData);
			if (!frames.animated)
			{
				continue;
			}
			int pictures[8], pictureCount = 0;
			for (int frame = 0; frame < 8; ++frame)
			{
				if (std::find(pictures, pictures + pictureCount, frames.sprite[frame]) == pictures + pictureCount) pictures[pictureCount++] = frames.sprite[frame];
			}
			// The art's steps, and how much of the picture each changes.
			int artSteps = 0, shownSteps = 0, voxels = 0;
			double artShare = 0.0, voxelShare = 0.0;
			const bool door = mapData->isUFODoor();
			bool ufoPart = _ufoDataSets.count(set->getName()) && Options::fpsUfoLights;
			int lit = 0;
			if (ufoPart && !door)
			{
				UfoModel steady;
				const float nowhere[2] = { 0.0f, 0.0f };
				buildUfoModel(mapData, nowhere, steady);
				for (int z = 0; z < Position::TileZ; ++z)
					for (int y = 0; y < Position::TileXY; ++y)
						for (int x = 0; x < Position::TileXY; ++x) lit += (steady.lit[z][y] >> x) & 1;
				const VoxelModel *shape = getModel(mapData, frames.sprite[0], false);
				ufoPart = !shape->empty && (lit > 0 || !modelsAnimate(mapData)) && turnedFrom(mapData) < 0; // (as findUfos gives out the steady models)
			}
			bool anyDrawn = false;
			int ghostKind = 0;
			for (int frame = 0; frame < 8; ++frame)
			{
				const int next = (frame + 1) % 8;
				const Surface *from = art->getFrame(frames.sprite[frame]), *to = art->getFrame(frames.sprite[next]);
				if (frames.sprite[frame] == frames.sprite[next] || !from || !to || from->getWidth() != to->getWidth() || from->getHeight() != to->getHeight())
				{
					continue;
				}
				int drawn = 0, changed = 0;
				for (int y = 0; y < from->getHeight(); ++y)
				{
					for (int x = 0; x < from->getWidth(); ++x)
					{
						const Uint8 before = from->getPixel(x, y), after = to->getPixel(x, y);
						drawn += before || after;
						changed += before != after;
					}
				}
				if (!changed)
				{
					continue; // (two numbers for one picture)
				}
				++artSteps;
				artShare += drawn ? changed / (double)drawn : 0.0;
				if (door || ufoPart)
				{
					continue;
				}
				// The two frames as the view builds them: their voxels, and those of their own ghosts.
				const VoxelModel *models[2] = { getModel(mapData, frames.sprite[frame], false), getModel(mapData, frames.sprite[next], false) };
				int solid = 0, differing = 0;
				for (int layer = 0; layer < 2; ++layer)
				{
					const VoxelModel *now = layer ? models[0]->ghost : models[0], *then = layer ? models[1]->ghost : models[1];
					if (!now && !then) continue;
					for (int z = 0; z < Position::TileZ; ++z)
						for (int y = 0; y < Position::TileXY; ++y)
							for (int x = 0; x < Position::TileXY; ++x)
							{
								const Uint8 a = now && !now->empty ? now->color[z][y][x] : 0, b = then && !then->empty ? then->color[z][y][x] : 0;
								solid += a || b;
								differing += a != b;
							}
				}
				anyDrawn = anyDrawn || solid;
				ghostKind = std::max<int>(ghostKind, models[0]->ghostKind);
				voxels = std::max(voxels, solid);
				shownSteps += differing > 0;
				voxelShare += solid ? differing / (double)solid : 0.0;
			}
			if (!artSteps)
			{
				continue;
			}
			std::string verdict;
			const bool overlay = !door && Options::fpsGhostParts != 0 && artOverlay(mapData) != nullptr;
			if (door)
			{
				verdict = "door";
			}
			else if (getModel(mapData)->ventFan)
			{
				verdict = "rotor";
			}
			else if (ufoPart)
			{
				voxels = lit;
				verdict = lit ? "lights" : overlay ? "steady+sprite" : "steady";
			}
			else if (!anyDrawn)
			{
				const VoxelModel *kind = partKind(mapData, false);
				verdict = (kind && kind->ghostKind == 5) || overlay ? "sprite" : "unseen";
			}
			else if (overlay)
			{
				verdict = "animates+sprite"; // (its art outside its shape is drawn as a sprite: see artOverlay)
			}
			else
			{
				verdict = shownSteps == artSteps ? "animates" : shownSteps ? "partly" : "frozen";
			}
			++verdicts[verdict];
			fprintf(out, "%s\t%d\t%s\t%d\t%.1f\t%d\t%d\t%d\t%.1f\t%d\t%s\t%s\n", set->getName().c_str(), (int)record,
				mapData->getObjectType() >= 0 && mapData->getObjectType() < 4 ? partNames[mapData->getObjectType()] : "?", pictureCount,
				100.0 * artShare / artSteps, voxels, artSteps, shownSteps, 100.0 * voxelShare / artSteps, ghostKind,
				hasNoVoxels(mapData, *loftData) ? "ghost" : pulsingFrames(mapData) ? "light" : "motion", verdict.c_str());
		}
	}
	fclose(out);
	std::string summary;
	for (const auto &verdict : verdicts) summary += " " + verdict.first + " " + std::to_string(verdict.second);
	Log(LOG_INFO) << "OpenXcom3D: animated parts in " << sets.size() << " tile sets:" << summary << " (written to " << path << ")";
}


/// A developer's arena: the spot of its fifteen left empty (the middle one).
static const int ArenaEmptySpot = 7;

/**
 * A developer's arena, run while OPENXCOM3D_ANIMATION_ARENA names a path: what checkAnimatedParts tells of the models,
 * seen on the screen. Every animated record of every tile set the mod knows (but the sliding doors, whose frames are
 * their opening) stands, twelve at a time, on a patch of the battle's map cleared from the ground up, floored and in
 * daylight, before a camera fixed above it: rows of five, five and three spots, one of them left empty to tell what
 * else changes on the screen. A script outside asks for the next batch by making the file <path>.go, takes pictures
 * of the screen over a whole cycle of the animation and measures what changes where each part stands; where that is
 * on the screen is written to <path>.tsv, a line a spot (batch, spot, set, record, part, left, top, right, bottom; the
 * empty spot's set is "-", a spot not used "x"), and "done" after the last batch. No units are drawn meanwhile, and
 * the battle is no good for playing after.
 * Two files change what is shown: <path>.only lists the records to show instead, animated or not, a line each (set,
 * record); with <path>.sparse there, a batch is three parts far apart, out of the reach of each other's light.
 * (A part of a set UFOs are built from stands here alone, which is no UFO: it plays its frames, as with the setting
 * "UFO lights" off; its steady model with pulsing lights shows inside a UFO only.)
 * And with a file <path>.save there, holding a page's number, nothing of the above: the parts are laid all over the
 * map for a player to walk among, and written as a save (see arenaSave).
 * Called as a frame begins, before the camera's axes are made.
 */
int WatchedAlone = -1; // (the developer's camera, below: the id of the only unit drawn; -1 for all of them as ever, -2 for none)

void FirstPersonView::arenaStep()
{
	// (A developer's camera on a unit: while OPENXCOM3D_WATCH_UNIT names a file holding "id degrees tiles", the view
	// looks at that unit from so many tiles away, so many degrees round from its front: for a look at a voxel body in
	// the game itself, from any side. The file is read again every half second. The battle's debug mode goes on. A
	// fourth number, 1, leaves the other units undrawn: a unit standing in a crowd is seen whole, see WatchedAlone;
	// 2 leaves every unit undrawn: the same picture without it, to tell its pixels by. A fifth number is the view's
	// pitch in degrees instead of a look at the unit: 90 straight up, for the sky.)
	static const char *const watch = getenv("OPENXCOM3D_WATCH_UNIT");
	if (watch && _save && !_sharedModelsOwner && getWidth() >= 320)
	{
		static int id = -1, alone = 0;
		static float degrees = 0.0f, tiles = 3.0f, pitchDegrees = 0.0f;
		static bool pitched = false;
		static Uint32 read = 0;
		if (!_save->getDebugMode()) _save->setDebugMode(); // (every unit shown, seen by the player or not)
		if (SDL_GetTicks() - read > 500 || !read)
		{
			read = SDL_GetTicks();
			if (FILE *asked = fopen(watch, "r"))
			{
				alone = 0;
				const int fields = fscanf(asked, "%d %f %f %d %f", &id, &degrees, &tiles, &alone, &pitchDegrees);
				if (fields < 3) id = -1;
				pitched = fields >= 5;
				fclose(asked);
				WatchedAlone = alone == 2 ? -2 : alone ? id : -1;
			}
		}
		for (BattleUnit *unit : *_save->getUnits())
		{
			if (unit->getId() != id || unit->getPosition().x < 0) continue; // (a dead unit too: the camera on where it lies)
			const int size = unit->getArmor()->getSize();
			const Tile *tile = _save->getTile(unit->getPosition());
			const double feet[3] = { unit->getPosition().x * 16.0 + 8.0 * size, unit->getPosition().y * 16.0 + 8.0 * size,
				unit->getPosition().z * 24.0 - (tile ? tile->getTerrainLevel() : 0) };
			// (a unit's direction 0 looks north, clockwise; the view's yaw 0 looks east)
			const double from = (unit->getDirection() * 45.0 - 90.0 + degrees) * Pi / 180.0, away = tiles * 16.0;
			setEye(feet[0] + std::cos(from) * away, feet[1] + std::sin(from) * away, feet[2] + 14.0 + 4.0 * size);
			_yaw = from + Pi;
			_pitch = pitched ? pitchDegrees * Pi / 180.0 : -std::atan2(6.0, away);
			break;
		}
	}
	static const char *const path = getenv("OPENXCOM3D_ANIMATION_ARENA");
	if (!path || !_save || _sharedModelsOwner || getWidth() < 320 || _arena.failed)
	{
		return;
	}
	Arena &arena = _arena;
	// (Spots two tiles apart in a row, the rows four and three tiles apart, the camera four tiles before the nearest:
	// seen from that high, the box round a tile reaches over the ground behind it to a third again of its distance,
	// and no part's place on the screen holds another's. The nearest row's outer spots would be off the screen.)
	static const int Columns = 5, Rows = 3, ColumnStep = 2, Back = 4, Margin = 2, FarMargin = 5;
	static const int RowAt[Rows] = { 0, 4, 7 };
	const int sizeX = _save->getMapSizeX(), sizeY = _save->getMapSizeY(), sizeZ = _save->getMapSizeZ();
	if (!arena.ready)
	{
		Mod *mod = _game->getMod();
		std::set<std::pair<std::string, int>> only;
		bool listed = false;
		if (FILE *list = fopen((std::string(path) + ".only").c_str(), "r"))
		{
			listed = true;
			char name[128];
			int record = 0;
			while (fscanf(list, "%127s %d", name, &record) == 2) only.emplace(name, record);
			fclose(list);
		}
		if (FILE *sparse = fopen((std::string(path) + ".sparse").c_str(), "r"))
		{
			arena.sparse = true;
			fclose(sparse);
		}
		for (MapDataSet *set : everyTileSet(mod))
		{
			try
			{
				set->loadData(mod->getMCDPatch(set->getName()));
			}
			catch (const std::exception &)
			{
				continue;
			}
			for (size_t record = 0; set->getSurfaceset() && record < set->getSize(); ++record)
			{
				MapData *mapData = set->getObject(record);
				const bool shown = listed ? only.count(std::make_pair(set->getName(), (int)record)) > 0 : getFrames(mapData).animated && !mapData->isUFODoor();
				if (shown) arena.parts.emplace_back(mapData, (int)record);
			}
		}
		for (int index = 0; index < _save->getMapSizeXYZ() && !arena.floor; ++index)
		{
			MapData *floor = _save->getTile(index)->getMapData(O_FLOOR);
			if (floor && !floor->isGravLift() && !getFrames(floor).animated && !getModel(floor, getFrames(floor).sprite[0], false)->empty)
			{
				arena.floor = floor;
				_save->getTile(index)->getMapData(&arena.floorRecord, &arena.floorSet, O_FLOOR);
			}
		}
		if (FILE *asked = fopen((std::string(path) + ".save").c_str(), "r"))
		{
			int page = 1;
			if (fscanf(asked, "%d", &page) != 1) page = 1;
			fclose(asked);
			arena.failed = true; // (nothing more of the arena after it)
			if (arena.floor) arenaSave(path, std::max(1, page));
			return;
		}
		const int wide = (Columns - 1) * ColumnStep + 1 + 2 * Margin, deep = FarMargin + RowAt[Rows - 1] + 1 + Back + 1 + Margin;
		if (sizeX < wide || sizeY < deep || sizeZ < 3 || !arena.floor)
		{
			Log(LOG_ERROR) << "OpenXcom3D: no room for the animation arena on this map";
			arena.failed = true;
			return;
		}
		arena.origin = Position((sizeX - wide) / 2 + Margin, (sizeY - deep) / 2 + FarMargin, 0);
		// The patch: all of the map seen, nothing on it from the ground up but the floor, in daylight.
		_save->setDebugMode();
		for (int z = 0; z < sizeZ; ++z)
			for (int y = arena.origin.y - FarMargin; y < arena.origin.y - FarMargin + deep; ++y)
				for (int x = arena.origin.x - Margin; x < arena.origin.x - Margin + wide; ++x)
				{
					Tile *tile = _save->getTile(Position(x, y, z));
					for (int part = 0; part < 4; ++part) tile->setMapData(z == 0 && part == O_FLOOR ? arena.floor : nullptr, -1, -1, (TilePart)part);
					tile->setSmoke(0);
					tile->setFire(0);
				}
		_save->setGlobalShade(0);
		_save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
		if (FILE *out = fopen((std::string(path) + ".tsv").c_str(), "w")) fclose(out);
		Log(LOG_INFO) << "OpenXcom3D: the animation arena is ready, " << arena.parts.size() << " parts to show";
		arena.ready = true;
	}
	// The camera: above the middle of the rows' width, before the nearest, looking north and down, half way between
	// the nearest row's foot and the farthest's top.
	const double eyeHeight = std::min(sizeZ * (double)Position::TileZ - 2.0, 90.0);
	setEye((arena.origin.x + (Columns - 1) * ColumnStep * 0.5 + 0.5) * Position::TileXY, (arena.origin.y + RowAt[Rows - 1] + 0.5 + Back) * Position::TileXY, eyeHeight);
	_yaw = -Pi / 2.0;
	_pitch = -0.5 * (std::atan2(eyeHeight, (Back - 0.5) * Position::TileXY) + std::atan2(eyeHeight - Position::TileZ, (Back + RowAt[Rows - 1] + 0.5) * Position::TileXY));
	// The next batch, when the script asks.
	const std::string go = std::string(path) + ".go";
	FILE *asked = fopen(go.c_str(), "r");
	if (!asked)
	{
		return;
	}
	fclose(asked);
	remove(go.c_str());
	++arena.batch;
	arena.spots.clear();
	for (int spot = 0; spot < Columns * Rows; ++spot)
	{
		const Position at(arena.origin.x + (spot % Columns) * ColumnStep, arena.origin.y + RowAt[spot / Columns], 0);
		Tile *tile = _save->getTile(at);
		for (int part = 0; part < 4; ++part) tile->setMapData(part == O_FLOOR ? arena.floor : nullptr, -1, -1, (TilePart)part);
		const bool offScreen = (spot / Columns == Rows - 1 && (spot % Columns == 0 || spot % Columns == Columns - 1))
			|| (arena.sparse && spot != 0 && spot != Columns - 1 && spot != (Rows - 1) * Columns + Columns / 2);
		Arena::Spot laid = { at, nullptr, -1 };
		if (spot != ArenaEmptySpot && !offScreen && arena.next < arena.parts.size())
		{
			const std::pair<MapData*, int> &entry = arena.parts[arena.next++];
			tile->setMapData(entry.first, entry.second, 0, entry.first->getObjectType());
			artOverlay(entry.first); // (a set this battle hasn't got was not looked at for its sprites of art where the battle began)
			laid.part = entry.first;
			laid.record = entry.second;
		}
		arena.spots.push_back(laid);
	}
	// The view starts on the map afresh (no rubble flies for the parts gone), finds its UFOs' parts and its lifts
	// again, and the parts with a sprite of art.
	_wallsLastFrame[0].clear();
	findUfos();
	gpuForgetModels(); // (findUfos makes the UFO parts' steady models anew: the card knows a model by where it is kept)
	findLifts();
	_overlaySpotsAge = 0;
	arena.toLog = true;
}

/**
 * A developer's arena (see arenaStep): once a batch is laid and the camera's axes are made, writes where each of its
 * spots is on the screen, the box round its tile.
 */
void FirstPersonView::arenaLog()
{
	if (!_arena.toLog)
	{
		return;
	}
	_arena.toLog = false;
	FILE *out = fopen((std::string(getenv("OPENXCOM3D_ANIMATION_ARENA")) + ".tsv").c_str(), "a");
	if (!out)
	{
		return;
	}
	static const char *const partNames[] = { "floor", "west", "north", "object" };
	bool any = false;
	for (size_t spot = 0; spot < _arena.spots.size(); ++spot)
	{
		const Arena::Spot &laid = _arena.spots[spot];
		double low[2] = { 1e9, 1e9 }, high[2] = { -1e9, -1e9 };
		for (int corner = 0; corner < 8; ++corner)
		{
			const double world[3] = { (laid.at.x + (corner & 1)) * (double)Position::TileXY, (laid.at.y + ((corner >> 1) & 1)) * (double)Position::TileXY,
				(laid.at.z + ((corner >> 2) & 1)) * (double)Position::TileZ };
			double screen[2], depth;
			if (!projectToScreen(world, screen[0], screen[1], depth)) continue;
			for (int axis = 0; axis < 2; ++axis)
			{
				low[axis] = std::min(low[axis], screen[axis]);
				high[axis] = std::max(high[axis], screen[axis]);
			}
		}
		any = any || laid.part;
		fprintf(out, "%d\t%d\t%s\t%d\t%s\t%d\t%d\t%d\t%d\n", _arena.batch, (int)spot, laid.part ? laid.part->getDataset()->getName().c_str() : (int)spot == ArenaEmptySpot ? "-" : "x", laid.record,
			laid.part ? partNames[laid.part->getObjectType()] : "-", (int)std::floor(low[0]), (int)std::floor(low[1]), (int)std::ceil(high[0]), (int)std::ceil(high[1]));
	}
	if (!any)
	{
		fprintf(out, "done\n");
	}
	fclose(out);
}

/**
 * A developer's arena as a save to walk through (see arenaStep; the owner: "Make me also an arena save i can revisit
 * with my own eyes"): the whole map cleared down to one floor on the ground, in daylight and all seen; the battle's
 * units stood on the ground, the enemy's without time units (no shots at who walks by); and a page of the animated
 * parts laid on every other tile each way, in the order of the arena's list, row by row from the rows nearest the
 * player's soldier, a page holding as many as the map has such tiles free. The parts' sets join the battle's, so the save holds them. Written as arena_<page>.sav in the
 * user's folder, with <path>.list.tsv beside the arena's files: tile x, tile y, set, record, part, a line a part.
 * @param path The arena's path.
 * @param page Which page of the parts, from 1.
 */
void FirstPersonView::arenaSave(const char *path, int page)
{
	Arena &arena = _arena;
	const int sizeX = _save->getMapSizeX(), sizeY = _save->getMapSizeY();
	for (int index = 0; index < _save->getMapSizeXYZ(); ++index)
	{
		Tile *tile = _save->getTile(index);
		const bool ground = tile->getPosition().z == 0;
		for (int part = 0; part < 4; ++part)
		{
			if (ground && part == O_FLOOR) tile->setMapData(arena.floor, arena.floorRecord, arena.floorSet, O_FLOOR);
			else tile->setMapData(nullptr, -1, -1, (TilePart)part);
		}
		tile->setSmoke(0);
		tile->setFire(0);
	}
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (unit->isOut()) continue;
		if (unit->getFaction() != FACTION_PLAYER) unit->clearTimeUnits();
		const Position at = unit->getPosition();
		bool placed = at.z == 0;
		for (int reach = 0; reach < 16 && !placed; ++reach)
			for (int dy = -reach; dy <= reach && !placed; ++dy)
				for (int dx = -reach; dx <= reach && !placed; ++dx) placed = _save->setUnitPosition(unit, Position(at.x + dx, at.y + dy, 0));
	}
	std::vector<Position> spots;
	for (int y = 2; y < sizeY - 2; y += 2)
		for (int x = 2; x < sizeX - 2; x += 2)
			if (!_save->getTile(Position(x, y, 0))->getUnit()) spots.emplace_back(x, y, 0);
	// (The rows nearest the player's soldier first, each from the west: a page that doesn't fill the map stands round them.)
	const BattleUnit *soldier = _save->getSelectedUnit();
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (!soldier && !unit->isOut() && unit->getFaction() == FACTION_PLAYER) soldier = unit;
	}
	const int soldierRow = soldier ? soldier->getPosition().y : sizeY / 2;
	std::stable_sort(spots.begin(), spots.end(), [&](const Position &a, const Position &b) { return std::abs(a.y - soldierRow) < std::abs(b.y - soldierRow); });
	const size_t first = (size_t)(page - 1) * spots.size();
	std::vector<MapDataSet*> *sets = _save->getMapDataSets();
	static const char *const partNames[] = { "floor", "west", "north", "object" };
	FILE *list = fopen((std::string(path) + ".list.tsv").c_str(), "w");
	size_t laid = 0;
	for (; laid < spots.size() && first + laid < arena.parts.size(); ++laid)
	{
		const std::pair<MapData*, int> &entry = arena.parts[first + laid];
		MapDataSet *set = entry.first->getDataset();
		const size_t setIndex = std::find(sets->begin(), sets->end(), set) - sets->begin();
		if (setIndex == sets->size()) sets->push_back(set);
		_save->getTile(spots[laid])->setMapData(entry.first, entry.second, (int)setIndex, entry.first->getObjectType());
		artOverlay(entry.first);
		if (list) fprintf(list, "%d\t%d\t%s\t%d\t%s\n", spots[laid].x, spots[laid].y, set->getName().c_str(), entry.second, partNames[entry.first->getObjectType()]);
	}
	if (list) fclose(list);
	_save->revealMap();
	_save->setGlobalShade(0);
	_save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
	_wallsLastFrame[0].clear();
	findUfos();
	gpuForgetModels();
	findLifts();
	_overlaySpotsAge = 0;
	const std::string name = "arena_" + std::to_string(page) + ".sav";
	SavedGame *game = _game->getSavedGame();
	const std::string was = game->getName();
	game->setName("Animated parts, page " + std::to_string(page));
	game->save(name, _game->getMod());
	game->setName(was);
	Log(LOG_INFO) << "OpenXcom3D: the arena's save " << name << " is written: parts " << first + 1 << " to " << first + laid << " of " << arena.parts.size()
		<< ", " << spots.size() << " a page";
}
}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
