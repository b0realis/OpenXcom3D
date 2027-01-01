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
 * OptionsFirstPersonState.cpp: the 3D VIEW tab of the options screen, where every setting of
 * the first-person mode is switched and its keys are set.
 */
#include "OptionsFirstPersonState.h"
#include "FirstPersonController.h"
#include <cstring>
#include <algorithm>
#include <fstream>
#include <cctype>
#include <string>
#include "FirstPersonApi.h"
#include "FirstPersonModeShared.h"
#include "FirstPersonVr.h"
#include "../Engine/Action.h"
#include "../Engine/Game.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Interface/FpsCounter.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextEdit.h"
#include "../Interface/TextList.h"
#include "../Interface/Window.h"
#include "../Savegame/SavedGame.h"

namespace OpenXcom
{

namespace
{

/// Review the exact delta before applying the recommendations or restoring a backup.
/// Both actions remain pending until the player accepts the parent Options screen.
class RecommendedOptionsState final : public State
{
	using Recommendation = FirstPerson::Recommendation;
	OptionsOrigin _origin;
	Recommendation _action;

	std::string displayValue(const FirstPerson::GameOptionChange &change, int value)
	{
		if (change.toggle) return tr(value ? "STR_YES" : "STR_NO");
		if (change.id == "geoscapeScale" || change.id == "battlescapeScale")
		{
			static const char *const names[] = { "320x200", "480x300", "640x400", "3x", "2x", "1x", "4x", "5x", "6x", "8x", "10x" };
			if (value >= 0 && value <= SCALE_SCREEN_DIV_10) return names[value];
		}
		if (change.id == "geoDragScrollButton" || change.id == "battleDragScrollButton")
		{
			static const char *const buttons[] = { "NONE", "LEFT", "MIDDLE", "RIGHT" };
			if (value >= 0 && value <= SDL_BUTTON_RIGHT) return tr(std::string("STR_FPS_REVIEW_") + buttons[value]);
		}
		if (change.id == "battleNewPreviewPath")
		{
			if (!value) return tr("STR_FPS_REVIEW_NONE");
			std::string label;
			if (value & PATH_ARROWS) label = tr("STR_FPS_REVIEW_ARROWS");
			if (value & PATH_TU_COST) label += label.empty() ? "TU" : "+TU";
			if (value & PATH_ENERGY_COST) label += label.empty() ? "EN" : "+EN";
			return label;
		}
		return std::to_string(value);
	}

	void confirm(Action *)
	{
		FirstPerson::gameOptionChanges(_game->getMod(), _action, true);
		_game->popState();
	}

	void switchPreview(Action *)
	{
		_game->popState();
		_game->pushState(new RecommendedOptionsState(_origin, _action == Recommendation::Apply ? Recommendation::Undo : Recommendation::Apply));
	}

