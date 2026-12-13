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
 * FirstPersonQuickDeaths.cpp: setting "Quick deaths": a unit killed or knocked out is down at once
 * for the battle, and its fall plays on its own, in 3D and on the map, several at once. And a unit
 * going down in the air comes down to the ground in 3D, falling (GitHub issue #62).
 */
#include "FirstPersonApi.h"
#include <algorithm>
#include <vector>
#include <SDL.h>
#include "FirstPersonMode.h"
#include "FirstPersonViewShared.h"
#include "../Battlescape/TileEngine.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"

namespace OpenXcom
{
namespace FirstPerson
{

namespace
{

/**
 * A fall under way: the unit, the battle it's in, when it went down, and the tiles it lay on
 * (its north-west corner and its size: 1, or 2 for a big unit).
 */
struct QuickFall
{
	const SavedBattleGame *save;
	BattleUnit *unit;
	Uint32 start;
	Position corner;
	int size;
};

/**
 * The falls under way (a few at most: they last a fraction of a second).
 * @return The list.
 */
std::vector<QuickFall> &quickFalls()
{
	static std::vector<QuickFall> falls;
	return falls;
}

/**
 * A body coming down from the air (see noteAirFall): the unit, its battle, when it went down (when it was struck,
 * until its fall begins: see startAirFall), whether its fall has begun, the tile it hovered over, its feet's height
 * then and where it lands (voxels), and the tile it lands on.
 */
struct AirFall
{
	const SavedBattleGame *save;
	const BattleUnit *unit;
	Uint32 start;
	bool falling;
	Position from;
	double fromZ, landZ;
	Position landTile;
};

/**
 * The falls from the air under way (a few at most: they last a second or so).
 * @return The list.
 */
std::vector<AirFall> &airFalls()
{
	static std::vector<AirFall> falls;
	return falls;
}

// #336. Use the ground item's ID, not the unit or a cached sprite. A large
// body can split into parts and a carrier can pick one up during the fall.
struct BodyDrop
{
	const SavedBattleGame *save;
	int item;
	Position landing;
	Uint32 start;
	double height;

	double lift(Uint32 now) const
	{
		const double seconds = (now - start) / 1000.0;
		return std::max(0.0, height - 0.5 * AirFallGravity * seconds * seconds);
	}
};
std::vector<BodyDrop> bodyDrops;

/**
 * How far a body coming down from the air has dropped by now, in voxels: by gravity (AirFallGravity
 * voxels a second a second, about half a second a level), from when it went down.
 * @param fall The fall.
 * @param now The time (SDL ticks).
 * @return The drop.
 */
double airFallDropped(const AirFall &fall, Uint32 now)
{
	// (Struck but not going down yet, the game turning it to the screen first: it hovers still. One the game never
	// sent down is taken as landed after AirFallWait, so nothing waits for it for ever.)
	if (!fall.falling) return now - fall.start >= AirFallWait ? fall.fromZ - fall.landZ : 0.0;
	const double seconds = (now - fall.start) / 1000.0;
	return 0.5 * AirFallGravity * seconds * seconds;
}

/**
 * Is a fall surely over by now, without looking at its unit (it may be gone with its battle)?
 * No armor has more than QuickFallMaxFrames frames of falling.
 * @param fall The fall.
 * @param now The time (SDL ticks).
 * @return True if it's over.
 */
bool surelyOver(const QuickFall &fall, Uint32 now)
{
	return now - fall.start >= (Uint32)QuickFallMaxFrames * QuickFallFrameTime;
}

}

/**
 * Setting "Quick deaths" (a player's report, GitHub issue #40: deaths that don't hold up an auto
 * fire, several at once, "like doomguy chaingunning down zombies"): on, and the mod's 3D view in
 * the battle (the battle's rule, in 3D and on the map).
 * @param state The battle's screen.
 * @return True if deaths are quick.
 */
bool quickDeaths(BattlescapeState *state)
{
	return FirstPersonMode::quickDeaths(state);
}

/**
 * Notes a unit going down quickly (setting "Quick deaths"): it's down at once for the battle,
 * and its fall plays from now on (see quickFallPhase). Called as the game takes it out, before
 * it leaves its tile (UnitDieBState).
 * @param save The battle.
 * @param unit The unit.
 */
void noteQuickFall(const SavedBattleGame *save, BattleUnit *unit)
{
	const Uint32 now = SDL_GetTicks();
	std::vector<QuickFall> &falls = quickFalls();
	falls.erase(std::remove_if(falls.begin(), falls.end(), [&](const QuickFall &fall) { return surelyOver(fall, now) || fall.unit == unit; }), falls.end());
	falls.push_back({ save, unit, now, unit->getPosition(), unit->getArmor()->getSize() });
}

/**
 * Forgets the falls under way (setting "Quick deaths"): a battle is starting (or loaded), and its
 * units are new ones, which may even sit where the last battle's were in memory. Called as the
 * battle's 3D view is created (FirstPersonMode).
 */
void clearQuickFalls()
{
	quickFalls().clear();
}

/**
 * How far a unit's quick fall is (setting "Quick deaths"): the frame of its fall to draw, the
 * game's own fall frames at its own pace (QuickFallFrameTime each), with no turn to face the
 * screen first.
 * @param unit The unit.
 * @return The frame (0 to its armor's death frames less one), or -1 if it isn't falling (never
 *   went down quickly, the fall is over, or it's no longer down: woken, or turned into another
 *   unit, a zombie, which stands there instead). It falls from the moment it's down, still on its
 *   tile for a moment (the game draws a unit down there as nothing) and after it has left it.
 */
int quickFallPhase(const BattleUnit *unit)
{
	const Uint32 now = SDL_GetTicks();
	for (const QuickFall &fall : quickFalls())
	{
		if (fall.unit != unit || surelyOver(fall, now))
		{
			continue;
		}
		const int frame = (int)((now - fall.start) / QuickFallFrameTime);
		const bool down = (unit->getStatus() == STATUS_DEAD || unit->getStatus() == STATUS_UNCONSCIOUS) && !unit->getAlreadyRespawned();
		return down && frame < std::max(1, unit->getArmor()->getDeathFrames()) ? frame : -1;
	}
	return -1;
}

/**
 * How far a unit's quick fall has come (setting "Quick deaths"), smoothly: for a voxel body tipping over (setting
 * "Voxel units").
 * @param unit The unit.
 * @return 0 as it goes down to 1 when its fall frames are over, or -1 if it isn't falling (see quickFallPhase).
 */
double quickFallProgress(const BattleUnit *unit)
{
	const Uint32 now = SDL_GetTicks();
	for (const QuickFall &fall : quickFalls())
	{
		if (fall.unit != unit || surelyOver(fall, now))
		{
			continue;
		}
		const bool down = (unit->getStatus() == STATUS_DEAD || unit->getStatus() == STATUS_UNCONSCIOUS) && !unit->getAlreadyRespawned();
		const double length = std::max(1, unit->getArmor()->getDeathFrames()) * (double)QuickFallFrameTime;
		return down ? std::min(1.0, (now - fall.start) / length) : -1.0;
	}
	return -1.0;
}

/**
 * The unit whose quick fall is playing on this tile (setting "Quick deaths"): the map and the 3D
 * view draw it there, falling, and keep the body and items on the tile back until it's down.
 * @param save The battle.
 * @param tile The tile.
 * @return The unit, or null.
 */
BattleUnit *quickFallOn(const SavedBattleGame *save, const Tile *tile)
{
	if (quickFalls().empty() || !tile)
	{
		return nullptr;
	}
	const Uint32 now = SDL_GetTicks();
	const Position position = tile->getPosition();
	for (const QuickFall &fall : quickFalls())
	{
		const bool onIt = position.z == fall.corner.z && position.x >= fall.corner.x && position.y >= fall.corner.y
			&& position.x < fall.corner.x + fall.size && position.y < fall.corner.y + fall.size;
		if (fall.save == save && onIt && !surelyOver(fall, now) && quickFallPhase(fall.unit) >= 0)
		{
			return fall.unit;
		}
	}
	return nullptr;
}

/**
 * Notes a unit going down as it hovers over no floor (a player, GitHub issue #62: flying units
 * "instantly teleport down. I think it would be more aesthetic if they instead spawn in the tile
 * they are, and plummet to ground"; the owner: falling with gravity, a unit blowing up as it dies
 * the same, its wreck falling after the blast): the 3D view draws it coming down to the ground
 * below (see airFallHeight), its fall frames playing, and holds its body there back until it
 * lands (airFallLandsOn); the game has it on the ground at once and waits for nothing. Called as
 * the game takes it out (UnitDieBState).
 * @param save The battle.
 * @param unit The unit.
 */
void noteAirFall(const SavedBattleGame *save, BattleUnit *unit)
{
	const Tile *tile = unit->getTile();
	if (!unit->isFloating() || !tile || !tile->hasNoFloor(save))
	{
		return;
	}
	// Where it lands: on the first tile below with a floor (the lowest level has one anyway).
	const Position from = unit->getPosition();
	Position land = from;
	const Tile *landTile = nullptr;
	while (land.z > 0)
	{
		--land.z;
		landTile = save->getTile(land);
		if (landTile && !landTile->hasNoFloor(save)) break;
	}
	const double fromZ = from.z * 24.0, landZ = land.z * 24.0 - (landTile ? landTile->getTerrainLevel() : 0);
	if (fromZ - landZ <= 0.0)
	{
		return;
	}
	const Uint32 now = SDL_GetTicks();
	std::vector<AirFall> &falls = airFalls();
	falls.erase(std::remove_if(falls.begin(), falls.end(), [&](const AirFall &fall) { return fall.unit == unit || airFallDropped(fall, now) >= fall.fromZ - fall.landZ; }), falls.end());
	falls.push_back({ save, unit, now, false, from, fromZ, landZ, land });
}

/**
 * A unit noted as going down in the air (see noteAirFall) starts to fall now: the game has turned it to the screen
 * and starts its collapse. Its fall is timed from here: timed from when it was struck, a unit that had to turn first
 * (one step for each eighth of a turn, a Floater facing the soldier seven) had landed before it was drawn going down,
 * and was on the ground at once (a player, GitHub issue #187: "it does the old teleport to floor effect").
 * @param unit The unit.
 */
void startAirFall(const BattleUnit *unit)
{
	for (AirFall &fall : airFalls())
	{
		if (fall.unit == unit && !fall.falling)
		{
			fall.start = SDL_GetTicks();
			fall.falling = true;
		}
	}
}

/**
 * Forgets the falls from the air under way: a battle is starting (or loaded), its units new ones.
 * Called as the battle's 3D view is created (FirstPersonMode).
 */
void clearAirFalls()
{
	airFalls().clear();
	bodyDrops.clear();
}

// Blasts already check both tiles. A direct hit or a fire only checked its
// own tile, even when a full-height object supported a pile one level up.
void settlePileAbove(SavedBattleGame *save, Tile *tile)
{
	Tile *above = save->getAboveTile(tile);
	if (above && !above->getInventory()->empty() && save->getMod()->getFirstPerson().isEnabled() && above->hasNoFloor(save))
		save->getTileEngine()->applyGravity(above);
}

void noteBodyDrop(const SavedBattleGame *save, const BattleItem *item, const Tile *from, const Tile *to)
{
	if (!save->getMod()->getFirstPerson().isEnabled() || !item->getUnit() || !item->getUnit()->isOut()) return;
	const Uint32 now = SDL_GetTicks();
	// A falling flyer has its own animation. Other bodies can land on the same tile.
	for (const AirFall &fall : airFalls())
	{
		if (fall.save == save && fall.unit == item->getUnit() && airFallDropped(fall, now) < fall.fromZ - fall.landZ) return;
	}
	const double height = (from->getPosition().z - to->getPosition().z) * Position::TileZ
		- from->getTerrainLevel() + to->getTerrainLevel();
	if (height <= 0.0) return;
	for (BodyDrop &drop : bodyDrops)
	{
		if (drop.save != save || drop.item != item->getId()) continue;
		if (drop.landing == from->getPosition() && drop.lift(now) > 0.0)
		{
			// A second floor gave way. Continue from the same height and speed.
			drop.height += height;
			drop.landing = to->getPosition();
			return;
		}
		drop = { save, item->getId(), to->getPosition(), now, height };
		return;
	}
	bodyDrops.push_back({ save, item->getId(), to->getPosition(), now, height });
}

double bodyDropLift(const SavedBattleGame *save, const BattleItem *item)
{
	if (bodyDrops.empty() || !item || !item->getUnit() || !item->getTile()) return 0.0;
	const Uint32 now = SDL_GetTicks();
	bodyDrops.erase(std::remove_if(bodyDrops.begin(), bodyDrops.end(),
		[now](const BodyDrop &drop) { return drop.lift(now) <= 0.0; }), bodyDrops.end());
	for (const BodyDrop &drop : bodyDrops)
	{
		if (drop.save == save && drop.item == item->getId() && drop.landing == item->getTile()->getPosition()) return drop.lift(now);
	}
	return 0.0;
}

/**
 * Where a unit coming down from the air is now (see noteAirFall): over the tile it hovered over,
 * its feet that much lower (airFallDropped), until they reach the ground. Not one that's up again
 * (woken, or turned into another unit) or has landed.
 * @param unit The unit.
 * @param tile Set to its tile (x and y; z the level it fell from).
 * @param feetZ Set to its feet's height, in voxels.
 * @return True while it falls.
 */
bool airFallHeight(const BattleUnit *unit, Position &tile, double &feetZ)
{
	const Uint32 now = SDL_GetTicks();
	for (const AirFall &fall : airFalls())
	{
		if (fall.unit != unit) continue;
		const double dropped = airFallDropped(fall, now);
		const bool down = unit->getStatus() == STATUS_DEAD || unit->getStatus() == STATUS_UNCONSCIOUS || unit->getStatus() == STATUS_COLLAPSING;
		if (!down || unit->getAlreadyRespawned()) return false;
		// (Landed while the game still has it collapsing up where it hovered: it stays on the ground. Let go there, it
		// was drawn up at its tile again for the rest of its fall frames: a body that dropped, then rose.)
		const bool landed = dropped >= fall.fromZ - fall.landZ;
		if (landed && unit->getStatus() != STATUS_COLLAPSING) return false;
		tile = fall.from;
		feetZ = landed ? fall.landZ : fall.fromZ - dropped;
		return true;
	}
	return false;
}

/**
 * Whether a body coming down from the air lands on this tile and hasn't yet (see noteAirFall):
 * its corpse and what it dropped, which the game has there at once, are held back till it lands.
 * @param save The battle.
 * @param tile The tile.
 * @return True if so.
 */
bool airFallLandsOn(const SavedBattleGame *save, const Tile *tile)
{
	if (airFalls().empty() || !tile)
	{
		return false;
	}
	const Uint32 now = SDL_GetTicks();
	for (const AirFall &fall : airFalls())
	{
		if (fall.save == save && fall.landTile == tile->getPosition() && airFallDropped(fall, now) < fall.fromZ - fall.landZ) return true;
	}
	return false;
}

/**
 * Puts a unit in its quick fall's pose for drawing (the game draws a falling unit by its status
 * and fall frame, see UnitSprite): falling, at the frame quickFallPhase gives. Nothing for a unit
 * that isn't falling (or null).
 * @param unit The unit, or null.
 */
QuickFallPose::QuickFallPose(BattleUnit *unit) : QuickFallPose(unit, unit ? quickFallPhase(unit) : -1)
{
}

/**
 * Puts a unit in a fall's pose for drawing, at the frame given (a body coming down from the air
 * after its own fall frames: the last). Nothing for a negative frame or a null unit.
 * @param unit The unit, or null.
 * @param phase The frame of the fall (0 on), or -1 for none.
 */
QuickFallPose::QuickFallPose(BattleUnit *unit, int phase) : _unit(nullptr)
{
	if (!unit || phase < 0)
	{
		return;
	}
	_unit = unit;
	_unit->startFalling();
	for (int step = 0; step < phase; ++step)
	{
		_unit->keepFalling();
	}
}

/**
 * Puts the unit back as the battle has it: down, at the end of its fall (dead, or unconscious
 * with health left), as the game left it (BattleUnit::instaFalling).
 */
QuickFallPose::~QuickFallPose()
{
	if (_unit)
	{
		_unit->instaFalling();
	}
}

}
}
