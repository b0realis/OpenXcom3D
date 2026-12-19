#pragma once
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
 * FirstPersonGpu.h: the 3D view's rays on the graphics card.
 *
 * The CPU renderer walks one ray per pixel through the voxel world (castRay, in
 * FirstPersonViewRayWalk.h). This does the same walk in a fragment shader: the frame's tile
 * snapshot and the voxel models go up to the card as plain buffers, the shader is castRay and
 * traceTile line for line, and what each ray met comes back. The CPU renderer stays the
 * reference: whatever this draws is checked against it, pixel by pixel.
 *
 * It keeps a thread of its own with a hidden OpenGL context (GpuContext), so it never touches
 * the game's display, whichever way that draws.
 */
#include <SDL.h>
#include <memory>
#include <string>
#include <functional>
#include <vector>
#include "FirstPersonView.h"

namespace OpenXcom
{

class FirstPersonGpu;
/// The one renderer on the graphics card, once it is open and ready (see FirstPersonViewGpu.cpp); null before, and where there is none.
FirstPersonGpu *readyFirstPersonGpu();
/// The game is ending: closes the renderer while the driver is still whole, or ends the program at once while the driver
/// is still building its programs (see FirstPerson::closeGpu).
void closeFirstPersonGpu();

class FirstPersonGpu
{
public:
	/// A wall whose hidden face takes another wall's paint (FirstPersonView::WallPaint).
	struct WallPaint
	{
		const FirstPersonView::VoxelModel *wall, *donor;
		bool donorWest, openEnd;
		Uint8 kind, paintGroup;
		int donorTile;   // a display's show across the room (FirstPersonView::WallPaint::donorTile): the frame its tile shows; -1 a still donor
		Uint8 donorPart;
	};
	/// A craft's mirror (FirstPersonView::Mirror), its rows where the view keeps them.
	struct Mirror
	{
		int lo[3], size[3], sum[2];
		bool symmetric[2];
		bool ownCraft = false; // one of our own crafts (sent as symmetric 2: see sendMirrors)
		Uint8 hull = 0;        // ...its hull colour, along an axis it doesn't mirror (sent as 3 | hull << 8, its rows the far skin's)
		const int *start[2];
		const Sint16 *pos[2], *outer[2];
		size_t startCount[2], posCount[2], outerCount[2];
	};
	/// What one frame's rays need: the world as the CPU's rays see it, and the camera.
	struct Frame
	{
		const FirstPersonView::TileView *tiles;   // the tile snapshot, one per tile
		const std::vector<int> *changedTiles = nullptr; // ... the tiles read anew since the view's last snapshot, in order (see snapshotTiles): only those can differ from its last frame's; null: any
		const void *tilesOf = nullptr;            // ... the view whose snapshot it is
		const Uint8 *tileFlags;                   // the byte per tile the walk reads first
		const FirstPersonView::DoorSwing *swings; // the doors swinging this frame
		int swingCount;
		int size[3];                              // the map's size in tiles
		float maxDistance;                        // how far rays go, in voxels
		int isoTurned = 0;                        // 3DIso (research), turned or not: see uIsoTurned
		int ortho = 0;                            // 3DIso: parallel rays (see uOrtho), from around this point, that far back
		float orthoCentre[3] = {}, orthoSpan = 0.0f;
		float clipBottom = 0.0f;                  // 3DIso: the lowest level shown's floor (voxels)
		float cutFade = 0.0f;                     // 3DIso's flight: see uCutFade
		float unknownDark = 0.0f;                 // 3DIso's flight: see uUnknownDark
		float distanceShare = 1.0f;               // ...see uDistanceShare
		float clipTop = 0.0f;                     // 3DIso's flight (research): rays from an eye outside the map start where they enter it under this height; 0: never
		float clipSoftness = 0.0f;                // 3DIso: that height dithered by so much while it slides (see uClipSoftness)
		// 3DIso's original art, painted on the card (research; see FirstPersonView::IsoCardArt and paintIso in the shader).
		bool isoArt = false;                      // the pixels not in our 3D art are the painter's
		float isoVoxelShare = 1.0f;               // ... our 3D art's share of the pixels (dithered), the rest the art's
		const std::vector<Uint8> *isoArtBytes = nullptr;   // the store's frames
		const std::vector<Uint32> *isoArtInfo = nullptr;   // ... its slots
		const std::vector<Uint32> *isoArtTiles = nullptr;  // this frame's table
		Uint32 isoArtGeneration = 0;              // the store's number: another, and it is sent again whole
		int isoMapWhole[2] = {};                  // the map's pixel (less its offset) at the middle of the view's first: whole pixels near the view's middle,
		float isoMapPart[2] = {}, isoMapStep = 1.0f, isoMapStepY = 1.0f; // ... the rest, and a view pixel in map pixels across and down
		int isoMapOffset[2] = {};                 // the map's offset (whole pixels)
		int isoViewLevel = 0, isoLowLevel = 0;    // the levels shown
		int isoNightVision = 0;                   // the map's night vision colour (0: off)
		int isoSmooth = 0;                        // the smooth frames' factor (0: the frames as they are)
		float isoSmoothShare = 0.0f;              // ...the share of pixels showing them (dissolving in and out)
		int isoLight = 0;                         // 1 the extra "smooth light", 2 "true colour" (into the full colour picture)
		int isoColourLights = 0;                  // 3DIso on the map's slant, the extra "coloured light": how many of colorLights (in the palette's picture too)
		float eye[3], forward[3], right[3], up[3];
		float halfPlaneWidth, halfPlaneHeight;    // the image plane one voxel in front of the eye
		float eyeAxis[2], eyeFocal;               // an eye's picture (VR), off centre: where its view axis meets it, in pixels, and its pixels per unit of the image plane (0: the view's own, by the half plane)
		float fovea[2];                           // setting "VR foveation", an eye's picture only: full detail out to [0] of its half width from the view axis, a ray for 2 x 2 pixels to [1], for 4 x 4 beyond; [0] 0: off
		int width, height, pixelSize;             // the view in pixels, and how many pixels a ray colours each way
		int ditherShift[2] = { 0, 0 };            // where the dither pattern starts, in rays (3DIso: carried along as it scrolls, see DitherShift)
		int goggles = 0;                          // night vision's colour group + 1 (0: off): the world's colours are the goggles' (see FirstPersonView::updateColors)
		float rayScale = 1.0f;                    // setting "Render scale": the blocks a ray colours each way (1: a ray a block; 2: a quarter of the rays), magnified on the card
		float ghostScale;                         // setting "Ghost opacity" (see renderRows)
		bool seeThroughCrops;                     // setting "See-through crops"
		// The scene the shading reads (see FirstPersonView::shadeHit and colorOutsideMap).
		const FirstPersonView::SceneColors *colors; // this frame's palette colours and light
		const Uint8 *roofed;                      // a byte per tile: a roof over it (FirstPersonView::indoorsAt)
		const Uint8 *topLining;                   // optional palette colour per column on the top boundary
		const Uint8 *waterAtEdge;                 // a byte per tile of a level: the water reaches the map's edge there; null for none
		const FirstPersonView::VoxelModel *groundModel, *waterModel; // the ground and the water beyond the map (null: none)
		const FirstPersonView::VoxelModel *hullModel; // a ship at sea: its hull's wall (null: none; see FirstPersonView::chooseGround)
		int hullAcross;                           // ... its face along x (0) or y (1)
		Uint8 waterColors[3], rockBase;
		int sky;                                  // FirstPersonView::Sky
		bool enclosed;
		int surfaceLevel;
		float waveSteps[18];
		float animationBlend;
		float sightView, sightMod;                // the game's sight ranges, in voxels (the tile engine's, the mod's)
		int fogOfWar, unseenTerrain, haze;        // the settings
		bool shadows, smoothLighting, discreetEdge;
		// The finer picture (settings, all off: the picture is the CPU's). See FirstPersonGpuShaders.h.
		int samples;                              // rays a pixel, blended: 1, 2 or 4 (setting "Supersampling")
		bool softShadows, allLightShadows, ambientOcclusion; // settings "Soft sun shadows", "Shadows from every light", "Ambient occlusion"
		bool lightMaps = true;                    // the lights' shadows from their shadow maps (see updateLightMaps); off: their rays (the self-check's plain picture, the CPU's ray for ray)
		const SDL_Color *palette;                 // the view's palette: what the samples' colours blend to (null: no blending)
		float colorLights[16][8];                 // setting "Coloured lights": each light's place (voxels), its reach, its colour (0..1 each) and strength
		int colorLightCount;                      // ... how many this frame (0: none, or the setting off)
		bool colorLightsOn;                       // ... the setting is on (the program for them is built ahead of the first light)
		bool reflections;                         // setting "Reflections" (in full colour): the sea and still water mirror the sky and what stands by them, window glass what is in front of it, a UFO's metal (setting "Metallic surfaces") its surroundings
		bool liquidScreens;                       // setting "Liquid screens" (with Reflections): the alien entertainment panels' screens mirror as still water standing on end
		bool lightShafts, shaftSmoke;             // setting "Light shafts": this frame has light in smoke or water to show (in full colour); there is smoke on the map
		bool lightShaftsOn = false;               // ... the setting is on for this view (where the kinds of frame are one program, see kindsInOneProgram: built into it)
		float shaftAir;                           // ... how much of the light a voxel of clear water throws towards the eye (0 above the sea)
		bool shaftSmokeNear = false;              // ... some of the smoke lies within the shafts' reach of the eye (else the rays find no light in the air on land)
		bool smoothLight;                         // setting "Smooth light": the full-colour picture blends where the palette's dithers
		float relief;                             // setting "Surface relief": how far a step of one shade's brightness in a face's drawing tilts it (0: off)
		int metal;                                // setting "Metallic surfaces": 0 off, 1 a UFO's parts glint, 2 and mirror faintly (with the reflections)
		float lamps[16][4];                       // the lamps nearby: position, strength
		int lampCount;
		int flashlight;                           // 0 off, 1 the shoulder flashlight, 2 the dynamic one
		float flashlightPos[3], forwardInVoxels[3];
		float flares[8][4], flareFlicker[8];      // the flares' lights: position, fade; flicker
		int flareCount;
		float muzzleFlashLight, muzzleFlashPos[3];
		// UFO lights (the option), crafts' mirrored sides and the wall paint (setting).
		const Uint8 *ufoOfTile, *ufoPhaseOfTile;  // a byte per tile each, or null
		const Uint8 *ufoPartsOfTile;              // a byte per tile: which of its parts are a UFO's (bit 1 << part), or null
		bool ufoLightsOn;
		float ufoPulse[32], ufoBreath, ufoFaceShade[64], ufoRoofedFaceShade[64];
		const std::vector<FirstPersonView::UfoSpot> *ufos = nullptr; // in the same order as the IDs in ufoOfTile
		Uint8 black[256];                         // each palette colour: all but black (see FirstPersonView::mirroredColor)
		int wallPaint;                            // the setting
		const Uint16 *wallPaintOf;                // two per tile (west wall, north wall): 1 + the paint's index, or null
		const WallPaint *wallPaints;
		int wallPaintCount;
		const Sint16 *mirrorOfTile;               // per tile: its craft's mirror, -1 none; or null
		const Mirror *mirrors;
		int mirrorCount;
		const Sint32 *mirrorUnits;                // setting "Reflections": the units a mirror shows (see FirstPersonView::mirrorUnits), or null
		int mirrorUnitNumbers;                    // how many numbers that is
	};
	/// What a ray met, as it comes back from the card (four numbers a ray).
	struct RayResult
	{
		Uint32 tile;  // the tile hit
		Uint32 bits;  // part (0..3, 7 a swinging door) | (axis + 1) << 4 | ghost << 8 | glass << 9 | emissive << 10 | how it ended (RayEnd) << 12 | the raw colour met << 16
		Uint32 voxel; // x | y << 8 | z << 16, in the tile
		float distance; // along the ray, to the hit or to where it left the map
	};
	/// Where a frame's picture goes: the view's own buffers, a ray's block of pixels filled as the CPU's rays fill it.
	struct Output
	{
		Uint8 *color;        // palette colours, rows from the top
		int colorPitch;      // bytes from one row of them to the next
		float *depth;        // how far along the view axis, width x height
		Uint8 *glow;         // low two bits: 1 where the pixel shines, 3 a UFO's light. Bit 2: water. Width x height
		RayResult *results;  // what each ray met (a ray each, not a pixel), for the check against the CPU's; null: not asked
		Uint32 *trueColor;   // the picture in full colour, a pixel each (0x00RRGGBB), width x height, rows from the top; null: not asked (setting "True colour")
		bool perRay;         // the buffers hold a ray each (the blocks' columns x rows), not a pixel each: nothing is spread over blocks
		int keep = 0;        // 1: nothing is read back, the pictures stay on the card for drawEffects, which fills these buffers when it is done; 2: read back as ever, and kept for it too (its check against the CPU's passes)
		Uint32 *isoResults = nullptr; // 3DIso (research), in place of results: a number a pixel, what its picture needs of them (see ISO_RESULTS in the shader)
		int *renderedScale = nullptr; // F7: actual ray grid as a percentage of the view, after checking upscaler support
		bool deferRead = false;  // the card set to it, not waited for: the pictures are read back by finishRays (3DIso: its frame started before the CPU's map and HUD, see FirstPersonView::startCardFrame)
		const std::function<void(int, const std::function<void(int, int)> &)> *bands = nullptr; // where given: work over the pictures' rows in bands on the view's threads (copying a deferred frame's pictures, see readPacked)
		const std::function<bool(int, int, const Uint32 *)> *isoKeys = nullptr; // where given with isoResults: a deferred frame's findings handed over band by band (its rows, the whole picture's findings) once the band's colours and depths are in, not copied into isoResults where it takes them (true; see readPacked)
	};
	/// The frame's units and effects for the card: what the CPU's passes after the rays would draw, as primitives in
	/// their drawing order (see FirstPersonViewGpuEffects.cpp, which records them, and EffectsSource, which draws them).
	struct Effects
	{
		// Sprite and opacity offsets travel to the shader as floats. Four-byte alignment
		// keeps all starts exact up to 64 MiB, even for an unusually busy single frame.
		static constexpr size_t AtlasAlignment = 4;
		static constexpr size_t AtlasLimit = AtlasAlignment * (1u << 24);
		static constexpr size_t atlasSpan(size_t bytes)
		{
			return (bytes + AtlasAlignment - 1) & ~(AtlasAlignment - 1);
		}
		static const int Texels = 10;  // a primitive: this many texels of four floats
		static const int Bin = 32;     // the screen in squares of this many pixels: each has the list of the primitives that may touch it
		static const Uint32 WholeBin = 0x80000000u; // ... a number in a bin's list with this added: the primitive's box covers all of the bin
		enum Kind { Sprite = 1, GroundShade, Decal, Line, Dot, Disc, Quad, VoxelBody };
		/// A unit's voxel body (setting "Voxel units"; FirstPersonView::recordVoxelUnit): its cubes, which the card draws
		/// itself ahead of the primitives (sent up once for each body's shape, found again by where they are and what
		/// they hold), and where the body stands this frame. Its primitive (kind VoxelBody) lays it in at its turn: texel 0
		/// is the kind, flags (2 for a unit), its hitbox outline's number (0: none) and that outline's colour.
		struct Body
		{
			const float *right, *ahead, *up; // each cube's place from the middle of the feet, in the body's own measure
			const Uint8 *colours;            // each cube's palette colour: the first of colourStep bytes
			int colourStep;
			const Uint8 *parts;              // each cube's part (VoxelUnitModel::Part), or null: none is an item's
			size_t count;                    // how many cubes
			int number;                      // its primitive's number
			float feet[3];                   // the middle of its feet from the eye, in voxels
			float cosine, sine;              // the way it faces
			float measure;                   // voxels to one of its own measures (its size, and half for a fine body)
			float floorCut;                  // nothing of it below this height, from the eye
			float ceilCut = 1e9f;            // nor at or above this one (the floor over its head)
			bool items;                      // with the items in its hands
			bool cubes;                      // the cubes cut to their outlines (else the squares round them)
			float edges[3][2], lean[3], middle[2]; // a cube's half edges on the screen at a depth of one, how much deeper each goes, and the view's middle
			int shade;                       // the shade of the light on it
			float opacity;                   // how much of it shows (dithered)
		};
		std::vector<Body> bodies;
		bool bodyOutlines = false;     // some body has a hitbox's outline (drawn in the second go, as the pictures' are)
		static const int OutlineTexels = 7; // an outlined picture's record (see outlineAt)
		std::vector<float> prims;      // the primitives (and after them the outlined pictures' records, if any)
		int primCount = 0;             // how many primitives
		const std::vector<Uint8> *bytes = nullptr; // the sprites' pixels and opacity maps, where the primitives say: kept from frame to frame, only added to,
		Uint32 bytesGeneration = 0;    // ... until they are begun anew (another number here): what the card has of them stays good till then
		std::vector<Uint32> bins;      // per bin (and one more) where its list starts in here; then the lists: a primitive's number each, in order
		int binColumns = 0, binRows = 0;
		// The outlines round the units' pictures (settings "Hitboxes" with "Realistic hitboxes"), if the frame has them: drawn
		// after the primitives before outlineAt, in a second go from the first one's pictures (an outline looks at the pixels beside it).
		int outlineAt = -1;            // the number of the first primitive after them; -1: none
		int outlineCount = 0;          // the outlined pictures: a record each after the primitives in prims (see FirstPersonView::gpuRecordOutlines)
		float outlineOpacity = 1.0f, outlineSlack = 0.0f;
		bool outlineGlows = false;
		float forward[3], right[3], up[3], levelRight[3], levelUp[3], level[2]; // the camera in true proportions (FirstPersonView::updateBasis)
		float eyeZ, focal;             // the eye's height, in voxels; the focal length, in pixels
		float axis[2];                 // where the view axis meets the picture, in pixels (its middle; an eye's picture in VR is off centre)
		int width = 0, height = 0;     // the view, in pixels
		int ditherShift[2] = { 0, 0 }; // where the dither pattern starts, in pixels (3DIso: carried along as it scrolls, see DitherShift)
		const Uint8 *seeThrough = nullptr; // a colour over another, by level: FirstPersonView::_seeThroughTables
		Uint32 paletteHash = 0;        // the palette they, and the two below, were made for (sent again when it changes)
		// The bloom after them (FirstPersonView::drawLightHalos).
		bool halos = false;            // drawn on the card too
		float glowGain = 0.0f;         // how strongly the glow brightens
		float maxDistance = 0.0f;      // the view's reach, in voxels (something shining in the sky counts as that far)
		const SDL_Color *palette = nullptr; // the view's palette
		const Uint8 *nearestRgb = nullptr;  // the palette colour nearest each 15-bit colour (FirstPersonView::_nearestRgb)
		// The screen wash after that (FirstPersonView::applyScreenWash), if any of it is on.
		bool wash = false;
		int nightVision = 0;           // the night vision's colour group + 1 (0: off)
		bool ownColours = false;       // ... futuristic: units', bodies' and items' pixels keep their colours
		float tintAmount = 0.0f, tintRedShare = 0.0f;
		int tintKind = 0;              // the colour wash's table: 0 red, 1 blue, 2 orange, 3 white, 4 green
		float staticAmount = 0.0f;
		Uint32 staticSeed = 0;
		Uint8 greys[4] = {};
		float vignette = 0.0f, controlHaze = 0.0f;
		const Uint8 *tints[6] = {};    // the tint tables: red, blue, orange, white, green, purple (256 colours each)
		// What comes back beside the picture (the colour always; each of these only if asked).
		bool readColor = true;         // the finished colour, into Output::color (not when the frame is put together on the card: see present)
		bool readDepth = false;        // the depth, into Output::depth (else on demand: readEffectsDepth)
		bool readGlow = false;         // the glow (1, 3; 32: the pixel keeps its own colours under night vision; 64: see-through smoke lies over it), into Output::glow
		Uint8 *rayColors = nullptr;    // the palette colour each pixel had from its ray, before anything was drawn over it (for the full-colour picture)
		Uint32 *notes = nullptr;       // four numbers a pixel: the unit veil left, own colours | smoke veil << 1, 1 + the last solid sprite's number, reserved; null: not asked
		int patch[4] = {};             // ... or only those of a patch of the view (left, top, width, height; none wide: no patch), row by row from its top:
		Uint32 *patchNotes = nullptr;  // what the player points at is read from the notes round the pointer
		int *patchLateAt = nullptr;    // set: the patch comes back a frame late (the game's thread needn't wait for the card to finish the
		                               // frame): patchNotes gets the last frame's patch, and this its left, top, width, height (width 0: none)
	};
	/// The frame as shown, put together on the card after the units and effects (see present): for a display fed
	/// straight from the card (a headset's), nothing of the picture need come back at all.
	struct Present
	{
		int width = 0, height = 0;     // the view, in pixels
		int ditherShift[2] = { 0, 0 }; // where the dither pattern starts, in pixels (3DIso: carried along as it scrolls, see DitherShift)
		const Uint8 *overlay = nullptr; // what the CPU drew last, over an empty picture: palette colours, 0 where nothing; rows from the top
		int overlayPitch = 0;          // ... bytes from one row to the next
		Uint8 background = 0;          // palette colour for empty world pixels (3DIso); 0: keep the usual picture
		bool full = false;             // in full colour (setting "True colour"): the rays' own where a pixel still has its ray's colour
		bool shafts = false;           // ... with light in the air this frame (setting "Light shafts"): laid on see-through smoke
		const SDL_Color *palette = nullptr;
		Uint32 paletteHash = 0;
		float flameGlow = 0.0f;        // a burning soldier's flames light the lower part of the view this strongly (0: none)
		const Uint8 *flameTint = nullptr; // ... each colour in that light (256)
		Uint32 *pixels = nullptr;      // where the frame goes, a 0xFFRRGGBB number a pixel, rows from the top; null: it stays on the card (see presentedTexture)
		static constexpr int Warps = 3; // setting "Water warble": at most this many patches of stirred water bend the picture (FirstPersonView::WaterPatches)
		int warps = 0;                 // ... this frame's (0: none); each one's middle (pixels) and one over its half width and height, and its bend
		float warpPlace[Warps][4] = {}, warpWave[Warps][4] = {}; // ... (pixels), waves' number (radians a pixel) and two phases (see FirstPersonView::waterWarble)
	};
	/// An eye's picture finished on the card and left there, for a headset's display on a context that shares the
	/// renderer's textures (VR on the Meta Quest; see FirstPersonView::presentEyesOnCard): the last drawEffects' picture
	/// for a view of this size, the CPU's last marks over it, then the weapon in hand, each of its pixels where the
	/// scene isn't nearer; through the palette, the bottom row first (as a layer's picture is uploaded); and beside it
	/// the eye's depth as the headset takes it (0 at the near plane, 1 at the far one and beyond).
	struct EyeFrame
	{
		int width = 0, height = 0;         // the eye's picture, in pixels
		int slot = 0, eye = 0;             // which of the three pairs kept (one being made, one ready, one shown), and which eye of it
		const Uint8 *marks = nullptr;      // what the CPU drew over everything after the card's passes, over an empty picture: palette colours, 0 where nothing
		int marksPitch = 0;                // ... bytes from one row to the next
		int marksBox[4] = {};              // ... the part of the picture that holds anything: left, top, one past the right, one past the bottom (empty: nothing); only that part is sent up
		const Uint8 *held = nullptr;       // the weapon in hand, its laser and the crosshair, over an empty picture of their own
		int heldPitch = 0;
		const float *heldTest = nullptr;   // ... the depth each of those pixels was drawn at (0: over everything; below 0: that far, with a voxel to spare); width floats a row
		const float *heldDepth = nullptr;  // ... the depth they wrote (infinite where none); with depthWhole the eye's whole finished depth
		int box[4] = {};                   // the part of the picture they are in: left, top, one past the right, one past the bottom (empty: none)
		bool depthWhole = false;           // the scene's depth was fetched for a mark: the weapon is among the marks, tested on the CPU
		bool full = false, shafts = false; // in full colour (setting "True colour"), with light in the air this frame: as Present has them
		const SDL_Color *palette = nullptr;
		Uint32 paletteHash = 0;
		float flameGlow = 0.0f;            // a burning soldier's flames light the lower part of the view (see Present)
		const Uint8 *flameTint = nullptr;
		float depthToMetres = 0.0f, nearMetres = 0.0f, farMetres = 0.0f; // the depth: voxels to metres, and the headset's near and far planes
		Uint32 *pixels = nullptr;          // (the check) the finished picture read back: R, G, B, A a byte each in memory, the bottom row first; null: not asked
		float *depth = nullptr;            // (the check) the finished depth read back, the bottom row first; null: not asked
		unsigned colorTexture = 0, depthTexture = 0; // set: the OpenGL textures (RGBA8, R32F) the eye's picture and depth are in
	};
	/// Where a frame's time went, in milliseconds.
	struct Timing
	{
		double upload = 0.0, draw = 0.0, read = 0.0;
	};

