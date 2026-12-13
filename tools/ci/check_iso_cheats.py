#!/usr/bin/env python3
"""Exercise production cheat/HUD methods with controlled battle and widget dependencies.

Run from any directory: python3 tools/ci/check_iso_cheats.py
No original game assets or running game are needed. The fixture substitutes the
unchanged battle/widget services; the tested method bodies are read from source.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
src = root / "src/FirstPerson"


def method(filename, signature):
    text = (src / filename).read_text()
    start = text.index(signature)
    opening = text.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end] + "\n"


program = r'''
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <iterator>
using Uint8=uint8_t; using Uint32=uint32_t;
struct SDL_Color { Uint8 r=0,g=0,b=0; };
enum { FACTION_PLAYER, FACTION_HOSTILE, LL_UNITS, STATUS_STANDING };
constexpr double EdgeMargin=5.0;
Uint32 SDL_GetTicks(){return 10;}
namespace Options { bool fpsDoomMode=false,fpsDoomIdkfa=false,fpsDoomIddqd=false,fpsDoomIdclip=false; }
struct Position {
    int x=0,y=0,z=0;
    Position()=default; Position(int a,int b,int c):x(a),y(b),z(c){}
    Position operator+(Position p) const { return {x+p.x,y+p.y,z+p.z}; }
    bool operator==(Position p) const { return x==p.x&&y==p.y&&z==p.z; }
};
struct NumberText { int color=0,value=0; int getColor()const{return color;} void setColor(int c){color=c;} void setValue(int v){value=v;} };
struct Bar {
    int color=0,border=0,value=0,max=0,second=0; int getColor()const{return color;}
    void setColor(int c){color=c;} void setBorderColor(int c){border=c;}
    void setValue(int v){value=v;} void setMax(int v){max=v;} void setValue2(int v){second=v;}
};
struct Armor { int size=1; int getSize()const{return size;} };
struct Stats { int tu=60,stamina=70,health=40; };
struct Save; struct Tile;
struct BattleUnit {
    int faction=FACTION_PLAYER,tu=4,energy=5,health=40,morale=100,stun=0; bool out=false;
    Armor armor; Stats stats; Position pos{1,1,0};
    int getFaction()const{return faction;} bool isOut()const{return out;}
    int getStatus()const{return STATUS_STANDING;}
    int getTimeUnits()const{return tu;} int getEnergy()const{return energy;}
    int getHealth()const{return health;} int getMorale()const{return morale;} int getStunlevel()const{return stun;}
    const Armor *getArmor()const{return &armor;} const Stats *getBaseStats()const{return &stats;}
    Position getPosition()const{return pos;}
    void setPosition(Position p){pos=p;} void setTile(Tile*,Save*);
};
struct Tile { BattleUnit *unit=nullptr; Position pos; bool solid=true; BattleUnit *getUnit()const{return unit;} };
struct Path { int cleared=0; void removePreview(){++cleared;} };
struct TileEngine {
    int lights=0,fov=0;
    void calculateLighting(int,Position,int){++lights;}
    void calculateFOV(Position,int,bool){++fov;} void calculateFOV(BattleUnit*){++fov;}
};
struct Save {
    int side=FACTION_PLAYER; BattleUnit *selected=nullptr; Tile tiles[4][8][8]; Path path; TileEngine engine;
    Save(){for(int z=0;z<4;++z)for(int y=0;y<8;++y)for(int x=0;x<8;++x)tiles[z][y][x].pos={x,y,z};}
    int getSide()const{return side;} BattleUnit *getSelectedUnit()const{return selected;}
    Tile *getTile(Position p){return p.x<0||p.y<0||p.z<0||p.x>=8||p.y>=8||p.z>=4?nullptr:&tiles[p.z][p.y][p.x];}
    Path *getPathfinding(){return &path;} TileEngine *getTileEngine(){return &engine;}
};
void BattleUnit::setTile(Tile*,Save *save){
    for(auto &level:save->tiles)for(auto &row:level)for(auto &tile:row)if(tile.unit==this)tile.unit=nullptr;
    for(int y=0;y<armor.size;++y)for(int x=0;x<armor.size;++x)save->getTile(pos+Position(x,y,0))->unit=this;
}
struct Action { bool targeting=false; };
struct BattleGame { Action action; Action *getCurrentAction(){return &action;} };
struct Picture { int invalidated=0; void invalidate(){++invalidated;} };
struct Element { int border=INT_MAX; };
struct RuleInterface { const Element *getElementOptional(const char*)const{return nullptr;} };
struct Mod { const RuleInterface *getInterface(const char*,bool){return nullptr;} };
struct Game { Mod mod; Mod *getMod(){return &mod;} };
struct FirstPersonMode;
struct BattlescapeState {
    FirstPersonMode *_firstPerson=nullptr; BattleGame battle; BattleGame *_battleGame=&battle;
    Picture map; Picture *_map=&map; int infoUpdates=0;
    NumberText n[4]; Bar b[5]; SDL_Color palette[256]; bool _manaBarVisible=true;
    NumberText *_numTimeUnits=&n[0],*_numEnergy=&n[1],*_numHealth=&n[2],*_numMorale=&n[3];
    Bar *_barTimeUnits=&b[0],*_barEnergy=&b[1],*_barHealth=&b[2],*_barMorale=&b[3],*_barMana=&b[4];
    const SDL_Color *getPalette(){return palette;} void updateSoldierInfo(){++infoUpdates;}
};
struct FirstPersonMode {
    bool active=false,iso=true,allowed=true,_statsSilver=false,_classicStatsSilver=false;
    Game game; Game *_game=&game; Save *_save; BattlescapeState *_state; Picture picture; Picture *_isoView=&picture;
    NumberText n[4]; Bar b[5]; Uint8 _statColors[9]={},_classicStatColors[9]={},_statBorders[5]={};
    NumberText *_numTimeUnits=&n[0],*_numEnergy=&n[1],*_numHealth=&n[2],*_numMorale=&n[3];
    Bar *_barTimeUnits=&b[0],*_barEnergy=&b[1],*_barHealth=&b[2],*_barMorale=&b[3],*_barMana=&b[4];
    int refills=0,fuseSteps=0,_stepAllowedCache[8]={}; Position _trackedTile,_stepFrom,_tileMoveTarget;
    bool _stepPending=false,_tileMove=false,_guidedStep=false,_guidedStepDoor=false;
    int _guidedStepDirection[2]={}; Uint32 _guidedStepStart=0;
    bool isActive()const{return active;} bool iso3DOn()const{return iso;} bool canAct()const{return allowed;}
    static bool doomModeOn(); static bool invincible(BattlescapeState*,const BattleUnit*);
    static bool endlessAmmo(BattlescapeState*,const BattleUnit*);
    bool noclipRoom(const BattleUnit*,const Position&)const;
    bool noclipOn(const BattleUnit*)const;
    bool noclipMove(BattleUnit*,const Position&,bool); static bool isoNoclipMove(BattlescapeState*,const Position&);
    bool stepAllowed(BattleUnit *u,int x,int y){return noclipOn(u)&&noclipRoom(u,_trackedTile+Position(x,y,0));}
    bool commitStep(BattleUnit *u,int x,int y){return noclipMove(u,_trackedTile+Position(x,y,0),true);}
    bool stepThroughDiagonalGap(BattleUnit*,double,double,double,double,bool);
    void approach(BattleUnit *unit,double newEyeX,double newEyeY,double wantedVelocityX,double wantedVelocityY);
    void captureStatColors(); void updateCheatStats(BattleUnit*,bool); void updateDoomCheats(BattleUnit*,Uint32);
    void applyDoomMode(BattleUnit *u){++refills;u->tu=u->stats.tu;u->energy=u->stats.stamina;}
    void updateDoomFuses(Uint32){++fuseSteps;}
};
'''
# The constructor's actual colour capture, including optional classic mana access.
capture = method("FirstPersonMode.cpp", "void FirstPersonMode::createInfoPanel()")
capture = capture[capture.index("\tconst NumberText *numbers[4]"):]
program += "void FirstPersonMode::captureStatColors() {\n" + capture
program += method("FirstPersonModeShared.h", "inline Uint8 nearestColor(")
program += method("FirstPersonModeHud.cpp", "static void setGodModeStatColors(")
for filename, signatures in [
    ("FirstPersonMode.cpp", ["bool FirstPersonMode::doomModeOn()", "bool FirstPersonMode::invincible(",
                             "bool FirstPersonMode::endlessAmmo(", "bool FirstPersonMode::noclipRoom(", "bool FirstPersonMode::noclipOn("]),
    ("FirstPersonModeMovement.cpp", ["bool FirstPersonMode::noclipMove(", "bool FirstPersonMode::isoNoclipMove(",
                                     "bool FirstPersonMode::stepThroughDiagonalGap("]),
    ("FirstPersonModeHud.cpp", ["void FirstPersonMode::updateCheatStats(", "void FirstPersonMode::updateDoomCheats("]),
]:
    for signature in signatures:
        program += method(filename, signature)

# Include the call site in updateMovement. The old guard skipped the gap entirely under IDCLIP.
program += """
void FirstPersonMode::approach(BattleUnit *unit,double newEyeX,double newEyeY,double wantedVelocityX,double wantedVelocityY){
    const bool driving=true,canMove=true;
"""
program += method("FirstPersonModeMovement.cpp", "if (!_stepPending && driving && canMove && canAct()")
program += "}\n"

program += r'''
void require(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
int main(){try{
    Save save; BattlescapeState state; FirstPersonMode mode; BattleUnit unit,other;
    mode._save=&save;mode._state=&state;state._firstPerson=&mode;save.selected=&unit;
    // Base UFO/TFTD has no mana bar; the engine leaves its pointer uninitialized.
    // An invalid pointer makes accidental access deterministic under the sanitizer.
    state._manaBarVisible=false;state._barMana=reinterpret_cast<Bar*>(uintptr_t(1));
    mode.captureStatColors();
    Options::fpsDoomIddqd=true;mode.updateCheatStats(&unit,true);
    Options::fpsDoomIddqd=false;mode.updateCheatStats(&unit,true);
    state._manaBarVisible=true;state._barMana=&state.b[4];mode.captureStatColors();
    std::cout<<"ISO_HUD_CONSTRUCTION_OK: absent mana bar is never read; mana-enabled mods still supported\n";
    Options::fpsDoomIdkfa=true;
    mode.updateDoomCheats(&unit,1);
    require(unit.tu==60&&unit.energy==70&&state.n[0].value==60&&state.b[1].value==70,"3DIso did not refill TU/energy and update classic HUD");
    require(mode.endlessAmmo(&state,&unit)&&!mode.endlessAmmo(&state,&other),"IDKFA did not protect only selected soldier's ammo");
    save.side=FACTION_HOSTILE;unit.tu=3;mode.updateDoomCheats(&unit,2);
    require(unit.tu==3&&!mode.endlessAmmo(&state,&unit),"Cheats refilled or protected shots on alien turn");
    save.side=FACTION_PLAYER;mode.iso=false;mode.updateDoomCheats(&unit,3);
    require(unit.tu==3&&!mode.endlessAmmo(&state,&unit),"Plain map gained 3DIso cheats");
    mode.active=true;mode.updateDoomCheats(&unit,4);
    require(unit.tu==60&&mode.endlessAmmo(&state,&unit),"First-person cheats regressed");
    mode.active=false;mode.iso=true;unit.out=true;unit.tu=3;mode.updateDoomCheats(&unit,5);
    require(unit.tu==3,"Out soldier was refilled");unit.out=false;
    unit.faction=FACTION_HOSTILE;mode.updateDoomCheats(&unit,6);
    require(unit.tu==3&&!mode.endlessAmmo(&state,&unit),"Hostile soldier got player cheats");unit.faction=FACTION_PLAYER;
    mode.updateDoomCheats(nullptr,7);
    std::cout<<"ISO_DOOM_SCOPE_OK: refills, HUD values, ammo, turn/faction/view guards\n";

    Options::fpsDoomIdkfa=false;Options::fpsDoomIddqd=true;
    for(bool pale:{false,true}){
        for(auto &c:state.palette)c={255,0,255};
        state.palette[40]=state.palette[41]={215,215,225};
        state.palette[60]=state.palette[61]={150,158,176};state.palette[80]={96,102,118};
        const SDL_Color own[4]={{255,0,0},{0,255,0},{0,0,255},{255,255,0}};
        for(int i=0;i<9;++i)mode._statColors[i]=mode._classicStatColors[i]=4+i*4;
        for(int i=0;i<5;++i)mode._statBorders[i]=90+i;
        for(int i=0;i<4;++i)state.palette[mode._statColors[i]+1]=pale?SDL_Color{215,215,225}:own[i];
        if(pale)state.palette[4]=state.palette[5]=state.palette[6]={215,215,225}; // The text's grey ramp, not isolated grey entries.
        mode._classicStatsSilver=false;
        mode.updateCheatStats(&unit,true);
        for(int i=0;i<5;++i)require(state.b[i].color==(pale?60:40)&&state.b[i].border==80,"Silver/steel missing on a bar or its border (including mana)");
        for(int i=0;i<4;++i)require(state.n[i].color==(pale?59:40),"Silver/steel numbers wrong");
        mode._statsSilver=false;mode.updateCheatStats(&unit,false);
        for(int i=0;i<5;++i)require(mode.b[i].color==(pale?60:40),"First-person panel lost god-mode colours or mana");
        NumberText cardNumbers[4];Bar cardBars[4];
        NumberText *cardN[4]={&cardNumbers[0],&cardNumbers[1],&cardNumbers[2],&cardNumbers[3]};
        Bar *cardB[4]={&cardBars[0],&cardBars[1],&cardBars[2],&cardBars[3]};
        setGodModeStatColors(state.palette,cardN,cardB,4,mode._statColors,mode._statBorders,true);
        for(int i=0;i<4;++i)require(cardBars[i].color==(pale?60:40)&&cardNumbers[i].color==(pale?59:40),"Soldier card lost god-mode colours");
        state.b[2].color=200;mode.updateCheatStats(&unit,true);
        require(state.b[2].color==(pale?60:40),"Wound blink overrode god-mode bar");
        unit.faction=FACTION_HOSTILE;mode.updateCheatStats(&unit,true);
        for(int i=0;i<5;++i)require(state.b[i].color==mode._classicStatColors[4+i]&&state.b[i].border==90+i,"Selecting a hostile unit did not restore bar colours");
        unit.faction=FACTION_PLAYER;mode.updateCheatStats(&unit,true);
        Options::fpsDoomIddqd=false;mode.updateCheatStats(&unit,true);
        mode.updateCheatStats(&unit,false);
        setGodModeStatColors(state.palette,cardN,cardB,4,mode._statColors,mode._statBorders,false);
        for(int i=0;i<4;++i)require(cardBars[i].color==mode._statColors[4+i]&&cardNumbers[i].color==mode._statColors[i],"Card colours did not restore");
        for(int i=0;i<5;++i)require(mode.b[i].color==mode._statColors[4+i],"Panel colours did not restore");
        for(int i=0;i<4;++i)require(state.n[i].color==mode._classicStatColors[i],"Cheat toggle did not restore original numbers");
        for(int i=0;i<5;++i)require(state.b[i].color==mode._classicStatColors[4+i]&&state.b[i].border==90+i,"Cheat toggle did not restore original bars");
        Options::fpsDoomIddqd=true;
        mode.updateCheatStats(&unit,true);mode.iso=false;mode.updateCheatStats(&unit,true);
        require(state.b[0].color==mode._classicStatColors[4],"Leaving 3DIso retained silver classic HUD");mode.iso=true;
        std::cout<<"ISO_GOD_HUD_OK: "<<(pale?"TFTD-like pale palette/steel":"UFO-like colourful palette/silver")<<"; all bars, numbers, borders, blink, restoration\n";
    }

    Options::fpsDoomIddqd=false;Options::fpsDoomIdclip=true;
    const int tu=unit.tu,energy=unit.energy;
    require(mode.isoNoclipMove(&state,{5,5,2})&&unit.pos==Position(5,5,2),"IDCLIP did not cross solid terrain and levels");
    require(unit.tu==tu&&unit.energy==energy&&save.engine.lights==2&&save.engine.fov==3,"Noclip spent resources or skipped source/destination sight/light updates");
    const Position before=unit.pos;
    save.getTile({4,4,2})->unit=&other;
    require(mode.isoNoclipMove(&state,{4,4,2})&&unit.pos==before,"Noclip entered another unit");
    require(mode.isoNoclipMove(&state,{-1,0,0})&&unit.pos==before,"Noclip left the map");
    state.battle.action.targeting=true;
    require(mode.isoNoclipMove(&state,{2,2,0})&&unit.pos==before,"Targeting action moved soldier");state.battle.action.targeting=false;
    mode.allowed=false;mode.isoNoclipMove(&state,{2,2,0});require(unit.pos==before,"Busy battle moved soldier");mode.allowed=true;
    unit.armor.size=2;
    require(mode.isoNoclipMove(&state,{7,7,0})&&unit.pos==before,"2x2 footprint crossed map boundary");
    save.getTile({3,2,0})->unit=&other;
    require(mode.isoNoclipMove(&state,{2,2,0})&&unit.pos==before,"2x2 footprint overlapped another unit");
    save.getTile({3,2,0})->unit=nullptr;
    require(mode.isoNoclipMove(&state,{2,2,0})&&unit.pos==Position(2,2,0),"2x2 unit could not noclip to free footprint");
    Options::fpsDoomIdclip=false;require(!mode.isoNoclipMove(&state,{5,5,0}),"Noclip remained active after toggle");
    Options::fpsDoomIdclip=true;mode.iso=false;require(!mode.isoNoclipMove(&state,{5,5,0}),"Plain map intercepted noclip");
    require(!mode.isoNoclipMove(nullptr,{0,0,0}),"Missing state intercepted movement");
    std::cout<<"ISO_NOCLIP_OK: solid terrain, floors, occupancy, map bounds, 2x2 units, targeting, busy battle, normal-map fallback\n";

    // #338. The camera reaches the two margins, never the corner. Only the diagonal is vacant.
    for(bool tiles:{false,true})for(int dx:{-1,1})for(int dy:{-1,1}){
        Save field; FirstPersonMode fps; BattleUnit walker,eastWest,northSouth,blocker;
        fps.active=true;fps._save=&field;fps._tileMove=tiles;
        const Position start(3,3,0),goal(3+dx,3+dy,0);
        walker.pos=fps._trackedTile=start;walker.setTile(nullptr,&field);
        fps._tileMoveTarget=fps._stepFrom=goal; // stale start of the preceding step
        auto push=[&](){fps.approach(&walker,56+3*dx,56+3*dy,dx,dy);};
        push();require(!fps._guidedStep&&walker.pos==start,"IDCLIP forced a guided step on open terrain");
        field.getTile({3+dx,3,0})->unit=&eastWest;
        field.getTile({3,3+dy,0})->unit=&northSouth;
        field.getTile(goal)->unit=&blocker;
        push();require(!fps._guidedStep&&walker.pos==start,"IDCLIP crossed into an occupied diagonal");
        field.getTile(goal)->unit=nullptr;
        push();require(fps._guidedStep&&walker.pos==goal&&fps._trackedTile==goal&&fps._stepFrom==start,"IDCLIP missed a legal diagonal gap");
        require(field.getTile({3+dx,3,0})->unit==&eastWest&&field.getTile({3,3+dy,0})->unit==&northSouth,"Side units displaced");
    }
    std::cout<<"FPS_NOCLIP_GAP_OK: all four diagonals, free and tile moves, open ground and blocked destinations\n";
}catch(const std::exception &e){std::cerr<<"ISO_CHEATS_FAILED: "<<e.what()<<"\n";return 1;}return 0;}
'''
with tempfile.TemporaryDirectory(prefix="ox3d-iso-cheats-") as temp:
    cpp, binary = Path(temp) / "check.cpp", Path(temp) / "check"
    cpp.write_text(program)
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run([*compiler, "-std=c++17", "-O1", "-g", "-fsanitize=undefined", "-fno-sanitize-recover=all", str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
