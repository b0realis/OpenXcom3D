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
 * FirstPersonPresent.cpp: a 3D view at the display's own size (setting "3D resolution": Display).
 *
 * The game draws everything onto a screen of its own, the battlescape's size (often a half or a
 * quarter of the display's), which the engine then enlarges onto the display. A 3D view drawn
 * into that screen can never be finer than it. So a view the display's size isn't drawn into it
 * at all: the mode fills the screen with a key value where the view is to show (FirstPersonMode::blit); and when the engine shows the frame, every
 * pixel of the display where the screen still holds the key takes the view's pixel. The game's
 * windows and the mouse pointer keep the screen's scale, on top; the view has the display's.
 * The mode's own HUD goes the same way as the view: its canvas is laid out for the display at a
 * scale of its own and put over the view in one display-sized picture, and that picture is the
 * "view" handed over here (FirstPersonMode::blit, canvasTarget). This is also where a picture in more colours than the palette's would go to the
 * display one day: it is the one place the 3D picture meets the display.
 *
 * The key: on an 8-bit screen, colour 0, which nothing draws (it is every surface's transparent
 * colour). On a 32-bit one (the engine's HQX and xBRZ scalers, and its OpenGL output), a blue
 * one step off black, which no palette colour is.
 *
 * The engine shows a frame in one of two ways, each with its hook:
 *  - itself (Screen::flip): the screen enlarged into the display's own pixels; the view's are
 *    put in after (presentAtFlip);
 *  - through OpenGL (Zoom::flipWithZoom): the screen as a texture drawn over the window; the
 *    view is drawn over that as a second texture, see-through where the screen has anything
 *    (presentAtFlipOpenGl).
 */
#include "FirstPersonApi.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <istream>
#include <sstream>
#include <string>
#include <vector>
#include <SDL.h>
#include "../Engine/FileMap.h"
#include "../Engine/Options.h"
#include "../Engine/Screen.h"
#include "../Engine/Surface.h"
#include "FirstPersonView.h"
#include "FirstPersonGpu.h"
#include "../Engine/Logger.h"
#if defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#endif
#ifndef __NO_OPENGL
#include <SDL_opengl.h>
#endif

namespace OpenXcom
{

namespace FirstPerson
{

namespace
{
struct Inset
{
	int left = -1, top = 0;
	bool active() const { return left >= 0; }
	// Coordinates are relative to the picture, with letterboxing already excluded.
	bool place(const Surface &view, int &x, int &y, int &width, int &height) const
	{
		if (!active()) return true;
		if (top < 0 || left + view.getWidth() > width || top + view.getHeight() > height) return false;
		x += left;
		y += top;
		width = view.getWidth();
		height = view.getHeight();
		return true;
	}
};
Inset pendingInset;
const Surface *viewToPresent = nullptr; // the view asked for this frame
const Uint32 *fullToPresent = nullptr;  // ... and its pixels in full colour (0xFFRRGGBB a pixel; 0: the palette's colour), or null
}

/**
 * Whether the engine's OpenGL output draws the game's screen through a shader that bends it (the game's Display Filter:
 * a CRT's curved glass, OXCE's CRT, CRT-interlaced, CRT-simple, CRT-Lottes-Warp and Curvature): a pixel of the window then
 * shows the screen's pixel from somewhere else, the more the nearer a corner, and the glass's corners are cut off. A view
 * laid in after the shader (presentAtFlipOpenGl) is opaque where the screen held the key before the bending, while the
 * HUD drawn into the screen shows bent away from there: the view covered the corner buttons, and the holes it left where
 * they were showed the bent picture's dark edge (a player, GitHub issue #300: "crt filter finally works, it seems, but
 * breaks hud buttons in corners"). Found in the shader's own source, by what bends in RetroArch's shaders: CURVATURE
 * defined, or a distortion or a warp above 0; read once for each shader chosen.
 */
bool displayFilterBends()
{
#ifdef __NO_OPENGL
	return false;
#else
	static std::string checked;
	static bool bends = false;
	if (!Options::useOpenGL || Options::useOpenGLShader.empty())
	{
		return false;
	}
	if (Options::useOpenGLShader != checked)
	{
		checked = Options::useOpenGLShader;
		bends = false;
		std::unique_ptr<std::istream> source = FileMap::fileExists(checked) ? FileMap::getIStream(checked) : nullptr;
		for (std::string line; source && !bends && std::getline(*source, line);)
		{
			std::istringstream words(line);
			std::string define, name;
			double amount = 1.0;
			if (!(words >> define >> name) || define != "#define") continue;
			words >> amount; // (CURVATURE has none: it bends)
			bends = name == "CURVATURE" || ((name == "distortion" || name == "warpX" || name == "warpY") && amount > 0.0);
		}
	}
	return bends;
#endif
}

// #399. Apply curved shaders once, after compositing the native view and
// HUD. Classic screens and unwarped output keep the usual single pass.
bool filterComposedView()
{
	return viewToPresent && displayFilterBends();
}

/// SDL2's renderer has no window surface for the native presentation hook.
bool canPresentAtDisplaySize()
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	return false;
#else
	return true;
#endif
}

bool displayTakesFullColor()
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	return false;
#else
	const SDL_Surface *display = SDL_GetVideoSurface();
	return display && display->format->BytesPerPixel == 4;
#endif
}

/**
 * Settings "True colour" with "Renderer" GPU and "3D resolution" Display: the 3D world's full
 * colours can only show on a display in full colour. With the game's plain output the display is
 * the palette's, 8 bits, and True colour and all that needs it (Smooth light, Coloured lights,
 * Reflections, Light shafts) did nothing, without a word (players, GitHub issue #153: "GPU mode
 * not seeming to make changes"). So the display is opened in full colour for them (Screen), and
 * the game's screen, 32-bit too then, copied onto it (flipFullColor).
 */
static bool isoFullColour = false; // (3DIso research: see setIsoFullColour)

bool wantsFullColorDisplay()
{
	return (Options::fpsTrueColor && Options::fpsRenderer == 1 && viewResolutionOnDisplay()) || isoFullColour;
}

int viewResolutionTimes()
{
	return Options::fpsViewResolution >= ViewResolution2x && Options::fpsViewResolution <= ViewResolution4x ? Options::fpsViewResolution - ViewResolution2x + 2 : 0;
}

bool viewResolutionOnDisplay()
{
	return Options::fpsViewResolution == ViewResolutionDisplay || viewResolutionTimes() > 0;
}

void setIsoFullColour(bool wanted)
{
	isoFullColour = wanted;
}

/**
 * Whether the display keeps its video mode when the game resets it and nothing the mode is made of changed (its
 * size, colour depth and flags; Screen::resetDisplay). OK on the options screen resets the display whatever was
 * changed, and the SDL 1.2 layer over SDL2 that the Windows and macOS downloads use makes a new window for each video
 * mode set there (on Windows in fullscreen, on macOS always): the game seemed to close and open again, and a stream
 * capturing its window lost it (a player's report, on switching Voxel units). With our mod on only (the game's way
 * without it).
 */
bool keepsVideoMode()
{
	for (const auto &mod : Options::mods)
	{
		if (mod.first == "OpenXcom3D" && mod.second) return true;
	}
	return false;
}

/**
 * The game's screen on a full-colour display opened for the 3D view (see wantsFullColorDisplay),
 * with the game's plain output: each pixel of the picture area takes the nearest pixel of the
 * screen. (The engine's own magnifying is for its 8-bit screen, or one of its 32-bit scalers.)
 * The screen is 32-bit too then, in the display's own format, and where it holds the view's key
 * the display does after: a 3D view at the display's size is laid in there (presentAtFlip).
 * @param screen The game's screen (32-bit).
 * @param display The display (32-bit).
 * @param x, y, width, height The picture area on the display.
 */
void flipFullColor(SDL_Surface *screen, SDL_Surface *display, int x, int y, int width, int height)
{
	if (!screen || !display || screen->format->BytesPerPixel != 4 || display->format->BytesPerPixel != 4
		|| width <= 0 || height <= 0 || x < 0 || y < 0 || x + width > display->w || y + height > display->h)
	{
		return;
	}
	if (SDL_MUSTLOCK(display) && SDL_LockSurface(display) != 0)
	{
		return;
	}
	// (The screen's column for each of the picture's, worked out once.)
	std::vector<int> columnOf(width);
	for (int column = 0; column < width; ++column) columnOf[column] = std::min(screen->w - 1, column * screen->w / width);
	// (band by band on the threads of the 3D view shown with it, if there is one: a display's picture is millions of pixels)
	FirstPersonView::forEachBandOf(viewToPresent, height, [&](int first, int end) {
		for (int row = first; row < end; ++row)
		{
			const Uint32 *from = (const Uint32 *)((const Uint8 *)screen->pixels + (size_t)std::min(screen->h - 1, row * screen->h / height) * screen->pitch);
			Uint32 *to = (Uint32 *)((Uint8 *)display->pixels + (size_t)(y + row) * display->pitch) + x;
			if (width == screen->w)
			{
				std::copy(from, from + width, to);
				continue;
			}
			for (int column = 0; column < width; ++column) to[column] = from[columnOf[column]];
		}
	});
	if (SDL_MUSTLOCK(display)) SDL_UnlockSurface(display);
}

Uint32 presentKey(SDL_Surface *screen)
{
	return screen->format->BytesPerPixel == 1 ? 0 : SDL_MapRGB(screen->format, 0, 0, 1);
}

void presentView(const Surface *view, const Uint32 *fullColors)
{
	pendingInset = {};
	viewToPresent = view;
	fullToPresent = fullColors;
}

void presentInset(const Surface *view, int left, int top)
{
	presentView(view);
	pendingInset = { left, top };
}

/**
 * Lays the view asked for this frame into the display's own pixels: where the display's picture
 * area still holds the key (nothing of the HUD was drawn there), the view's pixel, through the
 * palette on a 32-bit display. Nothing if no view asked, or if it isn't the picture area's size
 * (the display just changed: the next frame's view will be).
 */
namespace
{
double flipTime = 0.0;
}

void noteFlipTime(double milliseconds)
{
	flipTime = milliseconds;
}

double lastFlipTime()
{
	return flipTime;
}

void presentAtFlip(SDL_Surface *display, int x, int y, int width, int height)
{
	const Surface *view = viewToPresent;
	const Uint32 *fullColors = fullToPresent;
	viewToPresent = nullptr;
	fullToPresent = nullptr;
	const Inset inset = pendingInset;
	pendingInset = {};
	// (the picture area's size, or smaller of its shape (setting "3DIso resolution" 2x to 4x): each of the area's pixels the
	// nearest of the view's; a bigger one, from before the display changed, not at all)
	if (!view || !display || view->getWidth() > width || view->getHeight() > height || view->getWidth() <= 0 || view->getHeight() <= 0
		|| x < 0 || y < 0 || x + width > display->w || y + height > display->h)
	{
		return;
	}
	if (!inset.place(*view,x,y,width,height)) return;
	const int viewWidth = view->getWidth(), viewHeight = view->getHeight();
	static std::vector<int> viewColumn;
	viewColumn.resize(width);
	for (int column = 0; column < width; ++column) viewColumn[column] = (int)((long long)column * viewWidth / width);
	const int bytes = display->format->BytesPerPixel;
	if (bytes != 1 && bytes != 4)
	{
		return;
	}
	if (SDL_MUSTLOCK(display) && SDL_LockSurface(display) != 0)
	{
		return;
	}
	// (band by band on the view's threads)
	if (bytes == 1)
	{
		FirstPersonView::forEachBandOf(view, height, [&](int first, int end) {
			for (int row = first; row < end; ++row)
			{
				Uint8 *shown = (Uint8 *)display->pixels + (size_t)(y + row) * display->pitch + x;
				const Uint8 *seen = view->getRaw(0, (int)((long long)row * viewHeight / height));
				for (int column = 0; column < width; ++column)
				{
					if (!shown[column]) shown[column] = seen[viewColumn[column]];
				}
			}
		});
	}
	else
	{
		// The palette as the display's pixels, and the key by its colour alone (whatever the display keeps in its spare byte).
		Uint32 colors[256];
		const SDL_Color *palette = view->getPalette();
		for (int index = 0; index < 256; ++index)
		{
			colors[index] = SDL_MapRGB(display->format, palette[index].r, palette[index].g, palette[index].b);
		}
		const Uint32 colorBits = display->format->Rmask | display->format->Gmask | display->format->Bmask;
		const Uint32 key = SDL_MapRGB(display->format, 0, 0, 1) & colorBits;
		// (The full colours are red, green, blue from the top byte down: most displays' own order; else each is moved to its place.)
		const SDL_PixelFormat *format = display->format;
		const bool sameOrder = format->Rshift == 16 && format->Gshift == 8 && format->Bshift == 0;
		FirstPersonView::forEachBandOf(view, height, [&](int first, int end) {
			for (int row = first; row < end; ++row)
			{
				Uint32 *shown = (Uint32 *)((Uint8 *)display->pixels + (size_t)(y + row) * display->pitch) + x;
				const int viewRow = (int)((long long)row * viewHeight / height);
				const Uint8 *seen = view->getRaw(0, viewRow);
				const Uint32 *full = fullColors ? fullColors + (size_t)viewRow * viewWidth : nullptr;
				for (int column = 0; column < width; ++column)
				{
					if ((shown[column] & colorBits) != key) continue;
					const int at = viewColumn[column];
					const Uint32 fullColor = full ? full[at] : 0;
					shown[column] = !fullColor ? colors[seen[at]] : sameOrder ? (fullColor & 0xFFFFFFu)
						: ((fullColor >> 16) & 255u) << format->Rshift | ((fullColor >> 8) & 255u) << format->Gshift | (fullColor & 255u) << format->Bshift;
				}
			}
		});
	}
	if (SDL_MUSTLOCK(display)) SDL_UnlockSurface(display);
}

namespace
{
// A frame left on the card for this flip (see presentOnCard), and whether showing one ever failed (then never again).
struct OnCard
{
	bool set = false;
	unsigned texture = 0;
	void *fence = nullptr;
	const SDL_Surface *canvas = nullptr;
	int scale = 1;
	SDL_Color palette[256];
} onCard;
bool onCardBroken = false;

#ifndef __NO_OPENGL
// The few calls of OpenGL 2.0 and sync objects the drawing needs, which the engine's OpenGL output (1.1's own calls)
// doesn't declare everywhere: from SDL, once.
typedef GLuint (APIENTRY *CreateShaderCall)(GLenum);
typedef void (APIENTRY *ShaderSourceCall)(GLuint, GLsizei, const char *const *, const GLint *);
typedef void (APIENTRY *CompileShaderCall)(GLuint);
typedef void (APIENTRY *GetShaderivCall)(GLuint, GLenum, GLint *);
typedef void (APIENTRY *GetInfoLogCall)(GLuint, GLsizei, GLsizei *, char *);
typedef GLuint (APIENTRY *CreateProgramCall)();
typedef void (APIENTRY *AttachShaderCall)(GLuint, GLuint);
typedef void (APIENTRY *LinkProgramCall)(GLuint);
typedef void (APIENTRY *UseProgramCall)(GLuint);
typedef GLint (APIENTRY *GetUniformLocationCall)(GLuint, const char *);
typedef void (APIENTRY *Uniform1iCall)(GLint, GLint);
typedef void (APIENTRY *Uniform2fCall)(GLint, GLfloat, GLfloat);
typedef void (APIENTRY *Uniform1fCall)(GLint, GLfloat);
typedef void (APIENTRY *ActiveTextureCall)(GLenum);
typedef void *(APIENTRY *FenceSyncCall)(GLenum, GLbitfield);
typedef void (APIENTRY *GenBuffersCall)(GLsizei, GLuint *);
typedef void (APIENTRY *BindBufferCall)(GLenum, GLuint);
typedef void (APIENTRY *BufferDataCall)(GLenum, std::ptrdiff_t, const void *, GLenum);
typedef void *(APIENTRY *MapBufferCall)(GLenum, GLenum);
typedef GLboolean (APIENTRY *UnmapBufferCall)(GLenum);
typedef void (APIENTRY *WaitSyncCall)(void *, GLbitfield, Uint64);
typedef void (APIENTRY *DeleteSyncCall)(void *);
struct OnCardGl
{
	bool tried[2] = {};
	CreateShaderCall createShader; ShaderSourceCall shaderSource; CompileShaderCall compileShader; GetShaderivCall getShaderiv; GetInfoLogCall getShaderInfoLog;
	CreateProgramCall createProgram; AttachShaderCall attachShader; LinkProgramCall linkProgram; GetShaderivCall getProgramiv; GetInfoLogCall getProgramInfoLog;
	UseProgramCall useProgram; GetUniformLocationCall uniformLocation; Uniform1iCall uniform1i; Uniform1fCall uniform1f; Uniform2fCall uniform2f; ActiveTextureCall activeTexture;
	FenceSyncCall fenceSync; WaitSyncCall waitSync; DeleteSyncCall deleteSync;
	GenBuffersCall genBuffers; BindBufferCall bindBuffer; BufferDataCall bufferData; MapBufferCall mapBuffer; UnmapBufferCall unmapBuffer; // (optional)
	GLuint fullBuffer = 0; // the full colours' way up (see showFrame)
	GLuint programs[2] = {}, canvasTexture = 0, paletteTexture = 0, indexTexture = 0, fullTexture = 0;
	int canvasWidth = 0, canvasHeight = 0, indexWidth = 0, indexHeight = 0, fullWidth = 0, fullHeight = 0;
} gl;

// The frame's pixel where the game's screen holds the key (the screen's own pixel at the same place, as presentAtFlip finds
// it), else nothing (the screen, drawn already, shows): the overlays' canvas where it has a colour, through the palette,
// else the card's frame. The picture area's corners are 0..1 in vAt, from the top left.
const char *const OnCardVertex = R"(#version 120
varying vec2 vAt;
void main() { gl_Position = ftransform(); vAt = gl_MultiTexCoord0.xy; }
)";
// Compile each path with only the textures it actually binds. In particular
// the fallback must also work on drivers without rectangle textures.
#ifdef __APPLE__
constexpr GLenum CardTarget = 0x84F5; // GL_TEXTURE_RECTANGLE_ARB
const char *const DirectSampler = R"(#version 120
#extension GL_ARB_texture_rectangle : enable
uniform sampler2DRect uCard;
#define CARD_RGB texture2DRect(uCard, vAt * uViewSize).rgb
)";
#else
constexpr GLenum CardTarget = GL_TEXTURE_2D;
const char *const DirectSampler = R"(#version 120
uniform sampler2D uCard;
#define CARD_RGB texture2D(uCard, vAt).rgb
)";
#endif
const char *const OnCardFragment = R"(
uniform sampler2D uScreen, uCanvas, uPalette, uViewIndex, uViewFull;
uniform vec2 uScreenSize;     // the game's screen, pixels; its texture's size
uniform vec2 uScreenTexture;
uniform vec2 uPictureOrigin;
uniform vec2 uFullPicture;
uniform vec2 uPicture;        // the picture area, pixels
uniform vec2 uCanvasSize;     // mode 0: the canvas texture, pixels (its pixels: uScale of the area's each way)
uniform vec2 uCanvasUsed;     // ... of it the canvas, pixels
uniform float uScale;
uniform vec2 uViewSize;       // mode 1: the view, pixels; its textures' size
uniform vec2 uViewTexture;
uniform int uViewFullOn;      // ... with its full colours (0xRRGGBB a pixel; 0: the palette's colour)
varying vec2 vAt;
void main()
{
	// (each of the area's pixels takes the screen's and the view's pixel at the same place as presentAtFlip finds them)
	vec2 pixel = floor(vAt * uPicture);
	vec3 screen = texture2D(uScreen, (floor((pixel + uPictureOrigin) * uScreenSize / uFullPicture) + 0.5) / uScreenTexture).rgb * 255.0;
	if (screen.r > 0.5 || screen.g > 0.5 || abs(screen.b - 1.0) > 0.5) discard;
#ifdef CARD_RGB
	{
		vec2 canvasPixel = floor(pixel / uScale);
		float index = 0.0;
		if (canvasPixel.x < uCanvasUsed.x && canvasPixel.y < uCanvasUsed.y) index = floor(texture2D(uCanvas, (canvasPixel + 0.5) / uCanvasSize).r * 255.0 + 0.5);
		gl_FragColor = vec4(index > 0.5 ? texture2D(uPalette, vec2((index + 0.5) / 256.0, 0.5)).rgb : CARD_RGB, 1.0);
	}
#else
	{
		vec2 at = (floor(pixel * uViewSize / uPicture) + 0.5) / uViewTexture;
		vec4 full = uViewFullOn != 0 ? texture2D(uViewFull, at) : vec4(0.0);
		float index = floor(texture2D(uViewIndex, at).r * 255.0 + 0.5);
		gl_FragColor = vec4(any(greaterThan(full, vec4(0.0))) ? full.rgb : texture2D(uPalette, vec2((index + 0.5) / 256.0, 0.5)).rgb, 1.0);
	}
#endif
}
)";

