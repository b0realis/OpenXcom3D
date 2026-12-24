#pragma once

// OpenXcom3D — GPL-3.0-or-later
#include <algorithm>
#include <string_view>
#include "../Engine/Action.h"
#include "../Engine/Language.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Interface/Text.h"
#include "../Interface/TextList.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleEnviroEffects.h"
#include "../Mod/RuleStartingCondition.h"

namespace OpenXcom
{

/// Small, palette-matched equipment badges in the armour picker's left margin.
class SoldierArmorList final : public TextList
{
	enum Kind { Normal, Replacement, SeaSuit, Unarmored };
	struct Badge
	{
		Kind kind;
		std::string name;
		bool flies, floats;
	};
	std::vector<Badge> _badges;
	Text *_hint = nullptr;
	const Mod *_mod = nullptr;
	const Language *_language = nullptr;
	const RuleEnviroEffects *_sea = nullptr;
	const RuleStartingCondition *_start = nullptr;
	std::string _crew;
	int _hover = -1;
	bool _wing = false;

	// Compare rule IDs, never translated names. XPiratez shares some sea suits
	// with their EVA and alternate (_A) versions, e.g. Harbinger.
	static std::string_view suitFamily(std::string_view id)
	{
		for (std::string_view suffix : {"_UC", "_SEA", "_EVA", "_A"})
			if (id.size() > suffix.size() && id.substr(id.size() - suffix.size()) == suffix)
				id.remove_suffix(suffix.size());
		return id;
	}

	/// Match BattlescapeGenerator's order for an ordinary XPiratez sea mission.
	/// Never roll a weighted choice or alter equipment just to preview a suit.
	const Armor *seaSuit(const Armor *armor) const
	{
		if (!_sea) return nullptr;
		if (const Armor *suit = _sea->getArmorTransformation(armor)) return suit;
		if (!_start) return nullptr;
		// Some suits (Saint) are permitted as they are, without a sea variant.
		const auto &allowed = _start->getAllowedArmors();
		if (_start->getForbiddenArmors().empty() && std::find(allowed.begin(), allowed.end(), armor->getType()) != allowed.end())
			return armor;
		const auto *choices = _start->getArmorReplacements(_crew, armor->getType());
		if (!choices || choices->size() != 1 || choices->begin()->second <= 0) return nullptr;
		const Armor *fallback = _mod->getArmor(choices->begin()->first);
		return fallback && fallback->getSize() <= armor->getSize() ? fallback : nullptr;
	}

	/// The pointer stays in the same slot while the wheel moves rows under it.
	void showHint()
	{
		const size_t row = getScroll() + std::max(0, _hover);
		if (_hover < 0 || row >= _badges.size())
		{
			_hint->setText("");
			return;
		}
		const Badge &b = _badges[row];
		if (_wing ? !b.flies && !b.floats : b.kind == Unarmored) _hint->setText("");
		else if (_wing)
		{
			_hint->setText(_language->getString(!b.flies ? "STR_FPS_ARMOR_FLOAT" :
				_sea && b.floats ? "STR_FPS_ARMOR_BOTH" : "STR_FPS_ARMOR_FLY"));
		}
		else if (b.kind == Normal)
			_hint->setText(_language->getString("STR_FPS_ARMOR_NORMAL"));
		else
		{
			_hint->setText(_language->getString(b.kind == SeaSuit ? "STR_FPS_ARMOR_SEA" : "STR_FPS_ARMOR_SWAP").arg(b.name));
			if (_hint->getTextWidth() > _hint->getWidth()) _hint->setText(b.name);
		}
	}

public:
	using TextList::TextList;

	void enableBadges(Text *hint, const Mod *mod, const Language *language, const std::string &crew)
	{
		_hint = hint;
		_mod = mod;
		_language = language;
		_crew = crew;
		if (Options::getActiveMaster() == "piratez")
		{
			_sea = mod->getEnviroEffects("STR_ENVIRO_SEA");
			_start = mod->getStartingCondition("STR_STARCON_SEA");
		}
	}

	void clearArmors()
	{
		_badges.clear();
		_hover = -1;
		if (_hint) _hint->setText("");
		clearList();
	}

