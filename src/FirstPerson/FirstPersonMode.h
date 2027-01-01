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
 * FirstPersonMode.h: the first-person mode, the controller and user interface of the 3D view
 * (its code is in the FirstPersonMode*.cpp files, one per topic).
 */
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <SDL.h>
#include "../Battlescape/Position.h"
#include "../Mod/RuleItem.h"
#include "FirstPersonSdl.h"
#include "FirstPersonChar.h"
#include "FirstPersonDamageNumbers.h"
#include "FirstPersonKillFeed.h"
#include "FirstPersonVoxelModel.h"
#include "FirstPersonVr.h"
#include "FirstPersonMapState.h"
#include "FirstPersonMinimap.h"
#include "IncomingFire.h"

namespace OpenXcom
{

class Action;
namespace Options
{
extern SDL_Keycode keyFpsIsoReach;
extern bool fpsSoldierReadiness, fpsFriendlyFireWarning;
}

namespace FirstPerson { struct PadSample; }
class Bar;
class BattleItem;
struct BattleAction;
class BattlescapeState;
class BattleUnit;
class Camera;
class Explosion;
class FirstPersonView;
struct FirstPersonEyeCamera;
struct FirstPersonHeldModel;
struct FirstPersonHeldFrame;
class FirstPersonScanner;
class FirstPersonSounds;
class FirstPersonAmbience;
class Game;
class Projectile;
struct PathfindingStep;
class InteractiveSurface;
class NumberText;
struct RuleDamageType;
class SavedBattleGame;
class Surface;
class Tile;
class VoxelUnits;
class Text;
class TextButton;
struct CommandFeed;
/// Deletes the Live command feed's state (made and known in FirstPersonModeFeed.cpp only).
struct CommandFeedDeleter
{
	void operator()(CommandFeed *feed) const;
};

/**
 * Everything the OpenXcom3D first-person mode adds to the battlescape screen:
 * the full-screen 3D view, the top bar (Iso/3D, classic HUD, inventory, one button per
 * soldier), a small info panel, the crosshair with fire modes, mouse look vs. free cursor,
 * free turning, real-time movement paid for tile by tile with the original rules, firing,
 * the alien turn seen from your soldier, and the debug "doom mode".
 * BattlescapeState owns one of these only when an active mod enables `firstPerson:`.
 *
 * The class is big, so its code is spread over one file per topic, and this declaration
 * follows the same order:
 *
 *   FirstPersonMode.cpp               creating it, the canvas and the widgets, switching views,
 *                                     the frame (think), input (handle), drawing (blit)
 *   FirstPersonModeCamera.cpp         turning and following the soldier's eye
 *   FirstPersonModeMovement.cpp       walking, doors, jumping, lifts, flying, falling, spotting
 *   FirstPersonModeShooting.cpp       weapons, fire modes, aiming, firing, the crosshair
 *   FirstPersonModeWeaponInHand.cpp   the weapon drawn in the soldier's hands
 *   FirstPersonModeHud.cpp            the top bar, the squad buttons, the info panel, the
 *                                     soldier card and the banner
 *   FirstPersonModeFeed.cpp           the Live command feed: the isometric view as a command
 *                                     post's screens
 *   FirstPersonModeSoldierStates.cpp  getting hurt, burning, going down, breaking down
 *
 * The 3D picture itself is drawn by FirstPersonView.
 */
class FirstPersonMode
{
public:
	// =====================================================================================
	// What the battlescape screen and the game call (through FirstPersonApi)
	// =====================================================================================

	/// Creates the first-person mode and adds its surfaces to the battlescape state.
	FirstPersonMode(Game *game, BattlescapeState *state);
	/// Cleans up (the surfaces belong to the state).
	~FirstPersonMode();
	/// Is the 3D view showing?
	bool isActive() const;
	/// Does the aliens' turn play in 3D (the setting "Alien turn in 3D"; never with VR mode on)?
	bool alienTurn3D() const;
	/// Switches between the isometric map and the 3D view.
	void toggleView();
	/// Per-frame update.
	void think();
	/// Each frame before the battle's own think: the Live command feed's drone held where the player left it (DYNAMIC off).
	void beforeBattleThink();
	/// Handles an event first; returns true if it was consumed.
	bool handle(Action *action);
	/// Draws the whole battlescape screen its own way: the 3D view, the game's surfaces (only its
	/// warnings and debug text while the classic HUD is hidden in 3D), and our overlays magnified
	/// from the canvas. Always returns true (the screen then blits nothing itself).
	bool blit();
	/// Should the mouse be captured for mouse look right now?
	bool wantsMouseCapture() const;
#if !SDL_VERSION_ATLEAST(2, 0, 0)
	static FirstPersonMode *controllerMode(BattlescapeState *state);
	bool deckFreeCamera() const { return _isoFree; }
	bool deckInput(const FirstPerson::PadSample &pad, const FirstPerson::PadSample &previous, Uint32 now, bool usingPad);
	void resetDeck();
	bool desktopWheel() const { return _deck.desktop; }
#endif
	/// Puts our surfaces right after the screen was resized, and remakes the 3D view at the new size.
	void resized(int widthChange, int heightChange);

	/// An FPS-style shot's next round, asked for by the game (see FirstPerson::freeAimTarget).
	static void freeAim(BattlescapeState *state, const BattleAction &action, Position &target);
	/// Where an FPS-style straight shot leaves from, asked by the game (see FirstPerson::freeAimOrigin).
	static void freeAimFrom(BattlescapeState *state, const BattleAction &action, Position &origin);
	/// Where an arcing shot or a throw leaves from, sliding round the footprint (see FirstPerson::slidingOrigin).
	/// Where a throw lands with "Throwing" Modern: the crosshair's point on the target tile's floor.
	Position throwPoint(const Position &targetTile, const Position &aimedVoxel) const;
	static void slidingOrigin(BattlescapeState *state, const BattleAction &action, const Position &from, const int shiftX[8], const int shiftY[8], Position &origin);
	/// Should this shot's bullet hits play quicker (an FPS-style shot of ours)?
	static bool fastShots(BattlescapeState *state, const BattleUnit *attacker);
	/// Do a shotgun's pellets fly beside its round (setting "Shotgun pellets in flight", the 3D view showing)?
	static bool pelletsInFlight(BattlescapeState *state);
	/// Does a chain of terrain explosions settle at once (setting "Instant chain explosions", in 3D)?
	static bool instantChains(BattlescapeState *state);
	/// Does the battle wait for a chain settled at once to ripple through (its dead falling after it)?
	static bool chainRippleHolds(BattlescapeState *state);
	/// Setting "Realistic hitboxes": are units hit by their pictures in this battle (see FirstPerson::spriteHitboxes)?
	static bool spriteHitboxes(BattlescapeState *state);
	/// The units' voxel bodies of the battle on this screen (setting "Voxel units"), or null: what a shot meets with
	/// "Realistic hitboxes" (see FirstPerson::spriteHit).
	static VoxelUnits *voxelUnits(BattlescapeState *state);
	/// Setting "Realistic hitboxes": the 3D view while it shows the battle (its pictures are the ones hit, see FirstPersonSpriteHits.cpp); null on the map.
	static const FirstPersonView *shootingView(BattlescapeState *state);
	/// Setting "Quick deaths": are deaths quick in this battle (see FirstPerson::quickDeaths)?
	static bool quickDeaths(BattlescapeState *state);
	/// Akimbo on the map (Ctrl+Shift+click on a hand's weapon): steps the soldier's two guns through firing together there.
	static bool toggleMapAkimbo(BattlescapeState *state, BattleUnit *unit);
	static bool scannerFromMenu(BattlescapeState *state, BattleUnit *unit, BattleItem *item);
	/// The motion scanner may be up over 3DIso (setting "Motion scanner" 3D + 3DIso, 3DIso on and in charge of the map).
	bool isoScannerAllowed() const;
	/// Akimbo on the map: its mini targets in both hands' boxes; undone once the guns no longer pair up.
	static void drawMapAkimbo(BattlescapeState *state, BattleUnit *unit, Surface *leftHand, Surface *rightHand);
	/// A shot fired on the map: with akimbo marked there, the other hand's gun fires along, as in 3D.
	static void mapAkimbo(BattlescapeState *state, BattleAction &action);
	/// The game's hook for a shot or throw being fired (see FirstPerson::shotKeepsFacing): VR mode, the soldier looked
	/// through: fired without the game's turn to the target first.
	static bool shotKeepsFacing(BattlescapeState *state, const BattleAction &action);
	/// A reaction shot: with the soldier's akimbo marked, the other hand's gun fires along.
	static void reactionAkimbo(BattlescapeState *state, BattleAction &action);
	/// Give the current observer a brief direction cue for a confirmed impact.
	static void incomingHit(BattlescapeState *state, const BattleUnit *target, const BattleUnit *source, bool wounded);
	/// A round or a blow struck a unit: an enemy in sight it did no harm marks the crosshair.
	static void unitStruck(BattlescapeState *state, const BattleUnit *unit, int healthBefore, int stunBefore);
	/// A shot, a blow or a blast hurt a unit (setting "Damage numbers"): its numbers to rise over it, if the squad sees it.
	static void unitDamaged(BattlescapeState *state, const BattleUnit *unit, int healthLost, int armorLost, int stunTaken, int shieldLost, int healthDealt, const RuleDamageType *type);
	/// A hit took armour off a unit: a chip or two of it flies from where it was struck (see FirstPerson::armourChipped).
	static void armourChipped(BattlescapeState *state, const BattleUnit *unit, int damage, const Position &relative, const RuleDamageType *type);
	/// A shot fired from the map at 3DIso's picture: at the point under the cursor, with "3DIso aim" Exact or Shift held (see FirstPerson::isoExactAim).
	static void isoExactAim(BattlescapeState *state, BattleAction &action);
	/// Setting "Damage numbers": draws the numbers rising over the units hit on the isometric map.
	static void drawMapDamageNumbers(BattlescapeState *state, Surface *surface, const Camera *camera);
	/// Do a shotgun's pellets and a volley's two rounds each land on their own (setting "Each pellet on its own")?
	static bool eachPellet(BattlescapeState *state);
	/// The scale a stat bar is drawn at, on the map or in 3D (setting "Stat bars").
	static double statBarScale(BattlescapeState *state, int maximum, int barWidth);
	/// A shotgun's pellet landed (see FirstPerson::pelletLanded): heard, a few to a volley, and marked in the 3D view.
	static void pelletLanded(BattlescapeState *state, const Position &at, const Position &from, int impact, const BattleItem *weapon, const BattleItem *ammo, bool heard);
	/// A round (or a thrown item) took a step (see FirstPerson::roundPassed): glass in a window's opening there breaks in the 3D view.
	static void roundPassed(BattlescapeState *state, const Position &voxel, const Position &from);
	/// A blast reached these tiles (see FirstPerson::blastReached): the glass in their windows' openings breaks in the 3D view.
	static void blastReached(BattlescapeState *state, const Position &center, const std::map<Tile*, int> &tiles);
	/// Setting "Obliteration": a unit beyond the game's overkill bursts in the 3D view (see FirstPerson::unitHitLanded).
	static void unitObliterated(BattlescapeState *state, BattleUnit *unit, const Position &relative, const RuleDamageType *type);
	/// Soft impacts leave survivors or a recoverable body and preserve the normal fall and sound.
	static void unitObliteratedSoftly(BattlescapeState *state, BattleUnit *unit, const Position &relative, const RuleDamageType *type, BattleUnit *striker, const BattleItem *weapon, bool melee);
	/// Play the fatal shot's cosmetic effect once, in the active view.
	static void fatalShotEffect(BattlescapeState *state, const BattleUnit *unit, CorpseEffect effect);
	/// Setting "Kill feed": what took a unit's health to nothing, no one's hit (see FirstPerson::noteHealthDamage), and a unit
	/// killed or knocked out (see FirstPerson::casualty), for the battle's feed (see FirstPersonKillFeed).
	static void killFeedCause(BattlescapeState *state, const BattleUnit *unit, FirstPersonKillFeed::Cause cause);
	static void killFeedCasualty(BattlescapeState *state, const BattleUnit *attacker, const BattleUnit *victim, const std::string &weapon, bool stunned, bool terrainBlast);
	/// Setting "Blood trails": a hit's blood drops thrown off a unit fly in the view showing the battle (see FirstPerson::bleedHit).
	static void bloodThrown(BattlescapeState *state, const BattleUnit *unit, const float landings[][2], int count);
	/// ...and was it seen to burst, in 3D or in 3DIso with its effects (no death cry then, see FirstPerson::deathCrySilenced)?
	static bool burstSeen(BattlescapeState *state, const BattleUnit *unit);
	/// ...a death cry the game played: one fading out in 3DIso without its effects is cut short with it (see FirstPerson::deathCryPlayed).
	static void deathCryPlayed(BattlescapeState *state, const BattleUnit *unit, int channel);
	/// Setting "Burst sound freeze": a battle sound the game played, on its channel (see FirstPerson::battleSoundPlayed).
	static void battleSoundPlayed(BattlescapeState *state, int channel);
	std::unordered_set<const BattleUnit*> _burstSeen;
	std::unordered_map<const BattleUnit*, Position> _burstMiddles; // where each unit burst, the middle of its body (voxels; see blastPlaced)
	/// Setting "Obliteration": the game put a blast's sprite on the map; a burst unit's own blast is shown where it burst (see FirstPerson::blastPlaced).
	static void blastPlaced(BattlescapeState *state, const Explosion *explosion, const BattleUnit *selfDestructed, const Position &center);
	/// Setting "Obliteration": a body on the floor a blast destroyed bursts in the 3D view (see FirstPerson::itemBlasted).
	static void itemBlasted(BattlescapeState *state, const BattleItem *item, const Position &center, const RuleDamageType *type, const BattleUnit *selfDestructed);
	/// A hit-log entry the game makes, kept for the Live command feed's hit log tab, the current turn's (see FirstPersonModeFeed.cpp).
	static void hitLogged(BattlescapeState *state, int type, int faction, const std::string &text);
	/// A soldier panics or goes berserk, asked by the game (see FirstPerson::breakdown).
	static bool breakdown(BattlescapeState *state, BattleUnit *unit);
	/// A close-quarters check knocked a shot aside, told by the game (see FirstPerson::closeQuartersDeflected).
	static void deflected(BattlescapeState *state, const BattleUnit *shooter, const Position &target);
	/// Reaction fire came at a unit, told by the game (see FirstPerson::reactionFiredAt).
	static void firedAt(BattlescapeState *state, const BattleUnit *unit);
	/// Turns the view to where a shot knocked aside goes.
	void followDeflectedShot(const BattleUnit *shooter, const Position &target);
	/// Doom IDKFA: does this unit's shot spend no ammo? Asked by the game (see FirstPerson::endlessAmmo).
	static bool endlessAmmo(BattlescapeState *state, const BattleUnit *unit);
	/// Is an action aimed from first person waiting on the map (startMapAim), whose aim a middle click would call off?
	static bool mapAimKeepsMiddle(BattlescapeState *state);
	/// Doom IDDQD: does this unit take no damage? Asked by the game (see FirstPerson::invincible).
	static bool invincible(BattlescapeState *state, const BattleUnit *unit);
	/// Doom IDCLIP: does this unit float rather than fall? Asked by the game (see FirstPerson::noclipFloats).
	static bool noclipFloats(BattlescapeState *state, const BattleUnit *unit);
	/// IDCLIP on 3DIso: handles a move straight to a map tile, through terrain.
	static bool isoNoclipMove(BattlescapeState *state, const Position &target);
	/// The map asked for: the tactical map, from the 3D view with its setting on (see FirstPerson::tacticalMap).
	static bool openTacticalMap(BattlescapeState *state);
	void showTacticalMap();
	FirstPersonMapState::Setup tacticalMapSetup(bool helmetCamera);
	/// Where the next round of an FPS-style shot goes: along the crosshair, with a spread.
	void freeAimTarget(const BattleAction &action, Position &target);

	/// A Doom real-time fuse: when it started burning (0: not yet, the grenade is still in hand),
	/// and for how long (ms). (Public so a remade screen of the same battle can take the burning
	/// fuses over, see rememberChoices.)
	struct DoomFuse { Uint32 lit, length; };

	// =====================================================================================
	// VR mode, as the OpenXR shell drives it (FirstPersonModeVr.cpp; see FirstPersonVr.h)
	// =====================================================================================

