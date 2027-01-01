#include "Engine/Palette.h"
#include "Savegame/BattleItem.h"
#include "Savegame/BattleUnitStatistics.h"
#include "Savegame/Tile.h"
#include "Battlescape/TileEngine.h"
#include "Battlescape/UnitSprite.h"
#include "Mod/MapData.h"
#include "Mod/MapDataSet.h"
#include "Engine/SurfaceSet.h"
#include "FirstPerson/FirstPersonHudIcons.h"
#include "FirstPerson/FirstPersonMinimap.h"
#include "FirstPerson/IncomingFire.h"
#include "FirstPerson/ProjectileCamera.h"
// Tests the real view-to-display handoff without original game assets.
// Run with check_iso_display.py after building the patched engine.
#include "FirstPerson/FirstPersonView.h"
#include "FirstPerson/FirstPersonSpriteHits.h"
#include "FirstPerson/FirstPersonVoxelUnits.h"
#include "FirstPerson/FirstPersonWalkCycle.h"
#include "FirstPerson/FirstPersonVoxelTraits.h"
#include "FirstPerson/FirstPersonVoxelBodies.h"
#include "FirstPerson/FirstPersonVoxelBodiesFine.h"
#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonGpu.h"
#include "FirstPerson/FirstPersonViewShared.h"
#include "lodepng.h"
#include <algorithm>
#include <thread>
#include <chrono>
#include "Engine/Exception.h"
#include "Engine/OptionInfo.h"
#include "Engine/Options.h"
#include "Engine/RNG.h"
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
#include "Engine/OpenGL.h"
#endif
#include "Engine/Zoom.h"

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
FIELD(_gpuCastRays, bool);
FIELD(_renderScaleStep, int);
FIELD(_leanCount, size_t);
FIELD(_hasCardPicture, bool);
FIELD(_cardPicture, std::vector<Uint32>);
FIELD(_hasTrueColor, bool);
FIELD(_hasLightShafts, bool);
FIELD(_trueColor, std::vector<Uint32>);
FIELD(_rayColors, std::vector<Uint8>);
FIELD(_smokeVeil, std::vector<Uint8>);
FIELD(_fireAndSmokeTiles, std::vector<int>);
FIELD(_ownColours, std::vector<Uint8>);
FIELD(_unitVeil, std::vector<Uint8>);
FIELD(_isoFullShown, std::vector<Uint32>);
FIELD(_isoTurned, bool);
FIELD(_particles, FirstPersonParticles);
FIELD(_save, SavedBattleGame*);
FIELD(_groundChosen, bool);
FIELD(_waterAtEdge, std::vector<Uint8>);
FIELD(_groundModel, const FirstPersonView::VoxelModel *);
FIELD(_waterModel, const FirstPersonView::VoxelModel *);
FIELD(_topLining, std::vector<Uint8>);
FIELD(_depthBuffer, std::vector<float>);
FIELD(_isoKeys, std::vector<Uint32>);
FIELD(_isoMarkDepth, std::vector<float>);
FIELD(_ufoLightsOn, bool);
FIELD(_snapshotTrackReady, bool);
FIELD(_chainHeld, FirstPerson::ChainHeldTiles);
FIELD(_ufoDataSets, std::set<std::string>);
FIELD(_smokeCullDepth, std::vector<float>);
FIELD(_roll, double);
FIELD(_glowMask, std::vector<Uint8>);
FIELD(_glowBuffer, std::vector<float>);
FIELD(_frameBegun, bool);
FIELD(_obliterated, std::unordered_set<const BattleUnit*>);
using PointerGrid = BattleUnit *[7][7];
FIELD(_pointerUnits, PointerGrid);
FIELD(_isoOwnerX, int);
FIELD(_isoOwnerY, int);
FIELD(_isoOwnerWidth, int);
FIELD(_isoOwnerHeight, int);
#undef FIELD
struct NoteDrawTime { using Type = void (FirstPersonView::*)(double); friend Type member(NoteDrawTime); };
template struct Access<NoteDrawTime, &FirstPersonView::noteDrawTime>;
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
struct IsoKeysRows { friend auto member(IsoKeysRows); };
template struct AutoAccess<IsoKeysRows, &FirstPersonView::isoKeysRows>;
struct IsoFlatFloor { friend auto member(IsoFlatFloor); };
template struct AutoAccess<IsoFlatFloor, &FirstPersonView::isoFlatFloorUnderUnit>;
struct Ufos { friend auto member(Ufos); };
template struct AutoAccess<Ufos, &FirstPersonView::_ufos>;
struct UpdateUfos { friend auto member(UpdateUfos); };
template struct AutoAccess<UpdateUfos, &FirstPersonView::updateUfos>;
struct SnapshotTiles { friend auto member(SnapshotTiles); };
template struct AutoAccess<SnapshotTiles, &FirstPersonView::snapshotTiles>;
struct SmokeDraws { friend auto member(SmokeDraws); };
template struct AutoAccess<SmokeDraws, &FirstPersonView::_smokeDraws>;
struct CullSmoke { friend auto member(CullSmoke); };
template struct AutoAccess<CullSmoke, &FirstPersonView::cullSmokeDraws>;
struct DrawHalos { friend auto member(DrawHalos); };
template struct AutoAccess<DrawHalos, &FirstPersonView::drawLightHalos>;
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
struct Health { friend auto member(Health); };
template struct AutoAccess<Health, &BattleUnit::_health>;
struct DrawDecals { friend auto member(DrawDecals); };
template struct AutoAccess<DrawDecals, &FirstPersonView::drawDecals>;
struct AddGore { friend auto member(AddGore); };
template struct AutoAccess<AddGore, &FirstPersonView::addGore>;
struct AheadAxis { friend auto member(AheadAxis); };
template struct AutoAccess<AheadAxis, &FirstPersonView::_forward>;
struct RightAxis { friend auto member(RightAxis); };
template struct AutoAccess<RightAxis, &FirstPersonView::_right>;
struct UpAxis { friend auto member(UpAxis); };
template struct AutoAccess<UpAxis, &FirstPersonView::_up>;
struct TileSheet { friend auto member(TileSheet); };
template struct AutoAccess<TileSheet, &MapDataSet::_surfaceSet>;
struct DoorModel { friend auto member(DoorModel); };
template struct AutoAccess<DoorModel, &FirstPersonView::getModel>;
struct ChooseGround { friend auto member(ChooseGround); };
template struct AutoAccess<ChooseGround, &FirstPersonView::chooseGround>;
struct EvenSeams { friend auto member(EvenSeams); };
template struct AutoAccess<EvenSeams, &FirstPersonView::evenTerrainSeams>;
struct TileCache { friend auto member(TileCache); };
template struct AutoAccess<TileCache, &Tile::_cache>;
struct TileViews { friend auto member(TileViews); };
template struct AutoAccess<TileViews, &FirstPersonView::_tileViews>;
struct StandingHeight { friend auto member(StandingHeight); };
template struct AutoAccess<StandingHeight, &FirstPersonView::standingHeight>;
struct ShownCeiling { friend auto member(ShownCeiling); };
template struct AutoAccess<ShownCeiling, &FirstPersonView::shownCeiling>;
struct CraftMirrors { friend auto member(CraftMirrors); };
template struct AutoAccess<CraftMirrors, &FirstPersonView::_mirrors>;
struct TileMirror { friend auto member(TileMirror); };
template struct AutoAccess<TileMirror, &FirstPersonView::_mirrorOfTile>;
struct MirrorColour { friend auto member(MirrorColour); };
template struct AutoAccess<MirrorColour, &FirstPersonView::mirroredColor>;
struct TileFlags { friend auto member(TileFlags); };
template struct AutoAccess<TileFlags, &FirstPersonView::_tileFlags>;
struct Colours { friend auto member(Colours); };
template struct AutoAccess<Colours, &FirstPersonView::_colors>;
struct TileLights { friend auto member(TileLights); };
template struct AutoAccess<TileLights, &FirstPersonView::_tileLights>;
struct BurstPieces { friend auto member(BurstPieces); };
template struct AutoAccess<BurstPieces, &FirstPersonView::burstPieces>;
struct LastBodies { friend auto member(LastBodies); };
template struct AutoAccess<LastBodies, &VoxelUnits::_lastBodies>;
struct DissolvedActor { friend auto member(DissolvedActor); };
template struct AutoAccess<DissolvedActor, &FirstPersonView::dissolvedActor>;
struct Coating { friend auto member(Coating); };
template struct AutoAccess<Coating, &FirstPersonView::spawnBodyEffects>;
struct UnitGlides { friend auto member(UnitGlides); };
template struct AutoAccess<UnitGlides, &FirstPersonView::_unitGlides>;
struct AcidLevel { friend auto member(AcidLevel); };
template struct AutoAccess<AcidLevel, &BattleUnit::_scriptValues>;
struct Corrosion { friend auto member(Corrosion); };
template struct AutoAccess<Corrosion, &FirstPersonView::spawnCorrosion>;
struct AmmoTags { friend auto member(AmmoTags); };
template struct AutoAccess<AmmoTags, &RuleItem::_scriptValues>;
struct MuzzleBubbles { friend auto member(MuzzleBubbles); };
template struct AutoAccess<MuzzleBubbles, &FirstPersonView::spawnMuzzleBubbles>;
struct MarkerSpots { friend auto member(MarkerSpots); };
template struct AutoAccess<MarkerSpots, &FirstPersonView::_markerSpots>;
struct DrawMarkers { friend auto member(DrawMarkers); };
template struct AutoAccess<DrawMarkers, &FirstPersonView::drawMarkers>;
struct FlightDissolve { friend auto member(FlightDissolve); };
template struct AutoAccess<FlightDissolve, &FirstPersonView::finishFlightDissolve>;
struct TestStature { friend auto member(TestStature); };
template struct AutoAccess<TestStature, &BattleUnit::_standHeight>;
struct TestFloat { friend auto member(TestFloat); };
template struct AutoAccess<TestFloat, &BattleUnit::_floatHeight>;
struct ClearLiquid { friend auto member(ClearLiquid); };
template struct AutoAccess<ClearLiquid, &FirstPersonView::clearLiquidSurface>;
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

// Two painted lines, mirrored to test both directions. Use shaded bands
// so a change of shade cannot be mistaken for the edge of a lane.
static void checkFloorMarkings(Game &game)
{
	auto &lofts = *const_cast<std::vector<Uint16> *>(game.getMod()->getVoxelData());
	const auto original = lofts;
	lofts.assign(32, 0);
	std::fill(lofts.begin()+16, lofts.end(), 0xffff);
	SurfaceSet sheet(32,40);
	MapDataSet data("TEST_ROAD");
	data.*member(TileSheet{}) = &sheet;
	MapData floor(&data);
	floor.setLoftID(1,0);
	auto check = [&](auto source, auto expected) {
		auto *sprite = sheet.getFrame(0);
		for (int line=0; line<15; ++line)
		{
			const int edge=2*std::abs(7-line);
			for (int col=edge; col<32-edge; ++col)
				sprite->setPixel(col, 25+line, source(col,line));
		}
		FirstPersonView view(&game,128,72,0,0);
		const auto *road=(view.*member(DoorModel{}))(&floor,0,false,false);
		require(road && road->max[2]==1, "Road changed height");
		for (int y=0; y<16; ++y)
			for (int x=0; x<16; ++x)
				require(expected(x,y,road->color[1][y][x]), "Floor marking drifted or broke at a tile joint");
	};
	sheet.addFrame(0);
	for (int axis : {0, 1})
	{
		check([&](int col,int line) {
			const int across=(axis ? 31-col : col)+2*line;
			const bool paint=(across>=22 && across<28) || (across>=32 && across<38);
			return (paint ? 144 : 32)+line;
		}, [&](int x,int y,int color) {
			const int at=axis ? y : x;
			const bool paint=(at>=4 && at<7) || (at>=9 && at<12);
			return (color>>4)==(paint ? 9 : 2);
		});
	}
	// A thin diagonal joining a straight line in the same frame.
	check([](int col,int line) {
		const bool stripe=line>=4 && line<=8 && col>=2*line && col<=2*line+1;
		return (stripe || (col==17 && line<=8)) ? 144 : 32;
	}, [](int x,int y,int color) {
		return color==((y==8 && x<10) || (y<8 && x==y+1) ? 144 : 32);
	});
	// Grid intersections share pixels. Even lines in adjacent shades
	// of one palette group must continue uninterrupted to all four edges.
	auto grid=[](int x,int y) { return x%8==0 || y%8==7 ? 5 : 6; };
	check([&](int col,int line) {
		const int x=(col+2*line-14)/2;
		return grid(x,2*line+1-x);
	}, [&](int x,int y,int color) { return color==grid(x,y); });
	// Leave an isolated decal in its original projected position.
	check([](int col,int line) { return col==16 && line==6 ? 150 : 32; },
	      [](int x,int y,int color) { return color==((x==8 && y==8) ? 150 : 32); });
	data.*member(TileSheet{})=nullptr;
	lofts=original;
	std::cout << "ROAD_MARKINGS_OK: both axes, shaded lines, diagonal join and grid\n";
}

// Build the stock Scout layout with synthetic paint. Each sector is a separate
// destructible record. The collision fixture is a full block throughout.
static void checkScoutHull(Game &game)
{
	auto &table=const_cast<RuleFirstPerson&>(game.getMod()->getFirstPerson());
	const auto saved=table;
	YAML::YamlRootNodeReader rules(YAML::YamlString(
		"shapes:\n  - { game: '" + Options::getActiveMaster() +
		"', dataSet: TEST_SCOUT, smallScout: true, records: [0,1,2,3,4,5,6,7,10,16,17,18,19] }\n"),"scout");
	table.load(rules);
	SurfaceSet sheet(32,40);
	MapDataSet set("TEST_SCOUT");
	set.*member(TileSheet{})=&sheet;
	for (int i=0; i<27; ++i)
	{
		auto *art=sheet.addFrame(i);
		for (int y=0; y<40; ++y)
			for (int x=0; x<32; ++x) art->setPixel(x,y,i>=12 ? 247 : 244);
	}
	std::vector<std::unique_ptr<MapData>> parts;
	for (int i=0; i<20; ++i)
	{
		parts.emplace_back(new MapData(&set));
		auto *part=parts.back().get();
		set.getObjectsRaw()->push_back(part);
		part->setObjectType(i==9 || i==10 ? O_FLOOR : O_OBJECT);
		for (int z=0; z<12; ++z) part->setLoftID(2,z);
		for (int f=0; f<8; ++f)
			part->setSprite(f,i>=16 ? i+7 : i>=9 ? i-1 : i>=3 && i<=7 && f%2 ? i+9 : i);
	}
	FirstPersonView view(&game,128,72,0,0);
	auto model=[&](int i, int frame=0) {
		return (view.*member(DoorModel{}))(parts[i].get(),parts[i]->getSprite(frame),false,false);
	};
	for (int i=0; i<8; ++i)
	{
		const auto *panel=model(i);
		require(panel && !panel->empty && parts[i]->getLoftID(11)==2,"Lost a Scout panel or changed game geometry");
		require(!panel->color[23][8][8],"Collision fin above the dome");
	}
	require(model(5)->color[3][0][0]==244 && model(5,1)->color[3][0][0]==247,"Scout animation froze");
	require(model(10)->color[2][8][8] && !model(10)->color[3][8][8],"Scout beacon height");
	for (int i=16; i<20; ++i)
	{
		const auto *leg=model(i);
		for (const auto &layer : leg->color)
		{
			bool present=false;
			for (auto &row : layer) for (Uint8 color : row) present |= color!=0;
			require(present,"Disconnected Scout strut");
		}
	}
	// A replacement data set with the same name must keep its own shape.
	set.getObjectsRaw()->pop_back();
	FirstPersonView other(&game,128,72,0,0);
	const auto *custom=(other.*member(DoorModel{}))(parts[0].get(),0,false,false);
	require(custom && custom->color[23][8][8],"Small Scout override leaked onto custom terrain");
	set.getObjectsRaw()->clear();
	table=saved;
}

