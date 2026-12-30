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
 * FirstPersonGpuShaders.h: the GPU renderer's shaders (GLSL 3.30), as text.
 *
 * They are the CPU renderer's own functions, line for line, under the same names:
 *  - WalkSource: castRay, traceTile, traceSwing (FirstPersonViewRayWalk.h);
 *  - ShadeSource: shadeHit, lightAt, shadowed, colorOutsideMap, skyColor and what they call
 *    (FirstPersonViewRayCasting.cpp), and main, which is renderRows' loop body.
 * Read the C++ for the why; change one, change the other. The numbers both share (the
 * constants of FirstPersonViewShared.h) are written into the shader from the C++ ones when it
 * is built (see FirstPersonGpu.cpp, shaderConstants), never typed twice.
 * Only FirstPersonGpu.cpp includes this.
 */

namespace OpenXcom
{

namespace
{

const char *const VertexSource = R"(
// One triangle over the whole picture.
void main()
{
	vec2 corner = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

// The first surfaces: every tile's solid voxels (any part's, window glass too: everything a ray's walk can stop at or look
// at, see traceTile) as the faces they show, each mask's made once (FirstPersonGpu.cpp, maskFaces), drawn for every tile
// that has that mask; a swinging door's tile as a whole block. The card keeps the nearest per pixel: what the rays need to
// start just before it (see shadeRay). The view as the rays have it: a point's depth and its place across and up come from
// the camera's axes (uToDepth, uToAcross, uToUp: the inverse of forward, right, up), then as shadeRay's planeU and planeV.
const char *const FirstSurfaceVertexSource = R"(
layout(location = 0) in ivec4 aCorner; // a face's corner in its tile, voxels
layout(location = 1) in ivec4 aTile;   // the tile: x, y, level
uniform vec3 uBase;                    // the eye; in 3DIso (uOrthoPrime) the middle of the view
uniform vec3 uToDepth, uToAcross, uToUp;
uniform int uOrthoPrime;
uniform float uSpan;                   // 3DIso: the view's half planes times this are its half width and height
uniform vec2 uHalf;                    // the image plane's half width and height
uniform vec2 uViewPixels;              // the view as the rays' program has it (uViewSize)
uniform float uPixels;                 // pixels a ray (uPixelSize)
uniform vec2 uTarget;                  // the rays' picture, a pixel a ray
out float vDepth;
out float vHeight;
void main()
{
	vec3 voxel = vec3(aTile.xyz * ivec3(16, 16, 24) + aCorner.xyz);
	vec3 apart = voxel - uBase;
	apart.z *= ZScale;
	float depth = dot(uToDepth, apart), across = dot(uToAcross, apart), up = dot(uToUp, apart);
	// (as clip space wants it: times w, the depth with an eye, 1 in 3DIso)
	float w = uOrthoPrime != 0 ? 1.0 : depth;
	if (uOrthoPrime != 0) { across /= uSpan; up /= uSpan; }
	float column = (across / uHalf.x + w) * uViewPixels.x * 0.5 / uPixels, row = (w - up / uHalf.y) * uViewPixels.y * 0.5 / uPixels;
	const float near = 0.05, far = 8192.0;
	float z = uOrthoPrime != 0 ? depth / 16384.0 : depth * (far + near) / (far - near) - 2.0 * far * near / (far - near);
	gl_Position = vec4(column * 2.0 / uTarget.x - w, row * 2.0 / uTarget.y - w, z, w);
	vDepth = uOrthoPrime != 0 ? depth + uSpan : depth; // (as the rays' depth: from the eye 3DIso's rays have, uOrthoSpan back)
	vHeight = voxel.z;
}
)";

const char *const FirstSurfaceSource = R"(
in float vDepth;
in float vHeight;
uniform float uCutTop;                 // 3DIso: nothing above this is walked (uClipTop), 0 none
layout(location = 0) out float outFirst;
void main()
{
	if (uCutTop > 0.0 && vHeight > uCutTop + 0.5) discard;
	outFirst = vDepth;
}
)";

const char *const HeaderSource = R"(
uniform usamplerBuffer uTileFlags;  // a byte per tile: FirstPersonView::TileFlag bits and the top
uniform usamplerBuffer uTiles;      // four texels per tile (see FirstPersonGpu.cpp, encodeTiles)
uniform usamplerBuffer uModelColor; // 6144 bytes per model: [z][y][x]
uniform usamplerBuffer uModelBits;  // 4 x 384 rows per model: glass, lookOnly, clear, lit; [z][y], bit x
uniform usamplerBuffer uModelInfo;  // a texel per model: flags (and, in the high half, the colour groups of its still water), its ghost's number, glowMinZ | ceiling | min z | pulseKind
uniform usamplerBuffer uModelSides; // 1024 bytes per model: plan [y][x], east [z][y], south [z][x]
uniform usamplerBuffer uSolid;      // 384 rows per solid mask: [z][y], bit x
uniform usamplerBuffer uModelExposed; // 6144 bytes per steady UFO model: each voxel's open faces (the model's info says which block)
uniform usamplerBuffer uWallPaints; // a texel per wall paint: the wall's model, the donor's, flags, the wall's min x | min y << 8
uniform isamplerBuffer uMirrors;    // the crafts' mirrors: sixteen numbers each, then their rows (see FirstPersonGpu.cpp, encodeMirrors)
uniform usamplerBuffer uTables;     // rows of 256 bytes: the haze steps, the tints, the scene's colours (see FirstPersonGpu.cpp, encodeTables); then uBlend's bytes
uniform int uBlendAt;               // ... where those begin: the rays' programs read the palette there, a texture fewer (a Mac's program reads 16 at most)
uint blendByte(int index) { return texelFetch(uTables, uBlendAt + index).r; }
uniform samplerBuffer uWaveSine;    // the waves' sine table
uniform usamplerBuffer uBlend;      // the palette (768 bytes: red, green, blue of each colour), then the palette colour nearest each colour of a 32 x 32 x 32 cube

uniform ivec3 uSize;         // the map in tiles
uniform float uMaxDistance;  // how far rays go, in voxels
uniform float uClipSoftness; // 3DIso (research): uClipTop dithered by so much while the cut slides to another level (a floor passed dissolves)
uniform float uClipTop;      // 3DIso's flight (research): rays from an eye outside the map start where they enter it under this height; 0: never
uniform int uIsoTurned;      // 3DIso (research), turned or not: past the map black, and what the squad hasn't found, as on the map
uniform int uOrtho;          // 3DIso (research): parallel rays, each from its own place on a plane uOrthoSpan in front of uOrthoCentre's
uniform vec3 uOrthoCentre;   // ...the point the view's middle shows (voxels)
uniform float uOrthoSpan;    // ...how far back the eye it stands for is (its depths measured from there), true proportions
uniform float uClipBottom;   // 3DIso (research): rays clipped under this height too (the lowest level shown)
uniform float uDistanceShare; // 3DIso's flight (research): the share of the distance's darkening and haze, rising from 0 (1 otherwise)
uniform float uUnknownDark;  // 3DIso's flight (research): the share of unexplored tiles black (dithered)
uniform float uCutFade;      // 3DIso's flight (research): the share of pixels drawn without the cut (dithered: the ceiling fading in)
uniform vec3 uEye, uForward, uRight, uUp;
uniform vec2 uHalfPlane;     // the image plane's half-width and half-height
uniform vec3 uEyePlane;      // an eye's picture (VR): where its view axis meets it (x, y: pixels) and its pixels per unit of the image plane (z); z 0: the view's own, centred
uniform ivec2 uViewSize;     // the view in pixels
uniform int uPixelSize;      // pixels a ray colours each way
uniform int uGoggles;        // night vision's colour group + 1 (0: off): the colours are the goggles' own
// The first surfaces (see FirstSurfaceSource): where in each pixel's ray the nearest thing a ray could meet lies, as the
// depth the rays give (along the view axis); a pixel's ray starts there. uPrimeOn 0: not this frame, each ray walks from the eye.
// (FIRST_SURFACES, WALKED: on a card with room for three more textures in a program: see FirstPersonGpu.cpp, extraSamplers)
#ifdef FIRST_SURFACES
uniform sampler2D uPrimeDepth;
uniform int uPrimeOn;
#endif
// The walk pass's findings (see putHit, walkedHit): uWalked 1, this frame's pixels' rays were walked by it, each takes its own.
#ifdef WALKED
uniform usampler2D uWalkedHit;
uniform int uWalked;
#endif
// The light passes and the shading after them (PASSES): the light pass finds the share of the sun's rays blocked (the sun
// map first, see sunMapSays) and the crease; the lamp pass answers the other shadow tests the shading makes (shadowed: the
// lamps, the flashlight, the flares, the coloured lights), in the order it makes them, a bit each (at most 64); the shading
// takes the share, the crease and the answers in that same order, and walks no ray at all (see FirstPersonGpu.cpp, lightFirst). Each pass is
// the shading with only its own tests in it (the other's answered no, which changes nothing it tests): the compiler leaves
// the rest out, and a card runs it with few registers.
#if defined(LIGHT_PASS) || defined(LAMP_PASS) || defined(PASSES)
uvec2 sunAnswers = uvec2(0u), lampAnswers = uvec2(0u);
int sunTests = 0, lampTests = 0;
float creaseFound = -1.0, sunBlockedFound = -1.0;
bool answered(uvec2 answers, int test) { return test < 64 && (((test < 32 ? answers.x >> uint(test) : answers.y >> uint(test - 32)) & 1u) != 0u); }
void answer(inout uvec2 answers, int test, bool blocked)
{
	if (test < 32) answers.x |= uint(blocked) << uint(test);
	else if (test < 64) answers.y |= uint(blocked) << uint(test - 32);
}
#endif
#ifdef PASSES
uniform usampler2D uLight;
uniform int uLampsPassed;   // 0: no lamp pass this frame (nothing it would test: no lamp, flashlight, flare or coloured light)
#endif
#ifdef LATER_RAYS
// For a pixel's second and further rays (setting "Supersampling"): the first ray's pictures. Where the first rays
// show nothing to smooth (see main), the later ones aren't cast.
uniform usampler2D uFirstColor;
uniform sampler2D uFirstDepth, uFirstTrue;
const float FlatContrast = 26.0 / 255.0; // a pixel within this of all its neighbours, a colour channel each, has nothing to smooth (two shades of a dither are nearer than this; the next voxel's colour mostly isn't)
const float NearContrast = 64.0 / 255.0; // the same where a voxel covers several pixels: there its neighbours' colours are the texture drawn large, not shimmer, and only a strong line between two of them is worth more rays
#endif
uniform vec2 uFovea;         // an eye's picture in VR, setting "VR foveation": out to x of its half width from the view axis a ray a pixel, to y one for 2 x 2, beyond one for 4 x 4; x 0: off
uniform int uFoveaCoarse;    // "VR foveation" cast in three goes (see FirstPersonGpu.cpp, castFoveaLayers): this go's picture has a pixel for each block of this many pixels each way of the eye's picture (1, 2 or 4); 0: not that way
uniform vec2 uRayOffset;     // where in its pixel the ray goes, from the middle (0, 0: the CPU's ray; else one of several, setting "Supersampling")
uniform float uGhostScale;
uniform int uSeeThroughCrops;
uniform vec4 uSwingA[16];    // a swinging door: hinge x, y, direction x, y
uniform vec4 uSwingB[16];    // ... z0, z1, its model's number, 1 if it was a west wall
#ifdef ISO_RESULTS
// 3DIso's original art (research), the map's painter on the card (see paintIso).
uniform usamplerBuffer uIsoArt;    // four numbers a frame in the store (FirstPersonView::IsoCardArt), from uIsoTilesAt four a tile: this frame's table
uniform usamplerBuffer uIsoFrames; // the store's frames, a byte a pixel
uniform int uIsoArtOn;             // 1: the pixels not in our 3D art are the painter's
uniform int uIsoTilesAt;
uniform float uIsoVoxelShare;      // our 3D art's share of the pixels (dithered)
uniform ivec2 uIsoMapWhole;        // the map's pixel, less the map's offset, at the middle of the view's first pixel: whole pixels near the view's middle
uniform vec2 uIsoMapPart;          // ... and the rest (kept small: single precision holds it to a fraction of a pixel)
uniform vec2 uIsoMapStep;          // ... and a view pixel in map pixels, across and down
uniform ivec2 uIsoMapOffset;       // the map's offset (whole pixels)
uniform int uIsoViewLevel, uIsoLowLevel; // the levels shown
uniform int uIsoNightVision;       // the map's night vision colour (0: off)
uniform int uIsoSmooth;            // the smooth frames' factor (0: the frames as they are)
uniform float uIsoSmoothShare;     // ...the share of pixels showing them (dissolving in and out; see isoSmoothHere)
bool isoSmoothHere = true;         // ...this pixel does
uniform int uIsoLight;             // 1 the extra "smooth light", 2 "true colour"
uniform int uIsoSwings;            // 1: doors swing this frame (their voxels are walked to)
uniform int uIsoColourLights;      // 3DIso's extra "coloured light": how many of uColorLightAt and uColorLightOf (0: none)
// (3DIso's coloured light on our 3D art: the hit's colour unshaded and where it's lit, set by shadeHit)
uint isoRawColor;
vec3 isoLitPoint;
bool isoLitValid;
// (3DIso, the original art while a door swings: window glass stops the walk, as the CPU's glassStops; glass filled into an
// opening is passed untinted)
bool isoGlassStops = false;
#endif
// (3DIso, and first person's light pass (SUN_LOOKUP): the sun map, see sunMapSays and FirstPersonGpu.cpp's updateSunMap)
#if defined(ISO_RESULTS) || defined(SUN_LOOKUP)
uniform int uSunMapOn;
uniform sampler2D uSunMap;
uniform vec2 uSunMapFrom;          // ...its first texel's corner, across and along the sun's light (voxels)
uniform float uSunMapStep;         // ...a texel's size (voxels)
uniform ivec2 uSunMapSize;         // ...its finest level's size (texels)
uniform vec3 uSunAcross, uSunAlong, uSunMapDir; // ...its ways: across the light, along it, and at the sun
#endif

#ifdef SUN_MAP
layout(location = 0) out float outSun;    // 3DIso's sun map (see SunMapSource): how high toward the sun its light first meets something
#elif defined(LIGHT_MAP)
// (a light's shadow map, see LightMapSource: its depth only)
#elif defined(MIRROR_WALK)
layout(location = 0) out vec4 outAdded;  // the mirror pass (see MirrorWalkSource): what the mirror shows, as much as the pixel takes of it, added to its full colour
#elif defined(WALK_PASS)
// The walk pass (see putHit): what each pixel's ray met, for the shading pass after it (uWalked) to take instead of walking.
layout(location = 0) out uvec4 outHit;
#elif defined(LIGHT_PASS)
// The light pass: the share of the sun's rays blocked and the crease (their floats' bits; -1: none found), for the shading
// after it (PASSES); the lamp pass's answers go into the same picture's other two (see FirstPersonGpu.cpp, lightPass).
layout(location = 0) out uvec4 outLight;
#elif defined(LAMP_PASS)
// The lamp pass: the shading's own other shadow tests (see shadowed): their answers (two words of bits), into the light
// pass's picture beside its findings.
layout(location = 0) out uvec4 outLamps;
#else
layout(location = 0) out uint outColor;   // the palette colour
layout(location = 1) out float outDepth;  // along the view axis
layout(location = 2) out uint outGlow;    // 1 where the pixel shines, 3 a UFO's light (for the bloom)
layout(location = 3) out vec4 outTrue;    // the pixel in full colour (setting "True colour"): red, green, blue; and the glow again (as outGlow / 255)
#endif
#ifdef RESULTS
#ifdef ISO_RESULTS
// 3DIso's frames (research): only what they need of a ray's findings, a number a pixel (FirstPersonGpu::Output::isoResults):
// the tile | the part << 26 | 1 << 29 where something was met | 1 << 30 the art's floor, pushed back by 20 (the marks lie
// on it) | 1 << 31 the art past the map's box (no marks); none met: 0.
layout(location = 4) out uint outIsoResult;
#else
layout(location = 4) out uvec4 outResult; // FirstPersonGpu::RayResult (the check against the CPU's rays only)
#endif
#endif
#ifdef ISO_KEPT
// 3DIso's kept shading (see FirstPersonGpu.cpp, keepIsoShading): what the sun's shadow and the creases came to on each
// pixel, kept from one frame to the next. A pixel takes the last frame's where that frame's pixel uIsoKeptShift on
// showed the same place on the same face (the picture slid a whole number of pixels); where the terrain changed near
// it, the CPU cleared them first. The rays at the sun and the creases' look-ups are most of a 3DIso frame's work.
// (the tile + 1, 0: nothing kept | where on the face, in quarters each way, << 21 | the face << 25 | the soft shadow's turn of
// its rays (the dither's step, see shadeHit) << 28; the voxel x | y << 4 | z << 8 | 1 << 13 the shadow kept | its share in
// quarters << 14 | 1 << 17 the crease kept | its share in 16383rds << 18)
layout(location = 5) out uvec2 outIsoKept;
uniform usampler2D uIsoKept;   // the last frame's
uniform int uIsoKeptOn;        // 0: nothing taken from it (a frame drawn whole)
uniform ivec2 uIsoKeptShift;
uvec2 isoKept;                 // this pixel's, as it goes out
#endif
// Setting "Reflections" in two goes (see FirstPersonGpu.cpp, castRays): the program with the mirrors' rays in it is slow
// for every pixel, whether it has a mirror or not (a street with a few windows in sight, 1280 x 800: 14.2 ms a frame
// against 5.2 without). So the first go is the program without them, which also marks the pixels that want a mirror's
// ray (MIRROR_FLAGS: a pane of glass, the sea); the second is the program with them (MIRROR_PASS), over those pixels only.
#ifdef MIRROR_FLAGS
layout(location = 4) out uint outFlags;   // 1 where the pixel wants a mirror's ray (MIRROR_RECORD: its share and its kind)
bool mirrorWanted;
#endif
#if defined(MIRROR_PASS) || defined(MIRROR_WALK)
uniform usampler2D uMirrorFlags;          // the first go's outFlags
#endif
// "Reflections" with the passes (see FirstPersonGpu.cpp, castRays): the first go has the mirrors in it but walks none of
// their rays: it notes the pixel's one (MIRROR_RECORD: where from, which way, and how much of what it meets the pixel
// takes, all that comes after the mirror's look being linear in it), and the mirror pass (MIRROR_WALK) walks those alone,
// in a small program, and adds what they meet to the pixels' full colours. No second go of the whole shading.
#ifdef MIRROR_RECORD
layout(location = 5) out uvec4 outMirrorRay; // where the ray starts (21 bits a coordinate, 1024ths of a voxel) and its way (two floats, folded)
uint mirrorKind = 0u;                     // 0: none; 1 the sea's, still water's, a screen's, metal's (reach 640); 2 a pane's (480)
vec3 mirrorFrom, mirrorWay, mirrorShare;  // ... and the share of its colour the pixel takes, a colour channel each
#endif
#ifdef MIRROR_WALK
uniform usampler2D uMirrorRays;           // the first go's outMirrorRay
#endif
#if defined(MIRROR_RECORD) || defined(MIRROR_WALK)
// (a way folded onto the octahedron's two sides: two numbers, unfolded exactly enough for a ray's walk)
vec2 foldWay(vec3 way)
{
	vec2 folded = way.xy / (abs(way.x) + abs(way.y) + abs(way.z));
	return way.z >= 0.0 ? folded : (1.0 - abs(folded.yx)) * vec2(folded.x >= 0.0 ? 1.0 : -1.0, folded.y >= 0.0 ? 1.0 : -1.0);
}
vec3 unfoldWay(vec2 folded)
{
	vec3 way = vec3(folded, 1.0 - abs(folded.x) - abs(folded.y));
	if (way.z < 0.0) way.xy = (1.0 - abs(way.yx)) * vec2(way.x >= 0.0 ? 1.0 : -1.0, way.y >= 0.0 ? 1.0 : -1.0);
	return normalize(way);
}
#endif

const float Infinity = uintBitsToFloat(0x7F800000u);
const vec3 CellSize = vec3(16.0, 16.0, 24.0);
const ivec3 CellVoxels = ivec3(16, 16, 24);
const int RAY_HIT = 0, RAY_SIDE = 1, RAY_TOP = 2, RAY_BOTTOM = 3, RAY_FAR = 4;
#ifdef RESULTS
#ifdef ISO_RESULTS
void putResult(uvec4 result)
{
	bool art = ((result.y >> 11) & 1u) != 0u, noMarks = ((result.y >> 3) & 1u) != 0u;
	outIsoResult = ((result.y >> 12) & 15u) != uint(RAY_HIT) ? 0u : (result.x & 0x3FFFFFFu) | (result.y & 7u) << 26 | 1u << 29
		| (art && (result.y & 7u) == 0u && !noMarks ? 1u << 30 : 0u) | (art && noMarks ? 1u << 31 : 0u);
}
#else
void putResult(uvec4 result) { outResult = result; }
#endif
#elif defined(WALK_PASS)
void putResult(uvec4 result) { }
#endif
const float GhostNearDistance = 24.0, GhostFarDistance = 112.0, GhostNearOpacity = 0.5, GhostFarOpacity = 0.3;
const float Bayer[16] = float[16](0.0 / 16.0, 8.0 / 16.0, 2.0 / 16.0, 10.0 / 16.0, 12.0 / 16.0, 4.0 / 16.0, 14.0 / 16.0, 6.0 / 16.0,
	3.0 / 16.0, 11.0 / 16.0, 1.0 / 16.0, 9.0 / 16.0, 15.0 / 16.0, 7.0 / 16.0, 13.0 / 16.0, 5.0 / 16.0);
)";

const char *const WalkSource = R"(
struct Hit
{
	uint color;
	float t;
	int axis;
	int part;
	bool ghost;
	ivec3 voxel;
	bool glass;
	bool emissive;
	float glassT;   // where the ray first went through window glass, and the face it went in by (setting "Reflections")
	int glassAxis;
};

uniform ivec2 uDitherShift; // where the pattern starts (3DIso: carried along with the picture as it scrolls, see FirstPersonView::setIsoCamera)
float dither(int x, int y) { return Bayer[((y + uDitherShift.y) & 3) * 4 + ((x + uDitherShift.x) & 3)]; }
float ditherFixed(int x, int y) { return Bayer[(y & 3) * 4 + (x & 3)]; } // (a point already counted on the world: no shift on top)

float ghostOpacity(float span)
{
	float fade = (span - GhostNearDistance) / (GhostFarDistance - GhostNearDistance);
	return GhostNearOpacity - clamp(fade, 0.0, 1.0) * (GhostNearOpacity - GhostFarOpacity);
}

uint modelColor(uint model, ivec3 local)
{
	return texelFetch(uModelColor, int(model) * 6144 + (local.z * 16 + local.y) * 16 + local.x).r;
}

uint modelRow(uint model, int mask, ivec3 local)
{
	return texelFetch(uModelBits, int(model) * 1536 + mask * 384 + local.z * 16 + local.y).r;
}

bool slab(float origin, float direction, float low, float high, inout float segmentStart, inout float segmentEnd, int axis, inout int enterAxis)
{
	if (direction == 0.0)
	{
		return origin >= low && origin < high;
	}
	float nearCrossing = (low - origin) / direction, farCrossing = (high - origin) / direction;
	if (nearCrossing > farCrossing) { float swapped = nearCrossing; nearCrossing = farCrossing; farCrossing = swapped; }
	if (nearCrossing > segmentStart) { segmentStart = nearCrossing; enterAxis = axis; }
	if (farCrossing < segmentEnd) segmentEnd = farCrossing;
	return segmentStart <= segmentEnd;
}

bool traceSwing(int swing, vec3 rayOrigin, vec3 rayDirection, float segmentStart, float segmentEnd, inout Hit hit)
{
	vec4 doorA = uSwingA[swing], doorB = uSwingB[swing];
	uint model = uint(doorB.z);
	bool westWall = doorB.w != 0.0;
	float alongX = doorA.z, alongY = doorA.w, acrossX = -alongY, acrossY = alongX;
	float fromHingeX = rayOrigin.x - doorA.x, fromHingeY = rayOrigin.y - doorA.y;
	float originAlong = fromHingeX * alongX + fromHingeY * alongY, originAcross = fromHingeX * acrossX + fromHingeY * acrossY;
	float directionAlong = rayDirection.x * alongX + rayDirection.y * alongY, directionAcross = rayDirection.x * acrossX + rayDirection.y * acrossY;

	float entry = segmentStart, leave = segmentEnd;
	int face = -1;
	if (!slab(originAlong, directionAlong, -1.0, 15.0, entry, leave, 0, face) || !slab(originAcross, directionAcross, -1.0, 1.0, entry, leave, 1, face)
		|| !slab(rayOrigin.z, rayDirection.z, doorB.x, doorB.y, entry, leave, 2, face))
	{
		return false;
	}

	int modelMinZ = int((texelFetch(uModelInfo, int(model)).z >> 16) & 0xFFu);
	int alongVoxel = clamp(int(originAlong + directionAlong * entry) + 1, 0, 15);
	int heightVoxel = clamp(int(rayOrigin.z + rayDirection.z * entry - doorB.x) + modelMinZ, 0, 23);
	uint color = 0u;
	for (int layer = 0; layer < 2 && color == 0u; ++layer)
	{
		ivec3 local = westWall ? ivec3(layer, alongVoxel, heightVoxel) : ivec3(alongVoxel, layer, heightVoxel);
		bool pane = (((modelRow(model, 2, local) | modelRow(model, 0, local)) >> uint(local.x)) & 1u) != 0u;
		if (pane) continue;
		color = modelColor(model, local);
	}
	if (color == 0u)
	{
		return false;
	}

	hit.color = color;
	hit.t = entry;
	hit.part = -1;
	hit.ghost = false;
	if (face == 2) hit.axis = 2;
	else if (face == 1) hit.axis = abs(acrossX) > abs(acrossY) ? 0 : 1;
	else hit.axis = abs(alongX) > abs(alongY) ? 0 : 1;
	return true;
}

bool traceTile(int tileIndex, ivec3 tileCell, vec3 rayOrigin, vec3 rayDirection, vec3 inverseDirection, float segmentStart, float segmentEnd, int enterAxis,
	float ghostThreshold, float solidGhostThreshold, inout Hit hit)
{
	uvec4 tileA = texelFetch(uTiles, tileIndex * 4), tileB = texelFetch(uTiles, tileIndex * 4 + 1);
	// Doors swinging through this tile.
	bool doorHit = false;
	for (int which = 0; which < 2; ++which)
	{
		int swing = int((tileB.y >> uint(16 * which)) & 0xFFFFu) - 1;
		if (swing >= 0 && traceSwing(swing, rayOrigin, rayDirection, segmentStart, segmentEnd, hit))
		{
			doorHit = true;
			segmentEnd = hit.t;
		}
	}
	if ((tileA.z & 0x40000000u) == 0u)
	{
		return doorHit; // nothing else in the tile
	}

	// Clip the segment to the box around the solid voxels in this tile.
	ivec3 corner = tileCell * CellVoxels;
	ivec3 low = corner + ivec3(tileA.z & 31u, (tileA.z >> 5) & 31u, (tileA.z >> 10) & 31u);
	ivec3 high = corner + ivec3((tileA.z >> 15) & 31u, (tileA.z >> 20) & 31u, (tileA.z >> 25) & 31u);
	float entry = segmentStart, leave = segmentEnd;
	int faceAxis = enterAxis;
	for (int axis = 0; axis < 3; ++axis)
	{
		if (rayDirection[axis] != 0.0)
		{
			float nearCrossing = (float(low[axis]) - rayOrigin[axis]) * inverseDirection[axis];
			float farCrossing = (float(high[axis] + 1) - rayOrigin[axis]) * inverseDirection[axis];
			if (nearCrossing > farCrossing) { float swapped = nearCrossing; nearCrossing = farCrossing; farCrossing = swapped; }
			if (nearCrossing > entry) { entry = nearCrossing; faceAxis = axis; }
			if (farCrossing < leave) leave = farCrossing;
			if (entry > leave) return doorHit;
		}
		else if (rayOrigin[axis] < float(low[axis]) || rayOrigin[axis] >= float(high[axis] + 1))
		{
			return doorHit; // running alongside the box, outside it
		}
	}

	// Set up the voxel walk.
	ivec3 voxel, stride;
	vec3 nextCrossing, crossingSpacing;
	for (int axis = 0; axis < 3; ++axis)
	{
		float entryPoint = rayOrigin[axis] + rayDirection[axis] * (entry + 1e-3);
		voxel[axis] = clamp(int(floor(entryPoint)), low[axis], high[axis]);
		if (rayDirection[axis] > 0.0)
		{
			stride[axis] = 1;
			crossingSpacing[axis] = inverseDirection[axis];
			nextCrossing[axis] = (float(voxel[axis] + 1) - rayOrigin[axis]) / rayDirection[axis];
		}
		else if (rayDirection[axis] < 0.0)
		{
			stride[axis] = -1;
			crossingSpacing[axis] = -inverseDirection[axis];
			nextCrossing[axis] = (float(voxel[axis]) - rayOrigin[axis]) / rayDirection[axis];
		}
		else
		{
			stride[axis] = 0;
			crossingSpacing[axis] = Infinity;
			nextCrossing[axis] = Infinity;
		}
	}

	// Walk voxel by voxel until something solid, or out of the box (at most 16 + 16 + 24 steps).
	uint parts[4] = uint[4](tileA.x & 0xFFFFu, tileA.x >> 16, tileA.y & 0xFFFFu, tileA.y >> 16);
	int solidRows = int(tileA.w) * 384;
	float span = entry;
	for (int guard = 0; guard < 64; ++guard)
	{
		ivec3 local = voxel - corner;
		uint bit = 1u << uint(local.x);
		if ((texelFetch(uSolid, solidRows + local.z * 16 + local.y).r & bit) != 0u)
		{
			for (int part = 0; part < 4; ++part)
			{
				uint model = parts[part];
				if (model == 0u) continue;
				uint color = modelColor(model, local);
				uvec4 info = texelFetch(uModelInfo, int(model));
				bool onGhost = color == 0u && info.y != 0u;
				if (onGhost)
				{
					model = info.y;
					color = modelColor(model, local);
					info = texelFetch(uModelInfo, int(model));
				}
				if (color == 0u) continue;
				if ((info.x & 1u) != 0u && ((info.x & 2u) != 0u ? 1.0 <= solidGhostThreshold : ghostOpacity(span) <= ghostThreshold))
				{
					continue; // a ghost, seen through on this pixel
				}
				if ((modelRow(model, 0, local) & bit) != 0u)
				{
#ifdef ISO_RESULTS
					if (isoGlassStops)
					{
						if ((modelRow(model, 1, local) & bit) != 0u) continue;
						if ((modelRow(model, 2, local) & bit) != 0u) continue;
						hit.glass = true;
						hit.color = color;
						hit.t = span;
						hit.axis = faceAxis;
						hit.part = part;
						hit.ghost = onGhost;
						hit.voxel = local;
						hit.emissive = false;
						return true;
					}
#endif
					if (!hit.glass) { hit.glassT = span; hit.glassAxis = faceAxis; }
					hit.glass = true; // window glass: seen through, tinted
					continue;
				}
				if ((modelRow(model, 2, local) & bit) != 0u)
				{
					continue; // behind a hole in the art
				}
				hit.color = color;
				hit.t = span;
				hit.axis = faceAxis;
				hit.part = part;
				hit.ghost = onGhost;
				hit.voxel = local;
				hit.emissive = !onGhost && ((tileB.x >> uint(16 + part)) & 1u) != 0u
					&& ((info.x & 4u) != 0u ? (modelRow(model, 3, local) & bit) != 0u : (color & 15u) <= 3u && local.z >= int(info.z & 0xFFu));
				return true;
			}
		}
		// Step into the neighbouring voxel across the nearest boundary (on a tie, the later axis).
		int axis = nextCrossing.x < nextCrossing.y ? (nextCrossing.x < nextCrossing.z ? 0 : 2) : (nextCrossing.y < nextCrossing.z ? 1 : 2);
		span = nextCrossing[axis];
		if (span > leave) return doorHit;
		voxel[axis] += stride[axis];
		if (voxel[axis] < low[axis] || voxel[axis] > high[axis]) return doorHit;
		nextCrossing[axis] += crossingSpacing[axis];
		faceAxis = axis;
	}
	return doorHit;
}

int castRay(vec3 rayOrigin, vec3 rayDirection, float maxDistance, float ghostThreshold, float solidGhostThreshold, inout Hit hit, out int hitTile, out float endDistance, out int endAxis)
{
	hit.glass = false;
	hit.glassAxis = -1;
	hit.emissive = false;
	hit.ghost = false;
	hitTile = 0;
	endDistance = 0.0;
	endAxis = -1;
	vec3 inverseDirection = vec3(rayDirection.x != 0.0 ? 1.0 / rayDirection.x : 0.0, rayDirection.y != 0.0 ? 1.0 / rayDirection.y : 0.0,
		rayDirection.z != 0.0 ? 1.0 / rayDirection.z : 0.0);

	// Set up the tile walk.
	ivec3 tileCell, stride;
	vec3 nextCrossing, crossingSpacing;
	for (int axis = 0; axis < 3; ++axis)
	{
		float positionInTiles = rayOrigin[axis] / CellSize[axis];
		tileCell[axis] = int(floor(positionInTiles));
		if (tileCell[axis] < 0 || tileCell[axis] >= uSize[axis])
		{
			endDistance = 0.0;
			endAxis = axis;
			return axis == 2 ? (tileCell[axis] < 0 ? RAY_BOTTOM : RAY_TOP) : RAY_SIDE;
		}
		float directionInTiles = rayDirection[axis] / CellSize[axis];
		if (directionInTiles > 0.0)
		{
			stride[axis] = 1;
			crossingSpacing[axis] = 1.0 / directionInTiles;
			nextCrossing[axis] = (float(tileCell[axis] + 1) - positionInTiles) / directionInTiles;
		}
		else if (directionInTiles < 0.0)
		{
			stride[axis] = -1;
			crossingSpacing[axis] = -1.0 / directionInTiles;
			nextCrossing[axis] = (positionInTiles - float(tileCell[axis])) / -directionInTiles;
		}
		else
		{
			stride[axis] = 0;
			crossingSpacing[axis] = Infinity;
			nextCrossing[axis] = Infinity;
		}
	}

	// Walk tile by tile, as far as the ray reaches.
	float span = 0.0;
	int enterAxis = -1;
	int tileIndex = (tileCell.z * uSize.y + tileCell.y) * uSize.x + tileCell.x;
	ivec3 indexStride = ivec3(stride.x, stride.y * uSize.x, stride.z * uSize.x * uSize.y);
	for (int guard = 0; guard < 4096 && span < maxDistance; ++guard)
	{
		uint flags = texelFetch(uTileFlags, tileIndex).r;
		if ((flags & 1u) != 0u)
		{
			float tileExit = min(nextCrossing.x, min(nextCrossing.y, nextCrossing.z));
			float solidTop = float(tileCell.z * 24 + int(flags >> 3) + 1) + 0.01;
			bool lookForSolid = (flags & 4u) != 0u || rayOrigin.z + rayDirection.z * span <= solidTop || rayOrigin.z + rayDirection.z * tileExit <= solidTop;
			if (lookForSolid && traceTile(tileIndex, tileCell, rayOrigin, rayDirection, inverseDirection, span, tileExit, enterAxis, ghostThreshold, solidGhostThreshold, hit))
			{
				hitTile = tileIndex;
				return RAY_HIT;
			}
		}
		// Step into the neighbouring tile across the nearest boundary (on a tie, the later axis).
		int axis = nextCrossing.x < nextCrossing.y ? (nextCrossing.x < nextCrossing.z ? 0 : 2) : (nextCrossing.y < nextCrossing.z ? 1 : 2);
		span = nextCrossing[axis];
		tileCell[axis] += stride[axis];
		tileIndex += indexStride[axis];
		if (tileCell[axis] < 0 || tileCell[axis] >= uSize[axis])
		{
			endDistance = span;
			endAxis = axis;
			return axis == 2 ? (stride.z < 0 ? RAY_BOTTOM : RAY_TOP) : RAY_SIDE;
		}
		nextCrossing[axis] += crossingSpacing[axis];
		enterAxis = axis;
	}
	endDistance = span;
	endAxis = -1;
	return RAY_FAR;
}
)";