	void cancel(Action *) { _game->popState(); }

public:
	explicit RecommendedOptionsState(OptionsOrigin origin, Recommendation action = Recommendation::Apply) :
		_origin(origin), _action(action)
	{
		_screen = false;
		setInterface("optionsMenu", false, _game->getSavedGame() ? _game->getSavedGame()->getSavedBattle() : nullptr);
		auto window = new Window(this, 316, 194, 2, 3, POPUP_NONE);
		add(window, "confirmDefaults", "optionsMenu");
		setWindowBackground(window, "optionsMenu");

		const bool undo = action == Recommendation::Undo;
		const auto changes = FirstPerson::gameOptionChanges(_game->getMod(), action);
		auto title = new Text(296, 17, 12, 9);
		add(title, "confirmDefaults", "optionsMenu");
		title->setBig();
		title->setAlign(ALIGN_CENTER);
		title->setText(tr("STR_FPS_GAME_OPTIONS"));

		auto list = new TextList(278, 112, 14, 40);
		add(list, "optionLists", origin == OPT_BATTLESCAPE ? "battlescape" : "controlsMenu");
		list->setBackground(window);
		list->setColumns(3, 154, 62, 62);
		list->setAlign(ALIGN_CENTER, 1);
		list->setAlign(ALIGN_CENTER, 2);
		list->setWordWrap(true);
		for (int column = 0; column < 2; ++column)
		{
			auto heading = new Text(62, 9, 168 + column * 62, 28);
			add(heading, "confirmDefaults", "optionsMenu");
			heading->setAlign(ALIGN_CENTER);
			heading->setText(tr(!column ? "STR_FPS_REVIEW_NOW" : undo ? "STR_FPS_REVIEW_WAS" : "STR_FPS_REVIEW_NEW"));
			heading->setVisible(!changes.empty());
		}
		for (const auto &row : changes)
		{
			const std::string label = tr("STR_FPS_REVIEW_" + row.id);
			list->addRow(3, label.c_str(), displayValue(row, row.before).c_str(), displayValue(row, row.after).c_str());
			list->setCellColor(list->getTexts() - 1, 2, list->getSecondaryColor());
		}
		auto note = new Text(296, 16, 12, changes.empty() ? 86 : 155);
		add(note, "confirmDefaults", "optionsMenu");
		note->setAlign(ALIGN_CENTER);
		note->setWordWrap(true);
		note->setText(tr(changes.empty() ? "STR_FPS_REVIEW_MATCH" : undo ? "STR_FPS_REVIEW_KEEP" : "STR_FPS_REVIEW_NOTE"));

		auto accept = new TextButton(92, 18, 14, 172);
		auto other = new TextButton(92, 18, 114, 172);
		auto back = new TextButton(92, 18, 214, 172);
		for (auto button : {accept, other, back}) add(button, "confirmDefaults", "optionsMenu");
		accept->setText(tr(undo ? "STR_FPS_REVIEW_RESTORE" : "STR_FPS_GAME_OPTIONS_APPLY"));
		accept->setVisible(!changes.empty());
		accept->onMouseClick((ActionHandler)&RecommendedOptionsState::confirm);
		other->setText(tr(undo ? "STR_FPS_REVIEW_OPEN" : "STR_FPS_REVIEW_UNDO"));
		other->setVisible(undo || !FirstPerson::gameOptionChanges(_game->getMod(), Recommendation::Undo).empty());
		other->onMouseClick((ActionHandler)&RecommendedOptionsState::switchPreview);
		back->setText(tr("STR_CANCEL"));
		back->onMouseClick((ActionHandler)&RecommendedOptionsState::cancel);
		back->onKeyboardPress((ActionHandler)&RecommendedOptionsState::cancel, Options::keyCancel);
		centerAllSurfaces();
		if (origin == OPT_BATTLESCAPE) applyBattlescapeTheme("optionsMenu");
	}
};

/**
 * Gives a key's name as SDL spells it, with each word capitalised (as the Controls tab shows
 * them), for example "Page Up".
 * @param key The key.
 * @return Its name, or an empty text for no key (an unbound action).
 */
std::string keyName(SDL_Keycode key)
{
	if (key == SDLK_UNKNOWN)
	{
		return "";
	}
	// Capitalise the first letter of every word: the first character, and each one after a space.
	std::string name = SDL_GetKeyName(key);
	bool wordStart = true;
	for (char &character : name)
	{
		if (wordStart) character = (char)toupper((unsigned char)character);
		wordStart = (character == ' ');
	}
	return name;
}

/// The game's own keys that do something in 3D, listed (and rebindable) on our page too, with
/// what they do there: each entry is the option's id and our label for it. The keys that
/// centre on an enemy (keyBattleCenterEnemy1 to 10) are added by number.
const char *const GameKeys[][2] = {
	{ "keyBattleKneel", "STR_FPS_KEY_KNEEL" }, { "keyBattleReload", "STR_FPS_KEY_RELOAD" },
	{ "keyBattleInventory", "STR_FPS_KEY_INVENTORY" }, { "keyBattleUseLeftHand", "STR_FPS_KEY_LEFT_HAND" },
	{ "keyBattleUseRightHand", "STR_FPS_KEY_RIGHT_HAND" }, { "keyBattlePersonalLighting", "STR_FPS_KEY_LIGHT" },
	{ "keyNightVisionToggle", "STR_FPS_KEY_NV_TOGGLE" }, { "keyBattleNextUnit", "STR_FPS_KEY_NEXT_UNIT" },
	{ "keyBattlePrevUnit", "STR_FPS_KEY_PREV_UNIT" }, { "keyBattleEndTurn", "STR_FPS_KEY_END_TURN" },
	{ "keyFps", "STR_FPS_KEY_COUNTER" }, { "keyQuickSave", "STR_FPS_KEY_QUICK_SAVE" }, { "keyQuickLoad", "STR_FPS_KEY_QUICK_LOAD" },
};
/// The start of the ids of the game's "centre on enemy" keys; the enemy's number follows (1 to 10).
const char *const EnemyKeyPrefix = "keyBattleCenterEnemy";

/// Labels for shared engine options and the 3D-specific names of existing bindings.
std::string optionLabelKey(const OptionInfo &option)
{
	const std::string &optionId = option.id();
	if (optionId == "battleEdgeScroll") return "STR_EDGE_SCROLL";
	if (optionId == "fpsCounter") return "STR_FPS_FRAME_COUNTER";
	if (optionId == "FPS") return "STR_FPS_FRAME_LIMIT";
	// One of the listed game keys?
	for (const auto &gameKey : GameKeys)
	{
		if (optionId == gameKey[0]) return gameKey[1];
	}
	if (optionId.compare(0, strlen(EnemyKeyPrefix), EnemyKeyPrefix) == 0) return "STR_FPS_KEY_ENEMY";
	return option.description();
}

/// Keep search and hover text identical. The full Battlescape tooltip wraps outside this tab.
std::string optionHelpKey(const OptionInfo &option)
{
	return option.id() == "battleEdgeScroll" ? "STR_FPS_EDGE_SCROLL_DESC" : optionLabelKey(option) + "_DESC";
}

// ---- Rows that set several settings (the owner's critical pass, 2026-11-24, "Merge") ----
// Each row is one setting's, and the settings folded into it have no row of their own (FirstPerson::isHiddenSetting).
// The row shows a choice made of them all and sets them all. "Off" leaves a folded one as it is where it does nothing
// then (so a preset's value of it survives a player's Off), and switches off one that works on its own.

/// The choices' names of each such row (in the order a left click goes round them).
const char *const akimboNames[] = { "STR_FPS_AKIMBO_CHOICE_OFF", "STR_FPS_AKIMBO_CHOICE_REALISTIC", "STR_FPS_AKIMBO_CHOICE_FULL", "STR_FPS_AKIMBO_1H_VOLLEY", "STR_FPS_AKIMBO_FULL_VOLLEY" };
const char *const goreNames[] = { "STR_FPS_GORE_OFF", "STR_FPS_GORE_BASIC", "STR_FPS_GORE_WATER", "STR_FPS_GORE_LENS", "STR_FPS_GORE_ALL" };
const char *const edgeNames[] = { "STR_DISABLED", "STR_TRIGGER_SCROLL", "STR_AUTO_SCROLL" };
const char *const tacticalMapNames[] = { "STR_FPS_TACTICAL_MAP_OFF", "STR_FPS_TACTICAL_MAP_3D", "STR_FPS_TACTICAL_MAP_BOTH" };
const char *const shotInfoNames[] = { "STR_FPS_SHOT_INFO_OFF", "STR_FPS_SHOT_INFO_BASIC", "STR_FPS_SHOT_INFO_COSTS", "STR_FPS_SHOT_INFO_DAMAGE", "STR_FPS_SHOT_INFO_FULL" };
const char *const alienTurnNames[] = { "STR_FPS_ALIEN_TURN_MAP", "STR_FPS_ALIEN_TURN_FREE", "STR_FPS_ALIEN_TURN_FACING_CHOICE" };
const char *const shadowNames[] = { "STR_FPS_SHADOWS_OFF", "STR_FPS_SHADOWS_ON", "STR_FPS_SHADOWS_SOFT", "STR_FPS_SHADOWS_LAMPS", "STR_FPS_SHADOWS_SOFT_LAMPS" };
const char *const seeThroughNames[] = { "STR_FPS_SEE_THROUGH_OFF", "STR_FPS_SEE_THROUGH_CROPS_CHOICE", "STR_FPS_SEE_THROUGH_ALL" };
const char *const flightCostNames[] = { "STR_FPS_FLIGHT_COST_RULES" }; // (then the time units, 0 to 24)
const char *const damageNumberNames[] = { "STR_FPS_DAMAGE_NUMBERS_OFF", "STR_FPS_DAMAGE_NUMBERS_ON", "STR_FPS_DAMAGE_NUMBERS_OVERKILL" };
const char *const blastNames[] = { "STR_FPS_BLAST_RADIUS_OFF", "STR_FPS_BLAST_RADIUS_RING", "STR_FPS_BLAST_RADIUS_BUBBLE" };
const char *const obliterationNames[] = { "STR_FPS_OBLITERATION_OFF", "STR_FPS_OBLITERATION_ON", "STR_FPS_OBLITERATION_OVERRIDE" };

/// The highest flight cost a level, in time units.
const int FlightCostMax = 24;

/**
 * Whether an option's row sets settings folded into it, and if so how many choices it has and which one the
 * settings make now.
 * @param id The row's option.
 * @param choices Set to the number of choices.
 * @return The choice now (0 ..), or -1 for a row of one setting.
 */
int foldedChoice(const std::string &id, int &choices)
{
	using namespace Options;
	if (id == "battleEdgeScroll")
	{
		choices = 3;
		return std::clamp(int(battleEdgeScroll), 0, choices - 1);
	}
	if (id == "fpsAkimbo")
	{
		// Profiles store Full as 1 and one-handed as 2. The menu presents the more restrictive mode first.
		choices = 5;
		const int mode = FirstPerson::akimboChoice();
		return mode == 0 ? 0 : (mode == 2 ? 1 : 2) + (fpsAkimboVolley ? 2 : 0);
	}
	if (id == "fpsObliterationGore")
	{
		choices = 5;
		return !fpsObliterationGore ? 0 : 1 + (fpsUnderwaterBlood ? 1 : 0) + (fpsObliterationLens ? 2 : 0);
	}
	if (id == "fpsTacticalMap") // Off, from the 3D view, from both views ("Tactical map from the isometric view")
	{
		choices = 3;
		return !fpsTacticalMap ? 0 : fpsTacticalMapIso ? 2 : 1;
	}
	if (id == "fpsCrosshairInfo") // Off, the basic info, with the costs ("Expanded crosshair info"), with the damage ("Shot damage"), both
	{
		choices = 5;
		return !fpsCrosshairInfo ? 0 : 1 + (fpsCrosshairCosts ? 1 : 0) + (fpsCrosshairDamage ? 2 : 0);
	}
	if (id == "fpsAlienTurn3D") // on the map, in 3D looking anywhere, in 3D as the soldier faces ("Alien turn: look as the soldier faces")
	{
		choices = 3;
		return !fpsAlienTurn3D ? 0 : fpsAlienTurnFacing ? 2 : 1;
	}
	if (id == "fpsShadows") // Off, On; and on the card: soft ("Soft sun shadows"), from the lamps too ("Shadows from every light"), both
	{
		choices = fpsRenderer == 1 ? 5 : 2;
		return !fpsShadows ? 0 : fpsRenderer != 1 ? 1 : 1 + (fpsSoftShadows ? 1 : 0) + (fpsAllLightShadows ? 2 : 0);
	}
	if (id == "fpsSeeThroughCrops") // Off, the crops, the crops and the corpses ("See-through corpses")
	{
		choices = 3;
		return !fpsSeeThroughCrops ? 0 : fpsSeeThroughCorpses ? 2 : 1;
	}
	if (id == "fpsDamageNumbers") // Off, On, with a killing blow's overkill ("fpsDamageOverkill": GitHub issue #262)
	{
		choices = 3;
		return !fpsDamageNumbers ? 0 : fpsDamageOverkill ? 2 : 1;
	}
	if (id == "fpsBlastRadius") // Off, a ring on the floor, a bubble of the reach ("fpsBlastBubble": GitHub issue #291)
	{
		choices = 3;
		return !fpsBlastRadius ? 0 : fpsBlastBubble ? 2 : 1;
	}
	if (id == "fpsObliteration") // the game's rules, the original games' too ("Universal obliteration"), in every mod ("Obliteration in every mod"): GitHub issue #310
	{
		choices = 3;
		return !fpsObliterationClassic ? 0 : fpsObliterationAllMods ? 2 : 1;
	}
	if (id == "fpsFlightCost") // the game's rules, or a cost for all ("Flight cost overrides rules"): 0 to 24 time units
	{
		choices = FlightCostMax + 2;
		return fpsFlightCostOverride ? 1 + std::clamp(fpsFlightCost, 0, FlightCostMax) : 0;
	}
	choices = 0;
	return -1;
}

/**
 * Sets the settings of a row with settings folded into it to one of its choices (see foldedChoice).
 * @param id The row's option.
 * @param choice The choice.
 */
void setFoldedChoice(const std::string &id, int choice)
{
	using namespace Options;
	if (id == "battleEdgeScroll")
	{
		battleEdgeScroll = static_cast<ScrollType>(choice);
	}
	else if (id == "fpsAkimbo")
	{
		fpsAkimbo = choice == 0 ? 0 : (choice % 2 == 1 ? 2 : 1);
		fpsAkimboVolley = choice >= 3;
		fpsDualWield = fpsAkimbo == 1;
		fpsAkimboRealistic = fpsAkimbo == 2;
	}
	else if (id == "fpsObliterationGore")
	{
		fpsObliterationGore = choice != 0;
		fpsUnderwaterBlood = choice == 2 || choice == 4;
		fpsObliterationLens = choice >= 3;
	}
	else if (id == "fpsTacticalMap")
	{
		fpsTacticalMap = choice > 0;
		fpsTacticalMapIso = choice == 2; // (off too with Off: the isometric view's map button goes by it alone)
	}
	else if (id == "fpsCrosshairInfo")
	{
		fpsCrosshairInfo = choice > 0;
		if (choice > 0)
		{
			fpsCrosshairCosts = choice == 2 || choice == 4;
			fpsCrosshairDamage = choice >= 3;
		}
	}
	else if (id == "fpsAlienTurn3D")
	{
		fpsAlienTurn3D = choice > 0;
		if (choice > 0) fpsAlienTurnFacing = choice == 2;
	}
	else if (id == "fpsShadows")
	{
		fpsShadows = choice > 0;
		if (choice > 0 && fpsRenderer == 1)
		{
			fpsSoftShadows = choice == 2 || choice == 4;
			fpsAllLightShadows = choice >= 3;
		}
	}
	else if (id == "fpsSeeThroughCrops")
	{
		fpsSeeThroughCrops = choice > 0;
		fpsSeeThroughCorpses = choice == 2; // (off too with Off: the corpses go by it alone)
	}
	else if (id == "fpsDamageNumbers")
	{
		fpsDamageNumbers = choice > 0;
		if (choice > 0) fpsDamageOverkill = choice == 2;
	}
	else if (id == "fpsBlastRadius")
	{
		fpsBlastRadius = choice > 0;
		if (choice > 0) fpsBlastBubble = choice == 2;
	}
	else if (id == "fpsObliteration")
	{
		fpsObliteration = true; // (the bursts of a mod's own overkill show with Off too, see fixHiddenSettings)
		fpsObliterationClassic = choice > 0;
		fpsObliterationAllMods = choice == 2;
	}
	else if (id == "fpsFlightCost")
	{
		fpsFlightCostOverride = choice > 0;
		if (choice > 0) fpsFlightCost = choice - 1;
	}
}

/// The settings folded into a row (see foldedChoice), for the presets to follow a change of any (see presetSwitchChanged).
std::vector<std::string> foldedInto(const std::string &id)
{
	if (id == "fpsTacticalMap") return { "fpsTacticalMapIso" };
	if (id == "fpsAkimbo") return { "fpsAkimboVolley" };
	if (id == "fpsObliterationGore") return { "fpsUnderwaterBlood", "fpsObliterationLens" };
	if (id == "fpsCrosshairInfo") return { "fpsCrosshairCosts", "fpsCrosshairDamage" };
	if (id == "fpsAlienTurn3D") return { "fpsAlienTurnFacing" };
	if (id == "fpsShadows") return { "fpsSoftShadows", "fpsAllLightShadows" };
	if (id == "fpsSeeThroughCrops") return { "fpsSeeThroughCorpses" };
	if (id == "fpsFlightCost") return { "fpsFlightCostOverride" };
	if (id == "fpsDamageNumbers") return { "fpsDamageOverkill" };
	if (id == "fpsBlastRadius") return { "fpsBlastBubble" };
	if (id == "fpsObliteration") return { "fpsObliterationClassic", "fpsObliterationAllMods" };
	return {};
}

}

/**
 * Creates the 3D View options tab: two sub-tabs (the settings and the key bindings) over one
 * list. It gathers the add-on's options (category STR_FIRST_PERSON), two of the game's own
 * settings that matter in 3D (the frame rate limit and the frame counter), and the game's keys
 * that work in 3D.
 * @param origin Game section that opened the options.
 */
OptionsFirstPersonState::OptionsFirstPersonState(OptionsOrigin origin) : OptionsBaseState(origin),
	_selectedKey(-1), _selKey(nullptr)
{
	FirstPerson::settleOptions(); // (the smoke's first value, from an older setting)
	// Show this tab's button pressed in the column of tabs.
	setCategory(_btnFirstPerson);

	// Same layout as the Controls and Advanced tabs: a row of sub-tab buttons over a scrolling
	// list (sizes and positions in pixels of the game's 320x200 screen, all centred on a bigger
	// one below). The Settings sub-tab is the one pressed at first.
	_btnSettings = new TextButton(66, 16, 94, 8);
	_btnControlsList = new TextButton(66, 16, 161, 8);
	_btnAdvanced = new TextButton(66, 16, 228, 8);
	_lstOptions = new TextList(200, 120, 94, 26);
	// The search line (see handle): over the sub-tab buttons while a search is on, its label, then what has been typed.
	_txtSearch = new Text(80, 16, 94, 8);
	_edtSearch = new TextEdit(this, 120, 16, 174, 8);
	_owner = _btnSettings;

	// Colours from the interface rules: the Controls menu's, or the battlescape's when the
	// options were opened in a battle.
	add(_btnSettings, "button", "controlsMenu");
	add(_btnControlsList, "button", "controlsMenu");
	add(_btnAdvanced, "button", "controlsMenu");
	if (origin != OPT_BATTLESCAPE)
	{
		add(_lstOptions, "optionLists", "controlsMenu");
	}
	else
	{
		add(_lstOptions, "optionLists", "battlescape");
	}
	add(_txtSearch);
	add(_edtSearch);
	centerAllSurfaces();

	// The three sub-tab buttons work as a group (one pressed at a time); pressing any one
	// refills the list.
	_btnSettings->setText(tr("STR_FPS_SETTINGS"));
	_btnSettings->setGroup(&_owner);
	_btnSettings->onMousePress((ActionHandler)&OptionsFirstPersonState::btnListPress, SDL_BUTTON_LEFT);

	_btnControlsList->setText(tr("STR_FPS_CONTROLS"));
	_btnControlsList->setGroup(&_owner);
	_btnControlsList->onMousePress((ActionHandler)&OptionsFirstPersonState::btnListPress, SDL_BUTTON_LEFT);

	_btnAdvanced->setText(tr("STR_FPS_ADVANCED"));
	_btnAdvanced->setGroup(&_owner);
	_btnAdvanced->onMousePress((ActionHandler)&OptionsFirstPersonState::btnListPress, SDL_BUTTON_LEFT);

	// The list: names on the left (152 pixels wide), values right-aligned on the right (48
	// pixels). Clicks change values, key presses rebind keys, and hovering a row shows its
	// description in the tooltip line.
	_lstOptions->setColumns(2, 152, 48);
	_lstOptions->setAlign(ALIGN_RIGHT, 1);
	_lstOptions->setWordWrap(true);
	_lstOptions->setSelectable(true);
	_lstOptions->setBackground(_window);
	_lstOptions->onMouseClick((ActionHandler)&OptionsFirstPersonState::lstOptionsClick, 0);
	_lstOptions->onKeyboardPress((ActionHandler)&OptionsFirstPersonState::lstOptionsKeyPress);
	_lstOptions->onMouseOver((ActionHandler)&OptionsFirstPersonState::lstOptionsMouseOver);
	_lstOptions->onMouseOut((ActionHandler)&OptionsFirstPersonState::lstOptionsMouseOut);
	_lstOptions->setFocus(true);

	// A key binding waiting for its new key is shown in the scrollbar's colour.
	_colorSel = _lstOptions->getSecondaryColor(); // (the headings' gold: the scrollbar's colour was the text's here, a key waiting looked like any other)
	_colorNormal = _lstOptions->getColor();

	// The search line in the buttons' big font, its label in the headings' colour (see init) and what's typed in the rows',
	// right after the label; hidden till a search starts. (The list stays where it is: the tests read its rows there.)
	_txtSearch->setBig();
	_txtSearch->setColor(_colorSel);
	_txtSearch->setText(tr("STR_FPS_SEARCH"));
	_txtSearch->setVisible(false);
	_edtSearch->setX(_txtSearch->getX() + _txtSearch->getTextWidth() + 6);
	_edtSearch->setBig();
	_edtSearch->setColor(_colorNormal);
	_edtSearch->onChange((ActionHandler)&OptionsFirstPersonState::edtSearchChange);
	_edtSearch->setVisible(false);

	// Gather the add-on's options with a label (the switches and numbers as settings, the rest
	// as keys), and two of the game's own settings: its frame rate limit (for fast screens) and
	// its frame counter (F7, handy in 3D), with the graphics (both hidden now: the game's General
	// tab and F7 have them).
	// (Not the settings the tab leaves out since the owner's critical pass: FirstPerson::isHiddenSetting.)
	std::vector<OptionInfo> gathered;
	for (const auto &option : Options::getOptionInfo())
	{
		if (option.type() != OPTION_KEY && FirstPerson::isHiddenSetting(option.id()))
		{
			continue;
		}
		if (option.category() == "STR_FIRST_PERSON" && !option.description().empty())
		{
			(option.type() == OPTION_KEY ? _keys : gathered).push_back(option);
		}
		else if (option.id() == "battleEdgeScroll" || option.id() == "fpsCounter" || (option.id() == "FPS" && option.type() == OPTION_INT))
		{
			gathered.push_back(option);
		}
	}
	// The first page (sub-tab Settings; GitHub issue #164: the presets, the renderer and a few most used settings,
	// all the rest under Advanced): the two presets, the renderer, the render scale (the one number to turn for
	// speed on a graphics card), two settings players commonly change (the shot's preview, realistic hitboxes),
	// and what goes by the hand and the habit, which no preset can know. ("Voxel units" was here too: it is
	// experimental, under Advanced only, the very last, the owner's word.)
	for (const char *id : { "fpsPreset", "fpsRenderer", "fpsGraphicsDetail", "fpsRenderScale", "fpsTrajectory", "fpsSpriteHitboxes", "fpsMouseSensitivity", "battleEdgeScroll", "fpsController", "fpsControllerHints", "fpsSoldierReadiness", "fpsStartInFirstPerson", "fpsGameOptions" })
	{
		for (const OptionInfo &option : gathered)
		{
			if (option.id() == id) _basics.push_back(option);
		}
	}
	// Advanced: every setting but the two presets, under its section (a player's report, GitHub issue #27: "these
	// could probably be separated into sections"); any setting not placed here goes under a heading of its own. The
	// sections are listed by the alphabet, and so are the settings in each, by the names shown (the owner: "in their
	// own logical groups and alphabetical"): a setting is found by its name, not by where it happened to be added.
	// But the cheats come after them all, and after those the experimental settings, the very last (the owner: "move
	// cheats to the bottom and experimental voxel models under it to be very last").
	static const struct { const char *heading; std::vector<const char*> ids; } sections[] = {
		{ "STR_FPS_SECTION_CONTROLLER", { "fpsController", "fpsControllerProfile", "fpsControllerHints", "fpsControllerDeadzone", "fpsControllerPointerSpeed", "fpsControllerLookSpeed", "fpsControllerInvertY", "fpsControllerGyro", "fpsControllerGyroSpeed" } },
		{ "STR_FPS_SECTION_VIEW", { "fpsSoldierPreview", "fpsMapCamera", "fpsMinimap", "fpsMinimapRange", "fpsMinimapAlerts", "fpsMinimapStyle", "fpsMinimapOrientation", "fpsMinimapTrail",
			"fpsTacticalMap", "fpsTacticalMapIso", "fpsMapWheelLevels", "fpsCameraEyes", "fpsCameraArtifacts", "fpsMouseSensitivity", "fpsInvertMouse", "fpsFieldOfView",
			"fpsStartInFirstPerson", "fpsAlienTurn3D", "fpsAlienTurnCameras", "fpsAlienTurnFacing", "fpsFallenSoldierCamera", "fpsEyeLower", "fpsHeadBob" } },
		{ "STR_FPS_SECTION_MOVEMENT", { "fpsTurnCost", "fpsSidestepFaceView", "fpsMovement", "fpsWalkSpeed", "fpsFlightCost", "fpsFlightCostOverride", "fpsVault",
			"fpsFalling", "fpsSafeLanding", "fpsFallDamage", "fpsFallWhenFlightStops", "fpsRightClickDoors" } },
		{ "STR_FPS_SECTION_COMBAT", { "fpsFaithfulTargeting", "fpsRecoil", "fpsAkimbo", "fpsAkimboVolley", "fpsLeanShots", "fpsThrowing", "fpsLean", "fpsMeleeTerrain",
			"fpsMeleeFloors", "fpsAimExact", "fpsCloseEyeShots", "fpsTrajectory", "fpsConfirmFire", "fpsForceArcing", "fpsForceBlocked", "fpsPelletsInFlight",
			"fpsEachPellet", "fpsInstantChains", "fpsSpriteHitboxes", "fpsQuickDeaths", "fpsLiveScanner", "fpsAutoEquipGunsFirst", "fpsObliteration", "fpsObliterationClassic", "fpsObliterationAllMods" } },
		{ "STR_FPS_SECTION_GRAPHICS", { "fpsSmoothLighting", "fpsHaze", "fpsUnseenTerrain", "fpsViewDistance", "fpsFogOfWar", "fpsWallPaint", "fpsSmoke", "fpsSmokeOpacity",
			"fpsNightSmokeOpacity", "fpsViewModel", "fpsLaserGlow", "fpsSpriteUpscale", "fpsUnitSize", "fpsMuzzleFlash", "fpsFlashlightReach", "fpsHitFlash", "fpsObliterationGore", "fpsObliterationLens", "fpsBloodTrails", "fpsUnderwaterBlood", "fpsWaterWarble", "fpsSmoothFire", "fpsScreenShake", "fpsNightVisionUnits", "fpsParticles", "fpsUfoLights",
			"fpsGhostParts", "fpsGhostOpacity", "fpsGhostOpenDoors", "fpsLiftBeams", "fpsSeeThroughCrops", "fpsSeeThroughCorpses", "fpsDiscreetEdge" } },
		{ "STR_FPS_SECTION_HUD", { "fpsCrosshair", "fpsCrosshairInfo", "fpsCrosshairCosts", "fpsCrosshairDamage", "fpsRangefinder", "fpsAccuracyLine", "fpsFriendlyFireWarning", "fpsBlastRadius", "fpsObstacleFlash", "fpsUnitNames", "fpsStatBars", "fpsCraftIcons",
			"fpsHitboxes", "fpsGlowingOutlines", "fpsHudIcons", "fpsDownedIcons", "fpsFacingIcons", "fpsEnemyMarkers", "fpsWoundedMarkers", "fpsDamageNumbers", "fpsDamageOverkill", "fpsHitLogDetail", "fpsKillFeed",
			"fpsIncomingFire", "fpsNearMissIndicator", "fpsCompass", "fpsCompassCosts", "fpsMiddleClickIdentify" } },
		{ "STR_FPS_SECTION_SOUND", { "fpsCombatMusic", "fpsHitSounds", "fpsAmbientSounds", "fpsBurstSoundFreeze" } },
		{ "STR_FPS_SECTION_CHEATS", { "fpsDoomMode", "fpsDoomIdkfa", "fpsDoomIddqd", "fpsDoomIdclip", "fpsDoomPrimeOnThrow", "fpsDoomFreeGrenades", "fpsDoomGrenadeFuse", "fpsFeedNative", "fpsFeedMiniHud", "fpsCommandFeed" } },
		{ "STR_FPS_SECTION_EXPERIMENTAL", { "fpsVoxelUnits", "fpsIso", "fpsIsoArt", "fpsIsoResolution", "fpsIsoEffects", "fpsIsoFlight", "fpsIsoSmoothFocus", "fpsIsoShotCamera", "fpsIsoWeather", "fpsIsoFlashlight", "fpsIsoLaser", "fpsIsoArcs", "fpsIsoAim", "fpsIsoEmptyCursor", "fpsIsoSmooth" } }, // (3DIso, research: experimental, the owner's word)
		{ "STR_FPS_SECTION_VR", { "fpsVrMode", "fpsVrEyeSize", "fpsVrWeapon", "fpsVrTurning", "fpsVrLaser", "fpsVrSmoothing", "fpsVrFoveation" } },
		{ "STR_FPS_SECTION_GPU", { "fpsViewResolution", "fpsHudScale", "fpsRenderScale", "fpsPixelSize", "fpsShadows", "fpsSupersampling", "fpsSoftShadows", "fpsAllLightShadows", "fpsAmbientOcclusion",
			"fpsTrueColor", "fpsSmoothLight", "fpsColoredLights", "fpsReflections", "fpsLiquidScreens", "fpsLightShafts", "fpsSurfaceRelief", "fpsMetallic", "fpsVrCardEyes", "FPS", "fpsCounter" } },
	};
	struct Section { std::string heading, name; std::vector<OptionInfo> options; };
	std::vector<Section> sorted;
	std::vector<bool> placed(gathered.size(), false);
	for (size_t index = 0; index < gathered.size(); ++index)
	{
		// (the first page's alone; the renderer too, so it is seen in one place only: the owner, after a player took the two
		// rows for two renderers, GitHub issue #288)
		placed[index] = gathered[index].id() == "fpsPreset" || gathered[index].id() == "fpsGraphicsDetail" || gathered[index].id() == "fpsGameOptions"
			|| gathered[index].id() == "fpsRenderer" || gathered[index].id() == "fpsSoldierReadiness" || gathered[index].id() == "battleEdgeScroll";
	}
	for (const auto &section : sections)
	{
		sorted.push_back({ section.heading, std::string(tr(section.heading)), {} });
		for (const char *id : section.ids)
		{
			for (size_t index = 0; index < gathered.size(); ++index)
			{
				if (!placed[index] && gathered[index].id() == id)
				{
					placed[index] = true;
					sorted.back().options.push_back(gathered[index]);
				}
			}
		}
	}
	Section other = { "STR_FPS_SECTION_OTHER", std::string(tr("STR_FPS_SECTION_OTHER")), {} };
	for (size_t index = 0; index < gathered.size(); ++index)
	{
		if (!placed[index]) other.options.push_back(gathered[index]);
	}
	const auto last = [](const Section &section) { return section.heading == "STR_FPS_SECTION_CHEATS" ? 1 : section.heading == "STR_FPS_SECTION_EXPERIMENTAL" ? 2 : 0; };
	std::sort(sorted.begin(), sorted.end(), [&last](const Section &one, const Section &two) { return last(one) != last(two) ? last(one) < last(two) : one.name < two.name; });
	if (!other.options.empty()) sorted.insert(std::find_if(sorted.begin(), sorted.end(), [&last](const Section &section) { return last(section) > 0; }), other);
	// The debug setting Live command feed is the last of the cheats, whatever its name (the owner: "move the command feed
	// option from experimental to cheats - last item").
	const auto debugLast = [](const OptionInfo &option) { return option.id() == "fpsCommandFeed" ? 1 : 0; };
	for (Section &section : sorted)
	{
		// (a section none of whose settings is listed here has no heading either: VR on a desktop, whose settings are all
		// the Meta Quest build's; the owner: "Complete VR section along with VR should be hidden in non-VR targets")
		if (section.options.empty()) continue;
		std::stable_sort(section.options.begin(), section.options.end(), [this, &debugLast](const OptionInfo &one, const OptionInfo &two)
			{ return debugLast(one) != debugLast(two) ? debugLast(one) < debugLast(two) : label(one) < label(two); });
		_settingHeadings.push_back({ _settings.size(), section.heading });
		_settings.insert(_settings.end(), section.options.begin(), section.options.end());
	}
	// 3DIso's keys (research) after the 3D view's own, under a heading of their own (the owner's word).
	std::stable_partition(_keys.begin(), _keys.end(), [](const OptionInfo &option) { return option.id().rfind("keyFpsIso", 0) != 0; });
	_isoKeys = std::find_if(_keys.begin(), _keys.end(), [](const OptionInfo &option) { return option.id().rfind("keyFpsIso", 0) == 0; }) - _keys.begin();
	// After our own keys come the game's keys that work in 3D, in the order of GameKeys and
	// then the ten enemy keys.
	_ownKeys = _keys.size();
	std::vector<std::string> gameKeyIds;
	for (const auto &gameKey : GameKeys) gameKeyIds.push_back(gameKey[0]);
	for (int enemyNumber = 1; enemyNumber <= 10; ++enemyNumber) gameKeyIds.push_back(EnemyKeyPrefix + std::to_string(enemyNumber));
	for (const std::string &keyId : gameKeyIds)
	{
		for (const auto &option : Options::getOptionInfo())
		{
			if (option.id() == keyId && option.type() == OPTION_KEY) _keys.push_back(option);
		}
	}
	// The search's pool: every row of the three sub-tabs once (the first page's own, then Advanced's, then the keys), each
	// with the heading it has there (the first page's own and the 3D view's own keys under headings of their own).
	for (const OptionInfo &option : _basics)
	{
		if (std::none_of(_settings.begin(), _settings.end(), [&option](const OptionInfo &setting) { return setting.id() == option.id(); }))
		{
			_searchPool.push_back({ option, "STR_FPS_SEARCH_FIRST_PAGE" });
		}
	}
	for (size_t index = 0; index < _settings.size(); ++index)
	{
		std::string heading = "STR_FPS_ADVANCED";
		for (const auto &settingHeading : _settingHeadings)
		{
			if (settingHeading.first <= index) heading = settingHeading.second;
		}
		_searchPool.push_back({ _settings[index], heading });
	}
	for (size_t index = 0; index < _keys.size(); ++index)
	{
		_searchPool.push_back({ _keys[index], index >= _ownKeys ? "STR_FPS_GAME_KEYS" : index >= _isoKeys ? "STR_FPS_SECTION_ISO" : "STR_FPS_SEARCH_OWN_KEYS" });
	}
}

/**
 * Cleans up the tab. There is nothing of its own to free: the state deletes the surfaces it
 * was given.
 */
OptionsFirstPersonState::~OptionsFirstPersonState()
{
}

/**
 * Fills the list each time the tab comes up, after the base state's own setup.
 */
void OptionsFirstPersonState::init()
{
	OptionsBaseState::init();
	// A description's warning (its part after {ALT}: "Takes some time!") in a colour of its own in a battle too: the
	// battle's colours give the description's two parts one colour, and a warning read as the rest of the sentence
	// (the owner, of Surface relief: "add a warning different colour"). The headings' gold.
	if (_origin == OPT_BATTLESCAPE) _txtTooltip->setSecondaryColor(_colorSel);
	// (the battle's colours give every text one colour, its big font dark on the window's picture: the search line in the
	// headings' gold there, what's typed too)
	_txtSearch->setColor(_colorSel);
	if (_origin == OPT_BATTLESCAPE) _edtSearch->setColor(_colorSel);
	updateList();
	_txtTooltip->setText(tr("STR_FPS_SEARCH_HINT")); // (till the mouse is on a row)
}

/**
 * Gives the name shown for an option: our labels for the game's two settings and its keys,
 * the option's own description for ours.
 * @param option The option.
 * @return The translated name.
 */
std::string OptionsFirstPersonState::label(const OptionInfo &option) const
{
	const std::string key = optionLabelKey(option);
	if (key == "STR_FPS_KEY_ENEMY")
	{
		return std::string(tr(key).arg(std::stoi(option.id().substr(strlen(EnemyKeyPrefix)))));
	}
	return tr(key);
}

/**
 * Gives the text for an option's current value: YES or NO for a switch, the number (or its
 * name, for a choice such as particles or sprite upscaling, and an unlimited frame rate) for a
 * number, the key's name for a key.
 * @param option The option.
 * @return The text for the value column.
 */
std::string OptionsFirstPersonState::valueText(const OptionInfo &option) const
{
	// A row with settings folded into it: its choice's name (the flight cost's, past the rules, in time units).
	int choices = 0;
	const int choice = foldedChoice(option.id(), choices);
	if (choice >= 0)
	{
		if (option.id() == "battleEdgeScroll") return tr(edgeNames[choice]);
		if (option.id() == "fpsAkimbo") return tr(akimboNames[choice]);
		if (option.id() == "fpsObliterationGore") return tr(goreNames[choice]);
		if (option.id() == "fpsFlightCost") return choice == 0 ? std::string(tr(flightCostNames[0])) : std::to_string(choice - 1);
		const char *const *names = option.id() == "fpsTacticalMap" ? tacticalMapNames : option.id() == "fpsCrosshairInfo" ? shotInfoNames
			: option.id() == "fpsAlienTurn3D" ? alienTurnNames : option.id() == "fpsShadows" ? shadowNames : option.id() == "fpsDamageNumbers" ? damageNumberNames : option.id() == "fpsBlastRadius" ? blastNames : option.id() == "fpsObliteration" ? obliterationNames : seeThroughNames;
		return std::string(tr(names[choice]));
	}
	switch (option.type())
	{
	case OPTION_BOOL:
		// The game's own options set to the recommended ones: a thing to do, not a switch.
		if (option.id() == "fpsGameOptions")
		{
			return tr("STR_FPS_REVIEW_OPEN");
		}
		// Faithful targeting shows as "FPS-style shooting (easier)": YES when it's off.
		if (option.id() == "fpsFaithfulTargeting")
		{
			return !*option.asBool() ? std::string(tr("STR_YES")) : std::string(tr("STR_NO"));
		}
		return *option.asBool() ? std::string(tr("STR_YES")) : std::string(tr("STR_NO"));
	case OPTION_INT:
		if (option.id() == "fpsControllerProfile")
		{
			static const char *const names[] = { "STR_FPS_PAD_AUTO", "STR_FPS_PAD_STANDARD", "STR_FPS_PAD_DECK" };
			return std::string(tr(names[std::clamp(*option.asInt(), 0, 2)]));
		}
		// Sprite upscaling is a choice of four, shown by name.
		if (option.id() == "fpsSpriteUpscale")
		{
			static const char *const upscaleNames[] = { "STR_FPS_UPSCALE_OFF", "STR_FPS_UPSCALE_SMOOTH", "STR_FPS_UPSCALE_DETAIL", "STR_FPS_UPSCALE_FINEST" };
			return std::string(tr(upscaleNames[std::clamp(*option.asInt(), 0, 3)]));
		}
		// Particles are a choice of three, shown by name.
		if (option.id() == "fpsParticles")
		{
			static const char *const particleNames[] = { "STR_FPS_PARTICLES_OFF", "STR_FPS_PARTICLES_EFFECTS", "STR_FPS_PARTICLES_ALL" };
			return std::string(tr(particleNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The distance haze is a choice of three, shown by name.
		if (option.id() == "fpsHaze")
		{
			static const char *const hazeNames[] = { "STR_FPS_HAZE_NORMAL", "STR_FPS_HAZE_LIGHT", "STR_FPS_HAZE_CLEAR" };
			return std::string(tr(hazeNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// Unseen terrain is a choice of three, shown by name.
		if (option.id() == "fpsUnseenTerrain")
		{
			static const char *const unseenNames[] = { "STR_FPS_UNSEEN_MIST", "STR_FPS_UNSEEN_FOG", "STR_FPS_UNSEEN_VISIBLE" };
			return std::string(tr(unseenNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The fog of war in 3D is a choice of two, shown by name.
		if (option.id() == "fpsFogOfWar")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_FOG_OF_WAR_MAP" : "STR_FPS_FOG_OF_WAR_OFF"));
		}
		// The 3D view's resolution: HUD, the battlescape's, 2 to 4 times it, or the display's.
		if (option.id() == "fpsViewResolution")
		{
			const int resolution = *option.asInt();
			if (resolution >= FirstPerson::ViewResolution2x && resolution <= FirstPerson::ViewResolution4x)
			{
				return std::string(tr("STR_FPS_VIEW_RESOLUTION_TIMES").arg(resolution - FirstPerson::ViewResolution2x + 2));
			}
			static const char *const resolutionNames[] = { "STR_FPS_VIEW_RESOLUTION_HUD", "STR_FPS_VIEW_RESOLUTION_BATTLESCAPE", "STR_FPS_VIEW_RESOLUTION_DISPLAY" };
			return std::string(tr(resolutionNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The HUD's scale: Auto, or the times it is magnified.
		if (option.id() == "fpsHudScale")
		{
			const int scale = std::clamp(*option.asInt(), 0, 4);
			return scale == 0 ? std::string(tr("STR_FPS_HUD_SCALE_AUTO")) : "x" + std::to_string(scale);
		}
		// The render scale: Auto, or the percent.
		if (option.id() == "fpsRenderScale")
		{
			return *option.asInt() == 0 ? std::string(tr("STR_FPS_RENDER_SCALE_AUTO")) : std::to_string(std::clamp(*option.asInt(), 50, 100)) + "%";
		}
		// Supersampling: off, or the rays a pixel.
		if (option.id() == "fpsSupersampling")
		{
			const int level = std::clamp(*option.asInt(), 0, 2);
			return level == 0 ? std::string(tr("STR_FPS_SUPERSAMPLING_OFF")) : level == 1 ? "x2" : "x4";
		}
		// 3DIso's art and resolution (research): choices of two, shown by name.
		if (option.id() == "fpsIsoArt")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_ISO_ART_ORIGINAL" : "STR_FPS_ISO_ART_3D"));
		}
		if (option.id() == "fpsIsoFlashlight")
		{
			static const char *const flashlightNames[] = { "STR_FPS_ISO_FLASHLIGHT_OFF", "STR_FPS_ISO_FLASHLIGHT_SOLDIER", "STR_FPS_ISO_FLASHLIGHT_CURSOR" };
			return std::string(tr(flashlightNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		if (option.id() == "fpsIsoFlight")
		{
			static const char *const flightNames[] = { "STR_FPS_ISO_FLIGHT_OFF", "STR_FPS_ISO_FLIGHT_QUICK", "STR_FPS_ISO_FLIGHT_SMOOTH" };
			return std::string(tr(flightNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		if (option.id() == "fpsIsoAim")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_ISO_AIM_EXACT" : "STR_FPS_ISO_AIM_CLASSIC"));
		}
		if (option.id() == "fpsIsoResolution")
		{
			// (the map's size, 2 to 4 times it, or the display's: 1, kept from when there were two)
			const int resolution = *option.asInt();
			if (resolution >= 2) return std::string(tr("STR_FPS_ISO_RESOLUTION_TIMES").arg(std::min(resolution, 4)));
			return std::string(tr(resolution == 1 ? "STR_FPS_ISO_RESOLUTION_DISPLAY" : "STR_FPS_ISO_RESOLUTION_MAP"));
		}
		// The surface relief is a choice of three, shown by name.
		if (option.id() == "fpsSurfaceRelief")
		{
			static const char *const reliefNames[] = { "STR_FPS_SURFACE_RELIEF_OFF", "STR_FPS_SURFACE_RELIEF_SUBTLE", "STR_FPS_SURFACE_RELIEF_STRONG" };
			return std::string(tr(reliefNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// Metallic surfaces: off or on (an older profile's Sheen, 1, and Mirror, 2, are both on).
		if (option.id() == "fpsMetallic")
		{
			return std::string(tr(*option.asInt() > 0 ? "STR_FPS_METALLIC_ON" : "STR_FPS_METALLIC_OFF"));
		}
		// The renderer is a choice of two, shown by name.
		if (option.id() == "fpsRenderer")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_RENDERER_GPU" : "STR_FPS_RENDERER_CPU"));
		}
		// Wall paint is a choice of three, shown by name.
		if (option.id() == "fpsWallPaint")
		{
			static const char *const paintNames[] = { "STR_FPS_WALL_PAINT_ART", "STR_FPS_WALL_PAINT_OUTSIDE", "STR_FPS_WALL_PAINT_ROOMS" };
			return std::string(tr(paintNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The unit size is a percentage.
		if (option.id() == "fpsUnitSize")
		{
			return std::to_string(*option.asInt()) + "%";
		}
		// The stat bars are a choice of three, shown by name.
		if (option.id() == "fpsStatBars")
		{
			static const char *const statBarNames[] = { "STR_FPS_STAT_BARS_GAME", "STR_FPS_STAT_BARS_SCALED", "STR_FPS_STAT_BARS_PERCENT" };
			return std::string(tr(statBarNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// Hitboxes are a choice of four, shown by name (Aimed at, 3, came last).
		if (option.id() == "fpsHitboxes")
		{
			static const char *const hitboxNames[] = { "STR_FPS_HITBOXES_OFF", "STR_FPS_HITBOXES_BLINK", "STR_FPS_HITBOXES_ALWAYS", "STR_FPS_HITBOXES_AIMED" };
			return std::string(tr(hitboxNames[std::clamp(*option.asInt(), 0, 3)]));
		}
		// The smoke is a choice of two, shown by name.
		if (option.id() == "fpsSmoke")
		{
			return std::string(tr(FirstPerson::smokeMode() == 1 ? "STR_FPS_SMOKE_ORIGINAL" : "STR_FPS_SMOKE_MODERN"));
		}
		// The parts without shape are a choice of three, shown by name.
		if (option.id() == "fpsGhostParts")
		{
			static const char *const ghostNames[] = { "STR_FPS_GHOST_PARTS_OFF", "STR_FPS_GHOST_PARTS_LIFTS", "STR_FPS_GHOST_PARTS_ALL" };
			return std::string(tr(ghostNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The parts without shape's opacity, and the see-through smoke's, are percentages.
		if (option.id() == "fpsGhostOpacity" || option.id() == "fpsSmokeOpacity" || option.id() == "fpsNightSmokeOpacity")
		{
			return std::to_string(*option.asInt()) + "%";
		}
		// The enemy markers' colours are a choice of three, shown by name.
		if (option.id() == "fpsEnemyMarkers")
		{
			static const char *const markerNames[] = { "STR_FPS_ENEMY_MARKERS_RED", "STR_FPS_ENEMY_MARKERS_MAP", "STR_FPS_ENEMY_MARKERS_LINE" };
			return std::string(tr(markerNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The markers over our own wounded are off or on, shown by name.
		if (option.id() == "fpsWoundedMarkers")
		{
			static const char *const woundedNames[] = { "STR_FPS_WOUNDED_MARKERS_OFF", "STR_FPS_WOUNDED_MARKERS_ON" };
			return std::string(tr(woundedNames[std::clamp(*option.asInt(), 0, 1)]));
		}
		// The downed units' icons are a choice of three, shown by name.
		if (option.id() == "fpsHudIcons")
		{
			static const char *const styles[] = { "STR_FPS_ICONS_RESPECTIVE", "STR_FPS_ICONS_OXCE", "STR_FPS_ICONS_3D" };
			return std::string(tr(styles[std::clamp(*option.asInt(), 0, 2)]));
		}
		if (option.id() == "fpsDownedIcons")
		{
			static const char *const iconNames[] = { "STR_FPS_DOWNED_ICONS_OFF", "STR_FPS_DOWNED_ICONS_CROSSHAIR", "STR_FPS_DOWNED_ICONS_ALWAYS" };
			return std::string(tr(iconNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The ambient sounds are a choice of three, shown by name.
		if (option.id() == "fpsAmbientSounds")
		{
			static const char *const ambientNames[] = { "STR_FPS_AMBIENT_SOUNDS_OFF", "STR_FPS_AMBIENT_SOUNDS_QUIET", "STR_FPS_AMBIENT_SOUNDS_ON" };
			return std::string(tr(ambientNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		if (option.id() == "fpsMinimapRange")
		{
			static const char *const labels[] = { "STR_FPS_AUTO", "STR_FPS_RANGE_CLOSE", "STR_FPS_RANGE_MEDIUM", "STR_FPS_RANGE_WIDE" };
			return std::string(tr(labels[std::clamp(*option.asInt(), 0, 3)]));
		}
		if (option.id() == "fpsMinimapStyle")
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_MINIMAP_ISO" : "STR_FPS_MINIMAP_TOP"));
		if (option.id() == "fpsMinimapOrientation")
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_MINIMAP_VIEW" :
				Options::fpsMinimapStyle == 1 ? "STR_FPS_MINIMAP_FIXED" : "STR_FPS_MINIMAP_NORTH"));
		if (option.id() == "fpsMapCamera" || option.id() == "fpsMinimap")
		{
			if (option.id() == "fpsMapCamera" && *option.asInt() == MapCameraMini)
				return std::string(tr("STR_FPS_MAP_CAMERA_MINI"));
			static const char *const sizeNames[] = { "STR_FPS_MAP_CAMERA_OFF", "STR_FPS_MAP_CAMERA_SMALL", "STR_FPS_MAP_CAMERA_MEDIUM", "STR_FPS_MAP_CAMERA_LARGE" };
			return std::string(tr(sizeNames[std::clamp(*option.asInt(), 0, 3)]));
		}
		// The cameras' artifacts are a choice of three, shown by name.
		if (option.id() == "fpsCameraArtifacts")
		{
			static const char *const artifactNames[] = { "STR_FPS_CAMERA_ARTIFACTS_NORMAL", "STR_FPS_CAMERA_ARTIFACTS_LIGHT", "STR_FPS_CAMERA_ARTIFACTS_NONE" };
			return std::string(tr(artifactNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The trajectory is a choice of three, shown by name.
		if (option.id() == "fpsTrajectory")
		{
			static const char *const trajectoryNames[] = { "STR_FPS_TRAJECTORY_OFF", "STR_FPS_TRAJECTORY_ARCS", "STR_FPS_TRAJECTORY_ALL" };
			return std::string(tr(trajectoryNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The presets, shown by name (Custom after the last of each).
		if (option.id() == "fpsPreset")
		{
			static const char *const presetNames[] = { "STR_FPS_PRESET_FAITHFUL", "STR_FPS_PRESET_EXTENDED", "STR_FPS_PRESET_TACTICUS", "STR_FPS_PRESET_XMBL", "STR_FPS_PRESET_FULLQOL",
				"STR_FPS_PRESET_FPS", "STR_FPS_PRESET_CUSTOM" };
			return std::string(tr(presetNames[std::clamp(*option.asInt(), 0, 6)]));
		}
		if (option.id() == "fpsGraphicsDetail")
		{
			static const char *const detailNames[] = { "STR_FPS_GRAPHICS_DETAIL_LOW", "STR_FPS_GRAPHICS_DETAIL_MEDIUM", "STR_FPS_GRAPHICS_DETAIL_HIGH", "STR_FPS_PRESET_CUSTOM" };
			return std::string(tr(detailNames[std::clamp(*option.asInt(), 0, 3)]));
		}
		// Leaning out is a choice of three, shown by name.
		if (option.id() == "fpsLean")
		{
			static const char *const leanNames[] = { "STR_FPS_LEAN_OFF", "STR_FPS_LEAN_PEEK", "STR_FPS_LEAN_TILT" };
			return std::string(tr(leanNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// The flashlight is a choice of two, shown by name.
		if (option.id() == "fpsFlashlightReach")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_FLASHLIGHT_FAR" : "STR_FPS_FLASHLIGHT_BEAM"));
		}
		// The rangefinder is a choice of three, shown by name.
		if (option.id() == "fpsRangefinder")
		{
			static const char *const rangeNames[] = { "STR_FPS_RANGEFINDER_OFF", "STR_FPS_RANGEFINDER_DIGITAL", "STR_FPS_RANGEFINDER_ANALOGUE" };
			return std::string(tr(rangeNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// Throwing is a choice of two, shown by name.
		if (option.id() == "fpsThrowing")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_THROWING_MODERN" : "STR_FPS_THROWING_CLASSIC"));
		}
		// Movement is a choice of two, shown by name.
		if (option.id() == "fpsMovement")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_MOVEMENT_TILES" : "STR_FPS_MOVEMENT_FREE"));
		}
		// VR mode is a choice of three, shown by name.
		if (option.id() == "fpsVrMode")
		{
			static const char *const vrModeNames[] = { "STR_FPS_VR_MODE_OFF", "STR_FPS_VR_MODE_ON", "STR_FPS_VR_MODE_PREVIEW" };
			return std::string(tr(vrModeNames[std::clamp(*option.asInt(), 0, 2)]));
		}
		// VR turning is a choice of two, shown by name.
		if (option.id() == "fpsVrTurning")
		{
			return std::string(tr(*option.asInt() == 1 ? "STR_FPS_VR_TURNING_SNAP" : "STR_FPS_VR_TURNING_SMOOTH"));
		}
		// VR foveation is a choice of three, shown by name.
		if (option.id() == "fpsVrFoveation")
		{
			return std::string(tr(*option.asInt() == 2 ? "STR_FPS_VR_FOVEATION_STRONG" : *option.asInt() == 1 ? "STR_FPS_VR_FOVEATION_LIGHT" : "STR_FPS_VR_FOVEATION_OFF"));
		}
		// The VR eye size is a choice of five, shown as the pixels of each eye's picture.
		if (option.id() == "fpsVrEyeSize")
		{
			int eyeWidth, eyeHeight;
			FirstPerson::vrEyeSize(*option.asInt(), eyeWidth, eyeHeight);
			return std::to_string(eyeWidth) + "x" + std::to_string(eyeHeight);
		}
		// A pixel size of 0 is Auto (see AutoPixelMaxWidth).
		if (option.id() == "fpsPixelSize" && *option.asInt() == 0)
		{
			return std::string(tr("STR_FPS_AUTO"));
		}
		// A frame rate limit of 0 means no limit.
		return option.id() == "FPS" && *option.asInt() == 0 ? std::string(tr("STR_FPS_UNLIMITED")) : std::to_string(*option.asInt());
	case OPTION_KEY:
		return keyName(*option.asKey());
	default:
		return "";
	}
}

/**
 * Lists the settings or the key bindings, depending on the sub-tab, under their headings: the
 * settings' sections, and in the key bindings one between our own keys and the game's keys that
 * work in 3D. Which option each row shows is noted (see getEntry). Any key waiting to be rebound
 * is forgotten.
 */
namespace
{
/// 3DIso's free camera's mouse controls, under 3DIso's keys (the owner's word): what each does, information only, as the
/// mouse's buttons are no keys to choose; each row's name, its control and its description (the name with _DESC). A row's
/// mark in _rowOptions is -2 less its number here (see OptionsFirstPersonState::updateList).
const char *const IsoMouseRows[][2] = {
	{ "STR_FPS_ISO_MOUSE_TURN", "STR_FPS_ISO_MOUSE_RIGHT_DRAG" },
	{ "STR_FPS_ISO_MOUSE_MOVE", "STR_FPS_ISO_MOUSE_MIDDLE_DRAG" },
	{ "STR_FPS_ISO_MOUSE_ZOOM", "STR_FPS_ISO_MOUSE_WHEEL" },
};
const int IsoMouseRowCount = (int)(sizeof(IsoMouseRows) / sizeof(IsoMouseRows[0]));
}

void OptionsFirstPersonState::updateList()
{
	_lstOptions->clearList();
	_rowOptions.clear();
	_selectedKey = -1;
	_selKey = nullptr;
	// A search on: the rows of the pool that have every word typed (see searchMatches), under their headings.
	if (_searching)
	{
		const std::string typed = _edtSearch->getText();
		_found.clear();
		_foundHeadings.clear();
		for (const SearchEntry &entry : _searchPool)
		{
			if (!searchMatches(entry, typed)) continue;
			if (_foundHeadings.empty() || _foundHeadings.back().second != entry.heading) _foundHeadings.push_back({ _found.size(), entry.heading });
			_found.push_back(entry.option);
		}
	}
	const std::vector<OptionInfo> &shown = shownOptions();
	std::vector<std::pair<size_t, std::string>> keyHeadings = { { _ownKeys, "STR_FPS_GAME_KEYS" } }, none;
	if (_isoKeys < _ownKeys) keyHeadings.insert(keyHeadings.begin(), { _isoKeys, "STR_FPS_SECTION_ISO" });
	const std::vector<std::pair<size_t, std::string>> &headings = _searching ? _foundHeadings : _owner == _btnAdvanced ? _settingHeadings : _owner == _btnControlsList ? keyHeadings : none;
	// (the free camera's mouse after 3DIso's keys, in the headings' colour: shown, not chosen; see IsoMouseRows)
	auto isoMouseRows = [&]() {
		if (_searching || _owner != _btnControlsList || _isoKeys >= _ownKeys) return;
		for (int mouseRow = 0; mouseRow < IsoMouseRowCount; ++mouseRow)
		{
			_lstOptions->addRow(2, tr(IsoMouseRows[mouseRow][0]).c_str(), tr(IsoMouseRows[mouseRow][1]).c_str());
			_lstOptions->setCellColor(_lstOptions->getLastRowIndex(), 1, _lstOptions->getSecondaryColor());
			_rowOptions.push_back(-2 - mouseRow);
		}
	};
	for (size_t optionIndex = 0; optionIndex < shown.size(); ++optionIndex)
	{
		const OptionInfo &option = shown[optionIndex];
		if (optionIndex == _ownKeys) isoMouseRows();
		// A heading over the options from here on.
		for (const auto &heading : headings)
		{
			if (heading.first == optionIndex)
			{
				_lstOptions->addRow(1, tr(heading.second).c_str());
				_lstOptions->setRowColor(_lstOptions->getLastRowIndex(), _lstOptions->getSecondaryColor());
				_rowOptions.push_back(-1);
			}
		}
		// The option's row: its name and its value.
		_lstOptions->addRow(2, label(option).c_str(), valueText(option).c_str());
		_rowOptions.push_back((int)optionIndex);
	}
	if (shown.size() == _ownKeys) isoMouseRows(); // (no game keys after them)
	if (!_searching && _owner == _btnSettings)
	{
		// A reminder at the end of the first page. Respect a rebound or cleared cursor key.
		const std::string key = keyName(Options::keyFpsMouseMode);
		const std::string hint = key.empty() ? tr("STR_FPS_CURSOR_HINT_MOUSE") : tr("STR_FPS_CURSOR_HINT").arg(key);
		_lstOptions->addRow(1, hint.c_str());
		_lstOptions->setRowColor(_lstOptions->getLastRowIndex(), _lstOptions->getSecondaryColor());
		_rowOptions.push_back(-1);
	}
	if (_searching && shown.empty())
	{
		_lstOptions->addRow(1, tr("STR_FPS_SEARCH_NONE").c_str());
		_lstOptions->setRowColor(_lstOptions->getLastRowIndex(), _lstOptions->getSecondaryColor());
		_rowOptions.push_back(-1);
	}
	// (OPENXCOM3D_OPTION_ROWS=file: the rows just listed are written there, a line each: the option's id, or "-" for
	// a heading, and the line of the list the row starts on (a long name takes two). For the tests, which find a
	// setting's row by its id whatever the order and the wording: tools/testing/optid.py.)
	static const char *const rowsFile = getenv("OPENXCOM3D_OPTION_ROWS");
	if (rowsFile)
	{
		std::ofstream rows(rowsFile);
		int line = 0;
		for (size_t row = 0; row < _rowOptions.size(); ++row)
		{
			rows << (_rowOptions[row] < 0 ? std::string("-") : shown[_rowOptions[row]].id()) << " " << line << "\n";
			line += _lstOptions->getNumTextLines(row);
		}
	}
}

/**
 * Gets the option shown on a list row, if any, as the list was filled (see updateList: the
 * headings take rows of their own).
 * @param row The list row (as the list counts them, not the lines a wrapped row takes).
 * @param isKey Set to true when the key bindings are showing, false for the settings.
 * @return The option, or nullptr for a heading or a row past the end.
 */
OptionInfo *OptionsFirstPersonState::getEntry(int row, bool *isKey)
{
	*isKey = !_searching && _owner == _btnControlsList;
	if (row < 0 || row >= (int)_rowOptions.size() || _rowOptions[row] < 0 || _rowOptions[row] >= (int)shownOptions().size())
	{
		return nullptr;
	}
	OptionInfo *option = &shownOptions()[_rowOptions[row]];
	if (_searching) *isKey = option->type() == OPTION_KEY; // (a search finds settings and keys together)
	return option;
}

/**
 * The options the list shows now: those a search found, or the sub-tab's: the first page's, the keys, or every setting.
 */
std::vector<OptionInfo> &OptionsFirstPersonState::shownOptions()
{
	return _searching ? _found : _owner == _btnAdvanced ? _settings : _owner == _btnControlsList ? _keys : _basics;
}

/**
 * Switches between the settings and the key bindings (the button group has already pressed
 * the new sub-tab's button).
 */
void OptionsFirstPersonState::btnListPress(Action *)
{
	updateList();
}

/**
 * Changes the option clicked on. Left click raises a value / toggles / picks a key to rebind;
 * right click lowers a value / clears a key. Each number has its own step and range, and the
 * choices (particles, sprite upscaling) wrap around.
 * @param action The mouse click.
 */
void OptionsFirstPersonState::lstOptionsClick(Action *action)
{
	// Only the left and right buttons do something (not the wheel or the middle button).
	const Uint8 button = action->getDetails()->button.button;
	if (button != SDL_BUTTON_LEFT && button != SDL_BUTTON_RIGHT)
	{
		return;
	}
	// Any click on the list drops a key that was waiting to be rebound (its key shows again).
	if (_selectedKey != -1)
	{
		_lstOptions->setCellText(_selectedKey, 1, keyName(*_selKey->asKey()));
		_lstOptions->setCellColor(_selectedKey, 0, _colorNormal);
		_lstOptions->setCellColor(_selectedKey, 1, _colorNormal);
		_selectedKey = -1;
		_selKey = nullptr;
	}
	// Find the option clicked on (none for the heading).
	const int row = _lstOptions->getSelectedRow();
	bool isKey = false;
	OptionInfo *option = getEntry(row, &isKey);
	if (!option)
	{
		return;
	}
	// A key: left click marks it to take the next key pressed, right click unbinds it.
	if (isKey)
	{
		if (button == SDL_BUTTON_LEFT)
		{
			_selectedKey = row;
			_selKey = option;
			_selectedSince = SDL_GetTicks();
			_edtSearch->setFocus(false); // (a search on: the key pressed is the binding's, not the search's; see handle)
			_lstOptions->setCellText(row, 1, "_");
			_lstOptions->setCellColor(row, 0, _colorSel);
			_lstOptions->setCellColor(row, 1, _colorSel);
		}
		else
		{
			*option->asKey() = SDLK_UNKNOWN;
			_lstOptions->setCellText(row, 1, "");
		}
		return;
	}
	// A row with settings folded into it: one choice on (left) or back (right), round and round; but the flight cost,
	// which stops at either end as it always did. The presets follow each of its settings (see below).
	int foldedChoices = 0;
	const int folded = foldedChoice(option->id(), foldedChoices);
	if (folded >= 0)
	{
		const int direction = (button == SDL_BUTTON_LEFT) ? 1 : -1;
		setFoldedChoice(option->id(), option->id() == "fpsFlightCost" ? std::clamp(folded + direction, 0, foldedChoices - 1) : (folded + direction + foldedChoices) % foldedChoices);
		for (const std::string &partner : foldedInto(option->id()))
		{
			FirstPerson::presetSwitchChanged(partner);
		}
	}
	// Review the proposed changes before writing any of them.
	else if (option->type() == OPTION_BOOL && option->asBool() == &Options::fpsGameOptions)
	{
		_game->pushState(new RecommendedOptionsState(_origin));
		return;
	}
	// A switch: either button flips it. The frame counter shows or hides at once.
	else if (option->type() == OPTION_BOOL)
	{
		*option->asBool() = !*option->asBool();
		if (option->asBool() == &Options::fpsCounter)
		{
			_game->getFpsCounter()->setVisible(Options::fpsCounter);
		}
	}
	// A number: one step up (left) or down (right), within its range.
	else if (option->type() == OPTION_INT)
	{
		int *value = option->asInt();
		const int direction = (button == SDL_BUTTON_LEFT) ? 1 : -1;
		// The field of view: degrees across the screen, in steps of 5 from 50 to 110.
		if (value == &Options::fpsControllerDeadzone)
		{
			*value = std::clamp(*value + direction, 5, 40);
		}
		else if (value == &Options::fpsControllerProfile)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		else if (value == &Options::fpsControllerPointerSpeed || value == &Options::fpsControllerLookSpeed || value == &Options::fpsControllerGyroSpeed)
		{
			*value = std::clamp(*value + direction, 1, 20);
		}
		else if (value == &Options::fpsFieldOfView)
		{
			*value = std::clamp(*value + 5 * direction, 50, 110);
		}
		// Mouse sensitivity: 1 to 20.
		else if (value == &Options::fpsMouseSensitivity)
		{
			*value = std::clamp(*value + direction, 1, 20);
		}
		// Distance haze (normal, light, clear): round and round.
		else if (value == &Options::fpsHaze)
		{
			*value = (*value + direction + 3) % 3;
		}
		// Unseen terrain (mist, fog, visible): round and round.
		else if (value == &Options::fpsUnseenTerrain)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// The fog of war in 3D (off, as the map): either button switches.
		else if (value == &Options::fpsFogOfWar)
		{
			*value = *value == 1 ? 0 : 1;
		}
		// The 3D view's resolution: HUD, the battlescape's, 2x, 3x, 4x, the display's, round and round (the display's is 2, as
		// it was; 2x to 4x are 3 to 5).
		else if (value == &Options::fpsViewResolution)
		{
			static const int steps[] = { FirstPerson::ViewResolutionHud, FirstPerson::ViewResolutionBattlescape, FirstPerson::ViewResolution2x,
				FirstPerson::ViewResolution3x, FirstPerson::ViewResolution4x, FirstPerson::ViewResolutionDisplay };
			const int count = (int)(sizeof(steps) / sizeof(steps[0]));
			int at = 0;
			for (int step = 0; step < count; ++step)
			{
				if (steps[step] == *value) at = step;
			}
			*value = steps[(at + direction + count) % count];
		}
		// The HUD's scale (Auto, x1 .. x4): round and round.
		else if (value == &Options::fpsHudScale)
		{
			*value = (std::clamp(*value, 0, 4) + direction + 5) % 5;
		}
		// The render scale (Auto, 50% .. 100%): round and round, through its steps.
		else if (value == &Options::fpsRenderScale)
		{
			static const int steps[] = { 0, 50, 60, 67, 75, 85, 100 };
			const int count = sizeof(steps) / sizeof(steps[0]);
			int at = count - 1;
			for (int step = 0; step < count; ++step)
			{
				if (steps[step] == *value) at = step;
			}
			*value = steps[(at + direction + count) % count];
		}
		// Supersampling (off, x2, x4): round and round.
		else if (value == &Options::fpsSupersampling)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// Surface relief (off, subtle, strong), 3DIso's flight (off, quick, smooth): round and round.
		else if (value == &Options::fpsSurfaceRelief || value == &Options::fpsIsoFlight || value == &Options::fpsIsoFlashlight)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// 3DIso's resolution: the map's size, 2x, 3x, 4x, the display's, round and round (1 the display's, as it was).
		else if (value == &Options::fpsIsoResolution)
		{
			static const int steps[] = { 0, 2, 3, 4, 1 };
			const int count = (int)(sizeof(steps) / sizeof(steps[0]));
			int at = 0;
			for (int step = 0; step < count; ++step)
			{
				if (steps[step] == *value) at = step;
			}
			*value = steps[(at + direction + count) % count];
		}
		// 3DIso's art (research) and its aim (classic, exact): either button switches.
		else if (value == &Options::fpsIsoArt || value == &Options::fpsIsoAim)
		{
			*value = *value == 1 ? 0 : 1;
		}
		// Metallic surfaces (off, on): either button switches.
		else if (value == &Options::fpsMetallic)
		{
			*value = *value > 0 ? 0 : 1;
		}
		// The renderer (CPU, GPU): either button switches.
		else if (value == &Options::fpsRenderer)
		{
			*value = *value == 1 ? 0 : 1;
		}
		// Wall paint (as the art, inside and out, every room): round and round.
		else if (value == &Options::fpsWallPaint)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// View distance, in tiles (60, 80, 100, 130, 160, 200): round and round, past 200 back to 60
		// and the other way with the other button; a distance that isn't one of the steps (a
		// hand-edited 70) moves to the next step past it (none: round to the first or the last).
		else if (value == &Options::fpsViewDistance)
		{
			const int stepCount = (int)(sizeof(FirstPerson::ViewDistanceSteps) / sizeof(FirstPerson::ViewDistanceSteps[0]));
			int next = direction > 0 ? FirstPerson::ViewDistanceSteps[0] : FirstPerson::ViewDistanceSteps[stepCount - 1];
			for (int index = 0; index < stepCount; ++index)
			{
				const int step = FirstPerson::ViewDistanceSteps[direction > 0 ? index : stepCount - 1 - index];
				if (direction > 0 ? step > *value : step < *value)
				{
					next = step;
					break;
				}
			}
			*value = next;
		}
		// Unit size: 80 to 100%, in steps of 5.
		else if (value == &Options::fpsUnitSize)
		{
			*value = std::clamp(*value + 5 * direction, 80, 100);
		}
		// The stat bars (the game's own, scaled, percentage): round and round.
		else if (value == &Options::fpsStatBars)
		{
			*value = (*value + direction + 3) % 3;
		}
		// Hitboxes (off, aimed at, blink, always): round and round, in that order (aimed at is 3).
		else if (value == &Options::fpsHitboxes)
		{
			static const int hitboxOrder[] = { 0, 3, 1, 2 };
			int place = 0;
			while (place < 3 && hitboxOrder[place] != *value) ++place;
			*value = hitboxOrder[(place + direction + 4) % 4];
		}
		// The smoke (original, modern): either button switches.
		else if (value == &Options::fpsSmoke)
		{
			*value = FirstPerson::smokeMode() == 1 ? 2 : 1;
		}
		// The parts without shape (off, lifts and ladders, all): round and round.
		else if (value == &Options::fpsGhostParts)
		{
			*value = (*value + direction + 3) % 3;
		}
		// The parts without shape's opacity: 10 to 100%, in steps of 10.
		else if (value == &Options::fpsGhostOpacity)
		{
			*value = std::clamp(*value + 10 * direction, 10, 100);
		}
		// The smoke's opacity, by day and in the dark: 0 (none drawn) to 100% (opaque), in steps of 5.
		else if (value == &Options::fpsSmokeOpacity || value == &Options::fpsNightSmokeOpacity)
		{
			*value = std::clamp(*value + 5 * direction, 0, 100);
		}
		// The enemy markers' colours (all red, as the map, line of fire): round and round.
		else if (value == &Options::fpsEnemyMarkers)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// The markers over our own wounded (off, on): either button switches.
		else if (value == &Options::fpsWoundedMarkers)
		{
			*value = *value == 1 ? 0 : 1;
		}
		// The downed units' icons (off, crosshair, always): round and round.
		else if (value == &Options::fpsDownedIcons || value == &Options::fpsHudIcons)
		{
			*value = (*value + direction + 3) % 3;
		}
		// The ambient sounds (off, quiet, on): round and round.
		else if (value == &Options::fpsAmbientSounds)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// Change the projection or orientation independently of the size.
		else if (value == &Options::fpsMinimapStyle || value == &Options::fpsMinimapOrientation)
		{
			*value = *value == 1 ? 0 : 1;
		}
		else if (value == &Options::fpsMapCamera)
		{
			// Display sizes in ascending order without changing existing profiles.
			static const int order[] = { 0, MapCameraMini, 1, 2, 3 };
			const int index = std::find(std::begin(order), std::end(order), *value) - std::begin(order);
			*value = order[(index + direction + 5) % 5];
		}
		else if (value == &Options::fpsMinimap || value == &Options::fpsMinimapRange)
		{
			*value = (std::clamp(*value, 0, 3) + direction + 4) % 4;
		}
		// The cameras' artifacts (normal, light, none): round and round.
		else if (value == &Options::fpsCameraArtifacts)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// The trajectory (off, arcs, all): round and round.
		else if (value == &Options::fpsTrajectory)
		{
			*value = (*value + direction + 3) % 3;
		}
		// A preset: round and round through its names, its settings set with it, and Custom after the last
		// once the player has a mix of their own to come back to.
		else if (value == &Options::fpsPreset || value == &Options::fpsGraphicsDetail)
		{
			const FirstPerson::PresetGroup group = value == &Options::fpsPreset ? FirstPerson::PRESET_GAMEPLAY : FirstPerson::PRESET_GRAPHICS;
			const int choices = FirstPerson::presetCount(group) + (FirstPerson::presetHasCustom(group) ? 1 : 0);
			FirstPerson::choosePreset(group, (std::min(*value, choices - 1) + direction + choices) % choices);
		}
		// Leaning out (off, peek, tilt): round and round.
		else if (value == &Options::fpsLean)
		{
			*value = (*value + direction + 3) % 3;
		}
		// The rangefinder (off, digital, analogue): round and round.
		else if (value == &Options::fpsRangefinder)
		{
			*value = (*value + direction + 3) % 3;
		}
		// The flashlight (beam, far light): either button switches.
		else if (value == &Options::fpsFlashlightReach)
		{
			*value = *value == 1 ? 0 : 1;
		}
		// Movement (free, tiles) and VR turning (smooth, snap): either button switches.
		else if (value == &Options::fpsMovement || value == &Options::fpsVrTurning)
		{
			*value = (*value + 1) % 2;
		}
		// VR mode (off, on, on with the desktop preview): round and round.
		else if (value == &Options::fpsVrMode)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// VR foveation (off, light, strong): round and round.
		else if (value == &Options::fpsVrFoveation)
		{
			*value = (std::clamp(*value, 0, 2) + direction + 3) % 3;
		}
		// The VR eye size (five sizes): round and round.
		else if (value == &Options::fpsVrEyeSize)
		{
			*value = (std::clamp(*value, 0, 4) + direction + 5) % 5;
		}
		// Throwing (classic, modern): either button switches.
		else if (value == &Options::fpsThrowing)
		{
			*value = (*value + 1) % 2;
		}
		// The Doom grenade fuse: 1 to 5 seconds, round and round.
		else if (value == &Options::fpsDoomGrenadeFuse)
		{
			*value = (std::clamp(*value, 1, FirstPerson::DoomFuseMaxSeconds) - 1 + direction + FirstPerson::DoomFuseMaxSeconds) % FirstPerson::DoomFuseMaxSeconds + 1;
		}
		// Walking speed: 1 to 8 tiles per second.
		else if (value == &Options::fpsWalkSpeed)
		{
			*value = std::clamp(*value + direction, 1, 8);
		}
		// Particles (off, effects, all): round and round, past the last back to the first.
		else if (value == &Options::fpsParticles)
		{
			*value = (*value + direction + 3) % 3;
		}
		// Sprite upscaling (off, smooth, smooth + detail, finest): round and round too. On a desktop Off and Finest
		// alone (the owner's critical pass: "Two on desktop"); the Meta Quest's weaker CPU keeps all four.
		else if (value == &Options::fpsSpriteUpscale)
		{
#ifdef __ANDROID__
			*value = (*value + direction + 4) % 4;
#else
			*value = *value == 0 ? 3 : 0;
#endif
		}
		// How many voxels the camera sits below the game's eye height: 0 to 6.
		else if (value == &Options::fpsEyeLower)
		{
			*value = std::clamp(*value + direction, 0, 6);
		}
		// Pixel size (Auto (0), 1, 2, 3): round and round, past 3 back to Auto (the owner: "If you
		// click to 3 you are stuck"), and the other way with the other button.
		else if (value == &Options::fpsPixelSize)
		{
			*value = (std::clamp(*value, 0, 3) + direction + 4) % 4;
		}
		// The game's frame rate limit, in the steps screens have (0 = unlimited, after the
		// highest). One step up goes to the next step above the current limit, one step down
		// to the next one below it (none: it stays), so a limit that isn't one of the steps
		// (15, or a hand-edited 100) moves to its neighbour.
		else if (value == &Options::FPS)
		{
			static const int frameLimitSteps[] = { 60, 75, 90, 120, 144, 165, 240, 0 };
			const int stepCount = (int)(sizeof(frameLimitSteps) / sizeof(frameLimitSteps[0]));
			auto rate = [](int limit) { return limit == 0 ? 1 << 30 : limit; }; // unlimited is the highest
			const int currentRate = rate(*value);
			if (direction > 0)
			{
				for (int index = 0; index < stepCount; ++index)
				{
					if (rate(frameLimitSteps[index]) > currentRate) { *value = frameLimitSteps[index]; break; }
				}
			}
			else
			{
				for (int index = stepCount - 1; index >= 0; --index)
				{
					if (rate(frameLimitSteps[index]) < currentRate) { *value = frameLimitSteps[index]; break; }
				}
			}
		}
	}
	// The renderer changed: a named "Graphics detail" is set again for it. A setting a preset sets changed by
	// hand: the preset follows (see presetSwitchChanged).
	if (option->id() == "fpsRenderer")
	{
		FirstPerson::rendererChanged();
	}
	FirstPerson::presetSwitchChanged(option->id());
	// Show the new value, and every other row's (a preset and its settings move together).
	for (int shownRow = 0; shownRow < (int)_rowOptions.size(); ++shownRow)
	{
		bool shownIsKey = false;
		if (const OptionInfo *shown = getEntry(shownRow, &shownIsKey))
		{
			if (!shownIsKey) _lstOptions->setCellText(shownRow, 1, valueText(*shown));
		}
	}
	lstOptionsMouseOver(nullptr); // (a preset's description is the chosen one's)
}

/**
 * Assigns the pressed key to the binding picked by a left click (modifier keys can't be bound,
 * as in the Controls tab, but for the lean key, held with the strafe keys; pressing one for any
 * other just gives up). Either way the binding is no longer waiting for a key.
 * @param action The key press.
 */
void OptionsFirstPersonState::lstOptionsKeyPress(Action *action)
{
	// No binding is waiting for a key.
	if (_selectedKey == -1)
	{
		return;
	}
	// Bind the key, unless it's unknown or a Shift, Alt or Ctrl key (the lean key and the facing key,
	// both held, may be one), or Esc (it cancels, see handle; a player, GitHub issue #83). The key
	// shows again.
	const SDL_Keycode key = action->getDetails()->key.keysym.sym;
	const bool modifier = key == SDLK_LSHIFT || key == SDLK_LALT || key == SDLK_LCTRL || key == SDLK_RSHIFT || key == SDLK_RALT || key == SDLK_RCTRL;
	const bool ufopaediaConflict = _selKey->id() == "keyFpsIsoReach" && key == Options::keyGeoUfopedia;
	if (key != 0 && key != SDLK_ESCAPE && !ufopaediaConflict && (!modifier || _selKey->asKey() == &Options::keyFpsLeanHold || _selKey->asKey() == &Options::keyFpsShowFacing))
	{
		*_selKey->asKey() = key;
		// One key, one control (the owner: "if you bind the same key - it should unbind elsewhere ... now it stays bound
		// to multiple things; one key one control!"): every other control of this list that had the key, the add-on's
		// own and the game's that work in 3D, has none now, and its row shows that.
		for (OptionInfo &other : _keys)
		{
			if (other.asKey() != _selKey->asKey() && *other.asKey() == key) *other.asKey() = SDLK_UNKNOWN;
		}
		for (int row = 0; row < (int)_lstOptions->getTexts(); ++row)
		{
			bool rowIsKey = false;
			OptionInfo *shown = getEntry(row, &rowIsKey);
			if (shown && rowIsKey && row != _selectedKey && *shown->asKey() == SDLK_UNKNOWN) _lstOptions->setCellText(row, 1, "");
		}
	}
	_lstOptions->setCellText(_selectedKey, 1, keyName(*_selKey->asKey()));
	// The row goes back to its normal colour.
	_lstOptions->setCellColor(_selectedKey, 0, _colorNormal);
	_lstOptions->setCellColor(_selectedKey, 1, _colorNormal);
	_selectedKey = -1;
	_selKey = nullptr;
}

/**
 * Takes Esc while a key waits to be rebound: it cancels the wait (the key shows again, as it
 * was), and nothing else; the screen's own Cancel button, which Esc presses too, would close the
 * options with the wait. Everything else goes on as usual.
 * @param action The input event.
 */
void OptionsFirstPersonState::handle(Action *action)
{
	const SDL_Event &event = *action->getDetails();
	if (_selectedKey != -1 && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)
	{
		_lstOptions->setCellText(_selectedKey, 1, keyName(*_selKey->asKey()));
		_lstOptions->setCellColor(_selectedKey, 0, _colorNormal);
		_lstOptions->setCellColor(_selectedKey, 1, _colorNormal);
		_selectedKey = -1;
		_selKey = nullptr;
		return;
	}
	// The search (a player, GitHub issue #290: "a query option for options? ... Either by section, or by individual
	// option? Might help bloat complaints"): a letter, figure or sign typed (no key waiting to be bound) starts it, and the
	// list shows every row of the three sub-tabs whose name, description, heading or key has all the words typed, under
	// their headings, each changed there as on its sub-tab. Esc ends it (not the options: the Cancel button takes Esc too),
	// as does rubbing it all out; Enter does nothing then (the OK button takes it too).
	if (event.type == SDL_KEYDOWN && _selectedKey == -1)
	{
		const SDLKey key = event.key.keysym.sym;
		if (_searching && key == SDLK_ESCAPE)
		{
			endSearch();
			return;
		}
		if (_searching && (key == SDLK_RETURN || key == SDLK_KP_ENTER))
		{
			return;
		}
		const unsigned typed = event.key.keysym.unicode;
		const bool plain = !(SDL_GetModState() & (KMOD_CTRL | KMOD_ALT | KMOD_META));
		// (the game's quick search key, Q, as its lists have it: the search started empty, the key not typed into it; a
		// player, #291: "Q key also types q in query first ... you must press backspace first")
		if (!_searching && plain && key == Options::keyToggleQuickSearch)
		{
			startSearch();
			return;
		}
		if (!_searching && typed > ' ' && typed != 127 && plain)
		{
			startSearch();
		}
		if (_searching) _edtSearch->setFocus(true, false); // (again, after a key was bound or the line was clicked: see below)
	}
	OptionsBaseState::handle(action);
	// (a click on the search line focuses it for its keys alone, the list no longer clicked: back to sharing them)
	if (_searching && event.type == SDL_MOUSEBUTTONDOWN && _edtSearch->isFocused())
	{
		_edtSearch->setFocus(false);
		_edtSearch->setFocus(true, false);
	}
}

/**
 * Starts a search (see handle): the search line, empty, in place of the sub-tab buttons, taking the keys typed (shared
 * with the list, which binds keys).
 */
void OptionsFirstPersonState::startSearch()
{
	_searching = true;
	for (TextButton *button : { _btnSettings, _btnControlsList, _btnAdvanced }) button->setVisible(false);
	_txtSearch->setVisible(true);
	_edtSearch->setVisible(true);
	_edtSearch->setText("");
	_edtSearch->setFocus(true, false);
	// (the list at once: a search started by Q has nothing typed yet, so no change of the line lists it, and the rows
	// shown would still be the sub-tab's, read as the search's: a player, GitHub issue #300, crashed hovering them)
	updateList();
}

/**
 * Ends the search: the sub-tab buttons back in place of the search line, and the list of the one pressed.
 */
void OptionsFirstPersonState::endSearch()
{
	_searching = false;
	_edtSearch->setFocus(false);
	_edtSearch->setText("");
	_edtSearch->setVisible(false);
	_txtSearch->setVisible(false);
	for (TextButton *button : { _btnSettings, _btnControlsList, _btnAdvanced }) button->setVisible(true);
	updateList();
}

/**
 * Lists what the words typed find; all rubbed out, the search ends.
 */
void OptionsFirstPersonState::edtSearchChange(Action *)
{
	if (_edtSearch->getText().empty())
	{
		endSearch();
		return;
	}
	updateList();
}

/**
 * Whether a row of the search's pool has every word typed, anywhere in its name, its description (as the tooltip shows
 * it; a preset's and the graphics detail's go by the one chosen, so their names only), its heading, or a key's key: a
 * section found by its name shows all of it. Fuzzy: either case, inside other words, spaces and marks not counted (see
 * FirstPerson::searchFinds).
 * @param entry The row.
 * @param typed What is typed.
 */
bool OptionsFirstPersonState::searchMatches(const SearchEntry &entry, const std::string &typed) const
{
	const OptionInfo &option = entry.option;
	std::string description;
	if (option.id() != "fpsPreset" && option.id() != "fpsGraphicsDetail") description = tr(optionHelpKey(option));
	std::string text = label(option) + " " + description + " " + std::string(tr(entry.heading));
	if (option.type() == OPTION_KEY) text += " " + keyName(*option.asKey());
	return FirstPerson::searchFinds(text, typed);
}

/**
 * Every frame: a key waiting to be rebound blinks a "_" in its key's place (KeyWaitBlinkTime on,
 * as long off), the row in the headings' gold, until a key is pressed (Esc cancels) or the list
 * is clicked (a player, GitHub issue #83: with no sign it was waiting, rebinding seemed not to work).
 */
void OptionsFirstPersonState::think()
{
	OptionsBaseState::think();
	if (_selectedKey != -1)
	{
		const std::string blink = ((SDL_GetTicks() - _selectedSince) / KeyWaitBlinkTime) % 2 == 0 ? "_" : "";
		if (_lstOptions->getCellText(_selectedKey, 1) != blink)
		{
			_lstOptions->setCellText(_selectedKey, 1, blink);
		}
	}
}

/**
 * Shows the description of the option under the mouse in the tooltip line: our descriptions
 * for the game's two settings and its keys (our label's key plus "_DESC"), and the option's
 * own description key plus "_DESC" for ours. The heading shows nothing. The descriptions are
 * one short line each (the manual explains every setting in full); one too long for the box
 * (a translation, say) is cut short to stay clear of the buttons under it.
 */
void OptionsFirstPersonState::lstOptionsMouseOver(Action *)
{
	bool isKey = false;
	const OptionInfo *option = getEntry(_lstOptions->getSelectedRow(), &isKey);
	std::string tooltip;
	// (a row of the free camera's mouse: its own description, see IsoMouseRows)
	const int hoveredRow = (int)_lstOptions->getSelectedRow();
	const int mouseRow = hoveredRow >= 0 && hoveredRow < (int)_rowOptions.size() ? -2 - _rowOptions[hoveredRow] : -1;
	if (!option && mouseRow >= 0 && mouseRow < IsoMouseRowCount)
	{
		tooltip = tr(std::string(IsoMouseRows[mouseRow][0]) + "_DESC");
	}
	if (!option && tooltip.empty()) tooltip = tr("STR_FPS_SEARCH_HINT"); // (a heading)
	if (option)
	{
		// A preset's line says what the one chosen now is (the graphics levels by the renderer, which they go by).
		static const char *const presetKeys[] = { "FAITHFUL", "EXTENDED", "TACTICUS", "XMBL", "FULLQOL", "FPS", "CUSTOM" };
		static const char *const detailKeys[] = { "LOW", "MEDIUM", "HIGH" };
		tooltip = option->id() == "fpsPreset" ? std::string(tr(std::string("STR_FPS_PRESET_") + presetKeys[std::clamp(Options::fpsPreset, 0, 6)] + "_DESC"))
			: option->id() == "fpsGraphicsDetail" ? std::string(tr(Options::fpsGraphicsDetail > 2 ? std::string("STR_FPS_GRAPHICS_DETAIL_CUSTOM_DESC")
				: std::string("STR_FPS_GRAPHICS_DETAIL_") + detailKeys[std::clamp(Options::fpsGraphicsDetail, 0, 2)] + (Options::fpsRenderer == 1 ? "_GPU_DESC" : "_CPU_DESC")))
			: std::string(tr(optionHelpKey(*option)));
	}
	_txtTooltip->setText(tooltip);

	// Keep the description inside its box: while its lines need more height than the box has,
	// drop its last word (and any punctuation left at the end) and end it in "...". A single
	// word too long for the box is left for the box to clip.
	while (_txtTooltip->getTextHeight() > _txtTooltip->getHeight())
	{
		const size_t lastSpace = tooltip.find_last_of(' ');
		if (lastSpace == std::string::npos)
		{
			break;
		}
		tooltip.erase(lastSpace);
		while (!tooltip.empty() && std::strchr(" ,.;:", tooltip.back()))
		{
			tooltip.pop_back();
		}
		_txtTooltip->setText(tooltip + "...");
	}
}

/**
 * Puts the search hint in the tooltip line when the mouse leaves the list.
 */
void OptionsFirstPersonState::lstOptionsMouseOut(Action *)
{
	_txtTooltip->setText(tr("STR_FPS_SEARCH_HINT"));
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
