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
 * FirstPersonViewGpu.cpp: the view's rays on the graphics card, run beside the CPU's.
 *
 * FirstPersonViewGpu.cpp: the view's rays on the graphics card (setting "Renderer": GPU).
 *
 * The card casts the rays castAllRays would (FirstPersonGpu: the same walk and the same shading,
 * as a shader) and its picture, depth and glow land in the view's own buffers, so everything
 * drawn after the rays (units, items, smoke, effects, the HUD) works on it unchanged. Where the
 * card can't be had, or fails, the CPU draws as ever.
 *
 * The CPU renderer is the reference. With OPENXCOM3D_GPU_SHADOW set the CPU draws the picture
 * and the card casts the same rays beside it: every thirtieth frame each ray is checked against
 * the CPU's own castRay and each colour against the CPU's picture, and the log gets both
 * renderers' times and the counts that differ. (OPENXCOM3D_GPU_DEVICE: the card, by number;
 * OPENXCOM3D_GPU_SCALE: the shadow's picture so many times the view's size, for timing;
 * OPENXCOM3D_GPU_DUMP: a folder for both pictures of the last check.)
 */
#include "FirstPersonView.h"
#include <cmath>
#include <cstdio>
#include <atomic>
#include <cstdlib>
#include <chrono>
#include <set>
#include <sstream>
#include <thread>
#include "../Engine/Logger.h"
#include "../Battlescape/TileEngine.h"
#include "../Battlescape/Map.h"
#include "../Battlescape/Projectile.h"
#include "../Battlescape/Explosion.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleItem.h"
#include "../Mod/RuleItem.h"
#include "../Engine/Options.h"
#include "../Mod/Mod.h"
#include "../Savegame/SavedBattleGame.h"
#include "FirstPersonApi.h"
#include "FirstPersonGpu.h"
#include "FirstPersonViewShared.h"
#include "FirstPersonViewRayWalk.h"

namespace OpenXcom
{

namespace
{

/// How far along a ray the card's light shafts add up the light in the air, in voxels (the shader's ShaftReach: keep the two
/// alike), and a little more for single precision: smoke farther from the eye than both lights no ray (see fillFrame).
const double LightShaftReach = 320.0, LightShaftReachSlack = 2.0;

/// The one renderer on the card. Opening it takes a moment (the driver builds the shaders: seconds, the
/// first time), so it is opened on the side the first time a view asks, and is null until it is
/// ready (the CPU draws meanwhile), and for good where there is none (asked for by number in
/// OPENXCOM3D_GPU_DEVICE: that card or none).
struct SharedGpu
{
	std::unique_ptr<FirstPersonGpu> gpu;
	std::atomic<FirstPersonGpu*> ready { nullptr };
	std::atomic<bool> opened { false }; // (the opening is over, with a card or without)
	std::atomic<int> builtExtras { -1 }; // (the settings its programs were built for, see programExtras; -1: not yet)
	std::thread opening;
	bool tried = false;
	std::set<int> warmed;         // the kinds of frame drawn ahead on it (see gpuCastAllRays)
	bool llvmWanted = false;      // opened again with Mesa's LLVM: the self-check found ACO wrong (see reopenWithLlvm)
	bool compilerSettled = false; // the verdict on its compiler it opened with kept in the options (see keepCompilerVerdict)
	bool acoJudged = false;       // ... and the self-check's verdict on ACO
	~SharedGpu()
	{
		if (opening.joinable()) opening.join();
	}
};

/// The settings the card's programs hang on, as FirstPersonGpu::prebuild takes them: "Coloured lights", "Reflections" and
/// "Light shafts" (with "True colour"), "Supersampling", "Surface relief", "Metallic surfaces", 3DIso.
int programExtras()
{
	// Palette views and insets never request mirrors. Even a full-colour 3DIso
	// frame disables reflections in fillFrame. Avoid compiling those large
	// shaders on first launch when only the Battlescape canvas can be shown.
	const bool colourView = Options::fpsTrueColor && (FirstPerson::viewResolutionOnDisplay() || Options::fpsVrMode != 0);
	const bool colourLights = colourView || (Options::fpsIso && Options::fpsTrueColor);
	return (colourLights && Options::fpsColoredLights ? 1 : 0) | (colourView && Options::fpsReflections ? 2 : 0) | (colourLights && Options::fpsLightShafts ? 8 : 0)
		| (Options::fpsSupersampling > 0 ? 4 : 0) | (Options::fpsSurfaceRelief > 0 ? 16 : 0) | (Options::fpsMetallic > 0 ? 128 : 0)
		| (Options::fpsIso ? 256 : 0); // (3DIso's too, research)
}

SharedGpu &theSharedGpu()
{
	static SharedGpu shared;
	return shared;
}

FirstPersonGpu *sharedGpu(bool open, bool *opened = nullptr)
{
	SharedGpu &shared = theSharedGpu();
	if (opened) *opened = shared.opened.load();
	if (open && !shared.tried)
	{
		shared.tried = true;
		FirstPersonGpu::noteWindowContext(); // (the game window's context, current on this thread: the card may join its share group)
		FirstPersonGpu::noteCompilerVerdict(Options::fpsCardCompiler, shared.llvmWanted); // (the compiler as found before, see FirstPersonGpu::Compiler)
		shared.opening = std::thread([&shared] {
			const char *device = getenv("OPENXCOM3D_GPU_DEVICE");
			// (The programs for "Coloured lights", "Reflections", "Light shafts" and "Surface relief", if those are on, before the card is called ready.)
			const int extras = programExtras();
			FirstPersonGpu::beginProgress(extras); // (for "PREPARING 3D...": see FirstPersonView::gpuProgress)
			shared.gpu = device ? FirstPersonGpu::open(atoi(device)) : FirstPersonGpu::openAny();
			if (shared.gpu) shared.gpu->prebuild(extras);
			shared.builtExtras = extras;
			shared.ready = shared.gpu.get();
			shared.opened = true;
		});
	}
	return shared.ready.load();
}

}

FirstPersonGpu *readyFirstPersonGpu()
{
	return sharedGpu(false);
}

namespace
{
std::atomic<unsigned> gpuGeneration { 0 }; // (see firstPersonGpuGeneration)
}

unsigned firstPersonGpuGeneration()
{
	return gpuGeneration.load();
}

/**
 * The game is ending: the renderer is closed now, while the driver is whole. Left to the end of the program, it was
 * still being opened when the game was quit soon after a start with no shader cache (the driver building the card's
 * programs: tens of seconds the first time), and the driver's own clean-up at the program's end (registered when its
 * library was loaded, so run before ours) ran under the building: a crash at exit, in the driver, on the renderer's
 * thread. So the programs still to be built ahead are left, and the one being built is given a moment; built, the
 * renderer is closed as ever (its thread ends with its context). Still building (with no cache one program took 20 to
 * 40 s here), the program ends at once without anyone's clean-up: the window is gone and everything is saved by now,
 * and the driver's clean-up is what crashed (waiting it out kept a windowless game alive that long).
 */
void closeFirstPersonGpu()
{
	SharedGpu &shared = theSharedGpu();
	FirstPersonGpu::stopBuilding();
	shared.tried = true; // (and none is opened from now on)
	if (shared.opening.joinable())
	{
		const auto start = std::chrono::steady_clock::now();
		while (!shared.opened && std::chrono::steady_clock::now() - start < std::chrono::seconds(2))
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		if (!shared.opened)
		{
			Log(LOG_INFO) << "OpenXcom3D GPU: the game ends while the driver is still building the card's programs: it ends at once, without the driver's clean-up";
			std::_Exit(EXIT_SUCCESS);
		}
		shared.opening.join();
	}
	shared.ready = nullptr;
	shared.gpu.reset();
	shared.opened = true;
}

namespace
{

int requestedSamples()
{
	return Options::fpsSupersampling >= 2 ? 4 : Options::fpsSupersampling == 1 ? 2 : 1;
}

/// Sums over the shadow run's frames since its last line in the log.
struct ShadowStats
{
	int frames = 0;
	double cpu = 0.0, upload = 0.0, draw = 0.0, read = 0.0;
	long checkedRays = 0, differentRays = 0;
	long checkedPixels = 0, differentPixels = 0;
	int detailed = 0; // differing rays written out in full so far
};

/*
 * The card's self-check. A driver can build our programs wrong where every other draws them right: a player's Steam
 * Deck (Mesa's driver for AMD's cards) drew every face black with "Surface relief" on, the rays' walk right, only
 * the colour lost (GitHub issue #276), and its water black with "Reflections" (#282), while NVIDIA's, Intel's and
 * Mesa's own software drivers drew the same save right. So the card's pictures are checked here, and what comes out
 * wrong is left out:
 * - once a run, the card's plain picture (none of the finer settings: the picture is the CPU's, ray for ray) against
 *   the CPU's own. Unlike it, the CPU draws the 3D view for the rest of the run;
 * - the finer parts each built into a program of their own (CardPart), on each kind of frame as it is drawn ahead,
 *   and every CheckEvery while playing (a smaller picture then, so no frame waits long for it): the frame's picture
 *   against the same frame's without them. None of them ever makes a lit pixel pure black (a mirror keeps at least
 *   a sixth of the face's own colour, the relief tilts a face by a shade or two, lights only add), and the broken
 *   driver's are just that, (0, 0, 0). Where more than CardBlackMost of the picture is, the parts are left out one
 *   at a time until it is right, those left out before the last that fixed it given back if it stays right with
 *   them, and what stays out is out of every frame for the rest of the run. The log names them.
 * On a driver whose shader compiler ACO built our programs wrong (Mesa's for AMD's cards, 26.1.0 to 26.1.2: see
 * FirstPersonGpu::Compiler), the card opened with ACO is on trial: the plain picture unlike the CPU's or any part wrong, and
 * it is opened again with Mesa's LLVM for the rest of the run (see reopenWithLlvm), the CPU drawing meanwhile, and checked
 * anew there; everything right on the kinds of frame drawn ahead, ACO stays. The options keep the verdict either way.
 * (A healthy card draws no program it hasn't built: the extra pictures are the plain one's and the frame's own.)
 */
enum CardPart { PartRelief = 1, PartReflections = 2, PartMetal = 4, PartLightShafts = 8, PartColouredLights = 16, AllCardParts = 31 };
const int CardPartCount = 5;
const char *const CardPartNames[CardPartCount] = { "Surface relief", "Reflections", "Metallic surfaces", "Light shafts", "Coloured lights" };
const double CardBlackMost = 0.015;    // the share of a picture that may be black where the plain one is lit
const double CardPlainMostDiffering = 0.1; // ... of the plain picture's rays whose colour may differ from the CPU's
const int CardLitLuma = 40;            // a pixel of the plain picture this bright (0..255) is lit
const double CheckEvery = 20.0;        // seconds between two checks while playing

/// The finer parts a frame has on.
int cardParts(const FirstPersonGpu::Frame &frame)
{
	return (frame.relief > 0.0f ? PartRelief : 0) | (frame.reflections ? PartReflections : 0) | (frame.metal > 0 ? PartMetal : 0)
		| (frame.lightShafts ? PartLightShafts : 0) | (frame.colorLightCount > 0 ? PartColouredLights : 0); // (a frame without a light draws without them)
}

/// The frame without those of them.
void leaveOut(FirstPersonGpu::Frame &frame, int parts)
{
	if (parts & PartRelief) frame.relief = 0.0f;
	if (parts & PartReflections) frame.reflections = false;
	if (parts & PartMetal) frame.metal = 0;
	if (parts & PartLightShafts) frame.lightShafts = frame.lightShaftsOn = false;
	if (parts & PartColouredLights)
	{
		frame.colorLightsOn = false;
		frame.colorLightCount = 0;
	}
}

/// Their names, for the log.
std::string cardPartNames(int parts)
{
	std::string names;
	for (int part = 0; part < CardPartCount; ++part)
	{
		if (!(parts & (1 << part))) continue;
		if (!names.empty()) names += ", ";
		names += CardPartNames[part];
	}
	return names.empty() ? "none" : names;
}

/// What the check has found on this card this run, and its pictures.
struct CardCheck
{
	bool plainChecked = false; // the plain picture checked against the CPU's
	bool refused = false;      // ... and unlike it: the CPU draws the 3D view
	int broken = 0;            // the parts left out of every frame (CardPart)
	std::chrono::steady_clock::time_point nextLook {}; // the next check while playing
	std::vector<Uint8> colors, glows;
	std::vector<float> depths;
	std::vector<Uint32> plain, tried;
	// (OPENXCOM3D_GPU_SELF_CHECK_FAKE, for testing the check: these parts (CardPart; 32 the plain picture against the
	// CPU's) come out black in its own pictures, as the broken driver's did; with 64, only in the checks while playing;
	// with 128, only on a card whose ACO is on trial, see FirstPersonGpu::Compiler)
	int fake = getenv("OPENXCOM3D_GPU_SELF_CHECK_FAKE") ? atoi(getenv("OPENXCOM3D_GPU_SELF_CHECK_FAKE")) : 0;
	bool off = getenv("OPENXCOM3D_GPU_NO_SELF_CHECK") != nullptr; // (none at all: for timing)
	bool playing = false; // (the check under way is one while playing)
	std::string acoWrong; // what the check found wrong on a card whose ACO is on trial (empty: nothing): opened again with LLVM
};

CardCheck &cardCheck()
{
	static CardCheck check;
	return check;
}

/**
 * A picture for the check, a ray a pixel, as the player sees it (0x00RRGGBB a pixel): the full colour, or the palette's.
 * @return False if the card wouldn't draw it.
 */
bool checkPicture(FirstPersonGpu *gpu, const FirstPersonGpu::Frame &frame, bool fullColor, std::vector<Uint32> &rgb)
{
	CardCheck &check = cardCheck();
	const int columns = (frame.width + frame.pixelSize - 1) / frame.pixelSize, rows = (frame.height + frame.pixelSize - 1) / frame.pixelSize;
	const size_t count = (size_t)columns * rows;
	check.colors.resize(count);
	check.glows.resize(count);
	check.depths.resize(count);
	rgb.assign(count, 0u);
	FirstPersonGpu::Output output = { check.colors.data(), columns, check.depths.data(), check.glows.data(), nullptr, fullColor ? rgb.data() : nullptr, true };
	if (!gpu->castRays(frame, output, nullptr))
	{
		return false;
	}
	for (size_t at = 0; at < count; ++at)
	{
		if (fullColor) rgb[at] &= 0xFFFFFFu;
		else
		{
			const SDL_Color &color = frame.palette ? frame.palette[check.colors[at]] : SDL_Color{ 0, 0, 0, 0 };
			rgb[at] = (Uint32)color.r << 16 | (Uint32)color.g << 8 | color.b;
		}
	}
	if ((check.fake & cardParts(frame)) && (!(check.fake & 64) || check.playing) && (!(check.fake & 128) || gpu->compiler().onTrial))
	{
		std::fill(rgb.begin(), rgb.end(), 0u); // (as the broken driver drew it)
	}
	return true;
}

/// The share of `tried` that is pure black where `plain` is lit.
double blackShare(const std::vector<Uint32> &plain, const std::vector<Uint32> &tried)
{
	size_t black = 0;
	for (size_t at = 0; at < plain.size() && at < tried.size(); ++at)
	{
		const Uint32 lit = plain[at];
		const int luma = (int)(((lit >> 16) & 255) * 30 + ((lit >> 8) & 255) * 59 + (lit & 255) * 11) / 100;
		black += luma >= CardLitLuma && tried[at] == 0u;
	}
	return plain.empty() ? 0.0 : (double)black / plain.size();
}

/// A verdict on the card's compiler, kept in the options (see FirstPersonGpu::Compiler), and saved at once: the next start
/// opens the card by it, and a Cancel on the options screen doesn't undo it.
void keepCompilerVerdict(const std::string &verdict)
{
	if (Options::fpsCardCompiler == verdict)
	{
		return;
	}
	Options::fpsCardCompiler = verdict;
	Options::save();
	Log(LOG_INFO) << "OpenXcom3D GPU: the compiler's verdict kept for later starts: " << (verdict.empty() ? std::string("none") : verdict);
}

/**
 * The card opened again with Mesa's LLVM (the self-check found its ACO wrong, see CardCheck): the renderer closed and opened
 * anew on the side, as the first time (FirstPersonGpu::State::settleCompiler opens it with LLVM), the CPU drawing meanwhile;
 * what views and the mode keep of the old one forgotten (see firstPersonGpuGeneration), the kinds of frame drawn ahead and
 * the check begun anew on the new one. Not while anything of this frame is on the old one: the caller casts this frame's rays
 * on the CPU.
 */
void reopenWithLlvm(FirstPersonGpu *gpu)
{
	CardCheck &check = cardCheck();
	keepCompilerVerdict("LLVM|" + gpu->compiler().key);
	Log(LOG_WARNING) << "OpenXcom3D GPU: self-check: " << check.acoWrong << " with Mesa's ACO compiler (" << gpu->name() << "): the card opened again with LLVM, the CPU draws meanwhile";
	SharedGpu &shared = theSharedGpu();
	shared.ready = nullptr;
	++gpuGeneration;
	if (shared.opening.joinable()) shared.opening.join(); // (done long since: its card was ready)
	const auto closing = std::chrono::steady_clock::now();
	shared.gpu.reset(); // (its thread ends, closing its context)
	Log(LOG_INFO) << "OpenXcom3D GPU: the card with ACO closed in " << (int)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - closing).count() << " ms";
	shared.builtExtras = -1;
	shared.warmed.clear();
	shared.compilerSettled = shared.acoJudged = false;
	shared.llvmWanted = true;
	shared.opened = false;
	shared.tried = false; // (the next frame that asks opens it)
	check = CardCheck();
}

}

