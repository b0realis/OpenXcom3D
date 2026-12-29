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
 * FirstPersonViewShots.cpp: shots in flight and what they leave behind.
 *
 * Bullets, beams, plasma blobs, rockets with their smoke and thrown items; our own shots leaving
 * the muzzle of the weapon in hand; dual wield's second round; impacts and explosions' sprites;
 * bullet holes and scorch marks; and debris from destroyed tile parts.
 */
#include "FirstPersonView.h"
#include <algorithm>
#include <climits>
#include <map>
#include <cmath>
#include <SDL.h>
#include "../Engine/Game.h"
#include "../Engine/Options.h"
#include "../Engine/Script.h"
#include "FirstPersonApi.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleDamageType.h"
#include "../Mod/RuleItem.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Battlescape/Explosion.h"
#include "../Battlescape/ItemSprite.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/Position.h"
#include "../Battlescape/Projectile.h"
#include "../Battlescape/TileEngine.h"
#include "FirstPersonParticles.h"
#include "FirstPersonViewShared.h"
#include "FirstPersonVoxelModel.h"

namespace OpenXcom
{

/// A pressurized underwater muzzle: the same rule selects its plume and its firing kick.
static bool gasMuzzle(const SavedBattleGame *save, const RuleItem *weapon)
{
	if (!save || save->getDepth() <= 0 || !weapon) return false;
	const auto *look = save->getMod()->getFirstPerson().getItemLook(weapon->getType());
	return look && look->muzzleBubbles > 0 && look->muzzleGasJet;
}

/**
 * The voxel model of an item's kind (see FirstPersonVoxelModel.h): its inventory picture (from
 * BIGOBS.PCK, as the inventory and the weapon in hand show it) given volume, made the first time
 * it's asked for and kept. A kind with no picture gets an empty model.
 * @param item An item of the kind.
 * @return Its model: the faces, and the middle of the picture's opaque pixels.
 */
const FirstPersonView::ItemModel &FirstPersonView::itemModel(BattleItem *item)
{
	const RuleItem *rules = item->getRules();
	auto found = _itemModels.find(rules);
	if (found != _itemModels.end())
	{
		return found->second;
	}
	ItemModel &model = _itemModels[rules];
	model.middle[0] = model.middle[1] = 0.0f;
	SurfaceSet *inventorySprites = _game->getMod()->getSurfaceSet("BIGOBS.PCK");
	if (!inventorySprites)
	{
		return model;
	}

	// The picture, drawn as the inventory draws it (its recolouring scripts), whole at the
	// frame's own place (the hand slot would centre it by the item's size and could push a
	// picture drawn wider than the item off the frame), then given volume.
	drawItemPicture(item, inventorySprites, _save, _itemPicture);
	voxelizePicture(_itemPicture, model.faces, pictureIsPlate(_game->getMod()->getFirstPerson(), item->getRules(), _itemPicture));

	// The middle of its opaque pixels: the point that flies along the game's path.
	int minX = INT_MAX, maxX = -1, minY = INT_MAX, maxY = -1;
	for (int y = 0; y < _itemPicture->getHeight(); ++y)
	{
		for (int x = 0; x < _itemPicture->getWidth(); ++x)
		{
			if (!_itemPicture->getPixel(x, y)) continue;
			minX = std::min(minX, x); maxX = std::max(maxX, x);
			minY = std::min(minY, y); maxY = std::max(maxY, y);
		}
	}
	if (maxX >= 0)
	{
		model.middle[0] = (minX + maxX) / 2.0f;
		model.middle[1] = (minY + maxY) / 2.0f;
	}
	return model;
}

/**
 * Draws a thrown item in flight as its voxel model, at its position on its path: level with the
 * path to start with (the picture's right along it, its depth across it), turning end over end
 * about the axis across the path (ThrownItemSpin turns a second), ThrownItemScale voxels per
 * picture pixel. Its faces that look at the eye are drawn far to near, depth-tested
 * against the world (walls and nearer things hide it), each darkened by how far it turns from
 * the light above and by the light where it is (the game's, lamps, the flashlight and flares, as
 * on units).
 * The work is done in true proportions (heights scaled by ZScale), like the camera.
 * @param current Where it is, in voxels.
 * @param before Where it was a moment ago (which way it flies on the level).
 * @param item The item thrown.
 * @param thrownStart When it left the hand (SDL ticks), for its tumble.
 * @return False if the item has no voxel model (it's then drawn as its sprite).
 */
bool FirstPersonView::drawThrownItem(const Position &current, const Position &before, BattleItem *item, Uint32 thrownStart)
{
	const ItemModel &model = itemModel(item);
	if (model.faces.empty())
	{
		return false;
	}

	// Where it is, and which way it flies on the level.
	const double centre[3] = { (double)current.x, (double)current.y, current.z * ZScale };
	double path[2] = { (double)(current.x - before.x), (double)(current.y - before.y) };
	const double pathLength = std::sqrt(path[0] * path[0] + path[1] * path[1]);
	if (pathLength < 1e-6)
	{
		path[0] = 1.0; path[1] = 0.0; // straight up or down: any level direction will do
	}
	else
	{
		path[0] /= pathLength; path[1] /= pathLength;
	}

	// Its axes in the world, each one picture pixel (or voxel of depth) long: right along the
	// path, down towards the ground, depth across the path; the first two turned end over end.
	const double angle = (SDL_GetTicks() - thrownStart) / 1000.0 * ThrownItemSpin * 2.0 * Pi;
	const double along[3] = { path[0], path[1], 0.0 }, upward[3] = { 0.0, 0.0, 1.0 };
	double stepPerX[3], stepPerY[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		stepPerX[axis] = (along[axis] * std::cos(angle) + upward[axis] * std::sin(angle)) * ThrownItemScale;
		stepPerY[axis] = (along[axis] * std::sin(angle) - upward[axis] * std::cos(angle)) * ThrownItemScale;
	}
	const double stepPerDepth[3] = { path[1] * ThrownItemScale, -path[0] * ThrownItemScale, 0.0 };

	// A mirror image turns the faces' windings round: the sign of the map's determinant tells.
	const double determinant = stepPerX[0] * (stepPerY[1] * stepPerDepth[2] - stepPerY[2] * stepPerDepth[1])
		- stepPerX[1] * (stepPerY[0] * stepPerDepth[2] - stepPerY[2] * stepPerDepth[0])
		+ stepPerX[2] * (stepPerY[0] * stepPerDepth[1] - stepPerY[1] * stepPerDepth[0]);
	const double windingSign = determinant < 0.0 ? -1.0 : 1.0;

	// The light on it, as on units, and where the light comes from (above, a little to the side).
	const float point[3] = { (float)current.x, (float)current.y, (float)current.z };
	const int shade = (int)std::lround(std::clamp(lightAt(point[0], point[1], point[2]) - pointLight(point, nullptr, false)
		- flareLight(point, nullptr, false) * 8.0f, 0.0f, 15.0f));
	const double towardsLight[3] = { 0.30, -0.35, 0.89 };

	// The eye in true proportions, and the view's focal length in pixels.
	const double eye[3] = { _eye[0], _eye[1], _eye[2] * ZScale };
	const double focalLength = focalPixels();

	// Each face that shows: on the screen, with its shaded colour and its distance ahead.
	struct Quad { float depth; double screen[4][2]; Uint8 color; };
	std::vector<Quad> quads;
	quads.reserve(model.faces.size() / 2);
	for (const VoxelFace &face : model.faces)
	{
		// Its corners in the world, and ahead of / right of / above the eye.
		double worldCorners[4][3], ahead[4], toRight[4], above[4];
		bool tooClose = false;
		for (int cornerIndex = 0; cornerIndex < 4 && !tooClose; ++cornerIndex)
		{
			const double pictureX = face.corner[cornerIndex][0] - model.middle[0], pictureY = face.corner[cornerIndex][1] - model.middle[1];
			const double depth = face.corner[cornerIndex][2];
			ahead[cornerIndex] = toRight[cornerIndex] = above[cornerIndex] = 0.0;
			for (int axis = 0; axis < 3; ++axis)
			{
				worldCorners[cornerIndex][axis] = centre[axis] + pictureX * stepPerX[axis] + pictureY * stepPerY[axis] + depth * stepPerDepth[axis];
				const double relative = worldCorners[cornerIndex][axis] - eye[axis];
				ahead[cornerIndex] += relative * _forward[axis];
				toRight[cornerIndex] += relative * _right[axis];
				above[cornerIndex] += relative * _up[axis];
			}
			tooClose = ahead[cornerIndex] < 4.0; // right in front of the camera, as sprites
		}
		if (tooClose)
		{
			continue;
		}

		// Its outward normal and its centre: drawn only if it turns towards the eye.
		double edge1[3], edge2[3], faceNormal[3], faceCentre[3];
		for (int axis = 0; axis < 3; ++axis)
		{
			edge1[axis] = worldCorners[1][axis] - worldCorners[0][axis];
			edge2[axis] = worldCorners[3][axis] - worldCorners[0][axis];
			faceCentre[axis] = (worldCorners[0][axis] + worldCorners[2][axis]) * 0.5;
		}
		faceNormal[0] = (edge1[1] * edge2[2] - edge1[2] * edge2[1]) * windingSign;
		faceNormal[1] = (edge1[2] * edge2[0] - edge1[0] * edge2[2]) * windingSign;
		faceNormal[2] = (edge1[0] * edge2[1] - edge1[1] * edge2[0]) * windingSign;
		if (faceNormal[0] * (faceCentre[0] - eye[0]) + faceNormal[1] * (faceCentre[1] - eye[1]) + faceNormal[2] * (faceCentre[2] - eye[2]) >= 0.0)
		{
			continue;
		}

		// Shading: up to 3 shades darker as it turns from the light, plus the light where it is
		// (within the colour's group of 16 shades).
		const double normalLength = std::sqrt(faceNormal[0] * faceNormal[0] + faceNormal[1] * faceNormal[1] + faceNormal[2] * faceNormal[2]);
		const double lighting = std::max(0.0,
			(faceNormal[0] * towardsLight[0] + faceNormal[1] * towardsLight[1] + faceNormal[2] * towardsLight[2]) / normalLength);
		Quad quad;
		quad.color = shadeColor(face.color, (int)std::lround((1.0 - lighting) * 3.0) + shade);
		quad.depth = (float)((ahead[0] + ahead[2]) * 0.5);
		for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex)
		{
			quad.screen[cornerIndex][0] = axisX() + toRight[cornerIndex] * focalLength / ahead[cornerIndex];
			quad.screen[cornerIndex][1] = axisY() - above[cornerIndex] * focalLength / ahead[cornerIndex];
		}
		quads.push_back(quad);
	}

	// Far to near, each behind whatever is nearer in the world.
	std::sort(quads.begin(), quads.end(), [](const Quad &first, const Quad &second) { return first.depth > second.depth; });
	for (const Quad &quad : quads)
	{
		fillQuadAtDepth(quad.screen, quad.color, quad.depth);
	}
	return true;
}

/**
 * Fills a convex quadrilateral on the view, row by row (a scanline fill): every pixel whose
 * centre lies inside it and where nothing nearer is drawn yet, noting its depth there.
 * @param corners The four corners on the view, in pixels, in order around the edge.
 * @param color Palette colour to fill with.
 * @param depth Its distance ahead of the camera (the depth buffer's measure).
 */
void FirstPersonView::fillQuadAtDepth(const double corners[4][2], Uint8 color, float depth)
{
	if (_gpuRecording)
	{
		gpuRecordQuad(corners, color, depth);
		if (_gpuRecordOnly) return;
	}
	const int width = getWidth(), height = getHeight();

	// The rows it covers: those whose pixel centres lie between its top and bottom corners.
	double top = corners[0][1], bottom = corners[0][1];
	for (int cornerIndex = 1; cornerIndex < 4; ++cornerIndex)
	{
		top = std::min(top, corners[cornerIndex][1]);
		bottom = std::max(bottom, corners[cornerIndex][1]);
	}
	const int firstRow = std::max(0, (int)std::ceil(top - 0.5)), lastRow = std::min(height - 1, (int)std::floor(bottom - 0.5));
	for (int y = firstRow; y <= lastRow; ++y)
	{
		// Where the row's centre line crosses the edges: the leftmost and rightmost crossing.
		const double rowCentreY = y + 0.5;
		double leftX = 1e9, rightX = -1e9;
		for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex)
		{
			const double *edgeStart = corners[cornerIndex], *edgeEnd = corners[(cornerIndex + 1) % 4];
			if ((edgeStart[1] <= rowCentreY && edgeEnd[1] > rowCentreY) || (edgeEnd[1] <= rowCentreY && edgeStart[1] > rowCentreY))
			{
				const double crossX = edgeStart[0] + (rowCentreY - edgeStart[1]) / (edgeEnd[1] - edgeStart[1]) * (edgeEnd[0] - edgeStart[0]);
				leftX = std::min(leftX, crossX);
				rightX = std::max(rightX, crossX);
			}
		}

		// The pixels between the two crossings that nothing nearer covers.
		const int firstColumn = std::max(0, (int)std::ceil(leftX - 0.5)), lastColumn = std::min(width - 1, (int)std::floor(rightX - 0.5));
		Uint8 *screenRow = getRaw(0, y);
		float *depthRow = &_depthBuffer[y * width];
		for (int x = firstColumn; x <= lastColumn; ++x)
		{
			if (depth >= depthRow[x]) continue;
			screenRow[x] = color;
			depthRow[x] = depth;
			if (_heldTest) _heldTest[y * width + x] = depth;
		}
	}
}

/**
 * Draws a Doom free grenade in flight (see setFreeGrenade): tumbling like a thrown item, where it
 * is now: moved on along its velocity from where it was last set (at most a twentieth of a second
 * on, the flight's own steps come about that often), so it flies smoothly between them. One
 * with no inventory picture to give it a model isn't drawn.
 */
void FirstPersonView::drawFreeGrenade()
{
	if (!_freeGrenade)
	{
		return;
	}
	const float seconds = std::min(0.05f, (SDL_GetTicks() - _freeGrenadeTick) / 1000.0f);
	const Position current((int)std::floor(_freeGrenadePos[0] + _freeGrenadeVelocity[0] * seconds), (int)std::floor(_freeGrenadePos[1] + _freeGrenadeVelocity[1] * seconds),
		(int)std::floor(_freeGrenadePos[2] + _freeGrenadeVelocity[2] * seconds));
	const Position before((int)std::floor(current.x - _freeGrenadeVelocity[0] * 0.05f), (int)std::floor(current.y - _freeGrenadeVelocity[1] * 0.05f), current.z);
	drawThrownItem(current, before, _freeGrenade, _freeGrenadeStart);
	// One that burns sheds embers on its way, as a round of fire does (see spawnTrailSegment): about one a frame.
	if (_particlesOn && burnsInFlight(_freeGrenade) && SDL_GetTicks() != _freeGrenadeEmberTick)
	{
		typedef FirstPersonParticles P;
		_freeGrenadeEmberTick = SDL_GetTicks();
		P::Particle ember;
		ember.pos[0] = (float)current.x + _particles.random(-1, 1); ember.pos[1] = (float)current.y + _particles.random(-1, 1); ember.pos[2] = (float)current.z;
		ember.vel[0] = _particles.random(-3, 3); ember.vel[1] = _particles.random(-3, 3); ember.vel[2] = _particles.random(2, 8);
		ember.age = 0; ember.gravity = 0; ember.drag = 0; ember.group = P::EFFECT;
		ember.life = _particles.random(0.3f, 0.7f); ember.color = _colors.fire[(int)_particles.random(0, 2.99f)];
		ember.size = 2; ember.kind = P::GLOW;
		_particles.add(ember);
	}
}

/**
 * Whether a thrown item burns on its way: a grenade whose damage is fire (a mod's Molotov cocktail, an
 * incendiary grenade). Such a one sheds embers in flight and, with "Coloured lights", lights what it passes.
 */
bool FirstPersonView::burnsInFlight(const BattleItem *item)
{
	const RuleItem *rule = item ? item->getRules() : nullptr;
	return rule && (rule->getBattleType() == BT_GRENADE || rule->getBattleType() == BT_PROXIMITYGRENADE)
		&& rule->getDamageType() && rule->getDamageType()->ResistType == DT_IN;
}

/**
 * Draws what flies and what explodes, as sprites and dots in the world: a thrown item (its own
 * sprite, at the game's position), the head of a shot in flight (a dot, blob or flame with its
 * streak; beams are drawn as lines by drawBeams), dual wield's second round, and the explosions with the
 * game's own animations (X1.PCK for big ones, HIT.PCK for hits, SMOKE.PCK for puffs), each
 * frame dissolving smoothly into the next.
 */
void FirstPersonView::drawProjectilesAndExplosions()
{
	if (!_map)
	{
		return;
	}
	Mod *mod = _game->getMod();
	// A Doom free grenade in flight (the 3D view's own throw).
	drawFreeGrenade();
	// The game's one projectile in flight.
	if (Projectile *projectile = flyingProjectile())
	{
		if (BattleItem *item = projectile->getItem())
		{
			// A thrown item: as its voxel model, tumbling; one with no inventory picture as its
			// sprite as the map draws it, put into the sprite buffer at (16, 8) and stood at the
			// item's position in the world.
			if (!drawThrownItem(projectile->getPosition(0), projectile->getPosition(-4), item, _thrownStart))
			{
				const Position position = projectile->getPosition();
				const double world[3] = { (double)position.x, (double)position.y, (double)position.z };
				ItemSprite itemSprite(_spriteBuffer, mod, _save, _save->getAnimFrame());
				_spriteBuffer->clear();
				itemSprite.draw(item, 16, 8, 0);
				drawSpriteSmooth(_spriteBuffer, 32, 34, world, 4.0, 0); // like Map: the voxel sits at sprite pixel (16, 26)
			}
		}
		else if (_shotTrail != TRAIL_BEAM) // beams are drawn as lines
		{
			// The head of the shot: a small dot for bullets, a glowing blob for plasma, a flame for
			// rockets, with its streak behind it, all as big as its calibre.
			float head[3];
			shotHead(projectile, head);
			drawShotDot(head, _shotTrailOrigin, _shotTrail, _shotTrailColor, _shotCalibre);
		}
	}
	if (_map->getPartnerProjectile() && _partnerTrail != TRAIL_BEAM)
	{
		drawShotDot(_partnerHead, _partnerOrigin, _partnerTrail, _partnerColor, _partnerCalibre); // dual wield: the other gun's round
	}
	// Explosions step through their frames on the game's clock; each frame dissolves into the
	// next over the time frames have been lasting. First forget the clocks of explosions that
	// are over.
	const Uint32 now = SDL_GetTicks();
	for (auto entry = _explosionClocks.begin(); entry != _explosionClocks.end(); )
	{
		const auto &explosions = *_map->getExplosions();
		entry = std::find(explosions.begin(), explosions.end(), entry->first) == explosions.end()
			? _explosionClocks.erase(entry) : std::next(entry);
	}
	for (const Explosion *explosion : *_map->getExplosions())
	{
		const int frame = explosion->getCurrentFrame();
		if (frame < 0)
		{
			continue; // not started yet
		}
		// (a hit that burst a body, setting "Obliteration", shows its hit animation too, with the body's blood's cloud round
		// it: a player, GitHub issue #291, "id revert the removed impact"; the owner: "Bring it back, along with blood cloud")
		// When the frame changes, note how long the last one lasted (15..250 ms): the next
		// frame takes as long to dissolve in. The blend is how far into that dissolve we are.
		FrameClock &clock = _explosionClocks.try_emplace(explosion, FrameClock{ frame, now, 0 }).first->second;
		if (frame != clock.frame)
		{
			clock.length = std::clamp<Uint32>(now - clock.since, 15, 250);
			clock.frame = frame;
			clock.since = now;
		}
		const double blend = clock.length ? std::min(1.0, (now - clock.since) / (double)clock.length) : 0.0;
		// The game's sprite for this frame and the next: none after the explosion's own last
		// frame (the frames after it in the set are another animation's: a bullet's hit fading
		// into the start of another weapon's looked like a second explosion).
		const Position position = shownAt(explosion); // (a burst unit's own blast where it burst, see shiftExplosion)
		const double world[3] = { (double)position.x, (double)position.y, (double)position.z };
		SurfaceSet *spriteSet = mod->getSurfaceSet(explosion->isBig() ? "X1.PCK" : explosion->isHit() ? "HIT.PCK" : "SMOKE.PCK");
		const Surface *sprite = spriteSet->getFrame(frame);
		if (!sprite)
		{
			continue;
		}
		const Surface *nextSprite = frame + 1 <= explosion->getLastFrame() && frame + 1 < (int)spriteSet->getTotalFrames() ? spriteSet->getFrame(frame + 1) : nullptr;
		// Anchored where the isometric map anchors them: a big explosion by its centre, a hit
		// at (15, 25), a puff at (15, 15). They are depth-tested as if 24 (big) or 12 voxels
		// nearer, so the walls and floor they burst against don't cut them.
		if (explosion->isBig())
		{
			drawSpriteBlend(sprite, nextSprite, blend, sprite->getWidth() / 2, sprite->getHeight() / 2, world, 24.0, 0);
		}
		else
		{
			drawSpriteBlend(sprite, nextSprite, blend, 15, explosion->isHit() ? 25 : 15, world, 12.0, 0);
		}
	}
	drawChainFireballs();
}

