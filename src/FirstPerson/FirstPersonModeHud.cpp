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
 * FirstPersonModeHud.cpp: the heads-up display of the first-person mode.
 *
 * The top bar (Iso/3D, HUD, INV, the armor's buttons, one button per soldier, END), the info
 * panel (name, weapon, status, the four stats), the soldier card shown over a squad button
 * (with a live view from their helmet camera), and the banner across the top of the view.
 */
#include "FirstPersonMapState.h"
#include "FirstPersonMode.h"
#include <algorithm>
#include <climits>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include "FirstPersonApi.h"
#include "FirstPersonView.h"
#include "RuleFirstPerson.h"
#include "../Battlescape/BattlescapeGame.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Battlescape/Camera.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/Pathfinding.h"
#include "../Battlescape/TileEngine.h"
#include "../Engine/Font.h"
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Engine/Screen.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Palette.h"
#include "../Engine/Unicode.h"
#include "../Interface/Bar.h"
#include "../Interface/BattlescapeButton.h"
#include "../Interface/NumberText.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleDamageType.h" // (a hit that wounds: see unitDamaged)
#include "../Mod/RuleItem.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/RuleInventory.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/Soldier.h"
#include "FirstPersonModeShared.h"

namespace OpenXcom
{

/**
 * Switches night vision on or off: what the NIGHT VISION button on the top bar and its key do.
 * Every unit has it, as on the isometric map. The switch itself is
 * the isometric map's own (the one its night vision button flips), so the map and the 3D view
 * share it; but unlike that button it works whatever the game is doing (an explosion, a shot in
 * flight, the aliens' turn), as it only changes how the picture is drawn (a player's report:
 * night vision couldn't be switched while a chain of explosions went off).
 */
void FirstPersonMode::toggleNightVision()
{
	_state->_map->toggleNightVision();
}

// Draw on the HUD after the weapon. In particular, the rear arc must stay
// visible over a raised rifle. The same small canvas serves CPU and GPU.
void FirstPersonMode::drawIncomingFire(SDL_Surface *target, Uint32 now) const
{
	if (!isActive() || _hudHidden || _feedOverlays || !_trackedUnit || _cameraBurstAt ||
		(!Options::fpsIncomingFire && !Options::fpsNearMissIndicator)) return;
	const bool indexed = target->format->BytesPerPixel == 1;
	if (!indexed && target->format->BytesPerPixel != 4) return;
	const auto ink = [&](int r, int g, int b) -> Uint32 {
		return indexed ? nearestColor(_state->getPalette(), r, g, b) : SDL_MapRGB(target->format, r, g, b);
	};
	// A fixed screen-door pattern gives a soft halo and fade in the original palette.
	auto put = [&](int x, int y, Uint32 colour, float alpha) {
		static constexpr int threshold[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
		if (x < 0 || y < 0 || x >= target->w || y >= target->h || alpha * 16 <= threshold[y&3][x&3] + 0.5f) return;
		auto *row = static_cast<Uint8 *>(target->pixels) + y * target->pitch;
		if (indexed) row[x] = static_cast<Uint8>(colour);
		else reinterpret_cast<Uint32 *>(row)[x] = colour;
	};

	_incomingFire.forEach(now, [&](double bearing, int elevation, IncomingFire::Kind kind, float opacity)
	{
		const bool miss = kind == IncomingFire::NearMiss, wound = kind == IncomingFire::Wounded;
		if (!(miss ? Options::fpsNearMissIndicator : Options::fpsIncomingFire)) return;
		const Uint32 edge = ink(33, 12, 12);
		const Uint32 body = wound ? ink(250, 32, 24) : ink(255, 158, 18);
		const Uint32 core = wound ? ink(255, 151, 110) : ink(255, 238, 131);
		const float fade = std::min(1.0f, opacity * 1.6f) * (miss ? 0.52f : 1.0f);

		// In the soldier's current view, forward is up and rear is down.
		// Evaluate just a small patch around the arc, even on a large display.
		const double angle = bearing - _view->getYawDegrees() * Pi / 180.0;
		const float nx = float(std::sin(angle)), ny = -float(std::cos(angle));
		const float cx = target->w * (0.5f + 0.37f * nx), cy = target->h * (0.5f + 0.325f * ny);
		const float scale = std::max(1.0f, target->h / 200.0f);
		const float span = miss ? 13.0f : 18.0f;
		const int pad = int(std::ceil((span + 3) * scale));
		for (int y = int(cy) - pad; y <= int(cy) + pad; ++y)
		{
			for (int x = int(cx) - pad; x <= int(cx) + pad; ++x)
			{
				// Local coordinates along and across the crescent. Taper both
				// ends, leaving a bright outward point at the centre of a hit.
				const float u = std::abs((x-cx)*ny - (y-cy)*nx) / scale;
				if (u > span) continue;
				const float v = ((x-cx)*nx + (y-cy)*ny) / scale;
				const float taper = 1.0f - u*u / (span*span);
				const float tip = miss ? 0.0f : std::max(0.0f, 3.5f - u);
				const float d = std::abs(v + 4*(1-taper) - tip/2) - tip/2 - (miss ? 0.8f : 1.9f)*taper;
				if (d <= 0) put(x, y, !miss && (v > 1 || (u < 4 && v >= 0)) ? core : body, fade);
				else if (d <= 0.9f) put(x, y, edge, fade);
				else if (d < 5 && !miss) put(x, y, body, fade * taper * (5-d) * 0.095f);
			}
		}

		// This second, smaller mark stays upright when the soldier turns.
		if (elevation)
		{
			const int step = std::max(1, int(std::lround(scale)));
			const int x0 = int(std::lround(cx - nx*10*scale)), y0 = int(std::lround(cy - ny*10*scale));
			for (int y = -3*step; y <= 3*step; ++y)
				for (int x = -4*step; x <= 4*step; ++x)
				{
					const int d = std::abs(elevation*y - std::abs(x) + 2*step);
					if (d <= 2*step) put(x0+x, y0+y, d < step && std::abs(x) <= 3*step ? core : edge, fade);
				}
		}
	});
}

/**
 * The compass (setting "Compass"), top right: a disc that turns as you turn under a fixed arrow
 * on top of it, which shows your heading; the letters of the compass go round with the disc. A
 * yellow triangle on its rim shows the way the soldier faces. Turning by the rules (setting "Turning costs TU"), an arc shows the head's free turn,
 * HeadTurn degrees either side of the facing: within CompassWarnDegrees of its end it turns
 * yellow and the line under it says what looking further costs ("TURN 1 TU"), or red with
 * "NO TU" when the soldier couldn't pay for the turn. A shot or throw aimed off the eighth the
 * soldier faces makes the game turn the soldier first and charge the turn (turning by the rules,
 * see shotTurnCost): an orange triangle on the rim marks the way the soldier will face, and the
 * line under the dial says what the turn adds ("SHOT +2 TU"; red when the time units won't
 * cover the turn and the shot); a melee blow at a unit or a wall beside the soldier the same
 * ("HIT +2 TU"). The dial is drawn again only when what it shows changes.
 * @param unit The soldier the view looks through, or null to hide the compass.
 * @param playerTurn It's the player's turn (the shot's turn is shown only then).
 */
void FirstPersonMode::updateCompass(BattleUnit *unit, bool playerTurn)
{
	const bool show = Options::fpsCompass && isActive() && !_hudHidden && unit;
	if (_compassCostsPlaced != Options::fpsCompassCosts)
	{
		placeCompass(); // (the setting was switched: make the room for the costs, or take it back)
	}
	_compass->setVisible(show);
	for (Text *letter : _compassLetters) letter->setVisible(show);
	updateClimbArrows(show && playerTurn ? unit : nullptr);
	if (!show)
	{
		_txtCompassTurn->setVisible(false);
		updateCompassCosts(nullptr, false, 0);
		return;
	}

	// The view's bearing (the camera's yaw has 0 = east; a bearing 0 = north, clockwise), the
	// soldier's facing, and how close the view is to the head's limit, turning by the rules.
	const int viewBearing = ((int)std::lround(_view->getYawDegrees() + 90.0) % 360 + 360) % 360;
	// While a step is walked the game points the soldier along the step. Shown instead: the
	// facing it keeps (a sidestep, turning by the rules), or with free turning the one it takes
	// again at the end, the compass point the view looks closest to. So the facing on the rim
	// never flicks sideways for a step to the side.
	int facing = turretTurning(unit) ? unit->getTurretDirection() : unit->getDirection(); // (a tank's turret, with the switch on)
	if (_stepPending)
	{
		facing = _sidestepFacing >= 0 ? _sidestepFacing
			: !Options::fpsTurnCost ? (((int)std::lround((_view->getYawDegrees() + 90.0) / 45.0)) % 8 + 8) % 8 : facing;
	}
	int warning = 0;
	if (Options::fpsTurnCost)
	{
		const double offFacing = std::abs(std::remainder(viewBearing - facing * 45.0, 360.0));
		if (offFacing > HeadTurn - CompassWarnDegrees)
		{
			warning = (doomModeOn() || unit->getTimeUnits() >= (turretTurning(unit) ? 1 : unit->getTurnCost())) ? 1 : 2;
		}
	}
	// The shot's turn: its cost and the way the soldier will face (none while a step is walked).
	int shotFacing = -1, shotTurn = 0, shotWarning = 0;
	bool shotAffordable = true, meleeTurn = false;
	if (playerTurn && canAct() && !_stepPending)
	{
		shotTurn = shotTurnCost(unit, shotFacing, shotAffordable, &meleeTurn);
		shotWarning = shotTurn ? (shotAffordable ? 1 : 2) : 0;
		if (!shotTurn) shotFacing = -1;
	}
	// With the steps' costs shown, the line also says what a turn costs while nothing warns.
	const int turnCost = turretTurning(unit) ? 1 : unit->getTurnCost();
	const int turnShown = Options::fpsCompassCosts && Options::fpsTurnCost && playerTurn ? turnCost : 0;
	updateCompassCosts(unit, playerTurn, viewBearing);
	if (viewBearing != _compassDrawn[0] || facing != _compassDrawn[1] || warning != _compassDrawn[2]
		|| shotFacing != _compassDrawn[3] || (shotTurn * 4 + shotWarning) * 2 + meleeTurn != _compassDrawn[4] || turnShown != _compassDrawn[5])
	{
		_compassDrawn[5] = turnShown;
		_compassDrawn[0] = viewBearing;
		_compassDrawn[1] = facing;
		_compassDrawn[2] = warning;
		_compassDrawn[3] = shotFacing;
		_compassDrawn[4] = (shotTurn * 4 + shotWarning) * 2 + meleeTurn;
		drawCompass(viewBearing, facing, warning, shotFacing);

		// The letters, inside the rim, at their bearings measured from the view's.
		const double radius = CompassSize / 2 - 9.0;
		for (int letter = 0; letter < 4; ++letter)
		{
			const double angle = (letter * 90 - viewBearing) * Pi / 180.0;
			const double centreX = _compass->getX() + CompassSize / 2.0 + radius * std::sin(angle);
			const double centreY = _compass->getY() + CompassArrowH + CompassSize / 2.0 - radius * std::cos(angle);
			_compassLetters[letter]->setX((int)std::lround(centreX - 3.5));
			_compassLetters[letter]->setY((int)std::lround(centreY - 3.5));
		}

		// The line under it: the shot's turn first (it's what the next click costs), else the
		// head's limit.
		_txtCompassTurn->setVisible(warning != 0 || shotWarning != 0 || turnShown != 0);
		if (shotWarning)
		{
			_txtCompassTurn->setColor(textColor(_state->getPalette(), shotWarning == 1 ? 250 : 230, shotWarning == 1 ? 160 : 60, shotWarning == 1 ? 60 : 50));
			_txtCompassTurn->setText(_state->tr(meleeTurn ? "STR_FPS_COMPASS_HIT_TURN" : "STR_FPS_COMPASS_SHOT_TURN").arg(shotTurn));
		}
		else if (warning)
		{
			_txtCompassTurn->setColor(textColor(_state->getPalette(), warning == 1 ? 240 : 230, warning == 1 ? 210 : 60, warning == 1 ? 60 : 50));
			_txtCompassTurn->setText(warning == 1 ? std::string(_state->tr("STR_FPS_COMPASS_TURN").arg(turnCost)) : std::string(_state->tr("STR_FPS_COMPASS_NO_TU")));
		}
		else if (turnShown)
		{
			_txtCompassTurn->setColor(textColor(_state->getPalette(), 200, 200, 210));
			_txtCompassTurn->setText(_state->tr("STR_FPS_COMPASS_TURN").arg(turnCost));
		}
	}
}

/**
 * The steps' costs round the compass (setting "Compass: step costs"; a player's request, GitHub
 * issue #132: in first person it's harder to keep track of what moving costs). At each of the
 * eight ways a soldier can step, outside the dial and going round with it, the time units that
 * step would cost now, as the game will charge it: a walk, a sidestep (turning by the rules) or
 * a run (sprinting). So the number at the top is the step forward, and those at the sides the
 * steps to the side. Left of the climb arrows, what a level up and a level down cost (a lift, a
 * ladder, flying). No number where the step can't be made. A step onto dear ground is yellow,
 * onto very dear ground red (see moveCostShown), and one the soldier can't pay for grey; a
 * sidestep's (the dearer step that keeps the facing) is light blue, where none of those apply.
 * Only in the player's turn; while a step is walked the numbers stay as they were.
 * @param unit The soldier the view looks through, or null to hide the numbers.
 * @param playerTurn It's the player's turn.
 * @param viewBearing The view's bearing, degrees (0 north, clockwise).
 */
void FirstPersonMode::updateCompassCosts(BattleUnit *unit, bool playerTurn, int viewBearing)
{
	const bool show = Options::fpsCompassCosts && unit && playerTurn && canAct() && !noclipOn(unit);
	const bool standing = show && unit->getStatus() == STATUS_STANDING && !_stepPending;
	bool up = false, down = false;
	if (standing)
	{
		climbWays(unit, up, down);
	}
	// The dial's middle on the canvas.
	const double centreX = _compass->getX() + (CompassSize - 1) / 2.0, centreY = _compass->getY() + CompassArrowH + (CompassSize - 1) / 2.0;
	for (int move = 0; move < 10; ++move) // (the eight steps as the game numbers them, then up and down: Pathfinding::DIR_UP is 8)
	{
		const bool step = move < Pathfinding::DIR_UP;
		Text *text = step ? _compassCosts[move] : _climbCosts[move - Pathfinding::DIR_UP];
		int shown = show && step ? _compassCostsShown[move] : -1;
		if (standing)
		{
			int time = 0;
			StepTone tone = TONE_PLAIN;
			const bool wayOpen = step || (move == Pathfinding::DIR_UP ? up : down);
			shown = wayOpen && moveCostShown(unit, move, time, tone) ? time * ToneCount + tone : -1;
		}
		if (shown != _compassCostsShown[move])
		{
			_compassCostsShown[move] = shown;
			if (shown >= 0)
			{
				const SDL_Color *palette = _state->getPalette();
				const int tone = shown % ToneCount;
				text->setColor(tone == TONE_DEAR ? textColor(palette, 250, 220, 70) : tone == TONE_VERY_DEAR ? textColor(palette, 240, 70, 60)
					: tone == TONE_CANT_PAY ? textColor(palette, 120, 120, 130) : tone == TONE_SIDESTEP ? textColor(palette, 110, 200, 250)
					: textColor(palette, 225, 225, 235));
				text->setText(std::to_string(shown / ToneCount));
			}
		}
		text->setVisible(shown >= 0);
		if (step)
		{
			const double angle = (move * 45 - viewBearing) * Pi / 180.0;
			text->setX((int)std::lround(centreX + CompassCostRadius * std::sin(angle) - CompassCostW / 2.0));
			text->setY((int)std::lround(centreY - CompassCostRadius * std::cos(angle) - CompassCostH / 2.0));
		}
	}
}

/**
 * What one move would cost the soldier now, for the numbers round the compass (see
 * updateCompassCosts): a step priced as the game will walk it (see stepPrice), with the turn to
 * face it where the armor's rules charge that before a walk; or a level up or down.
 * The tone: grey when the soldier can't pay (the time units, the energy, or the time units
 * reserved for a shot); else, for a step, against what the same step would cost this soldier
 * over plain ground (see plainStepTime): yellow when dearer (sand, tall grass, rubble in the way)
 * and red from CompassCostDearPercent of it (sludge).
 * @param unit The soldier.
 * @param direction The move: 0 (north) to 7 clockwise, Pathfinding::DIR_UP or Pathfinding::DIR_DOWN.
 * @param time Set to the time units.
 * @param tone Set to how the number is written.
 * @return False where the move can't be made (no number).
 */
bool FirstPersonMode::moveCostShown(BattleUnit *unit, int direction, int &time, StepTone &tone)
{
	Pathfinding *pathfinding = _save->getPathfinding();
	const bool step = direction < Pathfinding::DIR_UP;
	const Position start = step ? Position(_trackedTile.x, _trackedTile.y, unit->getPosition().z) : unit->getPosition();
	bool sidestep = false;
	const PathfindingStep price = step ? stepPrice(unit, start, direction, &sidestep) : pathfinding->getTUCost(start, direction, unit, nullptr, BAM_NORMAL);
	if (price.cost.time >= Pathfinding::INVALID_MOVE_COST)
	{
		return false;
	}
	time = price.cost.time;
	if (step && sidestep) time += sidestepTurnCost(unit, start, direction, price.pos); // (setting "Sidesteps face the view": the turn first)
	if (step && !sidestep && unit->getArmor()->getTurnBeforeFirstStep())
	{
		const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
		time += eighths * unit->getTurnCost();
	}
	const bool canPay = doomModeOn() || (unit->getTimeUnits() >= time && unit->getEnergy() >= price.cost.energy && reserveAllows(unit, time, price.cost.energy));
	if (!step)
	{
		tone = canPay ? TONE_PLAIN : TONE_CANT_PAY;
		return true;
	}
	// A step refused for anything but its price (a ledge with falling off, a unit in the way that
	// isn't seen) shows no number; an unsafe landing's does (a second push takes it).
	Position way;
	Pathfinding::directionToVector(direction, &way);
	if (canPay && !stepAllowed(unit, way.x, way.y) && _stepAllowedCache[direction] != 2)
	{
		return false;
	}
	if (!canPay)
	{
		tone = TONE_CANT_PAY;
		return true;
	}
	// Dearer than the same step over plain ground would be?
	const int plain = plainStepTime(unit, start, direction, price.pos, sidestep, !sidestep && runsStep(unit, start, direction));
	tone = price.cost.time * 100 >= plain * CompassCostDearPercent ? TONE_VERY_DEAR : price.cost.time > plain ? TONE_DEAR : sidestep ? TONE_SIDESTEP : TONE_PLAIN;
	return true;
}

/**
 * The time units a step would cost this soldier over plain, level ground, to tell dear ground by
 * (see moveCostShown). Made as the pathfinding makes a step's price (Pathfinding::getTUCost):
 * plain ground's time units (one more for a level climbed), half again on a diagonal, one more
 * for a sidestep, times the soldier's and the armor's movement costs for the way the step is
 * made (walked, run or sidestepped; on foot or flown), rounded as the mod's rules round.
 * @param unit The soldier.
 * @param start The tile the step starts from.
 * @param direction The step's direction (0 north .. 7, clockwise).
 * @param end The tile the step ends on.
 * @param sidestep The step is the game's sidestep.
 * @param run The step is the game's run.
 * @return The time units, at least 1.
 */
int FirstPersonMode::plainStepTime(BattleUnit *unit, const Position &start, int direction, const Position &end, bool sidestep, bool run) const
{
	int ground = Pathfinding::DEFAULT_MOVE_COST + (end.z > start.z ? 1 : 0);
	if (direction & 1) ground = ground * 3 / 2;
	if (sidestep) ground += 1;

	// Flown: a flyer with flight on, with no floor under the step's start or its end.
	const Tile *startTile = _save->getTile(start), *endTile = _save->getTile(end);
	const bool flown = canFly(unit) && flightOn(unit) && ((startTile && startTile->hasNoFloor(_save)) || (endTile && endTile->hasNoFloor(_save)));
	const Armor *armor = unit->getArmor();
	ArmorMoveCost cost = { ground, ground };
	cost *= unit->getMoveCostBase();
	cost *= flown ? unit->getMoveCostBaseFly() : unit->getMoveCostBaseNormal();
	cost *= sidestep ? (flown ? armor->getMoveCostFlyStrafe() : armor->getMoveCostStrafe())
		: run ? (flown ? armor->getMoveCostFlyRun() : armor->getMoveCostRun())
		: (flown ? armor->getMoveCostFlyWalk() : armor->getMoveCostWalk());
	const int percents = 100 * 100 * 100; // (three costs in percent)
	const int rounding = Mod::EXTENDED_MOVEMENT_COST_ROUNDING;
	return std::max(1, (cost.TimePercent + (rounding == 0 ? 0 : rounding == 1 ? percents / 2 : percents / 2 - 1)) / percents);
}

/**
 * The lines for the ways of walking switched on with their keys (see toggleSprint and
 * toggleEnPassant), at the top right: under the compass and its line when the compass shows,
 * else where the compass would be. "SPRINT" is green while the soldier runs, and grey while they
 * can't and walk (an armor that doesn't run, or no breath left for a run). Only in 3D, with the
 * HUD shown.
 * @param unit The soldier the view looks through, or null to hide the lines.
 */
void FirstPersonMode::updateWalkModeLines(BattleUnit *unit)
{
	const bool show = isActive() && !_hudHidden && unit;
	_txtSprint->setVisible(show && _sprintOn);
	_txtEnPassant->setVisible(show && _enPassantOn);
	if (!show)
	{
		return;
	}
	// From under the compass's line (shown or not, so the lines don't jump), or from where the
	// compass would be; SPRINT first, then EN PASSANT.
	int lineY = _compass->getVisible() ? _txtCompassTurn->getY() + 10 : _compass->getY();
	if (_sprintOn)
	{
		_txtSprint->setY(lineY);
		const bool runs = _sprintStepRan && unit->getArmor()->allowsRunning(unit->isSmallUnit());
		const Uint8 color = runs ? textColor(_state->getPalette(), 120, 230, 110) : textColor(_state->getPalette(), 150, 150, 160);
		if (_txtSprint->getColor() != color) _txtSprint->setColor(color); // (setting it redraws the text)
		lineY += 9;
	}
	_txtEnPassant->setY(lineY);
}

/**
 * The climb arrows beside the compass (a player: "Compass should have an indicator by it to show
 * if a unit is looking up enough to climb"): where W and S may climb (a grav lift, a ladder, or
 * flying with flight on: see climbWays), an arrow for each way it goes, up above and down below,
 * dim grey; the one W would take now (looking up or down more than ClimbPitch degrees, see
 * updateClimb) lit yellow. None while the soldier can't climb from there, or can't act. Drawn
 * again only when what it shows changes.
 * @param unit The soldier the view looks through, or null to hide them.
 */
void FirstPersonMode::updateClimbArrows(BattleUnit *unit)
{
	bool up = false, down = false;
	if (unit && canAct() && unit->getStatus() == STATUS_STANDING && !_stepPending)
	{
		climbWays(unit, up, down);
	}
	const double pitch = _view->getPitchDegrees();
	const int lit = pitch > ClimbPitch && up ? 1 : pitch < -ClimbPitch && down ? 2 : 0;
	const int shown = (up ? 1 : 0) | (down ? 2 : 0) | (lit << 2);
	_climbArrows->setVisible(shown != 0);
	if (shown == _climbArrowsShown)
	{
		return;
	}
	_climbArrowsShown = shown;
	const SDL_Color *palette = _state->getPalette();
	const Uint8 dim = nearestColor(palette, 110, 115, 130), bright = nearestColor(palette, 250, 220, 70), outline = nearestColor(palette, 8, 8, 8);
	_climbArrows->clear();
	_climbArrows->lock();
	// Each arrow a triangle ClimbArrowW wide, pointing up at the top or down at the bottom, with a
	// dark outline.
	for (int way = 1; way <= 2; ++way)
	{
		if (!((way == 1 && up) || (way == 2 && down))) continue;
		const Uint8 fill = lit == way ? bright : dim;
		for (int row = 0; row < ClimbArrowH; ++row)
		{
			const int halfWidth = row * (ClimbArrowW / 2) / (ClimbArrowH - 1);
			const int y = way == 1 ? row : _climbArrows->getHeight() - 1 - row;
			for (int x = ClimbArrowW / 2 - halfWidth; x <= ClimbArrowW / 2 + halfWidth; ++x)
			{
				const bool edge = row == ClimbArrowH - 1 || x == ClimbArrowW / 2 - halfWidth || x == ClimbArrowW / 2 + halfWidth;
				_climbArrows->setPixel(x, y, edge ? outline : fill);
			}
		}
	}
	_climbArrows->unlock();
}

/**
 * Draws the compass: a dark disc with a grey rim, ticks at the eight directions a soldier can
 * face, the head's free turn as an arc on the rim (turning by the rules), the soldier's facing as
 * a yellow triangle on the rim, the way a shot will turn the soldier as a smaller orange one,
 * and on top of the disc the heading arrow, hugging the rim and pointing in. Angles on the disc
 * go clockwise from its top, which is the view's bearing.
 * @param viewBearing The view's bearing, degrees (0 north, clockwise).
 * @param facing The soldier's facing, 0 (north) to 7, clockwise.
 * @param warning 0, or 1 when the view is near the head's limit, 2 when the soldier couldn't pay for the turn.
 * @param shotFacing The facing a shot at the crosshair will turn the soldier to, 0 to 7; -1 for none.
 */
void FirstPersonMode::drawCompass(int viewBearing, int facing, int warning, int shotFacing)
{
	const SDL_Color *palette = _state->getPalette();
	const Uint8 dark = nearestColor(palette, 20, 22, 30), rim = nearestColor(palette, 150, 155, 175), tick = nearestColor(palette, 190, 195, 210);
	const Uint8 facingColor = nearestColor(palette, 250, 220, 70);
	const Uint8 arcColor = warning == 2 ? nearestColor(palette, 230, 60, 50) : warning == 1 ? nearestColor(palette, 240, 210, 60) : nearestColor(palette, 90, 190, 90);
	const double centre = (CompassSize - 1) / 2.0, centreY = CompassArrowH + centre, radius = CompassSize / 2.0 - 1.0;
	// A point at a bearing (degrees from the view) and a distance from the middle, on the surface.
	auto at = [&](double degreesFromView, double distance, int &x, int &y) {
		const double angle = degreesFromView * Pi / 180.0;
		x = (int)std::lround(centre + distance * std::sin(angle));
		y = (int)std::lround(centreY - distance * std::cos(angle));
	};
	_compass->clear();
	_compass->lock();

	// The disc and its rim.
	for (int y = CompassArrowH; y < CompassArrowH + CompassSize; ++y)
	{
		for (int x = 0; x < CompassSize; ++x)
		{
			const double distance = std::sqrt((x - centre) * (x - centre) + (y - centreY) * (y - centreY));
			if (distance > radius + 0.5) continue;
			_compass->setPixel(x, y, distance > radius - 1.0 ? rim : dark);
		}
	}
	// Turning by the rules: the head's free turn, an arc along the rim either side of the facing.
	if (Options::fpsTurnCost)
	{
		for (double degrees = -HeadTurn; degrees <= HeadTurn; degrees += 2.0)
		{
			for (double distance = radius - 2.0; distance <= radius; distance += 1.0)
			{
				int x, y;
				at(facing * 45.0 - viewBearing + degrees, distance, x, y);
				_compass->setPixel(x, y, arcColor);
			}
		}
	}
	// The eight directions a soldier faces: short ticks in from the rim.
	for (int direction = 0; direction < 8; ++direction)
	{
		for (double distance = radius - (direction % 2 ? 3.0 : 4.0); distance <= radius - 1.0; distance += 1.0)
		{
			int x, y;
			at(direction * 45.0 - viewBearing, distance, x, y);
			_compass->setPixel(x, y, tick);
		}
	}
	// The soldier's facing: a yellow triangle on the rim pointing in, outside the letters; the way
	// a shot will turn the soldier, a smaller orange one.
	auto rimTriangle = [&](int direction, double size, Uint8 color) {
		const double angle = (direction * 45.0 - viewBearing) * Pi / 180.0;
		for (double distance = radius - size; distance <= radius; distance += 0.5)
		{
			const double halfWidth = (distance - (radius - size)) * 0.45;
			for (double side = -halfWidth; side <= halfWidth; side += 0.5)
			{
				const int x = (int)std::lround(centre + distance * std::sin(angle) + side * std::cos(angle));
				const int y = (int)std::lround(centreY - distance * std::cos(angle) + side * std::sin(angle));
				_compass->setPixel(x, y, color);
			}
		}
	};
	rimTriangle(facing, 6.0, facingColor);
	if (shotFacing >= 0)
	{
		rimTriangle(shotFacing, 5.0, nearestColor(palette, 250, 140, 40));
	}
	// The heading: a fixed arrow on top of the disc, pointing in, its tip on the rim and its sides
	// stopping at the rim, so it hugs the disc; bright, outlined dark so it stands out on the sky.
	const Uint8 arrow = nearestColor(palette, 245, 245, 250), outline = nearestColor(palette, 10, 10, 14);
	const int middle = (int)std::lround(centre);
	for (int row = 0; row <= CompassArrowH + 1; ++row)
	{
		const int halfWidth = (CompassArrowH + 1 - row) * 6 / (CompassArrowH + 1);
		for (int column = -halfWidth - 1; column <= halfWidth + 1; ++column)
		{
			const int x = middle + column, y = row;
			const double toCentre = std::sqrt((x - centre) * (x - centre) + (y - centreY) * (y - centreY));
			if (toCentre < radius - 2.0) continue;
			const bool edge = std::abs(column) > halfWidth || row == 0;
			_compass->setPixel(x, y, edge ? outline : arrow);
		}
	}
	_compass->unlock();
}

/**
 * Makes the surface the scope cross is drawn on (shown while zoomed in, see updateScope): as big
 * as the canvas, just above the weapon in hand and behind the rest of the screen (made again
 * when the canvas changes size). The cross is drawn once: a thin blue line across the whole
 * view each way through the reticle, with a gap round the reticle itself (ScopeGap) and short
 * ticks every ScopeTickSpacing pixels, like a rifle scope's, unobtrusive.
 */
void FirstPersonMode::makeScopeCross()
{
	const int width = canvasWidth(), height = canvasHeight();
	Surface *surface = new Surface(width, height, 0, 0);
	surface->setPalette(_state->getPalette());
	surface->setVisible(false);
	auto &surfaces = _state->_surfaces;
	if (_scopeCross)
	{
		// Made again (a resize): the new surface takes the old one's place in the screen's lists.
		replaceStateSurface(_scopeCross, surface);
		_ownSurfaces.erase(_scopeCross);
		delete _scopeCross;
	}
	else
	{
		// The first time: straight after the weapon in hand in the screen's drawing order, and
		// the screen's to delete at its end.
		surfaces.insert(std::find(surfaces.begin(), surfaces.end(), _weaponInHand) + 1, surface);
		_state->_surfacesOwned.push_back(surface);
	}
	_ownSurfaces.insert(surface);
	_scopeCross = surface;

	// The cross, from the middle of the canvas (the reticle's middle) out to the edges, in a
	// soft blue; the ticks a step brighter.
	const SDL_Color *palette = _state->getPalette();
	const Uint8 lineColor = nearestColor(palette, 70, 120, 210), tickColor = nearestColor(palette, 110, 160, 240);
	const int middleX = width / 2, middleY = height / 2;
	surface->lock();
	for (int x = 0; x < width; ++x)
	{
		const int fromMiddle = std::abs(x - middleX);
		if (fromMiddle < ScopeGap) continue;
		surface->setPixel(x, middleY, lineColor);
		if (fromMiddle % ScopeTickSpacing == 0)
		{
			surface->setPixel(x, middleY - 1, tickColor);
			surface->setPixel(x, middleY + 1, tickColor);
		}
	}
	for (int y = 0; y < height; ++y)
	{
		const int fromMiddle = std::abs(y - middleY);
		if (fromMiddle < ScopeGap) continue;
		surface->setPixel(middleX, y, lineColor);
		if (fromMiddle % ScopeTickSpacing == 0)
		{
			surface->setPixel(middleX - 1, y, tickColor);
			surface->setPixel(middleX + 1, y, tickColor);
		}
	}
	surface->unlock();
}

/**
 * Zoomed in (setting "Zoom"): shows the scope cross through the reticle, and at the right, in
 * blue, SCOPING with how much closer the view looks right now ("SCOPING 2.6x"), the number
 * climbing as the zoom glides in and falling as it glides out (see updateZoom). Both show from
 * a little past 1x, and not with the HUD hidden.
 */
void FirstPersonMode::updateScope()
{
	const bool scoping = isActive() && !_hudHidden && _zoom > 1.05;
	_scopeCross->setVisible(scoping);
	_txtScoping->setVisible(scoping);
	if (!scoping)
	{
		return;
	}

	// Its right end left of the visible enemy buttons' column (see enemyButtonPlace), which
	// stands across the scope's line at the right.
	int columnX, columnY;
	enemyButtonPlace(0, columnX, columnY);
	_txtScoping->setX(columnX - EnemyButtonsGap - _txtScoping->getWidth());

	// The zoom with one decimal, or a whole number when it is one ("4x" once all the way in).
	const double shownZoom = std::round(_zoom * 10.0) / 10.0;
	std::ostringstream zoomText;
	if (shownZoom == std::round(shownZoom)) zoomText << (int)shownZoom;
	else zoomText << std::fixed << std::setprecision(1) << shownZoom;
	_txtScoping->setColor(textColor(_state->getPalette(), 110, 170, 255));
	_txtScoping->setText(_state->tr("STR_FPS_SCOPING").arg(zoomText.str()));
}

/**
 * The classic HUD in 3D (shown with H): its buttons that act on the isometric map, and their
 * keys, translated to the 3D view. The rest of the HUD does the same in both views and is left
 * to the game: kneel, inventory, next soldier (and next with "done"), options, end turn, abort,
 * the soldier's stats, the hands and their action menus (the action picked is then aimed in 3D,
 * see fire), the time unit reserves and the special and skill buttons.
 * - Soldier up / down: as the up and down keys in 3D (moveUpDown: a grav lift, or flight, which
 *   must be switched on).
 * - Map level up / down: the map would show the level above or below, which the 3D view shows
 *   anyway; the view looks towards it instead (lookLevelUpDown).
 * - Minimap: opens on the soldier (the map's camera, which it shows, goes there first).
 * - Centre on the soldier: the view turns back to where the soldier faces, level
 *   (lookStraightAhead).
 * (The visible enemy buttons are turned into looks at the enemy by handleFreeCursor, and the
 * map's multi-level view is explained by watchMapLayers.)
 * @param button The classic HUD's button.
 * @param action The input event, passed on to the game's handler where one is used.
 * @return True if the button is one of those (and was handled).
 */
bool FirstPersonMode::classicHudButton(const InteractiveSurface *button, Action *action)
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (button == _state->_btnUnitUp || button == _state->_btnUnitDown)
	{
		moveUpDown(unit, button == _state->_btnUnitUp ? Pathfinding::DIR_UP : Pathfinding::DIR_DOWN, action);
		return true;
	}
	if (button == _state->_btnMapUp || button == _state->_btnMapDown)
	{
		lookLevelUpDown(button == _state->_btnMapUp ? 1 : -1);
		return true;
	}
	if (button == _state->_btnShowMap)
	{
		if (unit)
		{
			_state->_map->getCamera()->centerOnPosition(unit->getPosition());
		}
		_state->btnShowMapClick(action); // (the tactical map, with its setting on: see openTacticalMap)
		return true;
	}
	if (button == _state->_btnCenter)
	{
		// The soldier the view looks through (on the aliens' turn, the last of ours).
		if (_trackedUnit && !_trackedUnit->isOut())
		{
			lookStraightAhead(_trackedUnit);
		}
		return true;
	}
	return false;
}

/**
 * The map's multi-level view (the classic HUD's layers button with OXCE's links menu switched
 * off, its key, or that menu's "Multi-level view") only changes what the isometric map draws:
 * the 3D view always shows every level. Switched while the 3D view shows, a warning line says
 * so. Called every frame, in both views.
 */
void FirstPersonMode::watchMapLayers()
{
	const bool showsAll = _state->_map->getCamera()->getShowAllLayers();
	if (showsAll != _mapShowsAllLayers && isActive())
	{
		_state->warning(showsAll ? "STR_FPS_MAP_LAYERS_ALL" : "STR_FPS_MAP_LAYERS_ONE");
	}
	_mapShowsAllLayers = showsAll;
}

/**
 * The same god-mode colours for the first-person panel, 3DIso's classic HUD and the soldier card.
 * TFTD's pale numbers use the existing darker steel; explicit borders follow the bars. Original
 * interface colours are restored when IDDQD ends. Mana is included where the HUD has that bar.
 */
static void setGodModeStatColors(const SDL_Color *palette, NumberText *const *numbers, Bar *const *bars, int barCount,
	const Uint8 *colors, const Uint8 *borders, bool silver)
{
	static const int SilverTellsFrom = 150; // (red, green and blue differences added up)
	Uint8 numberColor = nearestColor(palette, 215, 215, 225), barColor = numberColor;
	bool pale = false;
	for (int stat = 0; stat < 4; ++stat)
	{
		// (a number shows in the colour after its own: see NumberText::draw)
		const SDL_Color &own = palette[(Uint8)(colors[stat] + 1)], &asSilver = palette[(Uint8)(numberColor + 1)];
		pale = pale || std::abs(own.r - asSilver.r) + std::abs(own.g - asSilver.g) + std::abs(own.b - asSilver.b) < SilverTellsFrom;
	}
	if (pale)
	{
		barColor = nearestColor(palette, 150, 158, 176);
		numberColor = barColor > 1 ? barColor - 1 : barColor;
	}
	const Uint8 borderColor = nearestColor(palette, 96, 102, 118);
	for (int stat = 0; stat < 4; ++stat)
		numbers[stat]->setColor(silver ? numberColor : colors[stat]);
	for (int stat = 0; stat < barCount; ++stat)
	{
		if (!bars[stat]) continue; // (the classic HUD has no mana bar in UFO/TFTD)
		bars[stat]->setColor(silver ? barColor : colors[4 + stat]);
		if (borders[stat]) bars[stat]->setBorderColor(silver ? borderColor : borders[stat]);
	}
}

/**
 * Fills the info panel at the bottom left of the 3D view: the soldier's name and status
 * (kneeling, wounds, burning...), a line for the weapon in hand and one for the other hand's
 * item (each gun with the rounds loaded and the spare clips carried for it, see ammoLabel), and
 * the four stats with their bars (time units, energy, health with the stun level over it,
 * morale), and a mod's mana as a thin bar under them where the map shows it. It is filled anew every frame, so the counts follow every shot, reload, pick-up and
 * drop.
 * The panel only shows in the 3D view without the classic HUD (which has all of this itself).
 * @param unit The selected soldier, or null for none (the panel hides).
 */
void FirstPersonMode::updateInfoPanel(BattleUnit *unit)
{
	// Show or hide every piece of the panel together. The cheat tag shows only while a cheat is
	// on: DOOM MODE, or the extras that are on (IDDQD, IDKFA).
	const bool show = isActive() && !_classicHud && !_hudHidden && unit;
	for (auto *part : _panelParts)
	{
		part->setVisible(show);
	}
	_txtDoom->setVisible(show && doomModeOn());
	// The mana bar as the map has it: the mod uses mana, shows it in battle, and it's unlocked.
	Mod *mod = _game->getMod();
	_barMana->setVisible(show && mod->isManaFeatureEnabled() && mod->isManaBarEnabled() && _game->getSavedGame()->isManaUnlocked(mod));
	if (!show)
	{
		return;
	}
	const std::string cheats = cheatTag();
	if (_txtDoom->getText() != cheats)
	{
		_txtDoom->setText(cheats);
	}
	// The rank (a soldier's) and the name after it (the owner: before the name, less in the way),
	// and the status.
	const bool panelRank = drawRankIcon(_panelRank, unit);
	_panelRank->setVisible(panelRank);
	_panelRank->setX(_panelNameX);
	_panelRank->setY(_txtName->getY() - RankIconRise);
	_txtName->setX(_panelNameX + (panelRank ? RankIconW + RankIconGap : 0));
	_txtName->setText(unit->getName(_game->getLanguage(), false));
	_txtStatus->setText(statusLabel(unit));

	// The hands: the weapon that fires (in the fire mode picked for it, when that's the weapon
	// the mode was picked for), then whatever is in the other hand (with the built-in weapon in
	// use, the right hand's item, or else the left's). The other hand's line is shown as active
	// too when its gun fires along (dual wield).
	BattleItem *weapon = activeWeapon(unit);
	const int hand = activeHand(unit);
	BattleItem *otherItem = hand == 1 ? unit->getRightHandWeapon() : hand == 0 ? unit->getLeftHandWeapon()
		: (unit->getRightHandWeapon() ? unit->getRightHandWeapon() : unit->getLeftHandWeapon());
	if (otherItem == weapon)
	{
		otherItem = nullptr; // (an item held in both hands)
	}
	fillHandLine(_txtWeapon, _txtWeaponAmmo, unit, weapon, weapon && weapon == _fireModeWeapon ? _fireMode : BA_NONE, true);
	fillHandLine(_txtOtherWeapon, _txtOtherAmmo, unit, otherItem, BA_NONE, otherItem && otherItem == offHandWeapon(unit, weapon));
	// The four stats, each as a number and as a bar measured against the soldier's maximum (its
	// scale by the setting "Stat bars", see statBarScale).
	_numTimeUnits->setValue(unit->getTimeUnits());
	_barTimeUnits->setMax(unit->getBaseStats()->tu);
	_barTimeUnits->setValue(unit->getTimeUnits());
	_numEnergy->setValue(unit->getEnergy());
	_barEnergy->setMax(unit->getBaseStats()->stamina);
	_barEnergy->setValue(unit->getEnergy());
	_numHealth->setValue(std::max(0, unit->getHealth())); // (an overkill leaves it below zero)
	_barHealth->setMax(unit->getBaseStats()->health);
	_barHealth->setValue(std::max(0, unit->getHealth()));
	_barHealth->setValue2(unit->getStunlevel()); // stun damage, drawn over the health bar as in the game
	_numMorale->setValue(unit->getMorale());
	_barMorale->setMax(100);
	_barMorale->setValue(unit->getMorale());
	_barMana->setMax(unit->getBaseStats()->mana);
	_barMana->setValue(unit->getMana());
	_barMana->setScale(statBarScale(_state, unit->getBaseStats()->mana, _barMana->getWidth()));
	const int panelMaxima[4] = { unit->getBaseStats()->tu, unit->getBaseStats()->stamina, unit->getBaseStats()->health, 100 };
	Bar *panelBars[4] = { _barTimeUnits, _barEnergy, _barHealth, _barMorale };
	for (int stat = 0; stat < 4; ++stat)
	{
		panelBars[stat]->setScale(statBarScale(_state, panelMaxima[stat], panelBars[stat]->getWidth()));
	}

	updateCheatStats(unit, false);
	// The map keeps animating its health bar behind the first-person panel.
	// Share its exact wound pulse, but clear it immediately on healing or a
	// soldier change. God mode owns the silver bars in both views.
	if (!_statsSilver)
	{
		const bool bleeding = unit == _save->getSelectedUnit() && unit->getFatalWounds() > 0;
		const Uint8 color = bleeding ? _state->_barHealth->getColor() : _state->_barHealthColor;
		if (_barHealth->getColor() != color) _barHealth->setColor(color);
	}
}

/**
 * Updates god-mode colours in either HUD. The classic health bar's wound animation runs before
 * our think and may change its colour, so its silver is reapplied while IDDQD is on.
 */
void FirstPersonMode::updateCheatStats(BattleUnit *unit, bool classic)
{
	const bool silver = unit && !unit->isOut() && invincible(_state, unit) && (!classic || isActive() || iso3DOn());
	bool &wasSilver = classic ? _classicStatsSilver : _statsSilver;
	if (silver == wasSilver && !(classic && silver)) return;
	wasSilver = silver;
	NumberText *numbers[4] = { classic ? _state->_numTimeUnits : _numTimeUnits, classic ? _state->_numEnergy : _numEnergy,
		classic ? _state->_numHealth : _numHealth, classic ? _state->_numMorale : _numMorale };
	Bar *bars[5] = { classic ? _state->_barTimeUnits : _barTimeUnits, classic ? _state->_barEnergy : _barEnergy,
		classic ? _state->_barHealth : _barHealth, classic ? _state->_barMorale : _barMorale, classic ? (_state->_manaBarVisible ? _state->_barMana : nullptr) : _barMana };
	setGodModeStatColors(_state->getPalette(), numbers, bars, 5, classic ? _classicStatColors : _statColors, _statBorders, silver);
}

/**
 * Doom mode's selected soldier is topped up in both 3D views, before the map branch returns.
 * The classic HUD must receive those values too, since the game's update ran before the refill.
 * Existing real-time fuses keep burning on 3DIso, and the cheat key restores normal HUD colours.
 */
void FirstPersonMode::updateDoomCheats(BattleUnit *unit, Uint32 now)
{
	const bool view = isActive() || iso3DOn();
	if (view && doomModeOn() && unit && !unit->isOut() && unit->getFaction() == FACTION_PLAYER)
	{
		if (_save->getSide() == FACTION_PLAYER) applyDoomMode(unit);
		NumberText *numbers[4] = { _state->_numTimeUnits, _state->_numEnergy, _state->_numHealth, _state->_numMorale };
		Bar *bars[4] = { _state->_barTimeUnits, _state->_barEnergy, _state->_barHealth, _state->_barMorale };
		const int values[4] = { unit->getTimeUnits(), unit->getEnergy(), std::max(0, unit->getHealth()), unit->getMorale() };
		const int maxima[4] = { unit->getBaseStats()->tu, unit->getBaseStats()->stamina, unit->getBaseStats()->health, 100 };
		for (int stat = 0; stat < 4; ++stat)
		{
			numbers[stat]->setValue(values[stat]);
			bars[stat]->setMax(maxima[stat]);
			bars[stat]->setValue(values[stat]);
		}
		_state->_barHealth->setValue2(unit->getStunlevel());
	}
	if (view || !doomModeOn()) updateDoomFuses(now);
	updateCheatStats(unit, true);
}

/**
 * Fills one hand's line of the info panel: which hand ("R:" or "L:") and the item's name, and
 * for a gun its ammo right after it (see ammoLabel), such as "R: Rifle 17 | 2 clips (40)". A
 * name too long for the room the ammo leaves on the line is shortened. The line of the weapon
 * that fires is in the weapons' colour; the other hand's line is grey unless it fires along
 * (dual wield). The ammo is red while the gun has no rounds loaded for the mode. The colours
 * are group starts (textColor), as the glyph shades need.
 * @param nameText The line's first text (the hand and the name), at the line's left end.
 * @param ammoText The line's second text (the ammo), placed right after the name.
 * @param unit The soldier.
 * @param item The item in that hand, or null for an empty hand (the line stays empty).
 * @param mode The fire mode whose ammo to show (BA_NONE: the gun's first shot's).
 * @param active True if this hand's weapon fires: the line in the weapons' colour.
 */
void FirstPersonMode::fillHandLine(Text *nameText, Text *ammoText, BattleUnit *unit, BattleItem *item, BattleActionType mode, bool active)
{
	// An empty hand: an empty line.
	if (!item)
	{
		nameText->setText("");
		ammoText->setText("");
		return;
	}

	// The ammo first: the name gets the room it leaves on the line (with a gap of 5 pixels
	// between them), and the ammo goes right after the name.
	const int gap = 5;
	bool loaded = true;
	int tagColor = -1;
	const std::string ammo = ammoLabel(unit, item, mode, loaded, &tagColor);
	const int nameRoom = PanelLineW - (ammo.empty() ? 0 : smallTextWidth(ammo) + gap);
	const std::string name = fitText(handLetter(unit, item) + itemLabel(item), nameRoom);
	if (nameText->getText() != name) nameText->setText(name);
	if (ammoText->getText() != ammo) ammoText->setText(ammo);
	ammoText->setX(nameText->getX() + smallTextWidth(name) + gap);

	// The colours (setting one redraws the text, so only on a change).
	const SDL_Color *palette = _state->getPalette();
	const Uint8 lineColor = active ? _weaponTextColor : textColor(palette, 160, 160, 160);
	const Uint8 ammoColor = !loaded ? textColor(palette, 240, 70, 50) : lineColor;
	if (nameText->getColor() != lineColor) nameText->setColor(lineColor);
	if (ammoText->getColor() != ammoColor) ammoText->setColor(ammoColor);
	if (tagColor >= 0 && ammoText->getSecondaryColor() != tagColor) ammoText->setSecondaryColor((Uint8)tagColor); // (the ammo tag, see ammoTag)
}

/**
 * Works out a gun's ammo as the info panel shows it: the rounds loaded for a fire mode, then
 * the spare clips the soldier carries for it and their rounds together, such as
 * "17 | 2 clips (40)". By the game's own rules:
 * - the rounds are those in the clip loaded in the ammo slot the fire mode uses (a gun can have
 *   several slots); "EMPTY" when that slot has no clip (the game drops a clip once it's spent);
 * - a gun with its rounds built in (no clips) shows its own count, or "∞" when it never runs
 *   out (the game's clip size -1, like the laser weapons), and nothing about clips;
 * - the spare clips are the items in the soldier's inventory (belt, pockets, backpack, the
 *   other hand...) that the gun takes in that slot, by the game's list of compatible ammo (as
 *   reloading and the inventory use it), of whatever kind (armor piercing, incendiary...);
 * - a gun that takes clips of several damage types in that slot says the loaded one's after
 *   its rounds, in two letters in its colour (see ammoTag): "6 [HE] | 2 clips (12)".
 * @param unit The soldier carrying the gun.
 * @param weapon The item.
 * @param mode The fire mode whose ammo slot to show (BA_NONE: the gun's first shot's).
 * @param loaded Set to false when the gun has no rounds loaded for that mode.
 * @param tagColor If not null, set to the ammo tag's colour (the text's secondary colour: the tag
 *   sits between two Unicode::TOK_COLOR_FLIP), a palette index; left alone without a tag.
 * @param compact Only show the loaded slot in the command window.
 * @return The ammo text, empty for an item that isn't a gun.
 */
std::string FirstPersonMode::ammoLabel(const BattleUnit *unit, const BattleItem *weapon, BattleActionType mode, bool &loaded, int *tagColor, bool compact) const
{
	loaded = true;
	const RuleItem *rules = weapon->getRules();
	if (rules->getBattleType() != BT_FIREARM)
	{
		// A primed grenade (or anything with a fuse): PRIMED and the turns its fuse has left, said
		// so ("PRIMED 3 turns"; 0: "PRIMED this turn", it goes off at the end of this turn, once it
		// lies on the ground; the owner, after primed 3 was taken for seconds); one that goes off
		// on landing just PRIMED.
		if (rules->getFuseTimerType() != BFT_NONE && weapon->getFuseTimer() >= 0)
		{
			// Doom mode's real-time fuse: armed and still in hand, its fuse ("FUSE 3s"); burning,
			// the seconds it has left, to a tenth.
			auto doomFuse = _doomFuses.find(weapon->getId());
			if (doomFuse != _doomFuses.end())
			{
				if (!doomFuse->second.lit) return _state->tr("STR_FPS_DOOM_FUSE").arg((int)(doomFuse->second.length / 1000));
				const int tenthsLeft = std::max(0, ((int)doomFuse->second.length - (int)(SDL_GetTicks() - doomFuse->second.lit)) / 100);
				return _state->tr("STR_FPS_PRIMED_SECONDS").arg(std::to_string(tenthsLeft / 10) + "." + std::to_string(tenthsLeft % 10));
			}
			if (rules->getFuseTimerType() == BFT_INSTANT)
			{
				return _state->tr("STR_FPS_PRIMED_INSTANT");
			}
			const int turnsLeft = weapon->getFuseTimer();
			return turnsLeft == 0 ? _state->tr("STR_FPS_PRIMED_THIS_TURN") : turnsLeft == 1 ? _state->tr("STR_FPS_PRIMED_ONE_TURN") : _state->tr("STR_FPS_PRIMED").arg(turnsLeft);
		}
		// Doom mode's real-time grenades primed on throw: one on a timer, not armed yet, burns for
		// the fuse once thrown.
		if (doomModeOn() && Options::fpsDoomPrimeOnThrow && timedGrenade(weapon))
		{
			return _state->tr("STR_FPS_DOOM_FUSE").arg(std::clamp(Options::fpsDoomGrenadeFuse, 1, FirstPerson::DoomFuseMaxSeconds));
		}
		return "";
	}

	// The ammo slot: the fire mode's, or for no shot mode the first shot the gun has (snap,
	// aimed, auto, as the action menu lists them; a guided launcher's is its launch).
	BattleActionType slotMode = mode;
	if (!isShot(slotMode) && slotMode != BA_LAUNCH)
	{
		slotMode = rules->getCostSnap().Time > 0 ? BA_SNAPSHOT : rules->getCostAimed().Time > 0 ? BA_AIMEDSHOT : BA_AUTOSHOT;
	}
	const int slot = weapon->getActionConf(slotMode)->ammoSlot;

	// A shot that uses no ammo at all never runs out.
	if (slot == RuleItem::AmmoSlotSelfUse)
	{
		return _state->tr("STR_FPS_AMMO_UNLIMITED");
	}

	// The rounds loaded: the clip's (or the gun's own), "∞" for a clip that never runs out.
	const BattleItem *clip = weapon->getAmmoForSlot(slot);
	std::string text;
	if (!clip)
	{
		text = _state->tr("STR_FPS_AMMO_EMPTY");
		loaded = false;
	}
	else if (clip->getRules()->getClipSize() < 0)
	{
		text = _state->tr("STR_FPS_AMMO_UNLIMITED");
	}
	else
	{
		text = std::to_string(clip->getAmmoQuantity());
		loaded = clip->getAmmoQuantity() > 0;
	}

	// The loaded clip's damage type, for a gun that takes several (GitHub issue #51).
	Uint8 color = 0;
	const std::string tag = ammoTag(weapon, slot, clip, color);
	if (!tag.empty())
	{
		text += std::string(" ") + Unicode::TOK_COLOR_FLIP + "[" + tag + "]" + Unicode::TOK_COLOR_FLIP;
		if (tagColor) *tagColor = color;
	}

	// Rounds built into the gun: no clips to count.
	if (compact || rules->getCompatibleAmmoForSlot(slot)->empty())
	{
		return text;
	}

	// The spare clips carried for that slot, and their rounds.
	int spareClips = 0, spareRounds = 0;
	for (const BattleItem *item : *unit->getInventory())
	{
		if (item != weapon && rules->getSlotForAmmo(item->getRules()) == slot)
		{
			++spareClips;
			spareRounds += std::max(0, item->getAmmoQuantity());
		}
	}
	return text + " | " + std::string(_state->tr("STR_FPS_SPARE_CLIPS", spareClips).arg(spareRounds));
}

/**
 * The game's reload key in 3D (R): the game's own reload (BattlescapeState::btnReloadClick), and
 * when it loads nothing, the warning line says why (see reloadRefusal), so the key doesn't seem
 * dead. The reload takes a clip from anywhere the soldier carries one (GitHub issue #95, checked:
 * the belt, the backpack, the pockets, the other hand...), and in the big mods one deeper in
 * the inventory costs more time units, which the line then names.
 * @param action The key press, passed on to the game's handler.
 */
void FirstPersonMode::reload(Action *action)
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit || !_state->playableUnitSelected())
	{
		return;
	}
	// The clips in the hands' guns, before and after: a reload fills an ammo slot.
	auto clipsLoaded = [unit]()
	{
		int clips = 0;
		for (const BattleItem *weapon : { unit->getRightHandWeapon(), unit->getLeftHandWeapon() })
			for (int slot = 0; weapon && slot < RuleItem::AmmoSlotMax; ++slot)
				if (weapon->getAmmoForSlot(slot)) ++clips;
		return clips;
	};
	const int before = clipsLoaded();
	_state->btnReloadClick(action);
	if (clipsLoaded() == before)
	{
		const std::string refusal = reloadRefusal(unit);
		if (!refusal.empty()) _state->warningRaw(refusal);
	}
}