/**
 * Reads the view's state for the card (the view's private parts, hence a friend of it).
 */
struct FirstPersonViewGpuAccess
{
	static void fillFrame(const FirstPersonView &view, FirstPersonGpu::Frame &frame, int scale);
	static bool checkPlain(FirstPersonView &view, FirstPersonGpu *gpu, const FirstPersonGpu::Frame &frame);
	static void checkParts(FirstPersonGpu *gpu, const FirstPersonGpu::Frame &frame, bool fullColor, bool playing);
};

/**
 * The card's self-check, once a run (see CardCheck): this frame's plain picture on the card against the CPU's, ray for
 * ray (the CPU's rays drawn into the view for it; the frame's own are drawn after).
 * @return False if they differ: the CPU draws the 3D view from now on.
 */
bool FirstPersonViewGpuAccess::checkPlain(FirstPersonView &view, FirstPersonGpu *gpu, const FirstPersonGpu::Frame &frame)
{
	CardCheck &check = cardCheck();
	check.plainChecked = true;
	FirstPersonGpu::Frame plain = frame;
	leaveOut(plain, AllCardParts);
	plain.samples = 1;
	plain.softShadows = plain.allLightShadows = plain.ambientOcclusion = plain.smoothLight = false;
	plain.liquidScreens = false;
	plain.lightMaps = false; // (the lights' shadows by their rays, as the CPU's)
	// (the CPU's rays: a ray a pixel or a block of them, as renderRows takes it; on Auto bigger blocks for a big view, where
	// the card has a ray a pixel)
	const int width = view.getWidth(), height = view.getHeight();
	const bool bigView = width > AutoPixelMaxWidth || height > AutoPixelMaxHeight;
	plain.pixelSize = Options::fpsPixelSize == 0 ? (bigView ? 2 : 1) : std::clamp(Options::fpsPixelSize, 1, 3);
	const int columns = (width + plain.pixelSize - 1) / plain.pixelSize, rows = (height + plain.pixelSize - 1) / plain.pixelSize;
	const auto start = std::chrono::steady_clock::now();
	if (!checkPicture(gpu, plain, false, check.plain))
	{
		return true; // (no picture: the card's own failure, the frame goes to the CPU as ever)
	}
	std::vector<Uint8> card(check.colors.begin(), check.colors.begin() + (size_t)columns * rows);
	view.runOnAllThreads(&FirstPersonView::renderRows);
	long differing = 0;
	for (int row = 0; row < rows; ++row)
	{
		const Uint8 *cpuRow = view.getRaw(0, row * plain.pixelSize);
		for (int column = 0; column < columns; ++column)
		{
			differing += cpuRow[column * plain.pixelSize] != card[(size_t)row * columns + column];
		}
	}
	const double share = (check.fake & 32) && (!(check.fake & 128) || gpu->compiler().onTrial) ? 1.0 : (double)differing / std::max(1, columns * rows);
	const bool wrong = share > CardPlainMostDiffering;
	// (a card whose ACO is on trial opened again with LLVM, see reopenWithLlvm; any other refused: the CPU draws the 3D view)
	const bool onTrial = gpu->compiler().onTrial;
	check.refused = wrong && !onTrial;
	std::ostringstream line;
	line.setf(std::ios::fixed);
	line.precision(2);
	line << "OpenXcom3D GPU: self-check: the card's plain picture against the CPU's, " << share * 100.0 << "% of " << columns * rows << " rays differ ("
		<< (int)std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms)"
		<< (check.refused ? ": this card draws the 3D view wrong, the CPU draws it" : wrong ? ": Mesa's ACO compiler draws it wrong" : "");
	const SeverityLevel level = wrong ? LOG_WARNING : LOG_INFO; // (the macro takes no expression of its own)
	Log(level) << line.str();
	if (wrong && onTrial)
	{
		check.acoWrong = "the plain picture unlike the CPU's";
	}
	return !wrong;
}

/**
 * The card's self-check of the finer parts (see CardCheck): the frame's picture against its picture without them. If
 * more than CardBlackMost of it is black where the plain one is lit, the parts that do it are found and left out.
 * @param fullColor The player sees the full-colour picture (else the palette's).
 * @param playing Made while playing (else on a kind of frame drawn ahead): the log has only what is found wrong.
 */
void FirstPersonViewGpuAccess::checkParts(FirstPersonGpu *gpu, const FirstPersonGpu::Frame &frame, bool fullColor, bool playing)
{
	CardCheck &check = cardCheck();
	const int asked = cardParts(frame) & ~check.broken;
	if (!asked)
	{
		return;
	}
	check.playing = playing;
	FirstPersonGpu::Frame plain = frame;
	leaveOut(plain, AllCardParts);
	if (!checkPicture(gpu, plain, fullColor, check.plain))
	{
		return;
	}
	auto blackWithout = [&](int left) {
		FirstPersonGpu::Frame like = frame;
		leaveOut(like, left | check.broken);
		return checkPicture(gpu, like, fullColor, check.tried) ? blackShare(check.plain, check.tried) : 0.0;
	};
	const double black = blackWithout(0);
	std::ostringstream line;
	line.setf(std::ios::fixed);
	line.precision(2);
	line << "OpenXcom3D GPU: self-check" << (playing ? " while playing" : "") << ": " << cardPartNames(asked) << ", " << black * 100.0 << "% of the picture black where the plain one is lit";
	if (black <= CardBlackMost)
	{
		if (!playing)
		{
			Log(LOG_INFO) << line.str();
		}
		return;
	}
	if (gpu->compiler().onTrial)
	{
		// (a card whose ACO is on trial: opened again with LLVM, see reopenWithLlvm; no programs built to find which parts)
		check.acoWrong = cardPartNames(asked) + " drawn wrong";
		Log(LOG_WARNING) << line.str();
		return;
	}
	// The parts left out one at a time, until the picture is right; then those left out before the last given back, each,
	// if it stays right with it (an innocent part left out on the way).
	int left = 0, last = 0;
	for (int part = 0; part < CardPartCount; ++part)
	{
		const int bit = 1 << part;
		if (!(asked & bit)) continue;
		left |= bit;
		last = bit;
		if (blackWithout(left) <= CardBlackMost) break;
	}
	for (int part = 0; part < CardPartCount; ++part)
	{
		const int bit = 1 << part;
		if ((left & bit) && bit != last && blackWithout(left & ~bit) <= CardBlackMost) left &= ~bit;
	}
	check.broken |= left;
	line << ": " << cardPartNames(left) << " drawn wrong by this card (" << gpu->name() << "), left out of the 3D view for this run";
	Log(LOG_WARNING) << line.str();
}