const char *const ShadeSource = R"(
// ---- The scene (FirstPersonView::SceneColors and the view's own state) ----
uniform int uSky;            // FirstPersonView::Sky
uniform int uUnderwater, uOvercast, uEnclosed, uHasLining, uSurfaceLevel, uAmbient;
uniform int uShadeBackdrop; // Terror from the Deep: the palette's last colour is the sea's backdrop, shades stop short of it
uniform int uFogOfWar, uUnseenTerrain, uHaze, uShadows, uSmoothLighting, uDiscreetEdge; // the settings
uniform int uGroundModel, uWaterModel; // the models of the ground and the water beyond the map (0 none)
uniform int uHullModel, uHullAcross; // a ship at sea: its hull's wall model (0 none) and its face's way (see FirstPersonView::chooseGround)
uniform float uNight, uCloudTime, uAnimationBlend;
uniform vec2 uFanTurn;
uniform float uSightView, uSightMod; // the game's sight ranges, in voxels (the tile engine's, the mod's)
uniform float uFaceShade[6], uIndoorFaceShade[6];
uniform vec3 uSunDir, uMoonDir;
uniform float uWaveSteps[18]; // this frame's wave trains (FirstPersonView::_waveSteps)
uniform vec4 uLamps[16];      // the lamps nearby: position, strength
uniform int uLampCount;
uniform int uFlashlight;      // 0 off, 1 the shoulder flashlight, 2 the dynamic one, 3 a light where the crosshair's line meets the world (setting "Flashlight": Far light), 4 a light standing at 3DIso's cursor ("3DIso flashlight": Cursor)
uniform vec3 uFlashlightPos, uForwardInVoxels;
uniform vec4 uFlares[8];      // the flares' lights: position, fade
uniform float uFlareFlicker[8];
uniform int uFlareCount;
// The lamps', the coloured lights', the flares' and the flashlight's shadow maps (see LightMapSource and FirstPersonGpu.cpp,
// updateLightMaps): a row of six faces round each light, a texel how far from the light its way first meets something (in
// LightMapDepth voxels, a depth texture the card compares with as it reads). A light with a row is shadowed by it
// (lightShare), with no ray.
uniform sampler2DShadow uLightMaps;
uniform int uLightMapSide;      // a face's texels each way (0: no maps this frame: the rays)
uniform int uLightMapRows;      // ... the texture's rows
uniform int uLampMap[16];       // each lamp's row (-1: none, its ray)
uniform int uColorLightMap[16]; // ... each coloured light's
uniform int uFlareMap[8];       // ... each flare's
uniform int uFlashlightMap;     // ... the flashlight's (made each frame, only the directions its light goes in)
uniform float uMuzzleFlashLight;
uniform vec3 uMuzzleFlashPos;
uniform int uUfoLightsOn, uWallPaint;
// The finer picture, on the card only (settings, all off by default: with them off the picture is the CPU's).
uniform int uSoftShadows, uAllLightShadows, uAmbientOcclusion;
#if defined(COLORED_LIGHTS) || defined(ISO_RESULTS)
uniform vec4 uColorLightAt[16]; // setting "Coloured lights": each light's place (voxels) and reach
uniform vec4 uColorLightOf[16]; // ... its colour (0..1 each) and strength
uniform int uColorLightCount;
#endif
#ifdef LIGHT_SHAFTS
uniform int uLightShaftsOn;     // this frame has light in the air to show (the program has them whenever the setting is on: see FirstPersonGpu.cpp, kindsInOneProgram)
uniform int uShaftSmoke;        // setting "Light shafts": there is smoke on the map (else only the sea's water scatters light)
uniform float uShaftAir;        // ... how much of the light a voxel of clear air or water throws towards the eye (0 above the sea)
#endif
uniform int uReflections;       // setting "Reflections" (in full colour): the sea, still water and window glass mirror what stands by them, and a UFO's metal its surroundings
uniform int uLiquidScreens;     // setting "Liquid screens" (with "Reflections"): the alien entertainment panels' screens are still water standing on end
uniform int uMirrorUnits;       // ... and the units: where they begin in uMirrors (how many, then MirrorUnitNumbers each, then their pictures); -1: none
uniform int uSmoothLight; // setting "Smooth light": the full-colour picture blends between the palette's shades (and into the haze) where the palette's picture dithers
// (The coloured lights, the reflections and the light shafts are built into the program only when their settings are on
// (COLORED_LIGHTS, REFLECTIONS, LIGHT_SHAFTS; see FirstPersonGpu.cpp, programFor): with their code merely present, one driver's program ran at half
// the speed for everything else, ambient occlusion above all, though none of it was reached. The coloured lights and the
// light shafts are in one program with the settings on, uColorLightCount and uLightShaftsOn switching them frame by frame:
// a quarter as many programs for a driver to build, see kindsInOneProgram.)
// The pixel in full colour, where the shading worked one out that the palette hasn't (see shadeHit); else it is the palette colour's own.
vec3 fullColor;
bool fullColorSet;
// A palette colour's red, green and blue, for the full-colour picture. Through night vision: of that shade of the
// goggles' colours. The goggles show every colour by its shade alone (the wash, on the palette's picture), and much of
// what is drawn is then picked by its shade only: the sky's and the haze's colours, and the fixed "black" a colour past
// its darkest shade falls back to, which in the palette's own colours is a dark red: at night the far ground and the
// horizon stood in a dark red band through the goggles, in full colour with Smooth light.
vec3 paletteRgb(uint color)
{
	int entry = int(uGoggles != 0 ? uint((uGoggles - 1) * 16) | (color & 15u) : color) * 3;
	return vec3(float(blendByte(entry)), float(blendByte(entry + 1)), float(blendByte(entry + 2)));
}
const float LampReach = 120.0;     // how far a lamp lights (voxels)
const float SunDiscRadius = 0.04;  // the sun as a disc this wide (the tangent of its half-angle): the width of a shadow's soft edge, a 25th of the way it fell
#if defined(ISO_RESULTS) || defined(SUN_LOOKUP)
// 3DIso (research): with one ray at the sun (not "Soft sun shadows", whose rays round the sun's disc reach further off), a
// point surely in the sun or in its shadow is read from the sun map (FirstPersonGpu.cpp, updateSunMap: made anew only where
// the terrain changed) instead of walking that ray. A texel holds how high toward the sun its column of the sun's light
// first meets something (from above: that column's top). The ray leaves the point straight up its own column:
// - surely lit when no column within a voxel of it meets anything above the point's own face (its plane through the
//   point) by more than a little slack: nothing there can stand in the ray's way;
// - surely shadowed when each column within half a voxel of it meets something well above that face and in the ray's
//   reach (shadowed's 260): the ray meets that, or something under it, first. (A gap narrower than the texels' spacing
//   between those columns isn't seen: a sliver of light through it is shadow here, 5 pixels of a million in urban.)
// Else (a shadow's edge, a face at the sun's edge) the ray decides, as ever.
const float SunMapSlack = 0.1, SunMapShadowFrom = 1.0, SunMapShadowReach = 250.0;
int sunMapSays(vec3 point, vec3 normal)
{
	float facing = dot(normal, uSunMapDir);
	if (uSunMapOn == 0 || facing <= 0.05) return 0;
	vec2 at = (vec2(dot(point, uSunAcross), dot(point, uSunAlong)) - uSunMapFrom) / uSunMapStep - 0.5; // (texels, from the first's middle)
	float height = dot(point, uSunMapDir);
	float riseAcross = -dot(normal, uSunAcross) / facing, riseAlong = -dot(normal, uSunAlong) / facing; // (the face's rise toward the sun, a voxel across and along)
	ivec2 low = ivec2(ceil(at - 1.0 / uSunMapStep)), high = ivec2(floor(at + 1.0 / uSunMapStep));
	bool lit = true, shadowed = true;
	int nearOnes = 0; // (a big map's texels may be coarser than half a voxel: none near, no shadow said)
	for (int y = low.y; y <= high.y; ++y)
	{
		for (int x = low.x; x <= high.x; ++x)
		{
			vec2 offset = (vec2(x, y) - at) * uSunMapStep; // (voxels from the point)
			bool near = max(abs(offset.x), abs(offset.y)) <= 0.5;
			// (no terrain off the map's box: lit, never shadowed)
			float above = x < 0 || y < 0 || x >= uSunMapSize.x || y >= uSunMapSize.y ? -1.0e9 : texelFetch(uSunMap, ivec2(x, y), 0).r - height;
			float face = offset.x * riseAcross + offset.y * riseAlong;
			if (above > max(0.0, face) + SunMapSlack) lit = false;
			if (near) ++nearOnes;
			if (near && !(above - max(0.0, face) > SunMapShadowFrom && above < SunMapShadowReach)) shadowed = false;
		}
	}
	return lit ? 1 : shadowed && nearOnes > 0 ? -1 : 0;
}
#endif
const float CreaseShades = 4.5;    // how many palette shades the deepest corner is darkened
const float CreaseFadeFrom = 260.0, CreaseFadeTo = 420.0; // corners aren't darkened beyond this far (voxels): too fine to see, and they would shimmer
#ifdef METAL
uniform int uMetal;          // setting "Metallic surfaces": a UFO's parts are metal: they gleam and mirror faintly with "Reflections"
#endif
#ifdef RELIEF
// Setting "Surface relief": a face's drawing read as a little relief. A colour's brightness is its height (a row of
// the tables: ReliefRow), a voxel's four neighbours on its face give the slope there, and the slope tilts the face
// towards or away from each light: the faces' own (the sun's, the sky's), the lamps', the flashlight's, the flares'
// and the coloured lights'. The tilt goes smoothly across a voxel's face, from the step at its one edge to the step
// at the other: tilting each voxel as a whole only gave it another flat shade, which read as noise, not as relief.
uniform float uRelief;       // how far a step of one shade's brightness tilts a face (0: flat)
uniform vec3 uShadingDir;    // where the light that shades the faces by their direction comes from (the sun; straight up under clouds)
uniform float uShadingTurn;  // ... and how many shades darker a face turned away from it is
const float ReliefSteepest = 0.9;                         // the most a face is tilted (the tangent of the angle)
const float ReliefFadeFrom = 200.0, ReliefFadeTo = 360.0; // no relief beyond this far (voxels)
const float ReliefFineFrom = 0.3, ReliefFineTo = 0.7;     // ... nor where a pixel covers more than this much of a voxel of the face (it fades out between the two): too fine to show, it only shimmers
const float ReliefAcrossHues = 1.0;                       // how much of a step between two colours of different hues counts
const float ReliefLeastTurn = 1.5;                        // the faces' own light counts for at least this many shades (indoors and at night it is nearly flat)
const float ReliefInShadow = 0.6;                         // how much of that is lost in the sun's shadow
vec3 reliefTilt = vec3(0.0); // the hit's face tilted by its drawing: what its normal gains along the face (zero: flat)
// Where the hit's colour was taken from, left by mirroredColor and wallPaintColor for the relief's look at its neighbours
// (calling those again for each neighbour made the program twice as slow, for every frame).
ivec3 reliefMirroredFrom = ivec3(-1); // a craft's mirror: the voxel (the world's) whose colour is shown
int reliefMirroredPart = -1, reliefMirrorAxis = 0; // ... the part looked at there (-1: any), and the axis the mirror turns about
int reliefPaintedBase = 0, reliefPaintedTurn = 1, reliefPaintedAxis = 0; // a wall's paint: its donor's side picture, which way its columns run along the wall, and the wall's axis
ivec2 reliefPaintedAt = ivec2(0); // ... and the column and row there
#endif
uniform float uUfoPulse[32], uUfoBreath, uUfoFaceShade[64], uUfoRoofedFaceShade[64];

const int SkyEarth = 0, SkySpace = 1, SkyOrbit = 2, SkyMoon = 3, SkyMars = 4, SkySea = 5, SkyVoid = 6;
// The rows of uTables.
const int HazeRow = 0, GlassRow = 9, UnseenRow = 10, FlareRow = 11, SceneRow = 12, BlackRow = 13, DarkFadeRow = 14, ReliefRow = 14 + DarkFadeSteps,
	ShadedRow = 15 + DarkFadeSteps, ShadedKeptRow = 30 + DarkFadeSteps, UfoRows = 32 + DarkFadeSteps, RowsPerUfo = 14;
// Where the scene's colours sit in their row.
const int SceneSky = 0, SceneCloud = 32, SceneHaze = 40, SceneStar = 41, SceneMoon = 42, SceneSun = 43, SceneTapeYellow = 44, SceneTapeBlack = 45,
	ScenePost = 46, SceneFaintStar = 47, SceneEarth = 48, SceneUnexplored = 52, SceneRock = 53, SceneWater = 54, SceneRockBase = 57;
const int TapeFont[30] = int[30](5, 5, 2, 5, 5, 0, 0, 7, 0, 0, 7, 4, 4, 4, 7, 7, 5, 5, 5, 7, 5, 7, 7, 5, 5, 0, 0, 0, 0, 0);
const int TapeText[7] = int[7](0, 1, 2, 3, 4, 5, 5);
const int TapeTextLength = 7;

uint table(int row, uint color) { return texelFetch(uTables, row * 256 + int(color)).r; }
uint scene(int index) { return texelFetch(uTables, SceneRow * 256 + index).r; }
// A terrain colour so many shades darker within its group, no further than its group's darkest: down the palette's ramp, but
// where the ramp would turn a white or a grey into a colour, the palette's colour nearest the colour itself darkened (see
// FirstPersonView::SceneColors::shaded; a player, GitHub issue #300: white siding pink in a wall's shade).
uint shadedColor(uint color, int shades) { return shades <= 0 ? color : table(ShadedRow + min(shades, 15) - 1, color); }
// ... past its group's end black (as shadeColor).
uint shadedOrBlack(uint color, int shades) { return shades > 0 && int(color & 15u) + shades > 15 ? 15u : shadedColor(color, shades); }
// ... in full colour, no further than its group's darkest: the palette's colour, but the colour itself darkened to the ramp's
// step's brightness where the ramp turns it into another colour (FirstPersonView::SceneColors::shadedKept).
vec3 shadedRgb(uint color, int shades)
{
	shades = min(shades, 15 - int(color & 15u));
	if (shades <= 0) return paletteRgb(color);
	uint ramp = color + uint(shades);
	if (((table(ShadedKeptRow + (shades - 1) / 8, color) >> uint((shades - 1) % 8)) & 1u) == 0u) return paletteRgb(ramp);
	const vec3 Luminance = vec3(0.3, 0.59, 0.11);
	vec3 own = paletteRgb(color);
	float ownLuminance = dot(own, Luminance);
	return ownLuminance > 0.0 ? min(vec3(255.0), own * (dot(paletteRgb(ramp), Luminance) / ownLuminance)) : paletteRgb(ramp);
}
// ... past its group's end black (as shadeColor).
vec3 shadedOrBlackRgb(uint color, int shades) { return shades > 0 && int(color & 15u) + shades > 15 ? paletteRgb(15u) : shadedRgb(color, shades); }
// A group's darkest colour on its way to black by how dark the place is, through the palette's darker colours (see the view's fadedToBlack).
uint fadedToBlack(uint groupEnd, float blackShare, float threshold)
{
	int fadeStep = int(blackShare * float(DarkFadeSteps + 1) + threshold);
	return fadeStep <= 0 ? groupEnd : fadeStep > DarkFadeSteps ? 0x0Fu : table(DarkFadeRow + fadeStep - 1, groupEnd);
}
bool airless() { return uSky == SkySpace || uSky == SkyOrbit || uSky == SkyMoon; }
// Detail in the half-dark (the owner, play-testing: a stone wall flat grey at dusk while the brick wall behind it kept its
// detail): what the 3D view adds to the place's own light (the face's turn, a sun shadow, a crease, distance) takes a
// colour towards its group's darkest only part of the way it has left (that way times extra / (way + extra)), so colours
// the place's light still tells apart, as the map shows them, never all become the group's darkest; the place's own light
// as ever (and past its group's end, the fade to black where the place is really dark). As the CPU's keptDetail.
float keptDetail(float shade, float placeShade, uint color)
{
	float extraShade = shade - placeShade, room = 15.0 - float(color & 15u) - max(0.0, placeShade);
	if (extraShade <= 0.0) return shade;
	return room > 0.0 ? placeShade + room * extraShade / (room + extraShade) : placeShade + extraShade * min(1.0, -room);
}

uint shadeColor(uint color, int shade)
{
	if (shade <= 0)
	{
		return color;
	}
	uint shaded = color + uint(shade);
	if (shaded > 255u || ((shaded ^ color) & 0xF0u) != 0u)
	{
		return 15u;
	}
	return shaded == 255u && uShadeBackdrop != 0 ? 254u : shaded; // (TFTD: its last colour the sea's backdrop, see ShadeLastIsBackdrop)
}

float smoothStep(float edgeLow, float edgeHigh, float value)
{
	float progress = clamp((value - edgeLow) / (edgeHigh - edgeLow), 0.0, 1.0);
	return progress * progress * (3.0 - 2.0 * progress);
}

uint hash2(int x, int y)
{
	uint mixed = uint(x) * 374761393u + uint(y) * 668265263u;
	mixed = (mixed ^ (mixed >> 13)) * 1274126177u;
	return mixed ^ (mixed >> 16);
}

// (the star cell a direction of the sky lies in, hashed: FirstPersonViewShared.h's starCell)
uint starCell(vec3 rayDirection)
{
	float azimuth = atan(rayDirection.y, rayDirection.x), elevationAngle = asin(clamp(rayDirection.z, -1.0, 1.0));
	float ring = floor(elevationAngle * StarCellsARadian);
	float around = max(1.0, floor(6.28318530718 * StarCellsARadian * cos((ring + 0.5) / StarCellsARadian) + 0.5));
	return hash2(int(floor((azimuth + 3.14159265359) / 6.28318530718 * around)), int(ring));
}

float cornerValue(int gridX, int gridY) { return float(hash2(gridX, gridY) & 0xFFFFu) / 65536.0; }

float valueNoise(float x, float y)
{
	int cornerX = int(floor(x)), cornerY = int(floor(y));
	float insideX = x - float(cornerX), insideY = y - float(cornerY);
	float easeX = insideX * insideX * (3.0 - 2.0 * insideX), easeY = insideY * insideY * (3.0 - 2.0 * insideY);
	float topLeft = cornerValue(cornerX, cornerY), topRight = cornerValue(cornerX + 1, cornerY);
	float bottomLeft = cornerValue(cornerX, cornerY + 1), bottomRight = cornerValue(cornerX + 1, cornerY + 1);
	return (topLeft + (topRight - topLeft) * easeX) + ((bottomLeft + (bottomRight - bottomLeft) * easeX) - (topLeft + (topRight - topLeft) * easeX)) * easeY;
}

float cloudNoise(float x, float y)
{
	return valueNoise(x, y) * 0.55 + valueNoise(x * 2.1 + 17.0, y * 2.1) * 0.3 + valueNoise(x * 4.3, y * 4.3 + 31.0) * 0.15;
}

float distanceShade(float span)
{
	return span / max(DistanceShadeVoxels, uMaxDistance / DistanceShadeReachParts) * uDistanceShare;
}

float hazeStart()
{
	return uHaze == 2 || airless() ? 0.9 : uHaze == 1 ? 0.75 : 0.45;
}

float terrainHaze(float span)
{
	return (uUnderwater != 0 ? smoothStep(uMaxDistance * 0.12, uMaxDistance * 0.65, span) : smoothStep(uMaxDistance * hazeStart(), uMaxDistance, span)) * uDistanceShare;
}

uint hazeColor(uint color, float haze, int pixelX, int pixelY)
{
	if (haze <= 0.0)
	{
		return color;
	}
	int stride = clamp(int(haze * float(HazeSteps) + dither(pixelX, pixelY)), 0, HazeSteps);
	return table(HazeRow + stride, color);
}

// A tile's light (texel 1) and its facts (texel 1's z: discovered, smoke, burning, roofed).
uvec4 tileLightTexel(int tileIndex) { return texelFetch(uTiles, tileIndex * 4 + 1); }

float lightAt(vec3 point, out float ufoGlow, out float roofed)
{
	int tileX = clamp(int(floor(point.x / 16.0)), 0, uSize.x - 1);
	int tileY = clamp(int(floor(point.y / 16.0)), 0, uSize.y - 1);
	int tileZ = clamp(int(floor(point.z / 24.0)), 0, uSize.z - 1);
	uvec4 ownTile = tileLightTexel((tileZ * uSize.y + tileY) * uSize.x + tileX);
	float ownTileShade = float(ownTile.x & 0xFFu), ownTileGlow = float(ownTile.x >> 24);
	if (uSmoothLighting == 0)
	{
		ufoGlow = ownTileGlow / 255.0;
		roofed = (ownTile.z & 0x20000u) != 0u ? 1.0 : 0.0;
		return ownTileShade;
	}
	float gridX = point.x / 16.0 - 0.5, gridY = point.y / 16.0 - 0.5, gridZ = point.z / 24.0 - 0.5;
	int lowX = int(floor(gridX)), lowY = int(floor(gridY)), lowZ = int(floor(gridZ));
	float fractionX = gridX - float(lowX), fractionY = gridY - float(lowY), fractionZ = gridZ - float(lowZ);
	float blendedShade = 0.0, blendedGlow = 0.0, blendedRoofed = 0.0;
	for (int corner = 0; corner < 8; ++corner)
	{
		int cornerX = lowX + (corner & 1), cornerY = lowY + ((corner >> 1) & 1), cornerZ = clamp(lowZ + ((corner >> 2) & 1), 0, uSize.z - 1);
		float cornerShade, cornerGlow = 0.0, cornerRoofed = 0.0;
		if (cornerX < 0 || cornerY < 0 || cornerX >= uSize.x || cornerY >= uSize.y)
		{
			cornerShade = float(uAmbient);
		}
		else
		{
			uvec4 tileLight = tileLightTexel((cornerZ * uSize.y + cornerY) * uSize.x + cornerX);
			bool discovered = (tileLight.z & 1u) != 0u;
			cornerShade = discovered ? float(tileLight.x & 0xFFu) : ownTileShade;
			cornerGlow = discovered ? float(tileLight.x >> 24) : ownTileGlow;
			cornerRoofed = ((discovered ? tileLight.z : ownTile.z) & 0x20000u) != 0u ? 1.0 : 0.0;
		}
		float weight = ((corner & 1) != 0 ? fractionX : 1.0 - fractionX) * (((corner >> 1) & 1) != 0 ? fractionY : 1.0 - fractionY)
			* (((corner >> 2) & 1) != 0 ? fractionZ : 1.0 - fractionZ);
		blendedShade += cornerShade * weight;
		blendedGlow += cornerGlow * weight;
		blendedRoofed += cornerRoofed * weight;
	}
	ufoGlow = blendedGlow / 255.0;
	roofed = blendedRoofed;
	return blendedShade;
}

float lightAt(vec3 point, out float ufoGlow)
{
	float roofed;
	return lightAt(point, ufoGlow, roofed);
}

#if !defined(PASSES)
bool walkShadow(vec3 from, vec3 to)
{
	vec3 direction = to - from;
	float span = sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
	if (span < 1.0)
	{
		return false;
	}
	direction /= span;
	Hit hit;
	int hitTile, endAxis;
	float endDistance;
	return castRay(from, direction, span, 2.0, 2.0, hit, hitTile, endDistance, endAxis) == RAY_HIT && hit.t < span;
}
#endif

/**
 * A light's shadow map (row `row` of uLightMaps): the share of the four texels round a point's way from the light that say
 * the way meets something before it, each weighed as near the way it is (the card's own comparing, in one read; kept to
 * the face's texels). Slack: half a voxel, and a texel's width where the point is, more on a face the light grazes (a
 * texel's way meets that face a little off the point's).
 * @param facing The cosine between the point's face and the way to the light.
 */
float lightMapShadow(int row, vec3 light, vec3 point, float facing)
{
	vec3 way = point - light;
	vec3 size = abs(way);
	// (the face the way goes through, as LightMapSource lays them out: its axis one way or the other, the next two across;
	// picked with no vector indexed by a number the program works out, which a card's compiler may hold in slow memory)
	vec3 across;
	if (size.x >= size.y && size.x >= size.z) across = vec3(way.yz, way.x < 0.0 ? 1.0 : 0.0) / vec3(size.xx, 1.0);
	else if (size.y >= size.z) across = vec3(way.zx, way.y < 0.0 ? 3.0 : 2.0) / vec3(size.yy, 1.0);
	else across = vec3(way.xy, way.z < 0.0 ? 5.0 : 4.0) / vec3(max(size.zz, vec2(0.001)), 1.0);
	float side = float(uLightMapSide);
	vec2 texel = clamp((across.xy * 0.5 + 0.5) * side, vec2(0.5), vec2(side - 0.5));
	vec2 at = (texel + vec2(across.z, float(row)) * side) / vec2(side * 6.0, side * float(uLightMapRows));
	float span = length(way);
	float grazing = min(sqrt(max(0.0, 1.0 - facing * facing)) / max(facing, 0.02), 24.0);
	float before = span - (0.5 + span * 2.0 / side * (1.0 + grazing));
	return 1.0 - texture(uLightMaps, vec3(at, before / LightMapDepth));
}

/// Is the way from a point to a light blocked? A lamp's, the flashlight's, a flare's, a coloured light's (the sun's: see
/// sunShadowed). With the passes: the lamp pass walks and notes it, the shading takes its answer.
bool shadowed(vec3 from, vec3 to)
{
#if defined(PASSES)
	bool taken = uLampsPassed != 0 && answered(lampAnswers, lampTests);
	++lampTests;
	return taken;
#elif defined(LIGHT_PASS)
	return false; // (not the light pass's to test)
#else
	bool blocked = walkShadow(from, to);
#ifdef LAMP_PASS
	answer(lampAnswers, lampTests++, blocked);
#endif
	return blocked;
#endif
}

/// ... the sun's. With the passes: the light pass walks and notes it, the shading takes its answer.
bool sunShadowed(vec3 from, vec3 to)
{
#if defined(PASSES)
	return false; // (never asked: the shading takes the light pass's share, see sunBlockedFound)
#elif defined(LAMP_PASS)
	return false; // (not the lamp pass's to test)
#else
	return walkShadow(from, to);
#endif
}

/// The share of a lamp's, a coloured light's or a flare's light that its shadow hides at a point: from its shadow map
/// (its row, see lightMapShadow), or with none (-1, or no maps this frame) its ray (from the point to `rayTo`), all or none.
float lightShare(int row, vec3 light, vec3 point, float facing, vec3 rayTo)
{
#ifdef LIGHT_PASS
	return 0.0; // (not the light pass's: it finds the sun's share and the crease only; a Mac's program reads 16 textures at most)
#endif
	if (uLightMapSide > 0 && row >= 0) return lightMapShadow(row, light, point, facing);
	return shadowed(point, rayTo) ? 1.0 : 0.0;
}

float pointLight(vec3 point, vec3 normal, bool shadows)
{
	float light = 0.0;
	// Lamps: only the strongest in reach counts.
	if (uLampCount > 0 && (uNight > 0.3 || uUnderwater != 0))
	{
		int brightestLamp = -1, nextLamp = -1, thirdLamp = -1; // (the second and third strongest: for "Shadows from every light")
		float brightestPower = 0.0, nextPower = 0.0, thirdPower = 0.0;
		for (int lamp = 0; lamp < uLampCount; ++lamp)
		{
			float dx = uLamps[lamp].x - point.x, dy = uLamps[lamp].y - point.y, dz = uLamps[lamp].z - point.z;
			float span = sqrt(dx * dx + dy * dy + dz * dz);
			if (span > LampReach) continue;
			float power = uLamps[lamp].w * (1.0 - span / LampReach) * (1.0 - span / LampReach);
			if (power > brightestPower) { thirdPower = nextPower; thirdLamp = nextLamp; nextPower = brightestPower; nextLamp = brightestLamp; brightestPower = power; brightestLamp = lamp; }
			else if (power > nextPower) { thirdPower = nextPower; thirdLamp = nextLamp; nextPower = power; nextLamp = lamp; }
			else if (power > thirdPower) { thirdPower = power; thirdLamp = lamp; }
		}
		// The strongest lamp alone; with the setting "Shadows from every light", the three strongest in reach (a
		// weaker one's light and shadow are under a shade: a ray for each of sixteen lamps cost a big lit base 19 ms a
		// frame at 1080p): the strongest that lights the point lights it, the strongest it is hidden from darkens it
		// (with one lamp, the same thing). (One loop for both, so the shader holds the shadow ray's walk once here.)
		bool everyLamp = uAllLightShadows != 0;
		int firstLamp = everyLamp ? 0 : brightestLamp, endLamp = everyLamp ? uLampCount : brightestLamp + 1;
		if (brightestLamp < 0 || brightestPower <= 0.03) endLamp = firstLamp;
		float night = uUnderwater != 0 ? 1.0 : uNight, lit = 0.0, dark = 0.0;
		for (int lamp = firstLamp; lamp < endLamp; ++lamp)
		{
			if (lamp != brightestLamp && lamp != nextLamp && lamp != thirdLamp) continue;
			vec3 lampPos = uLamps[lamp].xyz;
			float dx = lampPos.x - point.x, dy = lampPos.y - point.y, dz = lampPos.z - point.z;
			float span = sqrt(dx * dx + dy * dy + dz * dz);
			if (span > LampReach || span < 0.01) continue;
			float power = uLamps[lamp].w * (1.0 - span / LampReach) * (1.0 - span / LampReach);
			if (power <= 0.03) continue;
			vec3 towardsLamp = vec3(dx / span, dy / span, dz / span);
			float facing = normal.x * towardsLamp.x + normal.y * towardsLamp.y + normal.z * towardsLamp.z;
#ifdef RELIEF
			if (facing > 0.0) facing = clamp(facing + dot(reliefTilt, towardsLamp), 0.02, 1.0);
#endif
			float asLit = power * 6.0 * (0.4 + 0.6 * facing) * night, asDark = power * 3.0 * night;
			vec3 nearLamp = vec3(lampPos.x - towardsLamp.x * 4.0, lampPos.y - towardsLamp.y * 4.0, lampPos.z - towardsLamp.z * 4.0);
			if (facing <= 0.0) dark = max(dark, asDark);
			else if (everyLamp && asLit <= lit && asDark <= dark) continue; // (it would change nothing: no ray)
			else if (shadows && lightShare(uLampMap[lamp], lampPos, point, facing, nearLamp) >= 0.5) dark = max(dark, asDark);
			else lit = max(lit, asLit);
		}
		light += lit - dark;
	}
	// The flashlight: the dynamic one a tight spot on the crosshair, the shoulder one a cone; the far light a light
	// standing where the crosshair's line meets the world (FirstPersonView::pointLight has the same).
	// (4: 3DIso's cursor light, as a lamp: brightest at its middle, a light's square law beyond its core, see CursorLightPower)
	// (Its light and the face's turn to it found first, its shadow after, once for all four: the program holds the
	// shadow's look-up once.)
	float flashPower = 0.0, flashFacing = 0.0;
	if (uFlashlight == 3 || uFlashlight == 4)
	{
		vec3 fromLight = point - uFlashlightPos;
		float span = sqrt(fromLight.x * fromLight.x + fromLight.y * fromLight.y + fromLight.z * fromLight.z);
		if (span < (uFlashlight == 4 ? CursorLightReach : AimLightReach))
		{
			float strength;
			if (uFlashlight == 4)
			{
				float outward = span / CursorLightReach, fade = (1.0 - outward * outward) * (1.0 - outward * outward);
				strength = CursorLightPower * CursorLightCore * CursorLightCore / (span * span + CursorLightCore * CursorLightCore) * fade;
			}
			else
			{
				float closeness = 1.0 - span / AimLightReach;
				strength = closeness * closeness * AimLightPower;
			}
			float facing = span > 0.5 ? -(normal.x * fromLight.x + normal.y * fromLight.y + normal.z * fromLight.z) / span : 1.0;
			float power = strength * (0.4 + 0.6 * max(0.0, facing));
			if (power > (uFlashlight == 4 ? CursorLightLeast : 0.25) && facing > 0.0)
			{
				flashPower = power;
				flashFacing = facing;
			}
		}
	}
	else if (uFlashlight == 2)
	{
		float range = 16.0 * 20.0;
		vec3 fromLight = point - uFlashlightPos;
		float span = sqrt(fromLight.x * fromLight.x + fromLight.y * fromLight.y + fromLight.z * fromLight.z);
		if (span > 0.5 && span < range)
		{
			float cosine = (fromLight.x * uForwardInVoxels.x + fromLight.y * uForwardInVoxels.y + fromLight.z * uForwardInVoxels.z) / span;
			if (cosine > 0.914)
			{
				float beam = smoothStep(0.974, 0.990, cosine) + 0.18 * smoothStep(0.914, 0.974, cosine);
				float falloff = 1.0 - 0.85 * span / range;
				float facing = -(normal.x * fromLight.x + normal.y * fromLight.y + normal.z * fromLight.z) / span;
#ifdef RELIEF
				if (facing > 0.0) facing = clamp(facing - dot(reliefTilt, fromLight) / span, 0.02, 1.0);
#endif
				float power = beam * falloff * falloff * 13.0 * (0.4 + 0.6 * max(0.0, facing));
				if (power > 0.25 && facing > 0.0)
				{
					flashPower = power;
					flashFacing = facing;
				}
			}
		}
	}
	else if (uFlashlight == 1)
	{
		float range = 16.0 * 14.0;
		vec3 fromLight = point - uFlashlightPos;
		float span = sqrt(fromLight.x * fromLight.x + fromLight.y * fromLight.y + fromLight.z * fromLight.z);
		if (span > 0.5 && span < range)
		{
			float cosine = (fromLight.x * uForwardInVoxels.x + fromLight.y * uForwardInVoxels.y + fromLight.z * uForwardInVoxels.z) / span;
			if (cosine > 0.8)
			{
				float cone = smoothStep(0.8, 0.96, cosine);
				float falloff = 1.0 - span / range;
				float facing = -(normal.x * fromLight.x + normal.y * fromLight.y + normal.z * fromLight.z) / span;
#ifdef RELIEF
				if (facing > 0.0) facing = clamp(facing - dot(reliefTilt, fromLight) / span, 0.02, 1.0);
#endif
				float power = cone * falloff * falloff * 10.0 * (0.35 + 0.65 * max(0.0, facing));
				if (power > 0.25 && facing > 0.0)
				{
					flashPower = power;
					flashFacing = facing;
				}
			}
		}
	}
	if (flashPower > 0.0) light += flashPower * (1.0 - (shadows ? lightShare(uFlashlightMap, uFlashlightPos, point, flashFacing, uFlashlightPos) : 0.0));
	return light;
}

#ifdef COLORED_LIGHTS
/**
 * The coloured lights' share of a point's full colour (setting "Coloured lights": a shot in flight, an explosion, a
 * fire, a muzzle flash): each in reach that the face looks towards adds the surface's own colour in the light's, by
 * the square of how near it is; and, with shadows on, only where it is in sight.
 * @param rgb The point's colour so far (0..255 each).
 * @param surface The surface's own colour, unshaded.
 */
vec3 coloredLight(vec3 rgb, vec3 surface, vec3 point, vec3 normal)
{
	for (int light = 0; light < uColorLightCount; ++light)
	{
		vec3 towards = uColorLightAt[light].xyz - point;
		float span = length(towards), reach = uColorLightAt[light].w;
		if (span >= reach) continue;
		float facing = span > 0.5 ? dot(normal, towards) / span : 1.0;
		if (facing <= 0.0) continue;
#ifdef RELIEF
		if (span > 0.5) facing = clamp(facing + dot(reliefTilt, towards) / span, 0.02, 1.0);
#endif
		float power = (1.0 - span / reach) * (1.0 - span / reach) * uColorLightOf[light].w * (0.35 + 0.65 * facing);
		if (power < 0.02) continue;
		float hidden = uShadows != 0 && span > 6.0 ? lightShare(uColorLightMap[light], uColorLightAt[light].xyz, point, facing, uColorLightAt[light].xyz - towards / span * 3.0) : 0.0;
		if (hidden >= 1.0) continue;
		rgb += (surface * 0.9 + vec3(40.0)) * uColorLightOf[light].rgb * power * (1.0 - hidden);
	}
	return min(rgb, vec3(255.0));
}

#endif
float flareLight(vec3 point, vec3 normal, bool shadows)
{
	// Every flare in reach, strongest first; the strongest one or two get a shadow ray.
	float powers[8];
	int order[8];
	int count = 0;
	float darkness = uUnderwater != 0 ? 0.6 : 0.3 + 0.7 * uNight;
	for (int flare = 0; flare < uFlareCount && count < 8; ++flare)
	{
		float dx = uFlares[flare].x - point.x, dy = uFlares[flare].y - point.y, dz = uFlares[flare].z - point.z;
		float span = sqrt(dx * dx + dy * dy + dz * dz);
		if (span > FlareReach || span < 0.01) continue;
		float power = (1.0 - span / FlareReach) * (1.0 - span / FlareReach) * uFlares[flare].w * uFlareFlicker[flare] * darkness;
		float facing = (normal.x * dx + normal.y * dy + normal.z * dz) / span;
		if (facing <= 0.0) continue;
#ifdef RELIEF
		facing = clamp(facing + (reliefTilt.x * dx + reliefTilt.y * dy + reliefTilt.z * dz) / span, 0.02, 1.0);
#endif
		power *= 0.4 + 0.6 * facing;
		if (power < 0.02) continue;
		powers[flare] = power;
		order[count] = flare;
		++count;
	}
	for (int sorted = 1; sorted < count; ++sorted)
	{
		for (int rank = sorted; rank > 0 && powers[order[rank - 1]] < powers[order[rank]]; --rank)
		{
			int swapped = order[rank - 1]; order[rank - 1] = order[rank]; order[rank] = swapped;
		}
	}
	for (int rank = 0; rank < count && (rank < 2 || uAllLightShadows != 0); ++rank) // (setting "Shadows from every light": every flare gets its ray)
	{
		vec3 flareAt = uFlares[order[rank]].xyz;
		if (!shadows || powers[order[rank]] < 0.08 || lightShare(uFlareMap[order[rank]], flareAt, point, dot(normal, normalize(flareAt - point)), flareAt) < 0.5)
		{
			return powers[order[rank]];
		}
	}
	return 0.0;
}

bool underRock(float height)
{
	return uEnclosed != 0 || height <= GroundTop + float(uSurfaceLevel) * 24.0;
}

bool indoorsAt(vec3 point)
{
	if (underRock(point.z))
	{
		return true;
	}
	int tileX = int(floor(point.x / 16.0)), tileY = int(floor(point.y / 16.0));
	if (tileX < 0 || tileY < 0 || tileX >= uSize.x || tileY >= uSize.y)
	{
		return false;
	}
	int tileZ = clamp(int(floor(point.z / 24.0)), 0, uSize.z - 1);
	return (tileLightTexel((tileZ * uSize.y + tileY) * uSize.x + tileX).z & 0x20000u) != 0u;
}

float waveHeight(float x, float y, float span)
{
	float height = 0.0;
	for (int train = 0; train < 3; ++train)
	{
		float share = WaveTrains[train * 3], fadeFrom = WaveTrains[train * 3 + 1], fadeTo = WaveTrains[train * 3 + 2];
		if (span >= fadeTo)
		{
			continue;
		}
		float fade = span <= fadeFrom ? 1.0 : (fadeTo - span) / (fadeTo - fadeFrom);
		float bend = texelFetch(uWaveSine, int(x * uWaveSteps[train * 6 + 3] + y * uWaveSteps[train * 6 + 4]) & (WaveSineSteps - 1)).r * uWaveSteps[train * 6 + 5];
		int stride = int(x * uWaveSteps[train * 6] + y * uWaveSteps[train * 6 + 1] + uWaveSteps[train * 6 + 2] + bend);
		height += texelFetch(uWaveSine, stride & (WaveSineSteps - 1)).r * share * fade;
	}
	return height;
}

// Recessed UAC rotor. Match fanColor in FirstPersonViewRayCasting.cpp.
uint fanColor(vec2 p, vec2 inset, uint housing)
{
	float rim = dot(p, p);
	if (rim > 52.0) return housing;
	if (rim > 46.0) return p.y < -3.0 ? 243u : p.y < 2.0 ? 246u : 250u;
	if (rim > 40.0) return p.y > 2.0 ? 245u : 251u;
	p += inset;
	float r = dot(p, p);
	if (r > 36.0) return p.y > 0.0 ? 248u : 252u;
	if (r < 2.25)
	{
		if (r < 0.2 || r > 1.65) return 252u;
		return p.y < -0.4 ? 242u : p.y < 0.4 ? 245u : 248u;
	}
	vec2 blade = floor(vec2(dot(p, uFanTurn), p.y * uFanTurn.x - p.x * uFanTurn.y) * 4.0) + 0.5;
	float span = abs(blade.x);
	float across = sign(blade.x) * blade.y - span * span * 0.009;
	float halfWidth = 2.0 + span * 0.24;
	if (abs(across) > halfWidth || span > 22.0)
	{
		float brace = abs(abs(p.x) - abs(p.y));
		return brace < 0.35 ? 249u : brace < 0.8 ? 251u : 253u;
	}
	if (across < 1.25 - halfWidth) return 241u;
	if (across > halfWidth - 1.5) return 249u;
	return uint(245 + int(across * 0.38 + p.y * 0.32));
}