/**
 * Draws the fireballs of a chain of explosions settled at once rippling through it (setting
 * "Instant chain explosions", see FirstPersonChains.cpp): each sprite a big explosion's, as the
 * map's own blasts are drawn (above), each frame dissolving into the next over the game's frame
 * time.
 */
void FirstPersonView::drawChainFireballs()
{
	if (_chainFireballs.empty())
	{
		return;
	}
	SurfaceSet *spriteSet = _game->getMod()->getSurfaceSet("X1.PCK");
	for (const FirstPerson::ChainFireball &fireball : _chainFireballs)
	{
		const Surface *sprite = fireball.frame >= 0 && fireball.frame < (int)spriteSet->getTotalFrames() ? spriteSet->getFrame(fireball.frame) : nullptr;
		if (!sprite)
		{
			continue;
		}
		const Surface *nextSprite = fireball.frame + 1 <= fireball.lastFrame && fireball.frame + 1 < (int)spriteSet->getTotalFrames() ? spriteSet->getFrame(fireball.frame + 1) : nullptr;
		const double world[3] = { (double)fireball.position.x, (double)fireball.position.y, (double)fireball.position.z };
		drawSpriteBlend(sprite, nextSprite, fireball.blend, sprite->getWidth() / 2, sprite->getHeight() / 2, world, 24.0, 0);
	}
}

/**
 * Leaves a mark where a shot hit: a bullet hole, or a bigger scorch from energy weapons and
 * incendiaries. Only the 400 newest marks are kept.
 * @param pos Where the shot hit, in voxels.
 * @param size How big the mark is (1 for a bullet hole, 3 for a scorch: 0.6 and 1.8 voxels
 * across in the world, from any distance).
 * @param darkness How many shades it darkens the surface.
 */
void FirstPersonView::addDecal(const float pos[3], int size, int darkness)
{
	_decals.push_back({ { pos[0], pos[1], pos[2] }, (Uint8)size, (Uint8)darkness });
	if (_decals.size() > 400)
	{
		_decals.erase(_decals.begin());
	}
}

/// Setting "Gore" (see addGore): the most a stain grows to as drops land on it (a burst's pool stays as big as
/// it is), how near (a share of the two radii) a drop of the same blood lands to join it, and the most stains in a battle
/// (the oldest go first).
const double GoreRadiusMost = 3.0, GoreJoin = 0.75;
const size_t GoreStainsMost = 3000;
// Keep the five-integer save record. The low byte is the colour, bits 8..10
// the surface normal. Hidden stains cannot merge into a visible one (#335).
constexpr int GoreUnseen = 1 << 11;

// A particle lands on the integer face. The game places a body pool
// at the nominal floor instead, which can be a voxel above or below
// the rendered top. Stay in this column and stop at solid cover.
int FirstPersonView::waterTileAt(const float point[3]) const
{
	const int x = (int)std::floor(point[0]), y = (int)std::floor(point[1]), z = (int)std::floor(point[2]);
	if (!_save || x < 0 || y < 0 || z < 0 || x >= 16 * _save->getMapSizeX() || y >= 16 * _save->getMapSizeY() || z >= 24 * _save->getMapSizeZ()) return -1;
	const int index = _save->getTileIndex(Position(x / 16, y / 16, z / 24));
	if (index >= (int)_tileViews.size()) return -1;
	const auto &tile = _tileViews[index];
	const auto *floor = tile.part[O_FLOOR];
	if (!floor || !floor->waterGroups()) return -1;
	const int height = z % 24;
	for (int layer = height; layer >= std::max(0, height - 2); --layer)
	{
		for (int part = O_WESTWALL; part <= O_OBJECT; ++part)
			if (tile.part[part] && tile.part[part]->color[layer][y % 16][x % 16]) return -1;
		const Uint8 raw = floor->color[layer][y % 16][x % 16];
		if (raw) return floor->waterPixel(raw) ? index : -1;
	}
	return -1;
}

/**
 * Setting "Gore": a drop of the blood a unit burst into (setting "Obliteration") met a wall, a floor or a
 * ceiling: it leaves a stain there, in its colour, for the rest of the battle and in the save (SavedBattleGame::getGore),
 * which every view draws (drawDecals; 3DIso with its effects). A drop landing on a stain of the same blood makes it
 * bigger (its area by the drop's) instead: a spray's drops pool into splashes, and a battle keeps few marks. The owner,
 * on GitHub issue #284 (a player: "blood stains from obliteration blood on ceilings, walls, and especially floors would
 * do good, and leave some notable evidence of death without a corpse").
 * The way the face looks is kept with the colour (its bits from 8 up, see drawDecals): a stain shows only where its face can
 * be seen, not through a thin wall on the face behind it.
 * @param pos The point on the face it met, in voxels.
 * @param color The blood's palette colour.
 * @param radius The stain's radius, in voxels (a drop's see GoreDropRadius; a burst's pool on the floor, GorePoolRadius).
 * @param face The way the face looks (0 +x, 1 -x, 2 +y, 3 -y, 4 +z, 5 -z), or -1 if not known.
 */
void FirstPersonView::addGore(const float pos[3], Uint8 color, float radius, int face, bool unseen)
{
	if (!_save || !color || (face == 4 && waterTileAt(pos) >= 0)) return;
	std::vector<int> &gore = _save->getGore();
	const int x = (int)std::lround(pos[0] * 8.0), y = (int)std::lround(pos[1] * 8.0), z = (int)std::lround(pos[2] * 8.0);
	const int colorAndFace = (int)color | ((face >= 0 && face < 6 ? face + 1 : 0) << 8) | (unseen ? GoreUnseen : 0);
	for (size_t at = 0; at + 4 < gore.size(); at += 5)
	{
		if (gore[at + 3] != colorAndFace) continue; // (the same blood on the same way of face)
		const double was = gore[at + 4] / 8.0, dx = (gore[at] - x) / 8.0, dy = (gore[at + 1] - y) / 8.0, dz = (gore[at + 2] - z) / 8.0;
		const double join = (was + radius) * GoreJoin;
		if (dx * dx + dy * dy + dz * dz <= join * join)
		{
			// Limit growth from droplets, never the size or centre of an
			// incoming pool that happens to land over an earlier droplet.
			if (radius > GoreRadiusMost && radius > was)
			{
				gore[at] = x; gore[at + 1] = y; gore[at + 2] = z;
			}
			const double combined = std::min(GoreRadiusMost, std::sqrt(was * was + radius * radius));
			gore[at + 4] = (int)std::lround(std::max({was, double(radius), combined}) * 8.0);
			return;
		}
	}
	if (gore.size() >= GoreStainsMost * 5)
	{
		gore.erase(gore.begin(), gore.begin() + 5);
	}
	gore.insert(gore.end(), { x, y, z, colorAndFace, (int)std::lround(radius * 8.0) });
}

/// Setting "Blood trails" (see drawBlood): a step's drops, at most BloodDropsMost to a place, each BloodDropLeast to
/// BloodDropLeast + BloodDropMore voxels across, scattered up to BloodScatter voxels either way of the tile's middle; from
/// BloodPoolLeast of blood a pool under them, its radius BloodPoolRadius plus BloodPoolGrowth for each square root of the blood
/// past that, at most BloodPoolRadiusMost (a tile is 16 voxels across), of three overlapping lobes so it isn't a perfect circle.
const int BloodDropsMost = 6, BloodPoolLeast = 4;
const double BloodDropLeast = 0.5, BloodDropMore = 0.7, BloodScatter = 5.0;
const double BloodPoolRadius = 1.5, BloodPoolGrowth = 0.8, BloodPoolRadiusMost = 6.5;

/**
 * Setting "Blood trails": the unit whose blood a place is, by its id (see drawBlood), from the battle's units by their ids,
 * kept between frames: made again when the battle has more, a unit spawned or turned.
 * @param id The unit's id.
 * @return The unit, or null.
 */
const BattleUnit *FirstPersonView::bloodUnit(int id)
{
	if (_bloodUnitsCount != _save->getUnits()->size())
	{
		_bloodUnits.clear();
		for (const BattleUnit *unit : *_save->getUnits()) _bloodUnits[unit->getId()] = unit;
		_bloodUnitsCount = _save->getUnits()->size();
	}
	const auto found = _bloodUnits.find(id);
	return found != _bloodUnits.end() ? found->second : nullptr;
}

/**
 * Setting "Blood trails": the blood the wounded left on the floors (FirstPerson::bleed; kept in the save,
 * SavedBattleGame::getBlood), each place drawn on its tile's floor in the colours of its unit's blood (see bloodOf;
 * the game's red for a unit whose corpse shows none), the ground's own light and shade kept: drops for the steps, and
 * once there is enough a pool that grows with it. Each place's drops lie where they lay the last time it was drawn
 * (the same random numbers, from its tile and its unit), each on the surface right there (the top of the first solid
 * voxel going down from GroundPlaneProbe voxels above the floor, as groundPlane finds the ground: on a ramp or a slope
 * the drops lie on its slant, not under it).
 */
void FirstPersonView::drawBlood()
{
	const std::vector<int> &blood = _save->getBlood();
	// (under water it hangs in the water as clouds instead: see bloodInWater, drawSeeThroughSmoke)
	if (blood.empty() || bloodInWater())
	{
		return;
	}
	const std::vector<Uint8> none;
	const int width = getWidth(), height = getHeight();
	for (size_t at = 0; at + 2 < blood.size(); at += 3)
	{
		// (only on a floor the squad has found, as the items lying there: blood on unexplored ground would tell where an
		// unseen wounded alien went before anyone could see it; and only a place on the screen, found once for its
		// drops and pool: its tile's disc at its floor and down a slope's depth)
		const Position tilePos = _save->getTileCoords(blood[at]);
		const Tile *tile = _save->getTile(tilePos);
		if (!tile || blood[at] < 0 || blood[at] >= (int)_tileViews.size() || !_tileViews[blood[at]].discovered)
		{
			continue;
		}
		{
			const double floorHere = tilePos.z * 24.0 + GroundTop - tile->getTerrainLevel();
			bool onScreen = false;
			for (const double drop : { 0.0, (double)GroundPlaneProbe })
			{
				const double middle[3] = { tilePos.x * 16.0 + 8.0, tilePos.y * 16.0 + 8.0, floorHere - drop };
				int left = width, top = height, right = -1, bottom = -1;
				if (groundShadeBox(middle, 12.0, middle[0], middle[1], left, top, right, bottom) && right >= 0 && bottom >= 0 && left < width && top < height) onScreen = true;
			}
			if (!onScreen)
			{
				continue;
			}
		}
		const BattleUnit *unit = bloodUnit(blood[at + 1]);
		const std::vector<Uint8> &colors = unit ? bloodOf(unit) : none;
		Uint32 seed = (Uint32)blood[at] * 2654435761u ^ (Uint32)(blood[at + 1] + 1) * 40503u;
		auto random = [&seed]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
		auto color = [&]() { return colors.empty() ? _colors.blood[random() < 0.5 ? 0 : 1] : colors[std::min(colors.size() - 1, (size_t)(random() * colors.size()))]; };
		const double middleX = tilePos.x * 16.0 + 8.0, middleY = tilePos.y * 16.0 + 8.0, floorZ = tilePos.z * 24.0 + GroundTop - tile->getTerrainLevel();
		auto surfaceAt = [&](double x, double y)
		{
			const int voxelX = (int)std::floor(x), voxelY = (int)std::floor(y), top = (int)std::floor(floorZ) + GroundPlaneProbe;
			if (solidVoxel(voxelX, voxelY, top)) return floorZ;
			for (int z = top - 1; z >= top - 2 * GroundPlaneProbe; --z)
			{
				if (z < 0 || solidVoxel(voxelX, voxelY, z)) return (double)std::max(z + 1, 0);
			}
			return floorZ;
		};
		const int amount = blood[at + 2];
		for (int drop = 0; drop < std::min(amount, BloodDropsMost); ++drop)
		{
			const double dropX = middleX + (random() * 2.0 - 1.0) * BloodScatter, dropY = middleY + (random() * 2.0 - 1.0) * BloodScatter;
			const double centre[3] = { dropX, dropY, surfaceAt(dropX, dropY) };
			const double radius = BloodDropLeast + random() * BloodDropMore;
			drawGroundShade(centre, radius, 0, 1.6f, true, 0, 1 << 30, nullptr, 0.0, color());
		}
		if (amount >= BloodPoolLeast)
		{
			const double radius = std::min(BloodPoolRadiusMost, BloodPoolRadius + BloodPoolGrowth * std::sqrt((double)(amount - BloodPoolLeast + 1)));
			for (int lobe = 0; lobe < 3; ++lobe)
			{
				const double angle = random() * 6.283185307, off = radius * 0.4;
				const double lobeX = middleX + std::cos(angle) * off, lobeY = middleY + std::sin(angle) * off;
				const double centre[3] = { lobeX, lobeY, surfaceAt(lobeX, lobeY) };
				drawGroundShade(centre, radius * 0.75, 0, 2.2f, true, 0, 1 << 30, nullptr, 0.0, color());
			}
		}
	}
}

/**
 * Bullet holes and scorch marks on whatever surface is there, and blackened ground around
 * explosions (and with the setting, the blood on the floors). Drawn before the units, which stand in front of them.
 */
void FirstPersonView::drawDecals()
{
	const int width = getWidth(), height = getHeight();
	const double focalLength = focalPixels(); // in pixels
	const double viewAxisX = axisX(), viewAxisY = axisY(); // where the view axis meets the picture (its middle, but in VR)
	if (Options::fpsBloodTrails)
	{
		drawBlood();
	}
	// Scorched ground around big explosions: up to four shades darker in a soft disc.
	for (const auto &scorch : _scorches)
	{
		const double centre[3] = { scorch.pos[0], scorch.pos[1], scorch.pos[2] };
		drawGroundShade(centre, scorch.radius, 4, 1.4f, true);
	}
	// Each bullet hole or scorch, skipped behind the camera or right in front of it: the pixels
	// whose point in the scene lies within the mark's radius of it, in 3D. A pixel's point is
	// rebuilt from the depth buffer (the distance along the view axis) and the ray through the
	// pixel's middle, in the camera's space (ahead, right, up; heights scaled as the view scales
	// them), where the mark's own point is too. So slopes, edges and whatever stands in front sort
	// themselves out: a unit before the wall, or the sky past a corner, is far from the mark. A
	// mark smaller than half a pixel still darkens the one pixel it falls on, so a far hole is a
	// dot, never nothing (a player's report: holes on objects came and went by range and by luck).
	// (one mark: where it is, its radius in voxels, the shades its core and its edge darken by; a bloodstain, setting
	// "Gore": its colour, at the shade of the surface where that is darker, its core `coreShades` darker still)
	auto drawMark = [&](const double world[3], double radius, int coreShades, int edgeShades, Uint8 stain)
	{
		const double relative[3] = {world[0]-_eye[0], world[1]-_eye[1], (world[2]-_eye[2])*ZScale};
		const auto along = [&](const double axis[3]) {
			return relative[0]*axis[0] + relative[1]*axis[1] + relative[2]*axis[2];
		};
		const double depth = along(_forward);
		// The centre can pass behind the near plane while the forward
		// edge of a large pool is still visible under the camera.
		const bool nearClip = depth < 4.0;
		if (nearClip && (!stain || depth + radius <= 0.0)) return;
		const double markRight = along(_right), markUp = along(_up);
		const double pixelSpan = std::max(0.0, depth) / focalLength;
		const double screenX = nearClip ? -1.0 : viewAxisX + markRight / pixelSpan;
		const double screenY = nearClip ? -1.0 : viewAxisY - markUp / pixelSpan;
		const int centreX = (int)std::floor(screenX), centreY = (int)std::floor(screenY);
		// Only bullet holes and scorches use the close-up size limit. Both
		// renderers test the saved stain radius against the scene depth.
		const double drawnRadius = stain ? radius : std::min(radius, MarkMostOfView * height * pixelSpan * _zoom);
		int reach = 0;
		if (nearClip || (stain && depth <= radius))
		{
			// Reject nearby marks outside the frustum before using a full
			// viewport bound for a sphere crossing the camera plane.
			const double farSpan = (depth + radius) / focalLength;
			if (std::abs(markRight) > radius + farSpan * std::max(viewAxisX, width-viewAxisX) ||
				std::abs(markUp) > radius + farSpan * std::max(viewAxisY, height-viewAxisY)) return;
			reach = std::max({centreX, width-centreX, centreY, height-centreY});
		}
		else if (radius >= pixelSpan * 0.5)
		{
			// The near edge projects farther than radius / pixelSpan,
			// especially when viewed obliquely. Bound the projected sphere.
			double pixels = drawnRadius / pixelSpan;
			if (stain)
			{
				const double offset = std::max(std::abs(markRight), std::abs(markUp)) / depth;
				const double r = radius / depth;
				pixels *= (std::sqrt(1.0 + offset*offset - r*r) + offset*r) / (1.0 - r*r);
			}
			reach = (int)std::ceil(std::min(pixels, double(std::max({centreX,width-centreX,centreY,height-centreY}))));
		}
		// How far a pixel's scene point is from the mark, in voxels.
		auto distanceFromMark = [&](int x, int y)
		{
			const double sceneAhead = (_iso && _isoMarkDepth.size() == _depthBuffer.size() ? _isoMarkDepth : _depthBuffer)[y * width + x]; // (3DIso: the art's own place)
			const double sceneRight = (x + 0.5 - viewAxisX) * sceneAhead / focalLength, sceneUp = (viewAxisY - (y + 0.5)) * sceneAhead / focalLength;
			return std::sqrt((sceneAhead - depth) * (sceneAhead - depth) + (sceneRight - markRight) * (sceneRight - markRight) + (sceneUp - markUp) * (sceneUp - markUp));
		};
		// Darkens a pixel by some shades, within its own colour group (empty black pixels stay); a bloodstain's colour there.
		auto darken = [&](int x, int y, int shades)
		{
			if (_glowMask[y * width + x] & WaterSurface) return;
			Uint8 &pixel = *getRaw(x, y);
			if (!pixel) return;
			if (stain)
			{
				// (within the blood's run of shades: see bloodShaded)
				pixel = bloodShaded(bloodPainted(stain, pixel), shades);
				return;
			}
			pixel = (Uint8)((pixel & 0xF0) | std::min(15, (pixel & 15) + shades));
		};
		if (_gpuRecording)
		{
			// (The card darkens the pixels: a mark smaller than half a pixel only the one it falls on, see below.)
			gpuRecordDecal(screenX, screenY, depth, markRight, markUp, radius, pixelSpan, drawnRadius, reach,
				coreShades, edgeShades, stain);
			if (_gpuRecordOnly) return;
		}

		// The pixel it falls on, as its core, if the scene there is the surface it marks (within
		// its radius and two pixels' span of it, and a voxel more: the camera sees a step's edge or
		// a slope from another angle than the shot came in at): however small or far the mark,
		// it's never lost while its surface shows.
		const bool centreOnScreen = centreX >= 0 && centreY >= 0 && centreX < width && centreY < height;
		if (centreOnScreen && distanceFromMark(centreX, centreY) <= radius + 2.0 * pixelSpan + 1.0)
		{
			darken(centreX, centreY, coreShades);
		}
		if (radius < pixelSpan * 0.5)
		{
			return; // smaller than half a pixel: that one pixel is all of it
		}
		// The rest: every pixel within its radius, with a ragged edge once it's bigger than a
		// pixel. A mark is as big in the world from any distance: a hole 0.6 voxels across, a
		// scorch 1.8. (It was drawn no more than 6 pixels from its middle, however close: the
		// same dot on the screen from one tile away as from three, a pinhole on a wall right
		// before the eye, and the smaller the finer the 3D view's resolution: a player, GitHub
		// issue #230, of a heavy plasma's scorch: "the hole appears big ... with distance, and
		// like a pinhole up close".) Only right against it no more than MarkMostOfView of the
		// view's height from its middle (the radius drawn shrinks to what that spans there, so it
		// stays round), as counted without the zoom: zoomed in, a mark grows with everything
		// round it (GitHub issue #41: zoomed in, the holes looked smaller).
		const int lastX = std::min(width-1, centreX+reach), lastY = std::min(height-1, centreY+reach);
		for (int y = std::max(0, centreY-reach); y <= lastY; ++y)
		{
			for (int x = std::max(0, centreX-reach); x <= lastX; ++x)
			{
				if (x == centreX && y == centreY) continue;
				const double distance = distanceFromMark(x, y);
				if (distance > drawnRadius) continue;
				if (reach > 1 && distance > drawnRadius * 0.6 && dither(x, y) > 0.5f) continue; // ragged edge
				darken(x, y, distance <= drawnRadius * 0.5 ? coreShades : edgeShades);
			}
		}
	};
	// Setting "Gore": the bursts' bloodstains (kept in the save, see addGore), under the newer marks.
	if (Options::fpsObliterationGore)
	{
		// (only a stain on a face the eye is in front of: a mark is a ball round its point, and a stain on the inside of a hull
		// showed on its outside too, in 3DIso on the art outside, which lies a voxel into the wall's tile, and in 3D through a
		// thin wall, and a ceiling's on the floor above in 3DIso (a tester, GitHub issue #300: "blood when on "true
		// isometric", has blood on wrong sides of tiles, the blood on outside of hull sprayed the inside"); the way its face
		// looks is kept from bit 8 up; a stain saved before it was lies on the face between a solid voxel and an open one,
		// found from the voxels as they are now: none found, drawn as it was)
		auto faceOf = [this](const double world[3])
		{
			for (int axis = 0; axis < 3; ++axis)
			{
				const double onFace = std::round(world[axis]);
				if (std::abs(world[axis] - onFace) > 0.01) continue;
				int voxel[3] = { (int)std::floor(world[0]), (int)std::floor(world[1]), (int)std::floor(world[2]) };
				voxel[axis] = (int)onFace;
				const bool ahead = solidVoxel(voxel[0], voxel[1], voxel[2]);
				--voxel[axis];
				if (ahead != solidVoxel(voxel[0], voxel[1], voxel[2])) return axis * 2 + (ahead ? 1 : 0);
			}
			return -1;
		};
		std::vector<int> &gore = _save->getGore();
		for (size_t at = 0; at + 4 < gore.size(); at += 5)
		{
			const double world[3] = { gore[at] / 8.0, gore[at + 1] / 8.0, gore[at + 2] / 8.0 };
			if (gore[at + 3] & GoreUnseen)
			{
				// Discovery alone is stale in a room the squad has already left.
				// Once seen, this becomes an ordinary persistent floor mark.
				const Tile *tile = _save->getTile(Position((int)world[0], (int)world[1], (int)world[2]).toTile());
				if (!tile || (!_save->getDebugMode() && (!tile->isDiscovered(O_FLOOR) || tile->getVisible() <= 0))) continue;
				gore[at + 3] &= ~GoreUnseen;
			}
			const int face = gore[at + 3] >> 8 ? (gore[at + 3] >> 8) - 1 : faceOf(world);
			if (face >= 0 && face < 6 && (_eye[face / 2] - world[face / 2]) * ((face & 1) ? -1.0 : 1.0) <= 0.0) continue;
			drawMark(world, gore[at + 4] / 8.0, 1, 0, (Uint8)gore[at + 3]);
		}
	}
	// A bullet hole's core is darker than its edge (it shows on busy textures such as sand); a scorch is even all over.
	for (const auto &decal : _decals)
	{
		const double world[3] = { decal.pos[0], decal.pos[1], decal.pos[2] };
		drawMark(world, decal.size * MarkRadius, decal.size == 1 ? BulletHoleCoreShades : decal.depth, decal.depth, 0);
	}
}