// Authored edge pixels, a transport ramp split across three tiles and a
// chain blast crossing the join between a landing site and a UFO deck.
static void checkTerrainJoins(Game &game)
{
	auto &lofts = *const_cast<std::vector<Uint16> *>(game.getMod()->getVoxelData());
	const auto original = lofts;
	lofts.assign(9*16, 0);
	for (int y=0; y<16; ++y)
	{
		lofts[16+y]=0x8000;
		lofts[32+y]=0xffff;
		if (y!=3) lofts[(3+y/4)*16+y]=0xffff;
		lofts[7*16+y]=0xc000;
		lofts[8*16+y]=y<2 ? 0xffff : 0;
	}
	checkScoutHull(game);
	SurfaceSet sheet(32,40);
	MapDataSet outside("TEST_OUTSIDE"), ship("TEST_SHIP");
	outside.*member(TileSheet{})=&sheet;
	ship.*member(TileSheet{})=&sheet;
	MapData west(&outside), ramp(&outside), ground(&outside), deck(&ship), hull(&ship);
	west.setObjectType(O_WESTWALL);
	west.setBlockValue(0,1,0,0,0,0); // opaque wall, not a glass pane
	hull.setObjectType(O_WESTWALL);
	ramp.setObjectType(O_OBJECT);
	ground.setLoftID(2,0);
	deck.setLoftID(2,0);
	for (int z=0; z<12; ++z) { west.setLoftID(1,z); hull.setLoftID(1,z); }
	for (int i=0; i<4; ++i) sheet.addFrame(i);
	for (int f=0; f<8; ++f)
	{
		ramp.setSprite(f,1);
		ground.setSprite(f,2);
		deck.setSprite(f,3);
	}
	for (int row=0; row<40; ++row)
		for (int col=0; col<32; ++col)
			for (int f=1; f<4; ++f) sheet.getFrame(f)->setPixel(col,row,32*f+3);
	for (int y=0; y<16; ++y)
		for (int z=0; z<24; ++z)
			sheet.getFrame(0)->setPixel(15-y,24+y/2-z,z==16 ? 77 : 110+y);
	{
		FirstPersonView view(&game,128,72,0,0);
		const auto *wall=(view.*member(DoorModel{}))(&west,0,false,false);
		for (int y=0; y<16; ++y)
		{
			require(wall->color[16][y][0]==77,"Broken wall trim");
			require(wall->color[12][y][0]==110+y,"West face lost a column");
		}
	}
	// #415. A two-voxel barn wall shows a rim, a full brick face and a
	// dark end. The end must never appear on either side of a long wall.
	for (bool north : {false,true})
	{
		MapData brick(&outside);
		brick.setObjectType(north ? O_NORTHWALL : O_WESTWALL);
		brick.setBlockValue(0,1,0,0,0,0);
		for (int z=0; z<12; ++z) brick.setLoftID(north ? 8 : 7,z);
		const int frame=north ? 5 : 4;
		sheet.addFrame(frame);
		for (int f=0; f<8; ++f) brick.setSprite(f,frame);
		Surface *art=sheet.getFrame(frame);
		for (int i=0; i<16; ++i)
		{
			const int x=north ? 14+i : 17-i;
			for (int z=0; z<24; ++z) art->setPixel(x,25+i/2-z,z==16 ? 77 : 110+i);
			art->setPixel(north ? 16+i : 15-i,1+i/2,80);
		}
		for (int x=0; x<2; ++x)
			for (int row=9; row<=32; ++row) art->setPixel(north ? 30+x : x,row,44);
		art->setPixel(north ? 14 : 17,1,80);
		art->setPixel(north ? 15 : 16,1,80);
		FirstPersonView view(&game,128,72,0,0);
		const auto *wall=(view.*member(DoorModel{}))(&brick,frame,false,false);
		for (int i=0; i<16; ++i)
			for (int depth=0; depth<2; ++depth)
			{
				const int x=north ? i : depth, y=north ? depth : i;
				require(wall->color[12][y][x]==110+i,"#415 wall end wrapped onto the face");
				require(wall->color[16][y][x]==77 && wall->color[23][y][x]==80,"#415 wall trim shifted");
			}
	}
	// Same sprite, same collision volume. Cream is filler on the sloping
	// wing but real paint on a console, even in a different animation frame.
	{
		auto &table=const_cast<RuleFirstPerson&>(game.getMod()->getFirstPerson());
		const auto saved=table;
		YAML::YamlRootNodeReader paint(YAML::YamlString(
			"filler:\n"
			"  - { dataSet: TEST_SHIP, records: [2], colors: [32,46,96,97], fallback: 242 }\n"
			"  - { dataSet: TEST_SHIP, colors: [46] }\n"
			"  - { dataSet: TEST_SHIP, records: [0], colors: [32] }\n"
			"  - { dataSet: TEST_SHIP, records: [], colors: [32] }\n"),"hull paint");
		table.load(paint);
		require(table.getFiller("TEST_SHIP",1) && table.getFiller("TEST_SHIP",1)->colors.test(46),
			"Missing data set default on the console");
		MapData wing(&ship), console(&ship), post(&ship);
		*ship.getObjectsRaw()={&wing,&console,&post};
		for (auto *part : {&wing,&console,&post})
		{
			part->setObjectType(O_OBJECT);
			for (int z=0; z<12; ++z) part->setLoftID(2,z);
			for (int f=0; f<8; ++f) part->setSprite(f,6+f%2);
		}
		FirstPersonView view(&game,128,72,0,0);
		for (int frame : {6,7})
		{
			sheet.addFrame(frame);
			auto *art=sheet.getFrame(frame);
			for (int y=0; y<40; ++y)
				for (int x=0; x<32; ++x) art->setPixel(x,y,y>=18 && x<16 ? 32 : 46);
			art->setPixel(16,6,90+frame);
			const auto *panel=(view.*member(DoorModel{}))(&console,frame,false,false);
			const auto *model=(view.*member(DoorModel{}))(&wing,frame,false,false);
			require(panel && model && panel->color[7][9][3]==32 && model->color[7][9][3]==46,"Shared hull and cabin paint");
			require(model->color[18][0][0]==90+frame,"Lost the navigation lamp");
			const auto *pillar=(view.*member(DoorModel{}))(&post,frame,false,false);
			require(pillar && pillar->color[7][9][3]==242,"Unpainted ramp post");
			for (const auto &layer : model->color)
				for (const auto &row : layer)
					for (Uint8 color : row) require(color && color!=32,"Hole or bright seam on the hull");
		}
		ship.getObjectsRaw()->clear();
		table=saved;
	}
	for (int base : {0,8,16})
	{
		ramp.setYOffset(base);
		ramp.setTerrainLevel(-base-4);
		for (int z=0; z<12; ++z) ramp.setLoftID(z>=base/2 && z<base/2+4 ? 3+z-base/2 : 0,z);
		FirstPersonView view(&game,128,72,0,0);
		const auto *model=(view.*member(DoorModel{}))(&ramp,1,false,false);
		for (int z=0; z<24; ++z)
			for (int y=0; y<16; ++y)
				for (int x=0; x<16; ++x)
					require(bool(model->color[z][y][x])==(z/2==base/2+y/4),"Ramp tread has a slit or added thickness");
		require(!lofts[3*16+3],"Ramp changed collision data");
	}
	// A gap in both the artwork and the shape must survive.
	sheet.getFrame(1)->setPixel(16,26,0);
	sheet.getFrame(1)->setPixel(16,27,0);
	{
		FirstPersonView view(&game,128,72,0,0);
		const auto *model=(view.*member(DoorModel{}))(&ramp,1,false,false);
		require(!model->color[17][3][3],"Filled an unpainted opening");
	}

	const bool flash=Options::fpsObstacleFlash;
	Options::fpsObstacleFlash=false;
	// #411. Basic and tracked snapshots must agree with the classic map.
	// Opening a door outside squad sight changes the simulation immediately
	// but must not cut a hole in the scene or replay a swing on rediscovery.
	for (int size : {4,64})
	{
		Language language;
		SavedBattleGame save(game.getMod(),&language,true);
		save.initMap(size,size,1);
		MapDataSet doors("TEST_DOORS");
		doors.*member(TileSheet{})=&sheet;
		MapData slide(&doors), shut(&doors), turned(&doors);
		*doors.getObjectsRaw()={&slide,&shut,&turned};
		for (auto *piece : {&slide,&shut,&turned})
		{
			piece->setObjectType(piece==&turned ? O_NORTHWALL : O_WESTWALL);
			piece->setFlags(piece==&slide,true,false,0,false,piece!=&slide,false,false,false);
			piece->setAltMCD(piece==&shut ? 2 : 1);
			for (int z=0;z<12;++z) piece->setLoftID(1,z);
			for (int i=0;i<8;++i) piece->setSprite(i,piece==&turned || (piece==&slide && i) ? 1 : 0);
		}
		const int index=size+1;
		auto *gate=save.getTile(index);
		gate->setDiscovered(true,O_FLOOR);
		gate->setMapData(&slide,0,0,O_WESTWALL);
		FirstPersonView view(&game,128,72,0,0);
		view.setSavedBattleGame(&save);
		auto snapshot=[&](){ (view.*member(SnapshotTiles{}))(); return (view.*member(TileViews{}))[index]; };
		const auto closed=snapshot();
		const auto *picture=gate->getSprite(O_WESTWALL).getBuffer();
		require(closed.part[O_WESTWALL] && picture,"Missing closed door fixture");
		require(gate->openDoor(O_WESTWALL)==1 && gate->isUfoDoorOpen(O_WESTWALL),"Hidden door blocked simulation");
		for (int i=0;i<8;++i)
		{
			gate->animate();
			require(gate->getSprite(O_WESTWALL).getBuffer()==picture && snapshot().part[O_WESTWALL]==closed.part[O_WESTWALL],
				"Unobserved sliding door exposed motion");
		}
		auto *westSide=save.getTile(index-1);
		westSide->setVisible(1);
		gate->setDiscovered(true,O_WESTWALL);
		require(gate->getSprite(O_WESTWALL).getBuffer()!=picture && snapshot().part[O_WESTWALL]!=closed.part[O_WESTWALL]
			&& !view.isDoorMoving(gate->getPosition(),O_WESTWALL),"Rediscovered sliding door stale or replayed");
		gate->closeUfoDoor();
		snapshot();
		require(gate->openDoor(O_WESTWALL)==1 && !gate->hiddenSlide(O_WESTWALL),"Door hidden from observer on far side");
		gate->closeUfoDoor();
		westSide->setVisible(-1);
		// An alien can cross and the door can close before the next player turn.
		gate->openDoor(O_WESTWALL);
		gate->animate();
		snapshot();
		gate->closeUfoDoor();
		require(!gate->hiddenSlide(O_WESTWALL) && snapshot().part[O_WESTWALL]==closed.part[O_WESTWALL],
			"Unseen door cycle left a visible trace");
		gate->setMapData(&shut,1,0,O_WESTWALL);
		const auto before=snapshot();
		require(gate->openDoor(O_WESTWALL)==0 && gate->getMapData(O_NORTHWALL)==&turned,"Hinge did not turn");
		const auto hidden=snapshot();
		require(hidden.part[O_WESTWALL]==before.part[O_WESTWALL] && !hidden.part[O_NORTHWALL] && hidden.swing[0]<0
			&& gate->getSprite(O_WESTWALL).getBuffer()==picture && !gate->getSprite(O_NORTHWALL),"Hidden hinge leaked");
		gate->setVisible(1);
		gate->setDiscovered(true,O_FLOOR);
		const auto seen=snapshot();
		require(!seen.part[O_WESTWALL] && seen.part[O_NORTHWALL] && seen.swing[0]<0,"Hinge replayed on rediscovery");
		require(gate->openDoor(O_NORTHWALL)==0 && snapshot().swing[0]>=0,"Watched hinge stopped animating");
		gate->setVisible(-1);
		gate->openDoor(O_WESTWALL);
		gate->setMapData(nullptr,-1,-1,O_NORTHWALL);
		require(!gate->displayPart(O_WESTWALL) && !gate->displayPart(O_NORTHWALL),"Destroyed door left a phantom");
	}
	std::cout<<"DOOR_SIGHT_OK hidden and observed doors, classic and 3D, full and tracked snapshots\n";
	for (int size : {4,48})
	{
		Language language;
		SavedBattleGame save(game.getMod(),&language,true);
		save.initMap(size,size,2);
		const int site=size*size-3, source=site+1, roof=site+size*size;
		save.getTile(site)->setMapData(&ground,0,0,O_FLOOR);
		save.getTile(site)->setMapData(&hull,0,0,O_WESTWALL);
		save.getTile(source)->setMapData(&deck,0,0,O_FLOOR);
		save.getTile(roof)->setMapData(&deck,0,0,O_FLOOR);
		FirstPersonView view(&game,128,72,0,0);
		view.setSavedBattleGame(&save);
		(view.*member(_ufoDataSets{})).insert("TEST_SHIP");
		auto snapshot=[&](){ (view.*member(SnapshotTiles{}))(); };
		auto paint=[&](){ return (view.*member(TileViews{}))[site].part[O_FLOOR]->color[1][8][8]; };
		auto indoors=[&](){ return (view.*member(TileLights{}))[site].roofed; };
		snapshot(); snapshot();
		require(indoors() && paint()==99,"Missing initial roof or hull floor");
		std::vector<int> entries(size*size*2,-1);
		entries[roof]=entries[source]=0;
		std::vector<FirstPerson::ChainHeldTile> held(1);
		held.front().parts[O_FLOOR]=&deck;
		held.front().revealAt=100;
		view.*member(_chainHeld{})=FirstPerson::ChainHeldTiles(&entries,&held,50);
		save.getTile(roof)->destroy(O_FLOOR,TILE);
		save.getTile(source)->setMapData(nullptr,-1,-1,O_FLOOR);
		snapshot();
		require(indoors() && paint()==99,"Chain exposed damage ahead of the visible blast");
		view.*member(_chainHeld{})={};
		// In play the chain forces full scans until its last held tile has cleared.
		view.*member(_snapshotTrackReady{})=false;
		snapshot();
		require(!indoors() && paint()==67,"Destroyed roof or deck still affects a neighbour");
		save.getTile(source)->setMapData(&deck,0,0,O_FLOOR);
		snapshot();
		require(paint()==99,"New deck did not refresh its neighbour");
	}
	// #404. The north side qualifies, the south is exactly 40%, the
	// west is an inland pond and the east has a four-tile pier.
	{
		Language language;
		SavedBattleGame save(game.getMod(), &language, true);
		save.initMap(20, 10, 1);
		MapData pond(&outside);
		pond.setLoftID(2, 0);
		for (int f=0; f<8; ++f) pond.setSprite(f, 2);
		for (int i=0; i<200; ++i) save.getTile(i)->setMapData(&ground, 0, 0, O_FLOOR);
		for (int i=1; i<=8; ++i)
		{
			save.getTile(i)->setMapData(&deck, 0, 0, O_FLOOR);
			save.getTile(180+i)->setMapData(&deck, 0, 0, O_FLOOR);
			save.getTile(i*20)->setMapData(&pond, 0, 0, O_FLOOR);
		}
		save.getTile(9)->setMapData(&pond, 0, 0, O_FLOOR);
		for (int y : {2,7}) save.getTile(y*20+19)->setMapData(&deck, 0, 0, O_FLOOR);
		FirstPersonView view(&game,128,72,0,0);
		view.setSavedBattleGame(&save);
		auto model = [&](MapData &data) {
			return const_cast<FirstPersonView::VoxelModel *>((view.*member(DoorModel{}))(&data,-1,false,false));
		};
		model(deck)->water = true;
		model(pond)->stillWater = 1;
		(view.*member(ChooseGround{}))();
		const auto &mask = view.*member(_waterAtEdge{});
		require(view.*member(_waterModel{}) == model(deck), "Missing water model");
		for (int x=0; x<20; ++x)
		{
			require(mask[x] & SeaBeyondY, "Water stopped in the middle of a coast");
			require(bool(mask[180+x] & SeaBeyondY) == (x>=1 && x<=8), "Expanded a river at exactly 40%");
		}
		for (int y=0; y<10; ++y)
		{
			require(!(mask[y*20] & SeaBeyondX), "Ocean leaked around a corner or out of a pond");
			require(bool(mask[y*20+19] & SeaBeyondX) == (y>=2 && y<=7), "Lost pier or widened coast");
		}
		require(save.getTile(12)->getMapData(O_FLOOR)==&ground, "Changed playable coastline");
		std::cout << "COAST_OK: independent sides, 40% boundary, shallow water, pond, pier and corners\n";
	}
	Options::fpsObstacleFlash=flash;
	outside.*member(TileSheet{})=nullptr;
	ship.*member(TileSheet{})=nullptr;
	lofts=original;
	std::cout << "TERRAIN_JOINS_OK: wall trim, three ramp sections, openings, roof and deck damage, tracked and full snapshots\n";
}

static void checkRendererCaches(Game &game);
static void checkBloodGuess(Game &game);

static void checkIncomingFire()
{
	IncomingFire fire;
	struct Cue { double angle; int elevation; IncomingFire::Kind kind; float opacity; };
	auto sample = [&](Uint32 now)
	{
		std::vector<Cue> cues;
		fire.forEach(now, [&](double angle, int elevation, IncomingFire::Kind kind, float opacity)
		{
			cues.push_back({ angle, elevation, kind, opacity });
		});
		return cues;
	};

	fire.note(0, 0, 1, IncomingFire::Wounded, 100);
	require(sample(100).empty(), "Unknown bearing produced an incoming fire cue");
	fire.note(10, 0, 1, IncomingFire::Wounded, 100);
	fire.note(0, -4, -1, IncomingFire::Absorbed, 200);
	const auto crossfire = sample(250);
	require(crossfire.size() == 2 && crossfire[0].kind != crossfire[1].kind, "Crossfire lost a direction");
	for (const auto &cue : crossfire)
	{
		if (cue.kind == IncomingFire::Wounded)
			require(std::cos(cue.angle) > 0.99 && cue.elevation == 1, "Wound bearing or height changed");
		else
			require(cue.kind == IncomingFire::Absorbed && std::sin(cue.angle) < -0.99 && cue.elevation == -1,
				"Armour hit bearing or height changed");
	}

	// Slightly different trajectories in one sector refresh a single marker.
	fire.note(10, 1, 1, IncomingFire::Wounded, 1400);
	fire.note(8, 0, 0, IncomingFire::NearMiss, 1500);
	const auto burst = sample(1700);
	require(burst.size() == 1 && burst[0].kind == IncomingFire::Wounded && burst[0].elevation == 1,
		"A near miss displaced a hit or the other sector did not expire");
	const auto fading = sample(2600);
	require(fading.size() == 1 && fading[0].opacity < burst[0].opacity && fading[0].opacity > 0, "Hit did not fade");
	require(sample(2900).empty(), "Burst marker outlived its last hit");

	// Switching soldiers must clear live cues without waiting for a timer.
	fire.note(-5, 0, 0, IncomingFire::Absorbed, 3000);
	fire.clear();
	require(sample(3000).empty(), "Incoming fire carried over to a different soldier");
	const Uint32 start = 0xffffffffu - 299u;
	fire.note(1, 1, 0, IncomingFire::NearMiss, start);
	const auto wrapped = sample(0);
	require(wrapped.size() == 1 && wrapped[0].kind == IncomingFire::NearMiss && wrapped[0].elevation == 0,
		"Near miss lost at tick rollover");
	require(sample(300).empty(), "Near miss lasted beyond 600 ms at tick rollover");
}

static void checkProjectileCamera()
{
	ProjectileCamera camera;
	const Position target(12, 17, 1), original(150, -120, 0), focus(80, 10, 1);
	camera.begin(ProjectileCamera::Smart, false, true, target);
	require(camera.frame(false, original), "Distant target was not framed");
	camera.after = focus;
	// Each minigun tracer starts off screen, crosses the target and goes wide.
	// Hold the view through the burst, including the individual impact puffs.
	for (int round = 1; round < 30; ++round)
	{
		camera.newRound(false);
		require(!camera.frame(false, focus), "Burst refocused between rounds");
		require(!camera.follow(false, false, focus), "Burst jumped back to the muzzle");
		require(!camera.follow(true, false, focus) && !camera.follow(false, false, focus), "Burst followed a stray tracer");
		camera.landed(target.toVoxel());
		require(!camera.hitPending, "Burst followed a stray impact puff");
	}
	camera.newRound(true);
	require(!camera.follow(true, false, focus) && !camera.follow(false, false, focus), "Burst chased the last tracer");
	camera.landed(target.toVoxel());
	require(camera.hitPending && camera.follow(false, true, focus), "Lost the final impact of a burst");
	require(camera.shouldReturn(focus) && camera.before == original, "Burst lost the starting view");
	require(!camera.shouldReturn(focus + Position(1, 0, 0)), "Burst overwrote a manual pan");
	require(!camera.shouldReturn(focus + Position(0, 0, 1)), "Burst overwrote a floor change");

	// A miss can leave the viewport even though the intended tile is visible.
	// Model Map's offset updates after both the flight and the final blast.
	const Position blast(-180, 90, 1);
	camera.begin(ProjectileCamera::Smart, false, true, target);
	require(!camera.frame(true, original) && !camera.frame(false, original), "Visible target moved the camera");
	require(!camera.shouldReturn(original), "Visible shot retained the last burst's return");
	require(!camera.follow(true, false, original) && camera.follow(false, false, original), "Miss escaped the viewport");
	camera.after = focus;
	require(!camera.follow(true, false, focus) && camera.follow(false, true, focus), "Off-screen blast was missed");
	camera.after = blast;
	require(camera.before == original && camera.shouldReturn(blast), "Blast replaced the original return position");

	// A blocked or skipped round may land before it ever enters the picture.
	camera.begin(ProjectileCamera::Smart, false, true, target);
	camera.frame(true, original);
	require(!camera.follow(false, false, original) && camera.follow(false, true, original), "Unseen approach lost its impact");
	camera.after = blast;
	const Position pan = blast + Position(12, 0, 0);
	camera.newRound(false);
	camera.landed(blast, true);
	require(camera.hitPending && camera.impact == blast, "Lost a mid-burst explosion");
	require(!camera.follow(false, true, pan) && !camera.shouldReturn(pan), "Later impact overrode a manual pan");

	camera.begin(ProjectileCamera::Smart, false, true, target);
	camera.frame(true, original);
	const Position upstairs = original + Position(0, 0, 1);
	require(!camera.follow(false, true, upstairs) && !camera.shouldReturn(upstairs), "Miss undid a manual floor change");

	for (int mode = ProjectileCamera::Smart; mode <= ProjectileCamera::Classic; ++mode)
	{
		camera.begin(mode, true, true, target);
		require(camera.mode == ProjectileCamera::Fixed && !camera.frame(false, original), "Alt or no-follow rule ignored");
		require(!camera.follow(false, true, original), "Impact ignored Alt or no-follow rule");
	}
	camera.begin(ProjectileCamera::Fixed, false, false, target);
	require(camera.steady() && !camera.frame(false, original) && !camera.follow(false, true, original), "Fixed followed a round");
	camera.begin(ProjectileCamera::Classic, false, false, target);
	require(!camera.steady() && !camera.pending && !camera.follow(false, true, original), "Smart interfered with Classic");
}

// #389. Disconnected specks of ink should give a cloud with depth, even
// edge-on. Its per-frame shot mask must follow the insects and leave gaps.
static void checkVoxelSwarms()
{
	using namespace VoxelBodies;
	SDL_Color palette[256] = {};
	palette[42].r = 70;
	palette[37].r = 210;
	std::vector<Uint8> art(FrameSize * FrameSize);
	require(!makeSwarm(art, 1, 21, palette), "Blank swarm lost sprite fallback");
	for (int i = 0; i < 12; ++i)
	{
		const int at = (16 + 6 * (i / 4)) * FrameSize + 20 + 6 * (i % 4);
		art[at] = 42;
		art[at + FrameSize + 1] = 37;
	}
	for (int tiles : {1, 2})
	{
		const int height = tiles == 1 ? 21 : 17;
		auto model = makeSwarm(art, tiles, height, palette);
		auto copy = makeSwarm(art, tiles, height, palette);
		require(model && copy && model->swarm && model->frames.size() == AnimFrames, "Missing swarm loop");
		require(model->frameAt(0, 1) == model->frameAt(1) && model->frameAt(AnimFrames) == model->frameAt(0),
			"Swarm frame offset or wrap changed");
		for (int f = 0; f < AnimFrames; ++f)
		{
			const auto &pose = *model->frameAt(f);
			require(pose.right == copy->frameAt(f)->right && pose.ahead == copy->frameAt(f)->ahead &&
				pose.up == copy->frameAt(f)->up && pose.hits == copy->frameAt(f)->hits, "Swarm changed on rebuild");
			require(pose.right != model->frameAt(f + 1)->right && !pose.hits.empty() &&
				std::count(pose.hits.begin(), pose.hits.end(), 0) > (int)pose.hits.size() / 2, "Frozen or solid swarm");
			for (size_t k = 0; k < pose.colour.size(); ++k)
			{
				require(pose.colour[k] == 42 || pose.colour[k] == 37, "Swarm lost mod colours");
				require(pose.hitAt(pose.right[k], pose.ahead[k], pose.up[k]), "Visible swarm voxel outside hit mask");
				require(std::hypot(pose.right[k], pose.ahead[k]) * model->unit <= 8 * tiles &&
					pose.up[k] >= 0 && pose.up[k] * model->unit <= height, "Insect left unit bounds");
			}
			for (int dir = 0; dir < 8; ++dir)
			{
				const double angle = dir * 0.7853981633974483;
				double left = 100, right = -100;
				for (size_t k = 0; k < pose.colour.size(); ++k)
				{
					const double x = pose.right[k] * std::cos(angle) + pose.ahead[k] * std::sin(angle);
					left = std::min(left, x);
					right = std::max(right, x);
				}
				require((right - left) * model->unit > 5 * tiles, "Swarm collapsed edge-on");
			}
		}
	}
	std::fill(art.begin(), art.end(), 42);
	require(!makeSwarm(art, 1, 21, palette), "Solid drawing was turned into insects");
	std::cout << "SWARM_OK" << std::endl;
}