bool loadOnCardGl(bool card)
{
	auto &program = gl.programs[card];
	if (program) return true;
	if (gl.tried[card]) return false;
	gl.tried[card] = true;
	auto get = [](const char *name) { return SDL_GL_GetProcAddress(name); };
	using DeleteObject = void (APIENTRY *)(GLuint);
	auto deleteShader = (DeleteObject)get("glDeleteShader");
	auto deleteProgram = (DeleteObject)get("glDeleteProgram");
	gl.createShader = (CreateShaderCall)get("glCreateShader"); gl.shaderSource = (ShaderSourceCall)get("glShaderSource");
	gl.compileShader = (CompileShaderCall)get("glCompileShader"); gl.getShaderiv = (GetShaderivCall)get("glGetShaderiv");
	gl.getShaderInfoLog = (GetInfoLogCall)get("glGetShaderInfoLog"); gl.createProgram = (CreateProgramCall)get("glCreateProgram");
	gl.attachShader = (AttachShaderCall)get("glAttachShader"); gl.linkProgram = (LinkProgramCall)get("glLinkProgram");
	gl.getProgramiv = (GetShaderivCall)get("glGetProgramiv"); gl.getProgramInfoLog = (GetInfoLogCall)get("glGetProgramInfoLog");
	gl.useProgram = (UseProgramCall)get("glUseProgram"); gl.uniformLocation = (GetUniformLocationCall)get("glGetUniformLocation");
	gl.uniform1i = (Uniform1iCall)get("glUniform1i"); gl.uniform1f = (Uniform1fCall)get("glUniform1f"); gl.uniform2f = (Uniform2fCall)get("glUniform2f"); gl.activeTexture = (ActiveTextureCall)get("glActiveTexture");
	gl.fenceSync = (FenceSyncCall)get("glFenceSync"); gl.waitSync = (WaitSyncCall)get("glWaitSync"); gl.deleteSync = (DeleteSyncCall)get("glDeleteSync");
	gl.genBuffers = (GenBuffersCall)get("glGenBuffers"); gl.bindBuffer = (BindBufferCall)get("glBindBuffer"); gl.bufferData = (BufferDataCall)get("glBufferData");
	gl.mapBuffer = (MapBufferCall)get("glMapBuffer"); gl.unmapBuffer = (UnmapBufferCall)get("glUnmapBuffer");
	if (!deleteShader || !deleteProgram || !gl.createShader || !gl.shaderSource || !gl.compileShader || !gl.getShaderiv || !gl.getShaderInfoLog || !gl.createProgram || !gl.attachShader || !gl.linkProgram
		|| !gl.getProgramiv || !gl.getProgramInfoLog || !gl.useProgram || !gl.uniformLocation || !gl.uniform1i || !gl.uniform1f || !gl.uniform2f || !gl.activeTexture || !gl.fenceSync
		|| !gl.waitSync || !gl.deleteSync)
	{
		Log(LOG_INFO) << "OpenXcom3D: the window's OpenGL lacks what showing the card's frames takes: they come back to be shown";
		return false;
	}
	const std::string fragment = std::string(card ? DirectSampler : "#version 120\n") + OnCardFragment;
	const char *sources[2] = { OnCardVertex, fragment.c_str() };
	const GLenum kinds[2] = { 0x8B31, 0x8B30 }; // (vertex, fragment)
	program = gl.createProgram();
	for (int which = 0; which < 2; ++which)
	{
		const GLuint shader = gl.createShader(kinds[which]);
		gl.shaderSource(shader, 1, &sources[which], nullptr);
		gl.compileShader(shader);
		GLint compiled = 0;
		gl.getShaderiv(shader, 0x8B81, &compiled);
		if (!compiled)
		{
			char log[1024] = "";
			gl.getShaderInfoLog(shader, sizeof(log), nullptr, log);
			Log(LOG_WARNING) << "OpenXcom3D: the window's shader for the card's frames would not compile: " << log;
			deleteShader(shader);
			deleteProgram(program);
			program = 0;
			return false;
		}
		gl.attachShader(program, shader);
		deleteShader(shader);
	}
	gl.linkProgram(program);
	GLint linked = 0;
	gl.getProgramiv(program, 0x8B82, &linked);
	if (!linked)
	{
		char log[1024] = "";
		gl.getProgramInfoLog(program, sizeof(log), nullptr, log);
		Log(LOG_WARNING) << "OpenXcom3D: the window's shader for the card's frames would not link: " << log;
		deleteProgram(program);
		program = 0;
		return false;
	}
	return true;
}

