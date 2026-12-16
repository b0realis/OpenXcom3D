// GPL-3.0-or-later. The handheld layout lives in the battle it controls.
// Steam supplies a normal gamepad plus a mouse and a few extra inputs.
#include <SDL.h>
#if !SDL_VERSION_ATLEAST(2, 0, 0)
#include "FirstPersonMode.h"
#include "FirstPersonApi.h"
#include "FirstPersonController.h"
#include "FirstPersonView.h"
#include "../Battlescape/ActionMenuState.h"
#include "../Battlescape/ActionMenuItem.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Battlescape/Camera.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/TurnDiaryState.h"
#include "../Battlescape/InfoboxState.h"
#include "../Battlescape/Pathfinding.h"
#include "../Engine/Game.h"
#include "../Engine/Action.h"
#include "../Engine/Screen.h"
#include "../Savegame/Tile.h"
#include "../Battlescape/BattlescapeGame.h"
#include "../Engine/Options.h"
#include "../Engine/Surface.h"
#include "../Interface/Text.h"
#include "../Interface/FpsCounter.h"
#include "../Mod/Mod.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include <algorithm>
#include <cmath>
#include "FirstPersonModeShared.h"

namespace OpenXcom
{
namespace
{
// Clockwise from twelve o'clock. The pad and the fallback stick use the
// same sectors. Only the fallback stick requires holding View.
enum Direction { Aimed, Auto, Grenade, Akimbo, Light, Flare, Medic, Snap };
constexpr double sectorAngle = 0.7853981633974483;
constexpr Uint32 MapHoldTime = 400;
int direction(double x, double y)
{
	if (x*x + y*y < 0.09) return -1;
	return (int(std::lround(std::atan2(x, -y) / sectorAngle)) + 8) % 8;
}

// Steam Input sends four independent directions, with overlaps at diagonals.
// No direction is the pad's central Cancel button.
int padSector(unsigned directions)
{
	const int x = int(bool(directions & 2)) - int(bool(directions & 8));
	const int y = int(bool(directions & 4)) - int(bool(directions & 1));
	return direction(x, y);
}

BattleItem *equipment(BattleUnit *unit, int slot)
{
	auto matches = [slot](BattleItem *item) {
		if (!item) return false;
		const BattleType type = item->getRules()->getBattleType();
		if (slot == Medic) return type == BT_MEDIKIT;
		if (slot == Flare) return type == BT_FLARE;
		return type == BT_GRENADE || type == BT_PROXIMITYGRENADE;
	};
	for (auto *held : { unit->getRightHandWeapon(), unit->getLeftHandWeapon() })
		if (matches(held)) return held;
	for (auto *item : *unit->getInventory())
		if (matches(item)) return item;
	return nullptr;
}

// Let the original menu validate a map shot, including research, scripts,
// ammo and TU cost. A mod that omits the entry keeps its normal menu.
class DeckShotMenu final : public ActionMenuState
{
	BattleActionType _requested;
public:
	DeckShotMenu(BattleAction *action, int x, int y, BattleActionType requested)
		: ActionMenuState(action, x, y), _requested(requested) {}
	void init() override
	{
		for (auto *item : _actionMenu)
		{
			if (!item->getVisible() || item->getAction() != _requested) continue;
			_action->type = _requested;
			_action->skillRules = nullptr;
			_action->updateTU();
			_requested = BA_NONE;
			handleAction();
			return;
		}
		ActionMenuState::init();
	}
};
}

FirstPersonMode *FirstPersonMode::controllerMode(BattlescapeState *state)
{
	return state ? state->_firstPerson : nullptr;
}

void FirstPersonMode::resetDeck()
{
	_deck = DeckControls{};
}

// Mouse and pad share one wheel, one set of availability checks and one
// confirmation path. Opening the wheel never changes capture or the current aim.
void FirstPersonMode::openWheel(BattleUnit *unit)
{
	_deck.wheel = true;
	_deck.actor = unit->getId();
	_deck.enabled = deckChoices(unit);
	_deck.cacheKey = -1;
	_deck.edgeReady = false;
	_triggerHeld = false;
	_state->_map->getCamera()->stopMouseScrolling();
	_state->_map->getCamera()->stopKeyScrolling();
}

bool FirstPersonMode::wheelEvent(Action *action)
{
	const SDL_Event &event = *action->getDetails();
	if (!_deck.desktop)
	{
		if (event.type != SDL_KEYDOWN || event.key.keysym.sym != SDLK_q || !(event.key.keysym.mod & KMOD_SHIFT)
			|| (event.key.keysym.mod & (KMOD_CTRL | KMOD_ALT | KMOD_META)) || _deck.wheel || _deck.padWheel
			|| _isoFlight.on || feedShown() || _save->isPreview() || !canAct() || !_state->playableUnitSelected()
			|| _dragLook || _isoFreeDrag.button || _state->_isMouseScrolling) return false;
		auto *unit = _save->getSelectedUnit();
		if (!unit) return false;
		_deck.desktop = true;
		_deck.sector = -1;
		_deck.mouseX = _deck.mouseY = 0;
		openWheel(unit);
		return true;
	}
	if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)
	{
		resetDeck();
		return true;
	}
	if (event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEBUTTONUP)
	{
		// In mouse look, accumulate motion about the centre. With a visible
		// cursor use screen coordinates, compensating for borders and scaling.
		if (wantsMouseCapture())
		{
			if (event.type == SDL_MOUSEMOTION)
			{
				_deck.mouseX += event.motion.xrel / action->getXScale();
				_deck.mouseY += event.motion.yrel / action->getYScale();
				const double scale = std::max(1.0, std::hypot(_deck.mouseX, _deck.mouseY) / 75.0);
				_deck.mouseX /= scale;
				_deck.mouseY /= scale;
			}
		}
		else
		{
			const bool motion = event.type == SDL_MOUSEMOTION;
			_deck.mouseX = ((motion ? event.motion.x : event.button.x) - action->getLeftBlackBand()) / action->getXScale() - _game->getScreen()->getWidth()/2;
			_deck.mouseY = ((motion ? event.motion.y : event.button.y) - action->getTopBlackBand()) / action->getYScale() - _game->getScreen()->getHeight()/2;
		}
		const double reach = std::hypot(_deck.mouseX, _deck.mouseY);
		_deck.sector = reach < (wantsMouseCapture() ? 12 : 39) || reach > 96 ? -1 : direction(_deck.mouseX, _deck.mouseY);
		if (event.type == SDL_MOUSEBUTTONUP && (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT))
		{
			const int sector = _deck.sector;
			auto *unit = _save->getSelectedUnit();
			if (event.button.button == SDL_BUTTON_LEFT && sector >= 0)
			{
				if (!(deckChoices(unit) & (1 << sector))) return true;
				deckSelect(unit, sector);
			}
			resetDeck();
		}
		return true;
	}
	// Release events for previously held movement keys still reach the game.
	return event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_KEYDOWN
		|| (event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_q);
}

