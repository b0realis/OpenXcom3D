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
 * FirstPersonViewEffects.cpp: particles in the world.
 *
 * Sparks, smoke and fire from explosions and burning tiles and units; the weather (rain, snow,
 * blowing sand, fireflies, dust motes); bubbles and marine snow under the sea; energy around UFO
 * power sources and blinking consoles; and the glow (bloom) around bright things. And what the
 * ambient sounds hear round the eye: the weather, the open sky, the fires (ambientScene).
 */
#include "FirstPersonView.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <set>
#include <string>
#include <SDL.h>
#include "FirstPersonAmbience.h"
#include "FirstPersonApi.h"
#include "../Engine/Script.h"
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Engine/Surface.h"
#include "FirstPersonVoxelUnits.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Battlescape/Explosion.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/Position.h"
#include "FirstPersonParticles.h"
#include "FirstPersonViewShared.h"

namespace OpenXcom
{

/**
 * Tells whether there is open sky above a point: no floor and no object on any level above
 * the one the point is on. Rain, snow, blowing sand and fireflies only appear under open sky,
 * so nothing falls indoors or under a roof. A point outside the map always counts as under
 * open sky (the ground outside the map runs on to the horizon with nothing over it), except on a
 * map underground all the way up, where nothing is.
 * @param x, y, z The point, in voxels.
 * @return True if nothing on the map covers the point.
 */
bool FirstPersonView::openSky(float x, float y, float z) const
{
	// The map's size in tiles, and the column of tiles the point is in (a tile is 16 voxels
	// across).
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	const int tileX = (int)std::floor(x / 16), tileY = (int)std::floor(y / 16);
	// A map underground all the way up has rock over all of it (see chooseGround).
	if (_enclosed)
	{
		return false;
	}
	if (tileX < 0 || tileY < 0 || tileX >= mapSizeX || tileY >= mapSizeY)
	{
		return true;
	}
	// A cabin on the last level shares its rendered roof with the rain and ambient sound.
	if (coveredAtTop(tileX, tileY)) return false;
	// Look at every level above the point's own (a level is 24 voxels high): a floor or an
	// object up there is a roof over the point.
	for (int tileZ = std::max(0, (int)std::floor(z / 24) + 1); tileZ < mapSizeZ; ++tileZ)
	{
		const TileView &tileView = _tileViews[(tileZ * mapSizeY + tileY) * mapSizeX + tileX];
		if (tileView.part[O_FLOOR] || tileView.part[O_OBJECT])
		{
			return false;
		}
	}
	return true;
}

/**
 * Under the sea: tells whether a point is in open water, where bubbles and marine snow may
 * float. It is not when the point is inside something solid, or when there is a floor on the
 * level right above it (the point is inside the sub or a building). Ruins towering further up
 * don't matter. A point outside the map counts as open water.
 * @param x, y, z The point, in voxels.
 * @return True if the point is in open water.
 */
bool FirstPersonView::inWater(float x, float y, float z) const
{
	// The map's size in tiles, and the tile the point is in (16 voxels across, 24 high).
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	const int tileX = (int)std::floor(x / 16), tileY = (int)std::floor(y / 16), tileZ = (int)std::floor(z / 24);
	if (tileX < 0 || tileY < 0 || tileX >= mapSizeX || tileY >= mapSizeY || tileZ < 0 || tileZ >= mapSizeZ)
	{
		return true;
	}
	// Inside something solid: the voxel at the point (counted within the tile) is filled in one
	// of the tile's four parts (floor, west wall, north wall, object).
	const TileView &tileView = _tileViews[(tileZ * mapSizeY + tileY) * mapSizeX + tileX];
	const int voxelX = std::clamp((int)x - tileX * 16, 0, 15), voxelY = std::clamp((int)y - tileY * 16, 0, 15),
		voxelZ = std::clamp((int)z - tileZ * 24, 0, 23);
	for (const VoxelModel *model : tileView.part)
	{
		if (model && model->color[voxelZ][voxelY][voxelX]) return false;
	}
	// A floor on the level right above is a roof: the point is indoors.
	if (tileZ + 1 < mapSizeZ && _tileViews[((tileZ + 1) * mapSizeY + tileY) * mapSizeX + tileX].part[O_FLOOR])
	{
		return false;
	}
	return true;
}

/**
 * What the soldier hears round them, for the ambient sounds (see FirstPersonAmbience), once the
 * view has drawn the battle (its sky and its tiles looked up; until then the scene isn't ready):
 * - the battle's weather, as the sky has it (see chooseSky), and whether the battle's terrain
 *   plays an ambient loop of its own (TFTD's sea and coasts, a big mod's town);
 * - how much the eye is out under the sky: all of it under the open sky (see openSky); under a
 *   roof, how much of the open sky round it is heard: sixteen ways out from the eye along its
 *   level, each going on (6 tiles at most) until it comes out under the sky, through the walls
 *   it crosses (one that stops sight lets nothing through; a window, a fence or an open door
 *   half), counting less the further the opening, and half again (by an opening the rain is
 *   heard almost as in the open). So a porch or a shelter open on its sides is out in the open,
 *   the front of a room open on one side half, a room with its door open a little, a cellar
 *   not at all;
 * - the fires: every burning tile the squad has seen within 9 tiles and a level of the eye, and
 *   every burning unit in sight but our own soldier. Each is 0.7 a tile away and falls as
 *   1/distance^0.9, gone past 9 tiles; together they add up by their power, are heard from the
 *   way of their power-weighted middle (and lie to one side as much as that leans), and what is
 *   between the eye and the loudest one is traced as the ways out are (on another level, half
 *   of that comes through).
 * @param scene Filled in (left as it is, not ready, before the view's first frame).
 */
void FirstPersonView::ambientScene(AmbientScene &scene) const
{
	if (!_skyChosen || !_save || (int)_tileViews.size() != _save->getMapSizeXYZ())
	{
		return;
	}
	scene.ready = true;
	scene.weather = _weather;
	scene.terrainAmbience = _save->getAmbientSound() != Mod::NO_SOUND;
	// The eye (in voxels: a tile is 16 across, a level 24 high) and its tile.
	const float eyeX = (float)_eye[0], eyeY = (float)_eye[1], eyeZ = (float)_eye[2];
	const int eyeTileX = (int)std::floor(eyeX / 16), eyeTileY = (int)std::floor(eyeY / 16), eyeTileZ = (int)std::floor(eyeZ / 24);
	// How much sound gets from a tile into the next one on a level along x or along y: all of
	// it through nothing (or off the map), half through a wall that doesn't stop sight (a
	// window, a fence, an open door), none through one that does; and into a tile filled by a
	// big wall (a diagonal wall, a block) as through a wall.
	auto crossing = [&](int x, int y, int toX, int toY, int z) {
		float through = 1.0f;
		const TilePart part = toX != x ? O_WESTWALL : O_NORTHWALL;
		if (Tile *wallTile = _save->getTile(Position(std::max(x, toX), std::max(y, toY), z)))
		{
			const MapData *wall = wallTile->getMapData(part);
			if (wall && !wallTile->isUfoDoorOpen(part)) through = wall->getBlock(DT_NONE) >= 255 ? 0.0f : 0.5f;
		}
		if (Tile *next = _save->getTile(Position(toX, toY, z)))
		{
			const MapData *object = next->getMapData(O_OBJECT);
			if (object && object->getBigWall() != 0) through *= object->getBlock(DT_NONE) >= 255 ? 0.0f : 0.5f;
		}
		return through;
	};
	// Walks from the eye a way across the tiles of its level (fromX, fromY in tiles, the
	// direction a unit vector), a quarter tile at a time, up to reach tiles; at each new tile
	// what still comes through is handed to arrived(tileX, tileY, distance, through), which says
	// whether to stop there. A step over a corner goes through the better of the two tiles
	// beside it first (which may be out under the sky itself).
	auto walk = [&](float fromX, float fromY, float dirX, float dirY, float reach, auto arrived) {
		int tileX = (int)std::floor(fromX), tileY = (int)std::floor(fromY);
		float through = 1.0f;
		for (float distance = 0.25f; distance <= reach; distance += 0.25f)
		{
			const int nextX = (int)std::floor(fromX + dirX * distance), nextY = (int)std::floor(fromY + dirY * distance);
			if (nextX == tileX && nextY == tileY) continue;
			if (nextX != tileX && nextY != tileY)
			{
				const float viaX = crossing(tileX, tileY, nextX, tileY, eyeTileZ), viaY = crossing(tileX, tileY, tileX, nextY, eyeTileZ);
				const bool alongX = viaX * crossing(nextX, tileY, nextX, nextY, eyeTileZ) >= viaY * crossing(tileX, nextY, nextX, nextY, eyeTileZ);
				through *= alongX ? viaX : viaY;
				if (alongX) tileX = nextX; else tileY = nextY;
				if (through < 0.05f || arrived(tileX, tileY, distance, through)) return through;
			}
			through *= crossing(tileX, tileY, nextX, nextY, eyeTileZ);
			tileX = nextX;
			tileY = nextY;
			if (through < 0.05f || arrived(tileX, tileY, distance, through)) return through;
		}
		return through;
	};
	// The open sky round the eye.
	if (openSky(eyeX, eyeY, eyeZ))
	{
		scene.openSky = 1.0f;
	}
	else
	{
		const int Ways = 16;
		float heard = 0.0f;
		for (int way = 0; way < Ways; ++way)
		{
			const float angle = 2.0f * (float)Pi * way / Ways;
			walk(eyeX / 16, eyeY / 16, std::cos(angle), std::sin(angle), 6.0f, [&](int tileX, int tileY, float distance, float through) {
				if (!openSky(tileX * 16 + 8.0f, tileY * 16 + 8.0f, eyeZ)) return false;
				heard += through * std::clamp(1.15f - 0.15f * distance, 0.3f, 1.0f); // (all of it within a tile, 0.4 at five)
				return true;
			});
		}
		// (Under a roof by an opening the rain is heard almost as in the open: half again.)
		scene.openSky = std::min(1.0f, 1.5f * heard / Ways);
	}
	// The fires.
	float power = 0.0f, towardsX = 0.0f, towardsY = 0.0f, loudest = 0.0f;
	Position loudestAt;
	scene.fireDistance = 99.0f;
	auto hear = [&](const Position &where) {
		const float dx = (where.x * 16 + 8.0f - eyeX) / 16, dy = (where.y * 16 + 8.0f - eyeY) / 16;
		const float dz = (where.z * 24 + 8.0f - eyeZ) / 16; // (a level is a tile and a half up)
		const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (distance >= 9.0f) return;
		const float gain = 0.7f / std::pow(std::max(distance, 1.0f), 0.9f) * std::clamp((9.0f - distance) / 2.0f, 0.0f, 1.0f);
		const float length = std::max(distance, 0.3f);
		power += gain * gain;
		towardsX += gain * gain * dx / length;
		towardsY += gain * gain * dy / length;
		scene.fireDistance = std::min(scene.fireDistance, distance);
		if (gain > loudest)
		{
			loudest = gain;
			loudestAt = where;
		}
	};
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	for (int z = std::max(0, eyeTileZ - 1); z <= std::min(mapSizeZ - 1, eyeTileZ + 1); ++z)
	{
		for (int y = std::max(0, eyeTileY - 9); y <= std::min(mapSizeY - 1, eyeTileY + 9); ++y)
		{
			for (int x = std::max(0, eyeTileX - 9); x <= std::min(mapSizeX - 1, eyeTileX + 9); ++x)
			{
				const int index = (z * mapSizeY + y) * mapSizeX + x;
				Tile *tile = _save->getTile(index);
				if (_tileViews[index].discovered && shownFire(index, tile) > 0) hear(tile->getPosition());
			}
		}
	}
	for (const BattleUnit *unit : *_save->getUnits())
	{
		if (unit->getFire() > 0 && !unit->isOut() && unit != _cameraUnit && (unit->getVisible() || _save->getDebugMode())) hear(unit->getPosition());
	}
	scene.fireLoudness = std::sqrt(power);
	if (power > 0.0f)
	{
		const float lean = std::sqrt(towardsX * towardsX + towardsY * towardsY);
		scene.fireFocus = std::min(1.0f, lean / power);
		if (lean > 0.0f)
		{
			// The way, as soundAngle measures it: clockwise from where the camera faces.
			const double angle = (std::atan2(towardsY, towardsX) - _yaw) * 180.0 / Pi;
			scene.fireAngle = (float)std::fmod(angle + 720.0, 360.0);
		}
		// What is between the eye and the loudest fire.
		const float toX = loudestAt.x + 0.5f - eyeX / 16, toY = loudestAt.y + 0.5f - eyeY / 16, flat = std::sqrt(toX * toX + toY * toY);
		scene.fireThroughWalls = flat < 0.25f ? 1.0f : walk(eyeX / 16, eyeY / 16, toX / flat, toY / flat, flat, [&](int tileX, int tileY, float, float) {
			return tileX == loudestAt.x && tileY == loudestAt.y;
		});
		if (loudestAt.z != eyeTileZ) scene.fireThroughWalls *= 0.5f;
	}
}

/**
 * Finds the colour of the terrain at a point, or right next to it, so the chunks thrown from
 * a hit or a destroyed tile part look like what was hit. The voxel at the point is looked at
 * first, then the cube of voxels one step around it.
 * @param pos The point, in voxels.
 * @return The palette colour of the first solid voxel found, or the smoke colour (a neutral
 * grey) if there is none.
 */
Uint8 FirstPersonView::debrisColorAt(const float pos[3]) const
{
	const int mapSizeX = _save->getMapSizeX(), mapSizeY = _save->getMapSizeY(), mapSizeZ = _save->getMapSizeZ();
	// Search outwards: the voxel itself (reach 0), then the 3x3x3 voxels around it (reach 1).
	for (int reach = 0; reach <= 1; ++reach)
	{
		// dx, dy, dz: the offset from the point, in voxels.
		for (int dz = -reach; dz <= reach; ++dz)
		for (int dy = -reach; dy <= reach; ++dy)
		for (int dx = -reach; dx <= reach; ++dx)
		{
			// The voxel to look at and the tile it is in; skip it if it is off the map.
			const int voxelX = (int)pos[0] + dx, voxelY = (int)pos[1] + dy, voxelZ = (int)pos[2] + dz;
			const int tileX = voxelX / 16, tileY = voxelY / 16, tileZ = voxelZ / 24;
			if (voxelX < 0 || voxelY < 0 || voxelZ < 0 || tileX >= mapSizeX || tileY >= mapSizeY || tileZ >= mapSizeZ)
			{
				continue;
			}
			// The first of the tile's parts (floor, west wall, north wall, object) with a solid
			// voxel there gives the colour.
			const TileView &tileView = _tileViews[(tileZ * mapSizeY + tileY) * mapSizeX + tileX];
			for (int part = 0; part < 4; ++part)
			{
				if (tileView.part[part])
				{
					const Uint8 color = tileView.part[part]->color[voxelZ % 24][voxelY % 16][voxelX % 16];
					if (color) return color;
				}
			}
		}
	}
	return _colors.smoke;
}

/**
 * Spawns the particles for what happens in the battle this frame: the shot in flight (a muzzle
 * flash and smoke when it leaves, its trail as it flies, and where it lands sparks, debris in
 * the colour of what was hit and a mark; see followShots), the flash, embers and smoke of new
 * explosions, flames from burning tiles, drifting smoke from smoky ones, and flames licking
 * over burning units.
 * @param elapsedSeconds Seconds since the last frame (fire and smoke spawn at rates per second).
 */
void FirstPersonView::spawnBattleEffects(float elapsedSeconds)
{
	followShots();
	spawnExplosionEffects();
	spawnTileFireAndSmoke(elapsedSeconds);
	spawnBurningUnitFlames(elapsedSeconds);
	spawnBodyEffects(elapsedSeconds);
}

/**
 * Setting "Obliteration": a sprite of a blast the game put on the map is shown moved (see FirstPersonMode::blastPlaced): where
 * its particles spring from, its light and its picture (see shownAt). Kept while it is on the map (see spawnExplosionEffects).
 * @param explosion The sprite.
 * @param by How far it is moved, voxels.
 */
void FirstPersonView::shiftExplosion(const Explosion *explosion, const Position &by)
{
	if (explosion) _explosionShifts[explosion] = { explosion->getPosition(), by };
}

/**
 * Where the view shows a blast's sprite: where the game has it, or moved by shiftExplosion (only while the game still has it
 * where it was when moved: a sprite made later in the same place in memory is another's).
 * @param explosion The sprite.
 * @return Its place, voxels.
 */
Position FirstPersonView::shownAt(const Explosion *explosion) const
{
	const Position at = explosion->getPosition();
	if (_explosionShifts.empty()) return at;
	const auto shift = _explosionShifts.find(explosion);
	return shift != _explosionShifts.end() && shift->second.at == at ? at + shift->second.by : at;
}

/**
 * Reacts to the explosions that appeared on the map since the last frame (each one only
 * once), and to the fireballs of a chain of explosions settled at once that started since
 * (setting "Instant chain explosions": each sprite as a blown-up tile's, see
 * FirstPersonChains.cpp): see spawnBlastEffects.
 */
void FirstPersonView::spawnExplosionEffects()
{
	// The explosions on the map this frame; next frame, these count as already seen.
	std::set<const Explosion*> currentExplosions;
	if (_map)
	{
		for (const Explosion *explosion : *_map->getExplosions())
		{
			currentExplosions.insert(explosion);
			if (_seenExplosions.count(explosion))
			{
				continue;
			}
			const Position position = shownAt(explosion);
			const float centre[3] = { (float)position.x, (float)position.y, (float)position.z };
			spawnBlastEffects(centre, explosion->isBig(), explosion->isMiss());
		}
	}
	_seenExplosions.swap(currentExplosions);
	// (the moved sprites' notes go with them; see shiftExplosion)
	for (auto shift = _explosionShifts.begin(); shift != _explosionShifts.end(); )
	{
		shift = _seenExplosions.count(shift->first) ? std::next(shift) : _explosionShifts.erase(shift);
	}
	// A chain's fireball sprites come in the order they start: those after the last one seen are new.
	for (const FirstPerson::ChainFireball &fireball : _chainFireballs)
	{
		if (fireball.serial > _chainFireballsSeen)
		{
			const float centre[3] = { (float)fireball.position.x, (float)fireball.position.y, (float)fireball.position.z };
			spawnBlastEffects(centre, true, false);
			_chainFireballsSeen = fireball.serial;
		}
	}
}

/**
 * What one new explosion sprite throws out. The camera shakes if it is close. A big one (a
 * grenade, a rocket, a blown-up tile) blackens the ground around it and throws out a flash,
 * embers and (with Modern smoke) puffs of smoke; a small one (a bullet's hit, a blow) throws a few
 * sparks, but not a blow or psi attack that missed (a player, GitHub issue #60: "MELEE swing should
 * only emit spark particles on successful hit"; Explosion::isMiss), whose animation still plays as
 * on the map.
 *
 * The particles are thrown with FirstPersonParticles::burst, whose arguments are, in order:
 * where, how many, kind, group, the colours and how many of them, the slowest and fastest
 * speed (voxels per second), the upward bias of the directions, gravity (voxels per second
 * squared, negative rises), drag (share of the speed lost per second), the shortest and
 * longest life (seconds), and the size (pixels at one tile's distance).
 * @param centre Where it is, in voxels.
 * @param big A big one (a blast)?
 * @param miss The animation of a blow or psi attack that missed?
 */
void FirstPersonView::spawnBlastEffects(const float centre[3], bool big, bool miss)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// How close to the eye: 1 at the eye, falling to 0 at 260 voxels (about 16 tiles) for a big
	// one, 90 voxels for a small one; within that reach the camera shakes, harder the closer it is.
	const float dx = centre[0] - (float)_eye[0], dy = centre[1] - (float)_eye[1], dz = centre[2] - (float)_eye[2]; // from the eye
	const float closeness = 1.0f - std::sqrt(dx * dx + dy * dy + dz * dz) / (big ? 260.0f : 90.0f);
	if (closeness > 0.0f)
	{
		addShake(closeness * (big ? 3.0f : 1.0f));
	}
	if (big)
	{
		// The ground around it is blackened: a scorch of 14 voxels' radius on top of its
		// level's floor, if it went off near the floor (up to 60 scorches are kept).
		const float floorZ = std::floor(centre[2] / 24.0f) * 24.0f + GroundTop;
		if (centre[2] - floorZ < 18.0f && _scorches.size() < 60)
		{
			_scorches.push_back({ { centre[0], centre[1], floorZ }, 14.0f });
		}
		const Uint8 smokeColors[2] = { _colors.smoke, shadeColor(_colors.smoke, 3) };
		// The flash: a few big blobs in the two hottest fire colours, barely moving and
		// gone within a fifth of a second (not with the setting "Muzzle flashes" off).
		if (Options::fpsMuzzleFlash)
		{
			_particles.burst(centre, 18, P::GLOW, P::EFFECT, _colors.fire, 2, 10, 40, 0, 0, 3, 0.08f, 0.2f, 6);
		}
		// Embers in all four fire colours, flung out fast (mostly upwards), falling back
		// and glowing for a second or so.
		_particles.burst(centre, 60, P::GLOW, P::EFFECT, _colors.fire, 4, 40, 140, 0.5f, 150, 0.6f, 0.6f, 1.5f, 2);
		// Big puffs of smoke in two greys, rising slowly and hanging for a few seconds: with
		// the setting "Smoke" on Modern only (Original shows the game's own smoke that the
		// explosion leaves on the tiles, and nothing of ours, as for burning tiles).
		if (FirstPerson::smokeMode() == 2)
		{
			_particles.burst(centre, 26, P::LIT, P::EFFECT, smokeColors, 2, 6, 24, 0.7f, -12, 0.8f, 2.0f, 3.5f, 5);
		}
	}
	else if (!miss)
	{
		// A small explosion (a hit): a few sparks, falling and gone within half a second.
		const Uint8 sparkColors[2] = { _colors.spark, _colors.fire[1] };
		_particles.burst(centre, 8, P::GLOW, P::EFFECT, sparkColors, 2, 20, 60, 0.3f, 120, 1.0f, 0.15f, 0.4f, 2);
	}
}

