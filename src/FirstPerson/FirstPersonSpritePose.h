#pragma once
#include "../Savegame/BattleUnit.h"

namespace OpenXcom
{

/// A sprite script can query the actor while UnitSprite samples an animation.
/// Give it the same pose as the drawer, without changing the saved battle or
/// exposing that pose to other units, threads or subsequent script calls.
class SpritePose
{
	const BattleUnit *_unit;
	UnitStatus _status;
	int _phase, _rotation;
	const SpritePose *_previous;
	static inline thread_local const SpritePose *_active = nullptr;

public:
	SpritePose(const BattleUnit *unit, int rotation, int walk, int fall)
		: _unit(unit), _status(unit->getStatus()), _phase(unit->getWalkingPhase()),
		  _rotation(rotation), _previous(_active)
	{
		// A rotated live sprite keeps the current pose, including its walk phase.
		if (fall >= 0)
		{
			_status = STATUS_COLLAPSING;
			_phase = 0;
		}
		else if (walk >= 0)
		{
			_status = STATUS_WALKING;
			_phase = walk;
		}
		_active = this;
	}
	~SpritePose() { _active = _previous; }
	SpritePose(const SpritePose &) = delete;
	SpritePose &operator=(const SpritePose &) = delete;

	static UnitStatus status(const BattleUnit *unit)
	{
		return _active && _active->_unit == unit ? _active->_status : unit->getStatus();
	}

	static int walkingPhase(const BattleUnit *unit)
	{
		return _active && _active->_unit == unit ? _active->_phase : unit->getWalkingPhase();
	}

	// Some scripts (e.g. ROSIGMA walkers) select an entire animation bank
	// by direction instead of using the offset calculated by UnitSprite.
	static int direction(const BattleUnit *unit, int facing)
	{
		if (!_active || _active->_unit != unit || facing < 0 || facing >= 8) return facing;
		return (facing + _active->_rotation) % 8;
	}
};

}
