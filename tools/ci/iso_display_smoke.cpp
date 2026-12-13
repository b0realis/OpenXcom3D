#include "Engine/Palette.h"
#include "Savegame/BattleItem.h"
#include "Savegame/Tile.h"
#include "FirstPerson/FirstPersonHudIcons.h"
// Tests the real view-to-display handoff without original game assets.
// Run with check_iso_display.py after building the patched engine.
#include "FirstPerson/FirstPersonView.h"
#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonGpu.h"
#include "FirstPerson/FirstPersonViewShared.h"
#include <thread>
#include <chrono>
#include "Engine/Exception.h"
#include "Engine/Options.h"
#include "Mod/Mod.h"
#include "Mod/Unit.h"
#include "Mod/Armor.h"
#include "Mod/RuleInventory.h"
#include "Mod/RuleItem.h"
#include "Savegame/BattleUnit.h"
#include "Savegame/SavedBattleGame.h"
#include "Engine/Language.h"
#include "Engine/Game.h"
#include "Engine/Font.h"
#include "Engine/FileMap.h"
#include "FirstPerson/FirstPersonDamageNumbers.h"
#include <type_traits>
#include <cmath>
#undef main
#include <iostream>
#include <stdexcept>
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#endif

using namespace OpenXcom;

// Defined beside the game's main(), which this executable replaces.
namespace OpenXcom { Exception::Exception(const std::string &message) : std::runtime_error(message) {} }

// Set up the finished-frame state normally supplied by gpuPresent, without a battle.
// Explicit instantiation permits test access without changing the production class.
template<class Tag, typename Tag::Type Value> struct Access
{
	friend typename Tag::Type member(Tag) { return Value; }
};
#define FIELD(Name, TypeName) \
	struct Name { using Type = TypeName FirstPersonView::*; friend Type member(Name); }; \
	template struct Access<Name, &FirstPersonView::Name>
FIELD(_gpuPresenting, int);
FIELD(_hasCardPicture, bool);
FIELD(_cardPicture, std::vector<Uint32>);
FIELD(_hasTrueColor, bool);
FIELD(_hasLightShafts, bool);
FIELD(_trueColor, std::vector<Uint32>);
FIELD(_rayColors, std::vector<Uint8>);
FIELD(_smokeVeil, std::vector<Uint8>);
FIELD(_ownColours, std::vector<Uint8>);
FIELD(_unitVeil, std::vector<Uint8>);
FIELD(_isoFullShown, std::vector<Uint32>);
FIELD(_particles, FirstPersonParticles);
FIELD(_save, SavedBattleGame*);
FIELD(_depthBuffer, std::vector<float>);
FIELD(_obliterated, std::unordered_set<const BattleUnit*>);
using PointerGrid = BattleUnit *[7][7];
FIELD(_pointerUnits, PointerGrid);
FIELD(_isoOwnerX, int);
FIELD(_isoOwnerY, int);
FIELD(_isoOwnerWidth, int);
FIELD(_isoOwnerHeight, int);
#undef FIELD
struct FillBackground { using Type = void (FirstPersonView::*)(Uint8); friend Type member(FillBackground); };
template struct Access<FillBackground, &FirstPersonView::fillIsoBackground>;
struct PresentGpu { using Type = void (FirstPersonView::*)(Uint8); friend Type member(PresentGpu); };
template struct Access<PresentGpu, &FirstPersonView::gpuPresent>;
struct FinishColours { using Type = void (FirstPersonView::*)(); friend Type member(FinishColours); };
template struct Access<FinishColours, &FirstPersonView::finishIsoTurnedColours>;
struct HitboxOpacity { using Type = float (FirstPersonView::*)(Uint32) const; friend Type member(HitboxOpacity); };
template struct Access<HitboxOpacity, &FirstPersonView::unitHitboxOpacity>;
struct HitboxUnit { using Type = bool (FirstPersonView::*)(const BattleUnit*) const; friend Type member(HitboxUnit); };
template struct Access<HitboxUnit, &FirstPersonView::hitboxForUnit>;
struct FindPointer { using Type = void (FirstPersonView::*)(); friend Type member(FindPointer); };
template struct Access<FindPointer, &FirstPersonView::findUnitAtPointer>;
struct DrawParticles { using Type = void (FirstPersonView::*)(); friend Type member(DrawParticles); };
template struct Access<DrawParticles, &FirstPersonView::drawParticles>;
template<class Tag, auto Value> struct AutoAccess { friend auto member(Tag) { return Value; } };
struct ArtTiles { friend auto member(ArtTiles); };
template struct AutoAccess<ArtTiles, &FirstPersonView::_isoArt>;
struct PreparedTiles { friend auto member(PreparedTiles); };
template struct AutoAccess<PreparedTiles, &FirstPersonView::_isoPreparedTiles>;
struct SpriteOwners { friend auto member(SpriteOwners); };
template struct AutoAccess<SpriteOwners, &FirstPersonView::_isoSpriteOwners>;
struct PrepareOwners { friend auto member(PrepareOwners); };
template struct AutoAccess<PrepareOwners, &FirstPersonView::prepareIsoSpriteOwners>;
struct ProjectPoint { friend auto member(ProjectPoint); };
template struct AutoAccess<ProjectPoint, &FirstPersonView::projectToScreen>;
struct RecordVoxel { friend auto member(RecordVoxel); };
template struct AutoAccess<RecordVoxel, &FirstPersonView::recordVoxelUnit>;
struct ReplayDrawList { friend auto member(ReplayDrawList); };
template struct AutoAccess<ReplayDrawList, &FirstPersonView::replayDrawList>;
struct BeginGpuEffects { friend auto member(BeginGpuEffects); };
template struct AutoAccess<BeginGpuEffects, &FirstPersonView::gpuBeginEffects>;
struct DrawGpuEffects { friend auto member(DrawGpuEffects); };
template struct AutoAccess<DrawGpuEffects, &FirstPersonView::gpuDrawEffects>;
struct DrawList { friend auto member(DrawList); };
template struct AutoAccess<DrawList, &FirstPersonView::_drawList>;
struct DrawVoxels { friend auto member(DrawVoxels); };
template struct AutoAccess<DrawVoxels, &FirstPersonView::drawVoxelUnit>;
struct FinishVoxels { friend auto member(FinishVoxels); };
template struct AutoAccess<FinishVoxels, &FirstPersonView::finishVoxelJobs>;
struct VoxelSplats { friend auto member(VoxelSplats); };
template struct AutoAccess<VoxelSplats, &FirstPersonView::_voxelSplats>;
struct GpuRecording { friend auto member(GpuRecording); };
template struct AutoAccess<GpuRecording, &FirstPersonView::_gpuRecording>;
struct GpuOnly { friend auto member(GpuOnly); };
template struct AutoAccess<GpuOnly, &FirstPersonView::_gpuRecordOnly>;
struct Palettes { friend auto member(Palettes); };
template struct AutoAccess<Palettes, &Mod::_palettes>;
struct ItemType { friend auto member(ItemType); };
template struct AutoAccess<ItemType, &RuleItem::_battleType>;
struct TileCache { friend auto member(TileCache); };
template struct AutoAccess<TileCache, &Tile::_cache>;
struct TileViews { friend auto member(TileViews); };
template struct AutoAccess<TileViews, &FirstPersonView::_tileViews>;
struct TileFlags { friend auto member(TileFlags); };
template struct AutoAccess<TileFlags, &FirstPersonView::_tileFlags>;
struct Colours { friend auto member(Colours); };
template struct AutoAccess<Colours, &FirstPersonView::_colors>;
struct TileLights { friend auto member(TileLights); };
template struct AutoAccess<TileLights, &FirstPersonView::_tileLights>;
struct BurstPieces { friend auto member(BurstPieces); };
template struct AutoAccess<BurstPieces, &FirstPersonView::burstPieces>;
struct MuzzleBubbles { friend auto member(MuzzleBubbles); };
template struct AutoAccess<MuzzleBubbles, &FirstPersonView::spawnMuzzleBubbles>;
struct MarkerSpots { friend auto member(MarkerSpots); };
template struct AutoAccess<MarkerSpots, &FirstPersonView::_markerSpots>;
struct DrawMarkers { friend auto member(DrawMarkers); };
template struct AutoAccess<DrawMarkers, &FirstPersonView::drawMarkers>;
struct FlightDissolve { friend auto member(FlightDissolve); };
template struct AutoAccess<FlightDissolve, &FirstPersonView::finishFlightDissolve>;
struct Eye { friend auto member(Eye); };
template struct AutoAccess<Eye, &FirstPersonView::_eye>;
struct HalfFov { friend auto member(HalfFov); };
template struct AutoAccess<HalfFov, &FirstPersonView::_halfFovTangent>;
struct IsoCentre { friend auto member(IsoCentre); };
template struct AutoAccess<IsoCentre, &FirstPersonView::_isoCentre>;
struct DamageDraw { friend auto member(DamageDraw); };
template struct AutoAccess<DamageDraw, &FirstPersonView::drawDamageNumbers>;
struct GameMod { using Type = Mod* Game::*; friend Type member(GameMod); };
template struct Access<GameMod, &Game::_mod>;
struct ModFonts { friend auto member(ModFonts); };
template struct AutoAccess<ModFonts, &Mod::_fonts>;
template<class R, class C, class First, class... Rest> First firstArgument(R (C::*)(First, Rest...));



static void require(bool condition, const char *message)
{
	if (!condition) throw std::runtime_error(message);
}