	/// Is VR mode on (the setting "VR mode": On, or with the desktop's Preview)?
	static bool vrOn();
	/// The battlescape's first-person mode the VR calls go to (the screen showing now), or null.
	static FirstPersonMode *vrCurrent();
	/// Does the 3D view show now, with VR mode on (something for vrRenderEyes to draw)?
	bool vrStereoReady() const;
	/// Is the player in the 3D view on his turn, with VR mode on (see FirstPerson::vrInThreeD)?
	bool vrInThreeD() const;
	/// The head's pose this frame, from the shell (the desktop's stand-in no longer turns it).
	void vrSetHeadPose(const FirstPerson::VrPose &head);
	/// Recentres: the soldier's facing where the head looks now, the soldier's eye where the head is now.
	void vrRecentre();
	/// Recentres on a way in the world (yaw in degrees, 0 east, 90 south): where the head looks now looks that way.
	void vrRecentreOn(double worldYawDegrees);
	/// Turns the soldier 45 degrees with the world round the player (-1 left, 1 right), at the game's turning cost.
	void vrSnapTurn(int direction);
	/// The controllers this frame, from the shell (see FirstPerson::vrSetHands).
	void vrSetHands(const FirstPerson::VrPose *rightAim, const FirstPerson::VrPose *rightGrip, const FirstPerson::VrPose *leftAim, bool leftGripHeld);
	/// The right stick's sideways push this frame, from the shell (see FirstPerson::vrSetTurnAxis).
	void vrSetTurnAxis(double axis);
	/// Draws both eyes for these views (each picture width x height), the crosshair in each at its depth, the weapon in
	/// hand in them (its space at the hand's pose, the hook; null: the head's).
	bool vrRenderEyes(const FirstPerson::VrEyeView views[2], int width, int height, FirstPerson::VrPicture pictures[2], const FirstPerson::VrPose *hand = nullptr,
		int cardSlot = -1, bool cardCheck = false);
	/// The HUD as its own picture (as the last frame left it).
	bool vrHudPicture(FirstPerson::VrPicture &picture);

private:
	// Each view's hint survives input resets and reopening the options screen.
	unsigned _deckHintsShown = 0;
	bool commandWheelOpen() const
	{
#if !SDL_VERSION_ATLEAST(2, 0, 0)
		return _deck.wheel;
#else
		return false;
#endif
	}
#if !SDL_VERSION_ATLEAST(2, 0, 0)
	// Input, wheel and hints live with this battle, never with a save file.
	struct DeckControls
	{
		bool touch = false, wheel = false, viewHeld = false, consumed = false;
		bool padWheel = false, clickHeld = false, clickPending = false;
		bool nightHeld = false;
		bool desktop = false;
		double mouseX = 0, mouseY = 0;
		std::string info, detail;
		bool mapHeld = false, mapToggled = false;
		Uint32 mapTime = 0;
		int clickSector = -1; // capture the choice before Steam sends the release events
		bool stickLatched = false, edgeReady = false;
		unsigned directions = 0; // N/E/S/W keys sent exclusively by the left pad
		int sector = -1, enabled = 0, hintView = -1, actor = -1;
		Uint32 viewTime = 0, hintTime = 0, directionRelease = 0;
		double panX = 0, panY = 0;
		std::unique_ptr<Surface> overlay;
		int cacheKey = -1;
	} _deck;
	bool deckEvent(const SDL_Event &event);
	void drawDeck(SDL_Surface *screen);
	bool wheelEvent(Action *action);
	void openWheel(BattleUnit *unit);
	int deckChoices(BattleUnit *unit, bool describe = false);
	void deckSelect(BattleUnit *unit, int sector);
#endif
	// =====================================================================================
	// The game, the screen and switching views (FirstPersonMode.cpp)
	// =====================================================================================

	Game *_game;                           // the game: mod rules, options, palette
	BattlescapeState *_state;              // the battlescape screen our surfaces are added to
	SavedBattleGame *_save;                // the battle being played
	FirstPersonView *_view = nullptr;      // the full-screen 3D view
	std::unique_ptr<VoxelUnits> _voxelUnits; // the units' voxel bodies (setting "Voxel units"), the views' and the battle's
	Surface *_bodySurface = nullptr;       // where the unit drawer draws while bodies are made for the battle (see makeVoxelBodies)
	/// Setting "Voxel units" with "Realistic hitboxes" (a shot hits the body): every unit's body made, a few a frame.
	void makeVoxelBodies(double milliseconds);
	/// The first 3D frame drawn ahead, unseen, where a battle begins (setting "Renderer": GPU): its waiting isn't at the first click.
	void primeView(BattleUnit *unit);
	/// Says on the screen that the 3D view is being prepared, before a wait where a battle begins.
	void showPreparing(int percent = -1);
	/// The card's programs built anew for settings changed since (see FirstPersonView::gpuProgramsStale), behind the
	/// "PREPARING 3D" screen when that takes a moment.
	void rebuildCardPrograms();
	bool _primeAsked = false;              // the battle's first frame has had its chance to wait for the card (see primeView)
	bool _viewPrimed = false;              // the 3D view has drawn a frame on the card: nothing is left to wait for
	FirstPersonSounds *_sounds = nullptr;  // the sounds we make ourselves (hitmarker, heartbeat, near-miss whizz...)
	FirstPersonAmbience *_ambience = nullptr; // the rain, the wind and the fires near the soldier (setting "Ambient sounds")
	bool _wants3D;                         // the player switched to 3D
	bool _entryPending = false;            // wait for the interrupted isometric step before placing the camera
	std::string _missionAtStart;           // the battle's mission type when this screen was made (another at the end: its next stage)
	bool _classicHud = false;              // original bottom HUD drawn over the 3D view
	bool _hudHidden = false;               // the 3D HUD hidden (the hide HUD key): a clear view
	bool _hudClean = false;                // and the crosshair with all round it too (the key's third step): a clean view
	bool _mouseLook = true;                // mouse turns the view (captured) instead of moving a cursor
	bool _dragLook = false;                // right button held over the view in cursor mode
	bool _zoomButtonHeld = false;          // right button held in mouse look, zooming (setting "Zoom")
	double _zoom = 1.0;                    // how much closer the view looks now: 1, gliding to ZoomFactor and back
	Surface *_scopeCross = nullptr;        // zoomed in: a thin blue cross through the reticle, across the view
	Text *_txtScoping = nullptr;           // zoomed in: "SCOPING 2.6x", blue, at the right
	bool _mouseWasCaptured = false;        // capture state seen last frame
	Uint32 _ignoreMotionUntil = 0;         // the cursor's jump to the window centre after grabbing isn't a look
	Uint32 _lastFrameTick = 0;             // when think() last ran (SDL ticks, ms)
	int _warningY;                         // where the game's warnings sit with the classic HUD (back there when leaving 3D)
	int _gameLineX;                        // where the game's own line (debug, Bug Hunt) starts at the top left (screen pixels)
	BattleUnit *_lastPlayerUnit = nullptr; // the last soldier the player had (the view stays with them in the alien turn)
	bool _musicTense = false;              // the combat track is playing
	bool _flashlightOn = true;             // the flashlight switched on with its key (the suit light is the game's)
	Uint32 _lastEnemySeen = 0;             // when an alien was last in sight (the combat music stops 8 s later)
	int _pausedCheats = 0;                 // the cheats the doom mode key switched off, to switch back on (bits: 1 doom mode, 2 IDKFA, 4 IDDQD, 8 IDCLIP)
	bool _idclipWas = false;               // Doom IDCLIP was on last frame (switched off, the soldiers in the air fall: see applyNoclipEnd)

	/// Makes the full-screen 3D view, right above the isometric map it replaces.
	void createView();
	/// Makes the crosshair, the fire mode and shot texts beside it, and the banner.
	void createCrosshairAndBanner();
	/// Makes the grav lift arrows and their LIFT PLATFORM label.
	void createLiftArrows();
	/// Makes the compass at the top right (setting "Compass").
	void createCompass();
	/// Makes the motion scanner's round screen at the bottom middle (shown while it's held up).
	void createScannerPanel();
	/// Makes the top bar's buttons: 3D, HUD, INV, previous / next soldier, the suit's buttons, END.
	void createTopBar();
	/// Makes the info panel, bottom left: name, weapon, status, the four stats.
	void createInfoPanel();
	/// Makes the soldier card shown over a squad button, with its live helmet-camera view.
	void createSoldierCard();
	/// A live feed's red dot (the soldier cam's, the map camera's), added hidden.
	Surface *makeLiveDot();
	/// Makes the soldier cam (a soldier's card's camera, enlarged with a right click), hidden.
	void createSoldierCam();
	/// Makes the soldier cam's picture (a second small 3D view) and frame at the canvas's size.
	void makeSoldierCamView();
	/// Makes the map camera's picture and frame at a size of the setting "Map camera" (1 small .. 3 large).
	void makeMapCamera(int size);
	Surface *cameraFrame(int pictureWidth, int pictureHeight);
	/// Puts a surface in another's place in the screen's lists (drawing, and deleting at its end).
	void replaceStateSurface(Surface *oldSurface, Surface *newSurface);
	/// Draws a soldier's rank into an icon beside their name; true if there is one to show.
	bool drawRankIcon(Surface *icon, const BattleUnit *unit);
	/// The game's battlescape rank badge averaged down to the rank icon's size (made once).
	Surface *smallRankBadge(int sprite);
	/// Puts a remade surface of ours in the old one's place among the state's surfaces (or adds it the first time).
	void putSurfaceInPlace(Surface *oldSurface, Surface *newSurface);
	/// The colours of our panels and cards: the mod's, or black with a grey border.
	void panelColors(Uint8 &background, Uint8 &border) const;
	/// Says which screen corner each of our surfaces keeps to when the screen is resized.
	void setResizeAnchors();
	/// Selects the next soldier when the one the camera was with is gone; returns the selected unit.
	BattleUnit *selectNextSoldierIfGone(bool playerTurn);
	/// Keeps track of the soldier the view stays with during the alien turn.
	void updateLastPlayerUnit(bool playerTurn, BattleUnit *selected);
	/// Shows or hides the 3D view in place of the isometric map.
	void setActive(bool active);
	/// Notes which squad button and lift arrow the free cursor is over.
	void trackHover(Action *action);
	/// Handles a key: the view toggle anywhere, our own keys in 3D. True if it was ours.
	bool handleKey(Action *action, bool active);
	/// Handles the mouse in mouse look: turning, firing, cancelling, the fire mode wheel.
	bool handleMouseLook(Action *action);
	/// Handles the mouse with a free cursor: our buttons, lift arrows, enemy buttons, clicks on the view.
	bool handleFreeCursor(Action *action, bool active);
	/// Notes the player's choices (3D, classic HUD, the flashlight, sprinting and en passant, what
	/// the cheats and akimbo keys switch back on, the burning fuses) for a remade screen of the same battle.
	void rememberChoices() const;
	/// Shows or hides the original bottom HUD over the 3D view.
	void setClassicHud(bool on);
	/// Hides or shows the 3D HUD (the hide HUD key).
	void toggleHud();
	/// Switches the flashlight on or off (its key).
	void toggleFlashlight();
	/// Is the 3D HUD hidden right now (in the 3D view, with the hide HUD key)?
	bool hudHidden() const;
	/// Is the view clean right now: the HUD hidden, and the crosshair with all round it too (the hide HUD key's third step)?
	bool hudClean() const;
	/// Switches between mouse look (captured mouse) and a free cursor.
	void setMouseLook(bool on);
	/// Can the player act right now (their turn, nothing else going on)?
	bool canAct() const;
	/// Is doom mode on, by itself or with one of its extras (IDKFA, IDDQD, IDCLIP)?
	static bool doomModeOn();
	/// The doom mode key: all the cheats off, or back on as they were.
	void toggleCheats();
	/// The cheats that are on, as the info panel tags them ("DOOM MODE", "IDDQD IDKFA IDCLIP").
	std::string cheatTag() const;
	/// The modifier bits of the lean key while it's held as one (Shift, Ctrl or Alt; setting "Lean"), else none.
	SDL_Keymod leanModifierHeld() const;
	/// Is a Ctrl or Alt held that is the game's (a shortcut), not the lean key?
	bool gameModifierHeld() const;
	/// Does the player's time unit reserve leave enough for a move, as the game's own walk checks it?
	bool reserveAllows(BattleUnit *unit, int timeUnits, int energy) const;
	/// Doom mode (debug): refills the soldier's time units and energy (and ammo, with IDKFA).
	void applyDoomMode(BattleUnit *unit);
	/// Applies the selected soldier's Doom cheats and updates the classic HUD in 3D or 3DIso.
	void updateDoomCheats(BattleUnit *unit, Uint32 now);
	/// Doom IDDQD: keeps X-COM's units at full morale.
	void applyGodMode();
	/// Doom IDCLIP: does this soldier walk and float through anything in 3D right now?
	bool noclipOn(const BattleUnit *unit) const;
	/// Doom IDCLIP: is there room for a unit at a place (every tile it would stand on is on the map and free of other units)?
	bool noclipRoom(const BattleUnit *unit, const Position &target) const;
	/// Doom IDCLIP: moves the soldier straight to a tile, through whatever is in the way.
	bool noclipMove(BattleUnit *unit, const Position &target, bool across);
	/// Doom IDCLIP: leaves out of the picture the parts the eye is inside.
	void updateNoclipView(BattleUnit *unit);
	/// Doom IDCLIP switched off: X-COM's units left in the air fall.
	void applyNoclipEnd();
	/// In 3D, while a shot flies or something goes off (and a moment after), lets the battle's timer catch up on missed steps.
	void catchUp();
	Uint32 _catchUpUntil = 0; // the timer may catch up until then (see catchUp)
	/// Doom mode: sets off the grenades whose real-time fuse has burnt down.
	void updateDoomFuses(Uint32 now);
	/// Plays the tense combat track while aliens are in sight.
	void updateMusic(Uint32 now);

	// ---- our surfaces: laid out on a canvas, magnified on big screens ----

	int _uiScale = 1;                          // big screens: our overlays are laid out on a canvas of (its target / _uiScale) and drawn magnified
	int _targetWidth = 0, _targetHeight = 0;   // what the canvas is magnified onto: the game's screen, or the display's picture area (see canvasTarget)
	bool _canvasOnDisplay = false;             // onto the display: 3D shows at the display's size, and the HUD at a scale of its own there
	Surface *_canvas = nullptr;                // our overlays are drawn here, then magnified (none at scale 1 on the game's screen)
	std::vector<Uint32> _truePicture;          // ... and its pixels in full colour (0xFFRRGGBB; 0: the palette's), setting "True colour"
	Surface *_composed = nullptr;              // with the canvas on the display: the view with the overlays over it, the picture laid into the display
	SDL_Color _canvasPalette[256];             // the palette the canvas was given
	std::vector<Uint8> _magnifyRow;            // a canvas row widened for the screen
	std::unordered_set<Surface*> _ownSurfaces; // all our surfaces, for blitting without the classic HUD
	std::unordered_set<Surface*> _topBarSurfaces; // the top bar's (buttons, squad icons), left out while the 3D HUD is hidden
	enum Anchor { TOP_LEFT, TOP_CENTER, TOP_RIGHT, CENTER, BOTTOM_LEFT, RIGHT_CENTER };
	std::unordered_map<Surface*, Anchor> _anchors; // which screen corner each of ours keeps to on a resize
	std::vector<Text*> _textShadows;               // dark copies behind our texts, so they read over the world
	std::vector<NumberText*> _numberTextShadows;   // the same for the numbers

	/// How many times bigger our overlays are drawn on a screen of this size.
	static int uiScaleFor(int width, int height);
	/// The canvas's width: its target's divided by the UI scale.
	int canvasWidth() const;
	/// The canvas's height: its target's divided by the UI scale.
	int canvasHeight() const;
	/// What the canvas is magnified onto now, and its size: the game's screen (false) or the display (true).
	bool canvasTarget(int &width, int &height) const;
	/// The same with 3D showing or not, whichever shows now.
	bool canvasTargetWhen(bool active, int &width, int &height) const;
	/// Lays the overlays out again if the canvas's target or scale is no longer what they were laid out for.
	void relayoutIfNeeded();
	/// Lays the overlays out for the canvas as it should be now.
	void relayout();
	/// A point of the game's screen (the mouse, the game's surfaces) as the canvas's, across and down.
	double toCanvasX(double screenX) const;
	double toCanvasY(double screenY) const;
	/// A length on the canvas in the game's screen's pixels, across and down.
	int toScreenX(int canvasX) const;
	int toScreenY(int canvasY) const;
	/// The size the 3D view should have now, by the setting "3D resolution": the canvas's, the battlescape's or the display's.
	void wantedViewSize(int &width, int &height) const;
	/// Whether the view is the display's own size, shown past the game's screen (see FirstPerson::presentView).
	bool viewAtDisplaySize() const;
	/// About how many of the view's pixels a canvas pixel spans (1 or more): for its markers' and icons' size.
	int viewScale() const;
	/// The view's pixel at the middle of a canvas pixel, across and down: where the mode points into the view.
	int viewPixelX(int canvasPixel) const;
	int viewPixelY(int canvasPixel) const;
	/// How far the aim's ray goes from the middle of the view's pixel, so it passes through the crosshair's exact middle.
	double aimPixelShift() const;
	/// The canvas pixel a pixel of the view lies in, across and down.
	int canvasPixelX(int viewPixel) const;
	int canvasPixelY(int viewPixel) const;
	/// Makes the 3D view again when its size isn't what the canvas and the setting "Full resolution" ask for.
	void remakeViewIfResized();
	/// Makes the canvas our overlays are drawn on before being magnified.
	void makeCanvas();
	/// Moves our overlays for a canvas that grew by (dX, dY), each keeping to its corner.
	void shiftAnchored(int widthChange, int heightChange);
	/// Lets a button see a mouse event in canvas coordinates.
	void handleOnCanvas(TextButton *button, Action *action);
	/// Copies a canvas-sized surface (the canvas, or the 3D view) onto the screen, magnified by the UI scale.
	void magnify(SDL_Surface *screen, SDL_Surface *source, bool transparent);
	/// Where the game's warnings go in 3D: just above the info panel.
	int warningY() const;
	/// Adds a small button in the style of the original UI.
	TextButton *makeButton(int x, int width, const std::string &label);
	/// How wide a button must be for this label.
	int labelWidth(const std::string &label) const;
	/// Adds a text with a dark shadow behind it, so it reads over the 3D view.
	Text *addText(int width, int height, int x, int y, const std::string &id, const std::string &category);
	/// Adds a number (like the original HUD's stats) with a dark shadow.
	NumberText *addNumber(int x, int y, const std::string &id);
	/// Copies every text's content and visibility onto its shadow.
	void syncShadows();

	// =====================================================================================
	// The camera (FirstPersonModeCamera.cpp)
	// =====================================================================================

