#pragma once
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
 * FirstPersonView.h: the 3D view, the software ray caster that draws the battlescape in first
 * person (its code is in the FirstPersonView*.cpp files, one per topic).
 */
#include <functional>
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "../Battlescape/Position.h"
#include "../Engine/InteractiveSurface.h"
#include "FirstPersonChains.h"
#include "FirstPersonChar.h"
#include "FirstPersonParticles.h"
#include "FirstPersonSpriteHits.h"
#include "FirstPersonVoxelModel.h"
#include "FirstPersonVoxelUnits.h"

namespace OpenXcom
{

class Game;
struct LandedShot;
class Map;
class SavedBattleGame;
class MapData;
class BattleUnit;
class Tile;
class Explosion;
class Projectile;
class RuleItem;
class Armor;
class BattleItem;
namespace FirstPerson { class DamageNumbers; }
struct AmbientScene;

/// How many times the renderer on the graphics card was opened again (the self-check found the card's compiler wrong: see
/// FirstPersonViewGpu.cpp, reopenWithLlvm): what a view or the mode keeps of the card's from before (a frame started ahead,
/// a picture left there and its fence) is forgotten, never handed to the new one.
unsigned firstPersonGpuGeneration();

/// VR's weapon in hand (see FirstPersonView::setHeldModel): voxels across for each of the desktop weapon's own units. Held
/// where the desktop draws it, its muzzle sits about 12 voxels (1.2 m) out, as far as the desktop's shots start from the
/// eye (see beginShot), and its near end about a third of a metre in front of the eye; in a hand, a rifle is about 0.7 m.
const double VrHeldScale = 1.55;

/// VR: one face of the weapon (or item) in hand, drawn in each eye as part of a 3D object (see
/// FirstPersonView::setHeldModel): its corners in the hand's space (x right, y down, z ahead, in the desktop weapon's own
/// units: see VrHeldScale), its outward normal there (a unit vector) and its colour, already shaded as the desktop shades it.
struct FirstPersonHeldQuad { float corners[4][3]; float normal[3]; Uint8 color; };
/// VR: a muzzle flash of the weapon in hand: its middle and radius in the hand's space, and its look as the desktop's
/// (FirstPersonMode::MuzzleFlash): its colours (core, middle, rim), its rays and how far they've turned (radians).
struct FirstPersonHeldFlash { float middle[3]; float radius; Uint8 core, mid, rim; int rays; float spike, sharpness, turn; };
/// VR: the weapon (or item) in hand for the eyes this frame: its faces and muzzle flashes, and where the muzzles of the
/// guns in the hands are (the first the weapon's, the second dual wield's other gun), all in the hand's space.
struct FirstPersonHeldModel
{
	std::vector<FirstPersonHeldQuad> quads;
	std::vector<FirstPersonHeldFlash> flashes;
	float muzzles[2][3] = {};
	bool muzzleShown[2] = { false, false };
};
/// VR: where the hand's space is in the world: its origin (voxels) and its right, down and ahead (unit vectors, true
/// proportions). A right hand's (the weapon held in it: its grip at the origin, its barrel ahead), or with none the head's,
/// so the weapon is where the desktop's "Weapon in hand" puts it (the hand's space then the desktop weapon's camera space),
/// pulled in towards the head's middle near a wall (pullIn; a hand's is slid back already, see FirstPersonMode::
/// vrUpdateRifle).
struct FirstPersonHeldFrame { double origin[3]; double right[3], down[3], ahead[3]; bool pullIn; };

/// One eye of a stereo frame (VR, see FirstPersonView::renderEyes): where it is and which way it looks in the world, and
/// its field of view, off centre as a headset's are (OpenXR's four angles, as their tangents).
struct FirstPersonEyeCamera
{
	double eye[3];                       // the eye, in voxels
	double forward[3], right[3], up[3];  // its axes: unit vectors in true proportions (see ZScale), x east, y south, z up
	double tangentLeft, tangentRight;    // the field of view's left and right edges: the tangents of their angles (left negative)
	double tangentUp, tangentDown;       // its top and bottom edges (down negative)
};

/**
 * First-person view of the battlescape.
 * Software ray caster over the LOFT voxel model (the same 16x16x24 voxels per tile
 * that line of fire uses), textured by projecting each tile part's isometric sprite
 * onto its voxels, lit from the game's own per-tile light, under a day/night sky,
 * with the map's ground running on to the horizon past a taped-off map border.
 * Draws straight into an 8-bit surface, so palette shading works as usual.
 *
 * The class is big, so its code is spread over one file per topic, and this declaration
 * follows the same order:
 *
 *   FirstPersonView.cpp               creating it, the camera, and drawing a frame (draw)
 *   FirstPersonViewTerrain.cpp        the voxel models of the map, doors, the per-frame tile snapshot
 *   FirstPersonViewRayCasting.cpp     colours, light and shadow, the sky, and the threaded ray caster
 *                                     (the ray walk itself is in FirstPersonViewRayWalk.h)
 *   FirstPersonViewSprites.cpp        units, items and markers drawn as sprites in the 3D world
 *   FirstPersonViewUpscaling.cpp      smoother sprites up close, made on a worker thread
 *   FirstPersonViewEffects.cpp        particles: explosions, fire, smoke, weather, UFO devices, glows;
 *                                     what the ambient sounds hear round the eye (ambientScene)
 *   FirstPersonViewShots.cpp          shots in flight, beams, impacts, bullet holes, explosions' sprites
 *   FirstPersonViewFlares.cpp         tactical flares and their light
 *   FirstPersonViewUfo.cpp            UFOs (an option): steady hulls with glowing lights, coloured light, an aura
 *   FirstPersonViewScreenEffects.cpp  effects on the screen itself: flames, blood, the hurt arc
 *
 * Constants and helpers the files share are in FirstPersonViewShared.h.
 *
 * A frame, in order (see draw):
 *   1. The camera: its shake and recoil, then its axes (updateCameraEffects, updateBasis).
 *   2. The world as it is this frame: a snapshot of every tile for the rays (snapshotTiles: each
 *      part's voxel model in the animation frame it shows, the light, smoke and doors swinging,
 *      and the byte per tile the rays read first), the palette's colours for the time of day
 *      (updateColors), and the particles moved on (updateParticles).
 *   3. The rays (castAllRays): one per pixel, or per block of pixels, walked through the voxel
 *      world (FirstPersonViewRayWalk.h) and shaded where it hits (shadeHit: the game's light,
 *      shadows, lamps, flares, haze), or the ground beyond the map, or the sky. This fills the
 *      picture, the depth buffer and the glow mask.
 *   4. What is in the world, drawn over that as sprites, dots and lines, hidden where the depth
 *      buffer says the world is nearer: marks on the walls, items, units, fire, shots and
 *      explosions, flares, beams; then the see-through smoke (farthest first), the particles,
 *      and the glow round whatever shines (drawLightHalos).
 *   5. Effects on the finished picture: the colour wash (night vision, tints, static), flames
 *      when the soldier burns, the hurt arc; last the icons over the downed and the markers.
 *
 * Threads: the rays, the see-through smoke and the colour wash are shared out between the
 * view's helper threads (see runOnAllThreads). Each thread takes small pieces of the job (a row,
 * a band of rows) from a shared counter until none are left, and writes only the pixels of its
 * own pieces, so the picture is the same whichever thread drew what. Everything else runs on the
 * game's thread. So code that a job calls may read the view's state, but write nothing outside
 * its own pixels (no caches filled on the way, no random numbers drawn).
 */
class FirstPersonView : public InteractiveSurface
{
public:
	// =====================================================================================
	// Data the ray caster works on (public: the ray walk in FirstPersonViewRayWalk.h uses it)
	// =====================================================================================

	/// Colour model of one MapData record: palette index per voxel, 0 = empty.
	struct VoxelModel
	{
		Uint8 color[24][16][16]; // [z][y][x]
		Uint16 glass[24][16];    // [z][y], bit x: window glass, seen through
		Uint16 lookOnly[24][16]; // [z][y], bit x: glass filled into an opening of the game's shape (see fillPaneOpenings): drawn, never in the way
		Uint16 clear[24][16];    // [z][y], bit x: behind a hole in the art (a glass door's pane, a fence's gaps), seen straight through (see findArtHoles)
		Uint8 min[3], max[3];    // inclusive bounds of solid voxels (x, y, z)
		bool empty;
		bool ghostly;            // a ghost of a part with no voxels (setting "Parts without shape"): seen through on some pixels, never in the way (see buildGhost, buildShape)
		bool solidGhost;         // a ghost the view draws solid, as the map draws it (low art, as crops: see buildRelief); still never in the way
		bool pulse = false;      // a frame of a part whose animation is a light pulsing, blinking or changing colour, not a thing in motion: it always cross-fades softly (see pulsingFrames, AnimatedNearShades)
		bool wayThrough;         // a wall one goes through: a door, or a wall the game lets one walk through (a curtain); a hidden face never borrows its look (see mirroredColor)
		bool water;              // a floor of the mod's water (RuleFirstPerson::isWater: TFTD's sea): its top is drawn as waves (see waterColor)
		Uint16 stillWater;       // a floor with still water on it (RuleFirstPerson::getStillWater: a pond, a swamp): the palette's colour groups, a bit each, whose pixels on its top are water and mirror; on a wall, a liquid screen's on its shown face (RuleFirstPerson::isLiquidScreen); 0 for none
		Uint16 screen[24];        // a liquid screen's show on its shown face (see liquidScreenFace): [z], bit along the wall (y on a west wall, x on a north wall): the pixels its animation changes, colour group or not; all 0 on other models
		bool screenWest;          // ... on a west wall's face, along y (else a north wall's, along x)
		bool glassScreen;         // ... behind glass (RuleFirstPerson::isGlassScreen): the show mirrors flat as a window pane does, without the liquid's ripples
		bool ventFan;             // fixed housing and a rotor on the wall's shown face
		Uint8 liquidHeight;       // a floor the art draws as a box of liquid (XPiratez's sewer sludge, see liquidHeightOf): its surface's height in voxels; 0 for none
		bool artFill;             // a floor or wall whose voxels leave out most of its art (a catwalk's grating, a fence: see sparseArt)
		bool openingGlass;        // glass filled into an opening of the game's shape (lookOnly bits, see fillPaneOpenings): a round going through breaks it (see breakGlassAt)
		bool foliage;             // a mass of foliage (see foliageArt): drawn leafy on a tile without a floor (leafyModel)
		Uint8 cropBlock;          // an object the art draws as a block of crops (X-Com Files' wheat, see cropBlockOf): the block's height in voxels; 0 for none
		Uint8 ghostKind;          // how a part without voxels was built (see buildModel): 0 not at all, 1 the mod's ghost shape, 2 a block of crops, 3 low art standing up, 4 a plain ghost, 6 a floor lying flat drawn solid (a pool's water), 7 a body made from the art (a console no one walks through), 5 not as a model: a flame, its art drawn as a sprite (see partKind)
		bool reliefRises;         // ... low art that rises (see lowArt)
		const VoxelModel *frameOf = nullptr; // a later animation frame's model: its record's first frame's, which a wall's paint goes by (see findWallPaints); null on a first frame
		const VoxelModel *ghost;  // a ghost model of the part's own, in the same tile where the part has no voxels: the liquid's surface (buildLiquid), the rest of the art (buildArtFill) or a block of crops (buildCropBlock); null for none
		float glow[3]; // centre of the brightest voxels in the top third (a lamp's bulb), in the tile
		int glowCount;
		Uint8 glowColor;     // one of those bright colours
		Uint8 glowMinZ;      // only voxels from this height up shine
		Uint8 plan[16][16];  // [y][x] the colour seen from above: an underside shows this (the iso art never shows undersides)
		Uint8 ceiling;       // a thin plate's (floor, roof) underside: its most common top colour, 0 if not a plate
		Uint8 east[24][16];  // [z][y] the colour seen from the east: a west-facing side shows this (the iso art shows only east and south sides)
		Uint8 south[24][16]; // [z][x] the colour seen from the south: a north-facing side shows this
		// Only on a UFO part's steady model (the UFO lights option, see FirstPersonViewUfo.cpp):
		const Uint16 (*lit)[16];        // [z][y], bit x: the voxel is one of the part's lights; null on other models
		const Uint8 (*exposed)[16][16]; // [z][y][x]: the voxel's open faces (bit per face: +x -x +y -y +z -z), for smooth hull shading
		Uint8 pulseKind;                // how its lights pulse: 1 small lights, 2 a big lit panel (a lift pad), 0 none

		Uint16 waterGroups() const { return water ? 0xFFFF : stillWater; }
		bool waterPixel(Uint8 raw) const { return raw && (waterGroups() & (1u << (raw >> 4))); }
	};
	/// Wall paint: does a tile's wall part, the model it shows this frame, still stand as the wall a paint was found
	/// for (that wall's first frame's model), in any frame of its animation? Its rubble doesn't (see findWallPaints).
	static bool showsWall(const VoxelModel *shown, const VoxelModel *wall) { return shown && (shown->frameOf ? shown->frameOf : shown) == wall; }
	/// Does a model stand as a diagonal wall, its voxels stepping across the tile at 45 degrees (a mirror on it reflects
	/// off the flat slanted face: see the function)? 0 no; 1 from the tile's north-west corner to its south-east; 2 from
	/// its north-east corner to its south-west.
	static int diagonalWallOf(const VoxelModel &model);
	/// The floor over a unit's head (see UnitCeilingLevels): the first level above it where half its tiles or more have a
	/// floor (a lift's pad too, which the map draws over it), as its picture and body are drawn cut off and as the lines of sight and
	/// fire meet them; none (NoCeilingCut) where that would leave less than UnitCeilingCutLeast of its height.
	/// @param feetZ Where it stands, in voxels.
	static double unitCeiling(const SavedBattleGame *save, const BattleUnit *unit, double feetZ);
	/// A tile's solid mask: for each row of voxels, [z][y], a bit for each x where any of the
	/// tile's parts has a voxel (window glass included). See TileView::solid.
	typedef const Uint16 (*SolidRows)[16];
	/// Per-frame snapshot of what a ray needs to know about a tile.
	struct TileView
	{
		const VoxelModel *part[4];
		const VoxelModel *next[4]; // an animated part's next frame, which it dissolves into
		Uint8 min[3], max[3];
		Uint8 light;     // the game's shade for the tile: 0 brightest .. 15 darkest
		bool discovered; // the floor (and the object on it) has been seen
		Uint8 seen;      // bit per part seen: walls are seen from either side, like on the map
		Uint8 seenDoors; // bit per wall part: a door the squad has seen (3DIso: lit as the map lights it, beside a floor not found)
		bool empty;
		Sint16 swing[2]; // door swings reaching into this tile this frame, -1 none
		Uint8 emissive;  // bit per part: a light source, whose bright voxels shine
		Uint8 ufoGlow;   // a UFO's light here (the UFO lights option, once the UFO has been seen): 0 none .. 255 full
		Uint8 smoke;     // the game's smoke on the tile (0 none; a fresh smoke grenade makes about 15), once discovered
		bool burning;    // the tile is on fire (its smoke blocks sight as fire does)
		SolidRows solid; // [z][y], bit x: solid (or glass) in any of the parts, so a ray knows where to look at them
	};
	/// What a ray walking past a tile needs to know first, a byte per tile (see snapshotTiles):
	/// whether there is anything in it to trace (parts or a swinging door), a door swinging
	/// through it, and in the top five bits the height of its highest solid voxel (0..23),
	/// so a ray passing above everything in the tile (a floor, most often) needn't look inside.
	enum TileFlag : Uint8 { TileTraced = 1, TileSwinging = 4 };
	static constexpr int TileTopShift = 3; // where the highest solid voxel's height sits in the flags
	/// A door swinging open, as a thin slab turning around its hinge.
	struct DoorSwing
	{
		float hinge[2];          // world x, y
		float dir[2];            // unit vector along the door
		float z0, z1;            // world z range
		const VoxelModel *model; // the closed door, for its colours
		bool westWall;           // closed door was a west wall (runs along y) rather than a north wall
	};
	/// What a ray hit inside the map.
	struct Hit
	{
		Uint8 color;
		float t;
		int axis;       // axis of the face it entered through, -1 if unknown
		int tile;       // tile index
		int part;       // tile part hit, -1 for a swinging door
		bool ghost;     // the part's own ghost was hit (VoxelModel::ghost: a liquid's surface, the rest of a fence's art), not the part itself
		Uint8 voxel[3]; // which voxel of the part (x, y, z in the tile)
		bool glass;     // the ray went through window glass on the way
		bool emissive;  // hit the bright part of a light source
	};
	/// On its way to black a colour passes through this many darker colours of the palette (each
	/// the nearest to it dimmed a step further, see SceneColors::darkFade), dithered between
	/// neighbours. Straight from the group's darkest to black, the groups that end well short of
	/// black (the reds end at a clear dark red) showed a dark room as red dots on black (a player's
	/// soldier camera in an XPiratez mansion).
	static const int DarkFadeSteps = 3;
	/// Palette colours picked for the current palette and time of day.
	struct SceneColors
	{
		Uint8 sky[32];  // horizon .. zenith
		Uint8 cloud[8]; // lit .. shadowed
		Uint8 haze, star, moon, sun, tapeYellow, tapeBlack, post;
		Uint8 faintStar; // the fainter stars of the sky out of the air (space, the Moon)
		Uint8 earth[4];  // the Earth seen from the Moon or from orbit: its sea lit, its night side, its clouds, the glow of its air
		Uint8 trajectory; // the path a throw or shot aimed now would take (light cyan, unlike anything else drawn)
		Uint8 trajectoryForced; // ... that of a forced arcing shot (yellow: it may meet something on the way)
		Uint8 laserSight, laserDot; // ... that of a straight shot: a thin red laser, and its brighter dot where it ends
		Uint8 forcedDot; // ... a straight shot forced ("Force blocked shots"): the laser yellow, as a forced arc, and this its dot
		Uint8 laserRefused; // ... a straight shot the game will refuse (no line of fire): the laser dimmed, dark red
		Uint8 nightLight; // the white of a path glaring under night vision (mixed into the goggles' brightest green)
		Uint8 blastRing[6]; // setting "Blast radius": its ring, by the damage: high explosive, plasma, laser, fire, stun and smoke, anything else
		Uint8 noVideo; // a camera's feed gone (see FeedCut): black, as near as the palette has it
		float night; // 0 day .. 1 night
		bool underwater; // under the sea: TFTD's battles under water, and the big mods' sea floor
		bool overcast;   // rain or snow: clouds hide the sun, the moon and the stars
		int ambient;        // shade of open ground under the sky
		float faceShade[6]; // extra shade per face normal: +x -x +y -y +z -z
		float indoorFaceShade[6]; // ... indoors, where no sun shines (see indoorsAt): as at night
		float sunDir[3], moonDir[3];
		float shadingDir[3];  // where the light that shades a face by its direction comes from: the sun, or straight up under clouds
		float shadingTurn;    // how many shades darker a face turned away from that light is
		float shadingBase;    // the shades every face out of doors takes on top (the clouds dim the day)
		float cloudTime;
		float fanCos, fanSin;     // one rotor phase for the whole picture
		Uint8 glassTint[256]; // each colour as seen through glass
		Uint32 paletteHash;   // palette the tint table was built for
		Uint8 fire[4];        // white-hot .. dark red
		Uint8 blood[2];       // splatter on the screen: dark, bright
		Uint8 runDarkest[256], runLightest[256]; // each colour's run of shades in its group that are still its colour (see bloodShaded)
		Uint8 smoke, spark, dust, rain, snow, sand, firefly, bubble;
		Uint8 speck;           // the white specks a rocket leaves hanging along its path
		Uint8 glassShard[3];   // a window's shards (see spawnGlassShards): pale cyan, white, grey-blue
		Uint8 marker, marine;
		Uint8 markerSquadSeen, markerLineOfFire; // enemy markers: the game's green button's colour, and a yellow
		Uint8 markerWounded, markerPassingOut;   // our own (setting "Wounded markers"): the game's blue and purple buttons' colours
		Uint8 sprayMark, sprayNext; // a spray burst's marks and the line between them (light green), the stretch to the next (grey)
		Uint8 hitbox[3];       // hitboxes (setting "Hitboxes"): X-COM's, the aliens', the civilians'
		Uint8 downedIcon[5];   // icons over the downed: flame, its heart, blood, the shock's bolt, out cold
		Uint8 edgeDot;         // the discreet map edge's dots
		Uint8 unexplored;      // terrain not explored yet: plain shapes in this slate colour
		Uint8 rock;            // the rock round an underground map and over it
		Uint8 redTint[256];    // each colour washed with red (hurt, dying)
		Uint8 blueTint[256];   // ... with dark blue (passing out)
		Uint8 orangeTint[256]; // ... with orange (falling under mind control)
		Uint8 whiteTint[256];  // ... with white (a breakdown)
		Uint8 greenTint[256];  // ... with a sickly green (turning into a zombie)
		Uint8 purpleTint[256]; // ... with purple (the edges, looking through a unit under our mind control)
		Uint8 grey[4];         // TV static
		Uint8 glitchGreen[2];  // a digital feed's broken blocks: bright and dark green
		Uint8 flareTint[256];  // each colour in a flare's red light
		Uint8 darkFade[DarkFadeSteps][256]; // each colour on its way to black: dimmed by 1 .. DarkFadeSteps of the DarkFadeSteps + 1 steps there
		// Each colour 1 .. 15 shades darker within its group (no further than its group's darkest): its group's shade so many
		// steps on, as the palette's ramp and the map have it; but where that step turns a white or a grey into a colour, the
		// palette's colour nearest the colour itself darkened to the step's brightness (see shadedColor; a player, GitHub
		// issue #300: Final Mod Pack's white siding, the top of a pink ramp, pink in a wall's shade). Through night vision the
		// ramp, as ever (the goggles show a colour by its shade alone).
		Uint8 shaded[15][256];
		Uint8 shadedKept[2][256]; // ... which of those steps are the colour darkened: shades 1 .. 8 a bit each in the first row, 9 .. 15 in the second (the full-colour picture takes the colour itself darkened there, see shadedRgb)
		Uint8 unseenTint[256]; // each colour as unexplored terrain shows it, drawn ("Unseen terrain": Visible): toned towards slate grey
		Uint8 charTint[256];   // each colour charred (setting "Gore", a body fire killed): darker and greyer, see charredBody
		Uint8 flareFire[3];    // flare flame: red, orange, yellow
		static constexpr int HazeSteps = 8; // the distance haze blends colours towards the haze in this many steps
		Uint8 hazeTint[HazeSteps + 1][256]; // each colour blended towards the haze, step 0 (itself) .. HazeSteps (the haze)
		Uint32 hazeTintKey;    // the palette and haze colour the haze tables were made for
		Uint32 worldTintKey = 0; // the palette and night vision's state the glass, flare and unseen tables were made for
	};

	// =====================================================================================
	// Setting the view up
	// =====================================================================================

	/// Creates the first-person view.
	FirstPersonView(Game *game, int width, int height, int x, int y);
	/// Cleans up the first-person view.
	~FirstPersonView();
	/// Begin watching hits afresh when this view returns.
	void setVisible(bool visible) override;
	/// Sets the battle to render.
	void setSavedBattleGame(SavedBattleGame *save);
	/// Sets the isometric map, for projectiles and explosions.
	void setMap(Map *map) { _map = map; }
	/// Draws the view now if anything asked for it since it was last drawn, as blit does first;
	/// for drawing it straight onto the screen magnified (see FirstPersonMode::blit).
	void drawIfAsked() { if (_redraw) draw(); }
	/// 3DIso on the card: this frame's preparation done and its rays sent to the card now, not waited for; the draw that
	/// follows (drawIfAsked) takes the picture from there. The CPU's map and HUD are drawn meanwhile (see FirstPersonMode::blit).
	/// @return Whether the rays are on their way (else the draw does all as ever).
	bool startCardFrame();
	/// A 3DIso frame started on the card (startCardFrame) and not drawn yet.
	bool cardFramePending() const { return _cardStarted; }
	/// Work over a picture's rows, in bands of rows on all the view's threads at once (see runOnAllThreads): `work(first,
	/// end)` for each band [first, end), each taken by whichever thread is free; returns when all are done. The work may
	/// write only its own band's rows. A small picture is done on this thread alone (waking the helpers costs more).
	/// @param rows The picture's rows.
	/// @param work What is done to a band.
	/// @param bandRows The rows of a band (a multiple of anything the work keeps by rows, a grid's cell).
	void forEachBand(int rows, const std::function<void(int, int)> &work, int bandRows = BandRows);
	/// The same for a picture going with a view (see FirstPerson::presentView): on the view's threads if it is a 3D
	/// view, else on this thread alone.
	static void forEachBandOf(const Surface *view, int rows, const std::function<void(int, int)> &work, int bandRows = BandRows);
	/// Pieces of work on all the view's threads at once, `work(piece)` for each piece from 0 on, each taken by whichever
	/// thread is free; returns when all are done. One piece: on this thread alone.
	void forEachPiece(int pieces, const std::function<void(int)> &work);
	/// One frame on (see FirstPersonMode::blit): a 3DIso frame started on the card drawn now, with the camera it was started
	/// with, its picture shown by the screen's next frame; what asked for a draw since still asks.
	void finishCardFrame() { if (!_cardStarted) return; const bool asked = _redraw; draw(); _redraw = asked; }
	/// The picture as it was drawn last onto a surface, not drawn anew (a 3DIso frame on its way on the card meanwhile).
	void blitPicture(SDL_Surface *surface) { const bool asked = _redraw; _redraw = false; blit(surface); _redraw = asked; }
	/// Whether the view is shown at all (visible and not hidden), as blit has it.
	bool shown() const { return getVisible() && !_hidden; }
	/// Asks for the world in full colour too (setting "True colour"): the mode, for the view it lays into the display itself.
	void setWantsTrueColor(bool wanted) { _wantsTrueColor = wanted; }
	/// Whether the graphics card draws the frames now (setting "Renderer": GPU), after waiting so long at most for one being opened.
	static bool gpuReady(int waitMilliseconds);
	/// Whether the graphics card is still being opened (and opens it if nobody asked yet).
	/// How far the card has got with getting ready: 0 to 100 (100 ready), -1 nothing to tell (see FirstPersonGpu::openingProgress).
	static int gpuProgress();
	/// While the battle's first frames are drawn ahead ("PREPARING 3D"): called after each kind of frame drawn ahead for the card, to show it.
	static void setPrimeProgress(std::function<void()> progress) { _primeProgress = std::move(progress); }
	static bool gpuOpening();
	/// Whether settings the card's programs hang on ("Surface relief", "Reflections", ...) changed since they were built: a frame
	/// with them would wait for the driver to build theirs (seconds; many with Mesa's LLVM on a Steam Deck).
	static bool gpuProgramsStale();
	/// Those programs built now, for the settings as they are (on the card's thread; the caller waits: see
	/// FirstPersonMode::rebuildCardPrograms), and how far that has got: 0 to 100.
	static void gpuBuildPrograms();
	static int gpuBuildProgress();
	/// This frame's world in full colour, if the graphics card gave it: a 0x..RRGGBB number a pixel, and the palette colour each
	/// pixel had from its ray; a pixel of the finished picture that still has that colour may be shown in the full one,
	/// unless something was drawn over it (see drawnOver).
	/// @param smokeVeil Receives, in a frame with light in the air (setting "Light shafts"), how much see-through smoke
	/// lies over each pixel (0: none): there the air's light belongs on the smoke drawn; else null.
	bool trueColor(const Uint32 *&fullColors, const Uint8 *&rayColors, const Uint8 *&smokeVeil) const
	{
		if (!_hasTrueColor) return false;
		fullColors = _trueColor.data();
		rayColors = _rayColors.data();
		smokeVeil = _hasLightShafts ? _smokeVeil.data() : nullptr;
		return true;
	}
	/// Whether a unit's, a body's or an item's picture or a mark was drawn over a pixel's ray this frame, smoke over it or
	/// not: the ray's full colour and the light in its air are then not that pixel's, whatever its palette colour. (A body the
	/// colour of the ground behind it took the ground's light, through night vision its green, in patches; a unit in lit
	/// smoke the light of the wall behind it, and stood there as a ghost. A player, GitHub issues #242 and #243.)
	bool drawnOver(size_t pixel) const { return _ownColours[pixel] != 0 || _unitVeil[pixel] != 255; }
	/// 3DIso on the map's slant: does the map draw something of a level above this one at a pixel (see _isoKeys)? The map
	/// draws the levels one after another, each over everything of those below; 3DIso's floors are pushed back from the
	/// depth test (IsoFloorBehind, see isoArtAlong), so what goes by depth alone keeps the map's rule by this. False in 3D.
	bool isoAboveLevel(size_t pixel, int level) const
	{
		if (!_iso || level < 0 || pixel >= _isoKeys.size()) return false;
		// Compare against the next floor's first tile. This avoids an integer
		// division for every particle and smoke pixel on the same level.
		return (_isoKeys[pixel] >> 4) >= (Uint64(level) + 1) * _isoTilesPerLevel;
	}
	/// 3DIso: the level a point is on, by its height in voxels (a voxel's slack up: what stands on a floor is on its level).
	static int isoLevelOf(double z) { return (int)std::floor((z + 1.0) / Position::TileZ); }
	/// This frame as the graphics card put it together (see gpuPresent), if it did: a 0xFFRRGGBB number a pixel. The view's own
	/// surface then holds only what the CPU drew last (0 elsewhere).
	bool cardPicture(const Uint32 *&pixels) const
	{
		if (!_hasCardPicture) return false;
		pixels = _cardPicture.data();
		return true;
	}
	/// The texture belongs to the last picture, but its fence is consumed by the first flip.
	/// Pauses and frozen cameras can show that picture again without a GPU readback (#347).
	bool cardOnCard(unsigned &texture, void *&fence)
	{
		if (!directFrame()) return false; // (one of a card opened again since: gone)
		texture = _cardTexture;
		fence = _cardFence;
		_cardFence = nullptr;
		return true;
	}
	/// Discard the previous picture on a real redraw or when the feed cuts to black.
	void discardPicture() { _cardOnCard = _hasTrueColor = _hasCardPicture = false; }
	/// 3DIso drawn and shown on the card, the whole frame (a player, GitHub issue #309; the owner: "It should be drawn from the
	/// card and no ping-pong with the cpu"): its rays, units, items and effects by the card's passes, as the turned view's, on
	/// the map's own slant too; its frame left on the card for the game's window (see gpuPresent, FirstPersonMode::blit).
	void setIsoOnCard(bool on) { _isoOnCard = on; }
	bool isoOnCard() const { return _isoOnCard; }
	/// Uses another view's voxel models instead of building its own (a small extra view). Set
	/// before the battle, so the models aren't built twice.
	void shareCache(FirstPersonView *owner);
	/// Draws the units' voxel bodies from these (the 3D mode's: one body for each unit for all its views and the battle's
	/// hits) instead of its own; null: its own. Set before the battle.
	void useVoxelUnits(VoxelUnits *units) { _voxelUnits = units ? units : &_ownVoxelUnits; }
	/// Turns particles (sparks, smoke, weather...) on or off for this view.
	void setParticles(bool on) { _particlesOn = on; }
	/// Blends the game's per-tile light smoothly instead of tile by tile.
	void setSmoothLighting(bool smooth) { _smoothLighting = smooth; }
	/// Sets how far the view reaches, in tiles.
	void setMaxDistance(int tiles);
	/// Sets the horizontal field of view, and how many times the zoom narrowed it.
	void setFieldOfView(double degrees, double zoom = 1.0);
	/// Draws the enemy markers this many times bigger (big screens).
	void setUiScale(int scale) { _uiScale = scale; }