/**
 * Something on a tile was destroyed (blown up, burnt, shot away): chunks of it fly, in its
 * own colours, and a cloud of dust rises.
 *
 * The particles are thrown with FirstPersonParticles::burst, whose arguments are, in order:
 * where, how many, kind, group, the colours and how many of them, the slowest and fastest
 * speed (voxels per second), the upward bias of the directions, gravity (voxels per second
 * squared, negative rises), drag (share of the speed lost per second), the shortest and
 * longest life (seconds), and the size (pixels at one tile's distance).
 * @param tilePosition The tile it stood on.
 * @param part Which part of the tile it was (O_FLOOR, O_WESTWALL, O_NORTHWALL, O_OBJECT).
 * @param destroyedMapData What it was, before it was destroyed.
 */
void FirstPersonView::spawnDebris(const Position &tilePosition, int part, const MapData *destroyedMapData)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// The chunks' colours: two of the destroyed part's own, picked going up through its voxel
	// model every third layer, in the middle of its solid box (a wall stands along the tile's
	// west or north edge, so the tile's middle is empty), else the first solid voxel anywhere
	// in that layer of the box (a window or a doorway may leave the middle open); dust and
	// smoke colours for any not found.
	const VoxelModel *model = getModel(destroyedMapData);
	Uint8 chunkColors[2] = { _colors.dust, _colors.smoke };
	const int boxMiddleX = (model->min[0] + model->max[0]) / 2, boxMiddleY = (model->min[1] + model->max[1]) / 2;
	for (int z = model->min[2], foundCount = 0; z <= model->max[2] && foundCount < 2; z += 3)
	{
		Uint8 color = model->color[z][boxMiddleY][boxMiddleX];
		for (int y = model->min[1]; !color && y <= model->max[1]; ++y)
		{
			for (int x = model->min[0]; !color && x <= model->max[0]; ++x)
			{
				color = model->color[z][y][x];
			}
		}
		if (color) chunkColors[foundCount++] = color;
	}
	// From where the piece stood (in voxels): walls on the tile's west or north edge, anything
	// else in the middle of the tile; halfway up its solid voxels.
	const float centre[3] = { tilePosition.x * 16.0f + (part == O_WESTWALL ? 1.0f : 8.0f),
		tilePosition.y * 16.0f + (part == O_NORTHWALL ? 1.0f : 8.0f),
		tilePosition.z * 24.0f + (model->min[2] + model->max[2]) * 0.5f };
	// Chunks: thrown out hard (20..80 voxels per second, mostly upwards), falling fast and
	// gone within two seconds.
	_particles.burst(centre, 24, P::LIT, P::EFFECT, chunkColors, 2, 20, 80, 0.6f, 200, 0.4f, 0.8f, 1.8f, 3);
	// Dust: big slow puffs, rising and hanging for a few seconds.
	const Uint8 dustColors[2] = { _colors.dust, _colors.smoke };
	_particles.burst(centre, 10, P::LIT, P::EFFECT, dustColors, 2, 3, 14, 0.5f, -8, 1.2f, 1.5f, 3.0f, 6);
}

/**
 * A round (or a thrown item) at a voxel on its way (Projectile::move, a Doom free grenade's
 * flight): glass filled into a window's opening there (VoxelModel::openingGlass: the game's
 * rounds go through the opening, the 3D view shows a pane in it) breaks, for the rest of the
 * battle, and the opening is left empty, as 1.09 showed it (the owner: "lets implement that you
 * shoot theough window opening as before - but side effect is that glass shatters ... This does
 * not influence any game mechanics"). The glass stands in the wall's own rows, a voxel or two
 * thick, and a path steps through every row it crosses, so it can't slip past.
 * @param voxel Where the round is, in voxels.
 * @param way Which way it goes (any length).
 * @param effects Its shards fly and it's heard (the 3D view shows).
 * @return True if glass broke.
 */
bool FirstPersonView::breakGlassAt(const Position &voxel, const float way[3], bool effects)
{
	Tile *tile = _save && voxel.x >= 0 && voxel.y >= 0 && voxel.z >= 0 ? _save->getTile(voxel.toTile()) : nullptr;
	if (!tile)
	{
		return false;
	}
	const int x = voxel.x % Position::TileXY, y = voxel.y % Position::TileXY, z = voxel.z % Position::TileZ;
	for (const int part : { O_WESTWALL, O_NORTHWALL })
	{
		const MapData *mapData = tile->getMapData((TilePart)part);
		const VoxelModel *model = mapData ? getModel(mapData) : nullptr;
		if (model && model->openingGlass && ((model->lookOnly[z][y] >> x) & 1))
		{
			const float hit[3] = { voxel.x + 0.5f, voxel.y + 0.5f, voxel.z + 0.5f };
			return breakOpeningGlass(tile, part, hit, way, effects);
		}
	}
	return false;
}

/**
 * A blast that harms terrain reached these tiles (TileEngine::explode, with the damage it does
 * to each): the glass filled into the openings of the windows on their sides (each tile's west
 * and north walls, and the walls on its east and south sides, the next tiles') breaks, the whole
 * pane thrown away from the blast.
 * @param center Where the blast went off, in voxels.
 * @param tiles The tiles it reached, with the damage it does to each.
 * @param effects Shards fly and it's heard (the 3D view shows).
 */
void FirstPersonView::blastGlass(const Position &center, const std::map<Tile*, int> &tiles, bool effects)
{
	if (!_save)
	{
		return;
	}
	for (const auto &reached : tiles)
	{
		if (reached.second <= 0) continue;
		const Position at = reached.first->getPosition();
		const std::pair<Position, int> sides[4] = { { at, O_WESTWALL }, { at, O_NORTHWALL }, { at + Position(1, 0, 0), O_WESTWALL }, { at + Position(0, 1, 0), O_NORTHWALL } };
		for (const auto &side : sides)
		{
			Tile *tile = _save->getTile(side.first);
			const MapData *mapData = tile ? tile->getMapData((TilePart)side.second) : nullptr;
			if (!mapData || !getModel(mapData)->openingGlass) continue;
			// Away from the blast: from where it went off to the middle of the wall, halfway up.
			const float way[3] = { side.first.x * 16.0f + (side.second == O_WESTWALL ? 0.5f : 8.0f) - center.x,
				side.first.y * 16.0f + (side.second == O_NORTHWALL ? 0.5f : 8.0f) - center.y, side.first.z * 24.0f + 12.0f - center.z };
			breakOpeningGlass(tile, side.second, nullptr, way, effects);
		}
	}
}

/**
 * Breaks the glass filled into a tile part's window openings, if it's still whole: noted broken
 * for the rest of the battle (in the battle's list, kept in the save: SavedBattleGame::
 * getBrokenGlass; the snapshot shows the part without it from now on, see openedModel), and,
 * with `effects`, its shards fly and it's heard.
 * @param tile The tile.
 * @param part Its wall (O_WESTWALL or O_NORTHWALL).
 * @param hit Where a round went through it, in voxels; null for a blast (the whole pane bursts).
 * @param way Which way the round or the blast went (any length).
 * @param effects Its shards and its sound.
 * @return True if it broke now.
 */
bool FirstPersonView::breakOpeningGlass(Tile *tile, int part, const float hit[3], const float way[3], bool effects)
{
	const int key = _save->getTileIndex(tile->getPosition()) * 4 + part;
	std::vector<int> &broken = _save->getBrokenGlass();
	const auto place = std::lower_bound(broken.begin(), broken.end(), key);
	if (place != broken.end() && *place == key)
	{
		return false;
	}
	broken.insert(place, key);
	const Position at = tile->getPosition();
	Log(LOG_VERBOSE) << "OpenXcom3D: window glass broke at " << at.x << "," << at.y << "," << at.z << (part == O_WESTWALL ? " (west wall)" : " (north wall)")
		<< (hit ? ", a round through it" : ", a blast"); // (for the tests)
	if (effects)
	{
		spawnGlassShards(tile->getPosition(), getModel(tile->getMapData((TilePart)part)), true, false, hit, way, hit ? 1.0f : 1.6f);
	}
	return true;
}

/**
 * A pane of glass breaking: its shards. Pale glass shards from all over it (from some of its
 * voxels), falling, pushed on a little the way the round or the blast went; where a round went
 * through, more of them flying on with it, fast, and a few glints of light; and it's heard (see
 * noteGlassBreak). A pane further than GlassSeenFar from the eye is left out, as debris is.
 * @param tilePosition The tile the pane stands on.
 * @param model The pane's model, whole.
 * @param withOpening The glass filled into its openings (VoxelModel::lookOnly) broke.
 * @param withPane The glass on the game's own voxels broke too (a pane the game destroyed).
 * @param hit Where a round went through, in voxels; null for none.
 * @param way Which way the round or blast went (any length); null for none (they only fall).
 * @param force How hard they're thrown: 1 a round, more for a blast.
 * @return True if shards flew (it had glass that broke, near enough).
 */
bool FirstPersonView::spawnGlassShards(const Position &tilePosition, const VoxelModel *model, bool withOpening, bool withPane, const float hit[3], const float way[3], float force)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// The glass that broke, voxel by voxel (their middles, in the world), and the pane's middle.
	std::vector<std::array<float, 3>> glass;
	float middle[3] = { 0.0f, 0.0f, 0.0f };
	for (int z = 0; z < Position::TileZ; ++z)
	{
		for (int y = 0; y < Position::TileXY; ++y)
		{
			const Uint16 bits = (withOpening ? model->lookOnly[z][y] : 0) | (withPane ? model->glass[z][y] & ~model->lookOnly[z][y] : 0);
			for (int x = 0; x < Position::TileXY; ++x)
			{
				if (!((bits >> x) & 1)) continue;
				glass.push_back({ tilePosition.x * 16.0f + x + 0.5f, tilePosition.y * 16.0f + y + 0.5f, tilePosition.z * 24.0f + z + 0.5f });
				for (int axis = 0; axis < 3; ++axis) middle[axis] += glass.back()[axis];
			}
		}
	}
	if (glass.empty())
	{
		return false;
	}
	for (float &axis : middle) axis /= glass.size();
	const double dx = middle[0] - (_iso ? _isoMiddle[0] : _eye[0]), dy = middle[1] - (_iso ? _isoMiddle[1] : _eye[1]); // (3DIso: from the view's middle)
	if (dx * dx + dy * dy > GlassSeenFar * GlassSeenFar)
	{
		return false;
	}
	noteGlassBreak(hit ? hit : middle);
	// The way as a unit vector (none: no push).
	float direction[3] = { 0.0f, 0.0f, 0.0f };
	const float length = way ? std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]) : 0.0f;
	for (int axis = 0; axis < 3 && length > 0.0f; ++axis) direction[axis] = way[axis] / length;
	// One shard: from a point, pushed the way at a speed (voxels per second) plus a random
	// scatter, under gravity (voxels per second squared), living lifeMin to lifeMax seconds.
	auto shard = [&](const float from[3], float speed, float scatter, float gravity, P::Kind kind, Uint8 color, float lifeMin, float lifeMax, Uint8 size)
	{
		P::Particle particle;
		for (int axis = 0; axis < 3; ++axis)
		{
			particle.pos[axis] = from[axis];
			particle.vel[axis] = direction[axis] * speed + _particles.random(-scatter, scatter);
		}
		particle.age = 0.0f;
		particle.life = _particles.random(lifeMin, lifeMax);
		particle.gravity = gravity;
		particle.drag = 0.5f;
		particle.color = color;
		particle.size = size;
		particle.kind = kind;
		particle.group = P::EFFECT;
		_particles.add(particle);
	};
	// A shard's colour: white two times in three, else pale cyan or grey-blue (lit shards darken
	// with the light, and a blue one turns navy: few of those).
	auto shardColor = [&]() { const float pick = _particles.random(); return _colors.glassShard[pick < 0.66f ? 1 : pick < 0.88f ? 0 : 2]; };
	// From all over the pane: the glass coming down, pushed on a little, for 0.5 to 1.3 seconds;
	// lit by the light where it is, one in four glinting (self-lit) as it falls, one in three bigger.
	const int across = std::min<int>(GlassShardsAcross, (int)glass.size());
	for (int i = 0; i < across; ++i)
	{
		const std::array<float, 3> &from = glass[(size_t)(_particles.random() * glass.size()) % glass.size()];
		const bool glints = _particles.random() < 0.25f;
		shard(from.data(), _particles.random(4.0f, 24.0f) * force, 8.0f * force, 220.0f, glints ? P::GLOW : P::LIT, glints ? _colors.glassShard[1] : shardColor(),
			0.5f, 1.3f, (Uint8)(_particles.random() < 0.33f ? 2 : 1));
	}
	// Where a round went through: a spray flying on with it, and glints catching the light.
	if (hit)
	{
		for (int i = 0; i < GlassShardsAtHit; ++i)
		{
			shard(hit, _particles.random(30.0f, 90.0f), 20.0f, 220.0f, P::LIT, shardColor(), 0.4f, 1.0f, 1);
		}
		for (int i = 0; i < GlassGlints; ++i)
		{
			shard(hit, _particles.random(10.0f, 40.0f), 30.0f, 60.0f, P::GLOW, _colors.glassShard[1], 0.15f, 0.35f, 2);
		}
	}
	return true;
}

/**
 * Notes glass breaking, for the mode's sound (see FirstPersonMode::checkGlassBreak): when, where,
 * and how loud by its distance from the eye (full up close, fading to a quarter at GlassHeardFar).
 * Of breaks at once (a blast, a burst through a row of windows) the loudest is heard.
 * @param at Where, in voxels.
 */
void FirstPersonView::noteGlassBreak(const float at[3])
{
	const double dx = at[0] - _eye[0], dy = at[1] - _eye[1], dz = at[2] - _eye[2];
	const float loudness = std::clamp(1.0f - (float)std::sqrt(dx * dx + dy * dy + dz * dz) / GlassHeardFar, 0.25f, 1.0f);
	const Uint32 now = SDL_GetTicks();
	if (now != _glassBreakTick || loudness > _glassBreakLoudness)
	{
		_glassBreakTick = now;
		std::copy(at, at + 3, _glassBreakAt);
		_glassBreakLoudness = loudness;
	}
}

/**
 * What a shot leaves behind along the bit of its path it flew this frame: nothing for bullets,
 * embers for incendiary rounds, smoke for rockets and other explosives (and white specks that
 * hang along the path for about ten seconds, on land and under the sea), green glow for plasma,
 * sparkles for stun, droplets for acid. Under the sea every shot (and thrown thing) also leaves
 * bubbles that hang in the water for half a minute. The look is _shotTrail, _shotTrailColor and
 * _shotCalibre (spawnPartnerEffects swaps dual wield's second round's in for its own trail).
 * @param from Where the shot was drawn last frame, in voxels.
 * @param to Where it is drawn now, in voxels.
 */