static void checkHoverClearance()
{
	// A high disc with transparent padding. Two voxels of the 24-high room are the floor.
	constexpr int pitch = 68;
	Uint8 frame[64 * pitch] = {};
	frame[11 * pitch + 30] = frame[25 * pitch + 32] = 1;
	using FirstPerson::fitHoverSprite;
	require(fitHoverSprite(40, frame, pitch, 22, 1).anchor == 33, "hovering sprite clipped by ceiling");
	require(fitHoverSprite(40, frame, pitch, 22, 0.8).anchor == 38, "hover fit ignored unit scale");
	require(fitHoverSprite(40, frame, pitch, 48, 1).anchor == 40, "hover changed under a high ceiling");
	frame[39 * pitch + 32] = 1;
	require(fitHoverSprite(40, frame, pitch, 22, 1).anchor == 40, "hover fit buried grounded art");

	// A grounded X-Piratez sprite with tall art in a sewer tunnel.
	frame[11 * pitch + 30] = 0;
	frame[14 * pitch + 30] = 1;
	const auto wader = fitHoverSprite(40, frame, pitch, 21, 1, true);
	require(wader.anchor == 40 && std::abs(wader.scale * 26 - 21) < 1e-6, "Wader clipped under the roof");
	require(fitHoverSprite(40, frame, pitch, 30, 1, true).scale == 1, "Wader shrank in open air");

	// #369. The four-part hover frame straddles the floor diamond.
	Uint8 tall[64 * pitch] = {};
	tall[15 * pitch + 32] = tall[57 * pitch + 32] = 1;
	for (double ceiling : {22.0, 25.0, 64.0})
	{
		auto body = fitHoverSprite(48, tall, pitch, ceiling, 1, false, 19, 6);
		require((body.anchor - 58) * body.scale >= std::min(6.0, ceiling - 19) - 0.5
			&& (body.anchor - 15) * body.scale <= ceiling, "Oversize hover body clipped");
	}

	// X-Com Files Betarian. The body spans rows 8..30. Two detached
	// rows at the end of the source frame used to pin it to the ceiling.
	frame[39 * pitch + 32] = 0;
	for (int row : {8, 30, 46, 47}) frame[row * pitch + 31] = 1;
	const auto fit = fitHoverSprite(40, frame, pitch, 22, 1);
	require((fit.anchor - 8) * fit.scale <= 22 && fit.anchor > 31 && fit.scale >= 0.85, "Betarian ceiling clearance");
	require(fitHoverSprite(40, frame, pitch, 48, 1).scale == 1, "open air changed sprite size");
	// #389. Captured Betarian bounds after trimming the two stray rows.
	// Keep the same proportions and clearance in the hover sprite and model.
	frame[46 * pitch + 31] = frame[47 * pitch + 31] = 0;
	const auto hovering = fitHoverSprite(40, frame, pitch, 22, 1, false, 10, 12);
	require(std::abs(23 * hovering.scale - 10) < 1e-6 && (hovering.anchor - 31) * hovering.scale >= 12 - hovering.scale,
		"Betarian sprite should hover at its own height");
	VoxelUnitModel betarian;
	betarian.lowest = 14.875f;
	betarian.highest = 32.125f;
	betarian.unit = 0.5f;
	betarian.fitHeight(10);
	const double lift = 12.0 - betarian.lowest;
	require(std::abs(betarian.highest + lift - 22) < 1e-5 && std::abs(34.5 * betarian.unit - 10) < 1e-5
		&& betarian.ceilingDrop(22, 1, lift) < 1e-5, "Betarian model must match its hover volume");

	VoxelUnitModel model;
	model.lowest = 14.5f;
	model.highest = 29;
	model.fitHeight(0);
	model.fitHeight(20);
	require(model.unit == 1 && model.lowest == 14.5f && model.highest == 29, "Natural model size changed");
	require(model.ceilingDrop(22, 1, 0) == 7, "hovering voxels clipped by ceiling");
	require(model.ceilingDrop(48, 1, 0) == 0, "hovering voxels lowered in open air");
	require(model.ceilingDrop(22, 1, 2) == 9, "hover fit ignored animation lift");
	model.lowest = 0.5f;
	require(model.ceilingDrop(22, 1, 0) == 0, "hover fit buried voxel feet");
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
	checkFloorMarkings(game);
	checkRendererCaches(game);
	checkTerrainJoins(game);
	checkBloodGuess(game);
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

// No external mod files. The Deep One keeps its stock effect until a mod
// actually assigns acid strength to its attack.
static void checkCorrosion()
{
	Mod mod;
	RuleItem deep("DEEP_ONE_WEAPON", 0), other("TEST", 0);
	require(!FirstPerson::scriptedAcid(&mod, &deep), "Stock Deep One gained corrosion");
	using Tag = ScriptValues<RuleItem>::Tag;
	mod.getScriptGlobal()->addTagType<Tag>();
	const auto tag = mod.getScriptGlobal()->addTag<Tag>("Tag.ACID_STRENGTH", "int");
	require(bool(tag), "Missing test tag");
	(deep.*member(AmmoTags{})).set(tag, 14);
	require(!FirstPerson::scriptedAcid(&mod, &deep), "An unrelated tag activated TWoTS corrosion");
	auto &looks = const_cast<RuleFirstPerson &>(mod.getFirstPerson());
	looks.setActiveMods("xcom2", {"OpenXcom3D", "TWoTS"});
	require(FirstPerson::scriptedAcid(&mod, &deep) && !FirstPerson::scriptedAcid(&mod, &other),
		"Acid strength leaked between items");

	FirstPersonView view(nullptr, 16, 16, 0, 0);
	auto &pool = view.*member(_particles{});
	auto &colors = view.*member(Colours{});
	colors.firefly = 80;
	colors.bubble = 64;
	view.setParticles(true);
	const float origin[] = {8, 8, 12};
	const int previous = Options::fpsParticles;
	for (int setting : {0, 1, 2})
	{
		Options::fpsParticles = setting;
		for (bool sea : {false, true})
		{
			pool.clear();
			colors.underwater = sea;
			(view.*member(Corrosion{}))(origin, 24, true);
			const auto bubbles = std::count_if(pool.all().begin(), pool.all().end(),
				[](const auto &p){ return p.kind == FirstPersonParticles::BUBBLE; });
			require(pool.all().empty() == (setting == 0) && (bubbles > 0) == (sea && setting != 0),
				"Corrosion ignored depth or particle setting");
		}
	}
	// The rotated map projects from far away. Count distance from its centre
	// and stop emitting as soon as the unit is hidden or the spray takes effect.
	using UnitTag = ScriptValues<BattleUnit>::Tag;
	mod.getScriptGlobal()->addTagType<UnitTag>();
	const auto level = mod.getScriptGlobal()->addTag<UnitTag>("Tag.ACID_LEVEL", "int");
	require(bool(level), "Missing test coating");
	Language language;
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR", 0);
	StatAdjustment difficulty{};
	SavedBattleGame save(&mod, &language, true);
	save.initMap(1, 1, 2);
	auto *unit = new BattleUnit(&mod, &rules, FACTION_HOSTILE, 7, nullptr, &armor, &difficulty, 0, nullptr);
	save.getUnits()->push_back(unit);
	view.*member(_save{}) = &save;
	view.setIsoScale(320, 180, 1);
	view.setIsoTurn(45);
	view.setIsoCamera(144, 58, 0, 0, 1);
	auto emits = [&](int strength, bool visible)
	{
		pool.clear();
		unit->setVisible(visible);
		(unit->*member(AcidLevel{})).set(level, strength);
		(view.*member(UnitGlides{}))[unit] = {{8, 8, 0}, SDL_GetTicks()};
		(view.*member(Coating{}))(0.1f);
		return !pool.all().empty();
	};
	looks.setActiveMods("xcom2", {"OpenXcom3D", "OTHER"});
	require(!emits(14, true), "An unrelated ACID_LEVEL tag emitted effects");
	looks.setActiveMods("xcom2", {"OpenXcom3D", "TWoTS"});
	require(emits(14, true) && !emits(14, false) && !emits(0, true), "3DIso coating visibility or cure failed");
	view.*member(_save{}) = nullptr;
	Options::fpsParticles = previous;
	std::cout << "TWOTS_ACID_OK scripted override, surface, underwater, particles off\n";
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
	require(!table.turretSprite("TURTLE.PCK") && !table.turretSprite("DRONE.PCK")
		&& table.projectileVisual("STR_LASER_RIFLE", DT_10) == DT_10,
		"TWoTS art escaped into an unrelated mod");
	RuleFirstPerson tw;
	tw.setActiveMods("xcom1", {"OpenXcom3D", "TWoTS", "XcomUtil_Infinite_Gauss"});
	require(!tw.twots() && !tw.twotsInfiniteGauss(), "Wrong master enabled TWoTS");
	tw.setActiveMods("xcom2", {"TWoTS", "XcomUtil_Infinite_Gauss"});
	require(!tw.twots() && !tw.twotsInfiniteGauss(), "Integration active without Oxce3D");
	tw.setActiveMods("xcom2", {"OpenXcom3D", "XcomUtil_Infinite_Gauss"});
	require(!tw.twots() && !tw.twotsInfiniteGauss(), "Infinite Gauss alone enabled TWoTS");
	tw.setActiveMods("xcom2", {"OpenXcom3D", "XcomUtil_Infinite_Gauss", "TWoTS"});
	require(tw.twots() && tw.twotsInfiniteGauss(), "Infinite Gauss integration missing");
	tw.setActiveMods("xcom2", {"OpenXcom3D", "TWoTS"});
	tw.load(rules["firstPerson"]);
	require(tw.turretSprite("TURTLE.PCK") && !tw.twotsInfiniteGauss(), "TWoTS alone forced Infinite Gauss");
	const auto *drone = tw.turretSprite("DRONE.PCK");
	require(drone && drone->size == 1 && drone->hover.size() == 4, "Missing TWoTS drone cycle");
	// Only the four ranged TWoTS lasers in their custom slot get beams.
	for (const char *id : { "STR_LASER_CARBINE", "STR_LASER_PISTOL", "STR_LASER_RIFLE", "STR_LASER_SMG" })
		require(tw.projectileVisual(id, DT_10) == DT_LASER && tw.projectileVisual(id, DT_AP) == DT_AP,
			"Custom laser effect escaped its slot");
	require(tw.projectileVisual("STR_LASER", DT_10) == DT_10 && tw.projectileVisual("OTHER", DT_10) == DT_10,
		"Custom laser effect escaped its item");
	// #343. Test the shipped rules, including the mod's replacement items.
	for (const char *id : { "CELATID_WEAPON", "AUX_CELATID_WEAPON", "AUX_GREEN_ACID_SPIT", "AUX_PURPLE_ACID_SPIT",
		"SPC_PURPLE_ACID_SPIT_WEAK", "AUX_STRIX_WEAPON", "AUX_SILACOID_WEAPON_MELEE" })
		require(table.getItemLook(id) && table.getItemLook(id)->deathEffect == CorpseEffect::Acid, "Acid effect missing");
	for (const char *id : { "DEEP_ONE_WEAPON", "AUX_AQUAMAN_WEAPON" })
		require(table.getItemLook(id) && table.getItemLook(id)->deathEffect == CorpseEffect::Electric, "Electrical effect missing");
	YAML::YamlRootNodeReader reset(YAML::YamlString("items:\n  - types: [AUX_AQUAMAN_WEAPON]\n    deathEffect: normal\n"), "effect override");
	table.load(reset);
	require(table.getItemLook("AUX_AQUAMAN_WEAPON")->deathEffect == CorpseEffect::Normal &&
	        table.getItemLook("DEEP_ONE_WEAPON")->deathEffect == CorpseEffect::Electric, "Effect override escaped its item");
	RuleFirstPerson piratez;
	piratez.setActiveMods("xcom1", {"OpenXcom3D", "piratez"});
	piratez.load(rules["firstPerson"]);
	const auto *explorer = piratez.getBlood("SECTOID_ARMOR_P9");
	require(explorer && explorer->color == std::vector<int>({208, 32, 24}) && explorer->bleeds == -1,
		"Explorer blood must override colour alone");
	require(!table.getBlood("SECTOID_ARMOR_P9") && !piratez.getBloodByRace("STR_SECTOID") && !piratez.getBlood("SECTOID_ARMOR_P3"),
		"Explorer blood escaped its X-Piratez armour");
	const auto *zombie = table.getBloodByRace("STR_ZOMBIE");
	const auto *walker = table.getBlood("SECTOPOD_ARMOR");
	const auto *race = table.getBloodByRace("STR_SECTOPOD");
	const auto *reaper = table.getBlood("REAPER_ARMOR");
	require(walker && walker->bleeds == 0 && race && race->bleeds == 0 && reaper && reaper->bleeds == 1,
		"Sectopods must use machine effects while Reapers still bleed");
	require(zombie && zombie->bleeds == 1 && zombie->color.size() == 3 && zombie->color[1] > zombie->color[0]
		&& zombie->color[1] > zombie->color[2], "Zombie race lacks a green visual fallback");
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

// #351. At 30 Hz a one-voxel door can be between both samples of a fast puff.
static void checkImpactBarriers()
{
	using P = FirstPersonParticles;
	P pool;
	for (int hz : { 15, 30, 60, 120 })
		for (int sign : { -1, 1 })
			for (bool closed : { true, false })
			{
				pool.clear();
				auto door = [closed](int x, int, int) { return closed && x == 10; };
				for (auto kind : { P::CHUNK, P::WISP })
				{
					P::Particle p{};
					p.kind = kind; p.impact = true; p.life = 1; p.stain = 1;
					p.pos[0] = 10.5f - sign * 2.45f;
					p.vel[0] = sign * 90.0f; p.vel[1] = 48.0f; p.drag = 5;
					pool.add(p);
				}
				int stains = 0;
				for (int frame = 0; frame < hz / 5; ++frame)
					pool.update(1.0f / hz, door, [&](const P::Particle &, const float *point, int face) {
						require(face == (sign > 0 ? 1 : 0) && point[0] == (sign > 0 ? 10 : 11), "Wrong door stain face");
						++stains;
					});
				require(stains == (closed ? 1 : 0) && pool.all().size() == (closed ? 1u : 2u), "Wrong number of contacts");
				for (const auto &p : pool.all())
					require((p.pos[0] - 10.5f) * sign * (closed ? -1 : 1) >= 0.5f, "Impact crossed a door or stopped in open air");
			}
	// Smoke from a burning object may emerge. Impact particles inside a newly closed door may not.
	pool.clear();
	P::Particle smoke{};
	smoke.kind = P::WISP; smoke.life = 1; smoke.pos[0] = 10.2f; smoke.vel[0] = 80;
	pool.add(smoke); smoke.impact = true; pool.add(smoke);
	pool.update(0.05f, [](int x, int, int) { return x == 10; });
	require(pool.all().size() == 1 && !pool.all().front().impact, "Door closure changed environmental smoke");
	const float from[3] = { 0.5f, 0.5f, 0.5f };
	float end[3] = { 2, 2, 0.5f };
	require(P::clip(from, end, [](int x, int y, int) { return x == 0 && y == 1; }) == 3 && end[1] < 1, "Corner leak");
	std::cout << "IMPACT_BARRIERS_OK: 15/30/60/120 Hz, both directions, open/closed door, stains, smoke, corner\n";
}

// Stored blood trails must also respect doors with no 3D camera active.
static void checkBloodLandings()
{
	Mod mod;
	Language language;
	SurfaceSet sheet(32,40);
	sheet.addFrame(0);
	MapDataSet data("TEST_GATE");
	MapData door(&data);
	door.setFlags(true,true,false,0,false,false,false,false,false);
	for (int i=0; i<8; ++i) door.setSprite(i,0);
	for (int i=0; i<12; ++i) door.setLoftID(1,i);
	auto &lofts = *const_cast<std::vector<Uint16> *>(mod.getVoxelData());
	lofts.resize(16, 0);
	lofts.resize(32, 0x8000); // One voxel thick, along the west edge.
	SavedBattleGame save(&mod,&language,true);
	save.initMap(2,1,1);
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR",0);
	StatAdjustment difficulty{};
	BattleUnit unit(&mod,&rules,FACTION_HOSTILE,7,nullptr,&armor,&difficulty,0,nullptr);
	unit.setPosition(Position(0,0,0));
	unit.setTile(save.getTile(0),&save);
	const bool trails = Options::fpsBloodTrails, bleeding = Options::alienBleeding;
	Options::fpsBloodTrails = Options::alienBleeding = true;
	auto crosses = [&]() {
		auto &blood = save.getBlood();
		blood.clear();
		for (int x=1; x<=6; ++x) FirstPerson::bleedHit(&save,&unit,8,Position(-x,0,0));
		bool across = false;
		for (size_t i=0; i<blood.size(); i+=3) if (blood[i] == 1) across = true;
		return !blood.empty() && across;
	};
	Tile *gate = save.getTile(1);
	data.*member(TileSheet{}) = &sheet;
	gate->setMapData(&door,0,0,O_WESTWALL);
	// #420. Deferred spatter hits the camera-side wall face and stays
	// with the source tile, including after rounding to save precision.
	const bool gore = Options::fpsObliterationGore;
	Options::fpsObliterationGore = true;
	FirstPersonView view(nullptr,128,72,0,0);
	view.*member(_save{}) = &save;
	(view.*member(Colours{})).blood[1] = 100;
	auto splashed = [&]() {
		auto &marks = save.getGore();
		marks.clear();
		const int hp = unit.*member(Health{});
		unit.*member(Health{}) = 0;
		const float away[3] = {0,0,1};
		view.obliterateUnit(&unit,away,0,false,true,false);
		unit.*member(Health{}) = hp;
		bool wall = false;
		for (size_t i=0; i<marks.size(); i+=5)
		{
			require(marks[i] < 16*8 && marks[i+1] < 16*8, "Hidden splash leaked into another tile");
			if (((marks[i+3] >> 8) & 7)==2) wall = true;
		}
		return wall;
	};
	require(splashed(), "Closed door missed the hidden spray");
	gate->openDoor(O_WESTWALL);
	require(!splashed(), "Open door caught the hidden spray");
	gate->closeUfoDoor();
	Options::fpsObliterationGore = gore;
	const bool closed = crosses();
	const bool near = !save.getBlood().empty();
	gate->openDoor(O_WESTWALL);
	const bool open = crosses();
	gate->closeUfoDoor();
	const bool shut = crosses();
	gate->setMapData(nullptr,-1,-1,O_WESTWALL);
	const bool gone = crosses();
	data.*member(TileSheet{}) = nullptr;
	Options::fpsBloodTrails = trails;
	Options::alienBleeding = bleeding;
	require(near && !closed && open && !shut && gone, "Persistent drops ignored the current door state");
	std::cout << "BLOOD_LANDINGS_OK: closed, open, reclosed, removed door with no view\n";
}

// Stock acid clamps health to zero. Replace the actor only after a visible
// effect, including when the fallen soldier was carrying the camera.
static void checkAcidCollapse()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod,&language,true);
	save.initMap(1,1,1);
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR",0);
	BattleUnit unit(&mod,&rules,FACTION_PLAYER,1,nullptr,&armor,nullptr,0,nullptr);
	unit.setPosition(Position(0,0,0));
	unit.setTile(save.getTile(0),&save);
	unit.*member(Health{}) = 0;
	VoxelUnits voxels;
	auto model = std::make_shared<VoxelUnitModel>();
	model->right = {0}; model->ahead = {0}; model->up = {8};
	model->colours.assign(16, 64);
	(voxels.*member(LastBodies{}))[unit.getId()] = model;
	const bool oldVoxel = Options::fpsVoxelUnits;
	const int oldParticles = Options::fpsParticles;
	Options::fpsVoxelUnits = true;
	for (bool ownView : {false,true})
	{
		FirstPersonView view(nullptr,128,72,0,0);
		view.*member(_save{}) = &save;
		(view.*member(TileViews{})).assign(1, {});
		view.useVoxelUnits(&voxels);
		view.setCameraUnit(ownView ? &unit : nullptr);
		auto melted = [&]() { return (view.*member(DissolvedActor{}))(&unit); };
		Options::fpsParticles = 0;
		require(!view.fatalShotEffect(&unit, CorpseEffect::Dissolve, true) && !melted(), "Invisible effect removed collapse");
		Options::fpsParticles = 1;
		require(!view.fatalShotEffect(&unit, CorpseEffect::Acid, true) && !melted(), "Ordinary acid death dissolved");
		require(view.fatalShotEffect(&unit, CorpseEffect::Dissolve, true) && melted(), "Acid overkill retained normal collapse");
		require(!(view.*member(_particles{})).all().empty() && !view.wasObliterated(&unit), "Acid removed the recoverable item");
	}
	Options::fpsVoxelUnits = oldVoxel;
	Options::fpsParticles = oldParticles;
	std::cout << "ACID_COLLAPSE_OK: camera victim, observer, ordinary death, particles off and body retention\n";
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
	// The sprite extends beyond a closed door. Even before update(), its
	// projected pieces and the trails they generate must be on the near side.
	auto &tiles = view.*member(TileViews{});
	tiles.assign(2, {});
	FirstPersonView::VoxelModel wall{};
	for (auto &layer : wall.color) for (auto &row : layer) row[10] = 1;
	tiles[0].part[O_WESTWALL] = &wall;
	pieces.push_back({ { 13, 8, 12 }, 64 });
	particles.clear();
	(view.*member(BurstPieces{}))(pieces, middle, away, 0, false, false, true, 1, { 64 }, 0.0f);
	require(particles.all().size() > pieces.size(), "Missing spray at door");
	for (const auto &p : particles.all()) require(p.impact && p.pos[0] < 10, "Particle born through door");
	tiles[0].part[O_WESTWALL] = nullptr;
	particles.clear();
	(view.*member(BurstPieces{}))(pieces, middle, away, 0, false, false, true, 1, { 64 }, 0.0f);
	const auto &open = particles.all();
	require(std::any_of(open.begin(), open.end(), [](const auto &p) {
		return p.kind == FirstPersonParticles::CHUNK && p.pos[0] == 13;
	}), "Open doorway blocked pieces");
	pieces.pop_back();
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
	// #399. The shader receives the entire native picture including the HUD.
	// Swap channels to prove it ran, and verify every row with and without bands.
	{
		OpenGL output;
		output.init(width / 2, height / 2);
		output.set_fragment_shader("uniform sampler2D tex; void main() { gl_FragColor = texture2D(tex, gl_TexCoord[0].xy).bgra; }");
		glLinkProgram(output.glprogram);
		GLint linked = 0;
		glGetProgramiv(output.glprogram, GL_LINK_STATUS, &linked);
		require(linked, "Unable to link test display filter");
		for (int band : {0, 3})
		{
			output.refresh(false, width - 2*band, height - 2*band, width, height,
				band, band, band, band, OpenGL::Pass::Composed);
			GLint bound = 0;
			glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
			require((GLuint)bound == output.gltexture, "Post-filter did not restore the game's texture");
			std::vector<Uint8> filtered(pixels.size());
			glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, filtered.data());
			require(glGetError() == GL_NO_ERROR, "OpenGL post-filter read failed");
			for (int y = band; y < height - band; ++y)
				for (int x = band; x < width - band; ++x)
				{
					const size_t i = ((size_t)y * width + x) * 4;
					require(filtered[i] == pixels[i+2] && filtered[i+1] == pixels[i+1] && filtered[i+2] == pixels[i],
						"Display filter lost, flipped or rescaled the native picture");
				}
			pixels.swap(filtered);
		}
	}
	// Use a nonzero origin. A HUD pixel inside must survive along with
	// every pixel outside the rectangle, even after a full-screen frame.
	Surface inset(40,24);
	SDL_Color palette[256] = {};
	palette[7] = {34,87,139,0};
	inset.setPalette(palette);
	SDL_FillRect(inset.getSurface(),nullptr,7);
	SDL_Rect mark = {24,31,1,1};
	SDL_FillRect(screen,&mark,SDL_MapRGB(screen->format,250,80,20));
	glClearColor(250.0f / 255, 80.0f / 255, 20.0f / 255, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	FirstPerson::presentInset(&inset,12,17);
	FirstPerson::presentAtFlipOpenGl(screen,0,0,width,height,height);
	glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
	require(glGetError()==GL_NO_ERROR,"OpenGL inset read failed");
	for (int y=0;y<height;++y)
	for (int x=0;x<width;++x)
	{
		const bool inside=x>=12 && x<52 && y>=17 && y<41 && !(x==24 && y==31);
		const Uint8 *p=&pixels[((size_t)(height-1-y)*width+x)*4];
		require(p[0]==(inside?34:250) && p[1]==(inside?87:80) && p[2]==(inside?139:20) && p[3]==255,
			"OpenGL inset damaged a neighbouring panel or its HUD");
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
    // At 2x, four rows of a low unit extending across the floor must still
    // cover eight screen rows. Exercise the depth-tested camera on both paths.
    SDL_FillRect(sprite.getSurface(), nullptr, 0);
    for (int y=28; y<32; ++y) for (int x=5; x<11; ++x) sprite.setPixel(x,y,200);
    view.setIsoScale(320,180,2);
    view.setIsoOnCard(true);
    for (double turn : {0.0, 90.0, 180.0, 270.0})
    {
        view.setIsoTurn(turn); view.setIsoTilt(0); view.setIsoCamera(144,43,0,0,0);
        FirstPersonGpu::Frame frame{};
        FirstPersonViewGpuAccess::fillFrame(view,frame,1);
        frame.rayScale=frame.samples=1;
        require(gpu->castRays(frame,output,nullptr),"Grounded sprite floor failed");
        for (int renderer=0; renderer<2; ++renderer)
        {
            view.*member(_depthBuffer{})=depth;
            SDL_FillRect(view.getSurface(),nullptr,0);
            view.*member(GpuRecording{})=false;
            view.*member(GpuOnly{})=renderer!=0;
            if (renderer) (view.*member(BeginGpuEffects{}))();
            auto &steps=view.*member(DrawList{}); steps.emplace_back(); auto &step=steps.back();
            step.kind=std::decay_t<decltype(step)>::Sprite;
            step.sprite.sprite=&sprite; step.sprite.anchorX=8; step.sprite.anchorY=28;
            step.sprite.world[0]=step.sprite.world[1]=24; step.sprite.world[2]=1;
            step.sprite.unit=&unit; step.sprite.pose=decltype(step.sprite.pose)::Lying;
            (view.*member(ReplayDrawList{}))();
            if (renderer) require((view.*member(DrawGpuEffects{}))(),"Grounded GPU sprite failed");
            int pixels=0;
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) if (view.getPixel(x,y)==200) ++pixels;
            std::cout << "ISO_FOOT_ROWS " << width << " " << turn << " " << renderer << " " << pixels << std::endl;
            require(pixels==12*8,"Grounded sprite lost rows at the floor");
        }
    }
    view.setIsoOnCard(false);
    view.setIsoScale(320,180,width/320.0);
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
    auto &leanCount=view.*member(_leanCount{});
    leanCount=0; // This fixture edits the snapshot directly.
    view.setFlightCamera(wallEye,0,-60,0.7,1000,nullptr,1);
    for(int repeat=0;repeat<50;++repeat)view.cardAxes(anchor,1,column,row);
    require(leanCount==1,"Repeated visibility rays rescanned identical terrain");
    const double againstWall=row[2];
    view.setFlightCamera(wallEye,180,-60,0.7,1000,nullptr,1);
    view.cardAxes(anchor,1,column,row);
    require(leanCount==2 && row[2]<againstWall,"Turning reused the wall behind the old camera angle");
    const double shifted[3]={23.5,24,1};
    view.cardAxes(shifted,1,column,row);
    require(leanCount==3,"Moving the sprite reused the previous wall clearance");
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
    leanCount=0; // A new snapshot replaces the wall with a fence.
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
static void checkPaletteScaling()
{
	const bool hqx = Options::useHQXFilter, xbrz = Options::useXBRZFilter, scaleFilter = Options::useScaleFilter;
	Options::useHQXFilter = Options::useXBRZFilter = Options::useScaleFilter = false;
	SDL_PixelFormat indexed{};
	indexed.BytesPerPixel = 1;
	indexed.BitsPerPixel = 8;
	for (int scale : { 2, 3, 4 }) // 3x exercises the general path.
	for (int width : { 1, 7, 320, 640 })
	{
		SDL_Surface src{}, dst{};
		src.format = dst.format = &indexed;
		src.w = width;
		src.h = width > 10 ? width * 5 / 8 : 9;
		dst.w = width * scale;
		dst.h = src.h * scale;
		src.pitch = src.w + 3;
		dst.pitch = dst.w + 5;
		std::vector<Uint8> in(src.pitch * src.h + 2, 0x9b), out(dst.pitch * dst.h + 2, 0xbd), expected = out;
		src.pixels = in.data() + 1;
		dst.pixels = out.data() + 1;
		for (int y = 0; y < src.h; ++y)
		for (int x = 0; x < src.w; ++x)
			in[1 + y * src.pitch + x] = (x + 17 * y) & 255;
		for (int y = 0; y < dst.h; ++y)
		for (int x = 0; x < dst.w; ++x)
			expected[1 + y * dst.pitch + x] = in[1 + (y / scale) * src.pitch + x / scale];
		require(Zoom::_zoomSurfaceY(&src, &dst, 0, 0) == 0 && out == expected, "Software scaling changed pixels or row padding");
	}
	Options::useHQXFilter = hqx;
	Options::useXBRZFilter = xbrz;
	Options::useScaleFilter = scaleFilter;
	std::cout << "PALETTE_SCALE_OK: 2x, 3x and 4x, 320x200, 640x400, narrow rows, unaligned buffers and guards\n";
}

// Exercise the actual indexed inset without relying on any game assets.
struct FadePile { friend auto member(FadePile); };
template struct AutoAccess<FadePile, &FirstPersonView::fadePile>;
struct Basis { friend auto member(Basis); };
template struct AutoAccess<Basis, &FirstPersonView::updateBasis>;

static void checkPiles(SavedBattleGame &save)
{
	FirstPersonView view(nullptr,128,72,0,0);
	view.setEye(8,8,12);
	view.lookAlong(2);
	(view.*member(Basis{}))();
	view.*member(HalfFov{})=1;
	view.setPointer(64,36,0);
	view.setPointerAim(Position(136,8,12),true);
	const bool saved=Options::fpsSeeThroughCorpses;
	Options::fpsSeeThroughCorpses=true;
	Surface sprite(32,40);
	sprite.drawRect(8,0,16,32,1);
	auto &steps=view.*member(DrawList{});
	steps.emplace_back();
	auto &draw=steps.back().sprite;
	draw.sprite=&sprite; draw.anchorX=16; draw.anchorY=32;
	auto fades=[&](int x,int y) {
		draw.world[0]=16*x+8; draw.world[1]=16*y+8;
		return (view.*member(FadePile{}))(draw,{save.getTile(Position(x,y,0))});
	};
	for(int i=0;i<8;++i)
		require(fades(2,0)&&fades(3,0)&&fades(4,0)&&!fades(2,1),"Overlapping piles flicker or affect neighbours");
	require(!fades(8,0)&&!fades(9,0),"Target tile or farther pile faded");
	sprite.clear();
	require(!fades(2,0),"Empty sprite faded");
	sprite.drawRect(8,0,16,32,1);
	Options::fpsSeeThroughCorpses=false;
	require(!fades(2,0),"See-through Off ignored");
	Options::fpsSeeThroughCorpses=saved;
	std::cout<<"PILE_FADE_OK\n";
}

static void checkMinimap()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(10,10,2);
	checkPiles(save);
	MapDataSet data("MINIMAP");
	SurfaceSet sheet(32,40);
	sheet.addFrame(0);
	data.*member(TileSheet{}) = &sheet;
	MapData door(&data), lift(&data);
	door.setFlags(true,true,false,0,false,false,false,false,false);
	lift.setFlags(false,false,false,0,true,false,false,false,false);
	for (int i=0; i<8; ++i) { door.setSprite(i,0); lift.setSprite(i,0); }
	Unit rules("MINIMAP_UNIT");
	Armor armor("MINIMAP_ARMOR",0);
	BattleUnit unit(&mod,&rules,FACTION_PLAYER,1,nullptr,&armor,nullptr,0,nullptr);
	unit.setPosition(Position(4,4,0));
	{
		(*mod.getInventories())["STR_GROUND"]=new RuleInventory("STR_GROUND",0);
		SavedBattleGame sight(&mod,&language,true);
		sight.initMap(10,10,1);
		TileEngine engine(&sight,&mod);
		Tile *here=sight.getTile(unit.getPosition());
		for (int i=0;i<3;++i)
		{
			engine.calculateFOV(&unit,true,false);
			require(here->getVisible()==1,"Repeated FOV accumulated extra observers");
		}
		BattleUnit other(&mod,&rules,FACTION_PLAYER,3,nullptr,&armor,nullptr,0,nullptr);
		other.addToVisibleTiles(here);
		unit.clearVisibleTiles();
		require(here->getVisible()==1,"Clearing one observer hid a teammate's view");
		other.clearVisibleTiles();
		require(here->getVisible()==0 && here->isDiscovered(O_FLOOR),"Exploration kept out-of-sight tiles live");
	}
	StatAdjustment difficulty{};
	auto *contact = new BattleUnit(&mod,&rules,FACTION_HOSTILE,2,nullptr,&armor,&difficulty,0,nullptr);
	save.getUnits()->push_back(contact);
	contact->setPosition(Position(2,4,0));
	contact->setTile(save.getTile(contact->getPosition()),&save);
	contact->setVisible(false);
	Tile *gate = save.getTile(Position(7,4,0));
	gate->setMapData(&door,0,0,O_WESTWALL);
	auto *shaft = save.getTile(Position(3,6,0));
	shaft->setMapData(&lift,0,0,O_FLOOR);
	Surface frame(156,126);
	SDL_Color palette[256] = {};
	palette[1] = {5,9,16,0};
	palette[2] = {255,136,35,0};
	palette[3] = {55,225,249,0};
	palette[4] = {255,42,37,0};
	palette[5] = {255,235,49,0};
	palette[6] = {39,53,70,0};
	palette[7] = {232,223,150,0};
	palette[8] = {153,54,49,0};
	palette[9] = {255,132,195,0};
	frame.setPalette(palette);
	FirstPersonMinimap map;
	map.frame = &frame;
	const int style = Options::fpsMinimapStyle, orientation = Options::fpsMinimapOrientation;
	const bool trail = Options::fpsMinimapTrail, alerts = Options::fpsMinimapAlerts;
	const int size = Options::fpsMinimap, range = Options::fpsMinimapRange;
	Options::fpsMinimap = 1;
	Options::fpsMinimapRange = 0;
	Options::fpsMinimapAlerts = true;
	Options::fpsMinimapStyle = Options::fpsMinimapOrientation = 0;
	Options::fpsMinimapTrail = true;
	auto draw = [&](int yaw=-90, bool fade=false) {
		const auto p = unit.getPosition();
		map.rememberStep(unit);
		map.draw(save,unit,p.x+0.5,p.y+0.5,yaw,80,fade);
	};
	draw();
	require(frame.getPixel(78,68)==5 && frame.getPixel(103,68)==1 && frame.getPixel(66,88)==1,
		"Unknown terrain leaked or player arrow missing");
	shaft->setDiscovered(true,O_FLOOR);
	gate->setDiscovered(true,O_WESTWALL);
	draw();
	require(frame.getPixel(103,68)==2 && frame.getPixel(66,88)==3,"Discovered door or lift missing");
	require(gate->openDoor(O_WESTWALL)==1,"Test door did not open");
	draw();
	require(frame.getPixel(103,68)==2,"Unseen door change leaked");
	gate->setVisible(1);
	gate->setDiscovered(true,O_FLOOR);
	draw();
	require(frame.getPixel(103,68)!=2,"Open doorway not traversable on minimap");
	gate->closeUfoDoor();
	draw();
	require(frame.getPixel(103,68)==2,"Reclosed doorway missing from minimap");
	gate->setMapData(nullptr,-1,-1,O_WESTWALL);
	draw();
	require(frame.getPixel(103,68)!=2,"Destroyed doorway still on minimap");
	contact->setVisible(true);
	draw();
	require(frame.getPixel(58,68)==4,"Visible contact missing");
	Options::fpsMinimapOrientation = 1;
	draw(180);
	require(frame.getPixel(78,86)==5 && frame.getPixel(78,66)==4,"View up lost its forward bias or rotated contact");
	// Range is independent of window pixels. Auto at size 3 and fixed
	// Wide both halve distances relative to Close, even at the same yaw.
	Options::fpsMinimap = 3;
	draw(180);
	require(frame.getPixel(78,76)==4, "Large auto map did not double the width in tiles");
	Options::fpsMinimapRange = 1;
	draw(180);
	require(frame.getPixel(78,66)==4,"Changing range did not override Auto");
	Options::fpsMinimap = 1;
	Options::fpsMinimapRange = 3;
	draw(180);
	require(frame.getPixel(78,76)==4,"Fixed wide range depends on window size");
	Options::fpsMinimapRange = 0;
	Options::fpsMinimapOrientation = 0;
	Options::fpsMinimapStyle = 1;
	draw();
	require(frame.getPixel(64,60)==4 && frame.getPixel(78,68)==5,"Isometric contact or arrow misplaced");
	contact->setVisible(false);
	draw();
	require(frame.getPixel(64,60)!=4,"Hidden contact retained by the cache");
	Options::fpsMinimapStyle = 0;
	unit.setPosition(Position(5,4,0));
	draw();
	require(frame.getPixel(68,68)==7,"Previous step missing");
	BattleUnit teammate(&mod,&rules,FACTION_PLAYER,3,nullptr,&armor,nullptr,0,nullptr);
	teammate.setPosition(unit.getPosition());
	map.rememberStep(teammate);
	map.draw(save,teammate,5.5,4.5,-90,80,false);
	require(frame.getPixel(68,68)!=7,"Soldiers shared a trail");
	draw();
	require(frame.getPixel(68,68)==7,"Returning to the first soldier lost their trail");
	Options::fpsMinimapTrail = false;
	draw();
	require(frame.getPixel(68,68)!=7,"Disabled trail still visible");
	Options::fpsMinimapTrail = true;
	map.rememberStep(unit);
	unit.setPosition(Position(6,4,0));
	map.rememberStep(unit); // walking with the window closed
	unit.setPosition(Position(5,4,0));
	draw();
	require(frame.getPixel(88,68)==7,"Reopening the window lost the path");
	unit.setPosition(Position(5,4,1));
	draw();
	require(frame.getPixel(88,68)==1 && frame.getPixel(56,88)==1,"Old floor or trail leaked upstairs");
	draw(-90,true);
	require(frame.getPixel(3,13)==0 && frame.getPixel(78,68)==5,"Aiming fade or selected arrow lost");
	// #365. Placed above an impassable prop and a walkable step
	// of identical height, only the latter hole gets a stair glyph.
	MapData barrel(&data), stair(&data);
	for (MapData *object : {&barrel,&stair})
	{
		object->setTerrainLevel(-12);
		object->setTUCosts(object==&barrel?255:4,4,4);
		for(int i=0;i<8;++i)object->setSprite(i,0);
		const int x=object==&barrel?3:7;
		auto *below=save.getTile(Position(x,5,0));
		below->setMapData(object,0,0,O_OBJECT);
		below->setDiscovered(true,O_FLOOR);
		auto *above=save.getTile(Position(x,5,1));
		above->setDiscovered(true,O_FLOOR);
		above->setVisible(1);
	}
	draw();
	require(frame.getPixel(58,78)!=3&&frame.getPixel(98,78)==3,"Stair marker ignored the terrain walking cost");
	// Direction cues stay at the rim, follow the projection and cannot
	// move to the next soldier or be downgraded by a close pass.
	map.incoming(unit,1,0,0,false);
	draw();
	require(frame.getPixel(148,68)==8,"Missing subtle near miss");
	map.incoming(unit,1,0,1,true);
	map.incoming(unit,1,0,0,false);
	draw();
	require(frame.getPixel(148,68)==9,"Near miss replaced a stronger hit");
	Options::fpsMinimapOrientation = 1;
	draw(0);
	require(frame.getPixel(78,18)==9,"Incoming bearing failed to turn with the view");
	map.draw(save,teammate,5.5,4.5,0,80,false);
	require(frame.getPixel(78,18)!=9,"New soldier inherited the last soldier's warning");
	Options::fpsMinimapAlerts = false;
	map.incoming(unit,1,0,1,true);
	draw(0);
	require(frame.getPixel(78,18)!=9,"Disabled alerts still visible");
	Options::fpsMinimap = size;
	Options::fpsMinimapRange = range;
	Options::fpsMinimapAlerts = alerts;
	Options::fpsMinimapTrail = trail;
	Options::fpsMinimapStyle = style;
	Options::fpsMinimapOrientation = orientation;
	data.*member(TileSheet{}) = nullptr;
	std::cout << "MINIMAP_OK: discovery, dynamic doors, lift, visibility, projections, range, view bias, alerts, trail, floor and fade\n";
}

