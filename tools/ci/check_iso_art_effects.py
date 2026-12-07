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
#include <unordered_set>
#include <stdexcept>
namespace Options { bool fpsObliteration=true; int fpsIsoArt=0; }
enum { STATUS_STANDING, STATUS_UNCONSCIOUS, BT_CORPSE, BT_OTHER, DT_IN, DT_LASER, DT_PLASMA, DT_OTHER };
struct Position { int x=0,y=0,z=0; Position(int a=0,int b=0,int c=0):x(a),y(b),z(c){} };
struct Stats { int health=40; };
struct BattleUnit { Stats stats; int status=STATUS_STANDING,overkill=20; const Stats *getBaseStats(){return &stats;} int getOverKillDamage(){return overkill;} int getStatus()const{return status;} };
struct RuleDamageType { int ResistType=DT_OTHER; bool direct=true; bool isDirect()const{return direct;} };
struct Tile { Position pos{2,3,0}; Position getPosition()const{return pos;} };
struct RuleItem { int type=BT_CORPSE; int getBattleType()const{return type;} };
struct BattleItem { Tile *tile=nullptr; BattleUnit *unit=nullptr; RuleItem rules; Tile *getTile()const{return tile;} BattleUnit *getUnit()const{return unit;} const RuleItem *getRules()const{return &rules;} };
struct FirstPersonView {
    enum { IsoExtraEffects=4 };
    bool visible=true; int extras=IsoExtraEffects;
    struct Event { const BattleUnit *unit; const BattleItem *item; bool effects,hot,blast; int burn; float away[3]; };
    std::vector<Event> events; std::unordered_set<const BattleUnit*> hidden;
    bool getVisible()const{return visible;} int isoExtras()const{return extras;}
    void hideObliterated(const BattleUnit *unit){hidden.insert(unit);}
    bool obliterateUnit(BattleUnit *u,const float *v,int burn,bool hot,bool blast,bool effects){hideObliterated(u);events.push_back({u,nullptr,effects,hot,blast,burn,{v[0],v[1],v[2]}});return effects;}
    void obliterateBody(const BattleItem *i,const float *v,int burn,bool hot,bool blast,bool effects){events.push_back({nullptr,i,effects,hot,blast,burn,{v[0],v[1],v[2]}});}
};
struct Save { std::vector<BattleItem*> items; const std::vector<BattleItem*> *getItems(){return &items;} };
struct FirstPersonMode;
struct BattlescapeState { FirstPersonMode *_firstPerson=nullptr; };
inline unsigned SDL_GetTicks() { return 1000; }
const Save *lastBattle=nullptr; int lastIsoArt3D=-1,lastPausedCheats=0,lastDoomFuses=0;
bool lastWants3D=false,lastClassicHud=false,lastHudHidden=false,lastHudClean=false,lastFlashlightOn=true,lastSprintOn=false,lastEnPassantOn=false;
struct FirstPersonMode {
    Save *_save=nullptr; FirstPersonView *_view=nullptr,*_isoView=nullptr; bool active=false;
    bool _wants3D=false,_classicHud=false,_hudHidden=false,_hudClean=false,_flashlightOn=true,_sprintOn=false,_enPassantOn=false;
    int _pausedCheats=0,_doomFuses=0,_isoArt3D=-1,_isoArtSetting=-1;
    std::unordered_set<const BattleUnit*> _burstSeen;
    BattleUnit *_trackedUnit=nullptr; unsigned _cameraBurstAt=0;
    bool _isoFree=false; double _isoTurnTarget=0,_isoTurnNow=0,_isoTiltTarget=0,_isoTiltNow=0,_isoZoomTarget=2,_isoVoxelShare=1;
    bool isActive()const{return active;}
    void setIsoFree(bool on){_isoFree=on;}
    void initIsoArt(); void toggleIsoArt(); void rememberChoices()const; bool isoShowsEffects()const;
    static void unitObliterated(BattlescapeState*,BattleUnit*,const Position&,const RuleDamageType*);
    static void itemBlasted(BattlescapeState*,const BattleItem*,const Position&,const RuleDamageType*);
};
const float ObliterationShotRise=0.25f,ObliterationBlastRise=0.6f;
'''
for file, signatures in [
    ("FirstPersonMode.cpp", ["void FirstPersonMode::toggleIsoArt()", "void FirstPersonMode::rememberChoices() const", "bool FirstPersonMode::isoShowsEffects() const"]),
    ("FirstPersonModeShooting.cpp", ["static bool burnsHot(", "void FirstPersonMode::unitObliterated(", "void FirstPersonMode::itemBlasted("]),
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
program += r'''
void require(bool condition,const char *message){if(!condition)throw std::runtime_error(message);}
void artTest(){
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
void effectsTest(){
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