/**
 * Why the game's reload (BattleUnit::reloadAmmo) loads nothing for a soldier. It fills an empty
 * ammo slot of the gun in either hand with a clip that fits it, from anywhere the soldier carries
 * one, the one cheapest to reach: its load cost in time units, plus, with the mod's extended
 * reload cost (extendedItemReloadCost: the big mods), the cost of moving it to the hand, as the
 * inventory charges (from the backpack more than from the belt). So it loads nothing when the
 * guns have every slot loaded, when no clip carried fits an empty one, or when the cheapest that
 * does costs more time units than are left.
 * @param unit The soldier.
 * @return The warning line, translated; empty with no gun in hand (or no reason found).
 */
std::string FirstPersonMode::reloadRefusal(const BattleUnit *unit) const
{
	bool gun = false, loaded = true, fits = false;
	int cheapest = INT_MAX;
	for (const BattleItem *weapon : { unit->getRightHandWeapon(), unit->getLeftHandWeapon() })
	{
		if (!weapon || !weapon->isWeaponWithAmmo())
		{
			continue;
		}
		gun = true;
		if (weapon->haveAllAmmo())
		{
			continue;
		}
		loaded = false;
		for (const BattleItem *clip : *unit->getInventory())
		{
			const int slot = weapon->getRules()->getSlotForAmmo(clip->getRules());
			if (slot == -1 || weapon->getAmmoForSlot(slot))
			{
				continue;
			}
			fits = true;
			const int reach = Mod::EXTENDED_ITEM_RELOAD_COST && clip->getSlot()->getType() != INV_HAND ? clip->getMoveToCost(weapon->getSlot()) : 0;
			cheapest = std::min(cheapest, reach + weapon->getRules()->getTULoad(slot));
		}
	}
	if (!gun)
	{
		return "";
	}
	if (loaded)
	{
		return _state->tr("STR_FPS_RELOAD_LOADED");
	}
	if (!fits)
	{
		return _state->tr("STR_FPS_RELOAD_NO_CLIP");
	}
	return cheapest > unit->getTimeUnits() ? std::string(_state->tr("STR_FPS_RELOAD_NO_TU").arg(cheapest)) : "";
}

