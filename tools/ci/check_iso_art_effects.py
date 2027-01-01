#!/usr/bin/env python3
"""Exercise production 3DIso art choices and obliteration event routing with controlled services.

No original game assets are needed. View mocks record the renderer chosen by the
production event hooks; native rendering checks live in iso_display_smoke.cpp.
"""
from pathlib import Path
import os
import shlex
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
source = root / "src/FirstPerson"

def method(filename, signature):
    text = (source / filename).read_text()
    start = text.index(signature)
    opening = text.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end] + "\n"

program = r'''
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <stdexcept>
namespace Options {
    bool fpsObliteration=true, fpsObliterationGore=true, fpsBurstSoundFreeze=false; int fpsIsoArt=0;
    std::string master="xcom1"; std::string getActiveMaster(){return master;}
}
enum { STATUS_STANDING, STATUS_UNCONSCIOUS, STATUS_DEAD, STATUS_COLLAPSING, BT_CORPSE, BT_OTHER, DT_IN, DT_LASER, DT_PLASMA, DT_AP, DT_OTHER, DT_ACID, DT_12 };
using Uint32=unsigned;
Uint32 ticks=1000;
const int VoxelFallShapeTime=170, ObliterationCryLeast=250;
const double MeleeUpright[]={0.3,-1.0,0.25};
int fades=0;
void Mix_FadeOutChannel(int,int){++fades;}
#define Log(level) std::cerr
struct Position { static constexpr int TileXY=16,TileZ=24; int x=0,y=0,z=0; Position(int a=0,int b=0,int c=0):x(a),y(b),z(c){} };
struct Stats { int health=40; };
struct Armor { int frames=3; int getSize()const{return 1;} int getDeathFrames()const{return frames;} };
struct BattleUnit {
    Stats stats; Armor armor; int status=STATUS_STANDING,overkill=20;
    const Stats *getBaseStats(){return &stats;} int getOverKillDamage()const{return overkill;} int getStatus()const{return status;}
    int phase=0; bool visible=true;
    int getFallingPhase()const{return phase;} int getId()const{return 42;} bool getVisible()const{return visible;}
    bool isOut()const{return status==STATUS_UNCONSCIOUS || status==STATUS_DEAD;} bool getAlreadyRespawned()const{return false;}
    const Armor *getArmor()const{return &armor;} Position getPosition()const{return {2,3,0};}
    int getFloatHeight()const{return 0;} int getHeight()const{return 22;}
};
struct RuleDamageType { int ResistType=DT_OTHER; bool direct=true; bool isDirect()const{return direct;} };
struct Tile { Position pos{2,3,0}; Position getPosition()const{return pos;} int getTerrainLevel()const{return 0;} };
struct RuleItem { int type=BT_CORPSE; int getBattleType()const{return type;} };
struct BattleItem { Tile *tile=nullptr; BattleUnit *unit=nullptr; RuleItem rules; Tile *getTile()const{return tile;} BattleUnit *getUnit()const{return unit;} const RuleItem *getRules()const{return &rules;} };
struct FirstPersonView {
    enum { IsoExtraEffects=4 };
    bool visible=true; int extras=IsoExtraEffects;
    struct Event { const BattleUnit *unit; const BattleItem *item; bool effects,hot,blast; int burn; float away[3]; };
    std::vector<Event> events; std::unordered_set<const BattleUnit*> hidden;
    bool getVisible()const{return visible;} int isoExtras()const{return extras;}
    BattleUnit *camera=nullptr;
    BattleUnit *getCameraUnit()const{return camera;}
    std::unordered_set<const BattleUnit*> faded;
    void fadeObliterated(const BattleUnit *unit,int,bool){faded.insert(unit);}
    int obliterationFadeLeft(const BattleUnit *u)const{return faded.count(u)?300:-1;}
    std::unordered_map<const BattleUnit*,Uint32> _collapseStarts;
    double collapseFall(const BattleUnit*,Uint32)const;
    enum SoftHit {SoftBlast,SoftCut,SoftPierce,SoftShot};
    int soft=0;
    int smoke=0;
    void softBurst(const BattleUnit*,Position,const float*,const float*,SoftHit,int,bool puff,bool effects){if(effects){++soft;smoke+=puff;}}
    void hideObliterated(const BattleUnit *unit){hidden.insert(unit);}
    bool obliterateUnit(BattleUnit *u,const float *v,int burn,bool hot,bool blast,bool effects){hideObliterated(u);events.push_back({u,nullptr,effects,hot,blast,burn,{v[0],v[1],v[2]}});return effects;}
    void obliterateBody(const BattleItem *i,const float *v,int burn,bool hot,bool blast,bool effects){events.push_back({nullptr,i,effects,hot,blast,burn,{v[0],v[1],v[2]}});}
};
struct Save { Tile tile; Tile *getTile(Position){return &tile;} std::vector<BattleItem*> items; const std::vector<BattleItem*> *getItems(){return &items;} bool getDebugMode()const{return false;} };
struct FirstPersonMode;
struct BattlescapeState { FirstPersonMode *_firstPerson=nullptr; static constexpr int DEFAULT_ANIM_SPEED=100; };
inline unsigned SDL_GetTicks() { return ticks; }
const Save *lastBattle=nullptr; int lastIsoArt3D=-1,lastPausedCheats=0,lastDoomFuses=0; unsigned lastDeckHintsShown=0;
bool lastWants3D=false,lastClassicHud=false,lastHudHidden=false,lastHudClean=false,lastFlashlightOn=true,lastSprintOn=false,lastEnPassantOn=false;
struct FirstPersonMode {
    Save *_save=nullptr; FirstPersonView *_view=nullptr,*_isoView=nullptr; bool active=false;
    bool _wants3D=false,_classicHud=false,_hudHidden=false,_hudClean=false,_flashlightOn=true,_sprintOn=false,_enPassantOn=false;
    int _pausedCheats=0,_doomFuses=0,_isoArt3D=-1,_isoArtSetting=-1; unsigned _deckHintsShown=0;
    std::unordered_set<const BattleUnit*> _burstSeen;
    BattleUnit *_trackedUnit=nullptr; unsigned _cameraBurstAt=0;
    FirstPersonView *_preview=nullptr,*_soldierCam=nullptr,*_mapCamera=nullptr;
    struct Burst { BattleUnit *unit=nullptr; float away[3]={}; int burn=0; bool hot=false,blast=false; } _cameraBurst;
    const BattleUnit *_cardBurstUnit=nullptr; unsigned _cardBurstAt=0,_burstSoundAt=0;
    std::unordered_map<const BattleUnit*,Position> _burstMiddles;
    bool _isoFree=false; double _isoTurnTarget=0,_isoTurnNow=0,_isoTiltTarget=0,_isoTiltNow=0,_isoZoom=1,_isoZoomTarget=1,_isoVoxelShare=1;
    bool isActive()const{return active;}
    void setIsoFree(bool on){_isoFree=on;}
    void initIsoArt(); void toggleIsoArt(); void rememberChoices()const; bool isoShowsEffects()const;
    static void unitObliterated(BattlescapeState*,BattleUnit*,const Position&,const RuleDamageType*);
    int handOf(BattleUnit*,const BattleItem*)const{return 0;}
    static void unitObliteratedSoftly(BattlescapeState*,BattleUnit*,const Position&,const RuleDamageType*,BattleUnit*,const BattleItem*,bool);
    static void deathCryPlayed(BattlescapeState*,const BattleUnit*,int);
    static void itemBlasted(BattlescapeState*,const BattleItem*,const Position&,const RuleDamageType*,const BattleUnit* = nullptr);
};
const float ObliterationShotRise=0.25f,ObliterationBlastRise=0.6f;
namespace FirstPerson {
using SavedBattleGame=Save;
const int QuickFallFrameTime=100,QuickFallMaxFrames=32;
'''
program += method("FirstPersonQuickDeaths.cpp","struct QuickFall\n") + ";\n"
for signature in ("std::vector<QuickFall> &quickFalls()", "bool surelyOver(", "void noteQuickFall(", "int quickFallPhase(", "double quickFallProgress("):
    program += method("FirstPersonQuickDeaths.cpp", signature)