void FirstPersonView::spawnTrailSegment(const float from[3], const float to[3])
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// The bit of path, in voxels. Nothing for a shot that hardly moved, or one that jumped
	// more than 400 voxels (not a real flight).
	const float segment[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
	const float length = std::sqrt(segment[0] * segment[0] + segment[1] * segment[1] + segment[2] * segment[2]);
	if (length < 0.5f || length > 400.0f)
	{
		return;
	}
	// A point part way along it (0 at the start .. 1 at the end).
	auto along = [&](float progress, float out[3])
	{
		for (int axis = 0; axis < 3; ++axis) out[axis] = from[axis] + segment[axis] * progress;
	};
	// One particle for about every 3 voxels flown (a rocket's smoke every 1.5), each at a random
	// spot within its share of the path. A rocket's lasting specks only while there's room for
	// them under SpeckRoom particles in all, so a salvo of rockets leaves the rest of the
	// battle's effects room (the system holds 6000).
	const int steps = std::max(1, (int)(length / (_shotTrail == TRAIL_SMOKE ? 1.5f : 3.0f)));
	const size_t SpeckRoom = 4500;
	const bool specksFit = _particles.all().size() < SpeckRoom;
	for (int step = 0; step < steps; ++step)
	{
		float point[3];
		along((step + _particles.random()) / steps, point);
		P::Particle particle;
		std::copy(point, point + 3, particle.pos);
		particle.age = 0; particle.gravity = 0; particle.drag = 0; particle.group = P::EFFECT;
		// The particle by the kind of trail (a thrown item leaves none, but one that burns: embers, as a round of fire).
		bool keep = true;
		switch (_lastProjectileThrown ? (_lastThrownBurning ? TRAIL_FIRE : TRAIL_NONE) : _shotTrail)
		{
		case TRAIL_FIRE:
			// Embers: drifting up a little, glowing in the hotter fire colours for half a second.
			particle.vel[0] = _particles.random(-3, 3); particle.vel[1] = _particles.random(-3, 3);
			particle.vel[2] = _particles.random(2, 8);
			particle.life = _particles.random(0.3f, 0.7f); particle.color = _colors.fire[(int)_particles.random(0, 2.99f)];
			particle.size = 2; particle.kind = P::GLOW;
			break;
		case TRAIL_SMOKE:
			// Smoke: puffs in two greys, starting a little behind the flame at the head (a rocket
			// flying away would have its newest puffs between it and the eye, over its flame),
			// slowing down and hanging for two to four seconds, bigger for bigger rounds (a
			// rocket's bigger than a cannon shell's).
			for (int axis = 0; axis < 3; ++axis) particle.pos[axis] -= segment[axis] / length * 5.0f;
			particle.vel[0] = _particles.random(-2, 2); particle.vel[1] = _particles.random(-2, 2);
			particle.vel[2] = _particles.random(1, 4);
			particle.life = _particles.random(2.0f, 4.0f);
			particle.color = _particles.random() < 0.6f ? _colors.smoke : shadeColor(_colors.smoke, 2);
			particle.size = (Uint8)std::lround(5.0f + 2.0f * _shotCalibre); particle.kind = P::LIT;
			particle.drag = 0.8f;
			// And two white specks about the spot, hanging there for about ten seconds (see
			// TrailSpeckLifeLeast), drifting a little and greying as they go: the rocket's lasting trail.
			for (int speckIndex = 0; speckIndex < (specksFit ? 2 : 0); ++speckIndex)
			{
				P::Particle speck = particle;
				for (float &coordinate : speck.pos) coordinate += _particles.random(-0.6f, 0.6f);
				speck.vel[0] = _particles.random(-0.4f, 0.4f); speck.vel[1] = _particles.random(-0.4f, 0.4f);
				speck.vel[2] = _particles.random(0.1f, 0.5f);
				speck.life = _particles.random(TrailSpeckLifeLeast, TrailSpeckLifeMost); speck.drag = 0.2f;
				speck.color = _colors.speck; speck.size = 3;
				_particles.add(speck);
			}
			break;
		case TRAIL_PLASMA:
			// Plasma: a glow scattering in every direction, gone within half a second.
			particle.vel[0] = _particles.random(-4, 4); particle.vel[1] = _particles.random(-4, 4);
			particle.vel[2] = _particles.random(-4, 4);
			particle.life = _particles.random(0.2f, 0.5f); particle.color = _shotTrailColor; particle.size = 2; particle.kind = P::GLOW;
			break;
		case TRAIL_STUN:
			// Stun: tiny blinking sparkles, darting about for a moment.
			particle.vel[0] = _particles.random(-6, 6); particle.vel[1] = _particles.random(-6, 6);
			particle.vel[2] = _particles.random(-6, 6);
			particle.life = _particles.random(0.15f, 0.35f); particle.color = _shotTrailColor; particle.size = 1; particle.kind = P::BLINK;
			break;
		case TRAIL_CORROSIVE:
		case TRAIL_ACID:
			// Acid: droplets falling off the path (about every other one).
			particle.vel[0] = _particles.random(-2, 2); particle.vel[1] = _particles.random(-2, 2); particle.vel[2] = 0;
			particle.life = _particles.random(0.4f, 0.8f); particle.gravity = 90;
			particle.color = _shotTrailColor; particle.size = 2; particle.kind = P::LIT;
			keep = _particles.random() < 0.5f;
			break;
		default:
			keep = false; // bullets, darts, harpoons, beams (drawn as lines): no trail
			break;
		}
		if (keep) _particles.add(particle);
		// Under the sea, every other step also leaves a bubble that rises slowly and hangs in
		// the water for half a minute.
		if (_colors.underwater && (step % 2 == 0))
		{
			P::Particle bubble;
			along((step + _particles.random()) / steps, bubble.pos);
			for (float &coordinate : bubble.pos) coordinate += _particles.random(-1.0f, 1.0f);
			bubble.vel[0] = _particles.random(-0.6f, 0.6f); bubble.vel[1] = _particles.random(-0.6f, 0.6f);
			bubble.vel[2] = _particles.random(0.8f, 2.5f);
			bubble.age = 0; bubble.life = _particles.random(22.0f, 34.0f); bubble.gravity = 0; bubble.drag = 0.05f;
			bubble.color = _colors.bubble; bubble.size = (Uint8)(1 + (int)(_particles.random() * 2.0f)); // 1..2
			bubble.kind = P::BUBBLE; bubble.group = P::EFFECT;
			_particles.add(bubble);
		}
	}
}

/**
 * Draws a line in the world (a laser beam, a shot's streak), depth-tested, faded by dithering;
 * it glows (its pixels feed the bloom), or with glows off (a hitbox's outline, the path of a
 * throw: setting "Glowing outlines") it's a plain line. It's a set number of pixels thick, or,
 * given a width in the world, as thick as that width looks at each point of it (thicker up
 * close, at least a pixel, at most the set number).
 * @param from, to The line's ends, in voxels.
 * @param color Its palette colour.
 * @param thickness How thick it is on the screen, in pixels (with a width in the world: at most).
 * @param opacity 1 solid .. 0 gone (dithered): a beam fading out.
 * @param worldWidth Its width in the world, in voxels (0: none, the set thickness all along).
 * @param bandTop, bandBottom Only the screen rows from bandTop up to (not including) bandBottom
 *        are drawn (a band of the view, see replayDrawList): the same pixels as drawn whole.
 * @param glows Whether its pixels shine (feed the bloom).
 * @param overEverything Drawn over whatever is there, not depth-tested (a marker such as the
 *        units' facing rings, see drawFacing).
 * @param mark A mark, not part of the world (a hitbox's line): night vision leaves its colour (a player, GitHub issue #152).
 * @param isoLevel 3DIso: the level the line is on, not drawn where the map draws something of a level above it (see
 *        isoAboveLevel): a hitbox's, its unit's level; -1, each point its own (see isoLevelOf). Its depth alone let it through the
 *        floor of the room above: a floor's art is pushed back so that it hides no unit on its own level (see isoArtAlong),
 *        and a unit under it showed through it as its outline and the outline's glow, where the map shows the floor whole
 *        (a player, GitHub issue #300: "view showing moving units through walls still seems to happen, seems more likely in
 *        DEEP interiors"). Not for a line over everything.
 */
void FirstPersonView::drawLine3D(const float from[3], const float to[3], Uint8 color, int thickness, float opacity, float worldWidth, int bandTop, int bandBottom, bool glows,
	bool overEverything, bool mark, int isoLevel)
{
	if (_isoLayerPart == 2) return; // (3DIso's layer, its flat parts' go: its lines are drawn by the card, see _isoLayerPart)
	const int width = getWidth(), height = getHeight();
	const double focalLength = focalPixels(); // in pixels
	// Clip the line against a near plane 3 voxels in front of the eye (depth along the view
	// direction, in true proportions), so a beam from right beside the camera still draws.
	double start[3] = { from[0], from[1], from[2] }, end[3] = { to[0], to[1], to[2] };
	auto depthOf = [&](const double point[3])
	{
		return (point[0] - _eye[0]) * _forward[0] + (point[1] - _eye[1]) * _forward[1] + (point[2] - _eye[2]) * ZScale * _forward[2];
	};
	const double nearZ = 3.0, startDepth = depthOf(start), endDepth = depthOf(end);
	if (startDepth < nearZ && endDepth < nearZ) return;
	if (startDepth < nearZ || endDepth < nearZ)
	{
		// Move the end behind the near plane to where the line crosses it.
		const double cut = (nearZ - startDepth) / (endDepth - startDepth); // how far along the line it crosses
		double *clipped = startDepth < nearZ ? start : end;
		for (int axis = 0; axis < 3; ++axis) clipped[axis] = start[axis] + (end[axis] - start[axis]) * cut;
	}
	// Both ends on the screen (x, y in pixels, and depth); one pixel step at a time from one to
	// the other, giving up on absurdly long lines.
	double startX, startY, startZ, endX, endY, endZ;
	if (!projectToScreen(start, startX, startY, startZ) || !projectToScreen(end, endX, endY, endZ)) return;
	const int steps = std::max(1, (int)std::max(std::abs(endX - startX), std::abs(endY - startY)));
	if (steps > 4000) return;
	if (_gpuRecording)
	{
		gpuRecordLine(startX, startY, startZ, endX, endY, endZ, steps, color, thickness, opacity, worldWidth, glows, overEverything, false, false, mark);
		if (_gpuRecordOnly) return;
	}
	if (!overEverything) gpuNeedDepth();
	// (3DIso: the map's order by levels, see isoAboveLevel; on the map's slant the picture is parallel, so a point's height
	// goes along the line on the screen as in the world)
	const bool levelled = _iso && !overEverything;
	for (int step = 0; step <= steps; ++step)
	{
		const double progress = (double)step / steps;
		const int pointLevel = !levelled ? -1 : isoLevel >= 0 ? isoLevel : isoLevelOf(start[2] + (end[2] - start[2]) * progress);
		const int x = (int)(startX + (endX - startX) * progress), y = (int)(startY + (endY - startY) * progress);
		const float depth = (float)(1.0 / (1.0 / startZ + (1.0 / endZ - 1.0 / startZ) * progress)); // depth is linear in 1/z on screen
		// How thick it is here: the set thickness, or its width in the world as it looks here.
		const int pointThickness = worldWidth > 0.0f ? std::clamp((int)std::lround(worldWidth * focalLength / depth), 1, thickness) : thickness;
		// A square of that many pixels across around the point; in front of the scene (with a
		// voxel to spare, so a beam grazing a wall still shows), dithered by opacity.
		for (int offsetY = 0; offsetY < pointThickness; ++offsetY)
		{
			for (int offsetX = 0; offsetX < pointThickness; ++offsetX)
			{
				const int pixelX = x + offsetX - pointThickness / 2, pixelY = y + offsetY - pointThickness / 2;
				if (pixelX < 0 || pixelY < std::max(0, bandTop) || pixelX >= width || pixelY >= std::min(height, bandBottom)
					|| (!overEverything && depth >= _depthBuffer[pixelY * width + pixelX] + 1.0f)) continue;
				if (pointLevel >= 0 && isoAboveLevel((size_t)pixelY * width + pixelX, pointLevel)) continue;
				if (opacity < 1.0f && dither(pixelX, pixelY) >= opacity) continue;
				*getRaw(pixelX, pixelY) = color;
				_glowMask[pixelY * width + pixelX] = glows ? 1 : 0;
				if (_heldTest) _heldTest[pixelY * width + pixelX] = overEverything ? 0.0f : -depth; // (below 0: with the voxel to spare)
				if (mark) _ownColours[pixelY * width + pixelX] = 2; // (a mark keeps its colour under night vision: see washBands)
			}
		}
	}
}

/**
 * How big a shot and its muzzle flash are drawn, its calibre: 1 for a rifle's, less for a
 * pistol's, more for a heavy weapon's, so pistol, rifle, auto-cannon and heavy cannon (and laser
 * pistol, laser rifle and heavy laser...) each fire a bigger round than the last. It's the
 * kind of gun, by how it's carried (in one hand 0.75, a rifle in two hands 1, a heavy weapon
 * two squares wide or built in 1.25), times the square root of the round's power against a
 * rifle's of the same kind (bullets 30, lasers 60, plasma 80, explosives, fire, stun and acid
 * 60): 0.5 to 2.
 * @param weapon What fired it (null if unknown).
 * @param ammo What it fired (null: the weapon itself, a laser).
 * @return The calibre.
 */
float FirstPersonView::shotCalibre(const RuleItem *weapon, const RuleItem *ammo)
{
	const RuleItem *round = ammo ? ammo : weapon;
	if (!round)
	{
		return 1.0f;
	}
	float build = 1.0f;
	if (weapon && (weapon->isFixed() || weapon->getInventoryWidth() >= 2))
	{
		build = 1.25f;
	}
	else if (weapon && !weapon->isTwoHanded())
	{
		build = 0.75f;
	}
	const RuleDamageType *damage = round->getDamageType();
	float riflePower = 30.0f; // bullets and the like
	switch (damage ? damage->ResistType : DT_NONE)
	{
	case DT_PLASMA: riflePower = 80.0f; break;
	case DT_LASER: case DT_HE: case DT_IN: case DT_STUN: case DT_ACID: riflePower = 60.0f; break;
	default: break;
	}
	return std::clamp(build * std::sqrt(std::max(1, round->getPower()) / riflePower), 0.5f, 2.0f);
}

namespace
{

/**
 * Which skills a weapon's shots are aimed with (its accuracy multiplier): does the firing skill
 * count, the throwing skill, any other? The original games' default (not set by a mod): firing.
 * @param weapon The weapon.
 * @param firing Gets whether the firing skill counts.
 * @param throwing Gets whether the throwing skill counts.
 * @param other Gets whether any other stat counts (melee, strength, reactions...).
 */
void aimingSkills(const RuleItem *weapon, bool &firing, bool &throwing, bool &other)
{
	const RuleStatBonus *accuracy = weapon->getAccuracyMultiplierRaw();
	firing = !accuracy || !accuracy->isModded();
	throwing = other = false;
	if (firing)
	{
		return;
	}
	for (const auto &bonus : *accuracy->getBonusRaw())
	{
		const bool counts = std::any_of(bonus.second.begin(), bonus.second.end(), [](float coefficient) { return coefficient != 0.0f; });
		if (bonus.first == "firing") firing = firing || counts;
		else if (bonus.first == "throwing") throwing = throwing || counts;
		else other = other || counts;
	}
}

} // namespace

/**
 * Is a weapon launched by hand, no powder in it: a bow, a blowpipe, javelins, a whip's lash? The
 * big mods aim those with the throwing skill and none of the firing skill (the weapon's accuracy
 * multiplier), and the original games' guns all use firing. (Crossbows and the like aim with
 * firing: see flyingShot.)
 * @param weapon The weapon (null: no).
 * @return True if its shots are aimed with the throwing skill and not the firing skill.
 */
bool FirstPersonView::handLaunched(const RuleItem *weapon)
{
	if (!weapon)
	{
		return false;
	}
	bool firing, throwing, other;
	aimingSkills(weapon, firing, throwing, other);
	return throwing && !firing;
}

/**
 * Does a shot fly as an object, with no powder in it (an arrow, a dart, a bolt, a javelin)? It
 * has no muzzle flash, lights nothing up and barely kicks; and it flies as a white streak
 * (TRAIL_FLYING) unless what it carries has a look of its own (a burning arrow: see trailFor).
 * The item table (`firstPerson: items:`, shot: object or powder) decides first, the weapon's
 * entry, then the ammo's. Otherwise it's a shot from a weapon launched by hand (see
 * handLaunched), or one whose projectile picture (the ammo's, else the weapon's, as the game
 * picks it) the mod drew for those: a mod draws an arrow once, so a crossbow firing the bows'
 * arrow fires an arrow too. A picture counts when more of the weapons firing it are aimed by
 * throwing alone than by the firing skill (the big mods reuse their pictures widely: a whip's
 * lash, a firecracker and a rifle's round may share one, while the bows' arrow is fired mostly
 * by bows).
 * @param ammo The ammo fired (null if unknown).
 * @param weapon The weapon that fired it (null if unknown).
 * @return True for an object flying.
 */
bool FirstPersonView::flyingShot(const RuleItem *ammo, const RuleItem *weapon)
{
	// The item table first: the weapon's entry, then the ammo's.
	const RuleFirstPerson &table = _game->getMod()->getFirstPerson();
	for (const RuleItem *item : { weapon, ammo })
	{
		const RuleFirstPerson::ItemLook *look = item ? table.getItemLook(item->getType()) : nullptr;
		if (look && look->shot != RuleFirstPerson::SHOT_AUTO) return look->shot == RuleFirstPerson::SHOT_OBJECT;
	}
	if (handLaunched(weapon))
	{
		return true;
	}
	// The pictures drawn for objects, found once: each picture's ranged weapons (by the pictures
	// of the rounds they fire) counted, those aimed by throwing alone against those aimed with
	// the firing skill.
	if (!_flyingSpritesFound)
	{
		_flyingSpritesFound = true;
		std::map<int, int> thrownVotes, firedVotes;
		const Mod *mod = _game->getMod();
		for (const std::string &type : mod->getItemsList())
		{
			const RuleItem *rules = mod->getItem(type);
			if (!rules || rules->getBattleType() != BT_FIREARM) continue;
			if (rules->getCostAimed().Time <= 0 && rules->getCostSnap().Time <= 0 && rules->getCostAuto().Time <= 0) continue; // no shots (a melee weapon on ammo)
			bool firing, throwing, other;
			aimingSkills(rules, firing, throwing, other);
			std::set<int> sprites;
			const std::vector<const RuleItem*> *ammoTypes = rules->getPrimaryCompatibleAmmo();
			if (!ammoTypes || ammoTypes->empty())
			{
				sprites.insert(rules->getBulletSprite()); // it fires itself
			}
			else
			{
				for (const RuleItem *ammoType : *ammoTypes)
				{
					sprites.insert(ammoType->getBulletSprite() != Mod::NO_SURFACE ? ammoType->getBulletSprite() : rules->getBulletSprite());
				}
			}
			for (int sprite : sprites)
			{
				if (sprite == Mod::NO_SURFACE) continue;
				if (firing) ++firedVotes[sprite];
				else if (throwing && !other) ++thrownVotes[sprite];
			}
		}
		for (const auto &[sprite, votes] : thrownVotes)
		{
			if (votes > firedVotes[sprite]) _flyingSprites.insert(sprite);
		}
	}
	const int sprite = ammo && ammo->getBulletSprite() != Mod::NO_SURFACE ? ammo->getBulletSprite() : weapon ? weapon->getBulletSprite() : Mod::NO_SURFACE;
	return sprite != Mod::NO_SURFACE && _flyingSprites.count(sprite) > 0;
}

/**
 * How a shot looks in flight, from its ammo's damage type: the kind of trail and its colour.
 * Incendiary: embers; high explosive: smoke; laser: a red beam; plasma: a green blob; stun:
 * pale blue sparkles; acid: yellow-green droplets; anything else (bullets and the like): no
 * trail, a spark-coloured dot. An object flying (an arrow, a dart, see flyingShot) that would
 * look like a bullet or a rocket: a white streak (one carrying fire, acid, a shock keeps that
 * look: a burning arrow trails embers). Under the sea lasers are a pale blue, plasma a pale cyan, and
 * darts, harpoons and shells the vivid yellow of the original game's (pale ones would melt into
 * the sand).
 * The colours are the nearest the current palette has. And how big it is (see shotCalibre).
 * @param ammo The ammo fired (null if unknown).
 * @param weapon The weapon that fired it (null if unknown).
 * @param trail Gets the kind of trail.
 * @param color Gets its palette colour.
 * @param calibre Gets how big it's drawn.
 */
void FirstPersonView::trailFor(const BattleItem *ammo, const BattleItem *weapon, Trail &trail, Uint8 &color, float &calibre)
{
	trailFor(ammo ? ammo->getRules() : nullptr, weapon ? weapon->getRules() : nullptr, trail, color, calibre);
}

/**
 * The same, from the ammo's and the weapon's rules (a round noted landing keeps only those, see
 * Map::noteShotLanded).
 */
void FirstPersonView::trailFor(const RuleItem *ammo, const RuleItem *weapon, Trail &trail, Uint8 &color, float &calibre)
{
	const RuleDamageType *damage = ammo ? ammo->getDamageType() : nullptr;
	// The palette colour nearest to a red, green, blue colour (getPalette only reads, but it
	// isn't marked const).
	const SDL_Color *palette = const_cast<FirstPersonView*>(this)->getPalette();
	auto nearest = [palette](int red, int green, int blue) {
		int best = 1, bestDistance = INT_MAX;
		for (int index = 1; index < 256; ++index)
		{
			const int dr = palette[index].r - red, dg = palette[index].g - green, db = palette[index].b - blue;
			if (dr * dr + dg * dg + db * db < bestDistance) { bestDistance = dr * dr + dg * dg + db * db; best = index; }
		}
		return (Uint8)best;
	};
	calibre = shotCalibre(weapon, ammo);
	const auto visual = damage ? _game->getMod()->getFirstPerson().projectileVisual(ammo->getType(), damage->ResistType) : DT_NONE;
	switch (visual)
	{
	case DT_IN: trail = TRAIL_FIRE; color = _colors.fire[1]; break;
	case DT_HE: trail = TRAIL_SMOKE; color = _colors.smoke; break;
	case DT_LASER: trail = TRAIL_BEAM; color = _colors.underwater ? nearest(90, 220, 255) : nearest(255, 40, 30); break;
	case DT_PLASMA: trail = TRAIL_PLASMA; color = _colors.underwater ? nearest(180, 240, 255) : nearest(90, 255, 90); break;
	case DT_STUN: trail = TRAIL_STUN; color = nearest(160, 190, 255); break;
	case DT_ACID:
		trail = _save && FirstPerson::scriptedAcid(_save->getMod(), ammo) ? TRAIL_CORROSIVE : TRAIL_ACID;
		color = nearest(190, 255, 60);
		break;
	default: trail = TRAIL_NONE; color = _colors.underwater ? nearest(244, 240, 20) : _colors.spark; break;
	}
	// An object flying (an arrow, a bolt: see flyingShot) that would look like a bullet or a
	// rocket: a white streak.
	if ((trail == TRAIL_NONE || trail == TRAIL_SMOKE) && flyingShot(ammo, weapon))
	{
		trail = TRAIL_FLYING;
		color = nearest(245, 245, 245);
	}
}

/**
 * Where a shotgun's pellet struck (FirstPerson::pelletLanded, in either view; a player's report:
 * all pellets should impact and show bullet holes): the round's impact there, sparks, chunks, dust
 * and a mark in the look of its ammo (a bullet hole; a scorch from beams, plasma, incendiaries).
 * @param at Where it struck, in voxels.
 * @param from A point further back on its path, for its direction.
 * @param weapon The weapon that fired it.
 * @param ammo Its ammo.
 */
