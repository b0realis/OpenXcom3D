// GPL-3.0-or-later
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace OpenXcom
{

/// Short-lived world bearings shared by the FPS HUD and minimap. Neither
/// stores the shooter, range, exact position or a projectile pointer.
class IncomingFire
{
public:
	enum Kind { NearMiss, Absorbed, Wounded };
	using Tick = std::uint32_t;

	IncomingFire(Tick hitTime = 1500, Tick missTime = 600) : _hitTime(hitTime), _missTime(missTime) {}
	void clear() { _cues = {}; }

	/// Refresh one sector during a burst. A passing round cannot dim a hit.
	void note(int dx, int dy, int elevation, Kind kind, Tick now)
	{
		if (!dx && !dy) return;
		auto &cue = _cues[int(std::lround(std::atan2(dy, dx) / Step)) & 15];
		if (cue.active && cue.kind != NearMiss && now - cue.start < _hitTime)
		{
			if (kind == NearMiss) return;
			// A volley of mixed hits should not flicker between red and amber.
			if (cue.kind == Wounded && now - cue.start < 200) kind = Wounded;
		}
		cue = { now, (elevation > 0) - (elevation < 0), kind, true };
	}

	/// Each display projects the same bearings relative to its own heading.
	template<class Draw>
	void forEach(Tick now, Draw draw) const
	{
		for (unsigned i = 0; i < _cues.size(); ++i)
		{
			const auto &cue = _cues[i];
			if (!cue.active) continue;
			const Tick age = now - cue.start, life = cue.kind == NearMiss ? _missTime : _hitTime;
			if (age < life) draw(i * Step, cue.elevation, cue.kind, 1.0f - float(age) / life);
		}
	}

private:
	static constexpr double Step = 3.14159265358979323846 / 8;
	struct Cue { Tick start; int elevation; Kind kind; bool active; };
	std::array<Cue, 16> _cues = {};
	Tick _hitTime, _missTime;
};

}
