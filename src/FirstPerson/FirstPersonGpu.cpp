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
 * FirstPersonGpu.cpp: the 3D view's rays on the graphics card (see FirstPersonGpu.h).
 *
 * What goes up to the card, all as plain buffers the shader indexes by number:
 *  - the voxel models, each once, the first time a tile shows it: its colours (a byte a voxel),
 *    its bit masks (glass, look-only glass, holes in the art, a UFO part's lights) and a line
 *    of facts about it (a ghost? its own ghost model? from what height it glows?);
 *  - the solid masks, each once (a bit a voxel: any of a tile's parts solid there);
 *  - every frame, the tile snapshot: the byte per tile the walk reads first, and two texels a
 *    tile with its parts' model numbers, the box round its solid voxels, its solid mask and
 *    what else the walk reads.
 *  - once each as well: a steady UFO model's open faces, the wall paints, the crafts' mirrors;
 *  - every frame they changed: the scene's colour tables, and the camera and the scene's
 *    numbers as uniforms.
 * The shaders (FirstPersonGpuShaders.h) are the CPU renderer's functions line for line.
 *
 * How to change it:
 *  - A change to the CPU's walk or shading (FirstPersonViewRayWalk.h, shadeHit and what it
 *    calls): make the same change in the shader function of the same name. A new constant: add
 *    it to shaderConstants below. Then prove it: OPENXCOM3D_GPU_SHADOW=1 runs both renderers
 *    side by side and the log counts the rays and colours that differ (see FirstPersonViewGpu.cpp).
 *  - New data for the shader: a field in Frame (FirstPersonGpu.h), filled in
 *    FirstPersonViewGpuAccess::fillFrame; then here a uniform (setScene), a free number of a
 *    tile's sixteen (encodeTiles), a row of the colour tables (encodeTables), or a buffer of
 *    its own (the enum in State, start, build's sampler names).
 *  - A look the CPU renderer doesn't have (the card can afford more): a setting, a uniform for
 *    it, and a branch in the shader that leaves the CPU's path untouched when it is off, so
 *    the check against the CPU still holds for the default.
 *  - Another system's context: GpuContext::create and destroy (EGL on Linux, CGL on macOS).
 *
 * What can go wrong, and what happens then: no card, a software OpenGL, a missing function, a
 * shader the driver won't build, an OpenGL error while drawing: the log says which, castRays
 * returns false, and the view casts its rays on the CPU (for good, after a failure). A frame
 * beyond the shader's fixed limits (see draw) is the CPU's too, that frame only.
 */
#include "FirstPersonGpu.h"
#include "FirstPersonGpuGl.h"
#include "FirstPersonGpuShaders.h"
#include <cstdio>
#include <cstdlib>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>
#if defined(__linux__) || defined(__APPLE__)
#include <dlfcn.h>
#endif
#if defined(__linux__) && !defined(__ANDROID__)
#include <unistd.h>
#endif
#ifndef _WIN32
#include <pthread.h>
#endif
#include "../Engine/Logger.h"
#include "../Engine/Options.h"
#if !defined(__ANDROID__)
#include "../Engine/Screen.h"
#endif
#if defined(__APPLE__) && !defined(__NO_OPENGL)
#include "FirstPersonMacSurface.h"
#endif
#include "FirstPersonViewShared.h"

namespace OpenXcom
{

// ---- OpenGL, looked up at run time ----

namespace Gl
{
#define GL_DEFINE(result, name, arguments) result (GL_CALL *name) arguments = nullptr;
GL_FUNCTIONS(GL_DEFINE)
GL_OPTIONAL_FUNCTIONS(GL_DEFINE)
#undef GL_DEFINE
}

namespace
{
/// OPENXCOM3D_GPU_POISON (a test): the driver's own glTexImage2D, and the stand-in for it that fills a picture made without
/// contents with a loud checkerboard of bytes first. A driver may hand a new picture out with whatever its memory held (AMD's
/// on Linux), where others clear it (NVIDIA's): anything read before it is drawn then shows on any card.
decltype(Gl::TexImage2D) realTexImage2D = nullptr;
void GL_CALL poisonedTexImage2D(Gl::Enum target, Gl::Int level, Gl::Int internalFormat, Gl::Sizei width, Gl::Sizei height, Gl::Int border, Gl::Enum format,
	Gl::Enum type, const void *pixels)
{
	if (pixels || width <= 0 || height <= 0)
	{
		realTexImage2D(target, level, internalFormat, width, height, border, format, type, pixels);
		return;
	}
	const int channels = format == Gl::RGBA || format == Gl::RGBA_INTEGER || format == Gl::BGRA ? 4 : 1;
	const int size = type == Gl::UNSIGNED_BYTE || type == Gl::UNSIGNED_INT_8_8_8_8_REV ? 1 : type == Gl::UNSIGNED_SHORT ? 2 : 4;
	const size_t pixelBytes = (size_t)channels * size;
	std::vector<Uint8> poison((size_t)width * height * pixelBytes);
	for (Gl::Sizei y = 0; y < height; ++y)
		for (Gl::Sizei x = 0; x < width; ++x)
			std::fill_n(&poison[((size_t)y * width + x) * pixelBytes], pixelBytes, (Uint8)(((x / 2 + y / 2) & 1) ? 0xF0 : 0x2C));
	Gl::Int alignment = 4, rowLength = 0;
	Gl::GetIntegerv(Gl::UNPACK_ALIGNMENT, &alignment);
	Gl::GetIntegerv(Gl::UNPACK_ROW_LENGTH, &rowLength);
	Gl::PixelStorei(Gl::UNPACK_ALIGNMENT, 1);
	Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, 0);
	realTexImage2D(target, level, internalFormat, width, height, border, format, type, poison.data());
	Gl::PixelStorei(Gl::UNPACK_ALIGNMENT, alignment);
	Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, rowLength);
}
}

/**
 * Looks every OpenGL function up in the context's driver.
 * @return False if one is missing (the log says which).
 */
bool GpuContext::loadFunctions()
{
	bool all = true;
	// (Android: EGL may hand out only the extensions' functions; the rest are in the OpenGL ES library itself.)
#ifdef __ANDROID__
	void *const fallback = dlopen("libGLESv3.so", RTLD_NOW | RTLD_LOCAL);
#define GL_FALLBACK(name) if (!Gl::name && fallback) Gl::name = (decltype(Gl::name))dlsym(fallback, "gl" #name);
#else
#define GL_FALLBACK(name)
#endif
#define OXC_GL_LOAD(result, name, arguments) \
	Gl::name = (decltype(Gl::name))_getProcAddress("gl" #name); \
	GL_FALLBACK(name) \
	if (!Gl::name) { Log(LOG_WARNING) << "OpenXcom3D GPU: the driver has no gl" #name; all = false; }
	GL_FUNCTIONS(OXC_GL_LOAD)
#undef OXC_GL_LOAD
	// (The ones it can do without: null where the driver has none, and nobody is told.)
#define GL_LOAD_OPTIONAL(result, name, arguments) \
	Gl::name = (decltype(Gl::name))_getProcAddress("gl" #name); \
	GL_FALLBACK(name)
	GL_OPTIONAL_FUNCTIONS(GL_LOAD_OPTIONAL)
#undef GL_LOAD_OPTIONAL
#undef GL_FALLBACK
	// (OPENXCOM3D_GPU_POISON: see poisonedTexImage2D)
	static const bool poison = getenv("OPENXCOM3D_GPU_POISON") != nullptr;
	if (poison && Gl::TexImage2D && Gl::TexImage2D != poisonedTexImage2D)
	{
		realTexImage2D = Gl::TexImage2D;
		Gl::TexImage2D = poisonedTexImage2D;
		Log(LOG_INFO) << "OpenXcom3D GPU: every picture made filled with a checkerboard first (OPENXCOM3D_GPU_POISON)";
	}
	return all;
}

#if defined(__linux__)

#ifndef __ANDROID__
namespace
{
/// The card opened on a display of its own, not in the game window's share group (see FirstPersonGpu::State::settleCompiler):
/// the compiler is the screen's, and the window's screen was made with the other one; or ACO judged by the self-check for the
/// first time, so a card opened again leaves nothing behind in the window's share group. (The renderer's thread, as it opens.)
bool ownDisplayWanted = false;
}
#endif

/**
 * Opens a hidden OpenGL 3.3 context through EGL, with no window and no X server: on the
 * machine's graphics devices as EGL lists them (EGL_EXT_device_enumeration), the one asked for
 * by number; where EGL can't list them, on its default display.
 * Android (a Quest headset): EGL's default display, which is the headset's own graphics chip, and
 * OpenGL ES 3.2, the only kind it has; the context is the renderer's own, beside the app's.
 * (OPENXCOM3D_GPU_DEFAULT_DISPLAY: that same way on a desktop, no device asked for by number, to try it.)
 */
bool GpuContext::create(int device, bool es)
{
#ifdef __ANDROID__
	if (device > 0)
	{
		return false; // no such device: EGL's default display is the one there is
	}
	const bool defaultDisplay = true;
	const char *const libraryName = "libEGL.so";
	es = true;
#else
	const bool defaultDisplay = getenv("OPENXCOM3D_GPU_DEFAULT_DISPLAY") != nullptr;
	const char *const libraryName = "libEGL.so.1";
	// The game's window draws through EGL (its OpenGL output; SDL's offscreen driver, Wayland, X11 with EGL): the context
	// goes on that window's display, in its share group, so the window can show the frames it finishes without their
	// coming back (see FirstPersonGpu::noteWindowContext, presentAtFlipOpenGl). The card is then the window's.
	const FirstPersonGpu::WindowContext window = es || ownDisplayWanted ? FirstPersonGpu::WindowContext() : FirstPersonGpu::windowContext();
#endif
	// EGL's own types and constants (its values), kept local: nothing else needs them.
	typedef void *(*GetDisplay)(void *);
	typedef unsigned (*Initialize)(void *, int *, int *);
	typedef unsigned (*BindApi)(unsigned);
	typedef unsigned (*ChooseConfig)(void *, const int *, void **, int, int *);
	typedef void *(*CreateContext)(void *, void *, void *, const int *);
	typedef void *(*CreatePbuffer)(void *, void *, const int *);
	typedef unsigned (*MakeCurrent)(void *, void *, void *, void *);
	typedef const char *(*QueryString)(void *, int);
	typedef int (*GetError)();
	typedef unsigned (*QueryDevices)(int, void **, int *);
	typedef void *(*GetPlatformDisplay)(unsigned, void *, const int *);
	typedef const char *(*QueryDeviceString)(void *, int);
	const int EglExtensions = 0x3055, EglNone = 0x3038, EglSurfaceType = 0x3033, EglPbufferBit = 1, EglRenderableType = 0x3040, EglOpenGlBit = 8;
	const int EglContextMajor = 0x3098, EglContextMinor = 0x30FB, EglProfileMask = 0x30FD, EglCoreProfile = 1, EglWidth = 0x3057, EglHeight = 0x3056;
	const unsigned EglOpenGlApi = 0x30A2, EglOpenGlEsApi = 0x30A0, EglPlatformDevice = 0x313F;
	const int EglOpenGlEs3Bit = 0x40;
	const int EglDrmDeviceFile = 0x3233;

	_library = dlopen(libraryName, RTLD_NOW | RTLD_LOCAL);
	if (!_library)
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: no " << libraryName << " on this machine";
		return false;
	}
	auto symbol = [this](const char *name) { return dlsym(_library, name); };
	const auto getDisplay = (GetDisplay)symbol("eglGetDisplay");
	const auto initialize = (Initialize)symbol("eglInitialize");
	const auto bindApi = (BindApi)symbol("eglBindAPI");
	const auto chooseConfig = (ChooseConfig)symbol("eglChooseConfig");
	const auto createContext = (CreateContext)symbol("eglCreateContext");
	const auto createPbuffer = (CreatePbuffer)symbol("eglCreatePbufferSurface");
	const auto makeCurrent = (MakeCurrent)symbol("eglMakeCurrent");
	const auto queryString = (QueryString)symbol("eglQueryString");
	const auto getError = (GetError)symbol("eglGetError");
	_getProcAddress = (void *(*)(const char *))symbol("eglGetProcAddress");
#ifndef __ANDROID__
	// (Only where the window is on the card the renderer would take on its own, EGL's first device: a laptop's window on its
	// built-in chip leaves the renderer on the fast one, its frames coming back to be shown, as before.)
	bool windowsCard = window.context != nullptr;
	if (windowsCard && queryString && _getProcAddress)
	{
		const char *const listed = queryString(nullptr, EglExtensions);
		typedef unsigned (*QueryDisplayAttrib)(void *, int, intptr_t *);
		const auto queryDevices = (QueryDevices)_getProcAddress("eglQueryDevicesEXT");
		const auto queryDisplayAttrib = (QueryDisplayAttrib)_getProcAddress("eglQueryDisplayAttribEXT");
		void *devices[16];
		int count = 0;
		if (listed && std::strstr(listed, "EGL_EXT_device_enumeration") && queryDevices && queryDevices(16, devices, &count) && count > 1)
		{
			intptr_t windowDevice = 0;
			windowsCard = queryDisplayAttrib && queryDisplayAttrib(window.display, 0x322C, &windowDevice) && (void *)windowDevice == devices[0]; // (EGL_DEVICE_EXT)
			if (!windowsCard)
			{
				Log(LOG_INFO) << "OpenXcom3D GPU: the game window is on another graphics device than EGL's first: the renderer on that one, its frames come back to be shown";
			}
		}
	}
	if (windowsCard && device <= 0 && getDisplay && initialize && bindApi && chooseConfig && createContext && makeCurrent)
	{
		int major = 0, minor = 0;
		const int configById[] = { 0x3028, window.config, 0x3038 }; // (EGL_CONFIG_ID: the window's own)
		void *config = nullptr;
		int configCount = 0;
		const int coreWanted[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 }; // (3.3, core)
		if (initialize(window.display, &major, &minor) && bindApi(0x30A2) && chooseConfig(window.display, configById, &config, 1, &configCount) && configCount == 1)
		{
			_context = createContext(window.display, config, window.context, coreWanted);
		}
		if (_context && makeCurrent(window.display, nullptr, nullptr, _context))
		{
			_display = window.display;
			_borrowedDisplay = true;
			_shared = true;
			_es = false;
			if (!loadFunctions()) return false;
			const std::string version = (const char *)Gl::GetString(Gl::VERSION);
			_name = std::string((const char *)Gl::GetString(Gl::RENDERER)) + " (OpenGL " + version + ", the game window's)";
			Log(LOG_INFO) << "OpenXcom3D GPU: in the game window's share group: its frames are shown from the card";
			return true;
		}
		Log(LOG_INFO) << "OpenXcom3D GPU: the game window's context would not share its textures (EGL error " << std::hex << getError() << "): a context of its own";
		_context = nullptr;
	}
#endif
	if (!getDisplay || !initialize || !bindApi || !chooseConfig || !createContext || !createPbuffer || !makeCurrent || !queryString || !getError || !_getProcAddress)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: " << libraryName << " lacks a function";
		return false;
	}

	// The machine's graphics devices, where EGL lists them: the one asked for.
	const char *clientExtensions = queryString(nullptr, EglExtensions);
	const std::string extensions = clientExtensions ? clientExtensions : "";
	if (!defaultDisplay && extensions.find("EGL_EXT_device_enumeration") != std::string::npos && extensions.find("EGL_EXT_platform_device") != std::string::npos)
	{
		const auto queryDevices = (QueryDevices)_getProcAddress("eglQueryDevicesEXT");
		const auto getPlatformDisplay = (GetPlatformDisplay)_getProcAddress("eglGetPlatformDisplayEXT");
		const auto queryDeviceString = (QueryDeviceString)_getProcAddress("eglQueryDeviceStringEXT");
		void *devices[16];
		int count = 0;
		if (queryDevices && getPlatformDisplay && queryDevices(16, devices, &count) && count > 0)
		{
			for (int index = 0; index < count; ++index)
			{
				const char *file = queryDeviceString ? queryDeviceString(devices[index], EglDrmDeviceFile) : nullptr;
				Log(LOG_INFO) << "OpenXcom3D GPU: device " << index << (file ? std::string(" ") + file : std::string(" (no file)"));
			}
			if (device >= count)
			{
				return false; // no such device
			}
			_display = getPlatformDisplay(EglPlatformDevice, devices[std::max(device, 0)], nullptr);
		}
	}
	if (!_display && device > 0 && !defaultDisplay)
	{
		return false; // EGL can't list devices: only its default one
	}
	if (!_display)
	{
		_display = getDisplay(nullptr);
	}
	int major = 0, minor = 0;
	if (!_display || !initialize(_display, &major, &minor) || !bindApi(es ? EglOpenGlEsApi : EglOpenGlApi))
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: EGL would not start (error " << std::hex << getError() << ")";
		return false;
	}

	// A context with no window: on no surface at all where the driver allows, else on a 1x1 off-screen one.
	const int configWanted[] = { EglSurfaceType, EglPbufferBit, EglRenderableType, es ? EglOpenGlEs3Bit : EglOpenGlBit, EglNone };
	void *config = nullptr;
	int configCount = 0;
	if (!chooseConfig(_display, configWanted, &config, 1, &configCount) || configCount < 1)
	{
		config = nullptr; // no config: fine with EGL_KHR_no_config_context, and the surfaceless way below
	}
	// (OpenGL ES 3.2: the first with buffer textures, which hold the world for the shader.)
	const int contextWanted[] = { EglContextMajor, 3, EglContextMinor, 3, EglProfileMask, EglCoreProfile, EglNone };
	const int esContextWanted[] = { EglContextMajor, 3, EglContextMinor, 2, EglNone };
#ifdef __ANDROID__
	// In the share group the VR shell's context joins too (see FirstPersonGpu::shareContext), so the headset's display
	// takes the eyes' pictures as textures; a driver that won't share leaves the context on its own, as elsewhere.
	if (void *const shareWith = FirstPersonGpu::shareContext())
	{
		_context = createContext(_display, config, shareWith, esContextWanted);
		_shared = _context != nullptr;
		if (!_shared) Log(LOG_INFO) << "OpenXcom3D GPU: the context would not share its textures (EGL error " << std::hex << getError() << "): on its own";
	}
#endif
	if (!_context) _context = createContext(_display, config, nullptr, es ? esContextWanted : contextWanted);
	if (!_context)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: no " << (es ? "OpenGL ES 3.2" : "OpenGL 3.3") << " context (EGL error " << std::hex << getError() << ")";
		return false;
	}
	_es = es;
	if (!makeCurrent(_display, nullptr, nullptr, _context))
	{
		const int surfaceWanted[] = { EglWidth, 1, EglHeight, 1, EglNone };
		_surface = config ? createPbuffer(_display, config, surfaceWanted) : nullptr;
		if (!_surface || !makeCurrent(_display, _surface, _surface, _context))
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: the context can't be used without a window (EGL error " << std::hex << getError() << ")";
			return false;
		}
	}
	if (!loadFunctions())
	{
		return false;
	}
	const std::string version = (const char *)Gl::GetString(Gl::VERSION); // (an ES context's says "OpenGL ES" itself)
	_name = std::string((const char *)Gl::GetString(Gl::RENDERER)) + " (" + (es ? "" : "OpenGL ") + version + ")";
	return true;
}

bool GpuContext::software() const
{
	for (const char *name : { "llvmpipe", "softpipe", "SwiftShader", "swrast", "Software" })
	{
		if (_name.find(name) != std::string::npos) return true;
	}
	return false;
}

/**
 * Closes the context and EGL's connection to the device.
 */
void GpuContext::destroy()
{
	if (!_library)
	{
		return;
	}
	typedef unsigned (*MakeCurrent)(void *, void *, void *, void *);
	typedef unsigned (*Destroy)(void *, void *);
	typedef unsigned (*Terminate)(void *);
	const auto makeCurrent = (MakeCurrent)dlsym(_library, "eglMakeCurrent");
	const auto destroyContext = (Destroy)dlsym(_library, "eglDestroyContext");
	const auto destroySurface = (Destroy)dlsym(_library, "eglDestroySurface");
	const auto terminate = (Terminate)dlsym(_library, "eglTerminate");
	if (_display)
	{
		if (makeCurrent) makeCurrent(_display, nullptr, nullptr, nullptr);
		if (_surface && destroySurface) destroySurface(_display, _surface);
		if (_context && destroyContext) destroyContext(_display, _context);
		if (terminate && !_borrowedDisplay) terminate(_display); // (the window's is SDL's)
	}
	_display = _context = _surface = nullptr;
	_borrowedDisplay = _shared = false; // (opened again, it may be on a display of its own: see FirstPersonGpu::State::settleCompiler)
	// The library stays loaded: drivers leave threads and handlers behind that outlive a dlclose.
	_library = nullptr;
}

#elif defined(__APPLE__)

namespace
{
/// macOS's OpenGL framework, once opened (its functions are looked up in it by name).
void *appleOpenGl = nullptr;
void *appleFunction(const char *name)
{
	return dlsym(appleOpenGl, name);
}
}

/**
 * Opens a hidden OpenGL context on macOS through CGL (the OpenGL framework, opened at run
 * time): a core profile (4.1 on every Mac of the last ten years; ours asks for 3.3's features
 * only), hardware-accelerated, with no window and no view: the rays are drawn into our own
 * textures. macOS has one renderer to offer us, the system's: device 0.
 */
bool GpuContext::create(int device, bool es)
{
	if (device > 0 || es) // (OpenGL ES: through EGL only)
	{
		return false; // no such device
	}
	// CGL's own types and constants (its values), kept local.
	typedef int (*ChoosePixelFormat)(const int *, void **, int *);
	typedef int (*DestroyPixelFormat)(void *);
	typedef int (*CreateContext)(void *, void *, void **);
	typedef int (*SetCurrentContext)(void *);
	const int PfaAccelerated = 73, PfaAllowOfflineRenderers = 96, PfaOpenGlProfile = 99, PfaColorSize = 8;
	const int ProfileGl4Core = 0x4100, ProfileGl3Core = 0x3200;

	_library = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_NOW | RTLD_LOCAL);
	if (!_library)
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: no OpenGL framework on this Mac";
		return false;
	}
	appleOpenGl = _library;
	_getProcAddress = appleFunction;
	const auto choosePixelFormat = (ChoosePixelFormat)dlsym(_library, "CGLChoosePixelFormat");
	const auto destroyPixelFormat = (DestroyPixelFormat)dlsym(_library, "CGLDestroyPixelFormat");
	const auto createContext = (CreateContext)dlsym(_library, "CGLCreateContext");
	const auto setCurrentContext = (SetCurrentContext)dlsym(_library, "CGLSetCurrentContext");
	if (!choosePixelFormat || !destroyPixelFormat || !createContext || !setCurrentContext)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: the OpenGL framework lacks a CGL function";
		return false;
	}
	// The newest core profile the Mac has (4.1, else 3.2), on its graphics chip.
	void *pixelFormat = nullptr;
	int formatCount = 0, error = 0;
	for (const int profile : { ProfileGl4Core, ProfileGl3Core })
	{
		const int wanted[] = { PfaOpenGlProfile, profile, PfaAccelerated, PfaAllowOfflineRenderers, PfaColorSize, 24, 0 };
		error = choosePixelFormat(wanted, &pixelFormat, &formatCount);
		if (!error && pixelFormat)
		{
			break;
		}
		pixelFormat = nullptr;
	}
	if (!pixelFormat)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: no OpenGL core profile on this Mac (CGL error " << error << ")";
		return false;
	}
	error = createContext(pixelFormat, nullptr, &_context);
	destroyPixelFormat(pixelFormat);
	if (error || !_context || setCurrentContext(_context))
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: no OpenGL context on this Mac (CGL error " << error << ")";
		return false;
	}
	if (!loadFunctions())
	{
		return false;
	}
	_name = std::string((const char *)Gl::GetString(Gl::RENDERER)) + " (OpenGL " + (const char *)Gl::GetString(Gl::VERSION) + ")";
	return true;
}

/**
 * Closes the context.
 */
void GpuContext::destroy()
{
	if (!_library)
	{
		return;
	}
	typedef int (*SetCurrentContext)(void *);
	typedef int (*DestroyContext)(void *);
	const auto setCurrentContext = (SetCurrentContext)dlsym(_library, "CGLSetCurrentContext");
	const auto destroyContext = (DestroyContext)dlsym(_library, "CGLDestroyContext");
	if (setCurrentContext) setCurrentContext(nullptr);
	if (_context && destroyContext) destroyContext(_context);
	_context = nullptr;
	_library = nullptr; // (the framework stays loaded)
}

bool GpuContext::software() const
{
	return _name.find("Software") != std::string::npos;
}

#elif !defined(_WIN32) // (Windows: FirstPersonGpuWindows.cpp)

/// Not on this system: the CPU renderer draws.
bool GpuContext::create(int, bool)
{
	Log(LOG_INFO) << "OpenXcom3D GPU: not on this system";
	return false;
}

void GpuContext::destroy()
{
}

bool GpuContext::software() const
{
	return false;
}

#endif

// ---- The shaders (FirstPersonGpuShaders.h), and the numbers they share with the C++ ----

namespace
{

const int ModelVoxels = 24 * 16 * 16; // a model's colours, a byte each
const int MaskRows = 24 * 16;         // a bit mask's rows, sixteen bits each
const int ModelMasks = 4;             // a model's masks: glass, look-only glass, holes in the art, lights
const int ModelSideBytes = 1024;      // a model's colours for the faces the art never shows: plan, east, south
const int MaxSwings = 16;             // the doors swinging at once the shader takes
const int TileUints = 16;             // a tile's numbers (four texels of four)
const int LightMapSide = 256;         // the lights' shadow maps: a face's texels each way (see updateLightMaps)
const int LightMapMostRows = 40;      // ... rows at most: every light a frame can have (16 lamps, 16 coloured lights, 8 flares)
const int LightMapShape = 6;          // ... a tile's numbers that tell its shape (see updateLightMaps)
const float LampMapReach = 120.0f;    // ... a lamp's reach (the shader's LampReach)
const float LightMapDepth = 1024.0f;  // ... the distance (voxels) their depth's 1 stands for: farther than any light reaches
const int TableRows = 32 + FirstPersonView::DarkFadeSteps;             // the rows of 256 bytes in the colour tables (see encodeTables)
const int UfoTableRows = 14;          // ... and for each UFO after them: its two tints and twelve soft tints
const size_t BlendBytes = 768 + 32768; // RGB palette and 32³ lookup cube, stored after the tint rows
const int BufferCount = 15;
/// The voxel bodies' cubes kept on the card (see State::drawBodies): at most this many, a texel each; then they are begun anew.
const size_t BodyTexelsMost = 6u << 20;

/// A number as GLSL reads a float (always with a decimal point or an exponent).
std::string glslFloat(double value)
{
	char text[40];
	snprintf(text, sizeof(text), "%.9g", value);
	std::string result = text;
	if (result.find_first_of(".e") == std::string::npos) result += ".0";
	return result;
}

/// How far before the first surface a pixel's ray starts its walk, voxels (see drawFirstSurfaces): within this the walk
/// crosses into the surface's voxel as it would have from the eye, whichever face it is; and a surface the pass placed a
/// little too far (its depth told between pixels' middles, the card's rounding) is still met.
const double FirstSurfaceMargin = 1.5;

/**
 * The constants of FirstPersonViewShared.h the shaders use, written out as GLSL: one place for
 * each number, the C++.
 */
std::string shaderConstants()
{
	std::string text;
	auto number = [&](const char *name, double value) { text += std::string("const float ") + name + " = " + glslFloat(value) + ";\n"; };
	auto whole = [&](const char *name, int value) { text += std::string("const int ") + name + " = " + std::to_string(value) + ";\n"; };
	number("ZScale", ZScale);
	number("FirstSurfaceMargin", FirstSurfaceMargin);
	number("StarCellsARadian", StarCellsARadian);
	number("SeeThroughCropOpacity", SeeThroughCropOpacity);
	number("DistanceShadeVoxels", DistanceShadeVoxels);
	number("DistanceShadeReachParts", DistanceShadeReachParts);
	number("GroundTop", GroundTop);
	number("WaveShades", WaveShades);
	number("FoamFrom", FoamFrom);
	number("DeepFrom", DeepFrom);
	number("OrbitEarthEdge", OrbitEarthEdge);
	number("OrbitAirGlow", OrbitAirGlow);
	number("MoonEarthCos", MoonEarthCos);
	number("MoonEarthSin", MoonEarthSin);
	number("CloudDeckMottle", CloudDeckMottle);
	number("MetalShine", MetalShine);
	number("MetalSun", MetalSun);
	number("MetalRim", MetalRim);
	number("MetalLamp", MetalLamp);
	number("MetalBrightest", MetalBrightest);
	number("MetalRoom", MetalRoom);
	number("MetalMirror", MetalMirror);
	number("DarkOverflowFrom", DarkOverflowFrom);
	number("DarkOverflowTo", DarkOverflowTo);
	whole("DarkFadeSteps", FirstPersonView::DarkFadeSteps);
	whole("WallPaintWhole", WallPaintWhole);
	whole("CraftAcrossReach", CraftAcrossReach);
	whole("CraftCabinDepth", CraftCabinDepth);
	whole("MirrorUnitNumbers", MirrorUnitNumbers);
	whole("SpriteBufferSize", SpriteBufferSize);
	number("SpritePixelX", SpritePixelX);
	number("UnseenFogDarkening", UnseenFogDarkening);
	number("UnseenFogFromMax", UnseenFogFromMax);
	number("UnseenFogNormal", UnseenFogNormal);
	number("UnseenFogLight", UnseenFogLight);
	number("UnexploredMistFrom", UnexploredMistFrom);
	number("UnexploredMistTo", UnexploredMistTo);
	number("UnexploredMistMax", UnexploredMistMax);
	number("FlareReach", FlareReach);
	number("AimLightReach", AimLightReach);
	number("LightMapDepth", LightMapDepth);
	number("AimLightPower", AimLightPower);
	number("CursorLightCore", CursorLightCore);
	number("CursorLightReach", CursorLightReach);
	number("CursorLightPower", CursorLightPower);
	number("CursorLightLeast", CursorLightLeast);
	whole("AnimatedNearShades", AnimatedNearShades);
	number("UfoInsideTint", UfoInsideTint);
	number("UfoInsideTintNight", UfoInsideTintNight);
	whole("HazeSteps", FirstPersonView::SceneColors::HazeSteps);
	whole("WaveSineSteps", WaveSineSteps);
	whole("RockMottleShades", RockMottleShades);
	whole("WaterDarkestShade", WaterDarkestShade);
	whole("DarkCeilingShade", DarkCeilingShade);
	text += "const vec3 MoonEarthDirection = vec3(" + glslFloat(MoonEarthDirection[0]) + ", " + glslFloat(MoonEarthDirection[1]) + ", " + glslFloat(MoonEarthDirection[2]) + ");\n";
	// The wave trains: each one's share of the height and where it flattens out.
	text += "const float WaveTrains[9] = float[9](";
	for (int train = 0; train < 3; ++train)
	{
		text += glslFloat(WaveTrains[train].share) + ", " + glslFloat(WaveTrains[train].fadeFrom) + ", " + glslFloat(WaveTrains[train].fadeTo) + (train < 2 ? ", " : ");\n");
	}
	return text;
}

/// Milliseconds since a moment.
double millisecondsSince(std::chrono::steady_clock::time_point start)
{
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

}

// ---- The renderer's state, all of it used only on its own thread ----

namespace
{

/**
 * The renderer's thread, with a stack as big as a program's first thread has (16 MB). A
 * graphics driver builds our shader on it, and a thread's usual stack is small (macOS gives
 * every thread but the first half a megabyte): too little there would crash the game, not just
 * fail.
 */
class RenderThread
{
public:
	/// Starts it. False if the system won't.
	template <typename Owner> bool start(Owner *owner, void (Owner::*loop)())
	{
		struct Entry { Owner *owner; void (Owner::*loop)(); };
		Entry *entry = new Entry { owner, loop };
#ifndef _WIN32
		pthread_attr_t attributes;
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, 16u << 20);
		_started = pthread_create(&_thread, &attributes, [](void *given) -> void * {
			Entry *mine = (Entry *)given;
			(mine->owner->*(mine->loop))();
			delete mine;
			return nullptr;
		}, entry) == 0;
		pthread_attr_destroy(&attributes);
		if (!_started) delete entry;
#else
		_thread = std::thread([entry] { (entry->owner->*(entry->loop))(); delete entry; });
		_started = true;
#endif
		return _started;
	}
	/// Waits for it to end.
	void join()
	{
		if (!_started) return;
		_started = false;
#ifndef _WIN32
		pthread_join(_thread, nullptr);
#else
		_thread.join();
#endif
	}
private:
#ifndef _WIN32
	pthread_t _thread;
#else
	std::thread _thread;
#endif
	bool _started = false;
};

}

namespace
{

/// The stages a picture goes through on the card, each timed on its own with OPENXCOM3D_GPU_STAGES (see StageClock).
enum Stage
{
	StageWorldSent,    // the tiles, tables and scene made ready and sent (see State::draw)
	StageRays,         // the rays cast (several a pixel and their resolve too)
	StageFoveaFill,    // setting "VR foveation": the rays' pictures made whole
	StageEffectsSent,  // the units and effects' primitives, sprites and bins sent
	StageEffects,      // ... drawn (both goes of a frame with outlines)
	StageBloom,        // the bloom's eleven little passes
	StageWash,         // the screen wash
	StageReadBack,     // anything read back after them: the pointer's patch of notes, the pictures (this is where our thread waits for the card)
	StageDepthFetched, // the whole depth read back for a mark the CPU draws last (see FirstPersonGpu::readEffectsDepth)
	StageDepthAsked,   // ... or one pixel of it (see FirstPersonGpu::readEffectsDepthAt)
	StageEyeSent,      // VR: an eye's marks and weapon sent
	StageEyeFinish,    // ... and the eye finished
	StagePresent,      // the flat view's frame put together (and read back)
	StageFence,        // VR: a pair's fence made and the card told to get on with it
	StageFirstSurfaces, // the first surfaces drawn, for the rays to start at (see drawFirstSurfaces)
	StageWalkPass,     // the walk pass (see walkFirst)
	StageLightPass,    // the light pass (see lightFirst)
	StageLampPass,     // ... and the lamp pass
	StageLightMaps,    // the lights' shadow maps made (see updateLightMaps)
	StageMirrorPass,   // the mirror pass (see castRays)
	StageCount
};
const char *const StageNames[StageCount] = { "the world sent", "rays", "fovea fill", "primitives sent", "units and effects", "bloom", "wash", "read back", "depth fetched for a mark", "depth asked at a spot",
	"an eye's marks and weapon sent", "eye finish", "frame put together", "pair's fence", "first surfaces", "walk pass", "light pass", "lamp pass", "light maps", "mirror pass" };

/**
 * Where a picture's time goes on the card, stage by stage, for the log (OPENXCOM3D_GPU_STAGES; on Android from the
 * profile folder's environment.txt). Each stage is timed two ways. On the renderer's thread: how long its OpenGL calls
 * took to come back, which is where a call that waits for the card shows (a read-back, an upload into a picture the
 * card still uses). And on the card's own clock, where it has one (OpenGL's timers; OpenGL ES with
 * GL_EXT_disjoint_timer_query): how long the card worked on what the stage drew, asked for without waiting and read
 * when it is known, some frames later. A tile-based chip (a headset's) draws a pass when it is flushed, not when it is
 * issued, so only the card's clock says what each pass costs there.
 * OPENXCOM3D_GPU_STAGES=wait: the card is also waited for (glFinish) at each stage's end, so the thread's own time for a
 * stage holds all the card's work for it, on a chip without timers too; the frame is slower for it, the stages' shares
 * stay true.
 * The sums are kept by the picture's size (an eye's, the flat view's, a small camera's) and written every StageLogSeconds.
 * Nothing is done, asked or logged without the variable.
 */
class StageClock
{
public:
	/// Reads the variable and, when it is set, makes the card's timers and says what will be measured. Call with the context current.
	void start(bool es)
	{
		const char *const asked = getenv("OPENXCOM3D_GPU_STAGES");
		_mode = !asked || !strcmp(asked, "0") ? 0 : !strcmp(asked, "wait") ? 2 : 1;
		if (!_mode)
		{
			return;
		}
		_es = es;
		// (OpenGL ES lists its extensions in one string; OpenGL 3.3 has the timers itself.)
		const char *const extensions = es ? (const char *)Gl::GetString(Gl::EXTENSIONS) : nullptr;
		_cardTimers = Gl::GenQueries && Gl::BeginQuery && Gl::EndQuery && Gl::GetQueryObjectuiv && (!es || (extensions && strstr(extensions, "GL_EXT_disjoint_timer_query")));
		if (_cardTimers)
		{
			Gl::UInt queries[TimerCount] = {};
			Gl::GenQueries(TimerCount, queries);
			for (int timer = 0; timer < TimerCount; ++timer) _timers[timer].query = queries[timer];
		}
		_lastLog = std::chrono::steady_clock::now();
		Log(LOG_INFO) << "OpenXcom3D GPU: stage times in the log every " << StageLogSeconds << " s: on the renderer's thread" << (_mode == 2 ? ", the card waited for after each stage" : "")
			<< (_cardTimers ? ", and on the card's own clock" : "; the card has no timers of its own (OPENXCOM3D_GPU_STAGES=wait puts its work into the thread's times)");
		// What the chip offers for the next steps (a headset's log is the only place to learn it): each named extension it has.
		if (extensions)
		{
			std::string offered;
			for (const char *name : { "GL_EXT_disjoint_timer_query", "GL_QCOM_texture_foveated", "GL_QCOM_texture_foveated2", "GL_QCOM_texture_foveated_subsampled_layout",
				"GL_QCOM_shading_rate", "GL_EXT_fragment_shading_rate", "GL_QCOM_tiled_rendering", "GL_EXT_shader_framebuffer_fetch", "GL_EXT_buffer_storage", "GL_OVR_multiview2",
				"GL_EXT_color_buffer_float", "GL_EXT_color_buffer_half_float" })
			{
				// (A whole name: "GL_QCOM_texture_foveated" is also the start of two others.)
				const size_t length = strlen(name);
				for (const char *found = strstr(extensions, name); found; found = strstr(found + 1, name))
				{
					if (found[length] == ' ' || found[length] == 0)
					{
						offered += std::string(offered.empty() ? "" : ", ") + name;
						break;
					}
				}
			}
			Log(LOG_INFO) << "OpenXcom3D GPU: of the extensions the next steps could use, this chip has: " << (offered.empty() ? "none" : offered);
		}
	}
	/// Whether anything is measured.
	bool on() const { return _mode != 0; }
	/// The picture the stages from here on belong to; `counted`: a new picture of that size begins (the rays' job), not a later job on the same one.
	void picture(int width, int height, bool counted)
	{
		if (!_mode)
		{
			return;
		}
		end();
		_sums = &_bySize[{ width, height }];
		if (counted)
		{
			++_sums->pictures;
			collect();
			report();
		}
	}
	/// Notes how much a picture's units and effects hold (the time they take follows it): its primitives, and the entries
	/// of its bins' lists (a primitive is in the list of every bin of the screen it may touch).
	void holds(size_t primitives, size_t binEntries)
	{
		if (_mode && _sums)
		{
			_sums->primitives += (double)primitives;
			_sums->binEntries += (double)binEntries;
		}
	}
	/// Begins a stage (ending the one before, if it is still open).
	void begin(Stage stage)
	{
		if (!_mode || !_sums)
		{
			return;
		}
		end();
		_stage = stage;
		// (Only a stage that draws: one that sends or reads back gives the card nothing to time.)
		const bool draws = stage == StageRays || stage == StageFoveaFill || stage == StageEffects || stage == StageBloom || stage == StageWash || stage == StageEyeFinish
			|| stage == StagePresent || stage == StageFirstSurfaces || stage == StageWalkPass || stage == StageLightPass || stage == StageLampPass || stage == StageLightMaps || stage == StageMirrorPass;
		if (_cardTimers && draws)
		{
			// A timer that isn't waiting to be read, if there is one (else this stage's work on the card goes untimed, once).
			for (int timer = 0; timer < TimerCount; ++timer)
			{
				if (_timers[timer].busy) continue;
				_timers[timer].sums = _sums;
				_timers[timer].stage = stage;
				Gl::BeginQuery(Gl::TIME_ELAPSED, _timers[timer].query);
				_open = timer;
				break;
			}
		}
		_stageStart = std::chrono::steady_clock::now();
	}
	/// Ends the stage that is open, if any.
	void end()
	{
		if (_stage < 0)
		{
			return;
		}
		if (_open >= 0)
		{
			Gl::EndQuery(Gl::TIME_ELAPSED);
			_timers[_open].busy = true;
			_open = -1;
		}
		if (_mode == 2) Gl::Finish();
		_sums->thread[_stage] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - _stageStart).count();
		++_sums->entered[_stage];
		_stage = -1;
	}

private:
	static const int TimerCount = 96;      // the card's timers: a picture uses up to ten, and each is read some frames later
	static const int StageLogSeconds = 5;
	struct Sums
	{
		int pictures = 0;                  // the pictures begun (see picture)
		double thread[StageCount] = {};    // each stage's time on the renderer's thread, ms, summed
		int entered[StageCount] = {};      // ... and how many times it ran
		double card[StageCount] = {};      // each stage's time on the card's clock, ms, summed over those read
		int cardTimed[StageCount] = {};    // ... and how many were
		double primitives = 0.0, binEntries = 0.0; // what the units and effects held, summed (see holds)
	};
	struct Timer
	{
		Gl::UInt query = 0;
		Sums *sums = nullptr;              // whose stage it times (a map's entry: it stays where it is)
		int stage = 0;
		bool busy = false;                 // ended, not read yet
	};
	int _mode = 0;                         // 0 off, 1 timed, 2 timed and the card waited for after each stage
	bool _es = false, _cardTimers = false;
	std::map<std::array<int, 2>, Sums> _bySize;
	Sums *_sums = nullptr;                 // the picture the stages belong to now
	int _stage = -1, _open = -1;           // the stage that is open (-1: none), and its timer on the card (-1: none)
	std::chrono::steady_clock::time_point _stageStart, _lastLog;
	Timer _timers[TimerCount];
	int _disturbed = 0;                    // timers dropped since the last log: the chip said its clock was disturbed

	/// Reads the card's timers that are known by now. One the chip says was disturbed (OpenGL ES: its clock stopped or
	/// jumped, a change of power level) is dropped.
	void collect()
	{
		if (!_cardTimers)
		{
			return;
		}
		Gl::Int disjoint = 0;
		if (_es) Gl::GetIntegerv(Gl::GPU_DISJOINT, &disjoint); // (asking clears it)
		for (Timer &timer : _timers)
		{
			if (!timer.busy) continue;
			Gl::UInt available = 0;
			Gl::GetQueryObjectuiv(timer.query, Gl::QUERY_RESULT_AVAILABLE, &available);
			if (!available) continue;
			Gl::UInt nanoseconds = 0;
			Gl::GetQueryObjectuiv(timer.query, Gl::QUERY_RESULT, &nanoseconds);
			timer.busy = false;
			if (disjoint)
			{
				++_disturbed;
				continue;
			}
			timer.sums->card[timer.stage] += nanoseconds / 1.0e6;
			++timer.sums->cardTimed[timer.stage];
		}
	}
	/// Every StageLogSeconds: a line for each size of picture drawn since the last, each stage's time a picture (a stage
	/// that ran for only some of them is spread over all, and says for how many it ran), and the sums begun anew.
	void report()
	{
		const auto now = std::chrono::steady_clock::now();
		if (std::chrono::duration<double>(now - _lastLog).count() < StageLogSeconds)
		{
			return;
		}
		_lastLog = now;
		for (auto &entry : _bySize)
		{
			Sums &sums = entry.second;
			if (sums.pictures == 0) continue;
			std::ostringstream line;
			line.setf(std::ios::fixed);
			line.precision(2);
			double threadTotal = 0.0, cardTotal = 0.0;
			for (int stage = 0; stage < StageCount; ++stage)
			{
				if (!sums.entered[stage]) continue;
				const double threadEach = sums.thread[stage] / sums.pictures;
				threadTotal += threadEach;
				line << "; " << StageNames[stage] << " " << threadEach;
				if (sums.cardTimed[stage])
				{
					const double cardEach = sums.card[stage] / sums.cardTimed[stage] * sums.entered[stage] / sums.pictures;
					cardTotal += cardEach;
					line << " / " << cardEach;
				}
				if (sums.entered[stage] != sums.pictures) line << " (ran " << sums.entered[stage] << " times)";
			}
			if (threadTotal == 0.0) continue; // (begun, none of its stages over yet: with the next line)
			line << "; in all " << threadTotal;
			if (_cardTimers) line << " / " << cardTotal;
			line << ", over " << sums.pictures << " pictures";
			line.precision(0);
			if (sums.primitives > 0.0) line << " of " << sums.primitives / sums.pictures << " primitives in " << sums.binEntries / sums.pictures << " bin entries each";
			if (_disturbed) line << ", " << _disturbed << " of the card's timers dropped as disturbed";
			Log(LOG_INFO) << "OpenXcom3D GPU: the " << entry.first[0] << "x" << entry.first[1] << " picture's stages, ms a picture, the renderer's thread" << (_mode == 2 ? " (the card waited for)" : "")
				<< (_cardTimers ? " / the card's own clock" : "") << line.str();
			sums = Sums();
		}
		_disturbed = 0;
	}
};

}

namespace
{
// The card getting ready (FirstPersonGpu::openingProgress): its programs built so far, and all it builds when it opens, by
// their size: a program of the rays 4 (3DIso's 8: the biggest), any other 1, the card itself 1.
std::atomic<int> progressDone{ 0 }, progressTotal{ 0 };
constexpr int RaysWeight = 4, IsoRaysWeight = 8;
constexpr int OpeningWeight = 1 + 1 + 2 + RaysWeight * 2 + 1 + 3 + 1 + 1; // (the card, supersampling, render scale (3DIso's too), the rays twice, the effects, the bloom's three, the wash, the frame)
void progressMade(int weight) { progressDone += weight; }
/// The programs built ahead (prebuild, counted by beginProgress) for these settings' parts: 1 coloured lights, 2 reflections,
/// 8 light shafts (4, a pixel's later rays, is built beside each). With the kinds of frame in one program, the coloured lights and
/// the light shafts are in each as the settings have them.
bool maskBuilt(int mask, int extras)
{
	if ((mask & 4) || (mask & extras) != mask) return false;
	return !FirstPersonGpu::kindsInOneProgram() || (mask & 9) == (extras & 9) || mask == 0; // (the plain one: the small cameras', in the palette's colours)
}
}

/**
 * The kinds of frame that draw with more than the plain program, a coloured light in it or light in the air (settings
 * "Coloured lights", "Light shafts"), in one program with them both where the settings are on, switched frame by frame by
 * its uniforms (uColorLightCount, uLightShaftsOn), or each in a program of its own. Apple's driver finishes a program only
 * when something is first drawn with it, a dozen seconds and more for each of ours: on the owner's Mac (Apple M5 Max) the
 * four kinds of frame took 104 s to draw ahead the first time, and the first turn of 3DIso's camera stood still for 19 s
 * more. One program on every card (the owner: "One program everywhere? - yes !!"): a quarter as many for a driver to build,
 * Intel's Arc ready in a second where it took six minutes with no cache; NVIDIA's frame about 2% slower, Intel's the same
 * (with the coloured lights' code merely in it NVIDIA's program once ran at half the speed: no more).
 * OPENXCOM3D_GPU_KINDS=split: each kind its own program, to compare.
 */
bool FirstPersonGpu::kindsInOneProgram()
{
	static const bool one = [] {
		const char *asked = getenv("OPENXCOM3D_GPU_KINDS");
		return !(asked && *asked && strcmp(asked, "split") == 0);
	}();
	return one;
}

struct FirstPersonGpu::State
{
	// The thread that owns the context: it sleeps until handed a job, does it, and says so.
	RenderThread thread;
	std::mutex mutex;
	std::condition_variable wake, finished;
	std::function<void()> job;
	bool hasJob = false, stop = false;

	GpuContext context;
	StageClock stages;      // where a picture's time goes, for the log (OPENXCOM3D_GPU_STAGES)
	bool failed = false;    // the card failed: the CPU draws from now on
	bool overLimit = false; // this frame holds more than the shader takes (see draw): the CPU draws it
	bool limitLogged = false;
	// The rays' program, built twice: plain, and with the check's results as a fourth picture.
	struct Program
	{
		Gl::UInt id = 0;
		int extras = 0; // what it was built with (see build)
		std::unordered_map<std::string, Gl::Int> locations; // its uniforms, by name
	};
	// ... and again with the coloured lights and the reflections in it, when their settings are on (see programFor).
	Program programs[2];
	std::map<int, Program> extraPrograms; // by 1 coloured lights | 2 reflections | 4 a pixel's later rays | 8 light shafts | 16 surface relief | 128 metal
	Program *programFor(const Frame &frame, int results, bool laterRays = false, int mirrorGo = 0);
	Program isoResultsProgram;   // 3DIso's (research): the check's program with its results packed (ISO_RESULTS), made when first asked for
	bool isoResultsBroken = false;
	Gl::UInt resolveProgram = 0; // makes one picture of several rays a pixel (ResolveSource); 0: not built, one ray a pixel
	Gl::UInt upscaleProgram = 0; // magnifies a picture of fewer rays to the view's size (UpscaleSource, setting "Render scale"); 0: not built, a ray a pixel
	Gl::UInt upscaleIsoProgram = 0; // ... the same with 3DIso's packed findings (3DIso at the display's resolution)
	Program *program = &programs[0];
	Gl::UInt vertexArray = 0;
	// The pictures the rays are drawn into, kept for each size asked (the main view's, the small camera views').
	struct Targets
	{
		Gl::UInt framebuffer = 0;
		Gl::UInt textures[5] = {}; // colour, depth, glow, full colour, results
		int results = 0; // the results' picture: 0 none, 1 the check's (four numbers a ray), 2 3DIso's (one)
		// "Reflections" in two goes (see castRays): the pixels that want a mirror's ray, marked by the first go, and
		// the framebuffer that go draws into (the four pictures and the marks; the second go draws into the four alone,
		// reading the marks).
		Gl::UInt flags = 0, flagsFramebuffer = 0;
		// ... with the passes: each pixel's mirror's ray, noted by the first go for the mirror pass (MIRROR_RECORD); 0: the
		// card has no room for a sixth picture to draw into (the second go, as without the passes)
		Gl::UInt mirrorRays = 0;
	};
	bool setMirrorFlags(int width, int height);
	bool mirrorGoesBroken = false; // this card won't draw the marks' picture, or build the two goes' programs: "Reflections" in one go
	bool mirrorPassBroken = false; // ... nor the mirror pass's (see castRays): the second go, as without the passes
	bool leanLightBroken = false;  // the lean light pass won't build (see lightFirst): the one built from the whole shading
	bool mirrorsInOneGo() const; // "Reflections" drawn in one go from the start on this card (see castRays): prebuild builds that program
	void freeTargets(Targets &sized);
	void trimTargets();
	std::map<std::array<int, 3>, Targets> targets; // by width, height, and which of a frame's pictures (0 the frame's own, 1.. one for each of several rays a pixel)
	std::vector<Uint8> blockColors, blockGlow; // a ray each, before they are spread over their blocks of pixels
	std::vector<float> blockDepths;
	// The buffers and their textures: tile flags, tiles, model colours, model bits, model info, model sides, solid masks, colour tables, the waves' sines.
	enum { TileFlags, Tiles, ModelColors, ModelBits, ModelInfo, ModelSides, Solids, Tables, WaveSines, Exposed, WallPaints, Mirrors, Blend, IsoArt, IsoFrames };
	Gl::UInt buffers[BufferCount] = {}, textures[BufferCount] = {};
	Gl::Int maxBufferTexels = 0;

	// What has gone up, kept here too (a buffer that grows is sent again whole).
	std::unordered_map<const FirstPersonView::VoxelModel*, Uint32> modelIds;
	std::vector<Uint8> modelColors, modelSides, modelExposed;
	std::vector<Uint16> modelBits;
	std::vector<Uint32> modelInfo;
	bool modelsChanged = false;
	std::unordered_map<const void*, Uint32> solidIds;
	std::vector<Uint16> solidRows;
	bool solidsChanged = false;
	// The first surfaces (see drawFirstSurfaces): each solid mask's open faces, merged into as few rectangles as they make,
	// one mask's after another in one buffer (number 0 a whole tile's block, for a door swinging through it), and where
	// each one's begin and how many corners they have; this frame's tiles grouped by what they are drawn with.
	std::vector<Sint16> surfaceCorners;                   // four numbers a corner: x, y, z in its tile, 0
	std::vector<std::pair<Uint32, Uint32>> maskSurfaces;  // by mask number (0: the block): the first corner, how many
	bool surfacesChanged = true;
	std::vector<Uint32> surfaceKeys;                      // per tile, what it was drawn with: 0 nothing, 1 the block, a mask's number + 1
	std::vector<Sint16> surfaceTiles;                     // the tiles grouped by their surfaces: x, y, level, 0 each
	std::vector<std::pair<Uint32, Uint32>> surfaceGroups; // the groups in that order: the surfaces' number, how many tiles
	// Scratch for a moving camera. Keep the complete groups for the next view.
	std::vector<Sint16> visibleTiles;
	std::vector<std::pair<Uint32, Uint32>> visibleGroups;
	bool surfaceTilesChanged = true;
	Gl::UInt firstSurfaceProgram = 0, surfaceArray = 0, surfaceBuffers[2] = {};
	bool firstSurfacesBroken = false;                     // the card won't draw them: every ray walks from the eye
	// The terrain depth pass depends only on geometry and the projection. Unit sprites,
	// particles, lighting and palette changes are applied later and still run every frame.
	using SurfaceCamera = std::array<float, 20>;
	struct FirstSurfaceTarget
	{
		Gl::UInt framebuffer = 0, depth = 0, picture = 0;
		SurfaceCamera camera = {};
		bool valid = false;
	};
	bool primeOn = false;                                 // this frame's rays start at the first surfaces (the shader's uPrimeOn)
	// The walk pass (see walkFirst): the programs that only walk each pixel's ray (WALK_PASS; 1: 3DIso's), what they found,
	// by the rays' picture's size, and whether this frame's shading takes it (the shader's uWalked).
	Program walkPrograms[2];
	struct WalkTarget { Gl::UInt framebuffer = 0, hit = 0; };
	bool walkedOn = false, walkBroken = false;
	// The first surfaces and the passes, on every desktop card (not OpenGL ES); a program they'd make read more textures than
	// the card lets it read is held to that (see build).
	bool extraSamplers = false;
	bool walkFirst(const Frame &rays, int columns, int rows, bool iso);
	// The light pass (see lightFirst) and the shading after it: for a kind of frame's program (its extras), the light pass's
	// (LIGHT_PASS: the same kind, only its shadow tests and crease) and the shading's that takes those and walks nothing
	// (PASSES); built with the kinds (see prebuild), else the first time asked for. What the light pass found, by the rays'
	// picture's size; whether this frame's shading took it.
	std::map<int, Program> variantPrograms;
	Program *variantFor(int extras, int which, bool mirrorGo = false); // (which: 2048 the light pass, 8192 the lamp pass, 4096 the shading after them, 32768 the mirror pass; mirrorGo: the mirrors' second go's)
	struct LightTarget { Gl::UInt framebuffer = 0, picture = 0; };
	// These intermediate textures are never read back later. Keep the recent view
	// sizes together so repeated resizing cannot accumulate full-resolution buffers.
	struct PassTargets
	{
		FirstSurfaceTarget surface;
		WalkTarget walk;
		LightTarget light;
		Uint32 used = 0;
	};
	std::map<std::pair<int, int>, PassTargets> passTargets;
	PassTargets &passesAt(int columns, int rows)
	{
		auto &passes = passTargets[{ columns, rows }];
		passes.used = encodes;
		return passes;
	}
	bool litOn = false, lightBroken = false, lampsPassed = false;
	bool lightPass(const Frame &rays, int columns, int rows, Program &lighter, bool lamps);
	bool lightFirst(const Frame &rays, int columns, int rows, int extras); // (extras: the kind of frame's, see variantFor)
	void resetSurfaces();
	void groupSurfaceTiles(const Frame &frame);
	bool buildFirstSurfaces();
	bool drawFirstSurfaces(const Frame &rays, int columns, int rows);
	// The tiles as sent last frame: a tile whose parts and mask are the same keeps their numbers.
	std::vector<std::array<const FirstPersonView::VoxelModel*, 8>> lastParts;
	std::vector<const void*> lastSolid;
	std::vector<Uint32> tileUints;
	// The tiles whose numbers changed since they were last sent (see encodeTiles): runs of them (first, last); all of them
	// with tilesWhole (a new map, or too many runs)
	std::vector<std::pair<size_t, size_t>> tileRuns;
	bool tilesWhole = true;
	size_t tilesSentSize = 0;
	std::vector<Uint8> tileFlagsSent, tablesSent;
	std::vector<Uint8> blendBytes;        // the palette and its blend table, as sendBlend made them last
	std::vector<Uint32> wallPaintTexelsSent;
	std::vector<Uint8> tables;
	std::vector<Uint32> wallPaintTexels;
	std::vector<Sint32> mirrorNumbers, mirrorScratch; // the mirrors as the card has them (see sendMirrors), and this frame's, put together to compare
	int mirrorUnitsAt = -1;                           // where the units a mirror shows begin in those numbers (setting "Reflections"); -1: none
	// 3DIso's original art (research, see Frame::isoArt): the store of frames as sent (its number, how much of it, the room
	// made for it), and its slots with the frame's table after them.
	Uint32 isoGenerationSent = 0;
	size_t isoBytesSent = 0, isoBytesRoom = 0;
	std::vector<Uint32> isoArtTexelsSent;
	void sendIsoArt(const Frame &frame);
	// 3DIso's sun map (research, see sunMapSays in FirstPersonGpuShaders.h): for each column of the sun's light over the map,
	// how high toward the sun it first meets something; made whole when the map or the sun's way is new, else anew only
	// where the terrain changed (sunDirty), and kept: a point surely lit needs no ray at the sun.
	Gl::UInt sunProgram = 0, sunTexture = 0, sunFramebuffer = 0;
	bool sunBroken = false;               // this card won't make it: the rays as ever
	int sunMapSize[3] = { 0, 0, 0 };      // the map it was made for
	float sunAxes[3][3] = {};             // across the light, along it, at the sun (unit)
	float sunFrom[2] = {}, sunStep = 0.0f, sunTop = 0.0f;
	int sunTexels[2] = { 0, 0 };          // its finest level's size
	bool sunWhole = true;                 // to be made whole
	int sunDirty[4] = { 1, 1, 0, 0 };     // the finest texels to be made anew: x0, y0, x1, y1 (none: x0 > x1)
	bool sunReady = false;                // it's there and true to the terrain the card has
	std::vector<Uint32> sunTiles;         // the 3DIso frames' tiles it was last made for: their shapes (the first four of a tile's numbers)
	std::vector<Uint8> sunFlags;          // ...and their flags (another view drawn between them, a camera's, isn't counted)
	void noteSunTile(size_t tile, const Frame &frame);
	bool updateSunMap(const Frame &frame);
	bool sunMapOn = false; // this frame's sun map is there and true to the terrain (see updateSunMap, setSunMap)
	void setSunMap();
	bool buildSunProgram();
	// The lamps', the coloured lights' and the flares' shadow maps (see updateLightMaps): a row of six faces each, in one
	// texture; a row kept while its light stays put and the tiles in its reach keep their shapes.
	struct LightMapRow
	{
		float at[3] = { 0.0f, 0.0f, 0.0f }, start = 0.0f, reach = 0.0f; // the light's place, where its own shape ends, its reach (voxels)
		float cone[4] = { 0.0f, 0.0f, 0.0f, -2.0f };                      // a light that goes one way: that way and its least cosine (see LightMapSource)
		bool made = false;                    // drawn, and true to the tiles
		unsigned long used = 0;               // the frame that last had its light
	};
	std::vector<LightMapRow> lightMapRows;
	Gl::UInt lightMapProgram = 0, lightMapTexture = 0, lightMapFramebuffer = 0;
	bool lightMapBroken = false;          // this card won't make them: the rays as ever
	unsigned long lightMapFrame = 0;      // frames that had lights, counted
	std::vector<Uint32> lightMapTiles;    // the tiles' shapes the rows were made for (LightMapShape numbers a tile)
	int lightMapSize[3] = { 0, 0, 0 };    // ... the map's size then
	int lampMapRow[16], colorLightMapRow[16], flareMapRow[8], flashlightMapRow = -1; // this frame's lights' rows (-1: none, their rays)
	bool lightMapsOn = false;             // this frame's lights have their rows
	bool updateLightMaps(const Frame &frame);
	void setLightMaps();
	bool buildLightMapProgram();
	// 3DIso's kept shading (see ISO_KEPT in the shader and keepIsoShading): each pixel's shares of the sun's shadow and of
	// the creases, in two pictures by turns (the last frame's read, this one's drawn), and what the last was drawn with.
	struct IsoKept
	{
		bool fits = false;                // 3DIso's program has it (the card has room for a sixth picture to draw and a seventeenth texture)
		Gl::UInt textures[2] = { 0, 0 }, framebuffer = 0;
		int width = 0, height = 0;        // the rays' grid
		int latest = -1;                  // which of the two the last 3DIso frame drew (-1: none to take from)
		float centre[3] = {}, axes[3][3] = {}, halfPlane[2] = {}, span = 0.0f, sun[3] = {}; // the camera (its middle may slide) and the sun
		int ortho = 0, view[3] = {}, size[3] = {};
		bool shadows = false, soft = false, creases = false;
		std::vector<Uint32> tiles;        // the tiles' shapes (see keepIsoShading)
		int shift[2] = { 0, 0 };          // this frame's pixel + shift: the same place in the last one's
		Uint32 tilesAtEncode = 0;         // the encoding (see encodes) its tiles' shapes were compared with last
	} isoKept;
	const void *tilesEncodedOf = nullptr; // (the view whose snapshot the tiles were encoded from last, and whether only its tiles read anew were: see encodeTiles)
	bool tilesListed = false;
	int encodedSize[3] = {};
	Uint32 encodes = 0; // (encodeTiles's count)
	Uint32 sunTilesAtEncode = 0, lightTilesAtEncode = 0;

	// Each shadow pass may skip frames independently. A change list covers exactly
	// one encoding, so catch up with a full comparison after any gap or map reset.
	template<typename Visit>
	void visitTileChanges(const Frame &frame, Uint32 &previous, size_t count, bool reset, Visit visit)
	{
		const bool listed = !reset && tilesListed && frame.changedTiles && previous + 1 == encodes;
		previous = encodes;
		if (listed)
		{
			for (int index : *frame.changedTiles)
				if ((size_t)index < count) visit((size_t)index);
		}
		else
		{
			for (size_t tile = 0; tile < count; ++tile) visit(tile);
		}
	}
	// 3DIso drawn on the card whole (the turned view's passes, see FirstPersonView::setIsoOnCard): its shading kept by the light
	// pass, as the old 3DIso program keeps it (see keepIsoShading, ISO_KEPT in LEAN_LIGHT); this frame's, and broken for good.
	bool lightKept = false, lightKeptBroken = false;
	void keepIsoShading(const Frame &rays, int columns, int rows);

	void threadLoop();
	void run(const std::function<void()> &work);
	void post(std::function<void()> work); // (a piece of work not waited for: see castRaysAhead)
	void idle();                           // (... waits for it)
	bool aheadFailed = false;              // the card failed at a frame sent on its way (see castRaysAhead)
	bool start(int device);
	Compiler compiler;                     // Mesa's compiler on a driver whose ACO built our programs wrong (see settleCompiler)
	bool settleCompiler(int device);       // (Linux)
	bool build(Program &built, bool results, int extras = 0);
	bool buildOnce(Program &built, bool results, int extras, bool lean);
	int texturesRead(Gl::UInt id);
	bool linkRefusedSamplers = false; // the last program buildOnce linked was refused for its samplers (a Mac's driver: see build)
	int textureUnits = 16; // how many textures a program may read on this card (GL_MAX_TEXTURE_IMAGE_UNITS; OPENXCOM3D_GPU_TEXTURE_UNITS)
	std::string shaderHead() const;
	void readPicture(int attachment, int width, int height, int kind, void *pixels, int rowLength);
	std::vector<Uint32> readScratch; // OpenGL ES: a picture read in the one format it must give, before it is narrowed
	Gl::Int location(const char *name);
	Uint32 modelId(const FirstPersonView::VoxelModel *model);
	Uint32 solidId(FirstPersonView::SolidRows solid);
	void encodeTiles(const Frame &frame);
	void encodeTables(const Frame &frame);
	void sendWallPaints(const Frame &frame);
	void sendBlend(const Frame &frame);
	void sendMirrors(const Frame &frame);
	void sendModels();
	void setScene(const Frame &frame);
	bool setTargets(int width, int height, int results, int which = 0);
	bool forgetsTargets = false; // OPENXCOM3D_GPU_FORGET_TARGETS on OpenGL ES: the card is told a picture's old contents aren't needed before it is drawn over (see drawOver)
	void drawOver(int pictures);
	// Setting "VR foveation" (see FoveaFillSource): the layer of targets the rays with holes go into, the program that
	// fills the frame's own from them, and whether this frame's rays are cast that way (set by the frame's draw).
	static const int FoveaLayer = 9; // (and the two after it: the sets for the blocks of 2 x 2 and of 4 x 4 pixels, see castFoveaLayers)
	Gl::UInt foveaProgram = 0;
	bool foveaNow = false;
	bool foveaInLayers = true;       // the rays are cast in three goes, one for each size of block (OPENXCOM3D_GPU_FOVEA_ONE_PASS: in one, as build 124 did)
	bool foveaChecked = false;       // OPENXCOM3D_GPU_FOVEA_CHECK: each frame cast both ways and the pictures compared, for the log
	bool castFoveaLayers(const Frame &frame, int columns, int rows);
	bool fillFovea(const Frame &frame, int columns, int rows, bool layers);
	void checkFovea(const Frame &frame, int columns, int rows);
	bool buildResolve();
	bool buildUpscale();
	bool draw(const Frame &frame, const Output &output, Timing *timing);
	bool readBack(const Output &output, int blockColumns, int blockRows, int pixelSize, int width, int height, Timing *timing);
	// (a frame cast with Output::deferRead: what readBack needs of it when finishRays asks; read early if anything is about to
	// draw into its pictures, see readPendingAt; done and ok: read, and how that went)
	// 3DIso's full colours are drawn blue first (see ISO_RESULTS in the shader's main): read as the card holds them, no
	// card's own turning round of every pixel on the way (a frame's 1 ms of 3DIso at 2560x1440); not on OpenGL ES
	bool trueSwizzled = false;
	struct PendingRead { bool on = false, done = false, ok = false, lost = false, trueSwizzled = false; Output output; int blockColumns = 0, blockRows = 0, pixelSize = 1, width = 0, height = 0; } pendingRead;
	void readPending(Timing *timing);
	void readPendingAt(int width, int height) { if (pendingRead.on && !packed.on && pendingRead.blockColumns == width && pendingRead.blockRows == height) readPending(nullptr); }
	// (such a frame's pictures copied on the card as soon as they are drawn, into pixel pack buffers, the CPU not waiting
	// for it: readPending takes them from there. Its pictures may then be drawn over meanwhile. Off: as before, where the
	// driver can't, or after a failure. Kept: the buffers in the computer's memory, mapped for good, the pictures copied
	// into them in bands of rows with a fence after each, see packPending; checked once, and given up after a failure.)
	struct PackedRead
	{
		static constexpr int MaxBands = 8; // (constexpr: std::min takes it by reference, and a plain const member had no definition for an unoptimised build to link)
		Gl::UInt buffers[5] = {}; Gl::SizeiPtr sizes[5] = {}; bool on = false, off = false;
		int kept = -1; const Uint8 *mapped[5] = {}; void *fences[MaxBands] = {}; int bands = 0, bandRows = 0;
	} packed;
	bool packPending(const Output &output, int columns, int rows);
	bool readPacked(const Output &output, int columns, int rows, Timing *timing);

	// The units and effects (see drawEffects): their program, their buffers (the primitives, the sprites' bytes, the
	// bins) with a texture each, the see-through tables as a picture, and the pictures they are drawn into, by size.
	Program effectsProgram;
	Gl::UInt effectBuffers[3] = {}, effectTextures[3] = {}, seeThroughTexture = 0;
	Uint32 seeThroughSent = 0;
	size_t effectBytesSent = 0, effectBytesRoom = 0; // the sprites' bytes the card has, and the room its buffer has for them
	Uint32 effectBytesGeneration = ~0u;
	struct EffectTargets
	{
		Gl::UInt framebuffer = 0;
		Gl::UInt textures[4] = {}; // colour, depth, glow, notes
	};
	std::map<std::array<int, 3>, EffectTargets> effectTargets; // by width, height and go (0 the first, 1 the second: a frame with outlines)
	std::map<std::array<int, 2>, int> effectsFinalGo;          // by width and height: the go that held the frame's finished pictures last
	int rayColumns = 0, rayRows = 0, rayPixelSize = 1; // the rays' pictures kept for the effects: their size, and the pixels a ray coloured
	bool buildEffects();
	bool drawEffects(const Effects &effects, const Output &output, Timing *timing);
	// The units' voxel bodies (see drawBodies, BodyVertexSource): their program; every body's cubes sent up so far, a
	// texel each, in one buffer with its texture, and where each body's start (by what it is, see bodyKey); and the
	// pictures they are drawn into, by the view's size: the body and colour on each pixel, how far ahead, and the
	// depth the card tests them by.
	Program bodyProgram;
	Gl::UInt bodyBuffer = 0, bodyBufferTexture = 0;
	size_t bodyTexelsSent = 0, bodyTexelsRoom = 0;
	std::unordered_map<Uint64, int> bodyPlaces;
	std::vector<float> bodyScratch;
	struct BodyTargets
	{
		Gl::UInt framebuffer = 0;
		Gl::UInt textures[3] = {}; // the note, the depth ahead, the card's own depth
	};
	std::map<std::array<int, 2>, BodyTargets> bodyTargets;
	bool buildBodies();
	bool drawBodies(const Effects &effects, Gl::UInt rayDepth, const BodyTargets *&drawn);
	// The bloom after them (see drawGlow): its three programs, the palette and its nearest colours as pictures, and
	// for each size of view the two grids (each with a second to blur through) and the brightened picture with its glow.
	Gl::UInt glowPrograms[3] = {}, paletteTexture = 0, nearestTexture = 0;
	Uint32 glowPaletteSent = 0;
	struct GlowTargets
	{
		Gl::UInt framebuffers[5] = {}; // the grid, its second, the colours' grid, its second, the picture
		Gl::UInt textures[6] = {};     // ... and the picture's glow
	};
	std::map<std::array<int, 2>, GlowTargets> glowTargets;
	Gl::UInt compileFragment(const std::string &source, const char *what, const std::string &vertex = std::string());
	// The screen wash after that (see drawWash): its program, the tint tables as a picture, the washed picture by size.
	Gl::UInt washProgram = 0, tintsTexture = 0;
	Uint32 tintsSent = 0;
	struct WashTargets { Gl::UInt framebuffer = 0, texture = 0; };
	std::map<std::array<int, 2>, WashTargets> washTargets;
	bool drawWash(const Effects &effects, Gl::UInt colorTexture, Gl::UInt glowTexture, WashTargets *&washed);
	// The frame put together on the card (see present): its program, its palette as a picture, and by size of view the
	// pictures the last drawEffects left (the finished colour, its glow, the rays' full and palette colours), the overlay
	// and the frame.
	Gl::UInt presentProgram = 0, presentPalette = 0, presentFlameTint = 0;
	Uint32 presentPaletteSent = 0;
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	MacFrameSurface *displayed = nullptr; // Points into presentTargets, used only on the window thread.
#endif
	bool directFailed = false; // Stay on readback after a driver rejects a transfer.
	struct PresentTargets
	{
#if defined(__APPLE__) && !defined(__NO_OPENGL)
		MacFrameSurface surface;
#endif
		Gl::UInt color = 0, glow = 0, rayTrue = 0, rayColor = 0; // what drawEffects left
		Gl::UInt framebuffer = 0, frame = 0, overlay = 0;
	};
	std::map<std::array<int, 2>, PresentTargets> presentTargets;
	bool present(const Present &frame);
	// A frame that stays on the card for the game's window (see takePresentFence): the fence after it, and the window's
	// after showing the last one (see frameShown), which the next one waits for before drawing over it.
	void *presentFence = nullptr;
	// The notes round the pointer read a frame late (see Effects::patchLateAt): two pack buffers in turn, each with its
	// fence and the patch it holds.
	struct LatePatch { Gl::UInt buffer = 0; void *fence = nullptr; int at[4] = {}; bool pending = false, halves = false; };
	// The pointer's patch as halves in floats (see packPatch): its program, its small picture and how big that is.
	Gl::UInt patchProgram = 0, patchTexture = 0, patchFramebuffer = 0;
	int patchSize[2] = { 0, 0 };
	bool patchBroken = false;
	bool packPatch(Gl::UInt notes, const int *patch);
	LatePatch latePatches[2];
	int latePatchNext = 0;
	std::mutex shownMutex;
	void *shownFence = nullptr;
	// The eyes' pictures finished and kept on the card (see presentEye): the program, the pictures the CPU's part goes
	// up in (by size of view), the finished pictures (by size, slot and eye), and each slot's fence.
	Gl::UInt eyeProgram = 0;
	struct EyeUploads { Gl::UInt marks = 0, held = 0, heldTest = 0, heldDepth = 0; };
	std::map<std::array<int, 2>, EyeUploads> eyeUploads;
	struct EyeTargets { Gl::UInt framebuffer = 0, color = 0, depth = 0; };
	std::map<std::array<int, 4>, EyeTargets> eyeTargets;
	void *eyeFences[3] = {};
	bool presentEye(EyeFrame &frame);
	bool buildGlow();
	bool buildWash();
	bool buildPresent();
	bool washFresh = false, presentFresh = false; // just built: their tables are still to be sent
	bool drawGlow(const Effects &effects, const EffectTargets &drawn, GlowTargets *&brightened);
};

/**
 * The renderer's thread: jobs one at a time, until told to stop.
 */
void FirstPersonGpu::State::threadLoop()
{
	std::unique_lock<std::mutex> lock(mutex);
	while (true)
	{
		wake.wait(lock, [this] { return hasJob || stop; });
		if (stop)
		{
			break;
		}
		job();
		hasJob = false;
		finished.notify_one();
	}
	context.destroy();
}

/**
 * Does a piece of work on the renderer's thread, and waits for it.
 */
void FirstPersonGpu::State::run(const std::function<void()> &work)
{
	std::unique_lock<std::mutex> lock(mutex);
	finished.wait(lock, [this] { return !hasJob; }); // (a piece sent on its way first: see post)
	job = work;
	hasJob = true;
	wake.notify_one();
	finished.wait(lock, [this] { return !hasJob; });
}

/**
 * Does a piece of work on the renderer's thread, and doesn't wait for it: the next piece (run or post) waits for it first.
 */
void FirstPersonGpu::State::post(std::function<void()> work)
{
	std::unique_lock<std::mutex> lock(mutex);
	finished.wait(lock, [this] { return !hasJob; });
	job = std::move(work);
	hasJob = true;
	wake.notify_one();
}

/**
 * Waits for a piece of work sent on its way (see post).
 */
void FirstPersonGpu::State::idle()
{
	std::unique_lock<std::mutex> lock(mutex);
	finished.wait(lock, [this] { return !hasJob; });
}

/**
 * Where a uniform of the program is, looked up once.
 */
Gl::Int FirstPersonGpu::State::location(const char *name)
{
	const auto known = program->locations.find(name);
	if (known != program->locations.end())
	{
		return known->second;
	}
	return program->locations[name] = Gl::GetUniformLocation(program->id, name);
}

#if defined(__linux__) && !defined(__ANDROID__)
namespace
{
/*
 * Mesa's shader compilers. Mesa's driver for AMD's cards (radeonsi, the Steam Deck's among them) builds programs with its own
 * compiler, ACO, or with LLVM (AMD_DEBUG=usellvm), as the screen the context is on was made: Mesa reads the variable each
 * time it makes one (the game window's as it opens, a display of the card's own as the card opens on it), and the card's name
 * says which: "ACO", or "LLVM" and its version. ACO in Mesa 26.1.0 to 26.1.2 built our programs wrong: a Deck on SteamOS's
 * preview drew faces and water black and lost the reflections (GitHub issues #276, #282), where LLVM drew them right. LLVM
 * builds slower programs, and ours have changed much since; so for 1.19-experimental-2 the card opened with ACO on those
 * drivers and the self-check judged it, found wrong opened again with LLVM. A Deck's passed, and then ACO drew stale parts of
 * the picture now and then, a "hall of mirrors" (GitHub issue #315) no check of a picture's colours can see: those drivers
 * open with LLVM again (see settleCompiler), the self-check's way kept for a card opened with ACO all the same (a Mesa with no
 * LLVM). The options keep the verdict (see FirstPersonGpu::Compiler): with LLVM, later starts ask for it before the game's
 * window opens (see beforeWindow).
 * (OPENXCOM3D_GPU_KEEP_ACO: never LLVM, nothing judged. OPENXCOM3D_GPU_FAKE_NAME: that name judged instead of the card's, for a
 * test, its "ACO" turned to LLVM where the screen was made with usellvm, as Mesa's would be, unless OPENXCOM3D_GPU_FAKE_NO_LLVM
 * says this Mesa has none.)
 */
std::mutex compilerNoting;
std::string compilerKept;  // the options' verdict, noted on the main thread before the card opens
bool llvmWanted = false;   // ... and the card opened again with LLVM: the self-check found ACO wrong
std::string playerFlags;   // AMD_DEBUG as the player started the game with it (see beforeWindow)
bool playerFlagsNoted = false;
bool windowLlvm = false;   // the game window's screen was made with LLVM (usellvm in AMD_DEBUG as it opened)
bool usellvmAdded = false; // ... added by beforeWindow, for a verdict of LLVM
const std::string WindowShareSuffix = ", the game window's"; // (in the card's name in the window's share group, see GpuContext::create)

/// Whether a list of AMD_DEBUG's flags has usellvm (Mesa takes them apart at commas and spaces).
bool hasUsellvm(const std::string &flags)
{
	for (size_t at = flags.find("usellvm"); at != std::string::npos; at = flags.find("usellvm", at + 1))
	{
		const size_t end = at + 7;
		if ((at == 0 || flags[at - 1] == ',' || flags[at - 1] == ' ') && (end == flags.size() || flags[end] == ',' || flags[end] == ' ')) return true;
	}
	return false;
}

/// The player's own flags (noted by beforeWindow, or here where no window asked first).
const std::string &ownFlags()
{
	if (!playerFlagsNoted)
	{
		const char *const own = getenv("AMD_DEBUG");
		playerFlags = own ? own : "";
		playerFlagsNoted = true;
	}
	return playerFlags;
}

/// Those flags with usellvm.
std::string withUsellvm(const std::string &flags)
{
	return hasUsellvm(flags) ? flags : flags.empty() ? std::string("usellvm") : flags + ",usellvm";
}

/// A card's name as the compiler goes: Mesa's driver for AMD's cards or not, its compiler ("ACO", "LLVM"), the name without it
/// (the verdict's key: the card, its chip, the OpenGL and Mesa versions), and whether that driver is one whose ACO built our
/// programs wrong.
struct CardCompiler
{
	bool radeonsi = false, suspect = false;
	std::string compiler, key;
};

CardCompiler cardCompiler(const std::string &name)
{
	CardCompiler card;
	const size_t open = name.find("(radeonsi, ");
	if (open == std::string::npos)
	{
		return card;
	}
	card.radeonsi = true;
	card.key = name;
	// (the driver's fields, in the brackets after the card's name: radeonsi, the chip, the compiler, the kernel's DRM, its version)
	const size_t close = name.find(')', open);
	for (size_t field = name.find(", ", open); field != std::string::npos && field < close; field = name.find(", ", field + 2))
	{
		const size_t end = std::min(name.find(',', field + 2), close);
		const std::string text = name.substr(field + 2, end - field - 2);
		if (text == "ACO" || text.compare(0, 5, "LLVM ") == 0)
		{
			card.compiler = text == "ACO" ? "ACO" : "LLVM";
			card.key.erase(field, end - field);
			break;
		}
	}
	// (and the kernel's DRM and version, which the compiler doesn't hang on: an update of the system's kernel alone isn't judged anew)
	const size_t drm = card.key.find(", DRM ", open), drmEnd = card.key.find(')', open);
	if (drm != std::string::npos && drmEnd != std::string::npos && drm < drmEnd) card.key.erase(drm, drmEnd - drm);
	const size_t window = card.key.find(WindowShareSuffix);
	if (window != std::string::npos) card.key.erase(window, WindowShareSuffix.size());
	// (ACO in Mesa 26.1.0 to 26.1.2)
	const size_t mesa = name.find("Mesa ");
	int major = 0, minor = 0, patch = 0;
	card.suspect = !card.compiler.empty() && mesa != std::string::npos && std::sscanf(name.c_str() + mesa + 5, "%d.%d.%d", &major, &minor, &patch) >= 2
		&& major == 26 && minor == 1 && patch <= 2;
	return card;
}

/// The card's name as judged: its own, or OPENXCOM3D_GPU_FAKE_NAME's (a test: its "ACO" as Mesa would give it, see above).
std::string judgedName(const GpuContext &context)
{
	const char *const fake = getenv("OPENXCOM3D_GPU_FAKE_NAME");
	if (!fake || !*fake)
	{
		return context.name();
	}
	std::string name = fake;
	const char *const flags = getenv("AMD_DEBUG");
	const size_t aco = name.find(", ACO,");
	if (aco != std::string::npos && !getenv("OPENXCOM3D_GPU_FAKE_NO_LLVM") && (context.shared() ? windowLlvm : hasUsellvm(flags ? flags : "")))
	{
		name.replace(aco, 6, ", LLVM 22.1.8,");
	}
	return name;
}

/// The options' verdict's word ("ACO", "LLVM", "NOLLVM") if it is for this card and driver; else empty.
std::string verdictFor(const std::string &kept, const std::string &key)
{
	const size_t bar = kept.find('|');
	return bar != std::string::npos && kept.compare(bar + 1, std::string::npos, key) == 0 ? kept.substr(0, bar) : std::string();
}
}

/**
 * Mesa's compiler for the card (see hasUsellvm's notes above). On a driver whose ACO built our programs wrong, the card is
 * opened again, before anything is built on it, if it didn't open the way the options' verdict and the self-check ask: with
 * LLVM for a verdict of LLVM or when ACO was found wrong this run, else with ACO; on a display of its own where the game
 * window's screen has the other compiler (a card in the window's share group has the window's), and where ACO is judged for
 * the first time on this card and driver (a card opened again then leaves nothing behind in the window's share group). A
 * verdict found as it opens is for the main thread to keep (Compiler::kept). (AMD_DEBUG's value only ever changed here, never
 * added: the game gave it one while it ran on one thread, see FirstPerson::createOptions, and the game's thread may read the
 * environment meanwhile; given back after, the window's again.)
 * @return False if the card won't open again at all.
 */
bool FirstPersonGpu::State::settleCompiler(int device)
{
	if (getenv("OPENXCOM3D_GPU_KEEP_ACO"))
	{
		return true; // (as it opened, as any other driver)
	}
	std::string kept;
	bool llvmAsked = false;
	{
		std::lock_guard<std::mutex> lock(compilerNoting);
		kept = compilerKept;
		llvmAsked = llvmWanted;
	}
	const std::string before = judgedName(context);
	const CardCompiler card = cardCompiler(before);
	if (!card.suspect)
	{
		// (a verdict for a driver the card no longer has, or a card the machine no longer has: dropped, the next start opens as
		// any other; a window opened with LLVM for it keeps LLVM this run, which draws right)
		if (!kept.empty())
		{
			compiler.kept = true;
			Log(LOG_INFO) << "OpenXcom3D GPU: " << before << ": the compiler's verdict for another driver dropped (" << kept << ")"
				<< (usellvmAdded ? std::string(": Mesa's LLVM this run, as the game's window opened with it") : std::string());
		}
		return true;
	}
	if (hasUsellvm(ownFlags()))
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: " << before << ": Mesa's LLVM compiler, as the player's AMD_DEBUG asks: nothing judged";
		return true;
	}
	const std::string verdict = verdictFor(kept, card.key);
	// (LLVM on these drivers whatever an earlier start judged, unless this Mesa has none: ACO passed the self-check on a Steam
	// Deck and then drew stale parts of the picture now and then, a "hall of mirrors" (GitHub issue #315), which no check of
	// a picture's colours can see; the owner: "LLVM again". OPENXCOM3D_GPU_KEEP_ACO still tries ACO, see above.)
	const bool llvm = llvmAsked || verdict != "NOLLVM";
	const bool judging = !llvm && verdict.empty();
	const bool shareable = !judging && llvm == windowLlvm;
	bool otherWay = false; // (it would not open as asked: as it opened)
	const std::string windowFlags = usellvmAdded ? withUsellvm(ownFlags()) : ownFlags(); // (AMD_DEBUG as the window's screen was made)
	bool given = false;
	if (card.compiler != (llvm ? "LLVM" : "ACO") || (context.shared() && !shareable))
	{
		const bool es = context.es();
		context.destroy();
		setenv("AMD_DEBUG", (llvm ? withUsellvm(ownFlags()) : ownFlags()).c_str(), 1);
		given = true;
		ownDisplayWanted = !shareable;
		const bool opened = context.create(device, es);
		ownDisplayWanted = false;
		if (!opened)
		{
			setenv("AMD_DEBUG", windowFlags.c_str(), 1);
			given = false;
			context.destroy();
			if (!context.create(device, es))
			{
				return false;
			}
			otherWay = true;
		}
	}
	const CardCompiler now = cardCompiler(judgedName(context)); // (before AMD_DEBUG is given back: a fake name's compiler goes by it)
	if (given) setenv("AMD_DEBUG", windowFlags.c_str(), 1);
	compiler.key = card.key;
	const std::string where = context.shared() ? " in the game window's share group" : " on a display of its own";
	std::string outcome;
	if (llvm && now.compiler != "LLVM")
	{
		outcome = std::string(otherWay ? "it would not open with LLVM" : "this Mesa has no LLVM") + ": ACO kept, the self-check leaves out what it draws wrong";
		compiler.kept = verdict != "NOLLVM";
		compiler.verdict = "NOLLVM|" + card.key;
	}
	else if (llvm)
	{
		outcome = (llvmAsked ? "opened again with LLVM (AMD_DEBUG=usellvm), the self-check found ACO wrong" : "LLVM (AMD_DEBUG=usellvm): ACO here also leaves stale parts of the picture (GitHub #315)") + where;
		compiler.kept = verdict != "LLVM";
		compiler.verdict = "LLVM|" + card.key;
	}
	else if (verdict == "NOLLVM")
	{
		outcome = "ACO, found wrong here before, and this Mesa has no LLVM: the self-check leaves out what it draws wrong";
	}
	else
	{
		compiler.onTrial = true;
		outcome = (verdict == "ACO" ? "ACO, which drew right here before" : otherWay ? "ACO until the self-check judges it (it would not open on a display of its own)" : "ACO until the self-check judges it") + where;
	}
	Log(LOG_INFO) << "OpenXcom3D GPU: " << before << ": a driver whose ACO compiler built the 3D view's programs wrong (GitHub #276, #282): " << outcome;
	return true;
}
#endif

/**
 * Before the game's window opens (see FirstPersonGpu::noteCompilerVerdict; Linux): with a verdict of LLVM, Mesa asked for it
 * (usellvm added to the player's AMD_DEBUG) while the game runs on one thread, so the window's screen is made with it, and the
 * card in the window's share group has it from the start. Once, before the first window.
 */
void FirstPersonGpu::beforeWindow()
{
#if defined(__linux__) && !defined(__ANDROID__)
	static bool done = false;
	if (done)
	{
		return;
	}
	done = true;
	// A GL window can still be displaying CPU-rendered frames. Record the
	// selected renderer before any driver checks, even when no GPU is opened.
	const char *deck = getenv("OXC3D_DECK_PROFILE");
	if (deck && *deck == '1')
	{
		Log(LOG_INFO) << "OpenXcom3D Deck: " << (Options::fpsRenderer == 1
			? "GPU renderer requested" : "CPU renderer selected (render scale has no effect)");
	}
	windowLlvm = hasUsellvm(ownFlags());
	if (windowLlvm || Options::fpsRenderer != 1 || getenv("OPENXCOM3D_GPU_KEEP_ACO"))
	{
		return;
	}
	const std::string &kept = Options::fpsCardCompiler;
	std::string driver;
	if (kept.compare(0, 5, "LLVM|") == 0)
	{
		driver = kept.substr(5);
	}
	else
	{
		// On affected Mesa drivers both contexts need LLVM from the start.
		// Switching only the renderer later breaks sharing for the first
		// session, including on a Deck launched as a regular Linux desktop.
		const char *steam = getenv("SteamDeck");
		const bool handheld = (deck && *deck == '1') || (steam && *steam == '1');
		const char *direct = getenv("OPENXCOM3D_GPU_DIRECT");
		if (!kept.empty() || !Screen::useOpenGL() || (direct && std::strcmp(direct, "0") == 0)
			|| getenv("OPENXCOM3D_GPU_DEVICE") || getenv("OPENXCOM3D_GPU_GLES")) return;
		// Avoid opening a probe context on machines without the AMD driver.
		if (!handheld && access("/sys/module/amdgpu", F_OK) != 0) return;
		GpuContext probe;
		if (!probe.create(0)) return;
		const CardCompiler card = cardCompiler(judgedName(probe));
		if (!card.suspect || card.compiler != "ACO") return;
		driver = card.key;
	}
	setenv("AMD_DEBUG", withUsellvm(ownFlags()).c_str(), 1);
	windowLlvm = usellvmAdded = true;
	Log(LOG_INFO) << "OpenXcom3D GPU: Mesa's LLVM compiler asked for (AMD_DEBUG=usellvm) before the game's window opens: its ACO drew the 3D view wrong on "
		<< driver;
#endif
}

void FirstPersonGpu::noteCompilerVerdict(const std::string &verdict, bool llvm)
{
#if defined(__linux__) && !defined(__ANDROID__)
	std::lock_guard<std::mutex> lock(compilerNoting);
	compilerKept = verdict;
	llvmWanted = llvm;
#else
	(void)verdict;
	(void)llvm;
#endif
}

const FirstPersonGpu::Compiler &FirstPersonGpu::compiler() const
{
	return _state->compiler;
}

/**
 * Opens the context and builds everything that lasts: the shader, the buffers and their textures.
 */
bool FirstPersonGpu::State::start(int device)
{
	struct Made { ~Made() { progressMade(1); } } made; // (the card itself: see openingProgress)
	// OpenGL; or OpenGL ES 3.2 where that is all the device has (an ARM board; the Quest's kind of
	// card), or when asked for by OPENXCOM3D_GPU_GLES (to prove the ES way on a desktop card).
	const bool esAsked = getenv("OPENXCOM3D_GPU_GLES") != nullptr;
	if (!context.create(device, esAsked))
	{
		context.destroy();
		if (esAsked || !context.create(device, true))
		{
			return false;
		}
	}
#if defined(__linux__) && !defined(__ANDROID__)
	// Mesa's compiler on a driver whose ACO built our programs wrong (see settleCompiler): the card opened again the way the
	// options' verdict and the self-check ask, before anything is built on it.
	if (!settleCompiler(device))
	{
		return false;
	}
#endif
	// (OPENXCOM3D_GPU_SOFTWARE: a software OpenGL will do, for tests on machines without a card.)
	if (context.software() && !getenv("OPENXCOM3D_GPU_SOFTWARE"))
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: " << context.name() << " draws on the CPU: not used";
		return false;
	}
	const Gl::Enum formats[BufferCount] = { Gl::R8UI, Gl::RGBA32UI, Gl::R8UI, Gl::R16UI, Gl::RGBA32UI, Gl::R8UI, Gl::R16UI, Gl::R8UI, Gl::R32F,
		Gl::R8UI, Gl::RGBA32UI, Gl::R32I, Gl::R8UI, Gl::RGBA32UI, Gl::R8UI };
	Gl::GenBuffers(BufferCount, buffers);
	Gl::GenTextures(BufferCount, textures);
	for (int unit = 0; unit < BufferCount; ++unit)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[unit]);
		Gl::BufferData(Gl::ARRAY_BUFFER, 16, nullptr, Gl::DYNAMIC_DRAW);
		Gl::ActiveTexture(Gl::TEXTURE0 + unit);
		Gl::BindTexture(Gl::TEXTURE_BUFFER, textures[unit]);
		Gl::TexBuffer(Gl::TEXTURE_BUFFER, formats[unit], buffers[unit]);
	}
	if (!buildResolve())
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: no supersampling on this card";
	}
	if (!buildUpscale())
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: no render scale on this card";
	}
	{
		// (how many textures a program may read: each program is held to it, see build; OPENXCOM3D_GPU_TEXTURE_UNITS: fewer,
		// as a Mac's sixteen, to try that on another card)
		Gl::Int units = 0;
		Gl::GetIntegerv(Gl::MAX_TEXTURE_IMAGE_UNITS, &units);
		const char *const asked = getenv("OPENXCOM3D_GPU_TEXTURE_UNITS");
		textureUnits = asked && std::atoi(asked) > 0 ? std::min((int)units, std::atoi(asked)) : (int)units;
		extraSamplers = !context.es();
	}
	if (!build(programs[0], false) || !build(programs[1], true))
	{
		return false;
	}
	if (extraSamplers && (!build(walkPrograms[0], false, 1024) || !build(walkPrograms[1], false, 1024 | 256)))
	{
		walkBroken = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: no walk pass on this card: each pixel's shading walks its own ray";
	}

	// The waves' sine table, as FirstPersonViewRayCasting.cpp makes its own.
	std::vector<float> sines(WaveSineSteps);
	for (int step = 0; step < WaveSineSteps; ++step) sines[step] = (float)std::sin(step * 2.0 * Pi / WaveSineSteps);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[WaveSines]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(sines.size() * 4), sines.data(), Gl::DYNAMIC_DRAW);
	Gl::GenVertexArrays(1, &vertexArray);
	Gl::BindVertexArray(vertexArray);
	Gl::Disable(Gl::DEPTH_TEST);
	Gl::Disable(Gl::BLEND);
	Gl::Disable(Gl::DITHER);
	Gl::PixelStorei(Gl::PACK_ALIGNMENT, 1);
	Gl::PixelStorei(Gl::UNPACK_ALIGNMENT, 1);
	Gl::GetIntegerv(Gl::MAX_TEXTURE_BUFFER_SIZE, &maxBufferTexels);
	// Number 0 means "none" for models and masks: an empty one of each.
	modelColors.assign(ModelVoxels, 0);
	modelSides.assign(ModelSideBytes, 0);
	modelExposed.assign(ModelVoxels, 0);
	modelBits.assign(MaskRows * ModelMasks, 0);
	modelInfo.assign(4, 0);
	resetSurfaces();
	if (!extraSamplers || !buildFirstSurfaces())
	{
		firstSurfacesBroken = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: no first surfaces on this card: every ray walks from the eye";
	}
	solidRows.assign(MaskRows, 0);
	modelsChanged = solidsChanged = true;
	if (Gl::GetError() != Gl::NoError)
	{
		return false;
	}
	// The programs for what comes after the rays (the units and effects, the bloom, the screen wash, the frame put
	// together in full colour) are built now too, while the battle loads, not with the first frame of the 3D view:
	// a driver that builds slowly (Apple's, the first run of a new version: the owner's Mac stood still for two
	// seconds at the first click on 3D) is then waited for where nobody is looking. One that won't build is tried
	// again when it is first needed, and reported there.
	const auto laterStart = std::chrono::steady_clock::now();
	const bool laterBuilt[4] = { buildEffects(), buildGlow(), buildWash(), buildPresent() };
	const double laterTime = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - laterStart).count();
	Log(LOG_INFO) << "OpenXcom3D GPU: the programs after the rays built in " << (int)laterTime << " ms"
		<< (laterBuilt[0] && laterBuilt[1] && laterBuilt[2] && laterBuilt[3] ? "" : " (not all of them)");
	while (Gl::GetError() != Gl::NoError) { } // (a failure there is no failure of the rays)
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	stages.start(context.es());
	foveaInLayers = getenv("OPENXCOM3D_GPU_FOVEA_ONE_PASS") == nullptr;
	foveaChecked = foveaInLayers && getenv("OPENXCOM3D_GPU_FOVEA_CHECK") != nullptr;
	// (OPENXCOM3D_GPU_FORGET_TARGETS: see drawOver. Asked for, not the rule, until a headset's log has shown what it gains there.)
	const char *const forgetAsked = getenv("OPENXCOM3D_GPU_FORGET_TARGETS");
	forgetsTargets = context.es() && Gl::InvalidateFramebuffer && forgetAsked && strcmp(forgetAsked, "0") != 0;
	if (forgetsTargets)
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: each picture's old contents are given up before it is drawn over (OPENXCOM3D_GPU_FORGET_TARGETS)";
	}
	return Gl::GetError() == Gl::NoError;
}

/**
 * The first lines of every shader: the language's version, and for OpenGL ES the precisions it
 * makes each shader state (all the highest: the walk counts in whole voxels across a map, and
 * the numbers the buffers hold fill their 32 bits) and GLES defined, for the few places the two
 * languages part.
 */
std::string FirstPersonGpu::State::shaderHead() const
{
	return context.es() ? "#version 320 es\n#define GLES\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp usampler2D;\n"
		"precision highp samplerBuffer;\nprecision highp usamplerBuffer;\nprecision highp isamplerBuffer;\nprecision highp sampler2DShadow;\n" : "#version 330 core\n";
}

/**
 * Builds the rays' program: the picture-wide triangle, and the walk and the shading, with or
 * without the check's results; its samplers are pointed at the buffers' textures.
 */
/**
 * Builds a rays' program (see buildOnce) that reads no more textures than the card lets a program read (a Mac's: sixteen):
 * one of the passes' own over that, none (its frames are drawn without that pass); a frame's own, built again without the
 * passes' textures (it walks its own rays, as before them).
 */
bool FirstPersonGpu::State::build(Program &built, bool results, int extras)
{
	const bool variant = (extras & (1024 | 2048 | 4096 | 8192)) != 0;
	if (!buildOnce(built, results, extras, false))
	{
		// (A card that refuses at linking a program over its samplers, as a Mac's does ("Implementation limit of 16 active
		// fragment shader samplers ... exceeded, fragment shader uses 18 samplers", the owner's Mac's log with 1.19-experimental-2):
		// as one that reads too many, below. It had left a Mac without coloured lights, reflections, light shafts, relief,
		// metal and 3DIso's program.)
		if (!linkRefusedSamplers || !extraSamplers)
		{
			return false;
		}
		Log(LOG_INFO) << "OpenXcom3D GPU: a program of kind " << extras << " was refused for its samplers: "
			<< (variant ? "that pass left out" : "built without the passes' (it walks its own rays)");
		return !variant && buildOnce(built, results, extras, true);
	}
	const int read = texturesRead(built.id);
	if (read <= textureUnits)
	{
		return true;
	}
	Gl::DeleteProgram(built.id);
	built.id = 0;
	Log(LOG_INFO) << "OpenXcom3D GPU: a program of kind " << extras << " would read " << read << " textures, this card lets it read " << textureUnits << ": "
		<< (variant ? "that pass left out" : "built without the passes' (it walks its own rays)");
	return !variant && buildOnce(built, results, extras, true);
}

/**
 * How many textures a linked program reads (its samplers in use: the driver leaves out the rest).
 */
int FirstPersonGpu::State::texturesRead(Gl::UInt id)
{
	if (!Gl::GetActiveUniform) return 0;
	Gl::Int uniforms = 0;
	Gl::GetProgramiv(id, 0x8B86, &uniforms); // (GL_ACTIVE_UNIFORMS)
	int read = 0;
	for (int index = 0; index < uniforms; ++index)
	{
		char name[64] = "";
		Gl::Int size = 0;
		Gl::Enum type = 0;
		Gl::GetActiveUniform(id, (Gl::UInt)index, sizeof(name), nullptr, &size, &type, name);
		// (the sampler types: 2D, the integer ones, the buffers')
		if ((type >= 0x8B5D && type <= 0x8B62) || (type >= 0x8DC1 && type <= 0x8DD8) || type == 0x9108 || type == 0x910A || type == 0x910D) read += size;
	}
	return read;
}

/**
 * Builds a rays' program, with the source's parts its extras ask for; `lean`: without the passes' textures (FIRST_SURFACES,
 * WALKED: see build).
 */
bool FirstPersonGpu::State::buildOnce(Program &built, bool results, int extras, bool lean)
{
	struct Made { int weight; ~Made() { progressMade(weight); } } made{ (extras & 256) ? IsoRaysWeight : RaysWeight }; // (built or not: done)
	const bool passes = extraSamplers && !lean;
	const std::string raySource = shaderHead() + (results ? "#define RESULTS\n" : "") + ((extras & 1) ? "#define COLORED_LIGHTS\n" : "")
		+ ((extras & 2) ? "#define REFLECTIONS\n" : "") + ((extras & 4) ? "#define LATER_RAYS\n" : "") + ((extras & 8) ? "#define LIGHT_SHAFTS\n" : "") + ((extras & 16) ? "#define RELIEF\n" : "")
		+ ((extras & 32) ? "#define MIRROR_FLAGS\n" : "") + ((extras & 256) ? "#define ISO_RESULTS\n" : "") + ((extras & 512) ? "#define ISO_KEPT\n" : "") + ((extras & 64) ? "#define MIRROR_PASS\n" : "")
		+ ((extras & 128) ? "#define METAL\n" : "")
		+ (passes ? "#define FIRST_SURFACES\n" : "") + (passes && !(extras & 1024) ? "#define WALKED\n" : "") + ((extras & 1024) ? "#define WALK_PASS\n" : "")
		+ ((extras & 2048) ? "#define LIGHT_PASS\n#define SUN_LOOKUP\n" : "") + ((extras & 8192) ? "#define LAMP_PASS\n" : "") + ((extras & 4096) ? "#define PASSES\n" : "")
		+ ((extras & 16384) ? "#define MIRROR_RECORD\n" : "") + ((extras & 32768) ? "#define MIRROR_WALK\n" : "") + ((extras & 65536) ? "#define LEAN_LIGHT\n" : "")
		+ HeaderSource + shaderConstants() + WalkSource + ShadeSource;
	const std::string vertexSource = shaderHead() + VertexSource;
	const char *sources[2] = { vertexSource.c_str(), raySource.c_str() };
	const Gl::Enum kinds[2] = { Gl::VERTEX_SHADER, Gl::FRAGMENT_SHADER };
	built.extras = extras;
	linkRefusedSamplers = false;
	built.id = Gl::CreateProgram();
	for (int which = 0; which < 2; ++which)
	{
		const Gl::UInt shader = Gl::CreateShader(kinds[which]);
		Gl::ShaderSource(shader, 1, &sources[which], nullptr);
		Gl::CompileShader(shader);
		Gl::Int compiled = 0;
		Gl::GetShaderiv(shader, Gl::COMPILE_STATUS, &compiled);
		if (!compiled)
		{
			char log[8192] = "";
			Gl::GetShaderInfoLog(shader, sizeof(log), nullptr, log);
			Log(LOG_ERROR) << "OpenXcom3D GPU: shader " << which << " would not compile: " << log;
			Gl::DeleteShader(shader);
			Gl::DeleteProgram(built.id);
			built.id = 0;
			return false;
		}
		Gl::AttachShader(built.id, shader);
		Gl::DeleteShader(shader);
	}
	Gl::LinkProgram(built.id);
	Gl::Int linked = 0;
	Gl::GetProgramiv(built.id, Gl::LINK_STATUS, &linked);
	// (OPENXCOM3D_GPU_REFUSE_SAMPLERS=N: a program reading more than N textures refused here as a Mac's driver refuses it, for a
	// test on another card)
	static const int refuseOver = getenv("OPENXCOM3D_GPU_REFUSE_SAMPLERS") ? std::max(1, atoi(getenv("OPENXCOM3D_GPU_REFUSE_SAMPLERS"))) : 0;
	if (linked && refuseOver > 0 && texturesRead(built.id) > refuseOver)
	{
		Log(LOG_ERROR) << "OpenXcom3D GPU: the program would not link: (as a Mac's driver) " << texturesRead(built.id) << " samplers, over " << refuseOver;
		Gl::DeleteProgram(built.id);
		built.id = 0;
		linkRefusedSamplers = true;
		return false;
	}
	if (!linked)
	{
		char log[8192] = "";
		Gl::GetProgramInfoLog(built.id, sizeof(log), nullptr, log);
		Log(LOG_ERROR) << "OpenXcom3D GPU: the program would not link: " << log;
		const std::string text = log;
		linkRefusedSamplers = text.find("sampler") != std::string::npos || text.find("image units") != std::string::npos;
		Gl::DeleteProgram(built.id);
		built.id = 0;
		return false;
	}
	Gl::UseProgram(built.id);
	const char *const samplers[BufferCount] = { "uTileFlags", "uTiles", "uModelColor", "uModelBits", "uModelInfo", "uModelSides", "uSolid", "uTables", "uWaveSine",
		"uModelExposed", "uWallPaints", "uMirrors", "uBlend", "uIsoArt", "uIsoFrames" };
	for (int unit = 0; unit < BufferCount; ++unit)
	{
		Gl::Uniform1i(Gl::GetUniformLocation(built.id, samplers[unit]), unit);
	}
	// (The first ray's pictures, for the program of a pixel's later rays: where the resolve reads them too.)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uFirstColor"), BufferCount + 1);
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uFirstDepth"), BufferCount + 2);
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uFirstTrue"), BufferCount + 3);
	// (The first go's marks, for the second go of "Reflections": on the first of those units, which a frame of several rays a pixel never shares with it.)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uMirrorFlags"), BufferCount + 1);
	// (3DIso's sun map, on a unit of its own always: a 2D sampler left on unit 0, a buffer's, fails every draw)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uSunMap"), BufferCount + 4);
	// (3DIso's kept shading, the last frame's: on the next unit, which no other picture shares with the rays)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uIsoKept"), BufferCount + 5);
	// (the first surfaces, see drawFirstSurfaces: the unit after the kept shading's)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uPrimeDepth"), BufferCount + 6);
	// (the walk pass's findings, see walkFirst, and the light passes', see lightFirst: the units after)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uWalkedHit"), BufferCount + 7);
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uLight"), BufferCount + 8);
	// (the lights' shadow maps, see updateLightMaps: the unit after, set here for good, the maps there or not)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uLightMaps"), BufferCount + 9);
	// (the mirror pass's rays, see castRays: a unit of their own)
	Gl::Uniform1i(Gl::GetUniformLocation(built.id, "uMirrorRays"), BufferCount + 11);
	return true;
}

/**
 * Whether "Reflections" are drawn in one go on this card from the first frame (see castRays): on Mesa's driver for AMD's
 * cards, radeonsi, the Steam Deck's, where in two goes a paddy's mirror went out a second or two after the 3D view opened,
 * and in one go it stays (a player, GitHub issue #261, who tried both). (OPENXCOM3D_GPU_ONE_GO_MIRRORS: in one go on any
 * card, as it was; for comparing the two.)
 */
bool FirstPersonGpu::State::mirrorsInOneGo() const
{
	static const bool asked = getenv("OPENXCOM3D_GPU_ONE_GO_MIRRORS") != nullptr;
	return asked || context.name().find("radeonsi") != std::string::npos;
}

/**
 * The rays' program for a frame: the plain one (or the check's); or, when the frame has coloured lights, wants the
 * sea's reflections, light shafts or the surface relief, one with those built in, made the first frame their settings
 * are on (the game waits while the driver builds it: some seconds, once; drivers keep what they built; see prebuild
 * for the ones made before the card is called ready). If that one won't build, the plain one draws.
 */
FirstPersonGpu::State::Program *FirstPersonGpu::State::programFor(const Frame &frame, int results, bool laterRays, int mirrorGo)
{
	if (results == 2)
	{
		// (3DIso's: built the first time, the game waiting once; if it won't build, none: the CPU draws 3DIso)
		if (!isoResultsProgram.id && !isoResultsBroken)
		{
			const auto buildFrom = std::chrono::steady_clock::now();
			// (with its kept shading where the card has room for it, see keepIsoShading: a sixth picture to draw into, and a
			// seventeenth texture to read, one more than some cards have, a Mac's; OXC3D_ISO3D_NOKEEP: without, to compare)
			static const bool noKeep = getenv("OXC3D_ISO3D_NOKEEP") && *getenv("OXC3D_ISO3D_NOKEEP");
			Gl::Int drawBuffers = 0, attachments = 0, units = 0;
			Gl::GetIntegerv(Gl::MAX_DRAW_BUFFERS, &drawBuffers);
			Gl::GetIntegerv(Gl::MAX_COLOR_ATTACHMENTS, &attachments);
			Gl::GetIntegerv(Gl::MAX_TEXTURE_IMAGE_UNITS, &units);
			isoKept.fits = !noKeep && drawBuffers >= 6 && attachments >= 6 && units >= 17 && textureUnits >= 17 && build(isoResultsProgram, true, 256 | 512);
			if (!isoKept.fits && isoResultsProgram.id)
			{
				Gl::DeleteProgram(isoResultsProgram.id); // (built without it next)
				isoResultsProgram = Program();
			}
			if (isoKept.fits)
			{
				Log(LOG_INFO) << "OpenXcom3D GPU: 3DIso keeps its shadows and creases from frame to frame";
			}
			if (!isoKept.fits && !build(isoResultsProgram, true, 256))
			{
				Log(LOG_WARNING) << "OpenXcom3D GPU: no 3DIso program on this card";
				isoResultsBroken = true;
				isoResultsProgram.id = 0;
			}
			else Log(LOG_INFO) << "OpenXcom3D GPU: 3DIso's program built in " << (int)millisecondsSince(buildFrom) << " ms";
		}
		return isoResultsProgram.id ? &isoResultsProgram : nullptr;
	}
	if (results)
	{
		return &programs[1];
	}
	auto built = [this](int extras) -> Program * {
		if (!extras) return &programs[0];
		auto found = extraPrograms.find(extras);
		if (found == extraPrograms.end())
		{
			found = extraPrograms.emplace(extras, Program()).first;
			if (!build(found->second, false, extras))
			{
				Log(LOG_WARNING) << "OpenXcom3D GPU: no coloured lights, reflections, light shafts, surface relief or metal on this card";
				found->second.id = 0;
			}
		}
		return found->second.id ? &found->second : &programs[0];
	};
	// (With "Coloured lights" on, the program with them is built now, not when the first shot flies; it is used
	// only for the frames that have a light.)
	// (For a pixel's second and further rays, the program that casts them only where the first rays show an edge.)
	// (settings "Surface relief" and "Metallic surfaces": in the palette's picture too)
	const int relief = (frame.relief > 0.0f ? 16 : 0) | (frame.metal > 0 ? 128 : 0);
	if (!frame.palette)
	{
		return built(relief);
	}
	// ("Reflections" in two goes, see castRays: the first is the program without the mirrors that marks who wants one
	// (32), the second the one with them, for those pixels only (2 and 64). In one go: the program with them (2).)
	// (The kinds of frame in one program, see kindsInOneProgram: the coloured lights and the light shafts in it as the
	// settings have them, whatever this frame shows.)
	const bool one = kindsInOneProgram();
	const bool shafts = frame.lightShafts || (one && frame.lightShaftsOn);
	const int mirrors = (!frame.reflections ? 0 : mirrorGo == 1 ? 32 : mirrorGo == 2 ? 2 | 64 : 2) | (laterRays ? 4 : 0) | (shafts ? 8 : 0) | relief;
	if (one) return built(mirrors | (frame.colorLightsOn || frame.colorLightCount > 0 ? 1 : 0));
	if (frame.colorLightsOn) built(mirrors | 1);
	return built(mirrors | (frame.colorLightCount > 0 ? 1 : 0));
}

/**
 * Builds the small program that makes one picture of several rays a pixel (ResolveSource), its
 * pictures to read on the texture units after the buffers' (three for each ray: colour, depth,
 * glow). Without it there is no supersampling; all else works.
 */
bool FirstPersonGpu::State::buildResolve()
{
	const Gl::UInt built = compileFragment(ResolveSource, "the supersampling shader");
	if (!built) return false;
	Gl::UseProgram(built);
	Gl::Uniform1i(Gl::GetUniformLocation(built, "uBlend"), Blend);
	const char *const kindNames[3] = { "uColor", "uDepth", "uTrue" };
	for (int ray = 0; ray < 4; ++ray)
	{
		for (int which = 0; which < 3; ++which)
		{
			Gl::Uniform1i(Gl::GetUniformLocation(built, (std::string(kindNames[which]) + std::to_string(ray)).c_str()), BufferCount + 1 + ray * 3 + which);
		}
	}
	resolveProgram = built;
	return true;
}

/**
 * Builds the small program that magnifies the pictures of fewer rays to the view's size
 * (UpscaleSource, setting "Render scale"), its pictures to read on the texture units after the
 * buffers'. Without it the setting does nothing: a ray a pixel.
 */
bool FirstPersonGpu::State::buildUpscale()
{
	const Gl::UInt built = compileFragment(UpscaleSource, "the render scale's shader");
	if (!built)
	{
		return false;
	}
	Gl::UseProgram(built);
	const char *const names[4] = { "uColor", "uDepth", "uGlow", "uTrue" };
	for (int which = 0; which < 4; ++which)
	{
		Gl::Uniform1i(Gl::GetUniformLocation(built, names[which]), BufferCount + 1 + which);
	}
	upscaleProgram = built;
	// (and 3DIso's, its packed findings too, on the unit after: 3DIso at the display's resolution follows the setting; none if
	// this one won't build: 3DIso then casts a ray a pixel)
	const Gl::UInt iso = compileFragment(std::string("#define ISO_RESULTS\n") + UpscaleSource, "3DIso's render scale shader");
	if (iso)
	{
		Gl::UseProgram(iso);
		for (int which = 0; which < 4; ++which)
		{
			Gl::Uniform1i(Gl::GetUniformLocation(iso, names[which]), BufferCount + 1 + which);
		}
		Gl::Uniform1i(Gl::GetUniformLocation(iso, "uIsoResults"), BufferCount + 5);
		upscaleIsoProgram = iso;
	}
	return true;
}

/**
 * The number the shader knows a model by, sending the model up the first time it is asked for
 * (and its own ghost with it). Per model: its colours; its masks (glass, look-only, holes,
 * lights); its sides (plan, east, south); and four numbers:
 *  flags (1 a ghost, 2 a solid ghost, 4 has lights, 8 water, 16 a way through, 32 a pulse; a diagonal wall's slant << 6,
 *  see FirstPersonView::diagonalWallOf; the still water's colour groups << 16) | its ghost's number |
 *  glowMinZ | ceiling << 8 | min z << 16 | pulseKind << 24 | a steady UFO model's block of open faces (0 none)
 */
Uint32 FirstPersonGpu::State::modelId(const FirstPersonView::VoxelModel *model)
{
	if (!model)
	{
		return 0;
	}
	const auto known = modelIds.find(model);
	if (known != modelIds.end())
	{
		return known->second;
	}
	const Uint32 id = (Uint32)modelIds.size() + 1;
	modelIds[model] = id;
	modelColors.resize((size_t)(id + 1) * ModelVoxels);
	modelSides.resize((size_t)(id + 1) * ModelSideBytes);
	modelBits.resize((size_t)(id + 1) * MaskRows * ModelMasks);
	modelInfo.resize((size_t)(id + 1) * 4);
	const Uint32 ghostId = modelId(model->ghost); // may grow the vectors: only numbers are kept across it
	std::memcpy(&modelColors[(size_t)id * ModelVoxels], model->color, ModelVoxels);
	Uint8 *sides = &modelSides[(size_t)id * ModelSideBytes];
	std::memcpy(sides, model->plan, 256);
	std::memcpy(sides + 256, model->east, 384);
	std::memcpy(sides + 640, model->south, 384);
	Uint16 *masks = &modelBits[(size_t)id * MaskRows * ModelMasks];
	std::memcpy(masks, model->glass, MaskRows * 2);
	std::memcpy(masks + MaskRows, model->lookOnly, MaskRows * 2);
	// (On a liquid screen, plane 1 also has its show, on every voxel of its row through the wall that isn't glass: the
	// shader reads plane 1 as look-only glass only where plane 0 has glass. See VoxelModel::screen and screenShows.)
	for (int z = 0; z < 24; ++z)
	{
		if (!model->screen[z]) continue;
		for (int y = 0; y < 16; ++y)
		{
			const Uint16 show = model->screenWest ? (((model->screen[z] >> y) & 1) ? 0xFFFF : 0) : model->screen[z];
			masks[MaskRows + z * 16 + y] |= (Uint16)(show & ~model->glass[z][y]);
		}
	}
	std::memcpy(masks + MaskRows * 2, model->clear, MaskRows * 2);
	if (model->lit) std::memcpy(masks + MaskRows * 3, model->lit, MaskRows * 2);
	else std::memset(masks + MaskRows * 3, 0, MaskRows * 2);
	Uint32 *info = &modelInfo[(size_t)id * 4];
	info[0] = (model->ghostly ? 1 : 0) | (model->solidGhost ? 2 : 0) | (model->lit ? 4 : 0) | (model->water ? 8 : 0) | (model->wayThrough ? 16 : 0) | (model->pulse ? 32 : 0)
		| (Uint32)FirstPersonView::diagonalWallOf(*model) << 6 // (a diagonal wall's slant: a mirror on it is flat, see slantNormal)
		| (model->glassScreen ? 256u : 0u) // (a screen behind glass, not liquid: see glassScreenMirror)
		| (model->ventFan ? 512u : 0u)
		| (Uint32)model->stillWater << 16; // (the still water's colour groups: the high half)
	info[1] = ghostId;
	info[2] = model->glowMinZ | (Uint32)model->ceiling << 8 | (Uint32)model->min[2] << 16 | (Uint32)model->pulseKind << 24;
	info[3] = 0;
	if (model->exposed)
	{
		// A steady UFO model: its voxels' open faces, in a block of their own.
		info[3] = (Uint32)(modelExposed.size() / ModelVoxels);
		modelExposed.insert(modelExposed.end(), &model->exposed[0][0][0], &model->exposed[0][0][0] + ModelVoxels);
	}
	modelsChanged = true;
	return id;
}

/**
 * The first surfaces of a solid mask (see drawFirstSurfaces): every face of a voxel in it whose neighbour that way
 * isn't (the tile's edges count as open: the next tile may hold nothing), merged in each layer into as few rectangles
 * as a greedy sweep finds; two triangles each, their corners added to `corners` (x, y, z in the tile, 0; voxels).
 */
static void maskFaces(FirstPersonView::SolidRows rows, std::vector<Sint16> &corners)
{
	const int size[3] = { 16, 16, 24 };
	for (int axis = 0; axis < 3; ++axis)
	{
		const int across = (axis + 1) % 3, along = (axis + 2) % 3;
		for (int side = -1; side <= 1; side += 2)
		{
			// Compare whole 16-voxel rows. Turn the exposed bits into a strip per
			// (layer, across), in the same order as the rectangle sweep below.
			Uint32 faces[24][24] = {};
			for (int z = 0; z < 24; ++z)
			{
				for (int y = 0; y < 16; ++y)
				{
					const Uint32 row = rows[z][y];
					if (!row) continue;
					if (axis == 1) // Y faces already run along X.
					{
						const int next = y + side;
						faces[y][z] = next < 0 || next >= 16 ? row : row & ~rows[z][next];
						continue;
					}
					const int next = z + side;
					const Uint32 neighbour = axis == 0 ? (side > 0 ? row >> 1 : row << 1)
						: (next < 0 || next >= 24 ? 0 : rows[next][y]);
					for (Uint32 bits = row & ~neighbour, x = 0; bits; bits >>= 1, ++x)
					{
						if (!(bits & 1)) continue;
						if (axis == 0) faces[x][y] |= 1u << z;
						else faces[z][x] |= 1u << y;
					}
				}
			}
			for (int layer = 0; layer < size[axis]; ++layer)
			{
				Uint32 *open = faces[layer];
				const int plane = layer + (side > 0 ? 1 : 0);
				for (int a = 0; a < size[across]; ++a)
				{
					for (int b = 0; open[a]; ++b)
					{
						if (!(open[a] & (1u << b))) continue;
						int width = 1, height = 1;
						while (open[a] & (1u << (b + width))) ++width;
						const Uint32 strip = ((1u << width) - 1) << b;
						while (a + height < size[across] && (open[a + height] & strip) == strip) ++height;
						for (int i = 0; i < height; ++i) open[a + i] &= ~strip;
						auto corner = [&](int upAcross, int upAlong)
						{
							Sint16 at[3];
							at[axis] = (Sint16)plane; at[across] = (Sint16)(a + upAcross); at[along] = (Sint16)(b + upAlong);
							corners.insert(corners.end(), { at[0], at[1], at[2], (Sint16)0 });
						};
						corner(0, 0); corner(height, 0); corner(height, width);
						corner(0, 0); corner(height, width); corner(0, width);
					}
				}
			}
		}
	}
}

/**
 * The first surfaces start again (the card opened, or a new battle): only the block, number 0, a tile a door swings
 * through drawn whole.
 */
void FirstPersonGpu::State::resetSurfaces()
{
	static Uint16 whole[24][16];
	for (auto &row : whole) for (Uint16 &bits : row) bits = 0xFFFF;
	surfaceCorners.clear();
	maskFaces(whole, surfaceCorners);
	maskSurfaces.assign(1, { 0u, (Uint32)(surfaceCorners.size() / 4) });
	surfacesChanged = true;
	surfaceKeys.clear();
	surfaceTilesChanged = true;
}

/**
 * This frame's tiles, by what each is drawn with among the first surfaces: a door swinging through it, its whole block;
 * else its solid mask's surfaces. Grouped again only when a tile's changed.
 */
void FirstPersonGpu::State::groupSurfaceTiles(const Frame &frame)
{
	const size_t count = (size_t)frame.size[0] * frame.size[1] * frame.size[2];
	// (each tile's key: all of them afresh when the map's are new; else encodeTiles has set the keys of the tiles that changed,
	// the only ones whose key can, instead of every tile's being read again here each frame: a player, GitHub issue #309)
	if (surfaceKeys.size() != count)
	{
		surfaceKeys.assign(count, 0);
		surfaceTilesChanged = true;
		for (size_t index = 0; index < count; ++index)
		{
			const Uint32 *uints = &tileUints[index * TileUints];
			surfaceKeys[index] = uints[5] != 0 ? 1 : uints[3] != 0 ? uints[3] + 1 : 0;
		}
	}
	if (!surfaceTilesChanged)
	{
		return;
	}
	// (a counting sort by surfaces' number, the tiles of each in their order)
	std::vector<Uint32> counts(maskSurfaces.size() + 1, 0);
	for (const Uint32 key : surfaceKeys)
	{
		if (key && key - 1 < maskSurfaces.size()) ++counts[key - 1];
	}
	std::vector<Uint32> starts(counts.size(), 0);
	surfaceGroups.clear();
	Uint32 total = 0;
	for (size_t which = 0; which < counts.size(); ++which)
	{
		starts[which] = total;
		total += counts[which];
		if (counts[which]) surfaceGroups.push_back({ (Uint32)which, counts[which] });
	}
	surfaceTiles.assign((size_t)total * 4, 0);
	const int across = frame.size[0], perLevel = frame.size[0] * frame.size[1];
	for (size_t index = 0; index < count; ++index)
	{
		const Uint32 key = surfaceKeys[index];
		if (!key || key - 1 >= maskSurfaces.size()) continue;
		Sint16 *tile = &surfaceTiles[(size_t)starts[key - 1]++ * 4];
		tile[0] = (Sint16)((int)index % across);
		tile[1] = (Sint16)((int)index % perLevel / across);
		tile[2] = (Sint16)((int)index / perLevel);
	}
}

/**
 * Builds the first surfaces' program and the buffers they are drawn from (see drawFirstSurfaces). False if the card can't:
 * it has no instanced drawing, or no depth clamping (OpenGL ES): the rays walk from the eye.
 */
bool FirstPersonGpu::State::buildFirstSurfaces()
{
	if (context.es() || !Gl::VertexAttribIPointer || !Gl::EnableVertexAttribArray || !Gl::VertexAttribDivisor || !Gl::DrawArraysInstanced)
	{
		return false;
	}
	const Gl::UInt built = compileFragment(FirstSurfaceSource, "the first surfaces' shader", shaderConstants() + FirstSurfaceVertexSource);
	if (!built)
	{
		return false;
	}
	firstSurfaceProgram = built;
	Gl::GenBuffers(2, surfaceBuffers);
	Gl::GenVertexArrays(1, &surfaceArray);
	Gl::BindVertexArray(surfaceArray);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, surfaceBuffers[0]);
	Gl::VertexAttribIPointer(0, 4, Gl::SHORT, 8, nullptr);
	Gl::EnableVertexAttribArray(0);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, surfaceBuffers[1]);
	Gl::VertexAttribIPointer(1, 4, Gl::SHORT, 8, nullptr);
	Gl::EnableVertexAttribArray(1);
	Gl::VertexAttribDivisor(1, 1);
	Gl::BindVertexArray(vertexArray);
	Gl::UseProgram(program->id);
	return Gl::GetError() == Gl::NoError;
}

// A side of the camera frustum in tile coordinates. Test the corner furthest
// inside each plane, so even a sliver of a tile at the screen edge survives.
struct SurfacePlane
{
	float normal[3], offset;

	void set(const float *base, const double *depth, const double *axis, double sign, double half, double span)
	{
		const double extent[] = { 16, 16, 24 };
		double limit = span * half + 0.5; // half a voxel of slack for shader rounding
		for (int i = 0; i < 3; ++i)
		{
			// In perspective the half-width grows with depth. In 3DIso
			// it is constant, as in FirstSurfaceVertexSource.
			const double n = (sign * axis[i] + (span ? 0 : half * depth[i])) * (i == 2 ? ZScale : 1);
			normal[i] = (float)(n * extent[i]);
			limit += std::max(0.0, n * extent[i]) - n * base[i];
		}
		offset = (float)limit;
	}

	bool outside(const Sint16 *tile) const
	{
		return normal[0] * tile[0] + normal[1] * tile[1] + normal[2] * tile[2] + offset < 0;
	}
};

/**
 * The first surfaces: the nearest thing each pixel's ray could meet, so that the ray starts its walk just before it (see
 * shadeRay) instead of walking every tile from the eye; in 3DIso, from over the map, that walk was half the rays' time.
 * Every tile's solid voxels (the mask a ray's walk looks in first: whatever it stops at or looks at is in it) are drawn
 * as the faces they show, each mask's merged once into rectangles (maskFaces), every tile drawn with its mask's; a tile a
 * door swings through, as its whole block. The card keeps the nearest per pixel as the rays' depth (along the view axis),
 * into a picture of the rays' size on the unit after the kept shading's (BufferCount + 6). 3DIso: nothing over its cut.
 * @param rays The frame as the rays' program has it.
 * @param columns The rays' picture's width, a pixel a ray.
 * @param rows ... its height.
 * @return Drawn: the rays may start there.
 */
bool FirstPersonGpu::State::drawFirstSurfaces(const Frame &rays, int columns, int rows)
{
	if (firstSurfacesBroken || !firstSurfaceProgram) return false;
	groupSurfaceTiles(rays);
	if (surfacesChanged || surfaceTilesChanged)
	{
		// Invalidate every resolution, including those used before a scale change.
		for (auto &entry : passTargets) entry.second.surface.valid = false;
	}
	if (surfaceGroups.empty()) return false;
	FirstSurfaceTarget &target = passesAt(columns, rows).surface;
	const bool ortho = rays.ortho == 1;
	const float *base = ortho ? rays.orthoCentre : rays.eye;
	// Exact inputs of FirstSurfaceVertexSource and FirstSurfaceSource. Target
	// dimensions are already part of the map key. Never quantize camera motion.
	const SurfaceCamera camera = {{
		base[0], base[1], base[2], rays.forward[0], rays.forward[1], rays.forward[2],
		rays.right[0], rays.right[1], rays.right[2], rays.up[0], rays.up[1], rays.up[2],
		(float)ortho, rays.orthoSpan, rays.halfPlaneWidth, rays.halfPlaneHeight,
		(float)rays.width, (float)rays.height, (float)rays.pixelSize, rays.clipTop
	}};
	auto bindDepth = [&] {
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 6);
		Gl::BindTexture(Gl::TEXTURE_2D, target.picture);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	};
	if (target.valid && target.camera == camera)
	{
		bindDepth(); // supersampling may have rebound this texture unit
		return true;
	}
	target.valid = false;
	if (!target.framebuffer)
	{
		Gl::GenFramebuffers(1, &target.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
		Gl::GenTextures(1, &target.picture);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 6);
		Gl::BindTexture(Gl::TEXTURE_2D, target.picture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R32F, columns, rows, 0, Gl::RED, Gl::FLOAT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, target.picture, 0);
		Gl::GenTextures(1, &target.depth);
		Gl::BindTexture(Gl::TEXTURE_2D, target.depth);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::DEPTH_COMPONENT32F, columns, rows, 0, Gl::DEPTH_COMPONENT, Gl::FLOAT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::DEPTH_ATTACHMENT, Gl::TEXTURE_2D, target.depth, 0);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			firstSurfacesBroken = true;
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw the first surfaces: every ray walks from the eye";
			return false;
		}
	}
	if (surfacesChanged)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, surfaceBuffers[0]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(surfaceCorners.size() * 2), surfaceCorners.data(), Gl::DYNAMIC_DRAW);
		surfacesChanged = false;
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	Gl::DrawBuffers(1, one);
	Gl::Viewport(0, 0, columns, rows);
	const float nothing[4] = { 1e30f, 0.0f, 0.0f, 0.0f }, farthest = 1.0f;
	Gl::ClearBufferfv(Gl::COLOR, 0, nothing);
	Gl::ClearBufferfv(Gl::DEPTH, 0, &farthest);
	Gl::Enable(Gl::DEPTH_TEST);
	Gl::DepthFunc(Gl::LESS);
	Gl::DepthMask(1);
	Gl::Enable(Gl::DEPTH_CLAMP); // (nothing near the eye clipped away: a wall at arm's length still stops its rays)
	Gl::UseProgram(firstSurfaceProgram);
	auto at = [&](const char *name) { return Gl::GetUniformLocation(firstSurfaceProgram, name); };
	// The camera's axes inverted: a point's depth, place across and place up from its offset (world units: z times ZScale).
	const double f[3] = { rays.forward[0], rays.forward[1], rays.forward[2] }, r[3] = { rays.right[0], rays.right[1], rays.right[2] },
		u[3] = { rays.up[0], rays.up[1], rays.up[2] };
	auto cross = [](const double a[3], const double b[3], double out[3]) { out[0] = a[1] * b[2] - a[2] * b[1]; out[1] = a[2] * b[0] - a[0] * b[2]; out[2] = a[0] * b[1] - a[1] * b[0]; };
	double toDepth[3], toAcross[3], toUp[3];
	cross(r, u, toDepth);
	cross(u, f, toAcross);
	cross(f, r, toUp);
	const double determinant = f[0] * toDepth[0] + f[1] * toDepth[1] + f[2] * toDepth[2];
	if (std::fabs(determinant) < 1e-12)
	{
		Gl::Disable(Gl::DEPTH_TEST);
		Gl::Disable(Gl::DEPTH_CLAMP);
		Gl::UseProgram(program->id);
		return false;
	}
	for (int axis = 0; axis < 3; ++axis) { toDepth[axis] /= determinant; toAcross[axis] /= determinant; toUp[axis] /= determinant; }
	// Large maps can have tens of thousands of solid tiles outside the view.
	// Only compact this depth pass. The rays still have the entire map for
	// lighting, reflections and smoke. Small maps reuse the static GL buffer.
	const bool cull = surfaceTiles.size() >= 4096 * 4;
	if (cull)
	{
		// The last sample may cover a partial block at the right or bottom.
		const double halfX = rays.halfPlaneWidth * std::max(1.0, 2.0 * columns * rays.pixelSize / rays.width - 1);
		const double halfY = rays.halfPlaneHeight * std::max(1.0, 2.0 * rows * rays.pixelSize / rays.height - 1);
		const double span = ortho ? rays.orthoSpan : 0;
		SurfacePlane left, right, top, bottom;
		left.set(base, toDepth, toAcross, 1, halfX, span);
		right.set(base, toDepth, toAcross, -1, halfX, span);
		top.set(base, toDepth, toUp, -1, halfY, span);
		bottom.set(base, toDepth, toUp, 1, halfY, span);
		visibleTiles.clear();
		visibleGroups.clear();
		const Sint16 *tile = surfaceTiles.data();
		for (const auto &group : surfaceGroups)
		{
			const size_t first = visibleTiles.size();
			for (Uint32 i = 0; i < group.second; ++i, tile += 4)
			{
				if (left.outside(tile) || right.outside(tile) || top.outside(tile) || bottom.outside(tile)) continue;
				visibleTiles.insert(visibleTiles.end(), tile, tile + 4);
			}
			const Uint32 count = (Uint32)((visibleTiles.size() - first) / 4);
			if (count) visibleGroups.push_back({ group.first, count });
		}
	}
	if (cull || surfaceTilesChanged)
	{
		const auto &tiles = cull ? visibleTiles : surfaceTiles;
		Gl::BindBuffer(Gl::ARRAY_BUFFER, surfaceBuffers[1]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(tiles.size() * sizeof(Sint16)), tiles.data(), Gl::DYNAMIC_DRAW);
		surfaceTilesChanged = false;
	}
	Gl::Uniform3f(at("uBase"), base[0], base[1], base[2]);
	Gl::Uniform3f(at("uToDepth"), (float)toDepth[0], (float)toDepth[1], (float)toDepth[2]);
	Gl::Uniform3f(at("uToAcross"), (float)toAcross[0], (float)toAcross[1], (float)toAcross[2]);
	Gl::Uniform3f(at("uToUp"), (float)toUp[0], (float)toUp[1], (float)toUp[2]);
	Gl::Uniform1i(at("uOrthoPrime"), ortho ? 1 : 0);
	Gl::Uniform1f(at("uSpan"), rays.orthoSpan);
	Gl::Uniform2f(at("uHalf"), rays.halfPlaneWidth, rays.halfPlaneHeight);
	Gl::Uniform2f(at("uViewPixels"), (float)rays.width, (float)rays.height);
	Gl::Uniform1f(at("uPixels"), (float)rays.pixelSize);
	Gl::Uniform2f(at("uTarget"), (float)columns, (float)rows);
	Gl::Uniform1f(at("uCutTop"), rays.clipTop);
	Gl::BindVertexArray(surfaceArray);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, surfaceBuffers[1]);
	size_t tilesBefore = 0;
	for (const auto &group : cull ? visibleGroups : surfaceGroups)
	{
		const auto &surfaces = maskSurfaces[group.first];
		if (surfaces.second)
		{
			Gl::VertexAttribIPointer(1, 4, Gl::SHORT, 8, (const void *)(tilesBefore * 8));
			Gl::DrawArraysInstanced(Gl::TRIANGLES, (Gl::Int)surfaces.first, (Gl::Sizei)surfaces.second, (Gl::Sizei)group.second);
		}
		tilesBefore += group.second;
	}
	Gl::BindVertexArray(vertexArray);
	Gl::Disable(Gl::DEPTH_TEST);
	Gl::Disable(Gl::DEPTH_CLAMP);
	bindDepth();
	Gl::UseProgram(program->id);
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		firstSurfacesBroken = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the first surfaces failed (GL error " << error << "): every ray walks from the eye";
		return false;
	}
	target.camera = camera;
	target.valid = true;
	return true;
}

/**
 * The walk pass: each pixel's ray walked by a program that does nothing else (WALK_PASS: the shading and its own walks
 * left out), what it met put into a picture of the rays' size (see putHit) on the unit after the first surfaces'
 * (BufferCount + 7); the shading's program then takes each pixel's instead of walking (uWalked, see walkedHit).
 * A card runs a program's pixels with as many registers each as its biggest part needs, the fewer at a time the more:
 * in the whole program the walk alone took five times as long (2026-12-11, 3DIso at 2304x1440 on X-Com Files' downtown:
 * 23 ms against 4.5 in a program of its own). The framebuffer bound before is bound again.
 * @param rays The frame as the rays' program has it.
 * @param columns The rays' picture's width, a pixel a ray.
 * @param rows ... its height.
 * @param iso 3DIso's frame (its program: ISO_RESULTS).
 * @return Walked: the shading may take it.
 */
bool FirstPersonGpu::State::walkFirst(const Frame &rays, int columns, int rows, bool iso)
{
	Program &walker = walkPrograms[iso ? 1 : 0];
	if (walkBroken || !walker.id)
	{
		return false;
	}
	Gl::Int bound = 0;
	Gl::GetIntegerv(0x8CA6, &bound); // (GL_DRAW_FRAMEBUFFER_BINDING: before a new target's is made and bound)
	WalkTarget &target = passesAt(columns, rows).walk;
	if (!target.framebuffer)
	{
		Gl::GenFramebuffers(1, &target.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
		Gl::GenTextures(1, &target.hit);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 7);
		Gl::BindTexture(Gl::TEXTURE_2D, target.hit);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA32UI, columns, rows, 0, Gl::RGBA_INTEGER, Gl::UNSIGNED_INT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, target.hit, 0);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			walkBroken = true;
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, (Gl::UInt)bound);
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't keep the walk pass's findings: each pixel's shading walks its own ray";
			return false;
		}
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	Gl::DrawBuffers(1, one);
	Program *const shading = program;
	program = &walker;
	Gl::UseProgram(walker.id);
	setScene(rays);
	Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
	Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
	program = shading;
	Gl::UseProgram(shading->id);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, (Gl::UInt)bound);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 7);
	Gl::BindTexture(Gl::TEXTURE_2D, target.hit);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		walkBroken = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the walk pass failed (GL error " << error << "): each pixel's shading walks its own ray";
		return false;
	}
	return true;
}

/**
 * A kind of frame's program's light pass (LIGHT_PASS) or shading after it (PASSES), built the first time asked for: the kind
 * as it is, but a pixel's later rays' and the mirrors' second go (they walk their own). Null if it won't build (then never).
 */
FirstPersonGpu::State::Program *FirstPersonGpu::State::variantFor(int extras, int which, bool mirrorGo)
{
	if (!extraSamplers || walkBroken)
	{
		return nullptr;
	}
	const int kind = (extras & ~(4 | (mirrorGo ? 0 : 64) | 1024 | 2048 | 4096 | 8192 | 32768 | 65536)) | which;
	auto found = variantPrograms.find(kind);
	if (found == variantPrograms.end())
	{
		found = variantPrograms.emplace(kind, Program()).first;
		if (!build(found->second, false, kind))
		{
			Log(LOG_INFO) << "OpenXcom3D GPU: no " << (which == 2048 ? "light pass" : which == 8192 ? "lamp pass" : which == 32768 ? "mirror pass" : "shading on the passes' findings")
				<< " for this kind of frame on this card";
			found->second.id = 0;
		}
	}
	return found->second.id ? &found->second : nullptr;
}

/**
 * The light pass: every shadow test the shading makes (the sun's rays, "Soft sun shadows": four; the lamps', the
 * flashlight's, the flares', the coloured lights') and each pixel's crease ("Ambient occlusion"), done by a program built
 * from the same kind of frame's shading with nothing else to show (LIGHT_PASS: the compiler leaves the colours out), on the
 * walk pass's findings: the tests' answers in order, a bit each, and the crease, into a picture of the rays' size on the
 * unit BufferCount + 8, for the shading after it (PASSES) to take instead of walking: that shading has no walk in it at
 * all, and a card runs it with far fewer registers (2026-12-11, X-Com Files' downtown, first person at 2304x1440: the
 * shading with walks 18.9 ms, without 4.5). After walkFirst, whose findings must be bound. The framebuffer bound before is
 * bound again.
 * @param rays The frame as the rays' program has it.
 * @param columns The rays' picture's width, a pixel a ray.
 * @param rows ... its height.
 * @return Lit: the shading may take it.
 */
bool FirstPersonGpu::State::lightFirst(const Frame &rays, int columns, int rows, int extras)
{
	// With both effects disabled the shading pass has no light texture to
	// read. Keep its cheaper program and the walk results, but skip a full
	// screen pass and the 3DIso history traffic on shared-memory GPUs.
	if (!rays.shadows && !rays.ambientOcclusion)
	{
		lampsPassed = lightKept = false;
		return true;
	}
	// (The lean light pass where it can: first person's plain frame, its rays from the eye; else the one built from the
	// whole shading. OPENXCOM3D_GPU_LEAN_LIGHT=0: that one, to compare.)
	static const char *const leanAsked = getenv("OPENXCOM3D_GPU_LEAN_LIGHT");
	// (3DIso turned, and on the card whole, too: its rays started as shadeRay starts them, see LEAN_LIGHT)
	const bool leanWanted = !leanLightBroken && !(leanAsked && std::strcmp(leanAsked, "0") == 0);
	Program *lighting = nullptr;
	if (leanWanted && !lightBroken && lightKept)
	{
		lighting = variantFor(extras | 512, 2048 | 65536); // (keeping 3DIso's shading, see lightPass)
		if (!lighting)
		{
			lightKeptBroken = true;
			lightKept = false;
			Log(LOG_INFO) << "OpenXcom3D GPU: no light pass keeping 3DIso's shading on this card: found every frame";
		}
	}
	else lightKept = false;
	if (!lighting && leanWanted && !lightBroken)
	{
		lighting = variantFor(extras, 2048 | 65536);
		if (!lighting) leanLightBroken = true;
	}
	if (!lighting) lighting = lightBroken ? nullptr : variantFor(extras, 2048);
	if (!lighting || !lightPass(rays, columns, rows, *lighting, false))
	{
		return false;
	}
	// (the lamp pass only in a frame with a ray it would walk, as the shading tests them: the flashlight's, a lamp's at night
	// or under water, a flare's, a coloured light's; none with the setting "Shadows" off, nor for a light with its shadow
	// map, see updateLightMaps: else the shading's tests of them never come)
	lampsPassed = false;
	bool rayWalked = rays.shadows && rays.flashlight != 0 && (!lightMapsOn || flashlightMapRow < 0);
	if (rays.shadows && rays.colors && (rays.colors->night > 0.3f || rays.colors->underwater))
	{
		for (int lamp = 0; lamp < std::min(rays.lampCount, 16) && !rayWalked; ++lamp) rayWalked = !lightMapsOn || lampMapRow[lamp] < 0;
	}
	for (int flare = 0; flare < std::min(rays.flareCount, 8) && rays.shadows && !rayWalked; ++flare) rayWalked = !lightMapsOn || flareMapRow[flare] < 0;
	for (int light = 0; light < (rays.palette ? std::clamp(rays.colorLightCount, 0, 16) : 0) && rays.shadows && !rayWalked; ++light)
	{
		rayWalked = !lightMapsOn || colorLightMapRow[light] < 0;
	}
	if (rayWalked)
	{
		stages.begin(StageLampPass);
		Program *const lamping = variantFor(extras, 8192);
		if (!lamping || !lightPass(rays, columns, rows, *lamping, true))
		{
			return false;
		}
		lampsPassed = true;
	}
	return true;
}

/**
 * One light pass (see lightFirst) into the light passes' picture of the rays' size (made the first time; the light pass's
 * findings in its first two numbers, the lamp pass's in the other two: a Mac's program reads sixteen textures at most), bound
 * on its unit after (BufferCount + 8). The framebuffer bound before is bound again.
 */
bool FirstPersonGpu::State::lightPass(const Frame &rays, int columns, int rows, Program &lighter, bool lamps)
{
	const int unit = BufferCount + 8;
	Gl::Int bound = 0;
	Gl::GetIntegerv(0x8CA6, &bound); // (GL_DRAW_FRAMEBUFFER_BINDING: before a new target's is made and bound)
	LightTarget &target = passesAt(columns, rows).light;
	if (!target.framebuffer)
	{
		Gl::GenFramebuffers(1, &target.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
		Gl::GenTextures(1, &target.picture);
		Gl::ActiveTexture(Gl::TEXTURE0 + unit);
		Gl::BindTexture(Gl::TEXTURE_2D, target.picture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA32UI, columns, rows, 0, Gl::RGBA_INTEGER, Gl::UNSIGNED_INT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, target.picture, 0);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			lightBroken = true;
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, (Gl::UInt)bound);
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't keep the light passes' findings: each pixel's shading walks its own shadows";
			return false;
		}
	}
	Program *const shading = program;
	program = &lighter;
	Gl::UseProgram(lighter.id);
	setScene(rays);
	setSunMap();
	Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
	Gl::Uniform1i(location("uWalked"), 1);
	// Advance the history only in the pass that writes it. Supersampling and
	// fallback shaders can skip this pass for several frames while the camera moves.
	const bool keptHere = lightKept && !lamps;
	if (keptHere) keepIsoShading(rays, columns, rows);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	const int keptDrawn = isoKept.latest == 0 ? 1 : 0;
	if (keptHere)
	{
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, isoKept.textures[keptDrawn], 0);
		const Gl::Enum six[6] = { Gl::COLOR_ATTACHMENT0, Gl::NONE, Gl::NONE, Gl::NONE, Gl::NONE, Gl::COLOR_ATTACHMENT0 + 5 };
		Gl::DrawBuffers(6, six);
	}
	else Gl::DrawBuffers(1, one);
	Gl::ColorMask(!lamps, !lamps, lamps, lamps); // (each pass its own two numbers)
	Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
	Gl::ColorMask(1, 1, 1, 1);
	if (keptHere)
	{
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, 0, 0);
		Gl::DrawBuffers(1, one);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 5);
		Gl::BindTexture(Gl::TEXTURE_2D, 0);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	}
	program = shading;
	Gl::UseProgram(shading->id);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, (Gl::UInt)bound);
	Gl::ActiveTexture(Gl::TEXTURE0 + unit);
	Gl::BindTexture(Gl::TEXTURE_2D, target.picture);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	const Gl::Enum error = Gl::GetError();
	if (keptHere) isoKept.latest = error == Gl::NoError ? keptDrawn : -1;
	if (error != Gl::NoError)
	{
		lightBroken = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: a light pass failed (GL error " << error << "): each pixel's shading walks its own shadows";
		return false;
	}
	return true;
}

/**
 * The number the shader knows a solid mask by, sending it up the first time.
 */
Uint32 FirstPersonGpu::State::solidId(FirstPersonView::SolidRows solid)
{
	if (!solid)
	{
		return 0;
	}
	const auto known = solidIds.find(solid);
	if (known != solidIds.end())
	{
		return known->second;
	}
	const Uint32 id = (Uint32)solidIds.size() + 1;
	solidIds[solid] = id;
	solidRows.resize((size_t)(id + 1) * MaskRows);
	std::memcpy(&solidRows[(size_t)id * MaskRows], solid, MaskRows * 2);
	solidsChanged = true;
	// (its first surfaces, see drawFirstSurfaces)
	if (maskSurfaces.size() <= id) maskSurfaces.resize(id + 1, { 0, 0 });
	const Uint32 first = (Uint32)(surfaceCorners.size() / 4);
	maskFaces(solid, surfaceCorners);
	maskSurfaces[id] = { first, (Uint32)(surfaceCorners.size() / 4) - first };
	surfacesChanged = true;
	return id;
}

/**
 * Packs the frame's tile snapshot into four texels (sixteen numbers) a tile:
 *  0: parts 0 and 1's model numbers | parts 2 and 3's | the box round the solid voxels (five bits
 *     each: min x, y, z, max x, y, z; bit 30: there is a box) | the solid mask's number
 *  1: light | seen << 8 | emissive << 16 | ufoGlow << 24 | the two door swings (+1, sixteen bits each) |
 *     discovered | smoke << 8 | burning << 16 | roofed << 17 | a door seen in the west wall << 18, the north wall << 19 (3DIso) | top lining << 24 |
 *     water at the map edge (bottom level) | palette groups of water on the floor << 16
 *  2: the parts' next frames: 0 and 1's model numbers | 2 and 3's | which UFO's light reaches it (+1) | its pulse phase and marks << 8 ;
 *     its west wall's paint (+1) | its north wall's << 16
 *  3: its craft's mirror (+1) | (free)
 */
void FirstPersonGpu::State::encodeTiles(const Frame &frame)
{
	const size_t count = (size_t)frame.size[0] * frame.size[1] * frame.size[2], perLevel = (size_t)frame.size[0] * frame.size[1];
	if (lastParts.size() != count || !std::equal(frame.size, frame.size + 3, encodedSize))
	{
		// Equal tile counts need not have the same XYZ coordinates.
		std::copy(frame.size, frame.size + 3, encodedSize);
		lastParts.assign(count, { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr });
		lastSolid.assign(count, nullptr);
		tileUints.assign(count * TileUints, 0);
		tilesWhole = true;
		surfaceKeys.clear(); // (every tile's key found afresh, see groupSurfaceTiles)
	}
	// (Each tile's numbers made into a copy and compared with what they were: only the runs of tiles that changed are sent,
	// see draw. Sent whole, 4 MB a frame on X-Com Files' downtown, compared and copied whole too, whatever changed.)
	// (Only the tiles the view read anew, where the last frame encoded was the same view's: no other tile's snapshot changed,
	// see FirstPersonView::snapshotTiles; a still 3DIso picture compared a few hundred tiles, not the map's 64,000: a player,
	// GitHub issue #309.)
	const size_t MostRuns = 256, RunGap = 64;
	const bool listed = frame.changedTiles && frame.tilesOf == tilesEncodedOf && !tilesWhole;
	tilesEncodedOf = frame.tilesOf;
	tilesListed = listed;
	++encodes;
	const size_t steps = listed ? frame.changedTiles->size() : count;
	for (size_t step = 0; step < steps; ++step)
	{
		const size_t index = listed ? (size_t)(*frame.changedTiles)[step] : step;
		if (index >= count) continue;
		const FirstPersonView::TileView &tile = frame.tiles[index];
		Uint32 *const kept = &tileUints[index * TileUints];
		Uint32 uints[TileUints];
		std::memcpy(uints, kept, sizeof(uints));
		// The parts' and the mask's numbers: looked up only when the tile shows other ones than last frame.
		std::array<const FirstPersonView::VoxelModel*, 8> &parts = lastParts[index];
		if (std::memcmp(&parts[0], tile.part, sizeof(tile.part)) != 0)
		{
			for (int part = 0; part < 4; ++part) parts[part] = tile.part[part];
			uints[0] = modelId(parts[0]) | modelId(parts[1]) << 16;
			uints[1] = modelId(parts[2]) | modelId(parts[3]) << 16;
		}
		if (std::memcmp(&parts[4], tile.next, sizeof(tile.next)) != 0)
		{
			for (int part = 0; part < 4; ++part) parts[4 + part] = tile.next[part];
			uints[8] = modelId(parts[4]) | modelId(parts[5]) << 16;
			uints[9] = modelId(parts[6]) | modelId(parts[7]) << 16;
		}
		if (lastSolid[index] != tile.solid)
		{
			lastSolid[index] = tile.solid;
			uints[3] = solidId(tile.solid);
		}
		const bool box = tile.max[0] >= tile.min[0] && tile.solid;
		uints[2] = !box ? 0 : (0x40000000u | (tile.min[0] & 31) | (tile.min[1] & 31) << 5 | (tile.min[2] & 31) << 10
			| (tile.max[0] & 31) << 15 | (tile.max[1] & 31) << 20 | (Uint32)(tile.max[2] & 31) << 25);
		uints[4] = tile.light | tile.seen << 8 | tile.emissive << 16 | (Uint32)tile.ufoGlow << 24;
		uints[5] = (Uint32)(tile.swing[0] + 1) | (Uint32)(tile.swing[1] + 1) << 16;
		uints[6] = (tile.discovered ? 1 : 0) | tile.smoke << 8 | (tile.burning ? 1 << 16 : 0) | (frame.roofed[index] ? 1 << 17 : 0) | (Uint32)(tile.seenDoors & 6) << 17;
		if (frame.topLining && index >= count - perLevel) uints[6] |= (Uint32)frame.topLining[index - (count - perLevel)] << 24;
		uints[7] = index < perLevel && frame.waterAtEdge ? frame.waterAtEdge[index] : 0;
		// The map painter only needs the water colours, not the voxel model.
		if (parts[0]) uints[7] |= Uint32(parts[0]->waterGroups()) << 16;
		uints[10] = (frame.ufoOfTile ? frame.ufoOfTile[index] : 0) | (frame.ufoPhaseOfTile ? frame.ufoPhaseOfTile[index] << 8 : 0)
			| (frame.ufoPartsOfTile ? (Uint32)frame.ufoPartsOfTile[index] << 16 : 0);
		// (Each wall's paint while the wall stands as it was found, in whichever frame of its animation; not its rubble. See
		// FirstPersonView::showsWall.)
		Uint32 paints = 0;
		for (int side = 0; frame.wallPaintOf && side < 2; ++side)
		{
			const Uint16 paint = frame.wallPaintOf[index * 2 + side];
			if (paint && paint <= frame.wallPaintCount && FirstPersonView::showsWall(tile.part[1 + side], /* (the west wall, the north wall) */ frame.wallPaints[paint - 1].wall)) paints |= (Uint32)paint << (16 * side);
		}
		uints[11] = paints;
		uints[12] = frame.mirrorOfTile ? (Uint32)(frame.mirrorOfTile[index] + 1) : 0;
		if (std::memcmp(uints, kept, sizeof(uints)) == 0) continue;
		std::memcpy(kept, uints, sizeof(uints));
		// (its key among the first surfaces, which only a tile that changed can change: see groupSurfaceTiles)
		if (surfaceKeys.size() == count)
		{
			const Uint32 key = uints[5] != 0 ? 1 : uints[3] != 0 ? uints[3] + 1 : 0;
			if (key != surfaceKeys[index])
			{
				surfaceKeys[index] = key;
				surfaceTilesChanged = true;
			}
		}
		if (tilesWhole) continue;
		if (!tileRuns.empty() && index - tileRuns.back().second <= RunGap) tileRuns.back().second = index;
		else if (tileRuns.size() < MostRuns) tileRuns.push_back({ index, index });
		else tilesWhole = true;
	}
}

/**
 * The scene's colour tables, rows of 256 bytes: 0-8 the haze's steps, 9 through glass, 10 unseen
 * terrain's tone, 11 a flare's red; 12 the scene's single colours (the sky's 32, the clouds' 8,
 * then the rest, in the order of the shader's Scene... constants); 13 which colours are all but
 * black, 14 on a colour's steps to black (darkFade), each colour's brightness (the relief's), each colour 1 .. 15 shades darker
 * (SceneColors::shaded) and which of those are the colour itself darkened (two rows, SceneColors::shadedKept); then fourteen rows
 * for each UFO: its inner and outer tints, and its twelve soft tints.
 */
void FirstPersonGpu::State::encodeTables(const Frame &frame)
{
	const FirstPersonView::SceneColors &colors = *frame.colors;
	const size_t ufoCount = frame.ufos ? frame.ufos->size() : 0;
	tables.assign((TableRows + ufoCount * UfoTableRows) * 256, 0);
	std::memcpy(&tables[0], colors.hazeTint, 9 * 256);
	std::memcpy(&tables[9 * 256], colors.glassTint, 256);
	std::memcpy(&tables[10 * 256], colors.unseenTint, 256);
	std::memcpy(&tables[11 * 256], colors.flareTint, 256);
	Uint8 *scene = &tables[12 * 256];
	std::memcpy(scene, colors.sky, 32);
	std::memcpy(scene + 32, colors.cloud, 8);
	const Uint8 rest[] = { colors.haze, colors.star, colors.moon, colors.sun, colors.tapeYellow, colors.tapeBlack, colors.post, colors.faintStar,
		colors.earth[0], colors.earth[1], colors.earth[2], colors.earth[3], colors.unexplored, colors.rock,
		frame.waterColors[0], frame.waterColors[1], frame.waterColors[2], frame.rockBase };
	std::memcpy(scene + 40, rest, sizeof(rest));
	std::memcpy(&tables[13 * 256], frame.black, 256);
	std::memcpy(&tables[14 * 256], colors.darkFade, FirstPersonView::DarkFadeSteps * 256);
	// (Each colour's brightness: the height the setting "Surface relief" reads a face's drawing by.)
	if (frame.palette)
	{
		Uint8 *brightness = &tables[(14 + FirstPersonView::DarkFadeSteps) * 256];
		for (int index = 0; index < 256; ++index)
		{
			const SDL_Color &color = frame.palette[index];
			brightness[index] = (Uint8)(color.r * 0.3f + color.g * 0.59f + color.b * 0.11f + 0.5f);
		}
	}
	std::memcpy(&tables[(15 + FirstPersonView::DarkFadeSteps) * 256], colors.shaded, 15 * 256);
	std::memcpy(&tables[(30 + FirstPersonView::DarkFadeSteps) * 256], colors.shadedKept, 2 * 256);
	for (size_t ufo = 0; ufo < ufoCount; ++ufo)
	{
		const auto &spot = (*frame.ufos)[ufo];
		static_assert(sizeof(spot.tint) + sizeof(spot.softTint) == UfoTableRows * 256, "UFO tint rows must match the shader");
		Uint8 *rows = &tables[(TableRows + ufo * UfoTableRows) * 256];
		std::memcpy(rows, spot.tint, sizeof(spot.tint));
		std::memcpy(rows + sizeof(spot.tint), spot.softTint, sizeof(spot.softTint));
	}
}

/**
 * What several rays a pixel blend with (setting "Supersampling"): the palette's 256 colours, red,
 * green and blue each, then for every colour of a 32 x 32 x 32 cube the palette colour nearest
 * to it (never colour 0, the transparent one). The shader mixes its rays' colours and looks the
 * mix up here. Made and sent again only when the palette is another one.
 */
void FirstPersonGpu::State::sendBlend(const Frame &frame)
{
	std::array<Uint8, 768> rgb;
	for (int color = 0; color < 256; ++color)
	{
		rgb[color * 3] = frame.palette[color].r;
		rgb[color * 3 + 1] = frame.palette[color].g;
		rgb[color * 3 + 2] = frame.palette[color].b;
	}
	if (!blendBytes.empty() && std::equal(rgb.begin(), rgb.end(), blendBytes.begin()))
	{
		return;
	}
	auto &blend = blendBytes;
	blend.resize(BlendBytes);
	std::copy(rgb.begin(), rgb.end(), blend.begin());
	for (int cell = 0; cell < 32768; ++cell)
	{
		const int red = (cell >> 10) * 8 + 4, green = ((cell >> 5) & 31) * 8 + 4, blue = (cell & 31) * 8 + 4;
		int nearest = 1, nearestDistance = 1 << 30;
		for (int color = 1; color < 256; ++color)
		{
			const int dRed = red - blend[color * 3], dGreen = green - blend[color * 3 + 1], dBlue = blue - blend[color * 3 + 2];
			const int distance = dRed * dRed + dGreen * dGreen + dBlue * dBlue;
			if (distance < nearestDistance) { nearestDistance = distance; nearest = color; }
		}
		blend[768 + cell] = (Uint8)nearest;
	}
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Blend]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)blend.size(), blend.data(), Gl::DYNAMIC_DRAW);
	tablesSent.clear();
}

/**
 * The wall paints, a texel each: the wall's model | the donor's | donorWest | openEnd << 1 |
 * kind << 8 | paintGroup << 16 | the wall's min x | min y << 8.
 */
void FirstPersonGpu::State::sendWallPaints(const Frame &frame)
{
	wallPaintTexels.assign((size_t)std::max(1, frame.wallPaintCount) * 4, 0);
	for (int index = 0; index < frame.wallPaintCount; ++index)
	{
		const WallPaint &paint = frame.wallPaints[index];
		Uint32 *texel = &wallPaintTexels[(size_t)index * 4];
		texel[0] = modelId(paint.wall);
		if (paint.donorTile >= 0)
		{
			// (a display's show across the room: the frame it shows now | the next << 16; 0 once it is gone)
			const FirstPersonView::TileView &donorView = frame.tiles[paint.donorTile];
			const FirstPersonView::VoxelModel *now = donorView.part[paint.donorPart], *later = donorView.next[paint.donorPart];
			texel[1] = !FirstPersonView::showsWall(now, paint.donor) ? 0 : modelId(now) | (FirstPersonView::showsWall(later, paint.donor) ? modelId(later) << 16 : 0);
		}
		else
		{
			texel[1] = modelId(paint.donor);
		}
		texel[2] = (paint.donorWest ? 1 : 0) | (paint.openEnd ? 2 : 0) | (Uint32)paint.kind << 8 | (Uint32)paint.paintGroup << 16;
		texel[3] = paint.wall->min[0] | (Uint32)paint.wall->min[1] << 8;
	}
	if (wallPaintTexels != wallPaintTexelsSent)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[WallPaints]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(wallPaintTexels.size() * 4), wallPaintTexels.data(), Gl::DYNAMIC_DRAW);
		wallPaintTexelsSent = wallPaintTexels;
	}
}

/**
 * The crafts' mirrors, as one row of numbers: sixteen for each mirror (lo[3], size[3], sum[2],
 * symmetric[2] (2: one of our own crafts; 3 | its hull colour << 8: our own craft that doesn't mirror that way, its pos rows
 * then its far skin, see FirstPersonView::mirroredColor), then per axis where its start, pos and outer rows begin in this row), then all
 * their rows. Put together every frame (some hundreds of numbers) and sent only when they are
 * other numbers than the card has: told by what they hold, not by where the view keeps them (a
 * mirror made anew in the same memory looked unchanged by its addresses, and the card kept the
 * old one).
 */
void FirstPersonGpu::State::sendMirrors(const Frame &frame)
{
	std::vector<Sint32> &numbers = mirrorScratch;
	numbers.assign((size_t)std::max(1, frame.mirrorCount) * 16, 0);
	for (int index = 0; index < frame.mirrorCount; ++index)
	{
		const Mirror &mirror = frame.mirrors[index];
		const Sint32 hullAlone = mirror.ownCraft && mirror.hull ? 3 | (Sint32)mirror.hull << 8 : 0;
		Sint32 header[16] = { mirror.lo[0], mirror.lo[1], mirror.lo[2], mirror.size[0], mirror.size[1], mirror.size[2], mirror.sum[0], mirror.sum[1],
			mirror.symmetric[0] ? (mirror.ownCraft ? 2 : 1) : hullAlone, mirror.symmetric[1] ? (mirror.ownCraft ? 2 : 1) : hullAlone };
		for (int axis = 0; axis < 2; ++axis)
		{
			header[10 + axis * 3] = (Sint32)numbers.size();
			numbers.insert(numbers.end(), mirror.start[axis], mirror.start[axis] + mirror.startCount[axis]);
			header[11 + axis * 3] = (Sint32)numbers.size();
			numbers.insert(numbers.end(), mirror.pos[axis], mirror.pos[axis] + mirror.posCount[axis]);
			header[12 + axis * 3] = (Sint32)numbers.size();
			numbers.insert(numbers.end(), mirror.outer[axis], mirror.outer[axis] + mirror.outerCount[axis]);
		}
		std::copy(header, header + 16, numbers.begin() + (size_t)index * 16);
	}
	// (Setting "Reflections": behind them the units a mirror shows, in the same row: no buffer more for the shader.)
	mirrorUnitsAt = -1;
	if (frame.mirrorUnits && frame.mirrorUnitNumbers > 0 && numbers.size() + (size_t)frame.mirrorUnitNumbers <= (size_t)maxBufferTexels)
	{
		mirrorUnitsAt = (int)numbers.size();
		numbers.insert(numbers.end(), frame.mirrorUnits, frame.mirrorUnits + frame.mirrorUnitNumbers);
	}
	if (numbers == mirrorNumbers)
	{
		return;
	}
	mirrorNumbers = numbers;
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Mirrors]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(mirrorNumbers.size() * 4), mirrorNumbers.data(), Gl::DYNAMIC_DRAW);
}

/**
 * Sends the models up again, whole, when any was added.
 */
void FirstPersonGpu::State::sendModels()
{
	if (!modelsChanged)
	{
		return;
	}
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[ModelColors]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)modelColors.size(), modelColors.data(), Gl::DYNAMIC_DRAW);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[ModelSides]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)modelSides.size(), modelSides.data(), Gl::DYNAMIC_DRAW);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Exposed]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)modelExposed.size(), modelExposed.data(), Gl::DYNAMIC_DRAW);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[ModelBits]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(modelBits.size() * 2), modelBits.data(), Gl::DYNAMIC_DRAW);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[ModelInfo]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(modelInfo.size() * 4), modelInfo.data(), Gl::DYNAMIC_DRAW);
	modelsChanged = false;
}

/**
 * 3DIso's original art (research): the store of frames, only what's new in it (all of it when it was begun anew or
 * outgrew the room made for it: twice what it needs then), and its slots with this frame's table after them, when they
 * changed.
 */
void FirstPersonGpu::State::sendIsoArt(const Frame &frame)
{
	if (!frame.isoArt || !frame.isoArtBytes || !frame.isoArtInfo || !frame.isoArtTiles) return;
	const std::vector<Uint8> &bytes = *frame.isoArtBytes;
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[IsoFrames]);
	if (frame.isoArtGeneration != isoGenerationSent || bytes.size() > isoBytesRoom)
	{
		isoBytesRoom = std::max(bytes.size(), std::min<size_t>(std::max<size_t>(1u << 20, bytes.size() * 2), (size_t)maxBufferTexels));
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)isoBytesRoom, nullptr, Gl::DYNAMIC_DRAW);
		if (!bytes.empty()) Gl::BufferSubData(Gl::ARRAY_BUFFER, 0, (Gl::SizeiPtr)bytes.size(), bytes.data());
		isoBytesSent = bytes.size();
		isoGenerationSent = frame.isoArtGeneration;
	}
	else if (bytes.size() > isoBytesSent)
	{
		Gl::BufferSubData(Gl::ARRAY_BUFFER, (Gl::IntPtr)isoBytesSent, (Gl::SizeiPtr)(bytes.size() - isoBytesSent), bytes.data() + isoBytesSent);
		isoBytesSent = bytes.size();
	}
	const auto &info = *frame.isoArtInfo;
	const auto &tiles = *frame.isoArtTiles;
	const size_t count = info.size() + tiles.size();
	if (isoArtTexelsSent.size() == count && std::equal(info.begin(), info.end(), isoArtTexelsSent.begin())
		&& std::equal(tiles.begin(), tiles.end(), isoArtTexelsSent.begin() + info.size())) return;

	isoArtTexelsSent.assign(info.begin(), info.end());
	isoArtTexelsSent.insert(isoArtTexelsSent.end(), tiles.begin(), tiles.end());
	Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[IsoArt]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(count * sizeof(Uint32)), isoArtTexelsSent.data(), Gl::DYNAMIC_DRAW);
}

/**
 * The camera, the settings and the scene's numbers, as the shader's uniforms.
 */
void FirstPersonGpu::State::setScene(const Frame &frame)
{
	const FirstPersonView::SceneColors &colors = *frame.colors;
	Gl::Uniform3i(location("uSize"), frame.size[0], frame.size[1], frame.size[2]);
	Gl::Uniform1f(location("uMaxDistance"), frame.maxDistance);
	Gl::Uniform1f(location("uClipTop"), frame.clipTop);
	Gl::Uniform1f(location("uClipSoftness"), frame.clipSoftness);
	Gl::Uniform1i(location("uIsoTurned"), frame.isoTurned);
	Gl::Uniform1i(location("uOrtho"), frame.ortho);
	Gl::Uniform1i(location("uPrimeOn"), primeOn ? 1 : 0); // (set again for the first program once the first surfaces are drawn)
	Gl::Uniform1i(location("uWalked"), walkedOn ? 1 : 0); // (the same, once the walk pass has walked)
	Gl::Uniform1i(location("uLampsPassed"), lampsPassed ? 1 : 0); // (... and the lamp pass)
	Gl::Uniform3f(location("uOrthoCentre"), frame.orthoCentre[0], frame.orthoCentre[1], frame.orthoCentre[2]);
	Gl::Uniform1f(location("uOrthoSpan"), frame.orthoSpan);
	Gl::Uniform1f(location("uClipBottom"), frame.clipBottom);
	Gl::Uniform1f(location("uCutFade"), frame.cutFade);
	Gl::Uniform1f(location("uUnknownDark"), frame.unknownDark);
	Gl::Uniform1f(location("uDistanceShare"), frame.distanceShare);
	Gl::Uniform1i(location("uIsoArtOn"), frame.isoArt ? 1 : 0);
	Gl::Uniform1i(location("uIsoTilesAt"), frame.isoArt && frame.isoArtInfo ? (Gl::Int)(frame.isoArtInfo->size() / 4) : 0);
	Gl::Uniform1f(location("uIsoVoxelShare"), frame.isoVoxelShare);
	Gl::Uniform2i(location("uIsoMapWhole"), frame.isoMapWhole[0], frame.isoMapWhole[1]);
	Gl::Uniform2f(location("uIsoMapPart"), frame.isoMapPart[0], frame.isoMapPart[1]);
	Gl::Uniform2f(location("uIsoMapStep"), frame.isoMapStep, frame.isoMapStepY);
	Gl::Uniform2i(location("uIsoMapOffset"), frame.isoMapOffset[0], frame.isoMapOffset[1]);
	Gl::Uniform1i(location("uIsoViewLevel"), frame.isoViewLevel);
	Gl::Uniform1i(location("uIsoLowLevel"), frame.isoLowLevel);
	Gl::Uniform1i(location("uIsoNightVision"), frame.isoNightVision);
	Gl::Uniform1i(location("uIsoSmooth"), frame.isoSmooth);
	Gl::Uniform1f(location("uIsoSmoothShare"), frame.isoSmoothShare);
	Gl::Uniform1i(location("uIsoLight"), frame.isoLight);
	Gl::Uniform1i(location("uIsoSwings"), frame.swingCount > 0 ? 1 : 0);
	Gl::Uniform1i(location("uIsoColourLights"), std::clamp(frame.isoColourLights, 0, 16));
	Gl::Uniform3f(location("uEye"), frame.eye[0], frame.eye[1], frame.eye[2]);
	Gl::Uniform3f(location("uForward"), frame.forward[0], frame.forward[1], frame.forward[2]);
	Gl::Uniform3f(location("uRight"), frame.right[0], frame.right[1], frame.right[2]);
	Gl::Uniform3f(location("uUp"), frame.up[0], frame.up[1], frame.up[2]);
	Gl::Uniform2f(location("uHalfPlane"), frame.halfPlaneWidth, frame.halfPlaneHeight);
	Gl::Uniform3f(location("uEyePlane"), frame.eyeAxis[0], frame.eyeAxis[1], frame.eyeFocal);
	Gl::Uniform2f(location("uFovea"), foveaNow ? frame.fovea[0] : 0.0f, foveaNow ? frame.fovea[1] : 0.0f);
	Gl::Uniform1i(location("uFoveaCoarse"), 0); // (castFoveaLayers sets it for each of its goes)
	Gl::Uniform2i(location("uViewSize"), frame.width, frame.height);
	Gl::Uniform2i(location("uDitherShift"), frame.ditherShift[0], frame.ditherShift[1]);
	Gl::Uniform1i(location("uPixelSize"), frame.pixelSize);
	Gl::Uniform1i(location("uGoggles"), frame.goggles);
	Gl::Uniform1f(location("uGhostScale"), frame.ghostScale);
	Gl::Uniform1i(location("uSeeThroughCrops"), frame.seeThroughCrops ? 1 : 0);
	Gl::Uniform1i(location("uSky"), frame.sky);
	Gl::Uniform1i(location("uUnderwater"), colors.underwater ? 1 : 0);
	Gl::Uniform1i(location("uShadeBackdrop"), ShadeLastIsBackdrop ? 1 : 0);
	Gl::Uniform1i(location("uOvercast"), colors.overcast ? 1 : 0);
	Gl::Uniform1i(location("uHasLining"), frame.topLining ? 1 : 0);
	Gl::Uniform1i(location("uEnclosed"), frame.enclosed ? 1 : 0);
	Gl::Uniform1i(location("uSurfaceLevel"), frame.surfaceLevel);
	Gl::Uniform1i(location("uAmbient"), colors.ambient);
	Gl::Uniform1i(location("uFogOfWar"), frame.fogOfWar);
	Gl::Uniform1i(location("uUnseenTerrain"), frame.unseenTerrain);
	Gl::Uniform1i(location("uHaze"), frame.haze);
	Gl::Uniform1i(location("uShadows"), frame.shadows ? 1 : 0);
	Gl::Uniform1i(location("uSmoothLighting"), frame.smoothLighting ? 1 : 0);
	Gl::Uniform1i(location("uDiscreetEdge"), frame.discreetEdge ? 1 : 0);
	Gl::Uniform1i(location("uSoftShadows"), frame.softShadows ? 1 : 0);
	Gl::Uniform1i(location("uAllLightShadows"), frame.allLightShadows ? 1 : 0);
	Gl::Uniform1i(location("uAmbientOcclusion"), frame.ambientOcclusion ? 1 : 0);
	Gl::Uniform1i(location("uSmoothLight"), frame.smoothLight && frame.palette ? 1 : 0);
	Gl::Uniform1i(location("uReflections"), frame.reflections && frame.palette ? 1 : 0);
	Gl::Uniform1i(location("uLiquidScreens"), frame.liquidScreens ? 1 : 0);
	Gl::Uniform1i(location("uMirrorUnits"), mirrorUnitsAt);
	// (where the program has them, see kindsInOneProgram; not where no ray can find any light in the air: smoke all out of the
	// shafts' reach on land, see FirstPersonViewGpu.cpp's fillFrame. The frame still has them: the frame put together takes the
	// rays' full colours over the smoke as ever.)
	Gl::Uniform1i(location("uLightShaftsOn"), frame.lightShafts && (frame.shaftAir > 0.0f || frame.shaftSmokeNear) ? 1 : 0);
	Gl::Uniform1i(location("uShaftSmoke"), frame.shaftSmoke ? 1 : 0);
	Gl::Uniform1f(location("uShaftAir"), frame.shaftAir);
	const int colorLightCount = frame.palette ? std::clamp(frame.colorLightCount, 0, 16) : 0;
	Gl::Uniform1i(location("uColorLightCount"), colorLightCount);
	if (colorLightCount > 0)
	{
		float places[16][4], hues[16][4];
		for (int light = 0; light < colorLightCount; ++light)
		{
			std::copy(frame.colorLights[light], frame.colorLights[light] + 4, places[light]);
			std::copy(frame.colorLights[light] + 4, frame.colorLights[light] + 8, hues[light]);
		}
		Gl::Uniform4fv(location("uColorLightAt"), colorLightCount, &places[0][0]);
		Gl::Uniform4fv(location("uColorLightOf"), colorLightCount, &hues[0][0]);
	}
	Gl::Uniform1i(location("uGroundModel"), (Gl::Int)modelId(frame.groundModel));
	Gl::Uniform1i(location("uWaterModel"), (Gl::Int)modelId(frame.waterModel));
	Gl::Uniform1i(location("uHullModel"), (Gl::Int)modelId(frame.hullModel));
	Gl::Uniform1i(location("uHullAcross"), frame.hullAcross);
	Gl::Uniform1f(location("uNight"), colors.night);
	Gl::Uniform1f(location("uCloudTime"), colors.cloudTime);
	Gl::Uniform2f(location("uFanTurn"), colors.fanCos, colors.fanSin);
	Gl::Uniform1f(location("uAnimationBlend"), frame.animationBlend);
	Gl::Uniform1f(location("uSightView"), frame.sightView);
	Gl::Uniform1f(location("uSightMod"), frame.sightMod);
	Gl::Uniform1fv(location("uFaceShade"), 6, colors.faceShade);
	Gl::Uniform1fv(location("uIndoorFaceShade"), 6, colors.indoorFaceShade);
	Gl::Uniform3f(location("uSunDir"), colors.sunDir[0], colors.sunDir[1], colors.sunDir[2]);
	Gl::Uniform3f(location("uShadingDir"), colors.shadingDir[0], colors.shadingDir[1], colors.shadingDir[2]);
	Gl::Uniform1f(location("uShadingTurn"), colors.shadingTurn);
	Gl::Uniform1f(location("uRelief"), frame.relief);
	Gl::Uniform1i(location("uMetal"), frame.metal);
	Gl::Uniform3f(location("uMoonDir"), colors.moonDir[0], colors.moonDir[1], colors.moonDir[2]);
	Gl::Uniform1fv(location("uWaveSteps"), 18, frame.waveSteps);
	Gl::Uniform4fv(location("uLamps"), 16, &frame.lamps[0][0]);
	Gl::Uniform1i(location("uLampCount"), frame.lampCount);
	Gl::Uniform1i(location("uFlashlight"), frame.flashlight);
	Gl::Uniform3f(location("uFlashlightPos"), frame.flashlightPos[0], frame.flashlightPos[1], frame.flashlightPos[2]);
	Gl::Uniform3f(location("uForwardInVoxels"), frame.forwardInVoxels[0], frame.forwardInVoxels[1], frame.forwardInVoxels[2]);
	Gl::Uniform4fv(location("uFlares"), 8, &frame.flares[0][0]);
	Gl::Uniform1fv(location("uFlareFlicker"), 8, frame.flareFlicker);
	Gl::Uniform1i(location("uFlareCount"), frame.flareCount);
	Gl::Uniform1i(location("uBlendAt"), (Gl::Int)tables.size());
	setLightMaps();
	Gl::Uniform1f(location("uMuzzleFlashLight"), frame.muzzleFlashLight);
	Gl::Uniform1i(location("uUfoLightsOn"), frame.ufoLightsOn ? 1 : 0);
	Gl::Uniform1i(location("uWallPaint"), frame.wallPaintOf ? frame.wallPaint : 0);
	Gl::Uniform1fv(location("uUfoPulse"), 32, frame.ufoPulse);
	Gl::Uniform1f(location("uUfoBreath"), frame.ufoBreath);
	Gl::Uniform1fv(location("uUfoFaceShade"), 64, frame.ufoFaceShade);
	Gl::Uniform1fv(location("uUfoRoofedFaceShade"), 64, frame.ufoRoofedFaceShade);
	Gl::Uniform3f(location("uMuzzleFlashPos"), frame.muzzleFlashPos[0], frame.muzzleFlashPos[1], frame.muzzleFlashPos[2]);
	float swingA[MaxSwings * 4] = {}, swingB[MaxSwings * 4] = {};
	for (int swing = 0; swing < std::min(frame.swingCount, MaxSwings); ++swing)
	{
		const FirstPersonView::DoorSwing &door = frame.swings[swing];
		const float a[4] = { door.hinge[0], door.hinge[1], door.dir[0], door.dir[1] };
		const float b[4] = { door.z0, door.z1, (float)modelId(door.model), door.westWall ? 1.0f : 0.0f };
		std::copy(a, a + 4, swingA + swing * 4);
		std::copy(b, b + 4, swingB + swing * 4);
	}
	Gl::Uniform4fv(location("uSwingA"), MaxSwings, swingA);
	Gl::Uniform4fv(location("uSwingB"), MaxSwings, swingB);
}

/**
 * Makes the pictures the rays are drawn into (colour, depth, glow, and for the check what each
 * ray met) of the size asked the ones drawn into now; made the first time a size is asked for,
 * then kept (a few sizes: when there are many, all are made anew).
 */
bool FirstPersonGpu::State::setTargets(int width, int height, int results, int layer)
{
	Targets &sized = targets[{ width, height, layer }];
	if (!sized.framebuffer || (results && sized.results != results))
	{
		if (sized.framebuffer)
		{
			freeTargets(sized);
		}
		Gl::GenFramebuffers(1, &sized.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, sized.framebuffer);
		Gl::GenTextures(5, sized.textures);
		const Gl::Enum internal[5] = { Gl::R8UI, Gl::R32F, Gl::R8UI, Gl::RGBA8, results == 2 ? Gl::R32UI : Gl::RGBA32UI },
			format[5] = { Gl::RED_INTEGER, Gl::RED, Gl::RED_INTEGER, Gl::RGBA, results == 2 ? Gl::RED_INTEGER : Gl::RGBA_INTEGER },
			type[5] = { Gl::UNSIGNED_BYTE, Gl::FLOAT, Gl::UNSIGNED_BYTE, Gl::UNSIGNED_BYTE, Gl::UNSIGNED_INT };
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		for (int which = 0; which < (results ? 5 : 4); ++which)
		{
			Gl::BindTexture(Gl::TEXTURE_2D, sized.textures[which]);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)internal[which], width, height, 0, format[which], type[which], nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + which, Gl::TEXTURE_2D, sized.textures[which], 0);
		}
		sized.results = results;
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			return false;
		}
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, sized.framebuffer);
	const Gl::Enum drawn[5] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4 };
	Gl::DrawBuffers(results ? 5 : 4, drawn);
	return true;
}

// Only evict between frames. Switching back to layer zero during supersampling,
// foveation or upscaling still needs the textures from the previous passes.
void FirstPersonGpu::State::trimTargets()
{
	if (targets.size() > 80)
	{
		if (!packed.on) readPending(nullptr);
		for (auto &entry : targets) freeTargets(entry.second);
		targets.clear();
	}
	if (passTargets.size() > 6)
	{
		auto oldest = passTargets.begin();
		for (auto it = passTargets.begin(); it != passTargets.end(); ++it)
			if (encodes - it->second.used > encodes - oldest->second.used) oldest = it;
		const PassTargets &p = oldest->second;
		const Gl::UInt textures[] = { p.surface.picture, p.surface.depth, p.walk.hit, p.light.picture };
		const Gl::UInt framebuffers[] = { p.surface.framebuffer, p.walk.framebuffer, p.light.framebuffer };
		Gl::DeleteFramebuffers(3, framebuffers);
		Gl::DeleteTextures(4, textures);
		passTargets.erase(oldest);
	}
}

void FirstPersonGpu::State::freeTargets(Targets &sized)
{
	Gl::DeleteTextures(5, sized.textures);
	if (sized.mirrorRays) Gl::DeleteTextures(1, &sized.mirrorRays);
	Gl::DeleteFramebuffers(1, &sized.framebuffer);
	if (sized.flagsFramebuffer)
	{
		Gl::DeleteTextures(1, &sized.flags);
		Gl::DeleteFramebuffers(1, &sized.flagsFramebuffer);
	}
	sized = Targets();
}

/**
 * Binds, for the first of the two goes of "Reflections" (see castRays), the frame's own pictures of a size together
 * with the picture of the marks (which pixels want a mirror's ray), made the first time it is asked for.
 * @return False if the card won't have it (the frame is then drawn in one go).
 */
bool FirstPersonGpu::State::setMirrorFlags(int width, int height)
{
	Targets &sized = targets[{ width, height, 0 }];
	if (!sized.framebuffer)
	{
		return false;
	}
	if (!sized.flagsFramebuffer)
	{
		Gl::GenTextures(1, &sized.flags);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		Gl::BindTexture(Gl::TEXTURE_2D, sized.flags);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R32UI, width, height, 0, Gl::RED_INTEGER, Gl::UNSIGNED_INT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::GenFramebuffers(1, &sized.flagsFramebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, sized.flagsFramebuffer);
		for (int which = 0; which < 4; ++which)
		{
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + which, Gl::TEXTURE_2D, sized.textures[which], 0);
		}
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 4, Gl::TEXTURE_2D, sized.flags, 0);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			Gl::DeleteTextures(1, &sized.flags);
			Gl::DeleteFramebuffers(1, &sized.flagsFramebuffer);
			sized.flags = sized.flagsFramebuffer = 0;
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, sized.framebuffer);
			return false;
		}
		// (the mirrors' rays beside them, for the mirror pass: a sixth picture, where the card draws into that many)
		Gl::Int drawBuffers = 0, attachments = 0;
		Gl::GetIntegerv(Gl::MAX_DRAW_BUFFERS, &drawBuffers);
		Gl::GetIntegerv(Gl::MAX_COLOR_ATTACHMENTS, &attachments);
		if (drawBuffers >= 6 && attachments >= 6)
		{
			Gl::GenTextures(1, &sized.mirrorRays);
			Gl::BindTexture(Gl::TEXTURE_2D, sized.mirrorRays);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA32UI, width, height, 0, Gl::RGBA_INTEGER, Gl::UNSIGNED_INT, nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, sized.mirrorRays, 0);
			if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
			{
				Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, 0, 0);
				Gl::DeleteTextures(1, &sized.mirrorRays);
				sized.mirrorRays = 0;
			}
		}
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, sized.flagsFramebuffer);
	const Gl::Enum drawn[5] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4 };
	Gl::DrawBuffers(5, drawn);
	return true;
}

/**
 * Draws the picture-wide triangle into the pictures bound for drawing (the framebuffer's first `pictures` attachments),
 * every pixel of each written by it; or, where the rays are thinned for "VR foveation", the pixels left out are never
 * looked at (see FoveaFillSource, which reads only the ones that got a ray).
 * OPENXCOM3D_GPU_FORGET_TARGETS (OpenGL ES): the card is first told that their old contents aren't needed. A
 * tile-based chip (a headset's) draws a picture tile by tile in a small fast memory of its own, and unless it is told
 * otherwise it first fetches what the picture held into that memory, for every tile and every attachment, though all of
 * it is then drawn over: time spent for nothing, a pass with four pictures four times over. The picture drawn is the
 * same either way. (A desktop's card draws straight into the picture and has nothing to fetch.)
 * @param pictures How many pictures are bound for drawing.
 */
void FirstPersonGpu::State::drawOver(int pictures)
{
	if (forgetsTargets)
	{
		static const Gl::Enum attachments[5] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4 };
		Gl::InvalidateFramebuffer(Gl::FRAMEBUFFER, std::min(pictures, 5), attachments);
	}
	Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
}

/**
 * Reads one of the pictures just drawn back into the view's memory. OpenGL gives each in the
 * form asked for. OpenGL ES gives a picture of whole numbers only as four 32-bit numbers a
 * pixel, a picture of fractions as four of those, and colours red first, unless the driver
 * offers the narrow form itself (it says which one form more it has): so there the picture is
 * read wide into readScratch and narrowed here, where it must be.
 * @param attachment Which picture (0 colour, 1 depth, 2 glow, 3 full colour, 4 results).
 * @param width Its width, in pixels.
 * @param height Its height.
 * @param kind What it holds: 0 a byte a pixel, 1 a float, 2 full colour (wanted blue first), 3 four 32-bit numbers, 4 one.
 * @param pixels Where to.
 * @param rowLength The memory's row length, in pixels.
 */
namespace
{
/// The pictures' formats as they are read back, by kind (see readPicture): palette colours, depths, full colours, the
/// check's results, 3DIso's results.
const Gl::Enum ReadFormats[5] = { Gl::RED_INTEGER, Gl::RED, Gl::BGRA, Gl::RGBA_INTEGER, Gl::RED_INTEGER };
const Gl::Enum ReadTypes[5] = { Gl::UNSIGNED_BYTE, Gl::FLOAT, Gl::UNSIGNED_INT_8_8_8_8_REV, Gl::UNSIGNED_INT, Gl::UNSIGNED_INT };
}

void FirstPersonGpu::State::readPicture(int attachment, int width, int height, int kind, void *pixels, int rowLength)
{
	const Gl::Enum *const formats = ReadFormats, *const types = ReadTypes;
	Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0 + attachment);
	bool direct = !context.es() || kind == 3;
	if (!direct && (kind < 2 || kind == 4))
	{
		Gl::Int format = 0, type = 0;
		Gl::GetIntegerv(Gl::IMPLEMENTATION_COLOR_READ_FORMAT, &format);
		Gl::GetIntegerv(Gl::IMPLEMENTATION_COLOR_READ_TYPE, &type);
		direct = (Gl::Enum)format == formats[kind] && (Gl::Enum)type == types[kind];
	}
	if (direct)
	{
		const bool asLies = kind == 2 && trueSwizzled && !context.es(); // (3DIso's full colours, blue first already)
		Gl::PixelStorei(Gl::PACK_ROW_LENGTH, rowLength == width ? 0 : rowLength);
		Gl::ReadPixels(0, 0, width, height, asLies ? Gl::RGBA : formats[kind], asLies ? Gl::UNSIGNED_BYTE : types[kind], pixels);
		Gl::PixelStorei(Gl::PACK_ROW_LENGTH, 0);
		return;
	}
	const size_t count = (size_t)width * height;
	if (kind == 2)
	{
		// Red first, as ES gives colours: into place, then red and blue changed over.
		Gl::PixelStorei(Gl::PACK_ROW_LENGTH, rowLength == width ? 0 : rowLength);
		Gl::ReadPixels(0, 0, width, height, Gl::RGBA, Gl::UNSIGNED_BYTE, pixels);
		Gl::PixelStorei(Gl::PACK_ROW_LENGTH, 0);
		for (int row = 0; row < height; ++row)
		{
			Uint8 *bytes = (Uint8 *)pixels + (size_t)row * rowLength * 4;
			for (int column = 0; column < width; ++column, bytes += 4) std::swap(bytes[0], bytes[2]);
		}
		return;
	}
	readScratch.resize(count * 4);
	Gl::ReadPixels(0, 0, width, height, kind == 1 ? Gl::RGBA : Gl::RGBA_INTEGER, kind == 1 ? Gl::FLOAT : Gl::UNSIGNED_INT, readScratch.data());
	for (int row = 0; row < height; ++row)
	{
		const Uint32 *wide = readScratch.data() + (size_t)row * width * 4;
		if (kind == 1 || kind == 4)
		{
			Uint32 *narrow = (Uint32 *)pixels + (size_t)row * rowLength; // (a float's bits, moved as they are; 3DIso's packed results)
			for (int column = 0; column < width; ++column) narrow[column] = wide[column * 4];
		}
		else
		{
			Uint8 *narrow = (Uint8 *)pixels + (size_t)row * rowLength;
			for (int column = 0; column < width; ++column) narrow[column] = (Uint8)wide[column * 4];
		}
	}
}

/**
 * One frame on the card: sends up what changed, draws the rays, and reads the picture back into
 * the view's buffers.
 */
bool FirstPersonGpu::State::draw(const Frame &frame, const Output &output, Timing *timing)
{
	struct PrimeOff { bool &on, &walked, &lit, &lamps; ~PrimeOff() { on = walked = lit = lamps = false; } } primeOff{ primeOn, walkedOn, litOn, lampsPassed }; // (this frame's first surfaces, walk and light: only for its rays)
	// Setting "Render scale": fewer rays than the view has blocks of pixels, each through the middle of its share of
	// the picture, and the pictures they make magnified to the view's size on the card (see UpscaleSource): all that
	// comes after (the units and effects, the bloom, the frame) finds pictures of the view's size, as with a ray a block.
	// Not for the check against the CPU's rays, which is a ray a block.
	const int fullColumns = (frame.width + frame.pixelSize - 1) / frame.pixelSize, fullRows = (frame.height + frame.pixelSize - 1) / frame.pixelSize;
	// (Nor for a VR eye: its picture's size is the headset's, and "VR foveation" thins its rays its own way.)
	const int resultsKind = output.isoResults ? 2 : output.results ? 1 : 0; // (the check's results, or 3DIso's packed: see Output)
	trueSwizzled = resultsKind == 2 && !context.es(); // (3DIso's program draws its full colours blue first)
	// (3DIso's frames too, at the display's resolution, the owner's word: its packed findings taken a pixel's own ray's, as the
	// palette colours are)
	const bool scaled = upscaleProgram && frame.rayScale > 1.001f && frame.palette && (!resultsKind || (resultsKind == 2 && upscaleIsoProgram))
		&& !output.perRay && frame.eyeFocal <= 0.0f;
	const int rayColumnsCast = scaled ? std::max(1, (int)std::lround(fullColumns / frame.rayScale)) : fullColumns;
	const int rayRowsCast = scaled ? std::max(1, (int)std::lround(fullRows / frame.rayScale)) : fullRows;
	if (output.renderedScale) *output.renderedScale = (100 * rayColumnsCast + frame.width / 2) / frame.width;
	// (a 3DIso frame started ahead and not read back yet whose pictures this one draws into: read first)
	trimTargets();
	readPendingAt(fullColumns, fullRows);
	readPendingAt(rayColumnsCast, rayRowsCast);
	Frame rays = frame; // (the frame as the rays' program has it: the view as large as the rays' grid)
	if (scaled)
	{
		rays.width = rayColumnsCast * frame.pixelSize;
		rays.height = rayRowsCast * frame.pixelSize;
		if (resultsKind == 2)
		{
			// (3DIso's original art: a ray's map pixel the one at the middle of its share of the picture, its steps as many
			// view pixels as it spans)
			const float acrossEach = (float)fullColumns / rayColumnsCast, downEach = (float)fullRows / rayRowsCast;
			rays.isoMapPart[0] += (0.5f * acrossEach - 0.5f) * frame.isoMapStep;
			rays.isoMapPart[1] += (0.5f * downEach - 0.5f) * frame.isoMapStepY;
			rays.isoMapStep = frame.isoMapStep * acrossEach;
			rays.isoMapStepY = frame.isoMapStepY * downEach; // (the grid's rounding makes the two steps differ a little)
		}
	}
	// Each UFO adds 14 rows to an R8 texture buffer. The shader indexes those rows
	// by tile ID, so only the actual buffer capacity limits how many fit.
	const size_t ufoCount = frame.ufos ? frame.ufos->size() : 0;
	const size_t tableBytes = (TableRows + ufoCount * UfoTableRows) * 256;
	const size_t blendSize = frame.palette ? BlendBytes : blendBytes.size();
	overLimit = frame.swingCount > MaxSwings || tableBytes + blendSize > (size_t)maxBufferTexels || modelIds.size() >= 0xFFF0;
	if (overLimit)
	{
		if (!limitLogged)
		{
			limitLogged = true;
			Log(LOG_INFO) << "OpenXcom3D GPU: a frame beyond the card's limits (" << frame.swingCount << " doors swinging, " << ufoCount << " UFOs, "
				<< modelIds.size() << " models): the CPU draws such frames";
		}
		return false;
	}
	// The world: this frame's tiles and colours, the camera and the scene, and any model or mask not sent before.
	// What is the same as last frame isn't sent again (in a turn-based game, most frames most of it).
	auto start = std::chrono::steady_clock::now();
	stages.picture(frame.width, frame.height, true);
	stages.begin(StageWorldSent);
	foveaNow = frame.fovea[0] > 0.0f && frame.eyeFocal > 0.0f && !resultsKind && output.keep != 2; // (never in a check against the CPU's picture)
	// Setting "Reflections" in two goes, where a pixel has one ray and the picture isn't thinned for a headset: the program
	// with the mirrors' rays in it is slow for every pixel, mirror or none (see MIRROR_FLAGS in the shader), so every pixel
	// is drawn by the program without them, and the few that want a mirror again by the one with them.
	// (Mesa's driver for AMD's cards, radeonsi, the Steam Deck's: in one go, see mirrorsInOneGo.)
	if (!mirrorGoesBroken && frame.reflections && mirrorsInOneGo())
	{
		mirrorGoesBroken = true;
		if (context.name().find("radeonsi") != std::string::npos)
		{
			Log(LOG_INFO) << "OpenXcom3D GPU: Mesa's AMD driver (radeonsi): \"Reflections\" in one go";
		}
	}
	bool mirrorGoes = frame.reflections && frame.palette && !resultsKind && !foveaNow && !mirrorGoesBroken
		&& !(resolveProgram && frame.samples >= 2);
	Program *mirrorProgram = mirrorGoes ? programFor(frame, false, false, 2) : nullptr;
	program = programFor(frame, resultsKind, false, mirrorGoes ? 1 : 0);
	if (!program)
	{
		// (3DIso's program won't build on this card: its frames are the CPU's, the rest stays on the card)
		program = &programs[0];
		overLimit = true;
		return false;
	}
	if (mirrorGoes && (program == &programs[0] || mirrorProgram == &programs[0]))
	{
		// (Either of the two wouldn't build on this card, a fifth picture to draw into being one more than it must have: in one go.)
		mirrorGoesBroken = true;
		mirrorGoes = false;
		program = programFor(frame, false);
	}
	Gl::UseProgram(program->id);
	const size_t tileCount = (size_t)frame.size[0] * frame.size[1] * frame.size[2];
	encodeTiles(frame);
	encodeTables(frame);
	sendMirrors(frame); // (before the scene's numbers: it finds where the units a mirror shows begin)
	setScene(rays);
	sendWallPaints(frame);
	if (frame.isoArt && frame.isoArtBytes && (frame.isoArtBytes->size() > (size_t)maxBufferTexels || (frame.isoArtInfo->size() + frame.isoArtTiles->size()) / 4 > (size_t)maxBufferTexels))
	{
		// (3DIso's original art more than this card's buffers take: that frame is the CPU's, the rest stays on the card)
		if (!limitLogged)
		{
			limitLogged = true;
			Log(LOG_INFO) << "OpenXcom3D GPU: 3DIso's original art is bigger than this card's buffers take: the CPU draws it";
		}
		overLimit = true;
		return false;
	}
	if (modelColors.size() > (size_t)maxBufferTexels || tileUints.size() / 4 > (size_t)maxBufferTexels)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: the world is bigger than this card's buffers take";
		return false;
	}
	if (tileFlagsSent.size() != tileCount || std::memcmp(tileFlagsSent.data(), frame.tileFlags, tileCount) != 0)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[TileFlags]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)tileCount, frame.tileFlags, Gl::DYNAMIC_DRAW);
		tileFlagsSent.assign(frame.tileFlags, frame.tileFlags + tileCount);
	}
	if (tilesWhole || tilesSentSize != tileUints.size())
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Tiles]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(tileUints.size() * 4), tileUints.data(), Gl::DYNAMIC_DRAW);
		tilesSentSize = tileUints.size();
		tilesWhole = false;
	}
	else if (!tileRuns.empty())
	{
		// (the runs of tiles that changed, see encodeTiles)
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Tiles]);
		for (const auto &run : tileRuns)
		{
			Gl::BufferSubData(Gl::ARRAY_BUFFER, (Gl::IntPtr)(run.first * TileUints * 4), (Gl::SizeiPtr)((run.second - run.first + 1) * TileUints * 4), &tileUints[run.first * TileUints]);
		}
	}
	tileRuns.clear();
	if (frame.palette) sendBlend(frame); // (the palette: for the full-colour picture and for several rays a pixel; before the tables, which carry it too)
	if (tables != tablesSent)
	{
		// (the palette's blend table after them, uBlendAt: the rays' programs read the palette there, a texture fewer)
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Tables]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(tables.size() + blendBytes.size()), nullptr, Gl::DYNAMIC_DRAW);
		Gl::BufferSubData(Gl::ARRAY_BUFFER, 0, (Gl::SizeiPtr)tables.size(), tables.data());
		if (!blendBytes.empty()) Gl::BufferSubData(Gl::ARRAY_BUFFER, (Gl::IntPtr)tables.size(), (Gl::SizeiPtr)blendBytes.size(), blendBytes.data());
		tablesSent = tables;
	}
	sendModels();
	sendIsoArt(frame);
	if (solidsChanged)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, buffers[Solids]);
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(solidRows.size() * 2), solidRows.data(), Gl::DYNAMIC_DRAW);
		solidsChanged = false;
	}
	const int samples = resolveProgram && frame.palette && !resultsKind ? (frame.samples >= 4 ? 4 : frame.samples >= 2 ? 2 : 1) : 1;
	// The lights' shadow maps, made or brought up to date for this frame's lights, and handed to its program.
	lightMapsOn = updateLightMaps(frame);
	Gl::UseProgram(program->id);
	setLightMaps();
	// (3DIso: the sun map, made or brought up to date for its frames, and handed to their program)
	if (resultsKind == 2)
	{
		sunMapOn = updateSunMap(frame);
		Gl::UseProgram(program->id);
		setSunMap();
	}
	// (first person: the sun map too, for the light pass, see lightFirst)
	if (resultsKind == 0)
	{
		sunMapOn = samples == 1 && !foveaNow && extraSamplers && !lightBroken && updateSunMap(frame);
		Gl::UseProgram(program->id);
	}
	// In aligned original art the shader returns the sprite pixel before walking any voxels.
	// Cross-fades and swinging doors still need the voxel passes.
	const bool spriteOnly = resultsKind == 2 && rays.isoArt && rays.isoVoxelShare == 0.0f && rays.swingCount == 0;
	// Some drivers link a smaller 3DIso shader to meet their texture limit.
	// It has neither depth nor walk inputs and traces everything itself.
	const bool directIso = resultsKind == 2 && location("uWalked") < 0 && location("uPrimeOn") < 0;
	// The first surfaces, for the rays to start at (see drawFirstSurfaces): not for a VR eye or its foveation (their own
	// image planes), 3DIso's flight from afar (uOrtho 2), nor while 3DIso's cut fades (some pixels see past it then).
	// OPENXCOM3D_GPU_FIRST_SURFACES=0: every ray walks from the eye, to compare.
	{
		static const char *const surfacesAsked = getenv("OPENXCOM3D_GPU_FIRST_SURFACES");
		primeOn = false;
		if (!spriteOnly && !directIso && !(surfacesAsked && std::strcmp(surfacesAsked, "0") == 0) && !foveaNow && rays.eyeFocal <= 0.0f && rays.ortho != 2 && rays.cutFade <= 0.0f)
		{
			stages.begin(StageFirstSurfaces);
			primeOn = drawFirstSurfaces(rays, rayColumnsCast, rayRowsCast);
			stages.end();
		}
		Gl::Uniform1i(location("uPrimeOn"), primeOn ? 1 : 0);
	}
	const int blockColumns = (frame.width + frame.pixelSize - 1) / frame.pixelSize, blockRows = (frame.height + frame.pixelSize - 1) / frame.pixelSize;
	// (With "VR foveation" the rays' own pictures are a set aside, with holes; the frame's are filled from them after.
	// A foveated frame is never scaled: see `scaled`.)
	const bool foveated = foveaNow;
	// (3DIso's kept shading, see keepIsoShading: the last frame's made ready to take from, this frame's drawn as a sixth picture)
	const bool keeping = resultsKind == 2 && isoKept.fits && program == &isoResultsProgram && !foveated;
	// (3DIso drawn on the card whole: its shading kept from frame to frame by the light pass, as the old program keeps it, see
	// lightPass; the rays at the sun and the creases were most of its card's time, all of it every frame. OXC3D_ISO3D_NOKEEP:
	// found every frame, to compare.)
	static const bool noKeep = getenv("OXC3D_ISO3D_NOKEEP") && *getenv("OXC3D_ISO3D_NOKEEP");
	static const bool keptRoom = [] { Gl::Int drawBuffers = 0, attachments = 0; Gl::GetIntegerv(Gl::MAX_DRAW_BUFFERS, &drawBuffers); Gl::GetIntegerv(Gl::MAX_COLOR_ATTACHMENTS, &attachments); return drawBuffers >= 6 && attachments >= 6; }();
	lightKept = !keeping && !noKeep && keptRoom && !lightKeptBroken && resultsKind == 0 && rays.isoTurned != 0 && (rays.ortho == 1 || rays.ortho == 2) && !foveated && !context.es();
	if (keeping) keepIsoShading(rays, rayColumnsCast, rayRowsCast);
	if (!setTargets(rayColumnsCast, rayRowsCast, resultsKind, foveated ? FoveaLayer : 0))
	{
		if (keeping) isoKept.latest = -1;
		Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the rays need";
		return false;
	}
	const int keptDrawn = isoKept.latest == 0 ? 1 : 0;
	if (keeping)
	{
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, isoKept.textures[keptDrawn], 0);
		const Gl::Enum drawn[6] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4, Gl::COLOR_ATTACHMENT0 + 5 };
		Gl::DrawBuffers(6, drawn);
	}
	if (timing)
	{
		Gl::Finish();
		timing->upload = millisecondsSince(start);
		start = std::chrono::steady_clock::now();
	}

	// The rays: one a pixel through its middle; or (setting "Supersampling") two or four, each set drawn into
	// pictures of its own, and the frame's picture made of them (see ResolveSource). The check against the
	// CPU's rays is of one ray a pixel.
	stages.begin(StageRays);
	Gl::Viewport(0, 0, rayColumnsCast, rayRowsCast);
	// (With "VR foveation" and a ray a pixel: in three goes into three smaller sets of pictures, see castFoveaLayers.)
	const bool foveaLayers = foveated && foveaInLayers && samples == 1 && frame.pixelSize == 1;
	if (foveaLayers)
	{
		if (!castFoveaLayers(frame, blockColumns, blockRows))
		{
			return false;
		}
	}
	else if (samples == 1)
	{
		Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
		const bool marked = mirrorGoes && setMirrorFlags(rayColumnsCast, rayRowsCast);
		if (mirrorGoes && !marked)
		{
			mirrorGoesBroken = true; // (this frame has no mirrors; the next ones are drawn in one go)
			Log(LOG_INFO) << "OpenXcom3D GPU: this card won't mark the pixels that want a mirror: \"Reflections\" in one go";
		}
		// The walk pass first (see walkFirst): the shading's program then takes each pixel's findings instead of walking.
		// OPENXCOM3D_GPU_WALK_PASS=0: in one go, to compare.
		static const char *const walkAsked = getenv("OPENXCOM3D_GPU_WALK_PASS");
		stages.begin(StageWalkPass);
		walkedOn = !spriteOnly && !directIso && !(walkAsked && std::strcmp(walkAsked, "0") == 0) && !foveated && walkFirst(rays, rayColumnsCast, rayRowsCast, resultsKind == 2);
		Gl::Uniform1i(location("uWalked"), walkedOn ? 1 : 0);
		// The light pass after it (see lightFirst), not for 3DIso (it keeps its shadows and creases from frame to frame).
		// OPENXCOM3D_GPU_LIGHT_PASS=0: the shading walks them itself, to compare.
		static const char *const lightAsked = getenv("OPENXCOM3D_GPU_LIGHT_PASS");
		stages.begin(StageLightPass);
		litOn = walkedOn && resultsKind == 0 && !(lightAsked && std::strcmp(lightAsked, "0") == 0) && lightFirst(rays, rayColumnsCast, rayRowsCast, program->extras);
		// "Reflections" with the passes: the first go notes each pixel's mirror's ray (MIRROR_RECORD) and the mirror pass
		// walks them alone (MIRROR_WALK), in place of the second go (the whole shading again, over the mirrors' pixels: of
		// its 8.6 ms at 2560x1440 on X-Com Files' downtown, 6.1 the mirrors' rays walked in that big program). Not with a
		// card that can't draw into a sixth picture or build either. OPENXCOM3D_GPU_MIRROR_PASS=0: the second go, to compare.
		static const char *const mirrorPassAsked = getenv("OPENXCOM3D_GPU_MIRROR_PASS");
		Program *mirrorWalker = nullptr;
		const Targets &sizedNow = targets[{ rayColumnsCast, rayRowsCast, 0 }];
		if (marked && litOn && !mirrorPassBroken && sizedNow.mirrorRays && !(mirrorPassAsked && std::strcmp(mirrorPassAsked, "0") == 0))
		{
			mirrorWalker = variantFor(mirrorProgram->extras & ~64, 32768);
			if (!mirrorWalker) mirrorPassBroken = true;
		}
		if (litOn)
		{
			// (the shading that walks nothing, taking the walk pass's and the light pass's findings: see PASSES; with the
			// mirror pass, the one with the mirrors that notes their rays)
			Program *passes = mirrorWalker ? variantFor(program->extras | 2 | 16384, 4096) : nullptr;
			if (mirrorWalker && !passes)
			{
				mirrorPassBroken = true;
				mirrorWalker = nullptr;
			}
			if (!passes) passes = variantFor(program->extras, 4096);
			if (passes)
			{
				program = passes;
				Gl::UseProgram(program->id);
				setScene(rays);
				Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
			}
			else
			{
				litOn = false;
				mirrorWalker = nullptr;
			}
		}
		stages.begin(StageRays); // (the shading, with what the passes found)
		if (mirrorWalker)
		{
			const Gl::Enum six[6] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4, Gl::COLOR_ATTACHMENT0 + 5 };
			Gl::DrawBuffers(6, six);
		}
		drawOver(mirrorWalker ? 6 : marked || resultsKind ? 5 : 4);
		if (keeping)
		{
			// (the rays' framebuffer as setTargets left it; what was drawn is the one to take from next)
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 5, Gl::TEXTURE_2D, 0, 0);
			const Gl::Enum drawn[5] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3, Gl::COLOR_ATTACHMENT0 + 4 };
			Gl::DrawBuffers(5, drawn);
			isoKept.latest = keptDrawn;
		}
		if (mirrorWalker)
		{
			// The mirror pass: the rays the first go noted walked, what they meet added to the full colours (blended: the
			// full colour's picture alone drawn into, its glow left).
			stages.begin(StageMirrorPass);
			const Targets &own = targets[{ rayColumnsCast, rayRowsCast, 0 }];
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, own.framebuffer);
			const Gl::Enum trueColor = Gl::COLOR_ATTACHMENT0 + 3;
			Gl::DrawBuffers(1, &trueColor);
			Program *const first = program;
			program = mirrorWalker;
			Gl::UseProgram(program->id);
			setScene(rays);
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1);
			Gl::BindTexture(Gl::TEXTURE_2D, own.flags);
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 11);
			Gl::BindTexture(Gl::TEXTURE_2D, own.mirrorRays);
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
			Gl::Enable(Gl::BLEND);
			Gl::BlendFunc(Gl::ONE, Gl::ONE);
			Gl::ColorMask(1, 1, 1, 0);
			Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
			Gl::ColorMask(1, 1, 1, 1);
			Gl::Disable(Gl::BLEND);
			const Gl::Enum four[4] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3 };
			Gl::DrawBuffers(4, four);
			program = first;
			Gl::UseProgram(program->id);
			stages.end();
		}
		else if (marked)
		{
			// The second go: the pixels the first marked, by the program with the mirrors in it, into the four pictures
			// alone (the marks are read meanwhile). Where it draws nothing the first go's pixel stands.
			const Targets &own = targets[{ rayColumnsCast, rayRowsCast, 0 }];
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, own.framebuffer);
			const Gl::Enum drawn[4] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3 };
			Gl::DrawBuffers(4, drawn);
			Program *const first = program;
			program = mirrorProgram;
			// (with the passes: the mirrors' program that takes their findings too, its only walk the mirrors' rays; the
			// mirrors add no shadow test, so the light passes' answers are theirs in the same order: see variantFor)
			if (litOn)
			{
				if (Program *const passes = variantFor(mirrorProgram->extras, 4096, true)) program = passes;
			}
			Gl::UseProgram(program->id);
			setScene(rays);
			Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1);
			Gl::BindTexture(Gl::TEXTURE_2D, own.flags);
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
			Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
			program = first;
			Gl::UseProgram(program->id);
		}
	}
	else
	{
		// Where a pixel's rays go, from its middle: two on a diagonal, or four on a turned square.
		static const float twoRays[2][2] = { { -0.25f, -0.25f }, { 0.25f, 0.25f } };
		static const float fourRays[4][2] = { { -0.125f, -0.375f }, { 0.375f, -0.125f }, { -0.375f, 0.125f }, { 0.125f, 0.375f } };
		for (int ray = 0; ray < samples; ++ray)
		{
			if (!setTargets(rayColumnsCast, rayRowsCast, false, 1 + ray))
			{
				Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures several rays a pixel need";
				return false;
			}
			if (ray == 1)
			{
				// The first ray's pictures, for the others to see where they are needed (see LATER_RAYS in the shader), and
				// the program that looks (its own uniforms set as the first one's were).
				const Targets &first = targets[{ rayColumnsCast, rayRowsCast, 1 }];
				for (int which = 0; which < 3; ++which)
				{
					Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1 + which);
					Gl::BindTexture(Gl::TEXTURE_2D, first.textures[which == 2 ? 3 : which]);
				}
				Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
				// (OPENXCOM3D_GPU_EVERY_RAY: every ray of every pixel cast, to compare.)
				static const bool everyRay = getenv("OPENXCOM3D_GPU_EVERY_RAY") != nullptr;
				Program *later = everyRay ? program : programFor(frame, false, true);
				if (later != program)
				{
					program = later;
					Gl::UseProgram(program->id);
					setScene(rays);
				}
			}
			const float *offset = samples == 2 ? twoRays[ray] : fourRays[ray];
			Gl::Uniform2f(location("uRayOffset"), offset[0], offset[1]);
			// (Not drawOver: with "VR foveation" too, the later rays and the resolve look at pixels of these pictures that
			// got no ray this frame, and see what an earlier frame left there; so their old contents are kept, as ever.)
			Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
		}
		if (!setTargets(rayColumnsCast, rayRowsCast, false, foveated ? FoveaLayer : 0)) return false;
		Gl::UseProgram(resolveProgram);
		Gl::Uniform1i(Gl::GetUniformLocation(resolveProgram, "uSamples"), samples);
		for (int ray = 0; ray < samples; ++ray)
		{
			const Targets &drawn = targets[{ rayColumnsCast, rayRowsCast, 1 + ray }];
			for (int which = 0; which < 3; ++which) // (colour, depth, and the full colour with the glow in it)
			{
				Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1 + ray * 3 + which);
				Gl::BindTexture(Gl::TEXTURE_2D, drawn.textures[which == 2 ? 3 : which]);
			}
		}
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		drawOver(4);
		Gl::UseProgram(program->id);
	}
	if (foveated) stages.begin(StageFoveaFill);
	if (foveated && !fillFovea(frame, blockColumns, blockRows, foveaLayers))
	{
		return false;
	}
	stages.end();
	if (foveaLayers && foveaChecked) checkFovea(frame, blockColumns, blockRows);
	if (scaled)
	{
		const Targets cast = targets[{ rayColumnsCast, rayRowsCast, 0 }];
		if (!setTargets(blockColumns, blockRows, resultsKind == 2 ? 2 : 0))
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the rays need";
			return false;
		}
		Gl::Viewport(0, 0, blockColumns, blockRows);
		const Gl::UInt upscale = resultsKind == 2 ? upscaleIsoProgram : upscaleProgram;
		Gl::UseProgram(upscale);
		Gl::Uniform2f(Gl::GetUniformLocation(upscale, "uRaysPerBlock"), (float)rayColumnsCast / blockColumns, (float)rayRowsCast / blockRows);
		for (int which = 0; which < (resultsKind == 2 ? 5 : 4); ++which) // (colour, depth, glow, full colour; 3DIso's findings)
		{
			Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1 + which);
			Gl::BindTexture(Gl::TEXTURE_2D, cast.textures[which]);
		}
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
		Gl::UseProgram(program->id);
	}
	if (timing)
	{
		Gl::Finish();
		timing->draw = millisecondsSince(start);
		start = std::chrono::steady_clock::now();
	}

	// The picture, back to the view: straight into its buffers with a ray a pixel; else a ray each
	// first, then spread over their blocks of pixels as the CPU's rays fill theirs.
	rayColumns = blockColumns;
	rayRows = blockRows;
	rayPixelSize = frame.pixelSize;
	if (output.keep == 1 || output.deferRead)
	{
		// (The effects come next, on the card: see drawEffects, which reads the finished pictures back. Or the frame's
		// pictures are read back later, by finishRays: the card sets to it now, the CPU goes on meanwhile.)
		if (output.deferRead)
		{
			pendingRead.on = true;
			pendingRead.done = false;
			pendingRead.trueSwizzled = trueSwizzled;
			pendingRead.output = output;
			pendingRead.blockColumns = blockColumns;
			pendingRead.blockRows = blockRows;
			pendingRead.pixelSize = frame.pixelSize;
			pendingRead.width = frame.width;
			pendingRead.height = frame.height;
			// (the frame's own errors first, as below; then its pictures copied into the pack buffers, see packPending)
			const Gl::Enum drawError = Gl::GetError();
			if (drawError != Gl::NoError)
			{
				Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << drawError;
				return false;
			}
			packPending(output, blockColumns, blockRows);
			Gl::Flush();
		}
		const Gl::Enum error = Gl::GetError();
		if (error != Gl::NoError)
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << error;
			return false;
		}
		return true;
	}
	return readBack(output, blockColumns, blockRows, frame.pixelSize, frame.width, frame.height, timing);
}

/**
 * The rays' pictures, just drawn into the targets bound (blockColumns x blockRows), back to the view: straight into its
 * buffers with a ray a pixel, else a ray each first, then spread over their blocks of pixels.
 */
bool FirstPersonGpu::State::readBack(const Output &output, int blockColumns, int blockRows, int pixelSize, int width, int height, Timing *timing)
{
	auto start = std::chrono::steady_clock::now();
	const bool blocks = pixelSize > 1 && !output.perRay;
	if (blocks)
	{
		blockColors.resize((size_t)blockColumns * blockRows);
		blockGlow.resize(blockColors.size());
		blockDepths.resize(blockColors.size());
	}
	stages.begin(StageReadBack);
	readPicture(0, blockColumns, blockRows, 0, blocks ? blockColors.data() : output.color, blocks ? blockColumns : output.colorPitch);
	readPicture(1, blockColumns, blockRows, 1, blocks ? blockDepths.data() : output.depth, blockColumns);
	readPicture(2, blockColumns, blockRows, 0, blocks ? blockGlow.data() : output.glow, blockColumns);
	if (output.results)
	{
		readPicture(4, blockColumns, blockRows, 3, output.results, blockColumns);
	}
	else if (output.isoResults)
	{
		readPicture(4, blockColumns, blockRows, 4, output.isoResults, blockColumns);
	}
	if (output.trueColor && !blocks)
	{
		// The full-colour picture (blue, green, red, the glow: a 0xGGRRGGBB number a pixel as this machine reads it).
		readPicture(3, blockColumns, blockRows, 2, output.trueColor, blockColumns);
	}
	if (blocks)
	{
		for (int pixelY = 0; pixelY < height; ++pixelY)
		{
			const size_t blockRow = (size_t)(pixelY / pixelSize) * blockColumns;
			Uint8 *colorRow = output.color + (size_t)pixelY * output.colorPitch, *glowRow = output.glow + (size_t)pixelY * width;
			float *depthRow = output.depth + (size_t)pixelY * width;
			for (int pixelX = 0; pixelX < width; ++pixelX)
			{
				const size_t block = blockRow + pixelX / pixelSize;
				colorRow[pixelX] = blockColors[block];
				depthRow[pixelX] = blockDepths[block];
				glowRow[pixelX] = blockGlow[block];
			}
		}
	}
	stages.end();
	if (timing)
	{
		timing->read = millisecondsSince(start);
	}
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << error;
		return false;
	}
	return true;
}

// ---- The units and effects ----

/**
 * Builds the effects' program (see EffectsSource) and its buffers. The pictures it reads are on
 * texture units 0 to 3, its buffers on the three after the rays' own.
 */
bool FirstPersonGpu::State::buildEffects()
{
	std::string constants;
	auto number = [&](const char *name, double value) { constants += std::string("const float ") + name + " = " + glslFloat(value) + ";\n"; };
	auto whole = [&](const char *name, int value) { constants += std::string("const int ") + name + " = " + std::to_string(value) + ";\n"; };
	number("ZScale", ZScale);
	number("GroundShadeDepth", GroundShadeDepth);
	number("GroundShadeHeight", GroundShadeHeight);
	number("GroundShadeInFront", GroundShadeInFront);
	whole("UnitVeilMax", UnitVeilMax);
	whole("SmokeNightBrightest", SmokeNightBrightest);
	whole("SmokeNightDarkest", SmokeNightDarkest);
	whole("SeeThroughLevels", 16);
	whole("EffectTexels", Effects::Texels);
	whole("EffectBin", Effects::Bin);
	constants += "const uint EffectWholeBin = " + std::to_string(Effects::WholeBin) + "u;\n";
	whole("EffectSprite", Effects::Sprite);
	whole("EffectGroundShade", Effects::GroundShade);
	whole("EffectDecal", Effects::Decal);
	whole("EffectLine", Effects::Line);
	whole("EffectDot", Effects::Dot);
	whole("EffectDisc", Effects::Disc);
	whole("EffectQuad", Effects::Quad);
	whole("EffectBody", Effects::VoxelBody);
	whole("EffectOutlineTexels", Effects::OutlineTexels);
	const Gl::UInt built = compileFragment(constants + EffectsSource, "the effects' shader");
	if (!built) return false;
	Gl::UseProgram(built);
	const char *const pictures[7] = { "uRayColor", "uRayDepth", "uRayGlow", "uSeeThrough", "uNotes", "uBodyNote", "uBodyDepth" };
	for (int unit = 0; unit < 7; ++unit) Gl::Uniform1i(Gl::GetUniformLocation(built, pictures[unit]), unit);
	const char *const buffered[3] = { "uPrims", "uBytes", "uBins" };
	const Gl::Enum formats[3] = { Gl::RGBA32F, Gl::R8UI, Gl::R32UI };
	Gl::GenBuffers(3, effectBuffers);
	Gl::GenTextures(3, effectTextures);
	for (int which = 0; which < 3; ++which)
	{
		Gl::BindBuffer(Gl::ARRAY_BUFFER, effectBuffers[which]);
		Gl::BufferData(Gl::ARRAY_BUFFER, 16, nullptr, Gl::DYNAMIC_DRAW);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + which);
		Gl::BindTexture(Gl::TEXTURE_BUFFER, effectTextures[which]);
		Gl::TexBuffer(Gl::TEXTURE_BUFFER, formats[which], effectBuffers[which]);
		Gl::Uniform1i(Gl::GetUniformLocation(built, buffered[which]), BufferCount + which);
	}
	// The see-through tables: 2048 across (the least a card's pictures may be wide), a table's 65536 bytes in 32 rows.
	Gl::GenTextures(1, &seeThroughTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + 3);
	Gl::BindTexture(Gl::TEXTURE_2D, seeThroughTexture);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, 2048, 480, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	effectsProgram.id = built;
	Gl::UseProgram(program->id);
	return Gl::GetError() == Gl::NoError;
}

/**
 * Setting "VR foveation", the rays cast in three goes: one for the pixels round the eye's view axis that get a ray each,
 * one for the blocks of 2 x 2 pixels farther out, one for the blocks of 4 x 4 beyond (see the shader's foveaStep), each
 * into a set of pictures with a pixel a block (the eye's size, half of it, a quarter of it each way), and the first
 * two limited to the box their zone lies in. So the card only works where a ray is wanted. Cast in one go into one set
 * as big as the eye's, the rays not wanted thrown away pixel by pixel (build 124's way, OPENXCOM3D_GPU_FOVEA_ONE_PASS),
 * the thinning saved next to nothing: a card works through a picture in groups of neighbouring pixels and a group
 * takes as long as its longest ray, so a group with one ray wanted in four, or in sixteen, cost as much as a full one
 * (measured: a 710x770 eye's rays took an Intel chip 4.4 ms unthinned and 4.9 ms thinned to a third or to a fifth).
 * The rays are the same ones, through the same points, so the filled pictures are the same to the last bit
 * (OPENXCOM3D_GPU_FOVEA_CHECK compares them, see checkFovea).
 * @param columns, rows The eye's picture, in pixels.
 */
bool FirstPersonGpu::State::castFoveaLayers(const Frame &frame, int columns, int rows)
{
	Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
	for (int go = 0; go < 3; ++go)
	{
		const int coarse = 1 << go;
		const int goColumns = (columns + coarse - 1) / coarse, goRows = (rows + coarse - 1) / coarse;
		if (!setTargets(goColumns, goRows, false, FoveaLayer + go))
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the foveated rays need";
			return false;
		}
		Gl::Viewport(0, 0, goColumns, goRows);
		// The box round this go's zone: its outer edge is a circle round the view axis (the last go's zone is all the
		// rest). A cell of 4 x 4 pixels counts by its middle, two pixels from its edges; two more to spare.
		const bool boxed = go < 2;
		if (boxed)
		{
			const float reach = frame.fovea[go] * frame.width * 0.5f + 4.0f;
			const int left = std::max(0, (int)std::floor((frame.eyeAxis[0] - reach) / coarse)), top = std::max(0, (int)std::floor((frame.eyeAxis[1] - reach) / coarse));
			const int right = std::min(goColumns, (int)std::ceil((frame.eyeAxis[0] + reach) / coarse) + 1), bottom = std::min(goRows, (int)std::ceil((frame.eyeAxis[1] + reach) / coarse) + 1);
			Gl::Enable(Gl::SCISSOR_TEST);
			Gl::Scissor(left, top, std::max(0, right - left), std::max(0, bottom - top));
		}
		Gl::Uniform1i(location("uFoveaCoarse"), coarse);
		drawOver(4);
		if (boxed) Gl::Disable(Gl::SCISSOR_TEST);
	}
	Gl::Uniform1i(location("uFoveaCoarse"), 0);
	return true;
}

/**
 * Setting "VR foveation": the frame's own ray pictures filled from the sets the rays were cast into, where away from
 * the eye's view axis only one pixel in four or in sixteen has a ray (see FoveaFillSource).
 * @param layers The rays were cast in three goes into three sets (see castFoveaLayers); else in one go into one.
 */
bool FirstPersonGpu::State::fillFovea(const Frame &frame, int columns, int rows, bool layers)
{
	if (!foveaProgram)
	{
		foveaProgram = compileFragment(FoveaFillSource, "the shader that fills the foveated rays' pictures");
		if (!foveaProgram)
		{
			return false;
		}
		Gl::UseProgram(foveaProgram);
		const char *const names[12] = { "uColor", "uDepth", "uGlow", "uTrue", "uColorHalf", "uDepthHalf", "uGlowHalf", "uTrueHalf", "uColorQuarter", "uDepthQuarter", "uGlowQuarter", "uTrueQuarter" };
		for (int which = 0; which < 12; ++which) Gl::Uniform1i(Gl::GetUniformLocation(foveaProgram, names[which]), BufferCount + 1 + which);
	}
	// The sets cast into: one for each size of block, or the one big set three times.
	Targets cast[3];
	for (int go = 0; go < 3; ++go)
	{
		const int coarse = layers ? 1 << go : 1;
		cast[go] = targets[{ (columns + coarse - 1) / coarse, (rows + coarse - 1) / coarse, layers ? FoveaLayer + go : FoveaLayer }];
	}
	if (!setTargets(columns, rows, false))
	{
		return false;
	}
	for (int which = 0; which < 12; ++which)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 1 + which);
		Gl::BindTexture(Gl::TEXTURE_2D, cast[which / 4].textures[which % 4]);
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Gl::Viewport(0, 0, columns, rows);
	Gl::UseProgram(foveaProgram);
	Gl::Uniform1i(Gl::GetUniformLocation(foveaProgram, "uLayers"), layers ? 1 : 0);
	Gl::Uniform2f(Gl::GetUniformLocation(foveaProgram, "uFovea"), frame.fovea[0], frame.fovea[1]);
	Gl::Uniform3f(Gl::GetUniformLocation(foveaProgram, "uEyePlane"), frame.eyeAxis[0], frame.eyeAxis[1], frame.eyeFocal);
	Gl::Uniform2i(Gl::GetUniformLocation(foveaProgram, "uViewSize"), frame.width, frame.height);
	Gl::Uniform1i(Gl::GetUniformLocation(foveaProgram, "uPixelSize"), frame.pixelSize);
	drawOver(4);
	Gl::UseProgram(program->id);
	return true;
}

/**
 * OPENXCOM3D_GPU_FOVEA_CHECK: the frame's filled pictures (cast in three goes, see castFoveaLayers) read back, the same
 * frame cast again in one go as build 124 did and filled, and the two compared a pixel at a time: the palette colour,
 * the depth, the glow, the full colour. The log gets the sums every 60 pictures. (The frame goes on with the second's
 * pictures: the same, if the check says so.)
 */
void FirstPersonGpu::State::checkFovea(const Frame &frame, int columns, int rows)
{
	const size_t count = (size_t)columns * rows;
	std::vector<Uint8> colors[2], glows[2];
	std::vector<Uint32> depths[2], fulls[2];
	auto read = [&](int which) {
		colors[which].resize(count);
		glows[which].resize(count);
		depths[which].resize(count);
		fulls[which].resize(count);
		readPicture(0, columns, rows, 0, colors[which].data(), columns);
		readPicture(1, columns, rows, 1, depths[which].data(), columns); // (a float's bits each: compared as they are)
		readPicture(2, columns, rows, 0, glows[which].data(), columns);
		readPicture(3, columns, rows, 2, fulls[which].data(), columns);
	};
	read(0);
	// The one go, into the one big set, and the fill from it.
	if (!setTargets(columns, rows, false, FoveaLayer))
	{
		return;
	}
	Gl::Viewport(0, 0, columns, rows);
	Gl::Uniform2f(location("uRayOffset"), 0.0f, 0.0f);
	drawOver(4);
	if (!fillFovea(frame, columns, rows, false))
	{
		return;
	}
	read(1);
	static long pictures = 0, pixels = 0, differentColors = 0, differentDepths = 0, differentGlows = 0, differentFulls = 0;
	for (size_t index = 0; index < count; ++index)
	{
		differentColors += colors[0][index] != colors[1][index];
		differentDepths += depths[0][index] != depths[1][index];
		differentGlows += glows[0][index] != glows[1][index];
		differentFulls += fulls[0][index] != fulls[1][index];
	}
	pixels += (long)count;
	if (++pictures % 60 == 0)
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: foveated rays cast in three goes against one, " << columns << "x" << rows << ": of " << pixels << " pixels " << differentColors
			<< " colours differ, " << differentDepths << " depths, " << differentGlows << " glows, " << differentFulls << " full colours";
		pixels = differentColors = differentDepths = differentGlows = differentFulls = 0;
	}
}

/**
 * A program of the picture-wide triangle and a fragment shader. 0: it would not build (the log says why).
 */
/**
 * 3DIso's sun map (research): a changed tile's columns of the sun's light are made anew (all of them crossing its box).
 */
void FirstPersonGpu::State::noteSunTile(size_t tile, const Frame &frame)
{
	if (sunWhole || sunStep <= 0.0f || frame.size[0] != sunMapSize[0] || frame.size[1] != sunMapSize[1] || frame.size[2] != sunMapSize[2]) { sunWhole = true; return; }
	const int x = (int)(tile % frame.size[0]), y = (int)((tile / frame.size[0]) % frame.size[1]), z = (int)(tile / ((size_t)frame.size[0] * frame.size[1]));
	float low[2] = { 1e30f, 1e30f }, high[2] = { -1e30f, -1e30f };
	for (int corner = 0; corner < 8; ++corner)
	{
		const float point[3] = { (float)(x + (corner & 1)) * 16.0f, (float)(y + ((corner >> 1) & 1)) * 16.0f, (float)(z + (corner >> 2)) * 24.0f };
		for (int way = 0; way < 2; ++way)
		{
			const float along = point[0] * sunAxes[way][0] + point[1] * sunAxes[way][1] + point[2] * sunAxes[way][2];
			low[way] = std::min(low[way], along);
			high[way] = std::max(high[way], along);
		}
	}
	const int x0 = (int)std::floor((low[0] - sunFrom[0]) / sunStep) - 1, y0 = (int)std::floor((low[1] - sunFrom[1]) / sunStep) - 1;
	const int x1 = (int)std::ceil((high[0] - sunFrom[0]) / sunStep) + 1, y1 = (int)std::ceil((high[1] - sunFrom[1]) / sunStep) + 1;
	if (sunDirty[0] > sunDirty[2]) { sunDirty[0] = x0; sunDirty[1] = y0; sunDirty[2] = x1; sunDirty[3] = y1; }
	else
	{
		sunDirty[0] = std::min(sunDirty[0], x0); sunDirty[1] = std::min(sunDirty[1], y0);
		sunDirty[2] = std::max(sunDirty[2], x1); sunDirty[3] = std::max(sunDirty[3], y1);
	}
}

/**
 * 3DIso's sun map's program (see SunMapSource): the walk with its own end. Built once (ahead, see prebuild); if it won't build,
 * no sun map: 3DIso's sun shadows cast every ray.
 */
bool FirstPersonGpu::State::buildSunProgram()
{
	if (sunProgram || sunBroken) return sunProgram != 0;
	sunProgram = compileFragment(std::string("#define SUN_MAP\n") + HeaderSource + shaderConstants() + WalkSource + SunMapSource, "3DIso's sun map shader");
	progressMade(1); // (with the walk in it: a bigger one, see openingProgress)
	if (!sunProgram)
	{
		sunBroken = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: no sun map for 3DIso on this card: its sun shadows cast every ray";
		return false;
	}
	Gl::UseProgram(sunProgram);
	const char *const samplers[BufferCount] = { "uTileFlags", "uTiles", "uModelColor", "uModelBits", "uModelInfo", "uModelSides", "uSolid", "uTables", "uWaveSine",
		"uModelExposed", "uWallPaints", "uMirrors", "uBlend", "uIsoArt", "uIsoFrames" };
	for (int unit = 0; unit < BufferCount; ++unit) Gl::Uniform1i(Gl::GetUniformLocation(sunProgram, samplers[unit]), unit);
	return true;
}

/**
 * 3DIso's sun map (research, see sunMapSays in FirstPersonGpuShaders.h): made whole for a new map or a new way of the sun,
 * else its columns over the tiles that changed; not while doors swing (the shadows' rays meet them, the map doesn't: it
 * waits). A texel half a voxel across (coarser on a big map: 3072 at most), on the texture unit after the frame's
 * buffers' and pictures' (BufferCount + 4).
 * @return Whether it's there and true to the terrain: 3DIso's frames may read it.
 */
/**
 * The sun map (see updateSunMap) handed to the program in use: on its texture unit, with its place and ways; or off.
 */
void FirstPersonGpu::State::setSunMap()
{
	Gl::Uniform1i(location("uSunMapOn"), sunMapOn ? 1 : 0);
	if (!sunMapOn) return;
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 4);
	Gl::BindTexture(Gl::TEXTURE_2D, sunTexture);
	Gl::Uniform1i(location("uSunMap"), BufferCount + 4);
	Gl::Uniform2f(location("uSunMapFrom"), sunFrom[0], sunFrom[1]);
	Gl::Uniform1f(location("uSunMapStep"), sunStep);
	Gl::Uniform2i(location("uSunMapSize"), sunTexels[0], sunTexels[1]);
	Gl::Uniform3f(location("uSunAcross"), sunAxes[0][0], sunAxes[0][1], sunAxes[0][2]);
	Gl::Uniform3f(location("uSunAlong"), sunAxes[1][0], sunAxes[1][1], sunAxes[1][2]);
	Gl::Uniform3f(location("uSunMapDir"), sunAxes[2][0], sunAxes[2][1], sunAxes[2][2]);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount); // (as every binding here leaves it)
}

bool FirstPersonGpu::State::updateSunMap(const Frame &frame)
{
	static const bool sunMapOff = getenv("OXC3D_ISO3D_NOSUNMAP") && *getenv("OXC3D_ISO3D_NOSUNMAP"); // (the research's check: every ray, as before)
	if (sunMapOff || sunBroken || !frame.shadows || frame.softShadows || !frame.colors) return false; // (soft: their rays reach further than it looks)
	const float *sun = frame.colors->sunDir;
	const float length = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
	if (length <= 0.0f || sun[2] / length < 0.05f) return false; // (the sun down: no shadows of it)
	const float way[3] = { sun[0] / length, sun[1] / length, sun[2] / length };
	if (frame.size[0] != sunMapSize[0] || frame.size[1] != sunMapSize[1] || frame.size[2] != sunMapSize[2]
		|| std::abs(way[0] - sunAxes[2][0]) > 1e-6f || std::abs(way[1] - sunAxes[2][1]) > 1e-6f || std::abs(way[2] - sunAxes[2][2]) > 1e-6f)
	{
		// A new map or sun: its ways, how far its columns reach across and along the map's box, and its texture.
		std::copy(frame.size, frame.size + 3, sunMapSize);
		std::copy(way, way + 3, sunAxes[2]);
		const float up[3] = { 0.0f, 0.0f, 1.0f }, east[3] = { 1.0f, 0.0f, 0.0f };
		const float *other = std::abs(way[2]) < 0.9f ? up : east;
		float across[3] = { way[1] * other[2] - way[2] * other[1], way[2] * other[0] - way[0] * other[2], way[0] * other[1] - way[1] * other[0] };
		const float acrossLength = std::sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
		for (float &part : across) part /= acrossLength;
		std::copy(across, across + 3, sunAxes[0]);
		sunAxes[1][0] = way[1] * across[2] - way[2] * across[1];
		sunAxes[1][1] = way[2] * across[0] - way[0] * across[2];
		sunAxes[1][2] = way[0] * across[1] - way[1] * across[0];
		float low[3] = { 1e30f, 1e30f, 1e30f }, high[3] = { -1e30f, -1e30f, -1e30f };
		for (int corner = 0; corner < 8; ++corner)
		{
			const float point[3] = { (corner & 1) ? frame.size[0] * 16.0f : 0.0f, (corner & 2) ? frame.size[1] * 16.0f : 0.0f, (corner & 4) ? frame.size[2] * 24.0f : 0.0f };
			for (int axis = 0; axis < 3; ++axis)
			{
				const float along = point[0] * sunAxes[axis][0] + point[1] * sunAxes[axis][1] + point[2] * sunAxes[axis][2];
				low[axis] = std::min(low[axis], along);
				high[axis] = std::max(high[axis], along);
			}
		}
		sunStep = std::max(0.5f, std::max(high[0] - low[0], high[1] - low[1]) / 3072.0f);
		sunFrom[0] = low[0] - sunStep;
		sunFrom[1] = low[1] - sunStep;
		sunTop = high[2] + 1.0f;
		sunTexels[0] = (int)std::ceil((high[0] - low[0]) / sunStep) + 2;
		sunTexels[1] = (int)std::ceil((high[1] - low[1]) / sunStep) + 2;
		if (!sunTexture) Gl::GenTextures(1, &sunTexture);
		if (!sunFramebuffer) Gl::GenFramebuffers(1, &sunFramebuffer);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 4);
		Gl::BindTexture(Gl::TEXTURE_2D, sunTexture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R32F, sunTexels[0], sunTexels[1], 0, Gl::RED, Gl::FLOAT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		sunWhole = true;
		sunReady = false;
	}
	// (the tiles whose shapes changed since the last 3DIso frame: a tile's parts, its mask, its box and its flags; not its light,
	// smoke and the rest, which change all the time)
	const size_t tileCount = (size_t)frame.size[0] * frame.size[1] * frame.size[2];
	const bool reset = sunTiles.size() != tileCount * 4 || sunFlags.size() != tileCount;
	if (reset)
	{
		sunWhole = true;
		sunTiles.assign(tileCount * 4, 0);
		sunFlags.assign(tileCount, 0);
	}
	visitTileChanges(frame, sunTilesAtEncode, tileCount, reset, [&](size_t tile) {
		Uint32 *kept = &sunTiles[tile * 4];
		const Uint32 *now = &tileUints[tile * TileUints];
		if (std::memcmp(kept, now, 4 * sizeof(Uint32)) != 0 || sunFlags[tile] != frame.tileFlags[tile])
		{
			noteSunTile(tile, frame);
			std::copy(now, now + 4, kept);
			sunFlags[tile] = frame.tileFlags[tile];
		}
	});
	if (frame.swingCount > 0) return false; // (doors swinging: the rays; what changed is made when they've stopped)
	if (!sunProgram && !buildSunProgram()) return false;
	int rect[4] = { 0, 0, sunTexels[0] - 1, sunTexels[1] - 1 };
	if (!sunWhole)
	{
		if (sunDirty[0] > sunDirty[2]) return sunReady; // (nothing changed)
		rect[0] = std::max(0, sunDirty[0]); rect[1] = std::max(0, sunDirty[1]);
		rect[2] = std::min(sunTexels[0] - 1, sunDirty[2]); rect[3] = std::min(sunTexels[1] - 1, sunDirty[3]);
	}
	const bool wholeNow = sunWhole;
	sunDirty[0] = 1; sunDirty[1] = 1; sunDirty[2] = 0; sunDirty[3] = 0;
	sunWhole = false;
	if (rect[0] > rect[2] || rect[1] > rect[3]) return sunReady;
	const auto madeFrom = std::chrono::steady_clock::now();
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, sunFramebuffer);
	const Gl::Enum drawn = Gl::COLOR_ATTACHMENT0;
	Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, sunTexture, 0);
	Gl::DrawBuffers(1, &drawn);
	const bool made = Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) == Gl::FRAMEBUFFER_COMPLETE;
	if (made)
	{
		Gl::Enable(Gl::SCISSOR_TEST);
		Gl::Viewport(0, 0, sunTexels[0], sunTexels[1]);
		Gl::Scissor(rect[0], rect[1], rect[2] - rect[0] + 1, rect[3] - rect[1] + 1);
		Gl::UseProgram(sunProgram);
		Gl::Uniform3i(Gl::GetUniformLocation(sunProgram, "uSize"), frame.size[0], frame.size[1], frame.size[2]);
		Gl::Uniform2f(Gl::GetUniformLocation(sunProgram, "uSunMapFrom"), sunFrom[0], sunFrom[1]);
		Gl::Uniform1f(Gl::GetUniformLocation(sunProgram, "uSunMapStep"), sunStep);
		Gl::Uniform1f(Gl::GetUniformLocation(sunProgram, "uSunMapTop"), sunTop);
		Gl::Uniform3f(Gl::GetUniformLocation(sunProgram, "uSunAcross"), sunAxes[0][0], sunAxes[0][1], sunAxes[0][2]);
		Gl::Uniform3f(Gl::GetUniformLocation(sunProgram, "uSunAlong"), sunAxes[1][0], sunAxes[1][1], sunAxes[1][2]);
		Gl::Uniform3f(Gl::GetUniformLocation(sunProgram, "uSunMapDir"), sunAxes[2][0], sunAxes[2][1], sunAxes[2][2]);
		Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
		Gl::Disable(Gl::SCISSOR_TEST);
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, 0);
	if (!made)
	{
		sunBroken = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: no sun map for 3DIso on this card (it won't draw into one): its sun shadows cast every ray";
		return sunReady = false;
	}
	if (wholeNow)
	{
		Gl::Finish(); // (once a map: how long it took, in the log)
		Log(LOG_INFO) << "OpenXcom3D GPU: 3DIso's sun map made, " << sunTexels[0] << "x" << sunTexels[1] << " texels of " << sunStep << " voxels, in "
			<< millisecondsSince(madeFrom) << " ms";
	}
	return sunReady = true;
}

/**
 * The pointer's patch of the effects' notes (left, top, width, height in `patch`) drawn as halves of 16 bits into a small
 * float picture (see PatchPackSource), its framebuffer left bound to be read: a card reads that back while it goes on
 * drawing (NVIDIA's waited for its whole frame, 25 ms at 2560x1440, to give back the notes' whole numbers: the game's
 * thread and the card took turns). False if this card won't: the notes are read as they are.
 */
bool FirstPersonGpu::State::packPatch(Gl::UInt notes, const int *patch)
{
	if (patchBroken) return false;
	if (!patchProgram)
	{
		patchProgram = compileFragment(PatchPackSource, "the pointer's patch's shader");
		if (!patchProgram)
		{
			patchBroken = true;
			return false;
		}
		Gl::UseProgram(patchProgram);
		Gl::Uniform1i(Gl::GetUniformLocation(patchProgram, "uNotes"), BufferCount + 10);
	}
	const int across = patch[2] * 2, down = patch[3];
	if (across > patchSize[0] || down > patchSize[1])
	{
		patchSize[0] = std::max(across, patchSize[0]);
		patchSize[1] = std::max(down, patchSize[1]);
		if (!patchTexture) Gl::GenTextures(1, &patchTexture);
		if (!patchFramebuffer) Gl::GenFramebuffers(1, &patchFramebuffer);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 10);
		Gl::BindTexture(Gl::TEXTURE_2D, patchTexture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA32F, patchSize[0], patchSize[1], 0, Gl::RGBA, Gl::FLOAT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, patchFramebuffer);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, patchTexture, 0);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			patchBroken = true;
			Log(LOG_INFO) << "OpenXcom3D GPU: the pointer's patch comes back as it is (the card won't draw its halves)";
			return false;
		}
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, patchFramebuffer);
	const Gl::Enum drawn = Gl::COLOR_ATTACHMENT0;
	Gl::DrawBuffers(1, &drawn);
	Gl::Viewport(0, 0, across, down);
	Gl::UseProgram(patchProgram);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 10);
	Gl::BindTexture(Gl::TEXTURE_2D, notes);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Gl::Uniform2i(Gl::GetUniformLocation(patchProgram, "uPatchAt"), patch[0], patch[1]);
	Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
	Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0);
	return true;
}

/**
 * The lights' shadow maps' program (see LightMapSource): the walk with its own end. Built once, when a frame first has a
 * light; if it won't build, no maps: the lights' shadows cast their rays.
 */
bool FirstPersonGpu::State::buildLightMapProgram()
{
	if (lightMapProgram || lightMapBroken) return lightMapProgram != 0;
	lightMapProgram = compileFragment(std::string("#define LIGHT_MAP\n") + HeaderSource + shaderConstants() + WalkSource + LightMapSource, "the lights' shadow maps' shader");
	if (!lightMapProgram)
	{
		lightMapBroken = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: no shadow maps for the lights on this card: their shadows cast every ray";
		return false;
	}
	Gl::UseProgram(lightMapProgram);
	const char *const samplers[BufferCount] = { "uTileFlags", "uTiles", "uModelColor", "uModelBits", "uModelInfo", "uModelSides", "uSolid", "uTables", "uWaveSine",
		"uModelExposed", "uWallPaints", "uMirrors", "uBlend", "uIsoArt", "uIsoFrames" };
	for (int unit = 0; unit < BufferCount; ++unit) Gl::Uniform1i(Gl::GetUniformLocation(lightMapProgram, samplers[unit]), unit);
	return true;
}

/**
 * The lights' shadow maps (see lightMapShadow in FirstPersonGpuShaders.h) handed to the program in use: the texture on its
 * unit (BufferCount + 9) and each light's row; or none (the lights' rays).
 */
void FirstPersonGpu::State::setLightMaps()
{
	const Gl::Int side = location("uLightMapSide");
	if (side < 0) return; // (a program with no lights' shadows)
	Gl::Uniform1i(side, lightMapsOn ? LightMapSide : 0);
	if (!lightMapsOn) return;
	Gl::Uniform1i(location("uLightMapRows"), (Gl::Int)lightMapRows.size());
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 9);
	Gl::BindTexture(Gl::TEXTURE_2D, lightMapTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Gl::Uniform1iv(location("uLampMap"), 16, lampMapRow);
	Gl::Uniform1iv(location("uColorLightMap"), 16, colorLightMapRow);
	Gl::Uniform1iv(location("uFlareMap"), 8, flareMapRow);
	Gl::Uniform1i(location("uFlashlightMap"), flashlightMapRow);
}

/**
 * The lights' shadow maps for this frame: each lamp's (at night), coloured light's and flare's row of six faces round it, a
 * texel how far from the light its way first meets something (see LightMapSource). A light that stays put keeps its row
 * from frame to frame until a tile in its reach changes shape (a wall blown away, a door, an animated part's frame), and a
 * row is made again only then; one that moves (a shot in flight) is made each frame. With them, a pixel's shadow from one
 * of those lights is four texels looked at, not a ray walked. Not with the setting "Shadows" off, nor for the
 * self-check's plain picture (the CPU's, ray for ray). OPENXCOM3D_GPU_LIGHT_MAPS=0: the rays, to compare.
 * @return Whether this frame's lights have their rows (else none has: the rays).
 */
bool FirstPersonGpu::State::updateLightMaps(const Frame &frame)
{
	std::fill(lampMapRow, lampMapRow + 16, -1);
	std::fill(colorLightMapRow, colorLightMapRow + 16, -1);
	std::fill(flareMapRow, flareMapRow + 8, -1);
	flashlightMapRow = -1;
	static const char *const asked = getenv("OPENXCOM3D_GPU_LIGHT_MAPS");
	if ((asked && std::strcmp(asked, "0") == 0) || lightMapBroken || !frame.shadows || !frame.lightMaps || !frame.colors) return false;
	// The lights the shading tests the shadows of, as it does (see pointLight, coloredLight, flareLight).
	struct Wanted { int *row; float at[3], start, reach, cone[4]; };
	std::vector<Wanted> wanted;
	const FirstPersonView::SceneColors &colors = *frame.colors;
	if (colors.night > 0.3f || colors.underwater)
	{
		for (int lamp = 0; lamp < std::min(frame.lampCount, 16); ++lamp)
		{
			wanted.push_back({ &lampMapRow[lamp], { frame.lamps[lamp][0], frame.lamps[lamp][1], frame.lamps[lamp][2] }, 4.0f, LampMapReach, { 0.0f, 0.0f, 0.0f, -2.0f } });
		}
	}
	for (int light = 0; light < (frame.palette ? std::clamp(frame.colorLightCount, 0, 16) : 0); ++light)
	{
		const float *lit = frame.colorLights[light];
		wanted.push_back({ &colorLightMapRow[light], { lit[0], lit[1], lit[2] }, 3.0f, lit[3], { 0.0f, 0.0f, 0.0f, -2.0f } });
	}
	for (int flare = 0; flare < std::min(frame.flareCount, 8); ++flare)
	{
		wanted.push_back({ &flareMapRow[flare], { frame.flares[flare][0], frame.flares[flare][1], frame.flares[flare][2] }, 0.0f, FlareReach, { 0.0f, 0.0f, 0.0f, -2.0f } });
	}
	// (the flashlight: the shoulder one's cone and the dynamic one's, a little wider; the far light's and 3DIso's cursor light
	// every way; as pointLight has them)
	if (frame.flashlight >= 1 && frame.flashlight <= 4)
	{
		const float *forward = frame.forwardInVoxels;
		const float reach = frame.flashlight == 1 ? 16.0f * 14.0f : frame.flashlight == 2 ? 16.0f * 20.0f : frame.flashlight == 3 ? AimLightReach : CursorLightReach;
		const float least = frame.flashlight == 1 ? 0.75f : frame.flashlight == 2 ? 0.88f : -2.0f;
		wanted.push_back({ &flashlightMapRow, { frame.flashlightPos[0], frame.flashlightPos[1], frame.flashlightPos[2] }, 0.0f, reach, { forward[0], forward[1], forward[2], least } });
	}
	if (wanted.empty()) return false;
	if (!lightMapProgram && !buildLightMapProgram()) return false;
	if (!lightMapTexture)
	{
		// (as many rows as the card's textures are tall, up to one for every light a frame can have)
		Gl::Int most = 0;
		Gl::GetIntegerv(Gl::MAX_TEXTURE_SIZE, &most);
		const int rows = std::min(LightMapMostRows, (int)most / LightMapSide);
		if (rows < 1 || (int)most < LightMapSide * 6)
		{
			lightMapBroken = true;
			return false;
		}
		lightMapRows.assign(rows, LightMapRow());
		Gl::GenTextures(1, &lightMapTexture);
		Gl::GenFramebuffers(1, &lightMapFramebuffer);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 9);
		Gl::BindTexture(Gl::TEXTURE_2D, lightMapTexture);
		// (a depth a texel, 16 bits: a 64th of a voxel; the card compares as it reads, the four nearest weighed)
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::DEPTH_COMPONENT16, LightMapSide * 6, LightMapSide * rows, 0, Gl::DEPTH_COMPONENT, Gl::UNSIGNED_SHORT, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::LINEAR);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::LINEAR);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_WRAP_S, (Gl::Int)Gl::CLAMP_TO_EDGE);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_WRAP_T, (Gl::Int)Gl::CLAMP_TO_EDGE);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_COMPARE_MODE, (Gl::Int)Gl::COMPARE_REF_TO_TEXTURE);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_COMPARE_FUNC, (Gl::Int)Gl::LEQUAL);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	}
	// The tiles whose shapes changed since (as 3DIso's kept shading counts them: their parts, box, mask, swinging doors and
	// flags): the rows whose reach they're in are made again. A new map: all.
	const size_t tileCount = (size_t)frame.size[0] * frame.size[1] * frame.size[2];
	const bool reset = lightMapTiles.size() != tileCount * LightMapShape || !std::equal(frame.size, frame.size + 3, lightMapSize);
	if (reset)
	{
		lightMapTiles.assign(tileCount * LightMapShape, 0);
		std::copy(frame.size, frame.size + 3, lightMapSize);
		for (LightMapRow &row : lightMapRows) row.made = false;
	}
	visitTileChanges(frame, lightTilesAtEncode, tileCount, reset, [&](size_t tile) {
		const Uint32 *now = &tileUints[tile * TileUints];
		const Uint32 shape[LightMapShape] = { now[0], now[1], now[2], now[3], now[5], frame.tileFlags[tile] };
		Uint32 *was = &lightMapTiles[tile * LightMapShape];
		if (std::memcmp(was, shape, sizeof(shape)) == 0) return;
		std::copy(shape, shape + LightMapShape, was);
		const int x = (int)(tile % frame.size[0]), y = (int)((tile / frame.size[0]) % frame.size[1]), z = (int)(tile / ((size_t)frame.size[0] * frame.size[1]));
		const float low[3] = { x * 16.0f, y * 16.0f, z * 24.0f }, high[3] = { low[0] + 16.0f, low[1] + 16.0f, low[2] + 24.0f };
		for (LightMapRow &row : lightMapRows)
		{
			if (!row.made) continue;
			float away = 0.0f; // (from the light to the tile's box, squared)
			for (int axis = 0; axis < 3; ++axis)
			{
				const float outside = std::max(std::max(low[axis] - row.at[axis], row.at[axis] - high[axis]), 0.0f);
				away += outside * outside;
			}
			if (away <= (row.reach + 1.0f) * (row.reach + 1.0f)) row.made = false;
		}
	});
	// Each light its row: the one it had (the same place, start and reach), else one no light of this frame has (one not
	// made first, else the longest unused). More lights than rows: the rest cast their rays.
	++lightMapFrame;
	for (Wanted &light : wanted)
	{
		int found = -1;
		for (int row = 0; row < (int)lightMapRows.size() && found < 0; ++row)
		{
			const LightMapRow &kept = lightMapRows[row];
			if (kept.used != lightMapFrame && kept.start == light.start && kept.reach == light.reach && std::equal(kept.at, kept.at + 3, light.at)
				&& std::equal(kept.cone, kept.cone + 4, light.cone))
			{
				found = row;
			}
		}
		if (found < 0)
		{
			for (int row = 0; row < (int)lightMapRows.size(); ++row)
			{
				const LightMapRow &kept = lightMapRows[row];
				if (kept.used == lightMapFrame) continue;
				if (found < 0 || (!kept.made && lightMapRows[found].made) || (kept.made == lightMapRows[found].made && kept.used < lightMapRows[found].used)) found = row;
			}
			if (found < 0) continue;
			LightMapRow &taken = lightMapRows[found];
			std::copy(light.at, light.at + 3, taken.at);
			taken.start = light.start;
			taken.reach = light.reach;
			std::copy(light.cone, light.cone + 4, taken.cone);
			taken.made = false;
		}
		lightMapRows[found].used = lightMapFrame;
		*light.row = found;
	}
	// The rows to make, each in one go.
	bool drawing = false;
	for (int row = 0; row < (int)lightMapRows.size(); ++row)
	{
		LightMapRow &kept = lightMapRows[row];
		if (kept.used != lightMapFrame || kept.made) continue;
		if (!drawing)
		{
			drawing = true;
			stages.begin(StageLightMaps);
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, lightMapFramebuffer);
			const Gl::Enum none = Gl::NONE;
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::DEPTH_ATTACHMENT, Gl::TEXTURE_2D, lightMapTexture, 0);
			Gl::DrawBuffers(1, &none);
			Gl::ReadBuffer(Gl::NONE);
			if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
			{
				Gl::BindFramebuffer(Gl::FRAMEBUFFER, 0);
				lightMapBroken = true;
				Log(LOG_INFO) << "OpenXcom3D GPU: no shadow maps for the lights on this card (it won't draw into one): their shadows cast every ray";
				return false;
			}
			Gl::UseProgram(lightMapProgram);
			Gl::Uniform3i(Gl::GetUniformLocation(lightMapProgram, "uSize"), frame.size[0], frame.size[1], frame.size[2]);
			Gl::Uniform1i(Gl::GetUniformLocation(lightMapProgram, "uLightMapSide"), LightMapSide);
			Gl::Viewport(0, 0, LightMapSide * 6, LightMapSide * (Gl::Sizei)lightMapRows.size());
			Gl::Enable(Gl::SCISSOR_TEST);
			Gl::Enable(Gl::DEPTH_TEST); // (the depth written as it is: a depth is only written with the test on)
			Gl::DepthFunc(Gl::ALWAYS);
			Gl::DepthMask(1);
		}
		Gl::Scissor(0, row * LightMapSide, LightMapSide * 6, LightMapSide);
		Gl::Uniform3f(Gl::GetUniformLocation(lightMapProgram, "uLightAt"), kept.at[0], kept.at[1], kept.at[2]);
		Gl::Uniform1f(Gl::GetUniformLocation(lightMapProgram, "uLightStart"), kept.start);
		Gl::Uniform1f(Gl::GetUniformLocation(lightMapProgram, "uLightReach"), kept.reach);
		Gl::Uniform4f(Gl::GetUniformLocation(lightMapProgram, "uLightCone"), kept.cone[0], kept.cone[1], kept.cone[2], kept.cone[3]);
		Gl::Uniform1i(Gl::GetUniformLocation(lightMapProgram, "uLightRow"), row);
		Gl::DrawArrays(Gl::TRIANGLES, 0, 3);
		kept.made = true;
	}
	if (drawing)
	{
		Gl::Disable(Gl::SCISSOR_TEST);
		Gl::Disable(Gl::DEPTH_TEST);
		Gl::DepthFunc(Gl::LESS);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, 0);
		stages.end();
	}
	return true;
}

/**
 * 3DIso's kept shading (see ISO_KEPT in the shader), before its frame's rays: the shares of the sun's shadow and of the
 * creases the last frame found are handed to the program to take where its pixel showed the same place, the camera the
 * same but for its middle, slid a whole number of the rays' pixels (3DIso scrolls so: see FirstPersonView::setIsoCamera),
 * and the sun and the settings the same; where tiles changed shape since (a door, an animated part's frame, a wall
 * blown away), cleared first over every pixel whose shadow or creases they can reach. A picture standing still, or
 * scrolled, then casts the rays at the sun and looks up the creases only where it shows something new.
 * @param rays The frame as the rays' program has it.
 * @param columns, rows The rays' grid.
 */
void FirstPersonGpu::State::keepIsoShading(const Frame &rays, int columns, int rows)
{
	IsoKept &kept = isoKept;
	if (!kept.textures[0])
	{
		Gl::GenTextures(2, kept.textures);
		Gl::GenFramebuffers(1, &kept.framebuffer);
	}
	if (kept.width != columns || kept.height != rows)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		for (int which = 0; which < 2; ++which)
		{
			Gl::BindTexture(Gl::TEXTURE_2D, kept.textures[which]);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RG32UI, columns, rows, 0, Gl::RG_INTEGER, Gl::UNSIGNED_INT, nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		}
		kept.width = columns;
		kept.height = rows;
		kept.latest = -1;
	}
	// The tiles whose shapes changed since the last 3DIso frame (what the walk and the creases read of a tile: its parts, box,
	// mask, swinging doors and flags; not its light, smoke and the rest, which change all the time). Too many: drawn whole.
	const size_t MostChanged = 64, ShapeNumbers = 6;
	const size_t tileCount = (size_t)rays.size[0] * rays.size[1] * rays.size[2];
	const bool sameMap = kept.tiles.size() == tileCount * ShapeNumbers && std::equal(rays.size, rays.size + 3, kept.size);
	if (!sameMap) kept.tiles.assign(tileCount * ShapeNumbers, 0);
	std::vector<size_t> changed;
	bool tooMany = !sameMap;
	visitTileChanges(rays, kept.tilesAtEncode, tileCount, !sameMap, [&](size_t tile) {
		const Uint32 *now = &tileUints[tile * TileUints];
		const Uint32 shape[ShapeNumbers] = { now[0], now[1], now[2], now[3], now[5], rays.tileFlags[tile] };
		Uint32 *was = &kept.tiles[tile * ShapeNumbers];
		if (std::memcmp(was, shape, sizeof(shape)) != 0)
		{
			if (changed.size() < MostChanged) changed.push_back(tile);
			else tooMany = true;
			std::copy(shape, shape + ShapeNumbers, was);
		}
	});
	// The camera: the same but for its middle, which may have slid (parallel rays, or the far eye's of a turned 3DIso); and
	// how far, in the rays' pixels.
	const float *sun = rays.colors->sunDir;
	const float halfPlane[2] = { rays.halfPlaneWidth, rays.halfPlaneHeight };
	const int view[3] = { rays.width, rays.height, rays.pixelSize };
	auto same = [](const float *one, const float *other, int count) { return std::equal(one, one + count, other); };
	bool take = kept.latest >= 0 && !tooMany && rays.swingCount == 0 && tileCount < 0x1FFFFF && (rays.ortho == 1 || (rays.ortho == 2 && rays.orthoSpan > 100000.0f))
		&& kept.ortho == rays.ortho && kept.span == rays.orthoSpan && same(kept.axes[0], rays.forward, 3) && same(kept.axes[1], rays.right, 3)
		&& same(kept.axes[2], rays.up, 3) && same(kept.halfPlane, halfPlane, 2) && std::equal(view, view + 3, kept.view) && same(kept.sun, sun, 3)
		&& kept.shadows == rays.shadows && kept.soft == rays.softShadows && kept.creases == rays.ambientOcclusion;
	const double columnStep = 2.0 * rays.pixelSize * rays.halfPlaneWidth * rays.orthoSpan / rays.width; // (voxels in true proportions)
	const double rowStep = 2.0 * rays.pixelSize * rays.halfPlaneHeight * rays.orthoSpan / rays.height;
	auto along = [](const double *point, const float *axis) { return point[0] * axis[0] + point[1] * axis[1] + point[2] * axis[2]; };
	if (take)
	{
		const double moved[3] = { (double)rays.orthoCentre[0] - kept.centre[0], (double)rays.orthoCentre[1] - kept.centre[1], ((double)rays.orthoCentre[2] - kept.centre[2]) * ZScale };
		const double across = along(moved, rays.right) / columnStep, down = -along(moved, rays.up) / rowStep;
		kept.shift[0] = (int)std::lround(across);
		kept.shift[1] = (int)std::lround(down);
		take = std::abs(across - kept.shift[0]) < 0.02 && std::abs(down - kept.shift[1]) < 0.02 && std::abs(kept.shift[0]) < columns && std::abs(kept.shift[1]) < rows;
	}
	if (take && !changed.empty())
	{
		// Each changed tile's reach: its box, widened by how far round a point the creases look and a shadow's ray starts off
		// its face; and that box down the sun's light as far as a point's ray at the sun may meet it from (to the map's floor;
		// the soft shadows' rays reach 260 voxels, fanned out over the sun's disc, SunDiscRadius). Pixels whose place lies
		// in it, in this frame's picture, are cleared in the last's.
		const double Margin = 10.0, DiscSpread = 0.04 * 260.0 + 1.0;
		const double middle[2] = { rays.width / (2.0 * rays.pixelSize) - 0.5, rays.height / (2.0 * rays.pixelSize) - 0.5 };
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, kept.framebuffer);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, kept.textures[kept.latest], 0);
		const Gl::Enum drawn = Gl::COLOR_ATTACHMENT0;
		Gl::DrawBuffers(1, &drawn);
		Gl::Enable(Gl::SCISSOR_TEST);
		const Gl::UInt none[4] = { 0, 0, 0, 0 };
		for (const size_t tile : changed)
		{
			const int at[3] = { (int)(tile % rays.size[0]), (int)((tile / rays.size[0]) % rays.size[1]), (int)(tile / ((size_t)rays.size[0] * rays.size[1])) };
			const double low[3] = { at[0] * 16.0 - Margin, at[1] * 16.0 - Margin, at[2] * 24.0 - Margin };
			const double high[3] = { at[0] * 16.0 + 16.0 + Margin, at[1] * 16.0 + 16.0 + Margin, at[2] * 24.0 + 24.0 + Margin };
			double reach = 0.0;
			if (rays.shadows && sun[2] > 1e-3f)
			{
				reach = (high[2] + 2.0) / sun[2];
				if (rays.softShadows) reach = std::min(reach, 260.0);
			}
			double box[4] = { 1e30, 1e30, -1e30, -1e30 };
			for (int end = 0; end < (reach > 0.0 ? 2 : 1); ++end)
			{
				const double spread = end && rays.softShadows ? DiscSpread : 0.0;
				for (int corner = 0; corner < 8; ++corner)
				{
					double point[3];
					for (int axis = 0; axis < 3; ++axis)
					{
						point[axis] = ((corner >> axis) & 1 ? high[axis] + spread : low[axis] - spread) - (end ? sun[axis] * reach : 0.0) - rays.orthoCentre[axis];
					}
					point[2] *= ZScale;
					const double column = along(point, rays.right) / columnStep + middle[0], row = -along(point, rays.up) / rowStep + middle[1];
					box[0] = std::min(box[0], column);
					box[1] = std::min(box[1], row);
					box[2] = std::max(box[2], column);
					box[3] = std::max(box[3], row);
				}
			}
			// (in the last frame's picture, a pixel or two over)
			const int x0 = std::max(0, (int)std::floor(box[0]) - 2 + kept.shift[0]), y0 = std::max(0, (int)std::floor(box[1]) - 2 + kept.shift[1]);
			const int x1 = std::min(columns - 1, (int)std::ceil(box[2]) + 2 + kept.shift[0]), y1 = std::min(rows - 1, (int)std::ceil(box[3]) + 2 + kept.shift[1]);
			if (x0 > x1 || y0 > y1) continue;
			Gl::Scissor(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
			Gl::ClearBufferuiv(Gl::COLOR, 0, none);
		}
		Gl::Disable(Gl::SCISSOR_TEST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, 0, 0);
	}
	// What this frame is drawn with, for the next.
	std::copy(rays.orthoCentre, rays.orthoCentre + 3, kept.centre);
	std::copy(rays.forward, rays.forward + 3, kept.axes[0]);
	std::copy(rays.right, rays.right + 3, kept.axes[1]);
	std::copy(rays.up, rays.up + 3, kept.axes[2]);
	std::copy(halfPlane, halfPlane + 2, kept.halfPlane);
	std::copy(sun, sun + 3, kept.sun);
	std::copy(view, view + 3, kept.view);
	std::copy(rays.size, rays.size + 3, kept.size);
	kept.span = rays.orthoSpan;
	kept.ortho = rays.ortho;
	kept.shadows = rays.shadows;
	kept.soft = rays.softShadows;
	kept.creases = rays.ambientOcclusion;
	// The program: the last frame's to take from, or none.
	Gl::UseProgram(program->id);
	Gl::Uniform1i(location("uIsoKeptOn"), take ? 1 : 0);
	Gl::Uniform2i(location("uIsoKeptShift"), kept.shift[0], kept.shift[1]);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, take ? kept.textures[kept.latest] : 0);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount); // (as every binding here leaves it)
}

Gl::UInt FirstPersonGpu::State::compileFragment(const std::string &source, const char *what, const std::string &vertex)
{
	struct Made { ~Made() { progressMade(1); } } made; // (built or not: done)
	const std::string vertexSource = shaderHead() + (vertex.empty() ? std::string(VertexSource) : vertex), fragmentSource = shaderHead() + source;
	const char *sources[2] = { vertexSource.c_str(), fragmentSource.c_str() };
	const Gl::Enum kinds[2] = { Gl::VERTEX_SHADER, Gl::FRAGMENT_SHADER };
	const Gl::UInt built = Gl::CreateProgram();
	for (int which = 0; which < 2; ++which)
	{
		const Gl::UInt shader = Gl::CreateShader(kinds[which]);
		Gl::ShaderSource(shader, 1, &sources[which], nullptr);
		Gl::CompileShader(shader);
		Gl::Int compiled = 0;
		Gl::GetShaderiv(shader, Gl::COMPILE_STATUS, &compiled);
		if (!compiled)
		{
			char log[4096] = "";
			Gl::GetShaderInfoLog(shader, sizeof(log), nullptr, log);
			Log(LOG_ERROR) << "OpenXcom3D GPU: " << what << " would not compile: " << log;
			Gl::DeleteShader(shader);
			Gl::DeleteProgram(built);
			return 0;
		}
		Gl::AttachShader(built, shader);
		Gl::DeleteShader(shader);
	}
	Gl::LinkProgram(built);
	Gl::Int linked = 0;
	Gl::GetProgramiv(built, Gl::LINK_STATUS, &linked);
	if (!linked)
	{
		char log[4096] = "";
		Gl::GetProgramInfoLog(built, sizeof(log), nullptr, log);
		Log(LOG_ERROR) << "OpenXcom3D GPU: " << what << " would not link: " << log;
		Gl::DeleteProgram(built);
		return 0;
	}
	return built;
}

/**
 * Builds the bloom's programs (gather, blur, brighten) and the two pictures of the palette. Their
 * pictures are on texture units 0 to 6: the finished colour, depth and glow, the grid, the
 * colours' grid, the palette, its nearest colours.
 */
bool FirstPersonGpu::State::buildGlow()
{
	const std::string constants = "const float DarkGlowLuma = " + glslFloat(DarkGlowLuma) + ";\nconst float DarkGlowStepLuma = " + glslFloat(DarkGlowStepLuma) + ";\n";
	glowPrograms[0] = compileFragment(GlowGatherSource, "the bloom's gathering shader");
	glowPrograms[1] = compileFragment(GlowBlurSource, "the bloom's blurring shader");
	glowPrograms[2] = compileFragment(constants + GlowBrightenSource, "the bloom's brightening shader");
	if (!glowPrograms[0] || !glowPrograms[1] || !glowPrograms[2])
	{
		return false;
	}
	const char *const names[8] = { "uColor", "uDepth", "uGlow", "uGrid", "uHueGrid", "uPalette", "uNearest", "uSource" };
	const int units[8] = { 0, 1, 2, 3, 4, 5, 6, 3 };
	for (const Gl::UInt built : glowPrograms)
	{
		Gl::UseProgram(built);
		for (int which = 0; which < 8; ++which)
		{
			const Gl::Int at = Gl::GetUniformLocation(built, names[which]);
			if (at >= 0) Gl::Uniform1i(at, units[which]);
		}
	}
	Gl::GenTextures(1, &paletteTexture);
	Gl::GenTextures(1, &nearestTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, paletteTexture);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA8, 256, 1, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::ActiveTexture(Gl::TEXTURE0 + 6);
	Gl::BindTexture(Gl::TEXTURE_2D, nearestTexture);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, 256, 128, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	return Gl::GetError() == Gl::NoError;
}

/**
 * The bloom over the finished units and effects (FirstPersonView::drawLightHalos, on the card):
 * what shines gathered into the two grids, each blurred across and down twice through its second,
 * and the picture brightened by them into one more, with its glow (the bit for a pixel no longer
 * its ray's colour set where the bloom changed it).
 * @param drawn The units and effects' pictures.
 * @param brightened Set to the bloom's pictures: their fifth framebuffer has the picture (0) and its glow (1).
 */
bool FirstPersonGpu::State::drawGlow(const Effects &effects, const EffectTargets &drawn, GlowTargets *&brightened)
{
	if (!glowPrograms[0] && !buildGlow())
	{
		return false;
	}
	const int gridWidth = (effects.width + 3) / 4, gridHeight = (effects.height + 3) / 4, hueWidth = (effects.width + 7) / 8, hueHeight = (effects.height + 7) / 8;
	GlowTargets &glow = glowTargets[{ effects.width, effects.height }];
	if (!glow.framebuffers[0])
	{
		Gl::GenFramebuffers(5, glow.framebuffers);
		Gl::GenTextures(6, glow.textures);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		for (int which = 0; which < 6; ++which)
		{
			const bool grid = which < 4;
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, glow.framebuffers[std::min(which, 4)]);
			Gl::BindTexture(Gl::TEXTURE_2D, glow.textures[which]);
			if (grid) Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA32F, which < 2 ? gridWidth : hueWidth, which < 2 ? gridHeight : hueHeight, 0, Gl::RGBA, Gl::FLOAT, nullptr);
			else Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, effects.width, effects.height, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + (which == 5 ? 1 : 0), Gl::TEXTURE_2D, glow.textures[which], 0);
			if (which != 4 && Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
			{
				Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the bloom needs";
				return false;
			}
		}
	}
	// The palette and its nearest colours, when they change.
	Gl::ActiveTexture(Gl::TEXTURE0 + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, paletteTexture);
	if (effects.paletteHash != glowPaletteSent)
	{
		Uint8 colors[256 * 4];
		for (int index = 0; index < 256; ++index)
		{
			colors[index * 4] = effects.palette[index].r; colors[index * 4 + 1] = effects.palette[index].g; colors[index * 4 + 2] = effects.palette[index].b; colors[index * 4 + 3] = 255;
		}
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 1, Gl::RGBA, Gl::UNSIGNED_BYTE, colors);
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + 6);
	Gl::BindTexture(Gl::TEXTURE_2D, nearestTexture);
	if (effects.paletteHash != glowPaletteSent)
	{
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 128, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, effects.nearestRgb);
		glowPaletteSent = effects.paletteHash;
	}
	for (int which = 0; which < 3; ++which)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + which);
		Gl::BindTexture(Gl::TEXTURE_2D, drawn.textures[which]);
	}
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	// Each grid: gathered, then blurred through its second (across into it, down back, twice).
	for (int hue = 0; hue < 2; ++hue)
	{
		const int first = hue * 2, width = hue ? hueWidth : gridWidth, height = hue ? hueHeight : gridHeight, radius = hue ? 2 : 3;
		Gl::Viewport(0, 0, width, height);
		Gl::UseProgram(glowPrograms[0]);
		Gl::Uniform2i(Gl::GetUniformLocation(glowPrograms[0], "uViewSize"), effects.width, effects.height);
		Gl::Uniform1i(Gl::GetUniformLocation(glowPrograms[0], "uCell"), hue ? 8 : 4);
		Gl::Uniform1i(Gl::GetUniformLocation(glowPrograms[0], "uHue"), hue);
		Gl::Uniform1f(Gl::GetUniformLocation(glowPrograms[0], "uMaxDistance"), effects.maxDistance);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, glow.framebuffers[first]);
		Gl::DrawBuffers(1, one);
		drawOver(1);
		Gl::UseProgram(glowPrograms[1]);
		Gl::Uniform1i(Gl::GetUniformLocation(glowPrograms[1], "uRadius"), radius);
		Gl::Uniform1f(Gl::GetUniformLocation(glowPrograms[1], "uScale"), hue ? 1.0f : 1.0f / (2 * radius + 1));
		Gl::ActiveTexture(Gl::TEXTURE0 + 3);
		for (int pass = 0; pass < 4; ++pass)
		{
			const int from = first + (pass & 1), to = first + 1 - (pass & 1);
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, glow.framebuffers[to]);
			Gl::DrawBuffers(1, one);
			Gl::BindTexture(Gl::TEXTURE_2D, glow.textures[from]);
			Gl::Uniform2i(Gl::GetUniformLocation(glowPrograms[1], "uStep"), (pass & 1) ? 0 : 1, (pass & 1) ? 1 : 0);
			drawOver(1);
		}
	}
	// The picture brightened by them.
	Gl::ActiveTexture(Gl::TEXTURE0 + 3);
	Gl::BindTexture(Gl::TEXTURE_2D, glow.textures[0]);
	Gl::ActiveTexture(Gl::TEXTURE0 + 4);
	Gl::BindTexture(Gl::TEXTURE_2D, glow.textures[2]);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, glow.framebuffers[4]);
	if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
	{
		return false;
	}
	const Gl::Enum two[2] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1 };
	Gl::DrawBuffers(2, two);
	Gl::Viewport(0, 0, effects.width, effects.height);
	Gl::UseProgram(glowPrograms[2]);
	Gl::Uniform1f(Gl::GetUniformLocation(glowPrograms[2], "uGain"), effects.glowGain);
	Gl::Uniform2i(Gl::GetUniformLocation(glowPrograms[2], "uDitherShift"), effects.ditherShift[0], effects.ditherShift[1]);
	drawOver(2);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	brightened = &glow;
	return true;
}

/**
 * Builds the screen wash's program and its tint tables' picture (see drawWash): when the card
 * starts, or failing that the first time a wash is drawn.
 */
bool FirstPersonGpu::State::buildWash()
{
	washProgram = compileFragment("const float ControlHazeFrom = " + glslFloat(ControlHazeFrom) + ";\n" + WashSource, "the screen wash's shader");
	if (!washProgram)
	{
		return false;
	}
	Gl::UseProgram(washProgram);
	Gl::Uniform1i(Gl::GetUniformLocation(washProgram, "uColor"), 0);
	Gl::Uniform1i(Gl::GetUniformLocation(washProgram, "uGlow"), 2);
	Gl::Uniform1i(Gl::GetUniformLocation(washProgram, "uTints"), 7);
	Gl::GenTextures(1, &tintsTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + 7);
	Gl::BindTexture(Gl::TEXTURE_2D, tintsTexture);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, 256, 6, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	washFresh = true;
	return true;
}

/**
 * The screen wash over the finished picture (FirstPersonView::applyScreenWash, on the card; see
 * WashSource), into a picture of its own.
 * @param colorTexture, glowTexture The picture so far and its glow.
 * @param washed Set to the washed picture's.
 */
bool FirstPersonGpu::State::drawWash(const Effects &effects, Gl::UInt colorTexture, Gl::UInt glowTexture, WashTargets *&washed)
{
	if (!washProgram && !buildWash())
	{
		return false;
	}
	if (washFresh)
	{
		tintsSent = ~effects.paletteHash; // (its tables go up with the first wash)
		washFresh = false;
	}
	WashTargets &target = washTargets[{ effects.width, effects.height }];
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	if (!target.framebuffer)
	{
		Gl::GenFramebuffers(1, &target.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
		Gl::GenTextures(1, &target.texture);
		Gl::BindTexture(Gl::TEXTURE_2D, target.texture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, effects.width, effects.height, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, target.texture, 0);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			return false;
		}
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + 7);
	Gl::BindTexture(Gl::TEXTURE_2D, tintsTexture);
	if (tintsSent != effects.paletteHash)
	{
		for (int row = 0; row < 6; ++row) Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, row, 256, 1, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, effects.tints[row]);
		tintsSent = effects.paletteHash;
	}
	Gl::ActiveTexture(Gl::TEXTURE0);
	Gl::BindTexture(Gl::TEXTURE_2D, colorTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + 2);
	Gl::BindTexture(Gl::TEXTURE_2D, glowTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	Gl::DrawBuffers(1, one);
	Gl::Viewport(0, 0, effects.width, effects.height);
	Gl::UseProgram(washProgram);
	auto at = [&](const char *name) { return Gl::GetUniformLocation(washProgram, name); };
	Gl::Uniform2i(at("uViewSize"), effects.width, effects.height);
	Gl::Uniform2i(at("uDitherShift"), effects.ditherShift[0], effects.ditherShift[1]);
	Gl::Uniform1i(at("uNightVision"), effects.nightVision);
	Gl::Uniform1i(at("uOwnColours"), effects.ownColours ? 1 : 0);
	Gl::Uniform1f(at("uTintAmount"), effects.tintAmount);
	Gl::Uniform1f(at("uTintRedShare"), effects.tintRedShare);
	Gl::Uniform1i(at("uTintRow"), std::clamp(effects.tintKind, 0, 4));
	Gl::Uniform1f(at("uStaticAmount"), effects.staticAmount);
	Gl::Uniform1ui(at("uStaticSeed"), effects.staticSeed);
	Gl::Uniform4i(at("uGreys"), effects.greys[0], effects.greys[1], effects.greys[2], effects.greys[3]);
	Gl::Uniform1f(at("uVignette"), effects.vignette);
	Gl::Uniform1f(at("uControlHaze"), effects.controlHaze);
	drawOver(1);
	washed = &target;
	return true;
}

/**
 * Builds the program that puts the frame together on the card, and its palette's and flame
 * tint's pictures (see present): when the card starts, or failing that with the first such frame.
 */
bool FirstPersonGpu::State::buildPresent()
{
	presentProgram = compileFragment(PresentSource, "the shader that puts the frame together");
	if (!presentProgram)
	{
		return false;
	}
	Gl::UseProgram(presentProgram);
	const char *const names[6] = { "uColor", "uOverlay", "uGlow", "uRayColor", "uRayTrue", "uPalette" };
	for (int unit = 0; unit < 6; ++unit) Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, names[unit]), unit);
	Gl::GenTextures(1, &presentPalette);
	Gl::ActiveTexture(Gl::TEXTURE0 + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, presentPalette);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA8, 256, 1, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, "uFlameTint"), 6);
	Gl::GenTextures(1, &presentFlameTint);
	Gl::ActiveTexture(Gl::TEXTURE0 + 6);
	Gl::BindTexture(Gl::TEXTURE_2D, presentFlameTint);
	Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, 256, 1, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
	Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	presentFresh = true;
	return true;
}

/**
 * The frame put together on the card (see PresentSource), from what the last drawEffects for a
 * view of this size left there and the overlay the CPU drew since; read back if asked, else left
 * in its texture for a display on this context to show.
 */
bool FirstPersonGpu::State::present(const Present &frame)
{
	const auto found = presentTargets.find({ frame.width, frame.height });
	if (found == presentTargets.end() || !found->second.color)
	{
		return false;
	}
	PresentTargets &kept = found->second;
	stages.picture(frame.width, frame.height, false);
	stages.begin(StagePresent);
	{
		// (the game's window may still be showing the last frame from this texture: the card waits for that first)
		void *shown = nullptr;
		{
			std::lock_guard<std::mutex> lock(shownMutex);
			std::swap(shown, shownFence);
		}
		if (shown && Gl::WaitSync) Gl::WaitSync(shown, 0, ~(std::uint64_t)0);
		if (shown) Gl::DeleteSync(shown);
	}
	if (!presentProgram && !buildPresent())
	{
		return false;
	}
	if (presentFresh)
	{
		presentPaletteSent = ~frame.paletteHash; // (its palette goes up with the first frame)
		presentFresh = false;
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	// IOSurface supplies its own colour target. Allocate the regular
	// target lazily if this view size ever switches to readback.
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	const bool needsTexture = frame.pixels != nullptr;
#else
	const bool needsTexture = true;
#endif
	if (needsTexture && !kept.framebuffer)
	{
		Gl::GenFramebuffers(1, &kept.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, kept.framebuffer);
		Gl::GenTextures(1, &kept.frame);
		Gl::BindTexture(Gl::TEXTURE_2D, kept.frame);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA8, frame.width, frame.height, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, kept.frame, 0);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
			return false;
	}
	if (!kept.overlay)
	{
		Gl::GenTextures(1, &kept.overlay);
		Gl::BindTexture(Gl::TEXTURE_2D, kept.overlay);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, frame.width, frame.height, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
	}
	const bool full = frame.full && kept.rayTrue && kept.rayColor;
	const Gl::UInt pictures[5] = { kept.color, kept.overlay, kept.glow, full ? kept.rayColor : kept.color, full ? kept.rayTrue : presentPalette };
	for (int unit = 0; unit < 5; ++unit)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + unit);
		Gl::BindTexture(Gl::TEXTURE_2D, pictures[unit]);
		if (unit == 1)
		{
			Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, frame.overlayPitch);
			Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, frame.width, frame.height, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, frame.overlay);
			Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, 0);
		}
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, presentPalette);
	if (presentPaletteSent != frame.paletteHash)
	{
		Uint8 colors[256 * 4];
		for (int index = 0; index < 256; ++index)
		{
			colors[index * 4] = frame.palette[index].r; colors[index * 4 + 1] = frame.palette[index].g; colors[index * 4 + 2] = frame.palette[index].b; colors[index * 4 + 3] = 255;
		}
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 1, Gl::RGBA, Gl::UNSIGNED_BYTE, colors);
		Gl::ActiveTexture(Gl::TEXTURE0 + 6);
		Gl::BindTexture(Gl::TEXTURE_2D, presentFlameTint);
		if (frame.flameTint) Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 1, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, frame.flameTint);
		presentPaletteSent = frame.paletteHash;
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + 6);
	Gl::BindTexture(Gl::TEXTURE_2D, presentFlameTint);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	if (needsTexture) Gl::BindFramebuffer(Gl::FRAMEBUFFER, kept.framebuffer);
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	else if (!kept.surface.bind(frame.width, frame.height)) return false;
#endif
	const Gl::Enum one[1] = { Gl::COLOR_ATTACHMENT0 };
	Gl::DrawBuffers(1, one);
	Gl::Viewport(0, 0, frame.width, frame.height);
	Gl::UseProgram(presentProgram);
	Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, "uFull"), full ? 1 : 0);
	Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, "uShafts"), frame.shafts ? 1 : 0);
	Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, "uBackground"), frame.background);
	Gl::Uniform1f(Gl::GetUniformLocation(presentProgram, "uFlameGlow"), frame.flameTint ? frame.flameGlow : 0.0f);
	Gl::Uniform2i(Gl::GetUniformLocation(presentProgram, "uViewSize"), frame.width, frame.height);
	Gl::Uniform2i(Gl::GetUniformLocation(presentProgram, "uDitherShift"), frame.ditherShift[0], frame.ditherShift[1]);
	Gl::Uniform1i(Gl::GetUniformLocation(presentProgram, "uWarps"), frame.warps);
	if (frame.warps > 0)
	{
		Gl::Uniform4fv(Gl::GetUniformLocation(presentProgram, "uWarpPlace"), Present::Warps, &frame.warpPlace[0][0]);
		Gl::Uniform4fv(Gl::GetUniformLocation(presentProgram, "uWarpWave"), Present::Warps, &frame.warpWave[0][0]);
	}
	drawOver(1);
	if (frame.pixels)
	{
		readPicture(0, frame.width, frame.height, 2, frame.pixels, frame.width);
	}
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	else Gl::Flush(); // Submit now. The worker finishes while SDL draws the HUD.
#else
	else if (context.shared() && !context.es())
	{
		// (it stays on the card for the game's window: the window waits for this fence, see takePresentFence)
		if (presentFence) Gl::DeleteSync(presentFence);
		presentFence = Gl::FenceSync(Gl::SYNC_GPU_COMMANDS_COMPLETE, 0);
		Gl::Flush();
	}
#endif
	stages.end();
	Gl::UseProgram(program->id);
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << error << " putting the frame together";
		return false;
	}
	return frame.pixels || !context.shared() || context.es() || presentFence;
}

/**
 * Finishes an eye's picture on the card and leaves it there (see EyeFrame and EyeSource): the last drawEffects'
 * pictures for a view of this size (its finished colour, see present; its depth), the CPU's marks and the weapon in
 * hand sent up (the weapon's three pictures only where they hold anything), drawn into the slot's and eye's own colour
 * and depth textures. For the check both are read back.
 */
bool FirstPersonGpu::State::presentEye(EyeFrame &frame)
{
	const int width = frame.width, height = frame.height;
	const auto kept = presentTargets.find({ width, height });
	const auto final = effectsFinalGo.find({ width, height });
	if (kept == presentTargets.end() || !kept->second.color || final == effectsFinalGo.end())
	{
		return false;
	}
	const auto drawn = effectTargets.find({ width, height, final->second });
	if (drawn == effectTargets.end() || !drawn->second.framebuffer)
	{
		return false;
	}
	stages.picture(width, height, false);
	stages.begin(StageEyeSent);
	if (!eyeProgram)
	{
		eyeProgram = compileFragment(EyeSource, "the shader that finishes an eye's picture");
		if (!eyeProgram)
		{
			return false;
		}
		Gl::UseProgram(eyeProgram);
		const char *const names[11] = { "uColor", "uMarks", "uHeld", "uSceneDepth", "uHeldTest", "uHeldDepth", "uPalette", "uFlameTint", "uRayColor", "uRayTrue", "uGlow" };
		for (int unit = 0; unit < 11; ++unit) Gl::Uniform1i(Gl::GetUniformLocation(eyeProgram, names[unit]), unit);
	}
	// The palette and the flames' tint, as pictures (present's own, made here if no frame was put together yet).
	if (!presentPalette)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		Gl::GenTextures(1, &presentPalette);
		Gl::BindTexture(Gl::TEXTURE_2D, presentPalette);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::RGBA8, 256, 1, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::GenTextures(1, &presentFlameTint);
		Gl::BindTexture(Gl::TEXTURE_2D, presentFlameTint);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)Gl::R8UI, 256, 1, 0, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		presentPaletteSent = ~frame.paletteHash;
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	if (presentPaletteSent != frame.paletteHash)
	{
		Uint8 colors[256 * 4];
		for (int index = 0; index < 256; ++index)
		{
			colors[index * 4] = frame.palette[index].r; colors[index * 4 + 1] = frame.palette[index].g; colors[index * 4 + 2] = frame.palette[index].b; colors[index * 4 + 3] = 255;
		}
		Gl::BindTexture(Gl::TEXTURE_2D, presentPalette);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 1, Gl::RGBA, Gl::UNSIGNED_BYTE, colors);
		Gl::BindTexture(Gl::TEXTURE_2D, presentFlameTint);
		if (frame.flameTint) Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 256, 1, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, frame.flameTint);
		presentPaletteSent = frame.paletteHash;
	}
	auto makePicture = [&](Gl::UInt &texture, Gl::Enum internal, Gl::Enum format, Gl::Enum type)
	{
		Gl::GenTextures(1, &texture);
		Gl::BindTexture(Gl::TEXTURE_2D, texture);
		Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)internal, width, height, 0, format, type, nullptr);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_WRAP_S, (Gl::Int)Gl::CLAMP_TO_EDGE);
		Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_WRAP_T, (Gl::Int)Gl::CLAMP_TO_EDGE);
	};
	// The CPU's part, sent up: the marks and the weapon's pictures where they hold anything (or the whole depth).
	EyeUploads &uploads = eyeUploads[{ width, height }];
	if (!uploads.marks)
	{
		makePicture(uploads.marks, Gl::R8UI, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE);
		makePicture(uploads.held, Gl::R8UI, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE);
		makePicture(uploads.heldTest, Gl::R32F, Gl::RED, Gl::FLOAT);
		makePicture(uploads.heldDepth, Gl::R32F, Gl::RED, Gl::FLOAT);
	}
	Gl::PixelStorei(Gl::UNPACK_ALIGNMENT, 1);
	// (Most frames the marks are a few icons or nothing at all: a whole eye-sized picture went up for them, each eye.)
	const int marksLeft = frame.marksBox[0], marksTop = frame.marksBox[1], marksWidth = frame.marksBox[2] - frame.marksBox[0], marksHeight = frame.marksBox[3] - frame.marksBox[1];
	const bool marked = marksWidth > 0 && marksHeight > 0;
	if (marked)
	{
		Gl::BindTexture(Gl::TEXTURE_2D, uploads.marks);
		Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, frame.marksPitch);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, marksLeft, marksTop, marksWidth, marksHeight, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, frame.marks + (size_t)marksTop * frame.marksPitch + marksLeft);
	}
	const int left = frame.box[0], top = frame.box[1], boxWidth = frame.box[2] - frame.box[0], boxHeight = frame.box[3] - frame.box[1];
	const bool boxed = !frame.depthWhole && boxWidth > 0 && boxHeight > 0;
	if (boxed)
	{
		Gl::BindTexture(Gl::TEXTURE_2D, uploads.held);
		Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, frame.heldPitch);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, left, top, boxWidth, boxHeight, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, frame.held + (size_t)top * frame.heldPitch + left);
		Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, width);
		Gl::BindTexture(Gl::TEXTURE_2D, uploads.heldTest);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, left, top, boxWidth, boxHeight, Gl::RED, Gl::FLOAT, frame.heldTest + (size_t)top * width + left);
		Gl::BindTexture(Gl::TEXTURE_2D, uploads.heldDepth);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, left, top, boxWidth, boxHeight, Gl::RED, Gl::FLOAT, frame.heldDepth + (size_t)top * width + left);
	}
	else if (frame.depthWhole)
	{
		Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, width);
		Gl::BindTexture(Gl::TEXTURE_2D, uploads.heldDepth);
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, width, height, Gl::RED, Gl::FLOAT, frame.heldDepth);
	}
	Gl::PixelStorei(Gl::UNPACK_ROW_LENGTH, 0);
	Gl::PixelStorei(Gl::UNPACK_ALIGNMENT, 4);
	// The slot's and eye's own pictures (those of another size, an earlier setting's, go: a display still showing one
	// keeps it alive until it lets go).
	for (auto other = eyeTargets.begin(); other != eyeTargets.end();)
	{
		if (other->first[0] == width && other->first[1] == height)
		{
			++other;
			continue;
		}
		Gl::DeleteFramebuffers(1, &other->second.framebuffer);
		Gl::DeleteTextures(1, &other->second.color);
		Gl::DeleteTextures(1, &other->second.depth);
		other = eyeTargets.erase(other);
	}
	EyeTargets &target = eyeTargets[{ width, height, frame.slot, frame.eye }];
	if (!target.framebuffer)
	{
		Gl::GenFramebuffers(1, &target.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
		makePicture(target.color, Gl::RGBA8, Gl::RGBA, Gl::UNSIGNED_BYTE);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, target.color, 0);
		makePicture(target.depth, Gl::R32F, Gl::RED, Gl::FLOAT);
		Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + 1, Gl::TEXTURE_2D, target.depth, 0);
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			return false;
		}
	}
	// (In full colour only with the rays' own pictures at hand: a ray a pixel.)
	stages.begin(StageEyeFinish);
	const bool full = frame.full && kept->second.rayTrue && kept->second.rayColor;
	const Gl::UInt pictures[11] = { kept->second.color, uploads.marks, uploads.held, drawn->second.textures[1], uploads.heldTest, uploads.heldDepth, presentPalette, presentFlameTint,
		full ? kept->second.rayColor : kept->second.color, full ? kept->second.rayTrue : presentPalette, kept->second.glow ? kept->second.glow : kept->second.color };
	for (int unit = 0; unit < 11; ++unit)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + unit);
		Gl::BindTexture(Gl::TEXTURE_2D, pictures[unit]);
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, target.framebuffer);
	const Gl::Enum both[2] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1 };
	Gl::DrawBuffers(2, both);
	Gl::Viewport(0, 0, width, height);
	Gl::UseProgram(eyeProgram);
	Gl::Uniform1f(Gl::GetUniformLocation(eyeProgram, "uFlameGlow"), frame.flameTint ? frame.flameGlow : 0.0f);
	Gl::Uniform2i(Gl::GetUniformLocation(eyeProgram, "uViewSize"), width, height);
	Gl::Uniform4i(Gl::GetUniformLocation(eyeProgram, "uHeldBox"), boxed ? frame.box[0] : 0, boxed ? frame.box[1] : 0, boxed ? frame.box[2] : 0, boxed ? frame.box[3] : 0);
	Gl::Uniform4i(Gl::GetUniformLocation(eyeProgram, "uMarksBox"), marked ? frame.marksBox[0] : 0, marked ? frame.marksBox[1] : 0, marked ? frame.marksBox[2] : 0, marked ? frame.marksBox[3] : 0);
	Gl::Uniform1i(Gl::GetUniformLocation(eyeProgram, "uDepthWhole"), frame.depthWhole ? 1 : 0);
	Gl::Uniform1i(Gl::GetUniformLocation(eyeProgram, "uFull"), full ? 1 : 0);
	Gl::Uniform1i(Gl::GetUniformLocation(eyeProgram, "uShafts"), full && frame.shafts ? 1 : 0);
	Gl::Uniform3f(Gl::GetUniformLocation(eyeProgram, "uDepthPlanes"), frame.depthToMetres, frame.nearMetres, frame.farMetres);
	drawOver(2);
	stages.end();
	if (frame.pixels || frame.depth) stages.begin(StageReadBack);
	if (frame.pixels)
	{
		Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0);
		Gl::ReadPixels(0, 0, width, height, Gl::RGBA, Gl::UNSIGNED_BYTE, frame.pixels);
	}
	if (frame.depth)
	{
		readPicture(1, width, height, 1, frame.depth, width);
	}
	stages.end();
	frame.colorTexture = target.color;
	frame.depthTexture = target.depth;
	Gl::UseProgram(program->id);
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << error << " finishing an eye's picture";
		return false;
	}
	return true;
}

/**
 * The units and effects over the rays' pictures (kept on the card by the frame's draw, see
 * Output::keep): the primitives, the sprites' bytes and the bins go up, one picture-wide triangle
 * draws them (see EffectsSource), and the finished colour, depth and glow are read back where the
 * rays' would have been; the full-colour picture is the rays' own (the glow's bit 128 says where
 * the pixel is no longer its ray's).
 */
/**
 * Builds the voxel bodies' program (see BodyVertexSource), and the buffer their cubes are kept in.
 */
bool FirstPersonGpu::State::buildBodies()
{
	const std::string constants = std::string("const float ZScale = ") + glslFloat(ZScale) + ";\nconst float VoxelSplatHalfMax = " + glslFloat(VoxelSplatHalfMax)
		+ ";\nconst float VoxelOutlineFrom = " + glslFloat(VoxelOutlineFrom) + ";\n";
	const Gl::UInt built = compileFragment(BodyFragmentSource, "the voxel bodies' shader", constants + BodyVertexSource);
	if (!built) return false;
	Gl::UseProgram(built);
	Gl::Uniform1i(Gl::GetUniformLocation(built, "uRayDepth"), 1);
	Gl::Uniform1i(Gl::GetUniformLocation(built, "uVoxels"), BufferCount + 3);
	Gl::GenBuffers(1, &bodyBuffer);
	Gl::GenTextures(1, &bodyBufferTexture);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, bodyBuffer);
	Gl::BufferData(Gl::ARRAY_BUFFER, 16, nullptr, Gl::DYNAMIC_DRAW);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount + 3);
	Gl::BindTexture(Gl::TEXTURE_BUFFER, bodyBufferTexture);
	Gl::TexBuffer(Gl::TEXTURE_BUFFER, Gl::RGBA32F, bodyBuffer);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	bodyProgram.id = built;
	Gl::UseProgram(program->id);
	return true;
}

/// A body's shape, to find its cubes on the card again: where they are, how many, and a sample of what they hold (a
/// body gone and another made in its place is another body).
static Uint64 bodyKey(const FirstPersonGpu::Effects::Body &body)
{
	Uint64 hash = 1469598103934665603ull;
	auto mix = [&hash](Uint64 value) { hash = (hash ^ value) * 1099511628211ull; hash ^= hash >> 29; };
	mix((Uint64)(size_t)body.right); mix((Uint64)(size_t)body.colours); mix((Uint64)body.count); mix((Uint64)body.colourStep);
	const size_t step = std::max<size_t>(1, body.count / 61);
	for (size_t k = 0; k < body.count; k += step)
	{
		Uint32 bits[3];
		std::memcpy(&bits[0], &body.right[k], 4); std::memcpy(&bits[1], &body.ahead[k], 4); std::memcpy(&bits[2], &body.up[k], 4);
		mix(bits[0]); mix(bits[1]); mix(bits[2]); mix(body.colours[k * body.colourStep]);
	}
	return hash;
}

/**
 * Draws the frame's voxel bodies into their pictures (see BodyVertexSource), ahead of the units and effects.
 * @param effects The frame's (its bodies; the camera).
 * @param rayDepth The rays' depth picture.
 * @param drawn Set to the pictures drawn into.
 * @return False if the card can't.
 */
bool FirstPersonGpu::State::drawBodies(const Effects &effects, Gl::UInt rayDepth, const BodyTargets *&drawn)
{
	if (!bodyProgram.id && !buildBodies())
	{
		return false;
	}
	// The pictures, for this size of view.
	BodyTargets &made = bodyTargets[{ effects.width, effects.height }];
	if (!made.framebuffer)
	{
		Gl::GenFramebuffers(1, &made.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, made.framebuffer);
		Gl::GenTextures(3, made.textures);
		const Gl::Enum internal[3] = { Gl::R32UI, Gl::R32F, Gl::DEPTH_COMPONENT32F }, format[3] = { Gl::RED_INTEGER, Gl::RED, Gl::DEPTH_COMPONENT },
			type[3] = { Gl::UNSIGNED_INT, Gl::FLOAT, Gl::FLOAT }, attachment[3] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::DEPTH_ATTACHMENT };
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		for (int which = 0; which < 3; ++which)
		{
			Gl::BindTexture(Gl::TEXTURE_2D, made.textures[which]);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)internal[which], effects.width, effects.height, 0, format[which], type[which], nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, attachment[which], Gl::TEXTURE_2D, made.textures[which], 0);
		}
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the voxel bodies need";
			return false;
		}
	}
	drawn = &made;
	// The cubes of the bodies not sent up yet go after those that are. When the buffer has no room for them it is made
	// bigger, or, at its most, begun anew: then only this frame's bodies are sent again (the others when next drawn).
	// A body that doesn't fit even so isn't drawn (more cubes in one frame than the card keeps: never met).
	std::vector<int> places(effects.bodies.size(), -1);
	const size_t most = std::min<size_t>((size_t)maxBufferTexels, BodyTexelsMost);
	Gl::BindBuffer(Gl::ARRAY_BUFFER, bodyBuffer);
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		bodyScratch.clear();
		size_t next = bodyTexelsSent;
		bool allFit = true;
		for (size_t which = 0; which < effects.bodies.size(); ++which)
		{
			const Effects::Body &body = effects.bodies[which];
			const Uint64 key = bodyKey(body);
			auto known = bodyPlaces.find(key);
			if (known == bodyPlaces.end())
			{
				if (next + body.count > most)
				{
					allFit = false;
					places[which] = -1;
					continue;
				}
				known = bodyPlaces.emplace(key, (int)next).first;
				for (size_t k = 0; k < body.count; ++k)
				{
					const bool item = body.parts && body.parts[k] == 5; // (VoxelUnitModel::Item)
					bodyScratch.insert(bodyScratch.end(), { body.right[k], body.ahead[k], body.up[k], (float)(body.colours[k * body.colourStep] + (item ? 256 : 0)) });
				}
				next += body.count;
			}
			places[which] = known->second;
		}
		const bool anew = attempt == 0 && bodyTexelsSent > 0 && (!allFit || next > bodyTexelsRoom);
		if (next > bodyTexelsRoom)
		{
			bodyTexelsRoom = std::min(most, std::max<size_t>(next * 2, 1 << 18));
			Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(bodyTexelsRoom * 16), nullptr, Gl::DYNAMIC_DRAW);
		}
		if (!anew)
		{
			if (!bodyScratch.empty()) Gl::BufferSubData(Gl::ARRAY_BUFFER, (Gl::IntPtr)(bodyTexelsSent * 16), (Gl::SizeiPtr)(bodyScratch.size() * 4), bodyScratch.data());
			bodyTexelsSent = next;
			break;
		}
		bodyPlaces.clear();
		bodyTexelsSent = 0;
	}
	// Drawn: nothing anywhere to begin with, the nearest cube winning each pixel.
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, made.framebuffer);
	const Gl::Enum attachments[2] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1 };
	Gl::DrawBuffers(2, attachments);
	Gl::Viewport(0, 0, effects.width, effects.height);
	static const Gl::UInt none[4] = {};
	static const Gl::Float emptyDepth[4] = { 1e30f, 0.0f, 0.0f, 0.0f }, farthest = 1.0f;
	Gl::DepthMask(1);
	Gl::ClearBufferuiv(Gl::COLOR, 0, none);
	Gl::ClearBufferfv(Gl::COLOR, 1, emptyDepth);
	Gl::ClearBufferfv(Gl::DEPTH, 0, &farthest);
	Gl::Enable(Gl::DEPTH_TEST);
	Gl::DepthFunc(Gl::LESS);
	Gl::UseProgram(bodyProgram.id);
	Gl::ActiveTexture(Gl::TEXTURE0 + 1);
	Gl::BindTexture(Gl::TEXTURE_2D, rayDepth);
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	Program *const before = program;
	program = &bodyProgram;
	Gl::Uniform3f(location("uForward"), effects.forward[0], effects.forward[1], effects.forward[2]);
	Gl::Uniform3f(location("uRight"), effects.right[0], effects.right[1], effects.right[2]);
	Gl::Uniform3f(location("uUp"), effects.up[0], effects.up[1], effects.up[2]);
	Gl::Uniform1f(location("uFocal"), effects.focal);
	Gl::Uniform2f(location("uAxis"), effects.axis[0], effects.axis[1]);
	Gl::Uniform2i(location("uViewSize"), effects.width, effects.height);
	Gl::Uniform1i(location("uPixelSize"), rayPixelSize);
	// The flight casts its rays from near the map, but bodies still have depth from its far
	// camera. Its ray range alone cannot size their hardware depth buffer. Include the body
	// positions with the ordinary range beyond them for their shapes; terrain tests stay in world depth.
	float depthFar = std::max(8192.0f, effects.maxDistance);
	for (const Effects::Body &body : effects.bodies)
	{
		const float depth = body.feet[0] * effects.forward[0] + body.feet[1] * effects.forward[1]
			+ body.feet[2] * (float)ZScale * effects.forward[2];
		if (depth > 8192.0f) depthFar = std::max(depthFar, depth + 8192.0f);
	}
	Gl::Uniform1f(location("uDepthFar"), depthFar);
	for (size_t which = 0; which < effects.bodies.size(); ++which)
	{
		const Effects::Body &body = effects.bodies[which];
		if (places[which] < 0) continue;
		Gl::Uniform1i(location("uBase"), places[which]);
		Gl::Uniform3f(location("uFeet"), body.feet[0], body.feet[1], body.feet[2]);
		Gl::Uniform2f(location("uTurn"), body.cosine, body.sine);
		Gl::Uniform1f(location("uMeasure"), body.measure);
		Gl::Uniform1f(location("uFloorCut"), body.floorCut);
		Gl::Uniform1f(location("uCeilCut"), body.ceilCut);
		Gl::Uniform1i(location("uSkipItems"), body.items ? 0 : 1);
		Gl::Uniform2f(location("uEdges[0]"), body.edges[0][0], body.edges[0][1]);
		Gl::Uniform2f(location("uEdges[1]"), body.edges[1][0], body.edges[1][1]);
		Gl::Uniform2f(location("uEdges[2]"), body.edges[2][0], body.edges[2][1]);
		Gl::Uniform3f(location("uLean"), body.lean[0], body.lean[1], body.lean[2]);
		Gl::Uniform2f(location("uMiddle"), body.middle[0], body.middle[1]);
		Gl::Uniform1i(location("uCubes"), body.cubes ? 1 : 0);
		Gl::Uniform1i(location("uNumber"), body.number + 1);
		Gl::Uniform1i(location("uShade"), body.shade);
		Gl::Uniform1f(location("uOpacity"), body.opacity);
		Gl::DrawArrays(Gl::TRIANGLES, 0, (Gl::Sizei)(body.count * 6));
	}
	program = before;
	Gl::Disable(Gl::DEPTH_TEST);
	return true;
}

bool FirstPersonGpu::State::drawEffects(const Effects &effects, const Output &output, Timing *timing)
{
	auto start = std::chrono::steady_clock::now();
	stages.picture(effects.width, effects.height, false);
	readPendingAt(rayColumns, rayRows); // (its pictures are the rays' just drawn: a 3DIso frame started ahead at that size read first)
	stages.holds((size_t)effects.primCount, effects.bins.size() > (size_t)effects.binColumns * effects.binRows + 1 ? effects.bins.size() - ((size_t)effects.binColumns * effects.binRows + 1) : 0);
	stages.begin(StageEffectsSent);
	if (!effectsProgram.id && !buildEffects())
	{
		return false;
	}
	const auto rays = targets.find({ rayColumns, rayRows, 0 });
	if (rays == targets.end())
	{
		return false;
	}
	// The pictures drawn into, for this size of view: one set, or two for a frame with outlines (the second go reads the first's).
	const int goes = effects.outlineAt >= 0 ? 2 : 1;
	for (int go = 0; go < goes; ++go)
	{
		EffectTargets &made = effectTargets[{ effects.width, effects.height, go }];
		if (made.framebuffer) continue;
		Gl::GenFramebuffers(1, &made.framebuffer);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, made.framebuffer);
		Gl::GenTextures(4, made.textures);
		const Gl::Enum internal[4] = { Gl::R8UI, Gl::R32F, Gl::R8UI, Gl::RGBA16UI }, format[4] = { Gl::RED_INTEGER, Gl::RED, Gl::RED_INTEGER, Gl::RGBA_INTEGER },
			type[4] = { Gl::UNSIGNED_BYTE, Gl::FLOAT, Gl::UNSIGNED_BYTE, Gl::UNSIGNED_SHORT };
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		for (int which = 0; which < 4; ++which)
		{
			Gl::BindTexture(Gl::TEXTURE_2D, made.textures[which]);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, (Gl::Int)internal[which], effects.width, effects.height, 0, format[which], type[which], nullptr);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, (Gl::Int)Gl::NEAREST);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0 + which, Gl::TEXTURE_2D, made.textures[which], 0);
		}
		if (Gl::CheckFramebufferStatus(Gl::FRAMEBUFFER) != Gl::FRAMEBUFFER_COMPLETE)
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: this card can't draw into the pictures the units and effects need";
			return false;
		}
	}
	const EffectTargets &firstGo = effectTargets[{ effects.width, effects.height, 0 }];
	const EffectTargets &drawn = effectTargets[{ effects.width, effects.height, goes - 1 }]; // (the finished pictures)
	effectsFinalGo[{ effects.width, effects.height }] = goes - 1;
	// The voxel bodies first, into their own pictures (see drawBodies): the primitives lay them in.
	const BodyTargets *bodies = nullptr;
	if (!effects.bodies.empty() && !drawBodies(effects, rays->second.textures[1], bodies))
	{
		return false;
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, firstGo.framebuffer);
	const Gl::Enum attachments[4] = { Gl::COLOR_ATTACHMENT0, Gl::COLOR_ATTACHMENT0 + 1, Gl::COLOR_ATTACHMENT0 + 2, Gl::COLOR_ATTACHMENT0 + 3 };
	Gl::DrawBuffers(4, attachments);
	Gl::Viewport(0, 0, effects.width, effects.height);
	Gl::UseProgram(effectsProgram.id);
	// What it reads: the rays' pictures and the see-through tables; this frame's primitives, bytes and bins.
	for (int which = 0; which < 3; ++which)
	{
		Gl::ActiveTexture(Gl::TEXTURE0 + which);
		Gl::BindTexture(Gl::TEXTURE_2D, rays->second.textures[which]);
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + 4);
	Gl::BindTexture(Gl::TEXTURE_2D, seeThroughTexture); // (the notes' place: not looked at in the first go)
	// (the bodies' pictures; with no body this frame, pictures of the same kinds that nothing looks at)
	Gl::ActiveTexture(Gl::TEXTURE0 + 5);
	Gl::BindTexture(Gl::TEXTURE_2D, bodies ? bodies->textures[0] : seeThroughTexture);
	Gl::ActiveTexture(Gl::TEXTURE0 + 6);
	Gl::BindTexture(Gl::TEXTURE_2D, bodies ? bodies->textures[1] : rays->second.textures[1]);
	Gl::ActiveTexture(Gl::TEXTURE0 + 3);
	Gl::BindTexture(Gl::TEXTURE_2D, seeThroughTexture);
	if (effects.seeThrough && effects.paletteHash != seeThroughSent)
	{
		Gl::TexSubImage2D(Gl::TEXTURE_2D, 0, 0, 0, 2048, 480, Gl::RED_INTEGER, Gl::UNSIGNED_BYTE, effects.seeThrough);
		seeThroughSent = effects.paletteHash;
	}
	Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
	static const float nothing[4] = {};
	Gl::BindBuffer(Gl::ARRAY_BUFFER, effectBuffers[0]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)std::max<size_t>(16, effects.prims.size() * 4), effects.prims.empty() ? (const void *)nothing : effects.prims.data(), Gl::DYNAMIC_DRAW);
	// The sprites' bytes: only those added since the last frame, while they fit the buffer and weren't begun anew.
	Gl::BindBuffer(Gl::ARRAY_BUFFER, effectBuffers[1]);
	const std::vector<Uint8> &bytes = *effects.bytes;
	if (effects.bytesGeneration != effectBytesGeneration || bytes.size() < effectBytesSent || bytes.size() > effectBytesRoom)
	{
		effectBytesRoom = std::min<size_t>(maxBufferTexels, std::min(Effects::AtlasLimit, std::max<size_t>(1 << 20, bytes.size() * 2)));
		Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)effectBytesRoom, nullptr, Gl::DYNAMIC_DRAW);
		effectBytesSent = 0;
		effectBytesGeneration = effects.bytesGeneration;
	}
	if (bytes.size() > effectBytesSent)
	{
		Gl::BufferSubData(Gl::ARRAY_BUFFER, (Gl::IntPtr)effectBytesSent, (Gl::SizeiPtr)(bytes.size() - effectBytesSent), bytes.data() + effectBytesSent);
		effectBytesSent = bytes.size();
	}
	Gl::BindBuffer(Gl::ARRAY_BUFFER, effectBuffers[2]);
	Gl::BufferData(Gl::ARRAY_BUFFER, (Gl::SizeiPtr)(effects.bins.size() * 4), effects.bins.data(), Gl::DYNAMIC_DRAW);
	Program *const raysProgram = program;
	program = &effectsProgram;
	Gl::Uniform3f(location("uForward"), effects.forward[0], effects.forward[1], effects.forward[2]);
	Gl::Uniform3f(location("uRight"), effects.right[0], effects.right[1], effects.right[2]);
	Gl::Uniform3f(location("uUp"), effects.up[0], effects.up[1], effects.up[2]);
	Gl::Uniform3f(location("uLevelRight"), effects.levelRight[0], effects.levelRight[1], effects.levelRight[2]);
	Gl::Uniform3f(location("uLevelUp"), effects.levelUp[0], effects.levelUp[1], effects.levelUp[2]);
	Gl::Uniform2f(location("uLevel"), effects.level[0], effects.level[1]);
	Gl::Uniform1f(location("uEyeZ"), effects.eyeZ);
	Gl::Uniform1f(location("uFocal"), effects.focal);
	Gl::Uniform2f(location("uAxis"), effects.axis[0], effects.axis[1]);
	Gl::Uniform2i(location("uViewSize"), effects.width, effects.height);
	Gl::Uniform2i(location("uDitherShift"), effects.ditherShift[0], effects.ditherShift[1]);
	Gl::Uniform2i(location("uBinGrid"), effects.binColumns, effects.binRows);
	Gl::Uniform1i(location("uPixelSize"), rayPixelSize);
	const int primitives = effects.primCount;
	Gl::Uniform1i(location("uContinue"), 0);
	// Futuristic night vision's colour group + 1 (0: any other time): a see-through picture that keeps its colours is mixed over that.
	Gl::Uniform1i(location("uOwnOverNight"), effects.ownColours ? effects.nightVision : 0);
	Gl::Uniform1i(location("uSmokeNight"), effects.nightVision); // (smoke through the goggles is mixed in their colours: see SmokeNightBrightest)
	Gl::Uniform1i(location("uFirstPrim"), 0);
	Gl::Uniform1i(location("uEndPrim"), goes == 2 ? effects.outlineAt : primitives);
	Gl::Uniform1i(location("uOutlineCount"), 0);
	Gl::Uniform1i(location("uBodyOutlines"), bodies && effects.bodyOutlines ? 1 : 0);
	if (timing)
	{
		Gl::Finish();
		timing->upload += millisecondsSince(start);
		start = std::chrono::steady_clock::now();
	}
	stages.begin(StageEffects);
	drawOver(4);
	if (goes == 2)
	{
		// The second go: from the first one's pictures, the outlines and the primitives after them.
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, drawn.framebuffer);
		Gl::DrawBuffers(4, attachments);
		for (int which = 0; which < 3; ++which)
		{
			Gl::ActiveTexture(Gl::TEXTURE0 + which);
			Gl::BindTexture(Gl::TEXTURE_2D, firstGo.textures[which]);
		}
		Gl::ActiveTexture(Gl::TEXTURE0 + 4);
		Gl::BindTexture(Gl::TEXTURE_2D, firstGo.textures[3]);
		Gl::ActiveTexture(Gl::TEXTURE0 + BufferCount);
		Gl::Uniform1i(location("uPixelSize"), 1);
		Gl::Uniform1i(location("uContinue"), 1);
		Gl::Uniform1i(location("uFirstPrim"), effects.outlineAt);
		Gl::Uniform1i(location("uEndPrim"), primitives);
		Gl::Uniform1i(location("uOutlineBase"), primitives * Effects::Texels);
		Gl::Uniform1i(location("uOutlineCount"), effects.outlineCount);
		Gl::Uniform1f(location("uOutlineOpacity"), effects.outlineOpacity);
		Gl::Uniform1f(location("uOutlineSlack"), effects.outlineSlack);
		Gl::Uniform1i(location("uOutlineGlows"), effects.outlineGlows ? 1 : 0);
		drawOver(4);
	}
	program = raysProgram;
	// The bloom over them (the picture and its glow are then the bloom's).
	GlowTargets *brightened = nullptr;
	if (effects.halos) stages.begin(StageBloom);
	if (effects.halos && !drawGlow(effects, drawn, brightened))
	{
		return false;
	}
	// The screen wash over that (the picture is then the wash's; the glow stays where it was).
	WashTargets *washed = nullptr;
	if (effects.wash) stages.begin(StageWash);
	if (effects.wash && !drawWash(effects, brightened ? brightened->textures[4] : drawn.textures[0], brightened ? brightened->textures[5] : drawn.textures[2], washed))
	{
		return false;
	}
	stages.end();
	if (timing)
	{
		Gl::Finish();
		timing->draw += millisecondsSince(start);
		start = std::chrono::steady_clock::now();
	}
	// The finished pictures, back to the view.
	const bool late = effects.patchLateAt && Gl::MapBufferRange && Gl::UnmapBuffer && Gl::ClientWaitSync;
	const bool reads = effects.readColor || effects.readGlow || effects.readDepth || effects.notes || (effects.patchNotes && !late && effects.patch[2] > 0 && effects.patch[3] > 0)
		|| ((output.trueColor || effects.rayColors) && rayPixelSize == 1);
	if (reads) stages.begin(StageReadBack);
	if (washed && effects.readColor)
	{
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, washed->framebuffer);
		readPicture(0, effects.width, effects.height, 0, output.color, output.colorPitch);
	}
	if (brightened)
	{
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, brightened->framebuffers[4]);
		if (!washed && effects.readColor) readPicture(0, effects.width, effects.height, 0, output.color, output.colorPitch);
		if (effects.readGlow) readPicture(1, effects.width, effects.height, 0, output.glow, effects.width);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, drawn.framebuffer);
	}
	else
	{
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, drawn.framebuffer);
		if (!washed && effects.readColor) readPicture(0, effects.width, effects.height, 0, output.color, output.colorPitch);
		if (effects.readGlow) readPicture(2, effects.width, effects.height, 0, output.glow, effects.width);
	}
	if (effects.readDepth) readPicture(1, effects.width, effects.height, 1, output.depth, effects.width);
	if (effects.notes)
	{
		readPicture(3, effects.width, effects.height, 3, effects.notes, effects.width);
	}
	if (effects.patchNotes && late)
	{
		// The last frame's patch (done on the card by now, or waited for here: a frame behind at most), then this frame's
		// read into a pack buffer, to be taken next frame: as halves in floats where the card can (see packPatch), else as
		// they are.
		effects.patchLateAt[2] = 0;
		LatePatch &last = latePatches[latePatchNext ^ 1];
		if (last.pending)
		{
			last.pending = false;
			Gl::ClientWaitSync(last.fence, Gl::SYNC_FLUSH_COMMANDS_BIT, ~(std::uint64_t)0);
			Gl::DeleteSync(last.fence);
			last.fence = nullptr;
			const size_t notes = (size_t)last.at[2] * last.at[3] * 4, patchBytes = notes * 4 * (last.halves ? 2 : 1);
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, last.buffer);
			if (const void *mapped = Gl::MapBufferRange(Gl::PIXEL_PACK_BUFFER, 0, (Gl::SizeiPtr)patchBytes, Gl::MAP_READ_BIT))
			{
				if (last.halves)
				{
					// (a pixel's four notes: its even column's four floats the low halves, its odd one's the high)
					const float *halves = (const float *)mapped;
					for (size_t note = 0; note < notes; ++note)
					{
						const size_t pixel = note / 4, channel = note % 4;
						effects.patchNotes[note] = (Uint32)halves[pixel * 8 + channel] | (Uint32)halves[pixel * 8 + 4 + channel] << 16;
					}
				}
				else
				{
					std::memcpy(effects.patchNotes, mapped, patchBytes);
				}
				std::copy(last.at, last.at + 4, effects.patchLateAt);
				Gl::UnmapBuffer(Gl::PIXEL_PACK_BUFFER);
			}
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
		}
		if (effects.patch[2] > 0 && effects.patch[3] > 0)
		{
			LatePatch &now = latePatches[latePatchNext];
			Gl::Int bound = 0, viewport[4] = {};
			Gl::GetIntegerv(0x8CA6, &bound); // (GL_DRAW_FRAMEBUFFER_BINDING)
			Gl::GetIntegerv(Gl::VIEWPORT, viewport);
			now.halves = packPatch(drawn.textures[3], effects.patch);
			if (!now.buffer) Gl::GenBuffers(1, &now.buffer);
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, now.buffer);
			Gl::BufferData(Gl::PIXEL_PACK_BUFFER, (Gl::SizeiPtr)effects.patch[2] * effects.patch[3] * 16 * (now.halves ? 2 : 1), nullptr, Gl::STREAM_READ);
			if (now.halves)
			{
				Gl::ReadPixels(0, 0, effects.patch[2] * 2, effects.patch[3], Gl::RGBA, Gl::FLOAT, nullptr);
			}
			else
			{
				Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0 + 3);
				Gl::ReadPixels(effects.patch[0], effects.patch[1], effects.patch[2], effects.patch[3], Gl::RGBA_INTEGER, Gl::UNSIGNED_INT, nullptr);
			}
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
			now.fence = Gl::FenceSync(Gl::SYNC_GPU_COMMANDS_COMPLETE, 0);
			std::copy(effects.patch, effects.patch + 4, now.at);
			now.pending = true;
			latePatchNext ^= 1;
			if (now.halves)
			{
				Gl::BindFramebuffer(Gl::FRAMEBUFFER, (Gl::UInt)bound);
				Gl::Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
			}
		}
	}
	else if (effects.patchNotes && effects.patch[2] > 0 && effects.patch[3] > 0)
	{
		Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0 + 3);
		Gl::ReadPixels(effects.patch[0], effects.patch[1], effects.patch[2], effects.patch[3], Gl::RGBA_INTEGER, Gl::UNSIGNED_INT, effects.patchNotes);
	}
	if ((output.trueColor || effects.rayColors) && rayPixelSize == 1)
	{
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, rays->second.framebuffer);
		if (output.trueColor) readPicture(3, rayColumns, rayRows, 2, output.trueColor, rayColumns);
		if (effects.rayColors) readPicture(0, rayColumns, rayRows, 0, effects.rayColors, rayColumns);
	}
	// (What the frame is put together from, if it is, on the card: see present.)
	PresentTargets &kept = presentTargets[{ effects.width, effects.height }];
	kept.color = washed ? washed->texture : brightened ? brightened->textures[4] : drawn.textures[0];
	kept.glow = brightened ? brightened->textures[5] : drawn.textures[2];
	kept.rayTrue = rayPixelSize == 1 ? rays->second.textures[3] : 0;
	kept.rayColor = rayPixelSize == 1 ? rays->second.textures[0] : 0;
	Gl::UseProgram(program->id);
	stages.end();
	if (timing)
	{
		timing->read += millisecondsSince(start);
	}
	const Gl::Enum error = Gl::GetError();
	if (error != Gl::NoError)
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: OpenGL error " << std::hex << error << " drawing the units and effects";
		return false;
	}
	return true;
}

// ---- The renderer, as the view sees it ----

FirstPersonGpu::FirstPersonGpu() : _state(new State)
{
}

/**
 * Opens the renderer: its thread, its context, its shader.
 */
std::unique_ptr<FirstPersonGpu> FirstPersonGpu::open(int device)
{
	std::unique_ptr<FirstPersonGpu> gpu(new FirstPersonGpu);
	State &state = *gpu->_state;
	if (!state.thread.start(&state, &State::threadLoop))
	{
		Log(LOG_WARNING) << "OpenXcom3D GPU: no thread for the renderer";
		return nullptr;
	}
	bool started = false;
	state.run([&] { started = state.start(device); });
	if (!started)
	{
		return nullptr;
	}
	Log(LOG_INFO) << "OpenXcom3D GPU: the 3D view's rays on " << state.context.name();
	return gpu;
}

namespace
{
/// The game is ending (FirstPersonGpu::stopBuilding): no more programs are built ahead.
std::atomic<bool> buildingStopped { false };
}

void FirstPersonGpu::stopBuilding()
{
	buildingStopped = true;
}

void FirstPersonGpu::prebuild(int extras)
{
	State &state = *_state;
	state.run([&] {
		// (Each program asked for below is one build by the driver, seconds each with no cache: the game's end waits
		// for the one being built, not for the rest.)
		const auto build = [&state](const Frame &frame, int results, bool laterRays = false, int mirrorGo = 0) {
			if (!buildingStopped) state.programFor(frame, results, laterRays, mirrorGo);
		};
		Frame wanted = {};
		SDL_Color anyPalette[1] = {};
		wanted.palette = anyPalette;
		wanted.relief = (extras & 16) ? 1.0f : 0.0f; // (setting "Surface relief": in every frame's program, or in none)
		wanted.metal = (extras & 128) ? 1 : 0;       // (setting "Metallic surfaces": likewise)
		for (int mask = 0; mask <= 11; ++mask)
		{
			if (!maskBuilt(mask, extras)) continue; // (only what the settings can ask for)
			wanted.colorLightsOn = false;
			wanted.colorLightCount = mask & 1;
			wanted.reflections = (mask & 2) != 0;
			wanted.lightShafts = wanted.lightShaftsOn = (mask & 8) != 0;
			// ("Reflections": the two programs of its two goes; the one of a single go only for several rays a pixel, and for
			// every frame on a card that draws them in one go: the Steam Deck built the two goes' programs here, which it never
			// uses, and then the one go's when the first frames were drawn, a minute each time the game was new to its driver:
			// a tester, GitHub issue #291, "strange, excessive boot lag".)
			const bool oneGo = state.mirrorsInOneGo();
			if ((mask & 2) && !oneGo)
			{
				build(wanted, false, false, 1);
				build(wanted, false, false, 2);
			}
			if ((mask || (extras & (16 | 128))) && (!(mask & 2) || oneGo || (extras & 4))) build(wanted, false);
			if ((mask & 2) && oneGo) progressMade(RaysWeight * ((extras & 4) ? 2 : 1)); // (counted by beginProgress, which doesn't know the card)
			if (extras & 4) build(wanted, false, true);
		}
		// (first person's light pass and the shading on the passes' findings, for each kind built above that a frame's first
		// go uses: see variantFor)
		std::vector<int> kinds = { 0 };
		for (const auto &built : state.extraPrograms) kinds.push_back(built.first);
		if (!buildingStopped && state.extraSamplers) state.buildSunProgram(); // (the light pass reads the sun map: see setSunMap)
		if (!buildingStopped) state.buildLightMapProgram(); // (the lights' shadow maps, see updateLightMaps)
		for (int kind : kinds)
		{
			if (kind & (4 | 256)) continue;
			// Supersampled frames bypass the single-ray lighting passes in castRays.
			// Keep the plain self-check and the fallback if the resolve shader failed.
			// Switching supersampling off triggers a fresh prebuild via programExtras.
			if (kind && (extras & 4) && state.resolveProgram) continue;
			if (kind & 64)
			{
				if (!buildingStopped) state.variantFor(kind, 4096, true); // (the mirrors' second go's, see castRays)
				if (!buildingStopped) state.variantFor(kind & ~64, 32768); // (... and the mirror pass's)
				continue;
			}
			for (int which : { 2048 | 65536, 2048, 8192, 4096 })
			{
				if (!buildingStopped) state.variantFor(kind, which);
			}
			if ((kind & 32) && !buildingStopped) state.variantFor(kind | 2 | 16384, 4096); // (the first go that notes the mirrors' rays)
		}
		// (3DIso's, research: its program, a big one (9 s to build here with no cache, the game standing still at its first
		// frame), and its sun map's; the CPU draws 3DIso meanwhile, as it draws the 3D view)
		if (extras & 256)
		{
			build(wanted, 2);
			if (!buildingStopped) state.buildSunProgram();
		}
	});
}

/**
 * The card getting ready begins: how much it will build (see openingProgress), for the settings it is opened for (the extras
 * prebuild takes).
 */
void FirstPersonGpu::beginProgress(int extras, bool opening)
{
	int total = opening ? OpeningWeight : 0; // (the card opened too, or only its programs built: see FirstPersonView::gpuBuildPrograms)
	for (int mask = 0; mask <= 11; ++mask)
	{
		// (as prebuild goes through them)
		if (!maskBuilt(mask, extras)) continue;
		if (mask & 2) total += 2 * RaysWeight;
		if ((mask || (extras & (16 | 128))) && (!(mask & 2) || (extras & 4))) total += RaysWeight;
		if (extras & 4) total += RaysWeight;
	}
	if (extras & 256) total += IsoRaysWeight + 2;
	progressDone = 0;
	progressTotal = total;
}

/**
 * How far the card has got with getting ready (its programs built, by their size; the driver takes a big one in one go,
 * seconds the first time): 0 to 99 while it does, -1 when there's nothing to tell.
 */
int FirstPersonGpu::openingProgress()
{
	const int total = progressTotal;
	return total <= 0 ? -1 : std::min(99, progressDone * 100 / total);
}

std::unique_ptr<FirstPersonGpu> FirstPersonGpu::openAny()
{
	for (int device = 0; device < 16; ++device)
	{
		if (std::unique_ptr<FirstPersonGpu> gpu = open(device))
		{
			return gpu;
		}
	}
	Log(LOG_INFO) << "OpenXcom3D GPU: no graphics card to draw on: the CPU draws";
	return nullptr;
}

/**
 * Stops the renderer's thread, which closes the context on its way out.
 */
FirstPersonGpu::~FirstPersonGpu()
{
	{
		std::lock_guard<std::mutex> lock(_state->mutex);
		_state->stop = true;
	}
	_state->wake.notify_one();
	_state->thread.join();
}

const std::string &FirstPersonGpu::name() const
{
	return _state->context.name();
}

void FirstPersonGpu::forgetModels()
{
	State &state = *_state;
	state.run([&] {
		state.bodyPlaces.clear(); // (the voxel bodies' cubes too: the battle's bodies are made anew)
		state.bodyTexelsSent = 0;
		state.modelIds.clear();
		state.solidIds.clear();
		state.modelColors.assign(ModelVoxels, 0);
		state.modelSides.assign(ModelSideBytes, 0);
		state.modelExposed.assign(ModelVoxels, 0);
		state.mirrorNumbers.clear();
		state.modelBits.assign(MaskRows * ModelMasks, 0);
		state.modelInfo.assign(4, 0);
		state.solidRows.assign(MaskRows, 0);
		state.resetSurfaces();
		// A new battle may reuse model numbers and map dimensions. Those numbers
		// no longer identify the same geometry or sprite bytes.
		state.sunWhole = true;
		state.sunReady = false;
		state.lightMapTiles.clear();
		state.isoKept.latest = -1;
		state.isoBytesSent = 0;
		state.lastParts.clear();
		state.lastSolid.clear();
		state.modelsChanged = state.solidsChanged = true;
	});
}

/**
 * A frame cast with Output::deferRead read back (see finishRays), its pictures bound again first: another view may have
 * drawn on the card meanwhile (a camera's).
 */
void FirstPersonGpu::State::readPending(Timing *timing)
{
	if (!pendingRead.on) return;
	pendingRead.on = false;
	pendingRead.done = true;
	pendingRead.ok = false;
	pendingRead.lost = false;
	if (packed.on)
	{
		// (copied into the pack buffers when it was drawn: taken from there; a failure there loses only this frame, which
		// the CPU draws again, and the pack buffers aren't used again)
		packed.on = false;
		pendingRead.ok = readPacked(pendingRead.output, pendingRead.blockColumns, pendingRead.blockRows, timing);
		if (!pendingRead.ok)
		{
			while (Gl::GetError() != Gl::NoError) { }
			packed.off = true;
			pendingRead.lost = true;
			Log(LOG_WARNING) << "OpenXcom3D GPU: 3DIso's pictures could not be read through pack buffers: read as before from now on";
		}
		return;
	}
	const auto found = targets.find({ pendingRead.blockColumns, pendingRead.blockRows, 0 });
	if (found == targets.end() || !found->second.framebuffer)
	{
		pendingRead.lost = true; // (its pictures gone: the frame is drawn again, on the CPU; the card is fine)
		return;
	}
	Gl::BindFramebuffer(Gl::FRAMEBUFFER, found->second.framebuffer);
	trueSwizzled = pendingRead.trueSwizzled;
	pendingRead.ok = readBack(pendingRead.output, pendingRead.blockColumns, pendingRead.blockRows, pendingRead.pixelSize, pendingRead.width, pendingRead.height, timing);
}

/**
 * A frame cast with Output::deferRead (3DIso's, see FirstPersonView::startCardFrame): its pictures copied on the card into
 * pixel pack buffers right after it has drawn them, the CPU not waiting for that; readPacked takes them from there when
 * the frame is finished (some 50 MB a frame at 2560x1440, which a plain read copied while the game waited). Not where the
 * driver can't map a buffer, on OpenGL ES (its reads may need converting, see readPicture), for a picture in blocks of
 * pixels, or with the check's results (none of them 3DIso's).
 * With OpenGL 4.4 (or GL_ARB_buffer_storage) the buffers are kept in the computer's own memory, mapped for good, and the
 * pictures are copied there in bands of rows, a fence after each: readPacked copies a band on into the view's buffers as
 * soon as it is in, while the card copies the next. (At 2560x1440 the card took some 4 ms over its copies, after 9 ms of
 * rays, and the game came for the frame 10 ms after sending it: it waited some 3.4 ms, then copied for 3.1 ms more.)
 * @return Whether they were copied so (else readPending reads them as before).
 */
bool FirstPersonGpu::State::packPending(const Output &output, int columns, int rows)
{
	static const bool unpacked = getenv("OPENXCOM3D_GPU_NO_PACK") != nullptr; // (read as before, to compare)
	static const bool unkept = getenv("OPENXCOM3D_GPU_NO_KEPT_PACK") != nullptr; // (mapped as read, as before, to compare)
	packed.on = false;
	packed.off = packed.off || unpacked;
	const bool blocks = pendingRead.pixelSize > 1 && !output.perRay;
	if (packed.off || context.es() || !Gl::MapBufferRange || !Gl::UnmapBuffer || blocks || output.results || columns <= 0 || rows <= 0)
	{
		return false;
	}
	if (packed.kept < 0)
	{
		// (OpenGL 4.4, or the extension: NVIDIA's driver gives the 3.3 context asked for, with the extension)
		Gl::Int major = 0, minor = 0, extensions = 0;
		Gl::GetIntegerv(Gl::MAJOR_VERSION, &major);
		Gl::GetIntegerv(Gl::MINOR_VERSION, &minor);
		bool storage = major > 4 || (major == 4 && minor >= 4);
		if (!storage && Gl::GetStringi)
		{
			Gl::GetIntegerv(Gl::NUM_EXTENSIONS, &extensions);
			for (Gl::Int which = 0; which < extensions && !storage; ++which)
			{
				const char *const name = (const char *)Gl::GetStringi(Gl::EXTENSIONS, (Gl::UInt)which);
				storage = name && !strcmp(name, "GL_ARB_buffer_storage");
			}
		}
		while (Gl::GetError() != Gl::NoError) { } // (nothing else is waiting to be told: the frame's own errors were asked first)
		packed.kept = !unkept && storage && Gl::BufferStorage && Gl::ClientWaitSync ? 1 : 0;
	}
	if (!packed.buffers[0]) Gl::GenBuffers(5, packed.buffers);
	// (kept mapped no more, after a failure: the buffers made anew, mapped as read from now on)
	const auto giveUpKept = [&](const char *why) {
		for (int which = 0; which < 5; ++which)
		{
			if (packed.mapped[which])
			{
				Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
				Gl::UnmapBuffer(Gl::PIXEL_PACK_BUFFER);
			}
			packed.mapped[which] = nullptr;
			packed.sizes[which] = 0;
		}
		Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
		Gl::DeleteBuffers(5, packed.buffers);
		Gl::GenBuffers(5, packed.buffers);
		for (void *&fence : packed.fences)
		{
			if (fence) Gl::DeleteSync(fence);
			fence = nullptr;
		}
		packed.kept = 0;
		while (Gl::GetError() != Gl::NoError) { }
		Log(LOG_WARNING) << "OpenXcom3D GPU: 3DIso's pictures can't be read through buffers kept mapped (" << why << "): mapped as read, as before";
	};
	// (as readBack reads them: attachment, kind, bytes a pixel, wanted)
	struct Picture { int attachment, kind, bytes; bool wanted; };
	const Picture pictures[5] = { { 0, 0, 1, true }, { 1, 1, 4, true }, { 2, 0, 1, true }, { 4, 4, 4, output.isoResults != nullptr }, { 3, 2, 4, output.trueColor != nullptr } };
	// The buffers made at the pictures' size (kept mapped: a buffer's storage is made once, so one of another size is a new
	// buffer); tried again mapped as read, if keeping them mapped fails.
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		bool made = false, mapped = true;
		for (int which = 0; which < 5; ++which)
		{
			const Gl::SizeiPtr size = (Gl::SizeiPtr)columns * rows * pictures[which].bytes;
			if (!pictures[which].wanted || packed.sizes[which] == size) continue;
			made = true;
			if (packed.kept == 1)
			{
				if (packed.mapped[which])
				{
					Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
					Gl::UnmapBuffer(Gl::PIXEL_PACK_BUFFER);
					packed.mapped[which] = nullptr;
				}
				Gl::DeleteBuffers(1, &packed.buffers[which]);
				Gl::GenBuffers(1, &packed.buffers[which]);
				Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
				const Gl::UInt access = Gl::MAP_READ_BIT | Gl::MAP_PERSISTENT_BIT | Gl::MAP_COHERENT_BIT;
				Gl::BufferStorage(Gl::PIXEL_PACK_BUFFER, size, nullptr, access | Gl::CLIENT_STORAGE_BIT);
				packed.mapped[which] = (const Uint8 *)Gl::MapBufferRange(Gl::PIXEL_PACK_BUFFER, 0, size, access);
				mapped = mapped && packed.mapped[which];
			}
			else
			{
				Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
				Gl::BufferData(Gl::PIXEL_PACK_BUFFER, size, nullptr, Gl::STREAM_READ);
			}
			packed.sizes[which] = size;
		}
		if (packed.kept != 1 || !made) break;
		const Gl::Enum error = Gl::GetError();
		if (mapped && error == Gl::NoError) break;
		giveUpKept(mapped ? "an OpenGL error" : "not mapped");
	}
	// The copies, band by band where they are kept mapped (a band half a million pixels or more: copied on the view's
	// threads, see forEachBand), each band's rows where the whole picture has them, a fence after each band.
	const int bands = packed.kept == 1 ? std::max(1, std::min(PackedRead::MaxBands, (int)((size_t)columns * rows >> 19))) : 1;
	const int bandRows = (rows + bands - 1) / bands;
	for (void *&fence : packed.fences)
	{
		if (fence) Gl::DeleteSync(fence);
		fence = nullptr;
	}
	Gl::PixelStorei(Gl::PACK_ROW_LENGTH, 0);
	for (int band = 0; band < bands; ++band)
	{
		const int first = band * bandRows, count = std::min(rows, first + bandRows) - first;
		for (int which = 0; which < 5 && count > 0; ++which)
		{
			if (!pictures[which].wanted) continue;
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
			Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0 + pictures[which].attachment);
			const bool asLies = pictures[which].kind == 2 && trueSwizzled; // (3DIso's full colours, blue first already)
			Gl::ReadPixels(0, first, columns, count, asLies ? Gl::RGBA : ReadFormats[pictures[which].kind], asLies ? Gl::UNSIGNED_BYTE : ReadTypes[pictures[which].kind],
				(void *)((size_t)first * columns * pictures[which].bytes));
		}
		if (packed.kept == 1) packed.fences[band] = Gl::FenceSync(Gl::SYNC_GPU_COMMANDS_COMPLETE, 0);
	}
	packed.bands = bands;
	packed.bandRows = bandRows;
	Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
	if (Gl::GetError() != Gl::NoError)
	{
		while (Gl::GetError() != Gl::NoError) { }
		packed.off = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: 3DIso's pictures could not be copied into pack buffers: read as before";
		return false;
	}
	packed.on = true;
	return true;
}

/**
 * packPending's pictures, taken from its buffers into the view's: all of them mapped into memory (the card waited for
 * only where it hasn't finished them yet), or already mapped, the card's fence waited for; then copied band by band on
 * the view's threads where it gives them (see Output::bands), then given back (not those kept mapped).
 * @return Whether all of them were read.
 */
bool FirstPersonGpu::State::readPacked(const Output &output, int columns, int rows, Timing *timing)
{
	const auto start = std::chrono::steady_clock::now();
	struct Picture { Uint8 *pixels; int bytes; bool wanted; const Uint8 *mapped; };
	Picture pictures[5] = { { output.color, 1, true, nullptr }, { (Uint8 *)output.depth, 4, true, nullptr }, { output.glow, 1, true, nullptr },
		{ (Uint8 *)output.isoResults, 4, output.isoResults != nullptr, nullptr }, { (Uint8 *)output.trueColor, 4, output.trueColor != nullptr, nullptr } };
	const bool kept = packed.kept == 1;
	bool read = true;
	// (kept mapped: a band's copies done when its fence is; lost after 5 s)
	const auto bandIn = [&](int band) {
		void *const fence = band < packed.bands ? packed.fences[band] : nullptr;
		for (int tries = 0; fence; ++tries)
		{
			const Gl::Enum waited = Gl::ClientWaitSync(fence, Gl::SYNC_FLUSH_COMMANDS_BIT, 100000000u);
			if (waited == Gl::ALREADY_SIGNALED || waited == Gl::CONDITION_SATISFIED) return true;
			if (waited != Gl::TIMEOUT_EXPIRED || tries >= 50) return false;
		}
		return false;
	};
	for (Picture &picture : pictures)
	{
		if (!read) break;
		if (!picture.wanted) continue;
		const int which = (int)(&picture - pictures);
		const size_t size = (size_t)columns * rows * picture.bytes;
		if (packed.sizes[which] != (Gl::SizeiPtr)size || !picture.pixels)
		{
			read = false;
			break;
		}
		if (kept)
		{
			picture.mapped = packed.mapped[which];
		}
		else
		{
			Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[which]);
			picture.mapped = (const Uint8 *)Gl::MapBufferRange(Gl::PIXEL_PACK_BUFFER, 0, (Gl::SizeiPtr)size, Gl::MAP_READ_BIT);
		}
		if (!picture.mapped)
		{
			read = false;
			break;
		}
	}
	if (read)
	{
		// (3DIso's findings, where the view takes them as they are: handed over after the band's colours and depths, not copied)
		const bool handOver = pictures[3].mapped && output.isoKeys && *output.isoKeys;
		const auto copy = [&](int first, int end) {
			for (const Picture &picture : pictures)
			{
				if (!picture.mapped || (handOver && &picture == &pictures[3])) continue;
				const size_t rowBytes = (size_t)columns * picture.bytes;
				// (the palette colours into the view's surface, row by row at its pitch; the rest as they are)
				if (picture.pixels == output.color && output.colorPitch != columns)
				{
					for (int row = first; row < end; ++row) std::memcpy(output.color + (size_t)row * output.colorPitch, picture.mapped + (size_t)row * columns, columns);
				}
				else
				{
					std::memcpy(picture.pixels + (size_t)first * rowBytes, picture.mapped + (size_t)first * rowBytes, (size_t)(end - first) * rowBytes);
				}
			}
			// (the view not ready to take them: copied as the rest)
			if (handOver && !(*output.isoKeys)(first, end, (const Uint32 *)pictures[3].mapped))
			{
				std::memcpy(pictures[3].pixels + (size_t)first * columns * 4, pictures[3].mapped + (size_t)first * columns * 4, (size_t)(end - first) * columns * 4);
			}
		};
		// (rows first to end, on the view's threads where it gives them)
		const auto copyRows = [&](int first, int end) {
			if (output.bands && *output.bands) (*output.bands)(end - first, [&](int from, int to) { copy(first + from, first + to); });
			else copy(first, end);
		};
		if (kept)
		{
			// (each band as soon as the card has copied it)
			for (int band = 0; band < packed.bands && read; ++band)
			{
				read = bandIn(band);
				const int first = band * packed.bandRows, end = std::min(rows, first + packed.bandRows);
				if (read && end > first) copyRows(first, end);
			}
		}
		else
		{
			copyRows(0, rows);
		}
	}
	for (void *&fence : packed.fences)
	{
		if (fence) Gl::DeleteSync(fence);
		fence = nullptr;
	}
	for (Picture &picture : pictures)
	{
		if (!picture.mapped || kept) continue;
		Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, packed.buffers[&picture - pictures]);
		read = Gl::UnmapBuffer(Gl::PIXEL_PACK_BUFFER) != 0 && read;
	}
	Gl::BindBuffer(Gl::PIXEL_PACK_BUFFER, 0);
	if (timing)
	{
		timing->read = millisecondsSince(start);
	}
	return read && Gl::GetError() == Gl::NoError;
}

bool FirstPersonGpu::finishRays(Timing *timing)
{
	State &state = *_state;
	state.idle(); // (a frame sent on its way: drawn first, see castRaysAhead)
	if (state.aheadFailed)
	{
		state.aheadFailed = false;
		state.failed = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the graphics card failed: the CPU draws from now on";
		return false;
	}
	if (state.failed || (!state.pendingRead.on && !state.pendingRead.done))
	{
		return false;
	}
	bool read = false, lost = false;
	state.run([&] {
		state.readPending(timing); // (read already if something was to draw into its pictures meanwhile)
		read = state.pendingRead.done && state.pendingRead.ok;
		lost = state.pendingRead.lost;
		state.pendingRead.done = false;
		state.pendingRead.lost = false;
	});
	if (!read && !lost)
	{
		state.failed = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the graphics card failed: the CPU draws from now on";
	}
	return read;
}

void FirstPersonGpu::dropPendingRead()
{
	State &state = *_state;
	state.idle();
	state.pendingRead.on = state.pendingRead.done = state.pendingRead.lost = false;
	state.packed.on = false;
}

bool FirstPersonGpu::castRaysAhead(const Frame &frame, const Output &output)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	// (the job holds its own copies; what they point to is the view's, left as it is until finishRays)
	auto held = std::make_shared<std::pair<Frame, Output>>(frame, output);
	state.post([&state, held] {
		if (!state.draw(held->first, held->second, nullptr))
		{
			if (!state.overLimit) state.aheadFailed = true;
			state.pendingRead.on = state.pendingRead.done = false;
			state.pendingRead.lost = true; // (no pictures: the frame drawn again on the CPU, see finishRays)
		}
	});
	return true;
}

bool FirstPersonGpu::castRays(const Frame &frame, const Output &output, Timing *timing)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	bool drawn = false;
	state.run([&] { drawn = state.draw(frame, output, timing); });
	if (!drawn && !state.overLimit)
	{
		state.failed = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the graphics card failed: the CPU draws from now on";
	}
	return drawn;
}


/**
 * The frame put together on the card (see State::present).
 */
bool FirstPersonGpu::present(const Present &frame)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	bool done = false;
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	if (!frame.pixels)
	{
		const auto found = state.presentTargets.find({frame.width, frame.height});
		if (found != state.presentTargets.end() && found->second.surface.prepare(frame.width, frame.height))
		{
			state.run([&] { done = state.present(frame); });
			if (done) state.post([] { Gl::Finish(); });
		}
	}
	else
#endif
		state.run([&] { done = state.present(frame); });
	if (!done && !frame.pixels)
	{
		state.directFailed = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: direct presentation unavailable, using readback";
	}
	return done;
}

bool FirstPersonGpu::presentEye(EyeFrame &frame)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	bool done = false;
	state.run([&] { done = state.presentEye(frame); });
	return done;
}

void *FirstPersonGpu::eyeFence(int slot)
{
	State &state = *_state;
	if (state.failed || slot < 0 || slot >= 3)
	{
		return nullptr;
	}
	void *fence = nullptr;
	state.run([&] {
		// (The slot's last fence: nobody waits on it any more, the display's thread holds another slot.)
		state.stages.begin(StageFence);
		if (state.eyeFences[slot]) Gl::DeleteSync(state.eyeFences[slot]);
		fence = state.eyeFences[slot] = Gl::FenceSync(Gl::SYNC_GPU_COMMANDS_COMPLETE, 0);
		Gl::Flush(); // (so the fence is on its way: the waiter is in another context)
		state.stages.end();
	});
	return fence;
}

void FirstPersonGpu::waitForPresentation()
{
	_state->idle();
}

bool FirstPersonGpu::canPresentDirect() const
{
	if (_state->directFailed || !windowContextCurrent()) return false;
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	return true; // IOSurface bridges the two independent CGL profiles.
#else
	return sharesContext();
#endif
}

bool FirstPersonGpu::sharesContext() const
{
	return _state->context.shared();
}

void *FirstPersonGpu::shareContext()
{
#ifdef __ANDROID__
	// Made once, by whichever asks first (the renderer's thread or the VR shell's): EGL's default display, as both use
	// it (its initialising is counted on Android, and this one is never undone), an OpenGL ES 3.2 context no thread
	// ever makes current.
	static std::mutex making;
	static bool tried = false;
	static void *root = nullptr;
	std::lock_guard<std::mutex> lock(making);
	if (tried)
	{
		return root;
	}
	tried = true;
	typedef void *(*GetDisplay)(void *);
	typedef unsigned (*Initialize)(void *, int *, int *);
	typedef unsigned (*ChooseConfig)(void *, const int *, void **, int, int *);
	typedef void *(*CreateContext)(void *, void *, void *, const int *);
	const int EglNone = 0x3038, EglSurfaceType = 0x3033, EglPbufferBit = 1, EglRenderableType = 0x3040, EglOpenGlEs3Bit = 0x40, EglContextMajor = 0x3098, EglContextMinor = 0x30FB;
	void *const library = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
	const auto getDisplay = library ? (GetDisplay)dlsym(library, "eglGetDisplay") : nullptr;
	const auto initialize = library ? (Initialize)dlsym(library, "eglInitialize") : nullptr;
	const auto chooseConfig = library ? (ChooseConfig)dlsym(library, "eglChooseConfig") : nullptr;
	const auto createContext = library ? (CreateContext)dlsym(library, "eglCreateContext") : nullptr;
	void *const display = getDisplay ? getDisplay(nullptr) : nullptr;
	int major = 0, minor = 0, configCount = 0;
	void *config = nullptr;
	const int configWanted[] = { EglSurfaceType, EglPbufferBit, EglRenderableType, EglOpenGlEs3Bit, EglNone };
	const int contextWanted[] = { EglContextMajor, 3, EglContextMinor, 2, EglNone };
	if (display && initialize && chooseConfig && createContext && initialize(display, &major, &minor) && chooseConfig(display, configWanted, &config, 1, &configCount) && configCount > 0)
	{
		root = createContext(display, config, nullptr, contextWanted);
	}
	if (!root) Log(LOG_INFO) << "OpenXcom3D GPU: no context to share textures through: each context on its own";
	return root;
#else
	return nullptr;
#endif
}

void *FirstPersonGpu::takePresentFence()
{
	void *fence = nullptr;
	_state->run([&] { std::swap(fence, _state->presentFence); });
	return fence;
}

void FirstPersonGpu::frameShown(void *fence)
{
	State &state = *_state;
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	if (state.displayed) state.displayed->shown(fence);
#else
	std::lock_guard<std::mutex> lock(state.shownMutex);
	if (state.shownFence) std::swap(state.shownFence, fence); // (an older one not waited for yet: deleted below, on the card's thread)
	else state.shownFence = fence, fence = nullptr;
	if (fence) state.run([fence] { Gl::DeleteSync(fence); });
#endif
}

namespace
{
std::mutex windowNoting;
FirstPersonGpu::WindowContext windowNoted;
}

void FirstPersonGpu::noteWindowContext()
{
	WindowContext found;
#if defined(__linux__) && !defined(__ANDROID__)
	static const char *const asked = getenv("OPENXCOM3D_GPU_DIRECT");
	if (Screen::useOpenGL() && !(asked && std::strcmp(asked, "0") == 0))
	{
		// (SDL's libEGL, opened again: the same one; a window that draws through GLX has no EGL context current)
		if (void *const library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL))
		{
			typedef void *(*GetCurrent)();
			typedef unsigned (*QueryContext)(void *, void *, int, int *);
			const auto currentContext = (GetCurrent)dlsym(library, "eglGetCurrentContext");
			const auto currentDisplay = (GetCurrent)dlsym(library, "eglGetCurrentDisplay");
			const auto queryContext = (QueryContext)dlsym(library, "eglQueryContext");
			void *const context = currentContext ? currentContext() : nullptr, *const display = currentDisplay ? currentDisplay() : nullptr;
			int config = 0;
			if (context && display && queryContext && queryContext(display, context, 0x3028, &config)) // (EGL_CONFIG_ID)
			{
				found.display = display;
				found.context = context;
				found.config = config;
			}
		}
	}
#elif defined(_WIN32)
	// (WGL: the window's device context, its context and its pixel format, see windowsCurrentContext)
	static const char *const asked = getenv("OPENXCOM3D_GPU_DIRECT");
	if (Screen::useOpenGL() && !(asked && std::strcmp(asked, "0") == 0))
	{
		windowsCurrentContext(&found.display, &found.context, &found.config);
	}
#elif defined(__APPLE__) && !defined(__NO_OPENGL)
	const char *asked = getenv("OPENXCOM3D_GPU_DIRECT");
	if (Screen::useOpenGL() && !(asked && std::strcmp(asked, "0") == 0))
		found.context = CGLGetCurrentContext();
#endif
	std::lock_guard<std::mutex> lock(windowNoting);
	windowNoted = found;
}

FirstPersonGpu::WindowContext FirstPersonGpu::windowContext()
{
	std::lock_guard<std::mutex> lock(windowNoting);
	return windowNoted;
}

bool FirstPersonGpu::windowContextCurrent()
{
#if defined(__linux__) && !defined(__ANDROID__)
	static void *(*currentContext)() = nullptr;
	if (!currentContext)
	{
		void *const library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
		currentContext = library ? (void *(*)())dlsym(library, "eglGetCurrentContext") : nullptr;
		if (!currentContext) return false;
	}
	const void *const now = currentContext();
	return now && now == windowContext().context;
#elif defined(_WIN32)
	void *deviceContext = nullptr, *now = nullptr;
	int pixelFormat = 0;
	return windowsCurrentContext(&deviceContext, &now, &pixelFormat) && now == windowContext().context;
#elif defined(__APPLE__) && !defined(__NO_OPENGL)
	const auto now = CGLGetCurrentContext();
	return now && now == windowContext().context;
#else
	return false;
#endif
}

unsigned FirstPersonGpu::presentedTexture(int width, int height)
{
	const auto found = _state->presentTargets.find({ width, height });
	if (found == _state->presentTargets.end()) return 0;
#if defined(__APPLE__) && !defined(__NO_OPENGL)
	_state->displayed = &found->second.surface;
	return _state->displayed->texture();
#else
	return found->second.frame;
#endif
}

/**
 * The depth of the units and effects last drawn for a view of this size: read back when something
 * drawn on the CPU after them needs it after all (an icon's or a number's place hidden or not).
 */
bool FirstPersonGpu::readEffectsDepth(int width, int height, float *depth)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	bool read = false;
	state.run([&] {
		const auto final = state.effectsFinalGo.find({ width, height });
		if (final == state.effectsFinalGo.end()) return;
		const auto drawn = state.effectTargets.find({ width, height, final->second });
		if (drawn == state.effectTargets.end() || !drawn->second.framebuffer) return;
		state.stages.picture(width, height, false);
		state.stages.begin(StageDepthFetched);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, drawn->second.framebuffer);
		state.readPicture(1, width, height, 1, depth, width);
		state.stages.end();
		read = Gl::GetError() == Gl::NoError;
	});
	return read;
}

/**
 * One pixel of the depth of the units and effects last drawn for a view of this size (see readEffectsDepth): read as
 * four floats, the form every kind of OpenGL gives a picture of fractions in.
 */
bool FirstPersonGpu::readEffectsDepthAt(int width, int height, int pixelX, int pixelY, float &depth)
{
	State &state = *_state;
	if (state.failed || pixelX < 0 || pixelY < 0 || pixelX >= width || pixelY >= height)
	{
		return false;
	}
	bool read = false;
	state.run([&] {
		const auto final = state.effectsFinalGo.find({ width, height });
		if (final == state.effectsFinalGo.end()) return;
		const auto drawn = state.effectTargets.find({ width, height, final->second });
		if (drawn == state.effectTargets.end() || !drawn->second.framebuffer) return;
		state.stages.picture(width, height, false);
		state.stages.begin(StageDepthAsked);
		Gl::BindFramebuffer(Gl::FRAMEBUFFER, drawn->second.framebuffer);
		Gl::ReadBuffer(Gl::COLOR_ATTACHMENT0 + 1);
		float four[4] = {};
		Gl::ReadPixels(pixelX, pixelY, 1, 1, Gl::RGBA, Gl::FLOAT, four);
		state.stages.end();
		depth = four[0];
		read = Gl::GetError() == Gl::NoError;
	});
	return read;
}

/**
 * The frame's units and effects on the card, over the rays' pictures kept there.
 */
bool FirstPersonGpu::drawEffects(const Effects &effects, const Output &output, Timing *timing)
{
	State &state = *_state;
	if (state.failed)
	{
		return false;
	}
	// A temporary capacity miss during a chain reaction isn't a driver failure.
	// Fall back for this frame only. Real GL failures still trip the circuit breaker below.
	const size_t limit = state.maxBufferTexels;
	if (effects.prims.size() / 4 > limit || effects.bytes->size() > std::min(limit, Effects::AtlasLimit) || effects.bins.size() > limit)
	{
		static bool warned = false;
		if (!warned)
		{
			Log(LOG_WARNING) << "OpenXcom3D GPU: effects exceed the buffer limit for this frame, retrying next frame";
			warned = true;
		}
		return false;
	}
	bool drawn = false;
	state.run([&] { drawn = state.drawEffects(effects, output, timing); });
	if (!drawn)
	{
		state.failed = true;
		Log(LOG_WARNING) << "OpenXcom3D GPU: the graphics card failed at the units and effects: the CPU draws from now on";
	}
	return drawn;
}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