	// =====================================================================================
	// The camera
	// =====================================================================================

	/// Sets the unit being looked through (not drawn).
	void setCameraUnit(const BattleUnit *unit) { _cameraUnit = unit; }
	/// Gets the unit being looked through (null: none).
	const BattleUnit *getCameraUnit() const { return _cameraUnit; }
	/// Setting "Realistic hitboxes": a unit's picture card as this view draws it standing at a point (see drawSprite): one picture column to the right and one row up, in voxels.
	void cardAxes(const double world[3], double scale, double column[3], double row[3], double layBack = 0.0) const;
	/// Setting "Realistic hitboxes": the height this view stands a unit on at a point (see standingHeight), if it has drawn the map.
	bool standingHeightNow(const double world[3], double &height, const BattleUnit *unit) const;
	/// Lower bound for a grounded camera, measured above the floor rather than its vegetation.
	double minimumEyeZ(double x, double y, int level) const;
	/// Upper face of a visible translucent liquid in this tile, or zero on dry ground.
	int liquidSurfaceZ(const double world[3]) const;
	/// Setting "Realistic hitboxes": where this view drew a unit's feet in its last frame (between the game's small steps as it
	/// eases them, see drawUnits), if it drew it then.
	bool drawnFeet(const BattleUnit *unit, double feet[3]) const;
	/// How much this view lifted a unit's voxel body off its floor in its last frame (a unit the game holds off the ground), voxels.
	double drawnLift(const BattleUnit *unit) const;
	/// Setting "Realistic hitboxes": the smooth (upscaled) picture of a unit this view drew last, if it drew this very frame smooth
	/// (seen from that side, those pixels; see drawUnits); null else. Its factor set.
	const Surface *smoothPicture(const BattleUnit *unit, int rotation, const std::vector<Uint8> &pixels, int &factor) const;
	/// 3DIso (research): the camera the isometric map draws with: looking down the voxel grid's diagonal (yaw -135,
	/// pitch -30 in true proportions), from so far away that its rays are parallel, a pixel the map's pixel (the map's
	/// offset, in its pixels), nothing above the map's view level.
	void setIsoCamera(double mapOffsetX, double mapOffsetY, int viewLevel, int lowLevel, int highLevel);
	/// 3DIso: the point the isometric camera's view middle shows (voxels), for the map's offset and view level.
	void isoPivot(double mapOffsetX, double mapOffsetY, int viewLevel, double pivot[3]) const;
	/// The flight between 3DIso and a soldier's eyes (research): the view drawn in 3D as ever, from wherever the camera is,
	/// the eye outside the map too (the rays start where they enter it, under the height cutTop); nobody looked through
	/// until the last moment (lookThrough). keepPicture: what the view shows now is kept, and for the share 1 - shown3D of
	/// the pixels (a dither) shown over the 3D picture: the map's picture dissolving into the 3D one.
	void setFlightCamera(const double eye[3], double yawDegrees, double pitchDegrees, double halfFovTangent, float cutTop, const BattleUnit *lookThrough, float shown3D);
	/// 3DIso's extras over the baseline (research), a bit each: the 3D view's enemy and wounded markers, the icons over the
	/// downed, smooth light (each pixel lit by the game's light where it is in the world, not by its tile's alone). 0: the
	/// baseline, as the map draws it. Then the 3D view's own drawing over the map's: its effects (sparks, blood, debris,
	/// glass, muzzle flashes, marks on walls and floors, the glow round lights), its shots and explosions (in the map's
	/// place: tracers, beams, pellets, 3D blasts), its smoke and fire (in the map's place: clouds and flames), the facing
	/// rings while their key is held, the units as their voxel bodies, the units' hitbox outlines, the coloured light of
	/// shots, blasts and fires.
	/// 3DIso drawn at another size than the map's (its extra "display": the display's own resolution) and zoomed: the map's
	/// canvas size, and how many view pixels a map pixel is (the zoom about the map's middle included). The default: the view's
	/// own size, 1.
	/// 3DIso turned from the map's own side (extra "turn"), degrees clockwise seen from above; 0: the map's side. Turned, it is
	/// drawn in 3D (the art exists from the map's side alone), from the same far camera turned about the view's middle.
	static constexpr double IsoFarBack = 524288.0; // 3DIso: how far back its camera stands (voxels, true proportions): see setIsoCamera
	static constexpr double IsoNearBack = 5000.0;  // 3DIso tilted its flattest: the eye this near (a slight perspective, see setIsoCamera)
	static constexpr size_t IsoCardArtMostBytes = 64u << 20; // 3DIso on the card: its store of frames is begun anew past this (see IsoCardArt)
	void setIsoTurn(double degrees) { _isoTurn = degrees; }
	/// 3DIso tilted from the map's slant (degrees, more: steeper); turned or tilted it is drawn in 3D, as turned.
	void setIsoTilt(double degrees) { _isoTilt = degrees; }
	/// 3DIso turned or tilted: how near the map's own slant it still is, 1 on it, 0 from 20 degrees of turn or 10 of tilt on:
	/// the units keep the map's walk and shade as long as the picture is near it, and go over to the 3D
	/// view's gradually (no jump as a turn starts or ends; see drawUnits).
	float isoSlantShare() const
	{
		if (_iso) return 1.0f;
		if (!_isoTurned) return 0.0f;
		const double turnOff = std::abs(_isoTurn - 360.0 * std::round(_isoTurn / 360.0));
		const float away = std::min(1.0f, (float)std::max(turnOff / 20.0, std::abs(_isoTilt) / 10.0));
		return 1.0f - away * away * (3.0f - 2.0f * away);
	}
	/// 3DIso in our 3D art (the voxels' colours in the 3D view's light) at the map's own slant too, the map's overlays and
	/// order as ever; false: the original art there (the purists').
	void setIsoVoxelArt(bool on) { setIsoVoxelShare(on ? 1.0f : 0.0f); }
	/// The same between the two: the share of pixels in our 3D art (dithered), the rest in the original (a live cross-fade).
	void setIsoVoxelShare(float share) { _isoVoxelShare = std::clamp(share, 0.0f, 1.0f); _isoVoxelArt = _isoVoxelShare > 0.0f; }
	/// 3DIso scrolled smoothly: the map's own offset less where the picture shows it now (map pixels, see isoMapX).
	void setIsoShift(double x, double y, double lift = 0.0) { _isoShift[0] = x; _isoShift[1] = y; _isoShift[2] = lift; }
	/// 3DIso: the map's overlay drawn with the map's offset moved by so many map pixels (where the picture shows it, see
	/// FirstPersonMode::blit), so each view pixel takes the overlay's pixel so many on.
	void setIsoOverlayMoved(int x, int y) { _isoOverlayMoved[0] = x; _isoOverlayMoved[1] = y; }
	/// 3DIso: the levels' cut (voxels up; after setIsoCamera), sliding between levels in 3D.
	/// 3DIso: the cut at the top (see _isoTop), and while it slides to another level how soft its edge is (voxels: a dithered
	/// share of the pixels cut up to so much lower, so a floor it passes dissolves instead of going at once; 0 at rest).
	void setIsoCut(float top, float softness = 0.0f) { _isoTop = top; _isoCutSoftness = softness; }
	/// 3DIso, turned or not, and its flight (research): is a thing at this height (voxels) on a level the picture shows? Under
	/// the cut at its top (the view level's, sliding, or the flight's), and with the map's "single layer" not under that level.
	bool isoLevelShown(double z) const
	{
		// A turned map shares the flight projection, but still clips below the selected layer.
		if (_iso || _isoTurned) return z < _isoTop && z >= _isoLowLevel * (double)Position::TileZ;
		return !_flight || z < _isoTop;
	}
	/// ...and is the 3D view's culling by distance from the eye off? (3DIso's eye is far off: the map is all near.)
	bool isoNoDistanceCull() const { return _iso || _isoTurned || _flight; }
	/// A flame belongs to the tile carrying its candle, even if its art extends above it.
	bool tileEffectVisible(int level, const double point[3]) const
	{
		return isoLevelShown(level * Position::TileZ + 1.0) && (isoNoDistanceCull()
			|| (std::abs(point[0] - _eye[0]) <= _maxDistance && std::abs(point[1] - _eye[1]) <= _maxDistance));
	}
	/// 3DIso: the share of pixels showing the new picture, the rest the kept one (keepPicture): a dissolve between the
	/// original art and 3D, or two levels of the art.
	void setIsoDissolve(float shown) { _flightShown3D = shown; }
	/// The flight's ceiling (research): the share of pixels drawn without the levels' cut (dithered), the ceiling over the
	/// soldier fading in on the way into their eyes.
	void setFlightCeiling(float share) { _flightCeiling = share; }
	/// 3DIso's flight (research): the share of what the squad hasn't found drawn black, as 3DIso has it (1 at its end, 0: the 3D view's way).
	void setFlightUnknownDark(float share) { _flightUnknownDark = share; }
	/// 3DIso's flight: how much of the 3D view's darkening and haze with distance shows (0 at the map, which has none, rising).
	void setFlightDistanceShare(float share) { _flightDistanceShare = share; }
	/// 3DIso's flight: the share of the 3D view's lean the units' pictures take (0 upright, as 3DIso stands them; 1 as the 3D
	/// view leans them), so they don't jump from 3DIso's upright card as the flight sets off (see spriteCardTilt).
	void setFlightCardLean(float share) { _flightCardLean = share; }
	/// 3DIso turned: the map's cursor's tile, drawn as a box (the map's own cursor is on its own side's picture); -1: none.
	void setIsoCursor(int x, int y, int z) { _isoCursor[0] = x; _isoCursor[1] = y; _isoCursor[2] = z; }
	/// 3DIso: the tile a view pixel shows on a level's floor (in 3D: for the turned view's mouse); false if none.
	bool isoTileAt(double viewX, double viewY, int level, int &tileX, int &tileY) const;
	/// The scene's scale includes camera zoom; UI marks follow only the map-to-display pixel ratio.
	void setIsoScale(int mapWidth, int mapHeight, double zoom)
	{
		_isoMapSize[0] = mapWidth; _isoMapSize[1] = mapHeight; _isoZoomTotal = zoom;
		_uiScale = std::max(1.0, getWidth() / (double)std::max(1, mapWidth));
	}
	/// 3DIso: rays per pixel of the map's canvas, including zoom and the effective
	/// GPU render scale (see FirstPersonViewGpuAccess::fillFrame). The picture moves in
	/// whole ones of these, so its pixels stay as they are while it scrolls.
	double isoRayGrid() const
	{
		return std::max(1e-6, _isoZoomTotal * (_gpuCastRays ? renderScalePercent() / 100.0 : 1.0));
	}
	/// 3DIso: a view pixel's middle on the map's canvas (fractional), and back.
	double isoMapX(double viewX) const { return isoMapWidth() / 2.0 + _isoShift[0] + (viewX + 0.5 - getWidth() / 2.0) / _isoZoomTotal; }
	double isoMapY(double viewY) const { return isoMapHeight() / 2.0 + _isoShift[1] + (viewY + 0.5 - getHeight() / 2.0) / _isoZoomTotal; }
	double isoViewX(double mapX) const { return getWidth() / 2.0 + (mapX - _isoShift[0] - isoMapWidth() / 2.0) * _isoZoomTotal; }
	double isoViewY(double mapY) const { return getHeight() / 2.0 + (mapY - _isoShift[1] - isoMapHeight() / 2.0) * _isoZoomTotal; }
	/// 3DIso, turned or not: where a point (voxels) shows on the picture as last set up (view pixels, fractional, may be off
	/// it); false behind the camera.
	bool isoViewOf(const double voxel[3], double &viewX, double &viewY) const { double depth; return projectToScreen(voxel, viewX, viewY, depth); }
	/// 3DIso's finished picture in full colour (extra "true colour"), including rotation and flight: 0 where the
	/// palette's colour is shown; null: none. A perspective GPU view's surface holds only its last overlays, so its finished
	/// card picture must reach the display too (as the soldier's view does through FirstPersonMode::drawOverlays).
	const Uint32 *isoFullColours() const
	{
		if (!(_iso || _isoTurned || _flight) || !(_isoExtras & IsoExtraTrueColour)) return nullptr;
		const size_t pixels = (size_t)getWidth() * getHeight();
		if ((_isoTurned || _flight) && _hasCardPicture && _cardPicture.size() == pixels) return _cardPicture.data();
		return _isoFullShown.size() == pixels ? _isoFullShown.data() : nullptr;
	}
	double isoZoom() const { return _isoZoomTotal; }
	/// 3DIso: its art drawn smooth (zoomed in, "Smooth sprites"): the map's items, smoke and fire are drawn here smooth too,
	/// not taken blocky from the map's overlay (with the 3D effects they're the 3D view's anyway).
	bool isoMapSpritesSmooth() const { return _iso && _isoSmoothFactor > 0 && _isoSmoothShare >= 0.5f; }
	/// ...as the map's overlay was told this frame (it draws before the view: one choice for both).
	void setIsoMapSpritesNow(bool on) { _isoMapSpritesNow = on; }
	/// 3DIso: how far back its eye stands from the point the view's middle shows (true proportions; see setIsoCamera).
	double isoBack() const { return _isoBack; }
	int isoMapWidth() const { return _isoMapSize[0] > 0 ? _isoMapSize[0] : getWidth(); }
	int isoMapHeight() const { return _isoMapSize[1] > 0 ? _isoMapSize[1] : getHeight(); }
	enum IsoExtra { IsoExtraMarkers = 1, IsoExtraDowned = 2, IsoExtraSmoothLight = 4, IsoExtraEffects = 8, IsoExtraShots = 16, IsoExtraSmoke = 32, IsoExtraFacing = 64, IsoExtraVoxelUnits = 128, IsoExtraOutlines = 256, IsoExtraColouredLight = 512, IsoExtraDisplay = 1024, IsoExtraTrueColour = 2048, IsoExtraTurn = 4096, IsoExtraLayer = 8192, IsoExtraWeather = 16384 };
	void setIsoExtras(int extras) { _isoExtras = extras; }
	int isoExtras() const { return (_iso || _isoTurned) ? _isoExtras : 0; }
	/// Keeps the picture the view shows now, to dissolve from or into during a flight (see setFlightCamera).
	void keepPicture();
	/// 3DIso: the 3D view's shots, smoke, fire and effects over the map's overlays (see IsoExtra), depth-tested.
	void drawIsoEffects();
	/// 3DIso under the map's night vision: what `draw` puts on the picture, in the goggles' colours (see there).
	void drawInIsoGoggles(const std::function<void()> &draw);
	/// Ends a flight: back to 3DIso or to nothing.
	void endFlight() { _flight = false; }
	bool inFlight() const { return _flight; }
	/// 3DIso: whether the view draws as the isometric map does.
	bool isoMode() const { return _iso; }
	/// 3DIso: the depth of each pixel of the last frame (along the view, from the far eye; infinity where nothing is).
	const float *isoDepths() const { return _depthBuffer.data(); }
	/// 3DIso: the map's overlays (see Map::setOverlayTarget), laid over each frame; null: none.
	void setIsoOverlay(Surface *overlay) { _isoOverlay = overlay; }
	/// Places the eye, in voxels.
	void setEye(double x, double y, double z);
	/// Does this column end in a solid-looking ceiling? For the eye and weather only.
	bool coveredAtTop(int tileX, int tileY) const;
	/// Gets the eye, in voxels.
	void getEye(double out[3]) const;
	/// Gets the eye without this frame's shake, in voxels: the side units are seen from (see unitViewRotation).
	void getSteadyEye(double out[3]) const;
	/// Looks along a unit direction (0 = north, clockwise), level.
	void lookAlong(int unitDirection);
	/// Turns the camera.
	void rotate(double yawDegrees, double pitchDegrees);
	/// Points the camera at a point in voxels.
	void lookAt(const double target[3]);
	/// The yaw and pitch (degrees) the camera would have looking at a point in voxels; false for a point at the eye.
	bool anglesTo(const double target[3], double &yawDegrees, double &pitchDegrees) const;
	/// Tilts the view to one side (a lean), in degrees: positive to the left.
	void setRoll(double degrees);
	/// Gets the look direction around the vertical axis, in degrees (0 = east, 90 = south).
	double getYawDegrees() const;
	/// Gets how far the view looks up (negative: down), in degrees.
	double getPitchDegrees() const;
	/// Gets the (normalized) direction of the ray through a pixel of the view.
	void getRayDirection(double pixelX, double pixelY, double out[3]);
	/// The same, with the camera's axes as they are (already worked out for this frame: while drawing it).
	void rayDirectionThrough(double pixelX, double pixelY, double out[3]) const;

	// =====================================================================================
	// VR: the view for two eyes (FirstPersonViewStereo.cpp)
	// =====================================================================================

	/// One eye of a stereo frame (see renderEyes and FirstPersonEyeCamera).
	typedef FirstPersonEyeCamera EyeCamera;
	/// VR: the weapon in hand's model and frame (see FirstPersonHeldModel, FirstPersonHeldFrame).
	typedef FirstPersonHeldModel HeldModel;
	typedef FirstPersonHeldFrame HeldFrame;
	/// An eye's picture from renderEyes (see eyePicture): 8-bit in the view's palette, its size and row pitch; the field
	/// of view it shows (the one asked for, widened on one axis where the picture's shape needs that for square pixels);
	/// and where the aim point given to renderEyes is on it.
	struct EyePicture
	{
		Uint8 *pixels = nullptr;                 // row by row (null before the first renderEyes)
		int width = 0, height = 0, pitch = 0;    // its size in pixels, and bytes a row
		double tangentLeft = 0.0, tangentRight = 0.0, tangentUp = 0.0, tangentDown = 0.0; // the field of view it shows
		double aimX = 0.0, aimY = 0.0;           // the aim point on it, pixels
		bool aimShown = false;                   // ...if that's in front of the eye
		const float *depth = nullptr;            // its depth buffer: each pixel's distance along the view axis (voxels across, true proportions; the sky +infinity), width floats a row
		Uint8 *cardPixels = nullptr;             // kept on the graphics card (see EyesOnCard): the picture what is drawn over the eye last goes into (the crosshair), same size and pitch; null: into pixels
		float *cardTest = nullptr;               // ...and where such a pixel says it is over everything (0 written with it; width floats a row); null: no need
	};
	/// VR's eyes on the graphics card (setting "Renderer": GPU), for a headset whose display shares the card's textures:
	/// No: each eye's picture and depth come back from the card, as ever (eyePicture has them). Yes: they stay on the
	/// card (eyePicture's pixels and depth are null; presentEyesOnCard finishes them there). Check: both, each eye's
	/// textures read back and compared with its picture and depth (the log has the counts).
	enum class EyesOnCard { No, Yes, Check };
	/// The eyes' pictures as the card keeps them: OpenGL textures in the renderer's share group (the colour RGBA8, the
	/// depth R32F as the headset takes it, both with the bottom row first), and the fence to wait on before reading them.
	struct CardEyes
	{
		unsigned colorTextures[2] = {}, depthTextures[2] = {};
		void *fence = nullptr;
	};
	/// Draws the view for two eyes (VR mode): the frame's shared work once, with the view's own camera (the head's
	/// middle: the tile snapshot, the colours, the particles moved on, the shots followed), then each eye's own picture
	/// (rays, units, smoke, glow, the wash), both of the same moment, with the same sparks and static. Each picture is
	/// width x height pixels; the aim point (in voxels, or null) is where the crosshair is drawn into each. Last in each,
	/// the weapon in hand (see setHeldModel) with the hand's space where the frame given puts it (null: none drawn).
	/// How renderEyes is to keep the eyes on the card: in which of the card's three slots (see FirstPersonGpu::EyeFrame),
	/// the depth as a headset takes it (voxels to metres, its near and far planes), and what the caller draws over each
	/// eye last (its crosshair: see EyePicture::cardPixels), called for an eye once the view has drawn it and before
	/// the card finishes it (the card keeps one eye's world at a time).
	struct CardRequest
	{
		EyesOnCard mode = EyesOnCard::No;
		int slot = 0;
		float depthToMetres = 0.0f, nearMetres = 0.0f, farMetres = 0.0f;
		std::function<void(int eye)> drawnLast;
	};
	/// card: see CardRequest (null: the pictures come back; and so does one the card can't keep: see cardEyes).
	void renderEyes(const EyeCamera eyes[2], int width, int height, const double aimPoint[3], const HeldFrame *hand, const CardRequest *card = nullptr);
	/// The eyes as the last renderEyes left them on the card; false if it left none there (not asked, or the card
	/// couldn't: then an eye whose eyePicture has no pixels has no picture this frame).
	bool cardEyes(CardEyes &eyes) const;
	/// An eye's picture from the last renderEyes: 0 the left eye, 1 the right.
	EyePicture eyePicture(int eye);
	/// VR: the camera looks along a head's own axes (unit vectors in true proportions, x east, y south, z up) instead of
	/// by its yaw and pitch, with no limit (straight up too) and no recoil kick; the yaw, pitch and tilt the rest of the
	/// view reads (the units' pictures, the sounds) follow them. Null: back to the yaw and pitch.
	void setHeadAxes(const double forward[3], const double right[3], const double up[3]);
	/// VR: a head's tilt (radians), a tilt under VrLevelRollDegrees made level (right and up replaced; 0 returned).
	static double levelSmallTilt(const double forward[3], double right[3], double up[3]);
	/// VR mode's comfort (the study: whatever else moves the eye goes): nothing shakes the camera.
	void setComfort(bool on) { _comfort = on; }
	/// VR: the weapon (or item) in hand to draw in each eye (see renderEyes), in the hand's space; no faces: none drawn.
	void setHeldModel(HeldModel model) { _heldModel = std::move(model); }
	/// VR: the weapon's laser for the next renderEyes, from its muzzle to where it points (voxels), dimmed where the
	/// soldier can't fire; none unless set again before each.
	void setLaser(const double from[3], const double to[3], bool dimmed);

	// =====================================================================================
	// What to show
	// =====================================================================================

