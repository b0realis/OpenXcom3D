#include "FirstPerson/FirstPersonApi.h"
#include "FirstPerson/FirstPersonScanner.h"
#include "FirstPerson/FirstPersonHudIcons.h"
#include "FirstPerson/FirstPersonKillFeed.h"
#include "Engine/Language.h"
#include "Engine/Palette.h"
#include "Engine/SurfaceSet.h"
#include "Mod/Mod.h"
#include <memory>
#include "FirstPerson/FirstPersonController.h"
#include "FirstPerson/ControllerKeyboardState.h"
#include "FirstPerson/FirstPersonMode.h"
#include "FirstPerson/FirstPersonView.h"
#include "FirstPerson/FirstPersonMapState.h"
#include "Battlescape/TurnDiaryState.h"
#include "Battlescape/Pathfinding.h"
#include "Battlescape/BattlescapeGame.h"
#include "FirstPerson/OptionsFirstPersonState.h"
#include "Interface/TextList.h"
#include "Interface/Text.h"
#include "Interface/Bar.h"
#include "Interface/FpsCounter.h"
#include "Mod/Armor.h"
#include "Mod/RuleItem.h"
#include <algorithm>
#include "Savegame/Tile.h"
#include "Savegame/BattleItem.h"
#include "Battlescape/Camera.h"
#include "Battlescape/Map.h"
#include "Battlescape/BattlescapeState.h"
#include "Savegame/SavedGame.h"
#include "Savegame/SavedBattleGame.h"
#include "Savegame/BattleUnit.h"
#include "Engine/Game.h"
#include "Engine/Options.h"
#include "Engine/CrossPlatform.h"
#include "Engine/State.h"
#include "Engine/Exception.h"
#include "Engine/Screen.h"
#include "Engine/Action.h"
#include "Interface/TextEdit.h"
#include "Interface/TextButton.h"
#include "Interface/Window.h"
#include "Menu/PauseState.h"
#include "Menu/SaveGameState.h"
#include "Menu/ListSaveState.h"
#include <SDL_loadso.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#undef main
using namespace OpenXcom;
using namespace OpenXcom::FirstPerson;
namespace OpenXcom { Exception::Exception(const std::string &s):std::runtime_error(s){} }
template<class Tag,auto Value>struct Access {friend auto member(Tag){return Value;}};
struct FeedRows {friend auto member(FeedRows);};template struct Access<FeedRows,&FirstPersonKillFeed::_rows>;
struct BattleFeed {friend auto member(BattleFeed);};template struct Access<BattleFeed,&FirstPersonMode::_killFeed>;
struct Init {friend auto member(Init);};template struct Access<Init,&Game::_init>;
struct States {friend auto member(States);};template struct Access<States,&Game::_states>;
struct PauseWindow {friend auto member(PauseWindow);};template struct Access<PauseWindow,&PauseState::_window>;
struct SaveWindow {friend auto member(SaveWindow);};template struct Access<SaveWindow,&ListGamesState::_window>;
struct PopupStep {friend auto member(PopupStep);};template struct Access<PopupStep,&Window::_popupStep>;
struct Selected {friend auto member(Selected);};template struct Access<Selected,&ControllerKeyboardState::_selected>;
struct Edit {friend auto member(Edit);};template struct Access<Edit,&ControllerKeyboardState::_edit>;
struct Mode {friend auto member(Mode);};template struct Access<Mode,&BattlescapeState::_firstPerson>;
struct BlinkHealth {friend auto member(BlinkHealth);};template struct Access<BlinkHealth,&BattlescapeState::blinkHealthBar>;
struct MapHealth {friend auto member(MapHealth);};template struct Access<MapHealth,&BattlescapeState::_barHealth>;
struct PanelHealth {friend auto member(PanelHealth);};template struct Access<PanelHealth,&FirstPersonMode::_barHealth>;
struct InfoPanel {friend auto member(InfoPanel);};template struct Access<InfoPanel,&FirstPersonMode::updateInfoPanel>;
struct Turn {friend auto member(Turn);};template struct Access<Turn,&FirstPersonMode::_isoTurnTarget>;
struct LookAlly {friend auto member(LookAlly);};template struct Access<LookAlly,&FirstPersonMode::lookAtUnit>;
struct CursorHint {friend auto member(CursorHint);};template struct Access<CursorHint,&FirstPersonMode::_txtCursorFree>;
struct BlastSign {friend auto member(BlastSign);};template struct Access<BlastSign,&FirstPersonMode::_blastSign>;
struct WarnText {friend auto member(WarnText);};template struct Access<WarnText,&FirstPersonMode::_txtFriendlyFire>;
struct FireMode {friend auto member(FireMode);};template struct Access<FireMode,&FirstPersonMode::_fireMode>;
struct Risk {friend auto member(Risk);};template struct Access<Risk,&FirstPersonMode::_aimRisk>;
struct ProjectAim {friend auto member(ProjectAim);};template struct Access<ProjectAim,&FirstPersonMode::updateTrajectory>;
struct ActiveGun {friend auto member(ActiveGun);};template struct Access<ActiveGun,&FirstPersonMode::activeWeapon>;
struct AimCache {friend auto member(AimCache);};template struct Access<AimCache,&FirstPersonMode::_trajectoryKey>;
struct PeakMs {friend auto member(PeakMs);};template struct Access<PeakMs,&FpsCounter::_peakMs>;
struct BlastAlly {friend auto member(BlastAlly);};template struct Access<BlastAlly,&FirstPersonMode::blastRisk>;
struct Deck {friend auto member(Deck);};template struct Access<Deck,&FirstPersonMode::_deck>;
struct FreeCam {friend auto member(FreeCam);};template struct Access<FreeCam,&FirstPersonMode::_isoFree>;
struct Tilt {friend auto member(Tilt);};template struct Access<Tilt,&FirstPersonMode::_isoTiltTarget>;
struct Walking {friend auto member(Walking);};template struct Access<Walking,&FirstPersonMode::movementKeys>;
struct Look {friend auto member(Look);};template struct Access<Look,&FirstPersonMode::turnWithKeys>;
struct IsoCamera {friend auto member(IsoCamera);};template struct Access<IsoCamera,&FirstPersonMode::_isoView>;
struct ShowFacing {friend auto member(ShowFacing);};template struct Access<ShowFacing,&FirstPersonView::_showFacing>;
struct FacingSpots {friend auto member(FacingSpots);};template struct Access<FacingSpots,&FirstPersonView::_facingSpots>;
struct BoxLines {friend auto member(BoxLines);};template struct Access<BoxLines,&FirstPersonView::recordHitbox>;
struct Steps {friend auto member(Steps);};template struct Access<Steps,&FirstPersonView::_drawList>;
struct View3D {friend auto member(View3D);};template struct Access<View3D,&FirstPersonMode::_view>;
struct Light {friend auto member(Light);};template struct Access<Light,&FirstPersonMode::_flashlightOn>;
struct SettingsTip {friend auto member(SettingsTip);};template struct Access<SettingsTip,&OptionsBaseState::_txtTooltip>;
struct SettingsList {friend auto member(SettingsList);};template struct Access<SettingsList,&OptionsFirstPersonState::_lstOptions>;
struct AdvancedTab {friend auto member(AdvancedTab);};template struct Access<AdvancedTab,&OptionsFirstPersonState::_btnAdvanced>;
struct SquadUnits {friend auto member(SquadUnits);};template struct Access<SquadUnits,&FirstPersonMode::_squadUnits>;
struct SquadButtons {friend auto member(SquadButtons);};template struct Access<SquadButtons,&FirstPersonMode::_btnSquad>;
struct Readiness {friend auto member(Readiness);};template struct Access<Readiness,&FirstPersonMode::_readiness>;
struct WalkRange {friend auto member(WalkRange);};template struct Access<WalkRange,&FirstPersonMode::_isoReach>;
struct MiniMap {friend auto member(MiniMap);};template struct Access<MiniMap,&FirstPersonMode::_minimap>;
struct TestState : State {
 TextEdit *field; int clicks=0, changes=0, entered=0, returned=0; bool capture=false;
 TestState() {
  setStandardPalette("PAL_GEOSCAPE"); field=new TextEdit(this,150,18,20,20);add(field);field->setColor(208);field->setText("Aquanaut");field->onChange((ActionHandler)&TestState::changed);field->onEnter((ActionHandler)&TestState::enter);field->onKeyboardPress((ActionHandler)&TestState::returnedKey);
 }
 void changed(Action*) { ++changes; }
 void enter(Action*) { ++entered; }
 void returnedKey(Action *a) { if(a->getDetails()->key.keysym.sym==SDLK_RETURN)++returned; }
 bool wantsMouseCapture() const override { return capture; }
 void handle(Action *a) override { if(a->getDetails()->type==SDL_MOUSEBUTTONDOWN)++clicks; State::handle(a); }
};
void require(bool ok,const char *what){if(!ok)throw std::runtime_error(what);std::cout<<"PASS "<<what<<std::endl;}
struct FpsLine {friend auto member(FpsLine);};template struct Access<FpsLine,&FpsCounter::_line>;
struct ScreenY {friend auto member(ScreenY);};template struct Access<ScreenY,&FirstPersonMode::toScreenY>;
struct FpsMs {friend auto member(FpsMs);};template struct Access<FpsMs,&FpsCounter::_ms>;
struct DrawCosts {friend auto member(DrawCosts);};template struct Access<DrawCosts,&FirstPersonView::drawIsoLayer>;
struct DrawSleep {friend auto member(DrawSleep);};template struct Access<DrawSleep,&FirstPersonView::drawDownedIcons>;
struct PreviewTiles {friend auto member(PreviewTiles);};template struct Access<PreviewTiles,&Pathfinding::_previewTiles>;
struct PreviewPath {friend auto member(PreviewPath);};template struct Access<PreviewPath,&Pathfinding::_pathPreviewed>;

struct TestEnergy {friend auto member(TestEnergy);};template struct Access<TestEnergy,&BattleUnit::_energy>;
struct PathDepth {friend auto member(PathDepth);};template struct Access<PathDepth,&FirstPersonView::_depthBuffer>;
struct PathDepthPending {friend auto member(PathDepthPending);};template struct Access<PathDepthPending,&FirstPersonView::_gpuDepthPending>;
struct IsoShown {friend auto member(IsoShown);};template struct Access<IsoShown,&FirstPersonMode::_isoShown>;
struct UpdateIso {friend auto member(UpdateIso);};template struct Access<UpdateIso,&FirstPersonMode::updateIsoView>;

static void checkBleedingBar(BattlescapeState *bs, BattleUnit *unit)
{
 auto *mode=bs->*member(Mode{});
 auto *classic=bs->*member(MapHealth{});
 auto *panel=mode->*member(PanelHealth{});
 auto refresh=[&]{ (mode->*member(InfoPanel{}))(unit); };
 auto step=[&]{ (bs->*member(BlinkHealth{}))(); refresh(); };
 int previous[BODYPART_MAX];
 for (int i=0; i<BODYPART_MAX; ++i)
 {
  previous[i]=unit->getFatalWound(UnitBodyPart(i));
  unit->setFatalWound(0,UnitBodyPart(i));
 }
 step(); step();
 const int base=classic->getColor();
 unit->setFatalWound(1,BODYPART_LEFTLEG);
 int phases=0;
 bool matched=true;
 for (int i=0; i<8; ++i)
 {
  step();
  const int phase=panel->getColor()-base;
  matched &= panel->getColor()==classic->getColor();
  if (phase>=0 && phase<4) phases |= 1<<phase;
 }
 require(panel->getVisible() && matched && phases==15,"#416 bleeding HP follows all four isometric colours");
 if (panel->getColor()==base) { step(); step(); }
 require(panel->getColor()!=base && panel->getValue2()==unit->getStunlevel(),"#416 wound pulse preserves stun");
 unit->setFatalWound(0,BODYPART_LEFTLEG);
 refresh();
 require(panel->getColor()==base,"#416 healing clears the pulse immediately");
 for (int i=0; i<BODYPART_MAX; ++i) unit->setFatalWound(previous[i],UnitBodyPart(i));
 step(); step();
}

static void checkFocusAndBars(BattlescapeState *bs, Position start)
{
 auto *mode=bs->*member(Mode{});
 auto *camera=bs->getMap()->getCamera();
 auto update=[&]{SDL_Delay(8);(mode->*member(UpdateIso{}))();};
 auto aligned=[&]{
  const auto pos=camera->getMapOffset();
  const auto &shown=mode->*member(IsoShown{});
  return shown[0]==pos.x && shown[1]==pos.y;
 };
 const auto original=camera->getMapOffset();
 const bool smooth=Options::fpsIsoSmoothFocus;
 Options::fpsIsoSmoothFocus=false;
 camera->centerOnPosition(start,false);update();
 camera->centerOnPosition(start+Position(3,3,0),false);update();
 require(aligned(),"#387 instant focus");
 camera->scrollXY(5,2,false,true);update();
 require(!aligned(),"#387 manual scrolling still glides");
 Options::fpsIsoSmoothFocus=true;
 camera->centerOnPosition(start,false);update();
 require(!aligned(),"#387 optional smooth jumps");
 Options::fpsIsoSmoothFocus=false;
 // A transient overlay translation must not end a glide. A real jump must.
 const auto at=camera->getMapOffset();
 camera->setMapOffset(at+Position(3,4,0),false);
 camera->setMapOffset(at,false);
 require(!camera->takeFocusChange(),"#387 overlay offsets do not change focus");
 camera->centerOnPosition(start+Position(3,3,0),false);update();
 camera->setMapOffset(original);update();
 require(aligned(),"#387 return to previous focus");
 Options::fpsIsoSmoothFocus=smooth;

 const int bars=Options::fpsStatBars;
 auto scale=[&](int maximum,int width){return FirstPerson::statBarScale(bs,maximum,width);};
 Options::fpsStatBars=1;
 require(scale(100,102)==1 && scale(60,102)==1 && scale(0,40)==1,"#382 small stats stay independent");
 require(scale(200,102)==101./200 && scale(80,52)==51./80 && scale(40,40)==39./40,
         "#382 fit each oversized stat on map, panel and card");
 Options::fpsStatBars=0;
 require(scale(300,102)==1,"#382 game's own keeps original scale");
 Options::fpsStatBars=2;
 require(scale(40,102)==101./40,"#382 percent always uses full width");
 Options::fpsStatBars=bars;
}

