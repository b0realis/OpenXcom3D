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
 * FirstPersonApi.cpp: the bridge between the core engine and the add-on. Each function the core
 * calls (see FirstPersonApi.h) is passed on to FirstPersonMode, or registers the add-on's options
 * and its 3D VIEW options tab.
 */
#include "FirstPersonApi.h"
#include "FirstPersonController.h"
#include "FirstPersonParticles.h"
#include "FirstPersonGpu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../Engine/Screen.h"
#include "../Engine/Surface.h"
#include "../Engine/Palette.h"
#include "FirstPersonChar.h"
#include <algorithm>
#include <map>
#include "FirstPersonMode.h"
#include "OptionsFirstPersonState.h"
#include "../Engine/CrossPlatform.h"
#include "../Menu/ErrorMessageState.h"
#include "../Mod/RuleInterface.h"
#include "../Engine/Game.h"
#include "../Engine/Logger.h"
#include "../Engine/OptionInfo.h"
#include "../Engine/Options.h"
#include "../Battlescape/BattlescapeState.h"
#include "../Engine/Script.h"
#include "../Mod/Mod.h"
#include "../Engine/State.h"
#include "../Interface/Text.h"
#include "FirstPersonModeShared.h"
#include "FirstPersonSpriteHits.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleDamageType.h"
#include "../Mod/RuleItem.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/Tile.h"
#include "../Mod/MapData.h"
#include "../Battlescape/Pathfinding.h"
#include "../Engine/Language.h"
#include "../Engine/FileMap.h"
#include "../Mod/RuleSoldier.h"
#include "../Mod/Unit.h"
#include "../Savegame/Soldier.h"
#include <memory>
#include <tuple>
#include <sstream>