/**
 * Names the damage type of the clip loaded in a gun's ammo slot in two letters, for a gun that
 * takes clips of more than one damage type there (a player, GitHub issue #51: whether a cannon has
 * normal, explosive or incendiary loaded, at a glance; the owner: two letters in brackets, only for
 * such guns, coloured): the heavy cannon and auto-cannon (AP, HE, IN), the rocket launcher (small
 * and large rockets HE, incendiary IN), TFTD's gas cannon, hydro-jet and torpedo launcher; a rifle
 * or pistol (one type) gets none. The letters come from the type's name as the Ufopaedia gives it
 * in the game's language (a mod's own names included): the first letters of its first two words,
 * or a one-word name's first two letters ("ARMOR PIERCING" AP, "HIGH EXPLOSIVE" HE, "INCENDIARY"
 * IN, "LASER BEAM" LB, X-Com Files' "ELECTRIC" EL); a mod's own type it doesn't name, its number
 * (10 to 19). The colour is the type's (see damageTypeColor).
 * @param weapon The gun.
 * @param slot Its ammo slot.
 * @param clip The clip loaded there, or null for none (no tag).
 * @param color Set to the tag's colour (a group start, see textColor).
 * @return The two letters; empty for no tag.
 */
std::string FirstPersonMode::ammoTag(const BattleItem *weapon, int slot, const BattleItem *clip, Uint8 &color) const
{
	if (!clip || !clip->getRules()->getDamageType())
	{
		return "";
	}

	// Only for a gun whose clips for that slot do more than one type of damage.
	const ItemDamageType type = clip->getRules()->getDamageType()->ResistType;
	const std::vector<const RuleItem*> *compatible = weapon->getRules()->getCompatibleAmmoForSlot(slot);
	bool severalTypes = false;
	for (const RuleItem *ammo : *compatible)
	{
		severalTypes |= ammo->getDamageType() && ammo->getDamageType()->ResistType != type;
	}
	if (!severalTypes || type <= DT_NONE || type >= DAMAGE_TYPES)
	{
		return "";
	}

	// The letters, from the type's name (the Ufopaedia's strings, as ArticleState::getDamageTypeText).
	static const char *const typeNames[DAMAGE_TYPES] = { "STR_DAMAGE_NONE", "STR_DAMAGE_ARMOR_PIERCING", "STR_DAMAGE_INCENDIARY",
		"STR_DAMAGE_HIGH_EXPLOSIVE", "STR_DAMAGE_LASER_BEAM", "STR_DAMAGE_PLASMA_BEAM", "STR_DAMAGE_STUN", "STR_DAMAGE_MELEE",
		"STR_DAMAGE_ACID", "STR_DAMAGE_SMOKE", "STR_DAMAGE_10", "STR_DAMAGE_11", "STR_DAMAGE_12", "STR_DAMAGE_13", "STR_DAMAGE_14",
		"STR_DAMAGE_15", "STR_DAMAGE_16", "STR_DAMAGE_17", "STR_DAMAGE_18", "STR_DAMAGE_19" };
	const std::string name = _state->tr(typeNames[type]);
	std::string tag;
	if (name == typeNames[type])
	{
		tag = std::to_string((int)type); // (a mod's own type with no name)
	}
	else
	{
		// The words, split at spaces and hyphens.
		std::vector<UString> words(1);
		for (UCode character : Unicode::convUtf8ToUtf32(name))
		{
			if (character == ' ' || character == '-') { if (!words.back().empty()) words.emplace_back(); }
			else words.back() += character;
		}
		if (words.back().empty()) words.pop_back();
		UString letters;
		if (words.size() >= 2) letters = { words[0][0], words[1][0] };
		else if (!words.empty()) letters = words[0].substr(0, 2);
		tag = Unicode::convUtf32ToUtf8(letters);
		Unicode::upperCase(tag);
	}

	color = damageTypeColor(type);
	return tag;
}