	/// How the soldier looked through knows an enemy it marks (setting "Enemy markers"; a player, GitHub issue #117):
	/// as the game's buttons for it say, red: he sees it; green: only the squad does; yellow: only the squad does, and his
	/// line to it is clear (smoke, the dark, camouflage or the distance hide it from him). And one of our own the map
	/// flags (setting "Wounded markers", #117 again): its blue button, wounded; its purple one, about to pass out.
	enum MarkerKind { MarkerSeen, MarkerSquadSeen, MarkerLineOfFire, MarkerWounded, MarkerPassingOut };
	/// A unit to mark: the unit, its button's number, and how the soldier knows it (an enemy) or what's the matter with
	/// it (one of our own); and for a body carried (it has no place of its own), the unit carrying it, marked instead.
	struct EnemyMarker { const BattleUnit *unit; int number; MarkerKind kind; const BattleUnit *carrier = nullptr; };
	/// Marks units (the visible enemies, our own wounded) with their numbers, over everything.
	void setMarkers(const std::vector<EnemyMarker> &markers) { _markers = markers; }
	/// A spray burst being marked (the game's "spray" auto shot): its points so far and the next one under the crosshair, in voxels (none: not marking).
	void setSprayMarks(const std::vector<Position> &points, const Position &next) { _sprayPoints = points; _sprayNext = next; }
	/// Setting "Damage numbers": the hits whose numbers rise over the units hit (the mode's, read as the view draws; null: none).
	void setDamageNumbers(const FirstPerson::DamageNumbers *numbers) { _damageNumbers = numbers; }
	/// Where the player points on the view: the crosshair, or the free cursor (pixels on the view),
	/// and how many pixels of text (a unit's name) are under it.
	void setPointer(int x, int y, int textBelow) { _pointerX = x; _pointerY = y; _pointerTextBelow = textBelow; }
	/// The point the game's line through the pointer meets, in voxels (a pile in front of it turns faint, see drawFloorItems); or none.
	void setPointerAim(const Position &voxel, bool aimed) { _pointerAim = voxel; _pointerAimed = aimed; }
	/// The unit the player points at (its hitbox or picture, see FirstPersonMode::updatePointedUnit), or null: setting "Hitboxes" Aimed at outlines only its.
	void setAimedUnit(const BattleUnit *unit) { _aimedUnit = unit; }
	/// The unit whose picture is where the player points (or within a few pixels), as last drawn; or null.
	BattleUnit *getUnitAtPointer() const { return _unitAtPointer; }
	/// The unconscious unit whose body's picture is where the player points (nearer it than any standing unit's), as last drawn; or null.
	BattleUnit *getBodyAtPointer() const { return _bodyAtPointer; }
	/// Where a line first meets window glass as the view draws it, if nothing else comes first (the aim stops on glass).
	bool glassAlong(const float from[3], const float direction[3], float maxDistance, float point[3], int &tile, int &part) const;
	/// Leaves out one tile's floor (the lift platform being ridden through), or none (index -1).
	void setHiddenFloor(int tileIndex) { _hiddenFloor = tileIndex; }
	/// Leaves out these parts (tile index, part), the ones the eye is inside with Doom IDCLIP, or none.
	void setLeftOutParts(const std::vector<std::pair<int, int>> &parts) { _leftOutParts = parts; std::sort(_leftOutParts.begin(), _leftOutParts.end()); }
	/// Shows these parts (tile index, part) as ghosts, seen through: the skin of the solid block the eye is inside with
	/// Doom IDCLIP, where it meets the open air; or none.
	void setGhostedParts(const std::vector<std::pair<int, int>> &parts) { _ghostedParts = parts; std::sort(_ghostedParts.begin(), _ghostedParts.end()); }
	/// Turns the flashlight on or off: the shoulder one, or the dynamic one (a tight spot on the crosshair).
	void setFlashlight(bool on, bool dynamic = false) { _flashlight = on; _dynamicFlashlight = dynamic; }
	/// The flashlight held elsewhere than at the camera (setting "3DIso flashlight", voxels): a beam from `from` to `to` (Soldier:
	/// from their eye to the cursor), a light standing over `to` with no `from` (Cursor), or (both null) at the camera, along its view.
	void aimFlashlight(const float *from, const float *to)
	{
		_flashlightAimed = to != nullptr;
		_flashlightStanding = to && !from;
		for (int axis = 0; axis < 3 && to; ++axis) { _flashlightFrom[axis] = from ? from[axis] : to[axis]; _flashlightTo[axis] = to[axis]; }
	}
	/// Night vision like the isometric map's: brighter, in one colour (group + 1, 0 off).
	void setNightVision(int color) { _nightVision = color; }
	/// The sight of the soldier the view looks through, for the smoke: their range, and how much of the smoke (and smoke over fire) they see through.
	void setSmokeSight(float sightVoxels, int throughSmoke, int throughFire);
	/// The most opaque see-through smoke may get where it hangs (a maximum), by the settings "Smoke opacity" and "Night smoke opacity" and the game's shade there.
	float smokeOpacityAt(int shade) const;
	/// The most see-through smoke may veil a pixel where it hangs, for these eyes, in whole see-through steps (0: none drawn).
	float smokeCapAt(int shade) const;
	/// Where the weapon in hand's muzzle is on the view (pixels): our own shots flash and start their trails there.
	void setMuzzlePoint(double x, double y, bool valid) { _muzzleScreen[0] = x; _muzzleScreen[1] = y; _muzzleValid = valid; }
	/// The path a throw or shot aimed now would take, in voxels from the soldier to its end (see
	/// drawTrajectory); empty for none. Set again only when it changes.
	/// How a trajectory is drawn: a throw's or an arcing shot's curve, one forced (as with Ctrl held), a straight shot's line.
	enum TrajectoryLook { TRAJECTORY_ARC, TRAJECTORY_FORCED, TRAJECTORY_STRAIGHT, TRAJECTORY_FORCED_LINE, TRAJECTORY_REFUSED_LINE,
		TRAJECTORY_AWAY_LINE }; // (AWAY_LINE: a straight shot that will fly, but not to the point under the crosshair: dimmed, and marked at the crosshair)
	enum class TrajectoryPass { Scene, Sight, NightVision };
	void setTrajectory(const std::vector<Position> &path, TrajectoryLook look = TRAJECTORY_ARC, bool left = false)
	{
		_trajectory = path;
		_trajectoryLook = look;
		_trajectoryLeft = left;
	}
	/// 3DIso: the cursor's pixel in its picture (see FirstPersonMode::updateIsoSelector), and the ray a shot's exact aim takes through
	/// it (setting "3DIso aim"; GitHub issues #306, #308): from where it comes into the map under the levels cut away.
	void noteIsoCursorPixel(double x, double y) { _isoCursorPixel[0] = x; _isoCursorPixel[1] = y; }
	bool isoAimRay(double origin[3], double direction[3]) const;
	/// Setting "Blast radius": the ring round the tile where the explosive a throw or shot aimed now would set off goes off
	/// (see FirstPersonMode::blastRingOf), as far as its blast reaches in the open (voxels from the tile's middle), in its
	/// damage's colour (damage: the ItemDamageType it goes by); drawn with the aimed path (see drawBlastRing).
	void setBlastRing(const Position &tile, float radius, int damage) { _blastRing.on = true; _blastRing.tile = tile; _blastRing.radius = radius; _blastRing.damage = damage; }
	/// ... none.
	void clearBlastRing() { _blastRing.on = false; }
	/// Dual wield: the other gun's path, drawn from its muzzle (see drawTrajectory); empty for none.
	void setOtherTrajectory(const std::vector<Position> &path, TrajectoryLook look = TRAJECTORY_ARC) { _otherTrajectory = path; _otherTrajectoryLook = look; }
	/// Doom free grenades (see FirstPersonMode::stepFreeGrenade): a grenade flying by the 3D view's own throw, where it is and how
	/// fast it flies (voxels; voxels a second, up in true proportions), at this moment; null to stop drawing it.
	void setFreeGrenade(BattleItem *item, const float position[3], const float velocity[3])
	{
		if (item && item != _freeGrenade) _freeGrenadeStart = SDL_GetTicks();
		_freeGrenade = item;
		for (int axis = 0; axis < 3 && item; ++axis) { _freeGrenadePos[axis] = position[axis]; _freeGrenadeVelocity[axis] = velocity[axis]; }
		_freeGrenadeTick = SDL_GetTicks();
	}
	/// Dual wield: where the other gun's muzzle is on the view.
	void setOffMuzzlePoint(double x, double y, bool valid, const BattleItem *weapon = nullptr) { _offHandMuzzleScreen[0] = x; _offHandMuzzleScreen[1] = y; _offHandMuzzleValid = valid; _offHandWeapon = valid ? weapon : nullptr; }
	/// Throws a tactical flare from the soldier's shoulder towards a point (a short toss under the sea).
	void throwFlare(const float target[3]);
	/// The same from a point (voxels): 3DIso's, from the soldier's shoulder towards the tile pointed at on the map.
	void throwFlareFrom(const float from[3], const float target[3]);
	/// Takes another view's flares as they are (3DIso and the 3D view hand them over at the flight between them).
	/// The coloured lights now (see gatherColouredLights in FirstPersonViewGpu.cpp): `most` at most, the fires nearest `from`.
	void gatherColouredLights(float lights[][8], int &count, int most, const double from[3]) const;
	void takeFlares(const FirstPersonView &other) { _flares = other._flares; _decals = other._decals; _scorches = other._scorches; } // (and the marks left: 3DIso's flight)

	// =====================================================================================
	// Effects on the screen
	// =====================================================================================

	/// The soldier was hurt: an arc on the screen's edge towards where it came from (a world
	/// point, or none), and with a heavy or close hit blood splattered over the view.
	void showHurt(const double *from, float amount, bool splatter);
	/// Reddens the screen edges (0 none .. 1 strong), for a soldier badly hurt.
	void setVignette(float amount) { _vignette = amount; }
	/// A purple haze at the screen edges (0 none .. 1 strong), looking through a unit under our mind control.
	void setControlHaze(float amount) { _controlHaze = amount; }
	/// Shows which way the units in sight face (the key for it held): a ring and an arrow round each.
	void setShowFacing(bool show) { _showFacing = show; }
	/// Shakes the camera (explosions, hits); stronger shakes win.
	void addShake(float amount) { _shake = std::max(_shake, amount); }
	/// Wipes the hurt off the view at once: the blood on it, the arc towards where a hit came
	/// from, and the shake (the view handed on to another soldier, see FirstPersonMode::quickHandOver).
	void clearHurt() { _bloodSplats.clear(); _lensDrops.clear(); _bloodAmount = 0.0f; _hurtStart = 0; _hurtDirectionKnown = false; _shake = 0.0f; }
	/// Washes the view with a colour (0 none .. 1 full): 0 red (hurt, killed), 1 dark blue (unconscious),
	/// 2 orange (mind control), 3 white (a breakdown), 4 sickly green (turning into a zombie); `red`
	/// is the share of the washed pixels washed red instead.
	void setTint(float amount, int color = 0, float red = 0.0f) { _tintAmount = amount; _tintKind = color; _tintRedShare = red; }
	/// The soldier is on fire: flames lick up from the bottom of the view (0 none .. 1 fierce).
	void setBurning(float amount) { _burningAmount = amount; }
	/// A burst of flames (catching fire), 0..1.
	void flareUp(float amount) { _flameBurst = std::max(_flameBurst, amount); }
	/// TV static over the view (a helmet camera losing its signal), 0 none .. 1 all.
	void setStatic(float amount) { _staticAmount = amount; }
	/// A helmet camera blown apart with its soldier (setting "Obliteration"; a player, GitHub issue #294, "the camera HAS BEEN
	/// TURNED INTO ... DUST and thus has no static, its just immediately gone"): FeedLive drawn as ever; FeedFrozen its last
	/// picture held, nothing more drawn; FeedBlack no picture at all, black (see FirstPersonMode::deathCam).
	enum FeedCut { FeedLive, FeedFrozen, FeedBlack };
	void setFeedCut(FeedCut cut) { if (cut != _feedCut) { _feedCut = cut; invalidate(); } }
	FeedCut feedCut() const { return _feedCut; }
	/// Whether a unit was blown apart (setting "Obliteration"; see obliterateUnit).
	bool wasObliterated(const BattleUnit *unit) const { return isObliterated(unit); }
	/// A helmet camera's feed: a spell of TV static now and then (see updateStaticSpell), not a steady amount.
	void setStaticSpells(bool on) { _staticSpells = on; }
	/// A digital camera feed's bad signal (the helmet cameras): brief blocky patches, green
	/// squares and frozen pictures (see updateSignalGlitches); 0 none, 1 now and then, 2 a lot
	/// (the hardest missions, on the aliens' own ground). The setting "Camera artifacts" makes
	/// it and the static spells lighter and shorter (Light) or leaves them out (None).
	void setSignalGlitches(int level) { _signalGlitches = level; }
	/// The log notes how fast this view draws, once a minute while it shows (see noteFrameRate), under this name (the
	/// main 3D view's and 3DIso's: not the helmet cameras'); null, never.
	void setFrameRateLog(const char *name) { _frameRateName = name; }
	/// Settings can differ from what Auto, a constrained map or CPU fallback actually drew.
	bool renderedOnGpu() const { return _gpuCastRays; }
	bool directFrame() const { return _cardOnCard && _cardGeneration == firstPersonGpuGeneration(); }
	int renderedScale() const { return _gpuCastRays ? _lastGpuScale : 100 / cpuPixelSize(); }
	/// Where a shotgun's pellet struck: sparks, chunks and a bullet hole, as for a round (see FirstPerson::pelletLanded).
	void markPelletImpact(const Position &at, const Position &from, const BattleItem *weapon, const BattleItem *ammo);

	// =====================================================================================
	// What the first-person mode asks the view
	// =====================================================================================

	/// Is the door in this wall still moving: a door swinging open, or a UFO door sliding?
	bool isDoorMoving(const Position &pos, int part);
	/// The stereo angle of a sound from a tile, for this camera as the listener (0 ahead, 90 right).
	int soundAngle(const Position &tile) const;
	/// What the soldier hears round them for the ambient sounds: the weather, how open the sky
	/// is round the eye, the fires near it (see FirstPersonAmbience).
	void ambientScene(AmbientScene &scene) const;
	/// The game's shade (0 bright .. 15 dark) where the camera is.
	int getEyeShade() const;
	/// The same, not rounded to a whole shade.
	float getEyeLight() const;
	/// How far the view is kicked up by recoil right now, in degrees.
	float getRecoilKick() const { return _recoilKick; }
	/// When an enemy in sight was last hit, and whether that hit killed it (for the hitmarker).
	Uint32 getHitMarkTick() const { return _hitMarkTick; }
	bool getHitMarkKill() const { return _hitMarkKill; }
	/// An enemy in sight struck to no harm just now (see FirstPersonMode::unitStruck), and when that was last.
	void markNoHarm() { _noHarmTick = SDL_GetTicks(); }
	Uint32 getNoHarmTick() const { return _noHarmTick; }
	/// When an enemy shot last whizzed past close by (0 never), and from which side.
	const Position &nearMissBearing() const { return _nearMissBearing; }
	Uint32 getNearMissTick() const { return _nearMissTick; }
	void getNearMissDirection(double out[2]) const { out[0] = _nearMissDirection[0]; out[1] = _nearMissDirection[1]; }
	/// A round (or a thrown item) at a voxel on its way: glass filled into a window's opening there
	/// breaks (see breakGlassAt); with `effects`, its shards fly and it's heard. True if it broke.
	bool breakGlassAt(const Position &voxel, const float way[3], bool effects);
	/// A blast reached these tiles (with the damage it does each): the glass in their windows' openings breaks (see blastGlass).
	void blastGlass(const Position &center, const std::map<Tile*, int> &tiles, bool effects);
	/// Setting "Obliteration": a unit beyond the game's overkill (it leaves no corpse) bursts into the pieces of its body,
	/// thrown `away`, charred by `burn` (the map's, 0..16), glowing (`hot`) from fire and beams (see obliterateUnit); with
	/// `effects` (the 3D view shows) the pieces fly. It isn't drawn again either way.
	bool obliterateUnit(BattleUnit *unit, const float away[3], int burn, bool hot, bool blast, bool effects, bool lookedThrough = false);
	/// A hit that hurt a unit, health or stun, this frame (see watchUnits: its flinch), and whether it wounds (its blood or sparks;
	/// setting "Blood on the lens": a shot's pellets that wound it, counted).
	void noteHit(const BattleUnit *unit, bool wounds) { int &count = _pelletHits[unit]; if (wounds) ++count; }
	/// Setting "Blood trails": a hit's blood drops thrown off a unit, landing there (x, y in voxels; see FirstPerson::bleedHit).
	void throwBlood(const BattleUnit *unit, const float landings[][2], int count); // (true: the pieces fly, the squad sees it; lookedThrough: the one looked through bursts too)
	/// Setting "Obliteration": a body lying on the floor (a corpse, or one out cold) bursts the same way (see obliterateBody).
	void obliterateBody(const BattleItem *item, const float away[3], int burn, bool hot, bool blast, bool effects);
	/// Armour chipped by a hit: a chip or two of the unit flies from where it was struck (see armourChips).
	void armourChips(const BattleUnit *unit, int damage, const Position &relative, bool direct);
	/// Setting "Obliteration": the hits a soft burst shows (see softBurst): an armour-piercing round's, another round's, a blast's, a blow's.
	enum SoftHit { SoftPierce, SoftShot, SoftBlast, SoftCut };
	/// ...a hit with too little damage to burst a unit took it past its overkill: its blood and a few pieces of it fly as the hit
	/// tore through it, the way it went (`through`; a blow's `line`, its swing), as it goes down (see softBurst).
	void softBurst(const BattleUnit *unit, const Position &relative, const float through[3], const float line[3], SoftHit kind, int burn, bool smoke, bool effects);
	/// Setting "Obliteration": a unit blown apart isn't drawn again, nor its body lying on the floor.
	void hideObliterated(const BattleUnit *unit) { _obliterated.insert(unit); }
	/// Returns true if a visible dissolution replaces an overkill animation.
	bool fatalShotEffect(const BattleUnit *unit, CorpseEffect effect, bool effects);
	/// Setting "Gore": was the body marked for charring (SavedBattleGame::getCharred)?
	bool charredBody(const BattleUnit *unit) const;
	/// ...of the picture composed in the sprite buffer, a share of the pixels (by the dither, steady from frame to frame) charred.
	void tintCharred(float share);
	/// ...a unit fire killed going down: it chars over CharFallMs from when it was first seen dead, and puffs out a cloud of
	/// smoke-coloured haze the first time (see charPuff). The share charred, 0 to 1.
	float charring(const BattleUnit *unit, Uint32 now);
	/// ...the cloud of haze, as a cloud of blood rises under water, in the colour of smoke, from its middle.
	void charPuff(const BattleUnit *unit);
	/// ...3DIso without its 3D effects (no pieces fly there): the game's own death plays on, the unit fading out as it goes
	/// down, toward its burst's colour (see fadeObliterated); then it isn't drawn either.
	void fadeObliterated(const BattleUnit *unit, int burn, bool hot);
	/// ...how long its fade has still to go (ms; 0: over), or -1 if it never faded (its death cry is cut short with it).
	int obliterationFadeLeft(const BattleUnit *unit) const;
	/// Setting "Obliteration": a sprite of a blast the game put on the map is shown moved by `by` (voxels): a burst unit's own
	/// blast, round where it burst (see FirstPersonMode::blastPlaced, shownAt).
	void shiftExplosion(const Explosion *explosion, const Position &by);
	/// A new or resized view inherits which units have already burst in this battle.
	void copyObliterationFrom(const FirstPersonView &other) { _obliterated = other._obliterated; _obliterationFades = other._obliterationFades; }
	/// When window glass last broke in sight (0 never), for its sound: where (voxels), and how loud (0..1, returned).
	Uint32 getGlassBreakTick() const { return _glassBreakTick; }
	float getGlassBreak(float at[3]) const { std::copy(_glassBreakAt, _glassBreakAt + 3, at); return _glassBreakLoudness; }
	/// Where the last enemy shot came from and when it ended (0 none yet).
	Uint32 getEnemyShotEnd(double from[3]) const { std::copy(_enemyShotFrom, _enemyShotFrom + 3, from); return _enemyShotEnd; }
	/// When our own last shot left the muzzle (for the weapon in hand's flash).
	Uint32 getOwnShotTick() const { return _ownShotTick; }
	/// The ammo our own last shot fired (null if unknown).
	const RuleItem *getOwnShotAmmo() const { return _ownShotAmmo; }
	/// Dual wield: when the other gun's last round left its muzzle.
	Uint32 getPartnerShotTick() const { return _partnerShotTick; }
	/// Dual wield: the ammo the other gun's last round fired (null if unknown).
	const RuleItem *getPartnerShotAmmo() const { return _partnerShotAmmo; }
	/// Akimbo in turn: the next shot of our own leaves from the other gun (true), or no longer (false: the game refused it).
	void setNextShotFromOffHand(bool fromOffHand) { _nextShotOffHand = fromOffHand; }
	/// How big a shot and its muzzle flash are drawn: 1 for a rifle's, less for a pistol's, more for heavy weapons'.
	static float shotCalibre(const RuleItem *weapon, const RuleItem *ammo);
	/// Is a weapon launched by hand (a bow, a blowpipe, javelins): aimed with no firing skill at all?
	static bool handLaunched(const RuleItem *weapon);
	/// Does a shot fly as an object (an arrow, a dart, a bolt), no powder in it: no muzzle flash, a white streak?
	bool flyingShot(const RuleItem *ammo, const RuleItem *weapon);
	/// Underwater bubbles replacing this weapon's muzzle fire (0: its usual effect).
	int muzzleBubbleCount(const RuleItem *weapon) const;
	/// Whether a thrown item burns on its way (a grenade of fire: a Molotov cocktail).
	static bool burnsInFlight(const BattleItem *item);

	/// Renders the view.
	void draw() override;

private:
	static inline std::function<void()> _primeProgress; // (see setPrimeProgress)
	// (startCardFrame: the frame being started; its preparation done; its rays sent and not read back yet; what was timed of
	// the sending, for the setting "Render scale" on Auto and the card's timing in the log)
	bool _cardStart = false, _frameBegun = false, _cardStarted = false, _cardIsoFull = false;
	double _cardSendMs = 0.0, _cardUpload = 0.0, _cardDraw = 0.0;
	std::array<uintptr_t, 7> _cardBuffers = {}; // (where its pictures are read back into, as they were when it was started: the picture, depth, glow, the map's keys, full colour; the view's size)
	std::array<uintptr_t, 7> cardBuffers() const; // (... and as they are now)
	// =====================================================================================
	// The battle, the camera and the frame (FirstPersonView.cpp)
	// =====================================================================================

#ifdef __ANDROID__
	// The Android build's frame probe (the headset's test reports read it; see reportFrameTime).
	Uint32 _probeSince = 0;                             // when the probe's present stretch began (SDL ticks)
	int _probeFrames = 0;                               // frames drawn in it
	double _probeTotalMs = 0.0, _probeWorstMs = 0.0;    // their time together, and the slowest one's
	/// Adds a frame's time to the probe, and every few seconds reports the stretch to the log.
	void reportFrameTime(Uint64 drawStart);
#endif