// Real font raster and camera projection; SDL's dummy drivers need neither a window nor audio hardware.
static void checkDamageLabels(const std::string &dataFolder)
{
	Options::setDataFolder(dataFolder + "/");
	FileMap::clear(false,false);
	SDL_putenv(const_cast<char*>("SDL_VIDEODRIVER=dummy"));
	SDL_putenv(const_cast<char*>("SDL_AUDIODRIVER=dummy"));
	Options::displayWidth=Options::baseXResolution=320;
	Options::displayHeight=Options::baseYResolution=200;
	Options::useOpenGL=Options::fullscreen=false;
	Options::audioSampleRate=22050; Options::audioBitDepth=16; Options::audioChunkSize=512;
	Game game("Damage number regression");
	Mod *mod=new Mod; game.*member(GameMod{})=mod;
	Font *font=new Font; font->loadTerminal(); (mod->*member(ModFonts{}))["FONT_SMALL"]=font;
	SDL_Color palette[256] = {};
	for(int c=1;c<256;++c) palette[c].r=palette[c].g=palette[c].b=c;
	palette[200]={255,0,0,0}; palette[201]={0,0,255,0}; palette[202]={200,0,255,0};
	palette[203]={255,255,255,0}; palette[204]={255,128,0,0};
	for(int width:{320,1000,1920})
	{
		FirstPersonView view(&game,width,width*9/16,0,0);
		view.setPalette(palette); view.setPointer(-1,-1,0);
		int cases=0;
		for(double turn:{0.0,90.0,180.0,270.0,37.0}) for(double tilt:{0.0,-10.0,25.0}) for(bool art:{false,true})
		{
			view.setIsoScale(320,180,width/320.0); view.setIsoVoxelArt(art);
			view.setIsoTurn(turn); view.setIsoTilt(tilt); view.setIsoCamera(144,58,0,0,0);
			const double head[3]={8,8,18}; double x=0,y=0,depth=0;
			require((view.*member(ProjectPoint{}))(head,x,y,depth),"Damage head did not project");
			FirstPerson::DamageNumbers hits;
			hits.add(head,0,25,0,0,0,0,SDL_GetTicks()); view.setDamageNumbers(&hits);
			SDL_FillRect(view.getSurface(),nullptr,0);
			view.lock(); (view.*member(DamageDraw{}))(); view.unlock();
			int left=width,right=-1,bottom=-1;
			for(int py=0;py<view.getHeight();++py) for(int px=0;px<width;++px) if(view.getPixel(px,py))
				{left=std::min(left,px);right=std::max(right,px);bottom=std::max(bottom,py);}
			require(right>=left,"Damage number missing in a 3DIso rotation/art/resolution");
			require(std::abs((left+right)/2.0-x)<width/320.0*2 && bottom<y,"Damage number was not centred above the head");
			FirstPerson::DamageNumbers hidden;
			hidden.add(head,1,25,0,0,0,0,SDL_GetTicks()); view.setDamageNumbers(&hidden);
			SDL_FillRect(view.getSurface(),nullptr,0);
			view.lock(); (view.*member(DamageDraw{}))(); view.unlock();
			for(int py=0;py<view.getHeight();++py) for(int px=0;px<width;++px)
				require(view.getPixel(px,py)==0,"Damage label revealed a hidden map level");
			++cases;
		}
		view.setDamageNumbers(nullptr);
		std::cout<<"ISO_DAMAGE_LABELS_OK: "<<width<<" pixels; "<<cases<<" rotation/tilt/art cases; native glyphs, head alignment, level visibility"<<std::endl;
	}
}

// Compare the actual marker raster at map resolution and display resolutions, including
// a fractional scale. The camera zoom changes its anchor, not the size of this UI artwork.
static void checkMarkerScale()
{
	struct Picture { int width, height; std::vector<Uint8> pixels; };
	auto capture = [](FirstPersonView &view) {
		SDL_FillRect(view.getSurface(), nullptr, 0);
		view.lock(); (view.*member(DrawMarkers{}))(); view.unlock();
		int left=view.getWidth(), top=view.getHeight(), right=-1, bottom=-1;
		for (int y=0;y<view.getHeight();++y) for (int x=0;x<view.getWidth();++x)
			if (view.getPixel(x,y)) { left=std::min(left,x);top=std::min(top,y);right=std::max(right,x);bottom=std::max(bottom,y); }
		require(right >= left && bottom >= top, "Marker disappeared");
		Picture picture{right-left+1,bottom-top+1,{}};
		for (int y=top;y<=bottom;++y) for(int x=left;x<=right;++x) picture.pixels.push_back(view.getPixel(x,y));
		return picture;
	};
	auto prepare = [](FirstPersonView &view, int number, int stackSize, FirstPersonView::MarkerKind kind) {
		auto &colors=view.*member(Colours{});
		colors.tapeBlack=15;colors.marker=201;colors.markerSquadSeen=202;colors.markerLineOfFire=203;
		colors.markerWounded=204;colors.markerPassingOut=205;
		auto &spots=view.*member(MarkerSpots{});spots.clear();
		for(int stack=0;stack<stackSize;++stack)spots.push_back({{8,8,12},number+stack,kind,stack,stackSize});
	};
	for (int width : {320,640,1000,1920,2560})
	{
		FirstPersonView view(nullptr,width,width*9/16,0,0), base(nullptr,320,180,0,0);
		const double ratio=width/320.0;
		int cases=0;
		for (int rotation=0;rotation<5;++rotation) for(bool art:{false,true}) for(double zoom:{1.0,2.0})
		{
			const int number=rotation%3==0?1:rotation%3==1?12:123, stackSize=art?2:1;
			const auto kind=(FirstPersonView::MarkerKind)rotation;
			for(FirstPersonView *v:{&base,&view})
			{
				v->setIsoScale(320,180,v->getWidth()/320.0*zoom);
				v->setIsoTurn(rotation==4?37:rotation*90);v->setIsoTilt(rotation==4?25:0);
				v->setIsoVoxelArt(art);v->setIsoCamera(144,66,0,0,1);
				prepare(*v,number,stackSize,kind);
			}
			const auto reference=capture(base), actual=capture(view);
			if(std::abs(actual.width-reference.width*ratio)>1 || std::abs(actual.height-reference.height*ratio)>1)
			{
				std::cerr<<"MARKER_SCALE: "<<width<<"px; reference "<<reference.width<<"x"<<reference.height
					<<"; actual "<<actual.width<<"x"<<actual.height<<"; scale "<<ratio<<"\n";
				throw std::runtime_error("Display-resolution marker changed its relative size");
			}
			if(ratio==std::floor(ratio))
			{
				const int scale=(int)ratio;
				for(int y=0;y<actual.height;++y)for(int x=0;x<actual.width;++x)
					require(actual.pixels[y*actual.width+x]==reference.pixels[(y/scale)*reference.width+x/scale],
						"Marker digits, arrows, outline or stack spacing changed when scaled");
			}
			// Entire stacks remain visible even when the unit projects beyond any screen edge.
			for(int edge=0;edge<4;++edge)
			{
				view.setIsoCamera(144+(edge<2?(edge?1000:-1000):0),66+(edge>=2?(edge==3?1000:-1000):0),0,0,1);
				const auto clamped=capture(view);
				require(clamped.width==actual.width&&clamped.height==actual.height,"Marker stack clipped at a display edge");
			}
			++cases;
		}
		// 3DIso flight keeps the same resolution scale even though its camera is perspective.
		const double eye[3]={0,8,12};view.setFlightCamera(eye,0,0,1,1000,nullptr,1);
		prepare(view,12,1,FirstPersonView::MarkerSeen);
		const auto flight=capture(view);
		require(std::abs(flight.width-9*ratio)<=1&&std::abs(flight.height-13*ratio)<=1,"3DIso flight lost marker scale");
		// First-person uses its existing explicit UI scale, even with a high-resolution view.
		view.setUiScale(2);prepare(view,12,1,FirstPersonView::MarkerSeen);
		const auto fps=capture(view);require(fps.width==18&&fps.height==26,"First-person UI scale changed");
		// Returning to map-resolution rendering clears the display scale; no stale large markers.
		view.setIsoScale(width,view.getHeight(),1);view.setIsoTurn(0);view.setIsoTilt(0);
		view.setIsoCamera(width/2.0-16,view.getHeight()/2.0-24,0,0,1);
		const auto reset=capture(view);require(reset.width==9&&reset.height==13,"Map resolution retained display marker scale");
		std::cout<<"ISO_MARKER_SCALE_OK: "<<width<<"x"<<view.getHeight()<<"; "<<cases
			<<" rotation/art/zoom cases; 5 marker colors; digits/stack/outline; four edges; first person unchanged\n";
	}
}