/**
 * Makes the weapon line of the soldier card: the weapon in the hand that fires, with its ammo
 * (see ammoLabel), such as "R: Rifle 17 | 2 clips (40)" ("L:" for the left hand), the name
 * shortened if the line would not fit the card, and the spare clips left out if even then the
 * name would get under CardWeaponNameMin.
 * @param unit The soldier whose weapon to describe.
 * @param tagColor If not null, set to the ammo tag's colour, if there is one (see ammoLabel).
 * @param lessRoom How much narrower than the card's text the line is (the craft icon before it).
 * @return The weapon line, empty if the soldier's hands are empty.
 */
std::string FirstPersonMode::weaponLabel(BattleUnit *unit, int *tagColor, int lessRoom) const
{
	BattleItem *weapon = activeWeapon(unit);
	if (!weapon)
	{
		return "";
	}
	// The ammo, and the hand and name in the room it leaves on the card (with a space between).
	// With hardly any room left for the name (the craft icon before the line, a long ammo text),
	// the spare clips go: "R: Heavy C. 6 [AP]".
	bool loaded = true;
	std::string ammo = ammoLabel(unit, weapon, BA_NONE, loaded, tagColor);
	int nameRoom = CardW - 8 - lessRoom - (ammo.empty() ? 0 : smallTextWidth(" " + ammo));
	const size_t spareClips = ammo.find(" | ");
	if (nameRoom < CardWeaponNameMin && spareClips != std::string::npos)
	{
		ammo = ammo.substr(0, spareClips);
		nameRoom = CardW - 8 - lessRoom - smallTextWidth(" " + ammo);
	}
	const std::string name = fitText(handLetter(unit, weapon) + itemLabel(weapon), nameRoom);
	return ammo.empty() ? name : name + " " + ammo;
}

/**
 * Shortens a text until it fits a width in the small font: it loses letters from its end and
 * ends in "." instead (a text that fits is left as it is).
 * @param text The text (UTF-8).
 * @param maxWidth The room, in pixels.
 * @return The text, shortened if needed.
 */
std::string FirstPersonMode::fitText(const std::string &text, int maxWidth) const
{
	if (smallTextWidth(text) <= maxWidth)
	{
		return text;
	}
	// Letter by letter (whole characters, not bytes) until it fits with the "." added; spaces
	// left at the end go too.
	UString letters = Unicode::convUtf8ToUtf32(text);
	while (!letters.empty())
	{
		letters.pop_back();
		while (!letters.empty() && letters.back() == ' ') letters.pop_back();
		const std::string shortened = Unicode::convUtf32ToUtf8(letters) + ".";
		if (smallTextWidth(shortened) <= maxWidth)
		{
			return shortened;
		}
	}
	return "";
}

/**
 * Measures a text as the game's Text draws it in the small font: the width of each character
 * (as the font measured its glyph) added up.
 * @param text The text (UTF-8).
 * @return Its width, in pixels.
 */
int FirstPersonMode::smallTextWidth(const std::string &text) const
{
	const Font *font = _game->getMod()->getFont("FONT_SMALL");
	int width = 0;
	for (UCode character : Unicode::convUtf8ToUtf32(text))
	{
		if (character == (UCode)Unicode::TOK_COLOR_FLIP) continue; // (a colour change, see ammoTag)
		width += font->getCharSize(character).w;
	}
	return width;
}

/**
 * Makes the status line of the info panel and the soldier card: the one thing most worth
 * knowing about the soldier right now. In order: a breakdown this turn (panic or berserk: the
 * soldier is out of the player's hands for the turn), then being on fire, then fatal wounds
 * (they bleed every turn and need a medikit), else kneeling.
 * @param unit The soldier to describe.
 * @return The translated status, or an empty string if there's nothing to say.
 */
std::string FirstPersonMode::statusLabel(BattleUnit *unit) const
{
	// A panic or berserk breakdown in this very turn (remembered per soldier by breakdownCam).
	const auto breakdown = _breakdownTurns.find(unit);
	if (breakdown != _breakdownTurns.end() && breakdown->second.first == _save->getTurn())
	{
		return _state->tr(breakdown->second.second ? "STR_FPS_BERSERK" : "STR_FPS_PANIC");
	}
	// On fire.
	if (unit->getFire() > 0)
	{
		return _state->tr("STR_FPS_BURNING");
	}
	// Bleeding: how many fatal wounds.
	if (unit->getFatalWounds() > 0)
	{
		return _state->tr("STR_FPS_WOUNDS").arg(unit->getFatalWounds());
	}
	// Otherwise only kneeling is worth a word.
	return unit->isKneeled() ? std::string(_state->tr("STR_FPS_KNEELING")) : std::string();
}

/**
 * Keeps the armor's part of the top bar up to date: the armor's name, and a button for each
 * thing the armor and the soldier's gear can do. FLY (SWIM under water) for armor that flies,
 * LIGHT for the armor's personal light, NIGHT VISION for everyone,
 * SPECIAL for a weapon built into the armor, TURRET for a unit with a turret
 * (a tank, see toggleTurret). A button shows pressed while its
 * feature is switched on. When a button appears or disappears, the squad buttons are laid out
 * again to make room.
 * @param unit The selected soldier, or null for none (all the buttons hide).
 */
void FirstPersonMode::updateArmorButtons(BattleUnit *unit)
{
	// Which buttons this soldier's armor and gear call for (none outside the 3D view).
	const bool show = isActive() && unit;
	BattleType specialType;
	const bool showFly = show && canFly(unit), showLight = show && unit->getArmor()->getPersonalLightFriend() > 0;
	const bool showSpecial = show && unit->getSpecialIconWeapon(specialType) != nullptr;
	const bool showNight = show;
	const bool showTurret = show && unit->getTurretType() != -1;
	// Show or hide them; any change moves the other buttons on the bar.
	if (showFly != _btnFly->getVisible() || showLight != _btnLight->getVisible()
		|| showNight != _btnNight->getVisible() || showSpecial != _btnSpecial->getVisible() || showTurret != _btnTurret->getVisible())
	{
		_btnFly->setVisible(showFly);
		_btnLight->setVisible(showLight);
		_btnNight->setVisible(showNight);
		_btnSpecial->setVisible(showSpecial);
		_btnTurret->setVisible(showTurret);
		layoutTopBar(); // the squad buttons make room
	}
	if (!show)
	{
		return;
	}
	// The armor's name ("no armor" for the game's placeholder armor). The armors of tanks and of
	// aliens (one under mind control) have no name in the language files: none is shown then,
	// rather than the rules' id ("TANK_ARMOR").
	const std::string &armorType = unit->getArmor()->getType();
	const std::string armorName = armorType == "STR_NONE_UC" ? std::string(_state->tr("STR_FPS_NO_ARMOR")) : std::string(_state->tr(armorType));
	_txtArmor->setText(armorName == armorType ? std::string() : armorName);
	// A toggle button shows pressed when its group pointer points at it. Work out which are on,
	// and redraw the buttons only when that changed.
	TextButton *flyGroup = flightOn(unit) ? _btnFly : nullptr;
	TextButton *lightGroup = _save->getTogglePersonalLight() ? _btnLight : nullptr;
	TextButton *nightGroup = _state->_map->isNightVisionOn() ? _btnNight : nullptr;
	TextButton *turretGroup = turretTurning(unit) ? _btnTurret : nullptr;
	if (flyGroup != _flyButtonGroup || lightGroup != _lightButtonGroup || nightGroup != _nightButtonGroup || turretGroup != _turretButtonGroup)
	{
		_flyButtonGroup = flyGroup;
		_lightButtonGroup = lightGroup;
		_nightButtonGroup = nightGroup;
		_turretButtonGroup = turretGroup;
		_btnFly->invalidate();
		_btnLight->invalidate();
		_btnNight->invalidate();
		_btnTurret->invalidate();
	}
}

/**
 * A soldier's craft icon (setting "Craft icons"; a player, GitHub issue #53: "Craft icons display
 * a very low res version of units, which could help distinguish units seperately"; the owner: on
 * the soldier cards only): the little figure the craft screen shows for the armor the soldier
 * wears (the armor's customArmorPreviewIndex in the mod's CustomArmorPreviews, its first one), or
 * for a tank the tank's (its item's customItemPreviewIndex in CustomItemPreviews), only where the
 * mod draws its own (X-Com Files, XPiratez; the owner: only icons that tell soldiers apart, and
 * in the original games every soldier shares one). It's the armor's, not the craft's, so a base
 * defence's soldiers have theirs too. Its colours are the base screens' palette (PAL_BASESCAPE, as
 * the craft screen draws it), matched to the nearest of the battlescape's; made once per icon.
 * @param unit The unit.
 * @return The icon (CraftIconW by CraftIconH), or null for none.
 */
Surface *FirstPersonMode::craftIcon(const BattleUnit *unit)
{
	if (!unit || !Options::fpsCraftIcons)
	{
		return nullptr;
	}

	// The armor's figure for a soldier, the item's for a tank.
	SurfaceSet *set = nullptr;
	int index = Mod::NO_SURFACE, key = 0;
	if (unit->getGeoscapeSoldier())
	{
		const std::vector<int> &indexes = unit->getArmor()->getCustomArmorPreviewIndex();
		set = _game->getMod()->getSurfaceSet("CustomArmorPreviews", false);
		index = indexes.empty() ? Mod::NO_SURFACE : indexes.front();
		key = index;
	}
	else if (const RuleItem *item = _game->getMod()->getItem(unit->getType()))
	{
		if (item->getVehicleUnit())
		{
			const std::vector<int> &indexes = item->getCustomItemPreviewIndex();
			set = _game->getMod()->getSurfaceSet("CustomItemPreviews", false);
			index = indexes.empty() ? Mod::NO_SURFACE : indexes.front();
			key = CraftIconItemKey + index;
		}
	}
	Surface *frame = set && index >= 0 ? set->getFrame(index) : nullptr;
	if (!frame)
	{
		return nullptr;
	}

	// In the battlescape's colours.
	auto made = _craftIcons.find(key);
	if (made != _craftIcons.end())
	{
		return made->second.get();
	}
	const Palette *basePalette = _game->getMod()->getPalette("PAL_BASESCAPE", false);
	const SDL_Color *from = basePalette ? basePalette->getColors() : _state->getPalette(), *to = _state->getPalette();
	auto icon = std::make_unique<Surface>(CraftIconW, CraftIconH, 0, 0);
	icon->lock();
	for (int y = 0; y < std::min(CraftIconH, frame->getHeight()); ++y)
	{
		for (int x = 0; x < std::min(CraftIconW, frame->getWidth()); ++x)
		{
			const Uint8 color = frame->getPixel(x, y);
			icon->setPixel(x, y, color ? nearestColor(to, from[color].r, from[color].g, from[color].b) : 0);
		}
	}
	icon->unlock();
	return _craftIcons.emplace(key, std::move(icon)).first->second.get();
}

/**
 * Draws a soldier's rank into an icon beside their name (the owner's ask: "the RANK mini symbol
 * of a unit on the right to the unit name", then before it: "less obtrusive"; the info panel's,
 * the soldier card's, the soldier cam's title): a mod's own tiny rank (TinyRanks, 7x7, as XPiratez has; stock OXCE's set is an
 * empty placeholder), or else the game's own battlescape rank badge averaged down to the icon's
 * size (see smallRankBadge; the owner chose it from previews). Drawn again only when the rank
 * shown changes. Aliens, civilians and the like have no rank to show.
 * @param icon The icon (RankIconW by RankIconH).
 * @param unit The unit whose name it follows, or null.
 * @return True if there is a rank to show.
 */
bool FirstPersonMode::drawRankIcon(Surface *icon, const BattleUnit *unit)
{
	// The picture: a mod's tiny rank if it drew one, else the small badge.
	const Soldier *soldier = unit ? unit->getGeoscapeSoldier() : nullptr;
	Surface *picture = nullptr;
	int key = -1; // which picture, to draw it only when it changes (a tiny rank's sprite, or 1000 and the badge's)
	if (soldier)
	{
		SurfaceSet *tinyRanks = _game->getMod()->getSurfaceSet("TinyRanks", false);
		Surface *tiny = tinyRanks ? tinyRanks->getFrame(soldier->getRankSpriteTiny()) : nullptr;
		bool drawn = false;
		for (int y = 0; tiny && !drawn && y < tiny->getHeight(); ++y)
		{
			for (int x = 0; !drawn && x < tiny->getWidth(); ++x) drawn = tiny->getPixel(x, y) != 0;
		}
		if (drawn)
		{
			picture = tiny;
			key = soldier->getRankSpriteTiny();
		}
		else if ((picture = smallRankBadge(soldier->getRankSpriteBattlescape())))
		{
			key = 1000 + soldier->getRankSpriteBattlescape();
		}
	}
	auto shown = _rankDrawn.emplace(icon, -2).first; // (-2: never drawn)
	if (shown->second != key)
	{
		shown->second = key;
		icon->clear();
		if (picture)
		{
			picture->blitNShade(icon, 0, (RankIconH - std::min(RankIconH, picture->getHeight())) / 2); // (a tiny rank in the middle of the height)
		}
	}
	return picture != nullptr;
}

/**
 * The game's own battlescape rank badge (SMOKE.PCK, 26x23 in the original, as the classic HUD
 * shows it), averaged down to RankIconW by RankIconH: each of its pixels the average colour of the
 * badge's pixels under it, matched to the nearest colour of the palette (a corner mostly
 * transparent stays so). Made once per badge.
 * @param sprite The badge's frame in SMOKE.PCK.
 * @return The small badge, or null if the frame isn't there.
 */
Surface *FirstPersonMode::smallRankBadge(int sprite)
{
	auto made = _smallRankBadges.find(sprite);
	if (made != _smallRankBadges.end())
	{
		return made->second.get();
	}
	SurfaceSet *smoke = _game->getMod()->getSurfaceSet("SMOKE.PCK", false);
	Surface *badge = smoke ? smoke->getFrame(sprite) : nullptr;
	Surface *small = nullptr;
	if (badge)
	{
		// The badge's own box (the frame is bigger, transparent round it).
		int left = badge->getWidth(), top = badge->getHeight(), right = -1, bottom = -1;
		for (int y = 0; y < badge->getHeight(); ++y)
		{
			for (int x = 0; x < badge->getWidth(); ++x)
			{
				if (badge->getPixel(x, y) == 0) continue;
				left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y);
			}
		}
		if (right >= left)
		{
			const SDL_Color *palette = _state->getPalette();
			const int badgeW = right - left + 1, badgeH = bottom - top + 1;
			small = new Surface(RankIconW, RankIconH, 0, 0);
			small->setPalette(_state->getPalette());
			small->lock();
			for (int smallY = 0; smallY < RankIconH; ++smallY)
			{
				for (int smallX = 0; smallX < RankIconW; ++smallX)
				{
					// The badge's pixels under this one, their average colour.
					const int x0 = left + smallX * badgeW / RankIconW, x1 = left + std::max(smallX * badgeW / RankIconW + 1, (smallX + 1) * badgeW / RankIconW);
					const int y0 = top + smallY * badgeH / RankIconH, y1 = top + std::max(smallY * badgeH / RankIconH + 1, (smallY + 1) * badgeH / RankIconH);
					int red = 0, green = 0, blue = 0, count = 0, cells = 0;
					for (int y = y0; y < y1; ++y)
					{
						for (int x = x0; x < x1; ++x)
						{
							++cells;
							const Uint8 index = badge->getPixel(x, y);
							if (index == 0) continue;
							red += palette[index].r; green += palette[index].g; blue += palette[index].b; ++count;
						}
					}
					if (count * 2 >= cells)
					{
						small->setPixel(smallX, smallY, nearestColor(palette, red / count, green / count, blue / count));
					}
				}
			}
			small->unlock();
		}
	}
	_smallRankBadges[sprite].reset(small);
	return small;
}

/**
 * Shows the soldier card under the squad button the mouse is over: the soldier's name, status,
 * weapon and the four stats with their bars. With the soldier preview option on, the card also
 * shows a live picture from the soldier's helmet camera (a small second 3D view), or TV static
 * if the soldier is dead or unconscious. The card hides when no squad button is hovered, or
 * while the mouse is captured for mouse look. With no card hovered, a camera popped up on the
 * aliens' turn (see alienTurnCamera, and alienTurnMapCameras on the map) shows the same way, in
 * 3D or on the map, under that soldier's button, with why as their status ("HIT"), looking at
 * what it pops up for (the alien shooting at them, say).
 */