// Build all enabled bits together. Descriptions are needed only when a
// selection changes, so a stationary wheel does no extra targeting work.
int FirstPersonMode::deckChoices(BattleUnit *unit, bool describe)
{
	if (!unit || !canAct() || !_state->playableUnitSelected() || _save->isPreview()) return 0;
	const int selected = describe ? _deck.sector : -1;
	auto explain = [&](int slot, const std::string &info, const std::string &detail = "") {
		if (slot == selected) { _deck.info = info; _deck.detail = detail; }
	};
	int mask = 0;
	auto *weapon = activeWeapon(unit);
	const bool firearm = weapon && weapon->getRules()->getBattleType() == BT_FIREARM;
	if (selected == Aimed || selected == Auto || selected == Snap)
		explain(selected, !weapon ? "Empty hand" : !firearm ? "Wrong item" : "No such mode");
	if (firearm)
	{
		for (auto mode : fireModesFor(unit, weapon))
		{
			if (mode != BA_AIMEDSHOT && mode != BA_AUTOSHOT && mode != BA_SNAPSHOT) continue;
			const int slot = mode == BA_AIMEDSHOT ? Aimed : mode == BA_AUTOSHOT ? Auto : Snap;
			if (!weapon->getAmmoForAction(mode)) { explain(slot, "No ammo"); continue; }
			if (!_save->canUseWeapon(weapon, unit, false, mode)) { explain(slot, "Cannot use"); continue; }
			BattleActionCost cost(mode, unit, weapon);
			if (!doomModeOn() && !cost.haveTU())
			{
				if (cost.Time > unit->getTimeUnits())
					explain(slot, "Need " + std::to_string(cost.Time) + " TU", std::to_string(unit->getTimeUnits()) + " ready");
				else explain(slot, cost.Energy > unit->getEnergy() ? "Low energy" : "Other costs");
				continue;
			}
			mask |= 1 << slot;
			if (slot != selected) continue;
			int time = cost.Time;
			BattleActionType otherMode = BA_NONE;
			bool paired = false;
			if (isActive())
			{
				if (auto *other = dualPartner(unit, weapon, mode, otherMode))
				{
					const bool separate = firesInTurn(weapon, mode, other, otherMode);
					const int extra = BattleActionCost(otherMode, unit, other).Time;
					const int total = time + (separate ? extra : FirstPerson::dualWieldCharge(time, extra));
					if (doomModeOn() || total <= unit->getTimeUnits()) { time = total; paired = !separate; }
				}
			}
			std::string info = std::to_string(time) + " TU";
			// A map command still needs a target. Only quote accuracy for a
			// visible unit at the existing first-person crosshair.
			if (isActive() && _aimHitsSomething && _aimVoxelType == V_UNIT && !freeAimOn(mode))
			{
				auto *tile = _save->getTile(_aimVoxel.toTile());
				auto *target = tile ? tile->getOverlappingUnit(_save) : nullptr;
				if (target && target != unit && !target->isOut() && target->getVisible())
				{
					bool penalty;
					info += " " + std::to_string(previewAccuracy(unit, weapon, mode, paired, penalty)) + "%";
				}
			}
			explain(slot, info, doomModeOn() ? "Free" : std::to_string(unit->getTimeUnits() - time) + " TU left");
		}
	}
	for (int slot : { Grenade, Medic, Flare })
	{
		if (slot == Flare && isActive()) { mask |= 1 << slot; explain(slot, "Light effect"); continue; }
		auto *item = equipment(unit, slot);
		if (!item) { explain(slot, "Not carried"); continue; }
		mask |= 1 << slot;
		if (item == unit->getRightHandWeapon() || item == unit->getLeftHandWeapon()) explain(slot, "Item menu");
		else explain(slot, "In pack", unit->getRightHandWeapon() && unit->getLeftHandWeapon() ? "Hands full" : "Inventory");
	}
	const bool light = isActive() || (iso3DOn() && Options::fpsIsoFlashlight);
	if (light) mask |= 1 << Light;
	explain(Light, light ? "Toggle light" : "3D light off");
	const bool pair = mapAkimboPairs(unit) && (!isActive() || FirstPerson::akimboChoice());
	if (pair) mask |= 1 << Akimbo;
	explain(Akimbo, pair ? "Toggle pair" : "No pair");
	return mask;
}