// Exercise the real view's mode selection and pixel-based pointer lookup. The pointer grid
// stands in for the sprite/voxel renderer's output; no original art or battle save is needed.
static void checkHitboxes(FirstPersonView &view)
{
	Mod mod;
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR", 0);
	BattleUnit first(&mod, &rules, FACTION_PLAYER, 1, nullptr, &armor, nullptr, 0, nullptr);
	BattleUnit second(&mod, &rules, FACTION_PLAYER, 2, nullptr, &armor, nullptr, 0, nullptr);
	const int oldMode = Options::fpsHitboxes;
	auto opacity = [&](Uint32 tick) { return (view.*member(HitboxOpacity{}))(tick); };
	auto outlines = [&](const BattleUnit *unit) { return (view.*member(HitboxUnit{}))(unit); };
	auto &pixels = view.*member(_pointerUnits{});
	auto clearPointer = [&] { for (auto &row : pixels) for (auto &unit : row) unit = nullptr; };
	for (bool voxelArt : { false, true })
		for (double turn : { 0.0, 90.0, 180.0, 270.0, 37.0 })
			for (double tilt : { 0.0, -15.0, 25.0 })
			{
				view.setIsoVoxelArt(voxelArt);
				view.setIsoTurn(turn); view.setIsoTilt(tilt); view.setIsoCamera(100, 60, 0, 0, 0);
				view.setIsoExtras(FirstPersonView::IsoExtraOutlines);
				Options::fpsHitboxes = 0;
				require(opacity(0) == 0.0f && opacity(500) == 0.0f, "Off shows 3DIso hitboxes");
				Options::fpsHitboxes = 1;
				require(opacity(0) == 1.0f && opacity(500) < 0.001f && std::abs(opacity(250) - 0.5f) < 0.001f,
					"Blink became Always in a 3DIso pose/art style");
				Options::fpsHitboxes = 2;
				require(opacity(500) == 1.0f && outlines(&first) && outlines(&second), "Always filters a unit");
				Options::fpsHitboxes = 3;
				view.setPointer(view.getWidth() / 2, view.getHeight() / 2, 0);
				clearPointer(); pixels[3][3] = &first; pixels[3][4] = &second;
				(view.*member(FindPointer{}))();
				require(opacity(500) == 1.0f && outlines(&first) && !outlines(&second), "Aimed at ignored visible pointer unit");
				clearPointer(); pixels[3][3] = &second;
				(view.*member(FindPointer{}))();
				require(!outlines(&first) && outlines(&second), "Aimed at did not follow changed pointer target");
				view.setPointer(-10000, -10000, 0);
				require(!outlines(&second), "Hidden/HUD pointer retained a stale outline");
				view.setPointer(view.getWidth(), view.getHeight(), 0);
				require(!outlines(&second), "Pointer outside view retained a stale outline");
				view.setPointer(view.getWidth() / 2, view.getHeight() / 2, 0);
				clearPointer(); (view.*member(FindPointer{}))();
				require(!outlines(&first) && !outlines(&second) && !outlines(nullptr), "Empty picture kept an outline");
				view.setIsoExtras(0);
				require(opacity(0) == 0.0f, "Turned view ignored disabled outline extra");
			}
	const double eye[3] = { 0, 0, 20 };
	view.setFlightCamera(eye, 0, 0, 1, 1000, nullptr, 1);
	view.setAimedUnit(&first);
	require(opacity(500) == 1.0f && outlines(&first) && !outlines(&second), "First-person aimed hitboxes regressed");
	view.hideObliterated(&first);
	FirstPersonView resized(nullptr, 16, 16, 0, 0);
	resized.copyObliterationFrom(view);
	require((resized.*member(_obliterated{})).count(&first) == 1, "Resized/new view forgot an obliterated unit");
	(view.*member(_obliterated{})).clear();
	Options::fpsHitboxes = oldMode;
	std::cout << "ISO_HITBOX_MODES_OK: " << view.getWidth() << "x" << view.getHeight()
		<< "; 30 poses/art combinations; Off/Blink/Always/Aimed at; pointer changes and clearing; first person\n";
}

// Real burst generation, particle physics and CPU chunk rendering in every 3DIso pose.
// Terrain and lighting are controlled empty buffers; original unit artwork is not required.
// Load the shipped weapon rules, emit real particles, then project them through the real
// first-person and rotated isometric cameras. No original sprites or battle save are needed.
static void checkMuzzleBubbles(FirstPersonView &view, const std::string &rulesPath)
{
	Mod mod;
	YAML::YamlRootNodeReader rules(rulesPath);
	auto &table = const_cast<RuleFirstPerson &>(mod.getFirstPerson());
	table.load(rules["firstPerson"]);
	RuleItem harpoon("STR_JET_HARPOON", 0), cannon("STR_GAS_CANNON", 0);
	RuleItem dart("STR_DART_PISTOL", 0), rifle("STR_RIFLE", 0);
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(1, 1, 2); save.setDepth(1);
	view.*member(_save{}) = &save;
	require(view.muzzleBubbleCount(&harpoon) == 18 && view.muzzleBubbleCount(&cannon) == 162,
		"Shipped harpoon/cannon bubble counts are wrong");
	require(view.muzzleBubbleCount(&dart) == 0 && view.muzzleBubbleCount(&rifle) == 0
		&& view.muzzleBubbleCount(nullptr) == 0, "Another weapon gained bubble effects");
	const int oldParticles = Options::fpsParticles;
	const bool oldFlash = Options::fpsMuzzleFlash;
	Options::fpsParticles = 2; Options::fpsMuzzleFlash = true; view.setParticles(true);
	auto &particles = view.*member(_particles{}); particles.setAccepting(true);
	(view.*member(Colours{})).bubble = 64;
	view.setSmoothLighting(false);
	auto &lights = view.*member(TileLights{}); lights.resize(2);
	for (auto &light : lights) light = { 0, 0, true, false };
	auto &depth = view.*member(_depthBuffer{}); std::fill(depth.begin(), depth.end(), 1e9f);
	const float origin[3] = {8, 8, 12}, direction[3] = {50, 0, 0};
	auto emit = [&](const RuleItem *weapon) { return (view.*member(MuzzleBubbles{}))(weapon, origin, direction); };
	float harpoonSpeed = 0, harpoonSpread = 0;
	for (const RuleItem *weapon : { &harpoon, &cannon })
	{
		particles.clear(); require(emit(weapon), "Bubble weapon fell back to fire");
		require(particles.all().size() == (size_t)view.muzzleBubbleCount(weapon), "Wrong muzzle particle count");
		float speed = 0, spread = 0;
		bool largeBubble = false;
		bool pressureRing = false, fastCore = false, risingWake = false;
		for (const auto &p : particles.all())
		{
			require(p.kind == FirstPersonParticles::BUBBLE && p.group == FirstPersonParticles::EFFECT
				&& p.color == 64 && p.vel[0] > 0 && p.gravity < 0,
				"Muzzle burst contains fire/smoke or does not travel forward and rise");
			speed += p.vel[0]; spread += p.vel[1] * p.vel[1]; largeBubble = largeBubble || p.size > 4;
			pressureRing = pressureRing || (p.life < 0.4f && std::hypot(p.vel[1], p.vel[2]) > 30 && p.size >= 6);
			fastCore = fastCore || p.vel[0] > 80;
			risingWake = risingWake || p.life > 0.7f;
		}
		speed /= particles.all().size(); spread /= particles.all().size();
		if (weapon == &harpoon) { harpoonSpeed = speed; harpoonSpread = spread; require(!largeBubble, "Harpoon gained cannon bubbles"); }
		else require(speed > harpoonSpeed * 1.8f && spread > harpoonSpread * 2 && largeBubble
			&& pressureRing && fastCore && risingWake,
			"Gas cannon lost its brief pressure ring, fast core or rising wake");
		const auto first = particles.all().front(); particles.update(0.1f);
		require(particles.all().front().pos[0] > first.pos[0], "Bubble physics failed to advance");
		view.setIsoScale(320, 180, (double)view.getWidth() / 320);
		for (int camera = -1; camera < 5; ++camera)
		{
			if (camera < 0)
			{
				const double eye[3] = {0, 8, 12};
				view.setFlightCamera(eye, 0, 0, 1, 1000, nullptr, 1);
			}
			else
			{
				view.setIsoTurn(camera == 4 ? 37 : camera * 90); view.setIsoTilt(camera == 4 ? 25 : 0);
				view.setIsoCamera(144, 58, 0, 0, 1); view.setIsoExtras(FirstPersonView::IsoExtraEffects);
			}
			SDL_FillRect(view.getSurface(), nullptr, 0);
			view.lock(); (view.*member(DrawParticles{}))(); view.unlock();
			int shown = 0;
			for (int y=0;y<view.getHeight();++y) for (int x=0;x<view.getWidth();++x) if (view.getPixel(x,y)) ++shown;
			require(shown > 0, "Muzzle bubbles disappeared in first person or rotated 3DIso");
		}
		particles.update(0.32f);
		if (weapon == &cannon) require(!particles.all().empty() && particles.all().size() < (size_t)view.muzzleBubbleCount(weapon),
			"Pressure ring did not clear ahead of the rising wake");
		particles.update(1.2f); require(particles.all().empty(), "Muzzle bubbles did not expire");
	}
	for (const auto &aim : { std::array<float,3>{0,50,0}, {0,0,50}, {0,0,-50}, {0,0,0} })
	{
		particles.clear();
		require((view.*member(MuzzleBubbles{}))(&cannon, origin, aim.data()), "Gas jet failed for vertical/zero direction");
		for (const auto &p : particles.all()) for (int axis=0;axis<3;++axis)
			require(std::isfinite(p.pos[axis]) && std::isfinite(p.vel[axis]), "Gas jet generated invalid coordinates");
	}
	particles.clear();
	// Turning effects off suppresses the burst without restoring the old fire flash.
	Options::fpsMuzzleFlash = false; require(emit(&harpoon) && particles.all().empty(), "Flash setting ignored");
	Options::fpsMuzzleFlash = true; Options::fpsParticles = 0;
	require(emit(&cannon) && particles.all().empty(), "Particles off ignored");
	Options::fpsParticles = 2; view.setParticles(false);
	require(emit(&harpoon) && particles.all().empty(), "Inactive view emitted bubbles");
	view.setParticles(true); particles.setAccepting(false);
	require(emit(&cannon) && particles.all().empty(), "Disabled particle system accepted bubbles");
	particles.setAccepting(true);
	require(!emit(&dart) && !emit(&rifle) && particles.all().empty(), "Dart/rifle firing effect was replaced");
	save.setDepth(0);
	require(view.muzzleBubbleCount(&harpoon) == 0 && view.muzzleBubbleCount(&cannon) == 0
		&& !emit(&cannon) && particles.all().empty(), "Bubble replacement active on land");
	// A later mod can override only this field without losing other item settings.
	YAML::YamlRootNodeReader overrides(YAML::YamlString("items:\n  - types: [STR_JET_HARPOON]\n    held: plate\n  - types: [STR_GAS_CANNON]\n    muzzleBubbles: 1000\n"), "bubble overrides");
	table.load(overrides);
	require(table.getItemLook(harpoon.getType())->muzzleBubbles == 18
		&& !table.getItemLook(harpoon.getType())->muzzleGasJet
		&& table.getItemLook(cannon.getType())->muzzleBubbles == 192
		&& table.getItemLook(cannon.getType())->muzzleGasJet, "Bubble rule inheritance/bounds failed");
	YAML::YamlRootNodeReader disable(YAML::YamlString("items:\n  - types: [STR_JET_HARPOON]\n    muzzleBubbles: 0\n  - types: [STR_GAS_CANNON]\n    muzzleBubbles: -4\n"), "disable bubbles");
	table.load(disable);
	require(table.getItemLook(harpoon.getType())->muzzleBubbles == 0
		&& table.getItemLook(cannon.getType())->muzzleBubbles == 0, "Bubble rule disabling failed");
	YAML::YamlRootNodeReader gentle(YAML::YamlString("items:\n  - types: [STR_GAS_CANNON]\n    muzzleGasJet: false\n"), "disable gas jet");
	table.load(gentle);
	require(!table.getItemLook(cannon.getType())->muzzleGasJet, "Gas jet override ignored");
	Options::fpsParticles = oldParticles; Options::fpsMuzzleFlash = oldFlash;
	view.*member(_save{}) = nullptr;
	std::cout << "TFTD_MUZZLE_BUBBLES_OK: " << view.getWidth() << "x" << view.getHeight()
		<< "; shipped 18/162 rules; cannon pressure ring/core/wake; vertical aim; real emission/physics; first person and 5 isometric poses; options; land; Dart unchanged\n";
}