void FirstPersonView::markPelletImpact(const Position &at, const Position &from, const BattleItem *weapon, const BattleItem *ammo)
{
	Trail trail;
	Uint8 color;
	float calibre;
	trailFor(ammo, weapon, trail, color, calibre);
	const float end[3] = { at.x + 0.5f, at.y + 0.5f, at.z + 0.5f }, start[3] = { from.x + 0.5f, from.y + 0.5f, from.z + 0.5f };
	spawnShotImpact(end, start, trail);
}

/**
 * Where a shot ended, if not in a unit (that bleeds or sparks, see watchUnits): sparks, chunks
 * in the colour of what was hit and a puff of dust, and a mark: a bullet hole, or a bigger
 * scorch from beams, plasma and incendiaries. All of it on the surface the view shows there: the
 * game's line of fire can stop on collision voxels the art leaves empty (a craft's walls are
 * thicker than they look), so the shot's line is followed on a little through the view's own
 * world (from 3 voxels back to 12 on), and the mark goes where it meets what is drawn.
 * @param shotEnd Where the game's shot ended, in voxels.
 * @param from Where the shot came from, for its direction.
 * @param trail How it looked in flight (from its damage type).
 */
void FirstPersonView::spawnShotImpact(const float shotEnd[3], const float from[3], Trail trail)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// A chemical splash replaces the sparks and bullet hole. Treat a unit hit
	// at the endpoint and a wall hit at the visible surface found below.
	// A tall unit in the tile below may reach into the impact tile.
	const Position endTile((int)shotEnd[0] / 16, (int)shotEnd[1] / 16, (int)shotEnd[2] / 24);
	const Tile *tile = _save->getTile(endTile);
	if (tile && (tile->getUnit() || (endTile.z > 0 && _save->getTile(endTile - Position(0, 0, 1))->getUnit())))
	{
		if (trail == TRAIL_CORROSIVE) spawnCorrosion(shotEnd, 24, true);
		return;
	}
	// Where the shot's line meets what the view draws (see above): the mark goes on it, the
	// sparks and chunks fly from just in front of it. The search starts
	// ImpactSearchBack voxels back along the shot's line: an object's art can stand further out
	// than its collision shape (the desert's dunes, by 3 voxels and more). A start that is
	// still inside what's drawn (the search would meet it at once, and the mark would sit inside
	// the shape, unseen) moves back as far again, up to where the shot came from.
	float head[3] = { shotEnd[0], shotEnd[1], shotEnd[2] };
	float markAt[3] = { shotEnd[0], shotEnd[1], shotEnd[2] };
	bool surfaceFound = false, wet = false;
	float direction[3] = { shotEnd[0] - from[0], shotEnd[1] - from[1], shotEnd[2] - from[2] };
	const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
	if (length > 1.0f)
	{
		for (float &component : direction) component /= length;
		for (float back = std::min(ImpactSearchBack, length - 0.5f); ; back = std::min(back * 2.0f, length - 0.5f))
		{
			const float start[3] = { shotEnd[0] - direction[0] * back, shotEnd[1] - direction[1] * back, shotEnd[2] - direction[2] * back };
			float surface[3];
			Hit hit;
			if (!visibleSurfaceAlong(start, direction, back + 12.0f, surface, &hit))
			{
				break; // nothing drawn there: the mark stays where the shot ended
			}
			const float found = (surface[0] - start[0]) * direction[0] + (surface[1] - start[1]) * direction[1] + (surface[2] - start[2]) * direction[2];
			if (found > 0.05f || back >= length - 0.5f)
			{
				for (int axis = 0; axis < 3; ++axis)
				{
					markAt[axis] = surface[axis];
					head[axis] = surface[axis] - direction[axis] * 0.3f; // just in front of it
				}
				surfaceFound = true;
				wet = waterHit(hit, direction[2]);
				break;
			}
		}
	}
	// Nothing at all where the shot ended in the open (a player: "Shots make puffs of particles
	// when hitting skybox, they should just vanish"): off into the sky the game's line stops
	// where it leaves the map, in the air. So with no surface drawn along its line there and
	// nothing solid within ImpactSolidReach voxels of where it ended (off the map: nothing),
	// no sparks, no dust, no mark.
	if (!surfaceFound)
	{
		bool solidNear = false;
		const int endX = (int)std::floor(shotEnd[0]), endY = (int)std::floor(shotEnd[1]), endZ = (int)std::floor(shotEnd[2]);
		for (int dz = -ImpactSolidReach; dz <= ImpactSolidReach && !solidNear; ++dz)
		{
			for (int dy = -ImpactSolidReach; dy <= ImpactSolidReach && !solidNear; ++dy)
			{
				for (int dx = -ImpactSolidReach; dx <= ImpactSolidReach && !solidNear; ++dx)
				{
					solidNear = solidVoxel(endX + dx, endY + dy, endZ + dz);
				}
			}
		}
		if (!solidNear)
		{
			Log(LOG_VERBOSE) << "OpenXcom3D: a shot ended in the open, no impact"; // (for the tests)
			return;
		}
	}
	if (trail == TRAIL_CORROSIVE)
	{
		spawnCorrosion(head, 24, true);
		return;
	}
	// Even with particles off, the water must never acquire a bullet hole.
	const bool scorch = trail == TRAIL_BEAM || trail == TRAIL_PLASMA || trail == TRAIL_FIRE;
	if (wet || (!surfaceFound && direction[2] <= 0 && waterTileAt(markAt) >= 0))
	{
		if (!_particlesOn || !Options::fpsParticles) return;
		const Uint8 spray[] = { _colors.rain, _colors.bubble, _colors.snow };
		_particles.burst(head, 9, P::LIT, P::EFFECT, spray, 3, 10, 28, 1.05f, 160, 1.2f, 0.14f, 0.38f, 2);
		if (scorch)
		{
			const Uint8 steam[] = { _colors.snow, _colors.smoke };
			_particles.burst(head, 3, P::WISP, P::EFFECT, steam, 2, 2, 6, 1.1f, -5, 1.6f, 0.4f, 0.8f, 2);
		}
		return;
	}
	const Uint8 debrisColor = debrisColorAt(head);
	const Uint8 sparkColors[3] = { _colors.spark, _colors.fire[1], _colors.fire[0] };
	const Uint8 chunkColors[2] = { debrisColor, shadeColor(debrisColor, 2) };
	const Uint8 dustColors[2] = { _colors.dust, _colors.smoke };
	// Sparks, flying fast and falling, gone within half a second (not from an object flying, an
	// arrow or a dart: it strikes no sparks). (The arguments of burst are explained at spawnDebris.)
	if (trail != TRAIL_FLYING)
	{
		_particles.burst(head, 14, P::GLOW, P::EFFECT, sparkColors, 3, 30, 90, 0.4f, 160, 1.0f, 0.2f, 0.5f, 2);
	}
	// Chunks of what was hit, thrown up and falling back within a second.
	_particles.burst(head, 8, P::LIT, P::EFFECT, chunkColors, 2, 20, 60, 0.6f, 220, 0.5f, 0.6f, 1.1f, 2);
	// A puff of dust, slowly rising, for a second or so.
	_particles.burst(head, 6, P::LIT, P::EFFECT, dustColors, 2, 3, 10, 0.5f, -6, 1.5f, 0.8f, 1.6f, 4);
	// The mark: a scorch (size 3, 6 shades darker) or a bullet hole (size 1, 4 shades darker).
	addDecal(markAt, scorch ? 3 : 1, scorch ? 6 : 4);
}

/**
 * Draws the head of a shot in flight and the streak it leaves behind it, as the original game
 * drew a round with a short trail: a dot and a spark-coloured streak for bullets, a glowing blob
 * for plasma, a flame for rockets and their exhaust; any shot with a trail glows (feeds the
 * bloom), and so do the streaks. An object flying (an arrow, a dart: TRAIL_FLYING) is only a
 * thin white streak, longer, with no dot. Both are as big as the shot's calibre (see
 * shotCalibre): a pistol's round the smallest, then a rifle's, an auto-cannon's, a heavy weapon's. The streak runs back along the
 * path, never further back than where the shot started, solid for its first half and fading for
 * the rest. The dot isn't drawn right in front of the eye (less than 6 voxels away), where it
 * would be a blob of huge pixels.
 * @param head Where the head is, in voxels.
 * @param origin Where the shot started (the muzzle for our own), in voxels.
 * @param trail How the shot looks in flight.
 * @param color The trail's colour.
 * @param calibre How big it is (1 a rifle's).
 */
void FirstPersonView::drawShotDot(const float head[3], const float origin[3], Trail trail, Uint8 color, float calibre)
{
	// Its colours: the dot's rim, middle and centre, and the streak's front and back halves.
	// Bullets their colour (spark-coloured, under the sea yellow); a rocket (or another explosive round) a flame, white-hot in yellow
	// in an orange rim, with a yellow-to-orange streak; incendiary rounds the same, burning
	// redder; the rest the trail's colour, white-hot in the middle (its colour group's brightest
	// shade).
	Uint8 rim = color, middle = color, centre = (Uint8)(color & 0xF0), streakFront = color, streakBack = shadeColor(color, 2);
	switch (trail)
	{
	case TRAIL_SMOKE: rim = _colors.fire[2]; middle = _colors.fire[1]; centre = _colors.fire[0]; streakFront = _colors.fire[1]; streakBack = _colors.fire[2]; break;
	case TRAIL_FIRE: rim = _colors.fire[2]; middle = _colors.fire[1]; centre = _colors.fire[0]; streakFront = _colors.fire[2]; streakBack = _colors.fire[3]; break;
	case TRAIL_FLYING: streakBack = shadeColor(color, 3); break;
	default: break;
	}

	// The streak: its length and width in the world (voxels) by the kind of shot and its
	// calibre, at most as long as the shot has flown; at most 1 + 1.5 x calibre pixels thick.
	const float back[3] = { origin[0] - head[0], origin[1] - head[1], origin[2] - head[2] };
	const float flown = std::sqrt(back[0] * back[0] + back[1] * back[1] + back[2] * back[2]);
	const float streakLength = std::min(flown, (trail == TRAIL_FLYING ? 14.0f : trail == TRAIL_NONE ? 10.0f : trail == TRAIL_SMOKE ? 9.0f : trail == TRAIL_PLASMA ? 7.0f : 6.0f) * calibre);
	if (streakLength > 1.0f)
	{
		float halfway[3], tail[3];
		for (int axis = 0; axis < 3; ++axis)
		{
			halfway[axis] = head[axis] + back[axis] / flown * streakLength * 0.5f;
			tail[axis] = head[axis] + back[axis] / flown * streakLength;
		}
		const float streakWidth = (trail == TRAIL_PLASMA ? 1.6f : trail == TRAIL_SMOKE ? 1.0f : trail == TRAIL_FLYING ? 0.35f : 0.6f) * calibre;
		const int widest = 1 + (int)std::lround(calibre * 1.5f);
		drawLine3D(head, halfway, streakFront, widest, 1.0f, streakWidth);
		drawLine3D(halfway, tail, streakBack, widest, 0.6f, streakWidth * 0.7f);
	}

	// The dot: where the head is on the screen, its size in the world (voxels) by the kind of
	// shot and its calibre, and on the screen a radius in pixels, 1..12. (None for an object
	// flying: the streak is all of it.)
	if (trail == TRAIL_FLYING)
	{
		return;
	}
	const double world[3] = { head[0], head[1], head[2] };
	double screenX, screenY, depth;
	if (!projectToScreen(world, screenX, screenY, depth) || depth < 6.0)
	{
		return;
	}
	const int width = getWidth(), height = getHeight();
	const double focalLength = focalPixels(); // in pixels
	const double size = (trail == TRAIL_PLASMA ? 3.5 : trail == TRAIL_SMOKE ? 1.1 : 0.9) * calibre;
	const int radius = std::clamp((int)std::lround(size * focalLength / depth * 0.5), 1, 12);
	if (_gpuRecording)
	{
		gpuRecordDisc(screenX, screenY, radius, depth, 0.0f, rim, centre, middle, 0.4f, 0.7f, trail != TRAIL_NONE ? 1 : 0);
		if (_gpuRecordOnly) return;
	}
	// A round dot, depth-tested: the inner 40% in the centre colour, out to 70% the middle one,
	// the rest the rim.
	for (int y = (int)screenY - radius; y <= (int)screenY + radius; ++y)
	{
		for (int x = (int)screenX - radius; x <= (int)screenX + radius; ++x)
		{
			const double distance = std::sqrt((x - screenX) * (x - screenX) + (y - screenY) * (y - screenY));
			if (distance > radius || x < 0 || y < 0 || x >= width || y >= height || depth >= _depthBuffer[y * width + x]) continue;
			*getRaw(x, y) = distance < radius * 0.4 ? centre : distance < radius * 0.7 ? middle : rim;
			if (trail != TRAIL_NONE) _glowMask[y * width + x] = 1;
		}
	}
}

/**
 * Draws a laser beam: a coloured sheath round a white-hot core (its colour group's brightest
 * shade), each as thick as its width in the world looks where it is (thicker up close), the
 * widths by the calibre (see shotCalibre): a laser pistol's beam the thinnest, a heavy laser's
 * the widest; the sheath at most 2 (pistol) to 4 (heavy) pixels, the core 1 or 2.
 * @param from, to The beam's ends, in voxels.
 * @param color Its colour.
 * @param calibre How big the shot is (1 a rifle's).
 * @param opacity 1 solid .. 0 gone (a beam fading out).
 */
void FirstPersonView::drawBeam(const float from[3], const float to[3], Uint8 color, float calibre, float opacity)
{
	drawLine3D(from, to, color, (int)std::lround(1.5f + 1.5f * calibre), opacity, 0.3f * calibre);
	drawLine3D(from, to, (Uint8)(color & 0xF0), calibre > 1.25f ? 2 : 1, opacity, 0.12f * calibre);
}

/**
 * Dual wield: the other gun's round, fired with ours (Map::getPartnerProjectile). It is drawn
 * from the other gun's muzzle on a straight line to where it lands, with its trail; it kicks
 * the view and lights up the room too, and lands with sparks, a hole or a beam like any of our
 * shots. Called once per frame, from updateParticles.
 */
void FirstPersonView::spawnPartnerEffects()
{
	const Projectile *partner = _map ? _map->getPartnerProjectile() : nullptr;
	if (partner != _lastPartnerShot)
	{
		// The last round has landed: sparks and a mark where it ended, and a laser leaves its
		// beam fading out (not one flying on after its shot ended, a miss leaving the map).
		const auto &strays = _map ? _map->getStrays() : std::vector<Projectile*>();
		// (One followed before the view stopped drawing ended unseen, see followShots.)
		if (_lastPartnerShot && !_shotsResumed && std::find(strays.begin(), strays.end(), _lastPartnerShot) == strays.end())
		{
			spawnShotImpact(_partnerHead, _partnerOrigin, _partnerTrail);
			if (_partnerTrail == TRAIL_BEAM)
			{
				_beams.push_back({ { _partnerOrigin[0], _partnerOrigin[1], _partnerOrigin[2] },
					{ _partnerHead[0], _partnerHead[1], _partnerHead[2] }, SDL_GetTicks(), _partnerColor, _partnerCalibre });
			}
		}
		if (partner)
		{
			// A new round: the game's path, from its first voxel to its last (all in voxels).
			const Position firedFrom = partner->getPosition(-100000), landsAt = partner->getPosition(100000);
			float origin[3] = { (float)firedFrom.x, (float)firedFrom.y, (float)firedFrom.z };
			std::copy(origin, origin + 3, _partnerFrom);
			_partnerLength = std::max(1.0f, (float)std::sqrt(Position::distanceSq(firedFrom, landsAt)));
			// Drawn from the other gun's muzzle on the screen, 12 voxels out along the ray
			// through it: the offset from the game's start, which shrinks to nothing at the
			// impact (see the head below).
			std::fill(_partnerOffset, _partnerOffset + 3, 0.0f);
			if (_offHandMuzzleValid)
			{
				double rayDirection[3];
				getRayDirection((int)_offHandMuzzleScreen[0], (int)_offHandMuzzleScreen[1], rayDirection);
				for (int axis = 0; axis < 3; ++axis)
				{
					origin[axis] = (float)(_eye[axis] + rayDirection[axis] * 12.0);
					_partnerOffset[axis] = origin[axis] - _partnerFrom[axis];
				}
			}
			std::copy(origin, origin + 3, _partnerOrigin);
			std::copy(origin, origin + 3, _partnerHead);
			// Its look in flight, when it left (the weapon in hand flashes), the muzzle flash
			// lighting up the room, and the kick: by the ammo's power, 0.5 to 2.5 degrees,
			// adding up to at most 6 (not in a helmet camera's view: the round is the soldier
			// we look through's, see beginShot).
			trailFor(partner->getAmmo(), partner->getWeapon(), _partnerTrail, _partnerColor, _partnerCalibre);
			_partnerShotTick = SDL_GetTicks();
			_partnerShotAmmo = partner->getAmmo() ? partner->getAmmo()->getRules() : nullptr;
			const float power = partner->getAmmo() ? (float)partner->getAmmo()->getRules()->getPower() : 30.0f;
			const bool flying = flyingShot(_partnerShotAmmo, partner->getWeapon() ? partner->getWeapon()->getRules() : nullptr);
			const RuleItem *weaponRules = partner->getWeapon() ? partner->getWeapon()->getRules() : nullptr;
			const float bubbleDirection[3] = { landsAt.x - origin[0], landsAt.y - origin[1], landsAt.z - origin[2] };
			const bool bubbles = spawnMuzzleBubbles(weaponRules, origin, bubbleDirection);
			if (!flying && !bubbles) // (gas bubbles and objects flying have no flash)
			{
				std::copy(origin, origin + 3, _muzzleFlashPos); // the flash lights up the room
				_muzzleFlashTick = _partnerShotTick;
			}
			if (_particlesOn)
			{
				const float gasKick = gasMuzzle(_save, weaponRules) ? 1.5f : 0.0f;
				_recoilKick = std::min(_recoilKick + std::clamp(power / 30.0f, 0.5f, 2.5f) * (flying ? 0.3f : 1.0f) + gasKick, 6.0f);
				if (gasKick) addShake(0.65f);
			}
		}
		_lastPartnerShot = partner;
	}
	if (partner)
	{
		// The round flies on: its head is the game's position plus the share of the muzzle
		// offset still left (1 at the start .. 0 at the end of the path), so it runs on a
		// straight line from the muzzle to the impact.
		const float previous[3] = { _partnerHead[0], _partnerHead[1], _partnerHead[2] };
		const Position gamePosition = partner->getPosition(0);
		const float gameHead[3] = { (float)gamePosition.x, (float)gamePosition.y, (float)gamePosition.z };
		float travelledSquared = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			travelledSquared += (gameHead[axis] - _partnerFrom[axis]) * (gameHead[axis] - _partnerFrom[axis]);
		}
		const float remaining = std::max(0.0f, 1.0f - std::sqrt(travelledSquared) / _partnerLength);
		for (int axis = 0; axis < 3; ++axis) _partnerHead[axis] = gameHead[axis] + _partnerOffset[axis] * remaining;
		// Its trail: spawnTrailSegment draws the main shot's look, so swap this round's in for
		// the call and back.
		std::swap(_shotTrail, _partnerTrail);
		std::swap(_shotTrailColor, _partnerColor);
		std::swap(_shotCalibre, _partnerCalibre);
		spawnTrailSegment(previous, _partnerHead);
		std::swap(_shotTrail, _partnerTrail);
		std::swap(_shotTrailColor, _partnerColor);
		std::swap(_shotCalibre, _partnerCalibre);
	}
}

/**
 * Where the shot in flight is drawn: the game's position, and for our own shot that position
 * plus the share of the muzzle offset still left (all of it at the start, none at the end of
 * the path), so it leaves the muzzle of the weapon in hand and lands where the game says.
 * @param projectile The game's projectile in flight.
 * @param out Gets where its head is drawn, in voxels.
 */
void FirstPersonView::shotHead(const Projectile *projectile, float out[3]) const
{
	const Position gamePosition = projectile->getPosition(0);
	const float gameHead[3] = { (float)gamePosition.x, (float)gamePosition.y, (float)gamePosition.z };
	float travelledSquared = 0.0f;
	for (int axis = 0; axis < 3; ++axis) travelledSquared += (gameHead[axis] - _shotFrom[axis]) * (gameHead[axis] - _shotFrom[axis]);
	// The game's path is a straight line, so this draws a straight line from the muzzle to the hit.
	const float remaining = std::max(0.0f, 1.0f - std::sqrt(travelledSquared) / _shotLength);
	for (int axis = 0; axis < 3; ++axis) out[axis] = gameHead[axis] + _shotOffset[axis] * remaining;
}