void FirstPersonMode::deckSelect(BattleUnit *unit, int sector)
{
	// Recheck on confirmation. The soldier, equipment or turn can change
	// while the wheel is on screen. Never equip or prime items for free.
	if (!unit || unit->getId() != _deck.actor || sector < 0 || !(deckChoices(unit) & (1 << sector))) return;
	if (sector == Light) { toggleFlashlight(); return; }
	if (sector == Akimbo)
	{
		if (isActive()) toggleAkimbo(); else toggleMapAkimbo(_state, unit);
		return;
	}
	if (sector == Flare && isActive()) { throwFlare(); return; }
	if (sector == Grenade || sector == Medic || sector == Flare)
	{
		auto *item = equipment(unit, sector);
		if (!item) return;
		if (item != unit->getRightHandWeapon() && item != unit->getLeftHandWeapon())
		{
			_state->btnInventoryClick(nullptr);
			return;
		}
		_state->_battleGame->cancelCurrentAction();
		if (item == unit->getLeftHandWeapon()) unit->setActiveLeftHand();
		else unit->setActiveRightHand();
		_state->handleItemClick(item, false);
		return;
	}
	const auto shot = sector == Aimed ? BA_AIMEDSHOT : sector == Auto ? BA_AUTOSHOT : BA_SNAPSHOT;
	if (isActive()) { selectFireMode(shot); return; }
	auto *weapon = activeWeapon(unit);
	_state->_battleGame->cancelCurrentAction();
	_save->getPathfinding()->removePreview();
	auto *action = _state->_battleGame->getCurrentAction();
	action->actor = unit;
	action->weapon = weapon;
	_state->popup(new DeckShotMenu(action, _state->_icons->getX(), _state->_icons->getY() + 16, shot));
}