/// A fire's flames are full within FlamesNear voxels of the eye, across the map (20 tiles); further off, as far as the
/// view reaches, there are fewer of them, FlamesNear over the distance and FlamesFarLeast at least, each a size
/// bigger: a fire far away still burns, for a fraction of the particles. They stopped at 20 tiles, and a fire seen
/// from further "appear[ed] to be extinguished" (a player, GitHub issue #212: "pretty fire effect turns off with over
/// 22 tiles in distance. I wouldn't mind if a lower fidelity option was used").
const float FlamesNear = 320.0f, FlamesFarLeast = 0.3f;

/**
 * Burning tiles send up flames, and near the camera, with the setting "Smoke" on Modern, smoky
 * ones a few wisps of their smoke (a burning tile smokes too; on Original, none). Only tiles
 * that have been discovered take part: the flames as far as the view reaches (fewer far off, see
 * FlamesNear), the wisps within 320 voxels (20 tiles) of the eye, across the map.
 * @param elapsedSeconds Seconds since the last frame: flames and smoke rise at rates per second.
 */
void FirstPersonView::spawnTileFireAndSmoke(float elapsedSeconds)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	const int tileCount = _save->getMapSizeXYZ();
	for (int tileIndex : _fireAndSmokeTiles) // (the tiles seen that burn or smoke, see snapshotTiles)
	{
		if (tileIndex >= tileCount) continue;
		Tile *tile = _save->getTile(tileIndex);
		if ((!shownFire(tileIndex, tile) && !tile->getSmoke()) || !_tileViews[tileIndex].discovered)
		{
			continue;
		}
		// The middle of the tile, in voxels, a little above its floor (raised by the terrain
		// level); skip tiles too far from the eye.
		const Position tilePosition = tile->getPosition();
		const float centreX = tilePosition.x * 16 + 8.0f, centreY = tilePosition.y * 16 + 8.0f;
		const float groundZ = tilePosition.z * 24 - tile->getTerrainLevel() + 2.0f;
		const float far = std::max(std::abs(centreX - (float)_eye[0]), std::abs(centreY - (float)_eye[1]));
		if ((far > std::max(_maxDistance, FlamesNear) && !isoNoDistanceCull()) || !isoLevelShown(tilePosition.z * 24.0 + 1.0))
		{
			continue;
		}
		const bool near = far <= FlamesNear;
		const float thin = near ? 1.0f : std::max(FlamesFarLeast, FlamesNear / far);
		// Fire: about ten flames a second, rising fast from somewhere on the tile and glowing
		// for a second or so in the fire colours (a chain of explosions' fire once its ripple has
		// passed over the tile: see shownFire).
		if (shownFire(tileIndex, tile) && _particles.random() < 10.0f * thin * elapsedSeconds)
		{
			P::Particle flame;
			flame.pos[0] = centreX + _particles.random(-6, 6);
			flame.pos[1] = centreY + _particles.random(-6, 6);
			flame.pos[2] = groundZ + _particles.random(0, 10);
			flame.vel[0] = _particles.random(-4, 4); flame.vel[1] = _particles.random(-4, 4); flame.vel[2] = _particles.random(14, 34);
			flame.age = 0; flame.life = _particles.random(0.7f, 1.6f); flame.gravity = -10; flame.drag = 0.8f;
			flame.color = _colors.fire[(int)_particles.random(0, 4)]; flame.size = near ? 2 : 3; flame.kind = P::GLOW; flame.group = P::EFFECT;
			_particles.add(flame);
		}
		// Modern smoke (setting "Smoke"): now and then a wisp of the smoke rises off a smoky tile, a
		// few more the thicker it is (about one every three seconds off fresh smoke, more off a
		// fire), drifting slowly up and east as it spreads and thins out (see drawSeeThroughSmoke).
		// Original: the original games' own smoke only, no wisps.
		if (near && FirstPerson::smokeMode() == 2 && tile->getSmoke()
			&& _particles.random() < (tile->getFire() ? 0.5f : 0.08f + tile->getSmoke() * 0.016f) * elapsedSeconds)
		{
			P::Particle wisp;
			wisp.pos[0] = centreX + _particles.random(-5, 5);
			wisp.pos[1] = centreY + _particles.random(-5, 5);
			wisp.pos[2] = groundZ + _particles.random(8, 16);
			wisp.vel[0] = _particles.random(0.5f, 2.0f); wisp.vel[1] = _particles.random(-1, 1); wisp.vel[2] = _particles.random(2.5f, 4.5f);
			wisp.age = 0; wisp.life = _particles.random(4.0f, 6.0f); wisp.gravity = 0; wisp.drag = 0.05f;
			wisp.color = 0; wisp.size = (Uint8)_particles.random(0, 4); wisp.kind = P::WISP; wisp.group = P::EFFECT; // size: which of the smoke's four frames
			_particles.add(wisp);
		}
	}
}