static void checkObliterationParticles(FirstPersonView &view)
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(1, 1, 2);
	view.*member(_save{}) = &save;
	view.setSmoothLighting(false);
	auto &lights = view.*member(TileLights{});
	lights.resize(2);
	for (auto &light : lights) light = { 0, 0, true, false };
	auto &depth = view.*member(_depthBuffer{});
	std::fill(depth.begin(), depth.end(), 1e9f);
	auto &particles = view.*member(_particles{});
	using Pieces = std::remove_cv_t<std::remove_reference_t<decltype(firstArgument(member(BurstPieces{})))>>;
	Pieces pieces;
	for (float x : { 7.0f, 8.0f, 9.0f }) pieces.push_back({ { x, 8.0f, 12.0f }, 64 });
	const float middle[3] = { 8, 8, 12 }, away[3] = { 1, 0, 0.25f };
	// (zoomed in: at 0.4 view pixels a map pixel a chunk is under a pixel, and shows or not as the camera, which moves in
	// whole pixels, puts the pixels' middles)
	view.setIsoScale(320, 180, (double)view.getWidth() / 320 * 4.0);
	for (bool art : { false, true })
		for (double turn : { 0.0, 90.0, 180.0, 270.0, 37.0 })
			for (double tilt : { 0.0, -15.0, 25.0 })
			{
				view.setIsoVoxelArt(art);view.setIsoTurn(turn);view.setIsoTilt(tilt);view.setIsoCamera(144, 58, 0, 0, 1);
				view.setIsoExtras(FirstPersonView::IsoExtraEffects);
				require(view.isoExtras() & FirstPersonView::IsoExtraEffects, "Rotated 3DIso lost effect eligibility");
				particles.clear();
				(view.*member(BurstPieces{}))(pieces, middle, away, 8, true, true, false, 1, {}, 0.0f);
				int chunks = 0;for (const auto &part : particles.all()) if (part.kind == FirstPersonParticles::CHUNK) ++chunks;
				require(chunks == 3, "Burst did not emit its body chunks");
				particles.update(0.016f, [](int, int, int z) { return z < 0; });
				SDL_FillRect(view.getSurface(), nullptr, 0);
				view.lock();(view.*member(DrawParticles{}))();view.unlock();
				int shown = 0;for (int y=0;y<view.getHeight();++y)for(int x=0;x<view.getWidth();++x)if(view.getPixel(x,y))++shown;
				require(shown > 0, "Obliteration particles disappeared in a 3DIso pose/art style");
				// A nearer opaque surface must hide the chunks and sparks.
				std::fill(depth.begin(), depth.end(), 0.0f);SDL_FillRect(view.getSurface(), nullptr, 0);
				view.lock();(view.*member(DrawParticles{}))();view.unlock();
				shown = 0;for (int y=0;y<view.getHeight();++y)for(int x=0;x<view.getWidth();++x)if(view.getPixel(x,y))++shown;
				require(shown == 0, "Obliteration particles draw through a nearer surface");
				std::fill(depth.begin(), depth.end(), 1e9f);
			}
	particles.clear();view.*member(_save{}) = nullptr;
	std::cout << "ISO_OBLITERATION_PARTICLES_OK: " << view.getWidth() << "x" << view.getHeight()
		<< "; 30 poses/art combinations; burst, movement, drawing, occlusion, rotated effects\n";
}

#ifdef __APPLE__
// Exercise the actual legacy OpenGL flip used by macOS too, in a hidden framebuffer.
static void checkOpenGl(FirstPersonView &view, SDL_Surface *screen, const std::vector<Uint32> &picture)
{
	const int width = screen->w, height = screen->h;
	GLuint framebuffer, buffer;
	glGenFramebuffersEXT(1, &framebuffer);
	glGenRenderbuffersEXT(1, &buffer);
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, framebuffer);
	glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, buffer);
	glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, width, height);
	glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, buffer);
	require(glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) == GL_FRAMEBUFFER_COMPLETE_EXT, "OpenGL test framebuffer incomplete");
	glViewport(0, 0, width, height);
	glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, width, 0, height, -1, 1);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity();
	glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND);
	glClearColor(250.0f / 255, 80.0f / 255, 20.0f / 255, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	SDL_FillRect(screen, nullptr, FirstPerson::presentKey(screen));
	*(Uint32*)screen->pixels = SDL_MapRGB(screen->format, 250, 80, 20);
	FirstPerson::presentView(&view, view.isoFullColours());
	FirstPerson::presentAtFlipOpenGl(screen, 0, 0, width, height, height);
	std::vector<Uint8> pixels((size_t)width * height * 4);
	glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
	require(glGetError() == GL_NO_ERROR, "OpenGL read failed");
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			const Uint32 expected = x == 0 && y == 0 ? 0xFA5014 : picture[(size_t)y * width + x];
			const Uint8 *pixel = &pixels[((size_t)(height - 1 - y) * width + x) * 4];
			require(pixel[0] == ((expected >> 16) & 255) && pixel[1] == ((expected >> 8) & 255)
				&& pixel[2] == (expected & 255) && pixel[3] == 255, "OpenGL flip lost the GPU picture, opacity, or HUD");
		}
	glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, 0);
	glDeleteRenderbuffersEXT(1, &buffer);
	glDeleteFramebuffersEXT(1, &framebuffer);
}
#endif

// The same bridge used by gpuCastAllRays; the test supplies only a small synthetic floor.
namespace OpenXcom {
struct FirstPersonViewGpuAccess {
	static void fillFrame(const FirstPersonView &, FirstPersonGpu::Frame &, int);
};
}

static void flightFromIso(FirstPersonView &view, double distanceShare=1)
{
	double eye[3];
	const auto &centre=view.*member(IsoCentre{}), &from=view.*member(Eye{});
	for(int axis=0;axis<3;++axis)eye[axis]=centre[axis]+(from[axis]-centre[axis])*distanceShare;
	view.setFlightCamera(eye,view.getYawDegrees(),view.getPitchDegrees(),(view.*member(HalfFov{}))/distanceShare,24,nullptr,1);
	view.setMaxDistance(128); // The real flight restores the soldier's range, unlike the far iso camera.
	view.setFlightDistanceShare(0);
}

// A synthetic voxel body goes through the same recording and drawing as a real unit.
// The surrounding fixture supplies real terrain rays and the view's production camera.
static void checkIsoVoxelBodies(FirstPersonView &view, FirstPersonGpu *gpu)
{
	VoxelUnitModel body;
	for (float z : { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f })
		for (float x : { -1.0f, 0.0f, 1.0f })
			for (float y : { -1.0f, 0.0f, 1.0f })
			{
				body.right.push_back(x); body.ahead.push_back(y); body.up.push_back(z);
				body.part.push_back(VoxelUnitModel::Torso);
				body.colours.insert(body.colours.end(), 16, 200);
			}
	const int width = view.getWidth(), height = view.getHeight();
	std::vector<Uint8> terrain((size_t)width * height), glow(terrain.size());
	std::vector<float> depth(terrain.size());
	FirstPersonGpu::Output output{};
	output.color = terrain.data(); output.colorPitch = width; output.depth = depth.data();
	output.glow = glow.data(); output.keep = 2;
	int combinations = 0;
	for (bool flying : {false,true}) for (bool art : { false, true })
		for (double turn : { 37.0, 0.0, 90.0, 180.0, 270.0 })
			for (double tilt : { 0.0, -15.0, 25.0 })
			{
				view.setIsoVoxelArt(art); view.setIsoTurn(turn); view.setIsoTilt(tilt);
				view.setIsoCamera(144, 34, 0, 0, 0);
				if(flying)flightFromIso(view);
				FirstPersonGpu::Frame frame{};
				FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
				frame.rayScale = 1; frame.samples = 1;
				require(gpu->castRays(frame, output, nullptr), "Voxel regression terrain failed");
				for (bool hidden : { false, true })
				{
					const double feet[3] = { 32, 32, hidden ? -10.0 : 1.0 };
					(view.*member(BeginGpuEffects{}))();
					(view.*member(RecordVoxel{}))(body, -1, 0, 3, false, feet, -1e9, 0, 1.0, nullptr, 0.0, true, nullptr, nullptr, 1.0, 1e9, false);
					(view.*member(ReplayDrawList{}))();
					require((view.*member(DrawGpuEffects{}))(), "Voxel regression GPU effects failed");
					int shown = 0;
					for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
						if (view.getPixel(x, y) == 200) ++shown;
					if ((shown > 0) == hidden)
						std::cout << "ISO_VOXEL_FAILURE: " << width << "x" << height << "; turn " << turn << "; tilt " << tilt
							<< "; art " << art << "; flight " << flying << "; hidden " << hidden << "; camera reach " << frame.maxDistance << "; shown " << shown << std::endl;
					require((shown > 0) != hidden, hidden ? "GPU voxel body shows through terrain" : "GPU voxel body disappears on 3DIso rotation");
					// Render the same model through the CPU path, with the same terrain depths.
					view.*member(_depthBuffer{}) = depth;
					SDL_FillRect(view.getSurface(), nullptr, 0);
					(view.*member(RecordVoxel{}))(body, -1, 0, 3, false, feet, -1e9, 0, 1.0, nullptr, 0.0, true, nullptr, nullptr, 1.0, 1e9, false);
					(view.*member(FinishVoxels{}))(); // (the CPU's bodies are worked out when the steps are drawn, see replayDrawList)
					for (const auto &step : view.*member(DrawList{})) (view.*member(DrawVoxels{}))(step, 0, height);
					(view.*member(DrawList{})).clear(); (view.*member(VoxelSplats{})).clear();
					shown = 0;
					for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) if (view.getPixel(x, y) == 200) ++shown;
					// The map-aligned CPU painter uses draw-order keys, tested separately above;
					// only rotated/tilted views use terrain-depth occlusion for their units.
					if (turn != 0 || tilt != 0) require((shown > 0) != hidden, "CPU voxel visibility/occlusion changed");
				}
				++combinations;
			}
	// Closely overlapping bodies must retain their depth order at the distant camera,
	// regardless of submission order (changing LESS to LEQUAL would hide the original bug).
	for (bool flying : {false,true})
	{
		view.setIsoTurn(37); view.setIsoTilt(0); view.setIsoCamera(144, 34, 0, 0, 0);
		if(flying)flightFromIso(view);
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		require(gpu->castRays(frame, output, nullptr), "Overlapping-body terrain failed");
		VoxelUnitModel front, back;
		for (VoxelUnitModel *cube : { &front, &back })
		{
			cube->right = { 0 }; cube->ahead = { 0 }; cube->up = { 0 };
			cube->part = { VoxelUnitModel::Torso };
			cube->colours.assign(16, cube == &front ? 200 : 208);
		}
		const double nearFeet[3] = { 32, 32, 8 };
		double farFeet[3];
		for (int axis = 0; axis < 3; ++axis) farFeet[axis] = nearFeet[axis] + frame.forward[axis] * 0.5 / (axis == 2 ? ZScale : 1.0);
		double x, y, z;
		require((view.*member(ProjectPoint{}))(nearFeet, x, y, z), "Overlapping bodies outside view");
		for (bool reverse : { false, true })
		{
			(view.*member(BeginGpuEffects{}))();
			for (int order = 0; order < 2; ++order)
			{
				const bool nearer = (order == 0) != reverse;
				(view.*member(RecordVoxel{}))(nearer ? front : back, -1, 0, 3, false, nearer ? nearFeet : farFeet,
					-1e9, 0, 1.0, nullptr, 0.0, true, nullptr, nullptr, 1.0, 1e9, false);
			}
			(view.*member(ReplayDrawList{}))();
			require((view.*member(DrawGpuEffects{}))(), "Overlapping-body effects failed");
			require(view.getPixel((int)std::floor(x), (int)std::floor(y)) == 200, "Far voxel body covered nearer body");
		}
	}
	std::cout << "ISO_VOXEL_ROTATION_OK: " << width << "x" << height << "; " << combinations
		<< " rotation/tilt/art/flight combinations; real voxel recording, GPU and CPU drawing, terrain occlusion, depth order at 0.5 voxel separation" << std::endl;
}