	BattleUnit *_trackedUnit = nullptr;               // the unit the camera is with
	Position _trackedTile;                            // tile the camera is in (already the destination while a step is being walked)
	double _eyeX = 0.0, _eyeY = 0.0, _eyeZ = 0.0;     // the camera's eye, in voxels
	double _headBobPhase = 0.0, _headBobAmount = 0.0; // head bob while walking (an option): where in the stride, and how strong
	// up or down a level where the soldier stands (a lift, flying): the eye glides there
	Uint32 _rideStart = 0;
	Uint32 _rideTime = 0;                  // how long this glide takes
	double _rideFrom = 0.0, _rideTo = 0.0; // eye heights; _rideTo is the estimate until the unit is up
	int _rideLevel = 0;                    // the level the ride started from
	bool _rideVertical = false;            // a vertical move (lift, flying) seen last frame
	// a fall (not a lift, a ladder or flight): the eye drops as by gravity
	Uint32 _fallStart = 0;                 // when it began (0: not falling)
	double _fallEyeFrom = 0.0;             // the eye's height then
	Uint32 _landedAt = 0;                  // when the last fall landed (the view dips, see landingDip)
	/// How long going up or down a level takes (a lift, a ladder, flying, a fall), by the walk speed setting (see RideTiles).
	Uint32 rideTime() const;
	/// Is the game making this unit fall (a step into the air, the floor gone under it)?
	bool isFalling(BattleUnit *unit) const;
	/// How far the view dips just after a fall has landed, in voxels.
	double landingDip() const;

	/// Turns the view by a mouse movement.
	void turnByMouse(int mouseDeltaX, int mouseDeltaY);
	/// Eases the zoom in while the zoom key or the right button is held, and back out.
	void updateZoom(double elapsedSeconds);
	/// The field of view the 3D view shows now, in degrees: the setting's, narrowed by the zoom.
	double fieldOfViewNow() const;
	/// Turns the view with the scroll keys.
	void turnWithKeys(double elapsedSeconds);
	/// In the enemy's turn: the view stays within the head's turn of the soldier's facing (setting).
	void holdViewToFacing(BattleUnit *unit);
	/// While the feed's ISO has the keys: the view turns with the soldier (the game's own turns), not the other way round.
	void viewFollowsFacing(BattleUnit *unit);
	/// Turns the soldier to face where the camera looks (free, or by the rules).
	void faceLookDirection(BattleUnit *unit);
	/// Turns the soldier to face a way at once, for free (a tank's turret alone, with its switch on).
	void faceFreely(BattleUnit *unit, int direction, bool turret);
	double _snapTurnDegrees = 0.0;          // a turn key's 45 degrees still to turn (negative: to the left)
	bool _snapTurnFacing = false;           // a turn key was pressed: once the view has turned, the soldier faces where it looks
	double _snapPitchDegrees = 0.0;         // a level look (the classic HUD's map level buttons) still to tilt (positive: up)
	const BattleUnit *_lookAtOnSwitch = nullptr; // a unit the next soldier looked through turns to look at (an enemy button's right click, the aliens' turn cameras)
	bool _mapShowsAllLayers = false;        // the map's multi-level view, to tell when it's switched in 3D
	Uint32 _turnRefusedWarned = 0;          // when "not enough time units" was last said for a turn

	// ---- the compass (setting "Compass"), top right: where you look, the soldier's facing and,
	// turning by the rules, the head's free turn and when looking further will cost time units ----

	Surface *_compass = nullptr;                 // the dial
	Surface *_scannerPanel = nullptr;            // the motion scanner's round screen, held up at the bottom middle (see updateScanner)
	FirstPersonScanner *_scanner = nullptr;      // the motion scanner held up (or put away), and its art, ring and blips
	Position _scannerFrom;                       // where it was used, and in which turn (setting "Live motion scanner"
	int _scannerTurn = 0;                        //   off: one look from there, see updateScanner)
	Uint8 _scannerRimColor = 0;                  // the round screen's rim
	Uint8 _scannerDismissButton = 0;             // consume its release after the panel is gone
	Surface *_climbArrows = nullptr;             // beside it, the ways W may climb, the one it takes now lit (see updateClimbArrows)
	int _climbArrowsShown = -1;                  // what they show: up 1, down 2, lit (1 up, 2 down) times 4; -1 not drawn yet
	Text *_compassLetters[4] = {};               // N, E, S, W, going round as the view turns
	Text *_txtCompassTurn = nullptr;             // under it near the head's limit: "TURN 1 TU", or "NO TU"; or a shot's turn: "SHOT +2 TU"
	int _compassDrawn[6] = { -1000, -1, -1, -1, -1, -1 }; // what the dial shows: the view's bearing (degrees), the facing, the warning, the shot's facing, the shot's turn warning, the turn's cost on the line (0: not shown)

	Text *_compassCosts[8] = {};                 // round it, what a step each way costs (setting "Compass: step costs"), going round with the dial
	Text *_climbCosts[2] = {};                   // left of the climb arrows, what a level up and a level down cost
	int _compassCostsShown[10];                  // what those ten show: the time units times ToneCount plus the tone (see StepTone); -1 nothing
	bool _compassCostsPlaced = false;            // the compass is laid out with room for them (see placeCompass)

	/// How a step's cost is written round the compass: plain, a sidestep, onto dear ground, onto very dear ground, or more than the soldier can pay.
	enum StepTone { TONE_PLAIN, TONE_SIDESTEP, TONE_DEAR, TONE_VERY_DEAR, TONE_CANT_PAY, ToneCount };
	/// Puts the compass and what goes with it where they belong, with or without the room for the steps' costs.
	void placeCompass();
	/// Shows what a step each way, and a level up or down, would cost (setting "Compass: step costs").
	void updateCompassCosts(BattleUnit *unit, bool playerTurn, int viewBearing);
	/// What the soldier pays in time units for one of those moves, and how it's written; false where the move can't be made.
	bool moveCostShown(BattleUnit *unit, int direction, int &time, StepTone &tone);
	/// What a step would cost the soldier over plain, level ground, to tell dear ground by.
	int plainStepTime(BattleUnit *unit, const Position &start, int direction, const Position &end, bool sidestep, bool run) const;
	/// Shows the compass, redrawn when what it shows changes.
	void updateCompass(BattleUnit *unit, bool playerTurn);
	/// Draws the dial for a view bearing (degrees, 0 north, clockwise), a facing (0..7), a warning (0 none, 1 near the limit, 2 no time units to turn) and the facing a shot will turn to (-1 none).
	void drawCompass(int viewBearing, int facing, int warning, int shotFacing);
	/// The time units the turn before a shot, throw or melee blow at what's under the crosshair will cost, and the facing it turns to.
	int shotTurnCost(BattleUnit *unit, int &direction, bool &affordable, bool *melee = nullptr) const;
	/// Turns the view towards the n-th visible enemy.
	void lookAtEnemy(int enemyIndex);
	/// Turns the view towards a unit's chest.
	void lookAtUnit(const BattleUnit *target);
	/// Turns the view to a unit, gliding there as a snap turn does.
	void glideToLookAt(const BattleUnit *target);
	/// The point on a unit the view looks at (its chest), in voxels; false for a unit off the map.
	bool chestPoint(const BattleUnit *target, double point[3]) const;
	/// Switches to the soldier who sees the n-th visible enemy with the most time units left, looking at it.
	void lookFromBestSpotter(int enemyIndex);
	/// Turns the view back to where the soldier faces, level (the classic HUD's centre button and key).
	void lookStraightAhead(const BattleUnit *unit);
	/// Tilts the view towards the level above (1) or below (-1) (the classic HUD's map level buttons).
	void lookLevelUpDown(int direction);
	/// The classic HUD's buttons that act on the isometric map, translated to the 3D view.
	bool classicHudButton(const InteractiveSurface *button, Action *action);
	/// Tells, in 3D, that the map's multi-level view was switched (it only changes the map).
	void watchMapLayers();
	/// Keeps the camera with the soldier: steps, moves, eye height, rides up and down.
	void updateCamera(BattleUnit *unit, bool canMove, double elapsedSeconds);
	/// Puts the camera in the middle of the unit's tile, at eye height.
	void snapToTile(BattleUnit *unit);
	/// The camera's eye height for a unit, in voxels.
	double eyeHeight(const BattleUnit *unit) const;

	// ---- leaning out (setting "Lean"): the lean keys held move the eye to the side, the view tilting with "Tilt" ----

	double _lean = 0.0;                     // how far into a lean: -1 all the way left .. 1 right, following the keys over LeanTime
	double _leanOffset = 0.0;               // the eye's offset to the side, in voxels (positive: right), stopped short of walls
	double _leanShift[2] = {};              // the same as a move on the map (x east, y south), in voxels

	/// Leans the eye out while a lean key is held, and works out where it goes.
	void updateLean(BattleUnit *unit, bool canLean, double elapsedSeconds, double &dropBy);
	/// How far the eye can go to one side before a wall or a unit in sight, up to the lean's reach.
	double leanRoom(BattleUnit *unit, double sideX, double sideY) const;
	/// Keeps the eye out of anything solid: to the nearest free voxel in the unit's footprint, ahead first.
	void clearEye(BattleUnit *unit, double eye[3], double yawRadians) const;
	/// Straightens up at once: no lean, no tilt.
	void endLean();
	/// Whether the soldier leans out far enough for a shot to start from that side.
	bool leaningOut() const;

	// =====================================================================================
	// Moving: walking, doors, jumping, lifts, flying, falling (FirstPersonModeMovement.cpp)
	// =====================================================================================

	// ---- walking ----

	double _velocityX = 0.0, _velocityY = 0.0; // walking momentum, voxels per second
	bool _stepPending = false;                 // a step was handed to the game's walking state and is being walked
	unsigned _mouseReleasesSeen = 0;           // the game's mouse releases known (see think: one since means another screen was on top)
	// Setting "Sidesteps face the view" (see sidestepFacingFor): a step waiting for the soldier's turn to the facing it
	// is walked with (the turn is the game's own, and may stop at a new enemy), and the facing a step back left
	// the soldier side-on with, which the view may look past the head's limit of while it looks the same way.
	BattleUnit *_facingStepUnit = nullptr;
	Position _facingStepFrom;
	Uint32 _facingStepSince = 0;
	BattleUnit *_sideOnUnit = nullptr;
	int _sideOnFacing = -1, _sideOnView = -1;
	// The weapon in hand's shade, steadied (see updateWeaponInHand): whose it is, the eye's light followed, the shade shown, when last.
	const BattleUnit *_weaponLightUnit = nullptr;
	float _weaponLight = -1.0f;
	int _weaponShade = 0;
	Uint32 _weaponLightTick = 0;
	int _sidestepFacing = -1;                  // the facing a soldier sidestepping keeps (the game's strafe), while the step is walked; -1 none
	Position _stepFrom;                        // the tile that step started from
	// Two straight steps round a corner cost what the one diagonal step costs (see cornerDiscount): the last straight
	// step walked (from, to, its price; none: _cornerOpen false), and what the step now walked was given for it.
	bool _cornerOpen = false;
	const BattleUnit *_cornerUnit = nullptr;
	Position _cornerFrom, _cornerVia;
	int _cornerTime = 0, _cornerEnergy = 0, _cornerTurn = 0;
	int _grantedTime = 0, _grantedEnergy = 0;
	const BattleUnit *_hiddenBlockUnit = nullptr;  // a step the game refused for a unit not in sight: whose step,
	Position _hiddenBlockFrom;                 // ... from which tile,
	int _hiddenBlockDirection = -1;            // ... and which way (-1: none); held back while that unit stands there (see stepAllowed)
	int _stepAllowedCache[8];                  // per frame: -1 unknown, 0 blocked, 1 allowed, 2 blocked for an unsafe landing (see landingSafe)
	// Last drop warning. Directions 0..7 identify a ledge, DIR_DOWN a midair flight cutoff.
	// An ordinary step needs a release before the next push can confirm it.
	Position _unsafeFrom;
	int _unsafeDirection = -1;
	Uint32 _unsafeWarnedAt = 0;
	bool _unsafeReleased = false, _unsafeConfirmed = false;
	double _footstepDistance = 0.0;            // voxels walked since the last footstep
	int _footstepPhase = 0;                    // which foot is next

	/// Real-time movement with the movement keys, paying for each tile entered by the rules.
	void updateMovement(BattleUnit *unit, bool canMove, double elapsedSeconds);
	/// Whether a unit the player doesn't see stands where a unit would step to.
	bool hiddenUnitOn(const BattleUnit *unit, const Position &destination) const;
	/// Could the unit step into the neighbouring tile in this direction now, by the rules?
	bool stepAllowed(BattleUnit *unit, int stepX, int stepY);
	/// What the game charges for one step from a tile, walked as commitStep walks it (a sidestep, a run or a walk).
	PathfindingStep stepPrice(BattleUnit *unit, const Position &start, int direction, bool *sidestep = nullptr) const;
	/// What a straight step is cheaper by when it and the last one make a diagonal the soldier could have walked.
	void cornerDiscount(BattleUnit *unit, const Position &start, int direction, const PathfindingStep &price, int &time, int &energy) const;
	/// Hands one step to the game's walking state; false if it couldn't start.
	bool commitStep(BattleUnit *unit, int stepX, int stepY);
	/// Keeps a coordinate inside a tile, away from its edges.
	double clampInsideTile(int tileCoordinate, double voxelCoordinate, int sizeOffset) const;
	/// Plays footstep sounds as the camera walks.
	void playFootsteps(BattleUnit *unit, double distance);

	// ---- doors and diagonal gaps: steps that move the camera on their own ----

	bool _guidedStep = false;        // the pending step moves the camera on its own: through a door or a diagonal gap
	bool _guidedStepDoor = false;    // it goes through a door: wait for it to open first
	int _guidedStepDirection[2] = {}; // the step's direction (x, y: -1, 0 or 1)
	Uint32 _guidedStepStart = 0;     // when the step started (the camera waiting at the door)

	/// Is there a closed door between the camera's tile and the next one this way?
	bool closedDoorTowards(int stepX, int stepY, int z) const;
	/// Pushing into a corner whose diagonal step is open but both sides blocked: takes that step.
	bool stepThroughDiagonalGap(BattleUnit *unit, double newEyeX, double newEyeY, double wantedVelocityX, double wantedVelocityY, bool sidesMayBeOpen);
	/// Walks the camera through a guided step (after a door has opened).
	bool walkGuidedStep(BattleUnit *unit, double &newEyeX, double &newEyeY, double elapsedSeconds);
	/// Opens the door the player points at (or the nearest one in view) within the soldier's reach, without walking through it.
	void openDoor(BattleUnit *unit);
	/// The facing that opens the door the player points at, or else the closed one within reach nearest the view; -1 for none.
	int doorWithinReach(BattleUnit *unit, bool pointedAtOnly = false);
	/// Opens the door once the paid turn towards it (turning by the rules) is done.
	void openDoorAfterTurn(BattleUnit *unit);
	/// The game's turn on the spot that opens the door the soldier faces, at its usual cost.
	void openDoorAhead(BattleUnit *unit);
	BattleUnit *_doorAfterTurnUnit = nullptr; // turning by the rules towards a door: the soldier turning
	int _doorAfterTurn = -1;                  // and the facing to open the door from (-1: no door waits)

	// ---- jumping: a free hop of the camera; into a low obstacle, a vault over it (the step is
	// walked by the rules, the pathfinding letting that obstacle through) ----

	Uint32 _jumpStart = 0;                       // 0: on the ground
	Uint32 _jumpTime = 0;                        // how long this jump lasts, ms
	double _jumpHeight = 0.0;                    // voxels at the top
	bool _vaulting = false;                      // the camera glides over the obstacle
	int _vaultCharge = 0;                        // the jump's own time units, charged once the soldier is over (see tryVault, glideOverObstacle)
	BattleUnit *_vaultUnit = nullptr;            // whose
	double _vaultFrom[2] = {}, _vaultTo[2] = {}; // where the glide over the obstacle starts and lands (x, y in voxels)

	/// Jumps, or vaults over a low obstacle straight ahead.
	void jump(BattleUnit *unit);
	/// Vaults over a low obstacle straight ahead, if there is one.
	bool tryVault(BattleUnit *unit, int stepX, int stepY);
	/// The emergency climb (its key): out of a pit, up a ledge or over a fence straight ahead.
	void emergencyClimb(BattleUnit *unit);
	/// What the emergency climb costs a unit, in time units.
	int climbTimeUnits(const BattleUnit *unit) const;
	/// Is this tile part something a soldier can climb over (see emergencyClimb)?
	bool isClimbable(const Tile *tile, int part, bool openSky) const;
	/// Is this tile part low enough to jump over?
	bool isLowObstacle(const Tile *tile, int part) const;
	/// Moves the camera over the obstacle during a vault.
	bool glideOverObstacle(BattleUnit *unit, double &newEyeX, double &newEyeY);
	/// How high the jump has lifted the eye just now.
	double currentJumpHeight(BattleUnit *unit);
	/// Ends a vault: the pathfinding goes back to the rules, the camera to the keys.
	void endVault();

	// ---- lifts: a grav lift (or ladder) under the soldier shows purple arrows up and down with
	// LIFT PLATFORM between them; a click (free cursor) or the up/down keys ride it ----

	Surface *_liftUp = nullptr, *_liftDown = nullptr; // the up and down arrows
	Text *_txtLift = nullptr, *_txtLiftKeys = nullptr; // "LIFT PLATFORM", and the keys that ride it
	int _liftArrowHovered = 0;  // 1 over the up arrow, -1 over the down arrow
	int _liftKeysShownFor = -1; // which arrows the keys line was written for (bit 1 up, bit 2 down)
	Uint32 _climbRetryAt = 0;   // a climb with W the game refused (time units, say): tried again from then (SDL ticks), not every frame