/**
 * Burning units in sight (all of them in debug mode), but not our own soldier nor anyone
 * down: flames lick up all over them, more on a big unit, and smoke rises off the top. As far
 * as the view reaches: more than 320 voxels (20 tiles) from the eye, across the map, with fewer
 * flames, each bigger, and neither sparks nor smoke (see FlamesNear).
 * @param elapsedSeconds Seconds since the last frame: flames and smoke rise at rates per second.
 */
void FirstPersonView::spawnBurningUnitFlames(float elapsedSeconds)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	const Uint32 now = SDL_GetTicks();
	for (const BattleUnit *unit : *_save->getUnits())
	{
		if (unit->getFire() <= 0 || unit->isOut() || unit == _cameraUnit || (!unit->getVisible() && !_save->getDebugMode()) || isObliterated(unit))
		{
			continue;
		}
		// Where the unit's feet are, in voxels: where it is drawn if it was drawn in the last
		// quarter second (it glides between the game's steps), else the middle of its tiles
		// on top of the floor. A 2x2 unit is two tiles across.
		const int unitSize = unit->getArmor()->getSize();
		float feet[3];
		auto glide = _unitGlides.find(unit);
		if (glide != _unitGlides.end() && now - glide->second.seen < 250)
		{
			for (int axis = 0; axis < 3; ++axis) feet[axis] = (float)glide->second.pos[axis];
		}
		else
		{
			const Position tilePosition = unit->getPosition();
			const Tile *tile = _save->getTile(tilePosition);
			feet[0] = tilePosition.x * 16 + 8.0f * unitSize;
			feet[1] = tilePosition.y * 16 + 8.0f * unitSize;
			feet[2] = tilePosition.z * 24 - (tile ? tile->getTerrainLevel() : 0);
		}
		const float far = std::max(std::abs(feet[0] - (float)_eye[0]), std::abs(feet[1] - (float)_eye[1]));
		if ((far > std::max(_maxDistance, FlamesNear) && !isoNoDistanceCull()) || !isoLevelShown(feet[2] + 1.0))
		{
			continue;
		}
		const bool near = far <= FlamesNear;
		const float thin = near ? 1.0f : std::max(FlamesFarLeast, FlamesNear / far);
		// A unit drawn as its voxel body (setting "Voxel units") burns all over that body, and hard: the owner, "burning
		// of the unit and other effects should be dramatic". Flames start on the body's own voxels (at its facing and
		// size), nearly twice as many, each a tongue of flame, longer lived and rising higher; sparks fly up and fall; the smoke is thick.
		const VoxelUnitModel *body = Options::fpsVoxelUnits && _voxelUnits ? _voxelUnits->lastBody(unit) : nullptr;
		if (body && (body->part.empty() || body->addedFrom == 0)) body = nullptr;
		const float height = (float)(unit->getHeight() + unit->getFloatHeight()); // in voxels, off the ground
		auto onBody = [&](float place[3]) {
			auto well = _facingsWell.find(unit);
			const double angle = (well != _facingsWell.end() ? well->second : unit->getDirection()) * M_PI / 4.0, cosine = std::cos(angle), sine = std::sin(angle);
			const double measure = body->unit * std::clamp(Options::fpsUnitSize, 80, 100) / 100.0;
			size_t k = 0;
			for (int tries = 0; tries < 4; ++tries)
			{
				k = std::min(body->addedFrom - 1, (size_t)(_particles.random() * body->addedFrom));
				if (body->part[k] != VoxelUnitModel::Item) break;
			}
			place[0] = feet[0] + (float)((body->right[k] * cosine + body->ahead[k] * sine) * measure);
			place[1] = feet[1] + (float)((body->right[k] * sine - body->ahead[k] * cosine) * measure);
			place[2] = feet[2] + (float)(body->up[k] * measure);
		};
		// Flames: 45 a second per tile of the unit's size (the fraction carried by chance; 80 on a voxel body), from
		// anywhere on its body up to nine tenths of its height, rising fast and short-lived.
		const int flameCount = (int)(elapsedSeconds * (body ? 80.0f : 45.0f) * unitSize * thin + _particles.random());
		for (int k = 0; k < flameCount; ++k)
		{
			P::Particle flame;
			if (body)
			{
				onBody(flame.pos);
			}
			else
			{
				flame.pos[0] = feet[0] + _particles.random(-4, 4) * unitSize; flame.pos[1] = feet[1] + _particles.random(-4, 4) * unitSize;
				flame.pos[2] = feet[2] + height * _particles.random(0.05f, 0.9f);
			}
			flame.vel[0] = _particles.random(-4, 4); flame.vel[1] = _particles.random(-4, 4); flame.vel[2] = body ? _particles.random(22, 48) : _particles.random(16, 36);
			flame.age = 0; flame.life = body ? _particles.random(0.45f, 1.1f) : _particles.random(0.35f, 0.8f); flame.gravity = -12; flame.drag = 0.8f;
			flame.color = _colors.fire[(int)_particles.random(0, 3.99f)]; flame.size = (Uint8)((body ? (Uint8)_particles.random(2, 5.99f) : 3) + (near ? 0 : 1)); flame.kind = body ? P::FLAME : P::GLOW; flame.group = P::EFFECT;
			_particles.add(flame);
		}
		// (sparks off a voxel body: about 30 a second, flung up and out, falling back)
		const int sparkCount = body && near ? (int)(elapsedSeconds * 60.0f * unitSize + _particles.random()) : 0;
		for (int k = 0; k < sparkCount; ++k)
		{
			P::Particle spark;
			onBody(spark.pos);
			spark.vel[0] = _particles.random(-14, 14); spark.vel[1] = _particles.random(-14, 14); spark.vel[2] = _particles.random(30, 70);
			spark.age = 0; spark.life = _particles.random(0.6f, 1.4f); spark.gravity = 60; spark.drag = 0.3f;
			spark.color = _colors.fire[(int)_particles.random(0, 1.99f)]; spark.size = (Uint8)_particles.random(2, 4.99f); spark.kind = P::GLOW; spark.group = P::EFFECT;
			_particles.add(spark);
		}
		// Smoke: about five puffs a second off the top of the unit (fourteen, bigger, off a voxel body), rising and
		// drifting east (+x, the way the rain slants).
		if (near && _particles.random() < elapsedSeconds * (body ? 14.0f : 5.0f))
		{
			P::Particle puff;
			puff.pos[0] = feet[0] + _particles.random(-3, 3); puff.pos[1] = feet[1] + _particles.random(-3, 3);
			puff.pos[2] = feet[2] + height + 2.0f;
			puff.vel[0] = _particles.random(-3, 3) + 2; puff.vel[1] = _particles.random(-3, 3); puff.vel[2] = _particles.random(6, 12);
			puff.age = 0; puff.life = _particles.random(1.5f, body ? 3.5f : 2.5f); puff.gravity = -3; puff.drag = 0.4f;
			puff.color = shadeColor(_colors.smoke, (int)_particles.random(1, 4)); puff.size = body ? (Uint8)_particles.random(5, 8.99f) : 5; puff.kind = P::LIT; puff.group = P::EFFECT;
			_particles.add(puff);
		}
	}
}

/**
 * TWoTS acid. A short splatter on contact, then beads on the affected unit.
 * Bubbles rise in water. In air the same drops fall away from the armour.
 * The particle pool owns their lifetime, independently of the unit.
 */
void FirstPersonView::spawnCorrosion(const float origin[3], int count, bool impact)
{
	if (count <= 0 || !_particlesOn || !Options::fpsParticles) return;
	using P = FirstPersonParticles;
	const Uint8 green = _colors.firefly; // precomputed yellow-green in this mission palette
	const Uint8 drops[] = { green, shadeColor(green, 2), green };
	if (impact)
	{
		// A short spray followed by a few translucent fumes. Keep the cloud
		// local to contact. Ongoing corrosion emits only drops or bubbles.
		const bool wet = _colors.underwater;
		_particles.burst(origin, count / 2, P::STREAK, P::EFFECT, drops, 3, 46, 90, 0.45f,
			wet ? 85 : 145, wet ? 3.2f : 1.8f, 0.15f, 0.32f, 1);
		_particles.burst(origin, 5, P::WISP, P::EFFECT, drops, 3, 3, 10, 0.9f,
			wet ? -3 : -8, 1.2f, 0.5f, 0.9f, 2);
	}
	if (_colors.underwater)
	{
		const Uint8 foam[] = { green, shadeColor(green, 1), _colors.bubble };
		_particles.burst(origin, count, P::BUBBLE, P::EFFECT, foam, 3, 3, impact ? 17 : 6, 0.7f, -12, 1.1f, 0.5f, 1.1f, 3);
	}
	else
		_particles.burst(origin, count, P::LIT, P::EFFECT, drops, 3, 2, impact ? 22 : 6, 0.2f, 65, 1.0f, 0.3f, 0.6f, 2);
}