/**
 * A frame for the card as renderRows and shadeHit have it: the world, the camera, the scene.
 * @param scale The picture so many times the view's own size each way (the shadow run's timing); 1: the view's.
 */
void FirstPersonViewGpuAccess::fillFrame(const FirstPersonView &view, FirstPersonGpu::Frame &frame, int scale)
{
	const int width = view.getWidth() * scale, height = view.getHeight() * scale;
	// The frame as renderRows has it.
	frame.tiles = view._tileViews.data();
	frame.changedTiles = view._snapshotTracked ? &view._snapshotChanged : nullptr; // (see FirstPersonGpu::State::encodeTiles)
	frame.tilesOf = &view;
	frame.tileFlags = view._tileFlags.data();
	frame.swings = view._doorSwings.data();
	frame.swingCount = (int)view._doorSwings.size();
	frame.size[0] = view._save->getMapSizeX();
	frame.size[1] = view._save->getMapSizeY();
	frame.size[2] = view._save->getMapSizeZ();
	frame.maxDistance = view._maxDistance;
	frame.clipTop = view._flight ? view._isoTop : 0.0f; // (3DIso's flight: see FirstPersonView::setFlightCamera)
	frame.isoTurned = view._isoTurned ? 1 : 0; // (3DIso turned: see FirstPersonView::setIsoTurn)
	for (int axis = 0; axis < 3; ++axis)
	{
		frame.eye[axis] = (float)view._eye[axis];
		frame.forward[axis] = (float)view._forward[axis];
		frame.right[axis] = (float)view._right[axis];
		frame.up[axis] = (float)view._up[axis];
	}
	frame.halfPlaneWidth = (float)view._halfFovTangent;
	frame.halfPlaneHeight = (float)(view._halfFovTangent * height / width);
	// An eye's picture in VR (see FirstPersonView::useEyeCamera): its image plane as renderRows has it for an eye.
	frame.eyeAxis[0] = view._eyePass ? (float)view._eyeAxisX * scale : 0.0f;
	frame.eyeAxis[1] = view._eyePass ? (float)view._eyeAxisY * scale : 0.0f;
	frame.eyeFocal = view._eyePass ? (float)view._eyeFocal * scale : 0.0f;
	// Setting "VR foveation": an eye's rays thinned away from its view axis (see FirstPersonGpuShaders.h, foveaStep).
	const int foveation = view._eyePass ? std::clamp(Options::fpsVrFoveation, 0, 2) : 0;
	frame.fovea[0] = foveation == 2 ? 0.38f : foveation == 1 ? 0.55f : 0.0f;
	frame.fovea[1] = foveation == 2 ? 0.65f : 0.85f;
	frame.width = width;
	frame.height = height;
	// (Auto on the card: a ray a pixel whatever the view's size, which is what the card is for; a small view always has one,
	// and so has an eye's picture.)
	frame.pixelSize = scale > 1 || view._eyePass || width * height <= SmallViewPixels || Options::fpsPixelSize == 0 ? 1 : std::clamp(Options::fpsPixelSize, 1, 3);
	// Share the effective scale with camera snapping and the frame-rate log.
	frame.rayScale = scale > 1 ? 1.0f : 100.0f / view.renderScalePercent();
	frame.goggles = view._nightVision;
	frame.ghostScale = std::clamp(Options::fpsGhostOpacity, 10, 100) / (GhostNearOpacity * 100.0f);
	frame.seeThroughCrops = Options::fpsSeeThroughCrops;
	// The scene, as shadeHit and colorOutsideMap read it.
	static std::vector<Uint8> roofed;
	roofed.resize(view._tileLights.size());
	for (size_t index = 0; index < roofed.size(); ++index) roofed[index] = view._tileLights[index].roofed;
	frame.colors = &view._colors;
	frame.roofed = roofed.data();
	frame.topLining = view._topLining.empty() ? nullptr : view._topLining.data();
	frame.waterAtEdge = view._waterModel && !view._waterAtEdge.empty() ? view._waterAtEdge.data() : nullptr;
	frame.groundModel = view._groundModel;
	frame.waterModel = view._waterModel;
	frame.hullModel = view._hullModel;
	frame.hullAcross = view._hullAcross;
	std::copy(view._waterColors, view._waterColors + 3, frame.waterColors);
	frame.rockBase = view._rockBase;
	frame.sky = (int)view._sky;
	frame.enclosed = view._enclosed;
	frame.surfaceLevel = view._surfaceLevel;
	std::copy(&view._waveSteps[0][0], &view._waveSteps[0][0] + 18, frame.waveSteps);
	frame.animationBlend = view._animationBlend;
	frame.sightView = view._save->getTileEngine()->getMaxViewDistance() * (float)Position::TileXY;
	frame.sightMod = view._save->getMod()->getMaxViewDistance() * (float)Position::TileXY;
	frame.fogOfWar = Options::fpsFogOfWar;
	frame.unseenTerrain = Options::fpsUnseenTerrain;
	frame.haze = Options::fpsHaze;
	frame.shadows = Options::fpsShadows;
	frame.smoothLighting = view._smoothLighting;
	frame.discreetEdge = Options::fpsDiscreetEdge;
	frame.samples = requestedSamples();
	frame.softShadows = Options::fpsSoftShadows;
	frame.allLightShadows = Options::fpsAllLightShadows;
	frame.ambientOcclusion = Options::fpsAmbientOcclusion;
	frame.relief = Options::fpsSurfaceRelief >= 2 ? ReliefStrong : Options::fpsSurfaceRelief == 1 ? ReliefSubtle : 0.0f;
	frame.metal = view._ufos.empty() || Options::fpsMetallic <= 0 ? 0 : 2; // (only where there is a UFO; an older profile's Sheen, 1, is on too)
	frame.palette = view.getPalette();
	frame.smoothLight = (Options::fpsSmoothLight || ((view._iso || view._isoTurned) && (view._isoExtras & FirstPersonView::IsoExtraSmoothLight))) && view._wantsTrueColor;
	frame.reflections = Options::fpsReflections && view._wantsTrueColor && (view._waterColors[0] != 0 || view._anyGlass || frame.metal >= 2); // (only where there is a sea, window glass or still water, or a UFO's metal to mirror: "Reflections" is every mirror's switch)
	frame.liquidScreens = Options::fpsLiquidScreens;
	// The coloured lights (setting "Coloured lights", in full colour): the shots in flight (but plain bullets and arrows), a thrown thing that burns, the
	// explosions, the muzzle flash, and the nearest fires; sixteen at most, in that order.
	frame.colorLightCount = 0;
	const bool isoLights = (view._iso || view._isoTurned) && (view._isoExtras & FirstPersonView::IsoExtraColouredLight); // (3DIso's extra "coloured light")
	const bool isoFrame = view._iso || view._isoTurned;
	frame.colorLightsOn = (isoFrame ? isoLights : Options::fpsColoredLights) && view._wantsTrueColor; // (3DIso: its own switch, see IsoExtraColouredLight)
	// (3DIso on the map's slant: its own coloured light, in the palette's picture too, as renderRows adds it; not under the map's
	// night vision)
	const bool isoColour = view._iso && isoLights && view._map && !view._map->getNightVisionColor();
	if ((frame.colorLightsOn || isoColour) && view._map)
	{
		const double isoFrom[3] = { view._isoMiddle[0], view._isoMiddle[1], view._isoViewLevel * 24.0 };
		view.gatherColouredLights(frame.colorLights, frame.colorLightCount, 16, isoLights ? isoFrom : view._eye);
	}
	frame.isoColourLights = isoColour ? frame.colorLightCount : 0;
	frame.lampCount = (int)std::min<size_t>(16, view._nearbyLights.size());
	for (int lamp = 0; lamp < 16; ++lamp)
	{
		for (int axis = 0; axis < 3; ++axis) frame.lamps[lamp][axis] = lamp < frame.lampCount ? view._nearbyLights[lamp].pos[axis] : 0.0f;
		frame.lamps[lamp][3] = lamp < frame.lampCount ? view._nearbyLights[lamp].strength : 0.0f;
	}
	frame.flashlight = !view._flashlight || view._aimLight == 2 ? 0 : view._aimLight == 1 ? 3 : view._aimLight == 3 ? 4 : view._dynamicFlashlight ? 2 : 1;
	frame.flareCount = (int)std::min<size_t>(8, view._flareLights.size());
	for (int flare = 0; flare < 8; ++flare)
	{
		const bool burning = flare < frame.flareCount;
		for (int axis = 0; axis < 3; ++axis) frame.flares[flare][axis] = burning ? view._flareLights[flare].pos[axis] : 0.0f;
		frame.flares[flare][3] = burning ? view._flareLights[flare].fade : 0.0f;
		frame.flareFlicker[flare] = burning ? view._flareLights[flare].flicker : 0.0f;
	}
	// Light shafts (setting "Light shafts", in full colour): only in a frame that has what shows them, smoke somewhere
	// on the map or the sea all round, and a light to show (else the plain program draws, at its own speed).
	frame.lightShafts = frame.shaftSmoke = frame.shaftSmokeNear = false;
	frame.shaftAir = view._colors.underwater ? 0.0005f : 0.0f;
	frame.lightShaftsOn = Options::fpsLightShafts && view._wantsTrueColor;
	if (frame.lightShaftsOn)
	{
		// (and whether any of it lies within the shafts' reach: the shader adds up the light in the air along each ray no farther
		// than its ShaftReach from the eye, and finds a tile's smoke from half a tile before the tile to half a tile past it across
		// the tile's level, on that level only, see smokeAt. Where the box round all the smoke seen (voxels) lies farther off, no
		// ray finds any, and the rays leave the light in the air out: the same picture, a ray's full colour kept to 255 by the
		// picture it is put in as the shafts' own sum kept it. 3DIso's far eye has all of it out of reach, and so has a soldier
		// far from the smoke. The tiles seen that smoke are all in _fireAndSmokeTiles, see snapshotTiles.)
		const int sizeX = view._save->getMapSizeX(), sizeY = view._save->getMapSizeY(), tileCount = view._save->getMapSizeXYZ();
		int low[3] = { sizeX, sizeY, tileCount }, high[3] = { -1, -1, -1 };
		for (const int tile : view._fireAndSmokeTiles)
		{
			if (tile >= tileCount || tile >= (int)view._tileViews.size() || !view._tileViews[tile].smoke) continue;
			const int place[3] = { tile % sizeX, (tile / sizeX) % sizeY, tile / (sizeX * sizeY) };
			for (int axis = 0; axis < 3; ++axis)
			{
				low[axis] = std::min(low[axis], place[axis]);
				high[axis] = std::max(high[axis], place[axis]);
			}
		}
		frame.shaftSmoke = high[0] >= 0;
		if (frame.shaftSmoke)
		{
			const double boxLow[3] = { (low[0] - 0.5) * Position::TileXY, (low[1] - 0.5) * Position::TileXY, (double)low[2] * Position::TileZ };
			const double boxHigh[3] = { (high[0] + 1.5) * Position::TileXY, (high[1] + 1.5) * Position::TileXY, (high[2] + 1.0) * Position::TileZ };
			double awaySquared = 0.0;
			for (int axis = 0; axis < 3; ++axis)
			{
				const double outside = std::max(0.0, std::max(boxLow[axis] - view._eye[axis], view._eye[axis] - boxHigh[axis]));
				awaySquared += outside * outside;
			}
			frame.shaftSmokeNear = awaySquared <= (LightShaftReach + LightShaftReachSlack) * (LightShaftReach + LightShaftReachSlack);
		}
		const bool lampsShine = frame.lampCount > 0 && (view._colors.underwater || view._colors.night > 0.3f);
		// #424. The rays and the final smoke blend must agree. From 3DIso's distant
		// eye no ray reaches land smoke, even when a shot briefly adds a light.
		const bool lit = frame.flashlight || frame.flareCount > 0 || lampsShine || frame.colorLightCount > 0;
		frame.lightShafts = lit && (frame.shaftSmokeNear || frame.shaftAir > 0.0f);
	}
	for (int axis = 0; axis < 3; ++axis)
	{
		frame.flashlightPos[axis] = view._flashlightPos[axis];
		frame.forwardInVoxels[axis] = view._flashlightAim[axis]; // (the flashlight's way: the camera's forward, or aimed, see aimFlashlight)
		frame.muzzleFlashPos[axis] = view._muzzleFlashPos[axis];
	}
	frame.muzzleFlashLight = view._muzzleFlashLight;
	// UFO lights, crafts' mirrors, wall paints.
	const size_t tileCount = view._tileViews.size();
	frame.ufoLightsOn = view._ufoLightsOn;
	frame.ufoOfTile = view._ufoOfTile.size() == tileCount ? view._ufoOfTile.data() : nullptr;
	frame.ufoPhaseOfTile = view._ufoPhaseOfTile.size() == tileCount ? view._ufoPhaseOfTile.data() : nullptr;
	frame.ufoPartsOfTile = view._ufoPartsOfTile.size() == tileCount ? view._ufoPartsOfTile.data() : nullptr;
	std::copy(&view._ufoPulse[0][0], &view._ufoPulse[0][0] + 32, frame.ufoPulse);
	frame.ufoBreath = view._ufoBreath;
	std::copy(view._ufoFaceShade, view._ufoFaceShade + 64, frame.ufoFaceShade);
	std::copy(view._ufoRoofedFaceShade, view._ufoRoofedFaceShade + 64, frame.ufoRoofedFaceShade);
	frame.ufos = &view._ufos;
	const SDL_Color *gamePalette = view.getPalette();
	for (int color = 0; color < 256; ++color)
	{
		frame.black[color] = gamePalette && gamePalette[color].r * 299 + gamePalette[color].g * 587 + gamePalette[color].b * 114 < 14000;
	}
	static std::vector<FirstPersonGpu::WallPaint> wallPaints;
	wallPaints.clear();
	for (const FirstPersonView::WallPaint &paint : view._wallPaints) wallPaints.push_back({ paint.wall, paint.donor, paint.donorWest, paint.openEnd, paint.kind, paint.paintGroup, paint.donorTile, paint.donorPart });
	frame.wallPaint = Options::fpsWallPaint;
	frame.wallPaintOf = view._wallPaintOf.size() == tileCount * 2 ? view._wallPaintOf.data() : nullptr;
	frame.wallPaints = wallPaints.data();
	frame.wallPaintCount = (int)wallPaints.size();
	static std::vector<FirstPersonGpu::Mirror> mirrors;
	mirrors.clear();
	for (const FirstPersonView::Mirror &mirror : view._mirrors)
	{
		FirstPersonGpu::Mirror sent;
		std::copy(mirror.lo, mirror.lo + 3, sent.lo);
		std::copy(mirror.size, mirror.size + 3, sent.size);
		for (int axis = 0; axis < 2; ++axis)
		{
			sent.sum[axis] = mirror.sum[axis];
			sent.symmetric[axis] = mirror.symmetric[axis];
			sent.start[axis] = mirror.start[axis].data();
			sent.startCount[axis] = mirror.start[axis].size();
			// (along an axis our own craft doesn't mirror, its far skin in place of the open faces: see FirstPersonView::mirroredColor)
			const bool farSkin = !mirror.symmetric[axis] && mirror.ownCraft && mirror.hull && !mirror.farEnd[axis].empty();
			sent.pos[axis] = farSkin ? mirror.farEnd[axis].data() : mirror.pos[axis].data();
			sent.posCount[axis] = farSkin ? mirror.farEnd[axis].size() : mirror.pos[axis].size();
			sent.outer[axis] = mirror.outer[axis].data();
			sent.outerCount[axis] = mirror.outer[axis].size();
		}
		sent.ownCraft = mirror.ownCraft;
		sent.hull = mirror.hull;
		mirrors.push_back(sent);
	}
	frame.mirrorOfTile = view._mirrorOfTile.size() == tileCount ? view._mirrorOfTile.data() : nullptr;
	frame.mirrors = mirrors.data();
	frame.mirrorCount = (int)mirrors.size();
	// (Setting "Reflections": the units the mirrors show. Not for a headset's eyes, drawn in one go.)
	static std::vector<Sint32> mirrorUnits;
	mirrorUnits.clear();
	if (frame.reflections && frame.palette && !view._eyePass) view.mirrorUnits(mirrorUnits);
	frame.mirrorUnits = mirrorUnits.size() > 1 && mirrorUnits[0] > 0 ? mirrorUnits.data() : nullptr;
	frame.mirrorUnitNumbers = (int)mirrorUnits.size();
	// 3DIso (research), turned or not: its own camera on the card: parallel rays (see uOrtho) clipped as renderRows clips them,
	// the map's rules (black past it and where the squad hasn't been), a ray a pixel; no mirrors (their own goes are cast
	// from the eye).
	// 3DIso's flight (research): its far eye's rays cast from a plane near the map (see uOrtho 2), its ceiling fading in.
	if (view._flight && !view._isoTurned)
	{
		frame.cutFade = view._flightCeiling;
		frame.unknownDark = view._flightUnknownDark;
		frame.distanceShare = view._flightDistanceShare;
		const double middle[3] = { view._save->getMapSizeX() * 8.0, view._save->getMapSizeY() * 8.0, view._save->getMapSizeZ() * 12.0 };
		double ahead = 0.0;
		for (int axis = 0; axis < 3; ++axis) ahead += (middle[axis] - view._eye[axis]) * (axis == 2 ? ZScale : 1.0) * view._forward[axis];
		if (ahead > 4096.0)
		{
			frame.ortho = 2;
			frame.orthoSpan = (float)ahead;
			for (int axis = 0; axis < 3; ++axis) frame.orthoCentre[axis] = (float)(view._eye[axis] + view._forward[axis] * ahead / (axis == 2 ? ZScale : 1.0));
		}
	}
	// (3DIso: the dither pattern carried along with the picture, see FirstPersonView::setIsoCamera)
	for (int axis = 0; axis < 2; ++axis) frame.ditherShift[axis] = view._iso || view._isoTurned ? view._isoDitherShift[axis] : 0;
	if (view._iso || view._isoTurned)
	{
		frame.clipTop = view._isoTop;
		frame.clipSoftness = view._isoCutSoftness;
		frame.clipBottom = view._isoLowLevel * 24.0f;
		frame.isoTurned = view._iso ? 2 : 1; // (2: on the map's slant, ghosts solid as on the map)
		frame.ortho = 1;
		for (int axis = 0; axis < 3; ++axis) frame.orthoCentre[axis] = (float)view._isoCentre[axis];
		frame.orthoSpan = (float)view._isoBack; // (the eye's distance its field of view was made for: see setIsoCamera)
		// (tilted flat, its slight perspective: the eye's rays from the plane through the view's middle, as the flight's)
		if (view._isoTurned && view._isoBack < FirstPersonView::IsoFarBack * 0.5)
		{
			frame.ortho = 2;
			frame.orthoSpan = (float)view._isoBack;
		}
		frame.pixelSize = 1;
		frame.reflections = false;
		frame.mirrorUnits = nullptr;
	}
	// 3DIso's original art painted on the card too (see FirstPersonView::IsoCardArt): the share of it, the store, the map's
	// pixels under the view's, the levels, the map's night vision, the smooth frames, and the extras that light it.
	const FirstPersonView::IsoCardArt &cardArt = view._isoCardArt;
	if (view._iso && cardArt.wanted && cardArt.tiles.size() == tileCount * 4 && view._map)
	{
		frame.isoArt = true;
		frame.isoVoxelShare = view._isoVoxelShare;
		frame.isoArtBytes = &cardArt.bytes;
		frame.isoArtInfo = &cardArt.info;
		frame.isoArtTiles = &cardArt.tiles;
		frame.isoArtGeneration = cardArt.generation;
		frame.isoMapOffset[0] = (int)view._isoOffset[0];
		frame.isoMapOffset[1] = (int)view._isoOffset[1];
		// (whole pixels taken at the view's middle, the rest small: single precision holds it to a fraction of a pixel)
		const double first[2] = { view.isoMapX(0) - frame.isoMapOffset[0], view.isoMapY(0) - frame.isoMapOffset[1] };
		const double middle[2] = { view.isoMapX(view.getWidth() / 2) - frame.isoMapOffset[0], view.isoMapY(view.getHeight() / 2) - frame.isoMapOffset[1] };
		for (int axis = 0; axis < 2; ++axis)
		{
			frame.isoMapWhole[axis] = (int)std::floor(middle[axis]);
			frame.isoMapPart[axis] = (float)(first[axis] - frame.isoMapWhole[axis]);
		}
		frame.isoMapStep = frame.isoMapStepY = (float)(1.0 / view._isoZoomTotal);
		frame.isoViewLevel = view._isoViewLevel;
		frame.isoLowLevel = view._isoLowLevel;
		frame.isoNightVision = view._map->getNightVisionColor();
		frame.isoSmooth = view._isoSmoothFactor;
		frame.isoSmoothShare = view._isoSmoothShare;
		const bool nightVision = frame.isoNightVision != 0;
		frame.isoLight = ((view._isoExtras & FirstPersonView::IsoExtraSmoothLight) && !nightVision ? 1 : 0)
			| ((view._isoExtras & FirstPersonView::IsoExtraTrueColour) && view._isoFull.size() == (size_t)view.getWidth() * view.getHeight() && !nightVision ? 2 : 0);
	}
}