static void checkFeedAndSwarms(Game &game, SavedBattleGame *battle)
{
 auto *mod=game.getMod();
 auto *language=game.getLanguage();
 FirstPersonKillFeed feed(&game);
 const auto &rows=feed.*member(FeedRows{});
 std::unique_ptr<BattleUnit> docker(battle->createTempUnit(mod->getUnit("DOCKER_CIVILIAN",true),FACTION_NEUTRAL,90001));
 std::unique_ptr<BattleUnit> enemy(battle->createTempUnit(mod->getUnit("STR_AQUATOID_SOLDIER",true),FACTION_HOSTILE,90002));
 docker->setVisible(false);
 enemy->setVisible(false);
 feed.record(enemy.get(),*docker,"STR_SONIC_CANNON",false,false,false);
 require(rows.empty(),"#388 unseen civilians stay hidden");
 docker->setVisible(true);
 feed.record(enemy.get(),*docker,"STR_SONIC_CANNON",false,false,false);
 const std::string name=language->getString("DOCKER_CIVILIAN");
 require(rows.size()==1 && rows.back().victim==name && name!="DOCKER_CIVILIAN" && name!=docker->getName(language),
         "#388 show the localized civilian occupation");
 require(rows.back().attacker==std::string(language->getString("STR_UNKNOWN")) && rows.back().weapon.empty(),
         "#388 unseen attackers and their weapons stay hidden");
 enemy->setVisible(true);
 feed.record(docker.get(),*enemy,"",false,false,false);
 require(rows.size()==2 && rows.back().attacker==name && rows.back().victim==std::string(language->getString("STR_AQUATOID")),
         "#388 civilian attackers keep their names and identical hostiles hide their rank");

 // #398. Stand in for a pistol drawn with the grip on either side of the
 // inventory picture. Both feed variants should have the same silhouette.
 auto *sprite=mod->getSurfaceSet("BIGOBS.PCK")->getFrame(mod->getItem("STR_GAUSS_PISTOL")->getBigSprite());
 auto *palette=mod->getPalette("PAL_BATTLESCAPE")->getColors();
 Surface target(320,200);
 target.setPalette(palette);
 auto *data=(Uint8*)sprite->getSurface()->pixels;
 std::vector<Uint8> saved(data,data+sprite->getSurface()->pitch*sprite->getHeight());
 for(bool left:{false,true})
 {
  SDL_FillRect(sprite->getSurface(),nullptr,0);
  sprite->drawRect(left?6:0,0,4,20,1);
  sprite->drawRect(0,16,10,4,1);
  for(bool stunned:{false,true})
  {
   FirstPersonKillFeed icons(&game);
   auto &icon=(icons.*member(FeedRows{})).emplace_back();
   icon.weapon="STR_GAUSS_PISTOL";
   icon.stunned=stunned;
   icons.blit(target.getSurface(),palette,4);
   require(icon.image && icon.image->getPixel(21,3)==1 && icon.image->getPixel(5,8)==1
           && icon.image->getPixel(21,8)!=1,"#398 gun points right with grip below the barrel");
  }
 }
 std::copy(saved.begin(),saved.end(),data);

 const auto &rules=mod->getFirstPerson();
 for(const char *sheet : {"LOCUST.PCK","SWARMIDS_SMALL.PCK","SWARMIDS_LARGE.PCK"})
  require(rules.getUnitLook({sheet}).swarm==1 && rules.getUnitLook({sheet}).picture!=1,
          "#389 give only the insect sheets a voxel swarm");
 require(rules.getUnitLook({"MINDWORMSL.PCK"}).swarm!=1 && rules.getUnitLook({"BETARIAN.PCK"}).swarm!=1,
         "#389 keep solid creatures eligible for voxel generation");
}

struct WeaponModes {friend auto member(WeaponModes);};template struct Access<WeaponModes,&FirstPersonMode::fireModesFor>;
struct Pairs {friend auto member(Pairs);};template struct Access<Pairs,&FirstPersonMode::mapAkimboPairs>;
struct ItemKind {friend auto member(ItemKind);};template struct Access<ItemKind,&RuleItem::_battleType>;
struct ItemAim {friend auto member(ItemAim);};template struct Access<ItemAim,&RuleItem::_confAimed>;
struct ItemSnap {friend auto member(ItemSnap);};template struct Access<ItemSnap,&RuleItem::_confSnap>;
struct ItemAuto {friend auto member(ItemAuto);};template struct Access<ItemAuto,&RuleItem::_confAuto>;

// Vary the mounts' capabilities without depending on either external mod.
static void checkAkimbo(BattlescapeState *bs, SavedBattleGame *battle, Mod *mod)
{
 auto *mode=bs->*member(Mode{});
 const auto choice=Options::fpsAkimbo;
 const bool oneHanded=Options::fpsAkimboRealistic, full=Options::fpsDualWield;
 std::unique_ptr<BattleUnit> unit(battle->createTempUnit(mod->getUnit("STR_AQUATOID_SOLDIER",true),FACTION_HOSTILE,90003));
 RuleItem primary("PRIMARY",0), secondary("SECONDARY",0);
 for(auto *rule:{&primary,&secondary})
 {
  rule->*member(ItemKind{})=BT_FIREARM;
  (rule->*member(ItemAim{})).cost=RuleItemUseCostRule(40);
 }
 int id=90010;
 BattleItem right(&primary,&id), left(&secondary,&id);
 right.setSlot(mod->getInventoryRightHand());
 left.setSlot(mod->getInventoryLeftHand());
 *unit->getInventory()={&right,&left};
 auto paired=[&](){return (mode->*member(Pairs{}))(unit.get());};
 auto aimed=[&](BattleItem *gun){
  auto modes=(mode->*member(WeaponModes{}))(unit.get(),gun);
  return std::find(modes.begin(),modes.end(),BA_AIMEDSHOT)!=modes.end();
 };
 Options::fpsAkimbo=1; Options::fpsAkimboRealistic=false; Options::fpsDualWield=true;
 require(!paired() && aimed(&right) && aimed(&left),"#391 two aimed-only mounts keep both independent shots");
 (primary.*member(ItemSnap{})).cost=RuleItemUseCostRule(18);
 require(!paired() && aimed(&right) && aimed(&left),"#392 Full excludes an aimed-only offhand");
 Options::fpsAkimbo=2; Options::fpsAkimboRealistic=true; Options::fpsDualWield=false;
 require(!paired() && aimed(&right) && aimed(&left),"#392 1H excludes an aimed-only offhand");
 unit->setMapAkimbo(1);
 FirstPerson::toggleMapAkimbo(bs,unit.get());
 require(!unit->getMapAkimbo(),"#392 map toggle clears a stale mark after swapping in an aimed-only weapon");
 (secondary.*member(ItemAuto{})).cost=RuleItemUseCostRule(24);
 require(paired() && !aimed(&right) && !aimed(&left),"Akimbo pairs a Snap weapon with an Auto weapon");
 unit->getInventory()->clear();
 Options::fpsAkimbo=choice; Options::fpsAkimboRealistic=oneHanded; Options::fpsDualWield=full;
}

struct DrawMap {friend auto member(DrawMap);};template struct Access<DrawMap,&Map::drawTerrain>;
struct Months {friend auto member(Months);};template struct Access<Months,&SavedGame::_monthsPassed>;
struct Research {friend auto member(Research);};template struct Access<Research,&SavedGame::_discovered>;
struct CursorNumber {friend auto member(CursorNumber);};template struct Access<CursorNumber,&FirstPersonView::drawIsoCursorNumber>;
struct LayerPart {friend auto member(LayerPart);};template struct Access<LayerPart,&FirstPersonView::_isoLayerPart>;

struct CardView {friend auto member(CardView);};template struct Access<CardView,&FirstPersonMode::_preview>;
struct ToggleCam {friend auto member(ToggleCam);};template struct Access<ToggleCam,&FirstPersonMode::toggleMapCamera>;
struct MapCam {friend auto member(MapCam);};template struct Access<MapCam,&FirstPersonMode::_mapCamera>;
struct CanvasToY {friend auto member(CanvasToY);};template struct Access<CanvasToY,&FirstPersonMode::toScreenY>;
struct CanvasToX {friend auto member(CanvasToX);};template struct Access<CanvasToX,&FirstPersonMode::toScreenX>;
struct ScanRefresh {friend auto member(ScanRefresh);};template struct Access<ScanRefresh,&FirstPersonMode::updateScanner>;
struct ScanSurface {friend auto member(ScanSurface);};template struct Access<ScanSurface,&FirstPersonMode::_scannerPanel>;
struct ScanDevice {friend auto member(ScanDevice);};template struct Access<ScanDevice,&FirstPersonMode::_scanner>;
struct ScanMotion {friend auto member(ScanMotion);};template struct Access<ScanMotion,&BattleUnit::_motionPoints>;
struct ScanSide {friend auto member(ScanSide);};template struct Access<ScanSide,&SavedBattleGame::_side>;

// Click the scaled scanner on the actual battle canvas, including release off the panel.
static void checkScannerClick(FirstPersonMode *mode, BattleUnit *unit)
{
 auto *scanner=mode->*member(ScanDevice{});
 auto *panel=mode->*member(ScanSurface{});
 const int tus=unit->getTimeUnits();
 const bool live=Options::fpsLiveScanner;
 Options::fpsLiveScanner=true;
 auto send=[&](Uint8 kind,Uint8 button,int at){
  SDL_Event e{};e.type=kind;e.button.button=button;
  e.button.x=(mode->*member(CanvasToX{}))(panel->getX()+at);
  e.button.y=(mode->*member(CanvasToY{}))(panel->getY()+at);
  Action action(&e,1,1,0,0);return mode->handle(&action);
 };
 for(Uint8 button:{SDL_BUTTON_LEFT,SDL_BUTTON_RIGHT}){
  scanner->bringUp(unit,(mode->*member(ActiveGun{}))(unit));
  (mode->*member(ScanRefresh{}))(mode->isActive()?unit:nullptr);
  require(panel->getVisible(),"#422 visible scanner");
  if(!mode->isActive() && button==SDL_BUTTON_LEFT){
   send(SDL_MOUSEBUTTONDOWN,button,1);send(SDL_MOUSEBUTTONUP,button,1);
   require(scanner->isUp(),"#422 transparent corner is outside the scanner");
  }
  require(send(SDL_MOUSEBUTTONDOWN,button,panel->getWidth()/2) && !scanner->isUp() && !panel->getVisible(),
    mode->isActive()?"#422 released FPS cursor dismisses scanner":"#422 3DIso click dismisses scanner");
  require(send(SDL_MOUSEBUTTONUP,button,1) && unit->getTimeUnits()==tus,"#422 no click-through or TU charge");
 }
 Options::fpsLiveScanner=live;
}