	/// Opens the renderer on a graphics card (by number, where there are several). Null where it can't be had.
	static std::unique_ptr<FirstPersonGpu> open(int device);
	/// Opens it on the first graphics card that isn't a software one. Null where there is none.
	static std::unique_ptr<FirstPersonGpu> openAny();
	/// The card getting ready: begun, for the settings (prebuild's extras), and how far it has got (0 to 99; -1 nothing to tell).
	static void beginProgress(int extras, bool opening = true);
	/// The kinds of frame (a coloured light in it, light in the air) in one program, switched frame by frame (each its own
	/// with OPENXCOM3D_GPU_KINDS=split, to compare).
	static bool kindsInOneProgram();
	static int openingProgress();
	~FirstPersonGpu();
	/// The graphics card's name.
	const std::string &name() const;
	/// Mesa's shader compiler on a driver whose own one, ACO, built our programs wrong (Linux: see FirstPersonGpu.cpp,
	/// State::settleCompiler). The options keep a verdict for the card and its driver (Options::fpsCardCompiler: "ACO|",
	/// "LLVM|" or "NOLLVM|", then the card's name without its compiler and the kernel's version: ACO drew right; it didn't,
	/// LLVM is used; it didn't and this Mesa has no LLVM). The main thread notes it before the card opens, and whether the
	/// card is opened again with LLVM (the self-check found ACO wrong); before the game's window opens, a verdict of LLVM asks
	/// Mesa for it (AMD_DEBUG), so the window's screen, whose share group the card joins, has it too.
	static void noteCompilerVerdict(const std::string &verdict, bool llvm);
	static void beforeWindow();
	/// The card's compiler as it opened.
	struct Compiler
	{
		std::string key;     // the card's name as the verdict has it (empty: no such driver, or OPENXCOM3D_GPU_KEEP_ACO)
		bool onTrial = false; // ACO, not found wrong: what the self-check finds wrong opens the card again with LLVM
		bool kept = false;   // a verdict found as it opened, to keep in the options ...
		std::string verdict; // ... this one (empty: none, for a driver that no longer needs one)
	};
	const Compiler &compiler() const;
	/// Builds ahead the programs that have the coloured lights (1), the reflections (2), the light shafts (8), the surface relief (16) and the metal (128) in
	/// them, and those for a pixel's later rays (4, "Supersampling"), for the settings that are on: else the first frame that needs one
	/// waits while the driver builds it.
	void prebuild(int extras);
	/// The game is ending: a prebuild going on stops after the program the driver is building now (any thread may say so).
	static void stopBuilding();
	/// Forgets every model sent up so far (a new battle: the view builds its models anew).
	void forgetModels();
	/// Casts the frame's rays, a ray for each block of pixelSize x pixelSize pixels, and fills the picture.
	/// @param timing If not null, the card is waited for after each step and the times are noted (slower).
	/// @return False if the card failed (the caller keeps to the CPU).
	bool castRays(const Frame &frame, const Output &output, Timing *timing);
	/// The same for a frame read later (Output::deferRead, 3DIso's started ahead), sent on its way: the renderer's thread
	/// draws it while the game goes on (the frame and what it points to left as they are until finishRays, which waits for it).
	bool castRaysAhead(const Frame &frame, const Output &output);
	/// The pictures of a frame cast with Output::deferRead, read back now (the card waited for, if it isn't done).
	bool finishRays(Timing *timing);
	/// A frame cast with Output::deferRead forgotten, unread: its view is going, or starting another.
	void dropPendingRead();
	/// Draws the frame's units and effects over the rays' pictures kept on the card (castRays with Output::keep), and
	/// reads the finished pictures back into the view's buffers.
	/// @return False if the card failed (the caller keeps to the CPU from now on).
	bool drawEffects(const Effects &effects, const Output &output, Timing *timing);
	/// Puts the frame together on the card from the pictures the last drawEffects for a view of this size left there.
	bool present(const Present &frame);
	/// The OpenGL texture (RGBA8, rows from the top) the last present for a view of this size drew into; 0: none. For a
	/// display on the renderer's own context to show without reading anything back.
	unsigned presentedTexture(int width, int height);
	/// Finishes an eye's picture on the card and leaves it there (see EyeFrame). False if the card failed.
	bool presentEye(EyeFrame &frame);
	/// After both eyes of a pair (presentEye): a fence the display's thread waits on before it reads the pair's textures
	/// (an OpenGL sync object, shared as the textures are; it lasts until the same slot's next pair). Null: none.
	void *eyeFence(int slot);
	/// Whether the renderer's context shares its textures with the game's other contexts (see shareContext).
	bool sharesContext() const;
	/// The display can use shared GL textures or a local macOS IOSurface.
	bool canPresentDirect() const;
	/// Wait for the worker to publish the frame where GL fences cannot be shared.
	void waitForPresentation();
	/// The context whose share group the renderer's context joins where the system has one for us (Android's EGL: the
	/// VR shell's context joins it too, and so reads the eyes' textures; made the first time either asks, never
	/// current anywhere, kept for the game's life); null elsewhere, or if it can't be made. An EGLContext.
	static void *shareContext();
	/// Linux: the game window's EGL display, context and config (the engine's OpenGL output, where it draws through EGL),
	/// noted on the main thread before the card opens (noteWindowContext); the card then opens in its share group, and a
	/// frame put together stays on the card for the window to show (see Present::pixels, takePresentFence). All null
	/// where there is none (software output; GLX; OPENXCOM3D_GPU_DIRECT=0).
	struct WindowContext { void *display = nullptr, *context = nullptr; int config = 0; };
	static void noteWindowContext();
	static WindowContext windowContext();
	/// Whether the context the game's window draws with now is still the one noted (a display made anew has another: the
	/// card's frames are no longer in its share group).
	static bool windowContextCurrent();
	/// The fence after the last frame put together that stays on the card (null: none): the window waits for it before it
	/// shows the frame. Taken once.
	void *takePresentFence();
	/// The window has drawn the frame: its fence, which the next frame put together waits for before it draws over it.
	void frameShown(void *fence);
	/// The depth of the units and effects last drawn for a view of this size, read back after all (see Effects::readDepth).
	bool readEffectsDepth(int width, int height, float *depth);
	/// One pixel of that depth (the column and the row from the top): for a mark that asks about a single spot, so the
	/// whole picture need not come back (and, for VR's eyes, need not go up again: see FirstPersonView::gpuDepthAt).
	bool readEffectsDepthAt(int width, int height, int pixelX, int pixelY, float &depth);

private:
	FirstPersonGpu();
	struct State;
	std::unique_ptr<State> _state;
};

}