/**
 * 3DIso on the card (research): each pixel's place in the map's order from what its ray met (see isoKeyOf; nothing met:
 * none), its marks' depth, and with full colour the palette colour it came with (one drawn over shows the palette's).
 */
void FirstPersonView::isoKeysFromCard(bool fullColor)
{
	if (!isoKeysSetup(fullColor)) return;
	// (the pixels in bands on all the view's threads: a picture the display's size is two million of them)
	runOnAllThreads(&FirstPersonView::isoKeysBands);
}

/**
 * What isoKeysFromCard's pixels share, found once a frame: each tile's object's slot and the art's floor's lead.
 * @param fullColor Whether the palette colours are noted too (see _isoPainted).
 * @return False where the view's buffers aren't the picture's size (nothing to do).
 */
bool FirstPersonView::isoKeysSetup(bool fullColor)
{
	const size_t pixels = (size_t)getWidth() * getHeight();
	if (_isoKeys.size() != pixels || _isoMarkDepth.size() != pixels || _isoCardResults.size() != pixels) return false;
	if (fullColor) _isoPainted.resize(pixels);
	// (each tile's object: behind the units or in front of them, see isoKeyOf; as the frame's snapshot found it, which took it
	// with each tile at hand: walking the whole map again here, a tile at a time, was a millisecond of every 3DIso frame on the
	// game's thread, more on a slow processor's, whatever the picture's size: a player, GitHub issue #309)
	const int tiles = _save->getMapSizeXYZ();
	_isoKeysObjectSlot.resize(tiles);
	if (_objectBehind.size() == (size_t)tiles)
	{
		for (int tile = 0; tile < tiles; ++tile) _isoKeysObjectSlot[tile] = _objectBehind[tile] ? 8 : 12;
	}
	else
	{
		for (int tile = 0; tile < tiles; ++tile) _isoKeysObjectSlot[tile] = (Uint8)(isoKeyOf(tile, O_OBJECT) & 15);
	}
	// (the art's floor lies 20 voxels in front of its depth, see paintIso: along the parallel rays that's 20 over their length
	// in the voxel grid)
	const double rayLength = std::sqrt(_forward[0] * _forward[0] + _forward[1] * _forward[1] + (_forward[2] / ZScale) * (_forward[2] / ZScale));
	_isoKeysFloorBack = (float)(20.0 / rayLength);
	_isoKeysFullColor = fullColor;
	return true;
}

