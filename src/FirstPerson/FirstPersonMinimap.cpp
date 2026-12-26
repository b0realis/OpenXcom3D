// GPL-3.0-or-later
#include "FirstPersonMinimap.h"
#include "../Engine/Options.h"
#include "../Engine/Surface.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleItem.h"
#include "../Savegame/BattleItem.h"
#include "../Battlescape/Projectile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include "FirstPersonModeShared.h"

namespace OpenXcom
{
namespace
{
// One byte per remembered cell. An unknown edge is distinct from a known gap.
enum Ground { Unknown, Hole, Floor, Block, Steps, Lift };
enum Edge { Unseen, Gap, Wall, Door };
constexpr int West = 3, North = 5;
enum Ink { Dark, GroundInk, Cover, WallSide, WallTop, Amber, Cyan, Cone, Yellow, Green, Red,
	Trail0, Trail1, Trail2, Trail3, Trail4, Trail5, White, Pink, DeepRed, DimRed, DimPink, DimDeep, Faint, Pulse };

// Sample the arrow in its own coordinates. Forward-rotating source pixels
// leaves holes at diagonals, most noticeably on the small isometric view.
void pointer(Surface &surface, int x, int y, double heading, int radius, Uint8 fill, Uint8 edge)
{
	const double c = std::cos(heading), s = std::sin(heading);
	for (int j = -radius-1; j <= radius+1; ++j)
	for (int i = -radius-1; i <= radius+1; ++i)
	{
		const double front = c*i + s*j, side = std::abs(c*j - s*i);
		const double distance = std::max(side - (radius-front)*0.37, -front - radius*0.32 - side*0.42);
		if (distance <= 1) surface.setPixel(x+i,y+j,distance <= 0.1 ? fill : edge);
	}
}

// Draw a small solid stroke without using the game's world renderer.
template<typename Put>
void stroke(int x, int y, int endX, int endY, Put put)
{
	const int dx = endX - x, dy = endY - y;
	const int n = std::max({1, std::abs(dx), std::abs(dy)});
	for (int i = 0; i <= n; ++i)
		put(x + dx*i/n, y + dy*i/n);
}
}

bool FirstPersonMinimap::contains(int x, int y) const
{
	return frame && frame->getVisible() && x >= frame->getX() && y >= frame->getY()
		&& x < frame->getX() + frame->getWidth() && y < frame->getY() + frame->getHeight();
}

// Record only the selected soldier's tile, including when the window is
// closed. Opening it after getting lost should still show the way back.
void FirstPersonMinimap::rememberStep(const BattleUnit &unit)
{
	if (!Options::fpsMinimapTrail)
	{
		_paths.clear();
		return;
	}
	const auto &pos = unit.getPosition();
	auto &path = _paths[unit.getId()];
	if (!path.empty())
	{
		const auto &last = path.back();
		if (last == pos) return;
		if (last.z != pos.z || std::abs(last.x-pos.x) > 1 || std::abs(last.y-pos.y) > 1) path.clear();
	}
	path.push_back(pos);
	if (path.size() > 19) path.pop_front(); // 18 previous tiles and the current tile
}

// A rise is a step only if a walking unit can stand on it. Use the same
// terrain check from either floor. A tall impassable prop can sit in a hole
// directly below the observer (#365). Never consult hidden units here.
static bool walkableRise(const Tile &tile, int minimum)
{
	const int height = -tile.getTerrainLevel();
	return height >= minimum && height < 24 && tile.getTUCost(O_OBJECT, MT_WALK) != 255
		&& tile.getTUCost(O_FLOOR, MT_WALK) != 255;
}

// Inspect only the neighbourhood of this floor. Discovery and terrain revisions
// share the engine's existing change counter. Lighting changes need no repaint.
void FirstPersonMinimap::survey(SavedBattleGame &save, const Position &centre)
{
	if (centre == _centre && Tile::changeCounts && Tile::changeCountsFirst == save.getTile(0)
		&& _revision == Tile::changeCountNow) return;
	_revision = Tile::changeCountNow;
	Cells next = {};
	for (int row = Radius-_radius; row <= Radius+_radius; ++row)
	for (int col = Radius-_radius; col <= Radius+_radius; ++col)
	{
		const Position p(centre.x + col - Radius, centre.y + row - Radius, centre.z);
		const Tile *tile = save.getTile(p);
		if (!tile || (!tile->isDiscovered(O_FLOOR) && !tile->isDiscovered(O_WESTWALL)
			&& !tile->isDiscovered(O_NORTHWALL))) continue;

		// Start with explored geometry, then retain the last observation outside
		// squad sight. A shared wall may be seen from its opposite side alone.
		auto &memory = _seen[save.getTileIndex(p)];
		const bool visible = tile->getVisible() > 0;
		int cell = 0;
		if (tile->isDiscovered(O_FLOOR))
		{
			cell = memory & 7;
			if (visible || cell == Unknown)
			{
				const int height = -tile->getTerrainLevel();
				if (tile->hasGravLiftFloor()) cell = Lift;
				else if (tile->getTUCost(O_OBJECT, MT_WALK) == 255 || height >= 24) cell = Block;
				else if (walkableRise(*tile, 16)) cell = Steps; // OXCE's step-up threshold, not low platforms
				else if (tile->hasNoFloor())
				{
					const Tile *below = save.getTile(p - Position(0,0,1));
					cell = below && below->isDiscovered(O_FLOOR) && walkableRise(*below, 12) ? Steps : Hole;
				}
				else cell = Floor;
			}
		}
		auto edge = [&](TilePart part, int shift, const Position &other) {
			if (!tile->isDiscovered(part)) return;
			const Tile *neighbour = save.getTile(other);
			const bool observed = visible || (neighbour && neighbour->getVisible() > 0);
			int mark = (memory >> shift) & 3;
			if (observed || mark == Unseen)
			{
				const MapData *face = tile->displayPart(part);
				if (!face || (observed && tile->isUfoDoorOpen(part) && !tile->hiddenSlide(part))) mark = Gap;
				else mark = face->isDoor() || face->isUFODoor() ? Door : Wall;
			}
			cell |= mark << shift;
		};
		edge(O_WESTWALL, West, p - Position(1,0,0));
		edge(O_NORTHWALL, North, p - Position(0,1,0));
		next[row*Side + col] = memory = cell;
	}
	if (next != _cells || centre != _centre) _terrain.clear();
	_cells = next;
	_centre = centre;
}

// A burst in one direction refreshes a single cue. A near miss cannot dim
// a fresh hit. Never keep a pointer to a projectile or its origin.
void FirstPersonMinimap::incoming(const BattleUnit &unit, double dx, double dy, int elevation, bool hit)
{
	if (!Options::fpsMinimapAlerts || !Options::fpsMinimap || unit.getFaction() != FACTION_PLAYER || (dx == 0 && dy == 0)) return;
	if (_observer != unit.getId()) _cues = {};
	_observer = unit.getId();
	const unsigned now = SDL_GetTicks();
	const int sector = int(std::lround(std::atan2(dy,dx) * 8 / Pi)) & 15;
	auto &cue = _cues[sector];
	if (!hit && cue.active && cue.hit && now - cue.start < 950) return;
	cue = { now, elevation, hit, true };
}

// Project a local floor plan into the inset. X and Y are the interpolated
// walking position in tiles, independent of head bob, lean and recoil.
void FirstPersonMinimap::draw(SavedBattleGame &save, const BattleUnit &unit, double x, double y,
	double yaw, double fov, bool fade, const Projectile *shot)
{
	const Position pos = unit.getPosition();
	const int w = frame->getWidth() - 2*MapCameraBorder;
	const int h = frame->getHeight() - 2*MapCameraBorder - MapCameraTitleH;
	const bool iso = Options::fpsMinimapStyle == 1;
	const double bearing = yaw * Pi / 180;
	const double angle = Options::fpsMinimapOrientation == 1 ? -Pi/2 - bearing : (iso ? Pi/4 : 0);
	const double c = std::cos(angle), s = std::sin(angle);
	// Size controls the physical window. Auto grows the surveyed area too.
	const int ranges[] = { 15, 22, 30 };
	const int range = ranges[std::clamp(Options::fpsMinimapRange ? Options::fpsMinimapRange : Options::fpsMinimap, 1, 3) - 1];
	const double scale = double(w) / range, rise = scale * (iso ? 0.55 : 1);
	const int anchor = Options::fpsMinimapOrientation == 1 ? 2*h/3 : h/2;
	// Cover the far corner at *any* yaw, plus large units and interpolation.
	const int radius = std::min(Radius, 3 + int(std::ceil(std::hypot(w/(2*scale), double(anchor)/rise))));
	if (radius != _radius || range != _range || anchor != _anchor)
	{
		_radius = radius;
		_range = range;
		_anchor = anchor;
		_centre = Position(-1,-1,-1);
		_terrain.clear();
	}
	survey(save, pos);
	// Round only the final translation, so all features scroll in lockstep.
	const int dx = std::lround(scale * ((pos.x-x)*c - (pos.y-y)*s));
	const int dy = std::lround(rise * ((pos.x-x)*s + (pos.y-y)*c));
	auto project = [&](double u, double v) {
		return Position(w/2 + dx + std::lround(scale * (u*c - v*s)),
			anchor + dy + std::lround(rise * (u*s + v*c)), 0);
	};

	// Resolve colours once per window against the active game or mod palette.
	auto &ink = _colours;
	if (!ink[Dark])
	{
		const auto *palette = frame->getPalette();
		auto rgb = [palette](int r, int g, int b) { return nearestColor(palette,r,g,b); };
		ink = { rgb(5,9,16), rgb(39,53,70), rgb(82,96,109), rgb(107,122,142), rgb(198,213,225),
			rgb(255,136,35), rgb(55,225,249), rgb(59,89,112), rgb(255,235,49), rgb(62,228,88),
			rgb(255,42,37), rgb(67,82,94), rgb(91,106,108), rgb(121,132,119), rgb(162,165,125),
			rgb(194,192,132), rgb(232,223,150), rgb(240,246,255), rgb(255,132,195), rgb(175,28,30),
			rgb(153,54,49), rgb(171,96,124), rgb(121,31,34), rgb(101,58,56), rgb(255,164,43) };
	}

	// Cache the static layer. In a fixed orientation looking around updates
	// just the cone and symbols. In view-up the same transform rotates them all.
	if (_terrain.empty() || angle != _angle || iso != _iso || dx != _dx || dy != _dy)
	{
		_angle = angle;
		_iso = iso;
		_dx = dx;
		_dy = dy;
		_terrain.resize(w*h);
		// Inverse sampling gives continuous floors even between compass points.
		for (int j = 0; j < h; ++j)
		{
			const double u = (-w/2 - dx) / scale, v = (j - anchor - dy) / rise;
			double tx = Radius + u*c + v*s, ty = Radius - u*s + v*c;
			for (int i = 0; i < w; ++i, tx += c/scale, ty -= s/scale)
			{
				int ground = Unknown;
				if (tx >= 0 && ty >= 0 && tx < Side && ty < Side)
					ground = _cells[int(ty)*Side + int(tx)] & 7;
				_terrain[j*w+i] = ink[ground < Floor ? Dark : ground == Block ? Cover : GroundInk];
			}
		}
		auto paint = [&](int i, int j, Uint8 col) {
			if (i >= 0 && i < w && j >= 0 && j < h) _terrain[j*w+i] = col;
		};
		// Wall segments sit on actual tile boundaries, including walls on the
		// undiscovered side of a corridor. Open doors leave an unobstructed gap.
		const int depth = iso ? std::max(1, int(scale*0.32)) : 0;
		const int r = std::max(1, int(scale*0.23));
		for (int row = Radius-_radius; row <= Radius+_radius; ++row)
		for (int col = Radius-_radius; col <= Radius+_radius; ++col)
		{
			const int cell = _cells[row*Side+col];
			if (cell == 0) continue;
			const int u = col-Radius, v = row-Radius;
			const Position origin = project(u,v);
			if (origin.x < -scale || origin.y < -scale || origin.x >= w+scale || origin.y >= h+scale) continue;
			auto wall = [&](int mark, const Position &end) {
				if (mark < Wall) return;
				stroke(origin.x,origin.y,end.x,end.y,[&](int i, int j) {
					for (int k = 0; k < depth; ++k) paint(i,j-k,ink[WallSide]);
					paint(i,j-depth,ink[mark == Door ? Amber : WallTop]);
					if (mark == Door || scale >= 10) paint(i,j-depth+1,ink[mark == Door ? Amber : WallTop]);
				});
			};
			wall((cell >> West) & 3, project(u,v+1));
			wall((cell >> North) & 3, project(u+1,v));
			const int ground = cell & 7;
			if (ground == Steps || ground == Lift)
			{
				const auto a = project(u+0.5,v+0.5);
				for (int i = -r; i <= r; ++i)
				{
					paint(a.x+i,a.y-r,ink[Cyan]);
					paint(a.x+i,a.y+r,ink[Cyan]);
					if (ground == Lift)
					{
						paint(a.x-r,a.y+i,ink[Cyan]);
						paint(a.x+r,a.y+i,ink[Cyan]);
					}
					else paint(a.x+i,a.y,ink[Cyan]);
				}
			}
		}
	}

	// A dim tint on known floor only indicates camera heading, never visibility.
	const int left = MapCameraBorder, top = MapCameraBorder + MapCameraTitleH;
	const double direction = bearing + angle;
	const double fx = std::cos(direction), fy = std::sin(direction);
	const double spread = std::tan(fov * Pi/360);
	const int reach = std::min(w/3,h/2);
	frame->lock();
	for (int j = 0; j < h; ++j)
	{
		Uint8 *line = frame->getRaw(left, top+j);
		std::memcpy(line, &_terrain[j*w], w);
		const double v = (j-anchor)*scale/rise;
		if (std::abs(v) <= reach)
		{
			for (int u = -reach; u <= reach; ++u)
			{
				const double forward = u*fx + v*fy;
				if (u*u + v*v <= reach*reach && std::abs(v*fx - u*fy) <= forward*spread
					&& line[w/2+u] == ink[GroundInk]) line[w/2+u] = ink[Cone];
			}
		}
		// Indexed surfaces use transparent pixels for a light, even aiming fade.
		if (fade && !(j&1)) for (int i = j&2; i < w; i += 4) line[i] = 0;
	}
	auto put = [&](int i, int j, Uint8 col) {
		if (i >= 0 && i < w && j >= 0 && j < h) frame->setPixel(left+i,top+j,col);
	};
	auto dot = [&](Position a, int radius, Uint8 color) {
		for (int j = -radius; j <= radius; ++j)
		for (int i = -radius; i <= radius; ++i)
		{
			const int d = i*i+j*j;
			if (d <= radius*radius+1) put(a.x+i,a.y+j,d <= (radius-1)*(radius-1)+1 ? color : ink[Dark]);
		}
	};
	auto marker = [&](Position p, int size) { return project(p.x-pos.x + size*0.5,p.y-pos.y + size*0.5); };
	// A subtler shade for every three older steps. Only the current floor.
	const auto route = _paths.find(unit.getId());
	if (Options::fpsMinimapTrail && route != _paths.end())
	{
		const auto &path = route->second;
		int age = int(path.size()) - 1;
		for (const Position &p : path)
		{
			if (!age) break;
			const Position a = marker(p,unit.getArmor()->getSize());
			put(a.x,a.y,ink[Trail5 - (age-1)/3]);
			if (scale >= 9) put(a.x+1,a.y,ink[Trail5 - (age-1)/3]);
			--age;
		}
	}
	// Never cache contacts. Losing sight, changing sides or going down must
	// remove a marker even if nothing on the terrain layer changed.
	for (const BattleUnit *other : *save.getUnits())
	{
		if (!other || other == &unit || other->isOut() || !other->getTile()) continue;
		const bool ours = other->getFaction() == FACTION_PLAYER;
		if (!ours && (other->getFaction() != FACTION_HOSTILE || !other->getVisible())) continue;
		const auto &p = other->getPosition();
		if (p.z != pos.z || std::abs(p.x-pos.x) > Radius || std::abs(p.y-pos.y) > Radius) continue;
		dot(marker(p,other->getArmor()->getSize()),std::clamp(int(scale*0.35),2,5),ink[ours ? Green : Red]);
	}
	// Only currently visible armed grenades. Consult neither an unseen tile's
	// inventory nor the destination of a throw. Drop the symbol as sight is lost.
	const unsigned now = SDL_GetTicks();
	if (!Options::fpsMinimapAlerts || _observer != unit.getId()) _cues = {};
	_observer = unit.getId();
	if (Options::fpsMinimapAlerts)
	{
		auto grenade = [&](const BattleItem *item, const Tile *tile) {
			if (!tile || tile->getPosition().z != pos.z || tile->getVisible() <= 0 || !tile->isDiscovered(O_FLOOR)) return;
			const auto *rule = item->getRules();
			if (rule->isHiddenOnMinimap() || (rule->getBattleType() != BT_GRENADE && rule->getBattleType() != BT_PROXIMITYGRENADE)) return;
			const auto a = marker(tile->getPosition(),1);
			dot(a,3,ink[(now/320)%2 ? Pulse : Red]);
			put(a.x,a.y-3,ink[White]);
			put(a.x+1,a.y-4,ink[White]);
			put(a.x+2,a.y-4,ink[White]);
		};
		for (auto *item : *save.getItems())
			if (item && item->getTile() && item->getTile()->getVisible() > 0 && !item->getOwner() && item->getFuseTimer() >= 0)
				grenade(item,item->getTile());
		if (shot && shot->getItem()) grenade(shot->getItem(),save.getTile(shot->getPosition().toTile()));

		// Project each direction into the same tilted plane as the map. Stop
		// just inside its border, measured from the offset player arrow.
		for (int i = 0; i < 16; ++i)
		{
			auto &cue = _cues[i];
			if (!cue.active) continue;
			const unsigned elapsed = now - cue.start, life = cue.hit ? 950 : 560;
			if (elapsed >= life) { cue.active = false; continue; }
			const double a = angle + i*Pi/8;
			const double vx = std::cos(a), vy = std::sin(a)*rise/scale;
			const double k = 1.0/std::max(std::abs(vx)/(w/2-5), std::abs(vy)/(vy < 0 ? anchor-5 : h-anchor-6));
			const int px = w/2 + int(std::lround(k*vx)), py = anchor + int(std::lround(k*vy));
			const int z = cue.elevation;
			const int bright = z > 0 ? Pink : z < 0 ? DeepRed : Red;
			const int dim = z > 0 ? DimPink : z < 0 ? DimDeep : DimRed;
			const Uint8 colour = ink[elapsed*4 >= life*3 ? Faint : cue.hit && elapsed*2 < life ? bright : dim];
			const double heading = std::atan2(vy,vx);
			const int length = cue.hit ? 4 : 3;
			for (int side : {-1,1})
			{
				const double arm = heading + side*0.68;
				stroke(px,py,px-int(std::lround(length*std::cos(arm))),py-int(std::lround(length*std::sin(arm))),
					[&](int u, int v) {
						put(u,v,colour);
						if (cue.hit) put(u-int(std::lround(std::cos(heading))),v-int(std::lround(std::sin(heading))),colour);
					});
			}
			if (z)
			{
				const int at = px < w/2 ? px+8 : px-8, up = z > 0 ? -1 : 1;
				for (int j = -2; j <= 2; ++j) put(at,py+j,colour);
				put(at-1,py+up,colour);
				put(at+1,py+up,colour);
			}
		}
	}
	// A black keyline keeps the yellow chevron legible over doors and walls.
	const double heading = std::atan2(fy*rise,fx*scale);
	const int length = std::clamp(int(scale*0.7),4,9);
	pointer(*frame,left+w/2,top+anchor,heading,length,ink[Yellow],ink[Dark]);

	// North in the title follows the same projection as the walls. Keep it
	// visible even when the main HUD compass is disabled.
	const int nx = left+w-6, ny = MapCameraBorder+4;
	for (int j = -4; j <= 4; ++j)
		for (int i = -5; i <= 5; ++i) frame->setPixel(nx+i,ny+j,frame->getPixel(2,2));
	for (int i = 0; i < 5; ++i)
	{
		frame->setPixel(nx-12,ny-2+i,ink[White]);
		frame->setPixel(nx-8,ny-2+i,ink[White]);
		frame->setPixel(nx-12+i,ny-2+i,ink[White]);
	}
	pointer(*frame,nx,ny,std::atan2(-c*rise,s*scale),3,ink[Cyan],ink[Dark]);
	frame->unlock();
}
}