// A camera-facing unit card used to lean into the wall behind its feet after
// rotating 3DIso, cutting off its upper half. Test real sprite rasterization
// against real GPU terrain depths, with walls behind and in front of the unit.
static void checkIsoSpriteWalls(FirstPersonView &view, FirstPersonGpu *gpu,
    FirstPersonView::VoxelModel &floor, Uint16 floorSolids[24][16], Mod &mod)
{
    Unit rules("SPRITE_WALL_UNIT"); Armor armor("SPRITE_WALL_ARMOR", 0);
    BattleUnit unit(&mod, &rules, FACTION_PLAYER, 1, nullptr, &armor, nullptr, 0, nullptr);
    unit.setPosition(Position(1,1,0));
    Surface sprite(16,32); sprite.setPalette(view.getPalette());
    for(int y=0;y<28;++y)for(int x=5;x<11;++x)sprite.setPixel(x,y,200);
    FirstPersonView::VoxelModel walls[4]{};
    Uint16 wallSolids[4][24][16]{};
    for(int side=0;side<4;++side) {
        auto &wall=walls[side];wall.max[0]=wall.max[1]=15;wall.max[2]=23;
        for(int z=0;z<24;++z)for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
            bool solid=side==0?x==0:side==1?x==15:side==2?y==0:y==15;
            if(solid)wall.color[z][y][x]=96;
            if(solid || z==0)wallSolids[side][z][y]|=Uint16(1u<<x);
        }
    }
    const int width=view.getWidth(),height=view.getHeight();
    std::vector<Uint8> terrain(size_t(width)*height),glow(terrain.size());
    std::vector<float> depth(terrain.size());
    FirstPersonGpu::Output output{};output.color=terrain.data();output.colorPitch=width;
    output.depth=depth.data();output.glow=glow.data();output.keep=2;
    auto &tiles=view.*member(TileViews{});
    int checks=0;
    for(double turn:{90.0,0.5,10.0,37.0,180.0,270.0,359.5})for(double tilt:{0.0,-10.0,25.0}) {
        view.setIsoTurn(turn);view.setIsoTilt(tilt);view.setIsoCamera(144,42,0,0,0);
        FirstPersonGpu::Frame frame{};FirstPersonViewGpuAccess::fillFrame(view,frame,1);
        const bool xWall=std::abs(frame.forward[0])>=std::abs(frame.forward[1]);
        const int behind=(xWall?0:2)+(frame.forward[xWall?0:1]>0?1:0);
        int visible[3][2]{};
        for(int wallAt=0;wallAt<3;++wallAt) {
            const int side=wallAt==2?(behind^1):behind;
            for(int index=0;index<16;++index) {
                auto &tile=tiles[index];tile.part[0]=&floor;tile.part[1]=tile.part[2]=nullptr;
                tile.max[2]=0;tile.solid=floorSolids;
                (view.*member(TileFlags{}))[index]=FirstPersonView::TileTraced;
                if(wallAt && (xWall?index%4:index/4)==1) {
                    tile.part[xWall?1:2]=&walls[side];tile.max[2]=23;tile.solid=wallSolids[side];
                    (view.*member(TileFlags{}))[index]=FirstPersonView::TileTraced | (23 << 3);
                }
            }
            FirstPersonViewGpuAccess::fillFrame(view,frame,1);frame.rayScale=frame.samples=1;
            require(gpu->castRays(frame,output,nullptr),"Sprite-wall terrain failed");
            for(int renderer=0;renderer<2;++renderer) {
                view.*member(_depthBuffer{})=depth;
                for(int y=0;y<height;++y)std::copy(terrain.data()+size_t(y)*width,terrain.data()+size_t(y+1)*width,view.getRaw(0,y));
                view.*member(GpuRecording{})=false;
                view.*member(GpuOnly{})=renderer!=0;
                if(renderer)(view.*member(BeginGpuEffects{}))();
                auto &steps=view.*member(DrawList{});steps.emplace_back();auto &step=steps.back();
                step.kind=std::decay_t<decltype(step)>::Sprite;
                step.sprite.sprite=&sprite;step.sprite.anchorX=8;step.sprite.anchorY=28;
                step.sprite.world[0]=step.sprite.world[1]=24;step.sprite.world[2]=1;
                step.sprite.unit=&unit;
                (view.*member(ReplayDrawList{}))();
                if(renderer)require((view.*member(DrawGpuEffects{}))(),"Sprite-wall effects failed");
                for(int y=0;y<height;++y)for(int x=0;x<width;++x)if(view.getPixel(x,y)==200)++visible[wallAt][renderer];
                if(const char *folder=std::getenv("SPRITE_WALL_CAPTURE"))if(turn==90 && tilt==0 && width==128)
                    SDL_SaveBMP(view.getSurface(),(std::string(folder)+"/wall-"+std::to_string(wallAt)+"-"+std::to_string(renderer)+".bmp").c_str());
            }
        }
        for(int renderer=0;renderer<2;++renderer) {
            std::cout<<"ISO_SPRITE_WALL: "<<width<<" turn="<<turn<<" tilt="<<tilt<<" renderer="<<renderer
                <<" open="<<visible[0][renderer]<<" back="<<visible[1][renderer]<<" front="<<visible[2][renderer]<<std::endl;
            require(visible[0][renderer]>2,"Test sprite missed camera");
            require(visible[1][renderer]==visible[0][renderer],"3DIso unit sprite clipped by a wall behind it");
            require(visible[2][renderer]<visible[0][renderer],"Unit sprite shows through a wall in front");
            ++checks;
        }
        double column[3],row[3];const double anchor[3]={24,24,1};
        view.cardAxes(anchor,1,column,row);
        require(std::hypot(row[0],row[1])<1e-8 && std::abs(row[2]-1)<1e-8,
            "3DIso hit-test card does not match upright unit sprite");
    }
    // (the placement checks below are on open ground: the last pose's walls cleared)
    for(auto &tile:tiles){tile.part[1]=tile.part[2]=nullptr;tile.max[2]=0;tile.solid=floorSolids;}
    (view.*member(TileFlags{})).assign(16,FirstPersonView::TileTraced);
    // The original map angle keeps its upright silhouette too; first-person
    // and camera flights retain the prior pitch/elevation/hull placement at
    // the flight's end (lean 1). As the flight sets off from 3DIso (lean 0) the unit card
    // stands upright as in 3DIso; halfway (0.5) it leans half.
    const double anchor[3]={24,24,1}, eye[3]={-20,-20,12};
    double column[3],row[3];
    view.setIsoTurn(0);view.setIsoTilt(0);view.setIsoCamera(144,42,0,0,0);
    view.cardAxes(anchor,1,column,row);
    require(row[0]==0 && row[1]==0 && row[2]==1,"Original iso card placement changed");
    int leanChecks=0;
    for(float lean:{1.0f,0.0f,0.5f})for(double pitch:{-60.0,-30.0,0.0,20.0})for(double layBack:{0.0,0.6}) {
        view.setFlightCamera(eye,45,pitch,0.7,1000,nullptr,1);view.setFlightCardLean(lean);
        view.cardAxes(anchor,1,column,row,layBack);
        const double elevation=std::atan2((anchor[2]-eye[2])*ZScale,std::hypot(anchor[0]-eye[0],anchor[1]-eye[1]));
        const double tilt=cardTilt(pitch*Pi/180.0,elevation,layBack)*lean;
        require(std::abs(row[0]+std::sin(tilt)*std::cos(Pi/4)*ZScale)<1e-8
            && std::abs(row[1]+std::sin(tilt)*std::sin(Pi/4)*ZScale)<1e-8
            && std::abs(row[2]-std::cos(tilt))<1e-8,lean==1.0f?"First-person/flight card placement changed":"Flight unit card lean share not applied");
        if(lean==0.0f)require(std::hypot(row[0],row[1])<1e-8 && std::abs(row[2]-1)<1e-8,"Flight dive unit card not upright");
        ++leanChecks;
    }
    view.setFlightCardLean(1.0f);
    // A wall right behind a unit (8 voxels along the view's heading): its card still leans back towards the
    // diving camera, but only as far as keeps every point of its picture short of the wall (CardLeanMargin),
    // halfway through the flight's ease and at its end alike; before, the head went into the wall.
    tiles[6].part[1]=&walls[0];tiles[6].max[2]=23;tiles[6].solid=wallSolids[0];
    (view.*member(TileFlags{}))[6]=FirstPersonView::TileTraced | (23 << 3);
    const double wallEye[3]={-20,24,40};
    for(float lean:{1.0f,0.5f})for(double pitch:{-60.0,-30.0}) {
        view.setFlightCamera(wallEye,0,pitch,0.7,1000,nullptr,1);view.setFlightCardLean(lean);
        view.cardAxes(anchor,1,column,row);
        const double tilt=std::atan2(-row[0]/ZScale,row[2]);
        require(tilt<0.0,"Unit card against a wall no longer leans at all");
        // (every height of the card the wall stands at, its very top too: not only the heights the view looks at)
        for(double up=0.5;anchor[2]+up<24;up+=0.5)
            require(up*ZScale*std::tan(-tilt)<=8-CardLeanMargin+1e-9,"Unit card leans into the wall behind it");
        ++leanChecks;
    }
    // A picket fence instead (pickets 2 voxels wide, 2 apart, 16 high), its gap right on the line through the unit's
    // middle: the card looks across its body, so it still finds the pickets and leans back no further than their room.
    FirstPersonView::VoxelModel pickets{};pickets.max[0]=pickets.max[1]=15;pickets.max[2]=15;
    Uint16 picketSolids[24][16]{};
    for(int z=0;z<24;++z)for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
        const bool solid=x==0 && z<16 && y%4>=2;
        if(solid)pickets.color[z][y][x]=96;
        if(solid || z==0)picketSolids[z][y]|=Uint16(1u<<x);
    }
    require(!pickets.color[1][24%16][0],"Picket test: the unit's middle line should meet a gap");
    tiles[6].part[1]=&pickets;tiles[6].max[2]=15;tiles[6].solid=picketSolids;
    (view.*member(TileFlags{}))[6]=FirstPersonView::TileTraced | (15 << 3);
    for(float lean:{1.0f,0.5f})for(double pitch:{-60.0,-30.0}) {
        view.setFlightCamera(wallEye,0,pitch,0.7,1000,nullptr,1);view.setFlightCardLean(lean);
        view.cardAxes(anchor,1,column,row);
        const double tilt=std::atan2(-row[0]/ZScale,row[2]);
        require(tilt<0.0,"Unit card behind pickets no longer leans at all");
        for(double up=0.5;anchor[2]+up<16;up+=0.5)
            require(up*ZScale*std::tan(-tilt)<=8-CardLeanMargin+1e-9,"Unit card leans into the picket fence behind it");
        ++leanChecks;
    }
    // Before the view's first frame of a battle it has no tiles, and "Realistic hitboxes" asks for the card all the same
    // (the crosshair's line): it leans as on open ground, the tiles untouched (it read past them and crashed).
    {
        std::remove_reference_t<decltype(tiles)> kept;kept.swap(tiles);
        view.setFlightCamera(wallEye,0,-60,0.7,1000,nullptr,1);view.setFlightCardLean(1.0f);
        view.cardAxes(anchor,1,column,row);
        const double elevation=std::atan2((anchor[2]-wallEye[2])*ZScale,std::hypot(anchor[0]-wallEye[0],anchor[1]-wallEye[1]));
        require(std::abs(std::atan2(-row[0]/ZScale,row[2])-cardTilt(-60*Pi/180.0,elevation,0))<1e-8,
            "Unit card before the view's first frame does not lean as on open ground");
        kept.swap(tiles);
        ++leanChecks;
    }
    view.setFlightCardLean(1.0f);
    for(auto &tile:tiles){tile.part[1]=tile.part[2]=nullptr;tile.max[2]=0;tile.solid=floorSolids;}
    (view.*member(TileFlags{})).assign(16,FirstPersonView::TileTraced);
    view.*member(GpuRecording{})=false;view.*member(GpuOnly{})=false;
    std::cout<<"ISO_SPRITE_WALL_OK: "<<width<<"; "<<checks<<" CPU/GPU rotation/tilt occlusion checks; "<<leanChecks<<" flight lean placements"<<std::endl;
}