/**
 * Setting "Voxel units", what else the game draws over a unit's picture, as particles on its body: the bubbles of its
 * breath under the sea, rising from its head; and under a big unit that hovers, named so by the unit table (a hover
 * tank, a Cyberdisc: the glow and sparks its pictures have under the hull, which its body leaves out), a rain of bright
 * sparks down to the ground and the dust they raise. Units in sight, standing, within 20 tiles.
 * @param elapsedSeconds Seconds since the last frame.
 */
void FirstPersonView::spawnBodyEffects(float elapsedSeconds)
{
	typedef FirstPersonParticles P;
	// One tag lookup for the whole view. No unit pass for ordinary sprite games.
	using AcidTag = ScriptValues<BattleUnit>::Tag;
	const auto acidTag = _save->getMod()->getFirstPerson().twots()
		? _save->getMod()->getScriptGlobal()->getTag<AcidTag>("Tag.ACID_LEVEL") : AcidTag{};
	if (!Options::fpsVoxelUnits && !acidTag) return;
	// In 3DIso the projection eye is far outside the map. Measure from
	// the visible centre, as for ambient bubbles, and respect layer cuts.
	const double *centre = (_iso || _isoTurned) ? _isoMiddle : _eye;
	const Uint32 now = SDL_GetTicks();
	for (const BattleUnit *unit : *_save->getUnits())
	{
		if (unit->isOut() || unit == _cameraUnit || (!unit->getVisible() && !_save->getDebugMode()) || isObliterated(unit)) continue;
		const int unitSize = unit->getArmor()->getSize();
		// (Only the units the unit table names "hover: sparks", by their bodies: any big unit that flies had them, a
		// Xarquid and a Hallucinoid drifting in the sea, a mod's gate, a demon; a player, GitHub issue #245, "hover
		// particles off by default ... I can't be arsed to go through which should, and shouldn't have it".)
		const VoxelUnitModel *hoverBody = Options::fpsVoxelUnits && unitSize > 1 && unit->getMovementType() == MT_FLY && _voxelUnits ? _voxelUnits->lastBody(unit) : nullptr;
		const bool hovers = hoverBody && hoverBody->sparks;
		// (Breath as the map draws it (UnitSprite): under the sea only (a TFTD battle on land has its units breathe as well,
		// and showed bubbles from every aquanaut, alien and tank: a player, GitHub issue #260), an armour that has bubbles,
		// and no floor over the unit.)
		const bool breathes = Options::fpsVoxelUnits && unit->getBreathExhaleFrame() >= 0 && _save->getDepth() != 0 && unit->getArmor()->drawBubbles() && !unit->getFloorAbove();
		// Read the live level after resistance, decay and spray treatment.
		const int acid = acidTag ? unit->getScriptValues().get(acidTag) : 0;
		if (!hovers && !breathes && acid <= 0) continue;
		auto glide = _unitGlides.find(unit);
		if (glide == _unitGlides.end() || now - glide->second.seen >= 250) continue;
		float feet[3];
		for (int axis = 0; axis < 3; ++axis) feet[axis] = (float)glide->second.pos[axis];
		if (!isoLevelShown(feet[2] + 1.0) || std::abs(feet[0] - centre[0]) > 320 || std::abs(feet[1] - centre[1]) > 320) continue;
		if (acid > 0)
		{
			const int beads = (int)(elapsedSeconds * (6 + std::min(acid, 20)) + _particles.random());
			if (beads)
			{
				const float angle = _particles.random(0, 6.2831853f);
				const float radius = 5.0f * unitSize;
				const float pos[] = { feet[0] + radius * std::cos(angle), feet[1] + radius * std::sin(angle),
					feet[2] + unit->getFloatHeight() + unit->getHeight() * _particles.random(0.35f, 0.85f) };
				spawnCorrosion(pos, beads, false);
			}
		}
		if (breathes)
		{
			// (a burst of bubbles from the head with each breath out, 36 a second while it lasts, wobbling up)
			const int bubbles = (int)(elapsedSeconds * 36.0f + _particles.random());
			for (int k = 0; k < bubbles; ++k)
			{
				P::Particle bubble;
				bubble.pos[0] = feet[0] + _particles.random(-2, 2); bubble.pos[1] = feet[1] + _particles.random(-2, 2);
				bubble.pos[2] = feet[2] + (unit->getHeight() + unit->getFloatHeight()) * 0.9f;
				bubble.vel[0] = _particles.random(-3, 3); bubble.vel[1] = _particles.random(-3, 3); bubble.vel[2] = _particles.random(8, 16);
				bubble.age = 0; bubble.life = _particles.random(1.0f, 2.2f); bubble.gravity = -4; bubble.drag = 0.6f;
				bubble.color = _colors.bubble; bubble.size = (Uint8)_particles.random(2, 6.99f); bubble.kind = P::BUBBLE; bubble.group = P::EFFECT;
				_particles.add(bubble);
			}
		}
		if (hovers)
		{
			// (a hard rain of sparks under the hull, 450 a second: white-hot, yellow and pale blue, some thrown out sideways;
			// and the dust it blows outwards along the ground, 30 puffs a second. The owner: "dramatic".)
			const float hull = feet[2] + std::max(4.0f, (float)unit->getFloatHeight());
			const int sparks = (int)(elapsedSeconds * 450.0f + _particles.random());
			for (int k = 0; k < sparks; ++k)
			{
				P::Particle spark;
				const float turn = _particles.random(0, 6.2832f), out = 12.0f * std::sqrt(_particles.random());
				spark.pos[0] = feet[0] + std::cos(turn) * out; spark.pos[1] = feet[1] + std::sin(turn) * out; spark.pos[2] = hull + _particles.random(-1, 2);
				const float thrown = _particles.random() < 0.25f ? _particles.random(14, 34) : _particles.random(0, 7);
				spark.vel[0] = std::cos(turn) * thrown; spark.vel[1] = std::sin(turn) * thrown; spark.vel[2] = -_particles.random(12, 36);
				spark.age = 0; spark.life = _particles.random(0.25f, 0.7f); spark.gravity = 20; spark.drag = 0.2f;
				const float pick = _particles.random();
				spark.color = pick < 0.4f ? _colors.fire[0] : pick < 0.75f ? _colors.spark : _colors.glassShard[0]; spark.size = (Uint8)_particles.random(2, 6.99f); spark.kind = P::GLOW; spark.group = P::EFFECT;
				_particles.add(spark);
			}
			// (and the glare of it on the ground: 70 big short flashes a second under the hull)
			const int flashes = (int)(elapsedSeconds * 70.0f + _particles.random());
			for (int k = 0; k < flashes; ++k)
			{
				P::Particle flash;
				const float turn = _particles.random(0, 6.2832f), out = 10.0f * std::sqrt(_particles.random());
				flash.pos[0] = feet[0] + std::cos(turn) * out; flash.pos[1] = feet[1] + std::sin(turn) * out; flash.pos[2] = feet[2] + _particles.random(0.5f, 2.5f);
				flash.vel[0] = flash.vel[1] = 0; flash.vel[2] = _particles.random(0, 3);
				flash.age = 0; flash.life = _particles.random(0.12f, 0.3f); flash.gravity = 0; flash.drag = 0;
				flash.color = _particles.random() < 0.5f ? _colors.fire[0] : _colors.glassShard[0]; flash.size = (Uint8)_particles.random(6, 11.99f); flash.kind = P::GLOW; flash.group = P::EFFECT;
				_particles.add(flash);
			}
			const int puffs = (int)(elapsedSeconds * 30.0f + _particles.random());
			for (int k = 0; k < puffs; ++k)
			{
				P::Particle dust;
				const float turn = _particles.random(0, 6.2832f);
				dust.pos[0] = feet[0] + std::cos(turn) * 10.0f; dust.pos[1] = feet[1] + std::sin(turn) * 10.0f; dust.pos[2] = feet[2] + 1.0f;
				dust.vel[0] = std::cos(turn) * _particles.random(8, 22); dust.vel[1] = std::sin(turn) * _particles.random(8, 22); dust.vel[2] = _particles.random(1, 4);
				dust.age = 0; dust.life = _particles.random(0.6f, 1.2f); dust.gravity = 2; dust.drag = 1.2f;
				dust.color = _colors.dust; dust.size = (Uint8)_particles.random(3, 5.99f); dust.kind = P::LIT; dust.group = P::EFFECT;
				_particles.add(dust);
			}
		}
	}
}

/**
 * Keeps the air alive around the camera: dust motes by day, fireflies outside at night (only
 * under the Earth's sky; out of the air, in space and on the Moon, motes only under a roof),
 * bubbles under the sea, and the battle's weather (rain, snow, blowing sand: see chooseSky)
 * where the sky is open above. Under the sea there are also columns of bubbles rising from a
 * few spots on the sea floor, and marine snow (specks hanging in the water) instead of weather.
 * Particles the camera has left behind are dropped and new ones fill in around it, so the
 * camera seems to move through endless air (or water).
 * @param elapsedSeconds Seconds since the last frame: the spawn rates are per second.
 */