static void checkSlidingDoorPaint()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(1,2,1);
	MapDataSet data("TEST_HULL");
	MapData door(&data), hull(&data);
	door.setFlags(true,true,false,0,false,false,false,false,false);
	door.setObjectType(O_WESTWALL);
	hull.setObjectType(O_WESTWALL);
	for (int i=0; i<8; ++i) { door.setSprite(i,0); hull.setSprite(i,1); }
	FirstPersonView view(nullptr,128,72,0,0);
	view.*member(_save{})=&save;
	// Seed the cached closed and cutout shapes without needing any original LOFT or PCK data.
	auto model = [&](bool cut) { return const_cast<FirstPersonView::VoxelModel*>((view.*member(DoorModel{}))(&door,0,cut,false)); };
	auto *closed = model(false), *opening = model(true);
	SurfaceSet sheet(32,40);
	sheet.addFrame(0); sheet.addFrame(1);
	data.*member(TileSheet{})=&sheet;
	sheet.getFrame(0)->setPixel(1,19,241);
	sheet.getFrame(1)->setPixel(17,11,245); // Only this pixel of the door is covered.
	save.getTile(0)->setMapData(&door,0,0,O_WESTWALL);
	save.getTile(1)->setMapData(&hull,1,0,O_WESTWALL);
	for (auto *shape : {closed,opening})
	{
		shape->empty=false;
		for (int y=0;y<16;++y) shape->color[4][y][0]=y<8 ? 250 : 241;
	}
	(view.*member(EvenSeams{}))();
	for (auto *shape : {closed,opening})
		for (int y=0;y<16;++y) require(shape->color[4][y][0]==250, "Hidden door paint spread onto the hull");
	sheet.getFrame(0)->setPixel(12,5,241); // The artist also used this colour in plain sight.
	closed->color[4][8][0]=241;
	(view.*member(EvenSeams{}))();
	require(closed->color[4][8][0]==241, "Visible sliding door detail was recoloured");
	data.*member(TileSheet{})=nullptr;
	view.*member(_save{})=nullptr;
	std::cout << "DOOR_PAINT_OK: hidden filler, closed and cutout shapes, visible paint preserved\n";
}

struct WatchHits { friend auto member(WatchHits); };
template struct AutoAccess<WatchHits, &FirstPersonView::watchUnits>;

// #419. Old damage must not acquire a fresh timestamp on re-entry.
// The next hit can land before the view has rendered even one frame.
static void checkHitReentry()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	save.initMap(1,1,1);
	Unit rules("TARGET");
	Armor armor("SUIT",0);
	StatAdjustment difficulty{};
	auto *unit = new BattleUnit(&mod,&rules,FACTION_HOSTILE,7,nullptr,&armor,&difficulty,0,nullptr);
	save.getUnits()->push_back(unit);
	unit->setPosition(Position(0,0,0));
	unit->setVisible(true);
	for (bool iso : {false,true})
	{
		FirstPersonView view(nullptr,128,72,0,0);
		view.*member(_save{}) = &save;
		if (iso) view.setIsoCamera(64,36,0,0,0);
		auto watch = [&] { (view.*member(WatchHits{}))(); };
		int &hp = unit->*member(Health{});
		hp = 30;
		watch();
		view.markNoHarm();
		view.setVisible(false);
		view.noteHit(unit, true);
		hp = 16;
		view.setVisible(true);
		watch();
		require(!view.getHitMarkTick() && !view.getNoHarmTick(), "Replayed damage after changing views");
		view.setVisible(false);
		view.setVisible(true);
		hp = 12;
		view.setVisible(true); // normal 3DIso update
		watch();
		require(view.getHitMarkTick() && !view.getHitMarkKill(), "Lost a live hit after switching views");
		view.setVisible(false);
		hp = 0;
		view.setVisible(true);
		watch();
		require(!view.getHitMarkTick(), "Replayed a hidden kill");
	}
	std::cout << "HIT_REENTRY_OK: FPS and 3DIso, hidden damage, no harm, live hit and kill\n";
}

static void checkBodyDropAndDiscovery()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	YAML::YamlRootNodeReader enabled(YAML::YamlString("enabled: true"), "fixture");
	const_cast<RuleFirstPerson&>(mod.getFirstPerson()).load(enabled);
	RuleInventory *ground = new RuleInventory("STR_GROUND", 0);
	(*mod.getInventories())["STR_GROUND"] = ground;
	save.initMap(1, 1, 3);
	save.initUtilities(&mod, true);
	Tile *bottom = save.getTile(Position(0,0,0)), *mid = save.getTile(Position(0,0,1)), *top = save.getTile(Position(0,0,2));
	SurfaceSet sheet(32,40);
	sheet.addFrame(0);
	MapDataSet data("TEST_FLOOR");
	data.*member(TileSheet{})=&sheet;
	MapData floor(&data), support(&data);
	support.setTerrainLevel(-24);
	bottom->setMapData(&floor,0,0,O_FLOOR);
	top->setMapData(&floor,0,0,O_FLOOR);
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR",0);
	StatAdjustment difficulty{};
	BattleUnit unit(&mod,&rules,FACTION_HOSTILE,7,nullptr,&armor,&difficulty,0,nullptr);
	RuleItem corpseRules("TEST_CORPSE",0);
	corpseRules.*member(ItemType{}) = BT_CORPSE;
	int id = 0;
	BattleItem corpse(&corpseRules,&id);
	corpse.setUnit(&unit);
	for (int hp : { 15, 0 })
	{
		unit.*member(Health{}) = hp;
		unit.instaFalling();
		unit.setPosition(top->getPosition());
		top->addItem(&corpse,ground);
		save.getTileEngine()->applyGravity(top);
		require(corpse.getTile()==top, "Supported body fell");
		mid->setMapData(&support,0,0,O_OBJECT);
		top->destroy(O_FLOOR, TILE);
		save.getTileEngine()->applyGravity(top);
		require(corpse.getTile()==top, "Body fell through a full-height object");
		mid->destroy(O_OBJECT, TILE);
		FirstPerson::settlePileAbove(&save,mid);
		require(corpse.getTile()==bottom && unit.getPosition()==bottom->getPosition() && top->getInventory()->empty(), "Body left on destroyed support");
		const double lift=FirstPerson::bodyDropLift(&save,&corpse);
		require(lift>46 && lift<=48, "Two-level drop missed its starting height");
		SDL_Delay(65);
		require(FirstPerson::bodyDropLift(&save,&corpse)<lift, "Body did not move");
		bottom->removeItem(&corpse);
		require(FirstPerson::bodyDropLift(&save,&corpse)==0, "Picked-up body kept falling");
		FirstPerson::clearAirFalls();
		top->setMapData(&floor,0,0,O_FLOOR);
	}
	FirstPersonView view(nullptr,128,72,0,0);
	view.*member(_save{})=&save;
	(view.*member(Colours{})).blood[1]=100;
	view.setEye(80,80,48);
	const bool savedGore=Options::fpsObliterationGore, trails=Options::fpsBloodTrails;
	const int savedParticles=Options::fpsParticles;
	Options::fpsParticles=2; Options::fpsBloodTrails=false; Options::fpsObliterationGore=true;
	unit.setVisible(false);
	const float away[3]={0,0,1};
	const auto seed = RNG::getSeed();
	require(!view.obliterateUnit(&unit,away,0,false,true,true), "Hidden death reported as witnessed");
	auto &marks=save.getGore();
	// #420. The pool and surrounding spray are independent persistent
	// marks. No live particles or gameplay RNG while the room is hidden.
	auto checkSpray = [&] {
		require(marks.size() >= 15 && marks.size()%5 == 0, "Hidden death left only a pool");
		require((view.*member(_particles{})).all().empty(), "Hidden death leaked live particles");
		require(RNG::getSeed()==seed, "Visual aftermath changed gameplay randomness");
		for (size_t i=0; i<marks.size(); i+=5)
			require(marks[i+3]==(100 | (5<<8) | (1<<11)), "Missing deferred flag, floor normal or blood colour");
	};
	checkSpray();
	const auto impact = marks;
	marks.clear();
	bottom->addItem(&corpse,ground);
	view.obliterateBody(&corpse,away,0,false,true,false);
	checkSpray();
	bottom->removeItem(&corpse);
	marks.clear();
	view.softBurst(&unit,{},away,away,FirstPersonView::SoftBlast,0,false,false);
	checkSpray();
	marks.clear();
	view.obliterateUnit(&unit,away,0,false,true,false);
	require(marks==impact, "Classic ISO changed hidden aftermath");
	const int hidden=marks[3];
	(view.*member(DrawDecals{}))();
	require(marks[3]==hidden, "Never-seen floor revealed a kill");
	bottom->setDiscovered(true,O_FLOOR);
	(view.*member(DrawDecals{}))();
	require(marks[3]==hidden, "Remembered fog exposed an unseen kill");
	bottom->setVisible(1);
	(view.*member(DrawDecals{}))();
	for (size_t i=3; i<marks.size(); i+=5)
		require(marks[i]==(100 | (5<<8)), "Visible floor did not recover its blood colour and normal");
	marks.clear();
	// #401. A visible hit on a concealed casualty can be witnessed without
	// revealing the unit. Off-screen deaths above must stay deferred.
	for (bool iso : {false,true})
	{
		FirstPersonView shot(nullptr,128,72,0,0);
		shot.*member(_save{})=&save;
		if (iso) shot.setIsoCamera(64,36,0,0,0);
		(shot.*member(Colours{})).blood[1]=100;
		auto &particles=shot.*member(_particles{});
		require(shot.obliterateUnit(&unit,away,0,false,false,true), "Visible blast still played the normal death cry");
		require(!unit.getVisible() && !particles.all().empty() && !marks.empty(),
			"Missing visible spray or concealed unit was revealed");
		marks.clear();
	}
	// Look straight down on the same saved 2x2 pool. A screen-space cap
	// used to reduce its actual radius below eight voxels at close range.
	const float centre[3]={8,8,0};
	(view.*member(AddGore{}))(centre,100,8,4,false);
	(view.*member(AheadAxis{}))[2]=-1;
	(view.*member(RightAxis{}))[0]=1;
	(view.*member(UpAxis{}))[1]=-1;
	view.*member(HalfFov{})=1;
	(view.*member(Colours{})).runDarkest[100]=15;
	for (double distance : {48.,24.,16.,10.,6.})
	{
		view.setEye(8,8,distance*std::sqrt(1.5));
		auto &depth=view.*member(_depthBuffer{});
		depth.assign(128*72,float(distance));
		for (int y=0;y<72;++y) std::fill_n(view.getRaw(0,y),128,32);
		(view.*member(DrawDecals{}))();
		int right=0;
		for (int y=34;y<38;++y)
		for (int x=64;x<128;++x)
			if ((view.getPixel(x,y)&0xf0)==96) right=std::max(right,x-63);
		const double extent=std::min(64.,8.*64./distance);
		std::cout << "POOL_RADIUS depth=" << distance << " pixels=" << right << " expected=" << extent << '\n';
		require(std::abs(right-extent)<2.1,"Approaching a pool changed its world radius");
	}
	marks.clear();
	(view.*member(AddGore{}))(centre,100,1,4,false);
	(view.*member(AddGore{}))(centre,100,8,4,false);
	require(marks.size()==5 && marks[4]==64,"A small drop swallowed the arriving 2x2 pool");
	marks.clear();
	Options::fpsObliterationGore=false;
	view.obliterateUnit(&unit,away,0,false,true,true);
	require(marks.empty(), "Gore disabled still saved a stain");
	Options::fpsObliterationGore=savedGore; Options::fpsBloodTrails=trails; Options::fpsParticles=savedParticles;
	FirstPerson::clearAirFalls();
	data.*member(TileSheet{})=nullptr;
	std::cout << "BODY_DROP_DISCOVERY_OK: support, two levels, death, unconscious, pickup, fog, discovery and Gore off\n";
}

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
	view.*member(_save{}) = &save;
	tiles.clear();
	const double impact[3] = { 8, 8, 2 };
	require((view.*member(StandingHeight{}))(impact, nullptr) == impact[2], "Impact before first draw lost its ground height");
	tiles.assign(4, {});
	FirstPersonView::VoxelModel floor{}, wall{}, liquid{};
	for (int z=0; z<8; ++z) floor.color[z][8][8]=1;
	for (int z=0; z<24; ++z) wall.color[z][8][8]=1;
	tiles[0].part[O_FLOOR] = &floor;
	tiles[1].part[O_WESTWALL] = &wall;
	tiles[2].part[O_FLOOR] = &floor;
	Unit rules("TEST_LOKNAR");
	Armor armor("TEST_ARMOR",0);
	BattleUnit unit(&mod,&rules,FACTION_PLAYER,1,nullptr,&armor,nullptr,0,nullptr);
	unit.setPosition(Position(0,0,0));
	unit.*member(TestStature{})=17;
	unit.*member(TestFloat{})=0;
	auto check = [&](double x, double z, double expected, bool loose = false) {
		const double foot[] = {x,8,z};
		double height = -1000;
		require(view.standingHeightNow(foot,height,loose ? nullptr : &unit) && std::abs(height-expected)<1e-6,
			"Wrong visual floor support");
	};
	check(8,-6,8); check(8,0,8); check(24,0,0); check(8,20,20);
	// #339. The paddy's solid water layer ends at 2. A rice stalk at the
	// centre continues to 8. The unit wades, while the camera clears the water.
	SurfaceSet sheet(32,40);
	sheet.addFrame(0);
	MapDataSet data("TEST_PADDY");
	data.*member(TileSheet{})=&sheet;
	MapData ground(&data);
	ground.setTerrainLevel(4);
	auto *tile = save.getTile(Position(0,0,0));
	tile->setMapData(&ground,0,0,O_FLOOR);
	// X-Piratez XBR_20, XB3BITZ3 record 15. A Loknar's default
	// eye is at 13.5, inside the translucent layer at [13,14).
	const int ghostSetting = Options::fpsGhostParts, unitSize = Options::fpsUnitSize;
	Options::fpsGhostParts=1;
	Options::fpsUnitSize=100;
	floor.liquidHeight=13; floor.ghost=&liquid; liquid.color[13][8][8]=1;
	for (int z=2; z<8; ++z) floor.color[z][8][8]=0;
	check(8,0,5.5); check(8,0,14,true); check(7,0,0);
	unit.kneel(true); check(8,0,5.5); unit.kneel(false);
	unit.*member(TestFloat{})=4; check(8,0,14); unit.*member(TestFloat{})=0;
	unit.*member(TestStature{})=22; check(8,0,3);
	unit.*member(TestStature{})=30; check(8,0,2); // The bed limits how far a tall unit sinks.
	unit.*member(TestStature{})=17;
	Options::fpsUnitSize=80; check(8,0,7.2);
	require(view.minimumEyeZ(8,8,0)==16 && view.minimumEyeZ(7,8,0)==2, "Sewer camera or gap");
	view.setCameraUnit(&unit);
	auto eyeAfterSnapshot = [&](double z) {
		view.setEye(8,8,z);
		(view.*member(ClearLiquid{}))();
		return (view.*member(Eye{}))[2];
	};
	require(eyeAfterSnapshot(13.5)==16 && eyeAfterSnapshot(9)==16 && eyeAfterSnapshot(19)==19,
		"First frame or crouched eye intersected sludge");
	view.setHiddenFloor(0);
	require(eyeAfterSnapshot(13.5)==13.5, "Hidden lift floor moved eye");
	view.setHiddenFloor(-1);
	Options::fpsGhostParts=0;
	check(8,0,2);
	require(view.minimumEyeZ(8,8,0)==4 && eyeAfterSnapshot(13.5)==13.5, "Invisible liquid moved eye");
	view.setCameraUnit(nullptr);
	Options::fpsGhostParts=ghostSetting;
	Options::fpsUnitSize=unitSize;
	std::cout << "WADING_OK: standing, kneeling, floating, first frame, gaps and ghost settings" << std::endl;
	FirstPersonView::VoxelModel paddy{};
	for (int z=0;z<2;++z) for (auto &row : paddy.color[z]) std::fill_n(row,16,1);
	for (int z=2;z<8;++z) paddy.color[z][8][8]=1;
	paddy.stillWater=1 << 7;
	tiles[0].part[O_FLOOR]=&paddy;
	check(8,-4,0); check(7,-4,0);
	require(view.minimumEyeZ(8,8,0)==4 && view.minimumEyeZ(7,8,0)==4, "A rice stalk moved the eye");
	require(view.minimumEyeZ(24,8,0)==0, "A wall became camera support");
	// The shore of POLAR 65 has a full face and a sparse bed. The top
	// stays level across the seam, only on columns painted as water.
	paddy.color[0][8][1]=0;
	require(view.minimumEyeZ(1,8,0)==4, "Camera dipped into the water seam");
	check(1,0,2,true);
	paddy.color[1][8][1]=0;
	require(view.minimumEyeZ(1,8,0)==2, "An open gap became water");
	paddy.stillWater=0;
	check(8,-4,2); check(7,-4,2);
	for (int z=2;z<8;++z) paddy.color[z][8][9]=1;
	check(8,-4,8); // A wider raised feature still supports the unit.
	// TFTD CORAL 2 has a walk height of 4 and a solid top at 10.
	// A step onto it crosses the tile boundary halfway up the walk.
	ground.setTerrainLevel(0);
	tile->setMapData(&ground,0,0,O_FLOOR);
	floor.liquidHeight=0;
	floor.ghost=nullptr;
	tiles[0].part[O_FLOOR]=&floor;
	for (int z=2;z<8;++z) floor.color[z][8][8]=0;
	MapData rock(&data);
	rock.setSpecialType(0,O_OBJECT);
	rock.setTerrainLevel(-4);
	rock.setTUCosts(1,1,1);
	FirstPersonView::VoxelModel coral{};
	for (int z=0;z<10;++z) for (auto &row : coral.color[z]) std::fill_n(row,16,1);
	coral.max[2]=9;
	tiles[0].part[O_OBJECT]=&coral;
	tile->setMapData(&rock,0,0,O_OBJECT);
	check(8,4,10); check(0,2,10); check(8,11,11);
	floor.stillWater=1;
	check(8,4,4);
	floor.stillWater=0;
	check(8,4,4,true); // Loose items retain their existing placement.
	rock.setTUCosts(255,255,255);
	check(8,4,4);
	rock.setTUCosts(1,1,1);
	rock.setTerrainLevel(0);
	check(8,0,2); // Walk-through scenery does not raise a unit.
	rock.setTerrainLevel(-4);
	for (int z=10;z<24;++z) coral.color[z][8][8]=1;
	coral.max[2]=23;
	check(8,4,4); // A wall or tall column is not a step.
	tile->setMapData(nullptr,-1,-1,O_OBJECT);
	tiles[0].part[O_OBJECT]=nullptr;
	check(8,0,2);
	std::cout << "CORAL_SUPPORT_OK: level ground, step, rock, blocked, tall and removed objects" << std::endl;
	tiles.clear();
	require(view.minimumEyeZ(8,8,0)==2, "Unprimed camera can start under the map");
	tile->setMapData(nullptr,-1,-1,O_FLOOR);
	data.*member(TileSheet{})=nullptr;
	require(view.minimumEyeZ(8,8,0)==0, "Destroyed floor still supports the camera");
	std::cout << "PADDY_OK: rice, shallows, dry ground, raised support, first frame and missing floor" << std::endl;
	view.*member(_save{})=nullptr;
}