// Steam sends independent directions for the left pad. Treat a direction as
// contact too: some Steam Input versions report it before (or without) touch.
// Only the Deck layout consumes these keys, and only on the battlescape.
bool FirstPersonMode::deckEvent(const SDL_Event &event)
{
	if (event.type == SDL_MOUSEMOTION && !_deck.wheel && !isActive() && !_isoFree &&
		(event.motion.xrel || event.motion.yrel)) _deck.edgeReady = true;

	if (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP)
	{
		const auto key = event.key.keysym.sym;
		const bool down = event.type == SDL_KEYDOWN;
		// In first person wait for release before opening the full map. Also
		// check elapsed time here for a hold completed between two pad polls.
		if (key == SDLK_m && _deck.mapHeld)
		{
			if (!down)
			{
				_deck.mapHeld = false;
				if (!_deck.mapToggled && isActive() && !_deck.wheel && !_deck.padWheel && !_isoFlight.on
					&& _save->getSide() == FACTION_PLAYER)
				{
					if (SDL_GetTicks() - _deck.mapTime >= MapHoldTime) toggleMinimap();
					else if (canAct()) showTacticalMap();
				}
			}
			return true;
		}
		// Track both edges, including a release while the wheel owns input.
		// Steam sends L5 as N. Use the map's shared toggle once per press.
		if (key == SDLK_n && (!down || !(event.key.keysym.mod & (KMOD_CTRL | KMOD_ALT))))
		{
			if (down && !_deck.nightHeld && !_deck.wheel && !_deck.padWheel && !_deck.consumed &&
				!_isoFlight.on && !feedShown() && !_save->isPreview())
				toggleNightVision();
			_deck.nightHeld = down;
			return true;
		}
		if (key == SDLK_SEMICOLON)
		{
			if (down && !_deck.touch && !_deck.consumed)
			{
				_deck.padWheel = true;
				_deck.sector = padSector(_deck.directions);
			}
			_deck.touch = down;
			return true;
		}
		if (key == SDLK_SLASH)
		{
			// A click and its release can both arrive before the next pad poll.
			// Use the directions at the click, never an old highlight on a lift.
			if (down && !_deck.clickHeld && !_deck.consumed)
			{
				_deck.padWheel = true;
				_deck.clickPending = true;
				_deck.clickSector = padSector(_deck.directions);
			}
			_deck.clickHeld = down;
			return true;
		}
		const SDLKey directions[] = { SDLK_LEFTBRACKET, SDLK_PERIOD, SDLK_RIGHTBRACKET, SDLK_COMMA };
		for (unsigned i = 0; i < 4; ++i)
		{
			if (key != directions[i]) continue;
			if (down)
			{
				_deck.directions |= 1u << i;
				if (!_deck.consumed)
				{
					_deck.padWheel = true;
					_deck.sector = padSector(_deck.directions);
				}
			}
			else
			{
				_deck.directions &= ~(1u << i);
				_deck.directionRelease = SDL_GetTicks();
			}
			return true;
		}
		if (_deck.wheel || _deck.padWheel || _deck.consumed)
		{
			if (down && key == SDLK_ESCAPE)
			{
				_deck.wheel = _deck.padWheel = _deck.viewHeld = _deck.clickPending = false;
				_deck.consumed = true;
			}
			return true;
		}

		// A tap still opens the full tactical map. In iso there is no inset,
		// so preserve the original immediate response on press.
		if (key == SDLK_m && !(event.key.keysym.mod & (KMOD_CTRL | KMOD_ALT)))
		{
			if (down && !_isoFlight.on && !_save->isPreview())
			{
				if (!isActive() || feedShown())
				{
					if (canAct()) showTacticalMap();
				}
				// The inset is safe to show while walking. Only the full map
				// needs to wait for the battlescape to accept a new action.
				else if (_save->getSide() == FACTION_PLAYER)
				{
					_deck.mapHeld = true;
					_deck.mapToggled = false;
					_deck.mapTime = SDL_GetTicks();
				}
			}
			return true;
		}
		// R5 uses the same diary as Ctrl+Alt+H, including the latest shot.
		if (key == SDLK_F10)
		{
			if (down && !_isoFlight.on && canAct() && _save->getSide() == FACTION_PLAYER && !_save->isPreview())
			{
				if (Options::oxceDisableHitLog)
					_game->pushState(new InfoboxState(_state->tr("STR_THIS_FEATURE_IS_DISABLED_4")));
				else
					_game->pushState(new TurnDiaryState(_save->getHitLog()));
			}
			return true;
		}
	}
	return (_deck.wheel || _deck.padWheel || _deck.consumed) &&
		(event.type == SDL_MOUSEMOTION || event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP);
}