/**
 * isoKeysFromCard's work on one thread: band by band as the threads take them (see runOnAllThreads).
 */
void FirstPersonView::isoKeysBands()
{
	const int height = getHeight(), bandCount = (height + BandRows - 1) / BandRows;
	for (int band = _rayWorkers.nextPiece++; band < bandCount; band = _rayWorkers.nextPiece++)
	{
		isoKeysRows(band * BandRows, std::min(height, (band + 1) * BandRows), _isoCardResults.data());
	}
}

/**
 * Each pixel's map order key and the depth its marks are tested at, from the card's packed findings, on rows of the
 * picture (its palette colours and depths already there).
 * @param first, end The rows.
 * @param results The card's findings, the whole picture's (a number a pixel).
 */
void FirstPersonView::isoKeysRows(int first, int end, const Uint32 *results)
{
	const int width = getWidth(), tiles = _save->getMapSizeXYZ();
	static const Uint8 partSlot[8] = { 0, 4, 6, 0, 0, 0, 0, 6 }; // (floor, west wall, north wall; 3: the object's own; 7: a door swinging, a wall)
	for (int y = first; y < end; ++y)
	{
		const Uint8 *row = getRaw(0, y);
		for (int x = 0; x < width; ++x)
		{
			const size_t at = (size_t)y * width + x;
			// (packed on the card, ISO_RESULTS: the tile | the part << 26 | met << 29 | the art's floor << 30 | no marks << 31)
			const Uint32 result = results[at], tile = result & 0x3FFFFFFu, part = (result >> 26) & 7;
			Uint32 key = 0;
			// The floor of tile zero has a valid order key of zero. Only the hit flag
			// distinguishes that surface from empty space for the decal depth test.
			const bool hit = (result & (1u << 29)) && row[x] && (int)tile < tiles;
			if (hit)
			{
				key = tile * 16 + (part == O_OBJECT ? _isoKeysObjectSlot[tile] : partSlot[part]);
			}
			_isoKeys[at] = key;
			_isoMarkDepth[at] = !hit || (result & (1u << 31)) ? Infinity : (result & (1u << 30)) ? _depthBuffer[at] - _isoKeysFloorBack : _depthBuffer[at];
			if (_isoKeysFullColor) _isoPainted[at] = row[x];
		}
	}
}

void FirstPersonView::gpuWarmUp()
{
	static const bool gpuShadow = getenv("OPENXCOM3D_GPU_SHADOW") != nullptr;
	if (gpuShadow || Options::fpsRenderer == 1)
	{
		sharedGpu(true);
	}
}

/**
 * Whether the card is there to draw on (setting "Renderer": GPU), opening it if nobody asked for it yet; and waits
 * for one still being opened, so long at most (the driver builds the shaders then: under a second where it kept them
 * from last time, many seconds the first time on a machine).
 * @param waitMilliseconds How long to wait at most; 0: not at all.
 * @return True if frames are drawn on the card from now on.
 */