	/// Shows the lift arrows while the soldier stands on a grav lift.
	void updateLift(BattleUnit *unit, Uint32 now);
	/// Which ways a grav lift or a ladder takes the soldier from here.
	void liftWays(BattleUnit *unit, bool &up, bool &down) const;
	/// Which ways W and S may climb from here: a lift's or a ladder's, or a flyer's with flight on.
	void climbWays(BattleUnit *unit, bool &up, bool &down) const;
	/// The climb arrows beside the compass: the ways W may climb, the one it takes now lit.
	void updateClimbArrows(BattleUnit *unit);
	/// W and S looking up or down on a lift or a ladder: climbs; true if that took the push.
	bool updateClimb(BattleUnit *unit, double forward);
	/// Draws a pulsing purple lift arrow, up or down.
	void drawLiftArrow(Surface *surface, bool up, bool hover, Uint32 now);
	/// Which lift arrow is at this canvas point: 1 up, -1 down, 0 none.
	int liftArrowAt(double x, double y) const;

	// ---- flying and falling ----

	bool _landing = false;                              // flight switched off in the air, ready to descend
	const BattleUnit *_landingUnit = nullptr;           // the soldier landing (also while interrupted: another soldier looked through)
	int _landingResumeTurn = 0;                         // held up (blocked, out of time units): the landing goes on from this turn
	bool _landAfterStep = false;                        // flight off, stepping off a ramp's edge: land once there
	int _fallFromZ = -1;                                // a step off a ledge: the level it was taken from (the game's fall is started for it)
	BattleUnit *_dropUnit = nullptr;                    // flyer subject to gravity until it lands (see startDrop)
	struct Fall { int from, at; };                      // a fall watched: the level the faller went into the air at, the level they are at
	std::map<const BattleUnit *, Fall> _falls;          // every fall of ours under way, in either view (see watchFalls)

	/// Can this unit fly (or swim) at all?
	bool canFly(const BattleUnit *unit) const;
	/// Is flight switched on for this soldier?
	bool flightOn(const BattleUnit *unit) const;
	/// Switches flight on or off.
	void toggleFlight(BattleUnit *unit);
	/// Switches a tank's turret-only turning on or off (the TURRET button).
	void toggleTurret(BattleUnit *unit);
	/// Does turning the view turn only this unit's turret?
	bool turretTurning(const BattleUnit *unit) const;
	/// May a walker go up or down a level from here (a lift ride, a ladder)?
	bool walkerMayMoveUpDown(const Position &position, int direction) const;
	/// Goes up or down a level: by grav lift or ladder, or flying (the up and down keys also switch flight on and off).
	void moveUpDown(BattleUnit *unit, int direction, Action *action, bool upDownKey = false);
	/// Flight each frame: its cost, and coming down after it's switched off in the air.
	void updateFlight(BattleUnit *unit);
	/// Hurts the soldier for a fall of some levels.
	void fallDamage(BattleUnit *unit, int levels);
	/// Every fall of ours, in either view: hurts the faller on landing; on the map and in 3DIso the camera follows them down.
	void watchFalls();
	/// Setting "Fall when flight stops": a flyer in the air with its flight off falls, as a step off a ledge does.
	void startDrop(BattleUnit *unit);
public:
	/// ... and is this the flyer falling (see FirstPerson::fallsWithFlightOff)?
	static bool fallsWithFlightOff(BattlescapeState *state, const BattleUnit *unit);
private:

	// ---- spotting a new enemy stops the walk, like it interrupts a move on the isometric map ----

	BattleUnit *_spottingUnit = nullptr; // the unit whose enemies in sight we count
	size_t _enemiesSpottedCount = 0;     // how many it had in sight last frame
	bool _movementHeld = false;          // until the movement keys are let go

	// ---- tile by tile (setting "Movement": Tiles): a key press walks one tile ----

	bool _tileMove = false;              // a move to the next tile is under way
	bool _tileMoveQuick = false;         // it's a numpad move: almost at once
	Position _tileMoveTarget;            // the tile it goes to (x, y)
	int _numpadMove[2] = {};             // a numpad key pressed for a move: forward (1, -1), right (1, -1); both 0 for none
	Uint32 _numpadPressAt = 0;           // when it was pressed (a second key within NumpadComboWait joins it: a diagonal)
	Uint32 _tileMoveKeysSince = 0;       // when the movement keys were pressed (a moment's wait catches a second key, for a diagonal)
	double _tileMoveClosest = 0.0;       // the closest the camera has come to the target's middle, voxels
	Uint32 _tileMoveProgressAt = 0;      // when it last came closer
	bool _tileMoveHeldOn = false;        // W, A, S or D held without a break since the last move started (walks on, but not through a closed door)
	bool _keysHeldThroughAction = false; // move keys held while the game was busy with something else (a shot): no move until let go
	Uint32 _vrStepNextAt = 0;            // VR mode: the next tile move (a quick step) starts then at the soonest: steps keep the walking pace

	/// The movement keys' push: forward (1) or back (-1), right (1) or left (-1).
	void movementKeys(double &forward, double &strafe) const;
	/// The numpad's push for a move (8 ahead, 2 back, 4 left, 6 right), held right now.
	void numpadKeys(int &forward, int &strafe) const;
	/// Tile moves: the velocity that walks the camera to the next tile's middle; starts and ends the moves.
	bool tileMoveVelocity(BattleUnit *unit, double forward, double strafe, bool canMove, double walkSpeed, double elapsedSeconds, double &velocityX, double &velocityY);
	Uint32 _spottedUntil = 0;             // "enemy spotted" banner
	Uint32 _enemySeenUntil = 0;           // HIDDEN MOVEMENT held off a moment after an enemy was in sight (see updateBanner)

	/// Stops the walk when a new enemy comes into view (not en passant, not sprinting).
	void checkSpotted(BattleUnit *unit, bool playerTurn);
	/// Stops the walk when the soldier is shot at (reaction fire), whatever the way of walking.
	void stopWalkUnderFire(const BattleUnit *unit);

	// ---- two ways of walking, each switched on and off with its key: sprinting (the game's
	// run, at a faster pace) and en passant (walking on past enemies coming into sight, as Shift
	// does on the map; sprinting does too); each shows a line under the compass while on ----

	bool _sprintOn = false;              // sprinting switched on (key "Sprint")
	bool _sprintStepRan = true;          // the last step was a run (false once a run couldn't be paid for: walking pace then)
	bool _enPassantOn = false;           // en passant switched on (key "En passant")
	Text *_txtSprint = nullptr;          // "SPRINT" under the compass while sprinting is on
	Text *_txtEnPassant = nullptr;       // "EN PASSANT" under that while en passant is on

	/// Switches sprinting on or off.
	void toggleSprint();
	/// Switches en passant on or off.
	void toggleEnPassant();
	/// Is this step the game's run (sprinting, and the soldier can run it), not a walk?
	bool runsStep(BattleUnit *unit, const Position &from, int direction) const;
	/// Is this step the game's sidestep (turning by the rules: to the side or half to the side, on one level)?
	bool isSidestep(const BattleUnit *unit, const Position &from, int direction, const Position &target) const;
	/// The step the view looks along (0 north .. 7).
	int viewStepDirection() const;
	/// The facing a sidestep that way is walked with (setting "Sidesteps face the view"), or -1: as the soldier stands.
	int sidestepFacingFor(const BattleUnit *unit, int direction) const;
	/// The time units of the turn to that facing before the step.
	int sidestepTurnCost(const BattleUnit *unit, const Position &from, int direction, const Position &target) const;
	/// Forgets a step that waited for the soldier's turn and wasn't walked.
	void resumeFacingStep(BattleUnit *unit);
	/// Makes the lines under the compass for the ways of walking, hidden.
	void createWalkModeLines();
	/// Shows the lines for the ways of walking switched on, under the compass (3D only).
	void updateWalkModeLines(BattleUnit *unit);

	// =====================================================================================
	// Weapons, fire modes, aiming and firing (FirstPersonModeShooting.cpp)
	// =====================================================================================

	std::unordered_map<const BattleUnit*, int> _chosenHand; // each soldier's hand picked with G (or on the classic HUD): 0 right, 1 left, 2 built-in weapon
	std::unordered_map<int, DoomFuse> _doomFuses;           // Doom mode: grenades armed in real time (by item id)
	/// A grenade on a timer the Doom real-time fuse can take (not a proximity grenade, not one that goes off on landing).
	static bool timedGrenade(const BattleItem *item);
	/// Pulls a grenade's pin for the Doom real-time fuse (primed by the game, the click, the fuse burning from a moment or not yet).
	void pullDoomPin(BattleUnit *unit, BattleItem *grenade, Uint32 lit);
	// Doom free grenades (setting "Doom free grenades with airburst"): one flying by the 3D view's own throw
	struct FreeGrenade { BattleItem *item; BattleUnit *thrower; float position[3], velocity[3]; Uint32 lastTick; }; // voxels; voxels a second
	FreeGrenade _freeGrenade = {};
	/// Throws a grenade freely at a point (Doom free grenades): out of the hand, flying from the next tick.
	void throwFreeGrenade(BattleUnit *unit, BattleItem *grenade, const Position &aimedVoxel);
	/// Flies the free grenade on to now; false once it has landed or burst (the flight is over).
	bool stepFreeGrenade(Uint32 now);
	BattleActionType _fireMode = BA_NONE;               // fire mode for the left mouse button
	const BattleItem *_fireModeWeapon = nullptr;        // the weapon _fireMode was chosen for
	Position _aimVoxel;                                 // what's under the crosshair
	int _aimVoxelType = -1;                             // and what it is (V_FLOOR, V_WESTWALL...; V_EMPTY for the sky)
	bool _aimHitsSomething = false;                     // something is under the crosshair (not just sky)
	// the path the next throw or shot would take (setting "Show trajectory"), and a target marked
	// for confirm fire (setting "Confirm fire"): the next click on the same tile fires
	bool _fullColorDisplay = false;                     // what the display was opened for (set when the mode is made; see think)
	bool _laserRefused = false;                         // the straight shot previewed has no line of fire at all: the game will refuse it ("BLOCKED" by the crosshair)
	enum class AimRisk { None, Ally, SelfBlast };
	AimRisk _aimRisk = AimRisk::None;                 // advisory only, cached with the projected path
	bool _laserAway = false;                            // the straight shot previewed (the laser) will fly, but not to the point under the crosshair (GitHub issue #148)
	std::vector<int> _trajectoryKey;                    // what the path shown was worked out for (empty: none shown)
	Position _confirmTile = Position(-1, -1, -1);       // the marked target tile (x -1: none)
	Position _confirmVoxel;                             // the point marked on it
	bool _confirmHits = false;                          // whether the aim met something there (not the open sky)
	Position _confirmFrom;                              // where the soldier stood when it was marked
	const BattleUnit *_confirmUnit = nullptr;           // the soldier who marked it
	const BattleItem *_confirmWeapon = nullptr;         // with this weapon...
	BattleActionType _confirmMode = BA_NONE;            // ...and this mode
	bool _burstConfirmed = false;                       // the held trigger's bursts after a confirmed one need no confirming
	/// Shows the path the next throw or shot would take (or the marked target's), worked out as the game will.
	void updateTrajectory(BattleUnit *unit, bool playerTurn);
	/// Setting "Blast radius": does a throw or shot with this weapon in this mode set off a blast, and with which attack?
	bool blastAttack(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, BattleActionAttack &attack) const;
	AimRisk blastRisk(const BattleUnit *actor, const Position &centre, float radius) const;
	/// Setting "Blast radius": where that blast goes off at the end of a path and how far it reaches in the open (see blastRingOf).
	bool blastRingOf(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const std::vector<Position> &path, Position &tile, float &radius, int &damage) const;
	/// Setting "Blast radius" in 3DIso: its ring for the game's own aim at the map's cursor (see updateIsoView).
	void updateIsoBlastRing();
	std::vector<int> _isoBlastKey;                      // ...what it was last worked out for (empty: none shown)
	/// Settings "3DIso laser sight" and "3DIso arc preview" (GitHub issue #306): the path the map's aim takes while it aims.
	void updateIsoTrajectory();
	std::vector<int> _isoTrajectoryKey;                 // ...what it was last worked out for (empty: none shown)
	/// Setting "3DIso aim" (GitHub issue #308): does a straight shot from the map at 3DIso's picture go for the point under the cursor?
	bool isoAimsExact() const;
	/// ... and is this shot one it is for: a straight shot fired from the map at 3DIso's picture?
	bool isoMapShot(const BattleAction &action) const;
	/// The point under the cursor a shot goes for in 3DIso (GitHub issue #306), if any.
	bool isoExactPoint(BattleUnit *actor, Position &voxel) const;
	/// ... and whether the game lets a straight shot fly there (its target tile set to the point's).
	bool isoExactFlies(BattleAction &shot, const Position &voxel, Position &origin);
	/// The curve the game's own aim finds for a throw or an arcing shot at a tile, if any (its path, if asked for).
	bool gameArcFound(BattleAction &shot, const Position &targetTile, std::vector<Position> *path);
	/// The curve of an arcing shot forced at a tile (as with Ctrl held), if any (its path, if asked for).
	bool forcedArcFound(BattleAction &shot, const Position &targetTile, std::vector<Position> *path);
	/// An arcing shot or a throw at the open sky: the point on the crosshair's ray to arc through (and where it comes down, and its path).
	bool skyArcPoint(const BattleAction &shot, const Position &skyPoint, Position &point, Position &landing, std::vector<Position> *path);
	/// Is this an arcing shot the game would refuse, which the setting "Force arcing shots" fires forced?
	bool forcesArc(BattleAction &shot, const Position &targetTile);
	/// The tile a point under the crosshair aims at (a unit's head poking up into the tile above: the unit's own tile).
	Position aimedTile(const Position &aimedVoxel) const;
	/// The tile a throw or an arcing shot aims at: a wall at the soldier's own tile's edge aims across it.
	Position arcTargetTile(const Position &aimedVoxel, int voxelType, const BattleUnit *unit) const;
	/// Does the game let a straight shot fly along a line (it meets the target tile first, or nothing)?
	bool gameLetsLineFly(BattleAction &shot, const Position &origin, const Position &voxel, const Position &targetTile);
	/// The game's own aim at a tile for a straight shot, with off-centre tries; whether it finds a line of fire.
	bool gameAimFound(BattleAction &shot, const Position &targetTile, Position &origin, Position &voxel);
	/// How a straight shot with the game's own targeting goes (see aimFor).
	enum ShotAim { AIM_EXACT, AIM_GAME, AIM_FORCED, AIM_REFUSED };
	/// A straight shot with the game's own targeting: at the exact point, the game's aim, forced, or refused; and its line.
	ShotAim aimFor(BattleAction &shot, const Position &targetTile, const Position &aimedVoxel, Position &origin, Position &voxel);
	/// Forgets the target marked for confirm fire.
	void clearConfirmMark() { _confirmTile = Position(-1, -1, -1); _confirmUnit = nullptr; _confirmWeapon = nullptr; _confirmMode = BA_NONE; }