program += "}\n"
for file, signatures in [
    ("FirstPersonMode.cpp", ["void FirstPersonMode::toggleIsoArt()", "void FirstPersonMode::rememberChoices() const", "bool FirstPersonMode::isoShowsEffects() const"]),
    ("FirstPersonModeShooting.cpp", ["static bool burnsHot(", "static bool impactSmokes(", "void FirstPersonMode::unitObliterated(", "void FirstPersonMode::itemBlasted(",
                                     "void FirstPersonMode::unitObliteratedSoftly(", "void FirstPersonMode::deathCryPlayed("]),
    ("FirstPersonViewSprites.cpp", ["double FirstPersonView::collapseFall(", "static bool smokeOutsideView("]),
]:
    for signature in signatures:
        program += method(file, signature)
if "void FirstPersonMode::initIsoArt()" in (source / "FirstPersonMode.cpp").read_text():
    program += method("FirstPersonMode.cpp", "void FirstPersonMode::initIsoArt()")
else:
    # Pre-fix initialization block, for recording the regression before repair.
    text = (source / "FirstPersonMode.cpp").read_text()
    start = text.index('\tstatic const char *artAsked = getenv("OXC3D_ISO3D_ART");')
    end = text.index('\tconst bool flareKey', start)
    program += 'void FirstPersonMode::initIsoArt(){\n' + text[start:end] + '}\n'