/// A texture of ours in the window's context, made or grown to at least this size (filled by the caller).
void ownTexture(GLuint &texture, int &width, int &height, int wantedWidth, int wantedHeight, GLint internal, GLenum format)
{
	if (!texture) glGenTextures(1, &texture);
	glBindTexture(GL_TEXTURE_2D, texture);
	if (width < wantedWidth || height < wantedHeight)
	{
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		width = std::max(width, wantedWidth);
		height = std::max(height, wantedHeight);
		glTexImage2D(GL_TEXTURE_2D, 0, internal, width, height, 0, format, GL_UNSIGNED_BYTE, nullptr);
	}
}

/**
 * The view over the picture area where the game's screen holds the key, drawn by the card (the window's OpenGL output): with
 * `card`, the frame the card put together and left there (see presentOnCard: waited for on the card) with the overlays'
 * canvas over it; else the view's palette picture and its full colours sent up as they are, the card telling the key and the
 * colour as presentAtFlip does on the CPU. False if it can't (then never again: the CPU's way).
 */
bool showFrame(bool card, SDL_Surface *screen, const Surface *view, const Uint32 *fullColors, int x, int y, int width, int height, int displayHeight, Inset inset = {})
{
	if (!view || !screen || (card && !onCard.canvas) || width <= 0 || height <= 0 || (card && !FirstPersonGpu::windowContextCurrent()) || !loadOnCardGl(card))
	{
		return false;
	}
	if (card && onCard.fence)
	{
		// The card's frame drawn: waited for on the card, not here. (None: a frame shown before, again: 3DIso not drawn anew.)
		gl.waitSync(onCard.fence, 0, ~(Uint64)0);
		gl.deleteSync(onCard.fence);
		onCard.fence = nullptr;
	}
	GLint screenTexture = 0, program = 0, minFilter = 0, magFilter = 0, screenTextureWidth = 0, screenTextureHeight = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &screenTexture);
	glGetIntegerv(0x8B8D, &program); // (GL_CURRENT_PROGRAM: the engine's display filter's, given back after)
	glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &minFilter);
	glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &magFilter);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &screenTextureWidth);
	glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &screenTextureHeight);
	if (!screenTexture || screenTextureWidth <= 0 || screenTextureHeight <= 0)
	{
		return false;
	}
	// (the screen's own pixels, for the key: not smoothed)
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	const SDL_Color *palette = card ? onCard.palette : view->getPalette();
	if (card)
	{
		// The canvas (a byte a pixel) sent up.
		const SDL_Surface *canvas = onCard.canvas;
		gl.activeTexture(0x84C2);
		ownTexture(gl.canvasTexture, gl.canvasWidth, gl.canvasHeight, canvas->w, canvas->h, 0x8040, GL_LUMINANCE);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, canvas->pitch);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, canvas->w, canvas->h, GL_LUMINANCE, GL_UNSIGNED_BYTE, canvas->pixels);
		gl.activeTexture(0x84C1);
		glBindTexture(CardTarget, (GLuint)onCard.texture);
	}
	else
	{
		// The view's palette picture (a byte a pixel, at its pitch) and its full colours (four bytes, blue first) sent up.
		const SDL_Surface *seen = const_cast<Surface *>(view)->getSurface();
		gl.activeTexture(0x84C4);
		ownTexture(gl.indexTexture, gl.indexWidth, gl.indexHeight, seen->w, seen->h, 0x8040, GL_LUMINANCE);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, seen->pitch);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, seen->w, seen->h, GL_LUMINANCE, GL_UNSIGNED_BYTE, seen->pixels);
		if (fullColors)
		{
			gl.activeTexture(0x84C5);
			ownTexture(gl.fullTexture, gl.fullWidth, gl.fullHeight, seen->w, seen->h, 0x8058, 0x80E1);
			glPixelStorei(GL_UNPACK_ROW_LENGTH, seen->w);
			// (Through a buffer, copied into it on the view's threads, band by band: the card fetches it from there as the
			// game goes on. Sent straight, the driver copied 13 MB a frame at 2560x1440 on the game's thread, 3.3 ms.)
			bool sent = false;
			if (gl.genBuffers && gl.bindBuffer && gl.bufferData && gl.mapBuffer && gl.unmapBuffer)
			{
				const std::ptrdiff_t bytes = (std::ptrdiff_t)seen->w * seen->h * 4;
				if (!gl.fullBuffer) gl.genBuffers(1, &gl.fullBuffer);
				gl.bindBuffer(0x88EC, gl.fullBuffer); // (GL_PIXEL_UNPACK_BUFFER)
				gl.bufferData(0x88EC, bytes, nullptr, 0x88E0); // (GL_STREAM_DRAW: its old storage left to the card, a new one to fill)
				if (Uint8 *const into = (Uint8 *)gl.mapBuffer(0x88EC, 0x88B9)) // (GL_WRITE_ONLY)
				{
					const size_t row = (size_t)seen->w * 4;
					FirstPersonView::forEachBandOf(view, seen->h, [&](int first, int end) {
						std::memcpy(into + first * row, (const Uint8 *)fullColors + first * row, (end - first) * row);
					});
					gl.unmapBuffer(0x88EC);
					glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, seen->w, seen->h, 0x80E1, GL_UNSIGNED_BYTE, nullptr); // (GL_BGRA, from the buffer)
					sent = true;
				}
				gl.bindBuffer(0x88EC, 0);
			}
			if (!sent) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, seen->w, seen->h, 0x80E1, GL_UNSIGNED_BYTE, fullColors); // (GL_BGRA)
		}
	}
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gl.activeTexture(0x84C3);
	if (!gl.paletteTexture)
	{
		int unused = 0, alsoUnused = 0;
		ownTexture(gl.paletteTexture, unused, alsoUnused, 256, 1, 0x8058, GL_RGBA);
	}
	Uint8 colors[256 * 4];
	for (int index = 0; index < 256; ++index)
	{
		colors[index * 4] = palette[index].r; colors[index * 4 + 1] = palette[index].g; colors[index * 4 + 2] = palette[index].b; colors[index * 4 + 3] = 255;
	}
	glBindTexture(GL_TEXTURE_2D, gl.paletteTexture);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, colors);
	gl.activeTexture(0x84C0);
	const GLuint shader = gl.programs[card];
	gl.useProgram(shader);
	const auto at = [shader](const char *name) { return gl.uniformLocation(shader, name); };
	gl.uniform1i(at("uScreen"), 0);
	gl.uniform1i(at("uCard"), 1);
	gl.uniform1i(at("uCanvas"), 2);
	gl.uniform1i(at("uPalette"), 3);
	gl.uniform1i(at("uViewIndex"), 4);
	gl.uniform1i(at("uViewFull"), fullColors ? 5 : 4);
	gl.uniform2f(at("uScreenSize"), (float)screen->w, (float)screen->h);
	gl.uniform2f(at("uScreenTexture"), (float)screenTextureWidth, (float)screenTextureHeight);
	const int baseX = x, baseY = y;
	gl.uniform2f(at("uFullPicture"), (float)width, (float)height);
	if (view) inset.place(*view,x,y,width,height); // bounds checked before binding GL state
	gl.uniform2f(at("uPictureOrigin"), (float)(x-baseX), (float)(y-baseY));
	gl.uniform2f(at("uPicture"), (float)width, (float)height);
	gl.uniform2f(at("uViewSize"), (float)view->getWidth(), (float)view->getHeight());
	if (card)
	{
#ifdef __APPLE__
		// The core and legacy contexts cannot share sync objects. Wait on
		// the producer only after the overlay uploads are out of the way.
		if (FirstPersonGpu *gpu = readyFirstPersonGpu()) gpu->waitForPresentation();
#endif
		gl.uniform2f(at("uCanvasSize"), (float)gl.canvasWidth, (float)gl.canvasHeight);
		gl.uniform2f(at("uCanvasUsed"), (float)onCard.canvas->w, (float)onCard.canvas->h);
		gl.uniform1f(at("uScale"), (float)onCard.scale);
	}
	else
	{
		gl.uniform2f(at("uViewTexture"), (float)gl.indexWidth, (float)gl.indexHeight);
		gl.uniform1i(at("uViewFullOn"), fullColors ? 1 : 0);
	}
	const int left = x, right = x + width, top = displayHeight - y, bottom = displayHeight - y - height;
	glEnable(GL_TEXTURE_2D);
	glDisable(GL_BLEND);
	glBegin(GL_TRIANGLE_STRIP);
	glTexCoord2f(0, 0); glVertex3i(left, top, 0);
	glTexCoord2f(1, 0); glVertex3i(right, top, 0);
	glTexCoord2f(0, 1); glVertex3i(left, bottom, 0);
	glTexCoord2f(1, 1); glVertex3i(right, bottom, 0);
	glEnd();
	// Everything as the engine had it; and the card told when it may draw over its frame again.
	gl.useProgram((GLuint)program);
	for (GLenum unit : { 0x84C5, 0x84C4, 0x84C3, 0x84C2, 0x84C1 })
	{
		gl.activeTexture(unit);
		glBindTexture(unit == 0x84C1 && card ? CardTarget : GL_TEXTURE_2D, 0);
	}
	gl.activeTexture(0x84C0);
	glBindTexture(GL_TEXTURE_2D, (GLuint)screenTexture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter);
	if (card)
	{
		if (FirstPersonGpu *gpu = readyFirstPersonGpu()) gpu->frameShown(gl.fenceSync(0x9117, 0)); // GL_SYNC_GPU_COMMANDS_COMPLETE
	}
	const GLenum error = glGetError();
	while (glGetError() != GL_NO_ERROR); // (nothing of ours may trip the engine's own checks)
	if (error != GL_NO_ERROR)
	{
		Log(LOG_WARNING) << "OpenXcom3D: showing the 3D view through the window's OpenGL failed (OpenGL error " << std::hex << error << "): the CPU lays it in";
		return false;
	}
	return true;
}
#endif
}