bool FirstPersonMode::deckInput(const FirstPerson::PadSample &pad, const FirstPerson::PadSample &previous, Uint32 now, bool usingPad)
{
	using namespace FirstPerson;
	auto pressed = [&](int b) { return pad.buttons[b] && !previous.buttons[b]; };
	if (feedShown()) { resetDeck(); return false; }
	if (_isoFlight.on) { resetDeck(); return !pressed(PadStart) && !pressed(PadBack); }
	if (_deck.mapHeld && !_deck.mapToggled)
	{
		if (!isActive() || _deck.padWheel || _deck.wheel || _save->getSide() != FACTION_PLAYER) _deck.mapHeld = false;
		else if (now - _deck.mapTime >= MapHoldTime)
		{
			toggleMinimap();
			_deck.mapToggled = true;
		}
	}
	// #350. A connected Deck is not evidence that the player is using it.
	// Start a hint on actual pad input and dismiss it on keyboard/mouse use.
	const int view = isActive() ? (wantsMouseCapture() ? 2 : 1) : 0;
	if (!usingPad || _deck.hintView != view || !Options::fpsControllerHints)
		_deck.hintView = -1;
	if (Options::fpsControllerHints && usingPad && !pad.neutral() && !(_deckHintsShown & (1u << view))
		&& _deck.hintView < 0 && _save->getSide() == FACTION_PLAYER)
	{
		_deck.hintView = view;
		_deck.hintTime = now;
	}
	// The left pad latches its wheel. View + right stick remains a momentary
	// fallback for ordinary gamepads. Neither path passes motion to the map.
	const bool contact = _deck.touch || _deck.directions || _deck.clickHeld;
	const bool back = pad.buttons[PadBack];
	if (_deck.consumed)
	{
		_deck.consumed = contact || !pad.neutral();
		return true;
	}
	if (pressed(PadBack) && !_deck.padWheel)
	{
		_deck.viewHeld = true; _deck.viewTime = now;
	}
	if (_deck.padWheel || (_deck.viewHeld && back && now - _deck.viewTime >= 200) || _deck.wheel)
	{
		BattleUnit *unit = _save->getSelectedUnit();
		const bool valid = unit && canAct() && _state->playableUnitSelected() && !_save->isPreview();
		const bool click = _deck.clickPending;
		_deck.clickPending = false;
		auto close = [&]() {
			_deck.consumed = contact || !pad.neutral();
			_deck.padWheel = _deck.viewHeld = _deck.wheel = false;
			_deck.sector = -1;
		};
		if (!valid || (_deck.wheel && unit->getId() != _deck.actor) ||
			(!_deck.padWheel && !back) || pressed(PadB) || pressed(PadStart))
		{
			close();
			return true;
		}
		if (!_deck.wheel)
		{
			openWheel(unit);
		}
		// All eight sectors retain their commands. Bumpers only resize the
		// inset here, never switch the soldier under an open command wheel.
		if (isActive() && (pressed(PadLB) || pressed(PadRB)))
			Options::fpsMinimap = std::clamp(Options::fpsMinimap + (pressed(PadRB) ? 1 : -1), 0, 3);
		// Lifting keeps the highlight. A fresh touch at the centre clears
		// it. Ignore stick drift while a pad wheel is waiting for a click.
		if (!_deck.padWheel) _deck.sector = direction(pad.axes[2], pad.axes[3]);
		// Steam may release both directions and touch on separate frames.
		// Briefly keep the last sector while those releases settle. A new
		// touch, direction press or click always takes effect immediately.
		else if ((_deck.touch || _deck.directions) && now - _deck.directionRelease >= 65)
			_deck.sector = padSector(_deck.directions);

		// Earlier templates use View for a physical pad click during touch.
		const bool legacyClick = _deck.padWheel && contact && pressed(PadBack);
		if (click || legacyClick || pressed(PadA) || pressed(PadRT))
		{
			const int sector = click ? _deck.clickSector :
				(_deck.padWheel && contact ? padSector(_deck.directions) : _deck.sector);
			if (sector < 0) close();
			else if (_deck.enabled & (1 << sector))
			{
				deckSelect(unit, sector);
				close();
			}
		}
		return true;
	}
	if (_deck.viewHeld)
	{
		if (!back)
		{
			_deck.viewHeld = false;
			// A short tap follows the same menu rules as Escape, including
			// leaving a craft preview and waiting for ongoing actions.
			if (!_state->_battleGame->isBusy())
			{
				if (_save->isPreview()) _state->btnEndTurnClick(nullptr);
				else _state->btnHelpClick(nullptr);
			}
		}
		return true;
	}
	if (pressed(PadL3))
	{
		if (iso3DOn())
		{
			_deck.stickLatched = true;
			_deck.edgeReady = false;
			_state->_map->getCamera()->stopMouseScrolling();
			setIsoFree(isActive() || !_isoFree);
			if (isActive()) toggleView();
		}
		return true;
	}
	if (pressed(PadR3))
	{
		if (isActive()) setMouseLook(!_mouseLook);
		else if (iso3DOn()) _isoResetAsked = true;
		return true;
	}
	if (!isActive())
	{
		// Pushing against an edge may leave the cursor on the same pixel,
		// with no motion event from SDL. The axes already have a deadzone.
		if (!_isoFree && (pad.axes[2] || pad.axes[3])) _deck.edgeReady = true;
		// A flick produces one D-pad action. Require recentring, so a held
		// diagonal never changes floor and angle in the same gesture.
		const double x = pad.axes[0], y = pad.axes[1];
		const double strength = std::max(std::abs(x), std::abs(y));
		if (strength < 0.22) _deck.stickLatched = false;
		if (strength >= 0.55 && !_deck.stickLatched)
		{
			_deck.stickLatched = true;
			if (!_isoFree)
			{
				_deck.edgeReady = false;
				_state->_map->getCamera()->stopMouseScrolling();
				if (std::abs(y) > std::abs(x))
				{
					if (y < 0) _state->btnMapUpClick(nullptr);
					else _state->btnMapDownClick(nullptr);
				}
				else if (iso3DOn()) _isoTurnClicks += x < 0 ? 1 : -1;
			}
		}
	}
	return false;
}