bool FirstPersonView::gpuReady(int waitMilliseconds)
{
	if (Options::fpsRenderer != 1)
	{
		return false;
	}
	const auto start = std::chrono::steady_clock::now();
	bool opened = false;
	while (!sharedGpu(true, &opened))
	{
		// (opened and none ready: there is no card; or the time is up)
		if (opened || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= waitMilliseconds)
		{
			return sharedGpu(false) != nullptr;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
		SDL_PumpEvents(); // (the window answers its system meanwhile: one that doesn't for some seconds is taken for hung)
	}
	return true;
}

/**
 * Whether the card is still being opened (setting "Renderer": GPU), which starts if nobody asked for the card yet:
 * the wait in gpuReady is for this.
 * @return True while it is; false once it is open, or once it is known that there is none.
 */
int FirstPersonView::gpuProgress()
{
	return Options::fpsRenderer != 1 ? -1 : sharedGpu(false) ? 100 : FirstPersonGpu::openingProgress();
}

bool FirstPersonView::gpuProgramsStale()
{
	SharedGpu &shared = theSharedGpu();
	const int built = shared.builtExtras.load();
	return Options::fpsRenderer == 1 && shared.ready.load() && built >= 0 && built != programExtras();
}

void FirstPersonView::gpuBuildPrograms()
{
	SharedGpu &shared = theSharedGpu();
	FirstPersonGpu *gpu = shared.ready.load();
	if (!gpu) return;
	const int extras = programExtras();
	FirstPersonGpu::beginProgress(extras, false);
	gpu->prebuild(extras);
	shared.builtExtras = extras;
}

int FirstPersonView::gpuBuildProgress()
{
	return FirstPersonGpu::openingProgress();
}

bool FirstPersonView::gpuOpening()
{
	if (Options::fpsRenderer != 1)
	{
		return false;
	}
	bool opened = false;
	return !sharedGpu(true, &opened) && !opened;
}

void FirstPersonView::gpuForgetOldCard()
{
	const unsigned now = firstPersonGpuGeneration();
	if (_cardGeneration == now)
	{
		return;
	}
	_cardGeneration = now;
	_cardStarted = false; // (a frame started ahead on it: never finished)
	_cardOnCard = false;  // (a frame left there for the game's window, and its fence: gone with it)
	_cardFence = nullptr;
	_cardTexture = 0;
	_cardEyesKept = false;
}

void FirstPersonView::gpuDropPendingRead()
{
	if (FirstPersonGpu *gpu = sharedGpu(false)) gpu->dropPendingRead();
}

void FirstPersonView::gpuForgetModels()
{
	if (FirstPersonGpu *gpu = sharedGpu(false))
	{
		gpu->forgetModels();
	}
}

/**
 * Setting "Render scale": the share of the view's pixels, each way, the card casts rays for, the
 * rest magnified from them on the card (see FirstPersonGpu::Frame::rayScale): the setting's, or
 * on Auto the step the frame rate allows (see noteDrawTime). A small view (a camera's) is
 * always cast in full.
 */
int FirstPersonView::renderScalePercent() const
{
	if (getWidth() * getHeight() <= SmallViewPixels)
	{
		return 100;
	}
	// Battlescape 3DIso used to log the requested scale but always cast at 100%.
	// Honor a manual scale for 3D terrain. Keep Auto, original sprites and fades
	// on the map pixel grid. The HUD and units are composed at the output size.
	if ((_iso || _isoTurned) && !(_isoExtras & IsoExtraDisplay)
		&& (Options::fpsRenderScale == 0 || _isoVoxelShare < 1.0f))
	{
		return 100;
	}
	return Options::fpsRenderScale == 0 ? RenderScaleSteps[std::clamp(_renderScaleStep, 0, RenderScaleStepCount - 1)] : std::clamp(Options::fpsRenderScale, 50, 100);
}

/// The log's frame rate (see noteFrameRate): written after FrameRateLogMs of the view showing; a gap of FrameRateGapMs
/// without a frame (the view hidden, a menu over it) begins the count again.
const Uint32 FrameRateLogMs = 60000, FrameRateGapMs = 1000;

/**
 * Counts a frame for the log's frame rate (see setFrameRateLog) and, once the view has shown for a minute, writes it:
 * how many frames a second, how long each took to draw on average, how big the view is, and where its rays were cast
 * (the card, at what Render scale, or the processor). A player's log then tells how slow a laggy session was (GitHub
 * issue #288: a log of 3DIso lagging at the display's size, with no number in it). A gap in the frames (the view
 * hidden, a menu over it) begins the count again.
 * @param milliseconds This frame's drawing time.
 */
void FirstPersonView::noteFrameRate(double milliseconds)
{
	const Uint32 now = SDL_GetTicks();
	if (_frameRateFrames == 0 || now - _frameRateLast > FrameRateGapMs)
	{
		_frameRateStart = now;
		_frameRateFrames = _frameRateCardFrames = 0;
		_frameRateDrawMs = 0.0;
	}
	_frameRateLast = now;
	++_frameRateFrames;
	if (_gpuCastRays) ++_frameRateCardFrames;
	_frameRateDrawMs += milliseconds;
	if (now - _frameRateStart < FrameRateLogMs || _frameRateFrames < 2)
	{
		return;
	}
	const double seconds = (now - _frameRateStart) / 1000.0;
	std::ostringstream line;
	line.setf(std::ios::fixed);
	line.precision(1);
	line << "OpenXcom3D: " << _frameRateName << " at " << getWidth() << "x" << getHeight() << ", the last minute: "
		<< (_frameRateFrames - 1) / seconds << " frames a second, each drawn in " << _frameRateDrawMs / _frameRateFrames << " ms";
	if (_frameRateCardFrames * 2 > _frameRateFrames)
	{
		// Record the options alongside effective scale. A 4x sample request
		// can explain a large difference between otherwise identical reports.
		line << " (rays on the card, Render scale " << renderScalePercent() << "%" << (Options::fpsRenderScale == 0 ? " on Auto" : "")
			<< ", Supersampling set to " << requestedSamples() << "x, Surface relief " << Options::fpsSurfaceRelief;
		if (_iso || _isoTurned) line << ", Map camera " << Options::fpsMapCamera;
		line << ")";
	}
	else
	{
		line << " (rays on the processor)";
	}
	Log(LOG_INFO) << line.str();
	_frameRateFrames = 0;
	if (_voxelUnits) _voxelUnits->noteMinute(); // (units drawn as their sprites till their bodies were made: see there)
}

/**
 * Setting "Render scale" on Auto (dynamic resolution): the card's rays as fine as the frame
 * rate allows. A frame's time is the game's limit on the frame rate (60 a second if it has
 * none); the view's drawing, the card's work with it (its pictures are read back before the
 * frame is done), may take RenderScaleBudget of that. Over it, the rays go a step coarser;
 * a step finer when that step's time, reckoned from this one's by the rays there are (too high:
 * not all of a frame goes with the rays, so it errs towards staying), fits with room to spare.
 * It goes by the time smoothed over the last frames, waits after each change for the new
 * scale's times, and after a step back to coarser waits longer before it tries finer again,
 * so the picture doesn't flick between two scales.
 * Ignore isolated stalls, but respond to sustained overload even at a high FPS limit.
 * @param milliseconds How long this frame's drawing took.
 */
void FirstPersonView::noteDrawTime(double milliseconds)
{
	if (Options::fpsRenderScale != 0 || !_gpuCastRays || getWidth() * getHeight() <= SmallViewPixels
		|| ((_iso || _isoTurned) && !(_isoExtras & IsoExtraDisplay)))
	{
		_renderScaleTime = 0.0;
		_renderScaleSlow = 0;
		return;
	}
	const double budget = 1000.0 / (Options::FPS > 0 ? Options::FPS : 60) * RenderScaleBudget;
	// A shader compile can take seconds. Repeated frames over budget on a big
	// map are real load. Resetting the wait on each one pinned Auto at 100%.
	if (milliseconds > budget * 4.0)
	{
		if (_renderScaleSlow < 3)
		{
			++_renderScaleSlow;
			return;
		}
	}
	else _renderScaleSlow = 0;
	_renderScaleTime = _renderScaleTime > 0.0 ? _renderScaleTime * 0.85 + milliseconds * 0.15 : milliseconds;
	if (_renderScaleHold > 0) --_renderScaleHold;
	if (_renderScaleWait > 0)
	{
		--_renderScaleWait;
		return;
	}
	auto rays = [](int step) { return (double)RenderScaleSteps[step] * RenderScaleSteps[step]; };
	// 3DIso: much of the card's part doesn't get shorter with fewer rays (its pictures read back at the display's size), and
	// a step coarser that saves under a tenth of the time is taken back and not tried again for a while: the picture stays as
	// fine as fewer rays are worth (else it went to the coarsest and stayed, no faster).
	const bool iso = _iso || _isoTurned;
	const double timeThen = _renderScaleTime; // (for the log)
	if (iso && _renderScaleFloorHold > 0 && --_renderScaleFloorHold == 0) _renderScaleFloor = 99;
	if (iso && _renderScaleBefore > 0.0)
	{
		const bool paid = _renderScaleTime < _renderScaleBefore * 0.9;
		_renderScaleBefore = 0.0;
		if (!paid)
		{
			--_renderScaleStep;
			_renderScaleFloor = _renderScaleStep;
			_renderScaleFloorHold = 1800;
			_renderScaleWait = 20;
			_renderScaleTime = 0.0;
			static const bool timed = getenv("OPENXCOM3D_GPU_TIMING") != nullptr;
			if (timed) { Log(LOG_INFO) << "OpenXcom3D GPU: render scale " << RenderScaleSteps[_renderScaleStep] << "% (3DIso: the step coarser saved too little)"; }
			return;
		}
	}
	if (_renderScaleTime > budget && _renderScaleStep < RenderScaleStepCount - 1 && (!iso || _renderScaleStep < _renderScaleFloor))
	{
		if (iso) _renderScaleBefore = _renderScaleTime;
		++_renderScaleStep;
		_renderScaleHold = 240;
	}
	else if (_renderScaleStep > 0 && _renderScaleHold == 0 && _renderScaleTime * rays(_renderScaleStep - 1) / rays(_renderScaleStep) < budget * RenderScaleSpare)
	{
		--_renderScaleStep;
	}
	else
	{
		return;
	}
	_renderScaleWait = 20;
	_renderScaleTime = 0.0;
	// (OPENXCOM3D_GPU_TIMING: each change in the log.)
	static const bool timed = getenv("OPENXCOM3D_GPU_TIMING") != nullptr;
	if (timed)
	{
		Log(LOG_INFO) << "OpenXcom3D GPU: render scale " << RenderScaleSteps[_renderScaleStep] << "% (a frame may take " << budget << " ms, took " << timeThen << ")";
	}
}

/**
 * Where a 3DIso frame's pictures are read back into (see startCardFrame): the view's picture, depth buffer, glow mask, the
 * card's findings for the map's keys and the picture in full colour; and the view's size. A frame started on the card is read
 * back only into the buffers it was started with: one the view has made anew meanwhile (a new size) never gets it.
 */
std::array<uintptr_t, 7> FirstPersonView::cardBuffers() const
{
	const size_t pixels = (size_t)getWidth() * getHeight();
	return { (uintptr_t)const_cast<FirstPersonView*>(this)->getRaw(0, 0), (uintptr_t)_depthBuffer.data(), (uintptr_t)_glowMask.data(),
		_isoCardResults.size() == pixels ? (uintptr_t)_isoCardResults.data() : 0, _isoFull.size() == pixels ? (uintptr_t)_isoFull.data() : 0,
		(uintptr_t)getWidth(), (uintptr_t)getHeight() };
}

/**
 * Casts this frame's rays on the graphics card (setting "Renderer": GPU), into the view's own
 * picture, depth buffer and glow mask.
 * @return False where the card can't be had or failed: the caller casts them on the CPU.
 */
bool FirstPersonView::gpuCastAllRays()
{
	gpuForgetOldCard();
	FirstPersonGpu *gpu = sharedGpu(true);
	if (!gpu)
	{
		_cardStarted = false;
		return false;
	}
	SharedGpu &shared = theSharedGpu();
	if (!shared.compilerSettled)
	{
		// (the verdict on its compiler the card opened with, see FirstPersonGpu::Compiler: kept, once)
		shared.compilerSettled = true;
		if (gpu->compiler().kept) keepCompilerVerdict(gpu->compiler().verdict);
	}
	static const bool timed = getenv("OPENXCOM3D_GPU_TIMING") != nullptr;
	if (_cardStarted && cardBuffers() != _cardBuffers)
	{
		// (started into buffers the view has made anew since, a frame or more ago: forgotten, this frame cast in one go below)
		gpu->dropPendingRead();
		_cardStarted = false;
	}
	if (_cardStarted)
	{
		// A 3DIso frame started ahead (see startCardFrame): its pictures back now, the card done with them meanwhile, or
		// waited for. (Render scale on Auto: the card's part as the CPU felt it, the sending and this wait.)
		_cardStarted = false;
		FirstPersonGpu::Timing timing;
		const auto readBegan = std::chrono::steady_clock::now();
		// (the map's order is found as the findings come back, where the card hands them over band by band, see
		// FirstPersonGpu::Output::isoKeys; else from the copy below)
		_isoKeysReady = isoKeysSetup(_cardIsoFull);
		_isoKeysRowsDone = 0;
		const bool finished = gpu->finishRays(timed ? &timing : nullptr);
		const bool keysDone = _isoKeysReady && _isoKeysRowsDone == getHeight();
		_isoKeysReady = false;
		if (!finished)
		{
			return false;
		}
		_lastGpuScale = _pendingGpuScale;
		_gpuCastRays = true; // (draw() set it back as it began: this frame's rays are the card's, see noteDrawTime)
		noteDrawTime(_cardSendMs + std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - readBegan).count());
		if (timed && getWidth() >= 320)
		{
			static double upload = 0.0, draw = 0.0, read = 0.0, sent = 0.0;
			static int frames = 0;
			upload += _cardUpload; draw += _cardDraw; read += timing.read; sent += _cardSendMs;
			if (++frames == 60)
			{
				Log(LOG_INFO) << "OpenXcom3D GPU: the " << getWidth() << "x" << getHeight() << " view, started ahead: sending " << upload / frames << " ms, drawing " << draw / frames
					<< " ms, reading back " << read / frames << " ms (of it while the CPU waited: " << sent / frames << " ms to send, the rest on the reading back)";
				upload = draw = read = sent = 0.0;
				frames = 0;
			}
		}
		if (!keysDone) isoKeysFromCard(_cardIsoFull);
		return true;
	}
	FirstPersonGpu::Frame frame;
	FirstPersonViewGpuAccess::fillFrame(*this, frame, 1);
	// The card's self-check (see CardCheck): its plain picture against the CPU's once a run, and the finer parts it draws
	// wrong left out of every frame. (3DIso is another program, which the broken driver drew right: its frames as ever.)
	CardCheck &check = cardCheck();
	const bool firstPerson = !_iso && !_isoTurned;
	if (firstPerson)
	{
		if (check.refused)
		{
			return false;
		}
		leaveOut(frame, check.broken);
	}
	const bool checked = firstPerson && !check.off && !_flight && !_eyePass && !_cardStart && getWidth() * getHeight() > SmallViewPixels;
	// (a card whose ACO is on trial and found wrong opened again with LLVM, see reopenWithLlvm: this frame's rays the CPU's)
	const auto acoFoundWrong = [&]() {
		if (cardCheck().acoWrong.empty()) return false;
		reopenWithLlvm(gpu);
		gpuForgetOldCard();
		_gpuCastRays = false;
		return true;
	};
	if (checked && !check.plainChecked && !FirstPersonViewGpuAccess::checkPlain(*this, gpu, frame))
	{
		acoFoundWrong();
		return false;
	}
	FirstPersonGpu::Output output;
	output.color = getRaw(0, 0);
	output.colorPitch = getPitch();
	output.depth = _depthBuffer.data();
	output.glow = _glowMask.data();
	output.results = nullptr;
	output.perRay = false;
	// The units and effects on the card too: the rays' pictures stay there, and come back finished (see gpuDrawEffects).
	output.keep = gpuEffectsWanted();
	// (3DIso, research: the picture back on the CPU, which draws the units and the map's overlays over it in the map's
	// order: each ray's tile and part come back too, see isoKeysFromCard)
	const bool isoFrame = _iso;
	if (isoFrame)
	{
		_isoCardResults.resize((size_t)getWidth() * getHeight());
		output.isoResults = _isoCardResults.data(); // (packed: a number a pixel, see isoKeysFromCard)
		output.keep = 0;
	}
	_gpuRaysPixelSize = frame.pixelSize;
	// Report the grid this frame used, including full-scale fallback and Auto adjustments.
	// The HUD can still be reading the last completed frame while 3DIso draws ahead.
	output.renderedScale = _cardStart && isoFrame ? &_pendingGpuScale : &_lastGpuScale;
	// The picture in full colour too, if the mode shows this view that way (setting "True colour"; a ray a pixel).
	const bool isoFull = isoFrame && (_isoExtras & IsoExtraTrueColour) && _isoFull.size() == (size_t)getWidth() * getHeight();
	const bool fullColor = (_wantsTrueColor && frame.pixelSize == 1 && !isoFrame) || isoFull;
	if (fullColor && !isoFull) _trueColor.resize((size_t)getWidth() * getHeight());
	output.trueColor = isoFull ? _isoFull.data() : fullColor ? _trueColor.data() : nullptr;
	// (OPENXCOM3D_GPU_TIMING: where the card's time goes, in the log every 60 frames: sending, drawing, reading back.
	// The card is waited for after each step, so the frame is slower than it is without.)
	FirstPersonGpu::Timing timing;
	// (3DIso started ahead, see startCardFrame: the rays sent, their pictures read back by the draw after)
	output.deferRead = _cardStart && isoFrame;
	// (its pictures, when they are taken from the card, copied on all the view's threads: see FirstPersonGpu::readPacked)
	if (output.deferRead)
	{
		if (!_cardBands) _cardBands = [this](int rows, const std::function<void(int, int)> &work) { forEachBand(rows, work); };
		output.bands = &_cardBands;
		// (and its findings turned into the map's order band by band as they come, not copied first: see isoKeysRows)
		if (!_cardIsoKeys) _cardIsoKeys = [this](int first, int end, const Uint32 *results) {
			if (!_isoKeysReady) return false;
			isoKeysRows(first, end, results);
			_isoKeysRowsDone += end - first;
			return true;
		};
		output.isoKeys = &_cardIsoKeys;
	}
	// Each kind of frame the settings can ask for is drawn once before the first frame that is shown: with a coloured
	// light, with light in the air, with both. A driver finishes a program the first time something is drawn with
	// it (Apple's takes a second or more over each), and the game would stand still at the first shot, the first
	// lamp in smoke. So it waits here instead, where a battle begins. The real frame is drawn over these. (The kinds of frame
	// are one program, see FirstPersonGpu::kindsInOneProgram: the driver finishes it at the first of them.)
	{
		std::set<int> &warmed = shared.warmed; // (the card is one for every view)
		const bool shaftsOn = Options::fpsLightShafts && _wantsTrueColor;
		// (3DIso's frames are another program and other pictures than the 3D view's: each kind drawn ahead for each, and in full
		// colour or not, as Apple's driver finishes a program for the pictures it draws into)
		const int settings = (frame.reflections ? 4 : 0) | frame.samples << 3 | (frame.pixelSize == 1 ? 64 : 0) | (output.keep ? 128 : 0)
			| (isoFrame ? 256 : 0) | (output.trueColor ? 512 : 0);
		const auto start = std::chrono::steady_clock::now();
		int drawn = 0;
		for (int kind = 0; kind < 4; ++kind)
		{
			const bool light = (kind & 1) != 0, shafts = (kind & 2) != 0;
			if ((light && !frame.colorLightsOn) || (shafts && !shaftsOn) || !warmed.insert(settings | kind).second)
			{
				continue;
			}
			FirstPersonGpu::Frame like = frame;
			if (light && !like.colorLightCount)
			{
				std::fill(like.colorLights[0], like.colorLights[0] + 8, 0.0f); // (a light of no strength)
				like.colorLightCount = 1;
			}
			else if (!light) like.colorLightCount = 0;
			like.lightShafts = shafts;
			if (!gpu->castRays(like, output, nullptr))
			{
				return false;
			}
			if (checked)
			{
				// (the check's picture of this kind has a light that shines, in front of the eye, where the frame has none)
				FirstPersonGpu::Frame probe = like;
				if (light && !frame.colorLightCount)
				{
					const float lit[8] = { frame.eye[0] + frame.forward[0] * 40.0f, frame.eye[1] + frame.forward[1] * 40.0f, frame.eye[2], 128.0f, 1.0f, 0.55f, 0.25f, 1.0f };
					std::copy(lit, lit + 8, probe.colorLights[0]);
				}
				FirstPersonViewGpuAccess::checkParts(gpu, probe, fullColor, false);
				if (acoFoundWrong()) return false;
			}
			++drawn;
			if (_primeProgress) _primeProgress(); // (the "PREPARING 3D" screen drawn again: see FirstPersonMode::primeView)
		}
		const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (drawn && milliseconds >= 50.0)
		{
			Log(LOG_INFO) << "OpenXcom3D GPU: " << drawn << " kinds of frame drawn ahead in " << (int)milliseconds << " ms";
		}
		// (a card whose ACO is on trial, everything right on the kinds drawn ahead: ACO stays, and the options keep it; the checks
		// while playing go on, and what they find wrong still opens it again with LLVM)
		if (drawn && checked && check.plainChecked && !check.refused && !check.broken && gpu->compiler().onTrial && !shared.acoJudged)
		{
			shared.acoJudged = true;
			Log(LOG_INFO) << "OpenXcom3D GPU: self-check: Mesa's ACO compiler draws the 3D view right on this card (" << gpu->name() << "): ACO kept";
			keepCompilerVerdict("ACO|" + gpu->compiler().key);
		}
	}
	// (while playing, every CheckEvery, on a picture of a quarter of the view's rays: the parts that come and go with the
	// scene, a light, the water in sight)
	if (checked)
	{
		const auto now = std::chrono::steady_clock::now();
		if (now >= check.nextLook)
		{
			if (check.nextLook != std::chrono::steady_clock::time_point{})
			{
				FirstPersonGpu::Frame smaller = frame;
				smaller.width = std::max(1, frame.width / 2);
				smaller.height = std::max(1, frame.height / 2);
				FirstPersonViewGpuAccess::checkParts(gpu, smaller, fullColor, true);
				if (acoFoundWrong()) return false;
			}
			check.nextLook = now + std::chrono::milliseconds((int)(CheckEvery * 1000.0));
		}
		leaveOut(frame, check.broken); // (what a check found wrong, out of this frame too)
	}
	// (3DIso: its "Render scale" on Auto goes by the card's part alone, the rays and their reading back: the rest of its frame
	// is the CPU's and no fewer rays make it shorter; see FirstPersonView.cpp's ScaleTimer for the 3D view's)
	const auto castBegan = std::chrono::steady_clock::now();
	// (3DIso started ahead: sent on its way, the renderer's thread drawing it while the game goes on to the screen's flip and
	// the next frame's thinking; finished, waited for if need be, in its draw: see finishRays. Timed: as before, to compare.)
	static const char *const aheadAsked = getenv("OPENXCOM3D_GPU_SEND_AHEAD");
	const bool sentAhead = output.deferRead && !timed && !(aheadAsked && std::strcmp(aheadAsked, "0") == 0);
	if (!(sentAhead ? gpu->castRaysAhead(frame, output) : gpu->castRays(frame, output, timed ? &timing : nullptr)))
	{
		return false;
	}
	_gpuCastRays = true; // Only count accepted frames for the FPS log and automatic render scale.
	if (output.deferRead)
	{
		_cardStarted = true;
		_cardBuffers = cardBuffers();
		_cardIsoFull = isoFull;
		_cardSendMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - castBegan).count();
		_cardUpload = timing.upload;
		_cardDraw = timing.draw;
		return true;
	}
	if (isoFrame || _isoTurned) noteDrawTime(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - castBegan).count());
	if (timed && getWidth() >= 320)
	{
		static double upload = 0.0, draw = 0.0, read = 0.0;
		static int frames = 0;
		upload += timing.upload; draw += timing.draw; read += timing.read;
		if (++frames == 60)
		{
			Log(LOG_INFO) << "OpenXcom3D GPU: the " << getWidth() << "x" << getHeight() << " view: sending " << upload / frames << " ms, drawing " << draw / frames
				<< " ms, reading back " << read / frames << " ms";
			upload = draw = read = 0.0;
			frames = 0;
		}
	}
	if (isoFrame) isoKeysFromCard(isoFull);
	// The rays' palette colours are kept beside it: a pixel that still has its ray's colour when the frame is done
	// (nothing was drawn over it, no wash went over it) is shown in its full colour (see trueColor).
	// The additive smoke pass estimates light by subtracting the base palette
	// from the full-colour ray. Under goggles this would add the night tint a
	// second time whenever a light comes on. Keep the ray's own lighting.
	_hasLightShafts = frame.lightShafts && !frame.goggles;
	if (output.keep)
	{
		gpuBeginEffects();
		_gpuChecking = output.keep == 2;
		_gpuRecordOnly = !_gpuChecking;
	}
	if (output.keep != 1 && fullColor && !isoFrame) // (3DIso's full colour is its own, see isoKeysFromCard)
	{
		_rayColors.resize(_trueColor.size());
		for (int row = 0; row < getHeight(); ++row)
		{
			std::memcpy(&_rayColors[(size_t)row * getWidth()], getRaw(0, row), getWidth());
		}
		_hasTrueColor = true;
	}
	// (a line in the log the first time each view is drawn this way, as the CPU's threads have theirs)
	if (!_gpuLogged)
	{
		_gpuLogged = true;
		Log(LOG_INFO) << "OpenXcom3D GPU: the " << getWidth() << "x" << getHeight() << " 3D view's rays are cast on " << gpu->name();
	}
	return true;
}

