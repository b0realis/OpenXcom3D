#!/usr/bin/env python3
"""Exercise the real 3D ledge checks with controlled terrain and step costs.

No original artwork is needed. The engine's step prices and landing hazard query
are substituted; the flight switch, ramp/ledge gate and solid/occupied landing checks
are extracted from production source. Run with python3 tools/ci/check_ramp_descent.py.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "src/FirstPerson/FirstPersonModeMovement.cpp").read_text()


def method(signature):
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end] + "\n"


program = r'''
#include <algorithm>
#include <iterator>
#include <map>
#include <vector>
#include <iostream>
#include <stdexcept>
using Uint32 = unsigned;
constexpr int MT_WALK=0, MT_FLY=1, O_OBJECT=3, FACTION_PLAYER=0;
Uint32 now=100; Uint32 SDL_GetTicks() { return now; }
namespace Options { bool fpsFalling=true, fpsSafeLanding=true, fpsFallDamage=false, fpsFallWhenFlightStops=true; }
struct Position {
 int x=0,y=0,z=0;
 Position()=default; Position(int a,int b,int c):x(a),y(b),z(c){}
 Position operator+(Position p)const{return {x+p.x,y+p.y,z+p.z};}
 bool operator==(Position p)const{return x==p.x&&y==p.y&&z==p.z;}
};
struct Pathfinding {
 static constexpr int INVALID_MOVE_COST=255, BLOCK=1, DIR_DOWN=9;
 static int vectorToDirection(Position p){return p==Position(1,0,0)?2:-1;}
};
struct PathfindingStep { struct {int time=4,energy=2;} cost; Position pos; };
struct MapData { int cost=8; int getBigWall()const{return Pathfinding::BLOCK;} int getTUCost(int)const{return cost;} };
struct Save;
struct Tile;
struct BattleUnit {
 Tile *tile=nullptr;
 Tile *getTile()const{return tile;}
 bool isOut()const{return false;} bool haveNoFloorBelow()const{return floating;}
 void setFlightSwitch(int value){flight=value;}
 int move=MT_FLY,flight=-1,tu=60,energy=60,faction=0;
 bool floating=false,visible=true;
 Position pos{0,0,1};
 int getMovementType()const{return move;} int getFlightSwitch()const{return flight;}
 bool isFloating()const{return floating;} Position getPosition()const{return pos;}
 int getTimeUnits()const{return tu;} int getEnergy()const{return energy;}
 int getFaction()const{return faction;} bool getVisible()const{return visible;}
};
struct Tile {
 bool ladder=false; bool hasLadder()const{return ladder;}
 bool floor=false; int terrain=0; BattleUnit *occupant=nullptr; MapData *object=nullptr;
 bool hasNoFloor(const Save*)const{return !floor;}
 int getTerrainLevel()const{return terrain;}
 BattleUnit *getUnit()const{return occupant;}
 const MapData *getMapData(int)const{return object;}
};
struct Save {
 int getDepth()const{return 0;}int getSide()const{return FACTION_PLAYER;}
 std::vector<BattleUnit*> units;
 auto getUnits(){return &units;} void addFallingUnit(BattleUnit*){}
 Tile roof,air,ground;
 Save(){roof.floor=ground.floor=true;}
 Tile *getTile(Position p){
  if(p==Position(0,0,1))return &roof;
  if(p==Position(1,0,1))return &air;
  if(p==Position(1,0,0))return &ground;
  return nullptr;
 }
 const Tile *getBelowTile(const Tile *t){return t==&air?&ground:nullptr;}
};
struct State;
struct UnitFallBState {explicit UnitFallBState(State*){}};
struct State {
 State *_battleGame=this,*_map=this;
 bool busy=false;bool isBusy()const{return busy;}
 State *getCamera(){return this;}void centerOnPosition(Position){}
 void statePushFront(UnitFallBState *s){delete s;}
 std::string last;
 void warning(const char *id){last=id;}
 void warningLongRaw(const char *id){last=id;}
 const char *tr(const char *id){return id;}
};
struct FirstPersonMode {
 State state; State *_state=&state;
 BattleUnit *_dropUnit=nullptr;
 struct Fall{int from,at;};std::map<const BattleUnit*,Fall> _falls;
 int levels=0;
 void fallDamage(BattleUnit*,int n){levels+=n;}
 void startDrop(BattleUnit*);void watchFalls();
 bool noclipFloats(State*,BattleUnit*)const{return false;}
 bool _unsafeReleased=false,_landing=false; int _landingResumeTurn=0;
 BattleUnit *_landingUnit=nullptr;
 bool isActive()const{return true;}
 bool isDrop(const Tile*)const;
 void pushedIntoUnsafeLanding(int,bool);
 void toggleFlight(BattleUnit*);
 Save *_save; Position _trackedTile{0,0,1}; int _stepAllowedCache[8];
 BattleUnit *_hiddenBlockUnit=nullptr; int _hiddenBlockDirection=-1; Position _hiddenBlockFrom;
 bool _unsafeConfirmed=false; int _unsafeDirection=-1; Position _unsafeFrom;
 Uint32 _unsafeWarnedAt=0; static constexpr Uint32 UnsafeLandingTime=5000;
 bool safe=true,reserved=true; int engineCost=4;
 explicit FirstPersonMode(Save *s):_save(s){clear();}
 void clear(){std::fill(std::begin(_stepAllowedCache),std::end(_stepAllowedCache),-1);}
 bool stepAllowed(BattleUnit*,int,int);
 bool canFly(const BattleUnit*)const; bool flightOn(const BattleUnit*)const;
 bool landingInside(BattleUnit*,const Position&)const;
 bool noclipOn(BattleUnit*)const{return false;} bool noclipRoom(BattleUnit*,Position)const{return true;}
 PathfindingStep stepPrice(BattleUnit*,Position,int)const{PathfindingStep p;p.cost.time=engineCost;p.pos={1,0,1};return p;}
 bool hiddenUnitOn(BattleUnit*,Position)const{return false;}
 bool landingSafe(BattleUnit*,Position)const{return safe;}
 bool doomModeOn()const{return false;}
 void cornerDiscount(BattleUnit*,Position,int,const PathfindingStep&,int&,int&)const{}
 int sidestepTurnCost(BattleUnit*,Position,int,Position)const{return 0;}
 bool reserveAllows(BattleUnit*,int,int)const{return reserved;}
};
void require(bool value,const char *why){if(!value)throw std::runtime_error(why);}
'''
for signature in (
    "bool FirstPersonMode::canFly(", "bool FirstPersonMode::flightOn(",
    "bool FirstPersonMode::isDrop(", "void FirstPersonMode::pushedIntoUnsafeLanding(",
    "void FirstPersonMode::startDrop(", "void FirstPersonMode::watchFalls(",
    "void FirstPersonMode::toggleFlight(", "bool FirstPersonMode::landingInside(", "bool FirstPersonMode::stepAllowed(",
):
    program += method(signature)
program += r'''
int main(){try{
 Save save; BattleUnit unit; FirstPersonMode mode(&save); MapData ramp;
 unit.move=MT_WALK; save.ground.terrain=-18;save.ground.object=&ramp;
 auto step=[&](){mode.clear();return mode.stepAllowed(&unit,1,0);};
 require(step(),"Walkable wing slope was mistaken for an impassable block");
 Options::fpsFalling=false;require(step(),"Ramp descent incorrectly requires falling on");
 unit.move=MT_FLY;require(step(),"Unpowered flyer cannot step onto the ramp");
 Options::fpsFalling=true;require(step(),"Unpowered flyer cannot land on the ramp");
 unit.move=MT_WALK;save.ground.terrain=0;save.ground.object=nullptr;
 mode.safe=false;require(!step()&&mode._stepAllowedCache[2]==2,"Unsafe landing did not require confirmation");
 mode.pushedIntoUnsafeLanding(2,false);
 require(mode.state.last=="STR_FPS_UNSAFE_LANDING","Unsafe terrain warning lost with damage off");
 mode._unsafeReleased=true;mode.pushedIntoUnsafeLanding(2,false);
 require(step(),"Confirmed unsafe landing was blocked");
 MapData solid;solid.cost=255;save.ground.object=&solid;
 require(!step(),"Confirmation allowed landing inside solid terrain");save.ground.object=nullptr;
 BattleUnit other;save.ground.occupant=&other;
 require(!step(),"Landing on another unit was allowed");save.ground.occupant=nullptr;
 mode.safe=true;mode._unsafeConfirmed=false;save.ground.terrain=-18;save.ground.object=&ramp;
 unit.tu=3;require(!step(),"Ramp descent ignored time units");unit.tu=60;
 unit.energy=1;require(!step(),"Ramp descent ignored energy");unit.energy=60;
 mode.reserved=false;require(!step(),"Ramp descent ignored reserved time units");mode.reserved=true;
 mode.engineCost=255;require(!step(),"Ramp descent bypassed an engine obstruction");mode.engineCost=4;
 save.ground.terrain=0;save.ground.object=nullptr;Options::fpsFalling=false;
 require(!step(),"Ordinary walker ignored falling off");
 unit.move=MT_FLY;require(!step(),"Unpowered flyer walked off a ledge with falling off");
 unit.flight=1;require(step(),"Powered flight was blocked with falling off");
 Options::fpsFalling=true;unit.flight=-1;
 require(step(),"Unpowered flyer blocked at a safe ledge");
 Options::fpsFallDamage=true;
 save.ground.terrain=-12;require(step(),"Ramp caused a damage warning");
 save.ground.terrain=0;save.air.ladder=true;require(step(),"Ladder caused a damage warning");
 save.air.ladder=false;unit.flight=1;require(step(),"Flight required ledge confirmation");
 unit.flight=-1;unit.move=MT_WALK;now+=mode.UnsafeLandingTime;
 require(!step()&&mode._stepAllowedCache[2]==2,"Ordinary fall needs confirmation when damage is enabled");
 mode.pushedIntoUnsafeLanding(2,false);mode.pushedIntoUnsafeLanding(2,false);
 require(!step()&&mode.state.last=="STR_FPS_FALL_WARNING","Holding the key confirmed a fall");
 mode._unsafeReleased=true;mode.pushedIntoUnsafeLanding(2,false);
 require(step(),"Second push failed to confirm a fall");
 now+=mode.UnsafeLandingTime;require(!step(),"Old confirmation survived timeout");
 unit.move=MT_FLY;require(!step(),"Unpowered flyer fell without confirmation");
 unit.tile=&save.air;unit.pos={1,0,1};unit.floating=true;unit.flight=1;
 save.ground.occupant=&other;mode.toggleFlight(&unit);
 require(unit.flight==1&&mode.state.last=="STR_FPS_LANDING_BLOCKED","Switching off dropped onto an occupied tile");
 save.ground.occupant=nullptr;mode.toggleFlight(&unit);
 require(unit.flight==1&&mode.state.last=="STR_FPS_FLIGHT_DROP_WARNING","Flight cut without a warning");
 now+=mode.UnsafeLandingTime;mode.toggleFlight(&unit);
 require(unit.flight==1,"Expired flight warning allowed a drop");
 mode.toggleFlight(&unit);require(unit.flight==-1&&mode._landing,"Second press did not drop");
 unit.flight=1;Options::fpsFallDamage=false;mode.toggleFlight(&unit);
 require(unit.flight==-1&&mode._landing,"Safe flight cutoff required confirmation");
 // The first physics tick can move a flyer before the next render update.
 save.units={&unit};Options::fpsFallDamage=true;unit.pos.z=4;
 mode.startDrop(&unit);unit.pos.z=3;mode.watchFalls();
 unit.pos.z=0;unit.tile=&save.ground;unit.floating=false;mode.state.busy=true;mode.watchFalls();
 require(mode.levels==0,"Damage applied before the landing finished");
 mode.state.busy=false;mode.watchFalls();mode.watchFalls();
 require(mode.levels==4 && mode._falls.empty(),"Flight cutoff lost or counted a level twice");
 save.ground.terrain=-18;unit.tile=&save.air;unit.pos.z=1;unit.floating=true;
 mode.startDrop(&unit);mode.watchFalls();
 unit.pos.z=0;unit.tile=&save.ground;unit.floating=false;mode.watchFalls();
 require(mode.levels==4,"Landing on the ramp triggered fall damage");
 std::cout<<"RAMP_DESCENT_OK: drop warnings and flight cutoff; walkable block slopes; falling on/off; walkers/flyers; unsafe/solid/occupied ground; TU/energy/reserves\n";
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
'''
with tempfile.TemporaryDirectory(prefix="ox3d-ramp-descent-") as temp:
    cpp, binary = Path(temp) / "test.cpp", Path(temp) / "test"
    cpp.write_text(program)
    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                    "-fsanitize=undefined", "-fno-sanitize-recover=undefined",
                    str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