namespace OpenXcom
{

namespace Options
{
bool fpsSoldierReadiness = false;
bool fpsFriendlyFireWarning = true;
constexpr SDL_Keycode IsoReachDefault = SDLK_QUOTE;
SDL_Keycode keyFpsIsoReach = IsoReachDefault;
bool fpsController = true, fpsControllerInvertY = false;
bool fpsControllerHints = true, fpsControllerGyro = false;
int fpsControllerProfile = 0, fpsControllerGyroSpeed = 5;
int fpsControllerDeadzone = 18, fpsControllerPointerSpeed = 5, fpsControllerLookSpeed = 5;
}

namespace FirstPerson
{

bool scriptedAcid(const Mod *mod, const RuleItem *item)
{
	if (!mod || !item || !mod->getFirstPerson().twots()) return false;
	const auto tag = mod->getScriptGlobal()->getTag<ScriptValues<RuleItem>::Tag>("Tag.ACID_STRENGTH");
	return tag && item->getScriptValuesRaw().get(tag) > 0;
}

namespace
{

/// The Meta Quest build (Android): a few settings start otherwise there (its CPU; the owner's choices).
#ifdef __ANDROID__
const bool QuestBuild = true;
#else
const bool QuestBuild = false;
#endif
/// The Quest build (its version code) whose changed defaults optionsLoaded sets once on a profile from before it.
const int QuestDefaultsVersion = 124;

/**
 * How many of the mod's 3D views there are: modes made (see create) and not yet destroyed; one
 * or more, a battle with the mod's view is on. For the rule fixes that come with the mod (see
 * keepsFacingOnOwnTile), which units ask without a way to the battle's screen.
 * (A count, not a switch. A save loaded during a battle makes the new battle's screen, and its
 * mode, before the old one closes: a switch set by the new one was cleared by the old one a frame
 * later, and for the rest of that battle the rule fixes were off: a shot at a wall the soldier
 * stood against turned him south again, the view with him: "Shoot this wall (spoiler, it spins
 * you around)", a player, GitHub issue #255.)
 * @return The count.
 */
int &viewsAlive()
{
	static int count = 0;
	return count;
}

/**
 * A key option of the add-on's, as the build's SDL has it: SDL 1.2's key code is a type of its
 * own (OptionInfo takes it as a key), SDL2's a plain number, which OptionInfo would take for a
 * number setting (the Controls list wouldn't show it, the Settings list would, as a number); the
 * SDL2 build's core has KeyOptionInfo for keys.
 * @param owner Whose option it is.
 * @param id Its name in options.cfg.
 * @param key The key it sets.
 * @param def Its default key.
 * @param desc Its description's string.
 * @param cat Its category's string.
 * @return The option.
 */
OptionInfo keyOption(OptionOwner owner, const std::string &id, SDL_Keycode *key, SDL_Keycode def, const std::string &desc, const std::string &cat)
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	return KeyOptionInfo(owner, id, key, def, desc, cat);
#else
	return OptionInfo(owner, id, key, def, desc, cat);
#endif
}

}

/**
 * Creates the first-person mode for a battlescape screen, but only when an active mod switches
 * the add-on on (`firstPerson: enabled: true`). Without such a mod the battlescape gets no mode
 * at all, and the calls below that take the mode do nothing, so the game plays exactly as
 * without the add-on.
 * @param game The game.
 * @param state The battlescape screen the mode belongs to.
 * @return The new mode, or nullptr when no active mod enables the add-on.
 */
static void forgetOverkillVerdict();

FirstPersonMode *create(Game *game, BattlescapeState *state)
{
	shotStarted(); // discard any interrupted round from the previous battle
	forgetOverkillVerdict(); // (setting "Obliteration": the loaded mods asked again, see modHasOverkill)
	if (!game->getMod()->getFirstPerson().isEnabled())
	{
		return nullptr;
	}
	++viewsAlive();
	return new FirstPersonMode(game, state);
}

/**
 * Destroys the first-person mode when its battlescape screen closes (nullptr is fine).
 * @param mode The mode, or nullptr.
 */
void destroy(FirstPersonMode *mode)
{
	if (mode)
	{
		viewsAlive() = std::max(0, viewsAlive() - 1);
	}
	delete mode;
}

/**
 * Does a unit keep its facing when it turns to a point on its own tile, straight above or below
 * it (BattleUnit::directionTo)? The game turned it south (atan2(0, -0)), so shooting at a wall it
 * stood against, or the floor at its feet, cost a turn first; in a battle with the mod's 3D view
 * it keeps its facing (and a turret its own). Without the mod, the game's own way.
 * @return True in a battle with the mod's 3D view.
 */
bool keepsFacingOnOwnTile()
{
	return viewsAlive() > 0;
}

// #363. X-Com Files gives fixed defences alwaysVisible armour. That also
// opens the hidden-movement veil and reveals the current facing. Use the
// normal sight flag for stationary hostiles in an OpenXcom3D battle.
// Mobile units, friendly markers and battles without the add-on keep OXCE rules.
bool requiresSquadSight(const BattleUnit &unit)
{
	return viewsAlive() > 0 && unit.getFaction() == FACTION_HOSTILE && !unit.getArmor()->allowsMoving();
}

/**
 * Does the game's auto-equip (soldiers with no saved loadout: a New Battle's, or never equipped)
 * hand out guns before melee weapons, the strongest first (setting "Auto-equip guns
 * first", a player's report, GitHub issue #46: soldiers in XPiratez and X-Com Files spawned with
 * claws, shovels and swords)? OXCE counts a two-handed melee weapon as a rifle, handed out first,
 * and offers the craft's kit in no fixed order. Off (the default), OXCE's own way, unchanged.
 * @param mod The game's rules (the setting only with the OpenXcom3D mod on).
 * @return True if guns come first.
 */
bool autoEquipGunsFirst(const Mod *mod)
{
	return Options::fpsAutoEquipGunsFirst && mod && mod->getFirstPerson().isEnabled();
}

/**
 * The main menu with the mod on: its mod version and engine revision in small letters
 * just right of the title's first line, "OpenXcom3D", its foot on the big letters' foot (a player,
 * GitHub issue #69: without the AppImage's name, no telling the version; the owner: "a smaller
 * space and our version number besides OpenXcom3D", then "Make the version no. Smaller"). A text
 * of its own (one text has one size a line), added to the menu like its others.
 * @param state The main menu.
 * @param title Its title (centred, big, its first line the mod's name).
 * @param mod The game's rules.
 */
void addMenuVersion(State *state, Text *title, const Mod *mod)
{
	if (!state || !title || !mod || !mod->getFirstPerson().isEnabled())
	{
		return;
	}
	const auto &mods = Options::getModInfos();
	const auto found = mods.find("OpenXcom3D");
	if (found == mods.end())
	{
		return;
	}
	// Use a separate line below the engine title for long versions or wide mod fonts.
	Text *version = new Text(title->getWidth(), MenuVersionHeight);
	state->add(version, "text", "mainMenu");
	version->setSmall();
	// Only the suffix is shown in game. The log and -version retain the whole SHA.
	const std::string revision = OX3D_REVISION;
	version->setText(found->second.getVersion() + " / " + (revision.size() >= 40 ? revision.substr(revision.size() - 2) : revision));
	const int start = (title->getWidth() + title->getTextWidth(0)) / 2 + MenuVersionGap;
	if (start + version->getTextWidth() <= title->getWidth() - 8)
	{
		version->setWidth(title->getWidth() - start);
		version->setX(title->getX() + start);
		version->setY(title->getY() + MenuVersionDrop);
	}
	else
	{
		version->setAlign(ALIGN_CENTER);
		version->setX(title->getX());
		version->setY(title->getY() + title->getHeight());
	}
}

// Only inspect the launcher's own package. UFO/TFTD data, user profiles and
// third-party mods are routinely shared across releases, even on a clean install.
static std::string mixedInstallEvidence(std::string data)
{
	std::replace(data.begin(), data.end(), '\\', '/');
	if (data.empty()) return {};
	if (data.back() != '/') data += '/';
	const auto endsWith = [&](const std::string &tail) {
		return data.size() >= tail.size() && data.compare(data.size() - tail.size(), tail.size(), tail) == 0;
	};
	if (!endsWith("/data/")) return {};
	const std::string mac = "OpenXcom3D.app/Contents/Resources/data/";
	const bool app = endsWith("/" + mac);
	const std::string root = data.substr(0, data.size() - (app ? mac.size() : 5));
	const auto has = [&](const char *name) {
		const std::string path = root + name;
		// On Windows fileExists also accepts directories, including one named OpenXcom.
		return CrossPlatform::fileExists(path) && !CrossPlatform::folderExists(path);
	};
	if (app)
	{
		// Moving just the app into /Applications must not flag neighbouring apps.
		if (!has("Play-UFO.command") || !has("openxcom3d.patch")) return {};
	}
	else if (!(has("play.bat") && has("bin/openxcom.exe")) && !(has("play.sh") && has("bin/openxcom")))
		return {};

	// Our executable belongs in bin/ (or inside the Mac app). Stock bundles
	// often leave their own executable or a second set of engine data here.
	for (const char *file : {"OpenXcom.exe", "OpenXcomEx.exe", "OpenXcom3D.exe", "bin/OpenXcomEx.exe", "openxcom"})
		if (has(file)) return file;
	if (has("common/Language/en-US.yml") && has("standard/xcom1/metadata.yml")) return "common + standard";
	if (has("bin/common/Language/en-US.yml") && has("bin/standard/xcom1/metadata.yml")) return "bin/common + standard";
	return {};
}

// Remember only the relative clue, never a personal path. A clean launch
// clears it so a later mix-up gets a warning of its own.
static std::string lastInstallWarning;

bool warnMixedInstall(Game *game, State *menu)
{
	static bool checked = false;
	if (checked) return false;
	checked = true;
	const std::string found = mixedInstallEvidence(Options::getDataFolder());
	if (found == lastInstallWarning) return false;
	lastInstallWarning = found;
	if (found.empty()) return false;

	Log(LOG_WARNING) << "Possible mixed OpenXcom3D installation. Found " << found << ". Extract the release into an empty folder.";
	const auto *style = game->getMod()->getInterface("errorMessages");
	game->pushState(new ErrorMessageState(menu->tr("STR_OX3D_MIXED_INSTALL").arg(found), menu->getPalette(),
		style->getElement("geoscapeColor")->color, "BACK01.SCR", style->getElement("geoscapePalette")->color));
	return true;
}

/**
 * How a weapon ranks for the auto-equip's order (setting "Auto-equip guns first"): direct fire
 * before launchers, then the harder-hitting first. Its rounds are the ammo its shots (aimed, snap
 * or auto) fire, the ones for it in the craft's kit, or failing that any it takes, or the gun
 * itself when it needs no ammo. It's a launcher when its shots arc or every round of it is an
 * area blast (a damage type with a radius: rockets, mortar bombs, grenades); its power is one
 * round's, the strongest direct round's (or the strongest blast's, for a launcher): bursts and
 * pellets mostly miss at range, and counted in they put shotguns and miniguns before heavy plasma
 * and cannons. A melee weapon by its own power; anything else at 0.
 */
struct AutoEquipRank
{
	bool launcher = false; ///< arcing, or only blasts: handed out after the direct-fire guns
	double power = 0.0;    ///< the power of its strongest round
};

/**
 * Ranks a weapon for the auto-equip's order (see AutoEquipRank).
 * @param rule The item.
 * @param items The craft's kit (the ammo in it counts first).
 * @return Whether it's a launcher, and the power of its strongest round.
 */
static AutoEquipRank autoEquipRank(const RuleItem *rule, const std::vector<BattleItem*> &items)
{
	AutoEquipRank rank;
	if (rule->getBattleType() == BT_MELEE)
	{
		rank.power = rule->getPower();
		return rank;
	}
	if (rule->getBattleType() != BT_FIREARM)
	{
		return rank;
	}
	// The rounds its shots fire, by their ammo slots: those in the kit, else any it takes, else
	// the gun itself.
	std::vector<const RuleItem*> rounds;
	const std::pair<const RuleItemAction*, int> actions[3] = { { rule->getConfigAimed(), rule->getCostAimed().Time },
		{ rule->getConfigSnap(), rule->getCostSnap().Time }, { rule->getConfigAuto(), rule->getCostAuto().Time } };
	for (const auto &action : actions)
	{
		if (!action.first || action.second <= 0)
		{
			continue;
		}
		const std::vector<const RuleItem*> *ammo = rule->getCompatibleAmmoForSlot(action.first->ammoSlot);
		if (!ammo || ammo->empty())
		{
			rounds.push_back(rule);
			continue;
		}
		bool anyInKit = false;
		for (const RuleItem *round : *ammo)
		{
			const bool inKit = std::any_of(items.begin(), items.end(), [round](const BattleItem *item) { return item->getRules() == round; });
			if (inKit)
			{
				rounds.push_back(round);
				anyInKit = true;
			}
		}
		if (!anyInKit)
		{
			rounds.insert(rounds.end(), ammo->begin(), ammo->end());
		}
	}
	// Its strongest direct round, else its strongest blast (a launcher).
	double direct = -1.0, blast = -1.0;
	for (const RuleItem *round : rounds)
	{
		double &strongest = round->getDamageType()->isDirect() ? direct : blast;
		strongest = std::max(strongest, (double)round->getPower());
	}
	rank.launcher = rule->getArcingShot() || direct < 0.0;
	rank.power = std::max(0.0, direct >= 0.0 && !rule->getArcingShot() ? direct : std::max(direct, blast));
	return rank;
}

/**
 * The kit offered to the auto-equip in a fixed order (setting "Auto-equip guns first"): the
 * direct-fire guns before the launchers, the harder-hitting first (see autoEquipRank), then the
 * mod's own item order, then by type; so each pass hands out its best first (a player, GitHub
 * issue #76: the mod's order put X-Com Files' bows and old SMGs before its cannons and gauss
 * rifles; the owner: launchers after the direct-fire guns), the same in every battle (OXCE's own
 * order is where the items sit in memory, which changes between builds and runs).
 * @param items The craft's kit.
 */
void sortAutoEquip(std::vector<BattleItem*> &items)
{
	std::map<const RuleItem*, AutoEquipRank> ranks;
	for (const BattleItem *item : items)
	{
		ranks.emplace(item->getRules(), AutoEquipRank());
	}
	for (auto &entry : ranks)
	{
		entry.second = autoEquipRank(entry.first, items);
	}
	std::stable_sort(items.begin(), items.end(), [&ranks](const BattleItem *a, const BattleItem *b)
	{
		const RuleItem *ruleA = a->getRules(), *ruleB = b->getRules();
		const AutoEquipRank &rankA = ranks[ruleA], &rankB = ranks[ruleB];
		if (rankA.launcher != rankB.launcher)
		{
			return !rankA.launcher;
		}
		if (rankA.power != rankB.power)
		{
			return rankA.power > rankB.power;
		}
		if (ruleA->getListOrder() != ruleB->getListOrder())
		{
			return ruleA->getListOrder() < ruleB->getListOrder();
		}
		return ruleA->getType() < ruleB->getType();
	});
}

/**
 * Does this pass of the auto-equip take this item (setting "Auto-equip guns first")? The passes:
 * two-handed guns, one-handed guns, two-handed melee weapons, one-handed melee weapons, ammo, then
 * the rest (AutoEquipLeftoversPass; a flare only when it's dark enough), as OXCE's rifles,
 * pistols, ammo and leftovers but guns first. A gun is a firearm with an aimed, snap or auto shot
 * reaching past AutoEquipGunReach tiles: some mods' melee weapons are firearms whose "shot" is a
 * lunge of a tile or two (XPiratez: staffs and swords 1 to 3 tiles, whips and flamers up to 12,
 * bows from 13, guns 40 and more).
 * @param rule The item.
 * @param pass The pass, 0 to AutoEquipLeftoversPass.
 * @param takeFlares Whether it's dark enough for a flare.
 * @return True if the pass takes it.
 */
bool autoEquipTakes(const RuleItem *rule, int pass, bool takeFlares)
{
	const int AutoEquipGunReach = 12;
	const bool isGun = rule->getBattleType() == BT_FIREARM && rule->getMaxRange() > AutoEquipGunReach &&
		(rule->getCostAimed().Time > 0 || rule->getCostSnap().Time > 0 || rule->getCostAuto().Time > 0);
	switch (pass)
	{
	case 0: return rule->isRifle() && isGun;
	case 1: return rule->isPistol() && isGun;
	case 2: return rule->isRifle() && !isGun;
	case 3: return rule->isPistol() && !isGun;
	case 4: return rule->getBattleType() == BT_AMMO;
	case AutoEquipLeftoversPass: return !rule->isPistol() && !rule->isRifle() && (rule->getBattleType() != BT_FLARE || takeFlares);
	default: return false;
	}
}

/**
 * Gives the first-person mode its per-frame update (movement, camera, the 3D picture), if
 * there is a mode.
 * @param mode The mode, or nullptr.
 */
void think(FirstPersonMode *mode)
{
	if (mode)
	{
		mode->think();
	}
}

/**
 * Each frame before the battle's own think, after the player's input and the map's scrolling: the Live command feed's
 * drone noted where the player left it (its DYNAMIC off: the battle's own camera moves are taken back, see
 * FirstPersonMode::updateFeed), if there is a mode.
 * @param mode The mode, or nullptr.
 */
void beforeBattleThink(FirstPersonMode *mode)
{
	if (mode)
	{
		mode->beforeBattleThink();
	}
}

/**
 * Gives the first-person mode the first look at an input event (keys, mouse), before the
 * battlescape screen handles it.
 * @param mode The mode, or nullptr.
 * @param action The event.
 * @return True if the mode used the event up (the battlescape screen then ignores it).
 */
bool handle(FirstPersonMode *mode, Action *action)
{
	return mode && mode->handle(action);
}

/**
 * Lets the first-person mode draw the battlescape screen its own way (without the classic HUD
 * when that is hidden).
 * @param mode The mode, or nullptr.
 * @return True if the mode drew the screen; false to let the battlescape screen draw it normally.
 */
bool blit(FirstPersonMode *mode)
{
	return mode && mode->blit();
}

/**
 * Asks whether the mouse should be captured right now, so moving it turns the view (mouse look).
 * @param mode The mode, or nullptr.
 * @return True while the 3D view wants mouse look; always false without a mode.
 */
bool wantsMouseCapture(const FirstPersonMode *mode)
{
	return mode && mode->wantsMouseCapture();
}

/**
 * Tells the first-person mode that the battlescape screen was resized. The screen has already
 * moved all its surfaces (its HUD to the middle and the bottom), ours among them; the mode puts
 * its own back where they belong and remakes the 3D view at the new size.
 * @param mode The mode, or nullptr.
 * @param widthChange How much wider the screen got, in pixels (negative when narrower).
 * @param heightChange How much taller the screen got, in pixels (negative when shorter).
 */
void resized(FirstPersonMode *mode, int widthChange, int heightChange)
{
	if (mode)
	{
		mode->resized(widthChange, heightChange);
	}
}

// The Ufopaedia key is listed under Geoscape, but also works during a battle.
static bool battleKeyTaken(SDL_Keycode key, const SDL_Keycode *except = nullptr)
{
	for (const OptionInfo &option : Options::getOptionInfo())
	{
		if (option.type() != OPTION_KEY || option.asKey() == except || *option.asKey() != key) continue;
		if (option.owner() == OPTION_OTHER || option.category() == "STR_BATTLESCAPE" ||
			option.category() == "STR_GENERAL" || option.asKey() == &Options::keyGeoUfopedia) return true;
	}
	return false;
}

/**
 * Settles settings that take their first value from an older one, once the options are loaded
 * (called when a battle or the 3D VIEW tab opens): the smoke (Original, Modern) from 0.9's
 * "See-through smoke": YES gives Modern, NO Original (1.0's Solid becomes Original too); the
 * akimbo (Off,
 * Full, Realistic) from 1.08's "Full akimbo" and "Realistic akimbo" (and with akimbo Off, those
 * two, which now tell whether it's on just now, off: a hand-edited profile can't have two guns
 * fire with the setting Off, the akimbo key refusing to switch them off); and 1.0's next fire
 * mode key, when the player had moved it off F (F is the flashlight now), once.
 */
void settleOptions()
{
	const int keyDefaultsLoaded = Options::fpsKeyDefaults; // (how far the profile had come: see the 3DIso resolution below)
	Options::fpsSmoke = smokeMode();
	Options::fpsAkimbo = akimboChoice();
	if (Options::fpsAkimbo == 0)
	{
		Options::fpsDualWield = Options::fpsAkimboRealistic = false;
	}
	if (Options::keyFpsNextMode != SDLK_f)
	{
		Options::keyFpsNextFireMode = Options::keyFpsNextMode;
		Options::keyFpsNextMode = SDLK_f;
	}
	// The second key for the isometric / 3D switch is V by default, which the auto shot had; the auto shot has no key
	// by default. So too on a profile from before (the owner: "The V key should be bound to 3d view by default and
	// auto key unbound"; such a profile kept the auto shot on V for a while, and had no second key for the switch).
	// Once (the option "fpsKeyDefaults" keeps that it was done): a profile with the auto shot on V has no key for the
	// auto shot, and V is the switch's second key where it has none. After that the two keys are the player's own.
	if (Options::fpsKeyDefaults < 1)
	{
		if (Options::keyFpsModeAuto == SDLK_v)
		{
			Options::keyFpsModeAuto = SDLK_UNKNOWN;
			if (Options::keyBattleFirstPerson2 == SDLK_UNKNOWN) Options::keyBattleFirstPerson2 = SDLK_v;
		}
		Options::fpsKeyDefaults = 1;
	}
	// And the tactical map's wheel goes up and down the map's levels (the owner: "for minimap the wheel should
	// rather change levels of map and not zoom"; Ctrl and the wheel zoom): the setting "Tactical map: wheel changes
	// level" is on by default, and a profile from before, written with the old default, is given it once too.
	if (Options::fpsKeyDefaults < 2)
	{
		Options::fpsMapWheelLevels = true;
		Options::fpsKeyDefaults = 2;
	}
	// 3DIso's keys have none by default but its art's F11 (the owner: "Unbind all buttons in 3DIso by default except F11"):
	// a profile from before, with the first defaults, has them taken away once; a key the player gave one stays.
	if (Options::fpsKeyDefaults < 3)
	{
		const std::pair<SDLKey*, SDLKey> firstDefaults[] = { { &Options::keyFpsIsoZoomIn, SDLK_EQUALS }, { &Options::keyFpsIsoZoomOut, SDLK_MINUS },
			{ &Options::keyFpsIsoTurnLeft, SDLK_LEFTBRACKET }, { &Options::keyFpsIsoTurnRight, SDLK_RIGHTBRACKET },
			{ &Options::keyFpsIsoTiltFlatter, SDLK_SEMICOLON }, { &Options::keyFpsIsoTiltSteeper, SDLK_QUOTE }, { &Options::keyFpsIsoFree, SDLK_SLASH } };
		for (const auto &key : firstDefaults)
		{
			if (*key.first == key.second) *key.first = SDLK_UNKNOWN;
		}
		Options::fpsKeyDefaults = 3;
	}
	// A player's default keys (GitHub issue #299, the owner's word): the 3D HUD on ] (P had it), en passant on P (~ had it),
	// the previous soldier on ~ (next to Tab, the next soldier's: "for effortless swapping"), and the emergency climb on
	// the comma, which the snap turns lose (the owner: "Comma climbs, snap turns unbound"; the period with it). Once, for
	// a profile from before: a key still at its old default goes to its new one where no other control in a battle has that
	// key (the 3D view's, the battlescape's and the game's general ones: P is the Geoscape's and the bases' too).
	if (Options::fpsKeyDefaults < 4)
	{
		const struct { SDLKey *key; SDLKey was, now; } moves[] = { { &Options::keyFpsTurnLeft, SDLK_COMMA, SDLK_UNKNOWN },
			{ &Options::keyFpsTurnRight, SDLK_PERIOD, SDLK_UNKNOWN }, { &Options::keyFpsHideHud, SDLK_p, SDLK_RIGHTBRACKET },
			{ &Options::keyFpsEnPassant, SDLK_BACKQUOTE, SDLK_p }, { &Options::keyBattlePrevUnit, SDLK_UNKNOWN, SDLK_BACKQUOTE },
			{ &Options::keyFpsEmergencyClimb, SDLK_UNKNOWN, SDLK_COMMA } };
		for (const auto &move : moves)
		{
			if (*move.key == move.was && (move.now == SDLK_UNKNOWN || !battleKeyTaken(move.now))) *move.key = move.now;
		}
		Options::fpsKeyDefaults = 4;
	}
	// U opens the UFOpedia in 3D as on the map (a player, GitHub issue #301: "U key in first person should open
	// ufopedia, not zoom"; the owner's word): the zoom key, U by default until then, has none; the right button zooms.
	// Once, for a profile from before: the zoom key still on the UFOpedia's key is taken off it.
	if (Options::fpsKeyDefaults < 5)
	{
		if (Options::keyFpsZoom != SDLK_UNKNOWN && Options::keyFpsZoom == Options::keyGeoUfopedia) Options::keyFpsZoom = SDLK_UNKNOWN;
		Options::fpsKeyDefaults = 5;
	}
	// 3DIso at 2x the Battlescape's size by default (the owner, GitHub issue #288: "lets have 3DIso default resolution at
	// 2x"; for 1.18, "Move to 2x once"): a profile from 1.17 or before, which had no 2x, still on the Battlescape's size
	// (1.17's default) is given 2x, once; the display's size stays. Such a profile had at most the third of these steps
	// (1.18-experimental-2 brought the fourth, experimental-4 the 2x); a later one on the Battlescape's size chose it.
	if (Options::fpsKeyDefaults < 6)
	{
		if (keyDefaultsLoaded < 4 && Options::fpsIsoResolution == 0) Options::fpsIsoResolution = 2;
		Options::fpsKeyDefaults = 6;
	}
	// #355: repair the old U collision once. Respect custom bindings and a deliberate unbind.
	// Older profiles without a range entry also pick up the new default, which may be occupied.
	if (Options::fpsKeyDefaults < 7)
	{
		auto &reach = Options::keyFpsIsoReach;
		if (reach == SDLK_u && reach == Options::keyGeoUfopedia) reach = Options::IsoReachDefault;
		if (reach == Options::IsoReachDefault && battleKeyTaken(reach, &reach)) reach = SDLK_UNKNOWN;
		Options::fpsKeyDefaults = 7;
	}
	// (both on one key, by the player's hand: it is the switch's, in the 3D view too)
	if (Options::keyBattleFirstPerson2 != SDLK_UNKNOWN && Options::keyBattleFirstPerson2 == Options::keyFpsModeAuto)
	{
		Options::keyFpsModeAuto = SDLK_UNKNOWN;
	}
	// The rows that set several settings since the owner's critical pass (OptionsFirstPersonState, foldedChoice) have no
	// choice for two mixes a profile may have from before, by hand: the isometric view's tactical map without the 3D
	// view's, and see-through corpses without see-through crops. Each is given the other too (the row's last choice),
	// so nothing the player had switched on goes. On a desktop "Sprite upscaling" is Off or Finest: Smooth and Smooth +
	// detail are Finest (the Meta Quest keeps its four).
	if (Options::fpsTacticalMapIso && !Options::fpsTacticalMap) Options::fpsTacticalMap = true;
	if (Options::fpsSeeThroughCorpses && !Options::fpsSeeThroughCrops) Options::fpsSeeThroughCrops = true;
	if (!QuestBuild && (Options::fpsSpriteUpscale == 1 || Options::fpsSpriteUpscale == 2)) Options::fpsSpriteUpscale = 3;
	fixHiddenSettings();
	settlePresets(); // (after the akimbo setting has its value: the gameplay presets set it)
}

namespace
{

/// How a setting is kept off the 3D VIEW tab (see HiddenSettings).
enum HiddenAs
{
	HIDDEN_FIXED,     // not listed, and always at its default: a profile with another value is given the default
	HIDDEN_FOLDED,    // not listed: another setting's row sets it with its own (OptionsFirstPersonState, foldedChoice)
	HIDDEN_ELSEWHERE, // not listed: one of the game's own, on its own tab or key, left as the player has it
	HIDDEN_DESKTOP,   // the Meta Quest build's alone: listed there; on a desktop not listed, and always at its default
};

/// The settings the 3D VIEW tab doesn't list (the owner's critical pass of 2026-11-24: "keep all the hidden options
/// in code easily accessible if we need them in the future"). Each is an option as before, with its code, its texts
/// and its line in the profile; only its row is gone. To bring one back, take its line out of this table. Run with
/// OPENXCOM3D_ALL_SETTINGS=1, the tab lists every one and leaves each as the profile has it (to try one out; the
/// test suite runs that way).
const struct { const char *id; HiddenAs as; } HiddenSettings[] = {
	{ "fpsEachPellet", HIDDEN_FIXED },          // a fix, no taste: each of a shotgun's pellets on its own, none lost when the first leaves the map
	{ "fpsPelletsInFlight", HIDDEN_FIXED },     // the pellets seen flying (no one wants them invisible)
	{ "fpsSmoothFire", HIDDEN_FIXED },          // the flames smooth (off: the dot-by-dot look from before 1.14)
	{ "fpsMeleeFloors", HIDDEN_FIXED },         // floors struck too, with "Melee hits walls and downed"
	{ "fpsFallenSoldierCamera", HIDDEN_FIXED }, // the camera of a soldier who falls, as the other cameras of the aliens' turn
	{ "fpsFacingIcons", HIDDEN_FIXED },         // the facing icons, shown only while their key (Left Alt) is held anyway
	{ "fpsMiddleClickIdentify", HIDDEN_FIXED }, // the middle click on a unit as on the map
	{ "fpsCraftIcons", HIDDEN_FIXED },          // a craft's own icon, only where the mod has one
	{ "fpsFalling", HIDDEN_FIXED },             // A ledge is always walkable. Fall damage controls the warning and consequences.
	{ "fpsFallWhenFlightStops", HIDDEN_FIXED }, // Cutting power in midair follows the same gravity rules.
	{ "fpsSafeLanding", HIDDEN_FIXED },         // the stop before a step into the sea or a fall to death
	{ "fpsLiftBeams", HIDDEN_FIXED },           // the lifts' beams, with "Particles" (which they need)
	{ "fpsEyeLower", HIDDEN_FIXED },            // the eye 3 voxels below the game's eye height
	{ "fpsGhostOpacity", HIDDEN_FIXED },        // the parts without shape at 50%
	{ "fpsMapWheelLevels", HIDDEN_FIXED },      // the tactical map's wheel goes up and down its levels (Ctrl and the wheel zoom)
	{ "fpsHitFlash", HIDDEN_FIXED },            // a unit hit flashes, with "Muzzle flashes" (which says so: flashes from gunfire, hits and blasts)
	{ "fpsForceArcing", HIDDEN_FIXED },         // an arcing shot the game would refuse fires anyway (the owner's call)
	{ "fpsRightClickDoors", HIDDEN_FIXED },     // a right click on a door opens it, as on the map (the owner's call)
	{ "fpsWallPaint", HIDDEN_FIXED },           // All rooms: every wall's face the map never shows in the paint of the side it faces (GitHub issue #264: "lets have All rooms always")
	{ "fpsAkimboVolley", HIDDEN_FOLDED },       // into Akimbo, retaining preset and key bindings
	{ "fpsUnderwaterBlood", HIDDEN_FOLDED },    // into Gore
	{ "fpsObliterationLens", HIDDEN_FOLDED },   // into Gore
	{ "fpsTacticalMapIso", HIDDEN_FOLDED },     // into "Tactical map": Off, In 3D, Both views
	{ "fpsCrosshairCosts", HIDDEN_FOLDED },     // into "Shot info": Off, Basic, Costs, Damage, Full
	{ "fpsCrosshairDamage", HIDDEN_FOLDED },    // the same
	{ "fpsAlienTurnFacing", HIDDEN_FOLDED },    // into "Alien turn": Map, 3D, Facing
	{ "fpsSoftShadows", HIDDEN_FOLDED },        // into "Shadows": Off, On, and on the card Soft, Lamps, Soft+lamps
	{ "fpsAllLightShadows", HIDDEN_FOLDED },    // the same
	{ "fpsSeeThroughCorpses", HIDDEN_FOLDED },  // into "See-through": Off, Crops, All (the owner's call: one row for both)
	{ "fpsFlightCostOverride", HIDDEN_FOLDED }, // into "Flight cost per level": Rules, 0 to 24
	{ "fpsDamageOverkill", HIDDEN_FOLDED },     // into "Damage numbers": Off, On, Overkill (GitHub issue #262)
	{ "fpsBlastBubble", HIDDEN_FOLDED },        // into "Blast radius": Off, Ring, Bubble (GitHub issue #291)
	{ "fpsObliterationClassic", HIDDEN_FOLDED }, // into "Obliteration": Off, On, Override (GitHub issue #310: "1 obliteration option")
	{ "fpsObliterationAllMods", HIDDEN_FOLDED }, // the same (Override; folded into the one above since GitHub issue #296, apart again)
	{ "FPS", HIDDEN_ELSEWHERE },                // the game's frame rate limit (its own General tab)
	// ("fpsCounter", the game's frame counter (F7): listed again under the graphics card's section, the owner's word)
	{ "fpsVrMode", HIDDEN_DESKTOP },            // VR: the Meta Quest's (a desktop has no headset; VR mode Off)
	{ "fpsVrEyeSize", HIDDEN_DESKTOP },
	{ "fpsVrWeapon", HIDDEN_DESKTOP },
	{ "fpsVrTurning", HIDDEN_DESKTOP },
	{ "fpsVrLaser", HIDDEN_DESKTOP },
	{ "fpsVrSmoothing", HIDDEN_DESKTOP },
	{ "fpsVrFoveation", HIDDEN_DESKTOP },
	{ "fpsVrCardEyes", HIDDEN_DESKTOP },
};

/// Does the tab list every setting, hidden ones too (OPENXCOM3D_ALL_SETTINGS=1)?
bool allSettingsListed()
{
	static const bool listed = getenv("OPENXCOM3D_ALL_SETTINGS") && std::strcmp(getenv("OPENXCOM3D_ALL_SETTINGS"), "1") == 0;
	return listed;
}

/// How a setting is hidden (see HiddenSettings), if it is: true and its way, else false.
bool hiddenAs(const std::string &id, HiddenAs &as)
{
	for (const auto &hidden : HiddenSettings)
	{
		if (id == hidden.id && (hidden.as != HIDDEN_DESKTOP || !QuestBuild))
		{
			as = hidden.as;
			return true;
		}
	}
	return false;
}

}

/// Setting "Obliteration" (On, Override): a unit's health must go below minus this share of its full health for it to
/// leave no corpse (see overKillShare).
const float ClassicOverKill = 0.75f;

/**
 * Does a mod set give any weapon overkill of its own: an item that hurts (a weapon, its ammunition, a grenade, a blade:
 * its power, or its melee power, above 0) whose damage type (or melee one) doesn't ignore it (the big mods' `damageAlter:
 * IgnoreOverKill: false`)? The original games' own damage types all ignore it. (Not every item: one that hurts no one
 * keeps a damage type nobody set, which ignores nothing.) Found once a battle: the game may load other mods between two
 * (it made the rules again, likely at the very same address: so not kept by the address alone, see forgetOverkillVerdict).
 * @param mod The game's rules.
 * @return True if some item has overkill.
 */
static bool ClassicOverkillHere = false; // (the last mod a hit was asked of has no overkill of its own: the setting holds, see overKillShare)
static const Mod *OverkillModKnown = nullptr;
static bool OverkillModHas = false;

/// Setting "Obliteration": the loaded mods are asked again whether they have overkill of their own (a
/// battle starting, see FirstPerson::create).
static void forgetOverkillVerdict()
{
	OverkillModKnown = nullptr;
	ClassicOverkillHere = false;
}

static bool modHasOverkill(const Mod *mod)
{
	const Mod *&known = OverkillModKnown;
	bool &has = OverkillModHas;
	if (mod == known) { ClassicOverkillHere = !has; return has; }
	known = mod;
	has = false;
	for (const std::string &name : mod->getItemsList())
	{
		const RuleItem *item = mod->getItem(name);
		if (!item) continue;
		const BattleType battle = item->getBattleType();
		const bool hurts = battle == BT_FIREARM || battle == BT_AMMO || battle == BT_GRENADE || battle == BT_PROXIMITYGRENADE || battle == BT_MELEE;
		const RuleDamageType *damage = item->getDamageType(), *melee = item->getMeleeType();
		if ((hurts && item->getPower() > 0 && damage && !damage->IgnoreOverKill) || (item->getMeleePower() > 0 && melee && !melee->IgnoreOverKill))
		{
			Log(LOG_VERBOSE) << "OpenXcom3D: \"Obliteration\" On stays out: " << name << " has overkill of its own (the loaded mods set it; with Override their explosives, lasers and plasma without it get it)";
			has = true;
			break;
		}
	}
	ClassicOverkillHere = !has;
	return has;
}

/**
 * Setting "Obliteration" (On, Override): how far below 0 a unit's health must go, as a share of its full health, for
 * it to leave no corpse (BattleUnit::getOverKillDamage): with the setting, where it holds (see overkillDamageType),
 * ClassicOverKill (the owner: "Make it 75%"; OXCE's 0.5 for every armour of the original games made a plasma squad
 * lose most corpses; XPiratez's armours have 0.75 to 1, The X-Com Files' 1.5); else the armour's own.
 * @param armorShare The unit's armour's share.
 * @return The share to go by.
 */
float overKillShare(float armorShare)
{
	return Options::fpsObliterationClassic && ClassicOverkillHere ? ClassicOverKill : armorShare;
}

/// A block below a hole is ground when every layer of its shape has at least this many of its 256 voxels solid (see solidGroundBelow).
const int SolidGroundVoxelsLeast = 240;

/**
 * Is the tile below a hole the top of solid ground (Tile::hasNoFloor)? The game counts a tile whose floor is gone as
 * having one only where the tile below is raised to its top (terrain level -24); a solid block that fills its tile
 * (a big wall "block", solid in every layer of its shape, that no one walks into) but is drawn with terrain level 0 didn't count,
 * so a unit whose floor melted over the rock under XPiratez's sewers fell into the rock, stuck there for good, and one
 * that came after it fell in on top and knocked it out (GitHub issue #266). Such a block's top is ground now: the hole
 * is walked over at the block's top, as the map draws it. Only with OpenXcom3D's mod on.
 * @param mod The game's rules.
 * @param below The tile under the hole.
 * @return True if its object is solid ground to stand on.
 */
bool solidGroundBelow(const Mod *mod, const Tile *below)
{
	if (!mod || !below || !mod->getFirstPerson().isEnabled())
	{
		return false;
	}
	const MapData *object = below->getMapData(O_OBJECT);
	if (!object || object->getBigWall() != Pathfinding::BLOCK || object->getTUCost(MT_WALK) < Pathfinding::INVALID_MOVE_COST)
	{
		return false;
	}
	// (solid from its foot to its top, filling the tile: every layer of its shape a full one, a few voxels short at the most;
	// a UFO hull's diagonal or a slab, solid in every layer too but a thin line or a strip of it, is no ground to stand on)
	const std::vector<Uint16> *voxels = mod->getVoxelData();
	for (int layer = 0; layer < 12; ++layer)
	{
		const size_t loft = object->getLoftID(layer);
		if (loft == 0 || !voxels || (loft + 1) * 16 > voxels->size()) return false;
		int solid = 0;
		for (int row = 0; row < 16; ++row)
		{
			for (Uint16 bits = (*voxels)[loft * 16 + row]; bits; bits &= (Uint16)(bits - 1)) ++solid;
		}
		if (solid < SolidGroundVoxelsLeast) return false;
	}
	return true;
}

/**
 * Setting "Obliteration", On or Override (once "Obliteration in UFO and TFTD", then "Universal obliteration"): the
 * damage type a hit goes by (see TileEngine::hitUnit). With the setting on, in every game and mod, an explosion's, a laser's and plasma's damage types
 * (TFTD's Gauss is the laser's, Sonic the plasma's) and a heavy armour-piercing bullet's don't ignore overkill, as XPiratez and The X-Com Files give theirs (their overkill is on 137 of XPiratez's 200 explosives, 52 of its
 * 69 plasma weapons, 19 of its 83 lasers; The X-Com Files': 54 of 94, 33 of 38, 40 of 50; seldom a bullet, a blade or
 * a stun): a unit they take below minus ClassicOverKill of its health (see overKillShare) dies leaving no corpse, as
 * the map burns it, and with "Obliteration" bursts in 3D. Only with OpenXcom3D's mod on. An explosion's, a laser's or
 * plasma's hit with less damage than ObliterationDamageLeast gets none (see overkillHeldBack): the unit keeps its corpse.
 * @param mod The game's rules.
 * @param type The hit's damage type.
 * @param scratch Room for an altered copy.
 * @param roundPower The power of the round that hit (its ammunition's, or the weapon's own; 0 none): an armour-piercing bullet's
 *   has overkill from BulletBurstsFromPower.
 * @param damage The hit's damage, as the game rolled it (before the unit's resistance and armour).
 * @return The type to go by: the hit's own, or the copy with overkill.
 */
/// The least power of the round (its ammunition's, or the weapon's own) whose armour-piercing bullet "Obliteration" (On, Override)
/// lets burst a unit (see overkillDamageType): a heavy cannon's shell (56), TFTD's gas cannon's (60) and hydro-jet cannon's (52),
/// a mod's rail gun's; not a rifle's (30), a pistol's (26), TFTD's dart guns' (26) or jet harpoon's (32), nor the
/// auto-cannon's (42). The owner: "normal rifles/pistols should not cause obliterations!"
const int BulletBurstsFromPower = 50;
/// The least damage of a hit (as the game rolled it, before the unit's resistance and armour) that bursts a unit past its
/// overkill (a tester, GitHub issue #307: "Plasma, laser, explosive, don't gib under 50 ... better suits a lot of mods with
/// lower power plasma or lasers"). Under it the explosions, lasers and plasma "Obliteration" gives overkill leave
/// the unit its corpse (see overkillHeldBack). Native mod overkill always follows OXCE's corpse decision.
const int ObliterationDamageLeast = 50;

/**
 * Setting "Obliteration" (GitHub issue #310, a player: "1 obliteration option, with settings off, on, over-ride mod"): does
 * its rule for the original games' explosives, lasers, plasma and heavy rounds hold in these rules (see overkillDamageType)?
 * On: where no loaded mod gives any weapon overkill of its own (UFO, TFTD, a mod without it); Override: in such a mod
 * too, for its weapons without it ("only alters weapons with literally no obliteration"). Off: never. Only with OpenXcom3D's
 * mod on.
 * @param mod The game's rules.
 */
static bool universalObliterationHere(const Mod *mod)
{
	if (!Options::fpsObliterationClassic || !mod || !mod->getFirstPerson().isEnabled()) return false;
	const bool own = modHasOverkill(mod); // (notes whether the original games' share holds here: see overKillShare)
	return Options::fpsObliterationAllMods || !own;
}

/**
 * Setting "Obliteration" (On, Override): does it hold back the overkill it gives a hit's damage type (see overkillDamageType)? An
 * explosion's, a laser's or plasma's (with none of the mod's own) under ObliterationDamageLeast of damage. Only with
 * OpenXcom3D's mod on.
 * @param mod The game's rules.
 * @param type The hit's damage type, the mod's own.
 * @param damage The hit's damage, as the game rolled it.
 * @return True if the hit goes without overkill.
 */
static bool overkillHeldBack(const Mod *mod, const RuleDamageType *type, int damage)
{
	return universalObliterationHere(mod) && type && type->IgnoreOverKill && damage < ObliterationDamageLeast
		&& (type->ResistType == DT_HE || type->ResistType == DT_LASER || type->ResistType == DT_PLASMA);
}

const RuleDamageType *overkillDamageType(const Mod *mod, const RuleDamageType *type, RuleDamageType &scratch, int roundPower, int damage)
{
	// (Off, or OpenXcom3D's mod off, or On in a mod with overkill of its own: the game's own rules, see overKillShare. With
	// Override in such a mod too, for its explosives, lasers and plasma that have none; its armours' shares as it sets
	// them, see overKillShare: the owner, GitHub issue #284. Once the setting "Obliteration in every mod"; folded into one
	// setting by GitHub issue #296 ("no need for 2 settings"), a choice of the one row since GitHub issue #310.)
	ClassicOverkillHere = false;
	if (!type || !universalObliterationHere(mod)) return type;
	if (!type->IgnoreOverKill) return type;
	// (bullets too, armour-piercing: a rail gun's, a gauss gun's, a heavy cannon's shell; a
	// player, GitHub issue #296: Final Mod Pack's heavy railgun "cannot, even when rolling upwards of 200 damage", where
	// XPiratez's heavy gauss bursts a unit; the owner: "Add bullets only". The overkill share still takes a hit far below
	// 0 health: a rifle's rarely gets there, a rail gun's does. Only a heavy round's, BulletBurstsFromPower and more: a
	// rifle's or a pistol's burst a unit now and then, the owner: "normal rifles/pistols should not cause obliterations!")
	const bool bullet = type->ResistType == DT_AP && roundPower >= BulletBurstsFromPower;
	if (type->ResistType != DT_HE && type->ResistType != DT_LASER && type->ResistType != DT_PLASMA && !bullet) return type;
	if (overkillHeldBack(mod, type, damage)) return type; // (a weak plasma pistol's shot, a blast's edge: GitHub issue #307)
	scratch = *type;
	scratch.IgnoreOverKill = false;
	return &scratch;
}

/**
 * Whether the 3D VIEW tab leaves a setting out (see HiddenSettings; none with OPENXCOM3D_ALL_SETTINGS=1).
 * @param id The setting's option.
 */
bool isHiddenSetting(const std::string &id)
{
	HiddenAs as;
	return !allSettingsListed() && hiddenAs(id, as);
}

/**
 * Gives each setting the tab leaves out at a fixed value its default (see HiddenSettings): a profile that had
 * another value plays as everyone does. Called with settleOptions (a battle or the 3D VIEW tab opening). Nothing
 * with OPENXCOM3D_ALL_SETTINGS=1.
 */
void fixHiddenSettings()
{
	if (allSettingsListed()) return;
	// Older profiles could disable stains while leaving either overlay active. Off now clears all three.
	if (!Options::fpsObliterationGore)
	{
		Options::fpsUnderwaterBlood = Options::fpsObliterationLens = false;
	}
	// (the row "Obliteration" is Off, On or Override since GitHub issue #310: a profile with the bursts switched off, as
	// the row once did, plays Off; see settlePresets for those from before it)
	if (!Options::fpsObliteration)
	{
		Options::fpsObliteration = true;
		Options::fpsObliterationClassic = Options::fpsObliterationAllMods = false;
		Log(LOG_INFO) << "OpenXcom3D: \"Obliteration\" is Off (the profile had its bursts switched off)";
	}
	for (const OptionInfo &option : Options::getOptionInfo())
	{
		HiddenAs as;
		if (hiddenAs(option.id(), as) && (as == HIDDEN_FIXED || as == HIDDEN_DESKTOP)) option.reset();
	}
}

namespace
{

/// Which tables of presets these are (see gameplaySwitches, settlePresets): 1 since the owner's rulings on GitHub
/// issue #193; 2 since "See-through corpses" is off in every preset (the owner: "should be off by default everywhere");
/// 3 since a player's list of defaults on GitHub issue #299, all four parts on the owner's word (see gameplaySwitches,
/// and "Graphics detail"'s Render scale, graphicsSwitches); 4 since the one row "Obliteration" (GitHub issue #310), no
/// value changed: a profile from before it with "Universal obliteration" on, which held in every mod, plays Override.
/// 5 added HUD icon styles. 6 adds the kill feed and tactical HUD choices.
constexpr int PresetTables = 6;

/// A preset's value for a setting it leaves as it is (the player's, or what another group of presets has made it).
constexpr int Kept = -9999;

/**
 * One of the settings a preset sets: its option (a switch or a number) and its value under
 * each of the group's presets, in their order (Kept: that preset leaves it as it is); where a
 * change of the tables (see PresetTables) changed them, their values before it (Kept: it wasn't
 * listed): in the first tables, and in the second; and whether it is only set when a preset is
 * chosen, and is no part of what makes the preset (a setting another group owns: see
 * gameplaySwitches, the pixel size).
 */
struct PresetSwitch
{
	const char *id;
	bool *flag;
	int *number;
	std::vector<int> values;
	std::vector<int> before = {};   // (in tables 0, where they weren't as in tables 1)
	bool onChoice = false;
	std::vector<int> inTables1 = {}; // (in tables 1, where they weren't as in tables 2)
	std::vector<int> inTables2 = {};
	std::vector<int> inTables5 = {}; // Before the tactical HUD update. Kept means the choice belonged to the player.
};

/**
 * A setting's value under a preset in the tables a profile saw (see PresetTables).
 */
int presetValueIn(const PresetSwitch &presetSwitch, int preset, int tables)
{
	if (tables < 5 && std::string(presetSwitch.id) == "fpsHudIcons") return Kept;
	int value = presetSwitch.values[preset];
	if (tables < 6 && !presetSwitch.inTables5.empty()) value = presetSwitch.inTables5[preset];
	if (tables < 3 && !presetSwitch.inTables2.empty()) value = presetSwitch.inTables2[preset];
	if (tables < 2 && !presetSwitch.inTables1.empty()) value = presetSwitch.inTables1[preset];
	if (tables < 1 && !presetSwitch.before.empty()) value = presetSwitch.before[preset];
	return value;
}

/**
 * A group of presets: the option that says which is chosen (0 .. the presets' number - 1, and
 * that number itself for Custom), the option that keeps the player's own mix ("id=value;..."),
 * and the settings they set.
 */
struct Presets
{
	int *chosen;
	std::string *mix;
	int count;
	const std::vector<PresetSwitch> &(*switches)();
};

// Thanks mumble for your dedication and work.
// Thanks Spinx42 for extensive play-testing!
/**
 * The settings the gameplay presets set (setting "Gameplay", the first page of the 3D VIEW tab;
 * after GitHub issue #168, each keeping what the one before it set unless it says otherwise),
 * a column each:
 *  - FAITHFUL: soldiers' 3D view on top of OXCE, a graphics layer over the game;
 *  - Extended+: additional features, the intended play for most, and the defaults (the map
 *    camera, names, every shot's line, hitboxes always);
 *  - TACTICUS: a fuller tactical picture, information dense, fewer frills (cameras as the eyes
 *    see, the accuracy line, the rangefinder);
 *  - XMbl: TACTICUS for the veteran (akimbo, lean shots, modern throwing, damage numbers, a
 *    clearer and farther view);
 *  - FullQoL: every feature on that leaves the game's rules of turning, moving and shooting
 *    alone (sound, music, UFO lights, jumping, leaning, the live scanner, the volley, instant
 *    chains);
 *  - FPS: a shooter's rules on top (free turning, free walking, FPS-style shooting, quick
 *    deaths).
 * Aiming at the exact point is on in every one but FAITHFUL; realistic hitboxes (a shot hits
 * what is drawn there) from XMbl on.
 * A setting no preset changes isn't listed: it is the player's alone (every shot's line is
 * shown in all of them, FAITHFUL too, and so are all the parts without shape; the helmet
 * cameras' artifacts are Light and night vision is the futuristic one: those are the defaults).
 * The compass's step costs are TACTICUS's and XMbl's; sidesteps facing the view are XMbl's
 * alone; fall damage is XMbl's and FPS's.
 * The owner's rulings on a player's list (GitHub issue #193): the downed are always marked
 * from Extended+ on (FAITHFUL: under the crosshair); XMbl leans with a tilt, jumps low
 * obstacles and takes fall damage; guns come first at auto-equip and every room's walls are
 * painted in all six. Those two are listed although no preset differs in them: choosing a
 * preset sets them, and they are part of what makes a named preset (see settlePresets). So is
 * "See-through corpses", off in all six since the owner's "should be off by default
 * everywhere" (it was on from Extended+: tables 2).
 * And, of the same list, the owner's "Yes make both": from XMbl on the light is smooth
 * between tiles (the first three leave "Smooth lighting" as the player has it), and XMbl,
 * when it is chosen, sets the pixel size to 1, full detail. The pixel size is "Graphics
 * detail"'s (see graphicsSwitches: 2 at Low on the CPU): it is set on the choice only and is
 * no part of what makes XMbl, so a player on Low, or with a size of their own, is on XMbl
 * all the same. The same way XMbl, when it is chosen, makes the flashlight the far light (a
 * player, GitHub issue #245: "make far light preference for XMBL"): a profile on XMbl keeps
 * the flashlight it has; and, the same way, Render scale 50% (GitHub issue #299).
 * A player's list of defaults (GitHub issue #299), all of it on the owner's word (tables 3): the
 * see-through row on All, crops and corpses, in every preset but FAITHFUL; from TACTICUS on the
 * blast radius as a bubble, damage numbers with the overkill, the detailed hit log and the
 * tactical map in both views; 3DIso's flight Quick in every preset but FullQoL's Smooth ("cool
 * looking, not as slow"); and XMbl turns on 3DIso, its weather, voxel units, obliteration in UFO
 * and TFTD and in every mod, and blood trails. A preset that says nothing of them (Kept) leaves
 * them as the player has them.
 * @return The settings.
 */
const std::vector<PresetSwitch> &gameplaySwitches()
{
	using namespace Options;
	const int plain = DefaultViewDistance;
	static const std::vector<int> newInTables3(6, Kept);
	static const std::vector<int> newInTables6(6, Kept);
	static const std::vector<PresetSwitch> switches = {
		//                                                  FAITHFUL  Ext+  TACT  XMbl  QoL   FPS
		{ "fpsFaithfulTargeting", &fpsFaithfulTargeting, nullptr, { 1,    1,    1,    1,    1,    0 } },
		{ "fpsTurnCost",          &fpsTurnCost,          nullptr, { 1,    1,    1,    1,    1,    0 } },
		{ "fpsMovement",          nullptr, &fpsMovement,          { 1,    1,    1,    1,    1,    0 } },
		{ "fpsVault",             &fpsVault,             nullptr, { 0,    0,    0,    1,    1,    1 }, { 0, 0, 0, 0, 1, 1 } },
		{ "fpsLean",              nullptr, &fpsLean,              { 0,    0,    0,    2,    1,    1 }, { 0, 0, 0, 0, 1, 1 } },
		{ "fpsLeanShots",         &fpsLeanShots,         nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsSpriteHitboxes",    &fpsSpriteHitboxes,    nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsAimExact",          &fpsAimExact,          nullptr, { 0,    1,    1,    1,    1,    1 } },
		{ "fpsQuickDeaths",       &fpsQuickDeaths,       nullptr, { 0,    0,    0,    0,    0,    1 } },
		{ "fpsMeleeTerrain",      &fpsMeleeTerrain,      nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsLiveScanner",       &fpsLiveScanner,       nullptr, { 0,    0,    0,    0,    1,    1 } },
		{ "fpsFallDamage",        &fpsFallDamage,        nullptr, { 0,    0,    0,    1,    0,    1 }, { 0, 0, 0, 0, 0, 1 } },
		{ "fpsAkimbo",            nullptr, &fpsAkimbo,            { 0,    0,    0,    1,    1,    1 } },
		{ "fpsThrowing",          nullptr, &fpsThrowing,          { 0,    0,    0,    1,    1,    1 } },
		{ "fpsCloseEyeShots",     &fpsCloseEyeShots,     nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsAkimboVolley",      &fpsAkimboVolley,      nullptr, { 0,    0,    0,    0,    1,    1 } },
		{ "fpsForceBlocked",      &fpsForceBlocked,      nullptr, { 0,    0,    0,    0,    1,    1 } },
		{ "fpsInstantChains",     &fpsInstantChains,     nullptr, { 0,    0,    0,    0,    1,    1 } },
		{ "fpsAutoEquipGunsFirst", &fpsAutoEquipGunsFirst, nullptr, { 1,  1,    1,    1,    1,    1 }, { 0, 0, 0, 0, 1, 1 } },
		{ "fpsSidestepFaceView",  &fpsSidestepFaceView,  nullptr, { 0,    0,    0,    1,    0,    0 } },
		{ "fpsMapCamera",         nullptr, &fpsMapCamera,         { 0,    1,    1,    1,    1,    1 } },
		{ "fpsCameraEyes",        &fpsCameraEyes,        nullptr, { 0,    0,    1,    1,    1,    1 } },
		{ "fpsAlienTurnFacing",   &fpsAlienTurnFacing,   nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsUnitNames",         &fpsUnitNames,         nullptr, { 0,    1,    1,    1,    1,    1 } },
		{ "fpsCompassCosts",      &fpsCompassCosts,      nullptr, { 0,    0,    1,    1,    0,    0 } },
		{ "fpsHitboxes",          nullptr, &fpsHitboxes,          { 3,    2,    1,    1,    1,    1 } },
		{ "fpsAccuracyLine",      &fpsAccuracyLine,      nullptr, { 0,    0,    1,    1,    1,    1 } },
		{ "fpsRangefinder",       nullptr, &fpsRangefinder,       { 0,    0,    1,    1,    1,    1 } },
		{ "fpsDamageNumbers",     &fpsDamageNumbers,     nullptr, { 0,    0,    1,    1,    1,    1 }, {}, false, {}, { 0, 0, 0, 1, 1, 1 } },
		// Kill feed starts at Extended+. TACTICUS and XMbl share the small tactical HUD.
		// Full shot info needs all three switches, even after a player turned the row off.
		//                                                  FAITHFUL  Ext+  TACT  XMbl  QoL   FPS
		{ "fpsKillFeed",          &fpsKillFeed,          nullptr, { 0,    1,    1,    1,    1,    1 }, {}, false, {}, {}, newInTables6 },
		{ "fpsCrosshairInfo",     &fpsCrosshairInfo,     nullptr, { Kept, Kept, 1,    1,    Kept, Kept }, {}, false, {}, {}, newInTables6 },
		{ "fpsCrosshairCosts",    &fpsCrosshairCosts,    nullptr, { Kept, Kept, 1,    1,    Kept, Kept }, {}, false, {}, {}, newInTables6 },
		{ "fpsCrosshairDamage",   &fpsCrosshairDamage,   nullptr, { 0,    0,    1,    1,    1,    1 }, {}, false, {}, {}, { 0, 0, 0, 1, 1, 1 } },
		{ "fpsMinimap",           nullptr, &fpsMinimap,           { 0,    0,    1,    1,    0,    0 }, {}, false, {}, {}, newInTables6 },
		{ "fpsSoldierReadiness",  &fpsSoldierReadiness,  nullptr, { 0,    0,    1,    1,    0,    0 }, {}, false, {}, {}, newInTables6 },
		// The map light at the cursor is independent of the first-person flashlight's reach.
		{ "fpsIsoFlashlight",     nullptr, &fpsIsoFlashlight,     { 0,    0,    0,    2,    0,    0 }, {}, false, {}, {}, newInTables6 },
		{ "fpsObstacleFlash",     &fpsObstacleFlash,     nullptr, { 0,    0,    0,    1,    0,    0 }, {}, false, {}, {}, newInTables6 },
		{ "fpsGlowingOutlines",   &fpsGlowingOutlines,   nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsHudIcons",          nullptr, &fpsHudIcons,          { 0,    0,    0,    2,    0,    0 } },
		{ "fpsDownedIcons",       nullptr, &fpsDownedIcons,       { 1,    2,    2,    2,    2,    2 }, { 1, 1, 1, 1, 2, 2 } },
		{ "fpsWallPaint",         nullptr, &fpsWallPaint,         { 2,    2,    2,    2,    2,    2 }, { 1, 1, 1, 1, 2, 2 } },
		{ "fpsSeeThroughCrops",   &fpsSeeThroughCrops,   nullptr, { 0,    1,    1,    1,    1,    1 } },
		{ "fpsSeeThroughCorpses", &fpsSeeThroughCorpses, nullptr, { 0,    1,    1,    1,    1,    1 }, {}, false, { 0, 1, 1, 1, 1, 1 }, { 0, 0, 0, 0, 0, 0 } },
		{ "fpsUnseenTerrain",     nullptr, &fpsUnseenTerrain,     { 0,    0,    2,    2,    2,    2 } },
		{ "fpsSmoothLighting",    &fpsSmoothLighting,    nullptr, { Kept, Kept, Kept, 1,    1,    1 }, { Kept, Kept, Kept, Kept, Kept, Kept } },
		{ "fpsPixelSize",         nullptr, &fpsPixelSize,         { Kept, Kept, Kept, 1,    Kept, Kept }, { Kept, Kept, Kept, Kept, Kept, Kept }, true },
		{ "fpsFlashlightReach",   nullptr, &fpsFlashlightReach,   { Kept, Kept, Kept, 1,    Kept, Kept }, { Kept, Kept, Kept, Kept, Kept, Kept }, true },
		{ "fpsHaze",              nullptr, &fpsHaze,              { 0,    0,    2,    2,    2,    2 }, {}, false, {}, {}, { 0, 0, 0, 2, 2, 2 } },
		{ "fpsViewDistance",      nullptr, &fpsViewDistance,      { plain, plain, plain, 130, 130, 130 } },
		{ "fpsSmokeOpacity",      nullptr, &fpsSmokeOpacity,      { 80,   80,   80,   65,   65,   65 } },
		{ "fpsNightSmokeOpacity", nullptr, &fpsNightSmokeOpacity, { 45,   45,   45,   65,   65,   65 } },
		{ "fpsUnitSize",          nullptr, &fpsUnitSize,          { 100,  100,  100,  90,   90,   90 } },
		{ "fpsDiscreetEdge",      &fpsDiscreetEdge,      nullptr, { 0,    0,    0,    1,    1,    1 } },
		{ "fpsUfoLights",         &fpsUfoLights,         nullptr, { 0,    0,    0,    0,    1,    1 } },
		{ "fpsHitSounds",         &fpsHitSounds,         nullptr, { 0,    0,    1,    0,    1,    1 } },
		{ "fpsCombatMusic",       &fpsCombatMusic,       nullptr, { 0,    0,    0,    0,    1,    1 } },
		// (tables 3, GitHub issue #299: not listed before)
		{ "fpsRenderScale",       nullptr, &fpsRenderScale,       { Kept, Kept, Kept, 50,   Kept, Kept }, {}, true, {}, newInTables3 },
		{ "fpsBlastRadius",       &fpsBlastRadius,       nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsBlastBubble",       &fpsBlastBubble,       nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsDamageOverkill",    &fpsDamageOverkill,    nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsHitLogDetail",      &fpsHitLogDetail,      nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsTacticalMap",       &fpsTacticalMap,       nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsTacticalMapIso",    &fpsTacticalMapIso,    nullptr, { Kept, Kept, 1,    1,    1,    1 }, {}, false, {}, newInTables3 },
		{ "fpsIsoFlight",         nullptr, &fpsIsoFlight,         { 1,    1,    1,    1,    2,    1 }, {}, false, {}, newInTables3 },
		{ "fpsIso",               &fpsIso,               nullptr, { Kept, Kept, Kept, 1,    Kept, Kept }, {}, false, {}, newInTables3 },
		{ "fpsIsoWeather",        &fpsIsoWeather,        nullptr, { Kept, Kept, Kept, 1,    Kept, Kept }, {}, false, {}, newInTables3 },
		{ "fpsVoxelUnits",        &fpsVoxelUnits,        nullptr, { Kept, Kept, Kept, 1,    Kept, Kept }, {}, false, {}, newInTables3 },
		{ "fpsObliterationClassic", &fpsObliterationClassic, nullptr, { Kept, Kept, Kept, 1,  Kept, Kept }, {}, false, {}, newInTables3 },
		// (hidden at its default since GitHub issue #296 folded it into the one above: no preset asks for it, or XMbl, which
		// had it on, would never be met again and its profiles turn Custom)
		{ "fpsObliterationAllMods", &fpsObliterationAllMods, nullptr, { Kept, Kept, Kept, Kept, Kept, Kept }, {}, false, {}, newInTables3 },
		{ "fpsBloodTrails",       &fpsBloodTrails,       nullptr, { Kept, Kept, Kept, 1,    Kept, Kept }, {}, false, {}, newInTables3 },
	};
	return switches;
}

/**
 * The settings "Graphics detail" sets (the first page of the 3D VIEW tab): how fine the 3D
 * world is drawn and what the graphics card adds, at Low, Medium and High. What a level means
 * goes by the setting "Renderer", so there are two tables. A ray colours one pixel at every
 * level but the CPU's Low (blocks of two). On the CPU: Low has those blocks and no sun shadows,
 * Medium the HUD's resolution (the defaults), High the battlescape's. On the card: Low is the
 * CPU's Medium picture drawn fast, Medium the display's own resolution with "Render scale" on
 * Auto (as fine as the frame rate allows), High that with full colour, smooth light, soft
 * shadows, ambient occlusion and the lights' effects. Supersampling and Surface relief are Off
 * at every level. Render scale on the card (a player, GitHub issue #299: "i honestly don't even notice a damn difference
 * between this and 100, and its just more efficient"; the owner's word, tables 3): 50% at Low, 67% at Medium, 100% at
 * High; Medium and High had Auto before.
 * @return The settings, for the renderer chosen now.
 */
const std::vector<PresetSwitch> &graphicsSwitches()
{
	using namespace Options;
	static const std::vector<PresetSwitch> onCpu = {
		//                                                       Low   Med   High
		{ "fpsViewResolution",  nullptr, &fpsViewResolution,   { 0,    0,    1 } },
		{ "fpsPixelSize",       nullptr, &fpsPixelSize,        { 2,    1,    1 } },
		{ "fpsRenderScale",     nullptr, &fpsRenderScale,      { 100,  100,  100 } },
		{ "fpsShadows",         &fpsShadows,         nullptr,  { 0,    1,    1 } },
		{ "fpsSupersampling",   nullptr, &fpsSupersampling,    { 0,    0,    0 } },
		{ "fpsSoftShadows",     &fpsSoftShadows,     nullptr,  { 0,    0,    0 } },
		{ "fpsAllLightShadows", &fpsAllLightShadows, nullptr,  { 0,    0,    0 } },
		{ "fpsAmbientOcclusion", &fpsAmbientOcclusion, nullptr, { 0,   0,    0 } },
		{ "fpsTrueColor",       &fpsTrueColor,       nullptr,  { 0,    0,    0 } },
		{ "fpsSmoothLight",     &fpsSmoothLight,     nullptr,  { 0,    0,    0 } },
		{ "fpsColoredLights",   &fpsColoredLights,   nullptr,  { 0,    0,    0 } },
		{ "fpsReflections",     &fpsReflections,     nullptr,  { 0,    0,    0 } },
		{ "fpsLightShafts",     &fpsLightShafts,     nullptr,  { 0,    0,    0 } },
		{ "fpsSurfaceRelief",   nullptr, &fpsSurfaceRelief,    { 0,    0,    0 } },
	};
	static const std::vector<PresetSwitch> onCard = {
		//                                                       Low   Med   High
		{ "fpsViewResolution",  nullptr, &fpsViewResolution,   { 0,    2,    2 } },
		{ "fpsPixelSize",       nullptr, &fpsPixelSize,        { 1,    1,    1 } },
		{ "fpsRenderScale",     nullptr, &fpsRenderScale,      { 50,   67,   100 }, {}, false, {}, { 100, 0, 0 } },
		{ "fpsShadows",         &fpsShadows,         nullptr,  { 1,    1,    1 } },
		{ "fpsSupersampling",   nullptr, &fpsSupersampling,    { 0,    0,    0 } },
		{ "fpsSoftShadows",     &fpsSoftShadows,     nullptr,  { 0,    0,    1 } },
		{ "fpsAllLightShadows", &fpsAllLightShadows, nullptr,  { 0,    0,    1 } },
		{ "fpsAmbientOcclusion", &fpsAmbientOcclusion, nullptr, { 0,   0,    1 } },
		{ "fpsTrueColor",       &fpsTrueColor,       nullptr,  { 0,    0,    1 } },
		{ "fpsSmoothLight",     &fpsSmoothLight,     nullptr,  { 0,    0,    1 } },
		{ "fpsColoredLights",   &fpsColoredLights,   nullptr,  { 0,    0,    1 } },
		{ "fpsReflections",     &fpsReflections,     nullptr,  { 0,    0,    1 } },
		{ "fpsLightShafts",     &fpsLightShafts,     nullptr,  { 0,    0,    1 } },
		{ "fpsSurfaceRelief",   nullptr, &fpsSurfaceRelief,    { 0,    0,    0 } },
	};
	return fpsRenderer == 1 ? onCard : onCpu;
}

/**
 * A group of presets.
 * @param group Which.
 * @return It.
 */
const Presets &presetsOf(PresetGroup group)
{
	static const Presets gameplay = { &Options::fpsPreset, &Options::fpsCustomPreset, 6, gameplaySwitches };
	static const Presets graphics = { &Options::fpsGraphicsDetail, &Options::fpsCustomGraphics, 3, graphicsSwitches };
	return group == PRESET_GRAPHICS ? graphics : gameplay;
}

/// A preset's setting as it is now (a switch as 0 or 1).
int switchValue(const PresetSwitch &presetSwitch)
{
	// (Akimbo not yet settled, the defaults just restored: Off, see akimboChoice.)
	if (presetSwitch.number == &Options::fpsAkimbo && *presetSwitch.number < 0) return 0;
	return presetSwitch.flag ? (*presetSwitch.flag ? 1 : 0) : *presetSwitch.number;
}

/// Sets a preset's setting (a switch: 0 or not).
void setSwitch(const PresetSwitch &presetSwitch, int value)
{
	if (presetSwitch.flag) *presetSwitch.flag = value != 0;
	else *presetSwitch.number = value;
}

/// A group's settings as they are now, as Custom keeps them: "fpsTurnCost=0;fpsMovement=0;...".
std::string currentMix(const Presets &presets)
{
	std::string mix;
	for (const PresetSwitch &presetSwitch : presets.switches())
	{
		mix += std::string(presetSwitch.id) + "=" + std::to_string(switchValue(presetSwitch)) + ";";
	}
	return mix;
}

/// The preset a group's settings make now: the first whose values they all have, else Custom (the presets' number).
int presetOfSwitches(const Presets &presets)
{
	for (int preset = 0; preset < presets.count; ++preset)
	{
		bool all = true;
		for (const PresetSwitch &presetSwitch : presets.switches())
		{
			if (presetSwitch.onChoice || presetSwitch.values[preset] == Kept) continue;
			all = all && switchValue(presetSwitch) == presetSwitch.values[preset];
		}
		if (all) return preset;
	}
	return presets.count;
}

}

/**
 * How many presets a group has by name; Custom is the number after the last.
 */
int presetCount(PresetGroup group)
{
	return presetsOf(group).count;
}

/**
 * Chooses a preset (settings "Gameplay" and "Graphics detail"): a named one sets its settings;
 * Custom sets them back as the player had them (the group's kept mix). Leaving Custom keeps
 * the mix first, so trying a preset and coming back loses nothing. Nothing but the group's
 * settings is touched (one of them may be the other group's too: that group's name follows).
 * @param group Which presets.
 * @param preset One of them (0 ..), or their number for Custom.
 */
void choosePreset(PresetGroup group, int preset)
{
	const Presets &presets = presetsOf(group);
	if (*presets.chosen == presets.count)
	{
		*presets.mix = currentMix(presets);
	}
	*presets.chosen = std::clamp(preset, 0, presets.count);
	for (const PresetSwitch &presetSwitch : presets.switches())
	{
		if (*presets.chosen < presets.count)
		{
			if (presetSwitch.values[*presets.chosen] != Kept) setSwitch(presetSwitch, presetSwitch.values[*presets.chosen]);
			continue;
		}
		// Custom: the kept value, where there is one ("id=value;"); not of a setting only set on a choice (another
		// group's own).
		if (presetSwitch.onChoice) continue;
		const std::string key = std::string(presetSwitch.id) + "=";
		const size_t at = presets.mix->find(key);
		if (at != std::string::npos && (at == 0 || (*presets.mix)[at - 1] == ';'))
		{
			setSwitch(presetSwitch, std::atoi(presets.mix->c_str() + at + key.size()));
		}
	}
	// A setting set here that the other group lists too (the pixel size, XMbl's on its choice and "Graphics
	// detail"'s own): that group says the preset its settings make now, or Custom, keeping them as its mix.
	const Presets &others = presetsOf(group == PRESET_GAMEPLAY ? PRESET_GRAPHICS : PRESET_GAMEPLAY);
	const int made = presetOfSwitches(others);
	if (made != *others.chosen)
	{
		*others.chosen = made;
		if (made == others.count) *others.mix = currentMix(others);
	}
}

/**
 * Whether Custom can be chosen in a group: only once the player has a mix of their own (with
 * none kept, Custom would show its name over the last preset's settings).
 */
bool presetHasCustom(PresetGroup group)
{
	const Presets &presets = presetsOf(group);
	return *presets.chosen == presets.count || !presets.mix->empty();
}

/**
 * Notes a setting changed by hand: each group that sets it becomes the preset its settings now
 * make (a named one if they are all as it has them), else Custom, keeping the mix.
 * @param id The setting.
 */
void presetSwitchChanged(const std::string &id)
{
	for (PresetGroup group : { PRESET_GAMEPLAY, PRESET_GRAPHICS })
	{
		const Presets &presets = presetsOf(group);
		bool member = false;
		for (const PresetSwitch &presetSwitch : presets.switches()) member = member || id == presetSwitch.id;
		if (!member) continue;
		*presets.chosen = presetOfSwitches(presets);
		if (*presets.chosen == presets.count)
		{
			*presets.mix = currentMix(presets);
		}
	}
}

/**
 * The setting "Renderer" changed: a named "Graphics detail" means other settings on the card
 * than on the CPU (see graphicsSwitches), so it is set again for the new renderer, and Low
 * stays Low. Custom is the player's own and stays as it is.
 */
void rendererChanged()
{
	if (Options::fpsGraphicsDetail < presetCount(PRESET_GRAPHICS))
	{
		choosePreset(PRESET_GRAPHICS, Options::fpsGraphicsDetail);
	}
}

/**
 * Called once the player's options are read (Options::init, before the game saves them at its
 * start): on the Meta Quest build, the defaults that changed in build 115 (the owner's choice:
 * "VR eye picture" 460x500, "Sprite upscaling" Smooth+) are set once on a profile from
 * before (a profile keeps every value it saved, the old defaults too); the unlisted
 * fpsQuestDefaults then says so, and the player's own choices after that stay. Elsewhere nothing.
 * Also on that build: the add-on's diagnostic switches, which a desktop takes from the environment
 * (OPENXCOM3D_GPU_STAGES, OPENXCOM3D_GPU_TIMING, OPENXCOM3D_PASS_TIME, OPENXCOM3D_GPU_EFFECTS...), from a file an Android
 * app can be given: the profile folder's environment.txt, a NAME=VALUE a line, only names starting
 * OPENXCOM3D_. No file: nothing set.
 */
void optionsLoaded()
{
#ifdef __ANDROID__
	if (FILE *file = std::fopen((Options::getMasterUserFolder() + "environment.txt").c_str(), "r"))
	{
		char line[256];
		while (std::fgets(line, sizeof(line), file))
		{
			line[std::strcspn(line, "\r\n")] = 0;
			char *equals = std::strchr(line, '=');
			if (equals && std::strncmp(line, "OPENXCOM3D_", 11) == 0)
			{
				*equals = 0;
				setenv(line, equals + 1, 1);
				Log(LOG_INFO) << "OpenXcom3D: environment.txt sets " << line << " to " << equals + 1;
			}
		}
		std::fclose(file);
	}
	if (Options::fpsQuestDefaults < QuestDefaultsVersion)
	{
		// The Quest's preset, set once when a build with a newer one first runs (the player changes what they like
		// after). Build 124's is for the headset's graphics chip drawing the world: the sharpest picture that should
		// still keep a decent frame rate there, by a Quest 3's log of build 121 (an eye of 460x500 took 6 to 27 ms with
		// the chip at its low level). The eye is 710x770 with the rays thinned toward its edge (about a third of them
		// cast, fewer than a plain 460x500 eye's), smoothed twice as big by the chip (1420x1540, near the headset's own
		// 1680x1760), kept on the card and in full colour; what costs most for least (several rays a pixel, soft and
		// extra shadows, ambient occlusion, light shafts, reflections) is off, and so are voxel units, whose bodies the
		// CPU draws (the eyes would come back from the card).
		Options::fpsRenderer = 1;          // GPU
		Options::fpsVrCardEyes = true;
		Options::fpsVrEyeSize = 2;         // 710x770
		Options::fpsVrFoveation = 1;       // Light
		Options::fpsVrSmoothing = true;
		Options::fpsTrueColor = true;
		Options::fpsSmoothLight = true;
		Options::fpsColoredLights = true;
		Options::fpsSupersampling = 0;
		Options::fpsSoftShadows = false;
		Options::fpsAllLightShadows = false;
		Options::fpsAmbientOcclusion = false;
		Options::fpsLightShafts = false;
		Options::fpsReflections = false;
		Options::fpsVoxelUnits = false;
		Options::fpsSpriteUpscale = 2;     // Smooth+
		Options::fpsQuestDefaults = QuestDefaultsVersion;
		Log(LOG_INFO) << "OpenXcom3D: the Quest build " << QuestDefaultsVersion << "'s preset, set once: Renderer GPU, VR eye picture 710x770 with VR foveation Light and VR smoothing, "
			"eyes kept on the card in True colour with Smooth light and Coloured lights; Supersampling, Soft sun shadows, Shadows from every light, Ambient occlusion, "
			"Light shafts, Reflections and Voxel units off; sprite upscaling Smooth+";
	}
#endif
}

/**
 * Whether a setting the tables a profile saw didn't list is still as it started in the version before (1.17, tables 2):
 * the player never chose it, so the profile's preset may set it now. One at another value was chosen by hand and stays
 * (players of 1.17 kept their Tactical map off, their 3DIso flight as they set it: the owner, "Really take care we dont
 * break the installs ... of players of previous versions"). A setting 1.17 didn't have starts as it does now.
 * @param presetSwitch The setting.
 * @return True if it is as it started.
 */
static bool asItStarted(const PresetSwitch &presetSwitch)
{
	static const std::map<std::string, int> started = {
		{ "fpsRenderScale", 100 }, { "fpsDamageOverkill", 0 }, { "fpsHitLogDetail", 0 }, { "fpsTacticalMap", 1 }, { "fpsTacticalMapIso", 0 },
		{ "fpsIsoFlight", 2 }, { "fpsIso", 0 }, { "fpsIsoWeather", 0 }, { "fpsVoxelUnits", 0 }, { "fpsObliterationClassic", 0 }, { "fpsBloodTrails", 0 },
		{ "fpsBlastRadius", 1 }, { "fpsBlastBubble", 0 }, // (not in 1.17)
		// Pre-6 defaults. Keep deliberate choices such as a larger minimap or a soldier-mounted lamp.
		{ "fpsKillFeed", 0 }, { "fpsCrosshairInfo", 1 }, { "fpsCrosshairCosts", 1 }, { "fpsMinimap", 0 },
		{ "fpsSoldierReadiness", 0 }, { "fpsIsoFlashlight", 0 }, { "fpsObstacleFlash", 0 },
	};
	// (the isometric view's tactical map is the other half of one setting, "Tactical map": Off, In 3D, Both views; with
	// the 3D view's off by the player's hand it stays off too, or the next start would turn the 3D view's back on)
	if (std::string(presetSwitch.id) == "fpsTacticalMapIso" && !Options::fpsTacticalMap) return false;
	const auto found = started.find(presetSwitch.id);
	return found == started.end() || switchValue(presetSwitch) == found->second;
}

/**
 * Settles the presets with the settings as they are (a profile from before them, or one edited
 * by hand): each group says the preset its settings make, or Custom, keeping them as the mix.
 * Nothing but the two names changes: no setting of the player's is touched.
 * But once, for a profile from before the tables' last change (PresetTables; the option
 * "fpsPresetTables" keeps which tables a profile has seen): settings that are all as a named
 * preset had them in the tables the profile saw are that preset as it is now. Without it, every profile on
 * Extended+ would have turned Custom with the old values, and the new defaults would have
 * reached no one who had played before. A mix of the player's own matches no preset's old
 * values and is left alone.
 */
void settlePresets()
{
	if (Options::fpsPresetTables < 4 && Options::fpsObliterationClassic)
	{
		Options::fpsObliterationAllMods = true; // (as it played: in every mod, see PresetTables)
		Log(LOG_INFO) << "OpenXcom3D: \"Obliteration\" is Override (the profile had \"Universal obliteration\" on, which held in every mod)";
	}
	if (Options::fpsPresetTables < PresetTables)
	{
		// (both groups: "Graphics detail" changed in tables 3 too, its Render scale on the card)
		for (PresetGroup group : { PRESET_GAMEPLAY, PRESET_GRAPHICS })
		{
			const Presets &presets = presetsOf(group);
			for (int preset = 0; preset < presets.count; ++preset)
			{
				bool all = true, changes = false;
				for (const PresetSwitch &presetSwitch : presets.switches())
				{
					// (a setting only set on a choice is no part of a preset; one not listed before, or left as it is, isn't asked;
					// nor one the tab no longer lists at a fixed value: fixHiddenSettings gave it its value already, Wall paint's
					// All rooms, which no old preset had)
					HiddenAs hidden;
					if (presetSwitch.onChoice || (hiddenAs(presetSwitch.id, hidden) && hidden == HIDDEN_FIXED)) continue;
					const int now = presetSwitch.values[preset], was = presetValueIn(presetSwitch, preset, Options::fpsPresetTables);
					if (was != Kept) all = all && switchValue(presetSwitch) == was;
					changes = changes || (now != Kept && now != was);
				}
				if (!all) continue;
				if (changes)
				{
					for (const PresetSwitch &presetSwitch : presets.switches())
					{
						// (one the tables the profile saw didn't list only where the player never chose it: see asItStarted)
						if (presetSwitch.onChoice || presetSwitch.values[preset] == Kept) continue;
						if (presetValueIn(presetSwitch, preset, Options::fpsPresetTables) == Kept && !asItStarted(presetSwitch)) continue;
						setSwitch(presetSwitch, presetSwitch.values[preset]);
					}
					Log(LOG_INFO) << "OpenXcom3D: the " << (group == PRESET_GRAPHICS ? "Graphics detail" : "Gameplay") << " preset " << preset << " as it is now (its settings were as it had them before)";
				}
				break;
			}
		}
		Options::fpsPresetTables = PresetTables;
	}
	for (PresetGroup group : { PRESET_GAMEPLAY, PRESET_GRAPHICS })
	{
		const Presets &presets = presetsOf(group);
		const int made = presetOfSwitches(presets);
		if (made != *presets.chosen)
		{
			*presets.chosen = made;
			if (made == presets.count) *presets.mix = currentMix(presets);
		}
	}
}

// One undo record in the player's options. The normal OK/Cancel and defaults paths
// save, discard and reset it along with the changes. Never store mod-locked settings.
static std::string previousGameOptions;

std::vector<GameOptionChange> gameOptionChanges(const Mod *mod, Recommendation action, bool confirm)
{
	using namespace Options;
	struct GameOption
	{
		const char *id;
		bool *flag;
		int *number;
		int value;
		int maximum = 1;
		PathPreview *path = nullptr;
	};
	const GameOption recommended[] = {
		{ "geoscapeScale", nullptr, &newGeoscapeScale, SCALE_2X, SCALE_SCREEN_DIV_10 },
		{ "battlescapeScale", nullptr, &newBattlescapeScale, SCALE_2X, SCALE_SCREEN_DIV_10 },
		{ "globeDetail", &globeDetail, nullptr, 1 },
		{ "globeRadarLines", &globeRadarLines, nullptr, 1 },
		{ "globeFlightPaths", &globeFlightPaths, nullptr, 1 },
		{ "showFundsOnGeoscape", &showFundsOnGeoscape, nullptr, 1 },
		{ "geoDragScrollButton", nullptr, &geoDragScrollButton, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT },
		{ "battleNewPreviewPath", nullptr, nullptr, PATH_TU_ENERGY, PATH_FULL, &battleNewPreviewPath },
		{ "battleTooltips", &battleTooltips, nullptr, 1 },
		{ "battleDragScrollButton", nullptr, &battleDragScrollButton, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT },
		{ "maximizeInfoScreens", &maximizeInfoScreens, nullptr, 1 },
		{ "changeValueByMouseWheel", nullptr, &changeValueByMouseWheel, 10, 100 },
		{ "allowBuildingQueue", &allowBuildingQueue, nullptr, 1 },
		{ "craftLaunchAlways", &craftLaunchAlways, nullptr, 1 },
		{ "canTransferCraftsWhileAirborne", &canTransferCraftsWhileAirborne, nullptr, 1 },
		{ "globeSeasons", &globeSeasons, nullptr, 1 },
		{ "showMoreStatsInInventoryView", &showMoreStatsInInventoryView, nullptr, 1 },
		{ "includePrimeStateInSavedLayout", &includePrimeStateInSavedLayout, nullptr, 1 },
		{ "battleExplosionHeight", nullptr, &battleExplosionHeight, 2, 3 },
		{ "battleAutoEnd", &battleAutoEnd, nullptr, 1 },
		{ "strafe", &strafe, nullptr, 1 },
		{ "forceFire", &forceFire, nullptr, 1 },
		{ "battleSmoothCamera", &battleSmoothCamera, nullptr, 1 },
		{ "skipNextTurnScreen", &skipNextTurnScreen, nullptr, 1 },
		{ "alienBleeding", &alienBleeding, nullptr, 1 }, // (the owner: "lets push alien bleeding to on under our apply recommended oxce settings")
		{ "oxceLinks", &oxceLinks, nullptr, 1 },
		{ "oxcePediaShowClipSize", &oxcePediaShowClipSize, nullptr, 1 },
		{ "oxceInterceptGuiMaintenanceTime", nullptr, &oxceInterceptGuiMaintenanceTime, 2, 2 },
		{ "oxceShowBaseNameInPopups", &oxceShowBaseNameInPopups, nullptr, 1 },
		{ "oxceBaseInfoScaleEnabled", &oxceBaseInfoScaleEnabled, nullptr, 1 },
		{ "oxceShowAccuracyOnCrosshair", nullptr, &oxceShowAccuracyOnCrosshair, 2, 2 },
	};
	// Keys survive reordering of the recommendations. Ignore unknown or invalid
	// entries, and keep later manual edits even when restoring after a restart.
	const bool undo = action == Recommendation::Undo;
	std::map<std::string, int> saved;
	if (undo)
	{
		std::istringstream input(previousGameOptions);
		std::string key;
		int value;
		while (input >> key >> value) saved[key] = value;
	}

	std::vector<GameOptionChange> changes;
	std::ostringstream backup;
	for (const GameOption &option : recommended)
	{
		if (mod && mod->getFixedUserOptions().count(option.id)) continue;
		// PathPreview is a bitmask enum. Read and write it through its own type.
		const int before = option.flag ? int(*option.flag) : option.number ? *option.number : int(*option.path);
		int after = option.value;
		if (undo)
		{
			const auto it = saved.find(option.id);
			if (it == saved.end() || before != option.value) continue;
			after = it->second;
		}
		if (before == after || after < 0 || after > option.maximum) continue;
		changes.push_back({option.id, before, after, option.flag != nullptr});
		if (!confirm) continue;
		if (!undo) backup << option.id << ' ' << before << ' ';
		if (option.flag) *option.flag = after != 0;
		else if (option.number) *option.number = after;
		else *option.path = static_cast<PathPreview>(after);
	}
	if (confirm && !changes.empty())
	{
		previousGameOptions = backup.str();
		fpsGameOptions = !undo;
	}
	return changes;
}

/**
 * The akimbo setting as it stands: Off (0), Full (1, any two guns) or Realistic (2, one-handed
 * guns only). Unset (-1: a profile from 1.08 not settled yet, or the defaults just restored on the
 * 3D VIEW tab), it's what 1.08's two settings say, which now only tell whether akimbo is on just
 * now (the akimbo key switches them, see FirstPersonMode::toggleAkimbo): "Realistic akimbo" YES
 * Realistic, else "Full akimbo" YES Full, NO Off.
 * @return 0, 1 or 2.
 */
int akimboChoice()
{
	if (Options::fpsAkimbo >= 0 && Options::fpsAkimbo <= 2)
	{
		return Options::fpsAkimbo;
	}
	return Options::fpsAkimboRealistic ? 2 : (Options::fpsDualWield ? 1 : 0);
}

/**
 * The smoke setting as it stands: Original (1) or Modern (2). 1.0's Solid (0) is gone: it's
 * Original now. Unset (-1: a profile from 0.9 not settled yet, or the defaults just restored on
 * the 3D VIEW tab), it's what 0.9's "See-through smoke" says: YES Modern, NO Original.
 * @return 1 or 2.
 */
int smokeMode()
{
	if (Options::fpsSmoke == 1 || Options::fpsSmoke == 2)
	{
		return Options::fpsSmoke;
	}
	if (Options::fpsSmoke == 0)
	{
		return 1;
	}
	return Options::fpsSeeThroughSmoke ? 2 : 1;
}

/**
 * How far the big 3D view reaches (setting "View distance"): at its first value, 60, as far as
 * the mod has it (maxViewDistance: 60 in ours, so nothing changes; a mod that wants a shorter or
 * a longer view keeps it), else the distance chosen (10 to 200 tiles, as the mod's may be). The
 * small views (the helmet and map cameras) keep their own, shorter reach.
 * @param mod The game's rules.
 * @return The reach, in tiles.
 */
int viewDistance(const Mod *mod)
{
	return Options::fpsViewDistance == DefaultViewDistance ? mod->getFirstPerson().getMaxViewDistance()
		: std::clamp(Options::fpsViewDistance, 10, 200);
}

/**
 * Registers the add-on's options with the game's (called from Options::createOptionsOTHER, the
 * engine's place for a fork's own options), so they are loaded, saved and reset to their
 * defaults like any other option. Category STR_FIRST_PERSON is only listed by the 3D VIEW tab,
 * so they stay out of the other option screens; the tab lists them in the order they are
 * added here.
 * @param options The game's list of options, which they are added to.
 */
void createOptions(std::vector<OptionInfo> &options)
{
	using namespace Options;
	const char *category = "STR_FIRST_PERSON";
	options.push_back(OptionInfo(OPTION_OXC, "battleProjectileCamera", &battleProjectileCamera, 0, "STR_FPS_PROJECTILE_CAMERA", "STR_BATTLESCAPE"));
#if defined(__linux__) && !defined(__ANDROID__)
	// (Mesa's AMD_DEBUG given a value, an empty one, which Mesa reads as none, unless the player gave one: while the game
	// still runs on one thread, as it does here, before the game's window. The card may be opened again later with it
	// changed, on the renderer's thread while the game's runs on, see FirstPersonGpu.cpp, settleCompiler: changing a
	// variable's value is safe beside a thread reading the environment, adding one isn't.)
	setenv("AMD_DEBUG", "", 0);
#endif

	// The settings (YES/NO switches and numbers), in the order the Settings list shows them.
	// First the headline feature: hovering a soldier's button shows that soldier's helmet camera.
	// The presets (see choosePreset): how it plays (FAITHFUL to FPS, Extended+ the default; Custom the number after the last)
	// and how fine it is drawn (Low, Medium, High; Custom), each with the player's own mix of its settings kept
	// (unlisted: no description).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsPreset", &fpsPreset, 1, "STR_FPS_PRESET", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCustomPreset", &fpsCustomPreset, "", "", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsPresetTables", &fpsPresetTables, 0, "", category)); // (which tables of presets the profile has seen: see settlePresets; unlisted)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLastInstallWarning", &lastInstallWarning, ""));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsOpenGLOutputSet", &fpsOpenGLOutputSet, false, "", category)); // (legacy profile flag, no longer used to choose the presentation path)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCardCompiler", &fpsCardCompiler, "", "", category)); // (Mesa's compiler found right for the card and its driver, see FirstPersonGpu::Compiler; unlisted)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsKeyDefaults", &fpsKeyDefaults, 0, "", category)); // (the defaults a profile from before was given, once each: see settleOptions; unlisted)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMapZoom", &fpsMapZoom, 0, "", category)); // (the tactical map's zoom as the player last had it; 0: not chosen yet; unlisted)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGraphicsDetail", &fpsGraphicsDetail, 1, "STR_FPS_GRAPHICS_DETAIL", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCustomGraphics", &fpsCustomGraphics, "", "", category));
	// Keep the previous values private to the review dialog.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGameOptionsUndo", &previousGameOptions, "", "", "STR_FIRST_PERSON_SAVED"));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGameOptions", &fpsGameOptions, false, "STR_FPS_GAME_OPTIONS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSoldierPreview", &fpsSoldierPreview, true, "STR_FPS_SOLDIER_PREVIEW", category));
	// And on the isometric map, the selected soldier's helmet camera in a window: off, small,
	// medium or large (0 to 3).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMapCamera", &fpsMapCamera, 1, "STR_FPS_MAP_CAMERA", category));
	// The navigation inset is independent of the full-screen map and graphics presets.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimap", &fpsMinimap, 0, "STR_FPS_MINIMAP", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimapStyle", &fpsMinimapStyle, 1, "STR_FPS_MINIMAP_STYLE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimapOrientation", &fpsMinimapOrientation, 0, "STR_FPS_MINIMAP_ORIENTATION", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimapRange", &fpsMinimapRange, 0, "STR_FPS_MINIMAP_RANGE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimapAlerts", &fpsMinimapAlerts, true, "STR_FPS_MINIMAP_ALERTS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMinimapTrail", &fpsMinimapTrail, true, "STR_FPS_MINIMAP_TRAIL", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsTacticalMap", &fpsTacticalMap, true, "STR_FPS_TACTICAL_MAP", category));
	// The tactical map from the isometric battlescape too, in place of the game's own map screen (a player, GitHub
	// issue #217: "Tac map replace Normal map in iso? ... Still could make it toggle if you want for the purists").
	// Off by default: the isometric game stays the game's own unless asked.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsTacticalMapIso", &fpsTacticalMapIso, false, "STR_FPS_TACTICAL_MAP_ISO", category));
	// On the tactical map the wheel changes the level and zooms with Ctrl (a player, GitHub issue #215: "mouse wheel
	// should default to elevation change, not zoom"). Off by default: the owner had the wheel zoom ("the mouse wheel
	// should not scroll levels of the map up down but zoom the map in/out").
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMapWheelLevels", &fpsMapWheelLevels, true, "STR_FPS_MAP_WHEEL_LEVELS", category));
	// The helmet cameras see as the soldier's eyes do (a player, GitHub issue #90: an X-Com Files
	// X-Bat's heat vision saw through smoke, its camera didn't): their heat vision through smoke
	// and fire. Off (the owner: a realistic camera, as before, by default): a camera hasn't the
	// wearer's eyes.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCameraEyes", &fpsCameraEyes, false, "STR_FPS_CAMERA_EYES", category));
	// The helmet cameras' artifacts (a player, GitHub issue #121: "Option to disable film grain in
	// mini camera ... LESS neat when Camera becomes illegible for longer than say, 250ms"): the
	// feeds' bad signal and spells of static as they are, Normal (0, the default); Light (1), a
	// lighter static and no glitch longer than LightGlitchLongest; or None (2), a clean feed.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCameraArtifacts", &fpsCameraArtifacts, 1, "STR_FPS_CAMERA_ARTIFACTS", category));
	// Mouse look: how fast the view turns (1 to 20), up and down swapped or not, and the field
	// of view across the screen, in degrees (50 to 110).
#if !SDL_VERSION_ATLEAST(2, 0, 0) // Desktop controller bridge; Quest keeps its existing VR input.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsController", &fpsController, true, "STR_FPS_CONTROLLER", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerProfile", &fpsControllerProfile, 0, "STR_FPS_CONTROLLER_PROFILE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSoldierReadiness", &fpsSoldierReadiness, false, "STR_FPS_SOLDIER_READINESS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerHints", &fpsControllerHints, true, "STR_FPS_CONTROLLER_HINTS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerGyro", &fpsControllerGyro, false, "STR_FPS_CONTROLLER_GYRO", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerGyroSpeed", &fpsControllerGyroSpeed, 5, "STR_FPS_CONTROLLER_GYRO_SPEED", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerDeadzone", &fpsControllerDeadzone, 18, "STR_FPS_CONTROLLER_DEADZONE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerPointerSpeed", &fpsControllerPointerSpeed, 5, "STR_FPS_CONTROLLER_POINTER", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerLookSpeed", &fpsControllerLookSpeed, 5, "STR_FPS_CONTROLLER_LOOK", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsControllerInvertY", &fpsControllerInvertY, false, "STR_FPS_CONTROLLER_INVERT", category));
#endif
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMouseSensitivity", &fpsMouseSensitivity, 5, "STR_FPS_MOUSE_SENSITIVITY", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsInvertMouse", &fpsInvertMouse, false, "STR_FPS_INVERT_MOUSE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFieldOfView", &fpsFieldOfView, 75, "STR_FPS_FIELD_OF_VIEW", category));
	// Zoom: holding the zoom key (or the right button in mouse look) looks 4 times closer.
	// The middle button as on the isometric map: a click on a unit in sight shows it (the game's
	// unit screen); anywhere else it frees the cursor, as always.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMiddleClickIdentify", &fpsMiddleClickIdentify, true, "STR_FPS_MIDDLE_CLICK_IDENTIFY", category));
	// Turning: free, the soldier facing wherever you look (NO), or by the game's rules (YES): the
	// head looks up to 45 degrees off the soldier's facing for free, further turns them at the
	// game's cost. YES by default (a player, GitHub issue #63: "It being off, is basically a cheat";
	// the defaults are the game's own mechanics).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsTurnCost", &fpsTurnCost, true, "STR_FPS_TURN_COST", category));
	// Turning by the rules, a sidestep first turns the soldier to face the view (a step back: side-on), front armour to what is looked at.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSidestepFaceView", &fpsSidestepFaceView, false, "STR_FPS_SIDESTEP_FACE_VIEW", category));
	// The compass at the top right: where you look, the soldier's facing, and turning by the
	// rules, when looking further will cost time units.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCompass", &fpsCompass, true, "STR_FPS_COMPASS", category));
	// ...and round it, what a step each way costs in time units (and a level up or down, and a turn).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCompassCosts", &fpsCompassCosts, false, "STR_FPS_COMPASS_COSTS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIncomingFire", &fpsIncomingFire, true, "STR_FPS_INCOMING_FIRE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsNearMissIndicator", &fpsNearMissIndicator, false, "STR_FPS_NEAR_MISS_INDICATOR", category));
	// Moving: free walking or tile by tile (0 free, 1 tiles: a key press walks one tile), walking
	// speed in tiles per second (1 to 8; every tile still costs its time units),
	// the view bobbing with the steps, time units a flying soldier pays per level up or down
	// (0 = free) and whether that overrides the game's own cost for each unit, jumping over low
	// obstacles, falling off ledges, and how many voxels below the game's eye height the camera
	// sits (0 to 6).
	// (New installs start with the game's own mechanics where the 3D view adds its own: tile by
	// tile, flight at the game's cost, no vaulting; a player's report, GitHub issue #27.)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMovement", &fpsMovement, 1, "STR_FPS_MOVEMENT", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsWalkSpeed", &fpsWalkSpeed, 4, "STR_FPS_WALK_SPEED", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHeadBob", &fpsHeadBob, true, "STR_FPS_HEAD_BOB", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFlightCost", &fpsFlightCost, 0, "STR_FPS_FLIGHT_COST", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFlightCostOverride", &fpsFlightCostOverride, false, "STR_FPS_FLIGHT_COST_OVERRIDE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVault", &fpsVault, false, "STR_FPS_VAULT", category));
	// A right click on a closed door pointed at, within the soldier's reach, opens it, as on the isometric map (a
	// player, GitHub issue #244: "greater iso parity"); see FirstPersonMode::handleMouse.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsRightClickDoors", &fpsRightClickDoors, true, "STR_FPS_RIGHT_CLICK_DOORS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFalling", &fpsFalling, true, "STR_FPS_FALLING", category));
	// Fall damage, on its own (a player, GitHub issue #137: "Falling" off to play without the
	// damage also stopped every step off a ledge): off, a landing only jolts the view.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFallDamage", &fpsFallDamage, false, "STR_FPS_FALL_DAMAGE", category));
	// Power off in midair uses gravity. The old controlled descent remains available for diagnostics.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFallWhenFlightStops", &fpsFallWhenFlightStops, true, "STR_FPS_FALL_WHEN_FLIGHT_STOPS", category));
	// A step off a ledge onto ground no one can walk on, or where no step leads out (a player's
	// report: X-Com Files' blood moat, which the map never lets a soldier into, soft-locked one),
	// stops at the edge with a warning; pushing that way again (or jumping) goes over.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSafeLanding", &fpsSafeLanding, true, "STR_FPS_SAFE_LANDING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsEyeLower", &fpsEyeLower, 3, "STR_FPS_EYE_LOWER", category));
	// Shooting: the game's own accuracy (YES) or FPS-style shooting along the crosshair (NO; shown
	// the other way round, as "FPS-style shooting (easier)", NO at first: a player's report, GitHub
	// issue #27, new players switched it thinking it the faithful way), and firing a gun in each
	// hand at once (akimbo): off (0), any two guns (1, full), or one-handed guns only (2,
	// realistic). Unset (-1) until settled (see settleOptions) from 1.08's two settings, which
	// stay, unlisted, as whether akimbo is on just now (the akimbo key switches them; at most one).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFaithfulTargeting", &fpsFaithfulTargeting, true, "STR_FPS_FPS_STYLE", category));
	// Recoil (a player, GitHub issue #67: for players whom a moving view bothers): off, the view
	// neither kicks up at each shot nor climbs in a burst; the gun in hand still kicks back.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsRecoil", &fpsRecoil, true, "STR_FPS_RECOIL", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAkimbo", &fpsAkimbo, -1, "STR_FPS_AKIMBO", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDualWield", &fpsDualWield, false, "STR_FPS_DUAL_WIELD", "STR_FIRST_PERSON_SAVED"));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAkimboRealistic", &fpsAkimboRealistic, false, "STR_FPS_AKIMBO_REALISTIC", "STR_FIRST_PERSON_SAVED"));
	// Akimbo's style: the two guns take turns round by round, each round resolved before the next
	// leaves, as an auto burst's (NO), or fire as a volley, both rounds at once and landing together
	// as a shotgun's pellets (YES); either way each less accurate, for the more expensive gun's shot
	// and a tenth. Its key switches it in play.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAkimboVolley", &fpsAkimboVolley, false, "STR_FPS_AKIMBO_VOLLEY", category));
	// The game's auto-equip hands out guns before melee weapons, in the mod's item order (a player's
	// report, GitHub issue #46; patch 113's way, now a choice). Off: OXCE's own auto-equip, unchanged.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAutoEquipGunsFirst", &fpsAutoEquipGunsFirst, true, "STR_FPS_AUTO_EQUIP_GUNS_FIRST", category));
	// Leaning: standing to one side of the tile's middle shoots from that side (the game's
	// off-centre origins), to peek round corners; and leaning out with the lean keys: off (0),
	// the eye moves to the side (1, peek), and the view tilts with it (2, tilt).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLeanShots", &fpsLeanShots, false, "STR_FPS_LEAN_SHOTS", category));
	// Throws and arcing shots: Classic (0), aimed at a tile's middle from one of the game's
	// eight points round the unit; or Modern (1), at the exact point under the crosshair from a
	// point that slides round the unit with the view, so the curve moves smoothly with the aim.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsThrowing", &fpsThrowing, 0, "STR_FPS_THROWING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLean", &fpsLean, 0, "STR_FPS_LEAN", category));
	// Melee at the wall, door or object the soldier faces (the game's terrain melee, on even if
	// the mod leaves it off) and at a body lying in front.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMeleeTerrain", &fpsMeleeTerrain, false, "STR_FPS_MELEE_TERRAIN", category));
	// With terrain melee on (that setting or the mod's): melee at the floor or ceiling under the
	// crosshair too.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMeleeFloors", &fpsMeleeFloors, true, "STR_FPS_MELEE_FLOORS", category));
	// Light, atmosphere and sound: smooth lighting between tiles, ray-traced shadows, a
	// flashlight, night vision only with the right gear, tenser music while aliens are in sight,
	// the ticks of a hit and a kill, smoke drawn as the soldier's eyes see through it, and
	// unlimited tactical flares.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSmoothLighting", &fpsSmoothLighting, true, "STR_FPS_SMOOTH_LIGHTING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsShadows", &fpsShadows, true, "STR_FPS_SHADOWS", category));
	// The distance haze on land: normal (0), light (1), clear (2: only a thin fade where the
	// view ends). Under the sea the murk stays.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHaze", &fpsHaze, 0, "STR_FPS_HAZE", category));
	// Terrain the squad hasn't seen yet (the owner: three ways, from today's to the most costly, for
	// whole-map screenshots too): Mist (0), slate shapes turning misty further off, as since 1.03;
	// Fog (1), dark slate shapes (0.9's) in a fog rising from the edge of the game's sight to the
	// view's reach, as thick as the distance haze has it; Visible (2), drawn as seen terrain is, a
	// little greyer, in the usual haze. Units and items stay hidden until seen, whichever.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsUnseenTerrain", &fpsUnseenTerrain, 0, "STR_FPS_UNSEEN_TERRAIN", category));
	// How far the 3D view reaches, in tiles (see viewDistance): 60, as the mod has it, or further
	// (80, 100, 130, 160, 200), the haze closing in over the last stretch as before.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsViewDistance", &fpsViewDistance, DefaultViewDistance, "STR_FPS_VIEW_DISTANCE", category));
	// The fog of war in 3D (a player, GitHub issue #115: going down stairs, the floor below stayed
	// dark "despite looking directly at it" until the soldier stood on it): Off (0), terrain the view
	// itself sees within the game's sight range is drawn as seen, explored or not (beyond it the
	// setting "Unseen terrain" rules); As the map (1), only what the game has explored. The 3D view
	// only: the map and the game's exploring stay the game's, and units and items stay hidden until
	// seen, whichever.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFogOfWar", &fpsFogOfWar, 0, "STR_FPS_FOG_OF_WAR", category));
	// Wall paint (a player, GitHub issue #111: from behind a house its walls showed the beige of its
	// rooms, not its outside): the faces of walls the isometric art never shows, a west wall's west face
	// and a north wall's north face (see FirstPersonView::findWallPaints). As the art (0): the paint of
	// the face it shows, as before. Each side (1): a building's outer walls in the paint of the side
	// they face, its outside or the room inside. All rooms (2): the walls between its rooms too, each
	// face in its room's. The faces the map shows stay as it draws them; doors, and windows' frames and
	// glass, keep theirs. Since GitHub issue #264 no row on the tab and always All rooms (the owner: "lets have All rooms
	// always and thats it"; HiddenSettings, see WallPaintLevel in FirstPersonViewShared.h).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsWallPaint", &fpsWallPaint, 2, "STR_FPS_WALL_PAINT", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCombatMusic", &fpsCombatMusic, false, "STR_FPS_COMBAT_MUSIC", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHitSounds", &fpsHitSounds, false, "STR_FPS_HIT_SOUNDS", category));
	// The 3D view's ambient sounds (the owner: "The weather effects should also have nonobtrusive
	// sound. Namely rain and wind. The fire burning in front of you should also have a sound"),
	// made by the game (see FirstPersonAmbience): Off (0), Quiet (1, half as loud), On (2).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAmbientSounds", &fpsAmbientSounds, 2, "STR_FPS_AMBIENT_SOUNDS", category));
	// The soldier looked through bursting (setting "Obliteration") freezes the sound as a hung computer does: the blow's sound
	// plays its first tenth of a second, that over and over, then silence (a player, GitHub issue #291: "play maybe the
	// first 100ms of it, before "freezing" audio ... before muting at 700ms ... Maybe have as setting under sounds though, for
	// the sensory effected"; see FirstPersonMode::battleSoundPlayed). Off, it sounds as any other.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsBurstSoundFreeze", &fpsBurstSoundFreeze, true, "STR_FPS_BURST_SOUND_FREEZE", category));
	// The smoke: the original games' own frames, see-through where the soldier sees through the
	// smoke and stacked where the sight runs out (1); soft clouds, solid where they block the
	// soldier's sight (2). (1.0's Solid, 0, is gone.) Unset (-1) until settled (see settleOptions)
	// from 0.9's "See-through smoke", kept below, unlisted.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSmoke", &fpsSmoke, -1, "STR_FPS_SMOKE", category));
	// The most opaque Modern's smoke is drawn, in percent: the thickest smoke's, thinner smoke less,
	// and smoke over smoke builds up to it and no further (a player's report, GitHub issue #98:
	// stacked smoke hid more than the game's sight rules); in the dark, by the light where it
	// hangs, the night value (a player: "non full smoke can be blinding" at night and on dark
	// maps), the two blended in between.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSmokeOpacity", &fpsSmokeOpacity, 80, "STR_FPS_SMOKE_OPACITY", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsNightSmokeOpacity", &fpsNightSmokeOpacity, 45, "STR_FPS_NIGHT_SMOKE_OPACITY", category));
	// 0.9's "See-through smoke" (YES/NO), loaded and saved but listed nowhere (a category no
	// options screen shows): it gives the smoke setting its first value.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSeeThroughSmoke", &fpsSeeThroughSmoke, true, "STR_FPS_SEE_THROUGH_SMOKE", "STR_FIRST_PERSON_SAVED"));
	// Looks: the weapon in hand (always made of voxels), sprite upscaling (0 off, 1 smooth,
	// 2 smooth + detail, 3 finest: six times bigger; the default, a profile saved before keeps its
	// value), muzzle flashes, particles (0 none, 1 effects, 2 everything),
	// UFOs with steady hulls, glowing lights, coloured light and an aura, and the pixel size
	// (1 to 3: one ray colours a block of pixels that wide and high, for speed).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsViewModel", &fpsViewModel, true, "STR_FPS_VIEW_MODEL", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLaserGlow", &fpsLaserGlow, true, "STR_FPS_LASER_GLOW", category));
	// (The Quest build starts at Smooth+, 2: the owner's choice for its CPU, build 115.)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSpriteUpscale", &fpsSpriteUpscale, QuestBuild ? 2 : 3, "STR_FPS_SPRITE_UPSCALE", category));
	// Soldiers' and aliens' sprites a little smaller (80 to 100% of the isometric map's size).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsUnitSize", &fpsUnitSize, 100, "STR_FPS_UNIT_SIZE", category));
	// Units (one tile big or two by two) as 3D bodies made from their own sprites (see VoxelUnits; the owner's sub-project).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVoxelUnits", &fpsVoxelUnits, false, "STR_FPS_VOXEL_UNITS", category));
	// (3DIso, research: the isometric map drawn by the 3D renderer, see FirstPersonMode::updateIsoView)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIso", &fpsIso, false, "STR_FPS_ISO", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoArt", &fpsIsoArt, 0, "STR_FPS_ISO_ART", category));
	// (2x the battlescape by default: as sharp as the display nearly, as fast as the battlescape's size; the owner's word, GitHub
	// issue #288: at 2560x1440 57 frames a second against 36 at the display's)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoResolution", &fpsIsoResolution, 2, "STR_FPS_ISO_RESOLUTION", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoEffects", &fpsIsoEffects, true, "STR_FPS_ISO_EFFECTS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoFlight", &fpsIsoFlight, 1, "STR_FPS_ISO_FLIGHT", category)); // (0 off, 1 quick, 2 smooth; Quick since GitHub issue #299, see gameplaySwitches)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoSmoothFocus", &fpsIsoSmoothFocus, false, "STR_FPS_ISO_SMOOTH_FOCUS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoShotCamera", &fpsIsoShotCamera, false, "STR_FPS_ISO_SHOT_CAMERA", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoWeather", &fpsIsoWeather, false, "STR_FPS_ISO_WEATHER", category));
	// 3DIso's flashlight, switched on and off with F as in 3D: 0 none; 1 Soldier, the selected soldier's, a Half-Life spot on the
	// tile under the cursor; 2 Cursor, a light standing at the cursor (a player, GitHub issue #288: "maybe looking should have
	// the flashlight effect (halflife version) shine on cursor? As an option of course"; the owner: "An optional half-life
	// flashlight on cursor", then "a third 3DIso flashlight option - 'cursor flashlight' that is just a general point light at
	// the cursor location on the press of F"). Off by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoFlashlight", &fpsIsoFlashlight, 0, "STR_FPS_ISO_FLASHLIGHT", category));
	// 3DIso's laser sight and arc preview (a player, GitHub issue #306: "Line drawn to shoot point at all times, not just when
	// confirming fire. Arc previews, which do the same"; the owner: "yes a laser sight but a setting for 3DIso on/off", "Laser
	// should be when targeting. And all laser and arcs preview etc are on/off settings"): while the map aims a straight shot, its
	// line to where it goes; a throw or an arcing shot, its curve and landing (see FirstPersonMode::updateIsoTrajectory). On.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoLaser", &fpsIsoLaser, true, "STR_FPS_ISO_LASER", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoArcs", &fpsIsoArcs, true, "STR_FPS_ISO_ARCS", category));
	// 3DIso's aim (a player, GitHub issue #308: "having it on all the time is, functionally, more painful than I anticipated",
	// "mouse on unit aims always at its center mass ... default off, while alt enables fine shooting"): 0 Classic, a straight
	// shot fired from the map goes for its tile as the game aims it (a unit's middle), as before 1.18's exact aim; 1 Exact,
	// for the point under the cursor; with Classic, Shift held as it fires gives the exact point (see FirstPersonMode::isoAimsExact).
	// First person keeps its own "Aim at exact point". Classic for new and older profiles alike (the owner's word).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoAim", &fpsIsoAim, 0, "STR_FPS_ISO_AIM", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoEmptyCursor", &fpsIsoEmptyCursor, true, "STR_FPS_ISO_EMPTY_CURSOR", category));
	// (3DIso's level changes and art switches gliding, or at once as on the map: a player, GitHub issue #281)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsIsoSmooth", &fpsIsoSmooth, true, "STR_FPS_ISO_SMOOTH", category));
	// The isometric map as a command post's screens (see CommandFeed; the owner: "Live command feed - herein the iso mode
	// is replaced with realistic combat dashboard"): the soldiers' helmet cameras in a row along the top, the map below as
	// a drone's feed, black and white with static, and the tactical map beside it. Experimental, off by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFeedNative", &fpsFeedNative, true, "STR_FPS_FEED_NATIVE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFeedMiniHud", &fpsFeedMiniHud, true, "STR_FPS_FEED_MINI_HUD", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCommandFeed", &fpsCommandFeed, false, "STR_FPS_COMMAND_FEED", category));
	// The bodies twice as fine: a quarter of a voxel a cell, from the sprites enlarged twice (the owner: "Lets go with 2x").
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMuzzleFlash", &fpsMuzzleFlash, true, "STR_FPS_MUZZLE_FLASH", category));
	// The flashlight: 0 a beam from the weapon, a spot on the crosshair that fades with the distance; 1 a light where
	// the crosshair's line meets the world, the same at any range (a player's request, GitHub issue #232, after an
	// old shooter's flashlight: "it makes the flashlight usable at virtually any distance").
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFlashlightReach", &fpsFlashlightReach, 0, "STR_FPS_FLASHLIGHT", category));
	// A unit hit, standing or down, flashes for a moment (the owner, on GitHub issue #74: its own
	// setting); off, it only flinches. "Muzzle flashes" off turns it off too (every flash: the
	// setting for players whom flashing light bothers).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHitFlash", &fpsHitFlash, true, "STR_FPS_HIT_FLASH", category));
	// Fire's colours mixed from frame to frame (1.14's "Smoother fire", which had no setting: a
	// player looked for it, GitHub issue #146); off, the frames dissolve dot by dot, as before 1.14.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSmoothFire", &fpsSmoothFire, true, "STR_FPS_SMOOTH_FIRE", category));
	// A unit killed beyond the game's own overkill (its rule for one that leaves no corpse) bursts into the pieces of its
	// body, and a blast bursts the bodies lying on the floor (a player, GitHub issue #257; the owner: "Lets just do
	// obliteration effect - also bodies on the floor"). Since GitHub issue #310 its row is Off, On or Override, setting the two
	// below with it ("1 obliteration option"), and this one stays on: the bursts of a mod's own overkill show with Off too.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObliteration", &fpsObliteration, true, "STR_FPS_OBLITERATION", category));
	// "Gore" (once "Obliteration gore"): the blood of a burst stains the walls, floors and ceilings it lands on (the owner, on
	// GitHub issue #284); since GitHub issue #310 a kill far past a unit's health sprays its blood, and fire chars a body.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObliterationGore", &fpsObliterationGore, true, "STR_FPS_OBLITERATION_GORE", category));
	// (a burst close before the eye spatters the 3D view with its blood, running down: the owner, "Make the whole obliteration visceral")
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObliterationLens", &fpsObliterationLens, true, "STR_FPS_OBLITERATION_LENS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsBloodTrails", &fpsBloodTrails, false, "STR_FPS_BLOOD_TRAILS", category));
	// Under water blood clouds in the water instead of lying on the floor (the owner: "if mission is underwater the bleeding should be
	// a cloud instead of on the floor as blood diffuses in water", and "make water blood on/off on default"); off, as on land.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsUnderwaterBlood", &fpsUnderwaterBlood, true, "STR_FPS_UNDERWATER_BLOOD", category));
	// Under the sea, slow drifting patches of stirred water bend the picture a little (the owner, on a sprite flicker a player
	// took for one, GitHub issue #300: "looks like a nice effect ... introduce some random water mixing/warble effects around
	// soldiers or anywhere in the underwater map - but it should be lean and performant"). On by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsWaterWarble", &fpsWaterWarble, true, "STR_FPS_WATER_WARBLE", category));
	// The original games' explosives, lasers and plasma (TFTD's Gauss and Sonic) with overkill, as the big mods give
	// theirs (the owner: "make a setting ... obliteration in UEU and TFTD on/off. And replicate xpiratez and xcom files
	// obliteration for og games also"): a unit they take past minus three quarters of its health (the owner: "Make it 75%") leaves no corpse (and with
	// "Obliteration" bursts in 3D). Only where no loaded mod gives any weapon overkill of its own. Off by default: it
	// changes the games' rules (corpses lost). See overkillDamageType. "Obliteration" On since GitHub issue #310.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObliterationClassic", &fpsObliterationClassic, false, "STR_FPS_OBLITERATION_CLASSIC", category));
	// (the same rule in mods with overkill of their own, for their weapons without it: the owner, on GitHub issue #284;
	// "Obliteration" Override since GitHub issue #310)
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObliterationAllMods", &fpsObliterationAllMods, false, "STR_FPS_OBLITERATION_ALL_MODS", category));
	// Screen shake (a player, GitHub issue #67): off, nothing shakes the view (explosions, hits,
	// falls, landings, panic, one's own shots).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsScreenShake", &fpsScreenShake, true, "STR_FPS_SCREEN_SHAKE", category));
	// Futuristic night vision (a player, GitHub issue #88: the map's night vision leaves units and
	// items their own colours): units, bodies and items keep theirs, the world goes green. Off (the
	// owner: realistic, by default), everything goes green.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsNightVisionUnits", &fpsNightVisionUnits, true, "STR_FPS_NIGHT_VISION_UNITS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsParticles", &fpsParticles, 2, "STR_FPS_PARTICLES", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsUfoLights", &fpsUfoLights, false, "STR_FPS_UFO_LIGHTS", category));
	// Parts the map draws but gives no shape (no voxels: ladders, lifts' pads, walls of laser
	// beams), shown as see-through ghosts of their art: 0 none, 1 lifts and ladders (the parts
	// with the grav lift flag), 2 all of them.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGhostParts", &fpsGhostParts, 2, "STR_FPS_GHOST_PARTS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGhostOpacity", &fpsGhostOpacity, 50, "STR_FPS_GHOST_OPACITY", category));
	// What is left of a sliding door once open, as a ghost: seen through, never in the way (see FirstPersonView::openDoorModel).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGhostOpenDoors", &fpsGhostOpenDoors, true, "STR_FPS_GHOST_OPEN_DOORS", category));
	// The crops, flower beds and rubble the game gives no real shape, drawn solid as on the map (see
	// buildRelief, buildCropBlock): a bit see-through instead (SeeThroughCropOpacity of the pixels),
	// so whoever stands in a field shows (the owner's ask, apart from the ghosts' opacity).
	// A lift anywhere (a building's elevator, an alien base's; a UFO's has its own with "UFO lights and aura"): a beam of light
	// rising through it, in the colours of its pad.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLiftBeams", &fpsLiftBeams, true, "STR_FPS_LIFT_BEAMS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSeeThroughCrops", &fpsSeeThroughCrops, true, "STR_FPS_SEE_THROUGH_CROPS", category));
	// A corpse or item pointed at, the game's line passing it to something behind: drawn faint, at
	// the ghost opacity (the game's shots pass through them). Off by default and in every preset (the owner).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSeeThroughCorpses", &fpsSeeThroughCorpses, true, "STR_FPS_SEE_THROUGH_CORPSES", category)); // (Extended+'s since GitHub issue #299, see gameplaySwitches)
	// The map's edge as small red dots on the floor, nothing beyond it, instead of the tape.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDiscreetEdge", &fpsDiscreetEdge, false, "STR_FPS_DISCREET_EDGE", category));
	// Deck launch flags only seed a new profile. Missing keys and Restore
	// Defaults must select the same renderer. A saved CPU choice still wins.
	const char *deck = std::getenv("OXC3D_DECK_PROFILE");
	const int defaultRenderer = deck && std::strcmp(deck, "1") == 0 ? 1 : 0;
	options.push_back(OptionInfo(OPTION_OTHER, "fpsRenderer", &fpsRenderer, defaultRenderer, "STR_FPS_RENDERER", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsViewResolution", &fpsViewResolution, 0, "STR_FPS_VIEW_RESOLUTION", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHudScale", &fpsHudScale, 0, "STR_FPS_HUD_SCALE", category));
	// Fewer rays than pixels on the card, magnified (in percent each way; 0: Auto, by the frame rate): for a weak card.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsRenderScale", &fpsRenderScale, 100, "STR_FPS_RENDER_SCALE", category));
	// A finer picture than the old game's, on the graphics card only (Renderer: GPU), each off by default: several rays a
	// pixel, the sun's shadows with soft edges, a shadow from every lamp and flare, and corners and creases darkened.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSupersampling", &fpsSupersampling, 0, "STR_FPS_SUPERSAMPLING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSoftShadows", &fpsSoftShadows, false, "STR_FPS_SOFT_SHADOWS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAllLightShadows", &fpsAllLightShadows, false, "STR_FPS_ALL_LIGHT_SHADOWS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAmbientOcclusion", &fpsAmbientOcclusion, false, "STR_FPS_AMBIENT_OCCLUSION", category));
	// The 3D world in full colour, past the palette (the graphics card, 3D resolution Display, a 32-bit display), and the
	// light on it blended where the palette's picture dithers. Off by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsTrueColor", &fpsTrueColor, false, "STR_FPS_TRUE_COLOR", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSmoothLight", &fpsSmoothLight, false, "STR_FPS_SMOOTH_LIGHT", category));
	// In full colour: shots in flight, explosions, fires and a muzzle flash light what is round them in their own colour.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsColoredLights", &fpsColoredLights, false, "STR_FPS_COLORED_LIGHTS", category));
	// In full colour: the sea mirrors the sky and what stands in it.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsReflections", &fpsReflections, false, "STR_FPS_REFLECTIONS", category));
	// With "Reflections": the alien entertainment panels' screens are still water standing on end, rippling and mirroring
	// the room (a player, GitHub issue #261: "trippy"; the owner: "Build it"). The mod's table names the panels
	// (`liquidScreens:`). On by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLiquidScreens", &fpsLiquidScreens, true, "STR_FPS_LIQUID_SCREENS", category));
	// In full colour: the flashlight, flares, lamps and coloured lights show as beams and glows in smoke and under the sea.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLightShafts", &fpsLightShafts, false, "STR_FPS_LIGHT_SHAFTS", category));
	// On the graphics card: walls, floors and hulls show a little relief read from their own drawings (0 off, 1 subtle, 2 strong). Off by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSurfaceRelief", &fpsSurfaceRelief, 0, "STR_FPS_SURFACE_RELIEF", category));
	// On the graphics card: a UFO's hull is metal (0 off; 1 sheen: it glints in the sun and under lamps; 2 mirror: and
	// faintly mirrors what is round it, with "Reflections"). Off by default.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsMetallic", &fpsMetallic, 0, "STR_FPS_METALLIC", category));
	// VR with "Renderer": GPU, on a headset: the eyes' pictures stay on the graphics card and go to the headset's display
	// from there (nothing read back, nothing uploaded again). NO: read back and uploaded, as the CPU's eyes are.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrCardEyes", &fpsVrCardEyes, true, "STR_FPS_VR_CARD_EYES", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsPixelSize", &fpsPixelSize, 1, "STR_FPS_PIXEL_SIZE", category));
	// The crosshair: shown or not, the shot info under it, aiming at the exact point under it
	// (YES) or at the tile, as the original game does (NO), and the units' hitboxes.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCrosshair", &fpsCrosshair, true, "STR_FPS_CROSSHAIR", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCrosshairInfo", &fpsCrosshairInfo, true, "STR_FPS_CROSSHAIR_INFO", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCrosshairCosts", &fpsCrosshairCosts, true, "STR_FPS_CROSSHAIR_COSTS", category));
	// The shot's damage range under the hit chance, as the map shows it with Alt (a player, GitHub
	// issue #50; the owner: a setting, off).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCrosshairDamage", &fpsCrosshairDamage, false, "STR_FPS_CROSSHAIR_DAMAGE", category));
	// A rangefinder (a player, GitHub issue #139: "option to display tile distance from unit to
	// target"; the owner: "3 options: no, digital, analogue"): 0 off; 1 digital, left of the
	// crosshair the tiles to the point under it, as the game counts a shot's range; 2 analogue, a
	// scale in the manner of the PSO-1 scope's: stand a unit on its line, and where the head meets
	// the curve reads the tiles. The key below shows it while held, whatever the setting.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsRangefinder", &fpsRangefinder, 0, "STR_FPS_RANGEFINDER", category));
	// The soldier cards show each soldier's little figure from the craft screen, when the mod draws
	// one for the armor (a player, GitHub issue #53; the owner: the cards only, a setting, on).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCraftIcons", &fpsCraftIcons, true, "STR_FPS_CRAFT_ICONS", category));
	// A line under the crosshair as wide as a shot strays to either side: with the game's own
	// targeting, as far as a successful accuracy roll sends it at that range; in FPS style, the spread.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAccuracyLine", &fpsAccuracyLine, false, "STR_FPS_ACCURACY_LINE", category));
	// A ring round where an explosive aimed now goes off, as far as its blast reaches in the open, in the damage's colour, in 3D
	// and 3DIso (a player, GitHub issue #293, NuCom's ring; the owner: a ring at the reach, on).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFriendlyFireWarning", &fpsFriendlyFireWarning, true, "STR_FPS_FRIENDLY_WARNING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsBlastRadius", &fpsBlastRadius, true, "STR_FPS_BLAST_RADIUS", category));
	// ... as a bubble of the reach instead, its rim and where it meets what is there bright (a player, GitHub issue #291, a
	// game's shield bubbles; the owner: a choice, Off, Ring or Bubble): the row "Blast radius" sets it (see foldedChoice).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsBlastBubble", &fpsBlastBubble, false, "STR_FPS_BLAST_BUBBLE", category));
	// A shot or throw the game refuses: what is in the way pulses in the first-person view as OXCE's map flashes it (a player,
	// GitHub issue #300: "Terrain will flash rapidly to clue you in ... Its basically an indicator of WHY you cannot make a
	// shot"; the owner: a setting, off). The map and 3DIso flash it whatever this says, as OXCE does.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsObstacleFlash", &fpsObstacleFlash, false, "STR_FPS_OBSTACLE_FLASH", category));
	// The name of the unit under the crosshair (or the free cursor), as the game names it.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsUnitNames", &fpsUnitNames, true, "STR_FPS_UNIT_NAMES", category));
	// Stat bars use the original scale (0), fit each oversized stat (1), or show percentages (2).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsStatBars", &fpsStatBars, 1, "STR_FPS_STAT_BARS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAimExact", &fpsAimExact, true, "STR_FPS_AIM_EXACT", category));
	// With the game's own targeting, a straight shot at something within two tiles leaves from the
	// eye's place (the owner, on GitHub issue #148: "close range forced centre targeting"); off, from
	// the game's muzzle point as ever.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsCloseEyeShots", &fpsCloseEyeShots, false, "STR_FPS_CLOSE_EYE_SHOTS", category));
	// The path a throw or shot would take, drawn while aiming: off (0), throws and arcing
	// shots (1), every shot too (2); and confirm fire: the first click marks the target and
	// shows its path, a second click on it fires.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsTrajectory", &fpsTrajectory, 2, "STR_FPS_TRAJECTORY", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsConfirmFire", &fpsConfirmFire, false, "STR_FPS_CONFIRM_FIRE", category));
	// An arcing shot the game would refuse (no curve of its own lands on the target tile, as at
	// a wall seen from the side) fires anyway, forced as with Ctrl held (its path drawn yellow).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsForceArcing", &fpsForceArcing, true, "STR_FPS_FORCE_ARCING", category));
	// A straight shot with the game's own targeting that finds no line of fire to the point under
	// the crosshair nor to any part of the target (off-centre too, with OXCE's option) fires anyway,
	// forced along the line to the crosshair, hitting what's in the way (its path drawn yellow).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsForceBlocked", &fpsForceBlocked, false, "STR_FPS_FORCE_BLOCKED", category));
	// A shotgun's pellets fly beside its round in the 3D view, each to where the game's spread
	// sends it, instead of all landing the moment it's fired (the game's own way, kept off).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsPelletsInFlight", &fpsPelletsInFlight, true, "STR_FPS_PELLETS_IN_FLIGHT", category));
	// A shotgun's pellets, and the two rounds of an akimbo volley, each land on their own: none is
	// lost when the lead pellet leaves the map, and in flight each hits as it arrives (a player's
	// report on OXCE's "shotgun void"); off, the game's own way, the lead pellet deciding.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsEachPellet", &fpsEachPellet, true, "STR_FPS_EACH_PELLET", category));
	// In 3D, a chain of terrain explosions set off by a blast settles at once, without its blasts to
	// watch (a player's request, GitHub issue #61: long chains are slow and heavy); off, the game's way.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsInstantChains", &fpsInstantChains, false, "STR_FPS_INSTANT_CHAINS", category));
	// The units' hitboxes, outlined: off (0), fading in and out once a second (1), always (2), or
	// only the unit pointed at (3, the first for new installs: a player's report, GitHub issue #27,
	// new players aimed at a Sectoid's picture and missed its hitbox).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHitboxes", &fpsHitboxes, 2, "STR_FPS_HITBOXES", category));
	// A unit hit where its picture shows (in a line of fire, a card facing the shooter; see
	// FirstPersonSpriteHits.cpp), for everyone's shots, in 3D and on the map, instead of the game's
	// voxel shapes (the owner's, GitHub issue #42). Off: the game's own.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsSpriteHitboxes", &fpsSpriteHitboxes, false, "STR_FPS_SPRITE_HITBOXES", category));
	// A unit killed or knocked out down at once for the battle, its fall playing on its own (at the
	// game's pace, no turn to face the screen), several at once, in 3D and on the map; the soldier
	// looked through falls on their helmet camera card while the view goes on to the next (a
	// player's report, GitHub issue #40). Off: the game's own deaths, one by one.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsQuickDeaths", &fpsQuickDeaths, false, "STR_FPS_QUICK_DEATHS", category));
	// The motion scanner held up in 3D stays up as the soldier moves and through the aliens' turn,
	// a live radar for its one use (a player's report, GitHub issue #101: "potentially neat
	// feature"; the owner: a setting, off by default, in the playstyle). Off: one look from where
	// it was used, as the game's own scanner (see FirstPersonMode::updateScanner).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsLiveScanner", &fpsLiveScanner, false, "STR_FPS_LIVE_SCANNER", category));
	// The hitboxes' outlines and the path of a throw glowing (spilling bloom round them), or plain lines.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsGlowingOutlines", &fpsGlowingOutlines, false, "STR_FPS_GLOWING_OUTLINES", category));
	// Icons over the downed (unconscious) units in sight, for burning, bleeding, shock and
	// stunned: off (0), over the body under the crosshair (1), over every body in sight (2).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHudIcons", &fpsHudIcons, 0, "STR_FPS_HUD_ICONS", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDownedIcons", &fpsDownedIcons, 2, "STR_FPS_DOWNED_ICONS", category));
	// With the key that shows which way the units face held: an arrow on each unit as well as the ring round its feet
	// (a player, GitHub issue #245: the ring "under foot is unreliable to see, depending on height and distance").
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFacingIcons", &fpsFacingIcons, true, "STR_FPS_FACING_ICONS", category));
	// The colours of the markers over the enemies (a player, GitHub issue #117: "markers should be red if visible, green
	// if unseen, and perhaps yellow if viable line of fire, but otherwise unseen"; the owner: a setting): all red (0, as
	// before), as the map's buttons for them (1: red if the soldier sees it, green if only the squad does), or that and
	// yellow for those of the green ones he has a clear line to (2, the default: Clear shot). None over our own: they
	// have the next setting.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsEnemyMarkers", &fpsEnemyMarkers, 2, "STR_FPS_ENEMY_MARKERS", category));
	// Markers over our own that the map flags after the enemies (a player on GitHub issue #117: "wounded having their own
	// markers as blue, as iso, isn't a TERRIBLE idea"; the owner: a setting): off (0), or on (1, the default), each in its
	// button's colour and with its number, blue for the wounded, purple for those about to pass out.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsWoundedMarkers", &fpsWoundedMarkers, 1, "STR_FPS_WOUNDED_MARKERS", category));
	// A hit's damage rising over the unit hit and fading (the owner's): the health it took after its
	// armour in red, the armour it took off in blue, the stun in purple, a grey 0 when it did none of
	// these; every hit on a unit the squad sees, whoever struck, in 3D (in the world, behind walls
	// hidden) and on the map (see FirstPersonDamageNumbers.cpp). Off: none.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDamageNumbers", &fpsDamageNumbers, false, "STR_FPS_DAMAGE_NUMBERS", category));
	// And a killing blow's health past what the unit had, in orange after the red (a player, GitHub issue #262; the owner: "as
	// an expanded setting of damage numbers"): the row "Damage numbers" sets it, Off / On / Overkill (see foldedChoice).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDamageOverkill", &fpsDamageOverkill, false, "STR_FPS_DAMAGE_OVERKILL", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsHitLogDetail", &fpsHitLogDetail, false, "STR_FPS_HIT_LOG_DETAIL", category)); // (the owner: whom, how much, who fell)
	// Kill feed by tapahob (#314). Fresh profiles start on Extended+.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsKillFeed", &fpsKillFeed, true, "STR_FPS_KILL_FEED", category));
	// Staying in the 3D view during the alien turn, starting battles in it, and the debug cheat
	// "doom mode" (endless time units and energy), with its two extras, each doom mode plus
	// more: IDKFA (endless ammo) and IDDQD (invincible soldiers); in doom mode grenades go off in
	// real time (one click, a few seconds' fuse: the owner, "realtime grenade setting should be
	// always on with doom mode", where it was a setting of its own).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAlienTurn3D", &fpsAlienTurn3D, true, "STR_FPS_ALIEN_TURN_3D", category));
	// ...and in it, the view cuts to the soldier who sees the alien acting, or who fires back;
	// a soldier shot at, hit or taken over pops up their small camera.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAlienTurnCameras", &fpsAlienTurnCameras, true, "STR_FPS_ALIEN_TURN_CAMERAS", category));
	// ...and in the enemy's turn the view looks the way the soldier faces, at most the head's turn to either side.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsAlienTurnFacing", &fpsAlienTurnFacing, false, "STR_FPS_ALIEN_TURN_FACING", category));
	// ...and with them, a soldier of ours going down out of view pops up their camera (static).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsFallenSoldierCamera", &fpsFallenSoldierCamera, true, "STR_FPS_FALLEN_SOLDIER_CAMERA", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsStartInFirstPerson", &fpsStartInFirstPerson, false, "STR_FPS_START_IN_FIRST_PERSON", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomMode", &fpsDoomMode, false, "STR_FPS_DOOM_MODE", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomIdkfa", &fpsDoomIdkfa, false, "STR_FPS_DOOM_IDKFA", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomIddqd", &fpsDoomIddqd, false, "STR_FPS_DOOM_IDDQD", category));
	// Doom mode plus noclip (a player's request, GitHub issue #45): in 3D the soldier walks and
	// floats through walls, objects, doors and floors, and X-COM's units don't fall.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomIdclip", &fpsDoomIdclip, false, "STR_FPS_DOOM_IDCLIP", category));
	// VR mode (the Meta Quest 3 port; the owner: "These settings should be all under VR mode on/off!"): off (0, the
	// desktop's default: nothing changes anywhere), on (1: the VR rules, see FirstPersonModeVr.cpp: the head looks
	// anywhere, the soldier following past 45 degrees at the game's turning cost, tile moves as quick steps, free
	// walking slower, nothing moving the view but the head; the Quest build switches it on, its OpenXR shell drawing
	// the eyes), or on with the desktop's VR preview (2: both eyes side by side, the HUD over them at its depth, the
	// mouse as the head). Last in the list, so no row of the tab before it moves.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrMode", &fpsVrMode, 0, "STR_FPS_VR_MODE", category));
	// ...and each eye's picture: 360x390 (0), 460x500 (1) or 710x770 (2) pixels (the study's sizes for the Quest 3's
	// CPU: about 2.8, 3.6 and 5.6 pixels a degree). The Quest build starts at 460x500 (the owner's choice, build 115).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrEyeSize", &fpsVrEyeSize, QuestBuild ? 1 : 0, "STR_FPS_VR_EYE_SIZE", category));
#ifdef __ANDROID__
	// The Meta Quest build's defaults a profile has had (the build's version code; 0: none yet), unlisted: see
	// optionsLoaded.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsQuestDefaults", &fpsQuestDefaults, 0, "", "STR_FIRST_PERSON_SAVED"));
#endif
	// ...and the weapon in hand in VR (the owner: "should be a setting VR weapon on/off !!!"): YES, drawn in each eye as a
	// 3D object at its true depth, where the desktop's "Weapon in hand" puts it; NO, no weapon in VR at all (neither in
	// the eyes nor on the HUD). The desktop's own setting still rules the flat view.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrWeapon", &fpsVrWeapon, true, "STR_FPS_VR_WEAPON", category));
	// ...how the right stick turns the soldier (the owner: only the stick turns him, not the head nor the controller):
	// 0 Smooth (the default; VrSmoothTurnRate at full tilt), 1 Snap (45 degree steps); either way the world turns round
	// the player...
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrTurning", &fpsVrTurning, 0, "STR_FPS_VR_TURNING", category));
	// ...and the laser from the weapon's muzzle to where it points (YES), the crosshair at that point either way.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrLaser", &fpsVrLaser, true, "STR_FPS_VR_LASER", category));
	// ...and the eyes' pictures smoothed by the headset's graphics chip (the owner: "the blocky look is hard on the eyes"):
	// YES, each eye's picture drawn three times bigger with an edge-smoothing filter (FirstPersonXrSmoothing.cpp); NO,
	// the pixels as they are. Last in the VR section, so no row above it moves.
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrSmoothing", &fpsVrSmoothing, true, "STR_FPS_VR_SMOOTHING", category));
	options.push_back(OptionInfo(OPTION_OTHER, "fpsVrFoveation", &fpsVrFoveation, 0, "STR_FPS_VR_FOVEATION", category));
	// Doom mode's real-time grenades: armed as they're thrown, burning from leaving the hand (YES), or primed with a click and
	// burning in the hand (NO, "cooking");
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomPrimeOnThrow", &fpsDoomPrimeOnThrow, true, "STR_FPS_DOOM_PRIME_ON_THROW", category));
	// ...thrown freely at whatever the crosshair points at, bursting in the air when the fuse runs out in flight;
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomFreeGrenades", &fpsDoomFreeGrenades, false, "STR_FPS_DOOM_FREE_GRENADES", category));
	// ...and their fuse, in seconds (1 to 5; with prime on throw, FUSE in battle steps it too).
	options.push_back(OptionInfo(OPTION_OTHER, "fpsDoomGrenadeFuse", &fpsDoomGrenadeFuse, 3, "STR_FPS_DOOM_GRENADE_FUSE", category));

	// The add-on's own keys, in the order the Controls list shows them, with their default keys.
	// Switching views, freeing the cursor from mouse look, and showing the classic HUD.
	options.push_back(keyOption(OPTION_OTHER, "keyBattleFirstPerson", &keyBattleFirstPerson, SDLK_F8, "STR_FPS_KEY_TOGGLE_VIEW", category));
	// (A second key for it, under the left hand: GitHub issue #167. The auto shot, which had V, has no key of its own
	// by default now: the wheel and the next fire mode key reach it. On a profile from before too: see settleOptions.)
	options.push_back(keyOption(OPTION_OTHER, "keyBattleFirstPerson2", &keyBattleFirstPerson2, SDLK_v, "STR_FPS_KEY_TOGGLE_VIEW_2", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsMouseMode", &keyFpsMouseMode, SDLK_c, "STR_FPS_KEY_MOUSE_MODE", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsClassicHud", &keyFpsClassicHud, SDLK_h, "STR_FPS_KEY_CLASSIC_HUD", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsHideHud", &keyFpsHideHud, SDLK_RIGHTBRACKET, "STR_FPS_KEY_HIDE_HUD", category)); // (P before GitHub issue #299)
	// Walking and strafing (W, A, S, D).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsForward", &keyFpsForward, SDLK_w, "STR_FPS_KEY_FORWARD", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsBack", &keyFpsBack, SDLK_s, "STR_FPS_KEY_BACK", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsStrafeLeft", &keyFpsStrafeLeft, SDLK_a, "STR_FPS_KEY_STRAFE_LEFT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsStrafeRight", &keyFpsStrafeRight, SDLK_d, "STR_FPS_KEY_STRAFE_RIGHT", category));
	// Turning and looking up and down with the keys (the arrows): the 3D view's own, not the map's
	// scroll keys it used before (a player, GitHub issue #81: with the map scrolled on W, A, S, D,
	// those keys walked and turned at once).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLookLeft", &keyFpsLookLeft, SDLK_LEFT, "STR_FPS_KEY_TURN_LEFT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLookRight", &keyFpsLookRight, SDLK_RIGHT, "STR_FPS_KEY_TURN_RIGHT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLookUp", &keyFpsLookUp, SDLK_UP, "STR_FPS_KEY_LOOK_UP", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLookDown", &keyFpsLookDown, SDLK_DOWN, "STR_FPS_KEY_LOOK_DOWN", category));
	// Two ways of walking, each on and off with its key: sprinting (the game's run; Caps Lock,
	// Doom's own "always run" key; it walks on past enemies coming into sight too) and en passant
	// (walking on past them, as Shift does on the map; the key left of 1, as Shift is the lean key).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsSprint", &keyFpsSprint, SDLK_CAPSLOCK, "STR_FPS_KEY_SPRINT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsEnPassant", &keyFpsEnPassant, SDLK_p, "STR_FPS_KEY_EN_PASSANT", category)); // (~ before GitHub issue #299)
	// Fire modes (the next one, or snap, aimed and auto directly) and switching hands. The next
	// fire mode is J (the game's "reserve TUs for kneel", which keeps it on the map), as F is the
	// flashlight. (1.0 saved it as keyFpsNextMode, on F: the new name leaves F behind, and a key
	// the player had picked instead carries over, see settleOptions.)
	options.push_back(keyOption(OPTION_OTHER, "keyFpsNextFireMode", &keyFpsNextFireMode, SDLK_j, "STR_FPS_KEY_NEXT_MODE", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsNextMode", &keyFpsNextMode, SDLK_f, "STR_FPS_KEY_NEXT_MODE", "STR_FIRST_PERSON_SAVED"));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsModeSnap", &keyFpsModeSnap, SDLK_z, "STR_FPS_KEY_MODE_SNAP", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsModeAimed", &keyFpsModeAimed, SDLK_x, "STR_FPS_KEY_MODE_AIMED", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsModeAuto", &keyFpsModeAuto, SDLK_UNKNOWN, "STR_FPS_KEY_MODE_AUTO", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsSwitchHand", &keyFpsSwitchHand, SDLK_g, "STR_FPS_KEY_SWITCH_HAND", category));
	// Akimbo on and off in battle (Y: one of the letters the battlescape leaves free).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsAkimbo", &keyFpsAkimbo, SDLK_y, "STR_FPS_KEY_AKIMBO", category));
	// Akimbo's style, both at once or in turn (setting "Akimbo in turn"): unbound unless the player binds one.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsAkimboStyle", &keyFpsAkimboStyle, SDLK_UNKNOWN, "STR_FPS_KEY_AKIMBO_STYLE", category));
	// Turning 45 degrees at a time, without stepping (comma and period: "<" and ">").
	options.push_back(keyOption(OPTION_OTHER, "keyFpsTurnLeft", &keyFpsTurnLeft, SDLK_UNKNOWN, "STR_FPS_KEY_SNAP_LEFT", category)); // (the comma and the period before GitHub issue #299)
	options.push_back(keyOption(OPTION_OTHER, "keyFpsTurnRight", &keyFpsTurnRight, SDLK_UNKNOWN, "STR_FPS_KEY_SNAP_RIGHT", category));
	// Leaning out (setting "Lean"): the lean key held with a strafe key (Left Shift and A or D),
	// so Q and E stay the game's hand keys; and a key of its own for each side, held, unbound
	// unless the player binds one. (0.9's own lean keys, Q and E, were saved as keyFpsLeanLeft
	// and keyFpsLeanRight: the new names leave those behind, so Q and E are the hands again.)
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLeanHold", &keyFpsLeanHold, SDLK_LSHIFT, "STR_FPS_KEY_LEAN_HOLD", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLeanLeftOwn", &keyFpsLeanLeftOwn, SDLK_UNKNOWN, "STR_FPS_KEY_LEAN_LEFT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsLeanRightOwn", &keyFpsLeanRightOwn, SDLK_UNKNOWN, "STR_FPS_KEY_LEAN_RIGHT", category));
	// Opening doors (O, as E is the game's "use right hand"), flares, flight, jumping, night
	// vision, going up and down a level, and doom mode.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsOpenDoor", &keyFpsOpenDoor, SDLK_o, "STR_FPS_KEY_OPEN_DOOR", category));
	// Grabbing the item underfoot into a free hand, in 3D and on the map (GitHub issue #54): no key until
	// the player gives it one (every letter is the game's or ours).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsGrabItem", &keyFpsGrabItem, SDLK_UNKNOWN, "STR_FPS_KEY_GRAB_ITEM", category));
	// A move on the map by the safe way, the key held as it's clicked: no key until the player gives it one (a player, GitHub
	// issue #312; the owner: "not bound to any key - player decides!").
	options.push_back(keyOption(OPTION_OTHER, "keyFpsSafePath", &keyFpsSafePath, SDLK_UNKNOWN, "STR_FPS_KEY_SAFE_PATH", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsFlare", &keyFpsFlare, SDLK_t, "STR_FPS_KEY_FLARE", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsFlight", &keyFpsFlight, SDLK_b, "STR_FPS_KEY_FLIGHT", category));
	// 3DIso (research): the map drawn by the 3D renderer, its art, its effects, and its camera.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoToggle", &keyFpsIsoToggle, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_TOGGLE", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoArt", &keyFpsIsoArt, SDLK_F11, "STR_FPS_KEY_ISO_ART", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoEffects", &keyFpsIsoEffects, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_EFFECTS", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoZoomIn", &keyFpsIsoZoomIn, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_ZOOM_IN", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoZoomOut", &keyFpsIsoZoomOut, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_ZOOM_OUT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoTurnLeft", &keyFpsIsoTurnLeft, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_TURN_LEFT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoTurnRight", &keyFpsIsoTurnRight, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_TURN_RIGHT", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoTiltFlatter", &keyFpsIsoTiltFlatter, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_TILT_FLATTER", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoTiltSteeper", &keyFpsIsoTiltSteeper, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_TILT_STEEPER", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoReset", &keyFpsIsoReset, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_RESET", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoReach", &keyFpsIsoReach, IsoReachDefault, "STR_FPS_KEY_ISO_REACH", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsIsoFree", &keyFpsIsoFree, SDLK_UNKNOWN, "STR_FPS_KEY_ISO_FREE", category));
	// A tank's turret switch (a player's report: turning the view turned the whole tank, at its full
	// cost; the TURRET button on the top bar too): no key until the player gives it one.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsTurret", &keyFpsTurret, SDLK_UNKNOWN, "STR_FPS_KEY_TURRET", category));
	// The flashlight on and off (F, as in the first-person shooters).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsFlashlight", &keyFpsFlashlight, SDLK_f, "STR_FPS_KEY_FLASHLIGHT", category));
	// Space is the map's night vision hold key; in 3D it jumps, and night vision has its own key (N).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsJump", &keyFpsJump, SDLK_SPACE, "STR_FPS_KEY_JUMP", category));
	// The emergency climb (the owner: "a bindable key ... 50 TUs ... sometimes units can get stuck in level depressions
	// with no way out"): out of a pit, up a ledge, over a fence (see FirstPersonMode::emergencyClimb). No key at first.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsEmergencyClimb", &keyFpsEmergencyClimb, SDLK_COMMA, "STR_FPS_KEY_EMERGENCY_CLIMB", category)); // (none before GitHub issue #299)
	options.push_back(keyOption(OPTION_OTHER, "keyFpsNightVision", &keyFpsNightVision, SDLK_n, "STR_FPS_KEY_NIGHT_VISION", category));
	// Zoom, held: no key until the player gives it one; the right button zooms in mouse look. (U had it until GitHub
	// issue #301: U is the game's UFOpedia key on the map, and in 3D too now. On a profile from before: see settleOptions.)
	options.push_back(keyOption(OPTION_OTHER, "keyFpsZoom", &keyFpsZoom, SDLK_UNKNOWN, "STR_FPS_KEY_ZOOM", category));
	// The rangefinder on demand, held (setting "Rangefinder"; GitHub issue #139): no key until the
	// player gives it one (every letter is taken by the game or the add-on).
	options.push_back(keyOption(OPTION_OTHER, "keyFpsRange", &keyFpsRange, SDLK_UNKNOWN, "STR_FPS_KEY_RANGE", category));
	// Which way the units in sight face, held (Left Alt, as the map's own Alt shows its unit
	// indicators): a ring with an arrow on the floor round each, over everything.
	options.push_back(keyOption(OPTION_OTHER, "keyFpsShowFacing", &keyFpsShowFacing, SDLK_LALT, "STR_FPS_KEY_SHOW_FACING", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsUp", &keyFpsUp, SDLK_PAGEUP, "STR_FPS_KEY_UP", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsDown", &keyFpsDown, SDLK_PAGEDOWN, "STR_FPS_KEY_DOWN", category));
	options.push_back(keyOption(OPTION_OTHER, "keyFpsDoomMode", &keyFpsDoomMode, SDLK_INSERT, "STR_FPS_KEY_DOOM_MODE", category));
}

void mapIconColors(const SDL_Color *palette, Uint8 *colors)
{
	const int rgb[][3] = { {240,110,20}, {255,225,80}, {215,25,25}, {250,240,120}, {170,205,255}, {0,0,0}, {255,220,30}, {90,60,0} };
	for (size_t i = 0; i < sizeof(rgb) / sizeof(*rgb); ++i)
		colors[i] = nearestColor(palette, rgb[i][0], rgb[i][1], rgb[i][2]);
}

/**
 * Asks whether the options screen should offer the 3D VIEW tab: only when an active mod
 * switches the add-on on.
 * @param mod The game's loaded mods.
 * @return True to show the tab.
 */
bool hasOptionsTab(const Mod *mod)
{
	return mod->getFirstPerson().isEnabled();
}

/**
 * Asks whether a mod the game finds for the first time (one the player's mod list doesn't have
 * yet) starts switched on. Our own mod does, so a game built and laid out by hand plays in 3D
 * straight away, as a release (whose starting options list it on) does. The game asks only for
 * mods new to the list, so a player who switches it off keeps it off.
 * @param modId The new mod's id.
 * @return True to switch it on.
 */
bool activeWhenNew(const std::string &modId)
{
	return modId == "OpenXcom3D";
}

/**
 * Creates the 3D VIEW options tab, when its tab button is pressed.
 * @param origin The part of the game the options were opened from (main menu, geoscape or
 *  battlescape).
 * @return The new tab's screen.
 */
State *createOptionsTab(OptionsOrigin origin)
{
	return new OptionsFirstPersonState(origin);
}

/**
 * Called by the game as an FPS-style shot fires each round: replaces the round's target with
 * where the first-person view aims it now (along the crosshair, with the spread, and the
 * recoil climbing round by round). Nothing changes while the 3D view isn't showing.
 * @param state The battlescape screen, whose first-person mode aims the shot.
 * @param action The shot.
 * @param target The point the round flies to, in voxels; changed in place.
 */
void freeAimTarget(BattlescapeState *state, const BattleAction &action, Position &target)
{
	FirstPersonMode::freeAim(state, action, target);
}

/**
 * Called by the game as it works out where a shot leaves from (TileEngine::getOriginVoxel): an
 * FPS-style straight shot leaves from where the first-person view's eye is across the soldier's
 * tile, at the game's gun height (see FirstPersonMode::freeAimFrom). Nothing changes for any
 * other shot, or while the 3D view isn't showing.
 * @param state The battlescape screen.
 * @param action The shot.
 * @param origin The game's origin, in voxels; changed in place.
 */
void freeAimOrigin(BattlescapeState *state, const BattleAction &action, Position &origin)
{
	FirstPersonMode::freeAimFrom(state, action, origin);
}

/**
 * Called by the game as it works out where a shot leaves from (TileEngine::getOriginVoxel), after
 * it picked its own point: an arcing shot's or a throw's slides round the footprint instead (see
 * FirstPersonMode::slidingOrigin). Nothing changes for any other shot, with the setting off, or
 * while the 3D view isn't showing.
 * @param state The battlescape screen.
 * @param action The shot.
 * @param from The tile it leaves from (a large unit's: its first).
 * @param shiftX The game's eight points across a tile, by direction: along x, in voxels.
 * @param shiftY The same along y.
 * @param origin The game's origin, in voxels; changed in place.
 */
void slidingOrigin(BattlescapeState *state, const BattleAction &action, const Position &from, const int shiftX[8], const int shiftY[8], Position &origin)
{
	FirstPersonMode::slidingOrigin(state, action, from, shiftX, shiftY, origin);
}

/**
 * Called by the game when a close-quarters check knocks a shot aside: the 3D view looks where
 * the shot now goes (see FirstPersonMode::followDeflectedShot).
 * @param state The battlescape screen.
 * @param shooter The unit whose shot was knocked aside.
 * @param target The tile it now goes at.
 */
void closeQuartersDeflected(BattlescapeState *state, const BattleUnit *shooter, const Position &target)
{
	FirstPersonMode::deflected(state, shooter, target);
}

/**
 * Called by the game as a bullet hits: should the next round follow without the usual wait?
 * It should for the player's FPS-style shots (faithful targeting off) while the 3D view shows,
 * so a burst plays quickly.
 * @param state The battlescape screen.
 * @param attacker The unit that fired.
 * @return True if the hits should play quicker.
 */
bool fastShots(BattlescapeState *state, const BattleUnit *attacker)
{
	return FirstPersonMode::fastShots(state, attacker);
}

/**
 * Called by the game as it fires a shotgun's round: do its pellets fly beside it (setting
 * "Shotgun pellets in flight", while the 3D view shows), rather than all landing at once?
 * @param state The battlescape screen.
 * @return True if the pellets should fly.
 */
bool pelletsInFlight(BattlescapeState *state)
{
	return FirstPersonMode::pelletsInFlight(state);
}

/**
 * Called by the game as a blast sets off a terrain explosion: does it settle at once, with the
 * rest of the chain (setting "Instant chain explosions", while the 3D view shows)?
 * @param state The battlescape screen.
 * @return True if the chain's links settle at once.
 */
bool instantChains(BattlescapeState *state)
{
	return FirstPersonMode::instantChains(state);
}

/**
 * Called by the game before it gives the battle its time slice: does it wait while a chain of
 * explosions settled at once ripples through in 3D (setting "Instant chain explosions"), so that
 * its dead fall after it?
 * @param state The battlescape screen.
 * @return True while the battle waits.
 */
bool chainRippleHolds(BattlescapeState *state)
{
	return FirstPersonMode::chainRippleHolds(state);
}

/**
 * Called by the game as it fires a shotgun's round or an akimbo volley: does each pellet (and each
 * gun's round) land on its own (setting "Each pellet on its own"), rather than as the lead pellet
 * lands, the rest lost with it when it leaves the map?
 * @param state The battlescape screen.
 * @return True if each lands on its own.
 */
bool eachPellet(BattlescapeState *state)
{
	return FirstPersonMode::eachPellet(state);
}

/**
 * Called by the game as it fills the map's stat bars (the 3D view's are filled the same way): the scale to draw one at (see
 * FirstPersonMode::statBarScale).
 * @param state The battlescape screen.
 * @param maximum The unit's maximum of it.
 * @param barWidth The bar's width, in pixels.
 * @return Pixels per point.
 */
double statBarScale(BattlescapeState *state, int maximum, int barWidth)
{
	return FirstPersonMode::statBarScale(state, maximum, barWidth);
}

/**
 * Called by the game as a hand's weapon is clicked with Ctrl and Shift held: akimbo on the map
 * (see FirstPersonMode::toggleMapAkimbo).
 * @param state The battlescape screen.
 * @param unit The selected soldier.
 * @return True if it took the click (the game then does nothing else with it).
 */
bool toggleMapAkimbo(BattlescapeState *state, BattleUnit *unit)
{
	return FirstPersonMode::toggleMapAkimbo(state, unit);
}

/**
 * Called by the game's action menu as a motion scanner is used, its time units spent (ActionMenuState): in the 3D view
 * and over 3DIso it is held up there (see FirstPersonMode::scannerFromMenu), whichever way the menu was opened (the classic
 * HUD's hand, the game's use-hand key, a controller's pad), as a click with it in the view does.
 * @param state The battlescape screen.
 * @param unit The soldier using it.
 * @param item The scanner.
 * @return True if the 3D view took it (the game shows no scanner screen).
 */
bool scannerIn3D(BattlescapeState *state, BattleUnit *unit, BattleItem *item)
{
	return FirstPersonMode::scannerFromMenu(state, unit, item);
}

/**
 * Called by the game as a reaction shot is launched (TileEngine::tryReaction): with the soldier's
 * akimbo marked (on the map, or by the akimbo key in 3D), the other hand's gun fires along (see
 * FirstPersonMode::reactionAkimbo).
 * @param state The battlescape screen.
 * @param action The reaction shot.
 */
void reactionAkimbo(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode::reactionAkimbo(state, action);
}

/**
 * Called by the game after reaction fire came at a unit (TileEngine::checkReactionFire, when a
 * reactor shot at it or struck it): in 3D, the soldier's walk stops (see
 * FirstPersonMode::firedAt), as the game stops a walk on the map.
 * @param state The battlescape screen.
 * @param unit The unit fired at.
 */
void reactionFiredAt(BattlescapeState *state, const BattleUnit *unit)
{
	FirstPersonMode::firedAt(state, unit);
}

/**
 * Called by the game after a round or a blow struck a unit (TileEngine::hit): one that did no
 * harm to an enemy in sight marks the 3D view's crosshair (see FirstPersonMode::unitStruck).
 * @param state The battlescape screen.
 * @param unit The unit struck.
 * @param healthBefore Its health before the strike.
 * @param stunBefore Its stun before the strike.
 */
void unitStruck(BattlescapeState *state, const BattleUnit *unit, int healthBefore, int stunBefore)
{
	FirstPersonMode::unitStruck(state, unit, healthBefore, stunBefore);
}

/**
 * Called by the game as a shot, a blow or a blast has hurt a unit (TileEngine::hitUnit): setting
 * "Damage numbers" (see FirstPersonMode::unitDamaged).
 * @param state The battlescape screen (null while the battle is being made).
 * @param unit The unit hurt.
 * @param healthLost The health it lost.
 * @param armorLost The armour points it lost (the side struck).
 * @param stunTaken The stun it took.
 * @param shieldLost The points its energy shield lost (see shieldPoints).
 * @param healthDealt The health the hit took before the game's floor (see noteHealthDamage).
 * @param type The hit's damage type.
 */
void unitDamaged(BattlescapeState *state, const BattleUnit *unit, int healthLost, int armorLost, int stunTaken, int shieldLost, int healthDealt, const RuleDamageType *type)
{
	FirstPersonMode::unitDamaged(state, unit, healthLost, armorLost, stunTaken, shieldLost, healthDealt, type);
}

/**
 * A hit took armour off a unit: a chip or two of it flies from where it was struck (see FirstPersonApi.h,
 * FirstPersonMode::armourChipped).
 */
void armourChipped(BattlescapeState *state, const BattleUnit *unit, int damage, const Position &relative, const RuleDamageType *type)
{
	FirstPersonMode::armourChipped(state, unit, damage, relative, type);
}

/**
 * A shot fired from the map at 3DIso's picture: at the point under the cursor (see FirstPersonApi.h, FirstPersonMode::isoExactAim).
 */
void isoExactAim(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode::isoExactAim(state, action);
}

/**
 * Whether the player holds the "Safe path" key with OpenXcom3D's mod on (see Pathfinding::setSafePath): none bound, never.
 */
bool safePathHeld(const SavedBattleGame *save)
{
	return save && save->getMod() && save->getMod()->getFirstPerson().isEnabled() && Options::keyFpsSafePath != SDLK_UNKNOWN
		&& isKeyHeld(Options::keyFpsSafePath);
}

namespace
{
// A shotgun's pellets arrive through several engine callbacks. Keep their totals
// until the round ends, including pellets that land after a lethal one. Other
// attacks use a local total so successive explosions and melee hits never add up.
struct ShotHits
{
	int unit, striker, ammo, healthBefore;
	int healthDamage = 0, armourCut = 0;
	bool done = false;
	Position impact{};
	const RuleItem *round = nullptr; // mod-owned rule, never the temporary damage type
};
std::vector<ShotHits> ShotHitsKept;
constexpr int HeavyHitDamage = 70;

ShotHits *shotHitsOf(const BattleUnit *unit, const BattleActionAttack &attack, int healthBefore, bool fresh)
{
	const int striker = attack.attacker ? attack.attacker->getId() : -1;
	const int ammo = attack.damage_item ? attack.damage_item->getId() : -1;
	for (ShotHits &hits : ShotHitsKept)
	{
		if (hits.unit == unit->getId() && hits.striker == striker && hits.ammo == ammo) return &hits;
	}
	if (!fresh) return nullptr;
	ShotHitsKept.push_back({ unit->getId(), striker, ammo, healthBefore });
	return &ShotHitsKept.back();
}

// Cosmetic only. Use health damage after armour, before the game's zero floor.
// Retain the old relative threshold for small units killed by a lighter round.
bool sprayEligible(const SavedBattleGame *save, const RuleDamageType *type)
{
	return Options::fpsObliterationGore && save->getMod()->getFirstPerson().isEnabled()
		&& type->ResistType != DT_IN && type->ResistType != DT_STUN && type->ResistType != DT_SMOKE && type->ResistType != DT_NONE;
}

void sprayIfNeeded(SavedBattleGame *save, BattleUnit *unit, const Position &relative, const RuleDamageType *type, const BattleActionAttack &attack, ShotHits &hits)
{
	if (hits.done || !sprayEligible(save, type)) return;
	const bool lethal = unit->getHealth() <= 0;
	const bool farPast = lethal && hits.healthDamage - hits.healthBefore >= std::max(1, (int)unit->getBaseStats()->health);
	if (!farPast && hits.healthDamage < HeavyHitDamage) return;
	if (!lethal && hits.round)
	{
		// #337. The last pellet can still kill. Resolve survivors at shotFinished.
		hits.impact = relative;
		return;
	}
	hits.done = true;
	FirstPersonMode::unitObliteratedSoftly(save->getBattleState(), unit, relative, type, attack.attacker, attack.weapon_item, attack.type == BA_HIT);
}

/// Setting "Gore": store a charred body once, including kills that also start a fire.
void markCharred(SavedBattleGame *save, const BattleUnit *unit)
{
	if (!save || !unit || !save->getMod()->getFirstPerson().isEnabled()) return;
	std::vector<int> &charred = save->getCharred();
	if (std::find(charred.begin(), charred.end(), unit->getId()) == charred.end()) charred.push_back(unit->getId());
}
}

/**
 * Settings "Obliteration" and "Gore": a hit hurt a unit (TileEngine::hitUnit, after the damage; see FirstPersonApi.h), noted
 * with the shot's other hits on it. One that took its health to nothing: past the game's overkill (BattleUnit::getOverKillDamage
 * above 0, its rule for a unit that leaves no corpse) shows the full effect even for a weak hit.
 * Hits held back by overkillHeldBack can show the softer impact and keep their body.
 * @param save The battle.
 * @param unit The unit hit.
 * @param relative Where the hit met it, from its middle (see TileEngine::hitUnit).
 * @param type The damage type the hit went by (see overkillDamageType).
 * @param damage The hit's damage, as the game rolled it.
 * @param healthBefore The unit's health before the hit.
 * @param attack The attack: who struck, with what, and whether a blow (BA_HIT).
 */
void unitHitLanded(SavedBattleGame *save, BattleUnit *unit, const Position &relative, const RuleDamageType *type, int damage, int healthBefore, const BattleActionAttack &attack)
{
	if (!save || !unit || !type)
	{
		return;
	}
	// Use the confirmed impact, including absorbed hits. Bleeding, fire ticks
	// and blast damage have no reliable incoming shot bearing.
	if ((Options::fpsIncomingFire || (Options::fpsMinimapAlerts && Options::fpsMinimap)) && type->isDirect() &&
		(attack.type == BA_SNAPSHOT || attack.type == BA_AIMEDSHOT || attack.type == BA_AUTOSHOT || attack.type == BA_LAUNCH))
		FirstPersonMode::incomingHit(save->getBattleState(), unit, attack.attacker, unit->getHealth() < healthBefore);
	const bool pellets = attack.damage_item && type->isDirect() && attack.type != BA_HIT
		&& attack.damage_item->getRules()->getShotgunPellets() > 0;
	ShotHits single{ unit->getId(), -1, -1, healthBefore };
	ShotHits &hits = pellets ? *shotHitsOf(unit, attack, healthBefore, true) : single;
	if (pellets) hits.round = attack.damage_item->getRules();
	const int healthDamage = std::max(0, lastHealthDamage());
	hits.healthDamage += healthDamage;
	if (healthDamage > 0) hits.armourCut = std::max(0, damage - healthDamage);
	if (unit->getHealth() > 0)
	{
		if (healthDamage > 0) sprayIfNeeded(save, unit, relative, type, attack, hits);
		return;
	}
	BattlescapeState *state = save->getBattleState();
	const bool melee = attack.type == BA_HIT;
	const int overkillFrom = (int)(unit->getBaseStats()->health * overKillShare(unit->getArmor()->getOverKill()));
	// #341. Both built-in attacks use DT_ACID. Match the damaging item,
	// never the resistance type or the attacker's species. A separate
	// ammunition rule takes precedence over the weapon firing it.
	const BattleItem *source = attack.damage_item ? attack.damage_item : attack.weapon_item;
	if (Options::fpsObliterationGore && healthBefore > 0 && source)
	{
		const auto &rules = save->getMod()->getFirstPerson();
		const auto *look = rules.isEnabled() ? rules.getItemLook(source->getRules()->getType()) : nullptr;
		// #351. Explicitly listed acid breath and bites can also dissolve.
		// A bash with a ranged item must not inherit its projectile effect.
		// The same Deep One attack is electric in TFTD and corrosive in TWoTS.
		// Let the loaded ammo rule override the stock look, including area hits.
		CorpseEffect effect = look ? look->deathEffect : CorpseEffect::Normal;
		if (rules.isEnabled() && type->ResistType == DT_ACID && scriptedAcid(save->getMod(), source->getRules()))
			effect = CorpseEffect::Acid;
		const bool corrosive = effect == CorpseEffect::Acid && type->ResistType == DT_ACID
			&& (!melee || source->getRules()->getBattleType() == BT_MELEE);
		if (effect != CorpseEffect::Normal && (corrosive || (!melee && type->isDirect())))
		{
			// Stock acid damage stops at zero. Use actual health loss before
			// that clamp to choose the animation only. OXCE still owns the body.
			if (effect == CorpseEffect::Acid && (unit->getOverKillDamage() > 0 || hits.healthDamage - hits.healthBefore > overkillFrom))
				effect = CorpseEffect::Dissolve;
			markCharred(save, unit);
			FirstPersonMode::fatalShotEffect(state, unit, effect);
			hits.done = true;
			return;
		}
	}
	if (unit->getOverKillDamage() > 0)
	{
		hits.done = true;
		// #357. UnitDieBState removes the corpse on this same test. A second
		// raw-damage threshold made small mod units collapse and then vanish.
		FirstPersonMode::unitObliterated(state, unit, relative, type);
		return;
	}
	// (the health it lost before the game's floor at 0, see noteHealthDamage, against where the overkill would have begun: see
	// BattleUnit::getOverKillDamage)
	if (overkillHeldBack(save->getMod(), type, damage) && lastHealthDamage() - healthBefore > overkillFrom)
	{
		hits.done = true;
		FirstPersonMode::unitObliteratedSoftly(state, unit, relative, type, attack.attacker, attack.weapon_item, melee);
		return;
	}
	sprayIfNeeded(save, unit, relative, type, attack, hits);
}

/**
 * Setting "Gore": a round met a unit already dead (TileEngine::hit leaves it be; see FirstPersonApi.h): a pellet of the shot
 * that killed it, still standing, counts toward the shot's spray (see sprayIfNeeded), as much as the shot's last pellet that
 * hurt it lost to its armour taken off.
 * @param save The battle.
 * @param unit The unit (null: none).
 * @param relative Where the hit met it, from its middle.
 * @param damage The hit's damage, as the game rolled it.
 * @param type The hit's damage type.
 * @param attack The attack.
 */
void deadUnitHit(SavedBattleGame *save, BattleUnit *unit, const Position &relative, int damage, const RuleDamageType *type, const BattleActionAttack &attack)
{
	if (!save || !unit || !type || unit->getHealth() > 0 || unit->getStatus() == STATUS_DEAD || unit->getStatus() == STATUS_UNCONSCIOUS)
	{
		return;
	}
	ShotHits *hits = shotHitsOf(unit, attack, 0, false);
	if (!hits || hits->done)
	{
		return;
	}
	hits->healthDamage += std::max(0, damage - hits->armourCut);
	sprayIfNeeded(save, unit, relative, type, attack, *hits);
}

/**
 * Setting "Gore": a round or a throw leaves (see FirstPersonApi.h): the hits after it are its own.
 */
void shotStarted()
{
	ShotHitsKept.clear();
}

void shotFinished(SavedBattleGame *save)
{
	for (const ShotHits &hits : ShotHitsKept)
	{
		if (hits.done || !hits.round || hits.healthDamage < HeavyHitDamage || !save) continue;
		const RuleDamageType *type = hits.round->getDamageType();
		if (!type || !sprayEligible(save, type)) continue;
		BattleUnit *target = nullptr, *striker = nullptr;
		for (BattleUnit *unit : *save->getUnits())
		{
			if (unit->getId() == hits.unit) target = unit;
			if (unit->getId() == hits.striker) striker = unit;
		}
		if (target && target->getHealth() > 0)
		{
			FirstPersonMode::unitObliteratedSoftly(save->getBattleState(), target, hits.impact, type, striker, nullptr, false);
		}
	}
	ShotHitsKept.clear();
}

// TWoTS can consume the last point of coating in the same callback that
// kills a unit. Check before the script runs, never modify its damage or timer.
bool corrosiveTurn(const SavedBattleGame *save, const BattleUnit *unit)
{
	const Mod *mod = save->getMod();
	if (!mod->getFirstPerson().twots() || unit->getFaction() != save->getSide()) return false;
	const auto tag = mod->getScriptGlobal()->getTag<ScriptValues<BattleUnit>::Tag>("Tag.ACID_LEVEL");
	return tag && unit->getScriptValues().get(tag) > 0;
}

void diedOfCorrosion(SavedBattleGame *save, BattleUnit *unit)
{
	markCharred(save, unit);
	FirstPersonMode::killFeedCause(save->getBattleState(), unit, FirstPersonKillFeed::CauseAcid);
}

/**
 * A unit died as its side's turn began (see FirstPersonApi.h): setting "Gore", one burning is charred; "Kill feed", it bled out
 * (its wounds alone took what health it had, or it wasn't burning) or burned, else the cause unknown.
 * @param save The battle.
 * @param unit The unit.
 * @param healthBefore Its health before the turn's toll.
 * @param woundsBefore Its fatal wounds then.
 * @param burning It was on fire then.
 */
void diedAsTurnBegan(SavedBattleGame *save, BattleUnit *unit, int healthBefore, int woundsBefore, bool burning)
{
	if (!save || !unit) return;
	if (burning) markCharred(save, unit);
	const FirstPersonKillFeed::Cause cause = woundsBefore > 0 && (woundsBefore >= healthBefore || !burning) ? FirstPersonKillFeed::CauseBleeding
		: burning ? FirstPersonKillFeed::CauseFire : FirstPersonKillFeed::CauseOther;
	FirstPersonMode::killFeedCause(save->getBattleState(), unit, cause);
}

/**
 * Setting "Kill feed": a unit killed or knocked out (see FirstPersonApi.h), a row of the battle's feed.
 */
void casualty(BattlescapeState *state, const BattleUnit *attacker, const BattleUnit *victim, const std::string &weapon, bool stunned, bool terrainBlast)
{
	// Casualty assessment follows all damage scripts, including ignition by this same hit.
	if (!stunned && victim && victim->getFire() > 0 && state && state->getGame()->getSavedGame())
		markCharred(state->getGame()->getSavedGame()->getSavedBattle(), victim);
	FirstPersonMode::killFeedCasualty(state, attacker, victim, weapon, stunned, terrainBlast);
}

/**
 * Setting "Obliteration": does a unit that burst before the squad's eyes keep its death cry to itself (see FirstPersonApi.h)?
 */
bool deathCrySilenced(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::burstSeen(state, unit);
}

/**
 * Setting "Obliteration": a death cry the game played, cut short with a unit fading out in 3DIso (see FirstPersonApi.h).
 */
void deathCryPlayed(BattlescapeState *state, const BattleUnit *unit, int channel)
{
	FirstPersonMode::deathCryPlayed(state, unit, channel);
}

/**
 * Setting "Obliteration": a unit that burst before the squad's eyes goes down at once, as with "Quick deaths" (see
 * FirstPersonApi.h): its body is gone, and the game's turn and fall it went through unseen held the kill back (a player,
 * GitHub issue #291: obliterated enemies "have a white hit marker, spray, brief pause, then red hit marker"; a big
 * flier's death "took strangely long to actually engage").
 */
bool burstDownAtOnce(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::burstSeen(state, unit);
}

/**
 * Setting "Fall when flight stops": does this flyer fall all the same, its flight switched off in the air (see
 * FirstPersonApi.h, FirstPersonMode::startDrop)?
 */
bool fallsWithFlightOff(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::fallsWithFlightOff(state, unit);
}

/**
 * Setting "Burst sound freeze": a battle sound the game played, on its channel (see FirstPersonApi.h,
 * FirstPersonMode::battleSoundPlayed).
 */
void battleSoundPlayed(BattlescapeState *state, int channel)
{
	FirstPersonMode::battleSoundPlayed(state, channel);
}

/**
 * Setting "Obliteration": a body on the floor a blast destroyed bursts in 3D (see FirstPersonApi.h, FirstPersonMode::itemBlasted).
 */
void itemBlasted(BattlescapeState *state, const BattleItem *item, const Position &center, const RuleDamageType *type, const BattleUnit *selfDestructed)
{
	FirstPersonMode::itemBlasted(state, item, center, type, selfDestructed);
}

/**
 * Setting "Obliteration": the game put a blast's sprite on the map; a burst unit's own blast is shown where it burst (see
 * FirstPersonApi.h, FirstPersonMode::blastPlaced).
 */
void blastPlaced(BattlescapeState *state, const Explosion *explosion, const BattleUnit *selfDestructed, const Position &center)
{
	FirstPersonMode::blastPlaced(state, explosion, selfDestructed, center);
}

/**
 * A hit-log entry the game makes, for the Live command feed's hit log tab (see FirstPersonMode::hitLogged).
 * @param state The battlescape screen.
 * @param type The entry (HitLogEntryType).
 * @param faction The side it is for.
 * @param text Its words (the weapon, the turn's message, the hit's detail), or empty.
 */
void hitLogged(BattlescapeState *state, int type, int faction, const std::string &text)
{
	FirstPersonMode::hitLogged(state, type, faction, text);
}

/// The detail of the last hit for the Live command feed's hit log tab (see hitLogDetail, takeHitDetailForFeed).
static std::string HitDetailForFeed;

/**
 * What the hit log adds after a hit's word with the setting "Detailed hit log" (see FirstPersonApi.h; the owner: the
 * original log "in 3D window exactly", enhanced inside its window, with who was hit, the damage numbers, and kills and
 * knock-outs). The game's own log says only 0, hit (up to a fifth of the unit's full health) or HIT for each unit a
 * hit hurts; this names the unit as the game names it (a soldier's name, an alien's race), the health it lost and the
 * stun it took, and "killed" or "down" when that hit put it out. A unit the squad doesn't see stays unnamed, with no
 * numbers ("unseen"): the log tells no more than the player could know (in the game's debug mode, everything).
 * @param state The battlescape screen.
 * @param target The unit hit.
 * @param healthDamage The health it lost.
 * @param stunDamage The stun it took.
 * @param wasOut It was down or dead already before the hit.
 * @return The text, ending in a space; empty with the setting off.
 */
std::string hitLogDetail(BattlescapeState *state, const BattleUnit *target, int healthDamage, int stunDamage, bool wasOut)
{
	HitDetailForFeed.clear();
	if (!state || !target || (!Options::fpsHitLogDetail && !Options::fpsCommandFeed))
	{
		return std::string();
	}
	Language *lang = state->getGame()->getLanguage();
	SavedBattleGame *save = state->getGame()->getSavedGame() ? state->getGame()->getSavedGame()->getSavedBattle() : nullptr;
	bool known = target->getOriginalFaction() == FACTION_PLAYER || target->getFaction() == FACTION_PLAYER || target->getVisible()
		|| (save && save->getDebugMode());
	// #373. An unconscious unit loses its visibility flag. Reveal its
	// identity only if the matching ground item is actually in sight.
	if (!known && wasOut && save && target->getStatus() == STATUS_UNCONSCIOUS)
	{
		Tile *tile = save->getTile(target->getPosition());
		if (tile && tile->getVisible() > 0)
			for (const BattleItem *body : *tile->getInventory())
				if (body->getUnit() == target) { known = true; break; }
	}
	std::string text = "(";
	if (!known)
	{
		text += std::string(lang->getString("STR_FPS_HIT_LOG_UNSEEN"));
	}
	else
	{
		text += target->getName(lang);
		if (healthDamage > 0) text += " " + std::to_string(healthDamage);
		if (stunDamage > 0) text += std::string(healthDamage > 0 ? ", " : " ") + std::string(lang->getString("STR_FPS_HIT_LOG_STUN")) + " " + std::to_string(stunDamage);
		// TileEngine only accepts living targets. Being down already
		// suppresses a duplicate knockout, never the subsequent death.
		if (target->getHealth() <= 0)
			text += ", " + std::string(lang->getString(target->getOverKillDamage() > 0
				? "STR_FPS_HIT_LOG_OBLITERATED" : "STR_FPS_HIT_LOG_KILLED"));
		else if (!wasOut && target->isOutThresholdExceed())
			text += ", " + std::string(lang->getString("STR_FPS_HIT_LOG_DOWN"));
	}
	text += ") ";
	// (the Live command feed's hit log tab is the detailed log whatever the setting: kept aside for it, see takeHitDetailForFeed;
	// the game's own log has it only with the setting)
	HitDetailForFeed = text;
	return Options::fpsHitLogDetail ? text : std::string();
}

/**
 * The detail of the hit just noted (see hitLogDetail), for the Live command feed's hit log tab, taken once: the game's
 * own hit log has it only with the setting "Detailed hit log", the tab always.
 * @return The text, or empty.
 */
std::string takeHitDetailForFeed()
{
	std::string text;
	text.swap(HitDetailForFeed);
	return text;
}

namespace
{
/// The health the last hit took before the game's floor (see noteHealthDamage).
int healthDamageNoted = 0;
}

/**
 * Notes the health a hit takes off a unit as the game works it out, before it floors the unit's health (most of
 * the game's damage types stop it at 0: a killing blow's health lost is what was left): setting "Damage numbers"
 * Overkill (a player, GitHub issue #262: "show the ACTUAL raw damage roll, to know how much overkill was done").
 * BattleUnit::damage notes it; TileEngine::hitUnit notes 0 before the hit (a hit that deals none notes nothing)
 * and reads it after.
 * @param save The battle (null: the 0 noted before a hit).
 * @param unit The unit hit (null: the same).
 * @param health The health.
 * @param type The hit's damage type (null: the same).
 * @param unattributed No striker, weapon or ammunition: fire on its tile, smoke, the terrain's blast (setting "Kill feed").
 */
namespace
{
std::map<const BattleUnit*, int> struckFacings; // (see noteStruck; the game's thread alone, as the view's drawing is)
}

/**
 * Called by the game for a middle click on the map (BattlescapeState::mapClick): an action aimed from first person waiting on
 * the map keeps its aim (see FirstPersonMode::mapAimKeepsMiddle).
 * @param state The battlescape screen.
 * @return True if the click is to call nothing off.
 */
bool mapAimKeepsMiddle(BattlescapeState *state)
{
	return FirstPersonMode::mapAimKeepsMiddle(state);
}

/**
 * Called by the game after a blast (ExplosionBState) and as a turn begins (SavedBattleGame::prepareNewTurn, the fire spread):
 * setting "Gore", the body of a dead unit lying on a burning tile is charred, as one the fire killed (a player, GitHub issue
 * #322: "Fire doesn't char corpses. My guess is effect was assigned to unit, not corpse object?"; the charring was given only
 * where the fire took a unit's health to nothing, see noteHealthDamage). One out cold isn't: the fire hurts it, and if it kills
 * it, chars it then.
 * @param save The battle.
 */
void charBodiesInFire(SavedBattleGame *save)
{
	if (!save || !save->getMod()->getFirstPerson().isEnabled()) return;
	for (int index = 0; index < save->getMapSizeXYZ(); ++index)
	{
		Tile *tile = save->getTile(index);
		if (tile->getFire() <= 0) continue;
		for (const BattleItem *item : *tile->getInventory())
		{
			const BattleUnit *body = item->getUnit();
			if (body && body->getStatus() == STATUS_DEAD && item->getRules()->getBattleType() == BT_CORPSE) markCharred(save, body);
		}
	}
}

/**
 * Called by the game as a unit is struck (BattleUnit::damage, before the hit counts): the way one still well faces (not down,
 * nor over its threshold), noted for the 3D view's body going down. The view keeps the way a unit faced when it last drew it
 * well; but after a slow frame the game catches up several steps between two of its frames, and a unit could turn, shoot and
 * be struck down by its own blast in one of them: its body went down facing the way it faced before it turned, its rocket's
 * trail out of its back (a player, GitHub issue #320: "they never actually turn, but instead fire out their back"). The
 * latest hit while well counts: one shot first, turned, then struck down faces the way it turned.
 * @param unit The unit struck.
 */
void noteStruck(const BattleUnit *unit)
{
	if (unit && !unit->isOut() && !unit->isOutThresholdExceed())
	{
		struckFacings[unit] = unit->getDirection();
	}
}

/**
 * The 3D view: the way a unit faced when last struck while well, since the view last drew it (see noteStruck).
 * @param unit The unit.
 * @param facing Set to that way, if struck.
 * @param forgetAll A battle begun: every note forgotten.
 * @return True if struck since; the note is forgotten.
 */
bool takeStruckFacing(const BattleUnit *unit, int &facing, bool forgetAll)
{
	if (forgetAll)
	{
		struckFacings.clear();
		return false;
	}
	const auto noted = struckFacings.find(unit);
	if (noted == struckFacings.end()) return false;
	facing = noted->second;
	struckFacings.erase(noted);
	return true;
}

void noteHealthDamage(SavedBattleGame *save, const BattleUnit *unit, int health, const RuleDamageType *type, bool unattributed)
{
	healthDamageNoted = health;
	if (!save || !unit || !type || health <= 0 || unit->getHealth() <= 0 || unit->getHealth() > health)
	{
		return; // (not one that takes it from alive to dead)
	}
	// (setting "Gore": fire that takes it from alive to dead chars its body, the game's floor below 0 notwithstanding: the
	// owner, GitHub issue #310, "a charred corpse (darker and greyer)")
	if (type->ResistType == DT_IN) markCharred(save, unit);
	// (setting "Kill feed": what killed one no one struck, its sign in the feed; someone's hit, its striker's name and weapon)
	FirstPersonKillFeed::Cause cause = FirstPersonKillFeed::CauseNone;
	if (unattributed)
	{
		switch (type->ResistType)
		{
		case DT_IN: cause = FirstPersonKillFeed::CauseFire; break;
		case DT_HE: cause = FirstPersonKillFeed::CauseExplosion; break;
		case DT_SMOKE: cause = FirstPersonKillFeed::CauseSmoke; break;
		case DT_ACID: cause = FirstPersonKillFeed::CauseAcid; break;
		default: cause = FirstPersonKillFeed::CauseOther; break;
		}
	}
	FirstPersonMode::killFeedCause(save->getBattleState(), unit, cause);
}

/// The health the last hit took before the game's floor (see noteHealthDamage).
int lastHealthDamage()
{
	return healthDamageNoted;
}

/// Setting "Blood trails": the most blood one unit leaves on one tile (a pool grows no bigger), and the most places kept in a
/// battle (the oldest go first).
const int BloodAmountMost = 40;
const size_t BloodPlacesMost = 3000;

/**
 * Setting "Blood trails": a unit's blood on the floor of these tiles (falling through a floorless tile to the floor below),
 * as much on each, added to what it left there before (up to BloodAmountMost).
 * @param save The battle.
 * @param unit The unit.
 * @param tiles Where.
 * @param amount How much on each.
 */
static void spill(SavedBattleGame *save, const BattleUnit *unit, const std::vector<Tile*> &tiles, int amount)
{
	std::vector<int> &blood = save->getBlood();
	for (Tile *tile : tiles)
	{
		while (tile && tile->getPosition().z > 0 && tile->hasNoFloor(save))
		{
			tile = save->getTile(tile->getPosition() + Position(0, 0, -1));
		}
		if (!tile)
		{
			continue;
		}
		const int index = save->getTileIndex(tile->getPosition());
		bool added = false;
		for (size_t at = 0; at + 2 < blood.size() && !added; at += 3)
		{
			if (blood[at] == index && blood[at + 1] == unit->getId())
			{
				blood[at + 2] = std::min(BloodAmountMost, blood[at + 2] + amount);
				added = true;
			}
		}
		if (added)
		{
			continue;
		}
		if (blood.size() >= BloodPlacesMost * 3)
		{
			blood.erase(blood.begin(), blood.begin() + 3);
		}
		blood.insert(blood.end(), { index, unit->getId(), amount });
	}
}

/**
 * Setting "Blood trails": a unit with fatal wounds leaves blood on the floor, as much as its wounds (the owner: "put a puddle
 * of blood where unit is standing and tiles unit walks over. If unit is patched bleeding stops"): each step finished, a drop
 * for each wound (at most three); as its side's turn starts, twice that for each wound (at most five) where it stays, so a pool
 * grows under one that doesn't move; a big unit on each of its tiles. A body out cold bleeds where it lies (not while it is carried). The blood falls through a
 * floorless tile to the floor below. Every unit's that bleeds by the game's rules (BattleUnit::getFatalWounds: soldiers;
 * aliens and civilians only with OXCE's option "Alien bleeding", or where a mod's armour says so), seen or not: it lies
 * there to be found (the owner's ruling: track by blood). Not a machine's, as Obliteration tells flesh (the owner: "Same as
 * obliteration"): a vehicle (a hull, see hullLayBack: the Cyberdisc, tanks) or armour named immune to bleeding; with
 * "Alien bleeding" the game wounds a Cyberdisc too.
 * Kept in the save (SavedBattleGame::getBlood); the 3D view draws it (FirstPersonView::drawBlood). Nothing with the setting off.
 * @param save The battle.
 * @param unit The unit.
 * @param turn True as its side's turn starts, false for a step.
 */
void bleed(SavedBattleGame *save, BattleUnit *unit, bool turn)
{
	if (!Options::fpsBloodTrails || !save || !unit || unit->getStatus() == STATUS_DEAD || unit->getStatus() == STATUS_IGNORE_ME
		|| unit->getFatalWounds() <= 0 || hullLayBack(unit) > 0.0 || unit->getArmor()->getBleedImmune(false))
	{
		return;
	}
	// Where it bleeds: under it, every tile of a big unit's (a Reaper's four), or under its body lying out cold.
	std::vector<Tile*> tiles;
	if (unit->isOut())
	{
		for (const BattleItem *item : *save->getItems())
		{
			if (item->getUnit() == unit)
			{
				if (item->getTile()) tiles.push_back(item->getTile());
				break;
			}
		}
	}
	else if (unit->getTile())
	{
		const int size = std::max(1, unit->getArmor()->getSize());
		for (int x = 0; x < size; ++x)
			for (int y = 0; y < size; ++y)
			{
				Tile *part = save->getTile(unit->getPosition() + Position(x, y, 0));
				if (part) tiles.push_back(part);
			}
	}
	spill(save, unit, tiles, turn ? 2 * std::min(unit->getFatalWounds(), 5) : std::min(unit->getFatalWounds(), 3));
}

/**
 * Whether a unit bleeds on the floor (setting "Blood trails"): by the game's rules (BattleUnit::isWoundable: soldiers; aliens
 * and civilians only with OXCE's option "Alien bleeding", or where a mod's armour says so), and flesh, not a machine (see
 * bleed).
 */
static bool bleedsOnFloor(const BattleUnit *unit)
{
	return unit->isWoundable() && hullLayBack(unit) <= 0.0 && !unit->getArmor()->getBleedImmune(false);
}

/**
 * Where a unit lying out cold or dead bleeds: under its body's items on the floor (a big unit's four), none while carried.
 */
static std::vector<Tile*> bodyTiles(SavedBattleGame *save, const BattleUnit *unit)
{
	std::vector<Tile*> tiles;
	for (const BattleItem *item : *save->getItems())
	{
		if (item->getUnit() == unit && item->getTile()) tiles.push_back(item->getTile());
	}
	return tiles;
}

/// Setting "Blood trails": the blood a unit killed by a hit leaves where it lies (on each of its tiles; see bleedDeath).
const int BloodDeathPool = 24;

/// Setting "Blood trails": a hit's drops are thrown (see bleedHit) BloodThrownLeast to BloodThrownMost voxels from the
/// unit's middle, BloodThrownPerWound further for each wound past the first the blow gave, up to BloodThrownSpread radians
/// to either side of straight away from where it was struck.
const float BloodThrownLeast = 2.0f, BloodThrownMost = 8.5f, BloodThrownPerWound = 0.1f, BloodThrownSpread = 0.6f;

// #351. Persistent drops are recorded even without a 3D camera. Read the
// current terrain shapes directly so an open door, or a wall just destroyed,
// is already passable. Do not query units or alter the engine's shot cache.
int clipBloodLanding(SavedBattleGame *save, const float from[3], float end[3])
{
	if (!save->getMod()) return FirstPersonParticles::Clear;
	const auto *lofts = save->getMod()->getVoxelData();
	return FirstPersonParticles::clip(from, end, [&](int x, int y, int z) {
		if (x < 0 || y < 0 || z < 0) return true;
		const Tile *tile = save->getTile(Position(x / 16, y / 16, z / 24));
		if (!tile) return true;
		for (TilePart part : { O_WESTWALL, O_NORTHWALL, O_OBJECT })
		{
			const MapData *data = tile->getMapData(part);
			if (!data || tile->isUfoDoorOpen(part)) continue;
			const size_t row = data->getLoftID((z % 24) / 2) * 16 + y % 16;
			if (lofts && row < lofts->size() && ((*lofts)[row] & (1u << (15 - x % 16)))) return true;
		}
		return false;
	});
}

/**
 * Setting "Blood trails": a hit that gives a unit fatal wounds leaves a drop for each (at most three) at once (a tester,
 * GitHub issue #291: "individual hits, if drawing blood, should probably leave a droplet per fatal at time of impact"), and
 * the wounds bleed on as ever (see bleed). A standing unit's drops are thrown off it, away from where it was struck, as a
 * burst's pieces fly (the spray goes on with the blow, out of the far side), a little to either side, and land on the tile
 * they reach: mostly its own, now and then the next (a tester, GitHub issue #300: "Blood from hits should shoot out
 * SLIGHTLY with velocity ... increase velocity by 10% per fatal wound taken in a single blow ... Normal bullet wound should
 * probably barely cross over into next square at most, with most still landing in their square"); the view shows them
 * fly (FirstPersonMode::bloodThrown). One lying where it is (out cold), and one struck from right under or over, as before.
 * Their way and length come from the unit and the hit, not the game's random numbers, which the battle's own rolls use.
 * @param save The battle.
 * @param unit The unit hit.
 * @param wounds The fatal wounds the hit gave it.
 * @param relative Where the hit met it, from its middle (see TileEngine::hitUnit).
 */
void bleedHit(SavedBattleGame *save, BattleUnit *unit, int wounds, const Position &relative)
{
	if (!Options::fpsBloodTrails || !save || !unit || wounds <= 0 || unit->getStatus() == STATUS_IGNORE_ME || !bleedsOnFloor(unit))
	{
		return;
	}
	std::vector<Tile*> tiles;
	if (unit->isOut())
	{
		tiles = bodyTiles(save, unit);
	}
	else if (unit->getTile())
	{
		const int size = std::max(1, unit->getArmor()->getSize());
		for (int x = 0; x < size; ++x)
			for (int y = 0; y < size; ++y)
			{
				Tile *part = save->getTile(unit->getPosition() + Position(x, y, 0));
				if (part) tiles.push_back(part);
			}
		const float awayX = (float)-relative.x, awayY = (float)-relative.y, across = std::sqrt(awayX * awayX + awayY * awayY);
		if (across >= 0.5f)
		{
			const int drops = std::min(wounds, 3);
			const Position at = unit->getPosition();
			const float middle[3] = { at.x * 16.0f + 8.0f * size, at.y * 16.0f + 8.0f * size,
				at.z * 24.0f + std::clamp(unit->getFloatHeight() + unit->getHeight() * 0.6f, 0.0f, 23.0f) };
			// (a number for each drop from the unit, its health and the hit, as random as the view needs)
			Uint32 seed = (Uint32)unit->getId() * 2654435761u ^ (Uint32)(unit->getHealth() + 1) * 40503u ^ (Uint32)(relative.x * 73 + relative.y * 151 + relative.z * 283);
			auto random = [&seed]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0f; };
			float landings[3][2];
			for (int drop = 0; drop < drops; ++drop)
			{
				const float turn = (random() * 2.0f - 1.0f) * BloodThrownSpread, c = std::cos(turn), s = std::sin(turn);
				const float wayX = (awayX * c - awayY * s) / across, wayY = (awayX * s + awayY * c) / across;
				const float reach = (BloodThrownLeast + (BloodThrownMost - BloodThrownLeast) * random()) * (1.0f + BloodThrownPerWound * (wounds - 1));
				float end[3] = { middle[0] + wayX * reach, middle[1] + wayY * reach, middle[2] };
				const int face = clipBloodLanding(save, middle, end);
				std::copy_n(face == FirstPersonParticles::Inside ? middle : end, 2, landings[drop]);
				Tile *landed = save->getTile(Position((int)std::floor(landings[drop][0] / 16.0f), (int)std::floor(landings[drop][1] / 16.0f), at.z));
				spill(save, unit, std::vector<Tile*>(1, landed ? landed : unit->getTile()), 1);
			}
			FirstPersonMode::bloodThrown(save->getBattleState(), unit, landings, drops);
			return;
		}
	}
	spill(save, unit, tiles, std::min(wounds, 3));
}

/**
 * Setting "Blood trails": a unit killed by a hit leaves a pool, BloodDeathPool, where its body lies (each of a big unit's
 * tiles): a unit shot dead at once had had no turn to bleed one (a tester, GitHub issue #291: "DEAD units, if directly
 * killed from attacks (maybe not from shock from overstun) should leave a blood pool under their corpse. Too often you can
 * shotgun down a bleeding unit, but because its instant death, no blood pool"). Not one stunned to death, nor one dead of
 * its wounds (it bled as it went), nor one out cold; a unit that bleeds by the game's rules (see bleed).
 * @param save The battle.
 * @param unit The unit, its corpse down.
 * @param damage What killed it.
 */
void bleedDeath(SavedBattleGame *save, BattleUnit *unit, const RuleDamageType *damage)
{
	if (!Options::fpsBloodTrails || !save || !unit || !damage || unit->getStatus() != STATUS_DEAD || damage->ResistType == DT_NONE
		|| damage->ResistType == DT_STUN || !bleedsOnFloor(unit))
	{
		return;
	}
	spill(save, unit, bodyTiles(save, unit), BloodDeathPool);
}

/**
 * The points left in a unit's energy shields (setting "Damage numbers"; a player's report, GitHub
 * issue #133: a hit a shield took whole showed a 0). The big mods' shields (X-Com Files,
 * XPiratez) are made by one script, which keeps a shield's points in a tag on the unit (an
 * armor's shield) and on an item (a shield held), and takes a hit off the left hand's, the right
 * hand's and then the armor's: the three together are read here, before and after a hit, as the
 * armour is. A game without those tags has no such shields: 0.
 * @param state The battlescape screen (null while the battle is being made).
 * @param unit The unit.
 * @return The points.
 */
int shieldPoints(BattlescapeState *state, const BattleUnit *unit)
{
	if (!state || !Options::fpsDamageNumbers)
	{
		return 0;
	}
	const ScriptGlobal *scripts = state->getGame()->getMod()->getScriptGlobal();
	const auto unitTag = scripts->getTag<ScriptValues<BattleUnit>::Tag>("Tag.UNIT_ENERGY_SHIELD_HP");
	const auto itemTag = scripts->getTag<ScriptValues<BattleItem>::Tag>("Tag.ITEM_ENERGY_SHIELD_HP");
	int points = unitTag ? unit->getScriptValues().get(unitTag) : 0;
	if (itemTag)
	{
		for (const BattleItem *held : { unit->getLeftHandWeapon(), unit->getRightHandWeapon() })
		{
			if (held) points += held->getScriptValues().get(itemTag);
		}
	}
	return points;
}

/**
 * A unit's armour, all its sides' points together, as they are now (the game lowers the side a hit
 * strikes): read by the game before and after a hit for setting "Damage numbers".
 * @param unit The unit.
 * @return The points.
 */
int armorPoints(const BattleUnit *unit)
{
	int points = 0;
	for (int side = 0; side < SIDE_MAX; ++side)
	{
		points += unit->getArmor((UnitSide)side);
	}
	return points;
}

/**
 * Called by the game as it finishes drawing the isometric map: setting "Damage numbers" (see
 * FirstPersonMode::drawMapDamageNumbers).
 * @param state The battlescape screen.
 * @param surface The map's surface (locked).
 * @param camera The map's camera.
 */
void drawMapDamageNumbers(BattlescapeState *state, Surface *surface, const Camera *camera)
{
	FirstPersonMode::drawMapDamageNumbers(state, surface, camera);
}

/**
 * Called by the game after it draws the hands' weapons: akimbo on the map's mini targets (see
 * FirstPersonMode::drawMapAkimbo).
 * @param state The battlescape screen.
 * @param unit The selected soldier (null: none the player can use).
 * @param leftHand The left hand's box.
 * @param rightHand The right hand's box.
 */
void drawMapAkimbo(BattlescapeState *state, BattleUnit *unit, Surface *leftHand, Surface *rightHand)
{
	FirstPersonMode::drawMapAkimbo(state, unit, leftHand, rightHand);
}

namespace
{
unsigned &aimCallOffCount()
{
	static unsigned count = 0;
	return count;
}
}

/**
 * The game is ending (see FirstPersonApi.h).
 */
void closeGpu()
{
	closeFirstPersonGpu();
}

/**
 * The game's aim was called off (see FirstPersonApi.h).
 */
void aimCalledOff()
{
	++aimCallOffCount();
}

/**
 * How many times the game's aim was called off (see FirstPersonApi.h).
 */
unsigned aimCallOffs()
{
	return aimCallOffCount();
}

/**
 * Called by the game as it launches a shot clicked on the map: akimbo on the map (see
 * FirstPersonMode::mapAkimbo).
 * @param state The battlescape screen.
 * @param action The shot.
 */
void mapAkimbo(BattlescapeState *state, BattleAction &action)
{
	FirstPersonMode::mapAkimbo(state, action);
}

/**
 * A shot or a throw fired at its target: fired without the game's turn first (see
 * FirstPersonMode::shotKeepsFacing)?
 */
bool shotKeepsFacing(BattlescapeState *state, const BattleAction &action)
{
	return FirstPersonMode::shotKeepsFacing(state, action);
}

/**
 * A shotgun's pellet landed: heard, and marked in the 3D view (see FirstPersonMode::pelletLanded).
 * @param state The battlescape screen.
 * @param at Where it struck, in voxels.
 * @param from A point further back on its path, for its direction.
 * @param impact What it struck (a VoxelType; V_OUTOFBOUNDS: nothing).
 * @param weapon The weapon that fired it.
 * @param ammo Its ammo.
 * @param heard Whether it's heard (not one whose hit the explosion state brings, with its own sound).
 */
void pelletLanded(BattlescapeState *state, const Position &at, const Position &from, int impact, const BattleItem *weapon, const BattleItem *ammo, bool heard)
{
	FirstPersonMode::pelletLanded(state, at, from, impact, weapon, ammo, heard);
}

/**
 * A round (or a thrown item) took a step along its path: glass in a window's opening there
 * shatters in the 3D view (see FirstPersonMode::roundPassed).
 * @param state The battlescape screen.
 * @param voxel Where it is now, in voxels.
 * @param from Where it was a few steps back, for its way.
 */
void roundPassed(BattlescapeState *state, const Position &voxel, const Position &from)
{
	FirstPersonMode::roundPassed(state, voxel, from);
}

/**
 * A blast that harms terrain reached these tiles: the glass in the openings of their windows
 * shatters in the 3D view (see FirstPersonMode::blastReached).
 * @param state The battlescape screen.
 * @param center Where it went off, in voxels.
 * @param tiles The tiles it reached, with the damage it does to each.
 */
void blastReached(BattlescapeState *state, const Position &center, const std::map<Tile*, int> &tiles)
{
	FirstPersonMode::blastReached(state, center, tiles);
}

/**
 * The bullet sprite for shotgun ammo that has none (a player's report: on the isometric map a
 * shotgun's round is "unsprited"; "Just using the most common used sprite per that damage type
 * should be fitting for now"): of the mod's items with a bullet sprite, the one used most by those
 * of the ammo's damage type, or by all of them when none shares it. Worked out once per mod.
 * @param mod The mod.
 * @param ammo The shotgun ammo.
 * @return The bullet sprite, or Mod::NO_SURFACE when no item has one.
 */
int shotgunBulletSprite(const Mod *mod, const RuleItem *ammo)
{
	// The most used sprite per damage type (and, under DT_NONE's key -1, overall), per mod.
	static const Mod *countedFor = nullptr;
	static std::map<int, int> mostUsed;
	if (countedFor != mod)
	{
		countedFor = mod;
		mostUsed.clear();
		std::map<int, std::map<int, int>> votes; // damage type (-1: all) -> sprite -> items using it
		for (const std::string &name : mod->getItemsList())
		{
			const RuleItem *item = mod->getItem(name);
			if (item && item->getBulletSprite() != Mod::NO_SURFACE && item->getDamageType())
			{
				++votes[item->getDamageType()->ResistType][item->getBulletSprite()];
				++votes[-1][item->getBulletSprite()];
			}
		}
		for (const auto &[damage, sprites] : votes)
		{
			mostUsed[damage] = std::max_element(sprites.begin(), sprites.end(), [](const auto &a, const auto &b) { return a.second < b.second; })->first;
		}
	}
	auto found = mostUsed.find(ammo->getDamageType() ? (int)ammo->getDamageType()->ResistType : -1);
	if (found == mostUsed.end()) found = mostUsed.find(-1);
	return found != mostUsed.end() ? found->second : Mod::NO_SURFACE;
}

/**
 * Called by the game when a unit panics or goes berserk: the first-person view may show it its
 * own way (for the player's soldiers in the player's turn), and the game then leaves out its
 * little "... is panicking" infobox.
 * @param state The battlescape screen.
 * @param unit The unit breaking down.
 * @return True if the first-person view shows it.
 */
bool breakdown(BattlescapeState *state, BattleUnit *unit)
{
	return FirstPersonMode::breakdown(state, unit);
}

/**
 * The unit table's own picture of a unit's corpse (the word `corpse:` in OpenXcom3D.rul, a file of the mods): the original
 * games' civilians lay in a generic picture, a smear, and the big mods draw matching ones (a tester, GitHub issue #311; the
 * owner: "Make the unit table cover also corpses"). As the map draws the corpse on the floor (a picture as FLOOROB.PCK's,
 * 32 by 40 pixels), or as an inventory picture (as BIGOBS.PCK's), which the 3D view's voxel body lies as (setting "Voxel
 * units"). Only for a unit one tile big that the table names (its type, its armour's, the armour's sprite sheet, its
 * race, its soldier type, its drawing routine, as the voxel bodies name units); every other unit's corpse is its item's,
 * as ever. Each file is read once (its palette's indices kept, the battle's palette showing them) and kept with the
 * mods' rules, as is each kind of unit's answer.
 * @param mod The mods' rules.
 * @param unit The unit whose corpse it is.
 * @param inventory The inventory picture (true) or the floor's (false).
 * @return The picture, or null for its corpse item's own.
 */
const Surface *corpsePicture(const Mod *mod, const BattleUnit *unit, bool inventory)
{
	if (!mod || !unit || !unit->getArmor())
	{
		return nullptr;
	}
	const RuleFirstPerson &rules = mod->getFirstPerson();
	const Armor *armor = unit->getArmor();
	if (!rules.isEnabled() || !rules.hasCorpsePictures() || armor->getSize() != 1)
	{
		return nullptr;
	}
	// (each kind of unit looked up by its names once: the map asks for every item on the screen, each frame)
	const Unit *unitRules = unit->getUnitRules();
	const Soldier *soldier = unit->getGeoscapeSoldier();
	const RuleSoldier *soldierRules = soldier ? soldier->getRules() : nullptr;
	RuleFirstPerson::CorpsePictureCache &cache = rules.getCorpsePictureCache();
	const auto key = std::make_tuple((const void*)armor, (const void*)unitRules, (const void*)soldierRules);
	auto found = cache.units.find(key);
	if (found == cache.units.end())
	{
		const RuleFirstPerson::UnitLook look = rules.getUnitLook({ unit->getType(), armor->getType(), armor->getSpriteSheet(),
			unitRules ? unitRules->getRace() : std::string(), soldierRules ? soldierRules->getType() : std::string(),
			"routine:" + std::to_string(armor->getDrawingRoutine()) });
		auto load = [&cache](const std::string &file) -> const Surface* {
			if (file.empty() || file == "none")
			{
				return nullptr;
			}
			auto loaded = cache.files.find(file);
			if (loaded == cache.files.end())
			{
				std::shared_ptr<Surface> picture;
				if (FileMap::fileExists(file))
				{
					try
					{
						picture = std::make_shared<Surface>(1, 1);
						picture->loadImage(file);
						if (!picture->getSurface()) picture.reset();
					}
					catch (const std::exception &error)
					{
						Log(LOG_ERROR) << "OpenXcom3D: corpse picture " << file << " could not be read: " << error.what();
						picture.reset();
					}
				}
				else
				{
					Log(LOG_ERROR) << "OpenXcom3D: corpse picture " << file << " not found (the unit table's corpse:)";
				}
				loaded = cache.files.emplace(file, picture).first;
			}
			return loaded->second.get();
		};
		found = cache.units.emplace(key, std::make_pair(load(look.corpseFloor), load(look.corpseInventory))).first;
	}
	return inventory ? found->second.second : found->second.first;
}

/**
 * Called by the game for each item it draws on the floor (ItemSprite: the map's items, and the 3D view's, composed with
 * it too): the body of a unit the unit table gives a corpse picture of its own (see corpsePicture) is drawn with that
 * picture instead of its corpse item's floor sprite, dead or out cold.
 * @param save The battle.
 * @param item The item.
 * @return The picture, or null for the item's own floor sprite.
 */
const Surface *corpseFloorPicture(const SavedBattleGame *save, const BattleItem *item)
{
	if (!save || !item || !item->getUnit() || item->getRules()->getBattleType() != BT_CORPSE)
	{
		return nullptr;
	}
	return corpsePicture(save->getMod(), item->getUnit(), false);
}

/**
 * Called by the game for an item's inventory picture (BattleItem::getBigSprite: the inventory, the ground under it, the hands'
 * boxes): the body of a unit the unit table gives a corpse picture of its own shows that one too, as on the floor and in 3D (a
 * player, GitHub issue #316: "civilian male for instance uses xcom jumpsuit when you check inventory ground, despite appearing
 * correctly in 3d").
 * @param save The battle.
 * @param item The item.
 * @return The picture, or null for the item's own.
 */
const Surface *corpseInventoryPicture(const SavedBattleGame *save, const BattleItem *item)
{
	if (!save || !item || !item->getUnit() || item->getRules()->getBattleType() != BT_CORPSE) return nullptr;
	return corpsePicture(save->getMod(), item->getUnit(), true);
}

const Surface *charredCorpsePicture(const SavedBattleGame *save, const BattleItem *item, const Surface *frame)
{
	if (!save || !frame || !Options::fpsObliterationGore || !item || !item->getUnit()
		|| item->getRules()->getBattleType() != BT_CORPSE || !save->getMod()->getFirstPerson().isEnabled()) return frame;
	const auto &charred = save->getCharred();
	if (std::find(charred.begin(), charred.end(), item->getUnit()->getId()) == charred.end()) return frame;
	auto &cache = save->getMod()->getFirstPerson().getCorpsePictureCache().charred;
	auto &result = cache[{frame, save->getDepth()}];
	if (!result)
	{
		const auto *palette = save->getMod()->getPalette(save->getDepth() ? "PAL_BATTLESCAPE_" + std::to_string(save->getDepth()) : "PAL_BATTLESCAPE")->getColors();
		Uint8 tint[256] = {};
		for (int i = 1; i < 256; ++i)
		{
			const SDL_Color c = palette[i];
			const float lum = c.r * 0.30f + c.g * 0.59f + c.b * 0.11f;
			tint[i] = nearestColor(palette, charredChannel(c.r, lum), charredChannel(c.g, lum), charredChannel(c.b, lum));
		}
		auto picture = std::make_shared<Surface>(*frame);
		for (int y = 0; y < picture->getHeight(); ++y)
			for (int x = 0; x < picture->getWidth(); ++x)
				picture->setPixel(x, y, tint[frame->getPixel(x, y)]);
		result = std::move(picture);
	}
	return result.get();
}

/**
 * Called by the game whenever a weapon would spend ammo: with Doom IDKFA on, the selected
 * soldier's shots in 3D or 3DIso spend none, so even a one-round clip (a rocket) isn't used up.
 * @param state The battlescape screen.
 * @param unit The unit holding the weapon.
 * @return True if the shot spends no ammo.
 */
bool endlessAmmo(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::endlessAmmo(state, unit);
}

/**
 * Called by the game whenever a unit is about to take damage: with Doom IDDQD on, X-COM's units
 * take none.
 * @param state The battlescape screen.
 * @param unit The unit about to be hurt.
 * @return True if it takes no damage.
 */
bool invincible(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::invincible(state, unit);
}

/**
 * Called by the game as a unit is about to start falling: does it float instead (Doom IDCLIP)?
 * @param state The battlescape screen.
 * @param unit The unit with no floor under it.
 * @return True if it stays where it is.
 */
bool noclipFloats(BattlescapeState *state, const BattleUnit *unit)
{
	return FirstPersonMode::noclipFloats(state, unit);
}

/// IDCLIP's movement on 3DIso, after the map has resolved the clicked tile and unit selection.
bool isoNoclipMove(BattlescapeState *state, const Position &target)
{
	return FirstPersonMode::isoNoclipMove(state, target);
}

/**
 * Called by the game as its map screen is asked for (the map's button, its key): the tactical map instead, from the
 * 3D view with the setting on (see FirstPersonMode::openTacticalMap).
 * @param state The battlescape screen.
 * @return True if the tactical map was opened: the game's own stays shut.
 */
bool tacticalMap(BattlescapeState *state)
{
	return FirstPersonMode::openTacticalMap(state);
}

}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