	Game *_game;                                        // the game: mod rules, options, palette
	SavedBattleGame *_save = nullptr;                   // the battle drawn
	Map *_map = nullptr;                                // the isometric map: projectiles and explosions come from it
	const BattleUnit *_cameraUnit = nullptr;            // the unit looked through (not drawn)
	double _eye[3] = {};                                // the eye, in voxels
	double _steadyEye[3] = {};                          // the eye as placed for this frame, before the shake jitters it
	double _yaw = 0.0, _pitch = 0.0;                    // radians; yaw 0 = +x (east), pi/2 = +y (south)
	double _forward[3] = {}, _right[3] = {}, _up[3] = {}; // camera axes, in true proportions (see ZScale)
	double _roll = 0.0;                                 // radians the view is tilted by (a lean), positive to the left
	double _levelRight[3] = {}, _levelUp[3] = {};       // right and up without the tilt: what sprites stand square to
	double _forwardInVoxels[3] = { 1.0, 0.0, 0.0 };     // the view direction in the voxel grid
	double _halfFovTangent;                             // tan(horizontal fov / 2)
	double _zoom = 1.0;                                 // how many times the zoom narrows that (see setFieldOfView)
	float _maxDistance = 60.0f * Position::TileXY;      // in voxels
	bool _iso = false;                                  // 3DIso: drawn as the isometric map draws (see setIsoCamera)
	int _isoViewLevel = 0;                              // ...its view level: nothing above it is drawn
	float _isoTop = 0.0f;                               // ...the height (voxels) rays start under: the top of that level
	float _isoCutSoftness = 0.0f;                       // ...how soft the cut's edge is while it slides (see setIsoCut)
	int _isoExtras = 0;                                 // ...its extras (see IsoExtra)
	int _isoLowLevel = 0;                               // ...the lowest level drawn (the map's "single layer": the view level)
	bool _flight = false;                               // in the flight between 3DIso and 3D (see setFlightCamera)
	bool _isoTurned = false;                            // 3DIso turned from the map's side (extra "turn": drawn as the flight is, in 3D)
	double _isoTurn = 0.0;                              // ...by how much (degrees), see setIsoTurn
	double _isoTilt = 0.0;                              // ...tilted (degrees), see setIsoTilt
	double _isoBack = IsoFarBack;                       // ...its eye's distance back (see isoBack)
	bool _isoVoxelArt = false;                          // ...in our 3D art, on some pixels at least (see setIsoVoxelArt)
	float _isoVoxelShare = 0.0f;                       // ...on what share of them (see setIsoVoxelShare)
	double _isoCursorPixel[2] = { -1.0, -1.0 };         // 3DIso: the cursor's pixel in the picture (see noteIsoCursorPixel)
	double _isoShift[3] = {};                           // ...scrolled smoothly (see setIsoShift)
	int _isoOverlayMoved[2] = { 0, 0 };                 // ...the map's overlay drawn so many map pixels on (see setIsoOverlayMoved)
	int _isoDitherShift[2] = { 0, 0 };                  // ...the dither pattern's start, carried along as it scrolls (see setIsoCamera, DitherShift): in its rays
	int _isoViewDitherShift[2] = { 0, 0 };              // ...and in the view's pixels (the same but with the card's "Render scale")
	int _isoCursor[3] = { -1, -1, -1 };                 // ...the map's cursor's tile, drawn as a box in 3D (-1: none)
	float _flightShown3D = 1.0f;                        // ...the share of pixels showing the 3D picture
	float _flightUnknownDark = 0.0f;                    // ...the share of unexplored tiles black (see setFlightUnknownDark)
	float _flightDistanceShare = 1.0f;                  // ...the share of the distance's darkening and haze (see setFlightDistanceShare)
	float _flightCeiling = 0.0f;                        // ...the share of pixels drawn without the cut (see setFlightCeiling)
	float _flightCardLean = 1.0f;                       // ...the share of the 3D view's lean on the units' pictures (see setFlightCardLean)
	std::vector<Uint8> _keptPicture;                    // ...the picture dissolved from or into (see keepPicture)
	std::vector<Uint32> _keptFullPicture;               // ...its finished colours, including a GPU world absent from the palette surface
	void finishFlightDissolve();                       // applies the saved colours after the live GPU/CPU frame is composed
	Surface *_isoOverlay = nullptr;                     // ...the map's overlays (see setIsoOverlay)
	std::vector<Uint32> _isoKeys;                       // ...when the map would have drawn each pixel (see Map::overlayKeys)
	Uint32 _isoTilesPerLevel = 1;                       // ...the map's tiles a level, to read a key's level (see isoAboveLevel)
	float _isoLights[16][8] = {};                       // ...its coloured lights this frame (extra "coloured light", see gatherColouredLights)
	int _isoLightCount = 0;
	std::vector<Uint8> _isoNearest;                     // ...the palette's colour nearest each colour (32 steps a channel), for the coloured light in the palette
	Uint32 _isoNearestOf = 0;                           // ...the palette it was made for (a sum of its colours)
	std::vector<Uint32> _isoFull;                       // ...its picture in full colour, as drawn (see isoFullColours)
	std::vector<Uint32> _isoFullShown;                  // ...and as drawn last, finished, for the screen (the next frame's on its way on the card meanwhile)
	void fillIsoBackground(Uint8 background);
	void finishIsoTurnedColours(); // (the turned view's full colours when the frame is composed on the CPU instead of the card)
	std::vector<Uint8> _isoPainted;                     // ...the colour the painter gave each pixel (one drawn over shows in the palette)
	int _isoMapSize[2] = { 0, 0 };                      // ...the map's canvas size (0: the view's own), see setIsoScale
	double _isoZoomTotal = 1.0;                         // ...view pixels to a map pixel
	std::unordered_map<const Uint8*, const Surface*> _isoSmoothArt; // ...this frame's terrain frames made smooth (see prepareIsoSmoothArt), by their pixels
	int _isoSmoothFactor = 0;                           // ...how much bigger they are (0: none, the art as it is)
	float _isoSmoothShare = 0.0f;                       // ...the share of pixels showing them (dissolving in and out, see prepareIsoSmoothArt)
	Uint32 _isoSmoothTick = 0;                          // ...when that share last moved
	Uint32 _isoSmoothWaitSince = 0;                     // ...since when they're wanted (0: not)
	Uint64 _isoSmoothShareKey = 0;                      // ...what the share is of: the factor, "Smooth sprites" and the palette
	bool _isoMapSpritesNow = false;                     // the map's items, smoke and fire drawn here this frame (see setIsoMapSpritesNow)
	static constexpr float IsoSmoothFade = 150.0f;      // ...how long they take to dissolve in or out (ms)
	static constexpr Uint32 IsoSmoothWaitMost = 600;    // ...how long the rest wait for a frame not made yet (ms)
	/// 3DIso turned: the cursor's box and the extras' marks (see drawIsoTurnedMarks in FirstPersonView.cpp).
	void drawIsoTurnedMarks();
	/// 3DIso: the map's own marks drawn by us (extra "layer"; always turned): the path, the cursor, the selected soldier's arrow.
	void drawIsoLayer();
	/// 3DIso's layer drawn in two goes on the card (see drawPass): 1 its lines alone, recorded with the units and effects and
	/// drawn by the card against its own depth; 2 then its flat parts alone (numbers, frames, the soldier's arrow) over the
	/// empty picture. 0: all of it at once. Its lines drawn on the processor after the card's passes fetched the card's whole
	/// depth every frame (8 ms at 1280x800 on a slow processor: a player, GitHub issue #309).
	int _isoLayerPart = 0;
	bool _isoLayerLinesRecorded = false;
	/// 3DIso: the smooth versions of the terrain frames in sight, when a map pixel is big enough on the view for them (see upscaled).
	void prepareIsoSmoothArt();
	/// 3DIso on the card: the map's order of each pixel from what its ray met (see FirstPersonViewGpu.cpp).
	void isoKeysFromCard(bool fullColor);
	/// 3DIso: the coloured lights' share at a point for a colour (unshaded); false: none near.
	bool isoLightAdded(Uint8 raw, const float point[3], float added[3]) const;
	/// 3DIso: a pixel's colour with the coloured lights at its point added (none near: as it is); x, y for the dither.
	Uint8 isoColouredLight(Uint8 shaded, Uint8 raw, const float point[3], int x, int y) const;
	/// 3DIso, extra "true colour": a pixel of the art in full colour: its colour shaded by a fractional shade (between its
	/// two nearest shades, as the 3D view's smooth light in full colour), a flare's red, the coloured lights. ownArt: a voxel of
	/// our 3D art, shaded as the 3D view shades it (see shadedRgb); else the map's art, shaded as the map shades it.
	Uint32 isoFullColour(Uint8 raw, float shade, float flare, const float point[3], bool coloured, bool ownArt) const;
	double _isoCentre[3] = { 0.0, 0.0, 0.0 };           // ...the point the view's middle shows (voxels), for the card's parallel rays
	std::vector<Uint32> _isoCardResults;               // ...what each of the card's rays met (FirstPersonGpu::RayResult, four numbers each)
	double _isoMiddle[2] = { 0.0, 0.0 };              // ...the point the view's middle shows on the view level (x, y), what's near counts from (debris, shards)
	std::vector<float> _isoMarkDepth;                   // ...the depth of the art's own place (a floor's not pushed back: see isoArtAlong), for the marks on it
	Uint32 isoKeyOf(int tileIndex, int part) const;
	bool isoFlatFloorUnderUnit(Uint32 sceneKey, Uint32 unitKey) const;
	/// 3DIso: the map's smoke and fire drawn here, smooth (its overlay's are magnified, blocky over the smooth art); see
	/// isoMapSpritesSmooth.
	void drawIsoMapSmoke();
	/// 3DIso at the map's own slant: one of the map's sprites as the map blits it (its corner at a map pixel), at the view's own
	/// pixels (smooth when the art is), where the map draws it last by its order; in the tile's shade (and the map's night vision)
	/// or as it is.
	void drawIsoMapSprite(const Surface *frame, int originX, int originY, Uint32 key, int shade, bool mapShaded, bool overlayCounts, Uint8 tint = 0, int maxRows = 0);
	bool isoPlaneTile(double viewX, double viewY, double height, int &x, int &y) const;
	/// 3DIso: the map's cursor, its own sprites at the map's slant (see Map::drawTerrain); turned, a box in their colours.
	void drawIsoCursor();
	void drawIsoCursorFrame(const Surface *frame, const double floorMiddle[3]);
	void drawIsoCursorSign(int cursorType, const Position &selected, int cursorSize, int level, float floor, bool unitSeen); // (cursorType: the map's CursorType)
	/// Draw the shared OXCE targeting readout when the map overlay is absent.
	void drawIsoCursorNumber(int cursorType, const Position &selected, int cursorSize, int level);
	/// 3DIso turned or tilted: a text over the cursor's box, centred, at its zoom (see drawIsoCursorNumber); TextWidest pixels at most.
	void drawIsoCursorText(const std::string &text, Uint8 colour, const Position &selected, int cursorSize, int level);
	static const int TextWidest = 96;
	std::vector<Uint32> _isoOverlayKeys;                // ...the map's order of the overlay's pixel laid on each pixel (0: none), for drawIsoMapSmoke
	Uint8 isoShaded(Uint8 color, int shade) const;
	/// 3DIso: whether the map draws what a ray met black, as the squad hasn't found it (see Map::drawTerrain, getWallShade).
	bool isoUnfound(const Hit &hit, const float rayDirection[3]) const;
	double _isoOffset[2] = {};                          // ...the map's offset (its pixels)
	/// 3DIso: a ray's hit coloured as the map draws that part there: its sprite's pixel under this pixel (else the voxel's), in the map's shade.
	Uint8 isoColor(const Hit &hit, int pixelX, int pixelY) const;
	/// 3DIso: the first tile part along a ray (tile by tile, front to back) whose sprite is drawn under this pixel, as the map would
	/// show it there: its colour in the map's shade, the ray's distance into that tile and the tile's index; false: none.
	/// 3DIso: whether a view pixel shows the smooth frames yet (dissolving in, see prepareIsoSmoothArt; the card's rule too).
	bool isoSmoothHere(int x, int y) const;
	bool isoArtAlong(const float origin[3], const float direction[3], double mapX, double mapY, Uint8 &color, float &distance, int &tileIndex, int &part, Uint8 *raw = nullptr, int *mapShade = nullptr, float *lightDistance = nullptr, float *artPoint = nullptr, bool smoothHere = true) const;
	/// 3DIso: each tile part's art this frame, for the painter (see prepareIsoTileArt): its frame now (null: none, or a door's
	/// new part while it swings), its smooth version, its y offset and the map's shade for it.
	struct IsoPartArt { const Uint8 *pixels = nullptr; const SDL_Surface *smooth = nullptr; int width = 0, height = 0, pitch = 0, yOffset = 0, shade = 0; };
	struct IsoTileArt { IsoPartArt part[4]; int top = 0, bottom = 0; bool westWall = false, any = false; }; // (top, bottom: the rows its frames cover, from its tile's place)
	std::vector<IsoTileArt> _isoArt;
	std::vector<int> _isoPreparedTiles;
	// At an integral level cut the foremost opaque sprite part depends only on the map pixel.
	// Its lighting and depth still use the precise ray for each display pixel.
	std::vector<Uint32> _isoSpriteOwners;
	int _isoOwnerX = 0, _isoOwnerY = 0, _isoOwnerWidth = 0, _isoOwnerHeight = 0;
	void prepareIsoSpriteOwners();
	void prepareIsoTileArt();
	/// 3DIso on the card (research): the original art's painter there too (see paintIso in FirstPersonGpuShaders.h). The
	/// frames the tiles show go up once into a store, a slot each (its pixels, and its smooth version at the store's
	/// factor); each frame the tiles' table points into it: per tile and part the slot | the map's shade << 16 | (its y
	/// offset + 128) << 21 | a west wall beside a north wall << 29 | an object behind the units << 30.
	struct IsoCardArt
	{
		std::unordered_map<const Uint8*, Uint32> slots; // a frame's pixels: its slot (1 on)
		std::vector<Uint8> bytes;                      // the frames' pixels, a slot's packed rows after another's
		std::vector<Uint32> info;                      // four a slot: where its pixels start, width | height << 16, 1 + where its smooth version starts (0: none), its width | height << 16
		std::vector<Uint32> tiles;                     // four a tile: this frame's table
		int smoothFactor = 0;                          // the smooth versions' factor (0: none yet)
		Uint32 smoothKey = 0;                          // ... and the palette and "Smooth sprites" they were made with
		Uint32 generation = 0;                         // a new number each time the store is begun anew, any view's (the card, one for all, sends it all again)
		bool wanted = false;                           // the card paints this frame (see prepareIsoTileArt)
	};
	IsoCardArt _isoCardArt;
	Uint32 isoCardSlot(const IsoPartArt &art);
	float _shake = 0.0f;                                // camera shake, voxels
	Uint32 _shakeLastTick = 0;                          // when the shake was last updated
	float _recoilKick = 0.0f;                           // recoil: the view kicked up after your own shot, degrees
	int _nightVision = 0;                               // night vision colour group + 1, 0 off
	float _smokeSightVoxels = 20.0f * Position::TileXY; // the soldier's sight range, voxels (see setSmokeSight)
	float _smokeSeen = 1.0f;                            // how opaque the see-through smoke is drawn for their eyes: 1 less their heat vision (see setSmokeSight)
	float _smokeBlock = 1.0f / 3.0f, _fireBlock = 1.0f / 3.0f; // sight used up per voxel walked through 1 point of smoke (over fire), voxels
	float _smokeRgb[3] = { 130.0f, 130.0f, 130.0f };    // the colour of the game's smoke (see smokeRgb)
	std::vector<float> _depthBuffer;                    // per pixel, how far away what's drawn there is (sprites and effects test against it)
	std::vector<Uint8> _glowMask;                       // ray glow strength (low two bits) and WaterSurface before effects
	std::vector<Uint8> _unitVeil;                       // per pixel, how much more see-through smoke may veil the unit seen there (in SeeThroughLevels; 255: no unit)
	std::vector<Uint8> _smokeVeil;                      // per pixel, how much see-through smoke veils what's seen there this frame (in SeeThroughLevels; up to its cap)
	std::vector<Uint8> _ownColours;                     // per pixel, 1: a unit's, a body's or an item's picture shows there (futuristic night vision leaves its colours, see washBands); 2: a mark's (a hitbox's outline: every night vision leaves its colours)
	std::vector<Uint8> _isoGogglesBefore;               // 3DIso under night vision: the picture before an effects pass, to find what it drew (see drawInIsoGoggles)

	/// Works out the camera's axes from its yaw and pitch.
	void updateBasis();
	/// This frame's camera shake, recoil kick and muzzle flash light.
	void updateCameraEffects();
	/// Builds every voxel model the battle can show, before it's needed.
	void preloadModels();
	/// A developer's check: lists every animated record of the mod's tile sets and whether its frames show in the view.
	void checkAnimatedParts(const char *path);
	/// The frame's work every picture of it shares (the camera's effects and axes, the tile snapshot, the colours, the
	/// particles moved on and the shots followed): draw's first half, renderEyes's once for both eyes.
	void beginFrame();
	/// One picture of the frame (the rays, what's in the world, the smoke, the glow, the wash, the marks over it): draw's
	/// second half, renderEyes's once for each eye; the surface left locked for the facing rings, drawn after it.
	void drawPass();
	/// The marks drawn last in a pass, over the finished picture (or over an empty one, the picture kept on the card).
	void drawLastMarks(double *passTimes);

	// ---- VR: two eyes a frame (FirstPersonViewStereo.cpp) ----

	/// An eye's own picture and per-pixel buffers, swapped in for the view's own while that eye is drawn (see
	/// swapEyeTarget): everything sized by the picture.
	struct EyeTarget
	{
		Surface::UniqueBufferPtr buffer;        // the picture's pixels
		Surface::UniqueSurfacePtr surface;      // ...as an 8-bit SDL surface, in the view's palette
		Uint16 width = 0, height = 0, pitch = 0; // its size, and bytes a row
		std::vector<float> depth;               // its _depthBuffer, _glowMask, _unitVeil, _smokeVeil and _ownColours
		std::vector<Uint8> glow, unitVeil, smokeVeil, ownColours;
		double tangents[4] = {};                // the field of view drawn: left, right, up, down
		bool onCard = false;                    // kept on the graphics card: the surface holds only the last marks, over nothing (see EyesOnCard)
		bool depthWhole = false;                // ...and the scene's depth was fetched for one of them: the weapon in hand is among the marks, the depth whole
		bool checked = false;                   // (the check) the surface and the depth are the CPU's finished ones, to compare the card's with
		float flameGlow = 0.0f;                 // ...the flames' light the card lays on (see drawBurning)
		double aim[2] = {};                     // where the aim point is on it, pixels
		bool aimShown = false;                  // ...if in front of the eye
	};
	EyeTarget _eyeTargets[2];                   // the left eye's and the right eye's
	bool _eyePass = false;                      // drawing an eye's picture now: its own camera and off-centre field of view
	bool _replayPass = false;                   // ...the second eye's: what moves on with the frame (the units' glides, the flames, the static, the hits watched) moved for the first already
	double _eyeAxisX = 0.0, _eyeAxisY = 0.0;    // an eye pass's picture: where its view axis meets it, pixels
	double _eyeFocal = 1.0;                     // ...and its pixels per unit of the image plane one unit ahead
	double _spriteEye[3] = {};                  // in an eye pass: the head's middle, which units' pictures turn to face (both eyes see the same frame of them)
	bool _headAxes = false;                     // VR: the camera looks along a head's axes (see setHeadAxes), not by its yaw and pitch
	double _headForward[3] = {}, _headRight[3] = {}, _headUp[3] = {}; // those axes
	bool _comfort = false;                      // VR mode: nothing shakes the camera (see setComfort)
	Uint32 _stereoTimingSince = 0;              // renderEyes's times, summed since then (SDL ticks), logged every VrTimingLogTime
	int _stereoFrames = 0;                      // ...how many frames
	double _stereoTotal = 0.0, _stereoShared = 0.0, _stereoWorst = 0.0; // ...their times summed, the shared part's, and the slowest, ms
	double _stereoPasses = 0.0, _stereoDepth = 0.0, _stereoLast = 0.0;  // ...and of the eyes' own: the passes, the depth fetched from the card, what is drawn last
	double _stereoFinish = 0.0, _stereoFence = 0.0;                     // ...an eye kept on the card finished there (the caller's last drawing, the marks and weapon sent), and the pair's fence
	// The eyes kept on the graphics card (see EyesOnCard and presentEyesOnCard).
	bool _eyeOnCard = false;                    // this eye pass: the card keeps the finished picture (gpuDrawEffects reads no colour back; the marks go over an empty picture)
	bool _gpuEyeKept = false;                   // ...and it did: this pass's units and effects were drawn on the card
	EyeTarget _heldTargets[2];                  // each eye's weapon in hand, laser and crosshair on a picture of their own, with the depth they wrote (infinite where none)
	std::vector<float> _heldTests[2];           // ...and the depth each of their pixels was drawn at (see FirstPersonGpu::EyeFrame::heldTest)
	int _heldBoxes[2][4] = {};                  // ...the part of those that held anything last (emptied before the next)
	bool _heldBoxFound[2] = { false, false };   // ...found since they were last drawn (else all of them is emptied)
	float *_heldTest = nullptr;                 // while the weapon is drawn on its own picture: where each pixel notes the depth it was drawn at
	EyeTarget _markTargets[2];                  // (the check) each eye's last marks drawn again over an empty picture, as the card gets them
	std::vector<float> _checkSceneDepth;        // (the check) the scene's depth before the weapon wrote into it
	/// Draws the weapon in hand and its laser on the eye's own picture of them (see _heldTargets), emptied first.
	void drawHeldOnItsOwn(int eye);
	CardEyes _cardEyes;                         // the eyes the last renderEyes finished on the card...
	bool _cardEyesKept = false;                 // ...if it did, both
	/// Finishes an eye on the card and leaves it there (see CardRequest); false if the card failed.
	bool presentEyeOnCard(int eye, const CardRequest &card);
	HeldModel _heldModel;                       // VR: the weapon in hand, in the hand's space (see setHeldModel)
	struct HeldWorldQuad { double corners[4][3]; double normal[3]; Uint8 color; };
	std::vector<HeldWorldQuad> _heldWorldQuads; // ...its faces in the world this frame: corners in voxels, normal in true proportions (see placeHeldModel)
	struct HeldWorldFlash { double middle[3]; double radius; FirstPersonHeldFlash look; };
	std::vector<HeldWorldFlash> _heldWorldFlashes; // ...its flashes: middle in voxels, radius in voxels across
	float _heldMuzzleWorld[2][3] = {};          // ...where its muzzles are (voxels): our shots leave from there (see beginShot)
	bool _heldMuzzleWorldShown[2] = { false, false }; // ...while renderEyes draws them
	const HeldFrame *_heldFrame = nullptr;      // ...where the hand's space is, while renderEyes's beginFrame runs (see placeHeldModel)
	bool _laserShown = false, _laserDimmed = false; // VR: the weapon's laser for the next renderEyes (see setLaser), and dimmed
	float _laserFrom[3] = {}, _laserTo[3] = {};  // ...from its muzzle to where it points, voxels
	/// Draws the weapon's laser in an eye's picture (see setLaser), at its depth.
	void drawLaser();
	/// Puts the weapon in hand into the world for this frame (beginFrame, in renderEyes): from the hand's space, pulled in
	/// towards the hand's origin when a surface is nearer than its far parts.
	void placeHeldModel(const HeldFrame &frame);
	/// Draws the weapon in hand in an eye's picture: its faces far to near, each at its depth behind what's nearer, then
	/// its muzzle flashes.
	void drawHeldModel();
	/// Swaps an eye's picture and buffers in for the view's own, or (called again) back.
	void swapEyeTarget(EyeTarget &target);
	/// Makes (or remakes, for a new size) an eye's picture and buffers.
	void makeEyeTarget(EyeTarget &target, int width, int height);
	/// Points the camera as an eye looks (its picture swapped in): its place, its axes, its off-centre field of view.
	void useEyeCamera(const EyeCamera &eye, EyeTarget &target);
	/// Pixels per unit of the image plane one unit in front of the eye: the view's own, or an eye pass's.
	double focalPixels() const { return _eyePass ? _eyeFocal : (getWidth() / 2.0) / _halfFovTangent; }
	/// The column where the view axis meets the picture (its middle on the desktop; an eye's is off centre).
	double axisX() const { return _eyePass ? _eyeAxisX : getWidth() / 2.0; }
	/// The row where the view axis meets the picture.
	double axisY() const { return _eyePass ? _eyeAxisY : getHeight() / 2.0; }

	// =====================================================================================
	// The map as voxels: models, doors, the tile snapshot (FirstPersonViewTerrain.cpp)
	// =====================================================================================