void FirstPersonMode::updateSoldierCard()
{
	// The soldier under the mouse, if any (only a visible button counts, and only with a free
	// cursor).
	BattleUnit *unit = nullptr;
	int cardButton = -1;
	std::string alertStatus;
	bool poppedUp = false; // a camera popped up in the aliens' turn (its own settings), not a hovered card
	if (_hoveredSquadButton >= 0 && _hoveredSquadButton < (int)_btnSquad.size() && _btnSquad[_hoveredSquadButton]->getVisible() && !wantsMouseCapture())
	{
		unit = _squadUnits[_hoveredSquadButton];
		cardButton = _hoveredSquadButton;
	}
	else if (_alertUnit && SDL_GetTicks() < _alertUntil)
	{
		// A popped-up camera: under the soldier's squad button if it shows, else the first.
		for (size_t button = 0; button < _squadUnits.size() && button < _btnSquad.size(); ++button)
		{
			if (_squadUnits[button] == _alertUnit && _btnSquad[button]->getVisible()) cardButton = (int)button;
		}
		if (cardButton < 0 && !_btnSquad.empty()) cardButton = 0;
		unit = cardButton >= 0 ? const_cast<BattleUnit*>(_alertUnit) : nullptr;
		alertStatus = _alertText.empty() ? std::string() : std::string(_state->tr(_alertText));
		poppedUp = true;
	}
	const SquadState state = unit ? squadState(unit) : SQUAD_NONE;
	// The dead and the unconscious: their helmet camera shows only static. But for the soldier
	// looked through going down with "Quick deaths": their fall first (see aimDeathFeed).
	const bool live = unit && unit->getTile() && (state == SQUAD_READY || state == SQUAD_CONTROLLED);
	const bool deathFeed = poppedUp && unit && unit == _deathFeedUnit && SDL_GetTicks() - _deathFeedStart < DeathFeedFallTime;
	if (state == SQUAD_NONE)
	{
		unit = nullptr;
	}
	// The soldier cam (a right click on the button) shows a hovered soldier's camera big, in
	// place of the card; off the bar it closes. A fallen soldier's card stays, with its static.
	if (_hoveredSquadButton < 0 || wantsMouseCapture())
	{
		_soldierCamOpen = false;
	}
	const bool soldierCam = _soldierCamOpen && unit && live && !poppedUp;
	int soldierCamX = 0; // under the button, kept inside the canvas
	if (soldierCam)
	{
		const TextButton *button = _btnSquad[cardButton];
		soldierCamX = std::clamp(button->getX() + button->getWidth() / 2 - _soldierCamFrame->getWidth() / 2, 1, canvasWidth() - _soldierCamFrame->getWidth() - 1);
	}
	updateSoldierCam(soldierCam ? unit : nullptr, soldierCamX);
	if (soldierCam)
	{
		unit = nullptr; // (the card hides)
	}
	// Show the card's parts: the camera view only for a live soldier, the "no signal" text only
	// for a dead camera, and both only with the preview option for a hovered card (a popped-up
	// camera always shows its picture: "Aliens' turn cameras" is its own setting).
	const bool preview = unit && (Options::fpsSoldierPreview || poppedUp);
	// A soldier who burst while the card showed their camera (setting "Obliteration", see BurstFreezeAfter and
	// unitObliterated): the picture runs on a moment, then is held still while the game plays the blast out and for the rest
	// of BurstFrozenTime, then the feed is gone. (Another soldier's picture drawn on the card ends it: the held one is gone.)
	if (unit != _cardBurstUnit && preview && (live || deathFeed)) _cardBurstUnit = nullptr;
	const Uint32 sinceCardBurst = SDL_GetTicks() - _cardBurstAt;
	const bool cardHeld = unit && unit == _cardBurstUnit && !deathFeed && (live || sinceCardBurst < BurstFreezeAfter + BurstFrozenTime);
	// (a burst soldier's card, its feed gone black (setting "Obliteration", see aimDeathFeed), and ever after: NO VIDEO over the
	// black, no static: a camera blown apart has none)
	const bool burstCamera = unit && !live && !deathFeed && !cardHeld && _view->wasObliterated(unit);
	const bool feedGone = (deathFeed && _deathFeedBurst && _preview->feedCut() == FirstPersonView::FeedBlack) || burstCamera;
	const std::string signalText = _state->tr(feedGone ? "STR_FPS_NO_VIDEO" : "STR_FPS_SIGNAL_LOST");
	if (_cardSignal->getText() != signalText)
	{
		_cardSignal->setText(signalText);
		// (NO VIDEO green, as the 3D view's tag; SIGNAL LOST in its own colour, the interface's)
		if (feedGone) _cardSignal->setColor((Uint8)(nearestColor(_state->getPalette(), NoVideoGreen[0], NoVideoGreen[1], NoVideoGreen[2]) & 0xF0));
		else _cardSignal->setColor(_cardSignalColor);
	}
	for (const auto &part : _cardParts)
	{
		part.surface->setVisible(unit && (part.surface != _preview || (preview && (live || deathFeed || cardHeld)))
			&& (part.surface != _cardSignal || (preview && ((!live && !deathFeed && !cardHeld) || feedGone))));
	}
	if (!unit)
	{
		return;
	}
	// Place the card centred under its button, kept inside the canvas.
	const TextButton *button = _btnSquad[cardButton];
	const int cardX = std::clamp(button->getX() + button->getWidth() / 2 - CardW / 2, 1, canvasWidth() - CardW - 1);
	for (const auto &part : _cardParts)
	{
		part.surface->setX(cardX + part.dx);
		part.surface->setY(cardY() + part.dy);
	}
	// Redraw the card's frame and background only when its height changes (taller with the
	// camera view). The colours come from the mod's "firstPerson" interface, element "panel",
	// if it sets them.
	const int cardHeight = preview ? 36 + PreviewH + 4 : 35;
	if (cardHeight != _cardDrawnHeight)
	{
		_cardDrawnHeight = cardHeight;
		Uint8 background, border;
		panelColors(background, border);
		_card->clear();
		_card->drawRect(0, 0, CardW, cardHeight, border);
		_card->drawRect(1, 1, CardW - 2, cardHeight - 2, background);
		if (preview)
		{
			_card->drawRect(3, 35, PreviewW + 2, PreviewH + 2, border); // frame around the camera
		}
	}
	// The text: name, weapon, and a status that says first whether the soldier has fallen or
	// been turned.
	_cardName->setText(unit->getName(_game->getLanguage(), false));
	// The soldier's craft icon first (setting "Craft icons", see craftIcon): the lines move right
	// of it.
	Surface *icon = craftIcon(unit);
	if (icon != _cardIconDrawn)
	{
		_cardIconDrawn = icon;
		_cardIcon->clear();
		if (icon) icon->blitNShade(_cardIcon, 0, 0);
	}
	_cardIcon->setVisible(icon != nullptr);
	const int iconShift = icon ? CraftIconW + CraftIconGap : 0;
	int tagColor = -1;
	_cardWeapon->setText(weaponLabel(unit, &tagColor, iconShift));
	_cardWeapon->setX(cardX + 4 + iconShift);
	if (_cardWeapon->getWidth() != CardW - 8 - iconShift) _cardWeapon->setWidth(CardW - 8 - iconShift);
	if (tagColor >= 0) _cardWeapon->setSecondaryColor((Uint8)tagColor); // (the ammo tag, see ammoTag)
	const std::string status = state == SQUAD_DEAD ? std::string(_state->tr("STR_FPS_DECEASED"))
		: state == SQUAD_ZOMBIE ? std::string(_state->tr("STR_FPS_ZOMBIE"))
		: state == SQUAD_UNCONSCIOUS ? std::string(_state->tr("STR_FPS_UNCONSCIOUS"))
		: state == SQUAD_CONTROLLED ? std::string(_state->tr("STR_FPS_MIND_CONTROLLED"))
		: !alertStatus.empty() ? alertStatus : statusLabel(unit);
	_cardStatus->setText(status);
	// The name gives way to the status beside it (and to the rank before it).
	const bool rankShown = drawRankIcon(_cardRank, unit);
	const int nameWidth = CardW - 8 - iconShift - (status.empty() ? 0 : _cardStatus->getTextWidth() + 4) - (rankShown ? RankIconW + RankIconGap : 0);
	if (nameWidth != _cardName->getWidth())
	{
		_cardName->setWidth(nameWidth);
	}
	_cardRank->setVisible(rankShown);
	_cardRank->setX(cardX + 4 + iconShift);
	_cardName->setX(cardX + 4 + iconShift + (rankShown ? RankIconW + RankIconGap : 0)); // (the icon and rank before the name)
	if (preview && burstCamera)
	{
		// A camera blown apart with its soldier: black (see feedGone above).
		_card->drawRect(4, 36, PreviewW, PreviewH, nearestColor(_state->getPalette(), 0, 0, 0));
	}
	else if (preview && !live && !deathFeed && !cardHeld)
	{
		// Static on the dead camera: every pixel a random grey, new every frame (a linear
		// congruential generator, its top bits picking one of four greys).
		const SDL_Color *palette = _state->getPalette();
		const Uint8 greys[4] = { nearestColor(palette, 20, 20, 20), nearestColor(palette, 70, 70, 70),
			nearestColor(palette, 130, 130, 130), nearestColor(palette, 200, 200, 200) };
		_card->lock();
		for (int noiseY = 0; noiseY < PreviewH; ++noiseY)
		{
			for (int noiseX = 0; noiseX < PreviewW; ++noiseX)
			{
				_cardNoiseSeed = _cardNoiseSeed * 1664525u + 1013904223u;
				_card->setPixel(4 + noiseX, 36 + noiseY, greys[(_cardNoiseSeed >> 28) & 3]);
			}
		}
		_card->unlock();
	}
	// The four stats (time units, energy, health, morale) as numbers and bars, with the stun
	// level over the health bar.
	// (an overkill leaves health below zero)
	const int values[4] = { unit->getTimeUnits(), unit->getEnergy(), std::max(0, unit->getHealth()), unit->getMorale() };
	const int maxima[4] = { unit->getBaseStats()->tu, unit->getBaseStats()->stamina, unit->getBaseStats()->health, 100 };
	for (int stat = 0; stat < 4; ++stat)
	{
		_cardNumbers[stat]->setValue(values[stat]);
		_cardBars[stat]->setMax(maxima[stat]);
		_cardBars[stat]->setValue(values[stat]);
		_cardBars[stat]->setScale(statBarScale(_state, maxima[stat], _cardBars[stat]->getWidth()));
	}
	_cardBars[2]->setValue2(unit->getStunlevel());
	setGodModeStatColors(_state->getPalette(), _cardNumbers, _cardBars, 4, _statColors, _statBorders,
		(isActive() || iso3DOn()) && invincible(_state, unit));

	if (preview && cardHeld && sinceCardBurst >= BurstFreezeAfter)
	{
		_preview->setFeedCut(FirstPersonView::FeedFrozen); // (its last picture held)
	}
	else if (preview && live)
	{
		// (a camera popped up looks at its unit while the squad sees it, then where it was last seen: it went on turning to
		// follow an alien walking out of sight behind the walls for AlertTime, showing the way it went; a player, GitHub
		// issue #300, after #291: "view showing moving units through walls still seems to happen, seems more likely in DEEP
		// interiors", where every few steps take an alien out of a soldier's sight)
		const BattleUnit *lookAt = poppedUp ? _alertLookAt : nullptr;
		if (lookAt && (lookAt->getVisible() || _save->getDebugMode())) chestPoint(lookAt, _alertLookPoint);
		aimHelmetCamera(_preview, unit, nullptr, lookAt && lookAt != unit ? _alertLookPoint : nullptr);
	}
	else if (preview && deathFeed)
	{
		aimDeathFeed(_preview, SDL_GetTicks());
	}
}

/**
 * Points a helmet camera (the card's, the soldier cam, the map camera) through a soldier's eyes,
 * with the main 3D view's settings, and asks for a new picture.
 * @param camera The camera's view.
 * @param unit The soldier, live.
 * @param lookAt A unit to look at (a popped-up camera's alien, say); null: the way the soldier
 *   faces (or, for the soldier the 3D view looks through, the way the view looks).
 * @param lookAtPoint Or a point to look at, in voxels (an aimed action's target tile).
 */
void FirstPersonMode::aimHelmetCamera(FirstPersonView *camera, BattleUnit *unit, const BattleUnit *lookAt, const double *lookAtPoint)
{
	// When it's the soldier we're looking through, copy the 3D camera itself (its eye, and its
	// yaw by turning the camera by the difference), level. (A live feed: never cut, see aimDeathFeed.)
	const bool changedUnit = camera->getCameraUnit() != unit;
	camera->setCameraUnit(unit);
	camera->setFeedCut(FirstPersonView::FeedLive);
	const bool throughView = isActive() && unit == _trackedUnit;
	if (throughView)
	{
		double eye[3];
		_view->getEye(eye);
		camera->setEye(eye[0], eye[1], eye[2]);
		camera->lookAlong(unit->getDirection());
		camera->rotate(_view->getYawDegrees() - camera->getYawDegrees(), 0.0);
	}
	else
	{
		// Anyone else: from their eyes, on the move as far along the step as they are (see
		// helmetEye), looking the way they face.
		double eye[3];
		helmetEye(unit, eye);
		camera->setEye(eye[0], eye[1], eye[2]);
		camera->lookAlong(unit->getDirection());
	}
	// At the unit to look at, if it has a place on the map (its chest, as the view turns to one).
	double point[3];
	if (lookAt && lookAt != unit && chestPoint(lookAt, point))
	{
		camera->lookAt(point);
	}
	else if (lookAtPoint)
	{
		camera->lookAt(lookAtPoint);
	}
	glideHelmetCamera(camera, unit, !throughView);
	// The same view settings as the main 3D view, and night vision if the soldier has it (and no
	// colour or static left from a fall shown on the card, see aimDeathFeed).
	camera->setTint(0.0f);
	camera->setStatic(0.0f);
	camera->setFieldOfView(Options::fpsFieldOfView);
	camera->setSmoothLighting(Options::fpsSmoothLighting);
	camera->setNightVision(unit ? _state->_map->getNightVisionColor() : 0);
	// And the smoke: with the setting "Cameras see as the eyes", as the soldier's eyes see it, as
	// the main view does (a player, GitHub issue #90: an X-Com Files X-Bat's heat vision sees
	// through smoke there, its camera saw none); else as a camera, without the wearer's heat vision.
	camera->setSmokeSight(_save->getTileEngine()->getMaxViewDistance() * 16.0f, Options::fpsCameraEyes ? unit->getVisibilityThroughSmoke() : 0,
		Options::fpsCameraEyes ? unit->getVisibilityThroughFire() : 0);
	camera->setControlHaze(controlHaze(unit, SDL_GetTicks())); // (a unit under our mind control: purple edges)
	// A new picture at most every CameraCardEveryMs (about thirty a second, every other frame at sixty): a card's own frame
	// costs as much as a big view's fixed part (its world sent to the card, its picture back), the map camera's and the
	// soldier's cards in 3DIso near 3 ms of a frame at any size (GitHub issue #288, a frame at 2560x1440 timed part by part).
	const Uint32 now = SDL_GetTicks();
	Uint32 &asked = _cameraAsked[camera];
	// Below 30 FPS the fixed interval redraws the inset on every frame.
	// Leave time for the main view when the soldier is still. Movement,
	// aiming, alerts and a new selection keep the normal live feed (#334).
	const bool idleInset = camera == _mapCamera && _isoView && _isoView->getVisible() && !lookAt && !lookAtPoint
		&& unit && unit->getStatus() == STATUS_STANDING;
	const Uint32 interval = idleInset ? (Uint32)std::clamp(1.6 * _isoBlitMs, (double)CameraCardEveryMs, 120.0) : CameraCardEveryMs;
	if (changedUnit || now - asked >= interval)
	{
		asked = now;
		camera->invalidate();
	}
}

/**
 * Where a soldier's helmet camera is, in voxels: the middle of their tile (or a big unit's four) at their eye height
 * (see eyeHeight); on the move, as far along the step as the game has walked it, as the 3D view draws a walking unit.
 * The game puts a walking unit on the tile ahead half way through the step: a camera on that tile jumped a tile at a
 * time and stood still between, a new picture about once a step (a player's report: "looks to only update every step").
 * @param unit The soldier.
 * @param eye Set to the eye.
 */
void FirstPersonMode::helmetEye(const BattleUnit *unit, double eye[3]) const
{
	const int unitSize = unit->getArmor()->getSize();
	auto feet = [&](Position tile, double out[3]) {
		const Tile *there = _save->getTile(tile);
		out[0] = tile.x * 16.0 + 8.0 * unitSize;
		out[1] = tile.y * 16.0 + 8.0 * unitSize;
		out[2] = tile.z * (double)Position::TileZ - (there ? there->getTerrainLevel() : 0);
	};
	double here[3];
	feet(unit->getPosition(), here);
	eye[0] = here[0];
	eye[1] = here[1];
	eye[2] = eyeHeight(unit);
	if (unit->getStatus() != STATUS_WALKING && unit->getStatus() != STATUS_FLYING)
	{
		return;
	}
	// The eye as high over the feet as it is on the tile the game has them on, the feet between the tile left and the one
	// ahead (a step's phases as the game counts them, see BattleUnit::keepWalking: 8, or 16 for a diagonal on the level).
	double from[3], to[3];
	feet(unit->getLastPosition(), from);
	feet(unit->getDestination(), to);
	const double phases = unit->getVerticalDirection() ? 8.0 : (unit->getDirection() % 2 ? 16.0 : 8.0);
	const double progress = std::clamp((unit->getWalkingPhase() + unit->getDiagonalWalkingPhase()) / phases, 0.0, 1.0);
	for (int axis = 0; axis < 3; ++axis)
	{
		eye[axis] += from[axis] + (to[axis] - from[axis]) * progress - here[axis];
	}
}

/**
 * Glides a helmet camera just aimed (see aimHelmetCamera) to where it was aimed. The game walks a unit on a few times a
 * second and turns it an eighth of a turn at a time: the camera closes part of the way each frame, as the 3D view's units
 * glide (all of it once a frame takes 1/18 of a second). A new soldier, a camera not drawn for a moment and anything far
 * are taken at once.
 * @param camera The camera, aimed.
 * @param unit Its soldier.
 * @param smooth Whether to glide (not when it copies the 3D view, which is smooth itself: then only noted).
 */
void FirstPersonMode::glideHelmetCamera(FirstPersonView *camera, const BattleUnit *unit, bool smooth)
{
	const Uint32 now = SDL_GetTicks();
	if (_helmetGlides.size() > 32)
	{
		// (cameras of screens since closed)
		for (auto it = _helmetGlides.begin(); it != _helmetGlides.end();)
		{
			it = now - it->second.seen > 1000 ? _helmetGlides.erase(it) : std::next(it);
		}
	}
	HelmetGlide &glide = _helmetGlides[camera];
	double eye[3];
	camera->getEye(eye);
	const double yaw = camera->getYawDegrees(), pitch = camera->getPitchDegrees();
	const double jump = std::abs(glide.eye[0] - eye[0]) + std::abs(glide.eye[1] - eye[1]) + std::abs(glide.eye[2] - eye[2]);
	if (smooth && glide.unit == unit && now - glide.seen <= 250 && jump <= 24.0)
	{
		const double follow = std::min(1.0, (now - glide.seen) * 18.0 / 1000.0);
		for (int axis = 0; axis < 3; ++axis)
		{
			glide.eye[axis] += (eye[axis] - glide.eye[axis]) * follow;
		}
		glide.yaw = std::remainder(glide.yaw + std::remainder(yaw - glide.yaw, 360.0) * follow, 360.0);
		glide.pitch += (pitch - glide.pitch) * follow;
		camera->setEye(glide.eye[0], glide.eye[1], glide.eye[2]);
		camera->rotate(std::remainder(glide.yaw - yaw, 360.0), glide.pitch - pitch);
	}
	else
	{
		std::copy(eye, eye + 3, glide.eye);
		glide.yaw = yaw;
		glide.pitch = pitch;
	}
	glide.unit = unit;
	glide.seen = now;
}

/**
 * The soldier cam: a soldier's helmet camera enlarged (a right click on their squad button, or
 * on the map camera, see handleFreeCursor), under the top bar, titled "SOLDIER CAM: name" with a
 * red dot that blinks once a second, and a little TV static over the picture: plainly a camera's
 * feed, not the view the player plays in. Moving along the bar shows each soldier's in turn.
 * Hidden with no soldier.
 * @param unit The soldier (live), or null to hide it.
 * @param frameX Where its frame's left edge goes, in canvas pixels (under the soldier's squad
 *   button, or in the map camera's place).
 */
void FirstPersonMode::updateSoldierCam(BattleUnit *unit, int frameX)
{
	const bool show = unit != nullptr;
	for (Surface *part : { (Surface*)_soldierCamFrame, (Surface*)_soldierCam, (Surface*)_txtSoldierCam })
	{
		part->setVisible(show);
	}
	_soldierCamDot->setVisible(show && SDL_GetTicks() % 1000 < 600);
	_soldierCamRank->setVisible(false); // (shown below, for a soldier with a rank)
	if (!show)
	{
		return;
	}

	_soldierCamFrame->setX(frameX);
	_soldierCamFrame->setY(cardY());
	_soldierCam->setX(frameX + 4);
	_soldierCam->setY(cardY() + 16);
	_soldierCamDot->setX(frameX + 5);
	_soldierCamDot->setY(cardY() + 5);
	// The soldier's rank before the title (after the red dot), the title after it.
	const bool camRank = drawRankIcon(_soldierCamRank, unit);
	_soldierCamRank->setVisible(camRank);
	_soldierCamRank->setX(frameX + 13);
	_soldierCamRank->setY(cardY() + 4 - RankIconRise);
	_txtSoldierCam->setX(frameX + 13 + (camRank ? RankIconW + RankIconGap : 0));
	_txtSoldierCam->setY(cardY() + 4);
	const std::string title = _state->tr("STR_FPS_SOLDIER_CAM").arg(unit->getName(_game->getLanguage(), false));
	if (_txtSoldierCam->getText() != title)
	{
		_txtSoldierCam->setText(title);
	}
	aimHelmetCamera(_soldierCam, unit);
}