uint waterColor(float x, float y, float span, int pixelX, int pixelY, out float shade)
{
	float height = waveHeight(x, y, span);
	shade = WaveShades * (1.0 - height);
	float threshold = dither(pixelX + 3, pixelY + 1);
	if (height > FoamFrom && (height - FoamFrom) / (1.0 - FoamFrom) > threshold)
	{
		return scene(SceneWater + 2);
	}
	if (-height > DeepFrom && (-height - DeepFrom) / (1.0 - DeepFrom) > threshold)
	{
		return scene(SceneWater + 1);
	}
	return scene(SceneWater);
}

uint rockColor(float alongU, float alongV, int face, float span, int pixelX, int pixelY)
{
	float mottle = valueNoise(alongU / 12.0, alongV / 9.0) * 0.65 + valueNoise(alongU / 3.0, alongV / 3.0) * 0.35;
	uint rock = scene(SceneRockBase) != 0u ? scene(SceneRockBase) : scene(SceneRock);
	int darkest = 12 - int(rock & 15u);
	int lit = min(darkest - RockMottleShades, int(float(uAmbient) * 0.5 + uFaceShade[face]));
	int shades = min(darkest, lit + int(mottle * float(RockMottleShades) + dither(pixelX, pixelY)));
	return hazeColor(shadeColor(rock, shades), terrainHaze(span), pixelX + 2, pixelY + 1);
}

uint airlessSkyColor(vec3 rayDirection, int pixelX, int pixelY)
{
	float daylight = 1.0 - uNight;
	if (uSky == SkyOrbit && rayDirection.z < -OrbitEarthEdge + OrbitAirGlow)
	{
		float below = -rayDirection.z;
		if (below < OrbitEarthEdge)
		{
			float glow = (below - (OrbitEarthEdge - OrbitAirGlow)) / OrbitAirGlow * (daylight > 0.4 ? 1.0 : 0.4);
			return glow > dither(pixelX, pixelY) ? scene(SceneEarth + 3) : scene(SceneSky);
		}
		if (daylight <= 0.4)
		{
			return scene(SceneEarth + 1);
		}
		float planeX = rayDirection.x / below * 1.4 + uCloudTime * 0.012, planeY = rayDirection.y / below * 1.4;
		if (smoothStep(OrbitEarthEdge + 0.08, OrbitEarthEdge, below) > dither(pixelX + 1, pixelY + 2))
		{
			return scene(SceneEarth + 3);
		}
		return cloudNoise(planeX, planeY) > 0.56 ? scene(SceneEarth + 2) : scene(SceneEarth);
	}
	float sunDot = dot(rayDirection, uSunDir);
	if (daylight > 0.4 && sunDot > 0.9995)
	{
		return scene(SceneSun);
	}
	if (uSky == SkyMoon)
	{
		float along = dot(rayDirection, MoonEarthDirection);
		if (along > MoonEarthCos)
		{
			vec3 across = (rayDirection - MoonEarthDirection * along) / MoonEarthSin;
			float acrossSquared = across.x * across.x + across.y * across.y + across.z * across.z;
			float facing = sqrt(max(0.0, 1.0 - acrossSquared));
			vec3 normal = across - MoonEarthDirection * facing;
			float sunlit = dot(normal, uSunDir);
			if (sunlit < 0.1 * dither(pixelX, pixelY))
			{
				return scene(SceneEarth + 1);
			}
			if (acrossSquared > 0.82)
			{
				return scene(SceneEarth + 3);
			}
			return cloudNoise(across.x * 3.0 + 7.0, across.y * 3.0 + across.z * 3.0) > 0.55 ? scene(SceneEarth + 2) : scene(SceneEarth);
		}
	}
	if (uSky != SkyMoon || rayDirection.z > 0.0)
	{
		uint cellHash = starCell(rayDirection) % 1000u;
		if (cellHash < 6u)
		{
			return scene(SceneStar);
		}
		if (cellHash < 18u)
		{
			return scene(SceneFaintStar);
		}
	}
	return scene(SceneSky);
}

uint skyColor(vec3 rayDirection, int pixelX, int pixelY)
{
	if (airless())
	{
		return airlessSkyColor(rayDirection, pixelX, pixelY);
	}
	float elevation = max(rayDirection.z, 0.0);
	float gradient = pow(elevation, 0.6) * 31.0;
	if (uOvercast != 0 || uSky == SkyVoid)
	{
		float layerDistance = 1.0 / max(elevation, 0.06);
		float drift = uCloudTime * (uSky == SkyVoid ? 0.01 : 0.05);
		float deck = cloudNoise(rayDirection.x * layerDistance * 0.9 + drift, rayDirection.y * layerDistance * 0.9 + drift * 0.4);
		float mottle = (deck - 0.5) * 2.0 * CloudDeckMottle * smoothStep(0.0, 0.3, elevation);
		if (uSmoothLight != 0)
		{
			float band = clamp(gradient + mottle, 0.0, 31.0);
			fullColor = mix(paletteRgb(scene(SceneSky + int(band))), paletteRgb(scene(SceneSky + min(31, int(band) + 1))), band - floor(band));
			fullColorSet = true;
		}
		return scene(SceneSky + clamp(int(gradient + mottle + dither(pixelX, pixelY)), 0, 31));
	}
	uint color = scene(SceneSky + clamp(int(gradient + dither(pixelX, pixelY)), 0, 31));
	// (In full colour, setting "Smooth light": the sky's bands and the clouds' edges blended; the sun, the moon and the stars as they are.)
	vec3 skyRgb = vec3(0.0);
	if (uSmoothLight != 0)
	{
		float band = clamp(gradient, 0.0, 31.0);
		skyRgb = mix(paletteRgb(scene(SceneSky + int(band))), paletteRgb(scene(SceneSky + min(31, int(band) + 1))), band - floor(band));
		fullColor = skyRgb;
		fullColorSet = true;
	}
	if (uUnderwater != 0)
	{
		return color;
	}
	float daylight = 1.0 - uNight;
	float sunDot = dot(rayDirection, uSunDir);
	if (daylight > 0.4 && sunDot > (uSky == SkyMars ? 0.9998 : 0.9995))
	{
		fullColorSet = false;
		return scene(SceneSun);
	}
	if (uNight > 0.4 && uSky != SkyMars)
	{
		float moonDot = dot(rayDirection, uMoonDir);
		if (moonDot > 0.9992)
		{
			fullColorSet = false;
			return scene(SceneMoon);
		}
	}
	if (elevation > 0.02 && uNight < 0.9 && uSky != SkyMars)
	{
		float layerDistance = 1.0 / max(elevation, 0.06);
		float cloudU = rayDirection.x * layerDistance * 1.6 + uCloudTime * 0.02;
		float cloudV = rayDirection.y * layerDistance * 1.6;
		float density = cloudNoise(cloudU, cloudV);
		float coverage = smoothStep(0.52, 0.72, density) * smoothStep(0.02, 0.2, elevation);
		if (uSmoothLight != 0 && coverage > 0.0)
		{
			float level = clamp((0.8 - density) * 10.0, 0.0, 7.0);
			vec3 cloudRgb = mix(paletteRgb(scene(SceneCloud + int(level))), paletteRgb(scene(SceneCloud + min(7, int(level) + 1))), level - floor(level));
			fullColor = mix(skyRgb, cloudRgb, coverage);
		}
		if (coverage > dither(pixelX + 1, pixelY + 3))
		{
			float darkness = clamp((0.8 - density) * 10.0, 0.0, 7.0);
			return scene(SceneCloud + clamp(int(darkness + dither(pixelX, pixelY)), 0, 7));
		}
	}
	if (uNight > 0.5 && elevation > 0.03)
	{
		uint cellHash = starCell(rayDirection);
		if ((cellHash % 1000u) < 6u)
		{
			fullColorSet = false;
			return scene(SceneStar);
		}
	}
	return color;
}

#ifdef REFLECTIONS
/**
 * The sky's full colour a way (for a reflection; the pixel's own full colour is left as it was).
 */
vec3 skyRgbTowards(vec3 direction, int pixelX, int pixelY)
{
	bool wasSet = fullColorSet;
	vec3 kept = fullColor;
	fullColorSet = false;
	uint sky = skyColor(direction, pixelX, pixelY);
	vec3 rgb = fullColorSet ? fullColor : paletteRgb(sky);
	fullColorSet = wasSet;
	fullColor = kept;
	return rgb;
}

const float PondSwell = 0.35; // still water's ripples, of the sea's waves (see seaMirror)
const float ScreenSwell = 1.0, ScreenMirrorLeast = 0.35, ScreenMirrorMost = 0.75; // a liquid screen's ripples, and how much of it is the mirrored picture, seen straight on and looked along (see screenMirror)
const float GlassMirror = 0.2, GlassMirrorMost = 0.85; // window glass: how much of it is the mirrored picture, seen straight on and at the most

/**
 * The way the sea mirrors a ray at a point (setting "Reflections"): off the water's face, tilted by the waves' slope
 * there, never down into it; and how much of the mirrored picture shows, more the flatter the ray meets the water.
 */
vec3 seaMirror(vec3 rayDirection, float x, float y, float span, float swell, out float share)
{
	// (swell: 1 the sea's waves; less, still water's ripples, a pond's or a swamp's)
	float slopeX = waveHeight(x + 1.0, y, span) - waveHeight(x - 1.0, y, span), slopeY = waveHeight(x, y + 1.0, span) - waveHeight(x, y - 1.0, span);
	vec3 waterNormal = normalize(vec3(-slopeX * 0.5 * swell, -slopeY * 0.5 * swell, 1.0));
	vec3 mirrored = reflect(rayDirection, waterNormal);
	mirrored.z = max(mirrored.z, 0.03);
	float glancing = 1.0 - clamp(-dot(rayDirection, waterNormal), 0.0, 1.0);
	share = 0.1 + 0.65 * glancing * glancing * glancing;
	return normalize(mirrored);
}

/**
 * The way a liquid screen mirrors a ray at a point (setting "Liquid screens", with "Reflections"; a player, GitHub issue
 * #261: "this trippy water effect" on the alien entertainment panels, "supposed to make you feel weird looking at"): as
 * still water standing on end, off the screen's face tilted by the waves running over it, along the wall and up; more
 * of the mirrored picture the more the face is looked along, and a good deal of it straight on, so the show swims.
 */
vec3 screenMirror(vec3 rayDirection, vec3 faceNormal, vec3 point, float span, out float share)
{
	vec3 ray = normalize(rayDirection);
	vec3 alongAxis = faceNormal.x != 0.0 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
	float along = dot(point, alongAxis), up = point.z;
	float slopeAlong = waveHeight(along + 1.0, up, span) - waveHeight(along - 1.0, up, span), slopeUp = waveHeight(along, up + 1.0, span) - waveHeight(along, up - 1.0, span);
	vec3 screenNormal = normalize(faceNormal - (alongAxis * slopeAlong + vec3(0.0, 0.0, slopeUp)) * 0.5 * ScreenSwell);
	vec3 mirrored = reflect(ray, screenNormal);
	float outward = dot(mirrored, faceNormal);
	if (outward < 0.03) mirrored += faceNormal * (0.03 - outward); // (never into the wall)
	float glancing = 1.0 - clamp(-dot(ray, screenNormal), 0.0, 1.0);
	share = ScreenMirrorLeast + (ScreenMirrorMost - ScreenMirrorLeast) * glancing * glancing;
	return normalize(mirrored);
}

/**
 * The way a glass screen mirrors a ray (the mod's table `glassScreens:`, with "Reflections"; a player, GitHub issue #301,
 * of the UFOs' navigation screens: "reflective like glass, but NOT trippy"): off its flat face, as a window pane does,
 * a little of the mirrored picture straight on and more looked along (GlassMirror, GlassMirrorMost); the show under the
 * glass stands still.
 */
vec3 glassScreenMirror(vec3 rayDirection, vec3 faceNormal, out float share)
{
	vec3 ray = normalize(rayDirection);
	vec3 mirrored = reflect(ray, faceNormal);
	float outward = dot(mirrored, faceNormal);
	if (outward < 0.03) mirrored += faceNormal * (0.03 - outward); // (never into the wall)
	float glancing = 1.0 - clamp(-dot(ray, faceNormal), 0.0, 1.0);
	share = min(GlassMirrorMost, GlassMirror + (1.0 - GlassMirror) * glancing * glancing);
	return normalize(mirrored);
}

/**
 * A unit in a mirror (setting "Reflections": window glass, still water and metal mirror the units as well as the world):
 * the nearest unit a mirrored ray meets before what it met of the world. Each unit is an upright card through the middle
 * of where it stands, turned square to where the ray comes from across the map, with the unit's own drawing of the side
 * seen from there, of its eight (see FirstPersonView::mirrorUnits for the numbers; FirstPerson::cardRay for the same
 * test on the CPU, which the lines of fire use). Lit as the unit is where it stands, a little darker with the way.
 */
bool mirrorUnit(vec3 origin, vec3 direction, float reach, out vec3 rgb)
{
	rgb = vec3(0.0);
	if (uMirrorUnits < 0) return false;
	bool shown = false;
	int count = texelFetch(uMirrors, uMirrorUnits).r;
	for (int index = 0; index < count; ++index)
	{
		int record = uMirrorUnits + 1 + index * MirrorUnitNumbers;
		// (one number for where it stands: most units are nowhere near the ray, and are done with here)
		int place = texelFetch(uMirrors, record).r;
		vec2 towards = origin.xy - vec2(float(place & 65535), float((place >> 16) & 65535)) / 16.0;
		float away = length(towards);
		if (away < 1.0) continue;
		towards /= away;
		float closing = -dot(direction.xy, towards);
		if (closing < 0.0001) continue;
		float along = away / closing;
		if (along >= reach) continue;
		float across = along * dot(direction.xy, vec2(towards.y, -towards.x));
		if (abs(across) > float(SpriteBufferSize / 2) * SpritePixelX) continue;
		float rowHeight = float(texelFetch(uMirrors, record + 3).r) / 1024.0;
		int marks = texelFetch(uMirrors, record + 4).r;
		int anchorRow = (marks >> 8) & 255;
		int column = int(floor(float(marks & 255) + across / (SpritePixelX * rowHeight)));
		int row = int(floor(float(anchorRow) - (origin.z + direction.z * along - float(texelFetch(uMirrors, record + 1).r) / 16.0) / rowHeight));
		if (column < 0 || row < 0 || column >= SpriteBufferSize || row >= SpriteBufferSize || (row >= anchorRow && (marks & 65536) == 0)) continue;
		int side = int(mod(floor((atan(towards.y, towards.x) * 57.29577951 + 90.0) / 45.0 + 0.5), 8.0));
		int four = texelFetch(uMirrors, uMirrorUnits + texelFetch(uMirrors, record + 5).r + (side * SpriteBufferSize + row) * (SpriteBufferSize / 4) + (column >> 2)).r;
		int color = (four >> ((column & 3) * 8)) & 255;
		if (color == 0) continue;
		float unitShade = max(0.0, float((marks >> 20) & 15) + distanceShade(along) + 1.5);
		rgb = mix(paletteRgb(uint((color & 240) | min(15, (color & 15) + int(unitShade)))),
			paletteRgb(uint((color & 240) | min(15, (color & 15) + int(unitShade) + 1))), unitShade - floor(unitShade));
		reach = along;
		shown = true;
	}
	return shown;
}

#endif
uint colorOutsideMap(vec3 rayOrigin, vec3 rayDirection, float tExit, int exitAxis, int pixelX, int pixelY, out float depth, out bool wet)
{
	wet = false;
	vec3 exitPoint = rayOrigin + rayDirection * tExit;
	float alongBorder = exitAxis == 0 ? exitPoint.y : exitPoint.x;
	float surfaceTop = GroundTop + float(uSurfaceLevel) * 24.0;
	bool inSpace = uSky == SkySpace || uSky == SkyOrbit;
	// #354. Match the CPU's ceiling at the top face, leaving the sky between rooms.
	if (uHasLining != 0 && exitAxis == 2 && rayDirection.z > 0.0)
	{
		ivec2 cell = clamp(ivec2(floor(exitPoint.xy / 16.0)), ivec2(0), uSize.xy - 1);
		uint paint = tileLightTexel(((uSize.z - 1) * uSize.y + cell.y) * uSize.x + cell.x).z >> 24;
		if (paint != 0u)
		{
			depth = tExit;
			ivec2 panel = ivec2(floor(exitPoint.xy)) & ivec2(31);
			int seam = panel.x == 0 || panel.y == 0 ? 1 : 0;
			int shade = min(12 - int(paint & 15u), int(float(uAmbient) * 0.5 + uFaceShade[5])) + seam;
			return hazeColor(shadeColor(paint, shade), terrainHaze(tExit), pixelX + 2, pixelY + 1);
		}
	}
	if (!inSpace && (exitAxis != 2 ? exitPoint.z < surfaceTop : uEnclosed != 0))
	{
		depth = tExit;
		int face = exitAxis == 2 ? 5 : exitAxis * 2 + (rayDirection[exitAxis] > 0.0 ? 1 : 0);
		return exitAxis == 2 ? rockColor(exitPoint.x, exitPoint.y, face, tExit, pixelX, pixelY)
			: rockColor(alongBorder, exitPoint.z / ZScale, face, tExit, pixelX, pixelY);
	}
	if (!inSpace && exitAxis != 2 && exitPoint.z >= surfaceTop && exitPoint.z < float(uSurfaceLevel + 1) * 24.0)
	{
		int edgeX = clamp(int(floor(exitPoint.x / 16.0)), 0, uSize.x - 1);
		int edgeY = clamp(int(floor(exitPoint.y / 16.0)), 0, uSize.y - 1);
		if ((texelFetch(uTiles, (edgeY * uSize.x + edgeX) * 4 + 1).w & 4u) != 0u) // ShipHull
		{
			int face = exitAxis * 2 + (rayDirection[exitAxis] > 0.0 ? 1 : 0);
			uint color = 0u;
			int hullZ = clamp(int(floor(exitPoint.z)) - uSurfaceLevel * 24, 0, 23), hullU = int(floor(alongBorder)) & 15;
			for (int into = 0; uHullModel != 0 && into < 16 && color == 0u; ++into)
				color = modelColor(uint(uHullModel), uHullAcross == 0 ? ivec3(hullU, into, hullZ) : ivec3(into, hullU, hullZ));
			if (color != 0u)
			{
				depth = tExit;
				return hazeColor(shadeColor(color, int(float(uAmbient) * 0.5 + uFaceShade[face] + dither(pixelX, pixelY))), terrainHaze(tExit), pixelX + 2, pixelY + 1);
			}
		}
	}
	float tapeBottom = surfaceTop + 8.0;
	bool tape = uDiscreetEdge == 0 && !inSpace;
	float borderShade = float(uAmbient) * 0.5;
	float pastLastPost = alongBorder - floor(alongBorder / 64.0) * 64.0;
	if (tape && pastLastPost < 1.5 && exitPoint.z >= surfaceTop && exitPoint.z < surfaceTop + 17.0)
	{
		depth = tExit;
		return shadeColor(scene(ScenePost), int(borderShade + (exitAxis == 0 ? 1.0 : 2.0) + dither(pixelX, pixelY)));
	}
	if (tape && exitPoint.z >= tapeBottom && exitPoint.z < tapeBottom + 7.0)
	{
		depth = tExit;
		int tapeRow = int(exitPoint.z - tapeBottom);
		uint color = scene(SceneTapeBlack);
		if (tapeRow > 0 && tapeRow < 6)
		{
			bool readsBackwards = exitAxis == 0 ? rayDirection.x < 0.0 : rayDirection.y > 0.0;
			float alongText = floor(readsBackwards ? -alongBorder : alongBorder);
			float textLength = float(TapeTextLength * 4);
			int textColumn = int(alongText - floor(alongText / textLength) * textLength);
			int glyph = TapeText[textColumn / 4], glyphColumn = textColumn % 4;
			bool ink = glyphColumn < 3 && (TapeFont[glyph * 5 + 5 - tapeRow] & (4 >> glyphColumn)) != 0;
			color = ink ? scene(SceneTapeBlack) : scene(SceneTapeYellow);
		}
		return shadeColor(color, int(borderShade + dither(pixelX, pixelY)));
	}
	if (rayDirection.z < 0.0 && uGroundModel != 0)
	{
		float groundDistance = (surfaceTop - rayOrigin.z) / rayDirection.z;
		if (groundDistance >= tExit)
		{
			depth = groundDistance;
			float groundX = rayOrigin.x + rayDirection.x * groundDistance;
			float groundY = rayOrigin.y + rayDirection.y * groundDistance;
			uint ground = uint(uGroundModel);
			if (uWaterModel != 0)
			{
				// SeaBeyondX / SeaBeyondY. At corners keep the two coasts independent.
				ivec2 cell = ivec2(floor(vec2(groundX, groundY) / 16.0));
				ivec2 edge = clamp(cell, ivec2(0), uSize.xy - 1);
				uint beyond = (cell.x != edge.x ? 1u : 0u) | (cell.y != edge.y ? 2u : 0u);
				if ((texelFetch(uTiles, (edge.y * uSize.x + edge.x) * 4 + 1).w & beyond) != 0u) ground = uint(uWaterModel);
			}
			bool groundIsWater = (texelFetch(uModelInfo, int(ground)).x & 8u) != 0u;
			wet = groundIsWater;
			uint color;
			float waveShade = 0.0;
			if (groundIsWater && scene(SceneWater) != 0u)
			{
				color = waterColor(groundX, groundY, groundDistance, pixelX, pixelY, waveShade);
			}
			else
			{
				ivec2 spot = ivec2(int(floor(groundX)) & 15, int(floor(groundY)) & 15);
				color = modelColor(ground, ivec3(spot, 1));
				if (color == 0u) color = modelColor(ground, ivec3(spot, 0));
			}
			// #372. Same edge-light falloff and local lights as colorOutsideMap.
			float place = float(uAmbient);
			if (groundIsWater && uUnderwater == 0)
			{
				vec2 xy = vec2(groundX, groundY);
				vec2 edge = clamp(xy, vec2(0), vec2(uSize.xy) * 16.0 - 0.001);
				float beyond = dot(xy - edge, xy - edge);
				ivec2 cell = ivec2(edge / 16.0);
				int z = clamp(uSurfaceLevel, 0, uSize.z - 1);
				if (beyond < 1024.0 && (tileLightTexel((z * uSize.y + cell.y) * uSize.x + cell.x).z & 1u) != 0u)
				{
					float glow;
					place = mix(lightAt(vec3(edge, surfaceTop + 1.5), glow), place, smoothStep(0.0, 32.0, sqrt(beyond)));
				}
				if (beyond < 65536.0)
				{
					vec3 point = vec3(xy, surfaceTop + 1.5), up = vec3(0, 0, 1);
					place -= pointLight(point, up, uShadows != 0);
					if (uFlareCount > 0) place -= 10.0 * flareLight(point, up, uShadows != 0);
				}
			}
			float shade = place + uFaceShade[4] + waveShade + distanceShade(groundDistance);
			if (groundIsWater && uUnderwater == 0) shade = keptDetail(shade, place, color);
			int shades = int(max(0.0, shade + dither(pixelX, pixelY)));
			float blackShare = clamp((place - DarkOverflowFrom) / (DarkOverflowTo - DarkOverflowFrom), 0.0, 1.0);
			int darkest = groundIsWater ? max(int(color & 15u), WaterDarkestShade) : 15;
			uint unlit = color;
			bool pastGroup = !groundIsWater && int(color & 15u) + shades > 15;
			color = pastGroup ? fadedToBlack(color | 15u, blackShare, dither(pixelX + 1, pixelY + 2))
				: blackShare > dither(pixelX + 1, pixelY + 2) ? shadedOrBlack(color, shades) : shadedColor(color, min(darkest, int(color & 15u) + max(0, shades)) - int(color & 15u));
			float haze = uUnderwater != 0 ? smoothStep(uMaxDistance * 0.12, uMaxDistance * 0.65, groundDistance)
				: smoothStep(uMaxDistance * hazeStart() * 0.67, uMaxDistance * 1.6, groundDistance);
#ifdef REFLECTIONS
			bool mirrors = uReflections != 0 && groundIsWater && uUnderwater == 0;
#else
			bool mirrors = false;
#endif
#ifdef MIRROR_FLAGS
			if (uReflections != 0 && groundIsWater && uUnderwater == 0) mirrorWanted = true;
#endif
			if (uSmoothLight != 0 || mirrors)
			{
				// (In full colour: the shade's fraction, the black of a dark place and the haze blended, as shadeHit does;
				// and the sea past the map's edge mirrors the sky.)
				float exact = max(0.0, shade);
				if (uSmoothLight == 0) exact = floor(exact + dither(pixelX, pixelY));
				int low = int(exact);
				vec3 rgb = mix(shadedRgb(unlit, min(darkest, int(unlit & 15u) + low) - int(unlit & 15u)), shadedRgb(unlit, min(darkest, int(unlit & 15u) + low + 1) - int(unlit & 15u)), exact - float(low));
				if (blackShare > 0.0) rgb = mix(rgb, mix(shadedOrBlackRgb(unlit, low), shadedOrBlackRgb(unlit, low + 1), exact - float(low)), blackShare);
#ifdef REFLECTIONS
				if (mirrors)
				{
					float share;
					vec3 mirrored = seaMirror(rayDirection, groundX, groundY, groundDistance, 1.0, share);
					rgb = mix(rgb, skyRgbTowards(mirrored, pixelX, pixelY), share);
				}
#endif
				float hazeShare = uSmoothLight != 0 ? haze : float(clamp(int(haze * float(HazeSteps) + dither(pixelX + 2, pixelY + 1)), 0, HazeSteps)) / float(HazeSteps);
				fullColor = mix(rgb, paletteRgb(scene(SceneHaze)), hazeShare);
				fullColorSet = true;
			}
			return hazeColor(color, haze, pixelX + 2, pixelY + 1);
		}
	}
	depth = Infinity;
	return skyColor(rayDirection, pixelX, pixelY);
}

/**
 * What a ray shows that leaves the map through its bottom: the earth's colour (the sky in space), and how far that is.
 */
uint colorUnderMap(vec3 rayOrigin, vec3 rayDirection, float endDistance, int pixelX, int pixelY, out float depth)
{
	if (uSky == SkySpace || uSky == SkyOrbit)
	{
		depth = Infinity;
		return skyColor(rayDirection, pixelX, pixelY);
	}
	float bottomX = rayOrigin.x + rayDirection.x * endDistance, bottomY = rayOrigin.y + rayDirection.y * endDistance;
	uint earth = uGroundModel != 0 ? modelColor(uint(uGroundModel), ivec3(int(floor(bottomX)) & 15, int(floor(bottomY)) & 15, 0)) : 0u;
	depth = endDistance;
	return earth != 0u ? shadeColor(earth, min(12 - int(earth & 15u), 6 + int(dither(pixelX, pixelY)))) : scene(SceneUnexplored);
}

// A steady UFO model's open faces at a voxel (VoxelModel::exposed), 0 on any other model.
uint exposedAt(uvec4 info, ivec3 voxel)
{
	return info.w == 0u ? 0u : texelFetch(uModelExposed, int(info.w) * 6144 + (voxel.z * 16 + voxel.y) * 16 + voxel.x).r;
}

// A diagonal wall's side as a mirror (a UFO's metal, window glass; a tester, GitHub issue #291: "Suggestion for DIAGONAL
// walls which stagger back and forth on voxels, to actually have reflection facing diagonal, as if the surface is flat
// reflective surface, even if the surface isn't actually flat?"): the flat slanted face its voxels step along, turned to
// the eye, whichever voxel's face the ray met. Off each voxel's own face the mirrored picture was cut into steps.
// slant: the model's (its info's bits 6 and 7, see FirstPersonView::diagonalWallOf), 1 or 2.
vec3 slantNormal(uint slant, vec3 rayDirection)
{
	vec3 slanted = slant == 1u ? vec3(0.70710678, -0.70710678, 0.0) : vec3(0.70710678, 0.70710678, 0.0);
	return dot(slanted, rayDirection) > 0.0 ? -slanted : slanted;
}

#ifdef REFLECTIONS
// The slant of the diagonal pane whose glass is at a point (see slantNormal), 0 for other glass or none: the tile's
// object's, the games' diagonal shapes being objects all. Looked up here, for a pane's mirror alone: kept by the voxel
// walk, or looked for in all four parts, it cost every picture a hundredth of its rays' time, panes or none.
uint paneSlant(vec3 point)
{
	ivec3 voxel = ivec3(floor(point)), tileAt = voxel / CellVoxels;
	if (any(lessThan(voxel, ivec3(0))) || any(greaterThanEqual(tileAt, uSize))) return 0u;
	ivec3 local = voxel - tileAt * CellVoxels;
	uint object = texelFetch(uTiles, ((tileAt.z * uSize.y + tileAt.y) * uSize.x + tileAt.x) * 4).y >> 16;
	if (object == 0u || ((modelRow(object, 0, local) >> uint(local.x)) & 1u) == 0u) return 0u;
	return (texelFetch(uModelInfo, int(object)).x >> 6) & 3u;
}
#endif

uint voxelColorAt(ivec3 world, bool nextFrame, int onlyPart, bool noWaysThrough, out uint sourceModel)
{
	sourceModel = 0u;
	if (world.x < 0 || world.y < 0 || world.z < 0 || world.x >= uSize.x * 16 || world.y >= uSize.y * 16 || world.z >= uSize.z * 24) return 0u;
	int tile = ((world.z / 24) * uSize.y + world.y / 16) * uSize.x + world.x / 16;
	uvec4 now = texelFetch(uTiles, tile * 4), next = texelFetch(uTiles, tile * 4 + 2);
	uint parts[4] = uint[4](now.x & 0xFFFFu, now.x >> 16, now.y & 0xFFFFu, now.y >> 16);
	uint nextParts[4] = uint[4](next.x & 0xFFFFu, next.x >> 16, next.y & 0xFFFFu, next.y >> 16);
	for (int part = 0; part < 4; ++part)
	{
		if (onlyPart >= 0 && part != onlyPart) continue;
		uint model = nextFrame && nextParts[part] != 0u ? nextParts[part] : parts[part];
		if (model != 0u && noWaysThrough && (texelFetch(uModelInfo, int(model)).x & 16u) != 0u) continue; // (a door, a curtain: VoxelModel::wayThrough)
		uint color = model != 0u ? modelColor(model, ivec3(world.x % 16, world.y % 16, world.z % 24)) : 0u;
		if (color != 0u)
		{
			sourceModel = model;
			return color;
		}
	}
	return 0u;
}

uint voxelColorAt(ivec3 world, bool nextFrame, int onlyPart, bool noWaysThrough)
{
	uint unused;
	return voxelColorAt(world, nextFrame, onlyPart, noWaysThrough, unused);
}

// Hidden wall faces may borrow a display across a room or across a craft.
// Its animation mask and material belong to the same voxel as its colour.
uint paintedDonor = 0u;
ivec3 paintedVoxel = ivec3(0);

const ivec2 NearbyRows[9] = ivec2[9](ivec2(0, 0), ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1), ivec2(-2, 0), ivec2(2, 0), ivec2(-3, 0), ivec2(3, 0));

// (set by mirroredColor: the colour it gave is for the outer skin of one of our own crafts; see lookAt)
bool mirrorOwnSkin = false;
uint mirroredColor(Hit hit, int hitTile, int axis, bool skinOnly, bool nextFrame)
{
	mirrorOwnSkin = false;
	paintedDonor = 0u;
	int craftId = int(texelFetch(uTiles, hitTile * 4 + 3).x) - 1;
	if (craftId < 0)
	{
		return 0u;
	}
	// The craft's mirror: lo[3], size[3], sum[2], symmetric[2], then per axis where its start, pos and outer rows begin.
	int header = craftId * 16;
	int mirrorKind = texelFetch(uMirrors, header + 8 + axis).r;
	if (mirrorKind == 0)
	{
		return 0u;
	}
	// (A wall one goes through keeps its own look on both faces: VoxelModel::wayThrough.)
	if (hit.part >= 0)
	{
		uvec4 partsNow = texelFetch(uTiles, hitTile * 4);
		uint own = hit.part == 0 ? partsNow.x & 0xFFFFu : hit.part == 1 ? partsNow.x >> 16 : hit.part == 2 ? partsNow.y & 0xFFFFu : partsNow.y >> 16;
		if (own != 0u && (texelFetch(uModelInfo, int(own)).x & 16u) != 0u) return 0u;
	}
	ivec3 lo = ivec3(texelFetch(uMirrors, header).r, texelFetch(uMirrors, header + 1).r, texelFetch(uMirrors, header + 2).r);
	ivec3 size = ivec3(texelFetch(uMirrors, header + 3).r, texelFetch(uMirrors, header + 4).r, texelFetch(uMirrors, header + 5).r);
	int sum = texelFetch(uMirrors, header + 6 + axis).r;
	int startRows = texelFetch(uMirrors, header + 10 + axis * 3).r, posRows = texelFetch(uMirrors, header + 11 + axis * 3).r, outerRows = texelFetch(uMirrors, header + 12 + axis * 3).r;

	ivec3 worldVoxel = ivec3((hitTile % uSize.x) * 16 + hit.voxel.x, ((hitTile / uSize.x) % uSize.y) * 16 + hit.voxel.y, (hitTile / (uSize.x * uSize.y)) * 24 + hit.voxel.z);
	int acrossPos = worldVoxel[1 - axis] - lo[1 - axis], upPos = worldVoxel.z - lo.z, acrossSize = size[1 - axis];
	if (acrossPos < 0 || acrossPos >= acrossSize || upPos < 0 || upPos >= size.z)
	{
		return 0u;
	}
	int skin = texelFetch(uMirrors, outerRows + upPos * acrossSize + acrossPos).r;
	bool oppositeDoor = mirrorKind == 1 && skin == -2 - worldVoxel[axis];
	bool onSkin = skin == worldVoxel[axis] || oppositeDoor;
	if (skinOnly && !onSkin)
	{
		return 0u;
	}
	// (our own craft that doesn't mirror this way: inside the paint straight across, outside its hull's colour but for the
	// hull's own colour group, a part that shines and the craft's outside seen through a part; its pos rows are its far skin.
	// See FirstPersonView::mirroredColor.)
	if ((mirrorKind & 255) == 3)
	{
		if (skinOnly || hit.part < 0) return 0u;
		if (skin == -2 - worldVoxel[axis]) return 0u; // (a way in on the outside, the ramp: its own look)
		uvec4 partsHere = texelFetch(uTiles, hitTile * 4);
		uint own = hit.part == 0 ? partsHere.x & 0xFFFFu : hit.part == 1 ? partsHere.x >> 16 : hit.part == 2 ? partsHere.y & 0xFFFFu : partsHere.y >> 16;
		if (own == 0u) return 0u;
		// (inside: the space straight in front a floor of the craft under a roof of the craft, a voxel of each under and over that
		// very spot, up to the face it looks at, or for at least CraftCabinDepth voxels with none met; then the paint straight
		// across, else its own)
		int tilesPerLevel = uSize.x * uSize.y;
		ivec3 across = worldVoxel;
		int depth;
		for (depth = 0; depth < CraftAcrossReach; ++depth)
		{
			across[axis] -= 1;
			if (across[axis] < lo[axis]) break;
			int acrossTile = ((across.z / 24) * uSize.y + across.y / 16) * uSize.x + across.x / 16;
			if (int(texelFetch(uTiles, acrossTile * 4 + 3).x) - 1 != craftId) break;
			if (voxelColorAt(across, nextFrame, -1, false) != 0u)
			{
				uint acrossColor = voxelColorAt(across, nextFrame, -1, true);
				if (acrossColor == 0u || table(BlackRow, acrossColor) != 0u) return 0u;
				mirrorOwnSkin = true;
				return acrossColor;
			}
			uint floorUnder = texelFetch(uTiles, acrossTile * 4).x & 0xFFFFu;
			bool roofed = false;
			if (floorUnder != 0u && texelFetch(uModelSides, int(floorUnder) * 1024 + (across.y % 16) * 16 + across.x % 16).r != 0u)
			{
				for (int above = acrossTile + tilesPerLevel; above < tilesPerLevel * uSize.z && !roofed; above += tilesPerLevel)
				{
					uint roof = int(texelFetch(uTiles, above * 4 + 3).x) - 1 == craftId ? texelFetch(uTiles, above * 4).x & 0xFFFFu : 0u;
					roofed = roof != 0u && texelFetch(uModelSides, int(roof) * 1024 + (across.y % 16) * 16 + across.x % 16).r != 0u; // (a voxel of the roof over that spot: its plan)
				}
			}
			if (!roofed) break;
		}
		if (depth >= CraftCabinDepth) return 0u;
		uint hullColor = uint(mirrorKind >> 8) & 0xFFu;
		uvec4 ownInfo = texelFetch(uModelInfo, int(own));
		ivec3 voxel = hit.voxel;
		bool ownAllRound = (exposedAt(ownInfo, voxel) & 0x15u) != 0u;
		uint paint = ownAllRound ? modelColor(own, voxel) : axis == 0 ? texelFetch(uModelSides, int(own) * 1024 + 256 + voxel.z * 16 + voxel.y).r
			: texelFetch(uModelSides, int(own) * 1024 + 640 + voxel.z * 16 + voxel.x).r;
		if (paint == 0u || (paint >> 4) == (hullColor >> 4) || ((texelFetch(uTiles, hitTile * 4 + 1).x >> uint(16 + hit.part)) & 1u) != 0u) return 0u;
		if (!ownAllRound)
		{
			int end = 15;
			while (end >= 0 && modelColor(own, axis == 0 ? ivec3(end, voxel.y, voxel.z) : ivec3(voxel.x, end, voxel.z)) == 0u) --end;
			int tileStart = axis == 0 ? (hitTile % uSize.x) * 16 : ((hitTile / uSize.x) % uSize.y) * 16;
			if (end >= 0 && texelFetch(uMirrors, posRows + upPos * acrossSize + acrossPos).r == tileStart + end) return 0u;
		}
		mirrorOwnSkin = true;
		return hullColor;
	}
	int mirroredPos = sum - worldVoxel[axis];
	// Match FirstPersonView::mirroredColor. Continue the hull beside a door at tile spacing.
	for (int nearby = 0; nearby < (oppositeDoor ? 2 : 9); ++nearby)
	{
		ivec2 offset = oppositeDoor ? ivec2(nearby == 0 ? -16 : 16, 0) : NearbyRows[nearby];
		int rowAcross = acrossPos + offset.x, rowUp = upPos + offset.y;
		if (rowAcross < 0 || rowAcross >= acrossSize || rowUp < 0 || rowUp >= size.z) continue;
		int row = rowUp * acrossSize + rowAcross;
		if (oppositeDoor && texelFetch(uMirrors, outerRows + row).r != worldVoxel[axis]) continue;
		int rowFirst = posRows + texelFetch(uMirrors, startRows + row).r, rowEnd = posRows + texelFetch(uMirrors, startRows + row + 1).r;
		if (rowFirst == rowEnd) continue;
		int bestPos = -1;
		if (onSkin)
		{
			int last = texelFetch(uMirrors, rowEnd - 1).r;
			if (abs(last - mirroredPos) <= 16) bestPos = last;
		}
		else
		{
			// The first face at or past the mirrored spot (std::lower_bound), and the one before it.
			int low = rowFirst, high = rowEnd;
			for (int guard = 0; guard < 16 && low < high; ++guard)
			{
				int middle = (low + high) / 2;
				if (texelFetch(uMirrors, middle).r < mirroredPos) low = middle + 1; else high = middle;
			}
			int bestDistance = 17;
			if (low != rowEnd)
			{
				int face = texelFetch(uMirrors, low).r;
				if (face - mirroredPos < bestDistance) { bestPos = face; bestDistance = face - mirroredPos; }
			}
			if (low != rowFirst)
			{
				int face = texelFetch(uMirrors, low - 1).r;
				if (mirroredPos - face < bestDistance) bestPos = face;
			}
		}
		if (bestPos < 0) continue;
		ivec3 sourceVoxel = worldVoxel;
		sourceVoxel[axis] = bestPos;
		sourceVoxel[1 - axis] = lo[1 - axis] + rowAcross;
		sourceVoxel.z = lo.z + rowUp;
		uint donor;
		uint color = voxelColorAt(sourceVoxel, nextFrame, onSkin ? -1 : hit.part, true, donor);
		if (color != 0u && table(BlackRow, color) == 0u)
		{
#ifdef RELIEF
			reliefMirroredFrom = sourceVoxel;
			reliefMirroredPart = onSkin ? -1 : hit.part;
			reliefMirrorAxis = axis;
#endif
			if (!onSkin && hit.part == axis + 1)
			{
				paintedDonor = donor;
				paintedVoxel = sourceVoxel % CellVoxels;
			}
			mirrorOwnSkin = onSkin && mirrorKind == 2;
			return color;
		}
	}
	return 0u;
}