	/// The weapon in the chosen hand (or the other hand if that one is empty).
	BattleItem *activeWeapon(BattleUnit *unit) const;
	/// The hand the soldier fires with: 0 right, 1 left, 2 the built-in weapon, -1 none.
	int activeHand(BattleUnit *unit) const;
	/// What a hand gives: what it holds, else the empty hand's weapon; or (2) the built-in weapon.
	BattleItem *handWeapon(BattleUnit *unit, int hand) const;
	/// The unit's empty-hand weapon (fists, a claw: OXCE's specialUseEmptyHand), found as the game finds it.
	BattleItem *emptyHandWeapon(BattleUnit *unit) const;
	/// The hand a weapon is used from: 0 right, 1 left, 2 built-in.
	int handOf(BattleUnit *unit, const BattleItem *weapon) const;
	/// The hand's letter on the panel: "R: ", "L: ", or "S: " for the built-in (special) weapon.
	std::string handLetter(BattleUnit *unit, const BattleItem *item) const;
	/// An item's name on the HUD (someone unconscious by their own name).
	std::string itemLabel(const BattleItem *item) const;
	/// Leaning: the side a shot starts from, by where the eye is in the tile (setting "Lean shots", or leaning out).
	BattleActionOrigin leanSide(const BattleUnit *unit, const Position &targetTile) const;
	/// Melee at a body lying in front or at the feet (setting "Melee hits walls and the downed").
	bool meleeDowned(BattleUnit *unit, BattleItem *weapon, BattleAction *action);
	/// Melee at the floor or ceiling under the crosshair (setting "Melee hits floors"), by the game's own hit.
	void meleeFloor(BattleUnit *unit, BattleItem *weapon, BattleAction *action, const Position &struck);
	/// A melee blow's power and damage type, as the game works them out.
	int meleeBlowPower(const BattleActionAttack &attack, const RuleDamageType *&damageType) const;
	/// A blow made by the 3D view's own pieces lands: the weapon's melee sound, and the weapon in hand swings.
	void meleeBlowLanded(BattleItem *weapon);
	/// The wall, door or object (or floor, if asked) the crosshair meets within a melee blow's reach, on the unit's own tile or a neighbouring one.
	bool crosshairTerrainMelee(BattleUnit *unit, Position &struck, int &part, bool floors = false) const;
	/// Whether a melee blow may strike terrain: the mod's terrain melee or the setting on, and the weapon damaging terrain.
	bool meleeStrikesTerrain(BattleItem *weapon) const;
	/// Whom a melee blow would strike now (see meleeTarget).
	struct MeleeAim
	{
		BattleUnit *target = nullptr; // a unit under the crosshair beside the soldier (null: none)
		Position tile;                // the tile it's struck on
		int direction = -1;           // the way the soldier turns to face it first
		std::string refusal;          // a unit under the crosshair out of reach: why (the warning shown)
	};
	/// Whom a melee blow would strike now, by the crosshair: a unit beside the soldier, or out of range.
	MeleeAim meleeTarget(BattleUnit *unit) const;
	/// The body a melee blow at the downed would strike now: the one under the crosshair at the feet or beside the soldier (or out of range), else the one in the tile faced or at the feet.
	MeleeAim meleeDownedTarget(BattleUnit *unit) const;
	/// Turns the soldier to face a way before using something on a neighbour (by the rules, or for free); false without the time units for the turn and the use.
	bool turnBeforeUse(BattleUnit *unit, int direction, int useTime);
	/// The way a unit faces a point (the eighth it lies in from the unit's middle).
	static int facingTo(const BattleUnit *unit, Position voxel);
	/// Akimbo: the gun in the other hand that fires along, or null.
	BattleItem *offHandWeapon(BattleUnit *unit, const BattleItem *weapon) const;
	/// Has a unit lost health in this battle (not only carried over from earlier fights)?
	bool hurtThisBattle(const BattleUnit *unit) const;
	/// Is the landing of a step off a ledge safe: ground to walk on, with a step leading out?
	bool landingSafe(BattleUnit *unit, const Position &ahead) const;
	/// Does this tile start a fall, allowing for ramps and ladders?
	bool isDrop(const Tile *tile) const;
	/// Would a step off a ledge land inside something: a unit the game knows of, or a solid block (GitHub issue #266)?
	bool landingInside(BattleUnit *unit, const Position &ahead) const;
	/// A push into a step off a ledge refused for an unsafe landing: the warning, or (pushed again) the go-ahead.
	void pushedIntoUnsafeLanding(int direction, bool deliberate);
	/// The akimbo key: full or realistic akimbo off, or the same one back on.
	void toggleAkimbo();
	/// The akimbo style key: both guns at once, or one a moment after the other (setting "Akimbo in turn").
	void toggleAkimboStyle();
	/// The soldier's akimbo mark on the map follows akimbo in 3D.
	void markMapAkimbo(BattleUnit *unit);
	/// Dual wield: the other hand's gun if it can fire along with this mode, and the mode it fires.
	BattleItem *dualPartner(BattleUnit *unit, const BattleItem *weapon, BattleActionType mode, BattleActionType &partnerMode) const;
	/// Akimbo on the map: do the soldier's two guns pair up there?
	bool mapAkimboPairs(const BattleUnit *unit) const;
	/// Akimbo on the map: the other hand's gun that fires along with this mode there, and the mode it fires.
	BattleItem *mapAkimboPartner(BattleUnit *unit, const BattleItem *weapon, BattleActionType slot, BattleActionType &partnerMode) const;
	/// Dual wield: the other hand's gun that fires along with a shot (dualPartner's, with time units for both), or null.
	BattleItem *pairedGun(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, BattleActionType &offMode) const;
	/// Akimbo: do the two guns fire in turn (either one's shot arcs) rather than together?
	bool firesInTurn(const BattleItem *weapon, BattleActionType mode, const BattleItem *otherWeapon, BattleActionType otherMode) const;
	/// Akimbo in turn: the other gun's shot, waiting for the game to be done with the first (see fireTurnShot).
	struct TurnShot
	{
		BattleUnit *unit = nullptr;     // the soldier
		BattleItem *weapon = nullptr;   // the other gun (null: no shot waiting)
		BattleActionType mode = BA_NONE; // its fire mode
		Position targetTile, aimedVoxel; // what the first shot was aimed at
		bool hitSomething = false;      // the aim met something there (not the sky)
	} _turnShot;
	const BattleItem *_turnShotFired = nullptr; // the gun that just fired in turn: the game aims with it until endShotAim, which isn't a pick (see updateFireMode)
	/// Akimbo in turn: fires the other gun's shot once the game is done with the first, or calls it off.
	void fireTurnShot();
	/// Fires a shot or a throw at a tile through the game's own action, the other gun joining in (or not).
	void launchShot(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, Position targetTile, const Position &aimedVoxel, bool hitSomething, BattleItem *otherWeapon, BattleActionType otherMode);
	/// Notes the weapon about to be used in the game's hit log where the map's weapon menu would: at a new pick.
	void noteWeaponInHitLog(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, bool gamePick);
	/// The pick the 3D view's shots stand for ends, as a map's pick does when it is put down.
	void endHitLogPick() { _hitLogPick.open = false; }
	/// The fire modes the left mouse button can use with an item, in wheel order.
	std::vector<BattleActionType> fireModesFor(BattleUnit *unit, BattleItem *weapon) const;
	/// The mode an item starts on: a gun's snap shot where it has one, else the first (of the shots only, if asked).
	static BattleActionType startingMode(const std::vector<BattleActionType> &modes, bool shotsOnly);
	/// Keeps the fire mode valid for the weapon in hand.
	void updateFireMode(BattleUnit *unit);
	/// Switches to the next or previous fire mode.
	void cycleFireMode(int step);
	/// Picks a fire mode directly, if the weapon has it.
	void selectFireMode(BattleActionType mode);
	/// Switches the weapon hand.
	void switchHand();
	/// Grabs the lone item at the soldier's feet into a free hand, or opens the inventory.
	void grabItemUnderfoot(Action *action);
	/// Notes what's under the crosshair this frame.
	void updateAim(BattleUnit *unit);
	/// A spray burst being marked: its points and the next one, for the view to draw.
	void updateSprayMarks(BattleUnit *unit);
	/// Whether the line of the action's other costs shows under the crosshair (the unit name goes a line lower).
	bool costLineShown() const;
	/// How many lines show under the shot line (the damage range, the other costs): 0 to 2.
	int linesUnderShot() const;
	/// The shot's damage range by the crosshair, as the map shows it with Alt: "30-90"; empty for none.
	std::string shotDamage(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, int &color) const;
	/// The text colour of a damage type (the ammo tag's and the damage range's).
	Uint8 damageTypeColor(ItemDamageType type) const;
	/// Whether the accuracy line shows under the crosshair (the unit name and a downed unit's icons go under it).
	bool accuracyLineShown() const;
	/// The first voxel along the ray through a pixel, as a shot would see it; true if something is there. (VR with a
	/// right hand: along the weapon's barrel from its muzzle, whatever the pixel: see aimRay.)
	bool aimAt(int pixelX, int pixelY, BattleUnit *unit, Position &voxel, int *voxelType = nullptr) const;
	/// The aim's ray through a pixel: from the eye through it; in VR with a right hand from the weapon's muzzle along its
	/// barrel (see vrUpdateRifle). The direction in the voxel grid, a unit vector.
	void aimRay(int pixelX, int pixelY, double origin[3], double direction[3]) const;
	/// The first voxel along a ray (from a point, in voxels; a unit direction in the voxel grid), as a shot would see it.
	bool aimAlong(const double origin[3], const double rayDirection[3], BattleUnit *unit, Position &voxel, int *voxelType, const FirstPersonView *seen = nullptr) const;
	/// Does a line through a point, carried on past it, meet the shot's target first (its tile, a wall on its near side, or its unit)?
	bool lineThroughMeetsTarget(BattleAction &shot, const Position &origin, const Position &point, const Position &targetTile, Position &hit);
	/// How far along the crosshair's ray a shot at the open sky aims, in voxels (see aimAt).
	double skyReach(BattleUnit *unit) const;
	/// Uses the fire mode on whatever is under a pixel of the view, through the game's own actions.
	void fire(int pixelX, int pixelY);
	/// Whom a medi-kit would treat now (see medikitPatient).
	struct MedikitAim
	{
		BattleUnit *patient = nullptr; // the patient (null: none)
		int direction = -1;            // the way the soldier turns to face them first (-1: no turn)
		std::string refusal;           // with no patient, why (the warning shown)
	};
	/// Whom a medi-kit would treat now, by the crosshair: a unit beside the soldier, a body at their feet, or themself.
	MedikitAim medikitPatient(BattleUnit *unit, BattleItem *medikit) const;
	/// Uses a medi-kit (no action menu) on the patient pointed at, or a scanner, as the game's menu would.
	void useItemDirectly(BattleUnit *unit, BattleItem *item);
	/// Tosses a tactical flare at the crosshair.
	void throwFlare();

	// ---- FPS-style combat (setting "Faithful X-COM targeting" off): rounds go along the
	// crosshair with a spread, recoil lifts the aim, holding the trigger in auto keeps firing ----

	bool _triggerHeld = false;                   // the left button is held down (auto keeps firing)
	bool _shotAimLeft = false;                   // a shot of ours was handed to the game, which keeps aiming it (see endShotAim)
	/// A shot is under way: ours (its burst, its hits) or anyone's round or blast.
	bool shotUnderWay() const;
	Uint32 _recoilShotSeen = 0, _lastRecoil = 0; // our last shot the recoil reacted to; when the view was last kicked up
	double _recoilDebt = 0.0;                    // degrees the recoil lifted the view, eased back after firing
	double _bloom = 0.0;                         // extra spread from the last rounds (degrees, 95% circle)

	/// Is this fire mode FPS style just now?
	/// Does a straight shot at this point leave from the eye's place though the targeting is the game's (setting "Close range: from the eye")?
	bool closeEyeShot(BattleActionType mode, const Position &aimedVoxel, bool hitSomething) const;
	bool freeAimOn(BattleActionType mode) const;
	/// How wide an FPS-style shot spreads, in degrees (95% of rounds).
	double spreadFor(const BattleUnit *unit, BattleActionType mode, bool dual = false) const;
	/// FPS-style recoil: lifts the view with each round, then eases it back.
	void updateRecoil(BattleUnit *unit, double elapsedSeconds);
	/// FPS-style auto: fires the next burst while the trigger is held.
	void keepFiringWhileHeld(BattleUnit *unit, bool playerTurn);
	/// Stops the game aiming our last shot again, once it's done with it.
	void endShotAim();

	// ---- the crosshair, with the fire mode and the shot's odds and cost under it ----

	Surface *_crosshair = nullptr;                 // the crosshair's surface
	Uint64 _crosshairDrawnFor = ~(Uint64)0;        // what the crosshair surface shows, to redraw only on change
	Surface *_accuracyLine = nullptr;              // the accuracy line under the crosshair (see drawAccuracyLine)
	int _accuracyLineHalf = 0;                     // its widest reach to either side, in pixels (the view's half width)
	Uint64 _accuracyLineDrawnFor = ~(Uint64)0;     // what it shows, to redraw only on change
	Text *_txtMode = nullptr, *_txtShot = nullptr; // the fire mode, and the shot's odds and cost, beside the crosshair
	Text *_txtCosts = nullptr;                      // and under them its other costs (setting "Expanded crosshair info")
	Surface *_blastSign = nullptr;                  // own blast, in the same slot as Friendly fire?
	Text *_txtCursorFree = nullptr;                // above the reticle, only while the pointer is free
	SDL_Keycode _lookHintKey = SDLK_UNKNOWN, _mapHintKey = SDLK_UNKNOWN;
	bool _deckHint = false;
	Text *_txtFriendlyFire = nullptr;              // above the door and shield, independent of the laser and range
	Text *_txtAimOff = nullptr;                     // left of the crosshair: "OFF", the shot previewed won't land under it (see _laserAway)
	Text *_txtRange = nullptr;                      // left of the crosshair, how far off the point under it is, in tiles (setting "Rangefinder" Digital, or its key held)
	Surface *_rangeScale = nullptr;                 // the analogue rangefinder's scale, left of the crosshair (see drawRangeScale)
	std::vector<Text*> _rangeMarks;                 // its numbers, the nearest mark's first, and last the height it is drawn for ("1.7m")
	int _rangeScaleWidth = 0, _rangeScaleHeight = 0; // its line's length and its curve's greatest height not zoomed in, in canvas pixels
	Uint64 _rangeScaleDrawnFor = ~(Uint64)0;        // what it shows, to redraw only on change
	Text *_txtDamage = nullptr;                     // and under the hit chance the shot's damage range (setting "Shot damage")
	Uint32 _hitMarkerHeard = 0;                    // the last hitmarker that ticked
	Uint32 _noHarmHeard = 0;                       // the last strike to no harm that ticked
	Uint32 _isoHitMarkerHeard = 0, _isoNoHarmHeard = 0; // 3DIso has its own rendered hit history
	const BattleUnit *_sightCheckUnit = nullptr;   // the soldier the last line-of-sight check was for,
	Position _sightCheckFrom, _sightCheckTile;     // where he stood and the tile aimed at,
	int _sightCheckDirection = -1;                 // the way he faced,
	BattleActionType _sightCheckMode = BA_NONE;    // and the fire mode;
	Uint32 _sightCheckTime = 0;                    // when it was made (SDL ticks)
	bool _sightCheckResult = true;                 // and its answer

	/// Updates the crosshair and its texts: mode, hit chance, time units.
	void updateCrosshair(BattleUnit *unit, bool playerTurn);
	void updateHitSounds();
	/// The game's own targeting's accuracy line: how far to either side a successful roll strays at what's under the crosshair, in pixels.
	int hitCloudReach(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, int accuracy, int &missReach);
	/// Draws the accuracy line: a level line as wide as the reach to either side, a notch up at each end.
	void drawAccuracyLine(int reach, int missReach, Uint8 color, Uint8 missColor, Uint8 shadow);
	/// Draws the analogue rangefinder's scale and places its numbers.
	void drawRangeScale(const int marks[5], double tilePixels, Uint8 color, Uint8 shadow);
	/// A mod's own name for an action of an item, in capitals for the crosshair; empty if it keeps the game's name.
	std::string renamedAction(const RuleItem *rules, BattleActionType mode) const;
	int previewAccuracy(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, bool paired, bool &penalized);
	/// Does the soldier have a line of sight to the aimed tile, as a shot checks it?
	bool aimedTileInSight(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const Position &tile);
	/// Draws the crosshair for a fire mode.
	void drawCrosshair(BattleActionType mode, int shots, Uint8 color, Uint8 shadow, int hitMark, Uint8 hitColor, bool doorMark);
	/// Is a door the player has seen under the crosshair (the little green door to its left)?
	bool doorUnderCrosshair() const;

	// Temporary walking range in 3DIso (shared with the tactical map).
	MovementReach _isoReach;
	std::unique_ptr<Surface> _reachLines;
	void drawMovementReach(SDL_Surface *screen);
	std::unique_ptr<Text> _reachText;

	// ---- what the player points at: the unit's name under the crosshair, and the middle click ----

	Text *_txtTarget = nullptr;                    // the name of the unit pointed at, under the crosshair (setting "Unit names")
	BattleUnit *_pointedUnit = nullptr;            // the unit pointed at, found every frame (see updatePointedUnit)
	/// Where the player points on the view: the crosshair (its middle), or the free cursor.
	void pointer(int &pointerX, int &pointerY) const;
	/// Finds the unit the player points at, every frame: the one whose hitbox the game's line meets, else the one whose picture is there.
	void updatePointedUnit(BattleUnit *unit);
	/// The unit the player points at (see updatePointedUnit), or null.
	BattleUnit *pointedUnit() const { return _pointedUnit; }
	/// What the game's unit screen calls a unit.
	std::string unitLabel(const BattleUnit *target) const;
	/// Names the unit pointed at under the crosshair, and tells the view where the player points.
	void updateUnitName(BattleUnit *unit);
	/// The middle click as on the isometric map (setting "Middle click identifies"): shows the unit pointed at.
	bool identifyPointedUnit();

	// ---- guided missiles, psi attacks and the mind probe can be aimed on the isometric map ----

	enum MapAimPhase { MAPAIM_NONE, MAPAIM_AIMING, MAPAIM_ACTING };
	MapAimPhase _mapAimPhase = MAPAIM_NONE; // where an action aimed on the map is
	BattleActionType _mapAimType = BA_NONE; // which action that is

	/// Aims an action on the isometric map (missile waypoints, psi on an unseen creature).
	void startMapAim(BattleUnit *unit, BattleItem *weapon, BattleActionType mode, const char *hint);
	/// Follows an action aimed on the isometric map; back to 3D when it's done.
	void updateMapAim();
	/// Empties the game's waypoints, the action's and the map's marks together, and hides its launch button.
	void clearGameWaypoints();
	/// Is there a creature the player can see at this point?
	bool creatureAt(const Position &voxel, const BattleUnit *self) const;

	// =====================================================================================
	// The weapon in hand, bottom right (FirstPersonModeWeaponInHand.cpp)
	// =====================================================================================