// On the GPU even an unrotated map uses the turned camera. Its cutaway
// must remove the same ceiling as the map renderer, including on a drone.
static void checkCutawayCeiling()
{
	FirstPersonView view(nullptr,128,72,0,0);
	auto cut = [&]() { return (view.*member(ShownCeiling{}))(24); };
	require(cut()==24, "First-person view lost the physical ceiling");
	for (bool onCard : {false,true})
	for (double turn : {0.,90.,225.})
	for (double tilt : {0.,15.})
	{
		view.setIsoOnCard(onCard);
		view.setIsoTurn(turn);
		view.setIsoTilt(tilt);
		view.setIsoCamera(0,0,0,0,0);
		require(cut()>48, "Hidden upper floor clipped the unit's head");
		view.setIsoCamera(0,0,1,0,1);
		require(cut()==24, "Unit showed through a visible upper floor");
	}
	std::cout << "CUTAWAY_CEILING_OK: first person, aligned, turned and tilted maps with and without a roof" << std::endl;
}

// Look straight down at the four-by-four floor. At this distance its centre
// scanline spans 60 pixels at 1x. Measure the actual image, including the view's
// FOV clamp, ray grid and GPU upscale, independently of the scope counter.
static void checkScopeImage(FirstPersonView &view, FirstPersonGpu *gpu)
{
	constexpr int width = 640, height = 400;
	std::vector<Uint8> color(width * height), glow(width * height);
	std::vector<float> depth(width * height);
	FirstPersonGpu::Output out{};
	out.color = color.data(); out.depth = depth.data(); out.glow = glow.data(); out.colorPitch = width;
	for (int degrees : { 50, 75, 110 })
	{
		const double half = std::tan(degrees * Pi / 360.0);
		for (int zoom : { 1, 4, 6, 8 })
		{
			view.setFieldOfView(std::atan(half / zoom) * 360.0 / Pi, zoom);
			FirstPersonGpu::Frame frame{};
			FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
			frame.width = width; frame.height = height;
			frame.halfPlaneHeight = frame.halfPlaneWidth * height / width;
			frame.maxDistance = 2048; frame.clipTop = 24;
			frame.eye[0] = frame.eye[1] = 32;
			frame.eye[2] = (float)(1.0 + 64.0 * width / (2 * 60 * half * ZScale));
			for (int i = 0; i < 3; ++i) frame.forward[i] = frame.right[i] = frame.up[i] = 0;
			frame.forward[2] = -1; frame.right[0] = 1; frame.up[1] = -1;
			for (float scale : { 1.0f, 2.0f })
			{
				frame.rayScale = scale;
				require(gpu->castRays(frame, out, nullptr), "Scope test draw failed");
				const auto row = color.begin() + width * (height / 2);
				const int span = std::count_if(row, row + width, [](Uint8 c) { return c != 0; });
				std::cout << "SCOPE_PIXELS " << degrees << " deg " << zoom << "x at " << 100/scale << "% = " << span << std::endl;
				require(std::abs(span - 60 * zoom) <= 2, "Rendered scope magnification differs from the requested zoom");
			}
		}
	}
}

// Use the four-by-four floor below. Read back the ray outputs directly so a
// stale depth texture cannot hide behind sprites or the final HUD composite.
static void checkGpuReuse(FirstPersonView &view, FirstPersonGpu *gpu, FirstPersonGpu::Frame frame)
{
	const int width = frame.width, height = frame.height;
	const size_t count = (size_t)width * height;
	std::vector<Uint8> color(count), glow(count);
	std::vector<float> depth(count);
	std::vector<Uint32> full(count);
	FirstPersonGpu::Output out{};
	out.color = color.data(); out.depth = depth.data(); out.glow = glow.data(); out.trueColor = full.data();
	auto render = [&] {
		out.colorPitch = frame.width;
		require(gpu->castRays(frame, out, nullptr), "GPU cache regression draw failed");
		require(std::count_if(color.begin(), color.begin() + frame.width * height,
			[](Uint8 c) { return c != 0; }) > 100, "GPU lost terrain after changing targets");
	};
	render();
	const auto floor = depth;
	const auto rgb = full;
	std::vector<int> changed;
	frame.changedTiles = &changed;
	render();
	require(depth == floor && full == rgb, "Stationary frame changed on reuse");
	// A ninth craft used to force CPU rendering. Adding unused tint rows must
	// also move the palette lookup without changing the existing scene.
	const auto *original = frame.ufos;
	require(original != nullptr, "Missing UFO table source");
	auto many = *original;
	many.resize(many.size() + 9);
	frame.ufos = &many;
	render();
	require(depth == floor && full == rgb, "Additional UFO colours displaced the palette");
	frame.ufos = original;
	render();
	require(depth == floor && full == rgb, "Palette not restored after changing UFO count");
	const bool shadows = frame.shadows, ambient = frame.ambientOcclusion;
	frame.shadows = frame.ambientOcclusion = false;
	render();
	const auto unshadowed = full;
	frame.ambientOcclusion = true;
	render();
	frame.ambientOcclusion = false;
	render();
	require(full == unshadowed && depth == floor, "Disabled lighting reused the preceding light texture");
	frame.shadows = shadows;
	frame.ambientOcclusion = ambient;
	render();
	require(full == rgb && depth == floor, "Restoring light passes changed the original frame");

	// Destroy part of the floor at another render size, then return to the
	// previous size with an empty change list. Both targets must be invalidated.
	auto &tiles = view.*member(TileViews{});
	auto &flags = view.*member(TileFlags{});
	const auto saved = tiles;
	const auto savedFlags = flags;
	changed = { 5, 6, 9, 10 };
	for (int index : changed)
	{
		tiles[index].part[0] = nullptr;
		tiles[index].solid = nullptr;
		flags[index] = 0;
	}
	frame.width = width - 8;
	render();
	changed.clear();
	frame.width = width;
	render();
	require(depth != floor, "Destroyed terrain remained in the depth buffer");
	const auto damaged = depth;
	gpu->forgetModels();
	render();
	require(depth == damaged, "Partial terrain update differs from a fresh render");
	std::copy(saved.begin(), saved.end(), tiles.begin());
	std::copy(savedFlags.begin(), savedFlags.end(), flags.begin());
	frame.changedTiles = nullptr;
	render();
	require(depth == floor && full == rgb, "Restored terrain differs from its original frame");

	// Cross the target cache limit in the middle of a four-sample frame. The
	// resolve must still have all four images, even after numerous resizes.
	frame.samples = 4;
	for (int i = 1; i <= 20; ++i)
	{
		frame.width = width - i;
		render();
	}
	frame.width = width;
	frame.samples = 1;
	render();
	require(depth == floor && full == rgb, "Resizing or switching samples left stale terrain");
	std::cout << "GPU_REUSE_OK: terrain change, model reset, 20 resizes, supersampling" << std::endl;
}

// At Battlescape resolution, only fully 3D terrain can use a manual scale.
// Check the camera snap grid and the GPU request together during art changes.
static void checkIsoRenderScale(FirstPersonView &view)
{
	const int saved = Options::fpsRenderScale;
	{
		FirstPersonView large(nullptr, 640, 400, 0, 0);
		const int cap = Options::FPS;
		Options::FPS = 144;
		Options::fpsRenderScale = 0;
		large.*member(_gpuCastRays{}) = true;
		auto sample = [&](double ms) { (large.*member(NoteDrawTime{}))(ms); };
		for (int i = 0; i < 100; ++i) sample(2.0);
		sample(800.0);
		sample(2.0);
		require(large.*member(_renderScaleStep{}) == 0, "One loading stall reduced terrain detail");
		for (int i = 0; i < 120; ++i) sample(70.0);
		require(large.*member(_renderScaleStep{}) > 0, "Auto ignored sustained overload");
		Options::FPS = cap;
	}
	const bool wasGpu = view.*member(_gpuCastRays{});
	const bool small = view.getWidth() * view.getHeight() <= 320 * 200;
	auto check = [&](int percent, float share, int extras, float expected) {
		Options::fpsRenderScale = percent;
		view.setIsoExtras(extras);
		view.setIsoVoxelShare(share);
		view.setIsoCamera(144, 34, 0, 0, 0);
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		require(frame.rayScale == (small ? 1.0f : expected), "Incorrect 3DIso ray scale");
		view.*member(_gpuCastRays{}) = true;
		require(std::abs(view.isoRayGrid() * frame.rayScale - view.isoZoom()) < 1e-6, "3DIso camera and terrain grids disagree");
		view.*member(_gpuCastRays{}) = false;
		require(view.isoRayGrid() == view.isoZoom(), "CPU camera used GPU scale");
	};
	for (int turn : { 0, 37 })
	{
		view.setIsoTurn(turn);
		check(50, 1.0f, 0, 2.0f);
		check(75, 1.0f, 0, 100.0f / 75.0f);
		check(100, 1.0f, 0, 1.0f);
		check(0, 1.0f, 0, 1.0f);
		check(50, 0.5f, 0, 1.0f);
		check(50, 0.0f, 0, 1.0f);
		check(50, 0.0f, FirstPersonView::IsoExtraDisplay, 2.0f);
	}
	view.setIsoTurn(0);
	view.*member(_gpuCastRays{}) = wasGpu;
	Options::fpsRenderScale = saved;
}

static void checkRendererCaches(Game &game)
{
	Mod *mod = game.getMod();
	Language language; SavedBattleGame save(mod, &language, true);
	(*mod->getInventories())["STR_GROUND"] = new RuleInventory("STR_GROUND", 0);
	save.initMap(64, 64, 1);
	save.initUtilities(mod, true);
	FirstPersonView view(&game, 128, 72, 0, 0);
	view.*member(_frameBegun{}) = true;
	view.setSavedBattleGame(&save);
	require(!(view.*member(_frameBegun{})), "New battle inherited an unfinished frame");

	// A floor at tile zero and a miss share the same order key.
	constexpr Uint32 hit = 1u << 29;
	Uint32 words[128] = { hit, hit | (1u << 31), 0, hit | 4096, hit | 1, hit };
	SDL_FillRect(view.getSurface(), nullptr, 96);
	view.getRaw(0, 0)[5] = 0;
	(view.*member(_isoKeys{})).resize(128);
	auto &marks = view.*member(_isoMarkDepth{});
	marks.resize(128);
	std::fill_n((view.*member(_depthBuffer{})).begin(), 128, 42.f);
	(view.*member(IsoKeysRows{}))(0, 1, words);
	require(marks[0] == 42 && marks[4] == 42, "GPU floor lost its mark depth");
	for (int x : { 1, 2, 3, 5 }) require(std::isinf(marks[x]), "Invalid GPU hit retained mark depth");

	const auto previous = Tile::changeCountNow;
	const bool obstacleFlash = Options::fpsObstacleFlash;
	Options::fpsObstacleFlash = false; // no map widget in this fixture
	Tile::changeCountNow = ~Uint32(0) - 1;
	(view.*member(SnapshotTiles{}))();
	(view.*member(SnapshotTiles{}))();
	// Both tiles lie outside the current rolling refresh region.
	save.getTile(4094)->setDiscovered(true, O_FLOOR);
	save.getTile(4095)->setDiscovered(true, O_FLOOR);
	(view.*member(SnapshotTiles{}))();
	for (int tile : { 4094, 4095 })
		require((view.*member(TileViews{}))[tile].discovered, "Tile update lost at counter wrap");
	Tile::changeCountNow = previous;
	Options::fpsObstacleFlash = obstacleFlash;

	auto &ufos = view.*member(Ufos{});
	ufos.resize(41);
	for (auto &ufo : ufos) { ufo.colorsChosen = true; ufo.seen = false; }
	ufos.back().tiles.push_back(0);
	view.*member(_ufoLightsOn{}) = true;
	auto &ready = view.*member(_snapshotTrackReady{});
	auto &tile = (view.*member(TileViews{}))[0];
	tile.seen = 0; tile.discovered = false;
	ready = true;
	(view.*member(UpdateUfos{}))();
	require(ready && !ufos.back().seen, "Unseen UFO invalidated the map");
	tile.discovered = true;
	(view.*member(UpdateUfos{}))();
	require(!ready && ufos.back().seen, "Discovery beyond craft 40 did not refresh hull lighting");
	ready = true;
	(view.*member(UpdateUfos{}))();
	require(ready, "Visible UFO invalidated every frame");
	// The edge of the next snow tile used to clip the Silacoid's sides
	// on CPU. Keep the map's usual ordering for anything above its feet.
	view.setIsoCamera(0, 0, 0, 0, 0);
	FirstPersonView::VoxelModel floor{};
	floor.max[2] = 1;
	auto &tiles = view.*member(TileViews{});
	tiles.resize(4097);
	tiles[1].discovered = true;
	tiles[1].part[O_FLOOR] = &floor;
	tiles[4096] = tiles[1];
	auto underneath = [&](Uint32 key) { return (view.*member(IsoFlatFloor{}))(key, 10); };
	view.setIsoVoxelShare(0);
	require(!underneath(16), "Classic map art changed order");
	view.setIsoVoxelShare(1);
	require(underneath(16), "Flat floor clipped adjacent unit");
	require(!underneath(16+4) && !underneath(16+12), "Wall or object lost priority");
	require(!underneath(4096*16), "Upper floor exposed a unit below it");
	floor.max[2] = 3;
	require(!underneath(16), "Raised terrain lost priority");
	floor.max[2] = 1;
	floor.stillWater = 1;
	require(!underneath(16), "Shallow water lost priority");
	floor.stillWater = 0;
	tiles[1].discovered = false;
	require(!underneath(16), "Unexplored terrain lost priority");
	tiles[1].part[O_FLOOR] = nullptr;
	tiles.pop_back();
	std::cout << "ISO_CACHE_OK: battle reset, floor depth, tile counter wrap, UFO discovery" << std::endl;
}

static void checkEffectEdges()
{
	// Partial cells on both edges. A tilted camera skips projection during culling.
	constexpr int width = 137, height = 73;
	FirstPersonView view(nullptr, width, height, 0, 0);
	auto &depth = view.*member(_depthBuffer{});
	for (size_t i = 0; i < depth.size(); ++i) depth[i] = float(i * 71 % 101);
	view.*member(_roll{}) = 0.1;
	(view.*member(SmokeDraws{})).resize(1);
	(view.*member(CullSmoke{}))();
	std::vector<float> expected(18 * 10);
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
		{
			float &block = expected[y / 8 * 18 + x / 8];
			block = std::max(block, depth[y * width + x]);
		}
	require(expected == view.*member(_smokeCullDepth{}), "Smoke culling lost a partial block");

	SDL_Color palette[256] = {};
	palette[79].r = palette[79].g = palette[79].b = 200;
	view.setPalette(palette);
	auto &mask = view.*member(_glowMask{});
	const auto &glow = view.*member(_glowBuffer{});
	for (int corner : { 0, width * height - 1, -1 })
	{
		SDL_FillRect(view.getSurface(), nullptr, 79);
		std::fill(mask.begin(), mask.end(), 0);
		if (corner >= 0) mask[corner] = 3;
		(view.*member(DrawHalos{}))();
		if (corner == 0) require(glow.front() > 0 && glow.back() == 0, "Top-left light lost or leaked");
		if (corner > 0) require(glow.front() == 0 && glow.back() > 0, "Moving light left a stale halo");
		if (corner < 0)
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x) require(view.getRaw(0, y)[x] == 79, "Dark frame retained glow");
	}
	// #424. Pulse a light across the edge of a smoke cloud. Only the veiled
	// pixels in night vision should be immune to the second, halo pass.
	auto &smoke = view.*member(_smokeVeil{});
	std::fill(depth.begin(), depth.end(), 32.0f);
	for (int y = 0; y < height; ++y)
		std::fill_n(smoke.begin() + y * width, width / 2, 8);
	for (int goggles : { 0, 5 })
	{
		view.setNightVision(goggles);
		for (bool flash : { false, true, false, true })
		{
			SDL_FillRect(view.getSurface(), nullptr, 79);
			std::fill(mask.begin(), mask.end(), 0);
			if (flash)
				for (int y = 28; y < 36; ++y)
					std::fill_n(mask.begin() + y * width + 64, 8, 3);
			(view.*member(DrawHalos{}))();
			int cloud = 0, clear = 0;
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
				{
					if (view.getRaw(0, y)[x] == 79) continue;
					if (smoke[y * width + x]) ++cloud;
					else ++clear;
				}
			require((clear > 0) == flash, "Clear air lost the flash or retained a stale halo");
			require((cloud > 0) == (flash && !goggles), "Flash halo strobed through night-vision smoke");
		}
	}
	std::cout << "ISO_EFFECT_EDGES_OK: partial smoke blocks, moving lights and night-vision flash halos" << std::endl;
}