/**
 * A liquid screen's show at a voxel (setting "Liquid screens"): a pixel its animation changes (mask plane 1 on its voxels
 * that aren't glass, see VoxelModel::screen: the blue panels' pinks and purples too, GitHub issue #272), or one in the
 * show's colour groups.
 */
bool screenShows(uint model, uvec4 info, uint color, ivec3 voxel)
{
	return ((modelRow(model, 1, voxel) >> uint(voxel.x)) & 1u) != 0u || (((info.x >> 16) >> (color >> 4)) & 1u) != 0u;
}

uint wallPaintColor(Hit hit, int hitTile, uint parts[4], uint ownColor, bool nextFrame)
{
	if (uWallPaint <= 0 || (hit.part != 1 && hit.part != 2) || hit.ghost || ownColor == 0u || hit.axis < 0 || hit.axis > 1)
	{
		return 0u;
	}
	int part = hit.part;
	bool end = hit.axis != part - 1; // a west wall's north end, a north wall's west end
	if (end)
	{
		int other = 3 - part;
		if (parts[other] != 0u && modelColor(parts[other], hit.voxel) != 0u)
		{
			part = other;
			end = false;
		}
	}
	uint paintIndexes = texelFetch(uTiles, hitTile * 4 + 2).w;
	uint paintIndex = part == 1 ? paintIndexes & 0xFFFFu : paintIndexes >> 16;
	if (paintIndex == 0u)
	{
		return 0u;
	}
	// The paint: the wall's model, the donor's (a display's show across the room: the frame it shows now | the next << 16,
	// 0 once it is gone), donorWest | openEnd << 1 | kind << 8 | paintGroup << 16, the wall's min x | min y << 8.
	uvec4 paint = texelFetch(uWallPaints, int(paintIndex) - 1);
	uint donor = nextFrame && (paint.y >> 16) != 0u ? paint.y >> 16 : paint.y & 0xFFFFu;
	if (donor == 0u)
	{
		return 0u;
	}
	bool donorWest = (paint.z & 1u) != 0u, openEnd = (paint.z & 2u) != 0u;
	// (Whether the wall still stands as it was found, in any frame of its animation, the tiles' paint numbers say: a
	// wall's rubble has none. See encodeTiles.)
	if (int((paint.z >> 8) & 0xFFu) > uWallPaint
		|| (((paint.z >> 16) & 0xFFu) != uint(WallPaintWhole) && (ownColor >> 4) != ((paint.z >> 16) & 0xFFu)))
	{
		return 0u;
	}
	int wallMin = hit.axis == 0 ? int(paint.w & 0xFFu) : int((paint.w >> 8) & 0xFFu);
	if ((end && !openEnd) || hit.voxel[hit.axis] != wallMin)
	{
		return 0u;
	}
	int column = part == 1 ? (donorWest ? 15 - hit.voxel.y : hit.voxel.y) : (donorWest ? hit.voxel.x : 15 - hit.voxel.x);
	int row = int(donor) * 1024 + (donorWest ? 256 : 640) + hit.voxel.z * 16;
	const int Nearby[7] = int[7](0, -1, 1, -2, 2, -3, 3);
	for (int which = 0; which < 7; ++which)
	{
		int along = column + Nearby[which];
		if (along >= 0 && along < 16)
		{
			uint color = texelFetch(uModelSides, row + along).r;
#ifdef RELIEF
			if (color != 0u)
			{
				reliefPaintedBase = int(donor) * 1024 + (donorWest ? 256 : 640);
				reliefPaintedAt = ivec2(along, hit.voxel.z);
				reliefPaintedTurn = (part == 1) == donorWest ? -1 : 1;
				reliefPaintedAxis = part == 1 ? 1 : 0;
			}
#endif
			if (color != 0u)
			{
				paintedDonor = donor;
				paintedVoxel = donorWest ? ivec3(0, along, hit.voxel.z) : ivec3(along, 0, hit.voxel.z);
				return color;
			}
		}
	}
	return 0u;
}

/**
 * A floor's side at the tile's edge where a wall stands on that edge: the wall's colour at its lowest row there (the map
 * draws the wall down to the floor and never the floor's edge; GitHub issue #264). See FirstPersonView::floorSideUnderWall.
 */
uint floorSideUnderWall(Hit hit, int hitTile, bool fromLow, bool nextFrame)
{
	if (hit.part != 0 || hit.ghost || hit.axis < 0 || hit.axis > 1 || hit.voxel[hit.axis] != (fromLow ? 0 : 15))
	{
		return 0u;
	}
	int axis = hit.axis;
	int wallTile = hitTile;
	if (!fromLow)
	{
		int tileX = hitTile % uSize.x, tileY = (hitTile / uSize.x) % uSize.y;
		if (axis == 0 ? tileX + 1 >= uSize.x : tileY + 1 >= uSize.y) return 0u;
		wallTile = hitTile + (axis == 0 ? 1 : uSize.x);
	}
	uvec4 wallTileInfo = texelFetch(uTiles, wallTile * 4);
	uint wallParts[4] = uint[4](wallTileInfo.x & 0xFFFFu, wallTileInfo.x >> 16, wallTileInfo.y & 0xFFFFu, wallTileInfo.y >> 16);
	int wallPart = axis == 0 ? 1 : 2;
	uint wall = wallParts[wallPart];
	if (wall == 0u)
	{
		return 0u;
	}
	int along = hit.voxel[1 - axis];
	for (int z = 0; z < 24; ++z)
	{
		uint own = texelFetch(uModelSides, int(wall) * 1024 + (axis == 0 ? 256 : 640) + z * 16 + along).r;
		if (own == 0u) continue;
		if (!fromLow) return own;
		Hit asWall = hit;
		asWall.part = wallPart;
		asWall.voxel.z = z;
		for (int across = 0; across < 16; ++across)
		{
			if (modelColor(wall, axis == 0 ? ivec3(across, along, z) : ivec3(along, across, z)) != 0u)
			{
				asWall.voxel[axis] = across;
				break;
			}
		}
		uint shown = mirroredColor(asWall, wallTile, axis, false, nextFrame);
		if (shown == 0u) shown = own;
		uint painted = wallPaintColor(asWall, wallTile, wallParts, shown, nextFrame);
		return painted != 0u ? painted : shown;
	}
	return 0u;
}

// A plate's underside colour (shadeHit's undersideColor): its ceiling colour or its plan's, and under rock, dark art its plan's pattern.
uint undersideColor(uint plate, ivec3 voxel, bool undersideUnderRock, inout int rockCeilingMiddle)
{
	uint ceiling = (texelFetch(uModelInfo, int(plate)).z >> 8) & 0xFFu;
	uint plan = texelFetch(uModelSides, int(plate) * 1024 + voxel.y * 16 + voxel.x).r;
	uint plain = ceiling != 0u ? ceiling : plan;
	rockCeilingMiddle = undersideUnderRock && int(plain & 15u) >= DarkCeilingShade ? int(plain & 15u) : -1;
	return rockCeilingMiddle >= 0 ? plan : plain;
}

// Whether a voxel is filled, this frame's models only (crease's look-ups: cheaper than voxelColorAt's).
float filledIn(uint parts[4], ivec3 local)
{
	for (int part = 0; part < 4; ++part)
	{
		if (parts[part] != 0u && modelColor(parts[part], local) != 0u) return 1.0;
	}
	return 0.0;
}

float filledAt(ivec3 world)
{
	if (world.x < 0 || world.y < 0 || world.z < 0 || world.x >= uSize.x * 16 || world.y >= uSize.y * 16 || world.z >= uSize.z * 24) return 0.0;
	uvec4 now = texelFetch(uTiles, (((world.z / 24) * uSize.y + world.y / 16) * uSize.x + world.x / 16) * 4);
	if (now.x == 0u && now.y == 0u) return 0.0;
	return filledIn(uint[4](now.x & 0xFFFFu, now.x >> 16, now.y & 0xFFFFu, now.y >> 16), ivec3(world.x % 16, world.y % 16, world.z % 24));
}

/**
 * How closed in a point on a face is, 0 (open) to 1: the share of sixteen places round it, out
 * from the face and to its sides, a ring near and a ring further, that hold a voxel. The foot
 * of a wall, an inner corner, the gap between two crates. Each near place counts the four
 * voxels round it in the face's plane by how near it is to each, so the darkening has no steps
 * where a place passes from one voxel to the next; a far place counts its one voxel (its step
 * is a fifth of a shade). Most places are in open air: the four voxels of one, when a single
 * empty tile holds them all, cost one look-up.
 */
float crease(vec3 point, vec3 normal)
{
	vec3 sideA = abs(normal.yzx), sideB = abs(normal.zxy); // (the normal lies along an axis: these are the other two)
	ivec3 stepA = ivec3(sideA), stepB = ivec3(sideB), mapVoxels = uSize * CellVoxels;
	float closed = 0.0;
	for (int place = 0; place < 8; ++place)
	{
		float angle = float(place) * 0.7853982;
		vec3 at = point + normal + (cos(angle) * sideA + sin(angle) * sideB) * 1.6 - 0.5 * (sideA + sideB);
		vec3 cell = floor(at);
		float alongA = dot(at - cell, sideA), alongB = dot(at - cell, sideB);
		ivec3 corner = ivec3(cell), opposite = corner + stepA + stepB;
		ivec3 cornerTile = corner / CellVoxels;
		float held;
		if (corner.x >= 0 && corner.y >= 0 && corner.z >= 0 && opposite.x < mapVoxels.x && opposite.y < mapVoxels.y && opposite.z < mapVoxels.z && cornerTile == opposite / CellVoxels)
		{
			uvec4 now = texelFetch(uTiles, ((cornerTile.z * uSize.y + cornerTile.y) * uSize.x + cornerTile.x) * 4);
			if (now.x == 0u && now.y == 0u) continue;
			uint parts[4] = uint[4](now.x & 0xFFFFu, now.x >> 16, now.y & 0xFFFFu, now.y >> 16);
			ivec3 local = corner - cornerTile * CellVoxels;
			held = mix(mix(filledIn(parts, local), filledIn(parts, local + stepA), alongA), mix(filledIn(parts, local + stepB), filledIn(parts, local + stepA + stepB), alongA), alongB);
		}
		else
		{
			held = mix(mix(filledAt(corner), filledAt(corner + stepA), alongA), mix(filledAt(corner + stepB), filledAt(opposite), alongA), alongB);
		}
		closed += held * 0.08;
	}
	for (int place = 0; place < 8; ++place)
	{
		float angle = float(place) * 0.7853982 + 0.3926991;
		closed += filledAt(ivec3(floor(point + normal * 3.0 + (cos(angle) * sideA + sin(angle) * sideB) * 4.5))) * 0.045;
	}
	return closed;
}

#ifdef RELIEF
// The colour the hit's face shows a step along it (shadeHit's relief), by where the hit's own colour came from
// (source: 0 the part's own colours, 1 its side picture, 2 and 3 a craft's mirror, 4 a wall's paint); 0: nothing there.
uint reliefColor(int source, Hit hit, uint model, ivec3 world, ivec3 along, ivec3 outward, bool nextFrame)
{
	if (source == 1)
	{
		ivec3 at = hit.voxel + along;
		if (at.x < 0 || at.y < 0 || at.z < 0 || at.x >= 16 || at.y >= 16 || at.z >= 24) return 0u;
		return hit.axis == 0 ? texelFetch(uModelSides, int(model) * 1024 + 256 + at.z * 16 + at.y).r : texelFetch(uModelSides, int(model) * 1024 + 640 + at.z * 16 + at.x).r;
	}
	if (source == 4)
	{
		ivec2 at = reliefPaintedAt + ivec2(reliefPaintedTurn * along[reliefPaintedAxis], along.z);
		return at.x < 0 || at.y < 0 || at.x >= 16 || at.y >= 24 ? 0u : texelFetch(uModelSides, reliefPaintedBase + at.y * 16 + at.x).r;
	}
	// The part's own colours, or those a craft's mirror shows (there the step and the way out are turned about along
	// the mirror's axis). The face there may stand a step nearer or deeper: the outermost of the three shows.
	bool mirrored = source != 0;
	ivec3 from = world, away = outward;
	int part = hit.part;
	if (mirrored)
	{
		from = reliefMirroredFrom;
		part = reliefMirroredPart;
		along[reliefMirrorAxis] = -along[reliefMirrorAxis];
		away[reliefMirrorAxis] = -away[reliefMirrorAxis];
	}
	for (int nearer = 1; nearer >= -1; --nearer)
	{
		ivec3 local = hit.voxel + along + away * nearer;
		bool within = !mirrored && local.x >= 0 && local.y >= 0 && local.z >= 0 && local.x < 16 && local.y < 16 && local.z < 24;
		uint color = within ? modelColor(model, local) : voxelColorAt(from + along + away * nearer, nextFrame, part, mirrored);
		if (color != 0u) return color;
	}
	return 0u;
}

// A neighbour's height over the hit's own, by their colours' brightness (a shade's step is about 1).
float reliefStep(uint own, uint beside)
{
	if (beside == 0u) return 0.0;
	float higher = (float(table(ReliefRow, beside)) - float(table(ReliefRow, own))) / 17.0;
	return ((own ^ beside) & 0xF0u) != 0u ? higher * ReliefAcrossHues : higher;
}

#endif
/**
 * What a face shows where a ray met it, as the map's art has it there, before the light: shadeHit's colour, and what a
 * mirror shows of the face (setting "Reflections", see mirrorSeen). An animated part's frame being shown, and on a face the
 * iso art never shows, the face's own picture: an underside's, the part's side picture, a craft's mirrored half, a wall's
 * paint, the wall's colour on a floor's edge under it. (A mirror showed the voxel's bare colour and the frame before: a
 * player, GitHub issue #271, "texture applied to said side isn't always respected", the screens "desynced slightly".)
 * hit.emissive follows the frame shown.
 */
struct FaceLook
{
	uint color;            // the colour shown
	bool nextFrame;        // an animated part's next frame is the one shown (see uAnimationBlend)
	uint model;            // the model the face is of: the frame shown, or the part's ghost (0: no part's, a swinging door)
	uint shown;            // the face's own picture's colour there (0: the part's own colour shows)
	bool ownAllRound;      // a steady UFO's voxel that shows its own colour on every face
	bool sidePicture;      // shown is the part's side picture
	int rockCeilingMiddle; // an underside under rock: its pattern's middle shade (-1: none)
	int from;              // where shown came from, for the relief: 1 the side picture, 2 a craft's mirrored half, 3 its skin, 4 a wall's paint (-1: none of those)
};

FaceLook faceLook(inout Hit hit, int hitTile, uint parts[4], uint nextParts[4], uint emissiveBits, vec3 rayOrigin, vec3 rayDirection, int pixelX, int pixelY)
{
	int tilesPerLevel = uSize.x * uSize.y;
	FaceLook look;
	look.color = hit.color;
	look.model = 0u;
	look.shown = 0u;
	look.ownAllRound = false;
	look.sidePicture = false;
	look.rockCeilingMiddle = -1;
	look.from = -1;
	look.nextFrame = dither(pixelX + 2, pixelY + 1) < uAnimationBlend;
	// (Where the voxel's colours in the two frames are far apart, it goes over whole at the step's middle: see AnimatedNearShades.)
	if (hit.part >= 0 && !hit.ghost && parts[hit.part] != 0u && nextParts[hit.part] != 0u && (texelFetch(uModelInfo, int(nextParts[hit.part])).x & 32u) == 0u) // (32: VoxelModel::pulse)
	{
		uint nowColor = modelColor(parts[hit.part], hit.voxel), nextColor = modelColor(nextParts[hit.part], hit.voxel);
		if (nowColor != 0u && nextColor != 0u && (((nowColor ^ nextColor) & 0xF0u) != 0u || abs(int(nowColor & 15u) - int(nextColor & 15u)) > AnimatedNearShades))
		{
			look.nextFrame = uAnimationBlend >= 0.5;
		}
	}
	if (hit.part < 0 || parts[hit.part] == 0u)
	{
		return look;
	}
	uint part = parts[hit.part];
	uint model = hit.ghost ? texelFetch(uModelInfo, int(part)).y : look.nextFrame && nextParts[hit.part] != 0u ? nextParts[hit.part] : part;
	uvec4 info = texelFetch(uModelInfo, int(model));
	ivec3 voxel = hit.voxel;
	look.model = model;
	if (!hit.ghost && model != part)
	{
		uint nextFrameColor = modelColor(model, voxel);
		if (nextFrameColor != 0u)
		{
			look.color = nextFrameColor;
			hit.emissive = ((emissiveBits >> uint(hit.part)) & 1u) != 0u && (nextFrameColor & 15u) <= 3u && voxel.z >= int(info.z & 0xFFu);
		}
	}
	look.ownAllRound = (exposedAt(info, voxel) & 0x15u) != 0u;
	// A face the iso art never shows: what its row shows from the side it does.
	bool underside = hit.axis == 2 && rayDirection.z > 0.0;
	bool undersideUnderRock = underside && underRock(rayOrigin.z + rayDirection.z * hit.t);
	uint shownColor = underside ? undersideColor(model, voxel, undersideUnderRock, look.rockCeilingMiddle) : 0u;
	if (shownColor != 0u && modelColor(model, ivec3(voxel.xy, 23)) != 0u && hitTile + tilesPerLevel < tilesPerLevel * uSize.z)
	{
		uvec4 above = texelFetch(uTiles, (hitTile + tilesPerLevel) * 4);
		uint partsAbove[4] = uint[4](above.x & 0xFFFFu, above.x >> 16, above.y & 0xFFFFu, above.y >> 16);
		for (int which = 0; which < 4; ++which)
		{
			uint partAbove = partsAbove[which];
			if (partAbove != 0u && modelColor(partAbove, ivec3(voxel.xy, 0)) != 0u
				&& texelFetch(uModelSides, int(partAbove) * 1024 + voxel.y * 16 + voxel.x).r != 0u)
			{
				shownColor = undersideColor(partAbove, voxel, undersideUnderRock, look.rockCeilingMiddle);
				break;
			}
		}
	}
	if (hit.axis >= 0 && hit.axis < 2 && rayDirection[hit.axis] > 0.0)
	{
		shownColor = mirroredColor(hit, hitTile, hit.axis, false, look.nextFrame);
		// (our own craft's outer skin on its hidden side: the hull opposite on this face, even where the voxel keeps its own
		// colour on its others, a thin wall's cabin paint inside)
		if (mirrorOwnSkin) look.ownAllRound = false;
		look.sidePicture = shownColor == 0u;
		look.from = shownColor != 0u ? 2 : 1;
		if (shownColor == 0u) shownColor = hit.axis == 0 ? texelFetch(uModelSides, int(model) * 1024 + 256 + voxel.z * 16 + voxel.y).r
			: texelFetch(uModelSides, int(model) * 1024 + 640 + voxel.z * 16 + voxel.x).r;
		uint painted = wallPaintColor(hit, hitTile, parts, shownColor, look.nextFrame);
		if (painted != 0u)
		{
			look.from = 4;
			shownColor = painted;
			look.sidePicture = false;
		}
	}
	else if (hit.axis >= 0 && hit.axis < 2)
	{
		shownColor = mirroredColor(hit, hitTile, 1 - hit.axis, true, look.nextFrame);
		look.from = 3;
	}
	// A floor's side under a wall on the tile's edge: the wall's colour, as the map draws the wall down to the floor.
	if (hit.part == 0 && hit.axis >= 0 && hit.axis < 2)
	{
		uint wallColor = floorSideUnderWall(hit, hitTile, rayDirection[hit.axis] > 0.0, look.nextFrame);
		if (wallColor != 0u)
		{
			shownColor = wallColor;
			look.sidePicture = false;
			look.from = -1; // (no relief on it: what the relief would look at is the floor's, or a craft's mirror never looked into)
		}
	}
	look.shown = shownColor;
	if (shownColor != 0u && !look.ownAllRound) look.color = shownColor;
	return look;
}

#ifdef REFLECTIONS
/**
 * What a mirror shows one way (setting "Reflections": the sea, still water, a liquid screen, window glass, metal): a ray from
 * a point on it, and what that meets as the eye would see it there, a little darker with the way. A face in the colour it
 * shows (see faceLook: the frame being shown, the face's own picture), in the game's light before the face; a glowing part as
 * it glows, a UFO's light with its pulse (it was lit as any other part: the screens dim); a part without shape as the eye
 * sees it, a console made from the art drawn solid (the mirrors passed all of them by: a player, GitHub issue #271, "some
 * physical computers don't show up, and thus must be vampires"); past the map's edge what the view shows there, the rock
 * over an underground map (it was always the sky: the issue's "stary sky where a rock roof should be"); and a unit
 * standing before it all. Keeps the pixel's own full colour.
 */
vec3 mirrorSeen(vec3 from, vec3 direction, float reach, int pixelX, int pixelY)
{

	Hit met;
	met.color = 0u; met.t = 0.0; met.axis = -1; met.part = -1; met.voxel = ivec3(0); met.glassT = 0.0; met.glassAxis = -1;
	int metTile, metAxis;
	float metDistance;
	float ghostThreshold = uIsoTurned == 2 ? -1.0 : dither(pixelX, pixelY) / uGhostScale;
	float solidGhostThreshold = uSeeThroughCrops != 0 && uIsoTurned != 2 ? dither(pixelX, pixelY) / SeeThroughCropOpacity : 0.0;
	int metEnd = castRay(from, direction, reach, ghostThreshold, solidGhostThreshold, met, metTile, metDistance, metAxis);
	vec3 seen;
	float unitReach = reach;
	if (metEnd == RAY_HIT)
	{
		uvec4 tileParts = texelFetch(uTiles, metTile * 4), tileNext = texelFetch(uTiles, metTile * 4 + 2);
		uint parts[4] = uint[4](tileParts.x & 0xFFFFu, tileParts.x >> 16, tileParts.y & 0xFFFFu, tileParts.y >> 16);
		uint nextParts[4] = uint[4](tileNext.x & 0xFFFFu, tileNext.x >> 16, tileNext.y & 0xFFFFu, tileNext.y >> 16);
		uint color = faceLook(met, metTile, parts, nextParts, (tileLightTexel(metTile).x >> 16) & 0xFFu, from, direction, pixelX, pixelY).color;
		// (the light before the face met, on the side it is seen from, as a face seen straight has it: at the face itself
		// a room's far wall took the light of the tile behind it, the night outside)
		vec3 before = from + direction * met.t;
		if (met.axis >= 0) before[met.axis] -= sign(direction[met.axis]) * 1.5;
		float metGlow;
		float metShade = lightAt(before, metGlow) + distanceShade(met.t);
		if (met.emissive)
		{
			int pulseKind = met.part >= 0 ? int(texelFetch(uModelInfo, int(parts[met.part])).z >> 24) : 0;
			metShade = pulseKind != 0 ? uUfoPulse[(pulseKind - 1) * 16 + int((tileNext.z >> 8) & 15u)] : min(metShade, 0.5);
		}
		metShade = max(0.0, metShade + 1.5);
		seen = mix(shadedRgb(color, int(metShade)), shadedRgb(color, int(metShade) + 1), metShade - floor(metShade));
		unitReach = met.t;
	}
	else
	{
		// (off the map, or beyond the reach: as the view has it past the map's edge; beyond the reach, the sky, or the rock)
		bool wasSet = fullColorSet;
		vec3 kept = fullColor;
		fullColorSet = false;
		float depth;
		bool reflectedWater;
		uint color = metEnd == RAY_SIDE || metEnd == RAY_TOP ? colorOutsideMap(from, direction, metDistance, metEnd == RAY_SIDE ? metAxis : 2, pixelX, pixelY, depth, reflectedWater)
			: metEnd == RAY_BOTTOM ? colorUnderMap(from, direction, metDistance, pixelX, pixelY, depth)
			: uEnclosed != 0 ? colorOutsideMap(from, direction, metDistance, 2, pixelX, pixelY, depth, reflectedWater) : skyColor(direction, pixelX, pixelY);
		seen = fullColorSet ? fullColor : paletteRgb(color);
		fullColorSet = wasSet;
		fullColor = kept;
	}
	// (a unit standing before what the ray met: it is what the mirror shows there)
	vec3 unitSeen;
	if (mirrorUnit(from, direction, unitReach, unitSeen)) seen = unitSeen;
	return seen;
}
#endif

/**
 * The share of the sun's rays from a point that are blocked (see shadeHit), added to `blocked`: `sunRays` of them, one, or
 * with "Soft sun shadows" four round the sun's disc, turned from pixel to pixel, the rim's two first (where both agree,
 * all four would: the inner two aren't cast). (One loop, so a program holds the shadow ray's walk once here.)
 */
float sunRaysBlocked(vec3 surfacePoint, int pixelX, int pixelY, int sunRays, float blocked)
{
	vec3 across = normalize(cross(uSunDir, abs(uSunDir.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0)));
	vec3 along = cross(uSunDir, across);
	float turn = dither(pixelX + 1, pixelY + 3) * 1.5707963;
	for (int turnOf = 0; turnOf < sunRays; ++turnOf)
	{
		int sunRay = turnOf < 2 ? turnOf * 2 + 1 : (turnOf - 2) * 2; // (the rim's two, then the inner two)
		vec3 towardsSun = uSunDir;
		if (sunRays > 1)
		{
			float angle = turn + float(sunRay) * 1.5707963;
			towardsSun += (cos(angle) * across + sin(angle) * along) * (SunDiscRadius * ((sunRay & 1) != 0 ? 1.0 : 0.55));
		}
		if (sunShadowed(surfacePoint, surfacePoint + towardsSun * 260.0)) blocked += 1.0 / float(sunRays);
		if (turnOf == 1 && blocked != 1.0 / float(sunRays))
		{
			blocked *= 2.0; // (both rim rays agree: all four would)
			break;
		}
	}
	return blocked;
}

// Match VoxelModel::waterPixel. Classify the raw floor pixel, independent
// of lighting, reflections and the palette masks on vertical screens.
bool waterPixel(uint floorFlags, uint raw)
{
	return raw != 0u && ((floorFlags >> 16) & (1u << (raw >> 4))) != 0u;
}