// Called while the old SDL context is current, before a video-mode
// change. A replacement context can reuse all of the same GL names.
void releaseDisplay()
{
#ifndef __NO_OPENGL
	using DeleteProgram = void (APIENTRY *)(GLuint);
	const auto deleteProgram = (DeleteProgram)SDL_GL_GetProcAddress("glDeleteProgram");
	for (GLuint program : gl.programs)
		if (program && deleteProgram) deleteProgram(program);
	const GLuint textures[] = {gl.canvasTexture, gl.paletteTexture, gl.indexTexture, gl.fullTexture};
	glDeleteTextures(4, textures);
	if (gl.fullBuffer)
	{
		using DeleteBuffers = void (APIENTRY *)(GLsizei, const GLuint *);
		if (auto remove = (DeleteBuffers)SDL_GL_GetProcAddress("glDeleteBuffers")) remove(1, &gl.fullBuffer);
	}
	gl = {};
	onCard = {};
	onCardBroken = false;
#endif
}

bool canPresentOnCard()
{
#ifdef __NO_OPENGL
	return false;
#else
	// Prepare before skipping the readback so even a shader refusal is
	// recoverable on the first frame.
	return Screen::useOpenGL() && !onCardBroken && loadOnCardGl(true);
#endif
}

void grabAtFlipOpenGl(int width, int height)
{
#ifndef __NO_OPENGL
	static const char *const asked = getenv("OPENXCOM3D_SHOT");
	static long frames = 0;
	const char *const file = asked ? std::strchr(asked, ':') : nullptr;
	if (!file || ++frames != std::atol(asked) || width <= 0 || height <= 0)
	{
		return;
	}
	std::vector<Uint8> rows((size_t)width * height * 4);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rows.data());
	SDL_Surface *grabbed = SDL_CreateRGBSurface(SDL_SWSURFACE, width, height, 32, 0x000000FF, 0x0000FF00, 0x00FF0000, 0);
	if (!grabbed) return;
	for (int row = 0; row < height; ++row) // (OpenGL's rows from the bottom)
	{
		std::memcpy((Uint8 *)grabbed->pixels + (size_t)row * grabbed->pitch, &rows[(size_t)(height - 1 - row) * width * 4], (size_t)width * 4);
	}
	SDL_SaveBMP(grabbed, file + 1);
	SDL_FreeSurface(grabbed);
	Log(LOG_INFO) << "OpenXcom3D: the window's picture at frame " << frames << " written to " << (file + 1) << " (OPENXCOM3D_SHOT)";