// Render terrain on the actual GPU, then run the view's background pass and compositor.
// This covers the step omitted by the finished-frame handoff test above.
static void checkCorpseAndHudArt()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	YAML::YamlRootNodeReader enabled(YAML::YamlString("enabled: true"), "fixture");
	const_cast<RuleFirstPerson&>(mod.getFirstPerson()).load(enabled);
	SDL_Color grays[256] = {};
	for (int i=0; i<256; ++i) grays[i].r=grays[i].g=grays[i].b=i;
	for (const char *name : {"PAL_BATTLESCAPE", "PAL_BATTLESCAPE_2"})
	{
		auto *palette = new Palette;
		palette->setColors(grays,256);
		(mod.*member(Palettes{}))[name] = palette;
	}
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR",0);
	BattleUnit unit(&mod,&rules,FACTION_PLAYER,7,nullptr,&armor,nullptr,0,nullptr);
	RuleItem corpseRules("TEST_CORPSE",0);
	corpseRules.*member(ItemType{})=BT_CORPSE;
	int id=0;
	BattleItem corpse(&corpseRules,&id);
	corpse.setUnit(&unit);
	Surface original(3,3);
	original.setPixel(1,1,200);
	const bool gore=Options::fpsObliterationGore;
	Options::fpsObliterationGore=true;
	auto image=[&]{return FirstPerson::charredCorpsePicture(&save,&corpse,&original);};
	require(image()==&original,"An unburned corpse changed colour");
	save.getCharred().push_back(unit.getId());
	const auto *burned=image();
	require(burned!=&original && burned==image() && !burned->getPixel(0,0) && burned->getPixel(1,1)<180
		&& original.getPixel(1,1)==200,"Corpse tint altered transparency, reused art, or its source");
	save.setDepth(2);
	require(image()!=burned,"Corpse reused a different battle palette");
	Options::fpsObliterationGore=false;
	require(image()==&original,"Gore off still tinted a corpse");
	Options::fpsObliterationGore=gore;

	Surface hud(31,21);
	Uint8 colors[]={10,11,12,13,14};
	HudIcons::downed(hud,15,12,1,HudIcons::OutCold,colors,1);
	require(hud.getPixel(12,5)==14 && hud.getPixel(0,0)==0,"Downed icon or transparency lost");
	require(HudIcons::classic(HudIcons::Respective,true) && !HudIcons::classic(HudIcons::Respective,false)
		&& !HudIcons::classic(HudIcons::Modern,true) && HudIcons::classic(HudIcons::Classic,false),"HUD style routing");
	std::cout << "CORPSE_HUD_OK: burned, unburned, gore off, palette depth, placement and styles\n";
}

// Compare native-pixel ownership against the original ray painter's candidate search.
// Changing frames, a removed object, negative screen offsets, half walls and level cuts
// all matter: a stale owner can cut a hole in a unit even when the terrain looks right.
static void checkSpriteOwners()
{
	Mod mod; Language language; SavedBattleGame save(&mod, &language, true);
	(*mod.getInventories())["STR_GROUND"] = new RuleInventory("STR_GROUND", 0);
	save.initMap(5, 4, 3);
	FirstPersonView view(nullptr, 129, 83, 0, 0);
	view.*member(_save{}) = &save;
	auto &tiles = view.*member(ArtTiles{});
	auto &prepared = view.*member(PreparedTiles{});
	tiles.resize(60);
	std::vector<Uint8> frames(3 * 43 * 71);
	for (size_t i = 0; i < frames.size(); ++i) frames[i] = (i * 13 + i / 43) % 17 < 6 ? 61 : 0;
	for (int index = 0; index < 60; ++index)
	{
		auto &tile = tiles[index];
		tile.westWall = index % 3 == 0;
		prepared.push_back(index);
		for (int p = 0; p < 4; ++p)
		{
			auto &art = tile.part[p];
			art.width = 25 + (index + p) % 18;
			art.height = 15 + (index * 7 + p) % 56;
			art.pitch = 43;
			art.yOffset = (index * 7 + p * 13) % 73 - 36;
			art.pixels = frames.data() + ((p + index) % 3) * 43 * 71;
		}
	}
	for (int scene = 0; scene < 5; ++scene)
	{
		const int low = scene % 2, high = scene % 3 == 0 ? 2 : 1;
		const int ox = 52 - 15 * scene, oy = 35 + 8 * scene;
		view.setIsoScale(129, 83, 0.75 + scene * 0.35);
		view.setIsoCamera(ox, oy, high, low, high);
		tiles[24].part[3].pixels = scene < 2 ? frames.data() : nullptr;
		(view.*member(PrepareOwners{}))();
		const auto &owners = view.*member(SpriteOwners{});
		const int w = view.*member(_isoOwnerWidth{}), h = view.*member(_isoOwnerHeight{});
		require(w > 0 && h > 0, "Empty test ownership table");
		for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i)
		{
			const int px = i + view.*member(_isoOwnerX{}) - ox, py = j + view.*member(_isoOwnerY{}) - oy;
			Uint32 expected = 0;
			for (int z = high; z >= low && !expected; --z)
			{
				const int lowV = (int)std::floor((py + 24 * z - 40) / 8.0) - 1;
				const int highV = (int)std::floor((py + 24 * z) / 8.0) + 3;
				for (int y = 3; y >= 0 && !expected; --y) for (int x = 4; x >= 0 && !expected; --x)
				{
					const int index = (z * 4 + y) * 5 + x, sx = px - (x - y) * 16;
					if (sx < 0 || sx >= 32 || x + y < lowV || x + y > highV) continue;
					for (int p = 3; p >= 0 && !expected; --p)
					{
						const auto &part = tiles[index].part[p];
						const int sy = py - (x + y) * 8 + z * 24 + part.yOffset;
						if (!part.pixels || sx >= part.width || sy < 0 || sy >= part.height) continue;
						if (p == O_NORTHWALL && tiles[index].westWall && sx < part.width / 2) continue;
						if (part.pixels[sy * part.pitch + sx]) expected = index * 4 + p + 1;
					}
				}
			}
			require(owners[(size_t)j * w + i] == expected, "Sprite ownership differs from the original painter");
		}
	}
}