uint shadeHit(inout Hit hit, int hitTile, vec3 rayOrigin, vec3 rayDirection, int pixelX, int pixelY, out bool wet)
{
	wet = false;
#ifdef RELIEF
	reliefTilt = vec3(0.0);
	int reliefFrom = -1;
#endif
	uvec4 tileParts = texelFetch(uTiles, hitTile * 4), tileFacts = tileLightTexel(hitTile), tileNext = texelFetch(uTiles, hitTile * 4 + 2);
	uint parts[4] = uint[4](tileParts.x & 0xFFFFu, tileParts.x >> 16, tileParts.y & 0xFFFFu, tileParts.y >> 16);
	uint nextParts[4] = uint[4](tileNext.x & 0xFFFFu, tileNext.x >> 16, tileNext.y & 0xFFFFu, tileNext.y >> 16);
	uint seenBits = (tileFacts.x >> 8) & 0xFFu, emissiveBits = (tileFacts.x >> 16) & 0xFFu;
	bool discovered = (tileFacts.z & 1u) != 0u;
	int tilesPerLevel = uSize.x * uSize.y;

	// (3DIso turned: what the squad hasn't found is black, as on the map)
	// (what the map draws black, the squad not having found it, see FirstPersonView::isoUnfound: a wall not seen; anything on a
	// tile whose floor isn't, but a door in its walls the squad has seen. The flight: black dissolving away, see uUnknownDark.)
	bool wallHit = hit.part == 1 || hit.part == 2;
	// (a wall seen from the side the map never shows, its west or north face, goes by the floor of the tile that face looks into)
	bool floorFound = discovered;
	if (wallHit && rayDirection[hit.part == 1 ? 0 : 1] > 0.0)
	{
		bool westWall = hit.part == 1;
		bool inside = westWall ? hitTile % uSize.x > 0 : (hitTile / uSize.x) % uSize.y > 0;
		if (inside) floorFound = (tileLightTexel(hitTile - (westWall ? 1 : uSize.x)).z & 1u) != 0u;
	}
	bool unfound = (wallHit && ((seenBits >> uint(hit.part)) & 1u) == 0u) || (!floorFound && !(wallHit && (tileFacts.z & (1u << uint(17 + hit.part))) != 0u));
	if (unfound && (uIsoTurned != 0 || dither(pixelX + 2, pixelY + 3) < uUnknownDark)) { hit.emissive = false; return 15u; } // (no glow round it)
	// Unexplored parts, as the setting "Unseen terrain" has them.
	bool seenByTheView = false;
	if (uFogOfWar != 1)
	{
		float across = rayDirection.x * hit.t, down = rayDirection.y * hit.t;
		seenByTheView = across * across + down * down <= uSightView * uSightView;
	}
	bool unseen = false;
	if ((hit.part >= 0 ? ((seenBits >> uint(hit.part)) & 1u) == 0u : !discovered) && !seenByTheView)
	{
		bool exploredCeiling = hit.axis == 2 && rayDirection.z > 0.0 && hitTile >= tilesPerLevel && (tileLightTexel(hitTile - tilesPerLevel).z & 1u) != 0u;
		if (!exploredCeiling && uUnseenTerrain == 2)
		{
			unseen = true;
		}
		else if (!exploredCeiling)
		{
			int faceAxis = hit.axis >= 0 ? hit.axis : 2;
			int face = faceAxis * 2 + (rayDirection[faceAxis] > 0.0 ? 1 : 0);
			uint unexplored = scene(SceneUnexplored);
			int darkest = 12 - int(unexplored & 15u);
			if (uUnseenTerrain == 1)
			{
				uint slate = shadeColor(unexplored, min(darkest, int(float(uAmbient) * 0.5 + uFaceShade[face] + hit.t / UnseenFogDarkening + dither(pixelX, pixelY))));
				float fogShare = uHaze == 2 || airless() ? 0.0 : uHaze == 1 ? UnseenFogLight : UnseenFogNormal;
				float fog = fogShare * smoothStep(min(uSightMod, uMaxDistance * UnseenFogFromMax), uMaxDistance, hit.t);
				return hazeColor(slate, max(terrainHaze(hit.t), fog), pixelX + 2, pixelY + 1);
			}
			uint slate = shadeColor(unexplored, min(darkest, int(float(uAmbient) * 0.5 + uFaceShade[face] + dither(pixelX, pixelY))));
			float mist = UnexploredMistMax * smoothStep(uSightMod * UnexploredMistFrom, uSightMod * UnexploredMistTo, hit.t);
			return hazeColor(slate, max(terrainHaze(hit.t), mist), pixelX + 2, pixelY + 1);
		}
	}
	// The face's outward normal and its index into the face shading.
	int faceIndex = 4;
	vec3 normal = vec3(0.0, 0.0, 1.0);
	if (hit.axis >= 0)
	{
		normal.z = 0.0;
		normal[hit.axis] = rayDirection[hit.axis] > 0.0 ? -1.0 : 1.0;
		faceIndex = hit.axis * 2 + (normal[hit.axis] < 0.0 ? 1 : 0);
	}
	FaceLook look = faceLook(hit, hitTile, parts, nextParts, emissiveBits, rayOrigin, rayDirection, pixelX, pixelY);
	bool showNextFrame = look.nextFrame;
	uint baseColor = look.color;
	// (An animated part's other frame's colour here and how much of it is in the mix, for the full-colour picture: see below.)
	uint fadeColor = 0u;
	float fadeShare = 0.0;
	bool sidePicture = look.sidePicture;
	int rockCeilingMiddle = look.rockCeilingMiddle;
	float waveShade = 0.0;
	bool onSea = false;
	bool onPond = false; // (on still water: a pixel of a pond's, a swamp's or a paddy's face, see VoxelModel::stillWater)
	bool onScreen = false; // (... and of a liquid screen's, still water standing on end: see screenMirror)
	bool glassScreen = false; // (... a glass screen's, whose show mirrors flat: see glassScreenMirror)
	if (hit.part >= 0 && parts[hit.part] != 0u)
	{
		uint part = parts[hit.part];
		uint model = look.model;
		uvec4 info = texelFetch(uModelInfo, int(model));
		ivec3 voxel = hit.voxel;
		bool ownColorAllRound = look.ownAllRound;
		uint shownColor = look.shown;
#ifdef RELIEF
		reliefFrom = look.from;
#endif
		// Setting "Smooth light", the full-colour picture: an animated part's two frames are mixed smoothly there, where
		// the palette's picture shows the one or the other in a dot pattern (the owner, on a base full of animated
		// parts: some of them "look bad ingame"). The other frame's colour on this face: the part's own
		// there, or its side picture's; a face that borrowed its colour elsewhere (a mirror, paint, an underside) keeps the dots.
		uint otherFrame = hit.ghost ? 0u : model != part ? part : nextParts[hit.part];
		if (uSmoothLight != 0 && otherFrame != 0u && otherFrame != model)
		{
			bool ownShown = shownColor == 0u || ownColorAllRound;
			if (ownShown) fadeColor = modelColor(otherFrame, voxel);
			else if (sidePicture && shownColor != 0u) fadeColor = hit.axis == 0 ? texelFetch(uModelSides, int(otherFrame) * 1024 + 256 + voxel.z * 16 + voxel.y).r
				: texelFetch(uModelSides, int(otherFrame) * 1024 + 640 + voxel.z * 16 + voxel.x).r;
			fadeShare = model != part ? 1.0 - uAnimationBlend : uAnimationBlend;
		}
#ifdef RELIEF
		// (Where the colour came from: the part's own colours where nothing else was shown; an underside's is one colour, flat.)
		if (shownColor == 0u || ownColorAllRound) reliefFrom = 0;
		if (hit.ghost || hit.axis < 0) reliefFrom = -1;
#endif
		wet = hit.part == 0 && faceIndex == 4 && !hit.ghost && waterPixel(tileFacts.w, hit.color);
		if ((info.x & 512u) != 0u && !hit.ghost && ((hit.part == 1 && faceIndex == 0) || (hit.part == 2 && faceIndex == 2)))
		{
			vec3 point = rayOrigin + rayDirection * hit.t;
			int along = 1 - hit.axis;
			vec2 local = mod(vec2(point[along], point.z), vec2(16.0, 24.0)) - vec2(8.0, 12.0);
			vec2 inset = vec2(rayDirection[along], rayDirection.z) * (-0.85 / rayDirection[hit.axis]);
			baseColor = fanColor(local * vec2(1.0, -0.83), inset * vec2(1.0, -0.83), baseColor);
#ifdef RELIEF
			reliefFrom = -1; // the original painted blades are behind the rotor
#endif
		}
		else if ((info.x & 8u) != 0u && scene(SceneWater) != 0u)
		{
			onSea = faceIndex == 4;
			baseColor = onSea ? waterColor(rayOrigin.x + rayDirection.x * hit.t, rayOrigin.y + rayDirection.y * hit.t, hit.t, pixelX, pixelY, waveShade) : scene(SceneWater + 1);
			fadeColor = 0u;
#ifdef RELIEF
			reliefFrom = -1;
#endif
		}
		else if ((info.x >> 16) != 0u && faceIndex == 4 && hit.part == 0 && !hit.ghost)
		{
			// (still water: the floor's top where its own colour is one of the water's groups)
			onPond = (((info.x >> 16) >> (baseColor >> 4)) & 1u) != 0u;
		}
		else if ((info.x >> 16) != 0u && (uLiquidScreens != 0 || (info.x & 256u) != 0u) && ((hit.part == 1 && faceIndex == 0) || (hit.part == 2 && faceIndex == 2)) && !hit.ghost)
		{
			// (a liquid or glass screen: a wall's shown face, the east of a west wall's, the south of a north wall's, where
			// its own colour is one of the screen's groups; its back, in a plain wall's paint, never is. A glass screen
			// mirrors with "Reflections" alone, as window glass does.)
			onScreen = screenShows(model, info, baseColor, voxel);
			onPond = onScreen;
			glassScreen = (info.x & 256u) != 0u;
		}
		else if (!hit.ghost && (look.from == 4 || (look.from == 2 && !ownColorAllRound && paintedDonor != 0u)))
		{
			// Only the borrowed screen pixels get the donor's reflection (#272, #353).
			uvec4 donorInfo = texelFetch(uModelInfo, int(paintedDonor));
			if ((donorInfo.x >> 16) != 0u && (uLiquidScreens != 0 || (donorInfo.x & 256u) != 0u))
			{
				onScreen = screenShows(paintedDonor, donorInfo, baseColor, paintedVoxel);
				onPond = onScreen;
				glassScreen = (donorInfo.x & 256u) != 0u;
			}
		}
#ifdef RELIEF
		// The face's tilt: the slope of its drawing's brightness there, from the voxel's four neighbours along the face.
		// (How much of a voxel of the face a pixel covers: more the further away, and the flatter the face is looked along.
		// Measured against a picture of four rays a pixel, the relief on a street's and a desert's ground 5 to 30 tiles
		// ahead made the one-ray picture a third to a half more unlike it, by distance alone: shimmer as one walks.)
		float reliefFootprint = hit.t * (uEyePlane.z > 0.0 ? 1.0 / uEyePlane.z : 2.0 * uHalfPlane.x / float(uViewSize.x)) * float(uPixelSize) / max(0.05, abs(dot(rayDirection, normal)));
		// (Not on a UFO's own parts: its hull is smooth polished metal, the owner's word. Tilted by the relief, the metal's
		// glint and mirror followed every voxel: a tester, GitHub issue #291, "every ufo wall looks like its been mangled
		// with a sledge hammer". The parts of a UFO's data sets, as "Metallic surfaces" has them, whether that is on or not.)
		uint reliefUfoMarks = texelFetch(uTiles, hitTile * 4 + 2).z;
		bool ufoPart = ((reliefUfoMarks >> 8) & 0x80u) != 0u && ((reliefUfoMarks >> uint(16 + clamp(hit.part, 0, 3))) & 1u) != 0u;
		if (uRelief > 0.0 && reliefFrom >= 0 && !hit.emissive && !unseen && !ufoPart && hit.t < ReliefFadeTo && reliefFootprint < ReliefFineTo)
		{
			ivec3 alongU = hit.axis == 0 ? ivec3(0, 1, 0) : ivec3(1, 0, 0), alongV = hit.axis == 2 ? ivec3(0, 1, 0) : ivec3(0, 0, 1);
			ivec3 outward = ivec3(normal);
			ivec3 world = ivec3((hitTile % uSize.x) * 16 + voxel.x, ((hitTile / uSize.x) % uSize.y) * 16 + voxel.y, (hitTile / tilesPerLevel) * 24 + voxel.z);
			// (One loop for the four neighbours, so the shader holds the look-up once.)
			float higher[4];
			for (int side = 0; side < 4; ++side)
			{
				ivec3 along = (side < 2 ? alongU : alongV) * ((side & 1) != 0 ? -1 : 1);
				higher[side] = reliefStep(baseColor, reliefColor(reliefFrom, hit, model, world, along, outward, showNextFrame));
			}
			float upU = higher[0], downU = -higher[1], upV = higher[2], downV = -higher[3];
			// (Across the voxel the slope goes from the step at its one edge to the step at the other: the face is tilted
			// smoothly, edge to edge.)
			vec3 within = clamp(rayOrigin + rayDirection * hit.t - vec3(world), 0.0, 1.0);
			float slopeU = mix(downU, upU, dot(within, vec3(alongU))), slopeV = mix(downV, upV, dot(within, vec3(alongV)));
			vec3 tilt = -(vec3(alongU) * slopeU + vec3(alongV) * slopeV) * uRelief * (1.0 - smoothStep(ReliefFadeFrom, ReliefFadeTo, hit.t))
				* (1.0 - smoothStep(ReliefFineFrom, ReliefFineTo, reliefFootprint));
			float steep = length(tilt);
			reliefTilt = steep > ReliefSteepest ? tilt * (ReliefSteepest / steep) : tilt;
		}
#endif
	}
	vec3 surfacePoint = rayOrigin + rayDirection * hit.t + normal * 1.5;
#ifdef ISO_KEPT
	// (3DIso: this place's shadow and crease as the last frame found them, where its pixel showed the same place; see uIsoKept.
	// Not a voxel the ray started in, cut by the level shown: what it shows of it moves with the cut.)
	float keptBlocked = -1.0, keptCrease = -1.0;
	if (hit.axis >= 0 && hitTile < 0x1FFFFF)
	{
		ivec3 voxel = clamp(hit.voxel, ivec3(0), ivec3(15, 15, 23));
		ivec3 tileAt = ivec3(hitTile % uSize.x, (hitTile / uSize.x) % uSize.y, hitTile / tilesPerLevel);
		vec3 within = clamp(rayOrigin + rayDirection * hit.t - vec3(tileAt * CellVoxels + voxel), 0.0, 0.999) * 4.0;
		uint quarters = hit.axis == 0 ? uint(within.y) | uint(within.z) << 2 : hit.axis == 1 ? uint(within.x) | uint(within.z) << 2 : uint(within.x) | uint(within.y) << 2;
		uint turnStep = uint(((pixelY + 3 + uDitherShift.y) & 3) * 4 + ((pixelX + 1 + uDitherShift.x) & 3)); // (as the sun's rays below)
		isoKept = uvec2((uint(hitTile) + 1u) | quarters << 21 | uint(faceIndex) << 25 | turnStep << 28, uint(voxel.x) | uint(voxel.y) << 4 | uint(voxel.z) << 8);
		ivec2 from = ivec2(gl_FragCoord.xy) + uIsoKeptShift;
		if (uIsoKeptOn != 0 && all(greaterThanEqual(from, ivec2(0))) && all(lessThan(from, textureSize(uIsoKept, 0))))
		{
			uvec2 was = texelFetch(uIsoKept, from, 0).xy;
			if ((was.x & 0x0FFFFFFFu) == (isoKept.x & 0x0FFFFFFFu) && (was.y & 0x1FFFu) == isoKept.y)
			{
				// (the shadow only where its rays were turned the same: the dither's pattern jumps when the level shown changes)
				if ((was.y & (1u << 13)) != 0u && was.x == isoKept.x) keptBlocked = float((was.y >> 14) & 7u) * 0.25;
				else was.y &= ~(15u << 13);
				if ((was.y & (1u << 17)) != 0u) keptCrease = float(was.y >> 18) / 16383.0;
				isoKept.y = was.y;
			}
		}
	}
#endif
#ifdef ISO_RESULTS
	// (3DIso's coloured light: the colour unshaded and where it's lit, as the CPU keeps them, see FirstPersonView::ShadeDetail)
	isoRawColor = baseColor;
	isoLitPoint = surfacePoint;
	isoLitValid = true;
#endif
	bool indoors = indoorsAt(surfacePoint);
	float openFaceShading = uFaceShade[faceIndex], roofedFaceShading = uIndoorFaceShade[faceIndex];
	// (the part itself, as the tile has it: a steady UFO model's open faces and its lights' pulse)
	uvec4 partInfo = hit.part >= 0 ? texelFetch(uModelInfo, int(parts[hit.part])) : uvec4(0u);
	bool onSteadyUfo = partInfo.w != 0u;
	uint ufoMarks = texelFetch(uTiles, hitTile * 4 + 2).z; // which UFO's light reaches the tile (+1) | its pulse phase and marks << 8 | its UFO parts << 16
	if (onSteadyUfo)
	{
		uint openFaces = exposedAt(partInfo, hit.voxel);
		if (((openFaces >> uint(faceIndex)) & 1u) != 0u && uUfoFaceShade[openFaces & 63u] >= 0.0)
		{
			openFaceShading = uUfoFaceShade[openFaces & 63u];
			roofedFaceShading = uUfoRoofedFaceShade[openFaces & 63u];
		}
	}
	float faceShading = indoors ? roofedFaceShading : openFaceShading;
	float ufoGlow = 0.0, roofed = 0.0; // (roofed: how much the point is under a roof, blended like the light, see lightAt)
	float shade = lightAt(surfacePoint, ufoGlow, roofed) + distanceShade(hit.t) + waveShade;
	if (indoors && underRock(surfacePoint.z)) roofed = 1.0;
	if (uUfoLightsOn == 0) ufoGlow = 0.0;
	float sunShadow = 0.0, sunShadowShare = 0.0; // (the shade a sun shadow adds, and that as a share of the deepest)
	float lampLight = 0.0; // (the shades the lamps near the place brighten it by)
	if (hit.emissive)
	{
		int pulseKind = int(partInfo.z >> 24);
		shade = pulseKind != 0 ? uUfoPulse[(pulseKind - 1) * 16 + int((ufoMarks >> 8) & 15u)] : min(shade + faceShading, 0.5);
	}
	else if (uShadows != 0)
	{
		// (a sun shadow as deep as the game's shade under a roof, its face shaded as under a roof; the roof's shade the light
		// already holds at a roof's edge counts towards it: as shadeHit on the CPU)
		const float RoofShade = 2.0;
		float daylight = uUnderwater != 0 || uOvercast != 0 || uSky == SkyVoid ? 0.0 : 1.0 - uNight;
		float sunFacing = dot(normal, uSunDir);
		if (roofed < 1.0 && daylight > 0.3 && sunFacing > 0.05 && hit.t < 640.0)
		{
			// One ray at the sun; with the setting "Soft sun shadows", four at points round its disc, the ring of them
			// turned from pixel to pixel: the share that is blocked is the shadow's depth, so its edge fades.
			// The two at the disc's rim, opposite each other, go first: where both see the sun, or neither
			// does, the point is clear of a shadow's edge and the other two are not cast (most of a picture).
			// (One loop for all of it, so the shader holds the shadow ray's walk once here.)
			int sunRays = uSoftShadows != 0 ? 4 : 1;
			float blocked = 0.0;
#ifdef ISO_KEPT
			if (keptBlocked >= 0.0) { blocked = keptBlocked; sunRays = 0; } // (as the last frame found it here)
#endif
#if defined(ISO_RESULTS) || defined(SUN_LOOKUP)
			int sunSays = sunRays == 1 ? sunMapSays(surfacePoint, normal) : 0; // (surely in the sun or its shadow: no ray)
			if (sunSays != 0) sunRays = 0;
			if (sunSays < 0) blocked = 1.0;
#endif
#ifdef PASSES
			blocked = max(0.0, sunBlockedFound); // (as the light pass found it)
			sunRays = 0;
#endif
			blocked = sunRaysBlocked(surfacePoint, pixelX, pixelY, sunRays, blocked);

#ifdef ISO_KEPT
			if (isoKept.x != 0u) isoKept.y = (isoKept.y & ~(15u << 13)) | 1u << 13 | uint(blocked * 4.0 + 0.5) << 14;
#endif
#ifdef LIGHT_PASS
			sunBlockedFound = blocked;
#endif
			faceShading = mix(mix(openFaceShading, roofedFaceShading, roofed), roofedFaceShading, blocked);
			sunShadowShare = daylight * blocked * (1.0 - roofed);
			sunShadow = RoofShade * sunShadowShare;
		}
		shade += faceShading + sunShadow;
		lampLight = pointLight(surfacePoint, normal, true);
		shade -= lampLight;
	}
	else
	{
		shade += faceShading;
		lampLight = pointLight(surfacePoint, normal, false);
		shade -= lampLight;
	}
#ifdef RELIEF
	// The faces' own light on the tilted face, by the cosine law their shading is made with; less of it in the sun's shadow.
	float reliefShade = -dot(reliefTilt, indoors ? uSunDir : uShadingDir) * max(indoors ? 0.5 : uShadingTurn, ReliefLeastTurn) * (1.0 - ReliefInShadow * sunShadowShare);
	shade += reliefShade;
#endif
	float flare = 0.0;
	if (!hit.emissive && uFlareCount > 0)
	{
		flare = flareLight(surfacePoint, normal, uShadows != 0);
		shade -= flare * 10.0;
	}
	if (uMuzzleFlashLight > 0.0)
	{
		float dx = surfacePoint.x - uMuzzleFlashPos.x, dy = surfacePoint.y - uMuzzleFlashPos.y, dz = surfacePoint.z - uMuzzleFlashPos.z;
		float distanceSquared = dx * dx + dy * dy + dz * dz;
		if (distanceSquared < 96.0 * 96.0)
		{
			float closeness = 1.0 - sqrt(distanceSquared) / 96.0;
			shade -= closeness * closeness * uMuzzleFlashLight * (4.0 + 6.0 * uNight);
		}
	}
	// A UFO's light on what is around it and on itself.
	int ufoLighting = -1;
	float ufoTint = 0.0, ufoOuterShare = 0.0;
	bool onUfo = ((ufoMarks >> 8) & 0x80u) != 0u;
	if (ufoGlow > 0.004 && !hit.emissive && (ufoMarks & 0xFFu) != 0u)
	{
		ufoLighting = int(ufoMarks & 0xFFu) - 1;
		float darkness = uUnderwater != 0 ? 0.6 : uNight, glow = ufoGlow * uUfoBreath;
		shade -= glow * (2.0 + 6.0 * darkness);
		float strength = onUfo && indoors ? UfoInsideTint + UfoInsideTintNight * darkness : onUfo ? 0.35 + 0.3 * darkness : 0.6 + 0.4 * darkness;
		ufoTint = min(0.9, glow * strength);
		ufoOuterShare = onUfo ? 0.0 : 1.0 - smoothStep(0.15, 0.55, ufoGlow);
	}
	if (!hit.emissive && uUnderwater != 0 && faceIndex == 4 && hit.t < 480.0)
	{
		float seconds = uCloudTime;
		float ripple = sin(surfacePoint.x * 0.31 + seconds * 1.7) + sin(surfacePoint.y * 0.27 - seconds * 1.3) + sin((surfacePoint.x - surfacePoint.y) * 0.19 + seconds * 0.9);
		if (ripple > 1.3) shade -= (ripple - 1.3) * 1.8;
	}
	// (Setting "Ambient occlusion": corners and creases darker.)
	float creaseShade = 0.0;
	if (uAmbientOcclusion != 0 && !hit.emissive && !onSea && hit.t < CreaseFadeTo)
	{
#ifdef ISO_KEPT
		// (in 16383rds, kept or not: a frame that finds it and one that takes it show the same)
		float closed = keptCrease;
		if (closed < 0.0)
		{
			uint share = uint(clamp(crease(rayOrigin + rayDirection * hit.t + normal * 0.5, normal), 0.0, 1.0) * 16383.0 + 0.5);
			closed = float(share) / 16383.0;
			if (isoKept.x != 0u) isoKept.y = (isoKept.y & 0x1FFFFu) | 1u << 17 | share << 18;
		}
#else
		float closed = -1.0;
#ifdef PASSES
		closed = creaseFound; // (as the light pass found it)
#endif
#ifdef LAMP_PASS
		closed = 0.0; // (not the lamp pass's)
#endif
		if (closed < 0.0) closed = crease(rayOrigin + rayDirection * hit.t + normal * 0.5, normal);
#ifdef LIGHT_PASS
		creaseFound = closed;
#endif
#endif
		creaseShade = CreaseShades * closed * (1.0 - smoothStep(CreaseFadeFrom, CreaseFadeTo, hit.t));
		shade += creaseShade;
	}
#ifdef METAL
	// Setting "Metallic surfaces": a UFO's parts are metal (see MetalShine in FirstPersonViewShared.h). The sun glints
	// on a face turned halfway between it and the eye; a face looked along shows the sky's light; and the light of
	// lamps, the flashlight and flares gleams on a face turned to the eye. Polished, on the face as it stands: "Surface
	// relief" leaves a UFO's parts smooth (see above).
	// (only the parts of the UFO's own data sets: not the ground under its outer wall, GitHub issue #291)
	bool metal = uMetal != 0 && onUfo && ((ufoMarks >> uint(16 + clamp(hit.part, 0, 3))) & 1u) != 0u && !hit.emissive && !unseen && !hit.ghost && !onSea;
	// (a diagonal wall's side is one flat slanted face of metal, its glint and its mirror: see slantNormal)
	uint slant = hit.axis == 0 || hit.axis == 1 ? (partInfo.x >> 6) & 3u : 0u;
	vec3 metalNormal = metal && slant != 0u ? slantNormal(slant, rayDirection) : normal;
	float metalFacing = 1.0; // (how squarely the face is turned to the eye)
	if (metal)
	{
		vec3 toEye = -normalize(rayDirection);
		metalFacing = max(0.0, dot(metalNormal, toEye));
		float sheen = 0.0;
		float day = uUnderwater != 0 || uOvercast != 0 || uSky == SkyVoid ? 0.0 : 1.0 - uNight;
		if (!indoors && day > 0.3 && dot(metalNormal, uSunDir) > 0.0)
		{
			sheen += MetalSun * pow(max(0.0, dot(metalNormal, normalize(uSunDir + toEye))), MetalShine) * day * (1.0 - sunShadowShare / day);
		}
		float lookedAlong = 1.0 - metalFacing;
		sheen += MetalRim * lookedAlong * lookedAlong * lookedAlong * (indoors ? 0.3 : 1.0) * (1.0 - 0.7 * uNight);
		sheen += MetalLamp * (lampLight + flare * 10.0) * pow(metalFacing, 6.0);
		shade -= sheen;
	}
#endif
	float placeShade = shade - faceShading - distanceShade(hit.t) - waveShade - sunShadow - creaseShade;
#ifdef RELIEF
	placeShade -= reliefShade;
#endif
	// Detail in the half-dark (see detailShade): what the 3D view adds to the place's own light never makes a face's colours
	// all its groups' darkest.
	float detailShade = keptDetail(shade, placeShade, baseColor);
	// Whole palette shades, the fraction dithered; black only where the place is really dark.
	int wholeShades = int(max(0.0, detailShade + dither(pixelX, pixelY)));
	float blackShare = clamp((placeShade - DarkOverflowFrom) / (DarkOverflowTo - DarkOverflowFrom), 0.0, 1.0);
	bool darkEnoughForBlack = !onSteadyUfo && blackShare > dither(pixelX + 1, pixelY + 2);
	if (rockCeilingMiddle >= 0 && !darkEnoughForBlack)
	{
		wholeShades = min(wholeShades, max(0, 15 - RockMottleShades - rockCeilingMiddle));
	}
	int darkest = onSea ? max(int(baseColor & 15u), WaterDarkestShade) : 15;
	// (down the colour's ramp, a white or a grey kept as it is where the ramp would turn it into a colour: see shadedColor)
	uint color = darkEnoughForBlack ? shadedOrBlack(baseColor, wholeShades) : shadedColor(baseColor, min(darkest, int(baseColor & 15u) + wholeShades) - int(baseColor & 15u));
	if (!onSea && !onSteadyUfo && int(baseColor & 15u) + wholeShades > 15)
	{
		color = fadedToBlack(baseColor | 15u, blackShare, dither(pixelX + 1, pixelY + 2));
	}
#ifdef METAL
	// (a highlight on metal: brighter than its drawing has it, in its own colour group; the fraction dithered)
	if (metal && shade < 0.0)
	{
		int brighter = int(min(min(MetalBrightest, float(color & 15u) * MetalRoom), -shade) + dither(pixelX + 2, pixelY + 3));
		color = (color & 0xF0u) | uint(max((color & 0xF0u) == 0u ? 1 : 0, int(color & 15u) - brighter));
	}
#endif
	if (flare * 1.5 > 0.04 + dither(pixelX + 1, pixelY + 3))
	{
		color = table(FlareRow, color); // the flare's light is red
	}
	if (ufoLighting >= 0 && ufoOuterShare <= 0.0 && onUfo)
	{
		int stride = min(12, int(floor(ufoTint * 12.0 + 0.5)));
		if (stride > 0) color = table(UfoRows + ufoLighting * RowsPerUfo + 2 + stride - 1, color);
	}
	else if (ufoTint > dither(pixelX + 3, pixelY + 2))
	{
		color = table(UfoRows + ufoLighting * RowsPerUfo + (ufoOuterShare > dither(pixelX + 1, pixelY) ? 1 : 0), color);
	}
	if (unseen)
	{
		color = table(UnseenRow, color);
	}
#ifdef REFLECTIONS
	bool mirrors = uReflections != 0 && (onSea || onPond) && uUnderwater == 0;
#else
	bool mirrors = false;
#endif
#ifdef MIRROR_FLAGS
	if (uReflections != 0 && (onSea || onPond) && uUnderwater == 0) mirrorWanted = true;
#endif
#ifdef METAL
	// (with "Reflections" the metal shows what its face mirrors: that setting is every mirror's, the owner's word)
	bool metalMirrors = metal && uReflections != 0 && !onPond;
#ifdef REFLECTIONS
	mirrors = mirrors || metalMirrors;
#endif
#ifdef MIRROR_FLAGS
	if (metalMirrors) mirrorWanted = true;
#endif
#endif
#ifdef COLORED_LIGHTS
	bool colorLit = uColorLightCount > 0;
#else
	bool colorLit = false;
#endif
	if (uSmoothLight != 0 || colorLit || mirrors)
	{
		// (Setting "Smooth light", for the full-colour picture: where the palette's picture dithers between two shades,
		// the mix of the two by the shade's fraction; likewise into black where the place is dark, into the flare's red,
		// and into the haze. A UFO's tint and unseen terrain keep the palette's colour; only their haze is smooth.
		// Setting "Coloured lights": their light added, before the haze.)
		vec3 rgb = paletteRgb(color);
		if (uSmoothLight != 0 && !unseen && ufoLighting < 0)
		{
			float exact = max(0.0, detailShade);
			int low = int(exact);
			float share = exact - float(low);
			int cap = rockCeilingMiddle >= 0 ? max(0, 15 - RockMottleShades - rockCeilingMiddle) : 99;
			int lowSteps = min(darkest, int(baseColor & 15u) + min(low, cap)) - int(baseColor & 15u), highSteps = min(darkest, int(baseColor & 15u) + min(low + 1, cap)) - int(baseColor & 15u);
			uint lowLit = shadedColor(baseColor, lowSteps), highLit = shadedColor(baseColor, highSteps);
			rgb = mix(shadedRgb(baseColor, lowSteps), shadedRgb(baseColor, highSteps), share);
#ifdef METAL
			if (metal && shade < 0.0)
			{
				float up = min(min(MetalBrightest, float(baseColor & 15u) * MetalRoom), -shade);
				int least = (baseColor & 0xF0u) == 0u ? 1 : 0;
				uint lowBright = (baseColor & 0xF0u) | uint(max(least, int(baseColor & 15u) - int(up)));
				uint highBright = (baseColor & 0xF0u) | uint(max(least, int(baseColor & 15u) - int(up) - 1));
				rgb = mix(paletteRgb(lowBright), paletteRgb(highBright), up - floor(up));
			}
#endif
			if (fadeColor != 0u && fadeColor != baseColor)
			{
				// (an animated part between two frames: the other frame's colour in the same light, mixed in)
				rgb = mix(rgb, mix(shadedRgb(fadeColor, min(darkest, int(fadeColor & 15u) + min(low, cap)) - int(fadeColor & 15u)),
					shadedRgb(fadeColor, min(darkest, int(fadeColor & 15u) + min(low + 1, cap)) - int(fadeColor & 15u)), share), fadeShare);
			}
			if (!onSteadyUfo && blackShare > 0.0)
			{
				rgb = mix(rgb, mix(shadedOrBlackRgb(baseColor, low), shadedOrBlackRgb(baseColor, low + 1), share), blackShare);
			}
			float red = clamp(flare * 1.5 - 0.04, 0.0, 1.0);
			if (red > 0.0)
			{
				rgb = mix(rgb, mix(paletteRgb(table(FlareRow, lowLit)), paletteRgb(table(FlareRow, highLit)), share), red);
			}
		}
#ifdef COLORED_LIGHTS
		if (colorLit && !hit.emissive && !unseen) rgb = coloredLight(rgb, paletteRgb(baseColor), surfacePoint, normal);
#endif
#ifdef REFLECTIONS
		if (mirrors)
		{
			// (Setting "Reflections": one ray off the sea's face; what it meets in the game's light there, or the sky.)
			float share;
			vec3 mirrored;
#ifdef METAL
			if (metalMirrors)
			{
				// (off the metal's own face; more of it the more the face is looked along, as metal does)
				mirrored = reflect(normalize(rayDirection), metalNormal);
				float lookedAlong = 1.0 - metalFacing;
				share = MetalMirror * (0.33 + 0.67 * lookedAlong * lookedAlong);
			}
			else
#endif
			if (onScreen && glassScreen) mirrored = glassScreenMirror(rayDirection, normal, share);
			else if (onScreen) mirrored = screenMirror(rayDirection, normal, surfacePoint, hit.t, share);
			else mirrored = seaMirror(rayDirection, surfacePoint.x, surfacePoint.y, hit.t, onPond ? PondSwell : 1.0, share);
#ifdef MIRROR_RECORD
			// (noted for the mirror pass: nothing of it here; behind a pane, whose own mirror is the one noted, the sky's
			// colour that way, no ray)
			vec3 seen = vec3(0.0);
			if (hit.glass) seen = skyRgbTowards(mirrored, pixelX, pixelY);
			else
			{
				mirrorKind = 1u;
				mirrorFrom = surfacePoint;
				mirrorWay = mirrored;
			}
#else
			vec3 seen = mirrorSeen(surfacePoint, mirrored, min(uMaxDistance, 640.0), pixelX, pixelY);
#endif
			vec3 tint = vec3(1.0);
#ifdef METAL
			if (metalMirrors)
			{
				// (metal colours what it mirrors: by its own colour group's brightest)
				vec3 own = paletteRgb((baseColor & 0xF0u) | uint((baseColor & 0xF0u) == 0u ? 1 : 0));
				tint = own / max(1.0, max(own.r, max(own.g, own.b)));
				seen *= tint;
			}
#endif
			rgb = mix(rgb, seen, share);
#ifdef MIRROR_RECORD
			mirrorShare = tint * share;
#endif
		}
#endif
		float haze = terrainHaze(hit.t);
		if (uSmoothLight == 0) haze = float(clamp(int(haze * float(HazeSteps) + dither(pixelX + 2, pixelY + 1)), 0, HazeSteps)) / float(HazeSteps); // (in the palette's steps, dithered as there)
		if (haze > 0.0) rgb = mix(rgb, paletteRgb(scene(SceneHaze)), haze);
#ifdef MIRROR_RECORD
		if (haze > 0.0) mirrorShare *= 1.0 - haze;
#endif
		fullColor = rgb;
		fullColorSet = true;
	}
	return hazeColor(color, terrainHaze(hit.t), pixelX + 2, pixelY + 1);
}

#ifdef LIGHT_SHAFTS
const int ShaftSteps = 20;        // places along a ray where the light in the air is added up
const float ShaftReach = 320.0;   // ... over this far at most (voxels; FirstPersonViewGpu.cpp's LightShaftReach: keep the two alike)
const float ShaftSmoke = 0.001;   // how much of the light a voxel of smoke throws towards the eye, for each of a tile's units of smoke
const float ShaftMost = 0.45;     // the most the air's light adds to a pixel, of full white
const float ShaftThickSmoke = 6.0; // smoke this thick (a tile's units, blended) takes two places as one (see lightShafts)

// The smoke at a point: blended between the four tiles round it on its level, so a cloud's light has no tile's edges.
float smokeAt(vec3 point)
{
	// (across the level only: the level's own smoke, blended between its tiles' middles. Blended up and down too, a level's
	// smoke filled half the level above and below with it, glowing in the light over the floor of the room above, where
	// the smoke itself is cut off: a player, GitHub issue #300, "smoke in 2nd floor displays in 3rd floor".)
	int level = int(floor(point.z / CellSize.z));
	if (level < 0 || level >= uSize.z) return 0.0;
	vec2 grid = point.xy / CellSize.xy - 0.5;
	ivec2 low = ivec2(floor(grid));
	vec2 along = grid - vec2(low);
	float smoke = 0.0;
	for (int corner = 0; corner < 4; ++corner)
	{
		ivec2 tile = low + ivec2(corner & 1, corner >> 1);
		if (tile.x < 0 || tile.y < 0 || tile.x >= uSize.x || tile.y >= uSize.y) continue;
		float held = float((tileLightTexel((level * uSize.y + tile.y) * uSize.x + tile.x).z >> 8) & 0xFFu);
		vec2 share = mix(1.0 - along, along, vec2(corner & 1, corner >> 1));
		smoke += held * share.x * share.y;
	}
	return smoke;
}

/**
 * A ray's full colour with the light the air throws towards the eye on its way (setting "Light shafts"): the
 * flashlight's cone, the flares, the lamps by night and the coloured lights show as beams and glows where there is
 * smoke, and everywhere under the sea. The light is added up at ShaftSteps places along the ray, each by how much
 * smoke (or water) is there, the air nearer the eye dimming what the air behind it adds, and never more than
 * ShaftMost in all. Nothing hides a light from the air here: no shadow rays (twenty a pixel would cost
 * more than the whole picture), so a lamp behind a wall still glows in the smoke on this side of it. Where the
 * smoke is ShaftThickSmoke or thicker two places are taken as one, the light read halfway between them (the owner,
 * GitHub issue #309, on the cost of a dense cloud: "Fewer steps in thick smoke"): about half the work in a thick cloud,
 * thin smoke and clear air as before.
 * @param rgb The ray's colour (0..255 each).
 * @param span How far the ray went (voxels).
 */
vec3 lightShafts(vec3 rgb, vec3 rayDirection, float span)
{
	float stride = min(span, ShaftReach) / float(ShaftSteps);
	float night = uUnderwater != 0 ? 1.0 : uNight;
	vec3 added = vec3(0.0);
	float through = 1.0; // how much of what lies further off the air so far lets through
	int place = 0;
	for (int step = 0; step < ShaftSteps && place < ShaftSteps; ++step)
	{
		vec3 at = uEye + rayDirection * ((float(place) + 0.5) * stride);
		float smoke = uShaftSmoke != 0 ? smokeAt(at) : 0.0;
		// (thick smoke: this place and the next as one, read halfway between them)
		int span = smoke >= ShaftThickSmoke && place + 2 <= ShaftSteps ? 2 : 1;
		if (span == 2) at = uEye + rayDirection * ((float(place) + 1.0) * stride);
		place += span;
		float thick = uShaftAir + smoke * ShaftSmoke;
		if (thick <= 0.0) continue;
		vec3 light = vec3(0.0);
		if (uFlashlight == 1 || uFlashlight == 2)
		{
			// (The flashlight's cone, as pointLight has it. The far light has none: it stands where it lights.)
			float range = uFlashlight == 2 ? 16.0 * 20.0 : 16.0 * 14.0;
			vec3 fromLight = at - uFlashlightPos;
			float away = length(fromLight);
			if (away > 0.5 && away < range)
			{
				float cosine = dot(fromLight, uForwardInVoxels) / away;
				float beam = uFlashlight == 2 ? smoothStep(0.974, 0.990, cosine) + 0.18 * smoothStep(0.914, 0.974, cosine) : smoothStep(0.8, 0.96, cosine);
				float falloff = 1.0 - (uFlashlight == 2 ? 0.85 : 1.0) * away / range;
				// (Not right at the lamp: the air there, all but in the eye, would glare over the corner of the picture.)
				light += vec3(0.88, 0.93, 1.0) * (beam * falloff * falloff * smoothStep(16.0, 96.0, away));
			}
		}
		for (int flare = 0; flare < uFlareCount; ++flare)
		{
			float near = max(0.0, 1.0 - distance(uFlares[flare].xyz, at) / FlareReach);
			light += vec3(1.0, 0.45, 0.3) * (near * near * uFlares[flare].w * uFlareFlicker[flare]);
		}
		if (night > 0.3)
		{
			for (int lamp = 0; lamp < uLampCount; ++lamp)
			{
				float near = max(0.0, 1.0 - distance(uLamps[lamp].xyz, at) / LampReach);
				light += vec3(1.0, 0.9, 0.72) * (near * near * uLamps[lamp].w * night * 0.6);
			}
		}
#ifdef COLORED_LIGHTS
		for (int colored = 0; colored < uColorLightCount; ++colored)
		{
			float near = max(0.0, 1.0 - distance(uColorLightAt[colored].xyz, at) / uColorLightAt[colored].w);
			light += uColorLightOf[colored].rgb * (near * near * uColorLightOf[colored].w);
		}
#endif
		// The air is no brighter than fully lit, however many lamps reach it; what a stretch of it
		// throws towards the eye it also takes from what lies behind (thin air: thick * stride, as
		// before; a thick cloud: no more than its light); and all of it together at most ShaftMost.
		// (A player, GitHub issue #155: a cloud of liquid nitrogen over a space station's floor lamps
		// was a white glare over two thirds of the view, each step and each lamp adding without end.)
		float share = 1.0 - exp(-thick * stride * float(span));
		added += min(light, vec3(1.0)) * (through * share);
		through *= 1.0 - share;
	}
	return min(rgb + min(added, vec3(ShaftMost)) * 255.0, vec3(255.0));
}
#endif

#ifdef ISO_RESULTS
// 3DIso's original art (research): FirstPersonView::isoShaded, isoArtAlong and the art's light in renderRows, line for line.

// 3DIso's extra "coloured light" (FirstPersonView::isoLightAdded, isoColouredLight): the lights near a point added to a colour
// (unshaded, a little brighter, times the light's colour and power, falling off squared to its reach; no facing, no shadows),
// and back in the palette, the nearest colour, dithered.
vec3 isoLightAdded(uint raw, vec3 point, out bool lit)
{
	vec3 surface = paletteRgb(raw), added = vec3(0.0);
	lit = false;
	for (int index = 0; index < uIsoColourLights; ++index)
	{
		vec3 towards = uColorLightAt[index].xyz - point;
		towards.z *= ZScale;
		float span = sqrt(dot(towards, towards));
		if (span >= uColorLightAt[index].w) continue;
		float falling = 1.0 - span / uColorLightAt[index].w;
		float power = falling * falling * uColorLightOf[index].w * 0.75;
		if (power < 0.02) continue;
		added += (surface * 0.9 + vec3(40.0)) * uColorLightOf[index].rgb * power;
		lit = true;
	}
	return added;
}

uint isoColouredLight(uint shaded, uint raw, vec3 point, int pixelX, int pixelY)
{
	bool lit;
	vec3 added = isoLightAdded(raw, point, lit);
	if (!lit) return shaded;
	float wobble = (dither(pixelX, pixelY) - 0.5) * 8.0;
	ivec3 rgb = clamp(ivec3(paletteRgb(shaded) + added + vec3(wobble)), ivec3(0), ivec3(255));
	return blendByte(768 + ((rgb.r >> 3) << 10 | (rgb.g >> 3) << 5 | (rgb.b >> 3)));
}

// A colour shaded as the map blits terrain: down its group by the shade, black past the group's end; under the map's
// night vision, in its group.
uint isoShaded(uint color, int shade)
{
	if (uIsoNightVision != 0)
	{
		int shaded = int(color & 15u) + shade;
		return (shaded & 0xF0) != 0 ? 15u : uint(((uIsoNightVision - 1) << 4) | shaded);
	}
	uint shaded = (color + uint(shade)) & 0xFFu;
	return ((shaded ^ color) & 0xF0u) != 0u ? 15u : shaded;
}

// What the painter found at a pixel: the frame's pixel, the map's shade, the tile and part, how far along the ray it lies
// (a floor pushed back), where it's lit from (not pushed back) and its place.
struct IsoArt
{
	uint raw;
	int shade, tile, part;
	float distance, lightDistance;
	vec3 point;
};

/**
 * The map's painter for one pixel: every tile whose frames can cover the map's pixel, on each level shown, in the order
 * the map draws them (level by level up, then south, then east; in a tile its floor, west wall, north wall, object), the
 * last with a pixel there wins (see FirstPersonView::isoArtAlong).
 * @param whole, fraction The map's pixel (less the map's offset) the view's pixel's middle is in: whole pixels, and the rest.
 */
bool paintIso(ivec2 whole, vec2 fraction, vec3 origin, vec3 direction, out IsoArt art)
{
	art.raw = 0u; art.shade = 0; art.tile = 0; art.part = 0; art.distance = Infinity; art.lightDistance = Infinity; art.point = vec3(0.0);
	int pixelX = whole.x + int(floor(fraction.x)), pixelY = whole.y + int(floor(fraction.y));
	// (the levels' cut sliding between two levels: the level it's in shows only its art below the cut)
	float cutLevels = uClipTop / 24.0;
	bool cutBetween = abs(cutLevels - floor(cutLevels + 0.5)) > 0.01;
	int topLevel = cutBetween ? int(floor(cutLevels)) : uIsoViewLevel;
	int lowU = int(ceil(float(pixelX - 31) / 16.0)), highU = int(floor(float(pixelX) / 16.0));
	for (int z = min(topLevel, uSize.z - 1); z >= uIsoLowLevel; --z)
	{
		int highV = int(floor(float(pixelY + 24 * z) / 8.0)) + 3, lowV = int(floor(float(pixelY + 24 * z - 40) / 8.0)) - 1;
		int highY = int(floor(float(highV - lowU) / 2.0)), lowY = int(ceil(float(lowV - highU) / 2.0));
		for (int y = min(highY, uSize.y - 1); y >= max(lowY, 0); --y)
		{
			for (int u = highU; u >= lowU; --u)
			{
				int x = u + y, v = x + y;
				if (v < lowV || v > highV || x < 0 || x >= uSize.x) continue;
				int index = (z * uSize.y + y) * uSize.x + x;
				uvec4 tileArt = texelFetch(uIsoArt, uIsoTilesAt + index);
				if (tileArt == uvec4(0u)) continue;
				int tileX = x * 16 - y * 16, tileY = x * 8 + y * 8 - z * 24;
				for (int rank = 0; rank < 4; ++rank)
				{
					int part = 3 - rank; // (last drawn first: the object, the north wall, the west wall, the floor)
					uint entry = tileArt[part];
					if ((entry & 0xFFFFu) == 0u) continue;
					uvec4 frameInfo = texelFetch(uIsoArt, int(entry & 0xFFFFu) - 1);
					int yOffset = int((entry >> 21) & 0xFFu) - 128;
					int originY = tileY - yOffset;
					int width = int(frameInfo.y & 0xFFFFu), height = int(frameInfo.y >> 16);
					int spriteX = pixelX - tileX, spriteY = pixelY - originY;
					if (spriteX < 0 || spriteY < 0 || spriteX >= width || spriteY >= height) continue;
					if ((entry & (1u << 29)) != 0u && spriteX < width / 2) continue; // (a north wall beside a west wall: its right half)
					uint drawn;
					if (uIsoSmooth > 0 && frameInfo.z != 0u && (entry & 0x80000000u) != 0u && isoSmoothHere)
					{
						// (its smooth version, taken at the point itself)
						int bigWidth = int(frameInfo.w & 0xFFFFu), bigHeight = int(frameInfo.w >> 16);
						int bigX = clamp(int(floor((float(whole.x - tileX) + fraction.x) * float(uIsoSmooth))), 0, bigWidth - 1);
						int bigY = clamp(int(floor((float(whole.y - originY) + fraction.y) * float(uIsoSmooth))), 0, bigHeight - 1);
						drawn = texelFetch(uIsoFrames, int(frameInfo.z - 1u) + bigY * bigWidth + bigX).r;
					}
					else
					{
						drawn = texelFetch(uIsoFrames, int(frameInfo.x) + spriteY * width + spriteX).r;
					}
					if (drawn == 0u) continue;
					// Where on its tile the art pixel lies: a floor on the bottom, a wall on its tile's edge, an object on the
					// plane through the tile's middle square to the view.
					float artX = float(whole.x - tileX) + fraction.x, artY = float(whole.y - originY) + fraction.y;
					vec3 place = vec3(8.0, 8.0, 0.0);
					if (part == 1) place = vec3(1.0, 16.0 - artX, 24.0 + (16.0 - artX) / 2.0 + float(yOffset) - artY);
					else if (part == 2) place = vec3(artX - 16.0, 1.0, 24.0 + (artX - 16.0) / 2.0 + float(yOffset) - artY);
					else if (part == 3) place = vec3(artX / 2.0, 16.0 - artX / 2.0, 32.0 + float(yOffset) - artY);
					if (cutBetween && z == topLevel)
					{
						// (a floor fades in or out with the cut's way through its level, dithered, the pattern on the world as the
						// CPU's; the rest below the cut)
						bool shown = part == 0 ? ditherFixed(2 * whole.x + int(floor(fraction.x * 2.0)), 2 * whole.y + int(floor(fraction.y * 2.0))) < (uClipTop - float(z) * 24.0) / 24.0
							: float(z) * 24.0 + place.z < uClipTop;
						if (!shown) continue;
					}
					art.raw = drawn;
					art.shade = int((entry >> 16) & 31u);
					art.tile = index;
					art.part = part;
					if (part == 0 && direction.z < 0.0)
					{
						// (a floor lies on its tile's bottom; pushed back so that it hides no unit on its own level)
						art.lightDistance = (origin.z - (float(z) * 24.0 + 1.0)) / -direction.z;
						art.point = origin + direction * art.lightDistance;
						art.distance = art.lightDistance + 20.0;
					}
					else
					{
						art.point = vec3(float(x) * 16.0 + place.x, float(y) * 16.0 + place.y, float(z) * 24.0 + clamp(place.z, 0.5, 40.0));
						art.distance = dot(art.point - origin, direction);
						art.lightDistance = art.distance;
					}
					return true;
				}
			}
		}
	}
	return false;
}