/**
 * The map asked for (the game's map button or its key, see FirstPerson::tacticalMap): from the 3D view, with the setting
 * "Tactical map" on, the tactical map opens, the battle's map all over the screen with its units told apart (see
 * FirstPersonMapState): around the soldier the view looks through, with the squad's numbers as its buttons have them
 * and the way the view looks. Else nothing, and the game opens its own map screen.
 * @param state The battlescape screen.
 * @return True if the tactical map was opened.
 */
bool FirstPersonMode::openTacticalMap(BattlescapeState *state)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	// (from the isometric battlescape too with the setting "Tactical map from the isometric view": a player, GitHub
	// issue #217)
	if (!mode || !(mode->isActive() ? Options::fpsTacticalMap : Options::fpsTacticalMapIso))
	{
		return false;
	}
	mode->showTacticalMap();
	return true;
}

/**
 * Opens the tactical map all over the screen (see openTacticalMap; and the Live command feed's minimap maximised),
 * around the selected soldier.
 */
void FirstPersonMode::showTacticalMap()
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (unit)
	{
		_state->_map->getCamera()->centerOnPosition(unit->getPosition());
	}
	_game->pushState(new FirstPersonMapState(_state->_map->getCamera(), _save, _state->_map->reShadeMinimap(7), tacticalMapSetup(true)));
}

/**
 * What the 3D view hands the tactical map (see FirstPersonMapState::Setup): the squad in its buttons' order, the way
 * the view looks, how a soldier is selected, the overlays' magnification, the panel's colours and weapon words, and a
 * helmet camera of the 3D view's own kind if wanted.
 * @param helmetCamera True to give it one (all over the screen), false not (the Live command feed's minimap).
 * @return The setup.
 */
FirstPersonMapState::Setup FirstPersonMode::tacticalMapSetup(bool helmetCamera)
{
	FirstPersonMode *mode = this;
	BattleUnit *unit = _save->getSelectedUnit();
	FirstPersonMapState::Setup setup;
	// (the squad's numbers as the 3D view's buttons have them; from the isometric view, where the buttons may never
	// have been made, the same list)
	setup.squad = mode->isActive() ? mode->_squadUnits : mode->squadList();
	setup.viewYawDegrees = mode->_view->getYawDegrees();
	setup.hasViewYaw = mode->isActive() && unit != nullptr && unit == mode->_trackedUnit;
	setup.select = [mode](BattleUnit *soldier) { mode->selectUnit(soldier); };
	// (everything on it as much bigger as the 3D view's own overlays are on this screen; and a helmet camera of the 3D
	// view's own kind, made as the soldier card's is)
	setup.uiScale = uiScaleFor(Options::baseXResolution, Options::baseYResolution);
	// (the line along its bottom in this panel's own colours for a soldier's name, health, time units and weapon, and
	// the weapon in hand worded as the panel's line words it; the ammo's tag in the line's one colour)
	setup.hasPanelColours = true;
	setup.nameColour = mode->_txtName->getColor();
	setup.healthColour = mode->_statColors[2];
	setup.timeColour = mode->_statColors[0];
	setup.weaponColour = mode->_weaponTextColor;
	setup.weaponWords = [mode](BattleUnit *soldier, bool rounds) -> std::string {
		const BattleItem *weapon = mode->activeWeapon(soldier);
		if (!weapon) return std::string();
		const std::string name = mode->itemLabel(weapon);
		if (!rounds) return name;
		bool loaded = true;
		std::string ammo = mode->ammoLabel(soldier, weapon, BA_NONE, loaded, nullptr);
		ammo.erase(std::remove(ammo.begin(), ammo.end(), Unicode::TOK_COLOR_FLIP), ammo.end());
		return ammo.empty() ? name : name + " " + ammo;
	};
	if (!helmetCamera)
	{
		return setup;
	}
	setup.makeCamera = [mode](State *screen, int width, int height) -> Surface* {
		FirstPersonView *camera = new FirstPersonView(mode->_game, width, height, 0, 0);
		screen->add(camera);
		camera->shareCache(mode->_view); // (first: then the battle doesn't build models of its own)
		camera->useVoxelUnits(mode->_voxelUnits.get());
		camera->setSavedBattleGame(mode->_save);
		camera->setMap(mode->_state->_map);
		camera->setMaxDistance(std::min(30, mode->_game->getMod()->getFirstPerson().getMaxViewDistance()));
		camera->setParticles(false);
		camera->setSignalGlitches(mode->_game->getMod()->getFirstPerson().getSignalLevel(mode->_save->getMissionType()));
		return camera;
	};
	setup.aimCamera = [mode](Surface *camera, BattleUnit *soldier, const BattleUnit *lookAt) {
		mode->aimHelmetCamera(static_cast<FirstPersonView*>(camera), soldier, lookAt);
	};
	return setup;
}

/**
 * The map camera (setting "Map camera"): on the isometric map in the player's turn, the selected
 * soldier's helmet camera in a window at the top left under the top bar (right of OXCE's touch
 * buttons when they show), titled with their name. It looks the way they face or, while an
 * action is being aimed on the map, at the tile under the map's cursor (at the unit there, if
 * it's seen): the target through the soldier's eyes. It's made again when the setting's size
 * or the canvas's changes. The soldier cam opened from it (a right click, see handleFreeCursor) shows the same
 * soldier big in its place until the cursor leaves it or another right click; a squad button's
 * soldier cam wins over it. Hidden in 3D, in the aliens' turn, and with none of the player's
 * units selected.
 */
void FirstPersonMode::updateMapCamera()
{
	BattleUnit *unit = _save->getSelectedUnit();
	const bool show = Options::fpsMapCamera > 0 && !isActive() && !feedWanted() && _save->getSide() == FACTION_PLAYER
		&& unit && unit->getFaction() == FACTION_PLAYER && unit->getTile();
	if (show && (std::min(Options::fpsMapCamera, MapCameraMini) != _mapCameraSize || canvasWidth() != _mapCameraCanvasWidth))
	{
		makeMapCamera(Options::fpsMapCamera);
	}

	// Its place: at the left under the top bar, or right of the touch buttons (screen pixels).
	const int frameX = _state->_btnCtrl->getVisible() ? (int)std::ceil(toCanvasX(MapCameraTouchClear)) : 1;
	_mapCameraFrame->setX(frameX);
	_mapCameraFrame->setY(cardY());
	_mapCamera->setX(frameX + MapCameraBorder);
	_mapCamera->setY(cardY() + MapCameraBorder + MapCameraTitleH);
	_mapCameraDot->setX(frameX + 4);
	_mapCameraDot->setY(cardY() + 4);
	_txtMapCamera->setX(frameX + 12);
	_txtMapCamera->setY(cardY() + 2);

	// The soldier cam opened from it closes when the map camera goes, when a squad button's
	// soldier cam shows (see updateSoldierCard, just before), or when the cursor leaves it.
	const bool squadSoldierCam = _soldierCamFrame->getVisible();
	const bool cursorOnSoldierCam = _cursorX >= frameX && _cursorX < frameX + _soldierCamFrame->getWidth()
		&& _cursorY >= cardY() && _cursorY < cardY() + _soldierCamFrame->getHeight();
	if (!show || squadSoldierCam || !cursorOnSoldierCam)
	{
		_mapSoldierCamOpen = false;
	}
	if (_mapSoldierCamOpen)
	{
		updateSoldierCam(unit, frameX);
	}

	const bool showWindow = show && !_mapSoldierCamOpen;
	for (Surface *part : { (Surface*)_mapCameraFrame, (Surface*)_mapCamera, (Surface*)_txtMapCamera })
	{
		part->setVisible(showWindow);
	}
	_mapCameraDot->setVisible(showWindow && SDL_GetTicks() % 1000 < 600); // (blinking, as the soldier cam's)
	if (!showWindow)
	{
		return;
	}
	const std::string title = unit->getName(_game->getLanguage(), false);
	if (_txtMapCamera->getText() != title)
	{
		_txtMapCamera->setText(title);
	}

	// Where it looks: while an action is aimed, at the tile under the map's cursor (not the
	// soldier's own): the unit there if it's seen, else a little over the tile's floor.
	const BattleUnit *lookAtUnit = nullptr;
	double tilePoint[3];
	const double *lookAtPoint = nullptr;
	if (_state->_battleGame->getCurrentAction()->targeting)
	{
		Position target;
		_state->_map->getSelectorPosition(&target);
		const Tile *tile = _save->getTile(target);
		if (tile && target != unit->getPosition())
		{
			const BattleUnit *there = tile->getUnit();
			if (there && there != unit && there->getVisible())
			{
				lookAtUnit = there;
			}
			else
			{
				tilePoint[0] = target.x * 16.0 + 8.0;
				tilePoint[1] = target.y * 16.0 + 8.0;
				tilePoint[2] = target.z * 24.0 - tile->getTerrainLevel() + MapCameraAimHeight;
				lookAtPoint = tilePoint;
			}
		}
	}
	aimHelmetCamera(_mapCamera, unit, lookAtUnit, lookAtPoint);
}

/**
 * Is a point on the canvas on the map camera (as shown), or on the soldier cam opened from it?
 * There it's the map camera's (see handleFreeCursor), not the map's.
 * @param canvasX The point, in canvas pixels.
 * @param canvasY The same, down.
 * @return True if it is.
 */
bool FirstPersonMode::onMapCamera(int canvasX, int canvasY) const
{
	auto inside = [canvasX, canvasY](const Surface *surface)
	{
		return surface && surface->getVisible() && canvasX >= surface->getX() && canvasX < surface->getX() + surface->getWidth()
			&& canvasY >= surface->getY() && canvasY < surface->getY() + surface->getHeight();
	};
	return inside(_mapCameraFrame) || (_mapSoldierCamOpen && inside(_soldierCamFrame));
}

/**
 * The game's own line at the top left of the screen (its debug messages, and "Bug Hunt mode activated" each turn
 * once that's on; a player: it lay over the top bar's buttons) goes one line down, just under the top bar, in both
 * views: right of OXCE's touch buttons when they show, as the map camera, and under the map camera's window while
 * that's open (the window starts where the line would be). In screen pixels, as the game's own surfaces are placed.
 */
void FirstPersonMode::placeGameLine()
{
	int x = _gameLineX, y = toScreenY(BarY + _bendInset[1] + BarH + readinessInset() + GameLineGap);
	const Surface *window = _mapCameraFrame->getVisible() ? _mapCameraFrame : _minimap.frame;
	if (window && window->getVisible())
	{
		x = toScreenX(window->getX());
		y = toScreenY(window->getY() + window->getHeight() + GameLineGap);
	}
	else if (_state->_btnCtrl->getVisible())
	{
		x = std::max(x, MapCameraTouchClear);
	}
	_state->_txtDebug->setX(x);
	_state->_txtDebug->setY(y);
}

// Keep the corner clear for squad cards and the full-screen tactical views.
// Allocate on first use, then reuse the same indexed surface until a resize.
void FirstPersonMode::updateMinimap(BattleUnit *unit)
{
	auto &frame = _minimap.frame;
	auto &title = _minimap.title;
	const int size = std::clamp(Options::fpsMinimap, 0, 3);
	if (!size || !unit || !unit->getTile() || unit->getFaction() != FACTION_PLAYER || hudHidden()
		|| _save->isPreview() || feedShown() || _card->getVisible() || _soldierCamFrame->getVisible())
	{
		if (frame) { frame->setVisible(false); title->setVisible(false); }
		return;
	}

	// Fit even the large map above the health panel and outside the reticle.
	const int width = std::min(canvasWidth() * (16 + 6*size) / 100, canvasHeight() * (30 + 6*size) / 100) & ~1;
	const int height = (width * 3 / 4) & ~1;
	if (!frame || frame->getWidth() != width + 2*MapCameraBorder)
	{
		Surface *next = cameraFrame(width,height);
		putSurfaceInPlace(frame, next);
		frame = next;
		_minimap.invalidate();
		if (!title)
		{
			title = new Text(width, 9);
			_state->add(title, "textName", "battlescape");
			title->setHighContrast(true);
			_ownSurfaces.insert(title);
		}
		title->setWidth(width-20);
	}
	const int x = std::max(1 + _bendInset[0], _state->_btnCtrl->getVisible() ? (int)std::ceil(toCanvasX(MapCameraTouchClear)) : 1);
	frame->setX(x);
	frame->setY(cardY());
	frame->setVisible(true);
	title->setX(x + MapCameraBorder + 1);
	title->setY(cardY() + 2);
	if (_minimap.titleLevel != unit->getPosition().z)
	{
		_minimap.titleLevel = unit->getPosition().z;
		title->setText(_state->tr("STR_FPS_TMAP_LEVEL").arg(_minimap.titleLevel + 1).arg(_save->getMapSizeZ()));
	}
	title->setVisible(true);
	_minimap.draw(*_save, *unit, _eyeX/16, _eyeY/16, _view->getYawDegrees(), fieldOfViewNow(),
		_zoom > 1.01 || _shotAimLeft || unit->getStatus() == STATUS_AIMING, _state->_map->getProjectile());
}

/**
 * Keeps the banner across the top of the 3D view up to date. It says, in order of importance:
 * BURNING for a moment after the soldier catches fire, ENEMY SPOTTED for a moment after a new
 * enemy comes into sight in the player's turn, or HIDDEN MOVEMENT during the aliens' turn while
 * no enemy is in sight (as the isometric map does). The letters glow and pulse; the alarms
 * (burning, enemy spotted) pulse faster and in red.
 * @param playerTurn True in the player's turn.
 */
void FirstPersonMode::updateBanner(bool playerTurn)
{
	// Pick the text: the first that applies, or none.
	std::string text;
	const bool burning = isActive() && SDL_GetTicks() < _burningBannerUntil;
	if (burning)
	{
		text = _state->tr("STR_FPS_BURNING");
	}
	else if (isActive() && playerTurn && SDL_GetTicks() < _spottedUntil)
	{
		text = _state->tr("STR_FPS_ENEMY_SPOTTED");
	}
	else if (isActive() && !playerTurn)
	{
		// Hidden movement, unless an enemy can be seen (then the view itself shows them), or was a moment ago: an alien
		// stepping in and out of sight blinked it with each step (the map's own screen holds as long, see Map::draw).
		text = _state->tr("STR_HIDDEN_MOVEMENT");
		const Uint32 now = SDL_GetTicks();
		for (BattleUnit *unit : *_save->getUnits())
		{
			if (!unit->isOut() && unit->getFaction() == FACTION_HOSTILE && unit->getVisible())
			{
				_enemySeenUntil = now + 1000;
				break;
			}
		}
		if ((Sint32)(_enemySeenUntil - now) > 0) text.clear();
	}
	// Set the text on the banner and on the glow copies around it, only when it changed.
	if (!text.empty() && _txtBanner->getText() != text)
	{
		_txtBanner->setText(text);
		for (Text *glow : _bannerGlow)
		{
			glow->setText(text);
		}
	}
	// Show the banner and its glow only with something to say.
	_txtBanner->setVisible(!text.empty());
	for (Text *glow : _bannerGlow)
	{
		glow->setVisible(!text.empty());
	}
	if (text.empty())
	{
		return;
	}
	// Glowing letters: a yellow core that pulses towards orange, in a halo going red to purple
	// (enemy spotted and burning pulse faster, in plain red; on the civilians' turn the halo goes
	// between greens, as the map's turn bar turns green then: a player's report, GitHub issue #55).
	// The pulse is a sine of the time: one radian every 160 ms for an alarm, every 450 ms otherwise.
	const SDL_Color *palette = _game->getScreen()->getPalette();
	const bool alarm = playerTurn || burning;
	const double pulsePhase = SDL_GetTicks() / (alarm ? 160.0 : 450.0);
	const double pulse = 0.5 + 0.5 * std::sin(pulsePhase);
	const Uint8 core = pulse > 0.5 ? textColor(palette, 255, 230, 70) : textColor(palette, 255, 170, 40);
	const bool civiliansTurn = !playerTurn && _save->getSide() == FACTION_NEUTRAL;
	const Uint8 halo = alarm ? textColor(palette, 240, 40, 30)
		: civiliansTurn ? (std::sin(pulsePhase * 0.37) > 0 ? textColor(palette, 60, 210, 70) : textColor(palette, 40, 160, 120))
		: (std::sin(pulsePhase * 0.37) > 0 ? textColor(palette, 235, 50, 40) : textColor(palette, 190, 70, 230));
	// Recolour only on change (setting a colour redraws the text).
	if (_txtBanner->getColor() != core)
	{
		_txtBanner->setColor(core);
	}
	for (Text *glow : _bannerGlow)
	{
		if (glow->getColor() != halo) glow->setColor(halo);
	}
	if (_textShadows.front()->getColor() != halo) _textShadows.front()->setColor(halo); // the banner's shadow is part of the halo
}

/**
 * The squad in its buttons' order: everyone who came with the player (the fallen too, so their button keeps its place),
 * then the aliens the player controls right now.
 */
std::vector<BattleUnit*> FirstPersonMode::squadList() const
{
	std::vector<BattleUnit*> squad;
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (unit->getOriginalFaction() == FACTION_PLAYER)
		{
			squad.push_back(unit);
		}
	}
	for (BattleUnit *unit : *_save->getUnits())
	{
		if (unit->getOriginalFaction() != FACTION_PLAYER && unit->getFaction() == FACTION_PLAYER && !unit->isOut())
		{
			squad.push_back(unit);
		}
	}
	return squad;
}

/**
 * Works out which unit each squad button stands for: the player's own units in a stable order
 * (so the numbers don't shift when someone falls), then any aliens under the player's mind
 * control. Makes more buttons (each with an icon surface) when the squad has grown, and updates
 * each button's look when its soldier's state changed: a fallen or turned soldier's button
 * shows an icon instead of the number, in a colour of its own. Lays the bar out again if
 * anything changed.
 */
void FirstPersonMode::refreshSquad()
{
	std::vector<BattleUnit*> squad = squadList();
	// Make a button, an icon and a state slot for every unit beyond the buttons there are
	// (buttons are never removed; spare ones stay hidden).
	while (_btnSquad.size() < squad.size())
	{
		TextButton *button = makeButton(SquadX, 16, std::to_string(_btnSquad.size() + 1));
		button->setGroup(&_squadButtonGroup);
		button->setVisible(false);
		_squadColor = button->getColor();
		_btnSquad.push_back(button);
		Surface *icon = new Surface(7, 8, 0, BarY + 2);
		_state->add(icon);
		icon->setVisible(false);
		_ownSurfaces.insert(icon);
		_topBarSurfaces.insert(icon);
		_squadIcons.push_back(icon);
		_squadStates.push_back(SQUAD_NONE);
	}
	// One unit per button (null for the spare ones).
	squad.resize(_btnSquad.size(), nullptr);
	bool changed = squad != _squadUnits;
	_squadUnits = squad;
	// How each one is: a fallen or turned soldier's button shows an icon instead of the number.
	// A button's colour is the base of a 16-colour group (TextButton shades from it), so pick
	// the group whose fourth shade comes nearest to the wanted colour (weighted distance, green
	// counting most, as the eye sees it).
	const SDL_Color *palette = _state->getPalette();
	auto colorGroupNear = [palette](int red, int green, int blue) {
		int best = 0, bestDist = INT_MAX;
		for (int group = 0; group < 16; ++group)
		{
			const SDL_Color &sample = palette[group * 16 + 3];
			const int dist = (sample.r - red) * (sample.r - red) * 3 + (sample.g - green) * (sample.g - green) * 6 + (sample.b - blue) * (sample.b - blue);
			if (dist < bestDist) { bestDist = dist; best = group; }
		}
		return (Uint8)(best * 16);
	};
	// Restyle the buttons whose soldier's state changed: number or icon, and the colour
	// (orange: mind controlled, grey: dead, blue: unconscious, green: zombie; purple: a unit of the
	// other side under our mind control, as the haze at the view's edges, see controlHaze).
	for (size_t slot = 0; slot < _squadUnits.size(); ++slot)
	{
		const SquadState state = squadState(_squadUnits[slot]);
		if (state == _squadStates[slot]) continue;
		_squadStates[slot] = state;
		changed = true;
		TextButton *button = _btnSquad[slot];
		button->setText(state == SQUAD_READY ? std::to_string(slot + 1) : std::string());
		const bool ourControl = state == SQUAD_READY && _squadUnits[slot]->getOriginalFaction() != FACTION_PLAYER;
		button->setColor(state == SQUAD_CONTROLLED ? colorGroupNear(230, 130, 30) : state == SQUAD_DEAD ? colorGroupNear(120, 120, 120)
			: state == SQUAD_UNCONSCIOUS ? colorGroupNear(90, 120, 170) : state == SQUAD_ZOMBIE ? colorGroupNear(90, 140, 60)
			: ourControl ? colorGroupNear(170, 80, 220) : _squadColor);
		drawSquadIcon(_squadIcons[slot], state);
	}
	if (changed)
	{
		layoutTopBar();
	}
}

