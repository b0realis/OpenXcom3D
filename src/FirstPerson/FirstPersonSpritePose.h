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
	int _phase;
	const SpritePose *_previous;
	static inline thread_local const SpritePose *_active = nullptr;

public:
	SpritePose(const BattleUnit *unit, UnitStatus status, int phase)
		: _unit(unit), _status(status), _phase(phase), _previous(_active) { _active = this; }
	~SpritePose() { _active = _previous; }
	SpritePose(const SpritePose &) = delete;
	SpritePose &operator=(const SpritePose &) = delete;

	static UnitStatus status(const BattleUnit *unit)
	{
		return _active && _active->_unit == unit ? _active->_status : unit->getStatus();
	}

	static int walkingPhase(const BattleUnit *unit)
	{
		if (!_active || _active->_unit != unit) return unit->getWalkingPhase();
		return _active->_status == STATUS_WALKING ? _active->_phase : 0;
	}
};

}