/**
 * The path a throw or shot aimed now would take (setting "Show trajectory", or a target marked
 * for confirm fire; see FirstPersonMode::updateTrajectory), depth-tested like any line, so walls
 * hide what's behind them; the first voxels, at the soldier's own hand, are left out:
 * - a throw's or an arcing shot's curve: dashes of TrajectoryDash voxels along it in a light
 *   cyan (no other line is that colour), two pixels thick, fading a little towards the far end,
 *   so the eye follows it out, and where it lands a diamond lying flat round it; a forced shot's
 *   curve (as with Ctrl held, see FirstPersonMode::forcesArc) the same in yellow, for "it may
 *   meet something on the way";
 * - a straight shot's line: a fine red laser sight from the weapon,
 *   with a brighter dot where it meets something (the owner's choice for the player's request);
 *   a forced one ("Force blocked shots", see FirstPersonMode::aimFor) the same in yellow, and
 *   one the game will refuse (no line of fire) dimmed: dark red, half its pixels, a dim dot.
 * Under night vision (a player's report: its green swallowed the path's colours) the path is
 * light in the goggles, as a laser sight is (the owner's choice): drawn first as by day, so it
 * glows and the goggles turn its glow green, then again over the green picture (see draw) with
 * a white-green core, white mixed into the goggles' brightest green (NightLightWhiteShare), its
 * dot white in the middle. Colour can't tell a forced path there, so it's dotted.
 * With dual wield the other gun's path is drawn the same way, its laser from that gun's muzzle.
 * @param pass Scene before smoke, FPS sight after smoke, or the redraw over the goggles.
 */
void FirstPersonView::drawTrajectory(TrajectoryPass pass)
{
	drawTrajectoryPath(_trajectory, _trajectoryLook, _muzzleScreen, _muzzleValid, _trajectoryLeft, pass);
	// (dual wield: the other gun's, from its muzzle; a player: "both weapons need lasers")
	drawTrajectoryPath(_otherTrajectory, _otherTrajectoryLook, _offHandMuzzleScreen, _offHandMuzzleValid, !_trajectoryLeft, pass);
	if (pass != TrajectoryPass::Sight) drawBlastRing(pass == TrajectoryPass::NightVision);
}

/**
 * Setting "Blast radius" (a player, GitHub issue #293: NuCom's ring of a blast's reach; the owner: a ring at the reach, in
 * the damage's colour, in 3D and 3DIso): the ring round the tile where the explosive aimed now goes off (see setBlastRing),
 * lying on that tile's floor, as far out as its blast reaches in the open, in its damage's colour: high explosive orange,
 * plasma green, laser red, fire a deeper red, stun and smoke grey, anything else a pale gold. Depth-tested like the aimed
 * path, so walls hide what's behind them; in 3D BlastRingPixels thick and glowing as the path does ("Glowing outlines"); in
 * 3DIso as thick as its cursor's lines, the part behind what stands there faint (as its cursor's is), and nothing for a
 * level the view leaves out. Under night vision (asNightLight, the second time: see drawTrajectory) as the path: white-green.
 * Bubble ("fpsBlastBubble"): the ring left out where it runs through a wall or an object, and a dome over it (see
 * drawBlastBubble).
 * @param asNightLight The second time under night vision.
 */
void FirstPersonView::drawBlastRing(bool asNightLight)
{
	const Tile *tile = _blastRing.on && _save ? _save->getTile(_blastRing.tile) : nullptr;
	const bool isoPicture = _iso || _isoTurned;
	if (!tile || _blastRing.radius <= 0.0f || (isoPicture && _blastRing.tile.z > _isoViewLevel))
	{
		return;
	}
	if (!_gpuRecording) gpuNeedDepth();
	Uint8 colour;
	switch (_blastRing.damage)
	{
	case DT_HE: colour = _colors.blastRing[0]; break;
	case DT_PLASMA: colour = _colors.blastRing[1]; break;
	case DT_LASER: colour = _colors.blastRing[2]; break;
	case DT_IN: colour = _colors.blastRing[3]; break;
	case DT_STUN: case DT_SMOKE: colour = _colors.blastRing[4]; break;
	default: colour = _colors.blastRing[5]; break;
	}
	// (the floor's top, as 3DIso's own marks have it: the original art's floors at their tiles' bottoms, see drawIsoLayer)
	const bool artFloors = _iso && _isoVoxelShare < 0.5f;
	const float floor = _blastRing.tile.z * 24.0f + (artFloors ? 0.0f : GroundTop) - tile->getTerrainLevel() + BlastRingLift;
	const float middleX = _blastRing.tile.x * 16.0f + 8.0f, middleY = _blastRing.tile.y * 16.0f + 8.0f, radius = _blastRing.radius;
	const int segments = std::clamp((int)std::lround(2.0 * Pi * radius / BlastRingSegmentVoxels), BlastRingSegmentsLeast, BlastRingSegmentsMost);
	const int thickness = isoPicture ? std::max(1, (int)std::lround(_isoZoomTotal)) : BlastRingPixels;
	// (Bubble: the ring is cut where it runs through a wall or an object, tested just over the floor's drawn top)
	const bool dome = Options::fpsBlastBubble;
	const float floorTop = _blastRing.tile.z * 24.0f + GroundTop - tile->getTerrainLevel();
	auto inside = [&](const float at[3]) { const float over[3] = { at[0], at[1], floorTop + BlastRingLift }; return blastFilled(over); };
	const Uint8 nightGreen = _nightVision ? (Uint8)((_nightVision - 1) * 16) : 0; // (the goggles' brightest green, see drawTrajectoryPath)
	float previous[3] = { middleX + radius, middleY, floor };
	for (int segment = 1; segment <= segments; ++segment)
	{
		const double angle = 2.0 * Pi * segment / segments;
		const float point[3] = { middleX + radius * (float)std::cos(angle), middleY + radius * (float)std::sin(angle), floor };
		if (dome && (inside(point) || inside(previous)))
		{
			std::copy(point, point + 3, previous);
			continue;
		}
		if (asNightLight)
		{
			drawLine3D(previous, point, nightGreen, thickness, 1.0f, 0.0f, 0, 1 << 30, false);
			drawLine3D(previous, point, _colors.nightLight, thickness, NightLightWhiteShare, 0.0f, 0, 1 << 30, false);
		}
		else
		{
			if (isoPicture) drawLine3D(previous, point, colour, thickness, BlastRingHiddenOpacity, 0.0f, 0, 1 << 30, false, true);
			drawLine3D(previous, point, colour, thickness, 1.0f, 0.0f, 0, 1 << 30, !isoPicture && Options::fpsGlowingOutlines);
		}
		std::copy(point, point + 3, previous);
	}
	if (dome)
	{
		// (a dome standing on the floor the ring lies on)
		const float centre[3] = { middleX, middleY, floor - BlastRingLift };
		drawBlastBubble(centre, radius, floorTop, colour, thickness, isoPicture, asNightLight);
	}
}

/**
 * Setting "Blast radius": whether a point (voxels) is in what is there, as the bubble sees it (see drawBlastBubble): the
 * game's own test of what fills a voxel; a tile not yet seen is open air, the sky over the map too, and off the map's sides
 * or under its ground all is filled.
 * @param at The point.
 * @return True for filled.
 */
bool FirstPersonView::blastFilled(const float at[3])
{
	const Position voxel((int)std::floor(at[0]), (int)std::floor(at[1]), (int)std::floor(at[2]));
	if (voxel.z >= _save->getMapSizeZ() * 24) return false;
	const Tile *tile = _save->getTile(voxel.toTile());
	if (!tile) return true;
	if (!tile->isDiscovered(O_FLOOR)) return false;
	return _save->getTileEngine()->voxelCheck(voxel, nullptr, false, true) != V_EMPTY;
}

/**
 * Setting "Blast radius": Bubble (a player, GitHub issue #291, of a game's shield bubbles: "very non obstructive on center,
 * but high contrast and pops out on edge of bubble, and any surface the bubble is touching"; the owner: "too elaborate for
 * this game design", a rough volumetric shape with the minimal feel, as high as BlastDomeHeight of the reach, standing on
 * the ring and meeting it at the floor, with a minimal glow): a dome over the ring (see drawBlastRing), as far across as the
 * blast reaches in the open. Drawn as lines, as the ring is, so the card and 3DIso draw it as the view does: its rim, the
 * outline it has from the eye (worked out where it is a sphere, its height shrunk, and stretched back: the same outline),
 * down to the floor, bright; BlastBubbleBands faint band inside the rim on the side turned to the eye, and nothing over
 * its middle; and its lines where it meets a wall, an object, a unit or a floor other than the ring's, bright: the points
 * of a grid over it tested once (every BlastContactsAge at most, and as its tile or reach changes) by blastFilled, a line
 * wherever two of them, one filled and one not, meet (found to within a few percent of their spacing, and lifted
 * BlastContactLift off it, as the ring is off the floor, and over a floor up to the drawn ground's top: what the view
 * draws stands a little over the game's own voxels); none along the ring's floor (its foot there is the ring). Under that
 * floor its lower half, where the blast reaches the level below (the owner: "add a faint lower half below the floor"): its
 * rim and its lines where it meets what is there, as faint as the band inside the rim (nothing of it under the map's
 * ground, all filled). Nothing of it is drawn inside what is there. Under night vision, as the ring.
 * @param centre The middle of its foot: the ring's, on the floor, voxels.
 * @param radius How far it reaches across, voxels.
 * @param floorTop The drawn top of the floor it stands on (voxels up): its lines along that floor are left to the ring.
 * @param colour Its damage's colour.
 * @param thickness The ring's thickness: the lines' and the band's (the rim a pixel thicker).
 * @param isoPicture Drawn on 3DIso's picture (the rim behind what stands there faint, as the ring's).
 * @param asNightLight The second time under night vision.
 */
void FirstPersonView::drawBlastBubble(const float centre[3], float radius, float floorTop, Uint8 colour, int thickness, bool isoPicture, bool asNightLight)
{
	// (how much taller it is in voxels than across: its height a share of its reach as the view shows it, a voxel up ZScale)
	const float tall = (float)(BlastDomeHeight / ZScale);
	const float base = centre[2] - BlastDomeUnder; // (under the floor it stands on, its lower half, faint)
	auto filled = [&](const float at[3]) { return blastFilled(at); };
	// (a point of it in voxels from where it is a sphere: its height stretched back)
	const double sphere[3] = { centre[0], centre[1], centre[2] / tall };
	auto place = [&](const double direction[3], float out[3])
	{
		out[0] = (float)(sphere[0] + radius * direction[0]);
		out[1] = (float)(sphere[1] + radius * direction[1]);
		out[2] = (float)((sphere[2] + radius * direction[2]) * tall);
	};
	const Uint8 nightGreen = _nightVision ? (Uint8)((_nightVision - 1) * 16) : 0;
	auto line = [&](const float from[3], const float to[3], int lineThickness, float opacity, bool hiddenFaint)
	{
		if (asNightLight)
		{
			drawLine3D(from, to, nightGreen, lineThickness, opacity, 0.0f, 0, 1 << 30, false);
			drawLine3D(from, to, _colors.nightLight, lineThickness, NightLightWhiteShare * opacity, 0.0f, 0, 1 << 30, false);
			return;
		}
		if (isoPicture && hiddenFaint) drawLine3D(from, to, colour, lineThickness, BlastRingHiddenOpacity * opacity, 0.0f, 0, 1 << 30, false, true);
		drawLine3D(from, to, colour, lineThickness, opacity, 0.0f, 0, 1 << 30, !isoPicture && Options::fpsGlowingOutlines);
	};
	// Where it meets what is there: a grid over it, latitude by longitude, each point filled or not; a line across each cell
	// between the crossings of its sides (two, or four on a saddle: two lines).
	if (_blastContactsTile != _blastRing.tile || _blastContactsRadius != radius || SDL_GetTicks() - _blastContactsAt > BlastContactsAge)
	{
		_blastContactsTile = _blastRing.tile;
		_blastContactsRadius = radius;
		_blastContactsAt = SDL_GetTicks();
		_blastContacts.clear();
		_blastContactsBelow.clear();
		const float spacing = std::clamp(radius / BlastBubbleSamples, BlastBubbleSpacingLeast, BlastBubbleSpacingMost);
		const int rings = std::max(8, (int)std::ceil(Pi * radius / spacing)), around = std::max(16, (int)std::ceil(2.0 * Pi * radius / spacing));
		auto directionOf = [&](double latitude, double longitude, double out[3])
		{
			out[0] = std::cos(latitude) * std::cos(longitude);
			out[1] = std::cos(latitude) * std::sin(longitude);
			out[2] = std::sin(latitude);
		};
		auto latitudeOf = [&](double ring) { return -Pi / 2.0 + Pi * ring / rings; };
		auto longitudeOf = [&](double step) { return 2.0 * Pi * step / around; };
		std::vector<char> grid((rings + 1) * around);
		for (int ring = 0; ring <= rings; ++ring)
			for (int step = 0; step < around; ++step)
			{
				double direction[3];
				float at[3];
				directionOf(latitudeOf(ring), longitudeOf(step), direction);
				place(direction, at);
				grid[ring * around + step] = filled(at);
			}
		// (where along a side of a cell it turns from filled to open: halved four times, the open end kept)
		auto crossing = [&](double ringA, double stepA, bool filledA, double ringB, double stepB, float out[3])
		{
			for (int halving = 0; halving < 4; ++halving)
			{
				const double ring = (ringA + ringB) * 0.5, step = (stepA + stepB) * 0.5;
				double direction[3];
				float at[3];
				directionOf(latitudeOf(ring), longitudeOf(step), direction);
				place(direction, at);
				if (filled(at) == filledA) { ringA = ring; stepA = step; } else { ringB = ring; stepB = step; }
			}
			// (lifted off what is there, as the ring is off the floor: drawn walls and floors stand a little over the game's own)
			double openDirection[3], filledDirection[3];
			directionOf(latitudeOf(filledA ? ringB : ringA), longitudeOf(filledA ? stepB : stepA), openDirection);
			directionOf(latitudeOf(filledA ? ringA : ringB), longitudeOf(filledA ? stepA : stepB), filledDirection);
			float open[3], closed[3];
			place(openDirection, open);
			place(filledDirection, closed);
			const float away[3] = { open[0] - closed[0], open[1] - closed[1], open[2] - closed[2] };
			const float length = std::sqrt(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]);
			for (int axis = 0; axis < 3; ++axis) out[axis] = open[axis] + (length > 1e-6f ? away[axis] / length * BlastContactLift : 0.0f);
			// (and over a floor, up to the drawn ground's top: the game's floor is a voxel thick, the view's GroundTop)
			const float under[3] = { out[0], out[1], out[2] - BlastContactLift - 0.5f };
			if (filled(under)) out[2] += GroundTop;
		};
		for (int ring = 0; ring < rings; ++ring)
			for (int step = 0; step < around; ++step)
			{
				// (corners round the cell: its ring and the next, this longitude and the next)
				const double corners[4][2] = { { (double)ring, (double)step }, { (double)ring, step + 1.0 }, { ring + 1.0, step + 1.0 }, { ring + 1.0, (double)step } };
				bool isFilled[4];
				for (int corner = 0; corner < 4; ++corner) isFilled[corner] = grid[(int)corners[corner][0] * around + ((int)corners[corner][1] % around)] != 0;
				float found[4][3];
				int crossings = 0;
				for (int side = 0; side < 4; ++side)
				{
					const int other = (side + 1) % 4;
					if (isFilled[side] == isFilled[other]) continue;
					crossing(corners[side][0], corners[side][1], isFilled[side], corners[other][0], corners[other][1], found[crossings++]);
				}
				for (int pair = 0; pair + 1 < crossings; pair += 2)
				{
					// (none along the floor: the ring is the dome's foot there; under the floor's slab, the lower half's, faint)
					const float slabBottom = floorTop - GroundTop;
					const bool below = found[pair][2] < slabBottom && found[pair + 1][2] < slabBottom;
					if (!below && found[pair][2] < floorTop + BlastDomeFloorBand && found[pair + 1][2] < floorTop + BlastDomeFloorBand) continue;
					std::vector<float> &lines = below ? _blastContactsBelow : _blastContacts;
					lines.insert(lines.end(), found[pair], found[pair] + 3);
					lines.insert(lines.end(), found[pair + 1], found[pair + 1] + 3);
				}
			}
	}
	for (size_t at = 0; at + 6 <= _blastContacts.size(); at += 6)
	{
		line(&_blastContacts[at], &_blastContacts[at + 3], thickness, 1.0f, false);
	}
	for (size_t at = 0; at + 6 <= _blastContactsBelow.size(); at += 6)
	{
		line(&_blastContactsBelow[at], &_blastContactsBelow[at + 3], thickness, BlastBubbleBandOpacity[0], false);
	}
	// The rim and the bands: circles on the sphere round the line from its middle to the eye (none with the eye inside it).
	const double eye[3] = { _eye[0], _eye[1], _eye[2] / tall };
	double toEye[3] = { eye[0] - sphere[0], eye[1] - sphere[1], eye[2] - sphere[2] };
	const double apart = std::sqrt(toEye[0] * toEye[0] + toEye[1] * toEye[1] + toEye[2] * toEye[2]);
	if (apart <= radius * 1.01)
	{
		return;
	}
	for (double &axis : toEye) axis /= apart;
	// (two directions square to it and to each other)
	const double helper[3] = { std::abs(toEye[2]) < 0.9 ? 0.0 : 1.0, 0.0, std::abs(toEye[2]) < 0.9 ? 1.0 : 0.0 };
	double across[3] = { toEye[1] * helper[2] - toEye[2] * helper[1], toEye[2] * helper[0] - toEye[0] * helper[2], toEye[0] * helper[1] - toEye[1] * helper[0] };
	const double acrossLength = std::sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
	for (double &axis : across) axis /= acrossLength;
	const double upon[3] = { toEye[1] * across[2] - toEye[2] * across[1], toEye[2] * across[0] - toEye[0] * across[2], toEye[0] * across[1] - toEye[1] * across[0] };
	const double rim = std::acos(radius / apart); // (from the line to the eye, the angle where the sight lines graze it)
	const int segments = std::clamp((int)std::lround(2.0 * Pi * radius / BlastRingSegmentVoxels), BlastRingSegmentsLeast, BlastRingSegmentsMost);
	for (int band = 0; band <= BlastBubbleBands; ++band)
	{
		const double angle = rim - band * BlastBubbleBandDegrees * Pi / 180.0;
		if (angle <= 0.0) break;
		const float opacity = band == 0 ? 1.0f : BlastBubbleBandOpacity[band - 1];
		const int bandThickness = band == 0 ? thickness + 1 : thickness;
		float previous[3] = {};
		bool previousOpen = false, previousBelow = false;
		for (int segment = 0; segment <= segments; ++segment)
		{
			const double turn = 2.0 * Pi * segment / segments, sideways = std::sin(angle), along = std::cos(angle);
			double direction[3];
			for (int axis = 0; axis < 3; ++axis) direction[axis] = toEye[axis] * along + (across[axis] * std::cos(turn) + upon[axis] * std::sin(turn)) * sideways;
			float point[3];
			place(direction, point);
			// (under the floor it stands on, the lower half: its rim only, as faint as the band; never across the floor)
			const bool below = point[2] < base;
			const bool open = (!below || band == 0) && !filled(point);
			if (segment > 0 && open && previousOpen && below == previousBelow)
			{
				line(previous, point, bandThickness, below ? BlastBubbleBandOpacity[0] : opacity, band == 0 && !below);
			}
			std::copy(point, point + 3, previous);
			previousOpen = open;
			previousBelow = below;
		}
	}
}

/**
 * One path of drawTrajectory's (the chosen gun's or, with dual wield, the other's), a straight
 * one's laser starting from that weapon's muzzle on the view.
 * @param path The path, in voxels from the soldier to its end.
 * @param look How it's drawn.
 * @param muzzleScreen, muzzleValid The weapon's muzzle on the view, if it's shown.
 * @param left Which side the gun is on when the weapon model is hidden.
 * @param pass Which layer of the picture is being drawn (see drawTrajectory).
 */
