#pragma once
/*
 * Copyright 2026 OpenXcom3D Developers.
 *
 * This file is part of OpenXcom3D, an add-on to OpenXcom.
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
#include <SDL.h>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace OpenXcom
{

class Game;
class BattleUnit;
class Unit;
class Surface;

/**
 * Setting "Kill feed" (a player's pull request, GitHub #314, by tapahob; the owner: "include it ... an on off setting", off by
 * default): the battle's latest kills and knockouts in the screen's top right corner, as a shooter shows them, on the map, in
 * first person and in 3DIso. A kill: who struck, the weapon's inventory picture turned on its side, who fell; a knockout: a gold
 * "z z" between the names; a death with no one to blame: its cause's sign and who fell (bleeding, fire, a blast, smoke, acid,
 * else a skull). Friends' names blue, enemies' red, the rest grey. Only what the squad can know: a fall of one of ours or in sight,
 * its striker named only when ours or in sight. The newest FeedRowsMost, each FeedRowSeconds on the screen; for the battle only.
 * One for each battle (FirstPersonMode's).
 */
class FirstPersonKillFeed
{
public:
	/// What killed a unit no one is blamed for (see noteCause).
	enum Cause { CauseNone, CauseBleeding, CauseFire, CauseExplosion, CauseSmoke, CauseAcid, CauseOther };
	explicit FirstPersonKillFeed(Game *game);
	~FirstPersonKillFeed();
	/// Notes what took a unit's health to nothing (CauseNone: someone's hit, see FirstPerson::noteHealthDamage).
	void noteCause(int unitId, Cause cause);
	/// A unit killed or knocked out (BattlescapeGame::checkForCasualties, see FirstPerson::casualty), if the squad can know of it.
	void record(const BattleUnit *attacker, const BattleUnit &victim, const std::string &weapon, bool stunned, bool terrainBlast, bool everything);
	/// Draws the rows into the screen's top right corner, `rightMargin` pixels from its right edge.
	void blit(SDL_Surface *screen, const SDL_Color *palette, int rightMargin, int below = 0);
private:
	struct Row
	{
		std::string attacker, victim, weapon;
		Uint32 attackerRgb = 0, victimRgb = 0;
		bool stunned = false;
		Cause cause = CauseNone;
		std::unique_ptr<Surface> image;
		int screenWidth = 0;
		Uint32 paletteKey = 0, born = 0;
	};
	Game *_game;
	std::deque<Row> _rows;
	std::set<int> _reported;      // the units whose deaths are in the feed already (a knockout and its death are two rows)
	std::map<int, Cause> _causes; // what killed each unit no one is blamed for (see noteCause)
	std::map<std::pair<std::string, std::string>, std::vector<const Unit*>> _looks; // every unit rule by its race and its look (see seenName)
	/// A unit's name's colour: its side's.
	Uint32 nameRgb(const BattleUnit *unit) const;
	/// What the feed calls a unit: what one can tell of it by its look.
	std::string seenName(const BattleUnit *unit, bool everything);
	/// Draws a row's picture, `width` the screen's room for it.
	void renderRow(Row &row, int width, const SDL_Color *palette, Uint32 paletteKey);
};

}