// A four-panel hull opposite a double door, with a liquid display on the inside (#353).
static void checkHullMirror(FirstPersonView &view, FirstPersonGpu *gpu)
{
	auto &tiles = view.*member(TileViews{});
	auto &flags = view.*member(TileFlags{});
	auto &mirrors = view.*member(CraftMirrors{});
	auto &ids = view.*member(TileMirror{});
	const auto savedTiles = tiles;
	const auto savedFlags = flags;
	FirstPersonView::VoxelModel hull{}, screen{}, door{};
	Uint16 solid[24][16]{};
	for (int z = 0; z < 24; ++z)
	{
		solid[z][0] = 0xffff;
		for (int x = 0; x < 16; ++x)
		{
			hull.color[z][0][x] = 96;
			screen.color[z][0][x] = door.color[z][0][x] = 200;
		}
		screen.screen[z] = 0xffff;
	}
	door.wayThrough = true;
	screen.stillWater = 1 << 6; // Colour 200 is outside this group. Only the screen mask can match.
	ids.assign(16, 0);
	mirrors.resize(1);
	auto &mirror = mirrors.front();
	mirror.size[0] = mirror.size[1] = 64;
	mirror.size[2] = 24;
	mirror.sum[1] = 64;
	mirror.symmetric[1] = true;
	for (int row = 0; row < 64 * 24; ++row)
	{
		const int column = row % 64 / 16;
		mirror.outer[1].push_back(column == 1 || column == 2 ? -2 - 16 : 16);
		mirror.start[1].push_back(2 * row);
		mirror.pos[1].insert(mirror.pos[1].end(), {16, 48});
	}
	mirror.start[1].push_back((int)mirror.pos[1].size());
	for (int i : {4,5,6,7,12,13,14,15})
	{
		tiles[i].part[2] = i < 8 ? &screen : (i == 13 || i == 14) ? &door : &hull;
		tiles[i].max[2] = 23;
		tiles[i].solid = solid;
		flags[i] = FirstPersonView::TileTraced | (23 << 3);
	}
	FirstPersonView::Hit hit{};
	hit.axis = 1;
	hit.part = O_NORTHWALL;
	hit.voxel[2] = 12;
	auto colour = [&](int tile) {
		hit.tile = tile;
		return (view.*member(MirrorColour{}))(hit, 1, false, false, nullptr);
	};
	for (int x = 0; x < 16; ++x)
	{
		hit.voxel[0] = x;
		require(colour(5) == 96 && colour(6) == 96, "Interior or door paint on the hull");
		require(colour(13) == 0 && colour(14) == 0, "Door lost its own paint");
		require(colour(12) == 200, "Mirrored display lost its artwork");
	}
	tiles[13].part[2] = tiles[14].part[2] = nullptr;
	require(colour(5) == 96 && colour(6) == 96, "Opening the door changed the opposite hull");
	tiles[13].part[2] = tiles[14].part[2] = &door;
	const int w = view.getWidth(), h = view.getHeight();
	std::vector<Uint8> terrain(w*h), glow(w*h);
	std::vector<float> depth(w*h);
	FirstPersonGpu::Output out{};
	out.color = terrain.data(); out.depth = depth.data(); out.glow = glow.data(); out.colorPitch = w;
	view.setFieldOfView(45, 1);
	FirstPersonGpu::Frame frame{};
	FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
	frame.clipTop = 24; frame.maxDistance = 128; frame.samples = frame.rayScale = 1;
	frame.reflections = true;
	for (int i = 0; i < 3; ++i) frame.forward[i] = frame.right[i] = frame.up[i] = 0;
	frame.forward[1] = frame.up[2] = 1; frame.right[0] = -1;
	frame.eye[2] = 12;
	auto picture = [&](int x, int y, bool liquid) {
		frame.eye[0] = x; frame.eye[1] = y; frame.liquidScreens = liquid;
		std::vector<Uint32> pixels(w*h);
		out.trueColor = pixels.data();
		require(gpu->castRays(frame, out, nullptr), "Hull mirror draw failed");
		return pixels;
	};
	const auto outside = picture(32,8,true);
	require((terrain[(h/2)*w+w/2] & 0xf0) == 96, "GPU missed the solid panel opposite a door");
	require(outside == picture(32,8,false), "Liquid display leaked onto the hull");
	require(picture(8,36,true) != picture(8,36,false), "Mirrored display ignored Liquid screens");
	tiles = savedTiles;
	flags = savedFlags;
	mirrors.clear();
	ids.clear();
	std::cout << "HULL_MIRROR_OK: double door, solid hull, liquid screen mask and toggle\n";
}

struct OutsideMap { friend auto member(OutsideMap); };
template struct AutoAccess<OutsideMap, &FirstPersonView::colorOutsideMap>;
struct OpenSky { friend auto member(OpenSky); };
template struct AutoAccess<OpenSky, &FirstPersonView::openSky>;
struct BattleSky { friend auto member(BattleSky); };
template struct AutoAccess<BattleSky, &FirstPersonView::_sky>;
struct CastScene { friend auto member(CastScene); };
template struct AutoAccess<CastScene, &FirstPersonView::castAllRays>;

// #403. Empty space on both sides of a station's map boundary must
// match, while a perspective camera still sees the Earth below it.
static void checkOrbitalVoid(FirstPersonView &view, FirstPersonGpu *gpu)
{
	auto &sky = view.*member(BattleSky{});
	auto &colors = view.*member(Colours{});
	const auto savedSky = sky;
	auto &flags = view.*member(TileFlags{});
	const auto savedFlags = flags;
	const auto savedColors = colors;
	std::fill(flags.begin(), flags.end(), 0);
	const int w = view.getWidth(), h = view.getHeight();
	std::vector<Uint8> image(w*h), glow(w*h);
	std::vector<float> depth(w*h);
	FirstPersonGpu::Output out{};
	out.color = image.data(); out.depth = depth.data(); out.glow = glow.data(); out.colorPitch = w;
	(view.*member(_depthBuffer{})).resize(w*h);
	(view.*member(_glowMask{})).resize(w*h);
	(view.*member(_isoKeys{})).resize(w*h);
	(view.*member(_isoMarkDepth{})).resize(w*h);
	colors.earth[0] = colors.earth[1] = colors.earth[2] = colors.earth[3] = 200;
	colors.star = colors.faintStar = 200;
	view.setIsoVoxelArt(true);
	auto check = [&](bool earth) {
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		frame.samples = frame.rayScale = 1;
		require(gpu->castRays(frame, out, nullptr), "Could not render orbital fixture");
		Options::fpsRenderer = 0;
		(view.*member(CastScene{}))();
		Options::fpsRenderer = 1;
		if (earth)
		{
			require(view.getPixel(w/2,h/2) == 200 && image[(h/2)*w+w/2] == 200, "Lost the first-person Earth");
			return;
		}
		for (int y=0; y<h; ++y) for (int x=0; x<w; ++x)
		{
			require(!view.getPixel(x,y), "CPU painted an orbital floor");
			require(!image[y*w+x], "GPU painted an orbital floor");
		}
	};
	using Sky = std::decay_t<decltype(sky)>;
	for (auto space : {Sky::SkySpace, Sky::SkyOrbit})
	{
		sky = space;
		for (double turn : {0.0, 37.0, 180.0})
		{
			view.setIsoTurn(turn); view.setIsoTilt(0);
			view.setIsoCamera(144, 34, 0, 0, 0);
			check(false);
		}
	}
	const double eye[] = {32,32,12};
	view.setFlightCamera(eye, 45, -70, 0.6, 24, nullptr, 1);
	view.setFlightUnknownDark(1); check(false);
	view.setFlightUnknownDark(0); check(true);
	view.setIsoVoxelArt(false);
	colors = savedColors;
	sky = savedSky;
	flags = savedFlags;
	std::cout << "ORBITAL_VOID_OK: map angle, rotations, flight and first person, CPU and GPU\n";
}

// #404. Two rays reaching the same corner tile, one crossing a wet
// north boundary and the other a dry west boundary.
static void checkCoastRays(FirstPersonView &view, FirstPersonGpu *gpu)
{
	auto &tiles = view.*member(TileViews{});
	auto &mask = view.*member(_waterAtEdge{});
	auto *land = tiles[0].part[O_FLOOR];
	FirstPersonView::VoxelModel sea = *land;
	sea.water = true;
	for (auto &row : sea.color[0]) std::fill(std::begin(row), std::end(row), 160);
	tiles[1].part[O_FLOOR] = &sea;
	view.*member(_groundModel{}) = land;
	view.*member(_waterModel{}) = &sea;
	mask.assign(16, 0);
	mask[0] = SeaBeyondY;
	const bool discreet = Options::fpsDiscreetEdge;
	Options::fpsDiscreetEdge = true;
	const int w = view.getWidth(), h = view.getHeight();
	std::vector<Uint8> image(w*h), glow(w*h);
	std::vector<float> depth(w*h);
	FirstPersonGpu::Output out{};
	out.color = image.data(); out.depth = depth.data(); out.glow = glow.data(); out.colorPitch = w;
	for (int axis : {0, 1})
	{
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		frame.maxDistance = 2048; frame.samples = frame.rayScale = 1;
		frame.eye[0] = frame.eye[1] = 8; frame.eye[2] = 18;
		frame.forward[axis] = -0.8f; frame.forward[1-axis] = 0; frame.forward[2] = -0.6f;
		float distance;
		bool wet = false;
		const int cpu = (view.*member(OutsideMap{}))(frame.eye, frame.forward, 10, axis, w/2, h/2, distance, &wet);
		require(gpu->castRays(frame,out,nullptr), "Coast rays failed");
		require(wet == (axis == 1) && wet == bool(glow[(h/2)*w+w/2] & WaterSurface), "Lost the sea mask at the edge");
		const int group = axis ? 160 : 96;
		require((cpu & 240) == group, "CPU chose the adjacent coast");
		require((image[(h/2)*w+w/2] & 240) == group, "GPU chose the adjacent coast");
	}
	Options::fpsDiscreetEdge = discreet;
	mask.clear();
	tiles[1].part[O_FLOOR] = land;
	view.*member(_groundModel{}) = view.*member(_waterModel{}) = nullptr;
	gpu->forgetModels();
	std::cout << "COAST_RAYS_OK: CPU and GPU agree on land and sea at a shared corner\n";
}

// A cabin and open deck side by side on the four-by-four test map (#354).
// The camera, weather, CPU and card must agree on which one is covered.
static void checkCabinRoof(FirstPersonView &view, FirstPersonGpu *gpu)
{
	auto &lining = view.*member(_topLining{});
	lining.assign(16, 0);
	lining[5] = 100;
	view.*member(_groundChosen{}) = true;
	(view.*member(Colours{})).runDarkest[100] = 15;
	const int width = view.getWidth(), height = view.getHeight();
	std::vector<Uint8> image(width * height), glow(image.size());
	std::vector<float> depth(image.size());
	FirstPersonGpu::Output out{};
	out.color = image.data(); out.depth = depth.data(); out.glow = glow.data(); out.colorPitch = width;
	for (int x : { 1, 2 })
	{
		const float eye[] = { x * 16.0f + 8, 24, 16 }, up[] = { 0, 0, 1 };
		const bool cabin = x == 1;
		require(view.coveredAtTop(x, 1) == cabin && (view.*member(OpenSky{}))(eye[0], eye[1], eye[2]) != cabin,
			"Weather or camera crossed the cabin boundary");
		float distance = 0;
		const Uint8 cpu = (view.*member(OutsideMap{}))(eye, up, 8, 2, 0, 0, distance, nullptr);
		require(cabin ? distance == 8 && cpu == 100 : distance > 100, "CPU ceiling missing or covering the deck");
		FirstPersonGpu::Frame frame{};
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		frame.maxDistance = 2048; frame.clipTop = 24; frame.samples = frame.rayScale = 1;
		for (int i = 0; i < 3; ++i)
		{
			frame.eye[i] = eye[i]; frame.forward[i] = up[i];
			frame.right[i] = i == 0; frame.up[i] = i == 1;
		}
		require(gpu->castRays(frame, out, nullptr), "Cabin test draw failed");
		const int centre = (height / 2) * width + width / 2;
		require(cabin ? image[centre] == cpu && depth[centre] < 20 : depth[centre] > 100,
			"GPU ceiling missing or covering the deck");
	}
	lining.clear();
	view.*member(_groundChosen{}) = false;
	std::cout << "CABIN_ROOF_OK" << std::endl;
}

struct ShotEvent { friend auto member(ShotEvent); };
template struct AutoAccess<ShotEvent, &FirstPersonView::spawnShotImpact>;
struct ShotTrail { friend auto member(ShotTrail); };
template struct AutoAccess<ShotTrail, &FirstPersonView::_shotTrail>;
struct ShotMarks { friend auto member(ShotMarks); };
template struct AutoAccess<ShotMarks, &FirstPersonView::_decals>;
struct WetFace { friend auto member(WetFace); };
template struct AutoAccess<WetFace, &FirstPersonView::waterHit>;
struct SettleDrop { friend auto member(SettleDrop); };
template struct AutoAccess<SettleDrop, &FirstPersonView::settleDrop>;
struct GroundMarks { friend auto member(GroundMarks); };
template struct AutoAccess<GroundMarks, &FirstPersonView::_scorches>;

struct GroundShade { friend auto member(GroundShade); };
template struct AutoAccess<GroundShade, &FirstPersonView::drawGroundShade>;

// #406. One mixed tile with a west bank and water to the east. Exercise
// actual shot, particle and drawing paths without mod data or a save.
static void checkWaterImpacts(FirstPersonView &view, FirstPersonGpu *gpu, SavedBattleGame &save)
{
	using Trail = std::decay_t<decltype(view.*member(ShotTrail{}))>;
	using P = FirstPersonParticles;
	auto &marks = view.*member(ShotMarks{});
	auto &particles = view.*member(_particles{});
	auto &tiles = view.*member(TileViews{});
	auto *land = tiles[5].part[O_FLOOR];
	FirstPersonView::VoxelModel pond = *land, sea = *land;
	pond.stillWater = 1u << 10;
	sea.water = true;
	for (auto &row : pond.color[0]) std::fill(row + 8, row + 16, 160);
	tiles[5].part[O_FLOOR] = &pond;
	tiles[6].part[O_FLOOR] = &sea;
	// We replaced models directly, bypassing normal tile invalidation.
	gpu->forgetModels();

	const int effects = Options::fpsParticles;
	const bool gore = Options::fpsObliterationGore, clouds = Options::fpsUnderwaterBlood;
	Options::fpsObliterationGore = Options::fpsUnderwaterBlood = true;
	particles.setAccepting(true);
	view.setParticles(true);
	for (int enabled : {0, 1})
	for (float x : {8.f, 22.f, 26.f, 40.f})
	for (auto trail : {Trail::TRAIL_NONE, Trail::TRAIL_PLASMA})
	{
		Options::fpsParticles = enabled;
		const float from[3] = {x,24,12}, end[3] = {x,24,0.5f};
		marks.clear();
		particles.clear();
		(view.*member(ShotEvent{}))(end, from, trail);
		const bool wet = x > 24;
		require(marks.size() == (wet ? 0u : 1u), "Wrong mark on dry bank, pond or sea");
		if (!wet) continue;
		const auto &all = particles.all();
		require(all.empty() == !enabled, "Water splash ignored particle settings");
		require(std::any_of(all.begin(), all.end(), [](const auto &p){ return p.kind == P::WISP; })
			== (enabled && trail == Trail::TRAIL_PLASMA), "Wrong steam on water");
		particles.update(1.f);
		require(particles.all().empty(), "Water impact failed to expire");
	}
	// The same palette groups on a liquid screen or on the underside of
	// an elevated tile must never suppress damage to the structure.
	FirstPersonView::Hit hit = {};
	hit.tile = 5; hit.axis = 2; hit.color = 160; hit.part = O_FLOOR;
	require(!(view.*member(WetFace{}))(hit, 1.f), "Underside counted as water");
	hit.part = O_WESTWALL;
	tiles[5].part[O_WESTWALL] = &pond;
	require(!(view.*member(WetFace{}))(hit, -1.f), "Liquid screen counted as water");
	tiles[5].part[O_WESTWALL] = nullptr;

	auto &stains = save.getGore();
	const float wetPoint[3] = {26,24,1}, bank[3] = {23,24,1};
	(view.*member(AddGore{}))(wetPoint, 200, 8, 4, true);
	require(stains.empty(), "Water retained an unseen blood pool");
	tiles[5].part[O_OBJECT] = land;
	(view.*member(AddGore{}))(wetPoint, 200, 3, 4, false);
	require(!stains.empty(), "Solid dock above water rejected the stain");
	stains.clear();
	tiles[5].part[O_OBJECT] = nullptr;
	for (bool enabled : {false, true})
	{
		Options::fpsUnderwaterBlood = enabled;
		int budget = 2;
		P::Particle drop{};
		drop.kind = P::CHUNK; drop.group = P::EFFECT; drop.pos[0] = 26; drop.pos[1] = 24;
		drop.pos[2] = 2; drop.vel[2] = -20; drop.life = 1; drop.color = 200; drop.stain = 1;
		for (int i = 0; i < 8; ++i) particles.add(drop);
		particles.update(0.1f, [](int,int,int z){ return z < 1; }, [&](P::Particle &p, const float at[3], int face){
			(view.*member(SettleDrop{}))(p,at,face,budget);
		});
		require(stains.empty() && particles.all().size() == (enabled ? 2u : 0u), "Surface blood did not disperse or exceeded its budget");
		for (const auto &p : particles.all()) require(p.kind == P::WISP && p.color == 200, "Lost blood colour");
		particles.update(3.f);
		require(particles.all().empty(), "Blood stayed on the water");
	}

	// Large persistent marks span the waterline. The same mark must be
	// clipped to the bank with either renderer, even with reflections off.
	const int w = view.getWidth(), h = view.getHeight(), mid = h/2*w + w/2;
	view.setEye(24,24,1+16/ZScale);
	auto &scorches = view.*member(GroundMarks{});
	auto &mask = view.*member(_glowMask{});
	mask.resize(w*h);
	(view.*member(_depthBuffer{})).resize(w*h);
	enum Mark { Scorch, Blood, Shadow };
	for (auto mark : {Scorch, Blood, Shadow})
	{
		if (mark == Blood) (view.*member(AddGore{}))(bank,200,6,4,false);
		else if (mark == Scorch) scorches.push_back({{23,24,1},6.f});
		for (bool card : {false, true})
		{
			std::vector<Uint8> terrain(w*h), lit(w*h);
			std::vector<float> z(w*h);
			Options::fpsRenderer = card;
			if (card)
			{
				FirstPersonGpu::Frame frame{};
				FirstPersonViewGpuAccess::fillFrame(view,frame,1);
				frame.maxDistance=2048; frame.clipTop=24; frame.samples=frame.rayScale=1;
				frame.changedTiles = nullptr;
				FirstPersonGpu::Output out{};
				out.color=terrain.data(); out.depth=z.data(); out.glow=lit.data(); out.colorPitch=w; out.keep=2;
				require(gpu->castRays(frame,out,nullptr),"Water rays failed");
				view.*member(GpuOnly{}) = true;
				(view.*member(BeginGpuEffects{}))();
			}
			else
			{
				(view.*member(CastScene{}))();
				lit = mask;
				for (int y=0;y<h;++y) std::copy_n(view.getRaw(0,y),w,terrain.begin()+y*w);
			}
			require(!(lit[mid-4] & WaterSurface) && (lit[mid+4] & WaterSurface), "Shoreline mask lost");
			if (mark == Shadow)
			{
				const double centre[] = {23,24,1};
				(view.*member(GroundShade{}))(centre,6,4,1.4f,false,0,h,nullptr,0,0,0);
			}
			else (view.*member(DrawDecals{}))();
			if (card) require((view.*member(DrawGpuEffects{}))(),"Water effects failed");
			require(view.getPixel(w/2-4,h/2) != terrain[mid-4], "Dry bank lost mark");
			require((view.getPixel(w/2+4,h/2) != terrain[mid+4]) == (mark == Shadow), "Water lost shadow or retained a stain");
			view.*member(GpuRecording{}) = view.*member(GpuOnly{}) = false;
		}
		scorches.clear(); stains.clear();
	}
	tiles[5].part[O_FLOOR] = tiles[6].part[O_FLOOR] = land;
	gpu->forgetModels();
	Options::fpsParticles = effects;
	Options::fpsObliterationGore = gore; Options::fpsUnderwaterBlood = clouds;
	std::cout << "WATER_IMPACTS_OK: mixed shoreline, impacts, clouds, scorch clipping and shadows on CPU and GPU\n";
}