program += """
struct EffectView {
    bool _iso=false, _isoTurned=false, _flight=false;
    int _isoLowLevel=1;
    double _isoTop=48, _eye[3]={}, _maxDistance=100;
"""
for signature in ("bool isoLevelShown(", "bool isoNoDistanceCull(", "bool tileEffectVisible("):
    program += method("FirstPersonView.h", signature)
program += r'''
};
void require(bool condition,const char *message){if(!condition)throw std::runtime_error(message);}
namespace impact {
enum class CorpseEffect { Normal, Acid, Dissolve, Electric };
enum { BA_HIT=1, BA_SNAPSHOT, BA_AUTOSHOT, BA_AIMEDSHOT, BA_LAUNCH, BT_MELEE, STATUS_DEAD=42, DT_STUN, DT_SMOKE, DT_NONE, ObliterationDamageLeast=50 };
namespace Options { bool fpsObliterationGore=true, fpsMinimapAlerts=true, fpsIncomingFire=false; int fpsMinimap=2; }
struct BattleUnit {
    int id, hp=200, overkill=0;
    Stats stats{200};
    int getId() const{return id;} int getHealth() const{return hp;}
    int getStatus() const{return STATUS_STANDING;} int getOverKillDamage() const{return overkill;}
    const Stats *getBaseStats() const{return &stats;}
    const BattleUnit *getArmor() const{return this;} double getOverKill() const{return .75;}
};
struct RuleItem {
    int pellets=0, battleType=0; RuleDamageType type;
    int getBattleType() const{return battleType;}
    CorpseEffect deathEffect=CorpseEffect::Normal;
    const RuleItem *getType() const{return this;}
    int getShotgunPellets() const{return pellets;} const RuleDamageType *getDamageType() const{return &type;}
};
struct BattleItem {
    int id; RuleItem rules;
    const RuleItem *getRules() const{return &rules;} int getId() const{return id;}
};
struct SavedBattleGame {
    std::vector<BattleUnit*> units;
    std::vector<int> charred;
    auto &getCharred(){return charred;}
    const RuleItem *getItemLook(const RuleItem *type) const{return type;}
    const SavedBattleGame *getMod() const{return this;} const SavedBattleGame &getFirstPerson() const{return *this;}
    bool isEnabled() const{return true;} BattlescapeState *getBattleState(){return nullptr;}
    auto *getUnits(){return &units;}
};
// Simulate the mod-resolved item. The real tag and mod checks run in iso_display_smoke.
const RuleItem *acidItem=nullptr;
bool scriptedAcid(const SavedBattleGame *,const RuleItem *item){return item && item==acidItem;}
struct BattleActionAttack { BattleUnit *attacker; BattleItem *damage_item,*weapon_item=nullptr; int type=0; };
int damage=0,soft=0,full=0,alerts=0;
bool wounded=false;
CorpseEffect last=CorpseEffect::Normal;
int lastHealthDamage(){return damage;}
double overKillShare(double n){return n;}
bool overkillHeldBack(const SavedBattleGame*,const RuleDamageType*,int){return false;}
struct FirstPersonMode {
    static void incomingHit(BattlescapeState*,const BattleUnit*,const BattleUnit*,bool lostHP){++alerts;wounded=lostHP;}
    static void fatalShotEffect(BattlescapeState*,const BattleUnit*,CorpseEffect effect){last=effect;}
    static void unitObliteratedSoftly(BattlescapeState*,BattleUnit*,Position,const RuleDamageType*,BattleUnit*,const BattleItem*,bool){++soft;}
    static void unitObliterated(BattlescapeState*,BattleUnit*,Position,const RuleDamageType*){++full;}
};
'''
api = (source / "FirstPersonApi.cpp").read_text()
program += api[api.index("struct ShotHits\n"):api.index("void markCharred(")]
for name in ("markCharred", "unitHitLanded", "deadUnitHit", "shotStarted", "shotFinished"):
    program += method("FirstPersonApi.cpp", "void " + name + "(")