#else
	(void)width; (void)height;
#endif
}

void presentOnCard(unsigned texture, void *fence, const SDL_Surface *canvas, int scale, const SDL_Color *palette)
{
	static unsigned cardOpening = 0;
	if (cardOpening != firstPersonGpuGeneration())
	{
		onCard.fence = nullptr; // (one of a card opened again since: not the new one's to delete, see firstPersonGpuGeneration)
		cardOpening = firstPersonGpuGeneration();
	}
	if (onCard.fence)
	{
		if (FirstPersonGpu *gpu = readyFirstPersonGpu()) gpu->frameShown(onCard.fence); // (one not shown: gone, on the card)
	}
	onCard.set = true;
	onCard.texture = texture;
	onCard.fence = fence;
	onCard.canvas = canvas;
	onCard.scale = std::max(1, scale);
	for (int index = 0; index < 256; ++index) onCard.palette[index] = palette[index];
}

bool beforeDisplay()
{
#if !defined(__NO_OPENGL) && !defined(__ANDROID__) && (defined(__linux__) || defined(_WIN32) || defined(__APPLE__))
	// "Disabled" means no filter. Keep the GPU window independent of the
	// saved filter, including a dormant shader, on every desktop (#400).
	const char *direct = getenv("OPENXCOM3D_GPU_DIRECT");
	return Options::fpsRenderer == 1 && !Options::useOpenGL
		&& !Options::useScaleFilter && !Options::useHQXFilter && !Options::useXBRZFilter
		&& !(direct && std::strcmp(direct, "0") == 0);
#else
	return false;
#endif
}

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__NO_OPENGL)
namespace
{
bool eglAsked = false, eglRefused = false; // (beforeWindowOpens asked SDL for EGL; a window would not open that way)
}
#endif