	/// Resolve the two movement modes once per listed suit, never per frame.
	void addArmor(const std::string &type, const std::string &name, const std::string &quantity)
	{
		addRow(2, name.c_str(), quantity.c_str());
		if (!_hint) return;
		const Armor *armor = _mod->getArmor(type, true);
		const Armor *sea = seaSuit(armor);
		// Only the "None" rule is unarmoured. Mods can also give real suits unlimited supply.
		Kind kind = type == "STR_NONE_UC" ? Unarmored : Normal;
		if (sea) kind = suitFamily(type) == suitFamily(sea->getType()) ? SeaSuit : Replacement;
		// A replacement may swim, but that says nothing about the original suit.
		const bool flies = armor->getMovementTypeByDepth(0) == MT_FLY;
		const bool floats = kind != Replacement && (sea ? sea : armor)->getMovementTypeByDepth(1) == MT_FLY;
		_badges.push_back({kind, sea ? std::string(_language->getString(sea->getType())) : "", flies, floats});
	}

	void draw() override
	{
		TextList::draw();
		if (!_hint) return;
		// Use the active base or inventory palette. Each stamp has a dark edge,
		// light, body and shadow. The icon under the pointer gets a blue rim.
		const auto fmt = getSurface()->format;
		const auto rgb = [fmt](int r, int g, int b) { return Uint8(SDL_MapRGB(fmt, r, g, b)); };
		const Uint8 dark = rgb(14, 18, 30), white = rgb(255, 255, 255), rim = rgb(34, 115, 177);
		const Uint8 ink[][3] = {
			{white, rgb(192, 202, 221), rgb(104, 119, 147)}, // silver
			{rgb(255, 250, 149), rgb(255, 218, 37), rgb(207, 144, 15)}, // gold
			{rgb(160, 240, 255), rgb(44, 178, 255), rgb(27, 85, 211)}, // helmet
			{white, white, rgb(166, 186, 212)} // wing
		};
		// 0 = transparent, 1 = outline, 2..4 = shades from the palette above.
		static const char *const shield[] = {"001111100","112222211","123333441","123334441","013334410","001334100","000131000","000010000"};
		static const char *const helmet[] = {"001111100","012333410","131111141","131221141","131144141","013111410","013333410","114444411"};
		static const char *const wing[] = {"0000111","0011221","1122210","1221110","1322210","1311100","1321000","0110000"};
		for (size_t i = getScroll(); i < _badges.size() && i < getScroll() + getVisibleRows(); ++i)
		{
			const Badge &b = _badges[i];
			const int y = getRowY(i) - getY();
			const bool hovered = _hover >= 0 && i == getScroll() + _hover;
			auto stamp = [&](const char *const *pixels, int left, const Uint8 *shades, bool active) {
				for (int dy = 0; dy < 8; ++dy)
					for (int dx = 0; pixels[dy][dx]; ++dx)
					{
						const int c = pixels[dy][dx] - '0';
						if (c) setPixel(left + dx, y + dy, c == 1 ? (active ? rim : dark) : shades[c - 2]);
					}
			};
			if (b.kind != Unarmored) stamp(b.kind == SeaSuit ? helmet : shield, 0, ink[b.kind], hovered && !_wing);
			if (b.flies || b.floats) stamp(wing, 9, ink[3], hovered && _wing);
		}
		showHint();
	}

	void mouseOver(Action *action, State *state) override
	{
		TextList::mouseOver(action, state);
		if (!_hint) return;
		const size_t row = getSelectedRow();
		const double x = action->getRelativeXMouse() / action->getXScale();
		const bool wing = x >= 9;
		const bool hit = x >= 0 && x < 16 && row < _badges.size();
		const int slot = hit ? int(row - getScroll()) : -1;
		if (slot == _hover && wing == _wing) return;
		_hover = slot;
		_wing = wing;
		invalidate();
	}

	void mouseOut(Action *action, State *state) override
	{
		TextList::mouseOut(action, state);
		if (_hover < 0) return;
		_hover = -1;
		invalidate();
	}
};

}