	/// Sprite frames of a MapData record, to tell which animation frame a tile shows.
	struct Frames
	{
		int sprite[8];
		const Uint8 *buffer[8];
		bool animated;
		const VoxelModel *steady = nullptr; // a UFO part's steady 3D-only model (the UFO lights option), null otherwise
		bool steadyAlways = false;          // ...shown whatever the option: X-COM's craft (smooth hulls, see findUfos)
	};
	/// A door that turned recently (opened or shut) and is still swinging.
	struct DoorAnimation
	{
		int tile, part, hiddenPart;   // the door's tile, the wall it left, and the part it went to
		const VoxelModel *model;      // the door as it was (in the wall it left), for its colours
		Uint32 start;
		float fromAngle, toAngle;     // the swing's angles around the hinge (radians from east towards south)
		const MapData *openDoor;      // the door's record on hiddenPart: while it's there, the swing goes on
	};
	std::unordered_map<Uint64, VoxelModel> _models;     // by MapData, sprite and cut-out
	std::unordered_map<Uint64, const VoxelModel*> _sameArtModels; // a later frame whose art is its first frame's, pixel for pixel: the first frame's model (see getModel)
	std::unordered_map<Uint64, VoxelModel> _ghostModels; // the parts' own ghosts (VoxelModel::ghost), by the part's key in _models
	std::unordered_map<Uint64, VoxelModel> _leafyModels; // the leafy models of foliage (see leafyModel), by the part's key in _models
	std::unordered_map<const VoxelModel*, VoxelModel> _openDoorModels; // what is left of a sliding door once open, as a ghost (see openDoorModel), by the model it is made of
	std::unordered_map<const VoxelModel*, VoxelModel> _openedModels; // models with the glass in their openings broken out (see openedModel), by the whole one
	std::unordered_map<const MapData*, Frames> _frames; // by MapData: its animation frames
	std::unordered_map<const MapData*, int> _turnedParts; // by MapData: the height from which its frames are turned from their art, -1 not (see turnedFrom)
	/// The height from which an animated part's frames are turned from their art (the mod's table `turned:`), or -1.
	int turnedFrom(const MapData *mapData);
	/// A developer's arena (OPENXCOM3D_ANIMATION_ARENA): every animated record laid before a fixed camera, a batch at a time (see arenaStep).
	struct Arena
	{
		struct Spot { Position at; const MapData *part; int record; };
		bool ready = false, failed = false, toLog = false;
		bool sparse = false;                         // three parts a batch, far apart (the file <path>.sparse is there)
		std::vector<std::pair<MapData*, int>> parts; // every animated record but the sliding doors, and its number in its set
		size_t next = 0;                             // the first of them not laid yet
		int batch = 0;
		Position origin;                             // the far left spot
		MapData *floor = nullptr;                    // a floor of the map's that stands still, under them all
		int floorRecord = -1, floorSet = -1;         // its number in its set, and its set's among the battle's
		std::vector<Spot> spots;                     // the batch laid now
	};
	Arena _arena;
	/// A developer's arena: its camera, and the next batch when asked for.
	void arenaStep();
	/// A developer's arena: writes where on the screen the batch just laid stands.
	void arenaLog();
	/// A developer's arena: lays a page of the parts all over the map and writes it as a save to walk through.
	void arenaSave(const char *path, int page);
	FirstPersonView *_sharedModelsOwner = nullptr;      // another view whose voxel models this one uses, or null
	const VoxelModel *_groundModel = nullptr;           // floor repeated outside the map
	const VoxelModel *_waterModel = nullptr;            // ... beyond the stretches of the edge where the water reaches it, or null
	const VoxelModel *_hullModel = nullptr;             // a ship at sea: its hull where a deck reaches the map's edge, in this wall's colours (see chooseGround)
	int _hullAcross = 0;                                // ... its face along x (a north wall, 0) or along y (a west wall, 1)
	Uint8 _hullFace[24][16] = {};                       // ... its face's colours, up from the deck and along the border (0: see-through)
	std::vector<Uint8> _waterAtEdge;                    // by the tile's x and y on the map's outer ring: water there (see chooseGround)
	Uint8 _waterColors[3] = {};                         // the sea's plain, deep and foam colours, each as a crest's (see waterColor); 0 none
	float _waveSteps[3][6] = {};                        // this frame's wave trains (WaveTrains): sine-table steps per voxel east and south, the phase; and their bends' steps per voxel east and south, and depth in steps
	// #354. A finish on the underside of the map limit, indexed by column. Zero keeps the usual sky or rock.
	std::vector<Uint8> _topLining;
	bool _groundChosen = false;                         // the outside ground has been picked
	int _surfaceLevel = 0;                              // the map's surface at its edges: rock beyond the edge below it (see chooseGround)
	bool _enclosed = false;                             // underground all the way up: rock beyond every edge, and above the map
	Uint8 _rockBase = 0;                                // the rock's colour, from the map's own rock round its edge (0: the plain rock colour)
	std::vector<TileView> _tileViews;                   // this frame's snapshot of every tile: what the rays read
	/// The tiles seen that burn or smoke (or the game says burn), in the map's order, as the last snapshot found them (see
	/// snapshotTiles): the loops over fire and smoke walk these, not every tile of the map (each a Tile far off in memory).
	std::vector<int> _fireAndSmokeTiles;
	int _hiddenFloor = -1;                              // a floor left out: the lift platform the camera rides through
	// What the last snapshot of all the tiles was taken with (a change in any takes every tile's afresh), and the tiles a door swung through then
	int _snapshotHiddenFloor = -1;
	bool _snapshotDebug = false, _snapshotUfoLights = false, _snapshotLeftOut = false;
	std::vector<int> _swungTiles;
	std::vector<std::pair<int, int>> _leftOutParts;     // parts left out (tile index, part), sorted: the ones the eye is inside with Doom IDCLIP
	std::vector<std::pair<int, int>> _ghostedParts;     // parts shown as ghosts (tile index, part), sorted: see setGhostedParts
	std::vector<const MapData*> _wallsLastFrame[2];     // west/north wall of each tile last frame
	std::vector<DoorAnimation> _doorAnimations;         // doors swinging open
	std::unordered_map<int, Uint32> _ufoDoorOpening;    // UFO door part (tile * 4 + part) -> when it started sliding
	std::vector<DoorSwing> _doorSwings;                 // this frame
	std::vector<const MapData*> _partsLastFrame[4];     // every tile part last frame, to notice destruction
	std::vector<Uint8> _burningLastFrame;               // tiles on fire last frame: burnt out, they leave a scorch
	// What the snapshot makes for the rays besides the TileViews, small and close together, and
	// what it keeps from frame to frame so that unchanged tiles cost little (see snapshotTiles).
	std::vector<Uint8> _tileFlags;                      // per tile, this frame: the TileFlag bits and the top (for the rays' walk)
	struct TileLight { Uint8 light, ufoGlow; bool discovered, roofed; };
	std::vector<TileLight> _tileLights;                 // per tile, this frame: its light, a copy of the TileViews' (see lightAt), and a roof over it (see indoorsAt)
	struct SolidMask { Uint16 rows[24][16]; };          // the storage of a solid mask (see SolidRows)
	std::map<std::array<const VoxelModel*, 4>, SolidMask> _solidMasks; // by the tile's four parts, made once each
	struct TileMemo
	{
		std::array<const VoxelModel*, 4> parts; // the parts shown last frame
		SolidRows solid;                        // and their solid mask
		std::array<const VoxelModel*, 4> paintParts; // the parts the floor was last looked at for (see paintedFloor)
		const VoxelModel *paintedFloor;              // that floor with the UFO's floor going on inside (null: as it is)
		bool restless = true;                        // its snapshot is taken every frame (animated, a UFO door, glass that can break, a door swung through it; or not taken yet): see snapshotTiles
		const VoxelModel *hullFloorOf = nullptr;     // the floor last looked at for a UFO's hull underside (see hullUndersideFloor)
		const VoxelModel *hullFloor = nullptr;       // that floor with the hull's underside (null: as it is)
	};
	std::vector<TileMemo> _tileMemos;                   // per tile: its parts last frame, and their solid mask
	/// Floors under a UFO's hull with its floor going on inside (see paintedFloor), by the four parts' models and the UFO floors on the four sides (null: none there).
	std::map<std::array<const VoxelModel*, 8>, std::unique_ptr<VoxelModel>> _paintedFloors;
	mutable bool _anyGlass = false; // a model made so far has window glass in it, or still water on it (VoxelModel::stillWater): the card's program with the reflections is wanted (setting "Reflections")
	/// The floor of a tile under a UFO's hull, with the UFO's floor going on inside (null: as it is).
	const VoxelModel *paintedFloor(int index, const std::array<const VoxelModel*, 4> &parts);
	/// UFO floors hanging over the outside with the hull's underside (see hullUndersideFloor), by the floor and the colour.
	std::map<std::pair<const VoxelModel*, Uint8>, std::unique_ptr<VoxelModel>> _hullUndersides;
	/// The floor of a UFO's tile hanging over the outside, its underside the craft's hull (null: as it is).
	const VoxelModel *hullUndersideFloor(int index, const VoxelModel *floor);
	/// The colour a UFO's floors hanging over the outside show from below, most of them (0: none; see hullUndersideFloor).
	Uint8 hullUndersideOf(int ufoNumber);
	/// Is a UFO's tile over one of its rooms (the tile under it the UFO's, on the UFO's own floor or on none; see hullUndersideFloor)?
	bool overUfoRoom(int index) const;
	/// Per tile, the colour its floor's underside takes (see findWallPaints, hullUndersideFloor): over a room the room's paint (a
	/// ceiling), a building's room hanging over the outdoors the building's outside; 0 as it is. Empty when none takes one.
	std::vector<Uint8> _undersidePaintOf;
	/// What a tile part was last frame, so its models are looked up again only when something changed (see snapshotTile).
	struct PartMemo
	{
		const MapData *mapData = nullptr;            // the part's record
		const Frames *frames = nullptr;              // its frames (found once per record)
		bool lamp = false;                           // a light source with bright voxels (judged by its first frame)
		int frame = -1;                              // the frame shown
		bool cutout = false;                         // an open UFO door, cut out
		const VoxelModel *steady = nullptr;          // the steady UFO model shown instead, if any
		const VoxelModel *model = nullptr;           // the model shown
		const VoxelModel *next = nullptr;            // and the one it dissolves into
	};
	std::vector<std::array<PartMemo, 4>> _partMemos;    // per tile and part
	/// The solid mask of a tile with these four parts (made the first time they come together).
	SolidRows solidMaskOf(const std::array<const VoxelModel*, 4> &parts);
	// animated tiles step a frame every CalmFrameTime ms on the view's own calm clock
	int _calmFrame = 0;                                 // the animation frame (0..7) animated tiles show now
	float _animationBlend = 0.0f;                       // how far they have dissolved into the next one (0..1, eased)
	// light sources and UFO devices near the camera, found while taking the snapshot
	struct LightSpot { float pos[3]; float strength; Uint8 color; };
	std::vector<LightSpot> _nearbyLights; // light sources near the camera this frame
	struct DeviceSpot { float pos[3]; float half[3]; bool power; };
	std::vector<DeviceSpot> _nearbyDevices; // UFO power sources and navigation consoles nearby
	// crafts and UFOs are symmetric: a side the iso art never shows (facing west or north) takes
	// its colours from the mirrored side it does show
	struct Mirror
	{
		int lo[3], size[3];           // the craft's voxels: first world voxel and extent per axis
		int sum[2];                   // mirror line across x and across y (twice its world coordinate)
		bool symmetric[2];            // the craft's shape mirrors across x / across y
		bool ownCraft = false;        // one of X-COM's own crafts (not a UFO): its hidden half is the shown half's mirror image (see buildCraftCopies)
		std::vector<int> start[2];    // per voxel row along x / y: where its surfaces begin in pos
		std::vector<Sint16> pos[2];   // voxels on those rows whose east / south face is open, in order
		std::vector<Sint16> outer[2]; // first voxel from west / north, -1 none. -2 - position marks a doorway opposite on a UFO, or a way in on our own unmirrored skin
		std::vector<Sint16> farEnd[2]; // (not "far": a macro in windows.h) along an axis our own craft doesn't mirror: per row its last voxel (its skin on the side the art shows), -1 none
		Uint8 hull = 0;               // our own craft's hull colour, for its faces the art never shows along an axis it doesn't mirror (0: none; see findMirrors)
	};
	std::vector<Mirror> _mirrors;      // the crafts and UFOs on the map
	std::vector<Sint16> _mirrorOfTile; // per tile: its craft in _mirrors, -1 none
	// Our own craft's hidden half (the side the iso art never shows: its west or north half) drawn in the mirror image of the
	// half the art shows (the owner: "using symmetry copy at the center"), only where the game's own craft has hull (his
	// ruling: its shapes as the game has them, coloured as the mirrored half): per tile of that half, the parts it shows
	// instead, while it and its twin still stand as the map was built.
	/// A copied tile's voxels and its neighbours against its edges (see buildCraftCopies): which voxels its parts fill together,
	/// and where the tile on each side has a voxel next to its last row, so a face there is closed ([z][y] east and west,
	/// [z][x] south and north, [y][x] above and below).
	/// And the craft's ends on the rows along its length through the tile ([z][along the mirror axis]: its first voxel from
	/// the west or north and its last, along the length in the tile's voxels; first > last: none).
	struct CraftEdges
	{
		Uint8 east[24][16], west[24][16], south[24][16], north[24][16], above[16][16], below[16][16];
		bool filled[24][16][16];
		Sint16 lengthFirst[24][16], lengthLast[24][16];
		bool decal; // the opposite hull has a marking confined to its side
	};
	struct CraftCopy
	{
		const MapData *own[4];          // the tile's parts as built (the copy holds while they stand)
		int twin;                       // the tile across the mirror line, whose parts it shows mirrored
		const MapData *twinParts[4];    // ... and that tile's parts as built
		const VoxelModel *part[4];      // what it shows: floor, west wall, north wall, object (its own, recoloured; null: none)
		const VoxelModel *straight[4];  // ...with the twin's decals painted straight (see paintDecal; the same where it has none)
	};
	std::unordered_map<int, CraftCopy> _craftCopies;    // by tile index
	bool _craftCopiesUfoLights = false;                // the UFO lights as they were when the copies were made (see buildCraftCopies)
	struct FlippedModel { VoxelModel model; std::vector<Uint8> exposed; std::vector<Uint16> lit; };
	std::deque<FlippedModel> _craftCopyModels;         // the copies' models (kept where they are: the card knows a model by its place)
	/// Palms (the mod's table `palms:`): the object a tile of a palm's crown shows, the crown turned to all four sides of the
	/// trunk and joined to it (see buildPalmCrowns), made of those of the palm's three crown records that stand where they were.
	struct PalmPart
	{
		int tiles[3];               // the tiles of the crown's middle, its south fronds and its east fronds
		const MapData *parts[3];    // ... and their objects as built
		const MapData *own;         // this tile's own object as built (null: the tile north or west of the middle, which had none)
		const VoxelModel *models[8]; // what it shows, by the records standing (bit 0 the middle, 1 the south fronds, 2 the east); [0] none
	};
	std::unordered_map<int, PalmPart> _palmParts;      // by tile index
	std::deque<VoxelModel> _palmModels;                // the crowns' models (kept where they are: the card knows a model by its place)
	void buildPalmCrowns();
	/// Two-sided signs (walls a map sets in a tile's object place, standing free: Final Mod Pack's "WINO" billboard on its
	/// posts): the model a tile of one shows instead of its own, its back the picture the right way round (see buildSignBacks),
	/// while it and the tile whose front its back shows stand as built.
	struct SignBack
	{
		const MapData *own;      // this tile's object as built
		int partnerTile;         // the tile whose front its back shows (the sign's tile as far from the other end)
		const MapData *partner;  // ...and its object as built
		const VoxelModel *plain; // the model the tile shows as built
		const VoxelModel *model; // what it shows instead
	};
	std::unordered_map<int, SignBack> _signBacks;      // by tile index
	std::deque<VoxelModel> _signBackModels;            // their models (kept where they are: the card knows a model by its place)
	void buildSignBacks();
	std::map<const VoxelModel*, VoxelModel> _decalModels; // a part's model with its decal painted straight (see decalModel), by the model
	std::unordered_map<const MapData*, const void*> _decalOf; // a part's decal by the mod's table (a RuleFirstPerson::Decal; null: none)
	std::unordered_set<int> _decalTiles;                // the tiles showing a part with a decal
	bool _decalsStraight = true;                        // they show it painted straight (not near the map's own slant in 3DIso)
	/// A part's model with its picture painted straight (the mod's table `decals:`, see paintDecal), or the model as it is.
	const VoxelModel *decalModel(const MapData *mapData, const VoxelModel *model);
	/// Has a part a decal by the mod's table?
	bool hasDecal(const MapData *mapData);
	std::unordered_map<const MapData*, bool> _overWallsOf; // a part the map draws over its tile's walls in the object's place (the mod's table `overWalls:`)
	std::map<std::tuple<const VoxelModel*, const Surface*, int, const Surface*, int>, VoxelModel> _wallsUnderObjects; // a wall's model as the map shows it under an object's art (see wallUnderObject)
	/// Does the map draw a part, in a tile's object place, over the tile's walls (the mod's table `overWalls:`)?
	bool overWalls(const MapData *mapData);
	/// A wall's model with only what the map shows of it round its tile's object (the mod's table `overWalls:`).
	const VoxelModel *wallUnderObject(const VoxelModel *wall, const Surface *wallArt, int wallYOffset, const Surface *objectArt, int objectYOffset);
	std::map<std::pair<const VoxelModel*, int>, const VoxelModel*> _craftFlipped; // a model mirrored along an axis
	std::map<std::pair<const VoxelModel*, const VoxelModel*>, const VoxelModel*> _craftMerged; // two models in one
	void buildCraftCopies();
	const VoxelModel *craftFlipped(const VoxelModel *model, int axis);
	const VoxelModel *craftRecoloured(const VoxelModel *own, const VoxelModel *mirrored, int axis, const Sint8 (*skin)[16], const CraftEdges &edges); // a tile's own model in the mirrored colours (see buildCraftCopies)
	const VoxelModel *craftMerged(const VoxelModel *first, const VoxelModel *second);
	// setting "Wall paint" (GitHub issue #111): a wall face the iso art never shows (a west wall's west face, a north
	// wall's north face) that takes the paint of the side it faces, from another wall's face the art shows (see findWallPaints)
	struct WallPaint
	{
		const VoxelModel *wall;  // the wall as the map was built (its first frame): only it is repainted, not its rubble
		const VoxelModel *donor; // the wall whose face the art shows lends its colours, row by row
		bool donorWest;          // the donor is a west wall (its east face lends), else a north wall (its south face)
		bool openEnd;            // the wall's line ends at its north (a west wall) or west (a north wall) end, a corner: that end is repainted too
		Uint8 kind;              // 1 a building's outer wall (Each side), 2 a wall between two of its rooms (All rooms)
		Uint8 paintGroup;        // only the wall's voxels of this colour group, the paint of its own side, take the donor's colours; WallPaintWhole: all of them
		int donorTile = -1;      // a display straight across the room lends its show (see findWallPaints): its tile, whose frame the paint follows; -1 a still donor
		Uint8 donorPart = 0;     // ... and its part there
	};
	std::vector<WallPaint> _wallPaints; // the walls whose hidden face takes another paint
	std::vector<Uint16> _wallPaintOf;   // per tile, two (its west wall, its north wall): 1 + the wall's index in _wallPaints, 0 none

	/// Gets (building on first use) the voxel model of a MapData record shown with a sprite.
	const VoxelModel *getModel(const MapData *mapData, int spriteIndex = -1, bool cutout = false, bool loneLift = false);
	/// Gets the leafy model of a mass of foliage hanging with no floor under it (a tree's crown).
	const VoxelModel *leafyModel(const MapData *mapData, int spriteIndex);
	/// Gets (building on first use) a model with the glass filled into its openings broken out.
	const VoxelModel *openedModel(const VoxelModel *model);
	/// What is left of a sliding door once it is open, as a ghost.
	const VoxelModel *openDoorModel(const VoxelModel *model);
	/// Is the glass in the openings of a tile part's window broken (see breakGlassAt)?
	bool glassBroken(int tileIndex, int part) const;
	/// Builds a voxel model: shapes from the LOFT templates, colours from the isometric sprite.
	void buildModel(const MapData *mapData, int spriteIndex, bool cutout, VoxelModel &model, const VoxelModel *firstFrame = nullptr, bool loneLift = false) const;
	/// The kind of ghost a part that animates and has no voxels is, in all its frames (null: not such a part).
	const VoxelModel *partKind(const MapData *mapData, bool cutout, bool loneLift = false);
	std::unordered_map<Uint64, VoxelModel> _partKinds; // ... by MapData and cut-out
	bool liftInUse(const MapData *floor) const;         // is a grav lift's floor a lift somewhere on this map (another over or under it)?
	bool liftAt(int tileIndex) const;                  // is a tile's floor a lift: a grav lift's, with another over or under it (GitHub issue #265)?
	mutable std::map<const MapData*, bool> _liftRecords; // ... found once a record, for the battle
	/// The art of an animated part that its model has no voxels for, drawn as a sprite standing in its tile (see
	/// artOverlay): a torch's flame above its holder, a hologram over its base, bubbles the game gives no shape.
	struct ArtOverlay
	{
		Surface *frames[8] = {};               // the part's eight frames, only the pixels to draw (all null: nothing to draw)
		int anchorX = 16, anchorY = 32;        // the frames' pixel that stands at the point
		float point[3] = { 8.0f, 8.0f, 0.0f }; // the point, in the tile's voxels
		bool lit = false;                      // the part lights its surroundings: drawn unshaded, as a flame is
	};
	std::unordered_map<const MapData*, ArtOverlay> _artOverlays; // by record, made the first time it is asked for
	bool _anyArtOverlay = false;                        // ... and any of them has something to draw
	std::vector<int> _overlaySpots;                     // where on the map such parts are (tile * 4 + part), looked for anew now and then (see drawFire)
	int _overlaySpotsAge = 0;                           // frames until they are looked for again (0: now)
	/// The art of an animated part its model can't show, if any.
	const ArtOverlay *artOverlay(const MapData *mapData);
	/// Whether a record's frames are different pictures (not only different numbers for one picture).
	bool artAnimates(const MapData *mapData);
	/// Whether a record's frames give different models: its animation shows in the view by its voxels.
	bool modelsAnimate(const MapData *mapData);
	/// Forgets them (a new battle).
	void clearArtOverlays();
	std::set<const MapData*> _flameParts;              // the records drawn as flames: their own art as a sprite standing on the tile (see partKind, drawFire)
	/// What a pane of glass breaks into keeps the pane's edges in its frame (see paneOfGlass): into `edges`, where `own` has none.
	void addBrokenPaneEdges(const MapData *mapData, const VoxelModel &own, VoxelModel &edges) const;
	/// A pane of glass's openings in the game's shape filled with glass, a look only.
	void fillPaneOpenings(const MapData *mapData, const Surface *sprite, const std::vector<char> &pane, Uint8 fallbackColor, VoxelModel &model) const;
	/// Gets the sprite frames of a MapData record, and whether it animates.
	const Frames &getFrames(const MapData *mapData);
	/// Starts the swing of doors that just opened on a tile.
	void trackDoors(int index, Tile *tile);
	/// Picks the ground that continues past the map border, the surface's level and whether the map is underground.
	void chooseGround();
	/// Picks the sea's colours for its waves from its floor's top.
	void chooseWaterColors(const VoxelModel *seaModel);
	/// The sea's height at a spot: the trains of waves crossing there (-1 a trough .. 1 a crest).
	float waveHeight(float x, float y, float distance) const;
	/// The sea's colour at a spot of its surface, and the shade its wave adds.
	Uint8 waterColor(float x, float y, float distance, int pixelX, int pixelY, float &shade) const;
	/// The rock beyond an underground map's edge, or over it, at a point there.
	Uint8 rockColor(float alongU, float alongV, int face, float distance, int pixelX, int pixelY) const;
	/// Is an underside at this height a ceiling under rock (an underground map, or below its surface)?
	bool underRock(float height) const;
	/// Is a point indoors, where no sun shines (a roof over it, or under rock)?
	bool indoorsAt(const float point[3]) const;
	/// Takes this frame's snapshot of every tile, for the rays.
	void snapshotTiles();
	/// What changed on a tile since the last frame: doors, burnt-out fires, destruction.
	bool noticeTileChanges(int index, Tile *tile);
	/// Whether noticeTileChanges would find nothing on a tile: its walls, its parts shown and its fire as last frame's (it
	/// reads, changes nothing: safe on the view's threads, see snapshotTiles).
	bool quietTile(int index, Tile *tile) const;
	/// Whether noteLightsAndDevices would note anything for a tile (reads, changes nothing).
	bool hasLightsOrDevices(const Tile *tile, const TileView &tileView) const;
	std::vector<Uint8> _snapshotQuiet; // per tile, a frame's snapshot on the view's threads: 1 left to the game's thread, 2 lights or devices to note there, 4 fire or smoke
	std::vector<Uint8> _objectBehind; // per tile, at the frame's snapshot: its object drawn behind the units (Tile::isBackTileObject), for 3DIso's map order (see isoKeysSetup)
	// The snapshot read by what changed (see snapshotTiles): OXCE's tiles' change count at this view's last (Tile::noteChange),
	// its per-tile findings whole and of this map, frames still read whole, the rolling share read all the same, the eye then
	// and the light's switches then; per tile: smoke or fire seen, lights or devices to note, restless; their lists; this
	// frame's tiles read anew (for the card, see FirstPersonGpu::Frame::changedTiles), and whether only those were.
	Uint32 _snapshotSeenCount = 0;
	bool _snapshotTrackReady = false;
	int _snapshotFullFrames = 0, _snapshotRoll = 0;
	double _snapshotEye[3] = {};
	Uint64 _snapshotLightKey = 0;
	std::vector<Uint8> _snapshotSmoke, _snapshotLit, _snapshotMark, _restlessByte;
	std::vector<int> _litTiles, _restlessList, _snapshotChanged;
	bool _restlessStale = true, _snapshotTracked = false;
	void setRestless(int index, bool restless);
	/// The part of a tile's snapshot that is read afresh every frame: its light, the fog of war, its smoke and fire.
	void snapshotTileLight(int index, Tile *tile);
	/// Notes a tile's parts and fire on the first frame, so later frames can tell changes.
	void startWatchingTile(int index, Tile *tile);
	/// One tile's snapshot: models, animation, light, what has been seen.
	void snapshotTile(int index, Tile *tile, bool trackWalls);
	/// A tile's part as the view shows it: as it was before a chain of explosions while the chain's ripple hasn't passed over it.
	const MapData *shownPart(int index, Tile *tile, int part) const;
	/// A tile's fire as the view shows it: as it was before a chain of explosions while the chain's ripple hasn't passed over it.
	int shownFire(int index, const Tile *tile) const;
	/// Notes the light sources and UFO machinery on a tile near the camera.
	void noteLightsAndDevices(const Tile *tile, const TileView &tileView);
	/// Keeps only the lights nearest the camera.
	void keepNearestLights();
	/// Advances the swinging doors and hands them to the rays.
	void updateDoorSwings(int tileCount);
	/// Finds the crafts and UFOs on the map, whose unseen sides are mirrored.
	void findMirrors();
	/// Setting "Wall paint": finds, for each wall's face the iso art never shows, the side it faces and the wall that lends it that side's paint.
	void findWallPaints();
	/// Setting "Wall paint": the colour a wall's face the iso art never shows takes from the side it faces (0: its own).
	Uint8 wallPaintColor(const Hit &hit, const TileView &tileView, Uint8 ownColor, bool nextFrame) const;
	/// A floor's side at the tile's edge under a wall standing on that edge: the wall's colour there (0: no wall).
	Uint8 floorSideUnderWall(const Hit &hit, bool fromLow, bool nextFrame) const;
	/// The colour of whatever is solid at a world voxel this frame (0 if nothing), of any tile part or only one.
	Uint8 voxelColorAt(int worldX, int worldY, int worldZ, bool nextFrame = false, int onlyPart = -1, bool noWaysThrough = false) const;
	/// For a craft's west or north side: the colour of the side across from it.
	Uint8 mirroredColor(const Hit &hit, int axis, bool skinOnly = false, bool nextFrame = false, bool *ownSkin = nullptr) const;

	// =====================================================================================
	// Colours, light, the sky and the ray caster (FirstPersonViewRayCasting.cpp)
	// =====================================================================================

	SceneColors _colors = {};       // this frame's colours
	/// The sky over a battle (see chooseSky): the Earth's (day and night, the clouds, overcast in
	/// rain and snow), deep space, orbit over the Earth, the Moon's, Mars', under the sea, or a void.
	enum Sky { SkyEarth, SkySpace, SkyOrbit, SkyMoon, SkyMars, SkySea, SkyVoid };
	Sky _sky = SkyEarth;            // this battle's
	bool _skyChosen = false;        // the sky and the weather looked up for this battle
	const SDL_Color *_skyPalette = nullptr; // the battle's palette before its environment recoloured it (see updateColors), or null
	bool _smoothLighting = true;    // blend the game's light between tiles (an option)
	bool _flashlight = false;       // flashlight on (its key; the shoulder one only in dark battles)
	bool _dynamicFlashlight = false; // it's the dynamic flashlight (the one the game uses; off: a wide beam from the shoulder): from under the eye, a tight spot on the crosshair
	float _flashlightPos[3] = {};   // where it is this frame
	float _flashlightAim[3] = {};   // ... and the way it shines (a unit vector in the voxel grid): the camera's forward, or aimed (see aimFlashlight)
	bool _flashlightAimed = false;  // held elsewhere than at the camera: from _flashlightFrom to _flashlightTo (see aimFlashlight)
	bool _flashlightStanding = false; // ... a light standing at _flashlightTo, all round (as the far light, see _aimLight)
	float _flashlightFrom[3] = {}, _flashlightTo[3] = {};
	int _aimLight = 0;              // setting "Flashlight": Far light, with the flashlight on: 1 its light stands at _flashlightPos, where the crosshair's line meets the world; 2 the line meets nothing (no light); 0 the beam
	float _muzzleFlashPos[3] = {};  // where the last shot flashed, lighting its surroundings for a moment
	Uint32 _muzzleFlashTick = 0;    // when it flashed
	float _muzzleFlashLight = 0.0f; // the flash's strength this frame

	/// Looks up the battle's sky and weather (once a battle).
	void chooseSky();
	/// Is the battle out of the air (space, orbit, the Moon): no haze, no dust in the open?
	bool airless() const { return _sky == SkySpace || _sky == SkyOrbit || _sky == SkyMoon; }
	/// Picks this frame's colours from the palette, for the time of day.
	void updateColors();
	/// The isometric map's debug vision mode (Ctrl+End): 0 off, 1 the light halved, 2 full bright.
	int debugVision() const;
	/// A shade of the game's light as the isometric map shows it now: in its debug vision modes, or with night vision.
	int mapShade(int gameShade) const;
	/// The game's light at a point, blended between tile centres (0 bright .. 15 dark); also a UFO's light there.
	float lightAt(float x, float y, float z, float *ufoGlow = nullptr, float *roofed = nullptr) const;
	/// Is there anything solid between two points? (A shadow ray.)
	bool shadowed(const float from[3], const float to[3]) const;
	/// Where a line first meets the world as the view draws it, within a distance (false: nowhere).
	bool visibleSurfaceAlong(const float from[3], const float direction[3], float maxDistance, float point[3], Hit *surfaceHit = nullptr) const;
	/// Extra light at a point from nearby lamps and the flashlight, in shades.
	float pointLight(const float point[3], const float normal[3], bool shadows) const;
	/// The final colour of the voxel a ray hit: light, shading, glass, mirroring.
	/// What shadeHit worked out for a colour it shaded in the light (3DIso's own coloured light and full colour use it).
	struct ShadeDetail { Uint8 raw = 0; float shade = 0.0f, flare = 0.0f, point[3] = {}; bool valid = false; };
	Uint8 shadeHit(Hit &hit, const float rayOrigin[3], const float rayDirection[3], int pixelX, int pixelY, ShadeDetail *detail = nullptr) const;
	/// What a ray sees after leaving the map: the border tape, the ground, the sky.
	Uint8 colorOutsideMap(const float rayOrigin[3], const float rayDirection[3], float tExit, int exitAxis, int pixelX, int pixelY, float &depth, bool *water = nullptr) const;
	/// Where the distance haze begins on land, as a share of the view's reach (setting "Distance haze").
	float hazeStart() const;
	/// How much of the distance haze terrain this far away is in (0 none .. 1 all haze).
	float terrainHaze(float distance) const;
	/// How many shades darker the distance makes terrain this far away (see DistanceShadeVoxels).
	float distanceShade(float distance) const;
	/// A group's darkest colour on its way to black by how dark the place is (0 itself .. 1 black), through the palette's darker colours (see DarkFadeSteps), dithered by the pixel's threshold.
	Uint8 fadedToBlack(Uint8 groupEnd, float blackShare, float threshold) const
	{
		const int step = (int)(blackShare * (DarkFadeSteps + 1) + threshold);
		return step <= 0 ? groupEnd : step > DarkFadeSteps ? (Uint8)0x0F : _colors.darkFade[step - 1][groupEnd];
	}
	/// A terrain colour so many shades darker within its group, no further than its group's darkest (see SceneColors::shaded).
	Uint8 shadedColor(Uint8 color, int shades) const
	{
		return shades <= 0 ? color : _colors.shaded[std::min(shades, 15) - 1][color];
	}
	/// ... past its group's end black (as shadeColor).
	Uint8 shadedOrBlack(Uint8 color, int shades) const
	{
		return shades > 0 && (color & 15) + shades > 15 ? (Uint8)0x0F : shadedColor(color, shades);
	}
	/// ... in full colour (3DIso's "true colour" in our 3D art): the palette's colour, but the colour itself darkened where the
	/// ramp turns it into another colour (see SceneColors::shadedKept); past its group's end black.
	void shadedRgb(Uint8 color, int shades, float rgb[3]) const;
	/// A colour faded into the distance haze by an amount (0 none .. 1 all haze), dithered between neighbouring blend steps.
	Uint8 hazeColor(Uint8 color, float haze, int pixelX, int pixelY) const;
	/// How much of the soldier's sight the smoke on the line from the eye to a point uses up (1 or more: they can't see through it).
	float smokeSightUsedTo(const double point[3]) const;
	/// See-through drawing mixes a colour over another in this many steps (this many: solid).
	static constexpr int SeeThroughLevels = 16;
	std::vector<Uint8> _nearestRgb;                     // the palette's nearest colour to each 15-bit RGB colour (5 bits a channel)
	std::vector<Uint8> _seeThroughTables;               // SeeThroughLevels - 1 tables of 256 x 256: a colour over another, level 1 .. 15
	/// A colour laid over another `level` steps of SeeThroughLevels (0: the one under it; SeeThroughLevels: the one over it).
	Uint8 seeThrough(int level, Uint8 over, Uint8 under) const
	{
		return level >= SeeThroughLevels ? over : level <= 0 ? under : _seeThroughTables[((level - 1) << 16) | (over << 8) | under];
	}
	/// The sky's colour in a direction.
	Uint8 skyColor(const float rayDirection[3], int pixelX, int pixelY) const;
	/// ... out of the air (space, orbit, the Moon): black, the stars, the sun, the Earth.
	Uint8 airlessSkyColor(const float rayDirection[3], int pixelX, int pixelY) const;
	/// The view's helper threads, for the work of a frame that splits into many small pieces
	/// (the rays of a row, the smoke over a band of rows). They are started on the first frame
	/// and then kept, waiting between jobs, since starting threads anew every frame costs time.
	/// For each job they and the drawing thread take the pieces one at a time from a shared
	/// counter until none are left, so a thread on a fast core simply does more, and one on a
	/// slow core (a hybrid CPU's efficient cores) can't hold the frame up with a fixed share.
	/// Nor can one slow to wake: the job is done when its last piece is, and a helper that
	/// wakes after that finds the round closed and goes back to sleep.
	struct RayWorkers
	{
		std::vector<std::thread> threads;  // the helpers (the drawing thread is the other one)
		bool started = false;              // the helpers have been started (none on a single-thread machine)
		std::mutex mutex;                  // guards job, round, open, busy and stop
		std::condition_variable wake;      // the helpers wait on it for the next job
		std::condition_variable finished;  // the drawing thread waits on it for the helpers still busy
		void (FirstPersonView::*job)() = nullptr; // what everyone does this round (renderRows, drawSmokeBands...)
		unsigned round = 0;                // counts the jobs handed out
		bool open = false;                 // helpers may still join this round's job
		int busy = 0;                      // helpers doing this round's job right now
		bool stop = false;                 // the view is going away: the helpers end
		std::atomic<int> nextPiece{0};     // the next piece of the job (a row of pixel blocks, a band of rows) nobody has taken yet
		/// Stops the helpers and waits for them to end.
		~RayWorkers();
	};
	RayWorkers _rayWorkers; // the view's helper threads (see runOnAllThreads)
	/// Runs a job on the drawing thread and every helper at once, and returns when all of them
	/// are done. The job takes its pieces from _rayWorkers.nextPiece until none are left; it may
	/// read the view's state, and write only what belongs to the pieces it took.
	void runOnAllThreads(void (FirstPersonView::*job)());
	void isoKeysBands(); // (isoKeysFromCard's work, on the view's threads)
	bool isoKeysSetup(bool fullColor); // (... what its pixels share, found first)
	void isoKeysRows(int first, int end, const Uint32 *results); // (... on some rows)
	std::function<bool(int, int, const Uint32 *)> _cardIsoKeys; // (isoKeysRows as the card's findings come back: see FirstPersonGpu::Output::isoKeys)
	bool _isoKeysReady = false;            // (... set up for this frame)
	std::atomic<int> _isoKeysRowsDone{0}; // (... and the rows it has done)
	void bandWorkPieces(); // (forEachBand's work, on the view's threads)
	const std::function<void(int, int)> *_bandWork = nullptr; // (forEachBand's: the work, the picture's rows, a band's)
	int _bandWorkRows = 0, _bandWorkSize = BandRows;
	std::function<void(int, const std::function<void(int, int)> &)> _cardBands; // (forEachBand, for the card's copies: see FirstPersonGpu::Output::bands)
	static void recolorCoveredJoints(VoxelModel &model, const MapData *mapData, const std::array<std::set<const MapData*>, 2> &nextParts); // (see findUfos: a hull's joints as the map shows them)
	void evenTerrainSeams(); // the seams of walls and objects drawn over several tiles, as the map shows them (see recolorCoveredJoints)
	void gpuDropPendingRead(); // (a 3DIso frame started on the card, forgotten unread: see startCardFrame)
	std::vector<Uint8> _isoKeysObjectSlot; // (isoKeysFromCard: each tile's object's slot, and the frame's constants for isoKeysBands)
	float _isoKeysFloorBack = 0.0f;
	bool _isoKeysFullColor = false;
	/// Rows of pixels in a band, for the jobs that work on the view in bands (see runOnAllThreads).
	static constexpr int BandRows = 8;