void beforeWindowOpens(bool openGl)
{
	FirstPersonGpu::beforeWindow(); // (Mesa's compiler as the options' verdict asks, before the window's screen is made: see FirstPersonGpu::Compiler)
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__NO_OPENGL)
	// SDL 2's hint and SDL 3's (through sdl2-compat), read from the environment as the window's OpenGL is loaded; one the
	// player set is left alone. (Wayland and SDL's offscreen driver draw through EGL anyway.)
	static const char *const direct = getenv("OPENXCOM3D_GPU_DIRECT");
	static const bool playerSet = getenv("SDL_VIDEO_X11_FORCE_EGL") || getenv("SDL_VIDEO_FORCE_EGL");
	const bool wanted = openGl && Options::fpsRenderer == 1 && !eglRefused && !playerSet && !(direct && std::strcmp(direct, "0") == 0);
	if (wanted && !eglAsked)
	{
		setenv("SDL_VIDEO_X11_FORCE_EGL", "1", 1);
		setenv("SDL_VIDEO_FORCE_EGL", "1", 1);
		eglAsked = true;
	}
	else if (!wanted && eglAsked)
	{
		unsetenv("SDL_VIDEO_X11_FORCE_EGL");
		unsetenv("SDL_VIDEO_FORCE_EGL");
		eglAsked = false;
	}