// The flares' light at a point lit from any side (FirstPersonView::flareLight without a normal).
float isoFlareLight(vec3 point)
{
	float powers[8];
	int order[8];
	int count = 0;
	float darkness = uUnderwater != 0 ? 0.6 : 0.3 + 0.7 * uNight;
	for (int flare = 0; flare < uFlareCount && count < 8; ++flare)
	{
		float dx = uFlares[flare].x - point.x, dy = uFlares[flare].y - point.y, dz = uFlares[flare].z - point.z;
		float span = sqrt(dx * dx + dy * dy + dz * dz);
		if (span > FlareReach || span < 0.01) continue;
		float power = (1.0 - span / FlareReach) * (1.0 - span / FlareReach) * uFlares[flare].w * uFlareFlicker[flare] * darkness;
		if (power < 0.02) continue;
		powers[flare] = power;
		order[count] = flare;
		++count;
	}
	for (int sorted = 1; sorted < count; ++sorted)
	{
		for (int rank = sorted; rank > 0 && powers[order[rank - 1]] < powers[order[rank]]; --rank)
		{
			int swapped = order[rank - 1]; order[rank - 1] = order[rank]; order[rank] = swapped;
		}
	}
	for (int rank = 0; rank < count && rank < 2; ++rank)
	{
		if (uShadows == 0 || powers[order[rank]] < 0.08 || !shadowed(point, uFlares[order[rank]].xyz))
		{
			return powers[order[rank]];
		}
	}
	return 0.0;
}

// The check's numbers for an art pixel: its tile and part, that it's the art's (1 << 11), no marks on it (1 << 3: past the
// map's box; see putResult); none: nothing met.
uvec4 isoArtResult(bool found, IsoArt art, float markDepth, bool noMarks)
{
	return found ? uvec4(uint(art.tile), uint(art.part & 7) | (noMarks ? 1u << 3 : 0u) | 1u << 11 | uint(RAY_HIT) << 12 | art.raw << 16, 0u, floatBitsToUint(markDepth))
		: uvec4(0u, uint(RAY_FAR) << 12, 0u, floatBitsToUint(Infinity));
}

/**
 * An art pixel's colour, depth and full colour, lit as renderRows lights it: the map's shade; with the extra "smooth light"
 * the game's light where the pixel is in the world, and the flares' (red), dithered; in full colour between its two
 * nearest shades.
 */
void isoArtOut(bool found, IsoArt art, vec3 lightPoint, float depthDistance, float markDistance, float directionLength, int pixelX, int pixelY, bool first,
	out uint rayColor, out float rayDepth, out uint rayGlow, out vec3 rayFullColor)
{
	rayGlow = 0u;
	if (!found)
	{
		rayColor = 0u;
		rayDepth = Infinity;
		rayFullColor = vec3(0.0);
		if (first) putResult(isoArtResult(false, art, Infinity, true));
		return;
	}
	if (art.part == 0 && waterPixel(tileLightTexel(art.tile).w, art.raw)) rayGlow = 4u;
	uint color = isoShaded(art.raw, art.shade);
	bool smoothLit = (uIsoLight & 1) != 0, coloured = uIsoColourLights > 0 && uIsoNightVision == 0;
	bool fullSet = false;
	vec3 rgb = vec3(0.0);
	if ((smoothLit || uFlareCount > 0 || coloured) && art.shade < 16)
	{
		float ufoGlow;
		float shade = smoothLit ? lightAt(lightPoint, ufoGlow) : float(art.shade);
		float flare = uFlareCount > 0 ? isoFlareLight(lightPoint) : 0.0;
		shade -= flare * 10.0;
		if (smoothLit || flare > 0.0)
		{
			color = isoShaded(art.raw, clamp(int(shade + dither(pixelX, pixelY)), 0, 15));
			if (flare * 1.5 > 0.04 + dither(pixelX + 1, pixelY + 3)) color = table(FlareRow, color);
		}
		if (coloured) color = isoColouredLight(color, art.raw, lightPoint, pixelX, pixelY);
		if ((uIsoLight & 2) != 0)
		{
			float clamped = clamp(shade, 0.0, 15.0);
			int lower = int(clamped);
			rgb = mix(paletteRgb(isoShaded(art.raw, lower)), paletteRgb(isoShaded(art.raw, min(15, lower + 1))), clamped - float(lower));
			if (flare > 0.0)
			{
				float red = min(1.0, flare * 1.5);
				rgb.r = rgb.r * (1.0 + 0.35 * red) + 30.0 * red;
				rgb.g *= 1.0 - 0.25 * red;
				rgb.b *= 1.0 - 0.4 * red;
			}
			bool lit;
			if (coloured) rgb += isoLightAdded(art.raw, lightPoint, lit);
			rgb = clamp(rgb, vec3(0.0), vec3(255.0));
			fullSet = true;
		}
	}
	rayColor = color;
	rayFullColor = fullSet ? rgb : paletteRgb(color);
	rayDepth = depthDistance / directionLength;
	if (first) putResult(isoArtResult(true, art, markDistance / directionLength, false));
}
#endif

// The pixel of the view this fragment's ray is cast for (its block's first): the fragment's own place, but in one of
// "VR foveation"'s three goes, where the picture drawn into is smaller than the eye's (see main).
ivec2 rayPixel;

/**
 * One ray through this fragment's block of pixels and what it shows.
 * @param offset Where in the block it goes, from the block's middle, in blocks (0, 0: the middle, the CPU's ray).
 * @param first The block's first ray: the one whose findings go to the check against the CPU's.
 */
#ifdef WALK_PASS
// The walk pass's findings for a pixel, all the walk leaves for the shading (the hit's fields, the tile, how the ray ended,
// and its distances from where the walk would have begun without the first surfaces), in one picture (a Mac's program
// reads sixteen at most): the tile | the part + 1, the face (or the side it left by) + 1 << 4, ghost << 8, glass << 9,
// emissive << 10, how it ended << 12, the colour << 16, the glass's face + 1 << 24, 1 << 31 (written) | the voxel, five bits
// each, | where the ray went into glass, as a share of the distance in 65535ths, << 16 | the distance's bits.
void putHit(int rayEnd, Hit hit, int hitTile, float endDistance, int endAxis, float shift)
{
	int axis = rayEnd == RAY_HIT ? hit.axis : endAxis;
	float distance = (rayEnd == RAY_HIT ? hit.t : endDistance) + shift;
	uint glassShare = hit.glass && distance > 0.0 ? uint(clamp((hit.glassT + shift) / distance, 0.0, 1.0) * 65535.0 + 0.5) : 0u;
	ivec3 voxel = clamp(hit.voxel, ivec3(0), ivec3(31));
	outHit = uvec4(uint(hitTile),
		uint(hit.part + 1) & 7u | uint(axis + 1) << 4 | uint(hit.ghost) << 8 | uint(hit.glass) << 9 | uint(hit.emissive) << 10 | uint(rayEnd) << 12
			| (hit.color & 255u) << 16 | uint(hit.glassAxis + 1) << 24 | 1u << 31,
		uint(voxel.x) | uint(voxel.y) << 5 | uint(voxel.z) << 10 | glassShare << 16,
		floatBitsToUint(distance));
}
#elif defined(WALKED)
// The shading pass: what the walk pass found for this pixel (see putHit), as the walk itself would have left it.
int walkedHit(uvec4 walked, inout Hit hit, out int hitTile, out float endDistance, out int endAxis)
{
	hitTile = int(walked.x);
	int rayEnd = int((walked.y >> 12) & 15u), axis = int((walked.y >> 4) & 15u) - 1;
	float distance = uintBitsToFloat(walked.w);
	hit.part = int(walked.y & 7u) - 1;
	hit.ghost = ((walked.y >> 8) & 1u) != 0u;
	hit.glass = ((walked.y >> 9) & 1u) != 0u;
	hit.emissive = ((walked.y >> 10) & 1u) != 0u;
	hit.color = (walked.y >> 16) & 255u;
	hit.glassAxis = int((walked.y >> 24) & 3u) - 1;
	hit.voxel = ivec3(int(walked.z & 31u), int((walked.z >> 5) & 31u), int((walked.z >> 10) & 31u));
	hit.glassT = float(walked.z >> 16) / 65535.0 * distance;
	if (rayEnd == RAY_HIT) { hit.t = distance; hit.axis = axis; endDistance = 0.0; endAxis = -1; }
	else { endDistance = distance; endAxis = axis; }
	return rayEnd;
}
#endif

void shadeRay(vec2 offset, bool first, out uint rayColor, out float rayDepth, out uint rayGlow, out vec3 rayFullColor)
{
	bool wet = false;
	fullColorSet = false;
	fullColor = vec3(0.0); // (kept and given back round a mirror's look before anything set it: never read unset)
	// The block of pixels this ray colours (rows from the top), and its place on the image plane.
	int blockColumn = rayPixel.x, blockRow = rayPixel.y;
	int topRow = blockRow * uPixelSize, leftColumn = blockColumn * uPixelSize;
	// (An eye's picture in VR is off centre: as FirstPersonView::renderRows has it for an eye.)
	float planeV = uEyePlane.z > 0.0 ? (uEyePlane.y - (float(topRow) + float(uPixelSize) * (0.5 + offset.y))) / uEyePlane.z
		: (1.0 - (float(topRow) + float(uPixelSize) * (0.5 + offset.y)) * 2.0 / float(uViewSize.y)) * uHalfPlane.y;
	float planeU = uEyePlane.z > 0.0 ? ((float(leftColumn) + float(uPixelSize) * (0.5 + offset.x)) - uEyePlane.x) / uEyePlane.z
		: ((float(leftColumn) + float(uPixelSize) * (0.5 + offset.x)) * 2.0 / float(uViewSize.x) - 1.0) * uHalfPlane.x;
	// (3DIso, uOrtho: the rays parallel, along the view, each from its own place: the far eye's rays without its distance,
	// which single precision can't hold; see FirstPersonView::setIsoCamera)
	vec3 orthoAcross = (planeU * uRight + planeV * uUp) * uOrthoSpan;
	vec3 rayDirection = uOrtho == 1 ? uForward : uForward + planeU * uRight + planeV * uUp;
	rayDirection.z /= ZScale;
	float directionLength = sqrt(rayDirection.x * rayDirection.x + rayDirection.y * rayDirection.y + rayDirection.z * rayDirection.z);
	rayDirection /= directionLength;

	Hit hit;
	hit.color = 0u; hit.t = 0.0; hit.axis = -1; hit.part = 0; hit.voxel = ivec3(0); hit.glassT = 0.0; hit.glassAxis = -1;
	float ghostThreshold = uIsoTurned == 2 ? -1.0 : dither(blockColumn, blockRow) / uGhostScale; // (3DIso on the map's slant: ghosts solid, as the map draws them)
	float solidGhostThreshold = uSeeThroughCrops != 0 && uIsoTurned != 2 ? dither(blockColumn, blockRow) / SeeThroughCropOpacity : 0.0;
	int hitTile, endAxis;
	float endDistance;
	// 3DIso's flight (as FirstPersonView::renderRows): an eye outside the map (high over it, far off) casts from where the
	// ray enters the map under uClipTop, that stretch added to the depth; a ray that never does shows the sky above the
	// horizon and the ground beyond the map below it (met from a point on the ray above the border's posts).
	vec3 rayOrigin = uEye;
	float skipped = 0.0;
	const float OrthoBack = 4096.0;
	if (uOrtho == 1)
	{
		vec3 start = orthoAcross - uForward * OrthoBack;
		start.z /= ZScale;
		rayOrigin = uOrthoCentre + start;
		skipped = (uOrthoSpan - OrthoBack) * directionLength;
	}
	else if (uOrtho == 2)
	{
		// (the flight's far eye: each ray from where it crosses the plane through uOrthoCentre, uOrthoSpan ahead of the eye, less
		// OrthoBack: the same ray, without the eye's distance in single precision)
		vec3 crossing = orthoAcross;
		crossing.z /= ZScale;
		rayOrigin = uOrthoCentre + crossing - rayDirection * OrthoBack;
		skipped = uOrthoSpan * directionLength - OrthoBack;
	}
#ifdef ISO_RESULTS
	// 3DIso's original art (research): this pixel the map's painter's, by our 3D art's share (dithered, as renderRows has it);
	// what it found, from where the parallel ray starts (before the cut moves that on).
	bool isoArtHere = uIsoArtOn != 0 && !(uIsoVoxelShare >= 1.0 || (uIsoVoxelShare > 0.0 && dither(leftColumn + 5, topRow + 7) < uIsoVoxelShare));
	IsoArt art;
	bool artFound = false;
	vec3 artOrigin = rayOrigin;
	float artSkipped = skipped;
	isoSmoothHere = uIsoSmoothShare >= 1.0 || (uIsoSmoothShare > 0.0 && dither(leftColumn + 1, topRow + 2) < uIsoSmoothShare);
	if (isoArtHere) artFound = paintIso(uIsoMapWhole, uIsoMapPart + vec2(float(leftColumn), float(topRow)) * uIsoMapStep, rayOrigin, rayDirection, art);
#endif
	// (3DIso's flight: round the map black as 3DIso has it, dissolving into the 3D view's ground and sky, see uUnknownDark)
	bool aroundBlack = uIsoTurned != 0 || (uUnknownDark > 0.0 && dither(blockColumn + 2, blockRow + 3) < uUnknownDark);
	if (uClipTop > 0.0)
	{
		bool uncut = uCutFade > 0.0 && dither(blockColumn + 3, blockRow + 1) < uCutFade;
		float softCut = uClipSoftness > 0.0 ? -dither(blockColumn + 1, blockRow + 2) * uClipSoftness : 0.0;
		vec3 high = vec3(float(uSize.x) * 16.0, float(uSize.y) * 16.0, uncut ? float(uSize.z) * 24.0 : uClipTop + softCut), low = vec3(0.0, 0.0, uClipBottom);
		float enter = 0.0, leave = 1e30;
		for (int axis = 0; axis < 3; ++axis)
		{
			if (abs(rayDirection[axis]) < 1e-9) { if (rayOrigin[axis] < low[axis] || rayOrigin[axis] >= high[axis]) leave = -1.0; continue; }
			float nearSide = (low[axis] - rayOrigin[axis]) / rayDirection[axis], farSide = (high[axis] - rayOrigin[axis]) / rayDirection[axis];
			enter = max(enter, min(nearSide, farSide));
			leave = min(leave, max(nearSide, farSide));
		}
		if (leave <= enter + 0.02)
		{
#ifdef WALK_PASS
			rayColor = 0u; rayDepth = 0.0; rayGlow = 0u; rayFullColor = vec3(0.0);
			return; // (no walk: the shading pass sees the same and colours it)
#endif
#ifdef ISO_RESULTS
			if (isoArtHere)
			{
				// (off the map's box: still the painter's, a floor's art reaching past its front edge; in the map's shade)
				rayColor = artFound ? isoShaded(art.raw, art.shade) : 0u;
				rayDepth = artFound ? (art.distance + artSkipped) / directionLength : Infinity;
				rayGlow = 0u;
				rayFullColor = paletteRgb(rayColor);
				if (first) putResult(isoArtResult(artFound, art, Infinity, true));
				return;
			}
#endif
			float missDistance = Infinity;
			uint missColor = 0u;
			if (aroundBlack)
			{
				// (3DIso turned: the map's black round it)
			}
			else if (rayDirection.z >= 0.0)
			{
				missColor = skyColor(rayDirection, blockColumn, blockRow);
			}
			else
			{
				float above = GroundTop + float(uSurfaceLevel) * 24.0 + 48.0;
				float reach = (rayOrigin.z - above) / -rayDirection.z;
				if (reach > 0.0)
				{
					float groundDepth;
					missColor = colorOutsideMap(rayOrigin + rayDirection * reach, rayDirection, 0.0, 0, blockColumn, blockRow, groundDepth, wet);
					missDistance = reach + groundDepth;
				}
			}
			rayColor = missColor;
			rayDepth = (missDistance + skipped) / directionLength; // (from the eye, as the CPU's: see uOrtho 2)
			rayGlow = wet ? 4u : 0u;
			rayFullColor = paletteRgb(missColor);
			return;
		}
		enter += 0.01;
		rayOrigin = clamp(rayOrigin + rayDirection * enter, low, high - vec3(0.001));
		skipped += enter;
	}
#ifdef ISO_RESULTS
	if (isoArtHere && uIsoSwings == 0)
	{
#ifdef WALK_PASS
		rayColor = 0u; rayDepth = 0.0; rayGlow = 0u; rayFullColor = vec3(0.0);
		return;
#endif
		// (no door swinging: the art needs no walk through the voxels)
		isoArtOut(artFound, art, art.point - rayDirection * 2.0, art.distance + artSkipped, art.lightDistance + artSkipped, directionLength, leftColumn, topRow, first,
			rayColor, rayDepth, rayGlow, rayFullColor);
		return;
	}
#endif
#ifdef ISO_RESULTS
	isoGlassStops = isoArtHere;
#endif
	// The walk from the first surface on (see FirstSurfaceSource): the nearest one this pixel and the eight round it show
	// (a surface a pixel's middle just misses may still be in the way of this ray, a little off the middle with several
	// rays a pixel), a little before it. Nothing in the way before there, so the ray meets what it would have met.
	float reach = uMaxDistance, primeShift = 0.0;
#ifdef PASSES
	// lightFirst skips this texture entirely when neither result is used.
	if (uShadows != 0 || uAmbientOcclusion != 0)
	{
		uvec4 lit = texelFetch(uLight, rayPixel, 0);
		sunBlockedFound = uintBitsToFloat(lit.x);
		creaseFound = uintBitsToFloat(lit.y);
		lampAnswers = uLampsPassed != 0 ? lit.zw : uvec2(0u);
	}
#endif
#ifdef WALKED
	uvec4 walked = uWalked != 0 && first ? texelFetch(uWalkedHit, rayPixel, 0) : uvec4(0u);
	bool takeWalked = (walked.y >> 31) != 0u;
#else
	const bool takeWalked = false;
#endif
#if defined(FIRST_SURFACES) && !defined(PASSES)
	if (uPrimeOn != 0 && first && !takeWalked)
	{
		ivec2 last = textureSize(uPrimeDepth, 0) - 1;
		float nearest = Infinity;
		for (int across = -1; across <= 1; ++across)
			for (int down = -1; down <= 1; ++down)
				nearest = min(nearest, texelFetch(uPrimeDepth, clamp(rayPixel + ivec2(across, down), ivec2(0), last), 0).r);
		float primeStart = nearest * directionLength - skipped - FirstSurfaceMargin;
		if (nearest < 1e29 && primeStart > 0.0)
		{
			rayOrigin += rayDirection * primeStart;
			skipped += primeStart;
			reach -= primeStart;
			primeShift = primeStart;
		}
	}
#endif
#ifdef WALK_PASS
	int rayEnd = castRay(rayOrigin, rayDirection, reach, ghostThreshold, solidGhostThreshold, hit, hitTile, endDistance, endAxis);
	putHit(rayEnd, hit, hitTile, endDistance, endAxis, primeShift);
	rayColor = 0u; rayDepth = 0.0; rayGlow = 0u; rayFullColor = vec3(0.0);
	return;
#elif defined(PASSES)
	int rayEnd = walkedHit(walked, hit, hitTile, endDistance, endAxis); // (the walk pass always walked first: no walk here)
#elif defined(WALKED)
	int rayEnd = takeWalked ? walkedHit(walked, hit, hitTile, endDistance, endAxis)
		: castRay(rayOrigin, rayDirection, reach, ghostThreshold, solidGhostThreshold, hit, hitTile, endDistance, endAxis);
#else
	int rayEnd = castRay(rayOrigin, rayDirection, reach, ghostThreshold, solidGhostThreshold, hit, hitTile, endDistance, endAxis);
#endif
#ifdef ISO_RESULTS
	isoGlassStops = false;
#endif
	// What the walk found, before the shading changes any of it (for the check against the CPU's).
#ifdef RESULTS
	if (first) putResult(uvec4(uint(hitTile),
		uint(rayEnd == RAY_HIT ? (hit.part & 7) : 0) | uint((rayEnd == RAY_HIT ? hit.axis : endAxis) + 1) << 4 | uint(hit.ghost) << 8 | uint(hit.glass) << 9 | uint(hit.emissive) << 10 | uint(rayEnd) << 12
			| hit.color << 16,
		uint(hit.voxel.x) | uint(hit.voxel.y) << 8 | uint(hit.voxel.z) << 16,
		floatBitsToUint((rayEnd == RAY_HIT ? hit.t : endDistance) + primeShift))); // (from where the walk would have begun)
#endif

#ifdef ISO_RESULTS
	if (isoArtHere && !(rayEnd == RAY_HIT && hit.part < 0 && (!artFound || uint(art.tile) * 16u + uint(art.part == 0 ? 0 : art.part == 1 ? 4 : art.part == 2 ? 6
		: (texelFetch(uIsoArt, uIsoTilesAt + art.tile)[3] & (1u << 30)) != 0u ? 8 : 12) <= uint(hitTile) * 16u + 6u)))
	{
		// (doors swing: the art, but where the ray meets a swinging door the map would draw before it, the voxel door below;
		// the art lit where the ray met its own tile)
		bool ownHit = rayEnd == RAY_HIT && artFound && art.tile == hitTile && art.part != 0;
		isoArtOut(artFound, art, ownHit ? rayOrigin + rayDirection * (hit.t - 2.0) : art.point - rayDirection * 2.0,
			ownHit ? hit.t + skipped : art.distance + artSkipped, ownHit ? hit.t + skipped : art.lightDistance + artSkipped, directionLength, leftColumn, topRow, first,
			rayColor, rayDepth, rayGlow, rayFullColor);
		return;
	}
#endif
	// Colour the block by how the ray ended.
	uint color;
	float distanceAlongRay;
	// (3DIso: under its lowest level shown nothing, as "single layer" has it on the map)
	if (uClipBottom > 0.0 && rayEnd == RAY_HIT && rayOrigin.z + rayDirection.z * hit.t < uClipBottom - 0.01)
	{
		color = 0u;
		distanceAlongRay = Infinity;
	}
	else if (rayEnd == RAY_HIT)
	{
#ifdef ISO_RESULTS
		isoLitValid = false;
#endif
		color = shadeHit(hit, hitTile, rayOrigin, rayDirection, blockColumn, blockRow, wet);
		distanceAlongRay = hit.t;
#ifdef ISO_RESULTS
		if (isoArtHere)
		{
			// (a door swinging within the original art, drawn as the CPU draws it there: no glass, no glow, no coloured light)
			hit.glass = false;
			hit.emissive = false;
		}
		else if (uIsoTurned == 2 && isoLitValid && uIsoColourLights > 0 && uIsoNightVision == 0)
		{
			// (3DIso, our 3D art on the map's slant: the coloured lights, as renderRows adds them; in full colour once)
			bool lit;
			vec3 added = isoLightAdded(isoRawColor, isoLitPoint, lit);
			if (lit)
			{
				fullColor = (fullColorSet ? fullColor : paletteRgb(color)) + added;
				fullColorSet = true;
				color = isoColouredLight(color, isoRawColor, isoLitPoint, blockColumn, blockRow);
			}
		}
#endif
	}
	else if (rayEnd == RAY_SIDE)
	{
		if (aroundBlack) { color = 0u; distanceAlongRay = Infinity; } // (3DIso turned: the map's black round it)
		else color = colorOutsideMap(rayOrigin, rayDirection, endDistance, endAxis, blockColumn, blockRow, distanceAlongRay, wet);
	}
	else if (rayEnd == RAY_FAR)
	{
		color = scene(SceneHaze);
		distanceAlongRay = Infinity;
	}
	else if (rayEnd == RAY_BOTTOM)
	{
		// #403. Empty space below an orbital map uses the same backdrop
		// as its sides. Perspective rays and reflections still see Earth.
		if (aroundBlack && (uSky == SkySpace || uSky == SkyOrbit)) { color = 0u; distanceAlongRay = Infinity; }
		else color = colorUnderMap(rayOrigin, rayDirection, endDistance, blockColumn, blockRow, distanceAlongRay);
	}
	else
	{
		if (aroundBlack) { color = 0u; distanceAlongRay = Infinity; }
		else color = colorOutsideMap(rayOrigin, rayDirection, endDistance, 2, blockColumn, blockRow, distanceAlongRay, wet);
	}
	if (hit.glass && !((uIsoTurned != 0 || uUnknownDark > 0.0) && (color == 0u || color == 15u))) // (3DIso and its flight's first stretch: not over the map's black)
	{
		// (What is seen through the pane in full colour: as the light left it, or, without "Smooth light", its palette colour.
		// The pane mirrors with "Reflections" either way: it did only with "Smooth light" too, the owner: "Lets make
		// without smooth also".)
		vec3 behind = fullColorSet ? fullColor : paletteRgb(color);
		color = table(GlassRow, color);
		// (As the glass table mixes each colour: a little paler and bluer. Through the goggles the table keeps to their
		// colours, and so does this: a player, GitHub issue #166, "gun fire makes night vision flash windows not night
		// vision": in full colour what was seen through a window stayed blue-grey among the goggles' green, and
		// changed with every shot's light.)
		vec3 through = behind;
		fullColor = uGoggles != 0 ? paletteRgb(color) : through * 0.7 + vec3(150.0, 180.0, 205.0) * 0.3;
#ifdef MIRROR_FLAGS
		if (uReflections != 0 && hit.glassAxis >= 0) mirrorWanted = true;
#endif
#ifdef REFLECTIONS
		if (uReflections != 0 && hit.glassAxis >= 0)
		{
			// (Setting "Reflections", a player's wish, GitHub issue #174, "reflections on glass panes": one ray off the
			// pane's face, from where the eye's ray went into it; what it meets in the game's light there, or the sky.
			// Weaker seen straight on, as glass is, and stronger the flatter the pane is looked along.)
			// (A fifth of the picture straight on, GlassMirror, and all but GlassMirrorMost of it along the pane; and the
			// pane's own pale blue, the sky a pane was painted with, is half as strong: the mirrored picture is that
			// now. It was 8 in 100 straight on over the pale blue, more only from 60 degrees aside: a player, GitHub
			// issue #224, "I don't think I've noticed it, not once". Through the goggles too, in their colours.)
			vec3 pane = rayOrigin + rayDirection * hit.glassT;
			vec3 mirrored = rayDirection;
			// (a diagonal pane: off the flat slanted face its voxels step along, see slantNormal; its glass just past where
			// the ray went in)
			uint slant = hit.glassAxis < 2 ? paneSlant(pane + rayDirection * 0.01) : 0u;
			float glancing;
			if (slant != 0u)
			{
				vec3 slanted = slantNormal(slant, rayDirection);
				mirrored = reflect(rayDirection, slanted);
				glancing = 1.0 - abs(dot(rayDirection, slanted));
			}
			else
			{
				mirrored[hit.glassAxis] = -mirrored[hit.glassAxis];
				glancing = 1.0 - abs(rayDirection[hit.glassAxis]);
			}
			float share = min(GlassMirrorMost, GlassMirror + (1.0 - GlassMirror) * glancing * glancing);
			if (uGoggles == 0) fullColor = through * 0.85 + vec3(150.0, 180.0, 205.0) * 0.15;
#ifdef MIRROR_RECORD
			mirrorKind = 2u;
			mirrorFrom = pane + mirrored * 0.5;
			mirrorWay = mirrored;
			mirrorShare = vec3(share);
			fullColor *= 1.0 - share;
#else
			vec3 seen = mirrorSeen(pane + mirrored * 0.5, mirrored, min(uMaxDistance, 480.0), blockColumn, blockRow);
			fullColor = mix(fullColor, seen, share);
#endif
			fullColorSet = true;
		}
#endif
	}
	rayFullColor = fullColorSet ? fullColor : paletteRgb(color);
#ifdef MIRROR_RECORD
	if (!fullColorSet) mirrorKind = 0u; // (the palette's colour shown: no mirror in it)
#endif
#ifdef LIGHT_SHAFTS
	if (uLightShaftsOn != 0) rayFullColor = lightShafts(rayFullColor, rayDirection, distanceAlongRay);
#endif
	rayColor = color;
	rayDepth = (distanceAlongRay + skipped) / directionLength;
	// Whether it shines (a UFO's light counts three times in the bloom).
	bool glowing = rayEnd == RAY_HIT && hit.emissive && distanceAlongRay < Infinity;
	rayGlow = !glowing ? 0u : hit.part >= 0 && (texelFetch(uModelInfo, int(texelFetch(uTiles, hitTile * 4)[hit.part / 2] >> uint(16 * (hit.part & 1))) & 0xFFFF).z >> 24) != 0u ? 3u : 1u;
	if (wet) rayGlow |= 4u; // WaterSurface shares the glow byte.
}

/**
 * Setting "VR foveation": how many pixels each way one ray colours where this pixel is, 1, 2 or 4, by how far from the
 * eye's view axis its cell of 4 x 4 pixels starts (a cell's pixels all answer alike). A headset's lens is sharp only
 * round the axis, so the rays are spent there. (FoveaFillSource has the same: keep the two alike.)
 */
int foveaStep(ivec2 at)
{
	if (uFovea.x <= 0.0 || uEyePlane.z <= 0.0) return 1;
	vec2 cell = vec2((at / 4) * 4) + 2.0;
	float away = length(cell * float(uPixelSize) - uEyePlane.xy) / (float(uViewSize.x) * 0.5);
	return away < uFovea.x ? 1 : away < uFovea.y ? 2 : 4;
}

#if !defined(MIRROR_WALK) && !defined(LEAN_LIGHT)
void main()
{
	// With "VR foveation", away from the eye's view axis only the first pixel of each 2 x 2 or 4 x 4 casts a ray, through
	// the middle of them; the others are filled from it after (see FoveaFillSource).
#ifdef MIRROR_PASS
	if (texelFetch(uMirrorFlags, ivec2(gl_FragCoord.xy), 0).r == 0u) discard; // (no mirror wanted here: the first go's pixel stands)
#endif
#ifdef MIRROR_FLAGS
	mirrorWanted = false;
#endif
	vec2 rayOffset = uRayOffset;
	rayPixel = ivec2(gl_FragCoord.xy);
	if (uFoveaCoarse > 0)
	{
		// Cast in three goes, one for each size of block, each into a picture with a pixel a block: here every pixel
		// drawn is a ray wanted, but for those of another go's zone, which lie together (a card works through a
		// picture in groups of neighbouring pixels, and a group is done only when its last ray is: one ray wanted
		// among its pixels and it takes as long as if all were, which is why thinning them out of one big picture,
		// below, saves next to nothing; a group with no ray wanted at all is done at once).
		rayPixel *= uFoveaCoarse;
		if (foveaStep(rayPixel) != uFoveaCoarse) discard;
		rayOffset += vec2(float(uFoveaCoarse - 1) * 0.5);
	}
	else
	{
		// In one go, into a picture as big as the eye's (with "Supersampling" too: its later rays look at their neighbours).
		int coarse = foveaStep(rayPixel);
		if (coarse > 1)
		{
			if ((rayPixel.x & (coarse - 1)) != 0 || (rayPixel.y & (coarse - 1)) != 0) discard;
			rayOffset += vec2(float(coarse - 1) * 0.5);
		}
	}
#ifdef LATER_RAYS
	// A second or further ray of the pixel: only where the first rays show an edge or fine texture: this pixel's full colour
	// against its eight neighbours', and its depth. On a flat stretch (most of a picture at a high resolution, where a
	// voxel covers many pixels) the pixel's first ray is handed on as it is: several rays there would all show the same.
	ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(uFirstTrue, 0) - 1;
	vec4 here = texelFetch(uFirstTrue, at, 0);
	float hereDepth = texelFetch(uFirstDepth, at, 0).r;
	float contrast = 0.0, depthStep = 0.0;
	for (int side = 0; side < 8; ++side)
	{
		ivec2 beside = clamp(at + ivec2(side < 3 ? -1 : side < 5 ? 0 : 1, side == 0 || side == 3 || side == 5 ? -1 : side == 1 || side == 6 ? 0 : 1), ivec2(0), last);
		vec3 apart = abs(texelFetch(uFirstTrue, beside, 0).rgb - here.rgb);
		contrast = max(contrast, max(apart.r, max(apart.g, apart.b)));
		float besideDepth = texelFetch(uFirstDepth, beside, 0).r;
		depthStep = max(depthStep, abs(besideDepth - hereDepth) / max(1.0, min(besideDepth, hereDepth)));
	}
	// (How many voxels wide the pixel is where it hits: under half of one the texture is drawn large.)
	float pixelSpan = uEyePlane.z > 0.0 ? hereDepth * float(uPixelSize) / uEyePlane.z : hereDepth * 2.0 * uHalfPlane.x * float(uPixelSize) / float(uViewSize.x);
	if (contrast < mix(NearContrast, FlatContrast, clamp(pixelSpan * 2.0, 0.0, 1.0)) && depthStep < 0.03)
	{
		outColor = texelFetch(uFirstColor, at, 0).r;
		outDepth = hereDepth;
		outGlow = uint(here.a * 255.0 + 0.5);
		outTrue = here;
		return;
	}
#endif
	vec3 rayFullColor;
#ifdef ISO_KEPT
	isoKept = uvec2(0u);
#endif
#ifdef WALK_PASS
	outHit = uvec4(0u); // (nothing walked: the shading pass walks or colours it itself)
	uint walkColor, walkGlow;
	float walkDepth;
	shadeRay(rayOffset, true, walkColor, walkDepth, walkGlow, rayFullColor);
#elif defined(LIGHT_PASS)
	uint lightColor, lightGlow;
	float lightDepth;
	shadeRay(rayOffset, true, lightColor, lightDepth, lightGlow, rayFullColor);
	outLight = uvec4(floatBitsToUint(sunBlockedFound), floatBitsToUint(creaseFound), 0u, 0u);
#elif defined(LAMP_PASS)
	uint lampColor, lampGlow;
	float lampDepth;
	shadeRay(rayOffset, true, lampColor, lampDepth, lampGlow, rayFullColor);
	outLamps = uvec4(0u, 0u, lampAnswers);
#else
	shadeRay(rayOffset, true, outColor, outDepth, outGlow, rayFullColor);
#if defined(ISO_RESULTS) && !defined(GLES)
	outTrue = vec4(rayFullColor.bgr / 255.0, float(outGlow) / 255.0); // (blue first, as the CPU keeps it: read back as it lies, see FirstPersonGpu.cpp's trueSwizzled)
#else
	outTrue = vec4(rayFullColor / 255.0, float(outGlow) / 255.0);
#endif
#endif
#ifdef ISO_KEPT
	outIsoKept = isoKept;
#endif
#ifdef MIRROR_RECORD
	// (where from: 21 bits a coordinate, x | y << 21 | z << 42, in two numbers; the share: a byte a colour channel)
	uvec3 fixedFrom = uvec3(clamp(mirrorFrom * 1024.0 + 0.5, vec3(0.0), vec3(2097151.0)));
	uvec3 shareBytes = uvec3(clamp(mirrorShare, vec3(0.0), vec3(1.0)) * 255.0 + 0.5);
	vec2 folded = foldWay(mirrorWay);
	outFlags = mirrorKind == 0u ? 0u : shareBytes.r | shareBytes.g << 8 | shareBytes.b << 16 | mirrorKind << 24;
	outMirrorRay = mirrorKind == 0u ? uvec4(0u) : uvec4(fixedFrom.x | fixedFrom.y << 21, fixedFrom.y >> 11 | fixedFrom.z << 10, floatBitsToUint(folded.x), floatBitsToUint(folded.y));
#elif defined(MIRROR_FLAGS)
	outFlags = mirrorWanted ? 1u : 0u;
#endif
}
#elif defined(MIRROR_WALK)
// The mirror pass (see MIRROR_RECORD): the pixels the first go noted a mirror's ray for; that ray walked, and what it meets
// (mirrorSeen), as much as the pixel takes of it, added to the pixel's full colour (blended so by the card).
void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	uint noted = texelFetch(uMirrorFlags, at, 0).r;
	if ((noted >> 24) == 0u) discard;
	uvec4 ray = texelFetch(uMirrorRays, at, 0);
	vec3 from = vec3(float(ray.x & 0x1FFFFFu), float(ray.x >> 21 | (ray.y & 0x3FFu) << 11), float(ray.y >> 10)) / 1024.0;
	vec3 way = unfoldWay(vec2(uintBitsToFloat(ray.z), uintBitsToFloat(ray.w)));
	rayPixel = at;
	fullColorSet = false;
	fullColor = vec3(0.0);
	vec3 seen = mirrorSeen(from, way, min(uMaxDistance, (noted >> 24) == 2u ? 480.0 : 640.0), at.x, at.y);
	vec3 share = vec3(float(noted & 255u), float((noted >> 8) & 255u), float((noted >> 16) & 255u)) / 255.0;
	outAdded = vec4(seen * share / 255.0, 0.0);
}
#elif defined(LEAN_LIGHT)
// The light pass, lean (see FirstPersonGpu.cpp, lightFirst): each pixel's ray as shadeRay sets it up in first person (one a
// pixel, no foveation, no cut), the walk pass's hit, and from them alone the two things the light pass finds: the share of
// the sun's rays blocked (the sun map first, as shadeHit) and the crease, as shadeHit finds them, wherever shadeHit may ask
// (a little more often: it takes them only where it gets to them). The whole shading, which the light pass was built from,
// isn't in it: a card runs it with few registers.
void main()
{
	rayPixel = ivec2(gl_FragCoord.xy);
	outLight = uvec4(floatBitsToUint(-1.0), floatBitsToUint(-1.0), 0u, 0u);
	int blockColumn = rayPixel.x, blockRow = rayPixel.y;
	int topRow = blockRow * uPixelSize, leftColumn = blockColumn * uPixelSize;
	vec2 offset = uRayOffset;
	float planeV = uEyePlane.z > 0.0 ? (uEyePlane.y - (float(topRow) + float(uPixelSize) * (0.5 + offset.y))) / uEyePlane.z
		: (1.0 - (float(topRow) + float(uPixelSize) * (0.5 + offset.y)) * 2.0 / float(uViewSize.y)) * uHalfPlane.y;
	float planeU = uEyePlane.z > 0.0 ? ((float(leftColumn) + float(uPixelSize) * (0.5 + offset.x)) - uEyePlane.x) / uEyePlane.z
		: ((float(leftColumn) + float(uPixelSize) * (0.5 + offset.x)) * 2.0 / float(uViewSize.x) - 1.0) * uHalfPlane.x;
	// (the ray as shadeRay starts it, the walk's distances counted from there: 3DIso's parallel rays or far eye each from its
	// own place near the map, and with a cut from where it enters the map under it; see shadeRay)
	vec3 orthoAcross = (planeU * uRight + planeV * uUp) * uOrthoSpan;
	vec3 rayDirection = uOrtho == 1 ? uForward : uForward + planeU * uRight + planeV * uUp;
	rayDirection.z /= ZScale;
	float directionLength = sqrt(rayDirection.x * rayDirection.x + rayDirection.y * rayDirection.y + rayDirection.z * rayDirection.z);
	rayDirection /= directionLength;
	vec3 rayOrigin = uEye;
	const float OrthoBack = 4096.0;
	if (uOrtho == 1)
	{
		vec3 start = orthoAcross - uForward * OrthoBack;
		start.z /= ZScale;
		rayOrigin = uOrthoCentre + start;
	}
	else if (uOrtho == 2)
	{
		vec3 crossing = orthoAcross;
		crossing.z /= ZScale;
		rayOrigin = uOrthoCentre + crossing - rayDirection * OrthoBack;
	}
	if (uClipTop > 0.0)
	{
		bool uncut = uCutFade > 0.0 && dither(blockColumn + 3, blockRow + 1) < uCutFade;
		float softCut = uClipSoftness > 0.0 ? -dither(blockColumn + 1, blockRow + 2) * uClipSoftness : 0.0;
		vec3 high = vec3(float(uSize.x) * 16.0, float(uSize.y) * 16.0, uncut ? float(uSize.z) * 24.0 : uClipTop + softCut), low = vec3(0.0, 0.0, uClipBottom);
		float enter = 0.0, leave = 1e30;
		for (int axis = 0; axis < 3; ++axis)
		{
			if (abs(rayDirection[axis]) < 1e-9) { if (rayOrigin[axis] < low[axis] || rayOrigin[axis] >= high[axis]) leave = -1.0; continue; }
			float nearSide = (low[axis] - rayOrigin[axis]) / rayDirection[axis], farSide = (high[axis] - rayOrigin[axis]) / rayDirection[axis];
			enter = max(enter, min(nearSide, farSide));
			leave = min(leave, max(nearSide, farSide));
		}
		if (leave <= enter + 0.02) return; // (no walk: nothing met)
		enter += 0.01;
		rayOrigin = clamp(rayOrigin + rayDirection * enter, low, high - vec3(0.001));
	}
#ifdef ISO_KEPT
	outIsoKept = uvec2(0u); // (nothing met: nothing kept)
#endif
	uvec4 walked = texelFetch(uWalkedHit, rayPixel, 0);
	if ((walked.y >> 31) == 0u) return;
	Hit hit;
	hit.color = 0u; hit.t = 0.0; hit.axis = -1; hit.part = 0; hit.voxel = ivec3(0); hit.glassT = 0.0; hit.glassAxis = -1;
	int hitTile, endAxis;
	float endDistance;
	if (walkedHit(walked, hit, hitTile, endDistance, endAxis) != RAY_HIT) return;
	vec3 normal = vec3(0.0, 0.0, 1.0);
	if (hit.axis >= 0)
	{
		normal.z = 0.0;
		normal[hit.axis] = rayDirection[hit.axis] > 0.0 ? -1.0 : 1.0;
	}
	float closed = -1.0, blocked = -1.0;
#ifdef ISO_KEPT
	// 3DIso drawn on the card whole (see FirstPersonGpu.cpp, keepIsoShading): this place's sun shadow and crease as the last
	// frame found them, where its pixel showed the same place on the same face, as the old 3DIso program keeps them; found
	// only where the picture shows something new. Kept in quarters and in 16383rds, found or taken alike.
	float keptBlocked = -1.0, keptCrease = -1.0;
	isoKept = uvec2(0u);
	if (hit.axis >= 0 && hitTile < 0x1FFFFF)
	{
		ivec3 voxel = clamp(hit.voxel, ivec3(0), ivec3(15, 15, 23));
		int perLevel = uSize.x * uSize.y;
		ivec3 tileAt = ivec3(hitTile % uSize.x, (hitTile / uSize.x) % uSize.y, hitTile / perLevel);
		vec3 within = clamp(rayOrigin + rayDirection * hit.t - vec3(tileAt * CellVoxels + voxel), 0.0, 0.999) * 4.0;
		uint quarters = hit.axis == 0 ? uint(within.y) | uint(within.z) << 2 : hit.axis == 1 ? uint(within.x) | uint(within.z) << 2 : uint(within.x) | uint(within.y) << 2;
		uint faceIndex = uint(hit.axis * 2 + (normal[hit.axis] < 0.0 ? 1 : 0));
		uint turnStep = uint(((blockRow + 3 + uDitherShift.y) & 3) * 4 + ((blockColumn + 1 + uDitherShift.x) & 3)); // (as the sun's rays below)
		isoKept = uvec2((uint(hitTile) + 1u) | quarters << 21 | faceIndex << 25 | turnStep << 28, uint(voxel.x) | uint(voxel.y) << 4 | uint(voxel.z) << 8);
		ivec2 from = ivec2(gl_FragCoord.xy) + uIsoKeptShift;
		if (uIsoKeptOn != 0 && all(greaterThanEqual(from, ivec2(0))) && all(lessThan(from, textureSize(uIsoKept, 0))))
		{
			uvec2 was = texelFetch(uIsoKept, from, 0).xy;
			if ((was.x & 0x0FFFFFFFu) == (isoKept.x & 0x0FFFFFFFu) && (was.y & 0x1FFFu) == isoKept.y)
			{
				if ((was.y & (1u << 13)) != 0u && was.x == isoKept.x) keptBlocked = float((was.y >> 14) & 7u) * 0.25;
				else was.y &= ~(15u << 13);
				if ((was.y & (1u << 17)) != 0u) keptCrease = float(was.y >> 18) / 16383.0;
				isoKept.y = was.y;
			}
		}
	}
	if (uAmbientOcclusion != 0 && !hit.emissive && hit.t < CreaseFadeTo)
	{
		closed = keptCrease;
		if (closed < 0.0)
		{
			uint share = uint(clamp(crease(rayOrigin + rayDirection * hit.t + normal * 0.5, normal), 0.0, 1.0) * 16383.0 + 0.5);
			closed = float(share) / 16383.0;
			if (isoKept.x != 0u) isoKept.y = (isoKept.y & 0x1FFFFu) | 1u << 17 | share << 18;
		}
	}
#else
	if (uAmbientOcclusion != 0 && !hit.emissive && hit.t < CreaseFadeTo) closed = crease(rayOrigin + rayDirection * hit.t + normal * 0.5, normal);
#endif
	float daylight = uUnderwater != 0 || uOvercast != 0 || uSky == SkyVoid ? 0.0 : 1.0 - uNight;
	if (uShadows != 0 && daylight > 0.3 && dot(normal, uSunDir) > 0.05 && hit.t < 640.0)
	{
#ifdef ISO_KEPT
		if (keptBlocked >= 0.0) blocked = keptBlocked;
		else
		{
#endif
		vec3 surfacePoint = rayOrigin + rayDirection * hit.t + normal * 1.5;
		int sunRays = uSoftShadows != 0 ? 4 : 1;
		float found = 0.0;
		int sunSays = sunRays == 1 ? sunMapSays(surfacePoint, normal) : 0; // (surely in the sun or its shadow: no ray)
		if (sunSays != 0) sunRays = 0;
		if (sunSays < 0) found = 1.0;
		blocked = sunRaysBlocked(surfacePoint, blockColumn, blockRow, sunRays, found);
#ifdef ISO_KEPT
		blocked = float(uint(clamp(blocked, 0.0, 1.0) * 4.0 + 0.5)) * 0.25;
		if (isoKept.x != 0u) isoKept.y = (isoKept.y & ~(15u << 13)) | 1u << 13 | uint(blocked * 4.0 + 0.5) << 14;
		}
#endif
	}
	outLight = uvec4(floatBitsToUint(blocked), floatBitsToUint(closed), 0u, 0u);
#ifdef ISO_KEPT
	outIsoKept = isoKept;
#endif
}
#endif
)";