void FirstPersonView::spawnAmbient(float elapsedSeconds)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	chooseSky(); // the battle's weather
	float eye[3] = { (float)_eye[0], (float)_eye[1], (float)_eye[2] };
	// 3DIso (research, its extra "weather", setting "3DIso weather"): the weather alone (no dust, fireflies or the sea's
	// lone bubbles), over what the picture shows: round the point its middle shows, falling from over the levels shown, as
	// many as fill that as thickly as the 3D view's weather fills the air round its eye (at most WeatherIsoMost: the
	// particles are for the shots and blasts too). Not round 3DIso's eye: it stands far off the map.
	const bool isoView = _iso || _isoTurned;
	float weatherReach = 130.0f, weatherShare = 1.0f;
	if (isoView)
	{
		_particles.cull(P::AMBIENT, -1.0e6f, -1.0e6f, 0.0f); // (all of them)
		if (!(_isoExtras & IsoExtraWeather))
		{
			_particles.cull(P::WEATHER, -1.0e6f, -1.0e6f, 0.0f); // (all of them)
			return;
		}
		// (from the middle to the picture's corner, about: a map pixel is three quarters of a voxel across)
		const double seen = 0.6 * std::max(getWidth(), getHeight()) / std::max(0.25, _isoZoomTotal) * 0.75;
		weatherReach = (float)std::clamp(seen, 130.0, 700.0);
		weatherShare = weatherReach * weatherReach / (130.0f * 130.0f);
		eye[0] = (float)_isoMiddle[0];
		eye[1] = (float)_isoMiddle[1];
		eye[2] = (float)((std::min(_isoViewLevel, _save->getMapSizeZ() - 1) + 1) * Position::TileZ) + 20.0f;
	}
	const auto weatherCount = [&](int target) { return std::min(isoView ? WeatherIsoMost : target, (int)(target * weatherShare)); };
	// (3DIso: only over the map; round it is its black, where the weather would look like stars)
	const float mapEndX = _save->getMapSizeX() * 16.0f, mapEndY = _save->getMapSizeY() * 16.0f;
	const auto offMap = [&](const float pos[3]) { return isoView && (pos[0] < 0.0f || pos[1] < 0.0f || pos[0] >= mapEndX || pos[1] >= mapEndY); };
	// What the camera left behind (more than 130 or 150 voxels away across the map) is gone,
	// and comes back around it.
	if (!isoView) _particles.cull(P::AMBIENT, eye[0], eye[1], 130);
	_particles.cull(P::WEATHER, eye[0], eye[1], weatherReach + 20.0f);

	// Top up the ambient particles: 600 bubbles all through the water under the sea, else 90
	// dust motes by day, or 30 fireflies at night. They appear anywhere within 90 voxels of
	// the eye east-west and north-south.
	const int ambientTarget = isoView ? 0 : _colors.underwater ? 600 : (_colors.night > 0.6f ? 30 : 90);
	for (int ambientCount = _particles.count(P::AMBIENT); ambientCount < ambientTarget; ++ambientCount)
	{
		P::Particle particle;
		const float spread = 90.0f;
		particle.pos[0] = eye[0] + _particles.random(-spread, spread);
		particle.pos[1] = eye[1] + _particles.random(-spread, spread);
		if (_colors.underwater && _particles.random() < 0.6f)
		{
			// Most of the bubbles go where the camera looks (within about 70 degrees to
			// either side), at least 8 voxels ahead.
			const float yaw = (float)_yaw + _particles.random(-1.2f, 1.2f), distance = _particles.random(8.0f, spread);
			particle.pos[0] = eye[0] + std::cos(yaw) * distance;
			particle.pos[1] = eye[1] + std::sin(yaw) * distance;
		}
		// The height: under the sea anywhere from the sea floor to just above the eye; otherwise
		// from a little below the eye to a little above it.
		particle.pos[2] = _colors.underwater ? _particles.random(GroundTop, eye[2] + 12.0f) : eye[2] + _particles.random(-18, 30);
		particle.age = 0;
		particle.group = P::AMBIENT;
		particle.size = 1;
		if (_colors.underwater)
		{
			// A bubble, rising and wobbling for a few seconds.
			if (!inWater(particle.pos[0], particle.pos[1], particle.pos[2])) continue; // not inside the sub, a building or a rock
			particle.vel[0] = _particles.random(-2, 2); particle.vel[1] = _particles.random(-2, 2);
			particle.vel[2] = _particles.random(6, 16);
			particle.life = _particles.random(2.5f, 5.0f); particle.gravity = 0; particle.drag = 0;
			particle.color = _colors.bubble; particle.kind = P::BUBBLE;
			particle.size = (Uint8)(2 + (int)(_particles.random() * 3.0f)); // 2..4
		}
		else if (_colors.night > 0.6f && _sky == SkyEarth)
		{
			// A firefly, only under the Earth's open sky, wandering and blinking for a few seconds.
			if (!openSky(particle.pos[0], particle.pos[1], particle.pos[2])) continue;
			particle.vel[0] = _particles.random(-4, 4); particle.vel[1] = _particles.random(-4, 4);
			particle.vel[2] = _particles.random(-2, 2);
			particle.life = _particles.random(3, 8); particle.gravity = 0; particle.drag = 0;
			particle.color = _colors.firefly; particle.kind = P::BLINK;
		}
		else
		{
			// A dust mote, lit by the light where it is, barely drifting (out of the air, in
			// space and on the Moon, only under a roof).
			if (airless() && openSky(particle.pos[0], particle.pos[1], particle.pos[2])) continue;
			particle.vel[0] = _particles.random(-1.5f, 1.5f); particle.vel[1] = _particles.random(-1.5f, 1.5f);
			particle.vel[2] = _particles.random(-0.8f, 0.8f);
			particle.life = _particles.random(4, 9); particle.gravity = 0; particle.drag = 0;
			particle.color = _colors.dust; particle.kind = P::LIT;
		}
		_particles.add(particle);
	}

	if (_colors.underwater)
	{
		// Columns of bubbles from a few spots (vents) on the sea floor around the camera. The
		// vents are chosen again when the camera has moved more than 90 voxels from their
		// middle: up to 7 spots in open water within 110 voxels, out of 24 tries.
		float ventsCentreX = 0, ventsCentreY = 0;
		for (const auto &vent : _bubbleVents) { ventsCentreX += vent.first; ventsCentreY += vent.second; }
		if (!_bubbleVents.empty()) { ventsCentreX /= _bubbleVents.size(); ventsCentreY /= _bubbleVents.size(); }
		if (_bubbleVents.empty()
			|| (ventsCentreX - eye[0]) * (ventsCentreX - eye[0]) + (ventsCentreY - eye[1]) * (ventsCentreY - eye[1]) > 90.0f * 90.0f)
		{
			_bubbleVents.clear();
			const float ventReach = weatherReach * 110.0f / 130.0f;
			const size_t vents = (size_t)weatherCount(7);
			for (int attempt = 0; attempt < (int)vents * 4 && _bubbleVents.size() < vents; ++attempt)
			{
				const float x = eye[0] + _particles.random(-ventReach, ventReach), y = eye[1] + _particles.random(-ventReach, ventReach);
				if (inWater(x, y, GroundTop + 1.0f)) _bubbleVents.push_back({ x, y });
			}
		}
		// Each vent lets out about nine bubbles a second, rising straight up for a few seconds.
		for (const auto &vent : _bubbleVents)
		{
			if (_particles.random() > elapsedSeconds * 9.0f) continue;
			P::Particle bubble;
			bubble.pos[0] = vent.first + _particles.random(-1.5f, 1.5f);
			bubble.pos[1] = vent.second + _particles.random(-1.5f, 1.5f);
			bubble.pos[2] = GroundTop + 1.0f;
			bubble.vel[0] = _particles.random(-1.5f, 1.5f); bubble.vel[1] = _particles.random(-1.5f, 1.5f);
			bubble.vel[2] = _particles.random(14, 22);
			bubble.age = 0; bubble.life = _particles.random(4, 6); bubble.gravity = 0; bubble.drag = 0;
			bubble.color = _colors.bubble; bubble.size = (Uint8)(2 + (int)(_particles.random() * 2.0f)); // 2..3
			bubble.kind = P::BUBBLE; bubble.group = P::EFFECT;
			_particles.add(bubble);
		}
		// Marine snow: 1200 specks hanging in the water, drifting with the current, within 100
		// voxels of the eye. Below half of that, they all come back at once (after a jump, or
		// at the start); otherwise they are topped up a little each frame.
		const int target = weatherCount(1200);
		const int have = _particles.count(P::WEATHER);
		const int toSpawn = have < target / 2 ? target - have : std::min(target - have, (int)(target * elapsedSeconds * 0.3f) + 1);
		for (int n = 0; n < toSpawn; ++n)
		{
			P::Particle speck;
			// Most of them where the camera looks, and about eye high (the square root spreads
			// them evenly over the disc).
			const float angle = _particles.random() < 0.6f ? (float)_yaw + _particles.random(-1.2f, 1.2f)
				: _particles.random(0, 2 * (float)Pi);
			const float radius = weatherReach * (100.0f / 130.0f) * std::sqrt(_particles.random());
			speck.pos[0] = eye[0] + std::cos(angle) * radius;
			speck.pos[1] = eye[1] + std::sin(angle) * radius;
			speck.pos[2] = _particles.random(GroundTop, eye[2] + 25.0f);
			if (offMap(speck.pos) || !inWater(speck.pos[0], speck.pos[1], speck.pos[2])) continue;
			speck.vel[0] = _particles.random(0.5f, 3.0f); speck.vel[1] = _particles.random(-1.5f, 1.5f);
			speck.vel[2] = _particles.random(-1.5f, -0.3f);
			speck.age = 0; speck.life = _particles.random(6, 11); speck.gravity = 0; speck.drag = 0;
			speck.color = _colors.marine; speck.size = 1; speck.kind = P::LIT; speck.group = P::WEATHER;
			_particles.add(speck);
		}
		return;
	}

	// The weather, if the terrain has any: 1500 raindrops, 1400 snowflakes or 300 grains of
	// blowing sand around the camera.
	if (_weather.empty())
	{
		return;
	}
	const bool rain = _weather == "rain", snow = _weather == "snow";
	// (3DIso's rain half as thick, in three shades: a player, GitHub issue #291, "Rain in 3d iso is a LITTLE thick, you
	// could probably reduce particles by 50% ... all rain particles drawn the same makes it look like half the screen is
	// rain"; the owner's word. The 3D view's, and snow and sand, as before.)
	const bool isoRain = isoView && rain;
	const int target = weatherCount(rain ? 1500 : snow ? 1400 : 300) / (isoRain ? 2 : 1);
	const int have = _particles.count(P::WEATHER);
	// Spread over time so they don't land together, but fill up at once after a jump.
	const int toSpawn = have < target / 2 ? target - have : std::min(target - have, (int)(target * elapsedSeconds * 1.5f) + 1);
	for (int n = 0; n < toSpawn; ++n)
	{
		P::Particle particle;
		// Evenly over a disc of 130 voxels around the camera (the square root spreads them
		// evenly): most of what's seen falls close by.
		const float angle = _particles.random(0, 2 * (float)Pi), radius = weatherReach * std::sqrt(_particles.random());
		particle.pos[0] = eye[0] + std::cos(angle) * radius;
		particle.pos[1] = eye[1] + std::sin(angle) * radius;
		particle.age = 0;
		particle.group = P::WEATHER;
		particle.drag = 0;
		particle.gravity = 0;
		if (rain || snow)
		{
			// Rain or snow: from somewhere between 25 voxels below the eye (not below the
			// ground) and 45 above it, falling to the ground (rain fast and slanting, snow slowly
			// and wandering), and gone when it gets there.
			particle.pos[2] = isoView ? _particles.random((float)GroundTop, eye[2] + 25) : _particles.random(std::max((float)GroundTop, eye[2] - 25), eye[2] + 45); // (3DIso: from the ground to over the levels shown)
			const float fallSpeed = rain ? _particles.random(260, 320) : _particles.random(18, 30); // voxels per second
			particle.vel[0] = rain ? 30 : _particles.random(-6, 6); particle.vel[1] = rain ? 10 : _particles.random(-6, 6);
			particle.vel[2] = -fallSpeed;
			particle.life = (particle.pos[2] - GroundTop) / fallSpeed;
			// Flakes in two tones, so they read against white clouds and snow as well as blue sky.
			if (isoRain)
			{
				const float tone = _particles.random();
				particle.color = shadeColor(_colors.rain, tone < 0.5f ? 0 : tone < 0.8f ? 2 : 4);
			}
			else particle.color = rain ? _colors.rain : (_particles.random() < 0.5f ? _colors.snow : shadeColor(_colors.snow, 3));
			particle.size = rain ? 1 : 5;
			particle.kind = rain ? P::STREAK : P::LIT;
		}
		else
		{
			// Blowing sand: low over the ground, blown fast along the wind (east, a little south).
			particle.pos[2] = GroundTop + _particles.random(0, 40);
			particle.vel[0] = _particles.random(40, 70); particle.vel[1] = _particles.random(5, 20);
			particle.vel[2] = _particles.random(-3, 3);
			particle.life = _particles.random(2, 4);
			particle.color = _colors.sand;
			particle.size = 1;
			particle.kind = P::LIT;
		}
		// Nothing falls under a roof: the sky must be open above the point. Particles don't
		// stop at a roof, so the check starts 100 voxels lower down: a drop spawned above a
		// roof would fall through it, and is left out too.
		if (offMap(particle.pos) || !openSky(particle.pos[0], particle.pos[1], std::max(GroundTop, particle.pos[2] - 100)))
		{
			continue; // under a roof (3DIso: or off the map)
		}
		_particles.add(particle);
	}
}

/**
 * Brings the machinery and lights to life: energy spiralling up off UFO power sources with
 * the odd crackle of sparks, status lights blinking on navigation consoles, and (at night or
 * under the sea) motes drifting in the glow of lamps. The devices and lamps are the ones near
 * the camera, found while taking the tile snapshot (see noteLightsAndDevices).
 * @param elapsedSeconds Seconds since the last frame: the spawn rates are per second.
 */