// Cached, palette-aware wheel. Drawing in the same HUD layer as the other
// controls keeps the labels sharp at both map and display resolution.
void FirstPersonMode::drawDeck(SDL_Surface *screen)
{
	if (_isoFlight.on || !screen) return;
	const bool hints = !_deck.wheel;
	if (hints && (_deck.hintView < 0 || !Options::fpsControllerHints || SDL_GetTicks() - _deck.hintTime > 4200 || _save->getSide() != FACTION_PLAYER)) return;
	const int size = isActive() ? std::clamp(Options::fpsMinimap,0,3) : -1;
	// Fit the temporary tips between the inset and compass, even at 320x200.
	const bool inset = hints && _minimap.frame && _minimap.frame->getVisible();
	const int start = inset ? toScreenX(_minimap.frame->getX() + _minimap.frame->getWidth() + 2) : 0;
	const int space = inset ? screen->w - start - toScreenX(CompassSize + 12) : screen->w;
	const bool compact = inset && space < 238;
	const int key = hints ? 10000 + _deck.hintView + (inset ? (compact ? 20 : 10) : 0)
		: (size+1)*20000 + (_deck.padWheel ? 3000 : 0) + _deck.enabled * 10 + _deck.sector + 1;
	const int w = hints ? (inset ? (compact ? 120 : 238) : 312) : 224, h = hints ? 14 : 196;
	if (hints && space < w) return;
	if (!_deck.overlay || _deck.cacheKey != key)
	{
		auto &card = _deck.overlay;
		if (!card || card->getWidth() != w || card->getHeight() != h)
			card.reset(new Surface(w, h));
		else
			card->clear();
		_deck.cacheKey = key;
		auto *palette = _state->getPalette();
		card->setPalette(palette);
		auto ink = [&](int r, int g, int b) { return inkColor(palette,r,g,b); };
		const Uint8 dark = std::max<int>(1, ink(18,26,40)+3);
		const Uint8 rim = ink(94,159,189)+3, gold = ink(255,215,70), white = ink(246,246,246), dim = ink(115,119,118);
		Text text(w, 11);
		text.initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
		text.setAlign(ALIGN_CENTER);
		text.setPalette(palette);
		auto label = [&](int x, int y, const std::string &name, Uint8 color) {
			text.setColor(color); text.setText(name);
			text.setX(x - w/2); text.setY(y - 4); text.blit(card->getSurface());
		};
		if (hints)
		{
			card->drawRect(0,0,w,h,rim);
			card->drawRect(1,1,w-2,h-2,dark);
			static const char *const prompts[] = { "MENU  First person   L3  Free cam   L5  Night vision",
				"MENU  Iso   R3  Resume look   Hold L4  Minimap",
				"MENU  Iso   R3  Cursor   Hold L4  Minimap   R4  Light" };
			label(w/2,7,compact ? "Hold L4  Minimap" : inset ? "Hold L4  Minimap    Wheel + L1/R1  Size" : prompts[_deck.hintView],white);
		}
		else
		{
			_deck.info.clear();
			_deck.detail.clear();
			_deck.enabled = deckChoices(_save->getSelectedUnit(), true);
			const int x0 = w/2, y0 = h/2;
			const char *const names[] = { "Aimed", "Auto", "Grenade", "Akimbo", "Light", "Flare", "Medic", "Snap" };
			// A bright edge and a second, inset rim make selection readable
			// even on monochrome palettes. The transparent corners keep the map visible.
			for (int y = -96; y <= 96; ++y)
			for (int x = -96; x <= 96; ++x)
			{
				const int r = x*x + y*y;
				if (r > 96*96) continue;
				// Only the two rings change with the selected sector. Avoid
				// computing an angle for every pixel of the solid background.
				Uint8 color = dark;
				if (r >= 91*91 || (r >= 36*36 && r < 43*43))
				{
					const bool selected = r <= 39*39 ? _deck.sector < 0 : direction(x,y) == _deck.sector;
					if (selected) color = gold + 3;
					else if (r >= 94*94 || (r >= 39*39 && r < 41*41)) color = rim;
				}
				card->setPixel(x0+x,y0+y,color);
			}
			for (int i=0; i<8; ++i)
			{
				const double angle = i * sectorAngle;
				const double dx = std::sin(angle + sectorAngle/2), dy = -std::cos(angle + sectorAngle/2);
				card->drawLine(x0+41*dx,y0+41*dy,x0+94*dx,y0+94*dy,rim);
				const auto color = !(_deck.enabled & (1<<i)) ? dim : i == _deck.sector ? gold : white;
				label(x0+67*std::sin(angle),y0-67*std::cos(angle),names[i],color);
			}
			const int sector = _deck.sector;
			if (sector >= 0)
			{
				const bool enabled = _deck.enabled & (1 << sector);
				label(x0,y0-17,names[sector],gold);
				label(x0,y0-5,_deck.info,white);
				label(x0,y0+6,_deck.detail,white);
				label(x0,y0+18,enabled ? (_deck.desktop ? "Click" : "Click / A") : "Unavailable",enabled ? white : dim);
			}
			else
			{
				label(x0,y0-11,"Cancel",gold);
				label(x0,y0+1,_deck.desktop ? "Click / Esc" : _deck.padWheel ? "Click center" : "Release View",white);
				if (size >= 0 && !_deck.desktop)
				{
					static const char *sizes[] = { "Off", "S", "M", "L" };
					label(x0,y0+14,std::string("L1 Map ")+sizes[size]+" R1",white);
				}
				else label(x0,y0+14,_deck.desktop ? "Right click" : "B  Cancel",white);
			}
		}
	}
	_deck.overlay->setX(inset ? start+(space-w)/2 : (screen->w-w)/2);
	// At small resolutions, keep the hint clear of the normal F7 row.
	int y = hints ? 17 + toScreenY(readinessInset()) : (screen->h-h)/2;
	const auto *counter = _game->getFpsCounter();
	if (hints && !inset && counter->detailed())
		y = std::max(y, toScreenY(cardY()) + counter->detailHeight() + 2);
	_deck.overlay->setY(y);
	_deck.overlay->blit(screen);
	// Count only hints that actually fitted and appeared, never the wheel.
	if (hints) _deckHintsShown |= 1u << _deck.hintView;
}
}
#endif