	/// The most threads the view works on (the drawing thread and its helpers).
	static constexpr int MaxRenderThreads = 32;
	/// Casts the rays for every pixel, on all the view's threads.
	void castAllRays();
	/// What each helper thread does: waits for a job, does its share, and so on.
	void rayWorkerLoop();
	/// Casts the rays for rows taken one at a time from the shared counter, until none are left.
	void renderRows();
	/// Casts the rays on the graphics card instead (setting "Renderer": GPU; FirstPersonViewGpu.cpp). False: it can't, the CPU must.
	bool gpuCastAllRays();
	/// The same rays on the graphics card, beside the CPU's, compared and timed.
	void gpuShadowRays(double cpuMilliseconds);
	friend struct FirstPersonViewGpuAccess;
	friend class FirstPersonGpu; // Frame borrows the view's UFO colour tables for the duration of a draw.
	bool _gpuLogged = false; // the log has this view's line about the graphics card
	bool _hasLightShafts = false;                        // ... and it has light in the air in it (setting "Light shafts")
	bool _wantsTrueColor = false, _hasTrueColor = false; // the world in full colour too: asked for, and had for the frame drawn last
	bool _isoOnCard = false; // (3DIso, the whole frame on the card: see setIsoOnCard)
	std::vector<Uint32> _trueColor;                      // ... a pixel each, from the card
	std::vector<Uint8> _rayColors;                       // ... and the palette colour each pixel had from its ray
	/// Opens the graphics card's renderer ahead of its first frame, if the setting asks for it.
	static void gpuWarmUp();
	/// The graphics card forgets the models it was sent (the view is about to build them anew).
	static void gpuForgetModels();

	// =====================================================================================
	// Units, items and markers as sprites in the world (FirstPersonViewSprites.cpp)
	// =====================================================================================

	struct Glide { double pos[3]; Uint32 seen; double lift = 0.0; }; // (lift: how much its voxel body was lifted off the floor, see hoverLift)
	std::unordered_map<const BattleUnit*, Glide> _unitGlides; // where each unit is drawn: eases after the game's steps
	Uint32 _unitLastTick = 0;                           // when the units' glides were last advanced
	struct UnitWatch { int health; int stun; bool out; bool dead; Uint32 hitTick; float push[2]; bool killMarked = false; };
	std::unordered_map<const BattleUnit*, UnitWatch> _watchedUnits; // hits and kills, for flinches and hitmarkers
	std::unordered_set<const BattleUnit*> _obliterated; // units blown apart (setting "Obliteration"): neither they nor their bodies are drawn
	// #351. A dissolve replaces the actor's collapse, never a recoverable ground item.
	struct CharFall { Uint32 start; bool dissolved; };
	std::unordered_map<const BattleUnit*, CharFall> _charFalls;
	bool dissolvedActor(const BattleUnit *unit) const;
	/// Whether a unit was blown apart (setting "Obliteration", see obliterateUnit).
	bool isObliterated(const BattleUnit *unit) const { return !_obliterated.empty() && _obliterated.count(unit) != 0; }
	/// A unit fading out as it goes down (see fadeObliterated): when it began, the colour it fades toward, and whether that is
	/// its blood's (each pixel keeping its shade) or the char's (black).
	struct ObliterationFade { Uint32 start; Uint8 tint; bool blood; Uint32 fallStart = 0; }; // (fallStart: when it was first seen falling)
	std::unordered_map<const BattleUnit*, ObliterationFade> _obliterationFades;
	/// Is a unit blown apart still fading (see fadeObliterated)? How far it has gone its burst's colour, and how far gone, 0 to 1.
	bool obliterationFading(const BattleUnit *unit, Uint32 now, float &tinted, float &gone);
	/// ...its fall's length: its death frames, the game's animation step each (ms).
	static Uint32 obliterationFallMs(const BattleUnit *unit);
	/// Its picture composed in the sprite buffer, a share of its pixels turned its fade's colour (see fadeObliterated).
	void tintFading(const BattleUnit *unit, float tinted);
	/// A piece of a body blown apart: where it is (voxels) and its colour.
	struct BodyPiece { float pos[3]; Uint8 color; };
	std::map<std::tuple<const Armor*, const RuleItem*, std::string>, std::vector<Uint8>> _bloodColors; // a body's blood, by its armour, its corpse and its race (see bloodOf)
	std::map<int, const BattleUnit*> _bloodUnits; // setting "Blood trails": the battle's units by their ids (see drawBlood), made again when one is added
	size_t _bloodUnitsCount = 0;
	/// Setting "Blood trails": the unit whose blood a place is, by its id (or null).
	const BattleUnit *bloodUnit(int id);
	const std::vector<Uint8> &bloodOf(const Armor *armor, const std::vector<const RuleItem*> &corpses, const std::string &race = std::string());
	/// A unit's blood (see bloodOf): by its armour, its corpse and its race.
	const std::vector<Uint8> &bloodOf(const BattleUnit *unit);
	Uint8 _bloodColorFlags[256] = {};  // the palette colours some blood has, and their darker shades in its run (see bloodOf, bloodShaded)
	/// Flags a blood's colour and its run's darker shades as blood's (see _bloodColorFlags).
	void flagBlood(Uint8 color)
	{
		for (int shade = color & 15; shade <= _colors.runDarkest[color]; ++shade) _bloodColorFlags[(color & 0xF0) | shade] = 1;
	}
	/// A blood's colour so many shades darker, no darker than the last shade of its group that is still its colour.
	Uint8 bloodShaded(Uint8 color, int shades) const;
	/// A blood's colour painted over a pixel: its group, as dark as it or the pixel, whichever is darker, within its run.
	Uint8 bloodPainted(Uint8 paint, Uint8 pixel) const
	{
		return (Uint8)((paint & 0xF0) | std::min<int>(_colors.runDarkest[paint], std::max(paint & 15, pixel & 15)));
	}
	/// Cosmetic rising haze for a visible impact or a charring body. Leaves map smoke alone.
	void smokePuff(const float middle[3], const float origin[3], int size, int clouds, float lifeLeast, float lifeMost);
	/// Constrain the proposed position to terrain reachable from inside the body.
	bool addImpactParticle(const float middle[3], FirstPersonParticles::Particle &particle);
	/// Pieces of a standing unit's body as the view draws it, and where its feet are (see bodyPieces).
	void bodyPieces(const BattleUnit *unit, int wanted, std::vector<BodyPiece> &pieces, double feet[3], double &lift);
	/// Pieces of a body lying on the floor as the view draws it, and the floor under it (see lyingPieces).
	void lyingPieces(const BattleItem *item, int wanted, std::vector<BodyPiece> &pieces, double ground[3]);
	/// Throws the pieces of a body out from its middle (setting "Obliteration", see burstPieces).
	void burstPieces(const std::vector<BodyPiece> &pieces, const float middle[3], const float away[3], int burn, bool hot, bool blast, bool flesh, int size, const std::vector<Uint8> &blood, float floor);
	Uint32 _hitMarkTick = 0;                            // when an enemy in sight was last hit
	bool _hitMarkKill = false;                          // and whether that hit killed it
	Uint32 _noHarmTick = 0;                             // when an enemy in sight was last struck to no harm
	std::vector<EnemyMarker> _markers;                  // visible enemies (our own wounded), their numbers and how they're known
	std::vector<Position> _sprayPoints;                 // a spray burst's marked points, in voxels (see setSprayMarks)
	Position _sprayNext;                                // and the next one under the crosshair
	/// Draws a spray burst's marked points, numbered, and the dotted line along them (see setSprayMarks).
	void drawSprayMarks();
	/// A marker's place this frame; a unit with more than one (two buttons: wounded and about to pass out) has them
	/// stacked as the game stacks its buttons, the first at the bottom: this one's place in its stack, and how many.
	struct MarkerSpot { double pos[3]; int number; MarkerKind kind; int stack; int stackSize; };
	std::vector<MarkerSpot> _markerSpots;               // where they are this frame
	bool _showFacing = false;                           // which way the units face shown (the key for it held)
	struct FacingSpot { double feet[3]; double radius; int direction; Uint8 color; double middle; };
	std::vector<FacingSpot> _facingSpots;               // the units in sight this frame, for their facing rings
	double _uiScale = 1.0;                              // UI pixels to view pixels (fractional at some 3DIso display sizes)
	int _pointerX = -1, _pointerY = -1;                 // where the player points on the view (see setPointer)
	int _pointerTextBelow = 0;                          // and how many pixels of text are under it
	static constexpr int PointerReach = 3;              // a unit's picture this many pixels from the pointer still counts
	BattleUnit *_pointerUnits[2 * PointerReach + 1][2 * PointerReach + 1] = {}; // whose picture each pixel round the pointer shows (null: none)
	BattleUnit *_pointerBodies[2 * PointerReach + 1][2 * PointerReach + 1] = {}; // and which body's lying there (null: none)
	BattleUnit *_unitAtPointer = nullptr;               // the unit pointed at, found from them after each frame
	BattleUnit *_bodyAtPointer = nullptr;               // the body pointed at (nearer the pointer than any unit's picture), likewise
	Position _pointerAim;                               // the point the game's line through the pointer meets, in voxels (see setPointerAim)
	bool _pointerAimed = false;                         // and whether there is one
	const BattleUnit *_aimedUnit = nullptr;             // the unit pointed at (see setAimedUnit)
	Surface *_spriteBuffer;                             // scratch surface for drawing a unit's sprite before it goes into the world
	Surface *_isoPartBuffer = nullptr;                  // 3DIso: one part of a big unit drawn alone (see drawUnits)
	std::map<const BattleUnit*, std::vector<Uint8>> _isoParts; // 3DIso: each big unit's parts under its picture's pixels, this frame
	struct SpriteBox { int x0, y0, x1, y1; bool valid; }; // where a sprite frame's pixels are
	struct BlendedSprite                                // a sprite's frame dissolved into its next one (see drawSpriteBlend)
	{
		const Surface *from = nullptr, *to = nullptr;   // the two frames
		double blend = 0.0;                             // how far from one to the other
		bool mixed = false;                             // with their colours mixed
		std::unique_ptr<Surface> picture, edge;         // the solid pixels; the pixels only one of two mixed frames has, which fade
		std::vector<Uint8> opacity;                     // ... and how opaque each of those is
		bool fading = false;                            // any such
		SpriteBox crop{};                               // unchanged transparent margins outside this box
	};
	std::vector<BlendedSprite> _blended;                // this frame's, made once each: the first _blendedCount (the others' pictures are used again)
	size_t _blendedCount = 0;
	std::vector<int> _blendColumns;                     // drawSpriteBlend's source column and row lookups
	std::map<const Surface*, SpriteBox> _spriteBoxes;   // measured once per sprite frame