/**
 * The shadow run: casts this frame's rays on the graphics card too, times them against the
 * CPU's, and on every thirtieth frame checks each ray against the CPU's castRay (how it ended,
 * the tile, part and voxel hit, the face, glass and glow, the distance) and each colour against
 * the CPU's picture.
 * @param cpuMilliseconds What the CPU's rays (walk and shading) took this frame.
 */
void FirstPersonView::gpuShadowRays(double cpuMilliseconds)
{
	static ShadowStats stats;
	static std::vector<Uint8> colors, glows;
	static std::vector<float> depths;
	static std::vector<FirstPersonGpu::RayResult> results;
	static const char *forcedScale = getenv("OPENXCOM3D_GPU_SCALE");
	const int scale = forcedScale ? std::max(1, atoi(forcedScale)) : 1;
	const int width = getWidth() * scale, height = getHeight() * scale;
	FirstPersonGpu *gpu = getWidth() >= 320 ? sharedGpu(true) : nullptr; // the main view only, not the small camera pictures
	if (!gpu)
	{
		return;
	}
	FirstPersonGpu::Frame frame;
	FirstPersonViewGpuAccess::fillFrame(*this, frame, scale);
	// (a ray each here, whatever the pixel size: the check goes ray by ray)
	const int pixelSize = frame.pixelSize;
	const int blockColumns = (width + pixelSize - 1) / pixelSize, blockRows = (height + pixelSize - 1) / pixelSize;
	colors.resize((size_t)blockColumns * blockRows);
	glows.resize(colors.size());
	depths.resize(colors.size());
	results.resize(colors.size());

	FirstPersonGpu::Timing timing;
	const bool check = stats.frames % 30 == 0;
	FirstPersonGpu::Output output = { colors.data(), blockColumns, depths.data(), glows.data(), check ? results.data() : nullptr, nullptr, true };
	if (!gpu->castRays(frame, output, &timing))
	{
		return;
	}
	stats.cpu += cpuMilliseconds;
	stats.upload += timing.upload;
	stats.draw += timing.draw;
	stats.read += timing.read;

	// Every ray against the CPU's.
	if (check)
	{
		RayContext rayContext;
		rayContext.tiles = frame.tiles;
		rayContext.tileFlags = frame.tileFlags;
		rayContext.swings = frame.swings;
		std::copy(frame.size, frame.size + 3, rayContext.size);
		rayContext.maxDistance = frame.maxDistance;
		rayContext.solidGhostThreshold = 0.0f;
		for (int blockRow = 0; blockRow < blockRows; ++blockRow)
		{
			const bool eyePlane = frame.eyeFocal > 0.0f; // (an eye's picture in VR: its off-centre plane, as renderRows has it)
			const float planeV = eyePlane ? (frame.eyeAxis[1] - (blockRow * frame.pixelSize + frame.pixelSize * 0.5f)) / frame.eyeFocal
				: (1.0f - (blockRow * frame.pixelSize + frame.pixelSize * 0.5f) * 2.0f / height) * frame.halfPlaneHeight;
			for (int blockColumn = 0; blockColumn < blockColumns; ++blockColumn)
			{
				const float planeU = eyePlane ? ((blockColumn * frame.pixelSize + frame.pixelSize * 0.5f) - frame.eyeAxis[0]) / frame.eyeFocal
					: ((blockColumn * frame.pixelSize + frame.pixelSize * 0.5f) * 2.0f / width - 1.0f) * frame.halfPlaneWidth;
				float rayDirection[3];
				for (int axis = 0; axis < 3; ++axis)
				{
					rayDirection[axis] = frame.forward[axis] + planeU * frame.right[axis] + planeV * frame.up[axis];
				}
				rayDirection[2] /= ZScaleF;
				const float directionLength = std::sqrt(rayDirection[0] * rayDirection[0] + rayDirection[1] * rayDirection[1] + rayDirection[2] * rayDirection[2]);
				for (int axis = 0; axis < 3; ++axis)
				{
					rayDirection[axis] /= directionLength;
				}
				Hit hit;
				hit.color = 0;
				hit.t = 0.0f;
				hit.axis = -1;
				hit.tile = 0;
				hit.part = 0;
				hit.voxel[0] = hit.voxel[1] = hit.voxel[2] = 0;
				float endDistance = 0.0f;
				int endAxis = -1;
				rayContext.ghostThreshold = dither(blockColumn, blockRow) / frame.ghostScale;
				if (frame.seeThroughCrops) rayContext.solidGhostThreshold = dither(blockColumn, blockRow) / SeeThroughCropOpacity;
				const RayEnd rayEnd = castRay(rayContext, frame.eye, rayDirection, hit, endDistance, endAxis);

				// The card's ray, unpacked (see FirstPersonGpu::RayResult).
				const size_t index = (size_t)blockRow * blockColumns + blockColumn;
				const FirstPersonGpu::RayResult &result = results[index];
				const int gpuEnd = (result.bits >> 12) & 7, gpuPart = result.bits & 7, gpuAxis = (int)((result.bits >> 4) & 15) - 1;
				const bool gpuGhost = (result.bits >> 8) & 1, gpuGlass = (result.bits >> 9) & 1, gpuEmissive = (result.bits >> 10) & 1;
				const float cpuDistance = rayEnd == RAY_HIT ? hit.t : endDistance;
				bool same = gpuEnd == (int)rayEnd && gpuGlass == hit.glass
					&& (std::fabs(result.distance - cpuDistance) <= 0.01f + cpuDistance * 1e-4f || (std::isinf(result.distance) && std::isinf(cpuDistance)));
				if (same && rayEnd == RAY_HIT)
				{
					same = result.tile == (Uint32)hit.tile && gpuPart == (hit.part < 0 ? 7 : hit.part) && gpuAxis == hit.axis && gpuGhost == hit.ghost
						&& gpuEmissive == hit.emissive && ((result.bits >> 16) & 255) == hit.color
						&& (hit.part < 0 || result.voxel == (Uint32)(hit.voxel[0] | hit.voxel[1] << 8 | hit.voxel[2] << 16));
				}
				else if (same)
				{
					same = gpuAxis == endAxis;
				}
				++stats.checkedRays;
				if (!same)
				{
					++stats.differentRays;
					if (stats.detailed < 12)
					{
						++stats.detailed;
						Log(LOG_INFO) << "OpenXcom3D GPU: ray " << blockColumn << "," << blockRow << " differs: CPU end " << rayEnd << " tile " << hit.tile << " part " << hit.part
							<< " axis " << (rayEnd == RAY_HIT ? hit.axis : endAxis) << " voxel " << (int)hit.voxel[0] << "," << (int)hit.voxel[1] << "," << (int)hit.voxel[2]
							<< " colour " << (int)hit.color << " glass " << hit.glass << " glow " << hit.emissive << " at " << cpuDistance
							<< "; GPU end " << gpuEnd << " tile " << result.tile << " part " << gpuPart << " axis " << gpuAxis << " voxel " << (result.voxel & 255) << ","
							<< ((result.voxel >> 8) & 255) << "," << (result.voxel >> 16) << " colour " << ((result.bits >> 16) & 255) << " glass " << gpuGlass << " glow " << gpuEmissive
							<< " at " << result.distance;
					}
				}
			}
		}
	}

	// The finished colours against the CPU's picture (the same size only: the view's own rays).
	if (check && scale == 1)
	{
		long different = 0;
		for (int blockRow = 0; blockRow < blockRows; ++blockRow)
		{
			const Uint8 *cpuRow = getRaw(0, blockRow * frame.pixelSize);
			for (int blockColumn = 0; blockColumn < blockColumns; ++blockColumn)
			{
				different += cpuRow[blockColumn * frame.pixelSize] != colors[(size_t)blockRow * blockColumns + blockColumn];
			}
		}
		stats.checkedPixels += (long)blockColumns * blockRows;
		stats.differentPixels += different;
		// (OPENXCOM3D_GPU_DUMP: a folder for both pictures of the last check, as raw palette bytes, and the palette.)
		static const char *dumpFolder = getenv("OPENXCOM3D_GPU_DUMP");
		if (dumpFolder)
		{
			std::vector<Uint8> cpuPicture((size_t)blockColumns * blockRows);
			for (int blockRow = 0; blockRow < blockRows; ++blockRow)
			{
				for (int blockColumn = 0; blockColumn < blockColumns; ++blockColumn)
				{
					cpuPicture[(size_t)blockRow * blockColumns + blockColumn] = *getRaw(blockColumn * frame.pixelSize, blockRow * frame.pixelSize);
				}
			}
			Uint8 palette[768];
			for (int index = 0; index < 256; ++index)
			{
				palette[index * 3] = getPalette()[index].r;
				palette[index * 3 + 1] = getPalette()[index].g;
				palette[index * 3 + 2] = getPalette()[index].b;
			}
			const std::string folder = dumpFolder;
			auto write = [&](const char *name, const void *data, size_t size) {
				if (FILE *file = fopen((folder + "/" + name).c_str(), "wb")) { fwrite(data, 1, size, file); fclose(file); }
			};
			const int size[2] = { blockColumns, blockRows };
			write("size.bin", size, sizeof(size));
			write("palette.bin", palette, sizeof(palette));
			write("cpu.bin", cpuPicture.data(), cpuPicture.size());
			write("gpu.bin", colors.data(), colors.size());
		}
	}

	// A line in the log every sixty frames.
	if (++stats.frames % 60 == 0)
	{
		std::ostringstream line;
		line.setf(std::ios::fixed);
		line.precision(2);
		line << "OpenXcom3D GPU: " << blockColumns << "x" << blockRows << " rays, reach " << (int)(frame.maxDistance / 16) << " tiles: CPU rays " << stats.cpu / 60
			<< " ms; GPU upload " << stats.upload / 60 << " + rays " << stats.draw / 60 << " + read back " << stats.read / 60 << " ms; "
			<< stats.differentRays << " of " << stats.checkedRays << " rays checked differ, " << stats.differentPixels << " of " << stats.checkedPixels << " colours";
		Log(LOG_INFO) << line.str();
		const int detailed = stats.detailed;
		stats = ShadowStats();
		stats.detailed = detailed;
	}
}