static void checkAltHints(Game &game, BattlescapeState *bs, SavedBattleGame *battle, BattleUnit *walker)
{
 auto *map=bs->getMap();
 auto *view=(bs->*member(Mode{}))->*member(IsoCamera{});
 auto *gameSave=game.getSavedGame();
 auto *action=battle->getBattleGame()->getCurrentAction();
 const auto old=*action;
 const auto mods=SDL_GetModState();
 const auto accuracy=Options::oxceShowAccuracyOnCrosshair;
 const int months=gameSave->getMonthsPassed();
 const Position at=walker->getPosition();
 auto *tile=battle->getTile(at);
 auto info=[&](){return map->getCursorInfo(map->getCursorType(),tile).text;};
 int id=90020;
 BattleItem gun(game.getMod()->getItem("STR_JET_HARPOON",true),&id);
 BattleItem ammo(game.getMod()->getItem("STR_HARPOON_POD",true),&id);
 BattleItem amp(game.getMod()->getItem("STR_MC_DISRUPTOR",true),&id);
 Options::oxceShowAccuracyOnCrosshair=2;
 gameSave->*member(Months{})=-1;
 action->actor=walker;action->weapon=&gun;action->type=BA_SNAPSHOT;action->skillRules=nullptr;
 map->setCursorType(CT_AIM);
 SDL_SetModState(KMOD_NONE);
 const auto normal=info();
 require(!normal.empty()&&normal.back()=='%'&&normal.find('\n')==std::string::npos,"#394 ordinary aim shows accuracy alone");
 SDL_SetModState(KMOD_LALT);
 require(info()==normal+"\n?-?","#394 unloaded harpoon has no damage prediction");
 require(gun.setAmmoPreMission(&ammo),"load the harpoon");
 const auto shot=info();
 const auto *damage=ammo.getRules()->getDamageType();
 const auto expected=std::to_string(damage->getRandomDamage(32,1))+"-"+std::to_string(damage->getRandomDamage(32,2))+
                     (damage->RandomType==DRT_UFO_WITH_TWO_DICE?"*":"");
 require(shot==normal+"\n"+expected,"#394 Alt uses the newly loaded ammunition and keeps accuracy");
 Options::oxceShowAccuracyOnCrosshair=0;
 require(info().empty(),"#394 crosshair information off");
 Options::oxceShowAccuracyOnCrosshair=2;

 // The projected path must draw both lines exactly once, including at the GPU's zero rotation.
 const int left=144-(at.x-at.y)*16, top=58-(at.x+at.y)*8+at.z*24;
 view->setIsoShift(0,0);view->setIsoTilt(0);view->setIsoScale(320,180,view->getWidth()/320.0);
 auto ink=[&](SDLMod held,int pass){
  SDL_SetModState(held);view->clear();view->*member(LayerPart{})=pass;
  (view->*member(CursorNumber{}))(map->getCursorType(),at,1,at.z);
  int pixels=0;
  for(int y=0;y<view->getHeight();++y)for(int x=0;x<view->getWidth();++x)pixels+=view->getPixel(x,y)!=0;
  return pixels;
 };
 for(int angle:{0,45,90,135,180,225,270,315}){
  view->setIsoOnCard(!angle);view->setIsoTurn(angle);view->setIsoCamera(left,top,at.z,at.z,at.z);
  const int base=ink(KMOD_NONE,0);
  require(base>0&&ink(KMOD_RALT,2)>base&&!ink(KMOD_LALT,1),"#394 damage on the flat pass at every camera angle");
 }
 view->*member(LayerPart{})=0;view->setIsoOnCard(false);
 action->weapon=&amp;action->type=BA_MINDCONTROL;
 map->setCursorType(CT_PSI);
 require(!ink(KMOD_NONE,0)&&ink(KMOD_RALT,2)>0,"#394 Alt shows psi odds in 3DIso");
 const int low=(int)(BattleUnit::getPsiAccuracy(BattleActionAttack::GetBeforeShoot(*action))-30.0f);
 require(info()==std::to_string(low)+"-"+std::to_string(low+55)+"%","#394 uses OXCE psi range without the target's defence");
 gameSave->*member(Months{})=0;
 auto research=std::move(gameSave->*member(Research{}));
 (gameSave->*member(Research{})).clear();
 map->setCursorType(CT_PSI);
 require(info()=="?-?","#394 unavailable research stays hidden");
 gameSave->*member(Research{})=std::move(research);
 gameSave->*member(Months{})=months;
 *action=old;
 map->setCursorType(CT_NORMAL);
 view->*member(LayerPart{})=0;

 // One unseen contact. The viewed floor determines the arrow, never the number of floors away.
 auto *camera=map->getCamera();
 const Position offset=camera->getMapOffset();
 std::unique_ptr<BattleUnit> contact(battle->createTempUnit(game.getMod()->getUnit("STR_AQUATOID_SOLDIER",true),FACTION_HOSTILE,90004));
 contact->setVisible(false);contact->setPosition(Position(at.x,at.y,1));
 auto hint=[&](){
  int result=99;
  map->forEachScannerContact([&](const Position &v,int delta){
   if(v.x==at.x*16+8&&v.y==at.y*16+8&&v.z==camera->getViewLevel()*24+21)result=delta;
  });
  return result;
 };
 // Drive the real handheld scanner. A hidden contact starts moving after
 // the initial scan, then the panel stays up into another player turn.
 {
  FirstPersonScanner scanner(&game,nullptr);
  Surface panel(scanner.size(),scanner.size());
  const Position nearby(at.x+(at.x ? -1 : 1),at.y,1);
  auto *room=battle->getTile(nearby);
  auto *occupant=room->getUnit();
  room->setUnit(contact.get());
  contact->setPosition(nearby);
  scanner.bringUp(walker,nullptr);
  const bool stationary=contact->getScannedTurn()!=battle->getTurn();
  contact.get()->*member(ScanMotion{})=5;
  scanner.draw(&panel,45,15,true);
  const bool detected=contact->getScannedTurn()==battle->getTurn()&&!contact->getVisible();
  contact->setScannedTurn(battle->getTurn()-1);
  battle->*member(ScanSide{})=FACTION_HOSTILE;
  scanner.draw(&panel,0,15);
  const bool enemySweep=contact->getScannedTurn()==battle->getTurn();
  battle->*member(ScanSide{})=FACTION_PLAYER;
  scanner.draw(&panel,0,15);
  room->setUnit(occupant);
  contact->setPosition(Position(at.x,at.y,1));
  require(stationary,"#421 stationary contact remains unmarked");
  require(detected,"#421 late unseen movement reaches Alt without revealing the unit");
  require(!enemySweep,"#421 enemy sweep cannot grant a player marker");
  require(contact->getScannedTurn()==battle->getTurn(),"#421 live panel refreshes a stale scan on the player's turn");
 }
 battle->getUnits()->push_back(contact.get());
 for(int level:{0,1,2}){
  camera->setMapOffset(Position(offset.x,offset.y,level),false);
  require(hint()==1-level,"#395 contact projected on the viewed floor with relative direction");
 }
 // Read the actual yellow pixels back from the classic map and from each projected view.
 const int floor=1; // The middle of the three test floors.
 const Position column(at.x,at.y,floor);
 const int origin=top+(floor-at.z)*24;
 camera->setMapOffset(Position(left,origin,floor),false);
 const Position anchor=column.toVoxel()+Position(8,8,21);
 Position screen;
 camera->convertVoxelToScreen(anchor,&screen);
 Surface classic(map->getWidth(),map->getHeight());
 classic.setPalette(map->getPalette());
 for(int delta:{-1,0,1}){
  contact->setPosition(column+Position(0,0,delta));
  const int shift=delta*7;
  classic.clear();
  (map->*member(DrawMap{}))(&classic);
  require(classic.getPixel(screen.x,screen.y-shift)==16,"#395 classic map paints scanner marks at the viewed floor");
  for(int angle:{0,45,90,135,180,225,270,315}){
   view->setIsoOnCard(!angle);view->setIsoTurn(angle);view->setIsoCamera(left,origin,floor,floor,floor);
   view->*member(LayerPart{})=2;
   view->clear();(view->*member(DrawCosts{}))();
   double point[3]={(double)anchor.x,(double)anchor.y,(double)anchor.z},x,y;
   require(view->isoViewOf(point,x,y)&&view->getPixel((int)std::lround(x),(int)std::lround(y)-shift*(int)std::lround(view->isoZoom()))==16,
           "#395 scanner marker stays on the contact column after rotation");
  }
 }
 view->*member(LayerPart{})=0;view->setIsoOnCard(false);
 SDL_SetModState(KMOD_NONE);
 require(hint()==99,"#395 releasing Alt hides scanner hints");
 SDL_SetModState(KMOD_LALT);
 map->setCursorType(CT_NONE);
 require(hint()==99,"#395 no hints during a hidden cursor");
 map->setCursorType(CT_NORMAL);
 contact->setScannedTurn(-1);
 require(hint()==99,"#395 unscanned contact hidden");
 contact->setScannedTurn(battle->getTurn()-1);
 require(hint()==99,"#395 previous turn's contact hidden");
 contact->setScannedTurn(battle->getTurn());
 contact->instaFalling();
 require(hint()==99,"#395 downed contact hidden");
 battle->getUnits()->pop_back();
 camera->setMapOffset(offset,false);
 SDL_SetModState(mods);
 Surface marks(48,48);
 for(int dir:{-1,0,1})HudIcons::scanner(marks,24,24,2,dir);
 require(marks.getPixel(24,6)==16&&marks.getPixel(24,24)==16&&marks.getPixel(24,42)==16,
         "#395 stacked contacts keep three separate yellow marks");
}

// Run last in the disposable battle. One known tile isolates the projected
// cost from the arrow. Use the same spot for an unconscious soldier.
static void checkTileMarkers(BattlescapeState *bs, SavedBattleGame *battle, BattleUnit *walker)
{
 auto *view=(bs->*member(Mode{}))->*member(IsoCamera{});
 const auto at=walker->getPosition();
 auto *tile=battle->getTile(at);
 auto *finder=battle->getPathfinding();
 bs->getMap()->setCursorType(CT_NONE);
 view->setIsoShift(0,0);
 view->setIsoTilt(0);
 view->setIsoScale(320,180,view->getWidth()/320.0);
 const int left=144-(at.x-at.y)*16, top=58-(at.x+at.y)*8+at.z*24;
 // The first depth-tested line must not fetch the previous GPU scene
 // over the empty depth buffer for this isolated tile.
 view->*member(PathDepthPending{})=false;
 auto &depth=view->*member(PathDepth{});
 std::fill(depth.begin(),depth.end(),1e9f);
 tile->setPreview(2);
 (finder->*member(PreviewTiles{})).assign(1,battle->getTileIndex(at));
 finder->*member(PreviewPath{})=true;
 for(int angle:{0,45,90,135,180,225,270,315}){
  view->setIsoTurn(angle);view->setIsoCamera(left,top,at.z,at.z,at.z);
  for(int ramp:{Pathfinding::green,Pathfinding::yellow,Pathfinding::red}){
   // A reachable last step and an unaffordable step can both show zero.
   tile->setTUMarker(ramp==Pathfinding::green ? 40 : 0);
   tile->setEnergyMarker(ramp==Pathfinding::green ? 60 : 0);
   tile->setMarkerColor(ramp);
   const int base=(ramp-1)*16;
   for(auto mode:{PATH_TU_ENERGY,PATH_FULL}){
    Options::battleNewPreviewPath=mode;
    view->clear();(view->*member(DrawCosts{}))();
    int x0=view->getWidth(),x1=-1;
    bool arrow=false;
    for(int y=0;y<view->getHeight();++y)for(int x=0;x<view->getWidth();++x){
     const auto pixel=view->getPixel(x,y);
     if(pixel==base+1){x0=std::min(x0,x);x1=std::max(x1,x);}
     if(pixel==base+3)arrow=true;
    }
    if(mode==PATH_FULL)require(arrow,"#386 path arrows match the label palette");
    require(x0<=x1,"#386 path costs use the classic pathfinding colour");
    require(std::abs((x0+x1)/2.0-view->getWidth()/2.0)<=2*view->isoZoom(),
            "#361 path costs centred on the same step with or without arrows");
   }
  }
 }
 finder->removePreview();
 walker->instaFalling();
 battle->createItemForTile(walker->getArmor()->getCorpseBattlescape().front(),tile,walker);
 Options::fpsDownedIcons=2;
 auto indicator=[&](int level){
  view->setIsoCamera(left,top,at.z,level,level);view->clear();(view->*member(DrawSleep{}))();
  for(int y=0;y<view->getHeight();++y)for(int x=0;x<view->getWidth();++x)
   if(view->getPixel(x,y))return true;
  return false;
 };
 for(int angle:{0,90,180,270}){
  view->setIsoTurn(angle);
  require(indicator(at.z)&&!indicator(at.z ? at.z-1 : 1),"#360 sleep indicator stays on the body level");
 }
}

// Run after the battle checks. Use only the disposable profile, including for the save/reload.
static void checkGameplayPresets()
{
 using namespace Options;
 for(const auto &option:getOptionInfo())
  if(option.id().compare(0,3,"fps")==0)option.reset();
 settleOptions();
 require(fpsPreset==1 && fpsKillFeed,"new profile uses Extended+ with kill feed");
 const int current=fpsPresetTables;
 auto check=[](int preset){
  const bool tactical=preset==2 || preset==3;
  require(fpsPreset==preset && fpsKillFeed==(preset>=1),"preset name and kill feed");
  require(fpsHaze==(preset>=2?2:0) && fpsCrosshairDamage==(preset>=2),"preset haze and damage");
  require(!tactical || (fpsCrosshairInfo && fpsCrosshairCosts),"TACTICUS and XMbl use full shot info");
  require(fpsMinimap==(tactical?1:0) && fpsSoldierReadiness==tactical,"preset minimap and readiness");
  require(fpsIsoFlashlight==(preset==3?2:0) && fpsObstacleFlash==(preset==3),"XMbl cursor light and obstacle flash");
 };
 for(int preset=0;preset<presetCount(PRESET_GAMEPLAY);++preset){
  fpsCrosshairInfo=fpsCrosshairCosts=false;
  fpsMinimap=3;fpsIsoFlashlight=1;fpsFlashlightReach=0;
  choosePreset(PRESET_GAMEPLAY,preset);
  settlePresets();check(preset);
  require(fpsFlashlightReach==(preset==3?1:0),"XMbl retains first-person Far light");

  // Recreate the previous named preset with the old defaults for unlisted settings.
  fpsPresetTables=5;fpsKillFeed=false;fpsMinimap=fpsIsoFlashlight=0;
  fpsSoldierReadiness=fpsObstacleFlash=false;fpsCrosshairInfo=fpsCrosshairCosts=true;
  if(preset==2){fpsHaze=0;fpsCrosshairDamage=false;}
  settlePresets();check(preset);
  require(fpsPresetTables==current,"previous preset upgraded once");
 }
 choosePreset(PRESET_GAMEPLAY,3);
 fpsPresetTables=5;fpsMinimap=3;fpsIsoFlashlight=1;fpsKillFeed=false;
 settlePresets();
 require(fpsPreset==presetCount(PRESET_GAMEPLAY) && fpsMinimap==3 && fpsIsoFlashlight==1,
         "preset migration preserves a larger map and soldier lamp");
 fpsKillFeed=false;presetSwitchChanged("fpsKillFeed");
 require(Options::save(false,"preset-test"),"save custom preset");
 choosePreset(PRESET_GAMEPLAY,2);
 require(Options::load("preset-test"),"reload custom preset");
 settlePresets();
 require(!fpsKillFeed && fpsMinimap==3 && fpsIsoFlashlight==1,"custom preset survives restart");
 choosePreset(PRESET_GAMEPLAY,3);check(3);
 choosePreset(PRESET_GAMEPLAY,presetCount(PRESET_GAMEPLAY));
 require(!fpsKillFeed && fpsMinimap==3 && fpsIsoFlashlight==1,"custom preset survives cycling");
}

