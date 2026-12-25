#pragma once

#include <array>

namespace OpenXcom
{

/// Unit-table choices resolved for one pose. The full and half-size grids
/// share the same type. A negative barrel count leaves the choice to the art.
struct VoxelTraits
{
	bool roundTrunk = false, faceHead = false, feminine = false;
	bool drawnTail = false, sweptTail = false, tubeTail = false;
	bool smoothBack = false, waistDrawn = false, slimWaist = false;
	bool earsApart = false, neckNone = false, kneelLow = false;
	bool raised = false, stride = false, slender = false, dome = false;
	bool profiles = false, piecesDropped = false, namedRelief = false;
	bool fieldGun = false;
	bool hullPaint = false, smallTurret = false, boxTank = false, gunSides = false;
	bool wreckTall = false, flatSpecified = false, flies = false;
	int legsPerSide = 0, barrels = -1, turretTurn = 0;
	std::array<unsigned char, 5> gunMount{}; // root, muzzle, height, radius, lateral offset (game voxels)
	int spriteHighlights = 0; // Palette group mask. Kept separate from the legacy geometry bits.

	/// Only diagnostic .job files use the original packed representation.
	int dumpBits() const
	{
		return roundTrunk | faceHead << 1 | drawnTail << 2 | hullPaint << 3
			| legsPerSide << 4 | kneelLow << 7 | (barrels + 1) << 8 | turretTurn << 11
			| smoothBack << 14 | smallTurret << 15 | waistDrawn << 16 | earsApart << 17
			| neckNone << 18 | boxTank << 19 | feminine << 20 | sweptTail << 21
			| gunSides << 22 | piecesDropped << 23 | wreckTall << 24 | flatSpecified << 25
			| flies << 26 | profiles << 27 | slimWaist << 28 | tubeTail << 29 | namedRelief << 30;
	}
};

}