static void checkSmokeLightReach(FirstPersonView &view)
{
	// A toggled light exercises the same switch as each shot in an automatic burst.
	// Use a flashlight so the test needs neither a live projectile nor a game clock.
	FirstPersonGpu::Frame frame{};
	auto &tile = (view.*member(TileViews{}))[0];
	auto &smoke = view.*member(_fireAndSmokeTiles{});
	auto &colors = view.*member(Colours{});
	Options::fpsLightShafts = true;
	tile.smoke = 10;
	smoke.push_back(0);
	view.setNightVision(5);
	for (bool flash : { false, true, false, true })
	{
		view.setFlashlight(flash);
		view.setEye(8, 8, 10000);
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		require(frame.shaftSmoke && !frame.shaftSmokeNear && !frame.lightShafts,
			"Distant 3DIso smoke switched on an empty light pass");
		colors.underwater = true;
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		require(frame.lightShafts == flash, "Underwater lighting lost");
		colors.underwater = false;
		view.setEye(8, 8, 12);
		FirstPersonViewGpuAccess::fillFrame(view, frame, 1);
		require(frame.shaftSmokeNear && frame.lightShafts == flash, "Nearby light shafts lost");
	}
	view.setNightVision(0);
	view.setFlashlight(false);
	smoke.pop_back();
	tile.smoke = 0;
	Options::fpsLightShafts = false;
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
	view.setPalette(palette);
	if (width == 128)
	{
		checkCoastRays(view, gpu);
		checkCabinRoof(view, gpu);
		checkHullMirror(view, gpu);
		checkScopeImage(view, gpu);
		const bool gore=Options::fpsObliterationGore, trails=Options::fpsBloodTrails;
		Options::fpsObliterationGore=true; Options::fpsBloodTrails=false;
		colors.runDarkest[200]=15;
		const float centre[3]={32,32,1};
		view.setFieldOfView(90,1);
		for (int axis=0;axis<3;++axis)
		{
			(view.*member(AheadAxis{}))[axis]=axis==2 ? -1 : 0;
			(view.*member(RightAxis{}))[axis]=axis==0 ? 1 : 0;
			(view.*member(UpAxis{}))[axis]=axis==1 ? -1 : 0;
		}
		checkWaterImpacts(view, gpu, save);
		(view.*member(AddGore{}))(centre,200,8,4,false);
		std::vector<Uint8> terrain(pixels),lit(pixels);
		std::vector<float> z(pixels);
		FirstPersonGpu::Output out{};
		out.color=terrain.data();out.depth=z.data();out.glow=lit.data();out.colorPitch=width;out.keep=2;
		for (int distance : {24,16,10,6,3})
		{
			view.setEye(32,32,1+distance/ZScale);
			FirstPersonGpu::Frame frame{};
			FirstPersonViewGpuAccess::fillFrame(view,frame,1);
			frame.maxDistance=2048;frame.clipTop=24;frame.samples=frame.rayScale=1;
			require(gpu->castRays(frame,out,nullptr),"Pool terrain failed");
			view.*member(GpuOnly{})=true;
			(view.*member(BeginGpuEffects{}))();
			(view.*member(DrawDecals{}))();
			require((view.*member(DrawGpuEffects{}))(),"Pool shader failed");
			int right=0;
			for (int y=34;y<38;++y)
			for (int x=64;x<128;++x)
				if ((view.getPixel(x,y)&0xf0)==192) right=std::max(right,x-63);
			std::cout << "GPU_POOL_RADIUS depth=" << distance << " pixels=" << right << std::endl;
			require(std::abs(right-std::min(64.,8.*64./distance))<2.1,"GPU clipped the pool");
		}
		view.*member(GpuRecording{})=false;
		view.*member(GpuOnly{})=false;
		Options::fpsObliterationGore=gore; Options::fpsBloodTrails=trails;
		save.getGore().clear();
	}
	view.setIsoScale(320, 180, (double)width / 320);
	checkIsoRenderScale(view);
	view.setIsoExtras(FirstPersonView::IsoExtraDisplay | FirstPersonView::IsoExtraTrueColour);
	view.setWantsTrueColor(true);
	if (width == 128)
	{
		checkSmokeLightReach(view);
		checkOrbitalVoid(view, gpu);
	}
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
		if (width == 128 && scene == 0) checkGpuReuse(view, gpu, frame);
		require(gpu->castRays(frame, output, nullptr), "Background regression rays failed");
		if (width == 128 && scene == 0)
		{
			// A Chem Town tank chain exceeded the old 16 MiB sprite ceiling and
			// disabled the GPU for the entire session. Check this and the next draw.
			using Effects = FirstPersonGpu::Effects;
			const size_t odd = Effects::atlasSpan((1u << 24) + 37);
			require(odd >= (1u << 24) + 37 && size_t(float(odd)) == odd, "Inexact sprite opacity address");
			bytes.resize(18u << 20);
			require(gpu->drawEffects(effects, output, nullptr), "Tank chain forced software rendering");
			bytes.resize(1);
			++effects.bytesGeneration;
		}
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

// Test the composition of turret sprites without any installed game assets.
struct TestSheets { friend auto member(TestSheets); };
template struct AutoAccess<TestSheets, &Mod::_sets>;
struct TestSheet { friend auto member(TestSheet); };
template struct AutoAccess<TestSheet, &Armor::_spriteSheet>;
struct TestSpriteScripts { friend auto member(TestSpriteScripts); };
template struct AutoAccess<TestSpriteScripts, &Armor::_battleUnitScripts>;
struct TestRoutine { friend auto member(TestRoutine); };
template struct AutoAccess<TestRoutine, &Armor::_drawingRoutine>;
struct TestSpriteStatus { friend auto member(TestSpriteStatus); };
template struct AutoAccess<TestSpriteStatus, &BattleUnit::_status>;
struct TestStride { friend auto member(TestStride); };
template struct AutoAccess<TestStride, &BattleUnit::_walkPhase>;
struct TestSpriteMovement { friend auto member(TestSpriteMovement); };
template struct AutoAccess<TestSpriteMovement, &BattleUnit::_originalMovementType>;
struct TestTurret { friend auto member(TestTurret); };
template struct AutoAccess<TestTurret, &BattleUnit::_directionTurret>;

struct FloorArt { friend auto member(FloorArt); };
template struct AutoAccess<FloorArt, &RuleItem::_floorSprite>;
struct BagArt { friend auto member(BagArt); };
template struct AutoAccess<BagArt, &RuleItem::_bigSprite>;
struct Guess {
	using Type = const std::vector<Uint8>& (FirstPersonView::*)(const Armor*, const std::vector<const RuleItem*>&, const std::string&);
	friend Type member(Guess);
};
template struct Access<Guess, &FirstPersonView::bloodOf>;

static void checkBloodGuess(Game &game)
{
	// #368. A green living sprite, a tiny violet stain on the floor and
	// a different green ramp on the inventory picture. No mod data needed.
	FirstPersonView view(&game,128,72,0,0);
	SDL_Color palette[256] = {};
	for (int shade=0;shade<16;++shade)
	{
		palette[48+shade]={10,128,54,0};
		palette[64+shade]={60,144,24,0};
	}
	palette[184]={140,76,100,0};
	palette[186]={112,52,84,0};
	view.setPalette(palette);
	auto &sets=game.getMod()->*member(TestSheets{});
	for (const char *name : {"LIVING.PCK","FLOOROB.PCK","BIGOBS.PCK"})
	{
		require(!sets.count(name),"Unexpected test sheet");
		sets[name]=new SurfaceSet(10,10);
	}
	for (int facing=0;facing<8;++facing)
		sets["LIVING.PCK"]->addFrame(facing)->drawRect(0,0,10,10,48+facing);
	Armor armor("HOVER",0);
	armor.*member(TestSheet{})="LIVING.PCK";
	RuleItem body("FALLEN",0);
	body.*member(FloorArt{})=body.*member(BagArt{})=0;
	auto *floor=sets["FLOOROB.PCK"]->addFrame(0);
	auto *bag=sets["BIGOBS.PCK"]->addFrame(0);
	floor->drawRect(0,0,10,10,55);
	floor->drawRect(0,0,2,1,184);
	floor->drawRect(0,1,3,1,186);
	bag->drawRect(0,0,10,10,68);
	bag->drawRect(0,0,10,2,186);
	const auto &colour=(view.*member(Guess{}))(&armor,{&body},"TEST");
	require(colour.size()==3 && colour.front()==186,"Inventory skin displaced a corroborated violet stain");
	bag->drawRect(0,0,10,10,55);
	require((view.*member(Guess{}))(&armor,{&body},"NO_STAIN").empty(),"Isolated pink pixels or living shades counted as blood");
	std::cout << "BLOOD_GUESS_OK\n";
}

// Exercise the actual shipped rows as well as the synthetic swatches below.
// The atlas contains palette indices. Zero is transparent in every campaign.
static void checkCameraAtlas(const std::string &rulesPath)
{
	YAML::YamlRootNodeReader rules(rulesPath);
	const auto &root = rules["firstPerson"];
	RuleFirstPerson table;
	table.load(root);
	const auto path = rulesPath.substr(0, rulesPath.find_last_of("/\\") + 1) + table.turretAtlas().file;
	std::vector<unsigned char> png, pixels;
	unsigned width = 0, height = 0;
	lodepng::State state;
	state.decoder.color_convert = 0;
	require(!lodepng::load_file(png, path) && !lodepng::decode(pixels, width, height, state, png),
		"Could not read the eye-level atlas");
	require(state.info_png.color.colortype == LCT_PALETTE && state.info_png.color.bitdepth == 8
		&& width == 8 * 64 && height % 32 == 0, "Invalid eye-level atlas layout");
	auto checkRow = [&](int row) {
		require(row >= 0 && unsigned(row) < height / 32, "Camera sprite row out of range");
		for (int dir = 0; dir < 8; ++dir)
		{
			bool visible = false;
			for (int y = 0; y < 32 && !visible; ++y)
			{
				const auto *line = pixels.data() + (row * 32 + y) * width + dir * 64;
				visible = std::any_of(line, line + 64, [](unsigned char c) { return c != 0; });
			}
			require(visible, "Camera sprite has an empty facing");
		}
	};
	// All frames can exist and still stutter when a pose repeats in just one facing.
	auto distinct = [&](const std::vector<int> &rows) {
		for (int dir = 0; dir < 8; ++dir)
		{
			std::set<std::string> frames;
			for (int row : rows)
			{
				std::string frame;
				for (int y = 0; y < 32; ++y)
					frame.append(reinterpret_cast<const char*>(pixels.data() + (row * 32 + y) * width + dir * 64), 64);
				require(frames.insert(frame).second, "Repeated pose in a camera animation");
			}
		}
	};
	int combatSets = 0;
	auto checkSheets = [&](const YAML::YamlNodeReader &scope) {
		for (const auto &entry : scope["turretSprites"].children())
		{
			std::string armor;
			entry.tryRead("armor", armor);
			const auto *art = table.turretSprite(entry["sheet"].readVal<std::string>(), armor);
			require(art && (art->size == 1 || art->size == 2), "Missing camera sprite rule");
			require(art->armor == armor && art->body == entry["body"].readVal<int>(), "Wrong camera sprite variant");
			checkRow(art->body);
			for (int row : art->hover) checkRow(row);
			for (int row : art->walk) checkRow(row);
			if (!art->fire.empty() || !art->destroy.empty())
			{
				require(art->fire.size() == 4 && art->destroy.size() == 6, "Incomplete vehicle animation");
				require(art->recoil.size() == art->fire.size() && art->collapse.size() == art->destroy.size(),
					"Missing no-flash animation");
				for (const auto *sequence : {&art->fire, &art->destroy, &art->recoil, &art->collapse})
				{
					for (int row : *sequence) checkRow(row);
					distinct(*sequence);
				}
				++combatSets;
			}
			if (art->fixedMount != -1) checkRow(art->fixedMount);
			for (int row : art->mounts) if (row != -1) checkRow(row);
		}
	};
	checkSheets(root);
	// The same armour has a turret in Final Mod Pack and a fixed gun in XCF.
	const auto *laser = table.turretSprite("TANK2.PCK", "STR_SECTOPOD_LASER_ARMOR");
	require(laser && laser->mountRow(2) >= 0 && laser->mountRow(-1) >= 0 && laser->mountRow(0) == -1
		&& !table.turretSprite("TANK2.PCK"), "Sectopod lost its weapon or overrode an unrelated tank");
	const auto *marker = table.turretSprite("TAUDRONEbattlePLAYER.PCK", "STR_TAUDRONE_MARKER_ARMOR_GV");
	const auto *gun = table.turretSprite("TAUDRONEbattlePLAYER.PCK", "STR_TAUDRONE_GUN_ARMOR_GV");
	require(marker && gun && marker->body != gun->body, "Tau gun and marker drones share a weapon");
	for (const char *sheet : {"ACAR_BD.PCK", "XCARS11.PCK", "PIR_TANK.PCK", "PIR_TANK_L.PCK",
		"MSDF_TANK.PCK", "PROBE_SPRITESHEET.PCK"})
	{
		const auto *vehicle = table.turretSprite(sheet);
		require(vehicle && vehicle->walk.size() == 4, "Missing vehicle motion");
		distinct(vehicle->walk);
	}
	table.setActiveMods("xcom1", {"40k"});
	require(table.deploymentHeight("STR_ORKBASE1", 7) == 7, "Ork map change leaked into stock rules");
	table.setActiveMods("xcom1", {"40k", "OpenXcom3D"});
	require(table.deploymentHeight("STR_ORKBASE1", 7) == 9 && table.deploymentHeight("STR_ORKBASE_START", 7) == 9
		&& table.deploymentHeight("STR_ORKBASE1", 12) == 12 && table.deploymentHeight("STR_OTHER", 7) == 7,
		"Ork base must fit nine-storey AULTA blocks without changing other deployments");
	const auto *sentinel = table.turretSprite("ADEPTASSENTINEL_HBOLTER.PCK");
	require(sentinel && sentinel->size == 2 && sentinel->walk.size() == 8,
		"Missing Sentinel walking cycle");
	for (int i = 0; i < 8; ++i)
		require(sentinel->walk[i] == sentinel->body + 1 + i / 2, "Sentinel lost its two-tick stride");
	const char *drone = "STR_ALIEN_DRONE_ARMOR";
	const auto *gold = table.turretSprite("DRONE.PCK", drone);
	require(gold && !table.turretSprite("DRONE.PCK"), "Alien drone must be armour-specific");
	table.load(root["piratez"]);
	checkSheets(root["piratez"]);
	require(combatSets == 21, "Missing X-Piratez combat animations");
	const auto *rat = table.turretSprite("GIANTRAT.PCK", "GIANT_RAT_ARMOR");
	require(rat && rat->walk.size() == 8, "Missing Giant Rat stride");
	distinct(rat->walk);
	const auto *hunter = table.turretSprite("MAR_9.PCK", "MARSEC_HUNTER_DRONE_ARMOR");
	require(hunter && hunter->hover.size() == 4, "Hunter lost its hover cycle");
	distinct(hunter->hover);
	const auto *gyro = table.turretSprite("COPTER.PCK", "STR_COPTER_ARMOR_UC");
	require(gyro && gyro->hover.size() == 8 && gyro->hoverOffset == 11, "Gyrocopter lost its rotor timing");
	const auto *bike = table.turretSprite("XNEKO_BIKE1.PCK", "STR_NEKO_HOVERBIKE_ARMOR_UC");
	require(bike && bike->recolor && !table.turretSprite("XNEKO_BIKE1.PCK"), "Neko rider lost its armour palette");
	const auto *havoc = table.turretSprite("XSECT5.PCK", "STR_XEC_HAVOK_ARMOR_UC");
	require(havoc && havoc->walk.size() == 8 && havoc->mounts.size() == 10 && havoc->mounts[9] >= 0,
		"Havoc needs walking legs and an independent type 9 launcher");
	table.load(root["twots"]);
	checkSheets(root["twots"]);
	const auto *sea = table.turretSprite("DRONE.PCK", drone);
	require(sea && sea->armor.empty() && sea->hover.size() == 4, "TWoTS drone override lost");
	std::cout << "CAMERA_ATLAS_OK " << height / 32 << " rows, eight facings\n";
}

struct DrawLaser { friend auto member(DrawLaser); };
template struct AutoAccess<DrawLaser, &FirstPersonView::drawTrajectory>;

static void checkLaserPreview()
{
	using Pass = FirstPersonView::TrajectoryPass;
	const bool savedModel = Options::fpsViewModel, savedGlow = Options::fpsLaserGlow;
	Options::fpsLaserGlow = false;
	Options::fpsViewModel = true;
	FirstPersonView view(nullptr, 320, 180, 0, 0);
	view.setEye(8.5, 8.5, 12.5);
	view.lookAlong(2);
	(view.*member(Basis{}))();
	view.*member(HalfFov{}) = 1;
	auto &depth = view.*member(_depthBuffer{});
	depth.assign(320 * 180, 1000.f);
	auto &colors = view.*member(Colours{});
	colors.laserSight = 44;
	colors.laserDot = 45;
	colors.trajectory = 46;
	const std::vector<Position> path = {{8, 8, 12}, {108, 8, 12}};
	auto draw = [&](Pass pass = Pass::Sight) {
		view.clear();
		(view.*member(DrawLaser{}))(pass);
	};
	auto has = [&](int color) {
		for (int y = 0; y < 180; ++y)
			for (int x = 0; x < 320; ++x)
				if (view.getPixel(x, y) == color) return true;
		return false;
	};
	auto beam = [&](int side, int ink = 44) {
		int pixels = 0;
		for (int y = 105; y < 180; ++y)
			for (int x = side * 160; x < (side + 1) * 160; ++x)
				if (view.getPixel(x, y) == ink) ++pixels;
		return pixels > 12;
	};
	view.setTrajectory(path, FirstPersonView::TRAJECTORY_STRAIGHT, true);
	draw();
	require(beam(0) && !beam(1), "Built-in left weapon lost its laser behind the crosshair");
	view.setMuzzlePoint(70, 155, true);
	draw(Pass::Scene);
	require(!has(44) && !has(45), "Rifle laser drawn beneath the smoke");
	draw();
	require(beam(0) && has(45) && !beam(0, 45), "Plain rifle laser or dot incorrect after smoke");
	Options::fpsLaserGlow = true;
	draw();
	require(beam(0) && beam(0, 45), "Missing red rim or bright core with laser glow on");
	view.setOtherTrajectory(path, FirstPersonView::TRAJECTORY_STRAIGHT);
	draw();
	require(beam(0) && beam(1), "Twin lasers collapsed onto each other");
	std::fill(depth.begin(), depth.end(), 1.f);
	draw();
	require(!has(44) && !has(45), "Laser shone through foreground terrain");
	std::fill(depth.begin(), depth.end(), 1000.f);
	Options::fpsViewModel = false;
	for (Pass pass : {Pass::Scene, Pass::Sight, Pass::NightVision})
	{
		draw(pass);
		require(!has(44) && !has(45), "Weapon in hand off left a laser or dot");
	}
	view.setOtherTrajectory({});
	view.setTrajectory(path, FirstPersonView::TRAJECTORY_ARC);
	draw(Pass::Scene);
	require(has(46), "Hiding the weapon also hid throw previews");
	view.*member(_isoTurned{}) = true;
	view.setTrajectory(path, FirstPersonView::TRAJECTORY_STRAIGHT);
	draw(Pass::Scene);
	require(has(44), "Weapon in hand changed the 3DIso laser");
	Options::fpsViewModel = savedModel;
	Options::fpsLaserGlow = savedGlow;
	std::cout << "FPS_SIGHT_OK plain and glowing, both hands, depth, smoke pass, hidden weapon, arcs and 3DIso\n";
}

static void checkTurretSprites()
{
	Mod mod;
	Language language;
	SavedBattleGame save(&mod, &language, true);
	Unit rules("TEST_UNIT");
	Armor armor("TEST_ARMOR", 0);
	armor.*member(TestSheet{}) = "TEST.PCK";
	// Load OXCE's default selectUnitSprite script, which adds the facing
	// offset to the sheet index. An uninitialised armour ignores offsets.
	ModScript::BattleUnitScripts scripts{mod.getScriptGlobal(), &mod, "unit"};
	YAML::YamlRootNodeReader node(YAML::YamlString("type: TEST_ARMOR\n"), "turret sprite");
	(armor.*member(TestSpriteScripts{})).load("TEST_ARMOR", node, scripts);
	// Some mod scripts choose frames by querying the unit directly.
	Armor scripted("SCRIPTED", 0);
	scripted.*member(TestSheet{}) = "TEST.PCK";
	scripted.*member(TestRoutine{}) = 5;
	YAML::YamlRootNodeReader bank(YAML::YamlString(
		"type: SCRIPTED\nscripts:\n  selectUnitSprite: |\n"
		"    var int body; var int gun; unit.getDirection body; mul body 8;\n"
		"    unit.getTurretDirection gun; add body gun; return body;\n"), "scripted facings");
	(scripted.*member(TestSpriteScripts{})).load("SCRIPTED", bank, scripts);
	mod.getScriptGlobal()->endLoad(); // install the event terminators before drawing, as in a loaded game
	auto &sets = mod.*member(TestSheets{});
	for (const char *name : {"HANDOB.PCK", "SMOKE.PCK", "DETBLOB.DAT", "TEST.PCK"})
		sets[name] = new SurfaceSet(32, 40);
	SurfaceSet &sheet = *sets.at("TEST.PCK");
	StatAdjustment difficulty{};
	BattleUnit unit(&mod, &rules, FACTION_HOSTILE, 7, nullptr, &armor, &difficulty, 0, nullptr);
	unit.setDirection(0);
	unit.setTurretType(0);
	unit.setFloorAbove(true);
	Surface frame(64, 64);
	UnitSprite map(&frame, &mod, &save, 0, true, 0, 0), camera(&frame, &mod, &save, 0, true, 0, 0);
	// Each direction has its own swatch. Leave the chassis transparent.
	for (int i = 0; i < 264; ++i) sheet.addFrame(i);
	for (int d = 0; d < 8; ++d)
		sheet.getFrame(256 + d)->setPixel(8, 8, 32 + d);
	armor.*member(TestRoutine{}) = 11;
	const GraphSubset mask(64, 64);
	BattleUnit walker(&mod, &rules, FACTION_HOSTILE, 8, nullptr, &scripted, &difficulty, 0, nullptr);
	walker.setDirection(2);
	walker.setTurretType(0);
	walker.*member(TestTurret{}) = 5;
	for (int i = 0; i < 64; ++i) sheet.getFrame(i)->setPixel(8, 8, 64 + i);
	for (int turn = 0; turn < 8; ++turn)
	{
		frame.clear();
		camera.setViewRotation(turn);
		camera.draw(&walker, 0, 16, 8, 0, mask, false);
		require(frame.getPixel(24, 16) == 64 + ((2 + turn) % 8) * 8 + (5 + turn) % 8,
			"Scripted sprite ignored camera rotation");
		frame.clear();
		map.draw(&walker, 0, 16, 8, 0, mask, false);
		require(frame.getPixel(24, 16) == 64 + 2 * 8 + 5 && walker.getDirection() == 2 && walker.getTurretDirection() == 5,
			"Camera rotation leaked into the map or battle");
	}
	for (int i = 0; i < 64; ++i) sheet.getFrame(i)->clear();
	frame.clear();
	map.draw(&unit, 3, 16, 24, 0, mask, false);
	require(frame.getPixel(22, 21) == 0, "Classic map showed a turret through the floor");
	for (int routine : {11, 20})
	{
		armor.*member(TestRoutine{}) = routine;
		if (routine == 20)
			for (int d = 0; d < 8; ++d) sheet.getFrame(15 + d * 20)->setPixel(8, 8, 32 + d);
		for (int facing = 0; facing < 8; ++facing)
			for (int turn = 0; turn < 8; ++turn)
			{
				frame.clear();
				unit.*member(TestTurret{}) = facing;
				camera.setViewRotation(turn - 8);
				camera.draw(&unit, 3, 16, 24, 0, mask, false);
				// The mount offset follows the hull, independently of the turret.
				Uint8 swatch = 0;
				for (int y = 0; y < 64; ++y)
					for (int x = 0; x < 64; ++x)
						if (frame.getPixel(x, y)) swatch = frame.getPixel(x, y);
				if (swatch != 32 + (facing + turn) % 8)
					std::cerr << "Routine " << routine << " turret " << facing << " turn " << turn << " swatch " << (int)swatch << " type " << unit.getTurretType() << " out " << unit.isOut() << "\n";
				require(swatch == 32 + (facing + turn) % 8, "Missing or misdirected turret on camera sprite");
			}
	}
	// The eye-level atlas is opt-in. Test independent hull and mount
	// directions, layer order, fixed emplacements, and native fallback.
	YAML::YamlRootNodeReader atlasRules(YAML::YamlString(
		"enabled: true\nturretSprites:\n"
		"  - {sheet: TEST.PCK, size: 1, body: 0, mounts: [1, -1, 2], fire: [0, 1], destroy: [1, 0], recoil: [1], collapse: [0]}\n"
		"  - {sheet: FIXED.PCK, size: 1, body: 0, mounts: [-1, 1], fixedMount: 1}\n"
		"  - {sheet: DISC.PCK, size: 2, body: 0}\n"
		"  - {sheet: SHARED.PCK, unit: ONLY_FIELD_GUN, size: 1, body: 0}\n"
		"  - {sheet: CREW.PCK, armor: TEST_ARMOR, size: 1, body: 1}\n"
		"  - {sheet: CREW.PCK, armor: OTHER_ARMOR, size: 1, body: 0}\n"
		"  - {sheet: WALKER.PCK, size: 1, body: 0, walk: [1, 1, 0, 0]}\n"
		"  - {sheet: ROTOR.PCK, size: 1, body: 0, hover: [0, 0, 1, 1], hoverOffset: 11}\n"
		"  - {sheet: SENTRY.PCK, size: 1, body: 0}\n"), "turret atlas");
	const_cast<RuleFirstPerson&>(mod.getFirstPerson()).load(atlasRules);
	const bool voxels = Options::fpsVoxelUnits;
	Options::fpsVoxelUnits = false;
	auto draw = [&](int rotation) { return FirstPerson::drawTurretFrame(&save, &unit, rotation, frame); };
	require(!draw(0), "Missing atlas must fall back to UnitSprite");
	auto &resource = mod.getFirstPerson().turretAtlas();
	resource.picture = std::make_shared<Surface>(8 * 64, 2 * 32);
	auto *atlas = resource.picture.get();
	atlas->clear();
	for (int d = 0; d < 8; ++d)
	{
		atlas->setPixel(d * 64 + 31, 16, 16 + d);
		atlas->setPixel(d * 64 + 32, 16, 16 + d);
		atlas->setPixel(d * 64 + 32, 32 + 16, 64 + d);
	}
	frame.clear();
	unit.*member(TestTurret{}) = 0;
	atlas->setPixel(32, 48, 0);
	require(!draw(0) && !frame.getPixel(31, 32), "Empty mount left a partial hull in the fallback buffer");
	atlas->setPixel(32, 48, 64);
	atlas->setPixel(31, 16, 0);
	atlas->setPixel(32, 16, 0);
	require(!draw(0) && !frame.getPixel(32, 32), "Empty hull left a detached mount in the fallback buffer");
	atlas->setPixel(31, 16, 16);
	atlas->setPixel(32, 16, 16);
	for (int facing = 0; facing < 8; ++facing)
		for (int turn = 0; turn < 8; ++turn)
		{
			unit.*member(TestTurret{}) = facing;
			require(draw(turn - 8), "Camera atlas skipped a valid turret");
			require(frame.getPixel(31, 32) == 16 + turn, "Turret rotation moved its hull");
			require(frame.getPixel(32, 32) == 64 + (facing + turn) % 8, "Mount is missing or turned incorrectly");
		}
	// The shot pose belongs to the swivelling weapon. Ordinary queries
	// (including hit masks) must still see the unflashed gun.
	unit.*member(TestTurret{}) = 2;
	auto combat = [&](unsigned age, double fall) {
		frame.clear();
		return FirstPerson::drawTurretFrame(&save, &unit, 0, frame, age, fall);
	};
	const bool flashes = Options::fpsMuzzleFlash;
	Options::fpsMuzzleFlash = true;
	require(combat(0, -1) && frame.getPixel(32, 32) == 18, "Recoil lost the mount facing");
	require(draw(0) && frame.getPixel(31, 32) == 16 && frame.getPixel(32, 32) == 66, "Recoil leaked into hit tests");
	require(combat(110, -1) && frame.getPixel(32, 32) == 66, "Stuck firing pose");
	unit.*member(Health{}) = 10;
	require(!combat(0, 0), "Stun destroyed a vehicle");
	unit.*member(Health{}) = 0;
	require(combat(0, 0) && frame.getPixel(32, 32) == 64, "Death did not interrupt recoil");
	require(combat(0, 1) && frame.getPixel(32, 32) == 16, "Wreck retained a live mount");
	Options::fpsMuzzleFlash = false;
	require(combat(0, 0) && frame.getPixel(32, 32) == 16, "Flashing destruction played with flashes off");
	require(combat(0, -1) && frame.getPixel(32, 32) == 66, "Flashing muzzle played with flashes off");
	Options::fpsMuzzleFlash = flashes;
	for (int type : {-1, 1, 2, 3})
	{
		unit.setTurretType(type);
		require(!draw(0), "Invalid or unknown mount must keep the original sprite");
	}
	armor.*member(TestSheet{}) = "FIXED.PCK";
	unit.setTurretType(-1);
	unit.*member(TestTurret{}) = 2;
	require(draw(0) && frame.getPixel(32, 32) == 64, "Fixed mount turned away from its hull");
	unit.setTurretType(0);
	require(!draw(0), "Unknown turret inherited the fixed mount");
	frame.clear();
	frame.setPixel(16, 8, 41);
	FirstPerson::cleanSpriteEdges(&unit, frame);
	require(frame.getPixel(16, 8) == 41, "Unrelated sheet lost a pixel");
	armor.*member(TestSheet{}) = "REPTOID_COMMANDO.PCK";
	frame.setPixel(16, 9, 42);
	frame.setPixel(16, 10, 43);
	FirstPerson::cleanSpriteEdges(&unit, frame);
	require(frame.getPixel(16, 8) == 41, "Connected detail mistaken for sheet bleed");
	frame.setPixel(16, 10, 0);
	FirstPerson::cleanSpriteEdges(&unit, frame);
	require(!frame.getPixel(16, 8) && !frame.getPixel(16, 9), "Isolated pixels above Reptoid survived");
	armor.*member(TestSheet{}) = "DISC.PCK";
	require(!draw(0), "A one-tile unit inherited a two-tile disc with the same sheet name");
	armor.*member(TestSheet{}) = "SHARED.PCK";
	require(!draw(0), "Unit-specific camera art leaked to another unit on the same sheet");
	armor.*member(TestSheet{}) = "CREW.PCK";
	unit.setTurretType(-1);
	require(!mod.getFirstPerson().turretSprite("CREW.PCK", "UNKNOWN"), "Unknown loadout inherited a crew");
	require(draw(0) && frame.getPixel(32, 32) == 64, "Wrong weapon on a shared crew sheet");
	armor.*member(TestSheet{}) = "SENTRY.PCK";
	unit.setTurretType(0);
	unit.*member(TestTurret{}) = 2;
	require(draw(-3) && frame.getPixel(32, 32) == 23, "Sentry facing did not wrap");
	Options::fpsVoxelUnits = true;
	require(!draw(0), "Eye-level sprite escaped into voxel mode");
	armor.*member(TestSheet{}) = "WALKER.PCK";
	unit.setTurretType(-1);
	Options::fpsVoxelUnits = false;
	require(draw(0) && frame.getPixel(32, 32) == 16, "Walker stood in mid-stride");
	unit.*member(TestSpriteStatus{}) = STATUS_WALKING;
	for (int i = 0; i < 8; ++i)
	{
		unit.*member(TestStride{}) = i;
		require(draw(i) && frame.getPixel(32, 32) == (i % 4 < 2 ? 64 : 16) + i, "Wrong walking frame");
	}
	// A stationary aircraft keeps spinning, staggered by the mod's unit ID offset.
	armor.*member(TestSheet{}) = "ROTOR.PCK";
	unit.*member(TestSpriteStatus{}) = STATUS_STANDING;
	unit.*member(TestSpriteMovement{}) = MT_FLY;
	for (int i = 0; i < 8; ++i)
	{
		const int phase = (save.getAnimFrame() + unit.getId() * 11) % 4;
		require(draw(i) && frame.getPixel(32, 32) == (phase < 2 ? 16 : 64) + i, "Wrong rotor phase");
		save.nextAnimFrame();
	}
	Options::fpsVoxelUnits = voxels;
	std::cout << "TURRET_SPRITES_OK independent and integrated turrets, eight views and facings\n";
}

// #410. Two side views with a thin muzzle suffice. No mod artwork required.
static void checkFieldGun(const RuleFirstPerson &table)
{
	using namespace VoxelBodies;
	const auto look = table.getUnitLook({"STR_FIELD_GUN_TERRORIST"});
	require(look.fieldGun == 1 && table.getUnitLook({"SOL_2.PCK"}).fieldGun != 1
		&& table.getUnitLook({"STR_EMPLACEMENT_TURRET"}).fieldGun != 1, "Field gun rule must be unit-specific");

	FineBodySource source;
	source.routine = 20;
	source.still = true;
	source.traits.fieldGun = look.fieldGun == 1;
	PartFrames parts[PartCount];
	parts[0].any = true;
	for (int d = 0; d < 8; ++d)
	{
		auto &art = source.parts[0][d];
		art.resize(FrameSize * FrameSize);
		for (int y = 20; y < 46; ++y)
			for (int x = 10; x < 60; ++x)
			{
				const bool tube = x >= 42;
				if (tube && (y < 30 || y > 33)) continue;
				art[y * FrameSize + (d == LeftSide ? FrameSize - 1 - x : x)] = tube ? 5 : 12;
			}
		parts[0].frame[d] = art;
	}

	auto check = [](const std::unique_ptr<VoxelUnitModel> &model) {
		require(model && !model->part.empty(), "Missing field gun");
		for (int d = 0; d < 8; ++d) for (bool level : {false, true})
		{
			auto hit = [&](float x, float y, float z) {
				return model->hitAt(x / model->unit, y / model->unit, z / model->unit, d, level);
			};
			require(hit(0, -9, 16) && hit(8, 5, 10) && hit(-8, 5, 10), "Gunner or shield missing");
			require(hit(7, 2, 4) && hit(-7, 2, 4) && !hit(0, 2, 1), "Carriage collapsed or filled");
			require(hit(9, -15, 1) && hit(-9, -15, 1) && !hit(0, -15, 1), "Split trails collapsed");
			require(hit(1.25f, 14, 10), "Barrel missing");
		}
		// The bore is finer than the game's whole-voxel hit mask.
		float radius = 100;
		for (size_t i = 0; i < model->part.size(); ++i)
			if (model->ahead[i] * model->unit > 14)
				radius = std::min(radius, std::hypot(model->right[i] * model->unit, model->up[i] * model->unit - 10));
		require(radius > 0.5f && radius < 2, "Barrel missing or filled");
	};
	SDL_Color palette[256] = {};
	HeldItem items[2];
	Routine routine = *routineFor(source.routine);
	routine.still = true;
	routine.traits = source.traits;
	check(makeModel(parts, source.composite, items, {}, {}, {}, {}, false, routine, palette));
	check(makeFineModel(source, palette));
	std::cout << "FIELD_GUN_OK both grids, eight directions, open carriage and bore\n";
}

/// #410. Identical facings cannot establish a barrel. An explicit twin
/// mount must survive even when its side drawing runs into the frame edge.
static void checkEmplacements(const RuleFirstPerson &table)
{
	using namespace VoxelBodies;
	const auto twins = table.getUnitLook({"GENE_TURRET.PCK"});
	require(twins.gunMount[1] && twins.gunMount[4] > twins.gunMount[3], "Missing twin gun rule");
	require(!table.getUnitLook({"PILLBOX.PCK"}).gunMount[1], "Mount rule leaked onto a pillbox");
	FineBodySource source;
	source.routine = 20;
	source.still = true;
	PartFrames parts[PartCount];
	parts[0].any = true;
	SDL_Color palette[256] = {};
	HeldItem items[2];
	for (bool fine : {false, true})
	{
		for (int d = 0; d < 8; ++d)
		{
			auto &art = source.parts[0][d];
			art.assign(FrameSize * FrameSize, 0);
			for (int y = 24; y < 50; ++y)
				for (int x = 0; x < FrameSize; ++x)
					if ((x >= 13 && x < 51) || (y >= 36 && y < 40)) art[y * FrameSize + x] = 9;
			parts[0].frame[d] = art;
		}
		auto build = [&]() {
			if (fine) return makeFineModel(source, palette);
			Routine routine = *routineFor(source.routine);
			routine.still = true;
			routine.traits = source.traits;
			return makeModel(parts, source.composite, items, {}, {}, {}, {}, false, routine, palette);
		};
		source.traits = {};
		auto fixed = build();
		source.traits.barrels = 0;
		auto plain = build();
		require(fixed && plain && fixed->right == plain->right && fixed->ahead == plain->ahead
			&& fixed->up == plain->up, "Repeated artwork grew a phantom cannon");

		source.traits.barrels = -1;
		source.traits.gunMount = twins.gunMount;
		auto model = build();
		require(model && !model->part.empty(), "Missing twin gun model");
		for (int d = 0; d < 8; ++d) for (bool level : {false, true})
		{
			auto hit = [&](float x) {
				return model->hitAt(x / model->unit, 18 / model->unit, 10 / model->unit, d, level);
			};
			require(hit(-4.5f) && hit(4.5f) && !hit(0), "Twin gun missing or fused");
		}

		const auto battery = table.getUnitLook({"ARTILLERY.PCK"});
		source.traits.gunMount = battery.gunMount;
		source.traits.barrels = battery.barrels;
		model = build();
		require(model && battery.barrels == 4, "Missing four-way battery");
		for (int side : {-1, 1})
		{
			const float end = side * 18 / model->unit, rim = 1.5f / model->unit, height = 10 / model->unit;
			require(model->hitAt(end, rim, height, 0, true) && model->hitAt(rim, end, height, 0, true),
				"Missing battery port");
		}
		// Side weapons in a vehicle sheet have a common offset in every view.
		// The same mount on opposite sides must give the same centred body.
		source.traits = {};
		source.traits.barrels = 0;
		std::unique_ptr<VoxelUnitModel> left;
		for (int offset : {-12, 12})
		{
			for (int d = 0; d < 8; ++d)
			{
				auto &art = source.parts[0][d];
				art.assign(FrameSize * FrameSize, 0);
				for (int y = 24; y < 48; ++y)
					for (int x = 20; x < 44; ++x) art[y * FrameSize + x + offset] = 8 + d;
				parts[0].frame[d] = art;
			}
			auto side = build();
			require(side && !side->part.empty(), "Off-centre vehicle mount lost its body");
			if (left) require(left->right == side->right && left->ahead == side->ahead && left->up == side->up,
				"Left and right mounts disagree after centring");
			left = std::move(side);
		}
	}
	std::cout << "EMPLACEMENTS_OK fixed views, twins, four-way and side mounts on both grids\n";
}

static void checkCraftPaint(const RuleFirstPerson &table)
{
	for (const char *name : {"TRITON","NEW_TRITON","NEW_POSEIDON"})
	{
		const auto *partition=table.getShape(name,44,"xcom2");
		require(partition && !partition->gameVoxels && !partition->ghost && partition->boxes.size()==1
			&& partition->boxes.front()==std::array<int,6>{0,0,0,15,0,23},"Cockpit bulkhead covers the cabin");
		const auto *hull=table.getFiller(name,29);
		require(hull && hull->colors.test(32) && hull->colors.test(34) && !table.getFiller(name,40),"Hull repaint leaked into the cabin");
	}
	const auto *scout=table.getShape("UFO1",5,"xcom1");
	require(scout && scout->smallScout && !table.getShape("UFO1",9,"xcom1")
		&& !table.getShape("UFO1",5,"xcom2"),"Scout hull changed the lift or TFTD");
	const auto *nose=table.getFiller("C_EXT_NOSE",47);
	require(nose && nose->colors.test(195) && !table.getFiller("PLANE",9),"Lost XPiratez nose paint or Skyranger markings");
}

// #359. The two Church sprites contain green already. The contrast pass
// should leave the green highlights alone while retaining normal shading.
static void checkVoxelHighlights(const std::string &rulesPath)
{
	using namespace VoxelBodies;
	YAML::YamlRootNodeReader rules(rulesPath);
	RuleFirstPerson table;
	table.load(rules["firstPerson"]);
	checkFieldGun(table);
	checkEmplacements(table);
	checkCraftPaint(table);
	const auto belter = table.getUnitLook({"STR_UBER_BELTER", "UBR_BLT.PCK"});
	require(belter.standard==1 && belter.waistDrawn==2 && belter.arms==(8|16|32), "Belter lost its fitted arm and waist pose");
	require(table.getUnitLook({"UBR_CBY.PCK"}).arms==8, "Belter pose leaked to another suit");
	for (int record=63; record<=80; ++record)
		require(table.isWater("BEACH",record)==(record==68 || record>=78), "Open sea and painted beach overlap");
	require(table.isSeaMission("STR_LOC_PIRATE_CRUISE") && table.isSeaMission("STR_LOC_ACADEMY_CRUISE")
		&& !table.isSeaMission("LOC_BEACH_SWEEP"), "Ship horizon rule missing or applied to a beach");
	const int groups = table.getUnitLook({"COS_1.PCK"}).spriteHighlights;
	require(groups == ((1 << 3) | (1 << 4)) && table.getUnitLook({"COS_4.PCK"}).spriteHighlights == groups,
		"Church highlight rules missing");
	require(table.getUnitLook({"COS_10.PCK"}).spriteHighlights == -1, "Church rule matched a different sheet");
	require(table.getUnitLook({"KRAB.PCK"}).frontal == 4 && table.getUnitLook({"LOBSTER.PCK"}).frontal == 3,
		"Raised pincers must not change the Lobsterman profile");
	require(table.getUnitLook({"CHUPACABRA.PCK"}).roundTrunk == 2 &&
		table.getUnitLook({"CHUPACABRA_M.PCK"}).roundTrunk == 2, "Missing slender animal rule");
	for (const char *name : {"ADRONE_ARMOR", "XCOM_FLYING_DRONE.PCK"})
	{
		const auto drone = table.getUnitLook({name});
		require(drone.flatTop == 60 && drone.flatUnder == 50 && drone.hullPaint == 1, "Flying disc lost its rim or low domes");
	}
	for (const char *name : {"XCOM_LARGE_FLYING_DRONE.PCK", "DRONE.PCK", "BIODRONE.PCK"})
		require(table.getUnitLook({name}).flatUnder != 50, "Disc profile leaked into another drone");
	const auto disc = table.getUnitLook({"STR_CYBERDISC_TERRORIST"});
	require(disc.hullPaint == 2 && disc.flatTop == 50 && disc.flatUnder == 60, "Disc shaping or palette rule changed");
	require(table.getUnitLook({"PIR_TANK.PCK"}).boxTank == 1 && table.getUnitLook({"PIR_TANK_L.PCK"}).boxTank == 1
		&& table.getUnitLook({"STR_HOVERTANK_LAUNCHER"}).barrels == 1, "Hand-tuned tanks lost their rules");

	SDL_Color palette[256] = {};
	for (int c = 0; c < 256; ++c)
		palette[c].r = palette[c].g = palette[c].b = 240 - (c % 16) * 12;
	PartFrames parts[PartCount];
	for (auto &part : parts)
		for (auto &frame : part.frame) frame.resize(FrameSize * FrameSize);
	parts[0].any = parts[RightItem].any = true;
	for (int d = 0; d < 8; ++d)
		for (int y = 20; y < 40; ++y)
			for (int x = 28; x < 36; ++x)
			{
				const int shade = y < 30 ? 4 : 12;
				parts[0].frame[d][y * FrameSize + x] = (x < 32 ? 48 : 208) + shade;
				parts[RightItem].frame[d][y * FrameSize + x + 10] = 48 + shade;
			}
	std::vector<Uint8> composite[8];
	HeldItem items[2];
	Routine routine = *routineFor(0);
	routine.traits.spriteHighlights = groups;
	auto model = makeModel(parts, composite, items, {}, {}, {}, {}, false, routine, palette);
	require(model && parts[0].at(0, 29, 21) == 52 && parts[0].at(0, 29, 31) == 62,
		"Protected highlight or normal shadow changed");
	require(parts[0].at(0, 33, 21) == 210 && parts[RightItem].at(0, 39, 21) == 50,
		"Highlight rule leaked to another colour or a held item");
	std::cout << "VOXEL_HIGHLIGHTS_OK protected body colours, shadows, items and sheet matching\n";
}

static void checkVoxelWalk()
{
	// A locally attractive last phase loses once the loop closes.
	WalkCycle<int> cycle;
	for (int t = 0; t < 8; ++t) cycle.offer(t, 0, 1.0);
	cycle.offer(7, 1, 1.3);
	const auto fit = cycle.solve([](int a, int b) { return a == b ? 0.0 : 0.2; });
	require(fit[7] == 0, "walk cycle ignored the last transition");

	VoxelUnitModel model;
	model.part = {VoxelUnitModel::Torso, VoxelUnitModel::Item};
	model.colours.assign(16, 19);
	model.colours.insert(model.colours.end(), 16, 72);
	model.views = {0xffff, 0xffff};
	model.ahead = {0, 1};
	model.up = {2, 3};
	model.hits = {0, 1, 4};
	model.walkAhead.positions[0] = model.ahead;
	model.walkUp.positions[2] = model.walkUp.positions[6] = {4, 5};
	model.compact();
	require(model.colourStep == 1 && model.colour(0, 7, false) == 19 && model.colour(1, 6, true) == 72,
		"shared colours lost a view or held item");
	require(model.views.empty() && model.shows(1, 3, false) && model.hits[2] == 4, "voxel masks changed");
	require(&model.aheadAt(0) == &model.ahead && &model.upAt(7) == &model.up &&
		&model.upAt(2) == &model.upAt(6) && model.upAt(6)[1] == 5, "walk deduplication changed a pose");

	VoxelUnitModel painted;
	painted.part = {VoxelUnitModel::Torso};
	painted.colours.assign(16, 19);
	painted.colours[15] = 88;
	painted.views = {0x8000};
	painted.compact();
	require(painted.colourStep == 16 && painted.colour(0, 7, false) == 88 && !painted.shows(0, 7, true),
		"directional painting was flattened");
	VoxelTraits manual;
	manual.barrels = 2;
	manual.turretTurn = 7;
	manual.boxTank = manual.gunSides = true;
	require(manual.dumpBits() == (3 << 8 | 7 << 11 | 524288 | 4194304), "legacy vehicle dump changed");
	std::cout << "VOXEL_WALK_OK loop, poses, painting, item, hit masks, vehicle overrides\n";
}

// A native drone pane occupies only its own part of the picture. The
// letterbox, adjacent windows and HUD must survive indexed and RGB flips.
static void checkDroneInset()
{
	Surface view(40,24);
	SDL_Color palette[256] = {};
	palette[7] = {34,87,139,0};
	view.setPalette(palette);
	SDL_FillRect(view.getSurface(),nullptr,7);
	for (int bits : {8,32})
	{
		auto *display = SDL_CreateRGBSurface(SDL_SWSURFACE,104,72,bits,0,0,0,0);
		require(display != nullptr,"Cannot allocate drone display");
		const Uint32 key = FirstPerson::presentKey(display);
		SDL_FillRect(display,nullptr,key);
		SDL_Rect mark = {24,31,1,1};
		SDL_FillRect(display,&mark,92);
		FirstPerson::presentInset(&view,12,17);
		FirstPerson::presentAtFlip(display,4,6,96,60);
		for (int y=0;y<72;++y)
		for (int x=0;x<104;++x)
		{
			const auto *row = (const Uint8*)display->pixels + y*display->pitch;
			const Uint32 actual = bits==8 ? row[x] : ((const Uint32*)row)[x];
			const Uint32 ink = bits==8 ? 7 : SDL_MapRGB(display->format,34,87,139);
			const Uint32 want = x==24 && y==31 ? 92 : x>=16 && x<56 && y>=23 && y<47 ? ink : key;
			require(actual==want,"Inset lost an edge or overwrote the HUD");
		}
		SDL_FreeSurface(display);
	}
	std::cout << "FEED_INSET_OK: both depths, nonzero origin, letterbox and HUD\n";
}

#if defined(__linux__) || defined(__APPLE__)
// #414. The launcher passes first-run flags only once. Exercise the engine's
// own option loader on subsequent starts and when restoring defaults.
static void checkDeckRenderer()
{
	YAML::YamlRootNodeReader missing(YAML::YamlString("fpsRenderScale: 50\n"), "partial Deck profile");
	YAML::YamlRootNodeReader cpu(YAML::YamlString("fpsRenderer: 0\n"), "explicit CPU");
	for (int deck : {0, 1})
	{
		if (deck) setenv("OXC3D_DECK_PROFILE", "1", 1);
		else unsetenv("OXC3D_DECK_PROFILE");
		std::vector<OptionInfo> options;
		FirstPerson::createOptions(options);
		auto renderer = std::find_if(options.begin(), options.end(), [](const OptionInfo &option) { return option.id() == "fpsRenderer"; });
		require(renderer != options.end(), "Missing renderer option");
		renderer->load(missing);
		require(Options::fpsRenderer == deck, "Missing renderer lost the launch profile's default");
		renderer->load(cpu);
		require(Options::fpsRenderer == 0, "Overrode a saved CPU choice");
		renderer->reset();
		require(Options::fpsRenderer == deck, "Reset lost the launch profile's renderer");
	}
	unsetenv("OXC3D_DECK_PROFILE");
	std::cout << "DECK_RENDERER_OK missing key, explicit CPU and reset\n";
}
#endif

int main(int argc, char **argv)
{
	try
	{
		require(argc == 3 || argc == 4, "Pass the shipped OpenXcom3D.rul path, engine bin folder and optional migration fixture");
		if (argc == 4)
		{
			const std::string root = std::string(argv[3]) + "/";
			FileMap::scanModDir(root, "standard", true);
			FileMap::scanModDir(root, "mods", false);
			require(FileMap::getModInfos().at("OpenXcom3D").getVersion() == "current", "Old profile shadowed bundled add-on");
			FileMap::clear(true, false);
			std::cout << "PORTABLE_MOD_OK bundled version takes precedence over a stale profile\n";
		}
		checkVoxelWalk();
		checkVoxelHighlights(argv[1]);
		checkCameraAtlas(argv[1]);
		checkTurretSprites();
		checkLaserPreview();
		// Old saves and partial reports may omit the enum fields.
		YAML::YamlRootNodeReader record(YAML::YamlString("id: 42\n"), "partial kill record");
		BattleUnitKills loaded(record);
		require(loaded.id==42 && loaded.status==STATUS_IGNORE_ME && loaded.faction==FACTION_HOSTILE
			&& loaded.side==SIDE_FRONT && loaded.bodypart==BODYPART_HEAD && loaded.mission==0 && loaded.turn==0,
			"Missing kill record fields did not keep their defaults");
		checkCorrosion();
		checkCorpseAndHudArt();
		checkImpactBarriers();
		checkBloodLandings();
		checkAcidCollapse();
		checkPaletteScaling();
		checkHitReentry();
		checkBodyDropAndDiscovery();
		checkSlidingDoorPaint();
		checkMinimap();
		checkIncomingFire();
		checkDroneInset();
		checkProjectileCamera();
		checkMarkerScale();
		checkVoxelSwarms();
		checkHoverClearance();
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
		checkCutawayCeiling();
		checkEffectEdges();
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
#if defined(__linux__) || defined(__APPLE__)
		checkDeckRenderer();
#endif
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__NO_OPENGL)
		// #400. Exercise the real video-mode decision without a Deck or a desktop.
		setenv("OXC3D_DECK_PROFILE", "1", 1);
		unsetenv("OPENXCOM3D_GPU_DIRECT");
		Options::fpsOpenGLOutputSet = true;
		Options::fpsRenderer = 1;
		Options::useOpenGL = Options::useScaleFilter = Options::useHQXFilter = Options::useXBRZFilter = false;
		Options::useOpenGLShader = "Shaders/CRT.OpenGL.shader";
		require(FirstPerson::beforeDisplay() && !Options::useOpenGL && !FirstPerson::displayFilterBends(),
			"Deck disabled filter should use direct output without applying the last shader");
		for (bool *filter : {&Options::useScaleFilter, &Options::useHQXFilter, &Options::useXBRZFilter, &Options::useOpenGL})
		{
			*filter = true;
			require(!FirstPerson::beforeDisplay(), "Deck display overrode an explicit filter");
			*filter = false;
		}
		Options::fpsRenderer = 0;
		require(!FirstPerson::beforeDisplay(), "Deck CPU renderer forced GL");
		Options::fpsRenderer = 1;
		setenv("OPENXCOM3D_GPU_DIRECT", "0", 1);
		require(!FirstPerson::beforeDisplay(), "Deck ignored the direct-output opt-out");
		std::cout << "DECK_UNFILTERED_OUTPUT_OK\n";
#endif
	}
	catch (const std::exception &error)
	{
		std::cerr << "ISO_DISPLAY_FAILED: " << error.what() << "\n";
		return 1;
	}
	return 0;
}