void FirstPersonView::spawnDevices(float elapsedSeconds)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	for (const auto &device : _nearbyDevices)
	{
		if (device.power)
		{
			// A power source: about 50 wisps of energy a second spiralling up around the core,
			// just off its surface (the fraction carried by chance), in the two hottest fire
			// colours.
			const int wispCount = (int)(elapsedSeconds * 50.0f + _particles.random());
			const float radius = std::max(device.half[0], device.half[1]) * 0.9f + 1.5f;
			for (int i = 0; i < wispCount; ++i)
			{
				P::Particle wisp;
				// A random point on a ring around the core, at any height along it.
				const float angle = _particles.random(0, 2 * (float)Pi);
				const float cosAngle = std::cos(angle), sinAngle = std::sin(angle);
				wisp.pos[0] = device.pos[0] + cosAngle * radius;
				wisp.pos[1] = device.pos[1] + sinAngle * radius;
				wisp.pos[2] = device.pos[2] + _particles.random(-device.half[2], device.half[2]);
				// It swirls around the core (along the ring), drifts a little outwards and rises.
				const float swirl = _particles.random(5, 9); // voxels per second
				wisp.vel[0] = -sinAngle * swirl + cosAngle * 1.5f; wisp.vel[1] = cosAngle * swirl + sinAngle * 1.5f;
				wisp.vel[2] = _particles.random(9, 18);
				wisp.age = 0; wisp.life = _particles.random(1.0f, 2.2f); wisp.gravity = 0; wisp.drag = 0.3f;
				wisp.color = _particles.random() < 0.5f ? _colors.fire[0] : _colors.fire[1];
				wisp.size = _particles.random() < 0.4f ? 3 : 2;
				wisp.kind = P::GLOW; wisp.group = P::EFFECT;
				_particles.add(wisp);
			}
			// Now and then (0.7 times a second) a crackle: ten small sparks out of its upper
			// half, flying out at 20..50 voxels per second, falling, gone within 0.6 seconds.
			if (_particles.random() < elapsedSeconds * 0.7f)
			{
				const float crackleAt[3] = { device.pos[0], device.pos[1], device.pos[2] + device.half[2] * 0.5f };
				const Uint8 sparkColors[2] = { _colors.spark, _colors.fire[0] };
				_particles.burst(crackleAt, 10, P::GLOW, P::EFFECT, sparkColors, 2, 20, 50, 0.5f, 60, 0.5f, 0.2f, 0.6f, 1);
			}
		}
		else if (_particles.random() < elapsedSeconds * 4.0f)
		{
			// A navigation console: about four times a second, a status light blinks on
			// somewhere on top of it, red, green or blue: the palette colour nearest to one of
			// these (red, green, blue values).
			static const Uint8 statusColors[3][3] = { { 240, 60, 40 }, { 80, 230, 90 }, { 90, 160, 255 } };
			const Uint8 *tint = statusColors[(int)(_particles.random() * 2.999f)];
			const SDL_Color *palette = getPalette();
			int best = 1, bestDistance = INT_MAX;
			for (int index = 1; index < 256; ++index)
			{
				// How far the palette colour is from the wanted one, in red, green and blue.
				const int dr = palette[index].r - tint[0], dg = palette[index].g - tint[1], db = palette[index].b - tint[2];
				if (dr * dr + dg * dg + db * db < bestDistance) { bestDistance = dr * dr + dg * dg + db * db; best = index; }
			}
			// The light sits still on the console's top for a couple of seconds, blinking.
			P::Particle statusLight;
			statusLight.pos[0] = device.pos[0] + _particles.random(-device.half[0], device.half[0]) * 0.8f;
			statusLight.pos[1] = device.pos[1] + _particles.random(-device.half[1], device.half[1]) * 0.8f;
			statusLight.pos[2] = device.pos[2] + device.half[2] + 0.5f;
			statusLight.vel[0] = statusLight.vel[1] = statusLight.vel[2] = 0;
			statusLight.age = 0; statusLight.life = _particles.random(1.5f, 3.5f); statusLight.gravity = 0; statusLight.drag = 0;
			statusLight.color = (Uint8)best; statusLight.size = 2; statusLight.kind = P::BLINK; statusLight.group = P::EFFECT;
			_particles.add(statusLight);
		}
	}
	// Motes in the lamplight (at night or under the sea): around each lamp within 200 voxels
	// across the map, more around a brighter one (up to 2.5 a second), self-lit in the lamp's
	// colour, wandering for a couple of seconds.
	if (_colors.night > 0.4f || _colors.underwater)
	{
		for (const auto &light : _nearbyLights)
		{
			const float dx = light.pos[0] - (float)_eye[0], dy = light.pos[1] - (float)_eye[1]; // from the eye to the lamp
			if (dx * dx + dy * dy > 200.0f * 200.0f || _particles.random() > elapsedSeconds * 2.5f * light.strength) continue;
			P::Particle mote;
			mote.pos[0] = light.pos[0] + _particles.random(-6, 6);
			mote.pos[1] = light.pos[1] + _particles.random(-6, 6);
			mote.pos[2] = light.pos[2] + _particles.random(-6, 4);
			mote.vel[0] = _particles.random(-4, 4); mote.vel[1] = _particles.random(-4, 4); mote.vel[2] = _particles.random(-2, 3);
			mote.age = 0; mote.life = _particles.random(1.5f, 3.5f); mote.gravity = 0; mote.drag = 0;
			mote.color = light.color; mote.size = 1; mote.kind = P::GLOW; mote.group = P::EFFECT;
			_particles.add(mote);
		}
	}
}

// Two separable box passes. The source and scratch grids start clear, so
// nothing beyond twice the radius can receive light. Clamp at the picture
// edges only and keep the tap order identical for palette dithering.
template<int Radius, int Channels>
static void blurGlowGrid(FirstPersonView &view, std::vector<float> &values, std::vector<float> &scratch,
		int width, int height, int left, int top, int right, int bottom)
{
	const int firstX = std::max(0, left - 2 * Radius), endX = std::min(width, right + 2 * Radius + 1);
	const int firstY = std::max(0, top - 2 * Radius), endY = std::min(height, bottom + 2 * Radius + 1);
	const int stride = width * Channels;
	// RGB and weight are divided by one another later, so need no normalization.
	constexpr int divisor = Channels == 1 ? 2 * Radius + 1 : 1;
	for (int pass = 0; pass < 2; ++pass)
	{
		view.forEachBand(endY - firstY, [&](int first, int end) {
			for (int y = firstY + first; y < firstY + end; ++y)
			{
				const float *src = &values[y * stride];
				float *dst = &scratch[y * stride];
				auto edge = [&](int x) {
					for (int c = 0; c < Channels; ++c)
					{
						float sum = 0.0f;
						for (int k = -Radius; k <= Radius; ++k)
							sum += src[std::clamp(x + k, 0, width - 1) * Channels + c];
						dst[x * Channels + c] = sum / divisor;
					}
				};
				int x = firstX;
				for (; x < endX && x < Radius; ++x) edge(x);
				// Interior taps are contiguous across each row and need no clamps.
				const int middleEnd = std::min(endX, width - Radius);
				for (int i = x * Channels; i < middleEnd * Channels; ++i)
				{
					float sum = 0.0f;
					for (int k = -Radius; k <= Radius; ++k) sum += src[i + k * Channels];
					dst[i] = sum / divisor;
				}
				for (x = std::max(x, middleEnd); x < endX; ++x) edge(x);
			}
		});
		view.forEachBand(endY - firstY, [&](int first, int end) {
			for (int y = firstY + first; y < firstY + end; ++y)
			{
				const float *rows[2 * Radius + 1];
				for (int k = -Radius; k <= Radius; ++k)
					rows[k + Radius] = &scratch[std::clamp(y + k, 0, height - 1) * stride];
				float *dst = &values[y * stride];
				for (int i = firstX * Channels; i < endX * Channels; ++i)
				{
					float sum = 0.0f;
					for (const float *row : rows) sum += row[i];
					dst[i] = sum / divisor;
				}
			}
		});
	}
}

/**
 * Bloom: whatever shines (the lit parts of lamps and screens, sparks, embers, flashes, beams)
 * spills a soft glow over its surroundings. The shining pixels (marked in _glowMask by the
 * ray caster and the effects drawn after it) are gathered into a grid at quarter resolution,
 * blurred, and the image is brightened where that glow lands: each pixel by up to three
 * shades within its own 16-colour group, dithered, so the palette still works; a pixel too dark
 * to show its group's hue (black) takes on the light's own colour instead. It shows most
 * at night and under the sea. The glow keeps the distance of the light it came from (blurred
 * along with it), and what stands well in front of that light (a soldier between the camera
 * and a glowing exit tile) isn't brightened: the light doesn't shine through it.
 */
void FirstPersonView::drawLightHalos()
{
	// The glow grid: one cell for every 4x4 pixels of the view.
	const int width = getWidth(), height = getHeight();
	const int cellSize = 4, gridWidth = (width + cellSize - 1) / cellSize, gridHeight = (height + cellSize - 1) / cellSize;
	// The glow's colour: the shining pixels' red, green and blue (weighted) and their weight, in
	// a grid half as fine (a cell for every 8x8 pixels).
	const int hueCellSize = cellSize * 2, hueWidth = (width + hueCellSize - 1) / hueCellSize, hueHeight = (height + hueCellSize - 1) / hueCellSize;
	// Locate sources eight pixels at a time. Each band owns complete rows
	// of both grids. A dark frame needs no grid clears or blur passes.
	_glowFirstReached.assign(gridHeight, gridWidth);
	_glowLastReached.assign(gridHeight, -1);
	forEachBand(height, [&](int first, int end) {
		for (int y = first; y < end; ++y)
		{
			const Uint8 *mask = &_glowMask[y * width];
			int &left = _glowFirstReached[y / cellSize], &right = _glowLastReached[y / cellSize];
			for (int x = 0; x < width; x += hueCellSize)
			{
				Uint64 group = 0;
				if (x + hueCellSize <= width) std::memcpy(&group, mask + x, hueCellSize);
				else std::memcpy(&group, mask + x, width - x);
				if (!(group & 0x0303030303030303ULL)) continue; // Only the two glow bits in each byte.
				left = std::min(left, x / cellSize);
				right = std::max(right, std::min(gridWidth - 1, x / cellSize + 1));
			}
		}
	}, hueCellSize * 2);
	int left = gridWidth, right = -1, top = gridHeight, bottom = -1;
	for (int row = 0; row < gridHeight; ++row)
	{
		if (_glowLastReached[row] < 0) continue;
		left = std::min(left, _glowFirstReached[row]);
		right = std::max(right, _glowLastReached[row]);
		top = std::min(top, row);
		bottom = row;
	}
	if (right < 0) return;

	const SDL_Color *palette = getPalette();
	std::vector<float> *const grids[4] = { &_glowBuffer, &_glowScratch, &_glowDepth, &_glowDepthScratch }, *const hues[2] = { &_glowHue, &_glowHueScratch };
	for (std::vector<float> *grid : grids) grid->resize((size_t)gridWidth * gridHeight);
	for (std::vector<float> *hue : hues) hue->resize((size_t)hueWidth * hueHeight * 4);
	forEachBand(height, [&](int first, int end) {
		const int rowEnd = (end + cellSize - 1) / cellSize, hueEnd = (end + hueCellSize - 1) / hueCellSize;
		for (auto *grid : grids) std::fill(grid->begin() + (first / cellSize) * gridWidth, grid->begin() + rowEnd * gridWidth, 0.0f);
		for (auto *hue : hues) std::fill(hue->begin() + (first / hueCellSize) * hueWidth * 4, hue->begin() + hueEnd * hueWidth * 4, 0.0f);
		for (int y = first; y < end; ++y)
		{
			const int row = y / cellSize;
			if (_glowLastReached[row] < 0) continue;
			const Uint8 *shown = getRaw(0, y);
			const int endX = std::min(width, (_glowLastReached[row] + 1) * cellSize);
			for (int x = _glowFirstReached[row] * cellSize; x < endX; ++x)
			{
				const int at = y * width + x;
				const int glow = _glowMask[at] & GlowBits;
				if (!glow) continue;
				const float weight = glow * (1.0f / (cellSize * cellSize));
				const int cell = row * gridWidth + x / cellSize;
				_glowBuffer[cell] += weight;
				_glowDepth[cell] += weight * std::min(_depthBuffer[at], _maxDistance);
				const SDL_Color &shining = palette[shown[x]];
				float *hue = &_glowHue[((y / hueCellSize) * hueWidth + x / hueCellSize) * 4];
				hue[0] += weight * shining.r; hue[1] += weight * shining.g; hue[2] += weight * shining.b; hue[3] += weight;
			}
		}
	}, hueCellSize * 2);
	constexpr int radius = 3, reach = 2 * radius;
	blurGlowGrid<radius, 1>(*this, _glowBuffer, _glowScratch, gridWidth, gridHeight, left, top, right, bottom);
	blurGlowGrid<radius, 1>(*this, _glowDepth, _glowDepthScratch, gridWidth, gridHeight, left, top, right, bottom);
	blurGlowGrid<2, 4>(*this, _glowHue, _glowHueScratch, hueWidth, hueHeight, left / 2, top / 2, right / 2, bottom / 2);
	// Each palette colour's luminance: which pixels are too dark to show their group's hue.
	for (int index = 0; index < 256; ++index) _glowLuminance[index] = palette[index].r * 0.3f + palette[index].g * 0.59f + palette[index].b * 0.11f;

	// How strongly the glow brightens: more at night, and most under the sea. It is steady
	// (a flickering bloom makes the dithered glow shimmer).
	_glowGain = _colors.underwater ? 45.0f : 18.0f + 42.0f * _colors.night;
	// Where in each row of the grid the glow reached at all (the blur spreads it only so far):
	// its first and last cell (first > last: not at all). Pixels outside those cells (and the
	// one beside them, which the blend still reaches) are left alone at once, which makes the
	// bloom cheap when only a few small lights shine.
	_glowFirstReached.assign(gridHeight, gridWidth);
	_glowLastReached.assign(gridHeight, -1);
	for (int gridRow = std::max(0, top - reach); gridRow <= std::min(gridHeight - 1, bottom + reach); ++gridRow)
	{
		for (int gridColumn = std::max(0, left - reach); gridColumn <= std::min(gridWidth - 1, right + reach); ++gridColumn)
		{
			if (_glowBuffer[gridRow * gridWidth + gridColumn] <= 0.0f) continue;
			_glowFirstReached[gridRow] = std::min(_glowFirstReached[gridRow], gridColumn);
			_glowLastReached[gridRow] = gridColumn;
		}
	}
	// Brighten the picture by it, on all the view's threads (see brightenGlowBands).
	runOnAllThreads(&FirstPersonView::brightenGlowBands);
}

