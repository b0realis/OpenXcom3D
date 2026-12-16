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
 *  - Only the original assets: the game's own maps, voxel shapes, sprites, palette and sounds (and, on the owner's word,
 *    a few corpse pictures from XPiratez and The X-Com Files for the original games' civilians: GitHub issue #311).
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
 * FirstPersonApi.h: the OpenXcom3D first-person add-on as the rest of the engine sees it. This
 * is the only add-on header the core includes; each function below is called from one small
 * hook in a core file (named with it).
 *
 * Built with -DOXCE_FIRSTPERSON=OFF (which defines OXCE_NO_FIRSTPERSON), every call below is an
 * inline function that does nothing, and the add-on's sources are left out of the build: that's
 * stock OXCE. Built with it, the add-on still only switches on when an active mod declares
 * `firstPerson: enabled: true` (the OpenXcom3D mod does).
 */
#include "../Engine/Unicode.h" // (the settings search: see searchFolded)
#include <map>
#include <string>
#include <vector>
#include "../Menu/OptionsBaseState.h" // OptionsOrigin
#include "../Battlescape/Position.h"

namespace OpenXcom
{

class Action;
struct BattleAction;
struct BattleActionAttack;
class BattleItem;
class BattlescapeState;
class BattleUnit;
class Camera;
class Explosion;
class FirstPersonMode;
class Game;
class Mod;
class OptionInfo;
struct RuleDamageType;
class RuleItem;
class SavedBattleGame;
class State;
class Text;
class Surface;
class Tile;

namespace FirstPerson
{

/// Akimbo (dual wield): the share of its accuracy each gun keeps when both fire at once, a 20%
/// penalty (a player's report on 1.03: it was half, then 30%; a player, GitHub issue #87: it
/// stacks with the game's two-handed penalty, the owner cut it to 20%). The game's shot and its
/// pellets and the other gun's round use it (ProjectileFlyBState), and the 3D view's spread and
/// hit chance.
const double DualWieldAccuracy = 0.8;
/// Akimbo: two guns fired at once cost the dearer gun's shot and this share more (a player's report:
/// two identical guns cost twice one shot, at 30% less accuracy each; the owner's choice). The chosen
/// gun pays its own shot as the game charges it, the other gun the rest (dualWieldCharge). Guns that
/// fire in turn (an arcing one) are two shots at full accuracy, and pay in full.
const double DualWieldExtraCost = 0.1;
/// What the other gun pays when both fire, for one kind of cost (time units, energy): the pair's
/// cost (the dearer gun's and DualWieldExtraCost more, rounded) less what the chosen gun pays.
inline int dualWieldCharge(int chosen, int other)
{
	const int pair = (int)((chosen > other ? chosen : other) * (1.0 + DualWieldExtraCost) + 0.5);
	return pair > chosen ? pair - chosen : 0;
}

/// Setting "Auto-equip guns first": the auto-equip's last pass (the rest of the kit), see autoEquipTakes.
const int AutoEquipLeftoversPass = 5;

/// The settings search (the 3D VIEW tab's and the game's Advanced tab's): a text's letters and digits alone, in lower case
/// (see searchFinds).
inline std::string searchFolded(const std::string &text)
{
	// (lower case in every language first, as OXCE's own searches fold both sides: "звук" finds "Звук", "über" "Über")
	std::string lowered = text;
	Unicode::lowerCase(lowered);
	std::string folded;
	folded.reserve(lowered.size());
	for (unsigned char character : lowered)
	{
		if (character >= 'A' && character <= 'Z') folded += (char)(character - 'A' + 'a');
		else if ((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character >= 0x80) folded += (char)character;
	}
	return folded;
}
/// The settings search: does a row's text (its name, its description, its heading...) have every word typed? Fuzzy (the
/// owner: "ignore lower upper case and find strings inside other strings"): a word in either case, anywhere inside the
/// text, inside another word too ("light" finds "Flashlight"); and spaces and marks don't count on either side, so
/// "seethrough" finds "See-through", "fps counter" "FPS counter" and "3d iso" "3DIso". Nothing typed finds everything.
inline bool searchFinds(const std::string &text, const std::string &typed)
{
	const std::string folded = searchFolded(text);
	std::string word;
	for (size_t at = 0; at <= typed.size(); ++at)
	{
		if (at < typed.size() && typed[at] != ' ')
		{
			word += typed[at];
			continue;
		}
		const std::string wanted = searchFolded(word);
		word.clear();
		if (!wanted.empty() && folded.find(wanted) == std::string::npos) return false;
	}
	return true;
}

#ifndef OXCE_NO_FIRSTPERSON

// ---- Native controller support throughout the game ----
void controllerFrame(Game *game, State *state);
void controllerPhysicalEvent(const SDL_Event &event);
void closeControllers();

// ---- A 3D view at the display's own size (FirstPersonPresent.cpp; hooks in Screen::flip and Zoom::flipWithZoom) ----

/// Setting "3D resolution": the 3D view the size of its HUD's canvas (magnified with it), of the battlescape, or of the display;
/// or 2, 3 or 4 times the battlescape's size (the values after, since 1.18: see viewResolutionTimes).
enum ViewResolution { ViewResolutionHud, ViewResolutionBattlescape, ViewResolutionDisplay, ViewResolution2x, ViewResolution3x, ViewResolution4x };
/// Setting "3D resolution" 2x to 4x: how many times the battlescape's size the 3D view is; 0 for the others.
int viewResolutionTimes();
/// Whether setting "3D resolution" lays the 3D view into the display past the game's screen: Display, or 2x to 4x.
bool viewResolutionOnDisplay();
/// Whether a view the display's own size can be shown.
bool canPresentAtDisplaySize();
/// Whether the game's OpenGL output draws the screen through a shader that bends it (a CRT's curved glass; see FirstPersonPresent.cpp).
bool displayFilterBends();
/// Whether the display has a byte for each of red, green and blue (a frame in full colour can be laid into it).
bool displayTakesFullColor();
/// The value to fill the game's screen with where a view the display's size is to show through (see presentView).
Uint32 presentKey(SDL_Surface *screen);
/// Asks for a view (8-bit, the size of the display's picture area) to be laid into the display at this frame's flip, where the screen still holds presentKey.
void presentView(const Surface *view, const Uint32 *fullColors = nullptr);
/// Native-resolution inset within the picture area. HUD and cursor still use the game's logical screen.
void presentInset(const Surface *view, int left, int top);
/// Screen::flip's hook: lays the view asked for into the display.
void presentAtFlip(SDL_Surface *display, int x, int y, int width, int height);
/// Screen::flip's time, all of it (the magnifying, the view laid in, SDL's flip), for the frame's timing log (see FirstPersonMode::blit).
void noteFlipTime(double milliseconds);
double lastFlipTime();
/// Do the settings ask for the 3D world in full colour (True colour on the card, at the display's size)? The display is then opened in full colour.
bool wantsFullColorDisplay();
/// 3DIso (research): its extra "true colour" asks for the display in full colour too.
void setIsoFullColour(bool wanted);
/// Does the display keep its video mode when it is reset with its size, colour depth and flags as they were (our mod on)?
bool keepsVideoMode();
/// The game's 32-bit screen copied onto a full-colour display opened for the 3D view, magnified to the picture area (the engine's plain output).
void flipFullColor(SDL_Surface *screen, SDL_Surface *display, int x, int y, int width, int height);
/// Zoom::flipWithZoom's hook, with the engine's OpenGL output: draws the view asked for over the window.
void presentAtFlipOpenGl(SDL_Surface *screen, int x, int y, int width, int height, int displayHeight);
/// Whether a frame put together on the card may stay there for the window to show (the engine's OpenGL output, and showing
/// such a frame has not failed): see presentOnCard.
bool canPresentOnCard();
/// Zoom::flipWithZoom's hook, before the engine's OpenGL output swaps: with OPENXCOM3D_SHOT=<frame>:<file.bmp> (a developer
/// switch, for checks on a machine with no display: SDL's offscreen driver), the window's picture at that frame into that file.
void grabAtFlipOpenGl(int width, int height);
/// Asks for the view's frame, as the card put it together and left it there (its texture, in the window's share group, and
/// the fence to wait for: see FirstPersonView::cardOnCard), to be shown at this frame's flip with the overlays' canvas (8-bit,
/// each of its pixels `scale` of the display's, 0 where nothing) over it through the palette; with presentView for its size.
void presentOnCard(unsigned texture, void *fence, const SDL_Surface *canvas, int scale, const SDL_Color *palette);
/// Screen::resetDisplay's hook, before the game's window opens: on Linux with the engine's OpenGL output (`openGl`) and the
/// GPU renderer, asks SDL to draw it through EGL on X11 too, so the renderer can join its share group (see
/// FirstPersonGpu::noteWindowContext); else leaves SDL as it was. And Mesa's compiler as the options' verdict for the card
/// asks, before the window's screen is made (see FirstPersonGpu::beforeWindow).
void beforeWindowOpens(bool openGl);
/// Screen::resetDisplay's hook, before it takes the display's settings: with the GPU renderer the game's OpenGL output is
/// switched on, once (the frames are shown from the card only through it; not on a Mac, where they aren't yet), with the
/// shader nearest the scaler the player had; one the player switches off after stays off.
void beforeDisplay();
/// The same, after the window would not open: true if that was through EGL as asked (SDL is left to its own way after,
/// for good: try again).
bool windowWouldNotOpen();
/// OpenGL::setVSync's hook, where the window draws through EGL (no GLX, no WGL): its swap interval; false where it doesn't.
bool setEglSwapInterval(int interval);


// ---- The game's end (main.cpp) ----

/// The game is ending (its window closed, everything done but the program's end): closes the 3D view's renderer on the
/// graphics card while the driver is still whole; if the driver is still building the card's programs, ends the program
/// at once instead (see closeFirstPersonGpu).
void closeGpu();


// ---- The battlescape screen (BattlescapeState.cpp) ----

/// Creates the first-person mode for a battlescape screen, or returns nullptr unless an active
/// mod enables it. Called when the screen is made.
FirstPersonMode *create(Game *game, BattlescapeState *state);
/// Destroys it. Called when the screen goes away.
void destroy(FirstPersonMode *mode);
/// The per-frame update: camera, movement, HUD. Called from the screen's think().
void think(FirstPersonMode *mode);
/// Each frame before the battle's own think (after the player's input and the map's scrolling): the Live command
/// feed's drone held where the player left it, its DYNAMIC off. Called from the screen's think().
void beforeBattleThink(FirstPersonMode *mode);
/// Gets the first look at an event (keys, mouse); returns true if it used it, and the screen
/// then leaves it alone. Called from the screen's handle().
bool handle(FirstPersonMode *mode, Action *action);
/// Draws the battlescape screen its own way (our overlays are magnified from a canvas, and the
/// classic HUD may be hidden); returns false when there is no first-person mode, and the screen
/// then blits as usual. Called from the screen's blit().
bool blit(FirstPersonMode *mode);
/// Should the mouse be captured for mouse look right now? Asked by the screen each frame.
bool wantsMouseCapture(const FirstPersonMode *mode);
/// The screen was resized by (dX, dY) and moved every surface like its own bottom-centred HUD:
/// puts ours where they belong. Called from the screen's resize().
void resized(FirstPersonMode *mode, int widthChange, int heightChange);

// ---- Options (Options.cpp, OptionsBaseState.cpp) ----

/// Registers the add-on's options (the fps* settings and their keys). Called while the game
/// builds its list of options.
void createOptions(std::vector<OptionInfo> &options);
/// Should the options screen offer the 3D VIEW tab (only when an active mod enables the mode)?
bool hasOptionsTab(const Mod *mod);
/// Palette indices for modern downed icons, their outline, and the selection arrow.
void mapIconColors(const SDL_Color *palette, Uint8 *colors);
/// Creates the 3D VIEW options tab. Called when the player clicks it.
State *createOptionsTab(OptionsOrigin origin);
/// Settles settings that take their first value from an older one (the smoke from "See-through
/// smoke", the flashlight from 1.0's two flashlight settings, the next fire mode key from 1.0's).
void settleOptions();
/// Whether the 3D VIEW tab leaves a setting out (the owner's critical pass; the table in FirstPersonApi.cpp).
bool isHiddenSetting(const std::string &id);
/// Gives each setting the tab leaves out at a fixed value its default (called with settleOptions).
void fixHiddenSettings();
/// Called once the player's options are read (Options::init): the Meta Quest build's defaults that
/// changed, set once on a profile saved before them (see the function).
void optionsLoaded();
/// The groups of presets on the first page of the 3D VIEW tab: how it plays, and how fine it is drawn.
enum PresetGroup { PRESET_GAMEPLAY, PRESET_GRAPHICS };
/// How many presets a group has by name; Custom is the number after the last.
int presetCount(PresetGroup group);
/// Chooses a preset of a group (its number for Custom), setting its settings.
void choosePreset(PresetGroup group, int preset);
/// Whether Custom can be chosen in a group (the player has a mix of their own).
bool presetHasCustom(PresetGroup group);
/// Notes a setting changed by hand: a group that sets it says the preset its settings make now, or Custom.
void presetSwitchChanged(const std::string &id);
/// The setting "Renderer" changed: a named "Graphics detail" is set again for it.
void rendererChanged();
/// Settles the presets' names with the settings as they are.
void settlePresets();
/// A preview row. Only options that would actually change are included.
struct GameOptionChange
{
	std::string id;
	int before, after;
	bool toggle;
};
enum class Recommendation { Apply, Undo };
/// The same plan drives preview and confirmation. Cancel in Options still discards both.
std::vector<GameOptionChange> gameOptionChanges(const Mod *mod, Recommendation action, bool confirm = false);
/// Does a mod the game finds for the first time (one not yet in the player's mod list) start
/// switched on? Our own mod does, so a game set up by hand plays in 3D at once; switched off, it
/// stays off.
bool activeWhenNew(const std::string &modId);
/// The smoke setting as it stands: 1 Original, 2 Modern (unset, or 1.0's Solid: see the function).
int smokeMode();
/// The akimbo setting as it stands: 0 Off, 1 Full, 2 Realistic (unset: from 1.08's two settings).
int akimboChoice();
/// The longest Doom grenade fuse, in seconds (setting "Doom grenade fuse": 1 to this).
const int DoomFuseMaxSeconds = 5;
/// Setting "View distance": its first value (the reach the mod sets), and the steps it goes round, in tiles.
const int DefaultViewDistance = 60;
const int ViewDistanceSteps[] = { 60, 80, 100, 130, 160, 200 };
/// How far the big 3D view reaches, in tiles (setting "View distance"): the mod's reach
/// (maxViewDistance) at the first value, else the distance chosen.
int viewDistance(const Mod *mod);

// ---- The battle (ProjectileFlyBState.cpp, ExplosionBState.cpp, BattlescapeGame.cpp) ----

/// An FPS-style shot's next round ("Faithful X-COM targeting" off): where the first-person view
/// aims it now (along the crosshair, with a spread and the recoil so far). The game's own
/// projectile code asks this for each round, and then traces the round with its usual line of
/// fire.
void freeAimTarget(BattlescapeState *state, const BattleAction &action, Position &target);
/// An FPS-style straight shot's origin: it leaves from where the first-person view's eye is
/// across the soldier's tile (a lean too), at the game's gun height, so what the crosshair sees
/// past a corner the round can reach. The game asks this as it works out where a shot leaves
/// from (TileEngine::getOriginVoxel); every other shot keeps the game's own muzzle point.
void freeAimOrigin(BattlescapeState *state, const BattleAction &action, Position &origin);
/// Where an arcing shot or a throw from the first-person view leaves from (setting "Throwing"
/// Modern): a point that slides round the unit's footprint with the exact bearing to the target,
/// between the game's eight (given as their shifts across a tile, by direction). Asked by the
/// game after it picked its own point (TileEngine::getOriginVoxel).
void slidingOrigin(BattlescapeState *state, const BattleAction &action, const Position &from, const int shiftX[8], const int shiftY[8], Position &origin);
/// Is FPS-style shooting on for this unit's shots in the first-person view? Their bullet hits
/// then play quicker (a burst at a bullet's pace).
bool fastShots(BattlescapeState *state, const BattleUnit *attacker);
/// Setting "Realistic hitboxes": is a unit hit where its picture shows, in a line of fire (the
/// battle's rule, in 3D and on the map, whoever fires), rather than by the game's voxel shapes?
bool spriteHitboxes(BattlescapeState *state);
/// Setting "Realistic hitboxes": which unit's picture this voxel of a line of fire hits (the line
/// from origin to target, the serial number TileEngine gave it; the unit left out, units unseen
/// passed through, or only one tested, as the game asks): where the line crosses the picture's
/// card, as the 3D view draws it, on a solid pixel; any unit's that reaches the line, not only the
/// one on the voxel's tile (see FirstPersonSpriteHits.cpp). Null for none.
BattleUnit *spriteHitAt(SavedBattleGame *save, const Position &voxel, const Position &origin, const Position &target, unsigned serial,
	const BattleUnit *excludeUnit, bool onlyVisible, const BattleUnit *excludeAllBut);
/// Setting "Realistic hitboxes": where the game counts a round that met a unit's picture as
/// stopping: the voxel, or the nearest of the unit's own tiles' (a picture reaching over a
/// neighbouring tile, or above its level, was hit there; the hit is worked out on the unit's tile).
Position spriteImpact(SavedBattleGame *save, const BattleUnit *unit, const Position &voxel);
/// Setting "Realistic hitboxes": where a round that met a unit's picture struck it, relative to
/// its middle, for the armour side and body part hit: pushed out towards the shooter, as the
/// game's own hit shape would have stopped it on that side.
Position spriteHitRelative(const Position &relative, const BattleUnit *unit, const BattleUnit *shooter);
/// Setting "Realistic hitboxes": the curve of a throw or an arcing shot is walked as many short
/// lines, a step of the curve each (TileEngine::calculateParabolaVoxel); while one of these lives,
/// the pictures those lines meet face the curve's start (the hand it left), as a straight line's
/// face its start, each step still tested where it crosses the picture. Each step's own start (the
/// round itself) turned the picture to face it, and a curve met a picture only within a voxel of
/// the unit's middle (a player, GitHub issue #119, XPiratez's bows: "you can CLEARLY see the arrow
/// hit it but the game acts like I hit the ground next to it"). With the setting off, nothing.
class ArcLines
{
public:
	ArcLines(SavedBattleGame *save, const Position &origin);
	~ArcLines();
	ArcLines(const ArcLines&) = delete;
	ArcLines &operator=(const ArcLines&) = delete;
private:
	bool _set;              // the setting was on: the curve's start set for its lines
	bool _outerActive;      // the curve's start as it was before (none: no curve is walked inside another)
	double _outerFrom[3];
};
/// Setting "Realistic hitboxes": where an arcing shot at a unit aims across the map (the game aims
/// at the tile's middle, Projectile::calculateThrow): a big unit at its own middle, where its tiles
/// meet and its picture stands; any other left as it is. With the setting off, left as it is.
void arcAimAtPicture(BattlescapeState *state, const BattleUnit *unit, Position &aim);
/// Setting "Realistic hitboxes": does a curve the game tries for an arcing shot land on what it's
/// aimed at by meeting the unit on the aimed tile, on any of that unit's tiles (TileEngine::
/// validateThrow takes only a curve that comes down on the aimed tile, and a big unit's picture,
/// met in its middle, often stops it over another of its tiles: the curve went higher and higher
/// until it came down on the floor beside the unit, GitHub issue #119)? Never for a throw (an item
/// stopped by a unit drops short of its tile), nor with the setting off.
bool arcMeetsAimedUnit(SavedBattleGame *save, bool thrown, int meets, const Position &impact, const Position &aimTile);
/// In a battle with the mod's 3D view, a unit turning to a point on its own tile (straight above
/// or below it) keeps its facing, where the game turned it south (BattleUnit::directionTo).
bool keepsFacingOnOwnTile();
/// Does a fixed enemy need actual squad sight even with alwaysVisible armour?
bool requiresSquadSight(const BattleUnit &unit);
/// Setting "Auto-equip guns first": does the game's auto-equip hand out guns before melee weapons,
/// the strongest first (BattlescapeGenerator::autoEquip), rather than its own way?
bool autoEquipGunsFirst(const Mod *mod);
/// The main menu: the mod's version in small letters just right of the title's "OpenXcom3D" (none without the mod).
void addMenuVersion(State *state, Text *title, const Mod *mod);
/// Setting "Auto-equip guns first": the items offered, the hardest-hitting first (then the mod's list order, then by type).
void sortAutoEquip(std::vector<BattleItem*> &items);
/// Setting "Auto-equip guns first": does this pass of the auto-equip take this item? Passes 0 to
/// AutoEquipLeftoversPass: two-handed guns, one-handed guns, two-handed melee weapons, one-handed
/// ones, ammo, the rest (flares only when it's dark enough, takeFlares).
bool autoEquipTakes(const RuleItem *rule, int pass, bool takeFlares);
/// Setting "Quick deaths": is a unit killed or knocked out down at once for the battle, its fall
/// playing on its own (in 3D and on the map, several at once; see FirstPersonQuickDeaths.cpp)?
bool quickDeaths(BattlescapeState *state);
/// Setting "Quick deaths": notes a unit going down quickly, as the game takes it out (its fall
/// plays from now on).
void noteQuickFall(const SavedBattleGame *save, BattleUnit *unit);
/// Setting "Quick deaths": forgets the falls under way (a battle starting: its units are new).
void clearQuickFalls();
/// Setting "Quick deaths": the frame of a unit's quick fall to draw, or -1 if it isn't falling.
int quickFallPhase(const BattleUnit *unit);
/// Setting "Quick deaths": how far a unit's quick fall has come, 0 to 1 (smoothly), or -1 if it isn't falling.
double quickFallProgress(const BattleUnit *unit);
/// Setting "Quick deaths": the unit whose quick fall plays on this tile (drawn there falling, the
/// tile's items held back meanwhile), or null.
BattleUnit *quickFallOn(const SavedBattleGame *save, const Tile *tile);
/// Setting "Quick deaths": while it lives, a unit in its quick fall is in that fall's pose for
/// drawing (the game draws a falling unit by its status and fall frame); a unit that isn't
/// falling, or null, is left alone.
class QuickFallPose
{
public:
	explicit QuickFallPose(BattleUnit *unit);
	/// The same, at a frame of the fall given (a body coming down from the air, see airFallHeight).
	QuickFallPose(BattleUnit *unit, int phase);
	~QuickFallPose();
	QuickFallPose(const QuickFallPose&) = delete;
	QuickFallPose &operator=(const QuickFallPose&) = delete;
private:
	BattleUnit *_unit; // the unit posed (null: none)
};
/// A unit going down as it hovers over no floor (GitHub issue #62): notes it as the game takes it
/// out, so the 3D view draws it falling to the ground, the game itself having it there at once.
void noteAirFall(const SavedBattleGame *save, BattleUnit *unit);
/// A unit noted so starts to fall now (the game starts its collapse): its fall is timed from here.
void startAirFall(const BattleUnit *unit);
/// Forgets the falls from the air under way (a battle starting: its units are new).
void clearAirFalls();
/// Where a unit coming down from the air is now: its tile across (x, y) and its feet's height in
/// voxels; false if it isn't falling (never was, or it has landed).
bool airFallHeight(const BattleUnit *unit, Position &tile, double &feetZ);
/// Whether a body coming down from the air lands on this tile and hasn't yet (its items held back).
bool airFallLandsOn(const SavedBattleGame *save, const Tile *tile);
/// A destroyed support can also leave a body on the open tile above it.
void settlePileAbove(SavedBattleGame *save, Tile *tile);
/// Animate an existing ground item while the simulation uses the landing tile.
void noteBodyDrop(const SavedBattleGame *save, const BattleItem *item, const Tile *from, const Tile *to);
double bodyDropLift(const SavedBattleGame *save, const BattleItem *item);
/// Setting "Shotgun pellets in flight": do a shotgun's pellets fly beside its round (in 3D and on
/// the map), rather than all landing at once? They're traced as the round is fired, and hit as it lands.
bool pelletsInFlight(BattlescapeState *state);
/// Setting "Instant chain explosions": do the explosives a blast sets off go up at once, the whole
/// chain one event under that blast, the 3D view showing it as one big blast (in 3D only)?
bool instantChains(BattlescapeState *state);
/// Setting "Instant chain explosions" (a player, GitHub issue #105: "1 big boom"): an explosive of a
/// chain settling at once goes up, noted for the 3D view's ripple of fireballs before its blast
/// changes the map (the chain's first keeps the map and the units as they were, see
/// FirstPersonChains.cpp).
void chainLink(SavedBattleGame *save, const Position &centre, int power, bool first);
/// Setting "Instant chain explosions": the chain's last explosive has settled (none other set off):
/// its picture is worked out, before the 3D view's next frame (see FirstPersonChains.cpp).
void chainSettled(SavedBattleGame *save);
/// Setting "Instant chain explosions": does the battle wait while the 3D view shows a chain settled
/// at once rippling through (its dead fall after it)?
bool chainRippleHolds(BattlescapeState *state);
/// Setting "Each pellet on its own": do a shotgun's pellets and a volley's two rounds each land on
/// their own (in either view), none lost when the lead pellet leaves the map?
bool eachPellet(BattlescapeState *state);
/// The stat bars (time units, energy, health, morale, mana: StatBar), setting "Stat bars": the scale,
/// in pixels per point, a bar of this width is drawn at for a unit's maximum of the stat (the map's; the 3D view's alike):
/// one, or fitted (one scale per stat for all the player's units, so the longest maximum fits and
/// different maxima stay different lengths), or the bar full at the unit's own maximum.
enum StatBar { STAT_TU, STAT_ENERGY, STAT_HEALTH, STAT_MORALE, STAT_MANA };
double statBarScale(BattlescapeState *state, int stat, int maximum, int barWidth);
/// Akimbo on the map (Ctrl and Shift held, a click on a hand's weapon): steps the soldier's two
/// guns through firing together on the map, both at once, in turn, and not. True if it took the click.
bool toggleMapAkimbo(BattlescapeState *state, BattleUnit *unit);
/// The game's action menu used a motion scanner (its time units spent) in the 3D view or over 3DIso: held up there, as a
/// click with it does in the view, not the game's scanner screen. True if it did (the menu then shows nothing more).
bool scannerIn3D(BattlescapeState *state, BattleUnit *unit, BattleItem *item);
/// Akimbo on the map: its mini targets in both hands' boxes (one each both at once, two in turn),
/// drawn after the game draws the hands; undone once the two guns no longer pair up.
void drawMapAkimbo(BattlescapeState *state, BattleUnit *unit, Surface *leftHand, Surface *rightHand);
/// A shot fired on the map, as it's launched: with akimbo marked there, the other hand's gun
/// fires along, as in 3D (not while the 3D view shows: its shots bring their own).
void mapAkimbo(BattlescapeState *state, BattleAction &action);
/// A reaction shot, as it's launched, in either view: with the soldier's akimbo marked on the map,
/// the other hand's gun fires along.
void reactionAkimbo(BattlescapeState *state, BattleAction &action);
/// The game's aim was called off (BattlescapeGame::cancelCurrentAction as it ends the aim, cancelAllActions): a weapon
/// picked from its menu on the map is put down. The 3D view's shots go under the hit log's note of their weapon only
/// while the pick it stands for lasts, as the map's do (see FirstPersonMode::noteWeaponInHitLog).
void aimCalledOff();
/// How many times the game's aim was called off so far.
unsigned aimCallOffs();
/// Reaction fire came at this unit (TileEngine::checkReactionFire: a reactor shot at it or struck
/// it), in either view: as the game stops a walk on the map then, the 3D view stops the walk of the
/// soldier it looks through (the movement keys are ignored until they're all let go).
void reactionFiredAt(BattlescapeState *state, const BattleUnit *unit);
/// A round or a blow struck a unit (TileEngine::hit, after the damage): an enemy in sight it did
/// no harm marks the 3D view's crosshair (its health and stun before the strike given).
void unitStruck(BattlescapeState *state, const BattleUnit *unit, int healthBefore, int stunBefore);
/// Setting "Damage numbers": a shot, a blow or a blast hurt a unit, in either view (TileEngine::hitUnit,
/// the one place each of them deals its damage, after it): the health it lost, the armour it took off
/// (the side struck), the stun it took and what its energy shield lost, to rise over it in 3D and on
/// the map if the squad sees it (see FirstPersonDamageNumbers.cpp); and with its damage type, whether the hit wounds (its blood).
void unitDamaged(BattlescapeState *state, const BattleUnit *unit, int healthLost, int armorLost, int stunTaken, int shieldLost, int healthDealt, const RuleDamageType *type);
/// A hit hurt a unit (TileEngine::hitUnit, after the damage; `damage` its health's and armour's points lost, `relative` where it
/// struck from its middle, as the game gives it): a chip of it flies from there in 3D for every 10 (FirstPersonMode::armourChipped).
void armourChipped(BattlescapeState *state, const BattleUnit *unit, int damage, const Position &relative, const RuleDamageType *type);
/// The player holds the key "Safe path" (none until the player binds one) as a move is clicked on the map: the move walks
/// round a fall where it can, no step off a ledge into the air while stairs, a ramp, a lift or a ladder lead down (see
/// Pathfinding::setSafePath). Else the game's own way, the shortest, and Ctrl the game's run (a player, GitHub issue #312:
/// "As long as ctrl / normal walk and run isn't touched"; the owner: "the click should remain previous pathfinding").
bool safePathHeld(const SavedBattleGame *save);
/// A shot fired from the map while 3DIso's picture shows (BattlescapeGame::primaryAction, before it flies): with "3DIso aim" Exact,
/// or Classic and Shift held, at the point under the cursor (a unit's at its middle's height), where the game lets the line fly
/// (GitHub issues #306, #308).
void isoExactAim(BattlescapeState *state, BattleAction &action);
/// Settings "Obliteration" and "Gore": a hit hurt a unit (TileEngine::hitUnit, after the damage; `damage` the hit's as rolled,
/// `healthBefore` the unit's before it), in either view; noted with the shot's other hits on it (a shotgun's pellets). One that
/// took its health to nothing: beyond the game's own overkill (BattleUnit::getOverKillDamage above 0, the game's rule for a
/// unit that leaves no corpse) in 3D its body bursts into its pieces, away from the side struck (`relative`, where the hit met
/// it from its middle, as the game gives it: voxels for a shot or a blow, tiles for a blast).
/// The 50 damage minimum only applies when adding overkill to hits that would otherwise leave a body.
/// See FirstPersonApi.cpp.
void unitHitLanded(SavedBattleGame *save, BattleUnit *unit, const Position &relative, const RuleDamageType *type, int damage, int healthBefore, const BattleActionAttack &attack);
/// Setting "Gore": a round met a unit already dead (TileEngine::hit, which leaves it be): a pellet of the shot that killed it
/// counts toward the shot's spray (see unitHitLanded). See FirstPersonApi.cpp.
void deadUnitHit(SavedBattleGame *save, BattleUnit *unit, const Position &relative, int damage, const RuleDamageType *type, const BattleActionAttack &attack);
/// Setting "Gore": a round (a shotgun's with all its pellets) or a throw leaves (ProjectileFlyBState::createNewProjectile):
/// the hits after it are its own (see unitHitLanded). See FirstPersonApi.cpp.
void shotStarted();
/// Resolve cosmetic hits on surviving units once all pellets from both hands have landed.
void shotFinished(SavedBattleGame *save);
/// A unit died as its side's turn began (SavedBattleGame, BattleUnit::prepareNewTurn: its wounds' and its fire's toll; `healthBefore`,
/// `woundsBefore` and `burning` as it was before): setting "Gore", one the fire on it killed is charred (see noteHealthDamage);
/// "Kill feed", it bled out or burned. See FirstPersonApi.cpp.
bool corrosiveTurn(const SavedBattleGame *save, const BattleUnit *unit);
void diedOfCorrosion(SavedBattleGame *save, BattleUnit *unit);
void diedAsTurnBegan(SavedBattleGame *save, BattleUnit *unit, int healthBefore, int woundsBefore, bool burning);
/// Setting "Kill feed": a unit killed or knocked out (BattlescapeGame::checkForCasualties; `attacker` null for no one's, `weapon`
/// the weapon's or its ammunition's item type, `terrainBlast` no one's blast of the terrain). See FirstPersonApi.cpp.
void casualty(BattlescapeState *state, const BattleUnit *attacker, const BattleUnit *victim, const std::string &weapon, bool stunned, bool terrainBlast);
/// Setting "Obliteration": a blast destroyed an item lying on the floor (TileEngine::explode, before it is removed; `center`
/// where it went off, voxels; `selfDestructed` the unit whose own death blast it is, else null): a body (a corpse) bursts in
/// 3D as a unit beyond its overkill does, away from the blast.
void itemBlasted(BattlescapeState *state, const BattleItem *item, const Position &center, const RuleDamageType *type, const BattleUnit *selfDestructed);
/// Setting "Obliteration": the game put a blast's sprite on the map (ExplosionBState::init; `selfDestructed` the unit whose own
/// death blast it is, else null; `center` where the game sets the blast off, voxels): a unit's own blast, its body burst, is
/// shown in 3D round where it burst (FirstPersonMode::blastPlaced). Only the look.
void blastPlaced(BattlescapeState *state, const Explosion *explosion, const BattleUnit *selfDestructed, const Position &center);
/// Setting "Obliteration": a unit the squad saw burst into its pieces (in 3D, or 3DIso with its effects) cries no more as it
/// falls (UnitDieBState::playDeathSound; a player, GitHub issue #284: "plaster a ratman to a farm wall as a fine paste,
/// and he screams RIGHT after"). On the map, where it burns black as it falls, it cries as ever.
bool deathCrySilenced(BattlescapeState *state, const BattleUnit *unit);
/// Setting "Obliteration": the game played a unit's death cry on a channel (UnitDieBState::playDeathSound): one blown apart in
/// 3DIso without its 3D effects, fading out as its death plays, is cut short as it fades (FirstPersonMode::deathCryPlayed).
void deathCryPlayed(BattlescapeState *state, const BattleUnit *unit, int channel);
/// Setting "Obliteration": does a unit that burst before the squad's eyes go down at once (its body gone: no fall to wait for)?
bool burstDownAtOnce(BattlescapeState *state, const BattleUnit *unit);
/// Setting "Fall when flight stops": does a unit that can fly fall all the same (UnitFallBState: a flyer never falls), its
/// flight switched off in the air in 3D (FirstPersonMode::startDrop)?
bool fallsWithFlightOff(BattlescapeState *state, const BattleUnit *unit);
/// Setting "Burst sound freeze": the game played a battle sound (BattlescapeGame::playSound: a hit's, a blast's, a blow's...)
/// on a mixer channel (-1: none). The one of the blow that burst the soldier looked through in 3D stutters there, as a frozen
/// computer's sound does, then stops (a player, GitHub issue #291); every other plays as ever.
void battleSoundPlayed(BattlescapeState *state, int channel);
/// Setting "Obliteration" (On, Override): the damage type a hit goes by, an original game's explosion, laser or plasma
/// with overkill (scratch holds the copy), none for a hit with less damage than 50 (`damage`, as rolled). See FirstPersonApi.cpp.
const RuleDamageType *overkillDamageType(const Mod *mod, const RuleDamageType *type, RuleDamageType &scratch, int roundPower, int damage);
/// Setting "Obliteration" (On, Override): the share of its full health a unit's health must go below for it to leave no
/// corpse (BattleUnit::getOverKillDamage): the setting's own where it holds, else the armour's.
float overKillShare(float armorShare);
/// A tile whose floor is gone stands on the tile below's object when that is a solid block filled to its top (Tile::hasNoFloor;
/// GitHub issue #266: units fell into the rock under a sewer's melted floor). See FirstPersonApi.cpp.
bool solidGroundBelow(const Mod *mod, const Tile *below);
/// The health a hit takes off a unit before the game's floor (BattleUnit::damage notes it; TileEngine::hitUnit sets 0 first and
/// reads it): setting "Damage numbers" Overkill. With "Gore" a unit fire kills is charred (`type` the hit's: incendiary); with
/// "Kill feed" what killed one no one struck (`unattributed`: no striker, weapon or ammunition) is noted.
void noteHealthDamage(SavedBattleGame *save, const BattleUnit *unit, int health, const RuleDamageType *type, bool unattributed);
/// Called by the game as a unit is struck (BattleUnit::damage, before the hit counts): the way one still well faces, for the 3D
/// view's body going down (see takeStruckFacing).
void noteStruck(const BattleUnit *unit);
/// Called by the game after a blast and as a turn begins (the fire spread): setting "Gore", the bodies lying in fire are charred
/// (see charBodiesInFire in FirstPersonApi.cpp).
void charBodiesInFire(SavedBattleGame *save);
/// Called by the game for a middle click on the map: true while an action aimed from first person waits on the map (a
/// missile's waypoints, psi out of sight), whose aim the click would call off (see FirstPersonMode::mapAimKeepsMiddle).
bool mapAimKeepsMiddle(BattlescapeState *state);
/// The 3D view: the way a unit faced when last struck well, since the view last drew it (see noteStruck); false if not struck
/// since. Taken: forgotten once asked. `forgetAll` (a battle begun): every one forgotten, and false.
bool takeStruckFacing(const BattleUnit *unit, int &facing, bool forgetAll = false);
/// Setting "Blood trails": a unit with fatal wounds leaves blood on the floor, by its wounds: a step's drops (UnitWalkBState,
/// each step finished) or, as its side's turn starts, the pool it bleeds where it stays (SavedBattleGame). See FirstPersonApi.cpp.
void bleed(SavedBattleGame *save, BattleUnit *unit, bool turn);
/// Setting "Blood trails": a hit's fatal wounds leave a drop each, thrown off the unit away from where it was struck (relative:
/// where the hit met it, from its middle) as it is hit (BattleUnit::damage). See FirstPersonApi.cpp.
void bleedHit(SavedBattleGame *save, BattleUnit *unit, int wounds, const Position &relative);
/// Setting "Blood trails": a unit killed by a hit leaves a pool where it lies (UnitDieBState, its corpse down). See FirstPersonApi.cpp.
void bleedDeath(SavedBattleGame *save, BattleUnit *unit, const RuleDamageType *damage);
/// A hit-log entry the game makes (SavedBattleGame::appendToHitLog, either side's turn: its own log keeps only the player's),
/// kept for the Live command feed's hit log tab (the current turn's). See FirstPersonApi.cpp.
void hitLogged(BattlescapeState *state, int type, int faction, const std::string &text);
int lastHealthDamage();
/// Setting "Detailed hit log": what the game's hit log adds after a hit's word (0, hit, HIT): whom it hurt, by how much
/// and whether it fell, "(Sectoid 23, killed) "; "(unseen) " for a unit the squad doesn't see; nothing with the setting off.
std::string hitLogDetail(BattlescapeState *state, const BattleUnit *target, int healthDamage, int stunDamage, bool wasOut);
/// The detail of the hit just noted by hitLogDetail, for the Live command feed's hit log tab (the game's own log has it only
/// with the setting), taken once.
std::string takeHitDetailForFeed();

/// Setting "Damage numbers": a unit's armour, all its sides' points together (TileEngine::hitUnit reads
/// it before and after a hit: what the hit took off the side it struck).
int armorPoints(const BattleUnit *unit);
/// Positive item tag used by TWoTS. DT_ACID alone also covers electrical attacks.
bool scriptedAcid(const Mod *mod, const RuleItem *item);
/// Setting "Damage numbers": the points left in a unit's energy shields, as the big mods' shield script
/// keeps them (X-Com Files, XPiratez): the armor's and those of the items in its hands. 0 in a game
/// without that script. Read before and after a hit, as the armour is.
int shieldPoints(BattlescapeState *state, const BattleUnit *unit);
/// Setting "Damage numbers": draws the numbers rising over the units hit on the isometric map, over
/// all of it (Map::drawTerrain, last).
void drawMapDamageNumbers(BattlescapeState *state, Surface *surface, const Camera *camera);
/// A shotgun's pellet landed (ProjectileFlyBState::pelletLands), in either view: it's heard (a few
/// to a volley; not one whose hit the explosion state brings, which sounds its own) and the 3D view
/// marks where it struck (sparks, a bullet hole), as it does the round.
void pelletLanded(BattlescapeState *state, const Position &at, const Position &from, int impact, const BattleItem *weapon, const BattleItem *ammo, bool heard = true);
/// A round (or a thrown item) took a step along its path (Projectile::move: `voxel` where it is now,
/// `from` a few steps back), in either view: glass the 3D view fills into a window's opening there
/// (the game's rounds go through the opening) shatters, for the rest of the battle; its shards and
/// sound only while the 3D view shows. Only the look: the game's rules never know.
void roundPassed(BattlescapeState *state, const Position &voxel, const Position &from);
/// A blast that harms terrain reached these tiles (TileEngine::explode, the damage it does each), in
/// either view: the glass in the openings of their windows shatters, as roundPassed's.
void blastReached(BattlescapeState *state, const Position &center, const std::map<Tile*, int> &tiles);
/// The bullet sprite for shotgun ammo that has none (Projectile): the one the mod's other ammo of
/// its damage type uses most, so the map can draw its round and pellets in flight.
int shotgunBulletSprite(const Mod *mod, const RuleItem *ammo);
/// A unit panics or goes berserk: returns true if the first-person view shows it its own way
/// (the game then leaves out its "has panicked" box, which would freeze the view behind it).
bool breakdown(BattlescapeState *state, BattleUnit *unit);
/// A shot or a throw is fired at the target picked (BattlescapeGame::primaryAction, a spray burst's
/// last point): true if the game should fire it without turning the shooter to face the target
/// first (VR mode: nothing turns the soldier but the right stick; the 3D view fires only within his
/// front arc, what he sees).
bool shotKeepsFacing(BattlescapeState *state, const BattleAction &action);
/// A close-quarters check failed: the shooter's shot is knocked aside at this tile, and the game
/// has turned the shooter to face it. The first-person view looks there too, so the soldier
/// isn't turned back to the old view afterwards (at a cost, with "Turning costs TU").
void closeQuartersDeflected(BattlescapeState *state, const BattleUnit *shooter, const Position &target);

// ---- Items and units (BattleItem.cpp, BattleUnit.cpp, ItemSprite.cpp) ----

/// The unit table's own picture of a unit's corpse (the word `corpse:`, a file of the mods; GitHub issue #311): as the map
/// draws it on the floor (inventory false), or as an inventory picture, which the inventory shows and the 3D view's voxel body
/// lies as (inventory true); null for a unit the table gives none (its corpse item's own, as ever), a unit bigger than a tile, or with the
/// OpenXcom3D mod off. Each file is loaded once and kept with the mods' rules. See FirstPersonApi.cpp.
const Surface *corpsePicture(const Mod *mod, const BattleUnit *unit, bool inventory);
/// The picture an item lying on the floor is drawn with instead of its own floor sprite: the body, dead or out cold, of a
/// unit the unit table gives a corpse picture of its own (see corpsePicture); null for every other item (ItemSprite::draw
/// and drawShadow: the map's items, and the 3D view's, which are composed with ItemSprite too).
const Surface *corpseFloorPicture(const SavedBattleGame *save, const BattleItem *item);
/// ...and its inventory picture instead of the item's own (BattleItem::getBigSprite: the inventory, its ground, the hands;
/// GitHub issue #316): null for every other item. See FirstPersonApi.cpp.
const Surface *corpseInventoryPicture(const SavedBattleGame *save, const BattleItem *item);
/// Apply the active battle palette to a corpse frame, cached for this mod and depth.
const Surface *charredCorpsePicture(const SavedBattleGame *save, const BattleItem *item, const Surface *frame);

/// Doom IDKFA: does a shot by this unit spend no ammo (the selected soldier, on the player's
/// turn, in the 3D view)? Asked whenever a weapon would spend ammo, beside the game's own debug
/// mode, which spends none either.
bool endlessAmmo(BattlescapeState *state, const BattleUnit *unit);
/// Doom IDDQD: does this unit take no damage at all (X-COM's units)? Asked whenever a unit is
/// about to be hurt.
bool invincible(BattlescapeState *state, const BattleUnit *unit);
/// Doom IDCLIP: does this unit float where it is rather than fall (any of X-COM's units, either view)?
bool noclipFloats(BattlescapeState *state, const BattleUnit *unit);
/// IDCLIP in 3DIso: a map move straight through terrain; true if handled (including a blocked destination).
bool isoNoclipMove(BattlescapeState *state, const Position &target);
/// The map is asked for: with the 3D view showing and the setting "Tactical map" on, the tactical map opens (true);
/// else the game opens its own map screen.
bool tacticalMap(BattlescapeState *state);

#else

inline void controllerFrame(Game*, State*) {}
inline void controllerPhysicalEvent(const SDL_Event&) {}
inline void closeControllers() {}

// Stock OXCE: the add-on is left out, and every hook does nothing.
inline void presentAtFlip(SDL_Surface *, int, int, int, int) { }
inline void noteFlipTime(double) { }
inline bool wantsFullColorDisplay() { return false; }
inline void setIsoFullColour(bool) { }
inline bool keepsVideoMode() { return false; }
inline void flipFullColor(SDL_Surface *, SDL_Surface *, int, int, int, int) { }
inline void presentAtFlipOpenGl(SDL_Surface *, int, int, int, int, int) { }
inline bool canPresentOnCard() { return false; }
inline void grabAtFlipOpenGl(int, int) { }
inline void presentOnCard(unsigned, void *, const SDL_Surface *, int, const SDL_Color *) { }
inline void beforeWindowOpens(bool) { }
inline void beforeDisplay() { }
inline bool windowWouldNotOpen() { return false; }
inline bool setEglSwapInterval(int) { return false; }
inline FirstPersonMode *create(Game *, BattlescapeState *) { return nullptr; }
inline void destroy(FirstPersonMode *) { }
inline void think(FirstPersonMode *) { }
inline void beforeBattleThink(FirstPersonMode *) { }
inline bool handle(FirstPersonMode *, Action *) { return false; }
inline bool blit(FirstPersonMode *) { return false; }
inline bool wantsMouseCapture(const FirstPersonMode *) { return false; }
inline void resized(FirstPersonMode *, int, int) { }
inline void createOptions(std::vector<OptionInfo> &) { }
inline bool hasOptionsTab(const Mod *) { return false; }
inline void mapIconColors(const SDL_Color *, Uint8 *) { }
inline State *createOptionsTab(OptionsOrigin) { return nullptr; }
inline bool activeWhenNew(const std::string &) { return false; }
inline void freeAimTarget(BattlescapeState *, const BattleAction &, Position &) { }
inline void freeAimOrigin(BattlescapeState *, const BattleAction &, Position &) { }
inline void slidingOrigin(BattlescapeState *, const BattleAction &, const Position &, const int[8], const int[8], Position &) { }
inline bool fastShots(BattlescapeState *, const BattleUnit *) { return false; }
inline bool pelletsInFlight(BattlescapeState *) { return false; }
inline bool instantChains(BattlescapeState *) { return false; }
inline void chainLink(SavedBattleGame *, const Position &, int, bool) { }
inline void chainSettled(SavedBattleGame *) { }
inline bool chainRippleHolds(BattlescapeState *) { return false; }
inline bool eachPellet(BattlescapeState *) { return false; }
enum StatBar { STAT_TU, STAT_ENERGY, STAT_HEALTH, STAT_MORALE, STAT_MANA };
inline double statBarScale(BattlescapeState *, int, int, int) { return 1.0; }
inline bool toggleMapAkimbo(BattlescapeState *, BattleUnit *) { return false; }
inline bool scannerIn3D(BattlescapeState *, BattleUnit *, BattleItem *) { return false; }
inline void drawMapAkimbo(BattlescapeState *, BattleUnit *, Surface *, Surface *) { }
inline void mapAkimbo(BattlescapeState *, BattleAction &) { }
inline bool shotKeepsFacing(BattlescapeState *, const BattleAction &) { return false; }
inline void reactionAkimbo(BattlescapeState *, BattleAction &) { }
inline void aimCalledOff() { }
inline void closeGpu() { }
inline unsigned aimCallOffs() { return 0; }
inline void reactionFiredAt(BattlescapeState *, const BattleUnit *) { }
inline void unitStruck(BattlescapeState *, const BattleUnit *, int, int) { }
inline void unitDamaged(BattlescapeState *, const BattleUnit *, int, int, int, int, int, const RuleDamageType *) { }
inline void armourChipped(BattlescapeState *, const BattleUnit *, int, const Position &, const RuleDamageType *) { }
inline bool safePathHeld(const SavedBattleGame *) { return false; }
inline void isoExactAim(BattlescapeState *, BattleAction &) { }
inline void unitHitLanded(SavedBattleGame *, BattleUnit *, const Position &, const RuleDamageType *, int, int, const BattleActionAttack &) { }
inline void deadUnitHit(SavedBattleGame *, BattleUnit *, const Position &, int, const RuleDamageType *, const BattleActionAttack &) { }
inline void shotStarted() { }
inline void shotFinished(SavedBattleGame *) { }
inline bool corrosiveTurn(const SavedBattleGame *, const BattleUnit *) { return false; }
inline void diedOfCorrosion(SavedBattleGame *, BattleUnit *) { }
inline void diedAsTurnBegan(SavedBattleGame *, BattleUnit *, int, int, bool) { }
inline void casualty(BattlescapeState *, const BattleUnit *, const BattleUnit *, const std::string &, bool, bool) { }
inline void itemBlasted(BattlescapeState *, const BattleItem *, const Position &, const RuleDamageType *, const BattleUnit *) { }
inline void blastPlaced(BattlescapeState *, const Explosion *, const BattleUnit *, const Position &) { }
inline bool deathCrySilenced(BattlescapeState *, const BattleUnit *) { return false; }
inline void deathCryPlayed(BattlescapeState *, const BattleUnit *, int) { }
inline bool burstDownAtOnce(BattlescapeState *, const BattleUnit *) { return false; }
inline bool fallsWithFlightOff(BattlescapeState *, const BattleUnit *) { return false; }
inline void battleSoundPlayed(BattlescapeState *, int) { }
inline const RuleDamageType *overkillDamageType(const Mod *, const RuleDamageType *type, RuleDamageType &, int, int) { return type; }
inline float overKillShare(float armorShare) { return armorShare; }
inline bool solidGroundBelow(const Mod *, const Tile *) { return false; }
inline void noteHealthDamage(SavedBattleGame *, const BattleUnit *, int, const RuleDamageType *, bool) { }
inline void noteStruck(const BattleUnit *) { }
inline void charBodiesInFire(SavedBattleGame *) { }
inline bool mapAimKeepsMiddle(BattlescapeState *) { return false; }
inline bool takeStruckFacing(const BattleUnit *, int &, bool = false) { return false; }
inline void bleed(SavedBattleGame *, BattleUnit *, bool) { }
inline void bleedHit(SavedBattleGame *, BattleUnit *, int, const Position &) { }
inline void bleedDeath(SavedBattleGame *, BattleUnit *, const RuleDamageType *) { }
inline void hitLogged(BattlescapeState *, int, int, const std::string &) { }
inline int lastHealthDamage() { return 0; }
inline std::string hitLogDetail(BattlescapeState *, const BattleUnit *, int, int, bool) { return std::string(); }
inline int armorPoints(const BattleUnit *) { return 0; }
inline int shieldPoints(BattlescapeState *, const BattleUnit *) { return 0; }
inline void drawMapDamageNumbers(BattlescapeState *, Surface *, const Camera *) { }
inline void pelletLanded(BattlescapeState *, const Position &, const Position &, int, const BattleItem *, const BattleItem *, bool = true) { }
inline void roundPassed(BattlescapeState *, const Position &, const Position &) { }
inline void blastReached(BattlescapeState *, const Position &, const std::map<Tile*, int> &) { }
inline int shotgunBulletSprite(const Mod *, const RuleItem *) { return -1; } // (Mod::NO_SURFACE)
inline bool breakdown(BattlescapeState *, BattleUnit *) { return false; }
inline void closeQuartersDeflected(BattlescapeState *, const BattleUnit *, const Position &) { }
inline const Surface *corpsePicture(const Mod *, const BattleUnit *, bool) { return nullptr; }
inline const Surface *corpseInventoryPicture(const SavedBattleGame *, const BattleItem *) { return nullptr; }
inline const Surface *charredCorpsePicture(const SavedBattleGame *, const BattleItem *, const Surface *frame) { return frame; }
inline const Surface *corpseFloorPicture(const SavedBattleGame *, const BattleItem *) { return nullptr; }
inline bool endlessAmmo(BattlescapeState *, const BattleUnit *) { return false; }
inline bool invincible(BattlescapeState *, const BattleUnit *) { return false; }
inline bool noclipFloats(BattlescapeState *, const BattleUnit *) { return false; }
inline bool isoNoclipMove(BattlescapeState *, const Position &) { return false; }
inline bool tacticalMap(BattlescapeState *) { return false; }
inline bool spriteHitboxes(BattlescapeState *) { return false; }
inline BattleUnit *spriteHitAt(SavedBattleGame *, const Position &, const Position &, const Position &, unsigned, const BattleUnit *, bool, const BattleUnit *) { return nullptr; }
inline Position spriteImpact(SavedBattleGame *, const BattleUnit *, const Position &voxel) { return voxel; }
inline Position spriteHitRelative(const Position &relative, const BattleUnit *, const BattleUnit *) { return relative; }
class ArcLines
{
public:
	ArcLines(SavedBattleGame *, const Position &) { }
};
inline void arcAimAtPicture(BattlescapeState *, const BattleUnit *, Position &) { }
inline bool arcMeetsAimedUnit(SavedBattleGame *, bool, int, const Position &, const Position &) { return false; }
inline bool keepsFacingOnOwnTile() { return false; }
inline bool requiresSquadSight(const BattleUnit &) { return false; }
inline bool autoEquipGunsFirst(const Mod *) { return false; }
inline void addMenuVersion(State *, Text *, const Mod *) { }
inline void sortAutoEquip(std::vector<BattleItem*> &) { }
inline bool autoEquipTakes(const RuleItem *, int, bool) { return false; }
inline bool quickDeaths(BattlescapeState *) { return false; }
inline void noteQuickFall(const SavedBattleGame *, BattleUnit *) { }
inline void clearQuickFalls() { }
inline int quickFallPhase(const BattleUnit *) { return -1; }
inline BattleUnit *quickFallOn(const SavedBattleGame *, const Tile *) { return nullptr; }
class QuickFallPose
{
public:
	explicit QuickFallPose(BattleUnit *) { }
	QuickFallPose(BattleUnit *, int) { }
};
inline void noteAirFall(const SavedBattleGame *, BattleUnit *) { }
inline void startAirFall(const BattleUnit *) { }
inline void clearAirFalls() { }
inline bool airFallHeight(const BattleUnit *, Position &, double &) { return false; }
inline bool airFallLandsOn(const SavedBattleGame *, const Tile *) { return false; }
inline void settlePileAbove(SavedBattleGame *, Tile *) { }
inline void noteBodyDrop(const SavedBattleGame *, const BattleItem *, const Tile *, const Tile *) { }
inline double bodyDropLift(const SavedBattleGame *, const BattleItem *) { return 0.0; }

#endif

}

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
