#pragma once

#include "../Battlescape/Position.h"

namespace OpenXcom
{

// One decision per firing action, including gaps between rounds and their explosions.
// The intended tile stays fixed even if the projectile misses or a burst sweeps several tiles.
struct ProjectileCamera
{
	enum Mode { Smart, Fixed, Classic };

	Mode mode = Classic; // idle maps use the engine's normal camera
	Position target, before, after;
	bool player = false, pending = false, framed = false, moved = false;

	void begin(int option, bool suppress, bool playerShot, const Position &aim)
	{
		*this = ProjectileCamera();
		mode = suppress || option == Fixed ? Fixed : option == Classic ? Classic : Smart;
		target = aim;
		player = playerShot;
		pending = mode == Smart;
	}

	bool steady() const { return mode != Classic; }

	// Both renderers may draw the same round. Only the first visible frame gets a decision.
	bool frame(bool targetOnScreen, const Position &current)
	{
		if (!pending) return false;
		pending = false;
		framed = true;
		if (targetOnScreen) return false;
		before = current;
		moved = true;
		return true;
	}

	// A manual pan or level change during a burst takes priority over our return.
	bool shouldReturn(const Position &current) const { return moved && current == after; }
};

}