// A depressed floor has a negative logical foot height on level zero. Its rendered surface
// still supports a unit. The same column lookup must ignore walls, pits and overhead floors.
static void checkFloorSupport(FirstPersonView &view)
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(2, 1, 2);
	(save.getTile(Position(0,0,0))->*member(TileCache{})).terrainLevel = 6;
	auto &tiles = view.*member(TileViews{});
	tiles.assign(4, {});
	view.*member(_save{}) = &save;
	FirstPersonView::VoxelModel floor{}, wall{}, liquid{};
	for (int z=0; z<8; ++z) floor.color[z][8][8]=1;
	for (int z=0; z<24; ++z) wall.color[z][8][8]=1;
	tiles[0].part[O_FLOOR] = &floor;
	tiles[1].part[O_WESTWALL] = &wall;
	tiles[2].part[O_FLOOR] = &floor;
	auto check = [&](double x, double z, double expected) {
		const double foot[] = {x,8,z};
		double height = -1000;
		require(view.standingHeightNow(foot,height) && height == expected, "Wrong visual floor support");
	};
	check(8,-6,8); check(8,0,8); check(24,0,0); check(8,20,20);
	const int ghostSetting = Options::fpsGhostParts;
	Options::fpsGhostParts=1;
	floor.liquidHeight=12; floor.ghost=&liquid; liquid.color[12][8][8]=1;
	check(8,0,13); check(7,0,0);
	Options::fpsGhostParts=0; check(8,0,8);
	Options::fpsGhostParts=ghostSetting;
	view.*member(_save{})=nullptr;
	tiles.clear();
}