/**
 * The bloom's last step, as a job for all the view's threads (see runOnAllThreads and
 * drawLightHalos, which prepared the blurred grids): brightens every pixel the glow reaches,
 * except the shining pixels themselves and empty (black, index 0) ones. The glow at a pixel is
 * blended between the four nearest cells. A piece is a band of GlowBandRows pixel rows; a row
 * reads the grids and writes only its own pixels.
 */
void FirstPersonView::brightenGlowBands()
{
	const int width = getWidth(), height = getHeight();
	const int cellSize = 4, gridWidth = (width + cellSize - 1) / cellSize, gridHeight = (height + cellSize - 1) / cellSize;
	const int hueCellSize = cellSize * 2, hueWidth = (width + hueCellSize - 1) / hueCellSize;
	const int GlowBandRows = 16;
	const SDL_Color *palette = getPalette();
	const float gain = _glowGain;
	const float *luminance = _glowLuminance;
	for (int band = _rayWorkers.nextPiece++; band * GlowBandRows < height; band = _rayWorkers.nextPiece++)
	{
		for (int y = band * GlowBandRows; y < std::min(height, (band + 1) * GlowBandRows); ++y)
		{
			Uint8 *pixels = getRaw(0, y);
			// The pixel row's place in the grid: the cell row above it and how far towards the next.
			const float gridY = std::clamp((y + 0.5f) / cellSize - 0.5f, 0.0f, std::max(0.0f, gridHeight - 1.001f));
			const int gridRow = (int)gridY;
			const float blendY = gridY - gridRow;
			const int nextRow = std::min(gridHeight - 1, gridRow + 1);
			const int firstCell = std::min(_glowFirstReached[gridRow], _glowFirstReached[nextRow]), lastCell = std::max(_glowLastReached[gridRow], _glowLastReached[nextRow]);
			if (firstCell > lastCell) continue;
			const float *glowAbove = &_glowBuffer[gridRow * gridWidth], *glowBelow = &_glowBuffer[nextRow * gridWidth];
			const float *depthAbove = &_glowDepth[gridRow * gridWidth], *depthBelow = &_glowDepth[nextRow * gridWidth];
			for (int x = std::max(0, (firstCell - 1) * cellSize); x < std::min(width, (lastCell + 2) * cellSize); ++x)
			{
				if ((_glowMask[y * width + x] & GlowBits) || !pixels[x]) continue;
				// Smoke is already mixed in night-vision shades. A flash halo
				// applied afterwards makes the cloud pulse with each shot (#424).
				if (_nightVision && _smokeVeil[y * width + x]) continue;
				// The same across: the cell column to the left of the pixel and how far towards the next.
				const float gridX = std::clamp((x + 0.5f) / cellSize - 0.5f, 0.0f, std::max(0.0f, gridWidth - 1.001f));
				const int gridColumn = (int)gridX;
				const float blendX = gridX - gridColumn;
				const int nextColumn = std::min(gridWidth - 1, gridColumn + 1);
				const float glow = (glowAbove[gridColumn] * (1 - blendX) + glowAbove[nextColumn] * blendX) * (1 - blendY)
					+ (glowBelow[gridColumn] * (1 - blendX) + glowBelow[nextColumn] * blendX) * blendY;
				const float strength = glow * gain;
				if (strength <= dither(x, y)) continue;
				// How far away the light is, here (its glow-weighted distance): a pixel more than a
				// tile in front of it isn't lit by it.
				const float weightedDepth = (depthAbove[gridColumn] * (1 - blendX) + depthAbove[nextColumn] * blendX) * (1 - blendY)
					+ (depthBelow[gridColumn] * (1 - blendX) + depthBelow[nextColumn] * blendX) * blendY;
				if (_depthBuffer[y * width + x] < weightedDepth / glow - 16.0f) continue;
				// The glow in shades, dithered: one shade brighter from a dithered threshold up, two
				// past 1, three past 2. A lower index within a colour group is a brighter shade; the
				// first group's brightest is 1 (0 is the empty, black one: white would turn black).
				const int steps = strength > 2.0f + dither(x + 1, y + 2) ? 3 : strength > 1.0f + dither(x + 1, y + 2) ? 2 : 1;
				// A pixel too dark to show its group's hue (black) takes the light's own colour, as
				// much of it for each step as brightens by DarkGlowStepLuma (a shade up a dark group),
				// the palette's nearest (a player's report: on TFTD's night black a green hitbox, the
				// laser and fireflies glowed a creepy red, the black's group climbing to red).
				const float *hue = &_glowHue[((y / hueCellSize) * hueWidth + x / hueCellSize) * 4];
				const float hueLuminance = hue[3] > 0.0f ? (hue[0] * 0.3f + hue[1] * 0.59f + hue[2] * 0.11f) / hue[3] : 0.0f;
				if (luminance[pixels[x]] < DarkGlowLuma && hueLuminance >= 1.0f)
				{
					const SDL_Color &dark = palette[pixels[x]];
					const float share = steps * DarkGlowStepLuma / hueLuminance / hue[3];
					auto channel = [&](float darkValue, float light) { return (int)std::lround(std::min(255.0f, darkValue + light * share) * 31.0f / 255.0f); };
					pixels[x] = _nearestRgb[(channel(dark.r, hue[0]) << 10) | (channel(dark.g, hue[1]) << 5) | channel(dark.b, hue[2])];
					continue;
				}
				const int brightest = (pixels[x] & 0xF0) == 0 ? 1 : 0;
				pixels[x] = (Uint8)((pixels[x] & 0xF0) | std::max(brightest, (pixels[x] & 15) - steps));
			}
		}
	}
}

/// How much nearer than it is a tongue of flame is drawn (see drawParticles), voxels.
const double FlameNearer = 4.0;
/// The most pixels across a piece of a body is drawn (setting "Obliteration", see drawParticles): one right before the eye.
const int ChunkPixelsMost = 40;
/// How long a piece of a body takes to char as far as it will (setting "Obliteration", see drawParticles), seconds: about
/// as long as the map's fall of a unit beyond its overkill, which it burns over.
const float ChunkBurnSeconds = 0.8f;

// Reuse a falling drop as a short-lived surface cloud. Appending a
// new particle here could invalidate the pool we are iterating over.
void FirstPersonView::settleDrop(FirstPersonParticles::Particle &drop, const float at[3], int face, int &cloudBudget)
{
	const int water = face == 4 ? waterTileAt(at) : -1;
	if (water < 0)
	{
		if (Options::fpsObliterationGore) addGore(at, drop.color, std::max(0.5f, drop.size * GoreDropRadius * _particles.random(0.8f, 1.2f)), face);
		return;
	}
	drop.age = drop.life;
	if (!Options::fpsObliterationGore || !Options::fpsUnderwaterBlood || !_tileViews[water].discovered || !cloudBudget) return;
	--cloudBudget;
	drop.kind = FirstPersonParticles::WISP;
	drop.burn = 0;
	drop.size %= 4;
	drop.age = 0;
	drop.life = _particles.random(1.6f, 2.6f);
	drop.vel[0] *= 0.04f;
	drop.vel[1] *= 0.04f;
	drop.vel[2] = 0.5f;
	drop.gravity = 0;
	drop.drag = 1.5f;
}

/**
 * Advances the particles by the time since the last frame and spawns the new ones, once per
 * frame before drawing. With particles off for this view, or the particles option at 0, there
 * are none, but the shots and explosions are still followed: a shot's look in flight, its start
 * at the muzzle, its beam, the flash on the weapon in hand, the kick, the shake and the marks
 * aren't particles. With the option at 0 the tactical flares still fly too (and shine, without
 * their particles). The ambient ones (motes, fireflies, weather, bubbles) need the option
 * above 1.
 */
void FirstPersonView::updateParticles()
{
	// Seconds since the last frame, at most a tenth of a second (after a pause the particles
	// don't jump all at once), and none on the very first frame.
	const Uint32 now = SDL_GetTicks();
	const float elapsedSeconds = _particleLastTick ? std::min<Uint32>(100, now - _particleLastTick) / 1000.0f : 0.0f;
	_particleLastTick = now;
	if (!_particlesOn || Options::fpsParticles == 0)
	{
		_particles.clear();
		if (_particlesOn || _iso)
		{
			updateFlares(elapsedSeconds); // flares still fly and shine without their particles (and in 3DIso, which has none)
		}
		// The shots and new explosions, with every particle they'd add dropped.
		_particles.setAccepting(false);
		followShots();
		spawnExplosionEffects();
		spawnPartnerEffects();
		_particles.setAccepting(true);
		return;
	}
	// Move what's there, then add what this frame brings: the battle's effects (shots,
	// explosions, fire), dual wield's second round, the UFO devices and lamps, the UFOs' aura
	// (the UFO lights option), and the air.
	// (the pieces of a body blown apart meet the world as the view builds it: setting "Obliteration"; beyond the map's
	// edge there are no voxels, only the flat ground, and nothing falls through the map's bottom)
	const int mapWidth = _save->getMapSizeX() * 16, mapLength = _save->getMapSizeY() * 16;
	// (setting "Gore": the drops of its blood stain what they meet, see addGore)
	int cloudBudget = 2; // Several hundred drops may arrive in the same frame.
	_particles.update(elapsedSeconds, [this, mapWidth, mapLength](int x, int y, int z) {
		if (z < 0) return true;
		if (x < 0 || y < 0 || x >= mapWidth || y >= mapLength) return z < (int)GroundTop;
		return solidVoxel(x, y, z);
	}, [this, &cloudBudget](FirstPersonParticles::Particle &drop, const float at[3], int face) {
		settleDrop(drop, at, face, cloudBudget);
	});
	updateFlares(elapsedSeconds);
	spawnBattleEffects(elapsedSeconds);
	spawnPartnerEffects();
	spawnDevices(elapsedSeconds);
	if (_ufoLightsOn)
	{
		spawnUfoAura(elapsedSeconds);
	}
	if (Options::fpsLiftBeams && Options::fpsParticles > 0)
	{
		spawnLiftBeams(elapsedSeconds);
	}
	if (Options::fpsParticles > 1)
	{
		spawnAmbient(elapsedSeconds);
	}
}