	Surface *_weaponInHand = nullptr, *_heldSprite = nullptr; // where it's drawn; the held item's inventory picture (32x48, or a mod's bigger one)
	const BattleItem *_heldItem = nullptr;              // the item drawn in hand
	const BattleUnit *_heldBy = nullptr;                // and whose hand it's in (another soldier's: no dip, see updateWeaponInHand)
	const RuleItem *_heldRules = nullptr;               // its rules
	int _heldClipId = -1;                               // the clip loaded last frame (-1: none; another one now: a reload)
	Uint32 _heldDipStart = 0, _muzzleFlashUntil = 0;    // when the weapon dipped out of view (reload, another weapon); until when the flash shows
	// the muzzle flash by what the weapon fires: colours, how many rays and how sharp, how big
	struct MuzzleFlash { Uint8 core, mid, rim; int rays; double spike, sharpness, size; };
	MuzzleFlash _muzzleFlash = {}; // the weapon's muzzle flash
	Uint32 _heldShotSeen = 0;      // our last shot the weapon flashed for
	// the weapon's inventory picture, measured: its long axis, which end is the muzzle, which side is up
	struct WeaponShape { double mean[2], along[2], across[2], stock, muzzle, minAcross, maxAcross, bore, boxMin[2], boxMax[2]; int upSign; bool gun, melee, bow; }; // bore: across, where the barrel ends; box: the opaque pixels' bounds; melee: held tip up, swung down; bow: "along" runs from the string to the curve's middle (see analyzeWeapon)
	WeaponShape _heldShape = {};                        // the measured shape of the weapon's picture
	// ...and given volume: voxels, each picture pixel as deep as its distance from the outline
	// allows (a cushion), as the faces that show (see FirstPersonVoxelModel.h)
	std::vector<VoxelFace> _heldFaces; // the voxel faces of the weapon (or other item) in hand
	// a melee swing: wound up, struck in towards the crosshair, back; the view lunges with it
	Uint32 _swingStart = 0;
	bool _swingJolted = false; // the view has lunged for this swing already
	// The pick the 3D view's shots stand for, as the map's weapon menu makes one: its note heads the hit log, and the
	// shots after it go under it while it lasts (see noteWeaponInHitLog).
	struct HitLogPick
	{
		const BattleUnit *unit = nullptr;
		const BattleItem *weapon = nullptr;
		BattleActionType mode = BA_NONE;
		Position tile = Position(-1, -1, -1);
		int turn = -1;
		unsigned callOffs = 0; // the game's aim called off so many times when it was made (FirstPerson::aimCallOffs)
		bool open = false;
	};
	HitLogPick _hitLogPick;
	bool _pairTurnFiring = false; // akimbo in turn: the other gun's shot is being launched (it goes under the first gun's note)
	// dual wield (option): the gun in the other hand, drawn on the other side (its picture, shape
	// and voxels, swapped in while it's drawn), and its flash when its round leaves
	Surface *_offHandSprite = nullptr;
	const RuleItem *_offHandRules = nullptr; // the other gun's rules
	WeaponShape _offHandShape = {};          // its measured shape
	std::vector<VoxelFace> _offHandFaces;    // its voxel faces
	MuzzleFlash _offHandFlash = {};          // its muzzle flash
	Uint32 _offHandFlashUntil = 0;           // until when that flash shows
	Uint32 _offHandShotSeen = 0;             // its last round the flash was shown for

	/// Makes the surface the weapon in hand is drawn on.
	void makeWeaponInHand();
	/// Makes the scope cross's surface (canvas-sized, just above the weapon in hand) and draws the cross.
	void makeScopeCross();
	/// Shows the scope cross and the SCOPING line while zoomed in, with the zoom now.
	void updateScope();
	/// Draws the weapon in the soldier's hands at the bottom of the view.
	void updateWeaponInHand(BattleUnit *unit);
	/// The motion scanner held up, every frame: put away when it's no longer in hand, else drawn turned to the view.
	void updateScanner(BattleUnit *unit);
	/// Is this weapon drawn in the hands? Not a built-in one with nothing to hold (see the definition).
	bool weaponShownInHand(BattleUnit *unit, const BattleItem *weapon) const;
	/// Measures the weapon's picture: its long axis, muzzle end and up side.
	void analyzeWeapon(bool gun, bool melee = false, bool bow = false);
	/// Is a weapon held as a bow: upright, its curve towards the crosshair?
	bool heldAsBow(const RuleItem *weapon) const;
	/// Gives the held picture (weapon or other item) volume as voxels.
	void voxelizeWeapon();
	/// How the muzzle flashes, by the damage the weapon's ammo does.
	MuzzleFlash muzzleFlashFor(const BattleItem *weapon, const RuleItem *firedAmmo) const;
	/// Draws the weapon as its picture on a plate in perspective.
	void drawWeaponPlate(bool left, double bob[2], double kick, double dip, int shade, double tip[2]);
	/// Draws the weapon as voxels, placed like the plate.
	void drawWeaponVoxels(const double nearEnd[3], const double along[3], const double up[3], const double normal[3], double perPixel, int shade);
	/// Draws the held voxel faces placed by a map from picture space to camera space.
	void drawVoxelFaces(const double origin[3], const double stepPerX[3], const double stepPerY[3], const double stepPerDepth[3], int shade);
	/// Fills a convex four-sided shape on the weapon surface.
	void fillQuad(const double corners[4][2], Uint8 color);
	/// Draws a held item that isn't a weapon (grenade, medi-kit...), as voxels held up in the corner.
	void drawHeldItem(bool left, double bob[2], double dip, int shade);
	/// Dual wield: swaps the other hand's gun in for drawing, and back.
	void swapOffHand();
	// VR (setting "VR weapon"): the weapon in hand as a 3D object in each eye, at its true depth (see updateWeaponInHand)
	FirstPersonHeldModel *_vrHeldCollect = nullptr; // while drawing it for the eyes: its faces go here (its camera space), not onto its surface
	double _heldMuzzleCamera[3] = {};       // where drawWeaponPlate put the muzzle, in its camera space (VR's muzzles and flashes)
	double _heldAlongCamera[3] = {};        // ...and the barrel's way there, stock to muzzle (a unit vector)
	/// Where a melee swing is: winding up, then striking; false if none.
	bool swingPhase(double &windup, double &strike) const;

	// =====================================================================================
	// The HUD: top bar, squad buttons, info panel, soldier card, banner (FirstPersonModeHud.cpp)
	// =====================================================================================

	// ---- the top bar ----

	TextButton *_btnView = nullptr, *_btnHud = nullptr, *_btnInventory = nullptr, *_btnEndTurn = nullptr; // ISO/3D, HUD, INV, END
	TextButton *_hudButtonGroup = nullptr, *_squadButtonGroup = nullptr; // button groups: the pressed look of HUD, and of the selected soldier
	TextButton *_btnPrev = nullptr, *_btnNext = nullptr; // previous / next soldier
	// the armor: its name, and buttons for what it and the gear can do (flight, personal light,
	// night vision, a special weapon), left of END
	Text *_txtArmor = nullptr;
	TextButton *_btnFly = nullptr, *_btnLight = nullptr, *_btnNight = nullptr, *_btnSpecial = nullptr, *_btnTurret = nullptr; // FLY (SWIM), LIGHT, NIGHT VISION, SPECIAL, TURRET
	TextButton *_flyButtonGroup = nullptr, *_lightButtonGroup = nullptr, *_nightButtonGroup = nullptr, *_turretButtonGroup = nullptr; // their pressed looks (switched on)
	std::string _suitLabelsLong[5], _suitLabelsShort[5]; // suit button labels: in full, and for a narrow bar

	// ---- one button per soldier ----

	std::unique_ptr<Surface> _readiness;
	void drawSoldierReadiness(SDL_Surface *target);
	std::vector<TextButton*> _btnSquad;   // one button per squad slot
	std::vector<BattleUnit*> _squadUnits; // unit shown by each squad button
	// how each squad member is: an icon replaces the number of the fallen and the turned
	enum SquadState { SQUAD_NONE, SQUAD_READY, SQUAD_DEAD, SQUAD_UNCONSCIOUS, SQUAD_CONTROLLED, SQUAD_ZOMBIE };
	std::vector<SquadState> _squadStates;         // how each squad member is
	std::vector<Surface*> _squadIcons;            // the icon on each button (for the fallen and the turned)
	std::vector<size_t> _squadSlots;              // the slots with a button, in order
	Uint32 _pelletSoundsFrom = 0; int _pelletSounds = 0; // pellets heard in the last moment (see pelletLanded): when it began, how many
	int _squadScroll = 0, _squadWindow = 10;      // the buttons shown at once (ten, more on a wide screen); the rest scroll
	const BattleUnit *_squadScrolledTo = nullptr; // the selected soldier the window last followed
	Uint8 _squadColor = 0;                        // the buttons' own colour

	// ---- the info panel, bottom left ----

	Text *_txtName = nullptr, *_txtDoom = nullptr, *_txtWeapon = nullptr, *_txtStatus = nullptr; // name, DOOM MODE / IDDQD / IDKFA (cheats), weapon, status
	Text *_txtWeaponAmmo = nullptr;                     // the weapon's rounds and spare clips, right after its name
	Text *_txtOtherWeapon = nullptr, *_txtOtherAmmo = nullptr; // the other hand's item, and its rounds and spare clips
	Uint8 _weaponTextColor = 0;                         // the weapon lines' own colour (the mod's "weapon" element)
	NumberText *_numTimeUnits = nullptr, *_numEnergy = nullptr, *_numHealth = nullptr, *_numMorale = nullptr; // the four stats
	Bar *_barTimeUnits = nullptr, *_barEnergy = nullptr, *_barHealth = nullptr, *_barMorale = nullptr; // and their bars
	Bar *_barMana = nullptr;                            // a mod's mana (Piratez freshness, X-Com Files sanity): a thin bar under them, as on the map
	Uint8 _statColors[9] = {}, _classicStatColors[9] = {}; // the four numbers, four bars and mana, restored when god mode ends
	Uint8 _statBorders[5] = {};                         // the bars' own borders (TFTD's); 0: the border follows the bar
	bool _statsSilver = false;                          // the stats are silver: Doom IDDQD, an invincible soldier
	bool _classicStatsSilver = false;                   // ...and the classic HUD's, used by 3DIso too
	std::vector<Surface*> _panelParts;                  // all of the panel's surfaces, shown and hidden together

	// ---- the soldier card: hovering a squad button shows the soldier, and (an option) their
	// helmet camera ----

	struct CardPart { Surface *surface; int dx, dy; };
	std::vector<CardPart> _cardParts;                   // the card's surfaces, and where each sits on it
	Surface *_card = nullptr;                           // the card's frame
	FirstPersonView *_preview = nullptr;                // the live view from the soldier's helmet camera
	Text *_cardName = nullptr, *_cardWeapon = nullptr, *_cardStatus = nullptr, *_cardSignal = nullptr; // name, weapon, status, and SIGNAL LOST
	Surface *_panelRank = nullptr, *_cardRank = nullptr, *_soldierCamRank = nullptr; // a soldier's rank before their name: the panel's, the card's, the soldier cam's title
	int _panelNameX = 0;                                // where the panel's name line starts (the rank, then the name)
	std::unordered_map<Surface*, int> _rankDrawn;       // the rank picture each of those holds (-1: none), so it's drawn only when it changes
	std::map<int, std::unique_ptr<Surface>> _smallRankBadges; // the battlescape rank badges made small (see smallRankBadge), by sprite
	std::map<int, std::unique_ptr<Surface>> _craftIcons;     // the craft icons in the battlescape's colours (see craftIcon), by sprite (a tank's plus CraftIconItemKey)
	const Surface *_cardIconDrawn = nullptr;                  // the craft icon the card's icon holds, so it's drawn only when it changes
	Surface *_cardIcon = nullptr;                             // the soldier card's craft icon (setting "Craft icons"), before the name
	Uint32 _cardNoiseSeed = 1;                          // random seed for the card's TV static
	NumberText *_cardNumbers[4] = {};                   // the four stats
	Bar *_cardBars[4] = {};                             // and their bars
	int _hoveredSquadButton = -1;                       // squad button whose card shows: the one under the cursor (or the wheel's, see browseSquad), -1 none
	const TextButton *_buttonUnderCursor = nullptr;     // the button the free cursor was last found over
	int _cursorX = 0, _cursorY = 0;                     // where the free cursor is, on the canvas (on the view: viewPixel of it)
	int _cardDrawnHeight = 0;                           // what the frame was drawn for

	// ---- the soldier cam: a right click on a squad button enlarges its card's camera ----

	bool _soldierCamOpen = false;           // the soldier cam is open (a right click on a squad button; closes off the bar, or with another)
	FirstPersonView *_soldierCam = nullptr; // its picture: the helmet camera, big
	Surface *_soldierCamFrame = nullptr;    // its frame, with a title bar
	Surface *_soldierCamDot = nullptr;      // the red dot of a live feed, blinking
	Surface *_mapCameraDot = nullptr;       // the map camera's, the same
	Text *_txtSoldierCam = nullptr;         // "SOLDIER CAM: <name>"
	int _soldierCamWidth = 0, _soldierCamHeight = 0; // the picture's size, in canvas pixels
	/// Points a helmet camera (the card's, the soldier cam, the map camera) through a soldier's eyes, the way they face, at a unit or at a point.
	void aimHelmetCamera(FirstPersonView *camera, BattleUnit *unit, const BattleUnit *lookAt = nullptr, const double *lookAtPoint = nullptr);
	/// When each camera's card was last asked for a new picture (see aimHelmetCamera: CameraCardEveryMs apart at least).
	std::unordered_map<const FirstPersonView*, Uint32> _cameraAsked;
	static constexpr Uint32 CameraCardEveryMs = 30;
	Uint32 _isoBlitTick = 0;
	double _isoBlitMs = 0.0; // Smoothed display cadence, independent of simulation ticks.
	/// Where a soldier's helmet camera is: at their eyes, on the move as far along the step as they are.
	void helmetEye(const BattleUnit *unit, double eye[3]) const;
	/// Glides a helmet camera just aimed to where it was aimed, between the game's small steps and turns.
	void glideHelmetCamera(FirstPersonView *camera, const BattleUnit *unit, bool smooth);
	/// Each helmet camera's glide: its soldier, where it looked from and along, when.
	struct HelmetGlide { const BattleUnit *unit = nullptr; double eye[3] = {}; double yaw = 0.0, pitch = 0.0; Uint32 seen = 0; };
	std::unordered_map<const FirstPersonView*, HelmetGlide> _helmetGlides;
	/// Shows the soldier cam for a soldier with its frame's left edge at a canvas x, or hides it (null).
	void updateSoldierCam(BattleUnit *unit, int frameX);

	// ---- the map camera: on the isometric map, the selected soldier's helmet camera in a window ----

