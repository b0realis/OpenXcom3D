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
/*
 * Setting "Kill feed": the battle's latest kills and knockouts in the screen's top right corner (see FirstPersonKillFeed.h).
 * From a player's pull request (GitHub #314, by tapahob), its look and its pictures kept; built into the add-on as a setting.
 */
#include "FirstPersonKillFeed.h"
#include "../Engine/Game.h"
#include "../Engine/Language.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Interface/Text.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleItem.h"
#include "../Mod/Unit.h"
#include "../Savegame/BattleUnit.h"
#include <algorithm>
#include <climits>
#include <cmath>

namespace OpenXcom
{

namespace
{
/// The rows kept, newest last, and how long each stays on the screen (from when it is first drawn).
const size_t FeedRowsMost = 5;
const Uint32 FeedRowSeconds = 8;
/// The names' colours: friends', enemies' and the rest's (and the unknown striker's).
const Uint32 FeedFriendRgb = 0x66AEFF, FeedEnemyRgb = 0xFF6868, FeedNeutralRgb = 0xCBCBCB;
/// A row's ground, the knockout's "z z", the bleeding drop's, the flame's two colours, the fallback cross's.
const Uint32 FeedGroundRgb = 0x151920, FeedStunRgb = 0xFFDC54, FeedBloodRgb = 0xFF5050, FeedFlameRgb = 0xFF762B, FeedFlameCoreRgb = 0xFFDA53, FeedCrossRgb = 0xF0F0EF;
/// The rows' first one's top on the screen, the room for the icon, the padding inside a row, the gap between its parts.
const int FeedTop = 16, FeedIconRoom = 22, FeedPadding = 3, FeedGap = 3;

/// The palette's colour nearest a colour (never the see-through 0), weighted as the eye sees.
Uint8 nearestIndex(const SDL_Color *palette, Uint32 rgb)
{
	int best = 1, distance = INT_MAX;
	for (int i = 1; i < 256; ++i)
	{
		const int r = palette[i].r - (int)((rgb >> 16) & 255), g = palette[i].g - (int)((rgb >> 8) & 255), b = palette[i].b - (int)(rgb & 255);
		const int d = 2 * r * r + 3 * g * g + b * b;
		if (d < distance) { best = i; distance = d; }
	}
	return (Uint8)best;
}

/// A key for a palette's colours (a row is drawn again when the palette changes: night vision, a battle's environment).
Uint32 paletteKeyOf(const SDL_Color *palette)
{
	Uint32 key = 2166136261u;
	for (int i = 0; i < 256; ++i) key = (key ^ (Uint32)((palette[i].r << 16) | (palette[i].g << 8) | palette[i].b)) * 16777619u;
	return key;
}

/// A name drawn in a colour, keeping the font's own shades (its highlight and its outline: a flat colour fills the small glyphs' holes).
void paintName(Surface &row, Text &text, int x, int width, const SDL_Color *palette, Uint32 rgb)
{
	Uint8 shades[6] = {};
	for (int i = 1; i <= 5; ++i)
	{
		const int brightness = 100 - (i - 1) * 23;
		const Uint32 r = ((rgb >> 16) & 255) * brightness / 100, g = ((rgb >> 8) & 255) * brightness / 100, b = (rgb & 255) * brightness / 100;
		shades[i] = nearestIndex(palette, (r << 16) | (g << 8) | b);
	}
	text.draw();
	for (int y = 0; y < text.getHeight(); ++y)
		for (int col = 0; col < width; ++col)
			if (const Uint8 shade = text.getPixel(col, y)) row.setPixel(x + col, 1 + y, shades[std::min<int>(5, shade)]);
}

/// A knockout's sign: two stepped Zs, readable at the battlescape's smallest scale.
void paintStun(Surface &row, int center, Uint8 color)
{
	const int y = row.getHeight() / 2;
	for (int i = 0; i < 2; ++i)
	{
		const int x = center - 6 + 8 * i, top = y - 1 - 2 * i, size = 5 - i;
		row.drawLine(x, top, x + size, top, color);
		row.drawLine(x + size, top, x, top + size, color);
		row.drawLine(x, top + size, x + size, top + size, color);
	}
}

/// Turn the inventory silhouette clockwise so the top points right. Hand sprites
/// can be foreshortened. Sample solid pixels to preserve thin details at feed size.
void paintIcon(Surface &row, const Surface *sprite, int x, int room, Uint8 fallbackColor, const RuleItem *item, const RuleFirstPerson &rules)
{
	int left = sprite ? sprite->getWidth() : 0, top = sprite ? sprite->getHeight() : 0, right = -1, bottom = -1;
	long long sumX = 0, pixels = 0;
	if (sprite)
	{
		for (int sy = 0; sy < sprite->getHeight(); ++sy)
			for (int sx = 0; sx < sprite->getWidth(); ++sx)
				if (sprite->getPixel(sx, sy))
				{
					sumX += sx;
					++pixels;
					left = std::min(left, sx); right = std::max(right, sx);
					top = std::min(top, sy); bottom = std::max(bottom, sy);
				}
	}
	const int cy = row.getHeight() / 2;
	if (right < left)
	{
		const int cx = x + room / 2;
		row.drawLine(cx - 3, cy - 3, cx + 3, cy + 3, fallbackColor);
		row.drawLine(cx - 3, cy + 3, cx + 3, cy - 3, fallbackColor);
		return;
	}
	const int sw = right - left + 1, sh = bottom - top + 1;
	// #398. As in the hand view, the grip extends farther from the centre
	// of mass. Ignore half-pixel variations on nearly symmetric sprites.
	// Reflect only across the barrel so the muzzle still points right.
	bool gripLeft = false;
	if (item && item->getBattleType() == BT_FIREARM)
	{
		const auto *look = rules.getItemLook(item->getType());
		const int underside = look ? look->underside : 0;
		gripLeft = underside == 1 || (!underside && sh > sw && 2 * sumX > (left + right + 1) * pixels);
	}
	const int iw = sh, ih = sw; // (turned: the picture's top left pixel is the icon's top right)
	const double scale = std::min((double)room / iw, (double)(row.getHeight() - 2) / ih);
	const int w = std::max(1, (int)std::lround(iw * scale)), h = std::max(1, (int)std::lround(ih * scale));
	const int originX = x + (room - w) / 2, originY = (row.getHeight() - h) / 2;
	for (int dy = 0; dy < h; ++dy)
	{
		const int v0 = dy * ih / h, v1 = std::max(v0 + 1, (dy + 1) * ih / h);
		for (int dx = 0; dx < w; ++dx)
		{
			const int u0 = dx * iw / w, u1 = std::max(u0 + 1, (dx + 1) * iw / w);
			int bestDistance = INT_MAX;
			Uint8 ink = 0;
			for (int v = v0; v < v1; ++v)
				for (int u = u0; u < u1; ++u)
				{
					const Uint8 pixel = sprite->getPixel(gripLeft ? right - v : left + v, bottom - u);
					const int du = 2 * u - (u0 + u1 - 1), dv = 2 * v - (v0 + v1 - 1), distance = du * du + dv * dv;
					if (pixel && distance < bestDistance) { bestDistance = distance; ink = pixel; }
				}
			if (ink) row.setPixel(originX + dx, originY + dy, ink);
		}
	}
}

/// A seven-by-seven sign ('*' drawn) at a row's icon place.
void paintSign(Surface &row, const char *mask, int iconX, Uint8 ink)
{
	for (int y = 0; y < 7; ++y)
		for (int x = 0; x < 7; ++x)
			if (mask[7 * y + x] == '*') row.setPixel(iconX + FeedIconRoom / 2 - 3 + x, row.getHeight() / 2 - 3 + y, ink);
}
}

FirstPersonKillFeed::FirstPersonKillFeed(Game *game) : _game(game)
{
}

FirstPersonKillFeed::~FirstPersonKillFeed() = default;

/**
 * Notes what took a unit's health to nothing: a hit no one struck (fire on its tile, a blast of the terrain, smoke, acid), or
 * CauseNone for someone's (BattleUnit::damage, see FirstPerson::noteHealthDamage), or as its turn began (bleeding, fire: see
 * FirstPerson::diedAsTurnBegan).
 * @param unitId The unit's id.
 * @param cause The cause.
 */
void FirstPersonKillFeed::noteCause(int unitId, Cause cause)
{
	_causes[unitId] = cause;
}

/**
 * A unit's name's colour: its side's (an unknown striker's the neutral grey).
 */
Uint32 FirstPersonKillFeed::nameRgb(const BattleUnit *unit) const
{
	if (!unit) return FeedNeutralRgb;
	switch (unit->getFaction())
	{
	case FACTION_PLAYER: return FeedFriendRgb;
	case FACTION_HOSTILE: return FeedEnemyRgb;
	default: return FeedNeutralRgb;
	}
}

/**
 * A unit killed or knocked out (see FirstPerson::casualty): a row for it, the oldest gone past FeedRowsMost. A death only once
 * (a knockout first, then its death, are two rows). With no one to blame, its cause's sign (see noteCause): a blast of the
 * terrain's an explosion's, none known a skull's. Only what the squad can know, as the game tells it (the pull request listed
 * every death on the map, an unseen alien's kill of a civilian in the aliens' hidden turn too): a fall of one of ours or of a
 * unit in sight; its striker named, and the weapon shown, only when ours or in sight, else "Unknown" (the debug mode: all).
 * @param attacker Who struck it (null: no one).
 * @param victim The unit.
 * @param weapon The weapon's (or its ammunition's) item type, its icon.
 * @param stunned Knocked out, not killed.
 * @param terrainBlast No one's blast of the terrain took it.
 * @param everything Every fall told, seen or not (the game's debug mode).
 */
void FirstPersonKillFeed::record(const BattleUnit *attacker, const BattleUnit &victim, const std::string &weapon, bool stunned, bool terrainBlast, bool everything)
{
	auto ours = [](const BattleUnit *unit) { return unit && (unit->getFaction() == FACTION_PLAYER || unit->getOriginalFaction() == FACTION_PLAYER); };
	auto known = [&](const BattleUnit *unit) { return unit && (everything || ours(unit) || unit->getVisible()); };
	if (!known(&victim) || (!stunned && !_reported.insert(victim.getId()).second))
	{
		return;
	}
	const bool strikerKnown = known(attacker);
	Language *language = _game->getLanguage();
	Row row;
	if (!stunned)
	{
		const auto noted = _causes.find(victim.getId());
		row.cause = noted != _causes.end() ? noted->second : CauseNone;
		if (row.cause == CauseNone && terrainBlast) row.cause = CauseExplosion;
		if (row.cause == CauseNone && !attacker) row.cause = CauseOther;
	}
	if (row.cause == CauseNone) row.attacker = strikerKnown ? seenName(attacker, everything) : std::string(language->getString("STR_UNKNOWN"));
	row.victim = seenName(&victim, everything);
	row.weapon = strikerKnown ? weapon : std::string(); // (an unseen striker's weapon untold: the plain cross)
	row.stunned = stunned;
	row.attackerRgb = nameRgb(row.cause == CauseNone && strikerKnown ? attacker : nullptr);
	row.victimRgb = nameRgb(&victim);
	if (_rows.size() >= FeedRowsMost) _rows.pop_front();
	_rows.push_back(std::move(row));
}

/**
 * Use personal names for soldiers and localized unit types for civilians and allies.
 * Enemy ranks that share a race and sprite sheet stay hidden (#318) unless the
 * mod or debug mode reveals full names. Visually distinct types keep their names.
 * @param unit The unit.
 * @param everything The game's debug mode.
 * @return Its name for the feed.
 */
std::string FirstPersonKillFeed::seenName(const BattleUnit *unit, bool everything)
{
	Language *language = _game->getLanguage();
	const Unit *rules = unit->getUnitRules();
	if (!rules || unit->getType() == "SOLDIER") return unit->getName(language);

	// Civilians and allies often have a translated occupation or species under
	// a non-STR_ ID. BattleUnit::getName would only give their faction (#388).
	if (unit->getOriginalFaction() != FACTION_HOSTILE)
	{
		const std::string &type = rules->getType();
		const std::string name = language->getString(type);
		if (!name.empty() && name != type) return name;
		const std::string race = language->getString(rules->getRace());
		if (!race.empty() && race != rules->getRace()) return race;
		return language->getString("STR_UNKNOWN");
	}
	if (everything || unit->getFaction() == FACTION_PLAYER || rules->getShowFullNameInAlienInventory(_game->getMod()))
	{
		return unit->getName(language);
	}
	auto lookOf = [](const Unit *type) { return std::make_pair(type->getRace(), type->getArmor() ? type->getArmor()->getSpriteSheet() : std::string()); };
	auto ownName = [&](const Unit *type) { // (as BattleUnit::getName calls a unit of the type)
		return std::string(language->getString(type->getType().find("STR_") != std::string::npos ? type->getType() : type->getRace()));
	};
	if (_looks.empty())
	{
		for (const auto &type : _game->getMod()->getUnitsByType())
		{
			if (type.second) _looks[lookOf(type.second)].push_back(type.second);
		}
	}
	const auto alike = _looks.find(lookOf(rules));
	const std::string own = ownName(rules);
	if (alike == _looks.end()) return own;
	std::string shortest = own;
	bool calledAlike = true;
	for (const Unit *type : alike->second)
	{
		const std::string name = ownName(type);
		calledAlike = calledAlike && name == own;
		if (name.size() < shortest.size()) shortest = name;
	}
	if (calledAlike) return own;
	const std::string race = rules->getRace();
	const std::string raceName = race.empty() ? std::string() : std::string(language->getString(race));
	return raceName.empty() || raceName == race ? shortest : raceName;
}

/**
 * Draws a row's picture: on a dark ground the striker's name, the weapon's icon (or the knockout's or the cause's sign) and the
 * fallen's name, the names cut to fit `width`.
 */
void FirstPersonKillFeed::renderRow(Row &row, int width, const SDL_Color *palette, Uint32 paletteKey)
{
	Mod *mod = _game->getMod();
	// #370. Unknown attackers keep their identity and equipment hidden.
	const RuleItem *item = row.cause == CauseNone ? mod->getItem(row.weapon) : nullptr;
	const Surface *sprite = nullptr;
	if (item && item->getBigSprite() >= 0)
		if (SurfaceSet *inventory = mod->getSurfaceSet("BIGOBS.PCK", false))
			sprite = inventory->getFrame(item->getBigSprite());
	const int extra = row.stunned && sprite ? 16 : 0;
	const int budget = std::max(2, width - 8 - 2 * FeedPadding - 2 * FeedGap - FeedIconRoom - extra);
	Text attacker(budget, 16), victim(budget, 16);
	for (Text *label : { &attacker, &victim })
	{
		label->initText(mod->getFont("FONT_BIG"), mod->getFont("FONT_SMALL"), _game->getLanguage());
		label->setColor(0);
	}
	attacker.setText(row.attacker);
	victim.setText(row.victim);
	int a = attacker.getTextWidth(), v = victim.getTextWidth();
	a = std::min(a, budget - std::min(v, budget / 2));
	v = std::min(v, budget - a);
	const int height = std::clamp(std::max(attacker.getTextHeight(), victim.getTextHeight()) + 2, 12, 18);
	const int attackerSpace = row.attacker.empty() ? 0 : a + FeedGap;
	row.image = std::make_unique<Surface>(FeedPadding * 2 + attackerSpace + FeedIconRoom + extra + FeedGap + v, height);
	row.image->setPalette(const_cast<SDL_Color *>(palette));
	row.image->drawRect(0, 0, row.image->getWidth(), height, nearestIndex(palette, FeedGroundRgb));
	if (!row.attacker.empty()) paintName(*row.image, attacker, FeedPadding, a, palette, row.attackerRgb);
	const int iconX = FeedPadding + attackerSpace, cx = iconX + FeedIconRoom / 2, cy = height / 2;
	if (row.stunned)
	{
		if (sprite) paintIcon(*row.image, sprite, iconX, FeedIconRoom, nearestIndex(palette, FeedCrossRgb), item, mod->getFirstPerson());
		paintStun(*row.image, extra ? iconX + FeedIconRoom + extra / 2 : cx, nearestIndex(palette, FeedStunRgb));
	}
	else if (row.cause == CauseBleeding)
	{
		const Uint8 red = nearestIndex(palette, FeedBloodRgb);
		for (int dy = -4; dy <= 2; ++dy)
		{
			const int half = (dy + 4) / 2;
			row.image->drawLine(cx - half, cy + dy, cx + half, cy + dy, red);
		}
		row.image->drawLine(cx - 2, cy + 3, cx + 2, cy + 3, red);
	}
	else if (row.cause == CauseFire)
	{
		const Uint8 outer = nearestIndex(palette, FeedFlameRgb), inner = nearestIndex(palette, FeedFlameCoreRgb);
		static const char *const flame[] = { "   *   ", "  **   ", "  *** *", " **** *", "*******", "*******", " ***** ", "  ***  " };
		for (int y = 0; y < 8; ++y)
			for (int x = 0; x < 7; ++x)
				if (flame[y][x] == '*') row.image->setPixel(cx + x - 3, cy + y - 4, y >= 4 && x >= 2 && x <= 3 ? inner : outer);
	}
	else if (row.cause == CauseExplosion)
	{
		paintSign(*row.image, "*  *  *" " * * * " "  ***  " "** * **" "  ***  " " * * * " "*  *  *", iconX, nearestIndex(palette, 0xFFC15A));
	}
	else if (row.cause == CauseSmoke)
	{
		paintSign(*row.image, " *   * " "  * *  " " *   * " "       " "  ***  " " ***** " "*******", iconX, nearestIndex(palette, 0xE7E7E7));
	}
	else if (row.cause == CauseAcid)
	{
		paintSign(*row.image, "  ***  " "  * *  " "  * *  " " *   * " " * * * " "* *** *" "*******", iconX, nearestIndex(palette, 0x94DF66));
	}
	else if (row.cause == CauseOther)
	{
		paintSign(*row.image, "  ***  " " ***** " "*******" "** * **" " *** * " "  ***  " "  * *  ", iconX, nearestIndex(palette, 0xE7E7E7));
	}
	else
	{
		paintIcon(*row.image, sprite, iconX, FeedIconRoom, nearestIndex(palette, FeedCrossRgb), item, mod->getFirstPerson());
	}
	paintName(*row.image, victim, iconX + FeedIconRoom + extra + FeedGap, v, palette, row.victimRgb);
	row.screenWidth = width;
	row.paletteKey = paletteKey;
}

/**
 * Draws the rows into the screen's top right corner, under each other, the oldest first; a row FeedRowSeconds after it was first
 * drawn is gone. A row is drawn again for a screen of another width or another palette.
 * @param screen The screen (or the overlays' canvas).
 * @param palette The battlescape's palette.
 * @param rightMargin The room left at the screen's right edge (the compass's).
 */
void FirstPersonKillFeed::blit(SDL_Surface *screen, const SDL_Color *palette, int rightMargin, int below)
{
	if (_rows.empty() || !palette)
	{
		return;
	}
	const Uint32 now = SDL_GetTicks();
	while (!_rows.empty() && _rows.front().image && now - _rows.front().born >= FeedRowSeconds * 1000)
	{
		_rows.pop_front();
	}
	const Uint32 paletteKey = paletteKeyOf(palette);
	const int width = screen->w - rightMargin;
	int y = std::max(FeedTop, below);
	for (Row &row : _rows)
	{
		if (!row.image) row.born = now;
		if (!row.image || row.screenWidth != width || row.paletteKey != paletteKey) renderRow(row, width, palette, paletteKey);
		row.image->setX(width - row.image->getWidth());
		row.image->setY(y);
		row.image->blit(screen);
		y += row.image->getHeight() + 1;
	}
}

}