	/// Projects a point in voxels to the view; false if it's behind the camera.
	bool projectToScreen(const double world[3], double &screenX, double &screenY, double &depth) const;
	/// How a sprite stands at its anchor (see drawSprite): all of it on a card facing the camera, or,
	/// for something lying on the floor, its rows below the anchor flat on the floor in front.
	enum class SpritePose { Standing, Lying };
	/// A sprite drawn see-through (see drawSprite): how opaque each of its pixels is (0 .. SeeThroughLevels,
	/// one byte a pixel, rows as long as the sprite is wide; null: every pixel fully), times an opacity for all of it (0 .. 1).
	struct SeeThroughSprite
	{
		const Uint8 *opacityMap; float opacity;
		const int *rowRunStart = nullptr;              // if given, where each sprite row's runs begin in rowRuns (one more at the end):
		const std::pair<int, int> *rowRuns = nullptr;  // the runs of coloured pixels, first and one past the last column (only these are drawn)
		const float *depthBlocks = nullptr;            // if given, the farthest depth drawn in each SmokeCullBlock square of the view:
		int depthBlockColumns = 0;                     // a square where everything is nearer than the sprite isn't looked at (see cullSmokeDraws)
		int capLevels = 0;                             // above 0: see-through smoke builds up on a pixel to this (of SeeThroughLevels) and no further (see _smokeVeil)
		bool steady = false;                           // the sprite and its opacity map stay as they are and where they are through the frame (the smoke's, kept by the view): the card looks them up by where they are
		int *atlasAt = nullptr;                        // if given (a steady sprite that never changes, the smoke's: see SoftSmoke::atlasAt), where its bytes are in the card's
		Uint32 *atlasGeneration = nullptr;             // sprite atlas, kept from frame to frame, and the atlas's generation then (see gpuRecordSprite)
	};
	SeeThroughSprite _faintPile = { nullptr, 1.0f };    // how the pile pointed at past is drawn (see drawFloorItems)
	/// A standing sprite isn't cut off below any floor (see SpriteDraw::floorCut, floorUnderside).
	static constexpr double NoFloorCut = -1e9;
	/// A standing sprite isn't cut off under any ceiling (see SpriteDraw::ceilingCut, ceilingAbove).
	static constexpr double NoCeilingCut = 1e9;
	/// One sprite to draw standing in the world (see drawSprite).
	struct SpritePlane;
	struct SpriteDraw
	{
		const Surface *sprite = nullptr;  // palette colours, 0 transparent
		int anchorX = 0, anchorY = 0;     // the sprite pixel that stands at the point
		double world[3] = {};             // the point, in voxels
		double depthBias = 0.0;           // how much nearer than the point it counts for the depth test, in voxels
		int shade = 0;                    // palette shades to darken it by (0 none .. 15)
		double scale = 1.0;               // world size per sprite pixel (an upscaled sprite is drawn at 1 / its factor)
		double standingSquash = 1.0;      // how tall the rows on the card are, of their full height (less to fit under a floor)
		SpritePose pose = SpritePose::Standing;
		const SeeThroughSprite *seeThrough = nullptr; // how opaque each pixel is (the smoke); null for a solid sprite
		BattleUnit *unit = nullptr;       // the unit it pictures, if any: smoke veils it only thinly, and it can be pointed at
		const std::vector<Uint8> *isoParts = nullptr; // 3DIso: a big unit's part (0-3) under each pixel of its picture (SpriteBufferSize square), 255 none
		BattleUnit *body = nullptr;       // the unconscious unit lying in the pile it pictures, if any: it can be pointed at
		const Tile *pile = nullptr;       // the floor tile whose pile it pictures (a big corpse's first), if any: it can be pointed at
		double lyingSlope = 0.0;          // a lying sprite's floor rising towards the camera: voxels up for each voxel along (see lyingRise)
		double layBack = 0.0;             // the card lies back this far whatever the view's pitch, in radians (a hull's: see hullLayBack)
		double leanRoom = NoLeanLimit;    // a unit's card leans back no further, in radians (see cardLeanRoom: found once, as the frame's draw list is made)
		double floorCut = NoFloorCut;     // no part of a standing sprite below this height, in voxels: the underside of the floor a unit stands on (see floorUnderside)
		double ceilingCut = NoCeilingCut; // no part of a standing sprite at or above this height, in voxels: the floor over a unit's head (see ceilingAbove)
		float faint = 1.0f;               // the share of its pixels drawn (dithered): a unit's silhouette through smoke (see drawSmokeSilhouettes)
		int isoLevel = -1;                // 3DIso: the level it stands on, under what the map draws on the levels above (see drawSprite); -1 its anchor's (a unit, a pile: by their keys)
		SpriteBox crop{};                 // GPU upload bounds for a blended standing sprite
		bool steady = false;              // its pixels stay as they are and where they are through the frame (a picture the view keeps, see drawSpriteBlend): the card looks them up by their address, not by their bytes
	};
	/// A unit card's lean back with nothing behind it to limit it (see cardLeanRoom), in radians: more than any card leans.
	static constexpr double NoLeanLimit = 10.0;
	/// Shared CPU/GPU card tilt; isometric unit sprites stay upright beside walls in every rotation.
	double spriteCardTilt(double elevation, double layBack, bool unit, double leanRoom = NoLeanLimit) const;
	/// How far a unit's card may lean back before it reaches the terrain behind the unit, in radians (see spriteCardTilt).
	double cardLeanRoom(const double world[3]) const;
	// A visibility update can ask for the same sprite hundreds of times. Keep only
	// geometry from this view's current terrain snapshot, never a visibility result.
	struct LeanSample
	{
		double x, y, z, yaw, room;
		int unitSize;
	};
	mutable std::array<LeanSample, 16> _leanSamples{};
	mutable size_t _leanCount = 0;
	/// Draws a sprite standing in the world, depth-tested (or see-through, laid over what's there):
	/// all of it, or only the screen rows from bandTop up to bandBottom.
	void drawSprite(const SpriteDraw &draw, int bandTop = 0, int bandBottom = 1 << 30);
	// The units and effects on the graphics card too (FirstPersonViewGpuEffects.cpp): while the view records, the
	// passes' funnels write down what they would draw, and the card draws it over the rays' pictures kept there.
	std::shared_ptr<struct GpuEffectList> _gpuEffects; // this frame's units and effects as recorded
	bool _gpuRecording = false;                        // the funnels record (see gpuBeginEffects, gpuDrawEffects)
	bool _gpuRecordOnly = true;                        // ... and draw nothing themselves (false: both, for the check of the card's picture against the CPU's)
	bool _gpuChecking = false;                         // this frame the card's units and effects are checked against the CPU's (OPENXCOM3D_GPU_EFFECTS=check)
	int cpuPixelSize() const;
	int _lastGpuScale = 100;
	int _pendingGpuScale = 100; // written on the render thread, published only after finishRays
	int _gpuRaysPixelSize = 1;                         // the pixels a ray of the pictures kept on the card coloured each way
	// Setting "Render scale" on Auto (see noteDrawTime): the step of RenderScaleSteps the card's rays are cast at now,
	// the view's drawing time lately (ms, smoothed), and the frames to wait before the step may change, or go finer.
	int _renderScaleStep = 0;
	int _renderScaleSlow = 0; // consecutive frames over four budgets, capped at three
	double _renderScaleTime = 0.0;
	int _renderScaleWait = 90, _renderScaleHold = 0; // (the first frames on the card are slow ones: programs still being built)
	// (3DIso: the time at the step before the last step coarser, to judge whether it paid; the coarsest step that does, and for
	// how many more frames that holds; see noteDrawTime)
	double _renderScaleBefore = 0.0;
	int _renderScaleFloor = 99, _renderScaleFloorHold = 0;
	bool _gpuCastRays = false;                         // this frame's rays were the card's
	/// The share of the view's pixels, each way, the card casts rays for (setting "Render scale"), in percent.
	int renderScalePercent() const;
	/// Takes a frame's drawing time for the render scale on Auto.
	void noteDrawTime(double milliseconds);
	// The log's frame rate (see setFrameRateLog, noteFrameRate): the view's name there, when the minute being counted
	// began, its last frame, its frames and their drawing time so far, and whether the card cast their rays.
	const char *_frameRateName = nullptr;
	Uint32 _frameRateStart = 0, _frameRateLast = 0;
	int _frameRateFrames = 0, _frameRateCardFrames = 0;
	double _frameRateDrawMs = 0.0;
	/// Counts a frame drawn for the log's frame rate, and writes it once a minute.
	void noteFrameRate(double milliseconds);
	/// Whether this frame's units and effects go to the card (with its rays).
	int gpuEffectsWanted() const;
	/// Starts recording the frame's units and effects.
	void gpuBeginEffects();
	/// Records a sprite standing in the world (see drawSprite).
	void gpuRecordSprite(const SpriteDraw &draw);
	/// Records a shade on the ground (see drawGroundShade).
	void gpuRecordGroundShade(const double centre[3], double radius, int steps, float density, bool mark, const double *away, double length, Uint8 paint = 0,
		double widening = 0.0);
	/// Records a bullet hole or a scorch mark (see drawDecals).
	void gpuRecordDecal(double screenX, double screenY, double depth, double markRight, double markUp, double radius, double pixelSpan,
		double drawnRadius, int reach, int coreShades, int edgeShades, Uint8 stain = 0);
	/// Records a line in the world, its ends on the screen (see drawLine3D).
	void gpuRecordLine(double startX, double startY, double startZ, double endX, double endY, double endZ, int steps, Uint8 color, int thickness, float opacity,
		float worldWidth, bool glows, bool overEverything, bool keepsGlow = false, bool exactDepth = false, bool mark = false);
	/// Records a square of pixels in front of the scene.
	void gpuRecordDot(int left, int top, int dotWidth, int dotHeight, double depth, Uint8 color, int flags, float leeway = 0.0f, Uint8 otherColor = 0, float firstShare = -1.0f, float haze = 0.0f);
	/// Records a round dot in front of the scene, in rings or only its rim.
	void gpuRecordDisc(double screenX, double screenY, double radius, double depth, float leeway, Uint8 rim, Uint8 centre, Uint8 middle, float centreShare, float middleShare, int flags);
	/// Records a filled quad at one depth (see fillQuadAtDepth).
	void gpuRecordQuad(const double corners[4][2], Uint8 color, float depth);
	/// Records the outlines round the units' pictures (see noteTestedPictures, drawUnitOutlines).
	void gpuRecordOutlines();
	/// Has the card draw what was recorded and takes the finished pictures back; recording stops.
	bool gpuDrawEffects();
	bool _gpuDepthPending = false; // this frame's depth is still on the card (see gpuNeedDepth)
	// The frame put together on the card (OPENXCOM3D_GPU_PRESENT; see gpuPresent): the picture never comes back as palette
	// colours; what the CPU draws last goes over an empty picture, and the card lays that over its own and gives the frame.
	bool _eyesFull = false;              // VR: this frame's eyes are kept on the card in full colour (see renderStereo)
	int _gpuPresenting = 0;              // this frame: 0 no; 1 yes; 2 beside the usual way, the two compared
	float _gpuFlameGlow = 0.0f;          // ... a burning soldier's flames light the lower part of the picture this strongly (see drawBurning)
	bool _hasCardPicture = false;        // the frame drawn last was put together on the card
	bool _cardOnCard = false;            // ... and left there for the game's window (see cardOnCard): its texture and fence
	unsigned _cardTexture = 0;
	void *_cardFence = nullptr;
	unsigned _cardGeneration = 0;        // the renderer's opening (firstPersonGpuGeneration) what the view keeps of the card's is from
	/// What the view keeps of the card's from before it was opened again (see firstPersonGpuGeneration), forgotten.
	void gpuForgetOldCard();
	std::vector<Uint32> _cardPicture;    // ... it, a 0xFFRRGGBB number a pixel
	std::vector<Uint8> _gpuBeforeLast;   // (the check) the picture before the CPU's last passes
	/// Puts the frame together on the card, once the CPU's last passes are drawn.
	void gpuPresent(Uint8 background = 0);
	/// Before anything drawn after the units and effects reads the depth buffer: has it fetched from the card if it wasn't yet.
	void gpuNeedDepth() { if (_gpuDepthPending) gpuFetchDepth(); }
	void gpuFetchDepth();
	/// The frame's finished depth at one pixel, for a mark that asks about a single spot: the depth buffer's if it is
	/// here, else that one pixel from the card (the rest stays there).
	float gpuDepthAt(int pixelX, int pixelY);
	/// The check of the card's units and effects against the CPU's passes, a pixel at a time.
	void gpuCheckEffects();
	/// The same, with the sprite given piece by piece.
	void drawSprite(const Surface *sprite, int anchorX, int anchorY, const double world[3], double depthBias, int shade, double scale = 1.0,
		SpritePose pose = SpritePose::Standing, const SeeThroughSprite *seeThroughSprite = nullptr);
	/// One step of drawing the items on the floor or the units (a ground shadow, a sprite, a
	/// hitbox's line), recorded first and then replayed on all the view's threads, a band of rows
	/// each (see replayDrawList).
	/// Why: a unit up close covers a good part of the screen, and the units, drawn one by one on
	/// the game's thread, took as long as all the rays on a big screen.
	struct DrawStep
	{
		enum Kind { Sprite, GroundShade, Line, VoxelUnit } kind;
		SpriteDraw sprite;                                                // Sprite (see drawSprite); a VoxelUnit's unit
		size_t voxelFirst = 0, voxelCount = 0;                            // VoxelUnit (see drawVoxelUnit): its splats in _voxelSplats,
		float voxelHalfMax = 0.0f, voxelOpacity = 1.0f;                   // the biggest one's half size, and its opacity (dithered up close)
		float voxelEdges[3][2] = {}, voxelLean[3] = {}, voxelMiddle[2] = {}; // its cubes' three half edges seen straight ahead at a depth of one (pixels), how much deeper each goes, the view's middle
		// ... and, for the card (see gpuRecordBody): its cubes' arrays and where it stands
		const float *bodyRight = nullptr, *bodyAhead = nullptr, *bodyUp = nullptr;
		const Uint8 *bodyColours = nullptr, *bodyParts = nullptr;
		int bodyColourStep = 1;
		size_t bodyCount = 0;
		double bodyFeet[3] = {}, bodyCosine = 1.0, bodySine = 0.0, bodyMeasure = 1.0, bodyFloorCut = 0.0, bodyCeilingCut = 1e9;
		bool bodyItems = true;
		int bodyShade = 0;
		Uint32 voxelIsoKey = 0;                                           // ... 3DIso: when the map draws it (its front tile's unit slot, see isoKeyOf); 0 elsewhere
		Uint16 voxelHitOutline = 0;                                       // ... the hitbox outline drawn round it (its place in _outlineColors + 1; 0 none)
		bool voxelOutline = false;                                        // ... whether the cubes are cut to their outlines (else the boxes round them)
		double centre[3]; double radius; int steps; float density;        // GroundShade (see drawGroundShade)
		double away[2]; double length;                                    // ... stretched away from a light that long (0: a disc)
		double widening = 0.0;                                            // ... how many times its start's width it is at its end (0: a flare's, FlareShadowWidening)
		float from[3], to[3]; Uint8 color; int thickness; float opacity; bool glows; // Line (see drawLine3D)
		int lineIsoLevel = -1;                                            // ... 3DIso: the level of the unit it outlines (see drawLine3D); -1 none
	};
	std::vector<DrawStep> _drawList;    // the steps recorded so far
	std::vector<Surface*> _composedFrames; // the frames composed for the recorded sprites (a unit's or an item's), one each, reused by each stage
	/// The next free composed frame, holding a copy of what's in the sprite buffer (see _composedFrames).
	Surface *keepComposedFrame(int &framesUsed);
	/// Draws the recorded steps on all the view's threads, band by band, and empties the list.
	void replayDrawList();
	/// A voxel of a unit's voxel body on the screen: a cube (its middle, half the box round it, pixels; one over its depth),
	/// its depth and colour.
	struct VoxelSplat { float x, y, halfX, halfY, nearer, depth; Uint8 colour; };
	/// A voxel body the CPU draws, its cubes still to be worked out (see recordVoxelUnit, voxelJobSplats): what they share, and
	/// its step in the draw list.
	struct VoxelJob
	{
		const VoxelUnitModel *body = nullptr;
		const VoxelUnitModel::FallShape *fallen = nullptr;
		const VoxelUnitModel::Coarse *coarse = nullptr;
		const std::vector<Uint8> *bare = nullptr;
		const std::vector<float> *right = nullptr, *ahead = nullptr, *up = nullptr;
		const Uint8 *recolour = nullptr;
		size_t voxels = 0, drawn = 0, step = 0;
		int direction = 0, shade = 0, stride = 1;
		bool level = false, items = true;
		float base[3] = {}, toCamera[3][3] = {}, edgesNow[3][2] = {}, leanNow[3] = {}, eyeAt[3] = {};
		float focal = 0.0f, axisAcross = 0.0f, axisDown = 0.0f, cutBelow = 0.0f, cutAbove = 0.0f;
	};
	/// A job's splats as one thread works them out (see finishVoxelJobs), with its room to sort them.
	struct VoxelJobOutput { std::vector<VoxelSplat> splats, sorted; std::vector<Uint32> rowStarts; float halfMax = 0.0f; };
	std::vector<VoxelJob> _voxelJobs;               // this frame's bodies still to be worked out, in their steps' order
	std::vector<VoxelJobOutput> _voxelJobOutputs;   // ... and what each came to (kept for the next frames' room)
	void voxelJobSplats(const VoxelJob &job, std::vector<VoxelSplat> &splats, float &halfMax) const;
	Surface *floorIndicatorOf(const BattleItem *pileTop) const; // (the mod's own mark on a body out cold, see drawDownedIcons)
	void sortSplatsByRow(std::vector<VoxelSplat> &splats, size_t first, std::vector<Uint32> &rowStarts, std::vector<VoxelSplat> &sorted) const;
	void finishVoxelJobs();
	std::vector<VoxelSplat> _voxelSorted;   // a body's cubes while they are put in their rows' order (see recordVoxelUnit)
	std::vector<Uint32> _voxelRowStarts;    // ... and where each row's begin
	/// Records a unit drawn as its voxel body (setting "Voxel units"): its voxels projected, shaded and sorted by row;
	/// going down, tipped over backwards (fall 0 to 1: lying on its back), with or without the items in hand; a body lying
	/// in a pile pointed at as that pile (and the unconscious unit in it).
	void gpuRecordBody(const DrawStep &step);
	void recordVoxelUnit(const VoxelUnitModel &body, int walkPhase, int facing, int direction, bool level, const double feet[3], double floorCut,
		int shade, double scale, BattleUnit *unit, double fall = 0.0, bool items = true, BattleUnit *lyingBody = nullptr, const Tile *pile = nullptr, double faint = 1.0,
		double ceilingCut = NoCeilingCut, bool charred = false);
	std::map<const BattleUnit*, Uint32> _collapseStarts; // when each unit collapsing (the game's own fall) was first seen so
	std::map<const BattleUnit*, int> _facingsWell;       // the way each unit faced, last seen well (a voxel body going down keeps it)
	/// A unit's body's colours as its mod recolours its sprite now (see bodyRecolour): the table found for a frame of
	/// the battle's animation, and whether it changes anything.
	struct UnitRecolour { int frame = -1; bool changes = false; Uint64 hash = 0; Uint8 table[256]; };
	std::map<const BattleUnit*, UnitRecolour> _unitRecolours;
	std::map<std::pair<const Uint8*, Uint64>, std::vector<Uint8>> _bodiesRecoloured; // a body's cubes' colours through such a table, kept while the table comes round again (see recordVoxelUnit)
	const Uint8 *bodyRecolour(const BattleUnit *unit);
	/// How far a voxel body going down by the game's own fall has come (see drawUnits): 0 to 1, or -1 if it isn't.
	double collapseFall(const BattleUnit *unit, Uint32 now) const;
	/// Draws a recorded voxel body's splats, all of them or those on the screen rows from bandTop up to bandBottom.
	void drawVoxelUnit(const DrawStep &step, int bandTop, int bandBottom);
	VoxelUnits _ownVoxelUnits;          // the units' voxel bodies made so far this battle (a view on its own)
	VoxelUnits *_voxelUnits = &_ownVoxelUnits; // the bodies it draws: its own, or the 3D mode's (see useVoxelUnits)
	std::vector<VoxelSplat> _voxelSplats; // the recorded voxel bodies' splats (see DrawStep::voxelFirst), emptied with the steps
	/// The recorded steps over bands of rows taken from the shared counter (a job for runOnAllThreads).
	void drawListBands();
	/// The height something on the ground at a point stands at in the view: out of the floor slab.
	double standingHeight(const double world[3], const BattleUnit *unit = nullptr) const;
	void clearLiquidSurface();
	/// How far a point is raised out of the solid voxels it's in, up to a number of voxels (0 if it's in the open).
	int riseOutOfSolid(const double world[3], int maxRaise) const;
	/// How steeply the ground in front of something lying at a point rises towards the camera, within its reach.
	double lyingRise(const double world[3], double reach) const;
	/// The underside of the floor slab something standing at a point is on, if a floor is under it (else NoFloorCut).
	double floorUnderside(const double world[3]) const;
	/// The floor over the head of something standing at a point, if the level above has one there (else NoCeilingCut).
	double ceilingAbove(const double world[3]) const;
	/// The ceiling a unit standing at a point is cut off at: ceilingAbove, or none where that would leave too little of it.
	double ceilingOver(const double world[3], const BattleUnit *unit) const;
	/// The same as this view draws it: in 3DIso only where the map draws that floor over the unit (its level shown).
	double shownCeiling(double ceiling) const;
	/// Whether a voxel is filled by the view's terrain (off the map: no).
	bool solidVoxel(int voxelX, int voxelY, int voxelZ) const;
	/// The ground under something lying at a point: the plane through its surface round it, its height there and its slope.
	bool groundPlane(const double world[3], double reach, double &height, double slope[2]) const;
	/// Draws a sprite part way through dissolving into the next animation frame (ordered dither).
	void drawSpriteBlend(const Surface *from, const Surface *to, double blend, int anchorX, int anchorY, const double world[3], double depthBias, int shade, bool mixColours = false);
	/// The box around a sprite frame's pixels.
	const SpriteBox &spriteBox(const Surface *sprite);
	/// Watches the units for hits and kills (flinches, blood, hitmarkers).
	void resetHitFeedback();
	void watchUnits();
	/// Draws the visible units as their sprites, turned to face the camera.
	void drawUnits();
	float unitHitboxOpacity(Uint32 now) const;
	bool hitboxForUnit(const BattleUnit *unit) const;
	/// The units a mirror can show, as the numbers the graphics card takes (setting "Reflections").
	void mirrorUnits(std::vector<Sint32> &numbers) const;
	/// After the frame's sprites: the unit whose picture is where the player points (see getUnitAtPointer).
	void findUnitAtPointer();
	/// Records a soft shadow under a unit, to be drawn with the units (see replayDrawList).
	void recordUnitShadow(const double feet[3], double radius);
	/// A unit's soft shadow from the flare lighting it most, stretched away from it (recorded like recordUnitShadow).
	void recordFlareShadow(const BattleUnit *unit, const double feet[3], double radius);
	/// A unit's shadow from the sun, by day, out of doors (see there).
	void recordSunShadow(const BattleUnit *unit, const double feet[3], double radius);
	/// Records the outline of the voxels the game counts as a unit when it's hit (setting "Hitboxes"), to be drawn with the units.
	void recordHitbox(const BattleUnit *unit, const double feet[3], double floorZ, float opacity);
	/// With "Realistic hitboxes" the hitbox is the unit's picture (setting "Hitboxes"): once the units
	/// are drawn, which outlined unit's tested picture shows on each pixel (its number; 0 none, see
	/// noteTestedPictures) and each row's first and last such pixel; then a line round each (see drawUnitOutlines).
	bool _outlining = false;                 // the units are being drawn with their outlines noted
	std::vector<Uint16> _outlineOwner;       // per pixel (kept all 0 between frames: only the rows' spans are written, and cleared after)
	std::vector<int> _outlineRowLeft, _outlineRowRight; // per row, the first and last pixel an outlined picture shows on (none: the width, -1)
	std::vector<Uint8> _outlineColors;       // this frame's outlined units' colours, their sides'
	float _outlineOpacity = 1.0f;            // how much of the outlines shows (fading in and out with Blink)
	std::vector<float> _outlineDepth;        // per pixel noted, how far ahead the tested picture there is (the depth buffer's measure)
	/// The units outlined this frame: each with its number in _outlineColors + 1, the card the lines from the eye test
	/// for it (see FirstPerson::viewCard) and the screen box its picture may cover.
	struct OutlinedUnit
	{
		const BattleUnit *unit;
		Uint16 outline;
		FirstPerson::SpriteCard card;
		int left, top, right, bottom;
	};
	std::vector<OutlinedUnit> _outlinedUnits;
	/// Setting "Realistic hitboxes": the units drawn smooth (upscaled, up close) the last time, each frame's picture as drawn: the
	/// battle's animation frame, the side seen from, its solid pixels as composed and the smooth version (see smoothPicture).
	struct SmoothPicture
	{
		int animFrame, rotation;
		std::vector<Uint8> pixels;
		const Surface *smooth;
		int factor;
	};
	std::unordered_map<const BattleUnit*, SmoothPicture> _smoothPictures;
	float _testedPictureSlack = 0.5f;        // how much farther than what's drawn there a tested picture may be and still show (see noteTestedPictures)
	/// Notes on the screen where the outlined units' tested pictures show (see drawUnits), for drawUnitOutlines.
	void noteTestedPictures();
	/// The tested pictures over bands of rows taken from the shared counter (a job for runOnAllThreads).
	void testedPictureBands();
	/// Draws the outlines round the units' pictures noted while they were drawn, and clears the notes.
	void drawUnitOutlines();
	/// The outlines over bands of rows taken from the shared counter (a job for runOnAllThreads).
	void outlineBands();
	/// Darkens the ground in a soft disc (all of it, or only the screen rows from bandTop up to bandBottom), or paints it a colour.
	void drawGroundShade(const double centre[3], double radius, int steps, float density, bool mark, int bandTop = 0, int bandBottom = 1 << 30,
		const double *away = nullptr, double length = 0.0, Uint8 paint = 0, double widening = 0.0);
	/// Draws the top item lying on each discovered tile.
	void drawFloorItems();
	/// Whether the cursor crosses this pile on the way to a different tile.
	bool fadePile(const SpriteDraw &draw, const std::vector<Tile*> &tiles) const;
	/// The tiles with something lying on them, in the map's order (see drawFloorItems, drawDownedIcons).
	const std::vector<int> &tilesWithItems();
	std::vector<int> _itemTiles; // (tilesWithItems's)
	/// The discreet map edge (setting): small red dots on the floor along the edge.
	void drawEdgeDots();
	/// Draws smoke and fire on discovered tiles.
	void drawFire();
	/// A frame of the game's smoke made see-through (see softSmokeFrame): UpscaleFactor times bigger, the
	/// colours of its dots and how densely they lie (its opacity) blurred over it.
	struct SoftSmoke
	{
		Surface *colors = nullptr; std::vector<Uint8> opacity; bool smooth = false; // (smooth: an original frame from the upscaler)
		bool checked = false;                            // original frame already sampled this pass
		mutable int atlasAt = -1;                         // where its bytes are in the card's sprite atlas (-1: not yet), for the atlas of
		mutable Uint32 atlasGeneration = 0;               // this generation (see gpuRecordSprite): never looked for again while that lasts
		mutable std::vector<int> runStart;                // each row's runs of coloured pixels, found once (see findRuns): where the
		mutable std::vector<std::pair<int, int>> runs;    // row's runs begin in runs (one more at the end), and the runs themselves
		/// Notes each row's runs of coloured pixels, once.
		void findRuns() const;
		/// Two runs closer than this many pixels make one (the pixels between are drawn, as nothing).
		static constexpr int SmokeRunGapMin = 8;
	};
	std::map<const Surface*, SoftSmoke> _softSmoke;    // the frames made so far
	std::map<const Surface*, SoftSmoke> _stippleSmoke; // the original frames as they are, for the setting "Smoke: Original"
	std::map<std::tuple<const Surface*, const Surface*, int, bool>, SoftSmoke> _softSmokeBlends; // two frames part way into each other (see softSmokeBlend)
	Uint32 _softSmokePalette = 0;                       // the palette they were made for
	/// The see-through smoke changes from one frame into the next in this many steps.
	static constexpr int SmokeBlendSteps = 16;
	/// A frame of the game's smoke made see-through.
	const SoftSmoke &softSmokeFrame(const Surface *frame);
	/// A frame of the game's smoke as it is (its dots, in their own colours), for drawing see-through.
	const SoftSmoke &stippleSmokeFrame(const Surface *frame);
	/// Two see-through smoke frames part way into each other (soft, or the original's dots).
	const SoftSmoke &softSmokeBlend(const Surface *from, const Surface *to, int step, bool original);
	/// Under water, blood clouds in the water instead of lying on the floor (see bloodSmoke).
	bool bloodInWater() const;
	/// Setting "Water warble" (FirstPersonViewScreenEffects.cpp): under the sea, patches of stirred water drifting through the
	/// world bend the picture a little. A patch: where it started in the world (voxels), its drift (voxels a second, across),
	/// its radius (voxels), when it was born and how long it lives (ms), its waves' phases; or when the next is born.
	static constexpr int WaterPatches = 3; // (at most at a time)
	struct WaterPatch { bool alive = false; double at[3] = {}, drift[2] = {}, radius = 0.0; Uint32 born = 0, life = 0, nextBirth = 0; float phase[2] = {}; };
	WaterPatch _waterPatches[WaterPatches];
	const SavedBattleGame *_waterBattle = nullptr; // (the battle the patches are in: another starts them anew)
	Uint32 _waterRandom = 0x2545F491u;              // (their own random numbers: the game's are never touched)
	std::vector<Uint8> _waterCopy;                  // (the pixels under the patches as they were, while they're moved)
	std::vector<float> _waterTables;                // (each patch's rows' and columns' share of the bend)
	/// The patches on the picture now, moved on (born, faded, gone): for each, its middle on the picture and one over its
	/// radius across and down (pixels), and its bend (pixels), wave number and the two waves' phases. How many there are.
	int waterWarble(float place[WaterPatches][4], float wave[WaterPatches][4]);
	/// The patches' own random numbers (xorshift): the game's are never touched.
	Uint32 waterRandom() { _waterRandom ^= _waterRandom << 13; _waterRandom ^= _waterRandom >> 17; _waterRandom ^= _waterRandom << 5; return _waterRandom; }
	/// A patch born somewhere on the picture: round a unit the player sees, or anywhere near; false if no place was found.
	bool bornWaterPatch(WaterPatch &patch, Uint32 now);
	/// The patches' bend laid on the finished picture, on the CPU (the card's: see PresentSource): its palette colours, and its
	/// full colours as the frame has them (3D: the card's, see trueColor; 3DIso: isoFullColours).
	void warpWater(bool iso);
	/// A see-through smoke frame made a cloud of blood: its shape and its light and dark, in a blood's colour.
	const SoftSmoke &bloodSmoke(const SoftSmoke &soft, Uint8 blood, bool vivid = false);
	std::map<std::pair<const SoftSmoke*, int>, SoftSmoke> _bloodSmoke; // the frames made so far, by frame and blood (+256 vivid; soft ones only)
	/// The first of the four smoke frames the map shows for a density of smoke.
	int firstSmokeFrame(int smoke) const;
	/// The colour of the game's smoke (its thickest frames' dots mixed, mostly grey).
	void smokeRgb(float rgb[3]) const;
	/// Draws the smoke on discovered tiles see-through, and its rising wisps (setting "Smoke": Original, Modern).
	void drawSeeThroughSmoke();
	/// Units the game sees and this view's smoke hides, as faint white silhouettes over the smoke (see drawUnits).
	void drawSmokeSilhouettes();
	std::vector<SpriteDraw> _smokeSilhouettes;          // this frame's (see drawUnits), drawn after the smoke
	std::vector<std::unique_ptr<Surface>> _silhouetteFrames; // their white pictures, kept for reuse
	/// One see-through smoke sprite to draw this frame (see drawSeeThroughSmoke).
	struct SmokeDraw { const SoftSmoke *soft; double world[3]; int anchorY; float opacity, cap; double scale; int shade; int top = 0, bottom = 0; double floorCut = NoFloorCut, ceilingCut = NoCeilingCut; int level = -1; }; // (top, bottom: the screen rows it may reach; the cuts: on its own level, see SpriteDraw)
	std::vector<SmokeDraw> _smokeDraws; // this frame's, nearest first
	/// How much nearer than its point a puff of see-through smoke counts for the depth test, in voxels.
	static constexpr double SmokeDepthBias = 2.0;
	/// The see-through smoke leaves out puffs wholly behind what's drawn, by the farthest depth in each block of this many pixels square.
	static constexpr int SmokeCullBlock = 8;
	static constexpr int SmokeCullBands = 4; // rows of SmokeCullBlock blocks a thread takes at a time, finding their farthest depths
	std::vector<float> _smokeCullDepth; // this frame's farthest depth in each block of the view (see cullSmokeDraws)
	/// Leaves out of this frame's see-through smoke the puffs that can't show, and notes the rows each may reach.
	void cullSmokeDraws();
	/// Draws this frame's see-through smoke over bands of rows taken from the shared counter (a job for runOnAllThreads).
	void drawSmokeBands();
	/// Draws the numbered markers over the visible enemies.
	void drawMarkers();
	/// Draws a ring and an arrow round each unit in sight, the way it faces (the key for it held).
	void drawFacing();
	/// Draws icons over the downed units in sight: burning, bleeding, shock, out cold (setting "Downed unit icons").
	void drawDownedIcons();
	const FirstPerson::DamageNumbers *_damageNumbers = nullptr; // setting "Damage numbers": the hits whose numbers rise over the units hit
	/// Draws the numbers rising over the units hit, in the world (setting "Damage numbers").
	void drawDamageNumbers();

	// =====================================================================================
	// Sprite upscaling (option): frames through xBRZ, back to the palette, optionally
	// sharpened; made on a worker thread (the original shows until the bigger one is ready),
	// cached by the frame's pixels, made unshaded so the light is applied afterwards
	// (FirstPersonViewUpscaling.cpp)
	// =====================================================================================

	struct Upscaled { Surface *surface; Uint32 used; };
	std::unordered_map<Uint64, Upscaled> _upscaledSprites; // the upscaled frames made so far, by their pixels
	struct UpscaleJob { Uint64 key; int w, h, factor; bool detail, keepFeatures; std::vector<Uint8> pixels; std::vector<SDL_Color> palette; Uint64 paletteHash; };
	std::thread _upscaleThread;                         // the worker thread (started on first use)
	std::mutex _upscaleMutex;                           // guards the job queue and the finished results
	std::condition_variable _upscaleWake;               // wakes the worker when there's a job (or it should stop)
	std::deque<UpscaleJob> _upscaleJobs;                // frames waiting to be upscaled
	std::unordered_map<Uint64, std::vector<Uint8>> _upscaleDone; // finished results, waiting to be made into surfaces
	std::unordered_set<Uint64> _upscaleQueued;          // frames queued or being made (so none is queued twice)
	bool _upscaleStop = false;                          // tells the worker to finish
	Uint64 _upscalePalette = 0;                         // palette the cache was made for
	Uint32 _upscaleClock = 0;                           // counts uses, so the least recently used frames can be dropped
	Uint32 _upscaleFrameStart = 0;                      // the clock when this frame began: frames used since are never dropped (the units' recorded sprites point at them)

	/// The upscaling worker thread: makes the bigger versions of queued sprite frames.
	void upscaleWorker();
	/// A sprite frame's upscaled version (factor times bigger), or null until it's ready; its key in the cache if asked.
	const Surface *upscaled(const Surface *sprite, int factor, Uint64 *keyOut = nullptr);
	const Surface *upscaledRaw(const Uint8 *pixels, int pitch, int width, int height, int factor, Uint64 *keyOut = nullptr);
	/// A unit's picture drawn smooth (see useSmoothVersion): the cache key of the smooth frame last shown for it, when, at what factor.
	struct SmoothShown { Uint64 key; Uint32 tick; int factor; };
	std::unordered_map<const BattleUnit*, SmoothShown> _smoothShown;
	/// Screen pixels across a sprite pixel at a point (0 behind the camera): upscaled from UpscaleFrom (see upscaleHere).
	double upscaleRatio(const double world[3], double scale) const;
	/// How much bigger units', items' and effects' frames are made for the setting (4, or 6 with "Finest").
	int spriteUpscaleFactor() const;
	/// Is a sprite at this point big enough on screen to be worth upscaling?
	bool upscaleHere(const double world[3], double scale) const;
	/// Draws a sprite, upscaled when it's close.
	void drawSpriteSmooth(const Surface *sprite, int anchorX, int anchorY, const double world[3], double depthBias, int shade, double scale = 1.0,
		SpritePose pose = SpritePose::Standing);
	/// Swaps a sprite to draw for its upscaled version when it's close and that's ready (see drawSpriteSmooth).
	void useSmoothVersion(SpriteDraw &draw, bool holdSmooth = false);

	// =====================================================================================
	// Particles: explosions, fire, smoke, weather, UFO devices, glows (FirstPersonViewEffects.cpp)
	// =====================================================================================

	FirstPersonParticles _particles; // all the particles
	bool _particlesOn = true;        // particles switched on for this view (off for the small helmet-camera view)
	Uint32 _particleLastTick = 0;    // when the particles were last advanced
	std::string _weather;                              // the battle's weather: "rain", "snow", "dust" or none (see chooseSky)
	static constexpr int WeatherIsoMost = 4000;        // 3DIso's weather: at most this many particles (see spawnAmbient)
	std::vector<std::pair<float, float>> _bubbleVents; // sea floor spots bubbles rise from
	std::vector<float> _glowBuffer, _glowScratch;      // quarter resolution glow, blurred into a bloom
	std::vector<float> _glowDepth, _glowDepthScratch;  // the same for the glow's distance (summed, weighted by the glow): how far away the light is
	std::vector<float> _glowHue, _glowHueScratch;      // the shining pixels' colour, red, green, blue and their weight per cell of a grid half as fine, blurred: the glow's own colour (see drawLightHalos)
	std::vector<int> _glowFirstReached, _glowLastReached; // the first and last cell of each row of the glow's grid the glow reached (first > last: none)
	float _glowGain = 0.0f, _glowLuminance[256] = {};   // how strongly the glow brightens this frame; each palette colour's luminance
	std::set<const Explosion*> _seenExplosions;        // explosions already seen (each spawns its particles once)
	struct ExplosionShift { Position at, by; };        // a blast's sprite shown moved (see shiftExplosion): where the game has it, and by how much
	std::unordered_map<const Explosion*, ExplosionShift> _explosionShifts;
	/// Where the view shows a blast's sprite (voxels): where the game has it, or moved (see shiftExplosion).
	Position shownAt(const Explosion *explosion) const;
	FirstPerson::ChainHeldTiles _chainHeld;            // this frame: the tiles a chain of explosions' ripple hasn't passed over yet, as they were (setting "Instant chain explosions")
	std::vector<FirstPerson::ChainFireball> _chainFireballs; // this frame: the chain's fireballs showing
	Uint32 _chainFireballsSeen = 0;                    // the last of its fireball sprites seen (each spawns its particles once)

	/// Is there open sky above this point?
	bool openSky(float x, float y, float z) const;
	/// Under the sea: is this point in open water?
	bool inWater(float x, float y, float z) const;
	/// The colour of the terrain at a point, for debris.
	Uint8 debrisColorAt(const float pos[3]) const;
	/// Spawns particles for what happens in the battle: shots, explosions, fire.
	void spawnBattleEffects(float elapsedSeconds);
	/// Spawns fire, embers, smoke and sparks for new explosions.
	void spawnExplosionEffects();
	/// What one new explosion sprite throws out: the shake, and a big one's scorch, flash, embers and smoke, a small one's sparks.
	void spawnBlastEffects(const float centre[3], bool big, bool miss);
	/// Spawns flames and smoke from burning and smoky tiles near the camera.
	void spawnTileFireAndSmoke(float elapsedSeconds);
	/// Spawns flames on burning units in sight.
	void spawnBurningUnitFlames(float elapsedSeconds);
	/// Setting "Voxel units": a body's breath under the sea and the sparks under a hovering big unit, as particles.
	void spawnBodyEffects(float elapsedSeconds);
	void spawnCorrosion(const float origin[3], int count, bool impact);
	/// Spawns dust motes, fireflies, bubbles and weather around the camera.
	void spawnAmbient(float elapsedSeconds);
	/// Spawns energy and blinking lights around UFO machinery, and motes in lamplight.
	void spawnDevices(float elapsedSeconds);
	/// Bloom: a soft glow around whatever shines.
	void drawLightHalos();
	/// ... its last step, the picture brightened, band by band on all the threads.
	void brightenGlowBands();
	/// Advances the particles and spawns new ones.
	void updateParticles();
	/// Draws the particles, depth-tested.
	void drawParticles();

	// =====================================================================================
	// Shots in flight, beams, impacts and marks (FirstPersonViewShots.cpp)
	// =====================================================================================