static void checkGpuBackground(FirstPersonView &view)
{
	Options::fpsRenderer = 1;
	Options::fpsTrueColor = true;
	Options::fpsColoredLights = Options::fpsReflections = Options::fpsLightShafts = false;
	Options::fpsSupersampling = Options::fpsSurfaceRelief = Options::fpsMetallic = 0;
	while (FirstPersonView::gpuOpening()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
	FirstPersonGpu *gpu = readyFirstPersonGpu();
	require(gpu != nullptr, "No GPU for background regression");
	Mod mod; Language language; SavedBattleGame save(&mod, &language, true);
	(*mod.getInventories())["STR_GROUND"] = new RuleInventory("STR_GROUND", 0);
	save.initMap(4, 4, 1);
	save.initUtilities(&mod, true);
	view.*member(_save{}) = &save;
	FirstPersonView::VoxelModel floor{};
	floor.max[0] = floor.max[1] = 15;
	Uint16 solids[24][16] = {};
	for (int y = 0; y < 16; ++y)
	{
		solids[0][y] = 0xffff;
		for (int x = 0; x < 16; ++x) floor.color[0][y][x] = 96;
	}
	auto &tiles = view.*member(TileViews{}); tiles.resize(16);
	for (auto &tile : tiles)
	{
		tile = {}; tile.part[0] = &floor; tile.max[0] = tile.max[1] = 15;
		tile.discovered = true; tile.seen = 15; tile.swing[0] = tile.swing[1] = -1; tile.solid = solids;
	}
	(view.*member(TileFlags{})).assign(16, FirstPersonView::TileTraced);
	auto &lights = view.*member(TileLights{}); lights.resize(16);
	for (auto &light : lights) light = { 0, 0, true, false };
	auto &colors = view.*member(Colours{}); colors = {};
	colors.sunDir[2] = colors.shadingDir[2] = 1.0f;
	for (int c = 0; c < 256; ++c)
	{
		colors.glassTint[c] = colors.flareTint[c] = colors.unseenTint[c] = c;
		for (int step = 0; step <= 8; ++step) colors.hazeTint[step][c] = c;
	}
	SDL_Color palette[256] = {};
	for (int c = 96; c < 112; ++c) { palette[c].r = 180; palette[c].g = 140; palette[c].b = 80; }
	palette[200].r = 250; palette[200].g = 80; palette[200].b = 20;
	const int width = view.getWidth(), height = view.getHeight();
	const size_t pixels = (size_t)width * height;
	view.setIsoScale(320, 180, (double)width / 320);
	view.setIsoExtras(FirstPersonView::IsoExtraDisplay | FirstPersonView::IsoExtraTrueColour);
	view.setWantsTrueColor(true);
	std::vector<Uint8> color(pixels), glow(pixels), bytes(1, 0), empty(pixels, 0);
	std::vector<float> depth(pixels);
	std::vector<Uint32> full(pixels), reference(pixels);
	FirstPersonGpu::Output output{};
	output.color = color.data(); output.colorPitch = width; output.depth = depth.data();
	output.glow = glow.data(); output.trueColor = full.data(); output.keep = 2;
	FirstPersonGpu::Effects effects{};
	effects.width = width; effects.height = height; effects.bytes = &bytes;
	effects.binColumns = (width + 31) / 32; effects.binRows = (height + 31) / 32;
	effects.bins.assign(effects.binColumns * effects.binRows + 1, 0);
	for (int scene = 0; scene < 8; ++scene)
	{
		// Both games use a nonzero background index: UFO black, TFTD dark blue.
		palette[15].b = scene % 2 ? 40 : 0;
		view.setPalette(palette); colors.paletteHash = 100 + scene;
		view.setIsoTurn(15 + scene * 70); view.setIsoTilt(scene % 2 ? -10 : 25);
		view.setIsoCamera(144 + scene * 2, 34 - scene * 2, 0, 0, 0);
		if(scene>=4)flightFromIso(view,std::pow(0.1,scene-4));
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		frame.rayScale = 1; frame.samples = 1;
		require(gpu->castRays(frame, output, nullptr), "Background regression rays failed");
		require(gpu->drawEffects(effects, output, nullptr), "Background regression effects failed");
		FirstPersonGpu::Present before{};
		before.width = width; before.height = height; before.full = true;
		before.overlay = empty.data(); before.overlayPitch = width;
		before.palette = palette; before.paletteHash = colors.paletteHash; before.pixels = reference.data();
		require(gpu->present(before), "Reference GPU presentation failed");
		SDL_FillRect(view.getSurface(), nullptr, 0);
		view.getRaw(0, 0)[0] = 200; // Cursor/mark survives both world and background.
		view.*member(_gpuPresenting{}) = 1;
		(view.*member(FillBackground{}))(15);
		(view.*member(PresentGpu{}))(15);
		const Uint32 *shown = view.isoFullColours();
		require(shown, "GPU composition returned no turned view");
		int terrain = 0, lost = 0, wrongBackground = 0;
		for (size_t at = 1; at < pixels; ++at)
		{
			if (color[at]) { ++terrain; if (shown[at] != reference[at]) ++lost; }
			else if (shown[at] != (0xff000000u | palette[15].b)) ++wrongBackground;
		}
		std::cout << "ISO_GPU_BACKGROUND: " << width << "x" << height << "; scene " << scene
			<< "; terrain " << terrain << "; lost " << lost << "; bad background " << wrongBackground << std::endl;
		require(terrain > 100, "Synthetic camera missed the floor");
		require(lost == 0, "Background fill covered GPU terrain while leaving cursor visible");
		require(wrongBackground == 0 && shown[0] == 0xfffa5014u, "Background or cursor colour changed");
		// The palette/CPU path must still replace empty pixels, preserving terrain and marks.
		for (int y = 0; y < height; ++y) std::copy(color.data() + (size_t)y * width, color.data() + (size_t)(y + 1) * width, view.getRaw(0, y));
		view.getRaw(0, 0)[0] = 200;
		(view.*member(FillBackground{}))(15);
		for (size_t at = 1; at < pixels; ++at)
			require(view.getPixel(at % width, at / width) == (color[at] ? color[at] : 15), "CPU background changed terrain");
	}
	checkIsoSpriteWalls(view, gpu, floor, solids, mod);
	checkIsoVoxelBodies(view, gpu);
	view.*member(_save{}) = nullptr;
	tiles.clear(); (view.*member(TileFlags{})).clear(); lights.clear();
	std::cout << "ISO_GPU_BACKGROUND_OK: " << width << "x" << height << "; four moving/tilted poses and four flight distances; UFO/TFTD backgrounds; GPU world, CPU fallback and cursor" << std::endl;
}

static void checkFlightDissolve(FirstPersonView &view, SDL_Surface *display)
{
	const int width=view.getWidth(),height=view.getHeight();const size_t count=(size_t)width*height;
	SDL_Color palette[256]={};palette[96].r=20;palette[96].g=30;palette[96].b=40;
	palette[200].r=250;palette[200].g=80;palette[200].b=20;view.setPalette(palette);
	view.setIsoExtras(FirstPersonView::IsoExtraDisplay|FirstPersonView::IsoExtraTrueColour);
	const double eye[3]={32,32,40};const Uint32 live=0xff334455u;
	for(int saved=0;saved<3;++saved)
	{
		// GPU snapshot, original-art painter snapshot, and palette-only snapshot.
		view.setIsoTurn(saved==0?37:0);view.setIsoTilt(0);view.setIsoCamera(144,34,0,0,0);
		SDL_FillRect(view.getSurface(),nullptr,96);
		view.*member(_hasCardPicture{})=saved==0;
		view.*member(_cardPicture{})=std::vector<Uint32>(count,0xff91a2b3u);
		(view.*member(_cardPicture{}))[0]=0xff000000u; // Black is an opaque saved pixel.
		view.*member(_isoFullShown{})=saved==1?std::vector<Uint32>(count,0xff8192a3u):std::vector<Uint32>();
		if(saved==1)(view.*member(_isoFullShown{}))[0]=0; // Painter's palette fallback.
		std::vector<Uint32> kept(count,saved==0?0xff91a2b3u:saved==1?0xff8192a3u:0xff141e28u);
		kept[0]=saved==0?0xff000000u:0xff141e28u;
		view.keepPicture();
		for(bool gpu:{true,false})for(float share:{0.0f,0.25f,0.5f,0.75f,1.0f,0.75f,0.5f,0.25f,0.0f})
		{
			view.setFlightCamera(eye,45,-35,0.7,48,nullptr,share);
			view.*member(_hasCardPicture{})=gpu;view.*member(_hasTrueColor{})=!gpu;
			view.*member(_hasLightShafts{})=false;
			view.*member(_cardPicture{})=std::vector<Uint32>(count,live);
			view.*member(_trueColor{})=std::vector<Uint32>(count,live);
			view.*member(_rayColors{})=std::vector<Uint8>(count,96);
			view.*member(_ownColours{})=std::vector<Uint8>(count,0);
			view.*member(_unitVeil{})=std::vector<Uint8>(count,255);
			SDL_FillRect(view.getSurface(),nullptr,gpu?0:96);
			(view.*member(FinishColours{}))();(view.*member(FlightDissolve{}))();
			const Uint32 *full=view.isoFullColours();require(full,"Flight lost its finished dissolve");
			SDL_FillRect(display,nullptr,FirstPerson::presentKey(display));
			*(Uint32*)display->pixels=SDL_MapRGB(display->format,250,80,20);
			FirstPerson::presentView(&view,full);FirstPerson::presentAtFlip(display,0,0,width,height);
			for(int y=0;y<height;++y)for(int x=0;x<width;++x)
			{
				const size_t at=(size_t)y*width+x;const Uint32 expected=dither(x,y)>=share?kept[at]:live;
				require(full[at]==expected,"Flight dissolve lost saved/live colours, opaque black, or direction reversal");
				const Uint32 *row=(const Uint32*)((const Uint8*)display->pixels+y*display->pitch);
				require(row[x]==(at==0?0xfa5014u:expected&0xffffffu),"Flight dissolve presentation lost world/HUD");
			}
		}
	}
	view.setIsoDissolve(1);view.*member(_hasCardPicture{})=false;view.*member(_hasTrueColor{})=false;
	(view.*member(FinishColours{}))();require(!view.isoFullColours(),"Flight fallback kept stale colours");
	std::cout<<"ISO_FLIGHT_DISSOLVE_OK: "<<width<<"x"<<height<<"; both directions/reversal; GPU/CPU live frames; GPU/painter/palette snapshots; full colour/black/HUD\n";
}

int main(int argc, char **argv)
{
	try
	{
		require(argc == 3, "Pass the shipped OpenXcom3D.rul path and engine bin folder");
		checkCorpseAndHudArt();
		checkMarkerScale();
#ifdef __APPLE__
		CGLPixelFormatAttribute attributes[] = { kCGLPFAAccelerated, (CGLPixelFormatAttribute)0 };
		CGLPixelFormatObj format = nullptr;
		CGLContextObj context = nullptr;
		GLint count = 0;
		require(CGLChoosePixelFormat(attributes, &format, &count) == kCGLNoError && format, "No legacy CGL format");
		require(CGLCreateContext(format, nullptr, &context) == kCGLNoError && context, "No legacy CGL context");
		CGLDestroyPixelFormat(format);
		require(CGLSetCurrentContext(context) == kCGLNoError, "Could not activate legacy CGL context");
#endif
		checkSpriteOwners();
		for (int width : { 128, 1920 })
		{
			const int height = width * 9 / 16;
			FirstPersonView view(nullptr, width, height, 0, 0);
			checkFloorSupport(view);
			checkGpuBackground(view);
			checkHitboxes(view);
			checkObliterationParticles(view);
			checkMuzzleBubbles(view, argv[1]);
			view.setIsoScale(320, 180, (double)width / 320);
			view.setIsoExtras(FirstPersonView::IsoExtraDisplay | FirstPersonView::IsoExtraTrueColour | FirstPersonView::IsoExtraTurn);
			SDL_Color palette[256] = {};
			palette[200].r = 250; palette[200].g = 80; palette[200].b = 20;
			view.setPalette(palette);
			SDL_Surface *display = SDL_CreateRGBSurface(SDL_SWSURFACE, width, height, 32, 0xFF0000, 0xFF00, 0xFF, 0);
			require(display != nullptr, "Could not create display surface");
			auto &picture = view.*member(_cardPicture{});
			picture.resize((size_t)width * height);
			view.*member(_hasCardPicture{}) = true;
			for (int frame = 0; frame < 4; ++frame)
			{
				view.setIsoTurn(15.0 + frame * 25.0);
				view.setIsoTilt(frame == 0 ? 0.0 : -10.0);
				view.setIsoCamera(100 + frame * 5, 60 - frame * 3, 0, 0, 0);
				if (frame % 2)
				{
					const double eye[3] = {32, 32, 40};
					view.setFlightCamera(eye, 45 + frame * 10, -35, 0.7, 48, nullptr, 1);
				}
				SDL_FillRect(view.getSurface(), nullptr, 0); // The GPU path leaves only CPU overlays here.
				for (size_t i = 0; i < picture.size(); ++i) picture[i] = 0xFF000000u | (Uint32)(0x123456 + frame * 0x10203 + i % 255);
				const Uint32 *full = view.isoFullColours();
				require(full == picture.data(), "3DIso rotation/flight discarded its finished GPU picture (black screen)");
				SDL_FillRect(display, nullptr, FirstPerson::presentKey(display));
				// A HUD pixel is drawn after the world; presentation must leave it alone.
				const Uint32 hud = SDL_MapRGB(display->format, 250, 80, 20);
				*(Uint32*)display->pixels = hud;
				FirstPerson::presentView(&view, full);
				FirstPerson::presentAtFlip(display, 0, 0, width, height);
				for (int y = 0; y < height; ++y)
				{
					const Uint32 *row = (const Uint32*)((const Uint8*)display->pixels + (size_t)y * display->pitch);
					for (int x = 0; x < width; ++x)
						require(row[x] == (x == 0 && y == 0 ? hud : picture[(size_t)y * width + x] & 0xFFFFFFu), "Display lost the world or overwrote the HUD");
				}
				#ifdef __APPLE__
				checkOpenGl(view, display, picture);
				#endif
			}
			// The compositor-off/check path still returns rays in full colour. Same-index
			// overlays and unit pixels must retain their palette colours; smoke keeps its light.
			view.*member(_hasCardPicture{}) = false;
			view.*member(_hasTrueColor{}) = true;
			view.*member(_hasLightShafts{}) = true;
			view.*member(_trueColor{}) = std::vector<Uint32>(picture.size(), 0xFF406080u);
			view.*member(_rayColors{}) = std::vector<Uint8>(picture.size(), 96);
			view.*member(_ownColours{}) = std::vector<Uint8>(picture.size(), 0);
			view.*member(_unitVeil{}) = std::vector<Uint8>(picture.size(), 255);
			view.*member(_smokeVeil{}) = std::vector<Uint8>(picture.size(), 0);
			palette[96].r = 20; palette[96].g = 30; palette[96].b = 40;
			view.setPalette(palette);
			SDL_FillRect(view.getSurface(), nullptr, 96);
			(view.*member(_ownColours{}))[1] = 1;
			(view.*member(_unitVeil{}))[2] = 128;
			view.getRaw(0, 0)[3] = view.getRaw(0, 0)[4] = 200;
			(view.*member(_smokeVeil{}))[4] = 1;
			(view.*member(_trueColor{}))[5] = 0; // Full-colour black must be opaque too.
			(view.*member(FinishColours{}))();
			const Uint32 *fallback = view.isoFullColours();
			require(fallback && fallback[0] == 0xFF406080 && fallback[1] == 0 && fallback[2] == 0 && fallback[3] == 0
				&& fallback[4] == 0xFFFF926C && fallback[5] == 0xFF000000, "CPU composition changed overlays, smoke light, or black opacity");
			view.*member(_hasTrueColor{}) = false;
			(view.*member(FinishColours{}))();
			require(view.isoFullColours() == nullptr && view.getRaw(0, 0)[0] == 96, "Palette fallback retained a stale full-colour frame");
			view.setIsoTurn(0); view.setIsoTilt(0); view.setIsoCamera(100, 60, 0, 0, 0);
			view.*member(_isoFullShown{}) = std::vector<Uint32>(picture.size(), 0x123456u);
			(view.*member(FinishColours{}))();
			require(view.isoFullColours() && view.isoFullColours()[0] == 0x123456u, "Returning to the map angle lost its finished colours");
			view.setIsoExtras(FirstPersonView::IsoExtraDisplay);
			require(view.isoFullColours() == nullptr, "True colour off still returned full colours");
			checkFlightDissolve(view,display);
			SDL_FreeSurface(display);
			std::cout << "ISO_DISPLAY_OK: " << width << "x" << height << "; moving/tilted camera, GPU colours, HUD, CPU fallback, map angle\n";
		}
#ifdef __APPLE__
		CGLSetCurrentContext(nullptr);
		CGLDestroyContext(context);
		std::cout << "ISO_MAC_OPENGL_FLIP_OK: every pixel opaque and correct\n";
#endif
		// Game owns SDL shutdown, so run its font fixture after the standalone GPU fixtures.
		checkDamageLabels(argv[2]);
	}
	catch (const std::exception &error)
	{
		std::cerr << "ISO_DISPLAY_FAILED: " << error.what() << "\n";
		return 1;
	}
	return 0;
}
