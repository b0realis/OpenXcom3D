#pragma once

#include "../Battlescape/Position.h"

namespace OpenXcom
{

// One return point per firing action, shared by the burst and its explosions.
struct ProjectileCamera
{
	enum Mode { Smart, Fixed, Classic };

	Mode mode = Classic; // idle maps use the engine's normal camera
	Position target, before, after;
	Position focus, impact; // voxels, including the actual height of an impact
	bool player = false, pending = false, framed = false, moved = false;
	bool burst = false, lastRound = true, entered = false, hitPending = false;

	void begin(int option, bool suppress, bool playerShot, const Position &aim)
	{
		*this = ProjectileCamera();
		mode = suppress || option == Fixed ? Fixed : option == Classic ? Classic : Smart;
		target = aim;
		focus = aim.toVoxel() + Position(8, 8, 12);
		player = playerShot;
		pending = mode == Smart;
	}

	bool steady() const { return mode != Classic; }

	// Initially frame the intended tile once, even if the shooter is off screen.
	bool frame(bool targetOnScreen, const Position &current)
	{
		if (!pending) return false;
		pending = false;
		framed = true;
		before = after = current;
		moved = !targetOnScreen;
		return moved;
	}

	// OXCE knows when another round is coming. Use that decision rather than
	// a timer, so a minigun stays steady at every frame rate and game speed.
	void newRound(bool last)
	{
		burst |= !last;
		lastRound = last;
		entered = false;
	}

	// A fast round can land between two draws. Keep its real centre, independently
	// of the projectile's lifetime and the scattered sprites of a large explosion.
	void landed(const Position &voxel, bool blast = false)
	{
		// Hold the target through repeated bullet puffs. A real blast still matters.
		if (mode != Smart || (!lastRound && !blast)) return;
		impact = voxel;
		hitPending = true;
	}

	bool follow(bool onScreen, bool hit, const Position &current)
	{
		if (!framed) return false;
		if (current != after)
		{
			// The player took control. Stop following for the rest of this action.
			mode = Fixed;
			framed = moved = false;
			return false;
		}
		// Only track flight for single shots. Even the final tracer of a burst
		// can leave the map just before the view returns. Its actual hit still counts.
		const bool escaped = !onScreen && (entered || hit);
		entered = !burst && onScreen && !hit;
		moved |= escaped;
		return escaped;
	}

	// A manual pan or level change during a burst takes priority over our return.
	bool shouldReturn(const Position &current) const { return moved && current == after; }
};

}