	/// How a shot looks in flight, from its damage type (TRAIL_FLYING: an object, see flyingShot).
	enum Trail { TRAIL_NONE, TRAIL_FIRE, TRAIL_SMOKE, TRAIL_BEAM, TRAIL_PLASMA, TRAIL_STUN, TRAIL_ACID, TRAIL_FLYING, TRAIL_CORROSIVE };
	std::set<int> _flyingSprites;      // the projectile pictures of the mod's hand-launched weapons (see flyingShot)
	bool _flyingSpritesFound = false;  // gathered (once a battle)
	const Projectile *_lastProjectile = nullptr; // the shot in flight last frame
	float _lastShotHead[3] = {};                 // where it was drawn
	bool _lastProjectileThrown = false;          // it was a thrown item (no trail, no impact)
	bool _lastThrownBurning = false;             // ...one that burns in flight (embers: see burnsInFlight)
	Uint32 _freeGrenadeEmberTick = 0;            // a burning free grenade's last ember
	Trail _shotTrail = TRAIL_NONE;               // how it looks in flight
	Uint8 _shotTrailColor = 0;                   // its colour
	float _shotCalibre = 1.0f;                   // how big it's drawn (see shotCalibre)
	float _shotTrailOrigin[3] = {};              // where its trail (and a laser's beam) starts
	Uint32 _ownShotTick = 0;                     // when our own last shot left the muzzle
	const RuleItem *_ownShotAmmo = nullptr;      // what it was (the clip may be gone by now)
	// our own shot is drawn leaving the muzzle in hand: the game's path shifted by this offset,
	// which shrinks to nothing at the impact (the game fires from the tile edge, by compass point)
	double _muzzleScreen[2] = {};                 // the weapon in hand's muzzle on the view
	bool _muzzleValid = false;                    // the weapon in hand's muzzle is on the view
	float _shotOffset[3] = {}, _shotFrom[3] = {}; // from the game's start of the path to the muzzle; that start
	float _shotLength = 1.0f;                     // the path's length, in voxels
	// dual wield: the other gun's round (Map::getPartnerProjectile), drawn the same way from the
	// other gun's muzzle
	double _offHandMuzzleScreen[2] = {};
	bool _offHandMuzzleValid = false;                   // the other gun's muzzle is on the view
	const BattleItem *_offHandWeapon = nullptr;         // ...that gun: a round of ours fired from it leaves its muzzle (dual wield taking turns, see beginShot)
	const Projectile *_lastPartnerShot = nullptr;       // the other gun's round in flight last frame
	Uint64 _landedShotsSeen = ~(Uint64)0;               // the map's landed rounds read so far (see landShot); unset till the first frame
	Uint32 _landedShotsReadAt = 0;                      // when they were last read (see LandedShotsCatchUpTime); 0 never
	bool _shotsResumed = false;                         // this frame the view draws again after a pause: what it followed before ended unseen (see followShots)
	float _partnerFrom[3] = {}, _partnerOffset[3] = {}, _partnerHead[3] = {}, _partnerOrigin[3] = {}; // its path's start, the offset to its muzzle, where it's drawn, where its trail starts
	float _partnerLength = 1.0f;                        // its path's length, in voxels
	Trail _partnerTrail = TRAIL_NONE;                   // how it looks in flight
	Uint8 _partnerColor = 0;                            // its colour
	float _partnerCalibre = 1.0f;                       // how big it's drawn
	Uint32 _partnerShotTick = 0;                        // when it left the muzzle
	bool _nextShotOffHand = false;                      // akimbo in turn: the next shot of our own is the other gun's (see beginShot)
	const RuleItem *_partnerShotAmmo = nullptr;         // what it was (the clip may be gone by now)
	// under fire: shots whizzing past, where they come from
	Position _nearMissBearing; // reverse of local travel, not the side used to pan sound
	Uint32 _nearMissTick = 0;
	double _nearMissDirection[2] = {}; // which way it passed (x, y in the world)
	bool _nearMissDone = true;         // this shot already whizzed past
	bool _shotIsEnemy = false;         // the shot in flight is an enemy's
	double _enemyShotFrom[3] = {};     // where it came from
	Uint32 _enemyShotEnd = 0;          // when it ended
	// window glass breaking (see breakGlassAt): the last break heard, for the mode's sound
	Uint32 _glassBreakTick = 0;        // when (0 never)
	float _glassBreakAt[3] = {};       // where, in voxels
	float _glassBreakLoudness = 0.0f;  // how loud, 0..1 (by its distance)
	struct Beam { float from[3], to[3]; Uint32 start; Uint8 color; float calibre; };
	std::vector<Beam> _beams;                          // laser beams fading out
	struct Decal { float pos[3]; Uint8 size, depth; }; // bullet holes and scorch marks on surfaces
	std::vector<Decal> _decals;                        // the marks left so far
	struct Scorch { float pos[3]; float radius; };     // blackened ground around explosions
	std::vector<Scorch> _scorches;                     // the blackened patches so far
	struct FrameClock { int frame; Uint32 since, length; };
	std::map<const Explosion*, FrameClock> _explosionClocks; // when each explosion last changed frame, and how long frames last
	// thrown items fly as voxel models of their inventory pictures (FirstPersonVoxelModel.h), one
	// per kind of item, made the first time one flies, tumbling end over end
	struct ItemModel { std::vector<VoxelFace> faces; float middle[2]; }; // middle: of the picture's opaque pixels
	std::unordered_map<const RuleItem*, ItemModel> _itemModels;
	Surface *_itemPicture = nullptr; // scratch surface an item's inventory picture is drawn on
	Uint32 _thrownStart = 0;         // when the thrown item in flight left the hand

	/// Follows the game's shot in flight: its start, flight and end.
	void followShots();
	/// The game's projectile still in flight: none once it has landed while the rest of its shot flies on.
	Projectile *flyingProjectile() const;
	/// The last shot has ended: impact, beam, when an enemy shot ended.
	void finishShot();
	/// A round the map noted landing: the end of the one followed, or a round never seen at all.
	void landShot(const LandedShot &shot);
	/// Our own round that landed unseen: drawn from its gun's muzzle, and the gun's flash and kick.
	void ownRoundLeft(const LandedShot &shot, Trail trail, float from[3]);
	/// Emits a gas weapon's bubbles; true also with effects off, to suppress its fire fallback.
	bool spawnMuzzleBubbles(const RuleItem *weapon, const float origin[3], const float direction[3]);
	/// A new shot has left: its start, look, muzzle flash and kick.
	void beginShot(Projectile *projectile);
	/// The shot moved on: its trail grows, and it may whizz past the eye.
	void advanceShot(Projectile *projectile);
	/// Draws the flying projectile (or thrown item) and the explosions.
	void drawProjectilesAndExplosions();
	/// Draws the fireballs of a chain of explosions rippling through (setting "Instant chain explosions").
	void drawChainFireballs();
	/// The voxel model of an item's kind, made from its inventory picture the first time.
	const ItemModel &itemModel(BattleItem *item);
	/// Draws a thrown item in flight as its voxel model, tumbling (at a voxel, flying from another); false if it has none.
	bool drawThrownItem(const Position &current, const Position &before, BattleItem *item, Uint32 thrownStart);
	BattleItem *_freeGrenade = nullptr; // Doom free grenades: one flying by the 3D view's own throw (see setFreeGrenade)
	float _freeGrenadePos[3] = {}, _freeGrenadeVelocity[3] = {}; // where it was and how fast it flew (voxels, voxels a second; z true) at...
	Uint32 _freeGrenadeTick = 0, _freeGrenadeStart = 0;          // ...this moment; and when it left the hand
	/// Draws that grenade where it is now (moved on from where it was last set).
	void drawFreeGrenade();
	/// Fills a convex four-sided shape on the view at one depth, behind what's nearer.
	void fillQuadAtDepth(const double corners[4][2], Uint8 color, float depth);
	/// How a shot looks in flight, from its ammo's damage type, and how big (by its weapon and power).
	void trailFor(const BattleItem *ammo, const BattleItem *weapon, Trail &trail, Uint8 &color, float &calibre);
	void trailFor(const RuleItem *ammo, const RuleItem *weapon, Trail &trail, Uint8 &color, float &calibre);
	/// Spawns what a shot leaves behind along the bit of its path it flew this frame.
	void spawnTrailSegment(const float from[3], const float to[3]);
	/// Where the shot in flight is drawn: the game's position, our own shot's eased from the muzzle.
	void shotHead(const Projectile *projectile, float out[3]) const;
	/// Spawns sparks, debris and a mark where a shot ended (on the surface the view shows there).
	void spawnShotImpact(const float head[3], const float from[3], Trail trail);
	/// Draws the head of a shot in flight, and the streak behind it.
	void drawShotDot(const float head[3], const float origin[3], Trail trail, Uint8 color, float calibre);
	/// Draws a laser beam (solid, or fading out), thicker for heavier weapons and up close.
	void drawBeam(const float from[3], const float to[3], Uint8 color, float calibre, float opacity);
	/// Dual wield: the other gun's round, from its own muzzle.
	void spawnPartnerEffects();
	/// Draws laser beams fading out.
	void drawBeams();
	/// Draws a shotgun's pellets in flight, each a short streak (setting "Shotgun pellets in flight").
	void drawPellets();
	std::vector<Position> _trajectory; // the path a throw or shot aimed now would take (setTrajectory)
	TrajectoryLook _trajectoryLook = TRAJECTORY_ARC; // and how it's drawn
	bool _trajectoryLeft = false; // Preview side when there is no visible weapon in hand.
	std::vector<Position> _otherTrajectory; // dual wield: the other gun's (setOtherTrajectory)
	TrajectoryLook _otherTrajectoryLook = TRAJECTORY_ARC;
	/// Draws that path, and the other gun's, each from its own weapon.
	void drawTrajectory(TrajectoryPass pass);
	/// Draws one path, a straight one from a muzzle on the view: dashes fading out along it, and a mark where it ends.
	void drawTrajectoryPath(const std::vector<Position> &path, TrajectoryLook look, const double muzzleScreen[2], bool muzzleValid, bool left, TrajectoryPass pass);
	// Setting "Blast radius": the ring round where an aimed explosive goes off (see setBlastRing), and drawing it.
	struct BlastRing
	{
		bool on = false;
		Position tile;       // the tile the blast spreads from (from its middle, as the game spreads it: see TileEngine::explode)
		float radius = 0.0f; // how far it reaches in the open, in voxels from that middle
		int damage = 0;      // its damage's kind (ItemDamageType), for the colour
	} _blastRing;
	void drawBlastRing(bool asNightLight);
	/// ... as a bubble (setting "Blast radius": Bubble): its rim, faint bands inside it, and where it meets what stands there.
	void drawBlastBubble(const float centre[3], float radius, float floorTop, Uint8 colour, int thickness, bool isoPicture, bool asNightLight);
	/// ... whether a point is in what is there, as the bubble sees it.
	bool blastFilled(const float at[3]);
	/// The bubble's lines where it meets floors, walls and units (see drawBlastBubble): pairs of points, voxels, six floats a
	/// line; for the blast's tile and reach they were worked out for, and when.
	std::vector<float> _blastContacts;
	std::vector<float> _blastContactsBelow;               // ...those of its lower half, under the floor it stands on (faint)
	Position _blastContactsTile = Position(-1, -1, -1);
	float _blastContactsRadius = -1.0f;
	Uint32 _blastContactsAt = 0;
	static constexpr float BlastDomeHeight = 0.8f;        // ...how high it stands, of its reach across (as the view shows it: see drawBlastBubble)
	static constexpr float BlastDomeUnder = 1.0f;         // ...how far under the floor it stands on its rim still goes (voxels)
	static constexpr float BlastDomeFloorBand = 5.0f;     // ...how high over the floor's drawn top its lines are left to the ring (voxels)
	static constexpr float BlastBubbleSamples = 48.0f;    // ...its radius over the spacing of the points it is tested at (voxels), within:
	static constexpr float BlastBubbleSpacingLeast = 1.0f, BlastBubbleSpacingMost = 3.0f;
	static constexpr Uint32 BlastContactsAge = 1000;       // ...how long (ms) its lines are kept before they are worked out again (doors, units)
	static constexpr float BlastContactLift = 0.75f;      // ...how far its lines stand off what it meets (voxels)
	static constexpr int BlastBubbleBands = 1;            // ...the faint bands inside its rim, each this many degrees further in, this opaque:
	static constexpr float BlastBubbleBandDegrees = 6.0f;
	static constexpr float BlastBubbleBandOpacity[BlastBubbleBands] = { 0.4f };
	static constexpr float BlastRingLift = 0.5f;          // ...how far over the floor it lies (voxels), as 3DIso's cursor does
	static constexpr float BlastRingSegmentVoxels = 6.0f; // ...about how long each straight piece of it is (voxels)
	static constexpr int BlastRingSegmentsLeast = 24, BlastRingSegmentsMost = 128; // ...and how many pieces it has, at least and at most
	static constexpr int BlastRingPixels = 2;             // ...how thick it is in 3D (pixels; 3DIso: as thick as its cursor's lines)
	static constexpr float BlastRingHiddenOpacity = 0.35f; // ...3DIso: the part behind what stands there, faint (as its cursor's)
	/// Draws a line in the world, depth-tested (all of it, or only the screen rows from bandTop up to bandBottom),
	/// a set number of pixels thick, or as thick as worldWidth voxels look where it is (at most thickness); glowing, or plain.
	void drawLine3D(const float from[3], const float to[3], Uint8 color, int thickness, float opacity, float worldWidth = 0.0f, int bandTop = 0, int bandBottom = 1 << 30, bool glows = true,
		bool overEverything = false, bool mark = false, int isoLevel = -1);
	/// Leaves a bullet hole or scorch mark.
	void addDecal(const float pos[3], int size, int darkness);
	/// Setting "Gore": a drop of a burst's blood met a wall, a floor or a ceiling there: it stains it (see drawDecals).
	void addGore(const float pos[3], Uint8 color, float radius, int face = -1, bool unseen = false);
	void unseenAftermath(const BattleUnit *unit, const Tile *tile, bool soft, bool lying);
	void floorResidue(const Tile *tile, int size, Uint8 color, float radius, int drops = 0);
	/// The screen rectangle round a shade on the ground.
	bool groundShadeBox(const double centre[3], double reach, double endX, double endY, int &left, int &top, int &right, int &bottom) const;
	/// Draws the bullet holes, scorch marks and blackened ground.
	void drawDecals();
	bool waterHit(const Hit &hit, float directionZ) const;
	int waterTileAt(const float point[3]) const;
	void settleDrop(FirstPersonParticles::Particle &drop, const float at[3], int face, int &cloudBudget);
	/// Setting "Blood trails": draws the blood the wounded left on the floors.
	void drawBlood();
	/// Spawns chunks and dust from a destroyed tile part.
	void spawnDebris(const Position &tilePosition, int part, const MapData *destroyedMapData);
	/// Breaks the glass in a tile part's window openings, if still whole (see breakGlassAt); true if it did.
	bool breakOpeningGlass(Tile *tile, int part, const float hit[3], const float way[3], bool effects);
	/// Spawns a pane of glass's shards as it breaks, and notes it heard; false if it had no glass (or was too far).
	bool spawnGlassShards(const Position &tilePosition, const VoxelModel *model, bool withOpening, bool withPane, const float hit[3], const float way[3], float force);
	/// Notes glass breaking, for its sound (see getGlassBreakTick).
	void noteGlassBreak(const float at[3]);

	// =====================================================================================
	// Tactical flares (FirstPersonViewFlares.cpp)
	// =====================================================================================

	struct Flare { float pos[3], vel[3]; float age; bool resting; };
	std::vector<Flare> _flares; // tactical flares, burning for a minute
	/// A flare's light in this frame: where its flame is, how far it has burnt down (fade) and
	/// its flicker. The same for every pixel of a frame, so it's worked out once a frame
	/// (prepareFlareLights) instead of once for every pixel the flare lights.
	struct FlareLight { float pos[3]; float fade, flicker; };
	std::vector<FlareLight> _flareLights; // this frame's light of each flare, in the order of _flares

	/// Flies, bounces and burns the tactical flares.
	void updateFlares(float elapsedSeconds);
	/// Works out each flare's light for this frame, before the rays use it.
	void prepareFlareLights();
	/// How much a point is lit by the flares (0..1).
	float flareLight(const float point[3], const float normal[3], bool shadows) const;
	/// One flare's light this frame at a distance from it, before the surface's facing (0..1).
	float flarePower(const FlareLight &flare, float distance) const;
	/// Draws the flares' red-hot glow.
	void drawFlares();

	// =====================================================================================
	// Effects on the screen itself (FirstPersonViewScreenEffects.cpp, and the colour wash
	// at the end of draw)
	// =====================================================================================

	float _tintAmount = 0.0f;   // colour wash 0..1 (see _tintKind)
	int _tintKind = 0;          // which wash setTint asked for
	float _tintRedShare = 0.0f; // share of the washed pixels washed red instead (berserk's white, a zombie's green)
	float _vignette = 0.0f;     // red at the screen edges (badly hurt), 0..1
	float _controlHaze = 0.0f;  // purple at the screen edges (a unit under our mind control), 0..1
	float _staticAmount = 0.0f; // TV static
	FeedCut _feedCut = FeedLive; // a camera blown apart: its picture held, or none (see setFeedCut)
	bool _staticSpells = false; // a camera's feed: its static comes in spells (see updateStaticSpell)
	Uint32 _staticSpellFrom = 0, _staticSpellUntil = 0, _staticSpellNextAt = 0; // the spell going on (until 0: none), the next one's start
	Uint32 _staticSpellRise = 0, _staticSpellFall = 0; // how long it takes to rise to its peak and to fall back, ms
	Uint32 _staticSpellTick = 0;                        // the last frame's time (the spells' clock stops while hidden)
	float _staticSpellPeak = 0.0f;                      // its strongest, the share of pixels
	Uint32 _staticSeed = 1;     // random seed for the static
	// a digital feed's bad signal (setSignalGlitches): now and then, for a moment, a few patches
	// of the picture in coarse blocks, a few squares of the decoder's green, the picture frozen,
	// or (a bad signal only) torn: bands of it slid sideways
	enum GlitchKind { GLITCH_NONE, GLITCH_BLOCKS, GLITCH_GREEN, GLITCH_FREEZE, GLITCH_TEAR };
	struct GlitchPatch { int x, y, width, height; bool green; }; // in blocks (see glitchBlock); a tear's band: x its slide, y and height its rows, in pixels
	int _signalGlitches = 0;                       // this view is a camera's feed: how bad its signal is (0 none, 1, 2)
	Uint32 _glitchSeed = 0x2545F491u;              // random seed for the glitches and static spells (mixed with the time made, see the constructor)
	Uint32 _glitchNextAt = 0;                      // when the next glitch starts (SDL ticks)
	Uint32 _glitchUntil = 0;                       // when the one going on ends
	GlitchKind _glitchKind = GLITCH_NONE;          // the one going on
	const BattleUnit *_glitchFrozenUnit = nullptr; // a freeze holds this soldier's picture (it ends if the camera moves on)
	Uint32 _lastDrawTick = 0;                      // when the view last drew (or held) a picture
	std::vector<GlitchPatch> _glitchPatches;       // the patches of the one going on
	// on fire: a sheet of flame up from the bottom of the view (heat rising and cooling cell by
	// cell, in blocks of the 320x200 view's pixels) and embers drifting up out of it
	std::vector<Uint8> _flameHeat;
	int _flameGridWidth = 0, _flameGridHeight = 0; // the flame sheet's size, in cells
	bool _flamesLit = false;                       // some heat left (burning, or dying down)
	float _flameStepTimer = 0.0f;                  // time towards the next step of the flames
	Uint32 _flameSeed = 1;                         // random seed for the flames
	struct Ember { float x, y, vx, vy, age, life, phase; };
	std::vector<Ember> _embers;  // embers drifting up out of the flames
	float _burningAmount = 0.0f; // how fiercely (0 none .. 1)
	float _flameBurst = 0.0f;    // a burst of it, dying down
	float _emberDebt = 0.0f;     // the part of an ember still to spawn
	Uint32 _flameLastTick = 0;   // when the flames were last advanced
	// hit: where it came from, and blood on the view
	double _hurtDirection[2] = {};    // direction of the last hit, in the world
	Uint32 _hurtStart = 0;            // when the last hit's arc started
	bool _hurtDirectionKnown = false; // the last hit came from somewhere known
	struct Splat { float x, y, r; };
	std::vector<Splat> _bloodSplats; // blood drops on the view
	/// Setting "Blood on the lens": a burst's blood on the view (see burstPieces, drawHurt), where it landed (shares of the
	/// view; its radius of the width), how fast it runs down (view heights a second, 0: it stays), when and for how long
	/// (ms), and its colours (inside, rim).
	struct LensDrop { float x, y, r, speed; Uint32 start, life; Uint8 inner, rim; };
	std::vector<LensDrop> _lensDrops;
	/// Setting "Blood on the lens": blood close before the eye spatters the view (a burst's, a close kill's, a shotgun's).
	void spatterLens(const float middle[3], Uint8 splashColor, float share);
	/// A blood's colour for its clouds and the lens: its middle colour, brighter.
	Uint8 splashColorOf(const std::vector<Uint8> &blood) const;
	std::unordered_map<const BattleUnit*, int> _pelletHits; // (the units hit this frame, and how many hits wounded each: a shotgun's pellets, see noteHit)
	bool _burstLookedThrough = false; // the burst being made is of the one looked through (see obliterateUnit): no blood on the lens
	Uint32 _bloodStart = 0;          // when it splattered
	float _bloodAmount = 0.0f;       // how much (it fades)
	Uint32 _bloodSeed = 12345;       // random seed for the drops

	/// Washes the finished picture: night vision, colour wash, static, red edges.
	void applyScreenWash();
	/// The screen wash over bands of rows taken from the shared counter (a job for runOnAllThreads).
	void washBands();
	/// The bad signal's block size in pixels: coarser on a bigger picture (4 on the card's camera,
	/// 8 on the soldier cam at the original battlescape scale).
	int glitchBlock() const { return std::clamp(getWidth() / 28, 4, 16); }
	/// Moves the bad signal on (starts and ends glitches); true while the picture is frozen.
	bool updateSignalGlitches();
	/// A camera's feed's spells of TV static, moved on to now: sets the static's amount.
	void updateStaticSpell();
	/// Is the camera's signal bad (the hardest missions, inside a UFO)?
	bool badSignal() const;
	/// Draws the glitch going on over the finished picture: blocky patches, green squares.
	void applySignalGlitches();

	// =====================================================================================
	// UFOs (an option, on by default): steady hulls whose lights glow and pulse gently, a
	// coloured pool of light around each UFO, and an aura of drifting motes
	// (FirstPersonViewUfo.cpp)
	// =====================================================================================
	/// A UFO part's steady 3D-only model, made from its original frames: the first frame's
	/// shape and colours, with the voxels that light up in any frame marked as lights (in their
	/// brightest colour), the hidden sides coloured from the hull only, and each voxel's open
	/// faces for smooth shading.
	struct UfoModel
	{
		VoxelModel model;           // what the rays see (its lit and exposed point at the arrays below)
		Uint16 lit[24][16];         // [z][y], bit x: a light
		Uint8 exposed[24][16][16];  // [z][y][x]: open faces, bit per face (+x -x +y -y +z -z)
	};
	/// One UFO on the map: its tiles, its size, and its light's colours.
	struct UfoSpot
	{
		std::vector<int> tiles;      // its tiles (indexes into the map)
		std::vector<int> lifts;      // its tiles with a grav lift floor, for their beams of light
		std::vector<float> liftBottoms; // for each lift: the height its beam starts at (the floor below it), in voxels
		float centre[2];             // the middle of its footprint, in world voxels (x, y)
		float half[2];               // half its footprint's size across x and y, in voxels
		float bottom, top;           // the heights of its lowest and highest tile's floor and roof, in voxels
		bool seen;                   // one of its tiles has been seen (or debug mode): its light and aura show
		bool colorsChosen;           // its light colours have been picked for the current palette
		Uint8 tint[2][256];          // each palette colour in its inner and its outer light colour
		static constexpr int SoftTintSteps = 12; // the even tint's strengths (twelfths of the inner light)
		Uint8 softTint[SoftTintSteps][256]; // each palette colour with 1..12 twelfths of the inner light mixed in (on the UFO itself, see shade)
		Uint8 moteColor[3];          // the aura's colours: inner light, outer light, a white-hot spark
		int hullUnderside = -1;      // the colour its floors over the outside show from below (see hullUndersideOf): -1 not chosen yet, 0 none
	};
	std::unordered_map<const MapData*, UfoModel> _ufoModels; // by MapData: UFO parts' steady models (built by the view that owns the models)
	std::unordered_map<const MapData*, UfoModel> _craftTwinModels; // by MapData: our craft's part as its mirror image in the craft's copied half shows it, where that is carved more (see craftCarves)
	std::vector<UfoSpot> _ufos;          // the UFOs on the map
	std::vector<Uint8> _ufoOfTile;       // per tile: which UFO's light reaches it (its index + 1), 0 none
	std::vector<Uint8> _ufoPhaseOfTile;  // per tile of a UFO: its lights' pulse phase (bits 0-3, by its angle round the UFO), UFO tile and outer skin marks
	std::vector<Uint8> _ufoPartsOfTile;  // per tile: which of its parts are of a UFO's data sets (bit 1 << part): the metal of setting "Metallic surfaces"
	std::vector<Uint8> _ufoGlowOfTile;   // per tile: how brightly its UFO's light falls there (0..255 at the tile's middle)
	bool _ufoLightsOn = false;           // the option is on and the map has UFOs (this frame)
	float _ufoPulse[2][16] = {};         // this frame's shade of a UFO light: [small light, big panel][phase]
	float _ufoBreath = 1.0f;             // this frame's strength of the UFOs' pools of light (they breathe slowly)
	float _ufoFaceShade[64] = {};        // this frame's face shade for each set of open faces (smooth hull shading), -1 none
	float _ufoRoofedFaceShade[64] = {};  // ...the same under a roof or in the sun's shadow (the indoor rule, see updateColors)
	Uint32 _ufoPaletteHash = 0;          // the palette the UFOs' light colours were picked for
	std::set<std::string> _ufoDataSets;     // the map data sets UFOs are built from (less the ones nearly every terrain uses)
	std::set<std::string> _ufoOnlyDataSets; // of those, the ones no ordinary terrain uses (a UFO's hull)
	std::set<std::string> _hullUfoDataSets; // the sets of the UFOs with a hull of their own, a set no ordinary terrain uses (the metal, see findUfos)
	std::set<std::string> _craftDataSets;   // the map data sets X-COM's craft are built from (less those, and the ones nearly every terrain uses)
	/// Lists the map data sets UFOs are built from (_ufoDataSets, _ufoOnlyDataSets).
	void collectUfoDataSets();
	/// Finds the UFOs on the map and builds their parts' steady models.
	void findUfos();
	/// Builds a UFO part's steady model from its original frames.
	void buildUfoModel(const MapData *mapData, const float outward[2], UfoModel &ufoModel, const std::vector<bool> *carve = nullptr);
	/// Our own craft's parts carved to what the art shows of them, from the map's side and across the craft's mirror line:
	/// per part, the voxels it loses [0], and those its mirror image in the craft's copied half loses [1] (empty: the same).
	std::unordered_map<const MapData*, std::array<std::vector<bool>, 2>> craftCarves();
	/// colorHiddenSides for a model changed after it was built (a craft part carved, see buildUfoModel).
	static void colorModelHiddenSides(VoxelModel &model, const Surface *sprite);
	/// Picks a UFO's light colours from its lights, and makes its tint tables.
	void chooseUfoColors(UfoSpot &ufo);
	/// This frame's UFO lights: which UFOs have been seen, the pulse, the smooth shading.
	void updateUfos();
	/// Spawns the motes drifting around the UFOs in sight.
	void spawnUfoAura(float elapsedSeconds);
	/// A lift on the map (a floor the game lets units float up through), for its beam of light (setting "Lift beams").
	struct LiftSpot
	{
		int tile;            // the lift's tile
		float bottom, top;   // the beam: from the floor below the lift up to the level above it, in voxels
		Uint8 colors[2];     // the pad's own colours: its commonest, and its brightest (the sparks)
		bool colorsChosen;   // ... picked (once the palette is known)
	};
	std::vector<LiftSpot> _lifts;
	/// Finds the map's lifts, once per battle (after the UFOs).
	void findLifts();
	/// Spawns the beams of the lifts in sight.
	void spawnLiftBeams(float elapsedSeconds);
	/// Draws the flames rising up the view while the soldier burns.
	void drawBurning();
	/// Draws the arc towards where a hit came from, and blood on the view.
	void drawHurt();
};

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