program += r'''
void test(){
    BattleUnit a{1}, b{2}, striker{3};
    SavedBattleGame save{{&a,&b,&striker}};
    BattleItem primary{4}, partner{5};
    BattleActionAttack attack{&striker,&primary};
    auto hit=[&](BattleUnit &unit, int hp, int raw=100) {
        int before=unit.hp; unit.hp-=hp; damage=hp;
        unitHitLanded(&save,&unit,{},attack.damage_item->getRules()->getDamageType(),raw,before,attack);
    };
    auto reset=[&]{shotStarted();a={1};b={2};soft=full=0;attack.damage_item=&primary;last=CorpseEffect::Normal;};
    reset();attack.type=BA_SNAPSHOT;hit(a,0);
    require(alerts==1&&!wounded,"Minimap-only: absorbed shot lost its bearing");
    primary.rules.type.direct=false;hit(a,1);primary.rules.type.direct=true;
    attack.type=BA_HIT;hit(a,1);
    Options::fpsMinimapAlerts=false;attack.type=BA_AUTOSHOT;hit(a,1);
    Options::fpsMinimapAlerts=true;Options::fpsMinimap=0;hit(a,1);
    require(alerts==1,"Blast, melee or disabled minimap showed a bearing");
    Options::fpsIncomingFire=true;hit(a,1);
    require(alerts==2&&wounded,"HUD-only: missing wounding shot");
    Options::fpsMinimapAlerts=false;attack.type=BA_AIMEDSHOT;hit(a,0);
    require(alerts==3&&!wounded,"HUD-only: missing armour hit");
    Options::fpsMinimapAlerts=true;Options::fpsMinimap=2;attack.type=BA_LAUNCH;hit(a,1);
    require(alerts==4&&wounded,"Both displays should share one hit event");
    primary.rules.type.direct=false;hit(a,1);primary.rules.type.direct=true;
    attack.type=BA_HIT;hit(a,1);
    require(alerts==4,"Melee or blast triggered incoming fire");
    Options::fpsMinimap=2;attack.type=0;
    reset();hit(a,69);require(!soft,"Raw damage bypassed threshold");
    hit(a,1);require(!soft,"Unrelated hits accumulated");
    hit(a,70);require(soft==1&&!full&&a.hp==60,"70 HP survivor effect");
    reset();a.hp=20;a.overkill=1;hit(a,31,49);
    require(!soft&&full==1,"#357: low damage mod overkill fell and vanished");
    reset();a.hp=5;a.overkill=1;primary.rules.type.direct=false;hit(a,11,11);
    require(!soft&&full==1,"#357: low damage blast lost native overkill");
    primary.rules.type.direct=true;
    reset();a.hp=20;hit(a,31,49);
    require(!full,"#357: an ordinary kill removed the body");
    reset();a.hp=20;a.overkill=1;hit(a,31,50);
    require(!soft&&full==1,"Full burst threshold changed");
    reset();primary.rules.type.direct=false;hit(a,73);
    require(soft==1&&!full,"Blast survivor effect");
    primary.rules.type.direct=true;
    const int excluded[]={DT_IN,DT_STUN,DT_SMOKE,DT_NONE};
    for (int kind : excluded) {
        reset();primary.rules.type.ResistType=kind;hit(a,80);require(!soft,"Non-physical hit sprayed");
    }
    primary.rules.type.ResistType=DT_OTHER;
    primary.rules.pellets=partner.rules.pellets=7;
    reset();hit(a,40);hit(b,35);hit(a,30);require(!soft,"Premature survivor spray");
    attack.damage_item=&partner;hit(b,35);shotFinished(&save);shotFinished(&save);
    require(soft==1&&!full,"Target, hand or pellet accounting");
    reset();hit(a,40);hit(a,31);a.overkill=5;hit(a,135,150);shotFinished(&save);
    require(!soft && full==1,"Kill and survivor effects doubled");
    reset();a.hp=60;hit(a,35);hit(a,36);shotFinished(&save);
    require(soft==1&&!full,"Ordinary lethal hit lost its effect");
    reset();a.hp=25;hit(a,30,30);deadUnitHit(&save,&a,{},42,&primary.rules.type,attack);
    shotFinished(&save);require(soft==1&&!full,"Post-lethal pellets lost");
    reset();hit(a,45);shotStarted();hit(a,35);shotFinished(&save);require(!soft,"Two rounds combined");
    reset();Options::fpsObliterationGore=false;hit(a,90);shotFinished(&save);
    require(!soft&&!full,"Gore off ignored");
    primary.rules.pellets=0;primary.rules.deathEffect=CorpseEffect::Acid;
    reset();hit(a,400);require(save.charred.empty() && last==CorpseEffect::Normal,"Gore off marked acid death");
    Options::fpsObliterationGore=true;
    reset();hit(a,30);require(save.charred.empty(),"Acid marked a survivor");
    reset();hit(a,350);
    require(last==CorpseEffect::Acid && !soft && !full && save.charred.size()==1,"Acid threshold or double burst");
    reset();hit(a,351);
    require(last==CorpseEffect::Dissolve && !soft && !full && a.hp==-151 && !a.overkill,"Visual dissolve changed combat");
    reset();a.overkill=1;hit(a,201);
    require(last==CorpseEffect::Dissolve && !soft && !full,"Actual overkill lost dissolution");
    primary.rules.type.ResistType=DT_ACID;primary.rules.type.direct=false;
    reset();hit(a,351);require(last==CorpseEffect::Dissolve,"Listed area acid attack lost dissolution");
    primary.rules.type.direct=true;attack.type=BA_HIT;
    reset();hit(a,351);require(last==CorpseEffect::Normal,"Ranged bash inherited acid");
    primary.rules.battleType=BT_MELEE;
    reset();hit(a,351);require(last==CorpseEffect::Dissolve,"Listed acid bite lost dissolution");
    attack.type=0;primary.rules.battleType=0;primary.rules.type.ResistType=DT_OTHER;
    reset();primary.rules.deathEffect=CorpseEffect::Electric;hit(b,400);
    require(last==CorpseEffect::Electric && save.charred.size()==2 && !soft && !full,"Electrical death became acid");
    acidItem=&primary.rules;
    reset();hit(b,201);require(last==CorpseEffect::Electric,"Script override escaped its damage slot");
    primary.rules.type.ResistType=DT_ACID;
    reset();hit(b,201);require(last==CorpseEffect::Acid,"TWoTS scripted acid lost to stock electricity");
    acidItem=nullptr;
    reset();hit(b,201);require(last==CorpseEffect::Electric,"Stock TFTD inherited scripted acid");
    reset();last=CorpseEffect::Normal;attack.weapon_item=&primary;attack.damage_item=&partner;
    hit(a,201);require(last==CorpseEffect::Normal,"Unlisted ammunition inherited the weapon effect");
    std::cout<<"FATAL_SHOTS_OK: separate effects, threshold, overkill, ammunition, Gore off\n";
    std::cout<<"HEAVY_HITS_OK: threshold, pellets, blasts, two hands, kill priority, Gore off\n";
}
}
void artTest(){
    EffectView view;
    const double flame[]={300,300,49}; // tall decoration anchored on floor 1
    require(!view.tileEffectVisible(1,flame),"first-person distance culling lost");
    for(bool turned : {false,true}){
        view._iso=!turned;view._isoTurned=turned;
        require(view.tileEffectVisible(1,flame),"visible candle clipped by remote camera or artwork height");
        require(!view.tileEffectVisible(0,flame) && !view.tileEffectVisible(2,flame),"hidden floor leaked into candle pass");
        view._isoLowLevel=0;
        require(view.tileEffectVisible(0,flame),"lower floor missing with all layers enabled");
        view._isoLowLevel=1;
    }
    view._isoTurned=false;view._flight=true;
    require(view.tileEffectVisible(0,flame) && !view.tileEffectVisible(2,flame),"flight cut ignored");
    for(double sign : {-1.,1.}){
        require(!smokeOutsideView(52*sign,27*sign,100,4,.5,.25),"smoke clipped at picture edge");
        require(smokeOutsideView(70*sign,0,100,4,.5,.25) && smokeOutsideView(0,40*sign,100,4,.5,.25),"off-screen smoke kept");
    }
    unsetenv("OXC3D_ISO3D_ART"); Save first,next; FirstPersonMode mode;mode._save=&first;
    Options::fpsIsoArt=1;mode.initIsoArt();mode.rememberChoices();
    require(mode._isoArt3D==0,"Original did not initialize a new battle");
    mode.toggleIsoArt();
    require(mode._isoArt3D==1 && Options::fpsIsoArt==1,"F11 changed the saved startup default");
    Options::fpsIsoArt=0;
    mode.toggleIsoArt();
    require(mode._isoArt3D==0 && Options::fpsIsoArt==0,"Toggle overwrote newly chosen startup default");
    FirstPersonMode rebuilt;rebuilt._save=&first;rebuilt.initIsoArt();
    require(rebuilt._isoArt3D==0 && rebuilt._isoVoxelShare==0,"Options/resolution rebuild reset current battle art");
    FirstPersonMode newBattle;newBattle._save=&next;newBattle.initIsoArt();
    require(newBattle._isoArt3D==1 && newBattle._isoVoxelShare==1,"Next battle did not use the configured default");
    mode._isoZoomTarget=2;
    mode.toggleIsoArt();
    require(mode._isoArt3D==0 && mode._isoZoomTarget==1,"Zoom reset changed battle art");
    mode._isoFree=true;mode._isoTurnTarget=90;mode._isoTurnNow=45;mode._isoTiltTarget=15;mode._isoTiltNow=7;
    mode.toggleIsoArt();
    require(!mode._isoFree && mode._isoArt3D==0 && mode._isoTiltTarget==0 && mode._isoTurnTarget==0 && mode._isoZoomTarget==1,
            "Axis reset changed art instead of returning to its map angle");
    require(Options::fpsIsoArt==0,"Axis reset wrote the default");
    lastBattle=nullptr;setenv("OXC3D_ISO3D_ART","original",1);
    FirstPersonMode forced;forced._save=&next;forced.initIsoArt();require(forced._isoArt3D==0,"Environment startup override regressed");
    forced.rememberChoices();forced.toggleIsoArt();
    FirstPersonMode rebuiltForced;rebuiltForced._save=&next;rebuiltForced.initIsoArt();
    require(rebuiltForced._isoArt3D==1,"Rebuild discarded in-battle choice under environment override");
    unsetenv("OXC3D_ISO3D_ART");
    std::cout<<"ISO_ART_STARTUP_OK: saved default, local toggle, options rebuild, next battle, camera reset, environment override\n";
}
void softDeathTest(){
    Save save;FirstPersonMode mode;FirstPersonView fps,iso,preview;BattlescapeState state;
    mode._save=&save;mode._view=&fps;mode._isoView=&iso;mode._preview=&preview;state._firstPerson=&mode;
    BattleUnit unit;RuleDamageType hit;
    auto soft=[&](){mode.unitObliteratedSoftly(&state,&unit,{},&hit,nullptr,nullptr,false);};
    for(bool firstPerson:{false,true}) {
        mode.active=firstPerson;iso.visible=!firstPerson;
        soft();
        mode.deathCryPlayed(&state,&unit,3);
        for(auto *view:{&fps,&iso,&preview})
            require(view->faded.empty()&&view->hidden.empty(),"Soft death hid a falling unit");
        require(!fades && mode._burstSeen.empty(),"Soft death interrupted its cry");
    }
    require(iso.soft==1&&fps.soft==1&&!preview.soft,"Soft impact missing or duplicated");
    // Soft hits use only the
    // visible view. The extra electrical damage slot belongs to Piratez.
    for(bool firstPerson:{false,true}) {
        mode.active=firstPerson;iso.visible=!firstPerson;
        auto &view=firstPerson?fps:iso;
        auto check=[&](int damage,bool expected){
            int before=view.smoke;
            hit.ResistType=damage;soft();
            require(view.smoke-before==int(expected),"Wrong smoke for impact or ruleset");
        };
        check(DT_LASER,true);check(DT_PLASMA,true);check(DT_ACID,true);
        check(DT_12,false);check(DT_AP,false);check(DT_IN,false);
        Options::master="piratez";check(DT_12,true);check(DT_ACID,true);
        Options::master="xcom2";check(DT_LASER,false);check(DT_PLASMA,false);check(DT_ACID,true);
        Options::master="xcom1";Options::fpsObliterationGore=false;check(DT_LASER,false);
        Options::fpsObliterationGore=true;hit.ResistType=DT_OTHER;
    }
    require(fps.smoke==6&&iso.smoke==6&&!preview.smoke,"Impact smoke leaked between cameras");
    // OXCE removes this unit after the last sprite frame. The voxel pose must
    // already be down then, including if the view missed the first frame.
    unit.status=STATUS_COLLAPSING;fps._collapseStarts[&unit]=ticks;
    require(fps.collapseFall(&unit,ticks)==0.0 && fps.collapseFall(&unit,ticks+50)==0.25,"No-corpse collapse timing");
    unit.phase=2;
    require(fps.collapseFall(&unit,ticks)==1.0,"No-corpse fall cut off before final pose");
    unit.armor.frames=1;unit.phase=0;
    require(fps.collapseFall(&unit,ticks)==1.0,"Single-frame collapse");
    unit.armor.frames=3;unit.overkill=0;
    require(fps.collapseFall(&unit,ticks+340)==0.5,"Retained corpse lost its normal fall timing");
    hit.direct=false;unit.status=STATUS_STANDING;soft();
    require(FirstPerson::quickFalls().empty(),"Unexpected fall for retained body");
    FirstPerson::noteQuickFall(&save,&unit);unit.status=STATUS_DEAD;
    for(int phase=0;phase<3;++phase,ticks+=100)
        require(FirstPerson::quickFallPhase(&unit)==phase,"Skipped sprite collapse frame");
    require(FirstPerson::quickFallPhase(&unit)==-1 && FirstPerson::quickFallProgress(&unit)==1,"Quick fall did not complete");
    FirstPerson::quickFalls().clear();
    // #300 retains its own short cry when the full burst falls back to a fade.
    BattleUnit full;mode.active=false;iso.visible=true;iso.extras=0;
    mode.unitObliterated(&state,&full,{},&hit);mode.deathCryPlayed(&state,&full,3);
    require(iso.faded.count(&full)&&fades==1,"Full effects-off fallback lost its fade");
    iso.visible=false;mode.deathCryPlayed(&state,&full,3);
    require(fades==1,"Hidden camera faded the active view's sound");
    std::cout<<"SOFT_DEATH_OK: voxel collapse, quick fall, normal cry, no duplicate impact, retained body, full fallback\n";
}
void effectsTest(){
    impact::test();
    softDeathTest();
    Save save;FirstPersonMode mode;FirstPersonView fps,iso;BattlescapeState state;BattleUnit unit;RuleDamageType hit;
    mode._save=&save;mode._view=&fps;mode._isoView=&iso;state._firstPerson=&mode;
    auto clear=[&]{fps.events.clear();iso.events.clear();fps.hidden.clear();iso.hidden.clear();};
    mode.unitObliterated(&state,&unit,{4,0,0},&hit);
    require(iso.events.size()==1 && iso.events[0].effects,"3DIso did not receive standing-unit obliteration");
    require(fps.hidden.count(&unit) && iso.hidden.count(&unit),"Switching views can redraw an obliterated unit");
    require(iso.events[0].burn==8 && iso.events[0].away[0]==-1 && iso.events[0].away[2]==0.25f,"Shot burn/direction changed");
    require(mode._burstSeen.count(&unit)==1,"A burst seen in 3DIso still lets the unit cry as it falls (GitHub issue #284)");
    clear();unit.status=STATUS_UNCONSCIOUS;Tile tile;BattleItem a,b,carried,unrelated;
    a.tile=b.tile=&tile;a.unit=b.unit=carried.unit=&unit;save.items={&a,&b,&carried,&unrelated};hit.direct=false;hit.ResistType=DT_PLASMA;
    mode.unitObliterated(&state,&unit,{0,0,0},&hit);
    require(iso.events.size()==2 && iso.events[0].effects && iso.events[1].effects,"Unconscious multi-part body did not burst in 3DIso");
    require(iso.events[0].hot && iso.events[0].blast && iso.events[0].away[2]==1,"Blast heat/direction changed");
    require(iso.hidden.count(&unit) && fps.hidden.count(&unit),"Unconscious unit was not hidden in both views");
    clear();unit.status=STATUS_STANDING;
    mode.itemBlasted(&state,&a,{32,48,0},&hit);
    require(iso.events.size()==1 && iso.events[0].effects,"Destroyed corpse did not burst in 3DIso");
    clear();mode.active=true;
    mode.unitObliterated(&state,&unit,{0,4,0},&hit);
    require(fps.events.size()==1 && fps.events[0].effects && iso.events.empty(),"First-person effect duplicated or stopped");
    clear();mode.active=false;iso.visible=false;mode._burstSeen.clear();
    mode.unitObliterated(&state,&unit,{0,0,0},&hit);
    require(iso.events.empty() && fps.events.size()==1 && !fps.events[0].effects,"Hidden 3DIso spawned an effect");
    require(mode._burstSeen.empty(),"A burst nobody saw silenced the unit's cry");
    clear();iso.visible=true;iso.extras=0;
    mode.unitObliterated(&state,&unit,{0,0,0},&hit);
    require(iso.events.empty() && !fps.events[0].effects,"3DIso effects Off was ignored");
    require(iso.faded.count(&unit),"Effects Off lost the fallback fade");
    clear();iso.extras=FirstPersonView::IsoExtraEffects;Options::fpsObliteration=false;
    mode.unitObliterated(&state,&unit,{0,0,0},&hit);mode.itemBlasted(&state,&a,{0,0,0},&hit);
    require(iso.events.empty() && fps.events.empty() && fps.hidden.empty(),"Obliteration Off was ignored");
    Options::fpsObliteration=true;unit.status=STATUS_UNCONSCIOUS;
    mode.itemBlasted(&state,&a,{0,0,0},&hit);mode.itemBlasted(&state,&carried,{0,0,0},&hit);
    unit.status=STATUS_STANDING;a.rules.type=BT_OTHER;mode.itemBlasted(&state,&a,{0,0,0},&hit);
    mode.unitObliterated(nullptr,&unit,{},&hit);mode.unitObliterated(&state,nullptr,{},&hit);mode.unitObliterated(&state,&unit,{},nullptr);
    require(iso.events.empty() && fps.events.empty(),"Invalid/noncorpse/unconscious item received duplicate effects");
    mode._isoView=nullptr;mode.active=true;mode.unitObliterated(&state,&unit,{},&hit);
    require(fps.events.size()==1 && fps.events[0].effects,"No-3DIso first-person behavior regressed");
    std::cout<<"ISO_OBLITERATION_ROUTING_OK: standing, unconscious multi-part bodies, corpses, active view, hidden/effects/off guards, first person\n";
}
int main(int argc,char **argv){try{if(argc>1 && std::string(argv[1])=="art")artTest();else if(argc>1 && std::string(argv[1])=="effects")effectsTest();else{artTest();effectsTest();}}
catch(const std::exception &e){std::cerr<<"ISO_ART_EFFECTS_FAILED: "<<e.what()<<"\n";return 1;}return 0;}
'''
with tempfile.TemporaryDirectory(prefix="ox3d-iso-art-effects-") as folder:
    cpp,binary=Path(folder)/"check.cpp",Path(folder)/"check"
    cpp.write_text(program)
    compiler=shlex.split(os.environ.get("CXX","c++"))
    subprocess.run([*compiler,"-std=c++17","-O1","-g","-fsanitize=undefined","-fno-sanitize-recover=all",str(cpp),"-o",str(binary)],check=True)
    subprocess.run([str(binary),*sys.argv[1:]],check=True)