/**
 * Setting "VR foveation": the rays' pictures made whole. Away from the eye's view axis only the first pixel of each
 * 2 x 2 or 4 x 4 has a ray (see the rays' main); here every pixel takes its ray's colour, depth, glow and full colour
 * from there, into the pictures the passes after read. The rays were cast in three goes into three sets of pictures, one
 * for each size of block, a pixel a block (uLayers 1); or in one go into one set as big as the eye's (uLayers 0: then
 * the three sets here are that one).
 */
// 3DIso (research): the sun map (see sunMapSays): a texel's column of the sun's light, from over the map down
// along it, and how high toward the sun (along uSunMapDir) the first thing it meets is; nothing: very low.
const char *const SunMapSource = R"(
uniform vec2 uSunMapFrom;
uniform float uSunMapStep;
uniform vec3 uSunAcross, uSunAlong, uSunMapDir;
uniform float uSunMapTop; // (how high toward the sun the columns start: over the map)
void main()
{
	vec2 place = uSunMapFrom + (floor(gl_FragCoord.xy) + 0.5) * uSunMapStep;
	vec3 start = uSunAcross * place.x + uSunAlong * place.y + uSunMapDir * uSunMapTop;
	vec3 direction = -uSunMapDir;
	vec3 high = vec3(uSize) * CellSize;
	float segmentStart = 0.0, segmentEnd = 1.0e9;
	int enterAxis = -1;
	outSun = -1.0e9;
	if (!slab(start.x, direction.x, 0.0, high.x, segmentStart, segmentEnd, 0, enterAxis) || !slab(start.y, direction.y, 0.0, high.y, segmentStart, segmentEnd, 1, enterAxis)
		|| !slab(start.z, direction.z, 0.0, high.z, segmentStart, segmentEnd, 2, enterAxis)) return;
	float enter = segmentStart + 0.01;
	vec3 origin = clamp(start + direction * enter, vec3(0.0), high - vec3(0.001));
	Hit hit;
	int hitTile, endAxis;
	float endDistance;
	// (as the shadows' rays walk: ghosts seen through, glass too, see shadowed)
	if (castRay(origin, direction, 4096.0, 2.0, 2.0, hit, hitTile, endDistance, endAxis) == RAY_HIT) outSun = uSunMapTop - (enter + hit.t);
}
)";

// A light's shadow map (see lightMapShadow): its row of six faces, a texel a way out from the light (the face's axis one
// way or the other, the next two axes across it); from where the light's own shape ends (uLightStart: the rays of the
// lights' shadows stop short of it, see pointLight) the walk as the shadows' rays walk, to the light's reach.
const char *const LightMapSource = R"(
uniform vec3 uLightAt;
uniform float uLightStart, uLightReach;
uniform vec4 uLightCone; // a light that goes one way (the flashlight's): that way, and the least cosine with it (-2: every way)
uniform int uLightRow, uLightMapSide;
void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	int face = at.x / uLightMapSide, axis = face / 2;
	vec2 across = (vec2(at.x - face * uLightMapSide, at.y - uLightRow * uLightMapSide) + 0.5) / float(uLightMapSide) * 2.0 - 1.0;
	vec3 way = vec3(0.0);
	way[axis] = (face & 1) != 0 ? -1.0 : 1.0;
	way[(axis + 1) % 3] = across.x;
	way[(axis + 2) % 3] = across.y;
	vec3 direction = normalize(way);
	gl_FragDepth = 1.0; // (nothing met: far)
	if (dot(direction, uLightCone.xyz) < uLightCone.w) return; // (no light that way: no shadow to find)
	vec3 start = uLightAt + direction * uLightStart;
	vec3 high = vec3(uSize) * CellSize;
	float segmentStart = 0.0, segmentEnd = 1.0e9;
	int enterAxis = -1;
	if (!slab(start.x, direction.x, 0.0, high.x, segmentStart, segmentEnd, 0, enterAxis) || !slab(start.y, direction.y, 0.0, high.y, segmentStart, segmentEnd, 1, enterAxis)
		|| !slab(start.z, direction.z, 0.0, high.z, segmentStart, segmentEnd, 2, enterAxis)) return;
	float enter = max(segmentStart, 0.0), reach = uLightReach - uLightStart;
	if (enter >= reach || enter >= segmentEnd) return;
	vec3 origin = clamp(start + direction * enter, vec3(0.0), high - vec3(0.001));
	Hit hit;
	int hitTile, endAxis;
	float endDistance;
	// (as the shadows' rays walk: ghosts seen through, glass too, see walkShadow)
	if (castRay(origin, direction, reach - enter, 2.0, 2.0, hit, hitTile, endDistance, endAxis) == RAY_HIT) gl_FragDepth = clamp((uLightStart + enter + hit.t) / LightMapDepth, 0.0, 1.0);
}
)";

// The pointer's patch of the effects' notes (see FirstPersonGpu.cpp, packPatch): each note's four numbers as eight halves
// of 16 bits, whole numbers a float holds exactly, in a small float picture: a card reads floats back while it goes on
// drawing, where one (NVIDIA's) waits for its whole frame to give back whole numbers.
const char *const PatchPackSource = R"(
uniform usampler2D uNotes;
uniform ivec2 uPatchAt;  // the patch's first pixel in the notes
layout(location = 0) out vec4 outHalves;
void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	uvec4 note = texelFetch(uNotes, uPatchAt + ivec2(at.x / 2, at.y), 0);
	outHalves = vec4((at.x & 1) == 0 ? note & uvec4(0xFFFFu) : note >> 16u);
}
)";

const char *const FoveaFillSource = R"(
uniform usampler2D uColor, uGlow, uColorHalf, uGlowHalf, uColorQuarter, uGlowQuarter;
uniform sampler2D uDepth, uTrue, uDepthHalf, uTrueHalf, uDepthQuarter, uTrueQuarter;
uniform int uLayers;
uniform vec2 uFovea;
uniform vec3 uEyePlane;
uniform ivec2 uViewSize;
uniform int uPixelSize;
layout(location = 0) out uint outColor;
layout(location = 1) out float outDepth;
layout(location = 2) out uint outGlow;
layout(location = 3) out vec4 outTrue;

// (As in the rays' program: keep the two alike.)
int foveaStep(ivec2 at)
{
	if (uFovea.x <= 0.0 || uEyePlane.z <= 0.0) return 1;
	vec2 cell = vec2((at / 4) * 4) + 2.0;
	float away = length(cell * float(uPixelSize) - uEyePlane.xy) / (float(uViewSize.x) * 0.5);
	return away < uFovea.x ? 1 : away < uFovea.y ? 2 : 4;
}

void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	int coarse = foveaStep(at);
	// The pixel's block: its first pixel in the one big set, or its own pixel in its size's set.
	ivec2 from = uLayers != 0 ? at / coarse : (at / coarse) * coarse;
	if (coarse == 1)
	{
		outColor = texelFetch(uColor, from, 0).r;
		outDepth = texelFetch(uDepth, from, 0).r;
		outGlow = texelFetch(uGlow, from, 0).r;
		outTrue = texelFetch(uTrue, from, 0);
	}
	else if (coarse == 2)
	{
		outColor = texelFetch(uColorHalf, from, 0).r;
		outDepth = texelFetch(uDepthHalf, from, 0).r;
		outGlow = texelFetch(uGlowHalf, from, 0).r;
		outTrue = texelFetch(uTrueHalf, from, 0);
	}
	else
	{
		outColor = texelFetch(uColorQuarter, from, 0).r;
		outDepth = texelFetch(uDepthQuarter, from, 0).r;
		outGlow = texelFetch(uGlowQuarter, from, 0).r;
		outTrue = texelFetch(uTrueQuarter, from, 0);
	}
}
)";

/*
 * Several rays a pixel (setting "Supersampling"). The rays' program above casts one ray a pixel;
 * for several it is run once for each, the ray set off from the pixel's middle (uRayOffset),
 * each run into pictures of its own. This small program then makes the frame's picture of
 * them: where a pixel's rays all show one colour, that colour (a flat surface comes out exactly
 * as without them, dither and all); where they differ (an edge, a far fence, fine texture), the
 * palette colour nearest the mix of theirs (uBlend: the palette, then the nearest colour for
 * each cell of a 32 x 32 x 32 colour cube); the depth of the nearest; and it shines if any does.
 * (It is its own program, not a loop over the rays in the one above: at least one driver took
 * a minute to build that.)
 */
const char *const ResolveSource = R"(
uniform usampler2D uColor0, uColor1, uColor2, uColor3;
uniform sampler2D uDepth0, uDepth1, uDepth2, uDepth3;
uniform sampler2D uTrue0, uTrue1, uTrue2, uTrue3; // each ray in full colour, the glow with it (see outTrue)
uniform usamplerBuffer uBlend;
uniform int uSamples;
layout(location = 0) out uint outColor;
layout(location = 1) out float outDepth;
layout(location = 2) out uint outGlow;
layout(location = 3) out vec4 outTrue;

void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy);
	uint colors[4] = uint[4](texelFetch(uColor0, at, 0).r, texelFetch(uColor1, at, 0).r, 0u, 0u);
	float depths[4] = float[4](texelFetch(uDepth0, at, 0).r, texelFetch(uDepth1, at, 0).r, 0.0, 0.0);
	vec4 full[4] = vec4[4](texelFetch(uTrue0, at, 0), texelFetch(uTrue1, at, 0), vec4(0.0), vec4(0.0));
	if (uSamples > 2)
	{
		colors[2] = texelFetch(uColor2, at, 0).r; depths[2] = texelFetch(uDepth2, at, 0).r; full[2] = texelFetch(uTrue2, at, 0);
		colors[3] = texelFetch(uColor3, at, 0).r; depths[3] = texelFetch(uDepth3, at, 0).r; full[3] = texelFetch(uTrue3, at, 0);
	}
	uint glows[4] = uint[4](uint(full[0].a * 255.0 + 0.5), uint(full[1].a * 255.0 + 0.5), uint(full[2].a * 255.0 + 0.5), uint(full[3].a * 255.0 + 0.5));
	uint color = colors[0], glow = glows[0];
	float depth = depths[0];
	vec3 mixed = vec3(0.0), fullMixed = vec3(0.0);
	bool allSame = true;
	for (int ray = 0; ray < uSamples; ++ray)
	{
		if (colors[ray] != color) allSame = false;
		int entry = int(colors[ray]) * 3;
		mixed += vec3(float(texelFetch(uBlend, entry).r), float(texelFetch(uBlend, entry + 1).r), float(texelFetch(uBlend, entry + 2).r));
		fullMixed += full[ray].rgb;
		depth = min(depth, depths[ray]);
		// A shoreline sample may include a lamp. Keep its light and the water bit independently.
		glow = max(glow & 3u, glows[ray] & 3u) | ((glow | glows[ray]) & 4u);
	}
	if (!allSame)
	{
		ivec3 cell = clamp(ivec3(mixed / float(uSamples)) >> 3, ivec3(0), ivec3(31));
		color = texelFetch(uBlend, 768 + (cell.r << 10 | cell.g << 5 | cell.b)).r;
	}
	outColor = color;
	outDepth = depth;
	outGlow = glow;
	outTrue = vec4(fullMixed / float(uSamples), float(glow) / 255.0); // (in full colour: the rays' own mix, no palette between)
}
)";


/*
 * Fewer rays than pixels (setting "Render scale"). The rays' program casts its rays on a grid
 * smaller than the view; this small program then makes the view's pictures of theirs: each
 * pixel takes the palette colour, the depth and the glow of the ray whose share of the picture
 * it lies in (nothing is mixed: a palette colour is no number to mix, and a depth between a
 * wall's and the sky's is nowhere), and for the full-colour picture (setting "True colour") the
 * mix of the four rays round it by how near each is, leaving out those that hit something at
 * another depth than its own ray: surfaces come out smooth, their edges stay sharp. 3DIso's frames
 * (ISO_RESULTS) take their own ray's full colour too: the map's art stays in squares.
 */
const char *const UpscaleSource = R"(
uniform usampler2D uColor, uGlow;
uniform sampler2D uDepth, uTrue;
uniform vec2 uRaysPerBlock; // the rays' grid over the view's, each way (under 1)
layout(location = 0) out uint outColor;
layout(location = 1) out float outDepth;
layout(location = 2) out uint outGlow;
layout(location = 3) out vec4 outTrue;
#ifdef ISO_RESULTS
// (3DIso at the display's resolution: its packed findings, a pixel's own ray's, as its palette colour: see outIsoResult)
uniform usampler2D uIsoResults;
layout(location = 4) out uint outIsoResult;
#endif

void main()
{
	ivec2 last = textureSize(uColor, 0) - 1;
	vec2 place = gl_FragCoord.xy * uRaysPerBlock; // (in rays: a ray's middle is at its number and a half)
	ivec2 own = clamp(ivec2(place), ivec2(0), last);
	float depth = texelFetch(uDepth, own, 0).r;
	vec4 ownTrue = texelFetch(uTrue, own, 0);
	outColor = texelFetch(uColor, own, 0).r;
	outDepth = depth;
	outGlow = texelFetch(uGlow, own, 0).r;
#ifdef ISO_RESULTS
	outIsoResult = texelFetch(uIsoResults, own, 0).r;
	// (3DIso: its own ray's full colour too, as its palette colour, never a mix. The map draws its art's pixels as squares,
	// and at the map's size on a display twice as big, Render scale 50% casts a ray for each of its pixels: mixed with their
	// neighbours, the art's fine dither went to mud; a player, GitHub issue #300: the ground "MUDDY" in normal zoom.)
	outTrue = ownTrue;
#else
	vec2 between = place - 0.5;
	ivec2 low = ivec2(floor(between));
	vec2 along = between - vec2(low);
	vec3 mixed = vec3(0.0);
	float weights = 0.0;
	for (int corner = 0; corner < 4; ++corner)
	{
		ivec2 at = clamp(low + ivec2(corner & 1, corner >> 1), ivec2(0), last);
		float cornerDepth = texelFetch(uDepth, at, 0).r;
		// (The same surface: the same depth, give or take a tenth; the sky and the far haze, at no depth, with their like.)
		bool alike = cornerDepth == depth || abs(cornerDepth - depth) <= 0.1 * max(1.0, min(cornerDepth, depth));
		if (!alike) continue;
		float weight = ((corner & 1) != 0 ? along.x : 1.0 - along.x) * ((corner >> 1) != 0 ? along.y : 1.0 - along.y);
		mixed += texelFetch(uTrue, at, 0).rgb * weight;
		weights += weight;
	}
	outTrue = vec4(weights > 0.001 ? mixed / weights : ownTrue.rgb, ownTrue.a);
#endif
}
)";

/**
 * The units and effects, drawn on the card over the rays' picture (see FirstPersonGpu::drawEffects):
 * a pixel walks the frame's primitives that can touch it, in the order the CPU's passes draw
 * them, with the pixel's colour, depth, glow and veils as its own variables, started from the
 * rays' pictures. A pixel never needs another pixel's state, so nothing is read from a picture
 * being drawn: the pass needs no extension (OpenGL 3.3, OpenGL ES 3.2 and the Mac's 4.1 alike).
 * Each kind is the CPU's routine for it, a pixel at a time: FirstPersonView::drawSprite (as its
 * tilted path works a pixel out, from its own ray), drawGroundShade, drawDecals, drawLine3D.
 * A primitive is EffectTexels texels of four floats (see FirstPersonViewGpuEffects.cpp, which
 * writes them, for what each holds).
 */
/**
 * The units' voxel bodies on the card (setting "Voxel units"; FirstPersonView::recordVoxelUnit and drawVoxelUnit are
 * the CPU's): a body's little cubes are drawn by the card itself, before the units and effects, into two pictures of
 * their own (which body shows on each pixel with its colour, and how far ahead), each cube a square on the screen cut
 * to its six-sided outline, the nearest winning. The effects' shader then lays each body in at its turn (a primitive of
 * the kind EffectBody), as it does a sprite. A body's cubes are sent up once (uVoxels: a texel each: to the body's
 * right, ahead and up of its feet, and its colour, + 256 for a cube of an item in its hands); a frame sends only where
 * it stands. Six corners a cube, found by the vertex's number: no vertex data at all.
 */
const char *const BodyVertexSource = R"(
uniform samplerBuffer uVoxels;
uniform int uBase;             // the body's first cube in uVoxels
uniform vec3 uFeet;            // the middle of its feet from the eye, in voxels
uniform vec2 uTurn;            // the cosine and sine of the way it faces
uniform float uMeasure;        // voxels to one of the body's own measures
uniform float uFloorCut;       // nothing of it below this height (from the eye)
uniform float uCeilCut;        // nor at or above this one (the floor over its head)
uniform int uSkipItems;        // 1: without the items in its hands
uniform vec3 uForward, uRight, uUp; // the camera, in true proportions
uniform float uFocal;
uniform vec2 uAxis;
uniform ivec2 uViewSize;
uniform vec2 uEdges[3];        // a cube's three half edges on the screen, as seen straight ahead at a depth of one
uniform vec3 uLean;            // ... and how much deeper each goes
uniform vec2 uMiddle;          // the view's middle the lean is from
uniform int uCubes;            // 1: cut to their outlines (0: the squares round them)
flat out vec2 vCentre;
flat out float vDepth;
flat out int vColor, vOutlined;
flat out vec2 vEdge0, vEdge1, vEdge2;
flat out vec3 vReach;
void main()
{
	int corner = gl_VertexID % 6;
	vec4 voxel = texelFetch(uVoxels, uBase + gl_VertexID / 6);
	int colour = int(voxel.w);
	vec3 place = uFeet + vec3(voxel.x * uTurn.x + voxel.y * uTurn.y, voxel.x * uTurn.y - voxel.y * uTurn.x, voxel.z) * uMeasure;
	vec3 scaled = vec3(place.xy, place.z * ZScale);
	float ahead = dot(scaled, uForward);
	gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // (off the picture: a cube not drawn)
	vCentre = vec2(0.0); vDepth = 0.0; vColor = 0; vOutlined = 0; vEdge0 = vEdge1 = vEdge2 = vec2(0.0); vReach = vec3(0.0);
	if (ahead < 4.0 || place.z < uFloorCut || place.z >= uCeilCut || (uSkipItems != 0 && colour >= 256)) return;
	float nearer = 1.0 / ahead;
	vec2 centre = vec2(uAxis.x + dot(scaled, uRight) * uFocal * nearer, uAxis.y - dot(scaled, uUp) * uFocal * nearer);
	vec2 edges[3];
	vec2 reach = vec2(0.0);
	for (int axis = 0; axis < 3; ++axis)
	{
		edges[axis] = uEdges[axis] - (centre - uMiddle) * uLean[axis];
		reach += abs(edges[axis]);
	}
	vec2 halfSize = min(vec2(VoxelSplatHalfMax), reach * nearer);
	// (the pixels whose middles the square covers, and at least the one its own middle is in)
	vec2 first = min(floor(centre), ceil(centre - halfSize - 0.5)), last = max(floor(centre) + 1.0, floor(centre + halfSize - 0.5) + 1.0);
	vec2 at = vec2(corner == 0 || corner == 2 || corner == 5 ? first.x : last.x, corner < 2 || corner == 3 ? first.y : last.y);
	gl_Position = vec4(at / vec2(uViewSize) * 2.0 - 1.0, 0.0, 1.0);
	vCentre = centre;
	vDepth = ahead;
	vColor = colour & 255;
	vOutlined = uCubes != 0 && (halfSize.x > VoxelOutlineFrom || halfSize.y > VoxelOutlineFrom) ? 1 : 0;
	for (int axis = 0; axis < 3; ++axis) edges[axis] *= nearer;
	vEdge0 = edges[0]; vEdge1 = edges[1]; vEdge2 = edges[2];
	for (int axis = 0; axis < 3; ++axis)
	{
		float sum = 0.5 * length(edges[axis]);
		for (int other = 0; other < 3; ++other)
			if (other != axis) sum += abs(edges[axis].x * edges[other].y - edges[axis].y * edges[other].x);
		vReach[axis] = sum;
	}
}
)";

const char *const BodyFragmentSource = R"(
uniform sampler2D uRayDepth;   // the rays' depth: nothing of a body shows behind the world
uniform int uPixelSize;        // pixels a ray coloured each way
uniform int uNumber;           // 1 + the body's primitive's number
uniform int uShade;            // the shade of the light on it
uniform float uOpacity;        // how much of it shows (dithered)
uniform float uDepthFar;       // this camera's hardware depth range; shared by all bodies
flat in vec2 vCentre;
flat in float vDepth;
flat in int vColor, vOutlined;
flat in vec2 vEdge0, vEdge1, vEdge2;
flat in vec3 vReach;
layout(location = 0) out uint outNote;   // the body's number << 8 | the pixel's colour
layout(location = 1) out float outDepth; // how far ahead
const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	if (vOutlined != 0 && pixel != ivec2(floor(vCentre)))
	{
		// (in the cube's six-sided outline: across each edge no farther from its middle than the other two reach)
		vec2 from = vec2(pixel) + 0.5 - vCentre;
		if (abs(vEdge0.x * from.y - vEdge0.y * from.x) > vReach.x || abs(vEdge1.x * from.y - vEdge1.y * from.x) > vReach.y
			|| abs(vEdge2.x * from.y - vEdge2.y * from.x) > vReach.z) discard;
	}
	if (vDepth >= texelFetch(uRayDepth, pixel / uPixelSize, 0).r) discard;
	if (uOpacity < 1.0 && Bayer[(pixel.y & 3) * 4 + (pixel.x & 3)] / 16.0 >= uOpacity) discard;
	uint colour = uint(vColor);
	if (uShade > 0)
	{
		uint shaded = colour + uint(uShade);
		colour = shaded > 255u || ((shaded ^ colour) & 0xF0u) != 0u ? 15u : shaded;
	}
	outNote = (uint(uNumber) << 8) | colour;
	outDepth = vDepth;
	gl_FragDepth = clamp(vDepth / uDepthFar, 0.0, 1.0);
}
)";

const char *const EffectsSource = R"(
uniform usampler2D uRayColor, uRayGlow; // the rays' pictures: the palette colour, the glow
uniform sampler2D uRayDepth;            // ... the depth along the view axis
uniform usampler2D uSeeThrough;         // a colour over another, by level: FirstPersonView's see-through tables end to end, 2048 bytes a row
uniform usampler2D uBodyNote;           // the voxel bodies' picture (see BodyFragmentSource): the body on each pixel (1 + its primitive's number) << 8 | its colour; 0 none
uniform sampler2D uBodyDepth;           // ... and how far ahead it is there
uniform int uBodyOutlines;              // 1: some body has a hitbox's outline round it (see outlineOwner)
uniform samplerBuffer uPrims;           // the primitives, EffectTexels texels each
uniform usamplerBuffer uBytes;          // the sprites' pixels and opacity maps
uniform usamplerBuffer uBins;           // a number per bin of the screen (and one more): where its list starts; then the lists, a primitive's number each (| EffectWholeBin: its box covers all of the bin)
uniform vec3 uForward, uRight, uUp, uLevelRight, uLevelUp; // the camera, in true proportions (see FirstPersonView::updateBasis)
uniform vec2 uLevel;                    // straight ahead along the ground
uniform float uEyeZ, uFocal;            // the eye's height in voxels; the focal length in pixels
uniform vec2 uAxis;                     // where the view axis meets the picture, in pixels: its middle, but an eye's picture in VR is off centre
uniform ivec2 uViewSize, uBinGrid;      // the view in pixels; the bins across and down
uniform int uPixelSize;                 // pixels a ray coloured each way
// A frame with the outlines round the units' pictures (settings "Hitboxes" with "Realistic hitboxes") is drawn in two goes:
// the primitives up to the outlines, then, from that go's pictures (an outline looks at the pixels beside it), the outlines
// and the rest.
uniform usampler2D uNotes;              // the first go's notes (the second go starts from them)
uniform int uContinue;                  // 1: the second go
uniform int uFirstPrim, uEndPrim;       // this go's primitives: from the first up to (not including) the other
uniform int uOutlineBase, uOutlineCount; // the outlined pictures' records (EffectOutlineTexels texels each, from this texel of uPrims), and how many: 0 none
uniform float uOutlineOpacity, uOutlineSlack; // how much of the outlines shows; how much farther than the scene a tested picture may be
uniform int uOutlineGlows;
uniform int uSmokeNight;            // the night vision's colour group + 1 (0: off): smoke is mixed in its colours
uniform int uOwnOverNight;              // futuristic night vision's colour group + 1 (0: any other time)
layout(location = 0) out uint outColor;
layout(location = 1) out float outDepth;
layout(location = 2) out uint outGlow;  // the glow (1, 3), 16 where something solid was drawn over the ray's pixel, 32 where the pixel keeps its own colours under night vision, 64 where see-through smoke lies over it, 128 a mark's pixel (night vision leaves it)
layout(location = 3) out uvec4 outNotes; // the unit veil left, own colours | smoke veil << 1, and for the pointer: 1 + the last solid sprite's number, reserved

const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
uniform ivec2 uDitherShift; // where the pattern starts (3DIso: carried along with the picture, see FirstPersonView::setIsoCamera)
float dither(int x, int y) { return Bayer[((y + uDitherShift.y) & 3) * 4 + ((x + uDitherShift.x) & 3)] / 16.0; }
uint shadeColor(uint color, int shade)
{
	if (shade <= 0) return color;
	uint shaded = color + uint(shade);
	return shaded > 255u || ((shaded ^ color) & 0xF0u) != 0u ? 15u : shaded;
}
uint darkened(uint color, int shades) { return color == 0u ? color : (color & 0xF0u) | uint(min(15, int(color & 15u) + shades)); }
// (a blood's colour over a pixel: as dark as it or the pixel, no darker than its run's darkest shade, paint >> 8 & 15 when
// paint & 0x1000, as FirstPersonView::bloodPainted; then so many shades darker within it, as bloodShaded)
uint painted(uint color, uint paint)
{
	if (color == 0u) return color;
	uint shade = max(paint & 15u, color & 15u);
	if ((paint & 0x1000u) != 0u) shade = min(shade, (paint >> 8) & 15u);
	return (paint & 0xF0u) | shade;
}
uint stained(uint color, uint paint, int shades)
{
	uint over = painted(color, paint);
	if (over == 0u || shades <= 0) return over;
	uint darkest = (paint & 0x1000u) != 0u ? (paint >> 8) & 15u : 15u;
	return (over & 0xF0u) | min(darkest, (over & 15u) + uint(shades));
}
uint seeThrough(int level, uint over, uint under)
{
	if (level >= SeeThroughLevels) return over;
	if (level <= 0) return under;
	int at = ((level - 1) << 16) | (int(over) << 8) | int(under); // (the tables end to end, 2048 bytes a row)
	return texelFetch(uSeeThrough, ivec2(at & 2047, at >> 11), 0).r;
}
vec4 prim(int base, int texel) { return texelFetch(uPrims, base + texel); }

