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
 * FirstPersonModeShooting.cpp: weapons, aiming and firing.
 *
 * The weapon in the chosen hand and its fire modes, what's under the crosshair, firing through
 * the game's own actions (time units, accuracy, line of fire, reaction fire), the optional
 * FPS-style spread and recoil, the crosshair with the shot's odds and cost, tactical flares,
 * and aiming guided missiles and psi on the isometric map.
 */
#include "FirstPersonMode.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include "FirstPersonSounds.h"
#include "FirstPersonApi.h"
#include "FirstPersonView.h"
#include <set>
#include "FirstPersonSpriteHits.h"
#include "../Battlescape/AlienInventoryState.h"
#include "../Battlescape/BattleState.h"
#include "../Battlescape/BattlescapeGame.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Battlescape/ExplosionBState.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/MedikitState.h"
#include "../Battlescape/Pathfinding.h"
#include "../Battlescape/PrimeGrenadeState.h"
#include "../Battlescape/Projectile.h"
#include "../Battlescape/ProjectileFlyBState.h"
#include "FirstPersonScanner.h"
#include "../Battlescape/TileEngine.h"
#include "../Battlescape/UnitInfoState.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/InteractiveSurface.h"
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#include "../Engine/RNG.h"
#include "../Engine/Sound.h"
#include "../Engine/State.h"
#include "../Interface/Frame.h"
#include "../Interface/Text.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleInventory.h"
#include "../Mod/RuleDamageType.h"
#include "../Mod/Unit.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/HitLog.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/SavedGame.h"
#include "../Ufopaedia/Ufopaedia.h"
#include "../Savegame/Tile.h"
#include "FirstPersonModeShared.h"

namespace OpenXcom
{

namespace
{

/**
 * Holds the battle while a Doom free grenade flies (see FirstPersonMode::throwFreeGrenade), as
 * the game's own flight state does for its throws: every tick it flies the grenade on (step,
 * handed the time) and takes itself off the queue once the flight is over.
 */
class FreeGrenadeFlight : public BattleState
{
	std::function<bool(Uint32)> _step; // flies the grenade on to a time; false once it's over
public:
	/// Starts holding the battle run by `parent`, flying the grenade with `step`.
	FreeGrenadeFlight(BattlescapeGame *parent, std::function<bool(Uint32)> step) : BattleState(parent), _step(std::move(step)) { }
	/// Each tick: on with the flight, or off the queue once it's over.
	void think() override
	{
		if (!_step(SDL_GetTicks())) _parent->popState();
	}
};

/**
 * Holds the game's timer box (PrimeGrenadeState) when the 3D view primes a grenade, in the place
 * of the item's action menu the box expects under it: a timer picked closes the box and the menu
 * together (on the map, back to the battle), so here it closes the box and this; a cancelled box
 * closes only itself, and this then closes too, as soon as it is on top again. It shows nothing
 * of its own (the battle shows through).
 */
class PrimeTimerHost : public State
{
public:
	/**
	 * Makes the host for priming the current action's grenade.
	 * @param action The game's current action, set up to prime (see FirstPersonMode::fire).
	 */
	explicit PrimeTimerHost(BattleAction *action) : _action(action)
	{
		_screen = false;
	}
	/**
	 * On top: the first time, opens the timer box over itself; after that (the box cancelled),
	 * closes.
	 */
	void init() override
	{
		State::init();
		if (!_boxShown)
		{
			_boxShown = true;
			_game->pushState(new PrimeGrenadeState(_action, false, nullptr));
		}
		else
		{
			_game->popState();
		}
	}
private:
	BattleAction *_action;  // the game's current action (priming)
	bool _boxShown = false; // the timer box has been opened
};

/**
 * Doom real-time grenades: the fuse picked in seconds, 1 to FirstPerson::DoomFuseMaxSeconds, the
 * way the isometric map picks a grenade's timer (PrimeGrenadeState): a small box made like the
 * game's own (its frame, colours and big numbers, "SET FUSE" over 1s to 5s). A click on a number,
 * or its key (1 to 5), picks it; a right click or the cancel key changes nothing. What the pick
 * does is up to whoever opened it (see FirstPersonMode::fire).
 */
class DoomFuseState : public State
{
public:
	/**
	 * Makes the box, centred like the game's prime menu.
	 * @param onPicked Called with the seconds picked, after the box has gone.
	 */
	explicit DoomFuseState(std::function<void(int)> onPicked) : _onPicked(std::move(onPicked))
	{
		_screen = false;
		const int count = FirstPerson::DoomFuseMaxSeconds;
		const int rowWidth = count * 24 - 2, boxWidth = 128, boxX = (320 - boxWidth) / 2, firstX = boxX + (boxWidth - rowWidth) / 2;
		_frame = new Frame(boxWidth, 27, boxX, 70);
		_title = new Text(boxWidth, 24, boxX, 77);
		_background = new Surface(boxWidth, 44, boxX, 78);
		for (int seconds = 0; seconds < count; ++seconds)
		{
			_button[seconds] = new InteractiveSurface(22, 22, firstX - 1 + seconds * 24, 98);
			_number[seconds] = new Text(20, 20, firstX + seconds * 24, 99);
		}
		_game->getSavedGame()->getSavedBattle()->setPaletteByDepth(this);

		// The game's own look: the grenade menu's background, frame and text colours.
		const Element *colors = _game->getMod()->getInterface("battlescape")->getElement("grenadeBackground");
		add(_background);
		_background->drawRect(0, 0, _background->getWidth(), _background->getHeight(), colors->color);
		add(_frame, "grenadeMenu", "battlescape");
		_frame->setThickness(3);
		_frame->setHighContrast(true);
		add(_title, "grenadeMenu", "battlescape");
		_title->setAlign(ALIGN_CENTER);
		_title->setBig();
		_title->setText(tr("STR_FPS_DOOM_SET_FUSE"));
		_title->setHighContrast(true);
		for (int seconds = 0; seconds < count; ++seconds)
		{
			add(_button[seconds]);
			_button[seconds]->onMouseClick((ActionHandler)&DoomFuseState::buttonClicked);
			_button[seconds]->onKeyboardPress((ActionHandler)&DoomFuseState::buttonClicked, (SDL_Keycode)(SDLK_1 + seconds));
			SDL_Rect square = { 0, 0, (Uint16)_button[seconds]->getWidth(), (Uint16)_button[seconds]->getHeight() };
			_button[seconds]->drawRect(&square, colors->border);
			square.x++; square.y++; square.w -= 2; square.h -= 2;
			_button[seconds]->drawRect(&square, colors->color2);
			add(_number[seconds], "grenadeMenu", "battlescape");
			_number[seconds]->setBig();
			_number[seconds]->setText(std::to_string(seconds + 1) + "s");
			_number[seconds]->setHighContrast(true);
			_number[seconds]->setAlign(ALIGN_CENTER);
			_number[seconds]->setVerticalAlign(ALIGN_MIDDLE);
		}
		centerAllSurfaces();
		lowerAllSurfaces();
	}

	/// A right click or the cancel key: closed, nothing picked.
	void handle(Action *action) override
	{
		State::handle(action);
		const SDL_Event &event = *action->getDetails();
		if ((event.type == SDL_MOUSEBUTTONDOWN && _game->isRightClick(action)) || (event.type == SDL_KEYDOWN && event.key.keysym.sym == Options::keyCancel))
		{
			_game->popState();
		}
	}

private:
	Frame *_frame;
	Text *_title;
	Surface *_background;
	InteractiveSurface *_button[FirstPerson::DoomFuseMaxSeconds];
	Text *_number[FirstPerson::DoomFuseMaxSeconds];
	std::function<void(int)> _onPicked;

	/// A number clicked (or its key pressed): the box goes, then the pick is handed on.
	void buttonClicked(Action *action)
	{
		if (_game->isRightClick(action)) return; // (handle closes the box)
		for (int seconds = 0; seconds < FirstPerson::DoomFuseMaxSeconds; ++seconds)
		{
			if (action->getSender() != _button[seconds]) continue;
			const std::function<void(int)> onPicked = _onPicked; // (the box is deleted later, but don't lean on it)
			_game->popState();
			onPicked(seconds + 1);
			return;
		}
	}
};

}

/**
 * Finds the weapon the soldier fires with: what the active hand gives (see activeHand).
 * @param unit The soldier.
 * @return The weapon, or null if there's none.
 */
BattleItem *FirstPersonMode::activeWeapon(BattleUnit *unit) const
{
	const int hand = activeHand(unit);
	return hand < 0 ? nullptr : handWeapon(unit, hand);
}

/**
 * The hand the soldier fires with. Every soldier starts with the right hand; G (or a pick on
 * the classic HUD) switches between the right hand, the left and the built-in weapon (the one
 * the classic HUD's SPECIAL button uses). A hand holds an item, or, empty, it gives the unit's
 * empty-hand weapon if it has one (fists, a claw), but only when the player picked that hand:
 * otherwise, as before, an empty hand leaves it to the other hand's item. When the hand
 * picked gives nothing any more (its item thrown, say), the right hand's item, the left's, the
 * empty-hand weapon and the built-in weapon are tried in turn.
 * @param unit The soldier.
 * @return 0 right, 1 left, 2 the built-in weapon, or -1 if there's nothing to use.
 */
int FirstPersonMode::activeHand(BattleUnit *unit) const
{
	auto handEntry = _chosenHand.find(unit);
	const bool picked = handEntry != _chosenHand.end();
	const int chosen = picked ? handEntry->second : 0;
	BattleType specialType;
	if (chosen == 2 ? unit->getSpecialIconWeapon(specialType) != nullptr
		: ((chosen ? unit->getLeftHandWeapon() : unit->getRightHandWeapon()) || (picked && emptyHandWeapon(unit))))
	{
		return chosen;
	}
	if (unit->getRightHandWeapon()) return 0;
	if (unit->getLeftHandWeapon()) return 1;
	if (emptyHandWeapon(unit)) return chosen == 1 ? 1 : 0;
	if (unit->getSpecialIconWeapon(specialType)) return 2;
	return -1;
}

/**
 * What a hand gives the soldier to use: the item it holds, or, empty, the unit's empty-hand
 * weapon (if any); the built-in weapon for hand 2.
 * @param unit The soldier.
 * @param hand 0 right, 1 left, 2 the built-in weapon.
 * @return The weapon, or null.
 */
BattleItem *FirstPersonMode::handWeapon(BattleUnit *unit, int hand) const
{
	if (hand == 2)
	{
		BattleType specialType;
		return unit->getSpecialIconWeapon(specialType);
	}
	BattleItem *held = hand ? unit->getLeftHandWeapon() : unit->getRightHandWeapon();
	return held ? held : emptyHandWeapon(unit);
}

/**
 * The unit's empty-hand weapon: a special weapon of its armor or kind that an empty hand uses
 * (OXCE's specialUseEmptyHand: fists, a claw), looked for as the game's hand buttons look for
 * it, by kind in the same order.
 * @param unit The unit.
 * @return The weapon, or null if it has none.
 */
BattleItem *FirstPersonMode::emptyHandWeapon(BattleUnit *unit) const
{
	for (const BattleType type : { BT_MELEE, BT_PSIAMP, BT_FIREARM, BT_MEDIKIT, BT_SCANNER, BT_MINDPROBE })
	{
		BattleItem *weapon = unit->getSpecialWeapon(type);
		if (weapon && weapon->getRules()->isSpecialUsingEmptyHand())
		{
			return weapon;
		}
	}
	return nullptr;
}

/**
 * The hand a weapon is used from: the hand holding it, the built-in weapon's, or for the
 * empty-hand weapon the hand it's used from now (an empty one: the left if it's empty, else
 * the right). A built-in weapon that an empty hand uses too (XPiratez's nun: Holy Bolt) is the
 * built-in weapon's while both hands hold items (a player, GitHub issue #110: picked on SPECIAL,
 * it switched to a hand's gun), as the game's own SPECIAL button uses it then.
 * @param unit The soldier.
 * @param weapon The weapon.
 * @return 0 right, 1 left, 2 the built-in weapon.
 */
int FirstPersonMode::handOf(BattleUnit *unit, const BattleItem *weapon) const
{
	if (weapon && weapon == unit->getLeftHandWeapon()) return 1;
	if (weapon && weapon == unit->getRightHandWeapon()) return 0;
	BattleType specialType;
	if (weapon && weapon == unit->getSpecialIconWeapon(specialType)
		&& (weapon != emptyHandWeapon(unit) || (unit->getLeftHandWeapon() && unit->getRightHandWeapon())))
	{
		return 2;
	}
	const int active = activeHand(unit);
	if (weapon && weapon == emptyHandWeapon(unit) && (active == 0 || active == 1) && handWeapon(unit, active) == weapon) return active;
	return unit->getLeftHandWeapon() ? 0 : 1;
}

/**
 * An item's name on the HUD: its own, or for someone unconscious their name, as the game's
 * inventory names them (a player, GitHub issue #143: a living captive carried read as the corpse
 * item's name, "dead").
 * @param item The item.
 * @return The name, translated.
 */
std::string FirstPersonMode::itemLabel(const BattleItem *item) const
{
	const BattleUnit *body = item->getUnit();
	if (body && body->getStatus() == STATUS_UNCONSCIOUS)
	{
		return body->getName(_game->getLanguage());
	}
	return std::string(_state->tr(item->getRules()->getName()));
}

/**
 * The hand's letter in front of an item's name on the panel and the squad card: R or L for
 * the hands (an empty hand's weapon by the hand it's used from), S for the built-in (special)
 * weapon.
 * @param unit The soldier.
 * @param item The item.
 * @return "R: ", "L: " or "S: ".
 */
std::string FirstPersonMode::handLetter(BattleUnit *unit, const BattleItem *item) const
{
	const int hand = handOf(unit, item);
	return hand == 2 ? "S: " : hand == 1 ? "L: " : "R: ";
}

/**
 * Melee at the downed (setting "Melee hits walls and the downed"): with no one standing in
 * reach, the blow may hit a unit lying unconscious: the one under the crosshair, at the soldier's
 * feet or on a tile next to them, any of the eight ways, the soldier first turning to it; with
 * none under the crosshair, one in the tile they face or at their feet (see meleeDownedTarget).
 * The game's melee wants a standing target, so the blow is the game's own pieces put together
 * here: the time units and ammo the game's melee spends (and the turn's, both wanted before
 * either is spent, see turnBeforeUse), the weapon's melee power and damage type as the game works
 * them out, a hit (the body can't dodge) through the game's own unit damage (TileEngine::hitUnit,
 * as a shot at the body would), the weapon's melee sound, the game's check for casualties, and
 * reaction fire.
 * @param unit The soldier.
 * @param weapon The weapon in the chosen hand.
 * @param action The game's current action, to fill in.
 * @return True if there was a body to hit (the blow was made, or refused with the reason
 *         shown, a body under the crosshair out of reach too); false if there's none in reach.
 */
bool FirstPersonMode::meleeDowned(BattleUnit *unit, BattleItem *weapon, BattleAction *action)
{
	// The body, and the way to turn to it.
	const MeleeAim aim = meleeDownedTarget(unit);
	if (!aim.refusal.empty())
	{
		_state->warning(aim.refusal);
		return true;
	}
	BattleUnit *body = aim.target;
	if (!body)
	{
		return false;
	}

	// The cost: the game's time units for the blow (and the turn before it, both wanted before
	// either is spent) and the weapon's ammo for it.
	action->type = BA_HIT;
	action->targeting = false;
	action->target = body->getPosition();
	action->result.clear();
	action->updateTU();
	BattleItem *ammo = weapon->getAmmoForAction(BA_HIT, &action->result);
	if (!ammo || !action->haveTU(&action->result))
	{
		_state->warning(action->result.empty() ? "STR_NOT_ENOUGH_TIME_UNITS" : action->result);
		action->type = BA_NONE;
		return true;
	}
	if (!turnBeforeUse(unit, aim.direction, action->Time))
	{
		action->type = BA_NONE;
		return true;
	}
	action->spendTU(&action->result);
	weapon->spendAmmoForAction(BA_HIT, _save);

	// The hit (its power and damage type as the game works them out), its sound and the swing,
	// the casualties, and any reaction fire the time spent draws.
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(*action, ammo);
	const RuleDamageType *damageType = nullptr;
	const int power = meleeBlowPower(attack, damageType);
	meleeBlowLanded(weapon);
	_save->getTileEngine()->hitUnit(attack, body, Position(0, 0, 0), damageType->getRandomDamage(power), damageType, false);
	_state->_battleGame->checkForCasualties(damageType, attack, false, false);
	_save->getTileEngine()->checkReactionFire(unit, *action);
	action->type = BA_NONE;
	return true;
}

/**
 * Melee at the floor or ceiling under the crosshair (a player's report, GitHub issue #33: melee
 * "doesn't apply to floors sections above or bellow"; the owner: with terrain melee on, as the
 * setting "Melee hits floors" says, see crosshairTerrainMelee). The game's terrain melee knows no
 * floors (a floor is the tile part it reads as none), so the blow is the game's own pieces put
 * together, as for a body lying down (see meleeDowned): the soldier turns to the floor's tile
 * first (see turnBeforeUse; none for their own), the time units and ammo the game's melee
 * spends, the weapon's melee power and damage type, its melee sound, the game's hit at the point
 * struck (TileEngine::hit: the part found from the point, the floor; a body lying on it takes the
 * blow first, as with a shot at the floor; the floor's armour, and if it breaks the game's
 * falling and light; terrain melee doesn't miss), the game's check for casualties, and reaction
 * fire.
 * @param unit The soldier.
 * @param weapon The weapon in the chosen hand.
 * @param action The game's current action, to fill in.
 * @param struck The point of the floor the crosshair meets.
 */
void FirstPersonMode::meleeFloor(BattleUnit *unit, BattleItem *weapon, BattleAction *action, const Position &struck)
{
	// The cost: the game's time units for the blow (and the turn before it, both wanted before
	// either is spent) and the weapon's ammo for it.
	action->type = BA_HIT;
	action->targeting = false;
	action->target = struck.toTile();
	action->result.clear();
	action->updateTU();
	BattleItem *ammo = weapon->getAmmoForAction(BA_HIT, &action->result);
	if (!ammo || !action->haveTU(&action->result))
	{
		_state->warning(action->result.empty() ? "STR_NOT_ENOUGH_TIME_UNITS" : action->result);
		action->type = BA_NONE;
		return;
	}
	if (!turnBeforeUse(unit, unit->directionTo(action->target), action->Time))
	{
		action->type = BA_NONE;
		return;
	}
	action->spendTU(&action->result);
	weapon->spendAmmoForAction(BA_HIT, _save);

	// The hit, its sound and the swing, the casualties, and any reaction fire the time spent draws.
	const BattleActionAttack attack = BattleActionAttack::GetAferShoot(*action, ammo);
	const RuleDamageType *damageType = nullptr;
	const int power = meleeBlowPower(attack, damageType);
	meleeBlowLanded(weapon);
	_save->getTileEngine()->hit(attack, struck, power, damageType, false, 0);
	_state->_battleGame->checkForCasualties(damageType, attack, false, false);
	_save->getTileEngine()->checkReactionFire(unit, *action);
	action->type = BA_NONE;
}

/**
 * A melee blow's power and damage type, as the game works them out for a melee hit: a melee
 * weapon's own power and damage, or a gun's melee bonus and melee damage (a rifle butt).
 * @param attack The blow.
 * @param damageType Set to its damage type.
 * @return Its power.
 */
int FirstPersonMode::meleeBlowPower(const BattleActionAttack &attack, const RuleDamageType *&damageType) const
{
	const RuleItem *damageRule = attack.damage_item->getRules();
	const bool meleeWeapon = damageRule->getBattleType() == BT_MELEE;
	damageType = meleeWeapon ? damageRule->getDamageType() : damageRule->getMeleeType();
	return meleeWeapon ? damageRule->getPowerBonus(attack) : damageRule->getMeleeBonus(attack);
}

/**
 * A blow the 3D view makes of the game's own pieces lands (see meleeDowned, meleeFloor): the
 * weapon's melee hit sound (or its swing's), and the weapon in hand swings, as for any blow that
 * lands, with our swoosh (setting "Hit, kill and swing sounds").
 * @param weapon The weapon striking.
 */
void FirstPersonMode::meleeBlowLanded(BattleItem *weapon)
{
	int sound = weapon->getRules()->getMeleeHitSound();
	if (sound < 0) sound = weapon->getRules()->getMeleeSound();
	if (sound >= 0) _state->_battleGame->playSound(sound);
	_swingStart = SDL_GetTicks();
	_swingJolted = false;
	if (Options::fpsHitSounds) _sounds->play(FirstPersonSounds::SWOOSH, 0, 0.8f);
}

/**
 * Akimbo (dual wield, a setting): finds the gun in the other hand, which is drawn on its own
 * side of the view and fires together with the chosen one.
 * Both weapons must be firearms; a guided launcher (one with waypoints, like the blaster
 * launcher) doesn't count, since its missile is steered on the isometric map, and neither does a
 * gun that blocks both hands (the game's red 2: it won't fire one with the other hand full; a
 * player's report, GitHub issue #48: the pair was drawn, then refused). With akimbo Full any
 * other two guns pair up (a two-handed one takes the game's one-handed penalty); with One-handed
 * only, only guns that aren't two-handed do.
 * @param unit The soldier.
 * @param weapon The weapon in the chosen hand.
 * @return The other hand's gun, or null if akimbo is off or the two don't pair up.
 */
BattleItem *FirstPersonMode::offHandWeapon(BattleUnit *unit, const BattleItem *weapon) const
{
	// The chosen weapon itself must be a plain gun, and akimbo must be on.
	const bool akimbo = Options::fpsDualWield || Options::fpsAkimboRealistic;
	if (!akimbo || !unit || !weapon || weapon->getRules()->getBattleType() != BT_FIREARM || weapon->getCurrentWaypoints() != 0)
	{
		return nullptr;
	}

	// The same test for whatever is in the other hand (and it must be a second item). A weapon
	// not held in a hand (an empty hand's fists, the built-in weapon) fires alone.
	if (weapon != unit->getRightHandWeapon() && weapon != unit->getLeftHandWeapon())
	{
		return nullptr;
	}
	BattleItem *otherWeapon = weapon == unit->getRightHandWeapon() ? unit->getLeftHandWeapon() : unit->getRightHandWeapon();
	if (!otherWeapon || otherWeapon == weapon || otherWeapon->getRules()->getBattleType() != BT_FIREARM || otherWeapon->getCurrentWaypoints() != 0)
	{
		return nullptr;
	}

	// A gun that blocks both hands never pairs; with akimbo One-handed only, a two-handed gun (a
	// rifle, a rocket launcher) fires alone too.
	if (weapon->getRules()->isBlockingBothHands() || otherWeapon->getRules()->isBlockingBothHands())
	{
		return nullptr;
	}
	if (Options::fpsAkimboRealistic && (weapon->getRules()->isTwoHanded() || otherWeapon->getRules()->isTwoHanded()))
	{
		return nullptr;
	}
	return otherWeapon;
}

/**
 * The akimbo key (Y): with akimbo on just now, switches it off; off, switches it back on, the kind
 * the setting "Akimbo" says (Full or Realistic, see FirstPerson::akimboChoice). With the setting
 * Off the key does nothing. The game's warning line says which.
 */
void FirstPersonMode::toggleAkimbo()
{
	// With the setting Off the key does nothing but say so (a player's report, GitHub issue #27:
	// a finger slipping onto it switched akimbo on, to a new player's surprise).
	const int choice = FirstPerson::akimboChoice();
	if (choice == 0)
	{
		_state->warning("STR_FPS_AKIMBO_SETTING_OFF");
		return;
	}
	if (Options::fpsDualWield || Options::fpsAkimboRealistic)
	{
		Options::fpsDualWield = Options::fpsAkimboRealistic = false;
		_state->warning("STR_FPS_AKIMBO_OFF");
	}
	else
	{
		Options::fpsAkimboRealistic = choice == 2;
		Options::fpsDualWield = choice == 1;
		_state->warning(choice == 2 ? "STR_FPS_AKIMBO_REALISTIC_ON" : "STR_FPS_AKIMBO_FULL_ON");
	}
	// The soldier's akimbo on the map goes with it (a player, GitHub issue #79): marked on, both at
	// once or in turn as "Akimbo volley" says, where the two guns pair up there; off with it. The
	// map's shots and the soldier's reaction shots follow the mark (see mapAkimbo, reactionAkimbo).
	markMapAkimbo(_save->getSelectedUnit());
	// The options file keeps it, so the options screen's Cancel doesn't quietly undo it.
	rememberChoices();
	Options::save();
}

/**
 * The akimbo style key: switches two guns between taking turns round by round (each round
 * resolved before the next leaves, as an auto burst's) and firing as a volley (both rounds at
 * once, landing together; setting "Akimbo volley"). The game's warning line says which.
 */
void FirstPersonMode::toggleAkimboStyle()
{
	Options::fpsAkimboVolley = !Options::fpsAkimboVolley;
	_state->warning(Options::fpsAkimboVolley ? "STR_FPS_AKIMBO_TOGETHER_ON" : "STR_FPS_AKIMBO_IN_TURN_ON");
	markMapAkimbo(_save->getSelectedUnit()); // (the soldier's mark on the map follows, see toggleAkimbo)
}

/**
 * The soldier's akimbo mark on the map follows akimbo in 3D (see toggleAkimbo): marked on, both
 * at once (1) or in turn (2) as "Akimbo volley" says, while akimbo is on and the two guns pair up
 * on the map (see mapAkimboPairs); otherwise off (0).
 * @param unit The soldier (null: none).
 */
void FirstPersonMode::markMapAkimbo(BattleUnit *unit)
{
	if (!unit || unit->getFaction() != FACTION_PLAYER)
	{
		return;
	}
	const bool on = (Options::fpsDualWield || Options::fpsAkimboRealistic) && mapAkimboPairs(unit);
	unit->setMapAkimbo(on ? (Options::fpsAkimboVolley ? 1 : 2) : 0);
}

/**
 * Akimbo on the map (the owner: "if we have weapon in each arm there should be a key combo ctrl
 * shift plus click"): do the soldier's two guns pair up there? Both hands must hold plain guns (not
 * a guided launcher, steered by its waypoints), two of them, neither blocking both hands (the
 * game's red 2, GitHub issue #48); with akimbo One-handed only neither may be two-handed. "Full akimbo" needn't be on: the mark on the map is the choice.
 * @param unit The soldier.
 * @return True if they pair up.
 */
bool FirstPersonMode::mapAkimboPairs(const BattleUnit *unit) const
{
	const BattleItem *right = unit ? unit->getRightHandWeapon() : nullptr, *left = unit ? unit->getLeftHandWeapon() : nullptr;
	auto plainGun = [](const BattleItem *item) { return item && item->getRules()->getBattleType() == BT_FIREARM && item->getCurrentWaypoints() == 0; };
	if (!plainGun(right) || !plainGun(left) || right == left)
	{
		return false;
	}
	if (right->getRules()->isBlockingBothHands() || left->getRules()->isBlockingBothHands())
	{
		return false;
	}
	return !(Options::fpsAkimboRealistic && (right->getRules()->isTwoHanded() || left->getRules()->isTwoHanded()));
}

/**
 * Akimbo on the map: the other hand's gun that fires along with the chosen one's mode there, as in
 * 3D (see dualPartner): a shot's (no aimed one: that fires alone, as in 3D), the other gun's same
 * mode if it has it, else its first shot, and only if it's loaded for it; with the game's own
 * targeting, as the map's shots have. Neither may arc (two arcs fire in turn
 * in 3D, by the view's own doing).
 * @param unit The soldier.
 * @param weapon The gun fired.
 * @param slot Its fire mode.
 * @param partnerMode Set to the mode the other gun fires.
 * @return The other gun, or null if it doesn't fire along.
 */
BattleItem *FirstPersonMode::mapAkimboPartner(BattleUnit *unit, const BattleItem *weapon, BattleActionType slot, BattleActionType &partnerMode) const
{
	if (!isShot(slot) || slot == BA_AIMEDSHOT || !mapAkimboPairs(unit) || (weapon != unit->getRightHandWeapon() && weapon != unit->getLeftHandWeapon())
		|| weapon->getArcingShot(slot))
	{
		return nullptr;
	}
	BattleItem *otherWeapon = weapon == unit->getRightHandWeapon() ? unit->getLeftHandWeapon() : unit->getRightHandWeapon();
	const std::vector<BattleActionType> otherModes = fireModesFor(unit, otherWeapon);
	partnerMode = BA_NONE;
	if (std::find(otherModes.begin(), otherModes.end(), slot) != otherModes.end())
	{
		partnerMode = slot;
	}
	else
	{
		partnerMode = startingMode(otherModes, true);
	}
	if (partnerMode == BA_NONE || otherWeapon->getArcingShot(partnerMode) || !otherWeapon->getAmmoForAction(partnerMode))
	{
		return nullptr;
	}
	return otherWeapon;
}

/**
 * The motion scanner used from the game's action menu (see FirstPerson::scannerIn3D): held up in the 3D view, as a click
 * with it there does (see useItemDirectly), whichever way the menu was opened, and over 3DIso too (the owner: modern "in
 * 3D and in Iso only if 3DIso is enabled"); on the classic map the game's own scanner screen.
 * @param state The battlescape screen.
 * @param unit The soldier using it.
 * @param item The scanner.
 * @return True if the 3D view is up and took it.
 */
bool FirstPersonMode::scannerFromMenu(BattlescapeState *state, BattleUnit *unit, BattleItem *item)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !unit || !item) return false;
	// (in the 3D view, and over 3DIso while it shows)
	if (!mode->isActive() && !(mode->isoScannerAllowed() && mode->_isoView->getVisible())) return false;
	// (its hand made the one the soldier holds up, as G picks it, so it stays up: see updateScanner; then as useItemDirectly
	// brings it up, its time units already spent by the menu)
	mode->_chosenHand[unit] = mode->handOf(unit, item);
	mode->_scanner->bringUp(unit, item);
	mode->_scannerFrom = unit->getPosition();
	mode->_scannerTurn = mode->_save->getTurn();
	return true;
}

/**
 * Akimbo on the map (the owner: Ctrl and Shift held, a click on a hand's weapon; "a mini target
 * should appear next to each weapon"): steps the soldier's two guns through firing together on
 * the map, both at once (one mini target by each), in turn (two), and not, the game's warning line
 * saying which; kept with the soldier in the save. Without two guns that pair up, the line says
 * so. Shots in 3D keep their own akimbo (the settings, the style key).
 * @param state The battlescape screen.
 * @param unit The selected soldier.
 * @return True if the click was taken (the add-on is on).
 */
bool FirstPersonMode::toggleMapAkimbo(BattlescapeState *state, BattleUnit *unit)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !unit)
	{
		return false;
	}
	if (!mode->mapAkimboPairs(unit))
	{
		unit->setMapAkimbo(0);
		state->warning("STR_FPS_MAP_AKIMBO_TWO_GUNS");
		return true;
	}
	const int next = (unit->getMapAkimbo() + 1) % 3;
	unit->setMapAkimbo(next);
	state->warning(next == 1 ? "STR_FPS_AKIMBO_TOGETHER_ON" : next == 2 ? "STR_FPS_AKIMBO_IN_TURN_ON" : "STR_FPS_AKIMBO_OFF");
	return true;
}

/**
 * Akimbo on the map: its mini targets in both hands' boxes on the classic HUD (one each for both
 * guns at once, two for in turn), drawn after the game draws the hands. Once the two no longer
 * pair up (a gun has left a hand) it's undone.
 * @param state The battlescape screen.
 * @param unit The selected soldier (null: none the player can use).
 * @param leftHand The left hand's box.
 * @param rightHand The right hand's box.
 */
void FirstPersonMode::drawMapAkimbo(BattlescapeState *state, BattleUnit *unit, Surface *leftHand, Surface *rightHand)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !unit || !unit->getMapAkimbo())
	{
		return;
	}
	if (!mode->mapAkimboPairs(unit))
	{
		unit->setMapAkimbo(0);
		return;
	}
	for (Surface *hand : { leftHand, rightHand })
	{
		const Uint8 color = nearestColor(hand->getPalette(), MapAkimboMarkRed, MapAkimboMarkGreen, MapAkimboMarkBlue);
		hand->lock();
		for (int mark = 0; mark < unit->getMapAkimbo(); ++mark)
		{
			for (int row = 0; row < 7; ++row)
				for (int column = 0; column < 7; ++column)
				{
					if (MapAkimboMark[row][column] == 'X') hand->setPixel(MapAkimboMarkX + mark * MapAkimboMarkStep + column, MapAkimboMarkY + row, color);
				}
		}
		hand->unlock();
	}
}

/**
 * A shot fired on the map (BattlescapeGame::primaryAction, as it launches it): with akimbo marked
 * there for the soldier (see toggleMapAkimbo), the other hand's gun fires along, as in 3D (see
 * fire): both at once or in turn, both less accurate, for the pair's cost (the other gun fires
 * only if there are time units for its share). Anything akimbo left on the game's action is
 * cleared first. Not while the 3D view shows: its shots go through here too, with their own.
 * @param state The battlescape screen.
 * @param action The shot.
 */
void FirstPersonMode::mapAkimbo(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || mode->isActive())
	{
		return;
	}
	action.dualWield = false;
	action.dualVolley = false;
	action.dualWeapon = nullptr;
	action.dualType = BA_NONE;
	BattleUnit *unit = action.actor;
	if (!unit || !unit->getMapAkimbo() || !action.weapon)
	{
		return;
	}
	BattleActionType partnerMode = BA_NONE;
	if (BattleItem *partner = mode->mapAkimboPartner(unit, action.weapon, action.type, partnerMode))
	{
		action.dualWield = true;
		action.dualWeapon = partner;
		action.dualType = partnerMode;
		action.dualVolley = unit->getMapAkimbo() == 1;
	}
}

/**
 * A reaction shot (TileEngine::tryReaction, as it launches it), in either view: with the soldier's
 * akimbo marked (on the map, or set along with the akimbo key in 3D, see toggleAkimbo), the other
 * hand's gun fires along, both at once or in turn as marked, as a shot of the player's does on the
 * map (see mapAkimbo; a player, GitHub issue #79: "fire akimbo on reactions").
 * @param state The battlescape screen.
 * @param action The reaction shot.
 */
void FirstPersonMode::reactionAkimbo(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	BattleUnit *unit = action.actor;
	if (!mode || !unit || !unit->getMapAkimbo() || !action.weapon)
	{
		return;
	}
	BattleActionType partnerMode = BA_NONE;
	if (BattleItem *partner = mode->mapAkimboPartner(unit, action.weapon, action.type, partnerMode))
	{
		action.dualWield = true;
		action.dualWeapon = partner;
		action.dualType = partnerMode;
		action.dualVolley = unit->getMapAkimbo() == 1;
	}
}

/**
 * A round or a blow struck a unit (TileEngine::hit, after the damage): one that took neither
 * health nor stun from an enemy in sight (it bounced off the armour, rolled nothing, or met a full
 * resistance) marks the crosshair with the no-harm dots (a player, GitHub issue #82: "a
 * hitmarker for hit, failed to penetrate"; see FirstPersonView::markNoHarm).
 * @param state The battlescape screen.
 * @param unit The unit struck.
 * @param healthBefore Its health before the strike.
 * @param stunBefore Its stun before the strike.
 */
void FirstPersonMode::unitStruck(BattlescapeState *state, const BattleUnit *unit, int healthBefore, int stunBefore)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !unit || unit->getFaction() != FACTION_HOSTILE || !unit->getVisible()
		|| unit->getHealth() != healthBefore || unit->getStunlevel() != stunBefore)
	{
		return;
	}
	FirstPersonView *view = mode->isActive() ? mode->_view : mode->_isoView && mode->_isoView->shown() ? mode->_isoView : nullptr;
	if (view) view->markNoHarm();
}

/**
 * Dual wield: finds the other hand's gun if it can fire along with the chosen gun's fire mode,
 * and works out which of its own modes it fires: the same mode if it has it, else its first
 * shot mode. Each gun pays its own time units for its own mode (by the game's rules).
 * @param unit The soldier.
 * @param weapon The weapon in the chosen hand.
 * @param mode The fire mode picked for the chosen weapon.
 * @param partnerMode Set to the fire mode the other gun fires.
 * @return The other hand's gun, or null if it can't join in (no gun, no shot mode that fits,
 *         or no ammo).
 */
BattleItem *FirstPersonMode::dualPartner(BattleUnit *unit, const BattleItem *weapon, BattleActionType mode, BattleActionType &partnerMode) const
{
	// Only shots are fired with both hands (not throws, melee, psi...), and no aimed one (one
	// picked on the classic HUD all the same fires the chosen gun alone, see fireModesFor).
	BattleItem *otherWeapon = isShot(mode) && mode != BA_AIMEDSHOT ? offHandWeapon(unit, weapon) : nullptr;
	if (!otherWeapon)
	{
		return nullptr;
	}

	// Pick the other gun's mode: the same as the chosen gun's if it has it, else its starting
	// shot (its snap, see startingMode).
	const std::vector<BattleActionType> otherModes = fireModesFor(unit, otherWeapon);
	BattleActionType pickedMode = BA_NONE;
	if (std::find(otherModes.begin(), otherModes.end(), mode) != otherModes.end())
	{
		pickedMode = mode;
	}
	else
	{
		pickedMode = startingMode(otherModes, true);
	}
	if (pickedMode == BA_NONE)
	{
		return nullptr;
	}
	partnerMode = pickedMode;

	// It fires its own mode's full burst, however many rounds the chosen gun's has (taking turns,
	// or as a volley with the rounds it has left over following on their own; see
	// ProjectileFlyBState::takeTurn): a player's report, a 5-round gun beside a 4-round one fell
	// back to a single snap shot here.

	// It joins in only if it's loaded for that mode.
	// (Note: partnerMode stays set even when this returns null for want of ammo.)
	return otherWeapon->getAmmoForAction(partnerMode) ? otherWeapon : nullptr;
}

/**
 * Lists what the left mouse button can do with an item, in the order the mouse wheel cycles
 * through them: a gun's shots from quantity to quality, auto, snap, aimed (a player, GitHub
 * issue #71: aimed in the middle confused), a gun starting on snap (see startingMode). It
 * mirrors the game's own action menu (ActionMenuState): the same actions under the same
 * conditions, so the 3D view offers nothing the game wouldn't. (Unpriming and the mana
 * requirement some mods use are not mirrored.)
 * @param unit The soldier holding the item.
 * @param weapon The item (null gives an empty list).
 * @return The fire modes (actions) in menu order.
 */
std::vector<BattleActionType> FirstPersonMode::fireModesFor(BattleUnit *unit, BattleItem *weapon) const
{
	std::vector<BattleActionType> modes;
	if (!weapon)
	{
		return modes;
	}
	const RuleItem *rules = weapon->getRules();

	// As in the game's menu, an item that needs psi skill can only be thrown by a soldier
	// without any.
	const bool psiBlocked = rules->isPsiRequired() && unit->getBaseStats()->psiSkill <= 0;
	if (!psiBlocked)
	{
		// A gun: each shot mode that has a time cost. On a guided launcher (it has waypoints)
		// the launch replaces the snap and auto shots that would use the same ammo slot, and
		// there's no aimed shot.
		if (rules->getBattleType() == BT_FIREARM)
		{
			const bool isLauncher = weapon->getCurrentWaypoints() != 0;
			const int launchAmmoSlot = weapon->getActionConf(BA_LAUNCH)->ammoSlot;
			if ((!isLauncher || launchAmmoSlot != weapon->getActionConf(BA_AUTOSHOT)->ammoSlot) && rules->getCostAuto().Time > 0) modes.push_back(BA_AUTOSHOT);
			if ((!isLauncher || launchAmmoSlot != weapon->getActionConf(BA_SNAPSHOT)->ammoSlot) && rules->getCostSnap().Time > 0) modes.push_back(BA_SNAPSHOT);
			if (!isLauncher && rules->getCostAimed().Time > 0 && !offHandWeapon(unit, weapon)) modes.push_back(BA_AIMEDSHOT);
			if (isLauncher) modes.push_back(BA_LAUNCH);
		}

		// Any item with a melee cost can hit (a stun rod, a knife...).
		if (rules->getCostMelee().Time > 0) modes.push_back(BA_HIT);

		// A psi amp: panic, mind control and its own use, each if it has a time cost. Medi-kits,
		// motion scanners and mind probes are used from their own menu.
		if (rules->getBattleType() == BT_PSIAMP)
		{
			if (rules->getCostPanic().Time > 0) modes.push_back(BA_PANIC);
			if (rules->getCostMind().Time > 0) modes.push_back(BA_MINDCONTROL);
			if (rules->getCostUse().Time > 0) modes.push_back(BA_USE);
		}
		else if (rules->getBattleType() == BT_MEDIKIT || rules->getBattleType() == BT_SCANNER || rules->getBattleType() == BT_MINDPROBE)
		{
			modes.push_back(BA_USE);
		}
	}

	// Anything not built in can be thrown. Anything with a fuse (a grenade) not yet primed can
	// be primed; and once primed, unprimed again where its rules allow, as the game's action
	// menu has it (a mod's flashlight is switched on by priming, and off this way).
	if (!rules->isFixed() && rules->getCostThrow().Time > 0) modes.push_back(BA_THROW);
	if (!psiBlocked && rules->getFuseTimerType() != BFT_NONE)
	{
		if (weapon->getFuseTimer() == -1 && rules->getCostPrime().Time > 0) modes.push_back(BA_PRIME);
		if (weapon->getFuseTimer() >= 0 && rules->getCostUnprime().Time > 0 && !rules->getUnprimeActionName().empty()) modes.push_back(BA_UNPRIME);
	}
	return modes;
}

/**
 * The mode an item starts on (see fireModesFor): a gun's snap shot, in the middle of its shots
 * (one wheel notch to aimed, one to auto), where it has one; else the first.
 * @param modes The item's modes (see fireModesFor).
 * @param shotsOnly Only shots count (the other gun's in akimbo): none gives BA_NONE.
 * @return The mode.
 */
BattleActionType FirstPersonMode::startingMode(const std::vector<BattleActionType> &modes, bool shotsOnly)
{
	if (std::find(modes.begin(), modes.end(), BA_SNAPSHOT) != modes.end())
	{
		return BA_SNAPSHOT;
	}
	for (BattleActionType mode : modes)
	{
		if (!shotsOnly || isShot(mode)) return mode;
	}
	return BA_NONE;
}

/**
 * Keeps the fire mode valid for the weapon in hand, every frame of the player's turn. A fire
 * mode picked on the classic HUD (its weapon buttons and action menu) is taken over, hand and
 * all; otherwise a new weapon, or a mode the weapon no longer has, falls back to its first mode.
 */
void FirstPersonMode::updateFireMode(BattleUnit *unit)
{
	BattleAction *action = _state->_battleGame->getCurrentAction();

	// The game's current action is being aimed by this soldier: that mode was picked on the
	// classic HUD, so take it over. Not, though, the other gun's shot fired in turn just now
	// (akimbo, see fireTurnShot): the hand stays.
	const bool ownTurnShot = action->weapon && action->weapon == _turnShotFired;
	if (action->targeting && action->actor == unit && action->weapon && action->type != BA_NONE && !ownTurnShot)
	{
		_chosenHand[unit] = handOf(unit, action->weapon);
		_fireMode = action->type;
		_fireModeWeapon = action->weapon;
		return;
	}

	// Otherwise keep the mode while the weapon has it; a different weapon, or a mode that's
	// gone (a grenade just primed, say), starts again at the weapon's starting mode (a gun's snap).
	BattleItem *weapon = activeWeapon(unit);
	const std::vector<BattleActionType> modes = fireModesFor(unit, weapon);
	if (weapon != _fireModeWeapon || std::find(modes.begin(), modes.end(), _fireMode) == modes.end())
	{
		_fireMode = startingMode(modes, false);
		_fireModeWeapon = weapon;
	}
}

/**
 * Steps to the next or previous fire mode of the weapon in hand (mouse wheel, or J by
 * default), wrapping around at either end. Anything being aimed on the game's side is called
 * off first.
 * @param step +1 for the next mode, -1 for the previous one.
 */
void FirstPersonMode::cycleFireMode(int step)
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit || !canAct())
	{
		return;
	}
	_state->_battleGame->cancelCurrentAction();
	endHitLogPick(); // (as going to the weapon's menu again on the map)
	updateFireMode(unit);
	const std::vector<BattleActionType> modes = fireModesFor(unit, activeWeapon(unit));
	if (modes.empty())
	{
		return;
	}

	// Move from the current mode's place in the list, wrapping around both ways.
	const int count = (int)modes.size();
	const int currentIndex = (int)(std::find(modes.begin(), modes.end(), _fireMode) - modes.begin());
	_fireMode = modes[((currentIndex + step) % count + count) % count];
}

/**
 * Picks a fire mode directly (the snap, aimed and auto keys), if the weapon in hand has it.
 * @param mode The fire mode wanted.
 */
void FirstPersonMode::selectFireMode(BattleActionType mode)
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit || !canAct())
	{
		return;
	}

	// Only a mode the weapon offers; picking it calls off anything being aimed. A mode it
	// doesn't have: a line says so, so the key doesn't seem dead.
	const std::vector<BattleActionType> modes = fireModesFor(unit, activeWeapon(unit));
	if (std::find(modes.begin(), modes.end(), mode) != modes.end())
	{
		_state->_battleGame->cancelCurrentAction();
		endHitLogPick(); // (as going to the weapon's menu again on the map)
		_fireMode = mode;
		_fireModeWeapon = activeWeapon(unit);
	}
	else if (mode == BA_AIMEDSHOT && offHandWeapon(unit, activeWeapon(unit)))
	{
		_state->warningRaw(_state->tr("STR_FPS_AKIMBO_NO_AIMED").arg(keyLabel(Options::keyFpsAkimbo))); // (see fireModesFor)
	}
	else
	{
		_state->warning("STR_FPS_NO_SUCH_MODE");
	}
}

/**
 * Switches the soldier's weapon hand (G by default): to the next of the right hand, the left
 * and the built-in weapon that gives something else to use: an item held, an empty hand's
 * weapon (fists, a claw), the built-in weapon (the classic HUD's SPECIAL). The fire mode is
 * picked again for the new weapon on the next frame (see updateFireMode). It costs nothing: on
 * the classic HUD each of them can be used at any time too.
 */
void FirstPersonMode::switchHand()
{
	if (!canAct())
	{
		return;
	}
	_state->_battleGame->cancelCurrentAction();
	endHitLogPick(); // (as going to the other hand's menu on the map)
	if (BattleUnit *unit = _save->getSelectedUnit())
	{
		const int current = std::max(0, activeHand(unit));
		const BattleItem *currentWeapon = activeWeapon(unit);
		for (int step = 1; step <= 2; ++step)
		{
			const int next = (current + step) % 3;
			BattleItem *nextWeapon = handWeapon(unit, next);
			if (nextWeapon && nextWeapon != currentWeapon)
			{
				_chosenHand[unit] = next;
				break;
			}
		}
	}
	_fireModeWeapon = nullptr; // forces a fresh fire mode for whatever is in the new hand
}

/**
 * Grabs the item at the selected soldier's feet (the key "Grab item underfoot", none until the
 * player gives it one; a player, GitHub issue #54: "assuming a singular item is under a units feet,
 * pressing it automatically grabs and puts into empty hand. Assuming multiple items, or full hands,
 * opens inventory"), in 3D and on the map:
 * - one item on his tile and a hand that takes it: into that hand, the right one first, for the
 *   game's time units for that move (the inventory's own cost, ground to hand); not beside a gun
 *   that blocks both hands (the game's red 2, which won't fire then), nor such a gun beside
 *   anything;
 * - more than one, or no hand to take it: the inventory, as its button opens it;
 * - nothing there: a word on the warning line.
 * A soldier without an inventory (a tank) grabs nothing.
 * @param action The key's action (passed on to the inventory button).
 */
void FirstPersonMode::grabItemUnderfoot(Action *action)
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit || !canAct() || _save->isPreview() || !unit->hasInventory() || !unit->getTile())
	{
		return;
	}
	const std::vector<BattleItem*> &items = *unit->getTile()->getInventory();
	if (items.empty())
	{
		_state->warning("STR_FPS_NOTHING_UNDERFOOT");
		return;
	}

	// A lone item: the first free hand that takes it.
	if (items.size() == 1)
	{
		BattleItem *item = items.front();
		RuleInventory *rightHand = _game->getMod()->getInventoryRightHand(), *leftHand = _game->getMod()->getInventoryLeftHand();
		BattleItem *inRight = unit->getRightHandWeapon(), *inLeft = unit->getLeftHandWeapon();
		auto takes = [&](RuleInventory *hand, const BattleItem *held, const BattleItem *other)
		{
			return hand && !held && item->getRules()->canBePlacedIntoInventorySection(hand) && hand->fitItemInSlot(item->getRules(), 0, 0)
				&& !(other && (other->getRules()->isBlockingBothHands() || item->getRules()->isBlockingBothHands()));
		};
		RuleInventory *hand = takes(rightHand, inRight, inLeft) ? rightHand : takes(leftHand, inLeft, inRight) ? leftHand : nullptr;
		if (hand)
		{
			if (!unit->spendTimeUnits(item->getMoveToCost(hand)))
			{
				_state->warning("STR_NOT_ENOUGH_TIME_UNITS");
				return;
			}
			_state->_battleGame->cancelCurrentAction();
			endHitLogPick(); // (as the inventory on the map)
			_save->getTileEngine()->itemMoveInventory(unit->getTile(), unit, item, hand, 0, 0);
			_state->updateSoldierInfo(false);
			const std::string name = _game->getSavedGame()->isResearched(item->getRules()->getRequirements())
				? _state->tr(item->getRules()->getName()) : _state->tr("STR_ALIEN_ARTIFACT");
			_state->warningRaw(_state->tr("STR_FPS_ITEM_GRABBED").arg(name));
			return;
		}
	}

	// More, or no hand to take it: the inventory.
	_state->btnInventoryClick(action);
}

/**
 * Whom a melee blow would strike now, by the crosshair (a player's report, "Melee locked to compass
 * facing": the crosshair on a cabinet to the north-west, the soldier facing north, the blow struck
 * the unit to the north, and the other way round; the owner: the crosshair first, as the medi-kit
 * aims, see medikitPatient): a unit standing under the crosshair (or the free cursor: its
 * hitbox or picture, see updatePointedUnit) on a tile
 * next to the soldier, by the game's melee reach (TileEngine::validMeleeRange, any of the eight
 * ways: the one needing the fewest eighths of a turn), the soldier first turning to face it; a
 * unit farther off, out of range. A unit straight above or below the soldier (on a lift, in a
 * shaft, flying just above; GitHub issue #33), which the game's melee never reaches: struck if the
 * game's own line from the blow's origin reaches it (validMeleeRange's origin and test,
 * TileEngine::canTargetUnit), nothing solid in between (a UFO lift's upper pad is a floor
 * between, so a unit on the next level stays out of reach), without a turn. With no unit under the
 * crosshair, none (fire goes on to the wall, door or object under it, then to the way the soldier
 * faces).
 * @param unit The soldier striking.
 * @return The unit struck (null if none, with the reason when it's out of reach), the tile it's
 *   struck on and the way to turn to it.
 */
FirstPersonMode::MeleeAim FirstPersonMode::meleeTarget(BattleUnit *unit) const
{
	MeleeAim aim;
	BattleUnit *pointed = pointedUnit();
	if (!pointed || pointed == unit)
	{
		return aim;
	}
	int bestEighths = 9;
	for (int direction = 0; direction < 8; ++direction)
	{
		Position reachedTile;
		const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
		if (eighths < bestEighths && _save->getTileEngine()->validMeleeRange(unit->getPosition(), direction, unit, pointed, &reachedTile))
		{
			bestEighths = eighths;
			aim.direction = direction;
			aim.tile = reachedTile;
		}
	}
	// Straight above or below: the game's line from the blow's origin (as validMeleeRange's: the
	// tile's middle, 4 voxels under the top of the unit, and the armor's melee offset).
	const Position at = unit->getPosition();
	const int size = unit->getArmor()->getSize();
	for (int x = 0; x < size && aim.direction < 0; ++x)
	{
		for (int y = 0; y < size && aim.direction < 0; ++y)
		{
			for (const int dz : { 1, -1 })
			{
				Tile *origin = _save->getTile(at + Position(x, y, 0));
				Tile *target = _save->getTile(at + Position(x, y, dz));
				if (!origin || !target || target->getUnit() != pointed)
				{
					continue;
				}
				Position originVoxel = origin->getPosition().toVoxel() + Position(8, 8, unit->getHeight() + unit->getFloatHeight() - 4
					- origin->getTerrainLevel() + unit->getArmor()->getMeleeOriginVoxelVerticalOffset());
				Position targetVoxel;
				// (by the game's own shapes, as its melee reach: setting "Realistic hitboxes",
				// see TileEngine::validMeleeRange)
				const bool shapesBefore = _save->getTileEngine()->setGameShapesOnly(true);
				const bool reached = _save->getTileEngine()->canTargetUnit(&originVoxel, target, &targetVoxel, unit, false);
				_save->getTileEngine()->setGameShapesOnly(shapesBefore);
				if (reached)
				{
					aim.direction = unit->getDirection();
					aim.tile = target->getPosition();
					break;
				}
			}
		}
	}
	if (aim.direction < 0)
	{
		aim.refusal = "STR_OUT_OF_RANGE";
		return aim;
	}
	aim.target = pointed;
	return aim;
}

/**
 * The body a melee blow at the downed would strike now (setting "Melee hits walls and the downed",
 * see meleeDowned), by the crosshair first, as meleeTarget finds a standing unit (a player, GitHub
 * issue #107: "Melee striking down bodies doesn't work diagonally": only a body in the tile the
 * soldier faced was struck, and with "Turning costs TU" the head looks to a diagonal tile without
 * the soldier turning): the body under the crosshair (its picture, see
 * FirstPersonView::getBodyAtPointer) lying at the soldier's feet, or on a tile next to them any of
 * the eight ways (the way needing the fewest eighths of a turn; on its floor, or on the top of
 * stairs below it, as the game's melee looks; no wall in between), the soldier first turning to
 * face it; one under the crosshair farther off, out of range. With no body under the crosshair, as
 * before: one in the tile the soldier faces, or else at their feet.
 * @param unit The soldier striking.
 * @return The body struck (null if none, with the reason when the one under the crosshair is out
 *   of reach), the tile it lies on and the way to turn to it (-1: no turn).
 */
FirstPersonMode::MeleeAim FirstPersonMode::meleeDownedTarget(BattleUnit *unit) const
{
	MeleeAim aim;
	Tile *ownTile = _save->getTile(unit->getPosition());
	// The unconscious unit lying on a tile (the first, or the one wanted), if any.
	auto bodyOn = [&](Tile *tile, const BattleUnit *wanted) -> BattleUnit* {
		for (BattleItem *item : tile ? *tile->getInventory() : std::vector<BattleItem*>())
		{
			BattleUnit *lying = item->getUnit();
			if (lying && lying != unit && lying->getStatus() == STATUS_UNCONSCIOUS && (!wanted || lying == wanted))
			{
				return lying;
			}
		}
		return nullptr;
	};
	// The tile next to the soldier a way (on its floor, or on the top of stairs below it, as the
	// game's melee looks), or null with a wall in between.
	auto tileTowards = [&](int direction) -> Tile* {
		Position step;
		Pathfinding::directionToVector(direction, &step);
		Tile *tile = _save->getTile(unit->getPosition() + step);
		if (tile && tile->hasNoFloor(_save) && _save->getBelowTile(tile) && _save->getBelowTile(tile)->getTerrainLevel() <= -16)
		{
			tile = _save->getBelowTile(tile);
		}
		return ownTile && tile && !_save->getPathfinding()->isBlockedDirection(unit, ownTile, direction) ? tile : nullptr;
	};

	// A body under the crosshair: at the feet, beside the soldier, or out of range.
	BattleUnit *pointed = _view->getBodyAtPointer();
	if (pointed && pointed != unit)
	{
		if (bodyOn(ownTile, pointed))
		{
			aim.target = pointed;
			aim.tile = unit->getPosition();
			return aim;
		}
		int bestEighths = 9;
		for (int direction = 0; direction < 8; ++direction)
		{
			const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
			Tile *tile = eighths < bestEighths ? tileTowards(direction) : nullptr;
			if (tile && bodyOn(tile, pointed))
			{
				bestEighths = eighths;
				aim.direction = direction;
				aim.tile = tile->getPosition();
			}
		}
		if (aim.direction < 0)
		{
			aim.refusal = "STR_OUT_OF_RANGE";
			return aim;
		}
		aim.target = pointed;
		return aim;
	}

	// None under the crosshair: one in the tile the soldier faces, or else at their feet.
	for (Tile *tile : { tileTowards(unit->getDirection()), ownTile })
	{
		if (BattleUnit *body = bodyOn(tile, nullptr))
		{
			aim.target = body;
			aim.tile = tile->getPosition();
			return aim;
		}
	}
	return aim;
}

/**
 * Turns the soldier to face a way before using something on a neighbour (a medi-kit's patient, a
 * melee blow's target, the body or the terrain it strikes, see useItemDirectly, fire and
 * meleeDowned). With "Turning
 * costs TU" an eighth at a time the shorter way round, each the armor's turn cost (as the game's
 * turn charges it; nothing in Doom mode), the turn and the use both wanting their time units
 * before either is spent; with free turning for nothing. In VR mode no turn: refused, saying the
 * soldier must be turned with the stick first.
 * @param unit The soldier.
 * @param direction The way to face (-1, or the way faced already: no turn).
 * @param useTime The time units the use takes after the turn.
 * @return False, with the game's warning, if the time units won't cover the turn and the use.
 */
bool FirstPersonMode::turnBeforeUse(BattleUnit *unit, int direction, int useTime)
{
	if (direction < 0 || direction == unit->getDirection())
	{
		return true;
	}
	// (VR mode: nothing turns the soldier but the right stick: a use that needs a turn waits for one)
	if (vrOn())
	{
		vrWarnArc();
		return false;
	}
	const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
	const int turnCost = Options::fpsTurnCost && !doomModeOn() ? eighths * unit->getTurnCost() : 0;
	if (turnCost > 0 && unit->getTimeUnits() < turnCost + useTime)
	{
		_state->warning("STR_NOT_ENOUGH_TIME_UNITS");
		return false;
	}
	unit->spendTimeUnits(turnCost);
	unit->setDirection(direction);
	TileEngine *tileEngine = _save->getTileEngine();
	tileEngine->calculateFOV(unit);
	tileEngine->calculateFOV(unit->getPosition(), 1, false); // others' view of this unit, as after the game's turn
	_state->updateSoldierInfo(false);
	return true;
}

/**
 * The way a unit faces a point: the way it faces already while the point lies ahead of it (within FacingKept eighths
 * of a turn to either side: what is struck beside the crosshair's middle line needs no turn), else the eighth the
 * point lies in from the unit's middle. A melee blow at a wall, door or object turns the soldier so (a player's report, GitHub issue #170:
 * "melee turn whiplash against windows", "particularly an issue with north, turning someone southeast"): it turned
 * to the tile the part belongs to, and a wall ahead is the north or west wall of a tile that can lie beside the
 * soldier or behind the wall's line: the window ahead and a little to the right, the north wall of the tile to the
 * east, turned the soldier east for the blow.
 * @param unit The unit.
 * @param voxel The point, in voxels.
 * @return The direction, 0-7.
 */
int FirstPersonMode::facingTo(const BattleUnit *unit, Position voxel)
{
	const double FacingKept = 1.5; // (67.5 degrees)
	const double half = unit->getArmor()->getSize() * 8.0;
	const double x = voxel.x + 0.5 - (unit->getPosition().x * 16 + half), y = voxel.y + 0.5 - (unit->getPosition().y * 16 + half);
	if (x * x + y * y < 1.0) return unit->getDirection();
	// (direction 0 is north, -y, and they go round clockwise: east +x; in eighths of a turn)
	const double bearing = std::atan2(x, -y) / (3.14159265358979323846 / 4.0);
	double off = std::fmod(bearing - unit->getDirection() + 16.0, 8.0);
	if (off > 4.0) off -= 8.0;
	if (std::abs(off) <= FacingKept) return unit->getDirection();
	return ((int)std::lround(bearing) + 8) % 8;
}

/**
 * Whether a melee blow may strike terrain: the mod switches the game's terrain melee on
 * (extendedTerrainMelee) or the setting "Melee hits walls and the downed" does for the 3D view,
 * and the weapon damages terrain at all (a melee weapon's own damage, else its melee's; as the
 * game's own check, validTerrainMeleeRange).
 * @param weapon The weapon (or fist) striking.
 * @return True if the blow may strike a wall, door or object.
 */
bool FirstPersonMode::meleeStrikesTerrain(BattleItem *weapon) const
{
	if (!Options::fpsMeleeTerrain && Mod::EXTENDED_TERRAIN_MELEE <= 0)
	{
		return false;
	}
	const RuleItem *rules = weapon ? weapon->getRules() : nullptr;
	return !rules || (rules->getBattleType() == BT_MELEE ? rules->getDamageType() : rules->getMeleeType())->ToTile != 0.0;
}

/**
 * The terrain a melee blow at the crosshair meets (a player's report: melee couldn't strike a
 * structure diagonally in front, "Preferably you should be able to melee any voxel structure
 * within around 1 tile of the player, and base it entirely on where first person crosshair is";
 * on stairs the walls of both floors ahead): what the crosshair meets, by the game's own line
 * (see aimAt), if it's a wall, a door or an object (the game's terrain melee knows no floors), no
 * farther from the eye than MeleeTerrainReach, on the unit's own tile or one next to it (the eight
 * around, a level up or down too: the owner's choice). The game's terrain melee then strikes that
 * part of that tile, if the blow may strike terrain (see meleeStrikesTerrain); if it may not, the
 * blow strikes nothing (a player's report: the crosshair on a cabinet, the blow struck the unit
 * the soldier faced). Floors too when asked (setting "Melee hits floors", with terrain melee on:
 * the floor at the feet or around, the ceiling above; see meleeFloor).
 * @param unit The soldier striking.
 * @param struck Set to the voxel the crosshair meets.
 * @param part Set to the part met (V_WESTWALL, V_NORTHWALL, V_OBJECT, or V_FLOOR if asked).
 * @param floors Whether a floor counts.
 * @return True if the crosshair meets a wall, door or object (or floor) within reach.
 */
bool FirstPersonMode::crosshairTerrainMelee(BattleUnit *unit, Position &struck, int &part, bool floors) const
{
	// What the crosshair meets: a wall, a door or an object (or a floor), within reach.
	int hitType = V_EMPTY;
	if (!aimAt(viewPixelX(canvasWidth() / 2), viewPixelY(canvasHeight() / 2), unit, struck, &hitType)
		|| (hitType != V_WESTWALL && hitType != V_NORTHWALL && hitType != V_OBJECT && !(floors && hitType == V_FLOOR)))
	{
		return false;
	}
	double eye[3];
	_view->getEye(eye);
	const double dx = struck.x + 0.5 - eye[0], dy = struck.y + 0.5 - eye[1], dz = struck.z + 0.5 - eye[2];
	if (dx * dx + dy * dy + dz * dz > MeleeTerrainReach * MeleeTerrainReach)
	{
		return false;
	}
	// On the unit's own tile or one next to it, a level up or down included.
	const Position tile = struck.toTile(), at = unit->getPosition();
	const int size = unit->getArmor()->getSize();
	if (tile.x < at.x - 1 || tile.x > at.x + size || tile.y < at.y - 1 || tile.y > at.y + size || std::abs(tile.z - at.z) > 1)
	{
		return false;
	}
	const Tile *target = _save->getTile(tile);
	if (!target || !target->getMapData((TilePart)hitType))
	{
		return false;
	}
	part = hitType;
	return true;
}

/**
 * Finds what a shot would hit through a pixel of the view: the first voxel along that ray,
 * found by the game's own line of fire (TileEngine::calculateLineVoxel, the same 3D Bresenham
 * line through the same voxel shapes a real shot flies along). Walls, objects, floors and units
 * all stop it, except the soldier himself; units the player can't see are passed through
 * (unless the game is in debug mode), so the crosshair gives nothing away. Off into the sky,
 * it gives a point of the open air on the ray instead, inside the map (see skyReach), which a
 * shot may aim at as at any other: the game takes an empty tile as a target (its middle), and the
 * round flies on along the line past it.
 * (VR mode with a right hand: along the weapon's barrel from its muzzle, whatever the pixel; see
 * aimRay.)
 * @param pixelX Pixel column in the 3D view.
 * @param pixelY Pixel row in the 3D view.
 * @param unit The soldier looking (left out of the line).
 * @param voxel Set to the voxel hit, or to the point of open air on the ray.
 * @param voxelType If given, set to what was hit (V_FLOOR, V_WESTWALL, V_NORTHWALL, V_OBJECT,
 *   V_UNIT; V_EMPTY for nothing).
 * @return True if something was hit.
 */
bool FirstPersonMode::aimAt(int pixelX, int pixelY, BattleUnit *unit, Position &voxel, int *voxelType) const
{
	double origin[3], rayDirection[3];
	aimRay(pixelX, pixelY, origin, rayDirection);
	return aimAlong(origin, rayDirection, unit, voxel, voxelType);
}

/**
 * The aim's ray through a pixel of the view, in voxels (16 per tile across, 24 per level): from
 * the eye through it; in VR mode with a right hand (see vrUpdateRifle) from the weapon's muzzle
 * along its barrel, whatever the pixel (the owner: "Controller moves the weapon and crosshair").
 * @param pixelX Pixel column in the 3D view.
 * @param pixelY Pixel row in the 3D view.
 * @param origin Set to where the ray starts.
 * @param direction Set to its way, a unit vector in the voxel grid.
 */
void FirstPersonMode::aimRay(int pixelX, int pixelY, double origin[3], double direction[3]) const
{
	if (vrRifleAims())
	{
		std::copy(_vrRifle.muzzle, _vrRifle.muzzle + 3, origin);
		std::copy(_vrRifle.aimGrid, _vrRifle.aimGrid + 3, direction);
		return;
	}
	_view->getEye(origin);
	_view->getRayDirection(pixelX + aimPixelShift(), pixelY + aimPixelShift(), direction);
}

/**
 * What a shot would hit along a ray (see aimAt): the first voxel on it, by the game's own line of
 * fire, or the point of open air on it.
 * @param eye Where the ray starts, in voxels.
 * @param rayDirection Its way, a unit vector in the voxel grid.
 * @param unit The soldier looking (left out of the line).
 * @param voxel Set to the voxel hit, or to the point of open air on the ray.
 * @param voxelType If given, set to what was hit.
 * @param seen The view whose glass the aim stops on (null: the 3D view's; 3DIso's own, see isoExactPoint).
 * @return True if something was hit.
 */
bool FirstPersonMode::aimAlong(const double eye[3], const double rayDirection[3], BattleUnit *unit, Position &voxel, int *voxelType, const FirstPersonView *seen) const
{
	const Position rayOrigin((int)eye[0], (int)eye[1], (int)eye[2]);
	const Position farPoint(rayOrigin.x + (int)(rayDirection[0] * 1500), rayOrigin.y + (int)(rayDirection[1] * 1500),
		rayOrigin.z + (int)(rayDirection[2] * 1500));

	// Walk the game's line of fire out to 1500 voxels. Without storing the whole trajectory the
	// game keeps only the point where the line stopped. The arguments after the trajectory:
	// leave the soldier out, test every unit, and skip units the player can't see. The line walks
	// the voxels from the one the eye is in, whose middle can be half a voxel off the eye each
	// way; with "Realistic hitboxes" the units' pictures it meets are tested along the eye's own
	// ray (see FirstPerson::ExactLine), so the crosshair finds a unit exactly where it shows.
	std::vector<Position> trajectory;
	int hitType;
	{
		const FirstPerson::ExactLine exactLine(eye, rayDirection, rayOrigin);
		hitType = _save->getTileEngine()->calculateLineVoxel(rayOrigin, farPoint, false, &trajectory, unit, nullptr, !_save->getDebugMode());
	}
	// Window glass the view draws before whatever the game's line meets (or before the sky): the
	// aim stops on it, half a voxel into the pane (the owner, GitHub issue #75: "All aiming stops at
	// glass"; the game's line may slip between the layers of a pane's voxels, where the view shows
	// smooth glass). It's aimed at as the wall it is: a shot goes for it, a blow strikes it.
	{
		const bool gameHit = hitType != V_EMPTY && hitType != V_OUTOFBOUNDS && !trajectory.empty();
		const double gameDistance = gameHit ? std::sqrt(std::pow(trajectory.front().x + 0.5 - eye[0], 2) + std::pow(trajectory.front().y + 0.5 - eye[1], 2)
			+ std::pow(trajectory.front().z + 0.5 - eye[2], 2)) : 1500.0;
		const float from[3] = { (float)eye[0], (float)eye[1], (float)eye[2] };
		const float along[3] = { (float)rayDirection[0], (float)rayDirection[1], (float)rayDirection[2] };
		float glassPoint[3];
		int glassTile = -1, glassPart = -1;
		if ((seen ? seen : _view)->glassAlong(from, along, (float)gameDistance, glassPoint, glassTile, glassPart))
		{
			voxel = Position((int)std::floor(glassPoint[0] + along[0] * 0.5f), (int)std::floor(glassPoint[1] + along[1] * 0.5f),
				(int)std::floor(glassPoint[2] + along[2] * 0.5f));
			if (voxelType) *voxelType = glassPart; // (the tile parts and the voxel types count alike: V_WESTWALL is O_WESTWALL)
			return true;
		}
	}
	if (hitType != V_EMPTY && hitType != V_OUTOFBOUNDS && !trajectory.empty())
	{
		voxel = trajectory.front(); // a floor, a wall, an object or a unit was hit
		if (voxelType) *voxelType = hitType;
		return true;
	}
	if (voxelType) *voxelType = V_EMPTY;

	// Nothing hit (the sky, or out of the map): the point of the open air on the ray itself, as far
	// as skyReach, or the last one inside the map where the ray leaves it sooner. (A point beyond
	// the map, pulled back in one axis at a time, lay off to the side: a player's report, the shot
	// went "almost sideways" at the map's edge.)
	double reach = skyReach(unit);
	const double mapEnd[3] = { _save->getMapSizeX() * 16.0, _save->getMapSizeY() * 16.0, _save->getMapSizeZ() * 24.0 };
	for (int axis = 0; axis < 3; ++axis)
	{
		if (rayDirection[axis] > 1e-9) reach = std::min(reach, (mapEnd[axis] - 1.0 - eye[axis]) / rayDirection[axis]);
		else if (rayDirection[axis] < -1e-9) reach = std::min(reach, -eye[axis] / rayDirection[axis]);
	}
	reach = std::max(0.0, reach);
	voxel = Position((int)std::floor(eye[0] + rayDirection[0] * reach), (int)std::floor(eye[1] + rayDirection[1] * reach),
		(int)std::floor(eye[2] + rayDirection[2] * reach));
	// Steeply up near the top of the map the ray leaves it within the soldier's own tile, and a shot
	// at his own tile turned him to face south, and with the game's own aim shot his own floor (the
	// bug hunt after 184): the point a tile on along the ray's heading instead (straight up, the way
	// he faces), level with where the ray left the map. The map takes no target above its top, so
	// such a shot goes a little lower than the crosshair; its path shows it.
	if (unit)
	{
		const Position unitTile = unit->getPosition();
		const int size = unit->getArmor()->getSize();
		const Position pointTile = voxel.toTile();
		if (pointTile.x >= unitTile.x && pointTile.x < unitTile.x + size && pointTile.y >= unitTile.y && pointTile.y < unitTile.y + size)
		{
			double headingX = rayDirection[0], headingY = rayDirection[1];
			const double headingLength = std::sqrt(headingX * headingX + headingY * headingY);
			if (headingLength < 0.05)
			{
				Position facing;
				Pathfinding::directionToVector(unit->getDirection(), &facing);
				headingX = facing.x;
				headingY = facing.y;
			}
			const double out = 8.0 + 8.0 * size; // from the eye, past the soldier's tiles
			const double scale = out / std::max(0.05, std::sqrt(headingX * headingX + headingY * headingY));
			voxel.x = (int)std::floor(eye[0] + headingX * scale);
			voxel.y = (int)std::floor(eye[1] + headingY * scale);
		}
	}
	voxel.x = std::clamp<int>(voxel.x, 0, (int)mapEnd[0] - 1);
	voxel.y = std::clamp<int>(voxel.y, 0, (int)mapEnd[1] - 1);
	voxel.z = std::clamp<int>(voxel.z, 0, (int)mapEnd[2] - 1);
	return false;
}

/**
 * How far along the crosshair's ray a shot at the open sky aims (see aimAt): SkyAimReach, or less
 * for a weapon whose range ends sooner, a tile short of its end as the game counts tiles (it
 * refuses a shot at a tile beyond it: "Out of range"; a tile and a half, as a diagonal's tiles round
 * up), but a tile at least, so the point never
 * falls on the eye itself (a line with no length has no direction).
 * @param unit The soldier aiming (null: SkyAimReach).
 * @return The reach, in voxels.
 */
double FirstPersonMode::skyReach(BattleUnit *unit) const
{
	const BattleItem *weapon = unit ? activeWeapon(unit) : nullptr;
	if (!weapon)
	{
		return SkyAimReach;
	}
	return std::clamp((weapon->getRules()->getMaxRange() - 1.5) * 16.0, 16.0, SkyAimReach);
}

/**
 * Works out what's under the crosshair (the centre of the view) this frame, for the hit
 * chance and range shown under it.
 */
void FirstPersonMode::updateAim(BattleUnit *unit)
{
	_aimHitsSomething = aimAt(viewPixelX(canvasWidth() / 2), viewPixelY(canvasHeight() / 2), unit, _aimVoxel, &_aimVoxelType);
}

/**
 * What the game's turn before a shot or a throw at what's under the crosshair will cost (shown
 * on the compass). The game turns the soldier to face the target tile first (BattleUnit::
 * directionTo: the eighth it lies in), an eighth at a time the shorter way round, each eighth
 * costing the armor's turn cost (a tank's turret turns instead, for 1), as UnitTurnBState
 * charges it. A melee blow turns the soldier the same way to the unit under the crosshair beside
 * them, or to the wall, door or object under it, or to a body under it beside them (see fire,
 * meleeDowned, turnBeforeUse). Turning by the rules
 * only: with free turning the soldier faces the target for free first (see fire). Nothing for
 * psi (no turn) or in Doom mode (time units don't run out).
 * @param unit The soldier aiming.
 * @param direction Set to the way the soldier (or its turret) will face for the shot.
 * @param affordable Set to whether the soldier has the time units for the turn and the shot.
 * @param melee If given, set to whether it's a melee blow's turn.
 * @return The time units the turn will cost; 0 for no turn.
 */
int FirstPersonMode::shotTurnCost(BattleUnit *unit, int &direction, bool &affordable, bool *melee) const
{
	direction = -1;
	affordable = true;
	if (melee) *melee = false;
	if (!Options::fpsTurnCost || doomModeOn() || !unit || vrOn()) // (VR mode: no turn before a use, see vrInArc)
	{
		return 0;
	}

	// The weapon and mode the next click fires, as the crosshair works them out.
	BattleItem *weapon = activeWeapon(unit);
	const BattleAction *action = _state->_battleGame->getCurrentAction();
	if (action->targeting && action->actor == unit && action->weapon)
	{
		weapon = action->weapon;
	}
	const BattleActionType mode = weapon ? _fireMode : BA_NONE;
	if (mode == BA_HIT)
	{
		// A melee blow: the turn to the unit under the crosshair beside the soldier, or to the
		// wall, door or object under it within reach, or, with no one standing in reach the way
		// the soldier faces, to a body under it beside them (setting "Melee hits walls and the
		// downed"), as fire takes them.
		const MeleeAim aim = meleeTarget(unit);
		Position struck, facedTile;
		int part = V_EMPTY;
		if (aim.target)
		{
			direction = aim.direction;
		}
		else if (aim.refusal.empty() && meleeStrikesTerrain(weapon) && crosshairTerrainMelee(unit, struck, part, Options::fpsMeleeFloors))
		{
			direction = facingTo(unit, struck);
		}
		else if (aim.refusal.empty() && Options::fpsMeleeTerrain
			&& !_save->getTileEngine()->validMeleeRange(unit->getPosition(), unit->getDirection(), unit, nullptr, &facedTile))
		{
			direction = meleeDownedTarget(unit).direction;
		}
		if (direction < 0 || direction == unit->getDirection())
		{
			direction = -1;
			return 0;
		}
		if (melee) *melee = true;
		const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
		const int cost = eighths * unit->getTurnCost();
		affordable = cost + BattleActionCost(mode, unit, weapon).Time <= unit->getTimeUnits();
		return cost;
	}
	if (!isShot(mode) && mode != BA_THROW)
	{
		return 0;
	}

	// The target tile as fire() takes it (kept inside the map), and the eighths to turn.
	Position targetTile = _aimVoxel.toTile();
	targetTile.x = std::clamp<int>(targetTile.x, 0, _save->getMapSizeX() - 1);
	targetTile.y = std::clamp<int>(targetTile.y, 0, _save->getMapSizeY() - 1);
	targetTile.z = std::clamp<int>(targetTile.z, 0, _save->getMapSizeZ() - 1);
	const bool turret = unit->getTurretType() != -1;
	direction = unit->directionTo(targetTile);
	const int facing = turret ? unit->getTurretDirection() : unit->getDirection();
	const int eighths = std::min((direction - facing + 8) % 8, (facing - direction + 8) % 8);
	const int cost = eighths * (turret ? 1 : unit->getTurnCost());
	affordable = cost + BattleActionCost(mode, unit, weapon).Time <= unit->getTimeUnits();
	return cost;
}

/**
 * A spray burst being marked (the game's "spray" auto shot, see fire), every frame: the points
 * marked so far and the next one, the tile under the crosshair, for the view to draw (see
 * FirstPersonView::drawSprayMarks); none while nothing is being marked. Each on its tile's floor,
 * in the middle, where the player clicked, as the map marks the tiles themselves (the game aims
 * the rounds at the middles of those tiles, waist high, which looking down at the ground nearby
 * would be out of the top of the view).
 * @param unit The soldier being looked through, or null.
 */
void FirstPersonMode::updateSprayMarks(BattleUnit *unit)
{
	const BattleAction *action = _state->_battleGame->getCurrentAction();
	auto onFloor = [this](Position tile) {
		tile.x = std::clamp<int>(tile.x, 0, _save->getMapSizeX() - 1);
		tile.y = std::clamp<int>(tile.y, 0, _save->getMapSizeY() - 1);
		tile.z = std::clamp<int>(tile.z, 0, _save->getMapSizeZ() - 1);
		const Tile *mapTile = _save->getTile(tile);
		return Position(tile.x * 16 + 8, tile.y * 16 + 8, tile.z * 24 - (mapTile ? mapTile->getTerrainLevel() : 0) + 1);
	};
	std::vector<Position> points;
	if (unit && isActive() && action->sprayTargeting && action->actor == unit)
	{
		for (const Position &tile : action->waypoints)
		{
			points.push_back(onFloor(tile));
		}
	}
	_view->setSprayMarks(points, onFloor(_aimVoxel.toTile()));
}

/**
 * Pulls a grenade's pin for Doom mode's real-time fuse (see fire, updateDoomFuses): the game's
 * own prime action with its fuse at 0, if it isn't primed yet (the time units Doom mode refills,
 * the item's own prime message and sound), our pin's click where the item has no sound of its
 * own, and the fuse: the setting "Doom grenade fuse", burning from a moment or not yet.
 * @param unit The soldier holding it.
 * @param grenade The grenade.
 * @param lit When its fuse starts burning (SDL ticks); 0: when it leaves the hand.
 */
void FirstPersonMode::pullDoomPin(BattleUnit *unit, BattleItem *grenade, Uint32 lit)
{
	if (grenade->getFuseTimer() < 0)
	{
		BattleAction *action = _state->_battleGame->getCurrentAction();
		action->actor = unit;
		action->weapon = grenade;
		action->type = BA_PRIME;
		action->value = 0;
		action->targeting = false;
		action->result.clear();
		action->updateTU();
		_state->_battleGame->handleNonTargetAction();
	}
	if (grenade->getFuseTimer() < 0)
	{
		return; // the game refused (it says why)
	}
	if (grenade->getRules()->getPrimeSoundRaw().empty())
	{
		_sounds->play(FirstPersonSounds::PIN);
	}
	_doomFuses[grenade->getId()] = { lit, (Uint32)std::clamp(Options::fpsDoomGrenadeFuse, 1, FirstPerson::DoomFuseMaxSeconds) * 1000 };
}

/**
 * Doom free grenades (setting "Doom free grenades with airburst"): throws a grenade at a point
 * by the 3D view's own throw, not the game's, so it goes wherever the crosshair points: under a
 * roof, over a wall, at a point in the air. It leaves the hand (its real-time fuse, if it has one,
 * starts burning) from just below the eye and flies a real arc that passes through the point,
 * taking FreeGrenadeSpeed to get there (within FreeGrenadeTimeMin and Max), and no further than
 * the soldier could throw it by the game's rules (their strength against its weight) nor than a
 * person can throw (FreeGrenadeMaxTiles); then on, until it meets something. A short battle state holds the battle meanwhile, as the game's
 * flight does (see stepFreeGrenade). It makes the game's throw sound, and enemies may react to
 * it as to any throw. Time units: Doom mode refills them.
 * @param unit The thrower.
 * @param grenade The grenade, in their hand.
 * @param aimedVoxel The point under the crosshair (far along the view for the sky).
 */
void FirstPersonMode::throwFreeGrenade(BattleUnit *unit, BattleItem *grenade, const Position &aimedVoxel)
{
	// From just below the eye, a little ahead of it.
	double eye[3];
	_view->getEye(eye);
	const double yaw = _view->getYawDegrees() * Pi / 180.0;
	const float start[3] = { (float)(eye[0] + std::cos(yaw) * 3.0), (float)(eye[1] + std::sin(yaw) * 3.0), (float)(eye[2] - 3.0) };

	// To the point, or as far towards it as the soldier can throw this: the game's own reach for
	// their strength against its weight, but never further than a person can throw (see
	// FreeGrenadeMaxTiles: about 40 m for the strongest, less for the weaker).
	float towards[3] = { aimedVoxel.x + 0.5f - start[0], aimedVoxel.y + 0.5f - start[1], aimedVoxel.z + 0.5f - start[2] };
	const float level = std::sqrt(towards[0] * towards[0] + towards[1] * towards[1]);
	const int strength = unit->getBaseStats()->strength;
	const float humanReach = FreeGrenadeMaxTiles * 16.0f * std::min(1.0f, strength / FreeGrenadeFullStrength);
	const float reach = std::min(humanReach, (float)ProjectileFlyBState::getMaxThrowDistance(grenade->getTotalWeight(), strength, (int)-towards[2]) + 8.0f);
	if (level > reach)
	{
		for (float &axis : towards) axis *= reach / level;
	}

	// The arc through it: flying for a time that grows with the distance, rising enough at the
	// start that gravity brings it down there just then.
	const float distance = std::sqrt(towards[0] * towards[0] + towards[1] * towards[1] + towards[2] * towards[2]);
	const float seconds = std::clamp(distance / FreeGrenadeSpeed, FreeGrenadeTimeMin, FreeGrenadeTimeMax);
	FreeGrenade &flight = _freeGrenade;
	flight.item = grenade;
	flight.thrower = unit;
	for (int axis = 0; axis < 3; ++axis)
	{
		flight.position[axis] = start[axis];
		flight.velocity[axis] = towards[axis] / seconds;
	}
	flight.velocity[2] += 0.5f * FreeGrenadeGravity * seconds;
	flight.lastTick = SDL_GetTicks();

	// Out of the hand, the game's throw sound, the view drawing it, and the battle held while
	// it flies; enemies may react to the throw.
	grenade->moveToOwner(nullptr);
	_game->getMod()->getSoundByDepth(_save->getDepth(), Mod::ITEM_THROW)->play(-1, _state->_map->getSoundAngle(unit->getPosition()));
	_view->setFreeGrenade(grenade, flight.position, flight.velocity);
	BattlescapeGame *battleGame = _state->_battleGame;
	// The game's own aim for a throw of it (Throw picked from the item's menu) ends here, as the
	// game ends its own throws: else the next click would throw the same grenade again, from
	// wherever it lies by then.
	BattleAction *gameAction = battleGame->getCurrentAction();
	if (gameAction->targeting && gameAction->weapon == grenade)
	{
		gameAction->targeting = false;
		gameAction->type = BA_NONE;
	}
	battleGame->statePushBack(new FreeGrenadeFlight(battleGame, [this](Uint32 now) { return stepFreeGrenade(now); }));
	// (in the hit log as the game's throw: the grenade's note and the arrow of a thing let fly; a throw ends the pick)
	noteWeaponInHitLog(unit, grenade, BA_THROW, false);
	_save->appendToHitLog(HITLOG_NEW_SHOT, unit->getFaction());
	endHitLogPick();
	BattleAction throwAction;
	throwAction.type = BA_THROW;
	throwAction.actor = unit;
	throwAction.weapon = grenade;
	_save->getTileEngine()->checkReactionFire(unit, throwAction);
}

/**
 * Flies the Doom free grenade on to now (see throwFreeGrenade), called by its battle state:
 * - its real-time fuse ran out (Doom real-time grenades): it bursts where it is, in the air (the
 *   game's own explosion for a timed grenade there, which also takes the grenade away);
 * - else it moves on along its arc, a voxel at a time, until it meets something (the game's own
 *   voxel check, the thrower left out) or leaves the map by a side or the bottom: then it drops
 *   there as the game drops a thrown item (its landing sound; a grenade the game sets off on
 *   landing goes off), its fuse burning on. Above the map's top there's nothing to meet: it comes
 *   back down (one bursting up there bursts just under the top).
 * @param now The time (SDL ticks).
 * @return False once the flight is over (landed or burst).
 */
bool FirstPersonMode::stepFreeGrenade(Uint32 now)
{
	FreeGrenade &flight = _freeGrenade;
	BattleItem *grenade = flight.item;
	if (!grenade)
	{
		return false;
	}
	BattlescapeGame *battleGame = _state->_battleGame;
	auto finish = [&]()
	{
		flight.item = nullptr;
		_view->setFreeGrenade(nullptr, flight.position, flight.velocity);
		return false;
	};
	auto voxelAt = [](const float point[3]) { return Position((int)std::floor(point[0]), (int)std::floor(point[1]), (int)std::floor(point[2])); };

	// Burst in the air: the fuse has run out.
	const auto fuse = _doomFuses.find(grenade->getId());
	if (doomModeOn() && fuse != _doomFuses.end() && fuse->second.lit && now - fuse->second.lit >= fuse->second.length)
	{
		_doomFuses.erase(fuse);
		Position burst = voxelAt(flight.position);
		burst.z = std::min<int>(burst.z, _save->getMapSizeZ() * 24 - 1); // (above the map: just under its top)
		battleGame->statePushNext(new ExplosionBState(battleGame, burst, BattleActionAttack::GetBeforeShoot(BA_TRIGGER_TIMED_GRENADE, flight.thrower, grenade)));
		return finish();
	}

	// On along the arc, a voxel (or less) at a time.
	const float seconds = std::min(0.05f, (now - flight.lastTick) / 1000.0f);
	flight.lastTick = now;
	const float speed = std::sqrt(flight.velocity[0] * flight.velocity[0] + flight.velocity[1] * flight.velocity[1] + flight.velocity[2] * flight.velocity[2]);
	const int steps = std::max(1, (int)std::ceil(speed * seconds));
	const float stepSeconds = seconds / steps;
	const Position mapSize(_save->getMapSizeX() * 16, _save->getMapSizeY() * 16, _save->getMapSizeZ() * 24);
	for (int step = 0; step < steps; ++step)
	{
		float next[3];
		flight.velocity[2] -= FreeGrenadeGravity * stepSeconds;
		for (int axis = 0; axis < 3; ++axis) next[axis] = flight.position[axis] + flight.velocity[axis] * stepSeconds;
		// Out through a side or the bottom of the map: it lands there. Above the map's top there's
		// nothing to meet (it comes back down).
		const Position voxel = voxelAt(next);
		const bool outside = voxel.x < 0 || voxel.y < 0 || voxel.z < 0 || voxel.x >= mapSize.x || voxel.y >= mapSize.y;
		if (outside || (voxel.z < mapSize.z && _save->getTileEngine()->voxelCheck(voxel, flight.thrower) != V_EMPTY))
		{
			// Landed: dropped on the tile it was last in the air over (falling to its floor),
			// as the game lands a thrown item.
			Position tile = voxelAt(flight.position).toTile();
			tile.x = std::clamp<int>(tile.x, 0, _save->getMapSizeX() - 1);
			tile.y = std::clamp<int>(tile.y, 0, _save->getMapSizeY() - 1);
			tile.z = std::clamp<int>(tile.z, 0, _save->getMapSizeZ() - 1);
			_game->getMod()->getSoundByDepth(_save->getDepth(), Mod::ITEM_DROP)->play(-1, _state->_map->getSoundAngle(tile));
			if (grenade->fuseThrowEvent())
			{
				_doomFuses.erase(grenade->getId());
				battleGame->statePushNext(new ExplosionBState(battleGame, voxelAt(flight.position), BattleActionAttack::GetBeforeShoot(BA_TRIGGER_TIMED_GRENADE, flight.thrower, grenade)));
			}
			else
			{
				battleGame->dropItem(tile, grenade);
			}
			return finish();
		}
		std::copy(next, next + 3, flight.position);
		_view->breakGlassAt(voxel, flight.velocity, isActive()); // (glass in a window's opening shatters as it goes through)
	}
	_view->setFreeGrenade(grenade, flight.position, flight.velocity);
	return true;
}

/**
 * Is an item a grenade on a timer, one the Doom real-time fuse can take: a grenade (the
 * battle type: grenades, smoke grenades, high explosive) whose fuse is set by its thrower or
 * fixed, not one that goes off on landing (instant) or with none. Proximity grenades are another
 * battle type: they stay the game's own.
 * @param item The item (may be null).
 * @return True if it is.
 */
bool FirstPersonMode::timedGrenade(const BattleItem *item)
{
	if (!item) return false;
	const RuleItem *rules = item->getRules();
	return rules->getBattleType() == BT_GRENADE && rules->getFuseTimerType() != BFT_INSTANT && rules->getFuseTimerType() != BFT_NONE;
}

/**
 * Shows the path the next throw or shot would take (setting "Show trajectory": throws and
 * arcing shots, or every shot), or the path to a target marked for confirm fire (whatever the
 * setting), as a dotted line in the world (FirstPersonView::drawTrajectory). It is worked out
 * as the game will work it out, only without the accuracy roll (no dice are thrown for it):
 * - a throw or an arcing shot: from the game's origin voxel (the hand), the game picks the
 *   point to aim at on the target tile (a unit's middle, an object, a wall, the floor; a throw
 *   always the floor), finds the lowest curve that lands on the tile (TileEngine::
 *   validateThrow) and follows that parabola to where it comes down (calculateParabolaVoxel);
 *   a target it can't reach shows nothing (the game will say so);
 * - a straight shot: the line of fire from the game's origin to the point under the crosshair,
 *   up to whatever it meets first (calculateLineVoxel).
 * Both start from the side of the soldier the shot will leave from (leaning, see leanSide).
 * With dual wield the other gun's path shows too, from its muzzle, its own line or arc.
 * Worked out again only when what it depends on changes. A marked target is forgotten when the
 * soldier, their place, the weapon or the mode change, or the player's turn ends.
 * @param unit The soldier being looked through (may be null).
 * @param playerTurn It's the player's turn.
 */
void FirstPersonMode::updateTrajectory(BattleUnit *unit, bool playerTurn)
{
	// The weapon and the mode the next click uses (as the crosshair works them out).
	BattleItem *weapon = (playerTurn && unit) ? activeWeapon(unit) : nullptr;
	if (weapon)
	{
		const BattleAction *current = _state->_battleGame->getCurrentAction();
		if (current->targeting && current->actor == unit && current->weapon) weapon = current->weapon;
	}
	const BattleActionType mode = weapon ? _fireMode : BA_NONE;

	// A marked target lasts while nothing it was marked with changes.
	if (_confirmTile.x >= 0 && (!Options::fpsConfirmFire || !playerTurn || unit != _confirmUnit || !unit || unit->getPosition() != _confirmFrom
		|| weapon != _confirmWeapon || mode != _confirmMode))
	{
		clearConfirmMark();
	}
	const bool marked = _confirmTile.x >= 0;

	// Dual wield: the other gun's path too, drawn from its muzzle (a player: "when using dual
	// fire, both weapons need laser's for trajectory predictions"): the gun that fires along (see
	// pairedGun), its own line or arc at the same target, as it will fire.
	BattleActionType offMode = BA_NONE;
	BattleItem *otherWeapon = weapon && isShot(mode) && weapon == activeWeapon(unit) ? pairedGun(unit, weapon, mode, offMode) : nullptr;

	// What to show, for a gun and its mode: an arc for a throw or an arcing shot, a line for a
	// straight shot (setting All, or a marked target); nothing while the soldier can't act.
	auto arcs = [&](BattleItem *gun, BattleActionType gunMode) { return gunMode == BA_THROW || (isShot(gunMode) && gun->getArcingShot(gunMode)); };
	auto shows = [&](BattleItem *gun, BattleActionType gunMode) {
		const bool arcing = arcs(gun, gunMode), straight = isShot(gunMode) && !arcing && (Options::fpsTrajectory >= 2 || marked);
		return isActive() && unit && canAct() && (Options::fpsTrajectory >= 1 || marked) && (arcing || straight);
	};
	// Keep the warning independent of the optional laser and blast artwork.
	// Use the very same preview as the crosshair, never the combat RNG.
	const bool warn = Options::fpsFriendlyFireWarning && isActive() && !hudClean() && !feedShown()
		&& unit && unit->getFaction() == FACTION_PLAYER && weapon && canAct() &&
		(isShot(mode) || (mode == BA_THROW && weapon->getRules()->isGrenadeOrProxy()));
	const bool show = shows(weapon, mode);
	const bool showOther = otherWeapon && shows(otherWeapon, offMode);
	if (!showOther && !warn)
	{
		otherWeapon = nullptr;
	}
	// Setting "Blast radius": the ring round where an explosive aimed now goes off, its path shown or not (see blastRingOf).
	BattleActionAttack blast;
	const bool ring = Options::fpsBlastRadius && isActive() && unit && canAct() && weapon && (mode == BA_THROW || isShot(mode)) && blastAttack(unit, weapon, mode, blast);
	if (!show && !ring && !warn)
	{
		_friendlyFire = false;
		_laserAway = _laserRefused = false;
		if (!_trajectoryKey.empty())
		{
			_trajectoryKey.clear();
			_view->setTrajectory(std::vector<Position>());
			_view->setOtherTrajectory(std::vector<Position>());
			_view->clearBlastRing();
		}
		return;
	}
	// The target: the marked one, or the tile and point under the crosshair (as fire() takes
	// them, see aimedTile).
	const Position targetTile = marked ? _confirmTile : arcs(weapon, mode) ? arcTargetTile(_aimVoxel, _aimVoxelType, unit) : aimedTile(_aimVoxel);
	const Position targetVoxel = marked ? _confirmVoxel : _aimVoxel;
	const bool hitSomething = marked ? _confirmHits : _aimHitsSomething;

	// The side of the soldier a shot leaves from, as fire() picks it: leaning (setting "Lean
	// shots", or the lean keys) moves it off the middle (see leanSide).
	const BattleActionOrigin side = (Options::fpsLeanShots || leaningOut()) && isShot(mode) ? leanSide(unit, targetTile) : BattleActionOrigin::CENTRE;

	// Worked out again only when something it depends on changed (a throw depends on the
	// target's tile only, a line and an arcing shot at an exact point on the very point; an
	// FPS-style line on where the eye is too, its rounds leaving from there, see freeAimFrom).
	const Position from = unit->getPosition();
	const bool fromEye = freeAimOn(mode) || (otherWeapon && freeAimOn(offMode)) || closeEyeShot(mode, targetVoxel, hitSomething);
	const int eyeVoxelX = fromEye ? (int)std::floor(_eyeX + _leanShift[0]) : 0, eyeVoxelY = fromEye ? (int)std::floor(_eyeY + _leanShift[1]) : 0;
	// (an arcing shot aims at the exact point as a straight one does, see launchShot; a throw at the tile)
	const bool arcing = arcs(weapon, mode);
	const bool exactArc = arcing && (Options::fpsAimExact || freeAimOn(mode)) && hitSomething && isShot(mode);
	// ("Throwing" Modern: every arc and throw goes for the exact point, from a start that slides with the view: see throwPoint, slidingOrigin)
	const bool modernArc = arcing && Options::fpsThrowing == 1;
	const int startBearing = modernArc ? (int)std::lround(_view->getYawDegrees() * 4.0) : 0; // (quarter degrees: under a voxel of the start's slide)
	const bool keyedPoint = !arcing || exactArc || modernArc || !hitSomething || (otherWeapon && !arcs(otherWeapon, offMode)); // (at the open sky, an arc through the point: see skyArcPoint)
	const std::vector<int> key = { arcing ? 1 : 2, targetTile.x, targetTile.y, targetTile.z, keyedPoint ? targetVoxel.x : 0, keyedPoint ? targetVoxel.y : 0,
		keyedPoint ? targetVoxel.z : 0, from.x, from.y, from.z, unit->getDirection(), unit->isKneeled() ? 1 : 0, weapon->getId(), (int)mode, (int)side,
		Options::fpsForceArcing ? 1 : 0, Options::fpsForceBlocked ? 1 : 0, Options::oxceEnableOffCentreShooting ? 1 : 0, hitSomething ? 1 : 0,
		otherWeapon ? otherWeapon->getId() : -1, (int)offMode, eyeVoxelX, eyeVoxelY, Options::fpsThrowing, startBearing, show ? 1 : 0, ring ? 1 : 0,
		warn ? 1 : 0, unit->getId(), _save->getTurn(), _aimVoxelType, showOther ? 1 : 0 };
	if (key == _trajectoryKey)
	{
		return;
	}
	_trajectoryKey = key;

	// A gun's path, as the game will work it out for its action.
	TileEngine *tileEngine = _save->getTileEngine();
	auto pathOf = [&](BattleItem *gun, BattleActionType gunMode, std::vector<Position> &path, bool &metUnit) {
		BattleAction preview;
		preview.actor = unit;
		preview.weapon = gun;
		preview.type = gunMode;
		preview.target = targetTile;
		preview.relativeOrigin = side;
		const bool gunArcs = arcs(gun, gunMode);
		const bool gunExactArc = gunArcs && (Options::fpsAimExact || freeAimOn(gunMode) || Options::fpsThrowing == 1) && hitSomething && isShot(gunMode);
		if (gunExactArc) preview.targetVoxel = targetVoxel;
		// (a throw at the exact point too, with "Throwing" Modern: see throwPoint)
		if (gunMode == BA_THROW && Options::fpsThrowing == 1 && hitSomething) preview.targetVoxel = throwPoint(targetTile, targetVoxel);
		FirstPersonView::TrajectoryLook look = FirstPersonView::TRAJECTORY_ARC;
		if (gunArcs && !hitSomething)
		{
			// At the open sky: through the point on the crosshair's ray and on to where it comes
			// down, as launchShot fires it (a throw at the tile it comes down on, by the game's own
			// curve); none if every arc leaves the map (refused).
			Position point, landing;
			std::vector<Position> skyPath;
			if (skyArcPoint(preview, targetVoxel, point, landing, &skyPath))
			{
				if (gunMode == BA_THROW)
				{
					preview.target = landing.toTile();
					gameArcFound(preview, preview.target, &path);
				}
				else
				{
					path = skyPath;
				}
			}
		}
		else if (gunArcs)
		{
			// The game's own curve; or, for an arcing shot it would refuse, the forced one (setting
			// "Force arcing shots"), drawn yellow: it goes for the tile whatever it meets on the way.
			if (!gameArcFound(preview, targetTile, &path) && gunMode != BA_THROW && Options::fpsForceArcing && forcedArcFound(preview, targetTile, &path))
			{
				look = FirstPersonView::TRAJECTORY_FORCED;
			}
		}
		else
		{
			// The line of fire, up to what it meets, drawn as a laser sight: to the point under the
			// crosshair (FPS style; or with the game's own targeting, the line the shot takes, see
			// aimFor: to the point, to the game's own aim's, or forced, drawn yellow; or the one it
			// would take, dimmed, when the game will refuse it).
			// (FPS style: from the eye's place, as its rounds leave, see freeAimFrom)
			preview.freeAim = freeAimOn(gunMode);
			preview.eyeOrigin = closeEyeShot(gunMode, targetVoxel, hitSomething); // (up close with its setting: from the eye too)
			Position origin = tileEngine->getOriginVoxel(preview, _save->getTile(from)), voxel = targetVoxel;
			const ShotAim aim = freeAimOn(gunMode) ? AIM_EXACT : aimFor(preview, targetTile, targetVoxel, origin, voxel);
			// Keep the line result. A hit on an overhanging sprite can be
			// projected back to its tile, where a second voxel check may miss.
			metUnit = tileEngine->calculateLineVoxel(origin, voxel, true, &path, unit) == V_UNIT;
			// (a shot the game will refuse shows dimmed: no surprise "No line of fire")
			look = aim == AIM_FORCED ? FirstPersonView::TRAJECTORY_FORCED_LINE : aim == AIM_REFUSED ? FirstPersonView::TRAJECTORY_REFUSED_LINE
				: FirstPersonView::TRAJECTORY_STRAIGHT;
			// The game's own targeting, and the round won't land on the point under the crosshair (its
			// line leaves from the weapon, not the eye: something close is in its way, or the game's aim
			// went for another part of the target): seen from the eye its end is more than
			// LaserAwayVoxels off that point (at least LaserAwayAngle). The laser says so: dimmed, and "OFF"
			// left of the crosshair (see updateCrosshair; a player, GitHub issue #148, "off lasers";
			// the owner: mark it clearly).
			if (look == FirstPersonView::TRAJECTORY_STRAIGHT && !preview.freeAim && !path.empty())
			{
				double eye[3];
				_view->getEye(eye);
				const double toAimed[3] = { targetVoxel.x + 0.5 - eye[0], targetVoxel.y + 0.5 - eye[1], targetVoxel.z + 0.5 - eye[2] };
				const double toEnd[3] = { path.back().x + 0.5 - eye[0], path.back().y + 0.5 - eye[1], path.back().z + 0.5 - eye[2] };
				const double aimedLength = std::sqrt(toAimed[0] * toAimed[0] + toAimed[1] * toAimed[1] + toAimed[2] * toAimed[2]);
				const double endLength = std::sqrt(toEnd[0] * toEnd[0] + toEnd[1] * toEnd[1] + toEnd[2] * toEnd[2]);
				if (aimedLength > 0.0 && endLength > 0.0)
				{
					const double cosine = (toAimed[0] * toEnd[0] + toAimed[1] * toEnd[1] + toAimed[2] * toEnd[2]) / (aimedLength * endLength);
					const double allowed = std::min(LaserAwayMostAngle, std::max(LaserAwayAngle, std::atan(LaserAwayVoxels / aimedLength)));
					if (cosine < std::cos(allowed)) look = FirstPersonView::TRAJECTORY_AWAY_LINE;
				}
			}
		}
		if (warn && gunArcs && gunMode != BA_THROW && !path.empty())
			metUnit = tileEngine->voxelCheck(path.back(), unit) == V_UNIT;
		return look;
	};
	std::vector<Position> path, otherPath;
	const std::vector<Position> empty;
	bool metUnit = false, otherMetUnit = false;
	const FirstPersonView::TrajectoryLook look = pathOf(weapon, mode, path, metUnit);
	_laserAway = show && look == FirstPersonView::TRAJECTORY_AWAY_LINE;
	_laserRefused = show && look == FirstPersonView::TRAJECTORY_REFUSED_LINE;
	const FirstPersonView::TrajectoryLook otherLook = otherWeapon ? pathOf(otherWeapon, offMode, otherPath, otherMetUnit) : FirstPersonView::TRAJECTORY_ARC;
	_view->setTrajectory(show ? path : empty, look);
	_view->setOtherTrajectory(showOther ? otherPath : empty, otherLook);
	_friendlyFire = false;
	_view->clearBlastRing();
	auto checkPath = [&](BattleItem *item, BattleActionType action, const std::vector<Position> &points,
		FirstPersonView::TrajectoryLook result, bool hitUnit, bool drawRing) {
		if (points.empty() || result == FirstPersonView::TRAJECTORY_REFUSED_LINE) return;
		// A wall or another unit ends the trace. A soldier merely standing on
		// the same tile as a floor or wall impact is not a direct hit.
		if (warn && hitUnit)
		{
			const Tile *tile = _save->getTile(points.back().toTile());
			const BattleUnit *hit = tile ? tile->getOverlappingUnit(_save) : nullptr;
			if (hit && hit != unit && !hit->isOut() && hit->getFaction() == FACTION_PLAYER) _friendlyFire = true;
		}
		Position centre;
		float radius = 0;
		int damage = 0;
		if ((drawRing || (warn && !_friendlyFire)) && blastRingOf(unit, item, action, points, centre, radius, damage))
		{
			if (drawRing) _view->setBlastRing(centre, radius, damage);
			if (warn && !_friendlyFire) _friendlyFire = friendlyInBlast(unit, centre, radius);
		}
	};
	checkPath(weapon, mode, path, look, metUnit, ring);
	if (warn && otherWeapon && !_friendlyFire) checkPath(otherWeapon, offMode, otherPath, otherLook, otherMetUnit, false);
}

// The ring estimates open ground on the impact floor. Use the closest occupied
// square for large units. No inference about hidden enemies or damage through cover.
bool FirstPersonMode::friendlyInBlast(const BattleUnit *actor, const Position &centre, float radius) const
{
	for (const BattleUnit *ally : *_save->getUnits())
	{
		if (ally == actor || ally->getFaction() != FACTION_PLAYER || ally->isOut()) continue;
		const Position pos = ally->getPosition();
		if (pos.z != centre.z || pos.x < 0 || pos.y < 0) continue;
		const int edge = ally->getArmor()->getSize() - 1;
		const int dx = centre.x - std::clamp<int>(centre.x, pos.x, pos.x + edge);
		const int dy = centre.y - std::clamp<int>(centre.y, pos.y, pos.y + edge);
		if ((dx*dx + dy*dy) * Position::TileXY * Position::TileXY <= radius * radius) return true;
	}
	return false;
}

/**
 * Setting "Blast radius" (see blastRingOf): does a throw or a shot with a weapon in a mode set off a blast, and the attack it
 * goes off with, as the game will set it off: a thrown grenade (a proximity grenade too; anything else thrown lands and lies
 * there) by its own trigger, its thrower's (ExplosionBState, from BattlescapeGame's timed grenades and proximity grenades); a
 * shot by the round its weapon fires in that mode (or the weapon itself, as a laser fires). It does where the damage's type
 * has a blast (RuleItem::getExplosionRadius: its radius is 0 for a type that hits one unit only, see RuleDamageType::isDirect).
 * @param unit The soldier throwing or shooting.
 * @param weapon What they throw or shoot with.
 * @param mode How (BA_THROW, or a shot's mode).
 * @param attack Set to the attack the blast goes off with.
 * @return True if a blast goes off.
 */
bool FirstPersonMode::blastAttack(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, BattleActionAttack &attack) const
{
	if (!unit || !weapon)
	{
		return false;
	}
	if (mode == BA_THROW)
	{
		const RuleItem *rules = weapon->getRules();
		if (!rules->isGrenadeOrProxy())
		{
			return false;
		}
		const bool proximity = rules->getBattleType() == BT_PROXIMITYGRENADE;
		attack = BattleActionAttack::GetBeforeShoot(proximity ? BA_TRIGGER_PROXY_GRENADE : BA_TRIGGER_TIMED_GRENADE, proximity ? nullptr : unit, weapon);
	}
	else
	{
		attack = BattleActionAttack::GetBeforeShoot(mode, unit, weapon);
	}
	return attack.damage_item && attack.damage_item->getRules()->getExplosionRadius(attack) != 0;
}

/**
 * Setting "Blast radius" (a player, GitHub issue #293: NuCom's ring of a blast's reach; the owner: a ring at the reach, in
 * the damage's colour): where the blast a throw or a shot along a path sets off goes off, and how far it reaches in the
 * open, as the game will work them out without the accuracy roll:
 * - where: an item thrown comes down two voxels back from its path's end (ProjectileFlyBState, Projectile::ItemDropVoxelOffset)
 *   and falls to the floor under it (TileEngine::applyGravity), where it goes off; a round goes off two voxels back from where
 *   it meets something, or where it meets a unit; the blast spreads from that tile's middle (TileEngine::explode);
 * - how far: as ExplosionBState gives it its power (the round's, or the weapon's when it ignores the round's, less what the
 *   range takes off) and TileEngine::explode spreads it: a tile further out each step while any power is left (a tile's worth
 *   of the type's RadiusReduction less a step; fire first halved), out to its radius (RuleItem::getExplosionRadius). In the
 *   open: what walls and floors take off on the way isn't counted. The ring lies round the last tiles it reaches.
 * @param unit The soldier throwing or shooting.
 * @param weapon What they throw or shoot with.
 * @param mode How (BA_THROW, or a shot's mode).
 * @param path The throw's or the round's path, as the game works it out (see updateTrajectory).
 * @param tile Set to the tile the blast spreads from.
 * @param radius Set to how far it reaches, in voxels from that tile's middle.
 * @param damage Set to its damage's kind (ItemDamageType), for the ring's colour.
 * @return True if a blast goes off there (false: none, or no power left to reach anything).
 */
bool FirstPersonMode::blastRingOf(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const std::vector<Position> &path, Position &tile, float &radius, int &damage) const
{
	BattleActionAttack attack;
	if (path.empty() || !blastAttack(unit, weapon, mode, attack))
	{
		return false;
	}
	// Where: a unit met is where a round goes off; otherwise two voxels back (see above).
	const size_t steps = path.size();
	const bool metUnit = mode != BA_THROW && _save->getTileEngine()->voxelCheck(path.back(), unit) == V_UNIT;
	tile = (metUnit ? path.back() : path[steps >= 3 ? steps - 3 : 0]).toTile();
	tile = Position(std::clamp<int>(tile.x, 0, _save->getMapSizeX() - 1), std::clamp<int>(tile.y, 0, _save->getMapSizeY() - 1),
		std::clamp<int>(tile.z, 0, _save->getMapSizeZ() - 1));
	if (mode == BA_THROW)
	{
		for (const Tile *at = _save->getTile(tile); at && tile.z > 0 && at->hasNoFloor(_save); at = _save->getTile(tile))
		{
			--tile.z;
		}
	}
	// Its power, as ExplosionBState gives it (in its own arithmetic: whole numbers): the range a round flew takes off some.
	float range = 0.0f;
	if (mode != BA_THROW)
	{
		for (size_t step = 1; step < steps; ++step)
		{
			const Position move = path[step] - path[step - 1];
			range += std::sqrt((float)(move.x * move.x + move.y * move.y + move.z * move.z));
		}
	}
	const RuleItem *damageRules = attack.damage_item->getRules();
	const RuleItem *powerRules = attack.weapon_item && attack.weapon_item->getRules()->getIgnoreAmmoPower() ? attack.weapon_item->getRules() : damageRules;
	int power = 0;
	power += powerRules->getPowerBonus(attack);
	power -= powerRules->getPowerRangeReduction(range);
	// How far it spreads, as TileEngine::explode spreads it along a line on the level (in its own arithmetic too).
	const RuleDamageType *type = damageRules->getDamageType();
	const int maxRadius = damageRules->getExplosionRadius(attack);
	int powerLeft = type->FireBlastCalc ? power / 2 : power, reach = -1;
	for (int step = 0; powerLeft > 0 && step <= maxRadius; ++step)
	{
		reach = step;
		powerLeft -= type->RadiusReduction;
	}
	if (reach < 0)
	{
		return false;
	}
	radius = (reach + 0.5f) * Position::TileXY;
	damage = type->ResistType;
	return true;
}

/**
 * Setting "Blast radius" in 3DIso (the owner: "in 3D and 3DIso"): while the game aims a throw or a shot on the map (its
 * cursor aiming or throwing), the ring round where it goes off, for the aim the shot will take, as the laser sight's (see
 * updateIsoTrajectory): a throw's or an arcing shot's curve at the cursor's tile (gameArcFound), a straight shot's line to
 * the point under the cursor where it goes for that (see isoAimsExact), else the game's own aim at the tile (gameAimFound:
 * none where the game finds no line of fire). Worked out again only when what it depends on changes.
 */
void FirstPersonMode::updateIsoBlastRing()
{
	if (!_isoView)
	{
		return;
	}
	const BattleAction *action = _state->_battleGame->getCurrentAction();
	const CursorType cursor = _state->_map->getCursorType();
	BattleActionAttack attack;
	const bool aiming = Options::fpsBlastRadius && !isActive() && iso3DOn() && _isoView->getVisible() && _save->getSide() == FACTION_PLAYER
		&& action->targeting && action->actor && action->weapon && (cursor == CT_AIM || cursor == CT_THROW)
		&& (action->type == BA_THROW || isShot(action->type)) && !_state->getMouseOverIcons()
		&& blastAttack(action->actor, action->weapon, action->type, attack);
	if (!aiming)
	{
		if (!_isoBlastKey.empty())
		{
			_isoBlastKey.clear();
			_isoView->clearBlastRing();
		}
		return;
	}
	Position target;
	_state->_map->getSelectorPosition(&target);
	const Tile *targetTile = _save->getTile(target);
	const BattleUnit *targetUnit = targetTile ? targetTile->getUnit() : nullptr;
	const bool arc = action->type == BA_THROW || action->weapon->getArcingShot(action->type);
	Position exact(-1, -1, -1);
	if (!arc && isoAimsExact() && !isoExactPoint(action->actor, exact)) exact = Position(-1, -1, -1);
	const Position from = action->actor->getPosition();
	const std::vector<int> key = { target.x, target.y, target.z, from.x, from.y, from.z, action->actor->getDirection(), action->actor->isKneeled() ? 1 : 0,
		action->weapon->getId(), (int)action->type, targetUnit ? targetUnit->getId() : -1, targetUnit && targetUnit->getVisible() ? 1 : 0,
		exact.x, exact.y, exact.z };
	if (key == _isoBlastKey)
	{
		return;
	}
	_isoBlastKey = key;
	BattleAction preview;
	preview.actor = action->actor;
	preview.weapon = action->weapon;
	preview.type = action->type;
	preview.target = target;
	preview.relativeOrigin = BattleActionOrigin::CENTRE;
	std::vector<Position> path;
	if (targetTile && arc)
	{
		gameArcFound(preview, target, &path);
	}
	else if (targetTile)
	{
		Position origin, voxel;
		if (exact.x >= 0 && isoExactFlies(preview, exact, origin))
		{
			_save->getTileEngine()->calculateLineVoxel(origin, exact, true, &path, action->actor);
		}
		else
		{
			preview.target = target;
			if (gameAimFound(preview, target, origin, voxel)) _save->getTileEngine()->calculateLineVoxel(origin, voxel, true, &path, action->actor);
		}
	}
	Position blastTile;
	float blastRadius = 0.0f;
	int blastDamage = 0;
	if (blastRingOf(action->actor, action->weapon, action->type, path, blastTile, blastRadius, blastDamage))
	{
		_isoView->setBlastRing(blastTile, blastRadius, blastDamage);
	}
	else
	{
		_isoView->clearBlastRing();
	}
}

/**
 * Settings "3DIso laser sight" and "3DIso arc preview" (a player, GitHub issue #306: "Line drawn to shoot point at all times, not
 * just when confirming fire. Arc previews, which do the same"; the owner: "yes a laser sight but a setting for 3DIso on/off",
 * "Laser should be when targeting"): while the game aims a shot or a throw on the map (its cursor aiming or throwing), the path
 * it would take, drawn as in 3D (FirstPersonView::drawTrajectory; on the map's own slant over its overlays): a throw's or an
 * arcing shot's curve (arc preview), a straight shot's line (laser sight):
 * to the point under the cursor with "3DIso aim" Exact or Shift held (see isoAimsExact) where the game lets the line fly there (see
 * isoExactPoint), else the game's own aim at the tile, dimmed where it finds no line of fire: the aim the shot will take. Worked
 * out again only when what it depends on changes.
 */
void FirstPersonMode::updateIsoTrajectory()
{
	if (!_isoView)
	{
		return;
	}
	const BattleAction *action = _state->_battleGame->getCurrentAction();
	const CursorType cursor = _state->_map->getCursorType();
	const bool aiming = (Options::fpsIsoLaser || Options::fpsIsoArcs) && !isActive() && iso3DOn() && _isoView->getVisible() && _save->getSide() == FACTION_PLAYER
		&& action->targeting && action->actor && action->weapon && (cursor == CT_AIM || cursor == CT_THROW)
		&& (action->type == BA_THROW || isShot(action->type)) && !_state->getMouseOverIcons();
	if (!aiming)
	{
		if (!_isoTrajectoryKey.empty())
		{
			_isoTrajectoryKey.clear();
			_isoView->setTrajectory({});
		}
		return;
	}
	Position target;
	_state->_map->getSelectorPosition(&target);
	const Tile *targetTile = _save->getTile(target);
	const BattleUnit *targetUnit = targetTile ? targetTile->getUnit() : nullptr;
	const bool arc = action->type == BA_THROW || action->weapon->getArcingShot(action->type);
	Position exact(-1, -1, -1);
	if (!arc && isoAimsExact() && !isoExactPoint(action->actor, exact)) exact = Position(-1, -1, -1);
	const Position from = action->actor->getPosition();
	const std::vector<int> key = { target.x, target.y, target.z, from.x, from.y, from.z, action->actor->getDirection(), action->actor->isKneeled() ? 1 : 0,
		action->weapon->getId(), (int)action->type, targetUnit ? targetUnit->getId() : -1, targetUnit && targetUnit->getVisible() ? 1 : 0,
		exact.x, exact.y, exact.z, Options::fpsIsoLaser ? 1 : 0, Options::fpsIsoArcs ? 1 : 0 }; // (Shift pressed or let go: the exact point found or not)
	if (key == _isoTrajectoryKey)
	{
		return;
	}
	_isoTrajectoryKey = key;
	std::vector<Position> path;
	FirstPersonView::TrajectoryLook look = arc ? FirstPersonView::TRAJECTORY_ARC : FirstPersonView::TRAJECTORY_STRAIGHT;
	if (targetTile && (arc ? Options::fpsIsoArcs : Options::fpsIsoLaser))
	{
		BattleAction preview;
		preview.actor = action->actor;
		preview.weapon = action->weapon;
		preview.type = action->type;
		preview.target = target;
		preview.relativeOrigin = BattleActionOrigin::CENTRE;
		Position origin, voxel;
		if (arc)
		{
			gameArcFound(preview, target, &path);
		}
		else if (exact.x >= 0 && isoExactFlies(preview, exact, origin))
		{
			_save->getTileEngine()->calculateLineVoxel(origin, exact, true, &path, action->actor);
		}
		else
		{
			preview.target = target;
			if (gameAimFound(preview, target, origin, voxel))
			{
				_save->getTileEngine()->calculateLineVoxel(origin, voxel, true, &path, action->actor);
			}
			else
			{
				// (no line of fire: the game won't shoot; the line to the tile's middle, dimmed, where it is stopped)
				origin = _save->getTileEngine()->getOriginVoxel(preview, action->actor->getTile());
				_save->getTileEngine()->calculateLineVoxel(origin, target.toVoxel() + TileEngine::voxelTileCenter, true, &path, action->actor);
				look = FirstPersonView::TRAJECTORY_REFUSED_LINE;
			}
		}
	}
	_isoView->setTrajectory(path, look);
}

/** Shift requests exact aim for a single shot. Ctrl+Shift remains the spray modifier. */
bool FirstPersonMode::isoAimsExact() const
{
	return Options::fpsIsoAim == 1 || (_game->isShiftPressed(true) && !_game->isCtrlPressed(true));
}

/**
 * Is this the map's straight shot at 3DIso's picture, the one "3DIso aim" is for (see isoExactAim)? Its picture
 * showing, not the 3D view; a throw or an arcing shot goes as the game aims it at the tile.
 * @param action The shot.
 */
bool FirstPersonMode::isoMapShot(const BattleAction &action) const
{
	return !isActive() && iso3DOn() && _isoView && _isoView->getVisible() && action.actor && action.weapon && isShot(action.type)
		&& !action.weapon->getArcingShot(action.type);
}

/**
 * Exact aim in 3DIso (a player, GitHub issue #306: "Aim at exact point applying to 3diso as well? But targetting voxels of
 * that floor, with verticality normalized on center mass of unit"; when, see isoAimsExact): what a shot would hit along the
 * picture's ray through the cursor, under the levels it cuts away (see FirstPersonView::isoAimRay), by the game's own line
 * of fire as in 3D (see aimAlong); on a unit, at the height of its middle, wherever on it the cursor is.
 * @param actor The soldier aiming (left out of the line).
 * @param voxel Set to the point.
 * @return False where the ray meets nothing (the game's own aim at the tile then).
 */
bool FirstPersonMode::isoExactPoint(BattleUnit *actor, Position &voxel) const
{
	double origin[3], direction[3];
	int voxelType = V_EMPTY;
	if (!_isoView || !_isoView->isoAimRay(origin, direction) || !aimAlong(origin, direction, actor, voxel, &voxelType, _isoView))
	{
		return false;
	}
	if (voxelType == V_UNIT)
	{
		const Tile *tile = _save->getTile(voxel.toTile());
		const BattleUnit *unit = tile ? tile->getOverlappingUnit(_save) : nullptr;
		if (unit && unit->getTile())
		{
			voxel.z = unit->getPosition().z * Position::TileZ - unit->getTile()->getTerrainLevel() + unit->getFloatHeight() + unit->getHeight() / 2;
		}
	}
	return true;
}

/**
 * Whether the game lets a straight shot fly to an exact point (see isoExactPoint, gameLetsLineFly): its target the point's tile.
 * @param shot The shot (its target set to the point's tile).
 * @param voxel The point.
 * @param origin Set to where the game's line starts.
 */
bool FirstPersonMode::isoExactFlies(BattleAction &shot, const Position &voxel, Position &origin)
{
	const Position tile = aimedTile(voxel);
	shot.target = tile;
	origin = _save->getTileEngine()->getOriginVoxel(shot, shot.actor->getTile());
	return gameLetsLineFly(shot, origin, voxel, tile);
}

/**
 * A shot fired from the map while 3DIso's picture shows (BattlescapeGame::primaryAction, before it flies): with "3DIso aim"
 * Exact, or Classic and Shift held (see isoAimsExact), a straight shot goes for the point under the cursor (see isoExactPoint)
 * where the game lets its line fly there, as the path drawn shows it (see updateIsoTrajectory); else the game's own aim at the
 * tile, as ever. GitHub issues #306, #308.
 * @param state The battlescape screen.
 * @param action The shot (its target and exact point set).
 */
void FirstPersonMode::isoExactAim(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->isoMapShot(action) || !mode->isoAimsExact())
	{
		return;
	}
	Position voxel, origin;
	BattleAction shot = action;
	if (mode->isoExactPoint(action.actor, voxel) && mode->isoExactFlies(shot, voxel, origin))
	{
		action.target = shot.target;
		action.targetVoxel = voxel;
	}
}

/**
 * Where a throw lands with setting "Throwing" Modern (the owner: "throwing classic tile / modern
 * continuous"): the point under the crosshair, on the target tile's floor, where the game's own
 * throw goes for the tile's middle. So the curve's end moves smoothly with the aim and doesn't
 * snap from tile to tile. The point is kept inside the target tile (the tile an arc goes for
 * isn't always the one the crosshair's point is in: a wall struck, see arcTargetTile). The
 * game tries it first and falls back on the tile's middle (Projectile::calculateThrow).
 * @param targetTile The tile the throw goes for.
 * @param aimedVoxel The point under the crosshair.
 * @return The point to throw at, in voxels.
 */
Position FirstPersonMode::throwPoint(const Position &targetTile, const Position &aimedVoxel) const
{
	const Tile *tile = _save->getTile(targetTile);
	return Position(std::clamp<int>(aimedVoxel.x, targetTile.x * 16, targetTile.x * 16 + 15), std::clamp<int>(aimedVoxel.y, targetTile.y * 16, targetTile.y * 16 + 15),
		targetTile.z * 24 + 1 - (tile ? tile->getTerrainLevel() : 0));
}

/**
 * The curve the game's own aim finds for a throw or an arcing shot at a tile, as the game works
 * it out (Projectile::calculateThrow) but without the accuracy roll: the points on the tile it
 * tries, in its order (an arcing shot aimed at an exact point, see launchShot, that point first;
 * then a unit's middle, low and high, with "Realistic hitboxes" a big unit's across the map, see
 * FirstPerson::arcAimAtPicture; an object, a wall, each at a few heights; the floor; a
 * throw always the floor), from the game's origin voxel (the hand), the first one it finds a
 * curve for that lands on the tile (TileEngine::validateThrow), and that curve followed to where
 * it comes down (calculateParabolaVoxel). At a wall seen from the side no curve lands on its
 * tile, and the game refuses the shot.
 * @param shot The action (actor, weapon, mode, the side it leaves from).
 * @param targetTile The tile aimed at.
 * @param path If given, set to the curve's voxels (left as it was when none is found).
 * @return True if the game finds a curve.
 */
bool FirstPersonMode::gameArcFound(BattleAction &shot, const Position &targetTile, std::vector<Position> *path)
{
	const Tile *tile = _save->getTile(targetTile);
	if (!tile)
	{
		return false;
	}
	const Position floorPoint = targetTile.toVoxel() + Position(8, 8, 1 - tile->getTerrainLevel());
	std::vector<Position> aimPoints;
	const BattleUnit *targetUnit = shot.type == BA_THROW ? nullptr : tile->getOverlappingUnit(_save);
	if (shot.targetVoxel.x >= 0)
	{
		aimPoints.push_back(shot.targetVoxel); // (an exact point aimed at: tried first; a throw's with "Throwing" Modern)
	}
	if (shot.type == BA_THROW)
	{
		aimPoints.push_back(floorPoint);
	}
	else if (targetUnit && targetUnit->getVisible())
	{
		Position unitBase = floorPoint + Position(0, 0, targetUnit->getFloatHeight());
		FirstPerson::arcAimAtPicture(_state, targetUnit, unitBase); // (as the game aims, see Projectile::calculateThrow)
		for (const int height : { targetUnit->getHeight() / 2 + 1, 2, targetUnit->getHeight() - 1 }) aimPoints.push_back(unitBase + Position(0, 0, height));
	}
	else if (tile->getMapData(O_OBJECT))
	{
		for (const int height : { 13, 8, 23, 2 }) aimPoints.push_back(targetTile.toVoxel() + Position(8, 8, height));
	}
	else if (tile->getMapData(O_NORTHWALL))
	{
		for (const int height : { 13, 8, 20, 3 }) aimPoints.push_back(targetTile.toVoxel() + Position(8, 0, height));
	}
	else if (tile->getMapData(O_WESTWALL))
	{
		for (const int height : { 13, 8, 20, 2 }) aimPoints.push_back(targetTile.toVoxel() + Position(0, 8, height));
	}
	else if (tile->getMapData(O_FLOOR))
	{
		aimPoints.push_back(floorPoint);
	}

	TileEngine *tileEngine = _save->getTileEngine();
	const Position origin = tileEngine->getOriginVoxel(shot, nullptr);
	for (const Position &aimPoint : aimPoints)
	{
		double curvature = 0.0;
		if (tileEngine->validateThrow(shot, origin, aimPoint, _save->getDepth(), &curvature))
		{
			if (path) tileEngine->calculateParabolaVoxel(origin, aimPoint, true, path, shot.actor, curvature, Position(0, 0, 0));
			return true;
		}
	}
	return false;
}

/**
 * The curve of an arcing shot forced at a tile, as the game works it out with Ctrl held (force
 * fire, Projectile::calculateThrow): aimed at the exact point aimed at (see launchShot), or else
 * at one point of the tile, half a level up (the game takes the tile's corner voxel), a curve
 * accepted even where it meets something before it lands (TileEngine::validateThrow, forced),
 * followed to where it ends.
 * @param shot The action (actor, weapon, mode, the side it leaves from).
 * @param targetTile The tile aimed at.
 * @param path If given, set to the curve's voxels (left as it was when there's none).
 * @return True if there is a curve.
 */
bool FirstPersonMode::forcedArcFound(BattleAction &shot, const Position &targetTile, std::vector<Position> *path)
{
	TileEngine *tileEngine = _save->getTileEngine();
	const Position origin = tileEngine->getOriginVoxel(shot, nullptr);
	const Position aimPoint = shot.targetVoxel.x >= 0 ? shot.targetVoxel : targetTile.toVoxel() + Position(0, 0, 12);
	double curvature = 0.0;
	int meets = V_OUTOFBOUNDS;
	if (!tileEngine->validateThrow(shot, origin, aimPoint, _save->getDepth(), &curvature, &meets, true))
	{
		return false;
	}
	if (path) tileEngine->calculateParabolaVoxel(origin, aimPoint, true, path, shot.actor, curvature, Position(0, 0, 0));
	return true;
}

/**
 * Where an arcing shot or a throw at the open sky goes (a player, GitHub issues #72 and #91:
 * aimed above the horizon, it went for a corner of a tile of air and, forced, burst in the open
 * air where its arc left the map): through a point on the crosshair's ray, the farthest from the
 * point of air aimAt found (see skyReach) back towards the eye, SkyArcStep voxels at a time,
 * whose arc forced through it (the game's curve for the action, see TileEngine::validateThrow)
 * stays in the map and comes down on something; on to there. (A throw goes at the tile it comes
 * down on, by the game's own throw, which must reach it.)
 * @param shot The action (actor, weapon, type).
 * @param skyPoint The point of air on the crosshair's ray (see aimAt).
 * @param point Set to the point to arc through.
 * @param landing Set to where the arc comes down (the voxel an item would land at).
 * @param path If given, set to the arc's voxels.
 * @return True if there is one (false: every arc leaves the map).
 */
bool FirstPersonMode::skyArcPoint(const BattleAction &shot, const Position &skyPoint, Position &point, Position &landing, std::vector<Position> *path)
{
	TileEngine *tileEngine = _save->getTileEngine();
	BattleAction probe = shot;
	const Position origin = tileEngine->getOriginVoxel(probe, nullptr);
	const double towards[3] = { skyPoint.x - _eyeX, skyPoint.y - _eyeY, skyPoint.z - _eyeZ };
	const double reach = std::sqrt(towards[0] * towards[0] + towards[1] * towards[1] + towards[2] * towards[2]);
	std::vector<Position> arc;
	for (double along = reach; along >= SkyArcStep; along -= SkyArcStep)
	{
		const Position candidate((int)std::lround(_eyeX + towards[0] * along / reach), (int)std::lround(_eyeY + towards[1] * along / reach),
			(int)std::lround(_eyeZ + towards[2] * along / reach));
		probe.target = aimedTile(candidate);
		probe.targetVoxel = candidate;
		if (!_save->getTile(probe.target) || candidate.toTile() != probe.target)
		{
			continue;
		}
		double curvature = 0.0;
		int meets = V_OUTOFBOUNDS;
		if (!tileEngine->validateThrow(probe, origin, candidate, _save->getDepth(), &curvature, &meets, true) || meets == V_OUTOFBOUNDS || meets == V_EMPTY)
		{
			continue;
		}
		arc.clear();
		tileEngine->calculateParabolaVoxel(origin, candidate, true, &arc, shot.actor, curvature, Position(0, 0, 0));
		if (arc.empty())
		{
			continue;
		}
		const Position comesDown = Projectile::getPositionFromEnd(arc, Projectile::ItemDropVoxelOffset);
		if (shot.type == BA_THROW)
		{
			// A throw goes at the tile it comes down on, by the game's own throw: that must reach it
			// (the soldier's strength) and find a curve onto it, or the game refuses it.
			BattleAction throwAt = shot;
			throwAt.target = comesDown.toTile();
			const Tile *landingTile = _save->getTile(throwAt.target);
			double throwCurve = 0.0;
			if (!landingTile || !tileEngine->validateThrow(throwAt, origin, throwAt.target.toVoxel() + Position(8, 8, 1 - landingTile->getTerrainLevel()),
				_save->getDepth(), &throwCurve, nullptr, false))
			{
				continue;
			}
		}
		point = candidate;
		landing = comesDown;
		if (path) *path = arc;
		return true;
	}
	return false;
}

/**
 * Is this an arcing shot the game would refuse (its own aim finds no curve onto the tile, see
 * gameArcFound), which the setting "Force arcing shots" fires forced, as with Ctrl held (a
 * player's report: firing at the side of a building with a Panzerfaust, the game refused and
 * showed no path)? Where the game's own aim works, it's kept (its unit, object and wall points).
 * @param shot The action about to be fired.
 * @param targetTile The tile aimed at.
 * @return True if the shot should be forced.
 */
bool FirstPersonMode::forcesArc(BattleAction &shot, const Position &targetTile)
{
	if (!Options::fpsForceArcing || !isShot(shot.type) || !shot.weapon || !shot.weapon->getArcingShot(shot.type))
	{
		return false;
	}
	// Not a round that sets a unit down where it lands (X-Com Files' position markers: GitHub
	// issue #84): forced where the game finds no arc, it only met the wall in the way, and the unit
	// went to the nearest free tile, behind the soldier or through the wall; refused, as on the map.
	const BattleItem *round = shot.weapon->getAmmoForAction(shot.type);
	if (shot.weapon->getRules()->getSpawnUnit() || (round && round->getRules()->getSpawnUnit()))
	{
		return false;
	}
	BattleAction probe = shot;
	return !gameArcFound(probe, targetTile, nullptr);
}

/**
 * The tile a point under the crosshair aims at: the tile it's in, kept inside the map; or, when
 * it's on a unit's head poking up into the tile above (a unit on stairs or raised ground), the
 * unit's own tile, as the game's cursor takes it (Tile::getOverlappingUnit). Aimed at the tile
 * above, the game found no unit there and refused even a shot that hit that very unit (a
 * player's report: "no line of fire" with the shot plainly on the unit).
 * @param aimedVoxel The point the aim met.
 * @return The tile aimed at.
 */
Position FirstPersonMode::aimedTile(const Position &aimedVoxel) const
{
	Position tile = aimedVoxel.toTile();
	tile.x = std::clamp<int>(tile.x, 0, _save->getMapSizeX() - 1);
	tile.y = std::clamp<int>(tile.y, 0, _save->getMapSizeY() - 1);
	tile.z = std::clamp<int>(tile.z, 0, _save->getMapSizeZ() - 1);
	const Tile *aimed = _save->getTile(tile);
	if (aimed && !aimed->getUnit() && aimed->getOverlappingUnit(_save))
	{
		--tile.z;
	}
	return tile;
}

/**
 * The tile a throw or an arcing shot aims at (a player, GitHub issue #84: X-Com Files' position
 * markers, fired in an arc a tile off, unfolded behind the soldier): the tile the point under the
 * crosshair is in (see aimedTile), except a wall on the edge of the soldier's own tile (a west or
 * north wall belongs to the tile east or south of it, the soldier's when he stands against it):
 * the tile across it, as the map is clicked beyond the wall. Aimed at his own tile, the round
 * landed at his feet and what it set down went to the nearest free tile, behind him or through a
 * wall; across the wall, the game arcs over it or refuses as on the map.
 * @param aimedVoxel The point the aim met.
 * @param voxelType What it met (V_WESTWALL, V_NORTHWALL...; V_EMPTY for the sky).
 * @param unit The soldier aiming.
 * @return The tile aimed at.
 */
Position FirstPersonMode::arcTargetTile(const Position &aimedVoxel, int voxelType, const BattleUnit *unit) const
{
	Position tile = aimedTile(aimedVoxel);
	if (!unit || (voxelType != V_WESTWALL && voxelType != V_NORTHWALL))
	{
		return tile;
	}
	const Position own = unit->getPosition();
	const int size = unit->getArmor()->getSize();
	if (tile.z != own.z || tile.x < own.x || tile.x >= own.x + size || tile.y < own.y || tile.y >= own.y + size)
	{
		return tile;
	}
	if (voxelType == V_WESTWALL && tile.x > 0) --tile.x;
	if (voxelType == V_NORTHWALL && tile.y > 0) --tile.y;
	return tile;
}

namespace
{
/**
 * The game's own test of what a line of fire met first against the target (Projectile::
 * calculateTrajectory): the target tile, a wall on its near side, or the target's unit on another
 * of its tiles; a unit with no unit on the tile it was met in is one lower down (as the game says).
 * @param save The battle.
 * @param meets What the line met (V_FLOOR, V_UNIT...).
 * @param line The line's points, the first where it met it.
 * @param targetTile The tile aimed at.
 */
bool lineMetTarget(SavedBattleGame *save, int meets, const std::vector<Position> &line, const Position &targetTile)
{
	// The tile it meets first; a unit with no unit on that tile is one lower down (as the game says).
	Position hitTile = line.front().toTile();
	const Tile *hit = save->getTile(hitTile);
	if (meets == V_UNIT && hit && !hit->getUnit())
	{
		--hitTile.z;
		hit = save->getTile(hitTile);
	}
	if (hitTile == targetTile)
	{
		return true;
	}
	// Elsewhere: a wall on the near side of the target tile, or the target's unit on another
	// of its tiles (the game's own checks, as it makes them).
	if (meets == V_NORTHWALL) return hitTile.y - 1 == targetTile.y;
	if (meets == V_WESTWALL) return hitTile.x - 1 == targetTile.x;
	if (meets == V_UNIT)
	{
		const Tile *target = save->getTile(targetTile);
		return hit && target && hit->getUnit() == target->getUnit();
	}
	return false;
}
}

/**
 * Does the game let a straight shot fly along a line, as it checks the player's first round
 * (Projectile::calculateTrajectory)? The line must meet the target tile first: a unit on it (or
 * the same unit on another of its tiles), a wall on its side, anything in it; or meet nothing.
 * Whatever else it meets first, the game says "No line of fire".
 * @param shot The action (its actor is left out of the line).
 * @param origin Where the shot leaves from.
 * @param voxel The point it's aimed at.
 * @param targetTile The tile aimed at.
 * @return True if the game lets it fly.
 */
bool FirstPersonMode::gameLetsLineFly(BattleAction &shot, const Position &origin, const Position &voxel, const Position &targetTile)
{
	std::vector<Position> line;
	const int meets = _save->getTileEngine()->calculateLineVoxel(origin, voxel, false, &line, shot.actor);
	if (meets == V_EMPTY || line.empty())
	{
		return true;
	}
	return lineMetTarget(_save, meets, line, targetTile);
}

/**
 * Does a line from a muzzle point through a point near the crosshair's, carried on past it (three
 * tiles further), meet the shot's target first, as gameLetsLineFly counts it (the target tile, a
 * wall on its near side, or its unit)? Not meeting anything doesn't count here: the point is to
 * hit the target (see aimFor's search for a point near the crosshair's).
 * @param shot The action (its actor is left out of the line).
 * @param origin Where the shot leaves from.
 * @param point The point it would be aimed at.
 * @param targetTile The tile aimed at.
 * @param hit Set to where the line meets the target (when it does).
 * @return True if the line through it meets the target first.
 */
bool FirstPersonMode::lineThroughMeetsTarget(BattleAction &shot, const Position &origin, const Position &point, const Position &targetTile, Position &hit)
{
	const double dx = point.x - origin.x, dy = point.y - origin.y, dz = point.z - origin.z;
	const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (length < 1.0)
	{
		return false;
	}
	const double on = 48.0 / length; // three tiles past the point
	const Position beyond((int)std::lround(point.x + dx * on), (int)std::lround(point.y + dy * on), (int)std::lround(point.z + dz * on));
	std::vector<Position> line;
	const int meets = _save->getTileEngine()->calculateLineVoxel(origin, beyond, false, &line, shot.actor);
	if (meets == V_EMPTY || meets == V_OUTOFBOUNDS || line.empty() || !lineMetTarget(_save, meets, line, targetTile))
	{
		return false;
	}
	hit = line.front();
	return true;
}

/**
 * The game's own aim at a tile for a straight shot (ProjectileFlyBState::init, without the
 * accuracy roll), which a shot whose point under the crosshair has no line of fire falls back
 * on (see aimFor):
 * - at a unit the soldier sees: any part of it a line reaches (TileEngine::canTargetUnit), from
 *   the side the shot leaves from, then from the middle (a lean, see leanSide), then left and
 *   right of the middle with OXCE's "Off-centre shooting" (the game's own order); the side that
 *   works is kept in the action, as the game keeps it;
 * - at an object, a wall or a floor: a point on it a line reaches (canTargetTile), else its
 *   middle; at nothing, the tile's middle; and the game then lets the line fly or not
 *   (gameLetsLineFly).
 * @param shot The action (actor, weapon, mode, the side it leaves from).
 * @param targetTile The tile aimed at.
 * @param origin Set to where the shot leaves from.
 * @param voxel Set to the point aimed at.
 * @return True if the game finds a line of fire.
 */
bool FirstPersonMode::gameAimFound(BattleAction &shot, const Position &targetTile, Position &origin, Position &voxel)
{
	TileEngine *tileEngine = _save->getTileEngine();
	Tile *tile = _save->getTile(targetTile);
	Tile *from = _save->getTile(shot.actor->getPosition());
	if (!tile || !from)
	{
		return false;
	}
	const BattleUnit *targetUnit = tile->getUnit();
	if (targetUnit && targetUnit != shot.actor && targetUnit->getVisible())
	{
		std::vector<BattleActionOrigin> sides = { shot.relativeOrigin };
		if (shot.relativeOrigin != BattleActionOrigin::CENTRE) sides.push_back(BattleActionOrigin::CENTRE);
		if (Options::oxceEnableOffCentreShooting)
		{
			sides.push_back(BattleActionOrigin::LEFT);
			sides.push_back(BattleActionOrigin::RIGHT);
		}
		for (const BattleActionOrigin side : sides)
		{
			shot.relativeOrigin = side;
			origin = tileEngine->getOriginVoxel(shot, from);
			if (tileEngine->canTargetUnit(&origin, tile, &voxel, shot.actor, false))
			{
				return true;
			}
		}
		shot.relativeOrigin = BattleActionOrigin::CENTRE;
		return false;
	}
	origin = tileEngine->getOriginVoxel(shot, from);
	const Position corner = targetTile.toVoxel();
	if (tile->getMapData(O_OBJECT))
	{
		if (!tileEngine->canTargetTile(&origin, tile, O_OBJECT, &voxel, shot.actor, false)) voxel = corner + Position(8, 8, 10);
	}
	else if (tile->getMapData(O_NORTHWALL))
	{
		if (!tileEngine->canTargetTile(&origin, tile, O_NORTHWALL, &voxel, shot.actor, false)) voxel = corner + Position(8, 0, 9);
	}
	else if (tile->getMapData(O_WESTWALL))
	{
		if (!tileEngine->canTargetTile(&origin, tile, O_WESTWALL, &voxel, shot.actor, false)) voxel = corner + Position(0, 8, 9);
	}
	else if (tile->getMapData(O_FLOOR))
	{
		if (!tileEngine->canTargetTile(&origin, tile, O_FLOOR, &voxel, shot.actor, false)) voxel = corner + Position(8, 8, 2);
	}
	else
	{
		voxel = corner + TileEngine::voxelTileCenter;
	}
	return gameLetsLineFly(shot, origin, voxel, targetTile);
}

/**
 * How a straight shot with the game's own targeting (setting "Faithful targeting") goes, in
 * order (a player's report: "no line of fire" with the shot plainly on the unit; the owner's
 * choices):
 * - at the point under the crosshair (setting "Aim at exact point"; on the open sky, the point of
 *   air on its ray, see aimAt), if the game lets that line fly (gameLetsLineFly): from the side
 *   of the shot, then from the middle, then left and right of it with OXCE's "Off-centre
 *   shooting", the game's own muzzle points in the order its own aim tries them for a unit (a
 *   player's report: past the very corner of a craft's opening the shot went for the hull); the
 *   side that works is left in the action, for the game to fire from;
 * - else at the nearest point around it, within NearPointReach voxels, that a line through
 *   reaches the same target (upwards first: over a ledge, off a bumpy floor), where it meets it
 *   seen from the eye no further off the crosshair than NearPointReach and a half at the
 *   crosshair's point (along a floor it lands a little behind, on the same line of sight; a line
 *   slipping past a corner to the far side of the target tile doesn't count), from the same
 *   muzzle points (a player's report, with screenshots: shots "very visually off", lasers along
 *   flat ground jutting off to a side; the game's own aim below went for another part of the
 *   unit, or the tile's middle);
 * - else as the game's own aim goes: any part of the unit a line reaches, from the side of the
 *   shot, the middle, and left and right with OXCE's "Off-centre shooting" (gameAimFound);
 * - else, with "Force blocked shots", forced along the line to the crosshair, hitting whatever
 *   is in the way, as with Ctrl held;
 * - else the game refuses it ("No line of fire").
 * @param shot The action (actor, weapon, mode, the side it leaves from; left as it was, but for
 *   an exact shot the side its line flies from).
 * @param targetTile The tile aimed at.
 * @param aimedVoxel The point under the crosshair.
 * @param origin Set to where the shot leaves from (for its path).
 * @param voxel Set to the point it goes for (for its path).
 * @return How the shot goes.
 */
FirstPersonMode::ShotAim FirstPersonMode::aimFor(BattleAction &shot, const Position &targetTile, const Position &aimedVoxel, Position &origin, Position &voxel)
{
	TileEngine *tileEngine = _save->getTileEngine();
	Tile *from = _save->getTile(shot.actor->getPosition());
	const BattleActionOrigin side = shot.relativeOrigin;
	origin = tileEngine->getOriginVoxel(shot, from);
	voxel = aimedVoxel;
	if (Options::fpsAimExact)
	{
		// The exact point from each muzzle point the game may fire from, in its order.
		std::vector<BattleActionOrigin> sides = { side };
		if (side != BattleActionOrigin::CENTRE) sides.push_back(BattleActionOrigin::CENTRE);
		if (Options::oxceEnableOffCentreShooting)
		{
			for (const BattleActionOrigin offCentre : { BattleActionOrigin::LEFT, BattleActionOrigin::RIGHT })
			{
				if (offCentre != side) sides.push_back(offCentre);
			}
		}
		for (const BattleActionOrigin tried : sides)
		{
			shot.relativeOrigin = tried;
			const Position triedOrigin = tileEngine->getOriginVoxel(shot, from);
			if (gameLetsLineFly(shot, triedOrigin, aimedVoxel, targetTile))
			{
				origin = triedOrigin;
				return AIM_EXACT;
			}
		}
		// No line to it: the nearest point around it a line through reaches the target, the
		// points in order of their distance (upwards first at the same distance), at most
		// NearPointMostTries lines in all (each point from each muzzle point counts one).
		static const std::vector<Position> nearOffsets = []
		{
			std::vector<Position> offsets;
			for (int z = -NearPointReach; z <= NearPointReach; ++z)
				for (int y = -NearPointReach; y <= NearPointReach; ++y)
					for (int x = -NearPointReach; x <= NearPointReach; ++x)
						if ((x || y || z) && x * x + y * y + z * z <= NearPointReach * NearPointReach) offsets.push_back(Position(x, y, z));
			std::stable_sort(offsets.begin(), offsets.end(), [](const Position &a, const Position &b)
			{
				const int distanceA = a.x * a.x + a.y * a.y + a.z * a.z, distanceB = b.x * b.x + b.y * b.y + b.z * b.z;
				return distanceA != distanceB ? distanceA < distanceB : a.z > b.z;
			});
			return offsets;
		}();
		const int mapX = _save->getMapSizeX() * 16, mapY = _save->getMapSizeY() * 16, mapZ = _save->getMapSizeZ() * 24;
		// How far off the crosshair (seen from the eye) the round may land: the angle of
		// NearPointReach and a half at the crosshair's point, as a cosine.
		double eye[3];
		_view->getEye(eye);
		const double toAimed[3] = { aimedVoxel.x - eye[0], aimedVoxel.y - eye[1], aimedVoxel.z - eye[2] };
		const double aimedDistance = std::max(1.0, std::sqrt(toAimed[0] * toAimed[0] + toAimed[1] * toAimed[1] + toAimed[2] * toAimed[2]));
		const double leastCosine = std::cos(std::atan(NearPointReach * 1.5 / aimedDistance));
		auto onTheCrosshair = [&](const Position &hit)
		{
			const double toHit[3] = { hit.x - eye[0], hit.y - eye[1], hit.z - eye[2] };
			const double hitDistance = std::sqrt(toHit[0] * toHit[0] + toHit[1] * toHit[1] + toHit[2] * toHit[2]);
			return hitDistance > 0.0 && (toHit[0] * toAimed[0] + toHit[1] * toAimed[1] + toHit[2] * toAimed[2]) / (hitDistance * aimedDistance) >= leastCosine;
		};
		int lines = 0;
		for (const Position &offset : nearOffsets)
		{
			const Position near = aimedVoxel + offset;
			if (near.x < 0 || near.y < 0 || near.z < 0 || near.x >= mapX || near.y >= mapY || near.z >= mapZ)
			{
				continue;
			}
			for (const BattleActionOrigin tried : sides)
			{
				if (++lines > NearPointMostTries) break;
				shot.relativeOrigin = tried;
				const Position triedOrigin = tileEngine->getOriginVoxel(shot, from);
				Position hit;
				if (gameLetsLineFly(shot, triedOrigin, near, targetTile) && lineThroughMeetsTarget(shot, triedOrigin, near, targetTile, hit) && onTheCrosshair(hit))
				{
					origin = triedOrigin;
					voxel = near;
					return AIM_EXACT;
				}
			}
			if (lines > NearPointMostTries) break;
		}
		shot.relativeOrigin = side;
	}
	Position gameOrigin, gameVoxel;
	const bool gameFound = gameAimFound(shot, targetTile, gameOrigin, gameVoxel);
	shot.relativeOrigin = side;
	if (gameFound)
	{
		origin = gameOrigin;
		voxel = gameVoxel;
		return AIM_GAME;
	}
	return Options::fpsForceBlocked ? AIM_FORCED : AIM_REFUSED;
}

/**
 * Uses the fire mode on whatever is under a pixel of the view (the crosshair with mouse look,
 * the cursor otherwise). Everything goes through the game's own actions, exactly as a click
 * on the isometric map would: the game charges the time units, rolls the accuracy (in FPS
 * style the spread takes the roll's place, see below), flies the shot along its line of fire
 * and triggers reaction fire.
 * - Shots and throws target the tile under the pixel (or its exact voxel, see below).
 * - A guided launcher and psi on a creature out of sight are aimed on the isometric map.
 * - Melee strikes the unit beside the soldier under the pixel (turning to it first), the wall,
 *   door or object under it within reach, or with nothing of these under it whatever is in
 *   front of the soldier.
 * - Medi-kits and scanners are used at once; priming opens the game's timer box straight away
 *   (the fire mode already says what the item's action menu would ask again); a psi amp's or a
 *   mind probe's use targets as psi does.
 * @param pixelX Pixel column in the 3D view.
 * @param pixelY Pixel row in the 3D view.
 */
void FirstPersonMode::fire(int pixelX, int pixelY)
{
	// Only a soldier of ours who may act now.
	BattleUnit *unit = _save->getSelectedUnit();
	if (!unit || !canAct() || !_state->playableUnitSelected() || _turnShot.weapon)
	{
		return; // (nor while the other gun's shot waits to fire in turn, see fireTurnShot)
	}
	updateFireMode(unit);
	BattleItem *weapon = activeWeapon(unit);
	BattlescapeGame *battleGame = _state->_battleGame;
	BattleAction *action = battleGame->getCurrentAction();
	BattleActionType mode = _fireMode;

	// A spray burst being marked (the game's "spray" auto shot, a player: "Ctrl shift for spray
	// waypoints ... needs first person equivalent"): begun with Ctrl+Shift and a click (launchShot
	// hands that to the game, which starts marking), each click marks the next point, the tile
	// under the crosshair, the game's own way: the one that reaches the weapon's number of points
	// (or one with Ctrl and Shift held) fires the burst along them. The right button takes the
	// last point back (the game's cancel). See updateSprayMarks.
	if (action->sprayTargeting && action->actor == unit)
	{
		Position aimed;
		aimAt(pixelX, pixelY, unit, aimed);
		Position tile = aimed.toTile();
		tile.x = std::clamp<int>(tile.x, 0, _save->getMapSizeX() - 1);
		tile.y = std::clamp<int>(tile.y, 0, _save->getMapSizeY() - 1);
		tile.z = std::clamp<int>(tile.z, 0, _save->getMapSizeZ() - 1);
		// (VR mode: only within the soldier's arc; nothing turns him for it, see vrInArc)
		if (vrOn() && !vrInArc(unit, tile))
		{
			vrWarnArc();
			_triggerHeld = false;
			return;
		}
		// (Free turning, no "Turning costs TU": the soldier faces the first point for free, so the
		// game's turn to it before the burst costs nothing, as for any shot, see launchShot.)
		if (!Options::fpsTurnCost && !action->waypoints.empty() && unit->directionTo(action->waypoints.front()) != unit->getDirection())
		{
			unit->setDirection(unit->directionTo(action->waypoints.front()));
			_save->getTileEngine()->calculateFOV(unit);
			_save->getTileEngine()->calculateFOV(unit->getPosition(), 1, false); // others' view of this unit, like UnitTurnBState
		}
		// (Akimbo: the other hand's gun sprays along, as in any burst. The click that began the marking set the pair on
		// the game's action and took it off again with the rest it had added (see launchShot); the click that fires
		// the burst came without it, and the chosen gun sprayed alone: a player, GitHub issue #205, "fires often 6 or
		// 7 shots instead of the intended 12".)
		BattleActionType otherMode = BA_NONE;
		BattleItem *otherWeapon = action->weapon ? dualPartner(unit, action->weapon, BA_AUTOSHOT, otherMode) : nullptr;
		action->dualWield = otherWeapon != nullptr;
		action->dualVolley = otherWeapon != nullptr && Options::fpsAkimboVolley;
		action->dualWeapon = otherWeapon;
		action->dualType = otherWeapon ? otherMode : BA_NONE;
		battleGame->primaryAction(tile);
		action->dualWield = false;
		action->dualVolley = false;
		action->dualWeapon = nullptr;
		action->dualType = BA_NONE;
		_triggerHeld = false;
		return;
	}

	// An action picked from an item's menu that wants a target (the mind probe, psi picked from
	// the menu...): this click is its target, with that item and action. Not a shot, though:
	// after a shot the game keeps aiming that same shot (so the player can fire again), and a
	// shot picked on the classic HUD has just been taken over as the fire mode (updateFireMode),
	// so a shot fires as the fire mode does, the other hand's gun joining in with dual wield.
	const bool menuTargeting = action->targeting && action->actor == unit && action->weapon && !isShot(action->type);
	if (menuTargeting)
	{
		// (An item the soldier no longer carries, thrown or dropped since: that aim is over.)
		if (action->weapon->getOwner() != unit)
		{
			action->targeting = false;
			action->type = BA_NONE;
			return;
		}
		weapon = action->weapon;
		mode = action->type;
	}
	if (!weapon || mode == BA_NONE)
	{
		return;
	}

	// The game's own checks before any use but a throw, as its action menu makes them: an alien
	// artifact the base hasn't researched yet, or a weapon this soldier can't use here (under
	// water, a mod's limits). Refused, a held trigger counts as let go.
	if (mode != BA_THROW)
	{
		std::string refusal = "STR_UNKNOWN"; // (the game's fall-back when it gives no reason)
		if (unit->getOriginalFaction() == FACTION_PLAYER && !_game->getSavedGame()->isResearched(weapon->getRules()->getRequirements()))
		{
			refusal = "STR_UNABLE_TO_USE_ALIEN_ARTIFACT_UNTIL_RESEARCHED";
		}
		else if (_save->canUseWeapon(weapon, unit, false, mode, &refusal))
		{
			refusal.clear();
		}
		if (!refusal.empty())
		{
			_state->warning(refusal);
			_triggerHeld = false;
			return;
		}
	}

	// A guided missile's waypoints are placed on the isometric map, by the game's own clicks.
	if (mode == BA_LAUNCH)
	{
		startMapAim(unit, weapon, BA_LAUNCH, "STR_FPS_LAUNCH_HINT");
		return;
	}

	// Psi and the mind probe reach creatures out of sight: with no creature under the pixel,
	// the player picks one on the isometric map instead. (A psi amp's or a mind probe's use,
	// picked as the fire mode or from the item's menu, the same way.)
	const BattleType itemType = weapon->getRules()->getBattleType();
	const bool psiUse = mode == BA_USE && (itemType == BT_MINDPROBE || itemType == BT_PSIAMP);
	if (mode == BA_PANIC || mode == BA_MINDCONTROL || psiUse)
	{
		Position pointedVoxel;
		aimAt(pixelX, pixelY, unit, pointedVoxel);
		if (!creatureAt(pointedVoxel, unit))
		{
			startMapAim(unit, weapon, mode, "STR_FPS_PSI_HINT");
			return;
		}
	}

	// Doom mode's real-time grenades (always with Doom mode; a first step towards a real-time mode). PRIME
	// opens the fuse box (1 to DoomFuseMaxSeconds seconds), as the isometric map's priming opens
	// its timer; the seconds picked are kept (setting "Doom grenade fuse") for every grenade after.
	// - Prime on throw (setting "Doom prime on throw", the default): that's all; the grenade is
	//   armed as it's thrown (below) and goes off that many seconds after it leaves the hand.
	// - Otherwise the pick pulls the pin, with its click, and the fuse burns from then on, in the
	//   hand too ("cooking"): throw it, or don't.
	if (mode == BA_PRIME && doomModeOn() && !menuTargeting && timedGrenade(weapon))
	{
		_game->pushState(new DoomFuseState([this, unit, weapon](int seconds)
		{
			Options::fpsDoomGrenadeFuse = seconds;
			Options::save(); // (kept, so the options screen's Cancel doesn't quietly undo it)
			if (Options::fpsDoomPrimeOnThrow)
			{
				_state->warningRaw(_state->tr("STR_FPS_DOOM_FUSE_SET").arg(seconds));
			}
			else if (canAct())
			{
				pullDoomPin(unit, weapon, std::max<Uint32>(1, SDL_GetTicks()));
			}
		}));
		return;
	}

	// Unpriming has nothing to choose: the game's own action, at once (its time units, its
	// message and sound); a Doom fuse burning on the item stops with it.
	if (mode == BA_UNPRIME && !menuTargeting)
	{
		action->actor = unit;
		action->weapon = weapon;
		action->type = BA_UNPRIME;
		action->targeting = false;
		action->result.clear();
		action->updateTU();
		battleGame->handleNonTargetAction();
		if (weapon->getFuseTimer() == -1)
		{
			_doomFuses.erase(weapon->getId());
		}
		return;
	}

	// A medi-kit or a scanner: used at once, no menu (see useItemDirectly).
	if (mode == BA_USE && !menuTargeting && (itemType == BT_MEDIKIT || itemType == BT_SCANNER))
	{
		useItemDirectly(unit, weapon);
		return;
	}
	// Priming: what the game's action menu does once PRIME is picked, without the menu asking
	// again what the fire mode already says: the game's timer box for a grenade whose timer is
	// set (PrimeGrenadeState), else the item's own fuse at once. The game then primes it as
	// after its menu (its time units, message and sound; nothing if the box is cancelled).
	if (mode == BA_PRIME && !menuTargeting)
	{
		action->actor = unit;
		action->weapon = weapon;
		action->type = BA_PRIME;
		action->targeting = false;
		action->result.clear();
		action->value = -1;
		action->updateTU();
		if (weapon->getRules()->getFuseTimerType() == BFT_SET)
		{
			_state->popup(new PrimeTimerHost(action)); // (the box closes what's under it, see PrimeTimerHost)
		}
		else
		{
			action->value = weapon->getRules()->getFuseTimerDefault();
			battleGame->handleNonTargetAction();
		}
		return;
	}
	// Any other use without a target of its own: the item's action menu, as clicking it on the
	// HUD. (A psi amp's or a mind probe's use goes on below, as a targeted action.)
	if (mode == BA_USE && !menuTargeting && !psiUse)
	{
		_state->handleItemClick(weapon, false);
		return;
	}

	// Melee, by the crosshair first (a player's report: "Melee locked to compass facing"): a unit
	// standing under it beside the soldier, who turns to face it first (see meleeTarget; one
	// under it farther off is out of range); else the wall, door or object under it within
	// reach, diagonal or a level up or down too (see crosshairTerrainMelee; the map's own strikes
	// only the one straight ahead), turning to its tile, if the blow may strike terrain (the
	// mod's terrain melee, extendedTerrainMelee, or the setting "Melee hits walls and the
	// downed", see meleeStrikesTerrain), and nothing if it may not; with terrain melee and the
	// setting "Melee hits floors", the floor or ceiling under it too (see meleeFloor); a unit
	// straight above or below the game's line reaches (see meleeTarget); with the crosshair on none of
	// these (open floor, the sky, out of reach), as the game does it: who is in reach the way the
	// soldier faces, then (that setting) a body lying down: the one under the crosshair beside the
	// soldier, turning to it, or else in front or at the feet (see meleeDowned). The turn goes
	// by the rules or is free (turnBeforeUse), and the game does the attack as its own action,
	// which needs no target click.
	if (mode == BA_HIT)
	{
		TileEngine *tileEngine = _save->getTileEngine();
		Position meleeTile, struck;
		int part = V_EMPTY;
		action->actor = unit;
		action->weapon = weapon;
		action->terrainMeleeTilePart = 0;
		const MeleeAim aim = meleeTarget(unit);
		int turnTo = -1;
		if (!aim.refusal.empty())
		{
			_state->warning(aim.refusal);
			return;
		}
		if (aim.target)
		{
			action->target = aim.tile;
			turnTo = aim.direction;
		}
		else if (crosshairTerrainMelee(unit, struck, part, Options::fpsMeleeFloors && meleeStrikesTerrain(weapon)))
		{
			if (!meleeStrikesTerrain(weapon))
			{
				_state->warning("STR_THERE_IS_NO_ONE_THERE");
				return;
			}
			if (part == V_FLOOR)
			{
				meleeFloor(unit, weapon, action, struck);
				return;
			}
			action->target = struck.toTile();
			action->terrainMeleeTilePart = part;
			action->targetVoxel = struck; // (the hit lands there: MeleeAttackBState)
			turnTo = facingTo(unit, struck); // (towards the point struck, not the part's tile: see facingTo)
		}
		else if (tileEngine->validMeleeRange(unit->getPosition(), unit->getDirection(), unit, nullptr, &meleeTile))
		{
			action->target = meleeTile;
		}
		else if (Options::fpsMeleeTerrain && meleeDowned(unit, weapon, action))
		{
			return;
		}
		else
		{
			_state->warning("STR_THERE_IS_NO_ONE_THERE");
			return;
		}
		action->type = BA_HIT;
		action->targeting = false;
		action->result.clear();
		action->updateTU();
		const bool timeUnitsEnough = action->haveTU();
		if (timeUnitsEnough && !turnBeforeUse(unit, turnTo, action->Time))
		{
			action->type = BA_NONE;
			action->terrainMeleeTilePart = 0;
			action->targetVoxel = Position(-1, -1, -1);
			return;
		}
		if (timeUnitsEnough) noteWeaponInHitLog(unit, weapon, BA_HIT, false);
		battleGame->handleNonTargetAction();
		action->targetVoxel = Position(-1, -1, -1); // (taken by the game's melee, if it went ahead)

		// The weapon in hand swings only if the game went ahead. Refused for time units, the
		// game says so and nothing swings, and the melee isn't left waiting (as the game's
		// action menu clears it).
		if (!timeUnitsEnough)
		{
			action->type = BA_NONE;
		}
		else if (action->result.empty())
		{
			_swingStart = SDL_GetTicks();
			_swingJolted = false;
			if (Options::fpsHitSounds) _sounds->play(FirstPersonSounds::SWOOSH, 0, 0.8f); // (setting "Hit, kill and swing sounds")
		}
		return;
	}

	// Shots and throws from here on. An empty gun clicks.
	if (isShot(mode) && !weapon->getAmmoForAction(mode))
	{
		_sounds->play(FirstPersonSounds::DRY_FIRE); // the game refuses the shot itself
	}

	// The target tile: the one holding the voxel under the pixel (on the open sky the point of
	// air on the ray, inside the map, see aimAt).
	Position aimedVoxel;
	int aimedType = -1;
	const bool hitSomething = aimAt(pixelX, pixelY, unit, aimedVoxel, &aimedType);
	const bool arcing = mode == BA_THROW || (isShot(mode) && weapon && weapon->getArcingShot(mode));
	const Position targetTile = arcing ? arcTargetTile(aimedVoxel, aimedType, unit) : aimedTile(aimedVoxel);

	// VR mode: a shot or a throw needs its target in the soldier's front arc, what he sees by the game's rules; nothing
	// turns him for it (the owner: "no automatic turning for a shot"; the right stick turns him). Outside it the laser
	// and the crosshair are dimmed (see vrRenderEyes), and a click says why.
	if (vrOn() && !vrInArc(unit, targetTile))
	{
		vrWarnArc();
		_triggerHeld = false;
		return;
	}

	// Confirm fire (setting): the first click marks the target and shows its path (see
	// updateTrajectory); a click on the same tile with the same weapon and mode fires, a click on
	// another moves the mark. The held trigger's next bursts after a confirmed one go on firing.
	if (Options::fpsConfirmFire && (isShot(mode) || mode == BA_THROW) && !(_triggerHeld && _burstConfirmed))
	{
		const bool confirmed = _confirmTile == targetTile && _confirmUnit == unit && _confirmWeapon == weapon && _confirmMode == mode;
		if (!confirmed)
		{
			_confirmTile = targetTile;
			_confirmVoxel = aimedVoxel;
			_confirmHits = hitSomething;
			_confirmFrom = unit->getPosition();
			_confirmUnit = unit;
			_confirmWeapon = weapon;
			_confirmMode = mode;
			_triggerHeld = false; // (holding the button doesn't confirm)
			_state->warning("STR_FPS_CONFIRM_FIRE_HINT");
			return;
		}
		clearConfirmMark();
		_burstConfirmed = true;
	}

	// Doom mode's real-time grenades with prime on throw: a grenade on a timer is armed as it's
	// thrown (its pin pulled, with the click), and burns for the fuse setting from the moment it
	// leaves the hand (see updateDoomFuses). One already burning (pulled before the setting
	// changed) burns on.
	if (mode == BA_THROW && doomModeOn() && Options::fpsDoomPrimeOnThrow && timedGrenade(weapon)
		&& !_doomFuses.count(weapon->getId()))
	{
		pullDoomPin(unit, weapon, 0);
	}

	// Doom free grenades (setting): the grenade flies to the point under the crosshair by the 3D
	// view's own throw, wherever that is, bursting in the air if its fuse runs out first (see
	// throwFreeGrenade); the game's throw isn't asked.
	if (mode == BA_THROW && doomModeOn() && Options::fpsDoomFreeGrenades && timedGrenade(weapon))
	{
		throwFreeGrenade(unit, weapon, aimedVoxel);
		return;
	}

	// Dual wield (an option): the gun in the other hand fires too, both less accurate
	// (DualWieldAccuracy): the two take turns round by round, or fire as a volley (see
	// launchShot). With time units for only one of them, just the chosen hand fires, at full
	// accuracy (see pairedGun). (Not for an action picked from a menu.) With an arcing shot,
	// either gun's (a grenade launcher's, a Panzerfaust's), they fire gun after gun instead: this
	// gun now, alone and at full accuracy, the other once this shot has landed (see
	// fireTurnShot), each its own arc or line at the target (a player's report on 1.03: with two
	// grenade launchers the other one never fired, and this one was half as accurate for it).
	BattleActionType offMode = BA_NONE;
	BattleItem *otherWeapon = menuTargeting ? nullptr : pairedGun(unit, weapon, mode, offMode);
	const bool inTurn = otherWeapon && firesInTurn(weapon, mode, otherWeapon, offMode);
	if (otherWeapon && inTurn)
	{
		_turnShot = TurnShot{ unit, otherWeapon, offMode, targetTile, aimedVoxel, hitSomething };
		otherWeapon = nullptr;
	}
	launchShot(unit, weapon, mode, targetTile, aimedVoxel, hitSomething, otherWeapon, offMode);
}

/**
 * Dual wield: the gun in the other hand that fires along with a shot, if any: dualPartner's,
 * when there are time units for both (the more expensive gun's shot and a tenth more, see
 * dualWieldCharge; an arcing pair, fired gun after gun, each its own; in Doom mode always).
 * fire() fires it, and the trajectory shows its path too.
 * @param unit The soldier.
 * @param weapon The weapon in the chosen hand.
 * @param mode The fire mode picked for it.
 * @param offMode Set to the fire mode the other gun fires.
 * @return The other hand's gun, or null if it doesn't fire along.
 */
BattleItem *FirstPersonMode::pairedGun(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, BattleActionType &offMode) const
{
	BattleItem *otherWeapon = dualPartner(unit, weapon, mode, offMode);
	if (otherWeapon && !doomModeOn())
	{
		const bool inTurn = firesInTurn(weapon, mode, otherWeapon, offMode);
		const int chosenTime = BattleActionCost(mode, unit, weapon).Time, otherTime = BattleActionCost(offMode, unit, otherWeapon).Time;
		if (chosenTime + (inTurn ? otherTime : FirstPerson::dualWieldCharge(chosenTime, otherTime)) > unit->getTimeUnits())
		{
			otherWeapon = nullptr;
		}
	}
	return otherWeapon;
}

/**
 * Notes the weapon about to be used in the game's hit log (Ctrl+H; the turn's diary, Ctrl+Alt+H), so that the log reads
 * as it does for the same actions on the map (the owner: "Hit log scrutinize and compare to iso or game without 3d! It
 * should behave the same"). On the map the note is written when a use is picked from the weapon's menu
 * (ActionMenuState): for a shot, a throw or a psi attack whatever the time units, then the clicks fire under it while
 * the aim lasts (the game keeps aiming after a shot, not after a throw or a launch, and the player puts it down with the
 * right button, by selecting another soldier, opening the inventory, going to a weapon's menu again); a blow is no aim
 * and every one is picked anew. A shot from the 3D view stands for a pick and its click, or for a click while that pick
 * lasts: it lasts until the game's aim is called off (counted where the game does it, FirstPerson::aimCallOffs: after a
 * throw or a launch, the map's own buttons), the soldier, the weapon or the fire mode is another (the mode or hand
 * switched: endHitLogPick), the soldier moves (think, and his tile here), or a turn ends; for a blow it never lasts.
 * Made on the map (the item's menu, or the map's aim the 3D view hands psi and launches to, startMapAim), the pick is
 * the game's own, and the 3D view's shot goes under its note.
 * @param unit The soldier.
 * @param weapon The weapon used.
 * @param mode The use (a shot, a throw, a blow, psi).
 * @param gamePick The game's own aim with this soldier, weapon and use was on when the 3D view used it.
 */
void FirstPersonMode::noteWeaponInHitLog(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, bool gamePick)
{
	if (!unit || !weapon || Options::oxceDisableHitLog || _save->getSide() != FACTION_PLAYER)
	{
		return;
	}
	HitLogPick &pick = _hitLogPick;
	const bool lasts = mode != BA_HIT;
	const bool same = pick.open && pick.unit == unit && pick.weapon == weapon && pick.mode == mode && pick.tile == unit->getPosition()
		&& pick.turn == _save->getTurn() && pick.callOffs == FirstPerson::aimCallOffs();
	if (!gamePick && !(lasts && same))
	{
		_save->appendToHitLog(HITLOG_PLAYER_FIRING, FACTION_PLAYER, _state->tr(weapon->getRules()->getType()));
	}
	pick.unit = unit;
	pick.weapon = weapon;
	pick.mode = mode;
	pick.tile = unit->getPosition();
	pick.turn = _save->getTurn();
	pick.callOffs = FirstPerson::aimCallOffs();
	pick.open = lasts;
}

/**
 * Fires a shot or a throw at a tile through the game's own action, as a click on the isometric
 * map would (see fire): the game turns the soldier (by the rules), checks and spends the time
 * units, and launches it, with what the add-on adds to the action (FPS style's free aim, the
 * exact point, the side of a lean, a forced arc, the other gun firing along).
 * @param unit The soldier.
 * @param weapon The weapon fired or thrown.
 * @param mode The action (a shot or a throw).
 * @param targetTile The tile aimed at.
 * @param aimedVoxel The voxel the aim met there.
 * @param hitSomething Whether the aim met something (not the sky).
 * @param otherWeapon The gun in the other hand firing along (dual wield), or null.
 * @param otherMode That gun's fire mode.
 */
void FirstPersonMode::launchShot(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, Position targetTile, const Position &aimedVoxel, bool hitSomething, BattleItem *otherWeapon, BattleActionType otherMode)
{
	BattlescapeGame *battleGame = _state->_battleGame;
	BattleAction *action = battleGame->getCurrentAction();
	// (the game's own aim with this soldier, weapon and use on already: picked from the item's menu or on the map)
	const bool gamePick = action->targeting && action->actor == unit && action->weapon == weapon && action->type == mode;

	// An arcing shot or a throw at the open sky (a player, GitHub issues #72 and #91: it went for
	// a corner of a tile of air and burst in the open air): through the point of air under the
	// crosshair and on to where it comes down, an arcing shot forced through that very point, a
	// throw at the tile it comes down on (see skyArcPoint). None that stays in the map: refused,
	// as the game refuses an arc out of it.
	const bool skyArc = !hitSomething && (mode == BA_THROW || (isShot(mode) && weapon->getArcingShot(mode)));
	Position skyPoint, skyLanding;
	if (skyArc)
	{
		BattleAction probe;
		probe.actor = unit;
		probe.weapon = weapon;
		probe.type = mode;
		if (!skyArcPoint(probe, aimedVoxel, skyPoint, skyLanding, nullptr))
		{
			_state->warning("STR_NO_TRAJECTORY");
			return;
		}
		targetTile = mode == BA_THROW ? skyLanding.toTile() : skyPoint.toTile();
	}

	// Set up the game's current action as its own targeting would, and let it work out the
	// cost in time units.
	action->actor = unit;
	action->weapon = weapon;
	action->type = mode;
	action->targeting = true;
	clearGameWaypoints(); // (a missile's left from its aim on the map too: marks, launch button)
	action->updateTU();

	// Things the add-on adds to the action, read by the game's own shot code
	// (ProjectileFlyBState, Projectile; and forced, below):
	// - freeAim (FPS style): the game asks for each round's target the moment it fires it
	//   (freeAimTarget) and rolls no accuracy; the line of fire is still the game's.
	// - targetVoxel (setting "Aim at exact point", or FPS style): aim at the very voxel under
	//   the crosshair instead of the point the game picks on the target tile (the middle of a
	//   unit, an object...), or a straight shot on the open sky at the point of air on the
	//   crosshair's ray (see aimAt); the game's accuracy roll still applies to it.
	action->freeAim = freeAimOn(mode);
	action->eyeOrigin = closeEyeShot(mode, aimedVoxel, hitSomething) && !weapon->getArcingShot(mode); // (setting "Close range: from the eye")
	if ((Options::fpsAimExact || action->freeAim || (Options::fpsThrowing == 1 && weapon->getArcingShot(mode))) && (hitSomething || !weapon->getArcingShot(mode)) && isShot(mode))
	{
		action->targetVoxel = aimedVoxel;
	}
	// Setting "Throwing" Modern: a throw goes for the exact point under the crosshair on the
	// tile's floor (see throwPoint), and an arcing shot for its exact point (above).
	if (Options::fpsThrowing == 1 && mode == BA_THROW && hitSomething)
	{
		action->targetVoxel = throwPoint(targetTile, aimedVoxel);
	}
	// Leaning (setting "Lean shots", or leaning out with the lean keys): a soldier whose eye is
	// to one side of the tile's middle shoots from that side (see leanSide).
	action->relativeOrigin = (Options::fpsLeanShots || leaningOut()) && isShot(mode) ? leanSide(unit, targetTile) : BattleActionOrigin::CENTRE;
	// An arcing shot the game would refuse fires forced, as with Ctrl held (setting "Force
	// arcing shots", see forcesArc).
	action->forced = forcesArc(*action, targetTile);
	if (skyArc && mode != BA_THROW)
	{
		action->targetVoxel = skyPoint;
		action->forced = true;
	}
	// A straight shot with the game's own targeting: at the exact point if its line flies (from
	// the muzzle point that lets it, which the game then fires from); else the game's own aim (the
	// exact point dropped: the game then aims at any part of the unit, off-centre too, as it does
	// on the map); else forced along the line to the crosshair ("Force blocked shots"); else as it
	// was, refused (see aimFor).
	if (!action->freeAim && isShot(mode) && !weapon->getArcingShot(mode))
	{
		BattleAction probe = *action;
		probe.target = targetTile; // (the game sets it as it fires; the shot's origin depends on it)
		Position origin, voxel;
		switch (aimFor(probe, targetTile, aimedVoxel, origin, voxel))
		{
		case AIM_EXACT:
			action->relativeOrigin = probe.relativeOrigin;
			action->targetVoxel = voxel; // (the point under the crosshair, or the nearest one a line reaches, see aimFor)
			break;
		case AIM_GAME:
			action->targetVoxel = Position(-1, -1, -1);
			break;
		case AIM_FORCED:
			action->targetVoxel = aimedVoxel;
			action->forced = true;
			break;
		default:
			break;
		}
	}

	// Dual wield: the two guns take turns round by round, each round resolved before the next
	// leaves (ProjectileFlyBState::takeTurn), or with "Akimbo volley" fire both at once; either way
	// both less accurate (the game cuts both shots' accuracy, see DualWieldAccuracy) and for the
	// pair's cost (dualWieldCharge), if the caller found one to fire.
	action->dualWield = otherWeapon != nullptr;
	action->dualVolley = otherWeapon != nullptr && Options::fpsAkimboVolley;
	action->dualWeapon = otherWeapon;
	action->dualType = otherWeapon ? otherMode : BA_NONE;

	// Free turning (no "Turning costs TU"): the soldier first faces the target for free, as
	// looking round does, so the game's own turn before the shot costs nothing. (The crosshair
	// near the edge of an eighth can aim at a tile in the next one.) VR mode turns him for no shot:
	// the game's own turn is left out too (see FirstPerson::shotKeepsFacing).
	if (!Options::fpsTurnCost && (isShot(mode) || mode == BA_THROW) && unit->directionTo(targetTile) != unit->getDirection() && !vrOn())
	{
		unit->setDirection(unit->directionTo(targetTile));
		_save->getTileEngine()->calculateFOV(unit);
		_save->getTileEngine()->calculateFOV(unit->getPosition(), 1, false); // others' view of this unit, like UnitTurnBState
	}

	// Fire, as a click on the target tile of the isometric map: the game turns the soldier (by
	// the rules), checks and spends the time units, and launches the shot. With the game's
	// "confirm fire mode" setting the first click only marks the target, so click a second time.
	// (Ctrl and Shift held with a spray weapon's auto shot: the game starts marking a spray burst
	// instead, its first point this tile; the trigger is let go, so FPS style's held auto doesn't
	// mark more, and confirm fire's second click isn't made: it would fire the burst at once.)
	// (The hit log's note of the weapon where the map's menu would write it; the other gun's shot of a pair in turn goes
	// under the first gun's, as a pair's shots on the map go under the clicked gun's.)
	if (!_pairTurnFiring)
	{
		noteWeaponInHitLog(unit, weapon, mode, gamePick);
	}
	battleGame->primaryAction(targetTile);
	if (action->sprayTargeting)
	{
		_triggerHeld = false;
	}
	else if (Options::battleConfirmFireMode && action->targeting && !action->waypoints.empty())
	{
		battleGame->primaryAction(targetTile);
	}
	_shotAimLeft = isShot(mode); // the game keeps aiming the shot after it: see endShotAim

	// Clear what we added, so the next action (one from the classic HUD, say) aims normally.
	action->targetVoxel = Position(-1, -1, -1);
	action->freeAim = false;
	action->eyeOrigin = false;
	action->forced = false;
	action->relativeOrigin = BattleActionOrigin::CENTRE;
	action->dualWield = false;
	action->dualVolley = false;
	action->dualWeapon = nullptr;
	action->dualType = BA_NONE;
}

/**
 * Akimbo: do the two guns fire in turn rather than together? When either one's shot arcs: the
 * other gun's round could neither follow an arc nor fire one beside the first (see fire).
 * @param weapon The chosen gun.
 * @param mode Its fire mode (as fired).
 * @param otherWeapon The gun in the other hand.
 * @param otherMode Its fire mode.
 * @return True if they fire in turn.
 */
bool FirstPersonMode::firesInTurn(const BattleItem *weapon, BattleActionType mode, const BattleItem *otherWeapon, BattleActionType otherMode) const
{
	return weapon->getArcingShot(mode) || otherWeapon->getArcingShot(otherMode);
}

/**
 * An arcing pair's turn (see fire), every frame: the other gun's shot, once the game is done with the
 * first (idle again: the shot landed, its blast and any reaction fire over), at the same target,
 * at full accuracy, leaving from that gun's muzzle on the view. Called off if the soldier is no
 * longer the one selected or is down, the 3D view was left, or the gun is no longer in hand or
 * loaded; with too few time units left the game refuses it, as it would a click.
 */
void FirstPersonMode::fireTurnShot()
{
	if (!_turnShot.weapon)
	{
		return;
	}
	BattleUnit *unit = _save->getSelectedUnit();
	if (!isActive() || unit != _turnShot.unit || unit->isOut())
	{
		_turnShot = TurnShot();
		return;
	}
	if (!canAct() || _state->_battleGame->isBusy())
	{
		return; // the first shot still on its way, or what follows it
	}
	const TurnShot shot = _turnShot;
	_turnShot = TurnShot();
	if (shot.weapon->getOwner() != unit || !shot.weapon->getAmmoForAction(shot.mode))
	{
		return;
	}
	_view->setNextShotFromOffHand(true);
	_pairTurnFiring = true;
	launchShot(unit, shot.weapon, shot.mode, shot.targetTile, shot.aimedVoxel, shot.hitSomething, nullptr, BA_NONE);
	_pairTurnFiring = false;
	if (_state->_battleGame->isBusy())
	{
		_turnShotFired = shot.weapon;
	}
	else
	{
		_view->setNextShotFromOffHand(false); // refused (time units): the next shot is this gun's again
	}
}

/**
 * Whom a medi-kit would treat now, by the crosshair (a player: "the same targetting system ...
 * proposed for melee"), with the game's own rules for whom the kit may treat (standing or lying,
 * friend, neutral or foe, immune to wounds or not):
 * - a unit standing under the crosshair (or the free cursor: its hitbox or picture, see
 *   updatePointedUnit): treated if it's on a tile next to
 *   the soldier (any of the eight ways, by the game's melee reach, TileEngine::validMeleeRange),
 *   the soldier first turning to face it (the way needing the fewest eighths); farther off, out
 *   of range (none, either way, if the kit can't treat it);
 * - a unit lying unconscious under the crosshair (its body's picture, see
 *   FirstPersonView::getBodyAtPointer: a body lying flat reaches far towards the camera, so not
 *   where the line of fire meets the floor): treated if it lies at the soldier's feet (as the
 *   game treats bodies: on the soldier's own tile only); elsewhere, the player is told to stand
 *   over it;
 * - looking down (more than 25 degrees) with a body at the feet: that body;
 * - aiming at nothing of these: the soldier themself;
 * - and when the kit can't treat the soldier, the game's own order: the body at the feet, then
 *   the unit in the tile faced.
 * @param unit The soldier with the kit.
 * @param medikit The kit.
 * @return The patient (null if none, with the reason), and the way to turn to them.
 */
FirstPersonMode::MedikitAim FirstPersonMode::medikitPatient(BattleUnit *unit, BattleItem *medikit) const
{
	MedikitAim aim;
	const RuleItem *rules = medikit->getRules();
	TileEngine *tileEngine = _save->getTileEngine();
	// Whether the kit may treat a unit of this side, standing or lying.
	auto sideAllowed = [rules](const BattleUnit *patient, bool lying) {
		const UnitFaction faction = patient->getOriginalFaction();
		return lying ? ((rules->getAllowTargetFriendGround() && faction == FACTION_PLAYER) || (rules->getAllowTargetNeutralGround() && faction == FACTION_NEUTRAL)
				|| (rules->getAllowTargetHostileGround() && faction == FACTION_HOSTILE))
			: ((rules->getAllowTargetFriendStanding() && faction == FACTION_PLAYER) || (rules->getAllowTargetNeutralStanding() && faction == FACTION_NEUTRAL)
				|| (rules->getAllowTargetHostileStanding() && faction == FACTION_HOSTILE));
	};
	auto treatableStanding = [&](const BattleUnit *patient) {
		return rules->getAllowTargetStanding() && (patient->isWoundable() || rules->getAllowTargetImmune()) && sideAllowed(patient, false);
	};
	auto treatableLying = [&](const BattleUnit *patient) {
		return !patient->isBigUnit() && rules->getAllowTargetGround() && (patient->isWoundable() || rules->getAllowTargetImmune()) && sideAllowed(patient, true);
	};
	// The unconscious unit lying on a tile (the first), if any.
	auto bodyOn = [&](Tile *tile) -> BattleUnit* {
		for (BattleItem *item : tile ? *tile->getInventory() : std::vector<BattleItem*>())
		{
			if (item->getUnit() && item->getUnit() != unit && item->getUnit()->getStatus() == STATUS_UNCONSCIOUS)
			{
				return item->getUnit();
			}
		}
		return nullptr;
	};

	// A unit standing under the crosshair: next to the soldier (the way to it needing the fewest
	// eighths of a turn), or out of range.
	BattleUnit *pointed = pointedUnit();
	if (pointed && pointed != unit)
	{
		int bestEighths = 9;
		for (int direction = 0; direction < 8; ++direction)
		{
			Position reachedTile;
			const int eighths = std::min((direction - unit->getDirection() + 8) % 8, (unit->getDirection() - direction + 8) % 8);
			if (eighths < bestEighths && tileEngine->validMeleeRange(unit->getPosition(), direction, unit, pointed, &reachedTile, false))
			{
				bestEighths = eighths;
				aim.direction = direction;
			}
		}
		if (aim.direction < 0)
		{
			aim.refusal = "STR_OUT_OF_RANGE";
		}
		else if (treatableStanding(pointed))
		{
			aim.patient = pointed;
		}
		else
		{
			aim.direction = -1;
			aim.refusal = "STR_THERE_IS_NO_ONE_THERE";
		}
		return aim;
	}

	// A body under the crosshair: at the feet, or elsewhere (stand over it); or looking down at
	// the feet, a body lying there.
	BattleUnit *bodyAtFeet = bodyOn(_save->getTile(unit->getPosition()));
	BattleUnit *pointedBody = _view->getBodyAtPointer();
	if (pointedBody && pointedBody != bodyAtFeet && pointedBody->getPosition() != unit->getPosition())
	{
		aim.refusal = "STR_FPS_MEDIKIT_STAND_OVER";
		return aim;
	}
	if (bodyAtFeet && treatableLying(bodyAtFeet) && (pointedBody || _view->getPitchDegrees() < -25.0))
	{
		aim.patient = bodyAtFeet;
		return aim;
	}

	// Nothing of these: the soldier, or else the game's own order.
	if (rules->getAllowTargetSelf())
	{
		aim.patient = unit;
		return aim;
	}
	if (bodyAtFeet && treatableLying(bodyAtFeet))
	{
		aim.patient = bodyAtFeet;
		return aim;
	}
	Position facedTile;
	if (tileEngine->validMeleeRange(unit->getPosition(), unit->getDirection(), unit, nullptr, &facedTile, false))
	{
		const Tile *tile = _save->getTile(facedTile);
		BattleUnit *faced = tile ? tile->getUnit() : nullptr;
		if (faced && treatableStanding(faced))
		{
			aim.patient = faced;
			return aim;
		}
	}
	aim.refusal = "STR_THERE_IS_NO_ONE_THERE";
	return aim;
}

/**
 * Uses a medi-kit or a motion scanner straight from the view, with no action menu (it had only
 * the one entry). The game's own checks come first, as its menu makes them (an alien artifact
 * not researched yet, whatever stops the item being used). A scanner spends its time units and
 * shows its screen. A medi-kit treats the patient the player points at (see medikitPatient): a
 * kit of one kind (heal, stimulant or painkiller only) works at once, as the game's menu does it
 * (healing the first fatal wound, or the torso); a full kit opens the game's medi-kit screen on
 * the patient, to pick the body part and the treatment.
 * @param unit The soldier.
 * @param item The medi-kit or scanner.
 */
void FirstPersonMode::useItemDirectly(BattleUnit *unit, BattleItem *item)
{
	BattlescapeGame *battleGame = _state->_battleGame;
	battleGame->cancelCurrentAction();
	BattleAction *action = battleGame->getCurrentAction();
	action->actor = unit;
	action->weapon = item;
	action->type = BA_USE;
	action->skillRules = nullptr;
	action->targeting = false;
	action->result.clear();
	action->updateTU();
	const RuleItem *rules = item->getRules();

	// The game's checks.
	std::string result = "STR_UNKNOWN";
	if (_save->isPreview() || (unit->getOriginalFaction() == FACTION_PLAYER && !_game->getSavedGame()->isResearched(rules->getRequirements())))
	{
		_state->warning("STR_UNABLE_TO_USE_ALIEN_ARTIFACT_UNTIL_RESEARCHED");
		return;
	}
	if (!_save->canUseWeapon(item, unit, false, BA_USE, &result))
	{
		_state->warning(result);
		return;
	}

	// A scanner: held up at the bottom middle of the view, turned to it, for its time units as
	// the game's (see FirstPersonScanner, updateScanner); used again, put away (for nothing).
	if (rules->getBattleType() == BT_SCANNER)
	{
		if (_scanner->isUp() && _scanner->item() == item)
		{
			_scanner->putAway();
		}
		else if (action->spendTU(&action->result))
		{
			_scanner->bringUp(unit, item);
			_scannerFrom = unit->getPosition();
			_scannerTurn = _save->getTurn();
		}
		else
		{
			_state->warning(action->result);
		}
		return;
	}

	// A medi-kit, on the patient pointed at (see medikitPatient).
	const MedikitAim aim = medikitPatient(unit, item);
	BattleUnit *patient = aim.patient;
	if (!patient)
	{
		_state->warning(aim.refusal);
		return;
	}
	TileEngine *tileEngine = _save->getTileEngine();
	const BattleMediKitType type = rules->getMediKitType();
	if (type && !((type == BMT_HEAL && item->getHealQuantity() > 0) || (type == BMT_STIMULANT && item->getStimulantQuantity() > 0)
		|| (type == BMT_PAINKILLER && item->getPainKillerQuantity() > 0)))
	{
		_state->warning("STR_NO_USES_LEFT");
		return;
	}
	// A patient beside the soldier but not in the way they face: the soldier turns to them
	// first (by the rules or for free, see turnBeforeUse).
	if (!turnBeforeUse(unit, aim.direction, type ? action->Time : 0))
	{
		return;
	}
	if (!type)
	{
		_game->pushState(new MedikitState(patient, action, tileEngine));
		return;
	}
	if (!action->spendTU(&action->result))
	{
		_state->warning(action->result);
		return;
	}
	UnitBodyPart part = BODYPART_TORSO;
	if (type == BMT_HEAL)
	{
		for (int bodyPart = 0; bodyPart < BODYPART_MAX; ++bodyPart)
		{
			if (patient->getFatalWound((UnitBodyPart)bodyPart))
			{
				part = (UnitBodyPart)bodyPart;
				break;
			}
		}
	}
	tileEngine->medikitUse(action, patient, type == BMT_HEAL ? BMA_HEAL : type == BMT_STIMULANT ? BMA_STIMULANT : BMA_PAINKILLER, part);
	tileEngine->medikitRemoveIfEmpty(action);
}

/**
 * The motion scanner may be up over 3DIso: 3DIso on and in charge of the map (the owner: modern "in 3D and in Iso only if
 * 3DIso is enabled"; the setting "Live motion scanner" as in 3D).
 */
bool FirstPersonMode::isoScannerAllowed() const
{
	return iso3DOn();
}

/**
 * The motion scanner held up (see FirstPersonScanner), every frame: put away once it's no longer
 * the item in the soldier's chosen hand (hands switched, the item gone), another soldier is
 * looked through, the soldier is out, or the 3D view is gone (over 3DIso: another soldier selected,
 * another item taken up from the game's menu); else
 * its round screen shows at the bottom middle, turned to the way the view looks now (the camera's
 * yaw has 0 = east, a bearing 0 = north; over 3DIso the map's up), and the weapon in hand makes way
 * for it (see updateWeaponInHand).
 * @param unit The soldier looked through, or null.
 */
void FirstPersonMode::updateScanner(BattleUnit *unit)
{
	// Where it may be up: the 3D view (the soldier looked through), or over 3DIso (the soldier who used it; through the
	// aliens' turn still theirs); kept as it is through the flight between the two.
	const bool inIso = !isActive() && isoScannerAllowed();
	const BattleUnit *soldier = _scanner->soldier();
	if (_scanner->isUp() && !_isoFlight.on)
	{
		bool keep;
		if (isActive())
		{
			keep = unit && unit == soldier && !unit->isOut() && activeWeapon(unit) == _scanner->item();
		}
		else if (inIso)
		{
			// (put away once the soldier isn't the one selected on the player's turn, or another item of theirs was taken up
			// from the game's menu (its current action's), or it's left their hands)
			const BattleAction *action = _state->_battleGame->getCurrentAction();
			const bool playerTurn = _save->getSide() == FACTION_PLAYER;
			keep = soldier && !soldier->isOut() && (soldier->getLeftHandWeapon() == _scanner->item() || soldier->getRightHandWeapon() == _scanner->item()
				|| soldier->getSpecialWeapon(BT_SCANNER) == _scanner->item())
				&& (!playerTurn || (_save->getSelectedUnit() == soldier && (!action->weapon || action->weapon == _scanner->item())));
		}
		else
		{
			keep = false;
		}
		// Setting "Live motion scanner" off: one look from where it was used, as the game's own scanner (a player's report,
		// GitHub issue #101): a step to another tile, or the end of the player's turn, puts it away; turned on the spot it
		// stays up, its screen turning with the view and sweeping.
		const bool lookOver = !Options::fpsLiveScanner && soldier
			&& (soldier->getPosition() != _scannerFrom || _save->getTurn() != _scannerTurn || _save->getSide() != FACTION_PLAYER);
		if (!keep || lookOver) _scanner->putAway();
	}
	const bool shown = _scanner->isUp() && (isActive() || (inIso && _isoView->getVisible())) && !_isoFlight.on;
	_scannerPanel->setVisible(shown);
	if (!shown) return;
	// Where it goes on the canvas as it is now (the window may have been resized since it was made, see
	// createScannerPanel): the bottom middle, right of the info panel; over 3DIso just above the map's own HUD.
	_scannerPanel->setX(std::max(PanelW + 6, canvasWidth() / 2 - _scannerPanel->getWidth() / 2));
	if (isActive())
	{
		_scannerPanel->setY(canvasHeight() - _scannerPanel->getHeight() - 4);
		_scanner->draw(_scannerPanel, _view->getYawDegrees() + 90.0, _scannerRimColor);
	}
	else
	{
		// (turned with the map: up on it is up on the screen, the map's slant and 3DIso's turn, as its compass has it; its
		// arrow the way the soldier faces)
		_scannerPanel->setY(std::max(BarY + _bendInset[1] + BarH, (int)toCanvasY(_state->_icons->getY()) - _scannerPanel->getHeight() - 4));
		_scanner->draw(_scannerPanel, -45.0 + _isoTurnNow, _scannerRimColor, true);
	}
}

/**
 * Leaning (setting "Lean shots", or leaning out with the lean keys): which side of the soldier a
 * shot starts from. In the 3D view the soldier may stand off the middle of their tile, and lean
 * out further (see updateLean); with the eye more than LeanThreshold voxels to one side of the
 * middle, across the line to the target, the shot starts from that side: the game's own
 * off-centre origins (BattleActionOrigin LEFT / RIGHT, see TileEngine::getOriginVoxel, the ones
 * its "off-centre shooting" option tries when the middle has no line of fire), so the offset
 * stays within the game's limit. Peeking round a corner.
 * @param unit The soldier.
 * @param targetTile The tile aimed at.
 * @return The side the shot starts from: the middle, left or right.
 */
BattleActionOrigin FirstPersonMode::leanSide(const BattleUnit *unit, const Position &targetTile) const
{
	// The way to the target on the map (x east, y south), and where the eye is (with any lean)
	// from the middle of the soldier's tile (a big unit's middle is half a tile further on).
	const int sizeOffset = 8 * (unit->getArmor()->getSize() - 1);
	const double towardsX = targetTile.x - unit->getPosition().x, towardsY = targetTile.y - unit->getPosition().y;
	const double length = std::sqrt(towardsX * towardsX + towardsY * towardsY);
	if (length < 0.5)
	{
		return BattleActionOrigin::CENTRE;
	}
	const double offsetX = _eyeX + _leanShift[0] - (unit->getPosition().x * 16.0 + 8.0 + sizeOffset),
		offsetY = _eyeY + _leanShift[1] - (unit->getPosition().y * 16.0 + 8.0 + sizeOffset);
	// How far to the left of the line to the target the eye is (left of a heading
	// (x, y) is (y, -x) on a map with y pointing south), in voxels.
	const double toTheLeft = (offsetX * towardsY - offsetY * towardsX) / length;
	if (toTheLeft > LeanThreshold) return BattleActionOrigin::LEFT;
	if (toTheLeft < -LeanThreshold) return BattleActionOrigin::RIGHT;
	return BattleActionOrigin::CENTRE;
}

/**
 * Tells whether this fire mode is FPS style just now: the setting "Faithful X-COM targeting" is
 * off and the mode is one of a gun's shots (snap, aimed, auto). Throws, melee and psi always
 * follow the game's own targeting.
 */
bool FirstPersonMode::freeAimOn(BattleActionType mode) const
{
	return !Options::fpsFaithfulTargeting && isShot(mode);
}

/**
 * Setting "Close range: from the eye" (the owner, on GitHub issue #148): with the game's own
 * targeting, a straight shot at a point within CloseEyeRange voxels of the eye leaves from the
 * eye's place across the tile (as an FPS-style round does, see freeAimFrom), so the round goes
 * where the crosshair is: up close the game's muzzle point, on the tile's edge and to a side with
 * a lean, is too far from the eye for its line to reach what the eye sees. All else stays the
 * game's: its accuracy roll, its line of fire from there.
 * @param mode The fire mode.
 * @param aimedVoxel The point under the crosshair.
 * @param hitSomething The crosshair is on something (not the open sky).
 * @return True if the shot leaves from the eye.
 */
bool FirstPersonMode::closeEyeShot(BattleActionType mode, const Position &aimedVoxel, bool hitSomething) const
{
	if (!Options::fpsCloseEyeShots || !Options::fpsFaithfulTargeting || !isShot(mode) || !hitSomething)
	{
		return false;
	}
	double eye[3];
	_view->getEye(eye);
	const double away[3] = { aimedVoxel.x + 0.5 - eye[0], aimedVoxel.y + 0.5 - eye[1], aimedVoxel.z + 0.5 - eye[2] };
	return away[0] * away[0] + away[1] * away[1] + away[2] * away[2] <= CloseEyeRange * CloseEyeRange;
}

/**
 * Works out how wide an FPS-style shot spreads: the angle, in degrees off the crosshair, that
 * 95% of the rounds land within. Aimed shots are tight, snap shots from the hip wider, auto in
 * between (before the recoil adds to it). The soldier's firing skill and kneeling tighten it,
 * as they improve the game's own accuracy.
 * @param unit The soldier firing.
 * @param mode The shot (BA_AIMEDSHOT, BA_AUTOSHOT, or anything else for a snap shot).
 * @param dual Both guns fire at once (dual wield): wider (see DualWieldAccuracy).
 * @return The 95% spread angle, in degrees.
 */
double FirstPersonMode::spreadFor(const BattleUnit *unit, BattleActionType mode, bool dual) const
{
	// The base spread by mode.
	double spreadDegrees = mode == BA_AIMEDSHOT ? 0.6 : mode == BA_AUTOSHOT ? 1.6 : 2.2;

	// Firing skill: 50 gives 1.0, a 90 marksman 0.6 (the tightest), a skill of 20 or less 1.3.
	spreadDegrees *= std::clamp(1.5 - unit->getBaseStats()->firing / 100.0, 0.6, 1.3);

	// Kneeling steadies the aim (the game gives kneeling an accuracy bonus too).
	if (unit->isKneeled()) spreadDegrees *= 0.7;

	if (dual) spreadDegrees /= FirstPerson::DualWieldAccuracy; // a gun in each hand: less accurate
	return spreadDegrees;
}

/**
 * The game's hook for an FPS-style shot (see FirstPerson::freeAimTarget): the game asks for
 * the next round's target point as it fires it. Passed on to the first-person mode if the 3D
 * view is showing; otherwise the target is left as the game had it.
 * @param state The battlescape screen (it owns the first-person mode).
 * @param action The shot being fired.
 * @param target The target point in voxels, to change.
 */
void FirstPersonMode::freeAim(BattlescapeState *state, const BattleAction &action, Position &target)
{
	if (state && state->_firstPerson && state->_firstPerson->isActive())
	{
		state->_firstPerson->freeAimTarget(action, target);
	}
}

/**
 * The game's hook for where an FPS-style shot leaves from (see FirstPerson::freeAimOrigin): a
 * straight shot by the soldier the 3D view is with leaves from the eye's place across the tile
 * (with a lean, the leaned eye's), at the height the game gave it (the gun's, within a voxel of
 * the eye's). The game's own muzzle point sits on the tile's edge towards the target, up to 7
 * voxels from the middle, while the eye stays near the middle: past a corner the crosshair
 * cleared, the game's line could meet the wall (a player's report: the laser went into the near
 * wall). So what the crosshair sees, the round reaches. Arcing shots keep the game's origin (the
 * hand), and so does a shot while the eye isn't on the soldier's tile (a step being walked). In VR
 * mode with a right hand, the round leaves the weapon's muzzle (see vrUpdateRifle).
 * @param state The battlescape screen (it owns the first-person mode).
 * @param action The shot being fired.
 * @param origin The game's origin, in voxels, to change.
 */
void FirstPersonMode::freeAimFrom(BattlescapeState *state, const BattleAction &action, Position &origin)
{
	if (!state || !state->_firstPerson || !state->_firstPerson->isActive() || !action.actor || !action.weapon
		|| action.weapon->getArcingShot(action.type))
	{
		return;
	}
	const FirstPersonMode *firstPerson = state->_firstPerson;
	if (action.actor != firstPerson->_trackedUnit || action.actor->getPosition() != firstPerson->_trackedTile)
	{
		return;
	}
	// (VR with a right hand: from the weapon's muzzle, the line the laser shows: see vrUpdateRifle)
	if (firstPerson->vrRifleAims())
	{
		origin.x = (int)std::floor(firstPerson->_vrRifle.muzzle[0]);
		origin.y = (int)std::floor(firstPerson->_vrRifle.muzzle[1]);
		origin.z = (int)std::floor(firstPerson->_vrRifle.muzzle[2]);
		return;
	}
	origin.x = (int)std::floor(firstPerson->_eyeX + firstPerson->_leanShift[0]);
	origin.y = (int)std::floor(firstPerson->_eyeY + firstPerson->_leanShift[1]);
}

/**
 * The game's hook for where an arcing shot or a throw leaves from (see FirstPerson::slidingOrigin;
 * setting "Throwing" Modern; a player's report, GitHub issue #128: a tank's flamer arc came in
 * from the right, and from the left after a slight change of aim). The game launches from one of
 * eight points round the unit's footprint, picked by the eighth of the compass the target lies
 * in: for a 2x2 unit they are most of a tile apart, and the arc's start jumps as the aim crosses
 * from one eighth to the next. Here the point slides instead: by the exact bearing (the
 * view's own, see below), between the two points either side of it. Looking
 * straight along one of the eight directions it is the game's own point. A lean's off-centre
 * origin (BattleActionOrigin LEFT or RIGHT: the game's point a third of the way to its
 * neighbour) is the bearing a third of an eighth to that side. The height stays the game's.
 * Only the unit the 3D view is with, so the preview and the shot agree; shots ordered on the
 * map keep the game's point.
 * @param state The battlescape screen (it owns the first-person mode).
 * @param action The shot or throw.
 * @param from The tile it leaves from (a large unit's: its first).
 * @param shiftX The game's eight points across a tile, by direction: along x, in voxels.
 * @param shiftY The same along y.
 * @param origin The game's origin, in voxels, to change.
 */
void FirstPersonMode::slidingOrigin(BattlescapeState *state, const BattleAction &action, const Position &from, const int shiftX[8], const int shiftY[8], Position &origin)
{
	if (Options::fpsThrowing != 1 || !state || !state->_firstPerson || !state->_firstPerson->isActive()
		|| !action.actor || action.actor != state->_firstPerson->_trackedUnit)
	{
		return;
	}
	if (action.type != BA_THROW && !(action.weapon && action.weapon->getArcingShot(action.type)))
	{
		return;
	}
	// The bearing in eighths of a turn (0 north, clockwise; the map's y points south). In the
	// player's turn it is the view's own: the crosshair picks the target, and the view turns
	// smoothly where the bearing to a target tile would step from tile to tile. Otherwise (a
	// reaction shot) the bearing from the footprint's middle to the target tile's.
	const FirstPersonMode *firstPerson = state->_firstPerson;
	const int size = action.actor->getArmor()->getSize();
	double eighths = (firstPerson->_view->getYawDegrees() + 90.0) / 45.0;
	if (firstPerson->_save->getSide() != FACTION_PLAYER)
	{
		const double towardsX = (action.target.x * 16 + 8) - (from.x * 16 + 8 * size), towardsY = (action.target.y * 16 + 8) - (from.y * 16 + 8 * size);
		if (towardsX == 0.0 && towardsY == 0.0)
		{
			return; // (at its own feet: the game's point)
		}
		eighths = std::atan2(towardsX, -towardsY) / (Pi / 4.0);
	}
	if (action.relativeOrigin == BattleActionOrigin::LEFT) eighths -= 1.0 / 3.0;
	if (action.relativeOrigin == BattleActionOrigin::RIGHT) eighths += 1.0 / 3.0;
	eighths -= 8.0 * std::floor(eighths / 8.0); // 0 to 8
	const int before = (int)eighths % 8, after = (before + 1) % 8;
	const double along = eighths - std::floor(eighths);
	origin.x = from.x * 16 + (int)std::lround((shiftX[before] + (shiftX[after] - shiftX[before]) * along) * size);
	origin.y = from.y * 16 + (int)std::lround((shiftY[before] + (shiftY[after] - shiftY[before]) * along) * size);
}

/**
 * The game's hook for a shot knocked aside by a failed close-quarters check (see
 * FirstPerson::closeQuartersDeflected): passed on to the first-person mode if the 3D view is
 * showing.
 * @param state The battlescape screen (it owns the first-person mode).
 * @param shooter The unit whose shot was knocked aside.
 * @param target The tile the shot now goes at.
 */
void FirstPersonMode::deflected(BattlescapeState *state, const BattleUnit *shooter, const Position &target)
{
	if (state && state->_firstPerson && state->_firstPerson->isActive())
	{
		state->_firstPerson->followDeflectedShot(shooter, target);
	}
}

/**
 * Turns the view to where a shot knocked aside by a failed close-quarters check goes (the enemy
 * beside the soldier shoves the gun): the game has already turned the soldier to face it, so
 * the view goes along, and the soldier isn't turned back to the old view afterwards. Knocked
 * to the side, the view turns to that tile (the pitch stays); at the feet or straight up, it
 * tips down or up (the facing stays). Only for the unit we look through, when it is the shooter.
 * @param shooter The unit whose shot was knocked aside.
 * @param target The tile the shot now goes at: a neighbour, the soldier's own (the feet) or the
 *               one above it.
 */
void FirstPersonMode::followDeflectedShot(const BattleUnit *shooter, const Position &target)
{
	// (The unit the camera is with, not the game's selected one: in the enemy's turn that is the enemy acting, and
	// its shot knocked aside by our soldier threw the soldier's view round, GitHub issue #125.)
	if (!shooter || shooter != _trackedUnit)
	{
		return;
	}
	_snapTurnDegrees = _snapPitchDegrees = 0.0; // no snap turn carries on against it
	const Position from = shooter->getPosition();
	if (target.x == from.x && target.y == from.y)
	{
		const double pitch = target.z > from.z ? DeflectedUpPitch : DeflectedDownPitch;
		_view->rotate(0.0, pitch - _view->getPitchDegrees());
		return;
	}
	// The yaw has 0 = east, 90 = south (map y grows southwards).
	const double yawDegrees = std::atan2((double)(target.y - from.y), (double)(target.x - from.x)) * 180.0 / Pi;
	_view->rotate(std::remainder(yawDegrees - _view->getYawDegrees(), 360.0), 0.0);
}

/**
 * The game's hook asking whether a shot's bullet hits should play quicker: they do for our own
 * soldiers' shots in FPS style in the 3D view, so the next round of a burst doesn't wait for the
 * last one's puff (the game's own pace is about a round a second).
 * @param state The battlescape screen.
 * @param attacker The unit that fired.
 * @return True to play the hit quicker.
 */
bool FirstPersonMode::fastShots(BattlescapeState *state, const BattleUnit *attacker)
{
	return state && state->_firstPerson && state->_firstPerson->isActive() && !Options::fpsFaithfulTargeting
		&& attacker && attacker->getFaction() == FACTION_PLAYER;
}

/**
 * Do a shotgun's pellets fly beside its round, asked by the game as it fires one: with the setting
 * "Shotgun pellets in flight" (a player's report: two guns' rounds fly side by side, so why not a
 * shotgun's pellets?), while the 3D view shows, whoever fires. Otherwise the game's own way: the
 * whole blast lands the moment it's fired.
 * @param state The battlescape screen.
 * @return True if they fly.
 */
bool FirstPersonMode::pelletsInFlight(BattlescapeState *state)
{
	return Options::fpsPelletsInFlight && state && state->_firstPerson;
}

/**
 * Does a chain of terrain explosions settle at once, asked by the game as a blast sets explosives
 * off: with the setting "Instant chain explosions" (a player's request, GitHub issue #61: long
 * chains of explosive terrain are slow to watch and heavy on the computer, and a shooter shows the
 * outcome) while the 3D view shows. The blast plays as ever, and the chain it sets off settles in
 * the same moment, as one event; the 3D view shows it as one big blast rippling out from that one
 * (GitHub issue #105, see FirstPersonChains.cpp). On the map, the game's own chain.
 * @param state The battlescape screen.
 * @return True if the chain settles at once.
 */
bool FirstPersonMode::instantChains(BattlescapeState *state)
{
	return Options::fpsInstantChains && state && state->_firstPerson && state->_firstPerson->isActive();
}

/**
 * Does the battle wait for a chain settled at once to ripple through (setting "Instant chain
 * explosions"), so that its dead fall after it: while its ripple passes and the 3D view shows it
 * (back on the map, the battle goes on at once).
 * @param state The battlescape screen.
 * @return True while the battle waits.
 */
bool FirstPersonMode::chainRippleHolds(BattlescapeState *state)
{
	return instantChains(state) && FirstPerson::chainRippleShowing(state->_firstPerson->_save);
}

/**
 * Are units hit by their pictures in this battle (setting "Realistic hitboxes", see
 * FirstPerson::spriteHitboxes): the setting on, in a battle with the mod's 3D view (in 3D or on
 * the map alike: the battle's rule)?
 * @param state The battlescape screen.
 * @return True if units are hit by their pictures.
 */
bool FirstPersonMode::spriteHitboxes(BattlescapeState *state)
{
	return Options::fpsSpriteHitboxes && state && state->_firstPerson;
}

/**
 * The units' voxel bodies of the battle on this screen (setting "Voxel units"): the 3D views' and, with "Full sprite
 * hitboxes", what a shot meets (see FirstPerson::spriteHit).
 * @param state The battlescape screen.
 * @return The bodies, or null without the mod's 3D view.
 */
VoxelUnits *FirstPersonMode::voxelUnits(BattlescapeState *state)
{
	return state && state->_firstPerson ? state->_firstPerson->_voxelUnits.get() : nullptr;
}

/**
 * The 3D view while it shows the battle (setting "Realistic hitboxes": the units stand as it draws
 * them, and the looked-through soldier's own lines meet the very cards it draws; see
 * FirstPersonSpriteHits.cpp).
 * @param state The battlescape screen.
 * @return The view, or null (no 3D view in the battle, or the map showing).
 */
const FirstPersonView *FirstPersonMode::shootingView(BattlescapeState *state)
{
	return state && state->_firstPerson && state->_firstPerson->isActive() ? state->_firstPerson->_view : nullptr;
}

/**
 * Are deaths quick in this battle (setting "Quick deaths", see FirstPerson::quickDeaths): the
 * setting on, in a battle with the mod's 3D view (in 3D or on the map alike: the battle's rule)?
 * @param state The battlescape screen.
 * @return True if deaths are quick.
 */
bool FirstPersonMode::quickDeaths(BattlescapeState *state)
{
	return Options::fpsQuickDeaths && state && state->_firstPerson;
}

/**
 * Do a shotgun's pellets, and the two rounds of an akimbo volley, each land on their own, asked by
 * the game as it fires them: with the setting "Each pellet on its own" (on), in either view,
 * whoever fires (a player's report on OXCE's "shotgun void": the lead pellet decides the whole
 * blast, and every pellet is lost with it when it flies off the map). Otherwise the game's own way.
 * @param state The battlescape screen.
 * @return True if each lands on its own.
 */
bool FirstPersonMode::eachPellet(BattlescapeState *state)
{
	return Options::fpsEachPellet && state && state->_firstPerson;
}

/**
 * The scale a stat bar is drawn at, in pixels per point (a player's report: "say a unit has 300 hp
 * and takes 100 damage. The bar still appears full", the game drawing a pixel per point and
 * cutting the rest off at the bar's end), by the setting "Stat bars":
 * - the game's own: a pixel per point;
 * - scaled: a pixel per point while every maximum of the stat among the player's units fits the
 *   bar, else one smaller scale for all of them, so the longest fits and a longer maximum is still
 *   a longer bar, in either view (the owner: "not all bars are equal width if their absolute values
 *   are different", and in 3D too). On the map every vanilla soldier fits, and looks as before;
 *   the 3D view's bars are far shorter (52 and 40 pixels: morale's 100 never fitted), so there
 *   most stats shrink, all soldiers' alike;
 * - percentage: the bar full at the unit's own maximum, in both views.
 * The outline is drawn a pixel longer than the maximum, so the room is the width less one.
 * @param state The battlescape screen.
 * @param stat Which stat (FirstPerson::StatBar).
 * @param maximum The unit's maximum of it.
 * @param barWidth The bar's width, in pixels.
 * @return Pixels per point.
 */
double FirstPersonMode::statBarScale(BattlescapeState *state, int stat, int maximum, int barWidth)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || Options::fpsStatBars == 0 || maximum <= 0)
	{
		return 1.0;
	}
	const double room = barWidth - 1;
	if (Options::fpsStatBars == 2)
	{
		return room / maximum;
	}
	// The longest maximum of the stat among the player's units (morale's is always 100).
	auto statMaximum = [stat](const BattleUnit *unit)
	{
		const UnitStats *stats = unit->getBaseStats();
		switch (stat)
		{
		case FirstPerson::STAT_TU: return (int)stats->tu;
		case FirstPerson::STAT_ENERGY: return (int)stats->stamina;
		case FirstPerson::STAT_HEALTH: return (int)stats->health;
		case FirstPerson::STAT_MANA: return (int)stats->mana;
		default: return 100;
		}
	};
	int longest = maximum;
	for (const BattleUnit *unit : *mode->_save->getUnits())
	{
		if (unit->getFaction() == FACTION_PLAYER && unit->getStatus() != STATUS_DEAD)
		{
			longest = std::max(longest, statMaximum(unit));
		}
	}
	return std::min(1.0, room / longest);
}

/**
 * A shotgun's pellet landed (ProjectileFlyBState::pelletLands), in 3D or on the map (the owner:
 * "at least cosmetically all pellets should impact, play sound and show bulletholes"): its ammo's
 * hit sound where it struck (at most PelletSoundsAtOnce within PelletSoundWindow: a volley's
 * pellets land together, and the mixer's channels are few; each quieter the more the volley has,
 * see PelletVolleyShare), and, while the 3D view shows, sparks,
 * chunks and a bullet hole there, as for the round (none on a unit: it bleeds or sparks its own way).
 * @param state The battlescape screen.
 * @param at Where it struck, in voxels.
 * @param from A point further back on its path, for its direction.
 * @param impact What it struck (a VoxelType; V_OUTOFBOUNDS: nothing in the map).
 * @param weapon The weapon that fired it.
 * @param ammo Its ammo.
 * @param heard Whether it's heard (not one whose hit the explosion state brings, with its own sound).
 */
void FirstPersonMode::pelletLanded(BattlescapeState *state, const Position &at, const Position &from, int impact, const BattleItem *weapon, const BattleItem *ammo, bool heard)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || impact == V_OUTOFBOUNDS || !ammo)
	{
		return;
	}
	// Heard: a few to a volley.
	const Uint32 now = SDL_GetTicks();
	if (now - mode->_pelletSoundsFrom > PelletSoundWindow)
	{
		mode->_pelletSoundsFrom = now;
		mode->_pelletSounds = 0;
	}
	// (each of the volley's pellets heard at PelletVolleyShare over their number, by the mixer's distance, which takes a
	// sound's loudness off linearly: 0 none, 255 all; on top of the distance it is heard from. Without the game's stereo
	// sound the mixer's distance isn't set, and the round alone is heard, as the game has it.)
	const int sound = ammo->getRules()->getHitSound();
	if (heard && mode->_pelletSounds < PelletSoundsAtOnce && Options::StereoSound && sound != Mod::NO_SOUND)
	{
		++mode->_pelletSounds;
		const int pellets = std::clamp(ammo->getRules()->getShotgunPellets() - 1, 1, PelletSoundsAtOnce);
		const float share = PelletVolleyShare / pellets;
		const int angle = state->_map->getSoundAngle(at.toTile());
		const int distance = angle >= Sound::DistanceStep ? angle / Sound::DistanceStep - 1 : 0;
		const int quieter = 255 - (int)std::lround((255 - distance) * share);
		const Mod *mod = state->getGame()->getMod();
		const int channel = mod->getSoundByDepth(state->_battleGame->getDepth(), sound)->play(-1, Sound::packDistance(angle % Sound::DistanceStep, quieter));
		battleSoundPlayed(state, channel); // (setting "Burst sound freeze", as BattlescapeGame::playSound tells it)
	}
	// Marked in the 3D view, while it shows (as the round's mark: on the map its world may not even
	// be built yet, a battle loaded there).
	if (impact != V_UNIT && mode->isActive())
	{
		mode->_view->markPelletImpact(at, from, weapon, ammo);
	}
}

/**
 * A round (or a thrown item) took a step along its path (see FirstPerson::roundPassed), in either
 * view: glass the 3D view fills into a window's opening there breaks (see
 * FirstPersonView::breakGlassAt); its shards fly and it's heard only while the 3D view shows.
 * @param state The battlescape screen.
 * @param voxel Where it is now, in voxels.
 * @param from Where it was a few steps back, for its way.
 */
void FirstPersonMode::roundPassed(BattlescapeState *state, const Position &voxel, const Position &from)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view)
	{
		return;
	}
	const float way[3] = { (float)(voxel.x - from.x), (float)(voxel.y - from.y), (float)(voxel.z - from.z) };
	if (mode->isoShowsEffects()) { mode->_isoView->breakGlassAt(voxel, way, true); return; } // (3DIso research: its shards there)
	mode->_view->breakGlassAt(voxel, way, mode->isActive());
}

/**
 * A blast that harms terrain reached these tiles (see FirstPerson::blastReached), in either view:
 * the glass in the openings of their windows breaks in the 3D view (see
 * FirstPersonView::blastGlass); its shards fly and it's heard only while the 3D view shows.
 * @param state The battlescape screen.
 * @param center Where it went off, in voxels.
 * @param tiles The tiles it reached, with the damage it does to each.
 */
void FirstPersonMode::blastReached(BattlescapeState *state, const Position &center, const std::map<Tile*, int> &tiles)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (mode && mode->isoShowsEffects()) { mode->_isoView->blastGlass(center, tiles, true); return; } // (3DIso research: its shards there)
	if (mode && mode->_view)
	{
		mode->_view->blastGlass(center, tiles, mode->isActive());
	}
}

/// Setting "Obliteration": how steeply the pieces of a body blown apart rise as they fly away from the side struck (the
/// upward part of the way they go, the part across the map being 1): from a shot or a blow, and from a blast.
const float ObliterationShotRise = 0.25f, ObliterationBlastRise = 0.6f;
/// A death cry cut short as its unit fades out in 3DIso fades over this many ms at least (see deathCryPlayed).
const int ObliterationCryLeast = 250;

/**
 * Setting "Blood trails": a hit's blood drops thrown off a unit (see FirstPerson::bleedHit) fly in the view that shows the
 * battle: the first-person view, or 3DIso with its effects.
 * @param state The battlescape screen.
 * @param unit The unit hit.
 * @param landings Where its drops land (x, y, voxels).
 * @param count How many.
 */
void FirstPersonMode::bloodThrown(BattlescapeState *state, const BattleUnit *unit, const float landings[][2], int count)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !unit)
	{
		return;
	}
	const bool isoEffects = mode->isoShowsEffects();
	FirstPersonView *view = isoEffects ? mode->_isoView : mode->_view;
	if (view && (mode->isActive() || isoEffects)) view->throwBlood(unit, landings, count);
}

/**
 * The damage types that burn as they kill (fire, lasers, plasma): what they char of a body blown apart glows as it flies
 * (setting "Obliteration", see FirstPersonView::burstPieces).
 * @param type The damage type.
 * @return True for those.
 */
static bool burnsHot(const RuleDamageType *type)
{
	return type && (type->ResistType == DT_IN || type->ResistType == DT_LASER || type->ResistType == DT_PLASMA);
}

// #349. Resistance slots are local to the ruleset. TFTD uses laser and
// plasma for Gauss and Sonic, and acid for the Deep One's electric attack.
// Only X-Piratez defines its extra slot 12 as electrical damage.
static bool impactSmokes(const RuleDamageType *type)
{
	switch (type->ResistType)
	{
	case DT_LASER:
	case DT_PLASMA: return Options::getActiveMaster() != "xcom2";
	case DT_ACID: return true;
	case DT_12: return Options::getActiveMaster() == "piratez";
	default: return false;
	}
}

void FirstPersonMode::fatalShotEffect(BattlescapeState *state, const BattleUnit *unit, CorpseEffect effect)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view) return;
	// Record a persistent mark only once, even with multiple cameras open.
	const bool iso = mode->isoShowsEffects();
	FirstPersonView *view = iso ? mode->_isoView : mode->_view;
	if (!view->fatalShotEffect(unit, effect, iso || mode->isActive())) return;
	// The active view replaces the collapse with falling fragments. Hide
	// the body across all views only if the game actually removed it.
	if (unit->getOverKillDamage() > 0)
	{
		for (FirstPersonView *each : { mode->_view, mode->_isoView, mode->_preview, mode->_soldierCam, mode->_mapCamera })
			if (each) each->hideObliterated(unit);
	}
}

/**
 * Setting "Obliteration" (a player, GitHub issue #257: "it would be SICK to gib a ratman with a sniper"): a hit took a unit
 * beyond the game's own overkill, its rule for a unit that leaves no corpse (see FirstPerson::unitHitLanded). The map
 * shows it burn black as it falls and leave nothing; the 3D view blows its body apart into its own pieces at the hit (see
 * FirstPersonView::obliterateUnit), and they char as they fly, as the map chars it over that fall: by the share of its
 * health the overkill is (all of it: 16 shades, see UnitSprite and BurnShade). The pieces fly away from the side struck, as the game
 * gives it: from a shot or a blow, the point it met from the unit's middle (pieces go on along the line of fire, across
 * the map, a little upwards); from a blast, the way to it in tiles (outwards from the blast), or straight up for one at
 * the unit's feet. One out cold, lying on the floor, bursts from its body there (see FirstPersonView::obliterateBody).
 * The look only, in the active first-person or 3DIso view: neither view draws the unit again.
 * @param state The battlescape screen.
 * @param unit The unit.
 * @param relative Where the hit met it, from its middle (see TileEngine::hitUnit).
 * @param type The hit's damage type.
 */
void FirstPersonMode::unitObliterated(BattlescapeState *state, BattleUnit *unit, const Position &relative, const RuleDamageType *type)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view || !unit || !type || !Options::fpsObliteration)
	{
		return;
	}
	// The way the pieces fly: away from where it was struck, across the map; a shot's a little upwards, a blast's more,
	// one that met it from right under or over it (a blast at its feet) straight up.
	float away[3] = { (float)-relative.x, (float)-relative.y, 0.0f };
	const float across = std::sqrt(away[0] * away[0] + away[1] * away[1]); // (not std::hypot: on floats that is hypotf, which asks for glibc 2.35)
	if (across < 0.5f)
	{
		away[0] = away[1] = 0.0f;
		away[2] = 1.0f;
	}
	else
	{
		away[0] /= across;
		away[1] /= across;
		away[2] = type->isDirect() ? ObliterationShotRise : ObliterationBlastRise;
	}
	const int health = std::max(1, (int)unit->getBaseStats()->health), overkill = unit->getOverKillDamage();
	const int burn = overkill >= health ? 16 : 16 * overkill / health;
	const bool isoEffects = mode->isoShowsEffects();
	FirstPersonView *view = isoEffects ? mode->_isoView : mode->_view;
	const bool effects = mode->isActive() || isoEffects;
	// The soldier looked through: their helmet camera goes with them, from the burst on (see BurstFreezeAfter and deathCam);
	// their body bursts as the feed is held, out of its picture, and they cry no more than any burst the squad saw (a
	// player, GitHub issue #291: "Deaths in first person currently DO NOT generate gib spray, meaning theres no bloody
	// evidence left of a first person death, it also plays death scream").
	if (mode->isActive() && unit == mode->_trackedUnit && unit->getStatus() != STATUS_UNCONSCIOUS)
	{
		mode->_cameraBurstAt = SDL_GetTicks();
		mode->_cameraBurst.unit = unit;
		std::copy(away, away + 3, mode->_cameraBurst.away);
		mode->_cameraBurst.burn = burn;
		mode->_cameraBurst.hot = burnsHot(type);
		mode->_cameraBurst.blast = !type->isDirect();
		mode->_burstSeen.insert(unit);
		// (and the blow's sound, played just after, stutters; see battleSoundPlayed)
		mode->_burstSoundAt = Options::fpsBurstSoundFreeze ? mode->_cameraBurstAt : 0;
	}
	// ... and a camera card showing them (a popped-up camera in the aliens' turn, say) holds its picture the same way.
	if (mode->_preview && mode->_preview->getVisible() && mode->_preview->getCameraUnit() == unit)
	{
		mode->_cardBurstUnit = unit;
		mode->_cardBurstAt = SDL_GetTicks();
	}
	// (where it burst: the middle of its body, for its own death blast, see blastPlaced)
	{
		const Position at = unit->getPosition();
		const Tile *tile = mode->_save->getTile(at);
		const int size = unit->getArmor()->getSize();
		mode->_burstMiddles[unit] = Position(at.x * 16 + 8 * size, at.y * 16 + 8 * size,
			at.z * 24 - (tile ? tile->getTerrainLevel() : 0) + unit->getFloatHeight() + unit->getHeight() / 2);
	}
	// Every view remembers the removal, so changing camera cannot bring the falling unit back; the camera cards' too (a
	// player, GitHub issue #291: a burst in 3DIso left "the first person minicamera version of enemy briefly standing, before
	// they fall over": a card drew the unit on through the game's fall). But 3DIso showing without its 3D effects, where no
	// pieces fly: the game's death plays on there, the unit fading out toward its burst's colour, its cry cut short with it
	// (a player, GitHub issue #300: "just so theres a placeholder when 3d doesn't work"; see FirstPersonView::fadeObliterated).
	const bool isoFades = !isoEffects && !mode->isActive() && mode->_isoView && mode->_isoView->getVisible();
	for (FirstPersonView *each : { mode->_view, mode->_isoView, mode->_preview, mode->_soldierCam, mode->_mapCamera })
	{
		if (!each) continue;
		if (each == mode->_isoView && isoFades && unit->getStatus() != STATUS_UNCONSCIOUS) each->fadeObliterated(unit, burn, burnsHot(type));
		else each->hideObliterated(unit);
	}
	if (unit->getStatus() == STATUS_UNCONSCIOUS)
	{
		// (out cold: its body on the floor, every part of a big unit's (a Reaper's four); one carried has none to burst)
		for (const BattleItem *item : *mode->_save->getItems())
		{
			if (item->getUnit() == unit && item->getTile())
			{
				view->obliterateBody(item, away, burn, burnsHot(type), !type->isDirect(), effects);
			}
		}
		return;
	}
	if (view->obliterateUnit(unit, away, burn, burnsHot(type), !type->isDirect(), effects)) mode->_burstSeen.insert(unit);
}

/**
 * Cosmetic impact for survivors and retained bodies. A normal kill keeps its fall and cry.
 * Use the strike direction for shots and the swing direction for melee.
 * @param state The battlescape screen.
 * @param unit The unit.
 * @param relative Where the hit met it, from its middle (see TileEngine::hitUnit).
 * @param type The hit's damage type.
 * @param striker Who struck (null: none).
 * @param weapon What they struck with (null: none).
 * @param melee A blow (else a round or a blast).
 */
void FirstPersonMode::unitObliteratedSoftly(BattlescapeState *state, BattleUnit *unit, const Position &relative, const RuleDamageType *type, BattleUnit *striker, const BattleItem *weapon, bool melee)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view || !unit || !type || !Options::fpsObliteration)
	{
		return;
	}
	const bool isoEffects = mode->isoShowsEffects();
	if (!mode->isActive() && !isoEffects)
	{
		return;
	}
	FirstPersonView *view = isoEffects ? mode->_isoView : mode->_view;
	// The way the hit went through it, across the map: a round's or a blow's from the striker's middle to its own (the line of
	// fire: the point a round met, from its middle, is the side it met, sideways for one that grazed it); a blast's from the
	// blast; else from the point it met to its middle; none from right under or over it (a blast at its feet): straight up.
	const int size = unit->getArmor()->getSize();
	float through[3] = { (float)-relative.x, (float)-relative.y, 0.0f };
	if (type->isDirect() && striker && striker != unit)
	{
		const Position from = striker->getPosition(), to = unit->getPosition();
		const int strikerSize = striker->getArmor()->getSize();
		through[0] = to.x * 16.0f + 8.0f * size - (from.x * 16.0f + 8.0f * strikerSize);
		through[1] = to.y * 16.0f + 8.0f * size - (from.y * 16.0f + 8.0f * strikerSize);
	}
	const float across = std::sqrt(through[0] * through[0] + through[1] * through[1]); // (not std::hypot: on floats that is hypotf, which asks for glibc 2.35)
	if (across < 0.5f)
	{
		through[0] = through[1] = 0.0f;
		through[2] = 1.0f;
	}
	else
	{
		through[0] /= across;
		through[1] /= across;
	}
	// A blow's line: down from over the hand's shoulder, a little inwards, for the swing in first person; else across the
	// blow, right to left. (The right of one looking along the blow, x east and y south: (-y, x).)
	const float right[2] = { -through[1], through[0] };
	float line[3] = { -right[0], -right[1], 0.0f };
	if (melee && mode->isActive() && striker && striker == mode->_trackedUnit)
	{
		const float side = mode->handOf(striker, weapon) == 1 ? -1.0f : 1.0f;
		line[0] = (float)(-side * MeleeUpright[0]) * right[0];
		line[1] = (float)(-side * MeleeUpright[0]) * right[1];
		line[2] = (float)MeleeUpright[1];
		const float length = std::sqrt(line[0] * line[0] + line[1] * line[1] + line[2] * line[2]);
		for (float &component : line) component /= length;
	}
	const FirstPersonView::SoftHit kind = !type->isDirect() ? FirstPersonView::SoftBlast : melee ? FirstPersonView::SoftCut
		: type->ResistType == DT_AP ? FirstPersonView::SoftPierce : FirstPersonView::SoftShot;
	view->softBurst(unit, relative, through, line, kind, 0, Options::fpsObliterationGore && impactSmokes(type));
}

/**
 * Setting "Kill feed": what took a unit's health to nothing (see FirstPerson::noteHealthDamage, FirstPerson::diedAsTurnBegan),
 * for the battle's feed (see FirstPersonKillFeed::noteCause).
 */
void FirstPersonMode::killFeedCause(BattlescapeState *state, const BattleUnit *unit, FirstPersonKillFeed::Cause cause)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (mode && mode->_killFeed && unit) mode->_killFeed->noteCause(unit->getId(), cause);
}

/**
 * Setting "Kill feed": a unit killed or knocked out (see FirstPerson::casualty), a row of the battle's feed (see
 * FirstPersonKillFeed::record).
 */
void FirstPersonMode::killFeedCasualty(BattlescapeState *state, const BattleUnit *attacker, const BattleUnit *victim, const std::string &weapon, bool stunned, bool terrainBlast)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (mode && mode->_killFeed && victim) mode->_killFeed->record(attacker, *victim, weapon, stunned, terrainBlast, mode->_save->getDebugMode());
}

/**
 * Setting "Obliteration": the game put a sprite of a blast on the map (ExplosionBState::init, see FirstPerson::blastPlaced). A
 * unit's own death blast (a Cyberdisc's), its body burst into its pieces, is shown in the 3D views round where it burst, the
 * middle of its body (see unitObliterated), not where the game sets it off, its first tile's north-west corner at that tile's
 * floor: one flying went off under the air it hung in, low down, a moment after its pieces flew (the owner: "show the game's
 * blast where it burst"; a player, GitHub issue #300). Only the look: its damage, where and when, and its sprites' timing are
 * the game's.
 * @param state The battlescape screen.
 * @param explosion The sprite put on the map.
 * @param selfDestructed The unit whose own death blast it is, else null.
 * @param center Where the game sets the blast off, voxels.
 */
void FirstPersonMode::blastPlaced(BattlescapeState *state, const Explosion *explosion, const BattleUnit *selfDestructed, const Position &center)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !explosion || !selfDestructed)
	{
		return;
	}
	const auto burst = mode->_burstMiddles.find(selfDestructed);
	if (burst == mode->_burstMiddles.end())
	{
		return;
	}
	const Position by = burst->second - center;
	for (FirstPersonView *each : { mode->_view, mode->_isoView, mode->_preview, mode->_soldierCam, mode->_mapCamera })
	{
		if (each) each->shiftExplosion(explosion, by);
	}
}

/**
 * A hit hurt a unit (TileEngine::hitUnit, see FirstPerson::armourChipped): a chip of it flies from where it was struck for every
 * 10 points the hit took off it, in the 3D view, or in 3DIso with its effects (see FirstPersonView::armourChips).
 * @param state The battlescape screen.
 * @param unit The unit hit.
 * @param damage What the hit took off it: its health's and its armour's points (the side struck).
 * @param relative Where it was struck from its middle, as the game gives it.
 * @param type The hit's damage type.
 */
void FirstPersonMode::armourChipped(BattlescapeState *state, const BattleUnit *unit, int damage, const Position &relative, const RuleDamageType *type)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view || !unit || !type || damage <= 0) return;
	const bool isoEffects = mode->isoShowsEffects();
	if (!mode->isActive() && !isoEffects) return;
	(isoEffects ? mode->_isoView : mode->_view)->armourChips(unit, damage, relative, type->isDirect());
}

/**
 * Setting "Obliteration": the death cry of a unit blown apart, in 3DIso without its 3D effects, fading out as the unit
 * does (see FirstPersonView::fadeObliterated): cut short mid cry, over what is left of the fade (ObliterationCryLeast at
 * least). Any other cry plays as ever.
 * @param state The battlescape screen.
 * @param unit The unit crying.
 * @param channel The channel it plays on (-1: none).
 */
void FirstPersonMode::deathCryPlayed(BattlescapeState *state, const BattleUnit *unit, int channel)
{
	const FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_isoView || !unit || channel < 0 || mode->isActive() || !mode->_isoView->getVisible() || mode->isoShowsEffects()) return;
	const int left = mode->_isoView->obliterationFadeLeft(unit);
	if (left < 0) return;
	Mix_FadeOutChannel(channel, std::max(left, ObliterationCryLeast));
	if (std::getenv("OXC3D_COMBAT_TRACE"))
	{
		Log(LOG_INFO) << "OpenXcom3D combat: death cry of unit " << unit->getId() << " fades out over " << std::max(left, ObliterationCryLeast) << " ms";
	}
}

/**
 * Setting "Obliteration": was this unit seen to burst into its pieces (see FirstPerson::deathCrySilenced)?
 */
bool FirstPersonMode::burstSeen(BattlescapeState *state, const BattleUnit *unit)
{
	const FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	return mode && unit && mode->_burstSeen.count(unit) != 0;
}

/**
 * Setting "Burst sound freeze" (a player, GitHub issue #291: "instead of playing sound of impact normally, play maybe the
 * first 100ms of it, before "freezing" audio (like if a computer freezes up mid playing audio) before muting at 700ms ...
 * ONLY trigger this audio when in first person"): the game played a battle sound (BattlescapeGame::playSound: a hit's, a
 * blast's, a blow's, a grenade's pin...) on a mixer channel. The first one after the soldier looked through burst in the
 * 3D view (see unitObliterated), in the same frame, is the blow's that burst them: the game deals a shot's, a blast's or a
 * blow's damage and then plays its sound (ExplosionBState::init, ProjectileFlyBState::pelletLands). It hangs as a frozen
 * computer's sound does (see FirstPersonSounds::freeze, BurstSoundLoop). The same sound started again within
 * PelletSoundWindow of the burst (the rest of a shotgun's pellets landing with it, as a volley's do) is stopped at once;
 * later, or another sound, plays as ever. Each is noted among the frame's sounds: the same sound of the volley that
 * landed before the burst stops with it, and the last is taken for a burst right after it (a round of a volley sounds
 * before it strikes: ProjectileFlyBState::landGroupRound; see settleBurstSound).
 * @param state The battlescape screen.
 * @param channel The channel it plays on (-1: none, sound muted or no channel free).
 */
void FirstPersonMode::battleSoundPlayed(BattlescapeState *state, int channel)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || channel < 0)
	{
		return;
	}
	const Uint32 now = SDL_GetTicks();
	if (mode->_cameraBurstAt && now - mode->_cameraBurstAt < PelletSoundWindow && mode->_sounds->cutRepeat(channel))
	{
		return;
	}
	if (mode->_burstSoundAt)
	{
		mode->freezeBurstSound(channel, now);
		return;
	}
	mode->_frameSounds.push_back(channel);
}

/**
 * Setting "Burst sound freeze": the sound of the blow that burst the soldier looked through, on its channel, stutters for
 * what is left of BurstSoundSilentAt since the burst, then stops (see FirstPersonSounds::freeze); the same sound started
 * earlier in the frame (the volley's pellets that landed before it) stops. No more awaited.
 * @param channel The channel it plays on.
 * @param now SDL ticks, in ms.
 */
void FirstPersonMode::freezeBurstSound(int channel, Uint32 now)
{
	const Uint32 since = now - _burstSoundAt;
	if (since < BurstSoundSilentAt)
	{
		_sounds->freeze(channel, BurstSoundLoop, BurstSoundSilentAt - since, _frameSounds);
	}
	_burstSoundAt = 0;
}

/**
 * Setting "Burst sound freeze", at the start of each frame (see think): a burst of the soldier looked through with no
 * sound after it in its frame had its blow sound before it (a round of a volley: ProjectileFlyBState::landGroupRound plays
 * the hit, then strikes): that, the frame's last battle sound, stutters now, a frame late, from its start. (One after the
 * burst is taken first: an earlier one may be the shot's own, a close shot fired and landing in one frame as the battle
 * catches up.) Then the frame's notes are done with. The stutter stops when the 3D view gives way (to the map, or 3DIso)
 * before its time, and is freed once it has stopped.
 * @param now SDL ticks, in ms.
 */
void FirstPersonMode::settleBurstSound(Uint32 now)
{
	if (_burstSoundAt && !_frameSounds.empty())
	{
		freezeBurstSound(_frameSounds.back(), now);
	}
	_burstSoundAt = 0;
	_frameSounds.clear();
	if (!isActive())
	{
		_sounds->stopFreeze();
	}
	_sounds->tidyFreeze();
}

/**
 * Setting "Obliteration": a blast destroyed an item lying on the floor (see FirstPerson::itemBlasted). A body (a corpse,
 * not one out cold: a blast that kills one beyond its overkill bursts it, see unitObliterated) bursts in the 3D view as a
 * unit does, outwards from where the blast went off (straight up for one under it); the game removes it as ever.
 * @param state The battlescape screen.
 * @param item The item.
 * @param center Where the blast went off, in voxels.
 * @param type The blast's damage type.
 * @param selfDestructed The unit whose own death blast it is (a Cyberdisc's), else null.
 */
void FirstPersonMode::itemBlasted(BattlescapeState *state, const BattleItem *item, const Position &center, const RuleDamageType *type, const BattleUnit *selfDestructed)
{
	FirstPersonMode *mode = state ? state->_firstPerson : nullptr;
	if (!mode || !mode->_view || !item || !Options::fpsObliteration || item->getRules()->getBattleType() != BT_CORPSE || !item->getTile()
		|| (item->getUnit() && item->getUnit()->getStatus() == STATUS_UNCONSCIOUS))
	{
		return;
	}
	// Where the blast reaches out from: the middle of the tile it went off on, as the game spreads it (TileEngine::explode,
	// from its tile's middle; a terrain explosion's point is its tile's north-west corner); a unit's own death blast from the
	// middle of all its tiles (the game sets it off at the north-west corner of its first tile, so every piece of a big
	// unit's body, all south-east of that corner, flew south-east: a player, GitHub issue #300, "Cyberdisk, and 2x2 exploding
	// units seem to always send explosive debris southeast").
	float from[2] = { (center.x / Position::TileXY) * 16.0f + 8.0f, (center.y / Position::TileXY) * 16.0f + 8.0f };
	if (selfDestructed && selfDestructed->getArmor())
	{
		const Position unitAt = selfDestructed->getPosition();
		const int size = selfDestructed->getArmor()->getSize();
		from[0] = unitAt.x * 16.0f + 8.0f * size;
		from[1] = unitAt.y * 16.0f + 8.0f * size;
	}
	const Position at = item->getTile()->getPosition();
	float away[3] = { at.x * 16.0f + 8.0f - from[0], at.y * 16.0f + 8.0f - from[1], 0.0f };
	const float across = std::sqrt(away[0] * away[0] + away[1] * away[1]); // (not std::hypot: on floats that is hypotf, which asks for glibc 2.35)
	if (across < 4.0f)
	{
		away[0] = away[1] = 0.0f;
		away[2] = 1.0f;
	}
	else
	{
		away[0] /= across;
		away[1] /= across;
		away[2] = ObliterationBlastRise;
	}
	const bool isoEffects = mode->isoShowsEffects();
	FirstPersonView *view = isoEffects ? mode->_isoView : mode->_view;
	view->obliterateBody(item, away, 0, burnsHot(type), true, mode->isActive() || isoEffects);
}

/**
 * Picks the target of the next round of an FPS-style shot, the moment the game fires it: along
 * the crosshair as it points now (the recoil of the rounds before has lifted it), spread at
 * random by the mode and the soldier (spreadFor), plus the bloom of the last rounds, which then
 * grows a little for the next one. The game rolls no accuracy for such a shot; it carries the
 * line on through this point and does the rest by its own rules (the line of fire, what it
 * hits, the damage).
 * @param action The shot being fired.
 * @param target Set to the target point, in voxels.
 */
void FirstPersonMode::freeAimTarget(const BattleAction &action, Position &target)
{
	BattleUnit *unit = action.actor;
	if (!unit)
	{
		return;
	}

	// The spread as a normal distribution: 95% of a 2D normal spread lies within 2.45 sigma.
	const double spreadDegrees = spreadFor(unit, action.type, action.dualWield) + _bloom;
	const double sigmaRadians = spreadDegrees / 2.45 * Pi / 180.0;

	// A random number from the standard normal distribution (the Box-Muller method), from the
	// game's own random number generator.
	auto gaussian = [] {
		const double uniform1 = std::max(1e-9, RNG::generate(0.0, 1.0)), uniform2 = RNG::generate(0.0, 1.0);
		return std::sqrt(-2.0 * std::log(uniform1)) * std::cos(2.0 * Pi * uniform2);
	};

	// This round's angles off the crosshair (radians, right and up), turned into the pixel of
	// the view they point through (the focal length in pixels comes from the field of view).
	const double angleX = gaussian() * sigmaRadians, angleY = gaussian() * sigmaRadians;
	// (VR with a right hand: off the weapon's barrel, from its muzzle, see vrRifleRay; the sky far along that line. A
	// unit's picture or body met there, setting "Realistic hitboxes": through the very point of it from the muzzle,
	// where the round leaves (see freeAimFrom), far beyond, as below.)
	if (vrRifleAims())
	{
		double origin[3], direction[3];
		vrRifleRay(std::tan(angleX), std::tan(angleY), origin, direction);
		Position hitVoxel;
		int hitType = V_EMPTY;
		double crossing[3];
		if (aimAlong(origin, direction, unit, hitVoxel, &hitType))
		{
			target = hitVoxel;
			if (hitType == V_UNIT && FirstPerson::lastExactCrossing(crossing))
			{
				const Position muzzle((int)std::floor(origin[0]), (int)std::floor(origin[1]), (int)std::floor(origin[2]));
				const double towards[3] = { crossing[0] - (muzzle.x + 0.5), crossing[1] - (muzzle.y + 0.5), crossing[2] - (muzzle.z + 0.5) };
				const double length = std::sqrt(towards[0] * towards[0] + towards[1] * towards[1] + towards[2] * towards[2]);
				if (length > 1.0)
				{
					const double reach = FreeAimRoundReach / length;
					target = muzzle + Position((int)std::lround(towards[0] * reach), (int)std::lround(towards[1] * reach), (int)std::lround(towards[2] * reach));
				}
			}
		}
		else
		{
			target = Position((int)(origin[0] + direction[0] * 1500), (int)(origin[1] + direction[1] * 1500), (int)(origin[2] + direction[2] * 1500));
		}
		_bloom = std::min(_bloom + (action.type == BA_AUTOSHOT ? 0.45 : 0.3), 3.0);
		return;
	}
	const int viewWidth = _view->getWidth(), viewHeight = _view->getHeight();
	const double focalPixels = (viewWidth / 2.0) / std::tan(fieldOfViewNow() * Pi / 360.0);
	const int pixelX = std::clamp((int)std::lround(viewWidth / 2.0 + std::tan(angleX) * focalPixels), 0, viewWidth - 1);
	const int pixelY = std::clamp((int)std::lround(viewHeight / 2.0 - std::tan(angleY) * focalPixels), 0, viewHeight - 1);

	// The round goes for whatever the game's line of fire meets through that pixel; with
	// nothing there (the sky), for a point far along the ray. A unit's picture met there (setting
	// "Realistic hitboxes"): through the very point of it, from where the round leaves (the
	// round's own line crosses the picture there, see FirstPerson::spriteHitAt), far beyond.
	Position hitVoxel;
	int hitType = V_EMPTY;
	double crossing[3];
	if (aimAt(pixelX, pixelY, unit, hitVoxel, &hitType))
	{
		target = hitVoxel;
		if (hitType == V_UNIT && FirstPerson::lastExactCrossing(crossing))
		{
			BattleAction round = action;
			const Position origin = _save->getTileEngine()->getOriginVoxel(round, _save->getTile(unit->getPosition()));
			const double towards[3] = { crossing[0] - (origin.x + 0.5), crossing[1] - (origin.y + 0.5), crossing[2] - (origin.z + 0.5) };
			const double length = std::sqrt(towards[0] * towards[0] + towards[1] * towards[1] + towards[2] * towards[2]);
			if (length > 1.0)
			{
				const double reach = FreeAimRoundReach / length;
				target = origin + Position((int)std::lround(towards[0] * reach), (int)std::lround(towards[1] * reach), (int)std::lround(towards[2] * reach));
			}
		}
	}
	else
	{
		double eye[3], rayDirection[3];
		_view->getEye(eye);
		_view->getRayDirection(pixelX + aimPixelShift(), pixelY + aimPixelShift(), rayDirection);
		target = Position((int)(eye[0] + rayDirection[0] * 1500), (int)(eye[1] + rayDirection[1] * 1500), (int)(eye[2] + rayDirection[2] * 1500));
	}

	// Each round blooms the spread for the next (more in auto), up to 3 degrees more.
	_bloom = std::min(_bloom + (action.type == BA_AUTOSHOT ? 0.45 : 0.3), 3.0);
}

/**
 * FPS-style recoil, every frame: each of our rounds lifts the view by the power of what it
 * fires (lasers barely, plasma a little more), with a little sideways jitter (not with the
 * setting "Recoil" off). After a pause in firing the view eases back down by as much as it
 * climbed, and the bloom fades.
 * @param unit The soldier being looked through (may be null).
 * @param elapsedSeconds Seconds since the last frame.
 */
void FirstPersonMode::updateRecoil(BattleUnit *unit, double elapsedSeconds)
{
	const Uint32 now = SDL_GetTicks();

	// A new round of ours left the muzzle (the view stamps each with the time it fired; with
	// dual wield, either gun's round counts).
	const Uint32 shotKey = _view->getOwnShotTick() ^ (_view->getPartnerShotTick() << 1);
	if (shotKey != _recoilShotSeen)
	{
		_recoilShotSeen = shotKey;
		BattleItem *weapon = unit ? activeWeapon(unit) : nullptr;
		if (!Options::fpsFaithfulTargeting && Options::fpsRecoil && weapon && weapon->getRules()->getBattleType() == BT_FIREARM)
		{
			// How hard it kicks: by the power of the loaded ammo (or of the gun, if it needs
			// none), less for beams, and less for single shots than for bursts.
			const BattleItem *ammo = weapon->getAmmoForSlot(0);
			const RuleItem *ammoRules = ammo ? ammo->getRules() : weapon->getRules();
			const RuleDamageType *damageType = ammoRules->getDamageType();
			const double damageFactor = damageType && damageType->ResistType == DT_LASER ? 0.4 : damageType && damageType->ResistType == DT_PLASMA ? 0.7 : 1.0;
			const double modeFactor = _fireMode == BA_AUTOSHOT ? 1.0 : _fireMode == BA_SNAPSHOT ? 0.8 : 0.6;
			const double climbDegrees = std::clamp(ammoRules->getPower() / 40.0, 0.4, 2.0) * damageFactor * modeFactor;

			// Lift the view (and jitter it sideways), remembering how far, to ease it back later.
			_view->rotate(RNG::generate(-0.35, 0.35) * climbDegrees, climbDegrees);
			_recoilDebt += climbDegrees;
			_lastRecoil = now;
		}
	}

	// 180 ms after the last kick: the view sinks back at up to 9 degrees a second, and the
	// bloom fades at 5 degrees a second.
	if (now - _lastRecoil > 180)
	{
		if (_recoilDebt > 0.0)
		{
			const double easeDegrees = std::min(_recoilDebt, 9.0 * elapsedSeconds);
			_view->rotate(0.0, -easeDegrees);
			_recoilDebt -= easeDegrees;
		}
		_bloom = std::max(0.0, _bloom - 5.0 * elapsedSeconds);
	}
}

/**
 * Draws an X-COM style crosshair for a fire mode onto the crosshair surface (CrosshairSize
 * pixels square), each point with a dark outline so it reads on any background:
 * snap = an open cross, aimed = a scope ring, auto = brackets with one dot per round of the
 * burst, throw = an arc onto a landing ring, launcher = a diamond, melee = claw marks,
 * psi = rings, items used from their menu = a box.
 * @param mode The fire mode (anything else: a small plus).
 * @param shots Rounds in an auto burst (dots under the brackets, at most six).
 * @param color Palette colour of the crosshair.
 * @param shadow Palette colour of its outline.
 * @param hitMark 0 none, 1 a hit, 2 a kill: ticks on the diagonals; 3 a strike that did no harm:
 *        a little blue shield to the lower left.
 * @param hitColor Palette colour of those ticks.
 * @param doorMark A door under the crosshair: a little green door to the left.
 */
void FirstPersonMode::drawCrosshair(BattleActionType mode, int shots, Uint8 color, Uint8 shadow, int hitMark, Uint8 hitColor, bool doorMark)
{
	// The shapes are collected as points first (relative to the centre), so the outline can go
	// under all of them before the colour goes on top.
	const int centre = CrosshairSize / 2;
	std::vector<std::pair<int, int>> points;
	auto dot = [&](int x, int y) { points.push_back({ centre + x, centre + y }); };

	// A straight line between two points, pixel by pixel (Bresenham's line algorithm).
	auto line = [&](int x0, int y0, int x1, int y1) {
		const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), stepX = x0 < x1 ? 1 : -1, stepY = y0 < y1 ? 1 : -1;
		int error = dx + dy;
		while (true)
		{
			dot(x0, y0);
			if (x0 == x1 && y0 == y1) break;
			const int doubledError = 2 * error;
			if (doubledError >= dy) { error += dy; x0 += stepX; }
			if (doubledError <= dx) { error += dx; y0 += stepY; }
		}
	};

	// A dotted circle: a point every 4 degrees, of which only every n-th one is kept.
	auto circle = [&](int radius, int every) {
		int dotIndex = 0;
		for (int degrees = 0; degrees < 360; degrees += 4)
		{
			if (dotIndex++ % every) continue;
			dot((int)std::lround(radius * std::cos(degrees * Pi / 180.0)), (int)std::lround(radius * std::sin(degrees * Pi / 180.0)));
		}
	};

	// The shape of each fire mode, in pixels from the centre (y down).
	switch (mode)
	{
	case BA_SNAPSHOT:
		// An open cross with a centre dot.
		line(-9, 0, -4, 0); line(4, 0, 9, 0); line(0, -9, 0, -4); line(0, 4, 0, 9);
		dot(0, 0);
		break;
	case BA_AIMEDSHOT:
		// A scope: a ring with longer cross hairs through it.
		circle(9, 1);
		line(-12, 0, -5, 0); line(5, 0, 12, 0); line(0, -12, 0, -5); line(0, 5, 0, 12);
		dot(0, 0);
		break;
	case BA_AUTOSHOT:
	{
		// Brackets left and right, a small cross, and under it a 2x2 dot per round of the
		// burst, centred.
		line(-10, -5, -10, 5); line(-10, -5, -8, -5); line(-10, 5, -8, 5);
		line(10, -5, 10, 5); line(10, -5, 8, -5); line(10, 5, 8, 5);
		line(-3, 0, 3, 0); line(0, -3, 0, 3);
		const int rounds = std::clamp(shots, 1, 6);
		for (int roundIndex = 0; roundIndex < rounds; ++roundIndex)
		{
			const int x = roundIndex * 4 - (rounds - 1) * 2;
			dot(x, 9); dot(x + 1, 9); dot(x, 10); dot(x + 1, 10);
		}
		break;
	}
	case BA_THROW:
		// A dotted arc (a parabola) coming down onto a small landing ring.
		for (int x = -12; x <= 12; x += 3)
		{
			dot(x, -8 + (x * x) / 18);
		}
		circle(4, 1);
		dot(0, 0);
		break;
	case BA_LAUNCH:
		// A diamond with a small cross.
		line(0, -10, 10, 0); line(10, 0, 0, 10); line(0, 10, -10, 0); line(-10, 0, 0, -10);
		line(-2, 0, 2, 0); line(0, -2, 0, 2);
		break;
	case BA_HIT:
		// Three slanted claw marks.
		line(-9, -6, -5, 6); line(-2, -8, 2, 8); line(5, -6, 9, 6);
		break;
	case BA_PANIC:
	case BA_MINDCONTROL:
		// Psi: three dotted rings spreading out.
		circle(4, 2); circle(9, 2); circle(14, 3);
		dot(0, 0);
		break;
	case BA_USE:
	case BA_PRIME:
	case BA_UNPRIME:
		// An item used from its menu (or switched off): a box.
		line(-5, -5, 5, -5); line(5, -5, 5, 5); line(5, 5, -5, 5); line(-5, 5, -5, -5);
		dot(0, 0);
		break;
	default:
		// Nothing to fire: a small plus.
		dot(0, 0); dot(-1, 0); dot(1, 0); dot(0, -1); dot(0, 1);
		break;
	}

	// The hitmarker: four ticks on the diagonals (white for a hit; for a kill red, and longer).
	// The points from here on get the hit colour.
	const size_t modePoints = points.size();
	if (hitMark == 1 || hitMark == 2)
	{
		const int tickInner = hitMark == 2 ? 6 : 7, tickOuter = hitMark == 2 ? 12 : 10;
		line(-tickInner, -tickInner, -tickOuter, -tickOuter); line(tickInner, -tickInner, tickOuter, -tickOuter);
		line(-tickInner, tickInner, -tickOuter, tickOuter); line(tickInner, tickInner, tickOuter, tickOuter);
	}

	// Draw: first a dark 3x3 block behind every point (the outline), then the points in colour.
	_crosshair->clear();
	for (const auto &point : points)
	{
		for (int offsetY = -1; offsetY <= 1; ++offsetY)
			for (int offsetX = -1; offsetX <= 1; ++offsetX)
				_crosshair->setPixel(point.first + offsetX, point.second + offsetY, shadow);
	}
	for (size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex)
	{
		_crosshair->setPixel(points[pointIndex].first, points[pointIndex].second, pointIndex < modePoints ? color : hitColor);
	}

	// Little pictures beside it, their outlines in the crosshair's own: a strike that did no harm, a
	// blue shield to the lower left (see NoHarmShield); a door under the crosshair, a green door to
	// the left (see DoorMark).
	auto drawMark = [&](const char *const rows[9], int left, int top, Uint8 fill, Uint8 light)
	{
		for (int row = 0; row < 9; ++row)
			for (int column = 0; rows[row][column]; ++column)
			{
				const char cell = rows[row][column];
				if (cell == '.') continue;
				_crosshair->setPixel(centre + left + column, centre + top + row, cell == 'O' ? shadow : cell == 'L' ? light : fill);
			}
	};
	const SDL_Color *palette = _crosshair->getPalette();
	if (hitMark == 3)
	{
		drawMark(NoHarmShield, NoHarmShieldX, NoHarmShieldY, nearestColor(palette, NoHarmShieldRed, NoHarmShieldGreen, NoHarmShieldBlue),
			nearestColor(palette, NoHarmShieldLightRed, NoHarmShieldLightGreen, NoHarmShieldLightBlue));
	}
	if (doorMark)
	{
		drawMark(DoorMark, DoorMarkX, DoorMarkY, nearestColor(palette, DoorMarkRed, DoorMarkGreen, DoorMarkBlue),
			nearestColor(palette, DoorMarkLightRed, DoorMarkLightGreen, DoorMarkLightBlue));
	}
}

/**
 * Is a door under the crosshair: the wall the crosshair's ray meets first (see updateAim) a door,
 * a swinging one or a UFO's, that the player has seen (an unexplored wall is only a shape, see
 * FirstPersonView::shadeHit)? For the little green door beside the crosshair (GitHub issue #97).
 */
bool FirstPersonMode::doorUnderCrosshair() const
{
	if (!_aimHitsSomething || (_aimVoxelType != V_WESTWALL && _aimVoxelType != V_NORTHWALL))
	{
		return false;
	}
	const TilePart wall = _aimVoxelType == V_WESTWALL ? O_WESTWALL : O_NORTHWALL;
	const Tile *tile = _save->getTile(_aimVoxel.toTile());
	return tile && (tile->isDoor(wall) || tile->isUfoDoor(wall)) && (tile->isDiscovered(wall) || _save->getDebugMode());
}

/**
 * A mod's own name for one of an item's actions (a player's report: X-Com Files' XM29 calls its
 * aimed shot "Launch Missile", and the crosshair said AIMED; "for clarity" the crosshair keeps
 * the mod's name). The names the game's action menu shows: a shot's or a blow's (confAimed,
 * confSnap, confAuto, confMelee: name), a medi-kit's, a psi-amp's or scanner's use, priming and
 * unpriming. Only one the mod set counts, not the game's own default (STR_AIMED_SHOT and the
 * like), which the crosshair's short names (AIMED, SNAP) stand for; in capitals, as those are.
 * @param rules The item.
 * @param mode The action.
 * @return The name in capitals ("LAUNCH MISSILE", "QUICKBURST"), or empty when it keeps the game's.
 */
std::string FirstPersonMode::renamedAction(const RuleItem *rules, BattleActionType mode) const
{
	// The mod's name for the action, against the game's default for it.
	auto setByMod = [](const std::string &name, const char *gameDefault) { return name != gameDefault ? name : std::string(); };
	std::string name;
	switch (mode)
	{
	case BA_AIMEDSHOT: name = setByMod(rules->getConfigAimed()->name, "STR_AIMED_SHOT"); break;
	case BA_SNAPSHOT: name = setByMod(rules->getConfigSnap()->name, "STR_SNAP_SHOT"); break;
	case BA_AUTOSHOT: name = setByMod(rules->getConfigAuto()->name, "STR_AUTO_SHOT"); break;
	case BA_HIT: name = rules->getConfigMelee()->name; break; // (none by default: the game says Hit or Stun)
	case BA_USE: name = rules->getBattleType() == BT_MEDIKIT ? setByMod(rules->getMedikitActionName(), "STR_USE_MEDI_KIT") : rules->getPsiAttackName(); break;
	case BA_PRIME: name = setByMod(rules->getPrimeActionName(), "STR_PRIME_GRENADE"); break;
	case BA_UNPRIME: name = rules->getUnprimeActionName(); break;
	default: break;
	}
	if (name.empty())
	{
		return name;
	}
	std::string text = _state->tr(name);
	Unicode::upperCase(text);
	return text;
}

// Shared by the crosshair and the command wheel. Use the actual target
// and the mod's range and visibility rules for this mode.
int FirstPersonMode::previewAccuracy(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, bool paired, bool &penalized)
{
	const RuleItem *rules = weapon->getRules();
	penalized = false;
	const BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(mode, unit, weapon);
	int accuracy = BattleUnit::getFiringAccuracy(attack, _game->getMod());
	if (paired) accuracy = (int)(accuracy * FirstPerson::DualWieldAccuracy); // (before the range dropoff, as the shot does)
	const int distanceSq = unit->distance3dToPositionSq(_aimVoxel.toTile());
	const int distance = (int)std::ceil(std::sqrt((double)distanceSq)); // in tiles
	int upperLimit, lowerLimit;
	const int dropoff = rules->calculateLimits(upperLimit, lowerLimit, _save->getDepth(), mode);
	if (distance > upperLimit) { accuracy -= (distance - upperLimit) * dropoff; penalized = true; }
	else if (distance < lowerLimit) { accuracy -= (lowerLimit - distance) * dropoff; penalized = true; }
	// A mod may cut the accuracy of a shot at what the soldier can't see to a share of it
	// (noLOSAccuracyPenalty, in percent; -1 for none), as the shot and the cursor do.
	const int noSightPenalty = rules->getNoLOSAccuracyPenalty(_game->getMod());
	if (noSightPenalty != -1 && !aimedTileInSight(unit, weapon, mode, _aimVoxel.toTile()))
	{
		accuracy = accuracy * noSightPenalty / 100;
		penalized = true;
	}
	const bool outOfRange = mode == BA_THROW ? rules->isOutOfThrowRange(distanceSq, _save->getDepth()) : rules->isOutOfRange(distanceSq);
	return outOfRange ? 0 : std::max(0, accuracy);
}

/**
 * Updates the crosshair and the two lines under it, every frame: the mode's name (with the
 * burst size), then the hit chance at what's under the crosshair and the time unit cost.
 * The hit chance is worked out as the game's own isometric cursor does it (the game's firing
 * accuracy, then its range dropoff, a mod's penalty for a target out of the soldier's line of
 * sight, and its maximum range), so the two agree; a melee blow's as the game's action menu
 * shows it (the map has no cursor for a blow). The
 * crosshair is yellow when the soldier can do it, red when he can't (time units, ammo, range),
 * purple for psi, and grey when it's not his move. Under it the accuracy line (in FPS style
 * the spread, instead of odds).
 * @param unit The soldier being looked through (may be null).
 * @param playerTurn It's the player's turn (otherwise only a plain crosshair).
 */
void FirstPersonMode::updateCrosshair(BattleUnit *unit, bool playerTurn)
{
	// Shown only in the 3D view, and not in a clean view (the hide HUD key's third step): the
	// crosshair with its setting, the lines with the "Shot info" setting in the player's turn
	// (with or without the crosshair). Combat sounds are handled separately by updateHitSounds().
	const bool show = isActive() && !hudClean();
	_crosshair->setVisible(show && Options::fpsCrosshair);
	if (!show) _accuracyLine->setVisible(false); // (else shown below, with a reach)
	_txtMode->setVisible(show && Options::fpsCrosshairInfo && playerTurn);
	_txtShot->setVisible(show && Options::fpsCrosshairInfo && playerTurn);
	_txtCosts->setVisible(show && Options::fpsCrosshairInfo && Options::fpsCrosshairCosts && playerTurn);
	_txtDamage->setVisible(show && Options::fpsCrosshairInfo && Options::fpsCrosshairDamage && playerTurn);
	// The rangefinder (GitHub issue #139; setting "Rangefinder"): in the player's turn with its setting, or while its
	// key is held (then whatever the settings, in the aliens' turn too; the digital kind with the setting off).
	const bool rangeHeld = isKeyHeld(Options::keyFpsRange) && !gameModifierHeld();
	const bool rangeShown = show && unit && ((Options::fpsRangefinder != 0 && playerTurn) || rangeHeld);
	const bool rangeAnalogue = rangeShown && Options::fpsRangefinder == 2;
	_txtRange->setVisible(rangeShown && !rangeAnalogue);
	// "OFF": the laser shown ends away from the point under the crosshair (see updateTrajectory).
	_txtAimOff->setVisible(show && playerTurn && (_laserAway || _laserRefused));
	_txtFriendlyFire->setVisible(show && playerTurn && unit && _friendlyFire && Options::fpsFriendlyFireWarning);
	_rangeScale->setVisible(rangeAnalogue);
	for (Text *mark : _rangeMarks) mark->setVisible(rangeAnalogue);
	if (!show)
	{
		return;
	}
	// The lines sit right of the crosshair's middle; without the crosshair they move down a
	// little, under where a pointed unit's name shows, so the middle of the view stays clear.
	const int centreX = _crosshair->getX() + CrosshairSize / 2, centreY = _crosshair->getY() + CrosshairSize / 2;
	const int linesTop = Options::fpsCrosshair ? centreY - 9 : centreY + 22;
	_txtMode->setX(centreX + 14);
	_txtMode->setY(linesTop);
	_txtShot->setX(centreX + 14);
	_txtShot->setY(linesTop + 10);
	_txtDamage->setX(centreX + 14);
	_txtDamage->setY(linesTop + 20);
	_txtCosts->setX(centreX + 14); // (its line: below, once the damage line is known)
	_txtRange->setX(centreX - 14 - _txtRange->getWidth()); // (left of the crosshair, on the hit chance's row)
	_txtRange->setY(linesTop + 10);
	_txtAimOff->setX(centreX - 14 - _txtAimOff->getWidth()); // (left of the crosshair, on the fire mode's row)
	_txtAimOff->setY(linesTop);
	if (_txtFriendlyFire->getVisible())
	{
		_txtFriendlyFire->setX(centreX - 16 - _txtFriendlyFire->getWidth());
		_txtFriendlyFire->setY(centreY - 20);
		_txtFriendlyFire->setColor(textColor(_view->getPalette(), 86, 174, 255));
	}

	// The colours, picked from the current palette: plain ones for the crosshair, and text
	// colour groups for the lines.
	const SDL_Color *palette = _view->getPalette();
	const Uint8 yellow = nearestColor(palette, 255, 216, 64), red = nearestColor(palette, 232, 56, 40);
	const Uint8 grey = nearestColor(palette, 150, 150, 150), shadow = nearestColor(palette, 8, 8, 8), psi = nearestColor(palette, 200, 120, 255);
	const Uint8 yellowText = textColor(palette, 255, 216, 64), redText = textColor(palette, 240, 70, 50);
	const Uint8 greyText = textColor(palette, 170, 170, 170), psiText = textColor(palette, 200, 120, 255), greenText = textColor(palette, 130, 230, 100);

	// The range: from the unit to the tile under the crosshair, in tiles, counted as the game counts a shot's range (the
	// hit chance's dropoff, a weapon's reach); a dash at the sky.
	if (_txtAimOff->getVisible())
	{
		const std::string offText = _state->tr(_laserRefused ? "STR_FPS_AIM_BLOCKED" : "STR_FPS_AIM_OFF");
		if (_txtAimOff->getText() != offText) _txtAimOff->setText(offText);
		_txtAimOff->setColor(redText);
	}
	if (_txtRange->getVisible())
	{
		const int range = _aimHitsSomething ? (int)std::ceil(std::sqrt((double)unit->distance3dToPositionSq(_aimVoxel.toTile()))) : -1;
		const std::string rangeText = _state->tr("STR_FPS_RANGE").arg(range < 0 ? std::string("-") : std::to_string(range));
		if (_txtRange->getText() != rangeText) _txtRange->setText(rangeText);
		_txtRange->setColor(yellowText);
	}
	// The analogue kind: the scale left of the crosshair, its curve as high over its line at each mark as a
	// unit RangeSubjectVoxels tall (a standing soldier, at the setting "Unit size") shows that many tiles away. Its five
	// marks are the ladder's first whose heights fit the scale through the lens not zoomed in; zoomed in (the owner:
	// "analogue should enlarge"), the marks stay and the curve grows with the picture, upwards from the line, so it
	// reads true at any magnification.
	if (rangeAnalogue)
	{
		static const int ladder[] = { 2, 3, 4, 6, 8, 10, 12, 15, 20, 30, 40, 60, 80, 120 };
		const int ladderCount = (int)(sizeof(ladder) / sizeof(ladder[0]));
		const double subject = RangeSubjectVoxels * RangeVoxelRise * (std::clamp(Options::fpsUnitSize, 80, 100) / 100.0) / Position::TileXY; // the subject's height, in tiles
		const double plainFocal = (canvasWidth() / 2.0) / std::tan(std::clamp(Options::fpsFieldOfView, 50, 110) * Pi / 360.0); // (the scale is drawn on the canvas)
		const double focalPixels = (canvasWidth() / 2.0) / std::tan(fieldOfViewNow() * Pi / 360.0);
		const double tilePixels = focalPixels * subject; // how high the subject shows a tile away, now
		int first = 0;
		while (first + 5 < ladderCount && plainFocal * subject / ladder[first] > _rangeScaleHeight) ++first;
		// Left of the crosshair, beside it (the owner: "to the left of normal reticle"): the line keeps its place, three
		// quarters of the curve's height not zoomed in below the crosshair's middle; the surface reaches up from there.
		_rangeScale->setX(centreX - RangeScaleGap - _rangeScaleWidth);
		_rangeScale->setY(centreY + _rangeScaleHeight * 3 / 4 - (_rangeScale->getHeight() - 4));
		const Uint64 scaleKey = (Uint64)std::lround(tilePixels * 16.0) | ((Uint64)first << 32) | ((Uint64)yellow << 40) | ((Uint64)shadow << 48);
		if (scaleKey != _rangeScaleDrawnFor)
		{
			_rangeScaleDrawnFor = scaleKey;
			drawRangeScale(ladder + first, tilePixels, yellow, shadow);
		}
		for (Text *mark : _rangeMarks) mark->setColor(yellowText);
	}

	// The weapon: the one in hand, or the item of an action picked from a menu that's being
	// aimed now.
	BattleItem *weapon = (playerTurn && unit) ? activeWeapon(unit) : nullptr;
	if (playerTurn && unit)
	{
		const BattleAction *action = _state->_battleGame->getCurrentAction();
		if (action->targeting && action->actor == unit && action->weapon)
		{
			weapon = action->weapon;
		}
	}
	const BattleActionType mode = (playerTurn && weapon) ? _fireMode : BA_NONE;
	int shots = 1;
	Uint8 color = grey;
	std::string modeText, shotText, costText, damageText;
	int timeCost = -1;
	int damageColor = -1;
	int lineAccuracy = -1; // the hit chance worked out for the shot (percent), for the accuracy line
	bool dual = false, inTurn = false, volley = false, eachFull = false; // both guns fire (dual wield); an arcing pair, gun after gun, each at full accuracy and its own cost (see fire); a volley (setting "Akimbo volley")
	if (weapon && mode != BA_NONE && unit)
	{
		const RuleItem *rules = weapon->getRules();
		if (mode == BA_AUTOSHOT) shots = rules->getConfigAuto()->shots;

		// Can he do it: the game's own cost in time units (Doom mode never runs out), and for
		// a shot, ammo loaded if the weapon needs any.
		const BattleActionCost cost(mode, unit, weapon);
		bool canFire = doomModeOn() || cost.Time <= unit->getTimeUnits();
		if (isShot(mode) || mode == BA_LAUNCH)
		{
			canFire = canFire && (!weapon->needsAmmoForAction(mode) || weapon->getAmmoForAction(mode));
		}

		// Dual wield: the other hand's gun joins in if it can fire along (dualPartner: a fitting
		// mode, loaded) and there's time for both (the more expensive gun's shot and a tenth more;
		// an arcing pair each its own: see dualWieldCharge); otherwise the chosen gun fires alone,
		// at full accuracy, as fire() decides too.
		BattleActionType offMode = BA_NONE;
		int offTime = 0, offShots = 0;
		RuleItemUseCost offCost; // (the other gun's whole cost, for the line of other costs)
		if (BattleItem *otherWeapon = canFire ? dualPartner(unit, weapon, mode, offMode) : nullptr)
		{
			const bool arcingPair = firesInTurn(weapon, mode, otherWeapon, offMode);
			offCost = BattleActionCost(offMode, unit, otherWeapon);
			offTime = offCost.Time;
			if (!arcingPair) offTime = FirstPerson::dualWieldCharge(cost.Time, offTime);
			dual = doomModeOn() || cost.Time + offTime <= unit->getTimeUnits();
			inTurn = dual && arcingPair;
			volley = dual && !arcingPair && Options::fpsAkimboVolley;
			eachFull = dual && arcingPair;
			offShots = otherWeapon->getActionConf(offMode)->shots;
		}

		// The hit chance at what's under the crosshair, for shots and throws (not in FPS style:
		// no odds there, the accuracy line shows the spread). As the game's isometric cursor works it out
		// (Map.cpp): the soldier's firing accuracy with this weapon and mode, less the dropoff
		// per tile beyond the weapon's aim range or short of its minimum range (then shown
		// yellow); zero (red) beyond its maximum range.
		std::ostringstream shotInfo;
		int accuracy = -1;
		Uint8 accuracyColor = greenText;
		// (A straight shot has one on the open sky too, at the point of air the shot aims at, see aimAt.)
		if ((isShot(mode) || mode == BA_THROW) && (_aimHitsSomething || (isShot(mode) && !weapon->getArcingShot(mode))) && !freeAimOn(mode))
		{
			bool penalized = false;
			accuracy = previewAccuracy(unit, weapon, mode, dual && !eachFull, penalized);
			if (penalized) accuracyColor = yellowText;
			if (accuracy <= 0)
			{
				accuracyColor = redText;
				canFire = false;
			}
			shotInfo << accuracy << "%  ";
			lineAccuracy = accuracy;
		}
		// A melee blow's hit chance (a player, GitHub issue #106: guns showed theirs, melee none): the
		// soldier's melee accuracy with this weapon, as the game's action menu shows it for the blow
		// (ActionMenuState, "Acc>"), in either targeting style (a blow always rolls the game's
		// accuracy); red at nothing.
		else if (mode == BA_HIT)
		{
			const BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(mode, unit, weapon);
			accuracy = std::max(0, BattleUnit::getFiringAccuracy(attack, _game->getMod()));
			if (accuracy == 0) accuracyColor = redText;
			shotInfo << accuracy << "%  ";
		}

		// Then the time units it costs (both guns' with dual wield).
		timeCost = cost.Time + (dual ? offTime : 0);
		shotInfo << timeCost << std::string(_state->tr("STR_FPS_TU"));
		shotText = shotInfo.str();

		// Under it, the damage range (setting "Shot damage", see shotDamage).
		if (Options::fpsCrosshairDamage)
		{
			damageText = shotDamage(unit, weapon, mode, damageColor);
		}

		// Under it, the action's other costs (a player: "an energy cost per action if applicable,
		// as well as any other costs (health, stun, morale, whatever)"; setting "Expanded
		// crosshair info"): energy, health, stun, morale and mana, those it has, "EN 6  MP 4"
		// (a gain, a mod's negative cost, with a plus). Both guns' with dual wield, as the game
		// charges them: energy like the time units (the other gun the rest of the pair's, or its
		// own in full for a pair firing in turn), the rest each gun's own. One the soldier can't
		// pay, by the game's own check (BattleActionCost::haveTU: health must stay above the cost,
		// and above the stun with it), goes red, and the action can't be done.
		if (Options::fpsCrosshairCosts)
		{
			const int energy = cost.Energy + (dual ? (eachFull ? offCost.Energy : FirstPerson::dualWieldCharge(cost.Energy, offCost.Energy)) : 0);
			const int health = cost.Health + (dual ? offCost.Health : 0), stun = cost.Stun + (dual ? offCost.Stun : 0);
			const int morale = cost.Morale + (dual ? offCost.Morale : 0), mana = cost.Mana + (dual ? offCost.Mana : 0);
			const struct { int amount; bool short_; const char *label; } costs[] = {
				{ energy, unit->getEnergy() < energy, "STR_FPS_COST_ENERGY" },
				{ health, health > 0 && unit->getHealth() <= health, "STR_FPS_COST_HEALTH" },
				{ stun, stun > 0 && unit->getHealth() - unit->getStunlevel() <= stun + health, "STR_FPS_COST_STUN" },
				{ morale, unit->getMorale() < morale, "STR_FPS_COST_MORALE" },
				{ mana, unit->getMana() < mana, "STR_FPS_COST_MANA" } };
			for (const auto &entry : costs)
			{
				if (entry.amount == 0) continue;
				if (!costText.empty()) costText += "  ";
				const std::string amount = std::string(_state->tr(entry.label)) + " " + (entry.amount < 0 ? "+" + std::to_string(-entry.amount) : std::to_string(entry.amount));
				costText += entry.short_ ? Unicode::TOK_COLOR_FLIP + amount + Unicode::TOK_COLOR_FLIP : amount;
				canFire = canFire && !entry.short_;
			}
		}

		// The mode's name. FPS style: auto says to hold the trigger; otherwise auto shows its number
		// of rounds (both guns' with dual wield).
		// "DUAL" (a volley: "VOLLEY"; an arcing pair: "IN TURN") goes in front with dual wield.
		static const struct { BattleActionType mode; const char *name; } modeNames[] = {
			{ BA_SNAPSHOT, "STR_FPS_MODE_SNAP" }, { BA_AIMEDSHOT, "STR_FPS_MODE_AIMED" }, { BA_AUTOSHOT, "STR_FPS_MODE_AUTO" },
			{ BA_THROW, "STR_FPS_MODE_THROW" }, { BA_LAUNCH, "STR_FPS_MODE_LAUNCH" }, { BA_HIT, "STR_FPS_MODE_MELEE" },
			{ BA_PANIC, "STR_FPS_MODE_PANIC" }, { BA_MINDCONTROL, "STR_FPS_MODE_MIND_CONTROL" }, { BA_USE, "STR_FPS_MODE_USE" },
			{ BA_PRIME, "STR_FPS_MODE_PRIME" }, { BA_UNPRIME, "STR_FPS_MODE_UNPRIME" } };
		for (const auto &entry : modeNames)
		{
			if (entry.mode == mode) modeText = _state->tr(entry.name);
		}
		// A mode the mod renamed reads as the game's action menu has it: "LAUNCH MISSILE".
		const std::string renamed = renamedAction(rules, mode);
		if (!renamed.empty())
		{
			modeText = renamed;
		}
		// A spray burst being marked: "SPRAY 1/2", the points marked of the weapon's number.
		const BattleAction *gameAction = _state->_battleGame->getCurrentAction();
		if (gameAction->sprayTargeting && gameAction->actor == unit && gameAction->weapon == weapon)
		{
			modeText = _state->tr("STR_FPS_MODE_SPRAY").arg((int)gameAction->waypoints.size()).arg(weapon->getRules()->getSprayWaypoints());
		}
		// A guided missile being aimed (its waypoints placed on the map, the view back in 3D
		// meanwhile): "WAYPOINTS 3/9", those placed of the most the game takes (the launcher's
		// or its ammo's rules, see startMapAim), "WAYPOINTS 3/UNLIMITED" with no cap (-1).
		if (mode == BA_LAUNCH && gameAction->targeting && gameAction->type == BA_LAUNCH && gameAction->actor == unit && gameAction->weapon == weapon)
		{
			const int placed = (int)gameAction->waypoints.size(), most = weapon->getCurrentWaypoints();
			modeText = most < 0 ? _state->tr("STR_FPS_MODE_WAYPOINTS_UNLIMITED").arg(placed) : _state->tr("STR_FPS_MODE_WAYPOINTS").arg(placed).arg(most);
		}
		// Doom real-time grenades primed on throw: PRIME sets the fuse for every grenade, "FUSE 3s".
		if (mode == BA_PRIME && doomModeOn() && Options::fpsDoomPrimeOnThrow && timedGrenade(weapon))
		{
			modeText = _state->tr("STR_FPS_DOOM_FUSE").arg(std::clamp(Options::fpsDoomGrenadeFuse, 1, FirstPerson::DoomFuseMaxSeconds));
		}
		// A medi-kit names its patient: "USE: Fred", "USE: SELF" (see medikitPatient); with
		// none, it can't be used.
		if (mode == BA_USE && rules->getBattleType() == BT_MEDIKIT)
		{
			const BattleUnit *patient = medikitPatient(unit, weapon).patient;
			modeText += ": " + (patient == unit ? std::string(_state->tr("STR_FPS_MEDIKIT_SELF")) : patient ? unitLabel(patient) : std::string("-"));
			canFire = canFire && patient;
		}
		if (mode == BA_AUTOSHOT)
		{
			modeText += freeAimOn(mode) ? std::string(" ") + std::string(_state->tr("STR_FPS_HOLD")) : " x" + std::to_string(shots + (dual ? offShots : 0)); // (both guns' rounds)
		}
		if (dual)
		{
			modeText = std::string(_state->tr(inTurn ? "STR_FPS_IN_TURN" : volley ? "STR_FPS_VOLLEY" : "STR_FPS_DUAL")) + " " + modeText;
		}

		// Colours: red if he can't, purple for psi, yellow otherwise; all grey while he can't
		// act (it's not his move, the game is busy). The hit chance keeps its own colour
		// (green, yellow with dropoff) while the shot can be taken.
		color = !canFire ? red : (mode == BA_PANIC || mode == BA_MINDCONTROL) ? psi : yellow;
		Uint8 labelColor = !canFire ? redText : (mode == BA_PANIC || mode == BA_MINDCONTROL) ? psiText : yellowText;
		if (!canAct())
		{
			color = grey;
			labelColor = greyText;
		}
		_txtMode->setColor(labelColor);
		_txtShot->setColor(accuracy >= 0 && canFire ? accuracyColor : labelColor);
		_txtCosts->setColor(canAct() ? yellowText : greyText);
		_txtCosts->setSecondaryColor(canAct() ? redText : greyText);
		const Uint8 damageTextColor = damageColor < 0 || !canAct() ? greyText : (Uint8)damageColor;
		if (_txtDamage->getColor() != damageTextColor) _txtDamage->setColor(damageTextColor);
	}
	if (feedShown() && Options::fpsFeedMiniHud)
		updateFeedHand(unit, weapon, mode, modeText, timeCost);
	_txtMode->setText(modeText);
	_txtShot->setText(shotText);
	if (_txtCosts->getText() != costText) _txtCosts->setText(costText);
	if (_txtDamage->getText() != damageText) _txtDamage->setText(damageText);
	_txtCosts->setY(linesTop + (_txtDamage->getVisible() && !damageText.empty() ? 30 : 20));

	const Uint32 hitTick = _view->getHitMarkTick(), noHarmTick = _view->getNoHarmTick();
	const Uint32 now = SDL_GetTicks();
	const int hitMark = hitTick && now - hitTick < HitMarkTime ? (_view->getHitMarkKill() ? 2 : 1) : noHarmTick && now - noHarmTick < HitMarkTime ? 3 : 0;
	const Uint8 hitColor = hitMark == 2 ? red : nearestColor(palette, 255, 255, 255); // (white for a hit and for the no-harm dots' rims)

	// A door under the crosshair on the player's turn (the aim is worked out only then): a little
	// green door to its left (GitHub issue #97). Not while a unit's picture is under it, which the
	// game's line can pass (over a small alien's head, onto a door behind it): the crosshair is on
	// the unit then, as the name under it says (see updatePointedUnit; with the free cursor that's
	// the cursor's unit, not the crosshair's).
	const bool doorMark = playerTurn && unit && doorUnderCrosshair() && !(_mouseLook && _pointedUnit);

	// Redraw the crosshair only when what it shows has changed: all of that packed into one
	// number (mode, rounds, colour, hitmarker, door) and compared with the last one.
	const Uint64 crosshairKey = (Uint64)mode | ((Uint64)shots << 8) | ((Uint64)color << 16) | ((Uint64)hitMark << 24) | ((Uint64)doorMark << 32);
	if (crosshairKey != _crosshairDrawnFor)
	{
		_crosshairDrawnFor = crosshairKey;
		drawCrosshair(mode, shots, color, shadow, hitMark, hitColor, doorMark);
	}

	// The accuracy line (setting "Accuracy line") under the crosshair, green (grey while he
	// can't act): its half-width how far to either side a round can land, seen through the
	// view's lens, up to the view's edges. In FPS style the spread (it grows with the bloom of
	// the last rounds); with the game's own targeting, for a straight shot, how far a successful
	// accuracy roll can send the round from what's under the crosshair, and dotted beyond that,
	// dimmer, how far a missed roll can (see hitCloudReach; a player, GitHub issue #66: a low hit
	// chance's rounds scattered far wider than the line showed).
	int reach = 0, missReach = 0;
	if (unit && weapon && Options::fpsAccuracyLine && freeAimOn(mode))
	{
		const double focalPixels = (canvasWidth() / 2.0) / std::tan(fieldOfViewNow() * Pi / 360.0); // (the line is drawn on the canvas)
		reach = std::clamp((int)std::lround(std::tan((spreadFor(unit, mode, dual && !eachFull) + _bloom) * Pi / 180.0) * focalPixels), AccuracyLineLeast, _accuracyLineHalf);
	}
	else if (unit && weapon && Options::fpsAccuracyLine && isShot(mode) && !weapon->getArcingShot(mode))
	{
		reach = hitCloudReach(unit, weapon, mode, lineAccuracy, missReach);
	}
	_accuracyLine->setX(centreX - _accuracyLineHalf - 1);
	_accuracyLine->setY(centreY + AccuracyLineDrop - 2);
	_accuracyLine->setVisible(Options::fpsCrosshair && reach > 0);
	const Uint8 lineColor = canAct() ? nearestColor(palette, 130, 230, 100) : grey;
	const Uint8 missColor = canAct() ? nearestColor(palette, 70, 150, 60) : grey;
	const Uint64 lineKey = (Uint64)reach | ((Uint64)missReach << 12) | ((Uint64)lineColor << 24) | ((Uint64)missColor << 32);
	if (reach > 0 && lineKey != _accuracyLineDrawnFor)
	{
		_accuracyLineDrawnFor = lineKey;
		drawAccuracyLine(reach, missReach, lineColor, missColor, shadow);
	}
}

/**
 * Plays combat confirmation sounds from the visible camera, even when its crosshair is hidden.
 * Each view consumes its own ticks, including while the option is off, and ignores stale events.
 */
void FirstPersonMode::updateHitSounds()
{
	const FirstPersonView *view = isActive() ? _view : _isoView && _isoView->shown() ? _isoView : nullptr;
	if (!view) return;
	Uint32 &heardHit = view == _isoView ? _isoHitMarkerHeard : _hitMarkerHeard;
	Uint32 &heardNoHarm = view == _isoView ? _isoNoHarmHeard : _noHarmHeard;
	const Uint32 now = SDL_GetTicks(), hitTick = view->getHitMarkTick(), noHarmTick = view->getNoHarmTick();
	const bool hit = hitTick != heardHit && hitTick && now - hitTick < HitMarkTime;
	const bool noHarm = noHarmTick != heardNoHarm && noHarmTick && now - noHarmTick < HitMarkTime;
	heardHit = hitTick;
	heardNoHarm = noHarmTick;
	if (!Options::fpsHitSounds) return;
	if (hit) _sounds->play(view->getHitMarkKill() ? FirstPersonSounds::KILL : FirstPersonSounds::HIT, 0, 0.7f);
	else if (noHarm) _sounds->play(FirstPersonSounds::NO_HARM, 0, 0.7f);
}

/**
 * Draws the analogue rangefinder (setting "Rangefinder") onto its surface and places its numbers, in the manner of the
 * PSO-1 scope's: a level line with small ticks, and over it a dotted curve that falls from right to left, as high over
 * the line at each of five marks as the subject (a unit 1.7 m tall, the label over the line's right end) shows at that
 * mark's range, in tiles. A unit standing on the line with its head at the curve is as many tiles away as the number there.
 * The line is the surface's fourth row from the bottom; the curve may rise to the surface's top (zoomed in).
 * Between the marks the range runs evenly by ratio, so the curve is smooth. Each pixel has a shadow one down and to the
 * right, so it reads on any background. The surface's place must be set before (the numbers are laid out from it).
 * @param marks The five ranges marked, in tiles, the nearest first (at the right).
 * @param tilePixels How high the subject shows one tile away now, in canvas pixels.
 * @param color Palette colour of the scale.
 * @param shadow Palette colour of its shadow.
 */
void FirstPersonMode::drawRangeScale(const int marks[5], double tilePixels, Uint8 color, Uint8 shadow)
{
	// The line's row on the surface, and the curve's height over it at a column (0: the left end, the farthest mark).
	const int width = _rangeScaleWidth, base = _rangeScale->getHeight() - 4, highest = base - 1;
	auto heightAt = [&](double column)
	{
		const double along = std::clamp((width - column) * 4.0 / width, 0.0, 4.0); // marks from the right, a fraction between two
		const int mark = std::min(3, (int)along);
		const double range = marks[mark] * std::pow((double)marks[mark + 1] / marks[mark], along - mark);
		return std::min<double>(highest, tilePixels / range);
	};
	std::set<std::pair<int, int>> points;
	// The line, a small tick up at every eighth and a taller one at each end.
	for (int x = 0; x <= width; ++x) points.insert({ x, base });
	for (int eighth = 0; eighth <= 8; ++eighth)
	{
		const int x = eighth * width / 8;
		for (int rise = 1; rise <= (eighth == 0 || eighth == 8 ? 4 : 2); ++rise) points.insert({ x, base - rise });
	}
	// The curve, dotted (every other pixel along it, by its place on the surface), a quarter of a column a step so its
	// steep end has no gaps; and a tick down from it at each mark.
	for (int step = 0; step <= width * 4; ++step)
	{
		const int x = (int)std::lround(step / 4.0), y = base - (int)std::lround(heightAt(step / 4.0));
		if (((x + y) & 1) == 0) points.insert({ x, y });
	}
	for (int mark = 0; mark < 5; ++mark)
	{
		const int x = width - mark * width / 4, y = base - (int)std::lround(heightAt(x));
		for (int drop = 0; drop <= 2 && y + drop < base; ++drop) points.insert({ x, y + drop });
		// Its number sits over the curve there; the subject's height over the line's right end, under the curve.
		Text *number = _rangeMarks[mark];
		const std::string text = std::to_string(marks[mark]);
		if (number->getText() != text) number->setText(text);
		number->setX(_rangeScale->getX() + x - number->getWidth() / 2 + 1);
		number->setY(_rangeScale->getY() + y - 9);
	}
	Text *subject = _rangeMarks[5];
	const std::string subjectText = _state->tr("STR_FPS_RANGE_SUBJECT");
	if (subject->getText() != subjectText) subject->setText(subjectText);
	subject->setX(_rangeScale->getX() + width - subject->getWidth());
	subject->setY(_rangeScale->getY() + base - 14);
	_rangeScale->clear();
	_rangeScale->lock();
	for (const auto &point : points) _rangeScale->setPixel(point.first + 1, point.second + 1, shadow);
	for (const auto &point : points) _rangeScale->setPixel(point.first, point.second, color);
	_rangeScale->unlock();
}

/**
 * Draws the accuracy line (setting "Accuracy line") onto its surface: a level line through the
 * middle, as wide to either side as the reach, with a small notch up at each end; beyond it, out
 * to the miss reach, a dotted line in the dimmer colour (every other pixel) with a notch of one
 * pixel at each end; each pixel with a shadow one down and to the right, so it reads on any
 * background.
 * @param reach The half-width, in pixels (at most the view's half width).
 * @param missReach How far the dotted part reaches, in pixels (0, or no more than reach: none).
 * @param color Palette colour of the line.
 * @param missColor Palette colour of the dotted part.
 * @param shadow Palette colour of its shadow.
 */
void FirstPersonMode::drawAccuracyLine(int reach, int missReach, Uint8 color, Uint8 missColor, Uint8 shadow)
{
	// The points, from the line's middle (the surface's row 2 is the line's, the notches rise
	// two rows above it), each with its colour; the shadows go under all of them before the
	// colours go on top.
	reach = std::min(reach, _accuracyLineHalf);
	missReach = std::min(missReach, _accuracyLineHalf);
	std::vector<std::pair<std::pair<int, int>, Uint8>> points;
	for (int x = -reach; x <= reach; ++x) points.push_back({ { x, 2 }, color });
	for (int side : { -reach, reach }) { points.push_back({ { side, 1 }, color }); points.push_back({ { side, 0 }, color }); }
	for (int x = reach + 2; x <= missReach; x += 2) { points.push_back({ { x, 2 }, missColor }); points.push_back({ { -x, 2 }, missColor }); }
	if (missReach > reach + 1) for (int side : { -missReach, missReach }) { points.push_back({ { side, 2 }, missColor }); points.push_back({ { side, 1 }, missColor }); }
	const int middle = _accuracyLineHalf + 1;
	_accuracyLine->clear();
	_accuracyLine->lock();
	for (const auto &point : points) _accuracyLine->setPixel(middle + point.first.first + 1, point.first.second + 1, shadow);
	for (const auto &point : points) _accuracyLine->setPixel(middle + point.first.first, point.first.second, point.second);
	_accuracyLine->unlock();
}

/**
 * The accuracy line's reach with the game's own targeting (setting "Accuracy line"), for a
 * straight shot at what's under the crosshair: how far to either side of the point aimed at a
 * successful accuracy roll can send the round, as the game rolls it (Projectile::applyAccuracy).
 * The roll's deviation grows with the distance from the muzzle, by the game's own measure of it
 * (more across the map's y than along its x, unless OXCE's "Uniform shooting spread" is on), and
 * the round goes up to half of it to either side on the map (and an eighth of it up or down,
 * which the line leaves out), then flies on along that line. A roll under the accuracy strays
 * this far at most, whatever the soldier's skill (the hit chance says how likely that is). A
 * missed roll strays much wider: up to MissRollDeviation less the hit chance where the roll's
 * 9 stand (at 16%, nearly fifteen times as far; none at 100% or more).
 * @param unit The soldier aiming.
 * @param weapon The gun.
 * @param mode The shot.
 * @param accuracy The shot's hit chance as worked out for the crosshair (percent; -1: unknown,
 *   no miss reach).
 * @param missReach Set to how far a missed roll can send the round, the same way (0 for none).
 * @return The reach across the view, in pixels (0 with nothing to measure).
 */
int FirstPersonMode::hitCloudReach(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, int accuracy, int &missReach)
{
	missReach = 0;
	// From the muzzle the shot leaves from (a lean's side too, as fire picks it) to the point
	// under the crosshair.
	BattleAction shot;
	shot.actor = unit;
	shot.weapon = weapon;
	shot.type = mode;
	shot.target = aimedTile(_aimVoxel);
	shot.relativeOrigin = Options::fpsLeanShots || leaningOut() ? leanSide(unit, shot.target) : BattleActionOrigin::CENTRE;
	const Position origin = _save->getTileEngine()->getOriginVoxel(shot, _save->getTile(unit->getPosition()));

	// The game's measure of the distance, and its largest deviation for a successful roll.
	const int xDist = std::abs(origin.x - _aimVoxel.x), yDist = std::abs(origin.y - _aimVoxel.y), zDist = std::abs(origin.z - _aimVoxel.z);
	int xyShift;
	if (Options::oxceUniformShootingSpread)
	{
		xyShift = xDist <= yDist ? xDist / 4 + yDist : xDist + yDist / 4;
		xyShift *= 0.839;
	}
	else
	{
		xyShift = xDist / 2 <= yDist ? xDist / 4 + yDist : (xDist + yDist) / 2;
	}
	const int zShift = xyShift <= zDist ? xyShift / 2 + zDist : xyShift + zDist / 2;
	const double deviation = std::max(1, zShift * HitRollDeviation / 200);
	const double across = deviation / 2.0;

	// How far that reaches across the view, seen from the eye: the view's right at the point
	// (level, square to the line of sight).
	double eye[3];
	_view->getEye(eye);
	const double sight[3] = { _aimVoxel.x + 0.5 - eye[0], _aimVoxel.y + 0.5 - eye[1], _aimVoxel.z + 0.5 - eye[2] };
	const double distance = std::sqrt(sight[0] * sight[0] + sight[1] * sight[1] + sight[2] * sight[2]);
	const double level = std::sqrt(sight[0] * sight[0] + sight[1] * sight[1]);
	if (distance < 1.0 || level < 1e-6)
	{
		return 0;
	}
	const double right[2] = { -sight[1] / level, sight[0] / level };
	// (the map's spread: a square of it on x and y, or a circle with uniform spread)
	const double acrossReach = Options::oxceUniformShootingSpread ? across : across * (std::abs(right[0]) + std::abs(right[1]));

	const double focalPixels = (canvasWidth() / 2.0) / std::tan(fieldOfViewNow() * Pi / 360.0); // (the line is drawn on the canvas)
	if (accuracy >= 0 && accuracy < 100)
	{
		// A missed roll: the same, with the miss's largest deviation.
		const double missAcross = std::max(1, zShift * (MissRollDeviation - accuracy) / 200) / 2.0;
		const double missAcrossReach = Options::oxceUniformShootingSpread ? missAcross : missAcross * (std::abs(right[0]) + std::abs(right[1]));
		missReach = std::clamp((int)std::lround(missAcrossReach / distance * focalPixels), AccuracyLineLeast, _accuracyLineHalf);
	}
	return std::clamp((int)std::lround(acrossReach / distance * focalPixels), AccuracyLineLeast, _accuracyLineHalf);
}

/**
 * Tells whether the soldier has a line of sight to the aimed tile, checked as a shot checks it
 * for a mod's penalty on shots at what the soldier can't see (Projectile::applyAccuracy): for a
 * tile with a creature on it, whether the soldier sees that creature; for any other tile,
 * whether a line from the soldier reaches it. The answer is kept while the crosshair stays on
 * the same tile and the soldier doesn't move, turn or change the fire mode, for at most a
 * quarter of a second (creatures move).
 * @param unit The soldier.
 * @param weapon The weapon he aims.
 * @param mode The fire mode (it decides where the line starts).
 * @param tile The tile under the crosshair.
 * @return True if he can see it (or it's off the map, where the shot takes no penalty either).
 */
bool FirstPersonMode::aimedTileInSight(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const Position &tile)
{
	Tile *aimedTile = _save->getTile(tile);
	if (!aimedTile)
	{
		return true;
	}

	// The last answer, if it was for the same question just now.
	const Uint32 now = SDL_GetTicks();
	if (unit == _sightCheckUnit && unit->getPosition() == _sightCheckFrom && tile == _sightCheckTile
		&& unit->getDirection() == _sightCheckDirection && mode == _sightCheckMode && now - _sightCheckTime < 250)
	{
		return _sightCheckResult;
	}

	// Ask the game, as the shot does.
	if (aimedTile->getUnit())
	{
		_sightCheckResult = _save->getTileEngine()->visible(unit, aimedTile);
	}
	else
	{
		BattleAction sightAction;
		sightAction.actor = unit;
		sightAction.weapon = weapon;
		sightAction.type = mode;
		_sightCheckResult = _save->getTileEngine()->isTileInLOS(&sightAction, aimedTile, false);
	}

	// Remember what it was for.
	_sightCheckUnit = unit;
	_sightCheckFrom = unit->getPosition();
	_sightCheckTile = tile;
	_sightCheckDirection = unit->getDirection();
	_sightCheckMode = mode;
	_sightCheckTime = now;
	return _sightCheckResult;
}

/**
 * Tosses a tactical flare at the crosshair (the flare key, T by default). It's the add-on's own: free, unlimited, and no item or time units are used. The 3D
 * view flies it, bounces it off walls and lets it burn with its light.
 */
void FirstPersonMode::throwFlare()
{
	// From the soldier the view looks through (in the aliens' turn the game's selected unit is
	// the alien acting, whose tile the throw's sound would give away).
	BattleUnit *unit = _trackedUnit;
	if (!unit || !isActive() || _deathUnit)
	{
		return;
	}

	// Towards what's under the crosshair (a point far along the ray if nothing's hit).
	Position aimedVoxel;
	aimAt(viewPixelX(canvasWidth() / 2), viewPixelY(canvasHeight() / 2), unit, aimedVoxel);
	const float flareTarget[3] = { (float)aimedVoxel.x, (float)aimedVoxel.y, (float)aimedVoxel.z };
	_view->throwFlare(flareTarget);

	// The game's own throwing sound, from the soldier's tile, and our strike and hiss on top.
	if (Sound *sound = _game->getMod()->getSoundByDepth(_save->getDepth(), Mod::ITEM_THROW))
	{
		sound->play(-1, _state->_map->getSoundAngle(unit->getPosition()));
	}
	_sounds->play(FirstPersonSounds::FLARE, 0, 0.55f);
}

/**
 * Aims an action on the isometric map: a guided missile's waypoints, or a psi attack or mind
 * probe on a creature out of sight. The view switches to the map with the game's action already
 * being aimed, and from there the game's own clicks (and its launch button) take over; once the
 * action is done or called off, the view comes back to 3D (see updateMapAim).
 * @param unit The soldier acting.
 * @param weapon The launcher, psi amp or mind probe.
 * @param mode The action (BA_LAUNCH, BA_PANIC, BA_MINDCONTROL or BA_USE).
 * @param hint Translation key of the message shown on the map (what to do there).
 */
void FirstPersonMode::startMapAim(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const char *hint)
{
	// The same missile aimed again (its waypoints being placed on the map, the view switched back
	// to 3D meanwhile and clicked): its waypoints stay, as the game's own menu keeps them when
	// Launch is picked again, so their count goes on and the launcher's cap (its rules: the
	// launcher's or its ammo's waypoints, the game's primaryAction) holds as on the map. Anything
	// else starts afresh, the action's waypoints and the map's marks emptied together. (The owner,
	// on the blaster launcher: "in 3d you can place many waypoints ... like in iso!": only the
	// action's were emptied, so the cap counted from none again while the map kept its marks and
	// its launch button, and back and forth a missile had any number of them.)
	BattlescapeGame *battleGame = _state->_battleGame;
	BattleAction *action = battleGame->getCurrentAction();
	const bool sameLaunch = mode == BA_LAUNCH && action->targeting && action->type == BA_LAUNCH && action->actor == unit && action->weapon == weapon;
	if (!sameLaunch)
	{
		clearGameWaypoints();
	}
	// Set up the game's current action as its own menu would, with the targeting cursor.
	action->actor = unit;
	action->weapon = weapon;
	action->type = mode;
	action->targeting = true;
	action->updateTU();
	battleGame->setupCursor();
	// (the hit log's note, as the menu writes it at this pick: a launch only with the time units and a missile for it)
	if (mode != BA_LAUNCH || (action->haveTU() && weapon->getAmmoForAction(BA_LAUNCH)))
	{
		endHitLogPick();
		noteWeaponInHitLog(unit, weapon, mode, false);
	}

	// Remember what's being aimed, switch to the isometric map at once, and say what to do.
	_mapAimPhase = MAPAIM_AIMING;
	_mapAimType = mode;
	_wants3D = false;
	rememberChoices();
	think();
	_state->warning(hint);
}

/**
 * Asked by the game for a middle click on the map: while an action aimed from first person waits on the map (a missile's
 * waypoints, psi out of sight: startMapAim), the click calls nothing off. The game's middle click cancels the action, and its
 * middle button is the map's drag scroll too (a short or slow drag counts as a click): scrolling to place a blaster bomb's
 * waypoints sent the player back to first person (a player, GitHub issue #323: "middle click sends me back, but middle click
 * is scrolling, so if I try to move camera, I accidentally send myself back to first"). The right button still calls it off.
 * @param state The battlescape screen.
 * @return True while such an action is being aimed.
 */
bool FirstPersonMode::mapAimKeepsMiddle(BattlescapeState *state)
{
	return state && state->_firstPerson && state->_firstPerson->_mapAimPhase == MAPAIM_AIMING;
}

/**
 * Empties the game's waypoints (a guided missile's, a spray burst's, confirm fire's mark): the
 * action's and the map's marks of them together, as the game's own cancel does (they're one
 * list to the player; the cap counts the action's), and hides its launch button, which would
 * launch along the action's.
 */
void FirstPersonMode::clearGameWaypoints()
{
	_state->_battleGame->getCurrentAction()->waypoints.clear();
	_state->_map->getWaypoints()->clear();
	_state->showLaunchButton(false);
}

/**
 * Follows an action being aimed on the isometric map, every frame, and switches back to 3D
 * when it's done or called off. Aiming ends when the game gets busy (the action happens:
 * the missile flies, the psi attack goes off) or the action is no longer being aimed (done at
 * once, or called off); the action is over when the game is idle again with no message up.
 */
void FirstPersonMode::updateMapAim()
{
	if (_mapAimPhase == MAPAIM_NONE)
	{
		return;
	}
	const BattleAction *action = _state->_battleGame->getCurrentAction();
	const bool busy = _state->_battleGame->isBusy();
	bool done = false;
	if (_mapAimPhase == MAPAIM_AIMING)
	{
		// Still aiming: watch for it being fired or dropped.
		if (busy)
		{
			_mapAimPhase = MAPAIM_ACTING; // fired: the missile flies, the psi attack happens
		}
		else if (!(action->targeting && action->type == _mapAimType))
		{
			done = true; // done at once (the mind probe's report) or called off
		}
	}
	else if (!busy && _state->_popups.empty())
	{
		// Acting: done once the game is idle and its messages (psi results...) are closed.
		done = true;
	}

	// Done: back to 3D (if the player hasn't switched back already).
	if (done)
	{
		_mapAimPhase = MAPAIM_NONE;
		if (!_wants3D)
		{
			_wants3D = true;
			rememberChoices();
		}
	}
}

/**
 * Tells whether there's a creature the player can see (other than the soldier himself) at a
 * point. The point's own tile is checked, and the tile below it: a unit belongs to the tile it
 * stands on, but on raised ground its head can reach up into the level above.
 * @param voxel The point, in voxels.
 * @param self The soldier, who doesn't count.
 * @return True if a visible, conscious unit is there.
 */
bool FirstPersonMode::creatureAt(const Position &voxel, const BattleUnit *self) const
{
	for (int levelOffset = 0; levelOffset >= -1; --levelOffset)
	{
		const Tile *tile = _save->getTile(voxel.toTile() + Position(0, 0, levelOffset));
		const BattleUnit *creature = tile ? tile->getUnit() : nullptr;
		if (creature && creature != self && !creature->isOut() && creature->getVisible())
		{
			return true;
		}
	}
	return false;
}

/**
 * Where the player points on the view: the crosshair, in the middle, with mouse look; the free
 * cursor otherwise (the cursor's canvas point as a pixel of the view, see viewScale).
 * @param pointerX, pointerY Set to the pixel on the view.
 */
void FirstPersonMode::pointer(int &pointerX, int &pointerY) const
{
	pointerX = viewPixelX(_mouseLook ? canvasWidth() / 2 : _cursorX);
	pointerY = viewPixelY(_mouseLook ? canvasHeight() / 2 : _cursorY);
}

/**
 * What the game's own unit screen (the middle click on the map) calls a unit: a civilian by
 * their kind, an alien by their race (or race and rank, if the mod shows full names there), a
 * soldier by their name.
 * @param target The unit.
 * @return The name.
 */
std::string FirstPersonMode::unitLabel(const BattleUnit *target) const
{
	if (target->getOriginalFaction() == FACTION_NEUTRAL)
	{
		return _state->tr(target->getType());
	}
	if (target->getUnitRules())
	{
		return target->getUnitRules()->getShowFullNameInAlienInventory(_game->getMod()) ? target->getName(_game->getLanguage())
			: std::string(_state->tr(target->getUnitRules()->getRace()));
	}
	return target->getName(_game->getLanguage());
}

/**
 * Every frame in 3D: finds the unit the player points at, under the crosshair or the free cursor,
 * for the name under it, the middle click, a medi-kit's patient and a melee blow (a player's
 * report, GitHub issue #26: the name showed only while a pixel of the unit's picture was under
 * the crosshair, and small units that move oddly, X-Com Files' swarmids, made it blink; the
 * owner: the hitbox first): the unit whose hitbox the game's own line through the pointer meets,
 * as a shot would (see aimAt: units out of sight are passed through; a head poking up into the
 * tile above counts for its unit, Tile::getOverlappingUnit), which doesn't change with the
 * picture's animation; else the one whose picture is there or within a few pixels of it (see
 * FirstPersonView::getUnitAtPointer: a unit far off is only a few pixels across).
 * @param unit The soldier looked through, or null (none pointed at).
 */
void FirstPersonMode::updatePointedUnit(BattleUnit *unit)
{
	_pointedUnit = nullptr;
	_view->setPointerAim(Position(), false);
	_view->setAimedUnit(nullptr);
	if (!unit || !isActive())
	{
		return;
	}
	int pointerX, pointerY;
	pointer(pointerX, pointerY);
	Position voxel;
	int hitType = V_EMPTY;
	const bool hitSomething = aimAt(pointerX, pointerY, unit, voxel, &hitType);
	_view->setPointerAim(voxel, true); // (a pile in front of that point turns faint, see FirstPersonView::drawFloorItems)
	if (hitSomething && hitType == V_UNIT)
	{
		const Tile *tile = _save->getTile(voxel.toTile());
		BattleUnit *hit = tile ? tile->getOverlappingUnit(_save) : nullptr;
		if (hit && hit != unit && !hit->isOut())
		{
			_pointedUnit = hit;
		}
	}
	if (!_pointedUnit)
	{
		_pointedUnit = _view->getUnitAtPointer();
	}
	_view->setAimedUnit(_pointedUnit); // (setting "Hitboxes" Aimed at: its hitbox only)
}

/**
 * Every frame in 3D: names the unit the player points at (setting "Unit names": see
 * updatePointedUnit) just under the crosshair, or the cursor, in its side's colour (green ours, red the aliens', yellow the
 * civilians'), as the game's unit screen names it; and tells the view where the player points,
 * and how much text is under it there (the icons over a downed unit go below it).
 * @param unit The soldier looked through, or null (nothing named).
 */
void FirstPersonMode::updateUnitName(BattleUnit *unit)
{
	updatePointedUnit(unit);
	int pointerX, pointerY;
	pointer(pointerX, pointerY);
	const BattleUnit *target = Options::fpsUnitNames && !hudClean() ? pointedUnit() : nullptr;
	_txtTarget->setVisible(target != nullptr);
	// The name a line lower for each line under the shot line (the damage range, the other costs:
	// its text would run into them), and under the accuracy line while that shows (see
	// updateCrosshair); a downed unit's icons under both.
	const int lineRoom = accuracyLineShown() ? AccuracyLineRoom : 0;
	const int below = std::max(linesUnderShot() * 10, lineRoom);
	_view->setPointer(pointerX, pointerY, (target ? _txtTarget->getHeight() + 1 + below : lineRoom) * viewScale());
	if (!target)
	{
		return;
	}
	const SDL_Color *palette = _view->getPalette();
	const Uint8 color = target->getFaction() == FACTION_PLAYER ? textColor(palette, 130, 230, 100)
		: target->getFaction() == FACTION_HOSTILE ? textColor(palette, 240, 70, 50) : textColor(palette, 255, 216, 64);
	if (_txtTarget->getColor() != color) _txtTarget->setColor(color);
	const std::string label = unitLabel(target);
	if (_txtTarget->getText() != label) _txtTarget->setText(label);
	// Centred under the crosshair, clear of its picture (about 8 pixels round the middle).
	_txtTarget->setX(_view->getX() + canvasPixelX(pointerX) - _txtTarget->getWidth() / 2); // (the view's pixel as the canvas's point)
	_txtTarget->setY(_view->getY() + canvasPixelY(pointerY) + 10 + below);
}

/**
 * Whether the line of the action's other costs shows under the crosshair (see updateCrosshair):
 * the unit name and the icons over a downed unit go a line lower then.
 * @return True if it's shown with something on it.
 */
bool FirstPersonMode::costLineShown() const
{
	return _txtCosts && _txtCosts->getVisible() && !_txtCosts->getText().empty() && Options::fpsCrosshair;
}

/**
 * How many lines show under the shot line beside the crosshair (see updateCrosshair): the damage
 * range (setting "Shot damage") and the action's other costs, each with something on it; the unit
 * name goes that many lines lower (see updateUnitName). None without the crosshair (the lines then
 * sit below the name).
 * @return 0, 1 or 2.
 */
int FirstPersonMode::linesUnderShot() const
{
	const bool damageLine = _txtDamage && _txtDamage->getVisible() && !_txtDamage->getText().empty() && Options::fpsCrosshair;
	return (costLineShown() ? 1 : 0) + (damageLine ? 1 : 0);
}

/**
 * The shot's damage range by the crosshair (setting "Shot damage"; a player, GitHub issue #50:
 * "similar to how alt in iso shows shot damage range ... adjust damage by skill of current unit ...
 * just display damage range directly under crosshair", tinted by the damage type), worked out as
 * the game's isometric cursor does it with Alt held (Map.cpp):
 * - the power of what deals the damage (the ammo loaded for the mode, or the item itself: a blow,
 *   a throw, a psi amp, a gun that ignores its ammo's power) with the soldier's stat bonuses
 *   (strength for a blow, firing for some mods' guns: RuleItem::getPowerBonus), less its dropoff
 *   over the distance to what the crosshair points at, as the lowest and highest damage its type
 *   rolls: "30-90", a star after it for the two-dice kind (DRT_UFO_WITH_TWO_DICE);
 * - a psi attack (panic, mind control): its range of success against a plain defence, "12-67%";
 * - "?-?" while the weapon or its ammo isn't in the Ufopaedia yet (a new battle knows them all);
 * - nothing for an action that deals no damage (a medi-kit, priming) or a gun with nothing loaded.
 * @param unit The soldier.
 * @param weapon The item used.
 * @param mode The action.
 * @param color Set to the text's colour: the damage type's (see damageTypeColor), psi's for a psi
 *   attack; left alone (-1: grey) for "?-?".
 * @return The text; empty for none.
 */
std::string FirstPersonMode::shotDamage(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, int &color) const
{
	const RuleItem *weaponRules = weapon->getRules();
	const bool psiAttack = mode == BA_PANIC || mode == BA_MINDCONTROL;
	const bool psiUse = mode == BA_USE && weaponRules->getBattleType() == BT_PSIAMP;
	if (!isShot(mode) && mode != BA_THROW && mode != BA_HIT && mode != BA_LAUNCH && !psiAttack && !psiUse)
	{
		return "";
	}

	// What deals the damage, as the map has it.
	const BattleActionAttack attack = BattleActionAttack::GetBeforeShoot(mode, unit, weapon);
	const RuleItem *rule = weaponRules->getBattleType() == BT_PSIAMP ? weaponRules
		: weapon->needsAmmoForAction(mode) ? (attack.damage_item ? attack.damage_item->getRules() : nullptr) : weaponRules;
	if (!rule || !rule->getDamageType())
	{
		return "";
	}

	// Known: the weapon's and the ammo's Ufopaedia articles available.
	if (_game->getSavedGame()->getMonthsPassed() != -1)
	{
		for (const RuleItem *item : { rule, weaponRules })
		{
			ArticleDefinition *article = _game->getMod()->getUfopaediaArticle(item->getType(), false);
			if (article && !Ufopaedia::isArticleAvailable(_game->getSavedGame(), article))
			{
				return "?-?";
			}
		}
	}

	// A psi attack: its odds' range, at the distance to the tile pointed at.
	const Position target = _aimVoxel.toTile();
	if (psiAttack)
	{
		const float attackStrength = BattleUnit::getPsiAccuracy(attack), defenceStrength = 30.0f; // (as the map: a plain defence)
		const float voxelDistance = Position::distance(unit->getPosition().toVoxel(), target.toVoxel());
		const int lowest = (int)(attackStrength - defenceStrength - rule->getPsiAccuracyRangeReduction(voxelDistance)), highest = lowest + 55;
		color = textColor(_state->getPalette(), 200, 120, 255);
		return highest <= 0 ? std::string("0%") : std::to_string(lowest) + "-" + std::to_string(highest) + "%";
	}

	// The damage: the power with the soldier's bonuses, less the dropoff over the distance in tiles.
	const int distance = (int)std::ceil(std::sqrt((double)unit->distance3dToPositionSq(target)));
	const RuleItem *powerRules = weaponRules->getIgnoreAmmoPower() ? weaponRules : rule;
	const int power = std::max(0, powerRules->getPowerBonus(attack) - (int)powerRules->getPowerRangeReduction(distance * 16));
	const RuleDamageType *type = rule->getDamageType();
	std::string text = std::to_string(type->getRandomDamage(power, 1)) + "-" + std::to_string(type->getRandomDamage(power, 2));
	if (type->RandomType == DRT_UFO_WITH_TWO_DICE) text += "*";
	color = damageTypeColor(type->ResistType);
	return text;
}

/**
 * The text colour of a damage type, as the ammo tag (see FirstPersonMode::ammoTag) and the damage
 * range (shotDamage) show it: AmmoTagColors for the game's own types, AmmoTagModColor for a mod's
 * (10 to 19).
 * @param type The damage type.
 * @return The colour (a group start, see textColor).
 */
Uint8 FirstPersonMode::damageTypeColor(ItemDamageType type) const
{
	const Uint8 *rgb = type >= 0 && type < (int)(sizeof(AmmoTagColors) / sizeof(AmmoTagColors[0])) ? AmmoTagColors[type] : AmmoTagModColor;
	return textColor(_state->getPalette(), rgb[0], rgb[1], rgb[2]);
}

/**
 * Whether the accuracy line shows under the crosshair (see updateCrosshair): the unit name and
 * the icons over a downed unit go under it then.
 * @return True if it's shown.
 */
bool FirstPersonMode::accuracyLineShown() const
{
	return _accuracyLine && _accuracyLine->getVisible();
}

/**
 * The middle click as on the isometric map (setting "Middle click identifies"): on a unit the
 * player points at (one in sight, standing, its hitbox or picture under the crosshair or the
 * cursor: see updatePointedUnit), the game's own unit screen (who it is and what it
 * carries); in debug mode with Ctrl held, the mind probe's screen, as the map does.
 * @return True if a unit was shown; false if there's none there (the click frees or takes
 *         back the cursor as before).
 */
bool FirstPersonMode::identifyPointedUnit()
{
	BattleUnit *unit = _save->getSelectedUnit();
	if (!Options::fpsMiddleClickIdentify || !unit || _state->_battleGame->isBusy())
	{
		return false;
	}
	BattleUnit *target = pointedUnit();
	if (!target)
	{
		return false;
	}
	_state->_battleGame->cancelCurrentAction();
	if (_save->getDebugMode() && _game->isCtrlPressed())
	{
		_state->popup(new UnitInfoState(target, _state, false, true));
	}
	else
	{
		_game->pushState(new AlienInventoryState(target));
	}
	return true;
}

/**
 * After a shot of ours, once the game is done with it (or refused it), stops the game aiming that
 * shot again. On the isometric map the game keeps aiming after a shot, so the player can fire
 * again; in 3D every click sets its own shot up, and the leftover aim would eat the next right
 * click (zoom), Q / E or a classic HUD hand or SPECIAL click, which cancel an aim first. The map's
 * cursor goes back to the normal one with it (a player's report: after a shot in 3D the map showed
 * the aim cursor while a click there walked or turned the soldier). Called in both views, so a
 * switch to the map while the shot still flies ends its aim too.
 */
void FirstPersonMode::endShotAim()
{
	BattlescapeGame *battleGame = _state->_battleGame;
	if (!_shotAimLeft || battleGame->isBusy())
	{
		return;
	}
	_shotAimLeft = false;
	_turnShotFired = nullptr;
	BattleAction *action = battleGame->getCurrentAction();
	if (action->targeting && isShot(action->type) && action->waypoints.empty())
	{
		action->targeting = false;
		action->type = BA_NONE;
		battleGame->setupCursor(); // (the normal cursor, as the action no longer aims)
	}
}

/**
 * FPS-style auto, every frame: holding the trigger (left mouse button, in mouse look) fires the
 * next burst as soon as the game is done with the last one, while the clip and the time units
 * last. Each burst is an ordinary fire() through the game's rules.
 * @param unit The soldier being looked through.
 * @param playerTurn It's the player's turn.
 */
void FirstPersonMode::keepFiringWhileHeld(BattleUnit *unit, bool playerTurn)
{
	// The button may have been let go while another screen had the mouse.
	if (_triggerHeld && !(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(SDL_BUTTON_LEFT)))
	{
		_triggerHeld = false;
	}

	// Only for FPS-style auto, with mouse look, when the soldier may act and the game is idle.
	if (_triggerHeld && playerTurn && _fireMode == BA_AUTOSHOT && freeAimOn(_fireMode) && _mouseLook && canAct()
		&& !_state->_battleGame->isBusy() && unit->getFaction() == FACTION_PLAYER)
	{
		// Another burst if there's ammo and time for it (by the game's cost); otherwise the
		// trigger counts as let go.
		BattleItem *weapon = activeWeapon(unit);
		BattleActionCost cost(BA_AUTOSHOT, unit, weapon);
		if (weapon && weapon->getAmmoForAction(BA_AUTOSHOT) && (doomModeOn() || cost.haveTU()))
		{
			fire(viewPixelX(canvasWidth() / 2), viewPixelY(canvasHeight() / 2));
		}
		else
		{
			_triggerHeld = false; // empty, or out of time
		}
	}
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