void FirstPersonView::drawTrajectoryPath(const std::vector<Position> &path, TrajectoryLook look, const double muzzleScreen[2], bool muzzleValid, bool left, TrajectoryPass pass)
{
	if (path.size() < 2) return;
	const bool straight = look != TRAJECTORY_ARC && look != TRAJECTORY_FORCED;
	const bool desktop = !isoNoDistanceCull() && !_eyePass;
	const bool sight = desktop && straight;
	const bool asNightLight = pass == TrajectoryPass::NightVision;
	// Check the player's switch, not muzzle validity. A built-in gun can have
	// a sight without a hand sprite. Arcs, blast warnings and 3DIso are independent.
	if (sight && !Options::fpsViewModel) return;
	if (!asNightLight && sight != (pass == TrajectoryPass::Sight)) return;
	if (!_gpuRecording) gpuNeedDepth(); // Also drawn over the night vision wash.
	const float TrajectoryDash = 6.0f;
	// (3DIso: as wide as its zoom makes a pixel of the map, as its other marks; GitHub issue #306)
	const int lineWidth = _iso || _isoTurned ? std::max(1, (int)std::lround(_isoZoomTotal)) : 1;
	auto voxelCentreOf = [](const Position &voxel, float out[3]) { out[0] = voxel.x + 0.5f; out[1] = voxel.y + 0.5f; out[2] = voxel.z + 0.5f; };
	// The goggles' brightest green (night vision moves every colour into its group, keeping the shade).
	const Uint8 nightGreen = _nightVision ? (Uint8)((_nightVision - 1) * 16) : 0;
	// A stretch of the path: by day (and the first time under night vision, for the glow) in its
	// own colour, glowing with "Glowing outlines"; as night light in the goggles' brightest green,
	// then a share of the same pixels white (the dithering skips the rest), the bloom done already.
	// (A refused shot's laser is dim: no white in it under night vision.)
	const bool refused = look == TRAJECTORY_REFUSED_LINE;
	// A forced path (yellow by day) is dotted under night vision; a straight one is a line.
	const bool forced = look == TRAJECTORY_FORCED || look == TRAJECTORY_FORCED_LINE;
	const bool away = look == TRAJECTORY_AWAY_LINE;
	const bool dotted = _nightVision && forced;
	// A straight shot's laser stays red in the goggles (a player, GitHub issue #291: "the laser sight, which is force to be
	// green instead of red?"; the owner: only the laser): drawn again over the green picture in its own colours, its glow
	// round it green from the first time.
	const bool keepRed = asNightLight && straight && !forced;
	auto drawStretch = [&](const float from[3], const float to[3], Uint8 color, int thickness, float opacity)
	{
		if (!asNightLight || keepRed)
		{
			drawLine3D(from, to, color, thickness, opacity, 0.0f, 0, 1 << 30, Options::fpsGlowingOutlines && !refused && !asNightLight);
			return;
		}
		drawLine3D(from, to, nightGreen, thickness, opacity, 0.0f, 0, 1 << 30, false);
		if (!refused) drawLine3D(from, to, _colors.nightLight, thickness, opacity * NightLightWhiteShare, 0.0f, 0, 1 << 30, false);
	};
	// A laser's dot where it ends: the pixel the end falls on and its four neighbours, where the
	// scene there is the surface the line met (within two voxels of it). Under night vision it
	// shines (the first time: a glow round the spot, as a laser's in the goggles), then white in
	// the middle, white-green round it.
	auto drawEndDot = [&](const float end[3], Uint8 middleColor, Uint8 rimColor)
	{
		if (!_gpuRecording) gpuNeedDepth();
		double screenX, screenY, depth;
		const double endWorld[3] = { end[0], end[1], end[2] };
		if (!projectToScreen(endWorld, screenX, screenY, depth))
		{
			return;
		}
		const int width = getWidth(), height = getHeight(), centreX = (int)std::floor(screenX), centreY = (int)std::floor(screenY);
		const int dot[5][2] = { { 0, 0 }, { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (const auto &offset : dot)
		{
			const int pixelX = centreX + offset[0], pixelY = centreY + offset[1];
			const bool middle = offset[0] == 0 && offset[1] == 0;
			if (_gpuRecording)
			{
				// (A pixel each, hidden only by what is more than two voxels nearer.)
				if (asNightLight && !keepRed) gpuRecordDot(pixelX, pixelY, 1, 1, depth, _colors.nightLight, 8, 2.0f, nightGreen, refused ? 0.0f : middle ? 2.0f : NightLightWhiteShare);
				else gpuRecordDot(pixelX, pixelY, 1, 1, depth, middle ? middleColor : rimColor, 8 | (_nightVision && Options::fpsGlowingOutlines && !refused && !asNightLight ? 1 : 0), 2.0f);
				if (_gpuRecordOnly) continue;
			}
			if (pixelX < 0 || pixelY < 0 || pixelX >= width || pixelY >= height || depth > _depthBuffer[pixelY * width + pixelX] + 2.0) continue;
			if (asNightLight && !keepRed)
			{
				*getRaw(pixelX, pixelY) = !refused && (middle || dither(pixelX, pixelY) < NightLightWhiteShare) ? _colors.nightLight : nightGreen;
				continue;
			}
			*getRaw(pixelX, pixelY) = middle ? middleColor : rimColor;
			if (_nightVision && Options::fpsGlowingOutlines && !refused && !asNightLight) _glowMask[pixelY * width + pixelX] = 1;
		}
	};
	// A shot from the eye projects to a dot behind the crosshair. Give a hidden
	// or built-in gun a preview origin on its own side of the screen. Only the
	// laser moves, never the shot, obstruction test or endpoint.
	if (straight && !dotted)
	{
		float start[3], end[3];
		voxelCentreOf(path.back(), end);
		if (muzzleValid || desktop)
		{
			const int x = muzzleValid ? int(muzzleScreen[0]) : int(getWidth() * (left ? 0.30 : 0.70));
			const int y = muzzleValid ? int(muzzleScreen[1]) : int(getHeight() * 0.86);
			double ray[3];
			rayDirectionThrough(x, y, ray);
			// Pull the visual muzzle back from a point-blank wall.
			const double depth = (end[0] - _eye[0]) * _forward[0] + (end[1] - _eye[1]) * _forward[1]
				+ (end[2] - _eye[2]) * ZScale * _forward[2];
			const double distance = std::clamp(depth * 0.7, 4.0, 12.0);
			for (int axis = 0; axis < 3; ++axis) start[axis] = float(_eye[axis] + ray[axis] * distance);
		}
		else
		{
			size_t first = 0;
			for (; first + 1 < path.size(); ++first)
			{
				const Position offset = path[first] - path.front();
				if (offset.x * offset.x + offset.y * offset.y + offset.z * offset.z >= TrajectorySkip * TrajectorySkip) break;
			}
			if (first + 1 >= path.size())
			{
				return;
			}
			voxelCentreOf(path[first], start);
		}
		const Uint8 lineColor = forced ? _colors.trajectoryForced : refused ? _colors.laserRefused : _colors.laserSight;
		const int laserWidth = desktop ? std::max(1, (getHeight() + 300) / 600) : lineWidth;
		// Keep the warning colours and the dimmed off-target sight distinct.
		// Use the existing bloom pass once, even with night vision on.
		if (desktop && look == TRAJECTORY_STRAIGHT && Options::fpsLaserGlow)
		{
			drawLine3D(start, end, lineColor, laserWidth + 1, 1.0f, 0.0f, 0, 1 << 30, !asNightLight);
			drawLine3D(start, end, _colors.laserDot, laserWidth, 1.0f, 0.0f, 0, 1 << 30, !asNightLight);
		}
		else
		{
			drawStretch(start, end, lineColor, laserWidth, refused || away ? RefusedLineOpacity : 1.0f);
		}
		drawEndDot(end, forced ? _colors.forcedDot : refused ? _colors.laserRefused : _colors.laserDot, lineColor);
		return;
	}

	// The path's length, to fade the dashes along it.
	float totalLength = 0.0f;
	for (size_t point = 1; point < path.size(); ++point)
	{
		const Position step = path[point] - path[point - 1];
		totalLength += std::sqrt((float)(step.x * step.x + step.y * step.y + step.z * step.z));
	}
	if (totalLength <= TrajectorySkip)
	{
		return;
	}

	// Every other stretch of TrajectoryDash voxels is a dash: drawn as one line from where it
	// starts to where it ends. (Under night vision a forced path is dotted instead, below.)
	const Uint8 color = forced ? _colors.trajectoryForced : _colors.trajectory;
	float travelled = 0.0f, dashStart[3] = {}, previous[3];
	bool inDash = false;
	voxelCentreOf(path[0], previous);
	for (size_t point = 1; point < path.size() && !dotted; ++point)
	{
		float current[3];
		voxelCentreOf(path[point], current);
		const float stepLength = std::sqrt((current[0] - previous[0]) * (current[0] - previous[0]) + (current[1] - previous[1]) * (current[1] - previous[1])
			+ (current[2] - previous[2]) * (current[2] - previous[2]));
		travelled += stepLength;
		const bool dashHere = travelled > TrajectorySkip && ((int)(travelled / TrajectoryDash) % 2) == 0;
		if (dashHere && !inDash)
		{
			std::copy(previous, previous + 3, dashStart);
		}
		if (inDash && (!dashHere || point + 1 == path.size()))
		{
			const float opacity = 1.0f - 0.4f * std::min(1.0f, travelled / totalLength);
			drawStretch(dashStart, dashHere ? current : previous, color, std::max(2, lineWidth), opacity);
		}
		inDash = dashHere;
		std::copy(current, current + 3, previous);
	}

	// Under night vision a forced path's dots: one every NightForcedDotSpacing pixels along it as
	// it looks on the screen (an aimed path is mostly seen end-on, where dots spaced in the world
	// would run together into a line), each a square NightForcedDotSize pixels across, in front of
	// the scene; the first time in its own colour, glowing, as night light white-green.
	if (dotted)
	{
		const int width = getWidth(), height = getHeight();
		float pathTravelled = 0.0f, sinceDot = NightForcedDotSpacing; // a dot where the path starts showing
		double lastX = 0.0, lastY = 0.0;
		bool lastOnScreen = false;
		voxelCentreOf(path[0], previous);
		for (size_t point = 1; point < path.size(); ++point)
		{
			float current[3];
			voxelCentreOf(path[point], current);
			pathTravelled += std::sqrt((current[0] - previous[0]) * (current[0] - previous[0]) + (current[1] - previous[1]) * (current[1] - previous[1])
				+ (current[2] - previous[2]) * (current[2] - previous[2]));
			std::copy(current, current + 3, previous);
			const double world[3] = { current[0], current[1], current[2] };
			double screenX, screenY, depth;
			if (pathTravelled <= TrajectorySkip || !projectToScreen(world, screenX, screenY, depth))
			{
				lastOnScreen = false;
				continue;
			}
			if (lastOnScreen) sinceDot += (float)std::hypot(screenX - lastX, screenY - lastY);
			lastX = screenX; lastY = screenY; lastOnScreen = true;
			if (sinceDot < NightForcedDotSpacing) continue;
			sinceDot = 0.0f;
			if (_gpuRecording)
			{
				const int dotLeft = (int)std::floor(screenX) - NightForcedDotSize / 2, dotTop = (int)std::floor(screenY) - NightForcedDotSize / 2;
				if (asNightLight) gpuRecordDot(dotLeft, dotTop, NightForcedDotSize, NightForcedDotSize, depth, _colors.nightLight, 0, 1.0f, nightGreen, NightLightWhiteShare);
				else gpuRecordDot(dotLeft, dotTop, NightForcedDotSize, NightForcedDotSize, depth, color, Options::fpsGlowingOutlines ? 1 : 2, 1.0f);
				if (_gpuRecordOnly) continue;
			}
			for (int offsetY = 0; offsetY < NightForcedDotSize; ++offsetY)
			{
				for (int offsetX = 0; offsetX < NightForcedDotSize; ++offsetX)
				{
					const int pixelX = (int)std::floor(screenX) + offsetX - NightForcedDotSize / 2, pixelY = (int)std::floor(screenY) + offsetY - NightForcedDotSize / 2;
					if (pixelX < 0 || pixelY < 0 || pixelX >= width || pixelY >= height || depth >= _depthBuffer[pixelY * width + pixelX] + 1.0) continue;
					if (asNightLight)
					{
						*getRaw(pixelX, pixelY) = dither(pixelX, pixelY) < NightLightWhiteShare ? _colors.nightLight : nightGreen;
						continue;
					}
					*getRaw(pixelX, pixelY) = color;
					_glowMask[pixelY * width + pixelX] = Options::fpsGlowingOutlines ? 1 : 0;
				}
			}
		}
	}

	// The end: a forced line's dot; an arc's diamond, flat, round the last voxel.
	float end[3];
	voxelCentreOf(path.back(), end);
	if (straight)
	{
		drawEndDot(end, _colors.forcedDot, _colors.trajectoryForced);
		return;
	}
	const float corners[4][3] = { { end[0] + 6.0f, end[1], end[2] }, { end[0], end[1] + 6.0f, end[2] }, { end[0] - 6.0f, end[1], end[2] }, { end[0], end[1] - 6.0f, end[2] } };
	for (int side = 0; side < 4; ++side)
	{
		drawStretch(corners[side], corners[(side + 1) % 4], color, 2, 1.0f);
	}
}

/**
 * Laser (and gauss) beams: a line from the muzzle to wherever the shot is (or ended), a bright
 * core in a coloured sheath as wide as the shot's calibre (see drawBeam), fading out over a third
 * of a second (350 ms) after the hit.
 */
void FirstPersonView::drawBeams()
{
	// The beams of shots that have ended, fading out; forget those faded away.
	const Uint32 now = SDL_GetTicks();
	_beams.erase(std::remove_if(_beams.begin(), _beams.end(), [now](const Beam &beam) { return now - beam.start > 350; }), _beams.end());
	for (const auto &beam : _beams)
	{
		const float fade = 1.0f - (now - beam.start) / 350.0f; // opacity: 1 at the hit .. 0 gone
		drawBeam(beam.from, beam.to, beam.color, beam.calibre, fade);
	}
	// The beam of the shot in flight (not a thrown item), solid, from the muzzle to its head.
	Projectile *projectile = flyingProjectile();
	if (projectile && projectile == _lastProjectile && !_lastProjectileThrown && _shotTrail == TRAIL_BEAM)
	{
		drawBeam(_shotTrailOrigin, _lastShotHead, _shotTrailColor, _shotCalibre, 1.0f);
	}
	// And dual wield's second round's, the same way.
	if (_map && _map->getPartnerProjectile() && _partnerTrail == TRAIL_BEAM)
	{
		drawBeam(_partnerOrigin, _partnerHead, _partnerColor, _partnerCalibre, 1.0f);
	}
}

/**
 * A shotgun's pellets in flight (setting "Shotgun pellets in flight"; a player's report: why not
 * a shotgun's pellets, as two guns' rounds fly side by side?), flying beside the round (see
 * ProjectileFlyBState::createPellets): each drawn as the round is (a player's report: the round
 * had real sprites, the pellets "weird wireframe squiggles", so the lead pellet stood out), its
 * look from its own ammo and weapon, leaving the muzzle as the round does (see shotHead), the
 * other gun's from that gun's, and going where the game's spread sends it. And the misses of a
 * shot that ended, flying on to the map's edge only to be seen (setting "Each pellet on its own",
 * see Map::addStrays), at the game's position (their shot's muzzle long left behind).
 */
void FirstPersonView::drawPellets()
{
	if (!_map)
	{
		return;
	}
	// Drawn as a shot in flight is, by its own ammo and weapon, its streak back to where it started.
	auto drawLikeRound = [this](const Projectile *bullet, const float head[3], const float origin[3])
	{
		Trail trail;
		Uint8 color;
		float calibre;
		trailFor(bullet->getAmmo(), bullet->getWeapon(), trail, color, calibre);
		if (trail == TRAIL_BEAM)
		{
			drawBeam(origin, head, color, calibre, 1.0f);
		}
		else
		{
			drawShotDot(head, origin, trail, color, calibre);
		}
	};
	const Projectile *round = _map->getProjectile(); // (even landed: the pellets are its gun's)
	for (const Projectile *pellet : _map->getPellets())
	{
		float head[3];
		shotHead(pellet, head);
		drawLikeRound(pellet, head, round && pellet->getWeapon() != round->getWeapon() ? _partnerOrigin : _shotTrailOrigin);
	}
	if (!_replayPass) _map->moveStrays(); // (the map moves them as it draws them, and in 3D it isn't drawn; VR's first eye moved them)
	for (const Projectile *stray : _map->getStrays())
	{
		const Position at = stray->getPosition(0), start = stray->getPosition(-100000);
		const float head[3] = { (float)at.x, (float)at.y, (float)at.z }, origin[3] = { (float)start.x, (float)start.y, (float)start.z };
		drawLikeRound(stray, head, origin);
	}
}

/**
 * The game's projectile in flight, as the view draws and follows it: none once it has landed
 * while the rest of its shot flies on (setting "Each pellet on its own": the round lands before
 * its pellets), when its end is shown as any shot's (finishShot) and the game keeps it only to
 * carry on the shot.
 * @return The projectile, or null.
 */
Projectile *FirstPersonView::flyingProjectile() const
{
	Projectile *projectile = _map ? _map->getProjectile() : nullptr;
	return projectile && !_map->isProjectileLanded() ? projectile : nullptr;
}

/**
 * A round the map noted landing (Map::noteShotLanded; a player's report: a light minigun's left
 * no holes, its rounds starting and landing between two frames, never seen by followShots): the
 * round this view follows (its trail on to where it landed, then its end as any shot's, see
 * finishShot), the other gun's (its sparks and mark there, a laser's beam fading), or one never
 * seen at all: its sparks and mark where it landed, a laser's beam fading out, from where the game's
 * path starts, or for our own round from the gun in hand (see ownRoundLeft). A thrown item has no
 * mark.
 * @param shot The round, as noted.
 */
void FirstPersonView::landShot(const LandedShot &shot)
{
	const float end[3] = { (float)shot.end.x, (float)shot.end.y, (float)shot.end.z };
	const float origin[3] = { (float)shot.origin.x, (float)shot.origin.y, (float)shot.origin.z };
	if (!shot.partner && shot.projectile == _lastProjectile)
	{
		if (!_lastProjectileThrown)
		{
			spawnTrailSegment(_lastShotHead, end);
		}
		std::copy(end, end + 3, _lastShotHead);
		finishShot();
		_lastProjectile = nullptr;
		return;
	}
	// (A round that ended off the map has no sparks or mark there, but a laser's beam goes to the edge.)
	const bool inMap = _save->getTile(shot.end.toTile()) != nullptr;
	if (shot.partner && shot.projectile == _lastPartnerShot)
	{
		std::copy(end, end + 3, _partnerHead);
		if (inMap) spawnShotImpact(_partnerHead, _partnerOrigin, _partnerTrail);
		if (_partnerTrail == TRAIL_BEAM)
		{
			_beams.push_back({ { _partnerOrigin[0], _partnerOrigin[1], _partnerOrigin[2] }, { end[0], end[1], end[2] }, SDL_GetTicks(), _partnerColor, _partnerCalibre });
		}
		_lastPartnerShot = nullptr;
		return;
	}
	if (shot.thrown)
	{
		return;
	}
	Trail trail;
	Uint8 color;
	float calibre;
	trailFor(shot.ammo, shot.weapon, trail, color, calibre);
	// Our own round (starting within 20 voxels of the eye, as beginShot tells; a helmet camera's
	// view has none) still leaves the gun in hand, and the gun flashes and kicks (a player, GitHub
	// issue #120, "shooting trajectory not always lined with gun": a laser's covers some 6 tiles a
	// step of the battle's timer, so a short one left and landed between two frames, and its beam came
	// from the game's start of the path, at the tile's edge, into the zoomed view from a corner).
	float from[3] = { origin[0], origin[1], origin[2] };
	const double dx = origin[0] - _eye[0], dy = origin[1] - _eye[1], dz = origin[2] - _eye[2]; // from the eye
	if (_particlesOn && dx * dx + dy * dy + dz * dz < 20.0 * 20.0)
	{
		ownRoundLeft(shot, trail, from);
	}
	else
	{
		const float bubbleDirection[3] = { end[0] - from[0], end[1] - from[1], end[2] - from[2] };
		spawnMuzzleBubbles(shot.weapon, from, bubbleDirection);
	}
	if (inMap) spawnShotImpact(end, from, trail);
	if (trail == TRAIL_BEAM)
	{
		_beams.push_back({ { from[0], from[1], from[2] }, { end[0], end[1], end[2] }, SDL_GetTicks(), color, calibre });
	}
}

/**
 * Our own round that landed unseen (see landShot), as beginShot (or for akimbo's second round
 * spawnPartnerEffects) would have had it leave: drawn from the muzzle of its gun in hand on the
 * view, 12 voxels out along the ray through it (the other gun's for that gun's round: akimbo's
 * second, or one of two guns taking turns; in VR, with the weapon drawn in the eyes, its muzzle
 * there, see placeHeldModel), or with no gun shown from TrajectorySkip voxels along
 * the game's line. The gun flashes
 * (by what it fired), the muzzle flash lights the room (not for an object flying, an arrow), and
 * the view kicks.
 * @param shot The round, as noted.
 * @param trail How it looks in flight (see trailFor).
 * @param from The game's start of its path, in voxels; changed to where it's drawn from.
 */
void FirstPersonView::ownRoundLeft(const LandedShot &shot, Trail trail, float from[3])
{
	// Which gun fired it (as beginShot tells, and spends the mark of an arcing pair's second shot).
	const bool fromOffHand = shot.partner || _nextShotOffHand || (_offHandWeapon && shot.gun == _offHandWeapon);
	if (!shot.partner)
	{
		_nextShotOffHand = false;
	}
	const bool muzzleValid = fromOffHand ? _offHandMuzzleValid : _muzzleValid;
	const double *muzzleScreen = fromOffHand ? _offHandMuzzleScreen : _muzzleScreen;
	if (_heldMuzzleWorldShown[fromOffHand ? 1 : 0])
	{
		// (VR, the weapon in hand drawn in the eyes: from its muzzle there, as beginShot)
		std::copy(_heldMuzzleWorld[fromOffHand ? 1 : 0], _heldMuzzleWorld[fromOffHand ? 1 : 0] + 3, from);
	}
	else if (muzzleValid)
	{
		double rayDirection[3];
		getRayDirection((int)muzzleScreen[0], (int)muzzleScreen[1], rayDirection);
		for (int axis = 0; axis < 3; ++axis) from[axis] = (float)(_eye[axis] + rayDirection[axis] * 12.0);
	}
	else
	{
		const float way[3] = { shot.end.x - from[0], shot.end.y - from[1], shot.end.z - from[2] };
		const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
		if (length > TrajectorySkip)
		{
			for (int axis = 0; axis < 3; ++axis) from[axis] += way[axis] / length * TrajectorySkip;
		}
	}

	// It left: the gun's flash (the weapon in hand sees the time change), the light, and the kick,
	// by the same rules as a round seen leaving.
	const Uint32 now = SDL_GetTicks();
	(fromOffHand ? _partnerShotTick : _ownShotTick) = now;
	(fromOffHand ? _partnerShotAmmo : _ownShotAmmo) = shot.ammo;
	const bool flying = flyingShot(shot.ammo, shot.weapon);
	const float bubbleDirection[3] = { shot.end.x - from[0], shot.end.y - from[1], shot.end.z - from[2] };
	const bool bubbles = spawnMuzzleBubbles(shot.weapon, from, bubbleDirection);
	if (!flying && !bubbles)
	{
		std::copy(from, from + 3, _muzzleFlashPos);
		_muzzleFlashTick = now;
	}
	const float power = shot.ammo ? (float)shot.ammo->getPower() : 30.0f;
	const float gasKick = gasMuzzle(_save, shot.weapon) ? 1.5f : 0.0f;
	if (shot.partner)
	{
		_recoilKick = std::min(_recoilKick + std::clamp(power / 30.0f, 0.5f, 2.5f) * (flying ? 0.3f : 1.0f) + gasKick, 6.0f);
		if (gasKick) addShake(0.65f);
	}
	else
	{
		const float weight = trail == TRAIL_BEAM ? 0.35f : flying ? 0.3f : trail == TRAIL_PLASMA ? 0.7f : 1.0f;
		_recoilKick = std::min(_recoilKick + std::clamp(power / 22.0f, 0.8f, 3.5f) * weight + gasKick, 6.0f);
		addShake(0.25f + 0.1f * weight + gasKick * 0.2f);
	}
}

/**
 * Follows the shot in flight (the game has one at a time), once per frame: when it changes,
 * the last one has ended (finishShot) and a new one may have begun (beginShot); while it
 * flies, its trail grows (advanceShot).
 */
void FirstPersonView::followShots()
{
	// A view that wasn't drawing a moment ago (the map shown, the aliens' turn watched there, a
	// screen on top: see LandedShotsCatchUpTime), or a new one, starts from now on: the rounds that
	// landed meanwhile, and the one it was following, ended unseen (their sparks and beams would
	// all flash at once).
	const Uint32 now = SDL_GetTicks();
	_shotsResumed = !_landedShotsReadAt || now - _landedShotsReadAt > LandedShotsCatchUpTime;
	_landedShotsReadAt = now;
	// The rounds that landed since the last frame (Map::noteShotLanded), first: a round that
	// started and landed between two frames would go by unseen (see landShot). A new battle starts
	// from now on too.
	if (_map)
	{
		const std::vector<LandedShot> &landed = _map->getLandedShots();
		const Uint64 total = _map->getLandedShotsTotal(), oldest = total - landed.size();
		if (_landedShotsSeen > total || _shotsResumed)
		{
			_landedShotsSeen = total;
		}
		for (Uint64 sequence = std::max(_landedShotsSeen, oldest); sequence < total; ++sequence)
		{
			landShot(landed[sequence - oldest]);
		}
		_landedShotsSeen = total;
	}
	Projectile *projectile = flyingProjectile();
	if (projectile != _lastProjectile)
	{
		if (!_shotsResumed) finishShot();
		if (projectile)
		{
			beginShot(projectile);
		}
		_lastProjectile = projectile;
	}
	if (projectile)
	{
		advanceShot(projectile);
	}
}

/**
 * The last shot has ended (if there was one): where it landed, sparks and a mark (not for a
 * thrown item); a laser leaves its beam fading out; an enemy shot notes when it ended (a hit
 * on our soldier right now came from it).
 */
void FirstPersonView::finishShot()
{
	// (a round flying on after its shot ended, a miss leaving the map, has no end here: see drawPellets)
	const auto &strays = _map ? _map->getStrays() : std::vector<Projectile*>();
	const bool flyingOn = std::find(strays.begin(), strays.end(), _lastProjectile) != strays.end();
	if (_lastProjectile && !_lastProjectileThrown && !flyingOn)
	{
		spawnShotImpact(_lastShotHead, _shotTrailOrigin, _shotTrail);
	}
	if (_lastProjectile && _shotIsEnemy)
	{
		_enemyShotEnd = SDL_GetTicks(); // (a hit on our soldier right now came from _enemyShotFrom)
	}
	if (_lastProjectile && !_lastProjectileThrown && !flyingOn && _shotTrail == TRAIL_BEAM)
	{
		_beams.push_back({ { _shotTrailOrigin[0], _shotTrailOrigin[1], _shotTrailOrigin[2] },
			{ _lastShotHead[0], _lastShotHead[1], _lastShotHead[2] }, SDL_GetTicks(), _shotTrailColor, _shotCalibre });
	}
}

/**
 * The item table's underwater muzzle effect, independent of the ammunition's damage type.
 * The Gas Cannon uses the same gas discharge for AP, HE and phosphor; their impacts stay their own.
 */
int FirstPersonView::muzzleBubbleCount(const RuleItem *weapon) const
{
	if (!_save || _save->getDepth() <= 0 || !weapon) return 0;
	const auto *look = _save->getMod()->getFirstPerson().getItemLook(weapon->getType());
	return look ? look->muzzleBubbles : 0;
}

/**
 * A short burst of gas bubbles from the muzzle: first forward, then slowing and rising.
 * Uses the shared world particles, so first person, 3DIso, other soldiers and either hand agree.
 * Returns whether this is a bubble muzzle even when particles/flashes are disabled: no fire fallback.
 */
bool FirstPersonView::spawnMuzzleBubbles(const RuleItem *weapon, const float origin[3], const float direction[3])
{
	const int count = muzzleBubbleCount(weapon);
	if (!count) return false;
	if (!Options::fpsMuzzleFlash || !_particlesOn || Options::fpsParticles == 0) return true;
	using P = FirstPersonParticles;
	const float length = std::max(1.0f, std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
	const bool gasJet = gasMuzzle(_save, weapon);
	// A local frame round the muzzle makes the gas collar spread across the shot, including
	// when aimed up or down. A brief pressure ring, the fast core and a slower rising wake
	// have separate speeds and lifetimes, so the discharge punches out and then clears the aim.
	// The broad wake leaves a dense, longer-lived gas cloud rising behind the fast jet.
	float forward[3] = { direction[0] / length, direction[1] / length, direction[2] / length };
	float across[3] = {}, up[3] = {};
	if (gasJet)
	{
		const float span = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
		for (int axis = 0; axis < 3; ++axis) forward[axis] = span > 0.001f ? direction[axis] / span : (axis == 2 ? 1.0f : 0.0f);
		const float horizontal = std::hypot(forward[0], forward[1]);
		if (horizontal > 0.001f) { across[0] = -forward[1] / horizontal; across[1] = forward[0] / horizontal; }
		else across[0] = 1;
		up[0] = forward[1] * across[2] - forward[2] * across[1];
		up[1] = forward[2] * across[0] - forward[0] * across[2];
		up[2] = forward[0] * across[1] - forward[1] * across[0];
	}
	const float ringPhase = gasJet ? _particles.random(0, 2 * Pi) : 0;
	const int ringCount = (count + 2) / 3;
	for (int i = 0; i < count; ++i)
	{
		P::Particle bubble;
		const bool collar = gasJet && i % 3 == 0;
		const bool core = gasJet && i % 3 == 1;
		const float speed = gasJet ? (collar ? _particles.random(20, 30) : core ? _particles.random(90, 140) : _particles.random(18, 32)) : _particles.random(12, 24);
		const float ahead = gasJet ? _particles.random(0.5f, 2.0f) : _particles.random(0.3f, 1.2f);
		const float angle = collar ? ringPhase + (i / 3) * (2 * Pi / ringCount) : gasJet ? _particles.random(0, 2 * Pi) : 0;
		const float spread = gasJet ? (collar ? _particles.random(36, 48) : core ? _particles.random(4, 9) : _particles.random(10, 26)) : 0;
		const float radius = gasJet ? (collar ? 0.9f : core ? 0.25f : _particles.random(0.5f, 1.5f)) : 0;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float radial = across[axis] * std::cos(angle) + up[axis] * std::sin(angle);
			bubble.pos[axis] = origin[axis] + forward[axis] * ahead + radial * radius + _particles.random(-0.35f, 0.35f);
			bubble.vel[axis] = forward[axis] * speed + radial * spread + _particles.random(-3, 3);
		}
		bubble.vel[2] += _particles.random(3, 6);
		bubble.age = 0;
		bubble.life = gasJet ? (collar ? _particles.random(0.22f, 0.38f) : core ? _particles.random(0.4f, 0.65f) : _particles.random(0.9f, 1.4f)) : _particles.random(0.45f, 0.8f);
		bubble.gravity = gasJet ? -24 : -14; bubble.drag = gasJet ? (core ? 4.0f : 2.8f) : 2.2f;
		bubble.color = _colors.bubble;
		bubble.size = (Uint8)(gasJet ? (collar ? _particles.random(6, 9.99f) : core ? _particles.random(4, 7.99f) : _particles.random(4, 8.99f)) : _particles.random(2, 4.99f));
		bubble.kind = P::BUBBLE; bubble.group = P::EFFECT;
		_particles.add(bubble);
	}
	return true;
}

/**
 * A new shot has left: where it starts (our own from the muzzle of the weapon in hand), whose
 * it is (ours, an enemy's, or a thrown item), how it looks in flight, and the muzzle flash
 * that lights the room for a moment; our own shot kicks the view up.
 * @param projectile The game's new projectile.
 */
void FirstPersonView::beginShot(Projectile *projectile)
{
	typedef FirstPersonParticles P; // short for the particle system: its kinds (P::GLOW...) and groups (P::EFFECT...)
	// Where the game's path starts and where the shot is now (in voxels): the flash at the
	// muzzle points from one to the other.
	const Position firedFrom = projectile->getPosition(-100000), current = projectile->getPosition(0);
	float origin[3] = { (float)firedFrom.x, (float)firedFrom.y, (float)firedFrom.z };
	_lastProjectileThrown = projectile->getItem() != nullptr;
	_lastThrownBurning = burnsInFlight(projectile->getItem());
	if (_lastProjectileThrown)
	{
		_thrownStart = SDL_GetTicks(); // it tumbles from here
	}
	// Whose shot: one starting within 20 voxels of the eye is our own (and the weapon in hand
	// flashes); any other shot (not a thrown item; a squadmate's counts too) is taken for an
	// enemy's, which may whizz past us and whose origin a hit on us points back to. A helmet
	// camera's view (the one without particles of its own, see setParticles) has no shots of
	// its own: no weapon in hand, no kick.
	const double dx = origin[0] - _eye[0], dy = origin[1] - _eye[1], dz = origin[2] - _eye[2]; // from the eye
	const bool ownShot = _particlesOn && !_lastProjectileThrown && dx * dx + dy * dy + dz * dz < 20.0 * 20.0;
	// Our own shot from the other gun (an arcing pair's second shot, see FirstPersonMode::
	// fireTurnShot; a round of two guns taking turns, fired from that gun, see ProjectileFlyBState::
	// takeTurn) leaves from that gun's muzzle, and that gun flashes and kicks.
	const bool fromOffHand = ownShot && (_nextShotOffHand || (_offHandWeapon && projectile->getWeapon() == _offHandWeapon));
	_nextShotOffHand = false;
	const bool muzzleValid = fromOffHand ? _offHandMuzzleValid : _muzzleValid;
	const double *muzzleScreen = fromOffHand ? _offHandMuzzleScreen : _muzzleScreen;
	if (ownShot)
	{
		(fromOffHand ? _partnerShotTick : _ownShotTick) = SDL_GetTicks();
	}
	_shotIsEnemy = !ownShot && !_lastProjectileThrown;
	_nearMissDone = !_shotIsEnemy;
	if (_shotIsEnemy)
	{
		for (int axis = 0; axis < 3; ++axis) _enemyShotFrom[axis] = origin[axis];
	}
	// The game's path, from its first voxel to its last.
	const Position landsAt = projectile->getPosition(100000);
	for (int axis = 0; axis < 3; ++axis) _shotFrom[axis] = origin[axis];
	_shotLength = std::max(1.0f, (float)std::sqrt(Position::distanceSq(firedFrom, landsAt)));
	// Our own shot leaves the weapon in hand: from its muzzle on the screen, 12 voxels out
	// along the ray through it. The offset from the game's start shrinks to nothing at the
	// impact (see shotHead).
	std::fill(_shotOffset, _shotOffset + 3, 0.0f);
	if (ownShot && _heldMuzzleWorldShown[fromOffHand ? 1 : 0])
	{
		// (VR, the weapon in hand drawn in the eyes: from its muzzle there, see placeHeldModel)
		for (int axis = 0; axis < 3; ++axis)
		{
			origin[axis] = _heldMuzzleWorld[fromOffHand ? 1 : 0][axis];
			_shotOffset[axis] = origin[axis] - _shotFrom[axis];
		}
	}
	else if (ownShot && muzzleValid)
	{
		double rayDirection[3];
		getRayDirection((int)muzzleScreen[0], (int)muzzleScreen[1], rayDirection);
		for (int axis = 0; axis < 3; ++axis)
		{
			origin[axis] = (float)(_eye[axis] + rayDirection[axis] * 12.0);
			_shotOffset[axis] = origin[axis] - _shotFrom[axis];
		}
	}
	std::copy(origin, origin + 3, _shotTrailOrigin);
	_lastShotHead[0] = origin[0]; _lastShotHead[1] = origin[1]; _lastShotHead[2] = origin[2];
	// What the shot looks like in flight, from its damage type (a thrown item: nothing).
	const BattleItem *ammo = projectile->getAmmo();
	if (ownShot)
	{
		(fromOffHand ? _partnerShotAmmo : _ownShotAmmo) = ammo ? ammo->getRules() : nullptr;
	}
	_shotTrail = TRAIL_NONE;
	_shotTrailColor = _colors.spark;
	_shotCalibre = 1.0f;
	if (!_lastProjectileThrown)
	{
		trailFor(ammo, projectile->getWeapon(), _shotTrail, _shotTrailColor, _shotCalibre);
	}
	if (!_lastProjectileThrown)
	{
		// The flash lights up the room for a moment (an object flying, such as an arrow, has none).
		const RuleItem *weaponRules = projectile->getWeapon() ? projectile->getWeapon()->getRules() : nullptr;
		const bool flying = flyingShot(ammo ? ammo->getRules() : nullptr, weaponRules);
		if (!flying && !muzzleBubbleCount(weaponRules))
		{
			std::copy(origin, origin + 3, _muzzleFlashPos);
			_muzzleFlashTick = SDL_GetTicks();
		}
		// Our own shot kicks the view: hard for guns, by their power (0.8 to 3.5 degrees);
		// plasma less, lasers and objects flying (a bow's arrow) barely; adding up to at most 6 degrees. The camera shakes a
		// little too.
		if (ownShot)
		{
			const float power = ammo ? (float)ammo->getRules()->getPower() : 30.0f;
			const float weight = _shotTrail == TRAIL_BEAM ? 0.35f : flying ? 0.3f : _shotTrail == TRAIL_PLASMA ? 0.7f : 1.0f;
			const float gasKick = gasMuzzle(_save, weaponRules) ? 1.5f : 0.0f;
			_recoilKick = std::min(_recoilKick + std::clamp(power / 22.0f, 0.8f, 3.5f) * weight + gasKick, 6.0f);
			addShake(0.25f + 0.1f * weight + gasKick * 0.2f);
		}
		// The direction the shot leaves in (from the start of its path to where it is now).
		float direction[3] = { (float)(current.x - firedFrom.x), (float)(current.y - firedFrom.y), (float)(current.z - firedFrom.z) };
		const float length = std::max(1.0f,
			std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]));
		const float bubbleDirection[3] = { landsAt.x - origin[0], landsAt.y - origin[1], landsAt.z - origin[2] };
		if (spawnMuzzleBubbles(weaponRules, origin, bubbleDirection)) return;
		// At the muzzle (if the muzzle flash option is on): a quick bright flash of a dozen
		// sparks shooting off towards the target, and a little smoke. (Our own shot's flash is
		// drawn on the weapon in hand; sparks and smoke right before the eyes would be a few
		// huge squares.)
		const bool atMuzzle = ownShot && muzzleValid;
		for (int i = 0; i < (Options::fpsMuzzleFlash && !atMuzzle ? 12 : 0); ++i)
		{
			P::Particle spark;
			const float speed = _particles.random(20, 70); // voxels per second
			for (int axis = 0; axis < 3; ++axis)
			{
				spark.pos[axis] = origin[axis];
				spark.vel[axis] = direction[axis] / length * speed + _particles.random(-12, 12);
			}
			spark.age = 0; spark.life = _particles.random(0.05f, 0.12f); spark.gravity = 0; spark.drag = 4;
			spark.color = _colors.fire[(int)_particles.random(0, 2)]; spark.size = 3; spark.kind = P::GLOW; spark.group = P::EFFECT;
			_particles.add(spark);
		}
		// The smoke: four slow puffs, rising, for about a second. (The arguments of burst are
		// explained at spawnDebris.)
		const Uint8 smokeColors[1] = { _colors.smoke };
		if (!atMuzzle) _particles.burst(origin, 4, P::LIT, P::EFFECT, smokeColors, 1, 2, 8, 0.6f, -8, 1.2f, 0.8f, 1.4f, 3);
	}
}