/**
 * Draws the particles: square dots (bigger up close, with the corners rounded off), rings for
 * bubbles up close, or streaks for rain, all depth-tested against the scene. Self-lit ones
 * (GLOW, BLINK, MOTE) darken as they age and feed the bloom; the rest (LIT, BUBBLE) are lit by the
 * battlescape light where they are.
 */
void FirstPersonView::drawParticles()
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	const int width = getWidth(), height = getHeight();
	const double focalLength = focalPixels(); // in pixels
	for (const auto &particle : _particles.all())
	{
		// The smoke's wisps are drawn with the smoke, see-through (see drawSeeThroughSmoke).
		if (particle.kind == P::WISP)
		{
			continue;
		}
		// Where it is on the screen (skip it if it's behind the camera or off the screen).
		double world[3] = { particle.pos[0], particle.pos[1], particle.pos[2] };
		if (particle.kind == P::BUBBLE)
		{
			// A bubble wobbles from side to side as it rises.
			const float phase = particle.age * 5.0f + particle.pos[0] * 0.7f + particle.pos[1] * 0.3f;
			world[0] += std::sin(phase) * 0.9;
			world[1] += std::cos(phase * 0.8f) * 0.9;
		}
		// A piece of a body is a cube resting on its underside (its point is where it meets the floor): drawn half its
		// edge higher, at the depth of its front face (half its edge nearer), so the floor before it doesn't hide its foot.
		const double chunkHalf = particle.kind == P::CHUNK ? particle.size * 0.06 : 0.0; // (a size of 8 is about a voxel)
		world[2] += chunkHalf;
		const int margin = particle.kind == P::CHUNK ? ChunkPixelsMost : 4; // (how far off the screen its middle may be, pixels)
		double screenX, screenY, depth;
		if (!projectToScreen(world, screenX, screenY, depth)
			|| screenX < -margin || screenY < -margin || screenX >= width + margin || screenY >= height + margin)
		{
			continue;
		}
		depth = std::max(0.5, depth - chunkHalf);
		// (3DIso: not where the map draws a level above the particle's, see isoAboveLevel)
		const int isoLevel = _iso ? isoLevelOf(world[2]) : -1;
		// A piece of a body chars as it flies, as the map burns a unit beyond its overkill over its fall (UnitSprite's
		// burn, BurnShade): darker, down to the darkest of its own colour (the map's black, piece after piece, was a
		// cloud of black squares), and gone, as the map's darkest pixels of it, once its own shade and the burn pass 26.
		Uint8 baseColor = particle.color;
		if (particle.kind == P::CHUNK && particle.burn > 0)
		{
			const int charred = (particle.color & 15) + (int)std::lround(particle.burn * std::min(1.0f, particle.age / ChunkBurnSeconds));
			if (charred > 26) continue;
			baseColor = _bloodColorFlags[particle.color] ? bloodShaded(particle.color, charred - (particle.color & 15))
				: (Uint8)((particle.color & 0xF0) | std::min(15, charred));
		}
		// Its shade (0 brightest .. 15 darkest within its colour group).
		const float fade = particle.age / particle.life; // how far through its life: 0 new .. 1 gone
		int shade;
		if (particle.kind == P::LIT || particle.kind == P::BUBBLE || particle.kind == P::CHUNK)
		{
			// Lit by the light where it is; an effect's particle (smoke, debris) also darkens
			// as it ages. Bubbles and specks in the water catch and scatter what light there
			// is: shade them less.
			const float scatter = particle.kind == P::BUBBLE ? 0.3f : (_colors.underwater && particle.group == P::WEATHER ? 0.45f : 1.0f);
			// (a piece of a body keeps its colour as it lies: it is no smoke thinning out)
			shade = (int)(std::clamp(lightAt(particle.pos[0], particle.pos[1], particle.pos[2]), 0.0f, 15.0f) * scatter
				+ (particle.group == P::EFFECT && particle.kind != P::CHUNK ? fade * 4.0f : 0.0f));
		}
		else
		{
			// Self-lit: it darkens as it ages (a mote of a UFO's aura fades in over the first 10%
			// of its life and out over the last 40%, and stays bright between). A blinking one
			// fades softly up and down (its own rhythm, from where it is: under once a second,
			// eased, never a hard on and off) and is left out while it is at its dimmest.
			shade = particle.kind == P::MOTE ? (int)(std::max(std::max(0.0f, 0.1f - fade) * 60.0f, std::max(0.0f, fade - 0.6f) * 15.0f))
				: (int)(fade * 6.0f);
			if (particle.kind == P::BLINK)
			{
				const float pulse = 0.5f + 0.5f * std::sin(particle.age * 5.0f + particle.pos[0]); // 0 dim .. 1 bright
				if (pulse < 0.15f) continue;
				shade += (int)((1.0f - pulse) * 5.0f);
			}
		}
		const Uint8 color = _bloodColorFlags[particle.color] ? bloodShaded(baseColor, shade) : shadeColor(baseColor, shade); // (blood within its run of shades, see bloodShaded)
		if (particle.kind == P::STREAK)
		{
			// A streak (rain): a line from the particle back to where it was 0.03 seconds ago.
			const double tail[3] = { particle.pos[0] - particle.vel[0] * 0.03, particle.pos[1] - particle.vel[1] * 0.03,
				particle.pos[2] - particle.vel[2] * 0.03 };
			double tailX, tailY, tailDepth;
			if (!projectToScreen(tail, tailX, tailY, tailDepth)) continue;
			const int steps = std::max(1, (int)std::max(std::abs(tailX - screenX), std::abs(tailY - screenY)));
			if (_gpuRecording)
			{
				// (A line a pixel thick at the particle's depth all along, the glow left as it is.)
				gpuRecordLine(screenX, screenY, depth, tailX, tailY, depth, steps, color, 1, 1.0f, 0.0f, false, false, true, true);
				if (_gpuRecordOnly) continue;
			}
			for (int step = 0; step <= steps; ++step)
			{
				const int x = (int)(screenX + (tailX - screenX) * step / steps), y = (int)(screenY + (tailY - screenY) * step / steps);
				if (x < 0 || y < 0 || x >= width || y >= height || depth >= _depthBuffer[y * width + x] || isoAboveLevel((size_t)y * width + x, isoLevel)) continue;
				*getRaw(x, y) = color;
			}
			continue;
		}
		if (particle.kind == P::FLAME)
		{
			// A tongue of flame (a burning voxel body's): a disc of the fire's colours, hotter in its middle, its edge
			// ragged; it shines (blooms) and hides nothing behind it from later drawing (no depth written).
			// (a tongue: half again as tall as wide; yellow and orange at first, red at the end, white-hot only in the
			// middle of a young one, which alone blooms: a fire all in bloom was a white ball hiding the unit)
			const double radius = std::clamp(particle.size * focalLength / depth * 0.4 * (1.0 - 0.6 * fade), 1.0, 32.0), tall = radius * 1.5;
			const int stage = std::min(3, 1 + (int)(fade * 3.0f));
			const Uint8 rim = _colors.fire[stage], core = _colors.fire[stage - 1];
			if (_gpuRecording)
			{
				// (GitHub issue #186, "new fire effect only triggers on CPU": the tongues were never handed to the GPU renderer)
				gpuRecordDisc(screenX, screenY, radius, depth, (float)FlameNearer, rim, core, core, 0.4f, 0.4f, 8 | (fade < 0.4f ? 1 : 0));
				if (_gpuRecordOnly) continue;
			}
			for (int y = (int)(screenY - tall); y <= (int)(screenY + tall); ++y)
			{
				for (int x = (int)(screenX - radius); x <= (int)(screenX + radius); ++x)
				{
					// (it starts on the body's surface: it licks in front of it, FlameNearer voxels nearer)
					if (x < 0 || y < 0 || x >= width || y >= height || depth - FlameNearer >= _depthBuffer[y * width + x] || isoAboveLevel((size_t)y * width + x, isoLevel)) continue;
					const double distance = std::hypot((x + 0.5 - screenX) / radius, (y + 0.5 - screenY) / tall);
					if (distance > 1.0 || (distance > 0.6 && dither(x, y) < (distance - 0.6) * 2.5)) continue;
					const bool hot = distance < 0.4;
					*getRaw(x, y) = hot ? core : rim;
					if (hot && fade < 0.4f) _glowMask[y * width + x] = 1;
				}
			}
			continue;
		}
		// Its size on the screen in pixels: its size at one tile's distance, shrinking with
		// distance (bubbles are drawn a bit bigger, up to 9 pixels; the rest up to 6; a piece of a
		// body as big as it is, a square of its voxels, up to ChunkPixelsMost).
		const int dotSize = std::clamp((int)std::lround(particle.size * focalLength / depth * (particle.kind == P::BUBBLE ? 0.18 : 0.12)),
			1, particle.kind == P::BUBBLE ? 9 : particle.kind == P::CHUNK ? ChunkPixelsMost : 6);
		if (particle.kind == P::BUBBLE && dotSize >= 3)
		{
			// A bubble up close: a ring with a glint on its upper left.
			const double ringRadius = dotSize * 0.5;
			if (_gpuRecording)
			{
				gpuRecordDisc(screenX, screenY, ringRadius, depth, 0.0f, color, color, color, 0.0f, 0.0f, 2 | 4);
				gpuRecordDot((int)(screenX - ringRadius * 0.35), (int)(screenY - ringRadius * 0.35), 1, 1, depth, shadeColor(particle.color, std::max(0, shade - 3)), 0);
				if (_gpuRecordOnly) continue;
			}
			for (int y = (int)(screenY - ringRadius) - 1; y <= (int)(screenY + ringRadius) + 1; ++y)
			{
				for (int x = (int)(screenX - ringRadius) - 1; x <= (int)(screenX + ringRadius) + 1; ++x)
				{
					if (x < 0 || y < 0 || x >= width || y >= height || depth >= _depthBuffer[y * width + x] || isoAboveLevel((size_t)y * width + x, isoLevel)) continue;
					// Only the pixels whose centres lie within a pixel of the ring's edge.
					const double distance = std::sqrt((x + 0.5 - screenX) * (x + 0.5 - screenX)
						+ (y + 0.5 - screenY) * (y + 0.5 - screenY));
					if (distance <= ringRadius && distance > ringRadius - 1.0)
					{
						*getRaw(x, y) = color;
					}
				}
			}
			// The glint: one pixel three shades brighter, up and left of the centre.
			const int glintX = (int)(screenX - ringRadius * 0.35), glintY = (int)(screenY - ringRadius * 0.35);
			if (glintX >= 0 && glintY >= 0 && glintX < width && glintY < height && depth < _depthBuffer[glintY * width + glintX] && !isoAboveLevel((size_t)glintY * width + glintX, isoLevel))
			{
				*getRaw(glintX, glintY) = shadeColor(particle.color, std::max(0, shade - 3));
			}
			continue;
		}
		// Anything else: a square dot centred on the particle (its corners rounded off; a piece of a body's kept: a cube).
		const int left = (int)screenX - dotSize / 2, top = (int)screenY - dotSize / 2;
		const bool rounded = dotSize >= 3 && particle.kind != P::CHUNK;
		if (_gpuRecording)
		{
			gpuRecordDot(left, top, dotSize, dotSize, depth, color, (particle.kind == P::GLOW || particle.kind == P::BLINK || particle.kind == P::MOTE ? 1 : 0) | (rounded ? 4 : 0));
			if (_gpuRecordOnly) continue;
		}
		for (int y = top; y < top + dotSize; ++y)
		{
			for (int x = left; x < left + dotSize; ++x)
			{
				// Round off the corners (of a dot 3 pixels or more across).
				if (rounded && (x == left || x == left + dotSize - 1) && (y == top || y == top + dotSize - 1)) continue;
				if (x < 0 || y < 0 || x >= width || y >= height || depth >= _depthBuffer[y * width + x] || isoAboveLevel((size_t)y * width + x, isoLevel)) continue;
				*getRaw(x, y) = color;
				if (particle.kind == P::GLOW || particle.kind == P::BLINK || particle.kind == P::MOTE) _glowMask[y * width + x] = 1; // sparks, embers and motes bloom too
			}
		}
	}
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
