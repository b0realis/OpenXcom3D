// Asset-free release check for #400. Render on a worker and verify the
// actual SDL window after composition. Run both routes in fresh processes.
#include "Engine/FileMap.h"
#include "Engine/Options.h"
#include "Engine/Screen.h"
#include "Engine/Surface.h"
#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonGpu.h"
#include "FirstPerson/FirstPersonGpuGl.h"
#ifdef __APPLE__
#include "FirstPerson/FirstPersonMacSurface.h"
#endif
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

#include "Engine/Exception.h"
#undef main
namespace OpenXcom { Exception::Exception(const std::string &message) : std::runtime_error(message) {} }

using namespace OpenXcom;

static void check(bool result, const char *why)
{
	if (!result) throw std::runtime_error(why);
}

static void checkFilters(bool direct)
{
	Options::fpsRenderer = 1;
	Options::useOpenGL = Options::useScaleFilter = Options::useHQXFilter = Options::useXBRZFilter = false;
	Options::useOpenGLShader = "Shaders/CRT.OpenGL.shader";
	for (bool saved : {false, true})
	{
		Options::fpsOpenGLOutputSet = saved;
		check(FirstPerson::beforeDisplay() == direct && !Options::useOpenGL && !FirstPerson::displayFilterBends()
			&& Options::useOpenGLShader == "Shaders/CRT.OpenGL.shader" && Options::fpsOpenGLOutputSet == saved,
			"Disabled filter changed options, revived an old shader or chose the wrong output");
		for (bool *filter : {&Options::useScaleFilter, &Options::useHQXFilter, &Options::useXBRZFilter, &Options::useOpenGL})
		{
			*filter = true;
			check(!FirstPerson::beforeDisplay() && *filter, "Overrode explicit display filter");
			*filter = false;
		}
	}
	Options::fpsRenderer = 0;
	check(!FirstPerson::beforeDisplay(), "CPU renderer forced GL");
}

static void checkFrame(bool direct, const std::string &data, bool fallback)
{
	// On X11 the SDL window requests the bundled application icon.
	Options::setDataFolder(data + "/");
	FileMap::clear(false, false);
	const int w = 640, h = 400;
	Options::fpsRenderer = 1;
	Options::displayWidth = Options::baseXResolution = w;
	Options::displayHeight = Options::baseYResolution = h;
	// Exercise both unfiltered GL and a player-selected GL window with sharing off.
	Options::useOpenGL = !direct;
	if (!direct) Options::useOpenGLShader.clear();
	check(SDL_Init(SDL_INIT_VIDEO) == 0, "SDL video unavailable");
	SDL_WM_SetCaption("Oxce3D presentation test", nullptr);
	Screen screen;
	if (fallback)
	{
		check(!Screen::useOpenGL() && screen.getWidth()==w && screen.getHeight()==h, "GL refusal lost the software display");
		screen.resetDisplay(false);
		check(!Screen::useOpenGL() && Options::fpsRenderer==1, "Software retry changed renderer preferences");
		return;
	}
	check(Screen::useOpenGL() && Options::useOpenGL == !direct, "GL output unavailable or filter changed");
	FirstPersonGpu::noteWindowContext();
	check(FirstPersonGpu::windowContextCurrent() == direct, "Unexpected window sharing");
	if (direct) check(FirstPerson::canPresentOnCard(), "Window shader unavailable");
	Surface view(w, h), canvas(1, 1);
	canvas.clear();
	std::vector<Uint32> pixels(w * h);
	unsigned texture = 0;
#ifdef __APPLE__
	MacFrameSurface surface;
	if (direct) check(surface.prepare(w, h), "IOSurface import failed");
#endif
	bool drawn = false;
	std::thread worker([&] {
		GpuContext context;
		if (!context.create(0)) return;
#ifdef __APPLE__
		if (direct)
		{
			if (!surface.bind(w, h)) return;
			texture = surface.texture();
		}
		else
#else
		if (context.shared() != direct) return;
#endif
		{
			unsigned fbo = 0;
			Gl::GenFramebuffers(1, &fbo);
			Gl::BindFramebuffer(Gl::FRAMEBUFFER, fbo);
			Gl::GenTextures(1, &texture);
			Gl::BindTexture(Gl::TEXTURE_2D, texture);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MIN_FILTER, Gl::NEAREST);
			Gl::TexParameteri(Gl::TEXTURE_2D, Gl::TEXTURE_MAG_FILTER, Gl::NEAREST);
			Gl::TexImage2D(Gl::TEXTURE_2D, 0, Gl::RGBA8, w, h, 0, Gl::RGBA, Gl::UNSIGNED_BYTE, nullptr);
			Gl::FramebufferTexture2D(Gl::FRAMEBUFFER, Gl::COLOR_ATTACHMENT0, Gl::TEXTURE_2D, texture, 0);
		}
		// Different colours on each half catch flipped rows and swapped channels.
		const float red[] = {1, 0, 0, 1}, blue[] = {0, 0, 1, 1};
		Gl::ClearBufferfv(Gl::COLOR, 0, blue);
		Gl::Enable(Gl::SCISSOR_TEST);
		Gl::Scissor(0, 0, w, h / 2);
		Gl::ClearBufferfv(Gl::COLOR, 0, red);
		if (!direct) Gl::ReadPixels(0, 0, w, h, Gl::BGRA, Gl::UNSIGNED_BYTE, pixels.data());
		Gl::Finish();
		drawn = Gl::GetError() == Gl::NoError;
		context.destroy();
	});
	worker.join();
	check(drawn && texture, "Renderer could not complete its frame");
	auto *hud = screen.getSurface();
	SDL_FillRect(hud, nullptr, FirstPerson::presentKey(hud));
	SDL_Rect box = {0, 0, 32, 32};
	SDL_FillRect(hud, &box, SDL_MapRGB(hud->format, 0, 255, 0));
	SDL_Color palette[256] = {};
	if (direct) FirstPerson::presentOnCard(texture, nullptr, canvas.getSurface(), 1, palette);
	FirstPerson::presentView(&view, direct ? nullptr : pixels.data());
	screen.flip();
	SDL_Surface *grab = SDL_LoadBMP("frame.bmp");
	check(grab && grab->w == w && grab->h == h, "No display capture");
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x)
		{
			const Uint8 *p = (Uint8 *)grab->pixels + y * grab->pitch + x * grab->format->BytesPerPixel;
			const bool green = x < 32 && y < 32;
			check(p[0] == (y >= h / 2 ? 255 : 0) && p[1] == (green ? 255 : 0)
				&& p[2] == (!green && y < h / 2 ? 255 : 0), "Window lost the frame or HUD");
		}
	SDL_FreeSurface(grab);
}

int main(int argc, char **argv)
{
	try
	{
		check(argc == 4, "Expected route, test mode and engine data directory");
		const bool direct = std::string(argv[1]) == "direct";
		checkFilters(direct);
		const std::string mode(argv[2]);
		if (mode == "frame" || mode == "fallback") checkFrame(direct, argv[3], mode == "fallback");
		std::cout << "PASS presentation " << argv[1] << " " << argv[2] << "\n";
	}
	catch (const std::exception &error)
	{
		std::cerr << "Presentation failed: " << error.what() << "\n";
		return 1;
	}
	return 0;
}