	FirstPersonView *_mapCamera = nullptr;  // its picture
	Surface *_mapCameraFrame = nullptr;     // its frame, with a title line
	Text *_txtMapCamera = nullptr;          // the title: the soldier's name
	int _mapCameraSize = 0;                 // the size the picture was made at (see makeMapCamera)
	int _mapCameraCanvasWidth = 0;          // and the canvas's width it was made for
	bool _mapSoldierCamOpen = false;        // the soldier cam opened from it (a right click; closes off it, or with another)
	/// Shows the map camera (or the soldier cam opened from it) in the player's turn on the map, or hides it.
	void updateMapCamera();
	FirstPersonMinimap _minimap;
	IncomingFire _incomingFire;
	void drawIncomingFire(SDL_Surface *target, Uint32 now) const;
	bool _minimapKeyHeld = false;
	void updateMinimap(BattleUnit *unit);
	void toggleMinimap();
	/// 3DIso (research, env OXC3D_ISO3D): the isometric map drawn by the 3D view, in the map's place (see updateIsoView).
	FirstPersonView *_isoView = nullptr;
	bool _isoPipelined = false;             // its picture last frame was its frame started on the card ahead, at this size: one frame on from now (see blit)
	int _isoPipeSize[2] = { 0, 0 };
	double _isoZoom = 1.0, _isoZoomTarget = 1.0; // 3DIso's zoom (extra "display"), and where it's going
	Uint32 _isoZoomTick = 0;
	double _isoTurnNow = 0.0, _isoTurnTarget = 0.0, _isoTurnFrom = 0.0; // 3DIso turned (extra "turn"), degrees: now, where it's going, where it set off
	Uint32 _isoTurnStart = 0;
	bool _isoTurnKeyDown = false, _isoResetAsked = false; // (the reset key: pressed since the last frame, see handleKey)
	double _isoHudSlide = 0.0;           // the map's HUD slid down by this share of the screen (the flight)
	double _isoTiltNow = 0.0, _isoTiltTarget = 0.0, _isoTiltFrom = 0.0; // ...tilted (degrees steeper), see the same
	Uint32 _isoTiltStart = 0;
	int _isoArt3D = -1;                  // 3DIso in our 3D art (1, the default) or the original art (0); -1 not read yet
	/// Initializes the new battle's art default, preserving the choice when its screen is remade.
	void initIsoArt();
	/// 3DIso: our 3D art or the original art, the other one (only for this battle).
	void toggleIsoArt();
	/// 3DIso's free camera (research, experimental; the key "3DIso: free camera"): over the map the right button dragged turns
	/// the view round its middle and tilts it, the middle button dragged moves it, the wheel zooms at the mouse, all smoothly
	/// and at any angle; the FREE button on the top bar (pressed while it's on) and its marks under the bar's left, the one
	/// in use lit. Off, the view eases back to the map's own side, slant and size (see setIsoFree, handleIsoFreeCamera).
	bool _isoFree = false;
	struct IsoFreeDrag
	{
		Uint8 button = 0;                 // the button dragging (right: turn and tilt, middle: move), 0 none
		bool modifierDrag = false;        // Ctrl started the drag while FREE was off.
		double startX = 0.0, startY = 0.0; // where it went down, the game's screen pixels
		double lastX = 0.0, lastY = 0.0;   // where the mouse was at the last move
		bool moved = false;                // dragged past a click (else it's the map's click on release)
		double pan[2] = { 0.0, 0.0 };       // the move's part of a pixel not yet handed to the map's camera
		int windowX = 0, windowY = 0;      // where it went down, the window's pixels (the pointer goes back there near the edge)
	} _isoFreeDrag;
	double _isoFreeVelocity[4] = {};    // the free camera's glide on after a drag: turn, tilt (degrees a second), move across, down (screen pixels a second)
	double _isoFreeGlidePan[2] = {};    // ...the glide's move's part of a pixel not yet handed to the map's camera
	Uint32 _isoFreeMoveTick = 0;        // when the drag last moved (its speed glides on only if it was moving when let go)
	Surface *_isoFreeMarks = nullptr;    // the marks (move, turn, zoom), lit while used; a click on them turns it off
	int _isoFreeMarksLit = -1;           // which was lit when they were last drawn (0 none, 1 move, 2 turn, 3 zoom)
	Uint32 _isoFreeWheelTick = 0;        // when the wheel last zoomed (its mark lit a moment)
	TextButton *_btnIsoFree = nullptr, *_isoFreeButtonGroup = nullptr; // the top bar's FREE button (pressed: the free camera on)
	bool _isoFreeButtonShown = false;
	// 3DIso: the top bar's two buttons after FREE that turn it a quarter, smoothly (the owner's word), their arrows drawn over
	// them (see drawIsoTurnIcons), whether they show, and the quarters clicked for updateIsoView (- left, + right)
	TextButton *_btnIsoTurnLeft = nullptr, *_btnIsoTurnRight = nullptr;
	Surface *_isoTurnIcons[2] = {};
	Surface *_isoArtIcon = nullptr; // (the art button's axis cross, drawn over it: see drawIsoTurnIcons)
	bool _isoTurnButtonsShown = false;
	int _isoTurnClicks = 0;
	void drawIsoTurnIcons();
	double _isoTurnEased = 0.0, _isoTiltEased = 0.0; // the turn and tilt targets the easing set off for (see updateIsoView)
	void setIsoFree(bool on);
	void cancelIsoCameraMotion();
	/// Setting "3DIso flashlight": the selected soldier's flashlight on the tile under the cursor, each frame (see there).
	void aimIsoFlashlight();
	float _isoFlashlightTo[3] = {};   // ...the point it shines on (voxels), the last the cursor gave on the map
	bool _isoFlashlightToSet = false;
	void updateIsoSelector();
	bool handleIsoFreeCamera(Action *action);
	void updateIsoFreeMarks();
	/// 3DIso's zoom at a point of the map's picture (the point stays where it is), by a factor, within its limits.
	void isoZoomAt(double mouseX, double mouseY, double factor);
	double isoMinZoom() const { return _isoFree ? 0.5 : 1.0; }
	TextButton *_btnIsoArt = nullptr, *_isoArtButtonGroup = nullptr; // the top bar's ART button (pressed: the original art)
	bool _isoArtButtonShown = false;
	double _isoShown[3] = {};           // displayed scroll X/Y and pivot height in voxels
	bool _isoShownSet = false;
	int _isoPivotLevel = -1;             // the level a turned 3DIso turns about (see followIsoPivotLevel; -1: not yet)
	Position _isoPivotSeen;              // ...the map's offset (x, y, view level) it was worked out for
	Position _isoPivotBefore;            // ...the map's offset before the game's last shot, and the level it had then
	int _isoPivotLevelBefore = 0;
	void followIsoPivotLevel();
	double _isoCutShown = 0.0;           // the levels' cut shown now (sliding)
	bool _isoCutSet = false;
	double _isoFrameSeconds = 0.0;       // this frame's time step
	bool _isoWasPosed = false;            // 3DIso was turned or tilted last frame
	Uint32 _isoTurnMeltStart = 0;        // when the art began dissolving into the turning 3D picture
	double _isoVoxelShare = 1.0;         // the share of 3DIso's pixels in our 3D art now (the rest the original art), fading
	/// 3DIso (research) shows now, with the 3D view's effects on it (see IsoExtraEffects): glass breaking there.
	bool isoShowsEffects() const;
	Surface *_isoOverlay = nullptr; // the map's overlays for it
	bool _isoOverlayWanted = false; // ...drawn into it the last frame (see updateIsoView)
	int _isoMode = -1;          // 0: the map as ever; 1: 3DIso over it (the key "3DIso or map" switches)
	int _isoExtras = -1;        // 3DIso's extras (FirstPersonView::IsoExtra bits: OXC3D_ISO3D_EXTRAS); the key "3DIso: 3D effects" switches them off and on
	bool _isoExtrasOn = true;
	void updateIsoView();
	/// The flight between 3DIso and a soldier's eyes (research): with 3DIso on, the camera flies from the map's picture into
	/// the soldier's head when 3D is asked for (3D comes at the end), and out again when it's left (see updateIsoView).
	struct IsoFlight
	{
		bool on = false, to3D = true;
		Uint32 start = 0;
		BattleUnit *unit = nullptr;
		double eye[3] = {}, yaw = 0.0, pitch = 0.0, fov = 90.0; // the soldier's end: the 3D view's camera
		double startYaw = -135.0, startPitch = -30.0;          // 3DIso's end: turned and tilted as it was
		double startBack = 524288.0;                           // ... its eye that far back (nearer tilted flat: see FirstPersonView::isoBack)
	} _isoFlight;
	bool iso3DOn() const;
	/// 3DIso: the battle's timers catch up while the player's unit walks (see paceIsoWalk); whether they were let to.
	bool _isoWalkCatchUp = false;
	void paceIsoWalk();
	void startIsoFlight(BattleUnit *unit, bool to3D);
	bool drawIsoFlight(Uint32 now); // a frame of it; false once it's over
	void endIsoFlight(); // its state put back (the HUD's place, the ceiling, the view)
	void updateIsoCompass(); // the 3D view's compass on 3DIso turned or tilted
	bool _isoFlightLanding = false; // the 3D view takes the flight's last pose when it starts
	Uint32 _isoLandTick = 0;        // when a flight landed in the soldier's eyes: the weapon comes up from below (see IsoLandRaise)
	static constexpr Uint32 IsoLandRaise = 350; // ...over this long (ms)
	double _isoFlightLandYaw = 0.0, _isoFlightLandPitch = 0.0;
	Uint32 _isoShakeStart = 0; // when a big explosion last shook 3DIso
	/// 3DIso's shot camera (research, setting "3DIso shot camera"): a shot zoomed in on and followed to where it hits, held a
	/// moment on its blasts, then back to the zoom and place it set off from (see updateIsoView). On the map's own slant, so
	/// the original art stays exact.
	struct IsoShotCamera
	{
		int phase = 0;          // 0 none, 1 following a shot, 2 on its blasts, 3 going back
		double pan[2] = {};     // the picture moved off where the map's offset puts it, now (map pixels)
		double aim[2] = {};     // ...the point it's going to: the shot's, on the map (its canvas less its offset)
		double zoomBack = 1.0;  // the zoom it goes back to
		Uint32 since = 0;       // the blasts' last frame (they're held a moment after)
		bool framed = false;    // the round's way shown whole, from its start to where it lands: the picture on frame
		double frame[3] = {};   // ...the point its middle shows (voxels), kept for the burst's next rounds that fit it
	} _isoShot;
	/// ...framing a round (see isoShotFrame): can its whole way show on the picture zoomed in to zoomTo?
	bool isoShotFrame(const Projectile *round, double zoomTo);
	/// 3DIso: a shot holds the picture (see updateIsoView). The game moves its camera for a shot (onto a soldier an alien
	/// hits, back to where it started after each round of a burst, a screen on as a round leaves it); the picture stays.
	struct IsoHold
	{
		bool on = false;        // a shot under way: a round flying, a blast playing, or the moment between a burst's rounds
		bool released = false;  // ...a round or blast off the picture (or the picture not shown): the game's camera followed
		double offset[2] = {};  // ...the map's offset the picture stays on: the one from before the shot
		Uint32 last = 0;        // ...its last frame with a round or a blast
	} _isoHold;
	double _isoCalm[2] = { 0.0, 0.0 }; // the map's offset the last frame no shot was under way
	bool _isoFollowHeld = false;       // the map's following of shots turned off by 3DIso, for a shot on its picture (see updateIsoView)
	double _isoDrawn[2] = { 0.0, 0.0 }; // the map's offset 3DIso's picture shows as last drawn (glide, shot camera, shake)
	int _isoOverlayMove[2] = { 0, 0 };  // the map's overlay drawn so many map pixels on, where the picture shows the map (see blit)
	int _isoOverlayMoved[2] = { 0, 0 }; // ...as it was last drawn
	bool _isoCalmSet = false;
	/// Is a point (voxels) on 3DIso's picture as last drawn, a margin in from its sides and above the HUD?
	bool isoPictureShows(const Position &voxel) const;
	/// 3DIso: the map drawn for its overlay pass, at the picture or where the game's camera is (see the definition).
	void drawIsoMapOverlay(bool atPicture);
	/// 3DIso's tactical flare (research): the flare key on 3DIso throws one from the selected soldier at the tile pointed at.
	void throwIsoFlare();
	bool _isoFlareKeyDown = false;
	/// Is a point on the canvas on the map camera, or on the soldier cam opened from it?
	bool onMapCamera(int canvasX, int canvasY) const;
	/// The 3D HUD key on the map: the map camera off, or on again at its last size.
	void toggleMapCamera();
	/// Puts the game's own line (debug messages, Bug Hunt mode) under the top bar, or under the map camera's window.
	void placeGameLine();

	// ---- the banner across the top of the view ----

	Text *_txtBanner = nullptr;     // the banner (big letters)
	std::vector<Text*> _bannerGlow; // the banner again around itself, glowing

	/// Switches night vision on or off, whatever the game is doing.
	void toggleNightVision();
	/// Fills the info panel for a unit (or hides it).
	void updateInfoPanel(BattleUnit *unit);
	/// God-mode colours for either HUD, with palette-aware silver/steel and restoration.
	void updateCheatStats(BattleUnit *unit, bool classic);
	/// The soldier card's weapon line: "R: Rifle 17 | 2 clips (40)".
	std::string weaponLabel(BattleUnit *unit, int *tagColor = nullptr, int lessRoom = 0) const;
	/// A soldier's (or tank's) little figure from the craft screen, in the battlescape's colours; null for none.
	Surface *craftIcon(const BattleUnit *unit);
	/// A gun's rounds for a fire mode and the spare clips carried for it: "17 | 2 clips (40)".
	std::string ammoLabel(const BattleUnit *unit, const BattleItem *weapon, BattleActionType mode, bool &loaded, int *tagColor = nullptr, bool compact = false) const;
	/// The reload key in 3D: the game's own reload, and on the warning line why when it loads nothing.
	void reload(Action *action);
	/// Why a reload loads nothing (the guns loaded, no clip that fits, too few time units); empty when there's nothing to say.
	std::string reloadRefusal(const BattleUnit *unit) const;
	/// The loaded clip's damage type in two letters, for a gun taking several: "HE"; empty for none.
	std::string ammoTag(const BattleItem *weapon, int slot, const BattleItem *clip, Uint8 &color) const;
	/// Fills one hand's line of the info panel: the item's name and, for a gun, its ammo.
	void fillHandLine(Text *nameText, Text *ammoText, BattleUnit *unit, BattleItem *item, BattleActionType mode, bool active);
	/// Shortens a text (ending it in ".") until it fits a width in the small font.
	std::string fitText(const std::string &text, int maxWidth) const;
	/// Width of a text in the small font, in pixels.
	int smallTextWidth(const std::string &text) const;
	/// The status line: breakdown, on fire, wounds, or kneeling.
	std::string statusLabel(BattleUnit *unit) const;
	/// The armor's name and its buttons (fly, light, night vision, special).
	void updateArmorButtons(BattleUnit *unit);
	/// Shows the soldier card for the hovered squad button.
	void updateSoldierCard();
	/// The banner across the top: hidden movement, enemy spotted, burning.
	void updateBanner(bool playerTurn);
	/// Works out which unit each squad button stands for.
	std::vector<BattleUnit*> squadList() const;

	// The Live command feed (FirstPersonModeFeed.cpp; setting "Live command feed"): the battle as a command post's
	// screens, the soldier's inventory, the 3D view in a window, the map as a drone's feed and the tactical map.
	std::unique_ptr<CommandFeed, CommandFeedDeleter> _feed;
	bool _feedPreferred = true;    // the feed rather than the full 3D view (the 3D key takes turns, see toggleView)
	bool _feedDispatching = false; // handing an event to the battle without the map (see feedWithoutMap)
	bool _feedOverlays = false;    // drawing our overlays for the feed: only those it shows (see feedOverlay)
	bool feedWanted() const;
	bool feedShown() const;
	/// Are the keys the battle's for the Live command feed's ISO (the isometric map in its drone window, the 3D window without the mouse)?
	bool feedIsoHasKeys() const;
	/// A key the battle takes with the feed's ISO, its panel's shortcuts too (shown for the key alone).
	bool feedIsoKey(Action *action);
	bool feedViewSize(int &width, int &height) const;
	bool feedViewPicture(SDL_Rect &picture) const;
	void updateFeed();
	void leaveFeed();
	int feedStepPhaseMs(bool run, bool diagonal, int &phaseStep) const;
	void layOutFeed();
	void feedColours();
	void feedButtons();
	static void isoMoveOnMap(double turn, double tilt, double zoom, double &x, double &y);
	void updateFeedHand(BattleUnit *unit, BattleItem *item, BattleActionType mode, const std::string &action, int cost);
	bool feedCameraMouse(Action *action, int x, int y, bool overPicture);
	void placeFeedScreen();
	void hideGamePanel(bool hide);
	std::vector<std::pair<BattleUnit*, int>> feedSquad() const;
	bool feedDrawsGameSurface(const Surface *surface) const;
	void placeLaunchButton(); // (the game's launch button at the drone's picture's top right, see FirstPersonModeFeed.cpp)
	bool feedEdgeSurface(const Surface *surface) const;
	bool feedOverlay(const Surface *surface) const;
	void blitFeed(SDL_Surface *screen);
	void blitFeedUnder(SDL_Surface *screen);
	void drawFeedIso(SDL_Surface *screen, const SDL_Rect &picture);
	void blitFeedOver(SDL_Surface *screen);
	/// The Live command feed's HUD: the game's panel in the drone's window (placeHudPanel), or back where the game had it.
	void placeHudPanel();
	void restoreHudPanel();
	void drawFeedDoll(BattleUnit *unit);
	void updateFeedInventory(BattleUnit *unit);
	void feedInventoryMouse(Action *action, int x, int y);
	void filterDrone(SDL_Surface *screen, const SDL_Rect &picture);
	void markSoldiers(SDL_Surface *screen, const SDL_Rect &picture);
	void drawFeedWindow(SDL_Surface *screen, const SDL_Rect &frame, Uint8 borderColour);
	int feedWrite(SDL_Surface *screen, const std::string &text, int x, int y, Uint8 colour, int room = 0, bool backed = false);
	bool handleFeedMouse(Action *action);
	bool handleFeedKey(Action *action);
	bool feedWithoutMap(Action *action);
	void pressFeedButton(int index);
	void updateFeedSquad();
	void drawFeedSquad(SDL_Surface *screen);
	/// The Live command feed's hit log tab: the battle's log, wrapped, the newest at the foot.
	void drawFeedHitLog(SDL_Surface *screen);
	void feedSquadMouse(int x, int y, int wheel, bool leftPress);
	void releaseFeedItem();
	BattleUnit *feedLookedUnit() const;
	void flyFeedTo();

	void refreshSquad();
	/// Lays out the squad buttons that are in use.
	void layoutTopBar();
	/// Under a display filter that bends the picture, the top bar and what sits under it pulled in from the corners (see applyBendInset).
	int _bendInset[2] = { 0, 0 };
	void applyBendInset();
	/// The soldier card's and the map camera's row: under the top bar, lower with it pulled in (see applyBendInset).
	int readinessInset() const;
	int cardY() const;
	/// Scrolls the squad buttons.
	void scrollSquad(int step);
	/// Moves the soldier card (and soldier cam) on to the next or previous soldier: the wheel over the squad bar.
	void browseSquad(int step, double cursorX, double cursorY);
	/// How a squad member is: ready, dead, unconscious, controlled, zombie.
	SquadState squadState(const BattleUnit *unit) const;
	/// Draws the icon for a fallen or turned squad member.
	void drawSquadIcon(Surface *icon, SquadState state);
	/// Keeps the top bar in sync with the game.
	void updateTopBar(BattleUnit *selected);
	/// Which of our buttons is at this canvas point?
	TextButton *buttonAt(double x, double y) const;
	/// Acts on a click on one of our buttons.
	void buttonClicked(TextButton *button, Action *action);
	/// Selects a soldier from the squad bar.
	void selectUnit(BattleUnit *unit);
	/// Hands the 3D view the visible enemies to mark, and our own wounded (setting "Wounded markers").
	void updateEnemyMarkers();
	/// Has the soldier a clear line to an enemy the squad sees and he doesn't (setting "Enemy markers": its yellow)?
	bool clearLineOfFire(BattleUnit *viewer, BattleUnit *enemy) const;
	/// Where a visible enemy button goes in full 3D: in a column at the right, those showing centred on the view's height.
	void enemyButtonPlace(int index, int &x, int &y) const;
	/// Is a point on the canvas on a visible enemy button where full 3D draws it?
	bool onEnemyButton(int index, double canvasX, double canvasY) const;
	/// Draws the visible enemy buttons, with their numbers, in their full 3D place.
	void drawEnemyButtons(SDL_Surface *target);

	// ---- setting "Enemy markers": which of the enemies only the squad sees are in a clear line of fire ----

	/// An enemy's last line-of-fire answer (see clearLineOfFire), and what it was for.
	struct LineOfFireAnswer
	{
		const BattleUnit *viewer = nullptr; // the soldier looked through,
		Position from, to;                  // where he and the enemy stood,
		int direction = -1;                 // the way he faced;
		Uint32 time = 0;                    // when it was worked out (SDL ticks)
		bool clear = false;                 // and the answer
	};
	std::unordered_map<const BattleUnit*, LineOfFireAnswer> _lineOfFire; // per enemy marked green or yellow now

	// ---- setting "Damage numbers" ----

	FirstPerson::DamageNumbers _damageNumbers;         // the hits whose numbers rise over the units hit now
	std::unique_ptr<FirstPersonKillFeed> _killFeed;    // the battle's latest kills and knockouts (setting "Kill feed")
	/// Each frame, in either view: drops the numbers that have had their time, hands the rest to the 3D
	/// view, and has the map redrawn while it shows them (it draws only when something changes).
	void updateDamageNumbers(Uint32 now);

	// =====================================================================================
	// What happens to the soldier: hurt, burning, down, breakdowns
	// (FirstPersonModeSoldierStates.cpp)
	// =====================================================================================

	// ---- getting hurt ----

