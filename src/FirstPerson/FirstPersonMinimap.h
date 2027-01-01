// GPL-3.0-or-later
#pragma once

#include "../Battlescape/Position.h"
#include "IncomingFire.h"
#include <array>
#include <deque>
#include <unordered_map>
#include <vector>

namespace OpenXcom
{
class BattleUnit;
class SavedBattleGame;
class Projectile;
class Surface;
class Text;

/// A floor plan in HUD pixels. Both projections share the same explored terrain.
/// Only the HUD surfaces belong to the state. All memory expires with this battle.
class FirstPersonMinimap
{
public:
	Surface *frame = nullptr;
	Text *title = nullptr;
	int titleLevel = -1;
	bool contains(int x, int y) const;
	void rememberStep(const BattleUnit &unit);
	void draw(SavedBattleGame &save, const BattleUnit &unit, double x, double y, double yaw, double fov, bool fade, const Projectile *shot = nullptr);
	void incoming(const BattleUnit &unit, int dx, int dy, int elevation, bool hit);
	void invalidate() { _terrain.clear(); _colours[0] = 0; titleLevel = -1; }

private:
	// Covers the corners of the inset even when turned and foreshortened.
	static constexpr int Radius = 34, Side = Radius * 2 + 1;
	int _range = 0, _radius = 0, _anchor = 0;
	IncomingFire _cues{950, 560}; // Keep the original, shorter inset timings.
	int _observer = -1;
	using Cells = std::array<unsigned char, Side * Side>;
	Cells _cells = {};
	std::unordered_map<int, unsigned char> _seen;
	std::unordered_map<int, std::deque<Position>> _paths;
	Position _centre = Position(-1, -1, -1);
	unsigned _revision = 0;
	std::vector<unsigned char> _terrain;
	std::array<unsigned char, 25> _colours = {};
	double _angle = 0;
	int _dx = 0, _dy = 0;
	bool _iso = false;
	void survey(SavedBattleGame &save, const Position &centre);
};
}