/**
 * The shot moved on, once per frame: its trail grows to where it is now, and an enemy shot
 * passing close by the eye (within 14 voxels) whizzes past (once per shot): the time and the
 * side it passed on are noted for the first-person mode, which plays the whizz on that side
 * and jolts the view (FirstPersonMode::checkNearMiss).
 * @param projectile The game's projectile in flight.
 */
void FirstPersonView::advanceShot(Projectile *projectile)
{
	const float previous[3] = { _lastShotHead[0], _lastShotHead[1], _lastShotHead[2] };
	shotHead(projectile, _lastShotHead);
	spawnTrailSegment(previous, _lastShotHead);
	if (!_nearMissDone)
	{
		// An enemy shot passing close by the eye whizzes past (once per shot). The point of
		// this frame's bit of path nearest the eye: the eye projected onto it, kept within it.
		float segment[3], toEye[3], lengthSquared = 0.0f, eyeAlong = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			segment[axis] = _lastShotHead[axis] - previous[axis];
			toEye[axis] = (float)_eye[axis] - previous[axis];
			lengthSquared += segment[axis] * segment[axis];
			eyeAlong += segment[axis] * toEye[axis];
		}
		// How far along the bit of path that point is: 0 at the last head .. 1 at this one.
		const float progress = lengthSquared > 0.0f ? std::clamp(eyeAlong / lengthSquared, 0.0f, 1.0f) : 0.0f;
		float distanceSquared = 0.0f, nearest[3];
		for (int axis = 0; axis < 3; ++axis)
		{
			nearest[axis] = previous[axis] + segment[axis] * progress;
			distanceSquared += (nearest[axis] - (float)_eye[axis]) * (nearest[axis] - (float)_eye[axis]);
		}
		// Within 14 voxels: note when, and the direction from the eye to where it passed
		// (across the map).
		if (distanceSquared < 14.0f * 14.0f)
		{
			_nearMissDone = true;
			_nearMissTick = SDL_GetTicks();
			// A longer local segment smooths out one-voxel stair steps on shallow paths.
			_nearMissBearing = projectile->getPosition(-16) - projectile->getPosition();
			_nearMissDirection[0] = nearest[0] - _eye[0];
			_nearMissDirection[1] = nearest[1] - _eye[1];
		}
	}
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