#else
	(void)openGl;
#endif
}

bool windowWouldNotOpen()
{
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__NO_OPENGL)
	if (!eglAsked) return false;
	Log(LOG_WARNING) << "OpenXcom3D: the window would not open drawing through EGL: SDL's own way (the 3D view's frames come back to be shown)";
	eglRefused = true;
	beforeWindowOpens(false);
	return true;
#else
	return false;
#endif
}

bool setEglSwapInterval(int interval)
{
#if defined(__linux__) && !defined(__ANDROID__)
	typedef void *(*GetCurrent)();
	typedef void *(*GetSurface)(int);
	typedef unsigned (*SwapInterval)(void *, int);
	static GetCurrent currentDisplay = nullptr;
	static GetSurface currentSurface = nullptr;
	static SwapInterval swapInterval = nullptr;
	static bool looked = false;
	if (!looked)
	{
		looked = true;
		if (void *const library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL)) // (SDL's, opened again: the same one)
		{
			currentDisplay = (GetCurrent)dlsym(library, "eglGetCurrentDisplay");
			currentSurface = (GetSurface)dlsym(library, "eglGetCurrentSurface");
			swapInterval = (SwapInterval)dlsym(library, "eglSwapInterval");
		}
	}
	void *const display = currentDisplay ? currentDisplay() : nullptr;
	// (EGL_DRAW: the window's surface; none with a context made current without one)
	return display && currentSurface && currentSurface(0x3059) && swapInterval && swapInterval(display, interval);
#else
	(void)interval;
	return false;
#endif
}

/**
 * The same with the engine's OpenGL output: it has just drawn the game's screen over the window
 * as a texture; the view goes over that as a texture of its own, the display's size, opaque
 * where the screen holds the key and see-through elsewhere (worked out here from the screen's
 * own pixels: the nearest one to each of the display's). Drawn with OpenGL's oldest calls, as
 * the engine draws; the texture the engine had bound is bound again after.
 * @param screen The game's screen as the engine hands it to OpenGL (32-bit).
 * @param x, y, width, height The picture area on the display, from its top left.
 * @param displayHeight The display's height (OpenGL counts from the bottom).
 */