/**
 * Lays out the right part of the top bar (canvas pixels). From the right: END, then the
 * armor's buttons (with long labels, or short ones if the bar is too narrow for them), then
 * the squad buttons between the previous and next buttons. The squad buttons take what room
 * is left: ten are shown at once (a window that scrolls over the rest), or more on a screen with
 * room for them at their full width (the owner: "If screen permits we can have more soldier
 * numbers up"), each at least SquadMinW and at most SquadFullW pixels wide. Each button keeps
 * its slot's number. With room to
 * spare (a wide screen, a small squad) the squad's group, previous to next, stands in the
 * middle of the screen (the owner's ask: the left buttons at the left edge, the soldiers in the
 * middle, the right ones at the right edge), moved aside only as far as it must to clear its
 * neighbours; on the original screen a full squad fills the bar as before.
 */
void FirstPersonMode::layoutTopBar()
{
	// The slots with a button: every soldier we came with (the fallen too), and aliens under
	// our control. Hide all the buttons for now; the ones in the window are shown below.
	_squadSlots.clear();
	for (size_t buttonIndex = 0; buttonIndex < _btnSquad.size(); ++buttonIndex)
	{
		const SquadState state = buttonIndex < _squadStates.size() ? _squadStates[buttonIndex] : SQUAD_NONE;
		_btnSquad[buttonIndex]->setVisible(false);
		_squadIcons[buttonIndex]->setVisible(false);
		if (state != SQUAD_NONE) _squadSlots.push_back(buttonIndex);
	}
	const int wantedButtons = std::min<int>(SquadWindow, (int)_squadSlots.size());
	// The suit's buttons, right to left from END. A first pass tries the long labels; if that
	// leaves too little room for the squad buttons, a second pass uses the short ones.
	// freeRight ends up as the right end of the room left for the squad buttons.
	TextButton *suitButtons[5] = { _btnFly, _btnLight, _btnNight, _btnSpecial, _btnTurret };
	// Previous's leftmost place: after INV, wherever INV stands (in HUD's place on the map, see
	// updateTopBar).
	const int squadX = SquadX - (InventoryButtonX - (_isoArtButtonShown ? InventoryButtonX + _bendInset[0] : _btnInventory->getX())) // (3DIso's ART stands in INV's 3D place)
		+ (_isoFreeButtonShown ? ToolButtonW + 1 : 0) // (and FREE after it)
		+ (_isoTurnButtonsShown ? 2 * (IsoTurnButtonW + 1) : 0); // (and the two quarter turns)
	const int squadLeft = squadX + PrevNextW + 1;
	int freeRight = 0;
	for (int pass = 0; pass < 2; ++pass)
	{
		freeRight = canvasWidth() - 1 - EndTurnW - 2 - _bendInset[0];
		for (int suitIndex = 0; suitIndex < 5; ++suitIndex)
		{
			if (!suitButtons[suitIndex]->getVisible()) continue;
			const std::string &label = pass == 0 ? _suitLabelsLong[suitIndex] : _suitLabelsShort[suitIndex];
			suitButtons[suitIndex]->setText(label);
			suitButtons[suitIndex]->setWidth(labelWidth(label));
			freeRight -= suitButtons[suitIndex]->getWidth();
			suitButtons[suitIndex]->setX(freeRight);
			freeRight -= 1;
		}
		if (freeRight - 1 - PrevNextW - squadLeft >= wantedButtons * (SquadMinW + 1)) break;
	}
	// Ten squad buttons between previous and next (as many as fit at the least width), or more
	// if they fit at the full width; the window scrolls over the rest. Work out how many, keep the
	// scroll position inside the slots, and share out the width.
	const int availableWidth = freeRight - 1 - PrevNextW - squadLeft;
	_squadWindow = std::clamp(availableWidth / (SquadMinW + 1), 1, std::max(1, wantedButtons));
	_squadWindow = std::max(_squadWindow, std::min((int)_squadSlots.size(), availableWidth / (SquadFullW + 1)));
	_squadScroll = std::clamp(_squadScroll, 0, std::max(0, (int)_squadSlots.size() - _squadWindow));
	const int buttonWidth = std::clamp(availableWidth / _squadWindow - 1, SquadMinW, SquadFullW);
	// The group's place: centred on the screen, within the room it has (its spare width).
	const int shownButtons = std::min((int)_squadSlots.size() - _squadScroll, _squadWindow);
	const int groupWidth = PrevNextW + 1 + shownButtons * (buttonWidth + 1) + PrevNextW;
	const int spareWidth = std::max(0, availableWidth - shownButtons * (buttonWidth + 1));
	const int groupX = squadX + std::clamp((canvasWidth() - groupWidth) / 2 - squadX, 0, spareWidth);
	// Place previous, the buttons in the window (each with its icon centred on it, shown for a
	// soldier who isn't ready), and next right after them.
	_btnPrev->setX(groupX);
	int buttonX = groupX + PrevNextW + 1;
	for (int slotIndex = _squadScroll; slotIndex < std::min((int)_squadSlots.size(), _squadScroll + _squadWindow); ++slotIndex)
	{
		const size_t buttonIndex = _squadSlots[slotIndex];
		_btnSquad[buttonIndex]->setX(buttonX);
		_btnSquad[buttonIndex]->setWidth(buttonWidth);
		_btnSquad[buttonIndex]->setVisible(true);
		_squadIcons[buttonIndex]->setX(buttonX + (buttonWidth - 7) / 2);
		_squadIcons[buttonIndex]->setVisible(_squadStates[buttonIndex] != SQUAD_READY);
		buttonX += buttonWidth + 1;
	}
	_btnNext->setX(buttonX);
}

/**
 * Scrolls the window of squad buttons by some slots (the mouse wheel over the bar, or following
 * the selected soldier), kept within the slots there are.
 * @param step Slots to scroll: positive towards the later slots, negative towards the first.
 */
void FirstPersonMode::scrollSquad(int step)
{
	const int newScroll = std::clamp(_squadScroll + step, 0, std::max(0, (int)_squadSlots.size() - _squadWindow));
	if (newScroll != _squadScroll)
	{
		_squadScroll = newScroll;
		layoutTopBar();
	}
}

/**
 * The mouse wheel over a soldier's button: moves the soldier card (and the soldier cam, if
 * open) on to the next or previous soldier in the squad's order, round from the last to the
 * first, the dead and the unconscious included, scrolling the window of buttons to keep theirs
 * in it. The cursor stays where it is; moving it onto another button shows that one's soldier.
 * @param step 1 for the next soldier, -1 for the previous.
 * @param cursorX Where the cursor is across the canvas: over a squad button (where to start if no card shows).
 * @param cursorY Where the cursor is down the canvas.
 */
void FirstPersonMode::browseSquad(int step, double cursorX, double cursorY)
{
	// The slot whose card shows now (else the one under the cursor), and the slot a step on,
	// round the ends.
	const TextButton *buttonUnderCursor = buttonAt(cursorX, cursorY);
	const int slotCount = (int)_squadSlots.size();
	int shownSlot = -1, cursorSlot = -1;
	for (int slotIndex = 0; slotIndex < slotCount; ++slotIndex)
	{
		if ((int)_squadSlots[slotIndex] == _hoveredSquadButton) shownSlot = slotIndex;
		if (_btnSquad[_squadSlots[slotIndex]] == buttonUnderCursor) cursorSlot = slotIndex;
	}
	const int fromSlot = shownSlot >= 0 ? shownSlot : cursorSlot;
	if (fromSlot < 0)
	{
		return;
	}
	const int nextSlot = (fromSlot + step % slotCount + slotCount) % slotCount;

	// Bring that soldier's button into the window and show their card.
	if (nextSlot < _squadScroll) scrollSquad(nextSlot - _squadScroll);
	else if (nextSlot >= _squadScroll + _squadWindow) scrollSquad(nextSlot - _squadScroll - _squadWindow + 1);
	_hoveredSquadButton = (int)_squadSlots[nextSlot];

	// The button now under the cursor (the window may have scrolled under it): the card moves
	// back only when the cursor comes onto another one (see trackHover).
	_buttonUnderCursor = buttonAt(cursorX, cursorY);
}

/**
 * Tells how a squad member is: ready, dead, a zombie (killed and turned into one), unconscious,
 * or turned against us by the aliens' mind control. An alien we control is ready while that
 * lasts, and has no button otherwise.
 * @param unit The unit of a squad button, or null.
 * @return Its state; SQUAD_NONE means it gets no button.
 */
FirstPersonMode::SquadState FirstPersonMode::squadState(const BattleUnit *unit) const
{
	// No unit, or one not in this battle.
	if (!unit || unit->isIgnored())
	{
		return SQUAD_NONE; // (left behind in an earlier stage of the mission: not in this battle)
	}
	// An alien: on the squad bar only while under our control and standing.
	if (unit->getOriginalFaction() != FACTION_PLAYER)
	{
		return unit->getFaction() == FACTION_PLAYER && !unit->isOut() ? SQUAD_READY : SQUAD_NONE;
	}
	// Our own soldier, dead (killed outright, or down with no health left).
	if (unit->getStatus() == STATUS_DEAD || (unit->isOut() && unit->getHealth() <= 0))
	{
		return unit->getAlreadyRespawned() ? SQUAD_ZOMBIE : SQUAD_DEAD; // (turned into a zombie when killed)
	}
	// Down but alive: unconscious.
	if (unit->isOut())
	{
		return SQUAD_UNCONSCIOUS;
	}
	// Standing: ours, or the aliens' while under their mind control.
	return unit->getFaction() == FACTION_PLAYER ? SQUAD_READY : SQUAD_CONTROLLED;
}

/**
 * Draws the pixel-art icon (7x8 pixels) that replaces a squad button's number: a skull for the
 * dead (bone white, rotting green for a zombie), a caduceus for the unconscious (a gold staff
 * with green snakes), and an alien face for a soldier under the aliens' mind control (grey
 * skin, black eyes). Other states leave the icon empty.
 * @param icon The icon surface to draw on.
 * @param state The squad member's state.
 */
void FirstPersonMode::drawSquadIcon(Surface *icon, SquadState state)
{
	// The pictures, one string per row: '#' the main ink, 'o' the second ink, '.' transparent.
	static const char *skull[8] = { ".#####.", "#######", "#..#..#", "#..#..#", "###.###", ".#####.", ".#.#.#.", "..###.." };
	static const char *caduceus[8] = { "##.#.##", ".#####.", "...#...", ".##o##.", "o..#..o", ".oo#oo.", "...#...", "..###.." };
	static const char *alien[8] = { "..###..", ".#####.", "#######", "#oo#oo#", "#.o#o.#", ".#####.", "..###..", "...#..." };
	// Pick the picture and its two inks for the state, as the palette's nearest colours.
	const SDL_Color *palette = _state->getPalette();
	const char **art = state == SQUAD_DEAD || state == SQUAD_ZOMBIE ? skull
		: state == SQUAD_UNCONSCIOUS ? caduceus : state == SQUAD_CONTROLLED ? alien : nullptr;
	Uint8 ink = 0, secondInk = 0;
	switch (state)
	{
	case SQUAD_DEAD: ink = nearestColor(palette, 235, 230, 205); break;                                    // bone
	case SQUAD_ZOMBIE: ink = nearestColor(palette, 150, 210, 90); break;                                   // rotting green
	case SQUAD_UNCONSCIOUS: ink = nearestColor(palette, 245, 205, 70); secondInk = nearestColor(palette, 120, 230, 140); break; // gold staff, green snakes
	case SQUAD_CONTROLLED: ink = nearestColor(palette, 180, 200, 175); secondInk = nearestColor(palette, 10, 10, 10); break;   // grey skin, black eyes
	default: break;
	}
	icon->clear();
	if (!art)
	{
		return;
	}
	// Copy the picture onto the icon, pixel by pixel.
	icon->lock();
	for (int iconY = 0; iconY < 8; ++iconY)
	{
		for (int iconX = 0; iconX < 7; ++iconX)
		{
			if (art[iconY][iconX] == '#') icon->setPixel(iconX, iconY, ink);
			else if (art[iconY][iconX] == 'o') icon->setPixel(iconX, iconY, secondInk);
		}
	}
	icon->unlock();
}

int FirstPersonMode::readinessInset() const
{
	return Options::fpsSoldierReadiness && !_feedOverlays ? ReadinessHeight : 0;
}

int FirstPersonMode::cardY() const
{
	return CardY + _bendInset[1] + readinessInset();
}

// Draw on the HUD canvas, using the final button positions after paging,
// scaling and bending. The number buttons keep their original hit areas.
void FirstPersonMode::drawSoldierReadiness(SDL_Surface *target)
{
	if (!readinessInset() || hudHidden() || _save->isPreview() || _btnSquad.empty()) return;
	auto *game = _save->getBattleGame();
	if (!game) return;
	auto *palette = _state->getPalette();
	if (!_readiness || _readiness->getWidth() != target->w)
	{
		_readiness.reset(new Surface(target->w, ReadinessHeight));
		_readiness->setPalette(palette);
	}
	Surface &strip = *_readiness;
	strip.clear();
	strip.setY(BarY + BarH + _bendInset[1]);
	const Uint8 dark = inkColor(palette, 12, 16, 24)+3, grey = inkColor(palette, 140, 145, 150)+3;
	const Uint8 green = inkColor(palette, 50, 225, 75)+3, gold = inkColor(palette, 255, 205, 30)+3;
	const Uint8 blue = inkColor(palette, 50, 140, 255)+3, white = inkColor(palette, 245, 245, 245)+3;
	const Uint8 alarm = inkColor(palette, SDL_GetTicks() % 1100 < 550 ? 255 : 125, 30, 20)+3;
	const bool reserved = _save->getTUReserved() != BA_NONE || _save->getKneelReserved();
	for (size_t i = 0; i < _squadUnits.size(); ++i)
	{
		BattleUnit *unit = _squadUnits[i];
		const TextButton *button = _btnSquad[i];
		if (!button->getVisible() || _squadStates[i] != SQUAD_READY || squadState(unit) != SQUAD_READY) continue;
		const int l = button->getX(), w = button->getWidth()-1;
		const int total = std::max(1, (int)unit->getBaseStats()->tu);
		const int left = std::max(0, unit->getTimeUnits());
		const bool done = !unit->reselectAllowed();
		const BattleItem *item = activeWeapon(unit);
		const bool empty = item && !item->haveAnyAmmo();
		int keep = 0;
		if (reserved && !done)
		{
			auto cost = game->playerReserve(unit);
			if (cost.Time > 0 && cost.haveTU()) keep = cost.Time;
		}

		// Blue is the retained portion of the remaining TU. The lower edge
		// pulses independently, including when a soldier has no TU left.
		strip.drawRect(l, 0, w, ReadinessHeight, dark);
		const int x = l + (done ? 6 : 1);
		const int track = std::max(1, l + w - x - (empty ? 5 : 1));
		auto length = [&](int tu) { return tu > 0 ? std::clamp((track*tu + total/2)/total, 1, track) : 0; };
		const int fill = length(left), held = length(keep);
		if (fill) strip.drawRect(x, 1, fill, 3, done ? grey : ((left-keep)*4 <= total ? gold : green));
		if (held) strip.drawRect(x, 1, held, 3, blue);
		if (done)
		{
			strip.drawLine(l, 2, l+2, 4, white);
			strip.drawLine(l+2, 4, l+5, 1, white);
		}
		if (empty)
		{
			const int right = l + w - 4;
			strip.drawRect(right, 1, 3, 4, gold);
			strip.drawRect(right+1, 2, 1, 2, dark);
			strip.setPixel(right+1, 0, gold);
		}
		if (unit->getFatalWounds() > 0 || unit->getFire() > 0) strip.drawRect(l, ReadinessHeight-1, w, 1, alarm);
	}
	strip.blit(target);
}

/**
 * Keeps the top bar in sync with the game every frame: the squad buttons (see refreshSquad),
 * the window of squad buttons scrolled to show the selected soldier, the selected soldier's
 * button pressed, the HUD toggle only in 3D, END in every view,
 * and the view button saying where a click takes you (Iso or 3D).
 * @param selected The selected unit, or null.
 */
void FirstPersonMode::updateTopBar(BattleUnit *selected)
{
	applyBendInset();
	refreshSquad();
	// The window of squad buttons follows the selected soldier: when another soldier is
	// selected, scroll just far enough to bring their button into the window.
	if (selected != _squadScrolledTo)
	{
		_squadScrolledTo = selected;
		for (int slotIndex = 0; slotIndex < (int)_squadSlots.size(); ++slotIndex)
		{
			if (_squadUnits[_squadSlots[slotIndex]] != selected) continue;
			if (slotIndex < _squadScroll) scrollSquad(slotIndex - _squadScroll);
			else if (slotIndex >= _squadScroll + _squadWindow) scrollSquad(slotIndex - _squadScroll - _squadWindow + 1);
		}
	}

	// The selected soldier's button shows pressed (the group pointer points at it); redraw the
	// buttons when that changes.
	TextButton *squadGroup = nullptr;
	for (size_t buttonIndex = 0; buttonIndex < _btnSquad.size(); ++buttonIndex)
	{
		if (_squadUnits[buttonIndex] && _squadUnits[buttonIndex] == selected)
		{
			squadGroup = _btnSquad[buttonIndex];
		}
	}
	if (squadGroup != _squadButtonGroup)
	{
		_squadButtonGroup = squadGroup;
		for (auto *button : _btnSquad)
		{
			button->invalidate();
		}
	}

	// The HUD button: pressed while the classic HUD is drawn, shown only in 3D (on the map INV
	// takes its place, no gap left, and the bar is laid out again). The view button
	// names the view a click switches to.
	const bool active = isActive();
	const int inventoryX = (active ? InventoryButtonX : HudButtonX) + _bendInset[0];
	// (3DIso research: ART after INV on the map while 3DIso shows, see updateIsoView)
	const bool artShown = !active && iso3DOn() && _isoView->getVisible();
	_btnIsoArt->setVisible(artShown);
	_isoArtIcon->setVisible(artShown);
	// (and FREE after it, where the free camera can be had: with the extra "turn")
	const bool freeShown = artShown && _isoExtrasOn && (_isoExtras & FirstPersonView::IsoExtraTurn);
	_btnIsoFree->setVisible(freeShown);
	// (and the two quarter turns after it, where it shows)
	for (int side = 0; side < 2; ++side)
	{
		(side == 0 ? _btnIsoTurnLeft : _btnIsoTurnRight)->setVisible(freeShown);
		_isoTurnIcons[side]->setVisible(freeShown);
	}
	updateIsoFreeMarks(); // (3DIso research: the free camera's marks)
	TextButton *artGroup = _isoArt3D == 0 ? _btnIsoArt : nullptr;
	if (artGroup != _isoArtButtonGroup)
	{
		_isoArtButtonGroup = artGroup;
		_btnIsoArt->invalidate();
	}
	TextButton *freeGroup = _isoFree ? _btnIsoFree : nullptr;
	if (freeGroup != _isoFreeButtonGroup)
	{
		_isoFreeButtonGroup = freeGroup;
		_btnIsoFree->invalidate();
	}
	if (_btnInventory->getX() != inventoryX || artShown != _isoArtButtonShown || freeShown != _isoFreeButtonShown || freeShown != _isoTurnButtonsShown)
	{
		_btnInventory->setX(inventoryX);
		_isoArtButtonShown = artShown;
		_isoFreeButtonShown = freeShown;
		_isoTurnButtonsShown = freeShown;
		if (freeShown) drawIsoTurnIcons(); // (in the palette of now)
		layoutTopBar();
	}
	TextButton *hudGroup = _classicHud ? _btnHud : nullptr;
	if (hudGroup != _hudButtonGroup)
	{
		_hudButtonGroup = hudGroup;
		_btnHud->invalidate();
	}
	_btnHud->setVisible(active);
	// END anchors the right end of the bar in every view, including 3DIso.
	// Its click uses the same native handler as the bottom HUD. On the map it gives way to the game's
	// own Launch button in that corner while a guided missile is aimed (it covered it: the click ended the turn).
	_btnEndTurn->setVisible(active || !_state->_btnLaunch->getVisible());
	// (with the Live command feed the button takes turns between the feed and the full 3D view)
	const bool feedTurns = Options::fpsCommandFeed && !vrOn();
	_btnView->setText(_state->tr(feedTurns ? (feedShown() ? "STR_FPS_BUTTON_3D" : "STR_FPS_BUTTON_FEED") : active ? "STR_FPS_BUTTON_ISO" : "STR_FPS_BUTTON_3D"));
}