	const BattleUnit *_healthWatchedUnit = nullptr; // the unit whose health we watch
	int _lastHealth = 0;                            // its health last frame
	Uint32 _hurtStart = 0;                          // when the last red flash started
	float _hurtAmount = 0.0f;                       // how strong it is (0..1)
	int _lastHeartbeat = -1;                        // the last heartbeat that thumped
	Uint32 _nearMissSeen = 0;                       // the last near miss we reacted to
	Uint32 _glassBreakSeen = 0;                     // the last window glass breaking we heard (see checkGlassBreak)

	/// Flashes red when the soldier we look through is hurt.
	void checkHurt(BattleUnit *unit, Uint32 now);
	/// The purple haze at the view's edges for a unit under our mind control, breathing (0 for any other).
	float controlHaze(const BattleUnit *unit, Uint32 now) const;
	/// Reacts to an enemy shot whizzing past close by.
	void checkNearMiss();
	/// Window glass broke in sight: heard, from its side.
	void checkGlassBreak();

	// ---- on fire: the view in flames, a flare-up and a banner when the soldier catches fire ----

	const BattleUnit *_burningWatchedUnit = nullptr; // the unit whose fire we watch
	int _lastFireTurns = 0;                          // the turns of fire it had last frame (more now: it caught fire)
	Uint32 _burningBannerUntil = 0;                  // until when the BURNING banner shows

	/// Shows the soldier on fire, and catching fire.
	void checkBurning(BattleUnit *unit, Uint32 now);

	// ---- going down (killed, unconscious, taken over, turned into a zombie): the view stays
	// with the soldier a moment ----

	enum FallKind { FALL_KILLED, FALL_UNCONSCIOUS, FALL_CONTROLLED, FALL_PANIC, FALL_BERSERK, FALL_ZOMBIE };
	BattleUnit *_deathUnit = nullptr;      // the soldier who went down (null: none)
	bool _deathBurst = false;              // ... killed by a burst (setting "Obliteration"): the feed held, then black (see BurstFreezeAfter)
	Uint32 _cameraBurstAt = 0;             // when the soldier looked through burst (0: not): the feed held from shortly after, before the game has them dead
	struct CameraBurst { BattleUnit *unit = nullptr; float away[3] = {}; int burn = 0; bool hot = false, blast = false; } _cameraBurst; // ... their body's burst, made as the feed is held (see deathCam)
	bool _burstBeforeQuick = false;        // ... and with "Quick deaths", the held picture stays in the view a while before it goes on (see deathCam)
	const BattleUnit *_cardBurstUnit = nullptr; // a soldier who burst while the camera card showed them (null: none): its picture held, then black
	Uint32 _cardBurstAt = 0;               // ... when (see updateSoldierCard)
	Text *_txtNoVideo = nullptr;           // the black feed's tag: NO VIDEO, green, up top
	Uint8 _cardSignalColor = 0;            // the card's SIGNAL LOST colour (the interface's; its NO VIDEO is green)
	Uint32 _deathStart = 0;                // when the view started showing it
	double _deathEyeZ = 0.0;               // the eye height they fell from (a zombie gets up to about it again)
	FallKind _fallKind = FALL_KILLED;      // what happened to them
	bool _allSoldiersLost = false;         // that was the last soldier standing
	Text *_txtFallName = nullptr;          // whose camera it was, under the banner
	Uint32 _afterFallStart = 0;            // the next soldier's view coming in out of the static or the colour
	FallKind _afterFallKind = FALL_KILLED; // what the next soldier's view comes in out of
	Uint32 _afterFallTime = 0;             // ...over this long

	/// Stays with a soldier who went down a moment; true while it's showing.
	bool deathCam(Uint32 now, double elapsedSeconds);

	// ---- setting "Burst sound freeze": the sound of the blow that burst the soldier looked through stutters, then stops ----

	Uint32 _burstSoundAt = 0;              // when they burst, the blow's sound not heard yet this frame (0: none awaited)
	std::vector<int> _frameSounds;         // the channels of this frame's battle sounds, in order (the last for a burst right after it)

	/// The blow's sound, on its channel, stutters for what is left of BurstSoundSilentAt.
	void freezeBurstSound(int channel, Uint32 now);
	/// Each frame: a burst whose blow sounded before it takes that sound; the stutter stops with the 3D view.
	void settleBurstSound(Uint32 now);

	// ---- setting "Quick deaths": the soldier looked through going down falls on their helmet
	// camera card while the view goes on to the next soldier at once ----

	const BattleUnit *_deathFeedUnit = nullptr;  // the soldier whose fall plays on the card (null: none)
	Uint32 _deathFeedStart = 0;                  // when they went down
	FallKind _deathFeedKind = FALL_KILLED;       // killed or knocked out
	bool _deathFeedBurst = false;                 // ... blown apart (setting "Obliteration"): the card's feed held, then black (see aimDeathFeed)
	double _deathFeedEye[3] = {};                // the eye they fell from, in voxels...
	double _deathFeedYaw = 0.0;                  // ...the way they looked...
	double _deathFeedPitch = 0.0;                // ...and how far up or down
	BattleUnit *_quickNextSoldier = nullptr;     // the soldier the view went on to (selected once the game is free; null: none)

	/// Hands the view over at once: the fall goes on the soldier's card, the view to the next soldier.
	void quickHandOver(BattleUnit *unit, Uint32 now);
	/// The next soldier of ours standing after this one, in the squad's order (null: none).
	BattleUnit *nextStandingSoldier(const BattleUnit *after) const;
	/// Points the card's camera through the falling soldier's eyes, at this moment of their fall.
	void aimDeathFeed(FirstPersonView *camera, Uint32 now);

	// ---- the aliens' turn cameras (setting "Aliens' turn cameras"): the view cuts to the soldier
	// who sees the alien acting (the nearest), or to one of ours firing back; a soldier shot at,
	// hit or taken over pops up a small camera (the soldier card's). With the aliens' turn on
	// the map, the soldier the view would cut to pops up a camera too ----

	BattleUnit *_alienTurnCamera = nullptr;               // whose eyes the view looks through on the aliens' turn (null: the last soldier)
	bool _alienTurnCamerasRan = false;                    // they ran this aliens' turn (the player's turn then starts with the view afresh)
	Uint32 _alienTurnCameraSince = 0;                     // when the view cut to them
	const BattleUnit *_alienTurnWatched = nullptr;        // the alien the view last turned to...
	Position _alienTurnWatchedTile = Position(-1, -1, -1); // ...where it stood then (the view turns to it again when it moves on)
	const BattleUnit *_alertUnit = nullptr;               // the soldier the popped-up camera shows
	const BattleUnit *_alertLookAt = nullptr;             // the unit it looks at (null: the way the soldier faces)...
	double _alertLookPoint[3] = { 0.0, 0.0, 0.0 };        // ...where: its chest, followed only while the squad sees it (see popUpCamera)
	Uint32 _alertSince = 0;                               // since when (SDL ticks)
	Uint32 _alertUntil = 0;                               // until when
	std::string _alertText;                               // why ("TARGETED", "HIT") as a string id, shown as their status; empty: their own status
	std::unordered_map<const BattleUnit*, std::pair<int, int>> _alertWatch; // each soldier of ours last frame: health less stun, and side (-1: down)
	/// The aliens' turn in 3D: whose eyes the view looks through (null: the last soldier), and the cameras that pop up.
	BattleUnit *alienTurnCamera(Uint32 now);
	/// The aliens' turn on the map: the cameras that pop up, among them whoever the 3D view would cut to.
	void alienTurnMapCameras(Uint32 now);
	/// Pops up the camera of a soldier of ours who was hit, taken over or went down since the last frame.
	void watchSquad(Uint32 now);
	/// The shot in flight: who fired it and at whom (null: none); a soldier of ours an alien shoots at pops up their camera.
	void watchShot(Uint32 now, BattleUnit *&shooter, BattleUnit *&shotAt);
	/// The soldier of ours nearest a unit who sees it (null: none).
	BattleUnit *nearestSpotter(const BattleUnit *unit) const;
	/// Cuts the aliens' turn view to a soldier, looking at a unit.
	void cutAlienTurnCamera(BattleUnit *soldier, const BattleUnit *lookAt, Uint32 now);
	/// Pops up the small camera on a soldier for a few seconds, with why (a string id; empty: their own status), looking at a unit.
	void popUpCamera(const BattleUnit *soldier, const std::string &why, Uint32 now, const BattleUnit *lookAt = nullptr);
	/// Puts up what happened to the soldier, and whose camera it is.
	void showFallBanner(FallKind kind, const std::string &title, const std::string &name);

	// ---- a soldier's breakdown at the start of the turn (panic, berserk): the view washes out
	// meanwhile ----

	BattleUnit *_breakdownUnit = nullptr;               // the soldier breaking down (null: none)
	bool _breakdownBerserk = false;                     // berserk (else panic)
	Uint32 _breakdownStart = 0;                         // when the view started showing it (0: not yet)
	bool _breakdownShot = false;                        // a shot was in the air last frame (each new one flashes red)
	Uint32 _breakdownFlash = 0;                         // when the last red flash (a berserk shot) started
	std::unordered_map<const BattleUnit*, std::pair<int, bool>> _breakdownTurns; // who broke down in which turn, berserk or not (their camera says so)

	/// Shows a soldier's breakdown through their eyes; true while it's showing.
	bool breakdownCam(Uint32 now, double elapsedSeconds);
	/// Takes a breakdown's banner down, and forgets it (or keeps it to show again).
	void endBreakdown(bool forget = true);

	// =====================================================================================
	// VR mode (FirstPersonModeVr.cpp): the head looks (the shell's, or the desktop's stand-in:
	// the mouse), the soldier turns after it by the game's rules, the eyes and the HUD are drawn
	// =====================================================================================

	static FirstPersonMode *_vrCurrent;    // the mode VR's calls go to (the battlescape screen made last, while it lives)
	FirstPerson::VrPose _vrHead = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } }; // the head's pose this frame (the shell's, or the stand-in's)
	bool _vrShellHead = false;              // the shell feeds the head's pose (vrSetHeadPose); else the desktop's stand-in
	Uint32 _vrShellHeadAt = 0;              // when it last did (SDL ticks)
	double _vrYawOffset = 0.0;              // degrees: the world's yaw (0 east, 90 south) the headset's forward (-z) points along
	float _vrHeadReference[3] = {};         // the head's place at the last recentring, metres: there the eye is the soldier's own
	double _vrStandInYaw = 0.0;             // the desktop's stand-in head: how far the mouse turned it right, degrees
	double _vrStandInPitch = 0.0;           // ...and up
	double _vrSoldierEye[3] = {};           // this frame: the soldier's own eye (see vrPlaceEye), voxels
	double _vrHeadOffset[3] = {};           // this frame: the head's move from it, voxels (at most VrHeadReach, stopped short of walls)
	bool _vrWasOn = false;                  // VR mode was on last frame (off now: the view's camera goes back to its yaw and pitch)
	// the hands (the shell's, see vrSetHands; or the desktop's stand-in: the mouse aims the right one, see vrStandIn)
	FirstPerson::VrPose _vrRightAim = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } }; // the right hand's aim pose (its -z the way it points)
	FirstPerson::VrPose _vrRightGrip = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } }; // ...its grip pose (where it holds the weapon)
	FirstPerson::VrPose _vrLeftAim = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };  // the left hand's aim pose
	bool _vrRightAimOk = false, _vrRightGripOk = false, _vrLeftAimOk = false; // ...which of them are tracked
	bool _vrLeftGripHeld = false;           // the left grip held: two-handed aim (the barrel from the right hand through the left)
	Uint32 _vrShellHandsAt = 0;             // when the shell last gave the hands (SDL ticks); 0 never
	bool _vrHandsGiven = false;             // ...since the last vrRenderEyes (else its hand pose, the earlier hook, stands in)
	double _vrStandInAimYaw = 0.0;          // the desktop's stand-in right hand: how far the mouse turned it right, degrees
	double _vrStandInAimPitch = 0.0;        // ...and up
	double _vrTurnAxis = 0.0;               // the right stick's sideways push from the shell (see vrSetTurnAxis), -1 .. 1
	Uint32 _vrTurnAxisAt = 0;               // ...when it was last given (SDL ticks): while fresh, the turn keys don't turn
	bool _vrTurnAxisSnapped = false;        // ...snap turning: it snapped, and must come back under half-way before the next
	double _vrBodyYaw = 0.0;                // the soldier's way (degrees, 0 east, 90 south): only the right stick turns it, the world with it
	Uint32 _vrArcWarned = 0;                // when the soldier was last said to be unable to fire outside his arc (SDL ticks)
	struct VrRifle
	{
		bool held = false;                  // a right hand holds it (else the weapon is where the flat view has it, aiming with the head)
		double grip[3] = {};                // where the hand holds it, voxels
		double muzzle[3] = {};              // its muzzle, voxels: the laser, the aim and our shots start there
		double ahead[3] = {}, up[3] = {}, right[3] = {}; // its barrel's way, its up and its right (unit vectors, true proportions)
		double aimGrid[3] = {};             // its barrel's way in the voxel grid (a unit vector): the aim's (see aimRay)
	};
	VrRifle _vrRifle;                       // the weapon in the right hand, this frame (see vrUpdateRifle)
	double _vrMuzzleAhead = 1.5;            // how far its muzzle is ahead of the hand along the barrel, voxels (as the weapon's model last had it)
	bool _vrHandHeld = false;               // while drawing the weapon for the hand (see updateWeaponInHand): in the hand's space, not the head's
	bool _vrModelInHand = false;            // the weapon's model this frame is for the right hand (else for the head: see vrHeldFrame)
	Surface *_vrHud = nullptr;              // the HUD as its own picture (see vrComposeHud): our overlays, transparent where empty
	SDL_Color _vrHudPalette[256];           // its palette (the state's)

	/// The start of a frame in VR mode: the stand-in head moved on (the mouse, the lean keys), comfort, the head's look.
	void vrBeginFrame(double elapsedSeconds);
	/// The desktop's stand-in head and hands this frame: the head turned by the look keys, leaning with the lean keys; the
	/// right hand aimed by the mouse (see turnByMouse); the right button held, the left hand two-handed where the head looks.
	void vrStandIn(double elapsedSeconds);
	/// The weapon in the right hand this frame: its grip, barrel and muzzle in the world (see _vrRifle); none without a hand.
	void vrUpdateRifle(BattleUnit *unit);
	/// Does the weapon in the right hand aim (VR, a hand tracked)?
	bool vrRifleAims() const { return _vrRifle.held && vrOn(); }
	/// A ray from the weapon's muzzle, off its barrel by tangents to its right and up (a round's spread): its way in the voxel grid.
	void vrRifleRay(double tangentRight, double tangentUp, double origin[3], double direction[3]) const;
	/// The soldier's way turned by the right stick this frame (smooth), and his facing after it by the game's rules.
	void vrFaceBody(BattleUnit *unit, double elapsedSeconds);
	/// A turn key pressed in VR: a snap turn when snap turning, the shell's stick not turning (held keys turn smoothly).
	void vrTurnKey(int direction);
	/// Does the shell's stick turn now (given lately: the turn keys then don't)?
	bool vrTurnAxisFresh() const;
	/// Turns the soldier's way (and the world with it) by so many degrees as the rules let it go this frame.
	void vrTurnBody(BattleUnit *unit, double degrees);
	/// Is a tile within the soldier's front arc (what he sees by the game's rules: a shot there needs no turn)?
	bool vrInArc(const BattleUnit *unit, const Position &tile) const;
	/// Says (at most every two seconds) that the soldier can't fire outside his arc.
	void vrWarnArc();
	/// The way the movement keys walk: the soldier's way in VR (see _vrBodyYaw), else where the view looks; degrees.
	double moveYawDegrees() const;
	/// The view looks the way the head does (its axes in the world), without moving the eye.
	void vrApplyHeadAxes();
	/// Places the eye in VR: the soldier's own (no bob, lunge, dip or keys' lean), moved as the head moved, short of walls.
	void vrPlaceEye(BattleUnit *unit);
	/// Moves the eye from the soldier's as the head moved since the recentring, short of walls (vrPlaceEye; again when drawing).
	void vrMoveHead(BattleUnit *unit);
	/// A direction in the headset's space (x right, y up, z back) as the world has it (true proportions: x east, y south, z up).
	void vrToWorld(const double tracking[3], double world[3]) const;
	/// A pose's axes in the world: forward, right and up.
	void vrAxes(const float orientation[4], double forward[3], double right[3], double up[3]) const;
	/// An eye of the shell's (or the stand-in's) as the 3D view's camera for it.
	void vrEyeCamera(const FirstPerson::VrEyeView &view, FirstPersonEyeCamera &camera) const;
	/// The desktop stand-in's two eyes: the stand-in head's, an eye distance apart, with a Quest 3's fields of view.
	void vrStandInViews(FirstPerson::VrEyeView views[2]) const;
	/// Makes the HUD's own picture for this frame (see _vrHud).
	void vrComposeHud();
	/// The desktop's VR preview: both eyes side by side on the screen, the HUD over each at its depth.
	void vrBlitPreview(SDL_Surface *screen);
	/// Our overlays (and with them the visible enemy buttons) onto a surface the screen's size: the screen, or the HUD's picture.
	void drawOverlays(SDL_Surface *target, bool forHud, bool composing);
	/// Does VR draw both eyes now (the desktop's preview, or the shell's): the weapon in hand goes into them, not onto the screen?
	bool vrEyesDrawn() const;
	/// Where the hand's space is in the world, for VR's weapon in hand: the head's, as the eyes have it (or a hand's pose, the hook).
	void vrHeldFrame(const FirstPerson::VrEyeView views[2], const FirstPerson::VrPose *hand, FirstPersonHeldFrame &frame) const;
};

}

// Thanks mom and dad! You were the ones who exposed me to my first comp.