/**
 * The coloured lights (setting "Coloured lights"; 3DIso's extra "coloured light"): the shots in flight (but plain bullets
 * and arrows), a thrown thing that burns, the explosions, the muzzle flash, and the fires nearest a point; `most` at most,
 * in that order. Each: its place (voxels), its reach, its colour (0..1 each) and strength.
 */
void FirstPersonView::gatherColouredLights(float lights[][8], int &count, int most, const double from[3]) const
{
	count = 0;
	const SDL_Color *palette = getPalette();
	auto add = [&](float x, float y, float z, float reach, float red, float green, float blue, float strength)
	{
		if (count >= most || strength <= 0.0f) return;
		const float light[8] = { x, y, z, reach, red / 255.0f, green / 255.0f, blue / 255.0f, strength };
		std::copy(light, light + 8, lights[count++]);
	};
	// A shot's colour: its trail's, made as bright as it goes (a dark red bolt still lights red). A rocket or
	// another explosive round lights by the flame it flies on, not by its smoke's grey (a player: a rocket
	// "should also make a light trail", as fire and plasma do; it was left out with the plain bullets).
	auto addShot = [&](const float *head, FirstPersonView::Trail trail, Uint8 color, float calibre)
	{
		if (trail == FirstPersonView::TRAIL_NONE || trail == FirstPersonView::TRAIL_FLYING) return;
		float red = 255, green = 150, blue = 60; // (a rocket's flame, fire)
		if (trail != FirstPersonView::TRAIL_FIRE && trail != FirstPersonView::TRAIL_SMOKE && color)
		{
			const float top = std::max({ 1, (int)palette[color].r, (int)palette[color].g, (int)palette[color].b });
			red = palette[color].r * 255.0f / top; green = palette[color].g * 255.0f / top; blue = palette[color].b * 255.0f / top;
		}
		add(head[0], head[1], head[2], 72.0f + 12.0f * std::min(3.0f, calibre), red, green, blue, 0.9f);
	};
	// (OPENXCOM3D_GPU_TESTLIGHT: an orange light three tiles ahead of the eye, to look at the lights without a fire at hand.)
	static const bool testLight = getenv("OPENXCOM3D_GPU_TESTLIGHT") != nullptr;
	if (testLight) add((float)(_eye[0] + _forward[0] * 48.0), (float)(_eye[1] + _forward[1] * 48.0), (float)_eye[2], 120.0f, 255, 130, 45, 1.0f);
	// A thrown thing that burns (a grenade whose damage is fire: a mod's Molotov cocktail, an incendiary grenade)
	// lights as a round of fire does on its way (the owner, after the rockets: "Molotov yes", and all that
	// burns in flight; a burning arrow is a round of fire already).
	auto burning = [](const BattleItem *item) { return FirstPersonView::burnsInFlight(item); };
	if (burning(_freeGrenade))
	{
		const float seconds = std::min(0.05f, (SDL_GetTicks() - _freeGrenadeTick) / 1000.0f);
		add(_freeGrenadePos[0] + _freeGrenadeVelocity[0] * seconds, _freeGrenadePos[1] + _freeGrenadeVelocity[1] * seconds,
			_freeGrenadePos[2] + _freeGrenadeVelocity[2] * seconds, 84.0f, 255, 150, 60, 0.9f);
	}
	if (Projectile *projectile = flyingProjectile())
	{
		if (burning(projectile->getItem()))
		{
			const Position at = projectile->getPosition(0);
			add((float)at.x, (float)at.y, (float)at.z, 84.0f, 255, 150, 60, 0.9f);
		}
		else if (!projectile->getItem())
		{
			float head[3];
			shotHead(projectile, head);
			addShot(head, _shotTrail, _shotTrailColor, _shotCalibre);
		}
	}
	if (_map->getPartnerProjectile()) addShot(_partnerHead, _partnerTrail, _partnerColor, _partnerCalibre);
	for (const Explosion *explosion : *_map->getExplosions())
	{
		const int step = explosion->getCurrentFrame();
		if (step < 0) continue;
		const Position at = shownAt(explosion); // (a burst unit's own blast where it burst, see shiftExplosion)
		const float fading = std::max(0.15f, 1.0f - step / 8.0f);
		if (explosion->isBig()) add((float)at.x, (float)at.y, (float)at.z + 6.0f, 176.0f, 255, 170, 70, 1.6f * fading);
		else add((float)at.x, (float)at.y, (float)at.z, 44.0f, 255, 215, 150, 0.6f * fading);
	}
	if (_muzzleFlashLight > 0.0f) add(_muzzleFlashPos[0], _muzzleFlashPos[1], _muzzleFlashPos[2], 96.0f, 255, 220, 150, 0.5f * _muzzleFlashLight);
	// The fires nearest the eye, each flickering by its own clock.
	struct Fire { float distance; int tile; };
	Fire nearest[8];
	int fires = 0;
	const int tileCount = _save->getMapSizeXYZ();
	for (int tileIndex : _fireAndSmokeTiles) // (the tiles seen that burn or smoke, see snapshotTiles)
	{
		if (tileIndex >= tileCount) continue;
		Tile *tile = _save->getTile(tileIndex);
		if (!tile->getFire() || !_tileViews[tileIndex].discovered) continue;
		const Position place = tile->getPosition();
		const float dx = place.x * 16.0f + 8.0f - (float)from[0], dy = place.y * 16.0f + 8.0f - (float)from[1], dz = place.z * 24.0f + 8.0f - (float)from[2];
		const Fire fire = { dx * dx + dy * dy + dz * dz, tileIndex };
		int slot;
		if (fires < 8) slot = fires++;
		else if (fire.distance < nearest[7].distance) slot = 7;
		else continue;
		while (slot > 0 && nearest[slot - 1].distance > fire.distance) { nearest[slot] = nearest[slot - 1]; --slot; }
		nearest[slot] = fire;
	}
	const float seconds = SDL_GetTicks() / 1000.0f;
	for (int fire = 0; fire < fires; ++fire)
	{
		Tile *tile = _save->getTile(nearest[fire].tile);
		const Position place = tile->getPosition();
		const float flicker = 0.5f + 0.12f * std::sin(seconds * 9.0f + tile->getAnimationOffset() * 1.7f) + 0.06f * std::sin(seconds * 23.0f + nearest[fire].tile);
		add(place.x * 16.0f + 8.0f, place.y * 16.0f + 8.0f, place.z * 24.0f - tile->getTerrainLevel() + 8.0f, 60.0f, 255, 135, 45, flicker);
	}
}

}