// No frame runs after the final pop in this test. Count the maps' owned
// surfaces so shutdown must release both maps even when their workers are idle.
struct MapLifetimeProbe final : Surface {
 int &released;
 explicit MapLifetimeProbe(int &count) : Surface(1,1), released(count) {}
 ~MapLifetimeProbe() override { ++released; }
};

static void checkController(int &releasedMaps) {
 Options::displayWidth=1280;Options::displayHeight=800;Options::baseXResolution=640;Options::baseYResolution=400;
 Options::useOpenGL=Options::fullscreen=false;Options::fpsTrueColor=false;Options::mute=true;Options::oxceRawScreenShots=false;
 Game game("Controller validation");State::setGamePtr(&game);Options::updateMods();game.loadMods();game.loadLanguages();
 auto *state=new TestState;game.setState(state);state->init();game.*member(Init{})=true;
 auto top=[&](){return (game.*member(States{})).back();};
 auto initTop=[&](){top()->init();game.*member(Init{})=true;};
 auto tick=[&](){SDL_PumpEvents();controllerFrame(&game,top());SDL_Delay(8);};
 // Disk I/O can accumulate more than one batch of clicks. A quit or
 // resize interleaved with those clicks must still reach Game::run().
 SDL_Event queued = {};
 auto pushEvent=[&](Uint8 type){
  queued.type=type;
  if(SDL_PushEvent(&queued)!=0)throw std::runtime_error(SDL_GetError());
 };
 Game::discardQueuedInput();
 pushEvent(SDL_KEYDOWN);
 pushEvent(SDL_VIDEORESIZE);
 for(int i=0;i<20;++i)pushEvent(SDL_MOUSEBUTTONDOWN);
 pushEvent(SDL_QUIT);
 pushEvent(SDL_KEYUP);
 Game::discardQueuedInput();
 SDL_Event pending[3];
 const int count=SDL_PeepEvents(pending,3,SDL_GETEVENT,
     SDL_KEYEVENTMASK|SDL_MOUSEEVENTMASK|SDL_VIDEORESIZEMASK|SDL_QUITMASK);
 require(count==2&&pending[0].type==SDL_VIDEORESIZE&&pending[1].type==SDL_QUIT,
         "disk input cleanup preserves resize and quit in order");
 std::cout<<"FOCUS "<<(int)SDL_GetAppState()<<std::endl;
 require((SDL_GetAppState()&SDL_APPINPUTFOCUS)!=0,"dummy engine has input focus");
 void *lib=SDL_LoadObject("@rpath/libSDL2-2.0.0.dylib");require(lib,"SDL2 bridge library");
 auto init=(int(*)(Uint32))SDL_LoadFunction(lib,"SDL_InitSubSystem");init(0x2000);
 auto attach=(int(*)(int,int,int,int))SDL_LoadFunction(lib,"SDL_JoystickAttachVirtual");
 auto detach=(int(*)(int))SDL_LoadFunction(lib,"SDL_JoystickDetachVirtual");
 auto open=(void*(*)(int))SDL_LoadFunction(lib,"SDL_JoystickOpen");
 auto close=(void(*)(void*))SDL_LoadFunction(lib,"SDL_JoystickClose");
 auto axis=(int(*)(void*,int,Sint16))SDL_LoadFunction(lib,"SDL_JoystickSetVirtualAxis");
 auto button=(int(*)(void*,int,Uint8))SDL_LoadFunction(lib,"SDL_JoystickSetVirtualButton");
 auto mapped=(int(*)(int))SDL_LoadFunction(lib,"SDL_IsGameController");
 int device=attach(1,6,15,0);require(device>=0&&mapped(device),"virtual mapped Xbox-position gamepad");void *joy=open(device);
 axis(joy,4,-32768);axis(joy,5,-32768);tick();tick();
 bool ready=false;
 require(!controllerVideoSkip(&game,ready)&&ready,"intro arms on a neutral pad");
 button(joy,PadStart,1);SDL_PumpEvents();
 require(controllerVideoSkip(&game,ready)&&!controllerVideoSkip(&game,ready),"Menu skips intro only once");
 button(joy,PadStart,0);tick();tick();
 button(joy,PadA,1);tick();require(state->clicks==1,"A sends one click");tick();require(state->clicks==1,"held A does not repeat clicks");button(joy,PadA,0);tick();
 state->capture=true;axis(joy,0,24000);tick();require(controllerAxis(0)==0,"mode transition suppresses held stick");axis(joy,0,0);tick();axis(joy,0,24000);tick();require(controllerAxis(0)>.5,"left stick supplies analog movement");
 SDL_Event lost={};lost.type=SDL_ACTIVEEVENT;lost.active.state=SDL_APPINPUTFOCUS;lost.active.gain=0;controllerPhysicalEvent(lost,top());require(controllerAxis(0)==0,"focus-loss event clears input even while game is paused");tick();require(controllerAxis(0)==0,"returning focus waits for a neutral pad");axis(joy,0,0);tick();axis(joy,0,24000);tick();
 Options::fpsController=false;tick();require(controllerAxis(0)==0,"disabling gamepads clears movement");Options::fpsController=true;tick();require(controllerAxis(0)==0,"reenabling waits for neutral");axis(joy,0,0);tick();
 state->capture=false;tick();tick();state->field->setFocus(true);state->field->setHidden(true);require(!state->getFocusedTextEdit(),"hidden text field cannot open keyboard");state->field->setHidden(false);button(joy,PadA,1);tick();
 auto keyboard=dynamic_cast<ControllerKeyboardState*>(top());require(keyboard,"focused text opens controller keyboard");initTop();button(joy,PadA,0);tick();tick();
 game.getScreen()->clear();keyboard->blit();game.getScreen()->flip();game.getScreen()->screenshot("keyboard.png");
 auto pressPad=[&](int b){button(joy,b,1);tick();button(joy,b,0);tick();};
 pressPad(PadDown);require(keyboard->*member(Selected{})==10,"D-pad selects next keyboard row");pressPad(PadY);pressPad(PadA);require((keyboard->*member(Edit{}))->getText()=="AquanautQ","Shift types an uppercase letter");pressPad(PadX);require((keyboard->*member(Edit{}))->getText()=="Aquanaut","erase removes draft character");pressPad(PadY);pressPad(PadUp);
 button(joy,PadA,1);tick();button(joy,PadA,0);tick();require((keyboard->*member(Edit{}))->getText()=="Aquanaut1","keyboard inserts selected character");
 button(joy,PadStart,1);tick();require(top()==state&&state->field->getText()=="Aquanaut1"&&state->changes==1&&state->entered==1&&state->returned==1,"Done applies once through the field callback");initTop();button(joy,PadStart,0);tick();tick();
 state->field->setFocus(true);button(joy,PadA,1);tick();keyboard=dynamic_cast<ControllerKeyboardState*>(top());require(keyboard,"keyboard can reopen");initTop();button(joy,PadA,0);tick();tick();
 (keyboard->*member(Edit{}))->setText("Discard this");button(joy,PadB,1);tick();require(top()==state&&state->field->getText()=="Aquanaut1","Cancel preserves original text");initTop();button(joy,PadB,0);tick();tick();
 state->field->setConstraint(TEC_NUMERIC_POSITIVE);require(!state->field->acceptControllerText("-8",false),"numeric constraints reject signs");require(state->field->acceptControllerText("123",false),"numeric constraints accept digits");require(!state->field->acceptControllerText(std::string(300,'1'),false),"field width rejects oversized draft");
 state->field->setConstraint(TEC_NONE);require(state->field->acceptControllerText("Caf\xc3\xa9",false),"existing Unicode field input preserved");
 state->capture=true;tick();tick();axis(joy,1,-22000);tick();require(controllerAxis(1)<-.4,"forward analog movement");
 // A second pad can already be present when the playing pad disconnects.
 int second=attach(1,6,15,0);require(second>device&&mapped(second),"second virtual gamepad");
 void *replacement=open(second);require(replacement,"open replacement pad");
 axis(replacement,4,-32768);axis(replacement,5,-32768);axis(replacement,1,24000);
 detach(device);tick();require(controllerAxis(1)==0,"hot-unplug immediately clears movement");close(joy);
 tick();require(controllerAxis(1)==0,"replacement must return to neutral before taking control");
 axis(replacement,1,0);tick();axis(replacement,1,24000);tick();require(controllerAxis(1)>.5,"replacement resumes after neutral");
 detach(second-1);tick();close(replacement);require(controllerAxis(1)==0,"last unplug clears movement");
 double x=.1,y=.1;controllerDeadzone(x,y,.18);require(x==0&&y==0,"radial deadzone stops drift");x=y=1;controllerDeadzone(x,y,.18);require(std::abs(std::sqrt(x*x+y*y)-1)<1e-9,"diagonal speed normalized");
 closeControllers();
 // An actual loaded TFTD battle checks the input hooks beyond the generic screen.
 Options::fpsStartInFirstPerson=false;Options::fpsIso=true;Options::fpsIsoArt=0;Options::fpsIsoEffects=true;Options::fpsIsoResolution=1;Options::fpsIsoFlight=0;
 Options::fpsRenderer=1;Options::fpsTrueColor=true;Options::fpsCommandFeed=false;Options::fpsMapCamera=0;
 auto *saved=new SavedGame;game.setSavedGame(saved);saved->load("test1.sav",game.getMod(),game.getLanguage());
 auto *battle=saved->getSavedBattle();battle->loadMapResources(game.getMod());
 // The dummy mouse starts at (0,0). Isolate movement caused by the camera.
 const auto edges=Options::battleEdgeScroll;
 Options::battleEdgeScroll=SCROLL_NONE;
 auto *bs=new BattlescapeState;game.setState(bs);battle->setBattleState(bs);initTop();
 // The test runner uses a disposable profile. Exercise a real rotated save,
 // including input arriving before the status frame and during the write.
 {
  const auto name=saved->getName();
  const bool autosave=Options::autosave;
  const auto slots=Options::autosaveSlots, frequency=Options::autosaveFrequency;
  const auto menuKey=Options::keyBattleOptions;
  Options::autosave=true;
  Options::autosaveSlots=2;
  Options::autosaveFrequency=0; // A malformed config must not divide by zero.
  Options::keyBattleOptions=SDLK_F7;
  for(bool duringWrite : {false,true}){
   bs->autosave(1);
   initTop();
   auto *saving=dynamic_cast<SaveGameState*>(top());
   require(saving,"turn start opens autosave");
   initTop();
   saving->think();
   require(top()==saving,"autosave waits for the status frame");
   SDL_Event event={};
   event.type=SDL_KEYDOWN;
   event.key.keysym.sym=Options::keyBattleOptions;
   Action press(&event,1,1,0,0);
   if(!duringWrite)saving->handle(&press);
   saving->blit();
   if(duringWrite)require(SDL_PushEvent(&event)==0,"queue menu key during autosave");
   saving->think();
   require(top()==bs,"autosave finishes after one drawn frame");
   const std::string slot=Options::getMasterUserFolder()+"_1"+SavedGame::AUTOSAVE_BATTLESCAPE;
   require(CrossPlatform::fileExists(slot)&&!CrossPlatform::fileExists(slot+".bak"),"publish rotated slot");
   initTop();
   for(int i=0;i<5&&top()==bs;++i)bs->think();
   auto *pause=dynamic_cast<PauseState*>(top());
   require(pause,"menu key survives autosave");
   initTop();
   require((pause->*member(PauseWindow{}))->*member(PopupStep{})==1.0,"battle pause is open immediately");
   pause->btnSaveClick(nullptr);
   initTop();
   auto *list=dynamic_cast<ListSaveState*>(top());
   require(list&&(list->*member(SaveWindow{}))->*member(PopupStep{})==1.0,"save list is open immediately");
   game.popState();game.popState();initTop();bs->think();
   require(top()==bs,"menu request is consumed once");
  }
  Options::keyBattleOptions=menuKey;
  Options::autosave=autosave;
  Options::autosaveSlots=slots;
  Options::autosaveFrequency=frequency;
  saved->setName(name);
 }
 checkFocusAndBars(bs,battle->getSelectedUnit()->getPosition());
 Options::battleEdgeScroll=edges;
 auto *mode=bs->*member(Mode{});
 checkAkimbo(bs,battle,game.getMod());
 Options::fpsMapCamera=1;bs->think();
 const int small=(mode->*member(MapCam{}))->getWidth();
 Options::fpsMapCamera=4;bs->think();
 auto *mini=mode->*member(MapCam{});
 auto *card=mode->*member(CardView{});
 require(mini->getVisible() && mini->getWidth()<small && mini->getWidth()<=card->getWidth()
    && mini->getHeight()<=card->getHeight(),"#423 Mini fits the card and is smaller than Small");
 (mode->*member(ToggleCam{}))();bs->think();
 require(!mini->getVisible(),"#423 Mini hides");
 (mode->*member(ToggleCam{}))();bs->think();
 require(Options::fpsMapCamera==4 && mini->getVisible(),"#423 Mini restores at the same size");
 Options::fpsMapCamera=0;bs->think();
 checkScannerClick(mode,battle->getSelectedUnit());
 device=attach(1,6,15,0);joy=open(device);axis(joy,4,-32768);axis(joy,5,-32768);
 tick();tick();bs->think();auto selectedUnit=battle->getSelectedUnit();button(joy,PadLB,1);tick();bs->think();require(battle->getSelectedUnit()!=selectedUnit,"left shoulder selects previous soldier without a keyboard binding");button(joy,PadLB,0);tick();bs->think();const double oldTurn=mode->*member(Turn{});button(joy,PadLeft,1);tick();bs->think();
 require(mode->*member(Turn{})==oldTurn+90,"3DIso D-pad matches left HUD arrow");button(joy,PadLeft,0);tick();bs->think();
 button(joy,PadBack,1);tick();bs->think();require(mode->isActive(),"Back switches actual battle into first person");button(joy,PadBack,0);tick();tick();
 checkBleedingBar(bs,battle->getSelectedUnit());
 button(joy,PadR3,1);tick();bs->think();require(!bs->wantsMouseCapture(),"R3 releases first-person pointer");button(joy,PadR3,0);tick();tick();
 checkScannerClick(mode,battle->getSelectedUnit());
 button(joy,PadR3,1);tick();bs->think();require(bs->wantsMouseCapture(),"R3 restores first-person look");button(joy,PadR3,0);tick();tick();
 button(joy,PadBack,1);tick();bs->think();require(!mode->isActive(),"Back returns to Display-resolution 3DIso");button(joy,PadBack,0);tick();tick();
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("controller-3diso.png");
 // Whole intervals belong to one sample, even across a tick wrap or a late frame.
 {
  FpsCounter sample(15,5,0,0);
  Uint32 now=0xfffffff0u;
  sample.addFrame(now);
  for(int i=0;i<10;++i)sample.addFrame(now+=20);
  sample.addFrame(now+=75);
  require(sample.*member(FpsMs{})==25 && sample.*member(PeakMs{})==75,"F7 peak and mean include the late frame across tick wrap");
  for(int i=0;i<100;++i)sample.addFrame(now+=10);
  require(sample.*member(FpsMs{})==10 && sample.*member(PeakMs{})==10,"F7 peak resets each sample");
  sample.resetSample();
  sample.addFrame(now+=60000);
  for(int i=0;i<50;++i)sample.addFrame(now+=20);
  require(sample.*member(PeakMs{})==20,"F7 excludes suspended windows");
 }
 // The compact counter remains the first press, even with a rebound FPS key.
 auto *counter=game.getFpsCounter();
 auto fpsKey=[&](){
  SDL_Event event{};event.type=SDL_KEYDOWN;event.key.keysym.sym=Options::keyFps;
  Action action(&event,1,1,0,0);counter->handle(&action);
 };
 const bool oldCounter=Options::fpsCounter;
 counter->setVisible(false);
 fpsKey();require(counter->getVisible()&&!counter->detailed(),"compact counter");
 fpsKey();require(counter->detailed(),"detailed performance line");
 counter->addFrame();
 require(counter->*member(FpsMs{})==0,"loading time excluded from first sample");
 const Uint32 warm=SDL_GetTicks();
 do {
  game.getScreen()->clear();bs->blit();counter->blit(game.getScreen()->getSurface());
  game.getScreen()->flip();counter->addFrame();
 } while(counter->*member(FpsMs{})==0 && SDL_GetTicks()-warm<1500);
 game.getScreen()->clear();bs->blit();counter->blit(game.getScreen()->getSurface());
 game.getScreen()->flip();game.getScreen()->screenshot("performance-panel.png");
 const auto &line=counter->*member(FpsLine{});
 require(counter->*member(FpsMs{})>0 && line.getX()<5 && line.getY()<20 && line.getHeight()<=7 &&
         line.getPixel(0,5)==0 && line.getPixel(line.getWidth()-1,0)==0,"measured FPS in one transparent upper-left line");
 fpsKey();require(!counter->getVisible()&&!Options::fpsCounter,"performance panel off");
 counter->setVisible(oldCounter);Options::fpsCounter=oldCounter;
 // Use the real options page and send down/up in the same frame.
 // Even a legacy profile that disabled gravity keeps its actual damage preference.
 const bool oldDamage=Options::fpsFallDamage;
 Options::fpsFalling=Options::fpsFallWhenFlightStops=false;
 auto *settings=new OptionsFirstPersonState(OPT_BATTLESCAPE);
 game.pushState(settings);initTop();
 auto *list=settings->*member(SettingsList{});
 auto mouse=[&](int x,int y,Uint8 type,Uint8 btn=SDL_BUTTON_LEFT){
  SDL_Event event={};event.type=type;event.button.x=x;event.button.y=y;event.button.button=btn;
  if(type==SDL_MOUSEMOTION){event.motion.x=x;event.motion.y=y;}
  Action action(&event,1,1,0,0);settings->handle(&action);
 };
 auto tap=[&](int x,int y,Uint8 btn=SDL_BUTTON_LEFT){
  mouse(x,y,SDL_MOUSEMOTION);mouse(x,y,SDL_MOUSEBUTTONDOWN,btn);mouse(x,y,SDL_MOUSEBUTTONUP,btn);
 };
 require(Options::fpsFalling && Options::fpsFallWhenFlightStops && Options::fpsFallDamage==oldDamage,
         "legacy falling switches settled without changing damage");
 auto findRow=[&](const std::string &name){
  for(int r=0;r<=list->getLastRowIndex();++r)if(list->getCellText(r,0)==name)return r;
  return -1;
 };
 auto tapOption=[&](const char *name,Uint8 button=SDL_BUTTON_LEFT){
  const int r=findRow(name);require(r>=0,name);
  int line=0;for(int i=0;i<r;++i)line+=list->getNumTextLines(i);
  if(line<(int)list->getScroll()||line>=(int)(list->getScroll()+list->getVisibleRows()))
   list->scrollTo(std::max(0,line-3));
  tap(list->getX()+16,list->getY()+(line-list->getScroll())*8+3,button);
  require(list->getNumTextLines(r)==1,"setting fits in a single row");
  const auto tip=(settings->*member(SettingsTip{}))->getText();
  require(!tip.empty() && tip.find("STR_")!=0 && tip.find("...")==std::string::npos,"setting tooltip is translated and fits");
  return list->getCellText(r,1);
 };
 const auto oldEdge=Options::battleEdgeScroll;
 Options::battleEdgeScroll=SCROLL_AUTO;
 require(tapOption("Edge Scroll")=="Disabled" && Options::battleEdgeScroll==SCROLL_NONE && list->getScroll()==0,
         "edge scroll uses the Battlescape setting on the first page");
 require(tapOption("Edge Scroll")=="Trigger" && Options::battleEdgeScroll==SCROLL_TRIGGER,"trigger scrolling");
 require(tapOption("Edge Scroll")=="Auto" && Options::battleEdgeScroll==SCROLL_AUTO,"auto scrolling");
 Options::battleEdgeScroll=oldEdge;
 int row=0,lines=0;
 while(row<=list->getLastRowIndex() && list->getCellText(row,0)!="Soldier readiness")
  lines+=list->getNumTextLines(row++);
 require(row<=list->getLastRowIndex() && lines<(int)list->getVisibleRows(),"readiness visible on first settings page");
 require(row>=2 && list->getCellText(row-2,0)=="Controller support" && list->getCellText(row-1,0)=="Deck button hints",
         "Deck hints next to controller support on first page");
 Options::fpsControllerHints=true;
 const int hintsY=list->getY()+(lines-list->getNumTextLines(row-1))*8+3;
 tap(list->getX()+16,hintsY);
 require(!Options::fpsControllerHints && Options::fpsController,"hide Deck hints without disabling controller");
 tap(list->getX()+16,hintsY);
 require(Options::fpsControllerHints,"Deck hints can be restored");
 Options::fpsSoldierReadiness=false;
 tap(list->getX()+16,list->getY()+lines*8+3);
 require(Options::fpsSoldierReadiness,"readiness can be toggled on");
 tap(list->getX()+16,list->getY()+lines*8+3);
 require(!Options::fpsSoldierReadiness,"readiness can be toggled off");
 tap(list->getX()+16,list->getY()+lines*8+3);
 game.getScreen()->clear();settings->blit();game.getScreen()->flip();game.getScreen()->screenshot("readiness-settings.png");
 auto *advanced=settings->*member(AdvancedTab{});
 tap(advanced->getX()+6,advanced->getY()+6);
 const int arrowX=list->getX()+list->getWidth()+10,up=list->getY()+7,down=list->getY()+list->getHeight()-7;
 tap(arrowX,down);require(list->getScroll()==1,"instant down arrow advances one row");
 tap(arrowX,up);require(list->getScroll()==0,"instant up arrow goes back one row");
 mouse(arrowX,down,SDL_MOUSEBUTTONDOWN);
 SDL_Delay(325);list->think();mouse(arrowX,down,SDL_MOUSEBUTTONUP);
 const auto repeated=list->getScroll();
 SDL_Delay(65);list->think();
 require(repeated>1 && list->getScroll()==repeated,"scroll repeats on hold and stops on release");
 tap(arrowX,down,SDL_BUTTON_RIGHT);require(list->getScroll()>repeated,"right click jumps to end");
 tap(arrowX,up,SDL_BUTTON_RIGHT);require(list->getScroll()==0,"right click returns to top");
 // An older add-on lost both labels and both descriptions after an upgrade.
 for(auto name:{"Incoming fire indicator","Near-miss indicator"})
 {
  tapOption(name);
  tapOption(name); // Restore the original switch.
 }
 Options::fpsMapCamera=0;
 for(auto name:{"Mini","Small","Medium","Large","Off"})
  require(tapOption("Map camera")==name,"#423 ascending map camera sizes");
 require(tapOption("Map camera",SDL_BUTTON_RIGHT)=="Large" && Options::fpsMapCamera==3,"#423 saved Large value");
 Options::fpsMapCamera=1;
 require(tapOption("Map camera",SDL_BUTTON_RIGHT)=="Mini" && Options::fpsMapCamera==4,"#423 reverse to Mini");
 require(tapOption("Map camera",SDL_BUTTON_RIGHT)=="Off","#423 reverse to Off");
 Options::fpsMinimap=Options::fpsMinimapStyle=Options::fpsMinimapOrientation=0;Options::fpsMinimapTrail=true;
 for(const char *label:{"Falling","Fall when flight stops","Akimbo volley","Blood in water","Blood on the lens","Edge Scroll"})
  require(findRow(label)<0,"no redundant advanced option");
 tapOption("Fall damage");tapOption("Fall damage");
 require(Options::fpsFallDamage==oldDamage,"fall damage remains editable");
 const bool emptyCursor=Options::fpsIsoEmptyCursor;
 tapOption("3DIso empty space cursor");
 require(Options::fpsIsoEmptyCursor!=emptyCursor,"empty cursor switches independently");
 tapOption("3DIso empty space cursor");
 require(Options::fpsIsoEmptyCursor==emptyCursor,"empty cursor setting restored");
 Options::fpsAkimbo=0;
 for(const char *choice:{"1H","Full","1H volley","Full volley","Off"}){
  require(tapOption("Akimbo")==choice,choice);
  const std::string label=choice;
  require(Options::fpsAkimboRealistic==(label.find("1H")==0) && Options::fpsDualWield==(label.find("Full")==0) &&
          Options::fpsAkimboVolley==(label.find("volley")!=std::string::npos),"Akimbo updates live guns and volley");
 }
 require(tapOption("Akimbo",SDL_BUTTON_RIGHT)=="Full volley" && tapOption("Akimbo")=="Off","Akimbo wraps both ways");
 Options::fpsObliterationGore=Options::fpsUnderwaterBlood=Options::fpsObliterationLens=true;
 for(const char *choice:{"Off","Basic","+Water","+Lens","All"}){
  require(tapOption("Gore")==choice,choice);
  const std::string label=choice;
  require(Options::fpsObliterationGore==(label!="Off") && Options::fpsUnderwaterBlood==(label=="+Water"||label=="All") &&
          Options::fpsObliterationLens==(label=="+Lens"||label=="All"),"Gore selects each overlay independently");
 }
 for(const char *label:{"Minimap size","Minimap style","Minimap orientation","Minimap trail"})tapOption(label);
 require(Options::fpsMinimap==1 && Options::fpsMinimapStyle==1 && Options::fpsMinimapOrientation==1 && !Options::fpsMinimapTrail,
         "minimap size, projection, orientation and trail editable");
 game.getScreen()->clear();settings->blit();game.getScreen()->flip();game.getScreen()->screenshot("minimap-settings.png");
 Options::fpsMinimap=Options::fpsMinimapStyle=Options::fpsMinimapOrientation=0;Options::fpsMinimapTrail=true;
 game.popState();initTop();bs->think();

 // The front ranks of a packed transport can have no legal first step.
 auto *originalUnit=battle->getSelectedUnit();
 auto *walker=originalUnit;
 MovementReach reach;
 for(auto *candidate:*battle->getUnits()){
  if(!candidate->getTile() || candidate->getFaction()!=FACTION_PLAYER || candidate->isOut())continue;
  battle->setSelectedUnit(candidate);
  const auto pos=candidate->getPosition();
  reach.update(battle,pos.z,true);
  if(reach.cost(pos.x,pos.y)!=0)continue;
  if(battle->getPathfinding()->findReachable(candidate,BattleActionCost{}).size()>1){walker=candidate;break;}
  require(reach.at(pos.x,pos.y)!=MovementReach::Outside,"blocked soldier retains own tile");
 }
 battle->setSelectedUnit(walker);
 bs->getMap()->getCamera()->setViewLevel(walker->getPosition().z);
 bs->think();
 reach.update(battle,0,false);
 const auto oldReserve=battle->getTUReserved();
 const bool oldKneel=battle->getKneelReserved();
 battle->setTUReserved(BA_SNAPSHOT);battle->setKneelReserved(true);
 const Position start=walker->getPosition();
 require(reach.update(battle,start.z,true) && reach.cost(start.x,start.y)==0,"walking preview starts at zero TU");
 require(!reach.update(battle,start.z,true),"static preview reuses pathfinding result");
 auto reserve=battle->getBattleGame()->playerReserve(walker);
 require(reach.reserve()>=reserve.Time,"preview includes engine reserve");
 BattleActionCost walking;
 walking.Time=walker->isKneeled()?walker->getKneelUpCost():0;
 std::vector<int> costs;
 auto path=battle->getPathfinding()->findReachable(walker,walking,&costs);
 int seen=0,best=0,displayLevel=start.z;
 for(int floor=0;floor<battle->getMapSizeZ();++floor){
  if(floor!=reach.level())require(reach.update(battle,floor,true),"floor change invalidates walking preview");
  int count=0;
  for(size_t i=0;i<path.size();++i){
   const auto pos=battle->getTileCoords(path[i]);
   if(pos.z!=floor || pos==start)continue;
   if(!battle->getTile(pos)->isDiscovered(O_FLOOR)){
    if(reach.at(pos.x,pos.y)!=MovementReach::Outside)throw std::runtime_error("unexplored tile shown");
    continue;
   }
   const int price=costs[i]+walking.Time;
   if(reach.cost(pos.x,pos.y)!=price)throw std::runtime_error("preview differs from walking cost");
   if(reserve.Energy==0 && (reach.at(pos.x,pos.y)==MovementReach::Ready)!=(walker->getTimeUnits()-price>=reach.reserve()))
    throw std::runtime_error("reserve boundary disagrees with engine");
   ++count;
  }
  if(count>best){best=count;displayLevel=floor;}
  seen+=count;
 }
 std::cout<<"Walkable "<<seen<<" explored destinations of "<<path.size()<<" path nodes"<<std::endl;
 require(seen>0,"discovered tiles agree with engine costs and reserve");
 const auto oldTU=walker->getTimeUnits();
 // Use the ordinary map action on an explored step. Previewing and cancelling
 // must leave the soldier still and the next controller test free to act.
 auto *battleGame=bs->getBattleGame();
 auto *finder=battle->getPathfinding();
 const auto oldPreview=Options::battleNewPreviewPath;
 const bool oldClip=Options::fpsDoomIdclip;
 Options::fpsDoomIdclip=false;
 Options::battleNewPreviewPath=PATH_TU_ENERGY;
 for(int index:path){
  const auto pos=battle->getTileCoords(index);
  auto *tile=battle->getTile(pos);
  if(pos==start || !tile->isDiscovered(O_FLOOR) || tile->getUnit())continue;
  battleGame->primaryAction(pos);
  if(finder->isPathPreviewed())break;
  require(!battleGame->isBusy(),"no unconfirmed walk");
 }
 require(finder->isPathPreviewed()&&!battleGame->isBusy()&&walker->getPosition()==start&&walker->getTimeUnits()==oldTU,
         "first click only previews a walk");
 int marked=0;
 for(int index:path){
  auto *tile=battle->getTile(index);
  if(tile->getPreview()!=-1&&tile->getTUMarker()>=0&&tile->getEnergyMarker()>=0)++marked;
 }
 require(marked>0,"both TU and energy are available without arrows");
 auto route=finder->copyPath();
 std::reverse(route.begin(),route.end());
 auto painted=[&](){
  std::vector<int> tiles;
  for(int i=0;i<battle->getMapSizeXYZ();++i)
   if(battle->getTile(i)->getPreview()!=-1)tiles.push_back(i);
  return tiles;
 };
 // Use a real path and reprice it with exactly enough and then one
 // point too little. Both read zero, but only the latter is unreachable.
 const auto oldEnergy=walker->getEnergy();
 auto *endTile=battle->getTile(start);
 for(int index:finder->getPreviewTiles())
  if(battle->getTile(index)->getPreview()==10)endTile=battle->getTile(index);
 const int needTU=oldTU-endTile->getTUMarker(),needEnergy=oldEnergy-endTile->getEnergyMarker();
 require(needTU>0 && needEnergy>0 && endTile->getPreview()==10,"#386 priced walking destination");
 walker->setTimeUnits(needTU);walker->*member(TestEnergy{})=needEnergy;
 finder->refreshPath();
 require(endTile->getTUMarker()==0 && endTile->getEnergyMarker()==0 && endTile->getMarkerColor()!=Pathfinding::red,
         "#386 exact budget is affordable");
 walker->setTimeUnits(needTU-1);finder->refreshPath();
 require(endTile->getMarkerColor()==Pathfinding::red,"#386 insufficient TU");
 walker->setTimeUnits(oldTU);walker->*member(TestEnergy{})=needEnergy-1;finder->refreshPath();
 require(endTile->getMarkerColor()==Pathfinding::red,"#386 insufficient energy");
 walker->*member(TestEnergy{})=oldEnergy;finder->refreshPath();
 const auto footprint=painted();
 require(!footprint.empty()&&footprint==finder->getPreviewTiles(),"preview index matches actual tiles in map order");
 finder->refreshPath();
 require(painted()==footprint&&finder->getPreviewTiles()==footprint,"refresh does not duplicate steps");
 require(!finder->previewPath(),"same route can still be confirmed");
 require(battleGame->cancelCurrentAction()&&!finder->isPathPreviewed(),"right click cancels the preview");
 require(painted().empty()&&finder->getPreviewTiles().empty(),"ordinary cancel clears marks and index");
 finder->setPath(walker,route);
 require(finder->previewPath()&&painted()==footprint,"route can be previewed again");
 // A failed search or an interrupted walk can clear the working path
 // before the map gets the cancel event.
 finder->abortPath();
 require(battleGame->cancelCurrentAction()&&!finder->isPathPreviewed()&&painted().empty(),"cancel survives a discarded route");
 for(int i:footprint){
  auto *tile=battle->getTile(i);
  if(tile->getTUMarker()!=-1 || tile->getEnergyMarker()!=-1 || tile->getMarkerColor()!=0)
   throw std::runtime_error("cancel left costs behind");
 }
 auto partial=route;
 partial.push_back(10); // endpoint marker, never a valid movement direction
 const auto previewReserve=battleGame->getReservedAction();
 finder->setPath(walker,partial);
 finder->previewPath();
 require(!finder->isPathPreviewed()&&painted().empty()&&finder->getPreviewTiles().empty()
         &&battleGame->getReservedAction()==previewReserve&&walker->getTimeUnits()==oldTU&&walker->getPosition()==start,
         "invalid step removes partial preview and restores the reserve");
 finder->abortPath();
 Options::battleNewPreviewPath=oldPreview;
 Options::fpsDoomIdclip=oldClip;
 const auto previousMods=SDL_GetModState();
 auto *iso=mode->*member(IsoCamera{});
 SDL_SetModState(KMOD_RALT);bs->think();
 require(iso && iso->*member(ShowFacing{}),"3DIso shows facing with either Alt");
 iso->invalidate();bs->blit();
 require(!(iso->*member(FacingSpots{})).empty(),"Alt collects visible units for the facing overlay");
 // Use this soldier's actual LOFT outline. A slab may hide the first
 // voxel of the column, but never changes the upper limit of a hit.
 auto &steps=iso->*member(Steps{});
 const double feet[3]={8,8,0};
 const float first=walker->getFloatHeight()+1.0f;
 for(double surface:{0.0,2.0}){
  const size_t startLine=steps.size();
  (iso->*member(BoxLines{}))(walker,feet,surface,1.0f);
  float low=1000,high=-1000;
  for(size_t i=startLine;i<steps.size();++i){
   low=std::min(low,steps[i].from[2]);high=std::max(high,steps[i].to[2]);
  }
  steps.resize(startLine);
  require(low==std::max(first,(float)surface) && high==first+walker->getHeight(),
          "hitbox clears the floor and keeps its true upper edge");
 }
 SDL_SetModState((SDLMod)(KMOD_LALT|KMOD_LCTRL));bs->think();
 require(!(iso->*member(ShowFacing{})),"Ctrl+Alt suppresses facing as on the classic map");
 SDL_SetModState(previousMods);bs->think();
 require(!(iso->*member(ShowFacing{})),"releasing Alt clears facing");
 const bool crouched=walker->isKneeled();
 walker->kneel(true);walker->setTimeUnits(1);
 require(reach.update(battle,start.z,true) && reach.cost(start.x,start.y)==0 && reach.edges().size()==4,
         "insufficient TU to stand leaves only the current tile");
 walker->kneel(crouched);walker->setTimeUnits(oldTU);
 reach.update(battle,start.z,true);
 auto oldSafe=Options::keyFpsSafePath;Options::keyFpsSafePath=SDLK_y;
 SDL_GetKeyState(nullptr)[SDLK_y]=1;
 require(reach.update(battle,start.z,true),"holding Safe path refreshes walking range");
 SDL_GetKeyState(nullptr)[SDLK_y]=0;Options::keyFpsSafePath=oldSafe;
 require(reach.update(battle,start.z,true),"releasing Safe path restores normal range");
 bs->getMap()->getCamera()->setViewLevel(displayLevel);
 bs->think();
 require(reach.update(battle,start.z,false) && reach.empty() && reach.edges().empty(),"closing preview clears range");
 auto *keys=SDL_GetKeyState(nullptr);
 // #355: simulate the old collision and an existing custom binding. The book wins
 // both the key event and the separate held-key poll, including after a rebind.
 const auto userRange=Options::keyFpsIsoReach, userBook=Options::keyGeoUfopedia, userTilt=Options::keyFpsIsoTiltSteeper;
 Options::keyGeoUfopedia=SDLK_u;
 Options::fpsKeyDefaults=6;Options::keyFpsIsoReach=SDLK_u;Options::keyFpsIsoTiltSteeper=SDLK_QUOTE;
 FirstPerson::settleOptions();
 require(Options::keyFpsIsoReach==SDLK_UNKNOWN && Options::keyFpsIsoTiltSteeper==SDLK_QUOTE,"occupied apostrophe kept");
 Options::fpsKeyDefaults=6;Options::keyFpsIsoTiltSteeper=SDLK_UNKNOWN;Options::keyFpsIsoReach=SDLK_u;
 FirstPerson::settleOptions();
 require(Options::keyFpsIsoReach==SDLK_QUOTE && Options::keyGeoUfopedia==SDLK_u,"range moved off UFOPaedia key");
 Options::keyFpsIsoReach=SDLK_u;
 SDL_Event bookEvent={};bookEvent.type=SDL_KEYDOWN;bookEvent.key.keysym.sym=SDLK_u;bookEvent.key.state=SDL_PRESSED;
 Action bookPress(&bookEvent,1,1,0,0);
 require(!FirstPerson::handle(mode,&bookPress),"UFOPaedia key passes through 3DIso");
 keys[SDLK_u]=1;bs->blit();keys[SDLK_u]=0;
 require((mode->*member(WalkRange{})).empty(),"UFOPaedia key leaves walking range closed");
 Options::keyFpsIsoReach=SDLK_QUOTE;
 keys[Options::keyFpsIsoReach]=1;
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("readiness-3diso.png");
 require(!(mode->*member(WalkRange{})).empty() && (mode->*member(Readiness{})),"3DIso draws walking range and squad strip");
 keys[Options::keyFpsIsoReach]=0;bs->blit();
 require((mode->*member(WalkRange{})).empty(),"release removes walking overlay");
 Options::keyFpsIsoReach=userRange;Options::keyGeoUfopedia=userBook;Options::keyFpsIsoTiltSteeper=userTilt;
 // Inspect the strip rendered by the production battle HUD. Restore each
 // temporary unit change before continuing with the controller scenarios.
 const auto &squad=mode->*member(SquadUnits{});
 const auto &buttons=mode->*member(SquadButtons{});
 const auto &strip=mode->*member(Readiness{});
 int checked=0;
 for(size_t i=0;i<squad.size();++i){
  auto *u=squad[i];
  if(!u || !buttons[i]->getVisible() || u->isOut() || !u->reselectAllowed())continue;
  const int left=buttons[i]->getX(),right=left+buttons[i]->getWidth()-5;
  const auto dark=strip->getPixel(left,0);
  const int fire=u->getFire(),tu=u->getTimeUnits();
  u->setFire(1);u->dontReselect();u->setTimeUnits(0);bs->blit();
  require(strip->getPixel(left,5)!=dark && strip->getPixel(left+2,4)!=dark,"fire warning and done check coexist at zero TU");
  u->setFire(fire);u->allowReselect();u->setTimeUnits(tu);bs->blit();
  auto *item=u->getRightHandWeapon();
  auto *ammo=item?item->getAmmoForSlot(0):nullptr;
  if(ammo && item!=ammo && ammo->getAmmoQuantity()>0){
   const int count=ammo->getAmmoQuantity();
   ammo->setAmmoQuantity(0);bs->blit();
   if(!item->haveAnyAmmo())require(strip->getPixel(right+1,0)!=dark,"empty active item has a cartridge marker");
   ammo->setAmmoQuantity(count);bs->blit();
   require(strip->getPixel(right+1,0)==dark,"reloading removes the cartridge marker");
  }
  ++checked;break;
 }
 require(checked==1,"readiness was exercised on a visible squad member");
 // A cached notification must follow the strip even when toggled mid-battle.
 const bool oldFeed=Options::fpsKillFeed;
 Options::fpsKillFeed=true;
 auto &feed=*(mode->*member(BattleFeed{}));
 auto &rows=feed.*member(FeedRows{});
 feed.record(walker,*originalUnit,"STR_GAUSS_PISTOL",true,false,true);
 bs->blit();
 require(!rows.empty() && rows.front().image && rows.front().image->getY()>=strip->getY()+strip->getHeight()+2,
         "first kill feed row clears the entire readiness strip");
 Options::fpsSoldierReadiness=false;
 bs->blit();
 require(rows.front().image->getY()==16,"kill feed returns to its usual position without readiness");
 rows.pop_back();
 Options::fpsKillFeed=oldFeed;
 battle->setSelectedUnit(originalUnit);battle->setTUReserved(oldReserve);battle->setKneelReserved(oldKneel);
 Options::fpsControllerProfile=2;tick();tick();bs->think();
 auto &deck=mode->*member(Deck{});
 auto settle=[&](){bs->think();tick();tick();};
 auto key=[&](SDLKey code,bool down,SDLMod mod=KMOD_NONE){
  SDL_Event e={};e.type=down?SDL_KEYDOWN:SDL_KEYUP;e.key.keysym.sym=code;
  e.key.keysym.mod=mod;
  e.key.state=down?SDL_PRESSED:SDL_RELEASED;game.dispatchControllerEvent(e);tick();
 };
 auto camera=bs->getMap()->getCamera();
 auto gripNightVision=[&](){
  const bool initial=bs->getMap()->isNightVisionOn();
  key(SDLK_n,true);key(SDLK_n,true);
  require(bs->getMap()->isNightVisionOn()!=initial,"L5 toggles night vision once while held");
  key(SDLK_n,false);key(SDLK_n,true);key(SDLK_n,false);
  require(bs->getMap()->isNightVisionOn()==initial,"second L5 press restores night vision");
 };
 gripNightVision();
 require(deck.hintView<0,"idle pad and keyboard commands do not show Deck hints");
 auto mapPointer=[&](){
  const int level=camera->getViewLevel();
  const double yaw=mode->*member(Turn{}),tilt=mode->*member(Tilt{});
  SDL_WarpMouse(240,160);tick();
  int x,y,xx,yy;SDL_GetMouseState(&x,&y);
  axis(joy,2,24000);axis(joy,3,20000);
  for(int i=0;i<6;++i){tick();bs->think();}
  SDL_GetMouseState(&xx,&yy);
  require(xx>x && yy>y && deck.edgeReady,"Deck right stick moves the map pointer and arms edge scrolling");
  require(camera->getViewLevel()==level && mode->*member(Turn{})==yaw && mode->*member(Tilt{})==tilt,
          "map pointer keeps the chosen angle and floor");
  axis(joy,2,0);axis(joy,3,0);settle();
 };
 mapPointer();
 bs->blit();
 require(deck.hintView==0 && deck.overlay,"pad input shows the map hint");
 SDL_Event keyboardEvent={};keyboardEvent.type=SDL_KEYDOWN;
 controllerPhysicalEvent(keyboardEvent,top());tick();
 require(deck.hintView<0,"keyboard dismisses the active hint");
 mode->resetDeck();
 Options::fpsIso=false;
 Options::fpsController=false;tick();
 key(SDLK_q,true,KMOD_LSHIFT);key(SDLK_q,false);settle();
 require(deck.wheel&&deck.desktop,"desktop wheel works without controller support on classic map");
 controllerPhysicalEvent(lost,bs);
 require(!deck.wheel&&!deck.desktop,"focus loss cancels desktop wheel before the next controller frame");
 key(SDLK_q,true,KMOD_LSHIFT);key(SDLK_q,false);settle();
 require(deck.wheel&&deck.desktop,"desktop wheel reopens after focus returns");
 SDL_Event cancelWheel={};cancelWheel.type=SDL_MOUSEBUTTONDOWN;cancelWheel.button.button=SDL_BUTTON_RIGHT;
 game.dispatchControllerEvent(cancelWheel);cancelWheel.type=SDL_MOUSEBUTTONUP;game.dispatchControllerEvent(cancelWheel);settle();
 require(!deck.wheel&&top()==bs,"right click closes map wheel");
 Options::fpsController=true;settle();
 gripNightVision(); // The same shortcut must also reach the classic map.
 mapPointer();
 require(deck.hintView<0,"map hint is not repeated on input reset");
 Options::fpsIso=true;
 const double beforeFlick=mode->*member(Turn{});
 const double beforeTilt=mode->*member(Tilt{});
 axis(joy,0,-30000);tick();bs->think();tick();bs->think();
 require(mode->*member(Turn{})==beforeFlick+90,"left stick turns once while held");
 axis(joy,0,0);tick();axis(joy,0,30000);tick();bs->think();
 require(mode->*member(Turn{})==beforeFlick,"right flick turns back");
 axis(joy,0,0);tick();camera->setViewLevel(0);
 axis(joy,1,-30000);tick();tick();require(camera->getViewLevel()==1,"up flick changes one level");
 axis(joy,1,0);tick();axis(joy,1,30000);tick();require(camera->getViewLevel()==0,"down flick returns a level");
 axis(joy,1,0);tick();settle();
 require(mode->*member(Tilt{})==beforeTilt && mode->*member(Turn{})==beforeFlick,"left stick steps never add continuous camera motion");
 key(SDLK_SEMICOLON,true);key(SDLK_SEMICOLON,false);tick();
 require(deck.wheel && deck.sector==-1,"3DIso wheel remains open after lifting");
 Options::fpsControllerHints=false;
 bs->blit();
 require(deck.overlay && deck.overlay->getHeight()>100,"wheel still draws with hints hidden");
 Options::fpsControllerHints=true;
 const bool nightBeforeWheel=bs->getMap()->isNightVisionOn();
 key(SDLK_n,true);key(SDLK_n,false);
 require(deck.wheel && bs->getMap()->isNightVisionOn()==nightBeforeWheel,"wheel consumes L5 without toggling night vision");
 key(SDLK_SEMICOLON,true);pressPad(PadA);
 require(!deck.wheel && top()==bs,"Deck center click cancels without opening options");
 key(SDLK_SEMICOLON,false);tick();tick();
 Options::fpsTacticalMapIso=false;
 auto gripMap=[&](){
  key(SDLK_m,true);
  if(mode->isActive())key(SDLK_m,false);
  require(dynamic_cast<FirstPersonMapState*>(top())!=nullptr,"L4 opens tactical map");initTop();
  top()->preAdd(new MapLifetimeProbe(releasedMaps));
  top()->think();game.getScreen()->clear();top()->blit();game.getScreen()->flip();game.getScreen()->screenshot("tactical-range.png");
  key(SDLK_m,false);tick();key(SDLK_m,true);require(top()==bs,"L4 closes tactical map");
  initTop();key(SDLK_m,false);settle();
 };
 gripMap();
 pressPad(PadL3);settle();require(mode->*member(FreeCam{}),"L3 enables FREE");
 const auto beforePan=camera->getMapOffset();
 axis(joy,0,30000);for(int i=0;i<5;++i){tick();bs->think();}
 require(camera->getMapOffset()!=beforePan&&mode->*member(Turn{})==beforeFlick,"FREE left stick pans without turning");
 axis(joy,0,0);tick();
 int x0,y0,x1,y1;SDL_GetMouseState(&x0,&y0);
 axis(joy,2,24000);axis(joy,3,20000);
 for(int i=0;i<5;++i){tick();bs->think();}
 axis(joy,2,0);axis(joy,3,0);tick();SDL_GetMouseState(&x1,&y1);
 require(x1==x0 && y1==y0 && mode->*member(Turn{})!=beforeFlick && mode->*member(Tilt{})!=beforeTilt,
         "FREE right stick rotates and tilts without moving the pointer");
 pressPad(PadL3);settle();require(!(mode->*member(FreeCam{})),"L3 exits FREE");
 pressPad(PadR3);settle();
 require(mode->*member(Turn{})==0 && mode->*member(Tilt{})==0,"Deck R3 resets the normal 3DIso view");
 auto actor=battle->getSelectedUnit();
 pressPad(PadStart);settle();require(mode->isActive()&&battle->getSelectedUnit()==actor,"Menu enters selected soldier");
 // The same wheel must work on a mouse, even when the Deck template is active.
 auto *beforeChecks=actor;
 for(size_t n=0;n<battle->getUnits()->size();++n){
  pressPad(PadRB);settle();actor=battle->getSelectedUnit();
  if(actor->getPosition().z!=0)continue;
  if((mode->*member(FireMode{}))==BA_SNAPSHOT || (mode->*member(FireMode{}))==BA_AIMEDSHOT || (mode->*member(FireMode{}))==BA_AUTOSHOT)break;
 }
 const auto wallet=actor->getTimeUnits();
 key(SDLK_q,true,KMOD_LSHIFT);key(SDLK_q,false);settle();
 require(deck.wheel&&deck.desktop,"Shift+Q opens command wheel");
 SDL_Event desktop={};desktop.type=SDL_MOUSEMOTION;desktop.motion.yrel=-65;
 desktop.motion.x=game.getScreen()->getWidth()/2;desktop.motion.y=game.getScreen()->getHeight()/2-65;
 game.dispatchControllerEvent(desktop);
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("desktop-wheel.png");
 require(deck.sector==0&&!deck.info.empty(),"mouse highlights aimed shot with cost or reason");
 require((deck.enabled&1)&&deck.detail.find("TU left")!=std::string::npos,"wheel reports remaining time units");
 key(SDLK_ESCAPE,true);key(SDLK_ESCAPE,false);settle();
 require(!deck.wheel&&top()==bs&&actor->getTimeUnits()==wallet,"wheel Escape costs no time and opens no menu");
 // Looking at the test ally can turn the soldier. Isolate preview costs
 // from the ordinary turn charge, which depends on the save's facing.
 const bool turnCost=Options::fpsTurnCost;
 Options::fpsTurnCost=false;
 const bool warning=Options::fpsFriendlyFireWarning;
 const auto laser=Options::fpsTrajectory;
 const bool ring=Options::fpsBlastRadius;
 Options::fpsTrajectory=0;Options::fpsBlastRadius=false;Options::fpsFriendlyFireWarning=true;
 using AimRisk=decltype((mode->*member(BlastAlly{}))(actor,actor->getPosition(),0));
 bool coverTest=false;
 for (auto *ally:*battle->getUnits()){
  if(ally==actor||ally->isOut()||!ally->getTile()||ally->getFaction()!=FACTION_PLAYER)continue;
  const auto pos=ally->getPosition();

  (mode->*member(LookAlly{}))(ally);
  settle();
  if((mode->*member(Risk{}))==AimRisk::Ally){
   require((mode->*member(BlastAlly{}))(actor,pos,0)==AimRisk::Ally,"blast detects occupied ally tile");
   require((mode->*member(WarnText{}))->getVisible(),"warning visible at the crosshair");
   game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("friendly-fire.png");
   // Give this round a test-only blast. Keep the actual trajectory, including a direct
   // hit on a friendly. The shooter's warning takes priority without a second label.
   BattleItem *gun=(mode->*member(ActiveGun{}))(actor);
   auto *ammo=gun->getAmmoForAction(mode->*member(FireMode{}));
   require(ammo!=nullptr,"preview weapon is loaded");
   auto &damage=*const_cast<RuleDamageType*>(ammo->getRules()->getDamageType());
   const auto saved=damage;
   damage.FixRadius=64;damage.RadiusReduction=1;
   (mode->*member(AimCache{})).clear();settle();
   auto *label=mode->*member(WarnText{});
   auto *sign=mode->*member(BlastSign{});
   require(!sign->getPixel(0,0) && sign->getPixel(11,0) && sign->getPixel(11,4) && sign->getPixel(11,0)!=sign->getPixel(11,4),"transparent outlined blast triangle");
   require((mode->*member(Risk{}))==AimRisk::SelfBlast && sign->getVisible() && !label->getVisible(),"self blast takes priority without laser or ring");
   game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("self-blast.png");
   auto *hint=mode->*member(CursorHint{});
   require(bs->wantsMouseCapture()&&!hint->getVisible(),"no cursor hint while looking");
   const auto oldProfile=Options::fpsControllerProfile;
   const auto oldLook=Options::keyFpsMouseMode;
   Options::fpsControllerProfile=1;
   key(oldLook,true);key(oldLook,false);settle();
   require(!bs->wantsMouseCapture()&&hint->getVisible()&&hint->getY()+hint->getHeight()<sign->getY(),"released cursor hint clears blast sign");
   game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("free-cursor.png");
   Options::keyFpsMouseMode=SDLK_F11;settle();
   require(hint->getText().find("F11 look")!=std::string::npos,"cursor hint tracks key changes");
   Options::keyFpsMouseMode=oldLook;
   key(oldLook,true);key(oldLook,false);settle();
   Options::fpsControllerProfile=oldProfile;
   require(bs->wantsMouseCapture()&&!hint->getVisible(),"cursor hint clears on recapture");
   damage=saved;
   (mode->*member(AimCache{})).clear();settle();
   require(!sign->getVisible() && label->getVisible() && label->getText()=="Friendly fire?" && (mode->*member(Risk{}))==AimRisk::Ally,"direct hit restores the teammate warning");
   coverTest=true;break;
  }
 }
 require((mode->*member(BlastAlly{}))(actor,actor->getPosition(),0)==AimRisk::SelfBlast,"blast includes acting soldier");
 require((mode->*member(BlastAlly{}))(actor,actor->getPosition()+Position(2,0,0),Position::TileXY)!=AimRisk::SelfBlast,"blast misses a shooter outside the radius");
 require((mode->*member(BlastAlly{}))(actor,Position(0,0,100),9999)==AimRisk::None,"blast excludes another floor");
 require(coverTest,"direct friendly hit detected without laser or ring");
 Options::fpsFriendlyFireWarning=false;
 (mode->*member(ProjectAim{}))(actor,true);
 require((mode->*member(Risk{}))==AimRisk::None,"disabling clears warning");
 require(actor->getTimeUnits()==wallet,"previews never spend TU");
 Options::fpsTurnCost=turnCost;
 Options::fpsTrajectory=laser;Options::fpsBlastRadius=ring;Options::fpsFriendlyFireWarning=warning;settle();
 for(size_t n=0;actor!=beforeChecks && n<battle->getUnits()->size();++n){pressPad(PadLB);settle();actor=battle->getSelectedUnit();}
 require(actor==beforeChecks,"return to original actor after wheel checks");
 auto &inset=mode->*member(MiniMap{});
 key(SDLK_m,true,KMOD_LSHIFT);key(SDLK_m,true,KMOD_LSHIFT);key(SDLK_m,false);settle();
 require(Options::fpsMinimap==2&&inset.frame&&inset.frame->getVisible()&&top()==bs,"Shift+M toggles once including key repeat");
 counter->setVisible(false);fpsKey();fpsKey();
 auto checkReading=[&](){
  counter->addFrame();game.getScreen()->clear();bs->blit();counter->blit(game.getScreen()->getSurface());game.getScreen()->flip();
  if(!inset.frame->getVisible()){
   require(line.getX()==2 && line.getY()<20,"F7 returns immediately when the minimap closes");
   return;
  }
  const int bottom=(mode->*member(ScreenY{}))(inset.frame->getY()+inset.frame->getHeight()+2);
  require(counter->detailed() && line.getX()==2 && line.getY()==bottom &&
          line.getX()+line.getWidth()<=game.getScreen()->getSurface()->w &&
          line.getY()+line.getHeight()<=game.getScreen()->getSurface()->h,"F7 aligned left below the minimap and inside screen");
 };
 checkReading();game.getScreen()->screenshot("performance-minimap.png");
 key(SDLK_m,true);deck.mapTime-=500;tick();tick();key(SDLK_m,false);settle();
 require(!Options::fpsMinimap&&!inset.frame->getVisible()&&top()==bs,"held L4 hides inset without full map");
 checkReading();
 key(SDLK_m,true);deck.mapTime-=500;key(SDLK_m,false);settle();
 require(Options::fpsMinimap==2&&inset.frame->getVisible(),"L4 hold ending between polls restores size");
 key(SDLK_SEMICOLON,true);key(SDLK_SEMICOLON,false);tick();
 pressPad(PadRB);settle();
 require(deck.wheel&&Options::fpsMinimap==3&&battle->getSelectedUnit()==actor,"wheel RB enlarges map without switching soldier");
 checkReading();
 pressPad(PadLB);settle();
 require(deck.wheel&&Options::fpsMinimap==2&&battle->getSelectedUnit()==actor,"wheel LB shrinks map without switching soldier");
 pressPad(PadB);settle();
 checkReading();
 fpsKey();counter->setVisible(oldCounter);Options::fpsCounter=oldCounter;
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("minimap-tftd.png");
 pressPad(PadR3);settle();require(!bs->wantsMouseCapture(),"Deck R3 releases cursor");
 require((mode->*member(CursorHint{}))->getVisible() && (mode->*member(CursorHint{}))->getText().find("R3 look / Menu map")!=std::string::npos,"Deck cursor hint names R3 and Menu");
 SDL_Event wheel={};wheel.type=SDL_MOUSEBUTTONDOWN;wheel.button.x=45;wheel.button.y=80;wheel.button.button=SDL_BUTTON_WHEELUP;
 game.dispatchControllerEvent(wheel);settle();
 require(Options::fpsMinimap==3,"free cursor wheel over inset resizes");
 pressPad(PadR3);settle();require(bs->wantsMouseCapture(),"Deck R3 restores look");
 auto *view=mode->*member(View3D{});
 const double yaw=view->getYawDegrees(),pitch=view->getPitchDegrees();
 double forward=0,strafe=0;
 axis(joy,0,19000);axis(joy,1,-24000);tick();
 (mode->*member(Walking{}))(forward,strafe);
 (mode->*member(Look{}))(.05);
 require(forward>.3 && strafe>.3 && view->getYawDegrees()==yaw && view->getPitchDegrees()==pitch,
         "Deck left stick walks and strafes without moving the first-person view");
 axis(joy,0,0);axis(joy,1,0);tick();
 button(joy,PadBack,1);tick();SDL_Delay(215);tick();axis(joy,3,30000);tick();
 require(deck.wheel&&deck.sector==4&&controllerAxis(3)==0,"View wheel consumes stick motion");
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("deck-wheel.png");
 const bool light=mode->*member(Light{});
 button(joy,PadA,1);tick();tick();
 require(!deck.wheel&&(mode->*member(Light{}))!=light&&!controllerButton(PadA),"wheel activates once without leaking A");
 button(joy,PadA,0);axis(joy,3,0);button(joy,PadBack,0);tick();tick();
 key(SDLK_SEMICOLON,true);require(deck.wheel&&deck.sector==-1,"touch opens wheel in neutral");
 const SDLKey cardinals[]={SDLK_LEFTBRACKET,SDLK_PERIOD,SDLK_RIGHTBRACKET,SDLK_COMMA};
 for (int i=0;i<4;i++) {
  key(cardinals[i],true);
  require(deck.sector==i*2&&!controllerAxis(3),"pad cardinal selects its own sector without look");
  key(cardinals[(i+1)%4],true);
  require(deck.sector==i*2+1&&!controllerAxis(2),"pad diagonal selects the next sector without look");
  key(cardinals[i],false);key(cardinals[(i+1)%4],false);
 }
 key(SDLK_RIGHTBRACKET,true);key(SDLK_SEMICOLON,false);key(SDLK_RIGHTBRACKET,false);
 axis(joy,3,-26000);tick();tick();
 require(deck.wheel && deck.sector==4 && !controllerAxis(3),"lift retains command and blocks look while waiting");
 axis(joy,3,0);tick();
 key(SDLK_SEMICOLON,true);require(deck.sector==-1,"new touch in center clears old choice");
 key(SDLK_RIGHTBRACKET,true);key(SDLK_RIGHTBRACKET,false);key(SDLK_SEMICOLON,false);
 require(deck.wheel && deck.sector==4,"direction released before touch still retains highlight");
 key(SDLK_SEMICOLON,true);key(SDLK_PERIOD,true);key(SDLK_PERIOD,false);SDL_Delay(80);tick();
 require(deck.wheel && deck.sector==-1,"sliding back to the middle selects Cancel");
 game.getScreen()->clear();bs->blit();game.getScreen()->flip();game.getScreen()->screenshot("deck-center.png");
 key(SDLK_SLASH,true);key(SDLK_SLASH,false);tick();
 require(!deck.wheel && top()==bs && (mode->*member(Light{}))!=light,"center cancels without executing remembered command");
 key(SDLK_SEMICOLON,false);tick();tick();
 key(SDLK_SEMICOLON,true);key(SDLK_RIGHTBRACKET,true);
 button(joy,PadA,1);tick();tick();
 require(!deck.wheel && (mode->*member(Light{}))==light && !controllerButton(PadA),
         "Deck pad click runs command once without leaking A while finger stays down");
 button(joy,PadA,0);tick();key(SDLK_RIGHTBRACKET,false);key(SDLK_SEMICOLON,false);tick();
 key(SDLK_SEMICOLON,true);key(SDLK_RIGHTBRACKET,true);key(SDLK_SEMICOLON,false);key(SDLK_RIGHTBRACKET,false);
 pressPad(PadA);tick();
 require(!deck.wheel && (mode->*member(Light{}))!=light,"A confirms a highlighted choice after lift");
 key(SDLK_SEMICOLON,true);key(SDLK_SEMICOLON,false);pressPad(PadB);tick();
 require(!deck.wheel && top()==bs,"B cancels after lift without opening a popup");
 key(SDLK_RIGHTBRACKET,true);
 require(deck.wheel&&deck.sector==4,"direction opens wheel even if touch was missed");
 pressPad(PadBack);require(!deck.wheel&&(mode->*member(Light{}))==light,"pad click confirms once");
 key(SDLK_RIGHTBRACKET,false);tick();tick();
 key(SDLK_f,true);key(SDLK_f,false);require((mode->*member(Light{}))!=light,"R4 toggles flashlight");
 gripNightVision();
 require(bs->wantsMouseCapture(),"L5 leaves first-person look active");
 gripMap();
 key(SDLK_F10,true);require(dynamic_cast<TurnDiaryState*>(top())!=nullptr,"R5 opens hit history");
 initTop();key(SDLK_F10,false);tick();pressPad(PadBack);require(top()==bs,"View closes log");
 initTop();settle();
 pressPad(PadL3);settle();require(!mode->isActive()&&(mode->*member(FreeCam{})),"L3 enters free map from FPS");
 require(!inset.frame->getVisible()&&!inset.title->getVisible(),"no inset over 3DIso");
 pressPad(PadL3);settle();pressPad(PadStart);settle();pressPad(PadStart);settle();
 require(!mode->isActive()&&battle->getSelectedUnit()==actor,"Menu returns to same soldier");
 key(SDLK_SEMICOLON,true);controllerPhysicalEvent(lost,top());tick();require(!deck.wheel&&!deck.touch,"focus loss clears wheel");tick();
 pressPad(PadBack);require(top()!=bs,"View tap opens the menu");initTop();tick();tick();
 pressPad(PadBack);require(top()==bs,"View closes the menu via Escape");initTop();tick();tick();
 Options::fpsControllerProfile=1;tick();tick();require(!deckProfile(),"explicit standard layout wins");
 // Exercise the same plan the dialog uses. All writes are confined to the test profile.
 auto changes=[&](Recommendation action,bool confirm=false){return gameOptionChanges(game.getMod(),action,confirm);};
 Options::newGeoscapeScale=SCALE_SCREEN_DIV_3;
 Options::newBattlescapeScale=SCALE_SCREEN_DIV_2;
 Options::battleNewPreviewPath=PATH_FULL;
 auto preview=changes(Recommendation::Apply);
 require(preview.size()>=3 && Options::newGeoscapeScale==SCALE_SCREEN_DIV_3 &&
         Options::battleNewPreviewPath==PATH_FULL,"read-only recommendation preview");
 changes(Recommendation::Apply,true);
 require(changes(Recommendation::Apply,true).empty() && changes(Recommendation::Undo).size()==preview.size(),
         "applying twice keeps the previous values");
 Options::switchDisplay();
 require(Options::save(false,"review-test"),"save recommendation undo record");
 changes(Recommendation::Undo,true);
 require(Options::load("review-test"),"reload recommendation undo record");
 Options::backupDisplay();
 Options::newGeoscapeScale=SCALE_SCREEN;
 changes(Recommendation::Undo,true);
 require(Options::newGeoscapeScale==SCALE_SCREEN && Options::newBattlescapeScale==SCALE_SCREEN_DIV_2 &&
         Options::battleNewPreviewPath==PATH_FULL && changes(Recommendation::Undo).empty(),
         "restore across restart preserves later edits");
 checkFeedAndSwarms(game,battle);
 checkAltHints(game,bs,battle,walker);
 checkTileMarkers(bs,battle,walker);
 checkGameplayPresets();
 // Exercise the real preset button and its tooltip, including the first-page readiness value.
 choosePreset(PRESET_GAMEPLAY,0);
 settings=new OptionsFirstPersonState(OPT_BATTLESCAPE);
 game.pushState(settings);initTop();list=settings->*member(SettingsList{});
 require(tapOption("Gameplay")=="Extended+" && Options::fpsKillFeed,"Extended+ menu enables kill feed");
 require(tapOption("Gameplay")=="TACTICUS" && list->getCellText(findRow("Soldier readiness"),1)=="YES",
         "TACTICUS menu refreshes readiness");
 require(tapOption("Gameplay")=="XMbl" && Options::fpsIsoFlashlight==2 && Options::fpsObstacleFlash,
         "XMbl menu uses cursor lamp and obstacle flash");
 game.popState();initTop();
 detach(device);close(joy);closeControllers();SDL_UnloadObject(lib);
}

int main(int argc,char **argv){try{
 SDL_putenv(const_cast<char*>("SDL_VIDEODRIVER=dummy"));SDL_putenv(const_cast<char*>("SDL_AUDIODRIVER=dummy"));
 CrossPlatform::processArgs(argc,argv);if(!Options::init())return 1;
 int releasedMaps = 0;
 checkController(releasedMaps);
 require(releasedMaps == 2,"shutdown releases both popped maps without another frame");
 std::cout<<"CONTROLLER_INTEGRATION_OK"<<std::endl;
 }catch(const std::exception &e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}return 0;}