void presentAtFlipOpenGl(SDL_Surface *screen, int x, int y, int width, int height, int displayHeight)
{
#ifndef __NO_OPENGL
	if (onCard.set)
	{
		// The frame left on the card (see presentOnCard): shown from there. Failing, never again: the frames come back.
		onCard.set = false;
		const Surface *shown = viewToPresent;
		viewToPresent = nullptr;
		fullToPresent = nullptr;
		const bool shownFromCard = showFrame(true, screen, shown, nullptr, x, y, width, height, displayHeight);
		static bool told = false;
		if (shownFromCard && !told)
		{
			told = true;
			Log(LOG_INFO) << "OpenXcom3D: the 3D view is shown from the card (its frames don't come back to the CPU)";
		}
		if (!shownFromCard)
		{
			onCardBroken = true;
			if (onCard.fence)
			{
				if (FirstPersonGpu *gpu = readyFirstPersonGpu()) gpu->frameShown(onCard.fence);
				onCard.fence = nullptr;
			}
		}
		return;
	}
	const Surface *view = viewToPresent;
	const Uint32 *fullColors = fullToPresent;
	viewToPresent = nullptr;
	fullToPresent = nullptr;
	const Inset inset = pendingInset;
	pendingInset = {};
	// (the picture area's size, or smaller of its shape: setting "3DIso resolution" 2x to 4x, see presentAtFlip)
	if (!view || !screen || screen->format->BytesPerPixel != 4 || view->getWidth() > width || view->getHeight() > height || view->getWidth() <= 0
		|| view->getHeight() <= 0 || width <= 0 || height <= 0)
	{
		return;
	}
	int leftX = x, topY = y, drawW = width, drawH = height;
	if (!inset.place(*view,leftX,topY,drawW,drawH)) return;
	// The card tells the key and the colour (see showFrame): the view sent up as it is. Failing, the CPU's way from then on.
	// (OPENXCOM3D_GPU_FLIP=0: the CPU's way, to compare)
	static bool shownByCardBroken = getenv("OPENXCOM3D_GPU_FLIP") && std::strcmp(getenv("OPENXCOM3D_GPU_FLIP"), "0") == 0;
	if (!shownByCardBroken)
	{
		if (showFrame(false, screen, view, fullColors, x, y, width, height, displayHeight, inset)) return;
		shownByCardBroken = true;
	}
	const int viewWidth = view->getWidth(), viewHeight = view->getHeight();
	const int pictureWidth = width, pictureHeight = height;
	const int sourceX = leftX-x, sourceY = topY-y;
	x = leftX; y = topY; width = drawW; height = drawH;
	// The view's picture as OpenGL takes it (blue, green, red, opacity: a byte each), the picture area's size.
	static std::vector<Uint32> picture;
	static std::vector<int> screenColumn, viewColumn;
	picture.resize((size_t)width * height);
	screenColumn.resize(width);
	viewColumn.resize(width);
	for (int column = 0; column < width; ++column)
	{
		screenColumn[column] = (int)((long long)(sourceX + column) * screen->w / pictureWidth);
		viewColumn[column] = (int)((long long)column * viewWidth / width);
	}
	Uint32 colors[256];
	const SDL_Color *palette = view->getPalette();
	for (int index = 0; index < 256; ++index)
	{
		colors[index] = 0xFF000000u | (Uint32)palette[index].r << 16 | (Uint32)palette[index].g << 8 | palette[index].b;
	}
	const Uint32 colorBits = screen->format->Rmask | screen->format->Gmask | screen->format->Bmask;
	const Uint32 key = SDL_MapRGB(screen->format, 0, 0, 1) & colorBits;
	for (int row = 0; row < height; ++row)
	{
		const Uint32 *screenRow = (const Uint32 *)((const Uint8 *)screen->pixels + (size_t)((long long)(sourceY + row) * screen->h / pictureHeight) * screen->pitch);
		const int viewRow = (int)((long long)row * viewHeight / height);
		const Uint8 *seen = view->getRaw(0, viewRow);
		Uint32 *made = &picture[(size_t)row * width];
		const Uint32 *full = fullColors ? fullColors + (size_t)viewRow * viewWidth : nullptr;
		for (int column = 0; column < width; ++column)
		{
			// (a full colour opaque, whatever its top byte holds: 3DIso's have none there, and drawn with their own as the
			// opacity the picture was see-through, the key's black showing: the owner's Mac, OpenGL output with True colour)
			const int at = viewColumn[column];
			made[column] = (screenRow[screenColumn[column]] & colorBits) != key ? 0 : full && full[at] ? 0xFF000000u | (full[at] & 0xFFFFFFu) : colors[seen[at]];
		}
	}

	// Its texture (made again when the size changes, or when the display was made anew and took the old one with it).
	static GLuint texture = 0;
	static int textureWidth = 0, textureHeight = 0;
	GLint boundBefore = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &boundBefore);
	if (!texture || !glIsTexture(texture) || textureWidth != width || textureHeight != height)
	{
		if (texture && glIsTexture(texture)) glDeleteTextures(1, &texture);
		glGenTextures(1, &texture);
		glBindTexture(GL_TEXTURE_2D, texture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture.data());
		textureWidth = width;
		textureHeight = height;
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D, texture);
		glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, picture.data());
	}
	// Over the picture area (the engine left the window's pixels as the drawing's units, counted from the bottom left).
	const int left = x, right = x + width, top = displayHeight - y, bottom = displayHeight - y - height;
	glEnable(GL_TEXTURE_2D);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
	glBegin(GL_TRIANGLE_STRIP);
	glTexCoord2f(0, 0); glVertex3i(left, top, 0);
	glTexCoord2f(1, 0); glVertex3i(right, top, 0);
	glTexCoord2f(0, 1); glVertex3i(left, bottom, 0);
	glTexCoord2f(1, 1); glVertex3i(right, bottom, 0);
	glEnd();
	glDisable(GL_BLEND);
	glBindTexture(GL_TEXTURE_2D, (GLuint)boundBefore);
	while (glGetError() != GL_NO_ERROR); // (nothing of ours may trip the engine's own checks)
#else
	(void)screen; (void)x; (void)y; (void)width; (void)height; (void)displayHeight;
	viewToPresent = nullptr;
	fullToPresent = nullptr;
#endif
}

}

}