// FirstPersonView::testedPictureBands for one pixel: the outlined picture the line from the eye through it hits (the
// nearest, if several; its record's number + 1, 0 none) where it shows (no farther than the scene there, with the
// slack), and how far ahead. See FirstPerson::cardRay.
int outlineOwner(ivec2 at, out float ownerDepth, out uint ownerColor)
{
	ownerDepth = 0.0;
	ownerColor = 0u;
	int owner = 0;
	if (at.x < 0 || at.y < 0 || at.x >= uViewSize.x || at.y >= uViewSize.y) return 0;
	float sceneDepth = texelFetch(uRayDepth, at, 0).r;
	float across = (float(at.x) + 0.5 - uAxis.x) / uFocal, rise = (uAxis.y - (float(at.y) + 0.5)) / uFocal;
	vec3 trueRay = uForward + across * uRight + rise * uUp, ray = vec3(trueRay.xy, trueRay.z / ZScale); // (in voxels; one unit ahead, so how far along is the view depth)
	for (int record = 0; record < uOutlineCount; ++record)
	{
		int base = uOutlineBase + record * EffectOutlineTexels;
		vec4 box = texelFetch(uPrims, base);
		if (float(at.x) < box.x || float(at.y) < box.y || float(at.x) > box.z || float(at.y) > box.w) continue;
		vec4 t1 = texelFetch(uPrims, base + 1), t2 = texelFetch(uPrims, base + 2), t3 = texelFetch(uPrims, base + 3), t4 = texelFetch(uPrims, base + 4),
			t5 = texelFetch(uPrims, base + 5), t6 = texelFetch(uPrims, base + 6);
		float facing = dot(ray, t4.xyz);
		if (abs(facing) < 1e-9) continue;
		float along = dot(t1.xyz, t4.xyz) / facing;
		if (along <= 0.0) continue;
		vec3 fromAnchor = ray * along - t1.xyz;
		float column = floor(t5.x * (t3.w + dot(fromAnchor, t2.xyz) * t1.w)), row = floor(t5.x * (t4.w - dot(fromAnchor, t3.xyz) * t2.w));
		if (column < 0.0 || row < 0.0 || column >= t5.w || row >= t6.x || (row >= t4.w * t5.x && t5.y == 0.0)) continue;
		if (texelFetch(uBytes, int(t5.z) + int(row) * int(t5.w) + int(column)).r == 0u) continue;
		if (along < 1.0 || along > sceneDepth + uOutlineSlack) continue;
		if (owner != 0 && ownerDepth <= along) continue;
		owner = int(t6.y);
		ownerDepth = along;
		ownerColor = uint(t6.z);
	}
	// (A voxel body's hitbox is the body as drawn: its pixels where it shows, see FirstPersonView::drawVoxelUnit.)
	if (uBodyOutlines != 0)
	{
		uint note = texelFetch(uBodyNote, at, 0).r;
		if (note != 0u)
		{
			vec4 head = prim((int(note >> 8) - 1) * EffectTexels, 0);
			float bodyDepth = texelFetch(uBodyDepth, at, 0).r;
			if (head.z > 0.0 && bodyDepth <= sceneDepth + 0.01 && (owner == 0 || bodyDepth < ownerDepth))
			{
				owner = int(head.z);
				ownerDepth = bodyDepth;
				ownerColor = uint(head.w);
			}
		}
	}
	return owner;
}

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy), from = pixel / uPixelSize;
	uint color = texelFetch(uRayColor, from, 0).r, glow = texelFetch(uRayGlow, from, 0).r;
	bool wet = (glow & 4u) != 0u;
	float depth = texelFetch(uRayDepth, from, 0).r;
	int veil = 255, smokeVeil = 0;
	uint own = 0u, mark = 0u, lastSolid = 0u; // (mark: a hitbox's outline or line shows there, night vision leaves its colour)
	// Whether something solid was drawn over the ray's own pixel (a unit, a body, an item, a line, a dot): the ray's full
	// colour and the light in its air are then not this pixel's, whatever its palette colour and whatever smoke lies over
	// it (see PresentSource). A player, GitHub issues #242 and #243.
	uint covered = 0u;
	if (uContinue != 0)
	{
		covered = (glow >> 4) & 1u;
		uvec4 notes = texelFetch(uNotes, pixel, 0);
		veil = int(notes.r & 255u);
		mark = (notes.r >> 8) & 1u;
		own = notes.g & 1u;
		smokeVeil = int(notes.g >> 1);
		lastSolid = notes.b;
		glow &= 3u;
	}
	if (uOutlineCount > 0 || (uBodyOutlines != 0 && uContinue != 0))
	{
		// FirstPersonView::outlineBands: a pixel that isn't an outlined picture's, borders one and shows something behind it
		// takes that picture's outline colour (the nearest such picture's).
		float hereDepth, nearest = depth, besideDepth;
		uint hereColor, besideColor, outlineColor = 0u;
		int here = outlineOwner(pixel, hereDepth, hereColor);
		bool outlined = false;
		for (int offsetY = -1; offsetY <= 1; ++offsetY)
		{
			for (int offsetX = -1; offsetX <= 1; ++offsetX)
			{
				int beside = outlineOwner(pixel + ivec2(offsetX, offsetY), besideDepth, besideColor);
				if (beside != 0 && beside != here && besideDepth < nearest)
				{
					outlined = true;
					outlineColor = besideColor;
					nearest = besideDepth;
				}
			}
		}
		if (outlined && !(uOutlineOpacity < 1.0 && dither(pixel.x, pixel.y) >= uOutlineOpacity))
		{
			color = outlineColor;
			glow = uint(uOutlineGlows);
			mark = 1u;
			covered = 1u;
		}
	}
	// The pixel's ray, reaching one unit ahead (so how far along it is the view depth too).
	float across = (float(pixel.x) + 0.5 - uAxis.x) / uFocal, rise = (uAxis.y - (float(pixel.y) + 0.5)) / uFocal;
	vec3 ray = uForward + across * uRight + rise * uUp;
	int bin = (pixel.y / EffectBin) * uBinGrid.x + pixel.x / EffectBin;
	int listEnd = int(texelFetch(uBins, bin + 1).r);
	for (int entry = int(texelFetch(uBins, bin).r); entry < listEnd; ++entry)
	{
		uint listed = texelFetch(uBins, entry).r;
		int number = int(listed & (EffectWholeBin - 1u)), base = number * EffectTexels;
		if (number < uFirstPrim || number >= uEndPrim) continue;
		// (A primitive whose box covers all of the bin is in it at each of its pixels: its box isn't looked at.)
		if ((listed & EffectWholeBin) == 0u)
		{
			vec4 box = prim(base, 1);
			if (float(pixel.x) < box.x || float(pixel.y) < box.y || float(pixel.x) >= box.z || float(pixel.y) >= box.w) continue;
		}
		vec4 head = prim(base, 0);
		int kind = int(head.x), flags = int(head.y);
		if (kind == EffectSprite)
		{
			// FirstPersonView::drawSprite: where the ray meets the sprite (its lying rows on the floor in
			// front of the anchor, the rest on the card), which of its pixels that is, and the pixel put.
			// (Passed over before anything is worked out: smoke where the pixel has its fill of it already, which adds nothing;
			// and a sprite whose nearest point is no nearer than what the pixel shows, as every pixel of it would fail the
			// depth test below. Texel 9: the nearest point's depth, -1e9 where it isn't known; the smoke's cap.)
			vec4 t9 = prim(base, 9);
			if (t9.z > 0.0 && float(smokeVeil) >= t9.z) continue;
			if (max(1.0, t9.y - head.w) >= depth) continue;
			vec4 t2 = prim(base, 2), t3 = prim(base, 3), t4 = prim(base, 4), t5 = prim(base, 5), t6 = prim(base, 6), t7 = prim(base, 7), t8 = prim(base, 8);
			vec3 anchor = t2.xyz, cardUp = t3.xyz, cardFacing = t4.xyz;
			float anchorAcross = t2.w, anchorFacing = t3.w, anchorAlong = t4.w, columnSize = t5.x, rowSize = t5.y, lyingRowSize = t5.z, floorHeight = t5.w,
				floorSlope = t6.x, anchorRise = t6.y, anchorX = t6.z, anchorY = t6.w;
			int spriteWidth = int(t7.x), spriteHeight = int(t7.y), pixelsAt = int(t7.z), opacityAt = int(t7.w);
			bool lying = (flags & 1) != 0, belowAnchor = dot(ray, uLevelUp) < anchorRise;
			if (lying && belowAnchor && floorHeight >= 0.0) continue;
			float distance = -1.0, spriteRow = 0.0;
			float rayAlong = ray.x * uLevel.x + ray.y * uLevel.y, descent = ray.z + floorSlope * rayAlong;
			if (lying && belowAnchor && descent < 0.0 && floorHeight < 0.0)
			{
				distance = (floorHeight + floorSlope * anchorAlong) / descent;
				spriteRow = anchorY + (anchorAlong - rayAlong * distance) / lyingRowSize;
			}
			if (spriteRow < anchorY || distance < 0.0)
			{
				float facing = dot(ray, cardFacing);
				if (facing <= 1e-9) continue;
				distance = anchorFacing / facing;
				spriteRow = anchorY - dot(ray * distance - anchor, cardUp) / rowSize;
				if (ray.z * distance / ZScale < t8.x || ray.z * distance / ZScale >= t9.x) continue; // (nothing of the card below the floor it stands on, nor above the floor over its head)
			}
			if (!(distance >= 1.0 && spriteRow >= 0.0 && spriteRow < float(spriteHeight))) continue;
			float spriteDepth = max(1.0, distance - head.w);
			if (spriteDepth >= depth) continue; // (behind what the pixel shows: its bytes aren't looked at)
			int spriteX = int(floor(anchorX + (dot(ray, uLevelRight) * distance - anchorAcross) / columnSize));
			if (spriteX < 0 || spriteX >= spriteWidth) continue;
			int spriteAt = int(floor(spriteRow)) * spriteWidth + spriteX;
			uint spriteColor = texelFetch(uBytes, pixelsAt + spriteAt).r;
			if (spriteColor == 0u) continue;
			uint ownColours = (flags & 4) != 0 ? 1u : 0u;
			int shade = int(head.z);
			int pixelOpacity = (flags & 16) == 0 ? SeeThroughLevels
				: opacityAt >= 0 ? int(float(texelFetch(uBytes, opacityAt + spriteAt).r) * t8.z + 0.5) : int(float(SeeThroughLevels) * t8.z + 0.5);
			int smokeCap = (flags & 16) == 0 ? 0 : int(t8.w);
			if (pixelOpacity < SeeThroughLevels || smokeCap > 0)
			{
				// See-through (the smoke): mixed over what's there, within what a unit under it and the
				// smoke's cap leave; the depth stays. (Smoke with a cap also where it is opaque.)
				pixelOpacity = min(pixelOpacity, veil);
				if (smokeCap > 0) pixelOpacity = min(pixelOpacity, smokeCap - smokeVeil);
				if (pixelOpacity <= 0) continue;
				if (veil != 255) veil -= pixelOpacity;
				// (Of what the smoke before it left showing: layers add up to what they veil together.)
				int mixLevel = pixelOpacity;
				if (smokeCap > 0)
				{
					int showing = SeeThroughLevels - smokeVeil;
					mixLevel = (pixelOpacity * SeeThroughLevels + showing / 2) / showing;
					smokeVeil += pixelOpacity;
				}
				// A faint picture that keeps its colours under futuristic night vision (a body or a pile
				// pointed past, setting "See-through corpses"): over the world in the night vision's colours.
				bool ownOverNight = ownColours != 0u && uOwnOverNight != 0;
				if (ownOverNight && own == 0u && color != 0u) color = uint((uOwnOverNight - 1) * 16) | (color & 15u);
				uint over = shadeColor(spriteColor, shade);
				if (uSmokeNight != 0 && smokeCap > 0 && own == 0u)
				{
					// (smoke through the goggles, see SmokeNightBrightest: its shade, no brighter than that, mixed with
					// the shade of what is behind it, by the numbers, in the goggles' colours; 3DIso's black, colour 0, as the darkest)
					int smoke = clamp(int(over & 15u), SmokeNightBrightest, SmokeNightDarkest), behind = color == 0u ? 15 : int(color & 15u);
					color = uint((uSmokeNight - 1) * 16) | uint((behind * (SeeThroughLevels - mixLevel) + smoke * mixLevel + SeeThroughLevels / 2) / SeeThroughLevels);
				}
				else
				{
					color = seeThrough(mixLevel, over, color);
				}
				if (pixelOpacity > SeeThroughLevels / 2)
				{
					glow = 0u;
					own = ownColours;
				}
				else if (ownOverNight) own = 1u;
				continue;
			}
			if (t8.y < 1.0 && dither(pixel.x, pixel.y) >= t8.y) continue; // (right in front of the camera it fades out)
			color = shadeColor(spriteColor, shade);
			depth = spriteDepth;
			glow = 0u;
			veil = (flags & 2) != 0 ? UnitVeilMax : 255;
			own = ownColours;
			mark = 0u;
			covered = 1u;
			lastSolid = uint(number + 1);
		}
		else if (kind == EffectBody)
		{
			// FirstPersonView::drawVoxelUnit: the body's pixels, drawn ahead by the card (see BodyVertexSource), laid in
			// here where nothing drawn before it is nearer.
			uint note = texelFetch(uBodyNote, pixel, 0).r;
			if (note >> 8 != uint(number + 1)) continue;
			float bodyDepth = texelFetch(uBodyDepth, pixel, 0).r;
			if (bodyDepth >= depth) continue;
			color = note & 255u;
			depth = bodyDepth;
			glow = 0u;
			veil = (flags & 2) != 0 ? UnitVeilMax : 255;
			own = 1u;
			mark = 0u;
			covered = 1u;
			lastSolid = uint(number + 1);
		}
		else if (kind == EffectGroundShade)
		{
			if (wet && (flags & 4) != 0) continue; // Scorches and blood, never shadows.
			// FirstPersonView::drawGroundShade: the ray down onto the ground plane; within the disc (or
			// the patch stretched away from a light) and on the floor right there, darkened, dithered.
			vec4 t2 = prim(base, 2), t3 = prim(base, 3);
			vec3 voxelRay = vec3(ray.xy, ray.z / ZScale);
			float voxelLength = length(voxelRay);
			if (voxelRay.z / voxelLength > -1e-4) continue;
			float along = t2.z / ray.z; // (how far along the ray, which reaches one unit ahead: the view depth there too)
			if (along <= 0.0) continue;
			// (where the pixel's ray ends: on the ground plane, or nearer, on what stands on it there, a wall's foot: see
			// FirstPersonView::drawGroundShade)
			float shown = depth < along - GroundShadeInFront ? depth : along;
			vec2 offset = ray.xy * shown - t2.xy;
			float closeness;
			if ((flags & 1) != 0)
			{
				float alongPatch = dot(offset, t3.xy), aside = abs(offset.x * t3.y - offset.y * t3.x);
				if (alongPatch < 0.0 || alongPatch > t3.z) continue;
				float share = alongPatch / t3.z, halfWidth = t2.w * (1.0 + (t3.w - 1.0) * share); // (t3.w: how many times its start's width at its end)
				if (aside > halfWidth) continue;
				closeness = (1.0 - aside / halfWidth) * (1.0 - share);
			}
			else
			{
				float fromCentre = length(offset);
				if (fromCentre > t2.w) continue;
				closeness = 1.0 - fromCentre / t2.w;
			}
			// (only on the floor right there: within GroundShadeHeight of the ground's height; t2.z is the ground's height from the eye, scaled)
			if (abs(depth - along) > max(GroundShadeDepth, GroundShadeHeight * along / max(1.0, -t2.z / ZScale))) continue;
			if (closeness * head.w > dither(pixel.x, pixel.y)) color = (flags & 2) != 0 ? painted(color, uint(head.z)) : darkened(color, int(head.z));
		}
		else if (kind == EffectDecal)
		{
			if (wet) continue;
			// FirstPersonView::drawDecals: the pixels whose point in the scene lies within the mark's radius.
			vec4 t2 = prim(base, 2), t3 = prim(base, 3);
			float sceneRight = (float(pixel.x) + 0.5 - uAxis.x) * depth / uFocal, sceneUp = (uAxis.y - (float(pixel.y) + 0.5)) * depth / uFocal;
			float fromMark = length(vec3(depth - t2.z, sceneRight - t3.x, sceneUp - t3.y));
			// (flag 2: a bloodstain, setting "Gore": the blood's colour, head.z, at the shade of the surface where
			// that is darker, its middle a shade darker still, as FirstPersonView::drawDecals has it)
			bool stain = (flags & 2) != 0;
			if (pixel == ivec2(int(t2.x), int(t2.y)))
			{
				if (fromMark <= t2.w + 2.0 * t3.z + 1.0) color = stain ? stained(color, uint(head.z), int(head.w)) : darkened(color, int(head.z));
				continue;
			}
			if (t2.w < t3.z * 0.5 || fromMark > t3.w) continue;
			if ((flags & 1) != 0 && fromMark > t3.w * 0.6 && dither(pixel.x, pixel.y) > 0.5) continue; // (a ragged edge)
			if (stain) color = stained(color, uint(head.z), fromMark <= t3.w * 0.5 ? int(head.w) : 0);
			else color = darkened(color, fromMark <= t3.w * 0.5 ? int(head.z) : int(head.w));
		}
		else if (kind == EffectLine)
		{
			// FirstPersonView::drawLine3D: its steps from one end to the other that cover this pixel
			// (a square of its thickness round each), any of them in front of the scene.
			vec4 t2 = prim(base, 2), t3 = prim(base, 3), t4 = prim(base, 4);
			int steps = int(t3.z), thickness = int(head.w);
			vec2 delta = t2.zw - t2.xy;
			bool alongX = abs(delta.x) >= abs(delta.y);
			float span = alongX ? delta.x : delta.y, here = alongX ? float(pixel.x) - t2.x : float(pixel.y) - t2.y;
			int middle = abs(span) < 1.0 ? 0 : int(here * float(steps) / span);
			int firstStep = abs(span) < 1.0 ? 0 : max(0, middle - thickness - 2), lastStep = abs(span) < 1.0 ? steps : min(steps, middle + thickness + 2);
			bool drawn = false;
			for (int step = firstStep; step <= lastStep && !drawn; ++step)
			{
				float progress = float(step) / float(steps);
				int x = int(t2.x + delta.x * progress), y = int(t2.y + delta.y * progress);
				float lineDepth = 1.0 / (t3.x + (t3.y - t3.x) * progress);
				int pointThickness = t4.x > 0.0 ? clamp(int(floor(t4.x * uFocal / lineDepth + 0.5)), 1, thickness) : thickness;
				int left = x - pointThickness / 2, top = y - pointThickness / 2;
				if (pixel.x < left || pixel.y < top || pixel.x >= left + pointThickness || pixel.y >= top + pointThickness) continue;
				drawn = (flags & 2) != 0 || lineDepth < depth + ((flags & 8) != 0 ? 0.0 : 1.0);
			}
			if (!drawn || (t3.w < 1.0 && dither(pixel.x, pixel.y) >= t3.w)) continue;
			color = uint(head.z);
			covered = 1u;
			if ((flags & 4) == 0) glow = (flags & 1) != 0 ? 1u : 0u;
			if ((flags & 16) != 0) mark = 1u;
		}
		else if (kind == EffectDot)
		{
			// A square of pixels in front of the scene (an edge dot, a particle, the aimed path's dots).
			vec4 t2 = prim(base, 2);
			vec4 box = prim(base, 1);
			if ((flags & 4) != 0 && (pixel.x == int(box.x) || pixel.x == int(box.z) - 1) && (pixel.y == int(box.y) || pixel.y == int(box.w) - 1)) continue; // (its corners rounded off)
			if ((flags & 8) != 0 ? head.w > depth + t2.x : head.w >= depth + t2.x) continue;
			float threshold = dither(pixel.x, pixel.y);
			if (t2.w > threshold) continue; // (faded into the haze)
			color = t2.z < 0.0 || threshold < t2.z ? uint(head.z) : uint(t2.y);
			covered = 1u;
			if ((flags & 1) != 0) glow = 1u;
			else if ((flags & 2) != 0) glow = 0u;
		}
		else if (kind == EffectDisc)
		{
			// A round dot in front of the scene, in rings (a shot's head, a flare), or only its rim (a bubble).
			vec4 t2 = prim(base, 2), t3 = prim(base, 3);
			if ((flags & 8) != 0)
			{
				// A tongue of flame (FirstPersonView::drawParticles, a burning voxel body's): half again as tall as wide,
				// its edge ragged by the dither, its middle the hotter colour, which alone may glow.
				float along = length((vec2(pixel) + vec2(0.5) - t2.xy) / vec2(t2.z, t2.z * 1.5));
				if (along > 1.0 || head.w >= depth + t2.w || (along > 0.6 && dither(pixel.x, pixel.y) < (along - 0.6) * 2.5)) continue;
				color = along < 0.4 ? uint(t3.x) : uint(head.z);
				covered = 1u;
				if (along < 0.4 && (flags & 1) != 0) glow = 1u;
				continue;
			}
			vec2 at = vec2(pixel) + ((flags & 2) != 0 ? vec2(0.5) : vec2(0.0));
			float fromCentre = length(at - t2.xy);
			if (fromCentre > t2.z || head.w >= depth + t2.w) continue;
			if ((flags & 4) != 0)
			{
				if (fromCentre > t2.z - 1.0) { color = uint(head.z); covered = 1u; }
				continue;
			}
			color = fromCentre < t2.z * t3.z ? uint(t3.x) : fromCentre < t2.z * t3.w ? uint(t3.y) : uint(head.z);
			covered = 1u;
			if ((flags & 1) != 0) glow = 1u;
		}
		else if (kind == EffectQuad)
		{
			// FirstPersonView::fillQuadAtDepth: the pixels whose centres lie inside its four corners, at one depth.
			vec4 t2 = prim(base, 2), t3 = prim(base, 3);
			vec2 corners[4] = vec2[4](t2.xy, t2.zw, t3.xy, t3.zw);
			float rowCentre = float(pixel.y) + 0.5, leftX = 1e9, rightX = -1e9;
			for (int corner = 0; corner < 4; ++corner)
			{
				vec2 edgeStart = corners[corner], edgeEnd = corners[(corner + 1) & 3];
				if ((edgeStart.y <= rowCentre && edgeEnd.y > rowCentre) || (edgeEnd.y <= rowCentre && edgeStart.y > rowCentre))
				{
					float crossX = edgeStart.x + (rowCentre - edgeStart.y) / (edgeEnd.y - edgeStart.y) * (edgeEnd.x - edgeStart.x);
					leftX = min(leftX, crossX);
					rightX = max(rightX, crossX);
				}
			}
			if (float(pixel.x) < ceil(leftX - 0.5) || float(pixel.x) > floor(rightX - 0.5) || head.w >= depth) continue;
			color = uint(head.z);
			depth = head.w;
			covered = 1u;
		}
	}
	outColor = color;
	outDepth = depth;
	outGlow = (glow & 3u) | (wet ? 4u : 0u) | (covered << 4) | (own << 5) | (smokeVeil > 0 ? 64u : 0u) | (mark << 7);
	outNotes = uvec4(uint(veil) | (mark << 8), own | uint(smokeVeil) << 1, lastSolid, 0u);
}
)";


/**
 * The bloom on the card (FirstPersonView::drawLightHalos), after the units and effects, in three
 * steps: the shining pixels gathered into a grid a quarter as fine (how much shines in each
 * cell, and how far away it is) and their colours into one an eighth as fine; both blurred, across
 * then down, twice; and the picture brightened where the blurred glow lands, as the CPU's
 * brightenGlowBands does it.
 */
const char *const GlowGatherSource = R"(
uniform usampler2D uColor, uGlow; // the finished picture's palette colours, its glow
uniform sampler2D uDepth, uPalette; // its depth; the palette, a texel a colour
uniform ivec2 uViewSize;
uniform int uCell, uHue;          // the cell's size in pixels; 1: the colours' grid
uniform float uMaxDistance;
layout(location = 0) out vec4 outSum;

void main()
{
	ivec2 cell = ivec2(gl_FragCoord.xy);
	vec4 sum = vec4(0.0);
	for (int y = 0; y < uCell; ++y)
	{
		for (int x = 0; x < uCell; ++x)
		{
			ivec2 at = cell * uCell + ivec2(x, y);
			if (at.x >= uViewSize.x || at.y >= uViewSize.y) continue;
			uint shines = texelFetch(uGlow, at, 0).r & 3u;
			if (shines == 0u) continue;
			float weight = float(shines) * (1.0 / 16.0);
			if (uHue != 0) sum += vec4(weight * texelFetch(uPalette, ivec2(int(texelFetch(uColor, at, 0).r), 0), 0).rgb * 255.0, weight);
			else sum.xy += vec2(weight, weight * min(texelFetch(uDepth, at, 0).r, uMaxDistance)); // (something shining in the sky counts as far away)
		}
	}
	outSum = sum;
}
)";

const char *const GlowBlurSource = R"(
uniform sampler2D uSource;
uniform ivec2 uStep;   // across or down
uniform int uRadius;
uniform float uScale;  // what the sum is multiplied by
layout(location = 0) out vec4 outSum;

void main()
{
	ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(uSource, 0) - 1;
	vec4 sum = vec4(0.0);
	for (int offset = -uRadius; offset <= uRadius; ++offset) sum += texelFetch(uSource, clamp(at + uStep * offset, ivec2(0), last), 0);
	outSum = sum * uScale;
}
)";

const char *const GlowBrightenSource = R"(
uniform usampler2D uColor, uGlow, uNearest; // the finished picture; the palette colour nearest each 15-bit colour, 256 a row
uniform sampler2D uDepth, uGrid, uHueGrid, uPalette;
uniform float uGain;
uniform int uNightVision;
layout(location = 0) out uint outColor;
layout(location = 1) out uint outGlow;

const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
uniform ivec2 uDitherShift; // where the pattern starts (3DIso: carried along with the picture, see FirstPersonView::setIsoCamera)
float dither(int x, int y) { return Bayer[((y + uDitherShift.y) & 3) * 4 + ((x + uDitherShift.x) & 3)] / 16.0; }
float luminanceOf(vec3 rgb) { return rgb.r * 0.3 + rgb.g * 0.59 + rgb.b * 0.11; }

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	uint color = texelFetch(uColor, pixel, 0).r, glowBits = texelFetch(uGlow, pixel, 0).r;
	outColor = color;
	outGlow = glowBits;
	if ((glowBits & 3u) != 0u || color == 0u) return; // (the shining pixels themselves and the empty ones stay)
	// Bit 64 marks smoke already mixed in night-vision shades (see brightenGlowBands).
	if (uNightVision != 0 && (glowBits & 64u) != 0u) return;
	// The glow here, blended between the four nearest cells, and how far away its light is.
	ivec2 gridSize = textureSize(uGrid, 0);
	vec2 grid = clamp((vec2(pixel) + 0.5) / 4.0 - 0.5, vec2(0.0), vec2(gridSize) - 1.001);
	ivec2 cell = ivec2(grid), next = min(gridSize - 1, cell + 1);
	vec2 blend = grid - vec2(cell);
	vec2 above = texelFetch(uGrid, cell, 0).xy * (1.0 - blend.x) + texelFetch(uGrid, ivec2(next.x, cell.y), 0).xy * blend.x;
	vec2 below = texelFetch(uGrid, ivec2(cell.x, next.y), 0).xy * (1.0 - blend.x) + texelFetch(uGrid, next, 0).xy * blend.x;
	vec2 here = above * (1.0 - blend.y) + below * blend.y;
	float glow = here.x;
	if (glow > 0.0 && texelFetch(uDepth, pixel, 0).r < here.y / glow - 16.0) return; // (well in front of the light: it doesn't shine through)
	float strength = glow * uGain;
	if (strength <= dither(pixel.x, pixel.y)) return;
	float second = dither(pixel.x + 1, pixel.y + 2);
	int steps = strength > 2.0 + second ? 3 : strength > 1.0 + second ? 2 : 1;
	// A pixel too dark to show its group's hue takes the light's own colour, the palette's nearest.
	vec4 hue = texelFetch(uHueGrid, pixel / 8, 0);
	float hueLuminance = hue.a > 0.0 ? luminanceOf(hue.rgb) / hue.a : 0.0;
	vec3 dark = texelFetch(uPalette, ivec2(int(color), 0), 0).rgb * 255.0;
	if (luminanceOf(dark) < DarkGlowLuma && hueLuminance >= 1.0)
	{
		float share = float(steps) * DarkGlowStepLuma / hueLuminance / hue.a;
		ivec3 five = ivec3(floor(min(vec3(255.0), dark + hue.rgb * share) * 31.0 / 255.0 + 0.5));
		int nearest = (five.r << 10) | (five.g << 5) | five.b;
		outColor = texelFetch(uNearest, ivec2(nearest & 255, nearest >> 8), 0).r;
	}
	else
	{
		int brightest = (color & 0xF0u) == 0u ? 1 : 0;
		outColor = (color & 0xF0u) | uint(max(brightest, int(color & 15u) - steps));
	}
}
)";


/**
 * The screen wash on the card (FirstPersonView::washBands), after the bloom: night vision's one
 * colour group (a unit's, a body's or an item's pixel keeping its own with the futuristic kind),
 * the colour wash, a camera feed's static, the hurt soldier's red edges and the purple ones of a
 * unit under our mind control; each as there, in that order.
 */
const char *const WashSource = R"(
uniform usampler2D uColor, uGlow, uTints; // the picture, its glow (bit 32: the pixel keeps its own colours); the six tint tables, a row each: red, blue, orange, white, green, purple
uniform ivec2 uViewSize;
uniform int uNightVision, uOwnColours;    // the night vision's colour group + 1 (0: off); 1: futuristic (own colours kept)
uniform float uTintAmount, uTintRedShare; // the colour wash: its share of the pixels, and of those the share washed red instead
uniform int uTintRow;                     // ... its table's row
uniform float uStaticAmount;
uniform uint uStaticSeed;
uniform ivec4 uGreys;                     // the static's four greys
uniform float uVignette, uControlHaze;
layout(location = 0) out uint outColor;

const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
uniform ivec2 uDitherShift; // where the pattern starts (3DIso: carried along with the picture, see FirstPersonView::setIsoCamera)
float dither(int x, int y) { return Bayer[((y + uDitherShift.y) & 3) * 4 + ((x + uDitherShift.x) & 3)] / 16.0; }
uint tinted(int row, uint color) { return texelFetch(uTints, ivec2(int(color), row), 0).r; }

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	uint color = texelFetch(uColor, pixel, 0).r;
	if (uNightVision != 0 && color != 0u && !((texelFetch(uGlow, pixel, 0).r & 128u) != 0u || (uOwnColours != 0 && (texelFetch(uGlow, pixel, 0).r & 32u) != 0u))) color = uint((uNightVision - 1) * 16) | (color & 15u);
	if (uTintAmount > 0.0 && dither(pixel.x, pixel.y) < uTintAmount)
	{
		color = tinted(uTintRedShare > 0.0 && dither(pixel.y + 1, pixel.x + 2) < uTintRedShare ? 0 : uTintRow, color);
	}
	if (uStaticAmount > 0.0)
	{
		// The row's random numbers, a step a pixel from the row's own start: the pixel's, by squaring (the CPU steps along the row).
		uint seed = uStaticSeed ^ (uint(pixel.y) * 2654435761u), mul = 1u, add = 0u, stepMul = 1664525u, stepAdd = 1013904223u;
		for (uint steps = uint(pixel.x) + 1u; steps != 0u; steps >>= 1)
		{
			if ((steps & 1u) != 0u)
			{
				mul *= stepMul;
				add = add * stepMul + stepAdd;
			}
			stepAdd = (stepMul + 1u) * stepAdd;
			stepMul *= stepMul;
		}
		seed = seed * mul + add;
		if (float((seed >> 8) & 255u) < uStaticAmount * 256.0) color = uint(uGreys[int(seed >> 30)]);
	}
	if (uVignette > 0.0 || uControlHaze > 0.0)
	{
		vec2 centre = vec2(uViewSize) * 0.5;
		float share = length(vec2(pixel) - centre) / length(centre);
		if (uVignette > 0.0 && smoothstep(0.55, 1.0, share) * uVignette > dither(pixel.x + 3, pixel.y + 1)) color = tinted(0, color);
		else if (uControlHaze > 0.0 && smoothstep(ControlHazeFrom, 1.0, share) * uControlHaze > dither(pixel.x + 1, pixel.y + 2)) color = tinted(5, color);
	}
	outColor = color;
}
)";


/**
 * The frame as it is shown, put together on the card (FirstPersonGpu::present): the finished
 * picture with what the CPU drew last laid over it (the overlay: 0 where it drew nothing), each
 * pixel through the palette; or, in full colour, the rays' own full colour where the pixel still
 * has its ray's palette colour, and over a ray's pixel under see-through smoke the light the card
 * found in the air there (as FirstPersonMode::blit puts the full-colour picture together).
 */
const char *const PresentSource = R"(
uniform usampler2D uColor, uGlow, uOverlay, uRayColor; // the finished picture, its glow (bit 16: something solid drawn over the ray's pixel; 64: smoke over it), the overlay, the rays' own palette colours
uniform sampler2D uRayTrue, uPalette;                  // the rays' full colours; the palette, a texel a colour
uniform int uBackground;                              // 3DIso background, only where the finished world and overlay are empty
uniform int uFull, uShafts;                            // 1: in full colour; 1: with light in the air
uniform usampler2D uFlameTint;                         // each colour in the flames' orange light
uniform float uFlameGlow;                              // a burning soldier's flames light the lower part of the view this strongly (0: none; see FirstPersonView::drawBurning)
uniform ivec2 uViewSize;
uniform int uWarps;                        // setting "Water warble": the patches of stirred water bending the picture (0: none; FirstPersonView::waterWarble)
uniform vec4 uWarpPlace[3], uWarpWave[3];  // ... each one's middle and one over its half width and height; its bend, waves' number and two phases
layout(location = 0) out vec4 outPixel;

const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
uniform ivec2 uDitherShift; // where the pattern starts (3DIso: carried along with the picture, see FirstPersonView::setIsoCamera)
float dither(int x, int y) { return Bayer[((y + uDitherShift.y) & 3) * 4 + ((x + uDitherShift.x) & 3)] / 16.0; }
vec3 paletteColor(uint color) { return texelFetch(uPalette, ivec2(int(color), 0), 0).rgb; }

// The pixel of the world's picture a pixel shows, bent by the patches of stirred water: the CPU's sums (see
// FirstPersonView::warpWater), the patches' bends added up and rounded.
ivec2 warped(ivec2 pixel)
{
	vec2 move = vec2(0.0);
	for (int spot = 0; spot < 3; ++spot) // (not "patch": a word of the newer languages)
	{
		if (spot >= uWarps) break;
		vec2 along = vec2(pixel) - uWarpPlace[spot].xy, share = along * uWarpPlace[spot].zw;
		float bend = 1.0 - (share.x * share.x + share.y * share.y);
		if (bend <= 0.0) continue;
		bend *= bend * uWarpWave[spot].x;
		move += vec2(bend * sin(along.y * uWarpWave[spot].y + uWarpWave[spot].z), 0.5 * bend * sin(along.x * uWarpWave[spot].y * 1.3 + uWarpWave[spot].w));
	}
	return clamp(pixel + ivec2(floor(move + 0.5)), ivec2(0), uViewSize - 1);
}

void main()
{
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	ivec2 bent = uWarps > 0 ? warped(pixel) : pixel; // (the world's picture bent; the overlay, the CPU's marks, stays)
	uint made = texelFetch(uOverlay, pixel, 0).r;
	bool overlaid = made != 0u; // (the overlay's pixel is the overlay's, whatever its colour: never the ray's full colour)
	if (made == 0u)
	{
		made = texelFetch(uColor, bent, 0).r;
		// The flames' light from below, on the picture under them: the bottom 30% of the view, more the lower, dithered in.
		int glowRows = int(float(uViewSize.y) * 0.3), firstRow = uViewSize.y - glowRows;
		if (uFlameGlow > 0.0 && pixel.y >= firstRow && dither(pixel.x, pixel.y) < pow(float(pixel.y - firstRow) / float(glowRows), 1.6) * uFlameGlow)
		{
			made = texelFetch(uFlameTint, ivec2(int(made), 0), 0).r;
		}
	}
	bool background = made == 0u && uBackground != 0;
	if (background) made = uint(uBackground);
	vec3 shown = paletteColor(made);
	if (uFull != 0 && !background)
	{
		// (A pixel that still has its ray's palette colour shows the ray's full one, and smoke over the ray's own pixel the
		// light in its air; not where something solid was drawn over the ray, bit 16 of the glow. A body the colour of the
		// ground behind it took the ground's light, through night vision its green, in patches; and a unit in lit smoke
		// took the light of the wall behind it and stood there as a ghost. A player, GitHub issues #242 and #243.)
		uint ray = texelFetch(uRayColor, bent, 0).r, drawn = texelFetch(uGlow, bent, 0).r;
		vec3 full = texelFetch(uRayTrue, bent, 0).rgb;
		if (overlaid || (drawn & 16u) != 0u) { }
		else if (made == ray) shown = full;
		else if (uShafts != 0 && (drawn & 64u) != 0u) shown = min(vec3(1.0), shown + max(vec3(0.0), full - paletteColor(ray)));
	}
	outPixel = vec4(shown, 1.0);
}
)";

/**
 * An eye's picture finished for a headset and left on the card (VR, see FirstPersonGpu::EyeFrame): the picture the
 * units and effects left, the CPU's last marks over it, then the weapon in hand, its laser and the crosshair, each of
 * their pixels as the CPU would have tested it against the scene's depth (FirstPersonView::fillQuadAtDepth, drawHeldModel,
 * drawLine3D); through the palette, the bottom row first. Beside it the eye's depth as the headset takes it
 * (FirstPerson::vrProjectionDepth: keep the two alike).
 */
const char *const EyeSource = R"(
uniform usampler2D uColor, uMarks, uHeld; // the finished picture, the CPU's marks, the weapon in hand (palette colours; 0: nothing)
uniform usampler2D uRayColor, uGlow;      // in full colour: the rays' own palette colours, and the picture's glow (bit 64: smoke over the pixel)
uniform sampler2D uRayTrue;               // ... the rays' full colours
uniform int uFull, uShafts;               // 1: in full colour (setting "True colour"), as PresentSource shows it; 1: with light in the air
uniform sampler2D uSceneDepth, uHeldTest, uHeldDepth, uPalette; // the scene's depth; what depth each of the weapon's pixels was drawn at, and the depth it wrote; the palette
uniform usampler2D uFlameTint;            // each colour in the flames' orange light (see PresentSource)
uniform float uFlameGlow;
uniform ivec2 uViewSize;
uniform ivec4 uHeldBox;                   // where the weapon's pictures hold anything: left, top, one past the right, one past the bottom
uniform ivec4 uMarksBox;                  // where the marks' picture holds anything, likewise (only that part was sent up: outside it the picture on the card is an earlier frame's, and isn't looked at)
uniform int uDepthWhole;                  // 1: uHeldDepth is the eye's whole finished depth (the weapon is among the marks)
uniform vec3 uDepthPlanes;                // voxels to metres, the near plane and the far one (metres)
layout(location = 0) out vec4 outPixel;
layout(location = 1) out float outDepth;

const float Bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
float dither(int x, int y) { return Bayer[(y & 3) * 4 + (x & 3)] / 16.0; }

void main()
{
	// (The view's pictures have the top row first; the eye's texture the bottom one.)
	ivec2 pixel = ivec2(int(gl_FragCoord.x), uViewSize.y - 1 - int(gl_FragCoord.y));
	float depth = texelFetch(uSceneDepth, pixel, 0).r;
	uint made = pixel.x >= uMarksBox.x && pixel.y >= uMarksBox.y && pixel.x < uMarksBox.z && pixel.y < uMarksBox.w ? texelFetch(uMarks, pixel, 0).r : 0u;
	bool world = made == 0u; // (the pixel is the world's own, not a mark's or the weapon's: it may show in full colour)
	if (made == 0u)
	{
		made = texelFetch(uColor, pixel, 0).r;
		int glowRows = int(float(uViewSize.y) * 0.3), firstRow = uViewSize.y - glowRows;
		if (uFlameGlow > 0.0 && pixel.y >= firstRow && dither(pixel.x, pixel.y) < pow(float(pixel.y - firstRow) / float(glowRows), 1.6) * uFlameGlow)
		{
			made = texelFetch(uFlameTint, ivec2(int(made), 0), 0).r;
		}
	}
	if (uDepthWhole != 0)
	{
		depth = texelFetch(uHeldDepth, pixel, 0).r;
	}
	else if (pixel.x >= uHeldBox.x && pixel.y >= uHeldBox.y && pixel.x < uHeldBox.z && pixel.y < uHeldBox.w)
	{
		uint held = texelFetch(uHeld, pixel, 0).r;
		if (held != 0u)
		{
			// Hidden where the scene is nearer (the laser with a voxel to spare), as the CPU tests it; 0: over everything.
			float drawnAt = texelFetch(uHeldTest, pixel, 0).r;
			float spare = drawnAt < 0.0 ? 1.0 : 0.0;
			if (!(abs(drawnAt) >= depth + spare))
			{
				made = held;
				world = false;
			}
		}
		// (The depth the weapon's faces wrote, where they are nearer than the scene: the nearest wins, as in a depth buffer.)
		depth = min(depth, texelFetch(uHeldDepth, pixel, 0).r);
	}
	vec3 shown = texelFetch(uPalette, ivec2(int(made), 0), 0).rgb;
	if (uFull != 0 && world)
	{
		// In full colour: the ray's own where the pixel still has its ray's palette colour; under see-through smoke the
		// light the card found in the air there, laid on (as PresentSource has both).
		uint ray = texelFetch(uRayColor, pixel, 0).r, drawn = texelFetch(uGlow, pixel, 0).r;
		vec3 full = texelFetch(uRayTrue, pixel, 0).rgb;
		if ((drawn & 16u) != 0u) { } // (something solid over the ray's own pixel: see PresentSource)
		else if (made == ray) shown = full;
		else if (uShafts != 0 && (drawn & 64u) != 0u) shown = min(vec3(1.0), shown + max(vec3(0.0), full - texelFetch(uPalette, ivec2(int(ray), 0), 0).rgb));
	}
	outPixel = vec4(shown, 1.0);
	float metres = depth * uDepthPlanes.x;
	float projected = metres <= uDepthPlanes.y ? 0.0 : (isinf(metres) ? 1.0 : uDepthPlanes.z / (uDepthPlanes.z - uDepthPlanes.y) * (1.0 - uDepthPlanes.y / metres));
	outDepth = min(max(projected, 0.0), 1.0);
}
)";

}

}