/**
 * Finds which of our top bar buttons is under a point, if any. Only visible buttons count.
 * @param x The point's x, in canvas pixels.
 * @param y The point's y, in canvas pixels.
 * @return The button under the point, or null.
 */
TextButton *FirstPersonMode::buttonAt(double x, double y) const
{
	// With the 3D HUD hidden there's no top bar to click (nor hover, so no soldier card).
	if (hudHidden())
	{
		return nullptr;
	}
	// Is the point inside this button's rectangle (and is the button showing)?
	auto inside = [&](const TextButton *button) {
		return button->getVisible() && x >= button->getX() && x < button->getX() + button->getWidth()
			&& y >= button->getY() && y < button->getY() + button->getHeight();
	};
	// The fixed buttons first, then the squad buttons.
	for (TextButton *button : { _btnView, _btnHud, _btnInventory, _btnIsoArt, _btnIsoFree, _btnIsoTurnLeft, _btnIsoTurnRight, _btnEndTurn, _btnFly, _btnLight, _btnNight, _btnSpecial, _btnTurret, _btnPrev, _btnNext })
	{
		if (inside(button)) return button;
	}
	for (TextButton *button : _btnSquad)
	{
		if (inside(button)) return button;
	}
	return nullptr;
}

/**
 * Acts on a click on one of our top bar buttons. Most hand the click to the battlescape's own
 * button of the same job (inventory, end turn, personal light, special weapon, previous and
 * next soldier), so the game's rules for it apply; the view, HUD, flight and night vision
 * buttons are ours, and a squad button selects its soldier.
 * @param button The button clicked.
 * @param action The click, handed on to the battlescape's handlers.
 */
void FirstPersonMode::buttonClicked(TextButton *button, Action *action)
{
	// One branch per button (the squad buttons last).
	if (button == _btnView)
	{
		toggleView();
	}
	else if (button == _btnHud)
	{
		setClassicHud(!_classicHud);
	}
	else if (button == _btnIsoArt)
	{
		toggleIsoArt(); // (3DIso research: our 3D art or the original art)
	}
	else if (button == _btnIsoFree)
	{
		setIsoFree(!_isoFree); // (3DIso research: the free camera)
	}
	else if (button == _btnIsoTurnLeft || button == _btnIsoTurnRight)
	{
		_isoTurnClicks += button == _btnIsoTurnLeft ? 1 : -1; // (3DIso: the HUD arrows' commands exchanged; a quarter, smoothly: see updateIsoView)
	}
	else if (button == _btnInventory)
	{
		if (_feed) releaseFeedItem(); // (an item held in the Live command feed's inventory window goes back first)
		_state->btnInventoryClick(action);
	}
	else if (button == _btnEndTurn)
	{
		_state->btnEndTurnClick(action);
	}
	else if (button == _btnFly)
	{
		toggleFlight(_save->getSelectedUnit());
	}
	else if (button == _btnLight)
	{
		_state->btnPersonalLightingClick(action);
	}
	else if (button == _btnNight)
	{
		toggleNightVision();
	}
	else if (button == _btnSpecial)
	{
		_state->btnSpecialClick(action);
	}
	else if (button == _btnTurret)
	{
		toggleTurret(_save->getSelectedUnit());
	}
	else if (button == _btnPrev)
	{
		_state->btnPrevSoldierClick(action);
	}
	else if (button == _btnNext)
	{
		_state->btnNextSoldierClick(action);
	}
	else
	{
		// A squad button: select the soldier it stands for (buttons of empty slots do nothing).
		for (size_t buttonIndex = 0; buttonIndex < _btnSquad.size(); ++buttonIndex)
		{
			if (button == _btnSquad[buttonIndex] && _squadUnits[buttonIndex])
			{
				selectUnit(_squadUnits[buttonIndex]);
			}
		}
	}
}

/**
 * Selects a soldier from the squad bar, the same way the battlescape's next-soldier button
 * does: the isometric camera centres on them, any action in progress is cancelled, and the
 * cursor is set up for the new soldier. Nothing happens while the battlescape's buttons are
 * locked (the aliens' turn, an action running, a shot in flight, a panic not yet dealt with),
 * or for a soldier who is down or not under the player's control.
 * @param unit The soldier to select.
 */
void FirstPersonMode::selectUnit(BattleUnit *unit)
{
	// Only a soldier the player can command, and only when the game takes orders.
	if (!_state->allowButtons() || unit->isOut() || unit->getFaction() != FACTION_PLAYER)
	{
		return;
	}
	// Select them, as BattlescapeState's next-soldier button does.
	_save->setSelectedUnit(unit);
	_state->updateSoldierInfo();
	if (!feedShown()) // (the Live command feed's drone stays where the player flies it: FLY TO goes to the soldier)
	{
		_state->_map->getCamera()->centerOnPosition(unit->getPosition());
	}
	_state->_battleGame->cancelAllActions();
	_state->_battleGame->getCurrentAction()->actor = unit;
	_state->_battleGame->setupCursor();
}

/**
 * Hands the 3D view the visible enemies with their numbers, so it marks them. The numbers are
 * those of the classic HUD's buttons on the right (one per enemy the squad sees), so a marker in
 * the 3D view and a button on the classic HUD always agree; and so do their colours (setting
 * "Enemy markers", a player, GitHub issue #117: "to reflect iso parity"): the game lists first the
 * enemies the selected soldier sees, its red buttons, then the others the squad sees, green (see
 * BattlescapeState::updateSoldierInfo). As the map: the markers red and green as those buttons;
 * Clear shot, the default: the green ones the soldier has a clear line to yellow (see
 * clearLineOfFire); All red: every enemy's red, as before. An enemy nobody sees has no button, so
 * no marker. The game's buttons for our own come after them, the wounded's blue (fatal wounds, or
 * burning with the game's option to show it so), then purple for those about to pass out (stunned
 * to three quarters of their health, or out cold with their health draining): with the setting
 * "Wounded markers" (a player on #117: "wounded having their own markers as blue, as iso"), each
 * of those buttons showing marks its unit too, in its colour, with its number; a body over where
 * it lies, a body carried (it has no place: the game's button centres the map on whoever carries
 * it) over its carrier. Never over the soldier looked through (the view doesn't mark the unit it
 * looks through), and none of them with the HUD hidden, as the enemies' own.
 */
void FirstPersonMode::updateEnemyMarkers()
{
	const int colors = std::clamp(Options::fpsEnemyMarkers, 0, 2);
	BattleUnit *viewer = _save->getSelectedUnit();
	std::vector<FirstPersonView::EnemyMarker> markers;
	std::vector<BattleUnit*> squadSeen; // the enemies the soldier doesn't see, marked green or yellow
	for (int buttonIndex = 0; buttonIndex < _state->_numberOfEnemiesTotal && buttonIndex < BattlescapeState::VISIBLE_MAX; ++buttonIndex)
	{
		BattleUnit *enemy = _state->_visibleUnit[buttonIndex];
		if (!enemy || enemy->isOut() || !_state->_btnVisibleUnit[buttonIndex]->getVisible() || hudHidden())
		{
			continue;
		}
		FirstPersonView::MarkerKind kind = FirstPersonView::MarkerSeen;
		if (colors > 0 && buttonIndex >= _state->_numberOfDirectlyVisibleUnits)
		{
			kind = FirstPersonView::MarkerSquadSeen;
			if (colors == 2 && viewer && enemy->getFaction() == FACTION_HOSTILE)
			{
				squadSeen.push_back(enemy);
			}
		}
		markers.push_back({ enemy, buttonIndex + 1, kind });
	}

	// Clear shot: the answers kept for the enemies still marked, the others let go; then one answer worked out
	// afresh this frame, the most needed: one for an enemy with none (or one for another soldier, from another place
	// or facing, or for the enemy elsewhere) first, else the oldest once older than LineOfFireRefresh. The others keep
	// the answers they have (an enemy with none yet stays green for the frames until its turn).
	for (auto answer = _lineOfFire.begin(); answer != _lineOfFire.end();)
	{
		answer = std::find(squadSeen.begin(), squadSeen.end(), answer->first) == squadSeen.end() ? _lineOfFire.erase(answer) : std::next(answer);
	}
	const Uint32 now = SDL_GetTicks();
	BattleUnit *ask = nullptr;
	bool askOutdated = false;
	Uint32 askAge = 0;
	for (BattleUnit *enemy : squadSeen)
	{
		auto known = _lineOfFire.find(enemy);
		const bool outdated = known == _lineOfFire.end() || known->second.viewer != viewer || known->second.from != viewer->getPosition()
			|| known->second.direction != viewer->getDirection() || known->second.to != enemy->getPosition();
		const Uint32 age = outdated ? 0 : now - known->second.time;
		if ((outdated && !askOutdated) || (!outdated && !askOutdated && age >= LineOfFireRefresh && age > askAge))
		{
			ask = enemy;
			askOutdated = outdated;
			askAge = age;
		}
	}
	if (ask)
	{
		_lineOfFire[ask] = { viewer, viewer->getPosition(), ask->getPosition(), viewer->getDirection(), now, clearLineOfFire(viewer, ask) };
	}
	for (auto &marker : markers)
	{
		auto known = _lineOfFire.find(marker.unit);
		if (marker.kind == FirstPersonView::MarkerSquadSeen && known != _lineOfFire.end() && known->second.viewer == viewer && known->second.clear)
		{
			marker.kind = FirstPersonView::MarkerLineOfFire;
		}
	}

	// Wounded markers: our own the game shows a blue or purple button for, read off the buttons as the game colours
	// them (see BattlescapeState::blinkVisibleUnitButtons).
	if (Options::fpsWoundedMarkers == 1 && !hudHidden())
	{
		for (int buttonIndex = _state->_numberOfEnemiesTotal; buttonIndex < BattlescapeState::VISIBLE_MAX; ++buttonIndex)
		{
			BattleUnit *own = _state->_visibleUnit[buttonIndex];
			if (!own || !_state->_btnVisibleUnit[buttonIndex]->getVisible())
			{
				continue;
			}
			const FirstPersonView::MarkerKind kind = buttonIndex < _state->_numberOfEnemiesTotalPlusWounded ? FirstPersonView::MarkerWounded : FirstPersonView::MarkerPassingOut;
			// (a body carried: the unit with it in its inventory, as the game's button finds it, see BattlescapeState::btnVisibleUnitClick)
			const BattleUnit *carrier = nullptr;
			if (own->getPosition() == TileEngine::invalid)
			{
				for (BattleUnit *unit : *_save->getUnits())
				{
					if (!unit->isOut() && std::any_of(unit->getInventory()->begin(), unit->getInventory()->end(), [own](BattleItem *item) { return item->getUnit() == own; }))
					{
						carrier = unit;
						break;
					}
				}
			}
			markers.push_back({ own, buttonIndex + 1, kind, carrier });
		}
	}
	_view->setMarkers(markers);
	if (_isoView) _isoView->setMarkers(markers); // (3DIso's extra, research)
}

/**
 * Setting "Enemy markers", Clear shot: has the soldier a clear line to an enemy the squad sees
 * and he doesn't? The first half of the game's own sight test (TileEngine::visible): the enemy in
 * his view's cone (BattleUnit::checkViewSector, the game's 90 degrees) and a line from his eyes
 * reaching some part of it past walls, objects and other units (TileEngine::canTargetUnit, the
 * lines the game's sight and the aliens' aim walk). Then the second half failed for him: what
 * smoke, fire, the dark, camouflage and the distance do to his sight. Only ever asked of an enemy
 * the game shows (one with a green button): nothing about one nobody sees.
 * @param viewer The soldier looked through.
 * @param enemy The enemy.
 * @return True if the line is clear.
 */
bool FirstPersonMode::clearLineOfFire(BattleUnit *viewer, BattleUnit *enemy) const
{
	TileEngine *tileEngine = _save->getTileEngine();
	const bool turret = Options::strafe && viewer->getTurretType() > -1; // (as the game's own sight turns with a tank's turret)
	Position eyes = tileEngine->getSightOriginVoxel(viewer);
	const int size = enemy->getArmor()->getSize();
	for (int x = 0; x < size; ++x)
	{
		for (int y = 0; y < size; ++y)
		{
			const Position part = enemy->getPosition() + Position(x, y, 0);
			Tile *tile = _save->getTile(part);
			Position reached;
			if (tile && viewer->checkViewSector(part, turret) && tileEngine->canTargetUnit(&eyes, tile, &reached, viewer, false))
			{
				return true;
			}
		}
	}
	return false;
}

/**
 * Setting "Damage numbers": a shot, a blow or a blast hurt a unit (TileEngine::hitUnit, after the
 * damage: the health lost, the armour taken off and the stun taken are the game's own), in either
 * view, whoever struck: its numbers rise over it from now on, in 3D and on the map (see
 * FirstPersonDamageNumbers.cpp), if the squad sees it: a unit standing as the game says (our own
 * always, an enemy or a civilian while in sight), a body lying on the floor if its tile is in
 * sight of one of ours. They rise from just over the unit's head as it is (kneeling, flying), a
 * body's from a little over the floor; a body carried has no place of its own and shows none.
 * @param state The battlescape screen (null while the battle is made).
 * @param unit The unit hurt.
 * @param healthLost The health it lost.
 * @param armorLost The armour points it lost (the side struck).
 * @param stunTaken The stun it took.
 * With "Damage numbers" Overkill, a hit that took more health than the unit had (a killing blow: most of the game's damage
 * types stop the health at 0) shows the health it had in red and the rest in orange after it, "+30" (a player, GitHub
 * issue #262: "show the ACTUAL raw damage roll, to know how much overkill was done").
 * @param shieldLost The points its energy shield lost (a mod's, see FirstPerson::shieldPoints).
 * @param healthDealt The health the hit took before the game's floor (see FirstPerson::noteHealthDamage).
 * @param type The hit's damage type.
 */
void FirstPersonMode::unitDamaged(BattlescapeState *state, const BattleUnit *unit, int healthLost, int armorLost, int stunTaken, int shieldLost, int healthDealt, const RuleDamageType *type)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	// (each hit noted for its frame, in 3D and 3DIso, a shotgun's pellets each: its flinch, and the blood or sparks of one that
	// wounds, one taking health with a damage type that can wound; see FirstPersonView::watchUnits)
	if (mode && unit && (healthLost > 0 || stunTaken > 0))
	{
		const bool wounds = healthLost > 0 && type && type->ToWound > 0.0f;
		for (FirstPersonView *view : { mode->_view, mode->_isoView })
		{
			if (view) view->noteHit(unit, wounds);
		}
	}
	if (!mode || !Options::fpsDamageNumbers || !unit)
	{
		return;
	}
	const Position position = unit->getPosition();
	const Tile *tile = mode->_save->getTile(position);
	if (!tile)
	{
		return;
	}
	const bool lying = unit->getStatus() == STATUS_UNCONSCIOUS || unit->getStatus() == STATUS_DEAD;
	if (lying ? tile->getVisible() <= 0 : !unit->getVisible())
	{
		return;
	}
	const int size = unit->getArmor()->getSize();
	const double head[3] = { position.x * 16.0 + 8.0 * size, position.y * 16.0 + 8.0 * size,
		position.z * 24.0 - tile->getTerrainLevel() + (lying ? 4.0 : unit->getFloatHeight() + unit->getHeight() + 2.0) };
	// (Overkill: the health it had is the red number, past it the orange; the game's own overkill below 0, which some damage
	// types allow, counts as past it too)
	int overkill = 0;
	if (Options::fpsDamageOverkill)
	{
		const int healthHad = unit->getHealth() + healthLost;
		const int healthShown = std::clamp(healthLost, 0, std::max(0, healthHad));
		overkill = std::max(0, std::max(healthLost, healthDealt) - healthShown);
		healthLost = healthShown;
	}
	mode->_damageNumbers.add(head, position.z, healthLost, armorLost, stunTaken, shieldLost, overkill, SDL_GetTicks());
}

/**
 * Setting "Damage numbers": draws the numbers rising over the units hit on the isometric map
 * (Map::drawTerrain, over all it draws): each from the point over the unit's head where it was
 * hit, as the map's camera puts it on the screen, in the game's small font at the map's own size;
 * none on a level above the one the map shows. Numbers that would overlap step up over the newer
 * ones (see placeDamageNumbers).
 * @param state The battlescape screen.
 * @param surface The map's surface (locked).
 * @param camera The map's camera.
 */
void FirstPersonMode::drawMapDamageNumbers(BattlescapeState *state, Surface *surface, const Camera *camera)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !Options::fpsDamageNumbers || mode->_damageNumbers.numbers().empty()
		|| (mode->_isoView && mode->_isoView->shown() && !mode->isActive()))
	{
		return;
	}
	const std::vector<FirstPerson::DamageNumber> &numbers = mode->_damageNumbers.numbers();
	const Font *font = mode->_game->getMod()->getFont("FONT_SMALL");
	const FirstPerson::DamageNumberColors colors = FirstPerson::damageNumberColors(surface->getPalette());
	const Uint32 now = SDL_GetTicks();
	std::vector<FirstPerson::DamageNumberSpot> spots(numbers.size());
	for (size_t index = 0; index < numbers.size(); ++index)
	{
		const FirstPerson::DamageNumber &number = numbers[index];
		Position screen;
		camera->convertVoxelToScreen(Position((int)number.head[0], (int)number.head[1], (int)number.head[2]), &screen);
		spots[index] = { screen.x, screen.y, number.level <= camera->getViewLevel() };
	}
	const std::vector<int> bottoms = FirstPerson::placeDamageNumbers(numbers, spots, font, 1, now, {});
	for (size_t index = 0; index < numbers.size(); ++index)
	{
		if (spots[index].shown)
		{
			FirstPerson::drawDamageNumber(surface, font, numbers[index], spots[index].x, bottoms[index], 1, now, colors);
		}
	}
}

/**
 * Setting "Damage numbers", each frame in either view: drops the numbers that have had their
 * time, hands the rest to the 3D view (it draws them in the world), and while the map shows them
 * has it redrawn every frame (it draws only when something on it changes), once more as the last
 * goes.
 * @param now The time (SDL ticks).
 */
void FirstPersonMode::updateDamageNumbers(Uint32 now)
{
	const bool wereShowing = !_damageNumbers.numbers().empty();
	const bool showing = _damageNumbers.update(now);
	_view->setDamageNumbers(Options::fpsDamageNumbers ? &_damageNumbers : nullptr);
	if (_isoView) _isoView->setDamageNumbers(Options::fpsDamageNumbers ? &_damageNumbers : nullptr);
	if ((showing || wereShowing) && !isActive())
	{
		_state->_map->invalidate();
	}
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
